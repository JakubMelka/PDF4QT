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

#include "pdfappscancanvas.h"
#include "pdfapplocale.h"
#include "pdfappocrannouncer.h"
#include "pdfapppagelayout.h"
#include "pdfappscanstage.h"
#include "pdfappscantexts.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfstylepainter.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>

namespace pdf
{

PDFAppScanCanvas::PDFAppScanCanvas(PDFAppScanWorkspace* workspace, PDFAppScanEdits* edits, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace),
    m_edits(edits)
{
    setObjectName(QStringLiteral("scanCanvas"));
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    createBar();
    layout->addWidget(m_bar);

    // 100 % scrolls, the scroll bars have their own strip beside the page
    m_stageArea = new QScrollArea(this);
    m_stageArea->setObjectName(QStringLiteral("scanStageArea"));
    m_stage = new PDFAppScanStage(m_stageArea);
    m_areaFrame = new PDFAppScanAreaFrame(m_stage);
    m_stageArea->setWidget(m_stage);

    // A state is higher than a low window
    m_stateArea = new QScrollArea(this);
    m_stateArea->setObjectName(QStringLiteral("scanStateArea"));
    m_stateView = new PDFAppScanStateView(m_stateArea);
    m_stateArea->setWidget(m_stateView);
    for (QScrollArea* area : { m_stageArea.data(), m_stateArea.data() })
    {
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        area->viewport()->setAutoFillBackground(false);
        area->widget()->setAutoFillBackground(false);
        layout->addWidget(area, 1);
    }

    m_messageView = new PDFAppScanMessageView(this);
    m_messageView->hide();

    connect(m_stage.data(), &PDFAppScanStage::geometryChanged, this, &PDFAppScanCanvas::onStageGeometryChanged);
    connect(m_areaFrame.data(), &PDFAppScanAreaFrame::areaChanging, this, &PDFAppScanCanvas::onAreaChanging);
    connect(m_areaFrame.data(), &PDFAppScanAreaFrame::areaChosen, this, &PDFAppScanCanvas::onAreaChosen);
    connect(m_stateView.data(), &PDFAppScanStateView::actionTriggered, this, &PDFAppScanCanvas::execute);
    connect(m_messageView.data(), &PDFAppScanMessageView::actionTriggered, this, &PDFAppScanCanvas::execute);
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::stateChanged, this, &PDFAppScanCanvas::refresh);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::settingsChanged, this, &PDFAppScanCanvas::refresh);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::scanProgressChanged, this, &PDFAppScanCanvas::refresh);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::pagesChanged, this, &PDFAppScanCanvas::refresh);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::selectionChanged, this, &PDFAppScanCanvas::refresh);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::previewChanged, this, &PDFAppScanCanvas::refresh);
    }
    updateTexts();
    refresh();
}

PDFAppScanCanvas::~PDFAppScanCanvas() = default;

// ------------------------------------------------------------------ the parts

QToolButton* PDFAppScanCanvas::createCommandButton(const QString& objectName, const QString& iconName)
{
    QToolButton* button = new QToolButton(m_commands);
    button->setObjectName(objectName);
    button->setAutoRaise(true);
    button->setIcon(PDFThemeIcons::getIcon(iconName));
    button->setIconSize(QSize(20, 20));
    button->setFixedSize(BAR_HEIGHT, BAR_HEIGHT);
    m_commands->layout()->addWidget(button);
    return button;
}

