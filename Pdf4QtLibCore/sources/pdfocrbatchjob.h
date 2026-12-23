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

#ifndef PDFOCRBATCHJOB_H
#define PDFOCRBATCHJOB_H

#include "pdfglobal.h"
#include "pdfocrcompression.h"
#include "pdfocrconfiguration.h"
#include "pdfocrheadlessrun.h"
#include "pdfocrparts.h"
#include "pdfocrrunplanner.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace pdf
{

class PDFOCRRuntime;
class PDFOCRTaskRunner;

/// Why a batch with these settings cannot be started (frame convert-ocr-batch-blocked and the
/// checks of a start). The first three are answered by the settings alone
/// (PDFOCRBatchSettings::getBlock: no file is touched, so the confirm button asks it at every
/// change); NoFiles by the list; the others by the plan (PDFOCRBatchJob::requestPlan).
enum class PDFOCRBatchBlock
{
    None,
    NoOutput,           ///< Neither the PDF with the text layer nor an export is checked (frame -blocked)
    InvalidSuffix,      ///< isValidSuffix refuses it, or it is empty while the PDF is written next to the originals (the output would be the input)
    InvalidFolder,      ///< "Into the folder" without a folder, with a relative path, a path that is a file or cannot be made or written
    NoLanguage,         ///< The recognition has no language
    NoFiles,            ///< The list is empty
    OutputIsInput,      ///< An output would be written over an input of the batch (SECURITY_TODO 96)
    OutputsCollide,     ///< Two inputs would write the same output (x/a.pdf and y/a.pdf into one folder)
    InvalidSettings,    ///< PDFOCRConfiguration::validate refuses the configuration of the run
    EngineUnavailable,
    MissingModels,      ///< A language has no installed model (never a download)
    Running             ///< A batch of this job runs
};

/// THE SETTINGS OF A BATCH (stage O6; frame convert-ocr-batch): what the panels Output and
/// Recognition of the tab hold. A value, BUILT BY K12 with its load rule; stored by the tab as ONE
/// JSON object (PDFOCRSettings::readObject / writeObject, scope PDFOCRSettings::SCOPE_BATCH, name
/// STORAGE_NAME). The list of the files is never stored.
///
/// The source of the settings of the recognition is "the last settings of Recognize Text" (the
/// stored configuration, PDFOCRSettings::loadConfiguration) or a stored profile, kept by its NAME
/// (finding D4 of the inventory: the old dialog stored the translated text of the menu item). The
/// source gives the resolution, the layout, the preprocessing, the restrictions and the user
/// words; the panel Recognition gives the languages, the models and the rules of the pages with
/// text - each an OPTIONAL value over the source (nothing stored = what the source says).
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchSettings
{
    enum class Folder
    {
        NextToOriginal,     ///< "Next to the original file"
        Chosen              ///< "Into the folder"
    };

    /// The name of the stored object in the scope PDFOCRSettings::SCOPE_BATCH
    static constexpr const char* STORAGE_NAME = "settings";

    static constexpr const char* DEFAULT_SUFFIX = "_ocr";
    static constexpr int MAXIMUM_SUFFIX_LENGTH = 64;
    static constexpr int MAXIMUM_FOLDER_LENGTH = 4096;

    // ---- Output: where
    Folder folder = Folder::NextToOriginal;
    QString outputDirectory;                    ///< Folder::Chosen: an absolute path; used TRIMMED everywhere (getOutputDirectory - finding D17)
    QString suffix = QLatin1String(DEFAULT_SUFFIX);

    // ---- Output: what
    bool writeDocument = true;                  ///< "Write the PDF with the text layer"
    PDFOCRCompressionMode compressionMode = PDFOCRCompressionMode::Lossless;    ///< "Images": Off or Lossless only (PDFOCRHeadlessRun::isCompressionModeAllowed)
    bool exportText = false;
    bool exportHocr = false;
    bool exportAlto = false;
    bool exportTsv = false;
    bool skipExisting = true;                   ///< "Skip files whose outputs already exist"

    // ---- Recognition
    QString profileName;                        ///< The stored profile the settings come from; empty = the last settings of Recognize Text
    std::optional<QStringList> languages;       ///< "Languages", in their order
    std::optional<PDFOCRModelProfile> modelProfile; ///< "Models"

    /// "Pages that already have text": OnlyPagesWithoutText, ReplaceOwnLayer or ReviewOnly (a batch
    /// has no regions: AddInRegions is not a value here and is read as nothing stored)
    std::optional<PDFOCRExistingTextPolicy> existingText;
    PDFOCRRunPolicy::MixedPages mixedPages = PDFOCRRunPolicy::MixedPages::Skip;  ///< "Pages with text and scanned images"
    bool allowPageErrors = false;               ///< "Write results even if pages fail"
    bool allowReducedResolution = false;        ///< "Reduce resolution of large pages"

    /// The folder as it is used: outputDirectory trimmed and cleaned (QDir::cleanPath); empty for
    /// Folder::NextToOriginal
    QString getOutputDirectory() const;

    /// Something is written: the PDF or at least one export
    bool hasOutput() const { return writeDocument || exportText || exportHocr || exportAlto || exportTsv; }

    /// The checked exports in the order of the frame: Text, hOCR, ALTO, TSV
    std::vector<PDFOCRExportOptions::Format> getExportFormats() const;

    /// What of the settings ALONE stops a start: NoOutput, InvalidSuffix, InvalidFolder (no folder
    /// or a relative one - the disk is not asked), else None. No file is touched.
    PDFOCRBatchBlock getBlock() const;

    /// The configuration of every file of the batch: \p source (the last settings or the profile)
    /// with the values of the panel Recognition over it. Its compression is ALWAYS Off - the
    /// compression of the write is createCompression(), never a value of a stored configuration or
    /// of a profile (a lossy mode there is not carried over; inventory BT02).
    PDFOCRConfiguration createConfiguration(const PDFOCRConfiguration& source) const;

    /// The decisions of a run: mixedPages, correctedPages Skip (a batch has no corrections),
    /// allowReducedResolution
    PDFOCRRunPolicy createPolicy() const;

    /// The compression of the write: compressionMode when PDFOCRHeadlessRun::isCompressionModeAllowed
    /// accepts it, otherwise Off
    PDFOCRCompressionSettings createCompression() const;

    /// The suffix can be a part of a file name: at most MAXIMUM_SUFFIX_LENGTH characters, no
    /// separator of a path, none of < > : " | ? * and no control character, no dot or space at its
    /// end. An empty suffix is valid here (getBlock refuses it where the output would be the input).
    static bool isValidSuffix(const QString& suffix);

    QJsonObject toJson() const;

    /// LOAD RULE (a stored value is untrusted): a missing value, a value of another type and a
    /// value outside of its range give the default of that field ALONE; a suffix isValidSuffix
    /// refuses gives DEFAULT_SUFFIX; a folder longer than MAXIMUM_FOLDER_LENGTH is dropped; a
    /// profile name PDFOCRSettingsStorage::isValidName refuses is dropped; languages are kept only
    /// when there are 1 to PDFOCRConfiguration::MaximumLanguageCount of them and each is a valid
    /// identifier; the compression mode is Off or Lossless (any other stored mode gives the default,
    /// never a lossy one).
    static PDFOCRBatchSettings fromJson(const QJsonObject& object);

    bool operator==(const PDFOCRBatchSettings&) const = default;
};

/// The state of one file of the list (the column Status of the frames convert-ocr-batch*)
enum class PDFOCRBatchFileStatus
{
    Waiting,
    Opening,        ///< The file is read and its pages are analyzed
    Recognizing,    ///< "Recognizing (3/5)": the page in work (recognizedPages + failedPages + 1, at most pagesToRecognize) of pagesToRecognize (frame 131: 2 pages recognized, the third in work)
    Writing,
    Done,
    Skipped,        ///< Nothing was done: the message says why ("Outputs exist", a gate, a password)
    Failed,
    Stopped         ///< The batch was stopped before or inside of the file: nothing of it was written
};

/// One row of the list of the files (frames convert-ocr-batch, -running, -done). Plain data: the
/// message is a sentence of the job and NEVER carries recognized text.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchFileRecord
{
    QString fileName;                   ///< The input: an absolute, cleaned path
    PDFOCRBatchFileStatus status = PDFOCRBatchFileStatus::Waiting;
    int pageCount = -1;                 ///< -1 = not known ("–"): the file was not read yet or cannot be read
    int pagesToRecognize = 0;           ///< The pages of the plan of the file
    int recognizedPages = 0;
    int failedPages = 0;
    qint64 words = -1;                  ///< -1 = none yet ("–")
    qint64 reviewWords = -1;
    qint64 elapsedMilliseconds = -1;
    QString message;
    PDFOCRHeadlessGate gate = PDFOCRHeadlessGate::None;     ///< The gate that left an output out (the message says it)
    QStringList writtenFiles;           ///< The files of this input in place, the PDF first ("Open result", a double click of the row)
    std::vector<PDFInteger> removedLayerPages;  ///< PDFOCRHeadlessResult::removedLayerPages (the message says it too)
};

/// What one input writes (a part of a plan)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchPlanFile
{
    int fileIndex = -1;
    QString documentFileName;           ///< Empty = no PDF is written for this batch
    std::vector<std::pair<PDFOCRExportOptions::Format, QString>> exportFileNames;
    QStringList existingOutputs;        ///< The outputs above that exist now
    bool areAllOutputsExisting = false; ///< Every output exists: with "Skip files…" the file is Skipped with "Outputs exist"
};

/// THE PLAN OF A BATCH: every output of every input, and why the batch cannot start. Made off the
/// thread by PDFOCRBatchJob::requestPlan (it asks the disk once per output), delivered by planReady.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchPlan
{
    PDFOCRPartOutcome outcome;          ///< NotBuilt until BATCHCORE; Done = it can start; Refused = block says why (reason: the sentence)
    PDFOCRBatchBlock block = PDFOCRBatchBlock::None;
    QStringList blockFiles;             ///< OutputIsInput, OutputsCollide: the first outputs concerned, at most PDFOCRBatchJob::MAXIMUM_LISTED_FILES
    QStringList missingModels;          ///< MissingModels: their identifiers
    PDFOCRBatchSettings settings;       ///< The settings the plan was made of
    PDFOCRConfiguration configuration;  ///< PDFOCRBatchSettings::createConfiguration of the source
    quint64 listGeneration = 0;         ///< The list of the files it was made of (PDFOCRBatchJob::getListGeneration); start refuses a plan of another list
    std::vector<PDFOCRBatchPlanFile> files;

    /// Frame convert-ocr-batch-overwrite: "The outputs of 2 files already exist" and the first
    /// names (at most MAXIMUM_LISTED_FILES) of its sentence
    int filesWithExistingOutputs = 0;
    QStringList existingOutputNames;
};

/// What a batch does with an output that exists
enum class PDFOCRBatchExisting
{
    Keep,       ///< "Skip files whose outputs already exist" and the answer "Skip Them": nothing that exists is replaced
    Overwrite   ///< The answer "Overwrite" of the frame convert-ocr-batch-overwrite
};

/// The progress of a batch as values, polled by the tab (frame convert-ocr-batch-running)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchProgress
{
    bool isRunning = false;
    bool isStopping = false;
    int fileCount = 0;                  ///< "Stop (2/6)", "File 3 of 6": the files of the list
    int finishedFiles = 0;              ///< Done, Skipped or Failed
    int currentFile = -1;               ///< The index of the file in work; -1 = none
    PDFOCRHeadlessProgress file;        ///< Its run (pages, workers, the phase)
    qint64 elapsedMilliseconds = 0;     ///< Since the start of the batch
};

/// How a batch ended (frame convert-ocr-batch-done): delivered once per started batch
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchSummary
{
    PDFOCRPartOutcome outcome;          ///< Done; Canceled = stopped by the user
    int succeededFiles = 0;
    int skippedFiles = 0;
    int failedFiles = 0;
    int stoppedFiles = 0;               ///< Not started, or stopped inside
    qint64 pages = 0;                   ///< The pages of the succeeded files
    qint64 words = 0;
    qint64 reviewWords = 0;
    qint64 elapsedMilliseconds = 0;
    QString firstWrittenFile;           ///< "Open Contract_2024_01_ocr.pdf": the first file in place (a PDF when one was written)
};

/// What "Add Folder…" has found
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchFolderScan
{
    PDFOCRPartOutcome outcome;          ///< NotBuilt until BATCHCORE; Failed = the folder cannot be read; Canceled
    QStringList files;                  ///< Absolute paths of the PDF files, sorted by their names
    bool isTruncated = false;           ///< A bound was reached (MAXIMUM_FILES, MAXIMUM_FOLDER_ENTRIES): the rest is not listed
    int skippedLinks = 0;               ///< Links, junctions and shortcuts that were not followed
};

/// What addFiles did
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchAddResult
{
    PDFOCRPartOutcome outcome;          ///< NotBuilt until BATCHCORE; Refused while a batch runs
    int added = 0;
    int duplicates = 0;                 ///< Already in the list (the same path key)
    int notPdf = 0;                     ///< A name that does not end with ".pdf" (a dropped file of another kind is not added)
    int overLimit = 0;                  ///< Left out because the list holds MAXIMUM_FILES
};

/// THE BATCH OF RECOGNIZE TEXT (stage O6; frames convert-ocr-batch*): the list of the input files
/// and their run, one PDFOCRHeadlessRun per file. BUILT BY PACKAGE BATCHCORE; until then every
/// request answers NotBuilt and does nothing. Widget free; one object per batch tab, a child of the
/// GUI of the tab. The functions are virtual so that the tests of the tab (package BATCHTAB, built
/// at the same time) can put a scripted job in its place; the application always uses this class.
///
/// THE CONTRACT (K12; BATCHCORE builds exactly this and asks nobody).
///
/// THREADS AND MEMORY. The files run IN SEQUENCE, ONE OPEN DOCUMENT AT A TIME; the pages of the
/// file in work run in parallel in the one job controller of the runtime (PDFOCRRun over
/// PDFOCRRuntime::startJob, the workers of the configuration). No second pool, no second
/// controller: a pool per file in parallel would multiply the workers, the engines and the raster
/// budget of the configuration by the files. A file is read OFF this thread (one PDFOCRTaskRunner:
/// the whole document is parsed, as everywhere in the application), its environment is made, the
/// headless run of the file runs in this thread (its works off it), and the document is released
/// before the next file is read. The job holds a recognition lease of the runtime
/// (PDFOCRRuntime::acquireRecognitionLease) from start() until finished - also between two files -
/// so the language models are not managed under a batch. Nothing here waits; the progress is
/// getProgress (values, polled), a row that changed is told by fileChanged in this thread.
///
/// THE LIST. addFiles takes absolute paths, opens NO file, leaves out names without the suffix
/// ".pdf" (compared without case; a dropped file of another kind is never added), paths already in
/// the list (getPathKey) and everything over MAXIMUM_FILES; the order of the list is the order of
/// the adds. requestFolder lists a folder OFF the thread: PDF files of the folder and of its
/// subfolders down to \p depth levels (0 = the folder alone, the default DEFAULT_FOLDER_DEPTH; at
/// most MAXIMUM_FOLDER_DEPTH), a link, a junction and a shortcut is NEVER followed (counted in
/// skippedLinks), at most MAXIMUM_FOLDER_ENTRIES entries are looked at and at most MAXIMUM_FILES
/// files returned (isTruncated); canceled by a new request and by the end of the job. The page
/// count of a waiting file (the column Pages before the run) is read by a pass of the job OFF the
/// thread, one file at a time in the order of the list (the files already known keep their count); a
/// file that needs a password or cannot be read keeps -1. Linear in the files; getKnownPageCount is
/// kept, not summed per call. NEVER MORE THAN ONE READ OF THE PASS IN FLIGHT (R13a-4): the reader
/// cannot be canceled, so a read is never abandoned to start the next one - a change of the list or
/// start() lets the read in flight end, its count goes to its file wherever the file is now (by its
/// key; a removed file gets nothing and is not read again), and the pass goes on after it. The end of
/// the job cancels the read (its result reaches nobody; PDFExecutionPolicy::finalize waits for it).
///
/// A PASSWORD: a batch asks NOTHING. A file is opened with an empty password; one that needs a
/// password is Skipped with getPasswordNeededText (the user recognizes it in Recognize Text).
///
/// THE PLAN (requestPlan, off the thread; the newest request wins): for every input the name of
/// every output (getOutputFileName: the folder of the input or the chosen folder, the base name of
/// the input, the suffix, the extension "pdf" or PDFOCRExportJob::getFileSuffix of the format),
/// whether it exists now, and the blocks of PDFOCRBatchBlock. THE RULE OF SECURITY_TODO 96: the
/// path key (getPathKey) of every output is looked up in the keys of ALL inputs (OutputIsInput)
/// and of all other outputs (OutputsCollide) - two hash sets, linear in the files; a batch with
/// either is not started, whatever the user would answer. No output is renamed to avoid a
/// collision: a name the user did not see is never made up.
///
/// EXISTING OUTPUTS. PDFOCRBatchExisting::Keep: an output that exists is never replaced - a file
/// whose outputs all exist is Skipped with getOutputsExistText and is not even opened, a file with
/// some of them gets the missing ones and its message says what was kept. Overwrite (only after
/// the answer of the frame convert-ocr-batch-overwrite): the outputs are replaced by the commit of
/// the headless run. The tab asks that frame only when "Skip files…" is off and the plan has
/// existing outputs; "Skip Them" is Keep.
///
/// THE GATES OF A FILE (PDFOCRHeadlessRun::getTextLayerGate, getTextGate - no rule of its own):
/// each requested output of the file is asked. An output a gate refuses is left out and named in
/// the message of the row with PDFOCRHeadlessRun::getGateText; when no output is left, the file is
/// Skipped with that sentence and is not recognized at all. So a document that forbids copying
/// gets its PDF with the text layer and no export; a document that forbids changes gets its
/// exports and no PDF. Nothing is ever asked in the middle of a run.
///
/// STOP (frame -running, "Stop (2/6)"): stop() returns at once; the file in work is stopped
/// (PDFOCRHeadlessRun::stop: nothing of it is written) and becomes Stopped; the files not started
/// stay Waiting (they are counted in PDFOCRBatchSummary::stoppedFiles); the files already Done keep
/// their outputs. finished(summary Canceled) comes when the run of the file has ended.
///
/// CLOSING THE TAB (frame -close): the GUI asks; "Stop and Close" calls stop() and the tab closes
/// when the job has stopped (finished came; at once when it does not run any more) - the tab never
/// goes while a file is still in work. The destructor and abandon() (the retire of the owner) release everything without
/// a wait and without a signal: the run of the file is abandoned (the runtime keeps its controller until the
/// workers have ended), a commit in progress is rolled back by the work that holds it; the files already
/// committed stay.
///
/// Bounds: MAXIMUM_FILES files; per file the bounds of PDFOCRHeadlessRun. Thread: the thread of
/// the owner (GUI).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRBatchJob : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRBatchJob(PDFOCRRuntime* runtime, QObject* parent);
    virtual ~PDFOCRBatchJob() override;

    static constexpr int MAXIMUM_FILES = 10000;
    static constexpr int DEFAULT_FOLDER_DEPTH = 0;
    static constexpr int MAXIMUM_FOLDER_DEPTH = 8;
    static constexpr int MAXIMUM_FOLDER_ENTRIES = 100000;
    static constexpr int MAXIMUM_LISTED_FILES = 10;

    PDFOCRRuntime* getRuntime() const { return m_runtime.data(); }

    // ------------------------------------------------------------------ the list

    virtual PDFOCRBatchAddResult addFiles(const QStringList& fileNames);
    virtual PDFOCRPartOutcome requestFolder(const QString& folder, int depth);
    virtual PDFOCRPartOutcome removeFile(int index);
    virtual PDFOCRPartOutcome clearFiles();
    virtual int getFileCount() const;
    virtual PDFOCRBatchFileRecord getFile(int index) const;

    /// Grows with every change of the list (add, remove, clear), not with a change of a record
    virtual quint64 getListGeneration() const;

    /// The sum of the known page counts of the list ("6 files · 109 pages"); kept by the job
    virtual qint64 getKnownPageCount() const;

    /// TESTS (R13a-4): \p observer runs in the worker at the start of every read of the page-count pass, with the
    /// name of the file, before the file is read (it may wait; it must return). Each read captures the observer of
    /// its start. nullptr = none.
    void setCountReadObserver(std::function<void(const QString&)> observer) { m_countReadObserver = std::move(observer); }

    // ------------------------------------------------------------------ the plan and the run

    /// Starts the plan of the list with \p settings and the source configuration \p source (see the
    /// class); planReady brings it. Refused while a batch runs.
    virtual PDFOCRPartOutcome requestPlan(const PDFOCRBatchSettings& settings, const PDFOCRConfiguration& source);

    /// Starts the batch of a plan that is Done and was made of the list of now. \p existing is
    /// asked only for the outputs that exist.
    virtual PDFOCRPartOutcome start(const PDFOCRBatchPlan& plan, PDFOCRBatchExisting existing);
    virtual void stop();

    /// The end of the owner that is retired but not deleted yet (in any state, also while only a scan, a plan or a count
    /// runs): the file in work is abandoned (PDFOCRHeadlessRun::abandon), every work is canceled and NOTHING is emitted
    /// any more. Final: the job refuses every later request. The lease is returned by the LAST statement: its slots are
    /// foreign code and this object may be gone afterwards.
    virtual void abandon();

    virtual bool isRunning() const;
    virtual PDFOCRBatchProgress getProgress() const;

    // ------------------------------------------------------------------ the rules as functions

    /// The whole path of an output of \p inputFileName (an absolute path): the folder of the input
    /// or PDFOCRBatchSettings::getOutputDirectory, then the name of the input without its last
    /// suffix, the suffix of the settings, a dot and \p extension. BUILT BY K12. The bidirectional
    /// controls of the name of the input (U+061C, U+200E, U+200F, U+202A - U+202E, U+2066 - U+2069)
    /// are left out of the derived name (R13b-11); two outputs that then meet are OutputsCollide.
    static QString getOutputFileName(const QString& inputFileName, const PDFOCRBatchSettings& settings, const QString& extension);

    /// THE KEY TWO PATHS ARE COMPARED BY (SECURITY_TODO 96): equal keys = the same file. The
    /// canonical path of the file when it exists (links resolved by the system), else the canonical
    /// path of its folder with its name; then one Unicode form (NFC) and one case - ALWAYS folded,
    /// also on a file system that tells cases apart (two names that differ only by case are then
    /// treated as one file: the batch is refused, never a file lost). Empty for a path without a
    /// folder that exists. Asks the disk; called off the thread by the plan. NotBuilt (empty) until
    /// BATCHCORE, whose rows say what the system resolves (a link, a junction, a short name) and
    /// what it does not (a hard link - there the commit by rename keeps the other name's content).
    static QString getPathKey(const QString& fileName);

    /// The sentences of a row that have no frame of their own
    static QString getOutputsExistText();           ///< "Outputs exist" (frame -running)
    static QString getPasswordNeededText();
    static QString getBlockText(PDFOCRBatchBlock block);

Q_SIGNALS:
    /// The list changed (rows added, removed, cleared)
    void filesChanged();

    /// The record of one file changed (its status, its counts, its page count)
    void fileChanged(int index);

    void folderScanned(const pdf::PDFOCRBatchFolderScan& scan);
    void planReady(const pdf::PDFOCRBatchPlan& plan);

    /// The batch has ended: emitted once per started batch, last
    void finished(const pdf::PDFOCRBatchSummary& summary);

private:
    void onFolderScanned(int generation);
    void onPlanFinished(int generation);
    void onCountFinished(int generation);
    void onOpenFinished(int generation);
    void onFileFinished(const pdf::PDFOCRHeadlessResult& result);
    void onNextFileQueued();

    /// Why no request is taken now: a batch runs, or the job was given up (abandon); empty = requests are taken
    QString getRequestRefusal() const;

    /// The list has changed: the generation grows, a plan in work is dropped, the pass of the page counts begins again
    void takeListChange();

    /// The pass of the page counts: the next file without a known count (from the cursor; linear in the list)
    void startCountPass();

    /// The next file of the run is taken from the event loop (at most one call is queued)
    void queueNextFile();

    /// The run of the file \p index: the outputs it needs, then its read off the thread
    void startFile(int index);

    /// The read file goes to its headless run, with the outputs its permissions allow
    void startRecognition(int index, PDFDocumentPointer document, int pageCount);

    /// The record of the file is final (Done, Skipped, Failed, Stopped)
    void endFile(int index, PDFOCRBatchFileStatus status, const QString& message);

    /// The one end of a started batch: the lease returned, finished(summary) last
    void finishBatch(bool isCanceled);

    /// The record of a file with the progress of its run, when it is the file in work
    PDFOCRBatchFileRecord getLiveRecord(int index) const;

    QPointer<PDFOCRRuntime> m_runtime;

    // The list
    std::vector<PDFOCRBatchFileRecord> m_files;
    std::vector<QString> m_fileKeys;                ///< getPathKey of each file
    std::vector<bool> m_isCountTried;               ///< The pass of the page counts has read the file (also in vain)
    QSet<QString> m_keys;                           ///< The keys of the list (duplicates)
    quint64 m_listGeneration = 0;
    qint64 m_knownPageCount = 0;

    // The works off the thread (children)
    PDFOCRTaskRunner* m_folderRunner = nullptr;
    PDFOCRTaskRunner* m_planRunner = nullptr;
    PDFOCRTaskRunner* m_countRunner = nullptr;
    PDFOCRTaskRunner* m_openRunner = nullptr;
    size_t m_countCursor = 0;
    int m_countIndex = -1;                          ///< The file of the read in flight when it started (a hint: the list may have changed)
    QString m_countKey;                             ///< The key of the file of the read in flight (empty = none)
    std::function<void(const QString&)> m_countReadObserver;    ///< Tests only (setCountReadObserver)

    // The last requestPlan: a plan of other inputs is stale
    bool m_hasPlanRequest = false;
    quint64 m_planListGeneration = 0;
    PDFOCRBatchSettings m_planSettings;
    PDFOCRConfiguration m_planConfiguration;

    // The run
    bool m_isRunning = false;
    bool m_isStopping = false;
    bool m_isAbandoned = false;                     ///< abandon() was called: nothing starts and nothing is emitted any more
    bool m_hasLease = false;
    bool m_isNextQueued = false;
    PDFOCRBatchPlan m_runPlan;
    PDFOCRBatchExisting m_existing = PDFOCRBatchExisting::Keep;
    int m_currentFile = -1;
    int m_finishedFiles = 0;
    PDFOCRHeadlessRun* m_headless = nullptr;        ///< A child: the run of the file in work (a finished one is deleted from the event loop)
    QString m_fileDocumentName;                     ///< The PDF the file in work writes (empty = none)
    std::vector<std::pair<PDFOCRExportOptions::Format, QString>> m_fileExports;     ///< The exports the file in work writes
    QString m_fileNotes;                            ///< What the file in work left out before its run (kept outputs, gates)
    std::vector<PDFOCRHeadlessGate> m_fileGates;    ///< The gates of the file in work
    QElapsedTimer m_runTimer;
    QElapsedTimer m_fileTimer;
    PDFOCRBatchSummary m_summary;
};

}   // namespace pdf

#endif // PDFOCRBATCHJOB_H
