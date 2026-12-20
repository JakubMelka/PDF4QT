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

#include "pdfappocrregionpanel.h"
#include "pdfappocrregionmodes.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolgui.h"
#include "pdfocrdocumentstate.h"

#include <QShowEvent>

namespace pdf
{

/// The rows of the panel
class PDFAppOcrRegionPanelHelper
{
public:
    PDFAppOcrRegionPanelHelper() = delete;

    /// The property of a row with its command
    static constexpr const char* COMMAND_PROPERTY = "ocrRegionsPanelCommand";

    /// The description of a command, which can run (frame 23)
    static QString getDescription(PDFAppOcrCanvasRegions::Command command)
    {
        using Command = PDFAppOcrCanvasRegions::Command;
        switch (command)
        {
            case Command::AddRegion:
                return PDFAppOcrRegionTexts::getAddRegionDescription();
            case Command::AddExcluded:
                return PDFAppOcrRegionTexts::getAddExcludedDescription();
            case Command::FromBlocks:
                return PDFAppOcrRegionTexts::getFromBlocksDescription();
            case Command::Properties:
                return PDFAppOcrRegionTexts::getPropertiesDescription();
            case Command::Remove:
                return PDFAppOcrRegionTexts::getRemoveDescription();
            case Command::None:
                break;
        }
        return QString();
    }
};

PDFAppOcrRegionsPanel::PDFAppOcrRegionsPanel(PDFAppOcrWorkspace* workspace, QToolButton* button, PDFAppDocumentView* view, QWidget* parent) :
    BaseClass(view, PANEL_WIDTH, parent),
    m_workspace(workspace),
    m_button(button)
{
    using Command = PDFAppOcrCanvasRegions::Command;
    setObjectName(QStringLiteral("ocrRegionsPanel"));
    setAccessibleName(PDFAppOcrRegionTexts::tr("Regions"));

    // Frame 23: three commands of the page, a divider, two commands of the selected region
    struct RowSpec
    {
        Command command;
        QString title;
        QString iconName;
        QString objectName;
    };
    const RowSpec specs[] = {
        { Command::AddRegion, PDFAppOcrRegionTexts::getAddRegionText(), QStringLiteral("region-add"), QStringLiteral("ocrRegions-add") },
        { Command::AddExcluded, PDFAppOcrRegionTexts::getAddExcludedText(), QStringLiteral("region-excluded"), QStringLiteral("ocrRegions-addExcluded") },
        { Command::FromBlocks, PDFAppOcrRegionTexts::getFromBlocksText(), QStringLiteral("detect"), QStringLiteral("ocrRegions-fromBlocks") },
        { Command::Properties, PDFAppOcrRegionTexts::getPropertiesText(), QStringLiteral("region-properties"), QStringLiteral("ocrRegions-properties") },
        { Command::Remove, PDFAppOcrRegionTexts::getRemoveText(), QStringLiteral("trash"), QStringLiteral("ocrRegions-remove") },
    };
    for (const RowSpec& spec : specs)
    {
        if (spec.command == Command::Properties)
        {
            addDividerRow();
        }

        PDFTileRow* row = addRow(spec.title, PDFAppOcrRegionPanelHelper::getDescription(spec.command), spec.iconName, PDFTileRow::Kind::MenuItem);
        row->setObjectName(spec.objectName);
        row->setProperty(PDFAppOcrRegionPanelHelper::COMMAND_PROPERTY, int(spec.command));
        connect(row, &PDFTileRow::clicked, this, &PDFAppOcrRegionsPanel::onRowClicked);
        m_rows[spec.command] = row;
    }

    // The workspace, the state and the arbiter are outside of the subtree
    if (workspace && !workspace->isShutDown())
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrRegionsPanel::onStateChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrRegionsPanel::onStateChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrRegionsPanel::onStateChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrRegionsPanel::onStateChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrRegionsPanel::onStateChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrRegionsPanel::onStateChanged);
        }
        if (PDFAppOcrCanvasArbiter* arbiter = workspace->getArbiter())
        {
            PDFDeferredDeletion::connect(arbiter, &PDFAppOcrCanvasArbiter::activeModeChanged, this, &PDFAppOcrRegionsPanel::onActiveModeChanged);
        }
    }
    updateRows();
}

PDFAppOcrRegionsPanel::~PDFAppOcrRegionsPanel()
{

}

PDFTileRow* PDFAppOcrRegionsPanel::getRow(PDFAppOcrCanvasRegions::Command command) const
{
    auto it = m_rows.find(command);
    return it != m_rows.cend() ? it->second.data() : nullptr;
}

