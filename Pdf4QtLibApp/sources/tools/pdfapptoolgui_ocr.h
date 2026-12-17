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

#include <QPointer>

namespace pdf
{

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
/// PDFAppOcrWorkspace::getConfirmFacts): "Recognize N Pages" and the stop of a recognition are
/// NOT runs of the shell - confirmWithoutRun starts or stops PDFOCRRun and returns true; "Apply
/// to PDF" is the shell's own run of PDFDocumentToolOcr with the plan of the workspace
/// (prepareEnvironment gives the run its own instance of the tool with the plan). A refused start
/// says its reason as a transient message of the host.
///
/// LEAVING (decided by the owner 2026-12-16; the one rule is PDFOCRDocumentState): while a
/// recognition is prepared or runs, while the text layer is written, and while results are not
/// applied, hasUnsavedWork and isDocumentReloadDeferred are true and refusesOutsideChanges
/// refuses a change by an assistant. The close question is the frame convert-ocr-close-unsaved;
/// its choice "Save Project…" belongs to the feature ProjectMenu (stage O4 adds the button and
/// applyCloseQuestionAction). Saving the document loses nothing of the tool: no save question.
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
    virtual QString getOwnTabPageText() const override;
    virtual bool hasOwnStatusItems() const override;

    virtual bool hasUnsavedWork() const override;
    virtual PDFAppToolCloseQuestion getCloseQuestion() const override;
    virtual bool isDocumentReloadDeferred() const override;
    virtual bool refusesOutsideChanges() const override;

    virtual bool handleEscape() override;
    virtual QString getEscapeModeHint() const override;

    virtual QVariantMap getRunParameters() const override;
    virtual bool confirmWithoutRun() override;
    virtual void prepareEnvironment(PDFAppToolRunEnvironment* environment) const override;
    virtual void onDocumentChanged() override;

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

    PDFAppOcrWorkspace* m_workspace = nullptr;      ///< A child
    bool m_isToolAttached = false;                  ///< The tool contributions have attached to this tool
    QPointer<PDFAppOcrToolbarPart> m_toolbarPart;
    QPointer<PDFAppOcrPageListPart> m_pageListPart;
    QPointer<PDFAppOcrPanelPart> m_panelPart;
    QPointer<PDFAppOcrCanvasPart> m_canvasPart;
    QPointer<PDFAppDocumentView> m_view;            ///< The view of the tab, whose current page is followed (no canvas of the tool)
};

}   // namespace pdf

#endif // PDFAPPTOOLGUI_OCR_H
