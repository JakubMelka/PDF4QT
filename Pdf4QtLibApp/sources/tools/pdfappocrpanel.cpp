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

#include "pdfappocrpanel.h"
#include "pdfaccenthue.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrimagesection.h"
#include "pdfappocroutputsection.h"
#include "pdfappocrphase.h"
#include "pdfappocrproject.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrregions.h"
#include "pdfappocrrerun.h"
#include "pdfappocrviewmenu.h"
#include "pdfocrregionedits.h"
#include "pdfappocrresultcard.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfappleaveflow.h"
#include "pdfapptoolpanelparts.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrlanguages.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrrun.h"
#include "pdfocrrunplanner.h"
#include "pdfocrruntime.h"
#include "pdfsidetabrow.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <map>
#include <set>

namespace pdf
{

PDFAppOcrPanelPart::PDFAppOcrPanelPart(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrRightPanel"));

    // The panel fills the side panel of the shell (PDFAppToolSidePanel::setContent reads the
    // vertical stretch): the tab row is pinned, the page of the tab scrolls
    QSizePolicy policy = sizePolicy();
    policy.setVerticalPolicy(QSizePolicy::Expanding);
    policy.setVerticalStretch(1);
    setSizePolicy(policy);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(TAB_ROW_BOTTOM);

    PDFSideTabRow* tabRow = new PDFSideTabRow(this);
    tabRow->setObjectName(QStringLiteral("ocrTabs"));
    for (int tab = 0; tab < TAB_COUNT; ++tab)
    {
        tabRow->addTab(getTabIconName(tab), getTabText(tab));
    }
    m_tabRowLayout = new QHBoxLayout();
    m_tabRowLayout->addWidget(tabRow);
    layout->addLayout(m_tabRowLayout);
    m_tabRow = tabRow;
    PDFAppOcrFeatures::apply(tabRow, PDFAppOcrFeature::PanelTabs);

    QScrollArea* scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("ocrTabScrollArea"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->setFocusPolicy(Qt::NoFocus);    // No stop of Tab without a name: its controls have the focus
    scrollArea->viewport()->setAutoFillBackground(false);
    new PDFAppScrollBarPlace(scrollArea, PDFAppPanelWidgets::SCROLL_BAR_EXTENT);
    layout->addWidget(scrollArea, 1);

    QStackedWidget* tabStack = new QStackedWidget(scrollArea);
    tabStack->setObjectName(QStringLiteral("ocrTabPages"));
    tabStack->setAutoFillBackground(false);
    for (int tab = 0; tab < TAB_COUNT; ++tab)
    {
        QWidget* page = new QWidget(tabStack);
        page->setAutoFillBackground(false);
        QVBoxLayout* pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(ITEM_GAP);
        switch (tab)
        {
            case TabSettings:
                page->setObjectName(QStringLiteral("ocrSettingsPage"));
                createSettingsPage(page, pageLayout);
                break;

            case TabReview:
                // Stage O3 fills it
                page->setObjectName(QStringLiteral("ocrReviewPage"));
                break;

            case TabFind:
                // Stage O3 fills it
                page->setObjectName(QStringLiteral("ocrFindPage"));
                break;

            default:
                break;
        }
        tabStack->addWidget(page);
    }
    scrollArea->setWidget(tabStack);
    m_tabStack = tabStack;

    // The scroll bar lies in the trailing padding of the side panel, the cards end where the tab row ends
    setProperty(PDFAppToolSidePanel::OWN_SCROLL_BAR, true);
    updateScrollBarPadding();

    tabRow->setCurrentIndex(TabSettings);
    tabStack->setCurrentIndex(TabSettings);

    // The row is a child: a plain connection
    connect(tabRow, &PDFSideTabRow::tabChosen, this, &PDFAppOcrPanelPart::onTabChosen);

    // The progress of a run is computed in other threads: polled while it runs (a child)
    m_progressTimer = new QTimer(this);
    m_progressTimer->setObjectName(QStringLiteral("ocrProgressTimer"));
    m_progressTimer->setInterval(PROGRESS_INTERVAL);
    connect(m_progressTimer.data(), &QTimer::timeout, this, &PDFAppOcrPanelPart::onProgressTimeout);

    if (workspace)
    {
        // The workspace and its run are outside of the subtree of the part
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrPanelPart::onWorkspaceChanged);
        if (PDFOCRRun* run = workspace->getRun())
        {
            PDFDeferredDeletion::connect(run, &PDFOCRRun::finished, this, &PDFAppOcrPanelPart::onRunFinished);
        }
    }
    PDFAppOcrSettingsBinder::loadOptions(workspace);
    updateState();
    updateCard();
}

PDFAppOcrPanelPart::~PDFAppOcrPanelPart()
{

}

void PDFAppOcrPanelPart::updateScrollBarPadding()
{
    // The margins are not mirrored by Qt
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const QMargins margins(isRightToLeft ? PDFAppPanelWidgets::SCROLL_BAR_EXTENT : 0, 0, isRightToLeft ? 0 : PDFAppPanelWidgets::SCROLL_BAR_EXTENT, 0);
    if (m_tabRowLayout)
    {
        m_tabRowLayout->setContentsMargins(margins);
    }
    if (m_tabStack)
    {
        m_tabStack->setContentsMargins(margins);
    }
}

void PDFAppOcrPanelPart::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange)
    {
        updateScrollBarPadding();
    }
}

