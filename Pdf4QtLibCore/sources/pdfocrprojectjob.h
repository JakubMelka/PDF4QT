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

#ifndef PDFOCRPROJECTJOB_H
#define PDFOCRPROJECTJOB_H

#include "pdfglobal.h"
#include "pdfocrparts.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRTaskRunner;
struct PDFOCRProject;

/// What an opened project file says about the held revision, BEFORE anything is loaded: the GUI
/// shows it and the user chooses
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRProjectMatch
{
    PDFOCRPartOutcome outcome;                  ///< NotBuilt until stage O4; Failed = the file cannot be read (the reason)
    quint64 revision = 0;
    QString fileName;
    bool isSameDocument = false;                ///< The fingerprint of the document is equal
    std::vector<PDFInteger> matchingPages;
    std::vector<PDFInteger> changedPages;       ///< Loaded for review only when the user asks for all
    std::vector<PDFInteger> missingPages;       ///< Beyond the pages of the document
    bool isEngineReplaced = false;              ///< The engine of the project is not available (load rule of PDFOCRSettings)
    QString projectEngineId;

    // Stage O4 (K11), the facts of the frames convert-ocr-project-mismatch and -project-loaded:
    QDateTime savedTime;                        ///< "saved Oct 4, 2026, 4:20 PM" (PDFOCRProject::modified; invalid = not shown)
    int droppedRegions = 0;                     ///< Regions of the file left out by the validation (outside of their page, invalid values)
    int droppedPageSettings = 0;                ///< Page exceptions of the file left out by the validation (a page the document does not have, invalid values)
    int droppedRedactionMarks = 0;              ///< R12c-2: records whose marks of the words under redactions were dropped (words x redactions above PDFOCRProjectRules::MaximumExcludedRegionChecks)

    /// R12c-8: the results of removed pages (parked when the file was saved: records at or past the page count of
    /// the file) - their indices of the loaded project (past the pages of the document: every load parks them),
    /// apart from missingPages; the page labels of the first MaximumParkedPageLabels of them (empty = no label)
    std::vector<PDFInteger> parkedPages;
    QStringList parkedPageLabels;
    static constexpr int MaximumParkedPageLabels = 10;

    /// The dialog of the mismatch is shown: some page of the file is not a matching page
    bool isMismatch() const { return !changedPages.empty() || !missingPages.empty() || !parkedPages.empty(); }
};

/// What a save wrote (stage O4, K11; the status "Project saved: Project_Report_2026.ocrproj · 43
/// pages, 3 with corrections" of frame convert-ocr-menus-project)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRProjectSaveReport
{
    PDFOCRPartOutcome outcome;                  ///< NotBuilt until the package; Failed = the file error (its reason); Canceled; Done
    QString fileName;
    int pages = 0;                              ///< Pages with a result in the file
    int correctedPages = 0;                     ///< Of them with a manual correction (PDFOCRSession::hasManualCorrections)
};

/// The document of a project file as the file names it (PDFOCRProjectJob::readDocumentName)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRProjectDocumentName
{
    PDFOCRPartOutcome outcome;                  ///< Done or Failed (the reason)
    QString fileName;                           ///< The name without a folder; empty = the document had no file, or no name of a file is written
};

/// How the user answered the match
enum class PDFOCRProjectLoadChoice
{
    MatchingPagesOnly,
    AllPagesForReview
};

