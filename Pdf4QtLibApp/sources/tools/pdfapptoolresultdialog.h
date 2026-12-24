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

#ifndef PDFAPPTOOLRESULTDIALOG_H
#define PDFAPPTOOLRESULTDIALOG_H

#include "pdfappglobal.h"
#include "pdfapptoolresultwriter.h"
#include "pdfappworkspace.h"

#include "pdfcomponentbadges.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfdocumenttool.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"

#include <QPointer>
#include <QString>
#include <QWidget>

#include <map>

#include <QCheckBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>

class QButtonGroup;
class QVBoxLayout;

namespace pdf
{

class PDFAppContext;
class PDFAppDocumentTab;
class PDFAppFileDialogRequest;
class PDFAppTab;
class PDFAppToolCallout;
class PDFAppToolChooserDialog;
class PDFDocumentToolCatalogEntry;
class PDFDocumentToolRunner;

/// The folder of a written file (809:140625): one line, a long path elided in the
/// middle by its folders (TextKind::Path: the root and the last folder stay), the
/// whole path in its tooltip
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolPathLabel : public PDFLabel
{
    Q_OBJECT

private:
    using BaseClass = PDFLabel;

public:
    explicit PDFAppToolPathLabel(QWidget* parent);
    virtual ~PDFAppToolPathLabel() override;

    /// The whole path in the native notation
    const QString& getPath() const { return m_path; }
    void setPath(const QString& path);

protected:
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    void updateText();

    QString m_path;
};

/// One choice of the result dialog (Figma option-tab 312:7393, option-copy 312:7400):
/// a card of the radius 10 with a radio button, an optional tag, a description and the
/// controls of the choice, which are shown only when it is selected. The selected card
/// has the border border/focus and the fill bg/accent 13 % over bg/surface. A click
/// anywhere on the card selects it.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolResultOption : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppToolResultOption(QWidget* parent);
    virtual ~PDFAppToolResultOption() override;

    /// Geometry of the frames
    static constexpr int RADIUS = 10;
    static constexpr int PADDING_H = 13;        ///< Padding 12 + the border
    static constexpr int PADDING_V = 11;        ///< Padding 10 + the border
    static constexpr int DETAIL_INDENT = 26;    ///< The radio 18 and its gap 8
    static constexpr int DETAIL_SPACING = 8;
    static constexpr int DESCRIPTION_LINE = 16; ///< The line of the description on every page (312:7399, 339:10300, 378:4336, 438:14342, 438:16073)

    QRadioButton* getRadioButton() const { return m_radioButton; }
    PDFTag* getTag() const { return m_tag; }

    /// Texts of the option
    void setTexts(const QString& title, const QString& description);
    QString getDescription() const;

    /// Tag "Recommended" of the preselected choice (empty = no tag)
    void setTagText(const QString& text);

    /// Layout of the controls shown only when the option is selected
    QVBoxLayout* getControlsLayout() const { return m_controlsLayout; }

    /// The option is selected (its radio button is checked)
    bool isSelected() const;

Q_SIGNALS:
    /// The selection has changed, the size of the option too
    void selectionChanged();

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;

private:
    void onRadioToggled(bool checked);

    QPointer<QRadioButton> m_radioButton;
    QPointer<PDFTag> m_tag;
    QPointer<PDFAppParagraph> m_description;
    QPointer<QWidget> m_controls;
    QPointer<QVBoxLayout> m_controlsLayout;
};

