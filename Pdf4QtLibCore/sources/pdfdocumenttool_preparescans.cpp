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

#include "pdfdocumenttool_preparescans.h"
#include "pdfcatalog.h"
#include "pdfdocmdppermissions.h"
#include "pdfform.h"
#include "pdfocrparts.h"
#include "pdfpage.h"

#include <QFileInfo>
#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

namespace pdf
{

/// The checks of a plan and the data of a run
class PDFScanPreparationToolPlanHelper
{
public:
    PDFScanPreparationToolPlanHelper() = delete;

    static bool isFinite(const QRectF& rect)
    {
        return std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height());
    }

    /// \p pages are ascending without a repeat, from 0 to \p lastPage (linear in the pages)
    static bool isPageList(const std::vector<PDFInteger>& pages, PDFInteger lastPage)
    {
        PDFInteger previous = -1;
        for (const PDFInteger page : pages)
        {
            if (page <= previous || page > lastPage)
            {
                return false;
            }
            previous = page;
        }
        return true;
    }

    /// The two ascending lists merged, each page once (linear in the pages)
    static std::vector<PDFInteger> merge(const std::vector<PDFInteger>& first, const std::vector<PDFInteger>& second)
    {
        std::vector<PDFInteger> pages;
        pages.reserve(first.size() + second.size());
        std::set_union(first.cbegin(), first.cend(), second.cbegin(), second.cend(), std::back_inserter(pages));
        return pages;
    }

    /// Page numbers from 1 for an assistant
    static QJsonArray toPageNumbers(const std::vector<PDFInteger>& pages)
    {
        QJsonArray numbers;
        for (const PDFInteger page : pages)
        {
            numbers.append(qint64(page + 1));
        }
        return numbers;
    }

    /// Every single note, in the order of the enumeration (getNotes, the array DATA_NOTES)
    static constexpr PDFDocumentToolPrepareScans::Note ALL_NOTES[] = {
        PDFDocumentToolPrepareScans::Note::AnnotationsNotRotated, PDFDocumentToolPrepareScans::Note::TextOutsideCrop,
        PDFDocumentToolPrepareScans::Note::DeskewRefused, PDFDocumentToolPrepareScans::Note::TaggedPageNotSplit,
        PDFDocumentToolPrepareScans::Note::LayerNotRemovable, PDFDocumentToolPrepareScans::Note::TextLayersRemoved,
        PDFDocumentToolPrepareScans::Note::TextLayerPagesSkipped, PDFDocumentToolPrepareScans::Note::LabelsRenumbered,
        PDFDocumentToolPrepareScans::Note::DestinationsToFirstHalf, PDFDocumentToolPrepareScans::Note::CertificationRemoved,
        PDFDocumentToolPrepareScans::Note::SignedDocumentChanged
    };

    /// The array of the names of \p notes
    static QJsonArray toNoteNames(PDFDocumentToolPrepareScans::Notes notes)
    {
        QJsonArray names;
        for (const PDFDocumentToolPrepareScans::Note note : ALL_NOTES)
        {
            if (notes.testFlag(note))
            {
                names.append(PDFDocumentToolPrepareScans::getNoteName(note));
            }
        }
        return names;
    }
};

bool PDFScanPreparationToolPlan::isValid() const
{
    if (!ticket.isValid() || plan.pages.empty())
    {
        return false;
    }

    PDFInteger lastSource = -1;
    int outputsOfSource = 0;
    for (const PDFScanPreparation::OutputPage& page : plan.pages)
    {
        if (page.sourcePageIndex < 0 || page.sourcePageIndex < lastSource)
        {
            return false;
        }

        outputsOfSource = page.sourcePageIndex == lastSource ? outputsOfSource + 1 : 1;
        lastSource = page.sourcePageIndex;
        if (outputsOfSource > MAXIMUM_OUTPUTS_PER_PAGE)
        {
            return false;
        }

        // A comparison with a value that is not a number is false: asked first
        if (!std::isfinite(page.deskewAngle) || std::abs(page.deskewAngle) > PDFScanPreparation::MaximumDeskewAngle)
        {
            return false;
        }

        if (!PDFScanPreparationToolPlanHelper::isFinite(page.visibleRect) || !PDFScanPreparationToolPlanHelper::isFinite(page.regionRect))
        {
            return false;
        }
    }

    // The lists of pages: ascending, each page once, pages of the plan (lastSource is the last source page now)
    return PDFScanPreparationToolPlanHelper::isPageList(skippedPages, lastSource) && PDFScanPreparationToolPlanHelper::isPageList(textPages, lastSource);
}

