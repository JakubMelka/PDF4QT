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

#ifndef PDFOCRDOCUMENTSTATE_H
#define PDFOCRDOCUMENTSTATE_H

#include "pdfglobal.h"
#include "pdfocrapplyprocessor.h"
#include "pdfocrenvironment.h"
#include "pdfocrmodel.h"
#include "pdfocrsession.h"

#include <QObject>

#include <any>
#include <map>
#include <set>
#include <typeindex>
#include <vector>

namespace pdf
{

/// The phase of the tool (navrh.md 3.2): ONE state of the core, which the page of the tool reads
/// for its confirm button, its status text and what it allows. Setup and Result are derived
/// (results exist or not); the other four are the activity a part of the core has set.
enum class PDFOCRPhase
{
    Setup,          ///< No result yet: "Recognize N Pages"
    Preparing,      ///< The models and the fingerprints of a run are being prepared: "Stop (0/N)"
    Recognizing,    ///< A job runs: "Stop (n/N)"
    Stopping,       ///< The job was asked to stop and finishes its pages: "Stopping…"
    Result,         ///< Results exist and nothing runs: "Apply to PDF"
    Applying        ///< The text layer is written or removed: "Stop (n/N)" of the shell's run
};

/// What a part of the core does with the document now (set by the part that does it: the run in
/// stage O2, the rerun in stage O3, the apply and the removal in stage O2). The transitions of the
/// design (navrh.md 3.2) are the only ones PDFOCRDocumentState::setActivity takes:
///
///     None        -> Preparing (a run prepares its models and fingerprints)
///     None        -> Recognizing (a rerun of stage O3, whose job needs no preparation)
///     None        -> Applying (the apply or the removal of the text layer through the shell)
///     Preparing   -> Recognizing, Stopping, None (the start failed or was canceled)
///     Recognizing -> Stopping, None (the job ended)
///     Stopping    -> None
///     Applying    -> None (the shell's run ended: PDFOCRDocumentState::setAppliedRevision, or
///                    setActivity(None) when nothing was committed)
enum class PDFOCRActivity
{
    None,
    Preparing,
    Recognizing,
    Stopping,
    Applying
};

/// The facts of the document, which decide what the tool may do with it (SH01 of the inventory).
/// The application fills them from the tab: the permissions are those of the tab (an unlocked owner
/// password), not only those of the security handler of the file. The defaults grant nothing: a
/// caller, which forgot the facts, gets a tool that may neither write nor give the text away.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRDocumentFacts
{
    QString fileName;                   ///< The file of the document; empty for an unsaved one
    bool canModify = false;             ///< ISO 32000-2, Table 22, bit 4
    bool canCopyContent = false;        ///< Table 22, bit 5
    bool hasSignatures = false;
    bool isEncrypted = false;
    bool isTagged = false;
    PDFOCRApplyProcessor::CertificationPermissions certificationPermissions = PDFOCRApplyProcessor::CertificationPermissions::NotCertified;
    QStringList conformanceDeclarations;

    /// The facts read from the document alone (PDFOCRApplyProcessor::createContext); the caller
    /// overrides the two permissions by those of its tab
    static PDFOCRDocumentFacts create(const PDFDocument* document, const QString& fileName);

    /// The context of the apply processor with these facts
    PDFOCRApplyProcessor::Context createContext(const PDFDocument* document) const;

    bool operator==(const PDFOCRDocumentFacts&) const = default;
};

/// Says which revision something was planned on. EVERY plan of the tool (the plan of a run, of an
/// apply, of a removal, of an export) starts with a ticket; nothing planned on an old revision is
/// ever executed - PDFOCRDocumentState::checkPlanTicket and PDFDocumentToolOcr refuse it.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRPlanTicket
{
    quint64 revision = 0;               ///< PDFOCRDocumentState::getRevision at the planning; 0 = no plan
    PDFDocumentPointer document;        ///< The document of that revision (shared ownership)

    bool isValid() const { return revision != 0 && document; }

    /// The ticket was made on exactly this document object (the snapshot of a run of the shell)
    bool isOfDocument(const PDFDocument* snapshot) const { return isValid() && document.data() == snapshot; }
};

/// What a new revision did to the state (PDFOCRDocumentState::setRevision, setAppliedRevision)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRevisionChange
{
    quint64 revision = 0;                   ///< The new revision
    std::vector<PDFInteger> pendingPages;   ///< Pages with a result, which wait for the fingerprint of their page in the new revision
    std::vector<PDFInteger> droppedPages;   ///< Pages with a result, which the new revision does not have any more: their results are PARKED (kept, not shown), not erased
    std::vector<PDFInteger> appliedPages;   ///< setAppliedRevision: the written pages, whose results match the new revision at once
    int discardedResults = 0;               ///< Parked results removed for good above PDFOCRDocumentState::MaximumParkedResults
};

/// What blocks a leave of the tool (requirement W18)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRLeaveBlock
{
    bool hasUnsavedResults = false;     ///< PDFOCRDocumentState::hasUnsavedWork: results or corrections, which are neither in a project file nor whole in the document
    bool isRecognizing = false;         ///< A run is prepared, runs or stops
    bool isApplying = false;            ///< The text layer is being written or removed

    bool isAny() const { return hasUnsavedResults || isRecognizing || isApplying; }
};

/// THE WORKING STATE OF ONE DOCUMENT IN THE TOOL (requirement W01, with W11 and W18): what the old
/// dialog kept in forty members. One object per open tool, in the thread of the GUI, without a
/// widget; the parts of the core and of the page read it and report by its signals. It computes
/// nothing off the thread itself and it never asks: the page pass, the run, the apply (stage O2)
/// work through their own runners and hand their results in here.
///
/// What it holds:
///   - THE HELD REVISION (W11): the environment (the document with its own caches) and a revision
///     number, which grows with every setRevision. Everything computed off the thread carries the
///     number of the revision it was computed for and is REFUSED here for another one (a late
///     result of an old revision is dropped: the setters return false and change nothing);
///   - the session (results, corrections, Undo, the configuration, the page exceptions and regions);
///   - the caches of the revision: the analysis and the fingerprint of each page the page pass has
///     visited, the fingerprint of the document;
///   - the checked pages;
///   - the activity and the phase derived from it;
///   - the data of the parts of later stages (getRevisionData / getSessionData): each part keeps
///     its own plain struct here - the masked and review-only pages of a run, the previous page
///     states and the kept results (run, O2), the candidates and the rerun target (reruns, O3), the
///     pages with an exception switched on, the confirmed compression with its excluded images and
///     the project file (O4) - without a change of this class.
///
/// A NEW REVISION (setRevision; the tab got a new version of its document): the owner has stopped
/// its jobs before (PDFOCRRuntime::releaseJob). The caches, the pages in work and the revision data
/// of the parts are dropped. A RESULT FOLLOWS THE CONTENT OF ITS PAGE, NOT ITS INDEX, and is never
/// erased by a new revision:
///   - a result whose index the new revision does not have is PARKED: kept with its history in the
///     session under a parking index (isParkingIndex, below -1), not shown, not a result of the
///     phase (getResultPages, hasResults leave it out), counted by getParkedResultCount;
///   - every other result WAITS for the fingerprint of its page (getResultMatch Pending). When the
///     page pass delivers it (setPageFingerprint), an equal fingerprint keeps the result as it is
///     (Matching); another one - or a fingerprint that failed - marks it outdated and for review
///     and export only (Changed: PDFOCRPageState::Stale, reviewOnly), as a project loaded over a
///     changed document;
///   - a Changed or parked result MOVES to any page of the held revision whose delivered
///     fingerprint equals its own and which has no Matching result (a page inserted or removed in
///     front, pages swapped, the Undo of the tab): its page index is rewritten, its history kept,
///     its marks undone (Matching). A Changed result at the target index is parked in its place.
///     A duplicated page gets no copy: the first page with the content keeps the result.
/// A result that is Pending or Changed is never written: the planning of an apply (stage O2) takes
/// only Matching results. At most MaximumParkedResults results are parked (the user's work: none
/// is dropped below the bound); above it the result parked first is removed for good with its
/// history (PDFOCRRevisionChange::discardedResults) - the results of pages the document has not
/// had for ten thousand parkings.
///
/// THE REVISION OF THE OWN APPLY (setAppliedRevision): the apply part calls it in the slot of the
/// shell's result instead of setRevision, with the fingerprints the written pages have in the new
/// document (PDFOCRApplyOutcome of pdfdocumenttool_ocr.h). Inside one call - no window for the
/// page pass - the written pages are rebound to their new fingerprints and Matching, the results
/// are marked applied and the activity Applying ends.
///
/// PAGES IN WORK (setPagesInWork): the run and the rerun publish the pages their job recognizes, so
/// the apply planner, the review and region edits and the page pass can leave them alone without
/// knowing the run (isPageInWork). Cleared by every new revision.
///
/// THE RULE OF A CHANGE FROM OUTSIDE is one function, refusesOutsideChanges (owner 2026-12-16:
/// while a recognition is prepared or runs, while the apply runs, and while the state holds
/// results that are not applied, a change of the document from outside - an assistant, the
/// automatic reload - is refused or deferred). Results that are applied AND match the held
/// revision do not refuse; a result that is Pending or Changed (Stale) does, also after an apply:
/// it is review data of the user, which is in no document (coordinator 2026-12-17). Parked results
/// do not refuse: a change from outside cannot lose them. The page answers hasUnsavedWork and
/// isDocumentReloadDeferred with it and an assistant's change of the document is refused by it.
///
/// THE REVIEW AND THE APPLIED RESULTS (stage O3): EVERY change of the record of a page of the held
/// revision makes the results unapplied again (hasUnappliedResults) - a command of the review
/// (PDFOCRReviewCursor::execute), a special edit, Replace All, and also an Undo or a Redo of the
/// session. An Undo back to the content, which was written, does NOT make them applied again: the
/// state compares no contents, the page is planned and written again. An Undo or a Redo never
/// changes the binding of a record to its page: the record keeps the fingerprint of the content of
/// now (after an apply: of the written content; PDFOCRSession::applyStep keeps it), so the page stays
/// a page to write and matches the next revision. What changes no record changes nothing here:
/// a move of the cursor of the review, Skip, the filter, a refused command, a confirmation of a
/// confirmed word, a user word added to the configuration. While the text layer is written
/// (Applying) no page can be edited and no step undone (PDFOCRReviewEdits), so the results the
/// apply marks applied are the results it wrote.
///
/// THE UNSAVED WORK (stage O4, frames convert-ocr-project-replace and -leave; owner 2026-12-19) has
/// ONE home, hasUnsavedWork: the work is unsaved when a result or a correction is newer than the
/// last save of a project; it is NOT unsaved when everything was written into the PDF by Apply and
/// nothing changed since. The leave of the tool, the load of a project over the work and the
/// "Save Project" of the leave all ask this one function. What it means:
///   - THE WORK is the records of the session WITH A RESULT (also outdated and parked ones): the
///     recognized text, every correction and review mark of it, the regions and the page exception
///     of a recognized page. The common settings, the checked pages, the regions and exceptions of
///     pages without a result are NOT work: nothing was recognized with them yet.
///   - a record is SAFE when it is in a project file (saved by endWorkSave, or loaded by
///     setProjectResults) or WHOLE in the held document (written by setAppliedRevision with the
///     whole text, read from the own layer of the page - markResultsApplied, markPageWritten - and
///     still Matching its page: a record that is Pending, Changed or parked is not in the held
///     document). The work is unsaved when a record is not safe.
///   - EVERY change of a record ends both: a new result of the page, a command of the review, a
///     region of a recognized page, an Undo or a Redo (an Undo back to the saved or written
///     content stays unsaved: the state compares no contents, as for the applied results), a
///     replacement in all pages. An apply that writes only the reviewed words does not make its
///     pages safe; a removal of the text layer ends "written" for its pages.
///   - a record keeps what it is when it moves to another index (parked, placed at the page with
///     its content).
///   - A SAVE TAKES TIME (PDFOCRProjectJob writes off the thread): beginWorkSave is called when the
///     project is made from the session, endWorkSave when the file is written; a record that
///     changed in between stays unsaved.
/// The unapplied results (refusesOutsideChanges) are another question - "is it in the document" -
/// and stay as they are: a loaded project is saved AND unapplied, a written document is applied
/// and not unsaved, an apply of the reviewed words only is applied and unsaved.
///
/// Budget: per page of the document the state keeps at most one analysis (rectangles of the text,
/// the annotations and the redactions: bounded by PDFOCRPagePreparer), one fingerprint of 32
/// bytes and one flag; the results live in the session (bounded by pdfocrmodel.h: 200 000 words
/// per page), the parked ones too (at most MaximumParkedResults). No function is linear in the page
/// count except setRevision, setAppliedRevision and the session's own bulk signal; a delivered
/// fingerprint looks up the results by their fingerprint (logarithmic) and moves each result at
/// most once per revision; getPhase, refusesOutsideChanges and hasUnsavedWork are constant (the
/// unsaved records are kept as a set, changed by the record an event touches; endWorkSave and
/// setProjectResults are linear in the results).
///
/// The destructor touches nothing but its own members (its children, the session, die with it).
///
/// Thread: one thread (GUI). Signals: emitted last; a slot may not delete the state.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRDocumentState : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRDocumentState(QObject* parent);
    virtual ~PDFOCRDocumentState() override;

