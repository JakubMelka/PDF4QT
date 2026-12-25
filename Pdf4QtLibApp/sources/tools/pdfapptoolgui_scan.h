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

#ifndef PDFAPPTOOLGUI_SCAN_H
#define PDFAPPTOOLGUI_SCAN_H

#include "pdfappglobal.h"
#include "pdfappdeclarativetoolgui.h"
#include "pdfappscancanvas.h"
#include "pdfappscanedits.h"
#include "pdfappscanlist.h"
#include "pdfappscanpanel.h"
#include "pdfappscansave.h"
#include "pdfappscantoolbar.h"
#include "pdfappscanworkspace.h"
#include "pdfapptoolowntabquestion.h"

#include <QPointer>
#include <QToolButton>

#include <vector>

class QAction;

namespace pdf
{

/// Scan to PDF (convert.scan; the frames convert-scan*, GUI_overhaul/newapp_tools_scan.md) in the shell of the tools: in
/// its own tab "New document" (Home, Tools), or in the tab of a document, where the pages can be added to it too.
///
/// What it owns: the workspace (PDFAppScanWorkspace: the scanners, the settings, the pages, the history, the scan) and
/// the commands of the pages (PDFAppScanEdits) - children of this GUI, made once and living as long as it. The parts
/// (the toolbar PDFAppScanToolbar, the list PDFAppScanPageList, the canvas PDFAppScanCanvas, the panel PDFAppScanPanel) belong to the
/// shell, which makes them again after a change of the language - except the canvas, which lives as long as the tool.
///
/// THE SCAN is the work of the tool itself (isOwnRunActive: Stop in the place of the main button); the creation of the
/// PDF is a run of the shell with its own instance of the core tool, which holds the pages (prepareEnvironment). Leaving
/// during that run stops it and asks about the pages (isWorkOnlyInTool), so does the end of the session of the system.
///
/// THE LAST VALUES: the settings of the workspace are written into the parameter model at each change (the shell stores
/// the model with an accepted result); Undo of the tool is the one of the workspace (getOwnUndoTarget).
///
/// THE LEAVE: a tool with scanned pages asks in every way of leaving (hasUnsavedWork / getCloseQuestion in the tab of a
/// document, getOwnTabLossText / getOwnTabCloseQuestion in the own tab). The third choice Save as PDF… is the same in both
/// (PDFAppToolTabPage, PDFDocumentToolShell): applyCloseQuestionAction starts PDFAppScanSave, askIncompleteClose gives its
/// dialog, for which the leave waits; after the save the pages, which are in the file, are no unsaved work any more
/// (they stay in the tool) and the leave goes on by PDFDocumentToolShell::closeAfterQuestion.
/// retire shuts the workspace down: the scan is stopped and forgotten, nobody waits for the driver.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanToolGUI : public PDFAppDeclarativeToolGUI, public IPDFAppToolOwnTabQuestion
{
    Q_OBJECT

private:
    using BaseClass = PDFAppDeclarativeToolGUI;

public:
    explicit PDFAppScanToolGUI(QObject* parent = nullptr);
    virtual ~PDFAppScanToolGUI() override;

    /// Registers the tool and its GUI (PDFAppBuiltinTools::registerAll)
    static void registerScanTools();

    /// The workspace (made at the first call after the shell has the GUI)
    PDFAppScanWorkspace* getWorkspace();
    PDFAppScanEdits* getEdits() const { return m_edits; }

    PDFAppScanPageList* getPageList() const { return m_pageList.data(); }
    PDFAppScanCanvas* getCanvas() const { return m_canvas.data(); }
    PDFAppScanPanel* getPanel() const { return m_panel.data(); }
    PDFAppScanToolbar* getScanToolbar() const { return m_scanToolbar.data(); }
    QToolButton* getScanButton() const { return m_scanToolbar ? m_scanToolbar->getScanButton() : nullptr; }

    /// Ids of the keys, which work everywhere in the tool
    enum KeyId
    {
        KeyScan = 0
    };

    /// The keys of the tool besides those of the list and of the canvas: the table of the handler and of the list
    static PDFAppToolKeyGroup getKeyGroup();

    /// Where the pages go, with the reason why they cannot be added to the document
    PDFAppScanDestination getDestination() const;
    void setAddedToDocument(bool isAdded);

    virtual QWidget* createLeftPanel(QWidget* parent) override;
    virtual QWidget* createRightPanel(QWidget* parent) override;
    virtual QWidget* createCanvasPage(QWidget* parent) override;

    virtual QString getConfirmText() const override;
    virtual QString getConfirmIconName() const override;
    virtual bool isConfirmEnabled() const override;
    virtual QString getConfirmRefusalReason() const override;
    virtual std::vector<PDFAppToolKeyGroup> getKeyGroups() const override;
    virtual QString getStatusText() const override;
    virtual bool handleEscape() override;
    virtual QString getEscapeModeHint() const override;

    virtual QString getOwnTabTitle() const override;
    virtual QString getOwnTabIconName() const override;
    virtual QString getOwnTabLossText() const override;
    virtual QString getOwnTabPageText() const override;
    virtual QString getOwnTabZoomText() const override;
    virtual PDFAppToolCloseQuestion getOwnTabCloseQuestion(bool isTabClosing) const override;
    virtual bool isResultInThisTab() const override;

    /// Both items of the status bar are the tool's, also in the tab of a document: the page and the zoom of the hidden
    /// document say nothing about the shown scan (nothing during a scan and before the first page)
    virtual bool hasOwnStatusItems() const override;

    /// The scanned pages exist nowhere else
    virtual bool isWorkOnlyInTool() const override;

    /// The document of the tab is not reloaded from its changed file while the tool has pages or scans: a file, which
    /// needs a password now, would close the tool with them
    virtual bool isDocumentReloadDeferred() const override;

    virtual bool hasUnsavedWork() const override;
    virtual PDFAppToolCloseQuestion getCloseQuestion() const override;

    /// "Save as PDF…" (PDFAppScanSave): begins the save; the pages are never saved at once, so it returns false
    virtual bool applyCloseQuestionAction() override;
    virtual QDialog* askIncompleteClose() override;

    virtual PDFAppToolUndoTarget* getOwnUndoTarget() override;
    virtual bool isOwnRunActive() const override;
    virtual void stopOwnRun() override;
    virtual QString getStopText() const override;
    virtual bool isStopEnabled() const override;
    virtual int getOwnRunProgress() const override;

    virtual std::vector<PDFSecurityHandler::Permission> getRunPermissions() const override;
    virtual void prepareEnvironment(PDFAppToolRunEnvironment* environment) const override;
    virtual void onParametersChanged(const QString& name) override;
    virtual void onDocumentChanged() override;

protected:
    virtual void describeToolbar(PDFAppToolPanelBuilder& builder) override;
    virtual void retire() override;

private:
    void onScanRequested();
    void onPreviewRequested();
    void onCustomResolutionRequested();
    void onSaveFinished(PDFAppScanSave::Result result);
    void onDestinationChosen(bool isAddedToDocument);
    void onDocumentStateChanged();
    void onShellStateChanged();
    void onWorkspaceStateChanged();
    void onWorkspaceSettingsChanged();
    void onWorkspacePagesChanged();
    void onWorkspaceProgressChanged();
    void onWorkspacePreviewChanged();
    void onCanvasStatusChanged();

    void updateParts();

    /// The texts and the buttons of the shell (each call runs its slots)
    void updateShell();

    /// The key F5 on the key widget of the host (once)
    void createKeyActions();

    /// The folder offered first by Save as PDF…: of the document, else the documents of the user
    QString getSaveFolder() const;

    /// The saved file in Recent, the settings as the last values of the tool
    void recordSavedFile(const QString& filePath);

    PDFAppScanWorkspace* m_workspace = nullptr;     ///< A child
    PDFAppScanEdits* m_edits = nullptr;             ///< A child
    QPointer<PDFAppScanPageList> m_pageList;
    QPointer<PDFAppScanCanvas> m_canvas;
    QPointer<PDFAppScanPanel> m_panel;
    QPointer<PDFAppScanToolbar> m_scanToolbar;
    QPointer<QAction> m_scanAction;                 ///< On the key widget of the host, owned by this GUI
    int m_toldProgress = -1;                        ///< The percent, which the tab has been told last
    PDFAppScanSave* m_save = nullptr;               ///< A child, made by the first save
    std::vector<PDFAppScanPageItem> m_savedPages;   ///< The pages, which Save as PDF… has written (the tool may stay open)
};

}   // namespace pdf

#endif // PDFAPPTOOLGUI_SCAN_H
