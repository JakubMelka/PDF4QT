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

#ifndef PDFAPPOCRRERUN_H
#define PDFAPPOCRRERUN_H

#include "pdfaccenthue.h"
#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrcontributions.h"
#include "pdfglobal.h"
#include "pdfocrparts.h"
#include "pdfocrrerun.h"
#include "pdfocrrunplanner.h"

#include <QCoreApplication>
#include <QDialog>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QWidget>

#include <utility>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFAppToolCallout;

/// FRAME 77 (convert-ocr-review-recognize-again): "What should be recognized again?" - Cancel at the
/// leading edge, "Selected Word" (Secondary, `type`) and "Whole Line" (Primary, `text-lines`) at the
/// trailing edge. The answer is the code of QDialog::finished: a Choice (Esc and a closed dialog:
/// Cancel = QDialog::Rejected). Shown without a nested event loop (PDFAppDialogAnswer::show).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRerunWhatDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    enum Choice
    {
        Cancel = 0,
        Word = 2,
        Line = 3
    };

    static constexpr int WIDTH = 460;

    explicit PDFAppOcrRerunWhatDialog(PDFInteger pageIndex, QWidget* parent);
    virtual ~PDFAppOcrRerunWhatDialog() override;

    QPushButton* getWordButton() const { return m_wordButton.data(); }
    QPushButton* getLineButton() const { return m_lineButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }

    static QString getTitle();
    static QString getText(PDFInteger pageIndex);

private:
    void onWordClicked();
    void onLineClicked();

    QPointer<QPushButton> m_wordButton;
    QPointer<QPushButton> m_lineButton;
    QPointer<QPushButton> m_cancelButton;
};

/// FRAME 47 (convert-ocr-corrections-exist): after the result, *Recognize Again* with corrected
/// pages. Amber; Cancel at the leading edge; "Keep Corrections (Skip Pages)" (Secondary, `skip`) and
/// "Recognize and Compare" (Primary, `compare`) at the trailing edge. The answer is the code of
/// QDialog::finished, a Choice (Cancel = QDialog::Rejected).
///
/// OPENED BY WIRE from the start of *Recognize Again* when the plan of the checked pages skips pages
/// for their corrections (getCorrectedPages): Skip keeps PDFOCRRunPolicy::CorrectedPages::Skip,
/// Compare starts the run with CorrectedPages::Compare, and after the run PDFAppOcrRerunPart::
/// startCompare compares the pages one by one (frame 80); Cancel starts nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCorrectionsDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    enum Choice
    {
        Cancel = 0,
        Skip = 2,
        Compare = 3
    };

    static constexpr int WIDTH = 620;

    /// The most pages named in the title ("Pages 3, 8 and 10"); more are counted ("12 pages")
    static constexpr size_t MAXIMUM_NAMED_PAGES = 5;

    explicit PDFAppOcrCorrectionsDialog(const std::vector<PDFInteger>& pages, QWidget* parent);
    virtual ~PDFAppOcrCorrectionsDialog() override;

    QPushButton* getSkipButton() const { return m_skipButton.data(); }
    QPushButton* getCompareButton() const { return m_compareButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }

    /// The pages of the plan skipped only for their corrections (SkipReason::ManualCorrections),
    /// ascending; bounded by the pages of the plan
    static std::vector<PDFInteger> getCorrectedPages(const PDFOCRRunPlan& plan);

    static QString getTitle(const std::vector<PDFInteger>& pages);
    static QString getText();

private:
    void onSkipClicked();
    void onCompareClicked();

    QPointer<QPushButton> m_skipButton;
    QPointer<QPushButton> m_compareButton;
    QPointer<QPushButton> m_cancelButton;
};

