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

#ifndef PDFOCRRERUN_H
#define PDFOCRRERUN_H

#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>

#include <optional>
#include <vector>

class QTimer;

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRRuntime;
class PDFOCRRuntimeJob;
class PDFOCRTaskRunner;
struct PDFOCRJobSummary;
struct PDFOCRResolvedModelSet;

/// What is recognized again
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunTarget
{
    enum class Kind
    {
        None,
        Word,       ///< id = the word
        Line,       ///< id = the line (a temporary region with a margin, the layout of one line)
        Region,     ///< id = the region
        Page        ///< A corrected page of a run with the policy Compare
    };

    Kind kind = Kind::None;
    PDFInteger pageIndex = -1;
    int id = 0;
};

/// One word of a compared line (frames convert-ocr-review-compare-line 78 and -review-compare 80)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunToken
{
    QString text;
    bool isChanged = false;     ///< The word is not in the text of the other side at its place (tinted red / green)
    bool isCorrected = false;   ///< The current word was corrected by hand (text or box; the `edit` mark): the replacement loses it

    bool operator==(const PDFOCRRerunToken&) const = default;
};

/// A line of the current text with a difference: its words and the words of the new recognition
/// at its place
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunLineDifference
{
    int blockNumber = 0;    ///< "Block 3, line 1": numbered from 1 in the current page; 0 = the current text has no line here
    int lineNumber = 0;
    std::vector<PDFOCRRerunToken> current;
    std::vector<PDFOCRRerunToken> recognized;
};

/// The comparison of the current and the new text
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunComparison
{
    /// The differences in words: each run of changed words counts the longer of its two sides
    /// ("Differences · 3 words")
    int changedWords = 0;

    /// Words corrected by hand, which the replacement loses ("1 manual correction would be lost")
    int lostCorrections = 0;

    /// Words of a compared PAGE the user decided (Confirmed, Modified, Not text), which the
    /// replacement does not keep and lostCorrections does not count: a new recognition is a new
    /// text to review, their review is lost ("12 reviewed words would be reviewed again"). The
    /// review state of matched words is not carried into the replacement. 0 for a word or a line.
    int lostReviews = 0;

    /// The lines with a difference in the reading order of the current text, at most MaximumLines;
    /// omittedLines counts the rest
    std::vector<PDFOCRRerunLineDifference> lines;
    int omittedLines = 0;

    static constexpr int MaximumLines = 200;
};

/// A word of the current text for compare()
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunCompareWord
{
    QString text;
    int blockNumber = 0;
    int lineNumber = 0;
    bool isCorrected = false;

    /// The word was decided by the user (Confirmed or Modified) and the replacement drops its
    /// review: compare() counts it in PDFOCRRerunComparison::lostReviews unless it counts it in
    /// lostCorrections (the words of a compared page)
    bool isDecided = false;
};

/// The answer of a rerun: the user chooses, nothing is replaced silently
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunCandidate
{
    enum class Result
    {
        None,
        Found,          ///< currentText and newText differ or are equal - both are shown
        NothingFound,   ///< The engine returned no text for the target
        Failed          ///< With the reason of the outcome (Failed, or Canceled when it was stopped)
    };

    PDFOCRPartOutcome outcome;
    quint64 revision = 0;
    PDFOCRRerunTarget target;
    Result result = Result::None;
    QString currentText;
    QString newText;

    /// What differs (Found only)
    PDFOCRRerunComparison comparison;

    /// "line 1 of block 3" of a Word / Line target: numbered from 1 in the current page (0 = unknown)
    int blockNumber = 0;
    int lineNumber = 0;
};

/// What a rerun keeps in the state as the revision data of the rerun
/// (PDFOCRDocumentState::getRevisionData): dropped with the revision, so a candidate of an old
/// revision lands nowhere
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunData
{
    bool hasCandidate = false;              ///< The candidate of the last finished rerun of this revision
    PDFOCRRerunCandidate candidate;
    std::vector<PDFOCRWord> words;          ///< The new words of a Word / Line target (Found)
    PDFOCRPageResult regionResult;          ///< The new recognition of a Region target (Found): its blocks of the region replace those of the page
    std::optional<PDFOCRRegion> region;     ///< R12a-11: the region of a Region target as it was recognized (its rectangle, type and settings)
};

