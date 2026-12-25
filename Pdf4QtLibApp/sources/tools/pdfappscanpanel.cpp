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

#include "pdfappscanpanel.h"
#include "pdfapplocale.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfapppagelayout.h"
#include "pdfappplaintext.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentbadges.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfdeferreddeletion.h"
#include "pdfthemefonts.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QRadioButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace pdf
{

/// Functions of this file
class PDFAppScanPanelHelper
{
public:
    PDFAppScanPanelHelper() = delete;

    /// Gap of the sections of a right panel (PDFDocumentToolGUI::getRightPanelSpacing)
    static constexpr int SECTION_SPACING = 14;
    static constexpr int DESTINATION_SPACING = 6;
    static constexpr int STATE_ICON_SIZE = 14;
    static constexpr int QUALITY_LIST_WIDTH = 272;
    static constexpr int MAXIMUM_TOOLTIP_RESOLUTIONS = 12;

    static QString getNone() { return QStringLiteral("–"); }

    /// A section: its header, the card 8 below it
    static QVBoxLayout* createSection(PDFAppToolSectionHeader** header, const QString& title, const QString& objectName, QWidget* parent);

    /// A note of a card: Regular 11, muted
    static PDFAppParagraph* createNote(const QString& text, const QString& objectName, QWidget* parent);

    /// Changes the rows only when they differ (the panel is filled many times during a scan)
    static void setRows(PDFKeyValueList* list, const std::vector<std::pair<QString, QString>>& rows);
};

QVBoxLayout* PDFAppScanPanelHelper::createSection(PDFAppToolSectionHeader** header, const QString& title, const QString& objectName, QWidget* parent)
{
    QWidget* section = new QWidget(parent);
    section->setObjectName(objectName);
    QVBoxLayout* layout = PDFAppPageWidgets::createColumn(section, PDFAppToolPanelBuilder::SECTION_GAP);
    *header = new PDFAppToolSectionHeader(title, QString(), section);
    layout->addWidget(*header);
    parent->layout()->addWidget(section);
    return layout;
}

PDFAppParagraph* PDFAppScanPanelHelper::createNote(const QString& text, const QString& objectName, QWidget* parent)
{
    PDFAppParagraph* note = PDFAppPageWidgets::createText(text, PDFThemeFonts::getFont(QFont::Normal, 11), 13, PDFThemeColors::TextTertiary, parent);
    note->setObjectName(objectName);
    note->setMinimumWidth(1);
    return note;
}

void PDFAppScanPanelHelper::setRows(PDFKeyValueList* list, const std::vector<std::pair<QString, QString>>& rows)
{
    bool isSame = list->getRowCount() == int(rows.size());
    for (int i = 0; isSame && i < int(rows.size()); ++i)
    {
        isSame = list->getKey(i) == rows[size_t(i)].first;
    }
    if (!isSame)
    {
        list->clear();
        for (const std::pair<QString, QString>& row : rows)
        {
            list->addRow(row.first, row.second);
        }
        return;
    }
    for (int i = 0; i < int(rows.size()); ++i)
    {
        if (list->getValue(i) != rows[size_t(i)].second)
        {
            list->setValue(i, rows[size_t(i)].second);
        }
    }
}

// ------------------------------------------------------------------ PDFAppScanResolutionBox

PDFAppScanResolutionBox::PDFAppScanResolutionBox(QWidget* parent) :
    BaseClass(parent)
{
    setRange(PDFDocumentToolScan::MINIMUM_RESOLUTION, PDFDocumentToolScan::MAXIMUM_RESOLUTION);
}

void PDFAppScanResolutionBox::setResolutions(const std::vector<int>& resolutions)
{
    m_resolutions = resolutions;
}

int PDFAppScanResolutionBox::getNeighbor(const std::vector<int>& resolutions, int resolution, int steps)
{
    if (resolutions.empty() || steps == 0)
    {
        return resolution;
    }

    // The first one above, or the last one below, is the first step from a number between two of them
    const qsizetype last = qsizetype(resolutions.size()) - 1;
    qsizetype index = 0;
    if (steps > 0)
    {
        index = std::distance(resolutions.cbegin(), std::upper_bound(resolutions.cbegin(), resolutions.cend(), resolution)) + steps - 1;
    }
    else
    {
        index = std::distance(resolutions.cbegin(), std::lower_bound(resolutions.cbegin(), resolutions.cend(), resolution)) + steps;
    }
    return resolutions[size_t(qBound(qsizetype(0), index, last))];
}

void PDFAppScanResolutionBox::stepBy(int steps)
{
    // A step goes from the number, which is typed and not confirmed yet. The base class steps by one and says the entry
    // at the end of the event: only its value is ours.
    interpretText();
    const int resolution = getNeighbor(m_resolutions, value(), steps);
    BaseClass::stepBy(resolution - value());
}

// ------------------------------------------------------------------ PDFAppScanPanel

PDFAppScanPanel::PDFAppScanPanel(PDFAppScanWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("scanPanel"));
    PDFAppPageWidgets::createColumn(this, PDFAppScanPanelHelper::SECTION_SPACING);
    createProgress();
    createDestination();
    createScanner();
    createSelectedPage();
    createResult();

    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::stateChanged, this, &PDFAppScanPanel::updateState);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::settingsChanged, this, &PDFAppScanPanel::updateState);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::pagesChanged, this, &PDFAppScanPanel::updateState);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::selectionChanged, this, &PDFAppScanPanel::updateSelectedPage);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::scanProgressChanged, this, &PDFAppScanPanel::onProgressChanged);
    }
    updateState();
}

