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

#ifndef PDFSCANPREPARATIONSESSION_H
#define PDFSCANPREPARATIONSESSION_H

#include "pdfglobal.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"
#include "pdfscanpreparation.h"

#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace pdf
{

class PDFScanPreparationSessionData;

/// The settings of one page of Prepare Scanned Pages: what the right panel edits (frames
/// convert-prepare-scans, -split, -menus). Lengths are points of the visible page (the crop box
/// turned by /Rotate, the origin in its top left corner - the coordinates of PDFScanPreparation);
/// the panel shows millimeters.
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationPageSettings
{
    enum class SplitMode
    {
        None,
        SideBySide,         ///< "Two pages side by side"
        OneAboveAnother     ///< "Two pages one above another"
    };

    enum class CropMode
    {
        None,
        Automatic,          ///< "Automatic to content" - needs the detection
        Manual,             ///< "Manual" - the green handles; not for a split page
        SameSize            ///< "Same size on all pages"
    };

    // ---- Straighten
    bool isDeskewOn = false;        ///< "Straighten the page"
    double deskewAngle = 0.0;       ///< "Angle" in degrees: positive = the lines descend to the right; the content is rotated by the opposite angle
    bool isDeskewEdited = false;    ///< The user set the switch or the angle: a detection never overwrites them

    // ---- Split
    SplitMode splitMode = SplitMode::None;
    double splitPosition = 0.0;     ///< "Position": from the left (side by side) or from the top
    double gutterWidth = 0.0;       ///< "Gutter": the band around the line that is left out of both pages
    bool isSecondFirst = false;     ///< "Order": false = "Left page first" (the top one), true = the right (bottom) page first
    bool isSplitEdited = false;

    // ---- Crop
    CropMode cropMode = CropMode::None;
    double cropMargin = 0.0;        ///< "Margin" around the content (Automatic, SameSize)
    QRectF manualCrop;              ///< CropMode::Manual
    bool isCropEdited = false;

    bool operator==(const PDFScanPreparationPageSettings&) const = default;
};

/// The defaults a new page starts with and the values the tool remembers (inventory 4.3). Stored
/// by the page of the tool as ONE JSON object (PDFOCRSettings::readObject / writeObject, scope
/// PDFOCRSettings::SCOPE_PREPARE_SCANS, name STORAGE_NAME); the settings of the pages are never
/// stored.
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationDefaults
{
    static constexpr const char* STORAGE_NAME = "defaults";

    double deskewMinimum = 0.1;     ///< "Ignore angles below", degrees: 0 to MAXIMUM_DESKEW_MINIMUM
    PDFScanPreparationPageSettings::CropMode cropMode = PDFScanPreparationPageSettings::CropMode::None;    ///< Never Manual (it is a rectangle of one page)
    double cropMargin = 14.173;     ///< 5 mm
    bool isCropOddEven = false;     ///< "Separate for odd and even pages" (SameSize)
    double gutterWidth = 0.0;
    bool isSecondFirst = false;
    bool isGridShown = false;       ///< "Grid 10 mm"
    double gridSpacing = 28.346;    ///< 10 mm

    static constexpr double MAXIMUM_DESKEW_MINIMUM = 2.0;

    QJsonObject toJson() const;

    /// LOAD RULE (a stored value is untrusted): a missing value, a value of another type, a number
    /// that is not finite or lies outside of its range gives the default of that field alone; a
    /// stored crop mode Manual is read as None
    static PDFScanPreparationDefaults fromJson(const QJsonObject& object);

    bool operator==(const PDFScanPreparationDefaults&) const = default;
};

/// A warning of a page (the tag "⚠" of its row, the column Warnings of the table view)
enum class PDFScanPreparationWarning
{
    OwnTextLayer        = 0x0001,   ///< "Text layer from PDF4QT": the question of the frame -ocr-layer
    TaggedPageNotSplit  = 0x0002,   ///< A page of the structure tree cannot be split
    UnbalancedContent   = 0x0004,   ///< The content cannot be wrapped: the page is not straightened
    TextOutsideCrop     = 0x0008,   ///< Text outside of the cropped area stays in the file
    AnnotationsNotRotated = 0x0010, ///< "Annotations are not rotated"
    DetectionFailed     = 0x0020    ///< The page could not be rendered for the detection
};

/// What the session knows about one page: the detection (PDFScanPreparation::PageAnalysis without
/// its ink mask) and what the settings of now make of the page. Plain data, kept per page.
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationPageFacts
{
    PDFInteger pageIndex = -1;
    QSizeF visibleSize;             ///< Known without a detection

    // ---- The detection
    bool isDetected = false;
    PDFOCRPageContentClass contentClass = PDFOCRPageContentClass::Unknown;  ///< The column Class
    bool isScan = false;
    double detectedSkew = 0.0;      ///< Degrees
    double skewConfidence = 0.0;    ///< 0 - 100
    QRectF contentRect;             ///< The ink of the page; empty = none
    std::optional<PDFScanPreparation::GutterCandidate> gutterSideBySide;
    std::optional<PDFScanPreparation::GutterCandidate> gutterOneAboveAnother;

    // ---- What the settings make of the page
    bool isChanged = false;         ///< The output pages differ from the page as it is
    bool isStraightened = false;
    bool isSplit = false;
    bool isCropped = false;
    int outputPageCount = 1;        ///< 1 or 2
    PDFInteger firstOutputPage = -1;    ///< "Output page 5": the index of its first output page in the prepared document
    QRectF outputRects[2];          ///< The visible rectangles of the output pages (the green rectangle; its size is the chip "198 × 285 mm")
    quint32 warnings = 0;           ///< PDFScanPreparationWarning values

    /// R13a-14: why the detection of the page knows less than it could, one sentence of the core
    /// (plain text; empty = nothing to say): a page larger than the bound of its mask was not
    /// analyzed (with DetectionFailed); a page with a /UserUnit above 1 has no content rectangle, so
    /// Automatic and Same size crop nothing
    QString detectionNote;
};

/// What Prepare Scanned Pages would do, as data of its panel
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationForecast
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O8
    quint64 revision = 0;
    int sourcePages = 0;
    int outputPages = 0;            ///< A split page makes two
    int changedPages = 0;
    QStringList warnings;           ///< Each one sentence (a page with an own text layer, a page with vector content, ...)

    // Stage O8 (K12): the summary of the right panel and the header of the left one, kept by the
    // session and changed with the page that changed - never counted over all pages per change
    int checkedPages = 0;
    int straightenedPages = 0;
    int splitPages = 0;
    int croppedPages = 0;
    int pagesWithWarnings = 0;
    int changedPagesWithTextLayer = 0;      ///< The callout of the frame convert-prepare-scans and the question of -ocr-layer

    /// "Prepare Pages" is enabled
    bool canPrepare() const { return outcome.isDone() && changedPages > 0; }
};

