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

#include "pdfocrprojectjob.h"
#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrproject.h"
#include "pdfocrprojectrules.h"
#include "pdfocrregionedits.h"
#include "pdfocrsettings.h"
#include "pdfocrtask.h"
#include "pdfpage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <any>
#include <cmath>
#include <iterator>
#include <optional>
#include <set>

namespace pdf
{

/// The file name of the project of the session (session data of the state)
struct PDFOCRProjectJobFileData
{
    QString fileName;
};

/// What the work of a save returns
struct PDFOCRProjectJobSaveResult
{
    bool isWritten = false;
    QString errorText;
};

/// What the work of an open returns
struct PDFOCRProjectJobOpenResult
{
    PDFOCRProjectMatch match;                       ///< outcome Done or Failed (the reason)
    std::shared_ptr<const PDFOCRProject> project;   ///< The validated project (Done only)
    std::map<PDFInteger, QByteArray> fingerprints;  ///< The fingerprints computed for the match
};

/// The work of the job: plain data only, nothing of the job or of the state
class PDFOCRProjectJobHelper
{
public:
    PDFOCRProjectJobHelper() = delete;

    struct SaveInput
    {
        std::shared_ptr<PDFOCRProject> project;
        PDFOCRRevisionEnvironmentPointer environment;
        QString fileName;
        std::vector<PDFInteger> missingFingerprints;    ///< Records of pages of the revision without a fingerprint
        bool needsDocumentFingerprint = false;
    };

    struct OpenInput
    {
        QString fileName;
        PDFOCRRevisionEnvironmentPointer environment;
        std::map<PDFInteger, QByteArray> knownFingerprints;     ///< What the page pass has delivered
        QByteArray documentFingerprint;                         ///< Of the held revision (empty = not known yet)
        PDFInteger pageCount = 0;
        QStringList availableEngines;                           ///< The load rule of the engine
    };

    static std::any save(const SaveInput& input, PDFOCRTaskControl* control);
    static std::any open(const OpenInput& input, PDFOCRTaskControl* control);

    // ------------------------------------------------------------------ the file before the old loader

    /// Reads and parses the file: its size, then checkJsonContainers, then the parser. \returns false with
    /// the refusal in \p reason (or, when canceled, with an empty one).
    static bool readRoot(const QString& fileName, const PDFOCRTaskControl* control, QJsonObject* root, qint64* fileSize, QString* reason);

    /// R12a-1: the objects and arrays of the raw bytes of the file ('{' and '[' outside of strings)
    /// within PDFOCRProjectRules::getJsonContainerBudget of its size - one pass, nothing allocated,
    /// BEFORE the parser builds its tree; \p reason gets the refusal
    static bool checkJsonContainers(const QByteArray& data, QString* reason);

    /// The whole JSON of a file of \p fileSize bytes: the bounds the old loader does not keep before
    /// it allocates (see pdfocrprojectjob.h), the units of all pages within
    /// PDFOCRProjectRules::getProjectUnitBudget (R12a-1); \p reason gets the refusal
    static bool checkJson(const QJsonObject& root, qint64 fileSize, const PDFOCRTaskControl* control, QString* reason);

    /// One page of the JSON (\p pageNumber from 1, for the reason); \p units gets its blocks, lines,
    /// words (both lists) and regions added
    static bool checkJsonPage(const QJsonObject& page, int pageNumber, qint64* units, QString* reason);

    /// The blocks of one page (the editable ones or the original recognition); \p units gets the
    /// blocks, lines and words added
    static bool checkJsonBlocks(const QJsonArray& blocks, int pageNumber, qint64* units, QString* reason);

    /// A value of the parameters of the provenance with the values in it: the nesting, the lists and the texts are
    /// bounded; \p depth is 0 for the object of the parameters
    static bool checkJsonParameter(const QJsonValue& value, int pageNumber, int depth, QString* reason);

    /// The texts and the numbers of a parameter with the values in it (its nesting is bounded by checkJsonParameter)
    static bool isValidParameter(const QVariant& value);

    /// A number the old loader converts to an integer: absent, not a number (the loader takes its
    /// default), or a magnitude of at most PDFOCRProjectRules::MaximumInteger
    static bool isConvertibleInteger(const QJsonValue& value);

    /// An identifier the old loader reads by QJsonValue::toInt (0 = made again)
    static bool isIdentifierInRange(const QJsonValue& value);

    // ------------------------------------------------------------------ the project after the old loader

    /// The checks of the parsed project, its dropped values, the configuration, the identifiers
    static bool checkProject(PDFOCRProject& project, const OpenInput& input, PDFOCRProjectMatch* match, const PDFOCRTaskControl* control, QString* reason);

    /// The checks of one record; regions refused by PDFOCRRegionEdits::checkRegionOfPage are dropped
    /// (\p droppedRegions counts them); a record whose words x redactions are above the budget loses
    /// the marks of the redactions (\p droppedRedactionMarks counts the records, R12c-2)
    static bool checkRecord(PDFOCRPageResult& record, const QRectF& cropBox, int* droppedRegions, int* droppedRedactionMarks, QString* reason);

    /// The crop box of a page of the document (invalid outside of it)
    static QRectF getCropBox(const PDFDocument* document, PDFInteger pageIndex);

    static bool isValidString(const QString& text) { return text.size() <= PDFOCRValidator::MaximumTextLength && PDFOCRValidator::isValidText(text); }
    static bool isValidStringList(const QStringList& texts);
    static bool isFinite(const std::optional<double>& value) { return !value || std::isfinite(*value); }
    static bool isGeometryValid(const PDFOCRQuad& quad);
    static bool isGeometryValid(const QRectF& rect);
    static bool isGeometryValid(const QLineF& line);
    static bool isFinite(const QTransform& transform);
    static bool isFinite(const PDFOCRConfidence& confidence);
    static bool areBlocksValid(const std::vector<PDFOCRBlock>& blocks);

    /// R12a-8: the rotations 0, 90, 180 or 270; the resolutions 0 - PDFOCRConfiguration::MaximumDpi;
    /// the user unit positive (R12c-2: the raw /UserUnit of the page, it reaches no size); the raster and the image
    /// of the engine empty or within PDFOCRProjectRules::MaximumRasterPixels; the deskew angle within
    /// PDFOCRProjectRules::MaximumDeskewAngle (the numbers are finite already)
    static bool isGeometryInRange(const PDFOCRPageResult& record);
    static bool isRightAngle(int rotation) { return rotation == 0 || rotation == 90 || rotation == 180 || rotation == 270; }
    static bool isRasterSizeInRange(const QSize& size);

    /// The largest identifier of the record (regions, blocks, lines, words, the original recognition)
    static int getLargestIdentifier(const PDFOCRPageResult& record);

