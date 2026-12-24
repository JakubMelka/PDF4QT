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

#include "pdfappeditcontentmenus.h"

#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfdocumenttoolgui.h"
#include "pdfshortcutrepository.h"

#include "pdfcomponentrows.h"
#include "pdfthemeiconengine.h"

#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"

#include <QAction>
#include <QCoreApplication>
#include <QEvent>
#include <QPointer>
#include <QTransform>

#include <algorithm>
#include <map>
#include <memory>
#include <set>

namespace pdf
{

/// What the actions of the selection act on (zadani_gui.md 4.18, 4.27): the selected objects of the edited container
/// inside of the edited root, without the nodes of a selected group (the group carries them), without unknown content
/// (never alone) and - for a change of the content - without locked objects
class PDFAppEditContentMenusHelper
{
public:
    PDFAppEditContentMenusHelper() = delete;

    /// Levels of the walks to the root (the builder goes to PDFContentContainer::MAXIMUM_DEPTH)
    static constexpr int MAXIMUM_DEPTH = PDFContentContainer::MAXIMUM_DEPTH + 4;

    /// The move of Duplicate in the default space of the container (to the right and down)
    static constexpr PDFReal DUPLICATE_OFFSET = 10.0;

    /// The work of the helpers (R7-3, R7-9; tests): the selected nodes inspected and the comparisons of the sets of
    /// places. GUI thread.
    static quint64& getWorkCounter()
    {
        static quint64 counter = 0;
        return counter;
    }

    /// The order of the node identifiers, which counts its comparisons (getWorkCounter)
    struct CountingLess
    {
        bool operator()(const PDFContentNodeId& left, const PDFContentNodeId& right) const
        {
            ++getWorkCounter();
            return left < right;
        }
    };

    /// The selected node is an object of the actions: a node of the edited container (the selection holds nodes of one
    /// container), a row of the tree, not the edited root, not unknown content, inside of the edited root, without a
    /// selected ancestor (the ancestor carries it); for a change of the content (\p isLockedIncluded false) the one rule
    /// of the lock, PDFAppEditContentContext::isNodeChangeable (R7-4: the node and its ancestors unlocked). \p position
    /// gets the indices from the root to the node (the order of the content). Cost: the depth of the node, one lookup
    /// of the selection per level.
    static bool isObject(const PDFAppEditContentContext* context, const PDFContentContainer& container, const PDFAppEditContentSelection& selection,
                         const PDFContentNodeReference& reference, bool isLockedIncluded, std::vector<PDFInteger>* position)
    {
        ++getWorkCounter();
        const PDFContentNodeReference root = context->getEditedRoot();
        const PDFContentNodePointer node = container.getNode(reference.node);
        if (reference.container != container.getKey() || !node || reference.node == root.node || !PDFAppEditContentObjectsModel::getRowNodeOfChild(*node) ||
            node->getKind() == PDFContentNodeKind::Opaque)
        {
            return false;
        }
        if (!isLockedIncluded && !context->isNodeChangeable(reference))
        {
            return false;
        }

        // Inside of the edited root, and no selected ancestor; the position in the content on the way up
        bool isInsideRoot = false;
        PDFContentNodeId current = reference.node;
        for (int depth = 0; depth < MAXIMUM_DEPTH && current.isValid(); ++depth)
        {
            if (current == root.node)
            {
                isInsideRoot = true;
                break;
            }
            if (current != reference.node && selection.contains(PDFContentNodeReference{ reference.container, current }))
            {
                return false;
            }
            if (position)
            {
                position->push_back(container.getIndexInParent(current));
            }
            const PDFContentNodePointer parent = container.getParent(current);
            current = parent ? parent->getId() : PDFContentNodeId();
        }
        if (position)
        {
            std::reverse(position->begin(), position->end());
        }
        return isInsideRoot;
    }

