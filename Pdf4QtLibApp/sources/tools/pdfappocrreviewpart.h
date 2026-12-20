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

#ifndef PDFAPPOCRREVIEWPART_H
#define PDFAPPOCRREVIEWPART_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrreviewcursor.h"

#include <QCoreApplication>
#include <QModelIndex>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QWidget>

#include <optional>
#include <set>
#include <vector>

class QDialog;
class QKeyEvent;
class QMenu;

namespace pdf
{

class PDFAppOcrCanvasPart;
class PDFAppOcrChoiceBox;
class PDFAppOcrReviewDelegate;
class PDFAppOcrWordSnippetView;
class PDFOCRCanvasSnippets;
class PDFAppOcrReviewField;
class PDFAppOcrReviewModel;
class PDFAppOcrWorkspace;
class PDFAppToolCallout;
class PDFLabel;
class PDFTreeView;

/// The regions to recognize of a page result that got no block (stage O4, frame 62): plain data of one page
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionsWithoutText
{
    int regions = 0;            ///< The regions to recognize of the page
    int withoutText = 0;        ///< Those of them no block names (PDFOCRBlock::regionId)
    QStringList names;          ///< Their names in the order of the regions (at most MAXIMUM_NAMES, bounded each)

    static constexpr int MAXIMUM_NAMES = 3;
};

/// THE TAB REVIEW OF THE RIGHT PANEL (stage O3, package TREE; frames convert-ocr-review 59, -review-keyboard 60,
/// -review-filter 61, -review-regions 62 (its regions: stage O4 - the row of the regions without text under
/// the numbers of the page, their names in Statistics, getRegionStatusText), -review-word 63, -review-corrected 64,
/// -review-more 69 and -review-context 74 on the panel side, -review-delete-line 76, -review-complete 82). A part
/// of the page of the tab (PDFAppOcrToolParts::reviewPage), made again with the panel (attachPanel). It owns no
/// word: everything goes through the shared cursor of the review (PDFAppOcrWorkspace::getReviewCursor).
///
/// Top to bottom: the title of the tab ("128 to review · 0 done", the counts of the cursor); "Show" with the
/// eight filters of the cursor and their counts (frame 61); the tree (PDFAppOcrReviewModel, lazy) with the text
/// of an empty tree; the numbers of the current page ("196 words · 9 below threshold 80 · …"); "Selected word":
/// the fields Text and Line, the line of the word ("61/100 · not in dictionary · To review"), a notice (a refusal,
/// a typed text that was not saved) and "Details" (Original, Confidence, State, Language, Geometry; frame 63); the
/// buttons "Confirm and Next", "Previous", "Skip", "Not Text", "More" (each disabled with the reason of
/// PDFOCRReviewCursor::getCommandGuard as its tooltip and accessible description).
///
/// THE CURRENT WORD: the cursor's word is the current row of the tree (its page expanded when the cursor moves
/// there); the choice of a row reaches the cursor from the event loop (PDFAppItemViewSignalRelay). The tree is
/// updated only in the slot of reviewChanged (and of filterChanged, another kind of rows).
///
/// THE KEYBOARD (frame 60): Enter - Confirm and Next with the text of the field Text (a changed text is saved as
/// Corrected; in the field Line: the line is saved, an emptied line asks frame 76), Shift+Enter - Previous,
/// Ctrl+Right - Skip, Ctrl+Delete - Not Text, Alt+M - More, F2 - the field Text, Esc in a field - its text back
/// and the tree. After a command of the panel the field Text has the focus with the whole word selected.
///
/// THE RULE OF A TYPED TEXT: the fields write only on Enter or a button - never on a loss of the focus. When the
/// word of the fields changes (from the canvas, Find, the tree, Skip, Previous, a change of the state) while a
/// field holds a text the user changed and did not confirm, the fields show the new word and the notice says
/// which text was not saved (and the host shows it as a transient message) - a typed text is never lost
/// silently. Esc takes a typed text back on purpose (no notice).
///
/// REVIEW COMPLETE (frame 82): while PDFOCRReviewCursor::isReviewComplete, the green callout in the review slot
/// (PDFAppOcrContributions::getReviewSlot), owned by the part (setOwner).
///
/// The delete of a line asks (frame 76) by a dialog parented to the window and owned by the part (setOwner),
/// shown without a nested event loop; its answer comes into a member slot and checks the guard again.
///
/// The workspace, its state and its cursor are outside of the subtree: held by QPointer and connected by
/// PDFDeferredDeletion::connect. Emits nothing of its own. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewPart : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// \p canvas is the canvas of the tool (its images give the image of the current word; nullptr = no image)
    explicit PDFAppOcrReviewPart(PDFAppOcrWorkspace* workspace, QWidget* parent, PDFAppOcrCanvasPart* canvas = nullptr);
    virtual ~PDFAppOcrReviewPart() override;

