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

#include "pdfapptooldocumentpage.h"

#include "pdfappcommand.h"
#include "pdfapphelpcatalog.h"
#include "pdfappdocument.h"
#include "pdfappdocumentsave.h"
#include "pdfappdocumenttab.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolinputlist.h"
#include "pdfapptoolpageregistry.h"
#include "pdfapptooltab.h"
#include "pdfappmainwindow.h"
#include "pdfapptoolresultwriter.h"
#include "pdfdocumenttoolguiregistry.h"

#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolregistry.h"

namespace pdf
{

PDFAppToolDocumentPage::PDFAppToolDocumentPage(PDFAppContext* context, const QString& toolId, QWidget* parent) :
    BaseClass(context, parent),
    m_toolId(toolId)
{
    setObjectName(QStringLiteral("toolDocumentPage"));

    if (PDFAppDocumentTab* tab = getDocumentTab())
    {
        m_host = new PDFAppDocumentToolHost(tab, this);
    }
}

PDFAppToolDocumentPage::~PDFAppToolDocumentPage()
{
    // The shell leaves the mode while the page is whole
    PDFDocumentToolShell* shell = m_shell.data();
    m_shell = nullptr;
    delete shell;
}

QString PDFAppToolDocumentPage::getTitle() const
{
    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(m_toolId);
    return tool ? tool->getTitle() : BaseClass::getTitle();
}

QString PDFAppToolDocumentPage::getHelpTopic() const
{
    // One override for all the tools: the topic of the tool, without it the page Tools
    return PDFAppHelpCatalog::getToolPageTopic(m_toolId);
}

PDFAppLeaveResult PDFAppToolDocumentPage::requestLeave(const PDFAppRoute& target, PDFAppLeaveFlow* flow)
{
    if (!m_shell)
    {
        return PDFAppLeaveResult::Done;
    }

    // The tool, which is open already, stays as it is and its tab comes to the front. A tool closed already goes
    // on (Then continue with the same tool opens it anew). The route of a tool has no query (the route table
    // refuses one: the navigator shows such a route elsewhere, never here).
    if (!isLeftBy(target))
    {
        if (m_host)
        {
            m_host->activate();
        }
        return PDFAppLeaveResult::Refused;
    }

    // The shell may ask (a run, the unsaved work) and anything may be closed meanwhile (a retired page refuses). The
    // guard stays (RC6-M1): the activation of the shell may delete the tab synchronously in a test.
    QPointer<PDFAppToolDocumentPage> guard(this);
    const PDFAppLeaveResult result = m_shell->requestLeave(flow);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return PDFAppLeaveResult::Refused;
    }
    switch (result)
    {
        case PDFAppLeaveResult::Done:
            return continueLeave(flow);
        case PDFAppLeaveResult::Pending:
            return waitForShell(flow, LeaveStage::Leave);
        case PDFAppLeaveResult::Refused:
            break;
    }
    return PDFAppLeaveResult::Refused;
}

PDFAppLeaveResult PDFAppToolDocumentPage::continueLeave(PDFAppLeaveFlow* flow)
{
    // The page has started the leave and nothing asks after it: it goes on - a choice of the question, which changes
    // the document, is applied while the tool still edits (one Undo step), then the tool closes (owner 2026-11-20,
    // decision 8). Work, which the choice could not keep, refuses the navigation (owner 2026-11-21). The slots of
    // the commit may close anything (the guard: the activation of the shell, RC6-M1).
    QPointer<PDFAppToolDocumentPage> guard(this);
    const PDFAppLeaveResult result = m_shell ? m_shell->requestFinishLeave(true, flow) : PDFAppLeaveResult::Done;
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return PDFAppLeaveResult::Refused;
    }
    switch (result)
    {
        case PDFAppLeaveResult::Done:
            return closeAfterLeave();
        case PDFAppLeaveResult::Pending:
            return waitForShell(flow, LeaveStage::LeaveFinish);
        case PDFAppLeaveResult::Refused:
            break;
    }
    return PDFAppLeaveResult::Refused;
}

