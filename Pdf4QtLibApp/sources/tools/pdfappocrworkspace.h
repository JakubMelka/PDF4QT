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

#ifndef PDFAPPOCRWORKSPACE_H
#define PDFAPPOCRWORKSPACE_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrphase.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrparts.h"
#include "pdfocrrun.h"
#include "pdfocrrunplanner.h"

#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <map>
#include <set>
#include <utility>
#include <vector>

namespace pdf
{

class PDFAppContext;
class PDFAppOcrCanvasArbiter;
class PDFOCRPagePass;
class PDFOCRRerun;
class PDFOCRReviewCursor;
class PDFOCRRun;
class PDFOCRRuntime;

/// ONE OPEN TOOL Recognize Text WITHOUT ITS WIDGETS: what the parts of the page share. A child of
/// the GUI of the tool (PDFAppToolGUIOcr); the parts hold it by QPointer and connect its signals by
/// PDFDeferredDeletion::connect (it is outside of their subtrees).
///
/// It owns (children): the state of the document (PDFOCRDocumentState), the parts of the core that
/// work on it (the page pass, the run - each built by its stage, they answer NotBuilt until then)
/// and the arbiter of the canvas. It holds the runtime of the application by QPointer.
///
/// THE ORDER OF THE END: the destructor deletes the run, the page pass and the arbiter BEFORE the
/// state (which Qt deletes last of the children, after this body) - they hold the state by a plain
/// pointer, and in a tab deleted with its parent (not the end of the window, which retires its
/// tabs) no retire hook runs first. A part created later and working on the state is deleted here too, before it.
///
/// What it does:
///  - THE DOCUMENT OF THE TAB BECOMES THE HELD REVISION (setDocument): a new version of the tab
///    gives up the run of the old one (PDFOCRRun::abandon - the run releases its job itself; the
///    runtime waits for its workers; nothing here waits), makes a NEW environment with the layers,
///    the engine and the color management of the tab and hands it to the state. The same version
///    again is nothing.
///  - THE SETTINGS are read once from the storage of the application (PDFOcrRepository behind
///    PDFOCRSettings, with the load rules) into the session; again after the first list of the
///    models arrived, while the user has not touched them. saveSettings writes them back.
///  - THE PAGE PASS (PDFOCRPagePass) is started by the page of the tool when the first revision is
///    held (PDFAppToolGUIOcr) and follows the revisions of the state itself; the page list hands it
///    its visible rows. A workspace without the page (the rows of a part) has no pass.
///  - THE PLAN OF THE CHECKED PAGES (getRunPlan) IS KEPT AND UPDATED: a change of one page
///    (PDFOCRDocumentState::pageChanged - the page pass delivers its batches so, a result arrives
///    so) plans that page again and replaces it in the kept plan (its counts, its region conflict);
///    everything else (a revision, the checked pages, the configuration, the engine, the models,
///    many pages at once, invalidate of a part) plans all checked pages again, once, when the plan
///    is read. So a pass over n pages costs the planner O(n), not O(n^2 / batch). A page whose
///    languages would change the union of the plan plans all again (a plan of other languages has
///    other errors). getPlannedPageCount counts the pages planned (the rows of the budget).
///  - THE FACTS OF THE FRAME (getConfirmFacts): the phase and the numbers of the confirm button
///    and the status bar, from the kept plan. They are computed at most once per turn of the event
///    loop however many pages change: a change marks them old, one queued call emits changed(), the
///    first reader computes them again.
///  - THE CONFIRM BUTTON'S ACTIONS: startRecognition (plans the checked pages - or the chosen ones
///    of startRecognition(pages) - by PDFOCRRunPlanner with the model list of the runtime, never a
///    download, and starts PDFOCRRun; pages not analyzed yet are analyzed by the run first; a
///    refusal comes back as an outcome with the reason of the plan, never a dialog),
///    stopRecognition.
///  - THE APPLY (ONE plan per run of the shell): prepareApply creates the plan of PDFDocumentToolOcr
///    once (createApplyPlan; a removal by the kind of requestRemoval) and keeps its outcome and its
///    kind; beginApply sets the activity Applying when the shell's run has started; dropApply
///    forgets a plan whose run did not start; finishApply ends the activity when the shell is back
///    in Editing: a written apply the tab took (another version of its document, the outcome
///    filled) becomes the applied revision (PDFOCRDocumentState::setAppliedRevision with the
///    fingerprints of the outcome), a removal the tab took a new revision (setRevision) then
///    None, anything else (a copy, discarded, stopped, failed, nothing to do) None.
///  - THE MENUS of the contribution points (openMenu): one menu at a time, owned by the workspace,
///    opened without a nested event loop.
///
/// shutDown() is the retire hook of the GUI: the run is given up (PDFOCRRun::abandon), the jobs of
/// the workspace released, the menu closed, nothing of the workspace is emitted and nothing waits.
/// Afterwards every request is refused.
///
/// Signals: changed, currentPageChanged; emitted last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWorkspace : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrWorkspace(PDFAppContext* context, QObject* parent);
    virtual ~PDFAppOcrWorkspace() override;