/// The progress of "Detect on checked" as values, polled by the page (frame -detecting)
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationDetectionProgress
{
    bool isRunning = false;
    bool isStopping = false;
    int totalPages = 0;
    int finishedPages = 0;          ///< "Stop (31/48)"
    int failedPages = 0;
};

/// The pictures of the result view of one page (frame -result): "Rendered from the really
/// prepared document"
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationPreview
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O8; Failed with the reason of the render
    quint64 revision = 0;
    quint64 generation = 0;         ///< getSettingsGeneration at the request: a preview of older settings is not shown
    PDFInteger pageIndex = -1;
    std::vector<QImage> images;     ///< One or two output pages, in their order
    PDFInteger firstOutputPage = -1;
};

/// What of the settings of the current page is copied to the checked pages (frame -menus,
/// "Copy to checked")
enum class PDFScanPreparationCopy
{
    Straightening,  ///< "Angle and the switch of this page"
    Split,          ///< "Mode, position, gutter and order"
    Crop,           ///< "Mode and margin"
    All             ///< "All settings"
};

/// THE SESSION OF PREPARE SCANNED PAGES WITHOUT WIDGETS (requirement W20). BUILT BY STAGE O8
/// (the tool Prepare Scanned Pages, a tool of its own with its own page); until then every request
/// answers NotBuilt. A SEPARATE class from the parts of Recognize Text: it shares with them only
/// the revision environment, the task runner and the storage (PDFOCRSettings::SCOPE_PREPARE_SCANS).
///
/// What it holds for the held revision: the settings of every page with the flag "edited by the
/// user" (a proposal never overwrites an edited value); the proposals of the detection (skew with
/// the minimum angle, orientation with the confidence 30, split, crop) computed by ONE asynchronous
/// work that fans out over the pages by PDFExecutionPolicy; the rule "same size" (the median per
/// odd / even output page); the output pages; the forecast with its warnings; the render of one
/// result page (bounded by PDFOCRPagePreparer::DefaultMaximumPixels, cancelable, the newest request
/// wins).
///
/// The writing is a run of the core tool of Prepare Scanned Pages through the shell with a plan
/// and a ticket of the held revision (as PDFDocumentToolOcr does); the decision about an own text
/// layer of a changed page is an input of the plan, never a question.
///
/// Reports: its signals, each emitted last. Never a wait. Thread: the thread of the owner (GUI).
/// Bounds: the per-page settings and facts are linear in the pages (plain values, and one ink
/// mask of at most MAXIMUM_MASK_BYTES per detected page - see the detection).
///
/// THE CONTRACT OF STAGE O8 (K12; package PREPCORE builds exactly this and asks nobody; PREPPAGE
/// and PREPVIEWS call it). The functions are virtual so that the tests of the two GUI packages,
/// built at the same time, can put a scripted session in its place; the application always uses
/// this class.
///
/// WHAT THE OLD CORE GIVES (pdfscanpreparation.h, called and not rewritten): analyzePage (the
/// class of the page, the skew with its confidence, the rectangle of the ink with its mask at 25
/// DPI, the two gutter candidates; one raster at AnalysisDpi = 100 bounded by
/// PDFOCRPagePreparer::DefaultMaximumPixels, cancelable), computeSplit, computeContentCrop,
/// createIdentityPlan, isSourceChanged, getChangedPagesWithOCRLayer, apply. WHAT IS MISSING THERE
/// and is built here: the per-page settings with their edited flags, the proposals, the rule of the
/// same size, the copy and the reset, the counts, the undo, the preview and the bounds of a plan.
///
/// THE PAGES. setRevision keeps the settings and the facts of the pages that still exist BY THEIR
/// INDEX only when the new revision has the same page count and is not the own write (after the
/// own write the session starts again: the prepared pages are the new originals); otherwise
/// everything is dropped. A KEPT PAGE MUST BE THE SAME PAGE (R13a-7): its identity - the page
/// object, its MediaBox and CropBox, its /Rotate, its /Contents and the stored byte size of each of
/// its content streams (R13d-6; a few values of the page, nothing is decoded or hashed; the tool has
/// no fingerprints of its own: a stream of an array of streams rewritten in place under its object
/// number with the SAME size is not seen) - is the one of the page of that index
/// before; a page that differs (pages reordered, a page replaced, rotated, cropped or with a new
/// content by another tool) starts again with the defaults, without its detection and its mask.
/// Every kept page is checked again against the page of now (the check of setPageSettings) and gets
/// the defaults when it fails; the marker of an own text layer is always the one of the revision of
/// now.
///
/// THE DETECTION ("Detect on checked", frame -detecting): startDetection takes the pages (the page
/// of the tool gives the checked ones, the current page first) and runs ONE work off the thread that
/// fans out over them by PDFExecutionPolicy - never more than MAXIMUM_DETECTION_PAGES pages per
/// call (a document of more pages is detected in several calls by the page of the tool, which shows
/// one progress), one raster per page in work at a time per thread, each bounded as analyzePage
/// bounds it. The ink mask of a page (25 DPI, 1 bit) is kept for the automatic crop: at most
/// MAXIMUM_MASK_BYTES per page - a page whose mask would be larger is NOT ANALYZED AT ALL
/// (DetectionFailed, and its facts say why in detectionNote: the old analysis would allocate its
/// cells before anything could be dropped; R13a-14), a page with a /UserUnit above 1 keeps no mask
/// and no content rectangle (its detectionNote says that Automatic and Same size crop nothing);
/// all masks together at most MAXIMUM_MASKS_BYTES - past it the masks of the pages
/// detected first are dropped (their pages crop by the content rectangle). stopDetection returns
/// at once ("Stop keeps the detected values": the pages finished stay detected). The results are
/// folded in this thread, page by page, each with pageChanged; detectionFinished last. A new
/// revision cancels the work and drops a late result. The progress is getDetectionProgress
/// (values, polled).
///
/// THE PROPOSALS (inventory SP04; a value the user edited is never touched): a scan with balanced
/// content, a skew confidence of at least PROPOSAL_CONFIDENCE and an angle of at least the
/// minimum of the defaults gets isDeskewOn with the detected angle rounded to ANGLE_STEP; a page
/// whose split mode is not None takes the gutter candidate of that mode with a confidence of at
/// least PROPOSAL_CONFIDENCE, else the middle of the page.
///
/// THE EDITS. setPageSettings checks and bounds every value (refused with the reason, nothing
/// clamped silently): the angle finite and within +-PDFScanPreparation::MaximumDeskewAngle; the
/// split line at least MINIMUM_EDGE points from both edges; the gutter 0 to MAXIMUM_GUTTER and
/// narrower than the page; the margin 0 to MAXIMUM_MARGIN; a manual crop finite, inside of the page
/// and at least MINIMUM_CROP points wide and high; Manual refused for a split page. It sets the
/// edited flag of the group that changed. copyToCheckedPages copies the group of the frame -menus
/// from one page to the checked pages (the same rules; a page that cannot take a value keeps its
/// own and is counted). resetPages puts pages back to the defaults and their proposals. Each of the
/// three is ONE undo step of the session (undo / redo: at most MAXIMUM_UNDO_STEPS steps, each
/// keeps only the settings of the pages it changed); a detection is no undo step and clears
/// nothing.
///
/// THE SAME SIZE (inventory SP07): the size of the crop of a page in the mode SameSize is the
/// median of the content sizes of all checked pages in that mode, apart for odd and even OUTPUT
/// pages when the defaults say so. Kept; made again only when the content rectangle, the mode, the
/// split or the check of such a page changed - then once, O(n log n), at the next read.
///
/// THE COUNTS AND THE FACTS: getPageFacts is kept per page and made again for the page that
/// changed (and for the pages of SameSize when their median changed); getForecast is kept and
/// changed by the difference of the page that changed. firstOutputPage is a prefix sum kept the
/// same way (made again from the first changed page on, at the next read). No call here walks all
/// pages unless the pages themselves changed.
///
/// THE PREVIEW (frame -result): requestPreview renders the output pages of ONE source page from
/// the prepared document - PDFScanPreparation::apply of a plan that changes only that page, then
/// the render of its one or two pages - in one work off the thread; at most MAXIMUM_PREVIEW_PIXELS
/// pixels per picture; the newest request wins and a late one is dropped; previewReady(preview)
/// last. A changed page with a text layer from PDF4QT IS SHOWN AS PREPARED WITH ITS LAYER REMOVED
/// (LayerAction::RemoveLayer, R13a-14), whatever the answer of the question -ocr-layer will be: with
/// the answer Skip such a page is written as it is, not as the preview shows it - the page of the
/// tool says so on such a page (OwnTextLayer of its facts).
///
/// THE WRITE (button Prepare Pages): createPlan makes the immutable plan of ONE run with the
/// ticket of the held revision: at most two output pages per source page, the pages in their order,
/// every number checked (PDFScanPreparationToolPlan::isValid), the answer of the question of the
/// frame -ocr-layer for every changed page with a text layer from PDF4QT. The page hands it to the
/// shell as PDFDocumentToolPrepareScans (pdfdocumenttool_preparescans.h says what is written, with
/// the clauses of ISO 32000-2). The permissions and the answers for a signed, certified or PDF/A
/// document are those of the tool - the session has no gate of its own except "nothing changed".
///
/// PAGES WITH A TEXT LAYER FROM PDF4QT AND A SAVED PROJECT (frame -ocr-layer): the changed pages
/// with the layer are getChangedPagesWithTextLayer (PDFScanPreparation::getChangedPagesWithOCRLayer
/// of the plan). The answer is one value for all of them: Skip (the pages stay as they are) or
/// RemoveLayer (their layer is removed and the pages are changed). NOTHING of Recognize Text is
/// told: a prepared page has another content, so its fingerprint (PDFOCRPagePreparer::
/// computePageFingerprint) is another one - a result of Recognize Text of that page, in the open
/// tool or in a project file, is outdated by the rule stage O2 has (PDFOCRDocumentState: Changed,
/// never written; a project opens it "for review and export only", frame convert-ocr-project-
/// mismatch) and the page is recognized again. A page that was SPLIT is two pages with new
/// contents: its old result matches neither and is parked.
///
/// LEAVING: hasChanges() - a page differs from the page as it is; the page of the tool asks before
/// it drops them (the shell's close question).
class PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationSession : public QObject
{
    Q_OBJECT

public:
    explicit PDFScanPreparationSession(QObject* parent);
    virtual ~PDFScanPreparationSession() override;