PDFAppLeaveResult PDFAppToolDocumentPage::closeAfterLeave()
{
    if (m_shell)
    {
        m_shell->close();
    }
    return PDFDeferredDeletion::isRetired(this) ? PDFAppLeaveResult::Refused : PDFAppLeaveResult::Done;
}

PDFAppLeaveResult PDFAppToolDocumentPage::waitForShell(PDFAppLeaveFlow* flow, LeaveStage stage)
{
    // The shell reports its answer to the flow; this page reports its own step after it (the caller waits for the page)
    if (!m_shell || !flow || isWaitingForShell() || !flow->waitForStep(m_shell.data(), this, &PDFAppToolDocumentPage::onShellStepFinished))
    {
        return PDFAppLeaveResult::Refused;
    }
    m_leaveFlow = flow;
    m_leaveStage = stage;
    return PDFAppLeaveResult::Pending;
}

bool PDFAppToolDocumentPage::isWaitingForShell()
{
    if (m_leaveFlow && m_leaveFlow->isWaitingFor(this))
    {
        return true;
    }

    // The flow has ended without the step of this page (canceled from outside, L1 of the review of A0): the wait is
    // forgotten, the next leave asks anew
    m_leaveFlow = nullptr;
    m_leaveStage = LeaveStage::None;
    return false;
}

void PDFAppToolDocumentPage::onShellStepFinished(PDFAppLeaveResult result)
{
    QPointer<PDFAppLeaveFlow> flow = m_leaveFlow;
    const LeaveStage stage = m_leaveStage;
    m_leaveFlow = nullptr;
    m_leaveStage = LeaveStage::None;
    if (!flow || !flow->isRunning())
    {
        return;
    }

    // The flow, the tab and the tool may have changed while the question was open: the continuation reads them again
    // (the shell, which has gone, has nothing left to lose). The report is the last call of each branch; a page
    // retired meanwhile reports nothing (the end of the page refuses its step).
    PDFAppLeaveResult pageResult = result == PDFAppLeaveResult::Done ? PDFAppLeaveResult::Done : PDFAppLeaveResult::Refused;
    switch (stage)
    {
        case LeaveStage::None:
        case LeaveStage::Forward:
            break;

        case LeaveStage::Leave:
            if (pageResult == PDFAppLeaveResult::Done)
            {
                pageResult = continueLeave(flow);
            }
            break;

        case LeaveStage::LeaveFinish:
            if (pageResult == PDFAppLeaveResult::Done)
            {
                pageResult = closeAfterLeave();
            }
            break;
    }

    if (!flow || PDFDeferredDeletion::isRetired(this) || pageResult == PDFAppLeaveResult::Pending)
    {
        return;
    }
    flow->finishStep(this, pageResult);
}

PDFAppLeaveResult PDFAppToolDocumentPage::forwardShellStep(PDFAppLeaveResult result, PDFAppLeaveFlow* flow)
{
    return result == PDFAppLeaveResult::Pending ? waitForShell(flow, LeaveStage::Forward) : result;
}

PDFAppLeaveResult PDFAppToolDocumentPage::requestClose(PDFAppLeaveFlow* flow)
{
    // The question of the work of the user in every state: the shell stops a run first (its operation ends, so the tab
    // asks no second question about it), an open result dialog refuses. A run without unsaved work is asked by the tab
    // (its operation, close-running). A page accepted without the question of the tool keeps no answer of an earlier
    // leave (RLC1 L1: its end applies and closes nothing).
    if (!m_shell || (m_shell->getState() != PDFDocumentToolShell::State::Editing && !m_shell->hasUnsavedWork()))
    {
        if (m_shell)
        {
            m_shell->forgetLeaveAnswer();
        }
        return PDFAppLeaveResult::Done;
    }

    // The guard: the activation of the shell may delete the tab synchronously in a test (RC6-M1)
    QPointer<PDFAppToolDocumentPage> guard(this);
    const PDFAppLeaveResult result = m_shell->requestLeave(flow);
    return !guard || PDFDeferredDeletion::isRetired(this) ? PDFAppLeaveResult::Refused : forwardShellStep(result, flow);
}

bool PDFAppToolDocumentPage::hasUnsavedWork() const
{
    return m_shell && m_shell->hasUnsavedWork();
}

