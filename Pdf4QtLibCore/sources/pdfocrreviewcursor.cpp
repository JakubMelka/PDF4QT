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

#include "pdfocrreviewcursor.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"

#include <QPointer>

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace pdf
{

/// Helpers of the cursor of the review: walks over the words of ONE page
class PDFOCRReviewCursorHelper
{
public:
    PDFOCRReviewCursorHelper() = delete;

    static constexpr int NO_BOUND = std::numeric_limits<int>::max();

    static size_t getFilterIndex(PDFOCRReviewFilter filter) { return size_t(filter); }

    /// The word of the id with its place in the reading order (\p index -1 without it)
    static const PDFOCRWord* findWord(const PDFOCRPageResult& result, int wordId, int* index)
    {
        int current = 0;
        for (const PDFOCRBlock& block : result.blocks)
        {
            for (const PDFOCRLine& line : block.lines)
            {
                for (const PDFOCRWord& word : line.words)
                {
                    if (word.id == wordId)
                    {
                        *index = current;
                        return &word;
                    }
                    ++current;
                }
            }
        }

        *index = -1;
        return nullptr;
    }

    static bool contains(const std::vector<int>& ids, int id)
    {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    }

    /// The counts of the words of the page: one pass
    static PDFOCRReviewCounts count(const PDFOCRPageResult& result, const PDFOCRReviewCriteria& criteria)
    {
        PDFOCRReviewCounts counts;
        for (const PDFOCRBlock& block : result.blocks)
        {
            for (const PDFOCRLine& line : block.lines)
            {
                for (const PDFOCRWord& word : line.words)
                {
                    ++counts.words;
                    switch (word.reviewState)
                    {
                        case PDFOCRReviewState::Unreviewed:
                            ++counts.unreviewed;
                            break;

                        case PDFOCRReviewState::Modified:
                            ++counts.corrected;
                            break;

                        case PDFOCRReviewState::Confirmed:
                            ++counts.confirmed;
                            break;

                        case PDFOCRReviewState::Discarded:
                            ++counts.notText;
                            break;
                    }

                    if (PDFOCRReviewCursor::isToReview(word, criteria))
                    {
                        ++counts.toReview;
                    }
                    if (PDFOCRReview::isBelowThreshold(word.confidence, criteria.threshold))
                    {
                        ++counts.belowThreshold;
                    }
                    if (PDFOCRReview::isOutsideDictionary(word, criteria))
                    {
                        ++counts.outsideDictionary;
                    }
                    if (!word.confidence.isAvailable())
                    {
                        ++counts.unknownConfidence;
                    }
                }
            }
        }
        return counts;
    }
};

// -------------------------------------------------------------------------
// PDFOCRReviewCounts
// -------------------------------------------------------------------------

qint64 PDFOCRReviewCounts::getCount(PDFOCRReviewFilter filter) const
{
    switch (filter)
    {
        case PDFOCRReviewFilter::AllWords:
            return words;

        case PDFOCRReviewFilter::ToReview:
            return toReview;

        case PDFOCRReviewFilter::BelowThreshold:
            return belowThreshold;

        case PDFOCRReviewFilter::OutsideDictionary:
            return outsideDictionary;

        case PDFOCRReviewFilter::UnknownConfidence:
            return unknownConfidence;

        case PDFOCRReviewFilter::Corrected:
            return corrected;

        case PDFOCRReviewFilter::Confirmed:
            return confirmed;

        case PDFOCRReviewFilter::NotText:
            return notText;
    }

    return 0;
}

void PDFOCRReviewCounts::add(const PDFOCRReviewCounts& other)
{
    words += other.words;
    toReview += other.toReview;
    belowThreshold += other.belowThreshold;
    outsideDictionary += other.outsideDictionary;
    unknownConfidence += other.unknownConfidence;
    unreviewed += other.unreviewed;
    corrected += other.corrected;
    confirmed += other.confirmed;
    notText += other.notText;
}

void PDFOCRReviewCounts::subtract(const PDFOCRReviewCounts& other)
{
    words -= other.words;
    toReview -= other.toReview;
    belowThreshold -= other.belowThreshold;
    outsideDictionary -= other.outsideDictionary;
    unknownConfidence -= other.unknownConfidence;
    unreviewed -= other.unreviewed;
    corrected -= other.corrected;
    confirmed -= other.confirmed;
    notText -= other.notText;
}

// -------------------------------------------------------------------------
// PDFOCRReviewCursor
// -------------------------------------------------------------------------

PDFOCRReviewCursor::PDFOCRReviewCursor(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state)
{
    Q_ASSERT(state);

    // The state and its session are not children: the owner deletes the cursor before them
    connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFOCRReviewCursor::onStatePageChanged);
    connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFOCRReviewCursor::onStatePagesChanged);
    connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFOCRReviewCursor::onConfigurationChanged);
}

