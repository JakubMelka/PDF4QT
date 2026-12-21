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

#include "pdfapppreparefacts.h"
#include "pdfapptoolresultdialog.h"
#include "pdfscanpreparationsession.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

#include <algorithm>
#include <limits>

namespace pdf
{

/// The reads of the data of a result
class PDFAppPrepareFactsHelper
{
public:
    PDFAppPrepareFactsHelper() = delete;

    /// A count of the data of the result of the core: one that is missing, not a number or negative is 0
    static int getCount(const QJsonObject& data, const char* key)
    {
        const qint64 value = data.value(QLatin1String(key)).toInteger(0);
        return int(std::clamp<qint64>(value, 0, std::numeric_limits<int>::max()));
    }
};

PDFAppPrepareNotes PDFAppPrepareNotes::collect(const PDFScanPreparationSession* session, const std::set<PDFInteger>& excludedPages)
{
    PDFAppPrepareNotes notes;
    if (!session)
    {
        return notes;
    }

    // The forecast keeps the count of the pages with a warning: without one there is nothing to walk
    const PDFScanPreparationForecast forecast = session->getForecast();
    if (!forecast.outcome.isDone() || forecast.pagesWithWarnings <= 0)
    {
        return notes;
    }

    // Bound: the pages of the revision of the session (one read of the kept facts per page)
    const PDFInteger pageCount = std::max(PDFInteger(0), session->getPageCount());
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        if (excludedPages.count(pageIndex))
        {
            continue;
        }

        const PDFScanPreparationPageFacts facts = session->getPageFacts(pageIndex);
        if (!facts.isChanged)
        {
            continue;
        }

        if (facts.warnings & quint32(PDFScanPreparationWarning::AnnotationsNotRotated))
        {
            notes.hasAnnotationsNotRotated = true;
        }
        if (facts.warnings & quint32(PDFScanPreparationWarning::TextOutsideCrop))
        {
            notes.hasTextOutsideCrop = true;
        }
        if (notes.hasAnnotationsNotRotated && notes.hasTextOutsideCrop)
        {
            break;
        }
    }
    return notes;
}

PDFAppPrepareFacts PDFAppPrepareFacts::create(const PDFScanPreparationSession* session, PDFScanPreparation::LayerAction layerAction)
{
    PDFAppPrepareFacts result;
    if (!session)
    {
        return result;
    }

    const PDFScanPreparationForecast forecast = session->getForecast();
    if (!forecast.outcome.isDone())
    {
        return result;
    }

    result.m_isValid = true;
    result.m_preparedPages = forecast.changedPages;
    result.m_outputPages = forecast.outputPages;
    result.m_straightenedPages = forecast.straightenedPages;
    result.m_splitPages = forecast.splitPages;
    result.m_croppedPages = forecast.croppedPages;

    // The changed pages with a text layer from PDF4QT (bound: that list of the session, ascending)
    const std::vector<PDFInteger> layerPages = session->getChangedPagesWithTextLayer();
    std::set<PDFInteger> skippedPages;
    switch (layerAction)
    {
        case PDFScanPreparation::LayerAction::RemoveLayer:
            result.m_removedLayerPages = int(std::min(layerPages.size(), size_t(std::numeric_limits<int>::max())));
            break;

        case PDFScanPreparation::LayerAction::Skip:
        {
            // A skipped page stays as it is: what its settings would make of it is not in the result
            for (const PDFInteger pageIndex : layerPages)
            {
                const PDFScanPreparationPageFacts facts = session->getPageFacts(pageIndex);
                if (!facts.isChanged || !skippedPages.insert(pageIndex).second)
                {
                    continue;
                }

                --result.m_preparedPages;
                result.m_outputPages -= std::clamp(facts.outputPageCount, 1, 2) - 1;
                result.m_straightenedPages -= facts.isStraightened ? 1 : 0;
                result.m_splitPages -= facts.isSplit ? 1 : 0;
                result.m_croppedPages -= facts.isCropped ? 1 : 0;
            }
            break;
        }
    }

    result.m_preparedPages = std::max(0, result.m_preparedPages);
    result.m_outputPages = std::max(0, result.m_outputPages);
    result.m_straightenedPages = std::max(0, result.m_straightenedPages);
    result.m_splitPages = std::max(0, result.m_splitPages);
    result.m_croppedPages = std::max(0, result.m_croppedPages);
    result.m_isLabelsRenumbered = result.m_splitPages > 0;
    result.m_notes = PDFAppPrepareNotes::collect(session, skippedPages);
    return result;
}