bool PDFScanPreparationToolPlan::hasSplitPage() const
{
    // The output pages of a source page follow each other (PDFScanPreparation::Plan): two neighbors of
    // the same source are a split. Linear in the output pages.
    for (size_t i = 1; i < plan.pages.size(); ++i)
    {
        if (plan.pages[i].sourcePageIndex == plan.pages[i - 1].sourcePageIndex)
        {
            return true;
        }
    }
    return false;
}

PDFDocumentToolPrepareScans::PDFDocumentToolPrepareScans(PDFScanPreparationToolPlan plan) :
    m_plan(std::move(plan))
{

}

QString PDFDocumentToolPrepareScans::getId() const
{
    return QString::fromLatin1(TOOL_ID);
}

PDFDocumentToolParameterDefinitions PDFDocumentToolPrepareScans::getParameters() const
{
    // The settings of the pages are no parameters of the tool: they live in PDFScanPreparationSession and
    // reach a run as its plan
    return PDFDocumentToolParameterDefinitions();
}

bool PDFDocumentToolPrepareScans::isPageChange(const QVariantMap& parameters) const
{
    // A box of a page, a new page object or the content of a page
    Q_UNUSED(parameters);
    return true;
}

std::vector<PDFSecurityHandler::Permission> PDFDocumentToolPrepareScans::getRequiredPermissions(const QVariantMap& parameters) const
{
    Q_UNUSED(parameters);

    // ISO 32000-2, Table 22: bit 4 for the boxes and the content of the pages; a split inserts a page,
    // which bit 11 controls
    std::vector<PDFSecurityHandler::Permission> permissions = { PDFSecurityHandler::Permission::Modify };
    if (m_plan.hasSplitPage())
    {
        permissions.push_back(PDFSecurityHandler::Permission::Assemble);
    }
    return permissions;
}

PDFDocumentToolResult PDFDocumentToolPrepareScans::execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    Q_UNUSED(parameters);

    if (!m_plan.isValid())
    {
        return PDFDocumentToolResult::createNothingToDo(getNoPlanText());
    }

    // The plan belongs to one revision: the snapshot of this run must be that very document
    if (!m_plan.ticket.isOfDocument(context.getDocument()))
    {
        return PDFDocumentToolResult::createFailed(getStalePlanText());
    }

    return executePlan(context, control, progress);
}

