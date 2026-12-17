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

#ifndef PDFAPPOCRWORKSPACE_H
#define PDFAPPOCRWORKSPACE_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrphase.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrparts.h"
#include "pdfocrrunplanner.h"

#include <QMenu>
#include <QObject>
#include <QPointer>

namespace pdf
{

class PDFAppContext;
class PDFAppOcrCanvasArbiter;
class PDFOCRPagePass;
class PDFOCRRun;
class PDFOCRRuntime;

/// ONE OPEN TOOL Recognize Text WITHOUT ITS WIDGETS: what the parts of the page share. A child of
/// the GUI of the tool (PDFAppToolGUIOcr); the parts hold it by QPointer and connect its signals by
/// PDFDeferredDeletion::connect (it is outside of their subtrees).
///
/// It owns (children): the state of the document (PDFOCRDocumentState), the parts of the core that
/// work on it (the page pass, the run - each built by its stage, they answer NotBuilt until then)
/// and the arbiter of the canvas. It holds the runtime of the application by QPointer.
///
/// THE ORDER OF THE END: the destructor deletes the run, the page pass and the arbiter BEFORE the
/// state (which Qt deletes last of the children, after this body) - they hold the state by a plain
/// pointer, and at the synchronous end of the application (the window deleted in main) no retire
/// hook runs first. A part created later and working on the state is deleted here too, before it.
///
/// What it does:
///  - THE DOCUMENT OF THE TAB BECOMES THE HELD REVISION (setDocument): a new version of the tab
///    gives up the run of the old one (PDFOCRRun::abandon - the run releases its job itself; the
///    runtime waits for its workers; nothing here waits), makes a NEW environment with the layers,
///    the engine and the color management of the tab and hands it to the state. The same version
///    again is nothing.
///  - THE SETTINGS are read once from the storage of the application (PDFOcrRepository behind
///    PDFOCRSettings, with the load rules) into the session; again after the first list of the
///    models arrived, while the user has not touched them. saveSettings writes them back.
///  - THE FACTS OF THE FRAME (getConfirmFacts): the phase and the numbers of the confirm button
///    and the status bar. They are computed at most once per turn of the event loop however many
///    pages change (the plan of a run is linear in the pages): a change marks them old, one
///    queued call emits changed(), the first reader computes them again.
///  - THE CONFIRM BUTTON'S ACTIONS: startRecognition (plans by PDFOCRRunPlanner and starts
///    PDFOCRRun; a refusal comes back as an outcome with its reason, never a dialog),
///    stopRecognition, createApplyPlan (the plan of ONE run of PDFDocumentToolOcr through the
///    shell).
///  - THE MENUS of the contribution points (openMenu): one menu at a time, owned by the workspace,
///    opened without a nested event loop.
///
/// shutDown() is the retire hook of the GUI: the run is given up (PDFOCRRun::abandon), the jobs of
/// the workspace released, the menu closed, nothing of the workspace is emitted and nothing waits.
/// Afterwards every request is refused.
///
/// Signals: changed, currentPageChanged; emitted last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWorkspace : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrWorkspace(PDFAppContext* context, QObject* parent);
    virtual ~PDFAppOcrWorkspace() override;

    PDFAppContext* getContext() const;
    PDFOCRDocumentState* getState() const { return m_state; }
    PDFOCRRuntime* getRuntime() const;
    PDFOCRRun* getRun() const { return m_run; }
    PDFOCRPagePass* getPagePass() const { return m_pagePass; }
    PDFAppOcrCanvasArbiter* getArbiter() const { return m_arbiter; }

    bool isShutDown() const { return m_isShutDown; }

    // ------------------------------------------------------------------ the engine

    /// An engine is registered and available (read at the creation and by updateEngine)
    bool isEngineAvailable() const { return m_isEngineAvailable; }
    void updateEngine();

    // ------------------------------------------------------------------ the document

    /// Takes the version of the document of the tab (see the class) with how the tab renders it:
    /// the layers and the engine (\p rendering) and the color management of the tab (\p cms, the
    /// immutable object of PDFAppToolRunEnvironment::cms; nullptr = the generic one). \returns a
    /// new revision is held
    bool setDocument(const PDFDocumentPointer& document, quint64 version, const QString& filePath, const PDFDocumentToolRenderContext& rendering, const PDFCMSPointer& cms = PDFCMSPointer());

    /// The version of the tab the held revision was made of (0 = none)
    quint64 getDocumentVersion() const { return m_documentVersion; }

    /// The page the canvas shows and the page list marks; -1 without a document
    PDFInteger getCurrentPage() const { return m_currentPage; }
    void setCurrentPage(PDFInteger pageIndex);

    // ------------------------------------------------------------------ the settings

    void loadSettings();
    bool saveSettings();

    // ------------------------------------------------------------------ the frame

    PDFOCRRunPlan createRunPlan() const;
    const PDFAppOcrConfirmFacts& getConfirmFacts() const;

    PDFOCRPartOutcome startRecognition();
    void stopRecognition();
    PDFOCRToolPlan createApplyPlan() const;

    // ------------------------------------------------------------------ the menus

    /// Opens the menu of a contribution point at the position; nullptr when nothing contributes
    /// (or after shutDown). \p dialogParent gives the window and the direction of the layout.
    QMenu* openMenu(PDFAppOcrMenuPoint point, const PDFAppOcrMenuTarget& target, const QPoint& globalPosition, QWidget* dialogParent);
    QMenu* getMenu() const { return m_menu.data(); }
    void closeMenu();

    /// Marks the facts of the frame old and queues ONE changed() (a part calls it when a value it
    /// polls has changed: the progress of a run)
    void invalidate();

    // ------------------------------------------------------------------ the end

    void shutDown();

Q_SIGNALS:
    /// Something the frame shows has changed (the phase, the pages, the checked pages, the engine,
    /// the revision): at most once per turn of the event loop
    void changed();

    void currentPageChanged();

private:
    void onStateChanged();
    void onStatePageChanged(qint64 pageIndex);
    void onModelsRefreshed();
    void onChangeQueued();

    QPointer<PDFAppContext> m_context;
    QPointer<PDFOCRRuntime> m_runtime;
    PDFOCRDocumentState* m_state = nullptr;         ///< A child
    PDFOCRPagePass* m_pagePass = nullptr;           ///< A child
    PDFOCRRun* m_run = nullptr;                     ///< A child
    PDFAppOcrCanvasArbiter* m_arbiter = nullptr;    ///< A child
    QPointer<QMenu> m_menu;                         ///< Owned by the workspace (PDFDeferredDeletion::setOwner)
    quint64 m_documentVersion = 0;
    PDFInteger m_currentPage = -1;
    QByteArray m_loadedConfiguration;               ///< The configuration as loadSettings set it (JSON): untouched by the user while the session still has it
    bool m_isEngineAvailable = false;
    bool m_isShutDown = false;
    bool m_isChangeQueued = false;
    mutable bool m_areFactsOld = true;
    mutable PDFAppOcrConfirmFacts m_facts;
};

}   // namespace pdf

#endif // PDFAPPOCRWORKSPACE_H
