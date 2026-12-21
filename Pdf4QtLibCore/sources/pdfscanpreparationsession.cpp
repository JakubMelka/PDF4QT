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

#include "pdfscanpreparationsession.h"
#include "pdfcatalog.h"
#include "pdfocrtask.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfpage.h"
#include "pdfscanprepworks.h"

#include <QJsonValue>
#include <QPointer>
#include <QTransform>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <iterator>

namespace pdf
{

/// The stored form of PDFScanPreparationDefaults
class PDFScanPreparationDefaultsHelper
{
public:
    static constexpr const char* KEY_DESKEW_MINIMUM = "deskewMinimum";
    static constexpr const char* KEY_CROP_MODE = "cropMode";
    static constexpr const char* KEY_CROP_MARGIN = "cropMargin";
    static constexpr const char* KEY_CROP_ODD_EVEN = "cropOddEven";
    static constexpr const char* KEY_GUTTER_WIDTH = "gutterWidth";
    static constexpr const char* KEY_SECOND_FIRST = "secondFirst";
    static constexpr const char* KEY_GRID_SHOWN = "gridShown";
    static constexpr const char* KEY_GRID_SPACING = "gridSpacing";

    static constexpr const char* CROP_NONE = "none";
    static constexpr const char* CROP_AUTOMATIC = "automatic";
    static constexpr const char* CROP_SAME_SIZE = "same-size";

    static constexpr double MINIMUM_GRID_SPACING = 2.8346;      ///< 1 mm
    static constexpr double MAXIMUM_GRID_SPACING = 283.46;      ///< 100 mm

    /// A stored number: the value when it is a finite number of the range, else \p defaultValue
    static double readNumber(const QJsonObject& object, const char* key, double minimum, double maximum, double defaultValue);

    /// A stored switch: the value when it is a boolean, else \p defaultValue
    static bool readSwitch(const QJsonObject& object, const char* key, bool defaultValue);

    static QString getCropModeId(PDFScanPreparationPageSettings::CropMode mode);
    static PDFScanPreparationPageSettings::CropMode readCropMode(const QJsonObject& object, PDFScanPreparationPageSettings::CropMode defaultValue);

    /// A number of the defaults is finite and inside of its range (the same ranges as the load rule)
    static bool isInRange(double value, double minimum, double maximum) { return std::isfinite(value) && value >= minimum && value <= maximum; }

    /// The defaults a session takes (setDefaults): every number inside of its range, no manual crop
    static bool isValid(const PDFScanPreparationDefaults& defaults);
};

double PDFScanPreparationDefaultsHelper::readNumber(const QJsonObject& object, const char* key, double minimum, double maximum, double defaultValue)
{
    const QJsonValue value = object.value(QLatin1String(key));
    if (!value.isDouble())
    {
        return defaultValue;
    }

    const double number = value.toDouble();
    if (!std::isfinite(number) || number < minimum || number > maximum)
    {
        return defaultValue;
    }

    return number;
}

bool PDFScanPreparationDefaultsHelper::readSwitch(const QJsonObject& object, const char* key, bool defaultValue)
{
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isBool() ? value.toBool() : defaultValue;
}

QString PDFScanPreparationDefaultsHelper::getCropModeId(PDFScanPreparationPageSettings::CropMode mode)
{
    switch (mode)
    {
        case PDFScanPreparationPageSettings::CropMode::Automatic:
            return QLatin1String(CROP_AUTOMATIC);

        case PDFScanPreparationPageSettings::CropMode::SameSize:
            return QLatin1String(CROP_SAME_SIZE);

        case PDFScanPreparationPageSettings::CropMode::None:
        case PDFScanPreparationPageSettings::CropMode::Manual:
            break;
    }

    return QLatin1String(CROP_NONE);
}

PDFScanPreparationPageSettings::CropMode PDFScanPreparationDefaultsHelper::readCropMode(const QJsonObject& object, PDFScanPreparationPageSettings::CropMode defaultValue)
{
    const QJsonValue value = object.value(QLatin1String(KEY_CROP_MODE));
    if (!value.isString())
    {
        return defaultValue;
    }

    const QString id = value.toString();
    if (id == QLatin1String(CROP_NONE))
    {
        return PDFScanPreparationPageSettings::CropMode::None;
    }
    if (id == QLatin1String(CROP_AUTOMATIC))
    {
        return PDFScanPreparationPageSettings::CropMode::Automatic;
    }
    if (id == QLatin1String(CROP_SAME_SIZE))
    {
        return PDFScanPreparationPageSettings::CropMode::SameSize;
    }

    return defaultValue;
}

bool PDFScanPreparationDefaultsHelper::isValid(const PDFScanPreparationDefaults& defaults)
{
    return isInRange(defaults.deskewMinimum, 0.0, PDFScanPreparationDefaults::MAXIMUM_DESKEW_MINIMUM) &&
           defaults.cropMode != PDFScanPreparationPageSettings::CropMode::Manual &&
           isInRange(defaults.cropMargin, 0.0, PDFScanPreparationSession::MAXIMUM_MARGIN) &&
           isInRange(defaults.gutterWidth, 0.0, PDFScanPreparationSession::MAXIMUM_GUTTER) &&
           isInRange(defaults.gridSpacing, MINIMUM_GRID_SPACING, MAXIMUM_GRID_SPACING);
}

QJsonObject PDFScanPreparationDefaults::toJson() const
{
    QJsonObject object;
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_DESKEW_MINIMUM), deskewMinimum);
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_CROP_MODE), PDFScanPreparationDefaultsHelper::getCropModeId(cropMode));
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_CROP_MARGIN), cropMargin);
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_CROP_ODD_EVEN), isCropOddEven);
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_GUTTER_WIDTH), gutterWidth);
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_SECOND_FIRST), isSecondFirst);
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_GRID_SHOWN), isGridShown);
    object.insert(QLatin1String(PDFScanPreparationDefaultsHelper::KEY_GRID_SPACING), gridSpacing);
    return object;
}

PDFScanPreparationDefaults PDFScanPreparationDefaults::fromJson(const QJsonObject& object)
{
    const PDFScanPreparationDefaults defaults;

    PDFScanPreparationDefaults result;
    result.deskewMinimum = PDFScanPreparationDefaultsHelper::readNumber(object, PDFScanPreparationDefaultsHelper::KEY_DESKEW_MINIMUM, 0.0, MAXIMUM_DESKEW_MINIMUM, defaults.deskewMinimum);
    result.cropMode = PDFScanPreparationDefaultsHelper::readCropMode(object, defaults.cropMode);
    result.cropMargin = PDFScanPreparationDefaultsHelper::readNumber(object, PDFScanPreparationDefaultsHelper::KEY_CROP_MARGIN, 0.0, PDFScanPreparationSession::MAXIMUM_MARGIN, defaults.cropMargin);
    result.isCropOddEven = PDFScanPreparationDefaultsHelper::readSwitch(object, PDFScanPreparationDefaultsHelper::KEY_CROP_ODD_EVEN, defaults.isCropOddEven);
    result.gutterWidth = PDFScanPreparationDefaultsHelper::readNumber(object, PDFScanPreparationDefaultsHelper::KEY_GUTTER_WIDTH, 0.0, PDFScanPreparationSession::MAXIMUM_GUTTER, defaults.gutterWidth);
    result.isSecondFirst = PDFScanPreparationDefaultsHelper::readSwitch(object, PDFScanPreparationDefaultsHelper::KEY_SECOND_FIRST, defaults.isSecondFirst);
    result.isGridShown = PDFScanPreparationDefaultsHelper::readSwitch(object, PDFScanPreparationDefaultsHelper::KEY_GRID_SHOWN, defaults.isGridShown);
    result.gridSpacing = PDFScanPreparationDefaultsHelper::readNumber(object, PDFScanPreparationDefaultsHelper::KEY_GRID_SPACING, PDFScanPreparationDefaultsHelper::MINIMUM_GRID_SPACING, PDFScanPreparationDefaultsHelper::MAXIMUM_GRID_SPACING, defaults.gridSpacing);
    return result;
}

// -------------------------------------------------------------------------
// The data of the session
// -------------------------------------------------------------------------

/// R13a-7: what a page of a new revision must have in common with the page of the same index to keep its settings and
/// its detection - the page object, its boxes, its rotation and its content streams (cheap: a few values of the page,
/// no content is read). Another page at the index (a reorder, a replaced or rotated page, a new content) differs.
/// R13d-6: the content streams are compared by their references AND by the byte size of each (the stored, encoded
/// bytes: O(1) per stream, nothing is decoded or hashed), so a stream rewritten under its object number with another
/// length is another content (Remove Hidden Data rewrites the content of a page in place). A /Contents of ONE stream is
/// the dereferenced stream in PDFPage, compared whole by `contents`; of an ARRAY of streams only the references and
/// these sizes are compared - a rewrite in place of the SAME size there is not seen.
struct PDFScanPreparationPageIdentity
{
    PDFObjectReference reference;
    QRectF mediaBox;
    QRectF cropBox;
    PageRotation rotation = PageRotation::None;
    PDFObject contents;
    std::vector<qint64> contentSizes;   ///< Of the referenced content streams in their order (-1: not a stream)

    bool operator==(const PDFScanPreparationPageIdentity& other) const
    {
        return reference == other.reference && mediaBox == other.mediaBox && cropBox == other.cropBox && rotation == other.rotation && contents == other.contents &&
               contentSizes == other.contentSizes;
    }
};

/// One page of the session: plain values, linear in the pages
struct PDFScanPreparationSessionPage
{
    PDFScanPreparationPageSettings settings;
    PDFScanPreparationPageIdentity identity;    ///< Of the revision held (R13a-7)

    /// The split line was placed by the proposal rule (the detected spine or the middle), not by
    /// the user: a detection may place it again
    bool isSplitPositionProposed = true;

