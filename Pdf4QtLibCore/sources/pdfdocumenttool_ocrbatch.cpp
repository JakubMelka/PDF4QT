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

#include "pdfdocumenttool_ocrbatch.h"

namespace pdf
{

QString PDFDocumentToolOcrBatch::getId() const
{
    return QString::fromLatin1(TOOL_ID);
}

PDFDocumentToolParameterDefinitions PDFDocumentToolOcrBatch::getParameters() const
{
    // The settings of a batch are no parameters of the tool (PDFOCRBatchSettings in the storage)
    return PDFDocumentToolParameterDefinitions();
}

PDFDocumentToolResult PDFDocumentToolOcrBatch::execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    Q_UNUSED(context);
    Q_UNUSED(parameters);
    Q_UNUSED(control);
    Q_UNUSED(progress);

    // The batch is the work of PDFOCRBatchJob, started by the tab
    return PDFDocumentToolResult::createNothingToDo(getNotARunText());
}

QString PDFDocumentToolOcrBatch::getNotARunText()
{
    return tr("The batch is started by Start Batch on its tab.");
}

}   // namespace pdf
