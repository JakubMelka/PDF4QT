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
#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumentview.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrpanel.h"
#include "pdfappocrphase.h"
#include "pdfappocrremovelayer.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrviewmenu.h"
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

#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"
#include "pdfthemeiconengine.h"

#include <QJsonArray>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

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
        PDFAppToolGUIOcr::registerPart();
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

void PDFAppToolGUIOcr::registerPart()
{
    // Stage O2: the recognition with its Stop, the writing of the text layer and its removal
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ApplyToPdf, true);
    PDFAppOcrRemoveLayerSection::registerContribution();
}

QString PDFAppToolGUIOcr::getRecognitionLeaveTitle()
{
    return tr("Stop the recognition?");
}

QString PDFAppToolGUIOcr::getRecognitionLeaveText()
{
    return tr("Leaving the tool stops the recognition that is running. No page has been recognized yet, so no result is lost; the document is not changed.");
}

QString PDFAppToolGUIOcr::getRetryNothingLeftText(PDFInteger pageIndex)
{
    return tr("Page %1 is unchecked and left out. No other page has a result that can be written, so nothing was written.").arg(PDFAppLocale::formatNumber(pageIndex + 1));
}

QString PDFAppToolGUIOcr::getConformanceTitle(const QStringList& declarations)
{
    // Frame 93: "The document declares PDF/A"
    return tr("The document declares %1").arg(declarations.isEmpty() ? QStringLiteral("PDF/A") : declarations.join(QStringLiteral(", ")));
}

QString PDFAppToolGUIOcr::getConformanceText()
{
    return tr("PDF4QT cannot keep that conformance when it adds the text layer. The copy is an ordinary PDF; the original file stays unchanged.");
}

QString PDFAppToolGUIOcr::getConformanceStatusText(const QStringList& declarations)
{
    return tr("The document declares %1 – only an ordinary PDF copy can be saved").arg(declarations.isEmpty() ? QStringLiteral("PDF/A") : declarations.join(QStringLiteral(", ")));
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
    connect(m_workspace, &PDFAppOcrWorkspace::removalRequested, this, &PDFAppToolGUIOcr::onRemovalRequested);
    connect(m_workspace->getArbiter(), &PDFAppOcrCanvasArbiter::activeModeChanged, this, &PDFAppToolGUIOcr::onWorkspaceChanged);

    // The state of the shell (the parent, outside of the subtree of the GUI): the end of a run of the write and the
    // result dialog of a write
    if (PDFDocumentToolShell* shell = getShell(); shell && !m_isShellConnected)
    {
        m_isShellConnected = true;
        PDFDeferredDeletion::connect(shell, &PDFDocumentToolShell::stateChanged, this, &PDFAppToolGUIOcr::onShellStateChanged);

        // The progress of the shell's run of the write (frame 86): the parts, which show the count, follow changed()
        if (PDFDocumentToolRunner* runner = getRunner())
        {
            PDFDeferredDeletion::connect(runner, &PDFDocumentToolRunner::runProgress, this, &PDFAppToolGUIOcr::onRunProgress);
        }
    }

    // The first revision, then the pass over its pages (it follows every later revision itself; the
    // page list hands it its visible rows)
    updateDocument();
    if (m_workspace && !m_workspace->isShutDown() && m_workspace->getState()->getRevision() != 0)
    {
        m_workspace->getPagePass()->start();
    }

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
    connectStatusSources();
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
    connectStatusSources();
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
        connectStatusSources();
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
    if (!m_workspace || m_workspace->isShutDown() || !BaseClass::isConfirmEnabled())
    {
        return false;
    }

    // The removal of the text layer asked by its question is the next run of the shell (whatever the button says)
    if (m_workspace->isRemovalRequested())
    {
        return m_workspace->getState()->getActivity() == PDFOCRActivity::None;
    }
    return PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).isEnabled;
}