    // ---- Of the page itself, read when the revision is taken (a few lookups of its dictionary)
    QSizeF visibleSize;
    bool isValidSize = false;       ///< Finite, at least MINIMUM_CROP and at most MAXIMUM_VISIBLE_SIZE points
    bool hasLayerMarker = false;    ///< /PieceInfo /PDF4QT_OCR (PDFOCRTextLayerWriter::getOwnLayerContentReference)
    bool isTagged = false;          ///< /StructParents (the rule of PDFScanPreparation::apply)
    bool hasAnnotations = false;

    // ---- The detection
    bool isDetected = false;
    bool isDetectionFailed = false;
    QString detectionNote;                      ///< R13a-14: the sentence of the detection (PDFScanPreparationDetectedPage::note)
    PDFScanPreparation::PageAnalysis analysis;  ///< The ink mask may be null (not kept, dropped)
    quint64 maskSerial = 0;                     ///< 0 = no mask counted in the budget
    qint64 maskBytes = 0;

    // ---- What the settings make of the page; firstOutputPage is filled on read
    PDFScanPreparationPageFacts facts;
    int outputCount = 1;
    std::array<PDFScanPreparation::OutputPage, 2> outputs;
};

/// One page of an undo step: only the settings of the pages the step changed
struct PDFScanPreparationUndoEntry
{
    PDFInteger pageIndex = -1;
    PDFScanPreparationPageSettings before;
    PDFScanPreparationPageSettings after;
    bool isBeforeProposed = true;
    bool isAfterProposed = true;
};

using PDFScanPreparationUndoStep = std::vector<PDFScanPreparationUndoEntry>;

/// The counts of the forecast, kept: each change of a page removes its old facts and adds the new
struct PDFScanPreparationCounts
{
    static constexpr int WARNING_KINDS = 6;     ///< The bits of PDFScanPreparationWarning

    int changed = 0;
    int straightened = 0;
    int split = 0;
    int cropped = 0;
    int withWarnings = 0;
    int changedWithLayer = 0;
    int outputPages = 0;
    std::array<int, WARNING_KINDS> warnings = { };

    void add(const PDFScanPreparationPageFacts& facts, int sign);
};

void PDFScanPreparationCounts::add(const PDFScanPreparationPageFacts& facts, int sign)
{
    changed += facts.isChanged ? sign : 0;
    straightened += facts.isStraightened ? sign : 0;
    split += facts.isSplit ? sign : 0;
    cropped += facts.isCropped ? sign : 0;
    withWarnings += facts.warnings != 0 ? sign : 0;
    changedWithLayer += (facts.warnings & quint32(PDFScanPreparationWarning::OwnTextLayer)) ? sign : 0;
    outputPages += sign * facts.outputPageCount;
    for (int i = 0; i < WARNING_KINDS; ++i)
    {
        warnings[size_t(i)] += (facts.warnings & (quint32(1) << i)) ? sign : 0;
    }
}

/// THE STATE OF THE SESSION (one object per session, in its thread). Every function is linear in
/// what it is given; a walk over all pages happens only when the pages themselves change (a new
/// revision, new defaults) or for the rule of the same size (O(k log k) of the pages in that mode).
class PDFScanPreparationSessionData
{
public:
    using Page = PDFScanPreparationSessionPage;
    using Settings = PDFScanPreparationPageSettings;

    /// The rule of PDFScanPreparation::isSourceChanged: a rectangle differs by more than this
    static constexpr double CHANGE_TOLERANCE = 0.01;

    /// The largest side of a visible page the session prepares (points; far beyond 14 400 units
    /// of /UserUnit 75 000): a larger box is a hostile one
    static constexpr double MAXIMUM_VISIBLE_SIZE = 1.0e7;

    // ---- The revision
    PDFOCRRevisionEnvironmentPointer environment;
    quint64 revision = 0;
    quint64 revisionCounter = 0;
    quint64 generation = 0;
    PDFOCRDocumentFacts documentFacts;
    PDFScanPreparationDefaults defaults;

    // ---- The pages
    std::vector<Page> pages;
    std::set<PDFInteger> checkedPages;
    std::set<PDFInteger> sameSizePages;         ///< Pages in the crop mode SameSize
    std::set<PDFInteger> changedWithLayer;      ///< Changed pages with a text layer from PDF4QT
    PDFScanPreparationCounts counts;
    std::array<QSizeF, 2> sameSize;             ///< The median by the parity of the output page (both equal without odd / even)
    bool isSameSizeDirty = false;

    mutable std::vector<PDFInteger> firstOutput;    ///< The prefix sums of the output pages
    mutable size_t prefixValid = 0;                 ///< Entries [0, prefixValid) are valid

    std::deque<PDFScanPreparationUndoStep> undoSteps;
    std::deque<PDFScanPreparationUndoStep> redoSteps;

    // ---- The budget of the ink masks: the pages in the order their masks came
    std::deque<std::pair<PDFInteger, quint64>> maskOrder;
    qint64 maskBytes = 0;
    quint64 maskSerialCounter = 0;

    // ---- The works (the runners are children of the session)
    PDFOCRTaskRunner* detectionRunner = nullptr;
    PDFOCRTaskRunner* previewRunner = nullptr;
    std::shared_ptr<PDFScanPreparationDetectionShared> detectionShared;
    bool isDetecting = false;
    int detectionTotal = 0;
    PDFInteger previewPage = -1;
    quint64 previewGeneration = 0;

    bool isValidIndex(PDFInteger index) const { return index >= 0 && size_t(index) < pages.size(); }

    void takeRevision(PDFOCRRevisionEnvironmentPointer newEnvironment, const PDFOCRDocumentFacts& facts, bool isKept);
    void readPageInfo(PDFInteger index);
    void recomputeAll();
    void cancelWorks();

    // ---- The proposals and the edits
    double getProposedAngle(const Page& page, bool* isOn) const;
    double getProposedSplitPosition(const Page& page, Settings::SplitMode mode) const;
    void applyProposals(Page& page) const;
    Settings getResetSettings(const Page& page) const;
    PDFOCRPartOutcome check(PDFInteger index, const Settings& settings) const;
    Settings prepareEdit(PDFInteger index, const Settings& settings, bool* isProposed) const;
    Settings copyGroups(const Page& source, const Page& target, PDFScanPreparationCopy what, bool* isProposed) const;
    bool setSettings(PDFInteger index, const Settings& settings, bool isProposed, PDFScanPreparationUndoStep* step);
    void pushUndoStep(PDFScanPreparationUndoStep step);
    void restore(const PDFScanPreparationUndoStep& step, bool isUndo);

    // ---- What the settings make of a page
    int getRegions(const Page& page, std::array<QRectF, 2>& regions) const;
    double getAppliedAngle(const Page& page) const;
    QRectF getContentCrop(const Page& page, const QRectF& region, double angle) const;
    void computeFacts(PDFInteger index);
    bool updateFacts(PDFInteger index);
    void refreshPage(PDFInteger index);
    std::array<QSizeF, 2> computeSameSize() const;
    void ensureSameSize(std::vector<PDFInteger>* changedPages);
    PDFInteger getFirstOutputPage(PDFInteger index) const;
    void invalidatePrefix(PDFInteger index);
    PDFScanPreparationPageFacts getFacts(PDFInteger index) const;

    // ---- The detection
    void keepMask(PDFInteger index, std::vector<PDFInteger>* droppedPages);
    void foldDetection(PDFScanPreparationDetectionBatch& batch, std::vector<PDFInteger>* deliveredPages, std::vector<PDFInteger>* otherPages);

    static bool differs(const QRectF& first, const QRectF& second);
    static bool isSameFacts(const PDFScanPreparationPageFacts& first, const PDFScanPreparationPageFacts& second);

    // ---- The texts of the refusals
    static QString getNoDocumentText();
    static QString getNoPageText(PDFInteger index);
    static QString getInvalidSizeText(PDFInteger index);
};

void PDFScanPreparationSessionData::takeRevision(PDFOCRRevisionEnvironmentPointer newEnvironment, const PDFOCRDocumentFacts& facts, bool isKept)
{
    cancelWorks();

    const PDFInteger pageCount = newEnvironment->getPageCount();
    const bool keep = isKept && revision != 0 && size_t(pageCount) == pages.size();

    environment = std::move(newEnvironment);
    revision = ++revisionCounter;
    documentFacts = facts;
    ++generation;
    undoSteps.clear();
    redoSteps.clear();

    if (!keep)
    {
        pages.assign(size_t(pageCount), Page());
        checkedPages.clear();
        for (PDFInteger i = 0; i < pageCount; ++i)
        {
            checkedPages.insert(checkedPages.end(), i);
        }
        maskOrder.clear();
        maskBytes = 0;
    }

    firstOutput.assign(size_t(pageCount), 0);
    prefixValid = 0;
    for (PDFInteger i = 0; i < pageCount; ++i)
    {
        // R13a-7: a page keeps its settings and its detection only when it is the same page (its identity); another
        // page at the index starts again (its mask leaves the budget - its entry of the order becomes stale)
        Page& page = pages[size_t(i)];
        const PDFScanPreparationPageIdentity oldIdentity = page.identity;
        readPageInfo(i);
        bool isReset = !keep;
        if (keep && !(page.identity == oldIdentity))
        {
            maskBytes -= page.maskBytes;
            const PDFScanPreparationPageIdentity identity = page.identity;
            page = Page();
            readPageInfo(i);
            Q_ASSERT(page.identity == identity);
            isReset = true;
        }

        // Every kept page is checked against the page of now (its size): what fails is dropped
        if (isReset || !check(i, page.settings).isDone())
        {
            page.settings = getResetSettings(page);
            page.isSplitPositionProposed = true;
        }
    }
    recomputeAll();
}

