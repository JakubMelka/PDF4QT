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

#include "pdfappocrresultcard.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocroutputsection.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentrows.h"
#include "pdffluentwidgets.h"
#include "pdfthemeiconengine.h"

#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

namespace pdf
{

/// Helpers of the card slot
class PDFAppOcrResultCardHelper
{
public:
    PDFAppOcrResultCardHelper() = delete;

    /// The icon and the color of a mark
    static std::pair<QString, PDFThemeColors::Color> getMarkIcon(PDFAppOcrResultMark mark)
    {
        switch (mark)
        {
            case PDFAppOcrResultMark::Done:
                return { QStringLiteral("check"), PDFThemeColors::AccentGreenIcon };
            case PDFAppOcrResultMark::Info:
                return { QStringLiteral("info"), PDFThemeColors::IconMuted };
            case PDFAppOcrResultMark::Warning:
                return { QStringLiteral("alert-triangle"), PDFThemeColors::AccentAmberIcon };
            case PDFAppOcrResultMark::Error:
                return { QStringLiteral("alert-circle"), PDFThemeColors::AccentRedIcon };
            case PDFAppOcrResultMark::None:
                break;
        }
        return { QString(), PDFThemeColors::IconMuted };
    }

    static void applyRow(PDFTileRow* row, const PDFAppOcrResultRow& content)
    {
        row->setObjectName(content.name);
        row->setTitle(content.text);
        row->setDescription(content.subLines.join(QLatin1Char('\n')));
        row->setIconName(content.iconName);
        const std::pair<QString, PDFThemeColors::Color> mark = getMarkIcon(content.mark);
        row->setEndIcon(mark.first, mark.second);
        row->setLinkText(content.linkText);
    }

