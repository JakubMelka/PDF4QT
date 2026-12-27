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

#ifndef PDFAPPMAINWINDOW_H
#define PDFAPPMAINWINDOW_H

#include "pdfappglobal.h"
#include "pdfappfiledrop.h"
#include "pdfappinstance.h"
#include "pdfappnavigator.h"
#include "pdfapproutetable.h"
#include "pdfapptab.h"
#include "pdfapptopbar.h"
#include "pdfappwindowframe.h"

#include <QList>
#include <QPointer>
#include <QStringList>
#include <QAction>
#include <QStackedWidget>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <map>
#include <vector>

namespace pdf
{

class PDFMessageBox;
class PDFAppDocument;
class PDFAppDocumentTab;
class PDFAppOpenFailedDialog;
class PDFAppOpenFailure;
class PDFAppSaveWorkspaceDialog;
class PDFAppSessionRecorder;
class PDFAppTabMenu;
class PDFAppToolInputList;
class PDFAppToolTab;

/// The choice of a choice dialog (pdfappdocumentdialogs.h)
enum class PDFAppDocumentChoice;

/// Main window of the application: one window per process without the frame of the
/// system, the top bar with the tabs (the Home tab is not closable, tabs New tab
/// and later documents and tools), the New tab button and the window controls,
/// below it the content of the current tab. The window owns the navigator, binds
/// the commands of the registry to its actions with the shortcuts of the user
/// (updated by the notifier of the database), receives the requests of other
/// processes (raises and activates itself, shows the errors of their command
/// lines) and suspends the server of the running instance while it is being
/// closed.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMainWindow : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Maximal number of errors of other processes kept by the window
    static constexpr int MAXIMUM_FORWARDED_ERRORS = 100;

    /// Maximal number of tabs (the window refuses more New tabs)
    static constexpr int MAXIMUM_TABS = 200;

    /// Maximal number of closed tabs, which Reopen Closed Tab remembers
    static constexpr int MAXIMUM_CLOSED_TABS = 20;

    /// Delay, which joins the failures of the files read in the workers into one dialog
    static constexpr int OPEN_FAILURE_DELAY = 100;

    /// Dynamic property of a message box or a dialog of the window, which only informs: a document opened while it
    /// is shown is not held back for it (the language manager of Recognize Text sets it too)
    static constexpr const char* NON_BLOCKING_PROPERTY = "pdf4qtNonBlocking";

    explicit PDFAppMainWindow(PDFAppContext* context, QWidget* parent = nullptr);
    virtual ~PDFAppMainWindow() override;

    PDFAppContext* getContext() const { return m_context; }
    PDFAppNavigator* getNavigator() const { return m_navigator; }
    PDFAppTopBar* getTopBar() const { return m_topBar; }
    PDFAppWindowFrame* getFrame() const { return m_frame; }
    PDFDocumentTabBar* getTabBar() const;

    /// The Home tab (it is created again, if the application has deleted it)
    PDFAppWorkspaceTab* getHomeTab();

    /// Body of the window below the top bar (the content of the tabs): the dialogs
    /// of the window cover it by their scrim and center their card over it, the top
    /// bar with the tabs and the buttons of the window stays uncovered (Figma
    /// app-body of pdf4qt-recent-clear-history 941:135742)
    QWidget* getDialogHost() const;

    /// Body of the main window of the widget (nullptr outside of a main window)
    static QWidget* findDialogHost(const QWidget* widget);

    /// Prepares a dialog of the window of the widget: the scrim covers the body
    /// of the window (nothing happens outside of a main window or for a null box)
    static void prepareDialog(PDFMessageBox* messageBox, const QWidget* widget);

    /// Local files are dragged over the window (the drop zones are highlighted;
    /// it ends by the leave of the drag, by the drop and by Esc, which the system
    /// reports as the leave)
    bool isFileDragActive() const { return m_isFileDragActive; }

    /// Current tab
    PDFAppTab* getCurrentTab() const;

    /// Tabs in the order of the tab bar
    QList<PDFAppTab*> getTabs() const;

    /// Tab of the identifier (PDFAppTab::getId), nullptr = it has been closed
    PDFAppTab* findTab(quint64 id) const;

