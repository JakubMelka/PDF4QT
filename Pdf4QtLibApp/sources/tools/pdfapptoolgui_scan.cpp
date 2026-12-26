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

#include "pdfapptoolgui_scan.h"
#include "pdfappcommandavailability.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentpermissions.h"
#include "pdfapplocale.h"
#include "pdfappplaintext.h"
#include "pdfappscantexts.h"
#include "pdfappthumbnailer.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolparametermodel.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumenttoolshell.h"

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace pdf
{

PDFAppScanToolGUI::PDFAppScanToolGUI(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppScanToolGUI::~PDFAppScanToolGUI() = default;

void PDFAppScanToolGUI::registerScanTools()
{
    // Without a backend the tool stays in the catalog and its page says why it cannot scan
    const QString toolId = QString::fromLatin1(PDFDocumentToolScan::TOOL_ID);
    if (!PDFDocumentToolRegistry::isImplemented(toolId))
    {
        PDFDocumentToolRegistry::registerTool(std::make_shared<PDFDocumentToolScan>());
    }
    if (!PDFDocumentToolGUIRegistry::getFactory(toolId))
    {
        PDFDocumentToolGUIRegistry::registerFactory(toolId, std::make_shared<PDFDocumentToolGUIFactoryOf<PDFAppScanToolGUI>>());
    }
}

PDFAppScanWorkspace* PDFAppScanToolGUI::getWorkspace()
{
    if (m_workspace || !getShell() || PDFDeferredDeletion::isRetired(this))
    {
        return m_workspace;
    }

    m_workspace = new PDFAppScanWorkspace(getContext(), this);
    m_edits = new PDFAppScanEdits(m_workspace, this);
    connect(m_workspace, &PDFAppScanWorkspace::stateChanged, this, &PDFAppScanToolGUI::onWorkspaceStateChanged);
    connect(m_workspace, &PDFAppScanWorkspace::settingsChanged, this, &PDFAppScanToolGUI::onWorkspaceSettingsChanged);
    connect(m_workspace, &PDFAppScanWorkspace::pagesChanged, this, &PDFAppScanToolGUI::onWorkspacePagesChanged);
    connect(m_workspace, &PDFAppScanWorkspace::scanProgressChanged, this, &PDFAppScanToolGUI::onWorkspaceProgressChanged);
    connect(m_workspace, &PDFAppScanWorkspace::previewChanged, this, &PDFAppScanToolGUI::onWorkspacePreviewChanged);
    PDFDeferredDeletion::connect(getShell(), &PDFDocumentToolShell::stateChanged, this, &PDFAppScanToolGUI::onShellStateChanged);
    if (PDFAppDocument* document = getDocument())
    {
        PDFDeferredDeletion::connect(document, &PDFAppDocument::lockChanged, this, &PDFAppScanToolGUI::onDocumentStateChanged);
        PDFDeferredDeletion::connect(document, &PDFAppDocument::fileChanged, this, &PDFAppScanToolGUI::onDocumentStateChanged);
    }
    // The start emits: a slot may close the tool
    QPointer<PDFAppScanWorkspace> workspace(m_workspace);
    workspace->start(PDFAppScanSettings::createFromParameters(getModel() ? getModel()->getValues() : QVariantMap()));
    return workspace;
}

void PDFAppScanToolGUI::retire()
{
    BaseClass::retire();
    if (m_workspace)
    {
        m_workspace->shutDown();
    }
}

// ------------------------------------------------------------------ the parts

void PDFAppScanToolGUI::describeToolbar(PDFAppToolPanelBuilder& builder)
{
    // Made again after a change of the language; the key stays
    PDFAppScanWorkspace* workspace = getWorkspace();
    m_scanToolbar = new PDFAppScanToolbar(workspace, builder, getToolbar(), getHost() ? getHost()->getView() : nullptr);
    PDFDeferredDeletion::connect(m_scanToolbar.data(), &PDFAppScanToolbar::scanRequested, this, &PDFAppScanToolGUI::onScanRequested);
    PDFDeferredDeletion::connect(m_scanToolbar.data(), &PDFAppScanToolbar::previewRequested, this, &PDFAppScanToolGUI::onPreviewRequested);
    PDFDeferredDeletion::connect(m_scanToolbar.data(), &PDFAppScanToolbar::customResolutionRequested, this, &PDFAppScanToolGUI::onCustomResolutionRequested);
    createKeyActions();
}

QWidget* PDFAppScanToolGUI::createLeftPanel(QWidget* parent)
{
    PDFAppScanWorkspace* workspace = getWorkspace();
    m_pageList = new PDFAppScanPageList(workspace, m_edits, parent);
    return m_pageList;
}

QWidget* PDFAppScanToolGUI::createRightPanel(QWidget* parent)
{
    m_panel = new PDFAppScanPanel(getWorkspace(), parent);
    m_panel->setDestination(getDestination());
    PDFDeferredDeletion::connect(m_panel.data(), &PDFAppScanPanel::destinationChosen, this, &PDFAppScanToolGUI::onDestinationChosen);
    return m_panel;
}

QWidget* PDFAppScanToolGUI::createCanvasPage(QWidget* parent)
{
    PDFAppScanWorkspace* workspace = getWorkspace();
    m_canvas = new PDFAppScanCanvas(workspace, m_edits, parent);
    PDFDeferredDeletion::connect(m_canvas.data(), &PDFAppScanCanvas::statusChanged, this, &PDFAppScanToolGUI::onCanvasStatusChanged);
    return m_canvas;
}

void PDFAppScanToolGUI::createKeyActions()
{
    QWidget* keyWidget = getHost() ? getHost()->getKeyWidget() : nullptr;
    if (!keyWidget || m_scanAction)
    {
        return;
    }
    m_scanAction = new QAction(keyWidget);
    m_scanAction->setObjectName(QStringLiteral("scanStartAction"));
    m_scanAction->setShortcuts(getKeyGroup().keys.front().sequences);
    m_scanAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    PDFDeferredDeletion::connect(m_scanAction.data(), &QAction::triggered, this, &PDFAppScanToolGUI::onScanRequested);
    keyWidget->addAction(m_scanAction);

    // A child of the key widget owned by the GUI: retire disables it at once
    PDFDeferredDeletion::setOwner(m_scanAction, this);
}

void PDFAppScanToolGUI::updateParts()
{
    if (m_panel)
    {
        m_panel->setDestination(getDestination());
    }
}

void PDFAppScanToolGUI::updateShell()
{
    // Each signal runs code of the application, which may close the tool
    QPointer<PDFAppScanToolGUI> guard(this);
    updateConfirmState();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateStatusText();
    }
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        m_toldProgress = getOwnRunProgress();
        updateOwnTabState();
    }
}