/// FRAMES 78 (convert-ocr-review-compare-line, blue) AND 80 (convert-ocr-review-compare, amber):
/// the current and the new text with the choice. The facts "Differences" ("1 word", "3 words · 1
/// manual correction would be lost"), the box of the differences (per line "Block 3, line 1" for a
/// page, "Current" and "New" with the changed words tinted red / green and a window of context
/// words, the corrected words marked), the legend of a lost correction; "Replace" (Secondary,
/// `replace`) and "Keep Current" (Primary) at the trailing edge. The answer is the code of
/// QDialog::finished: Replace, or Keep (Esc and a closed dialog: Keep = QDialog::Rejected).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRerunCompareDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    enum Choice
    {
        Keep = 0,
        Replace = 2
    };

    static constexpr int WIDTH = 600;

    /// The lines with a difference shown in the box (the rest is counted in one line)
    static constexpr int MAXIMUM_SHOWN_LINES = 6;

    /// The words of the context shown before the first and after the last changed word of a line
    /// (frame 78: "…summarizes how the market [deve1oped] during the…")
    static constexpr int CONTEXT_BEFORE = 4;
    static constexpr int CONTEXT_AFTER = 2;

    /// The most words of one row (a long changed run is cut, "…" says so)
    static constexpr int MAXIMUM_SHOWN_WORDS = 40;

    /// \p position / \p total: "Page 1 of 3" of a comparison of pages (0 = none)
    explicit PDFAppOcrRerunCompareDialog(const PDFOCRRerunCandidate& candidate, int position, int total, QWidget* parent);
    virtual ~PDFAppOcrRerunCompareDialog() override;

    QPushButton* getReplaceButton() const { return m_replaceButton.data(); }
    QPushButton* getKeepButton() const { return m_keepButton.data(); }

    static QString getTitle(const PDFOCRRerunCandidate& candidate);
    static QString getText(const PDFOCRRerunCandidate& candidate, int position, int total);

    /// "1 word", "3 words · 1 manual correction would be lost · 12 reviewed words would be reviewed again", "None"
    static QString getDifferencesText(const PDFOCRRerunComparison& comparison);

    /// "Block 3, line 1" (empty for a line without a number)
    static QString getLineCaption(const PDFOCRRerunLineDifference& line);

    /// The tokens shown of a line: from CONTEXT_BEFORE words before its first changed word to
    /// CONTEXT_AFTER words after its last one (first, end), at most MAXIMUM_SHOWN_WORDS; a side
    /// without a changed word shows its first CONTEXT_BEFORE + CONTEXT_AFTER + 1 words
    static std::pair<int, int> getShownRange(const std::vector<PDFOCRRerunToken>& tokens);

    /// The shown tokens as a rich text: "…" where words are left out, the changed words on the tint
    /// of \p isNew (green) or of the current side (red), a corrected word Semi Bold in the accent
    /// color; every text escaped, every color a token of the theme
    static QString getLineHtml(const std::vector<PDFOCRRerunToken>& tokens, bool isNew);

    /// The plain text of the same (the accessible description of the row)
    static QString getLinePlainText(const std::vector<PDFOCRRerunToken>& tokens);

private:
    void onReplaceClicked();
    QWidget* createDifferences(const PDFOCRRerunCandidate& candidate);

    QPointer<QPushButton> m_replaceButton;
    QPointer<QPushButton> m_keepButton;
};