    /// Index of the tab of the identifier in the tab bar, -1 = none
    int findTabIndex(quint64 id) const;

    /// The menus of the tabs (a click with the right button on the tab bar, the button of the list)
    PDFAppTabMenu* getTabMenu() const;

    /// Adds a tab New tab after the current one (not shown, no route yet).
    /// \returns nullptr, if there are too many tabs.
    PDFAppTab* createNewTab();

    /// Command New tab: a new tab New tab with /open, activated
    PDFAppTab* openNewTab();

    /// The Help tab of the window (nullptr, if there is none)
    PDFAppTab* findHelpTab() const;

    /// Adds the Help tab after the current tab (not shown, no route yet).
    /// \returns nullptr, if there are too many tabs.
    PDFAppTab* createHelpTab();

    /// Makes the tab current
    void activateTab(PDFAppTab* tab);

    /// The modal dialog, for which the opening of a document and the dialog of the result of a
    /// tool wait (a message box, which only informs, is not one), nullptr if none
    static QWidget* getBlockingModalWidget();

    /// Closes the tab (not the Home tab): requestCloseTab. \returns true, when the tab has been closed in this call;
    /// false = it stays (refused) or its question is open (it closes itself after the last answer).
    bool closeTab(PDFAppTab* tab);

    /// Closes the tab (not the Home tab) without a nested event loop (A0): its questions are shown in the flow of the
    /// tab (PDFAppTab::requestTabClose). Done = closed in this call; Refused = it stays; Pending = a question is open
    /// (or the save of the close runs): the tab closes itself by closeTab after the last answer, or stays.
    PDFAppLeaveResult requestCloseTab(PDFAppTab* tab);

    /// The close of a tab by the user (its button, the middle button, the command, its menu): refused while the flow
    /// of the window runs (isTabCloseBlocked), its question comes forward
    void closeTabByUser(PDFAppTab* tab);

    /// The flow of the window runs (the quit, the close of more tabs, the end of the session): no tab is closed by
    /// the user meanwhile
    bool isTabCloseBlocked() const;

    /// The tabs, which one request closes (the menu of a tab). The Home tab always stays, also a tab, which is saving
    /// itself before its own close.
    enum class TabSet
    {
        Others,     ///< Every tab but the one of the request
        ToTheRight, ///< The tabs after the one of the request in the tab bar
        Saved,      ///< The tabs without unsaved work and without a running job
        All
    };

    /// The set has a tab to close, and tabs may be closed now
    bool canCloseTabs(TabSet set, const PDFAppTab* tab) const;

    /// Closes the tabs of the set (\p tab: the tab of the request, nullptr for Saved and All) in the flow of the
    /// window as the quit does, only for these tabs: their tools are asked first, then their running operations, then
    /// one question lists all their documents with unsaved changes (Close Without Saving, Cancel, Save All). Nothing is
    /// closed before the last answer: Cancel, or a failed or canceled save, keeps every tab (a tool, which answered
    /// its question by closing, closes - owner 2026-11-24, as in the quit). Others makes \p tab the current one; a
    /// closed current tab gives its place to its neighbor. Done = closed in this call, Pending = a question is open or
    /// Save All runs, Refused = nothing is closed.
    PDFAppLeaveResult requestCloseTabs(TabSet set, PDFAppTab* tab);

    /// Opens the last closed tab of this window again (the command Reopen closed tab, at most MAXIMUM_CLOSED_TABS, in
    /// memory only): a document with a file at its page and its place in the tab bar, the Help tab with its topic.
    /// Repeated use goes back one by one. A file, which is open already, is only activated; a file, which cannot be
    /// opened, is reported as at every opening and is not offered again. A document without a file, a tool and the
    /// close of the window are not remembered. Code of the application runs (the window may be deleted).
    void reopenClosedTab();

    /// reopenClosedTab has a tab to open
    bool hasClosedTab() const { return !m_closedTabs.empty(); }

    /// Shows the folder of the file of the tab in the file manager of the system (nothing without a file)
    void showTabInFolder(PDFAppTab* tab);

    /// The dialog Save as workspace (941:136915) of the open documents of the window
    void showSaveWorkspaceDialog();

