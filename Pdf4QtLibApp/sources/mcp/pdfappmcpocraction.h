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

#ifndef PDFAPPMCPOCRACTION_H
#define PDFAPPMCPOCRACTION_H

#include "pdfappglobal.h"
#include "pdfappmcpcatalogtools.h"
#include "pdfappmcptoolset.h"

#include "pdfglobal.h"
#include "pdfocrcompression.h"
#include "pdfocrconfiguration.h"
#include "pdfocrrunplanner.h"
#include "pdfmcpschema.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace pdf
{

class PDFAppMcpToolInvocation;

/// The arguments of the action ocr, read and checked (PDFAppMcpOcrAction::readArguments)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppMcpOcrArguments
{
    /// The pages of the call (from 0, ascending); never empty
    std::vector<PDFInteger> pages;

    /// The engine codes in the order of the call; empty = the languages of the stored settings
    QStringList languages;

    /// The kind of the models; no value = the one of the stored settings
    std::optional<PDFOCRModelProfile> profile;

    PDFOCRRunPolicy::MixedPages existingText = PDFOCRRunPolicy::MixedPages::Skip;

    /// No value = the stored setting of the tool ("Reduce resolution of large pages")
    std::optional<bool> reduceLargePages;

    /// A page that fails does not stop the write; always true for return_text (the failed pages are in the result)
    bool allowFailedPages = false;

    /// Off or Lossless only
    PDFOCRCompressionMode compression = PDFOCRCompressionMode::Off;

    /// return_text only
    qint64 maximumCharacters = PDFAppMcpToolSet::DEFAULT_TEXT_CHARACTERS;
};

/// THE ACTION ocr OF THE MCP TOOL convert: Recognize Text for an assistant (stage O7 of
/// GUI_overhaul/ocr_tool/plan.md, decision 7). DECLARED by K13, BUILT by the package MCP: the schema, the values of
/// "result" and the reader of the arguments are built, handle() checks the arguments and answers "not built".
///
/// WHY NOT THE GENERIC RUN: PDFDocumentToolOcr writes a plan of reviewed results, it recognizes nothing, and a
/// recognition is no work of one MCP worker - its workers belong to the job controller of PDFOCRRuntime. So the bridge
/// of the tools of the catalog hands the call over at one place (the hook "O7" of PDFAppMcpCatalogToolHandler::handle),
/// this class runs ONE PDFOCRHeadlessRun in the GUI thread, and a written document goes back to the bridge as a finished
/// result (PDFAppMcpCatalogTools::commitPreparedResult): the permission, the question, keep / save_copy / overwrite,
/// the undo step and the activity are the ones of every tool.
///
/// WHILE convert.ocr IS IN PDFAppMcpCatalogTools::getExcludedToolIds no assistant sees or calls the action (the host
/// refuses it as unknown). MCP takes it out of that list as its LAST step, together with the section of
/// resources/mcp/docs/tools/convert.md; convert.ocr-batch and pages.prepare-scans stay in the list for good
/// (owner 2026-12-22).
///
/// ----------------------------------------------------------------------------------------------------------------
/// A. THE ARGUMENTS (createInputSchema, readArguments - built)
///  A1  pages: ranges numbered from 1; omitted = all pages. A page named twice is recognized once. keep, save_copy and
///      overwrite take any number of pages; return_text at most MAXIMUM_TEXT_PAGES (50) in one call - without pages the
///      first 50, the result continues with nextPage. A named list of more than 50 pages is an error.
///  A2  languages: 1 to PDFOCRConfiguration::MaximumLanguageCount (32) engine codes ("ces", "eng"), each once, the
///      order is the order of the engine; omitted = the languages of the stored settings.
///  A3  profile: fast, standard, best; omitted = the stored settings.
///  A4  existingText (pages with text and a scanned image): skip (default), mask (recognize the image with the text
///      masked), recognize (only return_text: recognized for reading, never written). Pages of digital text are skipped
///      always, with their reason. There is no page with corrections: the run has a state of its own (H1).
///  A5  reduceLargePages: omitted = the stored setting; false = a too large page fails with its reason.
///  A6  allowFailedPages (default false; keep, save_copy, overwrite): false = one failed page writes nothing.
///  A7  compression: off (default), lossless (keep, save_copy, overwrite). A lossy mode is no value of the schema and
///      PDFOCRHeadlessRun::isCompressionAllowed refuses it once more: nobody reviews the images of this run.
///  A8  maxCharacters (return_text): MINIMUM_TEXT_CHARACTERS to PDFAppMcpToolSet::MAXIMUM_TEXT_CHARACTERS.
///  A9  A value the result would ignore is an error naming it (A4 recognize without return_text, A6 / A7 with it, A8
///      without it); so is an unknown property. Everything else of the settings (layout, resolution, image, user
///      words) comes from the stored configuration of the tool and is no argument.
///  A10 The path of save_copy is checked by the bridge as for every tool (PDFAppMcpArguments::checkPath, an existing
///      file refused); the action adds no rule.
///
/// B. THE GATES, before anything starts, each in ONE place. The order is the order of the checks:
///  B1  The permission of the assistant for the value of "result": getResultPermissions (Read; Edit; Files).
///  B2  The document: getDocumentRefusal, isLocked, getCopyOnlyText, a file that can be written, isBlockedByOperation,
///      isWindowLeaving, a modal dialog - the checks of the bridge, not repeated here (MCP moves them into one
///      function of the bridge that both callers use, or calls them; it writes no copy).
///  B3  Recognize Text open on the same tab with work that is not applied, or running: keep and overwrite are refused
///      (PDFAppMcpContentTool::checkUnsavedWork answers it by the page of the tool: DeniedBusy); save_copy and
///      return_text read the snapshot and go on.
///  B4  A recognition is prepared or runs anywhere in the application (PDFOCRRuntime::getActiveRecognitionCount > 0:
///      the tool in any tab, the batch, another call): DeniedBusy, getBusyText. See H2.
///  B5  Models are imported or removed: the sentence of PDFOCRRuntime::getRecognitionStartRefusal, DeniedBusy.
///  B6  PDFOCRHeadlessRun::check with the facts of the tab (PDFOCRDocumentFacts::create, canModify / canCopyContent
///      of PDFAppDocumentPermissions - an unlocked owner password counts):
///       - EngineUnavailable: the build has no engine; getGateText. The action is offered in such a build too: the
///         tool page opens there as well and says the same (frame no-engine).
///       - MissingModels: getMissingModelsText - the names of the missing models and "Settings > Language models of
///         text recognition" where the USER installs them. NEVER a download, never a question to download.
///       - ModifyNotPermitted, CertifiedNoChanges (a write) and CopyNotPermitted (return_text): getGateText, and for
///         a permission PDFAppDocumentPermissions::getMcpRefusalText (the user can unlock the document).
///      A document that forbids copying but allows changes IS written: the layer stays inside of the document. Then no
///      word of it is in the answer, the question, the activity or a message - only numbers (SECURITY_TODO 95).
///  B7  The bound J-3 of the perspective corners is not reached from here: corners exist only in a page exception of a
///      session or of a project, and the state of this run is made from the stored configuration, in which the tool
///      never writes any. The JSON of that configuration could carry them all the same (a database written by
///      hand), so MCP RESETS configuration.preprocessing.perspective before the check; PDFOCRRun::start checks the
///      corners of every page once more.
///
/// H. THE RUN
///  H1  It runs on the document of the tab in memory - the snapshot of the call (PDFAppDocument::getSnapshot: the
///      revision, unsaved changes included), never on the file. One PDFOCRHeadlessRun, a child of an object of this
///      class that is a child of the host; the environment is made from the snapshot, so a tab closed meanwhile does
///      not take the document away.
///  H2  ONE recognition of an assistant at a time, and only while no other one is prepared or runs. Why: the job
///      controller of the runtime divides one set of workers and one budget of memory among its jobs; a second job
///      gives no more text per minute, it slows the user's one. There is NO second pool and no queue: the assistant is
///      told to try later. The user is never blocked: his recognition may start while the one of an assistant runs.
///  H3  Progress: getProgress of the run read by a timer (100 ms, as PDFAppMcpCatalogToolProgress) into notifyProgress of
///      the call: "Recognizing page 12 of 40", then "Writing the text layer". Never a word of the text.
///  H4  Cancel (the client, a stopped server, a disconnected assistant): PDFMcpCall::isCanceled is read by the same
///      timer and stops the run (stop() reaches the engine inside of a page). NOTHING is kept: no text, no document, no
///      file; the call ends as every canceled one.
///  H5  The document has a newer version when the run ends: keep and overwrite are refused (getDocumentChangedText;
///      never a silent second recognition - it takes minutes); save_copy writes the snapshot, return_text answers.
///  H6  The end of the host, of the application or of the runtime: the run is released by its owner, the call is
///      finished by the host, nothing is written.
///
/// Q. THE QUESTION, after the run and before the write (the job of the bridge; only when the permission is Ask or the
///      result overwrite, as for every tool). ITS ROWS OF FACTS, for this action only (isOcrAction in the bridge, as
///      isPageNumbers): "Pages with a text layer" (the ranges), "Recognized words", "Words to review" (the words below the
///      threshold - nobody has read them), "Languages", "Models", then - only when not empty - "Pages skipped", "Pages
///      failed" and one row per lossNotes sentence. return_text needs only Read and asks nothing more than a read.
///
/// R. THE RESULT (createOutputSchema - built)
///  R1  The write: the members of every tool (status, message, facts, documentId, title, undoDescription, path, note)
///      and the numbers pageCount, recognizedPages, skippedPages, failedPages, words, reviewWords, notes (lossNotes)
///      and issues (at most MAXIMUM_ISSUES pages with their reason, issuesOmitted when there are more). message says
///      that nobody has reviewed the words.
///  R2  keep is one undo step "%1 ran %2" and the usual notification with Undo; the tab shows the same page, the text
///      can be searched and selected; Recognize Text opened later sees the layer as its own.
///  R3  return_text: textPages (page, label, text) of whole pages up to maxCharacters, truncated, nextPage, origin
///      "document" and the same numbers - the paging of text.get_text (PDFAppMcpTextJob::executeGetText): the rest is
///      asked by pages, there is no other mechanism. The text of a page comes from PDFOCRHeadlessPageRecord::text
///      (isTextPerPage) - no discarded word, the characters of PDFOCRTextExporter - and goes through
///      PDFAppMcpReadSupport::sanitizeContent (control characters, lone surrogates).
///      Every call recognizes its pages again: nothing is cached between two calls.
///  R4  Nothing to recognize (every page skipped): status nothing-to-do with the reasons, nothing is written or asked.
///
/// THE ROWS MCP WRITES are listed with these numbers in GUI_overhaul/phase2_briefs/ocr_o7_k13_state.md, section B.
/// GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMcpOcrAction
{
public:
    PDFAppMcpOcrAction() = delete;

    static constexpr const char* TOOL_ID = "convert.ocr";
    static constexpr const char* ACTION_NAME = "ocr";

    static constexpr int MAXIMUM_TEXT_PAGES = PDFAppMcpToolSet::MAXIMUM_TEXT_PAGES;     ///< return_text, one call
    static constexpr int MINIMUM_TEXT_CHARACTERS = 1000;
    static constexpr int MAXIMUM_LANGUAGE_LENGTH = 64;                                  ///< Characters of one engine code
    static constexpr int MAXIMUM_ISSUES = 100;                                          ///< Pages with a reason in the result

    static bool isOcrAction(const QString& toolId);

    /// The values of "result", the default first: keep, save_copy, overwrite, return_text
    static QStringList getResultValues();

    static PDFMcpSchema createInputSchema();
    static PDFMcpSchema createOutputSchema();

    /// The contract of the action for tools/list: its texts, its two schemas; the permission Read (B1 checks the rest
    /// by the value of "result")
    static PDFAppMcpActionSpec createActionSpec();

    /// Reads the object of the action (A1 - A9) for the value of "result" and the pages of the document.
    /// \returns std::nullopt and every error in \p errorText
    static std::optional<PDFAppMcpOcrArguments> readArguments(const QJsonObject& actionArguments, PDFAppMcpToolResultMode mode, PDFInteger pageCount, QString* errorText);

    /// The call of the action, from the bridge of the tools of the catalog. It finishes the call by itself.
    /// NOT BUILT: the value of "result", the document and the arguments are checked, then getNotBuiltText is the answer
    static void handle(const PDFAppMcpToolInvocation& invocation);

    static QString getNotBuiltText();
};

}   // namespace pdf

#endif // PDFAPPMCPOCRACTION_H
