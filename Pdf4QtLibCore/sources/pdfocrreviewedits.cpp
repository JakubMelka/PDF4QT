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

#include "pdfocrreviewedits.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrsession.h"

#include <QStringList>
#include <QStringView>

#include <map>

namespace pdf
{

/// Helpers of the edits of the review
class PDFOCRReviewEditsHelper
{
public:
    PDFOCRReviewEditsHelper() = delete;

    /// The words of the result, "Not text" included (the bound of PDFOCRValidator counts them all)
    static qint64 getWordCount(const PDFOCRPageResult& result)
    {
        qint64 count = 0;
        for (const PDFOCRBlock& block : result.blocks)
        {
            for (const PDFOCRLine& line : block.lines)
            {
                count += qint64(line.words.size());
            }
        }
        return count;
    }

    /// Adds the words of \p text to \p count, \p isInWord carried from the text before it - the rule of
    /// PDFOCRReviewEdits::getTextWordCount over texts joined without a separator (linear in the text)
    static void addWords(QStringView text, qsizetype* count, bool* isInWord)
    {
        for (const QChar character : text)
        {
            const bool isSpace = character.isSpace();
            if (!isSpace && !*isInWord)
            {
                ++*count;
            }
            *isInWord = !isSpace;
        }
    }

    /// THE WORDS OF A LINE AFTER A PHRASE REPLACEMENT (R11c-2): the session replaces the hits of a
    /// line that has a phrase hit in the text of the line and tokenizes the new text again
    /// (PDFOCRSession::replaceAll); this counts the words of that new text from the hits the session
    /// itself found (\p hits [first, last) - the hits of the line, in their order, non-overlapping), so
    /// no second matcher can disagree. Linear in the line and the replacements; it stops above
    /// PDFOCRReviewEdits::MaximumAlignedLineWords (the caller needs no more).
    static qsizetype getReplacedWordCount(const PDFOCRLine& line, const std::vector<PDFOCRSession::FindHit>& hits, size_t first, size_t last, const QString& replacement)
    {
        // The text of the line as the search joins it (Not text skipped) and the places of its words
        std::map<int, qsizetype> wordOffsets;
        QString lineText;
        bool isFirst = true;
        for (const PDFOCRWord& word : line.words)
        {
            if (word.reviewState == PDFOCRReviewState::Discarded)
            {
                continue;
            }
            if (!isFirst)
            {
                lineText += QChar(' ');
            }
            isFirst = false;
            wordOffsets[word.id] = lineText.size();
            lineText += word.text;
        }

        const QStringView lineView(lineText);
        qsizetype count = 0;
        bool isInWord = false;
        qsizetype position = 0;
        for (size_t i = first; i < last && count <= PDFOCRReviewEdits::MaximumAlignedLineWords; ++i)
        {
            // A hit inside one word has its position in the word (PDFOCRSession::FindHit)
            const PDFOCRSession::FindHit& hit = hits[i];
            qsizetype start = hit.position;
            if (hit.singleWord)
            {
                const auto it = wordOffsets.find(hit.wordId);
                if (it == wordOffsets.end())
                {
                    continue;
                }
                start += it->second;
            }
            if (start < position || start > lineText.size())
            {
                continue;
            }

            addWords(lineView.mid(position, start - position), &count, &isInWord);
            addWords(replacement, &count, &isInWord);
            position = qMin(lineText.size(), start + qsizetype(hit.length));
        }
        addWords(lineView.mid(position), &count, &isInWord);
        return count;
    }
};

PDFOCRReviewEdits::PDFOCRReviewEdits(PDFOCRDocumentState* state) :
    m_state(state)
{

}

PDFOCRPageEditRefusal PDFOCRReviewEdits::getPageEditRefusal(PDFInteger pageIndex) const
{
    if (!m_state || !m_state->getEnvironment())
    {
        return PDFOCRPageEditRefusal::NoRevision;
    }

    if (pageIndex < 0 || pageIndex >= m_state->getPageCount())
    {
        return PDFOCRPageEditRefusal::NoPage;
    }

    // What runs for the whole document first, then the page
    switch (m_state->getActivity())
    {
        case PDFOCRActivity::Applying:
            return PDFOCRPageEditRefusal::Applying;

        case PDFOCRActivity::Stopping:
            return PDFOCRPageEditRefusal::Stopping;

        case PDFOCRActivity::None:
        case PDFOCRActivity::Preparing:
        case PDFOCRActivity::Recognizing:
            break;
    }

    if (m_state->isPageInWork(pageIndex))
    {
        return PDFOCRPageEditRefusal::InWork;
    }

    // An outdated result is marked stale by the state: it is asked before "no result"
    const PDFOCRDocumentState::ResultMatch match = m_state->getResultMatch(pageIndex);
    if (match == PDFOCRDocumentState::ResultMatch::Changed)
    {
        return PDFOCRPageEditRefusal::Changed;
    }

    const PDFOCRPageResult* result = m_state->getSession()->getPage(pageIndex);
    if (!result || !result->hasResult())
    {
        return PDFOCRPageEditRefusal::NoResult;
    }

    if (match == PDFOCRDocumentState::ResultMatch::Pending)
    {
        return PDFOCRPageEditRefusal::Pending;
    }

    return PDFOCRPageEditRefusal::None;
}

PDFOCRPartOutcome PDFOCRReviewEdits::getPageEditGuard(PDFInteger pageIndex) const
{
    const PDFOCRPageEditRefusal refusal = getPageEditRefusal(pageIndex);
    return refusal == PDFOCRPageEditRefusal::None ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getRefusalText(refusal, pageIndex));
}