PDFDocumentToolResult PDFDocumentToolPrepareScans::executePlan(const PDFDocumentToolContext& context, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    using Helper = PDFScanPreparationToolPlanHelper;

    const PDFDocumentToolInputDocument& input = context.documents.front();
    const PDFDocument* document = context.getDocument();

    // THE WRITE: PDFScanPreparation::apply (what it writes and the clauses of ISO 32000-2 are in the
    // header); every image and every content stream stays as it is
    if (progress)
    {
        progress->start(1, ProgressStartupInfo{ false, tr("Preparing the pages") });
    }
    const PDFScanPreparation::Result prepared = PDFScanPreparation::apply(document, m_plan.plan, control);
    if (progress)
    {
        progress->step();
        progress->finish();
    }

    if (PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }
    if (!prepared.isSuccess())
    {
        return PDFDocumentToolResult::createFailed(prepared.errorMessage);
    }

    // R13d-2: the pages the plan skips (the answer Skip: the page as it is in the plan, never a changed page of apply)
    // and the pages apply skipped (a layer that cannot be removed, a plan without an answer) - disjoint, merged once.
    // Every such page is a page the settings change that the write left as it is ("Not changed").
    const std::vector<PDFInteger> skippedPages = Helper::merge(m_plan.skippedPages, prepared.skippedPages);
    const std::vector<PDFInteger> notChangedPages = Helper::merge(m_plan.skippedPages, prepared.notChangedPages);

    // Nothing changed: every changed page has a text layer from PDF4QT and the answer was Skip
    if (!prepared.document)
    {
        if (!skippedPages.empty())
        {
            return PDFDocumentToolResult::createNothingToDo(tr("Nothing was prepared: %Ln changed page(s) with a text layer from PDF4QT were left as they are.", nullptr, int(skippedPages.size())));
        }
        return PDFDocumentToolResult::createNothingToDo(getNoPlanText());
    }

    const int pageCountBefore = int(document->getCatalog()->getPageCount());

    // No level of a certification allows a change of the pages (Q12, R10): the certification is
    // removed, the result is saved only as a copy (the rule of Crop Pages)
    PDFDocument output = *prepared.document;
    PDFInteger certificationSignaturesRemoved = 0;
    const bool isCertified = PDFDocMDPPermissions::isCertificationRemovedBy(document, getOutputTraits(QVariantMap()));
    if (isCertified)
    {
        output = PDFDocMDPPermissions::removeCertification(output, &certificationSignaturesRemoved);
    }

    // The frame convert-prepare-scans-done (r1.8): every count is of source pages, from what apply did
    PDFDocumentToolResult result;
    result.message = tr("%1 prepared – the document has %2").arg(tr("%Ln page(s)", nullptr, prepared.preparedPages), tr("%Ln page(s)", nullptr, prepared.pageCount));
    if (prepared.straightenedPages > 0)
    {
        result.facts.push_back({ QStringLiteral("straightened"), tr("Straightened"), tr("%Ln page(s)", nullptr, prepared.straightenedPages) });
    }
    if (prepared.splitPages > 0)
    {
        result.facts.push_back({ QStringLiteral("split"), tr("Split"), tr("%Ln spread(s) → %1", nullptr, prepared.splitPages).arg(tr("%Ln page(s)", nullptr, 2 * prepared.splitPages)) });
    }
    if (prepared.croppedSourcePages > 0)
    {
        result.facts.push_back({ QStringLiteral("cropped"), tr("Cropped"), tr("%Ln page(s)", nullptr, prepared.croppedSourcePages) });
    }
    if (!prepared.removedLayers.empty())
    {
        result.facts.push_back({ QStringLiteral("layerRemoved"), tr("Text layer from PDF4QT removed"), tr("%Ln page(s) – recognize them again", nullptr, int(prepared.removedLayers.size())) });
    }
    if (!notChangedPages.empty())
    {
        result.facts.push_back({ QStringLiteral("notChanged"), tr("Not changed"), tr("%Ln page(s)", nullptr, int(notChangedPages.size())) });
    }

    // apply numbers the page labels again when a page is split (12.4.2)
    const bool isLabelsRenumbered = prepared.isLabelsRenumbered;
    result.facts.push_back({ QStringLiteral("content"), tr("Content"), isLabelsRenumbered ? tr("Not re-encoded · page labels renumbered") : tr("Not re-encoded") });

    // The warnings of apply (annotations not rotated, a page not straightened, a tagged page not
    // split, a layer that could not be removed) and the text that stays outside of a crop: R13d-5 - only of a
    // page whose detection found text (the plan says which) and that the write really cropped or split
    for (const QString& warning : prepared.warnings)
    {
        result.steps.push_back({ QString(), warning, PDFDocumentToolStep::State::Warning });
    }
    std::vector<PDFInteger> textOutsidePages;
    std::set_intersection(prepared.areaReducedPages.cbegin(), prepared.areaReducedPages.cend(), m_plan.textPages.cbegin(), m_plan.textPages.cend(), std::back_inserter(textOutsidePages));
    const bool isAreaReduced = !textOutsidePages.empty();
    if (isAreaReduced)
    {
        result.steps.push_back({ QStringLiteral("info"), tr("Text outside of the cropped area stays in the file and can be found by the search."), PDFDocumentToolStep::State::Done });
    }

    // The notes of the run (r1.8), each from what was really done
    const PDFInteger signatureCount = PDFForm::getSignatureCount(document);
    Notes notes;
    notes.setFlag(Note::AnnotationsNotRotated, prepared.isAnnotationsNotRotated);
    notes.setFlag(Note::TextOutsideCrop, isAreaReduced);
    notes.setFlag(Note::DeskewRefused, prepared.isDeskewRefused);
    notes.setFlag(Note::TaggedPageNotSplit, prepared.isTaggedPageNotSplit);
    notes.setFlag(Note::LayerNotRemovable, prepared.isLayerNotRemovable);
    notes.setFlag(Note::TextLayersRemoved, !prepared.removedLayers.empty());
    notes.setFlag(Note::LabelsRenumbered, isLabelsRenumbered);
    notes.setFlag(Note::DestinationsToFirstHalf, prepared.splitPages > 0);    // R13a-13: no destination is moved
    notes.setFlag(Note::CertificationRemoved, isCertified);
    notes.setFlag(Note::SignedDocumentChanged, signatureCount > certificationSignaturesRemoved);
    notes.setFlag(Note::TextLayerPagesSkipped, !m_plan.skippedPages.empty());
    for (const PDFInteger page : prepared.skippedPages)
    {
        // A page apply skipped: a missing answer (Skip) or a layer that could not be removed
        const auto it = m_plan.plan.layerActions.find(page);
        if (it == m_plan.plan.layerActions.end() || it->second == PDFScanPreparation::LayerAction::Skip)
        {
            notes.setFlag(Note::TextLayerPagesSkipped);
            break;
        }
    }

    PDFDocumentToolOutputDocument changed;
    changed.kind = PDFDocumentToolOutputDocument::Kind::Changed;
    changed.inputIndex = 0;
    changed.document = PDFDocumentPointer(new PDFDocument(std::move(output)));
    changed.flags = PDFModifiedDocument::Reset;
    const QString baseName = QFileInfo(input.fileName).completeBaseName();
    changed.suggestedFileName = (baseName.isEmpty() ? QStringLiteral("document") : baseName) + QStringLiteral("_prepared.pdf");
    result.documents.push_back(std::move(changed));

    // The data of the result dialog and of an assistant: page numbers from 1, counts of source pages, the notes
    result.data.insert(QLatin1String(DATA_PREPARED_PAGES), prepared.preparedPages);
    result.data.insert(QLatin1String(DATA_STRAIGHTENED_PAGES), prepared.straightenedPages);
    result.data.insert(QLatin1String(DATA_SPLIT_PAGES), prepared.splitPages);
    result.data.insert(QLatin1String(DATA_CROPPED_PAGES), prepared.croppedSourcePages);
    result.data.insert(QLatin1String(DATA_NOT_CHANGED_PAGES), int(notChangedPages.size()));
    result.data.insert(QLatin1String(DATA_LAYER_REMOVED_PAGES), Helper::toPageNumbers(prepared.removedLayers));
    result.data.insert(QLatin1String(DATA_SKIPPED_PAGES), Helper::toPageNumbers(skippedPages));
    result.data.insert(QLatin1String(DATA_PAGE_COUNT), prepared.pageCount);
    result.data.insert(QLatin1String(DATA_PAGE_COUNT_BEFORE), pageCountBefore);
    result.data.insert(QLatin1String(DATA_LABELS_RENUMBERED), isLabelsRenumbered);
    result.data.insert(QLatin1String(DATA_SIGNATURE_COUNT), qint64(signatureCount));
    result.data.insert(QLatin1String(DATA_SIGNATURE_IMPACT), QStringLiteral("incremental-save"));
    result.data.insert(QLatin1String(DATA_CERTIFIED), isCertified);
    result.data.insert(QLatin1String(DATA_NOTES), Helper::toNoteNames(notes));
    if (isCertified)
    {
        PDFDocMDPPermissions::addCertificationRemoved(&result, certificationSignaturesRemoved);
    }
    return result;
}

