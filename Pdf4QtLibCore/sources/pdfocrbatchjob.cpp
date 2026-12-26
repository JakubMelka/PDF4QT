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

#include "pdfocrbatchjob.h"
#include "pdffilerename.h"
#include "pdfocrbatchcommit.h"
#include "pdfocrbatchplanner.h"
#include "pdfocrengine.h"
#include "pdfocrexportjob.h"
#include "pdfocrruntime.h"
#include "pdfocrsettingsstorage.h"
#include "pdfocrtask.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>

#include <any>
#include <filesystem>
#include <system_error>

namespace pdf
{

// Stage O6 (package BATCHCORE) writes the job. Built before it by K12 (the contracts of the stage): the
// value PDFOCRBatchSettings with its load rule, PDFOCRBatchJob::getOutputFileName and the sentences.

/// The names of the stored values of PDFOCRBatchSettings (stable: they are in the database)
class PDFOCRBatchSettingsHelper
{
public:
    PDFOCRBatchSettingsHelper() = delete;

    static constexpr const char* KEY_FOLDER = "folder";
    static constexpr const char* KEY_OUTPUT_DIRECTORY = "outputDirectory";
    static constexpr const char* KEY_SUFFIX = "suffix";
    static constexpr const char* KEY_WRITE_DOCUMENT = "writeDocument";
    static constexpr const char* KEY_COMPRESSION = "compression";
    static constexpr const char* KEY_EXPORT_TEXT = "exportText";
    static constexpr const char* KEY_EXPORT_HOCR = "exportHocr";
    static constexpr const char* KEY_EXPORT_ALTO = "exportAlto";
    static constexpr const char* KEY_EXPORT_TSV = "exportTsv";
    static constexpr const char* KEY_SKIP_EXISTING = "skipExisting";
    static constexpr const char* KEY_PROFILE = "profile";
    static constexpr const char* KEY_LANGUAGES = "languages";
    static constexpr const char* KEY_MODELS = "models";
    static constexpr const char* KEY_EXISTING_TEXT = "existingText";
    static constexpr const char* KEY_MIXED_PAGES = "mixedPages";
    static constexpr const char* KEY_ALLOW_PAGE_ERRORS = "allowPageErrors";
    static constexpr const char* KEY_ALLOW_REDUCED_RESOLUTION = "allowReducedResolution";

    static constexpr const char* FOLDER_NEXT_TO_ORIGINAL = "next-to-original";
    static constexpr const char* FOLDER_CHOSEN = "folder";
    static constexpr const char* COMPRESSION_OFF = "off";
    static constexpr const char* COMPRESSION_LOSSLESS = "lossless";
    static constexpr const char* EXISTING_SKIP = "skip";
    static constexpr const char* EXISTING_REPLACE_OWN_LAYER = "replace-own-layer";
    static constexpr const char* EXISTING_REVIEW_ONLY = "review-only";
    static constexpr const char* MIXED_SKIP = "skip";
    static constexpr const char* MIXED_REVIEW_ONLY = "review-only";
    static constexpr const char* MIXED_MASK = "mask-existing-text";

    static QString getExistingTextId(PDFOCRExistingTextPolicy policy)
    {
        switch (policy)
        {
            case PDFOCRExistingTextPolicy::OnlyPagesWithoutText:
                return QLatin1String(EXISTING_SKIP);
            case PDFOCRExistingTextPolicy::ReplaceOwnLayer:
                return QLatin1String(EXISTING_REPLACE_OWN_LAYER);
            case PDFOCRExistingTextPolicy::ReviewOnly:
                return QLatin1String(EXISTING_REVIEW_ONLY);
            case PDFOCRExistingTextPolicy::AddInRegions:
                break;
        }
        return QString();
    }

    static std::optional<PDFOCRExistingTextPolicy> getExistingText(const QString& id)
    {
        if (id == QLatin1String(EXISTING_SKIP))
        {
            return PDFOCRExistingTextPolicy::OnlyPagesWithoutText;
        }
        if (id == QLatin1String(EXISTING_REPLACE_OWN_LAYER))
        {
            return PDFOCRExistingTextPolicy::ReplaceOwnLayer;
        }
        if (id == QLatin1String(EXISTING_REVIEW_ONLY))
        {
            return PDFOCRExistingTextPolicy::ReviewOnly;
        }
        return std::nullopt;
    }

    static QString getMixedPagesId(PDFOCRRunPolicy::MixedPages mixedPages)
    {
        switch (mixedPages)
        {
            case PDFOCRRunPolicy::MixedPages::Skip:
                return QLatin1String(MIXED_SKIP);
            case PDFOCRRunPolicy::MixedPages::ReviewOnly:
                return QLatin1String(MIXED_REVIEW_ONLY);
            case PDFOCRRunPolicy::MixedPages::MaskExistingText:
                return QLatin1String(MIXED_MASK);
        }
        return QLatin1String(MIXED_SKIP);
    }

    static PDFOCRRunPolicy::MixedPages getMixedPages(const QString& id)
    {
        if (id == QLatin1String(MIXED_REVIEW_ONLY))
        {
            return PDFOCRRunPolicy::MixedPages::ReviewOnly;
        }
        if (id == QLatin1String(MIXED_MASK))
        {
            return PDFOCRRunPolicy::MixedPages::MaskExistingText;
        }
        return PDFOCRRunPolicy::MixedPages::Skip;
    }

    /// A stored switch: a value of another type keeps \p defaultValue
    static bool getBool(const QJsonObject& object, const char* key, bool defaultValue)
    {
        const QJsonValue value = object.value(QLatin1String(key));
        return value.isBool() ? value.toBool() : defaultValue;
    }