void PDFAppScanToolGUI::onScanRequested()
{
    // A number, which is still being typed in the panel, is the one the user wants; its slots run
    QPointer<PDFAppScanToolGUI> guard(this);
    if (m_panel)
    {
        m_panel->commitEntries();
    }
    if (guard && !PDFDeferredDeletion::isRetired(this) && m_workspace)
    {
        m_workspace->startScan();
    }
}

void PDFAppScanToolGUI::onPreviewRequested()
{
    if (m_workspace)
    {
        m_workspace->startPreview();
    }
}

void PDFAppScanToolGUI::onCustomResolutionRequested()
{
    if (m_panel)
    {
        m_panel->focusResolution();
    }
}

void PDFAppScanToolGUI::onDestinationChosen(bool isAddedToDocument)
{
    setAddedToDocument(isAddedToDocument);
}

void PDFAppScanToolGUI::onDocumentStateChanged()
{
    updateParts();
    updateShell();
}

void PDFAppScanToolGUI::onShellStateChanged()
{
    // The pages and the settings stay as they are while the PDF is made and while its result is decided
    if (m_workspace && getShell())
    {
        m_workspace->setEditing(getShell()->getState() == PDFDocumentToolShell::State::Editing);
    }
}

void PDFAppScanToolGUI::onWorkspaceStateChanged()
{
    updateParts();
    updateShell();
}

