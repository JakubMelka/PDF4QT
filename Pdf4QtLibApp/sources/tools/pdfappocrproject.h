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

#ifndef PDFAPPOCRPROJECT_H
#define PDFAPPOCRPROJECT_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrcontributions.h"
#include "pdfglobal.h"
#include "pdfocrparts.h"
#include "pdfocrprojectjob.h"

#include <QCoreApplication>
#include <QDialog>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QString>

#include <vector>

class QMenu;

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFKeyValueList;

/// Frame convert-ocr-project-mismatch (107): the opened project does not fully fit the document -
/// the file and its time, the facts (matching pages, different content, not in the document) and
/// the three choices. The code of QDialog::finished is the choice (Cancel = QDialog::Rejected).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrProjectMismatchDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    /// The codes of finished
    enum Code
    {
        Cancel = QDialog::Rejected,
        LoadAll = 2,        ///< "Load All for Review/Export"
        LoadMatching = 3    ///< "Load Matching Pages Only"
    };

    static constexpr int WIDTH = 620;

    explicit PDFAppOcrProjectMismatchDialog(const PDFOCRProjectMatch& match, QWidget* parent);
    virtual ~PDFAppOcrProjectMismatchDialog() override;

    QPushButton* getCancelButton() const { return m_cancelButton.data(); }
    QPushButton* getLoadAllButton() const { return m_loadAllButton.data(); }
    QPushButton* getLoadMatchingButton() const { return m_loadMatchingButton.data(); }
    PDFKeyValueList* getFacts() const { return m_facts.data(); }

    /// "The project does not fully match the opened document"
    static QString getTitle();

    /// "Project_Report_2026.ocrproj · saved Oct 4, 2026, 4:20 PM" (the time only when it is known)
    static QString getSubtitle(const PDFOCRProjectMatch& match);

    /// "Pages with different content can be loaded for review and export only; they cannot be written into this PDF."
    static QString getNoteText();

    /// The rows of the facts (key, value): matching pages always, the other two when they have a page
    static std::vector<std::pair<QString, QString>> getFactRows(const PDFOCRProjectMatch& match);

    /// The reason of a disabled "Load Matching Pages Only" (no page matches; empty = enabled)
    static QString getNoMatchingPagesText();

private:
    void onLoadAllClicked();
    void onLoadMatchingClicked();

    QPointer<PDFKeyValueList> m_facts;
    QPointer<QPushButton> m_cancelButton;
    QPointer<QPushButton> m_loadAllButton;
    QPointer<QPushButton> m_loadMatchingButton;
};

