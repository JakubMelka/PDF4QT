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

#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrheadlessrun.h"
#include "pdfocrmodel.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrsession.h"

#include "pdfdbgheap.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace pdf
{

/// The decisions of the planner over the pages of one request
class PDFOCRApplyPlannerHelper
{
public:
    PDFOCRApplyPlannerHelper() = delete;

    /// The pages of a request with their decisions
    struct Selection
    {
        std::vector<PDFInteger> pages;
        std::vector<PDFOCRApplySkippedPage> skipped;
        bool usedAllResults = false;
        int requestedPageCount = 0;
    };

    /// The decision of a page for a selection (decide, or the kept one of PDFOCRApplyForecastCache)
    using Decider = std::function<std::optional<PDFOCRApplySkipReason>(PDFInteger)>;

    /// The selection of a request by the rule of the class PDFOCRApplyPlanner
    static Selection select(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request);
    static Selection select(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, const Decider& decider);

    /// The decision and the counts of one page of a forecast (its words once)
    static PDFOCRApplyForecastCache::PageForecast computePage(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request,
                                                              const PDFOCRReviewCriteria& criteria, PDFInteger pageIndex);

    /// The forecast of a selection; the counts of the pages to write by \p getPage
    static PDFOCRApplyForecast createForecast(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, Selection selection,
                                              const std::function<const PDFOCRApplyForecastCache::PageForecast&(PDFInteger)>& getPage);

    /// The decision of one page: nullopt = the page is written (removed for a removal)
    static std::optional<PDFOCRApplySkipReason> decide(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, PDFInteger pageIndex);
    static std::optional<PDFOCRApplySkipReason> decideApply(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, PDFInteger pageIndex);
    static std::optional<PDFOCRApplySkipReason> decideRemoval(const PDFOCRDocumentState* state, PDFInteger pageIndex);

    /// The result has a usable word the writer writes (with \p onlyReviewed a reviewed one).
    /// Bounded by the words of the page (pdfocrmodel.h).
    static bool hasWordToWrite(const PDFOCRPageResult& result, bool onlyReviewed);

    /// The page has text already (the skip of the recognition was for the existing text)
    static bool hasExistingText(const PDFOCRDocumentState* state, const PDFOCRPageResult& result, PDFInteger pageIndex);

    /// The engine of the result gives results that can only be exported
    static bool isExportOnlyEngine(const QString& engineId);

    /// Takes the pages \p candidates by their decisions; \returns a page is written
    static bool collect(const Decider& decider, const std::vector<PDFInteger>& candidates, Selection* selection);
};

bool PDFOCRApplyPlannerHelper::hasWordToWrite(const PDFOCRPageResult& result, bool onlyReviewed)
{
    for (const PDFOCRBlock& block : result.blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            for (const PDFOCRWord& word : line.words)
            {
                // The rule of the writer (PDFOCRTextLayerWriter::createContentStream): a usable word,
                // with "only reviewed" one that is not Unreviewed
                if (word.isUsable() && (!onlyReviewed || word.reviewState != PDFOCRReviewState::Unreviewed))
                {
                    return true;
                }
            }
        }
    }
    return false;
}

bool PDFOCRApplyPlannerHelper::hasExistingText(const PDFOCRDocumentState* state, const PDFOCRPageResult& result, PDFInteger pageIndex)
{
    const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(pageIndex);
    const PDFOCRPageAnalysis& facts = analysis ? *analysis : result.analysis;
    return facts.hasUsableVisibleText() || facts.hasInvisibleText;
}

bool PDFOCRApplyPlannerHelper::isExportOnlyEngine(const QString& engineId)
{
    if (engineId.isEmpty())
    {
        return false;
    }

    const std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(engineId);
    return factory && factory->getCapabilities().isExportOnly;
}

