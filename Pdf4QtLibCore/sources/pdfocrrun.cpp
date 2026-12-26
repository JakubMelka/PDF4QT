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

#include "pdfocrrun.h"
#include "pdfexception.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepass.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrregionedits.h"
#include "pdfocrruntime.h"
#include "pdfocrtask.h"

#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <numeric>
#include <optional>

namespace pdf
{

/// What the preparation of a run computed off the thread (plain data)
struct PDFOCRRunPreparation
{
    std::map<PDFInteger, PDFOCRPageAnalysis> analyses;
    std::map<PDFInteger, QByteArray> fingerprints;
    std::map<PDFInteger, QString> pageErrors;       ///< Pages whose analysis or fingerprint failed
    bool hasModels = false;                         ///< The models were resolved by this work
    PDFOCRModelManager::ResolveData models;
};

/// Helpers of the run
class PDFOCRRunHelper
{
public:
    PDFOCRRunHelper() = delete;

    /// The data a preparation work captures (shared by the copies of the work). Made in the GUI
    /// thread, where the live works are counted up; the count drops when the data die - after the
    /// work returned (the runner drops the work in its thread), or when the pool drops a task, which
    /// never ran. The lease and the environment go before the count drops.
    class LiveWork
    {
    public:
        explicit LiveWork(std::shared_ptr<std::atomic<int>> counter, PDFOCRRecognitionLeasePointer lease,
                          PDFOCRRevisionEnvironmentPointer environment, PDFOCRModelManager::ResolveTask resolveTask) :
            m_lease(std::move(lease)),
            m_environment(std::move(environment)),
            m_resolveTask(std::move(resolveTask)),
            m_counter(std::move(counter))
        {
            m_counter->fetch_add(1, std::memory_order_acq_rel);
        }

        ~LiveWork()
        {
            m_resolveTask = nullptr;
            m_environment.reset();
            m_lease.reset();
            m_counter->fetch_sub(1, std::memory_order_acq_rel);
        }

        LiveWork(const LiveWork&) = delete;
        LiveWork& operator=(const LiveWork&) = delete;

        const PDFOCRRevisionEnvironment* getEnvironment() const { return m_environment.get(); }
        const PDFOCRModelManager::ResolveTask& getResolveTask() const { return m_resolveTask; }

    private:
        PDFOCRRecognitionLeasePointer m_lease;
        PDFOCRRevisionEnvironmentPointer m_environment;
        PDFOCRModelManager::ResolveTask m_resolveTask;
        std::shared_ptr<std::atomic<int>> m_counter;
    };

    /// The pages of the run and its skipped pages from \p plan (PDFOCRRunData; bounded by the pages
    /// of the plan)
    static void setRunPages(PDFOCRRunData& data, const PDFOCRRunPlan& plan)
    {
        data.pages.clear();
        data.skippedPages.clear();
        for (const PDFOCRRunPagePlan& page : plan.pages)
        {
            switch (page.outcome)
            {
                case PDFOCRRunPagePlan::Outcome::Recognize:
                case PDFOCRRunPagePlan::Outcome::NeedsAnalysis:
                    data.pages.push_back(page.pageIndex);
                    break;

                case PDFOCRRunPagePlan::Outcome::Skip:
                    data.skippedPages.push_back(page);
                    break;
            }
        }
        std::sort(data.pages.begin(), data.pages.end());
    }

    /// The pages of the plan the run recognizes (or analyzes to recognize): in work from start()
    static std::set<PDFInteger> getWorkPages(const PDFOCRRunPlan& plan)
    {
        std::set<PDFInteger> pages;
        for (const PDFOCRRunPagePlan& page : plan.pages)
        {
            if (page.outcome != PDFOCRRunPagePlan::Outcome::Skip)
            {
                pages.insert(page.pageIndex);
            }
        }
        return pages;
    }