    /// A message for a moment in the status bar of the current tab (the view of a document, the own tab of a tool):
    /// the notice of an action, which has closed a tab (an own tab of a tool closed by its answer after a canceled
    /// quit, owner 2026-11-24). Nothing for a tab without a status bar (Home). No signal.
    void showTransientMessage(const QString& text);

    /// The leave flow of the window (A0, RR3-H2: one per window, its child): the quit, the question of the end of
    /// the session (PDFAppSessionEnd)
    PDFAppLeaveFlow* getLeaveFlow();

    /// The leave flow of the window, nullptr before its first use
    PDFAppLeaveFlow* findLeaveFlow() const { return m_leaveFlow.data(); }

    /// Tab of the document id (step 3); nullptr if there is none (the own tab of a tool
    /// is found by findToolTab)
    PDFAppTab* findDocumentTab(const QString& id) const;

    /// Own tab of a tool (plan of step 2 of phase 2, 4.1, R13): a new tab after the current
    /// one with the route /tool/{toolId}/{a new instance id}, which is shown in it and
    /// made current in this call (within a navigation the route is shown after it). The tab
    /// takes \p inputList over (setParent in this one synchronous call; nullptr = an empty
    /// list, the empty state 378:1657). The navigation may run code of the application.
    /// \returns the tab; nullptr for a tool without its own tab or its GUI, or too many tabs:
    /// \p inputList then stays with the caller. A tool with one instance (findSingleToolTab,
    /// Manage Certificates), whose tab exists, gets that tab made current and returned;
    /// \p inputList stays with the caller then too.
    PDFAppToolTab* createToolTab(const QString& toolId, PDFAppToolInputList* inputList);

    /// Adds an own tab of a tool of the instance (the route /tool/{toolId}/{instanceId} of
    /// the history or of a link, which has no tab: the empty state 378:1657) after the
    /// current tab, not shown, no route yet. \returns nullptr as createToolTab.
    PDFAppToolTab* addToolTab(const QString& toolId, const QString& instanceId, PDFAppToolInputList* inputList);

    /// createToolTab with the snapshot of the document of \p documentTab as the first input
    /// (R11: a document, which is not read yet, is not added); a tool with its own tab asked
    /// for over a document (the panel Tools, Then continue with, /document/{id}/tool/{toolId})
    PDFAppToolTab* createToolTabForDocument(const QString& toolId, PDFAppDocumentTab* documentTab);

    /// Own tab of the instance of a tool, nullptr if there is none
    PDFAppToolTab* findToolTab(const QString& instanceId) const;

    /// The own tab of a tool with one instance in a window (PDFDocumentToolGUI::isSingleOwnTab,
    /// Manage Certificates), nullptr = none or the tool may have more tabs
    PDFAppToolTab* findSingleToolTab(const QString& toolId) const;

    /// Own tabs of tools of the window in the order of the tab bar
    QList<PDFAppToolTab*> getToolTabs() const;

    /// The own tab of a tool, whose result needs no decision (Blank PDF, 4.6), is replaced
    /// by a document tab at the same index, which reads the document from the memory
    /// \p bytes and behaves as a copy titled \p title (no file, Save As "<title>.pdf", not
    /// recorded in Recent, unsaved); the new tab becomes current, the tool tab is removed
    /// from the tab bar and deleted later (it may be the sender). Nothing asks: the tool
    /// has accepted its result. \returns the new tab, nullptr (the tool tab stays) when
    /// \p tab is not a tab of this window.
    PDFAppDocumentTab* replaceToolTab(PDFAppToolTab* tab, QByteArray bytes, const QString& title);

    /// Document tabs of the window in the order of the tab bar
    QList<PDFAppDocumentTab*> getDocumentTabs() const;

    /// Updates the enabled / checked state of the actions of the commands of the
    /// documents from the current tab (Document and Canvas scope)
    void updateCommandStates();

    /// Updates the title and the icon of the tab in the tab bar and the window title
    void updateTab(PDFAppTab* tab);

    /// Action of the command (nullptr for an unknown command)
    QAction* getCommandAction(const QString& commandId) const;

    /// Ctrl+K: the global search of the current tab, or of the Home tab
    void focusSearch();

    /// F1: the topic of the user manual of the page of the current tab (the default
    /// topic without a page) in the Help tab, the current tab stays as it is. A page
    /// showing its topic stays with its anchor and its scroll position. The navigation
    /// may delete the window.
    void showHelp();

