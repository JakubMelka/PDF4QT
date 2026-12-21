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

#ifndef PDFDOCUMENTTOOL_PREPARESCANS_H
#define PDFDOCUMENTTOOL_PREPARESCANS_H

#include "pdfdocumenttool.h"
#include "pdfocrdocumentstate.h"
#include "pdfscanpreparation.h"

#include <QFlags>
#include <QJsonObject>
#include <QString>

namespace pdf
{

/// What one run of Prepare Scanned Pages through the shell does: the plan of the page of the tool for ONE
/// run (PDFAppToolRunEnvironment::runTool carries an instance of the tool with it). Made in the GUI thread by
/// PDFScanPreparationSession::createPlan and immutable afterwards.
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationToolPlan
{
    /// The revision the plan was made on. A run on another document than the one of the ticket (the tab got
    /// a new version between the confirmation and the run) is REFUSED: nothing planned on an old revision is
    /// ever written (the rule of PDFOCRToolPlan).
    PDFOCRPlanTicket ticket;

    /// The output pages with their crop and deskew, and the decision of the question of the frame
    /// convert-prepare-scans-ocr-layer for every changed page with a text layer from PDF4QT
    /// (PDFScanPreparation::LayerAction: Skip or RemoveLayer) - an INPUT of the plan, never a question of the run.
    /// THE PLAN SAYS WHAT IS WRITTEN (R13d-2): with the answer Skip such a page has its single unchanged output
    /// page here (PDFScanPreparationSession::createPlan), so hasSplitPage and the permissions of the run are those
    /// of what is written.
    PDFScanPreparation::Plan plan;

    /// R13d-2: the changed pages with a text layer from PDF4QT that the answer Skip leaves as they are (their output
    /// in `plan` is the page as it is), ascending. The run counts them as skipped and as not changed; apply never sees
    /// them as changed, so nothing counts them twice.
    std::vector<PDFInteger> skippedPages;

    /// R13d-5: the pages whose detection found text (the rule of PDFScanPreparationWarning::TextOutsideCrop of the
    /// session: a page not detected is not among them), ascending. The run notes "text outside of the cropped area"
    /// only for such a page that the write really cropped or split.
    std::vector<PDFInteger> textPages;

    /// Most output pages of one source page: the tool splits a spread in two
    static constexpr int MAXIMUM_OUTPUTS_PER_PAGE = 2;

    /// The plan can be run: it has a ticket and output pages, the source pages are not negative and in
    /// their order, no source page has more than MAXIMUM_OUTPUTS_PER_PAGE output pages, every angle is
    /// finite and within +-PDFScanPreparation::MaximumDeskewAngle, and every coordinate of its rectangles is
    /// finite; skippedPages and textPages are ascending without a repeat, not negative and not past the last
    /// source page. PDFScanPreparation::apply checks the pages against the document; it bounds neither the output
    /// pages of a page nor a number that is not finite. Linear in the output pages. BUILT BY K12.
    bool isValid() const;

    /// A page of the plan is split: it has more output pages than one. The ONE rule of the permission Assemble of a
    /// run (getRequiredPermissions; the GUI asks the facts of the same answer, which are equal to it - R13d-2)
    bool hasSplitPage() const;
};

/// THE CORE TOOL OF PREPARE SCANNED PAGES (pages.prepare-scans; stage O8 of GUI_overhaul/ocr_tool/plan.md).
/// The write of the tool - the button Prepare Pages - is its run through the shell (the result dialog, Keep /
/// Save as a copy / Overwrite, one Undo step, "Then continue with Recognize Text") with the plan handed over
/// for that one run. The detection and the previews are NOT runs of this tool: they are works of
/// PDFScanPreparationSession, which leave the tool usable.
///
/// K12 built the frame (stage O8, the contracts): the registration, the permissions, the refusal of a run
/// without a plan and of a plan of another revision. PACKAGE PREPCORE builds executePlan.
///
/// WHAT A RUN WRITES (PDFScanPreparation::apply, which exists and is CALLED; every image stays as it is):
///   - a crop: the entry CropBox of the page (ISO 32000-2, 14.11.2 Page boundaries; 7.7.3.3 Page objects,
///     Table 31). MediaBox is kept, so a crop can be taken back; BleedBox, TrimBox and ArtBox are not
///     written (14.11.2: they are clipped to the crop box by the reader);
///   - a split: a second page object in the page tree, a copy of the dictionary of the page that shares its
///     Contents and its Resources (7.7.3.3; the inherited attributes of 7.7.3.4 are written into the pages
///     first), each half with its own CropBox; an annotation goes to the half that holds the center of its
///     Rect (12.5.2); Thumb and B stay with the first half; the page labels of the catalog are numbered
///     again (12.4.2 Page labels, a number tree of 7.9.7). A page of the structure tree (StructParents,
///     14.7.5.4) is NOT split - its copy would break the tree: it is left whole with a warning.
///     DESTINATIONS ARE NOT MOVED (12.3.2): the first output page of a split page keeps its page
///     object, so every bookmark, named destination and link that pointed to the spread leads to that
///     first half (with "right page first" to the right one), also when its point lies on the other
///     half - the run reports it by the note DestinationsToFirstHalf whenever a page was split;
///   - a deskew: two content streams of the page around its Contents, "q <matrix> cm" and "Q" (7.8.2 Content
///     streams, 8.4.4 Graphics state operators, 8.3.4 Transformation matrices) - the content is rotated
///     around the center of the region, nothing is rasterized or encoded again. A page whose content is not
///     balanced (ET or EMC without its opening operator; a stray Q is absorbed by the wrapper) is not straightened;
///   - Rotate and UserUnit of a page are never changed: the plan is in the visible coordinates of the page
///     and apply maps it by the rotation of the page.
///   - a changed page with a text layer from PDF4QT: by the plan it is left unchanged (Skip: its single output
///     page in the plan is the page as it is) or its layer is removed (RemoveLayer: PDFOCRTextLayerWriter::
///     removeLayer). apply decides FIRST what it cannot do as planned (a deskew refused, a tagged page left
///     whole): a page that is then written as it is keeps its layer whatever the answer was and counts as not
///     changed (R13d-1).
///
/// PERMISSIONS AND THE OTHER ANSWERS (no rule of its own): the row of the catalog asks bit 4 of Table 22
/// (Modify: a box of a page and its content) as Crop Pages does; a plan that splits a page inserts one, which
/// bit 11 controls (Assemble) - getRequiredPermissions adds it by the plan. The run changes the pages
/// (isPageChange): the certification of a certified document is removed with the warning of the shell
/// (PDFDocMDPPermissions::isCertificationRemovedBy), a signed document by the signature impact of the catalog
/// (IncrementalSave), a document that declares PDF/A as for every other tool that changes pages (the
/// declaration is kept, as Crop Pages keeps it: no note of a removed declaration). A locked document stays
/// refused (the catalog row).
///
/// Threads and ownership: as every PDFDocumentTool - const and reentrant; an instance with a plan serves one
/// run and is held by its job.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentToolPrepareScans : public PDFDocumentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolPrepareScans)

public:
    static constexpr const char* TOOL_ID = "pages.prepare-scans";

