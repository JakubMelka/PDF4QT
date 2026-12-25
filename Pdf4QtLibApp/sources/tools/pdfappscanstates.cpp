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

#include "pdfappscanstates.h"
#include "pdfapplocale.h"
#include "pdfapppagelayout.h"
#include "pdfappscantexts.h"
#include "pdfcomponentbadges.h"
#include "pdfdeferreddeletion.h"
#include "pdfstylepainter.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyleproperties.h"

#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace pdf
{

/// The card behind the icon and the texts of a state (convert-scan-scanning): drawn only when the state wants it
class PDFAppScanStateCard : public QWidget
{
public:
    explicit PDFAppScanStateCard(QWidget* parent) :
        QWidget(parent)
    {
        setObjectName(QStringLiteral("scanStateCard"));
    }

    void setCard(bool isCard)
    {
        const int padding = isCard ? PADDING : 0;
        layout()->setContentsMargins(padding, padding, padding, padding);
        setMaximumWidth(isCard ? PDFAppScanStateView::CARD_WIDTH : PDFAppScanStateView::TEXT_WIDTH);
        m_isCard = isCard;
        update();
    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        if (m_isCard)
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing, true);
            PDFStylePainter::fill(&painter, QRectF(rect()), PDFStylePainter::Radii(12), PDFThemeColors::BgSurface);
        }
    }

private:
    static constexpr int PADDING = 24;

    bool m_isCard = false;
};

// ------------------------------------------------------------------ PDFAppScanCanvasFacts

PDFAppScanCanvasFacts PDFAppScanCanvasFacts::create(const PDFAppScanWorkspace* workspace, bool isUsedElsewhereRead)
{
    PDFAppScanCanvasFacts facts;
    if (!workspace)
    {
        return facts;
    }

    facts.phase = workspace->getPhase();
    facts.unavailability = workspace->getUnavailability().kind;
    facts.searchError = workspace->getSearchError().kind;
    facts.scannerError = workspace->getScannerError().kind;
    facts.scanError = workspace->getScanError().kind;
    facts.scan = workspace->getScanSnapshot();
    facts.isUsedElsewhere = workspace->isScannerUsedElsewhere();
    facts.isUsedElsewhereRead = isUsedElsewhereRead;
    facts.canScan = workspace->canScan();
    facts.pageCount = int(workspace->getPages().size());
    facts.deviceName = workspace->getDevice().name;
    facts.source = workspace->getSettings().source;
    facts.mode = workspace->getSettings().mode;
    facts.resolution = workspace->getSettings().resolution;
    facts.sheetCount = workspace->getSettings().sheetCount;
    facts.scannedPageNumber = workspace->getScannedPageNumber();
    facts.isReplacement = workspace->getReplacedPageId() != 0;
    facts.canRefreshDevices = workspace->canRefreshDevices();
    facts.scanRefusal = PDFAppScanTexts::getScanRefusal(workspace);
    for (const PDFScannerDevice& device : workspace->getDevices())
    {
        facts.hasOtherScanner = facts.hasOtherScanner || device.id != workspace->getSettings().deviceId;
    }

    const PDFScanSourceCapabilities* capabilities = workspace->getSourceCapabilities();
    facts.hasPreview = capabilities && capabilities->hasPreview;
    facts.isPreviewShown = workspace->isPreviewShown();
    return facts;
}

PDFAppScanView PDFAppScanCanvasFacts::getView() const
{
    using Phase = PDFAppScanWorkspace::Phase;
    switch (phase)
    {
        case Phase::Scanning:
            return PDFAppScanView::Scanning;
        case Phase::Previewing:
            return PDFAppScanView::Previewing;
        case Phase::Stopping:
            return PDFAppScanView::Stopping;
        default:
            break;
    }

    if (isPreviewShown)
    {
        return PDFAppScanView::Preview;
    }
    if (pageCount > 0)
    {
        return PDFAppScanView::Page;
    }

    switch (phase)
    {
        case Phase::Searching:
            return PDFAppScanView::Searching;
        case Phase::NoScanner:
            return PDFAppScanView::NoScanner;
        case Phase::Connecting:
            return PDFAppScanView::Connecting;
        case Phase::ScannerFailed:
            return PDFAppScanView::ScannerFailed;
        case Phase::Ready:
            return PDFAppScanView::Ready;
        default:
            break;
    }
    return PDFAppScanView::Unavailable;
}