void PDFAppOcrPanelPart::registerPart()
{
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::PanelTabs, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::NoEngineNotice, true);

    // Stage O2: the card Recognition with the profiles, the O2 blocks of the sections Image and
    // Output (stage O4 adds its own blocks to the same slots)
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::RecognitionCard, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProfileMenu, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ImageSection, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OutputSection, true);
    PDFAppOcrRecognitionCard::registerContribution();
    PDFAppOcrImageBlock::registerContribution();
    PDFAppOcrOutputBlock::registerContribution();
}

QString PDFAppOcrPanelPart::getAgainText(int pages, bool isRemaining)
{
    return isRemaining ? PDFAppOcrResultCard::getRemainingText(pages) : (pages == 1 ? tr("Recognize Again (1 Page)") : tr("Recognize Again (%Ln Pages)", nullptr, pages));
}

QString PDFAppOcrPanelPart::getTabText(int tab)
{
    switch (tab)
    {
        case TabSettings:
            return tr("Settings");

        case TabReview:
            return tr("Review");

        case TabFind:
            return tr("Find");

        default:
            break;
    }
    return QString();
}

QString PDFAppOcrPanelPart::getTabIconName(int tab)
{
    // The icons of the frame convert-ocr
    switch (tab)
    {
        case TabSettings:
            return QStringLiteral("ocr-settings");

        case TabReview:
            return QStringLiteral("ocr-review");

        case TabFind:
            return QStringLiteral("find-replace");

        default:
            break;
    }
    return QString();
}

QString PDFAppOcrPanelPart::getTabUnavailableText(int tab)
{
    // "Review – available after the recognition" (frame convert-ocr-tabs-tooltip)
    return tr("%1 – available after the recognition").arg(getTabText(tab));
}

PDFAppOcrFeature PDFAppOcrPanelPart::getSectionFeature(PDFAppOcrSectionSlot slot)
{
    switch (slot)
    {
        case PDFAppOcrSectionSlot::Recognition:
            return PDFAppOcrFeature::RecognitionCard;

        case PDFAppOcrSectionSlot::Image:
            return PDFAppOcrFeature::ImageSection;

        case PDFAppOcrSectionSlot::Output:
            return PDFAppOcrFeature::OutputSection;
    }
    return PDFAppOcrFeature::OutputSection;
}

QString PDFAppOcrPanelPart::getSectionText(PDFAppOcrSectionSlot slot)
{
    switch (slot)
    {
        case PDFAppOcrSectionSlot::Recognition:
            return tr("Recognition");

        case PDFAppOcrSectionSlot::Image:
            return tr("Image");

        case PDFAppOcrSectionSlot::Output:
            return tr("Output");
    }
    return QString();
}

int PDFAppOcrPanelPart::getCurrentTab() const
{
    return m_tabRow ? m_tabRow->getCurrentIndex() : -1;
}

bool PDFAppOcrPanelPart::setCurrentTab(int tab)
{
    if (!m_tabRow || !m_tabStack || tab < 0 || tab >= TAB_COUNT || !m_tabRow->setCurrentIndex(tab))
    {
        return false;
    }

    m_tabStack->setCurrentIndex(tab);
    return true;
}

QWidget* PDFAppOcrPanelPart::getTabPage(int tab) const
{
    return m_tabStack && tab >= 0 && tab < m_tabStack->count() ? m_tabStack->widget(tab) : nullptr;
}

void PDFAppOcrPanelPart::setCard(QWidget* card)
{
    if (m_card.data() == card)
    {
        return;
    }

    if (QWidget* oldCard = m_card.data())
    {
        // The old card goes from the event loop (hidden now): the caller may be a slot of a signal
        // of the old card itself (its button), whose later receivers must still run
        m_card = nullptr;
        if (m_cardLayout)
        {
            m_cardLayout->removeWidget(oldCard);
        }
        PDFDeferredDeletion::retireLater(oldCard);
    }

    if (card && m_cardLayout)
    {
        m_card = card;
        m_cardLayout->addWidget(card);
        card->show();
    }
    updateState();
}

QWidget* PDFAppOcrPanelPart::getSection(PDFAppOcrSectionSlot slot) const
{
    auto it = m_sectionWidgets.find(slot);
    return it != m_sectionWidgets.cend() ? it->second.data() : nullptr;
}

void PDFAppOcrPanelPart::commitPendingValues()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The blocks are collected first (a write may rebuild a block); bounded by the blocks of the
    // sections (one card, one image block per panel)
    QPointer<PDFAppOcrPanelPart> self(this);
    std::vector<QPointer<PDFAppOcrRecognitionCard>> cards;
    std::vector<QPointer<PDFAppOcrImageBlock>> imageBlocks;
    for (const auto& entry : m_sectionWidgets)
    {
        QWidget* section = entry.second.data();
        if (!section)
        {
            continue;
        }
        for (PDFAppOcrRecognitionCard* card : section->findChildren<PDFAppOcrRecognitionCard*>())
        {
            cards.emplace_back(card);
        }
        for (PDFAppOcrImageBlock* block : section->findChildren<PDFAppOcrImageBlock*>())
        {
            imageBlocks.emplace_back(block);
        }
    }

    for (const QPointer<PDFAppOcrRecognitionCard>& card : cards)
    {
        if (!self)
        {
            return;
        }
        if (card)
        {
            card->commitPendingValues();
        }
    }
    for (const QPointer<PDFAppOcrImageBlock>& block : imageBlocks)
    {
        if (!self)
        {
            return;
        }
        if (block)
        {
            block->commitPendingValues();
        }
    }
}