void PDFAppScanCanvas::createBar()
{
    // preview-bar: what the page is (Semi Bold 13), the commands of the page, a line, Fit / 100 %
    m_bar = new QWidget(this);
    m_bar->setObjectName(QStringLiteral("scanBar"));
    m_bar->setFixedHeight(PADDING + BAR_HEIGHT);
    QHBoxLayout* layout = new QHBoxLayout(m_bar);
    layout->setContentsMargins(PADDING, PADDING, PADDING, 0);
    layout->setSpacing(14);
    m_title = PDFAppPageWidgets::createLabel(QString(), QFont::DemiBold, 13, PDFThemeColors::TextPrimary, m_bar);
    m_title->setObjectName(QStringLiteral("scanBarTitle"));
    m_title->setMinimumWidth(1);
    layout->addWidget(m_title, 1);

    m_commands = new QWidget(m_bar);
    m_commands->setObjectName(QStringLiteral("scanBarCommands"));
    QHBoxLayout* commandLayout = new QHBoxLayout(m_commands);
    commandLayout->setContentsMargins(0, 0, 0, 0);
    commandLayout->setSpacing(2);
    m_turnLeftButton = createCommandButton(QStringLiteral("scanTurnLeft"), QStringLiteral("rotate-ccw"));
    m_turnRightButton = createCommandButton(QStringLiteral("scanTurnRight"), QStringLiteral("rotate-cw"));
    m_replaceButton = createCommandButton(QStringLiteral("scanReplace"), QStringLiteral("replace"));
    m_removeButton = createCommandButton(QStringLiteral("scanRemove"), QStringLiteral("trash"));
    connect(m_turnLeftButton.data(), &QToolButton::clicked, this, &PDFAppScanCanvas::onTurnLeft);
    connect(m_turnRightButton.data(), &QToolButton::clicked, this, &PDFAppScanCanvas::onTurnRight);
    connect(m_replaceButton.data(), &QToolButton::clicked, this, &PDFAppScanCanvas::onReplace);
    connect(m_removeButton.data(), &QToolButton::clicked, this, &PDFAppScanCanvas::onRemove);
    QFrame* line = new QFrame(m_commands);
    line->setFrameShape(QFrame::VLine);
    line->setFixedHeight(20);
    QWidget* lineBox = new QWidget(m_commands);
    m_commandLine = lineBox;
    QHBoxLayout* lineLayout = new QHBoxLayout(lineBox);
    lineLayout->setContentsMargins(12, 0, 0, 0);
    lineLayout->addWidget(line, 0, Qt::AlignVCenter);
    commandLayout->addWidget(lineBox);
    layout->addWidget(m_commands);

    m_zoomControl = new PDFSegmentedControl(m_bar);
    m_zoomControl->setObjectName(QStringLiteral("scanZoom"));
    m_zoomControl->addSegment(QString(), QString(), QStringLiteral("scanZoomFit"));
    m_zoomControl->addSegment(QString(), QString(), QStringLiteral("scanZoomActual"));
    connect(m_zoomControl.data(), &PDFSegmentedControl::currentIndexChanged, this, &PDFAppScanCanvas::onZoomChanged);
    layout->addWidget(m_zoomControl);
}

QToolButton* PDFAppScanCanvas::getCommandButton(PDFAppScanEdits::Command command) const
{
    switch (command)
    {
        case PDFAppScanEdits::Command::TurnLeft:
            return m_turnLeftButton;
        case PDFAppScanEdits::Command::TurnRight:
            return m_turnRightButton;
        case PDFAppScanEdits::Command::Replace:
            return m_replaceButton;
        case PDFAppScanEdits::Command::Remove:
            return m_removeButton;
        default:
            break;
    }
    return nullptr;
}

void PDFAppScanCanvas::updateTexts()
{
    m_turnLeftButton->setToolTip(tr("Turn left"));
    m_turnRightButton->setToolTip(tr("Turn right"));
    m_replaceButton->setToolTip(tr("Replace by a new scan"));
    m_removeButton->setToolTip(tr("Remove"));
    for (QToolButton* button : { m_turnLeftButton.data(), m_turnRightButton.data(), m_replaceButton.data(), m_removeButton.data() })
    {
        button->setAccessibleName(button->toolTip());
    }
    const QStringList segments = { tr("Fit"), tr("100 %") };
    const QList<QToolButton*> segmentButtons = m_zoomControl->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly);
    int segmentWidth = SEGMENT_WIDTH;
    for (qsizetype i = 0; i < segmentButtons.size() && i < segments.size(); ++i)
    {
        constexpr int SEGMENT_PADDING = 24;
        segmentButtons[i]->setText(segments[i]);
        segmentWidth = qMax(segmentWidth, segmentButtons[i]->fontMetrics().horizontalAdvance(segments[i]) + SEGMENT_PADDING);
    }
    m_zoomControl->setFixedSize(2 * segmentWidth, SEGMENT_HEIGHT);
    m_zoomControl->setAccessibleName(tr("Size of the page"));
    m_areaFrame->setAccessibleName(tr("Area to scan"));
}

// ------------------------------------------------------------------ what is shown

QString PDFAppScanCanvas::getSizeText(const QSizeF& size)
{
    return tr("%1 × %2 mm").arg(PDFAppLocale::formatNumber(qRound64(size.width())), PDFAppLocale::formatNumber(qRound64(size.height())));
}