bool PDFAppToolDocumentPage::hasUnansweredWork() const
{
    return m_shell && m_shell->hasUnansweredWork();
}

bool PDFAppToolDocumentPage::refusesOutsideChanges() const
{
    return m_shell && m_shell->refusesOutsideChanges();
}

quint64 PDFAppToolDocumentPage::getWorkStamp() const
{
    return m_shell ? m_shell->getWorkStamp() : 0;
}

void PDFAppToolDocumentPage::prepareClose()
{
    if (m_shell)
    {
        m_shell->recordInteractiveUse();
    }
}

bool PDFAppToolDocumentPage::isQuestionOpen() const
{
    return m_shell && m_shell->isQuestionOpen();
}

bool PDFAppToolDocumentPage::isDocumentCommandHandled(const QString& commandId, bool* isEnabled) const
{
    const PDFAppToolCommandState state = m_shell ? m_shell->getDocumentCommandState(commandId) : PDFAppToolCommandState::NotHandled;
    if (state == PDFAppToolCommandState::NotHandled)
    {
        return false;
    }
    *isEnabled = state == PDFAppToolCommandState::Enabled;
    return true;
}

std::optional<PDFAppCommandAvailability> PDFAppToolDocumentPage::getDocumentCommandAvailability(const QString& commandId) const
{
    return m_shell ? m_shell->getDocumentCommandAvailability(commandId) : std::nullopt;
}

bool PDFAppToolDocumentPage::handleDocumentCommand(const QString& commandId)
{
    // The last call: the tool may close itself, the tab or the window
    return m_shell && m_shell->handleDocumentCommand(commandId);
}

bool PDFAppToolDocumentPage::hasSaveQuestion() const
{
    return m_shell && m_shell->hasSaveQuestion();
}

bool PDFAppToolDocumentPage::isDocumentReloadDeferred() const
{
    return m_shell && m_shell->isDocumentReloadDeferred();
}

bool PDFAppToolDocumentPage::requestSaveQuestion(const QString& commandId)
{
    return m_shell && m_shell->requestSaveQuestion(commandId);
}

bool PDFAppToolDocumentPage::isLeftBy(const PDFAppRoute& target) const
{
    const bool isOpen = m_shell && m_shell->getState() != PDFDocumentToolShell::State::Closed;
    return !isOpen || !(target == getRoute());
}

PDFAppLeaveResult PDFAppToolDocumentPage::requestDocumentLock(PDFAppLeaveFlow* flow)
{
    // Only a tool, which the lock ends (PDFDocumentToolShell::onLockChanged), in every state, in which it has unsaved
    // work (a run does not refuse the lock); a page accepted without the question keeps no answer of an earlier leave
    // (RLC1 L1)
    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(m_toolId);
    const bool isEnded = tool && tool->getLockedAccess() == PDFDocumentToolLockedAccess::Unavailable;
    if (!m_shell || !isEnded || (m_shell->getState() != PDFDocumentToolShell::State::Editing && !m_shell->hasUnsavedWork()))
    {
        if (m_shell)
        {
            m_shell->forgetLeaveAnswer();
        }
        return PDFAppLeaveResult::Done;
    }

    // The guard: the activation of the shell may delete the tab synchronously in a test (RC6-M1)
    QPointer<PDFAppToolDocumentPage> guard(this);
    const PDFAppLeaveResult result = m_shell->requestLeave(flow);
    return !guard || PDFDeferredDeletion::isRetired(this) ? PDFAppLeaveResult::Refused : forwardShellStep(result, flow);
}

PDFAppLeaveResult PDFAppToolDocumentPage::requestFinishLeave(bool isProceeding, PDFAppLeaveFlow* flow)
{
    if (!m_shell)
    {
        return PDFAppLeaveResult::Done;
    }

    // The guard: the activation of the shell may delete the tab synchronously in a test (RC6-M1)
    QPointer<PDFAppToolDocumentPage> guard(this);
    const PDFAppLeaveResult result = m_shell->requestFinishLeave(isProceeding, flow);
    return !guard || PDFDeferredDeletion::isRetired(this) ? PDFAppLeaveResult::Refused : forwardShellStep(result, flow);
}

