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

#ifndef PDFOCRREVIEWEDITS_H
#define PDFOCRREVIEWEDITS_H

#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"
#include "pdfocrsession.h"

#include <QCoreApplication>
#include <QString>

#include <vector>

namespace pdf
{

class PDFOCRDocumentState;

/// Why a page cannot be edited now (PDFOCRReviewEdits::getPageEditRefusal). The GUI shows the
/// text of the reason (getRefusalText); the kind is for a caller, which treats one of them in its
/// own way (a page still analyzed is asked from the page pass).
enum class PDFOCRPageEditRefusal
{
    None,               ///< The page can be edited
    NoRevision,         ///< The state holds no document
    NoPage,             ///< Not a page of the held revision
    Applying,           ///< The text layer is being written or removed
    Stopping,           ///< A recognition was asked to stop and finishes its pages
    InWork,             ///< The page is in the job of the run or of the rerun (PDFOCRDocumentState::isPageInWork)
    NoResult,           ///< The page has no result (never recognized, failed, skipped, canceled)
    Pending,            ///< Its result waits for the fingerprint of the page in a new revision
    Changed,            ///< Its result is outdated: the page has another content now
    FingerprintUnknown  ///< addTextLine on a page without a result, whose fingerprint the page pass has not delivered yet
};

/// THE GUARD AND THE SPECIAL EDITS OF THE REVIEW (requirement W17, words and lines), built by
/// stage O3. A value over the state: made where it is needed (PDFOCRReviewEdits(state)), it keeps
/// nothing.
///
/// THE GUARD: getPageEditGuard(page) is the ONE answer to "may this page be edited now" - Refused
/// with the reason while the page is in the running job (PDFOCRDocumentState::isPageInWork, which
/// the run and the rerun publish - this class never knows the run), while its result does not match the held
/// revision (PDFOCRDocumentState::ResultMatch::Pending or Changed), while the activity is Applying
/// or Stopping, or when the page has no result. Every edit of the review (the panel, the canvas,
/// Find and Replace, the rerun) asks it first and then calls the edit of PDFOCRSession, which makes
/// the undo step. The plain edits of a word or a line are NOT repeated here.
///
/// WHILE SOMETHING RUNS (the order of the reasons is the order of the checks):
///   - Applying, Stopping: every page is refused (the write works on copies of the results, which
///     the state marks applied at its end; a stop restores the pages it did not reach);
///   - Preparing, Recognizing (a run or a rerun): only the pages in work are refused - the review of
///     the finished pages goes on (frame convert-ocr-running-review);
///   - a new revision: a page is refused while its result is Pending (the page pass delivers its
///     fingerprint in a moment) and for good when it is Changed (recognize the page again).
/// A refusal is never silent: the caller shows the reason of the outcome (the status bar, a
/// transient message), it does not only gray the control.
///
/// WHICH EDIT OF THE REVIEW GOES WHERE (frames convert-ocr-review-more, -edit-box, -insert-word,
/// -text-line*, -move-line, -delete-line, -confirm-all, -find-replace-all):
///   - an entry here, because it needs more than the session: addTextLine (a page without a
///     result), addUserWord (the configuration, the permission), undo / redo (the pages of the step);
///   - an entry of the cursor (PDFOCRReviewCursor::execute): confirm, a typed text, Not Text,
///     Restore Original, Skip, Previous - the commands the panel and the popup share;
///   - a call of PDFOCRSession after getPageEditGuard(page).isDone(): Edit box (setWordQuad),
///     Insert word after (insertWord, an invalid quad = estimated), Merge with next (mergeWords),
///     Split at cursor (splitWord), Delete word (removeWord), Merge with next line (mergeLines),
///     Split line after word (splitLine), Move line to block (moveLineToBlock), Move up / down
///     (moveLine, moveBlock), Delete line and the emptied field Line (removeLine), the field Line
///     (setLineText), Confirm all on page (confirmAllWords), Replace All (replaceAll over
///     getEditablePages of its scope). The cursor follows every one of them by the signals of the
///     state: no call tells it.
///
/// THE SPECIAL EDITS:
///   - addTextLine: on a page with a result it is PDFOCRSession::insertLine into a new block. A page
///     without a result is created first as NoText with the fingerprint of the held revision
///     (PDFOCRDocumentState::getPageFingerprint) and the engine MANUAL_ENGINE_ID; when the
///     fingerprint is not known yet the edit is Refused (FingerprintUnknown: the caller asks the
///     page pass to serve the page first - nothing waits). The line is ONE undo step; its Undo
///     leaves the page with its empty result. getTextLineGuard(page) answers before the rectangle
///     is drawn.
///   - addUserWord(word): the word without its surrounding punctuation (getUserWordText; the case
///     kept) is added to the user words of the configuration of the session within the bounds of
///     PDFOCRConfiguration (MaximumUserEntryCount, MaximumUserEntryLength); a word the criteria
///     accept already is Done and changes nothing. addUserWord(page, word) is "Add to user words" of
///     a word: its text is added and the word, when it is not reviewed yet and its page can be
///     edited, is confirmed (one undo step; the Undo takes the confirmation back, not the user
///     word - the configuration is not part of the history).
///
/// THE RECOGNIZED TEXT AND THE PERMISSION CopyContent (decision D of the owner): getCopyTextGuard
/// is the ONE answer to "may recognized text leave the tool" - Done when the document allows
/// copying its content (PDFOCRDocumentFacts::canCopyContent of the held revision, the permissions
/// of the tab: an unlocked owner password allows it), else Refused with getCopyNotPermittedText.
/// While it is refused the fields of the review give no text away (no copy, no cut, no drag),
/// "Copy text of the item / of the page" are refused and so is addUserWord (a user word is stored
/// outside of the document). The edits themselves need no permission of the document: nothing is
/// written before the apply.
///
/// UNDO AND REDO are edits: getUndoGuard / getRedoGuard and undo / redo are their one way.
///   - Refused with the reason while the activity is Applying or Stopping and while a page of the
///     step is in work or Pending. (The session alone does not see it: a page in work keeps its
///     result and its state.)
///   - A NEW REVISION KEEPS THE WHOLE HISTORY: the state moves the steps with their results. A step
///     that holds a record, which is no page of the review any more - outdated (Changed) or parked
///     - cannot be applied to the document: undo / redo DROPS the steps of that record
///     (PDFOCRSession::clearHistoryOfPage - the one caller besides the session's own new result of a
///     page), applies NOTHING else in that call and answers Refused with getOutdatedStepText; the
///     next Undo applies the step under it. So one press never undoes a step other than the one
///     the user was told, and the history is never blocked for good. The guard answers the same
///     refusal before the call: the command stays ENABLED for it (its press drops the step and
///     shows the text), it is disabled only for the other refusals.
///   - Without a step: Refused with getNoStepText.
///
/// Thread: the thread of the state (GUI). No thread of its own, no question, no file. Bounds: the
/// guard is constant; getEditablePages is linear in its pages; addTextLine in the words of its
/// page; addUserWord in the user words (at most MaximumUserEntryCount); undo / redo in the pages
/// of one step.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRReviewEdits
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFOCRReviewEdits)