QSizeF PDFAppScanCanvas::getPreviewSize() const
{
    // The preview is the whole source, whatever its pixels say
    const PDFScanSourceCapabilities* capabilities = m_workspace ? m_workspace->getSourceCapabilities() : nullptr;
    return capabilities ? capabilities->maximumSize : QSizeF();
}

QString PDFAppScanCanvas::getPageTitle() const
{
    if (m_view == PDFAppScanView::Preview)
    {
        return tr("Preview of the glass · %1").arg(getSizeText(getPreviewSize()));
    }

    const int index = m_workspace ? m_workspace->getPageIndex(m_workspace->getCurrentPageId()) : -1;
    if (index < 0)
    {
        return QString();
    }
    const PDFScannedPage& page = m_workspace->getPages()[size_t(index)].page;
    QString color;
    switch (page.getColor())
    {
        case PDFScannedPage::Color::Color:
            color = PDFAppScanCanvasFacts::getModeText(PDFScanMode::Color);
            break;
        case PDFScannedPage::Color::Grayscale:
            color = PDFAppScanCanvasFacts::getModeText(PDFScanMode::Grayscale);
            break;
        case PDFScannedPage::Color::BlackAndWhite:
            color = PDFAppScanCanvasFacts::getModeText(PDFScanMode::BlackAndWhite);
            break;
    }
    return tr("Page %1 of %2 · %3 · %4 · %5").arg(PDFAppLocale::formatNumber(index + 1), PDFAppLocale::formatNumber(qint64(m_workspace->getPages().size())),
                                                  getSizeText(m_stage->getShownSize()), PDFAppScanTexts::getResolutionTitle(qRound(page.getResolutionX())), color);
}

void PDFAppScanCanvas::refresh()
{
    const QPointer<QWidget> focused = window()->focusWidget();
    const bool isFocused = focused && (focused == this || isAncestorOf(focused));
    m_isUsedElsewhereRead = m_isUsedElsewhereRead && m_workspace && m_workspace->isScannerUsedElsewhere();
    PDFAppScanCanvasFacts facts = PDFAppScanCanvasFacts::create(m_workspace, m_isUsedElsewhereRead);
    facts.isLibraryAskedAgain = m_isLibraryAskedAgain;
    m_view = facts.getView();
    if (!isPictureShown())
    {
        m_stateView->setContent(facts.getStateContent());
    }
    m_bar->setVisible(isPictureShown());
    m_stageArea->setVisible(isPictureShown());
    m_stateArea->setVisible(!isPictureShown());

    const PDFAppScanMessageContent message = facts.getMessageContent();
    m_messageView->setContent(message);
    m_messageView->setVisible(message.isVisible());
    m_messageView->raise();

    updateStage();
    updateBar();
    if (isFocused)
    {
        moveFocus(focused);
    }
    updateAccessibility();

    // The last call
    updateStatus();
}

void PDFAppScanCanvas::updateBar()
{
    m_commands->setVisible(m_view == PDFAppScanView::Page);
    layoutBar();

    // Not below the message: the scrim takes only the mouse, the Tab key would go through what nobody can use
    m_zoomControl->setEnabled(m_messageView->isHidden());
    m_stageArea->setFocusPolicy(m_messageView->isHidden() ? Qt::StrongFocus : Qt::NoFocus);
    const bool isPageFree = m_edits && m_view == PDFAppScanView::Page && m_messageView->isHidden();
    for (const PDFAppScanEdits::Command command : { PDFAppScanEdits::Command::TurnLeft, PDFAppScanEdits::Command::TurnRight, PDFAppScanEdits::Command::Replace, PDFAppScanEdits::Command::Remove })
    {
        getCommandButton(command)->setEnabled(isPageFree && m_edits->isEnabled(command));
    }
}

