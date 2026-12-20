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

#ifndef PDFOCREXPORTJOB_H
#define PDFOCREXPORTJOB_H

#include "pdfglobal.h"
#include "pdfocrparts.h"
#include "pdfocrsettings.h"

#include <QObject>
#include <QPointer>
#include <QStringList>

#include <map>
#include <utility>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRTaskRunner;

/// What is exported
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRExportRequest
{
    enum class Scope
    {
        CurrentPage,
        CheckedPages,
        AllResults
    };

    Scope scope = Scope::AllResults;
    PDFInteger currentPage = -1;
    PDFOCRExportOptions options;
    QString fileName;               ///< Chosen by the user (PDFAppFileDialogs); with isFilePerPage the stem of the files
};

/// The report of an export
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRExportReport
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O4; Refused = no CopyContent permission; Failed = the file error
    int exportedPages = 0;
    int noTextPages = 0;
    qint64 words = 0;
    std::vector<std::pair<PDFInteger, QString>> skippedPages;   ///< With the reason of each
    QStringList files;              ///< Written files
    bool isSourceEncrypted = false; ///< A fact for the callout of the dialog ("the text leaves an encrypted document")

    // Stage O4 (K11), the facts of the frame convert-ocr-export-done and the error of -write-error:
    std::vector<PDFInteger> exportedPageList;   ///< "Exported pages 1-3, 8, 10-48": the pages with text, ascending (exportedPages = its size)
    std::vector<PDFInteger> noTextPageList;     ///< "Pages without text 7, 9": a result without a word to export (noTextPages = its size)
    bool isWriteError = false;      ///< Failed because a file could not be written: outcome.reason is the sentence under the field *File name*; the dialog stays open, nothing is left on the disk
    QString failedFileName;         ///< The file of that error (with isFilePerPage one of several)
    PDFOCRExportOptions::Format format = PDFOCRExportOptions::Format::Text;    ///< R12b-14: the format of the export ("Open File" opens only a file of its suffix)
    QString notice;                 ///< R12c-5: a Done export whose replaced file could not be removed: "The replaced files are kept as: …" (empty = none)
};

/// What an export of a scope would write, BEFORE it is started (stage O4, K11; frames
/// convert-ocr-export-dialog, -no-result, -encrypted): the dialog draws it and enables its button
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRExportFacts
{
    PDFOCRPartOutcome outcome;              ///< NotBuilt until the package; Refused = the gate CopyContent (its reason); else Done
    quint64 revision = 0;
    PDFOCRExportRequest::Scope scope = PDFOCRExportRequest::Scope::AllResults;
    std::vector<PDFInteger> textPages;      ///< "43 pages with text": the pages of the scope with a word to export
    qint64 words = 0;                       ///< "13,624 words": their words that are not discarded
    std::vector<PDFInteger> skippedPages;   ///< Pages of the scope without a result (not recognized, skipped, failed, canceled, in the job): left out
    std::vector<PDFInteger> noTextPages;    ///< Pages of the scope whose result has no word: left out
    bool isSourceEncrypted = false;         ///< The callout of -encrypted (PDFOCRDocumentFacts::isEncrypted)

    /// "Export Text" is enabled
    bool canExport() const { return outcome.isDone() && !textPages.empty(); }
};