QString PDFAppToolGUIOcr::getStatusText() const
{
    if (m_workspace && !m_workspace->isShutDown())
    {
        // An active mode of the canvas says its own text with its Esc hint ("Add region: drag the
        // rectangle of the area to recognize · Esc cancels")
        const QString modeHint = m_workspace->getArbiter()->getEscapeHint();
        if (!modeHint.isEmpty())
        {
            return modeHint;
        }

        // The open View panel (frame convert-ocr-menus-view)
        if (const QToolButton* viewButton = getViewButton(); viewButton && viewButton->isVisible() && viewButton->isChecked())
        {
            return PDFAppOcrViewMenu::getStatusHint();
        }

        // What the page selection has just done (frames 8, 9, 58)
        if (const PDFAppOcrPageSelection* selection = getPageSelection(); selection && !selection->getStatusText().isEmpty())
        {
            return selection->getStatusText();
        }
    }

    const QString text = m_workspace ? PDFAppOcrPhaseTexts::getStatusText(m_workspace->getConfirmFacts()) : QString();
    return text.isEmpty() ? BaseClass::getStatusText() : text;
}

QString PDFAppToolGUIOcr::getRunningStatusText(const QString& stepText) const
{
    // The write of the text layer (frame 86: the page being written, counted by the run of the shell)
    if (m_workspace && !m_workspace->isShutDown() && m_workspace->isApplyPrepared())
    {
        const PDFAppOcrConfirmFacts& facts = m_workspace->getConfirmFacts();
        if (m_workspace->getApplyKind() == PDFOCRToolPlan::Kind::RemoveLayer)
        {
            return tr("Removing the text layer from PDF4QT… · Stop leaves the document unchanged");
        }
        if (facts.totalPages > 0)
        {
            const int page = PDFAppOcrWorkspace::getShownWritePage(facts.finishedPages, facts.totalPages);
            return tr("Writing the text layer… page %1 of %2 · Stop leaves the document unchanged").arg(PDFAppLocale::formatNumber(page), PDFAppLocale::formatNumber(facts.totalPages));
        }
    }
    return BaseClass::getRunningStatusText(stepText);
}

QString PDFAppToolGUIOcr::getOwnTabZoomText() const
{
    // The zoom of the canvas of the tool ("151 %")
    if (hasOwnStatusItems())
    {
        if (const PDFAppOcrCanvasPart* canvas = m_canvasPart.data())
        {
            return canvas->getZoomText();
        }
    }
    return BaseClass::getOwnTabZoomText();
}

PDFAppToolCommandState PDFAppToolGUIOcr::getDocumentCommandState(const QString& commandId) const
{
    // The zoom of the application acts on the canvas of the tool while it is shown; the commands of a
    // zoom the canvas does not have are disabled (they would zoom the hidden view of the tab)
    const PDFAppOcrCanvasPart* canvas = m_canvasPart.data();
    if (!canvas || PDFDeferredDeletion::isRetired(canvas) || !m_workspace || m_workspace->isShutDown())
    {
        return PDFAppToolCommandState::NotHandled;
    }

    // Enabled until the bound itself (the canvas clamps a step to it; its bounds may be lower for a
    // huge page: read from the canvas)
    constexpr qreal epsilon = 1e-9;
    if (commandId == PDFAppCommands::zoomIn())
    {
        return canvas->getZoom() < canvas->getMaximumZoom() - epsilon || canvas->isFitPage() ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }
    if (commandId == PDFAppCommands::zoomOut())
    {
        return canvas->getZoom() > canvas->getMinimumZoom() + epsilon || canvas->isFitPage() ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }
    if (commandId == PDFAppCommands::actualSize() || commandId == PDFAppCommands::fitPage())
    {
        return PDFAppToolCommandState::Enabled;
    }
    if (commandId == PDFAppCommands::fitWidth() || commandId == PDFAppCommands::fitHeight())
    {
        return PDFAppToolCommandState::Disabled;
    }
    return PDFAppToolCommandState::NotHandled;
}

bool PDFAppToolGUIOcr::handleDocumentCommand(const QString& commandId)
{
    PDFAppOcrCanvasPart* canvas = m_canvasPart.data();
    if (getDocumentCommandState(commandId) != PDFAppToolCommandState::Enabled || !canvas)
    {
        return false;
    }

    // The canvas zooms itself; its zoomChanged updates the status bar (the last call)
    if (commandId == PDFAppCommands::zoomIn())
    {
        canvas->zoomIn();
    }
    else if (commandId == PDFAppCommands::zoomOut())
    {
        canvas->zoomOut();
    }
    else if (commandId == PDFAppCommands::actualSize())
    {
        canvas->zoomActualSize();
    }
    else
    {
        canvas->fitPage();
    }
    return true;
}