    /// A stored text; a value of another type is an empty text
    static QString getString(const QJsonObject& object, const char* key)
    {
        const QJsonValue value = object.value(QLatin1String(key));
        return value.isString() ? value.toString() : QString();
    }
};

QString PDFOCRBatchSettings::getOutputDirectory() const
{
    if (folder != Folder::Chosen)
    {
        return QString();
    }

    // Trimmed in this ONE place (finding D17: the old dialog used the folder trimmed for its check and
    // untrimmed for the names)
    const QString trimmed = outputDirectory.trimmed();
    return trimmed.isEmpty() ? QString() : QDir::cleanPath(trimmed);
}

std::vector<PDFOCRExportOptions::Format> PDFOCRBatchSettings::getExportFormats() const
{
    std::vector<PDFOCRExportOptions::Format> formats;
    if (exportText)
    {
        formats.push_back(PDFOCRExportOptions::Format::Text);
    }
    if (exportHocr)
    {
        formats.push_back(PDFOCRExportOptions::Format::Hocr);
    }
    if (exportAlto)
    {
        formats.push_back(PDFOCRExportOptions::Format::Alto);
    }
    if (exportTsv)
    {
        formats.push_back(PDFOCRExportOptions::Format::Tsv);
    }
    return formats;
}

PDFOCRBatchBlock PDFOCRBatchSettings::getBlock() const
{
    if (!hasOutput())
    {
        return PDFOCRBatchBlock::NoOutput;
    }

    // Next to the original with no suffix the PDF of an input would be the input itself
    if (!isValidSuffix(suffix) || (suffix.isEmpty() && writeDocument && folder == Folder::NextToOriginal))
    {
        return PDFOCRBatchBlock::InvalidSuffix;
    }

    if (folder == Folder::Chosen)
    {
        const QString directory = getOutputDirectory();
        if (directory.isEmpty() || directory.size() > MAXIMUM_FOLDER_LENGTH || !QDir::isAbsolutePath(directory))
        {
            return PDFOCRBatchBlock::InvalidFolder;
        }
    }

    return PDFOCRBatchBlock::None;
}

PDFOCRConfiguration PDFOCRBatchSettings::createConfiguration(const PDFOCRConfiguration& source) const
{
    PDFOCRConfiguration configuration = source;
    if (languages)
    {
        configuration.languages = *languages;
    }
    if (modelProfile)
    {
        configuration.profile = *modelProfile;
    }
    if (existingText)
    {
        configuration.existingTextPolicy = *existingText;
    }

    // A batch has no regions: the policy of the drawn regions of the source means its default
    if (configuration.existingTextPolicy == PDFOCRExistingTextPolicy::AddInRegions)
    {
        configuration.existingTextPolicy = PDFOCRExistingTextPolicy::OnlyPagesWithoutText;
    }

    // The compression of a write is the one of the request (createCompression), never a stored one
    configuration.compression = PDFOCRCompressionSettings();
    return configuration;
}

PDFOCRRunPolicy PDFOCRBatchSettings::createPolicy() const
{
    PDFOCRRunPolicy policy;
    policy.mixedPages = mixedPages;
    policy.correctedPages = PDFOCRRunPolicy::CorrectedPages::Skip;
    policy.allowReducedResolution = allowReducedResolution;
    return policy;
}

PDFOCRCompressionSettings PDFOCRBatchSettings::createCompression() const
{
    PDFOCRCompressionSettings compression;
    compression.mode = PDFOCRHeadlessRun::isCompressionModeAllowed(compressionMode) ? compressionMode : PDFOCRCompressionMode::Off;
    return compression;
}

bool PDFOCRBatchSettings::isValidSuffix(const QString& suffix)
{
    if (suffix.size() > MAXIMUM_SUFFIX_LENGTH)
    {
        return false;
    }

    for (const QChar character : suffix)
    {
        const char16_t code = character.unicode();
        if (code < 0x20 || code == 0x7F)
        {
            return false;
        }

        switch (code)
        {
            case u'/':
            case u'\\':
            case u'<':
            case u'>':
            case u':':
            case u'"':
            case u'|':
            case u'?':
            case u'*':
                return false;

            default:
                break;
        }
    }

    // A name that ends with a dot or a space is another name for Windows
    return suffix.isEmpty() || (!suffix.endsWith(QLatin1Char('.')) && !suffix.endsWith(QLatin1Char(' ')));
}

QJsonObject PDFOCRBatchSettings::toJson() const
{
    using Helper = PDFOCRBatchSettingsHelper;

    QJsonObject object;
    object[QLatin1String(Helper::KEY_FOLDER)] = QLatin1String(folder == Folder::Chosen ? Helper::FOLDER_CHOSEN : Helper::FOLDER_NEXT_TO_ORIGINAL);
    object[QLatin1String(Helper::KEY_OUTPUT_DIRECTORY)] = outputDirectory;
    object[QLatin1String(Helper::KEY_SUFFIX)] = suffix;
    object[QLatin1String(Helper::KEY_WRITE_DOCUMENT)] = writeDocument;
    object[QLatin1String(Helper::KEY_COMPRESSION)] = QLatin1String(compressionMode == PDFOCRCompressionMode::Off ? Helper::COMPRESSION_OFF : Helper::COMPRESSION_LOSSLESS);
    object[QLatin1String(Helper::KEY_EXPORT_TEXT)] = exportText;
    object[QLatin1String(Helper::KEY_EXPORT_HOCR)] = exportHocr;
    object[QLatin1String(Helper::KEY_EXPORT_ALTO)] = exportAlto;
    object[QLatin1String(Helper::KEY_EXPORT_TSV)] = exportTsv;
    object[QLatin1String(Helper::KEY_SKIP_EXISTING)] = skipExisting;
    object[QLatin1String(Helper::KEY_PROFILE)] = profileName;
    if (languages)
    {
        object[QLatin1String(Helper::KEY_LANGUAGES)] = QJsonArray::fromStringList(*languages);
    }
    if (modelProfile)
    {
        object[QLatin1String(Helper::KEY_MODELS)] = PDFOCRConfiguration::getProfileIdentifier(*modelProfile);
    }
    if (existingText && !Helper::getExistingTextId(*existingText).isEmpty())
    {
        object[QLatin1String(Helper::KEY_EXISTING_TEXT)] = Helper::getExistingTextId(*existingText);
    }
    object[QLatin1String(Helper::KEY_MIXED_PAGES)] = Helper::getMixedPagesId(mixedPages);
    object[QLatin1String(Helper::KEY_ALLOW_PAGE_ERRORS)] = allowPageErrors;
    object[QLatin1String(Helper::KEY_ALLOW_REDUCED_RESOLUTION)] = allowReducedResolution;
    return object;
}

PDFOCRBatchSettings PDFOCRBatchSettings::fromJson(const QJsonObject& object)
{
    using Helper = PDFOCRBatchSettingsHelper;

    PDFOCRBatchSettings settings;
    const PDFOCRBatchSettings defaults;

    settings.folder = Helper::getString(object, Helper::KEY_FOLDER) == QLatin1String(Helper::FOLDER_CHOSEN) ? Folder::Chosen : Folder::NextToOriginal;

    const QString directory = Helper::getString(object, Helper::KEY_OUTPUT_DIRECTORY);
    settings.outputDirectory = directory.size() <= MAXIMUM_FOLDER_LENGTH ? directory : QString();

    const QJsonValue suffixValue = object.value(QLatin1String(Helper::KEY_SUFFIX));
    settings.suffix = suffixValue.isString() && isValidSuffix(suffixValue.toString()) ? suffixValue.toString() : defaults.suffix;

    settings.writeDocument = Helper::getBool(object, Helper::KEY_WRITE_DOCUMENT, defaults.writeDocument);

    // Off or Lossless; whatever else is stored, a lossy mode is never read
    const QString compression = Helper::getString(object, Helper::KEY_COMPRESSION);
    if (compression == QLatin1String(Helper::COMPRESSION_OFF))
    {
        settings.compressionMode = PDFOCRCompressionMode::Off;
    }
    else if (compression == QLatin1String(Helper::COMPRESSION_LOSSLESS))
    {
        settings.compressionMode = PDFOCRCompressionMode::Lossless;
    }
    else
    {
        settings.compressionMode = defaults.compressionMode;
    }

    settings.exportText = Helper::getBool(object, Helper::KEY_EXPORT_TEXT, defaults.exportText);
    settings.exportHocr = Helper::getBool(object, Helper::KEY_EXPORT_HOCR, defaults.exportHocr);
    settings.exportAlto = Helper::getBool(object, Helper::KEY_EXPORT_ALTO, defaults.exportAlto);
    settings.exportTsv = Helper::getBool(object, Helper::KEY_EXPORT_TSV, defaults.exportTsv);
    settings.skipExisting = Helper::getBool(object, Helper::KEY_SKIP_EXISTING, defaults.skipExisting);

    const QString profile = Helper::getString(object, Helper::KEY_PROFILE);
    settings.profileName = PDFOCRSettingsStorage::isValidName(profile) ? profile : QString();

    // The languages: all of them valid, or nothing stored (the source decides)
    const QJsonValue languagesValue = object.value(QLatin1String(Helper::KEY_LANGUAGES));
    if (languagesValue.isArray())
    {
        const QJsonArray array = languagesValue.toArray();
        bool isValid = !array.isEmpty() && array.size() <= PDFOCRConfiguration::MaximumLanguageCount;
        QStringList languages;
        for (qsizetype i = 0; isValid && i < array.size(); ++i)
        {
            const QJsonValue item = array.at(i);
            isValid = item.isString() && PDFOCRConfiguration::isValidLanguageIdentifier(item.toString()) && !languages.contains(item.toString());
            languages << item.toString();
        }
        if (isValid)
        {
            settings.languages = languages;
        }
    }

    const QJsonValue modelsValue = object.value(QLatin1String(Helper::KEY_MODELS));
    if (modelsValue.isString())
    {
        // An identifier the parser does not know is read as nothing stored
        const PDFOCRModelProfile profileValue = PDFOCRConfiguration::parseProfileIdentifier(modelsValue.toString());
        if (PDFOCRConfiguration::getProfileIdentifier(profileValue) == modelsValue.toString())
        {
            settings.modelProfile = profileValue;
        }
    }

    settings.existingText = Helper::getExistingText(Helper::getString(object, Helper::KEY_EXISTING_TEXT));
    settings.mixedPages = Helper::getMixedPages(Helper::getString(object, Helper::KEY_MIXED_PAGES));
    settings.allowPageErrors = Helper::getBool(object, Helper::KEY_ALLOW_PAGE_ERRORS, defaults.allowPageErrors);
    settings.allowReducedResolution = Helper::getBool(object, Helper::KEY_ALLOW_REDUCED_RESOLUTION, defaults.allowReducedResolution);
    return settings;
}

/// What the pass of the page counts reads of one file (plain data)
struct PDFOCRBatchCountOutput
{
    int pageCount = -1;
};

/// The sentences and small rules of the job that have no frame of their own
class PDFOCRBatchJobHelper
{
public:
    PDFOCRBatchJobHelper() = delete;

