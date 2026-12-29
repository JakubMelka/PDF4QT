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

// Batch Recognize Text in the core, joint stage O5 + O6 + O8, the skeleton of
// K12: the settings of the batch with their blocks, their load rule and what they make of the settings of Recognize
// Text; the names of the outputs; the gates of the run without a review (ISO 32000-2, Table 22: bit 4 Modify, bit 5
// CopyContent; 12.8.2.2: a certification with the permission 1 allows no change); the catalog row and the core tool of
// the batch. Every expected value is the contract of pdfocrbatchjob.h / pdfocrheadlessrun.h or the frames
// convert-ocr-batch*.
//
// The package BATCHCORE (stage O6) adds the rows of what it built: the run without a review (its gates, its outputs, its
// stop and its end), the list of the batch (adds, duplicates by the path key, the bound, the folder scan without links),
// the plan with the blocks of SECURITY_TODO 96, the run of the files (one lease, the gates of SECURITY_TODO 95 per
// output, a password, a broken file, existing outputs, stop) and the commit of the files of one input. The recognition
// is the test engine (pdftest::TestOcrEngineFactory); every file of a row is under the temporary folder of the test - no
// network, no host, nothing outside of it.

#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool_ocrbatch.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumentwriter.h"
#include "pdfconstants.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocumenttool.h"
#include "pdffilerename.h"
#include "pdfocrbatchcommit.h"
#include "pdfocrbatchjob.h"
#include "pdfocrbatchplanner.h"
#include "pdfocrdocumentrunner.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrexportjob.h"
#include "pdfocrheadlessrun.h"
#include "pdfocrruntime.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfsecurityhandler.h"
#include "testocrengine.h"

#include <QtTest>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#endif

using namespace pdf;

/// The test engine under the identifier of the engine with managed models (the check of the models of a run)
class OCRBatchManagedEngineFactory : public pdftest::TestOcrEngineFactory
{
public:
    virtual QString getIdentifier() const override { return QStringLiteral("tesseract"); }
    virtual bool usesManagedModels() const override { return true; }
};

/// Calls a function at the end of the first export job of a watched run, after the slot of the run. The job is a child of
/// the run, made right before it starts: the connection is queued by its ChildAdded, so it comes before the end of its work
class OCRBatchExportWatcher : public QObject
{
public:
    explicit OCRBatchExportWatcher(PDFOCRHeadlessRun* run, std::function<void()> function) :
        m_function(std::move(function))
    {
        run->installEventFilter(this);
    }

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::ChildAdded)
        {
            QPointer<QObject> child = static_cast<QChildEvent*>(event)->child();
            QMetaObject::invokeMethod(this, [this, child]()
            {
                if (PDFOCRExportJob* job = qobject_cast<PDFOCRExportJob*>(child.data()))
                {
                    connect(job, &PDFOCRExportJob::finished, this, [this]()
                    {
                        if (std::function<void()> function = std::exchange(m_function, nullptr))
                        {
                            function();
                        }
                    });
                }
            }, Qt::QueuedConnection);
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_function;
};

class OCRBatchTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void settingsDefaults();
    void blockRules();
    void suffixRule();
    void outputNames();
    void storedSettingsRoundTrip();
    void storedSettingsLoadRule();
    void configurationOfTheBatch();
    void policyAndCompressionOfTheBatch();
    void headlessGates();
    void headlessGateTexts();
    void catalogRowOfTheBatch();
    void batchToolIsNoRun();
    void emptyRequestsAnswer();

    // BATCHCORE: the run without a review
    void headlessRefusals();
    void headlessWritesTheLayerAndExports();
    void headlessText();
    void headlessGatesOfTheOutputs();
    void headlessRefusesACopyWithAnotherEncryption();
    void headlessPageErrors();
    void headlessStopAndEnd();

    // BATCHCORE: the commit of the files of one input
    void commitKeepsAndReplaces();
    void commitSecondRenameFails();
    void commitLeavesNoTemporaryFile();

    // BATCHCORE: the list, the folder, the path keys
    void pathKeys();
    void pathKeyOfALink();
    void addFilesRules();
    void addFilesBound();
    void folderScan();
    void folderScanBounds();
    void folderScanSkipsLinks();

    // BATCHCORE: the plan (SECURITY_TODO 96)
    void planOutputs();
    void planBlocksOutputOverInput();
    void planBlocksOutputOverInputByALink();
    void planBlocksCollisions();
    void planBlocksOfTheSettings();
    void planOfAnOlderListIsDropped();
    void startRefusesAStalePlan();

    // BATCHCORE: the run of the files
    void runWritesTheOutputs();
    void runGatesOfPermissions();
    void runPasswordAndBrokenFile();
    void runExistingOutputs();
    void runStop();
    void runHoldsOneLease();

    // BATCHCORE: deletion order
    void destroyedWhileFolderIsScanned();
    void destroyedWhilePlanIsMade();
    void destroyedWhileFileIsRecognized();
    void destroyedWhileFilesAreWritten();

    // Fix wave FX13a
    void commitRefusesALink();
    void renameNeverReplaces();
    void runRefusesALinkAtTheOutput();
    void runKeepsATargetThatAppears();
    void runOutputBecameAnInput();
    void countPassHasOneReadInFlight();
    void runCountsFollowTheRun();
    void runReportsWhatTheCopyLost();
    void startSurvivesItsLeaseSignal();
    void runReportsRemovedLayers();
    void headlessReportsRemovedAndNotWrittenPages();
    void headlessPageWithoutContents();
    void abandonEmitsNothing_data();
    void abandonEmitsNothing();
    void abandonReturnsTheLeaseLast();
    void abandonWithoutARun();
    void headlessAbandon();
    void headlessStartAfterAbandon_data();
    void headlessStartAfterAbandon();
    void outputNamesWithoutBidirectionalControls();

    // The runner of the command line (SECURITY_TODO 95, 96, 133)
    void runnerTextNeedsCopyPermission_data();
    void runnerTextNeedsCopyPermission();
    void runnerWritesTheDocumentWithoutItsText();
    void runnerMessagesQuoteNoText();
    void runnerOutputConflicts();
    void runnerOutputConflictsOfLinks();
    void runnerKeepsItsInputs();

private:
    /// The time limit of a wait, scaled by PDF4QT_TEST_TIMEOUT_FACTOR
    static int timeout(int milliseconds = 30000);

    /// A document of pages of the sizes, one small image each (ISO 32000-2, 8.9.5: an image XObject of 8 x 8 samples)
    static PDFDocumentPointer createDocument(const std::vector<QSizeF>& pageSizes);
    static PDFDocumentPointer createDocument(int pageCount);

    static bool writeDocument(const PDFDocument& document, const QString& fileName);

    /// The document encrypted by AES-256 (7.6.4.4) with the user password and the permissions (Table 22), the owner
    /// password "owner"
    static bool writeEncrypted(const PDFDocument& document, const QString& fileName, const QString& userPassword, uint32_t permissions);

    /// The file read with the empty password (null when it cannot be read)
    static PDFDocumentPointer readDocument(const QString& fileName);

    /// The configuration of the rows: the test engine, one worker, 150 DPI, the language "eng"
    static PDFOCRConfiguration createConfiguration();

    /// A request of the run without a review: the document, open facts, the configuration, Output::TextLayer
    static PDFOCRHeadlessRequest createRequest(const PDFDocumentPointer& document);

    /// The runtime of a test (its model folders in the temporary folder)
    std::unique_ptr<PDFOCRRuntime> createRuntime(const QString& name);

    /// A new folder in the temporary folder of the test
    QString createFolder(const QString& name);

    /// The files the run must never leave: temporary files ".part" and backups ".old" (recursively)
    static QStringList findLeftovers(const QString& folder);

    /// requestPlan and its planReady
    bool makePlan(PDFOCRBatchJob& job, const PDFOCRBatchSettings& settings, PDFOCRBatchPlan* plan);

    /// The plan, start and the end of the batch
    bool runBatch(PDFOCRBatchJob& job, const PDFOCRBatchSettings& settings, PDFOCRBatchExisting existing, PDFOCRBatchSummary* summary);

    /// A symbolic link; false where the system refuses it (Windows without the privilege)
    static bool createSymbolicLink(const QString& target, const QString& link, bool isFolder);

    /// A link of a folder to a folder: a junction on Windows (no privilege needed), a symbolic link elsewhere. False
    /// where the system refuses it.
    static bool createFolderLink(const QString& target, const QString& link);

    /// The handler of the test engine: "recognized line" (two words); a page twice as wide as high or wider by 2.8
    /// fails while m_failWidePages; a recognition waits while its number is not below m_allowed (bounded by the stop and
    /// the limit of the test)
    void setHandler();

    /// A signed document (ISO 32000-2, 12.8.1: a signature dictionary and its field, 12.7.5.5); with \p certificationLevel
    /// > 0 a certification (12.8.2.2, DocMDP with /P of the level, the catalog's /Perms)
    static PDFDocumentPointer createSignedDocument(const PDFDocumentPointer& document, int certificationLevel);

    /// Removes a link (a junction of Windows is removed as a folder) without touching its target
    static bool removeLink(const QString& link);

    /// A task of the runner of the command line with the configuration of the rows
    static PDFOCRDocumentRunner::FileTask createRunnerTask(const QString& inputFile);

    /// The kinds of PDFOCRDocumentRunner::findOutputConflicts; an item with a conflict must have its message
    static std::vector<PDFOCRDocumentRunner::OutputConflict::Kind> getConflictKinds(const std::vector<PDFOCRDocumentRunner::FileTask>& tasks);

    static QByteArray readBytes(const QString& fileName);
    static bool writeBytes(const QString& fileName, const QByteArray& data);

    std::shared_ptr<pdftest::TestOcrEngineFactory> m_testEngine;

    /// Runs in the worker at the start of every recognition of the engine of the test (set before a run, cleared after)
    std::function<void()> m_recognitionHook;
    QTemporaryDir m_temporaryDirectory;
    std::atomic<int> m_entered = { 0 };
    std::atomic<int> m_allowed = { 1000000 };
    std::atomic<bool> m_failWidePages = { false };
    std::atomic<bool> m_emptyWidePages = { false };     ///< The engine finds no text on the wide pages (the pages of m_failWidePages)
};

void OCRBatchTest::settingsDefaults()
{
    // The decision of the stage: a new batch writes the PDF with the text layer next to the original with the suffix
    // "_ocr", compresses the images losslessly, writes no export and skips the files whose outputs exist; the
    // recognition settings are "the last settings of Recognize Text" (nothing of them is stored by the batch)
    const PDFOCRBatchSettings settings;
    QCOMPARE(settings.folder, PDFOCRBatchSettings::Folder::NextToOriginal);
    QCOMPARE(settings.suffix, QStringLiteral("_ocr"));
    QVERIFY(settings.writeDocument);
    QCOMPARE(settings.compressionMode, PDFOCRCompressionMode::Lossless);
    QVERIFY(settings.getExportFormats().empty());
    QVERIFY(settings.skipExisting);
    QVERIFY(settings.profileName.isEmpty());
    QVERIFY(!settings.languages && !settings.modelProfile && !settings.existingText);
    QVERIFY(!settings.allowPageErrors);
    QVERIFY(settings.hasOutput());
    QCOMPARE(settings.getBlock(), PDFOCRBatchBlock::None);
}

void OCRBatchTest::blockRules()
{
    // Frame convert-ocr-batch-blocked: "Check Write the PDF with the text layer or at least one export."
    PDFOCRBatchSettings nothing;
    nothing.writeDocument = false;
    QVERIFY(!nothing.hasOutput());
    QCOMPARE(nothing.getBlock(), PDFOCRBatchBlock::NoOutput);
    QVERIFY(!PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::NoOutput).isEmpty());

    // One export alone is an output
    PDFOCRBatchSettings exportOnly = nothing;
    exportOnly.exportAlto = true;
    QVERIFY(exportOnly.hasOutput());
    QCOMPARE(exportOnly.getBlock(), PDFOCRBatchBlock::None);
    QCOMPARE(exportOnly.getExportFormats(), std::vector<PDFOCRExportOptions::Format>({ PDFOCRExportOptions::Format::Alto }));

    // Item 96: next to the original with no suffix the PDF of an input would be the input itself - blocked by the
    // settings alone. An export has another extension, so the same settings without the PDF are no block.
    PDFOCRBatchSettings noSuffix;
    noSuffix.suffix.clear();
    QCOMPARE(noSuffix.getBlock(), PDFOCRBatchBlock::InvalidSuffix);
    noSuffix.writeDocument = false;
    noSuffix.exportText = true;
    QCOMPARE(noSuffix.getBlock(), PDFOCRBatchBlock::None);

    // A chosen folder must be said, absolute and bounded; it is used trimmed (finding D17 of the old dialog)
    PDFOCRBatchSettings chosen;
    chosen.folder = PDFOCRBatchSettings::Folder::Chosen;
    QCOMPARE(chosen.getBlock(), PDFOCRBatchBlock::InvalidFolder);
    chosen.outputDirectory = QStringLiteral("   ");
    QCOMPARE(chosen.getBlock(), PDFOCRBatchBlock::InvalidFolder);
    chosen.outputDirectory = QStringLiteral("relative/out");
    QCOMPARE(chosen.getBlock(), PDFOCRBatchBlock::InvalidFolder);
    chosen.outputDirectory = QStringLiteral("  /data/out  ");
    QCOMPARE(chosen.getBlock(), PDFOCRBatchBlock::None);
    QCOMPARE(chosen.getOutputDirectory(), QStringLiteral("/data/out"));
    chosen.outputDirectory = QStringLiteral("/") + QString(PDFOCRBatchSettings::MAXIMUM_FOLDER_LENGTH, QLatin1Char('a'));
    QCOMPARE(chosen.getBlock(), PDFOCRBatchBlock::InvalidFolder);

    // The folder of the settings is not asked while the outputs go next to the originals
    PDFOCRBatchSettings nextToOriginal;
    nextToOriginal.outputDirectory = QStringLiteral("relative/out");
    QCOMPARE(nextToOriginal.getBlock(), PDFOCRBatchBlock::None);
    QVERIFY(nextToOriginal.getOutputDirectory().isEmpty());
}

void OCRBatchTest::suffixRule()
{
    // A suffix is a part of a file name: no separator, no character a file name cannot have, no control character,
    // at most MAXIMUM_SUFFIX_LENGTH characters, and - a name that ends with a dot or a space is another name for
    // Windows - no such end
    QVERIFY(PDFOCRBatchSettings::isValidSuffix(QStringLiteral("_ocr")));
    QVERIFY(PDFOCRBatchSettings::isValidSuffix(QStringLiteral(" (searchable)")));
    QVERIFY(PDFOCRBatchSettings::isValidSuffix(QString()));
    for (const QString& suffix : { QStringLiteral("a/b"), QStringLiteral("a\\b"), QStringLiteral("..\\x"), QStringLiteral("a:b"), QStringLiteral("a*"), QStringLiteral("a?"),
                                   QStringLiteral("a\"b"), QStringLiteral("a<b"), QStringLiteral("a>b"), QStringLiteral("a|b"), QStringLiteral("a\nb"), QString(1, QChar(0x7F)) })
    {
        QVERIFY2(!PDFOCRBatchSettings::isValidSuffix(suffix), qPrintable(suffix));
    }
    QVERIFY(!PDFOCRBatchSettings::isValidSuffix(QStringLiteral("_ocr.")));
    QVERIFY(!PDFOCRBatchSettings::isValidSuffix(QStringLiteral("_ocr ")));
    QVERIFY(PDFOCRBatchSettings::isValidSuffix(QString(PDFOCRBatchSettings::MAXIMUM_SUFFIX_LENGTH, QLatin1Char('a'))));
    QVERIFY(!PDFOCRBatchSettings::isValidSuffix(QString(PDFOCRBatchSettings::MAXIMUM_SUFFIX_LENGTH + 1, QLatin1Char('a'))));

    PDFOCRBatchSettings settings;
    settings.suffix = QStringLiteral("../x");
    QCOMPARE(settings.getBlock(), PDFOCRBatchBlock::InvalidSuffix);
}

void OCRBatchTest::outputNames()
{
    // The name of an output: the folder of the input (or the chosen one), the name of the input without its LAST
    // suffix, the suffix of the settings, the extension of the output
    PDFOCRBatchSettings settings;
    QCOMPARE(PDFOCRBatchJob::getOutputFileName(QStringLiteral("/data/in/Contract_2024_01.pdf"), settings, QStringLiteral("pdf")), QStringLiteral("/data/in/Contract_2024_01_ocr.pdf"));
    QCOMPARE(PDFOCRBatchJob::getOutputFileName(QStringLiteral("/data/in/scan.2024.pdf"), settings, QStringLiteral("txt")), QStringLiteral("/data/in/scan.2024_ocr.txt"));

    settings.folder = PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = QStringLiteral("  /data/out/  ");
    settings.suffix = QStringLiteral("-text");
    QCOMPARE(PDFOCRBatchJob::getOutputFileName(QStringLiteral("/data/in/scan.2024.pdf"), settings, QStringLiteral("xml")), QStringLiteral("/data/out/scan.2024-text.xml"));

    // Nothing to make a name of: no name
    QVERIFY(PDFOCRBatchJob::getOutputFileName(QString(), settings, QStringLiteral("pdf")).isEmpty());
    QVERIFY(PDFOCRBatchJob::getOutputFileName(QStringLiteral("/data/in/scan.pdf"), settings, QString()).isEmpty());
    QVERIFY(PDFOCRBatchJob::getOutputFileName(QStringLiteral("/data/in/"), settings, QStringLiteral("pdf")).isEmpty());
    settings.outputDirectory.clear();
    QVERIFY(PDFOCRBatchJob::getOutputFileName(QStringLiteral("/data/in/scan.pdf"), settings, QStringLiteral("pdf")).isEmpty());
}

void OCRBatchTest::storedSettingsRoundTrip()
{
    // Everything the panels Output and Recognition set comes back as it was stored
    PDFOCRBatchSettings settings;
    settings.folder = PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = QStringLiteral("/data/out");
    settings.suffix = QStringLiteral("-text");
    settings.writeDocument = false;
    settings.compressionMode = PDFOCRCompressionMode::Off;
    settings.exportText = true;
    settings.exportHocr = true;
    settings.exportAlto = true;
    settings.exportTsv = true;
    settings.skipExisting = false;
    settings.profileName = QStringLiteral("Invoices");
    settings.languages = QStringList({ QStringLiteral("ces"), QStringLiteral("eng") });
    settings.modelProfile = PDFOCRModelProfile::Best;
    settings.existingText = PDFOCRExistingTextPolicy::ReplaceOwnLayer;
    settings.mixedPages = PDFOCRRunPolicy::MixedPages::MaskExistingText;
    settings.allowPageErrors = true;
    settings.allowReducedResolution = true;
    QVERIFY(!(settings == PDFOCRBatchSettings()));

    const PDFOCRBatchSettings loaded = PDFOCRBatchSettings::fromJson(settings.toJson());
    QVERIFY(loaded == settings);

    // The defaults too, and "nothing stored" stays nothing stored (the source of the batch decides)
    const PDFOCRBatchSettings defaults = PDFOCRBatchSettings::fromJson(PDFOCRBatchSettings().toJson());
    QVERIFY(defaults == PDFOCRBatchSettings());
    QVERIFY(!defaults.languages && !defaults.modelProfile && !defaults.existingText);
}

void OCRBatchTest::storedSettingsLoadRule()
{
    // A stored value is untrusted: a missing value, a value of another type and a value outside of its rule give the
    // default of that field alone
    QVERIFY(PDFOCRBatchSettings::fromJson(QJsonObject()) == PDFOCRBatchSettings());

    QJsonObject object = PDFOCRBatchSettings().toJson();
    object[QStringLiteral("writeDocument")] = QStringLiteral("no");     // not a boolean: the default (true)
    object[QStringLiteral("skipExisting")] = 0;                         // not a boolean: the default (true)
    object[QStringLiteral("suffix")] = QStringLiteral("..\\..\\x");     // no suffix of a file name: "_ocr"
    object[QStringLiteral("exportTsv")] = true;                         // a valid value beside the invalid ones is read
    PDFOCRBatchSettings loaded = PDFOCRBatchSettings::fromJson(object);
    QVERIFY(loaded.writeDocument);
    QVERIFY(loaded.skipExisting);
    QCOMPARE(loaded.suffix, QStringLiteral("_ocr"));
    QVERIFY(loaded.exportTsv);

    // Owner 2026-12-16: a run nobody reviews writes nothing lossy - whatever is stored, a lossy mode is never read
    for (const QString& mode : { QStringLiteral("bitonal"), QStringLiteral("bitonal-text-scans"), QStringLiteral("custom"), QStringLiteral("lossy"), QString() })
    {
        object[QStringLiteral("compression")] = mode;
        loaded = PDFOCRBatchSettings::fromJson(object);
        QVERIFY2(loaded.compressionMode == PDFOCRCompressionMode::Lossless, qPrintable(mode));
    }
    object[QStringLiteral("compression")] = QStringLiteral("off");
    QCOMPARE(PDFOCRBatchSettings::fromJson(object).compressionMode, PDFOCRCompressionMode::Off);

    // The languages: all of them valid and different, or nothing stored
    object[QStringLiteral("languages")] = QJsonArray({ QStringLiteral("ces"), QStringLiteral("eng") });
    QCOMPARE(PDFOCRBatchSettings::fromJson(object).languages, std::optional<QStringList>(QStringList({ QStringLiteral("ces"), QStringLiteral("eng") })));
    object[QStringLiteral("languages")] = QJsonArray({ QStringLiteral("ces"), QStringLiteral("../eng") });
    QVERIFY(!PDFOCRBatchSettings::fromJson(object).languages);
    object[QStringLiteral("languages")] = QJsonArray({ QStringLiteral("ces"), 7 });
    QVERIFY(!PDFOCRBatchSettings::fromJson(object).languages);
    object[QStringLiteral("languages")] = QJsonArray({ QStringLiteral("ces"), QStringLiteral("ces") });
    QVERIFY(!PDFOCRBatchSettings::fromJson(object).languages);
    object[QStringLiteral("languages")] = QJsonArray();
    QVERIFY(!PDFOCRBatchSettings::fromJson(object).languages);

    // A folder longer than the bound is not kept; unknown identifiers of the lists mean "nothing stored" / the default
    object[QStringLiteral("outputDirectory")] = QString(PDFOCRBatchSettings::MAXIMUM_FOLDER_LENGTH + 1, QLatin1Char('a'));
    object[QStringLiteral("models")] = QStringLiteral("largest");
    object[QStringLiteral("existingText")] = QStringLiteral("add-in-regions");
    object[QStringLiteral("mixedPages")] = QStringLiteral("everything");
    loaded = PDFOCRBatchSettings::fromJson(object);
    QVERIFY(loaded.outputDirectory.isEmpty());
    QVERIFY(!loaded.modelProfile);
    QVERIFY(!loaded.existingText);
    QCOMPARE(loaded.mixedPages, PDFOCRRunPolicy::MixedPages::Skip);
}

