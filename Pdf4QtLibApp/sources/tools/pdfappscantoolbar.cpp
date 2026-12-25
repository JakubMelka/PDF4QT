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

#include "pdfappscantoolbar.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfapppagelayout.h"
#include "pdfappplaintext.h"
#include "pdfappscantexts.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfthemefonts.h"

#include <QFontMetrics>

#include <algorithm>
#include <array>

namespace pdf
{

/// Functions of this file
class PDFAppScanToolbarHelper
{
public:
    PDFAppScanToolbarHelper() = delete;

    static QString getSourceIcon(PDFScanSource source);
    static QString getPaperIcon(PDFAppScanPaper paper);
    static PDFThemeColors::Color getModeColor(PDFScanMode mode);
    static QString getScannerDescription(const PDFScannerDevice& device, const PDFScannerCapabilities* capabilities);
};

QString PDFAppScanToolbarHelper::getSourceIcon(PDFScanSource source)
{
    switch (source)
    {
        case PDFScanSource::Automatic:
            return QStringLiteral("detect");
        case PDFScanSource::Flatbed:
            return QStringLiteral("image");
        case PDFScanSource::Feeder:
            return QStringLiteral("layers");
        case PDFScanSource::FeederBothSides:
            return QStringLiteral("columns");
    }
    return QString();
}

QString PDFAppScanToolbarHelper::getPaperIcon(PDFAppScanPaper paper)
{
    switch (paper)
    {
        case PDFAppScanPaper::Automatic:
            return QStringLiteral("detect");
        case PDFAppScanPaper::WholeArea:
            return QStringLiteral("maximize");
        case PDFAppScanPaper::Custom:
            return QStringLiteral("crop");
        default:
            return QStringLiteral("file");
    }
}

PDFThemeColors::Color PDFAppScanToolbarHelper::getModeColor(PDFScanMode mode)
{
    // Samples of a page, the same in both themes
    switch (mode)
    {
        case PDFScanMode::Color:
            return PDFThemeColors::SampleBlue;
        case PDFScanMode::Grayscale:
            return PDFThemeColors::SampleGrayMid;
        case PDFScanMode::BlackAndWhite:
            return PDFThemeColors::SampleBlack;
    }
    return PDFThemeColors::SampleBlack;
}

QString PDFAppScanToolbarHelper::getScannerDescription(const PDFScannerDevice& device, const PDFScannerCapabilities* capabilities)
{
    // What the scanner has is known of the chosen one only; the others say their manufacturer, unless the name does
    if (capabilities)
    {
        QStringList sources;
        for (const PDFScanSourceCapabilities& source : capabilities->sources)
        {
            sources << PDFAppScanTexts::getSourceTitle(source.source);
        }
        return sources.join(QStringLiteral(" · "));
    }
    QStringList parts;
    for (const QString& text : { device.manufacturer, device.model })
    {
        if (!text.isEmpty() && !device.name.contains(text, Qt::CaseInsensitive))
        {
            parts << text;
        }
    }
    return parts.join(QStringLiteral(" · "));
}

// ------------------------------------------------------------------ PDFAppScanToolbar

PDFAppScanToolbar::PDFAppScanToolbar(PDFAppScanWorkspace* workspace, PDFAppToolPanelBuilder& builder, PDFAppToolToolbar* toolbar, PDFAppDocumentView* view) :
    BaseClass(builder.getWidget()),
    m_workspace(workspace)
{
    // The widths of the panels of the frame convert-scan-menus
    m_scannerMenu = addMenu(builder, toolbar, view, QStringLiteral("scanScanner"), QStringLiteral("scanner"), 260);
    m_sourceMenu = addMenu(builder, toolbar, view, QStringLiteral("scanSource"), QStringLiteral("layers"), 260);
    m_modeMenu = addMenu(builder, toolbar, view, QStringLiteral("scanMode"), QStringLiteral("droplet"), 248);
    m_resolutionMenu = addMenu(builder, toolbar, view, QStringLiteral("scanResolution"), QStringLiteral("dpi"), 300);
    m_paperMenu = addMenu(builder, toolbar, view, QStringLiteral("scanPaper"), QStringLiteral("file"), 260);
    builder.addActionDivider();
    m_previewButton = builder.addToggleButton(QStringLiteral("scanPreviewButton"), tr("Preview"), QStringLiteral("eye"));
    m_scanButton = builder.addAction(tr("Scan"), QStringLiteral("play"), this, &PDFAppScanToolbar::onScanClicked);
    m_scanButton->setObjectName(QStringLiteral("scanButton"));

    connect(m_scannerMenu.data(), &PDFAppScanMenu::chosen, this, &PDFAppScanToolbar::onScannerChosen);
    connect(m_sourceMenu.data(), &PDFAppScanMenu::chosen, this, &PDFAppScanToolbar::onSourceChosen);
    connect(m_modeMenu.data(), &PDFAppScanMenu::chosen, this, &PDFAppScanToolbar::onModeChosen);
    connect(m_resolutionMenu.data(), &PDFAppScanMenu::chosen, this, &PDFAppScanToolbar::onResolutionChosen);
    connect(m_paperMenu.data(), &PDFAppScanMenu::chosen, this, &PDFAppScanToolbar::onPaperChosen);
    connect(m_previewButton.data(), &QToolButton::clicked, this, &PDFAppScanToolbar::onPreviewClicked);

    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::stateChanged, this, &PDFAppScanToolbar::updateState);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::settingsChanged, this, &PDFAppScanToolbar::updateState);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::pagesChanged, this, &PDFAppScanToolbar::updateState);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::previewChanged, this, &PDFAppScanToolbar::updateState);
    }
    updateState();
}