void PDFAppScanToolGUI::onWorkspaceSettingsChanged()
{
    // The model has the values for the memory of the tool; a refused value (nothing the user could do about it) keeps
    // the old one there
    if (getModel() && m_workspace)
    {
        QPointer<PDFAppScanToolGUI> guard(this);
        getModel()->setValues(m_workspace->getSettings().toParameters());
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            updateStatusText();
        }
    }
}

void PDFAppScanToolGUI::onWorkspacePreviewChanged()
{
    updateStatusText();
}

void PDFAppScanToolGUI::onWorkspacePagesChanged()
{
    // The open question about the pages names their number of now; the own tab does the same at ownTabStateChanged
    updateCloseQuestion();
    updateParts();
    updateShell();
}

void PDFAppScanToolGUI::onWorkspaceProgressChanged()
{
    // The tab bar draws the percent, a message of the driver without a new one changes nothing there
    if (getOwnRunProgress() != m_toldProgress)
    {
        updateShell();
        return;
    }
    QPointer<PDFAppScanToolGUI> guard(this);
    updateConfirmState();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateStatusText();
    }
}

void PDFAppScanToolGUI::onCanvasStatusChanged()
{
    // The page and the zoom of an own tab stand in its status bar, they go with the status text
    updateStatusText();
}

// ------------------------------------------------------------------ the destination

PDFAppScanDestination PDFAppScanToolGUI::getDestination() const
{
    PDFAppScanDestination destination;
    const PDFAppDocument* document = getDocument();
    if (!document)
    {
        return destination;
    }

    destination.hasDocument = true;
    destination.documentName = document->getTitle();
    destination.isAddedToDocument = getModel() && PDFDocumentToolScan::isAddedToDocument(getModel()->getValues());
    const PDFDocumentPointer pdfDocument = document->getDocument();
    destination.documentPageCount = pdfDocument ? PDFInteger(pdfDocument->getCatalog()->getPageCount()) : 0;
    if (document->isLocked())
    {
        destination.addRefusal = tr("Locked. Unlock the document to add pages.");
    }
    else if (!pdfDocument || !PDFAppDocumentPermissions::isAllowed(pdfDocument.data(), PDFSecurityHandler::Permission::Assemble))
    {
        destination.addRefusal = tr("The author of the document does not allow pages to be added.");
    }
    return destination;
}

void PDFAppScanToolGUI::setAddedToDocument(bool isAdded)
{
    // onParametersChanged says the rest
    if (getModel() && (!isAdded || getDestination().addRefusal.isEmpty()))
    {
        getModel()->setValue(QString::fromLatin1(PDFDocumentToolScan::PARAMETER_DESTINATION),
                             QString::fromLatin1(isAdded ? PDFDocumentToolScan::DESTINATION_ADD_TO_DOCUMENT : PDFDocumentToolScan::DESTINATION_NEW_DOCUMENT));
    }
}

// ------------------------------------------------------------------ the shell

QString PDFAppScanToolGUI::getConfirmText() const
{
    if (!getDestination().isAddedToDocument)
    {
        return tr("Create PDF");
    }
    const int count = m_workspace ? int(m_workspace->getPages().size()) : 0;
    return count == 1 ? tr("Add 1 Page") : (count == 0 ? tr("Add Pages") : tr("Add %Ln Pages", nullptr, count));
}

QString PDFAppScanToolGUI::getConfirmIconName() const
{
    return QStringLiteral("file-plus");
}

bool PDFAppScanToolGUI::isConfirmEnabled() const
{
    if (!m_workspace || m_workspace->isShutDown() || !BaseClass::isConfirmEnabled())
    {
        return false;
    }
    const PDFAppScanDestination destination = getDestination();
    return PDFAppScanTexts::getConfirmRefusal(m_workspace).isEmpty() && (!destination.isAddedToDocument || destination.addRefusal.isEmpty());
}