    /// Some selected node is an object (isObject): the cheap question of isEnabled (R7-9: the scan stops at the first
    /// object, nothing is sorted)
    static bool hasObjects(const PDFAppEditContentContext* context, bool isLockedIncluded)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!selection || !container)
        {
            return false;
        }
        for (const PDFContentNodeReference& node : selection->getNodes())
        {
            if (isObject(context, *container, *selection, node, isLockedIncluded, nullptr))
            {
                return true;
            }
        }
        return false;
    }

    /// The selected objects in the order of the content; \p isLockedIncluded keeps locked objects (Lock, Hide)
    static std::vector<PDFContentNodeReference> getObjects(const PDFAppEditContentContext* context, bool isLockedIncluded)
    {
        std::vector<PDFContentNodeReference> result;
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!selection || !container || selection->isEmpty())
        {
            return result;
        }

        // The selection holds no node twice (PDFAppEditContentSelection::setNodes)
        std::vector<std::pair<std::vector<PDFInteger>, PDFContentNodeReference>> ordered;
        ordered.reserve(selection->getNodes().size());
        for (const PDFContentNodeReference& node : selection->getNodes())
        {
            std::vector<PDFInteger> position;
            if (isObject(context, *container, *selection, node, isLockedIncluded, &position))
            {
                ordered.emplace_back(std::move(position), node);
            }
        }

        std::sort(ordered.begin(), ordered.end());
        result.reserve(ordered.size());
        for (auto& item : ordered)
        {
            result.push_back(item.second);
        }
        return result;
    }

    /// The selected objects grouped by the parent of their places in the tree (getPlaceId): the places in the order
    /// of the content, each once (a set of the places: a selection of 100 000 objects of one parent stays O(n log n))
    static std::map<PDFContentNodeId, std::vector<PDFContentNodeId>> getPlacesByParent(const PDFAppEditContentContext* context)
    {
        std::map<PDFContentNodeId, std::vector<PDFContentNodeId>> result;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!container)
        {
            return result;
        }
        std::set<PDFContentNodeId, CountingLess> added;
        for (const PDFContentNodeReference& node : getObjects(context, false))
        {
            const PDFContentNodeId place = PDFAppEditContentObjectsModel::getPlaceId(*container, node.node);
            const PDFContentNodePointer parent = container->getParent(place);
            if (parent && added.insert(place).second)
            {
                result[parent->getId()].push_back(place);
            }
        }
        return result;
    }

    enum class Order
    {
        BringToFront,
        BringForward,
        SendBackward,
        SendToBack
    };

    /// One Reorder of the places of one parent
    struct OrderStep
    {
        PDFContentNodeId parent;
        std::vector<PDFContentNodeId> nodes;
        PDFInteger index = -1;
    };

    /// The child is an object, which an order step passes: not moved, not a state run
    static bool isOrderObject(const std::vector<PDFContentNodePointer>& children, const std::set<PDFContentNodeId>& moved, PDFInteger index)
    {
        const PDFContentNode& child = *children[size_t(index)];
        return !moved.count(child.getId()) && child.getKind() != PDFContentNodeKind::StateRun;
    }

    /// The Reorder commands of an order action, one per parent, which changes something. The index is the index of the
    /// child of the parent before the command, in front of which the nodes go (a moved child there is skipped:
    /// PDFContentPlaceCommand::getAnchor); a state run is no object to step over, the content, which must stay last
    /// (PDFContentContainer::getAppendIndex), neither.
    static std::vector<OrderStep> getOrderSteps(const PDFAppEditContentContext* context, Order order)
    {
        std::vector<OrderStep> steps;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!container)
        {
            return steps;
        }

        for (const auto& [parentId, places] : getPlacesByParent(context))
        {
            const PDFContentNodePointer parent = container->getNode(parentId);
            if (!parent)
            {
                continue;
            }
            const std::vector<PDFContentNodePointer>& children = parent->getChildren();
            const std::set<PDFContentNodeId> moved(places.cbegin(), places.cend());
            const PDFInteger childCount = PDFInteger(children.size());
            const PDFInteger appendIndex = qBound<PDFInteger>(0, container->getAppendIndex(parentId), childCount);
            PDFInteger first = childCount;
            PDFInteger last = -1;
            for (PDFInteger i = 0; i < childCount; ++i)
            {
                if (moved.count(children[size_t(i)]->getId()))
                {
                    first = qMin(first, i);
                    last = qMax(last, i);
                }
            }
            if (last < 0)
            {
                continue;
            }

            OrderStep step;
            step.parent = parentId;
            step.nodes = places;
            bool isChanged = false;
            switch (order)
            {
                case Order::BringToFront:
                {
                    // An object of another node between the first moved one and the end
                    for (PDFInteger i = first; i < appendIndex && !isChanged; ++i)
                    {
                        isChanged = isOrderObject(children, moved, i);
                    }
                    step.index = -1;
                    break;
                }
                case Order::SendToBack:
                {
                    for (PDFInteger i = 0; i <= last && !isChanged; ++i)
                    {
                        isChanged = isOrderObject(children, moved, i);
                    }
                    step.index = 0;
                    break;
                }
                case Order::BringForward:
                {
                    // Behind the next object after the last moved one
                    for (PDFInteger i = last + 1; i < appendIndex; ++i)
                    {
                        if (isOrderObject(children, moved, i))
                        {
                            step.index = i + 1;
                            isChanged = true;
                            break;
                        }
                    }
                    break;
                }
                case Order::SendBackward:
                {
                    // In front of the object before the first moved one
                    for (PDFInteger i = first - 1; i >= 0; --i)
                    {
                        if (isOrderObject(children, moved, i))
                        {
                            step.index = i;
                            isChanged = true;
                            break;
                        }
                    }
                    break;
                }
            }
            if (isChanged)
            {
                steps.push_back(std::move(step));
            }
        }
        return steps;
    }

    /// The places of the objects to group: two or more objects of one parent
    static std::vector<PDFContentNodeReference> getGroupNodes(const PDFAppEditContentContext* context)
    {
        std::vector<PDFContentNodeReference> result;
        const std::map<PDFContentNodeId, std::vector<PDFContentNodeId>> places = getPlacesByParent(context);
        if (places.size() == 1 && places.begin()->second.size() >= 2)
        {
            for (const PDFContentNodeId& place : places.begin()->second)
            {
                result.push_back(PDFContentNodeReference{ context->getContainerKey(), place });
            }
        }
        return result;
    }

    /// The selected groups (q ... Q) to ungroup
    static std::vector<PDFContentNodeReference> getGroups(const PDFAppEditContentContext* context)
    {
        std::vector<PDFContentNodeReference> result;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        for (const PDFContentNodeReference& node : getObjects(context, false))
        {
            const PDFContentNodePointer contentNode = container->getNode(node.node);
            if (contentNode && contentNode->getKind() == PDFContentNodeKind::Group)
            {
                result.push_back(node);
            }
        }
        return result;
    }

    /// The commands as one undo step: one command alone, more of them in a macro
    static void execute(PDFAppEditContentContext* context, const std::vector<PDFContentCommandPointer>& commands, const QString& text)
    {
        if (commands.empty())
        {
            return;
        }
        if (commands.size() == 1)
        {
            context->execute(commands.front());
            return;
        }

        // The context guards itself: a slot of a command may close the tool (QPointer)
        const QPointer<PDFAppEditContentContext> guard(context);
        context->beginMacro(text);
        for (const PDFContentCommandPointer& command : commands)
        {
            if (!guard || !guard->execute(command))
            {
                break;
            }
        }
        if (guard)
        {
            guard->endMacro();
        }
    }
};

/// The base of the entries of this file
class PDFAppEditContentMenuEntry : public PDFAppEditContentDescribedActionEntry
{
public:
    using PDFAppEditContentDescribedActionEntry::PDFAppEditContentDescribedActionEntry;
};