void OCRBatchTest::configurationOfTheBatch()
{
    // "Last settings of Recognize Text" (or a profile) is the source; the batch overrides only what its panel
    // Recognition sets, and what a batch cannot have is dropped
    PDFOCRConfiguration source;
    source.languages = QStringList({ QStringLiteral("deu") });
    source.profile = PDFOCRModelProfile::Fast;
    source.dpi = 400.0;
    source.existingTextPolicy = PDFOCRExistingTextPolicy::AddInRegions;
    source.compression.mode = PDFOCRCompressionMode::BitonalTextScans;

    // Nothing set by the batch: the source, without the lossy compression and without the policy of drawn regions
    const PDFOCRConfiguration plain = PDFOCRBatchSettings().createConfiguration(source);
    QCOMPARE(plain.languages, QStringList({ QStringLiteral("deu") }));
    QCOMPARE(plain.profile, PDFOCRModelProfile::Fast);
    QCOMPARE(plain.dpi, 400.0);
    QCOMPARE(plain.existingTextPolicy, PDFOCRExistingTextPolicy::OnlyPagesWithoutText);
    QCOMPARE(plain.compression.mode, PDFOCRCompressionSettings().mode);
    QVERIFY(PDFOCRHeadlessRun::isCompressionModeAllowed(plain.compression.mode));

    PDFOCRBatchSettings settings;
    settings.languages = QStringList({ QStringLiteral("ces"), QStringLiteral("eng") });
    settings.modelProfile = PDFOCRModelProfile::Best;
    settings.existingText = PDFOCRExistingTextPolicy::ReplaceOwnLayer;
    const PDFOCRConfiguration configuration = settings.createConfiguration(source);
    QCOMPARE(configuration.languages, QStringList({ QStringLiteral("ces"), QStringLiteral("eng") }));
    QCOMPARE(configuration.profile, PDFOCRModelProfile::Best);
    QCOMPARE(configuration.existingTextPolicy, PDFOCRExistingTextPolicy::ReplaceOwnLayer);
    QCOMPARE(configuration.dpi, 400.0);
}

void OCRBatchTest::policyAndCompressionOfTheBatch()
{
    PDFOCRBatchSettings settings;
    settings.mixedPages = PDFOCRRunPolicy::MixedPages::MaskExistingText;
    settings.allowReducedResolution = true;
    const PDFOCRRunPolicy policy = settings.createPolicy();
    QCOMPARE(policy.mixedPages, PDFOCRRunPolicy::MixedPages::MaskExistingText);
    QVERIFY(policy.allowReducedResolution);
    QVERIFY(!PDFOCRBatchSettings().createPolicy().allowReducedResolution);

    // The compression of a write is made here and nowhere else: Off or Lossless; a lossy mode put into the settings
    // by a caller writes the images as they are
    QCOMPARE(PDFOCRBatchSettings().createCompression().mode, PDFOCRCompressionMode::Lossless);
    settings.compressionMode = PDFOCRCompressionMode::Off;
    QCOMPARE(settings.createCompression().mode, PDFOCRCompressionMode::Off);
    for (const PDFOCRCompressionMode lossy : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        settings.compressionMode = lossy;
        QCOMPARE(settings.createCompression().mode, PDFOCRCompressionMode::Off);
    }
}

void OCRBatchTest::headlessGates()
{
    using Gate = PDFOCRHeadlessGate;
    using Certification = PDFOCRApplyProcessor::CertificationPermissions;

    PDFOCRDocumentFacts open;
    open.canModify = true;
    open.canCopyContent = true;

    // The text layer is a change of the content of the pages: Table 22, bit 4; a document certified with "no changes
    // allowed" (12.8.2.2, permission 1) is not written at all. The permission CopyContent is NOT needed for it.
    QCOMPARE(PDFOCRHeadlessRun::getTextLayerGate(open), Gate::None);
    PDFOCRDocumentFacts noModify = open;
    noModify.canModify = false;
    QCOMPARE(PDFOCRHeadlessRun::getTextLayerGate(noModify), Gate::ModifyNotPermitted);
    PDFOCRDocumentFacts certified = open;
    certified.certificationPermissions = Certification::NoChanges;
    QCOMPARE(PDFOCRHeadlessRun::getTextLayerGate(certified), Gate::CertifiedNoChanges);
    PDFOCRDocumentFacts noCopy = open;
    noCopy.canCopyContent = false;
    QCOMPARE(PDFOCRHeadlessRun::getTextLayerGate(noCopy), Gate::None);

    // Recognized text leaves the tool only with the permission CopyContent (Table 22, bit 5; item 95). The permission
    // Modify is NOT needed for it.
    QCOMPARE(PDFOCRHeadlessRun::getTextGate(open), Gate::None);
    QCOMPARE(PDFOCRHeadlessRun::getTextGate(noCopy), Gate::CopyNotPermitted);
    QCOMPARE(PDFOCRHeadlessRun::getTextGate(noModify), Gate::None);

    // The gate of a request: by its output, and every export is text that leaves the tool
    PDFOCRHeadlessRequest request;
    request.output = PDFOCRHeadlessRequest::Output::TextLayer;
    request.facts = noCopy;
    QCOMPARE(PDFOCRHeadlessRun::getOutputGate(request), Gate::None);
    request.exports.push_back(PDFOCRHeadlessExport());
    QCOMPARE(PDFOCRHeadlessRun::getOutputGate(request), Gate::CopyNotPermitted);
    request.facts = noModify;
    QCOMPARE(PDFOCRHeadlessRun::getOutputGate(request), Gate::ModifyNotPermitted);
    request.facts = open;
    QCOMPARE(PDFOCRHeadlessRun::getOutputGate(request), Gate::None);

    for (const PDFOCRHeadlessRequest::Output output : { PDFOCRHeadlessRequest::Output::Text, PDFOCRHeadlessRequest::Output::ExportsOnly })
    {
        PDFOCRHeadlessRequest textRequest;
        textRequest.output = output;
        textRequest.facts = noCopy;
        QCOMPARE(PDFOCRHeadlessRun::getOutputGate(textRequest), Gate::CopyNotPermitted);
        textRequest.facts = noModify;
        QCOMPARE(PDFOCRHeadlessRun::getOutputGate(textRequest), Gate::None);
        textRequest.facts = certified;
        QCOMPARE(PDFOCRHeadlessRun::getOutputGate(textRequest), Gate::None);
    }
}

void OCRBatchTest::headlessGateTexts()
{
    using Gate = PDFOCRHeadlessGate;

    // Every gate says its own sentence; no gate, no sentence
    QVERIFY(PDFOCRHeadlessRun::getGateText(Gate::None).isEmpty());
    QSet<QString> texts;
    const std::vector<Gate> gates = { Gate::NoDocument, Gate::InvalidRequest, Gate::InvalidConfiguration, Gate::CompressionNotAllowed, Gate::EngineUnavailable, Gate::MissingModels,
                                      Gate::ModifyNotPermitted, Gate::CertifiedNoChanges, Gate::CopyNotPermitted, Gate::Busy, Gate::ShutDown };
    for (const Gate gate : gates)
    {
        const QString text = PDFOCRHeadlessRun::getGateText(gate);
        QVERIFY2(!text.isEmpty(), qPrintable(QString::number(int(gate))));
        texts.insert(text);
    }
    QCOMPARE(texts.size(), qsizetype(gates.size()));
    QCOMPARE(PDFOCRHeadlessRun::getGateText(Gate::CopyNotPermitted), QStringLiteral("The permissions of the document do not allow copying its content."));
}

void OCRBatchTest::catalogRowOfTheBatch()
{
    // The plan of the stage: a tool of the category Convert in a tab of its own, without a document, whose result are
    // files; it needs the recognition engine and no permission (it opens its files itself)
    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(u"convert.ocr-batch");
    QVERIFY(tool);
    QCOMPARE(QString::fromLatin1(PDFDocumentToolOcrBatch::TOOL_ID), QStringLiteral("convert.ocr-batch"));
    QCOMPARE(tool->getCategory(), PDFDocumentToolCategory::Convert);
    QCOMPARE(tool->getSourceTitle(), QStringLiteral("Batch Recognize Text"));
    QVERIFY(tool->hasOwnTab());
    QCOMPARE(tool->getLockedAccess(), PDFDocumentToolLockedAccess::NoDocument);
    QCOMPARE(tool->getInputKind(), PDFDocumentToolInputKind::None);
    QCOMPARE(tool->getResultKind(), PDFDocumentToolResultKind::Files);
    QCOMPARE(tool->getExternalDependency(), PDFDocumentToolExternalDependency::Tesseract);
    QVERIFY(tool->getRequiredPermissions().empty());
    QVERIFY(!tool->isPageChange());

    // It stands right after Recognize Text
    QCOMPARE(PDFDocumentToolCatalog::getToolIndex(u"convert.ocr-batch"), PDFDocumentToolCatalog::getToolIndex(u"convert.ocr") + 1);
    QCOMPARE(PDFDocumentToolCatalog::getToolCount(), 48);
}

void OCRBatchTest::batchToolIsNoRun()
{
    // The batch is started by its tab; a run of the catalog tool (nothing of the application does it) changes nothing
    // and says why
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 200, 100));
    PDFDocumentToolInputDocument input;
    input.document = PDFDocumentPointer(new PDFDocument(builder.build()));
    PDFDocumentToolContext context;
    context.documents.push_back(input);

    const PDFDocumentToolOcrBatch tool;
    QCOMPARE(tool.getId(), QStringLiteral("convert.ocr-batch"));
    QVERIFY(tool.getParameters().empty());
    for (const PDFDocumentToolContext& runContext : { context, PDFDocumentToolContext() })
    {
        const PDFDocumentToolResult result = tool.execute(runContext, QVariantMap(), nullptr, nullptr);
        QCOMPARE(result.status, PDFDocumentToolResultStatus::NothingToDo);
        QCOMPARE(result.message, PDFDocumentToolOcrBatch::getNotARunText());
        QVERIFY(!result.message.isEmpty());
        QVERIFY(result.documents.empty());
    }
}

// -------------------------------------------------------------------------
// The helpers of the rows of BATCHCORE
// -------------------------------------------------------------------------

int OCRBatchTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void OCRBatchTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    m_testEngine = std::make_shared<pdftest::TestOcrEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);
}

void OCRBatchTest::cleanupTestCase()
{
    PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
}

void OCRBatchTest::init()
{
    m_entered = 0;
    m_allowed = 1000000;
    m_failWidePages = false;
    m_emptyWidePages = false;
    setHandler();
}

void OCRBatchTest::setHandler()
{
    m_testEngine->setRecognitionDelay(0);
    m_testEngine->setHandler([this](const PDFOCRRecognitionInput& input, const PDFOperationControl* control)
    {
        const int number = m_entered.fetch_add(1);
        if (m_recognitionHook)
        {
            m_recognitionHook();
        }

        // Bounded: allowed, stopped, or the limit of the test
        QElapsedTimer timer;
        timer.start();
        while (number >= m_allowed.load() && !PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < timeout())
        {
            QThread::msleep(2);
        }

        PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        if (PDFOperationControl::isOperationCanceled(control))
        {
            output.canceled = true;
            return output;
        }
        if (m_failWidePages.load() && input.image.width() >= 2.8 * input.image.height())
        {
            output.error = PDFOCRError::create(PDFOCRErrorCode::InvalidEngineOutput, QStringLiteral("Damaged image data"), QStringLiteral("recognition"));
            return output;
        }

        // Two words of a known score: scores of words, from 0 to 100 (the defaults of the raw range)
        output.confidenceLevel = PDFOCRConfidenceLevel::Word;
        if (m_emptyWidePages.load() && input.image.width() >= 2.8 * input.image.height())
        {
            return output;
        }
        PDFOCRRawBlock block;
        block.rect = QRectF(10, 10, 150, 20);
        PDFOCRRawLine line;
        line.rect = QRectF(10, 10, 150, 20);
        line.rawConfidence = 95.0;
        PDFOCRRawWord first;
        first.text = QStringLiteral("recognized");
        first.rect = QRectF(10, 10, 80, 20);
        first.rawConfidence = 95.0;
        PDFOCRRawWord second;
        second.text = QStringLiteral("line");
        second.rect = QRectF(100, 10, 60, 20);
        second.rawConfidence = 95.0;
        line.words = { first, second };
        line.text = QStringLiteral("recognized line");
        block.lines.push_back(line);
        output.blocks.push_back(block);
        return output;
    });
}

PDFDocumentPointer OCRBatchTest::createDocument(const std::vector<QSizeF>& pageSizes)
{
    PDFDocumentBuilder builder;
    int seed = 1;
    for (const QSizeF& pageSize : pageSizes)
    {
        const PDFObjectReference pageReference = builder.appendPage(QRectF(QPointF(0, 0), pageSize));

        // Uncompressed RGB samples of a simple generator
        const int imageSide = 8;
        QByteArray samples(qsizetype(imageSide) * imageSide * 3, Qt::Uninitialized);
        quint32 state = quint32(seed++) * 2654435761u + 12345u;
        for (qsizetype i = 0; i < samples.size(); ++i)
        {
            state = state * 1664525u + 1013904223u;
            samples[i] = char(state >> 24);
        }

        PDFDictionaryBuilder imageDictionary;
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(imageSide));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(imageSide));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("ColorSpace"), PDFObject::createName("DeviceRGB"));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(8));
        imageDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(samples.size()));
        const PDFObjectReference imageReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(imageDictionary), std::move(samples))));

        QByteArray content = QStringLiteral("q %1 0 0 %2 0 0 cm /Im1 Do Q").arg(pageSize.width()).arg(pageSize.height()).toLatin1();
        PDFDictionaryBuilder contentDictionary;
        contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Contents");
        factory << contentReference;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Resources");
        factory.beginDictionary();
        factory.beginDictionaryItem("XObject");
        factory.beginDictionary();
        factory.beginDictionaryItem("Im1");
        factory << imageReference;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(pageReference, factory.takeObject());
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRBatchTest::createDocument(int pageCount)
{
    return createDocument(std::vector<QSizeF>(size_t(pageCount), QSizeF(200, 100)));
}

bool OCRBatchTest::writeDocument(const PDFDocument& document, const QString& fileName)
{
    return bool(PDFDocumentWriter(nullptr).write(fileName, &document, false));
}

bool OCRBatchTest::writeEncrypted(const PDFDocument& document, const QString& fileName, const QString& userPassword, uint32_t permissions)
{
    PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = PDFSecurityHandlerFactory::AES_256;
    settings.userPassword = userPassword;
    settings.ownerPassword = QStringLiteral("owner");
    settings.permissions = permissions;

    PDFDocumentBuilder builder(&document);
    builder.setSecurityHandler(PDFSecurityHandlerFactory::createSecurityHandler(settings));
    const PDFDocument encrypted = builder.build();
    return writeDocument(encrypted, fileName);
}

PDFDocumentPointer OCRBatchTest::readDocument(const QString& fileName)
{
    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    PDFDocument document = reader.readFromFile(fileName);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        return PDFDocumentPointer();
    }
    return PDFDocumentPointer(new PDFDocument(std::move(document)));
}

PDFOCRConfiguration OCRBatchTest::createConfiguration()
{
    PDFOCRConfiguration configuration;
    configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = 1;
    configuration.detectBlankPages = false;
    configuration.dpi = PDFOCRConfiguration::MinimumDpi;
    return configuration;
}

PDFOCRHeadlessRequest OCRBatchTest::createRequest(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;

    PDFOCRHeadlessRequest request;
    request.environment = PDFOCRRevisionEnvironment::create(settings);
    request.facts = PDFOCRDocumentFacts::create(document.data(), QString());
    request.configuration = createConfiguration();
    request.output = PDFOCRHeadlessRequest::Output::TextLayer;
    return request;
}

std::unique_ptr<PDFOCRRuntime> OCRBatchTest::createRuntime(const QString& name)
{
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    QSignalSpy spy(runtime.get(), &PDFOCRRuntime::modelsRefreshed);
    runtime->setModelDirectories(m_temporaryDirectory.filePath(name + QStringLiteral("-user")), m_temporaryDirectory.filePath(name + QStringLiteral("-built-in")));
    spy.wait(timeout());
    return runtime;
}

QString OCRBatchTest::createFolder(const QString& name)
{
    const QString folder = QDir::cleanPath(m_temporaryDirectory.filePath(name));
    QDir().mkpath(folder);
    return folder;
}

QStringList OCRBatchTest::findLeftovers(const QString& folder)
{
    QStringList leftovers;
    QDirIterator iterator(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (iterator.hasNext())
    {
        const QString fileName = iterator.next();
        if (fileName.endsWith(QLatin1String(".part")) || fileName.endsWith(QLatin1String(".old")))
        {
            leftovers << fileName;
        }
    }
    return leftovers;
}

bool OCRBatchTest::makePlan(PDFOCRBatchJob& job, const PDFOCRBatchSettings& settings, PDFOCRBatchPlan* plan)
{
    QSignalSpy spy(&job, &PDFOCRBatchJob::planReady);
    if (!job.requestPlan(settings, createConfiguration()).isDone() || !spy.wait(timeout()) || spy.count() != 1)
    {
        return false;
    }
    *plan = spy.front().front().value<PDFOCRBatchPlan>();
    return true;
}

bool OCRBatchTest::runBatch(PDFOCRBatchJob& job, const PDFOCRBatchSettings& settings, PDFOCRBatchExisting existing, PDFOCRBatchSummary* summary)
{
    PDFOCRBatchPlan plan;
    if (!makePlan(job, settings, &plan) || !plan.outcome.isDone())
    {
        return false;
    }

    QSignalSpy spy(&job, &PDFOCRBatchJob::finished);
    if (!job.start(plan, existing).isDone() || !spy.wait(timeout()) || spy.count() != 1)
    {
        return false;
    }
    *summary = spy.front().front().value<PDFOCRBatchSummary>();
    return true;
}

bool OCRBatchTest::createSymbolicLink(const QString& target, const QString& link, bool isFolder)
{
    std::error_code error;
    const std::filesystem::path targetPath(target.toStdU16String());
    const std::filesystem::path linkPath(link.toStdU16String());
    if (isFolder)
    {
        std::filesystem::create_directory_symlink(targetPath, linkPath, error);
    }
    else
    {
        std::filesystem::create_symlink(targetPath, linkPath, error);
    }
    return !error && QFileInfo(link).isSymLink();
}

bool OCRBatchTest::createFolderLink(const QString& target, const QString& link)
{
#ifdef Q_OS_WIN
    // A junction (a mount point reparse point, the reparse tag IO_REPARSE_TAG_MOUNT_POINT): an empty folder whose
    // reparse data name the target as "\??\<path>" and as its print name. The layout of the reparse data of a mount
    // point (REPARSE_DATA_BUFFER, MountPointReparseBuffer) is declared here: the user headers of Windows lack it.
    struct MountPointBuffer
    {
        DWORD reparseTag;
        WORD reparseDataLength;
        WORD reserved;
        WORD substituteNameOffset;
        WORD substituteNameLength;
        WORD printNameOffset;
        WORD printNameLength;
    };

    if (!QDir().mkdir(link))
    {
        return false;
    }

    const std::wstring print = QDir::toNativeSeparators(QDir::cleanPath(target)).toStdWString();
    const std::wstring substitute = L"\\??\\" + print;
    const size_t pathBytes = (substitute.size() + 1 + print.size() + 1) * sizeof(wchar_t);
    std::vector<char> buffer(sizeof(MountPointBuffer) + pathBytes, 0);
    MountPointBuffer* header = reinterpret_cast<MountPointBuffer*>(buffer.data());
    header->reparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    header->reparseDataLength = WORD(8 + pathBytes);
    header->substituteNameOffset = 0;
    header->substituteNameLength = WORD(substitute.size() * sizeof(wchar_t));
    header->printNameOffset = WORD((substitute.size() + 1) * sizeof(wchar_t));
    header->printNameLength = WORD(print.size() * sizeof(wchar_t));
    wchar_t* paths = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointBuffer));
    std::copy(substitute.cbegin(), substitute.cend(), paths);
    std::copy(print.cbegin(), print.cend(), paths + substitute.size() + 1);

    const std::wstring linkPath = QDir::toNativeSeparators(link).toStdWString();
    HANDLE handle = CreateFileW(linkPath.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        QDir().rmdir(link);
        return false;
    }
    DWORD returned = 0;
    const BOOL isSet = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(), DWORD(buffer.size()), nullptr, 0, &returned, nullptr);
    CloseHandle(handle);
    if (!isSet)
    {
        QDir().rmdir(link);
        return false;
    }
    return QFileInfo(link).isJunction();
#else
    return createSymbolicLink(target, link, true);
#endif
}

// -------------------------------------------------------------------------
// The rows of BATCHCORE
// -------------------------------------------------------------------------

void OCRBatchTest::emptyRequestsAnswer()
{
    // What was "not built" answers now: requests without anything to work on are refused with their reason, an empty
    // add adds nothing, and nothing starts
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);

    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    const PDFOCRHeadlessCheck check = PDFOCRHeadlessRun::check(PDFOCRHeadlessRequest(), runtime.get());
    QCOMPARE(check.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(check.gate, PDFOCRHeadlessGate::NoDocument);
    QCOMPARE(run.start(PDFOCRHeadlessRequest()).reason, PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate::NoDocument));
    QVERIFY(!run.isRunning());
    QCOMPARE(run.getProgress().phase, PDFOCRHeadlessProgress::Phase::Idle);

    PDFOCRBatchJob job(runtime.get(), nullptr);
    const PDFOCRBatchAddResult added = job.addFiles(QStringList());
    QVERIFY(added.outcome.isDone());
    QCOMPARE(added.added, 0);
    QCOMPARE(job.getListGeneration(), quint64(0));
    QCOMPARE(job.start(PDFOCRBatchPlan(), PDFOCRBatchExisting::Keep).status, PDFOCRPartStatus::Refused);
    QCOMPARE(job.getFileCount(), 0);
    QVERIFY(!job.isRunning());
    QVERIFY(!job.getProgress().isRunning);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QCOMPARE(runtime->getJobCount(), 0);
}