PDFAppScanPanel::~PDFAppScanPanel() = default;

PDFAppOcrChoiceBox* PDFAppScanPanel::getQualityBox() const
{
    return m_qualityBox.data();
}

QRadioButton* PDFAppScanPanel::getNewDocumentRadio() const
{
    return m_newDocumentRadio.data();
}

QRadioButton* PDFAppScanPanel::getAddRadio() const
{
    return m_addRadio.data();
}

PDFTextLink* PDFAppScanPanel::getReloadLink() const
{
    return m_reloadLink.data();
}

void PDFAppScanPanel::createProgress()
{
    m_progressCard = new PDFAppToolProgressCard(this);
    m_progressCard->setObjectName(QStringLiteral("scanProgress"));
    layout()->addWidget(m_progressCard);
    m_noAnswerCallout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), PDFAppScanTexts::getNoAnswerTitle(), QString(), this);
    m_noAnswerCallout->setObjectName(QStringLiteral("scanNoAnswer"));
    m_noAnswerCallout->setCompactStyle();
    layout()->addWidget(m_noAnswerCallout);
}

void PDFAppScanPanel::createDestination()
{
    using Helper = PDFAppScanPanelHelper;

    PDFAppToolSectionHeader* header = nullptr;
    QVBoxLayout* section = Helper::createSection(&header, tr("Destination"), QStringLiteral("scanDestination"), this);

    // The tab of a document: both destinations
    PDFAppToolCard* documentCard = new PDFAppToolCard(header->parentWidget());
    m_documentCard = documentCard;
    documentCard->setFieldSpacing();
    QVBoxLayout* documentLayout = documentCard->getBodyLayout();
    documentLayout->setSpacing(PDFAppScanPanelHelper::DESTINATION_SPACING);
    m_newDocumentRadio = new QRadioButton(tr("New document"), documentCard);
    m_newDocumentRadio->setObjectName(QStringLiteral("scanNewDocument"));
    documentLayout->addWidget(m_newDocumentRadio);
    const QString newDocumentText = tr("The scanned pages become a new PDF in a new tab.");
    m_newDocumentRadio->setAccessibleDescription(newDocumentText);
    documentLayout->addWidget(Helper::createNote(newDocumentText, QStringLiteral("scanNewDocumentNote"), documentCard));
    m_addRadio = new QRadioButton(documentCard);
    m_addRadio->setObjectName(QStringLiteral("scanAddToDocument"));
    m_addRadio->setMinimumWidth(1);
    documentLayout->addWidget(m_addRadio);
    m_addNote = Helper::createNote(QString(), QStringLiteral("scanAddToDocumentNote"), documentCard);
    documentLayout->addWidget(m_addNote);
    section->addWidget(documentCard);
    connect(m_newDocumentRadio.data(), &QRadioButton::clicked, this, &PDFAppScanPanel::onDestinationClicked);
    connect(m_addRadio.data(), &QRadioButton::clicked, this, &PDFAppScanPanel::onDestinationClicked);

    // The own tab: there is nothing to choose
    PDFAppToolCard* newDocumentCard = new PDFAppToolCard(header->parentWidget());
    m_newDocumentCard = newDocumentCard;
    newDocumentCard->setObjectName(QStringLiteral("scanOnlyNewDocument"));
    newDocumentCard->getBodyLayout()->setContentsMargins(3, 5, 3, 5);
    PDFTileRow* newDocumentRow = new PDFTileRow(tr("New document"), tr("The scanned pages become a new PDF in this tab."), QStringLiteral("file-plus"), PDFTileRow::Kind::ListItem, newDocumentCard);
    newDocumentRow->setClickable(false);
    newDocumentCard->getBodyLayout()->addWidget(newDocumentRow);
    section->addWidget(newDocumentCard);
}