/// What the result dialog shows (data of one finished run of a tool)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolResultInput
{
public:
    /// The tool (never null): its title, preselected choice, signature impact, successors
    const PDFDocumentToolCatalogEntry* tool = nullptr;

    /// Result of the run (status Success)
    PDFDocumentToolResult result;

    QString title;              ///< Title of the head; empty = "<Tool> finished" (312:7380). A tool may say more ("Pages rotated", 389:21590)
    QString subtitle;           ///< Subtitle of the head; empty = by the kind of the result
    QString statusText;         ///< Message of the status bar; empty = by the kind of the result. A tool may say more ("Hidden data removed – choose what to do with the result", 438:14342)
    QString fileDescription;    ///< Description of Save as a file of an export ("The text is written to a new .txt file. …", 339:10300)
    QString fileConfirmText;    ///< Button of Save as a file of an export ("Save Text", 339:10323) and of the file only (FileOnly, "Save Signed Copy")
    QString fileOpenText;       ///< The check box of the file only (FileOnly: "Open the signed copy in a new tab", 434:9276; "Open the redacted copy in a new tab", 437:13887); empty = "Open the file in a new tab"
    bool isFileOpenChecked = true;  ///< The check box of the file only is checked at the start (FileOnly)
    QString initialFolder;      ///< The folder offered first, when the runner has no snapshot with a file (an export of a result kept in the tool, PDFDocumentToolShell::openExportDialog); empty = the documents of the user
    QString previousToolId;     ///< Tool, after whose result this one ran (the pair of the suggestions)
    QString reportText;         ///< Report of the run for the clipboard: the link Copy report in the head, empty = no link (Optimize Structure 303:5373, see the tool)
    QPointer<QWidget> scrimTarget;  ///< The covered widget: the canvas of the tool (312:7373); null = the body of the window
    QPointer<PDFAppTab> anchorTab;  ///< A new tab of the result goes after this tab (the own tab of a tool, plan of step 2 of phase 2, 4.5); null = after the tab of the input document
    bool isResultInThisTab = false; ///< PDFDocumentToolGUI::isResultInThisTab: a new document replaces the own tab - "Open in this tab" and "Save as a file" then opened in this tab (336:3572, R16)

    /// A changed document, which the tool allows only as a copy (Recognize Text: a document, which declares PDF/A -
    /// owner 2026-12-17, frame convert-ocr-apply-done-pdfa): Keep and Overwrite are not offered, as for a certified
    /// document whose certification the run removed, and the amber warning says the reason by these texts; empty
    /// copyOnlyText = the rules of the dialog alone
    QString copyOnlyTitle;
    QString copyOnlyText;

    /// The warnings of the result (review of the manual, D6-1): the amber callout above the facts, one line each.
    /// The shell fills them by \p takeWarnings before the GUI of the tool fills the input; the GUI may leave out one
    /// which the dialog says elsewhere, and add its title and what to do (\p warningNote, after the last warning)
    QStringList warnings;
    QString warningTitle;           ///< Title of the callout; empty = "Check the result"
    QString warningNote;            ///< What the user can do about the warnings; empty = none
    bool isWarningResult = false;   ///< The badge of the head is the amber warning instead of the green check

    /// Takes the warnings from the steps of \p result (PDFDocumentToolStep::State::Warning), each text once
    void takeWarnings();
};