/// THE OCR PROJECT FOR ONE OPEN TOOL (stage O4, package PROJECT; frames 104, 106 - 109, 111, 116): the
/// items "Open project…" and "Save project…" of the menu point Project, the questions, the save of
/// the leave, the status texts. A child of the workspace (created by the first caller, found again
/// by its object name, as the rerun part of O3), so a menu item has a receiver that outlives its
/// menu; it owns the project job of the tool (PDFOCRProjectJob, a child, on the state of the
/// workspace).
///
///  - SAVE (askSave): the gate first - PDFOCRProjectRules::getSaveGuard (the permission CopyContent,
///    coordinator's decision 5; nothing runs); a refusal is shown, the item is disabled with the
///    reason. An encrypted document asks frame 109 before the file dialog. The file dialog proposes
///    the file of the project of the session, else the name of the document with ".ocrproj" in its
///    folder; a name without the extension gets it - and when that file exists the dialog is asked
///    again with it (only the dialog replaces a file). The job writes off the thread; its end sets
///    the status text of frame 104 ("Project saved: … · 43 pages, 3 with corrections") or shows the
///    failure with the file and its reason (a dialog and the status text; the work stays unsaved).
///  - OPEN (askOpen; also "Open Project…" of frame 116 - no engine and no result needed): refused with
///    the reason while something runs; frame 106 first when PDFOCRDocumentState::hasUnsavedWork
///    (Cancel / Discard and Open / Save Project… - the open goes on only after a save that was
///    written); the file dialog with both extensions; the job reads and validates off the thread;
///    a refused file is shown with its reason; a match that is not whole asks frame 107 (Cancel / Load
///    All for Review/Export / Load Matching Pages Only); the load is ONE call of the job. The status
///    of frame 108, the counts of dropped regions and page settings and a replaced engine follow.
///  - THE LEAVE (frame 111): startLeaveSave is the one entry PDFAppToolGUIOcr::
///    applyCloseQuestionAction calls; it shows the "saving" dialog at once (getLeaveSaveDialog - the
///    dialog askIncompleteClose returns, the shell waits for it) and runs the save on top of it (109,
///    the file dialog, the job). The end closes the dialog - accepted when the project was written,
///    rejected otherwise - and emits leaveSaveFinished (the GUI calls closeAfterQuestion for Saved).
///    Its Cancel (or Esc) cancels the save. getLeaveSaveGuard tells whether the question may offer
///    "Save Project…" at all.
///  - Each answer is honored as chosen. A new revision closes an open question unanswered (nothing is
///    loaded or saved by it); a running request is canceled by the job itself.
///
/// Lifetime: the dialogs are parented to the window and owned by the part (setOwner, their answer
/// comes to its member slots); the file dialogs are requests of the part; the state and the job's
/// signals are connected with the part as the context. The destructor touches nothing. Emits last.
/// GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrProjectPart : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrProjectPart(PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrProjectPart() override;

    static constexpr const char* OBJECT_NAME = "ocrProjectPart";

    /// The end of a save of the leave
    enum class LeaveSaveResult
    {
        Saved,      ///< The project was written: the tool may close
        Canceled,   ///< The user canceled (109, the file dialog, Cancel of the "saving" dialog) or a new revision
        Failed      ///< The file could not be written (shown with its reason)
    };
    Q_ENUM(LeaveSaveResult)

    /// The part of the workspace (created as its child at the first call); nullptr without a
    /// workspace or after its end
    static PDFAppOcrProjectPart* get(PDFAppOcrWorkspace* workspace);

    /// Registers the items of the menu point Project and the tool contribution (the parent of the
    /// dialogs) - called by PDFAppToolGUIOcr::registerParts (WIRE)
    static void registerPart();

    /// The widget whose window parents the dialogs (the tool contribution sets the canvas)
    void setDialogParent(QWidget* widget);

    PDFOCRProjectJob* getJob() const { return m_job; }

    /// A project may be saved / opened now (the reason of a refusal; also while a flow of the part
    /// runs)
    PDFOCRPartOutcome getSaveGuard() const;
    PDFOCRPartOutcome getOpenGuard() const;

    /// "Save project…" (see the class); \returns the refusal, which was shown, or Done (started)
    PDFOCRPartOutcome askSave();

    /// "Open project…" and "Open Project…" of frame 116 (see the class); \returns the refusal or Done
    PDFOCRPartOutcome askOpen();

    /// Opens \p fileName as askOpen does, without its file dialog (a double click on a project,
    /// PDFAppOcrProjectOpener). Starts from the event loop.
    void openFile(const QString& fileName);

    /// The project \p fileName waits for Recognize Text of \p document: a tool open in \p tab opens it,
    /// otherwise the tool takes it when it starts (takeRequestedFile)
    static void requestFile(PDFAppDocument* document, const QWidget* tab, const QString& fileName);

    /// The project, which waits for the tool of \p document (empty = none); it is given once
    static QString takeRequestedFile(PDFAppDocument* document);

    /// The save of the leave (frame 111, see the class); \returns Done (the "saving" dialog is shown)
    /// or the refusal (nothing is shown: the gate, something runs)
    PDFOCRPartOutcome startLeaveSave(QWidget* dialogParent);

    /// The "saving" dialog of the running save of the leave (nullptr = none)
    QDialog* getLeaveSaveDialog() const { return m_leaveDialog.data(); }

    /// The gate of "Save Project…" of the leave question (the workspace's part; Refused without one)
    static PDFOCRPartOutcome getLeaveSaveGuard(PDFAppOcrWorkspace* workspace);

    /// A flow of the part runs (a question, a file dialog, a request of the job)
    bool isBusy() const { return m_step != Step::None; }

    /// The open question or failure dialog of the part (106, 107, 109, a failure; nullptr = none)
    QDialog* getDialog() const { return m_dialog.data(); }

    /// The status text of the last end (frames 104, 108); empty = none
    QString getStatusText() const { return m_statusText; }

    // ------------------------------------------------------------------ the texts

    /// Frame 104: the items and their second lines (the text and the tooltip of the action)
    static QString getOpenText();
    static QString getOpenDescription();
    static QString getSaveText();
    static QString getSaveDescription();

    /// Frame 106
    static QString getUnsavedTitle();
    static QString getUnsavedText();

    /// Frame 109
    static QString getEncryptedTitle();
    static QString getEncryptedText();

    /// Frame 104: "Project saved: Project_Report_2026.ocrproj · 43 pages, 3 with corrections"
    static QString getSavedStatus(const PDFOCRProjectSaveReport& report);

    /// Frame 108: "Project loaded: 48 pages · pages 3, 8 and 12 have different content and are for
    /// review and export only" (the second part only with such pages)
    static QString getLoadedStatus(int pages, const std::vector<PDFInteger>& changedPages);

    /// No frame: "3 regions and 1 page setting of the project do not fit this document and were left
    /// out" (empty without any)
    static QString getDroppedText(int regions, int pageSettings);

    /// No frame (R12c-2): "2 pages of the project have too many words and redactions to check: the marks of their
    /// words under the redactions were left out"
    static QString getDroppedRedactionMarksText(int pages);

    /// No frame: the engine of the project is not installed ("tesseract" -> the first available one)
    static QString getEngineReplacedText(const QString& projectEngineId, const QString& engineId);

    /// No frame (R12b-15): the status while a project is read and while it is written ("Opening the OCR
    /// project…" / "Saving the OCR project…"; no percentage)
    static QString getOpeningStatus();
    static QString getSavingStatus();

    /// No frame (R12b-9): the file chosen in a file dialog a new revision left waiting is not used
    static QString getFileNotUsedText();

    /// No frame (J-2): the reason of getSaveGuard while a save of the part runs (its question 109, its file dialog, its
    /// write) - "Not available while the OCR project is being saved"
    static QString getSavingBusyText();

    /// No frame (R12c-7): a new revision closed 106, 106 again, 107, 109 or ended a running open - the transient
    /// message of the host
    static QString getClosedByRevisionText();

    /// No frame (R12c-6): "Save Project…" of 106 asked before the load saved into the file being opened - the status
    /// after the saved status of frame 104 (the file is not loaded again)
    static QString getSavedIntoOpenedFileText();

    /// No frame: the failure dialogs and the "saving" dialog of the leave
    static QString getSaveFailedTitle();
    static QString getOpenFailedTitle();
    static QString getSavingTitle();
    static QString getSavingChooseText();
    static QString getSavingWriteText(const QString& fileName);

    /// The file the save dialog proposes: the project of the session (with ".ocrproj"), else the
    /// document's name with ".ocrproj" in its folder, else "document.ocrproj"
    static QString getProposedFileName(const QString& projectFileName, const QString& documentFileName);