    /// The tool of the registry: a run of it has no plan
    PDFDocumentToolPrepareScans() = default;

    /// The tool of one run of the page
    explicit PDFDocumentToolPrepareScans(PDFScanPreparationToolPlan plan);

    const PDFScanPreparationToolPlan& getPlan() const { return m_plan; }

    virtual QString getId() const override;
    virtual PDFDocumentToolParameterDefinitions getParameters() const override;
    virtual bool isPageChange(const QVariantMap& parameters) const override;
    virtual std::vector<PDFSecurityHandler::Permission> getRequiredPermissions(const QVariantMap& parameters) const override;
    virtual PDFDocumentToolResult execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const override;

    /// THE DATA OF A RUN (PDFDocumentToolResult::data of a run that wrote; the ONE home of its keys - the
    /// result dialog r1.8 and an assistant read them, never literals). Every count is of SOURCE pages and
    /// comes from what PDFScanPreparation::apply really did (a deskew refused for unbalanced content, a
    /// tagged page left whole and a page with a kept text layer are not counted as prepared):
    static constexpr const char* DATA_PREPARED_PAGES = "preparedPages";            ///< Source pages straightened, split or cropped
    static constexpr const char* DATA_STRAIGHTENED_PAGES = "straightenedPages";    ///< Source pages whose content was rotated
    static constexpr const char* DATA_SPLIT_PAGES = "splitPages";                  ///< Source pages split into two output pages
    static constexpr const char* DATA_CROPPED_PAGES = "croppedPages";              ///< Source pages of which an output page got a crop inside of its region
    static constexpr const char* DATA_NOT_CHANGED_PAGES = "notChangedPages";       ///< Source pages the plan changes that the write left as they are (row "Not changed")
    static constexpr const char* DATA_LAYER_REMOVED_PAGES = "layerRemovedPages";   ///< An array of page numbers from 1: the text layer from PDF4QT removed
    static constexpr const char* DATA_SKIPPED_PAGES = "skippedPages";              ///< An array of page numbers from 1: changed pages with a text layer from PDF4QT left as they are
    static constexpr const char* DATA_PAGE_COUNT = "pageCount";                    ///< Pages of the written document
    static constexpr const char* DATA_PAGE_COUNT_BEFORE = "pageCountBefore";       ///< Pages of the document before the run
    static constexpr const char* DATA_LABELS_RENUMBERED = "pageLabelsRenumbered";  ///< A boolean (the note LabelsRenumbered too)
    static constexpr const char* DATA_SIGNATURE_COUNT = "signatureCount";
    static constexpr const char* DATA_SIGNATURE_IMPACT = "signatureImpact";
    static constexpr const char* DATA_CERTIFIED = "certified";                     ///< A boolean: the certification was removed
    static constexpr const char* DATA_NOTES = "notes";                             ///< An array of the names of the notes of the run (getNotes reads it)

