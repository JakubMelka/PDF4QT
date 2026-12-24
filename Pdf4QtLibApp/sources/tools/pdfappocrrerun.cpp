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

#include "pdfappocrrerun.h"
#include "pdfapplocale.h"
#include "pdfappleaveflow.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrregions.h"
#include "pdfappocrworkspace.h"
#include "pdfapppagelayout.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentpanels.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfstylepainter.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QAction>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace pdf
{

/// Helpers of the rerun part
class PDFAppOcrRerunHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrRerunPart)

public:
    PDFAppOcrRerunHelper() = delete;

    /// The most characters of a word named in a title (a corrected word may be long)
    static constexpr int MAXIMUM_NAMED_LENGTH = 60;

    /// A number of a page from 1, by the locale of the application
    static QString formatPage(PDFInteger pageIndex)
    {
        return PDFAppLocale::formatNumber(qint64(pageIndex) + 1);
    }

    /// A word of the document named in a text: one line, bounded
    static QString nameWord(const QString& text)
    {
        QString result = text.simplified();
        if (result.size() > MAXIMUM_NAMED_LENGTH)
        {
            result = result.left(MAXIMUM_NAMED_LENGTH) + QChar(0x2026);
        }
        return result;
    }

    static int clampCount(size_t count)
    {
        return int(qMin<size_t>(count, size_t(std::numeric_limits<int>::max())));
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrRerunWhatDialog
// -------------------------------------------------------------------------

PDFAppOcrRerunWhatDialog::PDFAppOcrRerunWhatDialog(PDFInteger pageIndex, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, getTitle(), getText(pageIndex), WIDTH, parent)
{
    setObjectName(QStringLiteral("ocrRerunWhatDialog"));

    // Frame 77: Cancel at the leading edge; "Selected Word" Secondary, "Whole Line" Primary
    m_cancelButton = addActionButton(tr("Cancel"), false, true);
    m_cancelButton->setObjectName(QStringLiteral("ocrRerunWhatCancel"));
    m_wordButton = addActionButton(tr("Selected Word"), false, false);
    m_wordButton->setObjectName(QStringLiteral("ocrRerunWhatWord"));
    m_wordButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("type")));
    m_lineButton = addActionButton(tr("Whole Line"), true, false);
    m_lineButton->setObjectName(QStringLiteral("ocrRerunWhatLine"));
    m_lineButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("text-lines")));

    // Children: plain connections
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrRerunWhatDialog::reject);
    connect(m_wordButton.data(), &QPushButton::clicked, this, &PDFAppOcrRerunWhatDialog::onWordClicked);
    connect(m_lineButton.data(), &QPushButton::clicked, this, &PDFAppOcrRerunWhatDialog::onLineClicked);
}

PDFAppOcrRerunWhatDialog::~PDFAppOcrRerunWhatDialog()
{

}

QString PDFAppOcrRerunWhatDialog::getTitle()
{
    return tr("What should be recognized again?");
}

QString PDFAppOcrRerunWhatDialog::getText(PDFInteger pageIndex)
{
    return tr("The area of the selected word or of its whole line on page %1 is recognized again with the current settings. The previous text is kept if nothing is found.")
            .arg(PDFAppOcrRerunHelper::formatPage(pageIndex));
}

void PDFAppOcrRerunWhatDialog::onWordClicked()
{
    done(Word);
}

void PDFAppOcrRerunWhatDialog::onLineClicked()
{
    done(Line);
}

// -------------------------------------------------------------------------
// PDFAppOcrCorrectionsDialog
// -------------------------------------------------------------------------

PDFAppOcrCorrectionsDialog::PDFAppOcrCorrectionsDialog(const std::vector<PDFInteger>& pages, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Warning, true, getTitle(pages), getText(), WIDTH, parent)
{
    setObjectName(QStringLiteral("ocrCorrectionsDialog"));

    // Frame 47: Cancel at the leading edge; "Keep Corrections (Skip Pages)" Secondary, "Recognize and Compare" Primary
    m_cancelButton = addActionButton(tr("Cancel"), false, true);
    m_cancelButton->setObjectName(QStringLiteral("ocrCorrectionsCancel"));
    m_skipButton = addActionButton(tr("Keep Corrections (Skip Pages)"), false, false);
    m_skipButton->setObjectName(QStringLiteral("ocrCorrectionsSkip"));
    m_skipButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("skip")));
    m_compareButton = addActionButton(tr("Recognize and Compare"), true, false);
    m_compareButton->setObjectName(QStringLiteral("ocrCorrectionsCompare"));
    m_compareButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("compare")));

    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrCorrectionsDialog::reject);
    connect(m_skipButton.data(), &QPushButton::clicked, this, &PDFAppOcrCorrectionsDialog::onSkipClicked);
    connect(m_compareButton.data(), &QPushButton::clicked, this, &PDFAppOcrCorrectionsDialog::onCompareClicked);
}

PDFAppOcrCorrectionsDialog::~PDFAppOcrCorrectionsDialog()
{

}

std::vector<PDFInteger> PDFAppOcrCorrectionsDialog::getCorrectedPages(const PDFOCRRunPlan& plan)
{
    std::vector<PDFInteger> pages;
    for (const PDFOCRRunPagePlan& page : plan.pages)
    {
        if (page.outcome == PDFOCRRunPagePlan::Outcome::Skip && page.skipReason == PDFOCRRunPagePlan::SkipReason::ManualCorrections)
        {
            pages.push_back(page.pageIndex);
        }
    }
    std::sort(pages.begin(), pages.end());
    return pages;
}