/// The decision of the user in the result dialog
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolResultOutcome
{
public:
    enum class Action
    {
        Discarded,      ///< Discard result, Esc: nothing has happened (also the document or the tab went away)
        Kept,           ///< Keep in this tab: one undo step
        CopySaved,      ///< Save as a copy: the file is written
        Overwritten,    ///< Overwrite the original file: the file is written, one undo step
        OpenedInNewTab, ///< Open in a new tab: a new unsaved document
        OpenedInThisTab, ///< Open in this tab (336:3572): the new unsaved document replaces the own tab of the tool (newDocumentData)
        FileSaved,      ///< Save as a file: the file is written (with isResultInThisTab it then replaces the own tab of the tool)
        CopiedToClipboard, ///< Copy to clipboard
        Closed,         ///< An analysis: nothing to decide
        Rerun,          ///< The document has changed: the tool runs again, the runner reports its new result (the shell opens the dialog again)
        Retry           ///< Retry N Files / Choose Folder… of the written files (339:7293, K4.11, R4-20): the shell runs the tool again only for retryFileNames (PDFDocumentToolFileOutput::PARAMETER_ONLY_OUTPUTS), into retryFolder when it is set
    };

    Action action = Action::Discarded;
    QStringList retryFileNames;     ///< Retry: the names of the files, which are written again (the failed files of the run)
    QString retryFolder;            ///< Retry: the other folder of Choose Folder…, empty = the folder of the run
    QString filePath;               ///< Written file
    QString continueToolId;         ///< The tool chosen by Then continue with (empty = none)
    QString continueDocumentId;     ///< The document it runs on: the document of the tab, the opened copy or the new tab (F11); empty = none
    bool isOpenFolderRequested = false;  ///< Open the folder afterwards (an export): the page asks the navigator, which checks the address
    bool isFileOpenRequested = false;   ///< FileSaved of the export of an analysis with its check box checked ("Open the report when it is saved", 484:18811): the GUI of the tool opens filePath (PDFDocumentToolGUI::onExportDecided)
    QByteArray newDocumentData;     ///< OpenedInThisTab: the bytes of the new document, which replaces the own tab
    QString newDocumentTitle;       ///< OpenedInThisTab: its title (the suggested name)
    bool isFileOpenedInThisTab = false; ///< FileSaved with isResultInThisTab: the written file (filePath) replaces the own tab

    /// The result was accepted: the tool counts as used
    bool isAccepted() const { return action != Action::Discarded && action != Action::Rerun; }
};

