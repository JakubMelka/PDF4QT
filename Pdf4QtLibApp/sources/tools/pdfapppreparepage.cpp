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

#include "pdfapppreparepage.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfapplocale.h"
#include "pdfapppreparecanvas.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfthemecolors.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QHBoxLayout>
#include <QMenu>
#include <QToolButton>

#include <cmath>
#include <iterator>

namespace pdf
{

// -------------------------------------------------------------------------
// PDFAppPrepareUndoTarget
// -------------------------------------------------------------------------

PDFAppPrepareUndoTarget::PDFAppPrepareUndoTarget(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppPrepareUndoTarget::~PDFAppPrepareUndoTarget()
{

}

void PDFAppPrepareUndoTarget::setSession(PDFScanPreparationSession* session)
{
    if (m_session == session)
    {
        return;
    }

    if (m_session)
    {
        m_session->disconnect(this);
    }
    m_session = session;
    if (session)
    {
        // A sibling (both are children of the GUI)
        connect(session, &PDFScanPreparationSession::undoChanged, this, &PDFAppPrepareUndoTarget::onUndoChanged);
    }

    // The last statement
    Q_EMIT undoStateChanged();
}

bool PDFAppPrepareUndoTarget::isLocked() const
{
    // R13c-10: the ONE predicate of the lock of the detection (a call of the session, or the gap of a chain); a target
    // without its GUI reads the session
    if (const PDFAppToolGUIPrepareScans* gui = qobject_cast<const PDFAppToolGUIPrepareScans*>(parent()))
    {
        return gui->isOwnRunActive();
    }
    return m_session && m_session->isDetecting();
}

void PDFAppPrepareUndoTarget::updateLock()
{
    // The last statement: the shell reads canUndo / canRedo again
    Q_EMIT undoStateChanged();
}

bool PDFAppPrepareUndoTarget::canUndo() const
{
    return m_session && !isLocked() && m_session->canUndo();
}

bool PDFAppPrepareUndoTarget::canRedo() const
{
    return m_session && !isLocked() && m_session->canRedo();
}

void PDFAppPrepareUndoTarget::undo()
{
    if (!canUndo())
    {
        return;
    }

    // The session says what changed (pagesChanged, undoChanged); a refusal is told with its reason
    QPointer<PDFAppPrepareUndoTarget> self(this);
    const PDFOCRPartOutcome outcome = m_session->undo();
    if (self && !outcome.isDone())
    {
        // The last statement
        Q_EMIT refused(outcome.reason);
    }
}

void PDFAppPrepareUndoTarget::redo()
{
    if (!canRedo())
    {
        return;
    }

    QPointer<PDFAppPrepareUndoTarget> self(this);
    const PDFOCRPartOutcome outcome = m_session->redo();
    if (self && !outcome.isDone())
    {
        // The last statement
        Q_EMIT refused(outcome.reason);
    }
}

void PDFAppPrepareUndoTarget::onUndoChanged()
{
    // The last statement
    Q_EMIT undoStateChanged();
}

// -------------------------------------------------------------------------
// PDFAppPreparePageToolbar
// -------------------------------------------------------------------------

/// The states of the buttons of the toolbar
class PDFAppPreparePageToolbarHelper
{
public:
    PDFAppPreparePageToolbarHelper() = delete;

    /// The text, the enabled state and the reason of a disabled button (tooltip, accessible description) at once
    static void setButton(QToolButton* button, const QString& text, bool isEnabled, const QString& reason)
    {
        if (!button)
        {
            return;
        }
        if (!text.isEmpty())
        {
            button->setText(text);
            button->setAccessibleName(text);
        }
        button->setEnabled(isEnabled);
        button->setToolTip(isEnabled ? button->accessibleName() : reason);
        button->setAccessibleDescription(isEnabled ? QString() : reason);
    }
};

PDFAppPreparePageToolbar::PDFAppPreparePageToolbar(PDFAppToolGUIPrepareScans* gui, QWidget* parent) :
    BaseClass(parent),
    m_gui(gui)
{
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::ACTION_GAP);

    struct ButtonDefinition
    {
        Button button;
        const char* objectName;
        const char* iconName;
        bool isIconOnly;
        bool hasDividerBefore;
    };

    const ButtonDefinition definitions[] =
    {
        { Button::Detect, "prepareActionDetect", "detect", false, false },
        { Button::ResultView, "prepareActionResultView", "pages", true, true },
        { Button::TableView, "prepareActionTableView", "table", true, false },
        { Button::Grid, "prepareActionGrid", "grid-mm", false, false },
        { Button::Copy, "prepareActionCopy", "files", false, true },
        { Button::Reset, "prepareActionReset", "rotation-reset", false, false }
    };

    for (const ButtonDefinition& definition : definitions)
    {
        if (definition.hasDividerBefore)
        {
            layout->addWidget(new PDFAppToolbarDivider(Qt::Vertical, 20, 6, PDFThemeColors::BorderSeparator, this));
        }

        const QString objectName = QString::fromLatin1(definition.objectName);
        const QString iconName = QString::fromLatin1(definition.iconName);
        QToolButton* button = definition.isIconOnly ? PDFAppDocumentToolbar::createToolbarButton(objectName, iconName, this)
                                                    : PDFAppDocumentToolbar::createToolbarMenuButton(objectName, iconName, this);
        if (!definition.isIconOnly)
        {
            button->setCheckable(false);
            button->setProperty(PDFAppToolToolbar::NARROW_FIRST_PROPERTY, true);
        }
        layout->addWidget(button);
        m_buttons[definition.button] = button;
    }

    // The buttons are children: plain connections
    connect(getButton(Button::Detect), &QToolButton::clicked, this, &PDFAppPreparePageToolbar::onDetectClicked);
    connect(getButton(Button::Grid), &QToolButton::clicked, this, &PDFAppPreparePageToolbar::onGridClicked);
    connect(getButton(Button::Copy), &QToolButton::clicked, this, &PDFAppPreparePageToolbar::onCopyClicked);
    connect(getButton(Button::Reset), &QToolButton::clicked, this, &PDFAppPreparePageToolbar::onResetClicked);
    connect(getButton(Button::ResultView), &QToolButton::clicked, this, &PDFAppPreparePageToolbar::onResultViewClicked);
    connect(getButton(Button::TableView), &QToolButton::clicked, this, &PDFAppPreparePageToolbar::onTableViewClicked);
    getButton(Button::ResultView)->setCheckable(true);
    getButton(Button::TableView)->setCheckable(true);

    // The GUI and the session are outside of the subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::currentPageChanged, this, &PDFAppPreparePageToolbar::onStateChanged);
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::detectionStateChanged, this, &PDFAppPreparePageToolbar::onStateChanged);
        if (PDFScanPreparationSession* session = gui->getSession())
        {
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPreparePageToolbar::onStateChanged);
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pagesChanged, this, &PDFAppPreparePageToolbar::onStateChanged);
        }
    }

    updateButtons();
}