void OCRBatchTest::headlessRefusals()
{
    // THE GATES, all before anything starts, each a Refused outcome with its gate and its sentence (pdfocrheadlessrun.h)
    using Gate = PDFOCRHeadlessGate;
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-refusals"));
    const PDFDocumentPointer document = createDocument(2);
    const PDFOCRHeadlessRequest valid = createRequest(document);
    QVERIFY(PDFOCRHeadlessRun::check(valid, runtime.get()).outcome.isDone());

    auto gateOf = [&runtime](const PDFOCRHeadlessRequest& request) { return PDFOCRHeadlessRun::check(request, runtime.get()).gate; };

    // The request: a page outside of the document, a file per page, a format twice, more than MAXIMUM_EXPORTS, an
    // export without a name, a document file without Output::TextLayer, a target that is a folder
    PDFOCRHeadlessRequest request = valid;
    request.pages = { 0, 2 };
    QCOMPARE(gateOf(request), Gate::InvalidRequest);

    const QString folder = createFolder(QStringLiteral("headless-refusals"));
    PDFOCRHeadlessExport text;
    text.options.format = PDFOCRExportOptions::Format::Text;
    text.fileName = folder + QStringLiteral("/a.txt");
    request = valid;
    request.exports = { text };
    QCOMPARE(gateOf(request), Gate::None);
    request.exports.front().options.isFilePerPage = true;
    QCOMPARE(gateOf(request), Gate::InvalidRequest);
    request.exports = { text, text };
    request.exports.back().fileName = folder + QStringLiteral("/b.txt");
    QCOMPARE(gateOf(request), Gate::InvalidRequest);
    request.exports.clear();
    for (const PDFOCRExportOptions::Format format : { PDFOCRExportOptions::Format::Text, PDFOCRExportOptions::Format::Hocr, PDFOCRExportOptions::Format::Alto, PDFOCRExportOptions::Format::Tsv,
                                                      PDFOCRExportOptions::Format::Text })
    {
        PDFOCRHeadlessExport output;
        output.options.format = format;
        output.fileName = folder + QStringLiteral("/%1.out").arg(request.exports.size());
        request.exports.push_back(output);
    }
    QCOMPARE(request.exports.size(), size_t(PDFOCRHeadlessRun::MAXIMUM_EXPORTS + 1));
    QCOMPARE(gateOf(request), Gate::InvalidRequest);
    request = valid;
    request.exports = { text };
    request.exports.front().fileName.clear();
    QCOMPARE(gateOf(request), Gate::InvalidRequest);
    request = valid;
    request.output = PDFOCRHeadlessRequest::Output::Text;
    request.documentFileName = folder + QStringLiteral("/a.pdf");
    QCOMPARE(gateOf(request), Gate::InvalidRequest);
    request = valid;
    request.documentFileName = folder;
    request.replaceExistingDocument = true;
    QCOMPARE(gateOf(request), Gate::InvalidRequest);
    QVERIFY(PDFOCRHeadlessRun::check(request, runtime.get()).outcome.reason.contains(QDir::toNativeSeparators(folder)));

    // The configuration, the compression (a stored lossy mode is a refusal, never written unseen), the engine
    request = valid;
    request.configuration.dpi = PDFOCRConfiguration::MaximumDpi + 1.0;
    QCOMPARE(gateOf(request), Gate::InvalidConfiguration);
    request = valid;
    request.configuration.compression.mode = PDFOCRCompressionMode::BitonalTextScans;
    QCOMPARE(gateOf(request), Gate::CompressionNotAllowed);
    request = valid;
    request.compression.mode = PDFOCRCompressionMode::Custom;
    QCOMPARE(gateOf(request), Gate::CompressionNotAllowed);
    request = valid;
    request.configuration.engineId = QStringLiteral("no-such-engine");
    QCOMPARE(gateOf(request), Gate::EngineUnavailable);

    // The permissions of the outputs (Table 22 bits 4 and 5; 12.8.2.2 /P 1)
    request = valid;
    request.facts.canModify = false;
    QCOMPARE(gateOf(request), Gate::ModifyNotPermitted);
    request = valid;
    request.facts.certificationPermissions = PDFOCRApplyProcessor::CertificationPermissions::NoChanges;
    QCOMPARE(gateOf(request), Gate::CertifiedNoChanges);
    request = valid;
    request.facts.canCopyContent = false;
    request.output = PDFOCRHeadlessRequest::Output::Text;
    QCOMPARE(gateOf(request), Gate::CopyNotPermitted);

    // A model missing for the engine with managed models: refused, never downloaded
    std::shared_ptr<OCRBatchManagedEngineFactory> managed = std::make_shared<OCRBatchManagedEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(managed);
    request = valid;
    request.configuration.engineId = QStringLiteral("tesseract");
    const PDFOCRHeadlessCheck missing = PDFOCRHeadlessRun::check(request, runtime.get());
    PDFOCREngineRegistry::getInstance()->unregisterFactory(QStringLiteral("tesseract"));
    QCOMPARE(missing.gate, Gate::MissingModels);
    QVERIFY(!missing.missingModels.isEmpty());
    QVERIFY(!runtime->isDownloading());

    // Every refusal of start is the refusal of check, nothing runs; the end of the runtime
    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    request = valid;
    request.facts.canModify = false;
    const PDFOCRPartOutcome refused = run.start(request);
    QCOMPARE(refused.status, PDFOCRPartStatus::Refused);
    QCOMPARE(refused.reason, PDFOCRHeadlessRun::getGateText(Gate::ModifyNotPermitted));
    QVERIFY(!run.isRunning());
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);

    // Busy: a second start while one runs
    m_allowed = 0;
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    QVERIFY(run.start(valid).isDone());
    const PDFOCRPartOutcome busy = run.start(valid);
    QCOMPARE(busy.status, PDFOCRPartStatus::Refused);
    QCOMPARE(busy.reason, PDFOCRHeadlessRun::getGateText(Gate::Busy));
    m_allowed = 1000000;
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(finishedSpy.count(), 1);

    runtime->shutdown();
    QCOMPARE(gateOf(valid), Gate::ShutDown);
}

void OCRBatchTest::headlessWritesTheLayerAndExports()
{
    // ONE PATH: recognition, the text layer by the apply of the tool, the exports by the export job, one commit. The
    // written PDF has the own layer of every page; the original is not touched; nothing is left beside the files.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-writes"));
    const QString folder = createFolder(QStringLiteral("headless-writes"));
    const PDFDocumentPointer document = createDocument(2);

    PDFOCRHeadlessRequest request = createRequest(document);
    request.compression.mode = PDFOCRCompressionMode::Off;
    request.documentFileName = folder + QStringLiteral("/out_ocr.pdf");
    PDFOCRHeadlessExport text;
    text.options.format = PDFOCRExportOptions::Format::Text;
    text.fileName = folder + QStringLiteral("/out_ocr.txt");
    PDFOCRHeadlessExport alto;
    alto.options.format = PDFOCRExportOptions::Format::Alto;
    alto.fileName = folder + QStringLiteral("/out_ocr.xml");
    request.exports = { text, alto };

    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    QVERIFY(run.start(request).isDone());
    QVERIFY(run.isRunning());

    // The lease of the run from the first moment: no model management under it
    QVERIFY(!runtime->isModelManagementAllowed());
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(finishedSpy.count(), 1);
    const PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QVERIFY2(result.outcome.isDone(), qPrintable(result.outcome.reason));
    QVERIFY(!run.isRunning());

    // The facts of the result: two pages, two words each (none to review: the score 95 is above the threshold 80)
    QCOMPARE(result.recognizedPages, 2);
    QCOMPARE(result.failedPages, 0);
    QCOMPARE(result.words, qint64(4));
    QCOMPARE(result.reviewWords, qint64(0));
    QCOMPARE(result.pages.size(), size_t(2));
    QCOMPARE(result.pages[1].pageIndex, PDFInteger(1));
    QCOMPARE(result.pages[1].state, PDFOCRPageState::Done);
    QCOMPARE(result.pages[1].words, 2);
    QVERIFY(result.document);
    QCOMPARE(result.writtenFiles, QStringList({ request.documentFileName, text.fileName, alto.fileName }));
    QVERIFY(result.keptFiles.isEmpty());

    // The files: the PDF with the own layer of both pages, the text of both pages, nothing temporary
    const PDFDocumentPointer written = readDocument(request.documentFileName);
    QVERIFY(written);
    QCOMPARE(written->getCatalog()->getPageCount(), size_t(2));
    QVERIFY(!PDFOCRTextLayerWriter::getOwnLayerContentReferences(written.data(), 0).empty());
    QVERIFY(!PDFOCRTextLayerWriter::getOwnLayerContentReferences(written.data(), 1).empty());
    QVERIFY(PDFOCRTextLayerWriter::getOwnLayerContentReferences(document.data(), 0).empty());
    QFile textFile(text.fileName);
    QVERIFY(textFile.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(textFile.readAll()).count(QStringLiteral("recognized line")), qsizetype(2));
    QVERIFY(QFileInfo(alto.fileName).size() > 0);
    QVERIFY(findLeftovers(folder).isEmpty());

    // The lease is returned, no job is left
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());

    // A threshold above the score: every word is to review (PDFOCRReview::requiresReview)
    request.configuration.reviewThreshold = 99.0;
    request.documentFileName.clear();
    request.exports.clear();
    finishedSpy.clear();
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRHeadlessResult reviewed = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QVERIFY(reviewed.outcome.isDone());
    QCOMPARE(reviewed.reviewWords, qint64(4));
    QVERIFY(reviewed.document);
    QVERIFY(reviewed.writtenFiles.isEmpty());
}

void OCRBatchTest::headlessText()
{
    // Output::Text: the recognized text in the result, no document and no file; refused without CopyContent before
    // anything runs (finding D6: the text never leaves a document without the permission)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-text"));
    PDFOCRHeadlessRequest request = createRequest(createDocument(2));
    request.output = PDFOCRHeadlessRequest::Output::Text;

    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QVERIFY(result.outcome.isDone());
    QCOMPARE(result.text.count(QStringLiteral("recognized line")), qsizetype(2));
    QVERIFY(!result.isTextCut);
    QVERIFY(!result.document);
    QVERIFY(result.writtenFiles.isEmpty());

    request.facts.canCopyContent = false;
    m_entered = 0;
    QCOMPARE(run.start(request).reason, PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate::CopyNotPermitted));
    QCOMPARE(m_entered.load(), 0);

    // Stage O7: the text by pages (isTextPerPage) - the permission is asked the same way, before anything runs
    request.isTextPerPage = true;
    QCOMPARE(run.start(request).reason, PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate::CopyNotPermitted));
    QCOMPARE(m_entered.load(), 0);

    // Each page has its own text in its record, in the order of the document, and the whole text stays empty: nothing
    // is given twice
    request.facts.canCopyContent = true;
    finishedSpy.clear();
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRHeadlessResult perPage = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QVERIFY(perPage.outcome.isDone());
    QVERIFY(perPage.text.isEmpty());
    QVERIFY(!perPage.document);
    QCOMPARE(perPage.pages.size(), size_t(2));
    for (size_t i = 0; i < perPage.pages.size(); ++i)
    {
        QCOMPARE(perPage.pages[i].pageIndex, PDFInteger(i));
        QCOMPARE(perPage.pages[i].text.trimmed(), QStringLiteral("recognized line"));
    }
}

void OCRBatchTest::headlessGatesOfTheOutputs()
{
    // A document that forbids copying but allows changes IS written: the layer stays inside of the copy, which keeps
    // the encryption and the permissions of its source (pdfocrheadlessrun.h, getTextLayerGate). The written file needs
    // the same password and grants the same permissions (ISO 32000-2, 7.6.4: the same /Encrypt dictionary).
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-gates"));
    const QString folder = createFolder(QStringLiteral("headless-gates"));
    const uint32_t noCopy = 0xFFFFFFFCu & ~uint32_t(PDFSecurityHandler::Permission::CopyContent);
    const QString input = folder + QStringLiteral("/locked.pdf");
    QVERIFY(writeEncrypted(*createDocument(1), input, QString(), noCopy));
    const PDFDocumentPointer source = readDocument(input);
    QVERIFY(source);

    PDFOCRHeadlessRequest request = createRequest(source);
    request.facts = PDFOCRDocumentFacts::create(source.data(), input);
    QVERIFY(request.facts.isEncrypted);
    QVERIFY(request.facts.canModify);
    QVERIFY(!request.facts.canCopyContent);
    request.documentFileName = folder + QStringLiteral("/locked_ocr.pdf");

    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QVERIFY2(result.outcome.isDone(), qPrintable(result.outcome.reason));
    QVERIFY(result.isSourceEncrypted);

    // The output opens with the same (empty) user password, is encrypted as its source and forbids copying as it did
    const PDFDocumentPointer written = readDocument(request.documentFileName);
    QVERIFY(written);
    const PDFSecurityHandler* handler = written->getStorage().getSecurityHandler();
    QVERIFY(handler && handler->getMode() != EncryptionMode::None);
    QVERIFY(PDFDocumentWriter::hasSameEncryption(written.data(), source.data()));
    QVERIFY(!handler->isAllowed(PDFSecurityHandler::Permission::CopyContent));
    QVERIFY(handler->isAllowed(PDFSecurityHandler::Permission::Modify));
    QVERIFY(!PDFOCRTextLayerWriter::getOwnLayerContentReferences(written.data(), 0).empty());

    // No text of such a document in the page records (finding D6) - the result has no text field set either
    QVERIFY(result.text.isEmpty());
}

void OCRBatchTest::headlessRefusesACopyWithAnotherEncryption()
{
    // The copy must keep the /Encrypt dictionary of its source (ISO 32000-2, 7.6.2), otherwise the run fails and writes
    // nothing. No file reaches the check: the writer of the layer never touches the dictionary of a document that was
    // read. A document made in memory does - its trailer names the PAGE as the encryption dictionary, which gets the
    // content of the layer, so the dictionary of the copy differs. The same document with /Encrypt at an object the
    // layer does not change is written (the check compares, it does not refuse every /Encrypt)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-encrypt"));
    const QString folder = createFolder(QStringLiteral("headless-encrypt"));

    const PDFDocumentPointer original = createDocument(1);
    for (const bool isPage : { true, false })
    {
        PDFDocumentBuilder builder(original.data());
        PDFObjectFactory dictionaryFactory;
        dictionaryFactory.beginDictionary();
        dictionaryFactory.beginDictionaryItem("Filter");
        dictionaryFactory << WrapName("Standard");
        dictionaryFactory.endDictionaryItem();
        dictionaryFactory.endDictionary();
        const PDFObjectReference dictionary = builder.addObject(dictionaryFactory.takeObject());
        const PDFDocument document = builder.build();

        PDFObjectFactory trailerFactory;
        trailerFactory.beginDictionary();
        trailerFactory.beginDictionaryItem("Encrypt");
        trailerFactory << (isPage ? document.getCatalog()->getPage(0)->getPageReference() : dictionary);
        trailerFactory.endDictionaryItem();
        trailerFactory.endDictionary();
        PDFObjectStorage storage = document.getStorage();
        storage.updateTrailerDictionary(trailerFactory.takeObject());
        const PDFDocumentPointer source(new PDFDocument(std::move(storage), PDFVersion(2, 0), QByteArray()));

        PDFOCRHeadlessRequest request = createRequest(source);
        request.documentFileName = folder + (isPage ? QStringLiteral("/page.pdf") : QStringLiteral("/other.pdf"));
        PDFOCRHeadlessRun run(runtime.get(), nullptr);
        QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
        QVERIFY(run.start(request).isDone());
        QVERIFY(finishedSpy.wait(timeout()));
        const PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
        if (isPage)
        {
            QCOMPARE(result.outcome.status, PDFOCRPartStatus::Failed);
            QCOMPARE(result.outcome.reason, QStringLiteral("The copy with the text layer would not keep the encryption of the document; nothing was written."));
            QVERIFY(QDir(folder).entryList(QDir::Files | QDir::Hidden | QDir::System).isEmpty());
        }
        else
        {
            QVERIFY2(result.outcome.isDone(), qPrintable(result.outcome.reason));
            QCOMPARE(QDir(folder).entryList(QDir::Files), QStringList({ QStringLiteral("other.pdf") }));
        }
    }
}

void OCRBatchTest::headlessPageErrors()
{
    // "Write results even if pages fail" (frame convert-ocr-batch): off = one failed page and nothing is written; on =
    // the recognized pages are written, the failed one is in the records
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-errors"));
    const QString folder = createFolder(QStringLiteral("headless-errors"));
    m_failWidePages = true;

    PDFOCRHeadlessRequest request = createRequest(createDocument({ QSizeF(200, 100), QSizeF(300, 100) }));
    request.documentFileName = folder + QStringLiteral("/errors_ocr.pdf");
    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QCOMPARE(result.outcome.status, PDFOCRPartStatus::Failed);
    QCOMPARE(result.failedPages, 1);
    QCOMPARE(result.recognizedPages, 1);
    QCOMPARE(result.pages[1].state, PDFOCRPageState::Error);
    QVERIFY(!result.pages[1].errorText.isEmpty());
    QVERIFY(!result.document);
    QVERIFY(!QFileInfo::exists(request.documentFileName));
    QVERIFY(findLeftovers(folder).isEmpty());

    request.allowPageErrors = true;
    finishedSpy.clear();
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QVERIFY2(result.outcome.isDone(), qPrintable(result.outcome.reason));
    QCOMPARE(result.failedPages, 1);
    QCOMPARE(result.recognizedPages, 1);
    const PDFDocumentPointer written = readDocument(request.documentFileName);
    QVERIFY(written);
    QVERIFY(!PDFOCRTextLayerWriter::getOwnLayerContentReferences(written.data(), 0).empty());
    QVERIFY(PDFOCRTextLayerWriter::getOwnLayerContentReferences(written.data(), 1).empty());
}

void OCRBatchTest::headlessStopAndEnd()
{
    // STOP: returns at once; the result is Canceled with the records, no document, no text, no file; finished comes
    // from the event loop, never inside of stop(). A stop twice is one stop.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-stop"));
    const QString folder = createFolder(QStringLiteral("headless-stop"));
    PDFOCRHeadlessRequest request = createRequest(createDocument(3));
    request.documentFileName = folder + QStringLiteral("/stop_ocr.pdf");

    m_allowed = 0;
    {
        PDFOCRHeadlessRun run(runtime.get(), nullptr);
        QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
        QVERIFY(run.start(request).isDone());
        QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());
        QCOMPARE(run.getProgress().phase, PDFOCRHeadlessProgress::Phase::Recognizing);
        run.stop();
        run.stop();
        QCOMPARE(finishedSpy.count(), 0);
        QCOMPARE(run.getProgress().phase, PDFOCRHeadlessProgress::Phase::Stopping);
        QVERIFY(finishedSpy.wait(timeout()));
        QCOMPARE(finishedSpy.count(), 1);
        const PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
        QCOMPARE(result.outcome.status, PDFOCRPartStatus::Canceled);
        QVERIFY(!result.document);
        QVERIFY(result.writtenFiles.isEmpty());
        QCOMPARE(result.pages.size(), size_t(3));

        // A stop in the preparation, before the job: Canceled too, from the event loop
        finishedSpy.clear();
        QVERIFY(run.start(request).isDone());
        run.stop();
        QCOMPARE(finishedSpy.count(), 0);
        QVERIFY(finishedSpy.wait(timeout()));
        QCOMPARE(finishedSpy.front().front().value<PDFOCRHeadlessResult>().outcome.status, PDFOCRPartStatus::Canceled);
    }
    QVERIFY(!QFileInfo::exists(request.documentFileName));

    // THE END OF THE OWNER while the job runs: nothing is emitted, the job is released, no file is written
    m_entered = 0;
    {
        PDFOCRHeadlessRun run(runtime.get(), nullptr);
        QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
        QVERIFY(run.start(request).isDone());
        QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());
        QVERIFY(runtime->getJobCount() >= 1);
    }
    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QThreadPool::globalInstance()->waitForDone();
    QVERIFY(!QFileInfo::exists(request.documentFileName));
    QVERIFY(findLeftovers(folder).isEmpty());
}