    /// Maximizes or restores the window
    void toggleMaximized();

    /// Full screen of a document (F11, step 3): the top bar is hidden and the window
    /// covers the screen; false shows the top bar and restores the previous state
    /// of the window (normal or maximized)
    void setFullScreenMode(bool isFullScreen);
    bool isFullScreenMode() const { return m_isFullScreenMode; }

    /// Files of the command line and of other processes waiting for the opening
    /// of documents (step 3) and the errors of the command lines of other processes
    const QStringList& getRequestedFiles() const { return m_requestedFiles; }
    const QStringList& getForwardedErrors() const { return m_forwardedErrors; }

    /// Processes a request of another process (the slot of PDFAppContext::openRequested)
    void handleOpenRequest(const pdf::PDFAppInstanceRequest& request);

    /// Opens the documents (absolute paths; \p page from 1, 0 = the last page of
    /// Recent): the command line, other processes, the pages Home / Open / Recent
    /// and the files dropped onto the window. Each existing file is recorded in
    /// Recent (PDFRecentRepository::recordOpened) and its thumbnail is requested.
    /// The files are kept in getRequestedFiles (bounded) for the tests.
    void openDocuments(const QStringList& files, int page);

    /// Opens the documents of the requests (a page per file - workspaces): a file,
    /// which is open in the window already, activates its tab (and goes to the
    /// page, if the request has one), any other file gets a new document tab after
    /// the current tab (an empty tab New tab is replaced by it), which reads the
    /// file in a worker thread. The page: the page of the request (--page), else the
    /// last page of the file in Recent, else the page stored in the workspace or the
    /// session (PDFAppOpenRequest::fallbackPage); a page out of range is ignored. A
    /// document of a session leaves it, when its tab shows it (PDFAppSessionRecorder).
    /// The files, which cannot be opened (missing, not a PDF, damaged), are listed in the
    /// dialog open-failed (1028:24297). While a modal dialog is open, the requests wait
    /// and are opened, when it closes.
    void openDocuments(const std::vector<PDFAppOpenRequest>& requests);

    /// Opens the files chosen or dropped while the current page is shown: the first one
    /// goes to the tool of the page (PDFAppPage::getOpenFilesToolId)
    void openDocumentsOfPage(const QStringList& files);

    /// Opens an assembly file of Manage Pages (plan of step 3b of phase 2, 4.6, RB3 e): a double
    /// click on the file, the command line, the Open dialog and a drop come through
    /// openDocuments, which hands every file of the suffix .pdfasm
    /// (PDFAppAssemblyLoader::isAssemblyFile) here. The own tab of pages.manage (createToolTab),
    /// its GUI loads the file (PDFAppAssemblyLoader), the file is recorded in the recent
    /// assemblies. A file open in a tab already (PDFAppManageToolGUI::findAssemblyTab: also while
    /// it loads) activates that tab, of this window or another one. Code of the application
    /// runs: the window may be deleted meanwhile (the caller guards it).
    /// \param filePath The assembly file (absolute)
    /// \param errorText Translated reason, when it is not opened (empty = the default reason of the caller)
    /// \returns true, when the file is opened (or its open has started)
    bool openAssembly(const QString& filePath, QString* errorText);

    /// Requests waiting for the closing of a modal dialog
    size_t getPendingRequestCount() const { return m_pendingRequests.size(); }

    /// Lists the failures in the dialog open-failed (the failures of the files read
    /// in the workers are joined into one dialog; a dialog, which is open, is
    /// followed by the next one, when it closes)
    void reportOpenFailures(const std::vector<PDFAppOpenFailure>& failures);

    /// The dialog open-failed, which is shown (nullptr if none)
    PDFAppOpenFailedDialog* getOpenFailedDialog() const;

    /// Edit a Copy: a new document tab after the tab of the document with a copy
    /// of its current version (no file, modified). \returns the tab, nullptr if
    /// the document is not shown or there are too many tabs.
    PDFAppDocumentTab* openDocumentCopy(const PDFAppDocument* source);

    /// Index of a new tab after the tab of \p source (after the current tab, when
    /// \p source is not shown in this window)
    int getTabIndexAfter(const PDFAppDocument* source) const;