/// THE EXPORT OF THE RECOGNIZED TEXT - TXT, hOCR, ALTO, TSV (requirement W07). BUILT BY STAGE O4
/// (package of the export); until then start() answers NotBuilt and writes nothing.
///
/// THE CONTRACT OF STAGE O4 (K11; the package builds exactly this and asks nobody):
///
/// The gate is ONE function of the core, PDFOCRReviewEdits::getCopyTextGuard (the permission
/// CopyContent by the permissions of the tab): getFacts and start answer Refused with ITS reason,
/// the toolbar disables *Export* with it (frame -not-permitted) - the job has no copy of the rule.
/// An outdated result (Changed) and a result for review and export only ARE exported: that is
/// what they are kept for. A parked result is not (it is the result of no page).
///
/// The scopes (PDFOCRExportRequest::Scope): CheckedPages = the checked pages of the state;
/// CurrentPage = currentPage; AllResults = PDFOCRDocumentState::getResultPages. A page of a scope
/// without a result, or in the running job (isPageInWork: its record is about to be replaced), is
/// skipped with its reason; a result without a word is a page without text.
///
/// The facts before the export (getFacts) are linear in the pages of the scope and walk NO word
/// when nothing changed: the word count of a page is computed once and kept by the job until the
/// page changes (the state's pageChanged of the page; pagesChanged and revisionChanged drop all),
/// as PDFOCRApplyForecastCache does. So a switch of the scope in the open dialog, and a change of
/// one page under it, cost the pages of the scope and the words of at most that one page.
///
/// The options (PDFOCRExportOptions, stored by PDFOCRSettings): Text reads preserveLines,
/// joinHyphenated, pageSeparator and normalizeNfc; Hocr, Alto and Tsv read dpi (0 = the resolution
/// of the recognition of each page, else MINIMUM_DPI - MAXIMUM_DPI), writeConfidence,
/// isFilePerPage and normalizeNfc. A value of another format is ignored, a value outside of its
/// range refuses start (never clamped silently). The text is always UTF-8.
///
/// The files: one file, or with isFilePerPage one per exported page
/// (PDFOCRStructuredExporter::getPageFileName; at most the pages of the scope). Each is written by
/// QSaveFile (a temporary name, renamed at the end); when one cannot be written the export stops,
/// the files it wrote before are removed again, and the report is Failed with isWriteError (frame
/// -write-error: the dialog marks the field and stays). A canceled export leaves no file either.
/// The job overwrites an existing file only because the user chose its name in the dialog; it
/// never makes a folder.
///
/// The old exporters are CALLED, not rewritten: PDFOCRTextExporter::exportText and
/// PDFOCRStructuredExporter::exportPages (pdfocrproject.h, pdfocrexport.h).
///
/// Gate: the text leaves the document, so the export is Refused without the CopyContent
/// permission of the held revision (ISO 32000-2, Table 22, bit 5; PDFOCRDocumentFacts) - checked
/// in start(), BEFORE a file is opened.
///
/// How: start() copies the results of the scope out of the session (plain data), then ONE
/// asynchronous work (a PDFOCRTaskRunner of the part) formats and writes; a file is written to a
/// temporary name and renamed at the end, a canceled export leaves no file. The session is never
/// read off the thread.
///
/// Reports: finished(report) last, once per started export; getDone / getTotal pages while it
/// runs. Never a wait, never a question. Thread: the thread of the state (GUI).
/// Bounds: the pages of the scope; one page in memory at a time while writing.
///
/// Thread and bounds as stage O4 builds them (K11): everything here is called in the thread of
/// the state; start() COPIES the results of the scope (plain data: bounded by the model,
/// PDFOCRValidator - this copy is the memory of an export, the session is never read off the
/// thread) and holds the environment of the revision (the structured formats read the geometry of
/// the pages from its document); the ONE asynchronous work formats page by page and reports its
/// progress by atomic counters the GUI polls (no signal from the thread). A new revision or the
/// end of the tool cancels the work: its result is dropped and its files are removed; finished is
/// then reported with Canceled. One export at a time: start() while one runs is Refused.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRExportJob : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRExportJob(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRExportJob() override;

    /// The facts of the scope before the export (see the class); \p currentPage is read for
    /// Scope::CurrentPage only. NotBuilt until the package of the export.
    PDFOCRExportFacts getFacts(PDFOCRExportRequest::Scope scope, PDFInteger currentPage);

    /// The name the dialog proposes: the name of the document of the state without its suffix
    /// (or "document" for an unsaved one) with the suffix of the format ("txt", "hocr", "xml",
    /// "tsv"); no folder
    static QString getDefaultFileName(const QString& documentFileName, PDFOCRExportOptions::Format format);

    /// R12b-14: the suffix of the files of the format ("txt", "hocr", "xml", "tsv"), and \p fileName
    /// with ".suffix" when it does not end with it (compared without case; an empty name stays empty)
    static QString getFileSuffix(PDFOCRExportOptions::Format format);
    static QString getFileNameWithExtension(const QString& fileName, PDFOCRExportOptions::Format format);

    PDFOCRPartOutcome start(const PDFOCRExportRequest& request);
    void cancel();
    bool isRunning() const;
    qint64 getDone() const;
    qint64 getTotal() const;

Q_SIGNALS:
    void finished(const pdf::PDFOCRExportReport& report);

private:
    void onWorkFinished(int generation);
    void onRevisionChanged();
    void onPageChanged(qint64 pageIndex);
    void onPagesChanged();

    /// The words of the record of the page that an export writes (not discarded, not blank), kept
    /// until the page changes; 0 without a record
    qint64 getWordCount(PDFInteger pageIndex);

    /// Ends the running export with Canceled (its result is dropped and its files are removed by
    /// the work's own holder); finished is emitted last
    void cancelRunning();

    QPointer<PDFOCRDocumentState> m_state;
    PDFOCRTaskRunner* m_runner = nullptr;       ///< A child
    std::map<PDFInteger, qint64> m_wordCounts;  ///< getWordCount: bounded by the pages of the document
    PDFOCRExportReport m_runningReport;         ///< The facts of the running export (its scope), completed by the work
    bool m_isRunning = false;
};

}   // namespace pdf

#endif // PDFOCREXPORTJOB_H