    static QString getDamagedPageText(PDFInteger pageIndex, const QString& detail);
};

// -------------------------------------------------------------------------
// The work of a save
// -------------------------------------------------------------------------

std::any PDFOCRProjectJobHelper::save(const SaveInput& input, PDFOCRTaskControl* control)
{
    // Bounded: the records of the project without a fingerprint (pages of the revision), the pages of
    // the document for its fingerprint, one serialization
    PDFOCRProject& project = *input.project;
    const PDFDocument* document = input.environment ? input.environment->getDocument() : nullptr;
    control->setTotal(qint64(input.missingFingerprints.size()) + 1);
    for (const PDFInteger pageIndex : input.missingFingerprints)
    {
        if (control->isOperationCanceled() || !document)
        {
            return std::any();
        }
        project.pages[pageIndex].pageFingerprint = PDFOCRPagePreparer::computePageFingerprint(document, pageIndex, std::set<PDFObjectReference>(), control);
        control->addDone();
    }

    if (input.needsDocumentFingerprint && document)
    {
        project.document.fingerprint = PDFOCRPagePreparer::computeDocumentFingerprint(document, control);
    }
    if (control->isOperationCanceled())
    {
        return std::any();
    }

    // The old serializer writes through QSaveFile: beside the target, renamed at the end - a failed
    // write keeps the file which was there and leaves no half file. R12a-10: a save that is no
    // longer wanted (canceled, a new revision, the end of the job) leaves the old target as well,
    // up to the moment of the rename.
    PDFOCRProjectJobSaveResult result;
    result.isWritten = PDFOCRProjectSerializer::save(project, input.fileName, control, &result.errorText);
    control->addDone();
    return result;
}

// -------------------------------------------------------------------------
// The work of an open
// -------------------------------------------------------------------------

bool PDFOCRProjectJobHelper::readRoot(const QString& fileName, const PDFOCRTaskControl* control, QJsonObject* root, qint64* fileSize, QString* reason)
{
    // The size is checked before anything is read
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        *reason = PDFOCRProjectJob::tr("The file %1 cannot be opened: %2").arg(QFileInfo(fileName).fileName(), file.errorString());
        return false;
    }
    if (file.size() > PDFOCRValidator::MaximumProjectFileSize)
    {
        *reason = PDFOCRProjectJob::tr("The file is too large for an OCR project (%1 MB, at most %2 MB).")
                      .arg(file.size() / (1024 * 1024))
                      .arg(PDFOCRValidator::MaximumProjectFileSize / (1024 * 1024));
        return false;
    }

    QByteArray data = file.readAll();
    file.close();
    if (control && control->isOperationCanceled())
    {
        return false;
    }

    // R12a-1: the tree the parser would build is bounded by the size of the file before it is built
    *fileSize = data.size();
    if (!checkJsonContainers(data, reason))
    {
        return false;
    }

    // The parser of Qt refuses a nesting deeper than its limit (1024)
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (document.isNull() || !document.isObject())
    {
        *reason = PDFOCRProjectJob::tr("The file is not an OCR project: %1").arg(document.isNull() ? parseError.errorString() : PDFOCRProjectJob::tr("no object"));
        return false;
    }
    *root = document.object();
    return true;
}

std::any PDFOCRProjectJobHelper::open(const OpenInput& input, PDFOCRTaskControl* control)
{
    PDFOCRProjectJobOpenResult result;
    result.match.fileName = input.fileName;

    auto fail = [&result](const QString& reason) -> std::any
    {
        result.match.outcome = PDFOCRPartOutcome::failed(reason);
        return result;
    };

    QJsonObject root;
    qint64 fileSize = 0;
    QString reason;
    if (!readRoot(input.fileName, control, &root, &fileSize, &reason))
    {
        return control->isOperationCanceled() ? std::any() : fail(reason);
    }

    if (!checkJson(root, fileSize, control, &reason))
    {
        return control->isOperationCanceled() ? std::any() : fail(reason);
    }

    // The old loader: the identifier, the version, the pages, the regions, the words and the length of a word
    std::shared_ptr<PDFOCRProject> project = std::make_shared<PDFOCRProject>();
    if (!PDFOCRProjectSerializer::projectFromJson(root, *project, &reason))
    {
        return fail(reason);
    }
    root = QJsonObject();
    if (control->isOperationCanceled())
    {
        return std::any();
    }

    if (!checkProject(*project, input, &result.match, control, &reason))
    {
        return control->isOperationCanceled() ? std::any() : fail(reason);
    }

    // The match: the fingerprints the page pass has not delivered yet are computed here (bounded by
    // the pages of the project within the document)
    const PDFDocument* pdfDocument = input.environment ? input.environment->getDocument() : nullptr;
    std::map<PDFInteger, QByteArray> fingerprints = input.knownFingerprints;
    for (const auto& item : project->pages)
    {
        const PDFInteger pageIndex = item.first;
        if (pageIndex < 0 || pageIndex >= input.pageCount || fingerprints.count(pageIndex) > 0 || !pdfDocument)
        {
            continue;
        }
        if (control->isOperationCanceled())
        {
            return std::any();
        }
        const QByteArray fingerprint = PDFOCRPagePreparer::computePageFingerprint(pdfDocument, pageIndex, std::set<PDFObjectReference>(), control);
        if (control->isOperationCanceled())
        {
            return std::any();
        }
        fingerprints[pageIndex] = fingerprint;
        result.fingerprints[pageIndex] = fingerprint;
        control->addDone();
    }

    PDFOCRDocumentIdentity identity;
    identity.fingerprint = input.documentFingerprint;
    identity.pageCount = input.pageCount;
    const PDFOCRProjectSerializer::MatchResult match = PDFOCRProjectSerializer::match(*project, identity, [&fingerprints](PDFInteger pageIndex)
    {
        auto it = fingerprints.find(pageIndex);
        return it != fingerprints.end() ? it->second : QByteArray();
    });

    result.match.outcome = PDFOCRPartOutcome::done();
    result.match.isSameDocument = match.documentMatches;
    result.match.matchingPages = match.matchingPages;
    result.match.changedPages = match.changedPages;

    // R12c-8: the results of removed pages are told apart from the pages the document does not have
    const std::set<PDFInteger> parkedPages(result.match.parkedPages.cbegin(), result.match.parkedPages.cend());
    for (const PDFInteger pageIndex : match.missingPages)
    {
        if (parkedPages.count(pageIndex) == 0)
        {
            result.match.missingPages.push_back(pageIndex);
        }
    }
    result.match.savedTime = project->modified;
    result.project = std::move(project);
    return result;
}

bool PDFOCRProjectJobHelper::isConvertibleInteger(const QJsonValue& value)
{
    // The old loader converts by PDFInteger(value.toDouble()): undefined above the range of the type
    return !value.isDouble() || std::abs(value.toDouble()) <= double(PDFOCRProjectRules::MaximumInteger);
}

bool PDFOCRProjectJobHelper::isIdentifierInRange(const QJsonValue& value)
{
    return value.toInt() <= PDFOCRProjectRules::MaximumIdentifier;
}

bool PDFOCRProjectJobHelper::checkJsonContainers(const QByteArray& data, QString* reason)
{
    // One pass over the bytes, bounded by the size of the file (at most MaximumProjectFileSize). A
    // byte of a multi-byte UTF-8 character is never '"' or '\\', so the strings are found exactly; a
    // file that is not valid JSON is refused by the parser afterwards. The scalars are not counted:
    // the owner's decision of 2026-12-20 (PDFOCRProjectRules, the bounds of the whole file)
    const qint64 budget = PDFOCRProjectRules::getJsonContainerBudget(data.size());
    qint64 containers = 0;
    bool isInString = false;
    bool isEscaped = false;
    for (const char character : data)
    {
        if (isInString)
        {
            if (isEscaped)
            {
                isEscaped = false;
            }
            else if (character == '\\')
            {
                isEscaped = true;
            }
            else if (character == '"')
            {
                isInString = false;
            }
            continue;
        }

        if (character == '"')
        {
            isInString = true;
            continue;
        }
        if ((character == '{' || character == '[') && ++containers > budget)
        {
            *reason = PDFOCRProjectJob::tr("The file holds more objects and lists than an OCR project of its size can hold.");
            return false;
        }
    }
    return true;
}