    static constexpr int TREE_HEIGHT = 280;
    static constexpr int SHOW_LIST_WIDTH = 280;
    static constexpr int CONFIDENCE_WIDTH = 76;
    static constexpr int STATE_WIDTH = 84;

    /// The object name of the part in the page of the tab
    static constexpr const char* PART_NAME = "ocrReviewPart";

    /// Registers the part (the tool contribution of the page Review) and the items of "More" of the review.
    /// THE LINE WIRE ADDS to PDFAppToolGUIOcrRegistration::registerParts. It does not set the feature ReviewTab.
    static void registerPart();

    /// Creates the part in the page of the tab Review of the parts (nothing without a page or a workspace, or when
    /// the page has one already); \returns the part
    static PDFAppOcrReviewPart* createPart(const PDFAppOcrToolParts& parts);

    // ------------------------------------------------------------------ the controls (tests)

    // The getters of the controls of a type only declared here are in the .cpp (it includes their headers)
    PDFAppOcrReviewModel* getModel() const { return m_model; }
    PDFTreeView* getTree() const;
    PDFAppOcrChoiceBox* getShowList() const;
    PDFLabel* getTitleLabel() const;
    PDFLabel* getEmptyLabel() const;
    PDFLabel* getStatsLabel() const;
    PDFAppOcrReviewField* getTextField() const;
    PDFAppOcrReviewField* getLineField() const;
    PDFLabel* getInfoLabel() const;
    PDFLabel* getNoticeLabel() const;
    QToolButton* getDetailsButton() const { return m_detailsButton.data(); }
    QWidget* getDetails() const { return m_details.data(); }
    QPushButton* getConfirmButton() const { return m_confirmButton.data(); }
    QPushButton* getPreviousButton() const { return m_previousButton.data(); }
    QPushButton* getSkipButton() const { return m_skipButton.data(); }
    QPushButton* getNotTextButton() const { return m_notTextButton.data(); }
    QPushButton* getMoreButton() const { return m_moreButton.data(); }
    QDialog* getDeleteLineQuestion() const;
    PDFAppToolCallout* getCompleteCard() const;

    /// The section "Statistics" of the page the canvas shows (frame 74, stage O3 B4): its button, its body and the
    /// value of a row ("Mean confidence", "Added by hand", "Lines and blocks", "Regions without text")
    QToolButton* getStatisticsButton() const { return m_statisticsButton.data(); }
    QWidget* getStatistics() const { return m_statistics.data(); }
    QString getStatisticsText(const QString& key) const;

    /// The image of the current word in its line (frames 59, 63, 64; stage O3 B3): the widget of the card
    PDFAppOcrWordSnippetView* getSnippetView() const;

    /// The value of a row of Details ("Original", "Confidence", "State", "Language", "Geometry")
    QString getDetailText(const QString& key) const;

    // ------------------------------------------------------------------ the actions

    /// A command of a word of the panel (the buttons, the keys): through the cursor; ConfirmAndNext with the text
    /// of the field Text; a refusal is shown. \returns the outcome
    PDFOCRPartOutcome executeCommand(PDFOCRReviewCommand command);

    /// Saves the text of the field Line (Enter in it): an emptied field asks frame 76
    PDFOCRPartOutcome commitLine();

    /// Opens "More" for the current word at the button More (Alt+M); \returns the menu
    QMenu* openMore();

    /// The field Text with the focus and the whole word selected
    void focusTextField();

    // ------------------------------------------------------------------ the texts

    /// "128 to review · 0 done" (frame 59)
    static QString getTitleText(const PDFOCRReviewCounts& counts);

    /// "196 words · 9 below threshold 80 · unknown confidence 1 · not in dictionary 2 · to review 11" (frame 59;
    /// an item with zero is left out except the words and to review)
    static QString getStatsText(const PDFOCRReviewCounts& counts, double threshold);

    /// "61/100 · not in dictionary · To review", "61/100 · corrected by hand · Corrected", "Unknown confidence ·
    /// To review" (frames 59, 64, 67, 68, 82, 110)
    static QString getInfoText(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria);