    static constexpr int MAXIMUM_DETECTION_PAGES = 2000;
    static constexpr qint64 MAXIMUM_MASK_BYTES = qint64(1) << 20;
    static constexpr qint64 MAXIMUM_MASKS_BYTES = qint64(256) << 20;
    static constexpr qint64 MAXIMUM_PREVIEW_PIXELS = qint64(16) << 20;
    static constexpr int MAXIMUM_UNDO_STEPS = 100;
    static constexpr double PROPOSAL_CONFIDENCE = 30.0;
    static constexpr double ANGLE_STEP = 0.05;
    static constexpr double MINIMUM_EDGE = 1.0;         ///< Points: the split line from an edge of the page
    static constexpr double MINIMUM_CROP = 5.0;         ///< Points: the smallest crop
    static constexpr double MAXIMUM_GUTTER = 566.93;    ///< 200 mm
    static constexpr double MAXIMUM_MARGIN = 283.46;    ///< 100 mm

    // ------------------------------------------------------------------ the revision

    /// A new revision of the document (see the class: what is kept). \p facts are the permissions
    /// and the signatures of the tab (the callout of the frame convert-prepare-scans).
    virtual PDFOCRPartOutcome setRevision(PDFOCRRevisionEnvironmentPointer environment, const PDFOCRDocumentFacts& facts);

