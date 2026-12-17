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
#include "pdfappocrtoolbar.h"
#include "pdfdocumenttoolgui.h"
#include "pdfdocumenttoolshell.h"

#include <QPointer>
#include <QStringList>

class QToolButton;

namespace pdf
{

class PDFMessageBox;
class PDFAppOcrPageSelection;
class PDFAppOcrWorkspace;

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
/// THE REGISTRATION (registerOcrTools; called by PDFAppContext with the setting
/// advanced.developerMode): the core tool PDFDocumentToolOcr and the factory of this GUI. It also
/// declares what is built, ONCE PER PROCESS (per generation of the registry of the contributions):
/// the features (PDFAppOcrFeatures) and the contributions (PDFAppOcrContributions) of every part's
/// registerPart(), called from ONE list in the .cpp - append-only, one line per package (a new
/// part of a later stage adds its line at the end). Switching the setting off and on registers
/// the tool again, not the parts. Unregistered, an open tool lives on until it is closed; a new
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
/// LEAVING (decided by the owner 2026-12-16; the one rule is PDFOCRDocumentState): while a
/// recognition is prepared or runs, while the text layer is written, and while results are not
/// applied, hasUnsavedWork and isDocumentReloadDeferred are true and refusesOutsideChanges
/// refuses a change by an assistant. The close question is the frame convert-ocr-close-unsaved;
/// its choice "Save Project…" belongs to the feature ProjectMenu (stage O4 adds the button and
/// applyCloseQuestionAction). A recognition without a result yet asks its own question (no frame:
/// what stops, what is lost): Keep Recognizing keeps the tool and the run, Stop and Leave stops it
/// and leaves. Saving the document loses nothing of the tool: no save question.
///
/// THE STATUS BAR: the hint of an active mode of the canvas first, then the hint of the open View
/// panel (PDFAppOcrViewMenu::getStatusHint), then the text of the page selection
/// (PDFAppOcrPageSelection::getStatusText), then the text of the phase. The zoom item is the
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
    virtual PDFAppToolCloseQuestion getCloseQuestion() const override;
    virtual bool isDocumentReloadDeferred() const override;
    virtual bool refusesOutsideChanges() const override;

    virtual bool handleEscape() override;
    virtual QString getEscapeModeHint() const override;

    virtual PDFAppToolCommandState getDocumentCommandState(const QString& commandId) const override;
    virtual bool handleDocumentCommand(const QString& commandId) override;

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

    /// The dialog of a write that failed on a page (frame 94; nullptr without one)
    PDFMessageBox* getApplyErrorDialog() const { return m_applyErrorDialog.data(); }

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

    /// The shell is back in Editing after a run of the write: the workspace ends the apply with the document of now
    void finishApply();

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
};

}   // namespace pdf

#endif // PDFAPPTOOLGUI_OCR_H