PDFOCRReviewCursor::~PDFOCRReviewCursor() = default;

bool PDFOCRReviewCursor::isToReview(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria)
{
    // THE RULE (see the class): not reviewed yet, and named by the criteria
    return word.reviewState == PDFOCRReviewState::Unreviewed && PDFOCRReview::requiresReview(word, criteria);
}

bool PDFOCRReviewCursor::matchesFilter(const PDFOCRWord& word, PDFOCRReviewFilter filter, const PDFOCRReviewCriteria& criteria)
{
    switch (filter)
    {
        case PDFOCRReviewFilter::AllWords:
            return true;

        case PDFOCRReviewFilter::ToReview:
            return isToReview(word, criteria);

        case PDFOCRReviewFilter::BelowThreshold:
            return PDFOCRReview::isBelowThreshold(word.confidence, criteria.threshold);

        case PDFOCRReviewFilter::OutsideDictionary:
            return PDFOCRReview::isOutsideDictionary(word, criteria);

        case PDFOCRReviewFilter::UnknownConfidence:
            return !word.confidence.isAvailable();

        case PDFOCRReviewFilter::Corrected:
            return word.reviewState == PDFOCRReviewState::Modified;

        case PDFOCRReviewFilter::Confirmed:
            return word.reviewState == PDFOCRReviewState::Confirmed;

        case PDFOCRReviewFilter::NotText:
            return word.reviewState == PDFOCRReviewState::Discarded;
    }

    return false;
}

std::array<PDFOCRReviewFilter, PDFOCRReviewCursor::FILTER_COUNT> PDFOCRReviewCursor::getFilters()
{
    return { PDFOCRReviewFilter::AllWords,
             PDFOCRReviewFilter::ToReview,
             PDFOCRReviewFilter::BelowThreshold,
             PDFOCRReviewFilter::OutsideDictionary,
             PDFOCRReviewFilter::UnknownConfidence,
             PDFOCRReviewFilter::Corrected,
             PDFOCRReviewFilter::Confirmed,
             PDFOCRReviewFilter::NotText };
}

const PDFOCRReviewCriteria& PDFOCRReviewCursor::getCriteria() const
{
    if (m_areCriteriaOld)
    {
        const PDFOCRConfiguration& configuration = m_state->getSession()->getConfiguration();
        m_criteriaThreshold = configuration.reviewThreshold;
        m_criteriaOutsideDictionary = configuration.reviewOutsideDictionary;
        m_criteriaUserWords = configuration.userWords;
        m_criteria = PDFOCRReviewCriteria::create(m_criteriaThreshold, m_criteriaOutsideDictionary, m_criteriaUserWords);
        m_areCriteriaOld = false;
    }
    return m_criteria;
}

const PDFOCRPageResult* PDFOCRReviewCursor::getReviewResult(PDFInteger pageIndex) const
{
    if (pageIndex < 0 || pageIndex >= m_state->getPageCount())
    {
        return nullptr;
    }

    const PDFOCRPageResult* result = m_state->getSession()->getPage(pageIndex);
    return result && result->hasResult() ? result : nullptr;
}

bool PDFOCRReviewCursor::isReviewPage(PDFInteger pageIndex) const
{
    return getReviewResult(pageIndex) != nullptr;
}

void PDFOCRReviewCursor::setFilter(PDFOCRReviewFilter filter)
{
    if (m_filter == filter)
    {
        return;
    }

    m_filter = filter;
    Q_EMIT filterChanged();
}

// -------------------------------------------------------------------------
// The counts
// -------------------------------------------------------------------------