QString PDFAppOcrCorrectionsDialog::getTitle(const std::vector<PDFInteger>& pages)
{
    // Frame 47: "Pages 3, 8 and 10 contain manual corrections"
    if (pages.size() == 1)
    {
        return tr("Page %1 contains manual corrections").arg(PDFAppOcrRerunHelper::formatPage(pages.front()));
    }
    if (pages.empty() || pages.size() > MAXIMUM_NAMED_PAGES)
    {
        return tr("%Ln pages contain manual corrections", nullptr, PDFAppOcrRerunHelper::clampCount(pages.size()));
    }

    QStringList numbers;
    for (size_t i = 0; i + 1 < pages.size(); ++i)
    {
        numbers << PDFAppOcrRerunHelper::formatPage(pages[i]);
    }
    return tr("Pages %1 and %2 contain manual corrections").arg(numbers.join(QStringLiteral(", ")), PDFAppOcrRerunHelper::formatPage(pages.back()));
}

QString PDFAppOcrCorrectionsDialog::getText()
{
    return tr("The repeated recognition does not overwrite the corrections automatically. Keep the current results of these pages, or compare the new recognition with the current text after it finishes and decide for every page.");
}

void PDFAppOcrCorrectionsDialog::onSkipClicked()
{
    done(Skip);
}

void PDFAppOcrCorrectionsDialog::onCompareClicked()
{
    done(Compare);
}

// -------------------------------------------------------------------------
// PDFAppOcrRerunCompareDialog
// -------------------------------------------------------------------------

PDFAppOcrRerunCompareDialog::PDFAppOcrRerunCompareDialog(const PDFOCRRerunCandidate& candidate, int position, int total, QWidget* parent) :
    BaseClass(candidate.target.kind == PDFOCRRerunTarget::Kind::Page ? PDFThemeIcons::Badge::Warning : PDFThemeIcons::Badge::Information,
              true, getTitle(candidate), getText(candidate, position, total), WIDTH, parent)
{
    setObjectName(QStringLiteral("ocrRerunCompareDialog"));
    addContent(createDifferences(candidate));

    // Frames 78 / 80: "Replace" Secondary, "Keep Current" Primary, both at the trailing edge
    m_replaceButton = addActionButton(tr("Replace"), false, false);
    m_replaceButton->setObjectName(QStringLiteral("ocrRerunCompareReplace"));
    m_replaceButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("replace")));
    m_keepButton = addActionButton(tr("Keep Current"), true, false);
    m_keepButton->setObjectName(QStringLiteral("ocrRerunCompareKeep"));

    connect(m_replaceButton.data(), &QPushButton::clicked, this, &PDFAppOcrRerunCompareDialog::onReplaceClicked);
    connect(m_keepButton.data(), &QPushButton::clicked, this, &PDFAppOcrRerunCompareDialog::reject);
}

PDFAppOcrRerunCompareDialog::~PDFAppOcrRerunCompareDialog()
{

}

QString PDFAppOcrRerunCompareDialog::getTitle(const PDFOCRRerunCandidate& candidate)
{
    switch (candidate.target.kind)
    {
        case PDFOCRRerunTarget::Kind::Word:
            return tr("Replace the word “%1” with the new recognition?").arg(PDFAppOcrRerunHelper::nameWord(candidate.currentText));

        case PDFOCRRerunTarget::Kind::Line:
            // Frame 78: "Replace line 1 of block 3 with the new recognition?"
            return tr("Replace line %1 of block %2 with the new recognition?").arg(PDFAppLocale::formatNumber(candidate.lineNumber), PDFAppLocale::formatNumber(candidate.blockNumber));

        case PDFOCRRerunTarget::Kind::Page:
            // Frame 80
            return tr("Replace the corrected text of page %1?").arg(PDFAppOcrRerunHelper::formatPage(candidate.target.pageIndex));

        case PDFOCRRerunTarget::Kind::Region:
            // Stage O4 (no frame of its own: the comparison of frame 78 for a region)
            return tr("Replace the text of the region with the new recognition?");

        case PDFOCRRerunTarget::Kind::None:
            break;
    }
    return tr("Replace the text with the new recognition?");
}

QString PDFAppOcrRerunCompareDialog::getText(const PDFOCRRerunCandidate& candidate, int position, int total)
{
    const bool isSame = candidate.comparison.changedWords == 0;
    const QString undoText = tr("The replacement can be undone.");
    switch (candidate.target.kind)
    {
        case PDFOCRRerunTarget::Kind::Word:
            return (isSame ? tr("The word was recognized again with the same text.") : tr("The word was recognized again.")) + QChar(' ') + undoText;

        case PDFOCRRerunTarget::Kind::Line:
            // Frame 78: "The line was recognized again. The replacement can be undone."
            return (isSame ? tr("The line was recognized again with the same text.") : tr("The line was recognized again.")) + QChar(' ') + undoText;

        case PDFOCRRerunTarget::Kind::Page:
        {
            // Frame 80: "Page 1 of 3 · The new recognition differs from the current text. The replacement can be undone."
            const QString text = (isSame ? tr("The new recognition is the same as the current text.") : tr("The new recognition differs from the current text.")) + QChar(' ') + undoText;
            if (position > 0 && total > 0)
            {
                return tr("Page %1 of %2").arg(PDFAppLocale::formatNumber(position), PDFAppLocale::formatNumber(total)) + QStringLiteral(" · ") + text;
            }
            return text;
        }

        case PDFOCRRerunTarget::Kind::Region:
            return (isSame ? tr("The region was recognized again with the same text.") : tr("The region was recognized again.")) + QChar(' ') + undoText;

        case PDFOCRRerunTarget::Kind::None:
            break;
    }
    return undoText;
}

