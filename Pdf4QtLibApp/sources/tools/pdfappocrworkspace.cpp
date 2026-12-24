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

#include "pdfappocrworkspace.h"
#include "pdfappcontext.h"
#include "pdfappdocumentpermissions.h"
#include "pdfapplocale.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrengine.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrapplyplan.h"
#include "pdfocrpagepass.h"
#include "pdfocrregionedits.h"
#include "pdfocrrepository.h"
#include "pdfocrrerun.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"

#include <QJsonDocument>
#include <QMenu>
#include <QSet>
#include <QWidget>

#include <algorithm>
#include <any>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace pdf
{

/// Helpers of the workspace
class PDFAppOcrWorkspaceHelper
{
public:
    PDFAppOcrWorkspaceHelper() = delete;

    /// The configuration as the bytes the "untouched by the user" comparison uses
    static QByteArray toBytes(const PDFOCRConfiguration& configuration)
    {
        return QJsonDocument(configuration.toJson()).toJson(QJsonDocument::Compact);
    }

    /// The order of the pages of a plan (ascending)
    static bool isPageBefore(const PDFOCRRunPagePlan& page, PDFInteger pageIndex)
    {
        return page.pageIndex < pageIndex;
    }

    static bool isConflictBefore(const std::pair<PDFInteger, QString>& left, const std::pair<PDFInteger, QString>& right)
    {
        return left.first < right.first;
    }

    /// Adds \p delta to the count of the outcome in the plan
    static void count(PDFOCRRunPlan* plan, PDFOCRRunPagePlan::Outcome outcome, int delta)
    {
        switch (outcome)
        {
            case PDFOCRRunPagePlan::Outcome::Recognize:
                plan->recognizeCount += delta;
                break;
            case PDFOCRRunPagePlan::Outcome::Skip:
                plan->skipCount += delta;
                break;
            case PDFOCRRunPagePlan::Outcome::NeedsAnalysis:
                plan->unanalyzedCount += delta;
                break;
        }
    }

    /// The count as an int of the frame (bounded)
    static int toCount(size_t count)
    {
        return int(qMin<size_t>(count, size_t(std::numeric_limits<int>::max())));
    }

    /// The languages a recognized page adds to the common ones (its own, its regions'), each once.
    /// Bounded by the languages of the page and its regions.
    static QStringList getPageLanguages(const PDFOCRRunPageInput& page, const QStringList& common)
    {
        QStringList languages;
        addLanguages(languages, common, page.effectiveConfiguration.languages);
        for (const PDFOCRRegion& region : page.regions)
        {
            addLanguages(languages, common, region.configuration.languages);
        }
        return languages;
    }

    /// Appends the languages of \p added, which are neither common nor in \p languages yet
    static void addLanguages(QStringList& languages, const QStringList& common, const QStringList& added)
    {
        for (const QString& language : added)
        {
            if (!common.contains(language) && !languages.contains(language))
            {
                languages << language;
            }
        }
    }

    /// Counts the languages of a page in or out of the kept plan
    static void countLanguages(std::map<QString, int>& counts, const QStringList& languages, int delta)
    {
        for (const QString& language : languages)
        {
            int& count = counts[language];
            count += delta;
            if (count <= 0)
            {
                counts.erase(language);
            }
        }
    }
};

PDFAppOcrWorkspace::PDFAppOcrWorkspace(PDFAppContext* context, QObject* parent) :
    BaseClass(parent),
    m_context(context),
    m_runtime(context ? context->getOcrRuntime() : nullptr)
{
    m_state = new PDFOCRDocumentState(this);
    m_pagePass = new PDFOCRPagePass(m_state, this);
    m_run = new PDFOCRRun(m_state, m_runtime.data(), this);
    m_arbiter = new PDFAppOcrCanvasArbiter(this);
    m_reviewCursor = new PDFOCRReviewCursor(m_state, this);
    m_rerun = new PDFOCRRerun(m_state, m_runtime.data(), this);

    // The page of the current word of the review is the page the canvas shows
    connect(m_reviewCursor, &PDFOCRReviewCursor::currentWordChanged, this, &PDFAppOcrWorkspace::onReviewWordChanged);

    // The state, its session and the run are children: plain connections. A change of one page plans
    // that page again in the kept plan; the others plan the checked pages again (see the class).
    connect(m_state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrWorkspace::onStateChanged);
    connect(m_state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrWorkspace::onStateChanged);
    connect(m_state, &PDFOCRDocumentState::checkedPagesChanged, this, &PDFAppOcrWorkspace::onCheckedPagesChanged);
    connect(m_state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrWorkspace::onStateChanged);
    connect(m_state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrWorkspace::onPhaseChanged);
    connect(m_state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrWorkspace::onStatePageChanged);
    connect(m_state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrWorkspace::onPagesInWorkChanged);
    connect(m_run, &PDFOCRRun::pageFinished, this, &PDFAppOcrWorkspace::onFactsChanged);
    connect(m_run, &PDFOCRRun::finished, this, &PDFAppOcrWorkspace::onRunFinished);

    m_isEngineAvailable = PDFAppOcrEngine::isEngineAvailable();

    if (PDFOCRRuntime* runtime = m_runtime.data())
    {
        // The runtime belongs to the application: a foreign sender
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppOcrWorkspace::onModelsRefreshed);

        // The first open tool asks for the list of the installed models (off the thread; the
        // settings are read again when it arrives)
        if (!runtime->isShutDown() && !runtime->isModelListReady() && !runtime->isModelRefreshRunning())
        {
            runtime->refreshModels();
        }
    }

    loadSettings();
}

PDFAppOcrWorkspace::~PDFAppOcrWorkspace()
{
    // The order of the end (see the class): the parts, which work on the state, go before it -
    // Qt would delete the children in the order of their creation, the state first (a workspace
    // deleted without a retire has not even shut down before)
    delete m_rerun;
    m_rerun = nullptr;
    delete m_reviewCursor;
    m_reviewCursor = nullptr;
    delete m_run;
    m_run = nullptr;
    delete m_pagePass;
    m_pagePass = nullptr;
    delete m_arbiter;
    m_arbiter = nullptr;
}

