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

#ifndef PDFOCRRUN_H
#define PDFOCRRUN_H

#include "pdfglobal.h"
#include "pdfocrjobcontroller.h"
#include "pdfocrparts.h"
#include "pdfocrrunplanner.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

class QTimer;

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRRuntime;
class PDFOCRRuntimeJob;
class PDFOCRTaskRunner;

/// The progress of a run as values (decision T6): the GUI reads it on its own timer while the
/// phase is Preparing, Recognizing or Stopping; nothing is pushed from a worker
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunProgress
{
    bool isPreparing = false;           ///< The models and the missing fingerprints are resolved
    bool isStopping = false;
    int totalPages = 0;
    int finishedPages = 0;
    int failedPages = 0;
    qint64 elapsedMilliseconds = 0;
    qint64 remainingMilliseconds = -1;  ///< -1 = unknown (fewer than REMAINING_ESTIMATE_PAGES pages are finished)
    int workerCount = 0;                ///< Workers actually used by the job (frame 50); 0 = no job yet (the preparation)
    std::vector<std::pair<PDFInteger, int>> activePages;    ///< The pages in work with their percent
};

/// How a run ended: delivered once per run
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunReport
{
    PDFOCRPartOutcome outcome;      ///< Done, Canceled (stopped by the user), Failed (the reason = the critical error)
    PDFOCRJobSummary summary;
    int keptResults = 0;            ///< Previous results kept because the rerun of the page was stopped or failed
    qint64 elapsedMilliseconds = 0; ///< From the start of the run to its end (the status "Recognition finished in 92 s")
};

/// What the last run left for the other parts, kept by the state as the revision data of the run
/// (PDFOCRDocumentState::getRevisionData) - dropped with the revision
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunData
{
    /// The new results of the pages planned as compared (PDFOCRRunPolicy::CorrectedPages::Compare):
    /// the result of the session is kept, the new one waits here for the comparison of stage O3
    std::map<PDFInteger, PDFOCRPageResult> candidates;

    /// The skipped pages of the last plan the run executed, with their reasons (the result card):
    /// set by start() from the started plan, replaced by those of the final plan when the analysis
    /// plans again
    std::vector<PDFOCRRunPagePlan> skippedPages;

    /// THE PAGES OF THE LAST RUN (the result card, "Recognize Remaining N Pages"), ascending: set by
    /// start() to the pages of the started plan, which are recognized or still analyzed (Recognize,
    /// NeedsAnalysis), replaced by the pages Recognize of the final plan when the analysis plans
    /// again. A page the final plan skipped is never here (it is in skippedPages).
    std::vector<PDFInteger> pages;

    /// The pages of the last run, which the run never delivered and whose record got back its state
    /// from before the run (an Error, a Canceled page of an earlier run: the run was stopped before
    /// it reached them), ascending: set at the end of the run, cleared by start(). Their records are
    /// not results of the run - the card counts no failure of them, "Recognize Remaining N Pages"
    /// includes them (R10c-6).
    std::vector<PDFInteger> restoredPages;
};

