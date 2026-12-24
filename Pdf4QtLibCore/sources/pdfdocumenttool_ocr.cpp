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

#include "pdfdocumenttool_ocr.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentpageoperations.h"
#include "pdfform.h"
#include "pdfocrapplyplan.h"
#include "pdfocrapplyprocessor.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfprogress.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>

#include "pdfdbgheap.h"

#include <algorithm>
#include <set>
#include <utility>

namespace pdf
{

/// The progress of a write: everything goes to the sink of the run (the shell's), and every
/// written page is counted in the outcome too (the page of the tool reads it: frame 86). Any
/// thread, as the sink: it only forwards and counts atomically.
class PDFDocumentToolOcrProgress : public PDFProgressSink
{
public:
    explicit PDFDocumentToolOcrProgress(PDFProgressSink* sink, PDFOCRApplyOutcome* outcome) :
        m_sink(sink),
        m_outcome(outcome)
    {

    }

    virtual void start(size_t stepCount, ProgressStartupInfo startupInfo) override
    {
        if (m_sink)
        {
            m_sink->start(stepCount, std::move(startupInfo));
        }
        if (m_outcome)
        {
            m_outcome->setPageCount(int(stepCount));
        }
    }

    virtual void step() override
    {
        if (m_sink)
        {
            m_sink->step();
        }
        if (m_outcome)
        {
            m_outcome->addWrittenPage();
        }
    }

    virtual void finish() override
    {
        if (m_sink)
        {
            m_sink->finish();
        }
    }

private:
    PDFProgressSink* m_sink;
    PDFOCRApplyOutcome* m_outcome;
};

/// The runs of the plans of the tool (the apply and the removal of the text layer)
class PDFDocumentToolOcrHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolOcr)

public:
    PDFDocumentToolOcrHelper() = delete;

    /// Most notes of the writer shown as steps of a result (the rest is counted)
    static constexpr int MAXIMUM_NOTE_STEPS = 20;

    static PDFDocumentToolResult executeApply(const PDFOCRToolPlan& plan, const PDFOCRApplyWork& work, const PDFDocumentToolContext& context,
                                              bool isCertificationRemoved, const PDFOperationControl* control, PDFProgressSink* progress);
    static PDFDocumentToolResult executeRemoval(const PDFOCRToolPlan& plan, const PDFOCRApplyWork& work, const PDFDocumentToolContext& context, const PDFOperationControl* control, PDFProgressSink* progress);

    /// One phase of the progress: the processor reports no steps of its own
    static void startProgress(PDFProgressSink* progress, const QString& text);
    static void finishProgress(PDFProgressSink* progress);

    /// "1–3, 8" in the numbers of the default locale (O17); the pages are sorted first
    static QString formatPages(std::vector<PDFInteger> pages);

    /// "4–6: existing text · 7, 9: no text" - the reasons in their order, no recognized text
    static QString formatSkipped(const std::vector<PDFOCRApplySkippedPage>& skipped);

    /// The stable identifier of a reason for the data of an assistant ("existing-text")
    static QString getSkipReasonId(PDFOCRApplySkipReason reason);

    /// Stage O4: the stable identifier of the compression the write USED (PDFOCRApplyWork::compression is the
    /// confirmed write compression of the planner - a lossy mode only after its preview): "off", "lossless",
    /// "bitonal-text-scans", "custom"
    static QString getCompressionData(PDFOCRCompressionMode mode);

    static QJsonArray toPageNumbers(std::vector<PDFInteger> pages);
    static QJsonArray toSkippedData(const std::vector<PDFOCRApplySkippedPage>& skipped);

    /// "<name of the input><suffix>.pdf"
    static QString getSuggestedFileName(const PDFDocumentToolContext& context, const QString& suffix);

    /// The notes of the writer as warnings. They may quote recognized words (the writer names
    /// a word that overlaps a region): without CopyContent nothing of them is shown (decision D).
    static void addWriterNotes(PDFDocumentToolResult* result, const QStringList& notes, bool canCopyContent);

    static void addStep(PDFDocumentToolResult* result, const QString& text, PDFDocumentToolStep::State state, const QString& iconName = QString());

    /// The written document without its certification (ISO 32000-2, 12.8.2.2, Table 257: no
    /// level allows a change of the content of a page). The removal changes the signature fields
    /// of the pages, which the fingerprints of the layers cover: the layers written by the run
    /// are bound to their pages again (PDFOCRTextLayerWriter::rebindFingerprintsOfPages; the
    /// layer data are a page-piece dictionary, 14.5).
    static PDFDocumentPointer removeCertification(const PDFDocumentPointer& written, const std::vector<PDFInteger>& writtenPages, PDFInteger* signaturesRemoved);
};

