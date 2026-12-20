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

#ifndef PDFOCRREGIONEDITS_H
#define PDFOCRREGIONEDITS_H

#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"
#include "pdfocrreviewedits.h"

#include <QCoreApplication>
#include <QRectF>
#include <QStringList>

#include <optional>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;

/// The own settings of a page as the dialog "Page N settings" has them (frames
/// convert-ocr-page-exception and -page-exception-menus): each value is either the common one (no
/// value here: the first row "Common settings (…)" of its list) or the page's own.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRPageSettings
{
    std::optional<QStringList> languages;   ///< In the order of importance; never an empty list
    std::optional<PDFOCRLayout> layout;
    std::optional<int> rotation;            ///< 0, 90, 180, 270
    bool recognizeIfBlank = false;          ///< "Recognize this page even if blank"

    bool isEmpty() const { return !languages && !layout && !rotation && !recognizeIfBlank; }

    bool operator==(const PDFOCRPageSettings&) const = default;
};

/// Two regions of a page that stop a run (frame convert-ocr-regions-overlap): what the canvas
/// draws (the red dashed box) and what "Show on the page" selects
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRegionOverlap
{
    int firstRegionId = 0;
    int secondRegionId = 0;
    QRectF rect;                ///< The common area, canonical page space

    bool operator==(const PDFOCRRegionOverlap&) const = default;
};

/// What "Apply to Checked Pages" of the perspective did (frame convert-ocr-perspective: "Used for
/// 12 pages, 2 of a different size skipped.")
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRPerspectiveCopy
{
    PDFOCRPartOutcome outcome;  ///< Refused: the source page has no valid corners, or it cannot be read
    int changedPages = 0;       ///< Checked pages that got the corners (the source page is not counted)
    int differentPages = 0;     ///< Checked pages of another crop box or rotation: left as they are
    int refusedPages = 0;       ///< Checked pages that cannot be changed now (in the running job)
};

/// THE EDITS OF THE REGIONS, OF THE PAGE EXCEPTIONS AND OF THE PERSPECTIVE (requirement W17,
/// regions), built by stage O4 (K11). A value over the state: made where it is needed
/// (PDFOCRRegionEdits(state)), it keeps nothing. The packages of stage O4 (the regions on the
/// canvas, the dialog of a region, the dialog of a page, the corners of the perspective) call it
/// and keep no rule of their own beside it.
///
/// THE GUARD OF THE REGIONS: getRegionEditGuard(page) is the ONE answer to "may the regions of
/// this page be edited now". It is the guard of the review (PDFOCRReviewEdits::getPageEditRefusal)
/// with one difference: a page WITHOUT a result may get regions (they are drawn before the first
/// recognition). So it is Refused with the reason while the text layer is written or a recognition
/// stops (every page), while the page is in the job of the run or of the rerun
/// (PDFOCRDocumentState::isPageInWork: a run takes the regions of its pages when it starts, and
/// the result of the job replaces the record), while its result waits for the fingerprint of its
/// page (Pending) and for good while its result is outdated (Changed: the regions belong to the
/// record, which follows another content; the step of such an edit could never be undone -
/// PDFOCRReviewEdits drops the steps of an outdated record). A refusal is never silent: the caller
/// shows the reason.
///
/// THE REGIONS: addRegion, changeRegion, removeRegion and createRegionsFromBlocks ask the guard,
/// check the region (checkRegion) and are then ONE edit of PDFOCRSession = ONE undo step each (the
/// Undo of the tool, PDFOCRReviewEdits::undo). What is checked, because the session does not:
///   - the rectangle is finite and is CLIPPED to the crop box of the page; what is left is at
///     least MinimumRegionSize points wide and high;
///   - at most PDFOCRValidator::MaximumRegionsPerPage regions per page;
///   - the name: at most MaximumRegionNameLength characters of valid text;
///   - the own settings: at most PDFOCRConfiguration::MaximumLanguageCount languages, each a valid
///     identifier; the layout one of PDFOCRConfiguration::getLayouts or -1; the rotation 0, 90,
///     180, 270 or -1; the reading order 0 (= after the last one) to MaximumRegionOrder.
/// A change that changes nothing is Done without an undo step. An edit of a page WITH a result
/// changes its record: the results are unapplied and the work is unsaved again
/// (PDFOCRDocumentState), as after every edit of the review.
///
/// THE CONFLICTS (frame convert-ocr-regions-overlap): getRegionConflicts(page) forwards THE RULE
/// OF THE PLANNER, which stops a run (PDFOCRRunPlanner::plan, PDFOCRRunPlan::regionConflicts:
/// overlapping regions to recognize with different own settings) - the sentence is the planner's.
/// getRegionOverlaps(page) gives the same pairs as data for the canvas (at most MaximumOverlaps,
/// in the order of the left edges): the same condition applied to every pair, pinned against the
/// planner by a row (the planner's own function is not public).
///
/// THE PAGE EXCEPTION (frames convert-ocr-pages-context, -page-exception, -page-exception-menus):
/// the values are the PDFOCRPageOverride of the session and the blank switch of the record of the
/// page; getPageSettings / setPageSettings read and write what the dialog shows and keep the rest
/// of the override (the perspective, and the values of an old project the dialog does not have:
/// resolution, automatic orientation, deskew). isPageExceptionOn(page) = the page has an own value
/// (the tag of its row, "Use common settings" enabled) - the perspective is not one of them (its
/// own tag). setPageExceptionOn(page, true) makes the common values of now the page's own
/// (languages, layout, rotation), so the page is an exception with values equal to the common
/// ones; (page, false) is clearPageSettings ("Use common settings": every own value but the
/// perspective goes). NOT undo steps: they are settings, as the common settings are (the history of
/// the session holds page records). They apply to the next run. Guard: getPageSettingsGuard -
/// refused while the text layer is written, a recognition stops, or the page is in the job.
///
/// THE PERSPECTIVE (frame convert-ocr-perspective): validatePerspective(page, corners) is the rule
/// of the page preparer (PDFOCRPagePreparer::validatePerspective: finite, convex, no sharp angle,
/// at least a fifth of the page) and the four corners inside of the crop box of the page (with
/// PerspectiveTolerance points), and (J-3) the corrected image at most MaximumPerspectiveScale times
/// the pixels of the raster of the page; setPerspective stores validated corners into the override of the
/// page, clearPerspective removes them ("Reset Corners", the check box switched off);
/// copyPerspective(source) gives the corners of the source page to every CHECKED page of the same
/// crop box and rotation, counts the pages changed, of another size and refused (in the job).
/// Linear in the checked pages; no undo step.
///
/// Thread: the thread of the state (GUI). No thread of its own, no question, no file.
/// Bounds: the guards are constant; an edit of a region is linear in the regions and the words of
/// ONE page (the session copies the record for its undo step and marks the words over excluded
/// regions); getRegionConflicts and getRegionOverlaps sort the regions of one page and compare
/// each with the regions that still reach its left edge (worst case quadratic in the regions of
/// ONE page, at most PDFOCRValidator::MaximumRegionsPerPage, as the planner); copyPerspective is
/// linear in the checked pages. Nothing here is linear in the pages or the words of the document.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRegionEdits
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFOCRRegionEdits)

