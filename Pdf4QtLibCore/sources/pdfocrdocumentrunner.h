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

#ifndef PDFOCRDOCUMENTRUNNER_H
#define PDFOCRDOCUMENTRUNNER_H

#include "pdfocrapplyprocessor.h"
#include "pdfocrjobcontroller.h"
#include "pdfocrproject.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFCMS;
class PDFOCRModelManager;
class PDFOCRSession;
class PDFOperationControl;

/// Recognition of a whole document without a user interface.
/// The runner performs the same steps as the OCR dialog of the editor, only the
/// decisions of the user are given in advance by the settings:
///   1. analysis of the selected pages and the policy of the existing text,
///   2. the results of a project are reused for the pages with the same fingerprint,
///   3. the language models are resolved (never downloaded),
///   4. the pages are recognized by PDFOCRJobController,
///   5. the results are collected in a session, which can be written by
///      PDFOCRApplyProcessor (writeCopy), exported or saved as a project.
///
/// The runner is synchronous. The job controller delivers its results by queued
/// signals, so run must be called from a thread with an event dispatcher (the main
/// thread of the application or a QThread); it runs its own event loop meanwhile.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRDocumentRunner
{
public:
    /// What happens with the pages, which need a decision of the user in the dialog
    /// (pages with both text and images, ambiguous pages, regions over the text)
    enum class DecisionPolicy
    {
        Skip,               ///< The page is skipped (default, nothing is decided silently)
        MaskExistingText,   ///< A scan with a small existing text is recognized with the text masked, other pages are skipped
        ReviewOnly          ///< The page is recognized for the review and the export only
    };

    struct Settings
    {
        /// Configuration of the recognition (the configuration of the project is not used)
        PDFOCRConfiguration configuration;

        /// Selected pages (0-based), empty = all pages
        std::vector<PDFInteger> pages;

        DecisionPolicy decisionPolicy = DecisionPolicy::Skip;

        /// Project with the results and the corrections of the previous work. The results
        /// of the pages with the same fingerprint are used without a new recognition, the
        /// page exceptions of the configuration and the regions of these pages are used too.
        std::optional<PDFOCRProject> project;

        /// Pages too large for the requested resolution are recognized with a reduced
        /// resolution. Without it such a page is an error (IMAGE-01, explicit consent).
        bool allowReducedResolution = false;

        /// Model manager used to resolve the language models of the engines with
        /// managed models (required for them, the runner never downloads a model)
        PDFOCRModelManager* modelManager = nullptr;

        /// Color management system (optional, a generic one is used, if not set)
        const PDFCMS* cms = nullptr;

        RendererEngine rendererEngine = RendererEngine::QPainter;

        /// File name of the document (identity of the document in the project)
        QString fileName;
    };

    /// Origin of the result of the page
    enum class PageSource
    {
        Recognized,     ///< The page was recognized now
        Project,        ///< The result was taken from the project
        Skipped,        ///< The page was not recognized (policy of the existing text, resolution)
    };

    struct PageRecord
    {
        PDFInteger pageIndex = -1;
        QString pageLabel;
        PageSource source = PageSource::Recognized;
        PDFOCRPageState state = PDFOCRPageState::Pending;

        /// The result is for the review and the export only
        bool reviewOnly = false;

        /// The existing text of the page was masked
        bool masked = false;

        /// Reason of the skip, message of the error (translated)
        QString message;

        PDFOCRConfidenceStatistics statistics;
        qint64 elapsedMilliseconds = 0;
    };

    struct PDF4QTLIBCORESHARED_EXPORT Result
    {
        /// Session with all results (never null after run)
        std::shared_ptr<PDFOCRSession> session;

        /// Selected pages
        std::vector<PDFInteger> pages;

        /// Records of the selected pages, ordered by the page index
        std::vector<PageRecord> records;

        /// Analysis and fingerprints of the processed pages of the document
        std::map<PDFInteger, PDFOCRPageAnalysis> analysis;
        std::map<PDFInteger, QByteArray> fingerprints;

        /// Summary of the job (empty, if no page was recognized)
        PDFOCRJobSummary summary;

        /// Warnings (translated): changed pages of the project, reduced resolution, ...
        QStringList warnings;

        /// Critical error (translated), no page was recognized then
        QString errorMessage;
        PDFOCRErrorCode errorCode = PDFOCRErrorCode::None;

        bool canceled = false;

        bool isSuccess() const { return errorMessage.isEmpty() && !canceled; }

        /// Returns the number of the pages in the state Error or Canceled
        int getFailedPageCount() const;

        /// Returns the number of the pages with a result (recognized or taken from the project)
        int getResultPageCount() const;

        /// Returns the statistics of all pages with a result
        PDFOCRConfidenceStatistics getStatistics() const;
    };

    /// Progress of the recognition: number of the finished pages, total number of the
    /// recognized pages and the finished page (nullptr for the preparation steps)
    using ProgressCallback = std::function<void(int finished, int total, const PDFOCRPageResult* page)>;

    /// Runs the recognition, see the description of the class. No exception escapes
    /// from the function (an unexpected one is reported as the error of the result).
    static Result run(const PDFDocument* document,
                      const Settings& settings,
                      const ProgressCallback& progress,
                      const PDFOperationControl* operationControl);

    struct WriteOptions
    {
        /// File name of the source document (a copy never overwrites it)
        QString sourceFileName;

        /// File name of the created copy
        QString outputFileName;

        PDFOCRTextLayerWriter::Options writerOptions;
        PDFOCRCompressionSettings compression;
        qint64 memoryBudget = PDFOCRConfiguration::DefaultMemoryBudget;
    };

    /// Writes the results of the pages into a copy of the document by PDFOCRApplyProcessor
    /// (permissions, certification, conformance declaration, compression, validation). The
    /// plan is returned, so the caller can report the pages, which were not written.
    /// A blocking reason (permissions, the copy overwriting the source) is returned as the
    /// error of the result.
    static PDFOCRApplyProcessor::Result writeCopy(const PDFDocument* document,
                                                  const Result& result,
                                                  const WriteOptions& options,
                                                  PDFOCRApplyProcessor::Plan* plan,
                                                  const PDFOperationControl* operationControl);

    /// Returns the results of the selected pages, which can be exported (the pages
    /// without a result are reported by the exporters as skipped pages)
    static std::vector<const PDFOCRPageResult*> getExportResults(const Result& result);

    /// Recognition of a single file (the command line tool): the outputs are checked
    /// (findOutputConflicts), the document is read, its permissions are checked before
    /// the recognition, the pages are recognized, the text layer is written into
    /// a copy, the text is exported and the results are saved as a project.
    ///
    /// The copy keeps the encryption and the permissions of the document, so it is written
    /// also for a document, which does not allow copying of its content. The exports and
    /// the project take the text out of the document: they need the permission CopyContent
    /// (ISO 32000-2, Table 22, bit 5), or the owner password. No option ignores it.
    struct FileTask
    {
        QString inputFile;

        /// Password of the document. The owner password gives every permission also to
        /// a document, which opens without a password.
        QString password;

        /// Other files read by the run (word lists of the configuration), they must not be overwritten
        QStringList otherInputFiles;

        /// Output document; empty = the document is not written (export only)
        QString outputFile;

        // Exports (empty = not exported)
        QString exportText;
        QString exportHocr;
        QString exportAlto;
        QString exportTsv;

        /// Resolution of the coordinates of the structured exports (0 = of the recognition)
        double exportDpi = 0.0;

        /// Only the reviewed words are written and exported
        bool onlyReviewed = false;

        /// Review data are stored in the document (PDF-10)
        bool keepReviewData = false;

        /// Project, whose results are used for the unchanged pages (empty = none)
        QString projectFile;

        /// The results are saved into the project (empty = not saved)
        QString saveProjectFile;

        /// The outputs are written even if the recognition of some pages failed
        bool allowPageErrors = false;

        /// Creates the configuration of the file from the configuration of the project
        /// (nullptr, if no project is used). Returns an error (translated) or an empty string.
        std::function<QString(const PDFOCRProject* project, PDFOCRConfiguration* configuration)> configure;

        /// Selects the pages of the document (optional, all pages otherwise). Returns
        /// an error (translated) or an empty string.
        std::function<QString(PDFInteger pageCount, std::vector<PDFInteger>* pages)> selectPages;
    };

    struct PDF4QTLIBCORESHARED_EXPORT FileResult
    {
        enum class Status
        {
            Success,    ///< All requested outputs were written (stage Permissions: the document only, its text must not leave it)
            Skipped,    ///< Nothing was written (permissions, no recognized page, nothing to write)
            Failed      ///< The file failed, nothing was written
        };

        /// Stage of the failure or of the skip
        enum class Stage
        {
            None,
            Reading,        ///< The document cannot be read
            Permissions,    ///< The document cannot be written (permissions, certification), or its text cannot be exported (isTextRefused)
            Project,        ///< The project cannot be read
            Configuration,  ///< The configuration, the outputs or the page selection are invalid
            Recognition,    ///< Critical error of the recognition, or it was canceled
            PageErrors,     ///< Some pages failed and allowPageErrors is not set
            NothingToWrite, ///< No page has a text, which can be written
            Writing,        ///< The document, an export or the project was not written
        };

        Status status = Status::Failed;
        Stage stage = Stage::None;

        /// The exports and the project were requested, but the document does not allow
        /// copying of its content, so they were not written
        bool isTextRefused = false;

        /// Error, or the reason of the skip (translated)
        QString message;

        /// Reports of the written outputs (translated)
        QStringList messages;

        /// Warnings of the recognition (translated)
        QStringList warnings;

        int pageCount = 0;
        Result result;
        PDFOCRApplyProcessor::Plan plan;
        PDFOCRApplyProcessor::Result writeResult;
        qint64 elapsedMilliseconds = 0;
    };

    /// Processes the file, see FileTask. The settings give the policy of the decisions,
    /// the model manager and the rendering; the configuration, the pages, the project
    /// and the file name are set from the task. The same requirements as for run apply.
    /// No exception escapes from the function (an unexpected one fails the file).
    static FileResult processFile(const FileTask& task,
                                  const Settings& settings,
                                  const ProgressCallback& progress,
                                  const PDFOperationControl* operationControl);

    /// Why an output of a file must not be written
    struct OutputConflict
    {
        enum class Kind
        {
            None,
            OverInput,      ///< The output is a file, which is read by the run
            OverOutput      ///< The output is written twice
        };

        Kind kind = Kind::None;

        /// Explanation (translated)
        QString message;
    };

    /// Returns the files written by the task
    static QStringList getOutputFiles(const FileTask& task);

    /// Checks the outputs of all \p tasks of one run before the first of them is processed:
    /// no output may be a file read by any task, nor an output of the same or of another task
    /// (then both of them have the conflict). The files are compared by their identity
    /// (PDFOCRBatchJob::getPathKey: case, links, relative paths), also when they do not exist
    /// yet. The only output over an input is the project, which is read and saved by the same
    /// task. Returns one item for each task. The function processFile checks its task alone.
    static std::vector<OutputConflict> findOutputConflicts(const std::vector<FileTask>& tasks);

    /// Returns the translated name of the page state
    static QString getPageStateName(PDFOCRPageState state);

    /// Returns the message of the exception, which is being handled. Must be called
    /// only from a catch block (the exception is rethrown and classified).
    static QString getCurrentExceptionMessage();

private:
    static Result runImpl(const PDFDocument* document,
                          const Settings& settings,
                          const ProgressCallback& progress,
                          const PDFOperationControl* operationControl);

    /// Processes the file, the stage is updated by the steps (it is the stage
    /// of the failure, when an unexpected exception is thrown)
    static FileResult processFileImpl(const FileTask& requestedTask,
                                      const Settings& settings,
                                      const ProgressCallback& progress,
                                      const PDFOperationControl* operationControl,
                                      FileResult::Stage* stage);
};

}   // namespace pdf

#endif // PDFOCRDOCUMENTRUNNER_H
