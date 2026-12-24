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

#include "pdfappocrpagedelegate.h"
#include "pdfapplocale.h"
#include "pdfappocrkeys.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrperspective.h"
#include "pdfcomponentpainter.h"
#include "pdfocrmodel.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"

#include <QAbstractItemModel>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QPainter>

#include <cmath>

namespace pdf
{

/// Helpers of the rows of the page list
class PDFAppOcrPageDelegateHelper
{
public:
    PDFAppOcrPageDelegateHelper() = delete;

    // The geometry of a row in the left-to-right layout (frame convert-ocr, sidebar-left item 4)
    static constexpr qreal PADDING = 8.0;
    static constexpr qreal CHECK_BOX = 18.0;
    static constexpr qreal GAP = 8.0;
    static constexpr qreal TITLE_TOP = 6.0;
    static constexpr qreal TITLE_HEIGHT = 21.0;
    static constexpr qreal DETAIL_HEIGHT = 16.0;
    static constexpr qreal PILL_GAP = 6.0;
    static constexpr qreal MORE_BUTTON = 24.0;
    static constexpr qreal RADIUS = 6.0;

    static QRectF toVisual(const QRectF& rowRect, const QRectF& logical, Qt::LayoutDirection direction)
    {
        PDFComponentPainter::State state;
        state.direction = direction;
        return state.visualRect(rowRect, logical);
    }

    /// The left edge of the texts in the left-to-right layout
    static qreal getTextLeft(const QRectF& rowRect)
    {
        return rowRect.left() + PADDING + CHECK_BOX + GAP + PDFAppOcrPageDelegate::THUMBNAIL_WIDTH + GAP;
    }

    static QString bounded(const QString& text)
    {
        return text.size() > PDFAppOcrPageTexts::MAXIMUM_TEXT_LENGTH ? text.left(PDFAppOcrPageTexts::MAXIMUM_TEXT_LENGTH) : text;
    }

    /// "1.8" (one decimal by the locale of the user interface)
    static QString formatDecimal(double value)
    {
        return PDFAppLocale::getUiLocale().toString(value, 'f', 1);
    }

    /// The last part of a model identifier ("tesseract/fast/ces" -> "ces")
    static QString getModelLanguage(const QString& modelId)
    {
        const qsizetype slash = modelId.lastIndexOf(QLatin1Char('/'));
        return slash >= 0 ? modelId.mid(slash + 1) : modelId;
    }

    /// The profile of a model identifier ("tesseract/fast/ces" -> "fast"), empty without one
    static QString getModelProfile(const QString& modelId)
    {
        const QStringList parts = modelId.split(QLatin1Char('/'));
        return parts.size() >= 3 ? parts.at(parts.size() - 2) : QString();
    }

    /// The state pill of the row
    static void setState(PDFAppOcrPageRow& row, PDFOCRPageState state, const char* iconName, PDFAccentHue hue)
    {
        row.hasState = true;
        row.stateText = PDFAppOcrPageTexts::getStateText(state);
        row.stateIconName = QString::fromLatin1(iconName);
        row.stateHue = hue;
    }