QString PDFAppScanCanvasFacts::getModeText(PDFScanMode mode)
{
    switch (mode)
    {
        case PDFScanMode::Color:
            return tr("color");
        case PDFScanMode::Grayscale:
            return tr("grayscale");
        case PDFScanMode::BlackAndWhite:
            return tr("black and white");
    }
    return QString();
}

QString PDFAppScanCanvasFacts::getKeptPagesText() const
{
    // The English texts have no numerus forms: the singular is a text of its own
    return pageCount == 0 ? QString() : (pageCount == 1 ? tr("The scanned page is kept.") : tr("The %Ln scanned pages are kept.", nullptr, pageCount));
}

PDFAppScanStateContent PDFAppScanCanvasFacts::getStateContent() const
{
    PDFAppScanStateContent content;
    switch (getView())
    {
        case PDFAppScanView::Unavailable:
            return getUnavailableContent();

        case PDFAppScanView::Searching:
            content.iconName = QStringLiteral("search");
            content.title = tr("Looking for scanners…");
            content.text = tr("This can take up to a minute. You can set the destination and the quality meanwhile.");
            content.isBusy = true;
            return content;

        case PDFAppScanView::NoScanner:
            return getNoScannerContent();

        case PDFAppScanView::Connecting:
            content.iconName = QStringLiteral("scanner");
            content.title = tr("Connecting to the scanner…");
            content.text = deviceName;
            content.isBusy = true;
            return content;

        case PDFAppScanView::ScannerFailed:
            return getScannerFailedContent();

        case PDFAppScanView::Ready:
            return getReadyContent();

        case PDFAppScanView::Scanning:
        case PDFAppScanView::Previewing:
        case PDFAppScanView::Stopping:
            return getScanningContent();

        case PDFAppScanView::Page:
        case PDFAppScanView::Preview:
            break;
    }
    return content;
}

PDFAppScanStateContent PDFAppScanCanvasFacts::getUnavailableContent() const
{
    PDFAppScanStateContent content;
    if (unavailability == PDFScannerError::Kind::LibraryMissing)
    {
        // Installed while the application runs, the library is found by the next question
        const QString iconName = QStringLiteral("download");
        content.tone = PDFAppScanStateContent::Tone::Danger;
        content.iconName = QStringLiteral("alert-circle");
        content.title = PDFAppScanTexts::getErrorTitle(unavailability);
        content.text = isLibraryAskedAgain ? tr("The library is still missing. %1").arg(PDFAppScanTexts::getErrorText(unavailability)) : PDFAppScanTexts::getErrorText(unavailability);
        content.action = PDFAppScanAction::ReloadDevices;
        content.actionText = tr("Try Again");
        content.actionIconName = QStringLiteral("refresh-cw");
        content.isActionEnabled = canRefreshDevices;
        content.advices = { { iconName, tr("Debian, Ubuntu, Linux Mint"), tr("Package %1").arg(QStringLiteral("libsane1")) },
                            { iconName, tr("Fedora, openSUSE"), tr("Package %1").arg(QStringLiteral("sane-backends")) },
                            { iconName, tr("Arch Linux"), tr("Package %1").arg(QStringLiteral("sane")) } };
        return content;
    }

    content.tone = PDFAppScanStateContent::Tone::Neutral;
    content.iconName = QStringLiteral("scanner");
    content.title = tr("Scanning is not available on this system");
    content.text = tr("This version of the application cannot use a scanner here. You can still get paper into a PDF:");
    content.advices = { { QStringLiteral("scanner"), tr("Scan with the program of the scanner"), tr("Save the pages as pictures, for example PNG, JPEG or TIFF") },
                        { QStringLiteral("image"), tr("Use Images to PDF"), tr("It turns the pictures into one PDF") } };
    return content;
}

