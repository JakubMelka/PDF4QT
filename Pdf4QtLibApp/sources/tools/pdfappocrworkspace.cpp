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
#include "pdfapplocale.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrengine.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrapplyplan.h"
#include "pdfocrpagepass.h"
#include "pdfocrrepository.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"

#include <QJsonDocument>
#include <QMenu>
#include <QWidget>

#include <limits>
#include <set>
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

    // The state is a child: plain connections
    connect(m_state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrWorkspace::onStateChanged);
    connect(m_state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrWorkspace::onStateChanged);
    connect(m_state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrWorkspace::onStateChanged);
    connect(m_state, &PDFOCRDocumentState::checkedPagesChanged, this, &PDFAppOcrWorkspace::onStateChanged);
    connect(m_state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrWorkspace::onStatePageChanged);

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
    // at the synchronous end of the application no retire hook runs and Qt would delete the
    // children in the order of their creation, the state first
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
        m_isEngineAvailable = isEngineAvailable;
        invalidate();
    }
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

    PDFOCRRevisionEnvironmentPointer environment = PDFOCRRevisionEnvironment::create(settings);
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

    // The slots of the parts run in the calls below
    m_state->setRevision(std::move(environment), PDFOCRDocumentFacts::create(document.data(), filePath));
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

    m_currentPage = currentPage;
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

    // The storage of the application behind the interface of the core; the load rules are the
    // core's (a stored value is untrusted, a missing engine or language is replaced there)
    PDFOcrRepository repository(context->getDatabase());
    const PDFOCRSettings settings(&repository);
    const PDFOCRLoadedConfiguration loaded = settings.loadConfiguration(PDFOCRSettingsContext::create(PDFAppLocale::getUiLanguage(), runtime->getModelManager()));

    m_loadedConfiguration = PDFAppOcrWorkspaceHelper::toBytes(loaded.configuration);
    m_areFactsOld = true;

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

PDFOCRRunPlan PDFAppOcrWorkspace::createRunPlan() const
{
    // The checked pages and the policy the page selection of stage O2 keeps in the state
    const std::set<PDFInteger>& checkedPages = m_state->getCheckedPages();
    const std::vector<PDFInteger> pages(checkedPages.begin(), checkedPages.end());

    PDFOCRRunPlanInput input = PDFOCRRunPlanner::createInput(m_state, pages, m_state->getSessionData<PDFOCRRunPolicy>());
    input.isEngineAvailable = m_isEngineAvailable;
    return PDFOCRRunPlanner::plan(input);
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
            const PDFOCRRunPlan plan = createRunPlan();
            facts.canStart = plan.canStart();

            // A plan without its pages (the configuration was refused before a page was planned)
            // still says how many pages the user asked for
            facts.pagesToRecognize = plan.pages.empty() ? int(qMin<size_t>(m_state->getCheckedPages().size(), size_t(std::numeric_limits<int>::max())))
                                                        : plan.recognizeCount;
            break;
        }

        case PDFOCRPhase::Preparing:
        case PDFOCRPhase::Recognizing:
        case PDFOCRPhase::Stopping:
        {
            // Polled values: never cached
            const PDFOCRRunProgress progress = m_run->getProgress();
            facts.finishedPages = progress.finishedPages;
            facts.totalPages = progress.totalPages;
            isCached = false;
            break;
        }

        case PDFOCRPhase::Result:
        {
            const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(m_state, m_state->getSessionData<PDFOCRApplyRequest>());
            facts.canApply = forecast.outcome.isDone() && !forecast.pagesToWrite.empty();
            break;
        }

        case PDFOCRPhase::Applying:
            // The numbers of the writing are the shell's run (stage O2 hands them in)
            isCached = false;
            break;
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

    const PDFOCRRunPlan plan = createRunPlan();
    if (!plan.canStart())
    {
        // The first reason of the plan (each is one translated sentence)
        QString reason;
        if (!plan.errors.isEmpty())
        {
            reason = plan.errors.front();
        }
        else if (!plan.regionConflicts.empty())
        {
            reason = plan.regionConflicts.front().second;
        }
        return PDFOCRPartOutcome::refused(reason);
    }

    // The last call: the run changes the phase of the state, the slots of the parts run
    return m_run->start(plan);
}

void PDFAppOcrWorkspace::stopRecognition()
{
    if (!m_isShutDown)
    {
        m_run->stop();
    }
}

PDFOCRToolPlan PDFAppOcrWorkspace::createApplyPlan() const
{
    if (m_isShutDown)
    {
        return PDFOCRToolPlan();
    }

    return PDFOCRApplyPlanner::createPlan(m_state, m_state->getSessionData<PDFOCRApplyRequest>());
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
    m_areFactsOld = true;
    if (m_isChangeQueued || m_isShutDown)
    {
        return;
    }

    m_isChangeQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrWorkspace::onChangeQueued, Qt::QueuedConnection);
}

void PDFAppOcrWorkspace::shutDown()
{
    if (m_isShutDown)
    {
        return;
    }
    m_isShutDown = true;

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
    closeMenu();
}

void PDFAppOcrWorkspace::onStateChanged()
{
    invalidate();
}

void PDFAppOcrWorkspace::onStatePageChanged(qint64 pageIndex)
{
    Q_UNUSED(pageIndex);
    invalidate();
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