bool PDFAppToolGUIOcr::isOwnRunActive() const
{
    // A recognition is prepared, runs or stops (the write is the shell's own run)
    if (!m_workspace || m_workspace->isShutDown())
    {
        return false;
    }

    const PDFOCRActivity activity = m_workspace->getState()->getActivity();
    return activity == PDFOCRActivity::Preparing || activity == PDFOCRActivity::Recognizing || activity == PDFOCRActivity::Stopping;
}

void PDFAppToolGUIOcr::stopOwnRun()
{
    // The last call: the run changes the activity, the slots of the parts run
    if (m_workspace && !m_workspace->isShutDown() && !PDFDeferredDeletion::isRetired(this))
    {
        m_workspace->stopRecognition();
    }
}

QString PDFAppToolGUIOcr::getStopText() const
{
    // "Stop (5/45)", "Stopping…", "Stop (0/43)" of the write; the shell's text without a workspace
    if (!m_workspace || m_workspace->isShutDown())
    {
        return BaseClass::getStopText();
    }

    const PDFAppOcrConfirmButton button = PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts());
    return button.isStopShown ? button.stopText : BaseClass::getStopText();
}

bool PDFAppToolGUIOcr::isStopEnabled() const
{
    if (!m_workspace || m_workspace->isShutDown())
    {
        return BaseClass::isStopEnabled();
    }

    const PDFAppOcrConfirmButton button = PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts());
    return button.isStopShown ? button.isStopEnabled : BaseClass::isStopEnabled();
}

bool PDFAppToolGUIOcr::isKeptAfterResult() const
{
    // The results stay in the tool after a write, whatever was decided about it
    return true;
}