void PDFDocumentToolOcrHelper::startProgress(PDFProgressSink* progress, const QString& text)
{
    if (progress)
    {
        PDFProgressPhase phase;
        phase.weight = 1;
        phase.text = text;
        progress->setPhases({ phase });
        progress->beginPhase(0);
        progress->start(1, ProgressStartupInfo{ false, text });
    }
}

void PDFDocumentToolOcrHelper::finishProgress(PDFProgressSink* progress)
{
    if (progress)
    {
        progress->step();
        progress->finish();
    }
}

QString PDFDocumentToolOcrHelper::formatPages(std::vector<PDFInteger> pages)
{
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    const QLocale locale;
    return PDFDocumentPageOperations::formatPageNumbers(pages, 6, [&locale](PDFInteger number) { return locale.toString(qlonglong(number)); });
}

QString PDFDocumentToolOcrHelper::formatSkipped(const std::vector<PDFOCRApplySkippedPage>& skipped)
{
    // Grouped by the reason, the reasons in the order of the enumeration
    std::map<PDFOCRApplySkipReason, std::vector<PDFInteger>> pagesByReason;
    for (const PDFOCRApplySkippedPage& page : skipped)
    {
        pagesByReason[page.reason].push_back(page.pageIndex);
    }

    QStringList parts;
    for (auto& [reason, pages] : pagesByReason)
    {
        parts << tr("%1: %2", "pages: the reason they are not written").arg(formatPages(std::move(pages)), PDFOCRApplyPlanner::getSkipReasonText(reason));
    }
    return parts.join(QStringLiteral(" · "));
}

QString PDFDocumentToolOcrHelper::getCompressionData(PDFOCRCompressionMode mode)
{
    switch (mode)
    {
        case PDFOCRCompressionMode::Off:
            return QStringLiteral("off");
        case PDFOCRCompressionMode::Lossless:
            return QStringLiteral("lossless");
        case PDFOCRCompressionMode::BitonalTextScans:
            return QStringLiteral("bitonal-text-scans");
        case PDFOCRCompressionMode::Custom:
            return QStringLiteral("custom");
    }
    return QStringLiteral("off");
}

QString PDFDocumentToolOcrHelper::getSkipReasonId(PDFOCRApplySkipReason reason)
{
    switch (reason)
    {
        case PDFOCRApplySkipReason::NotRecognized:
            return QStringLiteral("not-recognized");
        case PDFOCRApplySkipReason::Failed:
            return QStringLiteral("failed");
        case PDFOCRApplySkipReason::ExistingText:
            return QStringLiteral("existing-text");
        case PDFOCRApplySkipReason::Skipped:
            return QStringLiteral("skipped");
        case PDFOCRApplySkipReason::Outdated:
            return QStringLiteral("outdated");
        case PDFOCRApplySkipReason::ReviewOnly:
            return QStringLiteral("review-only");
        case PDFOCRApplySkipReason::ExportOnlyEngine:
            return QStringLiteral("export-only-engine");
        case PDFOCRApplySkipReason::InvalidResult:
            return QStringLiteral("invalid-result");
        case PDFOCRApplySkipReason::NoText:
            return QStringLiteral("no-text");
        case PDFOCRApplySkipReason::NoReviewedWord:
            return QStringLiteral("no-reviewed-word");
        case PDFOCRApplySkipReason::InWork:
            return QStringLiteral("in-work");
        case PDFOCRApplySkipReason::NoOwnLayer:
            return QStringLiteral("no-own-layer");
    }

    Q_ASSERT(false);
    return QString();
}

QJsonArray PDFDocumentToolOcrHelper::toPageNumbers(std::vector<PDFInteger> pages)
{
    std::sort(pages.begin(), pages.end());
    QJsonArray numbers;
    for (const PDFInteger pageIndex : pages)
    {
        numbers.append(qint64(pageIndex + 1));
    }
    return numbers;
}

QJsonArray PDFDocumentToolOcrHelper::toSkippedData(const std::vector<PDFOCRApplySkippedPage>& skipped)
{
    QJsonArray items;
    for (const PDFOCRApplySkippedPage& page : skipped)
    {
        QJsonObject item;
        item.insert(QStringLiteral("page"), qint64(page.pageIndex + 1));
        item.insert(QStringLiteral("reason"), getSkipReasonId(page.reason));
        items.append(item);
    }
    return items;
}