/// THE EXECUTION OF A PLAN (requirement W04). BUILT BY STAGE O2 (package of the run); until then
/// start() answers NotBuilt and starts nothing.
///
/// What it does: takes a PDFOCRRunPlan of the held revision (the ticket is checked first; a plan of
/// an old revision is Refused with PDFOCRDocumentState::getStalePlanText); prepares the run OFF THE
/// THREAD by a PDFOCRTaskRunner (activity Preparing, cancelable): the work captures a lease of the
/// runtime (PDFOCRRuntime::createRecognitionLease - the management of the models is forbidden from
/// the first moment until the captured data of the work die, also after a cancel), the resolution
/// of the models as plain data (PDFOCRModelManager::createResolveTask - never the manager itself)
/// and the fingerprints still missing (cancelable overloads); then, in this thread, builds the job
/// description, saves the previous states of the pages, sets them Pending, publishes them as the
/// pages in work (PDFOCRDocumentState::setPagesInWork) and starts the job by
/// PDFOCRRuntime::startJob with the environment of the held revision and itself as the interested
/// object. It folds every page result into the state with the revision of the run (review-only
/// stamp of the plan, the previous result of a stopped or failed rerun kept, a compared page as a
/// candidate of stage O3). It ends ONCE per run with a PDFOCRRunReport and restores the saved
/// states when the start failed.
///
/// WHO RELEASES THE JOB: the run, and only the run. Its owner never releases the job of the run
/// itself: on a new revision of the tab and in its retire hook it calls abandon(), which releases
/// the job (PDFOCRRuntime::releaseJob), forgets it and - when a run was in progress - reports it
/// Canceled, once. Late results of the abandoned job are refused by the state (another revision)
/// and the released job tells nothing any more. A rule the old PDFOCRDocumentRunner also has is not
/// changed here without a note for stage O6 (pdfocrrunplanner.h).
///
/// Reports: getProgress (values, polled); pageFinished(page) after the state has the result;
/// finished(report) last. Activity of the state: Preparing -> Recognizing -> Stopping -> None (the
/// transitions of PDFOCRActivity). Never a wait, never a question: stop() returns at once (W12).
///
/// Lifetime: a child of the workspace of the page, destroyed BEFORE the state (the workspace's
/// destructor deletes it first) - and at the synchronous end of the application without a retire
/// hook. Its destructor touches NEITHER the state NOR the runtime: it may run after the runtime is
/// gone (the runtime is held by QPointer), and a job still running is released by the runtime when
/// its interested object, the run, is destroyed.
///
/// Thread: the thread of the state (GUI). Bounds: the pages of the plan; the estimate of the
/// remaining time needs REMAINING_ESTIMATE_PAGES finished pages.
///
/// Built (stage O2), where the text above leaves a choice:
///   - start() takes a plan, which canStartAfterAnalysis: pages NeedsAnalysis are analyzed (and
///     fingerprinted) by a first work of the preparation, then the plan is made again in this
///     thread (PDFOCRRunPlanner::createInput with the runtime, the configuration of the plan) and a
///     plan, which cannot start then, ends the run Refused with its reason; the second work
///     resolves the models of the final plan and the fingerprints still missing. Both works
///     capture a lease of the runtime and hold a PDFOCRFontCacheGuard. A second start while a run
///     is prepared or runs is Refused, a start during the Applying activity too.
///   - "sets them Pending": only the pages to recognize WITHOUT a result (a record Error,
///     Canceled, Skipped); a page with a result keeps it and its state while it is in work (setting
///     it Pending would end the marks of an outdated result in the state) - isPageInWork says it
///     is in work. The saved states come back when the start failed or the page was never
///     delivered. The skipped pages of the final plan without a result are marked Skipped (a too
///     large page Error ImageTooLarge) with the reason of the plan (RN09).
///   - stop() during the preparation cancels it and ends the run at once (Canceled, nothing was
///     recognized); during the job it asks the job to stop (activity Stopping) and the run ends
///     with the job (Canceled; the finished pages stay).
///   - a new revision of the state (revisionChanged) abandons the run by itself, as abandon().
///   - the job lost without its finished signal (PDFOCRRuntime::shutdown joined and deleted it)
///     ends the run Failed, from the event loop.
///   - at most ONE preparation work is alive, a canceled one included: a start right after a stop
///     waits until the canceled one has returned (getLiveWorks; finding R9a-16). A work counts as
///     alive until its captured data (the lease, the environment) die - also a work dropped by the
///     pool before it ran; the wait is a poll of WAIT_INTERVAL ms (a computation in another
///     thread, the runner tells nothing of a canceled work).
///   - THE JOB IS THE PLAN THAT WAS STARTED (W03): start() keeps the effective configuration of
///     every page of the plan (the configuration of the plan with the page exception of now) and
///     the regions of its pages; the plan made again after the analysis and the tasks of the job
///     use these and the configuration of the plan, never the session of a later moment.
///   - a run is one generation: a call into the state, whose slot stopped this run and started
///     another one, ends the frame of the old run (isRunAlive compares the generation).
///   - the error of a page, whose analysis or fingerprint failed in the preparation, is the error
///     of the page (PDFOCRPagePassData::errors, the page fails before the job with it).
///   - the progress: the pages that failed before the job plus the count of the job (the workers
///     count a page before its result reaches this thread); the remaining time from the numbers of
///     the job only.
///
/// THE CONTRACT OF STAGE O6 (K12; built by the package BATCHCORE - finding F-2 of stage O4,
/// SECURITY_TODO.md item 108): THE PERSPECTIVE OF A PAGE EXCEPTION IS CHECKED WHERE IT IS USED.
/// The corners of a perspective are checked against the page when the user sets them
/// (PDFOCRRegionEdits), but a parked result of a project returns to a page with the corners the
/// file gave it, and the page may be another one now. start() resolves the effective
/// configuration of every page of the plan (the fact "THE JOB IS THE PLAN THAT WAS STARTED"
/// above): a page whose resolved configuration has a perspective that fails
/// PDFOCRRegionEdits::validatePerspectiveOfPage(corners, the crop box of the page in the held
/// revision) is NOT given to the job - it fails before the job as a page whose analysis failed
/// does: its record is Error with the reason of that outcome, it counts in the failed pages of the
/// progress and of the summary, and the run goes on with the other pages (a run whose every page
/// failed this way ends as a run without a recognized page does today). No second rule: the one
/// function, called once per page with a perspective, O(1) each. PDFOCRHeadlessRun gets the check
/// with PDFOCRRun (it runs through it). The row (UnitTestsOCRRun): a state with two pages, the
/// page exception of page 2 carries corners outside of its crop box (as a hostile project file
/// gives them - set through PDFOCRDocumentState::setProjectResults, not through the edits that
/// would refuse them); the run recognizes page 1, page 2 is Error with the text of
/// validatePerspectiveOfPage and the test engine never saw it.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRun : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRRun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent);
    virtual ~PDFOCRRun() override;

    static constexpr int REMAINING_ESTIMATE_PAGES = 3;

    /// The interval of the wait for a canceled preparation, milliseconds
    static constexpr int WAIT_INTERVAL = 20;

    PDFOCRPartOutcome start(const PDFOCRRunPlan& plan);
    void stop();
    bool isRunning() const;
    PDFOCRRunProgress getProgress() const;

    /// The preparation works off the thread, which have not returned yet (a canceled one
    /// included); at most 1
    int getLiveWorks() const;

    /// The owner gives the run up (a new revision of the tab, the retire of the tool): the run
    /// cancels its preparation, releases its own job and forgets it; when a run was in progress it
    /// ends with finished(report Canceled), once, emitted last - the caller survives the deletion
    /// of the run by a slot (QPointer). Without a run nothing happens. Returns at once.
    void abandon();

