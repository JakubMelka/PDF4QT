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

#include "pdfappocrreviewpart.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrreviewcommands.h"
#include "pdfappocrreviewdelegate.h"
#include "pdfappocrreviewdialogs.h"
#include "pdfappocrreviewfield.h"
#include "pdfappocrreviewmodel.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrsnippet.h"
#include "pdfappocrworkspace.h"
#include "pdfapppagelayout.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentdelegates.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrregionedits.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfthemeiconengine.h"

#include <QBoxLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QStringList>
#include <QToolButton>

#include <cmath>
#include <set>
#include <initializer_list>
#include <limits>
#include <memory>

namespace pdf
{

/// Helpers of the part of the tab Review
class PDFAppOcrReviewPartHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrReviewPart)

public:
    PDFAppOcrReviewPartHelper() = delete;

    /// "61/100"
    static QString getScoreText(const PDFOCRConfidence& confidence)
    {
        return tr("%1/100").arg(PDFAppLocale::formatNumber(qint64(std::lround(*confidence.normalized))));
    }

    /// A row of Details: the key Regular 12 secondary, the value Regular 12 primary (frame 63)
    static PDFLabel* addDetailRow(QGridLayout* layout, const QString& key, const QString& objectName, QWidget* parent)
    {
        const int row = layout->rowCount();
        PDFLabel* keyLabel = new PDFLabel(key, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, parent);
        // The value shows a word, a language code, region names of a project: never rich text
        PDFLabel* value = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextPrimary, parent);
        value->setObjectName(objectName);
        value->setTextFormat(Qt::PlainText);
        value->setWordWrap(true);
        value->setAccessibleName(key);
        layout->addWidget(keyLabel, row, 0, Qt::AlignTop);
        layout->addWidget(value, row, 1);
        return value;
    }

    /// The key without its modifiers of the keypad
    static int getModifiers(const QKeyEvent* event)
    {
        return int(event->modifiers() & ~Qt::KeypadModifier);
    }

    static bool isEnter(const QKeyEvent* event)
    {
        return event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    }
};

PDFAppOcrReviewPart::PDFAppOcrReviewPart(PDFAppOcrWorkspace* workspace, QWidget* parent, PDFAppOcrCanvasPart* canvas) :
    BaseClass(parent),
    m_workspace(workspace),
    m_cursor(workspace ? workspace->getReviewCursor() : nullptr),
    m_canvas(canvas)
{
    setObjectName(QLatin1String(PART_NAME));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);

    // Frame 59: the title of the tab (12, muted)
    m_title = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_title->setObjectName(QStringLiteral("ocrReviewTitle"));
    m_title->setTextFormat(Qt::PlainText);
    layout->addWidget(m_title);

    // "Show" with the list of the filters (frame 61)
    QWidget* showRow = new QWidget(this);
    QHBoxLayout* showLayout = new QHBoxLayout(showRow);
    showLayout->setContentsMargins(0, 0, 0, 0);
    showLayout->setSpacing(PDFAppToolPanelBuilder::LABEL_GAP * 2);
    PDFLabel* showLabel = new PDFLabel(tr("Show"), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, showRow);
    showLayout->addWidget(showLabel);
    m_showList = new PDFAppOcrChoiceBox(QStringLiteral("ocrReviewShow"), SHOW_LIST_WIDTH, showRow);
    m_showList->setAccessibleName(tr("Show"));
    showLabel->setBuddy(m_showList);
    showLayout->addWidget(m_showList, 1);
    layout->addWidget(showRow);

    // The tree (a child: its model, its delegate and the relay are children of the part)
    m_model = new PDFAppOcrReviewModel(workspace, this);
    PDFTreeView* tree = new PDFTreeView(this);
    tree->setObjectName(QStringLiteral("ocrReviewTree"));
    tree->setAccessibleName(tr("Words of the review"));
    tree->setModel(m_model);
    tree->setItemDelegate(new PDFAppOcrReviewDelegate(tree));
    tree->setUniformRowHeights(true);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    tree->setExpandsOnDoubleClick(true);
    tree->setFixedHeight(TREE_HEIGHT);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(PDFAppOcrReviewModel::TextColumn, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(PDFAppOcrReviewModel::ConfidenceColumn, QHeaderView::Fixed);
    tree->header()->setSectionResizeMode(PDFAppOcrReviewModel::StateColumn, QHeaderView::Fixed);
    tree->header()->resizeSection(PDFAppOcrReviewModel::ConfidenceColumn, CONFIDENCE_WIDTH);
    tree->header()->resizeSection(PDFAppOcrReviewModel::StateColumn, STATE_WIDTH);
    m_tree = tree;
    layout->addWidget(tree);

    // The text of an empty tree (frame 82) inside of the viewport
    m_emptyLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, tree->viewport());
    m_emptyLabel->setObjectName(QStringLiteral("ocrReviewEmpty"));
    m_emptyLabel->setTextFormat(Qt::PlainText);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    QVBoxLayout* viewportLayout = new QVBoxLayout(tree->viewport());
    viewportLayout->setContentsMargins(12, 12, 12, 12);
    viewportLayout->addWidget(m_emptyLabel, 0, Qt::AlignTop);
    viewportLayout->addStretch(1);

    // The numbers of the current page (frame 59)
    m_stats = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_stats->setObjectName(QStringLiteral("ocrReviewStats"));
    m_stats->setTextFormat(Qt::PlainText);
    m_stats->setWordWrap(true);
    layout->addWidget(m_stats);

    // Stage O4, frame 62: the warning row of the regions of the page without text (amber, alert-triangle)
    m_regionWarning = new QWidget(this);
    m_regionWarning->setObjectName(QStringLiteral("ocrReviewRegionWarning"));
    QHBoxLayout* warningLayout = new QHBoxLayout(m_regionWarning);
    warningLayout->setContentsMargins(0, 0, 0, 0);
    warningLayout->setSpacing(6);
    QToolButton* warningIcon = new QToolButton(m_regionWarning);
    warningIcon->setIcon(PDFThemeIcons::getIcon(QStringLiteral("alert-triangle")));
    warningIcon->setAutoRaise(true);
    warningIcon->setFocusPolicy(Qt::NoFocus);
    warningIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
    warningLayout->addWidget(warningIcon, 0, Qt::AlignTop);
    m_regionWarningText = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::AccentAmberIcon, m_regionWarning);
    m_regionWarningText->setObjectName(QStringLiteral("ocrReviewRegionWarningText"));
    m_regionWarningText->setTextFormat(Qt::PlainText);
    m_regionWarningText->setWordWrap(true);
    warningLayout->addWidget(m_regionWarningText, 1);
    layout->addWidget(m_regionWarning);
    m_regionWarning->hide();

    // "Statistics" of the page, collapsed (frames 59, 74)
    createStatistics();

    // "Selected word": the card of the word
    layout->addWidget(new PDFAppToolSectionHeader(tr("Selected word"), QString(), this));
    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrReviewWordCard"));
    card->setFieldSpacing();
    layout->addWidget(card);
    createWordCard(card);
    createButtons();

    // The page of the tab can be higher than its content: the rest of the height stays under the content (the
    // rows keep their places, as in the tab Find)
    layout->addStretch(1);

    // The view and its children: plain connections; the choice of a row from the event loop
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(tree, this);
    connect(relay, &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppOcrReviewPart::onTreeCurrentChanged);
    connect(tree, &QTreeView::collapsed, this, &PDFAppOcrReviewPart::onTreeCollapsed);
    connect(tree, &QWidget::customContextMenuRequested, this, &PDFAppOcrReviewPart::onContextMenuRequested);
    connect(m_model, &PDFAppOcrReviewModel::rowsUpdated, this, &PDFAppOcrReviewPart::onRowsUpdated, Qt::QueuedConnection);
    connect(m_model, &QAbstractItemModel::modelAboutToBeReset, this, &PDFAppOcrReviewPart::onModelAboutToBeReset);
    connect(m_model, &QAbstractItemModel::modelReset, this, &PDFAppOcrReviewPart::onModelReset);
    connect(m_showList.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrReviewPart::onShowChosen);

    // The image of the current word is cut from the images the canvas has (B3); the canvas is outside of the subtree
    m_snippets = new PDFOCRCanvasSnippets(this);
    connect(m_snippets, &PDFOCRCanvasSnippets::snippetReady, this, &PDFAppOcrReviewPart::onSnippetReady);
    if (canvas)
    {
        for (const PDFOCRCanvasImageRequest::Kind kind : { PDFOCRCanvasImageRequest::Kind::Original, PDFOCRCanvasImageRequest::Kind::Working })
        {
            if (PDFOCRCanvasImages* images = canvas->getImages(kind))
            {
                PDFDeferredDeletion::connect(images, &PDFOCRCanvasImages::imageReady, this, &PDFAppOcrReviewPart::onCanvasImageReady);
            }
        }
    }

    // The keys of the review in the tree, the fields and the buttons (children of the part)
    for (QWidget* widget : std::initializer_list<QWidget*>{ tree, m_textField.data(), m_lineField.data(), m_confirmButton.data(), m_previousButton.data(),
                                                             m_skipButton.data(), m_notTextButton.data(), m_moreButton.data() })
    {
        widget->installEventFilter(this);
    }

    // The workspace, its cursor and the commands of "More" are outside of the subtree
    if (PDFOCRReviewCursor* cursor = getCursor())
    {
        PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::reviewChanged, this, &PDFAppOcrReviewPart::onReviewChanged);
        PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::filterChanged, this, &PDFAppOcrReviewPart::onFilterChanged);
        PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::currentWordChanged, this, &PDFAppOcrReviewPart::onCurrentWordChanged);
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrReviewPart::onCurrentPageChanged);

        // The guard of a page changes without a change of the words: a page in work, an apply, a stop
        PDFOCRDocumentState* state = workspace->getState();
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrReviewPart::onGuardChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrReviewPart::onGuardChanged);
        if (PDFAppOcrReviewCommands* commands = PDFAppOcrReviewCommands::get(workspace))
        {
            PDFDeferredDeletion::connect(commands, &PDFAppOcrReviewCommands::refused, this, &PDFAppOcrReviewPart::onCommandsRefused);
        }
    }

    updateShowList();
    updateTexts();
    updateWord();
    updateCompleteCard();
    selectCurrentWord(true);
}