void PDFAppScanPanel::createScanner()
{
    using Helper = PDFAppScanPanelHelper;

    PDFAppToolSectionHeader* header = nullptr;
    QVBoxLayout* section = Helper::createSection(&header, tr("Scanner"), QStringLiteral("scanScanner"), this);
    m_reloadLink = new PDFTextLink(tr("Reload devices"), header);
    m_reloadLink->setObjectName(QStringLiteral("scanReloadDevices"));
    connect(m_reloadLink.data(), &PDFTextLink::clicked, this, &PDFAppScanPanel::onReloadClicked);
    header->addTrailingWidget(m_reloadLink);

    PDFAppToolCard* card = new PDFAppToolCard(header->parentWidget());
    card->setFieldSpacing();
    QVBoxLayout* cardLayout = card->getBodyLayout();
    m_recap = new PDFKeyValueList(card);
    m_recap->setObjectName(QStringLiteral("scanRecap"));
    m_recap->setRowGap(PDFAppToolCard::FIELD_ROW_GAP);
    cardLayout->addWidget(m_recap);

    m_resolutionBox = new PDFAppScanResolutionBox(card);
    m_resolutionBox->setObjectName(QStringLiteral("scanResolution"));
    m_resolutionBox->setKeyboardTracking(false);
    m_resolutionBox->setDisplaySuffix(tr("dpi"));
    connect(m_resolutionBox.data(), &PDFSpinBox::valueEntered, this, &PDFAppScanPanel::onResolutionEntered);
    cardLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Resolution"), m_resolutionBox, card));

    m_hugeCallout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), tr("Very large pages"), QString(), card);
    m_hugeCallout->setObjectName(QStringLiteral("scanHugePages"));
    m_hugeCallout->setCompactStyle();
    cardLayout->addWidget(m_hugeCallout);

    m_sheetsBox = new PDFSpinBox(card);
    m_sheetsBox->setObjectName(QStringLiteral("scanSheets"));
    m_sheetsBox->setKeyboardTracking(false);
    m_sheetsBox->setRange(0, MAXIMUM_SHEET_COUNT);
    m_sheetsBox->setSpecialValueText(tr("All"));
    m_sheetsBox->setToolTip(tr("How many sheets of the feeder are scanned"));
    connect(m_sheetsBox.data(), &PDFSpinBox::valueEntered, this, &PDFAppScanPanel::onSheetsEntered);
    m_sheetsRow = PDFAppToolCard::createFieldRow(tr("Sheets"), m_sheetsBox, card);
    cardLayout->addWidget(m_sheetsRow);
    m_sheetsHint = Helper::createNote(QString(), QStringLiteral("scanSheetsHint"), card);
    cardLayout->addWidget(m_sheetsHint);

    using Quality = PDFScannedPageCoder::Quality;
    m_qualityBox = new PDFAppOcrChoiceBox(QStringLiteral("scanQuality"), Helper::QUALITY_LIST_WIDTH, card);
    std::vector<PDFAppOcrChoice> qualities;
    for (const auto& [quality, iconName] : { std::pair{ Quality::Standard, QStringLiteral("file-text") }, std::pair{ Quality::High, QStringLiteral("image") }, std::pair{ Quality::Lossless, QStringLiteral("grid") } })
    {
        PDFAppOcrChoice choice;
        choice.value = int(quality);
        choice.title = PDFAppScanTexts::getQualityTitle(quality);
        choice.description = PDFAppScanTexts::getQualityDescription(quality);
        choice.iconName = iconName;
        qualities.push_back(std::move(choice));
    }
    m_qualityBox->setChoices(qualities);
    connect(m_qualityBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppScanPanel::onQualityChosen);
    cardLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Quality"), m_qualityBox, card));

    QWidget* stateRow = new QWidget(card);
    QHBoxLayout* stateLayout = new QHBoxLayout(stateRow);
    stateLayout->setContentsMargins(0, 0, 0, 0);
    stateLayout->setSpacing(6);
    m_stateIcon = new PDFIconBadge(QString(), Helper::STATE_ICON_SIZE, Helper::STATE_ICON_SIZE, stateRow);
    m_stateIcon->setObjectName(QStringLiteral("scanStateIcon"));
    m_stateIcon->setRadius(0.0);
    stateLayout->addWidget(m_stateIcon, 0, Qt::AlignTop);
    m_stateText = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(QFont::Normal, 11), 13, PDFThemeColors::TextSecondary, stateRow);
    m_stateText->setObjectName(QStringLiteral("scanState"));
    m_stateText->setMinimumWidth(1);
    stateLayout->addWidget(m_stateText, 1);
    cardLayout->addWidget(stateRow);
    section->addWidget(card);
}