QString PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal refusal, PDFInteger pageIndex)
{
    const QString page = QString::number(pageIndex + 1);
    switch (refusal)
    {
        case PDFOCRPageEditRefusal::None:
            break;

        case PDFOCRPageEditRefusal::NoRevision:
            return tr("No document is open in the tool.");

        case PDFOCRPageEditRefusal::NoPage:
            return tr("The page is not in the document.");

        case PDFOCRPageEditRefusal::Applying:
            return tr("The text layer is being written. Corrections are possible again when the writing has ended.");

        case PDFOCRPageEditRefusal::Stopping:
            return tr("The recognition is stopping. Corrections are possible again when it has stopped.");

        case PDFOCRPageEditRefusal::InWork:
            return tr("Page %1 is being recognized. It can be corrected after its recognition has finished.").arg(page);

        case PDFOCRPageEditRefusal::NoResult:
            return tr("Page %1 has no recognized text.").arg(page);

        case PDFOCRPageEditRefusal::Pending:
            return tr("Page %1 is being compared with the changed document. Try again in a moment.").arg(page);

        case PDFOCRPageEditRefusal::Changed:
            return tr("The content of page %1 has changed since it was recognized. Its text can be read and exported; recognize the page again to correct it.").arg(page);

        case PDFOCRPageEditRefusal::FingerprintUnknown:
            return tr("Page %1 is still being analyzed. Try again in a moment.").arg(page);
    }

    return QString();
}

std::vector<PDFInteger> PDFOCRReviewEdits::getEditablePages(const std::vector<PDFInteger>& pages) const
{
    std::vector<PDFInteger> result;
    result.reserve(pages.size());
    for (const PDFInteger pageIndex : pages)
    {
        if (getPageEditRefusal(pageIndex) == PDFOCRPageEditRefusal::None)
        {
            result.push_back(pageIndex);
        }
    }
    return result;
}

PDFOCRPageEditRefusal PDFOCRReviewEdits::getTextLineRefusal(PDFInteger pageIndex) const
{
    const PDFOCRPageEditRefusal refusal = getPageEditRefusal(pageIndex);
    if (refusal != PDFOCRPageEditRefusal::NoResult)
    {
        return refusal;
    }

    // A page without a result gets one made by hand, bound to the content of the page of now
    return m_state->getPageFingerprint(pageIndex).isEmpty() ? PDFOCRPageEditRefusal::FingerprintUnknown : PDFOCRPageEditRefusal::None;
}

PDFOCRPartOutcome PDFOCRReviewEdits::getTextLineGuard(PDFInteger pageIndex) const
{
    const PDFOCRPageEditRefusal refusal = getTextLineRefusal(pageIndex);
    return refusal == PDFOCRPageEditRefusal::None ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getRefusalText(refusal, pageIndex));
}