    /// THE NOTES OF A RUN: what the write did besides its counts, each set from what PDFScanPreparation::apply
    /// and this run really did - never from a forecast. One value per note the result dialog can show.
    enum class Note
    {
        None                    = 0x0000,
        AnnotationsNotRotated   = 0x0001,   ///< A straightened page has annotations: they were not rotated
        TextOutsideCrop         = 0x0002,   ///< A page was cropped or split: text outside of its visible area stays in the file and is found by the search
        DeskewRefused           = 0x0004,   ///< A page was not straightened: its content is not balanced (ET or EMC without its opening operator; a stray Q the wrapper absorbs)
        TaggedPageNotSplit      = 0x0008,   ///< A page of the structure tree was left whole (and not cropped)
        LayerNotRemovable       = 0x0010,   ///< The text layer from PDF4QT of a page could not be removed (another tool changed it): the page was left as it is
        TextLayersRemoved       = 0x0020,   ///< Text layers from PDF4QT were removed (recognize the pages again)
        TextLayerPagesSkipped   = 0x0040,   ///< Changed pages with a text layer from PDF4QT were left as they are (the answer Skip)
        LabelsRenumbered        = 0x0080,   ///< The page labels were numbered again (a split; ISO 32000-2, 12.4.2)
        DestinationsToFirstHalf = 0x0100,   ///< A page was split: bookmarks, named destinations and links to it lead to its first output page
        CertificationRemoved    = 0x0200,   ///< The certification was removed (no level of a certification allows a change of the pages)
        SignedDocumentChanged   = 0x0400    ///< The document has signatures: they do not cover the changed pages
    };
    Q_DECLARE_FLAGS(Notes, Note)

    /// The notes of the data of a run (DATA_NOTES); an unknown name or a value of another type is
    /// ignored, a result without the key has none
    static Notes getNotes(const QJsonObject& data);

    /// The name of a single note in DATA_NOTES ("annotationsNotRotated", ...); empty for None or a set
    static QString getNoteName(Note note);

    /// The reason of a run that does nothing
    static QString getNoPlanText();

    /// The reason of a run whose plan was made on another version of the document
    static QString getStalePlanText();

private:
    /// The work of a plan of the held revision. PREPCORE builds it; until then it fails with the reason of
    /// PDFOCRPartOutcome::notBuilt("O8") and writes nothing.
    PDFDocumentToolResult executePlan(const PDFDocumentToolContext& context, const PDFOperationControl* control, PDFProgressSink* progress) const;

    PDFScanPreparationToolPlan m_plan;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(PDFDocumentToolPrepareScans::Notes)

}   // namespace pdf

#endif // PDFDOCUMENTTOOL_PREPARESCANS_H