bool PDFOCRProjectJobHelper::checkJson(const QJsonObject& root, qint64 fileSize, const PDFOCRTaskControl* control, QString* reason)
{
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(PDFOCRProject::FORMAT_IDENTIFIER))
    {
        *reason = PDFOCRProjectJob::tr("The file is not an OCR project.");
        return false;
    }

    const int version = root.value(QStringLiteral("version")).toInt();
    if (version < 1 || version > PDFOCRProject::FORMAT_VERSION)
    {
        *reason = PDFOCRProjectJob::tr("The version %1 of the OCR project is not supported.").arg(version);
        return false;
    }

    if (!isConvertibleInteger(root.value(QStringLiteral("document")).toObject().value(QStringLiteral("pageCount"))))
    {
        *reason = PDFOCRProjectJob::tr("The page count of the project is out of range.");
        return false;
    }

    // The selected pages and the page settings: at most one per page of a project
    const QJsonArray selectedPages = root.value(QStringLiteral("selectedPages")).toArray();
    const QJsonObject pageOverrides = root.value(QStringLiteral("pageOverrides")).toObject();
    if (selectedPages.size() > PDFOCRValidator::MaximumPages || pageOverrides.size() > PDFOCRValidator::MaximumPages)
    {
        *reason = PDFOCRProjectJob::tr("The project has more than %1 selected pages or page settings.").arg(PDFOCRValidator::MaximumPages);
        return false;
    }
    for (const QJsonValue& value : selectedPages)
    {
        if (!isConvertibleInteger(value))
        {
            *reason = PDFOCRProjectJob::tr("A selected page of the project is out of range.");
            return false;
        }
    }

    const QJsonArray pages = root.value(QStringLiteral("pages")).toArray();
    if (pages.size() > PDFOCRValidator::MaximumPages)
    {
        *reason = PDFOCRProjectJob::tr("The project has %1 pages, at most %2 pages are allowed.").arg(pages.size()).arg(PDFOCRValidator::MaximumPages);
        return false;
    }

    // R12a-1: the units of all pages together, within the budget of the size of the file
    const qint64 unitBudget = PDFOCRProjectRules::getProjectUnitBudget(fileSize);
    qint64 units = 0;
    int pageNumber = 0;
    for (const QJsonValue& value : pages)
    {
        ++pageNumber;
        if (control->isOperationCanceled() || !checkJsonPage(value.toObject(), pageNumber, &units, reason))
        {
            return false;
        }
        if (units > unitBudget)
        {
            *reason = PDFOCRProjectJob::tr("The project holds more blocks, lines, words and regions than an OCR project of its size can hold.");
            return false;
        }
    }
    return true;
}

bool PDFOCRProjectJobHelper::checkJsonPage(const QJsonObject& page, int pageNumber, qint64* units, QString* reason)
{
    if (!isConvertibleInteger(page.value(QStringLiteral("pageIndex"))) || !isConvertibleInteger(page.value(QStringLiteral("elapsedMilliseconds"))))
    {
        *reason = PDFOCRProjectJob::tr("Record %1 of the project has a number out of range.").arg(pageNumber);
        return false;
    }

    const int nextId = page.value(QStringLiteral("nextId")).toInt(1);
    if (nextId < 1 || nextId > PDFOCRProjectRules::MaximumIdentifier)
    {
        *reason = PDFOCRProjectJob::tr("Record %1 of the project has an identifier out of range.").arg(pageNumber);
        return false;
    }

    // The regions: the old loader bounds their count, their identifiers are made again
    const QJsonArray regions = page.value(QStringLiteral("regions")).toArray();
    if (regions.size() > PDFOCRValidator::MaximumRegionsPerPage)
    {
        *reason = PDFOCRProjectJob::tr("Record %1 of the project has %2 regions, at most %3 are allowed.").arg(pageNumber).arg(regions.size()).arg(PDFOCRValidator::MaximumRegionsPerPage);
        return false;
    }
    *units += regions.size();
    for (const QJsonValue& region : regions)
    {
        if (!isIdentifierInRange(region.toObject().value(QStringLiteral("id"))))
        {
            *reason = PDFOCRProjectJob::tr("Record %1 of the project has an identifier out of range.").arg(pageNumber);
            return false;
        }
    }

    if (!checkJsonBlocks(page.value(QStringLiteral("blocks")).toArray(), pageNumber, units, reason) ||
        !checkJsonBlocks(page.value(QStringLiteral("originalBlocks")).toArray(), pageNumber, units, reason))
    {
        return false;
    }

    // The lists of the analysis, of the geometry and of the provenance
    const QJsonObject analysis = page.value(QStringLiteral("analysis")).toObject();
    const QJsonObject geometry = page.value(QStringLiteral("geometry")).toObject();
    const QJsonObject provenance = page.value(QStringLiteral("provenance")).toObject();
    const bool areRectanglesBounded = analysis.value(QStringLiteral("annotationRectangles")).toArray().size() <= PDFOCRProjectRules::MaximumAnalysisRectangles &&
                                      analysis.value(QStringLiteral("redactionRectangles")).toArray().size() <= PDFOCRProjectRules::MaximumAnalysisRectangles &&
                                      analysis.value(QStringLiteral("textRectangles")).toArray().size() <= PDFOCRProjectRules::MaximumAnalysisRectangles;
    const bool areListsBounded = analysis.value(QStringLiteral("notes")).toArray().size() <= PDFOCRProjectRules::MaximumListEntries &&
                                 analysis.value(QStringLiteral("ambiguityReasons")).toArray().size() <= PDFOCRProjectRules::MaximumListEntries &&
                                 geometry.value(QStringLiteral("pipeline")).toArray().size() <= PDFOCRProjectRules::MaximumListEntries &&
                                 provenance.value(QStringLiteral("modelIds")).toArray().size() <= PDFOCRProjectRules::MaximumListEntries;
    if (!areRectanglesBounded || !areListsBounded)
    {
        *reason = PDFOCRProjectJob::tr("Record %1 of the project has a list longer than allowed.").arg(pageNumber);
        return false;
    }

    // The parameters of the provenance: the configuration of the recognition
    return checkJsonParameter(provenance.value(QStringLiteral("parameters")).toObject(), pageNumber, 0, reason);
}

bool PDFOCRProjectJobHelper::checkJsonParameter(const QJsonValue& value, int pageNumber, int depth, QString* reason)
{
    const bool isContainer = value.isObject() || value.isArray();
    if ((isContainer && depth > PDFOCRProjectRules::MaximumParameterDepth) || (value.isString() && value.toString().size() > PDFOCRValidator::MaximumTextLength))
    {
        *reason = PDFOCRProjectJob::tr("Record %1 of the project has an invalid parameter.").arg(pageNumber);
        return false;
    }

    const QJsonObject object = value.toObject();
    const QJsonArray array = value.toArray();
    if (object.size() > PDFOCRProjectRules::MaximumListEntries || array.size() > PDFOCRConfiguration::MaximumUserEntryCount)
    {
        *reason = PDFOCRProjectJob::tr("Record %1 of the project has a list longer than allowed.").arg(pageNumber);
        return false;
    }
    for (auto it = object.begin(); it != object.end(); ++it)
    {
        if (it.key().size() > PDFOCRValidator::MaximumTextLength)
        {
            *reason = PDFOCRProjectJob::tr("Record %1 of the project has an invalid parameter.").arg(pageNumber);
            return false;
        }
        if (!checkJsonParameter(it.value(), pageNumber, depth + 1, reason))
        {
            return false;
        }
    }
    for (const QJsonValue& item : array)
    {
        if (!checkJsonParameter(item, pageNumber, depth + 1, reason))
        {
            return false;
        }
    }
    return true;
}