void PDFScanPreparationSessionData::readPageInfo(PDFInteger index)
{
    const PDFDocument* document = environment->getDocument();
    const PDFPage* page = document->getCatalog()->getPage(size_t(index));
    Page& record = pages[size_t(index)];

    record.visibleSize = page ? PDFScanPreparation::getVisibleSize(page) : QSizeF();
    const double width = record.visibleSize.width();
    const double height = record.visibleSize.height();
    record.isValidSize = page && std::isfinite(width) && std::isfinite(height) &&
                         width >= PDFScanPreparationSession::MINIMUM_CROP && height >= PDFScanPreparationSession::MINIMUM_CROP &&
                         width <= MAXIMUM_VISIBLE_SIZE && height <= MAXIMUM_VISIBLE_SIZE;
    record.hasLayerMarker = page && PDFOCRTextLayerWriter::getOwnLayerContentReference(document, index).isValid();
    record.hasAnnotations = page && !page->getAnnotations().empty();
    record.identity = PDFScanPreparationPageIdentity();
    if (page)
    {
        record.identity.reference = page->getPageReference();
        record.identity.mediaBox = page->getMediaBox();
        record.identity.cropBox = page->getCropBox();
        record.identity.rotation = page->getPageRotation();
        record.identity.contents = page->getContents();

        // R13d-6: the size of each content stream (bounded by the entries of /Contents, which the document holds)
        for (const PDFObjectReference& contentReference : PDFOCRTextLayerWriter::getPageContentReferences(document, index))
        {
            const PDFObject& content = document->getObjectByReference(contentReference);
            record.identity.contentSizes.push_back(content.isStream() ? qint64(content.getStream()->getContent()->size()) : qint64(-1));
        }
    }

    const PDFDictionary* dictionary = page ? document->getDictionaryFromObject(document->getObjectByReference(page->getPageReference())) : nullptr;
    record.isTagged = dictionary && dictionary->hasKey("StructParents");
}

void PDFScanPreparationSessionData::recomputeAll()
{
    // The output counts first (the parity of the same size reads their prefix sums)
    prefixValid = 0;
    sameSizePages.clear();
    for (size_t i = 0; i < pages.size(); ++i)
    {
        if (pages[i].settings.cropMode == Settings::CropMode::SameSize)
        {
            sameSizePages.insert(sameSizePages.end(), PDFInteger(i));
        }
        computeFacts(PDFInteger(i));
    }

    prefixValid = 0;
    sameSize = computeSameSize();
    for (const PDFInteger pageIndex : sameSizePages)
    {
        computeFacts(pageIndex);
    }
    isSameSizeDirty = false;

    counts = PDFScanPreparationCounts();
    changedWithLayer.clear();
    for (size_t i = 0; i < pages.size(); ++i)
    {
        counts.add(pages[i].facts, 1);
        if (pages[i].facts.warnings & quint32(PDFScanPreparationWarning::OwnTextLayer))
        {
            changedWithLayer.insert(changedWithLayer.end(), PDFInteger(i));
        }
    }
}

void PDFScanPreparationSessionData::cancelWorks()
{
    if (detectionShared)
    {
        detectionShared->isStopped.store(true, std::memory_order_release);
    }
    detectionShared.reset();
    isDetecting = false;
    detectionTotal = 0;

    if (detectionRunner)
    {
        detectionRunner->cancel();
    }
    if (previewRunner)
    {
        previewRunner->cancel();
    }
}

double PDFScanPreparationSessionData::getProposedAngle(const Page& page, bool* isOn) const
{
    *isOn = false;
    const double skew = page.analysis.skewAngle;
    if (!page.isDetected || !std::isfinite(skew))
    {
        return 0.0;
    }

    // THE PROPOSAL RULE (inventory SP04): a scan with balanced content, a confident skew and an
    // angle of at least the minimum of the defaults; the angle rounded to the step of the field
    const double angle = qBound(-PDFScanPreparation::MaximumDeskewAngle,
                                std::round(skew / PDFScanPreparationSession::ANGLE_STEP) * PDFScanPreparationSession::ANGLE_STEP,
                                PDFScanPreparation::MaximumDeskewAngle);
    *isOn = page.analysis.isScan && !page.analysis.hasUnbalancedContent &&
            page.analysis.skewConfidence >= PDFScanPreparationSession::PROPOSAL_CONFIDENCE &&
            std::abs(skew) >= defaults.deskewMinimum && !qFuzzyIsNull(angle);
    return angle;
}

double PDFScanPreparationSessionData::getProposedSplitPosition(const Page& page, Settings::SplitMode mode) const
{
    const bool isSideBySide = mode == Settings::SplitMode::SideBySide;
    const double length = isSideBySide ? page.visibleSize.width() : page.visibleSize.height();
    const std::optional<PDFScanPreparation::GutterCandidate>& candidate = isSideBySide ? page.analysis.gutterSideBySide : page.analysis.gutterOneAboveAnother;

    // The detected spine with a confidence of at least PROPOSAL_CONFIDENCE, else the middle
    double position = length * 0.5;
    if (page.isDetected && candidate && candidate->confidence >= PDFScanPreparationSession::PROPOSAL_CONFIDENCE && std::isfinite(candidate->position))
    {
        position = candidate->position;
    }
    return qBound(PDFScanPreparationSession::MINIMUM_EDGE, position, length - PDFScanPreparationSession::MINIMUM_EDGE);
}

void PDFScanPreparationSessionData::applyProposals(Page& page) const
{
    // A group the user edited is never touched
    Settings& settings = page.settings;
    if (!settings.isDeskewEdited)
    {
        bool isOn = false;
        settings.deskewAngle = getProposedAngle(page, &isOn);
        settings.isDeskewOn = isOn;
    }
    if (!settings.isSplitEdited)
    {
        settings.gutterWidth = defaults.gutterWidth;
        settings.isSecondFirst = defaults.isSecondFirst;
    }
    if (settings.splitMode != Settings::SplitMode::None && page.isSplitPositionProposed && page.isValidSize)
    {
        settings.splitPosition = getProposedSplitPosition(page, settings.splitMode);
    }
    if (!settings.isCropEdited)
    {
        settings.cropMode = defaults.cropMode;
        settings.cropMargin = defaults.cropMargin;
    }
}

PDFScanPreparationSessionData::Settings PDFScanPreparationSessionData::getResetSettings(const Page& page) const
{
    Settings settings;
    bool isOn = false;
    settings.deskewAngle = getProposedAngle(page, &isOn);
    settings.isDeskewOn = isOn;
    settings.gutterWidth = defaults.gutterWidth;
    settings.isSecondFirst = defaults.isSecondFirst;
    settings.cropMode = defaults.cropMode;
    settings.cropMargin = defaults.cropMargin;
    return settings;
}

PDFOCRPartOutcome PDFScanPreparationSessionData::check(PDFInteger index, const Settings& settings) const
{
    if (!environment)
    {
        return PDFOCRPartOutcome::refused(getNoDocumentText());
    }
    if (!isValidIndex(index))
    {
        return PDFOCRPartOutcome::refused(getNoPageText(index));
    }

    const Page& page = pages[size_t(index)];
    if (!page.isValidSize)
    {
        return PDFOCRPartOutcome::refused(getInvalidSizeText(index));
    }

    // A comparison with a value that is not a number is false: finiteness is asked first
    if (!std::isfinite(settings.deskewAngle) || std::abs(settings.deskewAngle) > PDFScanPreparation::MaximumDeskewAngle)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSession::tr("The angle must lie between -%1° and %1°.").arg(PDFScanPreparation::MaximumDeskewAngle));
    }

    const bool isSplit = settings.splitMode != Settings::SplitMode::None;
    const double length = settings.splitMode == Settings::SplitMode::OneAboveAnother ? page.visibleSize.height() : page.visibleSize.width();
    if (!std::isfinite(settings.splitPosition) ||
        (isSplit && (settings.splitPosition < PDFScanPreparationSession::MINIMUM_EDGE || settings.splitPosition > length - PDFScanPreparationSession::MINIMUM_EDGE)))
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSession::tr("The split line must lie inside of the page."));
    }
    if (!std::isfinite(settings.gutterWidth) || settings.gutterWidth < 0.0 || settings.gutterWidth > PDFScanPreparationSession::MAXIMUM_GUTTER ||
        (isSplit && settings.gutterWidth >= length))
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSession::tr("The gutter must lie between 0 and 200 mm and be narrower than the page."));
    }
    if (!std::isfinite(settings.cropMargin) || settings.cropMargin < 0.0 || settings.cropMargin > PDFScanPreparationSession::MAXIMUM_MARGIN)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSession::tr("The margin must lie between 0 and 100 mm."));
    }

    const QRectF& crop = settings.manualCrop;
    if (!std::isfinite(crop.x()) || !std::isfinite(crop.y()) || !std::isfinite(crop.width()) || !std::isfinite(crop.height()))
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSession::tr("The manual crop must lie inside of the page."));
    }
    if (settings.cropMode == Settings::CropMode::Manual)
    {
        // Frame convert-prepare-scans-menus: "Manual - not for split pages"
        if (isSplit)
        {
            return PDFOCRPartOutcome::refused(PDFScanPreparationSession::tr("A split page cannot be cropped manually. Choose another crop mode, or do not split the page."));
        }

        // A null rectangle is the crop shown now (setPageSettings fills it)
        const QRectF pageRect(QPointF(0, 0), page.visibleSize);
        const QRectF bounds = pageRect.adjusted(-CHANGE_TOLERANCE, -CHANGE_TOLERANCE, CHANGE_TOLERANCE, CHANGE_TOLERANCE);
        if (!crop.isNull() && (crop.width() < PDFScanPreparationSession::MINIMUM_CROP || crop.height() < PDFScanPreparationSession::MINIMUM_CROP || !bounds.contains(crop)))
        {
            return PDFOCRPartOutcome::refused(PDFScanPreparationSession::tr("The manual crop must lie inside of the page and be at least 1.8 mm wide and high."));
        }
    }

    return PDFOCRPartOutcome::done();
}