void PDFOCRReviewCursor::countPage(PDFInteger pageIndex) const
{
    auto it = m_pageCounts.find(pageIndex);
    if (it != m_pageCounts.end())
    {
        m_counts.subtract(it->second);
        m_pageCounts.erase(it);
        for (std::set<PDFInteger>& pages : m_filterPages)
        {
            pages.erase(pageIndex);
        }
    }

    const PDFOCRPageResult* result = getReviewResult(pageIndex);
    if (!result)
    {
        return;
    }

    // Bounded by the words of the page
    ++m_countedPageCount;
    const PDFOCRReviewCounts counts = PDFOCRReviewCursorHelper::count(*result, getCriteria());
    if (counts.words == 0)
    {
        return;
    }

    m_pageCounts[pageIndex] = counts;
    m_counts.add(counts);
    for (const PDFOCRReviewFilter filter : getFilters())
    {
        if (counts.getCount(filter) > 0)
        {
            m_filterPages[PDFOCRReviewCursorHelper::getFilterIndex(filter)].insert(pageIndex);
        }
    }
}

void PDFOCRReviewCursor::updateCounts() const
{
    if (m_areAllPagesOld)
    {
        // ONE walk over the words of the pages with a result
        m_areAllPagesOld = false;
        m_oldPages.clear();
        m_pageCounts.clear();
        m_counts = PDFOCRReviewCounts();
        for (std::set<PDFInteger>& pages : m_filterPages)
        {
            pages.clear();
        }

        for (const PDFInteger pageIndex : m_state->getResultPages())
        {
            countPage(pageIndex);
        }
        return;
    }

    if (!m_oldPages.empty())
    {
        std::set<PDFInteger> pages;
        pages.swap(m_oldPages);
        for (const PDFInteger pageIndex : pages)
        {
            countPage(pageIndex);
        }
    }
}

PDFOCRReviewCounts PDFOCRReviewCursor::getCounts() const
{
    updateCounts();
    return m_counts;
}

PDFOCRReviewCounts PDFOCRReviewCursor::getPageCounts(PDFInteger pageIndex) const
{
    updateCounts();
    auto it = m_pageCounts.find(pageIndex);
    return it != m_pageCounts.end() ? it->second : PDFOCRReviewCounts();
}

std::vector<PDFInteger> PDFOCRReviewCursor::getPages(PDFOCRReviewFilter filter) const
{
    updateCounts();
    const std::set<PDFInteger>& pages = m_filterPages[PDFOCRReviewCursorHelper::getFilterIndex(filter)];
    return std::vector<PDFInteger>(pages.begin(), pages.end());
}

int PDFOCRReviewCursor::getPageCount(PDFOCRReviewFilter filter) const
{
    updateCounts();
    return int(m_filterPages[PDFOCRReviewCursorHelper::getFilterIndex(filter)].size());
}

bool PDFOCRReviewCursor::isReviewComplete() const
{
    updateCounts();
    return m_counts.words > 0 && m_counts.toReview == 0;
}

// -------------------------------------------------------------------------
// The current word
// -------------------------------------------------------------------------

void PDFOCRReviewCursor::setCurrent(PDFOCRReviewWord word)
{
    // By value: the callers pass m_current itself
    m_current = PDFOCRReviewWord();
    m_anchor = Anchor();

    const PDFOCRPageResult* result = word.isValid() ? getReviewResult(word.pageIndex) : nullptr;
    if (!result)
    {
        return;
    }

    int index = -1;
    const PDFOCRWord* found = PDFOCRReviewCursorHelper::findWord(*result, word.wordId, &index);
    if (!found)
    {
        return;
    }

    m_current = word;
    m_anchor.index = index;
    m_anchor.predecessorIds = found->predecessorIds;
    m_anchor.text = found->text;
    m_anchor.quad = found->quad;
    m_anchor.generation = result->generation;
    m_anchor.recognitionTime = result->recognitionTime;
}

void PDFOCRReviewCursor::reportCurrentWord(const PDFOCRReviewWord& oldWord)
{
    if (m_commandDepth == 0 && !(m_current == oldWord))
    {
        Q_EMIT currentWordChanged();
    }
}

bool PDFOCRReviewCursor::setCurrentWord(PDFInteger pageIndex, int wordId)
{
    const PDFOCRPageResult* result = getReviewResult(pageIndex);
    int index = -1;
    if (!result || !PDFOCRReviewCursorHelper::findWord(*result, wordId, &index))
    {
        return false;
    }

    const PDFOCRReviewWord oldWord = m_current;
    setCurrent(PDFOCRReviewWord{ pageIndex, wordId });
    reportCurrentWord(oldWord);
    return true;
}