QString PDFAppOcrRerunCompareDialog::getDifferencesText(const PDFOCRRerunComparison& comparison)
{
    const int words = comparison.changedWords;
    const int lost = comparison.lostCorrections;
    const int reviewed = comparison.lostReviews;
    if (words <= 0 && lost <= 0 && reviewed <= 0)
    {
        return tr("None");
    }

    // Frame 80: "3 words · 1 manual correction would be lost"; R11a-7: the decided words whose review the
    // replacement drops ("12 reviewed words would be reviewed again")
    QString text = words <= 0 ? tr("None") : (words == 1 ? tr("%Ln word", nullptr, words) : tr("%Ln words", nullptr, words));
    if (lost > 0)
    {
        text += QStringLiteral(" · ") + (lost == 1 ? tr("%Ln manual correction would be lost", nullptr, lost) : tr("%Ln manual corrections would be lost", nullptr, lost));
    }
    if (reviewed > 0)
    {
        text += QStringLiteral(" · ") + (reviewed == 1 ? tr("1 reviewed word would be reviewed again") : tr("%Ln reviewed words would be reviewed again", nullptr, reviewed));
    }
    return text;
}

QString PDFAppOcrRerunCompareDialog::getLineCaption(const PDFOCRRerunLineDifference& line)
{
    if (line.blockNumber <= 0 || line.lineNumber <= 0)
    {
        return QString();
    }
    return tr("Block %1, line %2").arg(PDFAppLocale::formatNumber(line.blockNumber), PDFAppLocale::formatNumber(line.lineNumber));
}

std::pair<int, int> PDFAppOcrRerunCompareDialog::getShownRange(const std::vector<PDFOCRRerunToken>& tokens)
{
    const int count = PDFAppOcrRerunHelper::clampCount(tokens.size());
    int firstChanged = -1;
    int lastChanged = -1;
    for (int i = 0; i < count; ++i)
    {
        if (tokens[size_t(i)].isChanged)
        {
            if (firstChanged < 0)
            {
                firstChanged = i;
            }
            lastChanged = i;
        }
    }

    if (firstChanged < 0)
    {
        return std::make_pair(0, qMin(count, CONTEXT_BEFORE + CONTEXT_AFTER + 1));
    }

    const int first = qMax(0, firstChanged - CONTEXT_BEFORE);
    const int end = qMin(count, qMin(lastChanged + CONTEXT_AFTER + 1, first + MAXIMUM_SHOWN_WORDS));
    return std::make_pair(first, end);
}

QString PDFAppOcrRerunCompareDialog::getLineHtml(const std::vector<PDFOCRRerunToken>& tokens, bool isNew)
{
    // Every color is a token of the theme (the label draws a rich text with the colors of the text)
    const QString textColor = PDFStylePainter::color(PDFThemeColors::TextPrimary).name();
    const QString mutedColor = PDFStylePainter::color(PDFThemeColors::TextMuted).name();
    const QString changedColor = PDFStylePainter::color(isNew ? PDFThemeColors::AccentGreenBg : PDFThemeColors::AccentRedBg).name();
    const QString correctedColor = PDFStylePainter::color(PDFThemeColors::AccentBlueIcon).name();
    const QString ellipsis = QStringLiteral("<span style=\"color:%1\">%2</span>").arg(mutedColor, QString(QChar(0x2026)));

    const std::pair<int, int> range = getShownRange(tokens);
    QStringList parts;
    for (int i = range.first; i < range.second; ++i)
    {
        const PDFOCRRerunToken& token = tokens[size_t(i)];
        QString style = QStringLiteral("color:%1;").arg(token.isCorrected ? correctedColor : textColor);
        if (token.isCorrected)
        {
            style += QStringLiteral("font-weight:600;");
        }
        if (token.isChanged)
        {
            style += QStringLiteral("background-color:%1;").arg(changedColor);
        }
        parts << QStringLiteral("<span style=\"%1\">%2</span>").arg(style, token.text.toHtmlEscaped());
    }

    QString html = parts.join(QChar(' '));
    if (range.first > 0)
    {
        html = ellipsis + html;
    }
    if (range.second < int(tokens.size()))
    {
        html += ellipsis;
    }
    return html;
}

QString PDFAppOcrRerunCompareDialog::getLinePlainText(const std::vector<PDFOCRRerunToken>& tokens)
{
    const std::pair<int, int> range = getShownRange(tokens);
    QStringList parts;
    for (int i = range.first; i < range.second; ++i)
    {
        parts << tokens[size_t(i)].text;
    }

    QString text = parts.join(QChar(' '));
    if (range.first > 0)
    {
        text = QString(QChar(0x2026)) + text;
    }
    if (range.second < int(tokens.size()))
    {
        text += QChar(0x2026);
    }
    return text;
}

