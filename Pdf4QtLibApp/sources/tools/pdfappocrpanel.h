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

#ifndef PDFAPPOCRPANEL_H
#define PDFAPPOCRPANEL_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrresultcard.h"
#include "pdfapptoolpanelparts.h"
#include "pdffluentwidgets.h"
#include "pdfocrrun.h"
#include "pdfsidetabrow.h"

#include <QDialog>
#include <QPointer>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <map>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFAppOcrResultCard;

/// THE RIGHT PANEL OF RECOGNIZE TEXT (a part of the page; frame convert-ocr, sidebar-right). The
/// widget fills the side panel of the shell (a vertical stretch), so its tab row stays pinned and
/// only the content under it scrolls.
///
/// Top to bottom:
///  1. THE TAB ROW (PDFSideTabRow): "Settings" · "Review" · "Find". Review and Find are HIDDEN
///     while their feature is not built (ReviewTab, FindTab - stage O3; the rule of
///     PDFAppOcrFeatures); once built they are enabled when the state has a result, and before
///     the first result a disabled tab says "Review – available after the recognition" (frame
///     convert-ocr-tabs-tooltip). A row with one shown tab is hidden.
///  2. THE PAGE OF THE TAB. Review and Find: an empty widget with a vertical layout
///     (getTabPage), which stage O3 fills from its own files by a tool contribution
///     (PDFAppOcrToolContribution: attach / attachPanel).
///  3. Settings:
///     a. THE CARD SLOT - one card at a time (setCard: the progress card, a callout, the result
///        card of the stages O2 - O4). The previous card is retired FROM THE EVENT LOOP (hidden
///        at once): setCard may be called from a slot of a signal of the old card itself (its
///        button starts what replaces it). The notice of an installation without an engine
///        (frame convert-ocr-no-engine) is the panel's own and is shown while the workspace has no
///        engine and no other card is set; its button "Open Project…" belongs to the feature
///        ProjectMenu (hidden until stage O4 builds it and connects it: getOpenProjectButton);
///     b. getAgainSlot(): the place of "Recognize Again (45 Pages)" and its note - the feature
///        Recognition, stage O2;
///     c. THE SECOND LEVEL (PDFSegmentedControl) "Recognition · Image · Output" and the section
///        under it. A section exists when its feature is built (getSectionFeature:
///        RecognitionCard, ImageSection, OutputSection) AND the contributions of its slot
///        (PDFAppOcrContributions::getSection; each a block of a stage) gave a block; the second
///        level is shown from two sections on. While a recognition runs the note "Changes apply to
///        the next run." is under the second level (feature Recognition); while the text layer is
///        written the sections are disabled (frame convert-ocr-applying).
///
/// THE CARD OF THE PHASE (stage O2, frames 5, 43, 44, 46, 48 - 50, 52 - 55, 57, 86 - 90): the panel
/// puts its own card (PDFAppOcrResultCard, content by PDFAppOcrCardTexts) into the slot by the phase
/// of the state - the progress of a run (the progress of PDFOCRRun is POLLED by a timer of the panel
/// only while a run is prepared, runs or stops: a computation in other threads, no signal tells
/// it; never in Applying - the write is the shell's run, its card follows changed()), the result
/// of the last run (its report comes by PDFOCRRun::finished), the failure of a run, the notices of
/// the settings (a profile, no language, missing models) - and the card "What will
/// be written" while the shell shows the result of a write (setApplySummaryShown, wired by the
/// shell). A card of another part (O3, O4) in the slot is left as it is. The pages of a run and its
/// skipped pages are the run's own (PDFOCRRunData::pages, skippedPages - the plan it started, then
/// its final plan): read when its phase is first seen and again when it ends, kept in
/// PDFAppOcrPanelSessionData; the panel plans nothing. The row button under the card (the again
/// slot) reads "Recognize Remaining N Pages" after a stopped run and recognizes the pages of the run
/// without a result (never a page its final plan skipped) by startRecognition(pages) - the checked
/// pages stay (owner 2026-12-18: the card has no such button); else "Recognize Again (N Pages)",
/// which asks frame 47 first when the plan skips pages for their manual corrections
/// (PDFAppOcrCorrectionsDialog, at every such start). The link of the failed pages checks only
/// them; "Review N Words" shows the tab Review and makes the first word to review from the current
/// page the word of the cursor (stage O3).
///
/// THE NUMBERS "TO REVIEW" (stage O3) are the counts of the cursor of the review
/// (PDFOCRReviewCursor: not reviewed yet and requiring a review): the row and the button of the
/// result card (getCounts, all pages of the review - one number with the tab and the chip), the
/// words not reviewed yet of "What will be written" (getPageCounts of the pages to write).
///
/// A RERUN OF THE REVIEW (PDFAppOcrWorkspace::isRerunActive) is no run of pages: the tab Settings
/// shows the phase of the results while it runs (getShownPhase) - no progress card, no new run
/// tracked, the again button disabled.
///
/// The panel follows PDFAppOcrWorkspace::changed and PDFOCRRun::finished (foreign senders:
/// PDFDeferredDeletion::connect). Signals: none.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPanelPart : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    enum Tab
    {
        TabSettings = 0,
        TabReview = 1,
        TabFind = 2
    };

    static constexpr int TAB_COUNT = 3;
    static constexpr int TAB_ROW_BOTTOM = 8;    ///< Under the tab row
    static constexpr int ITEM_GAP = 8;          ///< Between the items of the Settings tab
    static constexpr int PROGRESS_INTERVAL = 250;   ///< Milliseconds between two polls of the progress

    explicit PDFAppOcrPanelPart(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrPanelPart() override;

    /// Declares the features this part builds (PanelTabs, NoEngineNotice)
    static void registerPart();

    static QString getTabText(int tab);
    static QString getTabIconName(int tab);

    /// "Review – available after the recognition"
    static QString getTabUnavailableText(int tab);

    static QString getSectionText(PDFAppOcrSectionSlot slot);

    /// The feature of a section (a section of a feature, which is not built, does not exist)
    static PDFAppOcrFeature getSectionFeature(PDFAppOcrSectionSlot slot);

    // ------------------------------------------------------------------ the tabs

    PDFSideTabRow* getTabRow() const { return m_tabRow.data(); }
    int getCurrentTab() const;

    /// \returns false for a disabled tab (nothing changes)
    bool setCurrentTab(int tab);

    /// The page of a tab (the layout of Review and Find is empty until stage O3)
    QWidget* getTabPage(int tab) const;

    // ------------------------------------------------------------------ the card slot

    /// Puts a card into the slot (the panel becomes its parent); the previous one is hidden now and
    /// retired from the event loop (PDFDeferredDeletion::retireLater - safe from a slot of the old
    /// card). nullptr empties the slot.
    void setCard(QWidget* card);
    QWidget* getCard() const { return m_card.data(); }

    PDFAppToolCallout* getNoEngineNotice() const { return m_noEngineNotice.data(); }
    QPushButton* getOpenProjectButton() const { return m_openProjectButton.data(); }

    QWidget* getAgainSlot() const { return m_againSlot.data(); }

    /// "Recognize Again (45 Pages)" / "Recognize Remaining 38 Pages" in the again slot, and its note
    QPushButton* getAgainButton() const { return m_againButton.data(); }
    PDFLabel* getAgainNote() const { return m_againNote.data(); }

    /// The card of the phase this panel put into the slot (nullptr = another card or none)
    PDFAppOcrResultCard* getPhaseCard() const;

    /// The content the card of the phase shows now (a pure function of the workspace; Kind::None =
    /// no card of the panel)
    PDFAppOcrCardContent createCardContent() const;

    /// The shell shows the result of a write: the slot shows the card "What will be written" until it
    /// is switched off (the shell calls it when its result dialog opens and closes)
    void setApplySummaryShown(bool isShown);
    bool isApplySummaryShown() const { return m_isApplySummaryShown; }

    /// The timer of the progress (active only in the phases Preparing, Recognizing and Stopping)
    QTimer* getProgressTimer() const { return m_progressTimer.data(); }

    /// The question of frame 47 while it is open (owned by the panel)
    QDialog* getCorrectionsDialog() const { return m_correctionsDialog.data(); }

    /// The phase the tab Settings shows: the phase of the state, except while a rerun of the review
    /// runs - then the phase of its results (Result, or Setup without one)
    PDFOCRPhase getShownPhase() const;

    // ------------------------------------------------------------------ the second level

    PDFSegmentedControl* getSectionControl() const { return m_sectionControl.data(); }

    /// The sections that have a block, in their order
    const std::vector<PDFAppOcrSectionSlot>& getSections() const { return m_sections; }

    /// The widget of a section; nullptr for a section without a block
    QWidget* getSection(PDFAppOcrSectionSlot slot) const;

    /// "Changes apply to the next run." under the second level
    PDFLabel* getNextRunNote() const { return m_nextRunNote.data(); }

    /// Commits what the user has typed and not confirmed yet in the blocks of the sections (the
    /// card Recognition with its Advanced settings, the block of the section Image:
    /// PDFAppOcrRecognitionCard::commitPendingValues, PDFAppOcrImageBlock::commitPendingValues), as
    /// leaving the fields would. The writes go through the binder; the caller re-checks itself
    /// afterwards.
    void commitPendingValues();

    /// The text of the again button: "Recognize Again (45 Pages)", or for the remaining pages of a
    /// stopped run "Recognize Remaining 38 Pages"
    static QString getAgainText(int pages, bool isRemaining);

Q_SIGNALS:
    /// The tab Find became enabled or disabled (emitted last, in the slot of the workspace's changed): the GUI reads
    /// the commands of the window again (Find of the application follows the tab; R11c-3)
    void findTabEnabledChanged();

protected:
    virtual void changeEvent(QEvent* event) override;

private:
    /// Keeps the width of the scroll bar free beside the tab row and the pages (PDFAppToolSidePanel::OWN_SCROLL_BAR)
    void updateScrollBarPadding();

    void onTabChosen(int tab);
    void onSectionChosen(int index);
    void onWorkspaceChanged();
    void onRunFinished(const pdf::PDFOCRRunReport& report);
    void onProgressTimeout();
    void onAgainClicked();
    void onCardFailedPages();
    void onCardReview();
    void onCardManageLanguages();
    void onCardClose();
    void onCardAction();
    void onCardActionQueued();
    void onOpenProjectClicked();
    void onCorrectionsAnswered(int code);

    /// Recognize Again of a stopped run: the pages of the run without a result (no slot: onAgainClicked calls it)
    void startRemainingPages();

    /// The words to review of the pages by the rule of the cursor (0 without one)
    int getToReviewCount(const std::vector<PDFInteger>& pages) const;

    void createSettingsPage(QWidget* page, QVBoxLayout* layout);
    void updateState();
    void updateCard();
    void updateAgain();
    void trackRun();

    /// The pages of the run and its skipped pages from the run's data of the held revision
    /// (PDFOCRRunData::pages, skippedPages) into the session data of the panel
    void readRunPages();

    /// The pages of the last run without a result (a stopped run), bounded by its pages
    std::vector<PDFInteger> getRemainingPages() const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFSideTabRow> m_tabRow;
    QPointer<QHBoxLayout> m_tabRowLayout;
    QPointer<QStackedWidget> m_tabStack;
    QPointer<QVBoxLayout> m_cardLayout;
    QPointer<QWidget> m_card;
    QPointer<PDFAppToolCallout> m_noEngineNotice;
    QPointer<QPushButton> m_openProjectButton;
    QPointer<QWidget> m_againSlot;
    QPointer<QPushButton> m_againButton;
    QPointer<PDFLabel> m_againNote;
    QPointer<PDFSegmentedControl> m_sectionControl;
    QPointer<PDFLabel> m_nextRunNote;
    QPointer<QStackedWidget> m_sectionStack;
    std::vector<PDFAppOcrSectionSlot> m_sections;
    std::map<PDFAppOcrSectionSlot, QPointer<QWidget>> m_sectionWidgets;
    QPointer<QTimer> m_progressTimer;   ///< A child
    QPointer<QDialog> m_correctionsDialog;  ///< Frame 47, parented to the window, owned by the panel (setOwner)
    int m_lastFinishedPages = -1;       ///< The polled progress, which was told to the workspace
    bool m_isApplySummaryShown = false;
    bool m_isCardActionQueued = false;  ///< onCardActionQueued is posted (stage O4)
    QString m_cardActionId;             ///< The id of the card whose control was clicked
};

}   // namespace pdf

#endif // PDFAPPOCRPANEL_H