PDFAppScanStateContent PDFAppScanCanvasFacts::getNoScannerContent() const
{
    PDFAppScanStateContent content;
    content.tone = PDFAppScanStateContent::Tone::Danger;
    content.iconName = QStringLiteral("alert-circle");
    content.action = PDFAppScanAction::ReloadDevices;
    content.actionText = tr("Reload Devices");
    content.actionIconName = QStringLiteral("refresh-cw");
    content.isActionEnabled = canRefreshDevices;
    if (searchError != PDFScannerError::Kind::None)
    {
        content.title = PDFAppScanTexts::getErrorTitle(searchError);
        content.text = PDFAppScanTexts::getErrorText(searchError);
        return content;
    }

    content.title = tr("No scanner found");
    content.text = tr("Scan to PDF did not find any scanner it can use.");
    content.advices = { { QStringLiteral("power"), tr("Turn the scanner on and connect it"), tr("By a cable, or to the same network as this computer") },
                        { QStringLiteral("download"), tr("Install the driver of the manufacturer"), tr("A scanner without a driver is not in the list") },
                        { QStringLiteral("image"), tr("Is it an old scanner?"), tr("Scan with its own program and use Images to PDF") } };
    return content;
}

PDFAppScanStateContent PDFAppScanCanvasFacts::getScannerFailedContent() const
{
    PDFAppScanStateContent content;
    content.tone = PDFAppScanStateContent::Tone::Danger;
    content.iconName = QStringLiteral("alert-circle");
    if (scannerError == PDFScannerError::Kind::NeedsOwnProgram)
    {
        content.title = tr("This scanner cannot be used");
        content.text = tr("This scanner cannot be used without the program of its manufacturer. Scan the pages with that program and use Images to PDF.");
        if (hasOtherScanner)
        {
            content.action = PDFAppScanAction::ChooseScanner;
            content.actionText = tr("Choose Another Scanner");
            content.actionShortText = tr("Scanners");
            content.actionIconName = QStringLiteral("scanner");
            content.isActionEnabled = true;
        }
        return content;
    }

    content.title = PDFAppScanTexts::getErrorTitle(scannerError);
    content.text = PDFAppScanTexts::getErrorText(scannerError);
    content.action = PDFAppScanAction::ReloadDevices;
    content.actionText = tr("Reload Devices");
    content.actionIconName = QStringLiteral("refresh-cw");
    content.isActionEnabled = canRefreshDevices;
    return content;
}

PDFAppScanStateContent PDFAppScanCanvasFacts::getReadyContent() const
{
    PDFAppScanStateContent content;
    const QString modeText = getModeText(mode);
    const QString resolutionText = PDFAppScanTexts::getResolutionTitle(resolution);
    content.iconName = QStringLiteral("scanner");
    switch (source)
    {
        case PDFScanSource::Flatbed:
            content.title = tr("Put the page on the glass");
            content.text = tr("The page will be scanned in %1 at %2.").arg(modeText, resolutionText);
            content.hint = hasPreview ? tr("Preview shows the glass and lets you choose the part to scan.") : QString();
            break;

        case PDFScanSource::Automatic:
            content.title = tr("Put the paper in the scanner");
            content.text = tr("The scanner chooses the feeder or the glass and scans in %1 at %2.").arg(modeText, resolutionText);
            break;

        case PDFScanSource::Feeder:
        case PDFScanSource::FeederBothSides:
        {
            const bool isBothSides = source == PDFScanSource::FeederBothSides;
            content.title = tr("Put the paper in the scanner");
            if (sheetCount == 0)
            {
                content.text = isBothSides ? tr("Both sides of every sheet in the feeder will be scanned in %1 at %2.").arg(modeText, resolutionText)
                                           : tr("Every sheet in the feeder will be scanned in %1 at %2.").arg(modeText, resolutionText);
            }
            else if (sheetCount == 1)
            {
                content.text = isBothSides ? tr("Both sides of one sheet from the feeder will be scanned in %1 at %2.").arg(modeText, resolutionText)
                                           : tr("One sheet from the feeder will be scanned in %1 at %2.").arg(modeText, resolutionText);
            }
            else
            {
                // The feeder may have fewer sheets
                content.text = isBothSides ? tr("Up to %Ln sheets will be scanned from both sides, %1 in %2 at %3.", nullptr, sheetCount).arg(PDFAppScanTexts::getPageCountText(2 * sheetCount), modeText, resolutionText)
                                           : tr("Up to %Ln sheets from the feeder will be scanned in %1 at %2.", nullptr, sheetCount).arg(modeText, resolutionText);
            }
            content.hint = tr("The feeder stops by itself when it runs out of paper.");
            if (isBothSides)
            {
                content.hint += QLatin1Char(' ') + tr("Empty back sides are marked, not removed.");
            }
            break;
        }
    }

    content.action = PDFAppScanAction::Scan;
    content.actionText = tr("Scan");
    content.actionIconName = QStringLiteral("scanner");
    content.isActionEnabled = canScan;
    if (isUsedElsewhere)
    {
        content.hint = tr("The scanner is used in another tab.");
    }
    else if (!scanRefusal.isEmpty())
    {
        content.hint = scanRefusal;
    }
    return content;
}