PDFAppPrepareFacts PDFAppPrepareFacts::fromResult(const PDFDocumentToolResult& result)
{
    // The ONE home of the keys is the tool of the core (R13a-12); every count is of SOURCE pages (R13c-5)
    using Tool = PDFDocumentToolPrepareScans;
    PDFAppPrepareFacts facts;
    const QJsonObject& data = result.data;
    if (!data.contains(QLatin1String(Tool::DATA_PREPARED_PAGES)) || !data.contains(QLatin1String(Tool::DATA_PAGE_COUNT)))
    {
        return facts;
    }

    facts.m_isValid = true;
    facts.m_isRunResult = true;
    facts.m_preparedPages = PDFAppPrepareFactsHelper::getCount(data, Tool::DATA_PREPARED_PAGES);
    facts.m_outputPages = PDFAppPrepareFactsHelper::getCount(data, Tool::DATA_PAGE_COUNT);
    facts.m_straightenedPages = PDFAppPrepareFactsHelper::getCount(data, Tool::DATA_STRAIGHTENED_PAGES);
    facts.m_splitPages = PDFAppPrepareFactsHelper::getCount(data, Tool::DATA_SPLIT_PAGES);
    facts.m_croppedPages = PDFAppPrepareFactsHelper::getCount(data, Tool::DATA_CROPPED_PAGES);
    facts.m_notChangedPages = PDFAppPrepareFactsHelper::getCount(data, Tool::DATA_NOT_CHANGED_PAGES);
    const qsizetype removed = data.value(QLatin1String(Tool::DATA_LAYER_REMOVED_PAGES)).toArray().size();
    facts.m_removedLayerPages = int(std::min<qsizetype>(removed, std::numeric_limits<int>::max()));

    // The notes come from the run (owner 2026-12-20), never from the forecast
    facts.m_runNotes = Tool::getNotes(data);
    facts.m_isLabelsRenumbered = data.value(QLatin1String(Tool::DATA_LABELS_RENUMBERED)).toBool(false) || facts.m_runNotes.testFlag(Tool::Note::LabelsRenumbered);
    return facts;
}

QString PDFAppPrepareFacts::getRunNotesText(PDFDocumentToolPrepareScans::Notes notes)
{
    // r1.8 (no frame except the first two sentences): one sentence per note of the run, in the order of the enumeration;
    // the removed layers and the renumbered labels are rows of the facts
    using Note = PDFDocumentToolPrepareScans::Note;
    QStringList sentences;
    if (notes.testFlag(Note::AnnotationsNotRotated) && notes.testFlag(Note::TextOutsideCrop))
    {
        sentences << tr("Annotations of the straightened pages were not rotated; text outside the cropped area stays in the file.");
    }
    else if (notes.testFlag(Note::AnnotationsNotRotated))
    {
        sentences << tr("Annotations of the straightened pages were not rotated.");
    }
    else if (notes.testFlag(Note::TextOutsideCrop))
    {
        sentences << tr("Text outside the cropped area stays in the file.");
    }
    if (notes.testFlag(Note::DeskewRefused))
    {
        sentences << tr("A page whose content is not balanced was not straightened.");
    }
    if (notes.testFlag(Note::TaggedPageNotSplit))
    {
        sentences << tr("A tagged page was left whole.");
    }
    if (notes.testFlag(Note::LayerNotRemovable))
    {
        sentences << tr("A page whose text layer from PDF4QT was changed by another tool was left as it is.");
    }
    if (notes.testFlag(Note::TextLayerPagesSkipped))
    {
        sentences << tr("The changed pages with a text layer from PDF4QT were left as they are.");
    }
    if (notes.testFlag(Note::DestinationsToFirstHalf))
    {
        sentences << tr("Bookmarks and links to a split page lead to its first half.");
    }

    // A removed certification is told by the warning of the shared result dialog ("The certification is removed in the
    // copy": only a copy without the certification AND the signatures - PDFAppToolResultWriter::isCertificationRemoved
    // reads the same result), so neither it nor the signatures are repeated here. Without a certification the run is
    // saved incrementally (the catalog row): the dialog has no warning of the signatures, the note stays.
    if (notes.testFlag(Note::SignedDocumentChanged) && !notes.testFlag(Note::CertificationRemoved))
    {
        sentences << tr("The signatures of the document do not cover the changed pages.");
    }
    return sentences.join(QLatin1Char(' '));
}