/// Delete: the one owner of "delete the selection" (pe1_skeleton_notes.md 11, R3-7); the key Delete of the tool
/// Select and of the tree, the row of the context menu and the command edit.delete of the application
class PDFAppEditContentDeleteEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentDeleteEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentDeleteEntry() :
        PDFAppEditContentMenuEntry({ .id = PDFAppEditContentActionIds::DELETE_SELECTION, .translate = &PDFAppEditContentDeleteEntry::tr,
                                     .title = QT_TR_NOOP("Delete"), .iconName = "trash",
                                     // edit-content-v2-objects-context-menu: Cut, Copy, Paste, Paste in Place (P23), Delete
                                     .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_CLIPBOARD, 500) },
                                     .applicationCommandIds = { PDFAppCommands::deleteSelection() } })
    {
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        // Asked at every refresh of the window (edit.delete): the scan stops at the first object (R7-9)
        return context && context->isEditingAllowed() && PDFAppEditContentMenusHelper::hasObjects(context, false);
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        std::vector<PDFContentNodeReference> nodes = PDFAppEditContentMenusHelper::getObjects(context, false);
        if (!nodes.empty())
        {
            context->execute(PDFContentCommandFactory::createDelete(std::move(nodes)));
        }
    }
};

/// Select All (edit.selectAll): every object of the edited root, which can be selected - not unknown content, not a
/// locked object, not a hidden one
class PDFAppEditContentSelectAllEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentSelectAllEntry)

public:
    PDFAppEditContentSelectAllEntry() :
        PDFAppEditContentMenuEntry({ .id = PDFAppEditContentActionIds::SELECT_ALL, .translate = &PDFAppEditContentSelectAllEntry::tr,
                                     .title = QT_TR_NOOP("Select All"), .iconName = "select-all",
                                     .applicationCommandIds = { PDFAppCommands::selectAll() } })
    {
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        // Cheap (asked at every refresh of the window): a root with children
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        const PDFContentNodePointer root = container ? container->getNode(context->getEditedRoot().node) : PDFContentNodePointer();
        return context && context->isEditingAllowed() && root && !root->getChildren().empty();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const PDFContentContainerPointer container = context->getContainer();
        const PDFContentNodePointer root = container ? container->getNode(context->getEditedRoot().node) : PDFContentNodePointer();
        const PDFContentEditSession* session = context->getSession();
        if (!root || !session || !context->getSelection())
        {
            return;
        }

        std::vector<PDFContentNodeReference> nodes;
        for (const PDFContentNodePointer& child : root->getChildren())
        {
            const PDFContentNode* rowNode = PDFAppEditContentObjectsModel::getRowNodeOfChild(*child);
            if (!rowNode || rowNode->getKind() == PDFContentNodeKind::Opaque)
            {
                continue;
            }
            const PDFContentNodeReference reference{ container->getKey(), rowNode->getId() };
            if (!session->isNodeLocked(reference) && !session->isNodeHidden(reference))
            {
                nodes.push_back(reference);
            }
        }
        context->getSelection()->setNodes(nodes);
    }
};

/// Bring to Front, Bring Forward, Send Backward, Send to Back (Reorder, the layer and the tag stay)
class PDFAppEditContentOrderEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentOrderEntry)

public:
    using Order = PDFAppEditContentMenusHelper::Order;

    PDFAppEditContentOrderEntry(Order order, PDFAppEditContentActionDescriptor descriptor) :
        PDFAppEditContentMenuEntry(std::move(descriptor)),
        m_order(order)
    {
    }

    /// The four entries in their order
    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        using D = PDFAppEditContentActionDescriptor;
        const PDFAppEditContentTranslateFunction translate = &PDFAppEditContentOrderEntry::tr;

        // zadani_gui.md 4.20: Ctrl+Shift+], Ctrl+], Ctrl+[, Ctrl+Shift+[
        // edit-content-v2-objects-context-menu has Bring to Front and Send to Back; the steps by one are keys and
        // buttons of the card Arrange
        registry->addAction(std::make_unique<PDFAppEditContentOrderEntry>(Order::BringToFront, D{
            .id = PDFAppEditContentActionIds::ORDER_BRING_TO_FRONT, .translate = translate, .title = QT_TR_NOOP("Bring to Front"),
            .iconName = "bring-front", .keys = { D::key(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketRight) },
            .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_ORDER, 100) } }));
        registry->addAction(std::make_unique<PDFAppEditContentOrderEntry>(Order::BringForward, D{
            .id = PDFAppEditContentActionIds::ORDER_BRING_FORWARD, .translate = translate, .title = QT_TR_NOOP("Bring Forward"),
            .iconName = "bring-forward", .keys = { D::key(Qt::CTRL | Qt::Key_BracketRight) } }));
        registry->addAction(std::make_unique<PDFAppEditContentOrderEntry>(Order::SendBackward, D{
            .id = PDFAppEditContentActionIds::ORDER_SEND_BACKWARD, .translate = translate, .title = QT_TR_NOOP("Send Backward"),
            .iconName = "send-backward", .keys = { D::key(Qt::CTRL | Qt::Key_BracketLeft) } }));
        registry->addAction(std::make_unique<PDFAppEditContentOrderEntry>(Order::SendToBack, D{
            .id = PDFAppEditContentActionIds::ORDER_SEND_TO_BACK, .translate = translate, .title = QT_TR_NOOP("Send to Back"),
            .iconName = "send-back", .keys = { D::key(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketLeft) },
            .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_ORDER, 400) } }));
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return context && context->isEditingAllowed() && !PDFAppEditContentMenusHelper::getOrderSteps(context, m_order).empty();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        std::vector<PDFContentCommandPointer> commands;
        for (const PDFAppEditContentMenusHelper::OrderStep& step : PDFAppEditContentMenusHelper::getOrderSteps(context, m_order))
        {
            std::vector<PDFContentNodeReference> nodes;
            for (const PDFContentNodeId& node : step.nodes)
            {
                nodes.push_back(PDFContentNodeReference{ context->getContainerKey(), node });
            }
            commands.push_back(PDFContentCommandFactory::createReorder(std::move(nodes), PDFContentNodeReference{ context->getContainerKey(), step.parent },
                                                                       step.index, PDFContentCommandFactory::ReorderMode::KeepLayerAndTag));
        }
        PDFAppEditContentMenusHelper::execute(context, commands, getTitle(context));
    }