void PDFAppScanPanel::createSelectedPage()
{
    PDFAppToolSectionHeader* header = nullptr;
    QVBoxLayout* section = PDFAppScanPanelHelper::createSection(&header, tr("Selected page"), QStringLiteral("scanSelectedPageSection"), this);
    m_selectedPageSection = header->parentWidget();
    m_selectedPageTag = new PDFTag(QString(), header);
    m_selectedPageTag->setObjectName(QStringLiteral("scanSelectedPageTag"));
    header->addTitleWidget(m_selectedPageTag);
    PDFAppToolCard* card = new PDFAppToolCard(header->parentWidget());
    m_selectedPage = new PDFKeyValueList(card);
    m_selectedPage->setObjectName(QStringLiteral("scanSelectedPage"));
    card->getBodyLayout()->addWidget(m_selectedPage);
    section->addWidget(card);
}

void PDFAppScanPanel::createResult()
{
    PDFAppToolSectionHeader* header = nullptr;
    QVBoxLayout* section = PDFAppScanPanelHelper::createSection(&header, tr("Result"), QStringLiteral("scanResultSection"), this);
    PDFAppToolCard* card = new PDFAppToolCard(header->parentWidget());
    m_result = new PDFKeyValueList(card);
    m_result->setObjectName(QStringLiteral("scanResult"));
    card->getBodyLayout()->addWidget(m_result);
    section->addWidget(card);
}

// ------------------------------------------------------------------ the state

void PDFAppScanPanel::setDestination(const PDFAppScanDestination& destination)
{
    if (m_destination != destination)
    {
        m_destination = destination;
        updateDestination();
    }
}

void PDFAppScanPanel::updateState()
{
    updateProgress();
    updateDestination();
    updateSettings();
    updateSelectedPage();
    updateResult();
}

void PDFAppScanPanel::onProgressChanged()
{
    updateProgress();
}