void PDFAppOcrPanelPart::createSettingsPage(QWidget* page, QVBoxLayout* layout)
{
    // a. The card slot: the notice of the missing engine is its own card
    QWidget* cardSlot = new QWidget(page);
    cardSlot->setObjectName(QStringLiteral("ocrCardSlot"));
    QVBoxLayout* cardLayout = new QVBoxLayout(cardSlot);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(ITEM_GAP);
    layout->addWidget(cardSlot);
    m_cardLayout = cardLayout;

    PDFAppToolCallout* notice = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"),
                                                      PDFAppOcrPhaseTexts::getNoEngineTitle(), PDFAppOcrPhaseTexts::getNoEngineText(), cardSlot);
    notice->setObjectName(QStringLiteral("ocrNoEngineNotice"));
    cardLayout->addWidget(notice);
    m_noEngineNotice = notice;

    // "Open Project…" (frame convert-ocr-no-engine): stage O4 connects it
    QPushButton* openProject = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("folder-open")), tr("Open Project…"), notice);
    openProject->setObjectName(QStringLiteral("ocrNoEngineOpenProject"));
    notice->getBodyLayout()->addWidget(openProject, 0, Qt::AlignLeading);
    m_openProjectButton = openProject;
    PDFAppOcrFeatures::apply(openProject, PDFAppOcrFeature::ProjectMenu);
    connect(openProject, &QPushButton::clicked, this, &PDFAppOcrPanelPart::onOpenProjectClicked);

    // b. "Recognize Again (45 Pages)" (stage O2)
    QWidget* againSlot = new QWidget(page);
    againSlot->setObjectName(QStringLiteral("ocrAgainSlot"));
    QVBoxLayout* againLayout = new QVBoxLayout(againSlot);
    againLayout->setContentsMargins(0, 0, 0, 0);
    againLayout->setSpacing(ITEM_GAP);
    layout->addWidget(againSlot);
    m_againSlot = againSlot;
    PDFAppOcrFeatures::apply(againSlot, PDFAppOcrFeature::Recognition);

    // The full-width Secondary button and its note (navrh.md 1.5, item 3)
    QPushButton* againButton = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("play")), QString(), againSlot);
    againButton->setObjectName(QStringLiteral("ocrRecognizeAgain"));
    againLayout->addWidget(againButton);
    m_againButton = againButton;
    PDFLabel* againNote = new PDFLabel(tr("Pages with manual corrections are not overwritten without asking."), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, againSlot);
    againNote->setObjectName(QStringLiteral("ocrRecognizeAgainNote"));
    againNote->setWordWrap(true);
    againLayout->addWidget(againNote);
    m_againNote = againNote;
    connect(againButton, &QPushButton::clicked, this, &PDFAppOcrPanelPart::onAgainClicked);

    // c. The second level and its sections: a section exists when a stage contributed a block
    PDFSegmentedControl* sectionControl = new PDFSegmentedControl(page);
    sectionControl->setObjectName(QStringLiteral("ocrSections"));
    layout->addWidget(sectionControl);
    m_sectionControl = sectionControl;

    // Under the second level while a recognition runs (frames convert-ocr-preparing, -running)
    PDFLabel* nextRunNote = new PDFLabel(tr("Changes apply to the next run."), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, page);
    nextRunNote->setObjectName(QStringLiteral("ocrNextRunNote"));
    layout->addWidget(nextRunNote);
    m_nextRunNote = nextRunNote;
    PDFAppOcrFeatures::apply(nextRunNote, PDFAppOcrFeature::Recognition, false);

    QStackedWidget* sectionStack = new QStackedWidget(page);
    sectionStack->setObjectName(QStringLiteral("ocrSectionPages"));
    sectionStack->setAutoFillBackground(false);
    layout->addWidget(sectionStack);
    m_sectionStack = sectionStack;

    for (const PDFAppOcrSectionSlot slot : { PDFAppOcrSectionSlot::Recognition, PDFAppOcrSectionSlot::Image, PDFAppOcrSectionSlot::Output })
    {
        // The one decider of a control whose stage is not built: a section exists when its feature
        // is built (PDFAppOcrFeatures) AND a stage contributed a block to it
        if (!PDFAppOcrFeatures::isBuilt(getSectionFeature(slot)))
        {
            continue;
        }

        QWidget* section = new QWidget(sectionStack);
        section->setAutoFillBackground(false);
        QVBoxLayout* sectionLayout = new QVBoxLayout(section);
        sectionLayout->setContentsMargins(0, 0, 0, 0);
        sectionLayout->setSpacing(ITEM_GAP);

        // Bounded by the registered contributions (a few per slot)
        int blockCount = 0;
        for (const std::shared_ptr<const PDFAppOcrSectionContribution>& contribution : PDFAppOcrContributions::getSection(slot))
        {
            if (QWidget* block = contribution->createBlock(m_workspace.data(), section))
            {
                sectionLayout->addWidget(block);
                ++blockCount;
            }
        }

        if (blockCount == 0)
        {
            // Nothing was built for the section: it has no segment (the widget was never shown; the
            // one decider of rule B hides it)
            PDFAppOcrFeatures::apply(section, getSectionFeature(slot), false);
            PDFDeferredDeletion::retire(section);
            continue;
        }

        sectionLayout->addStretch(1);
        sectionStack->addWidget(section);
        sectionControl->addSegment(getSectionText(slot));
        m_sections.push_back(slot);
        m_sectionWidgets[slot] = section;
    }

    if (!m_sections.empty())
    {
        sectionControl->setCurrentIndex(0);
        sectionStack->setCurrentIndex(0);
    }
    // The second level is a part of the frame of the panel: shown from two sections on, the sections
    // with one (the one decider of rule B, PDFAppOcrFeatures)
    PDFAppOcrFeatures::apply(sectionControl, PDFAppOcrFeature::Frame, m_sections.size() >= 2);
    PDFAppOcrFeatures::apply(sectionStack, PDFAppOcrFeature::Frame, !m_sections.empty());
    connect(sectionControl, &PDFSegmentedControl::currentIndexChanged, this, &PDFAppOcrPanelPart::onSectionChosen);

    layout->addStretch(1);
}