QString PDFDocumentToolOcrHelper::getSuggestedFileName(const PDFDocumentToolContext& context, const QString& suffix)
{
    const QString baseName = context.documents.empty() ? QString() : QFileInfo(context.documents.front().fileName).completeBaseName();
    return (baseName.isEmpty() ? QStringLiteral("document") : baseName) + suffix + QStringLiteral(".pdf");
}

void PDFDocumentToolOcrHelper::addStep(PDFDocumentToolResult* result, const QString& text, PDFDocumentToolStep::State state, const QString& iconName)
{
    PDFDocumentToolStep step;
    step.text = text;
    step.state = state;
    step.iconName = iconName;
    result->steps.push_back(std::move(step));
}

void PDFDocumentToolOcrHelper::addWriterNotes(PDFDocumentToolResult* result, const QStringList& notes, bool canCopyContent)
{
    if (notes.isEmpty())
    {
        return;
    }

    if (!canCopyContent)
    {
        addStep(result, tr("%Ln note(s) of the writing are not shown: they may quote recognized text, and the document does not allow copying its content.", nullptr, int(notes.size())),
                PDFDocumentToolStep::State::Warning);
        return;
    }

    const int shown = int(qMin<qsizetype>(notes.size(), MAXIMUM_NOTE_STEPS));
    for (int i = 0; i < shown; ++i)
    {
        addStep(result, notes[i], PDFDocumentToolStep::State::Warning);
    }
    if (notes.size() > shown)
    {
        addStep(result, tr("%Ln more note(s) of the writing.", nullptr, int(notes.size() - shown)), PDFDocumentToolStep::State::Warning);
    }
}

PDFDocumentPointer PDFDocumentToolOcrHelper::removeCertification(const PDFDocumentPointer& written, const std::vector<PDFInteger>& writtenPages, PDFInteger* signaturesRemoved)
{
    PDFDocument decertified = PDFDocMDPPermissions::removeCertification(*written, signaturesRemoved);

    std::vector<std::pair<PDFInteger, PDFInteger>> pages;
    for (const PDFInteger pageIndex : writtenPages)
    {
        pages.emplace_back(pageIndex, pageIndex);
    }

    PDFDocumentBuilder builder(&decertified);
    if (!PDFOCRTextLayerWriter::rebindFingerprintsOfPages(&builder, written.data(), &decertified, pages).empty())
    {
        PDFDocument rebound = builder.build();
        return PDFDocumentPointer(new PDFDocument(PDFObjectStorage(rebound.getStorage()), written->getInfo()->version, written->getSourceDataHash()));
    }

    return PDFDocumentPointer(new PDFDocument(std::move(decertified)));
}