PDFAppScanStateContent PDFAppScanCanvasFacts::getScanningContent() const
{
    PDFAppScanStateContent content;
    content.iconName = QStringLiteral("scanner");
    content.isCard = true;

    // The pages, which the user has, whichever scan has brought them
    const QString pagesText = pageCount == 0 ? tr("The pages appear on the left as they come from the scanner")
                                             : (pageCount == 1 ? tr("Page 1 is ready and listed on the left") : tr("%Ln pages are ready and listed on the left", nullptr, pageCount));
    switch (getView())
    {
        case PDFAppScanView::Stopping:
            content.title = tr("Stopping…");
            content.text = pageCount == 0 ? tr("The scanner may finish its sheet.") : tr("The scanner may finish its sheet. %1").arg(getKeptPagesText());
            break;

        case PDFAppScanView::Previewing:
            content.title = scan.isResponding ? tr("Scanning the preview…") : tr("Waiting for the scanner…");
            content.text = tr("The preview shows the whole glass, it is no page of the PDF");
            break;

        default:
            if (scan.state == PDFScanSnapshot::State::Waiting && scan.pageCount == 0)
            {
                // Each scan begins here for a moment; after a stop the scanner still moves for some seconds, a cold lamp
                // warms up for minutes
                content.title = tr("Starting the scan…");
                content.text = tr("It begins as soon as the scanner is ready");
            }
            else if (scan.state == PDFScanSnapshot::State::Waiting)
            {
                // The lamp warms up between two pages
                content.title = tr("Waiting for the scanner…");
                content.text = pagesText;
            }
            else
            {
                content.title = scan.isResponding ? tr("%1…").arg(PDFAppScanTexts::getScannedPageText(scannedPageNumber, isReplacement)) : tr("Waiting for the scanner…");
                content.text = pagesText;
            }
            break;
    }
    return content;
}

