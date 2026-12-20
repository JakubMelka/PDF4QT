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

#ifndef PDFAPPOCREXPORTDIALOG_H
#define PDFAPPOCREXPORTDIALOG_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfdeferreddeletion.h"
#include "pdfglobal.h"
#include "pdfocrexportjob.h"
#include "pdfocrsettings.h"

#include <QCoreApplication>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <vector>

class QCheckBox;
class QPushButton;
class QTimer;

namespace pdf
{

class PDFAppFileDialogRequest;
class PDFAppOcrWorkspace;
class PDFAppParagraph;
class PDFAppToolCallout;
class PDFKeyValueList;
class PDFLabel;
class PDFLineEdit;
class PDFSegmentedControl;
class PDFSpinBox;

/// THE TEXTS OF THE EXPORT (frames convert-ocr-menus-export 95 - convert-ocr-export-not-permitted 103): pure functions
/// from the facts and the report to the texts of the menu, the dialogs and the toolbar button. No widget, no state.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrExportTexts)

public:
    PDFAppOcrExportTexts() = delete;

    using Format = PDFOCRExportOptions::Format;
    using Scope = PDFOCRExportRequest::Scope;

    /// The formats in the order of the menu (frame 95)
    static std::vector<Format> getFormats();

    /// Frame 95: "Plain text (TXT)…" / "Text in reading order, UTF-8" with the icon "txt"
    static QString getMenuTitle(Format format);
    static QString getMenuDescription(Format format);
    static QString getIconName(Format format);

    /// Frames 96 / 100: "Export recognized text", "Plain text (TXT), UTF-8", "Export Text"
    static QString getDialogTitle();
    static QString getDialogSubtitle(Format format);
    static QString getExportButtonText(Format format);

    /// Frame 96: "43 pages with text · 13,624 words"
    static QString getFactsText(const PDFOCRExportFacts& facts);

    /// Frame 96: "Pages 4–6 (skipped) and 7, 9 (no text) are left out." (empty: nothing is left out)
    static QString getLeftOutText(const PDFOCRExportFacts& facts);

    /// Frame 98: "Page 7 has no recognized text to export." / "Choose Checked pages or All results, or go to a page
    /// with a result." (and the texts of the other scopes)
    static QString getNoTextTitle(Scope scope, PDFInteger currentPage);
    static QString getNoTextHint(Scope scope);

    /// Frame 97: the amber callout of an encrypted document
    static QString getEncryptedTitle();
    static QString getEncryptedText();

    /// Frame 103: the tooltip of the disabled toolbar button and the status text WIRE shows
    static QString getNotPermittedToolTip();
    static QString getNotPermittedStatusText();

    /// The tooltip of the toolbar button before the first result (frame 9 "Disabled before the first result")
    static QString getNoResultToolTip();

    /// Frame 101: the items of the lists Page separator (the values of PDFOCRExportOptions::PageSeparator) and
    /// Coordinates (COORDINATES_RECOGNITION, COORDINATES_CUSTOM)
    static std::vector<PDFAppOcrChoice> getPageSeparatorChoices();
    static std::vector<PDFAppOcrChoice> getCoordinateChoices();

    /// The values of the list Coordinates
    static constexpr int COORDINATES_RECOGNITION = 0;
    static constexpr int COORDINATES_CUSTOM = 1;

    /// Frame 102: "Text of 43 pages (13,624 words) was exported"
    static QString getDoneTitle(const PDFOCRExportReport& report);

    /// Frame 102: the path of the file, or the folder and the count of the files of "One file per page"
    static QString getDoneText(const PDFOCRExportReport& report);

    /// "1–3, 8, 10–48" (the page lists of the tool, PDFAppOcrCardTexts::formatPages)
    static QString formatPages(const std::vector<PDFInteger>& pages);
};