PDFAppContext* PDFAppOcrWorkspace::getContext() const
{
    return m_context.data();
}

PDFOCRRuntime* PDFAppOcrWorkspace::getRuntime() const
{
    return m_runtime.data();
}

void PDFAppOcrWorkspace::updateEngine()
{
    const bool isEngineAvailable = PDFAppOcrEngine::isEngineAvailable();
    if (m_isEngineAvailable != isEngineAvailable)
    {
        // The engines of the registry decide a page too (an export-only engine): rare, all again
        m_isEngineAvailable = isEngineAvailable;
        m_forecastCache.invalidateAll();
        invalidate();
    }
}

PDFOCRRevisionEnvironmentPointer PDFAppOcrWorkspace::createEnvironment(const PDFDocumentPointer& document, const PDFDocumentToolRenderContext& rendering, const PDFCMSPointer& cms) const
{
    // The layers as the tab shows them now, the engine of the settings and the color management of
    // the tab (an immutable object; nullptr = the generic one)
    PDFOCRRevisionSettings settings;
    settings.document = document;
    settings.cms = cms;
    if (rendering.layerStates)
    {
        settings.optionalContentStates = *rendering.layerStates;
    }
    if (rendering.engine)
    {
        settings.rendererEngine = *rendering.engine;
    }
    return PDFOCRRevisionEnvironment::create(settings);
}

bool PDFAppOcrWorkspace::setDocument(const PDFDocumentPointer& document, quint64 version, const QString& filePath, const PDFDocumentToolRenderContext& rendering, const PDFCMSPointer& cms)
{
    if (m_isShutDown || !document)
    {
        return false;
    }

    const PDFOCRRevisionEnvironmentPointer& heldEnvironment = m_state->getEnvironment();
    if (heldEnvironment && heldEnvironment->getDocument() == document.data() && version == m_documentVersion)
    {
        // The same version again
        return false;
    }

    PDFOCRRevisionEnvironmentPointer environment = createEnvironment(document, rendering, cms);
    if (!environment)
    {
        return false;
    }

    // The run of the old revision is given up - the run releases its job itself, the runtime waits
    // for its workers (PDFOCRRun::abandon; its report may run slots); the page pass of the old
    // revision is dropped
    QPointer<PDFAppOcrWorkspace> self(this);
    m_run->abandon();
    if (!self || m_isShutDown)
    {
        return false;
    }
    m_pagePass->cancel();

    const bool isFirstRevision = m_state->getRevision() == 0;
    const PDFInteger pageCount = environment->getPageCount();
    const PDFInteger oldCurrentPage = m_currentPage;
    m_documentVersion = version;
    m_currentPage = pageCount > 0 ? qBound<PDFInteger>(0, m_currentPage, pageCount - 1) : -1;
    m_areFactsOld = true;
    m_isRunPlanOld = true;
    m_hasLastRun = false;

    // The slots of the parts run in the calls below
    m_state->setRevision(std::move(environment), createFacts(document.data(), filePath));
    if (!self || m_isShutDown)
    {
        return true;
    }

    if (isFirstRevision)
    {
        // "Pages: All" is the start of the tool. Bounded by the pages of the document.
        std::set<PDFInteger> pages;
        for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
        {
            pages.insert(pages.end(), pageIndex);
        }
        m_state->setCheckedPages(std::move(pages));
        if (!self || m_isShutDown)
        {
            return true;
        }
    }

    if (oldCurrentPage != m_currentPage)
    {
        Q_EMIT currentPageChanged();
    }
    return true;
}

void PDFAppOcrWorkspace::setCurrentPage(PDFInteger pageIndex)
{
    const PDFInteger pageCount = m_state->getPageCount();
    const PDFInteger currentPage = pageCount > 0 ? qBound<PDFInteger>(0, pageIndex, pageCount - 1) : -1;
    if (m_isShutDown || m_currentPage == currentPage)
    {
        return;
    }

    // The status says facts of the current page (frames 56, 117)
    m_currentPage = currentPage;
    m_areFactsOld = true;
    Q_EMIT currentPageChanged();
}

void PDFAppOcrWorkspace::loadSettings()
{
    PDFAppContext* context = m_context.data();
    PDFOCRRuntime* runtime = m_runtime.data();
    if (m_isShutDown || !context || !context->getDatabase() || !runtime)
    {
        return;
    }

    // Never while something runs (a run keeps the configuration it started with, a write the plan
    // it has): the settings are read when the activity is None again (onPhaseChanged)
    if (m_state->getActivity() != PDFOCRActivity::None)
    {
        m_isSettingsReloadPending = true;
        return;
    }
    m_isSettingsReloadPending = false;

    // The storage of the application behind the interface of the core; the load rules are the
    // core's (a stored value is untrusted, a missing engine or language is replaced there)
    PDFOcrRepository repository(context->getDatabase());
    const PDFOCRSettings settings(&repository);
    const PDFOCRLoadedConfiguration loaded = settings.loadConfiguration(PDFOCRSettingsContext::create(PDFAppLocale::getUiLanguage(), runtime->getModelManager()));

    m_loadedConfiguration = PDFAppOcrWorkspaceHelper::toBytes(loaded.configuration);
    m_areFactsOld = true;
    m_isRunPlanOld = true;

    // The session is a child of the state; its change comes back through the state
    m_state->getSession()->setConfiguration(loaded.configuration);
}

bool PDFAppOcrWorkspace::saveSettings()
{
    PDFAppContext* context = m_context.data();
    if (m_isShutDown || !context || !context->getDatabase())
    {
        return false;
    }

    PDFOcrRepository repository(context->getDatabase());
    PDFOCRSettings settings(&repository);
    return settings.saveConfiguration(m_state->getSession()->getConfiguration());
}

PDFOCRRunPlan PDFAppOcrWorkspace::planPages(const std::vector<PDFInteger>& pages) const
{
    // The model list of the runtime: a missing model refuses the run before it starts (never a
    // download). Bounded by the given pages.
    PDFOCRRunPlanInput input = PDFOCRRunPlanner::createInput(m_state, pages, m_state->getSessionData<PDFOCRRunPolicy>(), m_runtime.data());
    input.isEngineAvailable = input.isEngineAvailable && m_isEngineAvailable;
    m_plannedPageCount += qint64(input.pages.size());
    return PDFOCRRunPlanner::plan(input);
}