PDFAppScanToolbar::~PDFAppScanToolbar() = default;

PDFAppScanMenu* PDFAppScanToolbar::addMenu(PDFAppToolPanelBuilder& builder, PDFAppToolToolbar* toolbar, PDFAppDocumentView* view, const QString& objectName, const QString& iconName, int width)
{
    QToolButton* button = PDFAppDocumentToolbar::createToolbarMenuButton(objectName + QStringLiteral("Button"), iconName, builder.getWidget());
    builder.addWidget(button);
    PDFAppScanMenu* menu = new PDFAppScanMenu(view, width, button);
    menu->setObjectName(objectName + QStringLiteral("Menu"));
    if (toolbar)
    {
        toolbar->addPanel(button, menu);
    }
    return menu;
}

void PDFAppScanToolbar::setButtonTexts(const PDFAppScanMenu* menu, const QString& text, const QString& label, const QString& value)
{
    if (QToolButton* button = menu ? menu->getButton() : nullptr)
    {
        // The name of a scanner is data: no mnemonic, no rich text
        const QString fullText = tr("%1: %2").arg(label, value);
        button->setText(PDFAppPageWidgets::escapeMnemonic(text));
        button->setToolTip(PDFAppPlainText::toToolTip(fullText));
        button->setAccessibleName(fullText);
    }
}

std::vector<int> PDFAppScanToolbar::getMenuResolutions(const std::vector<int>& offered, int chosen)
{
    if (int(offered.size()) <= MAXIMUM_RESOLUTIONS)
    {
        return offered;
    }

    constexpr std::array<int, 6> USUAL_RESOLUTIONS = { 75, 150, 200, 300, 600, 1200 };
    std::vector<int> resolutions;
    for (const int resolution : offered)
    {
        if (resolution == chosen || std::find(USUAL_RESOLUTIONS.cbegin(), USUAL_RESOLUTIONS.cend(), resolution) != USUAL_RESOLUTIONS.cend())
        {
            resolutions.push_back(resolution);
        }
    }
    return resolutions;
}

// ------------------------------------------------------------------ the state