private:
    Order m_order;
};

/// Group (q ... Q around two or more objects of one parent)
class PDFAppEditContentGroupEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGroupEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentGroupEntry() :
        PDFAppEditContentMenuEntry({ .id = PDFAppEditContentActionIds::GROUP, .translate = &PDFAppEditContentGroupEntry::tr,
                                     .title = QT_TR_NOOP("Group"), .iconName = "group",
                                     .keys = { D::key(Qt::CTRL | Qt::ALT | Qt::Key_G) },
                                     .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_GROUPING, 100) } })
    {
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return context && context->isEditingAllowed() && !PDFAppEditContentMenusHelper::getGroupNodes(context).empty();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        std::vector<PDFContentNodeReference> nodes = PDFAppEditContentMenusHelper::getGroupNodes(context);
        if (!nodes.empty())
        {
            context->execute(PDFContentCommandFactory::createGroup(std::move(nodes)));
        }
    }
};

/// Ungroup (the row is there, when a group is selected)
class PDFAppEditContentUngroupEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentUngroupEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentUngroupEntry() :
        PDFAppEditContentMenuEntry({ .id = PDFAppEditContentActionIds::UNGROUP, .translate = &PDFAppEditContentUngroupEntry::tr,
                                     .title = QT_TR_NOOP("Ungroup"), .iconName = "ungroup",
                                     .keys = { D::key(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_G) },
                                     .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_GROUPING, 200) } })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override
    {
        return !PDFAppEditContentMenusHelper::getGroups(context).empty();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        std::vector<PDFContentCommandPointer> commands;
        for (const PDFContentNodeReference& group : PDFAppEditContentMenusHelper::getGroups(context))
        {
            commands.push_back(PDFContentCommandFactory::createUngroup(group));
        }
        PDFAppEditContentMenusHelper::execute(context, commands, getTitle(context));
    }
};

/// Hide / Show and Lock / Unlock: the state of the editor, no command and no undo step (zadani_gui.md 4.18, 4.27)
class PDFAppEditContentStateEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentStateEntry)

public:
    PDFAppEditContentStateEntry(bool isLock, PDFAppEditContentActionDescriptor descriptor) :
        PDFAppEditContentMenuEntry(std::move(descriptor)),
        m_isLock(isLock)
    {
    }

    /// Hide, then Lock (the title is of the state: no title in the descriptors)
    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        using D = PDFAppEditContentActionDescriptor;

        // KE.23: Ctrl+Alt+L, Ctrl+Alt+H
        registry->addAction(std::make_unique<PDFAppEditContentStateEntry>(false, D{
            .id = PDFAppEditContentActionIds::HIDE, .iconName = "eye-off", .keys = { D::key(Qt::CTRL | Qt::ALT | Qt::Key_H) },
            .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_STATE, 100) } }));
        registry->addAction(std::make_unique<PDFAppEditContentStateEntry>(true, D{
            .id = PDFAppEditContentActionIds::LOCK, .iconName = "lock", .keys = { D::key(Qt::CTRL | Qt::ALT | Qt::Key_L) },
            .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_STATE, 200) } }));
    }

    virtual QString getTitle(const PDFAppEditContentContext* context) const override
    {
        const bool isOn = isAllOn(context);
        if (m_isLock)
        {
            return isOn ? tr("Unlock") : tr("Lock");
        }
        return isOn ? tr("Show") : tr("Hide");
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return context && context->isEditingAllowed() && PDFAppEditContentMenusHelper::hasObjects(context, true);
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        PDFContentEditSession* session = context->getSession();
        if (!session)
        {
            return;
        }

        // Every selected object gets the state, unless all have it already (then all lose it). The objects are read now,
        // locked ones included (Unlock reaches them; the state is no command, so getChangeableSelection is not the
        // source). R6-2: one batch call of the session for all of them - one editorStateChanged for the container,
        // whose slots may close the tool; the call is the last statement. Cost: getObjects O(n log n) (a walk up of at
        // most MAXIMUM_DEPTH levels per node, a sort), the session O(n log m).
        const bool isOn = !isAllOn(context);
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentMenusHelper::getObjects(context, true);
        if (m_isLock)
        {
            session->setNodesLocked(nodes, isOn);
        }
        else
        {
            // Stage E4: Show of an object hidden by its layer in the editor shows the layer (the eye of the tab Layers;
            // a layer deleted with its content stays hidden - it is no state of the editor)
            std::set<PDFObjectReference> layers;
            if (!isOn)
            {
                for (const PDFContentNodeReference& node : nodes)
                {
                    const PDFObjectReference layer = session->getHidingLayer(node);
                    if (layer.isValid() && session->isLayerHidden(layer))
                    {
                        layers.insert(layer);
                    }
                }
            }

            // Guarded: a slot of a signal of the session may close the tool
            const QPointer<PDFContentEditSession> guard(session);
            for (const PDFObjectReference& layer : layers)
            {
                if (guard)
                {
                    guard->setLayerHidden(layer, false);
                }
            }
            if (guard)
            {
                guard->setNodesHidden(nodes, isOn);
            }
        }
    }

private:
    /// Every object of the selection has the state (and there is one): a scan without an order, it stops at the first
    /// object without the state (the title is asked at every opening of a menu)
    bool isAllOn(const PDFAppEditContentContext* context) const
    {
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!session || !selection || !container)
        {
            return false;
        }
        bool hasObject = false;
        for (const PDFContentNodeReference& node : selection->getNodes())
        {
            if (!PDFAppEditContentMenusHelper::isObject(context, *container, *selection, node, true, nullptr))
            {
                continue;
            }
            if (!(m_isLock ? session->isNodeLocked(node) : session->isNodeHidden(node)))
            {
                return false;
            }
            hasObject = true;
        }
        return hasObject;
    }

    bool m_isLock;
};

