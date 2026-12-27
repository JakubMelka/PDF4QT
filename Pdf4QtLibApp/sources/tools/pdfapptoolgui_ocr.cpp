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
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfappcommand.h"
#include "pdfappcommandavailability.h"
#include "pdfappdocument.h"
#include "pdfappdocumentview.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrexport.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrfind.h"
#include "pdfappocrkeys.h"
#include "pdfappocrlanguagemanager.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrperspective.h"
#include "pdfappocrproject.h"
#include "pdfappocrregionmodes.h"
#include "pdfappocrregions.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrpanel.h"
#include "pdfappocrphase.h"
#include "pdfappocrremovelayer.h"
#include "pdfappocrskewhint.h"
#include "pdfappocrrerun.h"
#include "pdfappocrreviewfield.h"
#include "pdfappocrreviewpart.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrundo.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrwords.h"
#include "pdfappocrwordsmodes.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolresultdialog.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumenttoolrunner.h"
#include "pdfdocumenttoolshell.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepass.h"
#include "pdfocrrerun.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrregionedits.h"
#include "pdfocrreviewedits.h"
#include "pdfocrrun.h"

#include "pdfaccenthue.h"
#include "pdfappcontext.h"
#include "pdfapptoolpanelparts.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"
#include "pdfocrpagepass.h"
#include "pdfocrsession.h"
#include "pdfsidetabrow.h"
#include "pdfthemeiconengine.h"

#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QJsonArray>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <vector>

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
    /// registry, gets it filled again): a tool unregistered and registered again (a test) registers
    /// the tool, not the parts, so the contribution objects stay the same under an open tool.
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
        PDFAppOcrRerunPart::registerPart();
        PDFAppOcrReviewPart::registerPart();
        PDFAppOcrCanvasWords::registerPart();
        PDFAppOcrFindPart::registerPart();
        PDFAppToolGUIOcr::registerPart();

        // Stage O4 (regions and outputs): the regions of the canvas, the page settings with the perspective, the
        // export, the project; the block of OUTPUT is the section Output of the panel (no entry of its own)
        PDFAppOcrCanvasRegions::registerPart();
        PDFAppOcrPageSettingsPart::registerPart();
        PDFAppOcrExportPart::registerPart();
        PDFAppOcrProjectPart::registerPart();
        PDFAppOcrRemoveLayerCommand::registerPart();
        PDFAppToolGUIOcr::registerStageO4();

        // Joint stage O5 + O6 + O8: one marked place per package, a package adds its line after its own mark
        // ---- LANG (the language manager: the feature LanguageManager, the opener of the dialog)
        PDFAppOcrLanguageManagerOpener::registerPart();
        // ---- WIRE (the hint of frame 117 "run Prepare Scanned Pages")
        PDFAppOcrSkewHint::registerPart();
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

    // Joint stage O5 + O6 + O8: the two tools of the stage are registered with this one (Batch Recognize Text in a tab
    // of its own, Prepare Scanned Pages in the document tab); each registers its core tool and its page
    PDFAppToolGUIOcrBatch::registerBatchTools(isRegistered);
    PDFAppToolGUIPrepareScans::registerPrepareScansTools(isRegistered);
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

    // Stage O3: the tabs Review and Find (their parts are registered by the list above) and "Write only reviewed
    // words" of the section Output (a word can be reviewed now)
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::FindTab, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OnlyReviewedWords, true);
}

void PDFAppToolGUIOcr::registerStageO4()
{
    // Stage O4: the buttons Regions, Project and Export of the toolbar (their parts are registered by the list above)
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::RegionsMenu, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProjectMenu, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ExportMenu, true);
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

    // The review (stage O3), children of the workspace: the end of a run (the comparison of its corrected pages), the
    // word and the counts of the cursor (the status texts), the rerun part (its status and the end of a comparison)
    connect(m_workspace->getRun(), &PDFOCRRun::finished, this, &PDFAppToolGUIOcr::onRunFinished);
    connect(m_workspace->getReviewCursor(), &PDFOCRReviewCursor::currentWordChanged, this, &PDFAppToolGUIOcr::onStatusChanged);
    connect(m_workspace->getReviewCursor(), &PDFOCRReviewCursor::reviewChanged, this, &PDFAppToolGUIOcr::onWorkspaceChanged);
    if (PDFAppOcrRerunPart* rerunPart = PDFAppOcrRerunPart::get(m_workspace))
    {
        m_connectedRerun = rerunPart;
        connect(rerunPart, &PDFAppOcrRerunPart::statusTextChanged, this, &PDFAppToolGUIOcr::onStatusChanged);
        connect(rerunPart, &PDFAppOcrRerunPart::compareFinished, this, &PDFAppToolGUIOcr::onWorkspaceChanged);
    }
    if (m_undoTarget)
    {
        m_undoTarget->setWorkspace(m_workspace);
    }

    // Stage O4: the project part (its status, the save of the leave)
    connectStageO4Sources();

    // The field Text of the tab Review says its keys in the status while it has the focus (frame 60): the focus of the
    // application is a foreign sender
    PDFDeferredDeletion::connect(qApp, &QApplication::focusChanged, this, &PDFAppToolGUIOcr::onFocusChanged);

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

    // A project, by which the document was opened (a double click on the project)
    if (PDFAppOcrProjectPart* part = qobject_cast<PDFAppOcrProjectPart*>(m_connectedProject.data()))
    {
        part->openFile(PDFAppOcrProjectPart::takeRequestedFile(getDocument()));
    }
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
    installPageKeys(part);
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
    installPageKeys(part);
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
    installPageKeys(part);

    // Find of the application follows the tab Find (R11c-3): the panel says when it enabled or disabled the tab - after
    // the slots of the same change, which read the commands before the tab followed (the panel is a foreign sender)
    PDFDeferredDeletion::connect(part, &PDFAppOcrPanelPart::findTabEnabledChanged, this, &PDFAppToolGUIOcr::queueDocumentCommands);

    // The panel built again (a change of the language): the contributions fill its new pages
    if (m_isToolAttached)
    {
        PDFAppOcrContributions::attachPanel(createToolParts());
        connectReviewSources();
        connectStageO4Sources();
        updateLoadedLayerCallout();
    }
    return part;
}

PDFAppOcrToolParts PDFAppToolGUIOcr::createToolParts()
{
    PDFAppOcrToolParts parts;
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

    // The parts of the wave are there now (the words of the canvas, the tab Find): their signals and frame 110 (the
    // page keys are installed on each part when it is made)
    connectReviewSources();
    connectStageO4Sources();
    updateLoadedLayerCallout();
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
        installPageKeys(part);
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

        // The review (stage O3): the popup, Find, the rerun, the tab Review
        const QString reviewText = getReviewStatusText();
        if (!reviewText.isEmpty())
        {
            return reviewText;
        }

        // Stage O4: the project (104, 108) - while no run or write says its text (a selected region, 24 / 25, is the
        // hint of its mode above)
        if (const PDFOCRPhase phase = m_workspace->getState()->getPhase(); phase == PDFOCRPhase::Setup || phase == PDFOCRPhase::Result)
        {
            const QString stageText = getStageO4StatusText();
            if (!stageText.isEmpty())
            {
                return stageText;
            }

            // R12b-17, frame 11: the current page has its own settings ("Page 10: own settings German + English,
            // rotation 90°") - one page read, below every source above
            const PDFInteger currentPage = m_workspace->getCurrentPage();
            const PDFOCRRegionEdits edits(m_workspace->getState());
            if (currentPage >= 0 && edits.isPageExceptionOn(currentPage))
            {
                const PDFOCRPageSettings settings = edits.getPageSettings(currentPage);
                const QStringList names = settings.languages ? PDFAppOcrPageSettingsTexts::getLanguageNames(m_workspace, *settings.languages) : QStringList();
                const QString pageText = PDFAppOcrPageSettingsTexts::getStatusText(currentPage, names, settings);
                if (!pageText.isEmpty())
                {
                    return pageText;
                }
            }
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

    // The pages (T1): a command at its end is disabled; Go to page needs another page to go to
    if (getPageCommands().contains(commandId))
    {
        return getPageCommandTarget(commandId) >= 0 ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }
    if (commandId == PDFAppCommands::goToPage())
    {
        return m_workspace->getState()->getPageCount() > 1 ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }

    // Find of the application (Ctrl+F) shows the tab Find; disabled while the tab is (before the first result)
    if (commandId == PDFAppCommands::find())
    {
        const PDFAppOcrPanelPart* panel = m_panelPart.data();
        const bool isFindShown = panel && !PDFDeferredDeletion::isRetired(panel) && PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::FindTab) &&
                                 panel->getTabRow() && panel->getTabRow()->isTabEnabled(PDFAppOcrPanelPart::TabFind);
        return isFindShown ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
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
        // The canvas has no such zoom: it never works in this tool
        return PDFAppToolCommandState::NeverHere;
    }
    return PDFAppToolCommandState::NotHandled;
}