std::optional<PDFOCRApplySkipReason> PDFOCRApplyPlannerHelper::decideApply(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, PDFInteger pageIndex)
{
    // A page of the running job: its result is about to be replaced
    if (state->isPageInWork(pageIndex))
    {
        return PDFOCRApplySkipReason::InWork;
    }

    const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
    if (!result)
    {
        return PDFOCRApplySkipReason::NotRecognized;
    }

    switch (result->state)
    {
        case PDFOCRPageState::Done:
        case PDFOCRPageState::NoText:
            break;

        case PDFOCRPageState::Stale:
            return PDFOCRApplySkipReason::Outdated;

        case PDFOCRPageState::Error:
            return PDFOCRApplySkipReason::Failed;

        case PDFOCRPageState::Skipped:
            return hasExistingText(state, *result, pageIndex) ? PDFOCRApplySkipReason::ExistingText : PDFOCRApplySkipReason::Skipped;

        case PDFOCRPageState::Pending:
        case PDFOCRPageState::Preparing:
        case PDFOCRPageState::Recognizing:
        case PDFOCRPageState::Canceled:
            return PDFOCRApplySkipReason::NotRecognized;
    }

    // A result is written only on the content it was recognized on (Pending or Changed never)
    if (state->getResultMatch(pageIndex) != PDFOCRDocumentState::ResultMatch::Matching)
    {
        return PDFOCRApplySkipReason::Outdated;
    }

    if (result->reviewOnly)
    {
        return PDFOCRApplySkipReason::ReviewOnly;
    }

    if (isExportOnlyEngine(result->provenance.engineId))
    {
        return PDFOCRApplySkipReason::ExportOnlyEngine;
    }

    // The validation of the writer (PDFOCRApplyProcessor::createPlan): a result it would refuse
    // is no page to write
    if (!PDFOCRValidator::validate(*result).isEmpty())
    {
        return PDFOCRApplySkipReason::InvalidResult;
    }

    // Without a word to write, a page with the layer from PDF4QT loses its obsolete layer (the
    // writer, AT-18); any other page has nothing to write
    const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(pageIndex);
    const bool hasOwnLayer = analysis && analysis->hasOwnOCRLayer;
    if (!hasWordToWrite(*result, false))
    {
        return hasOwnLayer ? std::nullopt : std::optional<PDFOCRApplySkipReason>(PDFOCRApplySkipReason::NoText);
    }
    if (request.onlyReviewedWords && !hasWordToWrite(*result, true))
    {
        return hasOwnLayer ? std::nullopt : std::optional<PDFOCRApplySkipReason>(PDFOCRApplySkipReason::NoReviewedWord);
    }

    return std::nullopt;
}

std::optional<PDFOCRApplySkipReason> PDFOCRApplyPlannerHelper::decideRemoval(const PDFOCRDocumentState* state, PDFInteger pageIndex)
{
    if (state->isPageInWork(pageIndex))
    {
        return PDFOCRApplySkipReason::InWork;
    }

    // A page whose analysis is not known yet is tried: the processor removes only a verified layer
    const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(pageIndex);
    if (analysis && !analysis->hasOwnOCRLayer)
    {
        return PDFOCRApplySkipReason::NoOwnLayer;
    }

    return std::nullopt;
}

std::optional<PDFOCRApplySkipReason> PDFOCRApplyPlannerHelper::decide(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, PDFInteger pageIndex)
{
    return request.kind == PDFOCRToolPlan::Kind::RemoveLayer ? decideRemoval(state, pageIndex) : decideApply(state, request, pageIndex);
}

bool PDFOCRApplyPlannerHelper::collect(const Decider& decider, const std::vector<PDFInteger>& candidates, Selection* selection)
{
    selection->pages.clear();
    selection->skipped.clear();
    selection->requestedPageCount = int(candidates.size());

    // Bounded by the candidates (pages of the held revision)
    for (const PDFInteger pageIndex : candidates)
    {
        const std::optional<PDFOCRApplySkipReason> reason = decider(pageIndex);
        if (reason)
        {
            selection->skipped.push_back({ pageIndex, *reason });
        }
        else
        {
            selection->pages.push_back(pageIndex);
        }
    }

    return !selection->pages.empty();
}

PDFOCRApplyPlannerHelper::Selection PDFOCRApplyPlannerHelper::select(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request)
{
    return select(state, request, [state, &request](PDFInteger pageIndex) { return decide(state, request, pageIndex); });
}