    /// The notes of a row, joined
    static QString join(const QString& first, const QString& second)
    {
        if (first.isEmpty())
        {
            return second;
        }
        return second.isEmpty() ? first : first + QStringLiteral(" · ") + second;
    }

    static QString getStalePlanText()
    {
        return PDFOCRBatchJob::tr("The plan does not match the files or the settings any more; it is made again.");
    }

    static QString getStoppedText()
    {
        return PDFOCRBatchJob::tr("Stopped");
    }

    /// "Kept: a_ocr.txt, a_ocr.pdf" - the names of the outputs that exist and were not replaced
    static QString getKeptText(const QStringList& files)
    {
        QStringList names;
        for (const QString& file : files)
        {
            names << QFileInfo(file).fileName();
        }
        return PDFOCRBatchJob::tr("Kept: %1").arg(names.join(QStringLiteral(", ")));
    }

    /// "PDF not written: <the sentence of the gate>"
    static QString getLeftOutText(bool isDocument, PDFOCRHeadlessGate gate)
    {
        return isDocument ? PDFOCRBatchJob::tr("PDF not written: %1").arg(PDFOCRHeadlessRun::getGateText(gate))
                          : PDFOCRBatchJob::tr("Exports not written: %1").arg(PDFOCRHeadlessRun::getGateText(gate));
    }

    /// The gates of the permissions are why a file is skipped; every other refusal of a check is a failure
    static bool isPermissionGate(PDFOCRHeadlessGate gate)
    {
        return gate == PDFOCRHeadlessGate::ModifyNotPermitted || gate == PDFOCRHeadlessGate::CertifiedNoChanges || gate == PDFOCRHeadlessGate::CopyNotPermitted;
    }

    /// The outputs of the file in work: the PDF (when it is written) and the exports - at most 1 + MAXIMUM_EXPORTS
    static QStringList getOutputs(const QString& documentFileName, const std::vector<std::pair<PDFOCRExportOptions::Format, QString>>& exports)
    {
        QStringList outputs;
        if (!documentFileName.isEmpty())
        {
            outputs << documentFileName;
        }
        for (const auto& item : exports)
        {
            outputs << item.second;
        }
        return outputs;
    }

    /// A record of the list before a run (the name and the known page count kept)
    static PDFOCRBatchFileRecord createWaitingRecord(const PDFOCRBatchFileRecord& record)
    {
        PDFOCRBatchFileRecord waiting;
        waiting.fileName = record.fileName;
        waiting.pageCount = record.pageCount;
        return waiting;
    }

    static bool isSameRecord(const PDFOCRBatchFileRecord& left, const PDFOCRBatchFileRecord& right)
    {
        return left.fileName == right.fileName && left.status == right.status && left.pageCount == right.pageCount && left.pagesToRecognize == right.pagesToRecognize &&
               left.recognizedPages == right.recognizedPages && left.failedPages == right.failedPages && left.words == right.words && left.reviewWords == right.reviewWords &&
               left.elapsedMilliseconds == right.elapsedMilliseconds && left.message == right.message && left.gate == right.gate && left.writtenFiles == right.writtenFiles &&
               left.removedLayerPages == right.removedLayerPages;
    }
};

PDFOCRBatchJob::PDFOCRBatchJob(PDFOCRRuntime* runtime, QObject* parent) :
    QObject(parent),
    m_runtime(runtime)
{
    // One runner per kind of work (children: a running work is canceled with them)
    m_folderRunner = new PDFOCRTaskRunner(this);
    m_planRunner = new PDFOCRTaskRunner(this);
    m_countRunner = new PDFOCRTaskRunner(this);
    m_openRunner = new PDFOCRTaskRunner(this);
    connect(m_folderRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRBatchJob::onFolderScanned);
    connect(m_planRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRBatchJob::onPlanFinished);
    connect(m_countRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRBatchJob::onCountFinished);
    connect(m_openRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRBatchJob::onOpenFinished);
}

PDFOCRBatchJob::~PDFOCRBatchJob()
{
    // CLOSING THE TAB: the run of the file is abandoned by its destructor (its job released, its works canceled, the
    // files it did not commit removed - no wait, no signal); the runners (children) cancel the scan, the plan, the
    // count and the read. Nothing is emitted.
    delete m_headless;
    m_headless = nullptr;

    if (m_hasLease)
    {
        m_hasLease = false;
        if (PDFOCRRuntime* runtime = m_runtime.data())
        {
            runtime->releaseRecognitionLease(this);
        }
    }
}

PDFOCRBatchAddResult PDFOCRBatchJob::addFiles(const QStringList& fileNames)
{
    PDFOCRBatchAddResult result;
    if (const QString refusal = getRequestRefusal(); !refusal.isEmpty())
    {
        result.outcome = PDFOCRPartOutcome::refused(refusal);
        return result;
    }

    // Bounded by the given names; a name costs one look-up of its key (getPathKeys asks the disk once per folder and
    // once per file, the files by several threads, and opens no file). In blocks: a full list asks for no further key.
    constexpr qsizetype KEY_BLOCK_SIZE = 2048;
    QHash<QString, QString> folderKeys;
    qsizetype next = 0;
    while (next < fileNames.size())
    {
        QStringList names;
        for (; next < fileNames.size() && names.size() < KEY_BLOCK_SIZE; ++next)
        {
            const QFileInfo info(fileNames[next]);
            if (info.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) != 0 || info.fileName().size() <= 4)
            {
                ++result.notPdf;
            }
            else if (m_files.size() >= size_t(MAXIMUM_FILES))
            {
                ++result.overLimit;
            }
            else
            {
                // A relative name is taken against the current folder
                names << QDir::cleanPath(info.absoluteFilePath());
            }
        }

        // The key decides what is the same file
        std::vector<QString> keys = PDFOCRBatchPlanner::getPathKeys(names, &folderKeys);
        for (size_t i = 0; i < keys.size(); ++i)
        {
            if (m_files.size() >= size_t(MAXIMUM_FILES))
            {
                ++result.overLimit;
                continue;
            }

            const QString& absolute = names[qsizetype(i)];
            QString key = std::move(keys[i]);
            if (key.isEmpty())
            {
                // No folder that exists: the file fails when it is read; its key is its name
                key = absolute.normalized(QString::NormalizationForm_C).toCaseFolded();
            }
            if (m_keys.contains(key))
            {
                ++result.duplicates;
                continue;
            }

            PDFOCRBatchFileRecord record;
            record.fileName = absolute;
            m_files.push_back(std::move(record));
            m_fileKeys.push_back(key);
            m_isCountTried.push_back(false);
            m_keys.insert(key);
            ++result.added;
        }
    }

