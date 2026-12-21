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

#ifndef PDFAPPOCRBATCHDIALOGS_H
#define PDFAPPOCRBATCHDIALOGS_H

#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfcomponentpanels.h"
#include "pdfocrbatchjob.h"
#include "pdfthemeiconengine.h"

#include <QCoreApplication>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QStringList>

#include <utility>
#include <vector>

namespace pdf
{

/// THE TEXTS OF BATCH RECOGNIZE TEXT (frames convert-ocr-batch*, navrh.md 2.11 and the tables of chapter 3): pure
/// functions from the values of the job and of the settings to the texts of the tab. No widget, no state. A name of a
/// file is plain text everywhere it is shown and is elided (elideName) before it goes into a sentence, so a long name
/// never widens a dialog or a card; in a sentence it is isolated (PDFAppPlainText::isolate, U+2068 ... U+2069), so a
/// bidirectional control in the name does not reorder the sentence.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrBatchTexts)

public:
    PDFAppOcrBatchTexts() = delete;

    /// The longest name of a file in a sentence (characters); a longer one keeps its start and its end
    static constexpr int MAXIMUM_NAME_LENGTH = 60;

    /// "–": a value that is not known yet (the table of the frames)
    static QString getNoneText();

    /// The name of the file of a path for a sentence: elided in the middle to MAXIMUM_NAME_LENGTH characters and isolated
    /// (U+2068 ... U+2069)
    static QString getFileName(const QString& path);

    /// \p name elided in the middle to \p maximumLength UTF-16 units (at least 5); a cut never splits a surrogate pair
    /// (the part is one unit shorter then)
    static QString elideName(const QString& name, int maximumLength);

    /// "A", "A and B", "A, B and C"; \p moreCount names more: "A, B and 3 more"
    static QString joinNames(const QStringList& names, int moreCount);

    // ------------------------------------------------------------------ the table

    /// The column Status: "Waiting", "Recognizing (3/5)" (the page in work of the pages of the file), "Done", ...
    static QString getStatusText(const PDFOCRBatchFileRecord& record);

    /// A count of the table ("3,811"); "–" for a negative value
    static QString formatCount(qint64 value);

    /// The column Time [s] ("14.2"); "–" for a negative value
    static QString formatSeconds(qint64 milliseconds);

    /// The columns Recognized and Failed have a value: the file has reached the recognition
    static bool hasPageCounts(const PDFOCRBatchFileRecord& record);

    // ------------------------------------------------------------------ the outputs and the status bar

    /// The outputs of the settings: \p isShort "PDF · TXT · ALTO" (the facts of the panel), else "PDF with text layer,
    /// TXT, ALTO" (the status bar); "None" without an output
    static QString getOutputsText(const PDFOCRBatchSettings& settings, bool isShort);

    /// Frame convert-ocr-batch-empty
    static QString getEmptyStatus();

    /// Frames convert-ocr-batch, -menus-lists: "6 files · 109 pages · outputs: PDF with text layer, TXT, ALTO"
    static QString getReadyStatus(int fileCount, qint64 pageCount, const PDFOCRBatchSettings& settings);

    /// Frame convert-ocr-batch-blocked: "The batch cannot be started: nothing to write" (other blocks: their sentence)
    static QString getBlockedStatus(PDFOCRBatchBlock block);

    /// The title of the callout of frame convert-ocr-batch-blocked
    static QString getBlockedTitle();

    /// The text of the callout: the sentence of the block, the first files or models it concerns on the next line
    static QString getBlockedText(PDFOCRBatchBlock block, const QStringList& names);

    // ------------------------------------------------------------------ the run (frame convert-ocr-batch-running)

    /// "Stop (2/6)": the finished files of the files; "Stopping…" while the batch stops
    static QString getStopText(const PDFOCRBatchProgress& progress);

    /// "File 3 of 6: Invoice_scan_0412.pdf · page 3 of 5"
    static QString getRunningStatus(const PDFOCRBatchProgress& progress, const QString& fileName);

    /// The title of the progress card: "File 3 of 6: Invoice_scan_0412.pdf"
    static QString getProgressTitle(const PDFOCRBatchProgress& progress, const QString& fileName);

    /// The line of the progress card: "Page 3 of 5 · recognition 41 % · 2 workers · 1 min 20 s elapsed"
    static QString getProgressStep(const PDFOCRBatchProgress& progress);

    /// The bar of the progress card: the share of the files done, the file in work by its own progress (0 - 100)
    static int getProgressPercentage(const PDFOCRBatchProgress& progress);

    /// The page in work of the file and its percent of the recognition (\p page 0 = none)
    static void getFilePage(const PDFOCRBatchProgress& progress, int* page, int* percentage);