QString PDFAppScanToolGUI::getConfirmRefusalReason() const
{
    const QString refusal = PDFAppScanTexts::getConfirmRefusal(m_workspace);
    return refusal.isEmpty() ? getDestination().addRefusal : refusal;
}

PDFAppToolKeyGroup PDFAppScanToolGUI::getKeyGroup()
{
    PDFAppToolKeyGroup group = PDFAppToolKeyGroup::createToolGroup();
    group.add(KeyScan, tr("Scan"), { QKeySequence(Qt::Key_F5) });
    return group;
}

std::vector<PDFAppToolKeyGroup> PDFAppScanToolGUI::getKeyGroups() const
{
    PDFAppToolKeyGroup toolGroup = getKeyGroup();
    if (m_workspace)
    {
        // The conditions of startScan; why not is what the panel says of the scanner
        const bool isRunning = m_workspace->isScanning() || !m_workspace->isEditable();
        const QString refusal = PDFAppScanTexts::getScanRefusal(m_workspace);
        toolGroup.keys.front().setAvailable(m_workspace->canScan(), isRunning ? PDFAppCommandReasons::operationRunning() : (refusal.isEmpty() ? PDFAppScanTexts::getStateLine(m_workspace).text : refusal));
    }
    std::vector<PDFAppToolKeyGroup> groups = { std::move(toolGroup) };
    const std::vector<PDFAppToolKeyGroup> editGroups = m_edits ? m_edits->getKeyGroups() : std::vector<PDFAppToolKeyGroup>();
    groups.insert(groups.end(), editGroups.cbegin(), editGroups.cend());
    const std::vector<PDFAppToolKeyGroup> canvasGroups = m_canvas ? m_canvas->getKeyGroups() : std::vector<PDFAppToolKeyGroup>();
    groups.insert(groups.end(), canvasGroups.cbegin(), canvasGroups.cend());
    return groups;
}

QString PDFAppScanToolGUI::getStatusText() const
{
    return PDFAppScanTexts::getStatusText(m_workspace, getDestination());
}

bool PDFAppScanToolGUI::handleEscape()
{
    return m_canvas && m_canvas->handleEscape();
}

QString PDFAppScanToolGUI::getEscapeModeHint() const
{
    return m_canvas ? m_canvas->getEscapeHint() : QString();
}

QString PDFAppScanToolGUI::getOwnTabTitle() const
{
    return tr("New document");
}

QString PDFAppScanToolGUI::getOwnTabIconName() const
{
    return QStringLiteral("file");
}

QString PDFAppScanToolGUI::getOwnTabPageText() const
{
    return m_canvas ? m_canvas->getPageText() : QString();
}

QString PDFAppScanToolGUI::getOwnTabZoomText() const
{
    return m_canvas ? m_canvas->getZoomText() : QString();
}

bool PDFAppScanToolGUI::isResultInThisTab() const
{
    return true;
}

bool PDFAppScanToolGUI::hasOwnStatusItems() const
{
    return true;
}

bool PDFAppScanToolGUI::isWorkOnlyInTool() const
{
    return true;
}

bool PDFAppScanToolGUI::isDocumentReloadDeferred() const
{
    return hasUnsavedWork() || isOwnRunActive();
}

QString PDFAppScanToolGUI::getOwnTabLossText() const
{
    return hasUnsavedWork() ? getCloseQuestion().text : QString();
}

PDFAppToolCloseQuestion PDFAppScanToolGUI::getOwnTabCloseQuestion(bool isTabClosing) const
{
    Q_UNUSED(isTabClosing);
    return getCloseQuestion();
}

bool PDFAppScanToolGUI::hasUnsavedWork() const
{
    // The pages, which are in the file of Save as PDF…, are saved as long as nothing changes them
    return m_workspace && !m_workspace->getPages().empty() && m_workspace->getPages() != m_savedPages;
}