    /// The revision of the own write was taken by the tab: the session starts again on it
    virtual PDFOCRPartOutcome setPreparedRevision(PDFOCRRevisionEnvironmentPointer environment, const PDFOCRDocumentFacts& facts);

    virtual quint64 getRevision() const;
    virtual PDFInteger getPageCount() const;
    const PDFOCRRevisionEnvironmentPointer& getEnvironment() const { return m_environment; }

    // ------------------------------------------------------------------ defaults, checked pages

    virtual PDFScanPreparationDefaults getDefaults() const;

    /// The defaults of the pages not edited yet and of the next start (the page of the tool stores
    /// them); a value outside of its range is refused
    virtual PDFOCRPartOutcome setDefaults(const PDFScanPreparationDefaults& defaults);

    virtual std::set<PDFInteger> getCheckedPages() const;
    virtual bool isPageChecked(PDFInteger pageIndex) const;
    virtual PDFOCRPartOutcome setCheckedPages(const std::set<PDFInteger>& pages);

    // ------------------------------------------------------------------ the settings of a page

    virtual PDFScanPreparationPageSettings getPageSettings(PDFInteger pageIndex) const;
    virtual PDFOCRPartOutcome setPageSettings(PDFInteger pageIndex, const PDFScanPreparationPageSettings& settings);