PDFAppScanMessageContent PDFAppScanCanvasFacts::getMessageContent() const
{
    PDFAppScanMessageContent content;
    const PDFAppScanView view = getView();
    const bool isPicture = view == PDFAppScanView::Page || view == PDFAppScanView::Preview;
    if (scanError == PDFScannerError::Kind::None)
    {
        // The pages of this tool can be edited while another tab scans: the message is for the one, who came to scan
        if (isUsedElsewhere && !isUsedElsewhereRead && view == PDFAppScanView::Ready)
        {
            content.isWarning = true;
            content.title = tr("The scanner is busy");
            content.subtitle = tr("The scanner is used in another tab.");
            content.text = tr("Wait until the scan in the other tab has ended, then you can scan here.");
            content.primaryAction = PDFAppScanAction::CloseMessage;
            content.primaryText = tr("Close");
        }
        return content;
    }
    if (!isPicture && view != PDFAppScanView::Ready)
    {
        // The state itself says what is wrong (no scanner is there any more)
        return content;
    }

    const QString keptPages = getKeptPagesText();
    const QString closeText = pageCount > 0 ? tr("Keep Pages") : tr("Close");
    if (scanError == PDFScannerError::Kind::NeedsOwnProgram)
    {
        content.title = tr("This scanner cannot be used");
        content.text = tr("This scanner cannot be used without the program of its manufacturer. Scan the pages with that program and use Images to PDF.");
        content.primaryAction = PDFAppScanAction::CloseMessage;
        content.primaryText = tr("Close");
        if (hasOtherScanner)
        {
            content.secondaryAction = PDFAppScanAction::ChooseScanner;
            content.secondaryText = tr("Choose Another Scanner");
            content.secondaryShortText = tr("Scanners");
        }
        return content;
    }

    if (scanError == PDFScannerError::Kind::PageTooLarge)
    {
        // The same scan would end the same way: the settings come first
        const QString text = PDFAppScanTexts::getErrorText(scanError);
        content.title = PDFAppScanTexts::getErrorTitle(scanError);
        content.text = keptPages.isEmpty() ? text : keptPages + QLatin1Char(' ') + text;
        content.primaryAction = PDFAppScanAction::CloseMessage;
        content.primaryText = closeText;
        return content;
    }

    QString advice;
    content.isWarning = scanError == PDFScannerError::Kind::WarmingUp;
    if (scanError == PDFScannerError::Kind::Busy)
    {
        content.isWarning = true;
        content.title = tr("The scanner is busy");
        content.subtitle = tr("The scanner is used by another program.");
        advice = tr("Close the other program or wait until it has finished, then try again.");
    }
    else
    {
        content.title = PDFAppScanTexts::getErrorTitle(scanError);
        advice = PDFAppScanTexts::getErrorText(scanError);
    }
    content.text = keptPages.isEmpty() ? advice : keptPages + QLatin1Char(' ') + advice;
    content.secondaryAction = PDFAppScanAction::CloseMessage;
    content.secondaryText = closeText;
    content.primaryIconName = QStringLiteral("refresh-cw");

    // The scanner may be gone (it was unplugged): then it is looked for first
    const bool isReady = phase == PDFAppScanWorkspace::Phase::Ready;
    content.primaryAction = isReady ? PDFAppScanAction::TryAgain : PDFAppScanAction::ReloadDevices;
    content.primaryText = isReady ? tr("Try Again") : tr("Reload Devices");
    content.isPrimaryEnabled = isReady ? canScan : (canRefreshDevices && phase != PDFAppScanWorkspace::Phase::Connecting);
    return content;
}

// ------------------------------------------------------------------ PDFAppScanStateView