PDFAppPreparePageToolbar::~PDFAppPreparePageToolbar()
{

}

const std::vector<int>& PDFAppPreparePageToolbar::getGridSteps()
{
    // Three steps of the menu "Grid" (no frame): 5, 10 (the frame) and 20 millimeters
    static const std::vector<int> steps = { 5, 10, 20 };
    return steps;
}

void PDFAppPreparePageToolbar::attachHost(PDFAppPrepareCanvasHost* host)
{
    if (m_host == host)
    {
        return;
    }

    m_host = host;
    if (host)
    {
        // The host belongs to another zone of the shell
        PDFDeferredDeletion::connect(host, &PDFAppPrepareCanvasHost::currentKindChanged, this, &PDFAppPreparePageToolbar::onStateChanged);
        PDFDeferredDeletion::connect(host, &PDFAppPrepareCanvasHost::viewsChanged, this, &PDFAppPreparePageToolbar::onStateChanged);
    }
    updateButtons();
}

QToolButton* PDFAppPreparePageToolbar::getButton(Button button) const
{
    auto it = m_buttons.find(button);
    return it != m_buttons.cend() ? it->second.data() : nullptr;
}

PDFScanPreparationSession* PDFAppPreparePageToolbar::getSession() const
{
    return m_gui && !PDFDeferredDeletion::isRetired(this) ? m_gui->getSession() : nullptr;
}