    /// The check of setPageSettings alone, while the user drags a handle or the split line
    virtual PDFOCRPartOutcome checkPageSettings(PDFInteger pageIndex, const PDFScanPreparationPageSettings& settings) const;

    /// \p changedPages (may be nullptr) gets the count of the pages that took the values,
    /// \p refusedPages the count of those that kept their own
    virtual PDFOCRPartOutcome copyToCheckedPages(PDFInteger sourcePage, PDFScanPreparationCopy what, int* changedPages, int* refusedPages);
    virtual PDFOCRPartOutcome resetPages(const std::vector<PDFInteger>& pages);

    /// Grows with every change of a setting, of the defaults and of the checked pages
    virtual quint64 getSettingsGeneration() const;

    virtual bool canUndo() const;
    virtual bool canRedo() const;
    virtual PDFOCRPartOutcome undo();
    virtual PDFOCRPartOutcome redo();

    // ------------------------------------------------------------------ what the pages are

    virtual PDFScanPreparationPageFacts getPageFacts(PDFInteger pageIndex) const;
    virtual PDFScanPreparationForecast getForecast() const;

    /// A page differs from the page as it is (the leave of the tool asks)
    virtual bool hasChanges() const;

    /// The changed pages with a text layer from PDF4QT, ascending (the question of -ocr-layer)
    virtual std::vector<PDFInteger> getChangedPagesWithTextLayer() const;