PDFAppScanStateView::PDFAppScanStateView(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("scanStateView"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);
    layout->addStretch(1);

    PDFAppScanStateCard* card = new PDFAppScanStateCard(this);
    m_card = card;
    QVBoxLayout* cardLayout = new QVBoxLayout(card);
    cardLayout->setSpacing(12);
    m_icon = new PDFIconBadge(QString(), ICON_TILE, 20, card);
    m_icon->setRadius(8);
    cardLayout->addWidget(m_icon, 0, Qt::AlignHCenter);
    m_title = PDFAppPageWidgets::createLabel(QString(), QFont::DemiBold, 16, PDFThemeColors::TextPrimary, card);
    m_title->setObjectName(QStringLiteral("scanStateTitle"));
    m_text = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 12, PDFThemeColors::TextSecondary, card);
    m_text->setObjectName(QStringLiteral("scanStateText"));
    for (PDFLabel* label : { m_title.data(), m_text.data() })
    {
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        cardLayout->addWidget(label);
    }
    QHBoxLayout* cardRow = new QHBoxLayout();
    cardRow->setSpacing(0);
    cardRow->addStretch(1);
    cardRow->addWidget(card, 1000);
    cardRow->addStretch(1);
    layout->addLayout(cardRow);

    m_busyBar = new QProgressBar(this);
    m_busyBar->setObjectName(QStringLiteral("scanStateBusy"));
    PDFWidgetStyleProperties::set(m_busyBar, PDFWidgetStyleProperties::THIN);
    m_busyBar->setTextVisible(false);
    m_busyBar->setRange(0, 0);
    m_busyBar->setFixedWidth(BUSY_WIDTH);
    layout->addWidget(m_busyBar, 0, Qt::AlignHCenter);

    PDFAppCard* adviceCard = PDFAppPageWidgets::createCard(14, 16, this);
    adviceCard->setObjectName(QStringLiteral("scanStateAdvice"));
    adviceCard->setMaximumWidth(ADVICE_WIDTH);
    m_adviceCard = adviceCard;
    for (AdviceRow& row : m_advices)
    {
        // advice-row: the tile 30, gap 12, the title 13 and the text 11
        row.widget = new QWidget(adviceCard);
        QHBoxLayout* rowLayout = new QHBoxLayout(row.widget);
        rowLayout->setContentsMargins(3, 0, 3, 0);
        rowLayout->setSpacing(12);
        row.icon = new PDFIconBadge(QString(), 30, 16, row.widget);
        row.icon->setRadius(8);
        row.icon->setColors(PDFThemeColors::BgAccentSubtle, PDFThemeColors::IconAccent);
        rowLayout->addWidget(row.icon, 0, Qt::AlignTop);
        QVBoxLayout* texts = new QVBoxLayout();
        texts->setSpacing(1);
        row.title = PDFAppPageWidgets::createLabel(QString(), QFont::Medium, 13, PDFThemeColors::TextPrimary, row.widget);
        row.text = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 11, PDFThemeColors::TextSecondary, row.widget);
        for (PDFLabel* label : { row.title.data(), row.text.data() })
        {
            label->setWordWrap(true);
            texts->addWidget(label);
        }
        rowLayout->addLayout(texts, 1);
        adviceCard->getLayout()->addWidget(row.widget);
    }
    QHBoxLayout* adviceRow = new QHBoxLayout();
    adviceRow->setSpacing(0);
    adviceRow->addStretch(1);
    adviceRow->addWidget(adviceCard, 1000);
    adviceRow->addStretch(1);
    layout->addLayout(adviceRow);

    m_button = PDFAppPageWidgets::createButton(QString(), QString(), true, this);
    m_button->setObjectName(QStringLiteral("scanStateAction"));
    connect(m_button.data(), &QPushButton::clicked, this, &PDFAppScanStateView::onButtonClicked);
    layout->addWidget(m_button, 0, Qt::AlignHCenter);

    m_hint = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 11, PDFThemeColors::TextTertiary, this);
    m_hint->setObjectName(QStringLiteral("scanStateHint"));
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setWordWrap(true);
    layout->addWidget(m_hint);
    layout->addStretch(1);
}

PDFAppScanStateView::~PDFAppScanStateView() = default;

void PDFAppScanStateView::setContent(const PDFAppScanStateContent& content)
{
    if (content == m_content)
    {
        return;
    }
    m_content = content;

    static_cast<PDFAppScanStateCard*>(m_card.data())->setCard(content.isCard);
    m_icon->setIconName(content.iconName);
    switch (content.tone)
    {
        case PDFAppScanStateContent::Tone::Accent:
            m_icon->setColors(PDFThemeColors::BgAccentSubtle, PDFThemeColors::IconAccent);
            break;
        case PDFAppScanStateContent::Tone::Danger:
            m_icon->setColors(PDFThemeColors::AccentRedBg, PDFThemeColors::AccentRedIcon);
            break;
        case PDFAppScanStateContent::Tone::Neutral:
            m_icon->setColors(PDFThemeColors::BgSubtle, PDFThemeColors::IconDefault);
            break;
    }
    m_title->setText(content.title);
    m_text->setText(content.text);
    m_text->setVisible(!content.text.isEmpty());
    m_busyBar->setVisible(content.isBusy);
    m_busyBar->setAccessibleName(content.title);

    m_adviceCard->setVisible(!content.advices.empty());
    for (size_t i = 0; i < m_advices.size(); ++i)
    {
        const bool isUsed = i < content.advices.size();
        m_advices[i].widget->setVisible(isUsed);
        if (isUsed)
        {
            m_advices[i].icon->setIconName(content.advices[i].iconName);
            m_advices[i].title->setText(content.advices[i].title);
            m_advices[i].text->setText(content.advices[i].text);
        }
    }

    m_button->setVisible(content.action != PDFAppScanAction::None);
    updateButton();
    m_button->setEnabled(content.isActionEnabled);
    m_hint->setText(content.hint);
    m_hint->setVisible(!content.hint.isEmpty());
}