void PDFAppScanToolbar::updateState()
{
    using Phase = PDFAppScanWorkspace::Phase;
    if (!m_scannerMenu || !m_sourceMenu || !m_modeMenu || !m_resolutionMenu || !m_paperMenu || !m_previewButton || !m_scanButton)
    {
        return;
    }

    const Phase phase = m_workspace ? m_workspace->getPhase() : Phase::Unavailable;
    const bool isEditable = m_workspace && m_workspace->isEditable();
    updateScannerMenu();
    updateSettingsMenus();

    // Without a scanner its menu still offers Reload devices; the scanner, which cannot be used, can be changed
    m_scannerMenu->getButton()->setEnabled(isEditable && phase != Phase::Unavailable && phase != Phase::Searching);
    const bool hasSource = isEditable && phase == Phase::Ready && m_workspace->getSourceCapabilities();
    for (const QPointer<PDFAppScanMenu>& menu : { m_sourceMenu, m_modeMenu, m_resolutionMenu, m_paperMenu })
    {
        menu->getButton()->setEnabled(hasSource);
    }

    // A shown preview can always be hidden; with the feeder chosen none is shown
    const bool isPreviewShown = m_workspace && m_workspace->isPreviewShown();
    m_previewButton->setEnabled(m_workspace && (m_workspace->canPreview() || (isPreviewShown && isEditable)));
    m_previewButton->setChecked(isPreviewShown);
    const QString previewToolTip = isPreviewShown ? tr("Hide the preview") : tr("Preview – a quick picture of the glass, where you choose what is scanned");
    m_previewButton->setToolTip(hasSource && !m_workspace->getSourceCapabilities()->hasPreview && !isPreviewShown ? tr("Preview – only for the glass of a scanner, a feeder would take the sheet in") : previewToolTip);

    const bool hasPages = m_workspace && !m_workspace->getPages().empty();
    const QString scanText = hasPages ? tr("Scan More") : tr("Scan");
    m_scanButton->setText(scanText);
    m_scanButton->setAccessibleName(scanText);
    const QString refusal = PDFAppScanTexts::getScanRefusal(m_workspace);
    m_scanButton->setToolTip(!refusal.isEmpty() ? refusal : (hasPages ? tr("Scan More – the pages come after the last one") : scanText));
    m_scanButton->setEnabled(m_workspace && m_workspace->canScan());
}

void PDFAppScanToolbar::updateScannerMenu()
{
    using Helper = PDFAppScanToolbarHelper;

    std::vector<PDFAppScanMenuRow> rows;
    std::optional<int> chosen;
    m_deviceIds.clear();
    const QString deviceId = m_workspace ? m_workspace->getSettings().deviceId : QString();
    for (const PDFScannerDevice& device : m_workspace ? m_workspace->getDevices() : std::vector<PDFScannerDevice>())
    {
        PDFAppScanMenuRow row;
        row.value = int(m_deviceIds.size());
        row.title = device.name;
        row.description = Helper::getScannerDescription(device, device.id == deviceId ? m_workspace->getCapabilities() : nullptr);
        row.iconName = QStringLiteral("scanner");
        row.isDataTitle = true;
        if (device.id == deviceId)
        {
            chosen = row.value;
        }
        m_deviceIds << device.id;
        rows.push_back(std::move(row));
    }

    PDFAppScanMenuRow reloadRow;
    reloadRow.value = ROW_RELOAD;
    reloadRow.title = tr("Reload devices");
    reloadRow.description = tr("Look for scanners again");
    reloadRow.iconName = QStringLiteral("refresh-cw");
    reloadRow.kind = PDFAppScanMenuRow::Kind::Command;
    reloadRow.isEnabled = m_workspace && m_workspace->canRefreshDevices();
    reloadRow.hasDividerBefore = !rows.empty();
    rows.push_back(std::move(reloadRow));
    m_scannerMenu->setRows(rows, chosen);

    // A long name is elided in the button, its tooltip has the whole one
    const QString name = PDFAppScanTexts::getScannerName(m_workspace);
    const QFontMetrics metrics(PDFThemeFonts::getFont(QFont::Medium, 13));
    setButtonTexts(m_scannerMenu, metrics.elidedText(name, Qt::ElideRight, MAXIMUM_NAME_WIDTH), tr("Scanner"), name);
}