    /// Index of a new tab after \p tab (the own tab of a tool, plan of step 2 of phase 2,
    /// 4.5), after the current tab, when \p tab is null or not a tab of this window
    int getTabIndexAfter(const PDFAppTab* tab) const;

    /// A PDF attachment (O18): a new document tab after the tab of \p source (the
    /// current tab, when \p source is not shown in this window), which reads the
    /// document from the memory \p bytes (no temporary file) and behaves as a copy
    /// titled \p title (no file, Save As, not recorded in Recent).
    /// \returns the tab, nullptr when there are too many tabs.
    PDFAppDocumentTab* openDocumentFromMemory(QByteArray bytes, const QString& title, const QString& originFilePath, const PDFAppDocument* source = nullptr);

    /// The same at the index \p index of the tab bar (after the own tab of a tool, 4.5)
    PDFAppDocumentTab* openDocumentFromMemoryAt(QByteArray bytes, const QString& title, const QString& originFilePath, int index);

    /// The session of the window (Continue of Home, Restore last session of Open and
    /// Recent): the files of the document tabs with their pages, stored continuously
    PDFAppSessionRecorder* getSessionRecorder() const;

    /// Stores the geometry of the visible window (PDFAppWindowGeometry, the state
    /// setting window.geometry): its normal geometry, maximized (also below the
    /// full screen and the minimized state) and its screen. Called, when the
    /// closing of the window is accepted and when the application quits; the last
    /// window closed in any process wins.
    void storeGeometry();

    /// The main window of the process, which was active last (O29; the end of the
    /// session of the system stores its state - PDFAppSessionEnd), nullptr if none
    static PDFAppMainWindow* getLastActiveMainWindow();

    /// Command Open… (Ctrl+O): the native dialog of the system for PDF files in the
    /// folder (empty = the default folder of the system); the chosen files are
    /// opened (openDocuments). The call returns at once (A0: no nested event loop), the
    /// files come later; a second request while the dialog is shown does nothing, a
    /// window deleted meanwhile gets nothing.
    void browseDocuments(const QString& folder = QString());

    /// A dialog of browseDocuments is shown
    bool isBrowsingDocuments() const { return m_isBrowsingDocuments; }