bool PDFOCRProjectJobHelper::checkJsonBlocks(const QJsonArray& blocks, int pageNumber, qint64* units, QString* reason)
{
    // Every loop is bounded before it runs: the blocks, then the lines, the words and the
    // predecessors counted over the page
    if (blocks.size() > PDFOCRProjectRules::MaximumBlocksPerPage)
    {
        *reason = PDFOCRProjectJob::tr("Record %1 of the project has more than %2 blocks.").arg(pageNumber).arg(PDFOCRProjectRules::MaximumBlocksPerPage);
        return false;
    }

    qint64 lineCount = 0;
    qint64 wordCount = 0;
    qint64 predecessorCount = 0;
    for (const QJsonValue& blockValue : blocks)
    {
        const QJsonObject block = blockValue.toObject();
        const QJsonArray lines = block.value(QStringLiteral("lines")).toArray();
        lineCount += lines.size();
        if (lineCount > PDFOCRProjectRules::MaximumLinesPerPage)
        {
            *reason = PDFOCRProjectJob::tr("Record %1 of the project has more than %2 lines.").arg(pageNumber).arg(PDFOCRProjectRules::MaximumLinesPerPage);
            return false;
        }
        if (!isIdentifierInRange(block.value(QStringLiteral("id"))))
        {
            *reason = PDFOCRProjectJob::tr("Record %1 of the project has an identifier out of range.").arg(pageNumber);
            return false;
        }

        for (const QJsonValue& lineValue : lines)
        {
            const QJsonObject line = lineValue.toObject();
            const QJsonArray words = line.value(QStringLiteral("words")).toArray();
            wordCount += words.size();
            if (wordCount > PDFOCRValidator::MaximumWordsPerPage)
            {
                *reason = PDFOCRProjectJob::tr("Record %1 of the project has more than %2 words.").arg(pageNumber).arg(PDFOCRValidator::MaximumWordsPerPage);
                return false;
            }
            if (!isIdentifierInRange(line.value(QStringLiteral("id"))))
            {
                *reason = PDFOCRProjectJob::tr("Record %1 of the project has an identifier out of range.").arg(pageNumber);
                return false;
            }

            for (const QJsonValue& wordValue : words)
            {
                const QJsonObject word = wordValue.toObject();
                predecessorCount += word.value(QStringLiteral("predecessors")).toArray().size();
                if (predecessorCount > PDFOCRProjectRules::MaximumPredecessorsPerPage)
                {
                    *reason = PDFOCRProjectJob::tr("Record %1 of the project has more than %2 predecessors of its words.").arg(pageNumber).arg(PDFOCRProjectRules::MaximumPredecessorsPerPage);
                    return false;
                }
                if (!isIdentifierInRange(word.value(QStringLiteral("id"))))
                {
                    *reason = PDFOCRProjectJob::tr("Record %1 of the project has an identifier out of range.").arg(pageNumber);
                    return false;
                }
            }
        }
    }
    *units += blocks.size() + lineCount + wordCount;
    return true;
}

// -------------------------------------------------------------------------
// The project after the old loader
// -------------------------------------------------------------------------

bool PDFOCRProjectJobHelper::isValidStringList(const QStringList& texts)
{
    return std::all_of(texts.cbegin(), texts.cend(), &PDFOCRProjectJobHelper::isValidString);
}

bool PDFOCRProjectJobHelper::isGeometryValid(const PDFOCRQuad& quad)
{
    // The limit of the coordinates of PDFOCRValidator (a word is checked by it)
    const PDFOCRValidator::Limits limits;
    return std::all_of(quad.points.cbegin(), quad.points.cend(), [&limits](const QPointF& point)
    {
        return std::isfinite(point.x()) && std::isfinite(point.y()) && std::abs(point.x()) <= limits.coordinateLimit && std::abs(point.y()) <= limits.coordinateLimit;
    });
}

bool PDFOCRProjectJobHelper::isGeometryValid(const QRectF& rect)
{
    return isGeometryValid(PDFOCRQuad::fromRect(rect));
}

bool PDFOCRProjectJobHelper::isGeometryValid(const QLineF& line)
{
    PDFOCRQuad quad;
    quad.points = { line.p1(), line.p2(), line.p2(), line.p1() };
    return isGeometryValid(quad);
}

bool PDFOCRProjectJobHelper::isFinite(const QTransform& transform)
{
    const qreal values[] = { transform.m11(), transform.m12(), transform.m13(), transform.m21(), transform.m22(), transform.m23(), transform.m31(), transform.m32(), transform.m33() };
    return std::all_of(std::cbegin(values), std::cend(values), [](qreal value) { return std::isfinite(value); });
}

bool PDFOCRProjectJobHelper::isFinite(const PDFOCRConfidence& confidence)
{
    return isFinite(confidence.normalized) && isFinite(confidence.raw) && std::isfinite(confidence.rawMinimum) && std::isfinite(confidence.rawMaximum);
}

bool PDFOCRProjectJobHelper::areBlocksValid(const std::vector<PDFOCRBlock>& blocks)
{
    // Bounded by the blocks, lines and words of one page (checkJsonBlocks)
    for (const PDFOCRBlock& block : blocks)
    {
        if (!isGeometryValid(block.quad))
        {
            return false;
        }
        for (const PDFOCRLine& line : block.lines)
        {
            if (!isGeometryValid(line.quad) || !isGeometryValid(line.baseline) || !isFinite(line.confidence))
            {
                return false;
            }
            for (const PDFOCRWord& word : line.words)
            {
                // The text of a word is bounded by the old loader; its validity and the other strings here
                if (!PDFOCRValidator::isValidText(word.text) || !isValidString(word.originalText) || !isValidString(word.language) ||
                    !isFinite(word.confidence) || !isGeometryValid(word.quad))
                {
                    return false;
                }
            }
        }
    }
    return true;
}

bool PDFOCRProjectJobHelper::isRasterSizeInRange(const QSize& size)
{
    // A record without a raster keeps the empty size of QSize (-1 x -1)
    if (size == QSize())
    {
        return true;
    }
    return size.width() >= 0 && size.height() >= 0 && qint64(size.width()) * qint64(size.height()) <= PDFOCRProjectRules::MaximumRasterPixels;
}

bool PDFOCRProjectJobHelper::isGeometryInRange(const PDFOCRPageResult& record)
{
    const PDFOCRPageGeometry& geometry = record.geometry;
    // R12c-2: the user unit is what the preparer writes (the raw /UserUnit of the page, ISO 32000-2
    // Table 31: a positive number): positive (finite: checkRecord). A loaded user unit reaches no size
    // and no allocation - it is read here and written back by a save; the raster, the canvas and the
    // exports take the user unit of the page of the document (PDFOCRPagePreparer::getRasterSize,
    // PDFOCRRunPlanner::getLimitedDpi, PDFOCRStructuredExporter::getPageTransform)
    const auto isDpiInRange = [](double dpi) { return dpi >= 0.0 && dpi <= PDFOCRConfiguration::MaximumDpi; };
    bool isInRange = isRightAngle(geometry.rotation) && isDpiInRange(geometry.dpi) && isDpiInRange(geometry.requestedDpi) &&
                     geometry.userUnit > 0.0 && isRasterSizeInRange(geometry.rasterSize) && isRasterSizeInRange(geometry.engineImageSize);
    if (record.orientation)
    {
        isInRange = isInRange && isRightAngle(record.orientation->rotation) && std::abs(record.orientation->deskewAngle) <= PDFOCRProjectRules::MaximumDeskewAngle;
    }
    return isInRange;
}

int PDFOCRProjectJobHelper::getLargestIdentifier(const PDFOCRPageResult& record)
{
    int largest = 0;
    for (const PDFOCRRegion& region : record.regions)
    {
        largest = qMax(largest, region.id);
    }
    for (const std::vector<PDFOCRBlock>* blocks : { &record.blocks, &record.originalBlocks })
    {
        for (const PDFOCRBlock& block : *blocks)
        {
            largest = qMax(largest, block.id);
            for (const PDFOCRLine& line : block.lines)
            {
                largest = qMax(largest, line.id);
                for (const PDFOCRWord& word : line.words)
                {
                    largest = qMax(largest, word.id);
                }
            }
        }
    }
    return largest;
}

