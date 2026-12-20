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
#include "pdfocrapplyprocessor.h"
#include "pdfocrcompression.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"

#include <QCoreApplication>
#include <QStringList>

#include <map>
#include <optional>
#include <set>
#include <vector>

namespace pdf
{

/// Why a page the request names is not written (or, for a removal, not changed). The texts of the
/// reasons name nothing but the reason (getSkipReasonText): no recognized word ever leaves the
/// document through them (decision D of the owner)
enum class PDFOCRApplySkipReason
{
    NotRecognized,      ///< The page has no result (not recognized yet, or the recognition of the page was canceled)
    Failed,             ///< The recognition of the page failed
    ExistingText,       ///< The recognition skipped the page: it has text already
    Skipped,            ///< The recognition skipped the page for another reason
    Outdated,           ///< The result does not match the page now (another content, or its fingerprint is not known yet)
    ReviewOnly,         ///< The result is for review and export only
    ExportOnlyEngine,   ///< The engine of the result gives results that can only be exported
    InvalidResult,      ///< The geometry of the result is not valid (PDFOCRValidator)
    NoText,             ///< The result has no word to write
    NoReviewedWord,     ///< "Only reviewed words" is on and no word of the result is reviewed
    InWork,             ///< The page is being recognized (PDFOCRDocumentState::isPageInWork)
    NoOwnLayer          ///< A removal: the page has no text layer from PDF4QT
};

/// A page that is not written, with its reason
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRApplySkippedPage
{
    PDFInteger pageIndex = -1;
    PDFOCRApplySkipReason reason = PDFOCRApplySkipReason::NotRecognized;

    bool operator==(const PDFOCRApplySkippedPage&) const = default;
};

/// What the user asked to write - only what has no other home. The compression of a write and
/// "Keep the review data in the document" are values of the configuration of the session
/// (PDFOCRConfiguration::compression, keepReviewDataInDocument - the values the Output section
/// stores): the planner reads them there, in ONE function (getWriteCompression)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyRequest
{
    PDFOCRToolPlan::Kind kind = PDFOCRToolPlan::Kind::Apply;
    bool onlyReviewedWords = false;     ///< "Only reviewed words" (the storage has the room: PDFOCRSettings::NAME_APPLY_OPTIONS)

    /// Pages the request never writes - neither as checked pages nor when no checked page has a
    /// writable result and every page with a result is taken (frame 94, "Uncheck Page N and Retry":
    /// the page whose write failed). Not stored; a page outside of the document is ignored.
    std::set<PDFInteger> excludedPages;

    bool operator==(const PDFOCRApplyRequest&) const = default;
};

/// What a writing would do, BEFORE it is started: the GUI draws it (the confirm button, the
/// callouts, the Output section) and the tool executes the very same answer
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyForecast
{
    PDFOCRPartOutcome outcome;              ///< Done, or Refused = the gates below (the first gate is the reason)
    std::vector<PDFInteger> pagesToWrite;   ///< By the ONE rule of getPagesToWrite (a removal: the pages whose layer is removed)
    std::vector<PDFInteger> skippedPages;   ///< Review only, stale (Pending or Changed), in the job (PDFOCRDocumentState::isPageInWork), without a result
    QStringList gates;                      ///< Translated reasons why nothing can be written (each one sentence)

    /// The pages of skippedPages with their reasons, in the same order
    std::vector<PDFOCRApplySkippedPage> skipped;

    /// No checked page has a writable result: the pages to write are all pages with a writable
    /// result (frame 89, inventory AP03)
    bool usedAllResults = false;

    /// The pages the request named: the checked pages, or (usedAllResults) the pages with a record
    /// of the session in the held revision
    int requestedPageCount = 0;

    /// The words of the pages to write (an apply): not discarded, written ("only reviewed": the
    /// reviewed ones), to review (PDFOCRReviewCriteria of the session), not reviewed yet
    int wordCount = 0;
    int writtenWordCount = 0;
    int reviewWordCount = 0;
    int unreviewedWordCount = 0;

    /// The recognized words (not discarded) of every page the request named that has a result of the
    /// recognition, written or left out (an apply; R11c-5): the "of N" of "Only reviewed words" -
    /// the pages left out because no word of them is reviewed count too, as on the result card
    int recognizedWordCount = 0;

    /// Pages to write whose text layer from PDF4QT is replaced (by the analysis of the page)
    int replacedLayerCount = 0;

    /// The document does not allow changes (ISO 32000-2, Table 22, bit 4, by the permissions of the
    /// tab): a FACT, no gate - the run of the shell asks for the owner password as for every other
    /// tool (PDFDocumentToolOcr::getRequiredPermissions; owner 2026-11-08), the plan of this
    /// revision is never run after the unlock (a new revision, its ticket)
    bool isModifyPermissionMissing = false;
};

/// THE WORK OF A PLAN OF THE TOOL (PDFOCRToolPlan::work): plain data made in the GUI thread by
/// createPlan; the run only reads it
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyWork
{
    /// The facts of the held revision at the planning (permissions of the tab, certification,
    /// signatures, conformance, tagging)
    PDFOCRDocumentFacts facts;

    /// What the planning has promised (pages, skipped pages, counts)
    PDFOCRApplyForecast forecast;

    /// An apply: the plan of PDFOCRApplyProcessor with the copies of the results of the pages to
    /// write, their analyses and their known fingerprints
    PDFOCRApplyProcessor::Plan processorPlan;

    /// The compression of the write (PDFOCRApplyPlanner::getWriteCompression of the configuration;
    /// Off or Lossless in stage O2)
    PDFOCRCompressionSettings compression;

    /// "Keep the review data in the document" of the configuration
    bool keepReviewData = false;

    /// "Only reviewed words" was on
    bool onlyReviewedWords = false;

    /// A removal: the pages to write whose result matched its page in the held revision (a result
    /// Done or NoText, getResultMatch Matching), ascending. Only the results of these pages are bound
    /// to the content without the layer (the outcome, PDFOCRDocumentState::setRemovedRevision): a
    /// result that did not match (Changed, Pending) was recognized on other content and stays what
    /// it was
    std::vector<PDFInteger> matchingPages;
};

/// THE CONFIRMATION OF A LOSSY COMPRESSION (stage O4; frames convert-ocr-compression, -preview and
/// -confirmed): what the user confirmed in the preview by "Confirm for N Pages" - the settings of
/// the compression of that moment (with the images excluded in the preview) and the pages that
/// were to be written. A VALUE in the revision data of the state
/// (PDFOCRDocumentState::getRevisionData<PDFOCRCompressionConfirmation>), written only by
/// PDFOCRApplyPlanner::confirmCompression and read only by PDFOCRApplyPlanner::isCompressionConfirmed.
///
/// It COVERS a write when its settings are EQUAL to the settings of the write (every value,
/// the excluded images in their order too) and EVERY page to write was among the confirmed pages
/// (fewer pages are covered: the user saw more than is written; a page that was not among them
/// is not). What loses it: any change of a value of the compression or of the excluded images, a
/// page to write that was not confirmed (a page checked or recognized after the confirmation),
/// and every new revision (the state drops its revision data: the images are other objects). What
/// does NOT lose it: a correction of a word, a review mark, the checked pages getting fewer - the
/// images of the pages are the same.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCompressionConfirmation
{
    bool isConfirmed = false;
    PDFOCRCompressionSettings settings;
    std::set<PDFInteger> pages;

    bool covers(const PDFOCRCompressionSettings& writeSettings, const std::vector<PDFInteger>& pagesToWrite) const;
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
/// The gates come back as reasons, never as a message box: certification, an export-only engine,
/// nothing writable. The permission Modify is no gate: the forecast reports it as a fact
/// (isModifyPermissionMissing) and the run of the shell asks for the owner password. The OUTPUT of
/// a writing (keep in the tab / save as a copy / overwrite) is not decided here: it is the result
/// dialog of the shell. The compression and "Keep the review data" of a write are those of the
/// configuration of the session (getWriteCompression; see PDFOCRApplyRequest).
///
/// createPlan() makes the immutable PDFOCRToolPlan of ONE run with the ticket of the held revision,
/// the kind of the request, its parameter mode (PDFDocumentToolOcr::getModeOf) and a new
/// PDFOCRApplyOutcome; the page keeps the outcome and hands the plan to the shell by
/// PDFAppToolRunEnvironment::runTool, with the activity Applying. In the slot of the shell's result:
/// when the tab got the written document as its new version, the page calls
/// PDFOCRDocumentState::setAppliedRevision with the fingerprints of the outcome - one call, no
/// window for the page pass - otherwise setActivity(None). A REMOVAL fills the outcome with the
/// fingerprints of the pages it changed whose result matched the page in the planned revision
/// (PDFOCRApplyWork::matchingPages): when the tab got its document, the page takes it by
/// PDFOCRDocumentState::setRemovedRevision - the results of those pages match their content again
/// (the content they were recognized on) and are NOT applied (their text is not in the document);
/// every other result stays what it was; the activity ends in the same call.
///
/// PURE FUNCTIONS of the state (GUI thread, no file, no thread). Bounds: linear in the pages with a
/// result.
///
/// THE RULE OF THE PAGES (stage O2). An apply: a checked page is written when it is not in work,
/// its result is Done or NoText, matches its page (getResultMatch Matching, not Stale), is not for
/// review only, is not of an export-only engine, has a valid geometry, and has a usable word to
/// write ("only reviewed words": a reviewed one) - or has none and the page carries a text layer
/// from PDF4QT by its analysis (the writer removes the obsolete layer, AT-18). When no checked page
/// is written, every page with a record of the session in the held revision is taken instead
/// (usedAllResults). A removal: a checked page, which is not in work and whose analysis does not
/// say it has no layer from PDF4QT (a page not analyzed yet is tried; the run counts a page without
/// the layer, it is no error). Each page that is not written is skipped with its reason.
///
/// The gates, in their order: no held revision; an apply on a document certified without permitted
/// changes (ISO 32000-2, 12.8.2.2, Table 257, /P 1), a removal on any certified document; nothing
/// to write. The compression of a write is a mode PDFOCRHeadlessRun::isCompressionModeAllowed
/// accepts, or Off (owner decision E: Off and Lossless only in stage O2, the lossy modes and their
/// preview are stage O4; getWriteCompression).
///
/// "Only reviewed words" in stage O2: nothing is reviewed before stage O3 (every recognized word is
/// Unreviewed), so with the option on no page has a word to write and the apply is refused with
/// getNoReviewedWordText - unless a page loses its obsolete layer.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyPlanner
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFOCRApplyPlanner)

public:
    PDFOCRApplyPlanner() = delete;