PDFOCRApplyPlannerHelper::Selection PDFOCRApplyPlannerHelper::select(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, const Decider& decider)
{
    Selection selection;
    if (!state || !state->getEnvironment() || request.kind == PDFOCRToolPlan::Kind::None)
    {
        return selection;
    }

    // The checked pages of the held revision (the state keeps only pages of the document)
    const PDFInteger pageCount = state->getPageCount();
    std::vector<PDFInteger> checked;
    for (const PDFInteger pageIndex : state->getCheckedPages())
    {
        if (pageIndex >= 0 && pageIndex < pageCount && !request.excludedPages.count(pageIndex))
        {
            checked.push_back(pageIndex);
        }
    }

    if (collect(decider, checked, &selection) || request.kind == PDFOCRToolPlan::Kind::RemoveLayer)
    {
        return selection;
    }

    // No checked page has a writable result: every page with a record of the session in the held
    // revision (inventory AP03, frame 89), never an excluded page. The parking indices are no pages
    // (isParkingIndex).
    std::vector<PDFInteger> records;
    for (const PDFInteger pageIndex : state->getSession()->getPages())
    {
        if (pageIndex >= 0 && pageIndex < pageCount && !request.excludedPages.count(pageIndex))
        {
            records.push_back(pageIndex);
        }
    }

    Selection allResults;
    if (collect(decider, records, &allResults))
    {
        allResults.usedAllResults = true;
        return allResults;
    }

    return selection;
}

std::vector<PDFInteger> PDFOCRApplyPlanner::getPagesToWrite(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request)
{
    return PDFOCRApplyPlannerHelper::select(state, request).pages;
}

PDFOCRApplyForecastCache::PageForecast PDFOCRApplyPlannerHelper::computePage(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request,
                                                                             const PDFOCRReviewCriteria& criteria, PDFInteger pageIndex)
{
    PDFOCRApplyForecastCache::PageForecast page;
    const std::optional<PDFOCRApplySkipReason> reason = decide(state, request, pageIndex);
    page.isWritten = !reason.has_value();
    page.reason = reason.value_or(PDFOCRApplySkipReason::NotRecognized);
    const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
    const bool isRecognized = result && (result->state == PDFOCRPageState::Done || result->state == PDFOCRPageState::NoText);
    if (request.kind != PDFOCRToolPlan::Kind::Apply || !isRecognized)
    {
        return page;
    }

    // The recognized words of the page, written or not (R11c-5: the number of the result card,
    // which counts the same statistics), bounded by its words
    const PDFOCRConfidenceStatistics statistics = PDFOCRConfidenceStatistics::compute(*result, criteria);
    page.recognizedWordCount = statistics.wordCount;
    if (!page.isWritten)
    {
        return page;
    }

    // The counts of the words of a page to write (bounded by its words). "To review" is the rule of
    // the cursor of the review (R11a-3): not reviewed yet AND requiring a review - the number the
    // tab Review and the card say
    page.wordCount = statistics.wordCount;
    page.writtenWordCount = request.onlyReviewedWords ? statistics.confirmedCount + statistics.modifiedCount : statistics.wordCount;
    page.unreviewedWordCount = statistics.unreviewedCount;
    for (const PDFOCRWord* word : result->getWords())
    {
        if (PDFOCRReviewCursor::isToReview(*word, criteria))
        {
            ++page.reviewWordCount;
        }
    }

    const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(pageIndex);
    page.replacesLayer = analysis && analysis->hasOwnOCRLayer;
    return page;
}

PDFOCRApplyForecast PDFOCRApplyPlanner::forecast(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request)
{
    // The same answer as the kept forecast, with nothing kept
    PDFOCRApplyForecastCache cache;
    return cache.getForecast(state, request);
}

void PDFOCRApplyForecastCache::invalidatePage(PDFInteger pageIndex)
{
    if (m_pages.count(pageIndex))
    {
        m_oldPages.insert(pageIndex);
    }
}

void PDFOCRApplyForecastCache::invalidateAll()
{
    m_pages.clear();
    m_oldPages.clear();
}

const PDFOCRApplyForecastCache::PageForecast& PDFOCRApplyForecastCache::getPage(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, PDFInteger pageIndex)
{
    auto it = m_pages.find(pageIndex);
    if (it != m_pages.end() && m_oldPages.count(pageIndex) == 0)
    {
        return it->second;
    }

    // Computed once per change of the page
    ++m_computedPageCount;
    m_oldPages.erase(pageIndex);
    if (!m_criteria)
    {
        m_criteria = state->getSession()->getReviewCriteria();
    }
    PageForecast& page = m_pages[pageIndex];
    page = PDFOCRApplyPlannerHelper::computePage(state, request, *m_criteria, pageIndex);
    return page;
}