void PDFAppScanCanvas::layoutBar()
{
    constexpr int COMMAND_COUNT = 4;
    constexpr int COMMANDS_WIDTH = COMMAND_COUNT * BAR_HEIGHT + (COMMAND_COUNT - 1) * 2;
    constexpr int LINE_WIDTH = 16;
    const bool isPage = m_view == PDFAppScanView::Page;
    QLayout* layout = m_bar->layout();
    const int commandsWidth = isPage ? COMMANDS_WIDTH : 0;
    const int zoomWidth = m_zoomControl->width() + (isPage ? layout->spacing() + LINE_WIDTH : 0);
    const int padding = width() < 2 * PADDING + commandsWidth + zoomWidth ? NARROW_PADDING : PADDING;
    layout->setContentsMargins(padding, PADDING, padding, 0);

    // The whole of the page is shown without Fit / 100 %, a command of the page has no other button
    int freeWidth = width() - 2 * padding - commandsWidth;
    const bool isZoomShown = freeWidth >= zoomWidth;
    m_zoomControl->setVisible(isZoomShown);
    m_commandLine->setVisible(isZoomShown);
    freeWidth -= (isZoomShown ? zoomWidth : 0) + layout->spacing();

    // A title, which does not fit, is the tooltip of the page and of itself
    const QString title = isPictureShown() ? getPageTitle() : QString();
    const bool isTitleShown = freeWidth >= MINIMUM_TITLE_WIDTH;
    const QString shownTitle = isTitleShown ? m_title->fontMetrics().elidedText(title, Qt::ElideRight, freeWidth) : QString();
    const QString toolTip = shownTitle != title ? title : QString();
    m_title->setText(shownTitle);
    m_title->setToolTip(toolTip);
    m_stage->setToolTip(toolTip);

    // The parts, which have been shown or hidden here, take their places now, not at a later event
    layout->activate();
}

void PDFAppScanCanvas::updateStage()
{
    const bool isPreview = m_view == PDFAppScanView::Preview;
    const PDFAppScanPageItem* item = m_view == PDFAppScanView::Page ? m_workspace->findPage(m_workspace->getCurrentPageId()) : nullptr;
    if (isPreview)
    {
        const PDFScanSourceCapabilities* capabilities = m_workspace->getSourceCapabilities();
        m_stage->setPage(m_workspace->getPreview(), getPreviewSize(), PageRotation::None);
        m_areaFrame->setBounds(getPreviewSize(), capabilities ? capabilities->minimumSize : QSizeF());
        m_areaFrame->setArea(m_workspace->getScanArea());
    }
    else if (item)
    {
        m_stage->setPage(item->page, item->page.getPageSize() * (25.4 / 72.0), item->turn);
    }
    else
    {
        // The picture is not needed while the scanner works
        m_stage->clear();
    }
    m_areaFrame->setEditable(isPreview && m_workspace->isEditable() && m_messageView->isHidden());
    m_areaFrame->setVisible(isPreview);
    updateCaption();
}

void PDFAppScanCanvas::updateCaption()
{
    if (m_view != PDFAppScanView::Preview)
    {
        m_stage->setCaption(QString());
        return;
    }

    const QRectF area = m_areaFrame->getArea();
    m_areaFrame->setAccessibleDescription(area.isEmpty() ? QString() : tr("%1, %2 mm from the left, %3 mm from the top").arg(getSizeText(area.size()), PDFAppLocale::formatNumber(qRound64(area.left())), PDFAppLocale::formatNumber(qRound64(area.top()))));
    if (m_areaFrame->isDragging() && !area.isEmpty())
    {
        m_stage->setCaption(tr("The frame: %1 · Esc gives the old frame back").arg(getSizeText(area.size())));
    }
    else if (area.isEmpty())
    {
        m_stage->setCaption(tr("The scanner finds the size of the paper itself · draw a frame to scan only a part of the glass"));
    }
    else
    {
        m_stage->setCaption(tr("Drag the frame or its handles · only the part inside is scanned · a size in Paper sets the frame again"));
    }
}

void PDFAppScanCanvas::moveFocus(const QWidget* focused)
{
    // Who works with the canvas by the keyboard goes on there: with the message, the button of the state, the page
    const bool isMessage = !m_messageView->isHidden();
    if (focused && focused->isVisibleTo(this) && focused->isEnabled() && (!isMessage || m_messageView->isAncestorOf(focused)))
    {
        return;
    }

    QWidget* target = isPictureShown() ? m_stageArea.data() : m_stateArea.data();
    if (isMessage)
    {
        target = m_messageView->getPrimaryButton()->isEnabled() ? m_messageView->getPrimaryButton() : m_messageView->getSecondaryButton();
    }
    else if (!isPictureShown() && !m_stateView->getActionButton()->isHidden() && m_stateView->getActionButton()->isEnabled())
    {
        target = m_stateView->getActionButton();
    }
    target->setFocus(Qt::OtherFocusReason);
}