PDFAppOcrReviewPart::~PDFAppOcrReviewPart()
{

}

PDFTreeView* PDFAppOcrReviewPart::getTree() const
{
    return m_tree.data();
}

PDFAppOcrChoiceBox* PDFAppOcrReviewPart::getShowList() const
{
    return m_showList.data();
}

PDFLabel* PDFAppOcrReviewPart::getTitleLabel() const
{
    return m_title.data();
}

PDFLabel* PDFAppOcrReviewPart::getEmptyLabel() const
{
    return m_emptyLabel.data();
}

PDFLabel* PDFAppOcrReviewPart::getStatsLabel() const
{
    return m_stats.data();
}

PDFAppOcrReviewField* PDFAppOcrReviewPart::getTextField() const
{
    return m_textField.data();
}

PDFAppOcrReviewField* PDFAppOcrReviewPart::getLineField() const
{
    return m_lineField.data();
}

PDFLabel* PDFAppOcrReviewPart::getInfoLabel() const
{
    return m_info.data();
}

PDFLabel* PDFAppOcrReviewPart::getNoticeLabel() const
{
    return m_notice.data();
}

QDialog* PDFAppOcrReviewPart::getDeleteLineQuestion() const
{
    return m_deleteQuestion.data();
}

PDFAppToolCallout* PDFAppOcrReviewPart::getCompleteCard() const
{
    return m_completeCard.data();
}

PDFAppOcrWordSnippetView* PDFAppOcrReviewPart::getSnippetView() const
{
    return m_snippetView.data();
}

QString PDFAppOcrReviewPart::getStatisticsText(const QString& key) const
{
    const std::pair<QString, PDFLabel*> rows[] = { { QStringLiteral("Mean confidence"), m_statisticsMean.data() },
                                                    { QStringLiteral("Added by hand"), m_statisticsAdded.data() },
                                                    { QStringLiteral("Lines and blocks"), m_statisticsLines.data() },
                                                    { QStringLiteral("Regions without text"), m_statisticsRegions.data() } };
    for (const auto& [name, label] : rows)
    {
        if (name == key && label)
        {
            return label->text();
        }
    }
    return QString();
}

void PDFAppOcrReviewPart::createStatistics()
{
    // Frame 74: the chevron button "Statistics", under it the rows (key secondary, value primary) and the hint
    m_statisticsButton = new QToolButton(this);
    m_statisticsButton->setObjectName(QStringLiteral("ocrReviewStatisticsButton"));
    m_statisticsButton->setText(tr("Statistics"));
    m_statisticsButton->setAccessibleName(tr("Statistics"));
    m_statisticsButton->setCheckable(true);
    m_statisticsButton->setAutoRaise(true);
    m_statisticsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_statisticsButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("chevron-right")));
    layout()->addWidget(m_statisticsButton);

    m_statistics = new QWidget(this);
    m_statistics->setObjectName(QStringLiteral("ocrReviewStatistics"));
    QVBoxLayout* statisticsLayout = new QVBoxLayout(m_statistics);
    statisticsLayout->setContentsMargins(PDFAppToolCard::FIELD_ROW_GAP * 2, 0, 0, 0);
    statisticsLayout->setSpacing(PDFAppToolPanelBuilder::ACTION_GAP);
    QWidget* rows = new QWidget(m_statistics);
    QGridLayout* rowsLayout = new QGridLayout(rows);
    rowsLayout->setContentsMargins(0, 0, 0, 0);
    rowsLayout->setHorizontalSpacing(PDFAppToolCard::FIELD_ROW_GAP + 2);
    rowsLayout->setVerticalSpacing(PDFAppToolPanelBuilder::ACTION_GAP);
    rowsLayout->setColumnStretch(1, 1);
    m_statisticsMean = PDFAppOcrReviewPartHelper::addDetailRow(rowsLayout, tr("Mean confidence"), QStringLiteral("ocrReviewStatisticsMean"), rows);
    m_statisticsAdded = PDFAppOcrReviewPartHelper::addDetailRow(rowsLayout, tr("Added by hand"), QStringLiteral("ocrReviewStatisticsAdded"), rows);
    m_statisticsLines = PDFAppOcrReviewPartHelper::addDetailRow(rowsLayout, tr("Lines and blocks"), QStringLiteral("ocrReviewStatisticsLines"), rows);
    m_statisticsRegions = PDFAppOcrReviewPartHelper::addDetailRow(rowsLayout, tr("Regions without text"), QStringLiteral("ocrReviewStatisticsRegions"), rows);
    statisticsLayout->addWidget(rows);
    PDFLabel* hint = new PDFLabel(getStatisticsHint(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, m_statistics);
    hint->setObjectName(QStringLiteral("ocrReviewStatisticsHint"));
    hint->setWordWrap(true);
    statisticsLayout->addWidget(hint);
    m_statistics->hide();
    layout()->addWidget(m_statistics);

    // A child: a plain connection
    connect(m_statisticsButton.data(), &QToolButton::toggled, this, &PDFAppOcrReviewPart::onStatisticsToggled);
}