void PDFAppScanStateView::setCanvasWidth(int width, bool isNarrow)
{
    constexpr int MARGIN = 20;
    constexpr int NARROW_MARGIN = 6;
    const int margin = isNarrow ? NARROW_MARGIN : MARGIN;
    layout()->setContentsMargins(margin, MARGIN, margin, MARGIN);
    m_buttonWidth = width - 2 * margin;
    updateButton();
}

void PDFAppScanStateView::updateButton()
{
    fitButton(m_button, m_content.actionIconName, m_content.actionText, m_content.actionShortText, m_buttonWidth);
}

void PDFAppScanStateView::fitButton(QPushButton* button, const QString& iconName, const QString& text, const QString& shortText, int width)
{
    button->setIcon(iconName.isEmpty() ? QIcon() : PDFThemeIcons::getIcon(iconName));
    button->setText(text);
    button->setToolTip(QString());
    if (button->sizeHint().width() > width)
    {
        button->setIcon(QIcon());
    }
    if (button->sizeHint().width() > width && !shortText.isEmpty())
    {
        button->setText(shortText);
        button->setToolTip(text);
    }
    if (button->sizeHint().width() > width)
    {
        button->setToolTip(text);
    }
}

void PDFAppScanStateView::onButtonClicked()
{
    // The last statement: a slot may close the tool
    Q_EMIT actionTriggered(m_content.action);
}

// ------------------------------------------------------------------ PDFAppScanMessageView

PDFAppScanMessageView::PDFAppScanMessageView(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("scanMessage"));
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, qOverload<>(&PDFAppScanMessageView::update));

    // The card (its surface and its shadow are drawn by the scrim)
    m_card = new QWidget(this);
    m_card->setObjectName(QStringLiteral("scanMessageCard"));
    QVBoxLayout* layout = new QVBoxLayout(m_card);
    layout->setContentsMargins(CARD_PADDING, CARD_PADDING, CARD_PADDING, CARD_PADDING);
    layout->setSpacing(14);

    QHBoxLayout* head = new QHBoxLayout();
    head->setSpacing(12);
    m_icon = new PDFIconBadge(QStringLiteral("alert-circle"), 36, 20, m_card);
    head->addWidget(m_icon, 0, Qt::AlignVCenter);
    QVBoxLayout* headTexts = new QVBoxLayout();
    headTexts->setSpacing(2);
    headTexts->addStretch(1);
    m_title = PDFAppPageWidgets::createLabel(QString(), QFont::DemiBold, 16, PDFThemeColors::TextPrimary, m_card);
    m_title->setObjectName(QStringLiteral("scanMessageTitle"));
    m_subtitle = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 12, PDFThemeColors::TextSecondary, m_card);
    m_text = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 12, PDFThemeColors::TextSecondary, m_card);
    m_text->setObjectName(QStringLiteral("scanMessageText"));
    for (PDFLabel* label : { m_title.data(), m_subtitle.data(), m_text.data() })
    {
        label->setWordWrap(true);
    }
    headTexts->addWidget(m_title);
    headTexts->addWidget(m_subtitle);
    headTexts->addStretch(1);
    head->addLayout(headTexts, 1);
    layout->addLayout(head);
    layout->addWidget(m_text);

    QHBoxLayout* buttons = new QHBoxLayout();
    m_buttonLayout = buttons;
    buttons->setSpacing(BUTTON_SPACING);
    m_secondaryButton = PDFAppPageWidgets::createButton(QString(), QString(), false, m_card);
    m_secondaryButton->setObjectName(QStringLiteral("scanMessageSecondary"));
    connect(m_secondaryButton.data(), &QPushButton::clicked, this, &PDFAppScanMessageView::onSecondaryClicked);
    m_primaryButton = PDFAppPageWidgets::createButton(QString(), QString(), true, m_card);
    m_primaryButton->setObjectName(QStringLiteral("scanMessagePrimary"));
    connect(m_primaryButton.data(), &QPushButton::clicked, this, &PDFAppScanMessageView::onPrimaryClicked);
    buttons->addWidget(m_secondaryButton);
    buttons->addStretch(1);
    buttons->addWidget(m_primaryButton);
    layout->addLayout(buttons);
}

PDFAppScanMessageView::~PDFAppScanMessageView() = default;

