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

#ifndef PDFAPPSCANSAVE_H
#define PDFAPPSCANSAVE_H

#include "pdfappglobal.h"
#include "pdfappscanworkspace.h"
#include "pdfapptoolresultwriter.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <vector>

class QDialog;
class QProgressBar;
class QPushButton;

namespace pdf
{

class PDFAppCardDialog;
class PDFDocumentToolRunner;

/// "Save as PDF…" of the question before leaving Scan to PDF (QS.9; the frame convert-scan-leave): the scanned pages are
/// written into a new PDF, which the user names, whatever the chosen destination is.
///
/// THE FLOW, without an event loop of its own: start shows the dialog of the save (getDialog, what the leave waits
/// for) and from the event loop the file dialog over it; the scan, which still runs, is stopped when a file was chosen
/// (a canceled file dialog leaves it alone); the core tool makes the PDF in a worker (PDFDocumentToolRunner, no document
/// is held), its bytes are written whole or not at all (PDFAppToolResultWriter). A page, which the scanner has finished
/// meanwhile, is not lost: the PDF is written once more with it.
///
/// A FAILURE (a full disk, a file open in a tab) stays in the same dialog with its reason: Choose Another File…, or Keep
/// Scanning. The pages are never touched.
///
/// THE END is one signal finished, the last thing: the dialog is closed by then (accepted for Saved). After Cancel
/// during the write itself the file may still come: finished says it (WrittenAfterCancel). A write begun for a late page
/// and canceled leaves the file with the pages before it (PartlySaved). A new save during such a write waits for its
/// end in its own dialog, then the file is chosen.
///
/// A child of the GUI. Its retire closes the dialogs without an answer and cancels the work; a write, which has begun,
/// ends by itself. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanSave : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    enum class Result
    {
        Saved,              ///< Every page of the tool is in the file (getFilePath)
        WrittenAfterCancel, ///< The same, but the user has canceled meanwhile: the tool stays open
        PartlySaved,        ///< The file has the pages of getSavedPages, not those of the tool: the tool stays open
        Canceled            ///< No file; the user knows why
    };

    explicit PDFAppScanSave(PDFAppScanWorkspace* workspace, QObject* parent);
    virtual ~PDFAppScanSave() override;

    /// Begins the save; while a canceled write still runs, its dialog waits for the end of it first. \returns false,
    /// when there is nothing to save or the dialog of a save is open
    /// \param dialogParent The dialogs belong to the window of this widget
    /// \param folder The folder offered first
    bool start(QWidget* dialogParent, const QString& folder);

    /// The dialog of the running save, nullptr = none
    QDialog* getDialog() const;
    bool isRunning() const { return m_step != Step::Idle; }

    /// The written file, empty = none
    const QString& getFilePath() const { return m_writtenFilePath; }

    /// The pages in the written file, in their order
    const std::vector<PDFAppScanPageItem>& getSavedPages() const { return m_writtenPages; }

    /// "Scan.pdf" in the folder, "Scan 2.pdf" when it is there already
    static QString getProposedFilePath(const QString& folder);

Q_SIGNALS:
    void finished(pdf::PDFAppScanSave::Result result);

private:
    enum class Step
    {
        Idle,
        ChoosingFile,
        Creating,       ///< The core tool runs
        Writing,        ///< The bytes go into the file
        Failed          ///< The dialog says why, the user decides
    };

    /// Shows the dialog of the save (its texts by the step)
    void openDialog(QWidget* dialogParent);
    void chooseFile();
    void onChooseFileQueued();
    void onFileChosen(const QString& filePath);
    void createDocument();
    void onRunProgress(int percentage);
    void onRunFinished(const PDFDocumentToolResult& result);
    void onWritten(const PDFAppToolResultWriter::Result& result);
    void onDialogAnswered(int code);
    void onAnotherFileClicked();
    void fail(const QString& reason);

    /// Closes the dialog and says the result (the last call)
    void finish(Result result);
    void closeRunner();
    void showTexts(const QString& title, const QString& text, bool isProgressShown);
    bool isOpenInTab(const QString& filePath) const;

    QPointer<PDFAppScanWorkspace> m_workspace;
    PDFAppToolResultWriter* m_writer = nullptr;     ///< A child
    QPointer<PDFDocumentToolRunner> m_runner;       ///< Of the running creation, a child
    QPointer<PDFAppCardDialog> m_dialog;
    QPointer<QProgressBar> m_progressBar;
    QPointer<QPushButton> m_cancelButton;
    QPointer<QPushButton> m_anotherFileButton;
    Step m_step = Step::Idle;
    bool m_isCanceled = false;                      ///< Canceled while the file was written
    bool m_isWaitingForWrite = false;               ///< A new save waits for the end of the canceled write
    QString m_folder;
    QString m_filePath;                             ///< The chosen file
    std::vector<PDFAppScanPageItem> m_pages;        ///< The pages of the running creation
    QString m_writtenFilePath;                      ///< The last written file of this save
    std::vector<PDFAppScanPageItem> m_writtenPages; ///< Its pages
};

}   // namespace pdf

#endif // PDFAPPSCANSAVE_H
