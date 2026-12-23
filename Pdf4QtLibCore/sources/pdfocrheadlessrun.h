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

#ifndef PDFOCRHEADLESSRUN_H
#define PDFOCRHEADLESSRUN_H

#include "pdfglobal.h"
#include "pdfocrcompression.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrparts.h"
#include "pdfocrrun.h"
#include "pdfocrrunplanner.h"
#include "pdfocrsettings.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

class PDFOCRApplyOutcome;
class PDFOCRBatchCommit;
class PDFOCRExportJob;
class PDFOCRRuntime;
class PDFOCRTaskRunner;
struct PDFOCRExportReport;

/// One file of recognized text a run without a review writes beside its document (stage O6)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessExport
{
    /// The format and its options. isFilePerPage is refused (one file per format and input).
    PDFOCRExportOptions options;

    /// The whole path of the target. Made by the caller (the batch: PDFOCRBatchJob::requestPlan),
    /// NEVER read from the document or from a project; the run makes no folder.
    QString fileName;

    /// An existing target is replaced (the answer Overwrite of the batch); false = an existing
    /// target is left as it is and the file is reported in PDFOCRHeadlessResult::keptFiles
    bool replaceExisting = false;
};

/// One run without a review
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessRequest
{
    enum class Output
    {
        TextLayer,      ///< The result is a new document with the text layer (the shell or the batch decides where it goes)
        Text,           ///< The result is the recognized text; needs the CopyContent permission
        ExportsOnly     ///< Stage O6: no document and no text in the result - only the files of exports (needs CopyContent)
    };

    PDFOCRRevisionEnvironmentPointer environment;   ///< The document and its own caches
    std::vector<PDFInteger> pages;                  ///< Empty = all

    /// Stage O6: WHAT THE GATES READ - the permissions, the certification, the signatures, the
    /// conformance and the encryption of the document. The caller fills it: the batch by
    /// PDFOCRDocumentFacts::create (the permissions the file gives without an owner password), an
    /// assistant with the permissions of its tab (after the permission flow of the host). The run
    /// reads the security handler of the document NOWHERE else.
    PDFOCRDocumentFacts facts;

    /// The recognition. Its compression (PDFOCRConfiguration::compression, for example of the
    /// stored configuration) is NEVER used for a write; a lossy mode there refuses the request
    /// (isCompressionAllowed)
    PDFOCRConfiguration configuration;
    PDFOCRRunPolicy policy;                         ///< Every decision the dialog asked is given here
    Output output = Output::TextLayer;

    /// THE ONE HOME of the compression of the write; only a mode isCompressionModeAllowed accepts
    PDFOCRCompressionSettings compression;

    /// Stage O6, Output::TextLayer: the file the written document is saved to (the whole path, made
    /// by the caller); empty = the document is only returned in the result (an assistant: the shell
    /// saves it). Never the file of the input (the caller checks it: PDFOCRBatchJob::requestPlan).
    QString documentFileName;
    bool replaceExistingDocument = false;           ///< As PDFOCRHeadlessExport::replaceExisting

    /// Stage O6 (R13a-3): the path key of the file the document was read from (PDFOCRBatchJob::getPathKey); empty =
    /// none (an assistant). The commit never writes nor replaces a target whose key is this one - asked again right
    /// before each rename, so a folder that became a link to the folder of the input meanwhile changes nothing.
    QString inputPathKey;

    /// Stage O6: the exports written from the same recognition (frame convert-ocr-batch: Text, hOCR,
    /// ALTO, TSV); at most MAXIMUM_EXPORTS, each format once. They need CopyContent (getTextGate).
    std::vector<PDFOCRHeadlessExport> exports;

    /// Stage O6, "Write results even if pages fail" (frame convert-ocr-batch): false = one page
    /// whose recognition failed makes the run Failed and NOTHING is written; true = the pages
    /// recognized are written and the failed ones are in the records
    bool allowPageErrors = false;

    /// Stage O7, Output::Text: the
    /// text of every recognized page goes into its record (PDFOCRHeadlessPageRecord::text) and
    /// PDFOCRHeadlessResult::text stays empty - the answer of an assistant is paged by pages. The same text of a page
    /// as PDFOCRTextExporter makes for it, the same bound MAXIMUM_TEXT_SIZE over all pages, the same work off the
    /// thread. false (the default, the batch): nothing changes.
    bool isTextPerPage = false;
};