bool PDFAppToolDocumentPage::finishLeave(bool isProceeding)
{
    return !m_shell || m_shell->finishLeave(isProceeding);
}

PDFAppRoute PDFAppToolDocumentPage::getCurrentRoute() const
{
    return getRoute();
}

bool PDFAppToolDocumentPage::isRouteOfPage(const PDFAppRoute& route) const
{
    const PDFAppDocumentTab* tab = getDocumentTab();
    const QStringList& segments = route.getSegments();
    if (!tab || segments.size() != 4 || segments[1] != tab->getDocumentId() || segments[3] != m_toolId)
    {
        return false;
    }

    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(m_toolId);
    if (!tool || tool->getLockedAccess() == PDFDocumentToolLockedAccess::NoDocument)
    {
        return false;
    }

    // T3: the panels and the catalog offer the tool with the reason, a direct route is
    // only a manual one
    return !isRefusedByLock(m_toolId, tab->getDocument());
}

bool PDFAppToolDocumentPage::isRefusedByLock(const QString& toolId, const PDFAppDocument* document)
{
    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(toolId);
    return tool && document && document->isLocked() && tool->getLockedAccess() == PDFDocumentToolLockedAccess::Unavailable;
}

QString PDFAppToolDocumentPage::getLockRefusalText(const QString& toolId)
{
    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(toolId);
    return tr("The document is locked, so %1 cannot change it.").arg(tool ? tool->getTitle() : QString());
}

QString PDFAppToolDocumentPage::getRefusalText() const
{
    const PDFAppDocumentTab* tab = getDocumentTab();
    const PDFAppDocument* document = tab ? tab->getDocument() : nullptr;
    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(m_toolId);
    if (!document || !tool)
    {
        return tr("This tool cannot run on this document.");
    }

    // The lock of a file comes only when the document is shown, after setRoute
    switch (PDFAppToolResultWriter::getDocumentRefusal(tool, document))
    {
        case PDFAppToolResultWriter::DocumentRefusal::Locked:
            return getLockRefusalText(m_toolId);
        case PDFAppToolResultWriter::DocumentRefusal::DisplayVersion:
            return PDFAppDocument::getPagedXFARefusalText();
        case PDFAppToolResultWriter::DocumentRefusal::AttachmentsLocked:
            return tr("The attachments of this document are still encrypted, so %1 cannot make a PDF of it. Enter their password by Enter Password… in the Attachments panel first.").arg(tool->getTitle());
        case PDFAppToolResultWriter::DocumentRefusal::None:
            break;
    }
    return QString();
}