    PDFAppContext* getContext() const;
    PDFOCRDocumentState* getState() const { return m_state; }
    PDFOCRRuntime* getRuntime() const;
    PDFOCRRun* getRun() const { return m_run; }
    PDFOCRPagePass* getPagePass() const { return m_pagePass; }
    PDFAppOcrCanvasArbiter* getArbiter() const { return m_arbiter; }

    /// THE REVIEW (stage O3), children deleted before the state like the run. The cursor of the
    /// review (pdfocrreviewcursor.h) is the ONE object the Review panel, the popup at the word and
    /// Find share: none of them owns it, none of them calls another. When its current word goes to
    /// another page, that page becomes the current page of the workspace (the canvas shows the word
    /// of the cursor); a change of the current page alone leaves the cursor where it is. The rerun
    /// (pdfocrrerun.h) is the one rerun of the open tool; shutDown cancels it.
    PDFOCRReviewCursor* getReviewCursor() const { return m_reviewCursor; }
    PDFOCRRerun* getRerun() const { return m_rerun; }

    bool isShutDown() const { return m_isShutDown; }

    // ------------------------------------------------------------------ the engine

    /// An engine is registered and available (read at the creation and by updateEngine)
    bool isEngineAvailable() const { return m_isEngineAvailable; }
    void updateEngine();

    // ------------------------------------------------------------------ the document

    /// Takes the version of the document of the tab (see the class) with how the tab renders it:
    /// the layers and the engine (\p rendering) and the color management of the tab (\p cms, the
    /// immutable object of PDFAppToolRunEnvironment::cms; nullptr = the generic one). \returns a
    /// new revision is held
    bool setDocument(const PDFDocumentPointer& document, quint64 version, const QString& filePath, const PDFDocumentToolRenderContext& rendering, const PDFCMSPointer& cms = PDFCMSPointer());

    /// The version of the tab the held revision was made of (0 = none)
    quint64 getDocumentVersion() const { return m_documentVersion; }

    /// The page the canvas shows and the page list marks; -1 without a document
    PDFInteger getCurrentPage() const { return m_currentPage; }
    void setCurrentPage(PDFInteger pageIndex);

    // ------------------------------------------------------------------ the settings

    void loadSettings();
    bool saveSettings();

    // ------------------------------------------------------------------ the frame

    /// The kept plan of the checked pages (see the class), updated when it is read
    const PDFOCRRunPlan& getRunPlan() const;

    /// A copy of getRunPlan (no planning of its own)
    PDFOCRRunPlan createRunPlan() const;

    /// The pages the workspace has planned since its creation (the budget of the kept plan; tests)
    qint64 getPlannedPageCount() const { return m_plannedPageCount; }