/// Why a run without a review does not give an output (stage O6). ONE home: getTextLayerGate and
/// getTextGate decide the two gates of the permissions from the facts; check() adds the rest.
enum class PDFOCRHeadlessGate
{
    None,
    NoDocument,             ///< The request has no environment
    InvalidRequest,         ///< Pages outside of the document, an export without a file name, a format twice, more than MAXIMUM_EXPORTS, a file per page, a document file name without Output::TextLayer
    InvalidConfiguration,   ///< PDFOCRConfiguration::validate refuses the configuration
    CompressionNotAllowed,  ///< isCompressionAllowed: nothing lossy is written unseen
    EngineUnavailable,
    MissingModels,          ///< A language of the run has no installed model; a model is NEVER downloaded here
    ModifyNotPermitted,     ///< A write: ISO 32000-2, Table 22, bit 4
    CertifiedNoChanges,     ///< A write: the document is certified without permitted changes (12.8.2.2, Table 257, /P 1)
    CopyNotPermitted,       ///< Text or an export: Table 22, bit 5 (SECURITY_TODO 95)
    Busy,                   ///< A run of this object is in progress
    ShutDown                ///< The runtime is shut down
};

/// What check() says about a request before anything is started (stage O6)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessCheck
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until the package of the batch; Done, or Refused with the text of gate
    PDFOCRHeadlessGate gate = PDFOCRHeadlessGate::None;
    QStringList missingModels;      ///< MissingModels: the identifiers (PDFOCRModelManager::getMissingModels)
};

/// The progress of a run without a review as values, polled by the owner (stage O6)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessProgress
{
    enum class Phase
    {
        Idle,
        Preparing,      ///< The analysis of the pages, the models, the fingerprints
        Recognizing,
        Writing,        ///< The text layer is written into the copy
        Saving,         ///< The files (the document, the exports) are written and committed
        Stopping
    };

    Phase phase = Phase::Idle;
    PDFOCRRunProgress run;          ///< The recognition (PDFOCRRun::getProgress)
    int pagesToWrite = 0;
    int writtenPages = 0;
    qint64 elapsedMilliseconds = 0; ///< Since start()
};

/// One page of the report of a run without a review
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessPageRecord
{
    PDFInteger pageIndex = -1;
    PDFOCRRunPagePlan plan;
    PDFOCRPageState state = PDFOCRPageState::Pending;
    int words = 0;
    int reviewWords = 0;
    QString errorText;
    QString text;               ///< Stage O7: PDFOCRHeadlessRequest::isTextPerPage only
};

/// One page of the request that was not written into the copy (Output::TextLayer)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessNotWrittenPage
{
    PDFInteger pageIndex = -1;
    QString reasonId;           ///< The value "reason" of the data "notWritten" of PDFDocumentToolOcr ("no-text", "outdated", ...)
};

