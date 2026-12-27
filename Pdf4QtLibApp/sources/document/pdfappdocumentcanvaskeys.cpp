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

#include "pdfappdocumentcanvaskeys.h"

#include "pdfappannotationcreatetools.h"
#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocumentview.h"

#include "pdfadvancedtools.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"

#include <QAction>

#include <functional>

namespace pdf
{

PDFAppToolKeyGroup PDFAppDocumentCanvasKeys::getSelectionGroup(const PDFAppDocumentView* view, bool isToolActive)
{
    const PDFWidgetAnnotationManager* manager = view->getAnnotationManager();
    const size_t count = manager->getSelectedAnnotations().size();
    const PDFWidgetAnnotationManager::SelectionKeyState state = manager->getSelectionKeyState();

    PDFAppToolKeyGroup group(count == 1 ? tr("On the selected annotation") : tr("On the selected annotations"), QString(), PDFAppToolKeyGroup::Place::Canvas);
    if (state.isPointActive)
    {
        group.add(KeyClaimed, tr("Move the point by 1 pt"), PDFAppToolKey::getArrows());
        group.add(KeyClaimed, tr("Move the point by 10 pt"), PDFAppToolKey::getArrows(Qt::ShiftModifier));
        group.add(KeyClaimed, tr("Add a point behind it"), { QKeySequence(Qt::Key_Insert) }).setAvailable(state.canInsertPoint, tr("Not at this point"));
        group.add(KeyClaimed, tr("Remove the point"), { QKeySequence(Qt::Key_Delete) }).setAvailable(state.canRemovePoint, tr("Too few points"));
    }
    else if (state.isMovable)
    {
        // A locked annotation leaves the arrows to Next line and Previous line
        group.add(KeyClaimed, tr("Move by 1 pt"), PDFAppToolKey::getArrows());
        group.add(KeyClaimed, tr("Move by 10 pt"), PDFAppToolKey::getArrows(Qt::ShiftModifier));
    }
    if (state.hasPoints)
    {
        // An active tool leaves Alt + Left / Right to the commands of the window
        const KeyId id = isToolActive ? KeyFree : KeyClaimed;
        group.add(id, tr("Next point"), { QKeySequence(Qt::ALT | Qt::Key_Right) });
        group.add(id, tr("Previous point"), { QKeySequence(Qt::ALT | Qt::Key_Left) });
    }

    if (!isToolActive)
    {
        if (count == 1)
        {
            group.add(KeyFree, tr("Open the properties"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) });
        }
        group.add(KeyFree, tr("Open the menu of the selection"), { QKeySequence(Qt::SHIFT | Qt::Key_F10), QKeySequence(Qt::Key_Menu) });
        if (!view->isFullScreen())
        {
            group.add(KeyFree, state.isPointActive ? tr("Leave the point") : tr("Clear the selection"), { QKeySequence(Qt::Key_Escape) });
        }
    }
    return group;
}

PDFAppToolKeyGroup PDFAppDocumentCanvasKeys::getActiveToolGroup(const PDFAppDocumentView* view, const PDFWidgetTool* tool)
{
    const QList<QKeySequence> enter = { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) };
    if (view->getToolManager()->isTablePicked())
    {
        // The keys of the command Copy copy the table (PDFToolManager::setCopyKeySequences), as Enter does
        PDFAppToolKeyGroup group(tr("In the marked table"), QString(), PDFAppToolKeyGroup::Place::Canvas);
        const QAction* copyAction = view->getCanvasAction(PDFAppCommands::copy());
        group.add(KeyClaimed, tr("Copy the table"), (copyAction ? copyAction->shortcuts() : QList<QKeySequence>()) + enter);
        if (!view->isFullScreen())
        {
            group.add(KeyFree, tr("End the tool"), { QKeySequence(Qt::Key_Escape) });
        }
        return group;
    }

    // The tool, which picks the points or the rectangle now: the tool itself or its part
    PDFAppToolKeyGroup group(tr("In the active tool"), QString(), PDFAppToolKeyGroup::Place::Canvas);
    const PDFPickTool* pickTool = qobject_cast<const PDFPickTool*>(tool);
    for (const PDFPickTool* part : tool->findChildren<PDFPickTool*>(QString(), Qt::FindDirectChildrenOnly))
    {
        if (part->isActive())
        {
            pickTool = part;
        }
    }

    using LineType = PDFCreateLineTypeTool::Type;
    if (const PDFCreateLineTypeTool* lineTool = qobject_cast<const PDFCreateLineTypeTool*>(tool))
    {
        if (lineTool->getType() == LineType::PolyLine || lineTool->getType() == LineType::Polygon)
        {
            group.add(KeyFree, tr("Finish the shape"), enter).setAvailable(lineTool->hasEnoughPoints(), tr("Click three points first"));
        }
        if (lineTool->getType() != LineType::Rectangle)
        {
            group.add(KeyFree, tr("Only horizontal and vertical lines, on or off"), { QKeySequence(Qt::Key_O) });
        }
    }
    if (pickTool)
    {
        group.add(KeyFree, tr("Show or hide the large cross"), { QKeySequence(Qt::Key_C) });
    }
    if (!view->isFullScreen())
    {
        const PDFAppPageLinkTool* pageLinkTool = qobject_cast<const PDFAppPageLinkTool*>(tool);
        const bool isStepBack = pageLinkTool && pageLinkTool->getStep() == PDFAppPageLinkTool::Step::Target;
        group.add(KeyFree, isStepBack ? tr("Draw the link area again") : tr("End the tool"), { QKeySequence(Qt::Key_Escape) });
    }
    return group;
}