/// THE PROJECT FILE: SAVE AND OPEN (requirement W08). BUILT BY STAGE O4 (package of the project);
/// until then every request answers NotBuilt and reads or writes nothing.
///
/// Save: the fingerprints still missing (the document's too) are computed first by the cancelable
/// overloads of PDFOCRPagePreparer, then the project is serialized and written off the thread (a
/// temporary name, renamed at the end). Open has TWO steps: open(file) reads and validates the
/// file off the thread - the configuration of a project is untrusted: PDFOCRConfiguration::validate
/// and the load rules of PDFOCRSettings are applied before anything is adopted - and reports the
/// PDFOCRProjectMatch; load(choice) then adopts it in the GUI thread (changed pages review only,
/// the checked pages restored, the history of the session cleared).
///
/// One request at a time; a request while the activity of the state is not None is Refused (a
/// run that is finishing first, then the project - decision T3: nothing is queued silently). A new
/// revision cancels a running request and drops an unanswered match.
///
/// Reports: saved(outcome), opened() (getMatch has the answer), loaded(outcome); each last, once
/// per request. Never a wait, never a question; the file comes from PDFAppFileDialogs.
/// Thread: the thread of the state (GUI).
/// Bounds: PDFOCRProjectSerializer bounds the size of a file and of every list in it.
///
/// THE CONTRACT OF STAGE O4 (K11; the package of the project builds exactly this):
///
/// THE FILE NAMES (owner 2026-12-19). The tool SAVES "*.ocrproj" (PDFOCRProject::
/// TOOL_FILE_EXTENSION; getFileNameWithExtension adds it to a name that has neither extension) and
/// OPENS "*.ocrproj" and the old "*.pdf4qt-ocr" (PDFOCRProject::FILE_EXTENSION, the extension
/// of the versions before 2.0). The FORMAT INSIDE IS NOT CHANGED: the same serializer
/// (PDFOCRProjectSerializer), the same FORMAT_VERSION and the same FORMAT_IDENTIFIER
/// "pdf4qt-ocr-project" - the identifier can stay: it is a key inside of the JSON, shown to nobody,
/// it is the ONLY thing by which a file is recognized as a project (never the name of the file),
/// and changing it would make the files of the two programs unreadable for each other.
///
/// SAVE: refused while the activity of the state is not None or a request runs. The project is
/// made from the session in the GUI thread (PDFOCRSession::createProject with the checked pages)
/// and PDFOCRDocumentState::beginWorkSave is called IN THE SAME CALL; the file is written off the
/// thread by QSaveFile; in the slot of the end PDFOCRDocumentState::endWorkSave(token, written)
/// - the one rule of the unsaved work, the job sets no flag of its own - then saved(outcome).
/// The file name of the last written project is kept (getProjectFileName; session data of the
/// state). AN ENCRYPTED DOCUMENT (frame convert-ocr-project-save-encrypted): the project holds the
/// recognized text unencrypted - the GUI asks before it calls save when
/// PDFOCRDocumentFacts::isEncrypted; the job does not ask. THE PERMISSION CopyContent IS THE GATE of a
/// save (the coordinator's decision 5 of stage O4: the project stores the recognized text in a
/// readable form, as the export does): PDFOCRProjectRules::getSavePermissionGuard is its one home,
/// asked by save and by the GUI (the item, the choice "Save Project…" of the leave).
///
/// OPEN IS UNTRUSTED INPUT. open(file) reads off the thread and NOTHING of the file reaches the
/// session or the state before every bound below holds; a file that breaks a "refused" bound is
/// Failed with one reason and is not loaded in part:
///   - kept by the old loader (PDFOCRProjectSerializer, unchanged): the size of the file at most
///     PDFOCRValidator::MaximumProjectFileSize, checked before it is read; the identifier and the
///     version; at most MaximumPages pages, MaximumRegionsPerPage regions and MaximumWordsPerPage
///     words of a page (blocks and original blocks each), MaximumTextLength characters of a word;
///   - NOT kept by the old loader, so checked HERE after it (each a row of the package):
///     refused: PDFOCRValidator::validate of every page record (finite numbers, geometry, the
///       counts of blocks and lines by MaximumWordsPerPage each); a text longer than
///       MaximumTextLength or not valid text in pageLabel, skipReason, error texts, the name of a
///       region, originalText and language of a word, the strings of the provenance; more than
///       MaximumWordsPerPage predecessor ids of a page in total; an analysis list (notes,
///       ambiguity reasons, the rectangles of annotations, redactions and text) longer than
///       PDFOCRPagePreparer bounds it; more than MaximumPages entries of selectedPages or of
///       pageOverrides; a configuration PDFOCRConfiguration::validate refuses after the load
///       rules of PDFOCRSettings have replaced what they replace (an engine that is not installed:
///       isEngineReplaced);
///     dropped and counted (the user's old projects stay readable): a region
///       PDFOCRRegionEdits::checkRegionOfPage refuses for the crop box of its page (an accepted
///       one is clipped to it) and every region above MaximumRegionsPerPage; a page exception
///       PDFOCRRegionEdits::checkPageOverride refuses, or of a page the document does not have;
///       a selected page outside of the document; an order of a region outside of 0 -
///       PDFOCRRegionEdits::MaximumRegionOrder is set to 0;
///     kept within their ranges (R12a-12; no renumbering): an id of a region, a block, a line or a
///       word of the file of at most PDFOCRProjectRules::MaximumIdentifier is KEPT as the file gives
///       it; PDFOCRPageResult::assignIdentifiers (done by the old loader and by
///       PDFOCRSession::loadProject) gives a new id only to an id of 0 or less and to an id that
///       repeats one of the regions, blocks, lines and words before it (one set for all of them; a
///       block naming a repeated region id then belongs to the region that kept the id); the ids
///       of originalBlocks are kept as they are, also when they
///       repeat each other or an id of the blocks. nextId is made again above every id of the
///       record; generation is clamped to 0 - MaximumIdentifier and kept.
///   - the whole file (R12a-1): its objects and arrays before the parser builds them, and the
///     blocks, lines, words and regions of all pages, each within a budget of the size of the file
///     (PDFOCRProjectRules::getJsonContainerBudget, getProjectUnitBudget); the numbers of the
///     geometry and the orientation of a record within the ranges of the preparer (R12a-8).
///   A page index is taken once (the old loader keeps the last of two equal keys) and only when
///   it is 0 or more.
/// Then the MATCH (frame convert-ocr-project-mismatch): the fingerprint of every result of the
/// file against the fingerprint of the same page of the held revision (those the page pass has
/// not delivered yet are computed by the cancelable overloads of PDFOCRPagePreparer in the same
/// work; the environment of the revision is held): matching, different content, not in the
/// document. opened() - getMatch has the answer; the GUI shows the dialog only when isMismatch().
///
/// LOAD: load(choice) is ONE call of PDFOCRDocumentState::setProjectResults in the GUI thread
/// (MatchingPagesOnly: the matching pages and the records without a result; AllPagesForReview:
/// every page of the file - the state itself marks the pages of another content outdated, for
/// review and export only, and parks the pages the document does not have), then
/// setCheckedPages with the selected pages of the file. The job keeps no rule of what a loaded
/// page is. THE WORK IT REPLACES (frame convert-ocr-project-open-unsaved): the GUI asks BEFORE it
/// calls open when PDFOCRDocumentState::hasUnsavedWork ("Save Project…" runs a save and opens
/// after saved(Done); "Discard and Open" opens); the job does not ask and load replaces.
/// WITHOUT AN ENGINE (frame convert-ocr-no-engine, "Open Project…"): open and load need no
/// engine; the loaded results can be reviewed, exported and applied.
///
/// A new revision or the end of the tool cancels a running request (a save: endWorkSave(token,
/// false), no file is left) and drops an unanswered match. The progress of a long request is
/// read by polling atomic counters (no signal from the thread).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRProjectJob : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRProjectJob(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRProjectJob() override;

    /// \p fileName with ".ocrproj" when it ends with neither extension of a project (compared
    /// without case); an empty name stays empty
    static QString getFileNameWithExtension(const QString& fileName);

    /// The name ends with one of the two extensions of a project (a hint for a dropped file; a
    /// file is a project by its content)
    static bool hasProjectExtension(const QString& fileName);

    /// The filters of the file dialogs: "OCR project (*.ocrproj)" for a save; "OCR projects
    /// (*.ocrproj *.pdf4qt-ocr)" for an open
    static QString getSaveFileFilter();
    static QString getOpenFileFilter();

    /// The longest name of a document, which readDocumentName accepts (the limit of the file systems)
    static constexpr int MAXIMUM_DOCUMENT_NAME_LENGTH = 255;

    /// Reads which document the project file \p projectFileName belongs to (a double click on the file: the
    /// program looks for the PDF). Untrusted input within the bounds of open up to the parser; the
    /// rest of the project is not looked at. Any thread; reads the whole file.
    static PDFOCRProjectDocumentName readDocumentName(const QString& projectFileName);

    /// What the last save wrote (outcome NotBuilt before the package)
    PDFOCRProjectSaveReport getSaveReport() const;

    PDFOCRPartOutcome save(const QString& fileName);
    PDFOCRPartOutcome open(const QString& fileName);
    PDFOCRPartOutcome load(PDFOCRProjectLoadChoice choice);
    void cancel();
    bool isRunning() const;

    bool hasMatch() const;
    PDFOCRProjectMatch getMatch() const;

    /// The file of the project of the session (empty = never saved); "Save Project" writes there
    QString getProjectFileName() const;