QString PDFAppPreparePageToolbar::getDetectText(bool isDetecting)
{
    return isDetecting ? tr("Detecting…") : tr("Detect on checked");
}

QString PDFAppPreparePageToolbar::getGridText(double gridSpacing)
{
    const qint64 millimeters = std::isfinite(gridSpacing) ? qRound64(gridSpacing * 25.4 / 72.0) : 10;
    return tr("Grid %1 mm").arg(PDFAppLocale::formatNumber(millimeters));
}

QString PDFAppPreparePageToolbar::getCopyMessage(int changedPages, int refusedPages)
{
    // English has its singular in the source: no translation file is loaded for it
    const QString changed = changedPages == 1 ? tr("Copied to %Ln page", nullptr, changedPages) : tr("Copied to %Ln pages", nullptr, changedPages);
    if (refusedPages <= 0)
    {
        return changed;
    }
    return refusedPages == 1 ? tr("%1 · %Ln page kept its own values", nullptr, refusedPages).arg(changed) : tr("%1 · %Ln pages kept their own values", nullptr, refusedPages).arg(changed);
}

QString PDFAppPreparePageToolbar::getResetMessage(int pages)
{
    return pages == 1 ? tr("%Ln page reset", nullptr, pages) : tr("%Ln pages reset", nullptr, pages);
}

void PDFAppPreparePageToolbar::updateButtons()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFScanPreparationSession* session = getSession();
    // The detection of the page of the tool: also between two calls of its chain (WIRE)
    const bool isDetecting = session && m_gui && m_gui->isOwnRunActive();
    const bool hasPage = session && m_gui && m_gui->getCurrentPage() >= 0 && m_gui->getCurrentPage() < session->getPageCount();
    const PDFScanPreparationDefaults defaults = session ? session->getDefaults() : PDFScanPreparationDefaults();

    // A disabled control says its reason (tooltip and accessible description; no frame)
    const QString detectingReason = tr("Wait until the detection ends or stop it.");
    const QString noPageReason = tr("The document has no page to prepare.");

    using Helper = PDFAppPreparePageToolbarHelper;
    Helper::setButton(getButton(Button::Detect), getDetectText(isDetecting), hasPage && !isDetecting, isDetecting ? detectingReason : noPageReason);
    Helper::setButton(getButton(Button::Grid), getGridText(defaults.gridSpacing), session != nullptr, noPageReason);
    Helper::setButton(getButton(Button::Copy), tr("Copy to checked"), hasPage && !isDetecting, isDetecting ? detectingReason : noPageReason);
    Helper::setButton(getButton(Button::Reset), tr("Reset page"), hasPage && !isDetecting, isDetecting ? detectingReason : noPageReason);

    // The view buttons: checked while their kind is shown, disabled with the reason of the host without a view
    const std::pair<Button, PDFAppPrepareViewKind> views[] = { { Button::ResultView, PDFAppPrepareViewKind::Result }, { Button::TableView, PDFAppPrepareViewKind::Table } };
    for (const auto& [buttonId, kind] : views)
    {
        QToolButton* button = getButton(buttonId);
        const bool hasView = m_host && m_host->hasView(kind);
        const QString name = PDFAppPrepareCanvasHost::getViewName(kind);
        button->setAccessibleName(name);
        button->setEnabled(hasView);
        button->setChecked(hasView && m_host->getCurrentKind() == kind);
        button->setToolTip(hasView ? name : PDFAppPrepareCanvasHost::getNoViewReason(kind));
        button->setAccessibleDescription(hasView ? QString() : PDFAppPrepareCanvasHost::getNoViewReason(kind));
    }
}

