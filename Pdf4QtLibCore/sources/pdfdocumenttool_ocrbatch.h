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

#ifndef PDFDOCUMENTTOOL_OCRBATCH_H
#define PDFDOCUMENTTOOL_OCRBATCH_H

#include "pdfdocumenttool.h"

namespace pdf
{

/// THE CORE TOOL OF BATCH RECOGNIZE TEXT (convert.ocr-batch; stage O6 of GUI_overhaul/ocr_tool/plan.md): the
/// entry of the catalog and of the registry, so that the tab of the batch exists. The batch is NOT a run of
/// this tool: its files are recognized by PDFOCRBatchJob (pdfocrbatchjob.h), one PDFOCRHeadlessRun each, which
/// leaves the tab usable and has its own Stop with the count of the files - as the recognition of Recognize
/// Text is no run of PDFDocumentToolOcr. A run of the tool (nobody starts one: the GUI of the tab confirms
/// without a run) does nothing and says so.
///
/// No parameter: the settings of a batch are PDFOCRBatchSettings in the storage of the application
/// (PDFOCRSettings::SCOPE_BATCH), one home per value. No permission: every file of a batch is asked by itself
/// (PDFOCRHeadlessRun::getTextLayerGate, getTextGate). No assistant sees the tool
/// (PDFAppMcpCatalogTools::getExcludedToolIds; decision 7 of the plan: no batch for an assistant - not in
/// stage O7 either).
///
/// Threads and ownership: as every PDFDocumentTool - const and reentrant.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentToolOcrBatch : public PDFDocumentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolOcrBatch)

public:
    static constexpr const char* TOOL_ID = "convert.ocr-batch";

    PDFDocumentToolOcrBatch() = default;

    virtual QString getId() const override;
    virtual PDFDocumentToolParameterDefinitions getParameters() const override;
    virtual PDFDocumentToolResult execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const override;

    /// The reason of a run of the tool itself (it does nothing)
    static QString getNotARunText();
};

}   // namespace pdf

#endif // PDFDOCUMENTTOOL_OCRBATCH_H