PDFDocumentToolResult PDFDocumentToolOcrHelper::executeApply(const PDFOCRToolPlan& plan, const PDFOCRApplyWork& work, const PDFDocumentToolContext& context,
                                                             bool isCertificationRemoved, const PDFOperationControl* control, PDFProgressSink* progress)
{
    const PDFDocument* document = context.getDocument();
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }

    // The one transaction of the core (PDFOCRApplyProcessor::execute): the pages are verified
    // again, the images compressed, the invisible text layer written (ISO 32000-2, 9.3.6, text
    // rendering mode 3; a tagged document gets it as an artifact, 14.8.2.2), the layer data as a
    // page-piece dictionary (14.5), the unverified declaration of conformance of a copy removed
    // from the metadata (14.3.2), every written page validated. The document of the run is never
    // changed: a stop or an error leaves it as it was.
    // One phase with the count of the written pages (frame 86: "page 31 of 43"); the processor
    // starts its part and steps it per page, the outcome counts the pages for the page of the tool
    if (progress)
    {
        PDFProgressPhase phase;
        phase.weight = 1;
        phase.text = tr("Writing the text layer");
        phase.showCount = true;
        progress->setPhases({ phase });
        progress->beginPhase(0);
    }
    PDFDocumentToolOcrProgress pageProgress(progress, plan.outcome.get());
    const PDFOCRApplyProcessor::Result written = PDFOCRApplyProcessor::execute(work.facts.createContext(document), work.processorPlan, control, &pageProgress);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }

    if (!written.isSuccess())
    {
        // The error of the writer may quote a recognized word (a word over the existing text):
        // without CopyContent it is not shown (decision D). The page that failed (frame 94) is a
        // number, never text.
        const QString detail = work.facts.canCopyContent ? written.errorMessage
                                                         : tr("The details are not shown: they may quote recognized text, and the document does not allow copying its content.");
        PDFDocumentToolResult failed = PDFDocumentToolResult::createFailed(tr("The text layer was not written; the document was not changed. %1").arg(detail));
        if (written.failedPageIndex >= 0)
        {
            failed.data.insert(QString::fromLatin1(PDFDocumentToolOcr::DATA_FAILED_PAGE), qint64(written.failedPageIndex + 1));

            // Frame 94: the reason in the box, in a field of its own (the message repeats the title of the dialog)
            if (work.facts.canCopyContent && !written.failedPageDetail.isEmpty())
            {
                failed.data.insert(QString::fromLatin1(PDFDocumentToolOcr::DATA_FAILED_DETAIL), written.failedPageDetail);
            }
        }
        return failed;
    }

    const PDFOCRTextLayerWriter::Report& report = written.report;
    if (!written.document)
    {
        // Frame 90: the same text layer is in the document already
        if (progress)
        {
            progress->start(1, ProgressStartupInfo{ false, tr("Writing the text layer") });
        }
        finishProgress(progress);
        if (!report.unchangedPages.empty())
        {
            return PDFDocumentToolResult::createNothingToDo(tr("Nothing to write – the document already has this text layer. The text layer of %Ln page(s) is identical to the one in the document; nothing was changed.",
                                                               nullptr, int(report.unchangedPages.size())));
        }
        return PDFDocumentToolResult::createNothingToDo(tr("Nothing was written: no page has text to write."));
    }

    PDFDocumentPointer output = written.document;
    std::map<PDFInteger, QByteArray> fingerprints = written.fingerprints;
    PDFInteger certificationSignaturesRemoved = 0;
    if (isCertificationRemoved)
    {
        output = removeCertification(output, report.writtenPages, &certificationSignaturesRemoved);

        // The fingerprints of the pages in the document the result carries (bounded by the pages of the plan)
        for (auto& [pageIndex, fingerprint] : fingerprints)
        {
            fingerprint = PDFOCRPagePreparer::computePageFingerprint(output.data(), pageIndex);
        }
    }

    // A stop before the outcome is filled: nothing of the run is used. The page may have given the
    // plan up while the write ran (R10c-7): nothing of the run is used either.
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }
    if (plan.outcome && plan.outcome->isAbandoned())
    {
        return PDFDocumentToolResult::createNothingToDo(PDFDocumentToolOcr::getAbandonedPlanText());
    }

    // The processor has finished its part (the written pages counted); the phases are done
    if (progress)
    {
        progress->finishPhases();
    }

    // What the run has written, for PDFOCRDocumentState::setAppliedRevision of the page
    if (plan.outcome)
    {
        plan.outcome->setWrittenFingerprints(fingerprints);
    }

    const PDFOCRApplyForecast& forecast = work.forecast;
    const QLocale locale;
    const int writtenCount = int(report.writtenPages.size());

    PDFDocumentToolResult result;
    result.message = tr("Text layer ready for %Ln page(s).", nullptr, writtenCount);

    PDFDocumentToolOutputDocument changed;
    changed.kind = PDFDocumentToolOutputDocument::Kind::Changed;
    changed.inputIndex = 0;
    changed.document = output;
    changed.flags = (isCertificationRemoved || written.conformanceRemoved) ? PDFModifiedDocument::ModificationFlags(PDFModifiedDocument::Reset) : PDFModifiedDocument::ModificationFlags(PDFModifiedDocument::PageContents);
    changed.suggestedFileName = getSuggestedFileName(context, QStringLiteral("_OCR"));
    result.documents.push_back(std::move(changed));

    // The facts of the frames 87 - 89
    const QString pagesValue = forecast.usedAllResults ? tr("%Ln page(s) with a result (no checked page has one)", nullptr, writtenCount)
                                                       : tr("%1 of %Ln checked page(s) get a text layer", nullptr, forecast.requestedPageCount).arg(locale.toString(writtenCount));
    result.facts.push_back({ QStringLiteral("pages"), tr("Pages"), pagesValue });
    if (work.onlyReviewedWords)
    {
        result.facts.push_back({ QStringLiteral("words"), tr("Words written"), tr("%1 reviewed of %2").arg(locale.toString(report.writtenWords), locale.toString(forecast.wordCount)) });
    }
    else
    {
        result.facts.push_back({ QStringLiteral("words"), tr("Words"), locale.toString(report.writtenWords) });
    }
    result.facts.push_back({ QStringLiteral("review"), tr("Still to review"), locale.toString(forecast.reviewWordCount) });
    result.facts.push_back({ QStringLiteral("compression"), tr("Compression"), PDFOCRCompressionSettings::getModeName(work.compression.mode) });

    if (!report.unchangedPages.empty())
    {
        result.facts.push_back({ QStringLiteral("unchanged"), tr("Unchanged"), tr("%1 · the same text layer is in the document already").arg(formatPages(report.unchangedPages)) });
    }
    if (!report.removedPages.empty())
    {
        result.facts.push_back({ QStringLiteral("layerRemoved"), tr("Layer removed"), tr("%1 · no text left, the old text layer from PDF4QT was removed").arg(formatPages(report.removedPages)) });
    }

    // Not written: the pages the plan left out, the pages without text of the writer and the pages
    // whose content changed before the run (verified again by the processor)
    std::vector<PDFOCRApplySkippedPage> notWritten = forecast.skipped;
    std::set<PDFInteger> accounted(report.writtenPages.cbegin(), report.writtenPages.cend());
    accounted.insert(report.unchangedPages.cbegin(), report.unchangedPages.cend());
    accounted.insert(report.removedPages.cbegin(), report.removedPages.cend());
    for (const PDFInteger pageIndex : report.skippedPages)
    {
        notWritten.push_back({ pageIndex, PDFOCRApplySkipReason::NoText });
        accounted.insert(pageIndex);
    }
    for (const PDFInteger pageIndex : work.processorPlan.getPages())
    {
        if (!accounted.count(pageIndex))
        {
            notWritten.push_back({ pageIndex, PDFOCRApplySkipReason::Outdated });
        }
    }
    if (!notWritten.empty())
    {
        result.facts.push_back({ QStringLiteral("notWritten"), tr("Not written"), formatSkipped(notWritten) });
    }

    if (work.facts.isTagged)
    {
        result.facts.push_back({ QStringLiteral("tagged"), tr("Tagged document"), tr("Artifact text layer · structure tree preserved") });
    }

    // The warnings of the frame 88 and the notices of the frames 91 and 93
    if (work.onlyReviewedWords)
    {
        addStep(&result, tr("Only %Ln reviewed word(s) were written: the text layer is incomplete.", nullptr, report.writtenWords), PDFDocumentToolStep::State::Warning, QStringLiteral("ocr-review"));
    }
    if (written.compressionReport.isChanged())
    {
        addStep(&result, tr("The scanned images were compressed: an OCR project saved before no longer matches the changed pages."), PDFDocumentToolStep::State::Warning, QStringLiteral("ocr-project"));
    }
    if (written.conformanceRemoved)
    {
        addStep(&result, PDFDocumentToolOcr::getConformanceRemovedText(work.facts.conformanceDeclarations), PDFDocumentToolStep::State::Warning);
        PDFDocumentTool::addConformanceFact(&result, work.facts.conformanceDeclarations);
    }
    if (work.facts.hasSignatures && !isCertificationRemoved)
    {
        // The shell saves a signed document by an incremental update (ISO 32000-2, 7.5.6)
        addStep(&result, tr("The document is signed. Writing the text layer changes the content; the signatures may become invalid depending on their type and the way of saving. A copy keeps the signed file unchanged."),
                PDFDocumentToolStep::State::Warning);
    }
    addStep(&result, tr("Correcting the text does not redact the scanned image."), PDFDocumentToolStep::State::Done, QStringLiteral("info"));
    addWriterNotes(&result, report.messages, work.facts.canCopyContent);

    // The data of an assistant: page numbers and counts, never recognized text
    result.data.insert(QStringLiteral("writtenPages"), toPageNumbers(report.writtenPages));
    result.data.insert(QStringLiteral("unchangedPages"), toPageNumbers(report.unchangedPages));
    result.data.insert(QStringLiteral("layerRemovedPages"), toPageNumbers(report.removedPages));
    result.data.insert(QStringLiteral("notWritten"), toSkippedData(notWritten));
    result.data.insert(QStringLiteral("writtenWords"), report.writtenWords);
    result.data.insert(QStringLiteral("usedAllResults"), forecast.usedAllResults);
    result.data.insert(QStringLiteral("compression"), PDFDocumentToolOcrHelper::getCompressionData(work.compression.mode));
    result.data.insert(QStringLiteral("signatureCount"), PDFForm::getSignatureCount(document));
    result.data.insert(QStringLiteral("signatureImpact"), QStringLiteral("incremental-save"));
    result.data.insert(QStringLiteral("certified"), isCertificationRemoved);
    if (isCertificationRemoved)
    {
        PDFDocMDPPermissions::addCertificationRemoved(&result, certificationSignaturesRemoved);
    }
    return result;
}