void PDFAppScanCanvas::updateAccessibility()
{
    QString name = m_stateView->getContent().title;
    QString description = m_stateView->getContent().text;
    if (isPictureShown())
    {
        name = getPageTitle();
        description = m_view == PDFAppScanView::Preview ? m_stage->getCaptionLabel()->text() : QString();
    }
    const PDFAppScanMessageContent& message = m_messageView->getContent();
    if (message.isVisible())
    {
        name = message.title;
        description = message.subtitle.isEmpty() ? message.text : message.subtitle + QLatin1Char(' ') + message.text;
    }
    m_stage->setAccessibleName(isPictureShown() ? getPageTitle() : QString());
    if (accessibleName() != name)
    {
        setAccessibleName(name);
    }
    if (accessibleDescription() != description)
    {
        setAccessibleDescription(description);
    }

    // A new view or message is told, the number of the scanned page is not (the title of the state says it)
    const QString key = message.isVisible() ? message.title : QString::number(int(m_view));
    if (m_announcedText != key)
    {
        const bool isFirst = m_announcedText.isEmpty();
        m_announcedText = key;
        if (PDFAppOcrAnnouncer* announcer = isFirst ? nullptr : PDFAppOcrAnnouncer::get(this))
        {
            announcer->announce(description.isEmpty() || (isPictureShown() && !message.isVisible()) ? name : name + QStringLiteral(". ") + description);
        }
    }
}

void PDFAppScanCanvas::updateStatus()
{
    const QString texts = QStringList{ getPageText(), getZoomText(), getEscapeHint() }.join(QLatin1Char('\n'));
    if (texts != m_statusTexts)
    {
        m_statusTexts = texts;

        // The last statement
        Q_EMIT statusChanged();
    }
}

// ------------------------------------------------------------------ the status, Esc, the keys

QString PDFAppScanCanvas::getPageText() const
{
    const int index = m_workspace && m_view == PDFAppScanView::Page ? m_workspace->getPageIndex(m_workspace->getCurrentPageId()) : -1;
    return index >= 0 ? tr("Page %1 / %2").arg(PDFAppLocale::formatNumber(index + 1), PDFAppLocale::formatNumber(qint64(m_workspace->getPages().size()))) : QString();
}

QString PDFAppScanCanvas::getZoomText() const
{
    const double scale = isPictureShown() ? m_stage->getScale() : 0.0;
    return scale > 0.0 ? tr("%1 %").arg(PDFAppLocale::formatNumber(qRound64(scale / PDFAppScanStage::PIXELS_PER_MILLIMETER * 100.0))) : QString();
}

bool PDFAppScanCanvas::handleEscape()
{
    if (m_areaFrame->cancelDrag())
    {
        return true;
    }
    if (!m_messageView->isHidden())
    {
        execute(PDFAppScanAction::CloseMessage);
        return true;
    }
    if (m_workspace && m_view == PDFAppScanView::Preview)
    {
        m_workspace->setPreviewShown(false);
        return true;
    }
    return false;
}

QString PDFAppScanCanvas::getEscapeHint() const
{
    if (!m_messageView->isHidden())
    {
        return tr("Esc closes the message");
    }
    return m_view == PDFAppScanView::Preview ? tr("Esc hides the preview") : QString();
}

std::vector<PDFAppToolKeyGroup> PDFAppScanCanvas::getKeyGroups() const
{
    PDFAppToolKeyGroup group = PDFAppScanAreaFrame::getKeyGroup();
    if (m_view != PDFAppScanView::Preview)
    {
        group.setUnavailable(tr("Show the preview of the glass first"));
    }
    return { group };
}

// ------------------------------------------------------------------ what the user does

void PDFAppScanCanvas::execute(PDFAppScanAction action)
{
    if (!m_workspace)
    {
        return;
    }

    // Each call is the last one: it runs the slots of the tool
    switch (action)
    {
        case PDFAppScanAction::None:
            break;

        case PDFAppScanAction::Scan:
            m_workspace->startScan();
            break;

        case PDFAppScanAction::TryAgain:
            m_workspace->repeatScan();
            break;

        case PDFAppScanAction::ReloadDevices:
        {
            // Without the library nothing is searched and no signal comes: the state says that it was looked for
            QPointer<PDFAppScanCanvas> guard(this);
            m_workspace->refreshDevices();
            if (guard && !PDFDeferredDeletion::isRetired(this) && m_view == PDFAppScanView::Unavailable)
            {
                m_isLibraryAskedAgain = true;
                refresh();
            }
            break;
        }

        case PDFAppScanAction::ChooseScanner:
            openScannerMenu();
            break;

        case PDFAppScanAction::CloseMessage:
            if (m_workspace->getScanError().isError())
            {
                m_workspace->clearScanError();
            }
            else
            {
                m_isUsedElsewhereRead = true;
                refresh();
            }
            break;
    }
}