/// THE DIALOG OF THE EXPORT (frames convert-ocr-export-dialog 96, -encrypted 97, -no-result 98, -write-error 99,
/// -structured 100, -menus 101; w 520, badge blue "export"): the scope (Checked pages · Current page · All results) with
/// the facts of the job and what is left out, the options of the format, File name and Folder with Browse…, the amber
/// callout of an encrypted document, Cancel | Export <format>.
///
/// The facts are the job's (PDFOCRExportJob::getFacts: the gate CopyContent, the pages, the words); they are read again
/// once per turn of the event loop after a change of the state, of the scope or of the current page. Export is enabled
/// when the facts can export, the name and the folder can be used and nothing runs; a disabled Export has its reason as
/// its tooltip and accessible description. A press asks before an existing file is replaced (PDFAppDocumentChoiceDialog,
/// owned by the dialog), then starts the job (the job is the gate again). While the job writes the dialog shows its
/// progress (polled counters) and Cancel or Escape cancel the job, the dialog stays. Done: the options are stored and
/// the dialog is accepted (getReport). A write error marks the field File name red with the reason (frame 99) and the
/// dialog stays; another refusal shows its reason there too.
///
/// Ownership: the job and the question are the dialog's (a child; the question parented to the window with
/// PDFDeferredDeletion::setOwner); the workspace is held by QPointer and connected by PDFDeferredDeletion::connect. The
/// retire hook cancels the job (its files are removed) without a signal. Emits nothing of its own. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportDialog : public PDFAppCardDialog, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 520;
    static constexpr int POLL_INTERVAL = 100;      ///< Milliseconds between two reads of the progress of the job

    explicit PDFAppOcrExportDialog(PDFAppOcrWorkspace* workspace, PDFOCRExportOptions::Format format, QWidget* parent);
    virtual ~PDFAppOcrExportDialog() override;

    PDFOCRExportOptions::Format getFormat() const { return m_format; }
    PDFOCRExportRequest::Scope getScope() const;
    void setScope(PDFOCRExportRequest::Scope scope);

    /// The options of the controls (the format of the dialog)
    PDFOCRExportOptions getOptions() const;

    /// The file of the fields (folder and name); empty when one is empty
    QString getFilePath() const;

    /// The files the export would write now (one, or one per page with text of "One file per page")
    QStringList getTargetFiles() const;

    /// The facts the dialog shows (read at the last refresh)
    const PDFOCRExportFacts& getFacts() const { return m_facts; }

    /// Why Export is disabled (empty: it is enabled)
    QString getRefusal() const;

    /// The report of the finished export (accepted: Done)
    const PDFOCRExportReport& getReport() const { return m_report; }

    /// The facts again now (tests; the dialog reads them from the event loop by itself)
    void refresh();

    /// A press of Export (nothing while it is disabled): the question of an existing file or the start
    void requestExport();

    /// Escape and Cancel: a running export is canceled and the dialog stays; else the dialog is rejected
    virtual void reject() override;

    // The getters of the controls are defined in the .cpp: their types are only declared here (QPointer<T>::data()
    // needs the complete type where it is instantiated)
    PDFOCRExportJob* getJob() const { return m_job; }
    PDFAppDocumentChoiceDialog* getQuestion() const { return m_question.data(); }
    PDFAppFileDialogRequest* getFolderRequest() const;
    PDFSegmentedControl* getScopeControl() const;
    PDFLabel* getFactsLabel() const;
    PDFLabel* getLeftOutLabel() const;
    QCheckBox* getPreserveLinesBox() const;
    QCheckBox* getJoinHyphenatedBox() const;
    PDFAppOcrChoiceBox* getSeparatorBox() const { return m_separator.data(); }
    PDFAppOcrChoiceBox* getCoordinatesBox() const { return m_coordinates.data(); }
    PDFSpinBox* getDpiBox() const;
    QCheckBox* getConfidenceBox() const;
    QCheckBox* getFilePerPageBox() const;
    QCheckBox* getNormalizeBox() const;
    PDFLineEdit* getFileNameField() const;
    PDFLineEdit* getFolderField() const;
    QPushButton* getBrowseButton() const;
    QPushButton* getExportButton() const;
    QPushButton* getCancelButton() const;
    PDFAppToolCallout* getEncryptedCallout() const;
    QWidget* getErrorRow() const { return m_errorRow.data(); }
    PDFAppParagraph* getErrorText() const;
    QWidget* getFolderErrorRow() const { return m_folderErrorRow.data(); }
    PDFAppParagraph* getFolderErrorText() const;
    PDFLabel* getProgressLabel() const;

protected:
    /// The hook of PDFDeferredDeletion::retire: the running export is canceled without a signal (its files removed)
    virtual void retire() override;