    /// The work of a preparation (any thread). Bounded by the pages it got; each page asks the
    /// control first, the fingerprints use the cancelable overload.
    static PDFOCRRunPreparation prepare(const PDFOCRRevisionEnvironment* environment,
                                        const std::vector<PDFInteger>& analyzedPages,
                                        const std::vector<PDFInteger>& fingerprintPages,
                                        const PDFOCRModelManager::ResolveTask& resolveTask,
                                        const PDFOperationControl* control)
    {
        PDFOCRRunPreparation preparation;

        // The models first: a missing model ends the preparation at once
        if (resolveTask && !PDFOperationControl::isOperationCanceled(control))
        {
            preparation.models = resolveTask();
            preparation.hasModels = true;
            if (preparation.models.error)
            {
                return preparation;
            }
        }

        const PDFOCRPagePreparer preparer = environment->createPreparer();
        const PDFDocument* document = environment->getDocument();

        struct PageData
        {
            PDFInteger pageIndex = -1;
            bool analyze = false;
            bool isDone = false;
            PDFOCRPageAnalysis analysis;
            QByteArray fingerprint;
            QString error;
        };

        std::vector<PageData> pages;
        pages.reserve(analyzedPages.size() + fingerprintPages.size());
        for (const PDFInteger pageIndex : analyzedPages)
        {
            PageData page;
            page.pageIndex = pageIndex;
            page.analyze = true;
            pages.push_back(page);
        }
        for (const PDFInteger pageIndex : fingerprintPages)
        {
            PageData page;
            page.pageIndex = pageIndex;
            pages.push_back(page);
        }

        std::vector<size_t> indices(pages.size());
        std::iota(indices.begin(), indices.end(), size_t(0));
        auto process = [&](size_t index)
        {
            PageData& page = pages[index];
            if (PDFOperationControl::isOperationCanceled(control))
            {
                return;
            }

            try
            {
                if (page.analyze)
                {
                    page.analysis = preparer.analyze(page.pageIndex, control);
                }
                page.fingerprint = PDFOCRPagePreparer::computePageFingerprint(document, page.pageIndex, std::set<PDFObjectReference>(), control);
            }
            catch (const PDFException& exception)
            {
                page.error = exception.getMessage();
                page.analysis = PDFOCRPageAnalysis();
                page.fingerprint.clear();
            }
            page.isDone = !PDFOperationControl::isOperationCanceled(control);
        };
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, indices.cbegin(), indices.cend(), process);

        for (PageData& page : pages)
        {
            if (!page.isDone)
            {
                continue;
            }
            if (page.analyze)
            {
                preparation.analyses[page.pageIndex] = std::move(page.analysis);
            }
            if (!page.error.isEmpty())
            {
                preparation.pageErrors[page.pageIndex] = page.error;
            }
            preparation.fingerprints[page.pageIndex] = std::move(page.fingerprint);
        }
        return preparation;
    }
};

PDFOCRRun::PDFOCRRun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_runtime(runtime),
    m_liveWorks(std::make_shared<std::atomic<int>>(0))
{
    m_preparationRunner = new PDFOCRTaskRunner(this);
    m_waitTimer = new QTimer(this);
    m_waitTimer->setInterval(WAIT_INTERVAL);

    connect(m_preparationRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRRun::onPreparationFinished);
    connect(m_waitTimer, &QTimer::timeout, this, &PDFOCRRun::onWaitTimeout);
    if (m_state)
    {
        connect(m_state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRRun::onRevisionChanged);
    }
}

PDFOCRRun::~PDFOCRRun()
{
    // Nothing of the state or of the runtime is touched here (see the class): the runner cancels
    // the preparation in its destructor, the runtime releases a running job of this interested
    // object by itself
}

void PDFOCRRun::abandon()
{
    // The run releases its own job - every job started for it (it is their interested object);
    // nobody else does
    if (PDFOCRRuntime* runtime = m_runtime.data())
    {
        runtime->releaseJobsOf(this);
    }

    // The job outlives the run's interest (the runtime keeps it until its workers end): nothing of it reaches
    // the run any more - a late page would land in the state of a tool, which is retired but not deleted yet
    if (PDFOCRRuntimeJob* job = m_job.data())
    {
        disconnect(job, nullptr, this, nullptr);
    }
    m_job.clear();
    m_jobObject = nullptr;
    m_preparationRunner->cancel();
    m_waitTimer->stop();

    if (!m_isRunning)
    {
        return;
    }

    PDFOCRRunReport report;
    report.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    report.keptResults = m_keptResults;
    finish(report);
}