QWidget* PDFAppOcrRerunCompareDialog::createDifferences(const PDFOCRRerunCandidate& candidate)
{
    QWidget* content = new QWidget(this);
    content->setObjectName(QStringLiteral("ocrRerunDifferences"));
    QVBoxLayout* layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    // The facts: "Differences · 1 word"
    QFrame* facts = new QFrame(content);
    facts->setObjectName(QStringLiteral("ocrRerunFacts"));
    PDFWidgetStyleProperties::set(facts, PDFWidgetStyleProperties::NOTE);
    QVBoxLayout* factsLayout = new QVBoxLayout(facts);
    factsLayout->setContentsMargins(12, 4, 12, 4);
    PDFKeyValueList* list = new PDFKeyValueList(facts);
    list->setObjectName(QStringLiteral("ocrRerunFactList"));
    list->addRow(tr("Differences"), getDifferencesText(candidate.comparison));
    factsLayout->addWidget(list);
    layout->addWidget(facts);

    const std::vector<PDFOCRRerunLineDifference>& lines = candidate.comparison.lines;
    if (lines.empty())
    {
        return content;
    }

    // The box of the differences: per line its caption (a page), "Current" and "New"
    QFrame* box = new QFrame(content);
    box->setObjectName(QStringLiteral("ocrRerunDifferenceBox"));
    PDFWidgetStyleProperties::set(box, PDFWidgetStyleProperties::NOTE);
    QVBoxLayout* boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(12, 8, 12, 8);
    boxLayout->setSpacing(6);

    const bool isPage = candidate.target.kind == PDFOCRRerunTarget::Kind::Page;
    const int shown = qMin(MAXIMUM_SHOWN_LINES, int(lines.size()));
    for (int i = 0; i < shown; ++i)
    {
        const PDFOCRRerunLineDifference& line = lines[size_t(i)];
        const QString caption = getLineCaption(line);
        if (isPage && !caption.isEmpty())
        {
            boxLayout->addWidget(new PDFLabel(caption, PDFThemeFonts::Role::SmallSemiBold, PDFThemeColors::TextPrimary, box));
        }

        QGridLayout* grid = new QGridLayout();
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(2);
        const std::pair<QString, const std::vector<PDFOCRRerunToken>*> rows[2] = { { tr("Current"), &line.current }, { tr("New"), &line.recognized } };
        for (int row = 0; row < 2; ++row)
        {
            PDFLabel* label = new PDFLabel(rows[row].first, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, box);
            PDFLabel* text = new PDFLabel(box);
            text->setObjectName(row == 0 ? QStringLiteral("ocrRerunCurrent") : QStringLiteral("ocrRerunNew"));
            text->setFontRole(PDFThemeFonts::Role::Small);
            text->setTextFormat(Qt::RichText);
            text->setWordWrap(true);
            text->setText(getLineHtml(*rows[row].second, row == 1));
            text->setAccessibleName(rows[row].first);
            text->setAccessibleDescription(getLinePlainText(*rows[row].second));
            grid->addWidget(label, row, 0, Qt::AlignTop);
            grid->addWidget(text, row, 1);
        }
        grid->setColumnStretch(1, 1);
        boxLayout->addLayout(grid);
    }

    const int more = int(lines.size()) - shown + candidate.comparison.omittedLines;
    if (more > 0)
    {
        const QString moreText = more == 1 ? tr("… %Ln more line with differences", nullptr, more) : tr("… %Ln more lines with differences", nullptr, more);
        boxLayout->addWidget(new PDFLabel(moreText, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, box));
    }
    layout->addWidget(box);

    // Frame 80: the legend of a correction, which the replacement loses
    if (candidate.comparison.lostCorrections > 0)
    {
        QWidget* legend = new QWidget(content);
        legend->setObjectName(QStringLiteral("ocrRerunLegend"));
        QHBoxLayout* legendLayout = new QHBoxLayout(legend);
        legendLayout->setContentsMargins(0, 0, 0, 0);
        legendLayout->setSpacing(6);
        QLabel* icon = new QLabel(legend);
        icon->setPixmap(PDFThemeIcons::getIcon(QStringLiteral("edit")).pixmap(16, 16));
        legendLayout->addWidget(icon, 0, Qt::AlignTop);
        PDFLabel* legendText = new PDFLabel(tr("Corrected by hand – replacing it with the new recognition loses the correction."), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, legend);
        legendText->setWordWrap(true);
        legendLayout->addWidget(legendText, 1);
        layout->addWidget(legend);
    }

    return content;
}

void PDFAppOcrRerunCompareDialog::onReplaceClicked()
{
    done(Replace);
}

// -------------------------------------------------------------------------
// PDFAppOcrRerunPart
// -------------------------------------------------------------------------

PDFAppOcrRerunPart::PDFAppOcrRerunPart(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QLatin1String(OBJECT_NAME));

    // The rerun and the cursor are children of the workspace, outside of the subtree of the part
    if (workspace)
    {
        if (PDFOCRRerun* rerun = workspace->getRerun())
        {
            PDFDeferredDeletion::connect(rerun, &PDFOCRRerun::candidateReady, this, &PDFAppOcrRerunPart::onCandidateReady);
        }
        if (PDFOCRReviewCursor* cursor = workspace->getReviewCursor())
        {
            PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::currentWordChanged, this, &PDFAppOcrRerunPart::onCurrentWordChanged);
        }
    }
}

PDFAppOcrRerunPart::~PDFAppOcrRerunPart()
{
    // Nothing of the workspace is touched: the rerun and the state may be gone already
}

PDFAppOcrRerunPart* PDFAppOcrRerunPart::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrRerunPart* part = workspace->findChild<PDFAppOcrRerunPart*>(QLatin1String(OBJECT_NAME), Qt::FindDirectChildrenOnly);
    return part ? part : new PDFAppOcrRerunPart(workspace);
}

void PDFAppOcrRerunPart::registerPart()
{
    PDFAppOcrContributions::addMoreItem(PDFAppOcrMoreGroup::Word, std::make_shared<PDFAppOcrRerunMenuItem>());
    PDFAppOcrContributions::addTool(std::make_shared<PDFAppOcrRerunTool>());

    // Stage O4: "Recognize the region again" at the menu of a region and in the group LINE of "More"
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::Region, std::make_shared<PDFAppOcrRegionRerunMenuItem>(false));
    PDFAppOcrContributions::addMoreItem(PDFAppOcrMoreGroup::Line, std::make_shared<PDFAppOcrRegionRerunMenuItem>(true));
}

void PDFAppOcrRerunPart::onRegionMenuTriggered()
{
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    bool isPage = false;
    bool isRegion = false;
    const qlonglong pageIndex = action->property(PDFAppOcrRegionRerunMenuItem::PAGE_PROPERTY).toLongLong(&isPage);
    const int regionId = action->property(PDFAppOcrRegionRerunMenuItem::REGION_PROPERTY).toInt(&isRegion);
    if (!isPage || !isRegion)
    {
        return;
    }

    // Qt reads the menu after QAction::triggered: the rerun starts from the event loop
    m_queuedRegion = PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, PDFInteger(pageIndex), regionId };
    if (!m_isRegionQueued)
    {
        m_isRegionQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrRerunPart::onRegionStartQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrRerunPart::onRegionStartQueued()
{
    m_isRegionQueued = false;
    if (!PDFDeferredDeletion::isRetired(this))
    {
        // The last call: a refusal is shown by startRerun
        startRerun(m_queuedRegion);
    }
}

void PDFAppOcrRerunPart::setReviewPage(QWidget* reviewPage)
{
    m_reviewPage = reviewPage;
}

void PDFAppOcrRerunPart::setDialogParent(QWidget* widget)
{
    m_dialogParent = widget;
}

QWidget* PDFAppOcrRerunPart::getDialogParent() const
{
    if (m_reviewPage)
    {
        return m_reviewPage->window();
    }
    return m_dialogParent ? m_dialogParent->window() : nullptr;
}

PDFOCRRerun* PDFAppOcrRerunPart::getRerun() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() && !PDFDeferredDeletion::isRetired(this) ? workspace->getRerun() : nullptr;
}