    // ------------------------------------------------------------------ the detection

    virtual PDFOCRPartOutcome startDetection(const std::vector<PDFInteger>& pages);
    virtual void stopDetection();
    virtual bool isDetecting() const;
    virtual PDFScanPreparationDetectionProgress getDetectionProgress() const;

    // ------------------------------------------------------------------ the preview, the write

    /// \p maximumSize in device pixels (bounded by MAXIMUM_PREVIEW_PIXELS)
    virtual PDFOCRPartOutcome requestPreview(PDFInteger pageIndex, QSize maximumSize);
    virtual void cancelPreview();

    /// The plan of one run (see the class); not valid (PDFScanPreparationToolPlan::isValid) when
    /// nothing changes or the session has no revision. \p layerAction is the answer for every
    /// changed page with a text layer from PDF4QT: with Skip such a page has its single unchanged
    /// output page in the plan and is one of its skippedPages (R13d-2: the plan is what is written,
    /// so its hasSplitPage is the rule of Assemble); textPages are the changed pages with the
    /// warning TextOutsideCrop (R13d-5).
    virtual PDFScanPreparationToolPlan createPlan(PDFScanPreparation::LayerAction layerAction) const;

    /// Cancels the detection and the preview and drops their late results (the retire hook of the
    /// page of the tool); returns at once, emits nothing
    virtual void cancel();

    /// A detection or a preview runs
    virtual bool isRunning() const;

    /// R13a-14: the sentences of PDFScanPreparationPageFacts::detectionNote - a page larger than the
    /// bound of its mask, a page with a /UserUnit above 1
    static QString getTooLargeDetectionText();
    static QString getUserUnitDetectionText();

Q_SIGNALS:
    /// A new revision is held (setRevision, setPreparedRevision)
    void revisionChanged();

    /// The settings or the facts of one page changed
    void pageChanged(qint64 pageIndex);

    /// More pages changed at once (a copy, a reset, an undo, the checked pages, the defaults)
    void pagesChanged();

    /// The detection has ended (also stopped): emitted once per started detection, last
    void detectionFinished();

    /// The preview of the last request
    void previewFinished(const pdf::PDFScanPreparationPreview& preview);

    /// canUndo or canRedo changed
    void undoChanged();

private:
    /// The work of the detection has returned (PDFOCRTaskRunner::finished)
    void onDetectionWorkFinished(int generation);

    /// The work of the preview has returned
    void onPreviewWorkFinished(int generation);

    PDFOCRRevisionEnvironmentPointer m_environment;
    std::unique_ptr<PDFScanPreparationSessionData> m_data;  ///< The pages, the counts, the undo and the works (pdfscanpreparationsession.cpp)
};

}   // namespace pdf

#endif // PDFSCANPREPARATIONSESSION_H