PDFDocumentToolResult PDFDocumentToolOcrHelper::executeRemoval(const PDFOCRToolPlan& plan, const PDFOCRApplyWork& work, const PDFDocumentToolContext& context, const PDFOperationControl* control, PDFProgressSink* progress)
{
    const PDFDocument* document = context.getDocument();
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }

    // The removal of the core (PDFOCRApplyProcessor::removeLayers): only the verified objects of
    // the own layer go - its content streams, its font when no page uses it, the page-piece
    // dictionary of the layer (ISO 32000-2, 14.5); the foreign content stays
    startProgress(progress, tr("Removing the text layer"));
    const PDFOCRApplyProcessor::Result removed = PDFOCRApplyProcessor::removeLayers(work.facts.createContext(document), work.forecast.pagesToWrite, control);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }

    if (!removed.isSuccess())
    {
        return PDFDocumentToolResult::createFailed(tr("The text layer was not removed; the document was not changed. %1").arg(removed.errorMessage));
    }

    finishProgress(progress);

    // A page without the layer is counted, it is no error (frame 113)
    const std::vector<PDFInteger>& removedPages = removed.report.writtenPages;
    std::vector<PDFOCRApplySkippedPage> withoutLayer = work.forecast.skipped;
    const std::set<PDFInteger> removedSet(removedPages.cbegin(), removedPages.cend());
    for (const PDFInteger pageIndex : work.forecast.pagesToWrite)
    {
        if (!removedSet.count(pageIndex))
        {
            withoutLayer.push_back({ pageIndex, PDFOCRApplySkipReason::NoOwnLayer });
        }
    }

    if (!removed.document)
    {
        return PDFDocumentToolResult::createNothingToDo(PDFOCRApplyPlanner::getNoLayerToRemoveText());
    }

    // The fingerprints of the changed pages in the document without the layer, whose result matched
    // the page in the revision of the plan: the page binds those results to them, not applied
    // (PDFOCRDocumentState::setRemovedRevision) - the content is the content they were recognized
    // on. A result, which did not match (the page changed outside while it kept the layer), is not
    // bound: it stays what it was. Bounded by the removed pages.
    const std::set<PDFInteger> matchingSet(work.matchingPages.cbegin(), work.matchingPages.cend());
    std::map<PDFInteger, QByteArray> fingerprints;
    for (const PDFInteger pageIndex : removedPages)
    {
        if (matchingSet.count(pageIndex))
        {
            fingerprints[pageIndex] = PDFOCRPagePreparer::computePageFingerprint(removed.document.data(), pageIndex, std::set<PDFObjectReference>(), control);
        }
    }

    // A stop before the outcome is filled: nothing of the run is used; neither when the page gave
    // the plan up while the removal ran (R10c-7)
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }
    if (plan.outcome && plan.outcome->isAbandoned())
    {
        return PDFDocumentToolResult::createNothingToDo(PDFDocumentToolOcr::getAbandonedPlanText());
    }
    if (plan.outcome)
    {
        plan.outcome->setWrittenFingerprints(std::move(fingerprints));
    }

    PDFDocumentToolResult result;
    result.message = tr("Text layer from PDF4QT removed from %Ln page(s).", nullptr, int(removedPages.size()));

    PDFDocumentToolOutputDocument changed;
    changed.kind = PDFDocumentToolOutputDocument::Kind::Changed;
    changed.inputIndex = 0;
    changed.document = removed.document;
    changed.flags = PDFModifiedDocument::PageContents;
    changed.suggestedFileName = getSuggestedFileName(context, QString());
    result.documents.push_back(std::move(changed));

    // The facts of the frame 113
    result.facts.push_back({ QStringLiteral("pages"), tr("Pages"), formatPages(removedPages) });
    result.facts.push_back({ QStringLiteral("removed"), tr("Removed"), tr("Text layer from PDF4QT with its private data") });
    result.facts.push_back({ QStringLiteral("kept"), tr("Kept"), tr("Original content and the text of other tools") });
    if (!withoutLayer.empty())
    {
        result.facts.push_back({ QStringLiteral("notChanged"), tr("Not changed"), formatSkipped(withoutLayer) });
    }

    // Frame 112: an incremental update keeps the previous revision in the file (ISO 32000-2, 7.5.6)
    addStep(&result, tr("An incremental save can keep the previous revision in the file – to remove sensitive content safely, use Redact Content and a full save."),
            PDFDocumentToolStep::State::Done, QStringLiteral("info"));
    if (work.facts.hasSignatures)
    {
        addStep(&result, tr("The document is signed. Removing the text layer changes the content; the signatures may become invalid depending on their type and the way of saving. A copy keeps the signed file unchanged."),
                PDFDocumentToolStep::State::Warning);
    }

    result.data.insert(QStringLiteral("removedPages"), toPageNumbers(removedPages));
    result.data.insert(QStringLiteral("notChanged"), toSkippedData(withoutLayer));
    result.data.insert(QStringLiteral("signatureCount"), PDFForm::getSignatureCount(document));
    result.data.insert(QStringLiteral("signatureImpact"), QStringLiteral("incremental-save"));
    return result;
}

