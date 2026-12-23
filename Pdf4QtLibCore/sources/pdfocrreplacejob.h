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

#ifndef PDFOCRREPLACEJOB_H
#define PDFOCRREPLACEJOB_H

#include "pdfglobal.h"
#include "pdfocrparts.h"
#include "pdfocrsession.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <map>
#include <set>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRTaskRunner;

/// What Replace All replaces and where: the key and the pages of its dialog
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRReplaceRequest
{
    std::vector<PDFInteger> pages;      ///< The pages that may be edited at the answer of the dialog, ascending
    QString text;
    QString replacement;
    PDFOCRSession::FindOptions options;
};

/// The end of a Replace All
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRReplaceReport
{
    PDFOCRPartOutcome outcome;              ///< Done, Canceled (nothing was replaced) or Failed
    int occurrences = 0;                    ///< Replaced occurrences, as PDFOCRSession::replaceAll counts them
    std::vector<PDFInteger> changedPages;   ///< The pages of the one undo step
    std::vector<PDFInteger> leftOutPages;   ///< Pages that could not be edited any more at the end (P4)
};

/// REPLACE ALL OUTSIDE OF THE GUI THREAD (stage O7). The tab Find owns one job and calls it in place of PDFOCRSession::replaceAll in
/// PDFAppOcrFindPart::runReplaceConfirmed; the dialog, its texts and its pages do not change. The synchronous
/// replaceAll stays as it is for its other callers (the dialog of the old application, UnitTestsOCR).
///
///  - P1 THE NEW RECORDS ARE COMPUTED IN A WORK of one PDFOCRTaskRunner from copies of the records of the pages, at
///    most WINDOW_PAGES pages copied and computed at once (the next window is copied in the slot of finished), so the
///    copies of a document of 2 000 pages are never made in one turn of the event loop.
///  - P2 ONE RULE OF THE REPLACEMENT: the work makes a PDFOCRSession of its own (a QObject without a parent, made, used
///    and deleted in the work, connected to nobody), gives it the configuration of the session and one record after
///    the other and calls ITS replaceAll. So the counting, the empty words, the phrases over more words and the flags
///    are the ones of the session, and no line of them is written twice. Neither the session of the state nor its
///    configuration is touched by the work: it has copies.
///  - P3 ONE TAKE-OVER, ONE UNDO STEP, in the GUI thread, after the last window. It needs ONE ADDITION to the old
///    session (PERF writes it; no existing function changes):
///        /// Replaces the records of the pages by \p pages as ONE undo step \p text: the pages that may be edited and
///        /// have a record; the records are moved in. \returns the pages replaced
///        std::vector<PDFInteger> replacePageRecords(std::vector<std::pair<PDFInteger, PDFOCRPageResult>> pages, const QString& text);
///    with the byte budget of the history (item 102), the dirty flag and the signals of every edit
///    (PDFOCRSession::edit). Built: the work prepares the records with the copies the step needs (prepareRecord) and the
///    job hands them to replacePreparedRecords, which only moves them - edit copies and frees every word of 2 000 pages
///    in the GUI thread, 400 ms. The text of the step is the one of today ("Replace all").
///  - P4 AN EDIT MEANWHILE WINS NOTHING AND LOSES NOTHING: the review is not blocked. The job hears of the changed
///    records (the signals of the state); a page changed after its copy is computed again from its new record before the
///    take-over; the last check and the take-over are one turn of the event loop. Before the take-over
///    PDFOCRReviewEdits::getEditablePages is asked once more: a page in work now is left out (leftOutPages) and the
///    info line of Find names the reason, as today.
///  - P5 STOP (stop()): at once, nothing was replaced, no undo step, no signal of the session; the report Canceled comes
///    from the event loop. The same for a new revision, a cleared session and a closed document (the last without a
///    report). The work asks its control before every page.
///  - P6 PROGRESS: getDone / getTotal in pages, read by the owner by a timer of 100 ms (PDFAppOcrFindPart shows
///    "Replacing on page 120 of 2 000" with Stop in its info line, after 300 ms); no signal per page.
///  - P7 A second start is refused while the job runs; Find Next and Replace All are disabled with the reason. The
///    activity of the state is not changed (a recognition of other pages may run beside it).
///  - P8 BOUNDS: the text of the replacement and the lines are checked by Find as before (item 100). BUDGETS, 2 000 pages
///    of 300 words with one hit on each (Release, the machine of the owner): one turn of the event loop during the
///    windows at most 20 ms; the take-over with every slot of the page of the tool at most 200 ms - when the burst of
///    pageChanged of 2 000 pages needs more, the RECEIVERS gather it in one turn (as the counter of Find does), the
///    signals of the session stay.
///
/// Ownership: a QObject child of its owner; the destructor cancels the work and emits nothing. The state is held by
/// QPointer. Thread: the thread of the state (GUI).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRReplaceJob : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRReplaceJob(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRReplaceJob() override;

    /// Pages copied and computed at once (P1)
    static constexpr int WINDOW_PAGES = 32;

    /// Done = started, the end comes by finished. Refused with the reason: no document, no text to find, a run that
    /// has not ended (also a stopped one until its report)
    PDFOCRPartOutcome start(const PDFOCRReplaceRequest& request);

    /// See P5; nothing without a run and during the take-over
    void stop();

    /// From start until the report
    bool isRunning() const;

    /// Pages computed / of the request (0 / 0 without a run)
    int getDone() const;
    int getTotal() const;

Q_SIGNALS:
    /// Once per started job, from the event loop; emitted last
    void finished(const pdf::PDFOCRReplaceReport& report);

private:
    /// Copies the next window of the waiting pages (at most WINDOW_PAGES pages and, after the first page, WINDOW_WORDS
    /// words: a page may hold 200 000 words) and starts its work
    void startWindow();

    /// P3, P4: the last check, the one step and the report, in one turn of the event loop
    void takeOver();

    /// Forgets the run (the work is canceled, its result dropped); emits nothing
    void clearRun();

    /// Empties m_records; the records are freed in a thread of the pool
    void releaseRecords();

    void onWindowFinished(int generation);
    void onSessionPageChanged(qint64 pageIndex);
    void onSessionReplaced();
    void onStopped();

    /// Words copied in one turn (P8: a turn of at most 20 ms)
    static constexpr qint64 WINDOW_WORDS = 20000;

    /// A page with its new record
    struct Record
    {
        PDFOCRSession::PreparedRecord page;
        int occurrences = 0;
    };

    QPointer<PDFOCRDocumentState> m_state;
    PDFOCRTaskRunner* m_runner = nullptr;       ///< A child
    PDFOCRReplaceRequest m_request;             ///< Its pages ascending, each once
    std::set<PDFInteger> m_waitingPages;        ///< Not computed yet, or changed since
    std::set<PDFInteger> m_windowPages;         ///< In the work now and not changed since their copy
    std::map<PDFInteger, Record> m_records;     ///< The new records of the pages with an occurrence
    std::set<PDFInteger> m_longLinePages;       ///< Left out: PDFOCRReviewEdits::isReplacementAlignable
    bool m_isRunning = false;
    bool m_isStopping = false;                  ///< The report Canceled is queued
    bool m_isTakingOver = false;                ///< The step is being made: a stop comes too late
};

}   // namespace pdf

#endif // PDFOCRREPLACEJOB_H