void PDFAppOcrReviewPart::onStatisticsToggled(bool isExpanded)
{
    m_statistics->setVisible(isExpanded);
    m_statisticsButton->setIcon(PDFThemeIcons::getIcon(isExpanded ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right")));
    updateStatistics();
}

void PDFAppOcrReviewPart::updateStatistics()
{
    // The page the canvas shows (as the numbers above the section); only while the section is open - nothing walks a
    // page for a closed section, and nothing walks more than the one page (linear in its words)
    const PDFOCRReviewCursor* cursor = getCursor();
    const PDFInteger pageIndex = cursor ? m_workspace->getCurrentPage() : -1;
    const PDFOCRPageResult* result = cursor && cursor->isReviewPage(pageIndex) ? m_workspace->getState()->getSession()->getPage(pageIndex) : nullptr;
    m_statisticsButton->setVisible(result != nullptr);
    if (!result)
    {
        m_statistics->hide();
        return;
    }
    m_statistics->setVisible(m_statisticsButton->isChecked());
    if (!m_statisticsButton->isChecked())
    {
        return;
    }

    // The mean of the word scores, the words typed by hand (Not text left out of neither: the words of the result),
    // the lines and the blocks, the regions of the page that got no block
    double scoreSum = 0.0;
    qint64 scoreCount = 0;
    qint64 manualCount = 0;
    qint64 lineCount = 0;
    for (const PDFOCRBlock& block : result->blocks)
    {
        lineCount += qint64(block.lines.size());
        for (const PDFOCRLine& line : block.lines)
        {
            for (const PDFOCRWord& word : line.words)
            {
                if (word.confidence.isAvailable())
                {
                    scoreSum += *word.confidence.normalized;
                    ++scoreCount;
                }
                if (word.textOrigin == PDFOCRTextOrigin::Manual)
                {
                    ++manualCount;
                }
            }
        }
    }
    m_statisticsMean->setText(getMeanConfidenceText(scoreCount > 0 ? std::optional<double>(scoreSum / double(scoreCount)) : std::nullopt));
    m_statisticsAdded->setText(getAddedByHandText(manualCount));
    m_statisticsLines->setText(getLinesAndBlocksText(lineCount, qint64(result->blocks.size())));

    // Stage O4: the regions without text with their names (frame 62)
    m_statisticsRegions->setText(getRegionsWithoutTextText(getRegionsWithoutText(*result)));
}

void PDFAppOcrReviewPart::updateSnippet()
{
    // One request per current word (B3): the area of the word in its line on its page and revision; a request for
    // another word supersedes the waiting one; the images of the canvas answer it (nothing is rendered for it)
    const PDFOCRPageResult* result = nullptr;
    const PDFOCRWord* word = getCurrentWord(&result);
    PDFAppOcrWordSnippetView* view = m_snippetView.data();
    if (!view || !m_snippets)
    {
        return;
    }

    if (!word || !word->quad.isValid())
    {
        m_snippets->cancel();
        view->clear();
        return;
    }

    const QRectF wordRect = word->quad.boundingRect();
    const QSize size = view->getRequestSize();
    PDFOCRCanvasSnippetRequest request;
    request.key = quint64(quint32(word->id));
    request.pageIndex = m_fieldWord.pageIndex;
    request.revision = m_workspace->getState()->getRevision();
    request.pageRect = PDFAppOcrWordSnippetView::getWordArea(wordRect, QSizeF(size));
    request.markRect = wordRect;
    request.maximumSize = size;
    if (!m_snippets->request(request).isDone())
    {
        view->clear();
        return;
    }

    if (m_snippets->getPendingRequest())
    {
        view->setSnippet(m_snippets->getSnippet());
        onCanvasImageReady();
    }
}

void PDFAppOcrReviewPart::onCanvasImageReady()
{
    // An image of the canvas: the waiting request of the image of the word may be cut from it now
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!canvas || !m_snippets || !getCursor() || !m_snippets->getPendingRequest() || PDFDeferredDeletion::isRetired(canvas))
    {
        return;
    }

    for (const PDFOCRCanvasImageRequest::Kind kind : { PDFOCRCanvasImageRequest::Kind::Original, PDFOCRCanvasImageRequest::Kind::Working })
    {
        const PDFOCRCanvasImages* images = canvas->getImages(kind);
        if (images && m_snippets->offer(images->getImage()))
        {
            break;
        }
    }
}

void PDFAppOcrReviewPart::onSnippetReady()
{
    if (m_snippetView && m_snippets)
    {
        m_snippetView->setSnippet(m_snippets->getSnippet());
    }
}

void PDFAppOcrReviewPart::onModelAboutToBeReset()
{
    // The pages the user had open (R11b-14): opened again after the reset (bounded by the loaded pages)
    m_expandedBeforeReset.clear();
    if (!m_tree)
    {
        return;
    }
    for (const PDFInteger pageIndex : m_model->getPages())
    {
        if (m_model->isPageLoaded(pageIndex) && m_tree->isExpanded(m_model->getPageRow(pageIndex)))
        {
            m_expandedBeforeReset.push_back(pageIndex);
        }
    }
}

void PDFAppOcrReviewPart::onModelReset()
{
    // The view of the reset is updated from the event loop (onRowsUpdated, queued)
    m_isAfterReset = true;
}

void PDFAppOcrReviewPart::createWordCard(QWidget* card)
{
    QVBoxLayout* cardLayout = static_cast<PDFAppToolCard*>(card)->getBodyLayout();

    // Frames 59, 63, 64: the image of the word in its line (an accent box around the word), the placeholder before
    m_snippetView = new PDFAppOcrWordSnippetView(PDFAppOcrWordSnippetView::WORD_HEIGHT, card);
    m_snippetView->setObjectName(QStringLiteral("ocrReviewSnippet"));
    m_snippetView->setAccessibleName(tr("Image of the word in its line"));
    cardLayout->addWidget(m_snippetView);

    m_textField = new PDFAppOcrReviewField(card);
    m_textField->setObjectName(QStringLiteral("ocrReviewText"));
    m_textField->setMaxLength(PDFOCRValidator::MaximumTextLength);
    cardLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Text"), m_textField, card));

    // A line of the session may be longer than a word may be: a longer one is shown read-only with the reason (R11b-15)
    m_lineField = new PDFAppOcrReviewField(card);
    m_lineField->setObjectName(QStringLiteral("ocrReviewLine"));
    m_lineField->setMaxLength(PDFOCRValidator::MaximumTextLength);
    cardLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Line"), m_lineField, card));

    m_info = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    m_info->setObjectName(QStringLiteral("ocrReviewInfo"));
    m_info->setTextFormat(Qt::PlainText);
    m_info->setWordWrap(true);
    cardLayout->addWidget(m_info);

    m_notice = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextDanger, card);
    m_notice->setObjectName(QStringLiteral("ocrReviewNotice"));
    m_notice->setTextFormat(Qt::PlainText);
    m_notice->setWordWrap(true);
    m_notice->hide();
    cardLayout->addWidget(m_notice);

    // "Details", collapsed (frames 59, 63)
    m_detailsButton = new QToolButton(card);
    m_detailsButton->setObjectName(QStringLiteral("ocrReviewDetailsButton"));
    m_detailsButton->setText(tr("Details"));
    m_detailsButton->setAccessibleName(tr("Details"));
    m_detailsButton->setCheckable(true);
    m_detailsButton->setAutoRaise(true);
    m_detailsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_detailsButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("chevron-right")));
    cardLayout->addWidget(m_detailsButton, 0, Qt::AlignLeading);

    m_details = new QWidget(card);
    m_details->setObjectName(QStringLiteral("ocrReviewDetails"));
    QGridLayout* detailsLayout = new QGridLayout(m_details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->setHorizontalSpacing(PDFAppToolCard::FIELD_ROW_GAP + 2);
    detailsLayout->setVerticalSpacing(PDFAppToolPanelBuilder::ACTION_GAP * 2);
    detailsLayout->setColumnStretch(1, 1);
    m_detailOriginal = PDFAppOcrReviewPartHelper::addDetailRow(detailsLayout, tr("Original"), QStringLiteral("ocrReviewDetailOriginal"), m_details);
    m_detailConfidence = PDFAppOcrReviewPartHelper::addDetailRow(detailsLayout, tr("Confidence"), QStringLiteral("ocrReviewDetailConfidence"), m_details);
    m_detailState = PDFAppOcrReviewPartHelper::addDetailRow(detailsLayout, tr("State"), QStringLiteral("ocrReviewDetailState"), m_details);
    m_detailLanguage = PDFAppOcrReviewPartHelper::addDetailRow(detailsLayout, tr("Language"), QStringLiteral("ocrReviewDetailLanguage"), m_details);
    m_detailGeometry = PDFAppOcrReviewPartHelper::addDetailRow(detailsLayout, tr("Geometry"), QStringLiteral("ocrReviewDetailGeometry"), m_details);
    m_details->hide();
    cardLayout->addWidget(m_details);

    // The children of the card: plain connections. No editingFinished: a loss of the focus writes nothing
    connect(m_detailsButton.data(), &QToolButton::toggled, this, &PDFAppOcrReviewPart::onDetailsToggled);
}

void PDFAppOcrReviewPart::createButtons()
{
    // Frame 59: the full-width "Confirm and Next" (Secondary, check), then the row of four Secondary buttons
    m_confirmButton = PDFAppPageWidgets::createButton(getButtonText(PDFOCRReviewCommand::ConfirmAndNext), QStringLiteral("check"), false, this);
    m_confirmButton->setObjectName(QStringLiteral("ocrReviewConfirm"));
    layout()->addWidget(m_confirmButton);

    QWidget* row = new QWidget(this);
    QHBoxLayout* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);
    m_previousButton = PDFAppPageWidgets::createButton(getButtonText(PDFOCRReviewCommand::Previous), QString(), false, row);
    m_previousButton->setObjectName(QStringLiteral("ocrReviewPrevious"));
    m_skipButton = PDFAppPageWidgets::createButton(getButtonText(PDFOCRReviewCommand::Skip), QString(), false, row);
    m_skipButton->setObjectName(QStringLiteral("ocrReviewSkip"));
    m_notTextButton = PDFAppPageWidgets::createButton(getButtonText(PDFOCRReviewCommand::NotText), QString(), false, row);
    m_notTextButton->setObjectName(QStringLiteral("ocrReviewNotText"));
    m_moreButton = PDFAppPageWidgets::createButton(tr("More"), QString(), false, row);
    m_moreButton->setObjectName(QStringLiteral("ocrReviewMore"));
    for (QPushButton* button : { m_previousButton.data(), m_skipButton.data(), m_notTextButton.data(), m_moreButton.data() })
    {
        rowLayout->addWidget(button, 1);
    }
    layout()->addWidget(row);

    for (QPushButton* button : { m_confirmButton.data(), m_previousButton.data(), m_skipButton.data(), m_notTextButton.data(), m_moreButton.data() })
    {
        button->setAccessibleName(button->text());
    }

    // Children: plain connections
    connect(m_confirmButton.data(), &QPushButton::clicked, this, &PDFAppOcrReviewPart::onConfirmClicked);
    connect(m_previousButton.data(), &QPushButton::clicked, this, &PDFAppOcrReviewPart::onPreviousClicked);
    connect(m_skipButton.data(), &QPushButton::clicked, this, &PDFAppOcrReviewPart::onSkipClicked);
    connect(m_notTextButton.data(), &QPushButton::clicked, this, &PDFAppOcrReviewPart::onNotTextClicked);
    connect(m_moreButton.data(), &QPushButton::clicked, this, &PDFAppOcrReviewPart::onMoreClicked);
}

void PDFAppOcrReviewPart::registerPart()
{
    PDFAppOcrContributions::addTool(std::make_shared<PDFAppOcrReviewContribution>());
    PDFAppOcrReviewCommands::registerContributions();
}

PDFAppOcrReviewPart* PDFAppOcrReviewPart::createPart(const PDFAppOcrToolParts& parts)
{
    QWidget* page = parts.reviewPage;
    if (!page || !parts.workspace || parts.workspace->isShutDown() || PDFDeferredDeletion::isRetired(page))
    {
        return nullptr;
    }
    if (page->findChild<PDFAppOcrReviewPart*>(QLatin1String(PART_NAME), Qt::FindDirectChildrenOnly))
    {
        return nullptr;
    }

    // The slot of the cards first (whoever asks first makes it the first item of the page)
    PDFAppOcrContributions::getReviewSlot(page);
    PDFAppOcrReviewPart* part = new PDFAppOcrReviewPart(parts.workspace, page, qobject_cast<PDFAppOcrCanvasPart*>(parts.canvas));
    if (QBoxLayout* layout = qobject_cast<QBoxLayout*>(page->layout()))
    {
        layout->addWidget(part);
    }
    return part;
}