void PDFAppPreparePageToolbar::onStateChanged()
{
    updateButtons();
}

void PDFAppPreparePageToolbar::closeMenu()
{
    if (m_menu)
    {
        QMenu* menu = m_menu.data();
        m_menu = nullptr;
        menu->close();
        PDFDeferredDeletion::retire(menu);
    }
}

void PDFAppPreparePageToolbar::addMenuItem(QMenu* menu, const QString& text, const QString& description, const QString& iconName, void (PDFAppPreparePageToolbar::*slot)(), bool isChecked, bool isCheckable)
{
    QAction* action = menu->addAction(iconName.isEmpty() ? QIcon() : PDFThemeIcons::getIcon(iconName), text);
    action->setToolTip(description.isEmpty() ? text : description);
    action->setCheckable(isCheckable);
    action->setChecked(isChecked);

    // Queued: the slot may change the pages under the menu (Qt reads the menu after the signal)
    connect(action, &QAction::triggered, this, slot, Qt::QueuedConnection);
}

QMenu* PDFAppPreparePageToolbar::openMenu(Button buttonId)
{
    closeMenu();
    QToolButton* button = getButton(buttonId);
    const PDFScanPreparationSession* session = getSession();
    if (!button || !button->isEnabled() || !session || PDFDeferredDeletion::isRetired(this))
    {
        return nullptr;
    }

    QMenu* menu = new QMenu(window());
    menu->setObjectName(QStringLiteral("prepareMenu"));
    menu->setLayoutDirection(layoutDirection());
    menu->setToolTipsVisible(true);

    // Parented to the window, the menu belongs to the toolbar: the end of the tool retires it
    PDFDeferredDeletion::setOwner(menu, this);

    switch (buttonId)
    {
        case Button::Detect:
            menu->setObjectName(QStringLiteral("prepareDetectMenu"));
            addMenuItem(menu, tr("Checked pages"), tr("Skew, content and spine of the checked pages"), QStringLiteral("detect"), &PDFAppPreparePageToolbar::onDetectCheckedTriggered);
            addMenuItem(menu, tr("This page"), tr("Only the page shown"), QStringLiteral("page-current"), &PDFAppPreparePageToolbar::onDetectPageTriggered);
            break;

        case Button::Grid:
        {
            menu->setObjectName(QStringLiteral("prepareGridMenu"));
            const PDFScanPreparationDefaults defaults = session->getDefaults();
            const qint64 shownStep = defaults.isGridShown ? qRound64(defaults.gridSpacing * 25.4 / 72.0) : 0;
            addMenuItem(menu, tr("Off"), QString(), QStringLiteral("ban"), &PDFAppPreparePageToolbar::onGridOffTriggered, !defaults.isGridShown, true);
            void (PDFAppPreparePageToolbar::*stepSlots[])() = { &PDFAppPreparePageToolbar::onGridStep0Triggered, &PDFAppPreparePageToolbar::onGridStep1Triggered, &PDFAppPreparePageToolbar::onGridStep2Triggered };
            const std::vector<int>& steps = getGridSteps();
            for (size_t i = 0; i < steps.size() && i < std::size(stepSlots); ++i)
            {
                addMenuItem(menu, tr("%1 mm").arg(PDFAppLocale::formatNumber(steps[i])), QString(), QStringLiteral("grid-mm"), stepSlots[i], shownStep == steps[i], true);
            }
            break;
        }

        case Button::Copy:
            // Frame convert-prepare-scans-menus
            menu->setObjectName(QStringLiteral("prepareCopyMenu"));
            addMenuItem(menu, tr("Straightening"), tr("Angle and the switch of this page"), QStringLiteral("deskew"), &PDFAppPreparePageToolbar::onCopyStraighteningTriggered);
            addMenuItem(menu, tr("Split"), tr("Mode, position, gutter and order"), QStringLiteral("split-spread"), &PDFAppPreparePageToolbar::onCopySplitTriggered);
            addMenuItem(menu, tr("Crop"), tr("Mode and margin"), QStringLiteral("crop"), &PDFAppPreparePageToolbar::onCopyCropTriggered);
            menu->addSeparator();
            addMenuItem(menu, tr("All settings"), QString(), QStringLiteral("files"), &PDFAppPreparePageToolbar::onCopyAllTriggered);
            break;

        case Button::Reset:
            menu->setObjectName(QStringLiteral("prepareResetMenu"));
            addMenuItem(menu, tr("This page"), tr("The settings of the page shown back to the defaults and the detected values"), QStringLiteral("page-current"), &PDFAppPreparePageToolbar::onResetPageTriggered);
            addMenuItem(menu, tr("The checked pages"), tr("The settings of every checked page back to the defaults and the detected values"), QStringLiteral("check-double"), &PDFAppPreparePageToolbar::onResetCheckedTriggered);
            break;

        default:
            PDFDeferredDeletion::retire(menu);
            return nullptr;
    }

    // Under the button, at its leading edge; nothing waits for the menu
    m_menu = menu;
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const QPoint corner = button->layoutDirection() == Qt::RightToLeft ? button->rect().bottomRight() : button->rect().bottomLeft();
    menu->popup(button->mapToGlobal(corner));
    return menu;
}