    static std::vector<PDFInteger> getPagesToWrite(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);
    static PDFOCRApplyForecast forecast(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);

    /// The plan of one run; Kind::None when the forecast is not Done. The work of the plan is a
    /// PDFOCRApplyWork.
    static PDFOCRToolPlan createPlan(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);

    /// THE ONE HOME of the compression of a write: the compression of \p configuration when
    /// PDFOCRHeadlessRun::isCompressionModeAllowed accepts its mode, otherwise Off (decision E)
    static PDFOCRCompressionSettings getWriteCompression(const PDFOCRConfiguration& configuration);

    // THE GATE OF A LOSSY COMPRESSION (stage O4; see PDFOCRCompressionConfirmation). K11 built
    // the value and the rule; THE PACKAGE OF THE OUTPUT switches the write over to them, in two
    // places of pdfocrapplyplan.cpp and nowhere else: the forecast gets the gate
    // getCompressionNotConfirmedText when !isCompressionConfirmed(state, compression of the
    // configuration, its pagesToWrite) - after the gates of the certification, before "nothing to
    // write" - and createPlan takes getConfirmedWriteCompression(state, pages to write) in place
    // of getWriteCompression(configuration). PDFOCRHeadlessRun::isCompressionModeAllowed stays
    // what it is (the headless run has no preview: no lossy mode there).

