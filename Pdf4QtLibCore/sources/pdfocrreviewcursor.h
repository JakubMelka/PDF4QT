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

#ifndef PDFOCRREVIEWCURSOR_H
#define PDFOCRREVIEWCURSOR_H

#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <set>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;

/// A word of the review: a page of the held revision and the id of a word of its result
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRReviewWord
{
    PDFInteger pageIndex = -1;
    int wordId = 0;

    bool isValid() const { return pageIndex >= 0 && wordId > 0; }

    bool operator==(const PDFOCRReviewWord&) const = default;
};

/// The list "Show" of the Review tab (frame convert-ocr-review-filter), in the order of the frame
enum class PDFOCRReviewFilter
{
    AllWords,           ///< "All words" (also the words marked Not text)
    ToReview,           ///< "Words to review": PDFOCRReviewCursor::isToReview
    BelowThreshold,     ///< "Words below the confidence threshold": PDFOCRReview::isBelowThreshold
    OutsideDictionary,  ///< "Words not found in the dictionary": PDFOCRReview::isOutsideDictionary
    UnknownConfidence,  ///< "Words with unknown confidence": no score
    Corrected,          ///< "Corrected words": PDFOCRReviewState::Modified
    Confirmed,          ///< "Confirmed words": PDFOCRReviewState::Confirmed
    NotText             ///< "Not text": PDFOCRReviewState::Discarded
};

/// The words of a page, or of all pages of the review, counted by the filters. Every word is in
/// exactly one of unreviewed, corrected, confirmed and notText.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRReviewCounts
{
    qint64 words = 0;               ///< All words, Not text included (the rows of "All words")
    qint64 toReview = 0;
    qint64 belowThreshold = 0;
    qint64 outsideDictionary = 0;
    qint64 unknownConfidence = 0;
    qint64 unreviewed = 0;
    qint64 corrected = 0;
    qint64 confirmed = 0;
    qint64 notText = 0;

    /// The count of the filter (the description lines of the list "Show")
    qint64 getCount(PDFOCRReviewFilter filter) const;

    /// "N done" of the title of the tab: the words the user has decided (corrected, confirmed, not text)
    qint64 getReviewedCount() const { return corrected + confirmed + notText; }

    /// The words "Confirm all on page" confirms (frame convert-ocr-review-confirm-all; the rule of
    /// PDFOCRSession::confirmAllWords: not reviewed yet or corrected)
    qint64 getConfirmableCount() const { return unreviewed + corrected; }

    void add(const PDFOCRReviewCounts& other);
    void subtract(const PDFOCRReviewCounts& other);

    bool operator==(const PDFOCRReviewCounts&) const = default;
};

/// The commands the Review panel and the popup at the word share (frames convert-ocr-review-keyboard
/// and -review-popup*)
enum class PDFOCRReviewCommand
{
    ConfirmAndNext,     ///< Enter, "Confirm and Next", "Confirm" of the popup
    NotText,            ///< Ctrl+Delete
    RestoreOriginal,
    Skip,               ///< Ctrl+Right: the next word to review
    Previous            ///< Shift+Enter: the previous word to review
};

/// How a command ended
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRReviewCommandResult
{
    PDFOCRPartOutcome outcome;      ///< Done, or Refused with the reason the GUI shows (nothing has changed)
    bool isEdited = false;          ///< The session got ONE undo step
    bool isMoved = false;           ///< The current word is another one
    bool isReviewComplete = false;  ///< No word to review is left (frame convert-ocr-review-complete)
};

