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

#ifndef PDFOCRAPPLYPLAN_H
#define PDFOCRAPPLYPLAN_H

#include "pdfdocumenttool_ocr.h"
#include "pdfglobal.h"
#include "pdfocrcompression.h"
#include "pdfocrparts.h"

#include <QStringList>

#include <vector>

namespace pdf
{

class PDFOCRDocumentState;

/// What the user asked to write
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyRequest
{
    PDFOCRToolPlan::Kind kind = PDFOCRToolPlan::Kind::Apply;
    bool keepReviewData = false;        ///< "Keep the review data in the document"
    bool onlyReviewedWords = false;     ///< "Only reviewed words" (the storage has the room: PDFOCRSettings::NAME_APPLY_OPTIONS)

    /// THE ONE HOME of the compression of a write: the configuration of the session also has a
    /// compression (PDFOCRConfiguration::compression - the value the Output section stores), and
    /// it is NEVER used for a write - the plan and the run read this value only
    PDFOCRCompressionSettings compression;
    bool isLossyConfirmed = false;      ///< The confirmation of PDFOCRCompressionPreview for exactly these settings
};

/// What a writing would do, BEFORE it is started: the GUI draws it (the confirm button, the
/// callouts, the Output section) and the tool executes the very same answer
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyForecast
{
    PDFOCRPartOutcome outcome;              ///< NotBuilt until stage O2; Refused = the gates below
    std::vector<PDFInteger> pagesToWrite;   ///< By the ONE rule of getPagesToWrite
    std::vector<PDFInteger> skippedPages;   ///< Review only, stale (Pending or Changed), in the job (PDFOCRDocumentState::isPageInWork), without a result
    QStringList gates;                      ///< Translated reasons why nothing can be written (each one sentence)
};

/// THE PLAN OF AN APPLY AND OF A REMOVAL OF THE TEXT LAYER (requirement W06). BUILT BY STAGE O2
/// (package of the apply), which also writes PDFDocumentToolOcr::executePlan.
///
/// The pages to write are decided by ONE rule (getPagesToWrite): the forecast, the plan of the
/// tool, the estimate and the preview of the compression (PDFOCRCompressionPreview, stage O4) all
/// call it - finding D2 of the inventory was three copies of the rule. A page in the running job of
/// the run or of the rerun (PDFOCRDocumentState::isPageInWork) is never written: its result is
/// about to be replaced.
///
/// The gates come back as reasons, never as a message box: permission (Modify), certification,
/// declared conformance, an export-only engine, a lossy compression that is not confirmed, nothing
/// writable. The OUTPUT of a writing (keep in the tab / save as a copy / overwrite) is not decided
/// here: it is the result dialog of the shell. The compression is the request's (see
/// PDFOCRApplyRequest::compression).
///
/// createPlan() makes the immutable PDFOCRToolPlan of ONE run with the ticket of the held revision,
/// the kind of the request, its parameter mode (PDFDocumentToolOcr::getModeOf) and a new
/// PDFOCRApplyOutcome; the page keeps the outcome and hands the plan to the shell by
/// PDFAppToolRunEnvironment::runTool, with the activity Applying. In the slot of the shell's result:
/// when the tab got the written document as its new version, the page calls
/// PDFOCRDocumentState::setAppliedRevision with the fingerprints of the outcome - one call, no
/// window for the page pass - otherwise setActivity(None).
///
/// PURE FUNCTIONS of the state (GUI thread, no file, no thread). Bounds: linear in the pages with a
/// result.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyPlanner
{
public:
    PDFOCRApplyPlanner() = delete;

    static std::vector<PDFInteger> getPagesToWrite(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);
    static PDFOCRApplyForecast forecast(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);

    /// The plan of one run; Kind::None when the forecast is not Done
    static PDFOCRToolPlan createPlan(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);
};

}   // namespace pdf

#endif // PDFOCRAPPLYPLAN_H
