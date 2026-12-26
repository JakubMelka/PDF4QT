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

#ifndef PDFAPPTOOLGUI_PREPARESCANS_H
#define PDFAPPTOOLGUI_PREPARESCANS_H

#include "pdfapppreparecanvas.h"
#include "pdfapppreparefacts.h"
#include "pdfapppreparelayer.h"
#include "pdfdocumenttoolgui.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfscanpreparationsession.h"

#include <QPointer>

#include <functional>
#include <optional>
#include <vector>

class QTimer;

namespace pdf
{

class PDFAppPrepareResultView;
class PDFAppPrepareTableView;
class PDFAppPrepareUndoTarget;

/// THE PAGE OF PREPARE SCANNED PAGES (pages.prepare-scans) in the shell of the tools: the frames
/// convert-prepare-scans*. A tool of the document tab (Organize Pages).
///
/// THE SKELETON (joint stage O5 + O6 + O8, K12): the three zones are empty widgets with their
/// object names (ZONE_*), the confirm button "Prepare Pages" is disabled (nothing is changed) and
/// the status says that the detection is not available yet. The package PREPPAGE builds the page
/// list, the canvas with its handles and the right panel in files of its own
/// (pdfappprepare<name>.*) and fills these functions; PREPVIEWS builds the table view, the result
/// view, the menus and the two dialogs as classes of its own that are tested alone; the package
/// WIRE puts the views of PREPVIEWS into the canvas zone and its dialogs into the flow of the
/// confirm button. Nothing of the shared shell is changed for it.
///
/// THE SESSION (PDFScanPreparationSession, the core; pdfscanpreparationsession.h is the
/// contract): ONE per open tool, a child of this GUI, made when the shell creates the first zone -
/// by the factory of setSessionFactory when a test set one (the tests of PREPPAGE and PREPVIEWS
/// script the session: its functions are virtual), else the real class.
///
/// THE HOOKS OF THE SHELL the tool uses (all exist; PREPPAGE fills them):
///   - "Prepare Pages" IS a run of the shell: prepareEnvironment gives the run its own instance
///     of PDFDocumentToolPrepareScans with the plan of the session
///     (PDFScanPreparationSession::createPlan with the answer of the question of the frame
///     -ocr-layer); after the answer the shell asks for the permissions of that run
///     (getRunPermissions: Modify, and Assemble when it splits a page - R13c-2), offers the owner
///     password of a document that does not allow them (the run starts only after the unlock and a
///     new press) and shows the shared result dialog (frame -done; fillResultInput gives its facts);
///   - "Detect on checked" is work of the tool itself: isOwnRunActive, getStopText
///     ("Stop (31/48)"), stopOwnRun; Cancel stays visible (frame -detecting);
///   - Undo and Redo act on the history of the session (getOwnUndoTarget);
///   - leaving with changed settings asks (hasUnsavedWork, getCloseQuestion).
///
/// retire(): the session is canceled (it returns at once and emits nothing).
///
/// THE PAGE (package PREPPAGE, frames r1.0, r1.1, r1.4, r1.5): the toolbar (PDFAppPreparePageToolbar), the left panel
/// "Pages" (PDFAppPreparePagesPanel), the canvas host with the page view (PDFAppPrepareCanvasHost,
/// PDFAppPreparePageCanvas), the right panel (PDFAppPrepareSettingsPanel), each in its own file pdfappprepare*.
/// The GUI holds what they share:
///   - THE REVISION: the environment and the facts of the document of the tab, handed to the session by setRevision
///     when the session is made and at every new version of the document (onDocumentChanged);
///   - THE CURRENT PAGE (getCurrentPage / setCurrentPage / currentPageChanged): one value the views share; bounded by
///     the page count of the session; kept by index over a new revision;
///   - THE DETECTION (startDetection): the checked pages, the current page first; its progress polled by a timer that
///     runs only while the detection runs (detectionStateChanged after each change of the polled values);
///   - THE MESSAGE of the status bar after a command (the counts of Copy to checked, a refusal; showMessage), until the
///     page changes or another command speaks;
///   - THE DEFAULTS of the session stored in the storage of the OCR tools (PDFOCRSettings, scope SCOPE_PREPARE_SCANS).
///
/// THE WIRING OF THE PARTS (package WIRE):
///   - THE VIEWS of PREPVIEWS (PDFAppPrepareTableView r1.2, PDFAppPrepareResultView r1.3) are put into the canvas host
///     with the page view; they share the current page both ways (the table's choice of the user sets it, a change of
///     it reaches every view, which emits nothing back); the status text of a shown view is its own;
///   - THE DETECTION of more checked pages than PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES runs as a chain of
///     calls of the session, each of at most that many pages; the next one is started from the event loop after
///     detectionFinished; the progress and "Stop (n/N)" count over all of them; Stop and a new revision end the chain
///     and keep what was detected;
///   - "PREPARE PAGES" asks first (confirmWithoutRun): the question r1.7 (PDFAppPrepareLayerQuestion, owned by this GUI)
///     - Cancel: no run; Skip / Remove the Text Layer: the run of the shell from the event loop with the plan of that
///     answer (prepareEnvironment); a new revision while the question is open or before the run: no run. The pattern of
///     the removal of Recognize Text (no nested event loop);
///   - THE RESULT r1.8 shows what was written (PDFAppPrepareFacts::fromResult of the result of the run: its counts of
///     source pages, the row "Not changed" and the notes of the run); "Then continue with" comes from the successors of
///     the row of the catalog;
///   - after the result the tool closes (Keep in This Tab, Save as a copy, Overwrite): the session never gets the
///     prepared revision (setPreparedRevision is not called - the next opening of the tool makes a new session);
///     "Discard result" leaves the document of the tab as it was, so the session keeps its revision.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolGUIPrepareScans : public PDFDocumentToolGUI
{
    Q_OBJECT

private:
    using BaseClass = PDFDocumentToolGUI;

public:
    explicit PDFAppToolGUIPrepareScans(QObject* parent = nullptr);
    virtual ~PDFAppToolGUIPrepareScans() override;

    /// The object names of the zones (tests, the packages)
    static constexpr const char* ZONE_TOOLBAR = "prepareScansToolbar";
    static constexpr const char* ZONE_PAGES = "prepareScansPages";
    static constexpr const char* ZONE_CANVAS = "prepareScansCanvas";
    static constexpr const char* ZONE_PANEL = "prepareScansPanel";

    /// Registers or unregisters (a test) the tool with its page (called by
    /// PDFAppToolGUIOcr::registerOcrTools); called again with the same value it does nothing
    static void registerPrepareScansTools(bool isRegistered);
    static bool isPrepareScansToolRegistered();

    /// The session of a new tool (tests: a scripted session; an empty function = the real session)
    using SessionFactory = std::function<PDFScanPreparationSession*(QObject* parent)>;
    static void setSessionFactory(SessionFactory factory);

    /// The session of the tool (nullptr before the shell created the first zone)
    PDFScanPreparationSession* getSession() const { return m_session.data(); }

    QWidget* getToolbarZone() const { return m_toolbarZone.data(); }
    QWidget* getPagesZone() const { return m_pagesZone.data(); }
    QWidget* getCanvasZone() const { return m_canvasZone.data(); }
    QWidget* getPanelZone() const { return m_panelZone.data(); }

    /// The status of the skeleton (no frame)
    static QString getNotBuiltStatusText();

    /// The canvas zone: the host of the views (nullptr before the shell created it)
    PDFAppPrepareCanvasHost* getCanvasHost() const;

    /// The page view of the host (nullptr without one)
    PDFAppPreparePageCanvas* getPageCanvas() const;

    /// The table view and the result view of the host (nullptr before the canvas zone)
    PDFAppPrepareTableView* getTableView() const;
    PDFAppPrepareResultView* getResultView() const;

    /// The open question r1.7 of "Prepare Pages" (nullptr = none)
    PDFAppPrepareLayerQuestion* getLayerQuestion() const { return m_layerQuestion.data(); }

    /// The pages of the chain of the detection that runs, over all calls of the session (0 = none: no chain)
    int getDetectionTotalPages() const { return m_detectionTotal; }

    // ------------------------------------------------------------------ the current page

    /// The page the views show (-1 = none: no revision, no page)
    PDFInteger getCurrentPage() const { return m_currentPage; }

    /// Shows the page in every view; a page outside of the session's pages is refused (nothing changes).
    /// currentPageChanged is emitted last, only when the page changed.
    void setCurrentPage(PDFInteger pageIndex);

    // ------------------------------------------------------------------ the revision

    /// The revision the GUI handed to the session (nullptr before the first one)
    const PDFOCRRevisionEnvironmentPointer& getEnvironment() const { return m_environment; }
    const PDFOCRDocumentFacts& getFacts() const { return m_facts; }

    // ------------------------------------------------------------------ the commands of the parts

    /// "Detect on checked" > Checked pages: the checked pages, the current page first (startDetection of the pages). No
    /// page checked is refused with its reason in the status bar. \returns the outcome.
    PDFOCRPartOutcome startDetection();

    /// THE ONE ENTRY OF EVERY DETECTION (R13c-1; "Detect on checked" > Checked pages and > This page - the chain of one
    /// page): the pages in their order (a page outside of the session's pages or a second time is left out; bound: the
    /// pages of the session), a chain of calls of the session of at most MAXIMUM_DETECTION_PAGES pages each; its totals
    /// start at 0 of the pages of the chain; the poll, detectionStateChanged and the state of the shell follow. A
    /// refusal (a detection runs, no page, a refusal of the session) is shown in the status bar with its reason.
    /// \returns the outcome.
    PDFOCRPartOutcome startDetection(const std::vector<PDFInteger>& pages);

    /// The defaults of the session written and stored; a value the session refuses is not stored. \returns the outcome
    PDFOCRPartOutcome setDefaults(const PDFScanPreparationDefaults& defaults);

    /// The message of the status bar after a command (empty = none); see the class
    void showMessage(const QString& text);
    const QString& getMessage() const { return m_message; }

    /// The polled progress of the detection (the values of the last poll)
    const PDFScanPreparationDetectionProgress& getDetectionProgress() const { return m_detectionProgress; }

    /// The detection timer runs (tests: it runs only while the session detects)
    bool isDetectionPolled() const;

    /// The interval of the poll of the detection (milliseconds)
    static constexpr int DETECTION_POLL_INTERVAL = 100;

    // ------------------------------------------------------------------ the texts (frames r1.0, r1.1, r1.4, r1.5)

    /// The status of the page (r1.0 / r1.4) for the settings and the facts of the page
    static QString getPageStatusText(PDFInteger pageIndex, const PDFScanPreparationPageSettings& settings, const PDFScanPreparationPageFacts& facts);

    /// r1.1: "Detecting the skew, the content and the spine of the checked pages… 31 of 48"
    static QString getDetectingStatusText(const PDFScanPreparationDetectionProgress& progress);

    /// r1.5: "Grid 10 mm · keys [ and ] rotate by 0.05°, with Shift by 0.5°"
    static QString getGridStatusText(double gridSpacing);

    /// "Stop (31/48)", "Stopping…"
    static QString getDetectionStopText(const PDFScanPreparationDetectionProgress& progress);

    /// The reason of the disabled "Prepare Pages" (empty = it is enabled)
    QString getConfirmDisabledReason() const;

    // ------------------------------------------------------------------ the hooks of the shell

    virtual QWidget* createToolActions(QWidget* parent) override;
    virtual QWidget* createLeftPanel(QWidget* parent) override;
    virtual QWidget* createRightPanel(QWidget* parent) override;
    virtual QWidget* createCanvasPage(QWidget* parent) override;

    virtual QString getConfirmText() const override;
    virtual QString getConfirmIconName() const override;
    virtual bool isConfirmEnabled() const override;
    virtual QString getStatusText() const override;
    virtual bool isOwnRunActive() const override;
    virtual void stopOwnRun() override;
    virtual QString getStopText() const override;
    virtual bool isStopEnabled() const override;
    virtual bool confirmWithoutRun() override;
    virtual void prepareEnvironment(PDFAppToolRunEnvironment* environment) const override;

    /// R13c-2: the permissions of the run the answer of r1.7 starts - Modify, and Assemble when that run splits a page
    /// (the split pages of the facts of the answer, PDFAppPrepareFacts::create; no plan is made for the question); the
    /// shell offers the owner password of a document that does not allow them before the run
    virtual std::vector<PDFSecurityHandler::Permission> getRunPermissions() const override;
    virtual void fillResultInput(PDFAppToolResultInput* input) const override;
    virtual PDFAppToolUndoTarget* getOwnUndoTarget() override;
    virtual bool hasUnsavedWork() const override;

    /// Save All is no answer about the settings of the pages, the tab of the document has the dot, a detection is
    /// stopped at the end of a leave
    virtual bool isWorkOnlyInTool() const override;

    /// A changed file of the document is loaded after the settings are applied or given up
    virtual bool isDocumentReloadDeferred() const override;
    virtual PDFAppToolCloseQuestion getCloseQuestion() const override;
    virtual void onDocumentChanged() override;
    virtual bool handleEscape() override;

    /// B-1: the zoom commands of the application (Zoom In / Out, Actual Size, Fit Page) act on the page view while it is
    /// shown; Fit Width / Fit Height and every zoom command in the table and the result view are disabled (they would
    /// zoom the hidden view of the tab); the other commands stay the tab's
    virtual PDFAppToolCommandState getDocumentCommandState(const QString& commandId) const override;
    virtual bool handleDocumentCommand(const QString& commandId) override;

    /// The keys of the page view while it is shown, of the table while it is shown and of the page list
    /// (PDFAppOcrKeys), with their state now
    virtual std::vector<PDFAppToolKeyGroup> getKeyGroups() const override;
    virtual QString getConfirmRefusalReason() const override;
    virtual QString getDocumentCommandReason(const QString& commandId) const override;

    /// B-1: the status bar shows the page of the tool ("Page 3 of 48") and the zoom of the page view ("151 %"; no zoom
    /// item in the table and the result view) - the items of the hidden view of the tab would say nothing true
    virtual QString getOwnTabPageText() const override;
    virtual QString getOwnTabZoomText() const override;
    virtual bool hasOwnStatusItems() const override;

Q_SIGNALS:
    /// The current page changed (setCurrentPage)
    void currentPageChanged();

    /// The detection started, ended, or its polled progress changed
    void detectionStateChanged();

    /// The message of the status bar changed (showMessage)
    void messageChanged();

protected:
    virtual void retire() override;

private:
    /// Creates the session at the first call. \returns it exists
    bool ensureSession();

    /// Hands the revision of the tab to the session when the document changed (the first time too)
    void updateRevision();

    /// The defaults stored for the tool (the session takes them at its start)
    void loadDefaults();

    void onSessionRevisionChanged();
    void onSessionPageChanged(qint64 pageIndex);
    void onSessionPagesChanged();
    void onSessionDetectionFinished();
    void onSessionUndoChanged();
    void onDetectionPoll();
    void onCanvasRefusalChanged();
    void onCanvasZoomChanged();
    void onFitPageTriggered();
    void onViewKindChanged();

    /// The page view gets the key of Fit page (the user's own shortcut first): the application installs it only on the
    /// canvas of the document, which the views of the tool hide
    void installCanvasKeys(QWidget* canvas);
    virtual void onShortcutsChanged() override;

    /// The keys of Fit page as the user has them now
    QList<QKeySequence> getFitPageShortcuts() const;
    void onUndoRefused(const QString& reason);

    // The views (WIRE)
    void onCurrentPageChanged();
    void onTableCurrentPageChanged(qint64 pageIndex);
    void onViewStatusTextChanged();

    // The confirm flow (WIRE)
    void onLayerAnswered(pdf::PDFAppPrepareLayerQuestion::Answer answer);
    void onConfirmQueued();

    /// The parent of the dialogs of the tool (the canvas area of the tab, else the window of a zone)
    QWidget* getDialogParent() const;

    // The chain of the detection (WIRE)
    void onNextDetectionQueued();

    /// The next call of the session of the chain (at most MAXIMUM_DETECTION_PAGES pages). \returns its outcome
    PDFOCRPartOutcome startDetectionChunk();

    /// The chain ends (nothing more is started); the detected values stay
    void clearDetectionChain();

    /// The confirm, the status and the tooltip of the confirm button again
    void updateShellState();

    /// The timer runs only while the session detects; the polled values again
    void updateDetectionPoll();

    /// Stage O7, for a screen reader (PDFAppOcrAnnouncer of the canvas zone): the start, the progress, the stop and the
    /// end of a detection
    void updateAnnouncedWork();

    /// The polled progress over the whole chain of the detection
    PDFScanPreparationDetectionProgress getChainProgress() const;

    QPointer<PDFScanPreparationSession> m_session;  ///< A child
    QPointer<QWidget> m_toolbarZone;
    QPointer<QWidget> m_pagesZone;
    QPointer<PDFAppPrepareCanvasHost> m_canvasZone;
    QPointer<PDFAppPreparePageCanvas> m_pageCanvas;
    QPointer<QWidget> m_panelZone;
    PDFAppPrepareUndoTarget* m_undoTarget = nullptr; ///< A child
    QTimer* m_detectionTimer = nullptr;             ///< A child
    PDFOCRRevisionEnvironmentPointer m_environment;
    PDFOCRDocumentFacts m_facts;
    const PDFDocument* m_document = nullptr;        ///< The document of the held revision (identity only)
    quint64 m_documentVersion = 0;
    PDFInteger m_currentPage = -1;
    PDFScanPreparationDetectionProgress m_detectionProgress;
    QString m_message;
    int m_viewKind = 0;                             ///< PDFAppPrepareViewKind the user chose (kept over a new canvas zone)

    // The views of PREPVIEWS (children of the host)
    QPointer<PDFAppPrepareTableView> m_tableView;
    QPointer<PDFAppPrepareResultView> m_resultView;

    // The confirm flow: the question, the answer for the one run it starts, the revision it was asked on
    QPointer<PDFAppPrepareLayerQuestion> m_layerQuestion;   ///< Owned by this GUI (setOwner)
    std::optional<PDFScanPreparation::LayerAction> m_confirmedLayerAction;  ///< Set only while the queued confirm runs the shell
    bool m_isConfirmQueued = false;
    const PDFDocument* m_questionDocument = nullptr;
    quint64 m_questionVersion = 0;
    quint64 m_questionRevision = 0;

    // The chain of the detection
    std::vector<PDFInteger> m_detectionPages;       ///< Every page of the chain, in its order
    size_t m_detectionCursor = 0;                   ///< The first page not asked yet
    int m_detectionTotal = 0;                       ///< The pages of the chain
    int m_detectionDone = 0;                        ///< The pages of the finished calls
    int m_detectionChunk = 0;                       ///< The pages of the call that runs
    quint64 m_detectionRevision = 0;
    bool m_isDetectionQueued = false;               ///< The next call is queued (the chain still runs)
    bool m_isDetectionStopRequested = false;
};

}   // namespace pdf

#endif // PDFAPPTOOLGUI_PREPARESCANS_H