void OCRBatchTest::commitKeepsAndReplaces()
{
    // The commit of one input: a target that exists is kept (replaceExisting false) and named, a replaced one is
    // renamed to a backup first and the backup removed at the end; the temporaries are gone
    const QString folder = createFolder(QStringLiteral("commit-keeps"));
    auto writeFile = [](const QString& fileName, const QByteArray& data)
    {
        QFile file(fileName);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    auto readFile = [](const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };

    const QString kept = folder + QStringLiteral("/kept.txt");
    const QString replaced = folder + QStringLiteral("/replaced.txt");
    const QString created = folder + QStringLiteral("/created.txt");
    QVERIFY(writeFile(kept, "old kept"));
    QVERIFY(writeFile(replaced, "old replaced"));

    PDFOCRBatchCommit commit;
    const QStringList targets = { kept, replaced, created };
    QStringList temporaries;
    for (const QString& target : targets)
    {
        const QString temporary = PDFOCRBatchCommit::createTemporaryName(target);
        QVERIFY(temporary.startsWith(target));
        QVERIFY(!QFileInfo::exists(temporary));
        QVERIFY(commit.add(temporary, target, target == replaced));
        QVERIFY(writeFile(temporary, "new"));
        temporaries << temporary;
    }

    QString errorText;
    QVERIFY(commit.commit(&errorText));
    QString notice;
    commit.finalize(&notice);
    QVERIFY(notice.isEmpty());
    QCOMPARE(readFile(kept), QByteArray("old kept"));
    QCOMPARE(readFile(replaced), QByteArray("new"));
    QCOMPARE(readFile(created), QByteArray("new"));
    QCOMPARE(commit.getWrittenFiles(), QStringList({ replaced, created }));
    QCOMPARE(commit.getKeptFiles(), QStringList({ kept }));
    for (const QString& temporary : temporaries)
    {
        QVERIFY(!QFileInfo::exists(temporary));
    }
    QVERIFY(findLeftovers(folder).isEmpty());

    // At most MAXIMUM_FILES files
    PDFOCRBatchCommit bounded;
    for (int i = 0; i < PDFOCRBatchCommit::MAXIMUM_FILES; ++i)
    {
        QVERIFY(bounded.add(folder + QStringLiteral("/t%1").arg(i), folder + QStringLiteral("/f%1").arg(i), false));
    }
    QVERIFY(!bounded.add(folder + QStringLiteral("/t"), folder + QStringLiteral("/f"), false));
}

void OCRBatchTest::commitSecondRenameFails()
{
    // WHEN THE SECOND RENAME FAILS AFTER THE FIRST SUCCEEDED: the first target is put back as it was (its new file
    // removed, its backup renamed back), the temporaries are removed, the reason names the second target
    const QString folder = createFolder(QStringLiteral("commit-fails"));
    auto writeFile = [](const QString& fileName, const QByteArray& data)
    {
        QFile file(fileName);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    auto readFile = [](const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };

    const QString first = folder + QStringLiteral("/first.pdf");
    const QString second = folder + QStringLiteral("/second.txt");
    QVERIFY(writeFile(first, "old first"));
    QVERIFY(writeFile(second, "old second"));

    // Every backup name of the second target is taken: its old file cannot be moved aside (bounded by
    // MAXIMUM_BACKUP_NAMES - a thousand empty files)
    for (int i = 1; i <= PDFOCRBatchCommit::MAXIMUM_BACKUP_NAMES; ++i)
    {
        QVERIFY(writeFile(QStringLiteral("%1.%2.old").arg(second).arg(i), QByteArray()));
    }

    PDFOCRBatchCommit commit;
    const QString firstTemporary = PDFOCRBatchCommit::createTemporaryName(first);
    const QString secondTemporary = PDFOCRBatchCommit::createTemporaryName(second);
    QVERIFY(commit.add(firstTemporary, first, true));
    QVERIFY(commit.add(secondTemporary, second, true));
    QVERIFY(writeFile(firstTemporary, "new first"));
    QVERIFY(writeFile(secondTemporary, "new second"));

    QString errorText;
    QVERIFY(!commit.commit(&errorText));
    QVERIFY2(errorText.contains(QDir::toNativeSeparators(second)), qPrintable(errorText));
    QCOMPARE(readFile(first), QByteArray("old first"));
    QCOMPARE(readFile(second), QByteArray("old second"));
    QVERIFY(!QFileInfo::exists(firstTemporary));
    QVERIFY(!QFileInfo::exists(secondTemporary));
    QVERIFY(!QFileInfo::exists(first + QStringLiteral(".1.old")));
    QVERIFY(commit.getWrittenFiles().isEmpty());
}

void OCRBatchTest::commitLeavesNoTemporaryFile()
{
    // A run that does not end (failed, stopped, the owner gone) leaves no file of its own: the holder removes the
    // temporaries; a target that is a folder is refused before anything is renamed
    const QString folder = createFolder(QStringLiteral("commit-temporary"));
    const QString target = folder + QStringLiteral("/a_ocr.pdf");
    QString temporary;
    {
        PDFOCRBatchCommit commit;
        temporary = PDFOCRBatchCommit::createTemporaryName(target);
        QVERIFY(commit.add(temporary, target, false));
        QFile file(temporary);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("partial");
        file.close();
    }
    QVERIFY(!QFileInfo::exists(temporary));
    QVERIFY(!QFileInfo::exists(target));

    const QString folderTarget = folder + QStringLiteral("/folder_ocr.pdf");
    QVERIFY(QDir().mkpath(folderTarget));
    PDFOCRBatchCommit commit;
    const QString folderTemporary = PDFOCRBatchCommit::createTemporaryName(folderTarget);
    QVERIFY(commit.add(folderTemporary, folderTarget, true));
    QFile file(folderTemporary);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    QString errorText;
    QVERIFY(!commit.commit(&errorText));
    QVERIFY(!errorText.isEmpty());
    QVERIFY(!QFileInfo::exists(folderTemporary));
    QVERIFY(QFileInfo(folderTarget).isDir());
    QVERIFY(!PDFOCRBatchCommit::getTargetRefusal(folderTarget).isEmpty());
    QVERIFY(!PDFOCRBatchCommit::getTargetRefusal(folder + QStringLiteral("/missing/a.pdf")).isEmpty());
    QVERIFY(PDFOCRBatchCommit::getTargetRefusal(target).isEmpty());
}

void OCRBatchTest::pathKeys()
{
    // THE KEY TWO PATHS ARE COMPARED BY (SECURITY_TODO 96): the same file has the same key through "." and "..", a
    // relative path, another case (always folded) and a file that does not exist yet; a path without a folder has none
    const QString folder = createFolder(QStringLiteral("keys"));
    const QString file = folder + QStringLiteral("/Scan.pdf");
    QVERIFY(writeDocument(*createDocument(1), file));

    const QString key = PDFOCRBatchJob::getPathKey(file);
    QVERIFY(!key.isEmpty());
    QCOMPARE(PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/./sub/../Scan.pdf")), key);
    QCOMPARE(PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/SCAN.PDF")), key);
    QCOMPARE(PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/scan.pdf")), key);
    QVERIFY(PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/other.pdf")) != key);

    // A file that does not exist: the canonical folder and its name - case folded the same way
    const QString missing = PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/New_OCR.pdf"));
    QVERIFY(!missing.isEmpty());
    QCOMPARE(PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/sub/../new_ocr.PDF")), missing);
    QVERIFY(PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/no-such-folder/a.pdf")).isEmpty());
    QVERIFY(PDFOCRBatchJob::getPathKey(QString()).isEmpty());

    // One Unicode form: a decomposed name is the composed one (NFC)
    const QString composed = folder + QStringLiteral("/") + QString::fromUtf8("\xC3\xA9") + QStringLiteral(".pdf");
    const QString decomposed = folder + QStringLiteral("/e") + QString::fromUtf8("\xCC\x81") + QStringLiteral(".pdf");
    QCOMPARE(PDFOCRBatchJob::getPathKey(decomposed), PDFOCRBatchJob::getPathKey(composed));

    // A relative path against an absolute one (the current folder is the folder of the row)
    const QString current = QDir::currentPath();
    QVERIFY(QDir::setCurrent(folder));
    const QString relative = PDFOCRBatchJob::getPathKey(QStringLiteral("Scan.pdf"));
    const QString relativeUp = PDFOCRBatchJob::getPathKey(QStringLiteral("../keys/Scan.pdf"));
    QVERIFY(QDir::setCurrent(current));
    QCOMPARE(relative, key);
    QCOMPARE(relativeUp, key);

    // The key with the folders kept (the list and the plan ask the system once per folder) is the same key
    QHash<QString, QString> folderKeys;
    for (const QString& path : { file, folder + QStringLiteral("/SCAN.PDF"), folder + QStringLiteral("/New_OCR.pdf"), decomposed, folder + QStringLiteral("/no-such-folder/a.pdf") })
    {
        QCOMPARE(PDFOCRBatchPlanner::getPathKey(path, &folderKeys), PDFOCRBatchJob::getPathKey(path));
    }
    QCOMPARE(folderKeys.size(), qsizetype(2));

    // Many names at once (asked by several threads): the same keys in the order of the names
    QStringList names;
    for (int i = 0; i < 3000; ++i)
    {
        names << folder + QStringLiteral("/%1/File_%2.pdf").arg(i % 3 == 0 ? QStringLiteral("no-such-folder") : QStringLiteral("sub/..")).arg(i);
    }
    names << file;
    folderKeys.clear();
    const std::vector<QString> keys = PDFOCRBatchPlanner::getPathKeys(names, &folderKeys);
    QCOMPARE(keys.size(), size_t(names.size()));
    for (size_t i = 0; i < keys.size(); ++i)
    {
        QCOMPARE(keys[i], PDFOCRBatchJob::getPathKey(names[qsizetype(i)]));
    }
    QCOMPARE(keys.back(), key);
    QVERIFY(PDFOCRBatchPlanner::getPathKeys(QStringList(), &folderKeys).empty());
}

void OCRBatchTest::pathKeyOfALink()
{
    // A path through a link of a folder (a junction on Windows) has the key of the file the system resolves it to -
    // also for a file that does not exist yet; a symbolic link to a file too, where the system allows creating one
    const QString folder = createFolder(QStringLiteral("keys-link/real"));
    const QString file = folder + QStringLiteral("/target.pdf");
    QVERIFY(writeDocument(*createDocument(1), file));
    const QString linkedFolder = QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("keys-link/linked")));
    if (!createFolderLink(folder, linkedFolder))
    {
        QSKIP("The system refuses to create a link of a folder: the key of a link is not checked here.");
    }
    QCOMPARE(PDFOCRBatchJob::getPathKey(linkedFolder + QStringLiteral("/target.pdf")), PDFOCRBatchJob::getPathKey(file));
    QCOMPARE(PDFOCRBatchJob::getPathKey(linkedFolder + QStringLiteral("/new_ocr.pdf")), PDFOCRBatchJob::getPathKey(folder + QStringLiteral("/new_ocr.pdf")));
    QHash<QString, QString> folderKeys;
    QCOMPARE(PDFOCRBatchPlanner::getPathKey(linkedFolder + QStringLiteral("/target.pdf"), &folderKeys), PDFOCRBatchJob::getPathKey(file));
    QCOMPARE(PDFOCRBatchPlanner::getPathKey(linkedFolder, &folderKeys), PDFOCRBatchJob::getPathKey(folder));

    const QString link = folder + QStringLiteral("/link.pdf");
    if (createSymbolicLink(file, link, false))
    {
        QCOMPARE(PDFOCRBatchJob::getPathKey(link), PDFOCRBatchJob::getPathKey(file));
    }

    // The keys of many names ask a link whole too (here the folder itself is the link)
    const std::vector<QString> keys = PDFOCRBatchPlanner::getPathKeys({ linkedFolder, linkedFolder + QStringLiteral("/target.pdf") }, &folderKeys);
    QCOMPARE(keys.size(), size_t(2));
    QCOMPARE(keys[0], PDFOCRBatchJob::getPathKey(folder));
    QCOMPARE(keys[1], PDFOCRBatchJob::getPathKey(file));
    QVERIFY(removeLink(linkedFolder));
    QVERIFY(QFileInfo::exists(file));
}

void OCRBatchTest::addFilesRules()
{
    // THE LIST: absolute paths, no file opened; names without ".pdf" left out (without case); the same file twice is
    // one row - by the path key (case, "..", a relative path); the order of the adds; the generation grows with every
    // change of the list; one filesChanged per change
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    const QString folder = createFolder(QStringLiteral("add"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/b.pdf")));
    QVERIFY(writeDocument(*createDocument(3), folder + QStringLiteral("/a.PDF")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QSignalSpy filesSpy(&job, &PDFOCRBatchJob::filesChanged);
    PDFOCRBatchAddResult result = job.addFiles({ folder + QStringLiteral("/b.pdf"), folder + QStringLiteral("/notes.txt"), folder + QStringLiteral("/a.PDF"),
                                                 folder + QStringLiteral("/B.pdf"), folder + QStringLiteral("/x/../b.pdf"), folder + QStringLiteral("/pdf"),
                                                 folder + QStringLiteral("/.pdf") });
    QVERIFY(result.outcome.isDone());
    QCOMPARE(result.added, 2);
    QCOMPARE(result.duplicates, 2);
    QCOMPARE(result.notPdf, 3);
    QCOMPARE(result.overLimit, 0);
    QCOMPARE(filesSpy.count(), 1);
    QCOMPARE(job.getFileCount(), 2);
    QCOMPARE(job.getFile(0).fileName, folder + QStringLiteral("/b.pdf"));
    QCOMPARE(job.getFile(1).fileName, folder + QStringLiteral("/a.PDF"));
    QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Waiting);
    QCOMPARE(job.getListGeneration(), quint64(1));

    // A relative name is the same file
    const QString current = QDir::currentPath();
    QVERIFY(QDir::setCurrent(folder));
    result = job.addFiles({ QStringLiteral("b.pdf") });
    QVERIFY(QDir::setCurrent(current));
    QCOMPARE(result.duplicates, 1);
    QCOMPARE(result.added, 0);
    QCOMPARE(job.getListGeneration(), quint64(1));
    QCOMPARE(filesSpy.count(), 1);

    // The page counts are read off the thread, one file at a time; their sum is kept ("2 files · 5 pages")
    QTRY_COMPARE_WITH_TIMEOUT(job.getKnownPageCount(), qint64(5), timeout());
    QCOMPARE(job.getFile(0).pageCount, 2);
    QCOMPARE(job.getFile(1).pageCount, 3);

    // Remove and clear: the generation grows, the sum follows; an index outside of the list is refused
    QVERIFY(job.removeFile(0).isDone());
    QCOMPARE(job.getFileCount(), 1);
    QCOMPARE(job.getListGeneration(), quint64(2));
    QCOMPARE(job.getKnownPageCount(), qint64(3));
    QCOMPARE(job.removeFile(5).status, PDFOCRPartStatus::Refused);
    QCOMPARE(job.removeFile(-1).status, PDFOCRPartStatus::Refused);

    // The removed file can be added again
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/b.pdf") }).added, 1);
    QCOMPARE(job.getListGeneration(), quint64(3));
    QVERIFY(job.clearFiles().isDone());
    QCOMPARE(job.getFileCount(), 0);
    QCOMPARE(job.getKnownPageCount(), qint64(0));
    QCOMPARE(job.getListGeneration(), quint64(4));
    QCOMPARE(filesSpy.count(), 4);
    QVERIFY(job.clearFiles().isDone());
    QCOMPARE(job.getListGeneration(), quint64(4));
    QVERIFY(job.getFile(0).fileName.isEmpty());

    // Files of a folder that does not exist are rows too (they fail when they are read), each name once
    result = job.addFiles({ folder + QStringLiteral("/none/x.pdf"), folder + QStringLiteral("/none/y.pdf"), folder + QStringLiteral("/none/X.pdf") });
    QCOMPARE(result.added, 2);
    QCOMPARE(result.duplicates, 1);
}

void OCRBatchTest::addFilesBound()
{
    // At most MAXIMUM_FILES files; the rest is counted as over the bound (no file is opened: the names need not exist)
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    const QString folder = createFolder(QStringLiteral("add-bound"));
    QStringList names;
    for (int i = 0; i < PDFOCRBatchJob::MAXIMUM_FILES + 2; ++i)
    {
        names << folder + QStringLiteral("/f%1.pdf").arg(i);
    }

    PDFOCRBatchJob job(runtime.get(), nullptr);
    const PDFOCRBatchAddResult result = job.addFiles(names);
    QCOMPARE(result.added, PDFOCRBatchJob::MAXIMUM_FILES);
    QCOMPARE(result.overLimit, 2);
    QCOMPARE(job.getFileCount(), PDFOCRBatchJob::MAXIMUM_FILES);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/more.pdf") }).overLimit, 1);
}

void OCRBatchTest::folderScan()
{
    // "Add Folder…": the PDF files of the folder (the suffix without case, a regular file only), its subfolders down
    // to the depth (0 = the folder alone), sorted; Failed for a folder that is not one; a new request cancels the one
    // before - only the newest answers
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    const QString folder = createFolder(QStringLiteral("scan"));
    const QByteArray bytes("%PDF-1.4");
    for (const QString& name : { QStringLiteral("b.pdf"), QStringLiteral("A.PDF"), QStringLiteral("notes.txt"), QStringLiteral("sub/c.pdf"), QStringLiteral("sub/deep/d.pdf") })
    {
        QDir().mkpath(QFileInfo(folder + QLatin1Char('/') + name).absolutePath());
        QFile file(folder + QLatin1Char('/') + name);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes);
    }
    QVERIFY(QDir().mkpath(folder + QStringLiteral("/folder.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QSignalSpy spy(&job, &PDFOCRBatchJob::folderScanned);
    auto scan = [&](int depth)
    {
        spy.clear();
        const bool isStarted = job.requestFolder(folder, depth).isDone();
        return isStarted && spy.wait(timeout()) ? spy.front().front().value<PDFOCRBatchFolderScan>() : PDFOCRBatchFolderScan();
    };

    PDFOCRBatchFolderScan result = scan(PDFOCRBatchJob::DEFAULT_FOLDER_DEPTH);
    QVERIFY(result.outcome.isDone());
    QCOMPARE(result.files, QStringList({ folder + QStringLiteral("/A.PDF"), folder + QStringLiteral("/b.pdf") }));
    QVERIFY(!result.isTruncated);
    QCOMPARE(job.getFileCount(), 0);

    result = scan(1);
    QCOMPARE(result.files, QStringList({ folder + QStringLiteral("/A.PDF"), folder + QStringLiteral("/b.pdf"), folder + QStringLiteral("/sub/c.pdf") }));
    result = scan(PDFOCRBatchJob::MAXIMUM_FOLDER_DEPTH + 5);
    QCOMPARE(result.files.size(), qsizetype(4));

    // Not a folder
    spy.clear();
    QVERIFY(job.requestFolder(folder + QStringLiteral("/b.pdf"), 0).isDone());
    QVERIFY(spy.wait(timeout()));
    QCOMPARE(spy.front().front().value<PDFOCRBatchFolderScan>().outcome.status, PDFOCRPartStatus::Failed);

    // Two requests without an event between: only the second answers
    spy.clear();
    QVERIFY(job.requestFolder(folder + QStringLiteral("/sub"), 0).isDone());
    QVERIFY(job.requestFolder(folder, 0).isDone());
    QVERIFY(spy.wait(timeout()));
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.front().front().value<PDFOCRBatchFolderScan>().files.size(), qsizetype(2));
}

void OCRBatchTest::folderScanBounds()
{
    // The two bounds of the scan (PDFOCRBatchJob::MAXIMUM_FOLDER_ENTRIES and MAXIMUM_FILES) with small numbers of this
    // row: the scan stops at the bound and says that the list is cut; a folder that holds exactly the bound is whole.
    // Entries are counted before they are judged: a file of another kind and a folder count too
    const QString folder = createFolder(QStringLiteral("scan-bounds"));
    for (const QString& name : { QStringLiteral("a.pdf"), QStringLiteral("b.pdf"), QStringLiteral("c.pdf"), QStringLiteral("d.txt") })
    {
        QFile file(folder + QLatin1Char('/') + name);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    QVERIFY(QDir().mkpath(folder + QStringLiteral("/sub")));
    QFile inside(folder + QStringLiteral("/sub/e.pdf"));
    QVERIFY(inside.open(QIODevice::WriteOnly));
    inside.close();

    // The files: 3 in the folder, 4 with the subfolder
    using Limits = PDFOCRBatchPlanner::FolderScanLimits;
    PDFOCRBatchFolderScan scan = PDFOCRBatchPlanner::scanFolder(folder, 0, Limits{ 1000, 3 }, nullptr);
    QVERIFY(scan.outcome.isDone());
    QCOMPARE(scan.files.size(), qsizetype(3));
    QVERIFY(!scan.isTruncated);
    scan = PDFOCRBatchPlanner::scanFolder(folder, 0, Limits{ 1000, 2 }, nullptr);
    QVERIFY(scan.outcome.isDone());
    QCOMPARE(scan.files.size(), qsizetype(2));
    QVERIFY(scan.isTruncated);
    scan = PDFOCRBatchPlanner::scanFolder(folder, 1, Limits{ 1000, 3 }, nullptr);
    QCOMPARE(scan.files.size(), qsizetype(3));
    QVERIFY(scan.isTruncated);

    // The entries: 5 in the folder (3 PDF, a text file, a subfolder), 6 with the one of the subfolder - one count for
    // the whole scan, not one per folder
    scan = PDFOCRBatchPlanner::scanFolder(folder, 0, Limits{ 5, 1000 }, nullptr);
    QCOMPARE(scan.files.size(), qsizetype(3));
    QVERIFY(!scan.isTruncated);
    scan = PDFOCRBatchPlanner::scanFolder(folder, 0, Limits{ 4, 1000 }, nullptr);
    QVERIFY(scan.outcome.isDone());
    QVERIFY(scan.files.size() >= 2 && scan.files.size() <= 3);
    QVERIFY(scan.isTruncated);
    scan = PDFOCRBatchPlanner::scanFolder(folder, 1, Limits{ 6, 1000 }, nullptr);
    QCOMPARE(scan.files.size(), qsizetype(4));
    QVERIFY(!scan.isTruncated);
    scan = PDFOCRBatchPlanner::scanFolder(folder, 1, Limits{ 5, 1000 }, nullptr);
    QCOMPARE(scan.files.size(), qsizetype(3));
    QVERIFY(scan.isTruncated);
    scan = PDFOCRBatchPlanner::scanFolder(folder, 1, Limits{ 0, 1000 }, nullptr);
    QVERIFY(scan.files.isEmpty());
    QVERIFY(scan.isTruncated);

    // The bounds of the application; they are the bounds nobody states and nobody gets past (FX14a): a negative bound
    // is 0, an own one over the bound of the files returns 10 000 of 10 003 files (4 of them the ones above)
    QCOMPARE(PDFOCRBatchJob::MAXIMUM_FOLDER_ENTRIES, 100000);
    QCOMPARE(PDFOCRBatchJob::MAXIMUM_FILES, 10000);
    QCOMPARE(Limits().maximumEntries, 100000);
    QCOMPARE(Limits().maximumFiles, 10000);
    scan = PDFOCRBatchPlanner::scanFolder(folder, 1, Limits{ 1000, -1 }, nullptr);
    QVERIFY(scan.files.isEmpty());
    QVERIFY(scan.isTruncated);
    for (int i = 0; i < 9999; ++i)
    {
        QFile file(QStringLiteral("%1/sub/%2.pdf").arg(folder).arg(i));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    scan = PDFOCRBatchPlanner::scanFolder(folder, 1, Limits{ std::numeric_limits<int>::max(), std::numeric_limits<int>::max() }, nullptr);
    QVERIFY(scan.outcome.isDone());
    QCOMPARE(scan.files.size(), qsizetype(10000));
    QVERIFY(scan.isTruncated);
}

void OCRBatchTest::folderScanSkipsLinks()
{
    // A link out of the scanned folder is not followed: a linked folder and a linked file are counted and left out
    const QString outside = createFolder(QStringLiteral("scan-links-outside"));
    const QString folder = createFolder(QStringLiteral("scan-links"));
    QFile outsideFile(outside + QStringLiteral("/secret.pdf"));
    QVERIFY(outsideFile.open(QIODevice::WriteOnly));
    outsideFile.write("%PDF-1.4");
    outsideFile.close();
    QFile inside(folder + QStringLiteral("/own.pdf"));
    QVERIFY(inside.open(QIODevice::WriteOnly));
    inside.write("%PDF-1.4");
    inside.close();

    const QString linkedFolder = folder + QStringLiteral("/linked");
    if (!createFolderLink(outside, linkedFolder))
    {
        QSKIP("The system refuses to create a link of a folder: the scan of links is not checked here.");
    }

    // A symbolic link to a file too, where the system allows it (Linux; Windows with the privilege)
    const bool hasFileLink = createSymbolicLink(outside + QStringLiteral("/secret.pdf"), folder + QStringLiteral("/secret.pdf"), false);

    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    PDFOCRBatchJob job(runtime.get(), nullptr);
    QSignalSpy spy(&job, &PDFOCRBatchJob::folderScanned);
    QVERIFY(job.requestFolder(folder, PDFOCRBatchJob::MAXIMUM_FOLDER_DEPTH).isDone());
    QVERIFY(spy.wait(timeout()));
    const PDFOCRBatchFolderScan scan = spy.front().front().value<PDFOCRBatchFolderScan>();
    QVERIFY(scan.outcome.isDone());
    QCOMPARE(scan.files, QStringList({ folder + QStringLiteral("/own.pdf") }));
    QCOMPARE(scan.skippedLinks, hasFileLink ? 2 : 1);
    QVERIFY(removeLink(linkedFolder));
    QVERIFY(outsideFile.exists());
}

void OCRBatchTest::planOutputs()
{
    // THE PLAN: every output of every input by getOutputFileName, which of them exist now, and the sentence of the
    // frame convert-ocr-batch-overwrite ("The outputs of 1 file already exist", the names)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("plan-outputs"));
    const QString folder = createFolder(QStringLiteral("plan-outputs"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/b.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/b_ocr.pdf")));
    QFile existing(folder + QStringLiteral("/b_ocr.txt"));
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.close();

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf"), folder + QStringLiteral("/b.pdf") }).added, 2);
    PDFOCRBatchSettings settings;
    settings.exportText = true;
    settings.exportAlto = true;

    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, settings, &plan));
    QVERIFY2(plan.outcome.isDone(), qPrintable(plan.outcome.reason));
    QCOMPARE(plan.block, PDFOCRBatchBlock::None);
    QCOMPARE(plan.listGeneration, job.getListGeneration());
    QVERIFY(plan.settings == settings);
    QCOMPARE(plan.files.size(), size_t(2));
    QCOMPARE(plan.files[0].fileIndex, 0);
    QCOMPARE(plan.files[0].documentFileName, folder + QStringLiteral("/a_ocr.pdf"));
    QCOMPARE(plan.files[0].exportFileNames.size(), size_t(2));
    QCOMPARE(plan.files[0].exportFileNames[0].first, PDFOCRExportOptions::Format::Text);
    QCOMPARE(plan.files[0].exportFileNames[0].second, folder + QStringLiteral("/a_ocr.txt"));
    QCOMPARE(plan.files[0].exportFileNames[1].second, folder + QStringLiteral("/a_ocr.xml"));
    QVERIFY(plan.files[0].existingOutputs.isEmpty());
    QCOMPARE(plan.files[1].existingOutputs, QStringList({ folder + QStringLiteral("/b_ocr.pdf"), folder + QStringLiteral("/b_ocr.txt") }));
    QVERIFY(!plan.files[1].areAllOutputsExisting);
    QCOMPARE(plan.filesWithExistingOutputs, 1);
    QCOMPARE(plan.existingOutputNames, QStringList({ QStringLiteral("b_ocr.pdf"), QStringLiteral("b_ocr.txt") }));

    // Every output exists: the file is one that "Skip files…" skips
    QFile alto(folder + QStringLiteral("/b_ocr.xml"));
    QVERIFY(alto.open(QIODevice::WriteOnly));
    alto.close();
    QVERIFY(makePlan(job, settings, &plan));
    QVERIFY(plan.files[1].areAllOutputsExisting);
}

void OCRBatchTest::planBlocksOutputOverInput()
{
    // SECURITY_TODO 96: an output that is an input of the batch blocks the start - the same path (next to the original:
    // a.pdf -> a_ocr.pdf, which is an input that differs only in case: A_OCR.pdf), a chosen folder that is the folder
    // of the inputs written with ".." and an empty suffix
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("plan-input"));
    const QString folder = createFolder(QStringLiteral("plan-input"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/A_OCR.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf"), folder + QStringLiteral("/A_OCR.pdf") }).added, 2);

    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
    QCOMPARE(plan.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(plan.block, PDFOCRBatchBlock::OutputIsInput);
    QCOMPARE(plan.outcome.reason, PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::OutputIsInput));
    QCOMPARE(plan.blockFiles, QStringList({ QDir::toNativeSeparators(folder + QStringLiteral("/a_ocr.pdf")) }));

    // The start of a blocked plan is refused, whatever is answered
    QCOMPARE(job.start(plan, PDFOCRBatchExisting::Overwrite).status, PDFOCRPartStatus::Refused);
    QVERIFY(!job.isRunning());

    // Into the folder of the inputs, the suffix empty, the folder written with "..": a.pdf -> a.pdf
    QVERIFY(job.removeFile(1).isDone());
    PDFOCRBatchSettings settings;
    settings.folder = PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = folder + QStringLiteral("/other/../");
    settings.suffix.clear();
    QDir().mkpath(folder + QStringLiteral("/other"));
    QCOMPARE(settings.getBlock(), PDFOCRBatchBlock::None);
    QVERIFY(makePlan(job, settings, &plan));
    QCOMPARE(plan.block, PDFOCRBatchBlock::OutputIsInput);

    // The suffix empty next to the original is blocked by the settings alone
    settings.folder = PDFOCRBatchSettings::Folder::NextToOriginal;
    QVERIFY(makePlan(job, settings, &plan));
    QCOMPARE(plan.block, PDFOCRBatchBlock::InvalidSuffix);

    // An export next to the original with an empty suffix has another extension: no block
    settings.writeDocument = false;
    settings.exportText = true;
    QVERIFY(makePlan(job, settings, &plan));
    QVERIFY(plan.outcome.isDone());
}

void OCRBatchTest::planBlocksOutputOverInputByALink()
{
    // An output whose path leads to an input through a link is that input (the key resolves the link): the chosen
    // folder is a link of the folder of the inputs (a junction on Windows), the suffix empty - a.pdf would be written
    // over itself
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("plan-link"));
    const QString folder = createFolder(QStringLiteral("plan-link/in"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    const QString linkedFolder = QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("plan-link/out")));
    if (!createFolderLink(folder, linkedFolder))
    {
        QSKIP("The system refuses to create a link of a folder: an output over an input by a link is not checked here.");
    }

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    PDFOCRBatchSettings settings;
    settings.folder = PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = linkedFolder;
    settings.suffix.clear();
    QCOMPARE(settings.getBlock(), PDFOCRBatchBlock::None);
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, settings, &plan));
    QCOMPARE(plan.block, PDFOCRBatchBlock::OutputIsInput);

    // A symbolic link of a file onto an input, where the system allows it: b.pdf is an input, a_ocr.pdf points to it
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/b.pdf")));
    if (createSymbolicLink(folder + QStringLiteral("/b.pdf"), folder + QStringLiteral("/a_ocr.pdf"), false))
    {
        QCOMPARE(job.addFiles({ folder + QStringLiteral("/b.pdf") }).added, 1);
        QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
        QCOMPARE(plan.block, PDFOCRBatchBlock::OutputIsInput);
    }
    QVERIFY(removeLink(linkedFolder));
    QVERIFY(QFileInfo::exists(folder + QStringLiteral("/a.pdf")));
}

void OCRBatchTest::planBlocksCollisions()
{
    // Two inputs of the same name from two folders written into one folder: the second output would replace the first
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("plan-collide"));
    const QString x = createFolder(QStringLiteral("plan-collide/x"));
    const QString y = createFolder(QStringLiteral("plan-collide/y"));
    const QString out = createFolder(QStringLiteral("plan-collide/out"));
    QVERIFY(writeDocument(*createDocument(1), x + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), y + QStringLiteral("/A.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ x + QStringLiteral("/a.pdf"), y + QStringLiteral("/A.pdf") }).added, 2);
    PDFOCRBatchSettings settings;
    settings.folder = PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = out;

    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, settings, &plan));
    QCOMPARE(plan.block, PDFOCRBatchBlock::OutputsCollide);
    QCOMPARE(plan.outcome.reason, PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::OutputsCollide));
    QCOMPARE(plan.blockFiles, QStringList({ QDir::toNativeSeparators(out + QStringLiteral("/A_ocr.pdf")) }));

    // Next to their originals they do not collide
    QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
    QVERIFY(plan.outcome.isDone());
}

void OCRBatchTest::planBlocksOfTheSettings()
{
    // The blocks of the plan before the disk: no file, no language, settings the validation refuses, an engine that is
    // not available; the disk: a chosen folder that does not exist or is a file
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("plan-settings"));
    const QString folder = createFolder(QStringLiteral("plan-settings"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    PDFOCRBatchJob job(runtime.get(), nullptr);

    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
    QCOMPARE(plan.block, PDFOCRBatchBlock::NoFiles);
    QCOMPARE(plan.outcome.reason, PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::NoFiles));

    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    PDFOCRBatchSettings settings;
    settings.languages = QStringList();
    QSignalSpy spy(&job, &PDFOCRBatchJob::planReady);
    auto planOf = [&](const PDFOCRBatchSettings& value, const PDFOCRConfiguration& source)
    {
        spy.clear();
        return job.requestPlan(value, source).isDone() && spy.wait(timeout()) ? spy.front().front().value<PDFOCRBatchPlan>().block : PDFOCRBatchBlock::Running;
    };
    QCOMPARE(planOf(settings, createConfiguration()), PDFOCRBatchBlock::NoLanguage);

    PDFOCRConfiguration invalid = createConfiguration();
    invalid.dpi = 1.0;
    QCOMPARE(planOf(PDFOCRBatchSettings(), invalid), PDFOCRBatchBlock::InvalidSettings);

    PDFOCRConfiguration noEngine = createConfiguration();
    noEngine.engineId = QStringLiteral("no-such-engine");
    QCOMPARE(planOf(PDFOCRBatchSettings(), noEngine), PDFOCRBatchBlock::EngineUnavailable);

    PDFOCRBatchSettings chosen;
    chosen.folder = PDFOCRBatchSettings::Folder::Chosen;
    chosen.outputDirectory = folder + QStringLiteral("/missing");
    QCOMPARE(planOf(chosen, createConfiguration()), PDFOCRBatchBlock::InvalidFolder);
    chosen.outputDirectory = folder + QStringLiteral("/a.pdf");
    QCOMPARE(planOf(chosen, createConfiguration()), PDFOCRBatchBlock::InvalidFolder);
    chosen.outputDirectory = folder;
    QCOMPARE(planOf(chosen, createConfiguration()), PDFOCRBatchBlock::None);
}

void OCRBatchTest::planOfAnOlderListIsDropped()
{
    // A plan made for an older list never arrives: a change of the list cancels it; the next request answers
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("plan-older"));
    const QString folder = createFolder(QStringLiteral("plan-older"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/b.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    QSignalSpy spy(&job, &PDFOCRBatchJob::planReady);
    QVERIFY(job.requestPlan(PDFOCRBatchSettings(), createConfiguration()).isDone());
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/b.pdf") }).added, 1);
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 0);

    QVERIFY(job.requestPlan(PDFOCRBatchSettings(), createConfiguration()).isDone());
    QVERIFY(spy.wait(timeout()));
    const PDFOCRBatchPlan plan = spy.front().front().value<PDFOCRBatchPlan>();
    QCOMPARE(plan.files.size(), size_t(2));
    QCOMPARE(plan.listGeneration, job.getListGeneration());
}

void OCRBatchTest::startRefusesAStalePlan()
{
    // HOW start REFUSES A STALE PLAN: a plan that is not the answer to the newest requestPlan (other settings or
    // another source), or of another list, is refused with the sentence; nothing starts
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("plan-stale"));
    const QString folder = createFolder(QStringLiteral("plan-stale"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/b.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
    QVERIFY(plan.outcome.isDone());

    // Newer settings were asked for
    PDFOCRBatchSettings other;
    other.exportTsv = true;
    QVERIFY(job.requestPlan(other, createConfiguration()).isDone());
    PDFOCRPartOutcome outcome = job.start(plan, PDFOCRBatchExisting::Keep);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QVERIFY(!outcome.reason.isEmpty());
    QVERIFY(!job.isRunning());

    // Another list
    QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
    QVERIFY(plan.outcome.isDone());
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/b.pdf") }).added, 1);
    QCOMPARE(job.start(plan, PDFOCRBatchExisting::Keep).status, PDFOCRPartStatus::Refused);

    // A hand-made plan of the list of now but other settings than asked
    QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
    plan.settings.suffix = QStringLiteral("_other");
    QCOMPARE(job.start(plan, PDFOCRBatchExisting::Keep).status, PDFOCRPartStatus::Refused);
    QVERIFY(!job.isRunning());
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
}

void OCRBatchTest::runWritesTheOutputs()
{
    // THE RUN: the files in sequence, each with its outputs next to its original; the records of frame
    // convert-ocr-batch-done; the summary of frame 133; the originals untouched; nothing temporary left
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-writes"));
    const QString folder = createFolder(QStringLiteral("run-writes"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/Contract.pdf")));
    QVERIFY(writeDocument(*createDocument(3), folder + QStringLiteral("/Minutes.pdf")));
    const QByteArray original = [&folder]() { QFile file(folder + QStringLiteral("/Contract.pdf")); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); }();

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/Contract.pdf"), folder + QStringLiteral("/Minutes.pdf") }).added, 2);
    PDFOCRBatchSettings settings;
    settings.exportText = true;

    QSignalSpy rowSpy(&job, &PDFOCRBatchJob::fileChanged);
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, settings, PDFOCRBatchExisting::Keep, &summary));
    QVERIFY(summary.outcome.isDone());
    QCOMPARE(summary.succeededFiles, 2);
    QCOMPARE(summary.skippedFiles, 0);
    QCOMPARE(summary.failedFiles, 0);
    QCOMPARE(summary.stoppedFiles, 0);
    QCOMPARE(summary.pages, qint64(5));
    QCOMPARE(summary.words, qint64(10));
    QCOMPARE(summary.firstWrittenFile, folder + QStringLiteral("/Contract_ocr.pdf"));
    QVERIFY(!job.isRunning());
    QVERIFY(rowSpy.count() >= 2);

    const PDFOCRBatchFileRecord record = job.getFile(1);
    QCOMPARE(record.status, PDFOCRBatchFileStatus::Done);
    QCOMPARE(record.pageCount, 3);
    QCOMPARE(record.pagesToRecognize, 3);
    QCOMPARE(record.recognizedPages, 3);
    QCOMPARE(record.failedPages, 0);
    QCOMPARE(record.words, qint64(6));
    QCOMPARE(record.reviewWords, qint64(0));
    QVERIFY(record.elapsedMilliseconds >= 0);
    QCOMPARE(record.writtenFiles, QStringList({ folder + QStringLiteral("/Minutes_ocr.pdf"), folder + QStringLiteral("/Minutes_ocr.txt") }));

    const PDFDocumentPointer written = readDocument(folder + QStringLiteral("/Minutes_ocr.pdf"));
    QVERIFY(written);
    QVERIFY(!PDFOCRTextLayerWriter::getOwnLayerContentReferences(written.data(), 2).empty());
    QFile textFile(folder + QStringLiteral("/Contract_ocr.txt"));
    QVERIFY(textFile.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(textFile.readAll()).count(QStringLiteral("recognized line")), qsizetype(2));
    QFile originalFile(folder + QStringLiteral("/Contract.pdf"));
    QVERIFY(originalFile.open(QIODevice::ReadOnly));
    QCOMPARE(originalFile.readAll(), original);
    QVERIFY(findLeftovers(folder).isEmpty());

    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
}

void OCRBatchTest::runGatesOfPermissions()
{
    // SECURITY_TODO 95, per output (ISO 32000-2, Table 22): without CopyContent the PDF with the layer is written (it
    // keeps the encryption) and no export - no text leaves the document; without Modify no PDF and the export; with
    // neither the file is Skipped with the sentence of the first gate
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-gates"));
    const QString folder = createFolder(QStringLiteral("run-gates"));
    const uint32_t all = 0xFFFFFFFCu;
    const uint32_t copy = uint32_t(PDFSecurityHandler::Permission::CopyContent);
    const uint32_t modify = uint32_t(PDFSecurityHandler::Permission::Modify);
    QVERIFY(writeEncrypted(*createDocument(1), folder + QStringLiteral("/nocopy.pdf"), QString(), all & ~copy));
    QVERIFY(writeEncrypted(*createDocument(1), folder + QStringLiteral("/nomodify.pdf"), QString(), all & ~modify));
    QVERIFY(writeEncrypted(*createDocument(1), folder + QStringLiteral("/nothing.pdf"), QString(), all & ~modify & ~copy));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/nocopy.pdf"), folder + QStringLiteral("/nomodify.pdf"), folder + QStringLiteral("/nothing.pdf") }).added, 3);
    PDFOCRBatchSettings settings;
    settings.exportText = true;
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, settings, PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(summary.succeededFiles, 2);
    QCOMPARE(summary.skippedFiles, 1);

    // No CopyContent: the PDF, no text file; the row names what was left out and why
    PDFOCRBatchFileRecord record = job.getFile(0);
    QCOMPARE(record.status, PDFOCRBatchFileStatus::Done);
    QCOMPARE(record.gate, PDFOCRHeadlessGate::CopyNotPermitted);
    QVERIFY(record.message.contains(PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate::CopyNotPermitted)));
    QCOMPARE(record.writtenFiles, QStringList({ folder + QStringLiteral("/nocopy_ocr.pdf") }));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/nocopy_ocr.txt")));
    const PDFDocumentPointer written = readDocument(folder + QStringLiteral("/nocopy_ocr.pdf"));
    QVERIFY(written);
    QVERIFY(written->getStorage().getSecurityHandler()->getMode() != EncryptionMode::None);
    QVERIFY(!written->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::CopyContent));

    // No Modify: the text file, no PDF
    record = job.getFile(1);
    QCOMPARE(record.status, PDFOCRBatchFileStatus::Done);
    QCOMPARE(record.gate, PDFOCRHeadlessGate::ModifyNotPermitted);
    QCOMPARE(record.writtenFiles, QStringList({ folder + QStringLiteral("/nomodify_ocr.txt") }));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/nomodify_ocr.pdf")));

    // Nothing possible: Skipped with the sentence, nothing written
    record = job.getFile(2);
    QCOMPARE(record.status, PDFOCRBatchFileStatus::Skipped);
    QCOMPARE(record.gate, PDFOCRHeadlessGate::ModifyNotPermitted);
    QCOMPARE(record.message, PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate::ModifyNotPermitted));
    QVERIFY(record.writtenFiles.isEmpty());
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/nothing_ocr.pdf")));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/nothing_ocr.txt")));
}

void OCRBatchTest::runPasswordAndBrokenFile()
{
    // A batch asks nothing: a file that needs a password is Skipped with its sentence, a file that is no PDF is Failed
    // with its reason, the batch goes on with the next file
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-password"));
    const QString folder = createFolder(QStringLiteral("run-password"));
    QVERIFY(writeEncrypted(*createDocument(1), folder + QStringLiteral("/secret.pdf"), QStringLiteral("user"), 0xFFFFFFFCu));
    QFile broken(folder + QStringLiteral("/broken.pdf"));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write("this is not a PDF file at all");
    broken.close();
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/good.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/secret.pdf"), folder + QStringLiteral("/broken.pdf"), folder + QStringLiteral("/good.pdf") }).added, 3);
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(summary.skippedFiles, 1);
    QCOMPARE(summary.failedFiles, 1);
    QCOMPARE(summary.succeededFiles, 1);

    QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Skipped);
    QCOMPARE(job.getFile(0).message, PDFOCRBatchJob::getPasswordNeededText());
    QCOMPARE(job.getFile(0).pageCount, -1);
    QCOMPARE(job.getFile(1).status, PDFOCRBatchFileStatus::Failed);
    QVERIFY(!job.getFile(1).message.isEmpty());
    QCOMPARE(job.getFile(2).status, PDFOCRBatchFileStatus::Done);
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/secret_ocr.pdf")));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/broken_ocr.pdf")));
}