QString PDFOCRProjectJobHelper::getDamagedPageText(PDFInteger pageIndex, const QString& detail)
{
    return PDFOCRProjectJob::tr("The record of page %1 in the project is damaged: %2").arg(pageIndex + 1).arg(detail);
}

QRectF PDFOCRProjectJobHelper::getCropBox(const PDFDocument* document, PDFInteger pageIndex)
{
    // The canonical page space of the regions (as PDFOCRRegionEdits)
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return QRectF();
    }
    const PDFPage* page = catalog->getPage(size_t(pageIndex));
    return page ? page->getCropBox().normalized() : QRectF();
}

bool PDFOCRProjectJobHelper::isValidParameter(const QVariant& value)
{
    switch (value.typeId())
    {
        case QMetaType::QString:
            return isValidString(value.toString());

        case QMetaType::Double:
            return std::isfinite(value.toDouble());

        case QMetaType::QVariantList:
        {
            const QVariantList list = value.toList();
            return std::all_of(list.cbegin(), list.cend(), [](const QVariant& item) { return isValidParameter(item); });
        }

        case QMetaType::QVariantMap:
        {
            const QVariantMap map = value.toMap();
            for (auto it = map.cbegin(); it != map.cend(); ++it)
            {
                if (!isValidString(it.key()) || !isValidParameter(it.value()))
                {
                    return false;
                }
            }
            return true;
        }

        default:
            return true;
    }
}

bool PDFOCRProjectJobHelper::checkRecord(PDFOCRPageResult& record, const QRectF& cropBox, int* droppedRegions, int* droppedRedactionMarks, QString* reason)
{
    const PDFInteger pageIndex = record.pageIndex;

    // The strings of the record
    const bool areStringsValid = isValidString(record.pageLabel) && isValidString(record.skipReason) && isValidString(record.error.message) &&
                                 isValidString(record.error.step) && isValidString(record.error.detail) && isValidString(record.analysis.ownLayerId) &&
                                 isValidStringList(record.analysis.notes) && isValidStringList(record.analysis.ambiguityReasons) &&
                                 isValidStringList(record.geometry.pipeline) && isValidString(record.provenance.engineId) &&
                                 isValidString(record.provenance.engineVersion) && isValidString(record.provenance.modelSetHash) &&
                                 isValidStringList(record.provenance.modelIds) && (!record.orientation || isValidString(record.orientation->script));
    const bool areParametersValid = isValidParameter(record.provenance.parameters);
    bool areRegionNamesValid = true;
    for (const PDFOCRRegion& region : record.regions)
    {
        areRegionNamesValid = areRegionNamesValid && isValidString(region.name);
    }
    if (!areStringsValid || !areParametersValid || !areRegionNamesValid)
    {
        *reason = getDamagedPageText(pageIndex, PDFOCRProjectJob::tr("a text is too long or not valid"));
        return false;
    }

    // The numbers: finite, the geometry within the limit of the coordinates of the validator
    const PDFOCRPageGeometry& geometry = record.geometry;
    bool areNumbersValid = isGeometryValid(geometry.mediaBox) && isGeometryValid(geometry.cropBox) && std::isfinite(geometry.userUnit) &&
                           std::isfinite(geometry.dpi) && std::isfinite(geometry.requestedDpi) && isFinite(geometry.pageToRaster) &&
                           isFinite(geometry.rasterToEngine) && areBlocksValid(record.blocks) && areBlocksValid(record.originalBlocks);
    if (record.orientation)
    {
        areNumbersValid = areNumbersValid && isFinite(record.orientation->confidence) && std::isfinite(record.orientation->deskewAngle) &&
                          isFinite(record.orientation->deskewConfidence);
    }
    for (const std::vector<QRectF>* rectangles : { &record.analysis.annotationRectangles, &record.analysis.redactionRectangles, &record.analysis.textRectangles })
    {
        areNumbersValid = areNumbersValid && std::all_of(rectangles->cbegin(), rectangles->cend(), [](const QRectF& rect) { return isGeometryValid(rect); });
    }
    if (!areNumbersValid)
    {
        *reason = getDamagedPageText(pageIndex, PDFOCRProjectJob::tr("a number or a geometry is not valid"));
        return false;
    }

    // R12a-8: the numbers of the geometry and of the orientation within the ranges of the preparer
    // (they reach the details of a page row, the raster of the canvas and the configuration of a rerun)
    if (!isGeometryInRange(record))
    {
        *reason = getDamagedPageText(pageIndex, PDFOCRProjectJob::tr("a number of the geometry or of the orientation is out of its range"));
        return false;
    }

    // The regions: refused ones are dropped (the user's old projects stay readable), accepted ones
    // are clipped to the page; an order out of its range is 0 (after the last one). A block of a
    // dropped region is a block of the whole page.
    std::set<int> droppedIds;
    std::vector<PDFOCRRegion> regions;
    regions.reserve(record.regions.size());
    for (PDFOCRRegion region : record.regions)
    {
        if (region.order < 0 || region.order > PDFOCRRegionEdits::MaximumRegionOrder)
        {
            region.order = 0;
        }

        QRectF clipped;
        if (cropBox.isValid() && PDFOCRRegionEdits::checkRegionOfPage(region, cropBox, &clipped).isDone())
        {
            region.rect = clipped;
            regions.push_back(std::move(region));
        }
        else
        {
            droppedIds.insert(region.id);
            ++*droppedRegions;
        }
    }
    record.regions = std::move(regions);

    // C-12: the load marks every word of the record against every excluded rectangle (the excluded
    // regions and the redactions of the analysis, PDFOCRPagePreparer::updateExcludedRegionFlags in
    // the GUI thread): a record above the budget of that work keeps none of its regions (dropped
    // and counted). R12c-2: a record whose redactions alone are above it is not refused - its marks
    // of the words under the redactions are dropped (the redaction rectangles of its analysis) and
    // the record is counted (\p droppedRedactionMarks). A write never depends on them: the apply
    // gives every written result the analysis of its page in the held revision and the writer
    // marks the words again (PDFOCRApplyProcessor::createPlan, PDFOCRTextLayerWriter).
    const qint64 wordCount = qint64(record.getWords().size());
    const qint64 excludedCount = qint64(std::count_if(record.regions.cbegin(), record.regions.cend(), [](const PDFOCRRegion& region) { return region.type == PDFOCRRegionType::Exclude; }));
    qint64 redactionCount = qint64(record.analysis.redactionRectangles.size());
    if (wordCount * redactionCount > PDFOCRProjectRules::MaximumExcludedRegionChecks)
    {
        record.analysis.redactionRectangles.clear();
        redactionCount = 0;
        ++*droppedRedactionMarks;
    }
    if (wordCount * (excludedCount + redactionCount) > PDFOCRProjectRules::MaximumExcludedRegionChecks)
    {
        for (const PDFOCRRegion& region : record.regions)
        {
            droppedIds.insert(region.id);
        }
        *droppedRegions += int(record.regions.size());
        record.regions.clear();
    }

    if (!droppedIds.empty())
    {
        for (std::vector<PDFOCRBlock>* blocks : { &record.blocks, &record.originalBlocks })
        {
            for (PDFOCRBlock& block : *blocks)
            {
                if (droppedIds.count(block.regionId) > 0)
                {
                    block.regionId = -1;
                }
            }
        }
    }

    // The rules of the data model (finite geometry of the words, the texts, a block of a region of
    // the record, the counts)
    const QStringList errors = PDFOCRValidator::validate(record);
    if (!errors.isEmpty())
    {
        *reason = getDamagedPageText(pageIndex, errors.front());
        return false;
    }

    // The next free identifier made again above every identifier of the record (also of the original
    // recognition); the generation clamped to its range and kept (R12a-12: the ids are kept, see the header)
    record.nextId = getLargestIdentifier(record) + 1;
    record.generation = qBound(0, record.generation, PDFOCRProjectRules::MaximumIdentifier);
    return true;
}