PDFOCRPartOutcome PDFOCRRun::start(const PDFOCRRunPlan& plan)
{
    if (m_isRunning)
    {
        return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("A recognition is already running."));
    }

    PDFOCRRuntime* runtime = m_runtime.data();
    if (!m_state || !runtime || runtime->isShutDown())
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    }

    // R13a-5: no recognition starts while an import or a removal of models runs (the other half of the gate of the
    // runtime, (e) of pdfocrruntime.h); the sentence reaches the caller (the workspace returns it, the page shows it)
    const PDFOCRRuntimeRefusal modelWork = runtime->getRecognitionStartRefusal();
    if (modelWork != PDFOCRRuntimeRefusal::None)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(modelWork));
    }

    QString reason;
    if (!m_state->checkPlanTicket(plan.ticket, &reason))
    {
        return PDFOCRPartOutcome::refused(reason);
    }

    if (!plan.canStartAfterAnalysis())
    {
        return PDFOCRPartOutcome::refused(plan.refusal.isEmpty() ? PDFTranslationContext::tr("Recognition cannot be started.") : plan.refusal);
    }

    if (!PDFOCRDocumentState::isActivityTransitionAllowed(m_state->getActivity(), PDFOCRActivity::Preparing))
    {
        return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("The tool is busy; the recognition can be started when its current work ends."));
    }

    // The run first, the state after it (its signals run slots). The configuration of every page of
    // the plan is the one of the start (W03): the configuration of the plan with the page exception
    // of now - the job is the plan that was started. Bounded by the pages of the plan.
    m_plan = plan;
    m_pageConfigurations.clear();
    m_pageRegions.clear();
    const PDFOCRSession* session = m_state->getSession();
    for (const PDFOCRRunPagePlan& page : plan.pages)
    {
        if (page.outcome != PDFOCRRunPagePlan::Outcome::Skip)
        {
            const std::optional<PDFOCRPageOverride> pageOverride = session->getPageOverride(page.pageIndex);
            m_pageConfigurations[page.pageIndex] = PDFOCRConfigurationResolver::resolve(plan.configuration, pageOverride ? &*pageOverride : nullptr, nullptr);
        }

        // The regions of every page of the plan are the ones of the start too (R10c-14): a region drawn while the
        // run prepares reaches neither the plan after the analysis nor the job (its languages were not resolved for it)
        const PDFOCRPageResult* record = session->getPage(page.pageIndex);
        if (record && !record->regions.empty())
        {
            m_pageRegions[page.pageIndex] = record->regions;
        }
    }

    ++m_generation;
    m_revision = plan.ticket.revision;
    m_isRunning = true;
    m_isPreparing = true;
    m_isAnalyzing = plan.unanalyzedCount > 0;
    m_isStopping = false;
    m_savedStates.clear();
    m_pagesInWork.clear();
    m_previousResults.clear();
    m_reviewOnlyPages.clear();
    m_comparedPages.clear();
    m_totalPages = plan.recognizeCount + plan.unanalyzedCount;
    m_finishedPages = 0;
    m_failedPages = 0;
    m_failedBeforeJob = 0;
    m_keptResults = 0;
    m_timer.start();
    m_jobTimer.invalidate();

    // The pages the run will recognize: a candidate of an earlier run for one of them is outdated by
    // this run (R11a-17), and they are in work from the first moment of Preparing - an edit is
    // refused with the reason "in work", the run never replaces a correction made meanwhile (R11a-5)
    m_pagesInWork = PDFOCRRunHelper::getWorkPages(m_plan);

    // The pages of the run for the other parts (the result card), before any signal of the state
    if (PDFOCRRunData* data = m_state->getRevisionData<PDFOCRRunData>(m_revision))
    {
        PDFOCRRunHelper::setRunPages(*data, m_plan);
        data->restoredPages.clear();
        for (const PDFInteger pageIndex : m_pagesInWork)
        {
            data->candidates.erase(pageIndex);
        }
    }

    const quint64 generation = m_generation;
    QPointer<PDFOCRRun> self(this);
    m_state->setPagesInWork(m_revision, m_pagesInWork);
    if (!isRunAlive(self, generation))
    {
        return PDFOCRPartOutcome::done();
    }
    m_state->setActivity(PDFOCRActivity::Preparing);
    if (!m_isAnalyzing && isRunAlive(self, generation))
    {
        // Nothing to analyze: the started plan is the final plan (its skipped pages are marked)
        takeFinalPlan(m_plan);
    }
    if (isRunAlive(self, generation))
    {
        startPreparation();
    }
    return PDFOCRPartOutcome::done();
}

void PDFOCRRun::stop()
{
    if (!m_isRunning || m_isStopping)
    {
        return;
    }

    if (m_isPreparing)
    {
        // Nothing was recognized: the run ends now (the canceled work holds its lease until its
        // data die)
        m_preparationRunner->cancel();
        m_waitTimer->stop();

        PDFOCRRunReport report;
        report.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, PDFTranslationContext::tr("The recognition was not started.") };
        finish(report);
        return;
    }

    m_isStopping = true;
    if (PDFOCRRuntimeJob* job = m_job.data())
    {
        job->stop();
    }
    m_state->setActivity(PDFOCRActivity::Stopping);
}

bool PDFOCRRun::isRunning() const
{
    return m_isRunning;
}

int PDFOCRRun::getLiveWorks() const
{
    return m_liveWorks->load(std::memory_order_acquire);
}

PDFOCRRunProgress PDFOCRRun::getProgress() const
{
    PDFOCRRunProgress progress;
    if (!m_isRunning)
    {
        return progress;
    }

    progress.isPreparing = m_isPreparing;
    progress.isStopping = m_isStopping;
    progress.totalPages = m_totalPages;
    progress.finishedPages = m_finishedPages;
    progress.failedPages = m_failedPages;
    progress.elapsedMilliseconds = m_timer.isValid() ? m_timer.elapsed() : 0;

    // The pages that failed before the job plus the pages of the job: the workers count a page
    // before its result reaches this thread
    int jobPages = m_totalPages - m_failedBeforeJob;
    int jobFinishedPages = m_finishedPages - m_failedBeforeJob;
    int jobFailedPages = m_failedPages - m_failedBeforeJob;
    if (const PDFOCRRuntimeJob* job = m_job.data())
    {
        const PDFOCRJobController::Progress jobProgress = job->getProgress();
        jobFinishedPages = qMax(jobFinishedPages, jobProgress.finishedPages);
        jobFailedPages = qMax(jobFailedPages, jobProgress.failedPages);
        progress.activePages = jobProgress.activePages;
        progress.workerCount = jobProgress.workerCount;
    }
    progress.finishedPages = m_failedBeforeJob + jobFinishedPages;
    progress.failedPages = m_failedBeforeJob + jobFailedPages;

    // The remaining time from the numbers of the job only
    if (jobFinishedPages >= REMAINING_ESTIMATE_PAGES && m_jobTimer.isValid() && jobPages > jobFinishedPages)
    {
        const qint64 elapsed = m_jobTimer.elapsed();
        progress.remainingMilliseconds = elapsed * qint64(jobPages - jobFinishedPages) / qint64(jobFinishedPages);
    }
    else if (progress.totalPages > 0 && progress.finishedPages >= progress.totalPages)
    {
        progress.remainingMilliseconds = 0;
    }

    return progress;
}