bool PDFAppOcrWorkspace::updateRunPlanPages() const
{
    using Helper = PDFAppOcrWorkspaceHelper;

    // The changed pages, which are checked (bounded by the changed pages)
    const std::set<PDFInteger>& checkedPages = m_state->getCheckedPages();
    std::vector<PDFInteger> pages;
    for (const PDFInteger pageIndex : m_changedPlanPages)
    {
        if (checkedPages.count(pageIndex))
        {
            pages.push_back(pageIndex);
        }
    }
    m_changedPlanPages.clear();
    if (pages.empty())
    {
        return true;
    }

    // The pages with the input of the kept plan (the engine, the models, the configuration, the
    // policy, the ticket are those of the kept plan: a change of any of them plans all again)
    PDFOCRRunPlanInput pageInput = PDFOCRRunPlanner::createInput(m_state, pages, m_runPlanBase.policy);
    PDFOCRRunPlanInput input = m_runPlanBase;
    input.pages = std::move(pageInput.pages);
    m_plannedPageCount += qint64(input.pages.size());
    const PDFOCRRunPlan partial = PDFOCRRunPlanner::plan(input);
    if (partial.pages.size() != input.pages.size())
    {
        return false;
    }

    // The union of the languages decides the errors of the plan: a change of the union as a SET
    // plans all again. The kept plan counts the pages of each language beyond the common ones, so
    // a page with its own languages is replaced alone while another page still has them
    // (logarithmic per page; bounded by the languages of the page).
    const QStringList& common = m_runPlanBase.configuration.languages;
    for (size_t i = 0; i < partial.pages.size(); ++i)
    {
        const PDFInteger pageIndex = partial.pages[i].pageIndex;
        auto oldIt = m_runPlanPageLanguages.find(pageIndex);
        if (oldIt != m_runPlanPageLanguages.end())
        {
            Helper::countLanguages(m_runPlanLanguageCounts, oldIt->second, -1);
            m_runPlanPageLanguages.erase(oldIt);
        }
        if (partial.pages[i].outcome == PDFOCRRunPagePlan::Outcome::Recognize)
        {
            QStringList languages = Helper::getPageLanguages(input.pages[i], common);
            if (!languages.isEmpty())
            {
                Helper::countLanguages(m_runPlanLanguageCounts, languages, 1);
                m_runPlanPageLanguages[pageIndex] = std::move(languages);
            }
        }
    }

    QSet<QString> languages(common.cbegin(), common.cend());
    for (const auto& [language, count] : m_runPlanLanguageCounts)
    {
        Q_UNUSED(count);
        languages.insert(language);
    }
    if (languages != QSet<QString>(m_runPlan.languages.cbegin(), m_runPlan.languages.cend()))
    {
        return false;
    }

    // The pages replaced in the kept plan, its counts with them (logarithmic per page)
    for (const PDFOCRRunPagePlan& pagePlan : partial.pages)
    {
        auto it = std::lower_bound(m_runPlan.pages.begin(), m_runPlan.pages.end(), pagePlan.pageIndex, &Helper::isPageBefore);
        if (it == m_runPlan.pages.end() || it->pageIndex != pagePlan.pageIndex)
        {
            return false;
        }

        Helper::count(&m_runPlan, it->outcome, -1);
        Helper::count(&m_runPlan, pagePlan.outcome, 1);
        *it = pagePlan;
    }

    // The conflicts of the regions of the pages planned now (bounded by the conflicts, one per page)
    const std::set<PDFInteger> plannedPages(pages.cbegin(), pages.cend());
    std::vector<std::pair<PDFInteger, QString>> conflicts;
    conflicts.reserve(m_runPlan.regionConflicts.size() + partial.regionConflicts.size());
    for (const std::pair<PDFInteger, QString>& conflict : m_runPlan.regionConflicts)
    {
        if (!plannedPages.count(conflict.first))
        {
            conflicts.push_back(conflict);
        }
    }
    conflicts.insert(conflicts.end(), partial.regionConflicts.cbegin(), partial.regionConflicts.cend());
    std::stable_sort(conflicts.begin(), conflicts.end(), &Helper::isConflictBefore);
    m_runPlan.regionConflicts = std::move(conflicts);

    m_runPlan.refusal = PDFOCRRunPlanner::getRefusal(m_runPlan);
    return true;
}

const PDFOCRRunPlan& PDFAppOcrWorkspace::getRunPlan() const
{
    if (!m_isRunPlanOld && !m_changedPlanPages.empty() && !updateRunPlanPages())
    {
        m_isRunPlanOld = true;
    }

    if (m_isRunPlanOld)
    {
        // The checked pages and the policy the page selection keeps in the state
        const std::set<PDFInteger>& checkedPages = m_state->getCheckedPages();
        const std::vector<PDFInteger> pages(checkedPages.begin(), checkedPages.end());

        PDFOCRRunPlanInput input = PDFOCRRunPlanner::createInput(m_state, pages, m_state->getSessionData<PDFOCRRunPolicy>(), m_runtime.data());
        input.isEngineAvailable = input.isEngineAvailable && m_isEngineAvailable;
        m_plannedPageCount += qint64(input.pages.size());
        m_runPlan = PDFOCRRunPlanner::plan(input);

        // The languages of the recognized pages beyond the common ones, counted (see updateRunPlanPages);
        // the plan has one page per page of its input, in its order
        m_runPlanPageLanguages.clear();
        m_runPlanLanguageCounts.clear();
        if (m_runPlan.pages.size() == input.pages.size())
        {
            for (size_t i = 0; i < input.pages.size(); ++i)
            {
                if (m_runPlan.pages[i].outcome != PDFOCRRunPagePlan::Outcome::Recognize)
                {
                    continue;
                }
                QStringList languages = PDFAppOcrWorkspaceHelper::getPageLanguages(input.pages[i], input.configuration.languages);
                if (!languages.isEmpty())
                {
                    PDFAppOcrWorkspaceHelper::countLanguages(m_runPlanLanguageCounts, languages, 1);
                    m_runPlanPageLanguages[input.pages[i].pageIndex] = std::move(languages);
                }
            }
        }

        input.pages.clear();
        m_runPlanBase = std::move(input);
        m_changedPlanPages.clear();
        m_isRunPlanOld = false;
    }

    return m_runPlan;
}