    // ------------------------------------------------------------------ the held revision

    /// The number of the held revision; 0 = none yet
    quint64 getRevision() const { return m_revision; }
    bool isCurrentRevision(quint64 revision) const { return revision != 0 && revision == m_revision; }

    /// The environment of the held revision (nullptr before the first setRevision)
    const PDFOCRRevisionEnvironmentPointer& getEnvironment() const { return m_environment; }
    const PDFOCRDocumentFacts& getFacts() const { return m_facts; }
    PDFInteger getPageCount() const { return m_pageCount; }

    /// Takes a new revision (see the class). \p environment nullptr is refused (the change has
    /// revision 0 and nothing changes). The activity Preparing, Recognizing or Stopping ends (the
    /// owner has released its jobs); Applying stays - the apply ends it (setAppliedRevision or
    /// setActivity(None)), the shell may still be committing.
    PDFOCRRevisionChange setRevision(PDFOCRRevisionEnvironmentPointer environment, const PDFOCRDocumentFacts& facts);

    /// Takes the revision the own apply has written (see the class): as setRevision, and in the
    /// same call every page of \p writtenFingerprints (index -> its fingerprint in the new
    /// document), which is in the new revision and has a result, gets that fingerprint
    /// (PDFOCRSession::rebindPageFingerprints, its outdated marks undone) and is Matching; the
    /// results are marked applied; the activity becomes None. Pages without a result are ignored.
    PDFOCRRevisionChange setAppliedRevision(PDFOCRRevisionEnvironmentPointer environment,
                                            const PDFOCRDocumentFacts& facts,
                                            const std::map<PDFInteger, QByteArray>& writtenFingerprints);