QString PDFAppOcrRerunPart::getRunningTitle()
{
    return tr("Recognizing the selected area again");
}

QString PDFAppOcrRerunPart::getRunningText(PDFInteger pageIndex)
{
    return tr("Page %1 · the current text stays until you choose.").arg(PDFAppOcrRerunHelper::formatPage(pageIndex));
}

QString PDFAppOcrRerunPart::getNothingFoundTitle()
{
    // Frame 79
    return tr("No text found in the selected area");
}

QString PDFAppOcrRerunPart::getNothingFoundText(const PDFOCRRerunCandidate& candidate)
{
    // Frame 79: "The previous text of the word “deve1oped” is kept."
    if (candidate.target.kind == PDFOCRRerunTarget::Kind::Word)
    {
        return tr("The previous text of the word “%1” is kept.").arg(PDFAppOcrRerunHelper::nameWord(candidate.currentText));
    }
    if (candidate.target.kind == PDFOCRRerunTarget::Kind::Page)
    {
        return tr("The new recognition of page %1 found no text. The previous text is kept.").arg(PDFAppOcrRerunHelper::formatPage(candidate.target.pageIndex));
    }
    if (candidate.target.kind == PDFOCRRerunTarget::Kind::Region)
    {
        return tr("The previous text of the region is kept.");
    }
    return tr("The previous text of the line is kept.");
}

QString PDFAppOcrRerunPart::getNothingFoundStatus(PDFInteger pageIndex)
{
    // Frame 79: "Page 3: no text was found in the selected area – the previous result is kept"
    return tr("Page %1: no text was found in the selected area – the previous result is kept").arg(PDFAppOcrRerunHelper::formatPage(pageIndex));
}

QString PDFAppOcrRerunPart::getFailedTitle()
{
    return tr("The text was not recognized again");
}

void PDFAppOcrRerunPart::showRefusal(const PDFOCRPartOutcome& outcome)
{
    // As the commands of O2: a refusal is a transient message of the host of the tool (the last call)
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppToolHost* host = workspace && !workspace->isShutDown() ? PDFAppOcrPageCommands::getHost(workspace) : nullptr;
    if (host && !outcome.isDone() && !outcome.reason.isEmpty())
    {
        host->showTransientMessage(outcome.reason);
    }
}

void PDFAppOcrRerunPart::setStatusText(const QString& text)
{
    if (m_statusText != text)
    {
        m_statusText = text;
        Q_EMIT statusTextChanged();
    }
}

PDFAppToolCallout* PDFAppOcrRerunPart::createCallout(PDFAccentHue hue, const QString& iconName, const QString& title, const QString& text)
{
    QWidget* slot = PDFAppOcrContributions::getReviewSlot(m_reviewPage.data());
    if (!slot)
    {
        return nullptr;
    }

    PDFAppToolCallout* callout = new PDFAppToolCallout(hue, iconName, title, text, slot);
    callout->setAccessibleName(title);
    callout->setAccessibleDescription(text);
    return callout;
}

void PDFAppOcrRerunPart::setCard(QWidget* card)
{
    // The old card goes from the event loop: it may be the sender of the signal running now (Stop)
    if (QWidget* oldCard = m_card.data())
    {
        m_card = nullptr;
        m_stopButton = nullptr;
        PDFDeferredDeletion::retireLater(oldCard);
    }

    if (card)
    {
        m_card = card;
        if (QWidget* slot = card->parentWidget())
        {
            if (QBoxLayout* layout = qobject_cast<QBoxLayout*>(slot->layout()))
            {
                layout->addWidget(card);
            }
        }
        card->show();
    }
}

QDialog* PDFAppOcrRerunPart::askRerun(PDFInteger pageIndex, int wordId)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRRerun* rerun = getRerun();
    if (!workspace || !rerun)
    {
        return nullptr;
    }
    if (m_dialog)
    {
        return m_dialog.data();
    }

    // The guard first: a refusal is shown, nothing opens
    PDFOCRPartOutcome guard = PDFOCRReviewEdits(workspace->getState()).getPageEditGuard(pageIndex);
    if (guard.isDone() && (rerun->isRunning() || workspace->getState()->getActivity() != PDFOCRActivity::None))
    {
        guard = PDFOCRPartOutcome::refused(PDFOCRRerun::getBusyText());
    }
    const PDFOCRPageResult* page = workspace->getState()->getSession()->getPage(pageIndex);
    if (guard.isDone() && (!page || !page->findWord(wordId)))
    {
        guard = PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText());
    }
    if (!guard.isDone())
    {
        showRefusal(guard);
        return nullptr;
    }

    PDFAppOcrRerunWhatDialog* dialog = new PDFAppOcrRerunWhatDialog(pageIndex, getDialogParent());

    // Parented to the window, the question belongs to the part: its end closes the question unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    m_askPage = pageIndex;
    m_askWord = wordId;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrRerunPart::onWhatAnswered))
    {
        answer->setDeleteDialog(true);
    }
    return dialog;
}