void PDFAppOcrRegionsPanel::watchRegions()
{
    // The regions part of the canvas is made after the toolbar: it is connected when it is there (once per part)
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppOcrCanvasRegions* regions = workspace ? PDFAppOcrCanvasRegions::get(workspace) : nullptr;
    if (regions && regions != m_regions.data())
    {
        m_regions = regions;
        PDFDeferredDeletion::connect(regions, &PDFAppOcrCanvasRegions::selectedRegionChanged, this, &PDFAppOcrRegionsPanel::onSelectionChanged);
    }
}

void PDFAppOcrRegionsPanel::updateRows()
{
    watchRegions();
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppOcrCanvasRegions* regions = workspace ? PDFAppOcrCanvasRegions::get(workspace) : nullptr;
    const PDFAppOcrMenuTarget target = regions ? regions->getPanelTarget() : PDFAppOcrMenuTarget();

    // Bounded by the five rows: enabled by the guard; disabled, the description is the reason
    for (const auto& [command, row] : m_rows)
    {
        if (!row)
        {
            continue;
        }

        const PDFOCRPartOutcome guard = regions ? regions->getCommandGuard(command, target) : PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, -1));
        const QString text = guard.isDone() ? PDFAppOcrRegionPanelHelper::getDescription(command) : guard.reason;
        row->setEnabled(guard.isDone());
        row->setDescription(text);
        row->setToolTip(guard.isDone() ? QString() : text);
        row->setAccessibleDescription(text);
    }
}

void PDFAppOcrRegionsPanel::updateButton()
{
    // Frame 26: the button is checked while a region is drawn (and while the panel is open: the toolbar)
    QToolButton* button = m_button.data();
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrCanvasArbiter* arbiter = workspace && !workspace->isShutDown() ? workspace->getArbiter() : nullptr;
    const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr;
    if (!button || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const bool isDrawing = mode && mode->getId() == QLatin1String(PDFAppOcrRegionDrawMode::MODE_ID);
    const bool isChecked = isDrawing || isVisible();
    if (button->isCheckable() && button->isChecked() != isChecked)
    {
        button->setChecked(isChecked);
    }
}

void PDFAppOcrRegionsPanel::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);
    updateRows();
}

void PDFAppOcrRegionsPanel::onRowClicked()
{
    const PDFTileRow* row = qobject_cast<const PDFTileRow*>(sender());
    if (!row || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The panel closes first; the command runs from the event loop (the regions part queues it)
    const PDFAppOcrCanvasRegions::Command command = PDFAppOcrCanvasRegions::Command(row->property(PDFAppOcrRegionPanelHelper::COMMAND_PROPERTY).toInt());
    QPointer<PDFAppOcrRegionsPanel> self(this);
    close();
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFAppOcrCanvasRegions* regions = workspace ? PDFAppOcrCanvasRegions::get(workspace) : nullptr)
    {
        regions->queueCommand(command, regions->getPanelTarget());
    }
}

void PDFAppOcrRegionsPanel::onStateChanged()
{
    if (!PDFDeferredDeletion::isRetired(this) && isVisible())
    {
        updateRows();
    }
}

void PDFAppOcrRegionsPanel::onSelectionChanged()
{
    onStateChanged();
}

void PDFAppOcrRegionsPanel::onActiveModeChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateButton();
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrRegionsToolbarContribution
// -------------------------------------------------------------------------

PDFAppOcrRegionsToolbarContribution::~PDFAppOcrRegionsToolbarContribution() = default;

void PDFAppOcrRegionsToolbarContribution::attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const
{
    if (!button || !workspace || workspace->isShutDown())
    {
        return;
    }

    // The panel is a child of the button (closed with the toolbar); the toolbar opens it
    const PDFAppToolHost* host = gui ? gui->getHost() : nullptr;
    PDFAppOcrRegionsPanel* panel = new PDFAppOcrRegionsPanel(workspace, button, host ? host->getView() : nullptr, button);
    if (PDFAppToolToolbar* toolbar = gui ? gui->getToolbar() : nullptr)
    {
        toolbar->addPanel(button, panel);
    }
}

PDFAppOcrRegionsPanel* PDFAppOcrRegionsToolbarContribution::getPanel(QToolButton* button)
{
    return button ? button->findChild<PDFAppOcrRegionsPanel*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

}   // namespace pdf

#include "moc_pdfappocrregionpanel.cpp"