void PDFAppScanToolbar::updateSettingsMenus()
{
    using Helper = PDFAppScanToolbarHelper;

    const PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    setButtonTexts(m_sourceMenu, PDFAppScanTexts::getSourceShortTitle(settings.source), tr("Source"), PDFAppScanTexts::getSourceTitle(settings.source));
    setButtonTexts(m_modeMenu, PDFAppScanTexts::getModeTitle(settings.mode), tr("Mode"), PDFAppScanTexts::getModeTitle(settings.mode));
    setButtonTexts(m_resolutionMenu, PDFAppScanTexts::getResolutionTitle(settings.resolution), tr("Resolution"), PDFAppScanTexts::getResolutionTitle(settings.resolution));
    const QString paperTitle = PDFAppScanTexts::getPaperTitle(settings.paper, settings.source);
    setButtonTexts(m_paperMenu, paperTitle, tr("Paper"), paperTitle);

    const PDFScannerCapabilities* capabilities = m_workspace ? m_workspace->getCapabilities() : nullptr;
    const PDFScanSourceCapabilities* source = m_workspace ? m_workspace->getSourceCapabilities() : nullptr;
    if (!capabilities || !source)
    {
        // The buttons are disabled, their menus are filled when the scanner has answered
        return;
    }

    std::vector<PDFAppScanMenuRow> sourceRows;
    for (const PDFScanSourceCapabilities& offered : capabilities->sources)
    {
        PDFAppScanMenuRow row;
        row.value = int(offered.source);
        row.title = PDFAppScanTexts::getSourceTitle(offered.source);
        row.description = PDFAppScanTexts::getSourceDescription(offered.source);
        row.iconName = Helper::getSourceIcon(offered.source);
        sourceRows.push_back(std::move(row));
    }
    m_sourceMenu->setRows(sourceRows, int(settings.source));

    std::vector<PDFAppScanMenuRow> modeRows;
    for (const PDFScanMode mode : PDFAppScanSettings::getOfferedModes(*source))
    {
        PDFAppScanMenuRow row;
        row.value = int(mode);
        row.title = PDFAppScanTexts::getModeTitle(mode);
        row.description = PDFAppScanTexts::getModeDescription(mode);
        row.swatchColor = Helper::getModeColor(mode);
        modeRows.push_back(std::move(row));
    }
    m_modeMenu->setRows(modeRows, int(settings.mode));

    std::vector<PDFAppScanMenuRow> resolutionRows;
    const QSizeF scanSize = m_workspace->getScanArea().size();
    const QSizeF pageSize = scanSize.isEmpty() ? source->maximumSize : scanSize;
    for (const int resolution : getMenuResolutions(source->resolutions, settings.resolution))
    {
        PDFAppScanMenuRow row;
        row.value = resolution;
        row.title = PDFAppScanTexts::getResolutionTitle(resolution);
        const bool isTooLarge = !scanSize.isEmpty() && !PDFScannedPageCoder::isStorable(scanSize, resolution);
        row.description = isTooLarge ? tr("Too large for this paper") : PDFAppScanTexts::getResolutionDescription(resolution, pageSize, settings.mode);
        row.iconName = QStringLiteral("dpi");
        resolutionRows.push_back(std::move(row));
    }
    if (int(source->resolutions.size()) > MAXIMUM_RESOLUTIONS)
    {
        PDFAppScanMenuRow row;
        row.value = ROW_CUSTOM_RESOLUTION;
        row.title = tr("Custom");
        row.description = tr("Type %1 to %2 in the Scanner panel").arg(PDFAppScanTexts::getResolutionTitle(source->resolutions.front()), PDFAppScanTexts::getResolutionTitle(source->resolutions.back()));
        row.iconName = QStringLiteral("sliders");
        row.kind = PDFAppScanMenuRow::Kind::Command;
        row.hasDividerBefore = true;
        resolutionRows.push_back(std::move(row));
    }
    m_resolutionMenu->setRows(resolutionRows, settings.resolution);

    // Custom area is made by the frame of the preview: the menu shows it only while it is chosen
    std::vector<PDFAppScanMenuRow> paperRows;
    bool hasDivider = false;
    for (const PDFAppScanPaper paper : PDFAppScanSettings::getOfferedPapers(*source))
    {
        if (paper == PDFAppScanPaper::Custom && settings.paper != PDFAppScanPaper::Custom)
        {
            continue;
        }

        PDFAppScanMenuRow row;
        row.value = int(paper);
        row.title = PDFAppScanTexts::getPaperTitle(paper, settings.source);
        row.iconName = Helper::getPaperIcon(paper);
        switch (paper)
        {
            case PDFAppScanPaper::Automatic:
                row.description = tr("The scanner finds the size");
                break;
            case PDFAppScanPaper::WholeArea:
                row.description = settings.source == PDFScanSource::Flatbed ? tr("%1, to the edges").arg(PDFAppScanTexts::getSizeText(source->maximumSize)) : PDFAppScanTexts::getSizeText(source->maximumSize);
                break;
            case PDFAppScanPaper::Custom:
                row.description = tr("%1, the frame of the preview").arg(PDFAppScanTexts::getSizeText(scanSize));
                break;
            default:
                row.description = PDFAppScanTexts::getSizeText(PDFAppScanSettings::getPaperSize(paper));
                break;
        }
        const bool isBelowDivider = paper == PDFAppScanPaper::WholeArea || paper == PDFAppScanPaper::Custom;
        row.hasDividerBefore = isBelowDivider && !hasDivider && !paperRows.empty();
        hasDivider = hasDivider || isBelowDivider;
        paperRows.push_back(std::move(row));
    }
    m_paperMenu->setRows(paperRows, int(settings.paper));
}