PDFOCRRunPlan PDFAppOcrWorkspace::createRunPlan() const
{
    return getRunPlan();
}

const PDFAppOcrConfirmFacts& PDFAppOcrWorkspace::getConfirmFacts() const
{
    if (!m_areFactsOld)
    {
        return m_facts;
    }

    PDFAppOcrConfirmFacts facts;
    facts.phase = m_state->getPhase();
    facts.isEngineAvailable = m_isEngineAvailable;

    bool isCached = true;
    switch (facts.phase)
    {
        case PDFOCRPhase::Setup:
        {
            // The kept plan (no planning of all pages per change). Frame convert-ocr: "Recognize 45
            // Pages" is enabled at once - the pages not analyzed yet are analyzed by the run first
            const PDFOCRRunPlan& plan = getRunPlan();
            facts.canStart = plan.canStartAfterAnalysis();

            // A plan without its pages (the configuration was refused before a page was planned)
            // still says how many pages the user asked for
            facts.pagesToRecognize = plan.pages.empty() ? PDFAppOcrWorkspaceHelper::toCount(m_state->getCheckedPages().size())
                                                        : plan.recognizeCount + plan.unanalyzedCount;

            // The status texts of the frames 5, 46 and 32 from the plan (bounded by its pages)
            facts.hasNoLanguage = plan.configuration.languages.isEmpty();
            if (!plan.missingLanguages.isEmpty())
            {
                const PDFOCRRuntime* runtime = m_runtime.data();
                facts.profileName = PDFOCRConfiguration::getProfileName(plan.configuration.profile);
                for (const QString& language : plan.missingLanguages)
                {
                    const QString name = runtime ? runtime->getModelManager()->getLanguageName(plan.configuration.engineId, language) : QString();
                    facts.missingLanguageNames << (name.isEmpty() ? language : name);
                }
            }
            for (const PDFOCRRunPagePlan& page : plan.pages)
            {
                if (page.isResolutionReduced)
                {
                    if (facts.reducedResolutionPages == 0)
                    {
                        facts.reducedRequestedDpi = page.requestedDpi;
                    }
                    ++facts.reducedResolutionPages;
                }
            }

            // Frames 18, 43, 44, 114 (R10c-13): the replaced own layers of the plan, the notice of the profile, the
            // export-only plan
            facts.replacedLayerPages = getReplacedLayerPages(plan, m_state);
            const PDFAppOcrPanelSessionData& sessionData = m_state->getSessionData<PDFAppOcrPanelSessionData>();
            switch (sessionData.profileNotice)
            {
                case PDFAppOcrPanelSessionData::ProfileNotice::MissingModels:
                    facts.missingModelsProfileName = sessionData.noticeProfileName;
                    break;

                case PDFAppOcrPanelSessionData::ProfileNotice::OtherEngine:
                    facts.otherEngineProfileName = sessionData.noticeProfileName;
                    break;

                case PDFAppOcrPanelSessionData::ProfileNotice::None:
                    break;
            }
            facts.isExportOnly = plan.isExportOnly;

            // Stage O4: the first page the plan names with overlapping regions (frame 45; the pair of ONE page, never a
            // walk over the pages) and the policy of the drawn regions (frame 19)
            if (!plan.regionConflicts.empty())
            {
                const PDFInteger conflictPage = plan.regionConflicts.front().first;
                const PDFOCRRegionEdits edits(m_state);
                const std::vector<PDFOCRRegionOverlap> overlaps = edits.getRegionOverlaps(conflictPage);
                facts.regionConflictPage = conflictPage;
                if (!overlaps.empty())
                {
                    for (const PDFOCRRegion& region : edits.getRegions(conflictPage))
                    {
                        if (region.id == overlaps.front().firstRegionId)
                        {
                            facts.regionConflictFirst = region.name;
                        }
                        if (region.id == overlaps.front().secondRegionId)
                        {
                            facts.regionConflictSecond = region.name;
                        }
                    }
                }
            }
            facts.isDrawnRegionsPolicy = plan.configuration.existingTextPolicy == PDFOCRExistingTextPolicy::AddInRegions;
            break;
        }

        case PDFOCRPhase::Preparing:
        case PDFOCRPhase::Recognizing:
        case PDFOCRPhase::Stopping:
        {
            // Polled values: never cached
            isCached = false;
            if (isRerunActive())
            {
                // The rerun of a word or a line of the review: no pages of a run to count
                facts.isRerunning = true;
                break;
            }

            const PDFOCRRunProgress progress = m_run->getProgress();
            facts.finishedPages = progress.finishedPages;
            facts.totalPages = progress.totalPages;
            facts.workerCount = progress.workerCount;
            if (facts.phase == PDFOCRPhase::Stopping)
            {
                // Frame 52: the pages the job still finishes (bounded by its workers)
                for (const auto& [pageIndex, percent] : progress.activePages)
                {
                    Q_UNUSED(percent);
                    facts.activePages.push_back(pageIndex);
                }
            }
            isCached = false;
            break;
        }

        case PDFOCRPhase::Result:
        {
            // The kept forecast (R11a-4): a review command counts its page again, not the document
            const PDFOCRApplyForecast& forecast = getApplyForecast();
            facts.canApply = forecast.outcome.isDone() && !forecast.pagesToWrite.empty();

            // Frame 115 (R10c-13)
            facts.isExportOnly = getRunPlan().isExportOnly;

            // Stage O4: the gate of the lossy compression (frame 35) or its confirmation (39) - the planner's rule over
            // the pages of the kept forecast; the permission to copy the recognized text (103, the one gate)
            const PDFOCRCompressionSettings& compression = m_state->getSession()->getConfiguration().compression;
            facts.isCompressionNotConfirmed = forecast.gates.contains(PDFOCRApplyPlanner::getCompressionNotConfirmedText());
            facts.confirmedCompressionPages = !facts.isCompressionNotConfirmed && compression.isLossy()
                                                      ? PDFOCRApplyPlanner::getConfirmedPageCount(m_state, compression, forecast.pagesToWrite) : 0;
            facts.isCopyRefused = !PDFOCRReviewEdits(m_state).getCopyTextGuard().isDone();
            break;
        }

        case PDFOCRPhase::Applying:
            // The pages of the write and the pages it has finished (frame 86; polled from the
            // outcome the run of the shell counts into: never cached). The total is the count the
            // write reaches once it has started (the plan without the pages changed before the run).
            facts.totalPages = m_applyOutcome && m_applyOutcome->getPageCount() > 0 ? m_applyOutcome->getPageCount() : m_applyPageCount;
            facts.finishedPages = m_applyOutcome ? qMin(m_applyOutcome->getWrittenPageCount(), facts.totalPages) : 0;
            facts.isApplyOfAllResults = m_isApplyOfAllResults;
            isCached = false;
            break;
    }

    // The facts of the current page in Setup and Result (frames 56, 117; R10c-13): those of the page pass, as the
    // row and the info bar of the canvas say them
    if ((facts.phase == PDFOCRPhase::Setup || facts.phase == PDFOCRPhase::Result) && m_currentPage >= 0 && m_currentPage < m_state->getPageCount())
    {
        const PDFOCRPageFacts pageFacts = m_pagePass->getPageFacts(m_currentPage, false);
        facts.currentPage = m_currentPage;
        facts.isCurrentPageWithoutText = pageFacts.isEmptyResultOfNonEmptyPage;
        if (pageFacts.skewAngle.has_value() && std::isfinite(*pageFacts.skewAngle) && std::abs(*pageFacts.skewAngle) >= PDFAppOcrPageTexts::MINIMUM_SKEW_DEGREES)
        {
            facts.currentPageSkew = std::abs(*pageFacts.skewAngle);
        }
    }

    facts.isReviewShown = PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ReviewTab);
    if (m_hasLastRun)
    {
        facts.hasLastRun = true;
        facts.wasLastRunStopped = m_lastRunReport.outcome.status == PDFOCRPartStatus::Canceled;
        facts.lastRunMilliseconds = m_lastRunReport.elapsedMilliseconds;
        facts.lastRunFailedPages = m_lastRunReport.summary.errorPages;
        facts.lastRunKeptResults = m_lastRunReport.keptResults;
    }

    m_facts = facts;
    m_areFactsOld = !isCached;
    return m_facts;
}