void PDFAppOcrPanelPart::updateState()
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    const bool hasResults = state && state->hasResults();

    // Review and Find: hidden while their stage is not built (the rule of PDFAppOcrFeatures);
    // once built, disabled before the first result with the reason (the design). A row of one
    // tab is no row: hidden.
    bool isFindTabChanged = false;
    if (PDFSideTabRow* tabRow = m_tabRow.data())
    {
        const bool wasFindTabEnabled = tabRow->isTabEnabled(TabFind);
        int shownTabs = 1;
        for (const auto& [tab, feature] : { std::make_pair(int(TabReview), PDFAppOcrFeature::ReviewTab), std::make_pair(int(TabFind), PDFAppOcrFeature::FindTab) })
        {
            const bool isBuilt = PDFAppOcrFeatures::apply(tabRow->getTabButton(tab), feature);
            tabRow->setTabEnabled(tab, isBuilt && hasResults, hasResults ? QString() : getTabUnavailableText(tab));
            shownTabs += isBuilt ? 1 : 0;
        }
        PDFAppOcrFeatures::apply(tabRow, PDFAppOcrFeature::PanelTabs, shownTabs >= 2);
        isFindTabChanged = tabRow->isTabEnabled(TabFind) != wasFindTabEnabled;

        // A tab that was disabled under the selection gave the selection away
        if (m_tabStack && tabRow->getCurrentIndex() >= 0)
        {
            m_tabStack->setCurrentIndex(tabRow->getCurrentIndex());
        }
    }

    // The notice of the missing engine: the slot's card while no other card is set
    if (PDFAppToolCallout* notice = m_noEngineNotice.data())
    {
        PDFAppOcrFeatures::apply(notice, PDFAppOcrFeature::NoEngineNotice, workspace && !workspace->isEngineAvailable() && !m_card);
    }

    // While a recognition runs: the note under the second level; while the text layer is written
    // the sections are disabled (frame convert-ocr-applying)
    const PDFOCRPhase phase = getShownPhase();
    const bool isRecognizing = phase == PDFOCRPhase::Preparing || phase == PDFOCRPhase::Recognizing || phase == PDFOCRPhase::Stopping;
    if (m_nextRunNote)
    {
        PDFAppOcrFeatures::apply(m_nextRunNote, PDFAppOcrFeature::Recognition, isRecognizing && !m_sections.empty());
    }
    if (m_sectionStack)
    {
        m_sectionStack->setEnabled(phase != PDFOCRPhase::Applying);
    }
    updateAgain();

    // The last call: the GUI reads the commands of the window from the event loop
    if (isFindTabChanged)
    {
        Q_EMIT findTabEnabledChanged();
    }
}

PDFOCRPhase PDFAppOcrPanelPart::getShownPhase() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    if (!state)
    {
        return PDFOCRPhase::Setup;
    }

    // The rerun of a word or a line of the review sets the activity Recognizing without a run of pages: the Settings
    // tab shows the results as before (the rerun has its own card in the review slot)
    if (workspace->isRerunActive())
    {
        return state->hasResults() ? PDFOCRPhase::Result : PDFOCRPhase::Setup;
    }
    return state->getPhase();
}

PDFAppOcrResultCard* PDFAppOcrPanelPart::getPhaseCard() const
{
    return qobject_cast<PDFAppOcrResultCard*>(m_card.data());
}

void PDFAppOcrPanelPart::setApplySummaryShown(bool isShown)
{
    if (m_isApplySummaryShown != isShown)
    {
        m_isApplySummaryShown = isShown;
        updateCard();
    }
}