void OCRBatchTest::runExistingOutputs()
{
    // Keep: a file whose outputs all exist is Skipped with "Outputs exist" and is not even opened (the engine sees
    // none of its pages); a file with some of them gets the missing ones, the existing one stays as it was.
    // Overwrite: the outputs are replaced, no backup is left.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-existing"));
    const QString folder = createFolder(QStringLiteral("run-existing"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/all.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/some.pdf")));
    auto writeFile = [](const QString& fileName, const QByteArray& data)
    {
        QFile file(fileName);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    auto readFile = [](const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    QVERIFY(writeFile(folder + QStringLiteral("/all_ocr.pdf"), "mine"));
    QVERIFY(writeFile(folder + QStringLiteral("/all_ocr.txt"), "mine"));
    QVERIFY(writeFile(folder + QStringLiteral("/some_ocr.txt"), "mine"));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/all.pdf"), folder + QStringLiteral("/some.pdf") }).added, 2);
    PDFOCRBatchSettings settings;
    settings.exportText = true;
    m_entered = 0;
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, settings, PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(m_entered.load(), 1);
    QCOMPARE(summary.skippedFiles, 1);
    QCOMPARE(summary.succeededFiles, 1);
    QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Skipped);
    QCOMPARE(job.getFile(0).message, PDFOCRBatchJob::getOutputsExistText());
    QCOMPARE(job.getFile(1).status, PDFOCRBatchFileStatus::Done);
    QVERIFY(job.getFile(1).message.contains(QStringLiteral("some_ocr.txt")));
    QCOMPARE(job.getFile(1).writtenFiles, QStringList({ folder + QStringLiteral("/some_ocr.pdf") }));
    QCOMPARE(readFile(folder + QStringLiteral("/all_ocr.pdf")), QByteArray("mine"));
    QCOMPARE(readFile(folder + QStringLiteral("/some_ocr.txt")), QByteArray("mine"));

    // Overwrite (the answer of frame convert-ocr-batch-overwrite)
    settings.skipExisting = false;
    QVERIFY(runBatch(job, settings, PDFOCRBatchExisting::Overwrite, &summary));
    QCOMPARE(summary.succeededFiles, 2);
    QVERIFY(readFile(folder + QStringLiteral("/all_ocr.pdf")).startsWith("%PDF"));
    QVERIFY(readFile(folder + QStringLiteral("/all_ocr.txt")).contains("recognized line"));
    QVERIFY(readFile(folder + QStringLiteral("/some_ocr.txt")).contains("recognized line"));
    QVERIFY(findLeftovers(folder).isEmpty());
}

void OCRBatchTest::runStop()
{
    // STOP (frame -running, "Stop (2/6)"): returns at once; the file in work writes nothing and is Stopped, the files
    // after it stay Waiting and are counted as stopped; finished(Canceled) comes when the file has ended. A stop twice
    // is one stop; a start while the batch runs is refused.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-stop"));
    const QString folder = createFolder(QStringLiteral("run-stop"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/b.pdf")));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/c.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf"), folder + QStringLiteral("/b.pdf"), folder + QStringLiteral("/c.pdf") }).added, 3);
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));

    m_allowed = 0;
    QSignalSpy finishedSpy(&job, &PDFOCRBatchJob::finished);
    QVERIFY(job.start(plan, PDFOCRBatchExisting::Keep).isDone());
    QVERIFY(job.isRunning());
    QCOMPARE(job.start(plan, PDFOCRBatchExisting::Keep).reason, PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::Running));
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/d.pdf") }).outcome.status, PDFOCRPartStatus::Refused);
    QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());

    const PDFOCRBatchProgress progress = job.getProgress();
    QVERIFY(progress.isRunning);
    QCOMPARE(progress.fileCount, 3);
    QCOMPARE(progress.currentFile, 0);
    QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Recognizing);
    QCOMPARE(job.getFile(0).pagesToRecognize, 2);

    job.stop();
    job.stop();
    QVERIFY(job.getProgress().isStopping);
    QCOMPARE(finishedSpy.count(), 0);
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(finishedSpy.count(), 1);
    const PDFOCRBatchSummary summary = finishedSpy.front().front().value<PDFOCRBatchSummary>();
    QCOMPARE(summary.outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(summary.stoppedFiles, 3);
    QCOMPARE(summary.succeededFiles, 0);
    QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Stopped);
    QCOMPARE(job.getFile(1).status, PDFOCRBatchFileStatus::Waiting);
    QCOMPARE(job.getFile(2).status, PDFOCRBatchFileStatus::Waiting);
    QVERIFY(!job.isRunning());
    m_allowed = 1000000;

    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/a_ocr.pdf")));
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QThreadPool::globalInstance()->waitForDone();
    QVERIFY(findLeftovers(folder).isEmpty());
}

