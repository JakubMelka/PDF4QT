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

#include "pdfocrheadlessrun.h"
#include "pdfocrruntime.h"

namespace pdf
{

// Stage O6 writes this file (isCompressionAllowed is of stage O1).

PDFOCRHeadlessRun::PDFOCRHeadlessRun(PDFOCRRuntime* runtime, QObject* parent) :
    QObject(parent),
    m_runtime(runtime)
{

}

PDFOCRHeadlessRun::~PDFOCRHeadlessRun()
{

}

bool PDFOCRHeadlessRun::isCompressionAllowed(const PDFOCRHeadlessRequest& request)
{
    return isCompressionModeAllowed(request.compression.mode) && isCompressionModeAllowed(request.configuration.compression.mode);
}

bool PDFOCRHeadlessRun::isCompressionModeAllowed(PDFOCRCompressionMode mode)
{
    switch (mode)
    {
        case PDFOCRCompressionMode::Off:
        case PDFOCRCompressionMode::Lossless:
            return true;

        case PDFOCRCompressionMode::BitonalTextScans:
        case PDFOCRCompressionMode::Custom:
            return false;
    }

    return false;
}

PDFOCRPartOutcome PDFOCRHeadlessRun::start(const PDFOCRHeadlessRequest& request)
{
    Q_UNUSED(request);
    return PDFOCRPartOutcome::notBuilt("O6");
}

void PDFOCRHeadlessRun::stop()
{

}

bool PDFOCRHeadlessRun::isRunning() const
{
    return false;
}

}   // namespace pdf

#include "moc_pdfocrheadlessrun.cpp"