/// Duplicate (Ctrl+Shift+D; Ctrl+D is Document properties of the application): copies of the selected objects right
/// after the last of them, moved by DUPLICATE_OFFSET to the right and down; the session asks the views to select the
/// copies
class PDFAppEditContentDuplicateEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentDuplicateEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentDuplicateEntry() :
        PDFAppEditContentMenuEntry({ .id = PDFAppEditContentActionIds::DUPLICATE, .translate = &PDFAppEditContentDuplicateEntry::tr,
                                     .title = QT_TR_NOOP("Duplicate"), .iconName = "copy",
                                     .keys = { D::key(Qt::CTRL | Qt::SHIFT | Qt::Key_D) } })
    {
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return context && context->isEditingAllowed() && PDFAppEditContentMenusHelper::hasObjects(context, false);
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const PDFContentContainerPointer container = context->getContainer();
        std::vector<PDFContentNodeReference> nodes = PDFAppEditContentMenusHelper::getObjects(context, false);
        if (!container || nodes.empty())
        {
            return;
        }

        // The parent of the places of all objects, when they have one, else the edited root; the copies right behind
        // the last place there
        PDFContentNodeId parentId;
        PDFInteger index = -1;
        bool isOneParent = true;
        for (const PDFContentNodeReference& node : nodes)
        {
            const PDFContentNodeId place = PDFAppEditContentObjectsModel::getPlaceId(*container, node.node);
            const PDFContentNodePointer parent = container->getParent(place);
            if (!parent || (parentId.isValid() && parent->getId() != parentId))
            {
                isOneParent = false;
                break;
            }
            parentId = parent->getId();
            index = qMax(index, container->getIndexInParent(place) + 1);
        }
        if (!isOneParent || !parentId.isValid())
        {
            parentId = context->getEditedRoot().node;
            index = -1;
        }

        const PDFReal offset = PDFAppEditContentMenusHelper::DUPLICATE_OFFSET;
        context->execute(PDFContentCommandFactory::createCopy(std::move(nodes), PDFContentNodeReference{ container->getKey(), parentId }, index,
                                                              QTransform::fromTranslate(offset, -offset)));
    }
};

/// A check row of the menu View (edit-content-v2-menus-view): an option of the display (zadani_gui.md 4.26), no work
class PDFAppEditContentViewEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentViewEntry)

public:
    /// \p optionName is the option of PDFAppEditContentOptions, which the row switches
    PDFAppEditContentViewEntry(const char* optionName, PDFAppEditContentActionDescriptor descriptor) :
        PDFAppEditContentMenuEntry(std::move(descriptor)),
        m_optionName(optionName)
    {
    }

    /// The three rows in their order
    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        using D = PDFAppEditContentActionDescriptor;
        const PDFAppEditContentTranslateFunction translate = &PDFAppEditContentViewEntry::tr;

        // The rows of SHOW in the order of the frame: Rulers 100, Grid 200, Guides 300 (P32), Clipping paths 400,
        // Invisible text 500, Annotations and fields 600, Reading order 700 (P52)
        registry->addAction(std::make_unique<PDFAppEditContentViewEntry>(PDFAppEditContentOptions::SHOW_CLIPPING_PATHS, D{
            .id = PDFAppEditContentActionIds::VIEW_CLIPPING_PATHS, .translate = translate, .title = QT_TR_NOOP("Clipping paths"),
            .description = QT_TR_NOOP("Blue dashed outlines"), .iconName = "clip-path",
            .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SHOW, 400) }, .isCheckable = true }));
        registry->addAction(std::make_unique<PDFAppEditContentViewEntry>(PDFAppEditContentOptions::SHOW_INVISIBLE_TEXT, D{
            .id = PDFAppEditContentActionIds::VIEW_INVISIBLE_TEXT, .translate = translate, .title = QT_TR_NOOP("Invisible text"),
            .description = QT_TR_NOOP("Text with rendering mode Invisible"), .iconName = "text-hidden",
            .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SHOW, 500) }, .isCheckable = true }));
        registry->addAction(std::make_unique<PDFAppEditContentViewEntry>(PDFAppEditContentOptions::SHOW_ANNOTATIONS, D{
            .id = PDFAppEditContentActionIds::VIEW_ANNOTATIONS, .translate = translate, .title = QT_TR_NOOP("Annotations and fields"),
            .description = QT_TR_NOOP("Dimmed underlay, cannot be edited here"), .iconName = "annotations-underlay",
            .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SHOW, 600) }, .isCheckable = true }));
    }

    /// A display option: also in Preview and during a run (it changes no content)
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context && context->getOptions(); }

    virtual bool isChecked(const PDFAppEditContentContext* context) const override
    {
        return context && context->getOptions() && context->getOptions()->getBool(getOptionName());
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        if (PDFAppEditContentOptions* options = context->getOptions())
        {
            const QString name = getOptionName();
            options->setValue(name, !options->getBool(name));
        }
    }

private:
    QString getOptionName() const { return QString::fromLatin1(m_optionName); }

    const char* m_optionName;
};