void PDFAppScanPanel::updateProgress()
{
    using Tone = PDFAppScanStateLine::Tone;

    const bool isScanning = m_workspace && m_workspace->isScanning();
    if (isScanning)
    {
        m_progressCard->setProgress(m_workspace->getScanSnapshot().percentage, PDFAppScanTexts::getProgressTitle(m_workspace), PDFAppScanTexts::getProgressText(m_workspace), QString());
    }
    m_progressCard->setVisible(isScanning);
    const QString noAnswerText = PDFAppScanTexts::getNoAnswerText(m_workspace);
    m_noAnswerCallout->setTexts(PDFAppScanTexts::getNoAnswerTitle(), noAnswerText);
    m_noAnswerCallout->setVisible(!noAnswerText.isEmpty());

    const PDFAppScanStateLine line = PDFAppScanTexts::getStateLine(m_workspace);
    switch (line.tone)
    {
        case Tone::Good:
            m_stateIcon->setIconName(QStringLiteral("check-circle"));
            m_stateIcon->setColors(std::nullopt, PDFThemeColors::AccentGreenIcon);
            break;
        case Tone::Busy:
            m_stateIcon->setIconName(QStringLiteral("refresh-cw"));
            m_stateIcon->setColors(std::nullopt, PDFThemeColors::IconDefault);
            break;
        case Tone::Warning:
            m_stateIcon->setIconName(QStringLiteral("alert-triangle"));
            m_stateIcon->setColors(std::nullopt, PDFThemeColors::AccentAmberIcon);
            break;
        case Tone::Error:
            m_stateIcon->setIconName(QStringLiteral("alert-circle"));
            m_stateIcon->setColors(std::nullopt, PDFThemeColors::IconDanger);
            break;
    }
    if (m_stateText->text() != line.text)
    {
        m_stateText->setText(line.text);
    }
}

void PDFAppScanPanel::updateDestination()
{
    using Phase = PDFAppScanWorkspace::Phase;

    const bool isUsable = m_workspace && m_workspace->isEditable() && m_workspace->getPhase() != Phase::Unavailable;
    m_documentCard->setVisible(m_destination.hasDocument);
    m_newDocumentCard->setVisible(!m_destination.hasDocument);
    {
        const QSignalBlocker newDocumentBlocker(m_newDocumentRadio);
        const QSignalBlocker addBlocker(m_addRadio);
        QRadioButton* chosenRadio = m_destination.isAddedToDocument ? m_addRadio.data() : m_newDocumentRadio.data();
        chosenRadio->setChecked(true);
    }
    m_newDocumentRadio->setEnabled(isUsable);
    m_addRadio->setEnabled(isUsable && m_destination.addRefusal.isEmpty());

    const QString pageCount = PDFAppLocale::formatNumber(m_destination.documentPageCount);
    const QString note = m_destination.addRefusal.isEmpty() ? tr("The pages are added after the last page, %1.").arg(pageCount) : m_destination.addRefusal;
    m_addNote->setText(note);
    m_addRadio->setAccessibleDescription(note);
    updateDocumentName();
}

void PDFAppScanPanel::updateDocumentName()
{
    // The card is as wide as the panel; the indicator and its gap take 28 px of the radio button
    constexpr int INDICATOR_WIDTH = 28;
    const QString text = tr("Add to %1").arg(PDFAppPlainText::isolate(m_destination.documentName));
    const int width = this->width() - 2 * PDFAppToolCard::PADDING_H - INDICATOR_WIDTH;
    const QString elidedText = width > 0 ? QFontMetrics(m_addRadio->font()).elidedText(text, Qt::ElideRight, width) : text;
    m_addRadio->setText(PDFAppPageWidgets::escapeMnemonic(elidedText));
    m_addRadio->setAccessibleName(text);
    m_addRadio->setToolTip(elidedText != text ? PDFAppPlainText::toToolTip(text) : QString());
}

void PDFAppScanPanel::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    updateDocumentName();
}