// -------------------------------------------------------------------------
// PDFOCRApplyOutcome
// -------------------------------------------------------------------------

void PDFOCRApplyOutcome::setWrittenFingerprints(std::map<PDFInteger, QByteArray> fingerprints)
{
    QMutexLocker lock(&m_mutex);
    m_fingerprints = std::move(fingerprints);
    m_isWritten = true;
}

bool PDFOCRApplyOutcome::getWrittenFingerprints(std::map<PDFInteger, QByteArray>* fingerprints) const
{
    QMutexLocker lock(&m_mutex);
    if (fingerprints)
    {
        *fingerprints = m_fingerprints;
    }
    return m_isWritten;
}

void PDFOCRApplyOutcome::addWrittenPage()
{
    m_writtenPageCount.fetch_add(1, std::memory_order_relaxed);
}

int PDFOCRApplyOutcome::getWrittenPageCount() const
{
    return m_writtenPageCount.load(std::memory_order_relaxed);
}

void PDFOCRApplyOutcome::setPageCount(int count)
{
    m_pageCount.store(count, std::memory_order_relaxed);
}

int PDFOCRApplyOutcome::getPageCount() const
{
    return m_pageCount.load(std::memory_order_relaxed);
}

void PDFOCRApplyOutcome::abandon()
{
    QMutexLocker lock(&m_mutex);
    m_isAbandoned = true;
}