Q_SIGNALS:
    void saved(const pdf::PDFOCRPartOutcome& outcome);
    void opened();
    void loaded(const pdf::PDFOCRPartOutcome& outcome);

private:
    /// The request the work of the runner does
    enum class Request
    {
        None,
        Save,
        Open
    };

    /// The work of the runner has returned (the thread of the job)
    void onWorkFinished(int generation);

    /// A new revision: the running request is canceled, an unanswered match dropped
    void onRevisionChanged();

    /// Ends the running request as canceled with \p reason and reports it (the last call)
    void cancelRequest(const QString& reason);

    /// Forgets the match and the project of the last open
    void dropMatch();

    /// The state of the job (the workspace deletes it before the parts of later stages: QPointer)
    QPointer<PDFOCRDocumentState> m_state;
    PDFOCRTaskRunner* m_runner = nullptr;           ///< A child: one work at a time
    Request m_request = Request::None;
    quint64 m_requestRevision = 0;                  ///< The revision the running request was made on
    quint64 m_saveToken = 0;                        ///< PDFOCRDocumentState::beginWorkSave of the running save
    PDFOCRProjectSaveReport m_runningReport;        ///< What the running save will report when it is written
    PDFOCRProjectSaveReport m_saveReport;           ///< The last save
    QString m_openFileName;                         ///< The file of the running open
    bool m_hasMatch = false;
    PDFOCRProjectMatch m_match;                     ///< The last match (also a failed or a loaded one)
    std::shared_ptr<const PDFOCRProject> m_project; ///< The validated project of an unanswered match
    std::map<PDFInteger, QByteArray> m_computedFingerprints;   ///< The fingerprints the open computed (pages of the held revision)
};

}   // namespace pdf

#endif // PDFOCRPROJECTJOB_H