/// The result of a run without a review
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessResult
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O6
    PDFDocumentPointer document;    ///< Output::TextLayer: the new document; null = nothing was written
    QString text;                   ///< Output::Text
    std::vector<PDFOCRHeadlessPageRecord> pages;

    // Stage O6 (the facts of a row of the batch, frame convert-ocr-batch-done, and of an assistant):
    PDFOCRHeadlessGate gate = PDFOCRHeadlessGate::None;     ///< Refused: which gate
    int recognizedPages = 0;        ///< Pages with a result of this run (Done or NoText)
    int failedPages = 0;
    int skippedPages = 0;           ///< Skipped by the plan (existing text, a decision, too large)
    qint64 words = 0;               ///< Recognized words that are not discarded
    qint64 reviewWords = 0;         ///< Of them to review (PDFOCRReview::requiresReview)
    qint64 elapsedMilliseconds = 0;
    QStringList writtenFiles;       ///< The files in place after the commit (the document first)
    QStringList keptFiles;          ///< Targets that existed and were not replaced (replaceExisting false)
    bool isTextCut = false;         ///< Output::Text: the text was longer than MAXIMUM_TEXT_SIZE
    bool isSourceEncrypted = false; ///< A fact: exported text of an encrypted document is readable and unencrypted
    bool isConformanceRemoved = false;      ///< The written copy does not declare PDF/A, PDF/UA any more
    bool isCertificationRemoved = false;    ///< The written copy is not certified any more (/P 2 or 3)
    bool hadSignatures = false;     ///< The signatures of the written copy are not valid

    /// R13a-6: one sentence per property the written copy lost, in this order - the certification and the declared
    /// standard (the texts of the facts "certification" and "conformance" of the result of PDFDocumentToolOcr, reused),
    /// the signatures (getSignaturesLostText). Empty when nothing was lost or nothing was written.
    QStringList lossNotes;

    /// Output::TextLayer, a document was written: the pages (indices, ascending) whose EARLIER text layer from PDF4QT was
    /// removed because the new recognition found no text there. The page is not searchable any more: whoever reports the
    /// run must say it (getRemovedLayerText). From the data "layerRemovedPages" of PDFDocumentToolOcr.
    std::vector<PDFInteger> removedLayerPages;

    /// Output::TextLayer, a document was written: the pages of the request the copy got nothing on, with the reason (the
    /// data "notWritten" of PDFDocumentToolOcr, in its order). A page of removedLayerPages is not here.
    std::vector<PDFOCRHeadlessNotWrittenPage> notWrittenPages;
};