void PDFAppScanPanel::updateSettings()
{
    using Phase = PDFAppScanWorkspace::Phase;
    using Helper = PDFAppScanPanelHelper;

    const Phase phase = m_workspace ? m_workspace->getPhase() : Phase::Unavailable;
    const bool isEditable = m_workspace && m_workspace->isEditable();
    const PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    const PDFScanSourceCapabilities* source = m_workspace ? m_workspace->getSourceCapabilities() : nullptr;
    const bool hasPages = m_workspace && !m_workspace->getPages().empty();

    // Without an answer of the scanner nothing is known of the scan to come
    const bool isKnown = source != nullptr;
    const bool hasScanner = m_workspace && !m_workspace->getDevice().id.isEmpty();
    std::vector<std::pair<QString, QString>> rows;
    rows.emplace_back(tr("Scanner"), hasScanner || phase == Phase::Searching ? PDFAppScanTexts::getScannerName(m_workspace) : tr("None"));
    rows.emplace_back(tr("Source"), isKnown ? PDFAppScanTexts::getSourceTitle(settings.source) : Helper::getNone());
    rows.emplace_back(tr("Mode"), isKnown ? PDFAppScanTexts::getModeTitle(settings.mode) : Helper::getNone());
    rows.emplace_back(tr("Paper"), isKnown ? PDFAppScanTexts::getPaperTitle(settings.paper, settings.source) : Helper::getNone());
    if (isKnown && settings.paper == PDFAppScanPaper::Custom)
    {
        rows.emplace_back(tr("Area"), PDFAppScanTexts::getSizeText(m_workspace->getScanArea().size()));
    }
    Helper::setRows(m_recap, rows);

    // The scanner cannot be searched for twice at once; where the canvas has the same button, one is enough
    m_reloadLink->setVisible(phase != Phase::Unavailable && phase != Phase::Searching && (phase != Phase::NoScanner || hasPages));
    m_reloadLink->setEnabled(isEditable && m_workspace->canRefreshDevices());

    const bool isScannerUsable = isEditable && isKnown && phase == Phase::Ready;
    const std::vector<int> resolutions = source ? source->resolutions : std::vector<int>();
    m_resolutionBox->setResolutions(resolutions);
    if (m_resolutionBox->value() != settings.resolution)
    {
        m_resolutionBox->setValue(settings.resolution);
    }
    m_resolutionBox->setEnabled(isScannerUsable);
    QStringList resolutionTexts;
    for (const int resolution : resolutions)
    {
        resolutionTexts << PDFAppScanTexts::getResolutionTitle(resolution);
    }
    m_resolutionBox->setToolTip(resolutions.empty() || int(resolutions.size()) > Helper::MAXIMUM_TOOLTIP_RESOLUTIONS ? QString() : tr("The scanner offers %1").arg(resolutionTexts.join(QStringLiteral(", "))));

    // A page, which cannot be stored, is refused before the scanner works on it for minutes
    const bool isTooLarge = isKnown && m_workspace->isPageTooLarge();
    const bool isHuge = isKnown && PDFAppScanTexts::isResolutionHuge(settings.resolution);
    if (isTooLarge)
    {
        m_hugeCallout->setTexts(tr("The page is too large"), PDFAppScanTexts::getTooLargeText(settings.resolution, m_workspace->getLargestPossibleResolution()));
    }
    else if (isHuge)
    {
        m_hugeCallout->setTexts(tr("Very large pages"), PDFAppScanTexts::getHugeResolutionText(settings.resolution));
    }
    m_hugeCallout->setVisible(isTooLarge || isHuge);

    // The glass has one page; an automatic source may take the sheets of the feeder
    const bool hasSheets = settings.source != PDFScanSource::Flatbed;
    m_sheetsRow->setVisible(hasSheets);
    if (m_sheetsBox->value() != settings.sheetCount)
    {
        m_sheetsBox->setValue(settings.sheetCount);
    }
    m_sheetsBox->setEnabled(isScannerUsable);
    const QString sheetsHint = isKnown ? PDFAppScanTexts::getSheetsHint(settings.source, settings.sheetCount) : QString();
    m_sheetsHint->setText(sheetsHint);
    m_sheetsHint->setVisible(!sheetsHint.isEmpty());

    m_qualityBox->setValue(int(settings.quality));
    m_qualityBox->setEnabled(isEditable && phase != Phase::Unavailable && phase != Phase::NoScanner);
}