/// THE RERUN OF THE REVIEW FOR ONE OPEN TOOL (stage O3, package RERUN): what frames 47, 77 - 80 show
/// on the page. A child of the workspace (created by the first caller, found again by its object
/// name, as PDFAppOcrPageCommands of O2), so the menu item has a receiver that outlives its menu. It
/// drives the ONE rerun of the tool (PDFAppOcrWorkspace::getRerun) and never creates another.
///
///  - "Recognize again…" (frame 69, group WORD, place 20; PDFAppOcrRerunMenuItem) queues
///    askRerun(page, word) - Qt reads the menu after its triggered: the question of frame 77 opens
///    from the event loop; "Selected Word" / "Whole Line" start the rerun of the word / of its line
///    (startRerun). A refusal is SHOWN: a transient message of the host (as the commands of O2), and
///    the item itself is disabled with the reason as its tooltip when the page cannot be edited.
///  - While the rerun runs, the card "Recognizing the selected area again" with Stop is in the slot
///    of the review page (PDFAppOcrContributions::getReviewSlot); candidateReady replaces it: Found -
///    the comparison of frame 78 (PDFAppOcrRerunCompareDialog); NothingFound - the card of frame 79
///    "No text found in the selected area" (blue callout); Failed - a red callout with the reason;
///    Canceled - nothing (the status text says it). A card stays until the current word of the
///    review changes or the next rerun starts. Replace / Keep Current is applyCandidate (one undo
///    step); its refusal is shown.
///  - startCompare() (frame 80, called by WIRE after a run with CorrectedPages::Compare has ended):
///    the corrected pages whose new recognition waits (PDFOCRRerun::getComparePages) are compared
///    ONE AFTER ANOTHER - the part starts the next page after the choice of the previous one ("Page 1
///    of 3"); a page the rerun refuses (the guard) keeps its candidate and is named by a transient
///    message; compareFinished() is emitted once at the end. B1 (owner 2026-12-18): a page whose new
///    recognition is the same text (PDFOCRRerun::isSameText - no changed word, no lost review work) is
///    skipped without a question at the start of the sequence: its candidate is dropped, nothing is
///    replaced, no undo step; "Page 1 of N" counts only the pages asked; the end of the sequence says
///    the skipped pages in the status text (getSameTextStatus).
///  - A panel built again while a rerun of a word or a line runs gets the running card again
///    (updateRunningCard from attachPanel, R11b-17).
///  - getStatusText / statusTextChanged: the status text of the last end (frame 79: "Page 3: no text
///    was found in the selected area – the previous result is kept"); WIRE shows it.
///
/// Lifetime: the dialogs are parented to the window and owned by the part (setOwner, their answer
/// comes to its member slots, PDFAppDialogAnswer); the cards are children of the review slot (closed
/// with the panel, retired by the part when replaced); the rerun and the cursor are foreign senders
/// (PDFDeferredDeletion::connect). The destructor touches nothing: the workspace deletes the rerun
/// and the state before its children of later stages. Emits last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRerunPart : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrRerunPart(PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrRerunPart() override;

    static constexpr const char* OBJECT_NAME = "ocrRerunPart";

    /// The part of the workspace (created as its child at the first call); nullptr without a
    /// workspace or after its end
    static PDFAppOcrRerunPart* get(PDFAppOcrWorkspace* workspace);

    /// Registers the menu item and the tool contribution (PDFAppToolGUIOcr::registerParts - WIRE)
    static void registerPart();

    /// The review page of the tool (its slot holds the cards); the tool contribution sets it in
    /// attach and attachPanel
    void setReviewPage(QWidget* reviewPage);
    QWidget* getReviewPage() const { return m_reviewPage.data(); }

    /// The parent of the dialogs (its window), when there is no review page
    void setDialogParent(QWidget* widget);

    /// Opens the question of frame 77 for the word (nothing while a dialog of the part is open or
    /// the page cannot be edited - then the refusal is shown); \returns the question
    QDialog* askRerun(PDFInteger pageIndex, int wordId);

    /// Starts the rerun of the target (the answer of frame 77, tests); a refusal is shown and returned
    PDFOCRPartOutcome startRerun(const PDFOCRRerunTarget& target);

    /// Stop of the running card
    void stopRerun();

    /// Starts the comparison of the corrected pages (frame 80, see the class). \returns the pages to compare
    int startCompare();
    bool isComparing() const { return m_isComparing; }
    int getComparePosition() const { return m_comparePosition; }
    int getCompareTotal() const { return int(m_comparePages.size()); }

    /// The pages of the last sequence skipped for the same text (B1)
    int getSameTextPageCount() const { return m_sameTextPages; }

    /// The running card in the slot of the review page while a rerun of a word or a line runs (a panel built
    /// again: R11b-17); nothing otherwise
    void updateRunningCard();

    /// "3 pages were recognized with the same text" (B1, the status at the end of the sequence)
    static QString getSameTextStatus(int pages);

    QDialog* getDialog() const { return m_dialog.data(); }
    QWidget* getCard() const { return m_card.data(); }
    QString getStatusText() const { return m_statusText; }

    /// The texts of the cards and the status (frame 79 and the texts without a frame)
    static QString getRunningTitle();
    static QString getRunningText(PDFInteger pageIndex);
    static QString getNothingFoundTitle();
    static QString getNothingFoundText(const PDFOCRRerunCandidate& candidate);
    static QString getNothingFoundStatus(PDFInteger pageIndex);
    static QString getFailedTitle();

Q_SIGNALS:
    /// getStatusText has changed
    void statusTextChanged();

    /// The comparison of the corrected pages has ended (each page decided, refused or canceled)
    void compareFinished();