    /// "Confirm for N Pages": stores the confirmation of \p settings for the pages \p request
    /// writes now (getPagesToWrite) in the revision data of the state. Refused - nothing is stored -
    /// without a revision, for settings that are not lossy or not valid
    /// (PDFOCRCompressionSettings::validate), and when no page would be written. \p pageCount (may
    /// be nullptr) gets the count of the confirmed pages.
    static PDFOCRPartOutcome confirmCompression(PDFOCRDocumentState* state,
                                                const PDFOCRApplyRequest& request,
                                                const PDFOCRCompressionSettings& settings,
                                                int* pageCount);

    /// The confirmation is forgotten (the mode switched away from a lossy one may keep it: it
    /// covers nothing then; this is for an explicit "confirm again")
    static void clearCompressionConfirmation(PDFOCRDocumentState* state);

    /// A write of \p pagesToWrite with \p settings needs no (further) confirmation: the settings
    /// are not lossy, or the kept confirmation covers them. Linear in the pages to write
    /// (logarithmic each).
    static bool isCompressionConfirmed(const PDFOCRDocumentState* state,
                                       const PDFOCRCompressionSettings& settings,
                                       const std::vector<PDFInteger>& pagesToWrite);

    /// The count of the confirmed pages when the kept confirmation covers that write, else 0 (the
    /// row "Confirmed in the preview for N pages")
    static int getConfirmedPageCount(const PDFOCRDocumentState* state,
                                     const PDFOCRCompressionSettings& settings,
                                     const std::vector<PDFInteger>& pagesToWrite);