PDFScanPreparationSessionData::Settings PDFScanPreparationSessionData::prepareEdit(PDFInteger index, const Settings& settings, bool* isProposed) const
{
    const Page& page = pages[size_t(index)];
    const Settings& old = page.settings;

    // The edited flag of the group that changed (the flags of the caller are not taken)
    Settings next = settings;
    next.isDeskewEdited = old.isDeskewEdited || settings.isDeskewOn != old.isDeskewOn || settings.deskewAngle != old.deskewAngle;
    next.isSplitEdited = old.isSplitEdited || settings.splitMode != old.splitMode || settings.splitPosition != old.splitPosition ||
                         settings.gutterWidth != old.gutterWidth || settings.isSecondFirst != old.isSecondFirst;
    next.isCropEdited = old.isCropEdited || settings.cropMode != old.cropMode || settings.cropMargin != old.cropMargin || settings.manualCrop != old.manualCrop;

    // A new split mode takes the detected spine of that mode (inventory SP06) unless the line was
    // moved in the same call; a moved line is the user's
    bool proposed = page.isSplitPositionProposed;
    if (settings.splitPosition != old.splitPosition)
    {
        proposed = false;
    }
    else if (settings.splitMode != old.splitMode)
    {
        proposed = true;
    }
    if (proposed && next.splitMode != Settings::SplitMode::None && page.isValidSize)
    {
        next.splitPosition = getProposedSplitPosition(page, next.splitMode);
    }

    // The manual crop starts as the crop shown now
    if (next.cropMode == Settings::CropMode::Manual && next.manualCrop.isNull())
    {
        next.manualCrop = page.facts.outputRects[0];
    }

    *isProposed = proposed;
    return next;
}

PDFScanPreparationSessionData::Settings PDFScanPreparationSessionData::copyGroups(const Page& source, const Page& target, PDFScanPreparationCopy what, bool* isProposed) const
{
    // The rules of the old dialog (inventory SP08): an edited value is copied, a proposal is not -
    // the target takes its own proposal
    const Settings& from = source.settings;
    Settings next = target.settings;
    bool proposed = target.isSplitPositionProposed;
    const bool isAll = what == PDFScanPreparationCopy::All;

    if (isAll || what == PDFScanPreparationCopy::Straightening)
    {
        if (from.isDeskewEdited)
        {
            next.isDeskewOn = from.isDeskewOn;
            next.deskewAngle = from.deskewAngle;
            next.isDeskewEdited = true;
        }
        else
        {
            bool isOn = false;
            next.deskewAngle = getProposedAngle(target, &isOn);
            next.isDeskewOn = isOn;
            next.isDeskewEdited = false;
        }
    }

    if (isAll || what == PDFScanPreparationCopy::Split)
    {
        next.splitMode = from.splitMode;
        next.gutterWidth = from.gutterWidth;
        next.isSecondFirst = from.isSecondFirst;
        next.isSplitEdited = from.isSplitEdited;
        if (!source.isSplitPositionProposed)
        {
            next.splitPosition = from.splitPosition;
            proposed = false;
        }
        else
        {
            proposed = true;
            if (next.splitMode != Settings::SplitMode::None && target.isValidSize)
            {
                next.splitPosition = getProposedSplitPosition(target, next.splitMode);
            }
        }
    }

    if (isAll || what == PDFScanPreparationCopy::Crop)
    {
        next.cropMode = from.cropMode;
        next.cropMargin = from.cropMargin;
        next.manualCrop = from.manualCrop;
        next.isCropEdited = from.isCropEdited;
    }

    *isProposed = proposed;
    return next;
}

bool PDFScanPreparationSessionData::setSettings(PDFInteger index, const Settings& settings, bool isProposed, PDFScanPreparationUndoStep* step)
{
    Page& page = pages[size_t(index)];
    if (page.settings == settings && page.isSplitPositionProposed == isProposed)
    {
        return false;
    }

    PDFScanPreparationUndoEntry entry;
    entry.pageIndex = index;
    entry.before = page.settings;
    entry.after = settings;
    entry.isBeforeProposed = page.isSplitPositionProposed;
    entry.isAfterProposed = isProposed;
    step->push_back(std::move(entry));

    page.settings = settings;
    page.isSplitPositionProposed = isProposed;
    refreshPage(index);
    return true;
}

void PDFScanPreparationSessionData::pushUndoStep(PDFScanPreparationUndoStep step)
{
    if (step.empty())
    {
        return;
    }

    redoSteps.clear();
    undoSteps.push_back(std::move(step));
    while (undoSteps.size() > size_t(PDFScanPreparationSession::MAXIMUM_UNDO_STEPS))
    {
        undoSteps.pop_front();
    }
}

void PDFScanPreparationSessionData::restore(const PDFScanPreparationUndoStep& step, bool isUndo)
{
    // The proposals of a detection made since the step stay: only the groups the user edited are
    // taken from the step
    for (const PDFScanPreparationUndoEntry& entry : step)
    {
        if (!isValidIndex(entry.pageIndex))
        {
            continue;
        }

        Page& page = pages[size_t(entry.pageIndex)];
        page.settings = isUndo ? entry.before : entry.after;
        page.isSplitPositionProposed = isUndo ? entry.isBeforeProposed : entry.isAfterProposed;
        applyProposals(page);
        refreshPage(entry.pageIndex);
    }
}

int PDFScanPreparationSessionData::getRegions(const Page& page, std::array<QRectF, 2>& regions) const
{
    const Settings& settings = page.settings;
    regions[0] = QRectF(QPointF(0, 0), page.visibleSize);
    regions[1] = QRectF();

    // A page of the structure tree is not split (PDFScanPreparation::apply would leave it whole)
    if (settings.splitMode == Settings::SplitMode::None || page.isTagged || !page.isValidSize)
    {
        return 1;
    }

    const PDFScanPreparation::SplitOrientation orientation = settings.splitMode == Settings::SplitMode::SideBySide ? PDFScanPreparation::SplitOrientation::SideBySide
                                                                                                                    : PDFScanPreparation::SplitOrientation::OneAboveAnother;
    regions = PDFScanPreparation::computeSplit(page.visibleSize, orientation, settings.splitPosition, settings.gutterWidth);
    if (settings.isSecondFirst)
    {
        std::swap(regions[0], regions[1]);
    }
    return 2;
}

double PDFScanPreparationSessionData::getAppliedAngle(const Page& page) const
{
    // A content that is not balanced is not straightened (PDFScanPreparation::apply refuses it)
    if (!page.settings.isDeskewOn || (page.isDetected && page.analysis.hasUnbalancedContent))
    {
        return 0.0;
    }
    return page.settings.deskewAngle;
}

QRectF PDFScanPreparationSessionData::getContentCrop(const Page& page, const QRectF& region, double angle) const
{
    const double margin = page.settings.cropMargin;
    if (!page.analysis.inkMask.isNull())
    {
        return PDFScanPreparation::computeContentCrop(page.analysis, region, angle, margin);
    }

    // Without its mask (not kept, dropped by the budget) the page crops by its content rectangle,
    // in the steps of computeContentCrop: the ink inside of the region, turned by the deskew around
    // the center of the region, the margin, inside of the region
    const QRectF pageRect(QPointF(0, 0), page.visibleSize);
    const QRectF area = region.isEmpty() ? pageRect : region.intersected(pageRect);
    QRectF content = page.analysis.contentRect.intersected(area);
    if (content.isEmpty() || area.isEmpty())
    {
        return area;
    }

    if (!qFuzzyIsNull(angle))
    {
        QTransform rotation;
        rotation.translate(area.center().x(), area.center().y());
        rotation.rotate(-angle);
        rotation.translate(-area.center().x(), -area.center().y());
        content = rotation.mapRect(content);
    }
    return content.adjusted(-margin, -margin, margin, margin).intersected(area);
}

void PDFScanPreparationSessionData::computeFacts(PDFInteger index)
{
    Page& page = pages[size_t(index)];
    const Settings& settings = page.settings;

    PDFScanPreparationPageFacts facts;
    facts.pageIndex = index;
    facts.visibleSize = page.visibleSize;
    facts.isDetected = page.isDetected;
    facts.contentClass = page.analysis.contentClass;
    facts.isScan = page.analysis.isScan;
    if (page.isDetected)
    {
        facts.detectedSkew = page.analysis.skewAngle;
        facts.skewConfidence = page.analysis.skewConfidence;
        facts.contentRect = page.analysis.contentRect;
        facts.gutterSideBySide = page.analysis.gutterSideBySide;
        facts.gutterOneAboveAnother = page.analysis.gutterOneAboveAnother;
    }

    std::array<QRectF, 2> regions;
    const int count = getRegions(page, regions);
    const bool isSplit = count > 1;
    const double angle = page.isValidSize ? getAppliedAngle(page) : 0.0;
    const bool isOddEven = settings.cropMode == Settings::CropMode::SameSize && defaults.isCropOddEven;
    const PDFInteger firstOutputPage = isOddEven ? getFirstOutputPage(index) : 0;

    bool isCropped = false;
    for (int i = 0; i < count; ++i)
    {
        const QRectF& region = regions[size_t(i)];
        QRectF crop = region;
        if (page.isValidSize)
        {
            switch (settings.cropMode)
            {
                case Settings::CropMode::None:
                    break;

                case Settings::CropMode::Automatic:
                    // "Needs the detection"
                    if (page.isDetected)
                    {
                        crop = getContentCrop(page, region, angle);
                    }
                    break;

                case Settings::CropMode::Manual:
                    if (!isSplit && settings.manualCrop.isValid())
                    {
                        const QRectF inside = settings.manualCrop.intersected(region);
                        crop = inside.isEmpty() ? region : inside;
                    }
                    break;

                case Settings::CropMode::SameSize:
                {
                    // The median size, centered on the content, inside of the region (inventory SP07)
                    const QSizeF size = sameSize[isOddEven ? size_t((firstOutputPage + i) % 2) : 0];
                    if (page.isDetected && size.isValid() && !size.isEmpty())
                    {
                        const QRectF content = getContentCrop(page, region, angle);
                        QRectF rect(QPointF(), size.boundedTo(region.size()));
                        rect.moveCenter(content.center());
                        rect.moveLeft(qBound(region.left(), rect.left(), region.right() - rect.width()));
                        rect.moveTop(qBound(region.top(), rect.top(), region.bottom() - rect.height()));
                        crop = rect;
                    }
                    break;
                }
            }
        }

        const bool isRegionCropped = differs(crop, region);
        isCropped = isCropped || isRegionCropped;

        // The plan of PDFScanPreparation: an empty rectangle is the page as it is
        PDFScanPreparation::OutputPage& output = page.outputs[size_t(i)];
        output.sourcePageIndex = index;
        output.deskewAngle = angle;
        output.regionRect = isSplit ? region : QRectF();
        output.visibleRect = (isSplit || isRegionCropped) ? crop : QRectF();
        facts.outputRects[size_t(i)] = crop;
    }

    page.outputCount = count;
    facts.outputPageCount = count;
    facts.isSplit = isSplit;
    facts.isStraightened = !qFuzzyIsNull(angle);
    facts.isCropped = isCropped;
    facts.isChanged = facts.isSplit || facts.isStraightened || facts.isCropped;

    quint32 warnings = 0;
    // R13a-7: the marker of the revision of now (a detection of an older revision may predate a layer written or removed)
    const bool hasLayer = page.hasLayerMarker;
    if (facts.isChanged && hasLayer)
    {
        warnings |= quint32(PDFScanPreparationWarning::OwnTextLayer);
    }
    if (page.isTagged && settings.splitMode != Settings::SplitMode::None)
    {
        warnings |= quint32(PDFScanPreparationWarning::TaggedPageNotSplit);
    }
    if (page.isDetected && page.analysis.hasUnbalancedContent && settings.isDeskewOn && !qFuzzyIsNull(settings.deskewAngle))
    {
        warnings |= quint32(PDFScanPreparationWarning::UnbalancedContent);
    }
    if (page.isDetected && page.analysis.hasText && (facts.isCropped || facts.isSplit))
    {
        warnings |= quint32(PDFScanPreparationWarning::TextOutsideCrop);
    }
    if (page.hasAnnotations && facts.isStraightened)
    {
        warnings |= quint32(PDFScanPreparationWarning::AnnotationsNotRotated);
    }
    if (page.isDetectionFailed)
    {
        warnings |= quint32(PDFScanPreparationWarning::DetectionFailed);
    }
    facts.warnings = warnings;
    facts.detectionNote = page.detectionNote;

    page.facts = facts;
}