void PDFOCRReviewCursor::clearCurrentWord()
{
    const PDFOCRReviewWord oldWord = m_current;
    setCurrent(PDFOCRReviewWord());
    reportCurrentWord(oldWord);
}

int PDFOCRReviewCursor::findWordToReviewOnPage(const PDFOCRPageResult& result, bool isForward, int afterIndex, int beforeIndex) const
{
    const PDFOCRReviewCriteria& criteria = getCriteria();
    int found = 0;
    int index = 0;
    for (const PDFOCRBlock& block : result.blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            for (const PDFOCRWord& word : line.words)
            {
                if (index > afterIndex && index < beforeIndex && isToReview(word, criteria))
                {
                    if (isForward)
                    {
                        return word.id;
                    }
                    found = word.id;
                }
                ++index;
            }
        }
    }
    return found;
}

PDFOCRReviewWord PDFOCRReviewCursor::findWordToReview(const PDFOCRReviewWord& from, bool isForward) const
{
    updateCounts();

    const std::set<PDFInteger>& pages = m_filterPages[PDFOCRReviewCursorHelper::getFilterIndex(PDFOCRReviewFilter::ToReview)];
    if (pages.empty())
    {
        return PDFOCRReviewWord();
    }

    // The rest of the page of the start
    const PDFOCRPageResult* startResult = from.pageIndex >= 0 ? getReviewResult(from.pageIndex) : nullptr;
    int startIndex = -1;
    if (startResult)
    {
        if (from.wordId > 0)
        {
            PDFOCRReviewCursorHelper::findWord(*startResult, from.wordId, &startIndex);
        }

        const int wordId = isForward ? findWordToReviewOnPage(*startResult, true, startIndex, PDFOCRReviewCursorHelper::NO_BOUND)
                                     : findWordToReviewOnPage(*startResult, false, -1, startIndex >= 0 ? startIndex : PDFOCRReviewCursorHelper::NO_BOUND);
        if (wordId > 0)
        {
            return PDFOCRReviewWord{ from.pageIndex, wordId };
        }
    }

    // The other pages in the cyclic order. Each page of the set has a word to review, so the
    // first other page answers; bounded by the pages of the set.
    auto it = isForward ? pages.upper_bound(from.pageIndex) : pages.lower_bound(from.pageIndex);
    for (size_t step = 0; step < pages.size(); ++step)
    {
        PDFInteger pageIndex = -1;
        if (isForward)
        {
            if (it == pages.end())
            {
                it = pages.begin();
            }
            pageIndex = *it;
            ++it;
        }
        else
        {
            if (it == pages.begin())
            {
                it = pages.end();
            }
            --it;
            pageIndex = *it;
        }

        if (pageIndex == from.pageIndex)
        {
            continue;
        }

        if (const PDFOCRPageResult* result = getReviewResult(pageIndex))
        {
            const int wordId = findWordToReviewOnPage(*result, isForward, -1, PDFOCRReviewCursorHelper::NO_BOUND);
            if (wordId > 0)
            {
                return PDFOCRReviewWord{ pageIndex, wordId };
            }
        }
    }

    // Around to the page of the start: its words up to the start itself
    if (startResult && startIndex >= 0)
    {
        const int wordId = isForward ? findWordToReviewOnPage(*startResult, true, -1, startIndex + 1)
                                     : findWordToReviewOnPage(*startResult, false, startIndex - 1, PDFOCRReviewCursorHelper::NO_BOUND);
        if (wordId > 0)
        {
            return PDFOCRReviewWord{ from.pageIndex, wordId };
        }
    }

    return PDFOCRReviewWord();
}

bool PDFOCRReviewCursor::moveToWordToReview(bool isForward)
{
    const PDFOCRReviewWord target = findWordToReview(m_current, isForward);
    if (!target.isValid() || target == m_current)
    {
        return false;
    }

    const PDFOCRReviewWord oldWord = m_current;
    setCurrent(target);
    reportCurrentWord(oldWord);
    return true;
}

