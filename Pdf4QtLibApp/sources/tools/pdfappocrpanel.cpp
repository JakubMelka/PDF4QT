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
#include "pdfappocrfeatures.h"
#include "pdfappocrphase.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelparts.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfsidetabrow.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>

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
    layout->addWidget(tabRow);
    m_tabRow = tabRow;
    PDFAppOcrFeatures::apply(tabRow, PDFAppOcrFeature::PanelTabs);

    QScrollArea* scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("ocrTabScrollArea"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->viewport()->setAutoFillBackground(false);
    PDFWidgetStyleProperties::set(scrollArea, PDFWidgetStyleProperties::OVERLAY_SCROLL_BARS);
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

    tabRow->setCurrentIndex(TabSettings);
    tabStack->setCurrentIndex(TabSettings);

    // The row is a child: a plain connection
    connect(tabRow, &PDFSideTabRow::tabChosen, this, &PDFAppOcrPanelPart::onTabChosen);

    if (workspace)
    {
        // The workspace is outside of the subtree of the part
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrPanelPart::onWorkspaceChanged);
    }
    updateState();
}

PDFAppOcrPanelPart::~PDFAppOcrPanelPart()
{

}

void PDFAppOcrPanelPart::registerPart()
{
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::PanelTabs, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::NoEngineNotice, true);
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

    // b. "Recognize Again (45 Pages)" (stage O2)
    QWidget* againSlot = new QWidget(page);
    againSlot->setObjectName(QStringLiteral("ocrAgainSlot"));
    QVBoxLayout* againLayout = new QVBoxLayout(againSlot);
    againLayout->setContentsMargins(0, 0, 0, 0);
    againLayout->setSpacing(ITEM_GAP);
    layout->addWidget(againSlot);
    m_againSlot = againSlot;
    PDFAppOcrFeatures::apply(againSlot, PDFAppOcrFeature::Recognition);

    // c. The second level and its sections: a section exists when a stage contributed a block
    PDFSegmentedControl* sectionControl = new PDFSegmentedControl(page);
    sectionControl->setObjectName(QStringLiteral("ocrSections"));
    layout->addWidget(sectionControl);
    m_sectionControl = sectionControl;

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
            // Nothing was built for the section: it has no segment (the widget was never shown)
            section->hide();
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
    sectionControl->setVisible(m_sections.size() >= 2);
    sectionStack->setVisible(!m_sections.empty());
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
    if (PDFSideTabRow* tabRow = m_tabRow.data())
    {
        int shownTabs = 1;
        for (const auto& [tab, feature] : { std::make_pair(int(TabReview), PDFAppOcrFeature::ReviewTab), std::make_pair(int(TabFind), PDFAppOcrFeature::FindTab) })
        {
            const bool isBuilt = PDFAppOcrFeatures::apply(tabRow->getTabButton(tab), feature);
            tabRow->setTabEnabled(tab, isBuilt && hasResults, hasResults ? QString() : getTabUnavailableText(tab));
            shownTabs += isBuilt ? 1 : 0;
        }
        PDFAppOcrFeatures::apply(tabRow, PDFAppOcrFeature::PanelTabs, shownTabs >= 2);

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
        updateState();
    }
}

}   // namespace pdf

#include "moc_pdfappocrpanel.cpp"