    /// The same, saying what was written (stage O4, the unsaved work of the class):
    /// \p isTextWrittenWhole false = only a part of the text of the pages is in the document now
    /// (the apply of the reviewed words only), so the written pages are applied but not safe. The
    /// overload without it means the whole text.
    PDFOCRRevisionChange setAppliedRevision(PDFOCRRevisionEnvironmentPointer environment,
                                            const PDFOCRDocumentFacts& facts,
                                            const std::map<PDFInteger, QByteArray>& writtenFingerprints,
                                            bool isTextWrittenWhole);

    /// THE WORK OF A PROJECT FILE BECOMES THE WORK OF THE STATE (stage O4, PDFOCRProjectJob::load;
    /// the ONE way a project gets in): the session takes the configuration, the page exceptions
    /// and the records of \p pages (those \p project has; negative indices are left out) in place
    /// of everything it had - PDFOCRSession::loadProject, its history cleared. Then, in the same
    /// call, by the rules of a new revision: a result of a page the held revision has WAITS for
    /// the fingerprint of its page (Pending) and is compared with it at once when the page pass
    /// has delivered it already (Matching, or Changed: outdated, for review and export only); a
    /// result beyond the pages of the document is PARKED and looks for a page with its content; a
    /// record without a result beyond the pages is dropped. The old matches, marks, parked results
    /// and a running save (beginWorkSave) are forgotten. The loaded work is SAVED (it is in the
    /// file) and NOT applied.
    /// Refused - the change has revision 0, nothing changes - without a revision and while the
    /// activity is not None. The caller has validated \p project (an untrusted file: see
    /// PDFOCRProjectJob) and asked about the unsaved work it replaces (hasUnsavedWork).
    /// \returns the held revision, the pages still Pending, the parked pages (droppedPages), the
    /// parked results removed above the bound. Linear in the records of the project.
    PDFOCRRevisionChange setProjectResults(const PDFOCRProject& project, const std::vector<PDFInteger>& pages);