    /// The text of the languages of a notice: "Czech (ces) and English (eng)", more joined by commas
    static QString joinLanguages(const QStringList& languages)
    {
        if (languages.size() <= 1)
        {
            return languages.value(0);
        }
        return PDFAppOcrCardTexts::tr("%1 and %2").arg(languages.mid(0, languages.size() - 1).join(QStringLiteral(", ")), languages.back());
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrCardTexts
// -------------------------------------------------------------------------

QString PDFAppOcrCardTexts::formatDuration(qint64 milliseconds)
{
    const qint64 seconds = qMax<qint64>(0, (milliseconds + 500) / 1000);
    if (seconds < 60)
    {
        return tr("%1 s").arg(PDFAppLocale::formatNumber(seconds));
    }
    if (seconds < 3600)
    {
        return tr("%1 min %2 s").arg(PDFAppLocale::formatNumber(seconds / 60), PDFAppLocale::formatNumber(seconds % 60));
    }
    return tr("%1 h %2 min").arg(PDFAppLocale::formatNumber(seconds / 3600), PDFAppLocale::formatNumber((seconds % 3600) / 60));
}

QString PDFAppOcrCardTexts::formatPages(const std::vector<PDFInteger>& pages)
{
    return PDFAppLocale::formatPageNumbers(pages, PAGE_LIST_PARTS);
}

QString PDFAppOcrCardTexts::getWordCountText(int words)
{
    return words == 1 ? tr("1 word") : tr("%Ln words", nullptr, words);
}

QString PDFAppOcrCardTexts::getModelsName(PDFOCRModelProfile profile)
{
    switch (profile)
    {
        case PDFOCRModelProfile::Fast:
            return tr("Fast");
        case PDFOCRModelProfile::Standard:
            return tr("Standard");
        case PDFOCRModelProfile::Best:
            return tr("Quality");
    }
    return QString();
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createProgress(PDFOCRPhase phase, const PDFOCRRunProgress& progress)
{
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Progress;
    content.id = QStringLiteral("progress");

    const int total = qMax(0, progress.totalPages);
    const int finished = qBound(0, progress.finishedPages, total);
    content.percentage = total > 0 ? int((qint64(finished) * 100) / total) : 0;

    switch (phase)
    {
        case PDFOCRPhase::Preparing:
            // Frame convert-ocr-preparing
            content.title = tr("Preparing the recognition");
            content.text = tr("Language models · checking the pages… · nothing is recognized yet");
            break;

        case PDFOCRPhase::Stopping:
        {
            // Frame convert-ocr-stopping: the pages in work are finished
            std::vector<PDFInteger> pages;
            for (const std::pair<PDFInteger, int>& page : progress.activePages)
            {
                pages.push_back(page.first);
            }
            std::sort(pages.begin(), pages.end());
            if (pages.empty())
            {
                content.title = tr("Stopping");
                content.text = tr("No new page is started");
            }
            else
            {
                content.title = pages.size() == 1 ? tr("Stopping – 1 page is being finished") : tr("Stopping – %Ln pages are being finished", nullptr, int(pages.size()));
                content.text = (pages.size() == 1 ? tr("Page %1 is being finished, no new page is started") : tr("Pages %1 are being finished, no new page is started")).arg(formatPages(pages));
            }
            content.note = tr("Finished pages are kept.");
            break;
        }

        default:
        {
            // Frame convert-ocr-running
            content.title = total == 1 ? tr("Recognizing 1 page") : tr("Recognizing %Ln pages", nullptr, total);
            content.text = (total == 1 ? tr("%1 of 1 page") : tr("%1 of %Ln pages", nullptr, total)).arg(PDFAppLocale::formatNumber(finished));
            if (progress.remainingMilliseconds >= 0)
            {
                content.text = tr("%1 · about %2 left").arg(content.text, formatDuration(progress.remainingMilliseconds));
            }
            content.note = tr("Finished pages are kept if you stop.");
            break;
        }
    }
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createApplying(int finishedPages, int totalPages)
{
    // Frame convert-ocr-applying
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Progress;
    content.id = QStringLiteral("applying");
    const int total = qMax(0, totalPages);
    const int finished = qBound(0, finishedPages, total);
    content.title = tr("Applying to PDF");
    content.percentage = total > 0 ? int((qint64(finished) * 100) / total) : 0;

    // The page being written, as the status and Stop show it (one rule)
    content.text = total > 0 ? tr("Writing the text layer… page %1 of %2").arg(PDFAppLocale::formatNumber(PDFAppOcrWorkspace::getShownWritePage(finished, total)), PDFAppLocale::formatNumber(total))
                             : tr("Writing the text layer…");
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createResult(const PDFAppOcrRunFacts& facts)
{
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Result;
    content.id = QStringLiteral("result");

    const PDFOCRJobSummary& summary = facts.report.summary;
    const bool isStopped = facts.report.outcome.status == PDFOCRPartStatus::Canceled || summary.canceled;
    const int notRecognized = int(facts.notRecognizedPages.size());

    if (isStopped && facts.isRepeated && facts.report.keptResults > 0)
    {
        // Frame convert-ocr-stopped-again
        content.title = tr("Stopped after %1").arg(formatDuration(summary.elapsedMilliseconds));
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultRecognized"), QStringLiteral("type"),
                                                   facts.recognizedPages == 1 ? tr("1 page recognized again") : tr("%Ln pages recognized again", nullptr, facts.recognizedPages), {}, PDFAppOcrResultMark::Done, QString() });
        QStringList subLines;
        if (notRecognized > 0)
        {
            subLines << (notRecognized == 1 ? tr("1 page not recognized again yet") : tr("%Ln pages not recognized again yet", nullptr, notRecognized));
        }
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultKept"), QStringLiteral("pages"),
                                                   facts.report.keptResults == 1 ? tr("The previous result of 1 page was kept") : tr("Previous results of %Ln pages were kept", nullptr, facts.report.keptResults), subLines, PDFAppOcrResultMark::Info, QString() });
    }
    else if (isStopped)
    {
        // Frame convert-ocr-stopped
        content.title = tr("Stopped after %1").arg(formatDuration(summary.elapsedMilliseconds));
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultWords"), QStringLiteral("type"),
                                                   tr("%1 on %2").arg(getWordCountText(facts.wordCount), facts.recognizedPages == 1 ? tr("1 page") : tr("%Ln pages", nullptr, facts.recognizedPages)), {}, PDFAppOcrResultMark::Done, QString() });
    }
    else
    {
        // Frames convert-ocr-done, -done-errors
        const int donePages = qMax(0, summary.donePages);
        content.title = (summary.totalPages == 1 ? tr("%1 of 1 page recognized") : tr("%1 of %Ln pages recognized", nullptr, summary.totalPages)).arg(PDFAppLocale::formatNumber(donePages));
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultWords"), QStringLiteral("type"), getWordCountText(facts.wordCount), {}, PDFAppOcrResultMark::Done, QString() });
    }