/// THE RERUN OF A WORD, A LINE, A REGION OR A CORRECTED PAGE (requirement W05). BUILT BY STAGE O3
/// (package RERUN).
///
/// One rerun at a time; start() while one runs is Refused. It is a recognition job of ONE page
/// with one worker through PDFOCRRuntime::startJob (the environment of the held revision), so the
/// gate of the model management and the retire without a wait hold for it too. The page must be
/// editable (PDFOCRReviewEdits::getPageEditGuard; start() answers its refusal). The candidate is held in the revision data of the
/// state (PDFOCRDocumentState::getRevisionData with the revision of the rerun: a candidate of an
/// old revision lands nowhere); a new revision drops it.
///
/// THE ACTIVITY OF A RERUN: while its job runs the rerun sets PDFOCRActivity::Recognizing on the
/// state (None -> Recognizing, no Preparing: the models of the held revision are resolved; ->
/// Stopping on stop(); -> None at its end) and publishes its page by
/// PDFOCRDocumentState::setPagesInWork - so getLeaveBlock, refusesOutsideChanges, the apply
/// planner and the edit guards see it as they see a run. A rerun is refused while another
/// activity than None is set (the transition is not taken).
///
/// applyCandidate(accept) folds the candidate into the session as ONE undo step
/// (PDFOCRSession::applyCandidate) or drops it.
///
/// THE REVIEW (stage O3, pdfocrreviewcursor.h, pdfocrreviewedits.h): the rerun tells the cursor of
/// the review nothing - the cursor follows the state. A replaced word or line
/// (PDFOCRSession::replaceWord, replaceLineWords: the new words name the old ones as their
/// predecessors) keeps the current word at its place; a replaced page (applyCandidate with Replace:
/// another result of the page) has no current word. The target Region is built by stage O4 (see
/// "A REGION" below). The workspace of the page creates the ONE rerun of an
/// open tool, deletes it before the state and calls cancel() in its shutDown: cancel() releases the
/// job of the rerun and waits for nothing; it emits no signal of the rerun (no candidateReady), but
/// a running rerun gives the state back as its end does - PDFOCRDocumentState::removePageInWork and
/// setActivity(None) emit the state's pagesInWorkChanged / phaseChanged synchronously, so their
/// slots run inside cancel().
///
/// Reports: candidateReady() last, once per started rerun (also NothingFound and Failed). Never a
/// wait, never a question. Thread: the thread of the state (GUI).
///
/// Built (stage O3), where the text above leaves a choice:
///   - WORD AND LINE: the area is the bounding box of the word / the line with a margin of a
///     quarter of its height on each side, clipped by the media box of the page (the engine's
///     raster limits are the job's: PDFOCRPagePreparer::getLimitedDpi of the whole page). The
///     configuration is the effective configuration of the page in the session of now
///     (PDFOCRSession::getEffectiveConfiguration) with the layout SingleWord / SingleLine, no
///     automatic orientation (the orientation the page result has is used when it was sure), no
///     blank page detection, one worker; the regions of the page are replaced by the one temporary
///     region (its exclusions kept). A REGION (stage O4, frames convert-ocr-regions-* 25,
///     -review-regions 62, -review-more 69): the area is the rectangle of the region of the page
///     (PDFOCRRegion::rect clipped by the media box, no margin; id = PDFOCRRegion::id); the
///     configuration is the effective configuration of the page (its layout kept), the job applies
///     the overrides of the region itself; the region is the one recognized region of the task
///     (its exclusions kept). A region the page does not have is Refused (getNoRegionText), an
///     excluded one too (getExcludedRegionText). The current text of a region is the words of the
///     region by the ONE rule PDFOCRSession::isWordOfRegion (R12a-4): the words of the blocks that
///     name it (PDFOCRBlock::regionId) and the words of blocks of the whole page (regionId -1)
///     whose box center lies in the rectangle of the region (a region drawn after the recognition
///     shows the old text it covers); the accepted candidate replaces exactly those words by the
///     new blocks of the region (PDFOCRSession::applyCandidate with ReplaceRegion: one undo step; a
///     block of the whole page keeps its other words, split at the region so they stay before and
///     after the new blocks in the reading order - R12c-1). The candidate keeps the region as it was
///     recognized; the apply is refused (getRegionChangedText) when its rectangle, type or settings
///     have changed since (R12a-11). "No Preparing"
///     means no activity Preparing: the models are
///     resolved (PDFOCRModelManager::createResolveTask - never a download) and the analysis of the
///     page is made when the state has none, off the thread by a PDFOCRTaskRunner whose work
///     captures a recognition lease, while the activity is already Recognizing and the page in
///     work. NothingFound = the job returned no word with a text; Failed = an error of the page, of
///     the start or of the models (the reason), Canceled = stop(), a new revision or the runtime
///     gone.
///   - A CORRECTED PAGE (frames convert-ocr-corrections-exist 47, -review-compare 80): the run of
///     stage O2 with the policy Compare recognizes every corrected page in ONE job with all its
///     workers and keeps each new result as a candidate (PDFOCRRunData::candidates, ascending by
///     the page). The rerun does NOT recognize such a page again (a second recognition would cost
///     the time of the run again and could differ from what the run found): start({Page, page})
///     takes the candidate of the run, compares it with the current result and delivers it -
///     candidateReady from the event loop (a zero timer), never inside start(); no job, no
///     activity, the page is not published as in work. A page without a candidate of the run is
///     Refused. THE QUEUE OF THE PAGES IS THE CANDIDATES OF THE RUN, and the CALLER starts the next
///     page after the choice of the previous one (getComparePages): one rerun at a time, the user
///     decides every page, a page that cannot be compared now (refused by the guard) keeps its
///     candidate and is named by the caller - nothing is replaced and nothing is dropped silently.
///     A later run with the policy Compare replaces the candidate of its page; a new revision
///     drops them all.
///   - applyCandidate(accept): Refused when no candidate waits (getNoCandidateText). The candidate
///     is dropped first in every case (one rerun, one decision). accept = false keeps the current
///     text (Done). accept = true asks getPageEditGuard and compares the current text of the target
///     with the one the candidate was compared with: a refusal or another text is Refused with the
///     reason and the current text stays; else ONE undo step - replaceWord, replaceLineWords, or
///     PDFOCRSession::applyCandidate with Replace for a page (a candidate of the run recognized as
///     review-only makes the page review-only too, never the other way: writing nothing is safe).
///     A page candidate that found no text is NothingFound and dropped at once (the current text is
///     kept; there is nothing to choose).
///   - stop(): asks the job to stop (activity Stopping); a rerun still preparing or a page compare
///     ends at once as Canceled.
///
/// Bounds: one job of one page; compare() is linear in the words of both sides apart from the gaps
/// between its anchors, each of which is compared word by word only up to MaximumGapCells cells (a
/// larger gap counts as changed as a whole); a line of very many words builds nothing quadratic.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRerun : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRRerun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent);
    virtual ~PDFOCRRerun() override;

    /// The cells of one gap of compare() compared word by word (see the class)
    static constexpr qint64 MaximumGapCells = 65536;

    PDFOCRPartOutcome start(const PDFOCRRerunTarget& target);
    void cancel();
    bool isRunning() const;

    /// Asks the running rerun to stop (see the class); nothing without one
    void stop();

    /// The target of the running rerun, or of the last one
    const PDFOCRRerunTarget& getTarget() const { return m_target; }

    /// The area the job of the running (or the last) Word / Line / Region rerun recognizes, in the
    /// page space: getArea of the box (the rectangle of a region) clipped by the media box
    const QRectF& getRunningArea() const { return m_area; }

    bool hasCandidate() const;
    PDFOCRRerunCandidate getCandidate() const;
    PDFOCRPartOutcome applyCandidate(bool accept);

    /// The corrected pages whose new recognition of the run waits for the comparison
    /// (PDFOCRRunData::candidates of the held revision), ascending
    std::vector<PDFInteger> getComparePages() const;

    /// The comparison of the run's candidate of \p pageIndex with the current text of the page, as
    /// start({Page, page}) would deliver it, but now and without a start (stage O3, B1: the caller
    /// skips a page whose new recognition is the same text). Failed with the reason when the page
    /// has no candidate. Linear in the words of the page (compare()).
    PDFOCRRerunCandidate comparePage(PDFInteger pageIndex) const;

    /// Drops the run's candidate of the page: nothing is replaced, no undo step (B1)
    void dropPageCandidate(PDFInteger pageIndex);

    /// The new recognition is the same as the current text: no changed word and no lost review
    /// work (no lost correction, no decided word that would be reviewed again)
    static bool isSameText(const PDFOCRRerunComparison& comparison);

    /// Compares the current words with the recognized ones (see PDFOCRRerunComparison and the bounds)
    static PDFOCRRerunComparison compare(const std::vector<PDFOCRRerunCompareWord>& current, const std::vector<QString>& recognized);

    /// The area of a Word / Line target before the clip by the media box: the bounding box of the
    /// quad grown by a quarter of its height (perpendicular to its baseline) along its baseline
    /// and along its normal. \p quad must be valid.
    static QRectF getArea(const PDFOCRQuad& quad);

    /// The texts of the refusals and the ends
    static QString getNoBoxText();
    static QString getNoCandidateText();
    static QString getBusyText();
    static QString getNoPageCandidateText(PDFInteger pageIndex);
    static QString getTextChangedText();
    static QString getRevisionChangedText();
    static QString getNoRegionText();
    static QString getExcludedRegionText();

    /// R12a-11: the region of a candidate was moved, resized or given other settings after its recognition
    static QString getRegionChangedText();