/// THE SHARED CURSOR OF THE REVIEW (stage O3): one object per document state, without a widget.
/// The Review panel, the popup at the word on the canvas and Find do not own it and do not talk to
/// each other: each reads it, calls it and follows its signals. It is THE ONE HOME of the current
/// word, of the order of the review, of the filter "Show", of the counts the GUI shows and of the
/// commands of a word.
///
/// THE PAGES OF THE REVIEW: every page of the held revision whose record is a result
/// (PDFOCRPageResult::hasResult - Done or NoText), in ascending order, checked or not: the frames
/// count over all results ("128 to review" of the tab, of the result card and of the chip are one
/// number; a stopped run reviews its five finished pages). An outdated result (Changed: the state
/// marks it stale) and a parked one are no pages of the review. A page whose result is Pending
/// after a new revision, or which is in work, STAYS a page of the review - its words are counted
/// and reached, a command on it is refused with the reason (PDFOCRReviewEdits::getPageEditGuard) -
/// so the counts do not jump while a revision is matched. Inside of a page the order is the reading
/// order of its result (blocks, lines, words).
///
/// THE ONE RULE OF "TO REVIEW" (isToReview): a word that is NOT REVIEWED YET
/// (PDFOCRReviewState::Unreviewed) and that PDFOCRReview::requiresReview names with the criteria of
/// the session (a score below the threshold, no score, not in the dictionary, an excluded region,
/// extreme scaling, added by hand). A corrected word (Modified) is decided by the user: the frames
/// count it as "corrected", never as "to review" ("196 words · 11 to review · 1 corrected"), and
/// "Enter saves the text as Corrected and goes to the next word to review" ends the review of that
/// word. Every count the GUI shows as "to review" is a count of this class. A loaded text layer
/// without review data (frame convert-ocr-reopened) needs no rule of its own: its words have no
/// score and are not reviewed, so every one of them is to review.
///
/// THE CURRENT WORD (at most one; a word of a page of the review, not only a word to review):
///   - set by the tree, the canvas or Find (setCurrentWord), moved by the commands;
///   - findWordToReview walks the order cyclically: from a word to the next (previous) word to
///     review, over the end to the start again; the only word to review is its own neighbor;
///   - IT FOLLOWS THE STATE BY ITSELF, whoever made the change (a command, an edit of the session
///     after the guard, Undo / Redo, a rerun, a run, a new revision):
///       * the word is still there: nothing changes;
///       * the word is gone and the page is the same result (a merge, a split, a rerun that
///         replaced the word or its line, a removal, an Undo / Redo): the current word becomes the
///         word that names it as its predecessor (the one at its old place in the reading order,
///         else the first), else a word it named as its predecessor (the Undo of a merge), else
///         the word at its old place in the reading order (the last word when the place is gone);
///         a page without a word left has no current word;
///       * the page got another result (a new recognition of the page, a replaced comparison), is
///         no page of the review any more (outdated, parked, the results dropped, a project), or
///         after a bulk change (PDFOCRDocumentState::pagesChanged: a new revision that renumbers
///         pages, a moved result) no longer holds the very word (its id, its text and its box):
///         there is NO current word. The cursor never guesses a word of another result.
///
/// THE COMMANDS (execute): ONE entry for the panel, the popup and the keyboard - the guard of the
/// page, the edit of the session as ONE undo step, the move of the cursor; the signals come once,
/// after all of it.
///   - ConfirmAndNext with a typed text that is empty or the text of the word: the word is
///     confirmed (a word marked Not text stays so); then the next word to review.
///   - ConfirmAndNext with another typed text: saved as Corrected (PDFOCRSession::setWordText); a
///     text with a space edits the line of the word (PDFOCRSession::setLineText, the word replaced
///     by the typed words); then the next word to review. The correction is NOT confirmed too: one
///     undo step, and Enter on a corrected word later confirms it.
///   - NotText: the word is marked Not text; the cursor stays.
///   - RestoreOriginal: the recognized text and "not reviewed" come back; the cursor stays.
///   - Skip / Previous: no edit, the next / previous word to review.
/// A command that cannot be done answers Refused with its reason and changes nothing:
/// getCommandGuard gives the same answer before (the disabled button says why). The special edits
/// are listed in pdfocrreviewedits.h.
///
/// THE COUNTS are cached per page of the review (nine numbers) with their sums and, per filter,
/// the ordered set of the pages that have a word of it. A change of ONE page
/// (PDFOCRDocumentState::pageChanged) counts that page again - its words once, never the document.
/// A bulk change (pagesChanged: a new revision, a moved result, a project) and a change of the
/// criteria of the review (the threshold, the dictionary switch, the user words) mark everything
/// old: ONE walk over the words of the pages with a result at the next read. reviewChanged() comes
/// at most once per turn of the event loop, from the event loop, so the readers count at most once
/// per turn however many pages changed. The criteria are kept (PDFOCRReviewCriteria normalizes up
/// to 10 000 user words) and made again only when their three inputs change.
///
/// Signals: currentWordChanged() - the current word is another one or none, emitted last by the
/// function or the slot that changed it, once per command (its slot reads and draws; it starts no
/// edit and never deletes the owner of the cursor); filterChanged(); reviewChanged() - the words,
/// their states or the counts may have changed (queued, see above).
///
/// It never asks, never waits, never starts work. Thread: the thread of the state (GUI). Owner: the
/// one that owns the state (the workspace of the page deletes it BEFORE the state); the destructor
/// touches nothing but its own members.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRReviewCursor : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRReviewCursor(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRReviewCursor() override;

    static constexpr int FILTER_COUNT = 8;

    // ------------------------------------------------------------------ the rules

    /// THE RULE of a word to review (see the class)
    static bool isToReview(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria);

    /// The word is shown by the filter
    static bool matchesFilter(const PDFOCRWord& word, PDFOCRReviewFilter filter, const PDFOCRReviewCriteria& criteria);

    /// The filters in the order of the list "Show"
    static std::array<PDFOCRReviewFilter, FILTER_COUNT> getFilters();

    /// The criteria of the review of the session (kept; see the class)
    const PDFOCRReviewCriteria& getCriteria() const;

    /// The page is a page of the review (see the class)
    bool isReviewPage(PDFInteger pageIndex) const;

    // ------------------------------------------------------------------ the filter

    /// The filter "Show" of the tree (ToReview at the start); it changes no count and no order
    PDFOCRReviewFilter getFilter() const { return m_filter; }
    void setFilter(PDFOCRReviewFilter filter);

    // ------------------------------------------------------------------ the counts

    /// The counts of all pages of the review ("128 to review · 0 done", "Review 128 Words")
    PDFOCRReviewCounts getCounts() const;

    /// The counts of a page (zeros for a page that is no page of the review)
    PDFOCRReviewCounts getPageCounts(PDFInteger pageIndex) const;

    /// The pages of the review with a word of the filter, ascending (the groups of the tree); with
    /// AllWords the pages with a word
    std::vector<PDFInteger> getPages(PDFOCRReviewFilter filter) const;

    /// Their number (the chip "To review 12")
    int getPageCount(PDFOCRReviewFilter filter) const;

    /// The pages of the review have words and none of them is to review (frame convert-ocr-review-complete)
    bool isReviewComplete() const;

    /// The pages whose words the cursor has counted since its creation (the budget of the counts; tests)
    qint64 getCountedPageCount() const { return m_countedPageCount; }

    // ------------------------------------------------------------------ the current word

    const PDFOCRReviewWord& getCurrentWord() const { return m_current; }
    bool hasCurrentWord() const { return m_current.isValid(); }

    /// A word chosen by the tree, the canvas or Find. \returns false and changes nothing when the
    /// page is no page of the review or has no such word
    bool setCurrentWord(PDFInteger pageIndex, int wordId);
    void clearCurrentWord();

    /// The next (\p isForward) or previous word to review from \p from in the cyclic order of the
    /// review; \p from itself when it is the only one. An invalid \p from starts before the first
    /// (after the last) word; a page with wordId 0 starts before the first (after the last) word of
    /// that page ("Review N Words" from the page the canvas shows). Invalid = no word is to review.
    /// At most three pages are walked.
    PDFOCRReviewWord findWordToReview(const PDFOCRReviewWord& from, bool isForward) const;

    /// Moves the current word to findWordToReview of it. \returns false when no OTHER word is to review
    bool moveToWordToReview(bool isForward);

    // ------------------------------------------------------------------ the commands

    /// The command can be done now on the current word: Done, or Refused with the reason
    PDFOCRPartOutcome getCommandGuard(PDFOCRReviewCommand command) const;

    PDFOCRReviewCommandResult execute(PDFOCRReviewCommand command);

    /// \p typedText is what the field of the word holds (ConfirmAndNext; ignored by the others)
    PDFOCRReviewCommandResult execute(PDFOCRReviewCommand command, const QString& typedText);

    /// "No other word requires a review" (frame convert-ocr-review-complete)
    static QString getNoOtherWordText();
    static QString getNoWordSelectedText();
    static QString getNotCorrectedText();
    static QString getNoOriginalText();
    static QString getInvalidTextText();

