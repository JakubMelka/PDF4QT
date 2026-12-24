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

#ifndef PDFDOCUMENTTOOL_OCR_H
#define PDFDOCUMENTTOOL_OCR_H

#include "pdfdocumenttool.h"
#include "pdfocrdocumentstate.h"

#include <QMutex>

#include <any>
#include <atomic>
#include <map>
#include <memory>

namespace pdf
{

/// WHAT A RUN OF THE TOOL HAS WRITTEN: the carrier of the fingerprints of the written pages from
/// the run to the page of the tool (PDFOCRDocumentState::setAppliedRevision). The page creates it
/// with the plan and keeps a copy of the pointer; the run of the plan (stage O2, the apply package:
/// PDFOCRApplyProcessor's fingerprints of the written document) fills it in the thread of the
/// shell's run, before the run returns its result; the page reads it in the GUI thread in the slot
/// of the shell's result, when the tab got the written document as its new version. A removal of
/// the layer fills it with the fingerprints of the pages it changed whose result matched the page
/// in the planned revision (PDFOCRApplyWork::matchingPages), in the document without the layer
/// (the page binds their results to them, not applied: PDFOCRDocumentState::setRemovedRevision;
/// every other result stays what it was). A run that wrote nothing (refused, failed, canceled while the tool ran)
/// leaves it empty; a stop that comes after the tool has returned (PDFDocumentTool::run asks the control
/// once more) may find it filled - the result is Stopped then and the tab gets no document, so the
/// page never reads it. A result kept as a copy (another document) is not the revision of the
/// tab - the page does not use it then. Thread safe (one mutex; the hand-over is a value copy).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyOutcome
{
public:
    PDFOCRApplyOutcome() = default;

    PDFOCRApplyOutcome(const PDFOCRApplyOutcome&) = delete;
    PDFOCRApplyOutcome& operator=(const PDFOCRApplyOutcome&) = delete;

    /// The run has written the pages: their fingerprints in the written document (any thread)
    void setWrittenFingerprints(std::map<PDFInteger, QByteArray> fingerprints);

    /// \returns the run has written, with the fingerprints of the written pages (any thread)
    bool getWrittenFingerprints(std::map<PDFInteger, QByteArray>* fingerprints) const;

    /// THE PROGRESS OF THE WRITE (frame 86, "page 31 of 43"): the run counts every page of the
    /// write the processor has finished (any thread); the page reads it while the shell's run
    /// runs (the GUI thread, polled by the shell's progress)
    void addWrittenPage();
    int getWrittenPageCount() const;

    /// The pages the count of the write reaches (the start of the count of PDFOCRApplyProcessor::
    /// execute: the planned pages without those changed before the run); 0 before the count has
    /// started (any thread)
    void setPageCount(int count);
    int getPageCount() const;

    /// The page gave the plan up before its run wrote anything (its run started while the tool
    /// was busy, finding R10a-17): the run writes nothing (any thread)
    void abandon();
    bool isAbandoned() const;

private:
    mutable QMutex m_mutex;
    bool m_isWritten = false;
    bool m_isAbandoned = false;
    std::map<PDFInteger, QByteArray> m_fingerprints;
    std::atomic<int> m_writtenPageCount = 0;
    std::atomic<int> m_pageCount = 0;
};

using PDFOCRApplyOutcomePointer = std::shared_ptr<PDFOCRApplyOutcome>;

/// What one run of the tool through the shell does: the plan of the page of the tool for ONE run
/// (PDFAppToolRunEnvironment::runTool carries an instance of the tool with it). The plan is made
/// in the GUI thread from the state of the document and is immutable afterwards (the outcome is the
/// one value the run writes).
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRToolPlan
{
    enum class Kind
    {
        None,           ///< No plan: the run has nothing to do
        Apply,          ///< Write the text layer of the planned pages (stage O2)
        RemoveLayer     ///< Remove the text layer of PDF4QT from the planned pages (stage O2)
    };

    /// THE ACTION of the run: the parameter PARAMETER_MODE of the tool must say the same
    /// (getModeOf); a run whose parameter says another action is refused (validate, execute)
    Kind kind = Kind::None;

    /// What the run has written (shared with the page; may be null for a plan, whose result the
    /// page does not need)
    PDFOCRApplyOutcomePointer outcome;

    /// The revision the plan was made on. A run on another document than the one of the ticket
    /// (the tab got a new version between the confirmation and the run, or the shell runs the tool
    /// again after a refused commit - PDFDocumentToolRunner::CommitStatus::Rerun) is REFUSED: the
    /// user plans again. Nothing planned on an old revision is ever written.
    PDFOCRPlanTicket ticket;

    /// The work of the kind: PDFOCRApplyWork of PDFOCRApplyPlanner::createPlan (pdfocrapplyplan.h:
    /// the plan of PDFOCRApplyProcessor with the copies of the results, or the pages of a removal,
    /// with the facts of the revision). Plain data; the run only reads it. A plan without it writes
    /// nothing (NothingToDo).
    std::any work;
};

/// THE CORE TOOL OF RECOGNIZE TEXT (convert.ocr). Two users:
///   - the page of the tool: the apply and the removal of the text layer are its run through the
///     shell (the result dialog, Keep / Save as a copy / Overwrite, one Undo step) with the plan
///     handed over for that one run. The recognition itself is NOT a run of this tool - it is a job
///     of PDFOCRRuntime, which leaves the tool usable;
///   - from stage O7 an assistant: the run without a review (PDFOCRHeadlessRun, stage O6) by
///     parameters. Until then no assistant sees the tool (PDFAppMcpCatalogTools keeps one named
///     list of the tool ids it does not offer).
///
/// Stage O1 built the frame of the tool: the registration, the permissions, the refusal of a
/// plan of another revision. Without a plan a run is NothingToDo with a reason. Stage O2 runs the
/// plan of the revision (executePlan): the apply over PDFOCRApplyProcessor::execute, the removal
/// over PDFOCRApplyProcessor::removeLayers, cancel by the control of the run (Stopped, nothing of
/// the run is used), the progress as one phase (the processor reports no steps of its own). The
/// result carries pages and counts, never recognized text (decision D: a note of the writer, which
/// may quote a word, is shown only with CopyContent). A certified document (P 2 or 3) gets its
/// certification removed like every run that changes the pages, its written layers bound again.
///
/// The catalog row has no permission (the recognition and the export open on a document that
/// cannot be changed): the tool asks for Modify (ISO 32000-2, Table 22, bit 4) for a run that
/// writes (MODE_APPLY, MODE_REMOVE_LAYER) and - from stage O7 - for CopyContent (bit 5) for a run
/// that returns text. The signature impact stays the one of the catalog (IncrementalSave: the
/// shell's rules decide, not frame 91); a locked document stays refused (the catalog row). A
/// run that writes changes the content of the pages (isPageChange): the certification rule of the
/// shell holds for it.
///
/// Threads and ownership: as every PDFDocumentTool - const and reentrant; an instance with a plan
/// serves one run and is held by its job.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentToolOcr : public PDFDocumentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolOcr)

public:
    static constexpr const char* TOOL_ID = "convert.ocr";