void OCRBatchTest::runHoldsOneLease()
{
    // ONE recognition lease for the whole batch, also between two files: the models are not managed under a batch
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-lease"));
    const QString folder = createFolder(QStringLiteral("run-lease"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/b.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf"), folder + QStringLiteral("/b.pdf") }).added, 2);

    int minimumCount = 1000;
    bool isManagementAllowed = false;
    PDFOCRRuntime* runtimePointer = runtime.get();
    PDFOCRBatchJob* jobPointer = &job;
    QObject context;
    connect(&job, &PDFOCRBatchJob::fileChanged, &context, [&minimumCount, &isManagementAllowed, runtimePointer, jobPointer]()
    {
        if (jobPointer->isRunning())
        {
            minimumCount = qMin(minimumCount, runtimePointer->getActiveRecognitionCount());
            isManagementAllowed = isManagementAllowed || runtimePointer->isModelManagementAllowed();
        }
    });

    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(summary.succeededFiles, 2);
    QVERIFY(minimumCount >= 1 && minimumCount < 1000);
    QVERIFY(!isManagementAllowed);
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
}

void OCRBatchTest::destroyedWhileFolderIsScanned()
{
    // The end of the job while a folder is scanned: no signal, no thread left behind
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    const QString folder = createFolder(QStringLiteral("destroy-scan"));
    int emitted = 0;
    {
        PDFOCRBatchJob job(runtime.get(), nullptr);
        connect(&job, &PDFOCRBatchJob::folderScanned, &job, [&emitted]() { ++emitted; });
        QVERIFY(job.requestFolder(folder, PDFOCRBatchJob::MAXIMUM_FOLDER_DEPTH).isDone());
    }
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QCOMPARE(emitted, 0);
}

void OCRBatchTest::destroyedWhilePlanIsMade()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("destroy-plan"));
    const QString folder = createFolder(QStringLiteral("destroy-plan"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    int emitted = 0;
    {
        PDFOCRBatchJob job(runtime.get(), nullptr);
        QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
        connect(&job, &PDFOCRBatchJob::planReady, &job, [&emitted]() { ++emitted; });
        QVERIFY(job.requestPlan(PDFOCRBatchSettings(), createConfiguration()).isDone());
    }
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QCOMPARE(emitted, 0);
}

void OCRBatchTest::destroyedWhileFileIsRecognized()
{
    // The end of the job while a file is recognized: no signal, the job of the runtime released, the lease returned,
    // no file written
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("destroy-run"));
    const QString folder = createFolder(QStringLiteral("destroy-run"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/a.pdf")));
    int emitted = 0;
    m_allowed = 0;
    {
        PDFOCRBatchJob job(runtime.get(), nullptr);
        QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
        PDFOCRBatchPlan plan;
        QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
        connect(&job, &PDFOCRBatchJob::finished, &job, [&emitted]() { ++emitted; });
        QVERIFY(job.start(plan, PDFOCRBatchExisting::Keep).isDone());
        QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());
    }
    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QCOMPARE(emitted, 0);
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/a_ocr.pdf")));
    QVERIFY(findLeftovers(folder).isEmpty());
}

void OCRBatchTest::destroyedWhileFilesAreWritten()
{
    // The end of the job while the files of an input are written (the phase Writing or Saving of its run): no half
    // file under a final name - a target is absent or a whole PDF - and no temporary file; no thread left behind
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("destroy-write"));
    const QString folder = createFolder(QStringLiteral("destroy-write"));
    QVERIFY(writeDocument(*createDocument(20), folder + QStringLiteral("/a.pdf")));
    bool isWriting = false;
    {
        PDFOCRBatchJob job(runtime.get(), nullptr);
        QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
        PDFOCRBatchSettings settings;
        settings.exportText = true;
        settings.exportHocr = true;
        PDFOCRBatchPlan plan;
        QVERIFY(makePlan(job, settings, &plan));
        QVERIFY(job.start(plan, PDFOCRBatchExisting::Keep).isDone());

        QElapsedTimer timer;
        timer.start();
        while (job.isRunning() && timer.elapsed() < timeout())
        {
            const PDFOCRHeadlessProgress::Phase phase = job.getProgress().file.phase;
            if (phase == PDFOCRHeadlessProgress::Phase::Writing || phase == PDFOCRHeadlessProgress::Phase::Saving)
            {
                isWriting = true;
                break;
            }
            QCoreApplication::processEvents();
        }
        QVERIFY(isWriting);
    }
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::processEvents();
    QVERIFY(findLeftovers(folder).isEmpty());
    if (QFileInfo::exists(folder + QStringLiteral("/a_ocr.pdf")))
    {
        QVERIFY(readDocument(folder + QStringLiteral("/a_ocr.pdf")));
    }
}

// -------------------------------------------------------------------------
// Fix wave FX13a
// -------------------------------------------------------------------------

PDFDocumentPointer OCRBatchTest::createSignedDocument(const PDFDocumentPointer& document, int certificationLevel)
{
    PDFDocumentBuilder builder(document.data());
    const PDFObjectReference pageReference = document->getCatalog()->getPage(0)->getPageReference();

    // The signature dictionary (12.8.1, Table 255) with a placeholder of its bytes; a certification names the transform
    // method DocMDP with the level /P (12.8.2.2, Table 257)
    PDFDictionaryBuilder signature;
    signature.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Sig"));
    signature.addEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("Adobe.PPKLite"));
    signature.addEntry(PDFInplaceOrMemoryString("SubFilter"), PDFObject::createName("adbe.pkcs7.detached"));
    PDFArrayBuilder byteRange;
    for (int i = 0; i < 4; ++i)
    {
        byteRange.appendItem(PDFObject::createInteger(0));
    }
    signature.addEntry(PDFInplaceOrMemoryString("ByteRange"), PDFObject::createArray(std::move(byteRange)));
    signature.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createString(QByteArray(1, '\0')));
    if (certificationLevel > 0)
    {
        PDFDictionaryBuilder transformParameters;
        transformParameters.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("TransformParams"));
        transformParameters.addEntry(PDFInplaceOrMemoryString("P"), PDFObject::createInteger(certificationLevel));
        transformParameters.addEntry(PDFInplaceOrMemoryString("V"), PDFObject::createName("1.2"));
        PDFDictionaryBuilder reference;
        reference.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("SigRef"));
        reference.addEntry(PDFInplaceOrMemoryString("TransformMethod"), PDFObject::createName("DocMDP"));
        reference.addEntry(PDFInplaceOrMemoryString("TransformParams"), PDFObject::createDictionary(std::move(transformParameters)));
        PDFArrayBuilder references;
        references.appendItem(PDFObject::createDictionary(std::move(reference)));
        signature.addEntry(PDFInplaceOrMemoryString("Reference"), PDFObject::createArray(std::move(references)));
    }
    const PDFObjectReference signatureReference = builder.addObject(PDFObject::createDictionary(std::move(signature)));

    // The signature field with its widget on the first page (12.7.5.5)
    PDFDictionaryBuilder field;
    field.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Annot"));
    field.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Widget"));
    field.addEntry(PDFInplaceOrMemoryString("FT"), PDFObject::createName("Sig"));
    field.addEntry(PDFInplaceOrMemoryString("T"), PDFObject::createString("signature"));
    PDFArrayBuilder rectangle;
    for (int i = 0; i < 4; ++i)
    {
        rectangle.appendItem(PDFObject::createInteger(0));
    }
    field.addEntry(PDFInplaceOrMemoryString("Rect"), PDFObject::createArray(std::move(rectangle)));
    field.addEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(pageReference));
    field.addEntry(PDFInplaceOrMemoryString("V"), PDFObject::createReference(signatureReference));
    const PDFObjectReference fieldReference = builder.addObject(PDFObject::createDictionary(std::move(field)));

    PDFArrayBuilder annotations;
    annotations.appendItem(PDFObject::createReference(fieldReference));
    PDFDictionaryBuilder pageUpdate;
    pageUpdate.addEntry(PDFInplaceOrMemoryString("Annots"), PDFObject::createArray(std::move(annotations)));
    builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageUpdate)));

    PDFArrayBuilder fields;
    fields.appendItem(PDFObject::createReference(fieldReference));
    PDFDictionaryBuilder form;
    form.addEntry(PDFInplaceOrMemoryString("Fields"), PDFObject::createArray(std::move(fields)));
    form.addEntry(PDFInplaceOrMemoryString("SigFlags"), PDFObject::createInteger(3));
    PDFDictionaryBuilder catalogUpdate;
    catalogUpdate.addEntry(PDFInplaceOrMemoryString("AcroForm"), PDFObject::createDictionary(std::move(form)));
    if (certificationLevel > 0)
    {
        PDFDictionaryBuilder permissions;
        permissions.addEntry(PDFInplaceOrMemoryString("DocMDP"), PDFObject::createReference(signatureReference));
        catalogUpdate.addEntry(PDFInplaceOrMemoryString("Perms"), PDFObject::createDictionary(std::move(permissions)));
    }
    builder.mergeTo(builder.getCatalogReference(), PDFObject::createDictionary(std::move(catalogUpdate)));
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

bool OCRBatchTest::removeLink(const QString& link)
{
    // A symbolic link of a file is a file to remove; a junction and a symbolic link of a folder are folders to remove
    return QFile::remove(link) || QDir().rmdir(link);
}

QByteArray OCRBatchTest::readBytes(const QString& fileName)
{
    QFile file(fileName);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool OCRBatchTest::writeBytes(const QString& fileName, const QByteArray& data)
{
    QFile file(fileName);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

void OCRBatchTest::commitRefusesALink()
{
    // R13a-2: a target that is a link - here a dangling junction (a link of a folder; on another system a dangling
    // symbolic link of a folder) and, where the system allows it, a dangling symbolic link of a file - is refused by the
    // refusal of the plan and by the commit, with Keep and with Overwrite: nothing is written through it (nothing exists
    // where it points), it stays a link, no temporary file is left
    const QString folder = createFolder(QStringLiteral("commit-link"));
    const QString aim = folder + QStringLiteral("/aim");
    QVERIFY(QDir().mkpath(aim));
    const QString target = folder + QStringLiteral("/a_ocr.pdf");
    QVERIFY(createFolderLink(aim, target));
    QVERIFY(QDir().rmdir(aim));
    QVERIFY(PDFFileRename::isLink(target));
    QCOMPARE(PDFOCRBatchCommit::getTargetRefusal(target), PDFOCRBatchCommit::getLinkText(target));

    QStringList targets = { target };
    const QString fileAim = folder + QStringLiteral("/outside/autostart.desktop");
    const QString fileLink = folder + QStringLiteral("/b_ocr.pdf");
    if (createSymbolicLink(fileAim, fileLink, false))
    {
        QCOMPARE(PDFOCRBatchCommit::getTargetRefusal(fileLink), PDFOCRBatchCommit::getLinkText(fileLink));
        targets << fileLink;
    }

    for (const QString& linkTarget : targets)
    {
        for (const bool replaceExisting : { false, true })
        {
            PDFOCRBatchCommit commit;
            const QString temporary = PDFOCRBatchCommit::createTemporaryName(linkTarget);
            QVERIFY(commit.add(temporary, linkTarget, replaceExisting));
            QVERIFY(writeBytes(temporary, "new"));
            QString errorText;
            QVERIFY(!commit.commit(&errorText));
            QCOMPARE(errorText, PDFOCRBatchCommit::getLinkText(linkTarget));
            QVERIFY(!QFileInfo::exists(temporary));
            QVERIFY(commit.getWrittenFiles().isEmpty());
            QVERIFY(PDFFileRename::isLink(linkTarget));
        }
    }
    QVERIFY(!QFileInfo::exists(aim));
    QVERIFY(!QFileInfo::exists(fileAim));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/outside")));
    QVERIFY(findLeftovers(folder).isEmpty());
    for (const QString& linkTarget : targets)
    {
        QVERIFY(removeLink(linkTarget));
    }
}

void OCRBatchTest::renameNeverReplaces()
{
    // R13a-2, the helper of both commits (PDFFileRename): one call of the system that refuses an existing name - a file
    // (both files stay byte for byte), a dangling link (nothing is made where it points) - and never copies
    const QString folder = createFolder(QStringLiteral("rename"));
    const QString source = folder + QStringLiteral("/source.txt");
    const QString existing = folder + QStringLiteral("/existing.txt");
    QVERIFY(writeBytes(source, "source"));
    QVERIFY(writeBytes(existing, "existing"));

    QCOMPARE(PDFFileRename::rename(source, existing), PDFFileRename::Result::TargetExists);
    QCOMPARE(readBytes(source), QByteArray("source"));
    QCOMPARE(readBytes(existing), QByteArray("existing"));

    const QString aim = folder + QStringLiteral("/aim");
    QVERIFY(QDir().mkpath(aim));
    const QString link = folder + QStringLiteral("/link.txt");
    QVERIFY(createFolderLink(aim, link));
    QVERIFY(QDir().rmdir(aim));
    QCOMPARE(PDFFileRename::rename(source, link), PDFFileRename::Result::TargetExists);
    QCOMPARE(readBytes(source), QByteArray("source"));
    QVERIFY(!QFileInfo::exists(aim));
    QVERIFY(PDFFileRename::isLink(link));
    QVERIFY(!PDFFileRename::isLink(source));

    const QString fileLink = folder + QStringLiteral("/file-link.txt");
    if (createSymbolicLink(folder + QStringLiteral("/missing/aim.txt"), fileLink, false))
    {
        QCOMPARE(PDFFileRename::rename(source, fileLink), PDFFileRename::Result::TargetExists);
        QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/missing")));
        QVERIFY(PDFFileRename::isLink(fileLink));
        QVERIFY(removeLink(fileLink));
    }

    const QString free = folder + QStringLiteral("/free.txt");
    QCOMPARE(PDFFileRename::rename(source, free), PDFFileRename::Result::Renamed);
    QVERIFY(!QFileInfo::exists(source));
    QCOMPARE(readBytes(free), QByteArray("source"));
    QCOMPARE(PDFFileRename::rename(folder + QStringLiteral("/no-such-file.txt"), folder + QStringLiteral("/other.txt")), PDFFileRename::Result::Failed);
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/other.txt")));
    QVERIFY(removeLink(link));
}

void OCRBatchTest::runRefusesALinkAtTheOutput()
{
    // R13a-2 through the real job: the PDF output of a.pdf is a dangling junction (and of b.pdf a dangling symbolic link
    // of a file, where the system allows it). The plan sees no existing output; the file is Failed with the refusal of
    // the link, nothing exists where the link points, the batch goes on.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-link"));
    const QString folder = createFolder(QStringLiteral("run-link"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/c.pdf")));
    const QString aim = folder + QStringLiteral("/aim");
    QVERIFY(QDir().mkpath(aim));
    const QString target = folder + QStringLiteral("/a_ocr.pdf");
    QVERIFY(createFolderLink(aim, target));
    QVERIFY(QDir().rmdir(aim));

    QStringList inputs = { folder + QStringLiteral("/a.pdf"), folder + QStringLiteral("/c.pdf") };
    const QString fileAim = folder + QStringLiteral("/outside/autostart.desktop");
    const QString fileLink = folder + QStringLiteral("/b_ocr.pdf");
    const bool hasFileLink = createSymbolicLink(fileAim, fileLink, false);
    if (hasFileLink)
    {
        QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/b.pdf")));
        inputs << folder + QStringLiteral("/b.pdf");
    }

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles(inputs).added, int(inputs.size()));
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(summary.failedFiles, hasFileLink ? 2 : 1);
    QCOMPARE(summary.succeededFiles, 1);

    QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Failed);
    QVERIFY2(job.getFile(0).message.contains(PDFOCRBatchCommit::getLinkText(target)), qPrintable(job.getFile(0).message));
    QVERIFY(job.getFile(0).writtenFiles.isEmpty());
    QCOMPARE(job.getFile(1).status, PDFOCRBatchFileStatus::Done);
    if (hasFileLink)
    {
        QCOMPARE(job.getFile(2).status, PDFOCRBatchFileStatus::Failed);
        QVERIFY2(job.getFile(2).message.contains(PDFOCRBatchCommit::getLinkText(fileLink)), qPrintable(job.getFile(2).message));
        QVERIFY(!QFileInfo::exists(fileAim));
        QVERIFY(removeLink(fileLink));
    }
    QVERIFY(!QFileInfo::exists(aim));
    QVERIFY(PDFFileRename::isLink(target));
    QVERIFY(findLeftovers(folder).isEmpty());
    QVERIFY(removeLink(target));
}

void OCRBatchTest::runKeepsATargetThatAppears()
{
    // R13a-2, Keep: a file that appears at the output name while the input is recognized (after the start of the file,
    // before the commit) is kept byte for byte and named; a link that appears there the same way is refused at the
    // commit (asked again right before the rename) - nothing is written through it
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-appears"));
    const QString folder = createFolder(QStringLiteral("run-appears"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/c.pdf")));
    const QString target = folder + QStringLiteral("/a_ocr.pdf");
    auto once = std::make_shared<std::atomic<bool>>(false);

    m_recognitionHook = [once, target]()
    {
        if (!once->exchange(true))
        {
            QFile file(target);
            if (file.open(QIODevice::WriteOnly))
            {
                file.write("theirs");
            }
        }
    };
    {
        PDFOCRBatchJob job(runtime.get(), nullptr);
        QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
        PDFOCRBatchSummary summary;
        QVERIFY(runBatch(job, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
        m_recognitionHook = nullptr;
        QCOMPARE(readBytes(target), QByteArray("theirs"));
        QVERIFY(job.getFile(0).writtenFiles.isEmpty());
        QVERIFY2(job.getFile(0).message.contains(QStringLiteral("a_ocr.pdf")), qPrintable(job.getFile(0).message));
    }
    QVERIFY(findLeftovers(folder).isEmpty());

    // A dangling junction appears at the output of c.pdf during its recognition
    const QString aim = folder + QStringLiteral("/aim");
    const QString linkTarget = folder + QStringLiteral("/c_ocr.pdf");
    auto linkOnce = std::make_shared<std::atomic<bool>>(false);
    auto isLinkMade = std::make_shared<std::atomic<bool>>(false);
    m_recognitionHook = [linkOnce, isLinkMade, aim, linkTarget]()
    {
        if (!linkOnce->exchange(true) && QDir().mkpath(aim))
        {
            isLinkMade->store(createFolderLink(aim, linkTarget) && QDir().rmdir(aim));
        }
    };
    {
        PDFOCRBatchJob job(runtime.get(), nullptr);
        QCOMPARE(job.addFiles({ folder + QStringLiteral("/c.pdf") }).added, 1);
        PDFOCRBatchSummary summary;
        QVERIFY(runBatch(job, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
        m_recognitionHook = nullptr;
        QVERIFY(isLinkMade->load());
        QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Failed);
        QVERIFY2(job.getFile(0).message.contains(PDFOCRBatchCommit::getLinkText(linkTarget)), qPrintable(job.getFile(0).message));
    }
    QVERIFY(!QFileInfo::exists(aim));
    QVERIFY(findLeftovers(folder).isEmpty());
    QVERIFY(removeLink(linkTarget));
}

void OCRBatchTest::runOutputBecameAnInput()
{
    // R13a-3, item 96 after the plan: the chosen folder X (empty suffix) is replaced by a link to the folder of the inputs
    // (a junction on Windows) - between the plan and start, and once while the file is recognized. The output X/a.pdf is
    // the input a.pdf now: with Overwrite the file is Failed with the sentence OutputIsInput and the original stays byte
    // for byte (the first time by the start of the file, the second time by the commit).
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-became"));
    const QString inputs = createFolder(QStringLiteral("run-became/in"));
    QVERIFY(writeDocument(*createDocument(1), inputs + QStringLiteral("/a.pdf")));
    const QByteArray original = readBytes(inputs + QStringLiteral("/a.pdf"));
    QVERIFY(!original.isEmpty());
    const QString outputs = QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("run-became/out")));

    PDFOCRBatchSettings settings;
    settings.folder = PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = outputs;
    settings.suffix.clear();
    QCOMPARE(settings.getBlock(), PDFOCRBatchBlock::None);

    for (const bool isDuringTheRun : { false, true })
    {
        QVERIFY(QDir().mkpath(outputs));
        PDFOCRBatchJob job(runtime.get(), nullptr);
        QCOMPARE(job.addFiles({ inputs + QStringLiteral("/a.pdf") }).added, 1);
        PDFOCRBatchPlan plan;
        QVERIFY(makePlan(job, settings, &plan));
        QVERIFY2(plan.outcome.isDone(), qPrintable(plan.outcome.reason));
        QCOMPARE(plan.block, PDFOCRBatchBlock::None);

        auto isSwapped = std::make_shared<std::atomic<bool>>(false);
        if (isDuringTheRun)
        {
            m_recognitionHook = [isSwapped, outputs, inputs]()
            {
                if (!isSwapped->exchange(true))
                {
                    QDir().rmdir(outputs);
                    createFolderLink(inputs, outputs);
                }
            };
        }
        else
        {
            QVERIFY(QDir().rmdir(outputs));
            QVERIFY(createFolderLink(inputs, outputs));
            isSwapped->store(true);
        }

        QSignalSpy spy(&job, &PDFOCRBatchJob::finished);
        const int entered = m_entered.load();
        QVERIFY(job.start(plan, PDFOCRBatchExisting::Overwrite).isDone());
        QVERIFY(spy.wait(timeout()));
        m_recognitionHook = nullptr;
        QVERIFY(isSwapped->load());
        QVERIFY(PDFFileRename::isLink(outputs));

        // Swapped before the start: the start of the file refuses it before the file is read (nothing is recognized);
        // swapped during the recognition: the commit refuses it
        QCOMPARE(m_entered.load() > entered, isDuringTheRun);

        const PDFOCRBatchFileRecord record = job.getFile(0);
        QCOMPARE(record.status, PDFOCRBatchFileStatus::Failed);
        QVERIFY2(record.message.contains(PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::OutputIsInput)), qPrintable(record.message));
        QCOMPARE(readBytes(inputs + QStringLiteral("/a.pdf")), original);
        QVERIFY(findLeftovers(inputs).isEmpty());
        QVERIFY(removeLink(outputs));
    }
}

void OCRBatchTest::countPassHasOneReadInFlight()
{
    // R13a-4: never more than ONE read of the page-count pass in flight. The first read is held (the observer of the
    // test waits); a file added and the first file removed meanwhile start no second read; after the hold the pass goes
    // on with the next file - the removed file is not read again
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    const QString folder = createFolder(QStringLiteral("count-pass"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(3), folder + QStringLiteral("/b.pdf")));

    struct Reads
    {
        QMutex mutex;
        QStringList names;
        std::atomic<int> active = { 0 };
        std::atomic<int> maximum = { 0 };
        std::atomic<bool> isReleased = { false };
    };
    auto reads = std::make_shared<Reads>();
    const int limit = timeout();
    PDFOCRBatchJob job(runtime.get(), nullptr);
    job.setCountReadObserver([reads, limit](const QString& fileName)
    {
        {
            QMutexLocker lock(&reads->mutex);
            reads->names << QFileInfo(fileName).fileName();
        }
        const int active = ++reads->active;
        int maximum = reads->maximum.load();
        while (active > maximum && !reads->maximum.compare_exchange_weak(maximum, active))
        {
        }

        // Bounded: released by the row, or the limit of the test
        QElapsedTimer timer;
        timer.start();
        while (!reads->isReleased.load() && timer.elapsed() < limit)
        {
            QThread::msleep(2);
        }
        --reads->active;
    });

    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    QTRY_COMPARE_WITH_TIMEOUT(reads->active.load(), 1, limit);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/b.pdf") }).added, 1);
    QCOMPARE(job.removeFile(0).status, PDFOCRPartStatus::Done);

    // A window in which a second read would have started (the pool has free threads): none does
    QTest::qWait(200);
    QCOMPARE(reads->active.load(), 1);
    QCOMPARE(reads->maximum.load(), 1);

    reads->isReleased = true;
    QTRY_COMPARE_WITH_TIMEOUT(job.getFile(0).pageCount, 3, limit);
    QTRY_COMPARE_WITH_TIMEOUT(reads->active.load(), 0, limit);
    QCOMPARE(reads->maximum.load(), 1);
    QCOMPARE(job.getKnownPageCount(), qint64(3));
    QMutexLocker lock(&reads->mutex);
    QCOMPARE(reads->names, QStringList({ QStringLiteral("a.pdf"), QStringLiteral("b.pdf") }));
}

void OCRBatchTest::runCountsFollowTheRun()
{
    // R13a-15: the kept page sum follows the count of the run - a file of 2 pages at the count pass has 3 when it is
    // recognized, the sum says 3; a file of no page is Skipped with a sentence (as a file whose every page has text),
    // never Failed
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-counts"));
    const QString folder = createFolder(QStringLiteral("run-counts"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/a.pdf")));
    PDFDocumentBuilder emptyBuilder;
    QVERIFY(writeDocument(emptyBuilder.build(), folder + QStringLiteral("/empty.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf"), folder + QStringLiteral("/empty.pdf") }).added, 2);
    QTRY_COMPARE_WITH_TIMEOUT(job.getFile(0).pageCount, 2, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(job.getFile(1).pageCount, 0, timeout());
    QCOMPARE(job.getKnownPageCount(), qint64(2));

    // The file changes on disk after the count pass
    QVERIFY(writeDocument(*createDocument(3), folder + QStringLiteral("/a.pdf")));
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(job.getFile(0).status, PDFOCRBatchFileStatus::Done);
    QCOMPARE(job.getFile(0).pageCount, 3);
    QCOMPARE(job.getKnownPageCount(), qint64(3));

    QCOMPARE(job.getFile(1).status, PDFOCRBatchFileStatus::Skipped);
    QVERIFY(!job.getFile(1).message.isEmpty());
    QCOMPARE(summary.skippedFiles, 1);
    QCOMPARE(summary.failedFiles, 0);
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/empty_ocr.pdf")));
}

void OCRBatchTest::runReportsWhatTheCopyLost()
{
    // R13a-6 (the table of the gates of R13a): a certified input with form filling allowed (/P 2), a signed input and an
    // input that declares PDF/A are written - and the row of each says what its copy lost, one sentence per property,
    // in the words of the tool's result facts (certification, declared standard) and of the run (signatures)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-lost"));
    const QString folder = createFolder(QStringLiteral("run-lost"));
    QVERIFY(writeDocument(*createSignedDocument(createDocument(1), 2), folder + QStringLiteral("/certified.pdf")));
    QVERIFY(writeDocument(*createSignedDocument(createDocument(1), 0), folder + QStringLiteral("/signed.pdf")));
    const PDFDocumentPointer conformingSource = createDocument(1);
    PDFDocumentBuilder conformingBuilder(conformingSource.data());
    conformingBuilder.setCatalogMetadata("<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?><x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                                         "<rdf:Description rdf:about=\"\" xmlns:pdfaid=\"http://www.aiim.org/pdfa/ns/id/\" pdfaid:part=\"2\" pdfaid:conformance=\"B\"/>"
                                         "</rdf:RDF></x:xmpmeta><?xpacket end=\"w\"?>");
    const PDFDocument conforming = conformingBuilder.build();
    const QStringList declarations = PDFDocumentTool::getConformanceDeclarations(&conforming);
    QVERIFY(!declarations.isEmpty());
    QVERIFY(writeDocument(conforming, folder + QStringLiteral("/conforming.pdf")));

    // The texts of the facts of the result of the tool (their one home)
    PDFDocumentToolResult certificationResult;
    PDFDocMDPPermissions::addCertificationRemoved(&certificationResult, 1);
    QCOMPARE(certificationResult.facts.size(), size_t(1));
    const QString certificationText = certificationResult.facts.front().value;
    const QString conformanceText = PDFDocumentTool::createConformanceFact(declarations).value;
    const QString signaturesText = PDFOCRHeadlessRun::getSignaturesLostText();

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/certified.pdf"), folder + QStringLiteral("/signed.pdf"), folder + QStringLiteral("/conforming.pdf") }).added, 3);
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(job, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(summary.succeededFiles, 3);

    const PDFOCRBatchFileRecord certified = job.getFile(0);
    QCOMPARE(certified.status, PDFOCRBatchFileStatus::Done);
    QVERIFY2(certified.message.contains(certificationText), qPrintable(certified.message));
    QVERIFY(!certified.message.contains(signaturesText));

    const PDFOCRBatchFileRecord signedFile = job.getFile(1);
    QCOMPARE(signedFile.status, PDFOCRBatchFileStatus::Done);
    QVERIFY2(signedFile.message.contains(signaturesText), qPrintable(signedFile.message));
    QVERIFY(!signedFile.message.contains(certificationText));

    const PDFOCRBatchFileRecord conformingFile = job.getFile(2);
    QCOMPARE(conformingFile.status, PDFOCRBatchFileStatus::Done);
    QVERIFY2(conformingFile.message.contains(conformanceText), qPrintable(conformingFile.message));
    QVERIFY(!conformingFile.message.contains(signaturesText));
}

void OCRBatchTest::startSurvivesItsLeaseSignal()
{
    // R13a-9: the lease of a start emits activeRecognitionCountChanged synchronously (foreign code); a slot that deletes
    // the batch job or the run without a review there ends the start - it touches nothing of the deleted object and its
    // lease is returned by the destructor
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("lease-signal"));
    PDFOCRRuntime* runtimePointer = runtime.get();
    const QString folder = createFolder(QStringLiteral("lease-signal"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));

    QPointer<PDFOCRBatchJob> job = new PDFOCRBatchJob(runtimePointer, nullptr);
    QCOMPARE(job->addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(*job, PDFOCRBatchSettings(), &plan));
    {
        QObject context;
        connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&job, runtimePointer]()
        {
            if (job && runtimePointer->getActiveRecognitionCount() > 0)
            {
                delete job.data();
            }
        });
        job->start(plan, PDFOCRBatchExisting::Keep);
        QVERIFY(!job);
    }
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);

    QPointer<PDFOCRHeadlessRun> run = new PDFOCRHeadlessRun(runtimePointer, nullptr);
    {
        QObject context;
        connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&run, runtimePointer]()
        {
            if (run && runtimePointer->getActiveRecognitionCount() > 0)
            {
                delete run.data();
            }
        });
        run->start(createRequest(createDocument(1)));
        QVERIFY(!run);
    }
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
}

void OCRBatchTest::runReportsRemovedLayers()
{
    // R14a-3: a new recognition with "Replace the text layer from PDF4QT" that finds no text on a page removes the
    // earlier layer of it (the page is not searchable any more) - the row of the file names the page
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-removed"));
    const QString folder = createFolder(QStringLiteral("run-removed"));
    QVERIFY(writeDocument(*createDocument(std::vector<QSizeF>{ QSizeF(200, 200), QSizeF(600, 200) }), folder + QStringLiteral("/a.pdf")));

    PDFOCRBatchJob first(runtime.get(), nullptr);
    QCOMPARE(first.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    PDFOCRBatchSummary summary;
    QVERIFY(runBatch(first, PDFOCRBatchSettings(), PDFOCRBatchExisting::Keep, &summary));
    QCOMPARE(first.getFile(0).status, PDFOCRBatchFileStatus::Done);
    QVERIFY(first.getFile(0).removedLayerPages.empty());
    QVERIFY2(first.getFile(0).message.isEmpty(), qPrintable(first.getFile(0).message));
    const PDFDocumentPointer layered = readDocument(folder + QStringLiteral("/a_ocr.pdf"));
    QVERIFY(layered);
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(layered.data(), 0).isPresent && PDFOCRTextLayerWriter::readLayerInfo(layered.data(), 1).isPresent);

    m_emptyWidePages = true;
    PDFOCRBatchSettings settings;
    settings.existingText = PDFOCRExistingTextPolicy::ReplaceOwnLayer;
    PDFOCRBatchJob second(runtime.get(), nullptr);
    QCOMPARE(second.addFiles({ folder + QStringLiteral("/a_ocr.pdf") }).added, 1);
    QVERIFY(runBatch(second, settings, PDFOCRBatchExisting::Keep, &summary));

    const PDFOCRBatchFileRecord record = second.getFile(0);
    QCOMPARE(record.status, PDFOCRBatchFileStatus::Done);
    QCOMPARE(record.removedLayerPages, std::vector<PDFInteger>({ 1 }));
    QVERIFY2(record.message.contains(QStringLiteral("Page 2 has no text layer any more")), qPrintable(record.message));
    const PDFDocumentPointer replaced = readDocument(folder + QStringLiteral("/a_ocr_ocr.pdf"));
    QVERIFY(replaced);
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(replaced.data(), 0).isPresent);
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(replaced.data(), 1).isPresent);

    // A new run of the list: the rows wait again, without the fact of the last run
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(second, settings, &plan));
    m_allowed = 0;
    QVERIFY(second.start(plan, PDFOCRBatchExisting::Overwrite).isDone());
    QVERIFY(second.getFile(0).removedLayerPages.empty());

    // More pages in one sentence
    const QString pages = PDFOCRHeadlessRun::getRemovedLayerText({ 1, 2, 6 });
    QVERIFY2(pages.startsWith(QStringLiteral("Pages ")) && pages.contains(QLatin1Char('7')), qPrintable(pages));
    QVERIFY(PDFOCRHeadlessRun::getRemovedLayerText({ }).isEmpty());
}