QString PDFAppToolGUIOcr::getDocumentCommandReason(const QString& commandId) const
{
    using C = PDFAppCommands;
    const PDFInteger pageCount = m_workspace && !m_workspace->isShutDown() ? m_workspace->getState()->getPageCount() : 0;
    if (pageCount <= 0)
    {
        return PDFAppCommandReasons::noPages();
    }
    if (commandId == C::firstPage() || commandId == C::previousPage())
    {
        return tr("This is the first page");
    }
    if (commandId == C::lastPage() || commandId == C::nextPage())
    {
        return tr("This is the last page");
    }
    if (commandId == C::goToPage())
    {
        return tr("Only one page");
    }
    if (commandId == C::find())
    {
        return tr("Recognize the pages first");
    }
    if (commandId == C::zoomIn())
    {
        return tr("Largest zoom");
    }
    if (commandId == C::zoomOut())
    {
        return tr("Smallest zoom");
    }
    return BaseClass::getDocumentCommandReason(commandId);
}

QString PDFAppToolGUIOcr::getConfirmRefusalReason() const
{
    if (!m_workspace || m_workspace->isShutDown())
    {
        return BaseClass::getConfirmRefusalReason();
    }

    // The status bar says the same in a sentence (PDFAppOcrPhaseTexts::getStatusText)
    const PDFAppOcrConfirmFacts facts = m_workspace->getConfirmFacts();
    if (facts.phase == PDFOCRPhase::Result)
    {
        return tr("Nothing to write");
    }
    if (facts.phase != PDFOCRPhase::Setup)
    {
        return PDFAppCommandReasons::operationRunning();
    }
    if (!facts.isEngineAvailable)
    {
        return tr("The OCR engine is not available");
    }
    if (facts.hasNoLanguage)
    {
        return tr("Check a language first");
    }
    if (!facts.missingLanguageNames.isEmpty())
    {
        return tr("Install the language models first");
    }
    if (facts.regionConflictPage >= 0)
    {
        return tr("Regions overlap");
    }
    if (facts.pagesToRecognize <= 0)
    {
        return tr("No page to recognize");
    }
    return BaseClass::getConfirmRefusalReason();
}

std::vector<PDFAppToolKeyGroup> PDFAppToolGUIOcr::getCanvasKeyGroups() const
{
    using K = PDFAppOcrKeys;
    std::vector<PDFAppToolKeyGroup> groups;
    const PDFAppOcrCanvasArbiter* arbiter = m_workspace->getArbiter();
    if (!m_canvasPart || !arbiter)
    {
        return groups;
    }

    // The mode gets the keys first; what it does not take stays with the page (the selection of a region is no mode for
    // the user: its Delete stands in the keys of the page)
    std::optional<K::Part> modePart;
    if (const PDFAppOcrCanvasMode* mode = arbiter->getActiveMode())
    {
        const QString modeId = mode->getId();
        if (modeId == QLatin1String(PDFAppOcrRegionDrawMode::MODE_ID))
        {
            modePart = K::Part::RegionDraw;
        }
        else if (modeId == QLatin1String(PDFAppOcrEditBoxMode::MODE_ID))
        {
            modePart = K::Part::EditBox;
        }
        else if (modeId == QLatin1String(PDFAppOcrPerspectiveMode::MODE_ID))
        {
            modePart = K::Part::Perspective;
        }
    }

    PDFAppToolKeyGroup modeGroup;
    if (modePart)
    {
        modeGroup = K::getKeyGroup(*modePart);
        for (PDFAppToolKey& key : modeGroup.keys)
        {
            if (key.id == K::PreviousStep)
            {
                const QKeyCombination combination = key.sequences.front()[0];
                const QKeyEvent event(QEvent::KeyPress, combination.key(), combination.keyboardModifiers());
                key.setAvailable(arbiter->isKeyWanted(&event), tr("Press an arrow key first"));
            }
        }
    }

    // Each key of the page is asked the way the canvas asks before it gives the key away
    PDFAppToolKeyGroup pageGroup = K::getKeyGroup(K::Part::Page);
    std::vector<PDFAppToolKey> pageKeys;
    for (PDFAppToolKey key : pageGroup.keys)
    {
        QList<QKeySequence> sequences;
        bool isWanted = false;
        for (const QKeySequence& sequence : key.sequences)
        {
            if (modeGroup.findKey(sequence))
            {
                continue;
            }
            sequences << sequence;
            const QKeyEvent event(QEvent::KeyPress, sequence[0].key(), sequence[0].keyboardModifiers());
            isWanted = isWanted || arbiter->isKeyWanted(&event);
        }
        if (sequences.isEmpty())
        {
            continue;
        }

        key.sequences = sequences;
        switch (key.id)
        {
            case K::ZoomIn:
            case K::ZoomOut:
            {
                const QString commandId = key.id == K::ZoomIn ? PDFAppCommands::zoomIn() : PDFAppCommands::zoomOut();
                key.setAvailable(getDocumentCommandState(commandId) == PDFAppToolCommandState::Enabled, getDocumentCommandReason(commandId));
                break;
            }

            case K::OpenWord:
                key.setAvailable(isWanted, tr("Choose a word first"));
                break;

            case K::NextRegion:
            case K::PreviousRegion:
                key.setAvailable(isWanted, modePart ? tr("Finish the current step first") : tr("No region on the page"));
                break;

            case K::RemoveRegion:
                key.setAvailable(isWanted, tr("Select a region first"));
                break;

            default:
                break;
        }
        pageKeys.push_back(std::move(key));
    }
    pageGroup.keys = std::move(pageKeys);

    if (modePart)
    {
        groups.push_back(std::move(modeGroup));
    }
    groups.push_back(std::move(pageGroup));
    return groups;
}

PDFAppToolKeyGroup PDFAppToolGUIOcr::getReviewKeyGroup() const
{
    PDFAppToolKeyGroup group = PDFAppOcrKeys::getKeyGroup(PDFAppOcrKeys::Part::Review);
    const PDFAppOcrPanelPart* panel = m_panelPart.data();
    const PDFOCRReviewCursor* cursor = m_workspace->getReviewCursor();
    if (!panel || !panel->getTabRow() || !panel->getTabRow()->isTabEnabled(PDFAppOcrPanelPart::TabReview))
    {
        group.setUnavailable(tr("Recognize the pages first"));
    }
    else if (panel->getCurrentTab() != PDFAppOcrPanelPart::TabReview)
    {
        group.setUnavailable(tr("Open the tab Review first"));
    }
    else if (!cursor || !cursor->getCurrentWord().isValid())
    {
        group.setUnavailable(tr("Choose a word first"));
    }
    return group;
}