/// The rows of a panel of the toolbar filled by fillPanel: a child of the panel (it dies with it), it keeps the rows it
/// made (a refill retires them) and follows the state of the actions while the panel is open
class PDFAppEditContentMenusPanelBinding : public QObject
{
public:
    PDFAppEditContentMenusPanelBinding(PDFAppEditContentContext* context, PDFAppToolPanelPopup* panel, const QString& menuId) :
        QObject(panel),
        m_context(context),
        m_panel(panel),
        m_menuId(menuId)
    {
        setObjectName(QStringLiteral("editContentMenusBinding"));
        if (context)
        {
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAllowedChanged, this, &PDFAppEditContentMenusPanelBinding::updateRows);
            if (PDFAppEditContentOptions* options = context->getOptions())
            {
                PDFDeferredDeletion::connect(options, &PDFAppEditContentOptions::changed, this, &PDFAppEditContentMenusPanelBinding::onOptionChanged);
            }
        }
    }

    const QString& getMenuId() const { return m_menuId; }

    /// The rows of the menu of the registry
    void fill()
    {
        for (const QPointer<QWidget>& widget : m_widgets)
        {
            if (widget)
            {
                PDFDeferredDeletion::retire(widget.data());
            }
        }
        m_widgets.clear();
        m_rows.clear();

        const PDFAppEditContentRegistry* registry = m_context ? m_context->getRegistry() : nullptr;
        if (!registry || !m_panel)
        {
            return;
        }

        int lastGroup = 0;
        bool isFirst = true;
        for (const PDFAppEditContentActionEntry* entry : registry->getMenuActions(m_menuId))
        {
            const std::optional<PDFAppEditContentActionEntry::Placement> placement = PDFAppEditContentRegistry::findPlacement(entry->getPlacements(), m_menuId);
            if (!placement || !entry->isVisible(m_context) || !entry->getChoices(m_context).empty())
            {
                // A submenu has no row in a panel (no entry of stage E1 has one)
                continue;
            }

            if (isFirst || placement->group != lastGroup)
            {
                if (!isFirst)
                {
                    m_widgets.push_back(m_panel->addGroupDivider());
                }
                const QString caption = getCaption(placement->group);
                if (!caption.isEmpty())
                {
                    m_widgets.push_back(m_panel->addGroupCaption(caption));
                }
                lastGroup = placement->group;
                isFirst = false;
            }

            PDFTileRow* row = m_panel->addRow(entry->getTitle(m_context), PDFAppEditContentMenus::getDescription(entry, m_context), entry->getIconName(), PDFTileRow::Kind::MenuItem);
            row->setObjectName(QStringLiteral("editContentMenuRow-") + entry->getId());
            row->setProperty(PDFAppEditContentMenus::ACTION_PROPERTY, entry->getId());
            const QKeySequence key = PDFAppEditContentMenus::getShownKey(entry, m_context);
            row->setShortcutText(key.toString(QKeySequence::NativeText));
            if (entry->isCheckable())
            {
                row->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Toggle);
            }
            PDFDeferredDeletion::connect(row, &PDFTileRow::clicked, this, &PDFAppEditContentMenusPanelBinding::onRowClicked);
            m_widgets.push_back(row);
            m_rows.push_back(row);
        }
        updateRows();
    }

    /// The checks, the titles and the enabled state of the rows follow the actions
    void updateRows()
    {
        const PDFAppEditContentRegistry* registry = m_context ? m_context->getRegistry() : nullptr;
        if (!registry)
        {
            return;
        }
        for (const QPointer<PDFTileRow>& row : m_rows)
        {
            const PDFAppEditContentActionEntry* entry = row ? registry->findAction(row->property(PDFAppEditContentMenus::ACTION_PROPERTY).toString()) : nullptr;
            if (!entry)
            {
                continue;
            }
            row->setTitle(entry->getTitle(m_context));
            row->setEnabled(entry->isEnabled(m_context));
            if (entry->isCheckable())
            {
                row->setChecked(entry->isChecked(m_context));
            }
        }
    }

private:
    QString getCaption(int group) const
    {
        // -menus-view: SHOW, SNAP TO; the settings below a divider without a caption
        if (m_menuId == QLatin1String(PDFAppEditContentMenuIds::VIEW))
        {
            if (group == PDFAppEditContentMenuIds::GROUP_SHOW)
            {
                return PDFAppEditContentMenus::tr("SHOW");
            }
            if (group == PDFAppEditContentMenuIds::GROUP_SNAP)
            {
                return PDFAppEditContentMenus::tr("SNAP TO");
            }
        }
        return QString();
    }

    void onOptionChanged(const QString& name)
    {
        Q_UNUSED(name);
        updateRows();
    }

    void onRowClicked()
    {
        const PDFTileRow* row = qobject_cast<const PDFTileRow*>(sender());
        const PDFAppEditContentRegistry* registry = m_context ? m_context->getRegistry() : nullptr;
        const QString actionId = row ? row->property(PDFAppEditContentMenus::ACTION_PROPERTY).toString() : QString();
        const PDFAppEditContentActionEntry* entry = registry ? registry->findAction(actionId) : nullptr;
        if (!entry)
        {
            return;
        }

        // A check row stays open (its check follows the option), another row closes the panel; the action runs from
        // the event loop in both cases (triggerAction queues it) - the last call
        if (!entry->isCheckable() && m_panel)
        {
            m_panel->close();
        }
        if (m_context)
        {
            m_context->triggerAction(actionId);
        }
    }

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppToolPanelPopup> m_panel;
    QString m_menuId;
    std::vector<QPointer<QWidget>> m_widgets;
    std::vector<QPointer<PDFTileRow>> m_rows;
};

// ---------------------------------------------------------------- PDFAppEditContentMenus

PDFAppEditContentMenus::PDFAppEditContentMenus(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    if (context)
    {
        // The context menus of the canvas and of the tabs (P11, P12, P42, P52 ask, this object opens them)
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::contextMenuRequested, this, &PDFAppEditContentMenus::onContextMenuRequested);
    }
}

PDFAppEditContentMenus::~PDFAppEditContentMenus() = default;