PDFOCRReviewCursor* PDFAppOcrReviewPart::getCursor() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() && !PDFDeferredDeletion::isRetired(this) ? m_cursor.data() : nullptr;
}

const PDFOCRWord* PDFAppOcrReviewPart::getCurrentWord(const PDFOCRPageResult** result) const
{
    const PDFOCRReviewCursor* cursor = getCursor();
    const PDFOCRReviewWord word = cursor ? cursor->getCurrentWord() : PDFOCRReviewWord();
    const PDFOCRPageResult* page = word.isValid() ? m_workspace->getState()->getSession()->getPage(word.pageIndex) : nullptr;
    if (result)
    {
        *result = page;
    }
    return page ? page->findWord(word.wordId) : nullptr;
}

// ------------------------------------------------------------------ the slots of the cursor

void PDFAppOcrReviewPart::onReviewChanged()
{
    // THE ONE PLACE where the tree follows the review (queued by the cursor, once per turn)
    if (!getCursor())
    {
        return;
    }
    m_model->update();
    updateShowList();
    updateTexts();
    updateCompleteCard();

    // The last call (it may tell the host a text that was not saved)
    updateWord();
}

void PDFAppOcrReviewPart::onFilterChanged()
{
    PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor)
    {
        return;
    }

    // Another kind of rows: the tree again
    m_showList->setValue(int(cursor->getFilter()));
    m_model->update();
    updateEmptyText();
    selectCurrentWord(true);
}

void PDFAppOcrReviewPart::onCurrentWordChanged()
{
    if (!getCursor())
    {
        return;
    }

    // updateWord may tell the host a text that was not saved (foreign code): the last call
    selectCurrentWord(true);
    updateWord();
}

void PDFAppOcrReviewPart::onCurrentPageChanged()
{
    if (getCursor())
    {
        updateTexts();
    }
}

void PDFAppOcrReviewPart::onGuardChanged()
{
    if (getCursor())
    {
        updateButtons();
    }
}

void PDFAppOcrReviewPart::onShowChosen(int value)
{
    if (PDFOCRReviewCursor* cursor = getCursor())
    {
        // The last call: the cursor emits filterChanged
        cursor->setFilter(PDFOCRReviewFilter(value));
    }
}

// ------------------------------------------------------------------ the tree

void PDFAppOcrReviewPart::selectCurrentWord(bool canExpand)
{
    PDFOCRReviewCursor* cursor = getCursor();
    PDFTreeView* tree = m_tree.data();
    if (!cursor || !tree)
    {
        return;
    }

    const PDFOCRReviewWord word = cursor->getCurrentWord();
    const QModelIndex pageRow = word.isValid() ? m_model->getPageRow(word.pageIndex) : QModelIndex();
    if (!pageRow.isValid())
    {
        return;
    }

    if (canExpand && !m_model->isPageLoaded(word.pageIndex))
    {
        m_model->loadPage(word.pageIndex);
    }

    const QModelIndex row = m_model->getWordRow(word);
    if (!row.isValid())
    {
        return;
    }

    if (canExpand)
    {
        tree->expand(pageRow);
        if (row.parent() != pageRow)
        {
            tree->expand(row.parent());
        }
    }
    else if (!tree->isExpanded(row.parent()))
    {
        return;
    }

    if (tree->currentIndex() != row)
    {
        tree->selectionModel()->setCurrentIndex(row, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    tree->scrollTo(row);
}

void PDFAppOcrReviewPart::onTreeCurrentChanged()
{
    PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor || !m_tree)
    {
        return;
    }

    // The row the user chose (read now, from the event loop): its word becomes the word of the cursor
    const PDFOCRReviewWord word = m_model->getWord(m_tree->currentIndex());
    if (word.isValid() && word != cursor->getCurrentWord())
    {
        cursor->setCurrentWord(word.pageIndex, word.wordId);
    }
}

void PDFAppOcrReviewPart::onTreeCollapsed(const QModelIndex& index)
{
    // A collapsed page loses its rows from the event loop (the view is in its collapse now)
    if (m_model->getRowKind(index) != PDFAppOcrReviewModel::RowKind::Page)
    {
        return;
    }

    m_pendingReleases.insert(m_model->getPageIndex(index));
    if (!m_isReleaseQueued)
    {
        m_isReleaseQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrReviewPart::onReleaseQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrReviewPart::onReleaseQueued()
{
    m_isReleaseQueued = false;
    std::set<PDFInteger> pages = std::move(m_pendingReleases);
    m_pendingReleases.clear();
    if (!getCursor() || !m_tree)
    {
        return;
    }

    for (const PDFInteger pageIndex : pages)
    {
        const QModelIndex pageRow = m_model->getPageRow(pageIndex);
        if (pageRow.isValid() && !m_tree->isExpanded(pageRow))
        {
            m_model->releasePage(pageIndex);
        }
    }
}

void PDFAppOcrReviewPart::onRowsUpdated()
{
    if (getCursor() && m_tree)
    {
        // The rows went or came: the current row again when it was lost (a row the user has just chosen stays - its
        // choice reaches the cursor from the event loop). The current word outside of the filter has just got its group
        // and its row (owner 2026-12-18, the model follows the word from the event loop): its row becomes current.
        updateEmptyText();
        const PDFOCRReviewWord currentWord = getCursor()->getCurrentWord();
        if (m_isAfterReset)
        {
            // After a reset (R11b-14): the pages that were open and are still groups open again, the page of the current
            // word too, with its row current
            m_isAfterReset = false;
            const std::vector<PDFInteger> pages = std::move(m_expandedBeforeReset);
            m_expandedBeforeReset.clear();
            for (const PDFInteger pageIndex : pages)
            {
                const QModelIndex pageRow = m_model->getPageRow(pageIndex);
                if (pageRow.isValid())
                {
                    m_model->loadPage(pageIndex);
                    m_tree->expand(pageRow);
                }
            }
            selectCurrentWord(true);
        }
        else if (currentWord.isValid() && m_model->getExtraRow() == currentWord && m_model->getWord(m_tree->currentIndex()) != currentWord)
        {
            selectCurrentWord(true);
        }
        else if (!m_model->getWord(m_tree->currentIndex()).isValid())
        {
            selectCurrentWord(false);
        }
    }
}

void PDFAppOcrReviewPart::onContextMenuRequested(const QPoint& position)
{
    PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor || !m_tree)
    {
        return;
    }

    // Frame 74: the groups of the row; a word becomes the word of the cursor first (its items work on it)
    const QModelIndex index = m_tree->indexAt(position);
    const PDFAppOcrMenuTarget target = m_model->getMenuTarget(index);
    if (target.pageIndex < 0)
    {
        return;
    }
    if (target.wordId > 0)
    {
        cursor->setCurrentWord(target.pageIndex, target.wordId);
    }

    QPointer<PDFAppOcrReviewPart> self(this);
    if (self && m_workspace && m_tree)
    {
        // The last call
        m_workspace->openMenu(PDFAppOcrMenuPoint::More, target, m_tree->viewport()->mapToGlobal(position), this);
    }
}

// ------------------------------------------------------------------ the word

void PDFAppOcrReviewPart::updateWord()
{
    const PDFOCRReviewCursor* cursor = getCursor();
    const PDFOCRPageResult* result = nullptr;
    const PDFOCRWord* word = getCurrentWord(&result);
    const PDFOCRReviewWord current = cursor && word ? cursor->getCurrentWord() : PDFOCRReviewWord();
    const PDFOCRLine* line = word ? result->findLineOfWord(word->id) : nullptr;
    const QString wordText = word ? word->text : QString();
    const QString lineText = line ? line->getText() : QString();

    QString notSaved;
    if (current != m_fieldWord)
    {
        // Another word: a typed text the user did not confirm is told, never dropped silently - both fields when both
        // hold one (R11b-11)
        QStringList notices;
        if (!m_isConsumingText && m_textField->isModified() && m_textField->text() != m_fieldWordText)
        {
            notices << getNotSavedText(m_textField->text(), m_fieldWordText);
        }
        if (m_lineField->isModified() && m_lineField->text() != m_fieldLineText)
        {
            notices << getLineNotSavedText(m_lineField->text());
        }
        notSaved = notices.join(QChar(' '));

        m_fieldWord = current;
        m_fieldWordText = wordText;
        m_fieldLineText = lineText;
        m_textField->setText(wordText);
        m_textField->setModified(false);
        m_textField->selectAll();
        m_lineField->setText(lineText);
        m_lineField->setModified(false);
        m_lineField->setCursorPosition(0);
        showNotice(notSaved, false);
    }
    else
    {
        // The same word: the fields follow the state unless the user is typing in them
        if (!m_textField->isModified() && m_textField->text() != wordText)
        {
            m_textField->setText(wordText);
            m_textField->selectAll();
        }
        if (!m_lineField->isModified() && m_lineField->text() != lineText)
        {
            m_lineField->setText(lineText);
            m_lineField->setCursorPosition(0);
        }
        m_fieldWordText = wordText;
        m_fieldLineText = lineText;
    }

    // The permission of the document (decision D): no text leaves the fields without it
    PDFOCRDocumentState* state = cursor ? m_workspace->getState() : nullptr;
    const PDFOCRPartOutcome copyGuard = state ? PDFOCRReviewEdits(state).getCopyTextGuard() : PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getCopyNotPermittedText());
    m_textField->setCopyRefusal(copyGuard.isDone() ? QString() : copyGuard.reason);
    m_lineField->setCopyRefusal(copyGuard.isDone() ? QString() : copyGuard.reason);
    m_textField->setEnabled(word != nullptr);
    m_lineField->setEnabled(word != nullptr);

    // Split at cursor reads the text cursor of this field
    if (PDFAppOcrReviewCommands* commands = cursor ? PDFAppOcrReviewCommands::get(m_workspace.data()) : nullptr)
    {
        commands->setSplitSource(m_textField.data(), current);
    }

    // A line the field cannot hold whole (R11b-15) or too long to be aligned (R11a-11) is shown read-only with the reason
    QString lineRefusal;
    if (line && lineText.size() > PDFOCRValidator::MaximumTextLength)
    {
        lineRefusal = getLineTooLongToEditText();
    }
    else if (line && qsizetype(line->words.size()) > PDFOCRReviewEdits::MaximumAlignedLineWords)
    {
        lineRefusal = PDFOCRReviewEdits::getLineTooLongText();
    }
    m_lineField->setReadOnly(!lineRefusal.isEmpty());
    m_lineField->setToolTip(lineRefusal);
    m_lineField->setAccessibleDescription(lineRefusal);

    // The image of the word (B3)
    updateSnippet();

    // The line of the word and Details
    if (word && cursor)
    {
        const PDFOCRReviewCriteria& criteria = cursor->getCriteria();
        m_info->setText(getInfoText(*word, criteria));
        m_detailOriginal->setText(word->originalText);
        m_detailConfidence->setText(getConfidenceDetailText(word->confidence));
        m_detailState->setText(getStateText(*word, criteria, true));
        m_detailLanguage->setText(getLanguageText(word->language, result->provenance));
        int lineNumber = 0;
        int blockNumber = 0;
        const bool hasNumbers = line && PDFAppOcrReviewDialogs::getLineNumbers(result, line->id, &lineNumber, &blockNumber);
        m_detailGeometry->setText(hasNumbers ? getGeometryText(blockNumber, lineNumber, word->geometryOrigin) : QString());
    }
    else
    {
        m_info->setText(PDFOCRReviewCursor::getNoWordSelectedText());
        for (PDFLabel* label : { m_detailOriginal.data(), m_detailConfidence.data(), m_detailState.data(), m_detailLanguage.data(), m_detailGeometry.data() })
        {
            label->clear();
        }
    }
    m_textField->setAccessibleName(tr("Text"));
    m_lineField->setAccessibleName(tr("Line"));
    m_textField->setAccessibleDescription(m_info->text());

    updateButtons();
    if (m_isFocusAfterMove && word)
    {
        focusTextField();
    }

    // The status of the host says it too (foreign code: the last call)
    if (!notSaved.isEmpty())
    {
        if (PDFAppToolHost* host = m_workspace ? PDFAppOcrPageCommands::getHost(m_workspace.data()) : nullptr)
        {
            host->showTransientMessage(notSaved);
        }
    }
}

void PDFAppOcrReviewPart::updateButtons()
{
    const PDFOCRReviewCursor* cursor = getCursor();
    using Command = PDFOCRReviewCommand;
    const std::pair<QPushButton*, Command> buttons[] = { { m_confirmButton.data(), Command::ConfirmAndNext },
                                                         { m_previousButton.data(), Command::Previous },
                                                         { m_skipButton.data(), Command::Skip },
                                                         { m_notTextButton.data(), Command::NotText } };
    for (const auto& [button, command] : buttons)
    {
        // A disabled button says why (its tooltip and its accessible description)
        const PDFOCRPartOutcome guard = cursor ? cursor->getCommandGuard(command) : PDFOCRPartOutcome::refused(PDFOCRReviewCursor::getNoWordSelectedText());
        button->setEnabled(guard.isDone());
        button->setToolTip(guard.isDone() ? getButtonToolTip(command) : PDFAppOcrReviewField::getRefusedItemText(getButtonToolTip(command), guard.reason));
        button->setAccessibleDescription(guard.isDone() ? QString() : guard.reason);
    }

    const bool hasWord = cursor && cursor->hasCurrentWord();
    m_moreButton->setEnabled(hasWord);
    m_moreButton->setToolTip(hasWord ? tr("More (Alt+M)") : PDFAppOcrReviewField::getRefusedItemText(tr("More (Alt+M)"), PDFOCRReviewCursor::getNoWordSelectedText()));
    m_moreButton->setAccessibleDescription(hasWord ? QString() : PDFOCRReviewCursor::getNoWordSelectedText());
}

void PDFAppOcrReviewPart::updateTexts()
{
    const PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor)
    {
        m_title->clear();
        m_stats->clear();
        updateStatistics();
        return;
    }

    m_title->setText(getTitleText(cursor->getCounts()));

    // The numbers of the page the canvas shows (the page of the current word follows it)
    const PDFInteger pageIndex = m_workspace->getCurrentPage();
    const bool isReviewPage = cursor->isReviewPage(pageIndex);
    m_stats->setText(isReviewPage ? getStatsText(cursor->getPageCounts(pageIndex), cursor->getCriteria().threshold) : QString());
    m_stats->setVisible(isReviewPage);

    // Frame 62: the regions of the page without text (one page: its regions and blocks)
    const PDFOCRPageResult* result = m_workspace->getState()->getSession()->getPage(pageIndex);
    const QString warning = result && result->hasResult() ? getRegionWarningText(getRegionsWithoutText(*result)) : QString();
    m_regionWarningText->setText(warning);
    m_regionWarning->setAccessibleName(warning);
    m_regionWarning->setVisible(!warning.isEmpty());
    updateEmptyText();
    updateStatistics();
}

