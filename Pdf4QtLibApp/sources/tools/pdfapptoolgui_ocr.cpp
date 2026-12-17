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

#include "pdfapptoolgui_ocr.h"
#include "pdfappdocument.h"
#include "pdfappdocumentview.h"
#include "pdfapplocale.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpanel.h"
#include "pdfappocrphase.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumenttoolrunner.h"
#include "pdfdocumenttoolshell.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"

namespace pdf
{

/// The registration of the tool
class PDFAppToolGUIOcrRegistration
{
public:
    PDFAppToolGUIOcrRegistration() = delete;

    static bool s_isRegistered;
    static quint64 s_partsGeneration;   ///< The generation of the registry of the contributions the parts were registered into

    /// THE ONE LIST OF THE PARTS: what is built is declared here, in this order (the order of
    /// equal contributions). APPEND-ONLY, ONE LINE PER PACKAGE: a part of a later stage adds its
    /// line at the end and edits nothing else here (the coordinator merges the lines of packages
    /// written in parallel). A list, not a self-registration from the files of the parts: the
    /// order of static initializers across translation units is unspecified, and this order is
    /// the order of contributions with equal orders.
    ///
    /// Filled once per generation of the registry - once per process (a test, which cleared the
    /// registry, gets it filled again): switching the developer setting off and on registers the
    /// tool, not the parts, so the contribution objects stay the same under an open tool.
    static void registerParts()
    {
        if (s_partsGeneration == PDFAppOcrContributions::getGeneration())
        {
            return;
        }
        s_partsGeneration = PDFAppOcrContributions::getGeneration();
        PDFAppOcrFeatures::reset();

        // The frame itself: the toolbar with the title and the confirm button, the panels, the status bar
        PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Frame, true);

        PDFAppOcrToolbarPart::registerPart();
        PDFAppOcrPageListPart::registerPart();
        PDFAppOcrPanelPart::registerPart();
        PDFAppOcrCanvasPart::registerPart();
    }
};

bool PDFAppToolGUIOcrRegistration::s_isRegistered = false;
quint64 PDFAppToolGUIOcrRegistration::s_partsGeneration = 0;