bool PDFOCRProjectJobHelper::checkProject(PDFOCRProject& project, const OpenInput& input, PDFOCRProjectMatch* match, const PDFOCRTaskControl* control, QString* reason)
{
    const PDFDocument* document = input.environment ? input.environment->getDocument() : nullptr;

    // Nothing of a file name stored in the project is used
    project.document.fileName.clear();

    // R12c-8: the results of removed pages - a save writes a parked record at an index past the pages of
    // its document (PDFOCRProjectJob::save), so a record at or past the page count of the file is one.
    // They touch no page of the document: their indices are moved past the pages of the held revision
    // (all by the same distance, so they stay distinct), where every load parks them; their page
    // exceptions move with them (J-1). Linear in the records and the page settings.
    const PDFInteger savedPageCount = project.document.pageCount;
    if (savedPageCount > 0)
    {
        const PDFInteger distance = qMax(savedPageCount, input.pageCount) - savedPageCount;
        std::map<PDFInteger, PDFOCRPageResult> pages;
        for (auto& [pageIndex, record] : project.pages)
        {
            const bool isParked = pageIndex >= savedPageCount && record.hasResult();
            const PDFInteger newIndex = isParked ? pageIndex + distance : pageIndex;
            if (isParked)
            {
                match->parkedPages.push_back(newIndex);
                if (int(match->parkedPageLabels.size()) < PDFOCRProjectMatch::MaximumParkedPageLabels)
                {
                    match->parkedPageLabels << (isValidString(record.pageLabel) ? record.pageLabel : QString());
                }
            }
            record.pageIndex = newIndex;
            pages.emplace(newIndex, std::move(record));
        }
        project.pages = std::move(pages);

        std::map<PDFInteger, PDFOCRPageOverride> overrides;
        for (auto& [pageIndex, pageOverride] : project.pageOverrides)
        {
            const PDFInteger newIndex = pageIndex >= savedPageCount && project.pages.count(pageIndex + distance) > 0 ? pageIndex + distance : pageIndex;
            overrides.emplace(newIndex, std::move(pageOverride));
        }
        project.pageOverrides = std::move(overrides);
    }
    const std::set<PDFInteger> parkedPages(match->parkedPages.cbegin(), match->parkedPages.cend());

    // The records (bounded by PDFOCRValidator::MaximumPages of the old loader)
    for (auto& item : project.pages)
    {
        if (control->isOperationCanceled())
        {
            return false;
        }

        PDFOCRPageResult& record = item.second;
        const QRectF cropBox = item.first < input.pageCount ? getCropBox(document, item.first) : record.geometry.cropBox.normalized();
        if (!checkRecord(record, cropBox, &match->droppedRegions, &match->droppedRedactionMarks, reason))
        {
            return false;
        }
    }

    // The page settings: of a page of the document, by the rule of PDFOCRRegionEdits; J-1: of a result of a
    // removed page, by the crop box of its record (it is parked with the record)
    for (auto it = project.pageOverrides.begin(); it != project.pageOverrides.end();)
    {
        const PDFInteger pageIndex = it->first;
        const bool isOfDocument = pageIndex >= 0 && pageIndex < input.pageCount;
        const bool isOfParkedRecord = !isOfDocument && parkedPages.count(pageIndex) > 0;
        const QRectF cropBox = isOfDocument ? getCropBox(document, pageIndex) : (isOfParkedRecord ? project.pages.at(pageIndex).geometry.cropBox.normalized() : QRectF());
        const bool isKept = (isOfDocument || isOfParkedRecord) && PDFOCRRegionEdits::checkPageOverride(it->second, cropBox).isDone();
        if (isKept)
        {
            ++it;
        }
        else
        {
            ++match->droppedPageSettings;
            it = project.pageOverrides.erase(it);
        }
    }

    // The selected pages: of the document, once each
    std::set<PDFInteger> selectedPages;
    for (const PDFInteger pageIndex : project.selectedPages)
    {
        if (pageIndex >= 0 && pageIndex < input.pageCount)
        {
            selectedPages.insert(pageIndex);
        }
    }
    project.selectedPages.assign(selectedPages.cbegin(), selectedPages.cend());

    // The configuration: the load rules of the settings first (an engine that is not installed is
    // replaced), then the validation; a configuration it refuses refuses the file
    PDFOCRSettingsContext context;
    context.availableEngines = input.availableEngines;
    PDFOCRLoadedConfiguration loaded;
    loaded.configuration = project.configuration;
    PDFOCRSettings::applyLoadRules(&loaded, context);
    QStringList errors = loaded.configuration.validate();
    const std::optional<PDFOCRQuad>& perspective = loaded.configuration.preprocessing.perspective;
    if (perspective && !isGeometryValid(*perspective))
    {
        errors << PDFOCRProjectJob::tr("The perspective correction is not valid.");
    }

    // J-3 (REZ): corners in the settings of the project apply to every page without corners of its own
    // (PDFOCRPageOverride::apply; no tool writes them): valid for every page of the document by the rule of the
    // corners of a page (on the page, the corrected image bounded - PDFOCRRegionEdits::validatePerspectiveOfPage),
    // else the preparer would make an image of any size. Linear in the pages of the document.
    for (PDFInteger pageIndex = 0; perspective && errors.isEmpty() && pageIndex < input.pageCount; ++pageIndex)
    {
        if (control->isOperationCanceled())
        {
            return false;
        }
        const PDFOCRPartOutcome check = PDFOCRRegionEdits::validatePerspectiveOfPage(*perspective, getCropBox(document, pageIndex));
        if (!check.isDone())
        {
            errors << check.reason;
        }
    }
    if (!errors.isEmpty())
    {
        *reason = PDFOCRProjectJob::tr("The settings of the project are not valid: %1").arg(errors.front());
        return false;
    }
    match->projectEngineId = project.configuration.engineId;
    match->isEngineReplaced = loaded.isEngineReplaced;
    project.configuration = loaded.configuration;
    return true;
}

// -------------------------------------------------------------------------
// PDFOCRProjectJob
// -------------------------------------------------------------------------

PDFOCRProjectJob::PDFOCRProjectJob(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state)
{
    m_runner = new PDFOCRTaskRunner(this);
    connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRProjectJob::onWorkFinished);
    if (state)
    {
        connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRProjectJob::onRevisionChanged);
    }

    m_saveReport.outcome = PDFOCRPartOutcome::refused(tr("No project has been saved yet."));
}

PDFOCRProjectJob::~PDFOCRProjectJob()
{
    // The runner (a child) cancels its work (a save not committed yet leaves the old file). R12a-10:
    // the token of a running save is ended when the state still lives (QPointer); no signal.
    if (m_request == Request::Save)
    {
        if (PDFOCRDocumentState* state = m_state.data())
        {
            state->endWorkSave(m_saveToken, false);
        }
    }
}