void PDFAppScanPanel::updateSelectedPage()
{
    const int index = m_workspace ? m_workspace->getPageIndex(m_workspace->getCurrentPageId()) : -1;
    m_selectedPageSection->setVisible(index >= 0);
    if (index < 0)
    {
        return;
    }

    const std::vector<PDFAppScanPageItem>& pages = m_workspace->getPages();
    const PDFAppScanPageItem& item = pages[size_t(index)];
    m_selectedPageTag->setText(tr("%1 of %2").arg(PDFAppLocale::formatNumber(index + 1), PDFAppLocale::formatNumber(qint64(pages.size()))));
    std::vector<std::pair<QString, QString>> rows;
    rows.emplace_back(tr("Size"), PDFAppScanTexts::getPageSizeText({ item }));
    rows.emplace_back(tr("Scanned at"), PDFAppScanTexts::getScannedAtText(item.page));
    const QString turnText = PDFAppScanTexts::getTurnText(item.turn);
    if (!turnText.isEmpty())
    {
        rows.emplace_back(tr("Turned"), turnText);
    }
    PDFAppScanPanelHelper::setRows(m_selectedPage, rows);
}

void PDFAppScanPanel::updateResult()
{
    using Helper = PDFAppScanPanelHelper;

    const std::vector<PDFAppScanPageItem> pages = m_workspace ? m_workspace->getPages() : std::vector<PDFAppScanPageItem>();
    const int blankCount = PDFAppScanTexts::getBlankPageCount(pages);
    const QString pageCount = PDFAppLocale::formatNumber(qint64(pages.size()));
    std::vector<std::pair<QString, QString>> rows;
    rows.emplace_back(tr("Scanned pages"), blankCount > 0 ? tr("%1 · %2 blank").arg(pageCount, PDFAppLocale::formatNumber(blankCount)) : pageCount);
    rows.emplace_back(tr("Page size"), PDFAppScanTexts::getPageSizeText(pages));
    rows.emplace_back(tr("Estimated size"), pages.empty() ? Helper::getNone() : PDFDocumentToolFormat::formatSize(m_workspace->getEstimatedSize()));
    Helper::setRows(m_result, rows);
}

// ------------------------------------------------------------------ the user

void PDFAppScanPanel::changeSettings(const PDFAppScanSettings& settings)
{
    if (!m_workspace)
    {
        return;
    }

    // What the scanner does not offer was adjusted: the field shows it also when the settings have not changed (no
    // signal comes then)
    QPointer<PDFAppScanPanel> guard(this);
    m_workspace->setSettings(settings);
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateSettings();
    }
}

void PDFAppScanPanel::commitEntries()
{
    QPointer<PDFAppScanPanel> guard(this);
    m_resolutionBox->commitEntry();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        m_sheetsBox->commitEntry();
    }
}

void PDFAppScanPanel::focusResolution()
{
    m_resolutionBox->setFocus(Qt::ShortcutFocusReason);
    m_resolutionBox->selectAll();
}

void PDFAppScanPanel::onDestinationClicked()
{
    // The GUI decides; without its new destination the buttons show the present one again
    QPointer<PDFAppScanPanel> guard(this);
    Q_EMIT destinationChosen(m_addRadio->isChecked());
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateDestination();
    }
}

void PDFAppScanPanel::onResolutionEntered(int value)
{
    PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    settings.resolution = value;
    changeSettings(settings);
}

void PDFAppScanPanel::onSheetsEntered(int value)
{
    PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    settings.sheetCount = value;
    changeSettings(settings);
}

void PDFAppScanPanel::onQualityChosen(int value)
{
    PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    settings.quality = PDFScannedPageCoder::Quality(value);
    changeSettings(settings);
}

void PDFAppScanPanel::onReloadClicked()
{
    if (m_workspace)
    {
        m_workspace->refreshDevices();
    }
}

}   // namespace pdf

#include "moc_pdfappscanpanel.cpp"