private:
    QWidget* createScopeBlock();
    QWidget* createOptionsBlock();
    QWidget* createFileBlock();

    void loadOptions();
    void saveOptions();

    /// Reads the facts again from the event loop (once per turn)
    void queueRefresh();
    void onRefreshQueued();
    void onStateChanged();
    void onScopeChanged(int index);
    void onOptionChanged();
    void onCoordinatesChosen(int value);
    void onFieldEdited();
    void onExportClicked();
    void onBrowseClicked();
    void onFolderChosen(const QString& folder);
    void onOverwriteAnswered(PDFAppDocumentChoice choice);
    void onExportFinished(const pdf::PDFOCRExportReport& report);
    void onPollTimeout();

    /// Starts the job with the request of the controls (the last call: a refusal is shown)
    void startExport();

    /// The problem of the fields File name / Folder (empty: none)
    QString getNameProblem() const;
    QString getFolderProblem() const;

    /// Shows the error under the field File name (empty: hides it; \p isFieldMarked: the field red, frame 99)
    void setError(const QString& text, bool isFieldMarked);

    /// The enabled states, the texts of the facts, the reasons
    void updateState();
    void updateProgress();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    PDFOCRExportOptions::Format m_format;
    PDFOCRExportOptions m_storedOptions;        ///< The options read from the settings (the values of the other formats stay)
    PDFOCRExportJob* m_job = nullptr;           ///< A child
    QTimer* m_pollTimer = nullptr;              ///< A child: the progress of the job while it runs
    PDFOCRExportFacts m_facts;
    PDFOCRExportReport m_report;
    QString m_exportError;                      ///< The reason of the last failed export or refused start (shown until a field changes)
    bool m_isExportErrorOfField = false;        ///< The reason marks the field File name (a write error)
    bool m_isCancelRequested = false;           ///< The user canceled the running export (no reason is shown)
    bool m_isRefreshQueued = false;

    QPointer<PDFSegmentedControl> m_scope;
    QPointer<PDFLabel> m_factsLabel;
    QPointer<PDFLabel> m_leftOutLabel;
    QPointer<QCheckBox> m_preserveLines;
    QPointer<QCheckBox> m_joinHyphenated;
    QPointer<PDFAppOcrChoiceBox> m_separator;
    QPointer<PDFAppOcrChoiceBox> m_coordinates;
    QPointer<PDFSpinBox> m_dpi;
    QPointer<QCheckBox> m_confidence;
    QPointer<QCheckBox> m_filePerPage;
    QPointer<QCheckBox> m_normalize;
    QPointer<PDFLineEdit> m_fileName;
    QPointer<PDFLineEdit> m_folder;
    QPointer<QPushButton> m_browseButton;
    QPointer<QWidget> m_errorRow;
    QPointer<PDFAppParagraph> m_errorText;
    QPointer<QWidget> m_folderErrorRow;
    QPointer<PDFAppParagraph> m_folderErrorText;
    QPointer<PDFAppToolCallout> m_encryptedCallout;
    QPointer<PDFLabel> m_progressLabel;
    QPointer<QPushButton> m_exportButton;
    QPointer<QPushButton> m_cancelButton;
    QPointer<PDFAppDocumentChoiceDialog> m_question;    ///< Parented to the window, owned by the dialog (setOwner)
    QPointer<PDFAppFileDialogRequest> m_folderRequest;  ///< Browse… waiting for its dialog (a child)
};

/// THE DIALOG OF A FINISHED EXPORT (frame convert-ocr-export-done 102; w 520, green): "Text of 43 pages (13,624
/// words) was exported", the path, the facts Exported pages / Skipped pages / Pages without text (a list that is empty
/// is left out), "Show in Folder" | "Close", "Open File" (Primary). The dialog ends with the code of its choice;
/// the requester opens the folder or the file. Open File is disabled with its reason when the export wrote more files.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportDoneDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 520;

    /// The codes of the end of the dialog (QDialog::finished); Close and Escape are QDialog::Rejected
    static constexpr int SHOW_IN_FOLDER = 2;
    static constexpr int OPEN_FILE = 3;

    explicit PDFAppOcrExportDoneDialog(const PDFOCRExportReport& report, QWidget* parent);
    virtual ~PDFAppOcrExportDoneDialog() override;

    const PDFOCRExportReport& getReport() const { return m_report; }
    PDFKeyValueList* getFacts() const;                  ///< Defined in the .cpp (the types are only declared here)
    QPushButton* getShowInFolderButton() const;
    QPushButton* getCloseButton() const;
    QPushButton* getOpenFileButton() const;

private:
    void onShowInFolderClicked();
    void onOpenFileClicked();

    PDFOCRExportReport m_report;
    QPointer<PDFKeyValueList> m_facts;
    QPointer<QPushButton> m_showInFolderButton;
    QPointer<QPushButton> m_closeButton;
    QPointer<QPushButton> m_openFileButton;
};

}   // namespace pdf

#endif // PDFAPPOCREXPORTDIALOG_H