void PDFAppOcrRerunPart::onWhatAnswered(int code)
{
    m_dialog = nullptr;
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFOCRRerunTarget target;
    target.pageIndex = m_askPage;
    if (code == PDFAppOcrRerunWhatDialog::Word)
    {
        target.kind = PDFOCRRerunTarget::Kind::Word;
        target.id = m_askWord;
    }
    else if (code == PDFAppOcrRerunWhatDialog::Line)
    {
        // The line of the word as it is now
        const PDFOCRPageResult* page = workspace->getState()->getSession()->getPage(m_askPage);
        const PDFOCRLine* line = page ? page->findLineOfWord(m_askWord) : nullptr;
        if (!line)
        {
            showRefusal(PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText()));
            return;
        }
        target.kind = PDFOCRRerunTarget::Kind::Line;
        target.id = line->id;
    }
    else
    {
        return;
    }

    // The last call
    startRerun(target);
}

PDFOCRPartOutcome PDFAppOcrRerunPart::startRerun(const PDFOCRRerunTarget& target)
{
    PDFOCRRerun* rerun = getRerun();
    if (!rerun)
    {
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    // The start runs slots of the state: this is checked after it
    QPointer<PDFAppOcrRerunPart> self(this);
    const PDFOCRPartOutcome outcome = rerun->start(target);
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return outcome;
    }

    if (!outcome.isDone())
    {
        showRefusal(outcome);
        return outcome;
    }

    if (target.kind != PDFOCRRerunTarget::Kind::Page)
    {
        // The running state: the card with Stop in the slot of the review page
        updateRunningCard();
        setStatusText(tr("Page %1: recognizing the selected area again").arg(PDFAppOcrRerunHelper::formatPage(target.pageIndex)));
    }
    return outcome;
}

void PDFAppOcrRerunPart::updateRunningCard()
{
    PDFOCRRerun* rerun = getRerun();
    if (!rerun || !rerun->isRunning() || rerun->getTarget().kind == PDFOCRRerunTarget::Kind::Page)
    {
        return;
    }

    // The card with Stop in the slot of the review page of now (a panel built again has a new slot)
    const PDFInteger pageIndex = rerun->getTarget().pageIndex;
    if (PDFAppToolCallout* card = createCallout(PDFAccentHue::Blue, QStringLiteral("play"), getRunningTitle(), getRunningText(pageIndex)))
    {
        card->setObjectName(QStringLiteral("ocrRerunRunningCard"));
        QPushButton* stopButton = PDFAppPageWidgets::createButton(tr("Stop"), QStringLiteral("stop"), false, card);
        stopButton->setObjectName(QStringLiteral("ocrRerunStop"));
        stopButton->setAccessibleName(stopButton->text());
        card->getBodyLayout()->addWidget(stopButton, 0, Qt::AlignLeading);

        // The button is in the panel, outside of the subtree of the part
        PDFDeferredDeletion::connect(stopButton, &QPushButton::clicked, this, &PDFAppOcrRerunPart::onStopClicked);
        setCard(card);
        m_stopButton = stopButton;
    }
}

QString PDFAppOcrRerunPart::getSameTextStatus(int pages)
{
    return pages == 1 ? tr("1 page was recognized with the same text") : tr("%Ln pages were recognized with the same text", nullptr, pages);
}

void PDFAppOcrRerunPart::stopRerun()
{
    if (PDFOCRRerun* rerun = getRerun())
    {
        rerun->stop();
    }
}

void PDFAppOcrRerunPart::onStopClicked()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        // The last call: the end of the rerun may replace the card (it goes from the event loop)
        stopRerun();
    }
}

int PDFAppOcrRerunPart::startCompare()
{
    PDFOCRRerun* rerun = getRerun();
    if (!rerun || m_isComparing || m_dialog || rerun->isRunning())
    {
        return 0;
    }

    // B1: a page whose new recognition is the same text is skipped without a question (its candidate dropped,
    // nothing replaced, no undo step); "Page 1 of N" counts only the pages asked. Bounded by the pages of the
    // sequence, each compared once here (linear in its words, PDFOCRRerun::compare).
    m_comparePages.clear();
    m_comparePosition = 0;
    m_sameTextPages = 0;
    for (const PDFInteger pageIndex : rerun->getComparePages())
    {
        const PDFOCRRerunCandidate candidate = rerun->comparePage(pageIndex);
        if (candidate.result == PDFOCRRerunCandidate::Result::Found && PDFOCRRerun::isSameText(candidate.comparison))
        {
            rerun->dropPageCandidate(pageIndex);
            ++m_sameTextPages;
            continue;
        }
        m_comparePages.push_back(pageIndex);
    }

    const int count = int(m_comparePages.size());
    if (count == 0)
    {
        // Every page had the same text: no dialog at all, the status says it (the last call)
        if (m_sameTextPages > 0)
        {
            QPointer<PDFAppOcrRerunPart> self(this);
            setStatusText(getSameTextStatus(m_sameTextPages));
            if (self)
            {
                Q_EMIT compareFinished();
            }
        }
        return 0;
    }

    m_isComparing = true;
    setCard(nullptr);
    compareNext();
    return count;
}

void PDFAppOcrRerunPart::compareNext()
{
    PDFOCRRerun* rerun = getRerun();
    if (!m_isComparing)
    {
        return;
    }

    // One page after another (bounded by the pages of the sequence): a page the rerun refuses keeps
    // its candidate and is named, the next one is tried
    while (rerun && m_comparePosition < int(m_comparePages.size()))
    {
        const PDFInteger pageIndex = m_comparePages[size_t(m_comparePosition)];
        ++m_comparePosition;

        QPointer<PDFAppOcrRerunPart> self(this);
        const PDFOCRPartOutcome outcome = rerun->start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, pageIndex, 0 });
        if (!self || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        if (outcome.isDone())
        {
            // candidateReady comes from the event loop
            return;
        }
        showRefusal(outcome);
        rerun = getRerun();
    }

    m_isComparing = false;
    m_comparePosition = 0;
    m_comparePages.clear();

    // B1: the pages skipped for the same text are told at the end of the sequence
    QPointer<PDFAppOcrRerunPart> self(this);
    if (m_sameTextPages > 0)
    {
        setStatusText(getSameTextStatus(m_sameTextPages));
    }
    if (self)
    {
        Q_EMIT compareFinished();
    }
}