bool PDFScanPreparationSessionData::updateFacts(PDFInteger index)
{
    Page& page = pages[size_t(index)];
    const PDFScanPreparationPageFacts old = page.facts;
    const int oldCount = page.outputCount;

    computeFacts(index);
    counts.add(old, -1);
    counts.add(page.facts, 1);
    if (oldCount != page.outputCount)
    {
        invalidatePrefix(index);
    }

    if (page.facts.warnings & quint32(PDFScanPreparationWarning::OwnTextLayer))
    {
        changedWithLayer.insert(index);
    }
    else
    {
        changedWithLayer.erase(index);
    }

    return !isSameFacts(old, page.facts);
}

void PDFScanPreparationSessionData::refreshPage(PDFInteger index)
{
    Page& page = pages[size_t(index)];
    const bool wasSameSize = sameSizePages.count(index) > 0;
    const bool isSameSize = page.settings.cropMode == Settings::CropMode::SameSize;
    if (isSameSize)
    {
        sameSizePages.insert(index);
    }
    else
    {
        sameSizePages.erase(index);
    }

    const int oldCount = page.outputCount;
    updateFacts(index);

    // The median of the same size follows its pages; the parity of the output pages follows the
    // split of every page before them
    if (wasSameSize || isSameSize || (oldCount != page.outputCount && defaults.isCropOddEven && !sameSizePages.empty()))
    {
        isSameSizeDirty = true;
    }
}

std::array<QSizeF, 2> PDFScanPreparationSessionData::computeSameSize() const
{
    // THE SAME SIZE (inventory SP07): the median of the content sizes of the checked pages in the
    // mode, apart for odd and even output pages when the defaults say so. O(k log n + k log k).
    std::array<std::vector<double>, 2> widths;
    std::array<std::vector<double>, 2> heights;
    for (const PDFInteger pageIndex : sameSizePages)
    {
        const Page& page = pages[size_t(pageIndex)];
        if (!page.isDetected || !page.isValidSize || !checkedPages.count(pageIndex))
        {
            continue;
        }

        std::array<QRectF, 2> regions;
        const int count = getRegions(page, regions);
        const double angle = getAppliedAngle(page);
        const PDFInteger firstOutputPage = defaults.isCropOddEven ? getFirstOutputPage(pageIndex) : 0;
        for (int i = 0; i < count; ++i)
        {
            const QRectF content = getContentCrop(page, regions[size_t(i)], angle);
            const size_t parity = defaults.isCropOddEven ? size_t((firstOutputPage + i) % 2) : 0;
            widths[parity].push_back(content.width());
            heights[parity].push_back(content.height());
        }
    }

    std::array<QSizeF, 2> result;
    for (size_t parity = 0; parity < 2; ++parity)
    {
        std::vector<double>& parityWidths = widths[parity];
        std::vector<double>& parityHeights = heights[parity];
        if (parityWidths.empty())
        {
            continue;
        }

        const size_t middle = parityWidths.size() / 2;
        std::nth_element(parityWidths.begin(), parityWidths.begin() + ptrdiff_t(middle), parityWidths.end());
        std::nth_element(parityHeights.begin(), parityHeights.begin() + ptrdiff_t(middle), parityHeights.end());
        result[parity] = QSizeF(parityWidths[middle], parityHeights[middle]);
    }

    if (!defaults.isCropOddEven)
    {
        result[1] = result[0];
    }
    return result;
}

void PDFScanPreparationSessionData::ensureSameSize(std::vector<PDFInteger>* changedPages)
{
    if (!isSameSizeDirty)
    {
        return;
    }

    isSameSizeDirty = false;
    const std::array<QSizeF, 2> size = computeSameSize();
    if (size == sameSize)
    {
        return;
    }

    sameSize = size;
    for (const PDFInteger pageIndex : sameSizePages)
    {
        if (updateFacts(pageIndex) && changedPages)
        {
            changedPages->push_back(pageIndex);
        }
    }
}

PDFInteger PDFScanPreparationSessionData::getFirstOutputPage(PDFInteger index) const
{
    // Made again from the first changed page on, at the read
    while (prefixValid <= size_t(index))
    {
        const size_t i = prefixValid;
        firstOutput[i] = i == 0 ? 0 : firstOutput[i - 1] + pages[i - 1].outputCount;
        ++prefixValid;
    }
    return firstOutput[size_t(index)];
}

void PDFScanPreparationSessionData::invalidatePrefix(PDFInteger index)
{
    // The entries behind the page depend on its count of output pages
    prefixValid = qMin(prefixValid, size_t(index) + 1);
}

PDFScanPreparationPageFacts PDFScanPreparationSessionData::getFacts(PDFInteger index) const
{
    if (!isValidIndex(index))
    {
        return PDFScanPreparationPageFacts();
    }

    PDFScanPreparationPageFacts facts = pages[size_t(index)].facts;
    facts.firstOutputPage = getFirstOutputPage(index);
    return facts;
}

void PDFScanPreparationSessionData::keepMask(PDFInteger index, std::vector<PDFInteger>* droppedPages)
{
    Page& page = pages[size_t(index)];
    if (page.maskSerial != 0)
    {
        // The mask of an earlier detection of the page: its entry in the order becomes stale
        maskBytes -= page.maskBytes;
        page.maskSerial = 0;
        page.maskBytes = 0;
    }

    if (page.analysis.inkMask.isNull())
    {
        return;
    }

    page.maskSerial = ++maskSerialCounter;
    page.maskBytes = page.analysis.inkMask.sizeInBytes();
    maskBytes += page.maskBytes;
    maskOrder.emplace_back(index, page.maskSerial);

    // THE BUDGET OF ALL MASKS: past it the masks of the pages detected first are dropped (they crop
    // by the content rectangle)
    while (maskBytes > PDFScanPreparationSession::MAXIMUM_MASKS_BYTES && !maskOrder.empty())
    {
        const std::pair<PDFInteger, quint64> oldest = maskOrder.front();
        maskOrder.pop_front();

        Page& oldPage = pages[size_t(oldest.first)];
        if (oldPage.maskSerial != oldest.second)
        {
            continue;
        }

        oldPage.analysis.inkMask = QImage();
        maskBytes -= oldPage.maskBytes;
        oldPage.maskSerial = 0;
        oldPage.maskBytes = 0;
        droppedPages->push_back(oldest.first);
    }

    // The stale entries of pages detected again are bounded: at most twice the pages
    if (maskOrder.size() > 2 * pages.size() + 16)
    {
        std::deque<std::pair<PDFInteger, quint64>> compacted;
        for (const std::pair<PDFInteger, quint64>& item : maskOrder)
        {
            if (pages[size_t(item.first)].maskSerial == item.second)
            {
                compacted.push_back(item);
            }
        }
        maskOrder = std::move(compacted);
    }
}

void PDFScanPreparationSessionData::foldDetection(PDFScanPreparationDetectionBatch& batch, std::vector<PDFInteger>* deliveredPages, std::vector<PDFInteger>* otherPages)
{
    // Page by page: the values of the detection, the proposals of the groups the user did not
    // edit, the facts and the counts
    std::vector<PDFInteger> droppedPages;
    for (PDFScanPreparationDetectedPage& detected : batch.pages)
    {
        if (!isValidIndex(detected.pageIndex))
        {
            continue;
        }

        Page& page = pages[size_t(detected.pageIndex)];
        page.isDetectionFailed = detected.isFailed;
        page.isDetected = !detected.isFailed;
        page.detectionNote = detected.note;
        page.analysis = std::move(detected.analysis);
        if (detected.isFailed)
        {
            page.analysis.inkMask = QImage();
        }
        keepMask(detected.pageIndex, &droppedPages);
        applyProposals(page);
        refreshPage(detected.pageIndex);
        deliveredPages->push_back(detected.pageIndex);
    }

    for (const PDFInteger pageIndex : droppedPages)
    {
        refreshPage(pageIndex);
        otherPages->push_back(pageIndex);
    }

    if (!deliveredPages->empty())
    {
        ++generation;
    }
    ensureSameSize(otherPages);
}