    static QString appendDetail(const QString& detail, const QString& part)
    {
        if (part.isEmpty())
        {
            return detail;
        }
        return detail.isEmpty() ? part : detail + PDFComponentPainter::getDetailSeparator() + part;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrPageTexts
// -------------------------------------------------------------------------

QString PDFAppOcrPageTexts::getTitle(PDFInteger pageIndex, const QString& label)
{
    const QString number = PDFAppLocale::formatNumber(pageIndex + 1);
    const QString boundedLabel = PDFAppOcrPageDelegateHelper::bounded(label);

    // "Page 3 · iii": the label only when it differs from the number (frame 10)
    if (!boundedLabel.isEmpty() && boundedLabel != QString::number(pageIndex + 1))
    {
        return tr("Page %1 · %2").arg(number, boundedLabel);
    }
    return tr("Page %1").arg(number);
}

QString PDFAppOcrPageTexts::getClassText(const PDFOCRPageFacts& facts)
{
    if (!facts.isAnalyzed)
    {
        return tr("Not analyzed yet");
    }

    switch (facts.contentClass)
    {
        case PDFOCRPageContentClass::Empty:
            return tr("Empty page");

        case PDFOCRPageContentClass::VisibleText:
            return tr("Visible text");

        case PDFOCRPageContentClass::Mixed:
            return tr("Text and scanned images");

        case PDFOCRPageContentClass::InvisibleText:
            return facts.hasOwnLayer ? tr("Text layer from PDF4QT") : tr("Invisible text");

        case PDFOCRPageContentClass::Ambiguous:
            return tr("Ambiguous content");

        case PDFOCRPageContentClass::Image:
        case PDFOCRPageContentClass::Unknown:
            break;
    }

    // A scan needs no detail (frame convert-ocr: pages 1 - 3)
    return facts.hasOwnLayer ? tr("Text layer from PDF4QT") : QString();
}

QString PDFAppOcrPageTexts::getSkipText(PDFOCRRunPagePlan::SkipReason reason, const PDFOCRRunPagePlan& plan)
{
    switch (reason)
    {
        case PDFOCRRunPagePlan::SkipReason::VisibleText:
            return tr("Skipped · visible text");

        case PDFOCRRunPagePlan::SkipReason::MixedContent:
        case PDFOCRRunPagePlan::SkipReason::NeedsDecision:
            return tr("Skipped · text and scanned images");

        case PDFOCRRunPagePlan::SkipReason::OwnLayer:
            return tr("Skipped · text layer from PDF4QT");

        case PDFOCRRunPagePlan::SkipReason::ManualCorrections:
            return tr("Skipped · manual corrections");

        case PDFOCRRunPagePlan::SkipReason::TooLarge:
            return tr("Skipped · too large for %1 DPI").arg(PDFAppLocale::formatNumber(qRound64(plan.requestedDpi)));

        case PDFOCRRunPagePlan::SkipReason::None:
            break;
    }
    return tr("Skipped");
}

QString PDFAppOcrPageTexts::getWordsText(const PDFOCRPageFacts& facts)
{
    QString text = facts.wordCount == 1 ? tr("1 word") : tr("%Ln words", nullptr, facts.wordCount);
    if (facts.reviewWordCount > 0)
    {
        text = PDFAppOcrPageDelegateHelper::appendDetail(text, tr("%Ln to review", nullptr, facts.reviewWordCount));
    }
    if (facts.isCorrected)
    {
        text = PDFAppOcrPageDelegateHelper::appendDetail(text, tr("corrected"));
    }
    return text;
}

QString PDFAppOcrPageTexts::getSkewText(const PDFOCRPageFacts& facts)
{
    if (!facts.skewAngle.has_value() || !std::isfinite(*facts.skewAngle) || std::abs(*facts.skewAngle) < MINIMUM_SKEW_DEGREES)
    {
        return QString();
    }

    // "Skewed 1.8°" (frame 117)
    return tr("Skewed %1°").arg(PDFAppOcrPageDelegateHelper::formatDecimal(std::abs(*facts.skewAngle)));
}

QString PDFAppOcrPageTexts::getStateText(PDFOCRPageState state)
{
    switch (state)
    {
        case PDFOCRPageState::Pending:
            return tr("Waiting");

        case PDFOCRPageState::Preparing:
        case PDFOCRPageState::Recognizing:
            return tr("Recognizing");

        case PDFOCRPageState::Done:
            return tr("Done");

        case PDFOCRPageState::NoText:
            return tr("No text");

        case PDFOCRPageState::Skipped:
            return tr("Skipped");

        case PDFOCRPageState::Error:
            return tr("Error");

        case PDFOCRPageState::Canceled:
            return tr("Not recognized");

        case PDFOCRPageState::Stale:
            return tr("Outdated");
    }
    return QString();
}

PDFAppOcrPageRow PDFAppOcrPageTexts::createRow(const PDFAppOcrPageRowInput& input)
{
    using Helper = PDFAppOcrPageDelegateHelper;

    const PDFOCRPageFacts& facts = input.facts;

    PDFAppOcrPageRow row;
    row.pageIndex = facts.pageIndex;
    row.title = getTitle(facts.pageIndex, facts.pageLabel);
    row.isChecked = input.isChecked;
    row.isCurrent = input.isCurrent;

    // A page being recognized keeps its check (frame 50: its check box is disabled), the apply too
    row.isCheckable = !input.isInWork && input.activity != PDFOCRActivity::Applying;

    const bool isRunning = input.activity == PDFOCRActivity::Preparing || input.activity == PDFOCRActivity::Recognizing || input.activity == PDFOCRActivity::Stopping;

    // The pills from the first result on, and while a run works (frames 48 - 58)
    const bool showsState = input.hasResults || isRunning;
    const QString classText = getClassText(facts);

    const bool hasOwnResult = facts.hasResult || (facts.state != PDFOCRPageState::Pending && facts.state != PDFOCRPageState::Preparing && facts.state != PDFOCRPageState::Recognizing);
    if (input.isInWork)
    {
        // Frame 50: "Recognizing", the class of the page; frame 52: the page is being finished
        Helper::setState(row, PDFOCRPageState::Recognizing, "play", PDFAccentHue::Blue);
        row.detail = classText;
        if (input.activity == PDFOCRActivity::Stopping)
        {
            row.detail = Helper::appendDetail(row.detail, tr("Finishing the recognition"));
        }
        else if (input.recognitionPercent >= 0)
        {
            // Frame 50: "Picture only · Recognition 12 %"
            row.detail = Helper::appendDetail(row.detail, tr("Recognition %1 %").arg(PDFAppLocale::formatNumber(qBound(0, input.recognitionPercent, 100))));
        }
    }
    else if (hasOwnResult && (facts.match == PDFOCRDocumentState::ResultMatch::Changed || facts.state == PDFOCRPageState::Stale))
    {
        // An outdated result: the page has another content now, the result is for review and export only
        Helper::setState(row, PDFOCRPageState::Stale, "alert-triangle", PDFAccentHue::Amber);
        row.detail = tr("Changed since the recognition · for review and export only");
    }
    else if (hasOwnResult)
    {
        switch (facts.state)
        {
            case PDFOCRPageState::Done:
                Helper::setState(row, PDFOCRPageState::Done, "check", PDFAccentHue::Green);
                row.detail = getWordsText(facts);
                break;

            case PDFOCRPageState::NoText:
                // Frame 56: a page that is not empty, where nothing was found, is "Picture only"
                Helper::setState(row, PDFOCRPageState::NoText, "file", PDFAccentHue::Neutral);
                row.detail = facts.isEmptyResultOfNonEmptyPage ? tr("Picture only") : classText;
                break;

            case PDFOCRPageState::Skipped:
                Helper::setState(row, PDFOCRPageState::Skipped, "skip", PDFAccentHue::Neutral);
                row.detail = classText;
                break;

            case PDFOCRPageState::Error:
                // Frame 57: a failed page shows only the text of its error
                Helper::setState(row, PDFOCRPageState::Error, "alert-circle", PDFAccentHue::Red);
                row.detail = Helper::bounded(facts.error.message);
                row.isError = true;
                break;

            case PDFOCRPageState::Canceled:
                Helper::setState(row, PDFOCRPageState::Canceled, "clock", PDFAccentHue::Neutral);
                row.detail = classText;
                break;

            case PDFOCRPageState::Pending:
            case PDFOCRPageState::Preparing:
            case PDFOCRPageState::Recognizing:
            case PDFOCRPageState::Stale:
                row.detail = classText;
                break;
        }
    }
    else if (input.forecast.has_value() && input.forecast->outcome == PDFOCRRunPagePlan::Outcome::Skip)
    {
        // Before the first result the detail says why (frame 0); with the pills the pill does (frame 57)
        if (showsState)
        {
            Helper::setState(row, PDFOCRPageState::Skipped, "skip", PDFAccentHue::Neutral);
            row.detail = classText;
        }
        else
        {
            row.detail = getSkipText(input.forecast->skipReason, *input.forecast);
        }
    }
    else
    {
        row.detail = classText;
        if (isRunning && input.isChecked)
        {
            // Frame 50: a page of the run not reached yet
            Helper::setState(row, PDFOCRPageState::Pending, "clock", PDFAccentHue::Neutral);
        }
        else if (input.hasResults && input.isChecked)
        {
            // Frame 53: a checked page the stopped run has not reached
            Helper::setState(row, PDFOCRPageState::Canceled, "clock", PDFAccentHue::Neutral);
        }
    }

    // A page whose resolution the run will reduce (frame 32: "450 DPI instead of 600 DPI")
    if (!row.isError && input.forecast.has_value() && input.forecast->isResolutionReduced && input.forecast->outcome == PDFOCRRunPagePlan::Outcome::Recognize)
    {
        row.detail = Helper::appendDetail(row.detail, tr("%1 DPI instead of %2 DPI").arg(PDFAppLocale::formatNumber(qRound64(input.forecast->usedDpi)),
                                                                                         PDFAppLocale::formatNumber(qRound64(input.forecast->requestedDpi))));
    }

    // Frame 117: "Skewed 1.8°"
    if (!row.isError)
    {
        row.detail = Helper::appendDetail(row.detail, getSkewText(facts));
    }

    // Stage O4: the regions first (frames 23, 45, 62: "2 regions · rest of the page left out · 96 words"), a region
    // over the existing text (frame 19), a result for review and export only (frame 108), the pill of overlapping
    // regions (frame 45, before the run: the pill of the page is the reason the run cannot start), the tags of the
    // own settings and of the perspective (frames 11, 31)
    if (!row.isError)
    {
        const QString regionsText = getRegionsText(input.recognizedRegions, input.excludedRegions);
        if (!regionsText.isEmpty())
        {
            row.detail = row.detail.isEmpty() ? regionsText : tr("%1 · %2").arg(regionsText, row.detail);
        }
        if (input.forecast.has_value() && input.forecast->isRegionOverText)
        {
            row.detail = Helper::appendDetail(row.detail, getRegionOverTextText());
        }
        else if (input.result && input.result->reviewOnly && hasOwnResult && facts.match != PDFOCRDocumentState::ResultMatch::Changed)
        {
            row.detail = Helper::appendDetail(row.detail, getReviewOnlyText());
        }
    }
    if (input.hasRegionConflict && !input.isInWork && !hasOwnResult)
    {
        Helper::setState(row, PDFOCRPageState::Pending, "alert-triangle", PDFAccentHue::Amber);
        row.stateText = getOverlappingRegionsText();
    }
    if (!input.exceptionTag.isEmpty())
    {
        row.tags << Helper::bounded(input.exceptionTag);
    }
    if (input.isPerspectiveCorrected)
    {
        row.tags << PDFAppOcrPerspectiveTexts::getTagText();
    }

    // The tooltip (frame 10): the page, the report of its recognition, its content and its words
    QStringList lines;
    const QString label = Helper::bounded(facts.pageLabel);
    const QString pageText = (!label.isEmpty() && label != QString::number(facts.pageIndex + 1))
                                 ? tr("Page %1 (label %2)").arg(PDFAppLocale::formatNumber(facts.pageIndex + 1), label)
                                 : tr("Page %1").arg(PDFAppLocale::formatNumber(facts.pageIndex + 1));
    lines << QStringLiteral("<b>%1</b>").arg(pageText.toHtmlEscaped());

    if (const PDFOCRPageResult* result = input.result)
    {
        const PDFOCRPageGeometry& geometry = result->geometry;
        if (geometry.dpi > 0.0 && (result->state == PDFOCRPageState::Done || result->state == PDFOCRPageState::NoText))
        {
            lines << tr("Recognized in %1 s at %2 DPI (requested %3 DPI), image %4 × %5 pixels")
                         .arg(Helper::formatDecimal(double(qMax<qint64>(0, result->elapsedMilliseconds)) / 1000.0),
                              PDFAppLocale::formatNumber(qRound64(geometry.dpi)),
                              PDFAppLocale::formatNumber(qRound64(geometry.requestedDpi > 0.0 ? geometry.requestedDpi : geometry.dpi)),
                              PDFAppLocale::formatNumber(geometry.rasterSize.width()),
                              PDFAppLocale::formatNumber(geometry.rasterSize.height())).toHtmlEscaped();
        }

        const PDFOCRProvenance& provenance = result->provenance;
        if (!provenance.engineId.isEmpty() && !provenance.modelIds.isEmpty())
        {
            // "Engine: Tesseract 5.5.2; models: ces, eng (Fast)" - at most the bound of the languages of a configuration
            QStringList languages;
            QString profile;
            bool isOneProfile = true;
            for (const QString& modelId : provenance.modelIds.mid(0, 32))
            {
                languages << Helper::bounded(Helper::getModelLanguage(modelId));
                const QString modelProfile = Helper::getModelProfile(modelId);
                isOneProfile = isOneProfile && (profile.isEmpty() || profile == modelProfile);
                profile = modelProfile;
            }
            QString engine = Helper::bounded(provenance.engineId);
            if (!provenance.engineVersion.isEmpty())
            {
                engine = tr("%1 %2").arg(engine, Helper::bounded(provenance.engineVersion));
            }
            QString models = languages.join(QStringLiteral(", "));
            if (isOneProfile && !profile.isEmpty())
            {
                // The names of the profiles of the Models list (frame 14)
                QString profileName = Helper::bounded(profile);
                if (profile == QLatin1String("fast"))
                {
                    profileName = tr("Fast");
                }
                else if (profile == QLatin1String("standard"))
                {
                    profileName = tr("Standard");
                }
                else if (profile == QLatin1String("best"))
                {
                    profileName = tr("Quality");
                }
                models = tr("%1 (%2)").arg(models, profileName);
            }
            lines << tr("Engine: %1; models: %2").arg(engine, models).toHtmlEscaped();
        }

        if (!result->geometry.pipeline.isEmpty())
        {
            QStringList steps;
            for (const QString& step : result->geometry.pipeline.mid(0, 32))
            {
                steps << Helper::bounded(step);
            }
            lines << tr("Pipeline: %1").arg(steps.join(QStringLiteral(" > "))).toHtmlEscaped();
        }

        if (result->state == PDFOCRPageState::Error && facts.error.isError())
        {
            const QString step = Helper::bounded(facts.error.step);
            const QString message = Helper::bounded(facts.error.message);
            lines << (step.isEmpty() ? message : tr("Error in step “%1”: %2").arg(step, message)).toHtmlEscaped();
        }
    }

    QStringList factLines;
    if (!classText.isEmpty())
    {
        factLines << tr("Content: %1").arg(classText).toHtmlEscaped();
    }
    if (!row.detail.isEmpty() && row.detail != classText)
    {
        // Frame 10: "196 words · 11 to review · mean confidence 91/100" - the mean of the scores of the
        // engine in the result of the page (linear in its words; unknown scores are not counted)
        QString detailLine = row.detail;
        if (input.result && !row.isError && input.result->state == PDFOCRPageState::Done)
        {
            const PDFOCRConfidenceStatistics statistics = PDFOCRConfidenceStatistics::compute(*input.result, 0.0);
            if (statistics.meanScore.has_value() && std::isfinite(*statistics.meanScore))
            {
                detailLine = Helper::appendDetail(detailLine, tr("mean confidence %1/100").arg(PDFAppLocale::formatNumber(qRound64(qBound(0.0, *statistics.meanScore, 100.0)))));
            }
        }
        factLines << detailLine.toHtmlEscaped();
    }
    if (!factLines.isEmpty())
    {
        lines << QStringLiteral("<hr/>") + factLines.join(QStringLiteral("<br/>"));
    }
    row.toolTip = lines.join(QStringLiteral("<br/>"));

    // A screen reader: the page, whether it is checked, its state and its detail
    QStringList accessible;
    accessible << row.title << (row.isChecked ? tr("checked") : tr("not checked"));
    if (row.hasState)
    {
        accessible << row.stateText;
    }
    if (!row.detail.isEmpty())
    {
        accessible << row.detail;
    }
    accessible << row.tags;
    row.accessibleText = accessible.join(QStringLiteral(", "));
    if (!row.tags.isEmpty())
    {
        row.toolTip += QStringLiteral("<br/>") + row.tags.join(QStringLiteral(" · ")).toHtmlEscaped();
    }

    return row;
}

QString PDFAppOcrPageTexts::getRegionsText(int recognizedRegions, int excludedRegions)
{
    QStringList parts;
    if (recognizedRegions > 0)
    {
        parts << (recognizedRegions == 1 ? tr("1 region") : tr("%Ln regions", nullptr, recognizedRegions));
    }
    if (excludedRegions > 0)
    {
        parts << tr("%Ln excluded", nullptr, excludedRegions);
    }
    if (recognizedRegions > 0)
    {
        parts << tr("rest of the page left out");
    }
    return parts.join(QStringLiteral(" · "));
}

QString PDFAppOcrPageTexts::getOverlappingRegionsText()
{
    return tr("Overlapping regions");
}

QString PDFAppOcrPageTexts::getRegionOverTextText()
{
    return tr("Region over the text · export only");
}

QString PDFAppOcrPageTexts::getReviewOnlyText()
{
    return tr("review/export only");
}

QString PDFAppOcrPageTexts::getRegionOverTextNote(PDFInteger pageIndex)
{
    return tr("Page %1: its region covers the existing text, so it is recognized for export only.").arg(PDFAppLocale::formatNumber(qint64(pageIndex) + 1));
}

// -------------------------------------------------------------------------
// PDFAppOcrPageDelegate
// -------------------------------------------------------------------------

PDFAppOcrPageDelegate::PDFAppOcrPageDelegate(QObject* parent) :
    BaseClass(parent)
{
    // The menu of a row is the workspace's (PDFAppOcrMenuPoint::PageRow), not the one of the actions
    setContextMenuEnabled(false);
}

PDFAppOcrPageDelegate::~PDFAppOcrPageDelegate()
{

}

PDFAppOcrPageRow PDFAppOcrPageDelegate::getRow(const QModelIndex& index)
{
    const QVariant value = index.isValid() ? index.data(PDFAppOcrPageListModel::RowRole) : QVariant();
    return value.canConvert<PDFAppOcrPageRow>() ? value.value<PDFAppOcrPageRow>() : PDFAppOcrPageRow();
}

QRectF PDFAppOcrPageDelegate::getCheckBoxRect(const QRectF& rowRect, Qt::LayoutDirection direction)
{
    using Helper = PDFAppOcrPageDelegateHelper;
    const QRectF logical(rowRect.left() + Helper::PADDING, rowRect.top() + Helper::TITLE_TOP + (Helper::TITLE_HEIGHT - Helper::CHECK_BOX) / 2.0, Helper::CHECK_BOX, Helper::CHECK_BOX);
    return Helper::toVisual(rowRect, logical, direction);
}

QRectF PDFAppOcrPageDelegate::getThumbnailRect(const QRectF& rowRect, Qt::LayoutDirection direction)
{
    using Helper = PDFAppOcrPageDelegateHelper;
    const QRectF logical(rowRect.left() + Helper::PADDING + Helper::CHECK_BOX + Helper::GAP, rowRect.top() + (rowRect.height() - THUMBNAIL_HEIGHT) / 2.0, THUMBNAIL_WIDTH, THUMBNAIL_HEIGHT);
    return Helper::toVisual(rowRect, logical, direction);
}

QRectF PDFAppOcrPageDelegate::getMoreButtonRect(const QRectF& rowRect, Qt::LayoutDirection direction)
{
    using Helper = PDFAppOcrPageDelegateHelper;
    const QRectF logical(rowRect.right() - Helper::PADDING - Helper::MORE_BUTTON, rowRect.top() + (rowRect.height() - Helper::MORE_BUTTON) / 2.0, Helper::MORE_BUTTON, Helper::MORE_BUTTON);
    return Helper::toVisual(rowRect, logical, direction);
}

QList<PDFRowDelegate::Action> PDFAppOcrPageDelegate::getActions(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QList<PDFRowDelegate::Action> actions;
    if (!index.isValid())
    {
        return actions;
    }

    const PDFAppOcrPageRow row = getRow(index);

    PDFRowDelegate::Action check;
    check.id = CheckAction;
    check.rect = getCheckBoxRect(option.rect, option.direction);
    check.text = row.isChecked ? tr("Uncheck") : tr("Check");
    check.enabled = row.isCheckable;
    actions.push_back(check);

    PDFRowDelegate::Action more;
    more.id = MoreAction;
    more.rect = getMoreButtonRect(option.rect, option.direction);
    more.text = tr("More actions");
    more.toolTip = tr("More actions of the page");
    actions.push_back(more);

    return actions;
}

bool PDFAppOcrPageDelegate::editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index)
{
    Q_UNUSED(event);
    Q_UNUSED(model);
    Q_UNUSED(option);
    Q_UNUSED(index);
    return false;
}

void PDFAppOcrPageDelegate::paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const
{
    using Helper = PDFAppOcrPageDelegateHelper;
    using Color = PDFThemeColors::Color;

    const PDFAppOcrPageRow row = getRow(index);
    const QRectF rect = option.rect;
    if (!painter || rect.isEmpty())
    {
        return;
    }

    const PDFPainterStateGuard guard(painter);
    const PDFComponentPainter::DirectionGuard directionGuard(painter, state);
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setClipRect(rect, Qt::IntersectClip);

    // The fill of the row: the selection (the current page has it, frame convert-ocr), the hover
    if (state.isSelected())
    {
        PDFStylePainter::fill(painter, rect, PDFStylePainter::Radii(Helper::RADIUS), state.isPressed() ? Color::BgAccentSubtlePressed : (state.isHovered() ? Color::BgAccentSubtleHover : Color::BgAccentSubtle));
    }
    else if (state.isPressed())
    {
        PDFStylePainter::fill(painter, rect, PDFStylePainter::Radii(Helper::RADIUS), Color::BgPressed);
    }
    else if (state.isHovered())
    {
        PDFStylePainter::fill(painter, rect, PDFStylePainter::Radii(Helper::RADIUS), Color::BgHover);
    }

    // The check box (an action of the row: its own hover and press)
    {
        const QStyle::State checkFlags = getActionFlags(option, index, CheckAction);
        PDFStylePainter::IndicatorState indicator;
        indicator.enabled = state.isEnabled() && row.isCheckable;
        indicator.hover = indicator.enabled && checkFlags.testFlag(QStyle::State_MouseOver);
        indicator.pressed = indicator.enabled && checkFlags.testFlag(QStyle::State_Sunken);
        indicator.on = row.isChecked;
        PDFStylePainter::indicator(painter, getCheckBoxRect(rect, state.direction), PDFStylePainter::IndicatorKind::CheckBox, indicator);
    }

    // The thumbnail (the placeholder until it comes)
    PDFComponentPainter::PageThumbnail thumbnail;
    thumbnail.size = PDFComponentPainter::ThumbnailSize::Small;
    thumbnail.pixmap = getPixmap(index);
    PDFComponentPainter::paintPageThumbnail(painter, getThumbnailRect(rect, state.direction), thumbnail, state);

    // The texts: the title with the pill after it, the detail under them; the "…" button keeps its place
    // under the pointer
    const bool showsMore = state.isHovered() || state.hasFocusRing();
    const qreal textLeft = Helper::getTextLeft(rect);
    const qreal textRight = rect.right() - Helper::PADDING - (showsMore ? Helper::MORE_BUTTON + Helper::GAP : 0.0);
    const qreal textWidth = qMax<qreal>(0.0, textRight - textLeft);
    const QRectF titleLine(textLeft, rect.top() + Helper::TITLE_TOP, textWidth, Helper::TITLE_HEIGHT);

    const QFont titleFont = PDFThemeFonts::getFont(PDFThemeFonts::Role::BodySemiBold);
    qreal titleWidth = qMin<qreal>(PDFStylePainter::textWidth(row.title, titleFont), textWidth);
    if (row.hasState)
    {
        PDFComponentPainter::StatusBadge badge;
        badge.text = row.stateText;
        badge.iconName = row.stateIconName;
        badge.hue = row.stateHue;
        const QSize badgeSize = PDFComponentPainter::getStatusBadgeSize(badge);
        titleWidth = qMax<qreal>(0.0, qMin<qreal>(titleWidth, textWidth - badgeSize.width() - Helper::PILL_GAP));
        const QRectF badgeRect(textLeft + titleWidth + Helper::PILL_GAP, titleLine.top() + (titleLine.height() - badgeSize.height()) / 2.0,
                               qMin<qreal>(badgeSize.width(), qMax<qreal>(0.0, textWidth - titleWidth - Helper::PILL_GAP)), badgeSize.height());
        PDFComponentPainter::paintStatusBadge(painter, state.visualRect(rect, badgeRect), badge, state);
    }

    const Color titleColor = row.isCurrent ? Color::TextAccent : Color::TextPrimary;
    PDFComponentPainter::drawElidedText(painter, state, state.visualRect(rect, QRectF(titleLine.left(), titleLine.top(), titleWidth, titleLine.height())),
                                        row.title, titleFont, state.isEnabled() ? titleColor : Color::TextDisabled);

    // Stage O4: the tags of the page (frames 11, 31) at the end of the detail line, blue, each at most a third of the
    // width (bounded by the tags of the row: two); the detail takes the rest
    qreal detailWidth = textWidth;
    if (!row.tags.isEmpty())
    {
        qreal tagRight = textLeft + textWidth;
        const qreal detailTop = titleLine.bottom() + 2.0;
        for (auto it = row.tags.crbegin(); it != row.tags.crend(); ++it)
        {
            PDFComponentPainter::StatusBadge tag;
            tag.text = *it;
            tag.hue = PDFAccentHue::Blue;
            const QSize tagSize = PDFComponentPainter::getStatusBadgeSize(tag);
            const qreal tagWidth = qMin<qreal>(tagSize.width(), textWidth / 3.0);
            if (tagRight - tagWidth < textLeft)
            {
                break;
            }
            const QRectF tagRect(tagRight - tagWidth, detailTop + (Helper::DETAIL_HEIGHT - tagSize.height()) / 2.0, tagWidth, tagSize.height());
            PDFComponentPainter::paintStatusBadge(painter, state.visualRect(rect, tagRect), tag, state);
            tagRight = tagRect.left() - Helper::PILL_GAP;
        }
        detailWidth = qMax<qreal>(0.0, tagRight - textLeft);
    }

    if (!row.detail.isEmpty())
    {
        const QRectF detailLine(textLeft, titleLine.bottom() + 2.0, detailWidth, Helper::DETAIL_HEIGHT);
        const Color detailColor = row.isError ? Color::TextDanger : Color::TextSecondary;
        PDFComponentPainter::drawElidedText(painter, state, state.visualRect(rect, detailLine), row.detail, PDFThemeFonts::getFont(PDFThemeFonts::Role::CaptionRegular),
                                            state.isEnabled() ? detailColor : Color::TextDisabled);
    }

    // The "…" button of the row under the pointer (frame 11)
    if (showsMore)
    {
        PDFComponentPainter::IconButton button;
        button.iconName = QStringLiteral("more-horizontal");
        const PDFComponentPainter::State buttonState(getActionFlags(option, index, MoreAction) | (state.isEnabled() ? QStyle::State_Enabled : QStyle::State_None), state.direction);
        PDFComponentPainter::paintIconButton(painter, getMoreButtonRect(rect, state.direction), button, buttonState);
    }

    // The focus ring of the keyboard inside of the row
    if (state.hasFocusRing())
    {
        PDFComponentPainter::paintFocusRingInside(painter, rect, PDFStylePainter::Radii(Helper::RADIUS));
    }
}

QSize PDFAppOcrPageDelegate::getItemSize(const QStyleOptionViewItem& option, const QModelIndex& index, int width) const
{
    Q_UNUSED(option);
    Q_UNUSED(index);

    // One height for all rows (uniform item sizes); the width of the view
    return QSize(width > 0 ? width : 260, ROW_HEIGHT);
}

void PDFAppOcrPageDelegate::performAction(QAbstractItemView* view, const QModelIndex& index, int action)
{
    if (action == CheckAction)
    {
        // The model writes the check into the state; the base class emits actionTriggered afterwards
        const PDFAppOcrPageRow row = getRow(index);
        performWriteAction(view, index, action, QVariant(int(row.isChecked ? Qt::Unchecked : Qt::Checked)), Qt::CheckStateRole);
        return;
    }

    BaseClass::performAction(view, index, action);
}

// -------------------------------------------------------------------------
// PDFAppOcrPageListView
// -------------------------------------------------------------------------

PDFAppOcrPageListView::PDFAppOcrPageListView(QWidget* parent) :
    BaseClass(parent)
{

}

PDFAppOcrPageListView::~PDFAppOcrPageListView()
{

}

void PDFAppOcrPageListView::keyPressEvent(QKeyEvent* event)
{
    // Space (without a modifier: Ctrl+Space toggles the selection, as an item view does) checks or
    // unchecks the selected rows; Select is the Space of a remote control
    const bool isSelectKey = event->key() == Qt::Key_Select && (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    if (isSelectKey || PDFAppOcrKeys::findKey(PDFAppOcrKeys::Part::PageList, event) == PDFAppOcrKeys::CheckPages)
    {
        event->accept();

        // The last call: the slot writes the state, whose slots repaint the rows
        Q_EMIT checkToggleRequested();
        return;
    }

    BaseClass::keyPressEvent(event);
}

bool PDFAppOcrPageListView::event(QEvent* event)
{
    if (event->type() == QEvent::ContextMenu && contextMenuPolicy() == Qt::CustomContextMenu)
    {
        QContextMenuEvent* contextEvent = static_cast<QContextMenuEvent*>(event);
        const QModelIndex current = currentIndex();
        if (contextEvent->reason() == QContextMenuEvent::Keyboard && current.isValid())
        {
            // The menu key opens the menu of the current row at the row (in the coordinates of the viewport)
            scrollTo(current);
            const QRect rowRect = visualRect(current);
            event->accept();
            Q_EMIT customContextMenuRequested(QPoint(rowRect.center().x(), rowRect.center().y()));
            return true;
        }
    }

    return BaseClass::event(event);
}

}   // namespace pdf

#include "moc_pdfappocrpagedelegate.cpp"