// ------------------------------------------------------------------ the user

void PDFAppScanToolbar::changeSettings(const PDFAppScanSettings& settings)
{
    // Only what the scanner offers can be chosen here: a change comes back by its signal, the same choice keeps the
    // check mark of its row
    if (m_workspace)
    {
        m_workspace->setSettings(settings);
    }
}

void PDFAppScanToolbar::onScannerChosen(int value)
{
    if (!m_workspace)
    {
        return;
    }
    if (value == ROW_RELOAD)
    {
        m_workspace->refreshDevices();
        return;
    }
    if (value >= 0 && value < m_deviceIds.size())
    {
        PDFAppScanSettings settings = m_workspace->getSettings();
        settings.deviceId = m_deviceIds[value];
        changeSettings(settings);
    }
}

void PDFAppScanToolbar::onSourceChosen(int value)
{
    PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    settings.source = PDFScanSource(value);
    changeSettings(settings);
}

void PDFAppScanToolbar::onModeChosen(int value)
{
    PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    settings.mode = PDFScanMode(value);
    changeSettings(settings);
}

void PDFAppScanToolbar::onResolutionChosen(int value)
{
    if (value == ROW_CUSTOM_RESOLUTION)
    {
        Q_EMIT customResolutionRequested();
        return;
    }
    PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    settings.resolution = value;
    changeSettings(settings);
}

void PDFAppScanToolbar::onPaperChosen(int value)
{
    PDFAppScanSettings settings = m_workspace ? m_workspace->getSettings() : PDFAppScanSettings();
    settings.paper = PDFAppScanPaper(value);
    changeSettings(settings);
}

void PDFAppScanToolbar::onPreviewClicked()
{
    // The click has toggled the button: it shows the workspace, not the click (the preview takes some seconds and may
    // fail)
    const bool isPreviewShown = m_workspace && m_workspace->isPreviewShown();
    m_previewButton->setChecked(isPreviewShown);
    if (isPreviewShown)
    {
        m_workspace->setPreviewShown(false);
        return;
    }
    Q_EMIT previewRequested();
}

void PDFAppScanToolbar::onScanClicked()
{
    Q_EMIT scanRequested();
}

}   // namespace pdf

#include "moc_pdfappscantoolbar.cpp"