PDFAppToolKeyGroup PDFAppDocumentCanvasKeys::getPresentationKeys()
{
    PDFAppToolKeyGroup group(tr("In the full screen"), QString(), PDFAppToolKeyGroup::Place::Canvas);
    group.add(KeyNextPage, tr("Next page"), { QKeySequence(Qt::Key_Right), QKeySequence(Qt::Key_Down), QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter),
                                              QKeySequence(Qt::Key_Space), QKeySequence(Qt::Key_PageDown) });
    group.add(KeyPreviousPage, tr("Previous page"), { QKeySequence(Qt::Key_Left), QKeySequence(Qt::Key_Up), QKeySequence(Qt::SHIFT | Qt::Key_Return), QKeySequence(Qt::SHIFT | Qt::Key_Enter),
                                                      QKeySequence(Qt::SHIFT | Qt::Key_Space), QKeySequence(Qt::Key_Backspace), QKeySequence(Qt::Key_PageUp) });
    group.add(KeyFirstPage, tr("First page"), { QKeySequence(Qt::Key_Home) });
    group.add(KeyLastPage, tr("Last page"), { QKeySequence(Qt::Key_End) });
    return group;
}

bool PDFAppDocumentCanvasKeys::isWithoutSequence(const PDFAppToolKey& key)
{
    return key.sequences.isEmpty();
}

void PDFAppDocumentCanvasKeys::removeTakenKeys(const PDFAppDocumentView* view, std::vector<PDFAppToolKeyGroup>& groups)
{
    const PDFAppContext* context = view->getContext();
    const PDFAppCommandRegistry* registry = context ? context->getCommandRegistry() : nullptr;
    if (!registry)
    {
        return;
    }

    for (const auto& [commandId, shortcuts] : registry->getActiveShortcuts(view->getUserShortcuts()))
    {
        const PDFAppCommand* command = registry->findCommand(commandId);
        if (!command || command->scope == PDFAppCommandScope::Panel)
        {
            continue;
        }
        for (PDFAppToolKeyGroup& group : groups)
        {
            for (PDFAppToolKey& key : group.keys)
            {
                if (key.id != KeyClaimed)
                {
                    for (const QKeySequence& shortcut : shortcuts)
                    {
                        key.sequences.removeAll(shortcut);
                    }
                }
            }
        }
    }
    for (PDFAppToolKeyGroup& group : groups)
    {
        std::erase_if(group.keys, &PDFAppDocumentCanvasKeys::isWithoutSequence);
    }
    std::erase_if(groups, std::mem_fn(&PDFAppToolKeyGroup::isEmpty));
}

std::vector<PDFAppToolKeyGroup> PDFAppDocumentCanvasKeys::getKeyGroups(const PDFAppDocumentView* view)
{
    std::vector<PDFAppToolKeyGroup> groups;
    if (!view || view->isToolModeActive() || !view->getToolManager() || !view->getAnnotationManager())
    {
        return groups;
    }

    // Select text, which lets the annotations be selected, is the default pointer mode, not a tool to end
    const PDFToolManager* toolManager = view->getToolManager();
    const PDFSelectTextTool* selectTextTool = toolManager->getSelectTextTool();
    const PDFWidgetTool* activeTool = toolManager->getActiveTool();
    const PDFWidgetTool* tool = activeTool != selectTextTool ? activeTool : nullptr;
    if (tool)
    {
        groups.push_back(getActiveToolGroup(view, tool));
    }
    if (view->hasTextSelection() && !view->isFullScreen())
    {
        PDFAppToolKeyGroup group(tr("On the selected text"), QString(), PDFAppToolKeyGroup::Place::Canvas);
        group.add(KeyFree, tr("Clear the selection"), { QKeySequence(Qt::Key_Escape) });
        groups.push_back(std::move(group));
    }
    else if (view->getAnnotationManager()->hasSelection())
    {
        groups.push_back(getSelectionGroup(view, tool != nullptr));
    }
    if (view->isFullScreen())
    {
        // A selected annotation and an active tool have their keys first
        PDFAppToolKeyGroup group = getPresentationKeys();
        for (const PDFAppToolKeyGroup& otherGroup : groups)
        {
            for (const PDFAppToolKey& otherKey : otherGroup.keys)
            {
                for (PDFAppToolKey& key : group.keys)
                {
                    for (const QKeySequence& sequence : otherKey.sequences)
                    {
                        key.sequences.removeAll(sequence);
                    }
                }
            }
        }
        group.add(KeyFree, tr("Leave the full screen"), { QKeySequence(Qt::Key_Escape) });
        groups.push_back(std::move(group));
    }
    removeTakenKeys(view, groups);
    return groups;
}

}   // namespace pdf