/// THE RUN WITHOUT A REVIEW (requirement W10, decision 7 of the plan): for the assistant (stage O7)
/// and the batch (stage O6). BUILT BY STAGE O6 (package BATCHCORE). PDFOCRDocumentRunner (PdfTool
/// ocr) is NOT moved onto PDFOCRRunPlanner::plan in this stage: it keeps its own planning, so items
/// 95 and 96 of SECURITY_TODO.md stay open for PdfTool (phase 3).
///
/// Order of the gates, all BEFORE the recognition starts and each a Refused outcome with its
/// reason: the configuration is valid; the engine is available; the models are installed (a model
/// is NEVER downloaded here); a run that writes needs Modify and must not break a certification
/// (the shell decides the signatures); a run that returns text needs CopyContent (finding D6: the
/// text of a document without the permission never leaves it - not into a result, a log or an
/// error message); the compression of the request is allowed by isCompressionAllowed (the write
/// uses PDFOCRHeadlessRequest::compression only, never the compression of the configuration -
/// the old PDFOCRDocumentRunner writes with configuration.compression and is not moved onto this
/// rule in stage O6 - phase 3).
///
/// How: plan (PDFOCRRunPlanner::plan with the given policy; a page that would need a question is
/// skipped with its reason in the record), recognize (a job of PDFOCRRuntime with the environment
/// of the request), write or collect the text. NO event loop of its own and no wait: the caller
/// gets finished(result) in its thread (the old PDFOCRDocumentRunner has a QEventLoop - it is not
/// used from the GUI thread).
///
/// Thread: the thread of the owner; the owner may be retired while it runs (the runtime owns the
/// job, the result is then dropped). Bounds: the pages of the request; the text of a result is
/// bounded by MAXIMUM_TEXT_SIZE characters (the rest is reported as cut).
///
/// THE CONTRACT OF STAGE O6 (K12; BATCHCORE builds exactly this and asks nobody).
///
/// ONE PATH, NO SECOND RULE. The run keeps a PDFOCRDocumentState of its own (a child; its session
/// gets the configuration of the request with compression = PDFOCRHeadlessRequest::compression,
/// the facts of the request, every page of the request checked) and drives the SAME parts as the
/// page of the tool: PDFOCRRunPlanner::createInput + plan with the policy of the request (a plan
/// that canStartAfterAnalysis), PDFOCRRun (the analysis of the pages, the models, the job of the
/// runtime), then PDFOCRApplyPlanner::createPlan and PDFDocumentToolOcr over that plan for the
/// write (off this thread, one PDFOCRTaskRunner), PDFOCRExportJob with the scope AllResults for the
/// exports. So every rule those parts have - which page is written, review-only pages, the
/// certification, an export-only engine, the fingerprints - holds here without a copy; what the
/// apply planner refuses, the run reports with the planner's own sentence.
///
/// THE GATES, each in one place:
///   - getTextGate (CopyContent, SECURITY_TODO 95): Output::Text, Output::ExportsOnly and every
///     export. Checked by check() and start() before the recognition; the text of such a document
///     is in NO result, note, log or error text of the run (the notes of the writer that quote a
///     word are dropped without the permission, as PDFDocumentToolOcr does). Row: a document without
///     the permission, each output -> Refused CopyNotPermitted, no file, no word in the result.
///   - getTextLayerGate (Modify; certified without permitted changes): Output::TextLayer. A
///     document that forbids copying but allows changes IS written: the layer stays inside of the
///     copy, which keeps the encryption and the permissions of its source (row: the written file
///     needs the same password and grants the same permissions; a writer that could not keep them
///     must fail the run, never write an open copy).
///   - isCompressionAllowed: nothing lossy, also when a stored configuration carries a lossy mode.
///   - Signatures, a certification with permitted changes, PDF/A and PDF/UA are NO gates: the copy
///     is written as the tool writes it and the result says what it lost (hadSignatures,
///     isCertificationRemoved, isConformanceRemoved - the answers of PDFOCRApplyProcessor, read from
///     its report, not decided again).
///   - A gate is never a question: the batch reports the file as skipped with getGateText, an
///     assistant gets the refusal (its host has asked for the owner password before, as for every
///     tool that changes a document).
///
/// THE PERSPECTIVE (finding F-2 of stage O4, SECURITY_TODO 108): the check of the corners of every
/// page is the one of PDFOCRRun::start (pdfocrrun.h) and of PDFOCRPagePreparer::preprocess (the bound
/// J-3 before the image is allocated, R13a-1) - this run adds nothing.
///
/// THE MODELS (R13a-5): start() is refused with the sentence of PDFOCRRuntime::getRecognitionStartRefusal
/// while an import or a removal of models runs - before its lease and before any part starts.
///
/// FILES (documentFileName, exports): all targets of one run are ONE commit, the two-phase
/// pattern of PDFOCRExportJob - each written under a temporary name beside its target in the thread
/// of the work, renamed at the end, a replaced file kept until all are in place; a failure, a stop
/// or the end of the owner leaves no new file and every old file as it was. A target that exists
/// and may not be replaced is left out and named in keptFiles (the rename refuses an existing
/// target, so a file that appeared after the plan is not replaced either). A target that is a
/// folder, read-only or a link (a symbolic link, also a dangling one, or a junction) fails the run
/// before the recognition, and a link again at the commit (PDFOCRBatchCommit, PDFFileRename).
///
/// STOP: stop() returns at once. During the preparation and the recognition it stops PDFOCRRun;
/// during the write it cancels the work. The result is Canceled, with the records of the pages,
/// NO document, NO text and NO file. A new start is refused (Busy) until finished was emitted.
///
/// THE END OF THE OWNER: the destructor and abandon() (called by an owner that is retired but not
/// deleted yet) release the job (PDFOCRRun::abandon), cancel the works, remove the files that were
/// not committed and emit nothing; no wait. A file that was committed stays. stop() is no way to
/// end an owner: a stopped run goes on until its workers end and reports then.
///
/// PROGRESS: getProgress, values, polled by the owner (no signal per page). finished(result) is
/// emitted once per started run, last.
///
/// WHAT STAGE O7 CALLS: the MCP host creates one PDFOCRHeadlessRun per call in its GUI thread
/// (child of the job of the call), fills the request from the parameters of the action (the table
/// of ocr_k9_state.md 9) with the environment and the facts of the tab, Output::TextLayer with an
/// empty documentFileName (the returned document goes to the commit of the shell: keep, save_copy,
/// overwrite) or Output::Text, and answers the call in the slot of finished. No batch, no model
/// download and no model management for an assistant (decision 7).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessRun : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRHeadlessRun(PDFOCRRuntime* runtime, QObject* parent);
    virtual ~PDFOCRHeadlessRun() override;

    static constexpr qint64 MAXIMUM_TEXT_SIZE = qint64(64) << 20;

    /// Most exports of one request (one per format)
    static constexpr int MAXIMUM_EXPORTS = 4;

    /// THE ONE RULE of the compression of a run without a review (owner 2026-12-16): nothing
    /// lossy is written unseen, so only Off and Lossless. Built in O1 (the panels of O6 / O7 ask it).
    static bool isCompressionModeAllowed(PDFOCRCompressionMode mode);

    /// The rule for a whole request: the compression of the write is allowed, and the
    /// configuration carries no lossy mode either (it is never used for the write - a lossy mode
    /// there is a request that was put together wrong, for example from a stored configuration)
    static bool isCompressionAllowed(const PDFOCRHeadlessRequest& request);

    /// THE ONE GATE OF A WRITE (stage O6; built by K12): None, ModifyNotPermitted (the facts do not
    /// allow a change of the document, Table 22 bit 4) or CertifiedNoChanges (Table 257, /P 1). A
    /// document that forbids copying is NOT refused here: its text stays inside of the copy.
    static PDFOCRHeadlessGate getTextLayerGate(const PDFOCRDocumentFacts& facts);

    /// THE ONE GATE OF TEXT THAT LEAVES THE DOCUMENT (stage O6; built by K12; SECURITY_TODO 95):
    /// None or CopyNotPermitted (Table 22 bit 5) - for Output::Text, Output::ExportsOnly and every
    /// export of a request
    static PDFOCRHeadlessGate getTextGate(const PDFOCRDocumentFacts& facts);

    /// The gate of the output of a request alone: getTextLayerGate for TextLayer, getTextGate for
    /// Text and ExportsOnly; a request with exports also needs getTextGate (the first refusing gate)
    static PDFOCRHeadlessGate getOutputGate(const PDFOCRHeadlessRequest& request);

    /// One sentence for the user (a row of the batch, the refusal of an assistant); empty for None
    static QString getGateText(PDFOCRHeadlessGate gate);

    /// R13a-6: the sentence of PDFOCRHeadlessResult::lossNotes for a signed input whose copy was written
    static QString getSignaturesLostText();

    /// The sentence of PDFOCRHeadlessResult::removedLayerPages (\p pageIndices from 0); empty without a page
    static QString getRemovedLayerText(const std::vector<PDFInteger>& pageIndices);

    /// Every gate of a request without starting anything (GUI thread; reads the registry of the
    /// engines and the model list of the runtime). NotBuilt until BATCHCORE.
    static PDFOCRHeadlessCheck check(const PDFOCRHeadlessRequest& request, const PDFOCRRuntime* runtime);

    PDFOCRPartOutcome start(const PDFOCRHeadlessRequest& request);
    void stop();
    bool isRunning() const;

    /// Gives the run up at once, in any stage and also when stop() was called: nothing is emitted any more, the job is
    /// released, the works are canceled and their files removed, the document is given up. May be called from a slot
    /// this object (or a part of it) is emitting to; the object is then usable for a new start. The lease is returned
    /// by the LAST statement: its slots are foreign code and this object may be gone afterwards. Without a run nothing
    /// happens.
    void abandon();

    /// The progress as values (Idle without a run)
    PDFOCRHeadlessProgress getProgress() const;