QKeySequence PDFAppEditContentMenus::getShownKey(const PDFAppEditContentActionEntry* entry, const PDFAppEditContentContext* context)
{
    if (!entry)
    {
        return QKeySequence();
    }
    const std::vector<PDFAppEditContentActionEntry::Key> keys = entry->getKeys();
    if (!keys.empty())
    {
        return keys.front().sequence;
    }

    // An entry, which answers a command of the application, shows the key of the command as the user has it now (a
    // rebinding in Settings, read from the database at each opening of a menu; the view of the tool turns the same key
    // into the command, PDFAppEditContentView::loadCommandKeys); the default key without a stored one, none when the
    // user removed it. Keyboard Shortcuts of the menu View asks the window for its command (it answers none)
    const bool isShortcutsEntry = entry->getId() == QLatin1String(PDFAppEditContentActionIds::VIEW_KEYBOARD);
    const QStringList commandIds = isShortcutsEntry ? QStringList(PDFAppCommands::shortcuts()) : entry->getApplicationCommandIds();
    const PDFDocumentToolGUI* gui = context ? context->getGUI() : nullptr;
    const PDFAppContext* appContext = gui ? gui->getContext() : nullptr;
    const PDFAppCommandRegistry* commandRegistry = appContext ? appContext->getCommandRegistry() : nullptr;
    const PDFAppCommand* command = (commandRegistry && !commandIds.isEmpty()) ? commandRegistry->findCommand(commandIds.front()) : nullptr;
    if (command)
    {
        PDFAppCommandRegistry::UserShortcuts userShortcuts;
        if (appContext->getDatabase())
        {
            PDFDatabaseError error;
            userShortcuts = appContext->getShortcuts().getShortcuts(&error);
            if (error.isError())
            {
                userShortcuts.clear();
            }
        }
        return commandRegistry->getActiveShortcut(command->id, userShortcuts);
    }
    if (!commandIds.isEmpty() && commandIds.front() == PDFAppCommands::deleteSelection())
    {
        // Without the application (a test of the context alone): the key of the command
        return QKeySequence(QKeySequence::Delete);
    }
    return QKeySequence();
}

quint64 PDFAppEditContentMenus::getWorkCount()
{
    return PDFAppEditContentMenusHelper::getWorkCounter();
}

QString PDFAppEditContentMenus::getDescription(const PDFAppEditContentActionEntry* entry, const PDFAppEditContentContext* context)
{
    return entry ? entry->getDescription(context) : QString();
}

QMenu* PDFAppEditContentMenus::openMenu(const QString& menuId, const QPoint& globalPosition)
{
    // One menu at a time: the shown one is closed and retired (its slot may be on the stack)
    closeMenu();

    const PDFAppEditContentRegistry* registry = m_context ? m_context->getRegistry() : nullptr;
    if (!registry || PDFDeferredDeletion::isRetired(this))
    {
        return nullptr;
    }

    QWidget* dialogParent = m_context->getDialogParent();
    QMenu* menu = new QMenu(dialogParent ? dialogParent->window() : nullptr);
    menu->setObjectName(QStringLiteral("editContentMenu-") + menuId);

    // Parented to the window, the menu belongs to this object: the end of the tool retires it
    PDFDeferredDeletion::setOwner(menu, this);
    if (dialogParent)
    {
        menu->setLayoutDirection(dialogParent->layoutDirection());
    }

    int lastGroup = 0;
    bool isFirst = true;
    for (const PDFAppEditContentActionEntry* entry : registry->getMenuActions(menuId))
    {
        const std::optional<PDFAppEditContentActionEntry::Placement> placement = PDFAppEditContentRegistry::findPlacement(entry->getPlacements(), menuId);
        if (!placement || !entry->isVisible(m_context))
        {
            // Rows of a later stage and rows, which do not apply to the selection, are hidden (zadani_gui.md 4.16)
            continue;
        }
        if (!isFirst && placement->group != lastGroup)
        {
            menu->addSeparator();
        }
        lastGroup = placement->group;
        isFirst = false;

        const QString iconName = entry->getIconName();
        const QIcon icon = iconName.isEmpty() ? QIcon() : PDFThemeIcons::getIcon(iconName);
        const std::vector<PDFAppEditContentActionChoice> choices = entry->getChoices(m_context);
        if (!choices.empty())
        {
            QMenu* submenu = menu->addMenu(icon, entry->getTitle(m_context));
            submenu->setObjectName(QStringLiteral("editContentSubmenu-") + entry->getId());
            submenu->menuAction()->setObjectName(QStringLiteral("editContentMenuAction-") + entry->getId());
            submenu->menuAction()->setProperty(ACTION_PROPERTY, entry->getId());
            submenu->setEnabled(entry->isEnabled(m_context));
            for (const PDFAppEditContentActionChoice& choice : choices)
            {
                if (choice.isSeparatorBefore && !submenu->isEmpty())
                {
                    // Stage E5 (the skeleton): the groups of the menu Tag as (the types, Artifact, More Types...)
                    submenu->addSeparator();
                }

                QAction* action = submenu->addAction(choice.iconName.isEmpty() ? QIcon() : PDFThemeIcons::getIcon(choice.iconName), choice.title);
                action->setObjectName(QStringLiteral("editContentMenuChoice-%1-%2").arg(entry->getId(), choice.id));
                action->setProperty(ACTION_PROPERTY, entry->getId());
                action->setProperty(CHOICE_PROPERTY, choice.id);
                action->setCheckable(choice.isChecked);
                action->setChecked(choice.isChecked);
                action->setEnabled(choice.isEnabled);
            }
            continue;
        }

        QAction* action = menu->addAction(icon, entry->getTitle(m_context));
        action->setObjectName(QStringLiteral("editContentMenuAction-") + entry->getId());
        action->setProperty(ACTION_PROPERTY, entry->getId());
        action->setEnabled(entry->isEnabled(m_context));
        if (entry->isCheckable())
        {
            action->setCheckable(true);
            action->setChecked(entry->isChecked(m_context));
        }

        // The key is shown only: the shortcuts of the tool are actions of its key widget (P14)
        const QKeySequence key = getShownKey(entry, m_context);
        if (!key.isEmpty())
        {
            action->setShortcut(key);
            action->setShortcutContext(Qt::WidgetShortcut);
        }
    }

    if (menu->actions().isEmpty())
    {
        PDFDeferredDeletion::retire(menu);
        return nullptr;
    }

    // QMenu::triggered comes also for the rows of the submenus
    connect(menu, &QMenu::triggered, this, &PDFAppEditContentMenus::onMenuTriggered);
    PDFDeferredDeletion::installEventFilter(menu, this);
    m_menu = menu;
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(globalPosition);
    return menu;
}