PDFAppToolGUIOcr::PDFAppToolGUIOcr(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppToolGUIOcr::~PDFAppToolGUIOcr()
{

}

void PDFAppToolGUIOcr::registerOcrTools(bool isRegistered)
{
    if (PDFAppToolGUIOcrRegistration::s_isRegistered == isRegistered)
    {
        return;
    }

    const QString toolId = QString::fromLatin1(PDFDocumentToolOcr::TOOL_ID);
    PDFAppToolGUIOcrRegistration::s_isRegistered = isRegistered;
    if (isRegistered)
    {
        PDFAppToolGUIOcrRegistration::registerParts();

        // The core tool first, then the GUI: the GUI registry registers the page of the tool only
        // for a tool, which has an implementation
        if (!PDFDocumentToolRegistry::isImplemented(toolId))
        {
            PDFDocumentToolRegistry::registerTool(std::make_shared<PDFDocumentToolOcr>());
        }
        if (!PDFDocumentToolGUIRegistry::getFactory(toolId))
        {
            PDFDocumentToolGUIRegistry::registerFactory(toolId, std::make_shared<PDFDocumentToolGUIFactoryOf<PDFAppToolGUIOcr>>());
        }
    }
    else
    {
        // An open tool keeps its GUI and its shell until it is closed (the shell holds them, and a
        // run has its own instance of the tool); only a new entry of the route finds no page. The
        // features and the contributions stay: the open tool still reads them.
        PDFDocumentToolGUIRegistry::unregisterFactory(toolId);
        PDFDocumentToolRegistry::unregisterTool(toolId);
    }
}

bool PDFAppToolGUIOcr::isOcrToolRegistered()
{
    return PDFAppToolGUIOcrRegistration::s_isRegistered;
}

bool PDFAppToolGUIOcr::ensureWorkspace()
{
    if (m_workspace)
    {
        return true;
    }

    const PDFAppDocument* document = getShell() ? getDocument() : nullptr;
    if (!document || !document->getDocument())
    {
        return false;
    }

    // A child: it lives as long as the GUI (plain connections; the arbiter is its child). The
    // start and the end of a mode of the canvas change the hint of the status bar.
    m_workspace = new PDFAppOcrWorkspace(getContext(), this);
    connect(m_workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppToolGUIOcr::onWorkspaceChanged);
    connect(m_workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppToolGUIOcr::onCurrentPageChanged);
    connect(m_workspace->getArbiter(), &PDFAppOcrCanvasArbiter::activeModeChanged, this, &PDFAppToolGUIOcr::onWorkspaceChanged);

    updateDocument();

    // The page of the view of the tab is the current page (the first one without a view)
    const PDFAppToolHost* host = getHost();
    const PDFInteger currentPage = host ? host->getCurrentPage() : -1;
    m_workspace->setCurrentPage(currentPage >= 0 ? currentPage : 0);
    return true;
}

bool PDFAppToolGUIOcr::updateDocument()
{
    const PDFAppDocument* document = getShell() ? getDocument() : nullptr;
    const PDFDocumentPointer pdfDocument = document ? document->getDocument() : PDFDocumentPointer();
    if (!m_workspace || !pdfDocument)
    {
        return false;
    }

    // How the tab renders its pages now (the layers, the engine and its color management without
    // the soft proof): values, frozen in the environment of the revision
    const PDFAppToolHost* host = getHost();
    const PDFAppToolRunEnvironment environment = host ? host->createEnvironment() : PDFAppToolRunEnvironment();
    return m_workspace->setDocument(pdfDocument, document->getVersion(), document->getFilePath(), environment.rendering, environment.cms);
}

QWidget* PDFAppToolGUIOcr::createToolActions(QWidget* parent)
{
    // Every action of the toolbar belongs to a later stage: without a built one the shell gets no
    // actions (and draws no divider for them)
    if (!ensureWorkspace() || !PDFAppOcrToolbarPart::hasBuiltButton())
    {
        return nullptr;
    }

    PDFAppOcrToolbarPart* part = new PDFAppOcrToolbarPart(this, m_workspace, parent);
    m_toolbarPart = part;
    return part;
}

QWidget* PDFAppToolGUIOcr::createLeftPanel(QWidget* parent)
{
    if (!ensureWorkspace())
    {
        return nullptr;
    }

    PDFAppOcrPageListPart* part = new PDFAppOcrPageListPart(m_workspace, parent);
    m_pageListPart = part;
    return part;
}

QWidget* PDFAppToolGUIOcr::createRightPanel(QWidget* parent)
{
    if (!ensureWorkspace())
    {
        return nullptr;
    }

    PDFAppOcrPanelPart* part = new PDFAppOcrPanelPart(m_workspace, parent);
    m_panelPart = part;

    // The panel built again (a change of the language): the contributions fill its new pages
    if (m_isToolAttached)
    {
        PDFAppOcrContributions::attachPanel(createToolParts());
    }
    return part;
}

PDFAppOcrToolParts PDFAppToolGUIOcr::createToolParts()
{
    PDFAppOcrToolParts parts;
    parts.gui = this;
    parts.workspace = m_workspace;
    parts.arbiter = m_workspace ? m_workspace->getArbiter() : nullptr;
    parts.canvas = m_canvasPart.data();
    if (PDFAppOcrPanelPart* panel = m_panelPart.data())
    {
        parts.reviewPage = panel->getTabPage(PDFAppOcrPanelPart::TabReview);
        parts.findPage = panel->getTabPage(PDFAppOcrPanelPart::TabFind);
    }
    return parts;
}

void PDFAppToolGUIOcr::attachTool()
{
    // Once per open tool, when its canvas (or the decision that it has none) and its right panel
    // exist: the last part the shell creates is the canvas page
    if (m_isToolAttached || !m_workspace)
    {
        return;
    }
    m_isToolAttached = true;
    PDFAppOcrContributions::attachTool(createToolParts());
}

QWidget* PDFAppToolGUIOcr::createCanvasPage(QWidget* parent)
{
    if (!ensureWorkspace())
    {
        return nullptr;
    }

    if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::CanvasImages))
    {
        PDFAppOcrCanvasPart* part = new PDFAppOcrCanvasPart(m_workspace, parent);
        m_canvasPart = part;
        attachTool();
        return part;
    }

    // No canvas of the tool yet: the view of the tab shows the page, and the page the view
    // displays is the current page of the tool (a foreign sender, connected once per view)
    PDFAppToolHost* host = getHost();
    PDFAppDocumentView* view = host ? host->getView() : nullptr;
    if (view && m_view.data() != view)
    {
        m_view = view;
        PDFDeferredDeletion::connect(view, &PDFAppDocumentView::currentPageChanged, this, &PDFAppToolGUIOcr::onViewPageChanged);
    }
    attachTool();
    return nullptr;
}