PDFOCRPartOutcome PDFOCRProjectJob::save(const QString& fileName)
{
    PDFOCRDocumentState* state = m_state.data();
    const PDFOCRPartOutcome guard = PDFOCRProjectRules::getSaveGuard(state);
    if (!guard.isDone())
    {
        return guard;
    }
    if (isRunning())
    {
        return PDFOCRPartOutcome::refused(PDFOCRProjectRules::getBusyText());
    }

    const QString target = getFileNameWithExtension(fileName);
    if (target.isEmpty())
    {
        return PDFOCRPartOutcome::refused(tr("No file was chosen for the project."));
    }

    // The copy of what the project holds, made in this call together with the token of the save
    // (records changed later stay unsaved). C-10: a parked record (a parking index of the session)
    // is written at an index past the pages of the document with its own fingerprint - the format
    // holds it as a page the document does not have, and a load of all pages parks it again and
    // places it by its content (PDFOCRDocumentState::setProjectResults), so endWorkSave saving it is
    // true. Linear in the records (at most MaximumParkedResults of them parked).
    const PDFOCRSession* session = state->getSession();
    const std::set<PDFInteger>& checkedPages = state->getCheckedPages();
    std::shared_ptr<PDFOCRProject> project = std::make_shared<PDFOCRProject>(session->createProject(std::vector<PDFInteger>(checkedPages.cbegin(), checkedPages.cend())));
    PDFInteger pastIndex = state->getPageCount();
    std::vector<PDFOCRPageResult> parkedRecords;
    for (auto it = project->pages.begin(); it != project->pages.end();)
    {
        if (it->first >= 0)
        {
            ++it;
            continue;
        }
        // A result of the state (also one marked outdated: Stale)
        if (PDFOCRDocumentState::isParkingIndex(it->first) && (it->second.hasResult() || it->second.state == PDFOCRPageState::Stale))
        {
            parkedRecords.push_back(std::move(it->second));
        }
        it = project->pages.erase(it);
    }

    // J-1: the page exception of a parked record is written with it (at its index past the document - the format
    // of the page settings is not changed); an exception of no record at a negative index is not written
    std::map<PDFInteger, PDFOCRPageOverride> pageOverrides;
    for (auto& [pageIndex, pageOverride] : project->pageOverrides)
    {
        if (pageIndex >= 0)
        {
            pageOverrides.emplace(pageIndex, std::move(pageOverride));
        }
    }
    for (PDFOCRPageResult& record : parkedRecords)
    {
        const PDFInteger parkingIndex = record.pageIndex;
        record.pageIndex = pastIndex++;
        if (const std::optional<PDFOCRPageOverride> pageOverride = session->getPageOverride(parkingIndex))
        {
            pageOverrides.emplace(record.pageIndex, *pageOverride);
        }
        project->pages[record.pageIndex] = std::move(record);
    }
    project->pageOverrides = std::move(pageOverrides);

    const PDFOCRDocumentFacts& facts = state->getFacts();
    project->document.fileName = QFileInfo(facts.fileName).fileName();
    project->document.fingerprint = state->getDocumentFingerprint();
    project->document.pageCount = state->getPageCount();
    project->document.isEncrypted = facts.isEncrypted;

    // A record of a page of the revision without a fingerprint gets the fingerprint of its page
    // (delivered, or computed by the work); a record of another content keeps its own. Linear in the
    // records; the corrected pages linear in their words (once per save).
    PDFOCRProjectJobHelper::SaveInput input;
    PDFOCRProjectSaveReport report;
    report.fileName = target;
    for (auto& [pageIndex, record] : project->pages)
    {
        if (record.hasResult())
        {
            ++report.pages;
            report.correctedPages += session->hasManualCorrections(pageIndex) ? 1 : 0;
        }
        if (record.pageFingerprint.isEmpty() && pageIndex < state->getPageCount() && state->getResultMatch(pageIndex) == PDFOCRDocumentState::ResultMatch::Matching)
        {
            record.pageFingerprint = state->getPageFingerprint(pageIndex);
            if (record.pageFingerprint.isEmpty())
            {
                input.missingFingerprints.push_back(pageIndex);
            }
        }
    }

    input.project = std::move(project);
    input.environment = state->getEnvironment();
    input.fileName = target;
    input.needsDocumentFingerprint = state->getDocumentFingerprint().isEmpty();

    m_request = Request::Save;
    m_requestRevision = state->getRevision();
    m_saveToken = state->beginWorkSave();
    m_runningReport = report;
    m_runner->start([input](PDFOCRTaskControl* control) { return PDFOCRProjectJobHelper::save(input, control); });
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRProjectJob::open(const QString& fileName)
{
    PDFOCRDocumentState* state = m_state.data();
    const PDFOCRPartOutcome guard = PDFOCRProjectRules::getOpenGuard(state);
    if (!guard.isDone())
    {
        return guard;
    }
    if (isRunning())
    {
        return PDFOCRPartOutcome::refused(PDFOCRProjectRules::getBusyText());
    }
    if (fileName.isEmpty())
    {
        return PDFOCRPartOutcome::refused(tr("No file was chosen for the project."));
    }

    // A new open replaces an unanswered match
    dropMatch();

    PDFOCRProjectJobHelper::OpenInput input;
    input.fileName = fileName;
    input.environment = state->getEnvironment();
    input.knownFingerprints = state->getPageFingerprints();
    input.documentFingerprint = state->getDocumentFingerprint();
    input.pageCount = state->getPageCount();
    input.availableEngines = PDFOCRSettingsContext::create(QString(), nullptr).availableEngines;

    m_request = Request::Open;
    m_requestRevision = state->getRevision();
    m_openFileName = fileName;
    m_runner->start([input](PDFOCRTaskControl* control) { return PDFOCRProjectJobHelper::open(input, control); });
    return PDFOCRPartOutcome::done();
}

PDFOCRProjectDocumentName PDFOCRProjectJob::readDocumentName(const QString& projectFileName)
{
    PDFOCRProjectDocumentName result;
    QJsonObject root;
    qint64 fileSize = 0;
    QString reason;
    if (!PDFOCRProjectJobHelper::readRoot(projectFileName, nullptr, &root, &fileSize, &reason))
    {
        result.outcome = PDFOCRPartOutcome::failed(reason);
        return result;
    }
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(PDFOCRProject::FORMAT_IDENTIFIER))
    {
        result.outcome = PDFOCRPartOutcome::failed(tr("The file is not an OCR project."));
        return result;
    }

    // Only the name: a folder (also a drive or a share) written into the file by somebody else is never visited. The
    // name is shown to the user, so a name, which no file has, is none.
    result.outcome = PDFOCRPartOutcome::done();
    const QString path = QDir::fromNativeSeparators(PDFOCRDocumentIdentity::fromJson(root.value(QStringLiteral("document")).toObject()).fileName);
    const QString name = path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
#ifdef Q_OS_WIN
    const bool hasDriveOrStream = name.contains(QLatin1Char(':'));
#else
    const bool hasDriveOrStream = false;
#endif
    const bool isName = !hasDriveOrStream && name.size() <= MAXIMUM_DOCUMENT_NAME_LENGTH && std::all_of(name.cbegin(), name.cend(), [](QChar character) { return character.isPrint(); });
    if (isName && name != QLatin1String(".") && name != QLatin1String(".."))
    {
        result.fileName = name;
    }
    return result;
}