void PDFAppOcrRerunPart::onCandidateReady()
{
    PDFOCRRerun* rerun = getRerun();
    if (!rerun)
    {
        return;
    }

    const PDFOCRRerunCandidate candidate = rerun->getCandidate();
    const bool isPage = candidate.target.kind == PDFOCRRerunTarget::Kind::Page;
    m_stopButton = nullptr;

    switch (candidate.result)
    {
        case PDFOCRRerunCandidate::Result::Found:
        {
            setCard(nullptr);
            if (m_dialog)
            {
                // A dialog of the part is open: the candidate waits (the rerun keeps it)
                return;
            }

            // B1: a page with the same text is no question (also when it became equal after the start of the sequence)
            if (isPage && m_isComparing && PDFOCRRerun::isSameText(candidate.comparison))
            {
                QPointer<PDFAppOcrRerunPart> self(this);
                rerun->applyCandidate(false);
                if (self && !PDFDeferredDeletion::isRetired(this))
                {
                    ++m_sameTextPages;
                    compareNext();
                }
                return;
            }

            PDFAppOcrRerunCompareDialog* dialog = new PDFAppOcrRerunCompareDialog(candidate, isPage ? m_comparePosition : 0, isPage ? getCompareTotal() : 0, getDialogParent());
            PDFDeferredDeletion::setOwner(dialog, this);
            m_dialog = dialog;
            if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrRerunPart::onCompareAnswered))
            {
                answer->setDeleteDialog(true);
            }
            return;
        }

        case PDFOCRRerunCandidate::Result::NothingFound:
        {
            // Frame 79: the blue callout in the slot of the review page
            PDFAppToolCallout* card = createCallout(PDFAccentHue::Blue, QStringLiteral("info"), getNothingFoundTitle(), getNothingFoundText(candidate));
            if (card)
            {
                card->setObjectName(QStringLiteral("ocrRerunNothingFoundCard"));
            }
            setCard(card);
            QPointer<PDFAppOcrRerunPart> self(this);
            setStatusText(getNothingFoundStatus(candidate.target.pageIndex));
            if (self && isPage)
            {
                compareNext();
            }
            return;
        }

        case PDFOCRRerunCandidate::Result::Failed:
        case PDFOCRRerunCandidate::Result::None:
        {
            PDFAppToolCallout* card = nullptr;
            if (candidate.outcome.status != PDFOCRPartStatus::Canceled && !candidate.outcome.reason.isEmpty())
            {
                card = createCallout(PDFAccentHue::Red, QStringLiteral("alert-circle"), getFailedTitle(), candidate.outcome.reason);
                if (card)
                {
                    card->setObjectName(QStringLiteral("ocrRerunFailedCard"));
                }
            }
            setCard(card);
            QPointer<PDFAppOcrRerunPart> self(this);
            setStatusText(candidate.outcome.reason);
            if (self && isPage)
            {
                compareNext();
            }
            return;
        }
    }
}

void PDFAppOcrRerunPart::onCompareAnswered(int code)
{
    m_dialog = nullptr;
    PDFOCRRerun* rerun = getRerun();
    if (!rerun)
    {
        return;
    }

    // ONE undo step, or the candidate dropped; a refusal is shown (the current text stays)
    QPointer<PDFAppOcrRerunPart> self(this);
    const PDFOCRPartOutcome outcome = rerun->applyCandidate(code == PDFAppOcrRerunCompareDialog::Replace);
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (!outcome.isDone())
    {
        showRefusal(outcome);
    }

    // The next page of a comparison of pages (the last call)
    if (m_isComparing)
    {
        compareNext();
    }
}

void PDFAppOcrRerunPart::onCurrentWordChanged()
{
    // The card of the last end belongs to its word: another word closes it (a running card stays)
    PDFOCRRerun* rerun = getRerun();
    if (m_card && (!rerun || !rerun->isRunning()))
    {
        setCard(nullptr);
    }
}

void PDFAppOcrRerunPart::onMenuTriggered()
{
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    bool isPage = false;
    bool isWord = false;
    const qlonglong pageIndex = action->property(PDFAppOcrRerunMenuItem::PAGE_PROPERTY).toLongLong(&isPage);
    const int wordId = action->property(PDFAppOcrRerunMenuItem::WORD_PROPERTY).toInt(&isWord);
    if (isPage && isWord)
    {
        queueAsk(PDFInteger(pageIndex), wordId);
    }
}