    /// The parameter of the run through the shell (never stored, not for an assistant). It shows
    /// the action in the shell; the action itself is the kind of the plan - the page fills the
    /// parameter from its plan (getModeOf), and a run whose parameter differs from the kind of its
    /// plan is refused (getModeMismatchText).
    static constexpr const char* PARAMETER_MODE = "mode";
    static constexpr const char* MODE_APPLY = "apply";                  ///< Write the text layer (the default)
    static constexpr const char* MODE_REMOVE_LAYER = "remove-layer";    ///< Remove the text layer of PDF4QT

    /// The value of PARAMETER_MODE of a plan of the kind (MODE_APPLY for None)
    static QString getModeOf(PDFOCRToolPlan::Kind kind);

    /// The warning of a result without the conformance the document declared (the result dialog says the same
    /// by its reason of Only a copy, so it leaves this warning out)
    static QString getConformanceRemovedText(const QStringList& declarations);

    /// The tool of the registry: a run of it has no plan
    PDFDocumentToolOcr() = default;

    /// The tool of one run of the page
    explicit PDFDocumentToolOcr(PDFOCRToolPlan plan);

    const PDFOCRToolPlan& getPlan() const { return m_plan; }

    virtual QString getId() const override;
    virtual PDFDocumentToolParameterDefinitions getParameters() const override;
    virtual bool isPageChange(const QVariantMap& parameters) const override;
    virtual std::vector<PDFSecurityHandler::Permission> getRequiredPermissions(const QVariantMap& parameters) const override;
    virtual std::vector<PDFDocumentToolParameterError> validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const override;
    virtual PDFDocumentToolResult execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const override;

    /// The reason of a run that does nothing
    static QString getNoPlanText();

    /// The reason of a run whose plan the page gave up (PDFOCRApplyOutcome::abandon)
    static QString getAbandonedPlanText();

    /// The data of a failed write: the page (from 1) whose written layer failed its validation
    /// (frame 94, "Uncheck Page 17 and Retry"); missing = no page is named
    static constexpr const char* DATA_FAILED_PAGE = "failedPage";

    /// The data of a failed write with DATA_FAILED_PAGE: what the validation of the page found
    /// (PDFOCRApplyProcessor::Result::failedPageDetail; frame 94, the reason in the box), only with
    /// the permission CopyContent; missing = nothing beyond the failure of the validation
    static constexpr const char* DATA_FAILED_DETAIL = "failedDetail";

    /// The reason of a run whose parameter PARAMETER_MODE says another action than its plan
    static QString getModeMismatchText();

private:
    /// The parameter says another action than the plan (a run without a plan has no action)
    bool isModeMismatch(const QVariantMap& parameters) const;

    /// The work of a plan of the held revision (the class)
    PDFDocumentToolResult executePlan(const PDFDocumentToolContext& context, const PDFOperationControl* control, PDFProgressSink* progress) const;

    PDFOCRToolPlan m_plan;
};

}   // namespace pdf

#endif // PDFDOCUMENTTOOL_OCR_H