PDFOCRApplyForecast PDFOCRApplyForecastCache::getForecast(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request)
{
    if (!state || !state->getEnvironment())
    {
        return PDFOCRApplyPlannerHelper::createForecast(state, request, PDFOCRApplyPlannerHelper::Selection(), nullptr);
    }

    // Another revision or another request: nothing kept holds
    if (!m_hasRequest || !(m_request == request) || m_revision != state->getRevision())
    {
        invalidateAll();
        m_hasRequest = true;
        m_request = request;
        m_revision = state->getRevision();
    }

    // The criteria of now (a change of the configuration invalidates all pages: the owner)
    m_criteria.reset();

    auto decider = [this, state, &request](PDFInteger pageIndex) -> std::optional<PDFOCRApplySkipReason>
    {
        const PageForecast& page = getPage(state, request, pageIndex);
        return page.isWritten ? std::nullopt : std::optional<PDFOCRApplySkipReason>(page.reason);
    };
    auto pageGetter = [this, state, &request](PDFInteger pageIndex) -> const PageForecast& { return getPage(state, request, pageIndex); };
    return PDFOCRApplyPlannerHelper::createForecast(state, request, PDFOCRApplyPlannerHelper::select(state, request, decider), pageGetter);
}

PDFOCRApplyForecast PDFOCRApplyPlannerHelper::createForecast(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request, Selection selection,
                                                            const std::function<const PDFOCRApplyForecastCache::PageForecast&(PDFInteger)>& getPage)
{
    using Planner = PDFOCRApplyPlanner;

    PDFOCRApplyForecast forecast;
    if (!state || !state->getEnvironment())
    {
        forecast.gates << Planner::getNoDocumentText();
        forecast.outcome = PDFOCRPartOutcome::refused(forecast.gates.front());
        return forecast;
    }

    forecast.pagesToWrite = std::move(selection.pages);
    forecast.skipped = std::move(selection.skipped);
    forecast.usedAllResults = selection.usedAllResults;
    forecast.requestedPageCount = selection.requestedPageCount;
    for (const PDFOCRApplySkippedPage& skipped : forecast.skipped)
    {
        forecast.skippedPages.push_back(skipped.pageIndex);
    }

    // The counts of the words of the pages to write (kept per page; bounded by the pages)
    const bool isApply = request.kind == PDFOCRToolPlan::Kind::Apply;
    if (isApply)
    {
        for (const PDFInteger pageIndex : forecast.pagesToWrite)
        {
            const PDFOCRApplyForecastCache::PageForecast& page = getPage(pageIndex);
            forecast.wordCount += page.wordCount;
            forecast.writtenWordCount += page.writtenWordCount;
            forecast.reviewWordCount += page.reviewWordCount;
            forecast.unreviewedWordCount += page.unreviewedWordCount;
            if (page.replacesLayer)
            {
                ++forecast.replacedLayerCount;
            }
            forecast.recognizedWordCount += page.recognizedWordCount;
        }

        // The recognized words of the pages left out (R11c-5), bounded by the pages the request named
        for (const PDFOCRApplySkippedPage& skipped : forecast.skipped)
        {
            forecast.recognizedWordCount += getPage(skipped.pageIndex).recognizedWordCount;
        }
    }

    // The gates, in their order (the class)
    const PDFOCRDocumentFacts& facts = state->getFacts();
    using Certification = PDFOCRApplyProcessor::CertificationPermissions;
    if (request.kind == PDFOCRToolPlan::Kind::None)
    {
        forecast.gates << Planner::getNothingToWriteText();
    }

    // ISO 32000-2, Table 22, bit 4 (owner 2026-11-08): a fact, no gate - the run of the shell asks
    // for the owner password (PDFDocumentToolOcr::getRequiredPermissions)
    forecast.isModifyPermissionMissing = !facts.canModify;

    if (isApply && facts.certificationPermissions == Certification::NoChanges)
    {
        // ISO 32000-2, 12.8.2.2, Table 257, /P 1: no change, neither in the document nor in a copy
        forecast.gates << Planner::getCertifiedNoChangesText();
    }
    if (request.kind == PDFOCRToolPlan::Kind::RemoveLayer && facts.certificationPermissions != Certification::NotCertified)
    {
        // The removal changes the content of the certified pages (PDFOCRApplyProcessor::removeLayers)
        forecast.gates << Planner::getCertifiedRemovalText();
    }
    if (isApply && !forecast.pagesToWrite.empty() &&
        !Planner::isCompressionConfirmed(state, state->getSession()->getConfiguration().compression, forecast.pagesToWrite))
    {
        // THE GATE OF A LOSSY COMPRESSION (stage O4): no pixel of the document changes without the
        // confirmation of the preview that covers these settings and these pages. Without a page
        // to write the reason is "nothing to write" (no preview could confirm anything)
        forecast.gates << Planner::getCompressionNotConfirmedText();
    }
    if (forecast.pagesToWrite.empty() && request.kind != PDFOCRToolPlan::Kind::None)
    {
        if (request.kind == PDFOCRToolPlan::Kind::RemoveLayer)
        {
            forecast.gates << Planner::getNoLayerToRemoveText();
        }
        else
        {
            const bool isNoReviewedWord = std::any_of(forecast.skipped.cbegin(), forecast.skipped.cend(), [](const PDFOCRApplySkippedPage& skipped) { return skipped.reason == PDFOCRApplySkipReason::NoReviewedWord; });
            forecast.gates << (isNoReviewedWord ? Planner::getNoReviewedWordText() : Planner::getNothingToWriteText());
        }
    }

    forecast.outcome = forecast.gates.isEmpty() ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(forecast.gates.front());
    return forecast;
}