    if (facts.reviewWordCount > 0)
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultReview"), QStringLiteral("ocr-review"),
                                                   facts.reviewWordCount == 1 ? tr("1 word to review") : tr("%Ln words to review", nullptr, facts.reviewWordCount), {}, PDFAppOcrResultMark::Info, QString() });
    }
    if (!facts.noTextPages.empty() && !(isStopped && facts.isRepeated && facts.report.keptResults > 0))
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultNoText"), QStringLiteral("file"),
                                                   (facts.noTextPages.size() == 1 ? tr("1 page without text (%1)") : tr("%Ln pages without text (%1)", nullptr, int(facts.noTextPages.size()))).arg(formatPages(facts.noTextPages)), {}, PDFAppOcrResultMark::Info, QString() });
    }
    if (!facts.skippedPages.empty() && !(isStopped && facts.isRepeated && facts.report.keptResults > 0))
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultSkipped"), QStringLiteral("skip"),
                                                   (facts.skippedPages.size() == 1 ? tr("1 page skipped (%1)") : tr("%Ln pages skipped (%1)", nullptr, int(facts.skippedPages.size()))).arg(formatPages(facts.skippedPages)), {}, PDFAppOcrResultMark::Info, QString() });
    }
    if (isStopped && notRecognized > 0 && !(facts.isRepeated && facts.report.keptResults > 0))
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultNotRecognized"), QStringLiteral("clock"),
                                                   notRecognized == 1 ? tr("1 page not recognized yet") : tr("%Ln pages not recognized yet", nullptr, notRecognized), {}, PDFAppOcrResultMark::Info, QString() });
    }
    if (!facts.failedPages.empty())
    {
        // Frame convert-ocr-done-errors: the lines of the failed pages and the link
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrResultFailed"), QStringLiteral("alert-circle"),
                                                   facts.failedPages.size() == 1 ? tr("1 page failed") : tr("%Ln pages failed", nullptr, int(facts.failedPages.size())), facts.failedTexts, PDFAppOcrResultMark::Error,
                                                   facts.failedPages.size() == 1 ? tr("Select only the failed page") : tr("Select only the %Ln failed pages", nullptr, int(facts.failedPages.size())) });
    }

    if (!isStopped && facts.wordCount > 0)
    {
        content.footer = tr("You can apply now; reviewing only improves the search.");
    }

    // Owner 2026-12-18 (frames 53, 54): the pages not recognized yet are recognized by the row button under the card
    // ("Recognize Remaining N Pages", PDFAppOcrPanelPart::getAgainButton), the card has no button of its own for them
    content.reviewWords = facts.reviewWordCount;
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createFailure(const PDFOCRRunReport& report)
{
    // Frame convert-ocr-run-error (a dialog in the frame; the slot keeps the reason in view)
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("failed");
    content.hue = PDFAccentHue::Red;
    content.iconName = QStringLiteral("alert-circle");
    const PDFOCRError& error = report.summary.criticalError;
    content.title = error.step.isEmpty() ? tr("Recognition failed") : tr("Recognition failed in step “%1”").arg(error.step);
    content.text = !report.outcome.reason.isEmpty() ? report.outcome.reason : error.message;
    content.hasManageButton = true;
    content.hasCloseButton = true;
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createNoLanguage()
{
    // Frame convert-ocr-menus-languages-none
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("noLanguage");
    content.iconName = QStringLiteral("alert-triangle");
    content.title = tr("No language is checked");
    content.text = tr("Check at least one language of the text in the toolbar to start the recognition.");
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createExportOnly()
{
    // Frame convert-ocr-certified-no-changes-setup (114)
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("exportOnly");
    content.iconName = QStringLiteral("alert-triangle");
    content.title = tr("Export only");
    content.text = tr("The document is certified without permitted changes: the recognized text can be reviewed and exported, Apply to PDF stays unavailable.");
    return content;
}

QString PDFAppOcrCardTexts::getExportOnlyResultText()
{
    // Frame convert-ocr-certified-no-changes (115)
    return tr("The document is certified without permitted changes: the recognized text can only be exported.");
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createExportOnlyResult()
{
    // Frame convert-ocr-certified-no-changes (115): the callout of 114 with the text after the run
    PDFAppOcrCardContent content = createExportOnly();
    content.text = getExportOnlyResultText();
    return content;
}

QString PDFAppOcrCardTexts::getNoOtherModelsText(PDFOCRModelProfile profile)
{
    // The missing models can be the Fast ones themselves (review of the manual, D4-1)
    return profile == PDFOCRModelProfile::Fast ? tr("PDF4QT does not use models of another quality instead.")
                                               : tr("PDF4QT does not fall back to the %1 models.").arg(getModelsName(PDFOCRModelProfile::Fast));
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createMissingModels(PDFOCRModelProfile profile, const QStringList& languages)
{
    // Frame convert-ocr-missing-models: never a download from here
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("missingModels");
    content.iconName = QStringLiteral("alert-triangle");
    content.title = tr("%1 models are not installed").arg(getModelsName(profile));
    content.text = tr("%1. %2").arg(PDFAppOcrResultCardHelper::joinLanguages(languages), getNoOtherModelsText(profile));
    content.hasManageButton = true;
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createProfileMissingModels(const QString& profileName, PDFOCRModelProfile profile, const QStringList& languages)
{
    // Frame convert-ocr-profile-missing-models
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("profileMissingModels");
    content.iconName = QStringLiteral("alert-triangle");
    content.title = tr("Models of the profile %1 are not installed").arg(profileName);
    content.text = tr("%1 · %2. %3").arg(PDFAppOcrResultCardHelper::joinLanguages(languages), getModelsName(profile), getNoOtherModelsText(profile));
    content.hasManageButton = true;
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createProfileOtherEngine(const QString& profileName)
{
    // Frame convert-ocr-profile-other-engine
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("profileOtherEngine");
    content.iconName = QStringLiteral("alert-triangle");
    content.title = tr("The profile “%1” was not loaded").arg(profileName);
    content.text = tr("It was saved for another OCR engine, which is not part of this installation. The current settings stay as they are.");
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createApplySummary(const PDFOCRApplyForecast& forecast, int notReviewedWords)
{
    // The card "What will be written" of the apply frames
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Result;
    content.id = QStringLiteral("applySummary");
    content.title = tr("What will be written");
    if (forecast.pagesToWrite.empty())
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrApplyPages"), QStringLiteral("pages"), tr("No page gets a text layer"), forecast.gates, PDFAppOcrResultMark::Info, QString() });
    }
    else
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrApplyPages"), QStringLiteral("pages"),
                                                   forecast.pagesToWrite.size() == 1 ? tr("1 page gets a text layer") : tr("%Ln pages get a text layer", nullptr, int(forecast.pagesToWrite.size())), {}, PDFAppOcrResultMark::Done, QString() });
    }
    if (!forecast.skippedPages.empty())
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrApplySkipped"), QStringLiteral("skip"),
                                                   forecast.skippedPages.size() == 1 ? tr("1 page stays as it is") : tr("%Ln pages stay as they are", nullptr, int(forecast.skippedPages.size())),
                                                   { formatPages(forecast.skippedPages) }, PDFAppOcrResultMark::Info, QString() });
    }
    if (notReviewedWords > 0)
    {
        content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrApplyNotReviewed"), QStringLiteral("ocr-review"),
                                                   notReviewedWords == 1 ? tr("1 word not reviewed yet") : tr("%Ln words not reviewed yet", nullptr, notReviewedWords),
                                                   { notReviewedWords == 1 ? tr("It is written as recognized") : tr("They are written as recognized") }, PDFAppOcrResultMark::Info, QString() });
    }
    content.rows.push_back(PDFAppOcrResultRow{ QStringLiteral("ocrApplyRedact"), QStringLiteral("info"), tr("Correcting the text does not redact the image"), {}, PDFAppOcrResultMark::Info, QString() });
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createCompressionNotConfirmed(const QString& previewRefusal)
{
    // Frame 35: amber, the title of OUTPUT's block, no body, the button "Preview…" (eye)
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("compressionNotConfirmed");
    content.iconName = QStringLiteral("alert-triangle");
    content.title = PDFAppOcrOutputBlock::getNotConfirmedTitle();
    content.actionText = tr("Preview…");
    content.actionIconName = QStringLiteral("eye");
    content.actionToolTip = previewRefusal;
    return content;
}