PDFAppToolCloseQuestion PDFAppScanToolGUI::getCloseQuestion() const
{
    PDFAppToolCloseQuestion question;
    if (hasUnsavedWork())
    {
        const int count = int(m_workspace->getPages().size());
        const bool isOne = count == 1;
        question.title = isOne ? tr("Discard the scanned page?") : tr("Discard the %Ln scanned pages?", nullptr, count);
        question.text = isOne ? tr("The page is not in a PDF yet. Closing the tool removes it; save it as a PDF to keep it.")
                              : tr("The pages are not in a PDF yet. Closing the tool removes them; save them as a PDF to keep them.");
        question.keepText = tr("Keep Scanning");
        question.actionText = tr("Save as PDF…");
        question.actionIconName = QStringLiteral("save-as");
        question.discardText = isOne ? tr("Discard Page") : tr("Discard Pages");
    }
    return question;
}

// ------------------------------------------------------------------ Save as PDF…

bool PDFAppScanToolGUI::applyCloseQuestionAction()
{
    if (m_workspace && !PDFDeferredDeletion::isRetired(this))
    {
        if (!m_save)
        {
            m_save = new PDFAppScanSave(m_workspace, this);
            connect(m_save, &PDFAppScanSave::finished, this, &PDFAppScanToolGUI::onSaveFinished);
        }
        m_save->start(getHost() ? getHost()->getKeyWidget() : nullptr, getSaveFolder());
    }

    // The leave waits for the dialog of the save (askIncompleteClose)
    return false;
}

QDialog* PDFAppScanToolGUI::askIncompleteClose()
{
    return m_save && !PDFDeferredDeletion::isRetired(this) ? m_save->getDialog() : nullptr;
}

QString PDFAppScanToolGUI::getSaveFolder() const
{
    const PDFAppDocument* document = getDocument();
    if (document && !document->getFilePath().isEmpty())
    {
        return QFileInfo(document->getFilePath()).absolutePath();
    }
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return documents.isEmpty() ? QDir::homePath() : documents;
}

void PDFAppScanToolGUI::recordSavedFile(const QString& filePath)
{
    // As a saved document and an accepted result: the user finds the file on Home, the next scan begins with these
    // settings
    PDFAppContext* context = getContext();
    if (context && context->getDatabase())
    {
        QString storedPath;
        const PDFDatabaseError error = context->getRecent().recordOpened(filePath, &storedPath);
        if (error.isError())
        {
            qWarning("The saved file was not recorded in Recent: %s", qPrintable(error.toString()));
        }
        else if (PDFAppThumbnailer* thumbnailer = context->getThumbnailer())
        {
            thumbnailer->requestThumbnail(storedPath.isEmpty() ? filePath : storedPath);
        }
    }
    if (getModel())
    {
        const PDFDatabaseError error = getModel()->storeLastValues(getLastValues());
        if (error.isError())
        {
            qWarning("The last values of the tool were not stored: %s", qPrintable(error.toString()));
        }
    }
}