void PDFAppPreparePageToolbar::onDetectClicked()
{
    openMenu(Button::Detect);
}

void PDFAppPreparePageToolbar::onGridClicked()
{
    openMenu(Button::Grid);
}

void PDFAppPreparePageToolbar::onCopyClicked()
{
    openMenu(Button::Copy);
}

void PDFAppPreparePageToolbar::onResetClicked()
{
    openMenu(Button::Reset);
}

void PDFAppPreparePageToolbar::onResultViewClicked()
{
    // The button toggles between its view and the page view
    if (m_host && !PDFDeferredDeletion::isRetired(this))
    {
        const bool isShown = m_host->getCurrentKind() == PDFAppPrepareViewKind::Result;
        updateButtons();

        // The last call: the slots of the host run
        m_host->setCurrentKind(isShown ? PDFAppPrepareViewKind::Page : PDFAppPrepareViewKind::Result);
    }
}

void PDFAppPreparePageToolbar::onTableViewClicked()
{
    if (m_host && !PDFDeferredDeletion::isRetired(this))
    {
        const bool isShown = m_host->getCurrentKind() == PDFAppPrepareViewKind::Table;
        updateButtons();

        // The last call: the slots of the host run
        m_host->setCurrentKind(isShown ? PDFAppPrepareViewKind::Page : PDFAppPrepareViewKind::Table);
    }
}

void PDFAppPreparePageToolbar::detectCheckedPages()
{
    if (m_gui && getSession())
    {
        // The last call: the GUI tells the shell and the parts
        m_gui->startDetection();
    }
}

void PDFAppPreparePageToolbar::detectCurrentPage()
{
    if (!m_gui || !getSession())
    {
        return;
    }

    // R13c-1: the page shown alone is the chain of one page of the ONE entry of the GUI (the poll, the lock of the
    // parts and of the shell, "Stop (0/1)"); a refusal is shown by the GUI with its reason. The last call.
    m_gui->startDetection(std::vector<PDFInteger>({ m_gui->getCurrentPage() }));
}

void PDFAppPreparePageToolbar::setGridStep(int millimeters)
{
    PDFScanPreparationSession* session = getSession();
    if (!session || !m_gui)
    {
        return;
    }

    PDFScanPreparationDefaults defaults = session->getDefaults();
    defaults.isGridShown = millimeters > 0;
    if (millimeters > 0)
    {
        defaults.gridSpacing = double(millimeters) * 72.0 / 25.4;
    }

    QPointer<PDFAppToolGUIPrepareScans> gui = m_gui;
    const PDFOCRPartOutcome outcome = gui->setDefaults(defaults);
    if (gui)
    {
        // Frame r1.5: the grid with the keys of the rotation; the last call
        gui->showMessage(outcome.isDone() ? (defaults.isGridShown ? PDFAppToolGUIPrepareScans::getGridStatusText(defaults.gridSpacing) : QString()) : outcome.reason);
    }
}