std::vector<PDFAppToolKeyGroup> PDFAppToolGUIOcr::getKeyGroups() const
{
    std::vector<PDFAppToolKeyGroup> groups = { PDFAppToolKeyGroup::createToolGroup() };
    if (!m_workspace || m_workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return groups;
    }

    for (PDFAppToolKeyGroup& group : getCanvasKeyGroups())
    {
        groups.push_back(std::move(group));
    }
    groups.push_back(getEditingKeyGroup(getReviewKeyGroup()));
    groups.push_back(getEditingKeyGroup(PDFAppOcrKeys::getKeyGroup(PDFAppOcrKeys::Part::PageList)));
    groups.push_back(getEditingKeyGroup(PDFAppOcrKeys::getKeyGroup(PDFAppOcrKeys::Part::Languages)));
    return groups;
}

bool PDFAppToolGUIOcr::handleDocumentCommand(const QString& commandId)
{
    PDFAppOcrCanvasPart* canvas = m_canvasPart.data();
    if (getDocumentCommandState(commandId) != PDFAppToolCommandState::Enabled || !canvas)
    {
        return false;
    }

    // The pages (T1): the current page of the tool - the page list and the canvas follow it (the last call)
    if (getPageCommands().contains(commandId))
    {
        m_workspace->setCurrentPage(getPageCommandTarget(commandId));
        return true;
    }
    if (commandId == PDFAppCommands::goToPage())
    {
        openGoToPage();
        return true;
    }

    // Ctrl+F: the tab Find with its field focused; the status says the shortcut and the text of Find (frame 83)
    if (commandId == PDFAppCommands::find())
    {
        PDFAppOcrPanelPart* panel = m_panelPart.data();
        if (panel && panel->setCurrentTab(PDFAppOcrPanelPart::TabFind))
        {
            if (PDFAppOcrFindPart* findPart = PDFAppOcrFindContribution::getPart(panel->getTabPage(PDFAppOcrPanelPart::TabFind)))
            {
                findPart->focusFindField();
            }
        }
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateStatusText();
        }
        return true;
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
        // The reason of Only a copy says it, the warning of the core would say it twice
        input->warnings.removeAll(PDFDocumentToolOcr::getConformanceRemovedText(input->result.data.value(QStringLiteral("conformanceRemoved")).toVariant().toStringList()));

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
    // What leaving would lose (stage O4, owner 2026-12-19): work neither in a project file nor whole in the document
    // (THE rule, PDFOCRDocumentState::hasUnsavedWork), a running recognition. Results that are only not applied are no
    // loss (a loaded project is saved): they refuse a change from outside, not the leave. A write is the run of the
    // shell: it hides no unsaved work and is none itself (the shell asks Stop and Leave about it).
    if (!m_workspace || m_workspace->isShutDown())
    {
        return false;
    }
    const PDFOCRLeaveBlock block = m_workspace->getState()->getLeaveBlock();
    return block.hasUnsavedResults || block.isRecognizing;
}

bool PDFAppToolGUIOcr::isWorkOnlyInTool() const
{
    // The recognition took minutes and the corrections were made by hand: a save of the document writes neither
    return true;
}

void PDFAppToolGUIOcr::updateUnsavedWorkState()
{
    // The dot of the tab follows the unsaved work. The last call (a slot of the tab runs).
    const bool hasWork = hasUnsavedWork();
    if (m_hasToldUnsavedWork != hasWork)
    {
        m_hasToldUnsavedWork = hasWork;
        updateOwnTabState();
    }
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

    // The end of a recognition, which ran at the answer, changes only the reason below: the answer holds
    question.lostWork = question.title;
    if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ProjectMenu))
    {
        // The choice of stage O4 (applyCloseQuestionAction starts the save of the project) only when the one gate of
        // a save allows it; otherwise the question says why it is not offered (no item is grayed silently)
        const PDFOCRPartOutcome guard = PDFAppOcrProjectPart::getLeaveSaveGuard(m_workspace);
        if (guard.isDone())
        {
            question.actionText = tr("Save Project…");
            question.actionIconName = QStringLiteral("save");
        }
        else if (!guard.reason.isEmpty())
        {
            question.text = getLeaveSaveRefusedText(guard.reason);
        }
    }
    return question;
}

QString PDFAppToolGUIOcr::getLeaveSaveRefusedText(const QString& reason)
{
    // No frame: frame 111 without its choice "Save Project…"
    return tr("The project keeps the settings, results and corrections, not the PDF, but it cannot be saved now: %1").arg(reason);
}

QString PDFAppToolGUIOcr::getLeaveSaveCanceledText()
{
    return tr("The OCR project was not saved; Recognize Text stays open with its results.");
}

QString PDFAppToolGUIOcr::getChangedWhileSavingText()
{
    return tr("The project was saved, but the results were changed while it was saved; Recognize Text stays open so the change is not lost.");
}

bool PDFAppToolGUIOcr::applyCloseQuestionAction()
{
    // "Save Project…" of frame 111: the save of PROJECT with its "saving" dialog (askIncompleteClose returns it, the
    // shell waits for it); the tool stays until the project is written (onLeaveSaveFinished). A refusal is said.
    connectStageO4Sources();
    PDFAppOcrProjectPart* part = qobject_cast<PDFAppOcrProjectPart*>(m_connectedProject.data());
    if (!part || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    const PDFAppToolHost* host = getHost();
    QPointer<PDFAppToolGUIOcr> guard(this);
    const PDFOCRPartOutcome outcome = part->startLeaveSave(host ? host->getKeyWidget() : nullptr);
    if (guard && !PDFDeferredDeletion::isRetired(this) && !outcome.isDone() && !outcome.reason.isEmpty())
    {
        if (PDFAppToolHost* currentHost = getHost())
        {
            currentHost->showTransientMessage(outcome.reason);
        }
    }
    return false;
}

QDialog* PDFAppToolGUIOcr::askIncompleteClose()
{
    // The "saving" dialog of the save of the leave: the shell waits for it (accepted = saved, the GUI closes the tool
    // by onLeaveSaveFinished; rejected = the tool stays)
    PDFAppOcrProjectPart* part = qobject_cast<PDFAppOcrProjectPart*>(m_connectedProject.data());
    return part && !PDFDeferredDeletion::isRetired(this) ? part->getLeaveSaveDialog() : nullptr;
}

void PDFAppToolGUIOcr::onLeaveSaveFinished(pdf::PDFAppOcrProjectPart::LeaveSaveResult result)
{
    PDFDocumentToolShell* shell = PDFDeferredDeletion::isRetired(this) ? nullptr : getShell();
    if (!shell || !m_workspace || m_workspace->isShutDown())
    {
        return;
    }

    switch (result)
    {
        case PDFAppOcrProjectPart::LeaveSaveResult::Saved:
        {
            // A change made while the file was written is not in it (PDFOCRDocumentState::endWorkSave): the tool stays
            if (m_workspace->getState()->hasUnsavedWork())
            {
                if (PDFAppToolHost* host = getHost())
                {
                    host->showTransientMessage(getChangedWhileSavingText());
                }
                return;
            }

            // The last call: the leave goes on, the tool closes
            shell->closeAfterQuestion();
            return;
        }

        case PDFAppOcrProjectPart::LeaveSaveResult::Canceled:
            // The tool stays and says why (a failure is shown by the part with its reason)
            if (PDFAppToolHost* host = getHost())
            {
                host->showTransientMessage(getLeaveSaveCanceledText());
            }
            return;

        case PDFAppOcrProjectPart::LeaveSaveResult::Failed:
            return;
    }
}

void PDFAppToolGUIOcr::onProjectStatusChanged()
{
    // Frames 104, 108: the status of the project part is shown while the phase it was said in lasts (a run, a write,
    // a new revision say their own texts then). The last call.
    const PDFAppOcrProjectPart* part = qobject_cast<const PDFAppOcrProjectPart*>(m_connectedProject.data());
    if (PDFDeferredDeletion::isRetired(this) || !part || !m_workspace || m_workspace->isShutDown())
    {
        return;
    }
    m_projectStatusText = part->getStatusText();
    m_projectStatusPhase = m_workspace->getState()->getPhase();
    m_projectStatusRevision = m_workspace->getState()->getRevision();
    QPointer<PDFAppToolGUIOcr> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        // A saved project makes the work safe
        updateUnsavedWorkState();
    }
}