PDFAppOcrCardContent PDFAppOcrPanelPart::createCardContent() const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    if (!state || !sessionData)
    {
        return PDFAppOcrCardContent();
    }

    const PDFOCRPhase phase = getShownPhase();
    switch (phase)
    {
        case PDFOCRPhase::Preparing:
        case PDFOCRPhase::Recognizing:
        case PDFOCRPhase::Stopping:
            return PDFAppOcrCardTexts::createProgress(phase, workspace->getRun()->getProgress());

        case PDFOCRPhase::Applying:
        {
            if (!m_isApplySummaryShown)
            {
                const PDFAppOcrConfirmFacts& facts = workspace->getConfirmFacts();
                return PDFAppOcrCardTexts::createApplying(facts.finishedPages, facts.totalPages);
            }
            break;
        }

        default:
            break;
    }

    if (m_isApplySummaryShown)
    {
        // The card "What will be written" while the shell shows the result of a write: the
        // forecast of the planner (linear in the pages) and the words to review of its pages
        const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(state, state->getSessionData<PDFOCRApplyRequest>());
        return PDFAppOcrCardTexts::createApplySummary(forecast, getToReviewCount(forecast.pagesToWrite));
    }

    // Frame 115: the results of a document certified without permitted changes can only be exported - the
    // callout "Export only" says why "Apply to PDF" is disabled (the frame shows no result card)
    if (phase == PDFOCRPhase::Result && workspace->getRunPlan().isExportOnly)
    {
        return PDFAppOcrCardTexts::createExportOnlyResult();
    }

    // Frame 35 (stage O4): the lossy compression waits for its confirmation in the preview - the gate of the kept
    // forecast (the planner's rule); "Preview…" opens the preview of the Output block
    if (phase == PDFOCRPhase::Result && workspace->getConfirmFacts().isCompressionNotConfirmed)
    {
        return PDFAppOcrCardTexts::createCompressionNotConfirmed(PDFAppOcrOutputBlock::getPreviewRefusal(workspace));
    }

    if (sessionData->lastReport)
    {
        const PDFOCRRunReport& report = *sessionData->lastReport;
        if (report.outcome.status == PDFOCRPartStatus::Failed && phase == PDFOCRPhase::Setup)
        {
            return PDFAppOcrCardTexts::createFailure(report);
        }
        if (phase == PDFOCRPhase::Result)
        {
            // "128 words to review" and "Review 128 Words" are the one number of the cursor of the review (the tab, the
            // chip): its counts are cached per page, nothing is walked here
            PDFAppOcrRunFacts facts = PDFAppOcrCardTexts::createRunFacts(state, report, sessionData->runPages, sessionData->runSkippedPages,
                                                                         sessionData->wasLastRunRepeated, sessionData->runRestoredPages);
            const PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
            facts.reviewWordCount = cursor ? int(qBound(qint64(0), cursor->getCounts().toReview, qint64(std::numeric_limits<int>::max()))) : 0;
            return PDFAppOcrCardTexts::createResult(facts);
        }
    }

    // The notices of the settings; without an engine the notice of the panel speaks
    if (!workspace->isEngineAvailable())
    {
        return PDFAppOcrCardContent();
    }

    // Frame 45 (stage O4): the first page of the plan with overlapping regions stops the run (the facts name the pair
    // of that ONE page)
    if (phase == PDFOCRPhase::Setup)
    {
        const PDFAppOcrConfirmFacts& facts = workspace->getConfirmFacts();
        if (facts.regionConflictPage >= 0)
        {
            return PDFAppOcrCardTexts::createRegionConflict(facts.regionConflictPage, facts.regionConflictFirst, facts.regionConflictSecond);
        }
    }

    // Frame 114: a document certified without permitted changes - the result can only be exported (the one
    // rule of the planner, PDFOCRRunPlan::isExportOnly)
    if (phase == PDFOCRPhase::Setup && workspace->getRunPlan().isExportOnly)
    {
        return PDFAppOcrCardTexts::createExportOnly();
    }

    const PDFOCRConfiguration& configuration = state->getSession()->getConfiguration();
    switch (sessionData->profileNotice)
    {
        case PDFAppOcrPanelSessionData::ProfileNotice::OtherEngine:
            return PDFAppOcrCardTexts::createProfileOtherEngine(sessionData->noticeProfileName);

        case PDFAppOcrPanelSessionData::ProfileNotice::MissingModels:
        case PDFAppOcrPanelSessionData::ProfileNotice::None:
            break;
    }

    if (configuration.languages.isEmpty())
    {
        return phase == PDFOCRPhase::Setup ? PDFAppOcrCardTexts::createNoLanguage() : PDFAppOcrCardContent();
    }

    // The missing models of the checked languages (never a download): the names of the language
    // list when it is there, else the codes. Bounded by the checked languages (32).
    const PDFOCRSettingsContext context = PDFAppOcrSettingsBinder::createContext(workspace);
    const QStringList missingModels = context.getMissingModels ? context.getMissingModels(configuration.engineId, configuration.languages, configuration.profile) : QStringList();
    if (missingModels.isEmpty())
    {
        return PDFAppOcrCardContent();
    }

    std::map<QString, QString> names;
    if (const PDFOCRRuntime* runtime = workspace->getRuntime())
    {
        const PDFOCRLanguageListData list = PDFOCRLanguageList::create(runtime->getModelManager(), configuration);
        for (const PDFOCRLanguageEntry& entry : list.languages)
        {
            names[entry.modelId] = entry.name;
        }
    }
    QStringList languages;
    for (const QString& language : configuration.languages)
    {
        const QString name = names.count(language) ? names[language] : QString();
        languages << (name.isEmpty() || name == language ? language : tr("%1 (%2)").arg(name, language));
    }

    if (sessionData->profileNotice == PDFAppOcrPanelSessionData::ProfileNotice::MissingModels)
    {
        return PDFAppOcrCardTexts::createProfileMissingModels(sessionData->noticeProfileName, configuration.profile, languages);
    }
    return PDFAppOcrCardTexts::createMissingModels(configuration.profile, languages);
}

