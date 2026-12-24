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

#ifndef PDFAPPTOOLGUI_OCRBATCH_H
#define PDFAPPTOOLGUI_OCRBATCH_H

#include "pdfdocumenttoolgui.h"
#include "pdfocrbatchjob.h"
#include "pdfocrconfiguration.h"
#include "pdfocrsettings.h"

#include <QPointer>
#include <QStringList>

#include <functional>

class QDialog;
class QTimer;

namespace pdf
{

class PDFOCRRuntime;
class PDFAppFileDialogRequest;
class PDFAppDocumentChoiceDialog;
class PDFAppOcrBatchFileModel;
class PDFAppOcrBatchFilesView;
class PDFAppOcrBatchOutputPanel;
class PDFAppOcrBatchRecognitionPanel;
class PDFAppOcrBatchResultDialog;
class PDFAppOcrBatchToolbar;
enum class PDFAppDocumentChoice;

/// THE TAB OF BATCH RECOGNIZE TEXT (convert.ocr-batch) in the shell of the tools: the frames
/// convert-ocr-batch*. A tab of its own without a document, ONE per window (isSingleOwnTab: a
/// second start activates the open one - two tabs would be two batches over one runtime and two
/// lists that may name the same files).
///
/// THE ZONES (package BATCHTAB; the object names ZONE_* of the skeleton stay): the toolbar actions
/// (PDFAppOcrBatchToolbar: Add files…, Add folder…, remove, clear, the source of the settings of
/// frame 127, Open result), the left panel Output (PDFAppOcrBatchOutputPanel; its zone keeps the name
/// ZONE_FILES of the skeleton), the canvas with the table of the files and the drop zone
/// (PDFAppOcrBatchFilesView), the right panel with the callouts, the progress, Recognition,
/// Settings in use and Batch (PDFAppOcrBatchRecognitionPanel). The zones are views: the state is
/// this GUI's (the settings, the plan, the summary) and the job's (the list); the zones read it when
/// batchStateChanged comes and call the commands below. A zone is made again after a change of the
/// language; it shows the same state.
///
/// THE JOB (PDFOCRBatchJob, the core; pdfocrbatchjob.h is the contract): ONE per tab, a child of
/// this GUI, made when the shell creates the first zone - by the factory of setJobFactory when a
/// test set one (the tests script the job: its functions are virtual), else the real class over
/// the runtime of the application. Its signals are connected with this GUI as the context; the
/// table follows filesChanged / fileChanged (one row per change, the list is never walked).
///
/// THE SETTINGS: one PDFOCRBatchSettings, read at the first zone (PDFOCRSettings::readObject of the
/// scope SCOPE_BATCH, PDFOCRBatchSettings::fromJson - its load rule) and stored as one JSON object at
/// every change (setSettings). The source of the recognition (the last settings of Recognize Text or
/// a saved profile, PDFOCRSettings) is read again for each plan: another tab may have changed it.
///
/// THE PLAN: after a change of the list or of the settings the plan is asked from the event loop
/// (PDFOCRBatchJob::requestPlan; one queued request for any number of changes, an answer made of
/// other settings or another list is dropped); a blocked plan disables the confirm button and shows
/// the callout of frame -blocked. "Start Batch" asks a new plan (the disk may have changed) and goes
/// on when it comes: the question of frame -overwrite when outputs exist and "Skip files…" is off
/// (Cancel / Skip Them = Keep / Overwrite), then PDFOCRBatchJob::start. A second "Start Batch" while
/// the plan is awaited does nothing.
///
/// THE RUN: the shell shows Stop with getStopText ("Stop (2/6)"), Cancel hidden; the progress is
/// polled (PDFOCRBatchJob::getProgress) by a timer that runs only while the job runs; the end comes
/// by finished: the callout of frame -done, the result dialog, "Open result". The confirm button
/// stays disabled until the list or the settings change.
///
/// CLOSING THE TAB DURING THE RUN (frame -close): hasOwnTabCloseQuestion / requestOwnTabClose ask
/// "The batch is running" (the leave flow of the tab, also for the window and the application):
/// "Stop and Close" stops the job and reports Done when it has stopped (at once when it does not
/// run any more), "Continue" reports Refused.
///
/// Opening an output: a PDF in a new tab of the window (PDFAppDocumentActions::openFiles), a folder by
/// the navigator of the tab (PDFAppTab::externalUrlRequested); a test sets setResultOpener (no
/// program is started).
///
/// retire(): the job is stopped (it returns at once; the file in work ends as its contract says)
/// and deleted with the GUI by the deferred deletion; the questions and dialogs belong to this GUI
/// (PDFDeferredDeletion::setOwner) and close unanswered.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolGUIOcrBatch : public PDFDocumentToolGUI
{
    Q_OBJECT

private:
    using BaseClass = PDFDocumentToolGUI;

public:
    explicit PDFAppToolGUIOcrBatch(QObject* parent = nullptr);
    virtual ~PDFAppToolGUIOcrBatch() override;

    /// The object names of the zones (tests, the packages)
    static constexpr const char* ZONE_TOOLBAR = "ocrBatchToolbar";
    static constexpr const char* ZONE_FILES = "ocrBatchFiles";
    static constexpr const char* ZONE_CANVAS = "ocrBatchCanvas";
    static constexpr const char* ZONE_PANEL = "ocrBatchPanel";

    /// The interval of the polling of the progress while the job runs (ms)
    static constexpr int POLL_INTERVAL = 200;

    /// Most folders of one drop: each is scanned after the previous one (PDFOCRBatchJob::requestFolder
    /// takes one at a time); the rest is left out and said
    static constexpr int MAXIMUM_DROPPED_FOLDERS = 64;

    /// Registers or unregisters (a test) the tool with its tab (called by
    /// PDFAppToolGUIOcr::registerOcrTools); called again with the same value it does nothing
    static void registerBatchTools(bool isRegistered);
    static bool isBatchToolRegistered();

    /// The job of a new tab (tests: a scripted job; an empty function = the real job). The factory
    /// gets the runtime of the application and the parent of the job.
    using JobFactory = std::function<PDFOCRBatchJob*(PDFOCRRuntime* runtime, QObject* parent)>;
    static void setJobFactory(JobFactory factory);

    /// What the opener of an output opens
    enum class ResultTarget
    {
        Document,   ///< A PDF in a new tab of the window
        Folder      ///< The folder of an output in the file manager of the system
    };

    /// The opener of the outputs of a test (no tab, no program); an empty function = the application. \returns the
    /// target was opened.
    using ResultOpener = std::function<bool(ResultTarget target, const QString& path)>;
    static void setResultOpener(ResultOpener opener);

    /// The job of the tab (nullptr before the shell created the first zone)
    PDFOCRBatchJob* getJob() const { return m_job.data(); }

    QWidget* getToolbarZone() const { return m_toolbarZone.data(); }
    QWidget* getFilesZone() const { return m_filesZone.data(); }
    QWidget* getCanvasZone() const { return m_canvasZone.data(); }
    QWidget* getPanelZone() const { return m_panelZone.data(); }

    PDFAppOcrBatchToolbar* getToolbarPart() const;
    PDFAppOcrBatchOutputPanel* getOutputPanel() const;
    PDFAppOcrBatchFilesView* getFilesView() const;
    PDFAppOcrBatchRecognitionPanel* getRecognitionPanel() const;

    /// Frame convert-ocr-batch-empty
    static QString getEmptyStatusText();

    /// The status while a folder is read (R13b-6; a text without a frame): the reason of the disabled "Start Batch"
    static QString getFolderScanStatusText();

    // ------------------------------------------------------------------ the state (the zones, the tests)

    /// The settings of the batch (the panels show them)
    const PDFOCRBatchSettings& getSettings() const { return m_settings; }

    /// Takes the settings of the panels: stores them, plans again, tells the zones. Nothing while the
    /// batch is not editable (the job runs)
    void setSettings(const PDFOCRBatchSettings& settings);

    /// The source of the recognition as it was read last (the last settings of Recognize Text or
    /// the profile of the settings)
    const PDFOCRConfiguration& getSourceConfiguration() const { return m_source; }

    /// The settings of a profile are used (the profile of the settings was loaded)
    bool isProfileSource() const { return m_isProfileSource; }

    /// The saved profiles of Recognize Text (read only, the storage of the application; frame 127)
    QStringList getProfileNames() const;
    PDFOCRLoadedProfile loadProfile(const QString& name) const;

    /// The table of the files (a child of this GUI)
    PDFAppOcrBatchFileModel* getFileModel() const;

    /// Why the batch cannot start now: the settings alone, else the plan of the list and the settings
    /// of now (None = it can, or the plan is not known yet)
    PDFOCRBatchBlock getBlock() const;

    /// The files or models of the block of the plan (the callout names them)
    QStringList getBlockNames() const;

    /// The job runs
    bool isRunning() const;

    /// A plan for a start is awaited (a second "Start Batch" does nothing)
    bool isStartAwaited() const { return m_isStartRequested; }

    /// A batch has finished (its summary is kept; "Open result")
    bool hasSummary() const { return m_hasSummary; }
    const PDFOCRBatchSummary& getSummary() const { return m_summary; }

    /// The summary belongs to the list and the settings of now (the callout of frame -done, the confirm
    /// button disabled)
    bool isResultCurrent() const { return m_hasSummary && m_isResultCurrent; }

    /// The progress of the last poll
    const PDFOCRBatchProgress& getLastProgress() const { return m_progress; }

    /// A folder of "Add folder…" or of a drop is being read (the confirm button waits for its files)
    bool isFolderScanned() const { return m_isFolderScanned; }

    /// Counts the model lists of the runtime this GUI has seen (modelsRefreshed): a zone that shows names of the list
    /// makes them again when it changes (R13b-3)
    quint64 getModelListGeneration() const { return m_modelListGeneration; }

    /// The last message of the status bar this GUI gave (an add, a refusal); tests
    const QString& getLastMessage() const { return m_lastMessage; }

    /// The file selected in the table (-1 = none)
    int getSelectedFile() const;

    /// A command of the toolbar is disabled: the reason (empty = enabled)
    QString getAddRefusal() const;
    QString getRemoveRefusal() const;
    QString getClearRefusal() const;
    QString getSourceRefusal() const;
    QString getOpenResultRefusal() const;

    // ------------------------------------------------------------------ the commands (the zones, the tests)

    /// "Add files…" / "Add folder…": the file dialogs of the window (PDFAppFileDialogs, one at a time)
    void requestAddFiles();
    void requestAddFolder();

    /// "Browse…" of the folder of the outputs
    void requestOutputFolder();

    /// Adds files (absolute paths): PDFOCRBatchJob::addFiles; the status bar tells what was added
    void addFiles(const QStringList& files);

    /// Scans a folder (PDFOCRBatchJob::requestFolder, depth DEFAULT_FOLDER_DEPTH); a folder asked while
    /// another one is scanned waits for it
    void addFolder(const QString& folder);

    /// A drop onto the table: the files are added, the folders scanned one after another
    void addDropped(const QStringList& files, const QStringList& folders);

    void removeFile(int index);
    void clearFiles();

    /// The source of the settings of the recognition (frame 127): empty = the last settings of
    /// Recognize Text, else the name of a saved profile
    void chooseSource(const QString& profileName);

    /// "Manage…" of the languages: the language manager of the runtime (false without one)
    bool requestLanguageManager();

    /// "Open result": the result dialog of the last batch again
    void openResult();

    /// A double click of a row: the first output of a finished file (a PDF in a new tab, else its folder)
    void openFileResult(int index);

    /// The selection of the table changed (the toolbar reads its states again)
    void notifySelectionChanged();

    /// The open question of frame -overwrite, of frame -close and the result dialog (nullptr = none)
    QDialog* getOverwriteQuestion() const;
    QDialog* getRunningCloseQuestion() const;
    PDFAppOcrBatchResultDialog* getResultDialog() const;

    // ------------------------------------------------------------------ the shell

    virtual QWidget* createToolActions(QWidget* parent) override;
    virtual QWidget* createLeftPanel(QWidget* parent) override;
    virtual QWidget* createRightPanel(QWidget* parent) override;
    virtual QWidget* createCanvasPage(QWidget* parent) override;

    virtual QString getConfirmText() const override;
    virtual QString getConfirmIconName() const override;
    virtual bool isConfirmEnabled() const override;
    virtual QString getConfirmRefusalReason() const override;
    virtual QString getStatusText() const override;
    virtual QString getOwnTabTitle() const override;
    virtual QString getOwnTabIconName() const override;
    virtual bool isSingleOwnTab() const override;
    virtual bool isUndoShown() const override;
    virtual bool confirmWithoutRun() override;
    virtual bool isOwnRunActive() const override;
    virtual void stopOwnRun() override;
    virtual QString getStopText() const override;
    virtual bool isStopEnabled() const override;
    virtual bool hasOwnTabCloseQuestion() const override;
    virtual PDFAppLeaveResult requestOwnTabClose(PDFAppLeaveFlow* flow) override;
    virtual void retranslate() override;

Q_SIGNALS:
    /// The state the zones show has changed (the settings, the plan, the run, the summary, the
    /// selection); a slot only reads and shows
    void batchStateChanged();

protected:
    virtual void retire() override;

private:
    /// Creates the job at the first call, connects it and reads the settings. \returns it exists
    bool ensureJob();

    /// Reads the stored settings (once)
    void loadSettings();
    void storeSettings();

    /// Reads the source configuration of the settings (the last settings or the profile)
    void loadSource();

    /// The list or the settings have changed: the plan and the result are old, a new plan is queued
    void invalidate();
    void queuePlan();
    void onPlanQueued();

    /// Asks the plan now. \returns the job took the request
    bool requestPlanNow();

    void onFilesChanged();
    void onFileChanged(int index);
    void onFolderScanned(const pdf::PDFOCRBatchFolderScan& scan);
    void onPlanReady(const pdf::PDFOCRBatchPlan& plan);
    void onFinished(const pdf::PDFOCRBatchSummary& summary);
    void onModelsRefreshed();
    void onPollTimeout();

    void onFilesChosen(const QStringList& files);
    void onFolderChosen(const QString& folder);
    void onOutputFolderChosen(const QString& folder);

    /// The start after its plan came
    void continueStart(const PDFOCRBatchPlan& plan);
    void askOverwrite(const PDFOCRBatchPlan& plan);
    void onOverwriteAnswered(pdf::PDFAppDocumentChoice choice);
    void startBatch(const PDFOCRBatchPlan& plan, PDFOCRBatchExisting existing);

    void onCloseAnswered(pdf::PDFAppDocumentChoice choice);
    void finishCloseStep(bool isAccepted);

    void showResultDialog();
    void onResultAnswered(int code);

    /// Opens an output (a PDF in a tab, a folder in the file manager). \returns it was opened
    bool openOutput(ResultTarget target, const QString& path);

    /// The plan answers the list and the settings of now
    bool isPlanCurrent(const PDFOCRBatchPlan& plan) const;

    /// R13b-4: a requested start whose list or settings changed before its plan came is ended (with a message)
    void endChangedStartRequest();

    /// The file of the last plan for the file \p index, when that plan is of the list of now (nullptr = none)
    const PDFOCRBatchPlanFile* findPlanFile(int index) const;

    /// The parent widget of the dialogs (a zone of the tab; nullptr = none)
    QWidget* getDialogParent() const;

    /// A message of the status bar for a moment
    void showMessage(const QString& text);

    /// Says the change of the state to the shell and the zones (the last call)
    void notifyStateChanged();

    /// Stage O7, for a screen reader (PDFAppOcrAnnouncer of the canvas zone): the start, the progress, the stop and the end
    void updateAnnouncedWork();

    QPointer<PDFOCRBatchJob> m_job;     ///< A child
    QPointer<PDFAppOcrBatchFileModel> m_model;  ///< A child
    QPointer<QTimer> m_pollTimer;       ///< A child
    QPointer<QWidget> m_toolbarZone;
    QPointer<QWidget> m_filesZone;
    QPointer<QWidget> m_canvasZone;
    QPointer<QWidget> m_panelZone;
    QPointer<PDFAppOcrBatchToolbar> m_toolbarPart;
    QPointer<PDFAppOcrBatchOutputPanel> m_outputPanel;
    QPointer<PDFAppOcrBatchFilesView> m_filesView;
    QPointer<PDFAppOcrBatchRecognitionPanel> m_recognitionPanel;

    PDFOCRBatchSettings m_settings;
    PDFOCRConfiguration m_source;
    bool m_isProfileSource = false;
    bool m_isSettingsLoaded = false;

    // The plan
    bool m_isPlanQueued = false;
    bool m_isPlanPending = false;       ///< A request is with the job
    PDFOCRBatchSettings m_requestedSettings;
    quint64 m_requestedGeneration = 0;
    bool m_hasPlan = false;             ///< m_plan answers the list and the settings of now
    PDFOCRBatchPlan m_plan;
    bool m_isStartRequested = false;    ///< The plan of a start is awaited
    quint64 m_startGeneration = 0;      ///< The list of the press of the awaited start (R13b-4)
    PDFOCRBatchSettings m_startSettings;    ///< The settings of the press of the awaited start (R13b-4)
    QString m_planRefusal;              ///< Why the job refused the last request of a plan (empty = it took it)
    quint64 m_modelListGeneration = 0;  ///< modelsRefreshed seen (R13b-3)

    // The run and its end
    PDFOCRBatchProgress m_progress;
    bool m_hasSummary = false;
    bool m_isResultCurrent = false;
    PDFOCRBatchSummary m_summary;
    int m_summaryFileCount = 0;
    QString m_skippedPath;              ///< The one skipped file of the summary (the text of the dialog)
    QString m_skippedMessage;

    // The list
    QStringList m_pendingFolders;       ///< Folders of a drop waiting for the scan of the previous one
    bool m_isFolderScanned = false;
    QPointer<PDFAppFileDialogRequest> m_fileRequest;

    // The questions and the dialog
    QPointer<PDFAppDocumentChoiceDialog> m_overwriteQuestion;
    PDFOCRBatchPlan m_questionPlan;
    QPointer<PDFAppDocumentChoiceDialog> m_closeQuestion;
    QPointer<PDFAppLeaveFlow> m_closeFlow;
    bool m_isCloseAfterStop = false;    ///< "Stop and Close": the step is reported when the job has stopped
    QPointer<PDFAppOcrBatchResultDialog> m_resultDialog;

    QString m_lastMessage;
};

}   // namespace pdf

#endif // PDFAPPTOOLGUI_OCRBATCH_H