void PDFAppToolGUIOcr::fillResultInput(PDFAppToolResultInput* input) const
{
    BaseClass::fillResultInput(input);
    if (!input)
    {
        return;
    }

    // Owner 2026-12-17 (frame 93): the written document of a document that declares a conformance is only a
    // copy - the processor removed the unverified declaration (the data "conformanceRemoved" of the result)
    const QJsonArray removed = input->result.data.value(QStringLiteral("conformanceRemoved")).toArray();
    if (!removed.isEmpty() && !input->result.documents.empty())
    {
        QStringList declarations;
        for (const QJsonValue& value : removed)
        {
            if (value.isString() && declarations.size() < 8)
            {
                declarations << value.toString().left(64);
            }
        }
        input->copyOnlyTitle = getConformanceTitle(declarations);
        input->copyOnlyText = getConformanceText();
        input->statusText = getConformanceStatusText(declarations);
    }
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
    if (!m_workspace || m_workspace->isShutDown())
    {
        return question;
    }

    const PDFOCRLeaveBlock block = m_workspace->getState()->getLeaveBlock();
    if (!block.hasUnsavedResults)
    {
        if (block.isRecognizing)
        {
            // A recognition without a result yet (no frame has this question): what stops, what is lost. Keep
            // Recognizing keeps the tool and the run, Stop and Leave stops the run by the end of the tool.
            question.title = getRecognitionLeaveTitle();
            question.text = getRecognitionLeaveText();
            question.keepText = tr("Keep Recognizing");
            question.discardText = tr("Stop and Leave");
        }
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
    // (prepareEnvironment). The parameter names the kind of that plan (the tool refuses a parameter
    // that differs from its plan); without a prepared plan the kind of the request - or of the
    // removal, which was asked
    QVariantMap parameters = BaseClass::getRunParameters();
    PDFOCRToolPlan::Kind kind = PDFOCRToolPlan::Kind::Apply;
    if (m_workspace && m_workspace->isApplyPrepared())
    {
        kind = m_workspace->getApplyKind();
    }
    else if (m_workspace && m_workspace->isRemovalRequested())
    {
        kind = PDFOCRToolPlan::Kind::RemoveLayer;
    }
    else if (m_workspace)
    {
        kind = m_workspace->getState()->getSessionData<PDFOCRApplyRequest>().kind;
    }
    parameters.insert(QString::fromLatin1(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(kind));
    return parameters;
}

bool PDFAppToolGUIOcr::confirmWithoutRun()
{
    if (!m_workspace || m_workspace->isShutDown())
    {
        return true;
    }

    // The removal asked by its question: the run of the shell goes on (prepareEnvironment plans it)
    if (m_workspace->isRemovalRequested())
    {
        return false;
    }

    using Action = PDFAppOcrConfirmButton::Action;
    switch (PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).action)
    {
        case Action::StartRecognition:
        {
            // Not a run of the shell, so the shell commits nothing (R10b-4): a value being typed (the
            // range field, the spin boxes of the card, of Image, of the advanced settings) is a value of
            // the run - Ctrl+Enter does not move the focus. Each commit runs foreign code (the binder, the
            // slots of the state): the GUI and the workspace are checked after it.
            QPointer<PDFAppToolGUIOcr> guard(this);
            if (PDFAppOcrPageListPart* pageList = m_pageListPart.data(); pageList && !PDFDeferredDeletion::isRetired(pageList))
            {
                pageList->commitPendingValues();
                if (!guard || PDFDeferredDeletion::isRetired(this) || !m_workspace || m_workspace->isShutDown())
                {
                    return true;
                }
            }
            if (PDFAppOcrPanelPart* panel = m_panelPart.data(); panel && !PDFDeferredDeletion::isRetired(panel))
            {
                panel->commitPendingValues();
                if (!guard || PDFDeferredDeletion::isRetired(this) || !m_workspace || m_workspace->isShutDown())
                {
                    return true;
                }
            }

            // The commit may have made the plan refuse (a range of no page): the button says it, nothing starts
            if (PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).action != Action::StartRecognition ||
                !PDFAppOcrPhaseTexts::getConfirmButton(m_workspace->getConfirmFacts()).isEnabled)
            {
                updateConfirmState();
                return true;
            }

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

        case Action::None:
            // A recognition or a write runs: their Stop is the shell's own Stop button (owner 2026-12-16)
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
        // ONE plan per run: the workspace keeps its outcome and its kind for the end of the run; the run gets its own
        // instance of the tool with the plan (no other run reaches it, the job holds it until it ends)
        environment->runTool = std::make_shared<PDFDocumentToolOcr>(m_workspace->prepareApply());
    }
}

void PDFAppToolGUIOcr::onRunStateChanged(bool isRunning)
{
    BaseClass::onRunStateChanged(isRunning);

    // The run of the shell has started: the phase Applying (its end is the shell back in Editing, finishApply).
    // A refused start (the tool is busy, R10a-17) drops the prepared plan: its run writes nothing
    if (isRunning && m_workspace && !m_workspace->isShutDown() && !m_workspace->beginApply())
    {
        m_workspace->dropApply();
    }
}

void PDFAppToolGUIOcr::onRunNotAccepted(const PDFDocumentToolResult& result)
{
    // Frame 94: a write that failed on one page offers to leave the page out and to write the rest
    const qint64 failedPage = result.data.value(QString::fromLatin1(PDFDocumentToolOcr::DATA_FAILED_PAGE)).toInteger(0);
    if (result.status != PDFDocumentToolResultStatus::Failed || failedPage <= 0 || !m_workspace || m_workspace->isShutDown() ||
        failedPage > m_workspace->getState()->getPageCount() || PDFDeferredDeletion::isRetired(this))
    {
        BaseClass::onRunNotAccepted(result);
        return;
    }

    // A dialog of an older write goes
    if (PDFMessageBox* previous = m_applyErrorDialog.data())
    {
        m_applyErrorDialog = nullptr;
        previous->close();
    }

    const PDFAppToolHost* host = getHost();
    QWidget* parent = host ? host->getKeyWidget() : nullptr;
    const QString pageNumber = PDFAppLocale::formatNumber(failedPage);
    m_applyErrorPage = PDFInteger(failedPage - 1);

    // The page is an index of this revision: a new revision retires the dialog (onWorkspaceChanged)
    m_applyErrorRevision = m_workspace->getState()->getRevision();

    // "The text layer was not written" / "The document was not changed."; the box with the page and the reason;
    // the hint; Close | Uncheck Page 17 and Retry (Primary, repeat)
    PDFMessageBox* dialog = new PDFMessageBox(PDFThemeIcons::Badge::Critical, tr("The text layer was not written"), tr("The document was not changed."), QDialogButtonBox::NoButton, parent);
    PDFDeferredDeletion::setOwner(dialog, this);
    dialog->setObjectName(QStringLiteral("ocrApplyErrorDialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);

    QWidget* content = new QWidget(dialog);
    QVBoxLayout* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(4);
    PDFLabel* boxTitle = new PDFLabel(tr("Validation of the text layer of page %1 failed.").arg(pageNumber), content);
    boxTitle->setObjectName(QStringLiteral("ocrApplyErrorPage"));
    boxTitle->setWordWrap(true);
    contentLayout->addWidget(boxTitle);

    // The reason is the processor's detail in its own field (frame 94: once, without the sentence of the title and
    // the subtitle, which the message repeats); without a detail the box has its title only
    const QString detail = result.data.value(QString::fromLatin1(PDFDocumentToolOcr::DATA_FAILED_DETAIL)).toString();
    if (!detail.isEmpty())
    {
        PDFLabel* reason = new PDFLabel(detail, content);
        reason->setObjectName(QStringLiteral("ocrApplyErrorReason"));
        reason->setWordWrap(true);
        reason->setDataText(true);
        contentLayout->addWidget(reason);
    }
    PDFLabel* hint = new PDFLabel(tr("You can uncheck the failing pages and repeat the action."), content);
    hint->setWordWrap(true);
    contentLayout->addWidget(hint);
    dialog->addContent(content);

    QPushButton* close = dialog->addActionButton(tr("Close"), PDFMessageBox::ActionPosition::Leading, false);
    close->setObjectName(QStringLiteral("ocrApplyErrorClose"));
    connect(close, &QPushButton::clicked, dialog, &QDialog::reject);
    QPushButton* retry = dialog->addActionButton(tr("Uncheck Page %1 and Retry").arg(pageNumber), PDFMessageBox::ActionPosition::Trailing, true);
    retry->setObjectName(QStringLiteral("ocrApplyErrorRetry"));
    retry->setIcon(PDFThemeIcons::getIcon(QStringLiteral("repeat")));
    connect(retry, &QPushButton::clicked, this, &PDFAppToolGUIOcr::onApplyErrorRetry);
    m_applyErrorDialog = dialog;

    PDFAppMainWindow::prepareDialog(dialog, parent);
    dialog->open();
}

void PDFAppToolGUIOcr::onApplyErrorRetry()
{
    // The click is on the stack of the dialog: it closes, the write is prepared again from the event loop
    if (PDFMessageBox* dialog = m_applyErrorDialog.data())
    {
        m_applyErrorDialog = nullptr;
        dialog->accept();
    }
    if (PDFDeferredDeletion::isRetired(this) || m_isApplyRetryQueued)
    {
        return;
    }
    m_isApplyRetryQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppToolGUIOcr::onApplyRetryQueued, Qt::QueuedConnection);
}

void PDFAppToolGUIOcr::onApplyRetryQueued()
{
    m_isApplyRetryQueued = false;
    PDFDocumentToolShell* shell = getShell();
    const PDFInteger pageIndex = m_applyErrorPage;
    m_applyErrorPage = -1;
    if (PDFDeferredDeletion::isRetired(this) || !shell || !m_workspace || m_workspace->isShutDown() || pageIndex < 0)
    {
        return;
    }

    // The page is an index of the revision of the failure: in another revision it may be another page - nothing
    // is unchecked, nothing is written (R10c-2)
    PDFOCRDocumentState* state = m_workspace->getState();
    if (state->getRevision() != m_applyErrorRevision)
    {
        return;
    }

    // The page is unchecked (the slots of the parts run)
    QPointer<PDFAppToolGUIOcr> guard(this);
    state->setPageChecked(pageIndex, false);
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_workspace || m_workspace->isShutDown())
    {
        return;
    }

    // The write is planned again without the page - also when no checked page is left and every page with a result
    // would be taken (frame 89): the page is excluded explicitly. Nothing left to write: the message, no write.
    PDFOCRApplyRequest request = state->getSessionData<PDFOCRApplyRequest>();
    request.excludedPages = { pageIndex };
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(state, request);
    if (!forecast.outcome.isDone() || forecast.pagesToWrite.empty())
    {
        // The last call
        if (PDFAppToolHost* host = getHost())
        {
            host->showTransientMessage(getRetryNothingLeftText(pageIndex));
        }
        return;
    }

    // The run of the shell as by the confirm button; its plan (prepareApply, within the confirmation) takes the
    // exclusion. A confirmation the shell did not take now forgets it. The last call but the check.
    m_workspace->setApplyExcludedPages({ pageIndex });
    shell->confirm();
    if (guard && m_workspace && !m_workspace->isShutDown())
    {
        m_workspace->setApplyExcludedPages({ });
    }
}

std::vector<PDFSecurityHandler::Permission> PDFAppToolGUIOcr::getRunPermissions() const
{
    // The run of the shell writes into the document (both of its actions): the shell asks for the owner
    // password of a document, which does not allow it, as for every other tool (owner 2026-11-08, R10a-1)
    return PDFDocumentToolOcr().getRequiredPermissions(getRunParameters());
}

void PDFAppToolGUIOcr::onRunRefused()
{
    BaseClass::onRunRefused();

    // The plan of a run, which did not start, is forgotten
    if (m_workspace && !m_workspace->isShutDown())
    {
        m_workspace->dropApply();
    }
}

void PDFAppToolGUIOcr::onDocumentChanged()
{
    // A new version of the document under the tool: a new revision of the state (the results are
    // matched again by the fingerprints of their pages). The last call - the slots of the parts run.
    // The version the result dialog of a write has put into the tab (Keep, Overwrite) is taken when the
    // shell is back in Editing - as the revision of the own apply (finishApply)
    if (m_workspace && !m_workspace->isShutDown() && !m_workspace->isApplyPrepared())
    {
        updateDocument();
    }
}

void PDFAppToolGUIOcr::finishApply()
{
    const PDFAppDocument* document = getShell() ? getDocument() : nullptr;
    const PDFDocumentPointer pdfDocument = document ? document->getDocument() : PDFDocumentPointer();
    if (!m_workspace || m_workspace->isShutDown() || !m_workspace->isApplyPrepared())
    {
        return;
    }

    const PDFAppToolHost* host = getHost();
    const PDFAppToolRunEnvironment environment = host && pdfDocument ? host->createEnvironment() : PDFAppToolRunEnvironment();
    m_workspace->finishApply(pdfDocument, document ? document->getVersion() : 0, document ? document->getFilePath() : QString(), environment.rendering, environment.cms);
}

PDFAppOcrPageSelection* PDFAppToolGUIOcr::getPageSelection() const
{
    const PDFAppOcrPageListPart* pageList = m_pageListPart.data();
    return pageList && !PDFDeferredDeletion::isRetired(pageList) ? pageList->getSelection() : nullptr;
}

QToolButton* PDFAppToolGUIOcr::getViewButton() const
{
    const PDFAppOcrToolbarPart* toolbar = m_toolbarPart.data();
    return toolbar && !PDFDeferredDeletion::isRetired(toolbar) ? toolbar->getButton(PDFAppOcrFeature::ViewMenu) : nullptr;
}

void PDFAppToolGUIOcr::connectStatusSources()
{
    // The parts belong to the shell (outside of the subtree of the GUI): each is connected once, a part built again
    // (a change of the language) is a new sender
    if (PDFAppOcrCanvasPart* canvas = m_canvasPart.data(); canvas && m_connectedCanvas.data() != canvas)
    {
        m_connectedCanvas = canvas;
        PDFDeferredDeletion::connect(canvas, &PDFAppOcrCanvasPart::zoomChanged, this, &PDFAppToolGUIOcr::onStatusChanged);
    }
    if (PDFAppOcrPageSelection* selection = getPageSelection(); selection && m_connectedSelection.data() != selection)
    {
        m_connectedSelection = selection;
        PDFDeferredDeletion::connect(selection, &PDFAppOcrPageSelection::statusTextChanged, this, &PDFAppToolGUIOcr::onStatusChanged);
        if (m_workspace && m_workspace->getCurrentPage() >= 0)
        {
            // Check Pages > Visible pages: the page the canvas shows
            selection->setShownPages({ m_workspace->getCurrentPage() });
        }
    }
    if (QToolButton* viewButton = getViewButton(); viewButton && m_connectedViewButton.data() != viewButton)
    {
        m_connectedViewButton = viewButton;
        PDFDeferredDeletion::connect(viewButton, &QToolButton::toggled, this, &PDFAppToolGUIOcr::onStatusChanged);
    }
}

void PDFAppToolGUIOcr::onStatusChanged()
{
    // The zoom of the canvas, the text of the page selection, the View panel opened or closed (the last call)
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateStatusText();
    }
}