PDFLabel* PDFAppOcrReviewPart::getRegionWarningLabel() const
{
    return m_regionWarningText.data();
}

PDFAppOcrRegionsWithoutText PDFAppOcrReviewPart::getRegionsWithoutText(const PDFOCRPageResult& result)
{
    // Bounded by the blocks and the regions of one page
    std::set<int> regionsWithText;
    for (const PDFOCRBlock& block : result.blocks)
    {
        if (block.regionId >= 0)
        {
            regionsWithText.insert(block.regionId);
        }
    }

    PDFAppOcrRegionsWithoutText regions;
    for (const PDFOCRRegion& region : result.regions)
    {
        if (region.type != PDFOCRRegionType::Recognize)
        {
            continue;
        }
        ++regions.regions;
        if (regionsWithText.count(region.id) == 0)
        {
            ++regions.withoutText;
            if (regions.names.size() < PDFAppOcrRegionsWithoutText::MAXIMUM_NAMES)
            {
                // The name is untrusted text of a project: bounded
                const QString name = region.name.trimmed().left(PDFOCRRegionEdits::MaximumRegionNameLength);
                regions.names << (name.isEmpty() ? tr("Region %1").arg(PDFAppLocale::formatNumber(qint64(regions.regions))) : name);
            }
        }
    }
    return regions;
}

QString PDFAppOcrReviewPart::getRegionsWithoutTextText(const PDFAppOcrRegionsWithoutText& regions)
{
    // Frame 62: "1 of 2 (Stamp)"
    const QString count = getRegionsWithoutTextText(regions.withoutText, regions.regions);
    if (regions.withoutText <= 0 || regions.names.isEmpty())
    {
        return count;
    }
    QString names = regions.names.join(QStringLiteral(", "));
    if (regions.withoutText > regions.names.size())
    {
        names += QStringLiteral(", …");
    }
    return tr("%1 (%2)").arg(count, names);
}

QString PDFAppOcrReviewPart::getRegionWarningText(const PDFAppOcrRegionsWithoutText& regions)
{
    // Frame 62: "Regions without text: 1 of 2 (Stamp)"
    return regions.withoutText > 0 ? tr("Regions without text: %1").arg(getRegionsWithoutTextText(regions)) : QString();
}

QString PDFAppOcrReviewPart::getRegionStatusText(PDFInteger pageIndex, const PDFAppOcrRegionsWithoutText& regions)
{
    if (regions.withoutText <= 0 || regions.names.isEmpty())
    {
        return QString();
    }

    // Frame 62: "Page 8: the region “Stamp” has no recognized text"; more regions (no frame) are named as a list
    const QString page = PDFAppLocale::formatNumber(qint64(pageIndex) + 1);
    if (regions.withoutText == 1)
    {
        return tr("Page %1: the region “%2” has no recognized text").arg(page, regions.names.front());
    }
    return tr("Page %1: %Ln regions have no recognized text", nullptr, regions.withoutText).arg(page);
}

QString PDFAppOcrReviewPart::getRegionStatusText() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return QString();
    }
    const PDFInteger pageIndex = workspace->getCurrentPage();
    const PDFOCRPageResult* result = workspace->getState()->getSession()->getPage(pageIndex);
    return result && result->hasResult() ? getRegionStatusText(pageIndex, getRegionsWithoutText(*result)) : QString();
}