PDFAppOcrCardContent PDFAppOcrCardTexts::createRegionConflict(PDFInteger pageIndex, const QString& firstName, const QString& secondName)
{
    // Frame 45: amber, the page and the pair; the rule of the planner is "different own settings" (languages, layout,
    // rotation), so the text names the settings, not only the languages of the frame
    PDFAppOcrCardContent content;
    content.kind = PDFAppOcrCardContent::Kind::Callout;
    content.id = QStringLiteral("regionConflict");
    content.iconName = QStringLiteral("alert-triangle");
    content.title = tr("Page %1: overlapping regions").arg(PDFAppLocale::formatNumber(qint64(pageIndex) + 1));
    content.text = tr("Regions “%1” and “%2” overlap and have different settings. Move or resize one of them, or give both the same settings.").arg(firstName, secondName);
    content.actionText = tr("Show on the page");
    content.isActionLink = true;
    return content;
}

PDFAppOcrRunFacts PDFAppOcrCardTexts::createRunFacts(const PDFOCRDocumentState* state, const PDFOCRRunReport& report, const std::vector<PDFInteger>& runPages,
                                                     const std::vector<PDFInteger>& skippedPages, bool isRepeated)
{
    return createRunFacts(state, report, runPages, skippedPages, isRepeated, std::vector<PDFInteger>());
}