PDFOCRToolPlan PDFOCRApplyPlanner::createPlan(const PDFOCRDocumentState* state, const PDFOCRApplyRequest& request)
{
    PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(state, request);
    if (!forecast.outcome.isDone())
    {
        return PDFOCRToolPlan();
    }

    // The compression and "Keep the review data" have their one home in the configuration
    const PDFOCRConfiguration& configuration = state->getSession()->getConfiguration();

    PDFOCRApplyWork work;
    work.facts = state->getFacts();

    // Off and lossless as they are, a lossy mode only when the confirmation covers these pages (the
    // gate of the forecast has refused any other write before)
    work.compression = getConfirmedWriteCompression(state, forecast.pagesToWrite);
    work.keepReviewData = configuration.keepReviewDataInDocument;
    work.onlyReviewedWords = request.onlyReviewedWords;

    if (request.kind == PDFOCRToolPlan::Kind::Apply)
    {
        // A document certified with permitted changes (Table 257, /P 2 or 3) or declaring PDF/A or
        // PDF/UA is written by the copy rules of the processor: the certification is broken by the
        // new content (the run removes it, the shell offers only a copy), and the unverified
        // declaration of conformance is removed from the metadata (ISO 32000-2, 14.3.2; PDF-15)
        const bool isCopy = work.facts.certificationPermissions != PDFOCRApplyProcessor::CertificationPermissions::NotCertified ||
                            !work.facts.conformanceDeclarations.isEmpty();

        PDFOCRApplyProcessor::Request processorRequest;
        processorRequest.outputMode = isCopy ? PDFOCRApplyProcessor::OutputMode::CreateCopy : PDFOCRApplyProcessor::OutputMode::ModifyDocument;
        processorRequest.reviewCriteria = state->getSession()->getReviewCriteria();
        processorRequest.writerOptions.keepReviewData = work.keepReviewData;
        processorRequest.writerOptions.onlyReviewed = request.onlyReviewedWords;
        processorRequest.compression = work.compression;

        // R12c-3: a lossy write of this tool keeps what its preview cannot show (the other callers of
        // the compressor - the old Editor, PdfTool, the batch - do not set it)
        processorRequest.compression.keepsUnpreviewableImages = true;
        processorRequest.memoryBudget = configuration.memoryBudget;
        processorRequest.usedAllResults = forecast.usedAllResults;

        // Copies of the results with the analyses and the fingerprints of the held revision (the
        // processor checks the collisions with the text of this revision and verifies the pages
        // again in the run); bounded by the pages to write
        for (const PDFInteger pageIndex : forecast.pagesToWrite)
        {
            processorRequest.results.push_back(*state->getSession()->getPage(pageIndex));
            if (const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(pageIndex))
            {
                processorRequest.analysis[pageIndex] = *analysis;
            }
            const QByteArray fingerprint = state->getPageFingerprint(pageIndex);
            if (!fingerprint.isEmpty())
            {
                processorRequest.fingerprints[pageIndex] = fingerprint;
            }
        }

        const PDFOCRApplyProcessor::Context context = work.facts.createContext(state->getEnvironment()->getDocument());
        work.processorPlan = PDFOCRApplyProcessor::createPlan(context, processorRequest);
    }
    else
    {
        // A removal binds again only the results recognized on the content of their page: a result,
        // which matched its page in this revision (bounded by the pages to write)
        for (const PDFInteger pageIndex : forecast.pagesToWrite)
        {
            const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
            if (result && result->hasResult() && state->getResultMatch(pageIndex) == PDFOCRDocumentState::ResultMatch::Matching)
            {
                work.matchingPages.push_back(pageIndex);
            }
        }
    }

    work.forecast = std::move(forecast);

    PDFOCRToolPlan plan;
    plan.kind = request.kind;
    plan.ticket = state->createPlanTicket();
    plan.outcome = std::make_shared<PDFOCRApplyOutcome>();
    plan.work = std::move(work);
    return plan;
}