    result.outcome = PDFOCRPartOutcome::done();
    if (result.added > 0)
    {
        takeListChange();

        // The last call
        Q_EMIT filesChanged();
    }
    return result;
}

PDFOCRPartOutcome PDFOCRBatchJob::requestFolder(const QString& folder, int depth)
{
    if (const QString refusal = getRequestRefusal(); !refusal.isEmpty())
    {
        return PDFOCRPartOutcome::refused(refusal);
    }

    // Off the thread; a new request cancels the one before (the runner: the newest wins), the end of the job too
    m_folderRunner->start([folder, depth](PDFOCRTaskControl* control) -> std::any { return PDFOCRBatchPlanner::scanFolder(folder, depth, control); });
    return PDFOCRPartOutcome::done();
}

void PDFOCRBatchJob::onFolderScanned(int generation)
{
    Q_UNUSED(generation);

    PDFOCRBatchFolderScan scan;
    if (const PDFOCRBatchFolderScan* result = m_folderRunner->getResultOf<PDFOCRBatchFolderScan>())
    {
        scan = *result;
    }
    else
    {
        const QString errorText = m_folderRunner->getErrorText();
        scan.outcome = PDFOCRPartOutcome::failed(errorText.isEmpty() ? PDFOCRBatchPlanner::tr("The folder cannot be read.") : errorText);
    }

    // The last call
    Q_EMIT folderScanned(scan);
}

PDFOCRPartOutcome PDFOCRBatchJob::removeFile(int index)
{
    if (const QString refusal = getRequestRefusal(); !refusal.isEmpty())
    {
        return PDFOCRPartOutcome::refused(refusal);
    }
    if (index < 0 || index >= getFileCount())
    {
        return PDFOCRPartOutcome::refused(tr("The file is not in the list."));
    }

    const size_t position = size_t(index);
    if (m_files[position].pageCount > 0)
    {
        m_knownPageCount -= m_files[position].pageCount;
    }
    m_keys.remove(m_fileKeys[position]);
    m_files.erase(m_files.begin() + index);
    m_fileKeys.erase(m_fileKeys.begin() + index);
    m_isCountTried.erase(m_isCountTried.begin() + index);
    takeListChange();

    // The last call
    Q_EMIT filesChanged();
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRBatchJob::clearFiles()
{
    if (const QString refusal = getRequestRefusal(); !refusal.isEmpty())
    {
        return PDFOCRPartOutcome::refused(refusal);
    }
    if (m_files.empty())
    {
        return PDFOCRPartOutcome::done();
    }

    m_files.clear();
    m_fileKeys.clear();
    m_isCountTried.clear();
    m_keys.clear();
    m_knownPageCount = 0;
    takeListChange();

    // The last call
    Q_EMIT filesChanged();
    return PDFOCRPartOutcome::done();
}

QString PDFOCRBatchJob::getRequestRefusal() const
{
    if (m_isAbandoned)
    {
        return PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown);
    }
    return m_isRunning ? getBlockText(PDFOCRBatchBlock::Running) : QString();
}

void PDFOCRBatchJob::takeListChange()
{
    ++m_listGeneration;

    // A plan of the old list is dropped (start refuses it too: its generation); the pass begins again at the start.
    // R13a-4: a read in flight is NOT abandoned (the reader cannot be canceled: a canceled read would parse on beside
    // the next one) - it ends, its count goes to its file by the key, and the pass goes on after it
    m_planRunner->cancel();
    m_countCursor = 0;
    startCountPass();
}

void PDFOCRBatchJob::startCountPass()
{
    if (m_isAbandoned || m_isRunning || m_countRunner->isRunning())
    {
        return;
    }

    // The cursor only moves forward between two changes of the list: linear in the files
    while (m_countCursor < m_files.size() && (m_files[m_countCursor].pageCount >= 0 || m_isCountTried[m_countCursor]))
    {
        ++m_countCursor;
    }
    if (m_countCursor >= m_files.size())
    {
        return;
    }

    m_countIndex = int(m_countCursor);
    m_countKey = m_fileKeys[m_countCursor];
    const QString fileName = m_files[m_countCursor].fileName;
    const std::function<void(const QString&)> observer = m_countReadObserver;
    m_countRunner->start([fileName, observer](PDFOCRTaskControl* control) -> std::any
    {
        PDFOCRBatchCountOutput output;
        if (!control->isOperationCanceled())
        {
            if (observer)
            {
                observer(fileName);
            }

            // The document dies here, in the worker: one document of the pass at a time
            output.pageCount = PDFOCRBatchPlanner::readDocument(fileName).pageCount;
        }
        return output;
    });
}

void PDFOCRBatchJob::onCountFinished(int generation)
{
    Q_UNUSED(generation);

    const int hint = m_countIndex;
    const QString key = m_countKey;
    m_countIndex = -1;
    m_countKey.clear();

    // The file of the read by its key (the list may have changed while it was read): the index of the start, the one
    // before it (a file above was removed), else a search - linear in the files, only after a change of the list during
    // the read. A removed file gets nothing.
    int index = -1;
    if (!key.isEmpty() && m_keys.contains(key))
    {
        for (const int candidate : { hint, hint - 1 })
        {
            if (candidate >= 0 && candidate < getFileCount() && m_fileKeys[size_t(candidate)] == key)
            {
                index = candidate;
                break;
            }
        }
        for (int i = 0; index < 0 && i < getFileCount(); ++i)
        {
            if (m_fileKeys[size_t(i)] == key)
            {
                index = i;
            }
        }
    }

    bool isChanged = false;
    if (index >= 0)
    {
        m_isCountTried[size_t(index)] = true;
        const PDFOCRBatchCountOutput* output = m_countRunner->getResultOf<PDFOCRBatchCountOutput>();
        PDFOCRBatchFileRecord& record = m_files[size_t(index)];
        if (output && output->pageCount >= 0 && record.pageCount < 0)
        {
            record.pageCount = output->pageCount;
            m_knownPageCount += output->pageCount;
            isChanged = true;
        }
    }

    startCountPass();
    if (isChanged)
    {
        // The last call
        Q_EMIT fileChanged(index);
    }
}

int PDFOCRBatchJob::getFileCount() const
{
    return int(m_files.size());
}

PDFOCRBatchFileRecord PDFOCRBatchJob::getFile(int index) const
{
    if (index < 0 || index >= getFileCount())
    {
        return PDFOCRBatchFileRecord();
    }
    return getLiveRecord(index);
}

PDFOCRBatchFileRecord PDFOCRBatchJob::getLiveRecord(int index) const
{
    PDFOCRBatchFileRecord record = m_files[size_t(index)];
    if (index == m_currentFile && m_headless && record.status == PDFOCRBatchFileStatus::Recognizing)
    {
        // "Recognizing (3/5)": the values the run of the file has now (polled, no signal per page)
        const PDFOCRHeadlessProgress progress = m_headless->getProgress();
        record.pagesToRecognize = progress.run.totalPages;
        record.failedPages = progress.run.failedPages;
        record.recognizedPages = qMax(0, progress.run.finishedPages - progress.run.failedPages);
        if (progress.phase == PDFOCRHeadlessProgress::Phase::Writing || progress.phase == PDFOCRHeadlessProgress::Phase::Saving)
        {
            record.status = PDFOCRBatchFileStatus::Writing;
        }
    }
    return record;
}