Q_SIGNALS:
    void finished(const pdf::PDFOCRHeadlessResult& result);

private:
    /// The stage of a started run
    enum class Stage
    {
        Idle,
        Recognizing,    ///< PDFOCRRun prepares or recognizes
        Writing,        ///< The work of the text layer (and of the file of the PDF) runs
        Exporting,      ///< An export job writes its file
        Collecting      ///< The work of Output::Text runs
    };

    void onRunFinished(const pdf::PDFOCRRunReport& report);
    void onWriteFinished(int generation);
    void onTextFinished(int generation);
    void onExportFinished(const pdf::PDFOCRExportReport& report);

    /// The queued calls: \p runNumber is the run (m_runNumber) they were queued in. A call left behind by a run given up
    /// by abandon() does nothing to the run started after it.
    void onRunFinishedQueued(quint64 runNumber);
    void onNextExportQueued(quint64 runNumber);
    void onStopQueued(quint64 runNumber);

    /// The recognition has ended with \p report: the records, the gate of the failed pages, then the outputs
    void takeRunReport(const PDFOCRRunReport& report);

    /// The write of the text layer (Output::TextLayer) or the next step without it
    void startWrite();

    /// The export of index m_nextExport, or the commit when all are written
    void startNextExport();

    /// The commit of the files and the end of the run
    void commitAndFinish();

    /// The one end of a started run: the parts released, the lease returned, finished(result) last
    void finish(PDFOCRHeadlessResult result);

    /// The end of a stopped run (Canceled, no document, no text, no file)
    void finishCanceled();

    /// The page records and the counts of the result from the state (bounded by the pages of the request)
    void fillRecords(PDFOCRHeadlessResult* result) const;

    /// The parts of the run are given up (no signal of them reaches this object any more)
    void releaseParts();

    QPointer<PDFOCRRuntime> m_runtime;
    PDFOCRHeadlessRequest m_request;
    Stage m_stage = Stage::Idle;
    bool m_isRunning = false;
    bool m_isStarting = false;          ///< Inside start() or stop(): a report of the run delivered now is taken from the event loop
    bool m_isStopping = false;
    bool m_hasLease = false;
    quint64 m_runNumber = 0;            ///< Grows with every started run: the number of the current (or the last) one
    quint64 m_abandonCount = 0;         ///< Grows with abandon(): an end in progress (its lease runs foreign code) sees it and emits nothing
    PDFOCRDocumentState* m_state = nullptr;     ///< A child: the state of the run (its own session)
    PDFOCRRun* m_run = nullptr;                 ///< A child
    PDFOCRTaskRunner* m_runner = nullptr;       ///< A child: the write of the layer, the text
    PDFOCRExportJob* m_exportJob = nullptr;     ///< A child: the running export
    std::shared_ptr<PDFOCRApplyOutcome> m_applyOutcome;     ///< The counter of the written pages of the running write
    std::shared_ptr<std::atomic<int>> m_writePhase;         ///< 0 = writing the layer, 1 = saving the file (set by the work)
    std::shared_ptr<PDFOCRBatchCommit> m_commit;            ///< The files of the run, after the write work
    std::vector<QString> m_exportTemporaryNames;            ///< Per export of the request
    size_t m_nextExport = 0;
    std::optional<PDFOCRRunReport> m_pendingReport;
    PDFOCRHeadlessResult m_result;      ///< What the run has found so far (the records, the document, the facts)
    QElapsedTimer m_timer;
};

}   // namespace pdf

#endif // PDFOCRHEADLESSRUN_H