PDFOCRCompressionSettings PDFOCRApplyPlanner::getWriteCompression(const PDFOCRConfiguration& configuration)
{
    // Owner decision E: only Off and Lossless are written in stage O2 (a lossy mode is Off)
    return PDFOCRHeadlessRun::isCompressionModeAllowed(configuration.compression.mode) ? configuration.compression : PDFOCRCompressionSettings();
}

bool PDFOCRCompressionConfirmation::covers(const PDFOCRCompressionSettings& writeSettings, const std::vector<PDFInteger>& pagesToWrite) const
{
    if (!isConfirmed || !(settings == writeSettings))
    {
        return false;
    }

    for (const PDFInteger pageIndex : pagesToWrite)
    {
        if (pages.count(pageIndex) == 0)
        {
            return false;
        }
    }
    return true;
}

PDFOCRPartOutcome PDFOCRApplyPlanner::confirmCompression(PDFOCRDocumentState* state,
                                                         const PDFOCRApplyRequest& request,
                                                         const PDFOCRCompressionSettings& settings,
                                                         int* pageCount)
{
    if (pageCount)
    {
        *pageCount = 0;
    }

    PDFOCRCompressionConfirmation* confirmation = state ? state->getRevisionData<PDFOCRCompressionConfirmation>(state->getRevision()) : nullptr;
    if (!confirmation)
    {
        return PDFOCRPartOutcome::refused(getNoDocumentText());
    }

    const QStringList errors = settings.validate();
    if (!errors.isEmpty())
    {
        return PDFOCRPartOutcome::refused(errors.front());
    }

    if (!settings.isLossy())
    {
        return PDFOCRPartOutcome::refused(getCompressionNotLossyText());
    }

    const std::vector<PDFInteger> pages = getPagesToWrite(state, request);
    if (pages.empty())
    {
        return PDFOCRPartOutcome::refused(getNothingToWriteText());
    }

    confirmation->isConfirmed = true;
    confirmation->settings = settings;
    confirmation->pages = std::set<PDFInteger>(pages.cbegin(), pages.cend());
    if (pageCount)
    {
        *pageCount = int(pages.size());
    }
    return PDFOCRPartOutcome::done();
}

void PDFOCRApplyPlanner::clearCompressionConfirmation(PDFOCRDocumentState* state)
{
    if (PDFOCRCompressionConfirmation* confirmation = state ? state->getRevisionData<PDFOCRCompressionConfirmation>(state->getRevision()) : nullptr)
    {
        *confirmation = PDFOCRCompressionConfirmation();
    }
}