QString PDFAppPrepareFacts::getTitle() const
{
    // r1.8: "24 pages prepared – the document has 52 pages" (English has its singular in the source: no translation
    // file is loaded for it)
    const QString prepared = m_preparedPages == 1 ? tr("%Ln page prepared", nullptr, m_preparedPages) : tr("%Ln pages prepared", nullptr, m_preparedPages);
    const QString document = m_outputPages == 1 ? tr("the document has %Ln page", nullptr, m_outputPages) : tr("the document has %Ln pages", nullptr, m_outputPages);
    return tr("%1 – %2").arg(prepared, document);
}

QString PDFAppPrepareFacts::getSubtitle() const
{
    // r1.8: "Nothing has been written yet – choose what to do with the result. Annotations of the straightened pages
    // were not rotated; text outside the cropped area stays in the file."
    const QString subtitle = tr("Nothing has been written yet – choose what to do with the result.");
    const QString notes = m_isRunResult ? getRunNotesText(m_runNotes) : getNotesText(m_notes, true);
    return notes.isEmpty() ? subtitle : tr("%1 %2").arg(subtitle, notes);
}

std::vector<PDFDocumentToolFact> PDFAppPrepareFacts::getFacts() const
{
    std::vector<PDFDocumentToolFact> facts;
    if (m_straightenedPages > 0)
    {
        facts.push_back({ QString::fromLatin1(FACT_STRAIGHTENED), tr("Straightened"), formatPages(m_straightenedPages) });
    }
    if (m_splitPages > 0)
    {
        // "4 spreads → 8 pages"
        const QString spreads = m_splitPages == 1 ? tr("%Ln spread", nullptr, m_splitPages) : tr("%Ln spreads", nullptr, m_splitPages);
        facts.push_back({ QString::fromLatin1(FACT_SPLIT), tr("Split"), tr("%1 → %2").arg(spreads, formatPages(2 * m_splitPages)) });
    }
    if (m_croppedPages > 0)
    {
        facts.push_back({ QString::fromLatin1(FACT_CROPPED), tr("Cropped"), formatPages(m_croppedPages) });
    }
    if (m_removedLayerPages > 0)
    {
        const QString removed = m_removedLayerPages == 1 ? tr("%Ln page – recognize it again", nullptr, m_removedLayerPages)
                                                         : tr("%Ln pages – recognize them again", nullptr, m_removedLayerPages);
        facts.push_back({ QString::fromLatin1(FACT_LAYER_REMOVED), tr("Text layer from PDF4QT removed"), removed });
    }
    if (m_notChangedPages > 0)
    {
        // Owner 2026-12-20 (no frame): the pages the settings change that the write left as they are
        facts.push_back({ QString::fromLatin1(FACT_NOT_CHANGED), tr("Not changed"), formatPages(m_notChangedPages) });
    }

    // A split numbers the page labels again (pdfdocumenttool_preparescans.h, ISO 32000-2 12.4.2)
    facts.push_back({ QString::fromLatin1(FACT_CONTENT), tr("Content"), m_isLabelsRenumbered ? tr("Not re-encoded · page labels renumbered") : tr("Not re-encoded") });
    return facts;
}

void PDFAppPrepareFacts::fill(PDFAppToolResultInput* input) const
{
    if (!input || !m_isValid)
    {
        return;
    }

    input->title = getTitle();
    input->subtitle = getSubtitle();
    input->result.facts = getFacts();
}

QString PDFAppPrepareFacts::formatPages(int count)
{
    return count == 1 ? tr("%Ln page", nullptr, count) : tr("%Ln pages", nullptr, count);
}

QString PDFAppPrepareFacts::getNotesText(const PDFAppPrepareNotes& notes, bool isPast)
{
    if (notes.hasAnnotationsNotRotated && notes.hasTextOutsideCrop)
    {
        return isPast ? tr("Annotations of the straightened pages were not rotated; text outside the cropped area stays in the file.")
                      : tr("Annotations of the straightened pages are not rotated; text outside the cropped area stays in the file.");
    }
    if (notes.hasAnnotationsNotRotated)
    {
        return isPast ? tr("Annotations of the straightened pages were not rotated.") : tr("Annotations of the straightened pages are not rotated.");
    }
    if (notes.hasTextOutsideCrop)
    {
        return tr("Text outside the cropped area stays in the file.");
    }
    return QString();
}

}   // namespace pdf
