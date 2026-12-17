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
#include "pdfocrparts.h"

#include <QObject>

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRRuntime;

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

/// The answer of a rerun: the user chooses, nothing is replaced silently
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRerunCandidate
{
    enum class Result
    {
        None,
        Found,          ///< currentText and newText differ or are equal - both are shown
        NothingFound,   ///< The engine returned no text for the target
        Failed          ///< With the reason of the outcome
    };

    PDFOCRPartOutcome outcome;
    quint64 revision = 0;
    PDFOCRRerunTarget target;
    Result result = Result::None;
    QString currentText;
    QString newText;
};

/// THE RERUN OF A WORD, A LINE, A REGION OR A CORRECTED PAGE (requirement W05). BUILT BY STAGE O3
/// (package of the review); until then start() answers NotBuilt.
///
/// One rerun at a time; start() while one runs is Refused. It is a recognition job of ONE page
/// with one worker through PDFOCRRuntime::startJob (the environment of the held revision), so the
/// gate of the model management and the retire without a wait hold for it too. The page must be
/// editable (PDFOCRReviewEdits::isPageEditable). The candidate is held in the revision data of the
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
/// Reports: candidateReady() last, once per started rerun (also NothingFound and Failed). Never a
/// wait, never a question. Thread: the thread of the state (GUI).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRerun : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRRerun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent);
    virtual ~PDFOCRRerun() override;

    PDFOCRPartOutcome start(const PDFOCRRerunTarget& target);
    void cancel();
    bool isRunning() const;

    bool hasCandidate() const;
    PDFOCRRerunCandidate getCandidate() const;
    PDFOCRPartOutcome applyCandidate(bool accept);

Q_SIGNALS:
    void candidateReady();

private:
    PDFOCRDocumentState* m_state = nullptr;
    PDFOCRRuntime* m_runtime = nullptr;
};

}   // namespace pdf

#endif // PDFOCRRERUN_H