bool PDFOCRApplyPlanner::isCompressionConfirmed(const PDFOCRDocumentState* state,
                                                const PDFOCRCompressionSettings& settings,
                                                const std::vector<PDFInteger>& pagesToWrite)
{
    if (!settings.isLossy())
    {
        return true;
    }

    const PDFOCRCompressionConfirmation* confirmation = state ? state->findRevisionData<PDFOCRCompressionConfirmation>() : nullptr;
    return confirmation && confirmation->covers(settings, pagesToWrite);
}

int PDFOCRApplyPlanner::getConfirmedPageCount(const PDFOCRDocumentState* state,
                                              const PDFOCRCompressionSettings& settings,
                                              const std::vector<PDFInteger>& pagesToWrite)
{
    const PDFOCRCompressionConfirmation* confirmation = state ? state->findRevisionData<PDFOCRCompressionConfirmation>() : nullptr;
    return confirmation && confirmation->covers(settings, pagesToWrite) ? int(confirmation->pages.size()) : 0;
}

PDFOCRCompressionSettings PDFOCRApplyPlanner::getConfirmedWriteCompression(const PDFOCRDocumentState* state,
                                                                           const std::vector<PDFInteger>& pagesToWrite)
{
    if (!state)
    {
        return PDFOCRCompressionSettings();
    }

    const PDFOCRCompressionSettings& settings = state->getSession()->getConfiguration().compression;
    if (!settings.isLossy())
    {
        return settings;
    }

    return isCompressionConfirmed(state, settings, pagesToWrite) ? settings : PDFOCRCompressionSettings();
}

QString PDFOCRApplyPlanner::getCompressionNotConfirmedText()
{
    return tr("The lossy compression must be checked and confirmed in the preview first.");
}

QString PDFOCRApplyPlanner::getCompressionNotLossyText()
{
    return tr("This compression changes no pixel of the images, so it needs no confirmation.");
}

QString PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason reason)
{
    switch (reason)
    {
        case PDFOCRApplySkipReason::NotRecognized:
            return tr("not recognized");
        case PDFOCRApplySkipReason::Failed:
            return tr("recognition failed");
        case PDFOCRApplySkipReason::ExistingText:
            return tr("existing text");
        case PDFOCRApplySkipReason::Skipped:
            return tr("skipped by the recognition");
        case PDFOCRApplySkipReason::Outdated:
            return tr("the page has changed since the recognition");
        case PDFOCRApplySkipReason::ReviewOnly:
            return tr("for review and export only");
        case PDFOCRApplySkipReason::ExportOnlyEngine:
            return tr("the results of the engine can only be exported");
        case PDFOCRApplySkipReason::InvalidResult:
            return tr("the result has an invalid geometry");
        case PDFOCRApplySkipReason::NoText:
            return tr("no text");
        case PDFOCRApplySkipReason::NoReviewedWord:
            return tr("no reviewed word");
        case PDFOCRApplySkipReason::InWork:
            return tr("being recognized");
        case PDFOCRApplySkipReason::NoOwnLayer:
            return tr("no text layer from PDF4QT");
    }

    Q_ASSERT(false);
    return QString();
}

QString PDFOCRApplyPlanner::getNoDocumentText()
{
    return tr("There is no document to write into.");
}

QString PDFOCRApplyPlanner::getNotPermittedText()
{
    return tr("The permissions of the document do not allow changing it, so the text layer cannot be written or removed.");
}

QString PDFOCRApplyPlanner::getCertifiedNoChangesText()
{
    return tr("The document is certified without permitted changes: the recognized text can be reviewed and exported, Apply to PDF stays unavailable.");
}

QString PDFOCRApplyPlanner::getCertifiedRemovalText()
{
    return tr("The document is certified: its certification does not permit removing the text layer.");
}

QString PDFOCRApplyPlanner::getCompressionNotAllowedText()
{
    return tr("The scanned images can only be written without compression or with the lossless compression.");
}

QString PDFOCRApplyPlanner::getNothingToWriteText()
{
    return tr("No page has a result that can be written into the PDF.");
}

QString PDFOCRApplyPlanner::getNoReviewedWordText()
{
    return tr("Only reviewed words are written, and no word of the pages is reviewed yet.");
}

QString PDFOCRApplyPlanner::getNoLayerToRemoveText()
{
    return tr("No checked page has a text layer from PDF4QT.");
}

}   // namespace pdf