    /// Takes the revision the own removal of the text layer has written: as setAppliedRevision -
    /// every page of \p changedFingerprints (index -> its fingerprint without the layer), which has
    /// a result, gets that fingerprint and is Matching (its content is the content it was recognized
    /// on), the activity becomes None - but the results are NOT marked applied: their text is not
    /// in the document any more, they can be written again
    PDFOCRRevisionChange setRemovedRevision(PDFOCRRevisionEnvironmentPointer environment,
                                            const PDFOCRDocumentFacts& facts,
                                            const std::map<PDFInteger, QByteArray>& changedFingerprints);

    /// A parking index of the session holds a result no page of the held revision has (see the class)
    static bool isParkingIndex(PDFInteger index) { return index < -1; }
    int getParkedResultCount() const { return int(m_parked.size()); }
    static constexpr int MaximumParkedResults = 10000;

    /// A ticket of the held revision for a plan; invalid without a revision
    PDFOCRPlanTicket createPlanTicket() const;

    /// The plan may be executed now: its ticket is of the held revision. \p reason gets the
    /// translated text of the refusal (the user plans again).
    bool checkPlanTicket(const PDFOCRPlanTicket& ticket, QString* reason) const;

    /// The text of a plan of another revision
    static QString getStalePlanText();

    // ------------------------------------------------------------------ the session