    /// The compression a write of \p pagesToWrite uses: the compression of the configuration of
    /// the session when it is Off or lossless, or lossy and confirmed for these pages; otherwise
    /// Off (the gate of the forecast has refused that write before)
    static PDFOCRCompressionSettings getConfirmedWriteCompression(const PDFOCRDocumentState* state,
                                                                  const std::vector<PDFInteger>& pagesToWrite);

    /// "Apply to PDF: the lossy compression must be checked and confirmed in the preview first"
    /// is the status of the page (its prefix is the page's); this is the sentence of the gate
    static QString getCompressionNotConfirmedText();

    /// The refusal of confirmCompression for settings that are not lossy
    static QString getCompressionNotLossyText();

    /// The text of a reason ("existing text"), lower case, to follow the page numbers
    static QString getSkipReasonText(PDFOCRApplySkipReason reason);

    /// The texts of the gates (each one sentence)
    static QString getNoDocumentText();
    static QString getNotPermittedText();
    static QString getCertifiedNoChangesText();
    static QString getCertifiedRemovalText();
    static QString getCompressionNotAllowedText();
    static QString getNothingToWriteText();
    static QString getNoReviewedWordText();
    static QString getNoLayerToRemoveText();
};

/// THE FORECAST KEPT BETWEEN THE CHANGES (stage O3, R11a-4): the same answer as
/// PDFOCRApplyPlanner::forecast, but the decision and the word counts of a page are computed only
/// when the page changed since the last call (invalidatePage) - a review command changes one page,
/// so no command walks the words of all pages. The selection of the pages (the checked pages, else
/// all records) is made from the kept decisions at every call (linear in the pages, no word). The
/// kept data are dropped by invalidateAll, by another revision of the state and by another
/// request. The owner (the workspace of the page) invalidates: a page whose result, analysis,
/// fingerprint, match or in-work state changed; all pages on a change of the criteria of the review
/// or of the records (pagesChanged). Thread: the thread of the state (GUI).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRApplyForecastCache
{
public:
    explicit PDFOCRApplyForecastCache() = default;

    void invalidatePage(PDFInteger pageIndex);
    void invalidateAll();

    /// The forecast of \p request over \p state (PDFOCRApplyPlanner::forecast)
    PDFOCRApplyForecast getForecast(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);

    /// How many pages were decided and counted since the cache was made (a test counts the work of
    /// the changes)
    qint64 getComputedPageCount() const { return m_computedPageCount; }

    /// What the forecast keeps of one page
    struct PageForecast
    {
        bool isWritten = false;                 ///< No skip reason (written, or removed for a removal)
        PDFOCRApplySkipReason reason = PDFOCRApplySkipReason::NotRecognized;
        int wordCount = 0;
        int writtenWordCount = 0;
        int reviewWordCount = 0;
        int unreviewedWordCount = 0;
        int recognizedWordCount = 0;            ///< PDFOCRApplyForecast::recognizedWordCount of the page
        bool replacesLayer = false;
    };

private:
    const PageForecast& getPage(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, PDFInteger pageIndex);

    std::map<PDFInteger, PageForecast> m_pages;
    std::set<PDFInteger> m_oldPages;
    std::optional<PDFOCRReviewCriteria> m_criteria;    ///< Made once per getForecast, when a page is computed
    quint64 m_revision = 0;
    bool m_hasRequest = false;
    PDFOCRApplyRequest m_request;
    qint64 m_computedPageCount = 0;
};

}   // namespace pdf

#endif // PDFOCRAPPLYPLAN_H