PDFAppOcrRunFacts PDFAppOcrCardTexts::createRunFacts(const PDFOCRDocumentState* state, const PDFOCRRunReport& report, const std::vector<PDFInteger>& runPages,
                                                     const std::vector<PDFInteger>& skippedPages, bool isRepeated, const std::vector<PDFInteger>& restoredPages)
{
    PDFAppOcrRunFacts facts;
    facts.report = report;
    facts.skippedPages = skippedPages;
    facts.isRepeated = isRepeated;
    if (!state)
    {
        return facts;
    }

    // Bounded by the pages of the run (at most the pages of the document)
    const PDFOCRSession* session = state->getSession();
    const std::set<PDFInteger> restored(restoredPages.cbegin(), restoredPages.cend());
    std::vector<PDFInteger> resultPages;
    for (const PDFInteger pageIndex : runPages)
    {
        // A page the run never reached keeps its old record: not recognized by this run
        const PDFOCRPageResult* result = session->getPage(pageIndex);
        const PDFOCRPageState pageState = result && restored.count(pageIndex) == 0 ? result->state : PDFOCRPageState::Pending;
        switch (pageState)
        {
            case PDFOCRPageState::Done:
                ++facts.recognizedPages;
                resultPages.push_back(pageIndex);
                break;

            case PDFOCRPageState::NoText:
                ++facts.recognizedPages;
                facts.noTextPages.push_back(pageIndex);
                break;

            case PDFOCRPageState::Error:
                facts.failedPages.push_back(pageIndex);
                if (facts.failedTexts.size() < FAILED_LINES)
                {
                    facts.failedTexts << tr("Page %1: %2").arg(PDFAppLocale::formatNumber(pageIndex + 1), result->error.message);
                }
                else if (facts.failedTexts.size() == FAILED_LINES)
                {
                    facts.failedTexts << QStringLiteral("…");
                }
                break;

            default:
                facts.notRecognizedPages.push_back(pageIndex);
                break;
        }
    }

    // The words of the pages recognized by the run (linear in their words). The words to review are not counted
    // here: they are the count of the cursor of the review over all its pages (one number with the tab and the
    // chip; PDFOCRReviewCursor::getCounts), which the panel puts into the facts
    const PDFOCRConfidenceStatistics statistics = session->getStatistics(resultPages);
    facts.wordCount = statistics.wordCount;
    return facts;
}

// -------------------------------------------------------------------------
// PDFAppOcrResultCard
// -------------------------------------------------------------------------