quint64 PDFOCRBatchJob::getListGeneration() const
{
    return m_listGeneration;
}

qint64 PDFOCRBatchJob::getKnownPageCount() const
{
    return m_knownPageCount;
}

PDFOCRPartOutcome PDFOCRBatchJob::requestPlan(const PDFOCRBatchSettings& settings, const PDFOCRConfiguration& source)
{
    if (const QString refusal = getRequestRefusal(); !refusal.isEmpty())
    {
        return PDFOCRPartOutcome::refused(refusal);
    }

    // The inputs of the newest request: a plan of other inputs is refused by start
    m_hasPlanRequest = true;
    m_planListGeneration = m_listGeneration;
    m_planSettings = settings;
    m_planConfiguration = settings.createConfiguration(source);

    PDFOCRBatchPlanner::PlanInput input;
    input.files.reserve(qsizetype(m_files.size()));
    for (const PDFOCRBatchFileRecord& record : m_files)
    {
        input.files << record.fileName;
    }
    input.plan.settings = settings;
    input.plan.configuration = m_planConfiguration;
    input.plan.listGeneration = m_listGeneration;

    // What this thread answers at once (the settings, the list, the engine and the models of the runtime); the disk
    // is asked by the work
    PDFOCRBatchBlock block = settings.getBlock();
    if (block == PDFOCRBatchBlock::None && m_files.empty())
    {
        block = PDFOCRBatchBlock::NoFiles;
    }
    if (block == PDFOCRBatchBlock::None && m_planConfiguration.languages.isEmpty())
    {
        block = PDFOCRBatchBlock::NoLanguage;
    }
    if (block == PDFOCRBatchBlock::None && !m_planConfiguration.validate().isEmpty())
    {
        block = PDFOCRBatchBlock::InvalidSettings;
    }

    std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(m_planConfiguration.engineId);
    QString unavailableReason;
    if (block == PDFOCRBatchBlock::None && (!factory || !factory->isAvailable(&unavailableReason)))
    {
        block = PDFOCRBatchBlock::EngineUnavailable;
    }

    const PDFOCRRuntime* runtime = m_runtime.data();
    if (block == PDFOCRBatchBlock::None && factory && factory->usesManagedModels() && runtime && runtime->isModelListReady())
    {
        input.plan.missingModels = runtime->getModelManager()->getMissingModels(m_planConfiguration.engineId, m_planConfiguration.languages, m_planConfiguration.profile);
        if (!input.plan.missingModels.isEmpty())
        {
            block = PDFOCRBatchBlock::MissingModels;
        }
    }
    input.plan.block = block;

    m_planRunner->start([input](PDFOCRTaskControl* control) -> std::any
    {
        std::optional<PDFOCRBatchPlan> plan = PDFOCRBatchPlanner::createPlan(input, control);
        return plan ? std::any(std::move(*plan)) : std::any();
    });
    return PDFOCRPartOutcome::done();
}

void PDFOCRBatchJob::onPlanFinished(int generation)
{
    Q_UNUSED(generation);

    PDFOCRBatchPlan plan;
    if (const PDFOCRBatchPlan* result = m_planRunner->getResultOf<PDFOCRBatchPlan>())
    {
        plan = *result;
    }
    else
    {
        plan.settings = m_planSettings;
        plan.configuration = m_planConfiguration;
        plan.listGeneration = m_planListGeneration;
        const QString errorText = m_planRunner->getErrorText();
        plan.outcome = PDFOCRPartOutcome::failed(errorText.isEmpty() ? tr("The outputs of the batch cannot be planned.") : errorText);
    }

    // A plan of an older list never reaches anybody (a change of the list cancels the work; this is the second guard)
    if (plan.listGeneration != m_listGeneration)
    {
        return;
    }

    // The last call
    Q_EMIT planReady(plan);
}

PDFOCRPartOutcome PDFOCRBatchJob::start(const PDFOCRBatchPlan& plan, PDFOCRBatchExisting existing)
{
    using Helper = PDFOCRBatchJobHelper;

    if (const QString refusal = getRequestRefusal(); !refusal.isEmpty())
    {
        return PDFOCRPartOutcome::refused(refusal);
    }

    PDFOCRRuntime* runtime = m_runtime.data();
    if (!runtime || runtime->isShutDown())
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    }

    // R13a-5: no batch starts while an import or a removal of models runs (the batch tab shows the sentence)
    const PDFOCRRuntimeRefusal modelWork = runtime->getRecognitionStartRefusal();
    if (modelWork != PDFOCRRuntimeRefusal::None)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(modelWork));
    }

    if (!plan.outcome.isDone())
    {
        return PDFOCRPartOutcome::refused(plan.outcome.reason.isEmpty() ? getBlockText(plan.block) : plan.outcome.reason);
    }

    // A STALE PLAN IS REFUSED: it must be the answer to the newest requestPlan (its settings and its configuration)
    // and of the list of now (its generation, a file of each row in its order). Linear in the files.
    bool isStale = !m_hasPlanRequest || plan.listGeneration != m_listGeneration || plan.listGeneration != m_planListGeneration || !(plan.settings == m_planSettings) ||
                   !(plan.configuration == m_planConfiguration) || plan.files.size() != m_files.size();
    for (size_t i = 0; !isStale && i < plan.files.size(); ++i)
    {
        isStale = plan.files[i].fileIndex != int(i);
    }
    if (isStale)
    {
        return PDFOCRPartOutcome::refused(Helper::getStalePlanText());
    }

    // The pass of the page counts pauses (the run reads the files itself): no new read of it starts while the batch runs
    // (startCountPass), a read in flight ends and gives its count to its file (R13a-4: never abandoned, so at most one
    // read of the pass beside the read of the run)

    m_runPlan = plan;
    m_existing = existing;
    m_summary = PDFOCRBatchSummary();
    m_finishedFiles = 0;
    m_currentFile = -1;
    m_isStopping = false;
    m_isRunning = true;
    m_runTimer.start();

    // ONE lease for the whole batch, also between two files: no model is managed under it. R13a-9: the lease emits
    // activeRecognitionCountChanged, whose slots are foreign code - this may be gone after it (the destructor then
    // releases the lease, m_hasLease is set first)
    m_hasLease = true;
    QPointer<PDFOCRBatchJob> self(this);
    runtime->acquireRecognitionLease(this);
    if (!self)
    {
        return PDFOCRPartOutcome::done();
    }
    if (m_isAbandoned)
    {
        // Given up by a slot of the lease: nothing runs and nothing will be emitted
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    // Every row waits again; only the rows that changed are told (linear in the files)
    std::vector<int> changedRows;
    for (size_t i = 0; i < m_files.size(); ++i)
    {
        PDFOCRBatchFileRecord waiting = Helper::createWaitingRecord(m_files[i]);
        if (!Helper::isSameRecord(waiting, m_files[i]))
        {
            m_files[i] = std::move(waiting);
            changedRows.push_back(int(i));
        }
    }

    queueNextFile();

    for (const int row : changedRows)
    {
        Q_EMIT fileChanged(row);
        if (!self || m_isAbandoned)
        {
            break;
        }
    }
    return PDFOCRPartOutcome::done();
}

void PDFOCRBatchJob::queueNextFile()
{
    if (!m_isNextQueued)
    {
        m_isNextQueued = true;
        QMetaObject::invokeMethod(this, &PDFOCRBatchJob::onNextFileQueued, Qt::QueuedConnection);
    }
}