QString PDFAppToolGUIOcr::getConfirmText() const
{
    return m_workspace ? PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).text : BaseClass::getConfirmText();
}

QString PDFAppToolGUIOcr::getConfirmIconName() const
{
    return m_workspace ? PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).iconName : BaseClass::getConfirmIconName();
}

bool PDFAppToolGUIOcr::isConfirmEnabled() const
{
    return m_workspace && BaseClass::isConfirmEnabled() && PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).isEnabled;
}

QString PDFAppToolGUIOcr::getStatusText() const
{
    // An active mode of the canvas says its own text with its Esc hint ("Add region: drag the
    // rectangle of the area to recognize · Esc cancels")
    if (m_workspace && !m_workspace->isShutDown())
    {
        const QString modeHint = m_workspace->getArbiter()->getEscapeHint();
        if (!modeHint.isEmpty())
        {
            return modeHint;
        }
    }

    const QString text = m_workspace ? PDFAppOcrPhaseTexts::getStatusText(m_workspace->getConfirmFacts()) : QString();
    return text.isEmpty() ? BaseClass::getStatusText() : text;
}

QString PDFAppToolGUIOcr::getOwnTabPageText() const
{
    if (!hasOwnStatusItems() || m_workspace->getCurrentPage() < 0)
    {
        return QString();
    }

    // "Page 3 of 48" (frame convert-ocr, status bar)
    return tr("Page %1 of %2").arg(PDFAppLocale::formatNumber(m_workspace->getCurrentPage() + 1), PDFAppLocale::formatNumber(m_workspace->getState()->getPageCount()));
}

bool PDFAppToolGUIOcr::hasOwnStatusItems() const
{
    // The items of the tool come with its canvas; until then the view of the tab shows its own
    return m_workspace && PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::CanvasImages);
}

bool PDFAppToolGUIOcr::hasUnsavedWork() const
{
    // What leaving would lose (results in no project file, a running job) and what a change from
    // outside would break (results, which are not applied)
    return m_workspace && !m_workspace->isShutDown() && (m_workspace->getState()->getLeaveBlock().isAny() || m_workspace->getState()->refusesOutsideChanges());
}

PDFAppToolCloseQuestion PDFAppToolGUIOcr::getCloseQuestion() const
{
    PDFAppToolCloseQuestion question;
    if (!m_workspace || !m_workspace->getState()->getLeaveBlock().hasUnsavedResults)
    {
        return question;
    }

    // convert-ocr-close-unsaved: Continue Working | Discard (trash), Save Project… (Primary, save)
    question.title = tr("The OCR results and corrections are not saved");
    question.text = tr("Do you want to save them into an OCR project, so the work can continue later? The project keeps the settings, results and corrections, not the PDF.");
    question.keepText = tr("Continue Working");
    question.discardText = tr("Discard");
    if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ProjectMenu))
    {
        // The choice of stage O4 (it overrides applyCloseQuestionAction with the save of the project)
        question.actionText = tr("Save Project…");
        question.actionIconName = QStringLiteral("save");
    }
    return question;
}

bool PDFAppToolGUIOcr::isDocumentReloadDeferred() const
{
    return refusesOutsideChanges();
}

bool PDFAppToolGUIOcr::refusesOutsideChanges() const
{
    // The one rule (owner 2026-12-16): PDFOCRDocumentState::refusesOutsideChanges
    return m_workspace && !m_workspace->isShutDown() && m_workspace->getState()->refusesOutsideChanges();
}

bool PDFAppToolGUIOcr::handleEscape()
{
    // The arbiter of the canvas: an active mode ends first
    return m_workspace && !m_workspace->isShutDown() && m_workspace->getArbiter()->handleEscape();
}

QString PDFAppToolGUIOcr::getEscapeModeHint() const
{
    const QString hint = m_workspace ? m_workspace->getArbiter()->getEscapeHint() : QString();
    return hint.isEmpty() ? BaseClass::getEscapeModeHint() : hint;
}