void PDFAppEditContentMenus::fillPanel(PDFAppToolPanelPopup* panel, const QString& menuId)
{
    if (!panel)
    {
        return;
    }

    // One binding of the panel (a child of it); a second fill replaces its rows
    PDFAppEditContentMenusPanelBinding* binding = nullptr;
    for (QObject* child : panel->children())
    {
        PDFAppEditContentMenusPanelBinding* candidate = dynamic_cast<PDFAppEditContentMenusPanelBinding*>(child);
        if (candidate && candidate->getMenuId() == menuId && !PDFDeferredDeletion::isRetired(candidate))
        {
            binding = candidate;
            break;
        }
    }
    if (!binding)
    {
        binding = new PDFAppEditContentMenusPanelBinding(m_context, panel, menuId);
    }
    binding->fill();
}

/// Move to Layer (stage E4; edit-content-v2-objects-context-menu): a submenu of None and the layers of the document;
/// AssignLayer of the changeable selection (pdfcontentcommands_layers.h, contract 5). The row exists, when the layers
/// model is read; the layer of every selected object is checked.
class PDFAppEditContentMoveToLayerEntry : public PDFAppEditContentMenuEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentMoveToLayerEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    static constexpr const char* NONE_CHOICE = "none";

    /// The most layers of the submenu (the first ones of the model)
    static constexpr size_t MAXIMUM_LAYER_CHOICES = 100;

    PDFAppEditContentMoveToLayerEntry() :
        PDFAppEditContentMenuEntry({ .id = PDFAppEditContentActionIds::MOVE_TO_LAYER, .translate = &PDFAppEditContentMoveToLayerEntry::tr,
                                     .title = QT_TR_NOOP("Move to Layer"), .iconName = "layers",
                                     .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_ASSIGN, 100) } })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override
    {
        return context && context->getSession() && context->getSession()->getLayers();
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return context && context->isEditingAllowed() && !context->getChangeableSelection().empty();
    }

    virtual std::vector<PDFAppEditContentActionChoice> getChoices(const PDFAppEditContentContext* context) const override
    {
        std::vector<PDFAppEditContentActionChoice> choices;
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFContentLayersModelPointer model = session ? session->getLayers() : nullptr;
        if (!model)
        {
            return choices;
        }

        // The layers of the selected objects (a check at each of them)
        std::set<PDFObjectReference> layers;
        for (const PDFContentNodeReference& node : context->getChangeableSelection())
        {
            layers.insert(PDFContentLayers::getLayerOfNode(session, node.container, node.node).reference);
        }

        PDFAppEditContentActionChoice none;
        none.id = QLatin1String(NONE_CHOICE);
        none.title = tr("None");
        none.isChecked = layers.size() == 1 && !layers.begin()->isValid();
        choices.push_back(std::move(none));
        for (const PDFContentLayer& layer : model->getLayers())
        {
            if (choices.size() > MAXIMUM_LAYER_CHOICES)
            {
                // A document of very many layers (R20-18): the other layers are offered by the card Layer and tag
                break;
            }
            PDFAppEditContentActionChoice choice;
            choice.id = model->getLayerText(layer.reference);
            choice.title = PDFContentLayers::getDisplayName(layer);
            choice.isChecked = layers.size() == 1 && *layers.begin() == layer.reference;
            choices.push_back(std::move(choice));
        }
        return choices;
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
    }

    virtual void triggerChoice(PDFAppEditContentContext* context, const QString& choiceId) const override
    {
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFContentLayersModelPointer model = session ? session->getLayers() : nullptr;
        const std::optional<PDFObjectReference> layer = model ? model->parseLayerText(choiceId) : std::nullopt;
        std::vector<PDFContentNodeReference> nodes = context ? context->getChangeableSelection() : std::vector<PDFContentNodeReference>();
        if (layer && !nodes.empty())
        {
            // One undo step; a refusal is told by commandRefused. The last call.
            context->execute(PDFContentLayerCommands::createAssignLayer(std::move(nodes), *layer));
        }
    }
};

void PDFAppEditContentMenus::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addAction(std::make_unique<PDFAppEditContentDeleteEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentSelectAllEntry>());
    PDFAppEditContentOrderEntry::registerAll(registry);
    registry->addAction(std::make_unique<PDFAppEditContentGroupEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentUngroupEntry>());
    PDFAppEditContentStateEntry::registerAll(registry);
    registry->addAction(std::make_unique<PDFAppEditContentDuplicateEntry>());
    PDFAppEditContentViewEntry::registerAll(registry);
    registry->addAction(std::make_unique<PDFAppEditContentMoveToLayerEntry>());
}

void PDFAppEditContentMenus::retire()
{
    // The menu is owned by this object: the retire closes and retires it with this object
    m_menu = nullptr;
}

bool PDFAppEditContentMenus::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_menu && event->type() == QEvent::LanguageChange)
    {
        // A change of the language closes the menu (its rows have the texts of the old language); from the event loop,
        // the menu is inside of its own event
        QMetaObject::invokeMethod(this, &PDFAppEditContentMenus::closeMenu, Qt::QueuedConnection);
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppEditContentMenus::closeMenu()
{
    if (m_menu)
    {
        QMenu* menu = m_menu.data();
        m_menu = nullptr;
        menu->close();
        PDFDeferredDeletion::retire(menu);
    }
}

void PDFAppEditContentMenus::onContextMenuRequested(const QString& menuId, const QPoint& globalPosition)
{
    openMenu(menuId, globalPosition);
}

void PDFAppEditContentMenus::onMenuTriggered(QAction* action)
{
    // Only the request (Qt reads the menu after triggered; the action runs from the event loop)
    if (action && m_context)
    {
        m_context->triggerAction(action->property(ACTION_PROPERTY).toString(), action->property(CHOICE_PROPERTY).toString());
    }
}

}   // namespace pdf

#include "moc_pdfappeditcontentmenus.cpp"