void OCRBatchTest::headlessReportsRemovedAndNotWrittenPages()
{
    // R14a-3: the result of a run says which page lost its earlier layer and which got nothing (with the reason), also
    // when the page is the only one of the request and the document changed by the removal alone
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-removed"));
    const std::vector<QSizeF> sizes = { QSizeF(200, 200), QSizeF(600, 200), QSizeF(600, 200) };
    PDFOCRHeadlessRequest request = createRequest(createDocument(sizes));
    request.pages = { 0, 1 };

    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    PDFOCRHeadlessResult result = finishedSpy.takeFirst().front().value<PDFOCRHeadlessResult>();
    QVERIFY(result.outcome.isDone() && result.document);
    QVERIFY(result.removedLayerPages.empty());
    QVERIFY(result.notWrittenPages.empty());
    const PDFDocumentPointer layered = result.document;

    // Page 1 has text again, page 2 lost its layer, page 3 never had one
    m_emptyWidePages = true;
    request = createRequest(layered);
    request.configuration.existingTextPolicy = PDFOCRExistingTextPolicy::ReplaceOwnLayer;
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    result = finishedSpy.takeFirst().front().value<PDFOCRHeadlessResult>();
    QVERIFY2(result.outcome.isDone(), qPrintable(result.outcome.reason));
    QCOMPARE(result.removedLayerPages, std::vector<PDFInteger>({ 1 }));
    QCOMPARE(result.notWrittenPages.size(), size_t(1));
    QCOMPARE(result.notWrittenPages.front().pageIndex, PDFInteger(2));
    QCOMPARE(result.notWrittenPages.front().reasonId, QStringLiteral("no-text"));

    // The page alone: the document changed, no word was recognized
    request.pages = { 1 };
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    result = finishedSpy.takeFirst().front().value<PDFOCRHeadlessResult>();
    QVERIFY2(result.outcome.isDone(), qPrintable(result.outcome.reason));
    QVERIFY(result.document);
    QCOMPARE(result.words, qint64(0));
    QCOMPARE(result.removedLayerPages, std::vector<PDFInteger>({ 1 }));
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(result.document.data(), 1).isPresent);
}

void OCRBatchTest::headlessPageWithoutContents()
{
    // ISO 32000-2, 7.7.3.3, Table 31: /Contents is optional, a page without it is empty. Such a page in a scan is a page
    // without text - not a failed page, which would keep the whole file from being written (allowPageErrors is off).
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-empty"));
    const PDFDocumentPointer scans = createDocument(2);
    PDFDocumentBuilder builder(scans.data());
    builder.appendPage(QRectF(0, 0, 600, 200));
    const PDFDocumentPointer document(new PDFDocument(builder.build()));
    QCOMPARE(document->getCatalog()->getPageCount(), size_t(3));
    QVERIFY(document->getObject(document->getCatalog()->getPage(2)->getContents()).isNull());

    m_emptyWidePages = true;
    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    const PDFOCRHeadlessRequest request = createRequest(document);
    QVERIFY(!request.allowPageErrors);
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QVERIFY2(result.outcome.isDone(), qPrintable(result.outcome.reason));
    QCOMPARE(result.failedPages, 0);
    QCOMPARE(result.recognizedPages, 3);
    QCOMPARE(result.pages.size(), size_t(3));
    QCOMPARE(result.pages[2].state, PDFOCRPageState::NoText);
    QVERIFY(result.document);
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(result.document.data(), 1).isPresent);
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(result.document.data(), 2).isPresent);
}

void OCRBatchTest::abandonEmitsNothing_data()
{
    QTest::addColumn<int>("state");
    QTest::addColumn<bool>("isStopped");

    // The second file of the batch is in work: read off the thread (it has no run of its own yet), recognized, its
    // files written; and the same after a stop that has not ended yet
    QTest::newRow("opening") << int(PDFOCRBatchFileStatus::Opening) << false;
    QTest::newRow("recognizing") << int(PDFOCRBatchFileStatus::Recognizing) << false;
    QTest::newRow("recognizing, stopped") << int(PDFOCRBatchFileStatus::Recognizing) << true;
    QTest::newRow("writing") << int(PDFOCRBatchFileStatus::Writing) << false;
}

void OCRBatchTest::abandonEmitsNothing()
{
    // THE RETIRED OWNER (known item 3 of R14a): abandon gives the batch up at once - from its return on nothing is
    // emitted, every lease is back, the file in work leaves nothing on the disk and the file before it keeps its output
    QFETCH(int, state);
    QFETCH(bool, isStopped);
    const PDFOCRBatchFileStatus wanted = PDFOCRBatchFileStatus(state);

    const QString name = QStringLiteral("abandon-%1-%2").arg(state).arg(isStopped);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(name);
    const QString folder = createFolder(name);
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));
    QVERIFY(writeDocument(*createDocument(20), folder + QStringLiteral("/b.pdf")));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/c.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf"), folder + QStringLiteral("/b.pdf"), folder + QStringLiteral("/c.pdf") }).added, 3);
    PDFOCRBatchSettings settings;
    settings.exportText = true;
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, settings, &plan));

    // The page of the first file is recognized, the first one of the second file waits (not in the row of the write)
    m_allowed = wanted == PDFOCRBatchFileStatus::Recognizing ? 1 : 1000000;
    QVERIFY(job.start(plan, PDFOCRBatchExisting::Keep).isDone());
    QElapsedTimer timer;
    timer.start();
    while (!(job.getFile(1).status == wanted && (wanted != PDFOCRBatchFileStatus::Recognizing || m_entered.load() >= 2)) && job.isRunning() && timer.elapsed() < timeout())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    }
    QCOMPARE(job.getFile(1).status, wanted);
    if (isStopped)
    {
        job.stop();
        QVERIFY(job.isRunning());
    }

    QSignalSpy finishedSpy(&job, &PDFOCRBatchJob::finished);
    QSignalSpy fileSpy(&job, &PDFOCRBatchJob::fileChanged);
    QSignalSpy filesSpy(&job, &PDFOCRBatchJob::filesChanged);

    // The leases (the active recognitions without the jobs of the runtime) go one by one to none, each once
    std::vector<int> leases;
    PDFOCRRuntime* runtimePointer = runtime.get();
    {
        QObject context;
        connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&leases, runtimePointer]() { leases.push_back(runtimePointer->getActiveRecognitionCount() - runtimePointer->getJobCount()); });
        job.abandon();
        QCOMPARE(leases, wanted == PDFOCRBatchFileStatus::Opening ? std::vector<int>({ 0 }) : std::vector<int>({ 1, 0 }));

        // A second one does nothing
        job.abandon();
        QCOMPARE(leases.size(), wanted == PDFOCRBatchFileStatus::Opening ? size_t(1) : size_t(2));
    }
    QVERIFY(!job.isRunning());
    QCOMPARE(job.getProgress().file.phase, PDFOCRHeadlessProgress::Phase::Idle);

    // Everything still in work ends: nobody hears of it
    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QThreadPool::globalInstance()->waitForDone();
    for (int i = 0; i < 20; ++i)
    {
        QCoreApplication::processEvents();
        QThread::msleep(2);
    }
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(fileSpy.count(), 0);
    QCOMPARE(filesSpy.count(), 0);

    // The committed file stays whole, the file in work and the file after it have no output, nothing is left half-written
    const PDFDocumentPointer committed = readDocument(folder + QStringLiteral("/a_ocr.pdf"));
    QVERIFY(committed);
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(committed.data(), 0).isPresent);
    QVERIFY(QFileInfo::exists(folder + QStringLiteral("/a_ocr.txt")));
    for (const QString& output : { QStringLiteral("/b_ocr.pdf"), QStringLiteral("/b_ocr.txt"), QStringLiteral("/c_ocr.pdf"), QStringLiteral("/c_ocr.txt") })
    {
        QVERIFY2(!QFileInfo::exists(folder + output), qPrintable(output));
    }
    QCOMPARE(findLeftovers(folder), QStringList());
}

void OCRBatchTest::abandonReturnsTheLeaseLast()
{
    // The lease emits into foreign code, which may delete the job: abandon returns it by its last statement (a job that
    // is gone is touched by nothing - under a memory checker). And a slot of the lease may itself give the starting job
    // up: the start ends, nothing runs and nothing is emitted.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("abandon-lease"));
    PDFOCRRuntime* runtimePointer = runtime.get();
    const QString folder = createFolder(QStringLiteral("abandon-lease"));
    QVERIFY(writeDocument(*createDocument(2), folder + QStringLiteral("/a.pdf")));

    {
        // R14c-4: whatever a slot of the lease looks at, the run of the file has ended already - at the return of its own
        // lease and of the lease of the batch
        PDFOCRBatchJob job(runtimePointer, nullptr);
        QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
        PDFOCRBatchPlan plan;
        QVERIFY(makePlan(job, PDFOCRBatchSettings(), &plan));
        m_entered = 0;
        m_allowed = 0;
        QVERIFY(job.start(plan, PDFOCRBatchExisting::Keep).isDone());
        QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());
        const PDFOCRHeadlessRun* run = job.findChild<PDFOCRHeadlessRun*>();
        QVERIFY(run && run->isRunning());
        std::vector<int> isRunning;
        {
            QObject context;
            connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&isRunning, run]() { isRunning.push_back(run->isRunning() ? 1 : 0); });
            job.abandon();
        }
        QCOMPARE(isRunning, std::vector<int>({ 0, 0 }));
        m_allowed = 1000000;
        QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    }

    for (const bool isGivenUpInStart : { false, true })
    {
        QPointer<PDFOCRBatchJob> job = new PDFOCRBatchJob(runtimePointer, nullptr);
        QCOMPARE(job->addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
        PDFOCRBatchPlan plan;
        QVERIFY(makePlan(*job, PDFOCRBatchSettings(), &plan));
        QSignalSpy finishedSpy(job.data(), &PDFOCRBatchJob::finished);
        QObject context;
        if (isGivenUpInStart)
        {
            connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&job]() { job->abandon(); });
            QCOMPARE(job->start(plan, PDFOCRBatchExisting::Keep).status, PDFOCRPartStatus::Canceled);
            QVERIFY(!job->isRunning());
            QCOMPARE(runtime->getActiveRecognitionCount(), 0);
            QTest::qWait(20);
            QCOMPARE(finishedSpy.count(), 0);
            delete job.data();
        }
        else
        {
            m_entered = 0;
            m_allowed = 0;
            QVERIFY(job->start(plan, PDFOCRBatchExisting::Keep).isDone());
            QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());

            // The first lease of abandon is the one of the run of the file: the deletion there returns the one of the
            // batch by the destructor, which emits again (the slot deletes once)
            bool isDeleted = false;
            connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&job, &isDeleted]()
            {
                if (!std::exchange(isDeleted, true))
                {
                    delete job.data();
                }
            });
            job->abandon();
            QVERIFY(!job);
            disconnect(runtimePointer, nullptr, &context, nullptr);
            m_allowed = 1000000;
        }
        QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    }

    // The run of the file in its start: the slot of ITS lease (the second one) gives the job up
    QPointer<PDFOCRBatchJob> job = new PDFOCRBatchJob(runtimePointer, nullptr);
    QCOMPARE(job->addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(*job, PDFOCRBatchSettings(), &plan));
    QVERIFY(job->start(plan, PDFOCRBatchExisting::Keep).isDone());
    QSignalSpy finishedSpy(job.data(), &PDFOCRBatchJob::finished);
    int changesAfter = 0;
    bool isGivenUp = false;
    {
        QObject context;
        connect(job.data(), &PDFOCRBatchJob::fileChanged, &context, [&changesAfter, &isGivenUp]() { changesAfter += isGivenUp ? 1 : 0; });
        connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&job, &isGivenUp]()
        {
            if (!isGivenUp)
            {
                isGivenUp = true;
                job->abandon();
            }
        });
        QTRY_VERIFY_WITH_TIMEOUT(isGivenUp, timeout());
    }
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QTest::qWait(20);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(changesAfter, 0);
    delete job.data();
    QThreadPool::globalInstance()->waitForDone();
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/a_ocr.pdf")));
    QCOMPARE(findLeftovers(folder), QStringList());
}

void OCRBatchTest::abandonWithoutARun()
{
    // A tab closed while only a folder is scanned, a plan is made or the pages are counted: these works tell nobody
    // anything either, and the job takes no request any more
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("abandon-idle"));
    const QString folder = createFolder(QStringLiteral("abandon-idle"));
    QVERIFY(writeDocument(*createDocument(1), folder + QStringLiteral("/a.pdf")));

    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/a.pdf") }).added, 1);
    QSignalSpy scanSpy(&job, &PDFOCRBatchJob::folderScanned);
    QSignalSpy planSpy(&job, &PDFOCRBatchJob::planReady);
    QSignalSpy fileSpy(&job, &PDFOCRBatchJob::fileChanged);
    QSignalSpy filesSpy(&job, &PDFOCRBatchJob::filesChanged);
    QVERIFY(job.requestFolder(folder, 0).isDone());
    QVERIFY(job.requestPlan(PDFOCRBatchSettings(), createConfiguration()).isDone());
    job.abandon();

    QThreadPool::globalInstance()->waitForDone();
    QTest::qWait(20);
    QCOMPARE(scanSpy.count(), 0);
    QCOMPARE(planSpy.count(), 0);
    QCOMPARE(fileSpy.count(), 0);

    const QString refusal = PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown);
    QCOMPARE(job.addFiles({ folder + QStringLiteral("/b.pdf") }).outcome.reason, refusal);
    QCOMPARE(job.requestFolder(folder, 0).reason, refusal);
    QCOMPARE(job.requestPlan(PDFOCRBatchSettings(), createConfiguration()).reason, refusal);
    QCOMPARE(job.start(PDFOCRBatchPlan(), PDFOCRBatchExisting::Keep).reason, refusal);
    QCOMPARE(job.removeFile(0).reason, refusal);
    QCOMPARE(job.clearFiles().reason, refusal);
    QCOMPARE(filesSpy.count(), 0);
    QCOMPARE(job.getFileCount(), 1);
}

void OCRBatchTest::headlessAbandon()
{
    // The run without a review given up while it recognizes and while it was stopped: nothing is emitted, its lease is
    // back at once, no file; the object starts a new run then
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("headless-abandon"));
    const QString folder = createFolder(QStringLiteral("headless-abandon"));
    PDFOCRHeadlessRequest request = createRequest(createDocument(2));
    request.documentFileName = folder + QStringLiteral("/a_ocr.pdf");

    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    run.abandon();
    for (const bool isStopped : { false, true })
    {
        m_entered = 0;
        m_allowed = 0;
        QVERIFY(run.start(request).isDone());
        QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());
        if (isStopped)
        {
            run.stop();
        }
        run.abandon();
        QVERIFY(!run.isRunning());
        QCOMPARE(run.getProgress().phase, PDFOCRHeadlessProgress::Phase::Idle);
        QCOMPARE(runtime->getActiveRecognitionCount(), runtime->getJobCount());
        m_allowed = 1000000;
        QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
        QTest::qWait(20);
        QCOMPARE(finishedSpy.count(), 0);
        QVERIFY(!QFileInfo::exists(request.documentFileName));
    }

    // Given up in the end of a run (a slot of its lease): the end emits nothing
    bool isGivenUp = false;
    {
        QObject context;
        PDFOCRRuntime* runtimePointer = runtime.get();
        QVERIFY(run.start(request).isDone());
        connect(runtimePointer, &PDFOCRRuntime::activeRecognitionCountChanged, &context, [&run, &isGivenUp]()
        {
            if (!run.isRunning())
            {
                isGivenUp = true;
                run.abandon();
            }
        });
        QTRY_VERIFY_WITH_TIMEOUT(isGivenUp, timeout());
        QTest::qWait(20);
        QCOMPARE(finishedSpy.count(), 0);
    }

    QVERIFY(QFile::remove(request.documentFileName));
    QVERIFY(run.start(request).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    QVERIFY(finishedSpy.front().front().value<PDFOCRHeadlessResult>().outcome.isDone());
    QVERIFY(readDocument(request.documentFileName));
    QCOMPARE(findLeftovers(folder), QStringList());
}

void OCRBatchTest::headlessStartAfterAbandon_data()
{
    QTest::addColumn<bool>("isStopped");

    // The call the first run leaves in the event loop: its next export; and also the end of its stop
    QTest::newRow("next export") << false;
    QTest::newRow("stop") << true;
}