bool PDFScanPreparationSessionData::differs(const QRectF& first, const QRectF& second)
{
    return std::abs(first.left() - second.left()) > CHANGE_TOLERANCE || std::abs(first.top() - second.top()) > CHANGE_TOLERANCE ||
           std::abs(first.width() - second.width()) > CHANGE_TOLERANCE || std::abs(first.height() - second.height()) > CHANGE_TOLERANCE;
}

bool PDFScanPreparationSessionData::isSameFacts(const PDFScanPreparationPageFacts& first, const PDFScanPreparationPageFacts& second)
{
    return first.isDetected == second.isDetected && first.isChanged == second.isChanged && first.isStraightened == second.isStraightened &&
           first.isSplit == second.isSplit && first.isCropped == second.isCropped && first.outputPageCount == second.outputPageCount &&
           first.warnings == second.warnings && first.outputRects[0] == second.outputRects[0] && first.outputRects[1] == second.outputRects[1] &&
           first.contentRect == second.contentRect && first.detectedSkew == second.detectedSkew && first.contentClass == second.contentClass &&
           first.detectionNote == second.detectionNote;
}

QString PDFScanPreparationSession::getTooLargeDetectionText()
{
    return tr("The page is too large to be detected (more than about 116 × 116 inches): its skew, content and split line are not known.");
}

QString PDFScanPreparationSession::getUserUnitDetectionText()
{
    return tr("The page has a user unit larger than 1: its content is not known, so the automatic and the same-size crop leave it as it is.");
}

QString PDFScanPreparationSessionData::getNoDocumentText()
{
    return PDFScanPreparationSession::tr("There is no document to prepare.");
}

QString PDFScanPreparationSessionData::getNoPageText(PDFInteger index)
{
    return PDFScanPreparationSession::tr("Page %1 is not a page of the document.").arg(index + 1);
}

QString PDFScanPreparationSessionData::getInvalidSizeText(PDFInteger index)
{
    return PDFScanPreparationSession::tr("Page %1 has no valid size; it cannot be prepared.").arg(index + 1);
}

/// The reports of the session
class PDFScanPreparationSessionHelper
{
public:
    PDFScanPreparationSessionHelper() = delete;

    /// Emits the signals of a change, each last; nothing after the session is gone
    /// \param pageIndex The page that changed (-1 = none)
    /// \param isMore More pages changed at once
    /// \param isUndoChanged canUndo or canRedo changed
    static void emitChanges(PDFScanPreparationSession* session, PDFInteger pageIndex, bool isMore, bool isUndoChanged);
};

void PDFScanPreparationSessionHelper::emitChanges(PDFScanPreparationSession* session, PDFInteger pageIndex, bool isMore, bool isUndoChanged)
{
    QPointer<PDFScanPreparationSession> self(session);
    if (pageIndex >= 0)
    {
        Q_EMIT session->pageChanged(qint64(pageIndex));
        if (!self)
        {
            return;
        }
    }
    if (isMore)
    {
        Q_EMIT session->pagesChanged();
        if (!self)
        {
            return;
        }
    }
    if (isUndoChanged)
    {
        Q_EMIT session->undoChanged();
    }
}

// -------------------------------------------------------------------------
// The session
// -------------------------------------------------------------------------

PDFScanPreparationSession::PDFScanPreparationSession(QObject* parent) :
    QObject(parent),
    m_data(std::make_unique<PDFScanPreparationSessionData>())
{
    // Children: each cancels its work when the session goes; a late result reaches nobody
    m_data->detectionRunner = new PDFOCRTaskRunner(this);
    m_data->previewRunner = new PDFOCRTaskRunner(this);
    connect(m_data->detectionRunner, &PDFOCRTaskRunner::finished, this, &PDFScanPreparationSession::onDetectionWorkFinished);
    connect(m_data->previewRunner, &PDFOCRTaskRunner::finished, this, &PDFScanPreparationSession::onPreviewWorkFinished);
}

PDFScanPreparationSession::~PDFScanPreparationSession()
{
    m_data->cancelWorks();
}

PDFOCRPartOutcome PDFScanPreparationSession::setRevision(PDFOCRRevisionEnvironmentPointer environment, const PDFOCRDocumentFacts& facts)
{
    if (!environment)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoDocumentText());
    }

    const bool couldUndo = canUndo() || canRedo();
    m_environment = environment;
    m_data->takeRevision(std::move(environment), facts, true);

    QPointer<PDFScanPreparationSession> self(this);
    Q_EMIT revisionChanged();
    if (self && couldUndo)
    {
        Q_EMIT undoChanged();
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFScanPreparationSession::setPreparedRevision(PDFOCRRevisionEnvironmentPointer environment, const PDFOCRDocumentFacts& facts)
{
    if (!environment)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoDocumentText());
    }

    // The prepared pages are the new originals: the session starts again
    const bool couldUndo = canUndo() || canRedo();
    m_environment = environment;
    m_data->takeRevision(std::move(environment), facts, false);

    QPointer<PDFScanPreparationSession> self(this);
    Q_EMIT revisionChanged();
    if (self && couldUndo)
    {
        Q_EMIT undoChanged();
    }
    return PDFOCRPartOutcome::done();
}

quint64 PDFScanPreparationSession::getRevision() const
{
    return m_data->revision;
}

PDFInteger PDFScanPreparationSession::getPageCount() const
{
    return PDFInteger(m_data->pages.size());
}

PDFScanPreparationDefaults PDFScanPreparationSession::getDefaults() const
{
    return m_data->defaults;
}

PDFOCRPartOutcome PDFScanPreparationSession::setDefaults(const PDFScanPreparationDefaults& defaults)
{
    if (!PDFScanPreparationDefaultsHelper::isValid(defaults))
    {
        return PDFOCRPartOutcome::refused(tr("A default value lies outside of its range."));
    }

    PDFScanPreparationSessionData* data = m_data.get();
    if (defaults == data->defaults)
    {
        return PDFOCRPartOutcome::done();
    }

    // The pages not edited yet take the new defaults and the proposals by the new minimum angle
    // (a change of the defaults is no undo step; linear in the pages)
    const bool isOddEvenChanged = defaults.isCropOddEven != data->defaults.isCropOddEven;
    data->defaults = defaults;
    ++data->generation;

    std::vector<PDFInteger> changedPages;
    for (size_t i = 0; i < data->pages.size(); ++i)
    {
        PDFScanPreparationSessionPage& page = data->pages[i];
        const PDFScanPreparationPageSettings before = page.settings;
        data->applyProposals(page);
        if (page.settings != before)
        {
            data->refreshPage(PDFInteger(i));
            changedPages.push_back(PDFInteger(i));
        }
    }
    if (isOddEvenChanged && !data->sameSizePages.empty())
    {
        data->isSameSizeDirty = true;
    }
    data->ensureSameSize(&changedPages);

    if (!changedPages.empty())
    {
        Q_EMIT pagesChanged();
    }
    return PDFOCRPartOutcome::done();
}

std::set<PDFInteger> PDFScanPreparationSession::getCheckedPages() const
{
    return m_data->checkedPages;
}

bool PDFScanPreparationSession::isPageChecked(PDFInteger pageIndex) const
{
    return m_data->checkedPages.count(pageIndex) > 0;
}

PDFOCRPartOutcome PDFScanPreparationSession::setCheckedPages(const std::set<PDFInteger>& pages)
{
    PDFScanPreparationSessionData* data = m_data.get();
    if (!data->environment)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoDocumentText());
    }
    for (const PDFInteger pageIndex : pages)
    {
        if (!data->isValidIndex(pageIndex))
        {
            return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoPageText(pageIndex));
        }
    }
    if (pages == data->checkedPages)
    {
        return PDFOCRPartOutcome::done();
    }

    // The median of the same size is taken over the checked pages: only a page of that mode,
    // whose check changed, changes it (linear in the two sets)
    if (!data->sameSizePages.empty())
    {
        std::vector<PDFInteger> difference;
        std::set_symmetric_difference(pages.cbegin(), pages.cend(), data->checkedPages.cbegin(), data->checkedPages.cend(), std::back_inserter(difference));
        data->isSameSizeDirty = data->isSameSizeDirty || std::any_of(difference.cbegin(), difference.cend(), [data](PDFInteger pageIndex) { return data->sameSizePages.count(pageIndex) > 0; });
    }

    data->checkedPages = pages;
    ++data->generation;
    std::vector<PDFInteger> changedPages;
    data->ensureSameSize(&changedPages);

    Q_EMIT pagesChanged();
    return PDFOCRPartOutcome::done();
}

PDFScanPreparationPageSettings PDFScanPreparationSession::getPageSettings(PDFInteger pageIndex) const
{
    return m_data->isValidIndex(pageIndex) ? m_data->pages[size_t(pageIndex)].settings : PDFScanPreparationPageSettings();
}