private:
    void onWhatAnswered(int code);
    void onCompareAnswered(int code);
    void onCandidateReady();
    void onCurrentWordChanged();
    void onStopClicked();
    void onAskQueued();

    friend class PDFAppOcrRerunMenuItem;
    friend class PDFAppOcrRegionRerunMenuItem;

    /// The slot of the menu item (the page and the word are properties of the sender action)
    void onMenuTriggered();

    /// Stage O4: the slot of "Recognize the region again" (the page and the region are properties of the sender
    /// action); the rerun starts from the event loop (no question: the region is the area)
    void onRegionMenuTriggered();
    void onRegionStartQueued();

    /// The menu item's request (queued: Qt reads the menu after QAction::triggered)
    void queueAsk(PDFInteger pageIndex, int wordId);

    /// Starts the comparison of the next page, or ends the sequence
    void compareNext();

    /// The card in the slot of the review page (the old one is retired); nullptr closes the card
    void setCard(QWidget* card);
    PDFAppToolCallout* createCallout(PDFAccentHue hue, const QString& iconName, const QString& title, const QString& text);

    void setStatusText(const QString& text);
    void showRefusal(const PDFOCRPartOutcome& outcome);
    QWidget* getDialogParent() const;
    PDFOCRRerun* getRerun() const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<QWidget> m_reviewPage;
    QPointer<QWidget> m_dialogParent;
    QPointer<QDialog> m_dialog;             ///< The open dialog of the part (parented to the window, owned by the part)
    QPointer<QWidget> m_card;               ///< The card of the part in the slot of the review page
    QPointer<QPushButton> m_stopButton;
    PDFInteger m_askPage = -1;              ///< The word of the queued question / of the open question of frame 77
    int m_askWord = 0;
    bool m_isAskQueued = false;
    bool m_isComparing = false;
    std::vector<PDFInteger> m_comparePages;
    int m_comparePosition = 0;              ///< The page compared now, from 1 (0 = none)
    int m_sameTextPages = 0;                ///< The pages of the sequence skipped for the same text (B1)
    QString m_statusText;
    PDFOCRRerunTarget m_queuedRegion;       ///< The region of a queued start (stage O4)
    bool m_isRegionQueued = false;
};

/// "Recognize the region again" (stage O4, frames convert-ocr-region-context 25, -review-regions 62,
/// -review-more 69): the rerun target Region of PDFOCRRerun. Registered twice: at the menu point Region (ORDER,
/// its own group after the items of the region, 300) - the region of the target, else the selected region of
/// the canvas (PDFAppOcrCanvasRegions::getSelectedRegion) - and in "More" (group LINE, MORE_ORDER) for the region
/// of the block of the line or of the word, when the block has one (no item otherwise). Disabled with the reason as
/// its tooltip and status tip: "Available after the recognition" without a result (frame 25), the guard of an edit,
/// an excluded region, a rerun or a run that works. A triggered item starts the rerun from the event loop
/// (PDFAppOcrRerunPart::startRerun: its card, its comparison).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionRerunMenuItem : public PDFAppOcrMenuContribution
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrRegionRerunMenuItem)

public:
    static constexpr int ORDER = 350;
    static constexpr int MORE_ORDER = 70;

    /// The page and the region of an action (properties of the action)
    static constexpr const char* PAGE_PROPERTY = "pdf4qtOcrRerunRegionPage";
    static constexpr const char* REGION_PROPERTY = "pdf4qtOcrRerunRegion";

    explicit PDFAppOcrRegionRerunMenuItem(bool isMoreItem) : m_isMoreItem(isMoreItem) { }

    virtual int getOrder() const override { return m_isMoreItem ? MORE_ORDER : ORDER; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;

    /// "Recognize the region again" and its reason before the first result ("Available after the recognition")
    static QString getText();
    static QString getAfterRecognitionText();

    /// The region the item acts on for the target (0 = none): the region of the target, the selected region of the
    /// canvas on its page (point Region), the region of the block of the line or of the word ("More")
    static int getTargetRegion(PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target, bool isMoreItem);

    /// Why the region cannot be recognized again now (empty = it can)
    static QString getRefusal(PDFAppOcrWorkspace* workspace, PDFInteger pageIndex, int regionId);

private:
    bool m_isMoreItem = false;
};

/// "Recognize again…" of the group WORD of "More" (frame 69, place 20): only on a word; disabled with
/// the reason as its tooltip when the page of the word cannot be edited or a rerun runs
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRerunMenuItem : public PDFAppOcrMenuContribution
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrRerunMenuItem)

public:
    static constexpr int ORDER = 20;

    /// The page and the word of an action (properties of the action)
    static constexpr const char* PAGE_PROPERTY = "pdf4qtOcrRerunPage";
    static constexpr const char* WORD_PROPERTY = "pdf4qtOcrRerunWord";

    virtual int getOrder() const override { return ORDER; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;

    static QString getText();
};

/// The review page of each open tool for its rerun part (PDFAppOcrToolContribution)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRerunTool : public PDFAppOcrToolContribution
{
public:
    virtual void attach(const PDFAppOcrToolParts& parts) const override;
    virtual void attachPanel(const PDFAppOcrToolParts& parts) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRRERUN_H