Q_SIGNALS:
    /// getStatusText has changed
    void statusTextChanged();

    /// The save of the leave has ended (its dialog closed before); emitted last
    void leaveSaveFinished(pdf::PDFAppOcrProjectPart::LeaveSaveResult result);

private:
    friend class PDFAppOcrProjectMenuItems;

    /// What the part does now
    enum class Step
    {
        None,
        AskUnsaved,         ///< Frame 106
        AskUnsavedBeforeLoad,   ///< Frame 106 again: the work changed while the project was opened (R12a-2)
        AskEncrypted,       ///< Frame 109
        ChooseSaveFile,
        Saving,             ///< The job writes
        ChooseOpenFile,
        Opening,            ///< The job reads
        AskMismatch         ///< Frame 107
    };

    /// Why a save runs
    enum class SavePurpose
    {
        Plain,              ///< "Save project…"
        BeforeOpen,         ///< "Save Project…" of frame 106: the open goes on after it
        BeforeLoad,         ///< "Save Project…" of frame 106 asked again before the load: the load goes on after it
        Leave               ///< Frame 111
    };

    void onOpenTriggered();
    void onSaveTriggered();
    void onOpenQueued();
    void onOpenFileQueued();
    void onSaveQueued();
    void onLeaveStartQueued();
    void onUnsavedAnswered(pdf::PDFAppDocumentChoice choice);
    void onEncryptedAnswered(pdf::PDFAppDocumentChoice choice);
    void onMismatchAnswered(int code);
    void onFailureAnswered(pdf::PDFAppDocumentChoice choice);
    void onLeaveDialogAnswered(int code);
    void onSaveFileChosen(const QString& fileName);
    void onOpenFileChosen(const QString& fileName);
    void onJobSaved(const pdf::PDFOCRPartOutcome& outcome);
    void onJobOpened();
    void onRevisionChanged();

    /// The open of \p fileName (empty = the file dialog chooses it)
    PDFOCRPartOutcome startOpen(const QString& fileName);

    /// The save after its gate and the question of an encrypted document
    void beginSave(SavePurpose purpose);
    void chooseSaveFile(const QString& proposedFileName);
    void chooseOpenFile();

    /// The end of a save (the leave and the open after it continue here; a failure is shown with
    /// \p failureReason; the last call)
    void finishSave(LeaveSaveResult result, const QString& failureReason);

    /// The load of the choice (the last call). R12a-2: when the work changed since the question of
    /// frame 106 (or since the open needed none) and is unsaved, frame 106 is asked again first.
    void load(PDFOCRProjectLoadChoice choice);
    void loadNow(PDFOCRProjectLoadChoice choice);
    void onUnsavedBeforeLoadAnswered(pdf::PDFAppDocumentChoice choice);

    /// Frame 106 (the question of the work the project replaces) with its three choices
    void askUnsaved(Step step, void (PDFAppOcrProjectPart::*slot)(PDFAppDocumentChoice));

    /// The flow has ended
    void endFlow();

    /// A failure with its reason: the status text and a dialog (the last call)
    void showFailure(const QString& title, const QString& reason);

    /// A refusal: the transient message of the host (the last call)
    void showRefusal(const PDFOCRPartOutcome& outcome);

    void setStatusText(const QString& text);

    /// The status of a read or a write ends (getOpeningStatus / getSavingStatus is cleared; other texts stay)
    void clearBusyStatus();
    QWidget* getDialogParent() const;
    PDFOCRDocumentState* getState() const;

    /// The question of the document (106, 109, a failure), shown and owned by the part
    void askChoice(PDFAppDocumentChoiceDialog* dialog, void (PDFAppOcrProjectPart::*slot)(PDFAppDocumentChoice));

    QPointer<PDFAppOcrWorkspace> m_workspace;
    PDFOCRProjectJob* m_job = nullptr;          ///< A child
    QPointer<QWidget> m_dialogParent;
    QPointer<QWidget> m_menuWindow;             ///< The window of the menu of the last item
    QPointer<QDialog> m_dialog;                 ///< The question or the failure of the part (owned by the part)
    QPointer<PDFAppCardDialog> m_leaveDialog;   ///< The "saving" dialog of the leave (owned by the part)
    Step m_step = Step::None;
    SavePurpose m_savePurpose = SavePurpose::Plain;
    QString m_requestedFileName;                ///< The file of the running open, which was not chosen by the dialog
    QString m_queuedFileName;                   ///< The file of openFile until the event loop runs
    bool m_isOpenQueued = false;
    bool m_isSaveQueued = false;
    bool m_isClosingLeaveDialog = false;        ///< The part closes the "saving" dialog itself
    quint64 m_openChangeCount = 0;              ///< PDFOCRDocumentState::getRecordChangeCount when the open was asked about (R12a-2)
    PDFOCRProjectLoadChoice m_pendingLoadChoice = PDFOCRProjectLoadChoice::MatchingPagesOnly;   ///< The load waiting for frame 106 asked again
    QPointer<QObject> m_answer;                 ///< The answer object of the tracked dialog (R12b-8: only its answer counts)
    Step m_droppedFileStep = Step::None;        ///< A file dialog left waiting by a new revision (R12b-9: its file is refused with the reason)
    QString m_statusText;
};

/// The items "Open project…" and "Save project…" of the menu point Project (frame 104, order
/// ORDER: before the item of the removal of the text layer, which WIRE places after them)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrProjectMenuItems : public PDFAppOcrMenuContribution
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrProjectMenuItems)

public:
    static constexpr int ORDER = 400;

    virtual int getOrder() const override { return ORDER; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;
};

/// The parent of the dialogs of each open tool for its project part (PDFAppOcrToolContribution)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrProjectTool : public PDFAppOcrToolContribution
{
public:
    virtual void attach(const PDFAppOcrToolParts& parts) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRPROJECT_H