    /// Documents open in the window, in the order of their tabs (Save as workspace
    /// 941:136915)
    std::vector<PDFAppOpenDocument> getOpenDocuments() const;

Q_SIGNALS:
    /// The window has started to close (the server of the instance is suspended)
    void closing();

protected:
    virtual bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    virtual void changeEvent(QEvent* event) override;
    virtual void closeEvent(QCloseEvent* event) override;
    virtual void moveEvent(QMoveEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual bool event(QEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

    /// Drag and drop of PDF files onto the window (PDFAppFileDrop): local files
    /// only, a PDF by its extension or content, folders and other files refused.
    /// Annotations dragged over a tab of the tab bar switch to the tab after a
    /// short delay (the drop goes to the canvas of the tab, note 1030:161012).
    virtual void dragEnterEvent(QDragEnterEvent* event) override;
    virtual void dragMoveEvent(QDragMoveEvent* event) override;
    virtual void dragLeaveEvent(QDragLeaveEvent* event) override;
    virtual void dropEvent(QDropEvent* event) override;

    /// Asked, when the window is being closed (A0: the flow of the window, its questions shown without an event
    /// loop): the tools with unsaved work in the tabs of the documents, the own tabs of the
    /// tools, the end of the leave of the pages, the open editors, then the documents with unsaved changes listed in
    /// pdf4qt-quit-unsaved 955:145378: Quit Without Saving quits, Save All saves the documents one by one by package E
    /// and quits, when all of them are saved (a failed or canceled save keeps the window open), Cancel keeps the
    /// window. Done = the window quits now; Refused = the user has canceled the quitting; Pending = a question is
    /// open or Save All runs: the window closes itself after the last answer / save (close), or stays.
    virtual PDFAppLeaveResult requestQuit();

public:
    /// The window quits (or the system session ends): every page records, what it must record while its tab
    /// is whole (PDFAppPage::prepareClose - the use of an interactive tool). Nothing is asked or emitted.
    void prepareTabsClose();

    /// A question of a tool waits for the answer of the user in a tab of the window (PDFAppPage::isQuestionOpen,
    /// the question of the close of an own tab of a tool): an assistant changes no tab meanwhile (RESCCODE L6)
    bool isToolQuestionOpen() const;

private:
    /// The tab closes now (every question answered, still whole): its page (and the tool of an own tab) record
    /// what they must (prepareTabsClose)
    void prepareTabClose(PDFAppTab* tab);

    /// The tab leaves the lists, the tab bar and the stack of the window (before it is retired, step A); the focus
    /// left in it goes to the new current tab. Code of the window and of the tabs runs (the window may be deleted).
    void detachTab(PDFAppTab* tab);

    PDFAppTab* addTab(PDFAppTab* tab, int index);

    /// Tooltip of the tab: its name, a document with a file has its path on the second line
    static QString getTabToolTip(const PDFAppTab* tab);

    /// The tabs of the set in the order of the tab bar
    QList<PDFAppTab*> getTabsToClose(TabSet set, const PDFAppTab* tab) const;

    /// The tabs, which the flow of the window closes (the quit: every tab)
    QList<PDFAppTab*> getLeavingTabs() const;

    /// Closes the tabs of requestCloseTabs, every question has been answered (the window may be deleted)
    void closeLeavingTabs();

    /// The tab is being closed (still whole and in the tab bar): Reopen Closed Tab remembers it
    void rememberClosedTab(const PDFAppTab* tab);
    void updateReopenCommand();
    void createCommands();
    void updateActionIcons();

    /// Reads the shortcuts of the user and sets them to the actions (applyShortcuts)
    void updateShortcuts();

    /// Sets the active shortcuts (PDFAppCommandRegistry::getActiveShortcuts) without the fixed keys of the open tool
    /// of the current tab (PDFAppTab::getToolShortcuts) to the actions
    void applyShortcuts();
    void updateWindowFilter();

    /// Buttons back / forward of the mouse: a press navigates, the release and
    /// the double click are taken too. \returns true, if the event is taken.
    bool handleNavigationButton(QEvent* event);
    void updateWindowState();
    void updateWindowTitle();

    /// Remembers the geometry of the visible window in the normal state
    void updateNormalGeometry();

    /// The normal geometry of the window (also of a maximized, full screen or
    /// minimized one): the remembered one, unless the system has moved the window
    /// to another screen meanwhile
    QRect getRememberedNormalGeometry() const;

    /// The geometry of a new window: the first window of the process takes the
    /// stored geometry (window.geometry) placed on the screens (maximized as it
    /// was), another window is cascaded from a visible main window of the process,
    /// else the default (getInitialGeometry). Set before the window is shown.
    void applyInitialGeometry();

    /// A visible main window of the process other than this one (the active first)
    const PDFAppMainWindow* findOtherWindow() const;


    /// Message box of the window, which does not block the caller
    void showMessage(int badge, const QString& title, const QString& text, const QString& details);

    /// The drop zones of the pages show, that files are dragged over the window
    void setFileDragActive(bool isActive);

    /// Annotations dragged over a tab, which is not current: the tab becomes
    /// current, when the pointer rests on it (SH_TabBar_ChangeCurrentDelay)
    bool updateDragTabSwitch(const QMimeData* mimeData, const QPoint& windowPosition);
    void stopDragTabSwitch();
    void onDragTabSwitchTimeout();

    /// Files and errors of the own command line (after the window is shown)
    void processCommandLine();

    /// Opens one document of openDocuments (an error is appended to \p failures);
    /// \p replacedTab is an empty New tab, which the first new document replaces
    void openDocument(const PDFAppOpenRequest& request, std::vector<PDFAppOpenFailure>* failures, QPointer<PDFAppTab>* replacedTab);

    /// The requests waiting for a modal dialog are opened (or wait for the next one)
    void processPendingRequests();
    void watchModalWidget(QWidget* widget);

    /// PDFLifetimeNotifier::aboutToBeDeleted of the watched modal dialog (retired, or deleted without retire)
    void onWatchedModalDestroyed();

    void showOpenFailures();
    void onOpenFailedDialogFinished();
    void onDocumentLoadFailed(const QString& filePath, const QString& errorMessage);

    /// The tab of a failed document, whose flow runs (a question of a navigation or a lock is open), closes after the
    /// end of the flow (M2 of the review of A0): the end is noted, the tabs close from the event loop
    void onFailedTabFlowFinished();
    void closeFailedTabs();

    /// The failed \p tab is leaving: it is remembered and closes after the end of its flow (once connected, also
    /// for a flow started after the failure, before the queued close - RA-L2)
    void closeFailedTabAfterFlow(PDFAppDocumentTab* tab);

    void onEditCopyRequested();
    void onLockClicked(int index);

    /// The leave of the tool of a tab, over which a project of Recognize Text is opened, has ended: a refused one
    /// drops the project (PDFAppOcrProjectPart::requestFile)
    void onOcrProjectLeaveFinished(bool isDone);

    void connectDocumentTab(PDFAppDocumentTab* tab);

    /// The steps of the flow of the quit and of the close of more tabs (PDFAppLeaveFlow::getStep), in their order
    enum class QuitStep
    {
        ToolPages,      ///< The pages of the tools in the tabs of the documents (the queue of the flow)
        ToolTabs,       ///< The own tabs of the tools (the queue of the flow)
        Running,        ///< The running operations of the documents, each asked about (the queue of the flow)
        FinishPages,    ///< The end of the leave of the accepted pages
        Unsaved,        ///< quit-unsaved is open (the close of more tabs: its texts of the close)
        Saving          ///< Save All runs
    };

    /// The value of the flow (PDFAppLeaveFlow::getValue) after Save All: the steps run again for the work, which the user has
    /// made, while the documents were saved - the window works on meanwhile; what has been answered is not asked again
    static constexpr qint64 QUIT_VALUE_SAVED = 1;

    /// The pages of the tools in the leaving documents, which have something to ask about
    std::vector<QPointer<QObject>> getLeavingToolPages() const;

    /// Save All of the running flow has saved the documents (QUIT_VALUE_SAVED)
    bool isQuitSaved() const;

    /// The steps of the quit (or of the close of more tabs: only its tabs) from \p from on (Done: the flow has ended,
    /// the window may quit, the tabs may close; Pending: a question is open or Save All runs; Refused: the flow has
    /// ended, everything stays)
    PDFAppLeaveResult continueQuit(QuitStep from);

    /// The flow of the quit (of the close of more tabs) runs in \p step
    bool isQuitStep(QuitStep step) const;

    /// The quit after a later answer: Done closes the window (close with the quit confirmed), or the tabs of
    /// requestCloseTabs
    void completeQuit(PDFAppLeaveResult result);
    void onQuitStepFinished(pdf::PDFAppLeaveResult result);
    void onCloseRunningChosen(pdf::PDFAppDocumentChoice choice);
    void onQuitUnsavedChosen(pdf::PDFAppDocumentChoice choice);
    void onLeaveFlowFinished(bool isDone);

    /// The quit has been canceled: the held requests are opened, the server listens again
    void resumeAfterQuit();

    /// The files of browseDocuments (empty = canceled)
    void onBrowseDocumentsChosen(const QStringList& files);

    /// Save All of quit-unsaved: the next document is saved, the window closes after the last one
    void saveNextForQuit();
    void onQuitSaveFinished(bool isSaved);

    /// The application quits without the closing of the window: the geometry of
    /// the active main window wins (the other visible windows store theirs only,
    /// when no main window of the process is active)
    void onAboutToQuit();
    void onCurrentTabChanged(int index);
    void onTabCloseRequested(int index);
    void onTabMenuRequested(int index, const QPoint& globalPosition, bool isKeyboard);

    /// The menu of the free area of the bar asked for by a non-client message of Windows
    void onCaptionMenuRequested(const QPoint& globalPosition);
    /// A tab deleted without retire (with its parent, the stack): only its id is used, the tab is not whole any more
    void forgetDeletedTab(QObject* object);

    /// PDFLifetimeNotifier::aboutToBeDeleted of a tab: a tab retired by somebody else leaves the window at once; the
    /// emission of the notifier's destructor (a tab deleted without retire) forgets the tab (forgetDeletedTab)
    void onTabAboutToBeDeleted(QObject* object);
    void synchronizeCurrentTab();
    void onNewTabRequested();
    void onMaximizeRestoreRequested();
    void onMinimizeRequested();
    void onCloseRequested();
    void onMoveRequested();
    void onCommandTriggered();
    void onDatabaseChanged(const QString& topic, const QString& key);
    void onEverythingChanged();
    void onOpenRequested(const pdf::PDFAppInstanceRequest& request);
    void onPageTitleChanged();
    void onTabCommandStatesChanged();
    void onToolTabStateChanged();

    QPointer<PDFAppContext> m_context;
    QPointer<PDFAppTopBar> m_topBar;
    QPointer<QStackedWidget> m_stack;
    bool m_isFileDragActive = false;
    QPointer<QTimer> m_dragTabTimer;    ///< Switches to the tab under the dragged annotations
    int m_dragTabIndex = -1;            ///< Tab under the dragged annotations (-1 = none)
    QPointer<PDFAppNavigator> m_navigator;
    QPointer<PDFAppWindowFrame> m_frame;
    QPointer<PDFAppSessionRecorder> m_sessionRecorder;
    QPointer<QWindow> m_filteredWindow;
    QPointer<PDFAppWorkspaceTab> m_homeTab;
    QList<QPointer<PDFAppTab>> m_tabs;
    std::map<QObject*, quint64> m_tabIds;
    std::map<QString, QPointer<QAction>> m_actions;
    std::map<QString, QList<QKeySequence>> m_activeShortcuts;   ///< The keys of the commands (updateShortcuts)
    QList<QKeySequence> m_toolShortcuts;                        ///< The fixed keys, which the actions have given up (applyShortcuts)
    QStringList m_requestedFiles;
    QStringList m_forwardedErrors;
    bool m_isClosing = false;
    bool m_isBrowsingDocuments = false;
    std::vector<PDFAppOpenRequest> m_pendingRequests;
    QPointer<QWidget> m_watchedModal;
    QMetaObject::Connection m_watchedModalEndConnection;    ///< aboutToBeDeleted of the notifier of m_watchedModal
    std::vector<PDFAppOpenFailure> m_pendingFailures;
    QPointer<QTimer> m_failureTimer;
    QPointer<PDFAppOpenFailedDialog> m_openFailedDialog;
    QString m_lastOpenedTitle;
    bool m_isQuitConfirmed = false;
    bool m_isQuitFlowActive = false;    ///< closeEvent has started the flow of the quit: its end without the quit resumes the server
    QPointer<PDFAppLeaveFlow> m_leaveFlow;  ///< Owned (a child of the window)
    std::vector<QPointer<PDFAppDocumentTab>> m_quitSaveQueue;
    QPointer<PDFAppDocumentTab> m_quitSavingTab;

    /// A closed tab (reopenClosedTab)
    struct ClosedTab
    {
        QString filePath;       ///< The file of a document, empty = the Help tab
        int page = 0;           ///< Its page from 1 (0 = unknown)
        PDFAppRoute helpRoute;  ///< The topic of the Help tab
        int index = 0;          ///< Place in the tab bar
    };

    QPointer<PDFAppTabMenu> m_tabMenu;
    QPointer<PDFAppSaveWorkspaceDialog> m_workspaceDialog;
    std::vector<ClosedTab> m_closedTabs;    ///< The last one closed is the last
    std::vector<QPointer<PDFAppTab>> m_leavingTabs; ///< The tabs of requestCloseTabs, until they are closed or stay
    QPointer<PDFAppTab> m_tabAfterClose;    ///< The current tab after requestCloseTabs, nullptr = the neighbor
    bool m_isClosingTabs = false;           ///< The flow of the window belongs to requestCloseTabs
    std::vector<QPointer<PDFAppDocumentTab>> m_failedTabs;  ///< Tabs of failed documents, which close after their flow
    bool m_isFullScreenMode = false;
    Qt::WindowStates m_windowStateBeforeFullScreen = Qt::WindowNoState;

    /// The geometry of the window in the normal state (the last one seen, else the
    /// initial geometry): QWidget::normalGeometry of a window created maximized is
    /// off by the frame of the maximized window on Windows (Qt subtracts the frame
    /// margins of the maximized state from the normal placement)
    QRect m_normalGeometry;
};

}   // namespace pdf

#endif // PDFAPPMAINWINDOW_H