PDFOCRPartOutcome PDFOCRReviewEdits::addTextLine(PDFInteger pageIndex, const QString& text, const PDFOCRQuad& quad, int* newLineId)
{
    const PDFOCRPageEditRefusal refusal = getTextLineRefusal(pageIndex);
    if (refusal != PDFOCRPageEditRefusal::None)
    {
        return PDFOCRPartOutcome::refused(getRefusalText(refusal, pageIndex));
    }

    // Everything the session would refuse is refused before the page is touched
    const QString lineText = text.simplified();
    if (lineText.isEmpty() || lineText.size() > PDFOCRValidator::MaximumTextLength || !PDFOCRValidator::isValidText(lineText) || !quad.isValid())
    {
        return PDFOCRPartOutcome::refused(getInvalidLineText());
    }

    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageResult* existing = session->getPage(pageIndex);
    const bool hasResult = existing && existing->hasResult();
    const qint64 wordCount = hasResult ? PDFOCRReviewEditsHelper::getWordCount(*existing) : 0;
    const qint64 newWordCount = qint64(lineText.count(QChar(' '))) + 1;
    if (wordCount + newWordCount > PDFOCRValidator::MaximumWordsPerPage)
    {
        return PDFOCRPartOutcome::refused(getTooManyWordsText());
    }

    if (!hasResult)
    {
        // The page as a result without text, bound to its content in the held revision
        const quint64 revision = m_state->getRevision();
        PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = PDFOCRPageState::NoText;
        result.pageFingerprint = m_state->getPageFingerprint(pageIndex);
        result.provenance.engineId = QLatin1String(MANUAL_ENGINE_ID);
        if (!m_state->setPageResult(revision, std::move(result)) || !m_state->isCurrentRevision(revision))
        {
            // A slot of the state took another revision
            return PDFOCRPartOutcome::refused(PDFOCRDocumentState::getStalePlanText());
        }
    }

    int lineId = 0;
    if (!session->insertLine(pageIndex, -1, lineText, quad, &lineId))
    {
        return PDFOCRPartOutcome::refused(getInvalidLineText());
    }

    if (newLineId)
    {
        *newLineId = lineId;
    }
    return PDFOCRPartOutcome::done();
}

QString PDFOCRReviewEdits::getUserWordText(const QString& text)
{
    // The user word is the text without the surrounding punctuation, the case is kept
    qsizetype first = 0;
    qsizetype last = text.size();
    while (first < last && !text.at(first).isLetterOrNumber())
    {
        ++first;
    }
    while (last > first && !text.at(last - 1).isLetterOrNumber())
    {
        --last;
    }
    return text.mid(first, last - first);
}