    /// The session (never null; a child). It also holds the parked results under parking indices:
    /// a part iterates getResultPages, never all records of the session.
    PDFOCRSession* getSession() const { return m_session; }

    /// A page of the held revision has a result the user can review, export or lose (Done,
    /// NoText, or one marked outdated); constant. Parked results are not counted.
    bool hasResults() const { return !m_resultPages.empty(); }
    const std::set<PDFInteger>& getResultPages() const { return m_resultPages; }

    // ------------------------------------------------------------------ computed data of the revision

    /// Results of work off the thread. Each is taken only for the held revision: \returns false
    /// and changes nothing for another one or for a page outside of the document.
    bool setPageAnalysis(quint64 revision, PDFInteger pageIndex, PDFOCRPageAnalysis analysis);
    bool setPageFingerprint(quint64 revision, PDFInteger pageIndex, const QByteArray& fingerprint);
    bool setDocumentFingerprint(quint64 revision, const QByteArray& fingerprint);

    /// A page result of a job; it becomes the result of the page (PDFOCRSession::setPageResult)
    bool setPageResult(quint64 revision, PDFOCRPageResult result);

    /// nullptr / empty = not computed yet for this revision
    const PDFOCRPageAnalysis* getPageAnalysis(PDFInteger pageIndex) const;
    QByteArray getPageFingerprint(PDFInteger pageIndex) const;
    const QByteArray& getDocumentFingerprint() const { return m_documentFingerprint; }
    const std::map<PDFInteger, PDFOCRPageAnalysis>& getPageAnalyses() const { return m_analyses; }
    const std::map<PDFInteger, QByteArray>& getPageFingerprints() const { return m_fingerprints; }