/// The result dialog of every tool (plan of the first batch, chapters 1.1 and 4; Figma
/// 296:2761, 316:7293, 339:9601, 378:3674, 389:21590, 303:4897, 438:14342, 438:16073). It
/// is always modal (owner answer D) and covers the canvas of the tool; in a window too
/// small for the card it covers the body of the window and its body scrolls.
///
/// The kind of the dialog comes from the result:
///  - a changed document (ChangeDocument): Keep in this tab, Save as a copy, Overwrite
///    the original file, Then continue with;
///  - a new document (NewDocument): Open in a new tab, Save as a file, Then continue with;
///  - a file of the result (Files): Save as a file, Copy to clipboard of a text, no Then
///    continue with (K20);
///  - nothing to write (Analysis): only the facts and the button Close.
///
/// The rules of the choices are in one place, \p getChoices: a signed document with a
/// tool of the impact LostCopyOnly offers only Save as a copy with the amber warning
/// (O31, chapter 4); a document without a file has no Overwrite (F5), a locked one neither
/// Keep nor Overwrite. The choice preselected by the catalog has the tag Recommended. A
/// changed document of a display version of an XFA form cannot be written at all (F5, the
/// shell does not run such a tool): its dialog says so and offers only Close.
///
/// The dialog holds the blocking operation of the runner until its close (F2): the
/// operation ends just before the commit. A write error leaves everything in the dialog
/// (316:7293, K5), an existing file asks by the state Replace File inside of the
/// dialog (tools.md 9.3 point 11). The tool is recorded as used, when the result is
/// accepted. Everything ends by one signal \p decided; the dialog deletes itself. A
/// lost document or a deleted runner closes the dialog without a decision (F2).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolResultDialog : public PDFMessageBox
{
    Q_OBJECT

private:
    using BaseClass = PDFMessageBox;

public:
    /// Width of the card (312:7374)
    static constexpr int CARD_WIDTH = 520;

    /// Smallest width of the card in a narrow window
    static constexpr int MINIMUM_CARD_WIDTH = 360;

    /// Space kept around the card over the covered widget
    static constexpr int HOST_MARGIN = 8;

    /// Smallest height of the scrolled part of a low window
    static constexpr int MINIMUM_BODY_HEIGHT = 96;

    /// Most warnings of the result in its callout, the others are counted (the body scrolls)
    static constexpr int MAXIMUM_WARNINGS = 50;

    /// Most rows of the search of Another tool…
    static constexpr int MAXIMUM_CHOOSER_ROWS = 12;

    /// Most reasons of the left out inputs in the callout of a partial result
    static constexpr int MAXIMUM_LEFT_OUT_REASONS = 5;

    /// A choice of the dialog
    enum class Choice
    {
        Keep,       ///< Keep in this tab
        Copy,       ///< Save as a copy
        Overwrite,  ///< Overwrite the original file
        NewTab,     ///< Open in a new tab
        File,       ///< Save as a file
        Clipboard   ///< Copy to clipboard
    };

    /// Kind of the result the dialog decides about
    enum class ResultKind
    {
        ChangeDocument,
        NewDocument,
        Files,
        Analysis,
        WrittenFiles,   ///< Files written by the tool itself (R3 of the plan of step 3 of phase 2, 383:11374: Files, Folder, Size, Open the files in new tabs, Close, Open Folder; stopped 403:29978: Written, Not written, Folder, Delete Written Files, Close, Open Folder); no Then continue with (9.3 point 12)
        FileOnly        ///< Only a new file, the open document stays as it is (PDFDocumentToolCatalogEntry::isFileOnlyResult - Sign with Certificate, Add Timestamp, Redact Content; tools.md 9.3 point 11, plan of step 6 of phase 2, 1 point 6): no choices, the name of the file, its folder with Browse…, the check box Open the … copy in a new tab (PDFAppToolResultInput::fileOpenText), the states Replace File and of a write error, the refusal of a file open in a tab. The verified bytes of the run are saved (PDFDocumentToolOutputDocument::writtenData, PDFAppToolResultWriter::writeFileOnly), never a written document. Then continue with only after a tool, which offers successors (Redact; Q6.16: a chosen tool checks and locks the check box, the tool runs on the opened copy)
    };

    /// Most files opened by "Open the files in new tabs" (plan 4.2: more = "Opens the first 20 files")
    static constexpr int MAXIMUM_OPENED_FILES = 20;

    /// What the document allows
    class DocumentState
    {
    public:
        bool hasFile = true;        ///< The document has a file (not Edit a Copy, not an attachment from the memory)
        bool isSigned = false;      ///< The document has a signed signature field
        bool isLocked = false;      ///< The document is locked
        bool isOnlyCopyWritable = false;    ///< PDFAppDocumentFileWriter::isOnlyCopyWritable: its file is damaged
        bool isCertificationRemoved = false; ///< PDFAppToolResultWriter::isCertificationRemoved of the result: only a copy written whole (Q12, R10)
        bool isCopyOnlyByTool = false;      ///< PDFAppToolResultInput::copyOnlyText of the tool is set: only a copy
        bool isTextOutput = true;           ///< The files of the result are texts: the clipboard is a choice (a sound is not, review of the manual, D5-1)
    };

    /// Kind of the dialog of a result
    static ResultKind getResultKind(const PDFDocumentToolResult& result);

    /// Kind of the dialog of a result of the output of a run: a new document of a tool, whose result is
    /// only a file (PDFDocumentToolCatalogEntry::isFileOnlyResult), is FileOnly; the export of an analysis
    /// (isAnalysisExport) is FileOnly too; else getResultKind
    static ResultKind getResultKind(const PDFDocumentToolOutputTraits& tool, const PDFDocumentToolResult& result);

    /// The result is the export of an analysis (plan of step 7 of phase 2, 4.1, R7-13; 480:15368, 478:15674,
    /// 484:18811): the output of the run is an analysis and the result is one file of data, no document. The
    /// dialog is the one of the file only (FileOnly, no third variant): the name with the extension of the file,
    /// its folder, Browse…, Replace File, the write error, Discard / Save File; the check box only with a text
    /// of the tool (PDFAppToolResultInput::fileOpenText, "Open the report when it is saved" - the outcome asks
    /// the GUI to open the file, isFileOpenRequested); no Then continue with (owner answer Q7.15).
    static bool isAnalysisExport(const PDFDocumentToolOutputTraits& tool, const PDFDocumentToolResult& result);

    /// The dialog is the export of an analysis (isAnalysisExport)
    bool isExport() const { return m_isExport; }

    /// The offered choices in the order of the dialog (the rules of O31, F5); \p tool are the
    /// values of the output of the run (RB3 a of step 3b), a catalog entry gives its row
    static std::vector<Choice> getChoices(const PDFDocumentToolOutputTraits& tool, ResultKind kind, const DocumentState& state);

    /// The preselected choice among \p choices (the output of the run, else the first one)
    static Choice getPreselectedChoice(const PDFDocumentToolOutputTraits& tool, const std::vector<Choice>& choices);

    /// Creates the dialog of a result in the state Waiting of the runner, not shown yet
    /// \param context Context of the application (the use of the tool, the suggestions)
    /// \param tab Tab of the document, may be null for a tool without a document
    /// \param runner The runner of the result
    /// \param input Result and its texts
    /// \param parent The window
    explicit PDFAppToolResultDialog(PDFAppContext* context, PDFAppDocumentTab* tab, PDFDocumentToolRunner* runner, PDFAppToolResultInput input, QWidget* parent);
    virtual ~PDFAppToolResultDialog() override;

    /// Creates and opens the modal dialog of a result of a tool of a document tab: it
    /// deletes itself after \p decided
    static PDFAppToolResultDialog* open(PDFAppDocumentTab* tab, PDFDocumentToolRunner* runner, PDFAppToolResultInput input);

    ResultKind getResultKind() const { return m_kind; }
    Choice getSelectedChoice() const { return m_selectedChoice; }
    void selectChoice(Choice choice);

    /// Option of a choice, nullptr when it is not offered
    PDFAppToolResultOption* getOption(Choice choice) const;

    /// The parts of the dialog (tests, the shell)
    QWidget* getFactsWidget() const { return m_factsPanel; }
    PDFKeyValueList* getFacts() const { return m_facts; }
    const QStringList& getContinueToolIds() const { return m_continueToolIds; }
    const QString& getPreviousToolId() const { return m_input.previousToolId; }
    PDFContinueWith* getContinueWith() const { return m_continueWith; }
    PDFTintedCard* getSignedWarning() const { return m_signedWarning; }

    /// The callout of the warnings of the result (PDFAppToolResultInput::warnings), nullptr = none
    PDFAppToolCallout* getResultWarning() const;

    /// A partial result (378:4376, owner answer Q5): inputs of a tool of more inputs are not
    /// in the result (PDFDocumentToolResult::leftOutInputs). The dialog says it by the badge
    /// alert-triangle, the default title "<Tool> finished without %Ln file(s)" (a tool may say
    /// more by PDFAppToolResultInput::title: Merge "Merged without %Ln file(s)"), the subtitle
    /// "The new document is ready, but it is not complete.", a fact Left out per input and
    /// the amber callout of the reason; it has no Then continue with (tools.md 9.3 point 12)
    bool isPartial() const { return m_isPartial; }
    PDFTintedCard* getPartialWarning() const { return m_partialWarning; }
    PDFTintedCard* getWriteError() const { return m_writeError; }
    PDFLabel* getNameError() const { return m_nameError; }

    /// The label "File name" above the field of the file only (434:9276), nullptr = another kind
    PDFLabel* getFileNameLabel() const { return m_fileNameLabel; }
    PDFLineEdit* getFileNameField() const { return m_fileNameField; }
    PDFLineEdit* getFilePathField() const { return m_filePathField; }
    PDFAppToolPathLabel* getFolderLabel() const { return m_folderLabel; }
    QPushButton* getBrowseButton() const { return m_browseButton; }
    QCheckBox* getOpenCheckBox() const { return m_openCheckBox; }

    /// The controls of the file only (FileOnly: the name, the folder, the check box), nullptr = another kind
    QWidget* getFileOnlyControls() const { return m_fileOnlyControls; }
    QPushButton* getChooseLocationButton() const { return m_chooseLocationButton; }
    QPushButton* getDiscardButton() const { return m_discardButton; }
    QPushButton* getConfirmButton() const { return m_confirmButton; }

    /// The written files (R3): Close, the check box Open the files in new tabs (nullptr = not
    /// offered: a stopped run, no PDF file), a stopped run of the tool (403:29978)
    QPushButton* getCloseButton() const { return m_closeButton; }
    QCheckBox* getOpenFilesCheckBox() const { return m_openFilesCheckBox; }
    bool isStoppedRun() const { return m_isStoppedRun; }

    /// The written files, which Delete Written Files deletes: the files this run has created,
    /// never one it has overwritten (K46)
    QStringList getDeletableFiles() const;

    /// The new states of the written files of step 4 of phase 2 (K4.11, R4-20; package P1 builds
    /// their rows and buttons in createWrittenFilesFacts, the interface is fixed here):
    ///  - Rendering issues (339:6505): a fact with the pages of PDFDocumentToolResult::renderingIssues;
    ///  - finished with errors (339:7293): "3 of 1,592 files could not be written", a fact Failed
    ///    with the reason of each file of PDFDocumentToolResult::failedFiles, the buttons
    ///    Choose Folder… and Retry N Files - offered only by isRetryOffered (PDF to Images and
    ///    Extract Images; Split and Extract Pages stay as they are); they end the dialog with the
    ///    outcome Retry (retryFileNames = the failed files, retryFolder = the chosen folder);
    ///  - Left out (341:8462): a fact of the facts of the tool.
    static bool isRetryOffered(const PDFDocumentToolOutputTraits& tool, const PDFDocumentToolResult& result);

    /// The written files of a run with failed files (339:7293)
    bool isFinishedWithErrors() const;

    /// Retry N Files and Choose Folder… of 339:7293 (nullptr = not offered; package P1)
    QPushButton* getRetryButton() const { return m_retryButton; }
    QPushButton* getChooseFolderButton() const { return m_chooseFolderButton; }
    QScrollArea* getScrollArea() const { return m_scrollArea; }

    /// The link Copy report of the head (PDFAppToolResultInput::reportText), nullptr = none
    PDFTextLink* getReportLink() const { return m_reportLink; }

    /// The target of the write of the selected choice
    QString getTargetFilePath() const;

    /// The dialog waits for a write
    bool isWriting() const;

    /// The confirmation replaces an existing file (the state Replace File)
    bool isReplaceConfirmed() const { return m_isReplaceConfirmed; }

    /// Message of the status bar of the shell: "<Tool> finished · the result is waiting
    /// for your decision" (296:2761, 378:3674: "the new document"), the text of the tool,
    /// or the error of the write (316:7293)
    QString getStatusText() const;

    /// Confirms the selected choice (the Primary button)
    void confirm();

    virtual void reject() override;
    virtual void setVisible(bool visible) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

Q_SIGNALS:
    /// The user has decided, the dialog is hidden and goes away. A slot may delete
    /// the tab or the window.
    void decided(const pdf::PDFAppToolResultOutcome& outcome);

    /// Text of getStatusText has changed
    void statusTextChanged(const QString& text);

protected:
    virtual void changeEvent(QEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;

private:
    void createHead();
    void createBody();
    void createResultWarning(QVBoxLayout* layout, QWidget* parent);
    QString getResultWarningText() const;
    void createFacts(QVBoxLayout* layout, QWidget* parent);
    void createOptions(QVBoxLayout* layout, QWidget* parent);
    void createContinueWith(QVBoxLayout* layout, QWidget* parent);
    void createFileControls(QVBoxLayout* layout, bool isFullPath, bool isChecked);
    void createFileOnlyControls(QVBoxLayout* layout, QWidget* parent);

    /// Q6.16: a tool chosen by Then continue with of the file only checks and locks the check box
    /// Open the … copy in a new tab (the tool runs on the opened copy); without a choice the check box
    /// gets back the state of the user
    void updateOpenCheckLock();
    PDFAppToolResultOption* addOption(Choice choice, QVBoxLayout* layout, QWidget* parent);

    /// Texts, which depend on the language
    void updateTexts();
    QString getDefaultTitle() const;
    int getLeftOutCount() const;
    QString getDefaultSubtitle() const;
    QString getConfirmText() const;
    QString getConfirmIconName() const;
    QString getFailedWriteTitle() const;
    void updateContinueNames();
    void updateConfirmButton();
    void updateContinueVisibility();
    void adaptToHost();
    void placeWriteError();

    /// The choice writes a file to a location of the user
    bool isLocationChoice() const;

    /// The folder or the name of the selected choice is valid; shows the reason otherwise
    bool checkTarget();
    void showNameError(const QString& text);
    void clearStates();
    void setTargetInvalid(bool isInvalid);

    /// The target is the file of a document open in a tab: a copy never replaces it
    /// (the document of the tab, and of this tab - "its file stays as it is")
    bool isTargetOpenInTab(const QString& filePath) const;

    /// The error of a write at the choice, which failed. \p isFileWritten: Overwrite has
    /// written the file, only the document of the tab has refused the result
    void showWriteError(const QString& text, bool isFileWritten = false);
    void setBusy(bool isBusy);

    const PDFDocumentToolOutputDocument* findOutput(PDFDocumentToolOutputDocument::Kind kind) const;
    QString getOriginFilePath() const;
    QString getInitialFolder() const;
    QString getSuggestedFileName() const;

    /// The typed name with the extension of the target: .pdf, the extension of the file of an export
    QString withTargetExtension(const QString& fileName) const;

    void onChoiceToggled();
    void onConfirmClicked();
    void onRetryClicked();
    void onChooseFolderClicked();
    void onRetryFolderChosen(const QString& folder);
    void onDiscardClicked();
    void onBrowseClicked();
    void onBrowseFileChosen(const QString& path);
    void onBrowseFolderChosen(const QString& folder);
    void onChooseLocationClicked();

    /// A0: a file dialog of the dialog waits for its answer (one at a time)
    bool isFileRequestPending() const;
    void onTargetEdited();
    void onOpenCheckToggled();
    void onContinueChanged();
    void onAnotherToolRequested();
    void onChooserFinished(int result);
    void onReportLinkClicked();
    void onWriterFinished(const pdf::PDFAppToolResultWriter::Result& result);
    void onRunnerGone();
    void onCloseClicked();

    /// The facts and the options of the written files (R3)
    void createWrittenFilesFacts(QVBoxLayout* layout, QWidget* parent);

    /// The folder of the written files (the first written or not written file), empty = none
    QString getWrittenFolder() const;

    /// Delete Written Files (K46): the created files are deleted, the dialog closes
    void deleteWrittenFiles();

    /// Commits the changed document (Keep in this tab)
    void commitKeep();

    /// Writes over the file of the document
    void startOverwrite();

    /// Ends the dialog by the decision
    void finishWith(PDFAppToolResultOutcome outcome);

    /// Ends the dialog by Retry of the failed files (339:7293, K4.11) into \p folder (empty = the
    /// folder of the run)
    void finishWithRetry(const QString& folder);

    /// Id of the document of the next tool, and opens what is to be opened
    void openResult(PDFAppToolResultOutcome* outcome);

    QPointer<PDFAppContext> m_context;
    QPointer<PDFAppDocumentTab> m_tab;
    QPointer<PDFDocumentToolRunner> m_runner;
    PDFAppToolResultInput m_input;
    PDFDocumentToolOutputTraits m_outputTraits;     ///< The output of the run (PDFDocumentToolRunner::getOutputTraits), else the row of m_input.tool (RB3 a of step 3b)
    PDFAppDocumentSnapshot m_snapshot;
    ResultKind m_kind = ResultKind::Analysis;
    bool m_isExport = false;    ///< The export of an analysis (isAnalysisExport): FileOnly of an output file
    DocumentState m_state;
    Choice m_selectedChoice = Choice::Keep;
    std::map<Choice, QPointer<PDFAppToolResultOption>> m_options;

    QPointer<QButtonGroup> m_choiceGroup;
    QPointer<QScrollArea> m_scrollArea;
    QPointer<QWidget> m_body;
    QPointer<QWidget> m_factsPanel;
    QPointer<PDFKeyValueList> m_facts;
    QPointer<PDFContinueWith> m_continueWith;
    QStringList m_continueToolIds;
    QPointer<PDFAppToolCallout> m_resultWarning;
    QPointer<PDFTintedCard> m_signedWarning;
    QPointer<PDFTintedCard> m_partialWarning;
    QPointer<PDFTintedCard> m_writeError;
    QPointer<PDFAppParagraph> m_writeErrorText;
    QPointer<PDFLabel> m_writeErrorTitle;
    QPointer<QPushButton> m_chooseLocationButton;
    QPointer<PDFAppParagraph> m_titleLabel;
    QPointer<PDFAppParagraph> m_subtitleLabel;
    QPointer<PDFTextLink> m_reportLink;
    bool m_isReportCopied = false;  ///< The link says, that the report is on the clipboard
    QPointer<PDFLabel> m_nameError;
    QPointer<PDFLabel> m_fileNameLabel;             ///< "File name" of the file only (FileOnly)
    QPointer<PDFLineEdit> m_fileNameField;
    QPointer<PDFLineEdit> m_filePathField;
    QPointer<PDFAppToolPathLabel> m_folderLabel;
    QPointer<QPushButton> m_browseButton;
    QPointer<QCheckBox> m_openCheckBox;
    QPointer<QWidget> m_fileOnlyControls;           ///< The controls of the file only (FileOnly)
    bool m_isOpenCheckedByUser = true;              ///< The state of the check box of the file only, which the user chose (Q6.16 locks it while a tool is chosen)
    QPointer<QPushButton> m_discardButton;
    QPointer<QPushButton> m_confirmButton;
    QPointer<QPushButton> m_closeButton;            ///< Close of the written files (R3)
    QPointer<QCheckBox> m_openFilesCheckBox;        ///< Open the files in new tabs (R3)
    QPointer<QPushButton> m_retryButton;            ///< Retry N Files (339:7293, K4.11; package P1)
    QPointer<QPushButton> m_chooseFolderButton;     ///< Choose Folder… (339:7293, K4.11; package P1)
    bool m_isStoppedRun = false;                    ///< The written files of a stopped run (403:29978)
    QPointer<PDFAppToolResultWriter> m_writer;
    QPointer<QWidget> m_host;
    QPointer<PDFAppToolChooserDialog> m_chooser;
    QPointer<PDFAppFileDialogRequest> m_fileRequest;    ///< Browse… / Choose Folder… waiting for its file dialog (a child of the dialog, A0)

    QString m_folder;               ///< Folder of a copy (the file name is in its field)
    QString m_consentedPath;        ///< A path chosen by the file dialog: a conscious choice of a network location (T1)
    QString m_statusError;          ///< Error of the last write for the status bar
    bool m_isReplaceConfirmed = false;
    bool m_isDecided = false;
    bool m_isOverwriteRunning = false;
    bool m_isFileWrittenError = false;  ///< The shown error says, that the file has been written
    bool m_isDisplayVersion = false;    ///< A changed document of a display version of an XFA form: nothing can be done with it (F5)
    bool m_isPartial = false;           ///< Inputs are left out of the result (378:4376)
};

}   // namespace pdf

#endif // PDFAPPTOOLRESULTDIALOG_H
