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

#ifndef PDFAPPOCRRESULTCARD_H
#define PDFAPPOCRRESULTCARD_H

#include "pdfaccenthue.h"
#include "pdfappglobal.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentrows.h"
#include "pdffluentwidgets.h"
#include "pdfocrapplyplan.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrrun.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QWidget>

#include <vector>

namespace pdf
{

/// The mark at the end of a row of a result card (navrh.md 1.5: ✓ ⓘ ⚠ error)
enum class PDFAppOcrResultMark
{
    None,
    Done,
    Info,
    Warning,
    Error
};

/// A row of a result card: the tile, the text, the sub-lines, the mark and an optional link
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrResultRow
{
    QString name;               ///< The object name of the row (tests, accessibility)
    QString iconName;
    QString text;
    QStringList subLines;
    PDFAppOcrResultMark mark = PDFAppOcrResultMark::None;
    QString linkText;           ///< "Select only the 2 failed pages"; empty = none

    bool operator==(const PDFAppOcrResultRow&) const = default;
};

/// What the card slot of the Settings tab shows: plain values of a pure function (PDFAppOcrCardTexts)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCardContent
{
    enum class Kind
    {
        None,       ///< No card
        Progress,   ///< The progress card of a run or of a write (frames 48, 50, 52, 86)
        Callout,    ///< A notice (frames 5, 43, 44, 46, 49)
        Result      ///< The card of rows (frames 53, 54, 55, 57, the apply card of 87 - 93)
    };

    Kind kind = Kind::None;
    QString id;                 ///< What the content is ("progress", "result", "noLanguage", ...): another id is another card
    QString title;
    QString text;               ///< Progress: the step; Callout: the body
    QString note;               ///< Progress: the line under the step
    int percentage = 0;         ///< Progress: 0 - 100
    PDFAccentHue hue = PDFAccentHue::Amber;     ///< Callout
    QString iconName;           ///< Callout
    std::vector<PDFAppOcrResultRow> rows;       ///< Result
    QString footer;             ///< Result: "You can apply now; reviewing only improves the search."
    int reviewWords = 0;        ///< "Review N Words" (0 = no button; feature ReviewTab)
    bool hasManageButton = false;   ///< "Manage OCR Languages…" (feature LanguageManager)
    bool hasCloseButton = false;    ///< "Close" of a failed run

    /// Callout (stage O4): the control of the callout - "Preview…" of frame 35 (a button with its icon), "Show on the
    /// page" of frame 45 (a link: isActionLink); empty = none. Its click is PDFAppOcrResultCard::actionRequested.
    QString actionText;
    QString actionIconName;
    bool isActionLink = false;
    QString actionToolTip;          ///< The reason of a disabled control (empty = enabled)

    bool operator==(const PDFAppOcrCardContent&) const = default;
};

/// The facts of a finished run, as the card shows them: the report of the run and what the state
/// says about its pages (filled by PDFAppOcrCardTexts::createRunFacts)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRunFacts
{
    PDFOCRRunReport report;
    int wordCount = 0;
    int reviewWordCount = 0;                    ///< The words to review of the pages of the review (the cursor's rule; PDFAppOcrPanelPart fills it)
    int recognizedPages = 0;                    ///< Pages of the run with a result (Done or NoText)
    std::vector<PDFInteger> noTextPages;
    std::vector<PDFInteger> skippedPages;       ///< Pages the plan of the run skipped
    std::vector<PDFInteger> failedPages;
    QStringList failedTexts;                    ///< "Page 8: out of memory" (at most PDFAppOcrCardTexts::FAILED_LINES)
    std::vector<PDFInteger> notRecognizedPages; ///< Pages of the run without a result (a stopped run)
    bool isRepeated = false;                    ///< The run went over pages that had results
};

/// THE TEXTS OF THE CARD SLOT: pure functions from the facts to the content of a card (the texts of
/// frames 5, 43, 44, 46, 48, 49, 50, 52 - 55, 57, 86 - 90). No widget, no state.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCardTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrCardTexts)

public:
    PDFAppOcrCardTexts() = delete;