void PDFAppScanCanvas::openScannerMenu()
{
    if (m_scannerMenu)
    {
        PDFDeferredDeletion::retire(m_scannerMenu.data());
    }

    // By popup, never by exec; parented to the window it belongs to the canvas (the end of the tool retires it)
    QMenu* menu = new QMenu(window());
    menu->setObjectName(QStringLiteral("scanScannerMenu"));
    PDFDeferredDeletion::setOwner(menu, this);
    menu->setLayoutDirection(layoutDirection());
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (const PDFScannerDevice& device : m_workspace->getDevices())
    {
        if (device.id != m_workspace->getSettings().deviceId)
        {
            menu->addAction(PDFAppPageWidgets::escapeMnemonic(device.name))->setData(device.id);
        }
    }

    connect(menu, &QMenu::triggered, this, &PDFAppScanCanvas::onScannerChosen);
    m_scannerMenu = menu;
    const QWidget* button = m_messageView->isHidden() ? m_stateView->getActionButton() : m_messageView->getSecondaryButton();
    menu->popup(button->mapToGlobal(QPoint(0, button->height() + 4)));
}

void PDFAppScanCanvas::onScannerChosen(QAction* action)
{
    // Qt reads the menu after the emission and the choice runs the slots of the tool: from the event loop
    m_chosenScannerId = action->data().toString();
    QMetaObject::invokeMethod(this, &PDFAppScanCanvas::applyChosenScanner, Qt::QueuedConnection);
}

void PDFAppScanCanvas::applyChosenScanner()
{
    if (m_workspace && !m_chosenScannerId.isEmpty())
    {
        PDFAppScanSettings settings = m_workspace->getSettings();
        settings.deviceId = std::exchange(m_chosenScannerId, QString());

        // The last call
        m_workspace->setSettings(settings);
    }
}

void PDFAppScanCanvas::onTurnLeft()
{
    if (m_edits)
    {
        m_edits->execute(PDFAppScanEdits::Command::TurnLeft);
    }
}

void PDFAppScanCanvas::onTurnRight()
{
    if (m_edits)
    {
        m_edits->execute(PDFAppScanEdits::Command::TurnRight);
    }
}

void PDFAppScanCanvas::onReplace()
{
    if (m_edits)
    {
        m_edits->execute(PDFAppScanEdits::Command::Replace);
    }
}

void PDFAppScanCanvas::onRemove()
{
    if (m_edits)
    {
        m_edits->execute(PDFAppScanEdits::Command::Remove);
    }
}

void PDFAppScanCanvas::onZoomChanged(int index)
{
    m_stage->setFit(index == 0);
    updateStatus();
}

void PDFAppScanCanvas::onStageGeometryChanged()
{
    updateStatus();
}

void PDFAppScanCanvas::onAreaChanging()
{
    updateCaption();

    // At 100 % the moved side stays in sight
    if (m_areaFrame->isDragging() && !m_stage->isFit())
    {
        const QPoint position = m_stage->mapFromGlobal(QCursor::pos());
        m_stageArea->ensureVisible(position.x(), position.y(), PDFAppScanAreaFrame::HANDLE_SIZE, PDFAppScanAreaFrame::HANDLE_SIZE);
    }
}

void PDFAppScanCanvas::onAreaChosen(const QRectF& area)
{
    if (!m_workspace)
    {
        return;
    }
    QPointer<PDFAppScanCanvas> guard(this);
    m_workspace->setCustomArea(area);
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        // The frame shows what will be scanned, also when the workspace has cut or refused the area
        refresh();
    }
}

// ------------------------------------------------------------------ events

void PDFAppScanCanvas::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        updateTexts();
        refresh();
    }
}

void PDFAppScanCanvas::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    m_messageView->setGeometry(rect());
    m_stateView->setCanvasWidth(width(), width() < NARROW_WIDTH);
    layoutBar();
}

void PDFAppScanCanvas::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    // The track of the canvas (bg/track), as the canvas of Images to PDF
    QPainter painter(this);
    PDFStylePainter::fillRect(&painter, QRectF(rect()), PDFThemeColors::BgTrack);
}

}   // namespace pdf

#include "moc_pdfappscancanvas.cpp"