void PDFOCRReviewCursor::followCurrentWord(bool isBulk)
{
    if (!m_current.isValid())
    {
        return;
    }

    const PDFOCRPageResult* result = getReviewResult(m_current.pageIndex);
    if (!result)
    {
        // No page of the review any more
        setCurrent(PDFOCRReviewWord());
        return;
    }

    int index = -1;
    const PDFOCRWord* word = PDFOCRReviewCursorHelper::findWord(*result, m_current.wordId, &index);

    if (isBulk)
    {
        // Results may have moved between the pages: only the very word is kept
        const bool isSameWord = word && word->text == m_anchor.text && word->quad == m_anchor.quad;
        setCurrent(isSameWord ? m_current : PDFOCRReviewWord());
        return;
    }

    if (result->generation != m_anchor.generation || result->recognitionTime != m_anchor.recognitionTime)
    {
        // Another result of the page: its ids name other words
        setCurrent(PDFOCRReviewWord());
        return;
    }

    if (word)
    {
        setCurrent(m_current);
        return;
    }

    // The word is gone from its result: its successor, its predecessor, its place. One pass over
    // the words of the page; the predecessors of the word are looked up in a set (R11a-11: a
    // replaced line names every old word in every new one - no linear search per word)
    const std::unordered_set<int> anchorPredecessors(m_anchor.predecessorIds.cbegin(), m_anchor.predecessorIds.cend());
    int successorAtPlace = 0;
    int firstSuccessor = 0;
    int firstPredecessor = 0;
    int wordAtPlace = 0;
    int lastWord = 0;
    int current = 0;
    for (const PDFOCRBlock& block : result->blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            for (const PDFOCRWord& candidate : line.words)
            {
                if (PDFOCRReviewCursorHelper::contains(candidate.predecessorIds, m_current.wordId))
                {
                    if (firstSuccessor == 0)
                    {
                        firstSuccessor = candidate.id;
                    }
                    if (current == m_anchor.index)
                    {
                        successorAtPlace = candidate.id;
                    }
                }
                if (firstPredecessor == 0 && anchorPredecessors.count(candidate.id) > 0)
                {
                    firstPredecessor = candidate.id;
                }
                if (current == m_anchor.index)
                {
                    wordAtPlace = candidate.id;
                }
                lastWord = candidate.id;
                ++current;
            }
        }
    }

    int target = successorAtPlace;
    for (const int candidate : { firstSuccessor, firstPredecessor, wordAtPlace, lastWord })
    {
        if (target == 0)
        {
            target = candidate;
        }
    }

    setCurrent(target > 0 ? PDFOCRReviewWord{ m_current.pageIndex, target } : PDFOCRReviewWord());
}

// -------------------------------------------------------------------------
// The changes of the state
// -------------------------------------------------------------------------

void PDFOCRReviewCursor::notifyReviewChanged()
{
    if (m_isChangeQueued)
    {
        return;
    }

    m_isChangeQueued = true;
    QMetaObject::invokeMethod(this, &PDFOCRReviewCursor::onChangeQueued, Qt::QueuedConnection);
}

void PDFOCRReviewCursor::onChangeQueued()
{
    m_isChangeQueued = false;
    Q_EMIT reviewChanged();
}

void PDFOCRReviewCursor::onStatePageChanged(qint64 pageIndex)
{
    if (pageIndex < 0)
    {
        return;
    }

    if (!m_areAllPagesOld)
    {
        m_oldPages.insert(PDFInteger(pageIndex));
    }

    const PDFOCRReviewWord oldWord = m_current;
    if (m_current.pageIndex == PDFInteger(pageIndex))
    {
        followCurrentWord(false);
    }

    notifyReviewChanged();
    reportCurrentWord(oldWord);
}

void PDFOCRReviewCursor::onStatePagesChanged()
{
    m_areAllPagesOld = true;
    m_oldPages.clear();

    const PDFOCRReviewWord oldWord = m_current;
    followCurrentWord(true);

    notifyReviewChanged();
    reportCurrentWord(oldWord);
}

void PDFOCRReviewCursor::onConfigurationChanged()
{
    // Only the three inputs of the criteria matter (the settings change often)
    if (!m_areCriteriaOld)
    {
        const PDFOCRConfiguration& configuration = m_state->getSession()->getConfiguration();
        if (configuration.reviewThreshold == m_criteriaThreshold &&
            configuration.reviewOutsideDictionary == m_criteriaOutsideDictionary &&
            configuration.userWords == m_criteriaUserWords)
        {
            return;
        }
    }

    m_areCriteriaOld = true;
    m_areAllPagesOld = true;
    m_oldPages.clear();
    notifyReviewChanged();
}