void PDFAppOcrPanelPart::updateCard()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A card of another part stays where it is
    if (m_card && !getPhaseCard())
    {
        return;
    }

    PDFAppOcrWorkspace* workspace = m_workspace.data();
    // Polled only while a run computes in other threads (the contract of PDFOCRRun::getProgress); the
    // write is the shell's run with its own progress, and nothing is computed while its result waits:
    // the card of the phase Applying follows changed() of the workspace. A rerun of the review has its
    // own card in the review slot.
    const PDFOCRPhase phase = getShownPhase();
    const bool isInProgress = phase == PDFOCRPhase::Preparing || phase == PDFOCRPhase::Recognizing || phase == PDFOCRPhase::Stopping;
    if (m_progressTimer)
    {
        if (isInProgress && !m_progressTimer->isActive())
        {
            m_progressTimer->start();
        }
        else if (!isInProgress)
        {
            m_progressTimer->stop();
            m_lastFinishedPages = -1;
        }
    }

    const PDFAppOcrCardContent content = createCardContent();
    PDFAppOcrResultCard* card = getPhaseCard();
    if (content.kind == PDFAppOcrCardContent::Kind::None)
    {
        if (card)
        {
            setCard(nullptr);
        }
        return;
    }
    if (card && card->setContent(content))
    {
        return;
    }

    // Another card: the old one goes from the event loop (setCard), the new one is a child of the slot
    const PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
    PDFAppOcrResultCard* newCard = new PDFAppOcrResultCard(content, runtime && runtime->hasLanguageManager(), nullptr);
    connect(newCard, &PDFAppOcrResultCard::failedPagesRequested, this, &PDFAppOcrPanelPart::onCardFailedPages);
    connect(newCard, &PDFAppOcrResultCard::reviewRequested, this, &PDFAppOcrPanelPart::onCardReview);
    connect(newCard, &PDFAppOcrResultCard::manageLanguagesRequested, this, &PDFAppOcrPanelPart::onCardManageLanguages);
    connect(newCard, &PDFAppOcrResultCard::closeRequested, this, &PDFAppOcrPanelPart::onCardClose);
    connect(newCard, &PDFAppOcrResultCard::actionRequested, this, &PDFAppOcrPanelPart::onCardAction);
    setCard(newCard);
}

std::vector<PDFInteger> PDFAppOcrPanelPart::getRemainingPages() const
{
    std::vector<PDFInteger> pages;
    PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(m_workspace.data());
    const PDFOCRDocumentState* state = m_workspace ? m_workspace->getState() : nullptr;
    if (!sessionData || !state || !sessionData->lastReport)
    {
        return pages;
    }

    const PDFOCRRunReport& report = *sessionData->lastReport;
    if (report.outcome.status != PDFOCRPartStatus::Canceled && !report.summary.canceled)
    {
        return pages;
    }

    // Bounded by the pages of the run; a page of the run that the document lost is left out. A page the
    // run never reached, whose old state (an Error of an earlier run) came back, is remaining (R10c-6).
    const std::set<PDFInteger> restoredPages(sessionData->runRestoredPages.cbegin(), sessionData->runRestoredPages.cend());
    for (const PDFInteger pageIndex : sessionData->runPages)
    {
        const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
        const bool hasResult = result && (result->state == PDFOCRPageState::Done || result->state == PDFOCRPageState::NoText || result->state == PDFOCRPageState::Error) &&
                               restoredPages.count(pageIndex) == 0;
        if (pageIndex >= 0 && pageIndex < state->getPageCount() && !hasResult)
        {
            pages.push_back(pageIndex);
        }
    }
    return pages;
}

void PDFAppOcrPanelPart::updateAgain()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    if (!m_againButton || !state || workspace->isShutDown())
    {
        return;
    }

    // Only with a result (navrh.md 1.5, item 3); the count is the plan of the checked pages, or the
    // pages of a stopped run without a result
    // (a rerun of the review keeps the button, disabled while it runs)
    const PDFOCRPhase phase = getShownPhase();
    const bool isShown = phase == PDFOCRPhase::Result || phase == PDFOCRPhase::Applying;
    if (m_againSlot)
    {
        PDFAppOcrFeatures::apply(m_againSlot, PDFAppOcrFeature::Recognition, isShown);
    }
    if (!isShown)
    {
        return;
    }

    const bool isIdle = phase == PDFOCRPhase::Result && state->getActivity() == PDFOCRActivity::None;
    const std::vector<PDFInteger> remaining = getRemainingPages();
    if (!remaining.empty())
    {
        m_againButton->setText(getAgainText(int(remaining.size()), true));
        m_againButton->setEnabled(isIdle);
    }
    else
    {
        const PDFOCRRunPlan& plan = workspace->getRunPlan();
        m_againButton->setText(getAgainText(plan.recognizeCount, false));
        m_againButton->setEnabled(isIdle && plan.canStart());
    }
    m_againButton->setAccessibleName(m_againButton->text());

    // The note when the slot has no card
    if (m_againNote)
    {
        PDFAppOcrFeatures::apply(m_againNote, PDFAppOcrFeature::Recognition, !m_card);
    }
}

void PDFAppOcrPanelPart::trackRun()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    if (!state || !sessionData || sessionData->isRunTracked)
    {
        return;
    }

    // (a rerun of the review is no run of pages: the result of the last run stays)
    const PDFOCRPhase phase = getShownPhase();
    if (phase != PDFOCRPhase::Preparing && phase != PDFOCRPhase::Recognizing)
    {
        return;
    }

    // A new run: its pages are the pages of the plan the run started (the run's own data - the panel
    // plans nothing; W03); the result of the previous run is over
    sessionData->isRunTracked = true;
    sessionData->lastReport.reset();
    sessionData->runPages.clear();
    sessionData->runSkippedPages.clear();
    sessionData->runRestoredPages.clear();
    sessionData->wasLastRunRepeated = false;
    readRunPages();

    // Bounded by the pages of the run
    for (const PDFInteger pageIndex : sessionData->runPages)
    {
        sessionData->wasLastRunRepeated = sessionData->wasLastRunRepeated || state->getResultPages().count(pageIndex) > 0;
    }
}