Q_SIGNALS:
    void currentWordChanged();
    void filterChanged();
    void reviewChanged();

private:
    /// What is remembered of the current word, to follow it (see the class)
    struct Anchor
    {
        int index = -1;                     ///< Its place in the reading order of its page
        std::vector<int> predecessorIds;
        QString text;
        PDFOCRQuad quad;
        int generation = 0;                 ///< The result it belongs to
        QDateTime recognitionTime;
    };

    void onStatePageChanged(qint64 pageIndex);
    void onStatePagesChanged();
    void onConfigurationChanged();
    void onChangeQueued();

    /// Queues ONE reviewChanged()
    void notifyReviewChanged();

    /// Counts the old pages again (see the class)
    void updateCounts() const;
    void countPage(PDFInteger pageIndex) const;

    /// The result of a page of the review; nullptr for another page
    const PDFOCRPageResult* getReviewResult(PDFInteger pageIndex) const;

    /// The first (\p isForward) or last word to review of the page among the words with a place
    /// after \p afterIndex and before \p beforeIndex; 0 = none
    int findWordToReviewOnPage(const PDFOCRPageResult& result, bool isForward, int afterIndex, int beforeIndex) const;

    /// Sets the current word without a signal and remembers its anchor (an invalid word clears)
    void setCurrent(PDFOCRReviewWord word);

    /// The current word after a change of its page (see the class); \p isBulk: after pagesChanged
    void followCurrentWord(bool isBulk);

    /// Emits currentWordChanged when the current word is not \p oldWord and no command runs
    void reportCurrentWord(const PDFOCRReviewWord& oldWord);

    PDFOCRDocumentState* m_state = nullptr;
    PDFOCRReviewFilter m_filter = PDFOCRReviewFilter::ToReview;
    PDFOCRReviewWord m_current;
    Anchor m_anchor;
    int m_commandDepth = 0;                 ///< A command runs: its end reports the current word, once
    bool m_isChangeQueued = false;

    // The criteria of the session and what they were made of
    mutable PDFOCRReviewCriteria m_criteria;
    mutable double m_criteriaThreshold = 0.0;
    mutable bool m_criteriaOutsideDictionary = false;
    mutable QStringList m_criteriaUserWords;
    mutable bool m_areCriteriaOld = true;

    // The counts (see the class): bounded by the pages with a result
    mutable std::map<PDFInteger, PDFOCRReviewCounts> m_pageCounts;
    mutable std::array<std::set<PDFInteger>, FILTER_COUNT> m_filterPages;
    mutable PDFOCRReviewCounts m_counts;
    mutable std::set<PDFInteger> m_oldPages;
    mutable bool m_areAllPagesOld = true;
    mutable qint64 m_countedPageCount = 0;
};

}   // namespace pdf

#endif // PDFOCRREVIEWCURSOR_H