void PDFAppScanMessageView::setContent(const PDFAppScanMessageContent& content)
{
    if (content == m_content)
    {
        return;
    }
    m_content = content;

    m_icon->setIconName(content.isWarning ? QStringLiteral("alert-triangle") : QStringLiteral("alert-circle"));
    m_icon->setHue(content.isWarning ? PDFAccentHue::Amber : PDFAccentHue::Red);
    m_title->setText(content.title);
    m_subtitle->setText(content.subtitle);
    m_subtitle->setVisible(!content.subtitle.isEmpty());
    m_text->setText(content.text);
    m_secondaryButton->setVisible(content.secondaryAction != PDFAppScanAction::None);
    m_primaryButton->setEnabled(content.isPrimaryEnabled);
    placeCard();
}

QRect PDFAppScanMessageView::getCardRect() const
{
    return m_card->geometry();
}

void PDFAppScanMessageView::placeCard()
{
    // Buttons, which do not fit into one row, stand below each other (BottomToTop: the Primary one, the last of the row,
    // first), and one, which is too wide, is made to fit: no text of a button is cut
    const int cardWidth = qMin(CARD_WIDTH, qMax(1, width() - 16));
    const int padding = cardWidth < NARROW_CARD_WIDTH ? NARROW_CARD_PADDING : CARD_PADDING;
    const int contentWidth = cardWidth - 2 * padding;
    PDFAppScanStateView::fitButton(m_primaryButton, m_content.primaryIconName, m_content.primaryText, QString(), contentWidth);
    PDFAppScanStateView::fitButton(m_secondaryButton, QString(), m_content.secondaryText, m_content.secondaryShortText, contentWidth);
    const bool hasSecondary = m_content.secondaryAction != PDFAppScanAction::None;
    const int rowWidth = m_primaryButton->sizeHint().width() + (hasSecondary ? BUTTON_SPACING + m_secondaryButton->sizeHint().width() : 0);
    m_buttonLayout->setDirection(rowWidth > contentWidth ? QBoxLayout::BottomToTop : QBoxLayout::LeftToRight);

    // In the middle; a low canvas keeps the top of the card inside
    QLayout* layout = m_card->layout();
    layout->setContentsMargins(padding, padding, padding, padding);
    layout->activate();
    const int cardHeight = layout->hasHeightForWidth() ? layout->totalHeightForWidth(cardWidth) : layout->totalSizeHint().height();
    m_card->setGeometry((width() - cardWidth) / 2, qMax(8, (height() - cardHeight) / 2), cardWidth, cardHeight);
    update();
}

void PDFAppScanMessageView::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    PDFStylePainter::fillRect(&painter, QRectF(rect()), PDFThemeColors::BgScrim);
    const QRectF card(m_card->geometry());
    const PDFStylePainter::Radii radii(CARD_RADIUS);
    PDFStylePainter::shadow(&painter, card, radii, QPointF(0.0, 8.0), 24.0, PDFStylePainter::color(PDFThemeColors::EffectShadow));
    PDFStylePainter::fill(&painter, card, radii, PDFThemeColors::BgSurface);
    PDFStylePainter::strokeInside(&painter, card, radii, PDFThemeColors::BorderDefault);
}

void PDFAppScanMessageView::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    placeCard();
}

// What is below the scrim takes no input of the mouse

void PDFAppScanMessageView::mousePressEvent(QMouseEvent* event)
{
    event->accept();
}

void PDFAppScanMessageView::mouseReleaseEvent(QMouseEvent* event)
{
    event->accept();
}

void PDFAppScanMessageView::mouseDoubleClickEvent(QMouseEvent* event)
{
    event->accept();
}

void PDFAppScanMessageView::wheelEvent(QWheelEvent* event)
{
    event->accept();
}

void PDFAppScanMessageView::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();
}

void PDFAppScanMessageView::onPrimaryClicked()
{
    // The last statement: a slot may close the tool
    Q_EMIT actionTriggered(m_content.primaryAction);
}

void PDFAppScanMessageView::onSecondaryClicked()
{
    Q_EMIT actionTriggered(m_content.secondaryAction);
}

}   // namespace pdf

#include "moc_pdfappscanstates.cpp"