bool PDFOCRApplyOutcome::isAbandoned() const
{
    QMutexLocker lock(&m_mutex);
    return m_isAbandoned;
}

// -------------------------------------------------------------------------
// PDFDocumentToolOcr
// -------------------------------------------------------------------------

PDFDocumentToolOcr::PDFDocumentToolOcr(PDFOCRToolPlan plan) :
    m_plan(std::move(plan))
{

}

QString PDFDocumentToolOcr::getModeOf(PDFOCRToolPlan::Kind kind)
{
    return QString::fromLatin1(kind == PDFOCRToolPlan::Kind::RemoveLayer ? MODE_REMOVE_LAYER : MODE_APPLY);
}

QString PDFDocumentToolOcr::getConformanceRemovedText(const QStringList& declarations)
{
    return tr("The document declares %1. PDF4QT cannot keep that conformance when it adds the text layer: the result is an ordinary PDF without the declaration.").arg(declarations.join(QStringLiteral(", ")));
}

QString PDFDocumentToolOcr::getModeMismatchText()
{
    return tr("The action of the run does not match its plan. Nothing was written; repeat the action.");
}

bool PDFDocumentToolOcr::isModeMismatch(const QVariantMap& parameters) const
{
    // The plan is the action; a missing parameter takes the default of the definition (apply)
    if (m_plan.kind == PDFOCRToolPlan::Kind::None)
    {
        return false;
    }

    const QString mode = parameters.value(QString::fromLatin1(PARAMETER_MODE), QString::fromLatin1(MODE_APPLY)).toString();
    return mode != getModeOf(m_plan.kind);
}

std::vector<PDFDocumentToolParameterError> PDFDocumentToolOcr::validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const
{
    std::vector<PDFDocumentToolParameterError> errors = PDFDocumentTool::validate(context, parameters);
    if (isModeMismatch(parameters))
    {
        errors.push_back({ QString::fromLatin1(PARAMETER_MODE), getModeMismatchText() });
    }
    return errors;
}