void PDFOCRBatchJob::onNextFileQueued()
{
    m_isNextQueued = false;
    if (!m_isRunning)
    {
        return;
    }

    if (m_isStopping)
    {
        finishBatch(true);
        return;
    }

    const int next = m_currentFile + 1;
    if (next >= getFileCount())
    {
        finishBatch(false);
        return;
    }
    startFile(next);
}

void PDFOCRBatchJob::startFile(int index)
{
    using Helper = PDFOCRBatchJobHelper;

    m_currentFile = index;
    m_fileTimer.start();
    m_fileNotes.clear();
    m_fileGates.clear();

    const PDFOCRBatchPlanFile& planFile = m_runPlan.files[size_t(index)];
    m_fileDocumentName = planFile.documentFileName;
    m_fileExports = planFile.exportFileNames;

    // R13a-2: an output that is a link (a symbolic link, also a dangling one, or a junction - asked without following it)
    // fails the file in both modes before anything is read: it is neither written through nor "kept" as an existing
    // output (Qt sees a dangling junction as existing). The commit asks again right before the rename.
    for (const QString& output : PDFOCRBatchJobHelper::getOutputs(m_fileDocumentName, m_fileExports))
    {
        if (PDFFileRename::isLink(output))
        {
            queueNextFile();
            endFile(index, PDFOCRBatchFileStatus::Failed, PDFOCRBatchCommit::getLinkText(output));
            return;
        }
    }

    // EXISTING OUTPUTS, Keep: an output that exists NOW is never replaced - it is left out of the run (and the commit
    // keeps a file that appears later). A file whose outputs all exist is skipped without being opened.
    if (m_existing == PDFOCRBatchExisting::Keep)
    {
        QStringList kept;
        if (!m_fileDocumentName.isEmpty() && QFileInfo::exists(m_fileDocumentName))
        {
            kept << m_fileDocumentName;
            m_fileDocumentName.clear();
        }
        for (auto it = m_fileExports.begin(); it != m_fileExports.end();)
        {
            if (QFileInfo::exists(it->second))
            {
                kept << it->second;
                it = m_fileExports.erase(it);
            }
            else
            {
                ++it;
            }
        }

        if (!kept.isEmpty())
        {
            if (m_fileDocumentName.isEmpty() && m_fileExports.empty())
            {
                queueNextFile();
                endFile(index, PDFOCRBatchFileStatus::Skipped, getOutputsExistText());
                return;
            }
            m_fileNotes = Helper::getKeptText(kept);
        }
    }

    // R13a-3, ITEM 96 AGAIN AT THE START OF THE FILE: the plan compared the outputs with the inputs, but the file system
    // may have changed since (a folder of the outputs replaced by a link to the folder of the inputs). The key of every
    // output of this file is made again - one call per output, at most 1 + PDFOCRHeadlessRun::MAXIMUM_EXPORTS - and an
    // output that is an input of the batch now fails the file before anything is read; the commit asks again.
    for (const QString& output : PDFOCRBatchJobHelper::getOutputs(m_fileDocumentName, m_fileExports))
    {
        const QString key = getPathKey(output);
        if (!key.isEmpty() && m_keys.contains(key))
        {
            queueNextFile();
            endFile(index, PDFOCRBatchFileStatus::Failed, Helper::join(m_fileNotes, getBlockText(PDFOCRBatchBlock::OutputIsInput)));
            return;
        }
    }

    // The read off the thread: the whole document, as everywhere in the application; a password is never asked
    m_files[size_t(index)].status = PDFOCRBatchFileStatus::Opening;
    const QString fileName = m_files[size_t(index)].fileName;
    m_openRunner->start([fileName](PDFOCRTaskControl* control) -> std::any
    {
        if (control->isOperationCanceled())
        {
            return std::any();
        }
        return PDFOCRBatchPlanner::readDocument(fileName);
    });

    // The last call
    Q_EMIT fileChanged(index);
}

void PDFOCRBatchJob::onOpenFinished(int generation)
{
    Q_UNUSED(generation);
    if (!m_isRunning || m_currentFile < 0 || m_headless)
    {
        return;
    }

    const int index = m_currentFile;
    if (m_isStopping)
    {
        queueNextFile();
        endFile(index, PDFOCRBatchFileStatus::Stopped, PDFOCRBatchJobHelper::getStoppedText());
        return;
    }

    const PDFOCRBatchPlanner::ReadResult* read = m_openRunner->getResultOf<PDFOCRBatchPlanner::ReadResult>();
    if (!read || (!read->document && !read->needsPassword))
    {
        const QString errorText = read ? read->errorText : m_openRunner->getErrorText();
        queueNextFile();
        endFile(index, PDFOCRBatchFileStatus::Failed, errorText.isEmpty() ? PDFOCRBatchPlanner::tr("The file cannot be read.") : errorText);
        return;
    }

    if (read->needsPassword)
    {
        // A batch asks nothing (the user recognizes it in Recognize Text)
        queueNextFile();
        endFile(index, PDFOCRBatchFileStatus::Skipped, getPasswordNeededText());
        return;
    }

    // Moved out of the result of the runner: the document lives as long as the run of its file
    startRecognition(index, std::move(read->document), read->pageCount);
}