void PDFAppOcrReviewPart::updateEmptyText()
{
    const bool isEmpty = m_model->rowCount() == 0;
    m_emptyLabel->setText(isEmpty ? PDFAppOcrReviewModel::getEmptyText(m_model->getFilter()) : QString());
    m_emptyLabel->setVisible(isEmpty);
}

void PDFAppOcrReviewPart::updateShowList()
{
    const PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor)
    {
        return;
    }

    // Frame 61: the eight filters, the count as the description line ("All words" has none)
    const PDFOCRReviewCounts counts = cursor->getCounts();
    std::vector<PDFAppOcrChoice> choices;
    for (const PDFOCRReviewFilter filter : PDFOCRReviewCursor::getFilters())
    {
        PDFAppOcrChoice choice;
        choice.value = int(filter);
        choice.title = getFilterText(filter);
        choice.description = filter == PDFOCRReviewFilter::AllWords ? QString() : PDFAppLocale::formatNumber(counts.getCount(filter));
        choice.iconName = getFilterIconName(filter);
        choices.push_back(std::move(choice));
    }

    // The items are made again only when a count changed (an open list keeps its items otherwise)
    bool isSame = m_showList->count() == int(choices.size());
    for (int i = 0; isSame && i < int(choices.size()); ++i)
    {
        isSame = m_showList->itemData(i, PDFComponentRoles::SubtitleRole).toString() == choices[size_t(i)].description &&
                 m_showList->itemText(i) == choices[size_t(i)].title;
    }
    if (!isSame)
    {
        m_showList->setChoices(choices);
    }
    m_showList->setValue(int(cursor->getFilter()));
}

void PDFAppOcrReviewPart::updateCompleteCard()
{
    const PDFOCRReviewCursor* cursor = getCursor();
    const bool isComplete = cursor && cursor->isReviewComplete();
    if (isComplete == !m_completeCard.isNull())
    {
        return;
    }

    if (!isComplete)
    {
        PDFAppToolCallout* card = m_completeCard.data();
        m_completeCard = nullptr;
        PDFDeferredDeletion::retire(card);
        return;
    }

    // Frame 82: the green callout in the slot of the review page, owned by the part
    QWidget* slot = PDFAppOcrContributions::getReviewSlot(parentWidget());
    if (!slot)
    {
        return;
    }
    PDFAppToolCallout* card = new PDFAppToolCallout(PDFAccentHue::Green, QStringLiteral("check-circle"), getCompleteTitle(), getCompleteText(), slot);
    card->setObjectName(QStringLiteral("ocrReviewCompleteCard"));
    card->setAccessibleName(getCompleteTitle());
    PDFDeferredDeletion::setOwner(card, this);
    if (QLayout* slotLayout = slot->layout())
    {
        slotLayout->addWidget(card);
    }
    m_completeCard = card;
}

void PDFAppOcrReviewPart::showNotice(const QString& text, bool isError)
{
    m_notice->setTextColor(isError ? PDFThemeColors::TextDanger : PDFThemeColors::TextSecondary);
    m_notice->setText(text);
    m_notice->setVisible(!text.isEmpty());
}

void PDFAppOcrReviewPart::onCommandsRefused(const QString& reason)
{
    if (getCursor())
    {
        showNotice(reason, true);
    }
}

QString PDFAppOcrReviewPart::getDetailText(const QString& key) const
{
    const std::pair<QString, PDFLabel*> rows[] = { { QStringLiteral("Original"), m_detailOriginal.data() },
                                                    { QStringLiteral("Confidence"), m_detailConfidence.data() },
                                                    { QStringLiteral("State"), m_detailState.data() },
                                                    { QStringLiteral("Language"), m_detailLanguage.data() },
                                                    { QStringLiteral("Geometry"), m_detailGeometry.data() } };
    for (const auto& [name, label] : rows)
    {
        if (name == key && label)
        {
            return label->text();
        }
    }
    return QString();
}

// ------------------------------------------------------------------ the actions

PDFOCRPartOutcome PDFAppOcrReviewPart::executeCommand(PDFOCRReviewCommand command)
{
    PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor)
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewCursor::getNoWordSelectedText());
    }

    // The cursor emits currentWordChanged inside of the command: the fields take the next word there, the typed text
    // of ConfirmAndNext is saved (no notice), the field Text takes the focus after the move
    showNotice(QString(), false);
    const QString typedText = m_textField->text();
    m_isConsumingText = command == PDFOCRReviewCommand::ConfirmAndNext;
    m_isFocusAfterMove = true;
    QPointer<PDFAppOcrReviewPart> self(this);
    const PDFOCRReviewCommandResult result = command == PDFOCRReviewCommand::ConfirmAndNext ? cursor->execute(command, typedText) : cursor->execute(command);
    if (!self)
    {
        return result.outcome;
    }
    m_isConsumingText = false;
    m_isFocusAfterMove = false;

    if (!result.outcome.isDone())
    {
        showNotice(result.outcome.reason, true);
        return result.outcome;
    }

    // The word stayed (Not Text, a confirmed last word): its saved text is no typed text any more
    if (!result.isMoved && command == PDFOCRReviewCommand::ConfirmAndNext && result.isEdited)
    {
        m_textField->setModified(false);
    }
    updateWord();
    if (self)
    {
        focusTextField();
    }
    return result.outcome;
}

PDFOCRPartOutcome PDFAppOcrReviewPart::commitLine()
{
    const PDFOCRPageResult* result = nullptr;
    const PDFOCRWord* word = getCurrentWord(&result);
    const PDFOCRLine* line = word ? result->findLineOfWord(word->id) : nullptr;
    if (!line)
    {
        showNotice(PDFOCRReviewCursor::getNoWordSelectedText(), true);
        return PDFOCRPartOutcome::refused(PDFOCRReviewCursor::getNoWordSelectedText());
    }

    // Only a text the user typed is written (R11b-15): Enter in a field nobody changed writes nothing (a line longer
    // than the field would be cut)
    const PDFInteger pageIndex = m_fieldWord.pageIndex;
    const int lineId = line->id;
    const QString typedText = m_lineField->text();
    if (!m_lineField->isModified() || m_lineField->isReadOnly())
    {
        return PDFOCRPartOutcome::done();
    }
    if (typedText.trimmed().isEmpty())
    {
        // Frame 76: an emptied field asks
        askDeleteLine(pageIndex, lineId);
        return PDFOCRPartOutcome::done();
    }
    if (typedText == line->getText())
    {
        m_lineField->setModified(false);
        return PDFOCRPartOutcome::done();
    }

    // The guard of the line and of its new text (the page, a text the session takes, the bound of the words an edit
    // aligns - R11a-9, R11a-11), then ONE call of the session (one undo step); the cursor follows the words of the line
    PDFOCRDocumentState* state = m_workspace->getState();
    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(state).getLineTextGuard(pageIndex, lineId, typedText);
    if (!guard.isDone())
    {
        showNotice(guard.reason, true);
        return guard;
    }

    m_lineField->setModified(false);
    QPointer<PDFAppOcrReviewPart> self(this);
    const bool isDone = state->getSession()->setLineText(pageIndex, lineId, typedText);
    if (!self)
    {
        return PDFOCRPartOutcome::done();
    }
    if (!isDone)
    {
        m_lineField->setModified(true);
        showNotice(PDFOCRReviewEdits::getInvalidLineText(), true);
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getInvalidLineText());
    }
    showNotice(QString(), false);
    updateWord();
    return PDFOCRPartOutcome::done();
}

void PDFAppOcrReviewPart::askDeleteLine(PDFInteger pageIndex, int lineId)
{
    if (m_deleteQuestion || !getCursor())
    {
        return;
    }

    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(m_workspace->getState()).getPageEditGuard(pageIndex);
    if (!guard.isDone())
    {
        showNotice(guard.reason, true);
        return;
    }

    const PDFOCRPageResult* result = m_workspace->getState()->getSession()->getPage(pageIndex);
    const PDFOCRLine* line = result ? result->findLine(lineId) : nullptr;
    int lineNumber = 0;
    int blockNumber = 0;
    if (!line || !PDFAppOcrReviewDialogs::getLineNumbers(result, lineId, &lineNumber, &blockNumber))
    {
        return;
    }

    // Parented to the window, the question belongs to the part: its end closes the question unanswered
    const bool canCopy = PDFOCRReviewEdits(m_workspace->getState()).getCopyTextGuard().isDone();
    PDFAppDocumentChoiceDialog* dialog = PDFAppOcrReviewDialogs::createDeleteLineDialog(lineNumber, blockNumber, line->getText(), pageIndex, canCopy, this);
    PDFDeferredDeletion::setOwner(dialog, this);
    m_deleteQuestion = dialog;
    m_deleteLine = PDFOCRReviewWord{ pageIndex, lineId };
    PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppOcrReviewPart::onDeleteLineAnswered);
}