// -------------------------------------------------------------------------
// The commands
// -------------------------------------------------------------------------

PDFOCRPartOutcome PDFOCRReviewCursor::getCommandGuard(PDFOCRReviewCommand command) const
{
    if (command == PDFOCRReviewCommand::Skip || command == PDFOCRReviewCommand::Previous)
    {
        const PDFOCRReviewWord target = findWordToReview(m_current, command == PDFOCRReviewCommand::Skip);
        return target.isValid() && !(target == m_current) ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getNoOtherWordText());
    }

    if (!m_current.isValid())
    {
        return PDFOCRPartOutcome::refused(getNoWordSelectedText());
    }

    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(m_state).getPageEditGuard(m_current.pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    const PDFOCRPageResult* result = getReviewResult(m_current.pageIndex);
    const PDFOCRWord* word = result ? result->findWord(m_current.wordId) : nullptr;
    if (!word)
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText());
    }

    if (command == PDFOCRReviewCommand::RestoreOriginal)
    {
        // A corrected word gets its recognized text back, a word marked Not text is a word again;
        // a word, which is neither, has nothing to restore (frames convert-ocr-review-popup, -popup-word)
        const QString originalText = m_state->getSession()->getOriginalText(m_current.pageIndex, m_current.wordId);
        if (originalText.isEmpty())
        {
            return PDFOCRPartOutcome::refused(getNoOriginalText());
        }
        // Nothing to restore only for a word with its original text, which was not corrected (a
        // Modified word - its box edited, or retyped to its recognized text - is restored)
        const bool isUncorrected = word->reviewState == PDFOCRReviewState::Unreviewed || word->reviewState == PDFOCRReviewState::Confirmed;
        if (word->text == originalText && isUncorrected)
        {
            return PDFOCRPartOutcome::refused(getNotCorrectedText());
        }
    }

    return PDFOCRPartOutcome::done();
}

PDFOCRReviewCommandResult PDFOCRReviewCursor::execute(PDFOCRReviewCommand command)
{
    return execute(command, QString());
}