PDFOCRPartOutcome PDFOCRProjectJob::load(PDFOCRProjectLoadChoice choice)
{
    PDFOCRDocumentState* state = m_state.data();
    const PDFOCRPartOutcome guard = PDFOCRProjectRules::getOpenGuard(state);
    if (!guard.isDone())
    {
        return guard;
    }
    if (isRunning())
    {
        return PDFOCRPartOutcome::refused(PDFOCRProjectRules::getBusyText());
    }
    if (!m_hasMatch || !m_project)
    {
        return PDFOCRPartOutcome::refused(tr("No opened project waits to be loaded."));
    }
    if (!state->isCurrentRevision(m_match.revision))
    {
        dropMatch();
        return PDFOCRPartOutcome::refused(PDFOCRDocumentState::getStalePlanText());
    }

    // The pages of the choice (the matching pages and the records without a result, or all)
    const std::shared_ptr<const PDFOCRProject> project = m_project;
    std::vector<PDFInteger> pages;
    if (choice == PDFOCRProjectLoadChoice::MatchingPagesOnly)
    {
        // R12c-8: the results of removed pages too - they touch no page of the document and stay parked
        pages = m_match.matchingPages;
        pages.insert(pages.end(), m_match.parkedPages.cbegin(), m_match.parkedPages.cend());
        for (const auto& [pageIndex, record] : project->pages)
        {
            if (!record.hasResult() && pageIndex < state->getPageCount())
            {
                pages.push_back(pageIndex);
            }
        }
        std::sort(pages.begin(), pages.end());
    }
    else
    {
        for (const auto& item : project->pages)
        {
            pages.push_back(item.first);
        }
    }

    // ONE call: the state takes the work of the file (it marks the pages of another content and
    // parks the pages the document does not have). The slots of its signals may delete this job
    // (the guard); they never delete the state.
    const quint64 revision = state->getRevision();
    const QString fileName = m_match.fileName;
    const std::map<PDFInteger, QByteArray> fingerprints = std::move(m_computedFingerprints);
    m_computedFingerprints.clear();
    m_hasMatch = false;
    m_project.reset();
    QPointer<PDFOCRProjectJob> guardThis(this);
    const PDFOCRRevisionChange change = state->setProjectResults(*project, pages);
    if (change.revision == 0)
    {
        return PDFOCRPartOutcome::refused(PDFOCRProjectRules::getBusyText());
    }
    state->getSessionData<PDFOCRProjectJobFileData>().fileName = fileName;

    // The fingerprints the open has computed are the page pass's values: the loaded results are
    // decided at once
    for (const auto& [pageIndex, fingerprint] : fingerprints)
    {
        if (!guardThis || !m_state)
        {
            return PDFOCRPartOutcome::done();
        }
        if (state->getPageFingerprint(pageIndex).isEmpty() && !fingerprint.isEmpty())
        {
            state->setPageFingerprint(revision, pageIndex, fingerprint);
        }
    }

    // The checked pages of the file (a file without them keeps the checked pages of now)
    if (guardThis && m_state && !project->selectedPages.empty())
    {
        state->setCheckedPages(std::set<PDFInteger>(project->selectedPages.cbegin(), project->selectedPages.cend()));
    }
    if (!guardThis)
    {
        return PDFOCRPartOutcome::done();
    }

    Q_EMIT loaded(PDFOCRPartOutcome::done());
    return PDFOCRPartOutcome::done();
}

void PDFOCRProjectJob::cancel()
{
    dropMatch();
    cancelRequest(tr("The request was canceled."));
}

bool PDFOCRProjectJob::isRunning() const
{
    return m_request != Request::None;
}

bool PDFOCRProjectJob::hasMatch() const
{
    return m_hasMatch;
}

PDFOCRProjectMatch PDFOCRProjectJob::getMatch() const
{
    return m_match;
}

QString PDFOCRProjectJob::getProjectFileName() const
{
    PDFOCRDocumentState* state = m_state.data();
    return state ? state->getSessionData<PDFOCRProjectJobFileData>().fileName : QString();
}

PDFOCRProjectSaveReport PDFOCRProjectJob::getSaveReport() const
{
    return m_saveReport;
}

void PDFOCRProjectJob::onWorkFinished(int generation)
{
    if (generation != m_runner->getGeneration() || m_request == Request::None)
    {
        return;
    }

    PDFOCRDocumentState* state = m_state.data();
    const Request request = m_request;
    m_request = Request::None;

    if (request == Request::Save)
    {
        const PDFOCRProjectJobSaveResult* result = m_runner->getResultOf<PDFOCRProjectJobSaveResult>();
        const bool isWritten = result && result->isWritten;

        // The one rule of the unsaved work: what did not change since the start is saved now
        if (state)
        {
            state->endWorkSave(m_saveToken, isWritten);
            if (isWritten)
            {
                state->getSessionData<PDFOCRProjectJobFileData>().fileName = m_runningReport.fileName;
            }
        }

        m_saveReport = m_runningReport;
        if (isWritten)
        {
            m_saveReport.outcome = PDFOCRPartOutcome::done();
        }
        else
        {
            const QString errorText = result ? result->errorText : m_runner->getErrorText();
            m_saveReport.outcome = PDFOCRPartOutcome::failed(errorText.isEmpty() ? tr("The project could not be written.") : errorText);
        }
        Q_EMIT saved(m_saveReport.outcome);
        return;
    }

    // The open: a match of the held revision, or the reason why the file cannot be loaded
    const PDFOCRProjectJobOpenResult* result = m_runner->getResultOf<PDFOCRProjectJobOpenResult>();
    if (result)
    {
        m_match = result->match;
    }
    else
    {
        m_match = PDFOCRProjectMatch();
        m_match.fileName = m_openFileName;
        m_match.outcome = PDFOCRPartOutcome::failed(m_runner->getErrorText().isEmpty() ? tr("The project could not be read.") : m_runner->getErrorText());
    }
    m_match.revision = m_requestRevision;
    m_hasMatch = result && m_match.outcome.isDone() && result->project && state && state->isCurrentRevision(m_requestRevision);
    if (m_hasMatch)
    {
        m_project = result->project;
        m_computedFingerprints = result->fingerprints;
    }
    Q_EMIT opened();
}

void PDFOCRProjectJob::onRevisionChanged()
{
    dropMatch();
    cancelRequest(PDFOCRDocumentState::getStalePlanText());
}

void PDFOCRProjectJob::cancelRequest(const QString& reason)
{
    const Request request = m_request;
    if (request == Request::None)
    {
        return;
    }

    m_request = Request::None;
    m_runner->cancel();
    const PDFOCRPartOutcome outcome{ PDFOCRPartStatus::Canceled, reason };
    if (request == Request::Save)
    {
        // Nothing is saved (the work may still finish its file: its result goes nowhere)
        if (PDFOCRDocumentState* state = m_state.data())
        {
            state->endWorkSave(m_saveToken, false);
        }
        m_saveReport = m_runningReport;
        m_saveReport.outcome = outcome;
        Q_EMIT saved(outcome);
        return;
    }

    m_match = PDFOCRProjectMatch();
    m_match.fileName = m_openFileName;
    m_match.revision = m_requestRevision;
    m_match.outcome = outcome;
    Q_EMIT opened();
}

void PDFOCRProjectJob::dropMatch()
{
    m_hasMatch = false;
    m_project.reset();
    m_computedFingerprints.clear();
}

// The names of the files (stage O4, K11)

bool PDFOCRProjectJob::hasProjectExtension(const QString& fileName)
{
    const QString toolSuffix = QStringLiteral(".") + QLatin1String(PDFOCRProject::TOOL_FILE_EXTENSION);
    const QString oldSuffix = QStringLiteral(".") + QLatin1String(PDFOCRProject::FILE_EXTENSION);
    return fileName.endsWith(toolSuffix, Qt::CaseInsensitive) || fileName.endsWith(oldSuffix, Qt::CaseInsensitive);
}

QString PDFOCRProjectJob::getFileNameWithExtension(const QString& fileName)
{
    if (fileName.isEmpty() || hasProjectExtension(fileName))
    {
        return fileName;
    }
    return fileName + QStringLiteral(".") + QLatin1String(PDFOCRProject::TOOL_FILE_EXTENSION);
}

QString PDFOCRProjectJob::getSaveFileFilter()
{
    return tr("OCR project (*.%1)").arg(QLatin1String(PDFOCRProject::TOOL_FILE_EXTENSION));
}

QString PDFOCRProjectJob::getOpenFileFilter()
{
    return tr("OCR projects (*.%1 *.%2)").arg(QLatin1String(PDFOCRProject::TOOL_FILE_EXTENSION), QLatin1String(PDFOCRProject::FILE_EXTENSION));
}

}   // namespace pdf

#include "moc_pdfocrprojectjob.cpp"