    /// The state of a word in the line and in Details: "To review", "Corrected" ("Corrected – not confirmed yet"
    /// in Details, frame 64), "Confirmed", "Not text", "Not reviewed"
    static QString getStateText(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria, bool isDetail);

    /// "61/100 · a score of the engine, not a probability" (frame 63)
    static QString getConfidenceDetailText(const PDFOCRConfidence& confidence);

    /// "English (eng) · Tesseract 5.5.2" (frame 63)
    static QString getLanguageText(const QString& language, const PDFOCRProvenance& provenance);

    /// "Block 3, line 1 · from the engine" (frame 63)
    static QString getGeometryText(int blockNumber, int lineNumber, PDFOCRGeometryOrigin origin);

    /// The tooltips of the buttons (frame 60) and of a disabled one: "Skip (Ctrl+Right) – not available: …"
    static QString getButtonText(PDFOCRReviewCommand command);
    static QString getButtonToolTip(PDFOCRReviewCommand command);

    /// The notice of a typed text that was not saved (see the class)
    static QString getNotSavedText(const QString& typedText, const QString& wordText);
    static QString getLineNotSavedText(const QString& typedText);

    /// The texts of the list "Show" (frame 61)
    static QString getFilterText(PDFOCRReviewFilter filter);
    static QString getFilterIconName(PDFOCRReviewFilter filter);

    /// The callout of frame 82
    static QString getCompleteTitle();
    static QString getCompleteText();

    /// The rows of the section "Statistics" (frame 74): "91/100 (word scores)", "0 words", "21 lines in 10 blocks",
    /// "None"; the hint under them
    static QString getMeanConfidenceText(const std::optional<double>& meanScore);
    static QString getAddedByHandText(qint64 count);
    static QString getLinesAndBlocksText(qint64 lines, qint64 blocks);
    static QString getRegionsWithoutTextText(qint64 regionsWithoutText, qint64 regions);
    static QString getStatisticsHint();

    /// Stage O4 (frame 62): the regions without text of a page (linear in its regions and blocks), the row of
    /// Statistics with the names ("1 of 2 (Stamp)"), the warning row under the numbers ("Regions without text: 1 of 2
    /// (Stamp)", empty without such a region) and the status ("Page 8: the region “Stamp” has no recognized text")
    static PDFAppOcrRegionsWithoutText getRegionsWithoutText(const PDFOCRPageResult& result);
    static QString getRegionsWithoutTextText(const PDFAppOcrRegionsWithoutText& regions);
    static QString getRegionWarningText(const PDFAppOcrRegionsWithoutText& regions);
    static QString getRegionStatusText(PDFInteger pageIndex, const PDFAppOcrRegionsWithoutText& regions);

    /// The status of the tab Review for the page the canvas shows (frame 62); empty without a region without text
    QString getRegionStatusText() const;

    /// The warning row of frame 62 (hidden without a region without text)
    QWidget* getRegionWarning() const { return m_regionWarning.data(); }
    PDFLabel* getRegionWarningLabel() const;

    /// The reason of a line the field Line cannot edit (longer than PDFOCRValidator::MaximumTextLength)
    static QString getLineTooLongToEditText();

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void createWordCard(QWidget* card);
    void createButtons();

    void onReviewChanged();
    void onFilterChanged();
    void onCurrentWordChanged();
    void onCurrentPageChanged();
    void onGuardChanged();
    void onShowChosen(int value);
    void onTreeCurrentChanged();
    void onTreeCollapsed(const QModelIndex& index);
    void onReleaseQueued();
    void onRowsUpdated();
    void onContextMenuRequested(const QPoint& position);
    void onConfirmClicked();
    void onPreviousClicked();
    void onSkipClicked();
    void onNotTextClicked();
    void onMoreClicked();
    void onDetailsToggled(bool isExpanded);
    void onStatisticsToggled(bool isExpanded);
    void onDeleteLineAnswered(PDFAppDocumentChoice choice);
    void onCommandsRefused(const QString& reason);
    void onModelAboutToBeReset();
    void onModelReset();
    void onCanvasImageReady();
    void onSnippetReady();

    /// The section "Statistics" of frame 74 (B4)
    void createStatistics();
    void updateStatistics();

    /// The image of the current word (B3): one request per current word, answered from the images of the canvas
    void updateSnippet();

    /// Copy or Cut of the tree while the permission refuses it (R11b-1): taken by the part, the reason told
    bool isRefusedCopyKey(QObject* watched, const QKeyEvent* event) const;