QVariantMap PDFAppToolGUIOcr::getRunParameters() const
{
    // The run of the shell is the writing; what is written is the plan of the run's own tool
    // (prepareEnvironment). The parameter names the kind of that plan - the kind of the request of
    // the apply, which the plan is made of (the tool refuses a parameter that differs from its plan)
    QVariantMap parameters = BaseClass::getRunParameters();
    const PDFOCRToolPlan::Kind kind = m_workspace ? m_workspace->getState()->getSessionData<PDFOCRApplyRequest>().kind : PDFOCRToolPlan::Kind::Apply;
    parameters.insert(QString::fromLatin1(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(kind));
    return parameters;
}

bool PDFAppToolGUIOcr::confirmWithoutRun()
{
    if (!m_workspace || m_workspace->isShutDown())
    {
        return true;
    }

    using Action = PDFAppOcrConfirmButton::Action;
    const PDFOCRPhase phase = m_workspace->getConfirmFacts().phase;
    switch (PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).action)
    {
        case Action::StartRecognition:
        {
            // Not a run of the shell. The start runs slots of the parts: the GUI is checked after it.
            QPointer<PDFAppToolGUIOcr> guard(this);
            const PDFOCRPartOutcome outcome = m_workspace->startRecognition();
            if (guard && !PDFDeferredDeletion::isRetired(this) && !outcome.isDone() && !outcome.reason.isEmpty())
            {
                // The last call
                if (PDFAppToolHost* host = getHost())
                {
                    host->showTransientMessage(outcome.reason);
                }
            }
            return true;
        }

        case Action::Stop:
            // The stop of a recognition; the writing is the shell's run with the shell's own Stop
            if (phase != PDFOCRPhase::Applying)
            {
                m_workspace->stopRecognition();
            }
            return true;

        case Action::None:
            return true;

        case Action::Apply:
            break;
    }

    // "Apply to PDF": the run of the shell goes on
    return false;
}

void PDFAppToolGUIOcr::prepareEnvironment(PDFAppToolRunEnvironment* environment) const
{
    BaseClass::prepareEnvironment(environment);
    if (environment && m_workspace)
    {
        // The run gets its own instance of the tool with the plan of now: no other run reaches it,
        // and the job holds it until it ends
        environment->runTool = std::make_shared<PDFDocumentToolOcr>(m_workspace->createApplyPlan());
    }
}

void PDFAppToolGUIOcr::onDocumentChanged()
{
    // A new version of the document under the tool: a new revision of the state (the results are
    // matched again by the fingerprints of their pages). The last call - the slots of the parts run.
    if (m_workspace && !m_workspace->isShutDown())
    {
        updateDocument();
    }
}

void PDFAppToolGUIOcr::retire()
{
    BaseClass::retire();

    // Nothing is emitted and nothing waits: the jobs of the tool go back to the runtime, a late
    // result is dropped there
    if (m_workspace)
    {
        m_workspace->shutDown();
    }
}

void PDFAppToolGUIOcr::onWorkspaceChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The shell reads the hooks again (its slots run: guarded)
    QPointer<PDFAppToolGUIOcr> guard(this);
    updateConfirmState();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateStatusText();
    }
}

void PDFAppToolGUIOcr::onCurrentPageChanged()
{
    if (PDFDeferredDeletion::isRetired(this) || !m_workspace)
    {
        return;
    }

    const PDFInteger pageIndex = m_workspace->getCurrentPage();
    if (hasOwnStatusItems())
    {
        // "Page 3 of 48"
        updateStatusText();
        return;
    }

    // No canvas of the tool: the view of the tab shows the page (the last call)
    PDFAppDocumentView* view = m_view.data();
    if (view && pageIndex >= 0 && view->getCurrentPageIndex() != pageIndex)
    {
        view->goToPage(pageIndex);
    }
}

void PDFAppToolGUIOcr::onViewPageChanged(pdf::PDFInteger pageIndex)
{
    // The first page the view shows has changed (pageIndex): that is not the page the user chose.
    // The page of the tool stays while the view shows it - the view went to it and shows it next to
    // another page, or cannot scroll it to the top - otherwise the tool takes the page the view
    // displays for the user (the page it starts from too)
    Q_UNUSED(pageIndex);
    PDFAppDocumentView* view = m_view.data();
    if (PDFDeferredDeletion::isRetired(this) || !m_workspace || hasOwnStatusItems() || !view)
    {
        return;
    }

    const PDFInteger currentPage = m_workspace->getCurrentPage();
    if (currentPage >= 0 && view->isPageShown(currentPage))
    {
        return;
    }

    // The last call: the slots of the parts run
    const PDFInteger displayedPage = view->getDisplayedPageIndex();
    if (displayedPage >= 0)
    {
        m_workspace->setCurrentPage(displayedPage);
    }
}

}   // namespace pdf

#include "moc_pdfapptoolgui_ocr.cpp"