void PDFAppToolGUIOcr::onShellStateChanged(pdf::PDFDocumentToolShell::State state)
{
    if (PDFDeferredDeletion::isRetired(this) || !m_workspace || m_workspace->isShutDown())
    {
        return;
    }

    // "What will be written" in the panel while the result dialog of a write decides (frames 87 - 93)
    if (PDFAppOcrPanelPart* panel = m_panelPart.data(); panel && !PDFDeferredDeletion::isRetired(panel))
    {
        panel->setApplySummaryShown(state == PDFDocumentToolShell::State::Deciding && m_workspace->isApplyPrepared() &&
                                    m_workspace->getApplyKind() == PDFOCRToolPlan::Kind::Apply);
    }

    // The end of the run of a write (kept, saved as a copy, discarded, stopped, failed, nothing to do): the last call
    if (state == PDFDocumentToolShell::State::Editing)
    {
        finishApply();
    }
}

void PDFAppToolGUIOcr::onRunProgress(int percentage, const QString& stepText)
{
    Q_UNUSED(percentage);
    Q_UNUSED(stepText);

    // The last call: the workspace queues its changed()
    if (!PDFDeferredDeletion::isRetired(this) && m_workspace && !m_workspace->isShutDown())
    {
        m_workspace->notifyApplyProgress();
    }
}