void PDFAppOcrRerunPart::queueAsk(PDFInteger pageIndex, int wordId)
{
    // Qt reads the menu after QAction::triggered: the question opens from the event loop
    m_askPage = pageIndex;
    m_askWord = wordId;
    if (!m_isAskQueued)
    {
        m_isAskQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrRerunPart::onAskQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrRerunPart::onAskQueued()
{
    m_isAskQueued = false;
    if (!PDFDeferredDeletion::isRetired(this))
    {
        askRerun(m_askPage, m_askWord);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrRerunMenuItem
// -------------------------------------------------------------------------

QString PDFAppOcrRerunMenuItem::getText()
{
    return tr("Recognize again…");
}

// -------------------------------------------------------------------------
// PDFAppOcrRegionRerunMenuItem
// -------------------------------------------------------------------------

QString PDFAppOcrRegionRerunMenuItem::getText()
{
    return tr("Recognize the region again");
}

QString PDFAppOcrRegionRerunMenuItem::getAfterRecognitionText()
{
    // Frame 25: the disabled item before the first result of the page
    return tr("Available after the recognition");
}

int PDFAppOcrRegionRerunMenuItem::getTargetRegion(PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target, bool isMoreItem)
{
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    const PDFOCRPageResult* page = state && target.pageIndex >= 0 ? state->getSession()->getPage(target.pageIndex) : nullptr;
    if (!page)
    {
        return 0;
    }

    if (!isMoreItem)
    {
        // The region of the menu, else the selected region of the canvas on the page of the target
        if (target.regionId > 0)
        {
            return target.regionId;
        }
        const PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(workspace);
        const PDFAppOcrRegionSelection selection = regions ? regions->getSelectedRegion() : PDFAppOcrRegionSelection();
        return selection.isValid() && selection.pageIndex == target.pageIndex ? selection.regionId : 0;
    }

    // "More": the region of the block of the line (of the word); bounded by the blocks of one page
    for (const PDFOCRBlock& block : page->blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            bool isTarget = target.lineId > 0 && line.id == target.lineId;
            for (size_t i = 0; !isTarget && target.wordId > 0 && i < line.words.size(); ++i)
            {
                isTarget = line.words[i].id == target.wordId;
            }
            if (isTarget)
            {
                return block.regionId >= 0 && page->findRegion(block.regionId) ? block.regionId : 0;
            }
        }
    }
    return 0;
}

QString PDFAppOcrRegionRerunMenuItem::getRefusal(PDFAppOcrWorkspace* workspace, PDFInteger pageIndex, int regionId)
{
    PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!state)
    {
        return getAfterRecognitionText();
    }

    // The guard of an edit; without a result of the page the text of frame 25
    const PDFOCRReviewEdits edits(state);
    if (edits.getPageEditRefusal(pageIndex) == PDFOCRPageEditRefusal::NoResult)
    {
        return getAfterRecognitionText();
    }
    const PDFOCRPartOutcome guard = edits.getPageEditGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard.reason;
    }

    const PDFOCRPageResult* page = state->getSession()->getPage(pageIndex);
    const PDFOCRRegion* region = page ? page->findRegion(regionId) : nullptr;
    if (!region)
    {
        return PDFOCRRerun::getNoRegionText();
    }
    if (region->type == PDFOCRRegionType::Exclude)
    {
        return PDFOCRRerun::getExcludedRegionText();
    }
    if (workspace->getRerun()->isRunning() || state->getActivity() != PDFOCRActivity::None)
    {
        return PDFOCRRerun::getBusyText();
    }
    return QString();
}

int PDFAppOcrRegionRerunMenuItem::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    PDFAppOcrRerunPart* part = PDFAppOcrRerunPart::get(workspace);
    const int regionId = getTargetRegion(workspace, target, m_isMoreItem);
    if (!menu || !part || regionId <= 0)
    {
        return 0;
    }

    // Disabled with the reason, never grayed silently (frame 25: "Available after the recognition")
    const QString refusal = getRefusal(workspace, target.pageIndex, regionId);
    QAction* action = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("play")), getText());
    action->setObjectName(QStringLiteral("ocrRegionRerunAction"));
    action->setProperty(PAGE_PROPERTY, qlonglong(target.pageIndex));
    action->setProperty(REGION_PROPERTY, regionId);
    action->setEnabled(refusal.isEmpty());
    if (!refusal.isEmpty())
    {
        action->setToolTip(refusal);
        action->setStatusTip(refusal);
        menu->setToolTipsVisible(true);
    }

    // The action belongs to the menu, outside of the subtree of the part: a foreign sender
    PDFDeferredDeletion::connect(action, &QAction::triggered, part, &PDFAppOcrRerunPart::onRegionMenuTriggered);
    return 1;
}

int PDFAppOcrRerunMenuItem::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    if (!menu || target.wordId <= 0 || target.pageIndex < 0)
    {
        return 0;
    }

    PDFAppOcrRerunPart* part = PDFAppOcrRerunPart::get(workspace);
    PDFOCRRerun* rerun = part ? workspace->getRerun() : nullptr;
    if (!rerun)
    {
        return 0;
    }

    // Disabled with the reason, never grayed silently
    PDFOCRPartOutcome guard = PDFOCRReviewEdits(workspace->getState()).getPageEditGuard(target.pageIndex);
    if (guard.isDone() && (rerun->isRunning() || workspace->getState()->getActivity() != PDFOCRActivity::None))
    {
        guard = PDFOCRPartOutcome::refused(PDFOCRRerun::getBusyText());
    }

    QAction* action = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("play")), getText());
    action->setObjectName(QStringLiteral("ocrRerunAction"));
    action->setProperty(PAGE_PROPERTY, qlonglong(target.pageIndex));
    action->setProperty(WORD_PROPERTY, target.wordId);
    action->setEnabled(guard.isDone());
    if (!guard.isDone())
    {
        action->setToolTip(guard.reason);
        action->setStatusTip(guard.reason);
        menu->setToolTipsVisible(true);
    }

    // The action belongs to the menu, outside of the subtree of the part: a foreign sender
    PDFDeferredDeletion::connect(action, &QAction::triggered, part, &PDFAppOcrRerunPart::onMenuTriggered);
    return 1;
}

// -------------------------------------------------------------------------
// PDFAppOcrRerunTool
// -------------------------------------------------------------------------

void PDFAppOcrRerunTool::attach(const PDFAppOcrToolParts& parts) const
{
    if (PDFAppOcrRerunPart* part = PDFAppOcrRerunPart::get(parts.workspace))
    {
        part->setDialogParent(parts.canvas);
        part->setReviewPage(parts.reviewPage);
    }
}

void PDFAppOcrRerunTool::attachPanel(const PDFAppOcrToolParts& parts) const
{
    if (PDFAppOcrRerunPart* part = PDFAppOcrRerunPart::get(parts.workspace))
    {
        part->setReviewPage(parts.reviewPage);

        // R11b-17: the new tab Review shows the running rerun with its Stop
        part->updateRunningCard();
    }
}

}   // namespace pdf

#include "moc_pdfappocrrerun.cpp"