PDFOCRPartOutcome PDFAppOcrWorkspace::startRecognition()
{
    if (m_isShutDown)
    {
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    if (!m_isEngineAvailable)
    {
        return PDFOCRPartOutcome::refused(PDFAppOcrPhaseTexts::getNoEngineTitle());
    }

    // The checked pages planned whole now (a start is a user action) - a copy: the start runs slots,
    // which may read the kept plan again
    m_isRunPlanOld = true;
    const PDFOCRRunPlan plan = getRunPlan();
    if (!plan.canStartAfterAnalysis())
    {
        return PDFOCRPartOutcome::refused(plan.refusal);
    }

    // The last call: the run changes the phase of the state, the slots of the parts run
    return m_run->start(plan);
}

PDFOCRPartOutcome PDFAppOcrWorkspace::startRecognition(const std::set<PDFInteger>& pages)
{
    if (m_isShutDown)
    {
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    if (!m_isEngineAvailable)
    {
        return PDFOCRPartOutcome::refused(PDFAppOcrPhaseTexts::getNoEngineTitle());
    }

    // The given pages, not the checked ones (createInput leaves out the pages outside of the document):
    // without a page of the document the refusal says so - the pages were given, not checked
    const PDFInteger pageCount = m_state->getPageCount();
    if (pages.lower_bound(0) == pages.lower_bound(pageCount))
    {
        return PDFOCRPartOutcome::refused(getNoPageOfDocumentText());
    }

    const PDFOCRRunPlan plan = planPages(std::vector<PDFInteger>(pages.cbegin(), pages.cend()));
    if (!plan.canStartAfterAnalysis())
    {
        return PDFOCRPartOutcome::refused(plan.refusal);
    }

    // The last call
    return m_run->start(plan);
}

PDFOCRPartOutcome PDFAppOcrWorkspace::startRecognition(PDFOCRRunPolicy::CorrectedPages correctedPages)
{
    if (m_isShutDown)
    {
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    if (!m_isEngineAvailable)
    {
        return PDFOCRPartOutcome::refused(PDFAppOcrPhaseTexts::getNoEngineTitle());
    }

    // The checked pages planned now with the policy of this run (the policy of the session stays); the run keeps
    // the policy of its plan for its analysis. Bounded by the checked pages.
    const std::set<PDFInteger>& checkedPages = m_state->getCheckedPages();
    const std::vector<PDFInteger> pages(checkedPages.cbegin(), checkedPages.cend());
    PDFOCRRunPolicy policy = m_state->getSessionData<PDFOCRRunPolicy>();
    policy.correctedPages = correctedPages;
    PDFOCRRunPlanInput input = PDFOCRRunPlanner::createInput(m_state, pages, policy, m_runtime.data());
    input.isEngineAvailable = input.isEngineAvailable && m_isEngineAvailable;
    m_plannedPageCount += qint64(input.pages.size());
    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    if (!plan.canStartAfterAnalysis())
    {
        return PDFOCRPartOutcome::refused(plan.refusal);
    }

    // The last call
    return m_run->start(plan);
}

void PDFAppOcrWorkspace::stopRecognition()
{
    if (m_isShutDown)
    {
        return;
    }

    // A rerun of the review sets the activity Recognizing while no run runs (stage O3): its Stop is the same Stop of
    // the tool (the last call: the slots of the state run)
    if (isRerunActive())
    {
        m_rerun->stop();
        return;
    }
    m_run->stop();
}

bool PDFAppOcrWorkspace::isRerunActive() const
{
    return !m_isShutDown && m_rerun && m_rerun->isRunning() && !m_run->isRunning();
}

void PDFAppOcrWorkspace::notifyRunProgress(const PDFOCRRunProgress& progress)
{
    if (m_isShutDown || (progress.activePages == m_progressActivePages && progress.workerCount == m_progressWorkerCount))
    {
        return;
    }

    // The status (the workers) and the rows of the pages in work (their percent): the facts are old, the kept plan
    // stays. Bounded by the pages in work (one per worker).
    m_progressActivePages = progress.activePages;
    m_progressWorkerCount = progress.workerCount;
    onFactsChanged();

    // The last call
    Q_EMIT runProgressChanged();
}

int PDFAppOcrWorkspace::getPageRecognitionPercent(PDFInteger pageIndex) const
{
    // Bounded by the pages in work
    for (const auto& [page, percent] : m_progressActivePages)
    {
        if (page == pageIndex)
        {
            return percent >= 0 ? qBound(0, percent, 100) : -1;
        }
    }
    return -1;
}

PDFOCRToolPlan PDFAppOcrWorkspace::createApplyPlan() const
{
    if (m_isShutDown)
    {
        return PDFOCRToolPlan();
    }

    return PDFOCRApplyPlanner::createPlan(m_state, m_state->getSessionData<PDFOCRApplyRequest>());
}

PDFOCRToolPlan PDFAppOcrWorkspace::prepareApply()
{
    // Only while nothing runs (R10a-17): the plan of a run, which runs, is never replaced (its
    // outcome is filled by that run), and no write is planned while a recognition is prepared,
    // runs or stops
    if (m_isShutDown || m_state->getActivity() != PDFOCRActivity::None)
    {
        return PDFOCRToolPlan();
    }

    PDFOCRApplyRequest request = m_state->getSessionData<PDFOCRApplyRequest>();
    if (m_isRemovalRequested)
    {
        request.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    }

    // The pages left out of this one plan (Uncheck Page N and Retry)
    request.excludedPages = std::move(m_applyExcludedPages);
    m_applyExcludedPages.clear();

    PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(m_state, request);
    m_applyOutcome = plan.outcome;
    m_applyKind = plan.kind;
    m_isApplyPrepared = true;
    m_isApplyWhole = !request.onlyReviewedWords;
    m_isCopySavedPending = false;
    m_copyRevision = 0;
    m_copyPages.clear();
    m_applyPageCount = 0;
    m_isApplyOfAllResults = false;
    if (const PDFOCRApplyWork* work = std::any_cast<PDFOCRApplyWork>(&plan.work))
    {
        m_applyPageCount = PDFAppOcrWorkspaceHelper::toCount(work->forecast.pagesToWrite.size());
        m_isApplyOfAllResults = plan.kind == PDFOCRToolPlan::Kind::Apply && work->forecast.usedAllResults;
    }
    return plan;
}

void PDFAppOcrWorkspace::setApplyExcludedPages(std::set<PDFInteger> pages)
{
    m_applyExcludedPages = std::move(pages);
}

bool PDFAppOcrWorkspace::beginApply()
{
    if (m_isShutDown || !m_isApplyPrepared)
    {
        return false;
    }

    // The removal asked by the question is this run now; the phase Applying holds the document
    m_isRemovalRequested = false;
    m_areFactsOld = true;
    return m_state->setActivity(PDFOCRActivity::Applying);
}

void PDFAppOcrWorkspace::dropApply()
{
    if (m_state->getActivity() == PDFOCRActivity::Applying)
    {
        // The run of the plan has started: its end is finishApply
        return;
    }

    // A run of the shell, which runs anyway with the plan (its start was refused here), writes nothing
    if (m_applyOutcome)
    {
        m_applyOutcome->abandon();
    }
    m_applyOutcome.reset();
    m_applyKind = PDFOCRToolPlan::Kind::None;
    m_applyPageCount = 0;
    m_isApplyOfAllResults = false;
    m_isApplyPrepared = false;
    m_isRemovalRequested = false;
    invalidate();
}

void PDFAppOcrWorkspace::finishApply(const PDFDocumentPointer& document, quint64 version, const QString& filePath, const PDFDocumentToolRenderContext& rendering, const PDFCMSPointer& cms)
{
    if (!m_isApplyPrepared)
    {
        return;
    }

    const PDFOCRApplyOutcomePointer outcome = std::move(m_applyOutcome);
    const PDFOCRToolPlan::Kind kind = m_applyKind;
    const bool isWhole = m_isApplyWhole;
    const bool isCopySaved = m_isCopySavedPending;
    m_isCopySavedPending = false;
    m_isApplyWhole = true;
    m_applyOutcome.reset();
    m_applyKind = PDFOCRToolPlan::Kind::None;
    m_applyPageCount = 0;
    m_isApplyOfAllResults = false;
    m_isApplyPrepared = false;
    m_isRemovalRequested = false;
    m_areFactsOld = true;
    m_isRunPlanOld = true;
    m_hasLastRun = false;
    if (m_isShutDown)
    {
        return;
    }

    // The tab took the written document (Keep in this tab, Overwrite): another version is shown
    const PDFOCRRevisionEnvironmentPointer& heldEnvironment = m_state->getEnvironment();
    const bool isNewVersion = document && (version != m_documentVersion || !heldEnvironment || heldEnvironment->getDocument() != document.data());

    // A plan the page gave up (R10c-7) is never the revision of the own apply
    QPointer<PDFAppOcrWorkspace> self(this);
    std::map<PDFInteger, QByteArray> writtenFingerprints;
    if (isNewVersion && kind != PDFOCRToolPlan::Kind::None && outcome && !outcome->isAbandoned() && outcome->getWrittenFingerprints(&writtenFingerprints))
    {
        PDFOCRRevisionEnvironmentPointer environment = createEnvironment(document, rendering, cms);
        if (environment)
        {
            // The revision of the own apply: the written pages match at once, the activity ends (one
            // call, no window for the page pass); the slots of the parts run in it. The revision of the
            // own removal binds the results of its pages to their content without the layer - the
            // content they were recognized on - as not applied (R10a-5)
            const PDFInteger pageCount = environment->getPageCount();
            const PDFInteger oldCurrentPage = m_currentPage;
            m_documentVersion = version;
            m_currentPage = pageCount > 0 ? qBound<PDFInteger>(0, m_currentPage, pageCount - 1) : -1;
            m_pagePass->cancel();
            if (kind == PDFOCRToolPlan::Kind::RemoveLayer)
            {
                m_state->setRemovedRevision(std::move(environment), createFacts(document.data(), filePath), writtenFingerprints);
            }
            else
            {
                // Stage O4: an apply of the reviewed words only is applied, not safe (the unsaved work)
                m_state->setAppliedRevision(std::move(environment), createFacts(document.data(), filePath), writtenFingerprints, isWhole);
            }
            if (self && !m_isShutDown && oldCurrentPage != m_currentPage)
            {
                Q_EMIT currentPageChanged();
            }
            return;
        }
    }

    if (isNewVersion)
    {
        // A removal the tab took (its results are not in the document any more), or a write without
        // the fingerprints: the normal revision, the activity Applying stays until below
        setDocument(document, version, filePath, rendering, cms);
        if (!self || m_isShutDown)
        {
            return;
        }
    }

    // A copy, discarded, stopped, failed, nothing to do: the results stay as they were. A written apply of the whole
    // text not taken by the tab may be a copy (noteCopySaved, before or after this): its pages are kept with the
    // revision (bounded by the pages of the write)
    if (!isNewVersion && kind == PDFOCRToolPlan::Kind::Apply && isWhole && outcome && !outcome->isAbandoned() && outcome->getWrittenFingerprints(&writtenFingerprints))
    {
        m_copyRevision = m_state->getRevision();
        m_copyPages.clear();
        for (const auto& item : writtenFingerprints)
        {
            m_copyPages.push_back(item.first);
        }
    }

    // The last call (the slots of the parts run): the activity ends, a copy decided before is marked
    if (m_state->getActivity() == PDFOCRActivity::Applying)
    {
        m_state->setActivity(PDFOCRActivity::None);
        if (!self || m_isShutDown)
        {
            return;
        }
    }
    if (isCopySaved)
    {
        markCopyWritten();
    }
}

void PDFAppOcrWorkspace::noteCopySaved()
{
    if (m_isShutDown)
    {
        return;
    }

    // Before finishApply: it marks the pages itself; after it: the pages it kept
    if (m_isApplyPrepared)
    {
        m_isCopySavedPending = true;
        return;
    }
    markCopyWritten();
}

void PDFAppOcrWorkspace::markCopyWritten()
{
    const quint64 revision = m_copyRevision;
    const std::vector<PDFInteger> pages = std::move(m_copyPages);
    m_copyRevision = 0;
    m_copyPages.clear();
    if (m_isShutDown || revision == 0 || revision != m_state->getRevision())
    {
        return;
    }

    // Each page whose result still matches its page of the held revision (the state checks; bounded by the pages of
    // the write). markPageWritten emits nothing: the facts are told once
    bool isChanged = false;
    for (const PDFInteger pageIndex : pages)
    {
        isChanged = m_state->markPageWritten(pageIndex) || isChanged;
    }
    if (isChanged)
    {
        invalidate();
    }
}

bool PDFAppOcrWorkspace::requestRemoval()
{
    if (m_isShutDown || m_state->getActivity() != PDFOCRActivity::None || !m_state->getEnvironment())
    {
        return false;
    }

    m_isRemovalRequested = true;
    invalidate();

    // The last call: the GUI runs the shell from the event loop
    Q_EMIT removalRequested();
    return true;
}

void PDFAppOcrWorkspace::cancelRemoval()
{
    if (m_isRemovalRequested)
    {
        m_isRemovalRequested = false;
        invalidate();
    }
}

QMenu* PDFAppOcrWorkspace::openMenu(PDFAppOcrMenuPoint point, const PDFAppOcrMenuTarget& target, const QPoint& globalPosition, QWidget* dialogParent)
{
    // One menu at a time: the shown one is closed and retired (its slot may be on the stack)
    closeMenu();

    if (m_isShutDown || PDFDeferredDeletion::isRetired(this))
    {
        return nullptr;
    }

    QMenu* menu = new QMenu(dialogParent ? dialogParent->window() : nullptr);
    menu->setObjectName(QStringLiteral("ocrMenu"));

    // Parented to the window, the menu belongs to the workspace: the end of the tool retires it
    PDFDeferredDeletion::setOwner(menu, this);
    if (dialogParent)
    {
        menu->setLayoutDirection(dialogParent->layoutDirection());
    }

    if (PDFAppOcrContributions::populate(menu, point, this, target) == 0 || menu->actions().isEmpty())
    {
        PDFDeferredDeletion::retire(menu);
        return nullptr;
    }

    m_menu = menu;
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(globalPosition);
    return menu;
}

void PDFAppOcrWorkspace::closeMenu()
{
    if (m_menu)
    {
        QMenu* menu = m_menu.data();
        m_menu = nullptr;
        menu->close();
        PDFDeferredDeletion::retire(menu);
    }
}

void PDFAppOcrWorkspace::invalidate()
{
    // A part says that something it reads has changed (a policy, the progress): the plan of the
    // checked pages is made again when it is read. The kept forecast of the apply stays (R11c-1):
    // what it is made of tells it by itself - a page by the state's pageChanged and
    // pagesInWorkChanged (onStatePageChanged, onPagesInWorkChanged), the records, the revision and
    // the configuration (the criteria of the review) by onStateChanged, the request and the
    // revision by the cache's own comparison
    m_isRunPlanOld = true;
    onFactsChanged();
}

const PDFOCRApplyForecast& PDFAppOcrWorkspace::getApplyForecast() const
{
    // The kept forecast: only the pages changed since the last call are counted again (R11a-4)
    m_applyForecast = m_forecastCache.getForecast(m_state, m_state->getSessionData<PDFOCRApplyRequest>());
    return m_applyForecast;
}

void PDFAppOcrWorkspace::onPagesInWorkChanged()
{
    // The pages that entered or left the work are decided again (bounded by the pages in work)
    const std::set<PDFInteger>& pagesInWork = m_state->getPagesInWork();
    for (const PDFInteger pageIndex : m_forecastPagesInWork)
    {
        if (!pagesInWork.count(pageIndex))
        {
            m_forecastCache.invalidatePage(pageIndex);
        }
    }
    for (const PDFInteger pageIndex : pagesInWork)
    {
        if (!m_forecastPagesInWork.count(pageIndex))
        {
            m_forecastCache.invalidatePage(pageIndex);
        }
    }
    m_forecastPagesInWork = pagesInWork;
    onFactsChanged();
}

void PDFAppOcrWorkspace::notifyApplyProgress()
{
    if (m_isApplyPrepared)
    {
        onFactsChanged();
    }
}

void PDFAppOcrWorkspace::shutDown()
{
    if (m_isShutDown)
    {
        return;
    }
    m_isShutDown = true;
    m_isRemovalRequested = false;

    // Nothing of the workspace is emitted and nothing waits: the run gives its job back to the
    // runtime itself (their late results are dropped there; its own report finds the workspace
    // shut down), the jobs of the workspace go too, the page pass is canceled, the menu is closed
    QPointer<PDFAppOcrWorkspace> self(this);
    m_run->abandon();
    if (!self)
    {
        return;
    }
    if (PDFOCRRuntime* runtime = m_runtime.data())
    {
        runtime->releaseJobsOf(this);
    }
    m_pagePass->cancel();
    m_rerun->cancel();
    closeMenu();
}

void PDFAppOcrWorkspace::onReviewWordChanged()
{
    // The canvas shows the word of the cursor of the review (the sender is the cursor: it lives).
    // The last call: setCurrentPage emits currentPageChanged, and does nothing after the shutDown.
    if (m_reviewCursor->hasCurrentWord())
    {
        setCurrentPage(m_reviewCursor->getCurrentWord().pageIndex);
    }
}

PDFOCRDocumentFacts PDFAppOcrWorkspace::createFacts(const PDFDocument* document, const QString& filePath)
{
    PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document, filePath);
    facts.canModify = PDFAppDocumentPermissions::isAllowed(document, PDFSecurityHandler::Permission::Modify);
    facts.canCopyContent = PDFAppDocumentPermissions::isAllowed(document, PDFSecurityHandler::Permission::CopyContent);
    return facts;
}

QString PDFAppOcrWorkspace::getNoPageOfDocumentText()
{
    return tr("None of these pages is in the document.");
}

int PDFAppOcrWorkspace::getShownWritePage(int finishedPages, int totalPages)
{
    return totalPages > 0 ? qBound(1, finishedPages + 1, totalPages) : 0;
}

std::vector<PDFInteger> PDFAppOcrWorkspace::getReplacedLayerPages(const PDFOCRRunPlan& plan, const PDFOCRDocumentState* state)
{
    std::vector<PDFInteger> pages;
    if (!state || plan.configuration.existingTextPolicy != PDFOCRExistingTextPolicy::ReplaceOwnLayer)
    {
        return pages;
    }

    for (const PDFOCRRunPagePlan& page : plan.pages)
    {
        const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(page.pageIndex);
        if (page.outcome == PDFOCRRunPagePlan::Outcome::Recognize && analysis && analysis->hasOwnOCRLayer)
        {
            pages.push_back(page.pageIndex);
        }
    }
    std::sort(pages.begin(), pages.end());
    return pages;
}

void PDFAppOcrWorkspace::onStateChanged()
{
    // Another revision, other records (a project, Remove Layer, a replacement in all pages) or another
    // configuration (the criteria of the review): nothing of the kept forecast holds
    m_forecastCache.invalidateAll();
    invalidate();
}

void PDFAppOcrWorkspace::onCheckedPagesChanged()
{
    // The kept forecast decides a page without its check: the selection is made from the kept
    // decisions at every read
    invalidate();
}

void PDFAppOcrWorkspace::onPhaseChanged()
{
    // The settings the models asked for while something ran are read now, when the user has not
    // touched them meanwhile (loadSettings emits nothing of the workspace itself)
    if (m_isSettingsReloadPending && !m_isShutDown && m_state->getActivity() == PDFOCRActivity::None)
    {
        m_isSettingsReloadPending = false;
        if (PDFAppOcrWorkspaceHelper::toBytes(m_state->getSession()->getConfiguration()) == m_loadedConfiguration)
        {
            loadSettings();
        }
    }

    // The progress of the last run is over (a page of the next run starts without a percent)
    if (m_state->getActivity() == PDFOCRActivity::None)
    {
        m_progressActivePages.clear();
        m_progressWorkerCount = 0;
    }
    onFactsChanged();
}

void PDFAppOcrWorkspace::onRunFinished(const PDFOCRRunReport& report)
{
    // The end of the run for the status text (frames 53 - 57); a start refused after the analysis
    // or a failed start has no text of its own here
    m_hasLastRun = report.outcome.isDone() || report.outcome.status == PDFOCRPartStatus::Canceled;
    m_lastRunReport = report;
    onFactsChanged();
}

void PDFAppOcrWorkspace::onFactsChanged()
{
    m_areFactsOld = true;
    if (m_isChangeQueued || m_isShutDown)
    {
        return;
    }

    m_isChangeQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrWorkspace::onChangeQueued, Qt::QueuedConnection);
}

void PDFAppOcrWorkspace::onStatePageChanged(qint64 pageIndex)
{
    // One page: planned again alone when the plan is read (bounded by the pages of the document)
    if (pageIndex >= 0 && pageIndex < m_state->getPageCount())
    {
        m_changedPlanPages.insert(PDFInteger(pageIndex));
        m_forecastCache.invalidatePage(PDFInteger(pageIndex));
    }
    onFactsChanged();
}

void PDFAppOcrWorkspace::onModelsRefreshed()
{
    if (m_isShutDown)
    {
        return;
    }

    // The list of the models decides the suggested languages: the settings are read again while
    // the user has not touched them
    if (PDFAppOcrWorkspaceHelper::toBytes(m_state->getSession()->getConfiguration()) == m_loadedConfiguration)
    {
        loadSettings();
    }
    invalidate();
}

void PDFAppOcrWorkspace::onChangeQueued()
{
    m_isChangeQueued = false;
    if (!m_isShutDown)
    {
        Q_EMIT changed();
    }
}

}   // namespace pdf

#include "moc_pdfappocrworkspace.cpp"