bool PDFOCRRun::isRunAlive(const QPointer<PDFOCRRun>& self, quint64 generation) const
{
    return self && m_isRunning && m_generation == generation && m_state->isCurrentRevision(m_revision);
}

PDFOCRConfiguration PDFOCRRun::getPageConfiguration(PDFInteger pageIndex) const
{
    auto it = m_pageConfigurations.find(pageIndex);
    return it != m_pageConfigurations.cend() ? it->second : m_plan.configuration;
}

void PDFOCRRun::onRevisionChanged()
{
    // The state holds another revision: nothing of this run reaches it any more
    if (m_isRunning)
    {
        abandon();
    }
}

void PDFOCRRun::onWaitTimeout()
{
    if (getLiveWorks() == 0)
    {
        m_waitTimer->stop();
        if (m_isRunning && m_isPreparing)
        {
            startPreparation();
        }
    }
}

void PDFOCRRun::startPreparation()
{
    if (!m_isRunning || !m_isPreparing || m_preparationRunner->isRunning())
    {
        return;
    }

    // At most one preparation alive (R9a-16): a canceled one of this run still runs
    if (getLiveWorks() > 0)
    {
        if (!m_waitTimer->isActive())
        {
            m_waitTimer->start();
        }
        return;
    }

    PDFOCRRuntime* runtime = m_runtime.data();
    PDFOCRRecognitionLeasePointer lease = runtime ? runtime->createRecognitionLease() : nullptr;
    const PDFOCRRevisionEnvironmentPointer environment = m_state->getEnvironment();
    if (!lease || !environment)
    {
        PDFOCRRunReport report;
        report.outcome = PDFOCRPartOutcome::failed(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
        finish(report);
        return;
    }

    // What the work does: the analysis of the pages NeedsAnalysis (with their fingerprints and
    // those still missing), or the models of the final plan and the fingerprints still missing
    std::vector<PDFInteger> analyzedPages;
    std::vector<PDFInteger> fingerprintPages;
    PDFOCRModelManager::ResolveTask resolveTask;
    for (const PDFOCRRunPagePlan& page : m_plan.pages)
    {
        if (page.outcome == PDFOCRRunPagePlan::Outcome::NeedsAnalysis)
        {
            analyzedPages.push_back(page.pageIndex);
        }
        else if (page.outcome == PDFOCRRunPagePlan::Outcome::Recognize && m_state->getPageFingerprint(page.pageIndex).isEmpty())
        {
            fingerprintPages.push_back(page.pageIndex);
        }
    }

    if (!m_isAnalyzing)
    {
        // The models are never downloaded here: the resolution works on copies of the list
        std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(m_plan.configuration.engineId);
        if (!factory || factory->usesManagedModels())
        {
            resolveTask = runtime->getModelManager()->createResolveTask(m_plan.configuration.engineId, m_plan.languages, m_plan.configuration.profile);
        }
    }

    // The work holds only its copies: the lease, the environment, the resolution task (counted as
    // a live work until they die), the pages
    std::shared_ptr<const PDFOCRRunHelper::LiveWork> live = std::make_shared<const PDFOCRRunHelper::LiveWork>(m_liveWorks, std::move(lease), environment, std::move(resolveTask));
    m_preparationRunner->start([live, analyzedPages, fingerprintPages](PDFOCRTaskControl* control) -> std::any
    {
        PDFOCRFontCacheGuard fontCacheGuard(live->getEnvironment());
        control->setTotal(qint64(analyzedPages.size() + fingerprintPages.size()));
        return PDFOCRRunHelper::prepare(live->getEnvironment(), analyzedPages, fingerprintPages, live->getResolveTask(), control);
    });
}

void PDFOCRRun::onPreparationFinished(int workGeneration)
{
    Q_UNUSED(workGeneration);

    if (!m_isRunning || !m_isPreparing)
    {
        return;
    }

    const PDFOCRRunPreparation* result = m_preparationRunner->getResultOf<PDFOCRRunPreparation>();
    if (!result)
    {
        const QString errorText = m_preparationRunner->getErrorText();
        PDFOCRRunReport report;
        report.outcome = PDFOCRPartOutcome::failed(errorText.isEmpty() ? PDFTranslationContext::tr("Unexpected error.") : errorText);
        finish(report);
        return;
    }

    const PDFOCRRunPreparation preparation = *result;
    const quint64 revision = m_revision;
    const quint64 generation = m_generation;
    QPointer<PDFOCRRun> self(this);

    // A missing or damaged model (frame convert-ocr-run-error; never a download)
    if (preparation.hasModels && preparation.models.error)
    {
        PDFOCRRunReport report;
        report.summary.criticalError = preparation.models.error;
        report.outcome = PDFOCRPartOutcome::failed(preparation.models.error.message);
        finish(report);
        return;
    }

    // The reason of a failed analysis or fingerprint is the error of the page, as the page pass
    // keeps it (the page fails before the job with it)
    if (!preparation.pageErrors.empty())
    {
        if (PDFOCRPagePassData* data = m_state->getRevisionData<PDFOCRPagePassData>(revision))
        {
            for (const auto& [pageIndex, error] : preparation.pageErrors)
            {
                data->errors[pageIndex] = PDFOCRError::create(PDFOCRErrorCode::Unknown, error, PDFTranslationContext::tr("Analysis"));
            }
        }
    }

    // The analyses and the fingerprints into the state (its signals run slots)
    for (const auto& [pageIndex, analysis] : preparation.analyses)
    {
        m_state->setPageAnalysis(revision, pageIndex, analysis);
        if (!isRunAlive(self, generation))
        {
            return;
        }
    }
    for (const auto& [pageIndex, fingerprint] : preparation.fingerprints)
    {
        m_state->setPageFingerprint(revision, pageIndex, fingerprint);
        if (!isRunAlive(self, generation))
        {
            return;
        }
    }

    if (m_isAnalyzing)
    {
        // Every page is analyzed now: the plan again, with the configuration of the plan and the
        // configurations of its pages taken at the start (W03)
        std::vector<PDFInteger> pages;
        pages.reserve(m_plan.pages.size());
        for (const PDFOCRRunPagePlan& page : m_plan.pages)
        {
            pages.push_back(page.pageIndex);
        }

        PDFOCRRunPlanInput input = PDFOCRRunPlanner::createInput(m_state, pages, m_plan.policy, m_runtime.data(), m_plan.configuration, m_pageConfigurations);

        // The regions of each page are the ones the run was planned with (R10c-14), not the ones of the session now: a
        // region drawn by a direct call of the session while the run prepared would else decide the plan (a region beside
        // the text of a page "Recognize only the drawn regions"), while the job recognizes the page without it.
        // Bounded by the pages of the plan.
        for (PDFOCRRunPageInput& pageInput : input.pages)
        {
            auto regionsIt = m_pageRegions.find(pageInput.pageIndex);
            pageInput.regions = regionsIt != m_pageRegions.cend() ? regionsIt->second : std::vector<PDFOCRRegion>();
        }

        PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        if (!plan.canStart())
        {
            takeFinalPlan(plan);
            if (!isRunAlive(self, generation))
            {
                return;
            }

            PDFOCRRunReport report;
            report.outcome = PDFOCRPartOutcome::refused(plan.refusal.isEmpty() ? PDFTranslationContext::tr("Recognition cannot be started.") : plan.refusal);
            finish(report);
            return;
        }

        m_isAnalyzing = false;
        takeFinalPlan(plan);
        if (isRunAlive(self, generation))
        {
            startPreparation();
        }
        return;
    }

    // The models are resolved: the job
    PDFOCRResolvedModelSet models;
    if (preparation.hasModels)
    {
        models = preparation.models.set;
    }
    else
    {
        // An engine without managed models
        models.dataPath = QStringLiteral("-");
        models.languages = m_plan.languages;
        models.profile = m_plan.configuration.profile;
    }
    startJob(models);
}

void PDFOCRRun::takeFinalPlan(PDFOCRRunPlan plan)
{
    m_plan = std::move(plan);
    m_totalPages = m_plan.recognizeCount;
    const quint64 revision = m_revision;
    const quint64 generation = m_generation;
    QPointer<PDFOCRRun> self(this);

    // The skipped pages for the result card, and in the session when they have no result (a
    // skip never replaces a result, RN09)
    std::vector<PDFOCRRunPagePlan> skippedPages;
    for (const PDFOCRRunPagePlan& page : m_plan.pages)
    {
        if (page.outcome == PDFOCRRunPagePlan::Outcome::Skip)
        {
            skippedPages.push_back(page);
        }
    }
    if (PDFOCRRunData* data = m_state->getRevisionData<PDFOCRRunData>(revision))
    {
        PDFOCRRunHelper::setRunPages(*data, m_plan);
    }

    // A page the final plan drops is released (R11a-5)
    m_pagesInWork = PDFOCRRunHelper::getWorkPages(m_plan);
    m_state->setPagesInWork(revision, m_pagesInWork);
    if (!isRunAlive(self, generation))
    {
        return;
    }

    const PDFOCRRevisionEnvironmentPointer environment = m_state->getEnvironment();
    for (const PDFOCRRunPagePlan& page : skippedPages)
    {
        const PDFOCRPageResult* existing = m_state->getSession()->getPage(page.pageIndex);
        if (existing && (existing->hasResult() || existing->state == PDFOCRPageState::Stale))
        {
            continue;
        }

        PDFOCRPageResult result;
        result.pageIndex = page.pageIndex;
        result.pageLabel = environment ? PDFOCRPagePreparer::getPageLabel(environment->getDocument(), page.pageIndex) : QString();
        result.pageFingerprint = m_state->getPageFingerprint(page.pageIndex);
        if (existing)
        {
            result.regions = existing->regions;
        }
        if (const PDFOCRPageAnalysis* analysis = m_state->getPageAnalysis(page.pageIndex))
        {
            result.analysis = *analysis;
        }

        if (page.skipReason == PDFOCRRunPagePlan::SkipReason::TooLarge)
        {
            result.state = PDFOCRPageState::Error;
            result.error = PDFOCRError::create(PDFOCRErrorCode::ImageTooLarge, page.skipText);
        }
        else
        {
            result.state = PDFOCRPageState::Skipped;
            result.skipReason = page.skipText;
            result.error = PDFOCRError::create(PDFOCRErrorCode::None, page.skipText, PDFTranslationContext::tr("Existing text policy"));
        }

        m_state->setPageResult(revision, std::move(result));
        if (!isRunAlive(self, generation))
        {
            return;
        }
    }
}

void PDFOCRRun::startJob(const PDFOCRResolvedModelSet& models)
{
    PDFOCRRuntime* runtime = m_runtime.data();
    const PDFOCRRevisionEnvironmentPointer environment = m_state->getEnvironment();
    if (!runtime || !environment)
    {
        PDFOCRRunReport report;
        report.outcome = PDFOCRPartOutcome::failed(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
        finish(report);
        return;
    }

    const quint64 revision = m_revision;
    const quint64 generation = m_generation;
    QPointer<PDFOCRRun> self(this);
    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPagePassData* passData = m_state->getRevisionData<PDFOCRPagePassData>(revision);

    // The description of the job (RN12), one task per page to recognize
    PDFOCRJobDescription description;
    description.jobId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    description.documentFingerprint = m_state->getDocumentFingerprint();
    description.configuration = m_plan.configuration;
    description.models = models;

    // The pages of the job are the pages in work from here on (a page that cannot run leaves them below)
    std::vector<PDFOCRPageResult> failedPages;
    m_pagesInWork.clear();
    for (const PDFOCRRunPagePlan& page : m_plan.pages)
    {
        if (page.outcome != PDFOCRRunPagePlan::Outcome::Recognize)
        {
            continue;
        }

        const PDFOCRPageAnalysis* analysis = m_state->getPageAnalysis(page.pageIndex);
        const QByteArray fingerprint = m_state->getPageFingerprint(page.pageIndex);
        if (!analysis || fingerprint.isEmpty())
        {
            // Its content cannot be bound to a result (a failed fingerprint): an error of the page,
            // with the reason of the failed analysis when it is known
            PDFOCRPageResult result;
            result.pageIndex = page.pageIndex;
            result.state = PDFOCRPageState::Error;
            auto errorIt = passData ? passData->errors.find(page.pageIndex) : std::map<PDFInteger, PDFOCRError>::const_iterator();
            if (passData && errorIt != passData->errors.cend() && errorIt->second.isError())
            {
                result.error = errorIt->second;
            }
            else
            {
                result.error = PDFOCRError::create(PDFOCRErrorCode::RasterizationFailed, PDFTranslationContext::tr("The content of the page cannot be read."), PDFTranslationContext::tr("Analysis"));
            }
            failedPages.push_back(std::move(result));
            continue;
        }

        // F-2 (SECURITY_TODO 108): the corners of a perspective are checked against the page of the held revision where
        // they are used - a parked result of a project returns to a page with the corners the file gave it. A page whose
        // corners fail the one rule fails before the job with its reason; the run goes on with the other pages.
        PDFOCRConfiguration pageConfiguration = getPageConfiguration(page.pageIndex);
        if (pageConfiguration.preprocessing.perspective)
        {
            const PDFPage* documentPage = environment->getDocument()->getCatalog()->getPage(size_t(page.pageIndex));
            const QRectF cropBox = documentPage ? documentPage->getCropBox().normalized() : QRectF();
            const PDFOCRPartOutcome perspective = PDFOCRRegionEdits::validatePerspectiveOfPage(*pageConfiguration.preprocessing.perspective, cropBox);
            if (!perspective.isDone())
            {
                PDFOCRPageResult result;
                result.pageIndex = page.pageIndex;
                result.state = PDFOCRPageState::Error;
                result.error = PDFOCRError::create(PDFOCRErrorCode::InvalidConfiguration, perspective.reason, PDFTranslationContext::tr("Preprocessing"));
                failedPages.push_back(std::move(result));
                continue;
            }
        }

        PDFOCRPageTask task;
        task.pageIndex = page.pageIndex;
        task.configuration = std::move(pageConfiguration);
        task.pageLabel = PDFOCRPagePreparer::getPageLabel(environment->getDocument(), page.pageIndex);
        task.pageFingerprint = fingerprint;
        task.analysis = *analysis;
        task.maskedRectangles = task.analysis.annotationRectangles;
        task.maskedRectangles.insert(task.maskedRectangles.end(), task.analysis.redactionRectangles.begin(), task.analysis.redactionRectangles.end());
        if (page.isTextMasked)
        {
            // The existing text is not recognized again (RN06)
            task.maskedRectangles.insert(task.maskedRectangles.end(), task.analysis.textRectangles.begin(), task.analysis.textRectangles.end());
        }

        // The regions of the snapshot of start() (R10c-14)
        if (auto regionsIt = m_pageRegions.find(page.pageIndex); regionsIt != m_pageRegions.cend())
        {
            task.regions = regionsIt->second;
        }

        if (const PDFOCRPageResult* existing = session->getPage(page.pageIndex))
        {
            task.generation = existing->generation + 1;
            task.skipBlankDetection = existing->blankDetectionOverridden;

            if (existing->hasResult() || existing->state == PDFOCRPageState::Stale)
            {
                m_previousResults.insert(page.pageIndex);
            }
            else
            {
                m_savedStates[page.pageIndex] = existing->state;
            }
        }
        else
        {
            task.generation = 1;
        }

        if (page.isReviewOnly)
        {
            m_reviewOnlyPages.insert(page.pageIndex);
        }
        if (page.isCompared)
        {
            m_comparedPages.insert(page.pageIndex);
        }
        m_pagesInWork.insert(page.pageIndex);
        description.pages.push_back(std::move(task));
    }

    m_totalPages = int(description.pages.size() + failedPages.size());
    m_finishedPages = int(failedPages.size());
    m_failedPages = int(failedPages.size());
    m_failedBeforeJob = int(failedPages.size());

    // The pages that cannot run (state of the run first, the state after it)
    for (PDFOCRPageResult& result : failedPages)
    {
        m_state->setPageResult(revision, std::move(result));
        if (!isRunAlive(self, generation))
        {
            return;
        }
    }

    if (description.pages.empty())
    {
        PDFOCRRunReport report;
        report.summary.totalPages = m_totalPages;
        report.summary.errorPages = m_failedPages;
        report.outcome = PDFOCRPartOutcome::failed(PDFTranslationContext::tr("No page could be recognized."));
        finish(report);
        return;
    }

    // The pages without a result wait as Pending; their states come back when the start fails
    for (const auto& [pageIndex, savedState] : m_savedStates)
    {
        Q_UNUSED(savedState);
        session->setPageState(pageIndex, PDFOCRPageState::Pending);
        if (!isRunAlive(self, generation))
        {
            return;
        }
    }

    m_state->setPagesInWork(revision, m_pagesInWork);
    if (!isRunAlive(self, generation))
    {
        return;
    }

    PDFOCRRuntimeRefusal refusal = PDFOCRRuntimeRefusal::None;
    PDFOCRRuntimeJob* job = runtime->startJob(environment, std::move(description), this, &refusal);
    if (!job)
    {
        PDFOCRRunReport report;
        report.outcome = PDFOCRPartOutcome::failed(PDFOCRRuntime::getRefusalText(refusal));
        finish(report);
        return;
    }

    m_job = job;
    m_jobObject = job;
    m_isPreparing = false;
    m_jobTimer.start();

    // The job belongs to the runtime: its results come queued in this thread (PDFOCRRuntimeJob)
    connect(job, &PDFOCRRuntimeJob::pageFinished, this, &PDFOCRRun::onJobPageFinished);
    connect(job, &PDFOCRRuntimeJob::finished, this, &PDFOCRRun::onJobFinished);
    connect(job, &QObject::destroyed, this, &PDFOCRRun::onJobDestroyed);

    m_state->setActivity(PDFOCRActivity::Recognizing);
}

void PDFOCRRun::onJobPageFinished(const PDFOCRPageResult& result)
{
    if (!m_isRunning || sender() != m_jobObject || m_pagesInWork.count(result.pageIndex) == 0)
    {
        return;
    }

    const quint64 revision = m_revision;
    const quint64 generation = m_generation;
    const PDFInteger pageIndex = result.pageIndex;
    QPointer<PDFOCRRun> self(this);

    // The run first
    m_pagesInWork.erase(pageIndex);
    m_savedStates.erase(pageIndex);
    ++m_finishedPages;
    if (result.state == PDFOCRPageState::Error)
    {
        ++m_failedPages;
    }

    PDFOCRPageResult pageResult = result;
    pageResult.reviewOnly = m_reviewOnlyPages.count(pageIndex) > 0;
    const bool isRecognized = pageResult.hasResult();

    if (isRecognized && m_comparedPages.count(pageIndex) > 0)
    {
        // A corrected page: the new result waits for the comparison (stage O3), the corrections stay
        if (PDFOCRRunData* data = m_state->getRevisionData<PDFOCRRunData>(revision))
        {
            data->candidates[pageIndex] = std::move(pageResult);
        }
    }
    else if (!isRecognized && m_previousResults.count(pageIndex) > 0)
    {
        // A stopped or failed rerun keeps the previous result (JOB-05)
        ++m_keptResults;
    }
    else
    {
        m_state->setPageResult(revision, std::move(pageResult));
        if (!isRunAlive(self, generation))
        {
            return;
        }
    }

    // Logarithmic: a run of n pages costs no n^2 here
    m_state->removePageInWork(revision, pageIndex);
    if (!isRunAlive(self, generation))
    {
        return;
    }

    Q_EMIT pageFinished(pageIndex);
}

void PDFOCRRun::onJobFinished(const PDFOCRJobSummary& summary)
{
    if (!m_isRunning || sender() != m_jobObject)
    {
        return;
    }

    // The ended job lives on until the runtime deletes it: nothing of it reaches the run any more
    if (PDFOCRRuntimeJob* job = m_job.data())
    {
        disconnect(job, nullptr, this, nullptr);
    }
    m_job.clear();
    m_jobObject = nullptr;

    PDFOCRRunReport report;
    report.summary = summary;
    report.keptResults = m_keptResults;
    if (summary.criticalError)
    {
        report.outcome = PDFOCRPartOutcome::failed(summary.criticalError.message);
    }
    else if (summary.canceled || m_isStopping)
    {
        report.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }
    else
    {
        report.outcome = PDFOCRPartOutcome::done();
    }
    finish(report);
}

void PDFOCRRun::onJobDestroyed(QObject* object)
{
    // Only the pointer is forgotten here; a run, which lost its job without its end, ends from the
    // event loop
    if (object && object == m_jobObject)
    {
        m_jobObject = nullptr;
        QMetaObject::invokeMethod(this, &PDFOCRRun::onJobLost, Qt::QueuedConnection);
    }
}

void PDFOCRRun::onJobLost()
{
    if (!m_isRunning || m_isPreparing || m_job || m_jobObject)
    {
        return;
    }

    PDFOCRRunReport report;
    report.outcome = PDFOCRPartOutcome::failed(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    report.keptResults = m_keptResults;
    finish(report);
}

void PDFOCRRun::finish(PDFOCRRunReport report)
{
    if (!m_isRunning)
    {
        return;
    }

    // The run first: a slot of the state below finds it ended
    report.elapsedMilliseconds = m_timer.isValid() ? m_timer.elapsed() : 0;
    const quint64 revision = m_revision;
    const std::map<PDFInteger, PDFOCRPageState> savedStates = std::move(m_savedStates);

    // The pages are published from start() (R11a-5): every way out releases what the state holds
    // (no other activity can publish pages while the run runs; the call emits only on a change)
    const bool hadPagesInWork = !m_pagesInWork.empty() || (m_state && !m_state->getPagesInWork().empty());
    m_isRunning = false;
    m_isPreparing = false;
    m_isAnalyzing = false;
    m_isStopping = false;
    m_savedStates.clear();
    m_pagesInWork.clear();
    m_waitTimer->stop();
    m_preparationRunner->cancel();
    if (PDFOCRRuntimeJob* job = m_job.data())
    {
        disconnect(job, nullptr, this, nullptr);
        if (PDFOCRRuntime* runtime = m_runtime.data())
        {
            runtime->releaseJob(job);
        }
    }
    m_job.clear();
    m_jobObject = nullptr;

    QPointer<PDFOCRRun> self(this);
    if (m_state)
    {
        // The pages never delivered get their states back - also after a new revision abandoned the
        // run: Pending means nothing outside of a run (a record without a result keeps its index).
        // The run data name them first (R10c-6: their records are no results of this run); bounded by
        // the saved states.
        PDFOCRSession* session = m_state->getSession();
        if (PDFOCRRunData* data = m_state->isCurrentRevision(revision) ? m_state->getRevisionData<PDFOCRRunData>(revision) : nullptr)
        {
            data->restoredPages.clear();
            for (const auto& [pageIndex, state] : savedStates)
            {
                Q_UNUSED(state);
                const PDFOCRPageResult* record = session->getPage(pageIndex);
                if (record && record->state == PDFOCRPageState::Pending)
                {
                    data->restoredPages.push_back(pageIndex);
                }
            }
        }
        for (const auto& [pageIndex, state] : savedStates)
        {
            const PDFOCRPageResult* record = session->getPage(pageIndex);
            if (record && record->state == PDFOCRPageState::Pending)
            {
                session->setPageState(pageIndex, state);
                if (!self)
                {
                    return;
                }
            }
        }
    }

    if (m_state && m_state->isCurrentRevision(revision))
    {
        if (hadPagesInWork && m_state->isCurrentRevision(revision))
        {
            m_state->setPagesInWork(revision, std::set<PDFInteger>());
            if (!self)
            {
                return;
            }
        }

        if (m_state->isCurrentRevision(revision))
        {
            m_state->setActivity(PDFOCRActivity::None);
            if (!self)
            {
                return;
            }
        }
    }

    Q_EMIT finished(report);
}

}   // namespace pdf

#include "moc_pdfocrrun.cpp"
