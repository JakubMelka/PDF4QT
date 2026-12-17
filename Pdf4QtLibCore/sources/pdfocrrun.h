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

#include <QObject>
#include <QPointer>

#include <utility>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRRuntime;
class PDFOCRRuntimeJob;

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
    std::vector<std::pair<PDFInteger, int>> activePages;    ///< The pages in work with their percent
};

/// How a run ended: delivered once per run
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunReport
{
    PDFOCRPartOutcome outcome;      ///< Done, Canceled (stopped by the user), Failed (the reason = the critical error)
    PDFOCRJobSummary summary;
    int keptResults = 0;            ///< Previous results kept because the rerun of the page was stopped or failed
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
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRun : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRRun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent);
    virtual ~PDFOCRRun() override;

    static constexpr int REMAINING_ESTIMATE_PAGES = 3;

    PDFOCRPartOutcome start(const PDFOCRRunPlan& plan);
    void stop();
    bool isRunning() const;
    PDFOCRRunProgress getProgress() const;

    /// The owner gives the run up (a new revision of the tab, the retire of the tool): the run
    /// cancels its preparation, releases its own job and forgets it; when a run was in progress it
    /// ends with finished(report Canceled), once, emitted last - the caller survives the deletion
    /// of the run by a slot (QPointer). Without a run nothing happens. Returns at once.
    void abandon();

Q_SIGNALS:
    void pageFinished(qint64 pageIndex);
    void finished(const pdf::PDFOCRRunReport& report);

private:
    PDFOCRDocumentState* m_state = nullptr;
    QPointer<PDFOCRRuntime> m_runtime;
    QPointer<PDFOCRRuntimeJob> m_job;   ///< The job of the run in progress (the runtime owns it)
    bool m_isRunning = false;           ///< A run is prepared or its job runs (stage O2 sets it in start)
};

}   // namespace pdf

#endif // PDFOCRRUN_H