    /// The forecast of the apply of the request of the session (PDFOCRApplyPlanner::forecast),
    /// kept between the changes (stage O3, R11a-4): only the pages changed since the last call are
    /// decided and counted again. The reference is valid until the next call.
    const PDFOCRApplyForecast& getApplyForecast() const;

    /// The pages the kept forecast has decided and counted since the creation (the budget; tests)
    qint64 getForecastPageCount() const { return m_forecastCache.getComputedPageCount(); }

    const PDFAppOcrConfirmFacts& getConfirmFacts() const;

    /// Starts a recognition of the checked pages (see the class)
    PDFOCRPartOutcome startRecognition();

    /// Starts a recognition of the given pages without changing the checked pages ("Recognize this
    /// page", "Recognize Remaining N Pages"); pages outside of the document are left out
    PDFOCRPartOutcome startRecognition(const std::set<PDFInteger>& pages);

    /// Starts a recognition of the checked pages with the pages of manual corrections treated by
    /// \p correctedPages for this run only (frame 47: the answer "Recognize and Compare" of
    /// PDFAppOcrCorrectionsDialog; the policy of the session is not changed)
    PDFOCRPartOutcome startRecognition(PDFOCRRunPolicy::CorrectedPages correctedPages);

    /// Stops what the activity Recognizing / Preparing belongs to: the run, or the rerun of a word or
    /// a line of the review when no run runs (isRerunActive)
    void stopRecognition();

    /// The activity of the state belongs to the rerun of the review (PDFOCRRerun::isRunning while
    /// no PDFOCRRun runs): the facts have no pages to count, the Stop stops the rerun
    bool isRerunActive() const;

    /// The progress of the run as the panel polls it (frame 50): when the workers or the percent of
    /// a page in work differ from the last poll, the facts are old (ONE queued changed(), the kept
    /// plan stays) and runProgressChanged is emitted (last). Bounded by the pages in work.
    void notifyRunProgress(const PDFOCRRunProgress& progress);

    /// The percent of the page in work at the last poll (-1 = the page is not in work or its percent
    /// is not known)
    int getPageRecognitionPercent(PDFInteger pageIndex) const;

    /// The plan of an apply of the request of the session, made now (no state is kept)
    PDFOCRToolPlan createApplyPlan() const;

    // ------------------------------------------------------------------ the apply (one plan per run)

    /// The plan of the next run of the shell (see the class): created once, its outcome and its kind
    /// kept. The kind is the removal while requestRemoval is pending, else the request's.
    PDFOCRToolPlan prepareApply();

    /// The pages the next plan of prepareApply leaves out (PDFOCRApplyRequest::excludedPages; frame 94,
    /// "Uncheck Page N and Retry": the page whose write failed). prepareApply takes them for its one plan; an
    /// empty set forgets them.
    void setApplyExcludedPages(std::set<PDFInteger> pages);

    /// The shell's run of the prepared plan has started: the activity Applying. \returns it is set
    bool beginApply();

    /// The prepared plan's run did not start (refused): the plan is forgotten
    void dropApply();

    /// The shell is back in Editing after the run of the prepared plan (see the class). \p document is
    /// the document of the tab now with its version and how the tab renders it.
    void finishApply(const PDFDocumentPointer& document, quint64 version, const QString& filePath, const PDFDocumentToolRenderContext& rendering, const PDFCMSPointer& cms);

    /// The result dialog of the write saved it as a copy (stage O4; the coordinator's decision: a written copy counts
    /// as written): every written page of a whole apply (not "only reviewed words") is marked written
    /// (PDFOCRDocumentState::markPageWritten), so no question asks for it on a leave. The decision may come before or
    /// after finishApply (the order of the slots of the dialog); a copy of another revision marks nothing.
    void noteCopySaved();

    /// A plan is prepared or its run runs (between prepareApply and finishApply / dropApply)
    bool isApplyPrepared() const { return m_isApplyPrepared; }

    /// The kind of the prepared plan (None without one)
    PDFOCRToolPlan::Kind getApplyKind() const { return m_applyKind; }