void PDFAppToolDocumentPage::applyRoute()
{
    // The same route again (a restored entry of the history): the tool stays. A retired page (its tab closed, step A)
    // opens nothing.
    if (m_shell || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFAppDocumentTab* tab = getDocumentTab();
    const std::shared_ptr<const PDFDocumentTool> tool = PDFDocumentToolRegistry::getTool(m_toolId);
    const std::shared_ptr<const PDFDocumentToolGUIFactory> factory = PDFDocumentToolGUIRegistry::getFactory(m_toolId);
    if (!tab || !m_host || !tool || !factory)
    {
        leaveToDocument(tr("This tool is not available."));
        return;
    }

    const QString refusal = getRefusalText();
    if (!refusal.isEmpty())
    {
        leaveToDocument(refusal);
        return;
    }

    // A tool with its own tab (Merge, plan of step 2 of phase 2, 4.1): the panel Tools, Then
    // continue with and this route open a new tab of the tool with this document as its
    // first input; the route of the tool leaves the history of the document tab. A tool with a
    // document host (Manage Pages, plan of step 3b, QB1 B) runs here, over this document.
    const PDFDocumentToolCatalogEntry* entry = PDFDocumentToolCatalog::findTool(m_toolId);
    if (entry && entry->hasOwnTab() && !entry->hasDocumentHost())
    {
        openOwnTab();
        return;
    }

    m_shell = new PDFDocumentToolShell(m_host, tool, factory->createGUI(), this);
    connect(m_shell.data(), &PDFDocumentToolShell::closeRequested, this, &PDFAppToolDocumentPage::onCloseRequested);

    const bool isEntered = m_shell->enter();
    if (!isEntered)
    {
        // Retired, never deleted here (step A): its parts and its runner go with it from the event loop (a shell
        // retired with this page already: nothing more)
        PDFDocumentToolShell* shell = m_shell.data();
        m_shell = nullptr;
        PDFDeferredDeletion::retire(shell);
        if (!PDFDeferredDeletion::isRetired(this))
        {
            leaveToDocument(tr("This tool cannot run on this document."));
        }
        return;
    }

    // The dot and the progress of the tab follow the tool (the window reads them after this navigation too)
    if (PDFDocumentToolGUI* gui = m_shell && !PDFDeferredDeletion::isRetired(this) ? m_shell->getGUI() : nullptr)
    {
        connect(gui, &PDFDocumentToolGUI::ownTabStateChanged, this, &PDFAppToolDocumentPage::onToolStateChanged);
    }
}

void PDFAppToolDocumentPage::onToolStateChanged()
{
    // Many tools say every change of their work here: the tab bar hears only of what it shows
    const std::pair<bool, int> tabState(m_shell && m_shell->hasWorkOnlyInTool(), m_shell ? m_shell->getOwnRunProgress() : -1);
    if (tabState != m_tabState)
    {
        m_tabState = tabState;

        // The last call
        Q_EMIT titleChanged();
    }
}

void PDFAppToolDocumentPage::openOwnTab()
{
    PDFAppDocumentTab* tab = getDocumentTab();
    PDFAppMainWindow* mainWindow = tab ? qobject_cast<PDFAppMainWindow*>(tab->window()) : nullptr;
    if (!tab || !mainWindow)
    {
        leaveToDocument(tr("This tool is not available."));
        return;
    }

    // The new tab shows its route after this navigation; a slot may close this page (retired: it navigates no more)
    PDFAppToolTab* toolTab = mainWindow->createToolTabForDocument(m_toolId, tab);
    if (!PDFDeferredDeletion::isRetired(this))
    {
        leaveToDocument(toolTab ? QString() : tr("This tool is not available."));
    }
}

void PDFAppToolDocumentPage::leaveToDocument(const QString& message)
{
    PDFAppToolCloseRequest request;
    request.reason = PDFAppToolCloseRequest::Reason::Refused;
    request.statusMessage = message;
    onCloseRequested(request);
}

void PDFAppToolDocumentPage::onCloseRequested(const PDFAppToolCloseRequest& request)
{
    // The signal may come from a button of a part: the parts live until the page goes. A page retired by foreign
    // code (step A, also with its tab) navigates no more; the tab is checked first (a test of the navigation deletes
    // a tab synchronously, the page goes with it).
    const PDFAppToolCloseRequest requestCopy = request;
    QPointer<PDFAppDocumentTab> tab = getDocumentTab();
    if (!tab)
    {
        return;
    }

    // The view gets its state back first: the route of the document is read from it
    if (m_shell)
    {
        m_shell->close();
        if (!tab || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }

    if (m_host && !requestCopy.statusMessage.isEmpty())
    {
        m_host->showTransientMessage(requestCopy.statusMessage);
    }

    // "Apply and Save" of the save question of the tool (KE.3): the result was kept in
    // this tab, the document is saved by the command the user gave. The save starts here, before the navigation:
    //  - this page is still the page of the tab and its tool is closed, so the handler of the save asks nobody (after
    //    the navigation it would ask the tool of "Then continue with" instead);
    //  - a save does not hold the document (PDFAppDocumentOperationKind::Save does not block the changes; the worker
    //    writes the snapshot of the version of now, i.e. the kept result), so the next tool enters, previews and
    //    runs while the file is written, and a document changed meanwhile stays modified
    //    (PDFAppDocument::setSavedAs with the written version);
    //  - a question of the save (the file dialog of a document without a file or of Save As, the question of a signed
    //    document) is shown without an event loop: the navigation goes on and the next tool opens under it.
    //  - a file, which has become read-only or is gone since the question (R3-4), does not refuse the command: the
    //    saver says why and offers Save As (PDFAppDocumentSaver::canSave).
    // The slots of the save may close the tab or this page: nothing more then.
    if (requestCopy.reason == PDFAppToolCloseRequest::Reason::Accepted && !requestCopy.saveCommandId.isEmpty())
    {
        tab->executeCommand(requestCopy.saveCommandId);
        if (!tab || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }

    // An address of a folder, which the navigator checks (the page is still connected)
    if (!requestCopy.folderToOpen.isEmpty())
    {
        Q_EMIT externalUrlRequested(QUrl::fromLocalFile(requestCopy.folderToOpen));
        if (!tab || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }

    const QString documentId = tab->getDocumentId();
    const bool isContinuedHere = !requestCopy.continueToolId.isEmpty() && requestCopy.continueDocumentId == documentId;
    if (isContinuedHere)
    {
        // F15: the next tool takes the place of this one in the history
        requestNavigation(PDFAppRoutes::documentTool(documentId, requestCopy.continueToolId), PDFAppNavigationMode::Replace);
        return;
    }

    // The route of the document as the view shows it now, without the route of the tool
    const PDFAppRoute documentRoute = PDFAppDocumentPage::getCurrentRoute();
    const PDFAppRoute route = documentRoute.isValid() && documentRoute.getSegments().size() == 2 ? documentRoute : PDFAppRoutes::document(documentId);

    // Back never leads to this tool (F15): the entry is replaced by the document, or the
    // entry of the document before it is taken - the history never has the document
    // twice next to each other (O25)
    const bool isContinuedElsewhere = !requestCopy.continueToolId.isEmpty() && !requestCopy.continueDocumentId.isEmpty();
    const PDFAppRoute continueRoute = isContinuedElsewhere ? PDFAppRoutes::documentTool(requestCopy.continueDocumentId, requestCopy.continueToolId) : PDFAppRoute();
    const QPointer<PDFAppMainWindow> window = qobject_cast<PDFAppMainWindow*>(tab->window());
    const PDFAppHistory& history = tab->getHistory();
    const PDFAppHistoryEntry* previousEntry = history.getEntry(history.getCurrentIndex() - 1);
    if (previousEntry && previousEntry->route.getSegments() == route.getSegments())
    {
        if (!requestBack())
        {
            return;
        }
    }
    else if (!requestNavigation(route, PDFAppNavigationMode::Replace))
    {
        return;
    }

    // The page is not connected to the navigator any more (replaced, retired from the event loop): the tab asks for
    // the route, unless it is closed itself
    if (isContinuedElsewhere && tab && !PDFDeferredDeletion::isRetired(tab.data()))
    {
        Q_EMIT tab->navigationRequested(continueRoute, PDFAppNavigationMode::Push);
        return;
    }

    // The result was opened in a tab of its own (the new document of Extract Pages, a saved copy): it is the current
    // tab - the navigation of this tab to its document has just activated this one (owner 2026-12-24)
    const bool isResultInOtherTab = requestCopy.reason == PDFAppToolCloseRequest::Reason::Accepted && !requestCopy.continueDocumentId.isEmpty() && requestCopy.continueDocumentId != documentId;
    if (isResultInOtherTab && window)
    {
        if (PDFAppTab* resultTab = window->findDocumentTab(requestCopy.continueDocumentId))
        {
            window->activateTab(resultTab);
        }
    }
}

PDFAppPage* PDFAppToolDocumentPageFactory::createPage(PDFAppContext* context, QWidget* parent) const
{
    Q_UNUSED(context);
    Q_UNUSED(parent);
    return nullptr;
}

PDFAppPage* PDFAppToolDocumentPageFactory::createPageForRoute(PDFAppContext* context, QWidget* parent, const PDFAppRoute& route) const
{
    const QString toolId = PDFAppToolRoutePageFactory::getToolId(PDFAppToolPageKind::Document, route);
    if (!PDFDocumentToolRegistry::isImplemented(toolId) || !PDFDocumentToolGUIRegistry::getFactory(toolId))
    {
        return nullptr;
    }
    return new PDFAppToolDocumentPage(context, toolId, parent);
}

}   // namespace pdf

#include "moc_pdfapptooldocumentpage.cpp"