void PDFAppOcrReviewPart::onDeleteLineAnswered(PDFAppDocumentChoice choice)
{
    m_deleteQuestion = nullptr;
    const PDFOCRReviewWord target = m_deleteLine;
    m_deleteLine = PDFOCRReviewWord();
    if (!getCursor())
    {
        return;
    }

    if (choice != PDFAppDocumentChoice::Discard)
    {
        // Cancel restores the text of the line (frame 76)
        m_lineField->setText(m_fieldLineText);
        m_lineField->setModified(false);
        m_lineField->setCursorPosition(0);
        return;
    }

    // The state may have changed while the question was open: the guard and the line again
    PDFOCRDocumentState* state = m_workspace->getState();
    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(state).getPageEditGuard(target.pageIndex);
    const PDFOCRPageResult* result = state->getSession()->getPage(target.pageIndex);
    if (!guard.isDone() || !result || !result->findLine(target.wordId))
    {
        showNotice(guard.isDone() ? PDFOCRReviewEdits::getInvalidLineText() : guard.reason, true);
        return;
    }

    // ONE call of the session (the last call)
    m_lineField->setModified(false);
    if (!state->getSession()->removeLine(target.pageIndex, target.wordId))
    {
        showNotice(PDFAppOcrReviewCommands::getNotPossibleText(), true);
    }
}

QMenu* PDFAppOcrReviewPart::openMore()
{
    const PDFOCRReviewCursor* cursor = getCursor();
    const PDFOCRPageResult* result = nullptr;
    const PDFOCRWord* word = getCurrentWord(&result);
    if (!cursor || !word || !m_moreButton)
    {
        return nullptr;
    }

    PDFAppOcrMenuTarget target;
    target.pageIndex = cursor->getCurrentWord().pageIndex;
    target.wordId = word->id;
    const PDFOCRLine* line = result->findLineOfWord(word->id);
    target.lineId = line ? line->id : 0;

    // The last call: the menu of the workspace under the button
    const QPoint position = m_moreButton->mapToGlobal(QPoint(0, m_moreButton->height()));
    return m_workspace->openMenu(PDFAppOcrMenuPoint::More, target, position, this);
}

void PDFAppOcrReviewPart::focusTextField()
{
    if (m_textField && m_textField->isEnabled())
    {
        m_textField->setFocus(Qt::OtherFocusReason);
        m_textField->selectAll();
    }
}

void PDFAppOcrReviewPart::onConfirmClicked()
{
    executeCommand(PDFOCRReviewCommand::ConfirmAndNext);
}

void PDFAppOcrReviewPart::onPreviousClicked()
{
    executeCommand(PDFOCRReviewCommand::Previous);
}

void PDFAppOcrReviewPart::onSkipClicked()
{
    executeCommand(PDFOCRReviewCommand::Skip);
}

void PDFAppOcrReviewPart::onNotTextClicked()
{
    executeCommand(PDFOCRReviewCommand::NotText);
}

void PDFAppOcrReviewPart::onMoreClicked()
{
    openMore();
}