Q_SIGNALS:
    void pageFinished(qint64 pageIndex);
    void finished(const pdf::PDFOCRRunReport& report);

private:
    void onRevisionChanged();
    void onPreparationFinished(int generation);
    void onWaitTimeout();
    void onJobPageFinished(const pdf::PDFOCRPageResult& result);
    void onJobFinished(const pdf::PDFOCRJobSummary& summary);
    void onJobDestroyed(QObject* object);
    void onJobLost();

    /// Starts the work of the preparation (the analysis, or the models and the fingerprints)
    void startPreparation();

    /// The final plan is known: marks the skipped pages, starts the resolution of the models
    void takeFinalPlan(PDFOCRRunPlan plan);

    /// Builds the job of the final plan and starts it
    void startJob(const PDFOCRResolvedModelSet& models);

    /// The one end of a run: the state back, the activity None, finished(report) last
    void finish(PDFOCRRunReport report);

    /// The run is still the one that called (this alive, running, the same generation, its revision held)
    bool isRunAlive(const QPointer<PDFOCRRun>& self, quint64 generation) const;

    /// The configuration of a page of the run (the snapshot of start)
    PDFOCRConfiguration getPageConfiguration(PDFInteger pageIndex) const;

    PDFOCRDocumentState* m_state = nullptr;
    QPointer<PDFOCRRuntime> m_runtime;
    QPointer<PDFOCRRuntimeJob> m_job;   ///< The job of the run in progress (the runtime owns it)
    bool m_isRunning = false;           ///< A run is prepared or its job runs (stage O2 sets it in start)

    PDFOCRTaskRunner* m_preparationRunner = nullptr;    ///< A child
    QTimer* m_waitTimer = nullptr;                      ///< A child: waits for a canceled preparation to return
    std::shared_ptr<std::atomic<int>> m_liveWorks;      ///< Preparation works not returned yet (shared with them)
    const QObject* m_jobObject = nullptr;               ///< The address of the job of the run (compared in onJobDestroyed only)
    PDFOCRRunPlan m_plan;
    std::map<PDFInteger, PDFOCRConfiguration> m_pageConfigurations;   ///< The effective configuration of each page of the started plan (bounded by its pages)
    std::map<PDFInteger, std::vector<PDFOCRRegion>> m_pageRegions;     ///< The regions of the pages of the started plan at start() (a page without regions is absent)
    quint64 m_revision = 0;
    quint64 m_generation = 0;           ///< Grows with every start
    bool m_isPreparing = false;
    bool m_isAnalyzing = false;         ///< The preparation analyzes the pages NeedsAnalysis (the plan is made again after it)
    bool m_isStopping = false;
    std::map<PDFInteger, PDFOCRPageState> m_savedStates;    ///< Pages without a result set Pending, with their state before
    std::set<PDFInteger> m_pagesInWork;
    std::set<PDFInteger> m_previousResults;                 ///< Pages in work with a result before the run
    std::set<PDFInteger> m_reviewOnlyPages;
    std::set<PDFInteger> m_comparedPages;
    int m_totalPages = 0;
    int m_finishedPages = 0;
    int m_failedPages = 0;
    int m_failedBeforeJob = 0;          ///< Pages of the final plan that failed before the job (counted in the three above)
    int m_keptResults = 0;
    QElapsedTimer m_timer;              ///< Since the start
    QElapsedTimer m_jobTimer;           ///< Since the start of the job
};

}   // namespace pdf

#endif // PDFOCRRUN_H