PDFOCRPartOutcome PDFScanPreparationSession::setPageSettings(PDFInteger pageIndex, const PDFScanPreparationPageSettings& settings)
{
    PDFScanPreparationSessionData* data = m_data.get();
    const PDFOCRPartOutcome basic = data->check(pageIndex, PDFScanPreparationPageSettings());
    if (!basic.isDone())
    {
        return basic;
    }

    bool isProposed = false;
    const PDFScanPreparationPageSettings next = data->prepareEdit(pageIndex, settings, &isProposed);
    const PDFOCRPartOutcome outcome = data->check(pageIndex, next);
    if (!outcome.isDone())
    {
        return outcome;
    }

    const bool couldUndo = canUndo();
    const bool couldRedo = canRedo();
    PDFScanPreparationUndoStep step;
    if (!data->setSettings(pageIndex, next, isProposed, &step))
    {
        return PDFOCRPartOutcome::done();
    }

    // O(1) plus the undo record (and the pages of the same size when their median changed)
    data->pushUndoStep(std::move(step));
    ++data->generation;
    std::vector<PDFInteger> otherPages;
    data->ensureSameSize(&otherPages);
    otherPages.erase(std::remove(otherPages.begin(), otherPages.end(), pageIndex), otherPages.end());

    PDFScanPreparationSessionHelper::emitChanges(this, pageIndex, !otherPages.empty(), couldUndo != canUndo() || couldRedo != canRedo());
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFScanPreparationSession::checkPageSettings(PDFInteger pageIndex, const PDFScanPreparationPageSettings& settings) const
{
    return m_data->check(pageIndex, settings);
}

PDFOCRPartOutcome PDFScanPreparationSession::copyToCheckedPages(PDFInteger sourcePage, PDFScanPreparationCopy what, int* changedPages, int* refusedPages)
{
    if (changedPages)
    {
        *changedPages = 0;
    }
    if (refusedPages)
    {
        *refusedPages = 0;
    }

    PDFScanPreparationSessionData* data = m_data.get();
    if (!data->environment)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoDocumentText());
    }
    if (!data->isValidIndex(sourcePage))
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoPageText(sourcePage));
    }

    const size_t targetCount = data->checkedPages.size() - (data->checkedPages.count(sourcePage) ? 1 : 0);
    if (targetCount == 0)
    {
        return PDFOCRPartOutcome::refused(tr("No other page is checked."));
    }

    // ONE pass over the checked pages, ONE undo step; a page that cannot take the values keeps its
    // own and is counted
    const bool couldUndo = canUndo();
    const bool couldRedo = canRedo();
    const PDFScanPreparationSessionPage source = data->pages[size_t(sourcePage)];
    int changed = 0;
    int refused = 0;
    PDFScanPreparationUndoStep step;
    for (const PDFInteger pageIndex : data->checkedPages)
    {
        if (pageIndex == sourcePage)
        {
            continue;
        }

        bool isProposed = false;
        const PDFScanPreparationPageSettings next = data->copyGroups(source, data->pages[size_t(pageIndex)], what, &isProposed);
        if (!data->check(pageIndex, next).isDone())
        {
            ++refused;
            continue;
        }
        if (data->setSettings(pageIndex, next, isProposed, &step))
        {
            ++changed;
        }
    }

    if (changedPages)
    {
        *changedPages = changed;
    }
    if (refusedPages)
    {
        *refusedPages = refused;
    }

    if (step.empty())
    {
        return PDFOCRPartOutcome::done();
    }

    data->pushUndoStep(std::move(step));
    ++data->generation;
    data->ensureSameSize(nullptr);
    PDFScanPreparationSessionHelper::emitChanges(this, -1, true, couldUndo != canUndo() || couldRedo != canRedo());
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFScanPreparationSession::resetPages(const std::vector<PDFInteger>& pages)
{
    PDFScanPreparationSessionData* data = m_data.get();
    if (!data->environment)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoDocumentText());
    }
    for (const PDFInteger pageIndex : pages)
    {
        if (!data->isValidIndex(pageIndex))
        {
            return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoPageText(pageIndex));
        }
    }

    // Back to the defaults and the proposals of the detection; ONE undo step
    const bool couldUndo = canUndo();
    const bool couldRedo = canRedo();
    PDFScanPreparationUndoStep step;
    for (const PDFInteger pageIndex : pages)
    {
        data->setSettings(pageIndex, data->getResetSettings(data->pages[size_t(pageIndex)]), true, &step);
    }
    if (step.empty())
    {
        return PDFOCRPartOutcome::done();
    }

    const PDFInteger onlyPage = step.size() == 1 ? step.front().pageIndex : -1;
    data->pushUndoStep(std::move(step));
    ++data->generation;
    std::vector<PDFInteger> otherPages;
    data->ensureSameSize(&otherPages);
    PDFScanPreparationSessionHelper::emitChanges(this, onlyPage, onlyPage < 0 || !otherPages.empty(), couldUndo != canUndo() || couldRedo != canRedo());
    return PDFOCRPartOutcome::done();
}

quint64 PDFScanPreparationSession::getSettingsGeneration() const
{
    return m_data->generation;
}

bool PDFScanPreparationSession::canUndo() const
{
    return !m_data->undoSteps.empty();
}

bool PDFScanPreparationSession::canRedo() const
{
    return !m_data->redoSteps.empty();
}

PDFOCRPartOutcome PDFScanPreparationSession::undo()
{
    PDFScanPreparationSessionData* data = m_data.get();
    if (data->undoSteps.empty())
    {
        return PDFOCRPartOutcome::refused(tr("There is nothing to undo."));
    }

    PDFScanPreparationUndoStep step = std::move(data->undoSteps.back());
    data->undoSteps.pop_back();
    data->restore(step, true);
    const PDFInteger onlyPage = step.size() == 1 ? step.front().pageIndex : -1;
    data->redoSteps.push_back(std::move(step));
    ++data->generation;

    std::vector<PDFInteger> otherPages;
    data->ensureSameSize(&otherPages);
    PDFScanPreparationSessionHelper::emitChanges(this, onlyPage, onlyPage < 0 || !otherPages.empty(), true);
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFScanPreparationSession::redo()
{
    PDFScanPreparationSessionData* data = m_data.get();
    if (data->redoSteps.empty())
    {
        return PDFOCRPartOutcome::refused(tr("There is nothing to redo."));
    }

    PDFScanPreparationUndoStep step = std::move(data->redoSteps.back());
    data->redoSteps.pop_back();
    data->restore(step, false);
    const PDFInteger onlyPage = step.size() == 1 ? step.front().pageIndex : -1;
    data->undoSteps.push_back(std::move(step));
    ++data->generation;

    std::vector<PDFInteger> otherPages;
    data->ensureSameSize(&otherPages);
    PDFScanPreparationSessionHelper::emitChanges(this, onlyPage, onlyPage < 0 || !otherPages.empty(), true);
    return PDFOCRPartOutcome::done();
}

PDFScanPreparationPageFacts PDFScanPreparationSession::getPageFacts(PDFInteger pageIndex) const
{
    return m_data->getFacts(pageIndex);
}

PDFScanPreparationForecast PDFScanPreparationSession::getForecast() const
{
    const PDFScanPreparationSessionData* data = m_data.get();
    PDFScanPreparationForecast forecast;
    if (!data->environment)
    {
        forecast.outcome = PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoDocumentText());
        return forecast;
    }

    // The kept counts: no walk over the pages
    const PDFScanPreparationCounts& counts = data->counts;
    forecast.outcome = PDFOCRPartOutcome::done();
    forecast.revision = data->revision;
    forecast.sourcePages = int(data->pages.size());
    forecast.outputPages = counts.outputPages;
    forecast.changedPages = counts.changed;
    forecast.checkedPages = int(data->checkedPages.size());
    forecast.straightenedPages = counts.straightened;
    forecast.splitPages = counts.split;
    forecast.croppedPages = counts.cropped;
    forecast.pagesWithWarnings = counts.withWarnings;
    forecast.changedPagesWithTextLayer = counts.changedWithLayer;

    auto warningCount = [&counts](PDFScanPreparationWarning warning)
    {
        const quint32 bit = quint32(warning);
        for (int i = 0; i < PDFScanPreparationCounts::WARNING_KINDS; ++i)
        {
            if (bit == (quint32(1) << i))
            {
                return counts.warnings[size_t(i)];
            }
        }
        return 0;
    };

    if (counts.changedWithLayer > 0)
    {
        forecast.warnings << tr("%Ln changed page(s) have a text layer from PDF4QT; you will be asked what to do with them on Prepare Pages.", nullptr, counts.changedWithLayer);
    }
    if (counts.changed > 0 && data->documentFacts.hasSignatures)
    {
        forecast.warnings << tr("The document is signed; the change of the pages invalidates the signatures.");
    }
    if (counts.changed > 0 && data->documentFacts.certificationPermissions != PDFOCRApplyProcessor::CertificationPermissions::NotCertified)
    {
        forecast.warnings << tr("The document is certified; the prepared document loses its certification and can be saved only as a copy.");
    }
    if (const int count = warningCount(PDFScanPreparationWarning::AnnotationsNotRotated))
    {
        forecast.warnings << tr("Annotations of %Ln straightened page(s) are not rotated.", nullptr, count);
    }
    if (const int count = warningCount(PDFScanPreparationWarning::TaggedPageNotSplit))
    {
        forecast.warnings << tr("%Ln page(s) of the structure tree cannot be split; they stay whole.", nullptr, count);
    }
    if (const int count = warningCount(PDFScanPreparationWarning::UnbalancedContent))
    {
        forecast.warnings << tr("%Ln page(s) cannot be straightened: their content is not balanced.", nullptr, count);
    }
    if (const int count = warningCount(PDFScanPreparationWarning::TextOutsideCrop))
    {
        forecast.warnings << tr("Text outside of the cropped area of %Ln page(s) stays in the file.", nullptr, count);
    }
    if (const int count = warningCount(PDFScanPreparationWarning::DetectionFailed))
    {
        forecast.warnings << tr("%Ln page(s) could not be rendered for the detection.", nullptr, count);
    }
    return forecast;
}

bool PDFScanPreparationSession::hasChanges() const
{
    return m_data->counts.changed > 0;
}

std::vector<PDFInteger> PDFScanPreparationSession::getChangedPagesWithTextLayer() const
{
    return std::vector<PDFInteger>(m_data->changedWithLayer.cbegin(), m_data->changedWithLayer.cend());
}