QString PDFDocumentToolOcr::getId() const
{
    return QString::fromLatin1(TOOL_ID);
}

PDFDocumentToolParameterDefinitions PDFDocumentToolOcr::getParameters() const
{
    using Definition = PDFDocumentToolParameterDefinition;

    // The run through the shell has one parameter; the settings of the recognition are no
    // parameters of the tool (they live in PDFOCRSettings - one home per value)
    PDFDocumentToolParameterDefinitions definitions;
    definitions.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_MODE), QT_TR_NOOP("Action"),
                                                 QT_TR_NOOP("What the run does with the text layer"),
                                                 {
                                                     { QString::fromLatin1(MODE_APPLY), QT_TR_NOOP("Apply to PDF"), QT_TR_NOOP("Writes the invisible text layer of the recognized pages"), QString() },
                                                     { QString::fromLatin1(MODE_REMOVE_LAYER), QT_TR_NOOP("Remove the text layer"), QT_TR_NOOP("Removes the text layer written by PDF4QT"), QString() }
                                                 },
                                                 QString::fromLatin1(MODE_APPLY)).setStored(false));
    return definitions;
}

bool PDFDocumentToolOcr::isPageChange(const QVariantMap& parameters) const
{
    // Both actions of the run through the shell rewrite the content of the pages
    Q_UNUSED(parameters);
    return true;
}

std::vector<PDFSecurityHandler::Permission> PDFDocumentToolOcr::getRequiredPermissions(const QVariantMap& parameters) const
{
    // Both actions write into the document
    Q_UNUSED(parameters);
    return { PDFSecurityHandler::Permission::Modify };
}

QString PDFDocumentToolOcr::getNoPlanText()
{
    return tr("There is nothing to write: recognize the pages first.");
}

QString PDFDocumentToolOcr::getAbandonedPlanText()
{
    return tr("Nothing was written: the tool was busy when the write started. Apply to PDF again when its work ends.");
}

PDFDocumentToolResult PDFDocumentToolOcr::execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    if (m_plan.kind == PDFOCRToolPlan::Kind::None)
    {
        return PDFDocumentToolResult::createNothingToDo(getNoPlanText());
    }

    // The plan belongs to one revision: the snapshot of this run must be that very document
    if (!m_plan.ticket.isOfDocument(context.getDocument()))
    {
        return PDFDocumentToolResult::createFailed(PDFOCRDocumentState::getStalePlanText());
    }

    // One home of the action: the plan. A parameter that says another action is refused.
    if (isModeMismatch(parameters))
    {
        return PDFDocumentToolResult::createFailed(getModeMismatchText());
    }

    return executePlan(context, control, progress);
}

PDFDocumentToolResult PDFDocumentToolOcr::executePlan(const PDFDocumentToolContext& context, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    // The work of the planner (PDFOCRApplyPlanner::createPlan); a plan without it writes nothing
    const PDFOCRApplyWork* work = std::any_cast<PDFOCRApplyWork>(&m_plan.work);
    if (!work)
    {
        return PDFDocumentToolResult::createNothingToDo(getNoPlanText());
    }

    // The page gave the plan up (its run started while the tool was busy): nothing is written
    if (m_plan.outcome && m_plan.outcome->isAbandoned())
    {
        return PDFDocumentToolResult::createNothingToDo(getAbandonedPlanText());
    }

    PDFDocumentToolResult result;
    if (m_plan.kind == PDFOCRToolPlan::Kind::RemoveLayer)
    {
        result = PDFDocumentToolOcrHelper::executeRemoval(m_plan, *work, context, control, progress);
    }
    else
    {
        // The certification rule of the shell for a run that changes the pages (ISO 32000-2,
        // 12.8.2.2, Table 257): the result of a certified document carries no broken certification
        const bool isCertificationRemoved = PDFDocMDPPermissions::isCertificationRemovedBy(context.getDocument(), getOutputTraits(QVariantMap()));
        result = PDFDocumentToolOcrHelper::executeApply(m_plan, *work, context, isCertificationRemoved, control, progress);
    }

    // The page gave the plan up while the run wrote (R10c-7): the written document is never returned
    if (m_plan.outcome && m_plan.outcome->isAbandoned() && !result.documents.empty())
    {
        return PDFDocumentToolResult::createNothingToDo(getAbandonedPlanText());
    }
    return result;
}

}   // namespace pdf