void PDFAppToolGUIOcr::connectStageO4Sources()
{
    if (!m_workspace || m_workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The project part (a child of the workspace, made by its first caller): the leave and its status (each once).
    // A child of the workspace (a child of this GUI), deleted before the GUI: the rule of the foreign sender holds.
    if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ProjectMenu))
    {
        if (PDFAppOcrProjectPart* part = PDFAppOcrProjectPart::get(m_workspace); part && m_connectedProject.data() != part)
        {
            m_connectedProject = part;
            PDFDeferredDeletion::connect(part, &PDFAppOcrProjectPart::leaveSaveFinished, this, &PDFAppToolGUIOcr::onLeaveSaveFinished);
            PDFDeferredDeletion::connect(part, &PDFAppOcrProjectPart::statusTextChanged, this, &PDFAppToolGUIOcr::onProjectStatusChanged);
        }
    }

    // The regions of the canvas (a part of a tool contribution): their selection says its status (frames 24, 25)
    if (PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(m_workspace); regions && m_connectedRegions.data() != regions)
    {
        m_connectedRegions = regions;
        PDFDeferredDeletion::connect(regions, &PDFAppOcrCanvasRegions::selectedRegionChanged, this, &PDFAppToolGUIOcr::onStatusChanged);
    }
}

QString PDFAppToolGUIOcr::getStageO4StatusText() const
{
    PDFAppOcrWorkspace* workspace = m_workspace;
    if (!workspace || workspace->isShutDown())
    {
        return QString();
    }
    const PDFOCRDocumentState* state = workspace->getState();

    // A selected region (frames 24, 25) is said by its mode (the hint of the active mode, PDFAppOcrRegionSelectMode);
    // the selection changed within the mode tells the status by selectedRegionChanged (connectStageO4Sources).
    // The project (frames 104, 108), while the phase it was said in lasts:
    if (!m_projectStatusText.isEmpty() && m_projectStatusPhase == state->getPhase() && m_projectStatusRevision == state->getRevision())
    {
        return m_projectStatusText;
    }
    return QString();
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
            if (guard && !PDFDeferredDeletion::isRetired(this) && !outcome.isDone() && !outcome.reason.isEmpty() && m_workspace && !m_workspace->isShutDown())
            {
                // A refused start (the runtime's Busy while models are imported or removed, every other refusal) stays in
                // the status bar as the status of the project does - while the phase and the revision it was said in
                // last - and is not replaced by the text of the phase at the next turn of the event loop. The last call.
                m_projectStatusText = outcome.reason;
                m_projectStatusPhase = m_workspace->getState()->getPhase();
                m_projectStatusRevision = m_workspace->getState()->getRevision();
                updateStatusText();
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

    // The result dialog of a write: its decision tells a copy that was saved (stage O4, a written copy counts as
    // written). The dialog is the shell's (a foreign sender), connected once per dialog.
    if (state == PDFDocumentToolShell::State::Deciding && m_workspace->isApplyPrepared() && m_workspace->getApplyKind() == PDFOCRToolPlan::Kind::Apply)
    {
        if (PDFDocumentToolShell* shell = getShell())
        {
            if (PDFAppToolResultDialog* dialog = shell->getResultDialog(); dialog && m_connectedResultDialog.data() != dialog)
            {
                m_connectedResultDialog = dialog;
                PDFDeferredDeletion::connect(dialog, &PDFAppToolResultDialog::decided, this, &PDFAppToolGUIOcr::onResultDecided);
            }
        }
    }

    // The end of the run of a write (kept, saved as a copy, discarded, stopped, failed, nothing to do): the last call
    if (state == PDFDocumentToolShell::State::Editing)
    {
        finishApply();
    }
}

void PDFAppToolGUIOcr::onResultDecided(const pdf::PDFAppToolResultOutcome& outcome)
{
    // Before or after finishApply (the order of the slots of the dialog): the workspace takes both. The last call.
    if (outcome.action == PDFAppToolResultOutcome::Action::CopySaved && !PDFDeferredDeletion::isRetired(this) && m_workspace && !m_workspace->isShutDown())
    {
        m_workspace->noteCopySaved();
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

void PDFAppToolGUIOcr::updateAnnouncedWork()
{
    PDFAppOcrAnnouncer* announcer = m_workspace && !m_workspace->isShutDown() ? PDFAppOcrAnnouncer::get(m_canvasPart.data()) : nullptr;
    if (!announcer || !announcer->isWorkWanted())
    {
        return;
    }

    const PDFAppOcrConfirmFacts& facts = m_workspace->getConfirmFacts();
    PDFAppOcrAnnouncer::Work work;
    work.done = facts.finishedPages;
    work.total = facts.totalPages;
    switch (facts.phase)
    {
        case PDFOCRPhase::Preparing:
        case PDFOCRPhase::Recognizing:
        case PDFOCRPhase::Stopping:
            work.isRunning = true;
            work.isStopping = facts.phase == PDFOCRPhase::Stopping;
            work.name = tr("Recognition");
            work.startText = facts.isRerunning ? tr("The recognition of the selected area has started.") : tr("The recognition has started.");
            work.stopText = PDFAppOcrPhaseTexts::getStatusText(facts);
            break;

        case PDFOCRPhase::Applying:
            work.isRunning = true;
            work.name = tr("Writing the text layer");
            work.startText = tr("Writing the text layer has started.");
            break;

        case PDFOCRPhase::Setup:
        case PDFOCRPhase::Result:
        {
            // The end of a rerun says what its part says ("no text was found"), else that it has ended; the end of a
            // write is told by the result dialog, which takes the focus
            const PDFAppOcrRerunPart* rerunPart = PDFAppOcrRerunPart::get(m_workspace);
            const QString rerunText = rerunPart ? rerunPart->getStatusText() : QString();
            if (m_announcedWork == AnnouncedWork::Rerun)
            {
                work.endText = rerunText.isEmpty() ? tr("The recognition of the selected area has ended.") : rerunText;
            }
            else if (m_announcedWork == AnnouncedWork::Recognition)
            {
                work.endText = PDFAppOcrPhaseTexts::getLastRunText(facts);
            }
            break;
        }
    }

    if (work.isRunning)
    {
        m_announcedWork = facts.phase == PDFOCRPhase::Applying ? AnnouncedWork::Write : (facts.isRerunning ? AnnouncedWork::Rerun : AnnouncedWork::Recognition);
    }
    announcer->updateWork(work);
}

void PDFAppToolGUIOcr::onAnnouncementRequested(const QString& text)
{
    if (PDFAppOcrAnnouncer* announcer = PDFDeferredDeletion::isRetired(this) ? nullptr : PDFAppOcrAnnouncer::get(m_canvasPart.data()))
    {
        announcer->announce(text);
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

    // Frame 110 follows the results read back from the own text layer (widgets of the review slot only)
    updateLoadedLayerCallout();
    updateAnnouncedWork();

    // Find of the application follows the tab Find by the panel's findTabEnabledChanged (R11c-3): this slot runs before
    // the panel enables its tabs, a read here would see the tab of before

    // The recognition goes on under an open question before leaving: "no result is lost" ends with its first page
    updateCloseQuestion();

    // The shell reads the hooks again (its slots run: guarded)
    QPointer<PDFAppToolGUIOcr> guard(this);
    updateConfirmState();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateStatusText();
    }
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateUnsavedWorkState();
    }
}

void PDFAppToolGUIOcr::onCurrentPageChanged()
{
    if (PDFDeferredDeletion::isRetired(this) || !m_workspace)
    {
        return;
    }

    // R11b-7: the application's commands of the pages (menu, toolbar, global search) are enabled by the page of the tool
    queueDocumentCommands();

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

// ------------------------------------------------------------------ the review (stage O3)

PDFAppToolUndoTarget* PDFAppToolGUIOcr::getOwnUndoTarget()
{
    // The shell asks once in enter(), before the parts (and the workspace) exist: the target reads the workspace when
    // it is there (ensureWorkspace hands it over)
    if (!m_undoTarget && !PDFDeferredDeletion::isRetired(this))
    {
        m_undoTarget = new PDFAppOcrUndoTarget(this);
        if (m_workspace)
        {
            m_undoTarget->setWorkspace(m_workspace);
        }
    }
    return m_undoTarget.data();
}

PDFAppToolUndoTarget* PDFAppToolGUIOcr::getUndoTarget() const
{
    return m_undoTarget.data();
}

int PDFAppToolGUIOcr::getRightPanelStartWidth() const
{
    return RIGHT_PANEL_START_WIDTH;
}

QWidget* PDFAppToolGUIOcr::getLoadedLayerCallout() const
{
    return m_loadedLayerCallout.data();
}

QString PDFAppToolGUIOcr::getReviewTabStatusText()
{
    // Frame 59
    return tr("Review: Enter confirms and moves to the next word to review");
}

QString PDFAppToolGUIOcr::getReviewKeyboardStatusText()
{
    // Frame 60
    return tr("Enter Confirm and Next · Shift+Enter Previous · Ctrl+Right Skip · Ctrl+Delete Not Text · F2 Text · Alt+M More · Esc back to the tree");
}

QString PDFAppToolGUIOcr::getWordSelectedStatusText(const QString& wordText, const QString& confidenceText)
{
    // Frame 63: "Word “deve1oped” selected · 61/100 · Enter confirms and moves to the next word to review"
    return tr("Word “%1” selected · %2 · Enter confirms and moves to the next word to review").arg(wordText.left(PDFAppOcrPageTexts::MAXIMUM_TEXT_LENGTH), confidenceText);
}

QString PDFAppToolGUIOcr::getCorrectedStatusText(const QString& originalText)
{
    // Frame 64: "Undo: Correct word “deve1oped”"
    return tr("Undo: Correct word “%1”").arg(originalText.left(PDFAppOcrPageTexts::MAXIMUM_TEXT_LENGTH));
}

QString PDFAppToolGUIOcr::getPopupStatusText()
{
    // Frames 65 - 68
    return tr("Enter Confirm and Next · Shift+Enter Previous · Ctrl+Right Skip · Ctrl+Delete Not Text · Esc Close");
}

QString PDFAppToolGUIOcr::getReviewFinishedStatusText(qint64 reviewedWords)
{
    // Frame 82: "Review finished: 128 words reviewed"
    return reviewedWords == 1 ? tr("Review finished: 1 word reviewed") : tr("Review finished: %Ln words reviewed", nullptr, int(qBound(qint64(0), reviewedWords, qint64(std::numeric_limits<int>::max()))));
}

QString PDFAppToolGUIOcr::getFindStatusText(const QString& findShortcut, const QString& partText)
{
    // Frame 83: "Ctrl+F · Found “deve1oped” on page 3" (the key the user has set)
    return findShortcut.isEmpty() ? partText : tr("%1 · %2").arg(findShortcut, partText);
}

QString PDFAppToolGUIOcr::getLoadedLayerTitle()
{
    // Frame 110
    return tr("Text layer from PDF4QT loaded");
}

QString PDFAppToolGUIOcr::getLoadedLayerText(int pages)
{
    // Frame 110
    return pages == 1 ? tr("The text layer of 1 page was read from the document, so the text can be corrected without a new recognition. Without saved review data the confidence is unknown and every word is to review; Confirm all on page… confirms the page at once.")
                      : tr("The text layer of %Ln pages was read from the document, so the text can be corrected without a new recognition. Without saved review data the confidence is unknown and every word is to review; Confirm all on page… confirms a page at once.", nullptr, pages);
}

QString PDFAppToolGUIOcr::getGoToPageTitle()
{
    return tr("Go to page");
}

QString PDFAppToolGUIOcr::getGoToPageText(PDFInteger pageCount)
{
    // No frame: the Go to panel of the document is hidden while the tool is open
    return tr("Pages 1 to %1. The page is shown on the canvas of the tool.").arg(PDFAppLocale::formatNumber(pageCount));
}

QStringList PDFAppToolGUIOcr::getPageCommands()
{
    using C = PDFAppCommands;
    return { C::firstPage(), C::previousPage(), C::nextPage(), C::lastPage() };
}

PDFInteger PDFAppToolGUIOcr::getPageCommandTarget(const QString& commandId) const
{
    using C = PDFAppCommands;
    if (!m_workspace || m_workspace->isShutDown())
    {
        return -1;
    }

    const PDFInteger current = m_workspace->getCurrentPage();
    const PDFInteger count = m_workspace->getState()->getPageCount();
    if (current < 0 || count <= 0)
    {
        return -1;
    }

    PDFInteger target = -1;
    if (commandId == C::firstPage())
    {
        target = 0;
    }
    else if (commandId == C::lastPage())
    {
        target = count - 1;
    }
    else if (commandId == C::nextPage())
    {
        target = current + 1;
    }
    else if (commandId == C::previousPage())
    {
        target = current - 1;
    }

    // A command at its end has no target: it is disabled, never silently ignored
    return target >= 0 && target < count && target != current ? target : -1;
}

PDFMessageBox* PDFAppToolGUIOcr::openGoToPage()
{
    if (!m_workspace || m_workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || m_workspace->getState()->getPageCount() < 2)
    {
        return nullptr;
    }
    if (m_goToPageQuestion)
    {
        m_goToPageQuestion->raise();
        return m_goToPageQuestion.data();
    }

    const PDFInteger pageCount = m_workspace->getState()->getPageCount();
    const PDFAppToolHost* host = getHost();
    QWidget* parent = host ? host->getKeyWidget() : nullptr;
    PDFMessageBox* dialog = new PDFMessageBox(PDFThemeIcons::Badge::Question, getGoToPageTitle(), getGoToPageText(pageCount), QDialogButtonBox::NoButton, parent);
    PDFDeferredDeletion::setOwner(dialog, this);
    dialog->setObjectName(QStringLiteral("ocrGoToPage"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);

    PDFSpinBox* field = new PDFSpinBox(dialog);
    field->setObjectName(QStringLiteral("ocrGoToPageField"));
    field->setRange(1, int(qMin(pageCount, PDFInteger(std::numeric_limits<int>::max()))));
    field->setValue(int(qMax(PDFInteger(0), m_workspace->getCurrentPage()) + 1));
    field->setAccessibleName(tr("Page number"));
    dialog->addContent(field);

    QPushButton* cancel = dialog->addActionButton(tr("Cancel"), PDFMessageBox::ActionPosition::Trailing, false);
    cancel->setObjectName(QStringLiteral("ocrGoToPageCancel"));
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    QPushButton* go = dialog->addActionButton(tr("Go to Page"), PDFMessageBox::ActionPosition::Trailing, true);
    go->setObjectName(QStringLiteral("ocrGoToPageConfirm"));
    connect(go, &QPushButton::clicked, this, &PDFAppToolGUIOcr::onGoToPageConfirmed);
    m_goToPageQuestion = dialog;
    m_goToPageField = field;

    PDFAppMainWindow::prepareDialog(dialog, parent);
    dialog->open();
    if (m_goToPageField)
    {
        m_goToPageField->selectAll();
        m_goToPageField->setFocus();
    }
    return m_goToPageQuestion.data();
}

void PDFAppToolGUIOcr::onGoToPageConfirmed()
{
    // The number typed and not confirmed by Enter counts (interpretText)
    PDFInteger pageIndex = -1;
    if (QSpinBox* field = m_goToPageField.data())
    {
        field->interpretText();
        pageIndex = PDFInteger(field->value()) - 1;
    }
    if (PDFMessageBox* dialog = m_goToPageQuestion.data())
    {
        m_goToPageQuestion = nullptr;
        dialog->accept();
    }

    // The last call: the page list and the canvas follow the current page
    if (!PDFDeferredDeletion::isRetired(this) && m_workspace && !m_workspace->isShutDown() && pageIndex >= 0)
    {
        m_workspace->setCurrentPage(pageIndex);
    }
}

void PDFAppToolGUIOcr::installPageKeys(QWidget* part)
{
    // B2: the keys of the pages (T1) act anywhere in the tool, not only on the canvas. CONSTRUCTION: shortcuts with the
    // part of the tool as their context (Qt::WidgetWithChildrenShortcut on the canvas, the page list, the right panel
    // and the toolbar) - not the routing of the window's commands: their actions have no shortcut in the scope of the
    // canvas (a key of the window would also act outside of the tool), and a shortcut of a part dies with the part (a
    // panel built again gets its own). A popup, a menu or a dialog is another window: the keys are theirs. A control
    // that uses the keys itself keeps them: the filter of the part (eventFilter) accepts the ShortcutOverride of a page
    // key for it, so the control gets the key event of the keyboard itself - with its text (R11c-12: a shortcut of the
    // user on a printable key reaches the keyboard search of a tree or a list); onPageKeyTriggered hands the key over
    // only when the shortcut matched by a variant of the keys the filter does not compare. The shortcuts are those of
    // the application (the user's own shortcuts first). Once per part.
    const PDFAppContext* context = getContext();
    const PDFAppCommandRegistry* registry = context ? context->getCommandRegistry() : nullptr;
    if (!part || !registry || PDFDeferredDeletion::isRetired(this) || part->property("ocrPageKeys").toBool())
    {
        return;
    }
    part->setProperty("ocrPageKeys", true);

    // The ShortcutOverride of a key, which the focused control does not take itself, goes up its parents to the part
    // (QApplication::notify propagates key events to the window); the part is a foreign object
    PDFDeferredDeletion::installEventFilter(part, this);
    createPageKeyActions(part);
    followShortcuts();
}

void PDFAppToolGUIOcr::onShortcutsChanged()
{
    // The keys changed in Settings work at once also in an open tool
    QWidget* parts[] = { m_toolbarPart.data(), m_pageListPart.data(), m_panelPart.data(), m_canvasPart.data() };
    for (QWidget* part : parts)
    {
        if (!part || !part->property("ocrPageKeys").toBool() || PDFDeferredDeletion::isRetired(part))
        {
            continue;
        }
        for (QAction* action : part->actions())
        {
            if (action->objectName().startsWith(QLatin1String("ocrPageKey:")))
            {
                part->removeAction(action);
                action->setObjectName(QString());
                action->deleteLater();
            }
        }
        createPageKeyActions(part);
    }

    // The status of the tab Find names the key of Find
    updateStatusText();
}

std::map<QString, QString> PDFAppToolGUIOcr::readUserShortcuts() const
{
    PDFAppCommandRegistry::UserShortcuts userShortcuts;
    const PDFAppContext* context = getContext();
    if (context && context->getDatabase())
    {
        PDFDatabaseError error;
        userShortcuts = context->getShortcuts().getShortcuts(&error);
        if (error.isError())
        {
            userShortcuts.clear();
        }
    }
    return userShortcuts;
}

void PDFAppToolGUIOcr::createPageKeyActions(QWidget* part)
{
    const PDFAppContext* context = getContext();
    const PDFAppCommandRegistry* registry = context ? context->getCommandRegistry() : nullptr;
    if (!registry)
    {
        return;
    }

    // Bounded by the commands and their shortcuts; ONE shortcut per action (the key is known when it is handed to a
    // control); the actions are children of the part (closed with it)
    QStringList commandIds = getPageCommands();
    if (part == m_canvasPart.data())
    {
        commandIds << PDFAppCommands::fitPage();
    }
    const std::map<QString, QList<QKeySequence>> activeShortcuts = registry->getActiveShortcuts(readUserShortcuts());
    for (const QString& commandId : commandIds)
    {
        // Only the keys, which really run the command (a key of the user can belong to another one)
        const auto it = activeShortcuts.find(commandId);
        for (const QKeySequence& sequence : it != activeShortcuts.end() ? it->second : QList<QKeySequence>())
        {
            QAction* action = new QAction(part);
            action->setObjectName(QStringLiteral("ocrPageKey:") + commandId);
            action->setData(commandId);
            action->setShortcut(sequence);
            action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            part->addAction(action);
            PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppToolGUIOcr::onPageKeyTriggered);
        }
    }
}

bool PDFAppToolGUIOcr::isPageKeyControl(const QWidget* focus, const QWidget* part)
{
    // Bounded by the parents of the focus inside of the part
    for (const QWidget* widget = focus; widget && widget != part; widget = widget->parentWidget())
    {
        if (qobject_cast<const QLineEdit*>(widget) || qobject_cast<const QAbstractSpinBox*>(widget) || qobject_cast<const QAbstractItemView*>(widget) ||
            qobject_cast<const QComboBox*>(widget) || qobject_cast<const QTextEdit*>(widget) || qobject_cast<const QPlainTextEdit*>(widget) ||
            qobject_cast<const QAbstractSlider*>(widget))
        {
            return true;
        }
    }
    return false;
}

bool PDFAppToolGUIOcr::isPageKey(const QWidget* part, const QKeyEvent* event)
{
    // As QShortcutMap compares (the keypad modifier ignored when the key does not match with it)
    const QKeySequence key(event->keyCombination());
    const QKeySequence keyWithoutKeypad(QKeyCombination(event->modifiers() & ~Qt::KeypadModifier, Qt::Key(event->key())));
    for (const QAction* action : part->actions())
    {
        const QKeySequence& shortcut = action->shortcut();
        if (!shortcut.isEmpty() && action->objectName().startsWith(QLatin1String("ocrPageKey:")) &&
            (shortcut.matches(key) == QKeySequence::ExactMatch || shortcut.matches(keyWithoutKeypad) == QKeySequence::ExactMatch))
        {
            return true;
        }
    }
    return false;
}

QString PDFAppToolGUIOcr::getKeyText(QKeyCombination combination)
{
    const Qt::KeyboardModifiers modifiers = combination.keyboardModifiers();
    const int key = int(combination.key());
    if ((modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) || key < Qt::Key_Space || key >= Qt::Key_Escape)
    {
        return QString();
    }

    // The keys of the letters are the capitals (Qt::Key): the case of the text is the case of Shift
    const char32_t code = char32_t(key);
    const QString text = QString::fromUcs4(&code, 1);
    return modifiers.testFlag(Qt::ShiftModifier) ? text.toUpper() : text.toLower();
}

bool PDFAppToolGUIOcr::eventFilter(QObject* watched, QEvent* event)
{
    // R11c-12: the ShortcutOverride of a page key, which the focused control did not take, reaches the part; when the
    // control uses the key (a list, a tree, a spin box, ...), the override is accepted - the shortcut does not act and
    // the control gets the key event of the keyboard itself, with its text (the keyboard search of a list). Bounded by
    // the parents of the focus and the actions of the part.
    if (event->type() == QEvent::ShortcutOverride && !PDFDeferredDeletion::isRetired(this))
    {
        const QWidget* part = qobject_cast<const QWidget*>(watched);
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        const QWidget* focus = QApplication::focusWidget();
        if (part && focus && part->isAncestorOf(focus) && isPageKey(part, keyEvent) && isPageKeyControl(focus, part))
        {
            keyEvent->accept();
            return true;
        }
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppToolGUIOcr::onPageKeyTriggered()
{
    // The sender names its command (an action of a part of the tool); the shell decides as for the command of the
    // application (Editing only). The last call.
    QAction* action = qobject_cast<QAction*>(sender());
    PDFDocumentToolShell* shell = getShell();
    if (!action || !shell || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A control that uses the key itself keeps it - normally the filter of the part has given it the key already
    // (eventFilter); here only a shortcut matched by a variant of the keys (QKeyMapper) the filter does not compare: the
    // key of the shortcut is handed to it with the text it types (no key is stolen from a field). The action is
    // disabled while the key is delivered - a key event sent by the application is matched against the shortcuts
    // again, the enabled action would take it once more.
    QWidget* focus = QApplication::focusWidget();
    if (focus && isPageKeyControl(focus, qobject_cast<const QWidget*>(action->parent())) && !action->shortcut().isEmpty())
    {
        const QKeyCombination combination = action->shortcut()[0];
        QKeyEvent press(QEvent::KeyPress, int(combination.key()), combination.keyboardModifiers(), getKeyText(combination));
        QPointer<QAction> guard(action);
        action->setEnabled(false);
        QCoreApplication::sendEvent(focus, &press);
        if (guard)
        {
            guard->setEnabled(true);
        }
        return;
    }
    shell->handleDocumentCommand(action->data().toString());
}

void PDFAppToolGUIOcr::queueDocumentCommands()
{
    if (m_isDocumentCommandsQueued || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_isDocumentCommandsQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppToolGUIOcr::onDocumentCommandsQueued, Qt::QueuedConnection);
}

void PDFAppToolGUIOcr::onDocumentCommandsQueued()
{
    // From the event loop: the panel has enabled its tabs by then. The window reads the states again (the last call).
    m_isDocumentCommandsQueued = false;
    if (PDFDeferredDeletion::isRetired(this) || !m_workspace || m_workspace->isShutDown())
    {
        return;
    }
    updateDocumentCommands();
}

void PDFAppToolGUIOcr::onRunFinished()
{
    // The corrected pages of a run with the policy Compare are compared after it (frame 80): from the event loop - the
    // other receivers of the end of the run still run, and the comparison opens a dialog
    if (PDFDeferredDeletion::isRetired(this) || m_isCompareQueued || !m_workspace || m_workspace->isShutDown())
    {
        return;
    }
    m_isCompareQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppToolGUIOcr::onCompareQueued, Qt::QueuedConnection);
}

void PDFAppToolGUIOcr::onCompareQueued()
{
    m_isCompareQueued = false;
    if (PDFDeferredDeletion::isRetired(this) || !m_workspace || m_workspace->isShutDown() || m_workspace->getRerun()->getComparePages().empty())
    {
        return;
    }

    // The last call: the part opens the dialog of the first page
    if (PDFAppOcrRerunPart* part = PDFAppOcrRerunPart::get(m_workspace))
    {
        part->startCompare();
    }
}

void PDFAppToolGUIOcr::onPanelRequested()
{
    // "More in Panel" of the popup at a word: the tab Review (the cursor holds the word, the tree follows it)
    PDFAppOcrPanelPart* panel = m_panelPart.data();
    if (PDFDeferredDeletion::isRetired(this) || !panel || PDFDeferredDeletion::isRetired(panel))
    {
        return;
    }
    panel->setCurrentTab(PDFAppOcrPanelPart::TabReview);
    updateStatusText();
}

bool PDFAppToolGUIOcr::isReviewTextFocused() const
{
    // From the focused widget (alive) upward, never down from the panel: the focus also changes while the panel is
    // being destroyed by its owner (its children deleted, its stack of tabs already without a layout), when only
    // the pointers of the parents may be compared (Windows ASan, stage O3)
    const PDFAppOcrPanelPart* panel = m_panelPart.data();
    QWidget* focus = QApplication::focusWidget();
    if (!panel || !focus || PDFDeferredDeletion::isRetired(panel) || !qobject_cast<PDFAppOcrReviewField*>(focus))
    {
        return false;
    }

    for (QWidget* widget = focus->parentWidget(); widget; widget = widget->parentWidget())
    {
        if (widget == panel)
        {
            // The review part was not found between the field and the panel
            return false;
        }

        const PDFAppOcrReviewPart* part = qobject_cast<const PDFAppOcrReviewPart*>(widget);
        if (part)
        {
            return part->getTextField() == focus && panel->isAncestorOf(part);
        }
    }
    return false;
}

void PDFAppToolGUIOcr::onFocusChanged()
{
    // R11b-2: NOTHING is read or told inside QApplication::focusChanged - it is also emitted while a widget of the
    // panel is being destroyed (its parents half destroyed, the QPointer of the panel not cleared yet). One queued
    // check, read from the event loop after the destruction.
    if (m_isFocusQueued || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_isFocusQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppToolGUIOcr::onFocusQueued, Qt::QueuedConnection);
}

void PDFAppToolGUIOcr::onFocusQueued()
{
    // Frame 60 while the field Text has the focus: the status is told only when that changes
    m_isFocusQueued = false;
    const bool isFocused = !PDFDeferredDeletion::isRetired(this) && isReviewTextFocused();
    if (isFocused != m_isReviewTextFocused)
    {
        m_isReviewTextFocused = isFocused;
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateStatusText();
        }
    }
}

void PDFAppToolGUIOcr::connectReviewSources()
{
    if (!m_workspace || m_workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The parts of the wave are outside of the subtree of the GUI (the canvas and the panel belong to the shell): each
    // part connected once, a part built again is a new sender
    if (PDFAppOcrCanvasWords* words = PDFAppOcrCanvasWords::get(m_workspace); words && m_connectedWords.data() != words)
    {
        m_connectedWords = words;
        PDFDeferredDeletion::connect(words, &PDFAppOcrCanvasWords::panelRequested, this, &PDFAppToolGUIOcr::onPanelRequested);
        PDFDeferredDeletion::connect(words, &PDFAppOcrCanvasWords::popupChanged, this, &PDFAppToolGUIOcr::onStatusChanged);
    }

    PDFAppOcrPanelPart* panel = m_panelPart.data();
    if (!panel || PDFDeferredDeletion::isRetired(panel))
    {
        return;
    }
    if (PDFAppOcrFindPart* findPart = PDFAppOcrFindContribution::getPart(panel->getTabPage(PDFAppOcrPanelPart::TabFind)); findPart && m_connectedFind.data() != findPart)
    {
        m_connectedFind = findPart;
        PDFDeferredDeletion::connect(findPart, &PDFAppOcrFindPart::statusChanged, this, &PDFAppToolGUIOcr::onStatusChanged);
        PDFDeferredDeletion::connect(findPart, &PDFAppOcrFindPart::announcementRequested, this, &PDFAppToolGUIOcr::onAnnouncementRequested);
    }
    if (PDFSideTabRow* tabRow = panel->getTabRow())
    {
        // The tab decides the texts of the review (a row of a new panel is a new sender: Qt::UniqueConnection keeps one)
        PDFDeferredDeletion::connect(tabRow, &PDFSideTabRow::tabChosen, this, &PDFAppToolGUIOcr::onStatusChanged, Qt::UniqueConnection);
    }
}

void PDFAppToolGUIOcr::updateLoadedLayerCallout()
{
    PDFAppOcrPanelPart* panel = m_panelPart.data();
    if (PDFDeferredDeletion::isRetired(this) || !m_workspace || m_workspace->isShutDown() || !panel || PDFDeferredDeletion::isRetired(panel) ||
        !PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ReviewTab))
    {
        return;
    }

    // Frame 110: the pages whose result was read back from the own text layer and is still their result (bounded by
    // the pages of the pass)
    PDFOCRDocumentState* state = m_workspace->getState();
    const PDFOCRPagePassData* passData = state->getRevisionData<PDFOCRPagePassData>(state->getRevision());
    int pages = 0;
    if (passData)
    {
        const std::set<PDFInteger>& resultPages = state->getResultPages();
        for (const PDFInteger pageIndex : passData->loadedLayers)
        {
            pages += resultPages.count(pageIndex) > 0 ? 1 : 0;
        }
    }

    // One callout in the review slot of the panel of now (a panel built again has a new slot)
    QWidget* slot = PDFAppOcrContributions::getReviewSlot(panel->getTabPage(PDFAppOcrPanelPart::TabReview));
    PDFAppToolCallout* callout = qobject_cast<PDFAppToolCallout*>(m_loadedLayerCallout.data());
    if (callout && callout->parentWidget() != slot)
    {
        m_loadedLayerCallout = nullptr;
        PDFDeferredDeletion::retire(callout);
        callout = nullptr;
    }
    if (pages == 0)
    {
        if (callout)
        {
            m_loadedLayerCallout = nullptr;
            PDFDeferredDeletion::retire(callout);
        }
        return;
    }
    if (!slot)
    {
        return;
    }
    if (!callout)
    {
        callout = new PDFAppToolCallout(PDFAccentHue::Blue, QStringLiteral("info"), getLoadedLayerTitle(), getLoadedLayerText(pages), slot);
        callout->setObjectName(QStringLiteral("ocrLoadedLayerCallout"));
        if (slot->layout())
        {
            slot->layout()->addWidget(callout);
        }
        m_loadedLayerCallout = callout;
    }
    callout->setTexts(getLoadedLayerTitle(), getLoadedLayerText(pages));
    callout->setAccessibleName(getLoadedLayerTitle());
    callout->setAccessibleDescription(getLoadedLayerText(pages));
    callout->show();
    slot->show();
}

QString PDFAppToolGUIOcr::getReviewStatusText() const
{
    PDFAppOcrWorkspace* workspace = m_workspace;
    if (!workspace || workspace->isShutDown())
    {
        return QString();
    }

    // A run of pages and a write say the text of their phase (frames 50, 51, 86)
    const PDFOCRPhase phase = workspace->getState()->getPhase();
    const bool isRunning = phase == PDFOCRPhase::Preparing || phase == PDFOCRPhase::Recognizing || phase == PDFOCRPhase::Stopping;
    if ((isRunning && !workspace->isRerunActive()) || phase == PDFOCRPhase::Applying)
    {
        return QString();
    }

    // The popup at a word (frames 65 - 68)
    if (const PDFAppOcrCanvasWords* words = qobject_cast<const PDFAppOcrCanvasWords*>(m_connectedWords.data()); words && words->isPopupOpen())
    {
        return getPopupStatusText();
    }

    // The rerun of a word or a line while it runs or its card is shown (frame 79)
    if (const PDFAppOcrRerunPart* rerunPart = qobject_cast<const PDFAppOcrRerunPart*>(m_connectedRerun.data());
        rerunPart && !rerunPart->getStatusText().isEmpty() && (workspace->getRerun()->isRunning() || rerunPart->getCard()))
    {
        return rerunPart->getStatusText();
    }

    const PDFAppOcrPanelPart* panel = m_panelPart.data();
    const int tab = panel && !PDFDeferredDeletion::isRetired(panel) ? panel->getCurrentTab() : -1;

    // The tab Find (frame 83): its last search
    if (tab == PDFAppOcrPanelPart::TabFind)
    {
        const PDFAppOcrFindPart* findPart = PDFAppOcrFindContribution::getPart(panel->getTabPage(PDFAppOcrPanelPart::TabFind));
        const QString text = findPart ? findPart->getStatusText() : QString();
        if (text.isEmpty())
        {
            return QString();
        }
        const PDFAppContext* context = getContext();
        const PDFAppCommandRegistry* registry = context ? context->getCommandRegistry() : nullptr;
        const QKeySequence findShortcut = registry ? registry->getActiveShortcut(PDFAppCommands::find(), readUserShortcuts()) : QKeySequence();
        return getFindStatusText(findShortcut.toString(QKeySequence::NativeText), text);
    }

    if (tab != PDFAppOcrPanelPart::TabReview)
    {
        return QString();
    }

    // The tab Review: the end of the review (82), the keys of the field Text (60), a corrected word with its Undo (64),
    // a word (63), the tab (59)
    const PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    if (cursor->isReviewComplete())
    {
        return getReviewFinishedStatusText(cursor->getCounts().getReviewedCount());
    }
    if (isReviewTextFocused())
    {
        return getReviewKeyboardStatusText();
    }
    if (cursor->hasCurrentWord())
    {
        const PDFOCRReviewWord& current = cursor->getCurrentWord();
        const PDFOCRSession* session = workspace->getState()->getSession();
        const PDFOCRPageResult* result = session->getPage(current.pageIndex);
        const PDFOCRWord* word = result ? result->findWord(current.wordId) : nullptr;
        if (word)
        {
            // The step Undo takes back is on the page of the corrected word
            const std::vector<PDFInteger> undoPages = session->canUndo() ? session->getUndoPages() : std::vector<PDFInteger>();
            if (word->reviewState == PDFOCRReviewState::Modified && word->isTextModified() &&
                std::find(undoPages.cbegin(), undoPages.cend(), current.pageIndex) != undoPages.cend())
            {
                return getCorrectedStatusText(word->originalText);
            }

            const QString confidence = word->confidence.isAvailable() ? tr("%1/100").arg(PDFAppLocale::formatNumber(qint64(std::lround(*word->confidence.normalized))))
                                                                      : tr("unknown confidence");
            return getWordSelectedStatusText(word->text, confidence);
        }
    }

    // Stage O4, frame 62: a region of the page without text (the review part reads one page)
    if (const QWidget* reviewPage = panel->getTabPage(PDFAppOcrPanelPart::TabReview))
    {
        if (const PDFAppOcrReviewPart* reviewPart = reviewPage->findChild<PDFAppOcrReviewPart*>())
        {
            const QString regionText = reviewPart->getRegionStatusText();
            if (!regionText.isEmpty())
            {
                return regionText;
            }
        }
    }
    return getReviewTabStatusText();
}

}   // namespace pdf

#include "moc_pdfapptoolgui_ocr.cpp"