void OCRBatchTest::headlessStartAfterAbandon()
{
    // R14c-3: the object is usable for a new start right after abandon, also in a slot at the end of an export, when a
    // call of the first run waits in the event loop: the second run ends once, with its own result
    QFETCH(bool, isStopped);
    const QString name = QStringLiteral("headless-restart-%1").arg(isStopped);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(name);
    const QString folder = createFolder(name);
    PDFOCRHeadlessRequest first = createRequest(createDocument(1));
    first.documentFileName = folder + QStringLiteral("/a_ocr.pdf");
    PDFOCRHeadlessExport text;
    text.options.format = PDFOCRExportOptions::Format::Text;
    text.fileName = folder + QStringLiteral("/a_ocr.txt");
    first.exports = { text };
    PDFOCRHeadlessRequest second = createRequest(createDocument(3));
    second.documentFileName = folder + QStringLiteral("/b_ocr.pdf");

    PDFOCRHeadlessRun run(runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRHeadlessRun::finished);
    std::optional<PDFOCRPartStatus> restarted;
    OCRBatchExportWatcher watcher(&run, [&]()
    {
        if (isStopped)
        {
            run.stop();
        }
        run.abandon();
        m_entered = 0;
        m_allowed = 0;
        restarted = run.start(second).status;
        if (isStopped)
        {
            run.stop();
        }
    });
    QVERIFY(run.start(first).isDone());
    QTRY_VERIFY_WITH_TIMEOUT(restarted.has_value(), timeout());
    QCOMPARE(*restarted, PDFOCRPartStatus::Done);
    if (!isStopped)
    {
        // The second run recognizes: nothing of it is written or ended before its pages are done
        QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() >= 1, timeout());
        QCOMPARE(finishedSpy.count(), 0);
        QVERIFY(run.isRunning());
    }
    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, timeout());
    QTest::qWait(20);
    QCOMPARE(finishedSpy.count(), 1);

    // The records are the three pages of the second request, also of a stopped run (the contract of stop)
    const PDFOCRHeadlessResult result = finishedSpy.front().front().value<PDFOCRHeadlessResult>();
    QCOMPARE(result.outcome.status, isStopped ? PDFOCRPartStatus::Canceled : PDFOCRPartStatus::Done);
    QCOMPARE(result.pages.size(), size_t(3));
    QCOMPARE(result.recognizedPages, isStopped ? 0 : 3);
    QCOMPARE(result.writtenFiles, isStopped ? QStringList() : QStringList({ second.documentFileName }));
    QCOMPARE(QFileInfo::exists(second.documentFileName), !isStopped);
    QVERIFY(!QFileInfo::exists(first.documentFileName));
    QVERIFY(!QFileInfo::exists(text.fileName));
    QCOMPARE(findLeftovers(folder), QStringList());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
}

void OCRBatchTest::outputNamesWithoutBidirectionalControls()
{
    // R13b-11 (the core half): a derived output name carries none of the bidirectional controls of the name of its input
    // (U+061C, U+200E, U+200F, U+202A - U+202E, U+2066 - U+2069); two inputs that then give one name are the collision
    // of the plan
    const PDFOCRBatchSettings settings;
    const QString folder = QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("bidi")));
    const QString controls = QString::fromUtf16(u"\u061C\u200E\u200F\u202A\u202B\u202C\u202D\u202E\u2066\u2067\u2068\u2069");
    QCOMPARE(PDFOCRBatchJob::getOutputFileName(folder + QStringLiteral("/in") + controls + QStringLiteral("voice.pdf"), settings, QStringLiteral("pdf")),
             folder + QStringLiteral("/invoice_ocr.pdf"));
    QCOMPARE(PDFOCRBatchJob::getOutputFileName(folder + QString::fromUtf16(u"/fdp.exe\u202E.pdf"), settings, QStringLiteral("txt")), folder + QStringLiteral("/fdp.exe_ocr.txt"));

    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("bidi"));
    createFolder(QStringLiteral("bidi"));
    const QString plain = folder + QStringLiteral("/scan.pdf");
    const QString marked = folder + QString::fromUtf16(u"/scan\u200E.pdf");
    QVERIFY(writeDocument(*createDocument(1), plain));
    QVERIFY(writeDocument(*createDocument(1), marked));
    PDFOCRBatchJob job(runtime.get(), nullptr);
    QCOMPARE(job.addFiles({ plain, marked }).added, 2);
    PDFOCRBatchPlan plan;
    QVERIFY(makePlan(job, settings, &plan));
    QCOMPARE(plan.block, PDFOCRBatchBlock::OutputsCollide);
}

// -------------------------------------------------------------------------
// The runner of the command line (SECURITY_TODO 95, 96, 133)
// -------------------------------------------------------------------------

PDFOCRDocumentRunner::FileTask OCRBatchTest::createRunnerTask(const QString& inputFile)
{
    PDFOCRDocumentRunner::FileTask task;
    task.inputFile = inputFile;
    task.configure = [](const PDFOCRProject*, PDFOCRConfiguration* configuration)
    {
        *configuration = createConfiguration();
        return QString();
    };
    return task;
}

std::vector<PDFOCRDocumentRunner::OutputConflict::Kind> OCRBatchTest::getConflictKinds(const std::vector<PDFOCRDocumentRunner::FileTask>& tasks)
{
    std::vector<PDFOCRDocumentRunner::OutputConflict::Kind> kinds;
    for (const PDFOCRDocumentRunner::OutputConflict& conflict : PDFOCRDocumentRunner::findOutputConflicts(tasks))
    {
        if (conflict.message.isEmpty() != (conflict.kind == PDFOCRDocumentRunner::OutputConflict::Kind::None))
        {
            QTest::qFail("A conflict without its message, or a message without a conflict", __FILE__, __LINE__);
        }
        kinds.push_back(conflict.kind);
    }
    return kinds;
}

void OCRBatchTest::runnerTextNeedsCopyPermission_data()
{
    QTest::addColumn<QString>("extension");
    QTest::newRow("text") << QStringLiteral("txt");
    QTest::newRow("hocr") << QStringLiteral("hocr");
    QTest::newRow("alto") << QStringLiteral("xml");
    QTest::newRow("tsv") << QStringLiteral("tsv");
    QTest::newRow("project") << QStringLiteral("pdf4qt-ocr");
}

void OCRBatchTest::runnerTextNeedsCopyPermission()
{
    // ISO 32000-2, Table 22, bit 5: "Copy or otherwise extract text and graphics from the document". Each output that
    // carries the text needs it; 7.6.4.1: a document opened by the owner password has no restriction. The document
    // opens without a password, so the reader alone never asks for the one of the owner.
    using FileResult = PDFOCRDocumentRunner::FileResult;
    QFETCH(QString, extension);
    const uint32_t noCopy = 0xFFFFFFFCu & ~uint32_t(PDFSecurityHandler::Permission::CopyContent);
    const QString folder = createFolder(QStringLiteral("runner-copy-") + extension);
    const QString locked = folder + QStringLiteral("/locked.pdf");
    const QString open = folder + QStringLiteral("/open.pdf");
    QVERIFY(writeEncrypted(*createDocument(1), locked, QString(), noCopy));
    QVERIFY(writeDocument(*createDocument(1), open));

    const QString output = folder + QStringLiteral("/text.") + extension;
    auto run = [&](const QString& input, const QString& password)
    {
        PDFOCRDocumentRunner::FileTask task = createRunnerTask(input);
        task.password = password;
        QString& name = extension == QLatin1String("txt") ? task.exportText :
                        extension == QLatin1String("hocr") ? task.exportHocr :
                        extension == QLatin1String("xml") ? task.exportAlto :
                        extension == QLatin1String("tsv") ? task.exportTsv : task.saveProjectFile;
        name = output;
        return PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), nullptr, nullptr);
    };

    // Refused before the recognition; a wrong password gives nothing
    for (const QString& password : { QString(), QStringLiteral("wrong") })
    {
        m_entered = 0;
        const FileResult refused = run(locked, password);
        QCOMPARE(refused.status, FileResult::Status::Skipped);
        QCOMPARE(refused.stage, FileResult::Stage::Permissions);
        QVERIFY(refused.isTextRefused);
        QVERIFY(!refused.message.isEmpty());
        QCOMPARE(m_entered.load(), 0);
        QVERIFY(!QFileInfo::exists(output));
    }

    // The owner gets the text, and is told that it is not encrypted any more
    const FileResult owner = run(locked, QStringLiteral("owner"));
    QVERIFY2(owner.status == FileResult::Status::Success, qPrintable(owner.message));
    QCOMPARE(owner.stage, FileResult::Stage::None);
    QVERIFY(!owner.isTextRefused);
    QVERIFY2(owner.message.contains(QStringLiteral("encrypted")), qPrintable(owner.message));
    QVERIFY(readBytes(output).contains("recognized"));
    QVERIFY(QFile::remove(output));

    // A document without encryption as before
    const FileResult plain = run(open, QString());
    QVERIFY2(plain.status == FileResult::Status::Success, qPrintable(plain.message));
    QVERIFY2(plain.message.isEmpty(), qPrintable(plain.message));
    QVERIFY(readBytes(output).contains("recognized"));
}

void OCRBatchTest::runnerWritesTheDocumentWithoutItsText()
{
    // The rule of the application (headlessGatesOfTheOutputs): the copy with the text layer keeps the encryption and
    // the permissions, so it is written; the export and the project are left out, and the result says it
    using FileResult = PDFOCRDocumentRunner::FileResult;
    const uint32_t noCopy = 0xFFFFFFFCu & ~uint32_t(PDFSecurityHandler::Permission::CopyContent);
    const QString folder = createFolder(QStringLiteral("runner-document"));
    const QString input = folder + QStringLiteral("/locked.pdf");
    QVERIFY(writeEncrypted(*createDocument(1), input, QString(), noCopy));

    PDFOCRDocumentRunner::FileTask task = createRunnerTask(input);
    task.outputFile = folder + QStringLiteral("/locked_ocr.pdf");
    task.exportText = folder + QStringLiteral("/locked_ocr.txt");
    task.saveProjectFile = folder + QStringLiteral("/locked.pdf4qt-ocr");
    FileResult result = PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), nullptr, nullptr);
    QVERIFY2(result.status == FileResult::Status::Success, qPrintable(result.message));
    QCOMPARE(result.stage, FileResult::Stage::Permissions);
    QVERIFY(result.isTextRefused);
    QVERIFY(!result.message.isEmpty());
    QVERIFY(!QFileInfo::exists(task.exportText));
    QVERIFY(!QFileInfo::exists(task.saveProjectFile));

    const PDFDocumentPointer source = readDocument(input);
    const PDFDocumentPointer written = readDocument(task.outputFile);
    QVERIFY(source && written);
    QVERIFY(PDFDocumentWriter::hasSameEncryption(written.data(), source.data()));
    QVERIFY(!written->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::CopyContent));
    QVERIFY(!PDFOCRTextLayerWriter::getOwnLayerContentReferences(written.data(), 0).empty());

    // The document alone: nothing is refused
    task.outputFile = folder + QStringLiteral("/alone.pdf");
    task.exportText.clear();
    task.saveProjectFile.clear();
    result = PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), nullptr, nullptr);
    QCOMPARE(result.status, FileResult::Status::Success);
    QCOMPARE(result.stage, FileResult::Stage::None);
    QVERIFY(!result.isTextRefused);
    QVERIFY2(result.message.isEmpty(), qPrintable(result.message));
    QVERIFY(QFileInfo::exists(task.outputFile));
}

void OCRBatchTest::runnerMessagesQuoteNoText()
{
    // The error of an engine or of the writer may quote what was recognized: without the permission to copy only the
    // code of the error is named, in the progress and in the result; with the permission the message stays
    const uint32_t all = 0xFFFFFFFCu;
    const uint32_t noCopy = all & ~uint32_t(PDFSecurityHandler::Permission::CopyContent);
    const QString folder = createFolder(QStringLiteral("runner-messages"));
    m_testEngine->setHandler([](const PDFOCRRecognitionInput& input, const PDFOperationControl*)
    {
        PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        output.error = PDFOCRError::create(PDFOCRErrorCode::InvalidEngineOutput, QStringLiteral("Bad word 'confidential'"), QStringLiteral("recognition"));
        return output;
    });
    const auto restoreHandler = qScopeGuard([this]() { setHandler(); });

    for (const bool isAllowed : { false, true })
    {
        const QString input = folder + (isAllowed ? QStringLiteral("/open.pdf") : QStringLiteral("/locked.pdf"));
        QVERIFY(writeEncrypted(*createDocument(1), input, QString(), isAllowed ? all : noCopy));
        PDFOCRDocumentRunner::FileTask task = createRunnerTask(input);
        task.outputFile = folder + QStringLiteral("/failed.pdf");

        QStringList progressMessages;
        const PDFOCRDocumentRunner::FileResult result = PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), [&progressMessages](int, int, const PDFOCRPageResult* page)
        {
            if (page && page->error)
            {
                progressMessages << page->error.message;
            }
        }, nullptr);
        QCOMPARE(result.stage, PDFOCRDocumentRunner::FileResult::Stage::PageErrors);
        QCOMPARE(progressMessages.size(), qsizetype(1));
        QCOMPARE(result.result.records.size(), size_t(1));
        for (const QString& message : { progressMessages.front(), result.result.records.front().message })
        {
            QCOMPARE(message.contains(QStringLiteral("confidential")), isAllowed);
            QCOMPARE(message.contains(PDFOCRError::getCodeIdentifier(PDFOCRErrorCode::InvalidEngineOutput)), !isAllowed);
        }
    }

    // The writer: a folder that does not exist fails the write with an error that names the file
    setHandler();
    for (const bool isAllowed : { false, true })
    {
        PDFOCRDocumentRunner::FileTask task = createRunnerTask(folder + (isAllowed ? QStringLiteral("/open.pdf") : QStringLiteral("/locked.pdf")));
        task.outputFile = folder + QStringLiteral("/missing/failed.pdf");
        const PDFOCRDocumentRunner::FileResult result = PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), nullptr, nullptr);
        QCOMPARE(result.status, PDFOCRDocumentRunner::FileResult::Status::Failed);
        QCOMPARE(result.stage, PDFOCRDocumentRunner::FileResult::Stage::Writing);
        QCOMPARE(result.message.contains(QStringLiteral("failed.pdf")), isAllowed);
        QCOMPARE(result.writeResult.errorMessage.contains(QStringLiteral("failed.pdf")), isAllowed);
    }
}

void OCRBatchTest::runnerOutputConflicts()
{
    // SECURITY_TODO 96, 133: no output of a run is a file the run reads, nor another output
    using Kind = PDFOCRDocumentRunner::OutputConflict::Kind;
    const QString folder = createFolder(QStringLiteral("runner-conflicts"));
    auto path = [&folder](const QString& name) { return folder + QLatin1Char('/') + name; };
    QVERIFY(writeBytes(path(QStringLiteral("a.pdf")), "a"));
    QVERIFY(writeBytes(path(QStringLiteral("a_ocr.pdf")), "a_ocr"));
    auto createTask = [&](const QString& input, const QString& output, const QString& text)
    {
        PDFOCRDocumentRunner::FileTask task = createRunnerTask(path(input));
        task.outputFile = output.isEmpty() ? QString() : path(output);
        task.exportText = text.isEmpty() ? QString() : path(text);
        return task;
    };
    const auto a = createTask(QStringLiteral("a.pdf"), QStringLiteral("a_ocr.pdf"), QString());
    const auto aOcr = createTask(QStringLiteral("a_ocr.pdf"), QStringLiteral("a_ocr_ocr.pdf"), QString());
    const auto b = createTask(QStringLiteral("b.pdf"), QStringLiteral("b_ocr.pdf"), QStringLiteral("b_ocr.txt"));

    // The output of a.pdf is the input a_ocr.pdf, wherever it stands in the batch; the other files have no conflict
    QCOMPARE(getConflictKinds({ a, b, aOcr }), std::vector<Kind>({ Kind::OverInput, Kind::None, Kind::None }));
    QCOMPARE(getConflictKinds({ aOcr, b, a }), std::vector<Kind>({ Kind::None, Kind::None, Kind::OverInput }));
    QCOMPARE(getConflictKinds({ a, b }), std::vector<Kind>({ Kind::None, Kind::None }));
    QCOMPARE(getConflictKinds({}), std::vector<Kind>());

    // Other names of the same file: the case (one case for every system), ".." - also for a file that does not exist
    QCOMPARE(getConflictKinds({ createTask(QStringLiteral("a.pdf"), QStringLiteral("A_OCR.PDF"), QString()), aOcr }), std::vector<Kind>({ Kind::OverInput, Kind::None }));
    QCOMPARE(getConflictKinds({ createTask(QStringLiteral("a.pdf"), QStringLiteral("x/../a_ocr.pdf"), QString()), aOcr }), std::vector<Kind>({ Kind::OverInput, Kind::None }));
    QCOMPARE(getConflictKinds({ b, createTask(QStringLiteral("c.pdf"), QString(), QStringLiteral("./B_ocr.TXT")) }), std::vector<Kind>({ Kind::OverOutput, Kind::OverOutput }));

    // Two files with one output (scan.pdf and scan.tif of a mask): neither of them wins, the others go on; it is
    // reported also when an output of the file is an input
    const auto pdf = createTask(QStringLiteral("scan.pdf"), QStringLiteral("scan_ocr.pdf"), QString());
    const auto tif = createTask(QStringLiteral("scan.tif"), QStringLiteral("scan_ocr.pdf"), QString());
    QCOMPARE(getConflictKinds({ pdf, b, tif }), std::vector<Kind>({ Kind::OverOutput, Kind::None, Kind::OverOutput }));
    const auto third = createTask(QStringLiteral("scan_ocr.pdf"), QStringLiteral("third.pdf"), QString());
    QCOMPARE(getConflictKinds({ pdf, tif, third }), std::vector<Kind>({ Kind::OverOutput, Kind::OverOutput, Kind::None }));

    // One file: its outputs, the project (133) and the word lists
    QCOMPARE(getConflictKinds({ createTask(QStringLiteral("a.pdf"), QStringLiteral("a.pdf"), QString()) }), std::vector<Kind>({ Kind::OverInput }));
    QCOMPARE(getConflictKinds({ createTask(QStringLiteral("a.pdf"), QString(), QStringLiteral("a.pdf")) }), std::vector<Kind>({ Kind::OverInput }));
    QCOMPARE(getConflictKinds({ createTask(QStringLiteral("a.pdf"), QStringLiteral("out"), QStringLiteral("out")) }), std::vector<Kind>({ Kind::OverOutput }));

    auto project = createTask(QStringLiteral("a.pdf"), QString(), QStringLiteral("a.txt"));
    project.saveProjectFile = path(QStringLiteral("a.pdf"));
    QCOMPARE(getConflictKinds({ project }), std::vector<Kind>({ Kind::OverInput }));
    project.saveProjectFile = path(QStringLiteral("a.txt"));
    QCOMPARE(getConflictKinds({ project }), std::vector<Kind>({ Kind::OverOutput }));
    project.saveProjectFile = path(QStringLiteral("a.pdf4qt-ocr"));
    QCOMPARE(getConflictKinds({ project }), std::vector<Kind>({ Kind::None }));

    // The project that is read can be saved again, no other output replaces it
    project.projectFile = project.saveProjectFile;
    QCOMPARE(getConflictKinds({ project }), std::vector<Kind>({ Kind::None }));
    project.saveProjectFile.clear();
    project.exportText = project.projectFile;
    QCOMPARE(getConflictKinds({ project }), std::vector<Kind>({ Kind::OverInput }));

    auto words = createTask(QStringLiteral("a.pdf"), QString(), QStringLiteral("words.txt"));
    words.otherInputFiles = QStringList({ QString(), path(QStringLiteral("words.txt")) });
    QCOMPARE(getConflictKinds({ words }), std::vector<Kind>({ Kind::OverInput }));

    // A folder that does not exist has no key of its own, the names are compared
    QCOMPARE(getConflictKinds({ createTask(QStringLiteral("a.pdf"), QStringLiteral("none/x.pdf"), QStringLiteral("none/X.pdf")) }), std::vector<Kind>({ Kind::OverOutput }));
    QCOMPARE(getConflictKinds({ createTask(QStringLiteral("a.pdf"), QStringLiteral("none/x.pdf"), QStringLiteral("none/y.pdf")) }), std::vector<Kind>({ Kind::None }));
}

void OCRBatchTest::runnerOutputConflictsOfLinks()
{
    using Kind = PDFOCRDocumentRunner::OutputConflict::Kind;
    const QString folder = createFolder(QStringLiteral("runner-links/real"));
    const QString linked = QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("runner-links/linked")));
    if (!createFolderLink(folder, linked))
    {
        QSKIP("The system refuses to create a link of a folder: the identity of files behind a link is not checked here.");
    }
    const auto unlink = qScopeGuard([&linked]() { removeLink(linked); });
    QVERIFY(writeBytes(folder + QStringLiteral("/a.pdf"), "a"));

    // The output folder is a link to the folder of the inputs
    PDFOCRDocumentRunner::FileTask task = createRunnerTask(folder + QStringLiteral("/a.pdf"));
    task.saveProjectFile = linked + QStringLiteral("/a.pdf");
    QCOMPARE(getConflictKinds({ task }), std::vector<Kind>({ Kind::OverInput }));

    // Two names of an output, which does not exist yet
    task.saveProjectFile = linked + QStringLiteral("/new.txt");
    task.exportText = folder + QStringLiteral("/new.txt");
    QCOMPARE(getConflictKinds({ task }), std::vector<Kind>({ Kind::OverOutput }));

    // A link of a file is written through (QSaveFile), also when its target does not exist yet. Windows without the
    // privilege of symbolic links has a shortcut, which is a link for Qt too.
    const QString target = folder + QStringLiteral("/target.txt");
    QString link = folder + QStringLiteral("/link.txt");
    if (!createSymbolicLink(target, link, false))
    {
        link += QStringLiteral(".lnk");
        QVERIFY(QFile::link(target, link));
    }
    QVERIFY(QFileInfo(link).isSymLink());
    QVERIFY(!QFileInfo::exists(target));
    task.saveProjectFile = target;
    task.exportText = link;
    QCOMPARE(getConflictKinds({ task }), std::vector<Kind>({ Kind::OverOutput }));
    QSaveFile file(link);
    QVERIFY(file.open(QSaveFile::WriteOnly) && file.write("text") == 4 && file.commit());
    QCOMPARE(readBytes(target), QByteArray("text"));
}

void OCRBatchTest::runnerKeepsItsInputs()
{
    // The runner itself refuses such a task before it reads or writes anything, so no caller can forget the check
    using FileResult = PDFOCRDocumentRunner::FileResult;
    const QString folder = createFolder(QStringLiteral("runner-inputs"));
    const QString input = folder + QStringLiteral("/a.pdf");
    QVERIFY(writeDocument(*createDocument(1), input));
    const QByteArray original = readBytes(input);
    QVERIFY(!original.isEmpty());

    m_entered = 0;
    PDFOCRDocumentRunner::FileTask task = createRunnerTask(input);
    task.saveProjectFile = input;
    FileResult result = PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), nullptr, nullptr);
    QCOMPARE(result.status, FileResult::Status::Failed);
    QCOMPARE(result.stage, FileResult::Stage::Configuration);
    QCOMPARE(m_entered.load(), 0);
    QCOMPARE(readBytes(input), original);

    // The project read and saved under one name keeps working, and its results are used
    const QString project = folder + QStringLiteral("/a.pdf4qt-ocr");
    task.saveProjectFile = project;
    result = PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), nullptr, nullptr);
    QVERIFY2(result.status == FileResult::Status::Success, qPrintable(result.message));
    QCOMPARE(m_entered.load(), 1);
    task.projectFile = project;
    result = PDFOCRDocumentRunner::processFile(task, PDFOCRDocumentRunner::Settings(), nullptr, nullptr);
    QVERIFY2(result.status == FileResult::Status::Success, qPrintable(result.message));
    QCOMPARE(m_entered.load(), 1);
    QVERIFY(readBytes(project).contains("recognized"));
    QCOMPARE(readBytes(input), original);
}

QTEST_MAIN(OCRBatchTest)

#include "tst_ocrbatchtest.moc"