void PDFOCRBatchJob::startRecognition(int index, PDFDocumentPointer document, int pageCount)
{
    using Helper = PDFOCRBatchJobHelper;

    PDFOCRBatchFileRecord& record = m_files[size_t(index)];
    if (pageCount >= 0)
    {
        // R13a-15: the kept sum follows the count of the run - a file changed on disk since the count pass adds the
        // difference (an unknown count adds the whole)
        m_knownPageCount += pageCount - qMax(0, record.pageCount);
    }
    record.pageCount = pageCount;

    // The facts the gates read: the permissions the file gives without an owner password
    const PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), record.fileName);

    // THE GATES OF A FILE - each requested output is asked (no rule of the job's own): a document that forbids copying
    // gets its PDF and no export, a document that forbids changes its exports and no PDF; nothing left = Skipped
    if (!m_fileDocumentName.isEmpty())
    {
        const PDFOCRHeadlessGate gate = PDFOCRHeadlessRun::getTextLayerGate(facts);
        if (gate != PDFOCRHeadlessGate::None)
        {
            m_fileGates.push_back(gate);
            m_fileNotes = Helper::join(m_fileNotes, Helper::getLeftOutText(true, gate));
            m_fileDocumentName.clear();
        }
    }
    if (!m_fileExports.empty())
    {
        const PDFOCRHeadlessGate gate = PDFOCRHeadlessRun::getTextGate(facts);
        if (gate != PDFOCRHeadlessGate::None)
        {
            m_fileGates.push_back(gate);
            m_fileNotes = Helper::join(m_fileNotes, Helper::getLeftOutText(false, gate));
            m_fileExports.clear();
        }
    }
    if (m_fileDocumentName.isEmpty() && m_fileExports.empty())
    {
        const PDFOCRHeadlessGate gate = m_fileGates.empty() ? PDFOCRHeadlessGate::None : m_fileGates.front();
        record.gate = gate;
        queueNextFile();
        endFile(index, PDFOCRBatchFileStatus::Skipped, PDFOCRHeadlessRun::getGateText(gate));
        return;
    }

    PDFOCRRevisionSettings revisionSettings;
    revisionSettings.document = document;

    const PDFOCRBatchSettings& settings = m_runPlan.settings;
    const bool replace = m_existing == PDFOCRBatchExisting::Overwrite;
    PDFOCRHeadlessRequest request;
    request.environment = PDFOCRRevisionEnvironment::create(revisionSettings);
    request.facts = facts;
    request.configuration = m_runPlan.configuration;
    request.policy = settings.createPolicy();
    request.compression = settings.createCompression();
    request.allowPageErrors = settings.allowPageErrors;
    request.output = m_fileDocumentName.isEmpty() ? PDFOCRHeadlessRequest::Output::ExportsOnly : PDFOCRHeadlessRequest::Output::TextLayer;
    request.documentFileName = m_fileDocumentName;
    request.replaceExistingDocument = replace;
    request.inputPathKey = m_fileKeys[size_t(index)];
    for (const auto& [format, fileName] : m_fileExports)
    {
        PDFOCRHeadlessExport output;
        output.options.format = format;
        output.fileName = fileName;
        output.replaceExisting = replace;
        request.exports.push_back(std::move(output));
    }
    record.gate = m_fileGates.empty() ? PDFOCRHeadlessGate::None : m_fileGates.front();

    // The rest of the gates (the engine, the models, the targets) - never a question, never a download
    const PDFOCRHeadlessCheck check = PDFOCRHeadlessRun::check(request, m_runtime.data());
    if (!check.outcome.isDone())
    {
        record.gate = check.gate;
        queueNextFile();
        endFile(index, Helper::isPermissionGate(check.gate) ? PDFOCRBatchFileStatus::Skipped : PDFOCRBatchFileStatus::Failed, Helper::join(m_fileNotes, check.outcome.reason));
        return;
    }

    m_headless = new PDFOCRHeadlessRun(m_runtime.data(), this);
    connect(m_headless, &PDFOCRHeadlessRun::finished, this, &PDFOCRBatchJob::onFileFinished);
    QPointer<PDFOCRBatchJob> self(this);
    const PDFOCRPartOutcome started = m_headless->start(request);
    if (!self || m_isAbandoned)
    {
        // R13a-9: the start runs foreign code (the lease of the run), which may delete this object or give it up; the
        // run of the file was then given up too
        return;
    }
    if (!started.isDone())
    {
        // Nothing started, nothing emitted: deleted at once. R13a-15: a refused start did nothing to the file (a file of
        // 0 pages, every page with text - the planner's sentence) and is Skipped as onFileFinished maps Refused; a
        // failed one is Failed.
        delete m_headless;
        m_headless = nullptr;
        queueNextFile();
        endFile(index, started.status == PDFOCRPartStatus::Refused ? PDFOCRBatchFileStatus::Skipped : PDFOCRBatchFileStatus::Failed, Helper::join(m_fileNotes, started.reason));
        return;
    }

    record.status = PDFOCRBatchFileStatus::Recognizing;

    // The last call
    Q_EMIT fileChanged(index);
}

void PDFOCRBatchJob::onFileFinished(const PDFOCRHeadlessResult& result)
{
    using Helper = PDFOCRBatchJobHelper;

    if (!m_isRunning || sender() != m_headless || m_currentFile < 0)
    {
        return;
    }

    // The run of the file is the sender: it is deleted from the event loop, never under its own signal - and not by the
    // destructor of this job either, which a slot of fileChanged below may cause (it leaves the children of the job).
    // It has given up its state and its document already; its deletion is posted before the next file is read.
    disconnect(m_headless, nullptr, this, nullptr);
    m_headless->setParent(nullptr);
    m_headless->deleteLater();
    m_headless = nullptr;

    const int index = m_currentFile;
    PDFOCRBatchFileRecord& record = m_files[size_t(index)];
    record.pagesToRecognize = result.recognizedPages + result.failedPages;
    record.recognizedPages = result.recognizedPages;
    record.failedPages = result.failedPages;
    record.words = result.words;
    record.reviewWords = result.reviewWords;
    record.writtenFiles = result.writtenFiles;

    PDFOCRBatchFileStatus status = PDFOCRBatchFileStatus::Failed;
    QString message = m_fileNotes;
    switch (result.outcome.status)
    {
        case PDFOCRPartStatus::Done:
            status = PDFOCRBatchFileStatus::Done;
            if (!result.keptFiles.isEmpty())
            {
                message = Helper::join(message, Helper::getKeptText(result.keptFiles));
            }
            message = Helper::join(message, result.outcome.reason);

            // R13a-6: what the written copy lost (the certification, the declared standard, the signatures) - one
            // sentence each, at most three
            for (const QString& note : result.lossNotes)
            {
                message = Helper::join(message, note);
            }

            // The pages that are not searchable any more (R14a-3)
            record.removedLayerPages = result.removedLayerPages;
            message = Helper::join(message, PDFOCRHeadlessRun::getRemovedLayerText(result.removedLayerPages));
            break;

        case PDFOCRPartStatus::Canceled:
            // A stopped file writes nothing
            status = PDFOCRBatchFileStatus::Stopped;
            record.writtenFiles.clear();
            message = Helper::getStoppedText();
            break;

        case PDFOCRPartStatus::Refused:
            // Nothing was done (every page skipped, nothing the planner writes): the sentence says why
            status = PDFOCRBatchFileStatus::Skipped;
            message = Helper::join(message, result.outcome.reason);
            break;

        case PDFOCRPartStatus::Failed:
        case PDFOCRPartStatus::NotBuilt:
            status = PDFOCRBatchFileStatus::Failed;
            message = Helper::join(message, result.outcome.reason);
            break;
    }

    queueNextFile();
    endFile(index, status, message);
}

void PDFOCRBatchJob::endFile(int index, PDFOCRBatchFileStatus status, const QString& message)
{
    PDFOCRBatchFileRecord& record = m_files[size_t(index)];
    record.status = status;
    record.message = message;
    record.elapsedMilliseconds = m_fileTimer.isValid() ? m_fileTimer.elapsed() : -1;

    switch (status)
    {
        case PDFOCRBatchFileStatus::Done:
            ++m_summary.succeededFiles;
            ++m_finishedFiles;
            m_summary.pages += qMax(0, record.pageCount);
            m_summary.words += qMax<qint64>(0, record.words);
            m_summary.reviewWords += qMax<qint64>(0, record.reviewWords);
            break;

        case PDFOCRBatchFileStatus::Skipped:
            ++m_summary.skippedFiles;
            ++m_finishedFiles;
            break;

        case PDFOCRBatchFileStatus::Failed:
            ++m_summary.failedFiles;
            ++m_finishedFiles;
            break;

        case PDFOCRBatchFileStatus::Stopped:
            ++m_summary.stoppedFiles;
            break;

        case PDFOCRBatchFileStatus::Waiting:
        case PDFOCRBatchFileStatus::Opening:
        case PDFOCRBatchFileStatus::Recognizing:
        case PDFOCRBatchFileStatus::Writing:
            break;
    }

    // The last call
    Q_EMIT fileChanged(index);
}

void PDFOCRBatchJob::finishBatch(bool isCanceled)
{
    m_isRunning = false;
    m_isStopping = false;
    m_currentFile = -1;

    // The summary of the frame convert-ocr-batch-done; the files not started stay Waiting and count as stopped.
    // Linear in the files.
    PDFOCRBatchSummary summary = m_summary;
    summary.outcome = isCanceled ? PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, PDFOCRBatchJobHelper::getStoppedText() } : PDFOCRPartOutcome::done();
    summary.elapsedMilliseconds = m_runTimer.isValid() ? m_runTimer.elapsed() : 0;
    QString firstFile;
    for (const PDFOCRBatchFileRecord& record : m_files)
    {
        if (isCanceled && record.status == PDFOCRBatchFileStatus::Waiting)
        {
            ++summary.stoppedFiles;
        }
        for (const QString& written : record.writtenFiles)
        {
            if (summary.firstWrittenFile.isEmpty() && written.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
            {
                summary.firstWrittenFile = written;
            }
            if (firstFile.isEmpty())
            {
                firstFile = written;
            }
        }
    }
    if (summary.firstWrittenFile.isEmpty())
    {
        summary.firstWrittenFile = firstFile;
    }
    m_summary = PDFOCRBatchSummary();
    m_runPlan = PDFOCRBatchPlan();

    // R13a-9: the release emits activeRecognitionCountChanged, whose slots are foreign code - this may be gone after it
    QPointer<PDFOCRBatchJob> self(this);
    if (m_hasLease)
    {
        m_hasLease = false;
        if (PDFOCRRuntime* runtime = m_runtime.data())
        {
            runtime->releaseRecognitionLease(this);
        }
    }
    if (!self || m_isAbandoned)
    {
        return;
    }

    // The files whose page count is still unknown are counted again
    startCountPass();

    // The last call
    Q_EMIT finished(summary);
}