PDFOCRPartOutcome PDFOCRReviewEdits::getLineAlignGuard(PDFInteger pageIndex, int lineId) const
{
    const PDFOCRPartOutcome pageGuard = getPageEditGuard(pageIndex);
    if (!pageGuard.isDone())
    {
        return pageGuard;
    }

    const PDFOCRPageResult* page = m_state->getSession()->getPage(pageIndex);
    const PDFOCRLine* line = page ? page->findLine(lineId) : nullptr;
    if (!line)
    {
        return PDFOCRPartOutcome::refused(getNoWordText());
    }

    if (qsizetype(line->words.size()) > MaximumAlignedLineWords)
    {
        return PDFOCRPartOutcome::refused(getLineTooLongText());
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRReviewEdits::getLineTextGuard(PDFInteger pageIndex, int lineId, const QString& text) const
{
    const PDFOCRPartOutcome lineGuard = getLineAlignGuard(pageIndex, lineId);
    if (!lineGuard.isDone())
    {
        return lineGuard;
    }

    const PDFOCRPartOutcome textCheck = checkLineText(text);
    if (!textCheck.isDone())
    {
        return textCheck;
    }

    if (getTextWordCount(text) > MaximumAlignedLineWords)
    {
        return PDFOCRPartOutcome::refused(getLineTooLongText());
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRReviewEdits::checkLineText(const QString& text)
{
    if (text.size() > PDFOCRValidator::MaximumTextLength || !PDFOCRValidator::isValidText(text))
    {
        return PDFOCRPartOutcome::refused(getInvalidTextText());
    }
    return PDFOCRPartOutcome::done();
}

qsizetype PDFOCRReviewEdits::getTextWordCount(const QString& text)
{
    // Linear in the text (at most PDFOCRValidator::MaximumTextLength characters for a checked text)
    qsizetype count = 0;
    bool isInWord = false;
    for (const QChar character : text)
    {
        const bool isSpace = character.isSpace();
        if (!isSpace && !isInWord)
        {
            ++count;
        }
        isInWord = !isSpace;
    }
    return count;
}

bool PDFOCRReviewEdits::isReplacementAlignable(const PDFOCRPageResult& page, const std::vector<PDFOCRSession::FindHit>& hits, const QString& replacement)
{
    // The hits of one line are next to each other and the lines come in the order of the page (the search walks them
    // so): one walk over the lines and the hits together
    size_t first = 0;
    for (const PDFOCRBlock& block : page.blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            if (first >= hits.size())
            {
                return true;
            }
            if (hits[first].lineId != line.id)
            {
                continue;
            }

            size_t last = first;
            bool spansWords = false;
            while (last < hits.size() && hits[last].lineId == line.id)
            {
                spansWords = spansWords || !hits[last].singleWord;
                ++last;
            }

            // Only a line with a hit across its words is aligned again by the session
            if (spansWords && (qsizetype(line.words.size()) > MaximumAlignedLineWords ||
                               PDFOCRReviewEditsHelper::getReplacedWordCount(line, hits, first, last, replacement) > MaximumAlignedLineWords))
            {
                return false;
            }
            first = last;
        }
    }

    // A hit of no line of the page: these are not the hits of this record
    return first >= hits.size();
}

bool PDFOCRReviewEdits::isAnyReplacementAlignable(const PDFOCRPageResult& page, const QString& text, const QString& replacement)
{
    // An upper bound of getReplacedWordCount from the lengths alone: a line of n characters has at most (n + 1) / 2 words
    // and n / m occurrences of a text of m characters; each occurrence adds the words of the replacement and may leave
    // the rest of a word behind it
    const qsizetype textLength = qMax(qsizetype(1), text.size());
    const qsizetype addedWords = getTextWordCount(replacement) + 1;
    for (const PDFOCRBlock& block : page.blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            const qsizetype wordCount = qsizetype(line.words.size());
            qsizetype length = wordCount;
            for (const PDFOCRWord& word : line.words)
            {
                length += word.text.size();
            }
            if (wordCount > MaximumAlignedLineWords || (length + 1) / 2 + (length / textLength) * addedWords > MaximumAlignedLineWords)
            {
                return false;
            }
        }
    }
    return true;
}

PDFOCRPartOutcome PDFOCRReviewEdits::addUserWord(const QString& word)
{
    // A user word is stored outside of the document
    const PDFOCRPartOutcome copyGuard = getCopyTextGuard();
    if (!copyGuard.isDone())
    {
        return copyGuard;
    }

    const QString text = getUserWordText(word);
    if (text.isEmpty() || text.size() > PDFOCRConfiguration::MaximumUserEntryLength || !PDFOCRValidator::isValidText(text) || text.contains(QChar('\n')))
    {
        return PDFOCRPartOutcome::refused(getInvalidUserWordText());
    }

    PDFOCRSession* session = m_state->getSession();
    if (session->getReviewCriteria().isAcceptedWord(text))
    {
        // The criteria accept it already
        return PDFOCRPartOutcome::done();
    }

    PDFOCRConfiguration configuration = session->getConfiguration();
    if (configuration.userWords.size() >= PDFOCRConfiguration::MaximumUserEntryCount)
    {
        return PDFOCRPartOutcome::refused(getTooManyUserWordsText());
    }

    configuration.userWords << text;
    session->setConfiguration(std::move(configuration));
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRReviewEdits::addUserWord(PDFInteger pageIndex, int wordId)
{
    const PDFOCRPartOutcome copyGuard = getCopyTextGuard();
    if (!copyGuard.isDone())
    {
        return copyGuard;
    }

    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageResult* page = session->getPage(pageIndex);
    const PDFOCRWord* word = page ? page->findWord(wordId) : nullptr;
    if (!word)
    {
        return PDFOCRPartOutcome::refused(getNoWordText());
    }

    const QString text = word->text;
    const PDFOCRPartOutcome outcome = addUserWord(text);
    if (!outcome.isDone())
    {
        return outcome;
    }

    // The word is confirmed with it, when it is not reviewed yet and its page can be edited (the
    // slots of the configuration have run: the word is looked up again)
    if (getPageEditRefusal(pageIndex) == PDFOCRPageEditRefusal::None)
    {
        const PDFOCRPageResult* currentPage = session->getPage(pageIndex);
        const PDFOCRWord* currentWord = currentPage ? currentPage->findWord(wordId) : nullptr;
        if (currentWord && currentWord->reviewState == PDFOCRReviewState::Unreviewed)
        {
            session->setWordReviewState(pageIndex, wordId, PDFOCRReviewState::Confirmed);
        }
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRReviewEdits::getCopyTextGuard() const
{
    const bool isAllowed = m_state && m_state->getEnvironment() && m_state->getFacts().canCopyContent;
    return isAllowed ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getCopyNotPermittedText());
}

QString PDFOCRReviewEdits::getCopyNotPermittedText()
{
    return tr("The permissions of the document do not allow copying its content");
}

PDFOCRPartOutcome PDFOCRReviewEdits::getStepGuard(bool isUndo, bool* isDropped, PDFInteger* droppedRecord) const
{
    if (!m_state)
    {
        return PDFOCRPartOutcome::refused(getRefusalText(PDFOCRPageEditRefusal::NoRevision, -1));
    }

    const PDFOCRSession* session = m_state->getSession();
    if (!(isUndo ? session->canUndo() : session->canRedo()))
    {
        return PDFOCRPartOutcome::refused(getNoStepText(isUndo));
    }

    const PDFOCRActivity activity = m_state->getActivity();
    if (activity == PDFOCRActivity::Applying || activity == PDFOCRActivity::Stopping)
    {
        const PDFOCRPageEditRefusal refusal = activity == PDFOCRActivity::Applying ? PDFOCRPageEditRefusal::Applying : PDFOCRPageEditRefusal::Stopping;
        return PDFOCRPartOutcome::refused(getRefusalText(refusal, -1));
    }

    // Bounded by the pages of one step. What passes in a moment is asked first: nothing is
    // dropped while a page of the step may still match.
    const std::vector<PDFInteger> pages = isUndo ? session->getUndoPages() : session->getRedoPages();
    const PDFInteger pageCount = m_state->getPageCount();
    for (const PDFInteger pageIndex : pages)
    {
        if (pageIndex < 0 || pageIndex >= pageCount)
        {
            continue;
        }

        if (m_state->isPageInWork(pageIndex))
        {
            return PDFOCRPartOutcome::refused(getRefusalText(PDFOCRPageEditRefusal::InWork, pageIndex));
        }

        if (m_state->getResultMatch(pageIndex) == PDFOCRDocumentState::ResultMatch::Pending)
        {
            return PDFOCRPartOutcome::refused(getRefusalText(PDFOCRPageEditRefusal::Pending, pageIndex));
        }
    }

    // A record, which is no page of the review any more: parked, or outdated
    for (const PDFInteger pageIndex : pages)
    {
        const bool isPage = pageIndex >= 0 && pageIndex < pageCount;
        if (!isPage || m_state->getResultMatch(pageIndex) == PDFOCRDocumentState::ResultMatch::Changed)
        {
            if (isDropped)
            {
                *isDropped = true;
            }
            if (droppedRecord)
            {
                *droppedRecord = pageIndex;
            }
            return PDFOCRPartOutcome::refused(getOutdatedStepText());
        }
    }

    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRReviewEdits::getUndoGuard() const
{
    return getStepGuard(true, nullptr, nullptr);
}

PDFOCRPartOutcome PDFOCRReviewEdits::getRedoGuard() const
{
    return getStepGuard(false, nullptr, nullptr);
}

bool PDFOCRReviewEdits::isStepOutdated(bool isUndo) const
{
    bool isDropped = false;
    getStepGuard(isUndo, &isDropped, nullptr);
    return isDropped;
}

PDFOCRPartOutcome PDFOCRReviewEdits::applyStep(bool isUndo)
{
    bool isDropped = false;
    PDFInteger droppedRecord = -1;
    const PDFOCRPartOutcome outcome = getStepGuard(isUndo, &isDropped, &droppedRecord);
    if (isDropped)
    {
        // The steps of the record go (both directions); nothing else is applied by this call
        m_state->getSession()->clearHistoryOfPage(droppedRecord);
        return outcome;
    }

    if (!outcome.isDone())
    {
        return outcome;
    }

    // The last call: the session emits
    if (isUndo)
    {
        m_state->getSession()->undo();
    }
    else
    {
        m_state->getSession()->redo();
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRReviewEdits::undo()
{
    return applyStep(true);
}

PDFOCRPartOutcome PDFOCRReviewEdits::redo()
{
    return applyStep(false);
}

QString PDFOCRReviewEdits::getNoStepText(bool isUndo)
{
    return isUndo ? tr("There is nothing to undo.") : tr("There is nothing to redo.");
}

QString PDFOCRReviewEdits::getOutdatedStepText()
{
    return tr("This step belongs to a page that has changed in the document or is not in it any more. It cannot be applied and is removed from the history.");
}

QString PDFOCRReviewEdits::getInvalidLineText()
{
    return tr("A text line needs a text and a rectangle on the page.");
}

QString PDFOCRReviewEdits::getTooManyWordsText()
{
    return tr("The page cannot hold more words.");
}

QString PDFOCRReviewEdits::getInvalidUserWordText()
{
    return tr("This text cannot be a user word.");
}

QString PDFOCRReviewEdits::getTooManyUserWordsText()
{
    return tr("The list of the user words is full.");
}

QString PDFOCRReviewEdits::getNoWordText()
{
    return tr("The word is not on the page any more.");
}

QString PDFOCRReviewEdits::getInvalidTextText()
{
    return tr("The text is too long or contains characters that cannot be written.");
}

QString PDFOCRReviewEdits::getLineTooLongText()
{
    return tr("The line has too many words to be edited as a whole. Edit its words one by one.");
}

}   // namespace pdf