void PDFAppToolGUIOcr::onRemovalRequested()
{
    // The answer of the question of the removal is on the stack: the shell runs from the event loop
    if (PDFDeferredDeletion::isRetired(this) || m_isRemovalQueued)
    {
        return;
    }
    m_isRemovalQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppToolGUIOcr::onRemovalQueued, Qt::QueuedConnection);
}

void PDFAppToolGUIOcr::onRemovalQueued()
{
    m_isRemovalQueued = false;
    PDFDocumentToolShell* shell = getShell();
    if (PDFDeferredDeletion::isRetired(this) || !shell || !m_workspace || m_workspace->isShutDown() || !m_workspace->isRemovalRequested())
    {
        return;
    }

    // The run of the shell with the plan of the removal (prepareEnvironment); a confirmation the shell does not take
    // now (another state, a permission dialog) forgets the request. The last call but the check.
    QPointer<PDFAppToolGUIOcr> guard(this);
    const bool isUnlockAsked = !m_workspace->getState()->getFacts().canModify;
    shell->confirm();
    if (guard && m_workspace && !m_workspace->isShutDown() && !m_workspace->isApplyPrepared() && m_workspace->getState()->getActivity() != PDFOCRActivity::Applying)
    {
        // A document, which does not allow changes: the shell asks for the owner password and the removal is not run
        // after the unlock (the confirm button says Apply to PDF then) - the message says to choose it again (R10c-12)
        m_workspace->cancelRemoval();
        if (isUnlockAsked && guard && !PDFDeferredDeletion::isRetired(this))
        {
            if (PDFAppToolHost* host = getHost())
            {
                host->showTransientMessage(getRemovalAfterUnlockText());
            }
        }
    }
}

QString PDFAppToolGUIOcr::getRemovalAfterUnlockText()
{
    return tr("The text layer was not removed. After the document is unlocked, choose Remove Text Layer again.");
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

    // Frame 94 belongs to the revision of the failure: in another revision its page may be another page - the
    // dialog is retired, no page is unchecked (R10c-2)
    if (m_applyErrorDialog && m_workspace && !m_workspace->isShutDown() && m_workspace->getState()->getRevision() != m_applyErrorRevision)
    {
        PDFMessageBox* dialog = m_applyErrorDialog.data();
        m_applyErrorDialog = nullptr;
        m_applyErrorPage = -1;
        PDFDeferredDeletion::retire(dialog);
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
        // Check Pages > Visible pages: the page the canvas shows (both panes of Side by side show it)
        if (PDFAppOcrPageSelection* selection = getPageSelection(); selection && pageIndex >= 0)
        {
            selection->setShownPages({ pageIndex });
        }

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