    /// The outcome of the prepared plan, shared with the run of the shell (nullptr without one)
    const PDFOCRApplyOutcomePointer& getApplyOutcome() const { return m_applyOutcome; }

    /// The removal of the text layer from PDF4QT is asked (the question of frame 112 answered): the
    /// next run of the shell removes it (prepareApply); the GUI confirms the shell from the event
    /// loop on removalRequested. Refused (false) after shutDown and while something runs.
    bool requestRemoval();
    bool isRemovalRequested() const { return m_isRemovalRequested; }
    void cancelRemoval();

    // ------------------------------------------------------------------ the menus

    /// Opens the menu of a contribution point at the position; nullptr when nothing contributes
    /// (or after shutDown). \p dialogParent gives the window and the direction of the layout.
    QMenu* openMenu(PDFAppOcrMenuPoint point, const PDFAppOcrMenuTarget& target, const QPoint& globalPosition, QWidget* dialogParent);
    QMenu* getMenu() const { return m_menu.data(); }
    void closeMenu();

    /// Marks the facts of the frame and the kept plan old and queues ONE changed() (a part calls it
    /// when a value it polls has changed: the progress of a run, a policy). The kept forecast of the
    /// apply stays: the changes of its pages, records, revision and configuration drop it themselves
    void invalidate();

    /// The progress of the shell's run of the write has changed (the count of frame 86): the facts
    /// are old, ONE changed() is queued - the kept plan stays
    void notifyApplyProgress();

    // ------------------------------------------------------------------ the end

    void shutDown();

    /// The facts of a version of the tab: those of the document, the two permissions by the tab
    /// (PDFAppDocumentPermissions: an unlocked owner password allows them) - the contract of
    /// PDFOCRDocumentFacts
    static PDFOCRDocumentFacts createFacts(const PDFDocument* document, const QString& filePath);

    /// The refusal of startRecognition(pages) without a page of the document
    static QString getNoPageOfDocumentText();

    /// THE PAGE OF A WRITE THAT IS SHOWN (frame 86: "page 31 of 43" of the status and of the card,
    /// "Stop (31/43)"): the page being written - the finished pages + 1, bounded by \p totalPages;
    /// 0 without a page to write. The one rule of the three texts.
    static int getShownWritePage(int finishedPages, int totalPages);

    /// The pages whose text layer from PDF4QT the plan recognizes again and replaces (frame 18: the policy
    /// "Replace the text layer from PDF4QT", a page Recognize with the own layer by its analysis), ascending;
    /// bounded by the pages of the plan. The one rule of the note of the card and of the status.
    static std::vector<PDFInteger> getReplacedLayerPages(const PDFOCRRunPlan& plan, const PDFOCRDocumentState* state);

Q_SIGNALS:
    /// Something the frame shows has changed (the phase, the pages, the checked pages, the engine,
    /// the revision): at most once per turn of the event loop
    void changed();

    void currentPageChanged();

    /// requestRemoval was accepted: the GUI runs the shell (from the event loop)
    void removalRequested();

    /// The workers or the percent of a page in work changed (notifyRunProgress): the rows of the
    /// pages in work are drawn again
    void runProgressChanged();

private:
    void onStateChanged();
    void onCheckedPagesChanged();
    void onFactsChanged();
    void onPhaseChanged();
    void onStatePageChanged(qint64 pageIndex);
    void onPagesInWorkChanged();
    void onModelsRefreshed();
    void onChangeQueued();
    void onRunFinished(const pdf::PDFOCRRunReport& report);
    void onReviewWordChanged();

    /// The plan of the pages of the held revision, with the engine and the models of now
    PDFOCRRunPlan planPages(const std::vector<PDFInteger>& pages) const;

    /// Plans the changed pages again in the kept plan (see the class); \returns false = the kept
    /// plan must be made again whole
    bool updateRunPlanPages() const;