void PDFAppPreparePageToolbar::copyToChecked(PDFScanPreparationCopy what)
{
    PDFScanPreparationSession* session = getSession();
    if (!session || !m_gui || m_gui->getCurrentPage() < 0)
    {
        return;
    }

    int changedPages = 0;
    int refusedPages = 0;
    QPointer<PDFAppToolGUIPrepareScans> gui = m_gui;
    const PDFOCRPartOutcome outcome = session->copyToCheckedPages(gui->getCurrentPage(), what, &changedPages, &refusedPages);
    if (gui)
    {
        // The counts of the changed and refused pages; the last call
        gui->showMessage(outcome.isDone() ? getCopyMessage(changedPages, refusedPages) : outcome.reason);
    }
}

void PDFAppPreparePageToolbar::resetCurrentPage()
{
    PDFScanPreparationSession* session = getSession();
    if (!session || !m_gui || m_gui->getCurrentPage() < 0)
    {
        return;
    }

    QPointer<PDFAppToolGUIPrepareScans> gui = m_gui;
    const PDFOCRPartOutcome outcome = session->resetPages({ gui->getCurrentPage() });
    if (gui)
    {
        // The last call
        gui->showMessage(outcome.isDone() ? getResetMessage(1) : outcome.reason);
    }
}

void PDFAppPreparePageToolbar::resetCheckedPages()
{
    PDFScanPreparationSession* session = getSession();
    if (!session || !m_gui)
    {
        return;
    }

    // The checked pages of the session (bounded by the pages)
    const std::set<PDFInteger> checked = session->getCheckedPages();
    const std::vector<PDFInteger> pages(checked.cbegin(), checked.cend());
    if (pages.empty())
    {
        m_gui->showMessage(tr("No page is checked."));
        return;
    }

    QPointer<PDFAppToolGUIPrepareScans> gui = m_gui;
    const PDFOCRPartOutcome outcome = session->resetPages(pages);
    if (gui)
    {
        // The last call
        gui->showMessage(outcome.isDone() ? getResetMessage(int(pages.size())) : outcome.reason);
    }
}

void PDFAppPreparePageToolbar::onDetectCheckedTriggered()
{
    detectCheckedPages();
}

void PDFAppPreparePageToolbar::onDetectPageTriggered()
{
    detectCurrentPage();
}

void PDFAppPreparePageToolbar::onGridOffTriggered()
{
    setGridStep(0);
}

void PDFAppPreparePageToolbar::onGridStep0Triggered()
{
    setGridStep(getGridSteps()[0]);
}

void PDFAppPreparePageToolbar::onGridStep1Triggered()
{
    setGridStep(getGridSteps()[1]);
}

void PDFAppPreparePageToolbar::onGridStep2Triggered()
{
    setGridStep(getGridSteps()[2]);
}

void PDFAppPreparePageToolbar::onCopyStraighteningTriggered()
{
    copyToChecked(PDFScanPreparationCopy::Straightening);
}

void PDFAppPreparePageToolbar::onCopySplitTriggered()
{
    copyToChecked(PDFScanPreparationCopy::Split);
}

void PDFAppPreparePageToolbar::onCopyCropTriggered()
{
    copyToChecked(PDFScanPreparationCopy::Crop);
}

void PDFAppPreparePageToolbar::onCopyAllTriggered()
{
    copyToChecked(PDFScanPreparationCopy::All);
}

void PDFAppPreparePageToolbar::onResetPageTriggered()
{
    resetCurrentPage();
}

void PDFAppPreparePageToolbar::onResetCheckedTriggered()
{
    resetCheckedPages();
}

}   // namespace pdf

#include "moc_pdfapppreparepage.cpp"