public:
    explicit PDFOCRReviewEdits(PDFOCRDocumentState* state);

    /// The engine of a result made by hand (a text line on a page without a result)
    static constexpr const char* MANUAL_ENGINE_ID = "manual";

    // ------------------------------------------------------------------ the guard

    PDFOCRPartOutcome getPageEditGuard(PDFInteger pageIndex) const;

    /// The kind of the refusal of getPageEditGuard (None = the page can be edited)
    PDFOCRPageEditRefusal getPageEditRefusal(PDFInteger pageIndex) const;

    /// The translated reason of a refusal (empty for None); \p pageIndex is named from 1
    static QString getRefusalText(PDFOCRPageEditRefusal refusal, PDFInteger pageIndex);

    /// The pages of \p pages that can be edited now, in their order (Replace All)
    std::vector<PDFInteger> getEditablePages(const std::vector<PDFInteger>& pages) const;

    // ------------------------------------------------------------------ the special edits

    /// A text line may be added to the page now (see the class)
    PDFOCRPartOutcome getTextLineGuard(PDFInteger pageIndex) const;
    PDFOCRPageEditRefusal getTextLineRefusal(PDFInteger pageIndex) const;

    PDFOCRPartOutcome addTextLine(PDFInteger pageIndex, const QString& text, const PDFOCRQuad& quad, int* newLineId);

    PDFOCRPartOutcome addUserWord(const QString& word);
    PDFOCRPartOutcome addUserWord(PDFInteger pageIndex, int wordId);

    /// The text without its surrounding characters, which are neither letters nor digits
    static QString getUserWordText(const QString& text);

    // ------------------------------------------------------------------ the edits that align a line

    /// The most words of a line (Not text included), which an edit aligns word by word with a new
    /// text or with the words of a new recognition - the field Line (setLineText), a typed text
    /// with a space, a phrase of Replace All, the rerun of a line (SECURITY_TODO item 100: the
    /// alignment is quadratic in the words). A real line has tens of words; above the bound such an
    /// edit is refused with getLineTooLongText, the edits of one word stay possible.
    static constexpr qsizetype MaximumAlignedLineWords = 500;

    /// The line \p lineId of the page may be aligned now: getPageEditGuard(page), the line exists
    /// (getNoWordText), it has at most MaximumAlignedLineWords words (getLineTooLongText)
    PDFOCRPartOutcome getLineAlignGuard(PDFInteger pageIndex, int lineId) const;

    /// getLineAlignGuard, then the new text of the line: checkLineText and at most
    /// MaximumAlignedLineWords words of it. An empty text passes (its caller asks to delete the line).
    PDFOCRPartOutcome getLineTextGuard(PDFInteger pageIndex, int lineId, const QString& text) const;

    /// A text a word or a line gets: Done, or Refused with getInvalidTextText when it is longer than
    /// PDFOCRValidator::MaximumTextLength or not a valid text (PDFOCRValidator::isValidText). An
    /// empty text is Done.
    static PDFOCRPartOutcome checkLineText(const QString& text);

    /// The words of \p text separated by white space (the count of the words a line text makes)
    static qsizetype getTextWordCount(const QString& text);

    /// THE BOUND OF A PHRASE REPLACEMENT (SECURITY_TODO item 100, R11a-11, R11c-2; one rule of the tab Find
    /// before its dialog and of PDFOCRReplaceJob before each page): PDFOCRSession::replaceAll aligns every line
    /// with a hit across its words with its new text - \returns every such line has at most
    /// MaximumAlignedLineWords words, as it is and as the replacement makes it. \p hits are the hits of
    /// PDFOCRSession::find on \p page (that page only, in their order). A hit inside one word aligns nothing.
    /// Linear in the words of the page and in the hits (each line stops above the bound).
    static bool isReplacementAlignable(const PDFOCRPageResult& page, const std::vector<PDFOCRSession::FindHit>& hits, const QString& replacement);

    /// The quick answer without a search, from the lengths of the lines alone: true = isReplacementAlignable holds
    /// whatever the hits of \p text are; false = the hits decide. A usual line (some ten words) is far below the bound,
    /// so Find asks 2 000 pages before its dialog without a search of them
    static bool isAnyReplacementAlignable(const PDFOCRPageResult& page, const QString& text, const QString& replacement);

    // ------------------------------------------------------------------ the permission CopyContent

    PDFOCRPartOutcome getCopyTextGuard() const;

    /// "The permissions of the document do not allow copying its content" (frame convert-ocr-export-not-permitted)
    static QString getCopyNotPermittedText();

    // ------------------------------------------------------------------ undo and redo

    PDFOCRPartOutcome getUndoGuard() const;
    PDFOCRPartOutcome getRedoGuard() const;
    PDFOCRPartOutcome undo();
    PDFOCRPartOutcome redo();

    /// The guard of the step (\p isUndo: of Undo) refuses because the step is outdated: the
    /// command stays enabled, its press drops the step (see the class)
    bool isStepOutdated(bool isUndo) const;

    static QString getNoStepText(bool isUndo);
    static QString getOutdatedStepText();

    /// The texts of the refusals of the special edits
    static QString getInvalidLineText();
    static QString getTooManyWordsText();
    static QString getInvalidUserWordText();
    static QString getTooManyUserWordsText();
    static QString getNoWordText();
    static QString getInvalidTextText();
    static QString getLineTooLongText();

private:
    /// The guard of a step of the history; \p isDropped says the step holds a record, which is no
    /// page of the review any more (\p droppedRecord)
    PDFOCRPartOutcome getStepGuard(bool isUndo, bool* isDropped, PDFInteger* droppedRecord) const;
    PDFOCRPartOutcome applyStep(bool isUndo);

    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCRREVIEWEDITS_H