    /// How the result of a page stands against the held revision
    enum class ResultMatch
    {
        Matching,   ///< Recognized on this content of the page (or the page has no result)
        Pending,    ///< A result of an older revision, the fingerprint of the page is not known yet
        Changed     ///< The page has another content now: the result is outdated, for review and export only
    };
    ResultMatch getResultMatch(PDFInteger pageIndex) const;

    // ------------------------------------------------------------------ the pages in work

    /// The pages the job of the run or of the rerun recognizes now (see the class), for the held
    /// revision only: \returns false and changes nothing for another revision. Pages outside of the
    /// document are left out; an empty set ends the work. Emits pagesInWorkChanged on a change.
    bool setPagesInWork(quint64 revision, std::set<PDFInteger> pages);

    /// One page of the work is finished (logarithmic, so a run of n pages costs no n^2): as
    /// setPagesInWork with the set without the page. \returns false for another revision.
    bool removePageInWork(quint64 revision, PDFInteger pageIndex);

    bool isPageInWork(PDFInteger pageIndex) const { return m_pagesInWork.count(pageIndex) > 0; }
    const std::set<PDFInteger>& getPagesInWork() const { return m_pagesInWork; }

    // ------------------------------------------------------------------ the checked pages

    const std::set<PDFInteger>& getCheckedPages() const { return m_checkedPages; }

    /// Pages outside of the document are left out
    void setCheckedPages(std::set<PDFInteger> pages);
    void setPageChecked(PDFInteger pageIndex, bool isChecked);

    // ------------------------------------------------------------------ the phase

    PDFOCRActivity getActivity() const { return m_activity; }

    /// Sets the activity by the transitions of PDFOCRActivity. \returns false and changes nothing
    /// for a transition the design does not have (the caller learns that its part is out of step,
    /// for example a stop of a run that has ended); true for an allowed one and for the activity
    /// the state already has.
    bool setActivity(PDFOCRActivity activity);
    static bool isActivityTransitionAllowed(PDFOCRActivity from, PDFOCRActivity to);
    PDFOCRPhase getPhase() const;

    // ------------------------------------------------------------------ leaving and changes from outside

    /// The results were written into the held revision, or read from it (an own layer): nothing
    /// of them is lost by a change of the document. Any later change of a page ends it. The apply
    /// of the tool uses setAppliedRevision instead (its own revision). For the unsaved work it
    /// says that the result taken LAST (setPageResult: the own layer the page pass has just read)
    /// is whole in the document.
    void markResultsApplied();

    // ------------------------------------------------------------------ the unsaved work

    /// THE RULE of the unsaved work (see the class); constant
    bool hasUnsavedWork() const { return !m_unsavedRecords.empty(); }

    /// R12a-2: the changes of the records counted so far (each change the rule above sees: a new
    /// result, a correction, a region or a page setting of a recognized page); never smaller. A
    /// question about the work asked at one count is asked again when the count has moved (the open
    /// of a project asks before its load); constant
    quint64 getRecordChangeCount() const { return m_recordChangeCount; }

    /// The record of the page is work that is neither in a project file nor whole in the held
    /// document (false for a page without a result); logarithmic
    bool isPageWorkUnsaved(PDFInteger pageIndex) const { return m_unsavedRecords.count(pageIndex) > 0; }

    /// A save of a project starts NOW (the project is made from the session in this call of the
    /// caller): \returns the token of the save, never 0. One save at a time: a second call
    /// replaces the first, whose end is then ignored.
    quint64 beginWorkSave();

    /// The save of \p token has ended. \p isSaved: the file was written - every result (also a
    /// parked one) that did not change since beginWorkSave is saved; false: nothing changes.
    /// \returns false and changes nothing for a token that is not the running save (another save
    /// started, a project was loaded, the pages of the session were replaced). Linear in the results.
    bool endWorkSave(quint64 token, bool isSaved);

