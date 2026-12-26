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

#ifndef PDFAPPTOOLTAB_H
#define PDFAPPTOOLTAB_H

#include "pdfappglobal.h"
#include "pdfappowntabtoolhost.h"
#include "pdfapppage.h"
#include "pdfapptab.h"
#include "pdfdocumenttoolshell.h"

#include <QPointer>
#include <QString>

namespace pdf
{

class PDFAppDocumentChoiceDialog;
class PDFAppToolInputList;
class PDFAppToolTabPage;

/// The own tab of a tool (plan of step 2 of phase 2, 4.1): Merge
/// "Merge ●" (378:1049), Blank PDF "New document" (337:1976, K1). The route of the tab is
/// /tool/{toolId}/{instanceId}, the instance id has the form of a document id (128 bits of
/// randomness, R19); the tab shows only the page of its route (PDFAppToolTabPage).
///
/// Title and icon: the GUI of the tool (PDFDocumentToolGUI::getOwnTabTitle / getOwnTabIconName),
/// the catalog before the shell exists. The dot (K16): the GUI has a loss text (the list of
/// the inputs is not empty). The progress of a run is shown on the tab.
/// The tab is never stored in the session or in a workspace (getOpenDocuments skips it).
///
/// Ownership (checklist point 1): the window owns the tab (deleteLater by closeTab); the tab
/// owns the list of the inputs (a child, taken over by PDFAppMainWindow::createToolTab in one
/// synchronous call, R13; an empty list is created for a route without one, 378:1657) and
/// its page; the page owns the body, the host and the shell. The GUI of the tool holds the
/// list by a QPointer. The list outlives the shell: Discard result keeps the inputs (Q9).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolTab : public PDFAppTab
{
    Q_OBJECT

private:
    using BaseClass = PDFAppTab;

public:
    /// \param context Context of the application
    /// \param toolId Tool with its own tab (PDFDocumentToolCatalogEntry::hasOwnTab)
    /// \param instanceId Id of the instance (PDFAppRouteValues::documentId)
    /// \param inputList The inputs (the tab takes it over); nullptr = an empty list
    /// \param parent Parent widget
    explicit PDFAppToolTab(PDFAppContext* context, const QString& toolId, const QString& instanceId, PDFAppToolInputList* inputList, QWidget* parent = nullptr);
    virtual ~PDFAppToolTab() override;

    const QString& getToolId() const { return m_toolId; }
    const QString& getInstanceId() const { return m_instanceId; }

    /// Route of the tab: /tool/{toolId}/{instanceId}
    PDFAppRoute getRoute() const;

    /// The inputs of the tool (never null while the tab lives)
    PDFAppToolInputList* getInputList() const;

    /// The page of the tool, nullptr before the first navigation
    PDFAppToolTabPage* getToolPage() const;

    /// The shell of the tool, nullptr before the entry and after its end
    PDFDocumentToolShell* getShell() const;

    virtual QString getTabTitle() const override;
    virtual QString getTabIconName() const override;

    /// The close of the tab asks (PDFAppToolTabPage::requestClose: close-running, the own question of the tool, K16)
    /// in the flow of the tab (A0: shown, never exec): a run asks as close-running, an open result dialog refuses, a
    /// list of inputs asks whether it may be lost. Pending: the tab closes itself by its window after the answers
    /// (setCloseConfirmed, PDFAppMainWindow::closeTab). The tab may be deleted meanwhile (the caller guards it).
    virtual PDFAppLeaveResult requestTabClose() override;

    /// Undo and Redo of the tab act on the tool (the parameter model), Show sidebar on its left panel, Keyboard
    /// shortcuts opens the dialog about the tool; no other command works in the own tab of a tool
    virtual bool executeCommand(const QString& commandId) override;
    virtual bool isCommandEnabled(const QString& commandId) const override;
    virtual PDFAppCommandAvailability getCommandAvailability(const QString& commandId) const override;
    virtual QList<QKeySequence> getToolShortcuts() const override;
    virtual PDFDocumentToolShell* getToolShell() const override { return getShell(); }

    /// The dot of the tab (K16): something is lost by the close
    bool isTabUnsaved() const;

    /// Text of what is lost by the close of the tab ("The list of 3 files is lost."), empty = nothing
    QString getLossText() const;

    /// Progress of a run (0 - 1) shown on the tab, -1 = none
    qreal getTabProgress() const;

    /// Asks the navigator for the route of the tab (a tab created during a navigation shows
    /// its route from the event loop, PDFAppMainWindow::createToolTab)
    void showRoute();

    /// The tab closes itself without a question (an accepted result, Q9; Cancel asks)
    void setCloseConfirmed(bool isConfirmed) { m_isCloseConfirmed = isConfirmed; }
    bool isCloseConfirmed() const { return m_isCloseConfirmed; }

    /// The close of the tab asks (its flow runs: a question of the close is open)
    bool isAskingClose() const;

Q_SIGNALS:
    /// The title, the icon, the dot or the progress of the tab may have changed (the window
    /// updates the tab bar); a slot may not delete the tab
    void tabStateChanged();

protected:
    virtual QWidget* getPageArea() const override;
    virtual QVBoxLayout* getPageLayout() const override;
    virtual void onPageChanged() override;

private:
    void onPageStateChanged();
    void onPageCloseStepFinished(pdf::PDFAppLeaveResult result);

    QString m_toolId;
    QString m_instanceId;
    QPointer<PDFAppToolInputList> m_inputList;
    QPointer<QWidget> m_pageArea;
    QPointer<QVBoxLayout> m_pageLayout;
    bool m_isCloseConfirmed = false;
};

/// Page of the route /tool/{toolId}/{instanceId} in the own tab of the tool: the body
/// (PDFAppToolTabView), the host (PDFAppOwnTabToolHost) and the shell of the tool. Its
/// setRoute enters the shell; the shell ends with the page.
///
/// The end of the tool (closeRequested): Cancel closes the tab (the window asks K16);
/// Discard result keeps the tool with its inputs and its parameters (Q9: a new run of the
/// shell, the list stays); an accepted result closes the tab after the result is opened -
/// Then continue with starts on the new tab first, the close is the last statement (R17);
/// a result without the dialog (Blank PDF, isResultDialogSkipped) replaces the tab by the
/// tab of the new document (PDFAppMainWindow::replaceToolTab, 4.6). The tab and the shell
/// go only by deleteLater.
///
/// The route is refused (Page Not Found): an unknown tool, a tool without its own tab, a
/// tool without its GUI, or the tab of another instance.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolTabPage : public PDFAppPage
{
    Q_OBJECT

private:
    using BaseClass = PDFAppPage;

public:
    /// \param context Context of the application
    /// \param toolId Tool of the page
    /// \param parent The page area of the tab
    explicit PDFAppToolTabPage(PDFAppContext* context, const QString& toolId, QWidget* parent = nullptr);
    virtual ~PDFAppToolTabPage() override;

    const QString& getToolId() const { return m_toolId; }

    /// The own tab of the page (nullptr outside of one)
    PDFAppToolTab* getToolTab() const;

    PDFAppToolTabView* getTabView() const { return m_view.data(); }
    PDFAppOwnTabToolHost* getHost() const { return m_host.data(); }

    /// Shell of the tool, nullptr before the entry and after its end
    PDFDocumentToolShell* getShell() const { return m_shell.data(); }

    virtual QString getTitle() const override;
    virtual QString getHelpTopic() const override;
    virtual bool setRoute(const PDFAppRoute& route) override;

    /// A navigation leaves the tool: the questions of the close of the tab (requestClose) in the words of the tool,
    /// then the tool closes and the tab stays. Pending: the page reports its step after the answers.
    virtual PDFAppLeaveResult requestLeave(const PDFAppRoute& target, PDFAppLeaveFlow* flow) override;

    /// The questions of the close of the tab (see PDFAppToolTab::requestTabClose; A0: shown, never exec): a run asks
    /// close-running (Stop and Leave stops it), the own question of the tool (PDFDocumentToolGUI::
    /// requestOwnTabClose), else K16 (the loss text). Pending: the page reports by \p flow->finishStep(this page).
    /// A run of a tool with unsaved work (PDFDocumentToolShell::hasWorkToAsk) or with a loss text (a list of files) is
    /// not asked about: it is stopped and the question is the one about the work; the user, who stays, is told by a
    /// message of the status bar.
    virtual PDFAppLeaveResult requestClose(PDFAppLeaveFlow* flow) override;

    /// finishLeave; work, which exists only in the tool and which no answer has seen (a page, which the scanner has
    /// brought during a later question of the quit), is asked about before the leave goes on (Pending)
    virtual PDFAppLeaveResult requestFinishLeave(bool isProceeding, PDFAppLeaveFlow* flow) override;

    /// The end of the leave, which this page has accepted (the quit of the window; owner 2026-11-24, the rule of the
    /// tools in the tabs of the documents): \p isProceeding false = a later step has canceled the leave - the page,
    /// whose question was answered by closing (Discard List, Don't Save, Stop and Leave), closes its tab from the event
    /// loop without a second question (onCanceledLeaveQueued) and the window shows why; a page, which asked nothing or
    /// whose question was answered by Keep, stays. Work of the user made after the answer (inputs added during Save
    /// All) keeps the tab. Nothing runs inside the call. \returns true.
    virtual bool finishLeave(bool isProceeding) override;

    /// A question of the leave of this page or of its shell is open
    virtual bool isQuestionOpen() const override;

    /// The tool has a loss text (K16; the own tab asks with it) or unsaved work (PDFDocumentToolShell::hasWorkToAsk):
    /// while it is edited, while it runs and while its result is decided
    virtual bool hasUnsavedWork() const override;

    /// hasUnsavedWork, which the closing answer of this page has not seen (a file added to the list, while Save All of
    /// the quit wrote the documents), or a run, which the answer has not stopped
    virtual bool hasUnansweredWork() const override;

    /// The question of an own tab with a list of files (owner 2026-11-20, IPDFAppToolOwnTabQuestion): "Discard the
    /// list of 4 files?", what is lost (the files added and their order \p isListChanged, the changes to their pages
    /// \p isPagesChanged), \p keepText ("Keep Merging", Primary) and "Discard List" (trash)
    static PDFAppToolCloseQuestion createListCloseQuestion(int count, bool isListChanged, bool isPagesChanged, const QString& keepText, bool isTabClosing);

    /// The question of an own tab with chosen documents (Compare): "Discard the chosen documents?", \p keepText
    /// ("Keep Comparing") and "Discard List"
    static PDFAppToolCloseQuestion createChoiceCloseQuestion(const QString& keepText, bool isTabClosing);

Q_SIGNALS:
    /// The title, the dot or the progress of the tab may have changed
    void stateChanged();

private:
    /// Creates and enters the shell. \returns false, when the tool cannot run (the page
    /// shows nothing then)
    bool startShell();
    void deleteShell();

    /// Closes the shell (its mode, its run) before the tab goes. \returns false, when this
    /// page has been deleted meanwhile
    bool closeShell();
    void onCloseRequested(const pdf::PDFAppToolCloseRequest& request);
    void onShellStateChanged();
    void onProgressChanged();
    void onRestartQueued();

    /// What the close waits for
    enum class LeaveStage
    {
        None,
        Run,            ///< The question of the run (the shell): Stop and Leave stops it
        OwnQuestion,    ///< The own question of the tool (its GUI)
        LossQuestion,   ///< K16 of this page
        LossAction      ///< The third choice of K16: the tool keeps its work elsewhere (its shell reports the end)
    };

    /// K16: the question of the loss text (Pending), Done without a loss
    PDFAppLeaveResult askLossQuestion(PDFAppLeaveFlow* flow);

    /// The page waits for the Pending step of \p reporter (Pending; Refused, when it cannot wait)
    PDFAppLeaveResult waitForStep(PDFAppLeaveFlow* flow, QObject* reporter, LeaveStage stage);
    void onCloseStepFinished(pdf::PDFAppLeaveResult result);
    void onLossQuestionChosen(pdf::PDFAppDocumentChoice choice);

    /// The third choice of K16 (PDFAppToolCloseQuestion::actionText, Scan to PDF "Save as PDF…"): the shell applies it
    /// now (PDFDocumentToolShell::requestCloseQuestionAction). The leave goes on, when the work is kept; it waits,
    /// while the tool saves; it is refused and the tool stays with its work, when the save failed or was canceled.
    void applyLossAction();

    /// Ends the wait: a stopped run, a closed tool (a navigation), the report to the flow (the last call)
    void finishCloseStep(bool isAccepted);

    /// A leave still waits for the step of this page; the wait of a flow, which has ended meanwhile, is forgotten
    bool checkLeaveWait();

    /// The flow of the tab closed by Cancel of the tool has ended (\p isDone false: the tool takes requests again)
    void onCanceledCloseFinished(bool isDone);

    /// The leave, to which the question of this page was answered by closing, was canceled by a later step
    /// (finishLeave(false)): the tab closes now as by its answer, the window says why (the last call). A page asked
    /// again meanwhile, a result dialog, work changed since the answer keep the tab.
    void onCanceledLeaveQueued();

    /// The work of the user, which closing the tab loses (the loss text, the title of the question - it has the number
    /// of the scanned pages -, the number of the inputs): equal before and after = no work of the user since
    QString getLeaveWorkSignature() const;

    /// The question of K16 of now (IPDFAppToolOwnTabQuestion, else the generic one of \p lossText)
    PDFAppToolCloseQuestion createLossQuestion(const QString& lossText) const;

    /// The state of the tool has changed: the open question of K16 follows the work, the tab hears of it
    void onToolStateChanged();

    QString m_toolId;
    QPointer<PDFAppToolTabView> m_view;
    QPointer<PDFAppOwnTabToolHost> m_host;
    QPointer<PDFDocumentToolShell> m_shell;
    QPointer<PDFAppLeaveFlow> m_leaveFlow;      ///< The flow, whose step this page has left Pending; not owned
    LeaveStage m_leaveStage = LeaveStage::None;
    QPointer<PDFAppDocumentChoiceDialog> m_lossDialog;  ///< The question of K16, a child, deletes itself
    bool m_isRestartQueued = false;
    bool m_isLeavingTool = false;   ///< requestClose runs for requestLeave: only the tool closes, the tab stays
    bool m_isLeaveAnswered = false;     ///< The question of the close of the tab was answered by closing (owner 2026-11-24: final)
    bool m_isLeaveRunStopped = false;   ///< The answer was Stop and Leave: the end of the stopped run is no work of the user
    bool m_isRunStoppedToAsk = false;   ///< This leave has stopped the run before the question about the work: the user, who stays, is told
    bool m_isCanceledLeaveQueued = false;   ///< onCanceledLeaveQueued is posted
    QString m_leaveAnsweredWork;        ///< getLeaveWorkSignature at the answer (later work keeps the tab)
};

/// Factory of the page of a tool in its own tab (PDFAppToolPageKind::OwnTab)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolTabPageFactory : public PDFAppPageFactory
{
public:
    /// The tool depends on the route: nullptr
    virtual PDFAppPage* createPage(PDFAppContext* context, QWidget* parent) const override;

    /// The page of the tool of the route; nullptr (Page Not Found) without the
    /// implementation, the GUI or the own tab of the tool
    virtual PDFAppPage* createPageForRoute(PDFAppContext* context, QWidget* parent, const PDFAppRoute& route) const override;

    /// The tool has its own tab and its GUI
    static bool hasOwnTabPage(const QString& toolId);
};

}   // namespace pdf

#endif // PDFAPPTOOLTAB_H