    /// The environment and the facts of a version of the tab (nullptr environment = refused)
    PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document, const PDFDocumentToolRenderContext& rendering, const PDFCMSPointer& cms) const;

    QPointer<PDFAppContext> m_context;
    QPointer<PDFOCRRuntime> m_runtime;
    PDFOCRDocumentState* m_state = nullptr;         ///< A child
    PDFOCRPagePass* m_pagePass = nullptr;           ///< A child
    PDFOCRRun* m_run = nullptr;                     ///< A child
    PDFAppOcrCanvasArbiter* m_arbiter = nullptr;    ///< A child
    PDFOCRReviewCursor* m_reviewCursor = nullptr;   ///< A child
    PDFOCRRerun* m_rerun = nullptr;                 ///< A child
    QPointer<QMenu> m_menu;                         ///< Owned by the workspace (PDFDeferredDeletion::setOwner)
    quint64 m_documentVersion = 0;
    PDFInteger m_currentPage = -1;
    QByteArray m_loadedConfiguration;               ///< The configuration as loadSettings set it (JSON): untouched by the user while the session still has it
    bool m_isEngineAvailable = false;
    bool m_isShutDown = false;
    bool m_isChangeQueued = false;
    mutable bool m_areFactsOld = true;
    mutable PDFAppOcrConfirmFacts m_facts;

    // The kept plan of the checked pages (see the class)
    mutable PDFOCRRunPlan m_runPlan;
    mutable PDFOCRRunPlanInput m_runPlanBase;       ///< The input of the kept plan without its pages
    mutable std::set<PDFInteger> m_changedPlanPages;    ///< Pages changed since the plan (bounded by the pages of the document)
    mutable std::map<PDFInteger, QStringList> m_runPlanPageLanguages;   ///< Recognized pages of the kept plan, which add languages to the common ones
    mutable std::map<QString, int> m_runPlanLanguageCounts;             ///< Those languages with their count of pages (a set, not an order)
    mutable bool m_isRunPlanOld = true;
    mutable qint64 m_plannedPageCount = 0;
    mutable PDFOCRApplyForecastCache m_forecastCache;       ///< The kept forecast of the apply (getApplyForecast)
    mutable PDFOCRApplyForecast m_applyForecast;
    std::set<PDFInteger> m_forecastPagesInWork;             ///< The pages in work the kept forecast has seen
    bool m_isSettingsReloadPending = false;         ///< The models came while something ran: the settings are read when the activity is None

    // The end of the last run (the status text; frames 53 - 57)
    bool m_hasLastRun = false;
    PDFOCRRunReport m_lastRunReport;

    // The progress at the last poll (frame 50): the pages in work with their percent (bounded by the workers)
    std::vector<std::pair<PDFInteger, int>> m_progressActivePages;
    int m_progressWorkerCount = 0;

    // The apply of the shell's run
    PDFOCRApplyOutcomePointer m_applyOutcome;
    PDFOCRToolPlan::Kind m_applyKind = PDFOCRToolPlan::Kind::None;
    int m_applyPageCount = 0;                       ///< The pages the prepared plan writes (the Stop count)
    bool m_isApplyPrepared = false;
    bool m_isRemovalRequested = false;
    bool m_isApplyOfAllResults = false;             ///< The prepared plan writes every page with a result (frame 89)
    std::set<PDFInteger> m_applyExcludedPages;      ///< Left out of the next plan of prepareApply (one plan)
    bool m_isApplyWhole = true;                     ///< The prepared plan writes the whole text (not "only reviewed words")

    // A write kept as a copy (noteCopySaved)
    bool m_isCopySavedPending = false;              ///< The copy was decided before finishApply
    quint64 m_copyRevision = 0;                     ///< The revision of the last write not taken by the tab (0 = none)
    std::vector<PDFInteger> m_copyPages;            ///< Its written pages of a whole apply (bounded by the pages of the write)

    /// Marks the pages of the last write kept as a copy written (see noteCopySaved)
    void markCopyWritten();
};

}   // namespace pdf

#endif // PDFAPPOCRWORKSPACE_H