Q_SIGNALS:
    void candidateReady();

private:
    void onRevisionChanged();
    void onPreparationFinished(int generation);
    void onJobPageFinished(const pdf::PDFOCRPageResult& result);
    void onJobFinished(const pdf::PDFOCRJobSummary& summary);
    void onJobDestroyed(QObject* object);
    void onJobLost();
    void onCompareReady();

    /// Starts a Word or Line rerun (the guard has passed)
    PDFOCRPartOutcome startArea(const PDFOCRRerunTarget& target);

    /// Starts the job of the area with the resolved models
    void startJob(const PDFOCRResolvedModelSet& models);

    /// Builds the candidate of a Word / Line / Region target from the result of the job (\p
    /// regionResult: the result itself for a Region target)
    PDFOCRRerunCandidate createAreaCandidate(const PDFOCRPageResult& result, std::vector<PDFOCRWord>* words, PDFOCRPageResult* regionResult) const;

    /// The candidate of a Page target from the run's candidate (of \p revision)
    PDFOCRRerunCandidate createPageCandidate(const PDFOCRRerunTarget& target, quint64 revision) const;

    /// The current text of the target and its words for compare() (false = the target is gone)
    bool getCurrentWords(const PDFOCRRerunTarget& target, QString* text, std::vector<PDFOCRRerunCompareWord>* words, int* blockNumber, int* lineNumber) const;

    /// Gives the job and the preparation up (no signal of the rerun, nothing of the state)
    void releaseWork();

    /// The one end of a started rerun: the state back, the candidate stored, candidateReady last
    void finish(PDFOCRRerunCandidate candidate, std::vector<PDFOCRWord> words);
    void finish(PDFOCRRerunCandidate candidate, std::vector<PDFOCRWord> words, PDFOCRPageResult regionResult);

    /// A candidate of the target with an outcome that is not Done
    PDFOCRRerunCandidate createEnded(PDFOCRPartOutcome outcome) const;

    /// The rerun is still the one that called (this alive, running, the same generation, its revision held)
    bool isRerunAlive(const QPointer<PDFOCRRerun>& self, quint64 generation) const;

    PDFOCRDocumentState* m_state = nullptr;
    PDFOCRRuntime* m_runtime = nullptr;             ///< Kept as given (the contract of O1); read through m_runtimeGuard
    QPointer<PDFOCRRuntime> m_runtimeGuard;
    QPointer<PDFOCRRuntimeJob> m_job;
    const QObject* m_jobObject = nullptr;           ///< The address of the job (compared only)
    PDFOCRTaskRunner* m_preparationRunner = nullptr; ///< A child
    QTimer* m_compareTimer = nullptr;               ///< A child: delivers a page compare from the event loop

    PDFOCRRerunTarget m_target;
    quint64 m_revision = 0;
    quint64 m_generation = 0;
    quint64 m_lostGeneration = 0;                   ///< The rerun whose job was destroyed (its end is queued)
    bool m_isRunning = false;
    bool m_isStopping = false;
    bool m_isPreparing = false;
    bool m_hasActivity = false;                     ///< The rerun set the activity and its page in work
    bool m_hasResult = false;                       ///< The page of the job was delivered
    PDFOCRConfiguration m_configuration;            ///< The configuration of the area (the snapshot of start)
    QRectF m_area;
    std::vector<PDFOCRRegion> m_regions;            ///< The regions of the task (the temporary one + the exclusions)
    QString m_currentText;                          ///< The text of the target at the start (compared at the apply)
    std::optional<PDFOCRRegion> m_targetRegion;     ///< The region of a Region target at the start (R12a-11; compared at the apply)
    PDFOCRPartOutcome m_lastOutcome;                ///< How the last rerun ended (getCandidate without a candidate)
};

}   // namespace pdf

#endif // PDFOCRRERUN_H