QString PDFDocumentToolPrepareScans::getNoPlanText()
{
    return tr("There is nothing to prepare: no page is straightened, split or cropped.");
}

QString PDFDocumentToolPrepareScans::getStalePlanText()
{
    return tr("The document has changed since the pages were prepared. Nothing was written; choose Prepare Pages again.");
}

QString PDFDocumentToolPrepareScans::getNoteName(Note note)
{
    switch (note)
    {
        case Note::None:
            break;

        case Note::AnnotationsNotRotated:
            return QStringLiteral("annotationsNotRotated");

        case Note::TextOutsideCrop:
            return QStringLiteral("textOutsideCrop");

        case Note::DeskewRefused:
            return QStringLiteral("deskewRefused");

        case Note::TaggedPageNotSplit:
            return QStringLiteral("taggedPageNotSplit");

        case Note::LayerNotRemovable:
            return QStringLiteral("layerNotRemovable");

        case Note::TextLayersRemoved:
            return QStringLiteral("textLayersRemoved");

        case Note::TextLayerPagesSkipped:
            return QStringLiteral("textLayerPagesSkipped");

        case Note::LabelsRenumbered:
            return QStringLiteral("labelsRenumbered");

        case Note::DestinationsToFirstHalf:
            return QStringLiteral("destinationsToFirstHalf");

        case Note::CertificationRemoved:
            return QStringLiteral("certificationRemoved");

        case Note::SignedDocumentChanged:
            return QStringLiteral("signedDocumentChanged");
    }

    return QString();
}

PDFDocumentToolPrepareScans::Notes PDFDocumentToolPrepareScans::getNotes(const QJsonObject& data)
{
    // Bounded: a name is compared with the eleven names of the notes, an array of the data of a run
    // has at most eleven items (an array of another source is read through, its unknown items ignored)
    Notes notes;
    const QJsonArray names = data.value(QLatin1String(DATA_NOTES)).toArray();
    for (const QJsonValue& value : names)
    {
        const QString name = value.toString();
        for (const Note note : PDFScanPreparationToolPlanHelper::ALL_NOTES)
        {
            if (!name.isEmpty() && name == getNoteName(note))
            {
                notes.setFlag(note);
            }
        }
    }
    return notes;
}

}   // namespace pdf