PDFOCRReviewCommandResult PDFOCRReviewCursor::execute(PDFOCRReviewCommand command, const QString& typedText)
{
    PDFOCRReviewCommandResult result;
    const PDFOCRReviewWord oldWord = m_current;

    if (command == PDFOCRReviewCommand::Skip || command == PDFOCRReviewCommand::Previous)
    {
        // No edit: only the cursor moves
        const PDFOCRReviewWord target = findWordToReview(m_current, command == PDFOCRReviewCommand::Skip);
        result.isReviewComplete = isReviewComplete();
        if (!target.isValid() || target == m_current)
        {
            result.outcome = PDFOCRPartOutcome::refused(getNoOtherWordText());
            return result;
        }

        setCurrent(target);
        result.outcome = PDFOCRPartOutcome::done();
        result.isMoved = true;
        Q_EMIT currentWordChanged();
        return result;
    }

    result.outcome = getCommandGuard(command);
    const QString text = typedText.simplified();
    if (result.outcome.isDone() && command == PDFOCRReviewCommand::ConfirmAndNext &&
        (text.size() > PDFOCRValidator::MaximumTextLength || !PDFOCRValidator::isValidText(text)))
    {
        result.outcome = PDFOCRPartOutcome::refused(getInvalidTextText());
    }
    if (result.outcome.isDone() && command == PDFOCRReviewCommand::ConfirmAndNext && text.contains(QChar(' ')))
    {
        // More words edit the line of the word: aligned word by word, bounded (SECURITY_TODO item 100)
        const PDFOCRPageResult* page = m_state->getSession()->getPage(m_current.pageIndex);
        const PDFOCRLine* line = page ? page->findLineOfWord(m_current.wordId) : nullptr;
        const PDFOCRReviewEdits edits(m_state);
        result.outcome = line ? edits.getLineAlignGuard(m_current.pageIndex, line->id) : PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText());
        if (line && result.outcome.isDone() && qsizetype(line->words.size()) - 1 + PDFOCRReviewEdits::getTextWordCount(text) > PDFOCRReviewEdits::MaximumAlignedLineWords)
        {
            result.outcome = PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getLineTooLongText());
        }
    }
    if (!result.outcome.isDone())
    {
        result.isReviewComplete = isReviewComplete();
        return result;
    }

    // The edit: ONE call of the session (one undo step). Its signals run the slots of the state
    // and of this cursor (which follows the word without a signal while the command runs).
    PDFOCRSession* session = m_state->getSession();
    const PDFInteger pageIndex = m_current.pageIndex;
    const int wordId = m_current.wordId;
    QPointer<PDFOCRReviewCursor> self(this);
    ++m_commandDepth;

    switch (command)
    {
        case PDFOCRReviewCommand::NotText:
            result.isEdited = session->setWordReviewState(pageIndex, wordId, PDFOCRReviewState::Discarded);
            break;

        case PDFOCRReviewCommand::RestoreOriginal:
            result.isEdited = session->restoreOriginalText(pageIndex, wordId);
            break;

        case PDFOCRReviewCommand::ConfirmAndNext:
        {
            const PDFOCRPageResult* page = session->getPage(pageIndex);
            const PDFOCRWord* word = page ? page->findWord(wordId) : nullptr;
            if (!word)
            {
                break;
            }

            if (text.isEmpty() || text == word->text)
            {
                // Nothing typed: the word is confirmed; a word marked Not text stays so
                if (word->reviewState != PDFOCRReviewState::Discarded)
                {
                    result.isEdited = session->setWordReviewState(pageIndex, wordId, PDFOCRReviewState::Confirmed);
                }
            }
            else if (text.contains(QChar(' ')))
            {
                // More words: the line of the word is edited, the word replaced by the typed
                // words (the words marked Not text are not part of the text of a line)
                const PDFOCRLine* line = page->findLineOfWord(wordId);
                if (line)
                {
                    QStringList words;
                    for (const PDFOCRWord& lineWord : line->words)
                    {
                        if (lineWord.id == wordId)
                        {
                            words << text;
                        }
                        else if (lineWord.reviewState != PDFOCRReviewState::Discarded)
                        {
                            words << lineWord.text;
                        }
                    }
                    const int lineId = line->id;
                    result.isEdited = session->setLineText(pageIndex, lineId, words.join(QChar(' ')));
                }
            }
            else
            {
                result.isEdited = session->setWordText(pageIndex, wordId, text);
            }
            break;
        }

        case PDFOCRReviewCommand::Skip:
        case PDFOCRReviewCommand::Previous:
            break;
    }

    if (!self)
    {
        // A slot deleted the cursor with its owner
        return result;
    }
    --m_commandDepth;

    if (command == PDFOCRReviewCommand::ConfirmAndNext)
    {
        // The next word to review. When the edit replaced the word (the line was edited), the word
        // that took its place is the next one when it needs a review itself.
        PDFOCRReviewWord target;
        if (m_current.isValid())
        {
            const PDFOCRPageResult* page = getReviewResult(m_current.pageIndex);
            const PDFOCRWord* word = page ? page->findWord(m_current.wordId) : nullptr;
            const bool isReplacement = !(m_current == oldWord) && word && isToReview(*word, getCriteria());
            target = isReplacement ? m_current : findWordToReview(m_current, true);
        }
        else
        {
            target = findWordToReview(PDFOCRReviewWord{ pageIndex, 0 }, true);
        }

        if (target.isValid() && !(target == m_current))
        {
            setCurrent(target);
        }
    }

    result.isMoved = !(m_current == oldWord);
    result.isReviewComplete = isReviewComplete();
    if (result.isMoved)
    {
        Q_EMIT currentWordChanged();
    }
    return result;
}

QString PDFOCRReviewCursor::getNoOtherWordText()
{
    return tr("No other word requires a review");
}

QString PDFOCRReviewCursor::getNoWordSelectedText()
{
    return tr("No word is selected.");
}

QString PDFOCRReviewCursor::getNotCorrectedText()
{
    return tr("The word is not corrected.");
}

QString PDFOCRReviewCursor::getNoOriginalText()
{
    return tr("The word has no recognized text to restore.");
}

QString PDFOCRReviewCursor::getInvalidTextText()
{
    return tr("This text cannot be the text of a word.");
}

}   // namespace pdf

#include "moc_pdfocrreviewcursor.cpp"