void PDFAppOcrPanelPart::readRunPages()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    const PDFOCRRunData* runData = state ? state->getRevisionData<PDFOCRRunData>(state->getRevision()) : nullptr;
    if (!sessionData || !runData || (runData->pages.empty() && runData->skippedPages.empty()))
    {
        // No run of the held revision (a run given up by a new revision): the pages taken at its start stay
        return;
    }

    // The pages of the last plan the run executed (the final plan after its analysis) and the pages
    // it skipped; bounded by the pages of the plan
    sessionData->runPages = runData->pages;
    sessionData->runRestoredPages = runData->restoredPages;
    sessionData->runSkippedPages.clear();
    for (const PDFOCRRunPagePlan& page : runData->skippedPages)
    {
        sessionData->runSkippedPages.push_back(page.pageIndex);
    }
    std::sort(sessionData->runSkippedPages.begin(), sessionData->runSkippedPages.end());
    sessionData->runSkippedPages.erase(std::unique(sessionData->runSkippedPages.begin(), sessionData->runSkippedPages.end()), sessionData->runSkippedPages.end());
}

void PDFAppOcrPanelPart::onRunFinished(const PDFOCRRunReport& report)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(m_workspace.data()))
    {
        // The pages of the final plan of the run (its analysis may have planned again)
        readRunPages();
        sessionData->lastReport = report;
        sessionData->isRunTracked = false;
    }
    updateCard();
    updateState();
}

void PDFAppOcrPanelPart::onProgressTimeout()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFDeferredDeletion::isRetired(this) || !workspace || workspace->isShutDown())
    {
        if (m_progressTimer)
        {
            m_progressTimer->stop();
        }
        return;
    }

    updateCard();

    // A finished page changes the facts of the frame (the count of Stop): one queued change
    const PDFOCRRunProgress progress = workspace->getRun()->getProgress();
    if (progress.finishedPages != m_lastFinishedPages)
    {
        m_lastFinishedPages = progress.finishedPages;
        workspace->invalidate();
    }

    // The workers and the percent of the pages in work (frame 50): the workspace tells the rows and the status (the
    // last call)
    workspace->notifyRunProgress(progress);
}

void PDFAppOcrPanelPart::onAgainClicked()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFDeferredDeletion::isRetired(this) || !workspace || workspace->isShutDown())
    {
        return;
    }

    if (!getRemainingPages().empty())
    {
        startRemainingPages();
        return;
    }

    // Frame 47: pages of the plan skipped for their manual corrections ask first, at every such start (the choice is
    // not remembered); one question at a time
    const std::vector<PDFInteger> correctedPages = PDFAppOcrCorrectionsDialog::getCorrectedPages(workspace->getRunPlan());
    if (!correctedPages.empty())
    {
        if (!m_correctionsDialog)
        {
            PDFAppOcrCorrectionsDialog* dialog = new PDFAppOcrCorrectionsDialog(correctedPages, window());
            PDFDeferredDeletion::setOwner(dialog, this);
            m_correctionsDialog = dialog;
            if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrPanelPart::onCorrectionsAnswered))
            {
                answer->setDeleteDialog(true);
            }
        }
        return;
    }

    // The last call: the run changes the phase, every part follows
    workspace->startRecognition();
}

void PDFAppOcrPanelPart::onCorrectionsAnswered(int code)
{
    m_correctionsDialog = nullptr;
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFDeferredDeletion::isRetired(this) || !workspace || workspace->isShutDown())
    {
        return;
    }

    // Skip keeps the corrected pages as they are, Compare recognizes them too and keeps the new text as a candidate
    // (the comparison follows the run, PDFAppToolGUIOcr), Cancel starts nothing. The last call.
    switch (code)
    {
        case PDFAppOcrCorrectionsDialog::Skip:
            workspace->startRecognition();
            break;

        case PDFAppOcrCorrectionsDialog::Compare:
            workspace->startRecognition(PDFOCRRunPolicy::CorrectedPages::Compare);
            break;

        default:
            break;
    }
}

int PDFAppOcrPanelPart::getToReviewCount(const std::vector<PDFInteger>& pages) const
{
    // The words to review of the pages by the rule of the cursor (its counts are cached per page; bounded by the pages)
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRReviewCursor* cursor = workspace && !workspace->isShutDown() ? workspace->getReviewCursor() : nullptr;
    qint64 count = 0;
    for (const PDFInteger pageIndex : pages)
    {
        count += cursor ? cursor->getPageCounts(pageIndex).toReview : 0;
    }
    return int(qBound(qint64(0), count, qint64(std::numeric_limits<int>::max())));
}

void PDFAppOcrPanelPart::startRemainingPages()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const std::vector<PDFInteger> remaining = getRemainingPages();
    if (PDFDeferredDeletion::isRetired(this) || !workspace || workspace->isShutDown() || remaining.empty())
    {
        return;
    }

    // The pages of the stopped run without a result are recognized; the checked pages stay as the
    // user left them (the last call: the run changes the phase, every part follows)
    workspace->startRecognition(std::set<PDFInteger>(remaining.cbegin(), remaining.cend()));
}