    static constexpr int FAILED_LINES = 5;      ///< Lines of failed pages in a card, then "…"
    static constexpr int PAGE_LIST_PARTS = 6;   ///< Parts of a list of pages ("7, 9")

    /// "16 s", "1 min 22 s", "2 h 5 min"
    static QString formatDuration(qint64 milliseconds);

    /// "7, 9", "4–6" (PDFAppLocale::formatPageNumbers)
    static QString formatPages(const std::vector<PDFInteger>& pages);

    /// "1 word", "13,624 words"
    static QString getWordCountText(int words);

    static PDFAppOcrCardContent createProgress(PDFOCRPhase phase, const PDFOCRRunProgress& progress);
    static PDFAppOcrCardContent createApplying(int finishedPages, int totalPages);
    static PDFAppOcrCardContent createResult(const PDFAppOcrRunFacts& facts);
    static PDFAppOcrCardContent createFailure(const PDFOCRRunReport& report);
    static PDFAppOcrCardContent createNoLanguage();

    /// Frame 114: a document certified without permitted changes - the result can only be exported,
    /// "Apply to PDF" stays unavailable (PDFOCRRunPlan::isExportOnly)
    static PDFAppOcrCardContent createExportOnly();

    /// Frame 115: the text of the callout "Export only" after the run of an export-only plan
    static QString getExportOnlyResultText();

    /// Frame 115: the callout "Export only" in the card slot after the run (the result card is not shown;
    /// "Apply to PDF" is disabled)
    static PDFAppOcrCardContent createExportOnlyResult();

    /// Frame 46: "Quality models are not installed"; \p languages are "Czech (ces)"
    static PDFAppOcrCardContent createMissingModels(PDFOCRModelProfile profile, const QStringList& languages);

    /// Frame 43: the loaded profile, whose models are not installed
    static PDFAppOcrCardContent createProfileMissingModels(const QString& profileName, PDFOCRModelProfile profile, const QStringList& languages);

    /// Frame 44: the profile of another engine was not loaded
    static PDFAppOcrCardContent createProfileOtherEngine(const QString& profileName);

    /// The card "What will be written" of the apply frames (87 - 90) from the forecast of the write
    static PDFAppOcrCardContent createApplySummary(const PDFOCRApplyForecast& forecast, int notReviewedWords);

    /// Frame 35 (stage O4): the lossy compression waits for its confirmation - the callout with "Preview…";
    /// \p previewRefusal is the reason "Preview…" cannot be opened now (empty = it can)
    static PDFAppOcrCardContent createCompressionNotConfirmed(const QString& previewRefusal);

    /// Frame 45 (stage O4): the regions of the page overlap and have different own settings - the callout with the
    /// link "Show on the page"
    static PDFAppOcrCardContent createRegionConflict(PDFInteger pageIndex, const QString& firstName, const QString& secondName);

    /// The name of the models of a profile in a text ("Quality")
    static QString getModelsName(PDFOCRModelProfile profile);

    /// "PDF4QT does not fall back to the Fast models."; another sentence when the Fast models are the missing ones
    static QString getNoOtherModelsText(PDFOCRModelProfile profile);

    /// The facts of the run that ended with \p report from the state (bounded by the pages of the
    /// state; the statistics of the words are linear in the words of the pages of the run)
    static PDFAppOcrRunFacts createRunFacts(const PDFOCRDocumentState* state, const PDFOCRRunReport& report, const std::vector<PDFInteger>& runPages,
                                            const std::vector<PDFInteger>& skippedPages, bool isRepeated);

    /// The same; a page of \p restoredPages (PDFOCRRunData::restoredPages: the run never reached it, its
    /// old state came back) is not recognized yet by this run, whatever its record says (R10c-6)
    static PDFAppOcrRunFacts createRunFacts(const PDFOCRDocumentState* state, const PDFOCRRunReport& report, const std::vector<PDFInteger>& runPages,
                                            const std::vector<PDFInteger>& skippedPages, bool isRepeated, const std::vector<PDFInteger>& restoredPages);
};

