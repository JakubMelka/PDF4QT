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

#ifndef PDFAPPTOOLGUI_OCR_H
#define PDFAPPTOOLGUI_OCR_H

#include "pdfappdocumentview.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpanel.h"
#include "pdfappocrproject.h"
#include "pdfappocrtoolbar.h"
#include "pdfdocumenttoolgui.h"
#include "pdfdocumenttoolshell.h"

#include <QPointer>
#include <QStringList>

class QKeyEvent;
class QSpinBox;
class QToolButton;

namespace pdf
{

class PDFMessageBox;
class PDFAppOcrPageSelection;
class PDFAppOcrUndoTarget;
class PDFAppOcrWorkspace;
class PDFAppToolUndoTarget;

/// THE PAGE OF RECOGNIZE TEXT (convert.ocr) in the shell of the tools: the frame convert-ocr. The
/// GUI is thin - it creates the workspace (PDFAppOcrWorkspace, what the parts share) and the
/// parts of the zones, and answers the hooks of the shell from the state of the workspace.
///
/// THE PARTS (each a class in files of its own; a later stage edits the files of ITS part and
/// registers what it adds to a shared place by PDFAppOcrContributions):
///   toolbar actions   PDFAppOcrToolbarPart    pdfappocrtoolbar.*
///   left panel        PDFAppOcrPageListPart   pdfappocrpagelist.*
///   right panel       PDFAppOcrPanelPart      pdfappocrpanel.*
///   canvas            PDFAppOcrCanvasPart     pdfappocrcanvas.*   (with the arbiter of the modes)
/// The workspace is a child of the GUI; the parts are widgets of the shell's places and hold the
/// workspace by QPointer.
///
/// THE REGISTRATION (registerOcrTools; called by PDFAppBuiltinTools::registerAll as every other
/// tool since stage O7 - no setting has a part in it): the core tool PDFDocumentToolOcr and the
/// factory of this GUI, and the two other tools of the recognition with their pages. It also
/// declares what is built, ONCE PER PROCESS (per generation of the registry of the contributions):
/// the features (PDFAppOcrFeatures) and the contributions (PDFAppOcrContributions) of every part's
/// registerPart(), called from ONE list in the .cpp - append-only, one line per package (a new
/// part of a later stage adds its line at the end). Only a test unregisters: registered again, the
/// tool is new, not the parts. Unregistered, an open tool lives on until it is closed; a new
/// entry of its route finds no page.
///
/// THE TOOL CONTRIBUTIONS (PDFAppOcrToolContribution): when the canvas page is created - the last
/// part the shell creates, after the right panel - every tool contribution attaches its per-tool
/// objects (modes, hit providers, the content of Review and Find) to this tool, once
/// (PDFAppOcrToolParts); a right panel built again later gets attachPanel.
///
/// THE CONFIRM BUTTON changes by the phase (PDFAppOcrPhaseTexts::getConfirmButton over
/// PDFAppOcrWorkspace::getConfirmFacts): "Recognize N Pages" is NOT a run of the shell -
/// confirmWithoutRun starts PDFOCRRun and returns true; "Apply to PDF" (and the removal of the
/// text layer, PDFAppOcrWorkspace::requestRemoval) is the shell's own run of PDFDocumentToolOcr
/// with ONE plan of the workspace (prepareEnvironment gives the run its own instance of the tool
/// with PDFAppOcrWorkspace::prepareApply; onRunStateChanged(true) sets the phase Applying,
/// onRunRefused forgets the plan, the shell back in Editing ends it - PDFAppOcrWorkspace::
/// finishApply). A refused start says its reason as a transient message of the host.
///
/// THE STOP (owner 2026-12-16): while a recognition is prepared, runs or stops, the tool has work
/// of its own (isOwnRunActive): the shell shows its own Stop button with the count ("Stop (5/45)",
/// getStopText; "Stopping…" disabled), hides the confirm button and Cancel, and its Stop and Esc
/// call stopOwnRun (PDFAppOcrWorkspace::stopRecognition). The Stop of the write is the shell's Stop
/// of its run, with the count of the plan.
///
/// AFTER A WRITE the tool stays open (isKeptAfterResult): Keep in this tab and Overwrite make the
/// written document the applied revision, Save as a copy and Discard result keep the results as
/// they were. A document that declares a conformance (PDF/A) is written only as a copy (owner
/// 2026-12-17, frame convert-ocr-apply-done-pdfa: fillResultInput - Keep and Overwrite are not
/// offered, the amber warning says why). While the shell's result dialog of a write is open, the
/// panel shows "What will be written" (PDFAppOcrPanelPart::setApplySummaryShown).
///
/// LEAVING (decided by the owner 2026-12-16 / 2026-12-19; the one rule is PDFOCRDocumentState): while
/// a recognition is prepared or runs and while work is unsaved (PDFOCRDocumentState::hasUnsavedWork:
/// neither in a project file nor whole in the document), hasUnsavedWork is true, also while the text
/// layer is written and while the result of the write is decided (a leave stops the write and asks
/// about the results; a write of saved results is asked about by the shell); a save of the document
/// does not write the results (isWorkOnlyInTool); while results are not applied isDocumentReloadDeferred is true and
/// refusesOutsideChanges refuses a change by an assistant. The close question is the frame
/// convert-ocr-close-unsaved; its choice "Save Project…" (feature ProjectMenu, stage O4) is offered
/// only when PDFAppOcrProjectPart::getLeaveSaveGuard allows it (otherwise the text says why):
/// applyCloseQuestionAction starts the save of the leave of PROJECT and returns false, askIncompleteClose
/// returns its "saving" dialog (the shell waits for it), leaveSaveFinished(Saved) closes the tool by
/// closeAfterQuestion - unless the work was changed while the file was written; Canceled / Failed keep the
/// tool and say why. A recognition without a result yet asks its own question (no frame: what stops, what
/// is lost): Keep Recognizing keeps the tool and the run, Stop and Leave stops it and leaves. Saving the
/// document loses nothing of the tool: no save question.
///
/// STAGE O4 (the wave REGIONS, PAGESET, OUTPUT, EXPORT, PROJECT): registerParts registers the parts,
/// registerStageO4 builds the buttons Regions, Project and Export. A write kept as a copy is written work:
/// the GUI tells the workspace the CopySaved decision of the result dialog (PDFAppOcrWorkspace::noteCopySaved).
/// The status bar adds the status of a selected region and of the project (frames 24, 104, 108) and the
/// status of the regions without text of the tab Review (frame 62).
///
/// THE STATUS BAR: the hint of an active mode of the canvas first, then the hint of the open View
/// panel (PDFAppOcrViewMenu::getStatusHint), then the text of the page selection
/// (PDFAppOcrPageSelection::getStatusText), then the texts of the review (getReviewStatusText:
/// the popup at a word - frame 65, the tab Find - "Ctrl+F · " and the text of the part (83), the
/// rerun while it runs or its card is shown (79), the tab Review - review complete (82), the field
/// Text focused (60), a corrected current word with its Undo (64), a current word (63), the tab
/// (59)), then the text of the phase. A run of pages, a write and its stop say the text of the
/// phase before the texts of the review (frames 50, 51). The zoom item is the
/// canvas's (getOwnTabZoomText); the zoom commands of the application go to the canvas while it is
/// shown (getDocumentCommandState, handleDocumentCommand).
///
/// THE CANVAS: while the feature CanvasImages is not built (stage O2), the page has no canvas of
/// its own - the view of the tab shows the page, the current page of the workspace and of the
/// view follow each other, and the status items are the view's. ONE meaning of the current page:
/// the page the user chose - the tool starts from the page the view displays for the user
/// (PDFAppDocumentView::getDisplayedPageIndex), keeps its page while the view shows it (a row of
/// two pages, the last pages of a document, which cannot scroll to the top) and otherwise follows
/// the page the view displays. With the feature the canvas is PDFAppOcrCanvasPart and the status
/// items are the tool's ("Page 3 of 48"). While a mode of the canvas is active, the message of
/// the status bar is its hint with its Esc (PDFAppOcrCanvasMode::getHint); its start and its end
/// (PDFAppOcrCanvasArbiter::activeModeChanged) update the status bar.
///
/// THE REVIEW (stage O3): the parts of the wave are registered by the list of registerParts (the
/// rerun, the tab Review, the words on the canvas, the tab Find) and the features ReviewTab, FindTab
/// and OnlyReviewedWords are built by registerPart. The GUI connects them:
///   - Undo and Redo act on the history of the session (getOwnUndoTarget: PDFAppOcrUndoTarget over
///     PDFOCRReviewEdits::undo / redo, a refusal shown);
///   - "More in Panel" of the popup at a word shows the tab Review (the cursor holds the word);
///     Find of the application (Ctrl+F) shows the tab Find with its field focused;
///   - after a run with the policy Compare the corrected pages are compared one by one
///     (PDFAppOcrRerunPart::startCompare, from the event loop); a running rerun of the review is
///     the work of the tool too - its Stop is the Stop of the tool (PDFAppOcrWorkspace::stopRecognition);
///   - the callout of frame 110 ("Text layer from PDF4QT loaded") in the review slot while results
///     read back from the own text layer are there.
///
/// THE PAGE COMMANDS (owner's try-out T1): First / Last / Next / Previous page and Go to page act on
/// the current page of the tool while its canvas is shown (getDocumentCommandState: a command at its
/// end is Disabled). Their keys (Home, End, PgDown, PgUp by the shortcuts of the application) are
/// actions of the canvas view with the context Qt::WidgetShortcut - a key typed into a text field
/// (the word field of the popup, Find, a spin box) stays the field's. Go to page asks the number
/// by a dialog of the tool (no frame; the Go to panel of the document is hidden while the tool is
/// open).
///
/// THE RIGHT PANEL starts RIGHT_PANEL_START_WIDTH wide (owner's try-out T3; its minimum stays the
/// shell's).
///
/// retire(): the workspace is shut down (its jobs go back to the runtime at once, nothing
/// waits, nothing is emitted).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolGUIOcr : public PDFDocumentToolGUI
{
    Q_OBJECT

private:
    using BaseClass = PDFDocumentToolGUI;

public:
    explicit PDFAppToolGUIOcr(QObject* parent = nullptr);
    virtual ~PDFAppToolGUIOcr() override;

    /// Registers or unregisters the tool with its page (see the class). Called again with the
    /// same value it does nothing.
    static void registerOcrTools(bool isRegistered);
    static bool isOcrToolRegistered();

    /// The features of the page this class builds in stage O2 (Recognition, ApplyToPdf) and the
    /// block of the removal of the text layer (the one list of the parts calls it)
    static void registerPart();

    /// The features of stage O4 (the buttons Regions, Project and Export; the one list of the parts calls it)
    static void registerStageO4();

    /// The texts of the question of a leave while a recognition runs without a result (no frame)
    static QString getRecognitionLeaveTitle();
    static QString getRecognitionLeaveText();

    /// "Uncheck Page N and Retry" (frame 94) when no other page has a result that can be written: the
    /// transient message instead of the write (no frame)
    static QString getRetryNothingLeftText(PDFInteger pageIndex);

    /// Remove Text Layer confirmed on a document, which does not allow changes: the shell asks for the owner
    /// password, the request is not kept - the transient message (no frame)
    static QString getRemovalAfterUnlockText();

    /// The texts of a write into a document, which declares a conformance (frame 93)
    static QString getConformanceTitle(const QStringList& declarations);
    static QString getConformanceText();
    static QString getConformanceStatusText(const QStringList& declarations);

    /// The width the right panel of this tool starts with (owner's try-out T3: 320 × 1.3)
    static constexpr int RIGHT_PANEL_START_WIDTH = 416;

    /// The status texts of the review (frames 59, 60, 63, 64, 65, 82, 83; see the class)
    static QString getReviewTabStatusText();
    static QString getReviewKeyboardStatusText();
    static QString getWordSelectedStatusText(const QString& wordText, const QString& confidenceText);
    static QString getCorrectedStatusText(const QString& originalText);
    static QString getPopupStatusText();
    static QString getReviewFinishedStatusText(qint64 reviewedWords);

    /// \param findShortcut The key of Find the user has set, empty = none (the text of the part alone)
    static QString getFindStatusText(const QString& findShortcut, const QString& partText);

    /// The callout of frame 110
    static QString getLoadedLayerTitle();
    static QString getLoadedLayerText(int pages);

    /// The question of Go to page (no frame)
    static QString getGoToPageTitle();
    static QString getGoToPageText(PDFInteger pageCount);

    /// The commands of the application of the pages, which the tool takes (T1)
    static QStringList getPageCommands();

    /// The undo target of the tool (nullptr before the shell asked for it)
    PDFAppToolUndoTarget* getUndoTarget() const;

    /// The callout of frame 110 in the review slot (nullptr = not shown)
    QWidget* getLoadedLayerCallout() const;

    /// The question of Go to page while it is open
    PDFMessageBox* getGoToPageQuestion() const { return m_goToPageQuestion.data(); }

    /// The page commands answered now: the target page of the command (-1 = none or the same page)
    PDFInteger getPageCommandTarget(const QString& commandId) const;

    /// Opens the question of Go to page (raised when open); nullptr when the canvas is not shown
    PDFMessageBox* openGoToPage();

    PDFAppOcrWorkspace* getWorkspace() const { return m_workspace; }
    PDFAppOcrToolbarPart* getToolbarPart() const { return m_toolbarPart.data(); }
    PDFAppOcrPageListPart* getPageListPart() const { return m_pageListPart.data(); }
    PDFAppOcrPanelPart* getPanelPart() const { return m_panelPart.data(); }
    PDFAppOcrCanvasPart* getCanvasPart() const { return m_canvasPart.data(); }

    virtual QWidget* createToolActions(QWidget* parent) override;
    virtual QWidget* createLeftPanel(QWidget* parent) override;
    virtual QWidget* createRightPanel(QWidget* parent) override;
    virtual QWidget* createCanvasPage(QWidget* parent) override;

    virtual QString getConfirmText() const override;
    virtual QString getConfirmIconName() const override;
    virtual bool isConfirmEnabled() const override;
    virtual QString getStatusText() const override;
    virtual QString getRunningStatusText(const QString& stepText) const override;
    virtual QString getOwnTabPageText() const override;
    virtual QString getOwnTabZoomText() const override;
    virtual bool hasOwnStatusItems() const override;

    virtual bool hasUnsavedWork() const override;
    virtual bool isWorkOnlyInTool() const override;
    virtual PDFAppToolCloseQuestion getCloseQuestion() const override;
    virtual bool applyCloseQuestionAction() override;
    virtual QDialog* askIncompleteClose() override;

    /// The texts of the leave of frame 111 without a frame: the reason "Save Project…" is not offered, a save of the
    /// leave that was canceled, a change made while the project was saved
    static QString getLeaveSaveRefusedText(const QString& reason);
    static QString getLeaveSaveCanceledText();
    static QString getChangedWhileSavingText();
    virtual bool isDocumentReloadDeferred() const override;
    virtual bool refusesOutsideChanges() const override;

    virtual bool handleEscape() override;
    virtual QString getEscapeModeHint() const override;

    virtual PDFAppToolCommandState getDocumentCommandState(const QString& commandId) const override;
    virtual bool handleDocumentCommand(const QString& commandId) override;

    /// The keys of the page (of its active mode first), of the tab Review, of the page list and of the languages
    /// (PDFAppOcrKeys), with their state now
    virtual std::vector<PDFAppToolKeyGroup> getKeyGroups() const override;
    virtual QString getConfirmRefusalReason() const override;
    virtual QString getDocumentCommandReason(const QString& commandId) const override;

    virtual bool isOwnRunActive() const override;
    virtual void stopOwnRun() override;
    virtual QString getStopText() const override;
    virtual bool isStopEnabled() const override;
    virtual bool isKeptAfterResult() const override;
    virtual void fillResultInput(PDFAppToolResultInput* input) const override;

    virtual QVariantMap getRunParameters() const override;
    virtual bool confirmWithoutRun() override;
    virtual void prepareEnvironment(PDFAppToolRunEnvironment* environment) const override;
    virtual void onRunStateChanged(bool isRunning) override;
    virtual void onRunRefused() override;
    virtual void onDocumentChanged() override;
    virtual std::vector<PDFSecurityHandler::Permission> getRunPermissions() const override;
    virtual void onRunNotAccepted(const PDFDocumentToolResult& result) override;
    virtual PDFAppToolUndoTarget* getOwnUndoTarget() override;
    virtual int getRightPanelStartWidth() const override;

    /// The dialog of a write that failed on a page (frame 94; nullptr without one)
    PDFMessageBox* getApplyErrorDialog() const { return m_applyErrorDialog.data(); }

    /// The filter of the parts with the page keys (installPageKeys): a page key whose ShortcutOverride reaches the part
    /// while a control that uses the key has the focus (isPageKeyControl) is accepted for that control (R11c-12)
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

protected:
    virtual void retire() override;

private:
    /// Creates the workspace over the document of the tab at the first call. \returns it exists
    bool ensureWorkspace();

    /// Hands the document of the tab to the workspace (a new revision when it is another version)
    bool updateDocument();

    /// The objects of this tool for the tool contributions
    PDFAppOcrToolParts createToolParts();

    /// The tool contributions attach to this tool (once)
    void attachTool();

    /// Stage O7, for a screen reader (PDFAppOcrAnnouncer of the canvas): the start, the progress, the stop and the end of
    /// a recognition, the start and the progress of a write (its end is the result dialog); the texts of Replace All
    void updateAnnouncedWork();

    /// The unsaved work has come or gone: the dot of the tab follows (updateOwnTabState). The last call.
    void updateUnsavedWorkState();
    void onAnnouncementRequested(const QString& text);

    void onWorkspaceChanged();
    void onCurrentPageChanged();
    void onViewPageChanged(pdf::PDFInteger pageIndex);
    void onStatusChanged();
    void onShellStateChanged(pdf::PDFDocumentToolShell::State state);
    void onRemovalRequested();
    void onRemovalQueued();
    void onApplyErrorRetry();
    void onApplyRetryQueued();
    void onRunProgress(int percentage, const QString& stepText);
    void onRunFinished();
    void onCompareQueued();
    void onPanelRequested();
    void onFocusChanged();
    void onFocusQueued();
    void onDocumentCommandsQueued();
    void onPageKeyTriggered();
    void onGoToPageConfirmed();
    void onLeaveSaveFinished(pdf::PDFAppOcrProjectPart::LeaveSaveResult result);
    void onProjectStatusChanged();
    void onResultDecided(const pdf::PDFAppToolResultOutcome& outcome);

    /// The shell is back in Editing after a run of the write: the workspace ends the apply with the document of now
    void finishApply();

    /// The status text of the review (see the class); empty = none
    QString getReviewStatusText() const;

    /// The field Text of the tab Review has the keyboard focus
    bool isReviewTextFocused() const;

    /// Connects the parts of the wave of a new panel or canvas (each part once)
    void connectReviewSources();

    /// The callout of frame 110 follows the results read from the own text layer
    void updateLoadedLayerCallout();

    /// Connects the parts of stage O4 (the project part, the regions of the canvas; each once)
    void connectStageO4Sources();

    /// The status of the project (stage O4) while its phase lasts; empty = none (a selected region is the hint of its
    /// mode)
    QString getStageO4StatusText() const;

    /// THE PAGE KEYS ANYWHERE IN THE TOOL (B2): the key actions of the page commands on a part of the tool (the canvas,
    /// the page list, the right panel, the toolbar; once per part), with the context Qt::WidgetWithChildrenShortcut.
    /// A key pressed while a control that uses it has the focus (isPageKeyControl) is handed to that control.
    /// The canvas has also the key of Fit page: the application installs it only on the canvas of the document, which
    /// the canvas of the tool hides.
    void installPageKeys(QWidget* part);

    /// The key actions of the part by the shortcuts of the user now (installPageKeys, onShortcutsChanged)
    void createPageKeyActions(QWidget* part);

    /// The shortcuts of the user now (an unreadable database leaves the defaults)
    std::map<QString, QString> readUserShortcuts() const;
    virtual void onShortcutsChanged() override;

    /// The keys of the canvas with their state: the active mode, then the keys of the page the mode leaves
    std::vector<PDFAppToolKeyGroup> getCanvasKeyGroups() const;
    PDFAppToolKeyGroup getReviewKeyGroup() const;

    /// The focused widget \p focus (or one of its parents inside of \p part) uses the keys of the pages itself: a text
    /// field, a spin box, a list or a tree, a combo box, a slider
    static bool isPageKeyControl(const QWidget* focus, const QWidget* part);

    /// \p event is a key of a page action of \p part (installPageKeys); bounded by its actions
    static bool isPageKey(const QWidget* part, const QKeyEvent* event);

    /// The text a key of a shortcut types (the hand-over of onPageKeyTriggered): a printable key without Ctrl, Alt and
    /// Meta, in its case by Shift; empty for any other key
    static QString getKeyText(QKeyCombination combination);

    /// The application's commands are read again from the event loop (once per turn): a page change of the tool
    /// (R11b-7), the tab Find enabled or disabled by the panel (R11c-3)
    void queueDocumentCommands();

    /// The selection of the page list, the View button of the toolbar (nullptr = none)
    PDFAppOcrPageSelection* getPageSelection() const;
    QToolButton* getViewButton() const;

    /// Connects the status sources of a new part (the canvas, the page list, the toolbar) once per part
    void connectStatusSources();

    PDFAppOcrWorkspace* m_workspace = nullptr;      ///< A child
    bool m_isToolAttached = false;                  ///< The tool contributions have attached to this tool
    bool m_isShellConnected = false;                ///< stateChanged of the shell is connected
    bool m_isRemovalQueued = false;                 ///< onRemovalQueued is posted
    bool m_isApplyRetryQueued = false;              ///< onApplyRetryQueued is posted
    PDFInteger m_applyErrorPage = -1;               ///< The page Uncheck Page N and Retry leaves out (frame 94)
    quint64 m_applyErrorRevision = 0;               ///< The revision of the state the failed write was planned on (the dialog belongs to it)
    QPointer<PDFMessageBox> m_applyErrorDialog;     ///< Owned by the GUI (PDFDeferredDeletion::setOwner), parented to the window
    QPointer<QObject> m_connectedCanvas;            ///< The status sources connected (each once)
    QPointer<QObject> m_connectedSelection;
    QPointer<QObject> m_connectedViewButton;
    QPointer<PDFAppOcrToolbarPart> m_toolbarPart;
    QPointer<PDFAppOcrPageListPart> m_pageListPart;
    QPointer<PDFAppOcrPanelPart> m_panelPart;
    QPointer<PDFAppOcrCanvasPart> m_canvasPart;
    QPointer<PDFAppDocumentView> m_view;            ///< The view of the tab, whose current page is followed (no canvas of the tool)

    // The review (stage O3)
    QPointer<PDFAppOcrUndoTarget> m_undoTarget;     ///< A child (getOwnUndoTarget)
    QPointer<QObject> m_connectedWords;             ///< The parts of the wave connected (each once)
    /// The work the announcer was told of last (its end text depends on it)
    enum class AnnouncedWork
    {
        None,
        Recognition,
        Rerun,
        Write
    };
    AnnouncedWork m_announcedWork = AnnouncedWork::None;

    QPointer<QObject> m_connectedFind;
    QPointer<QObject> m_connectedRerun;
    QPointer<QWidget> m_loadedLayerCallout;         ///< Frame 110, a child of the review slot of the panel
    QPointer<PDFMessageBox> m_goToPageQuestion;     ///< Owned by the GUI (setOwner), parented to the window
    QPointer<QSpinBox> m_goToPageField;
    bool m_isCompareQueued = false;                 ///< onCompareQueued is posted
    bool m_isReviewTextFocused = false;             ///< The last focus the status was told
    bool m_isFocusQueued = false;                   ///< onFocusQueued is posted (R11b-2: never told inside focusChanged)
    bool m_isDocumentCommandsQueued = false;        ///< onDocumentCommandsQueued is posted

    // Stage O4
    QPointer<QObject> m_connectedProject;           ///< The project part connected (once)
    QPointer<QObject> m_connectedRegions;           ///< The regions of the canvas connected (once)
    QPointer<QObject> m_connectedResultDialog;      ///< The result dialog of a write connected (once per dialog)
    QString m_projectStatusText;                    ///< The last status of the project part (frames 104, 108) or of a refused start
    PDFOCRPhase m_projectStatusPhase = PDFOCRPhase::Setup;  ///< The phase it was said in
    quint64 m_projectStatusRevision = 0;            ///< The revision it was said in
    bool m_hasToldUnsavedWork = false;              ///< hasUnsavedWork told by updateUnsavedWorkState
};

}   // namespace pdf

#endif // PDFAPPTOOLGUI_OCR_H