void PDFOCRBatchJob::stop()
{
    if (!m_isRunning || m_isStopping)
    {
        return;
    }
    m_isStopping = true;

    // The file in work is stopped (nothing of it is written; its finished comes from the event loop), a file being
    // read is given up, and the queued next file ends the batch
    if (m_headless)
    {
        m_headless->stop();
        return;
    }

    if (m_openRunner->isRunning() && m_currentFile >= 0)
    {
        m_openRunner->cancel();
        queueNextFile();
        endFile(m_currentFile, PDFOCRBatchFileStatus::Stopped, PDFOCRBatchJobHelper::getStoppedText());
        return;
    }

    queueNextFile();
}

void PDFOCRBatchJob::abandon()
{
    if (m_isAbandoned)
    {
        return;
    }

    // The job first: every slot and every queued call of this object finds it ended (also the queued next file)
    m_isAbandoned = true;
    m_isRunning = false;
    m_isStopping = false;
    m_currentFile = -1;
    m_runPlan = PDFOCRBatchPlan();

    // Also without a run: a folder, a plan, a count of the pages, a file being read (it has no run of its own yet)
    m_folderRunner->cancel();
    m_planRunner->cancel();
    m_countRunner->cancel();
    m_openRunner->cancel();

    QPointer<PDFOCRBatchJob> self(this);
    if (m_headless)
    {
        // Never deleted here: it may be the sender further up the stack. It is a child and goes with this object.
        disconnect(m_headless, nullptr, this, nullptr);
        m_headless->abandon();
        if (!self)
        {
            return;
        }
    }

    // The last statement: the slots of the lease are foreign code
    if (m_hasLease)
    {
        m_hasLease = false;
        if (PDFOCRRuntime* runtime = m_runtime.data())
        {
            runtime->releaseRecognitionLease(this);
        }
    }
}

bool PDFOCRBatchJob::isRunning() const
{
    return m_isRunning;
}

PDFOCRBatchProgress PDFOCRBatchJob::getProgress() const
{
    PDFOCRBatchProgress progress;
    progress.fileCount = getFileCount();
    if (!m_isRunning)
    {
        return progress;
    }

    progress.isRunning = true;
    progress.isStopping = m_isStopping;
    progress.finishedFiles = m_finishedFiles;
    progress.currentFile = m_currentFile;
    progress.elapsedMilliseconds = m_runTimer.isValid() ? m_runTimer.elapsed() : 0;
    if (m_headless)
    {
        progress.file = m_headless->getProgress();
    }
    return progress;
}

QString PDFOCRBatchJob::getOutputFileName(const QString& inputFileName, const PDFOCRBatchSettings& settings, const QString& extension)
{
    // The names of the path only: the disk is not asked. completeBaseName drops the last suffix alone
    // ("scan.2024.pdf" -> "scan.2024").
    const QFileInfo input(inputFileName);
    const QString directory = settings.folder == PDFOCRBatchSettings::Folder::Chosen ? settings.getOutputDirectory() : QDir::cleanPath(input.path());
    if (inputFileName.isEmpty() || directory.isEmpty() || extension.isEmpty() || input.fileName().isEmpty())
    {
        return QString();
    }

    // R13b-11: a derived name never carries the bidirectional controls of the input's name (ARABIC LETTER MARK U+061C, the
    // marks U+200E / U+200F, the embeddings and overrides U+202A - U+202E, the isolates U+2066 - U+2069) - they would
    // show the name of a new file reordered. Two outputs that then meet are the collision of the plan. Linear in the name.
    QString baseName = input.completeBaseName();
    baseName.removeIf([](QChar character)
    {
        const char16_t code = character.unicode();
        return code == 0x061C || code == 0x200E || code == 0x200F || (code >= 0x202A && code <= 0x202E) || (code >= 0x2066 && code <= 0x2069);
    });
    return QDir::cleanPath(directory + QLatin1Char('/') + baseName + settings.suffix + QLatin1Char('.') + extension);
}

QString PDFOCRBatchJob::getPathKey(const QString& fileName)
{
    if (fileName.isEmpty())
    {
        return QString();
    }

    // A path without a folder that exists has no key (no file can be written there)
    const QFileInfo info(fileName);
    if (info.fileName().isEmpty() || !QFileInfo(info.absolutePath()).isDir())
    {
        return QString();
    }

    // The canonical path resolves what the system resolves: a relative path, "." and "..", a symbolic link, a junction
    // and a short name of Windows (std::filesystem asks the system for the final path of the file - QFileInfo resolves
    // no junction there), also in the folders above. A file that does not exist yet has the canonical path of its
    // folder with its name (weakly_canonical). One Unicode form and ONE case for every system: two names that differ
    // only by case are one file here.
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(std::filesystem::path(info.absoluteFilePath().toStdU16String()), error);
    if (error || canonical.empty())
    {
        return QString();
    }

    const QString path = QDir::fromNativeSeparators(QString::fromStdU16String(canonical.u16string()));
    return QDir::cleanPath(path).normalized(QString::NormalizationForm_C).toCaseFolded();
}

QString PDFOCRBatchJob::getOutputsExistText()
{
    return tr("Outputs exist");
}

QString PDFOCRBatchJob::getPasswordNeededText()
{
    return tr("A password is needed - open the file and use Recognize Text");
}

QString PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock block)
{
    switch (block)
    {
        case PDFOCRBatchBlock::None:
            return QString();

        case PDFOCRBatchBlock::NoOutput:
            // Frame convert-ocr-batch-blocked
            return tr("Check Write the PDF with the text layer or at least one export.");

        case PDFOCRBatchBlock::InvalidSuffix:
            return tr("The suffix cannot be used in a file name, or it is empty while the PDF is written next to the original.");

        case PDFOCRBatchBlock::InvalidFolder:
            return tr("Choose the folder the outputs are written into.");

        case PDFOCRBatchBlock::NoLanguage:
            return tr("Choose at least one language of the recognition.");

        case PDFOCRBatchBlock::NoFiles:
            return tr("Add the files to recognize.");

        case PDFOCRBatchBlock::OutputIsInput:
            return tr("An output would be written over a file of the batch.");

        case PDFOCRBatchBlock::OutputsCollide:
            return tr("Two files of the batch would write the same output.");

        case PDFOCRBatchBlock::InvalidSettings:
            return tr("The settings of the recognition are not valid.");

        case PDFOCRBatchBlock::EngineUnavailable:
            return tr("The OCR engine is not available.");

        case PDFOCRBatchBlock::MissingModels:
            return tr("The language models of the recognition are not installed.");

        case PDFOCRBatchBlock::Running:
            return tr("The batch is running.");
    }

    return QString();
}

}   // namespace pdf

#include "moc_pdfocrbatchjob.cpp"