public:
    explicit PDFOCRRegionEdits(PDFOCRDocumentState* state);

    /// The bounds of a region (see the class)
    static constexpr int MaximumRegionNameLength = 128;
    static constexpr int MaximumRegionOrder = 1000000;
    static constexpr qreal MinimumRegionSize = 4.0;

    /// The most pairs getRegionOverlaps returns
    static constexpr int MaximumOverlaps = 64;

    /// Points a corner of the perspective may lie outside of the crop box (a corner dragged onto
    /// the very edge of the page)
    static constexpr qreal PerspectiveTolerance = 1.0;

    /// J-3: the most pixels of the image the perspective correction makes (the longer of each two opposite edges of
    /// the corners, PDFOCRPagePreparer::preprocess) as a multiple of the pixels of the raster of the page - the bound
    /// of the image of the engine (PDFOCRProjectRules::MaximumRasterPixels, twice the raster)
    static constexpr qreal MaximumPerspectiveScale = 2.0;

    // ------------------------------------------------------------------ the guard of the regions

    PDFOCRPartOutcome getRegionEditGuard(PDFInteger pageIndex) const;

    /// The kind of the refusal of getRegionEditGuard (None = the regions can be edited; never NoResult)
    PDFOCRPageEditRefusal getRegionEditRefusal(PDFInteger pageIndex) const;

    /// The translated reason of a refusal of a region edit or of a page setting (empty for None);
    /// \p pageIndex is named from 1
    static QString getRefusalText(PDFOCRPageEditRefusal refusal, PDFInteger pageIndex);

    // ------------------------------------------------------------------ the regions

    /// The regions of the page in the order they were made (empty without a record)
    std::vector<PDFOCRRegion> getRegions(PDFInteger pageIndex) const;

    /// The region can be a region of the page (see the class; the guard is not asked): Done, or
    /// Refused with the reason. \p clippedRect gets the rectangle clipped to the crop box.
    PDFOCRPartOutcome checkRegion(PDFInteger pageIndex, const PDFOCRRegion& region, QRectF* clippedRect) const;

    /// The same rule for a crop box the caller has (the regions of a project file are checked
    /// with it before they reach the session: PDFOCRProjectJob)
    static PDFOCRPartOutcome checkRegionOfPage(const PDFOCRRegion& region, const QRectF& cropBox, QRectF* clippedRect);

    /// Adds the region (its id is given by the session, its order when it is 0); \p regionId gets
    /// the id. One undo step.
    PDFOCRPartOutcome addRegion(PDFInteger pageIndex, const PDFOCRRegion& region, int* regionId);

    /// Replaces the region of the same id (move, resize, the dialog of the region). One undo step;
    /// none when nothing changes.
    PDFOCRPartOutcome changeRegion(PDFInteger pageIndex, const PDFOCRRegion& region);

    /// Removes the region. One undo step.
    PDFOCRPartOutcome removeRegion(PDFInteger pageIndex, int regionId);

    /// "Regions from blocks" (frame convert-ocr-menus-regions): a region for every block of the
    /// result that has none; \p regionCount gets their count. One undo step. Refused without a
    /// result (getRegionsFromBlocksGuard: "Available after the recognition"), when no block is
    /// left without a region, and when the regions would exceed the bound of a page.
    PDFOCRPartOutcome getRegionsFromBlocksGuard(PDFInteger pageIndex) const;
    PDFOCRPartOutcome createRegionsFromBlocks(PDFInteger pageIndex, int* regionCount);

    /// The conflicts of the regions of the page as sentences of the planner (see the class);
    /// empty = none
    QStringList getRegionConflicts(PDFInteger pageIndex) const;

    /// The same conflicts as pairs with their common area (see the class)
    std::vector<PDFOCRRegionOverlap> getRegionOverlaps(PDFInteger pageIndex) const;

    /// The pairs of \p regions in conflict: both to recognize, their rectangles intersect, their
    /// own settings differ. At most MaximumOverlaps.
    static std::vector<PDFOCRRegionOverlap> findRegionOverlaps(const std::vector<PDFOCRRegion>& regions);

    // ------------------------------------------------------------------ the page exception

    /// The settings and the perspective of the page may be changed now (see the class)
    PDFOCRPartOutcome getPageSettingsGuard(PDFInteger pageIndex) const;

    bool isPageExceptionOn(PDFInteger pageIndex) const;
    PDFOCRPartOutcome setPageExceptionOn(PDFInteger pageIndex, bool on);

    PDFOCRPageSettings getPageSettings(PDFInteger pageIndex) const;

    /// Done, or Refused with the reason: no language in an own list, more than
    /// PDFOCRConfiguration::MaximumLanguageCount, an invalid identifier, a layout or a rotation
    /// that does not exist
    static PDFOCRPartOutcome checkPageSettings(const PDFOCRPageSettings& settings);

    /// A whole exception of a page that did not come from this class (a project file) can be
    /// adopted for a page of \p cropBox: its languages, layout and rotation by checkPageSettings,
    /// its resolution finite and PDFOCRConfiguration::MinimumDpi to MaximumDpi, its perspective by
    /// the rule of validatePerspective. Done, or Refused with the reason.
    static PDFOCRPartOutcome checkPageOverride(const PDFOCRPageOverride& pageOverride, const QRectF& cropBox);

    PDFOCRPartOutcome setPageSettings(PDFInteger pageIndex, const PDFOCRPageSettings& settings);
    PDFOCRPartOutcome clearPageSettings(PDFInteger pageIndex);

    // ------------------------------------------------------------------ the perspective

    PDFOCRPartOutcome validatePerspective(PDFInteger pageIndex, const PDFOCRQuad& corners) const;

    /// The same rule for a crop box the caller has
    static PDFOCRPartOutcome validatePerspectiveOfPage(const PDFOCRQuad& corners, const QRectF& cropBox);

    /// The corners of the page (nullopt = no perspective correction)
    std::optional<PDFOCRQuad> getPerspective(PDFInteger pageIndex) const;

    PDFOCRPartOutcome setPerspective(PDFInteger pageIndex, const PDFOCRQuad& corners);
    PDFOCRPartOutcome clearPerspective(PDFInteger pageIndex);

    /// "Apply to Checked Pages" (see the class)
    PDFOCRPerspectiveCopy copyPerspectiveToCheckedPages(PDFInteger sourcePageIndex);

    /// The same; \p changedPages (may be nullptr) gets PDFOCRPerspectiveCopy::changedPages
    PDFOCRPartOutcome copyPerspective(PDFInteger sourcePageIndex, int* changedPages);

    // ------------------------------------------------------------------ the texts of the refusals

    static QString getInvalidRegionText();
    static QString getRegionTooSmallText();
    static QString getTooManyRegionsText();
    static QString getInvalidRegionNameText();
    static QString getInvalidRegionSettingsText();
    static QString getNoRegionText();
    static QString getNoBlockWithoutRegionText();
    static QString getRegionsAfterRecognitionText();
    static QString getInvalidPageSettingsText();
    static QString getPerspectiveOutsideText();

    /// J-3: the corrected image would have more than MaximumPerspectiveScale times the pixels of the page
    static QString getPerspectiveTooLargeText();
    static QString getNoPerspectiveText();

    /// A page of the document whose crop box has no area (R12a note: not "The page is not in the
    /// document"); \p pageIndex is named from 1
    static QString getEmptyCropBoxText(PDFInteger pageIndex);

private:
    /// The crop box of the page of the held revision (invalid without the page) and its rotation
    /// in degrees
    QRectF getCropBox(PDFInteger pageIndex, int* rotation) const;

    /// The refusal of a page whose crop box is not valid: no revision, no such page, or an empty crop box
    PDFOCRPartOutcome getInvalidCropBoxRefusal(PDFInteger pageIndex) const;

    /// The guard of a page setting as a kind (None, NoRevision, NoPage, Applying, Stopping, InWork)
    PDFOCRPageEditRefusal getPageSettingsRefusal(PDFInteger pageIndex) const;

    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCRREGIONEDITS_H