    /// The cursor while the workspace lives
    PDFOCRReviewCursor* getCursor() const;

    /// The word of the cursor in its result (nullptr = none)
    const PDFOCRWord* getCurrentWord(const PDFOCRPageResult** result = nullptr) const;

    /// The current row of the tree is the word of the cursor (\p canExpand: its page is expanded for it)
    void selectCurrentWord(bool canExpand);

    void updateTexts();
    void updateShowList();
    void updateWord();
    void updateButtons();
    void updateCompleteCard();
    void updateEmptyText();

    /// Shows a refusal or a note in the card (empty = hides it); \p isError colors it as an error
    void showNotice(const QString& text, bool isError);

    /// Handles a key of the review (see the class); \returns it was handled
    bool handleKey(QObject* watched, const QKeyEvent* event);
    bool isReviewKey(QObject* watched, const QKeyEvent* event) const;

    /// Asks frame 76 for the line of the page
    void askDeleteLine(PDFInteger pageIndex, int lineId);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFOCRReviewCursor> m_cursor;
    PDFAppOcrReviewModel* m_model = nullptr;            ///< A child
    QPointer<PDFLabel> m_title;
    QPointer<PDFAppOcrChoiceBox> m_showList;
    QPointer<PDFTreeView> m_tree;
    QPointer<PDFLabel> m_emptyLabel;
    QPointer<PDFLabel> m_stats;
    QPointer<QWidget> m_regionWarning;                  ///< Frame 62 (stage O4)
    QPointer<PDFLabel> m_regionWarningText;
    QPointer<PDFAppOcrReviewField> m_textField;
    QPointer<PDFAppOcrReviewField> m_lineField;
    QPointer<PDFLabel> m_info;
    QPointer<PDFLabel> m_notice;
    QPointer<QToolButton> m_detailsButton;
    QPointer<QWidget> m_details;
    QPointer<PDFLabel> m_detailOriginal;
    QPointer<PDFLabel> m_detailConfidence;
    QPointer<PDFLabel> m_detailState;
    QPointer<PDFLabel> m_detailLanguage;
    QPointer<PDFLabel> m_detailGeometry;
    QPointer<QPushButton> m_confirmButton;
    QPointer<QPushButton> m_previousButton;
    QPointer<QPushButton> m_skipButton;
    QPointer<QPushButton> m_notTextButton;
    QPointer<QPushButton> m_moreButton;
    QPointer<QToolButton> m_statisticsButton;
    QPointer<QWidget> m_statistics;
    QPointer<PDFLabel> m_statisticsMean;
    QPointer<PDFLabel> m_statisticsAdded;
    QPointer<PDFLabel> m_statisticsLines;
    QPointer<PDFLabel> m_statisticsRegions;
    QPointer<PDFAppOcrWordSnippetView> m_snippetView;
    PDFOCRCanvasSnippets* m_snippets = nullptr;         ///< A child: the image of the current word (B3)
    QPointer<PDFAppOcrCanvasPart> m_canvas;             ///< The canvas of the tool (outside of the subtree), the source of the images
    std::vector<PDFInteger> m_expandedBeforeReset;      ///< The expanded pages at a reset of the model (bounded by the loaded pages)
    bool m_isAfterReset = false;
    QPointer<PDFAppToolCallout> m_completeCard;         ///< In the review slot, owned by the part (setOwner)
    QPointer<QDialog> m_deleteQuestion;                 ///< Parented to the window, owned by the part (setOwner)
    PDFOCRReviewWord m_deleteLine;                      ///< The page and the line (wordId = the line) of the question
    PDFOCRReviewWord m_fieldWord;                       ///< The word the fields show
    QString m_fieldWordText;                            ///< Its text when the fields were filled
    QString m_fieldLineText;                            ///< The text of its line when the fields were filled
    std::set<PDFInteger> m_pendingReleases;             ///< Collapsed pages whose rows go (bounded by the groups)
    bool m_isReleaseQueued = false;
    bool m_isConsumingText = false;                     ///< ConfirmAndNext saves the typed text: no notice
    bool m_isFocusAfterMove = false;                    ///< A command of the panel: the field Text takes the focus
};

/// The tool contribution of the part: fills the page Review of every open tool (attach) and of every panel built
/// again (attachPanel)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewContribution : public PDFAppOcrToolContribution
{
public:
    virtual void attach(const PDFAppOcrToolParts& parts) const override;
    virtual void attachPanel(const PDFAppOcrToolParts& parts) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRREVIEWPART_H