/// THE CARD OF THE CARD SLOT (PDFAppOcrPanelPart::setCard): it draws a PDFAppOcrCardContent - the
/// progress card of the shell (PDFAppToolProgressCard), a callout (PDFAppToolCallout) with its
/// buttons, or the result card: the title, the rows (PDFTileRow of the kind Result with the mark at
/// its end, the sub-lines as the description, the link), the footer and full-width Secondary
/// buttons. setContent of the same kind and id updates the texts in place (the progress polled by
/// the panel); the panel replaces the card for another id.
///
/// "Review N Words" is hidden by the feature ReviewTab (stage O3), "Manage OCR Languages…" by the
/// feature LanguageManager (stage O5) and while the runtime has no language manager. The pages a
/// stopped run did not recognize have no button in the card (owner 2026-12-18, frames 53, 54): the
/// row button under it recognizes them ("Recognize Remaining N Pages", getRemainingText).
///
/// Signals (each emitted last, from a click of a child; the receiver may replace the card - it is
/// retired from the event loop by setCard): failedPagesRequested, reviewRequested,
/// manageLanguagesRequested, closeRequested.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrResultCard : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int GAP = 8;

    explicit PDFAppOcrResultCard(const PDFAppOcrCardContent& content, bool hasLanguageManager, QWidget* parent);
    virtual ~PDFAppOcrResultCard() override;

    const PDFAppOcrCardContent& getContent() const { return m_content; }

    /// Updates the texts; only for the same kind and id (another content is another card)
    bool setContent(const PDFAppOcrCardContent& content);

    PDFAppToolProgressCard* getProgressCard() const { return m_progress; }
    PDFAppToolCallout* getCallout() const { return m_callout; }
    PDFLabel* getTitleLabel() const { return m_title; }
    PDFLabel* getFooterLabel() const { return m_footer; }
    std::vector<PDFTileRow*> getRows() const;
    QPushButton* getReviewButton() const { return m_reviewButton; }
    QPushButton* getManageButton() const { return m_manageButton; }
    QPushButton* getCloseButton() const { return m_closeButton; }

    /// The control of a callout (PDFAppOcrCardContent::actionText; a QPushButton or a PDFTextLink; nullptr = none)
    QAbstractButton* getActionButton() const { return m_actionButton; }

    /// The text of the buttons of the frames (getRemainingText: the row button under the card)
    static QString getRemainingText(int pages);
    static QString getReviewText(int words);

Q_SIGNALS:
    void failedPagesRequested();
    void reviewRequested();
    void manageLanguagesRequested();
    void closeRequested();

    /// The control of a callout was clicked (stage O4: "Preview…", "Show on the page")
    void actionRequested();

private:
    void onActionClicked();
    void createProgress();
    void createCallout(bool hasLanguageManager);
    void createResult();
    void updateTexts();
    QPushButton* addButton(QLayout* layout, const QString& objectName, const QString& iconName, QWidget* parent);

    void onLinkClicked();
    void onReviewClicked();
    void onManageClicked();
    void onCloseClicked();

    PDFAppOcrCardContent m_content;
    QPointer<PDFAppToolProgressCard> m_progress;
    QPointer<PDFAppToolCallout> m_callout;
    QPointer<QWidget> m_resultCard;
    QPointer<PDFLabel> m_title;
    QPointer<PDFLabel> m_footer;
    std::vector<QPointer<PDFTileRow>> m_rows;
    QPointer<QPushButton> m_reviewButton;
    QPointer<QPushButton> m_manageButton;
    QPointer<QPushButton> m_closeButton;
    QPointer<QAbstractButton> m_actionButton;
};

}   // namespace pdf

#endif // PDFAPPOCRRESULTCARD_H