void PDFAppOcrReviewPart::onDetailsToggled(bool isExpanded)
{
    m_details->setVisible(isExpanded);
    m_detailsButton->setIcon(PDFThemeIcons::getIcon(isExpanded ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right")));
}

// ------------------------------------------------------------------ the keyboard

bool PDFAppOcrReviewPart::isReviewKey(QObject* watched, const QKeyEvent* event) const
{
    using Helper = PDFAppOcrReviewPartHelper;

    const int modifiers = Helper::getModifiers(event);
    const bool isField = watched == m_textField.data() || watched == m_lineField.data();
    const bool isTree = watched == m_tree.data();
    if (Helper::isEnter(event))
    {
        // A plain Enter on a button is the button's own
        return modifiers == int(Qt::ShiftModifier) || (modifiers == int(Qt::NoModifier) && (isField || isTree));
    }
    if (modifiers == int(Qt::ControlModifier) && (event->key() == Qt::Key_Right || event->key() == Qt::Key_Delete))
    {
        // Frame 60 lists them for the field Text; in the field Line they edit the line (a word to the right, the next
        // word deleted - R11b-12)
        return watched != m_lineField.data();
    }
    if (modifiers == int(Qt::AltModifier) && event->key() == Qt::Key_M)
    {
        return true;
    }
    if (modifiers == int(Qt::NoModifier) && event->key() == Qt::Key_F2)
    {
        return true;
    }
    return modifiers == int(Qt::NoModifier) && event->key() == Qt::Key_Escape && isField;
}

bool PDFAppOcrReviewPart::handleKey(QObject* watched, const QKeyEvent* event)
{
    using Helper = PDFAppOcrReviewPartHelper;

    if (!isReviewKey(watched, event) || !getCursor())
    {
        return false;
    }

    const int modifiers = Helper::getModifiers(event);
    if (Helper::isEnter(event))
    {
        if (modifiers == int(Qt::ShiftModifier))
        {
            executeCommand(PDFOCRReviewCommand::Previous);
        }
        else if (watched == m_lineField.data())
        {
            commitLine();
        }
        else
        {
            executeCommand(PDFOCRReviewCommand::ConfirmAndNext);
        }
        return true;
    }

    switch (event->key())
    {
        case Qt::Key_Right:
            executeCommand(PDFOCRReviewCommand::Skip);
            return true;

        case Qt::Key_Delete:
            executeCommand(PDFOCRReviewCommand::NotText);
            return true;

        case Qt::Key_M:
            openMore();
            return true;

        case Qt::Key_F2:
            focusTextField();
            return true;

        case Qt::Key_Escape:
        {
            // The typed text back on purpose, the tree takes the focus (frame 60: "Esc back to the tree")
            PDFAppOcrReviewField* field = watched == m_textField.data() ? m_textField.data() : m_lineField.data();
            field->setText(watched == m_textField.data() ? m_fieldWordText : m_fieldLineText);
            field->setModified(false);
            if (m_tree)
            {
                m_tree->setFocus(Qt::OtherFocusReason);
            }
            return true;
        }

        default:
            break;
    }
    return false;
}

bool PDFAppOcrReviewPart::isRefusedCopyKey(QObject* watched, const QKeyEvent* event) const
{
    // Copy and Cut of the tree put the text of the current row on the clipboard (QAbstractItemView): only with the
    // permission of the document (decision D, R11b-1)
    if (watched != m_tree.data() || !event || !(event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut)))
    {
        return false;
    }

    PDFOCRDocumentState* state = getCursor() ? m_workspace->getState() : nullptr;
    return !state || !PDFOCRReviewEdits(state).getCopyTextGuard().isDone();
}

bool PDFAppOcrReviewPart::eventFilter(QObject* watched, QEvent* event)
{
    // The keys of the review stay with the panel (no shortcut of the window takes them, a field does not edit by them)
    if (event->type() == QEvent::ShortcutOverride && (isReviewKey(watched, static_cast<QKeyEvent*>(event)) || isRefusedCopyKey(watched, static_cast<QKeyEvent*>(event))))
    {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::KeyPress && isRefusedCopyKey(watched, static_cast<QKeyEvent*>(event)))
    {
        // The key is swallowed, the reason is told (the host's transient message: the last call)
        PDFOCRDocumentState* state = getCursor() ? m_workspace->getState() : nullptr;
        const QString reason = state ? PDFOCRReviewEdits(state).getCopyTextGuard().reason : PDFOCRReviewEdits::getCopyNotPermittedText();
        event->accept();
        if (PDFAppToolHost* host = m_workspace ? PDFAppOcrPageCommands::getHost(m_workspace.data()) : nullptr)
        {
            host->showTransientMessage(reason);
        }
        return true;
    }
    if (event->type() == QEvent::KeyPress && handleKey(watched, static_cast<QKeyEvent*>(event)))
    {
        return true;
    }
    return BaseClass::eventFilter(watched, event);
}

// ------------------------------------------------------------------ the texts

QString PDFAppOcrReviewPart::getTitleText(const PDFOCRReviewCounts& counts)
{
    return tr("%1 to review · %2 done").arg(PDFAppLocale::formatNumber(counts.toReview), PDFAppLocale::formatNumber(counts.getReviewedCount()));
}

QString PDFAppOcrReviewPart::getStatsText(const PDFOCRReviewCounts& counts, double threshold)
{
    QStringList items;
    items << getAddedByHandText(counts.words);
    if (counts.belowThreshold > 0)
    {
        items << tr("%1 below threshold %2").arg(PDFAppLocale::formatNumber(counts.belowThreshold), PDFAppLocale::formatNumber(qint64(std::lround(threshold))));
    }
    if (counts.unknownConfidence > 0)
    {
        items << tr("unknown confidence %1").arg(PDFAppLocale::formatNumber(counts.unknownConfidence));
    }
    if (counts.outsideDictionary > 0)
    {
        items << tr("not in dictionary %1").arg(PDFAppLocale::formatNumber(counts.outsideDictionary));
    }
    items << tr("to review %1").arg(PDFAppLocale::formatNumber(counts.toReview));
    return items.join(tr(" · "));
}

QString PDFAppOcrReviewPart::getStateText(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria, bool isDetail)
{
    switch (word.reviewState)
    {
        case PDFOCRReviewState::Unreviewed:
            return PDFOCRReviewCursor::isToReview(word, criteria) ? tr("To review") : tr("Not reviewed");
        case PDFOCRReviewState::Modified:
            return isDetail ? tr("Corrected – not confirmed yet") : tr("Corrected");
        case PDFOCRReviewState::Confirmed:
            return tr("Confirmed");
        case PDFOCRReviewState::Discarded:
            return tr("Not text");
    }
    return QString();
}

QString PDFAppOcrReviewPart::getInfoText(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria)
{
    QStringList items;
    items << (word.confidence.isAvailable() ? PDFAppOcrReviewPartHelper::getScoreText(word.confidence) : tr("Unknown confidence"));
    if (word.isTextModified())
    {
        items << tr("corrected by hand");
    }
    else if (PDFOCRReview::isOutsideDictionary(word, criteria))
    {
        items << tr("not in dictionary");
    }
    else if (word.inDictionary.value_or(false))
    {
        items << tr("in dictionary");
    }
    items << getStateText(word, criteria, false);
    return items.join(tr(" · "));
}

QString PDFAppOcrReviewPart::getConfidenceDetailText(const PDFOCRConfidence& confidence)
{
    if (!confidence.isAvailable())
    {
        return tr("Not available");
    }

    // Frame 63 for a word score; a score of a larger unit is said (frame 65: "score of the whole line")
    const QString score = PDFAppOcrReviewPartHelper::getScoreText(confidence);
    switch (confidence.level)
    {
        case PDFOCRConfidenceLevel::Line:
        case PDFOCRConfidenceLevel::Block:
        case PDFOCRConfidenceLevel::Page:
            return tr("%1 · a score of the engine for the whole line, not a probability").arg(score);
        default:
            break;
    }
    return tr("%1 · a score of the engine, not a probability").arg(score);
}

QString PDFAppOcrReviewPart::getLanguageText(const QString& language, const PDFOCRProvenance& provenance)
{
    QStringList items;
    if (!language.isEmpty())
    {
        // The engine code of the language ("eng") with its name
        const QLocale::Language name = QLocale::codeToLanguage(language, QLocale::ISO639Part2 | QLocale::ISO639Part3);
        items << (name != QLocale::AnyLanguage ? tr("%1 (%2)").arg(QLocale::languageToString(name), language) : language);
    }
    const QString engine = QStringList({ provenance.engineId, provenance.engineVersion }).join(QChar(' ')).trimmed();
    if (!engine.isEmpty())
    {
        items << engine;
    }
    return items.join(tr(" · "));
}

QString PDFAppOcrReviewPart::getGeometryText(int blockNumber, int lineNumber, PDFOCRGeometryOrigin origin)
{
    QString originText;
    switch (origin)
    {
        case PDFOCRGeometryOrigin::Engine:
            originText = tr("from the engine");
            break;
        case PDFOCRGeometryOrigin::Estimated:
            originText = tr("estimated");
            break;
        case PDFOCRGeometryOrigin::Manual:
            originText = tr("edited by hand");
            break;
        case PDFOCRGeometryOrigin::Imported:
            originText = tr("read from the document");
            break;
        case PDFOCRGeometryOrigin::Digital:
            originText = tr("digital text of the page");
            break;
    }
    return tr("Block %1, line %2 · %3").arg(PDFAppLocale::formatNumber(blockNumber), PDFAppLocale::formatNumber(lineNumber), originText);
}

QString PDFAppOcrReviewPart::getButtonText(PDFOCRReviewCommand command)
{
    switch (command)
    {
        case PDFOCRReviewCommand::ConfirmAndNext:
            return tr("Confirm and Next");
        case PDFOCRReviewCommand::Previous:
            return tr("Previous");
        case PDFOCRReviewCommand::Skip:
            return tr("Skip");
        case PDFOCRReviewCommand::NotText:
            return tr("Not Text");
        case PDFOCRReviewCommand::RestoreOriginal:
            return tr("Restore Original");
    }
    return QString();
}

QString PDFAppOcrReviewPart::getButtonToolTip(PDFOCRReviewCommand command)
{
    // Frame 60
    switch (command)
    {
        case PDFOCRReviewCommand::ConfirmAndNext:
            return tr("Confirm and Next (Enter)");
        case PDFOCRReviewCommand::Previous:
            return tr("Previous (Shift+Enter)");
        case PDFOCRReviewCommand::Skip:
            return tr("Skip (Ctrl+Right)");
        case PDFOCRReviewCommand::NotText:
            return tr("Not Text (Ctrl+Delete)");
        case PDFOCRReviewCommand::RestoreOriginal:
            return tr("Restore Original");
    }
    return QString();
}

QString PDFAppOcrReviewPart::getNotSavedText(const QString& typedText, const QString& wordText)
{
    return tr("The text “%1” typed for “%2” was not saved.").arg(typedText, wordText);
}

QString PDFAppOcrReviewPart::getLineNotSavedText(const QString& typedText)
{
    return tr("The line “%1” typed in the field Line was not saved.").arg(PDFAppOcrReviewDialogs::getExcerpt(typedText));
}

QString PDFAppOcrReviewPart::getFilterText(PDFOCRReviewFilter filter)
{
    // Frame 61
    switch (filter)
    {
        case PDFOCRReviewFilter::AllWords:
            return tr("All words");
        case PDFOCRReviewFilter::ToReview:
            return tr("Words to review");
        case PDFOCRReviewFilter::BelowThreshold:
            return tr("Words below the confidence threshold");
        case PDFOCRReviewFilter::OutsideDictionary:
            return tr("Words not found in the dictionary");
        case PDFOCRReviewFilter::UnknownConfidence:
            return tr("Words with unknown confidence");
        case PDFOCRReviewFilter::Corrected:
            return tr("Corrected words");
        case PDFOCRReviewFilter::Confirmed:
            return tr("Confirmed words");
        case PDFOCRReviewFilter::NotText:
            return tr("Not text");
    }
    return QString();
}

QString PDFAppOcrReviewPart::getFilterIconName(PDFOCRReviewFilter filter)
{
    switch (filter)
    {
        case PDFOCRReviewFilter::AllWords:
            return QStringLiteral("list");
        case PDFOCRReviewFilter::ToReview:
            return QStringLiteral("ocr-review");
        case PDFOCRReviewFilter::BelowThreshold:
            return QStringLiteral("confidence");
        case PDFOCRReviewFilter::OutsideDictionary:
            // The frame names "book"; the set of the icons has it as "dictionary"
            return QStringLiteral("dictionary");
        case PDFOCRReviewFilter::UnknownConfidence:
            return QStringLiteral("help-circle");
        case PDFOCRReviewFilter::Corrected:
            return QStringLiteral("edit");
        case PDFOCRReviewFilter::Confirmed:
            return QStringLiteral("check");
        case PDFOCRReviewFilter::NotText:
            return QStringLiteral("not-text");
    }
    return QString();
}

QString PDFAppOcrReviewPart::getCompleteTitle()
{
    return tr("No other word requires a review");
}

QString PDFAppOcrReviewPart::getCompleteText()
{
    return tr("A complete review also includes the areas where no text was detected – look the pages over for missing lines.");
}

QString PDFAppOcrReviewPart::getMeanConfidenceText(const std::optional<double>& meanScore)
{
    // Frame 74: "91/100 (word scores)"
    if (!meanScore)
    {
        return tr("Not available");
    }
    return tr("%1/100 (word scores)").arg(PDFAppLocale::formatNumber(qint64(std::lround(qBound(0.0, *meanScore, 100.0)))));
}

QString PDFAppOcrReviewPart::getAddedByHandText(qint64 count)
{
    // Frame 74: "0 words"
    return count == 1 ? tr("1 word") : tr("%Ln words", nullptr, int(qMin<qint64>(count, std::numeric_limits<int>::max())));
}

QString PDFAppOcrReviewPart::getLinesAndBlocksText(qint64 lines, qint64 blocks)
{
    // Frame 74: "21 lines in 10 blocks"
    const QString linesText = lines == 1 ? tr("1 line") : tr("%Ln lines", nullptr, int(qMin<qint64>(lines, std::numeric_limits<int>::max())));
    const QString blocksText = blocks == 1 ? tr("1 block") : tr("%Ln blocks", nullptr, int(qMin<qint64>(blocks, std::numeric_limits<int>::max())));
    return tr("%1 in %2").arg(linesText, blocksText);
}

QString PDFAppOcrReviewPart::getRegionsWithoutTextText(qint64 regionsWithoutText, qint64 regions)
{
    // Frame 74: "None"; frame 62 counts them: "1 of 2"
    if (regionsWithoutText <= 0)
    {
        return tr("None");
    }
    return tr("%1 of %2").arg(PDFAppLocale::formatNumber(regionsWithoutText), PDFAppLocale::formatNumber(regions));
}

QString PDFAppOcrReviewPart::getStatisticsHint()
{
    return tr("High scores do not prove that the transcript of the page is complete.");
}

QString PDFAppOcrReviewPart::getLineTooLongToEditText()
{
    return tr("The line is too long to be edited in the field Line; edit its words one by one.");
}

// -------------------------------------------------------------------------
// PDFAppOcrReviewContribution
// -------------------------------------------------------------------------

void PDFAppOcrReviewContribution::attach(const PDFAppOcrToolParts& parts) const
{
    PDFAppOcrReviewPart::createPart(parts);
}

void PDFAppOcrReviewContribution::attachPanel(const PDFAppOcrToolParts& parts) const
{
    PDFAppOcrReviewPart::createPart(parts);
}

}   // namespace pdf

#include "moc_pdfappocrreviewpart.cpp"