void PDFAppOcrPanelPart::onCardFailedPages()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    if (PDFDeferredDeletion::isRetired(this) || !sessionData || workspace->isShutDown())
    {
        return;
    }

    // Frame convert-ocr-done-errors-selected: only the failed pages are checked, the first one is shown
    // (a page the run never reached keeps an old Error: no failure of this run, R10c-6)
    std::set<PDFInteger> failed;
    const PDFOCRDocumentState* state = workspace->getState();
    const std::set<PDFInteger> restoredPages(sessionData->runRestoredPages.cbegin(), sessionData->runRestoredPages.cend());
    for (const PDFInteger pageIndex : sessionData->runPages)
    {
        const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
        if (result && result->state == PDFOCRPageState::Error && restoredPages.count(pageIndex) == 0)
        {
            failed.insert(pageIndex);
        }
    }
    if (failed.empty())
    {
        return;
    }

    QPointer<PDFAppOcrWorkspace> guard(workspace);
    workspace->getState()->setCheckedPages(failed);
    if (guard && !guard->isShutDown())
    {
        guard->setCurrentPage(*failed.begin());
    }
}

void PDFAppOcrPanelPart::onCardReview()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFDeferredDeletion::isRetired(this) || !workspace || workspace->isShutDown() || !setCurrentTab(TabReview))
    {
        return;
    }

    // "Review 128 Words": the first word to review from the page the canvas shows (frame 59). The cursor holds it, the
    // tree and the canvas follow it by themselves (the last call: its slots run)
    PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    const PDFOCRReviewWord word = cursor ? cursor->findWordToReview(PDFOCRReviewWord{ workspace->getCurrentPage(), 0 }, true) : PDFOCRReviewWord();
    if (word.isValid())
    {
        cursor->setCurrentWord(word.pageIndex, word.wordId);
    }
}

void PDFAppOcrPanelPart::onCardManageLanguages()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
    if (PDFDeferredDeletion::isRetired(this) || !runtime)
    {
        return;
    }

    // The language manager of stage O5 (the button is hidden until it is built)
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    PDFOCRLanguageManagerRequest request;
    request.engineId = configuration.engineId;
    request.profile = configuration.profile;
    request.modelIds = configuration.languages;
    request.requester = this;
    runtime->openLanguageManager(request);
}

void PDFAppOcrPanelPart::onCardClose()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(m_workspace.data()))
    {
        sessionData->lastReport.reset();
    }
    updateCard();
    updateState();
}

void PDFAppOcrPanelPart::onCardAction()
{
    // The click is on the stack of the card (which the work may replace): from the event loop, what the card says
    const PDFAppOcrResultCard* card = qobject_cast<const PDFAppOcrResultCard*>(sender());
    if (PDFDeferredDeletion::isRetired(this) || !card || m_isCardActionQueued)
    {
        return;
    }
    m_cardActionId = card->getContent().id;
    m_isCardActionQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrPanelPart::onCardActionQueued, Qt::QueuedConnection);
}

void PDFAppOcrPanelPart::onCardActionQueued()
{
    m_isCardActionQueued = false;
    const QString id = std::move(m_cardActionId);
    m_cardActionId.clear();
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFDeferredDeletion::isRetired(this) || !workspace || workspace->isShutDown())
    {
        return;
    }

    if (id == QLatin1String("compressionNotConfirmed"))
    {
        // Frame 35: the preview of the block of the section Output (one dialog, owned by the block); the last call
        if (QWidget* section = getSection(PDFAppOcrSectionSlot::Output))
        {
            if (PDFAppOcrOutputBlock* block = section->findChild<PDFAppOcrOutputBlock*>())
            {
                block->requestPreview();
            }
        }
        return;
    }

    if (id == QLatin1String("regionConflict"))
    {
        // Frame 45: the page of the conflict with its first region selected (the facts of now: the conflict may be gone)
        const PDFAppOcrConfirmFacts& facts = workspace->getConfirmFacts();
        const PDFInteger pageIndex = facts.regionConflictPage;
        if (pageIndex < 0)
        {
            return;
        }
        const std::vector<PDFOCRRegionOverlap> overlaps = PDFOCRRegionEdits(workspace->getState()).getRegionOverlaps(pageIndex);
        const int regionId = overlaps.empty() ? 0 : overlaps.front().firstRegionId;

        // The slots of the parts run: the panel is checked after each call
        QPointer<PDFAppOcrPanelPart> self(this);
        workspace->setCurrentPage(pageIndex);
        if (!self || workspace->isShutDown())
        {
            return;
        }
        if (PDFAppOcrViewOptions* options = PDFAppOcrViewOptions::get(workspace); options && !options->isShowRegions())
        {
            options->setShowRegions(true);
            if (!self || workspace->isShutDown())
            {
                return;
            }
        }
        if (PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(workspace); regions && regionId > 0)
        {
            regions->selectRegion(pageIndex, regionId);
        }
    }
}

void PDFAppOcrPanelPart::onOpenProjectClicked()
{
    // Frame 116: PROJECT's open entry (its flow starts from the event loop itself; a refusal is shown by the part)
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFDeferredDeletion::isRetired(this) || !workspace || workspace->isShutDown())
    {
        return;
    }
    if (PDFAppOcrProjectPart* part = PDFAppOcrProjectPart::get(workspace))
    {
        part->askOpen();
    }
}

void PDFAppOcrPanelPart::onTabChosen(int tab)
{
    if (m_tabStack && tab >= 0 && tab < m_tabStack->count())
    {
        m_tabStack->setCurrentIndex(tab);
    }
}

void PDFAppOcrPanelPart::onSectionChosen(int index)
{
    if (m_sectionStack && index >= 0 && index < m_sectionStack->count())
    {
        m_sectionStack->setCurrentIndex(index);
    }
}

void PDFAppOcrPanelPart::onWorkspaceChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        trackRun();
        updateCard();
        updateState();
    }
}

}   // namespace pdf

#include "moc_pdfappocrpanel.cpp"