PDFAppOcrResultCard::PDFAppOcrResultCard(const PDFAppOcrCardContent& content, bool hasLanguageManager, QWidget* parent) :
    BaseClass(parent),
    m_content(content)
{
    setObjectName(QStringLiteral("ocrCard-") + content.id);
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(GAP);

    switch (content.kind)
    {
        case PDFAppOcrCardContent::Kind::Progress:
            createProgress();
            break;

        case PDFAppOcrCardContent::Kind::Callout:
            createCallout(hasLanguageManager);
            break;

        case PDFAppOcrCardContent::Kind::Result:
            createResult();
            break;

        case PDFAppOcrCardContent::Kind::None:
            break;
    }
    updateTexts();
}

PDFAppOcrResultCard::~PDFAppOcrResultCard()
{

}

QString PDFAppOcrResultCard::getRemainingText(int pages)
{
    return pages == 1 ? tr("Recognize Remaining Page") : tr("Recognize Remaining %Ln Pages", nullptr, pages);
}

QString PDFAppOcrResultCard::getReviewText(int words)
{
    return words == 1 ? tr("Review 1 Word") : tr("Review %Ln Words", nullptr, words);
}

bool PDFAppOcrResultCard::setContent(const PDFAppOcrCardContent& content)
{
    if (content.kind != m_content.kind || content.id != m_content.id || content.rows.size() != m_content.rows.size() ||
        (content.reviewWords > 0) != (m_content.reviewWords > 0) || content.footer.isEmpty() != m_content.footer.isEmpty())
    {
        return false;
    }

    m_content = content;
    updateTexts();
    return true;
}

std::vector<PDFTileRow*> PDFAppOcrResultCard::getRows() const
{
    std::vector<PDFTileRow*> rows;
    for (const QPointer<PDFTileRow>& row : m_rows)
    {
        if (row)
        {
            rows.push_back(row.data());
        }
    }
    return rows;
}

QPushButton* PDFAppOcrResultCard::addButton(QLayout* layout, const QString& objectName, const QString& iconName, QWidget* parent)
{
    // A full-width Secondary button of the card (frame convert-ocr-stopped)
    QPushButton* button = new QPushButton(parent);
    button->setObjectName(objectName);
    if (!iconName.isEmpty())
    {
        button->setIcon(PDFThemeIcons::getIcon(iconName));
    }
    layout->addWidget(button);
    return button;
}

void PDFAppOcrResultCard::createProgress()
{
    PDFAppToolProgressCard* progress = new PDFAppToolProgressCard(this);
    progress->setObjectName(QStringLiteral("ocrProgressCard"));
    layout()->addWidget(progress);
    m_progress = progress;
}

void PDFAppOcrResultCard::createCallout(bool hasLanguageManager)
{
    PDFAppToolCallout* callout = new PDFAppToolCallout(m_content.hue, m_content.iconName, m_content.title, m_content.text, this);
    callout->setObjectName(QStringLiteral("ocrCallout"));
    layout()->addWidget(callout);
    m_callout = callout;

    if (m_content.hasManageButton)
    {
        // "Manage OCR Languages…" opens the language manager of stage O5: hidden until it is built
        m_manageButton = addButton(callout->getBodyLayout(), QStringLiteral("ocrManageLanguages"), QStringLiteral("languages"), callout);
        connect(m_manageButton.data(), &QPushButton::clicked, this, &PDFAppOcrResultCard::onManageClicked);
        PDFAppOcrFeatures::apply(m_manageButton, PDFAppOcrFeature::LanguageManager, hasLanguageManager);
    }
    if (m_content.hasCloseButton)
    {
        m_closeButton = addButton(callout->getBodyLayout(), QStringLiteral("ocrCalloutClose"), QString(), callout);
        connect(m_closeButton.data(), &QPushButton::clicked, this, &PDFAppOcrResultCard::onCloseClicked);
    }
    if (!m_content.actionText.isEmpty())
    {
        // Stage O4: "Preview…" (35) is a button of the callout, "Show on the page" (45) a link
        if (m_content.isActionLink)
        {
            PDFTextLink* link = new PDFTextLink(m_content.actionText, callout);
            link->setObjectName(QStringLiteral("ocrCalloutAction"));
            callout->getBodyLayout()->addWidget(link, 0, Qt::AlignLeading);
            m_actionButton = link;
        }
        else
        {
            m_actionButton = addButton(callout->getBodyLayout(), QStringLiteral("ocrCalloutAction"), m_content.actionIconName, callout);
        }
        connect(m_actionButton.data(), &QAbstractButton::clicked, this, &PDFAppOcrResultCard::onActionClicked);
    }
}