    /// The whole text of the result of the page is in a PDF outside of a revision of the own apply
    /// (a layer read back from the document; a written copy). \returns false and changes nothing
    /// without a result that matches the page of the held revision. Any later change of the
    /// record ends it.
    bool markPageWritten(PDFInteger pageIndex);

    /// A result is not in the document: not applied, or Pending / Changed against the held
    /// revision (see the rule of a change from outside)
    bool hasUnappliedResults() const { return hasResults() && (!m_areResultsApplied || !m_matches.empty()); }

    PDFOCRLeaveBlock getLeaveBlock() const;

    /// THE RULE of a change of the document from outside (see the class)
    bool refusesOutsideChanges() const;

    // ------------------------------------------------------------------ the data of the parts

    /// The working data of a part: one value of the type per state, created empty at the first
    /// call. T is a plain, default constructible, copyable struct of the header of its part.
    ///
    /// The revision data belong to ONE revision: getRevisionData takes the revision the caller
    /// computed for and returns nullptr for another one (a late result of an old revision lands
    /// nowhere). The pointer is valid only until the next setRevision / setAppliedRevision, which
    /// drop the revision data: a part never keeps it across an event loop.
    ///
    /// The session data live as long as the state; the reference is valid as long as the state.
    template<typename T>
    T* getRevisionData(quint64 revision) { return isCurrentRevision(revision) ? &getData<T>(m_revisionData) : nullptr; }
    template<typename T>
    T& getSessionData() { return getData<T>(m_sessionData); }

    /// The revision data of a part for a reader, which may not create them (stage O4: a pure rule
    /// over a const state): nullptr when the part has stored none for the held revision. The
    /// pointer is valid as long as the one of getRevisionData.
    template<typename T>
    const T* findRevisionData() const
    {
        auto it = m_revisionData.find(std::type_index(typeid(T)));
        return it != m_revisionData.end() ? std::any_cast<T>(&it->second) : nullptr;
    }

Q_SIGNALS:
    /// A new revision is held (setRevision)
    void revisionChanged();

    /// getPhase has changed
    void phaseChanged();

    /// The result, the analysis, the fingerprint or the match of the page has changed
    void pageChanged(qint64 pageIndex);

    /// Many pages have changed (a new revision, a project, a replacement in all pages)
    void pagesChanged();

    void checkedPagesChanged();

    /// getPagesInWork has changed (not emitted by a new revision, which emits revisionChanged)
    void pagesInWorkChanged();

    /// Undo or Redo of the session has changed
    void undoRedoChanged();

private:
    using DataMap = std::map<std::type_index, std::any>;

    template<typename T>
    static T& getData(DataMap& map)
    {
        std::any& slot = map[std::type_index(typeid(T))];
        if (!slot.has_value())
        {
            slot = T();
        }
        return *std::any_cast<T>(&slot);
    }

    void onSessionPageChanged(qint64 pageIndex);
    void onSessionPagesChanged();
    void onSessionUndoRedoChanged();

    /// Keeps m_resultPages true for the page; \returns the phase may have changed
    bool updateResultPage(PDFInteger pageIndex);

    /// The common part of setRevision, setAppliedRevision and setRemovedRevision (\p isApplied: the
    /// results are in the document; \p isTextWrittenWhole: with their whole text)
    PDFOCRRevisionChange takeRevision(PDFOCRRevisionEnvironmentPointer environment,
                                      const PDFOCRDocumentFacts& facts,
                                      const std::map<PDFInteger, QByteArray>* writtenFingerprints,
                                      bool isApplied,
                                      bool isTextWrittenWhole);

    /// THE UNSAVED WORK (see the class). The record at the index is work that is not safe
    bool isRecordUnsaved(PDFInteger index) const;

    /// Keeps m_unsavedRecords true for the index
    void updateUnsavedRecord(PDFInteger index);

    /// The record at the index has changed: it is neither saved nor written any more (the caller
    /// calls updateUnsavedRecord when its books are consistent)
    void setRecordChanged(PDFInteger index);