PDFOCRPartOutcome PDFScanPreparationSession::startDetection(const std::vector<PDFInteger>& pages)
{
    PDFScanPreparationSessionData* data = m_data.get();
    if (!data->environment)
    {
        return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoDocumentText());
    }
    if (data->isDetecting)
    {
        return PDFOCRPartOutcome::refused(tr("The detection runs already."));
    }
    if (pages.empty())
    {
        return PDFOCRPartOutcome::refused(tr("No page is chosen for the detection."));
    }

    // THE BOUND OF ONE CALL: more pages are refused with the reason, never truncated
    if (pages.size() > size_t(MAXIMUM_DETECTION_PAGES))
    {
        return PDFOCRPartOutcome::refused(tr("At most %1 pages are detected at once; %2 pages were asked for.").arg(MAXIMUM_DETECTION_PAGES).arg(qulonglong(pages.size())));
    }

    // The order of the caller (the current page first); a page given twice is detected once
    std::vector<char> isTaken(data->pages.size(), 0);
    std::vector<PDFInteger> uniquePages;
    uniquePages.reserve(pages.size());
    for (const PDFInteger pageIndex : pages)
    {
        if (!data->isValidIndex(pageIndex))
        {
            return PDFOCRPartOutcome::refused(PDFScanPreparationSessionData::getNoPageText(pageIndex));
        }
        if (!isTaken[size_t(pageIndex)])
        {
            isTaken[size_t(pageIndex)] = 1;
            uniquePages.push_back(pageIndex);
        }
    }

    // The work holds only its copies: the environment (it outlives the work), the pages, the
    // revision and the atomics of Stop
    std::shared_ptr<PDFScanPreparationDetectionShared> shared = std::make_shared<PDFScanPreparationDetectionShared>();
    data->detectionShared = shared;
    data->isDetecting = true;
    data->detectionTotal = int(uniquePages.size());

    const PDFOCRRevisionEnvironmentPointer environment = data->environment;
    const quint64 revision = data->revision;
    data->detectionRunner->start([environment, uniquePages = std::move(uniquePages), revision, shared](PDFOCRTaskControl* control) -> std::any
    {
        return PDFScanPreparationWorks::detect(environment, uniquePages, revision, shared, control);
    });
    return PDFOCRPartOutcome::done();
}

void PDFScanPreparationSession::stopDetection()
{
    // Returns at once: the work finishes the pages in work and gives the detected ones
    if (m_data->isDetecting && m_data->detectionShared)
    {
        m_data->detectionShared->isStopped.store(true, std::memory_order_release);
    }
}

bool PDFScanPreparationSession::isDetecting() const
{
    return m_data->isDetecting;
}

PDFScanPreparationDetectionProgress PDFScanPreparationSession::getDetectionProgress() const
{
    const PDFScanPreparationSessionData* data = m_data.get();
    PDFScanPreparationDetectionProgress progress;
    if (!data->isDetecting)
    {
        return progress;
    }

    progress.isRunning = true;
    progress.isStopping = data->detectionShared && data->detectionShared->isStopped.load(std::memory_order_acquire);
    progress.totalPages = data->detectionTotal;
    progress.finishedPages = int(qBound(qint64(0), data->detectionRunner->getDone(), qint64(data->detectionTotal)));
    progress.failedPages = data->detectionShared ? data->detectionShared->failedPages.load(std::memory_order_relaxed) : 0;
    return progress;
}

void PDFScanPreparationSession::onDetectionWorkFinished(int generation)
{
    PDFScanPreparationSessionData* data = m_data.get();
    if (!data->isDetecting || generation != data->detectionRunner->getGeneration())
    {
        return;
    }

    PDFScanPreparationDetectionBatch batch;
    if (const PDFScanPreparationDetectionBatch* result = data->detectionRunner->getResultOf<PDFScanPreparationDetectionBatch>())
    {
        batch = *result;
    }
    data->isDetecting = false;
    data->detectionTotal = 0;
    data->detectionShared.reset();

    std::vector<PDFInteger> deliveredPages;
    std::vector<PDFInteger> otherPages;
    if (batch.revision == data->revision)
    {
        data->foldDetection(batch, &deliveredPages, &otherPages);
    }

    // Everything is folded; the reports, each followed by a check of this and the revision
    QPointer<PDFScanPreparationSession> self(this);
    const quint64 revision = data->revision;
    for (const PDFInteger pageIndex : deliveredPages)
    {
        Q_EMIT pageChanged(qint64(pageIndex));
        if (!self)
        {
            return;
        }
        if (m_data->revision != revision)
        {
            break;
        }
    }
    if (!otherPages.empty() && m_data->revision == revision)
    {
        Q_EMIT pagesChanged();
        if (!self)
        {
            return;
        }
    }
    Q_EMIT detectionFinished();
}

PDFOCRPartOutcome PDFScanPreparationSession::requestPreview(PDFInteger pageIndex, QSize maximumSize)
{
    PDFScanPreparationSessionData* data = m_data.get();
    const PDFOCRPartOutcome basic = data->check(pageIndex, PDFScanPreparationPageSettings());
    if (!basic.isDone())
    {
        return basic;
    }
    if (maximumSize.width() <= 0 || maximumSize.height() <= 0)
    {
        return PDFOCRPartOutcome::refused(tr("The size of the preview is not valid."));
    }

    // At most MAXIMUM_PREVIEW_PIXELS per picture: a larger size is scaled down
    QSize size = maximumSize;
    const qint64 pixels = qint64(size.width()) * qint64(size.height());
    if (pixels > MAXIMUM_PREVIEW_PIXELS)
    {
        const double scale = std::sqrt(double(MAXIMUM_PREVIEW_PIXELS) / double(pixels));
        size = QSize(qMax(1, int(size.width() * scale)), qMax(1, int(size.height() * scale)));
    }

    const PDFScanPreparationSessionPage& page = data->pages[size_t(pageIndex)];
    PDFScanPreparationPreviewRequest request;
    request.revision = data->revision;
    request.generation = data->generation;
    request.pageIndex = pageIndex;
    request.firstOutputPage = data->getFirstOutputPage(pageIndex);
    request.outputs.assign(page.outputs.cbegin(), page.outputs.cbegin() + page.outputCount);
    request.layerAction = PDFScanPreparation::LayerAction::RemoveLayer;
    request.maximumSize = size;
    data->previewPage = pageIndex;
    data->previewGeneration = data->generation;

    // The newest request wins: the runner cancels the work of the older one
    const PDFOCRRevisionEnvironmentPointer environment = data->environment;
    data->previewRunner->start([environment, request](PDFOCRTaskControl* control) -> std::any
    {
        return PDFScanPreparationWorks::renderPreview(environment, request, control);
    });
    return PDFOCRPartOutcome::done();
}

void PDFScanPreparationSession::cancelPreview()
{
    m_data->previewRunner->cancel();
}

void PDFScanPreparationSession::onPreviewWorkFinished(int generation)
{
    PDFScanPreparationSessionData* data = m_data.get();
    if (generation != data->previewRunner->getGeneration())
    {
        return;
    }

    PDFScanPreparationPreview preview;
    if (const PDFScanPreparationPreview* result = data->previewRunner->getResultOf<PDFScanPreparationPreview>())
    {
        preview = *result;
    }
    else
    {
        // The work ended by an exception
        preview.revision = data->revision;
        preview.generation = data->previewGeneration;
        preview.pageIndex = data->previewPage;
        preview.outcome = PDFOCRPartOutcome::failed(data->previewRunner->getErrorText());
    }

    // A late result of another revision reaches nobody
    if (preview.revision != data->revision || preview.outcome.status == PDFOCRPartStatus::Canceled)
    {
        return;
    }
    Q_EMIT previewFinished(preview);
}

PDFScanPreparationToolPlan PDFScanPreparationSession::createPlan(PDFScanPreparation::LayerAction layerAction) const
{
    const PDFScanPreparationSessionData* data = m_data.get();
    PDFScanPreparationToolPlan plan;
    if (!data->environment || data->counts.changed == 0)
    {
        return plan;
    }

    // The output pages of every page in their order (linear in the pages); the answer of the
    // question -ocr-layer for every changed page (PDFScanPreparation::apply asks it only for a
    // page with the layer). R13d-2: the plan says what is written - with Skip a changed page with
    // the layer has its single unchanged output page (and is one of the skipped pages), so
    // hasSplitPage and the permissions of the run are those of the write. R13d-5: the changed pages
    // whose detection found text (the rule of the warning TextOutsideCrop).
    plan.ticket.revision = data->revision;
    plan.ticket.document = data->environment->getDocumentPointer();
    plan.plan.pages.reserve(size_t(data->counts.outputPages));
    for (size_t i = 0; i < data->pages.size(); ++i)
    {
        const PDFScanPreparationSessionPage& page = data->pages[i];
        const bool hasLayer = page.facts.warnings & quint32(PDFScanPreparationWarning::OwnTextLayer);
        if (layerAction == PDFScanPreparation::LayerAction::Skip && hasLayer)
        {
            plan.plan.pages.push_back(PDFScanPreparation::OutputPage{ PDFInteger(i), QRectF(), 0.0, QRectF() });
            plan.skippedPages.push_back(PDFInteger(i));
            continue;
        }

        plan.plan.pages.insert(plan.plan.pages.end(), page.outputs.cbegin(), page.outputs.cbegin() + page.outputCount);
        if (layerAction == PDFScanPreparation::LayerAction::RemoveLayer && page.facts.isChanged)
        {
            plan.plan.layerActions.emplace_hint(plan.plan.layerActions.end(), PDFInteger(i), PDFScanPreparation::LayerAction::RemoveLayer);
        }
        if (page.facts.warnings & quint32(PDFScanPreparationWarning::TextOutsideCrop))
        {
            plan.textPages.push_back(PDFInteger(i));
        }
    }
    return plan;
}

void PDFScanPreparationSession::cancel()
{
    m_data->cancelWorks();
}

bool PDFScanPreparationSession::isRunning() const
{
    return m_data->isDetecting || m_data->previewRunner->isRunning();
}

}   // namespace pdf

#include "moc_pdfscanpreparationsession.cpp"