void PDFAppScanToolGUI::onSaveFinished(PDFAppScanSave::Result result)
{
    if (PDFDeferredDeletion::isRetired(this) || !m_save)
    {
        return;
    }

    // The slots of the calls below may close the tool
    QPointer<PDFAppScanToolGUI> guard(this);
    QString message = tr("The scanned pages were not saved. Scan to PDF stays open with them.");
    if (result != PDFAppScanSave::Result::Canceled)
    {
        m_savedPages = m_save->getSavedPages();
        const QString filePath = m_save->getFilePath();
        const QString name = PDFAppPlainText::isolate(QFileInfo(filePath).fileName());
        switch (result)
        {
            case PDFAppScanSave::Result::Saved:
                message = tr("The scanned pages were saved to %1.").arg(name);
                break;
            case PDFAppScanSave::Result::WrittenAfterCancel:
                message = tr("The scanned pages were saved to %1. Scan to PDF stays open.").arg(name);
                break;
            case PDFAppScanSave::Result::PartlySaved:
            {
                // The file was written before the last page came; the pages of the tool are not saved
                const int savedCount = int(m_savedPages.size());
                const bool isPart = m_workspace && savedCount < int(m_workspace->getPages().size());
                message = !isPart ? tr("%1 has the scanned pages without their last change. Scan to PDF stays open.").arg(name)
                                  : (savedCount == 1 ? tr("%1 has only the first page. Scan to PDF stays open with all of them.").arg(name)
                                                     : tr("%1 has only the first %Ln pages. Scan to PDF stays open with all of them.", nullptr, savedCount).arg(name));
                break;
            }
            case PDFAppScanSave::Result::Canceled:
                break;
        }
        recordSavedFile(filePath);
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            updateOwnTabState();
        }
    }
    if (guard && !PDFDeferredDeletion::isRetired(this) && getHost())
    {
        getHost()->showTransientMessage(message);
    }

    // The last call: the leave goes on (or, without one, the tool closes)
    PDFDocumentToolShell* shell = guard && !PDFDeferredDeletion::isRetired(this) ? getShell() : nullptr;
    if (shell && result == PDFAppScanSave::Result::Saved)
    {
        shell->closeAfterQuestion();
    }
}

PDFAppToolUndoTarget* PDFAppScanToolGUI::getOwnUndoTarget()
{
    PDFAppScanWorkspace* workspace = getWorkspace();
    return workspace ? workspace->getUndoTarget() : nullptr;
}

bool PDFAppScanToolGUI::isOwnRunActive() const
{
    return m_workspace && m_workspace->isScanning();
}

void PDFAppScanToolGUI::stopOwnRun()
{
    if (m_workspace)
    {
        m_workspace->stopScan();
    }
}

QString PDFAppScanToolGUI::getStopText() const
{
    if (!isOwnRunActive())
    {
        return QString();
    }
    const PDFAppScanWorkspace::Phase phase = m_workspace->getPhase();
    if (phase == PDFAppScanWorkspace::Phase::Stopping)
    {
        return tr("Stopping…");
    }
    return phase == PDFAppScanWorkspace::Phase::Previewing ? tr("Stop") : tr("Stop (%1)").arg(PDFAppLocale::formatNumber(m_workspace->getScanSnapshot().pageCount));
}

int PDFAppScanToolGUI::getOwnRunProgress() const
{
    // The current page: how many come nobody knows
    return isOwnRunActive() ? qBound(0, m_workspace->getScanSnapshot().percentage, 100) : -1;
}

bool PDFAppScanToolGUI::isStopEnabled() const
{
    return !isOwnRunActive() || m_workspace->getPhase() != PDFAppScanWorkspace::Phase::Stopping;
}

std::vector<PDFSecurityHandler::Permission> PDFAppScanToolGUI::getRunPermissions() const
{
    std::vector<PDFSecurityHandler::Permission> permissions;
    if (getDestination().isAddedToDocument)
    {
        permissions.push_back(PDFSecurityHandler::Permission::Assemble);
    }
    return permissions;
}

void PDFAppScanToolGUI::prepareEnvironment(PDFAppToolRunEnvironment* environment) const
{
    BaseClass::prepareEnvironment(environment);
    if (environment && m_workspace)
    {
        // The run has its own instance with its own copy of the list; the files of the pages live as long as it does
        environment->runTool = std::make_shared<PDFDocumentToolScan>(m_workspace->createToolPages());
    }
}

void PDFAppScanToolGUI::onParametersChanged(const QString& name)
{
    BaseClass::onParametersChanged(name);
    if (name == QLatin1String(PDFDocumentToolScan::PARAMETER_DESTINATION))
    {
        onDocumentStateChanged();
    }
}

void PDFAppScanToolGUI::onDocumentChanged()
{
    BaseClass::onDocumentChanged();
    onDocumentStateChanged();
}

}   // namespace pdf

#include "moc_pdfapptoolgui_scan.cpp"