void PDFAppOcrResultCard::createResult()
{
    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrResultCard"));
    card->setFieldSpacing();
    layout()->addWidget(card);
    m_resultCard = card;
    QVBoxLayout* cardLayout = card->getBodyLayout();

    m_title = new PDFLabel(QString(), PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, card);
    m_title->setObjectName(QStringLiteral("ocrResultTitle"));
    m_title->setWordWrap(true);
    cardLayout->addWidget(m_title);

    // Bounded by the rows of the content (at most seven)
    for (size_t i = 0; i < m_content.rows.size(); ++i)
    {
        PDFTileRow* row = new PDFTileRow(card);
        row->setKind(PDFTileRow::Kind::Result);
        row->setClickable(false);
        cardLayout->addWidget(row);
        connect(row, &PDFTileRow::linkClicked, this, &PDFAppOcrResultCard::onLinkClicked);
        m_rows.push_back(row);
    }

    m_footer = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    m_footer->setObjectName(QStringLiteral("ocrResultFooter"));
    m_footer->setWordWrap(true);
    cardLayout->addWidget(m_footer);

    if (m_content.reviewWords > 0)
    {
        // "Review N Words" opens the tab Review of stage O3: hidden until it is built
        m_reviewButton = addButton(cardLayout, QStringLiteral("ocrReviewWords"), QStringLiteral("ocr-review"), card);
        connect(m_reviewButton.data(), &QPushButton::clicked, this, &PDFAppOcrResultCard::onReviewClicked);
        PDFAppOcrFeatures::apply(m_reviewButton, PDFAppOcrFeature::ReviewTab);
    }
}

void PDFAppOcrResultCard::updateTexts()
{
    if (m_progress)
    {
        m_progress->setProgress(m_content.percentage, m_content.title, m_content.text, m_content.note);
    }
    if (m_callout)
    {
        m_callout->setTexts(m_content.title, m_content.text);
    }
    if (m_title)
    {
        m_title->setText(m_content.title);
    }
    for (size_t i = 0; i < m_rows.size() && i < m_content.rows.size(); ++i)
    {
        if (PDFTileRow* row = m_rows[i].data())
        {
            PDFAppOcrResultCardHelper::applyRow(row, m_content.rows[i]);
        }
    }
    if (m_footer)
    {
        m_footer->setText(m_content.footer);
        m_footer->setVisible(!m_content.footer.isEmpty());
    }
    if (m_reviewButton)
    {
        m_reviewButton->setText(getReviewText(m_content.reviewWords));
        m_reviewButton->setAccessibleName(m_reviewButton->text());
    }
    if (m_manageButton)
    {
        m_manageButton->setText(tr("Manage OCR Languages…"));
    }
    if (m_closeButton)
    {
        m_closeButton->setText(tr("Close"));
    }
    if (m_actionButton)
    {
        // A refused control says why (no control is grayed silently)
        m_actionButton->setText(m_content.actionText);
        m_actionButton->setAccessibleName(m_content.actionText);
        m_actionButton->setEnabled(m_content.actionToolTip.isEmpty());
        m_actionButton->setToolTip(m_content.actionToolTip);
        m_actionButton->setAccessibleDescription(m_content.actionToolTip);
    }
}

void PDFAppOcrResultCard::onActionClicked()
{
    Q_EMIT actionRequested();
}

void PDFAppOcrResultCard::onLinkClicked()
{
    Q_EMIT failedPagesRequested();
}

void PDFAppOcrResultCard::onReviewClicked()
{
    Q_EMIT reviewRequested();
}

void PDFAppOcrResultCard::onManageClicked()
{
    Q_EMIT manageLanguagesRequested();
}

void PDFAppOcrResultCard::onCloseClicked()
{
    Q_EMIT closeRequested();
}

}   // namespace pdf

#include "moc_pdfappocrresultcard.cpp"