    // ------------------------------------------------------------------ the end (frame convert-ocr-batch-done)

    /// "5 succeeded, 1 skipped, 0 failed" (", 4 stopped" when files were stopped)
    static QString getCountsText(const PDFOCRBatchSummary& summary);

    /// "Finished: 5 succeeded, 1 skipped, 0 failed"; a stopped batch "Stopped: …"
    static QString getFinishedStatus(const PDFOCRBatchSummary& summary);

    /// The callout: "Finished" (green) or "Stopped" (amber)
    static QString getFinishedTitle(const PDFOCRBatchSummary& summary);

    /// "5 succeeded, 1 skipped, 0 failed · 109 pages · 28,412 words · 4 min 12 s"
    static QString getFinishedText(const PDFOCRBatchSummary& summary);

    /// The dialog: "Batch finished: 5 files succeeded, 1 skipped"
    static QString getResultTitle(const PDFOCRBatchSummary& summary);

    /// The dialog: where the outputs were written, and the one skipped file with its reason ("Old_plan.pdf was skipped:
    /// Outputs exist") or the count of the skipped files
    static QString getResultText(const PDFOCRBatchSummary& summary, const PDFOCRBatchSettings& settings, const QString& skippedPath, const QString& skippedMessage);

    /// The facts of the dialog: Files "5 of 6 · 109 pages", Words "28,412 · 231 to review", Time "4 min 12 s"
    static std::vector<std::pair<QString, QString>> getResultFacts(const PDFOCRBatchSummary& summary, int fileCount);

    /// The badge of the dialog by the summary (R13b-7; frame convert-ocr-batch-done draws the green one of a batch
    /// without failures): Success when files succeeded and none failed or was stopped; Critical when files failed and
    /// none succeeded; Warning when some failed or were stopped beside succeeded ones, or the batch was stopped;
    /// Information when nothing failed and nothing was written (every file skipped)
    static PDFThemeIcons::Badge getResultBadge(const PDFOCRBatchSummary& summary);

    /// "Open Contract_2024_01_ocr.pdf"
    static QString getOpenText(const QString& path);

    // ------------------------------------------------------------------ the questions

    /// Frame convert-ocr-batch-overwrite: "The outputs of 2 files already exist"
    static QString getOverwriteTitle(int fileCount);

    /// "Contract_2024_01_ocr.pdf and Old_plan_ocr.pdf would be overwritten. Do you want to overwrite them?"
    static QString getOverwriteText(const QStringList& outputs, int moreCount);

    /// Frame convert-ocr-batch-close
    static QString getCloseTitle();
    static QString getCloseText();

    // ------------------------------------------------------------------ the list

    /// What an add did, for the status bar: "3 files added · 1 already in the list · 2 not PDF"; empty when nothing
    /// happened
    static QString getAddedText(const PDFOCRBatchAddResult& result);

    /// What a scanned folder gave: its add, the links not followed, a folder read only in part
    static QString getFolderText(const PDFOCRBatchFolderScan& scan, const PDFOCRBatchAddResult& result);
};

/// THE RESULT DIALOG OF A BATCH (frame convert-ocr-batch-done, w 560, green): the title and the text by the counts,
/// the facts, "Show in Folder" at the leading edge, "Close", "Open <first output>" (Primary). Each button ends the
/// dialog with its code (CODE_*), Esc is Close; the owner reads the code in the answer of PDFAppDialogAnswer. A button
/// whose target is missing is not created (no file: no Open, no folder: no Show in Folder).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchResultDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 560;
    static constexpr int CODE_CLOSE = 0;            ///< QDialog::Rejected
    static constexpr int CODE_SHOW_FOLDER = 2;
    static constexpr int CODE_OPEN = 3;

    explicit PDFAppOcrBatchResultDialog(const QString& title, const QString& text, const std::vector<std::pair<QString, QString>>& facts,
                                        const QString& openText, bool hasFolder, QWidget* parent);
    virtual ~PDFAppOcrBatchResultDialog() override;

    QPushButton* getShowFolderButton() const { return m_showFolderButton; }
    QPushButton* getCloseButton() const { return m_closeButton; }
    QPushButton* getOpenButton() const { return m_openButton; }
    PDFKeyValueList* getFacts() const { return m_facts; }

private:
    void onShowFolderClicked();
    void onCloseClicked();
    void onOpenClicked();

    QPointer<QPushButton> m_showFolderButton;
    QPointer<QPushButton> m_closeButton;
    QPointer<QPushButton> m_openButton;
    QPointer<PDFKeyValueList> m_facts;
};

}   // namespace pdf

#endif // PDFAPPOCRBATCHDIALOGS_H