    /// The record moved from one index to another one: what is known about it moves along and
    /// replaces what was known about the target (the caller calls updateUnsavedRecord for both)
    void moveRecordSafety(PDFInteger from, PDFInteger to);

    /// The record at the index is gone for good
    void forgetRecordSafety(PDFInteger index);

    /// m_unsavedRecords again from the results and the parked records; linear in them
    void rebuildUnsavedRecords();

    /// The fingerprint of the result of the session at the index (empty without a result)
    QByteArray getResultFingerprint(PDFInteger index) const;

    /// A Changed or parked result can move to a page with its fingerprint
    void addCandidate(PDFInteger index);
    void removeCandidate(PDFInteger index);

    /// Moves the results to the pages with their content (see the class), starting from the
    /// pages, whose result may be replaced, and from the results, which look for their page.
    /// Inside m_isUpdating; \returns a result has moved
    bool placeResults(std::vector<PDFInteger> targets, std::vector<PDFInteger> candidates);

    /// The undo of the marks of an outdated result, which matches its page again
    void unmarkResult(PDFInteger pageIndex);

    /// The next free parking index
    PDFInteger takeParkingIndex();

    /// Above MaximumParkedResults the results parked first are removed. \returns their count
    int discardParkedResults();

    PDFOCRSession* m_session = nullptr;
    PDFOCRRevisionEnvironmentPointer m_environment;
    PDFOCRDocumentFacts m_facts;
    quint64 m_revision = 0;
    PDFInteger m_pageCount = 0;
    std::map<PDFInteger, PDFOCRPageAnalysis> m_analyses;
    std::map<PDFInteger, QByteArray> m_fingerprints;
    std::map<QByteArray, std::set<PDFInteger>> m_fingerprintPages;  ///< The delivered fingerprints of the held revision -> their pages
    QByteArray m_documentFingerprint;
    std::map<PDFInteger, ResultMatch> m_matches;    ///< Only Pending and Changed pages
    std::map<PDFInteger, std::pair<PDFOCRPageState, bool>> m_markedResults; ///< The state and the review-only flag a Changed result had before it was marked outdated (also of a parked one)
    std::map<QByteArray, std::set<PDFInteger>> m_candidates;    ///< Changed and parked results by their fingerprint
    std::map<PDFInteger, QByteArray> m_candidateFingerprints;   ///< The same, by the index (the key under which each is in m_candidates)
    std::set<PDFInteger> m_parked;                  ///< Parking indices of the session, which hold a record (a result, or a record displaced by a result)
    PDFInteger m_nextParkingIndex = -2;
    std::set<PDFInteger> m_checkedPages;
    std::set<PDFInteger> m_resultPages;             ///< Pages of the held revision with a valid result
    std::set<PDFInteger> m_pagesInWork;
    PDFOCRActivity m_activity = PDFOCRActivity::None;
    bool m_areResultsApplied = false;
    bool m_isUpdating = false;                      ///< The state changes the session itself: its signals are answered at the end
    std::set<PDFInteger> m_savedRecords;            ///< Indices of the session (pages and parking indices) whose record is in a project file since its last change
    std::set<PDFInteger> m_writtenRecords;          ///< The same for a record whose whole text was written into (or read from) the PDF since its last change
    std::set<PDFInteger> m_unsavedRecords;          ///< The records with a result that are not safe (see the class): hasUnsavedWork
    std::set<PDFInteger> m_changedDuringSave;       ///< The records changed since beginWorkSave
    quint64 m_workSaveToken = 0;                    ///< The running save; 0 = none
    quint64 m_nextWorkSaveToken = 1;
    quint64 m_recordChangeCount = 0;                ///< getRecordChangeCount (R12a-2)
    PDFInteger m_lastResultPage = -1;              ///< The page of the last setPageResult of the held revision (markResultsApplied)
    DataMap m_revisionData;
    DataMap m_sessionData;
};

}   // namespace pdf

#endif // PDFOCRDOCUMENTSTATE_H
