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

#include "pdfappeditcontenttools.h"

#include "pdfappeditcontentcards_groups.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentgrid.h"
#include "pdfappeditcontentpanels_layers.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentreadingorder.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools_shading.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfdocumenttoolgui.h"
#include "pdfthemecolors.h"
#include "pdfthememanager.h"

#include "pdfcontentcommands_groups.h"
#include "pdfcontentcommands_shapes.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentgroups.h"

#include <QApplication>
#include <QDataStream>
#include <QDrag>
#include <QMimeData>
#include <QPainterPath>
#include <QKeyEvent>
#include <QLineF>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QtGlobal>
#include <QtMath>

#include <cmath>
#include <memory>
#include <set>
#include <utility>

namespace pdf
{

// Stage E1, package P11: the base of the tools, the controller and the tool Select (zadani_gui.md 4.16). A tool
// changes the model only by one command (or one macro) at the end of a gesture; every call of the context, of the
// selection or of the session may close the tool (their slots run inside), so a tool checks isAlive after it.

// ---------------------------------------------------------------- PDFAppEditContentTool

PDFAppEditContentTool::PDFAppEditContentTool(PDFAppEditContentContext* context) :
    m_context(context),
    m_controller(context ? context->getToolController() : nullptr)
{

}

PDFAppEditContentContext* PDFAppEditContentTool::getContext() const
{
    return m_context;
}

PDFAppToolCommandState PDFAppEditContentTool::getApplicationCommandState(const QString& commandId) const
{
    // Real code of the skeleton: a tool takes no command of the application unless it says so
    Q_UNUSED(commandId);
    return PDFAppToolCommandState::NotHandled;
}

void PDFAppEditContentTool::handleApplicationCommand(const QString& commandId)
{
    Q_UNUSED(commandId);
}

bool PDFAppEditContentTool::hasOwnTabWalk() const
{
    return false;
}

std::vector<PDFAppToolKey> PDFAppEditContentTool::getPageKeys() const
{
    return std::vector<PDFAppToolKey>();
}

PDFAppEditContentTool::~PDFAppEditContentTool() = default;

// ---------------------------------------------------------------- snapping (stage E3, real code of the skeleton)

PDFAppEditContentSnapService::PDFAppEditContentSnapService(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppEditContentSnapService::~PDFAppEditContentSnapService() = default;

/// The service of snapping of a context, as the helpers of the tools ask it
class PDFAppEditContentToolSnapHelper
{
public:
    PDFAppEditContentToolSnapHelper() = delete;

    /// The service, nullptr = none registered (or the context is going)
    static PDFAppEditContentSnapService* getService(const PDFAppEditContentContext* context)
    {
        return context ? qobject_cast<PDFAppEditContentSnapService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::SNAPPING))) : nullptr;
    }

    /// Snapping answers the position unchanged: Alt is held (zadani_gui.md 4.16), or nothing may be edited
    static bool isSwitchedOff(const PDFAppEditContentContext* context, Qt::KeyboardModifiers modifiers)
    {
        return modifiers.testFlag(Qt::AltModifier) || !context || !context->isEditingAllowed();
    }
};

QPointF PDFAppEditContentTool::snapPoint(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers, const std::vector<PDFContentNodeReference>& excludedNodes)
{
    PDFAppEditContentSnapService* service = PDFAppEditContentToolSnapHelper::getService(m_context);
    if (!service)
    {
        return scenePoint;
    }

    if (PDFAppEditContentToolSnapHelper::isSwitchedOff(m_context, modifiers))
    {
        // The lines of the answer before Alt go with it
        service->endSnap();
        return scenePoint;
    }

    return service->snapPoint(scenePoint, excludedNodes);
}

QPointF PDFAppEditContentTool::snapRectangle(const QRectF& sceneRectangle, Qt::KeyboardModifiers modifiers, PDFContentSnapEdges movingEdges,
                                             const std::vector<PDFContentNodeReference>& excludedNodes)
{
    PDFAppEditContentSnapService* service = PDFAppEditContentToolSnapHelper::getService(m_context);
    if (!service)
    {
        return QPointF();
    }

    if (PDFAppEditContentToolSnapHelper::isSwitchedOff(m_context, modifiers))
    {
        service->endSnap();
        return QPointF();
    }

    return service->snapRectangle(sceneRectangle, movingEdges, excludedNodes);
}

void PDFAppEditContentTool::endSnap()
{
    if (PDFAppEditContentSnapService* service = PDFAppEditContentToolSnapHelper::getService(m_context))
    {
        service->endSnap();
    }
}

QString PDFAppEditContentTool::getSnapText() const
{
    const PDFAppEditContentSnapService* service = PDFAppEditContentToolSnapHelper::getService(m_context);
    return service ? service->getSnapText() : QString();
}

QString PDFAppEditContentTool::getEmbeddedSnapText() const
{
    const PDFAppEditContentSnapService* service = PDFAppEditContentToolSnapHelper::getService(m_context);
    return service ? service->getEmbeddedSnapText() : QString();
}

QString PDFAppEditContentTool::getSnappedPointText() const
{
    const PDFAppEditContentSnapService* service = PDFAppEditContentToolSnapHelper::getService(m_context);
    return service ? service->getSnappedPointText() : QString();
}

QString PDFAppEditContentSnapService::getEmbeddedSnapText() const
{
    return getSnapText();
}

QString PDFAppEditContentSnapService::getSnappedPointText() const
{
    return QString();
}

PDFAppEditContentToolSelectionInfo PDFAppEditContentTool::getSelectionInfo() const
{
    // Real code of the skeleton: a tool says nothing about the selection unless it overrides this
    return PDFAppEditContentToolSelectionInfo();
}

void PDFAppEditContentTool::activate(const PDFAppEditContentToolRequest& request)
{
    Q_UNUSED(request);
}

void PDFAppEditContentTool::deactivate()
{
}

void PDFAppEditContentTool::mousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(event);
    Q_UNUSED(scenePoint);
}

void PDFAppEditContentTool::mouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(event);
    Q_UNUSED(scenePoint);
}

void PDFAppEditContentTool::mouseRelease(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(event);
    Q_UNUSED(scenePoint);
}

void PDFAppEditContentTool::mouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(event);
    Q_UNUSED(scenePoint);
}

bool PDFAppEditContentTool::keyPress(QKeyEvent* event)
{
    Q_UNUSED(event);
    return false;
}

void PDFAppEditContentTool::modifiersChanged(Qt::KeyboardModifiers modifiers)
{
    Q_UNUSED(modifiers);
}

bool PDFAppEditContentTool::cancel()
{
    return false;
}

bool PDFAppEditContentTool::isDragActive() const
{
    return false;
}

QString PDFAppEditContentTool::getStatusText() const
{
    return QString();
}

QString PDFAppEditContentTool::getModeLabel() const
{
    return QString();
}

QString PDFAppEditContentTool::getModeIconName() const
{
    return QString();
}

void PDFAppEditContentTool::selectionChanged()
{
}

QCursor PDFAppEditContentTool::getCursor(const QPointF& scenePoint) const
{
    Q_UNUSED(scenePoint);
    return QCursor(Qt::ArrowCursor);
}

void PDFAppEditContentTool::paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const
{
    Q_UNUSED(painter);
    Q_UNUSED(paintContext);
}

QRectF PDFAppEditContentTool::getPreviewRectangle(qreal pixelSize) const
{
    Q_UNUSED(pixelSize);
    return QRectF();
}

void PDFAppEditContentTool::modelChanged(const PDFContentChange& change)
{
    Q_UNUSED(change);
}

void PDFAppEditContentTool::update()
{
    if (!isAlive())
    {
        return;
    }

    if (PDFAppEditContentScene* scene = m_context->getScene())
    {
        scene->updateToolPreview();
    }
    m_controller->requestStateUpdate();
}

bool PDFAppEditContentTool::isAlive() const
{
    // The controller owns the tool: it exists while the tool does; retired = the tool of the application is closing
    return m_controller && m_context && !PDFDeferredDeletion::isRetired(m_controller);
}

// ---------------------------------------------------------------- PDFAppEditContentToolController

PDFAppEditContentToolController::PDFAppEditContentToolController(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    // The tools are created by createTools, when the context is whole (the last step of its constructor). The
    // controller follows the context: Preview, a run, a new page return to Select.
    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAllowedChanged, this, &PDFAppEditContentToolController::onEditingAllowedChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentToolController::onPageChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentToolController::onSessionReplaced);
        if (PDFAppEditContentSelection* selection = context->getSelection())
        {
            // The selection is created before the controller (pdfappeditcontentcontext.cpp) and deleted after it
            PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentToolController::onSelectionChanged);
        }
        connectSession();
    }
}

void PDFAppEditContentToolController::onSelectionChanged()
{
    PDFAppEditContentTool* tool = getActiveTool();
    if (tool && !PDFDeferredDeletion::isRetired(this))
    {
        tool->selectionChanged();
    }
}

void PDFAppEditContentToolController::requestToolEnd(const PDFAppEditContentTool* tool)
{
    if (!tool || tool != getActiveTool() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_toolEndRequest = tool;
    m_toolEndTarget = m_activeRequest.target;
    if (!m_isToolEndQueued)
    {
        m_isToolEndQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentToolController::onQueuedToolEnd, Qt::QueuedConnection);
    }
}

void PDFAppEditContentToolController::onQueuedToolEnd()
{
    m_isToolEndQueued = false;
    const PDFAppEditContentTool* tool = std::exchange(m_toolEndRequest, nullptr);
    const PDFContentNodeReference target = std::exchange(m_toolEndTarget, PDFContentNodeReference());

    // Only the mode, which asked, while it is still the active one on the same target (the user may have switched
    // meanwhile); the slots of resetToSelect may close the tool
    if (PDFDeferredDeletion::isRetired(this) || !tool || tool != getActiveTool() || target != m_activeRequest.target)
    {
        return;
    }
    resetToSelect();
}

void PDFAppEditContentToolController::connectSession()
{
    // The session is created before the controller (the context creates it first) and replaced by reloadDocument, which
    // cuts every connection of the old one (R6-21: a gesture ends when its nodes change under it)
    if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
    {
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentToolController::onModelChanged, Qt::UniqueConnection);
    }
}

void PDFAppEditContentToolController::onSessionReplaced()
{
    connectSession();
}

void PDFAppEditContentToolController::onModelChanged(const PDFContentChange& change)
{
    // Only the active tool has a gesture; a retired controller tells nobody
    PDFAppEditContentTool* tool = getActiveTool();
    if (tool && !PDFDeferredDeletion::isRetired(this))
    {
        tool->modelChanged(change);
    }
}

void PDFAppEditContentToolController::createTools()
{
    // Every tool of the registry is created once and lives as long as the controller. No tool is active until the
    // editing becomes possible (onEditingAllowedChanged makes Select the active one then).
    PDFAppEditContentContext* context = m_context.data();
    if (m_isToolsCreated || !context || !context->getRegistry())
    {
        return;
    }

    m_isToolsCreated = true;
    for (const PDFAppEditContentToolEntry* entry : context->getRegistry()->getTools())
    {
        std::unique_ptr<PDFAppEditContentTool> tool = entry->createTool(context);
        if (tool)
        {
            tool->m_controller = this;
            m_tools[entry->getId()] = std::move(tool);
        }
    }
}

PDFAppEditContentToolController::~PDFAppEditContentToolController() = default;

PDFAppEditContentTool* PDFAppEditContentToolController::getActiveTool() const
{
    return m_activeToolId.isEmpty() ? nullptr : getTool(m_activeToolId);
}

const PDFAppEditContentToolEntry* PDFAppEditContentToolController::getActiveToolEntry() const
{
    if (m_activeToolId.isEmpty() || !m_context || !m_context->getRegistry())
    {
        return nullptr;
    }
    return m_context->getRegistry()->findTool(m_activeToolId);
}

PDFAppEditContentTool* PDFAppEditContentToolController::getTool(const QString& toolId) const
{
    const auto it = m_tools.find(toolId);
    return it != m_tools.cend() ? it->second.get() : nullptr;
}

bool PDFAppEditContentToolController::activateTool(const QString& toolId, const PDFAppEditContentToolRequest& request)
{
    PDFAppEditContentContext* context = m_context.data();
    PDFAppEditContentTool* tool = getTool(toolId);
    if (!context || PDFDeferredDeletion::isRetired(this) || !tool || !context->getRegistry()->findTool(toolId) || !context->isEditingAllowed())
    {
        return false;
    }

    // The values typed into the cards are committed first (their slots may close the tool)
    QPointer<PDFAppEditContentToolController> guard(this);
    context->commitPendingEdits();
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context || !m_context->isEditingAllowed())
    {
        return false;
    }

    if (PDFAppEditContentTool* oldTool = getActiveTool())
    {
        oldTool->deactivate();
    }
    m_activeToolId = toolId;
    m_activeRequest = request;
    tool->activate(request);
    if (PDFAppEditContentScene* scene = m_context->getScene())
    {
        scene->updateToolPreview();
    }

    Q_EMIT activeToolChanged(toolId);
    return true;
}

bool PDFAppEditContentToolController::activateEditorTool(const PDFContentNodeReference& node)
{
    const PDFAppEditContentContext* context = m_context.data();
    const PDFContentContainerPointer container = context && node.isValid() ? context->getSession()->getContainer(node.container) : PDFContentContainerPointer();
    const PDFContentNodePointer target = container ? container->getNode(node.node) : PDFContentNodePointer();
    const PDFAppEditContentToolEntry* entry = target ? context->getRegistry()->findEditorTool(*target, *container) : nullptr;
    if (!entry)
    {
        return false;
    }

    PDFAppEditContentToolRequest request;
    request.target = node;
    return activateTool(entry->getId(), request);
}

void PDFAppEditContentToolController::activateSelectTool()
{
    activateTool(QString::fromLatin1(PDFAppEditContentToolIds::SELECT));
}

void PDFAppEditContentToolController::setMultiple(bool isMultiple)
{
    if (m_isMultiple == isMultiple)
    {
        return;
    }

    m_isMultiple = isMultiple;
    Q_EMIT multipleChanged(isMultiple);
}

void PDFAppEditContentToolController::finishGesture()
{
    if (!m_isMultiple && m_activeToolId != QLatin1String(PDFAppEditContentToolIds::SELECT))
    {
        activateSelectTool();
    }
}

bool PDFAppEditContentToolController::cancel()
{
    PDFAppEditContentTool* tool = getActiveTool();
    if (!tool)
    {
        return false;
    }

    // KE.16: the drag, then the mode of the tool, then another tool returns to Select
    if (tool->cancel())
    {
        return true;
    }
    if (m_activeToolId != QLatin1String(PDFAppEditContentToolIds::SELECT) && getTool(QString::fromLatin1(PDFAppEditContentToolIds::SELECT)))
    {
        resetToSelect();
        return true;
    }
    return false;
}

void PDFAppEditContentToolController::mousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    PDFAppEditContentTool* tool = getActiveTool();
    if (tool && m_context && m_context->isEditingAllowed())
    {
        tool->mousePress(event, scenePoint);
    }
}

void PDFAppEditContentToolController::mouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    PDFAppEditContentTool* tool = getActiveTool();
    if (tool && m_context && m_context->isEditingAllowed())
    {
        tool->mouseMove(event, scenePoint);
    }
}

void PDFAppEditContentToolController::mouseRelease(QMouseEvent* event, const QPointF& scenePoint)
{
    PDFAppEditContentTool* tool = getActiveTool();
    if (tool && m_context && m_context->isEditingAllowed())
    {
        tool->mouseRelease(event, scenePoint);
    }
}

void PDFAppEditContentToolController::mouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint)
{
    PDFAppEditContentTool* tool = getActiveTool();
    if (tool && m_context && m_context->isEditingAllowed())
    {
        tool->mouseDoubleClick(event, scenePoint);
    }
}

bool PDFAppEditContentToolController::keyPress(QKeyEvent* event)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    const bool isEditingAllowed = context->isEditingAllowed();
    const PDFAppEditContentRegistry* registry = context->getRegistry();

    // The unmodified key of a tool entry (V, T, ...): only while the editing is allowed
    if (isEditingAllowed && modifiers == Qt::NoModifier && !event->isAutoRepeat())
    {
        const PDFAppEditContentToolEntry* entry = registry->findToolByKey(QKeySequence(event->key()));
        if (entry && entry->getPlace() != PDFAppEditContentToolEntry::Place::Mode)
        {
            activateTool(entry->getId());
            return true;
        }
    }

    // The canvas key of an action (P of Preview also during Preview: the action says whether it is enabled)
    if (!(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
    {
        const QKeySequence sequence(QKeyCombination(modifiers, Qt::Key(event->key())));
        if (const PDFAppEditContentActionEntry* action = registry->findActionByKey(sequence, PDFAppEditContentKeyScope::Canvas))
        {
            if (!event->isAutoRepeat())
            {
                context->triggerAction(action->getId());
            }
            return true;
        }
    }

    PDFAppEditContentTool* tool = getActiveTool();
    return isEditingAllowed && tool && tool->keyPress(event);
}

void PDFAppEditContentToolController::modifiersChanged(Qt::KeyboardModifiers modifiers)
{
    PDFAppEditContentTool* tool = getActiveTool();
    if (tool && m_context && m_context->isEditingAllowed())
    {
        tool->modifiersChanged(modifiers);
    }
}

QString PDFAppEditContentToolController::getStatusText() const
{
    const PDFAppEditContentTool* tool = getActiveTool();
    return tool ? tool->getStatusText() : QString();
}

QString PDFAppEditContentToolController::getModeLabel() const
{
    const PDFAppEditContentTool* tool = getActiveTool();
    return tool ? tool->getModeLabel() : QString();
}

QString PDFAppEditContentToolController::getModeIconName() const
{
    const PDFAppEditContentTool* tool = getActiveTool();
    return tool ? tool->getModeIconName() : QString();
}

QCursor PDFAppEditContentToolController::getCursor(const QPointF& scenePoint) const
{
    const PDFAppEditContentTool* tool = getActiveTool();
    if (!tool || !m_context || !m_context->isEditingAllowed())
    {
        return QCursor(Qt::ArrowCursor);
    }
    return tool->getCursor(scenePoint);
}

bool PDFAppEditContentToolController::isDragActive() const
{
    const PDFAppEditContentTool* tool = getActiveTool();
    return tool && tool->isDragActive();
}

void PDFAppEditContentToolController::requestStateUpdate()
{
    if (m_isStateUpdateQueued || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_isStateUpdateQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppEditContentToolController::onQueuedStateUpdate, Qt::QueuedConnection);
}

void PDFAppEditContentToolController::retire()
{
    // A gesture ends without a command; nothing is emitted
    m_isStateUpdateQueued = false;
    if (PDFAppEditContentTool* tool = getActiveTool())
    {
        tool->deactivate();
    }
}

void PDFAppEditContentToolController::onQueuedStateUpdate()
{
    m_isStateUpdateQueued = false;
    Q_EMIT stateChanged();
}

void PDFAppEditContentToolController::resetToSelect()
{
    const QString selectId = QString::fromLatin1(PDFAppEditContentToolIds::SELECT);
    PDFAppEditContentTool* select = getTool(selectId);
    if (!select || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // R10-11: a value typed into a card and not confirmed is committed first, as activateTool does - or discarded when the
    // editing has stopped (Preview, a run): the end of a mode never leaves it to be applied later to another target. The
    // slots of the cards may close the tool.
    if (PDFAppEditContentContext* context = m_context.data())
    {
        QPointer<PDFAppEditContentToolController> guard(this);
        if (context->isEditingAllowed())
        {
            context->commitPendingEdits();
        }
        else
        {
            context->discardPendingEdits();
        }
        if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
        {
            return;
        }
    }

    PDFAppEditContentTool* oldTool = getActiveTool();
    if (oldTool == select && m_activeRequest.target.isValid() == false)
    {
        // Select stays: only its gesture ends
        select->deactivate();
        select->activate(PDFAppEditContentToolRequest());
        return;
    }

    if (oldTool)
    {
        oldTool->deactivate();
    }
    m_activeToolId = selectId;
    m_activeRequest = PDFAppEditContentToolRequest();
    select->activate(m_activeRequest);
    if (m_context)
    {
        if (PDFAppEditContentScene* scene = m_context->getScene())
        {
            scene->updateToolPreview();
        }
    }
    Q_EMIT activeToolChanged(selectId);
}

void PDFAppEditContentToolController::onEditingAllowedChanged()
{
    // The editing stopped (Preview, a run, a read-only page): the active tool ends, Select is the one; the editing
    // started with no tool: Select (zadani_gui.md 4.16)
    const bool isEditingAllowed = m_context && m_context->isEditingAllowed();
    const bool isSelectActive = m_activeToolId == QLatin1String(PDFAppEditContentToolIds::SELECT);
    if (!isEditingAllowed)
    {
        if (PDFAppEditContentTool* tool = getActiveTool())
        {
            if (!isSelectActive)
            {
                resetToSelect();
            }
            else
            {
                tool->deactivate();
            }
        }
        return;
    }

    if (m_activeToolId.isEmpty())
    {
        resetToSelect();
    }
}

void PDFAppEditContentToolController::onPageChanged()
{
    // Another page: the gesture and the mode of the old page end
    if (getActiveTool())
    {
        resetToSelect();
    }
}

// ---------------------------------------------------------------- PDFAppEditContentSelectTool

/// Helpers of the tool Select (static functions only)
class PDFAppEditContentSelectToolHelper
{
public:
    PDFAppEditContentSelectToolHelper() = delete;

    using Handle = PDFAppEditContentSelectionItem::Handle;

    /// The tolerance of a hit: 6 px of the screen (zadani_gui.md 4.15)
    static constexpr qreal HIT_TOLERANCE = 6.0;

    /// The smallest size of a box after a resize, in pixels of the screen
    static constexpr qreal MINIMUM_SIZE = 1.0;

    /// A direction of the screen in the scene (\p screenVector in pixels), as a unit vector; the default without a view
    static QPointF getSceneDirection(const PDFAppEditContentView* view, const QPointF& screenVector, const QPointF& fallback)
    {
        if (!view || !view->transform().isInvertible())
        {
            return fallback;
        }
        const QTransform inverted = view->transform().inverted();
        const QPointF direction = inverted.map(screenVector) - inverted.map(QPointF(0.0, 0.0));
        const qreal length = std::hypot(direction.x(), direction.y());
        return length > 0.0 ? direction / length : fallback;
    }

    /// The node draws an image only: an Image, or a group (q cm /Im Do Q, as an image is placed) or a marked content,
    /// whose content is images and state only. Bounded by the size of the subtree (each node once).
    static bool isImage(const PDFContentNode& node)
    {
        bool hasImage = false;
        std::vector<const PDFContentNode*> stack{ &node };
        while (!stack.empty())
        {
            const PDFContentNode* current = stack.back();
            stack.pop_back();
            switch (current->getKind())
            {
                case PDFContentNodeKind::Image:
                    hasImage = true;
                    break;

                case PDFContentNodeKind::Group:
                case PDFContentNodeKind::MarkedContent:
                    for (const PDFContentNodePointer& child : current->getChildren())
                    {
                        stack.push_back(child.get());
                    }
                    break;

                case PDFContentNodeKind::StateRun:
                case PDFContentNodeKind::MarkedPoint:
                    break;

                default:
                    return false;
            }
        }
        return hasImage;
    }

    /// The cursor of a handle by its direction on the screen
    static Qt::CursorShape getHandleCursor(const PDFAppEditContentView* view, const QRectF& box, Handle handle)
    {
        if (handle == Handle::Rotation)
        {
            return Qt::CrossCursor;
        }

        const QPointF point = PDFAppEditContentSelectionItem::getHandlePoint(box, handle);
        QPointF vector = point - box.center();
        if (view)
        {
            vector = view->transform().map(point) - view->transform().map(box.center());
        }
        const qreal angle = std::fmod(std::atan2(vector.y(), vector.x()) * 180.0 / M_PI + 360.0, 180.0);
        if (angle < 22.5 || angle >= 157.5)
        {
            return Qt::SizeHorCursor;
        }
        if (angle < 67.5)
        {
            return Qt::SizeFDiagCursor;
        }
        if (angle < 112.5)
        {
            return Qt::SizeVerCursor;
        }
        return Qt::SizeBDiagCursor;
    }

    // ---- stage E3, P32: snapping and the guides ----

    /// The box of the nodes in the default space of the page (the box without the line width of
    /// PDFAppEditContentGeometryHelper, as the snap index measures the other objects); null for none
    static QRectF getNodesBox(const PDFAppEditContentContext* context, const std::vector<PDFContentNodeReference>& nodes)
    {
        QRectF result;
        for (const PDFContentNodeReference& node : nodes)
        {
            const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(context, node);
            if (!box.isNull())
            {
                result = result.isNull() ? box : result.united(box);
            }
        }
        return result;
    }

    /// The edges of the box, which the handle moves (the point of the handle against the fixed opposite handle: a handle
    /// dragged over the anchor moves the other edge of the normalized box)
    static PDFContentSnapEdges getResizeEdges(Handle handle, const QPointF& handlePoint, const QPointF& anchor)
    {
        PDFContentSnapEdges edges;
        if (handle != Handle::Top && handle != Handle::Bottom)
        {
            edges |= handlePoint.x() >= anchor.x() ? PDFContentSnapEdge::Right : PDFContentSnapEdge::Left;
        }
        if (handle != Handle::Left && handle != Handle::Right)
        {
            edges |= handlePoint.y() >= anchor.y() ? PDFContentSnapEdge::Top : PDFContentSnapEdge::Bottom;
        }
        return edges;
    }

    /// The pointer of a mouse event of the view lies over a strip of a ruler (the strips lie over the edges of the view,
    /// PDFAppEditContentView::setRulerMargins) or beyond the top or the leading edge of the view
    static bool isOverRuler(const PDFAppEditContentView* view, const QMouseEvent* event)
    {
        if (!view || !event)
        {
            return false;
        }

        const QPoint position = view->viewport()->mapTo(view, event->position().toPoint());
        const int top = view->getRulerTopMargin();
        const int leading = view->getRulerLeadingMargin();
        if (top > 0 && position.y() < top)
        {
            return true;
        }
        if (leading > 0)
        {
            return view->layoutDirection() == Qt::RightToLeft ? position.x() >= view->width() - leading : position.x() < leading;
        }
        return false;
    }

    /// The cursor over a guide: a vertical line on the screen is dragged sideways
    static Qt::CursorShape getGuideCursor(const PDFAppEditContentView* view, Qt::Orientation orientation)
    {
        QPointF direction = orientation == Qt::Vertical ? QPointF(0.0, 1.0) : QPointF(1.0, 0.0);
        if (view)
        {
            direction = view->transform().map(direction) - view->transform().map(QPointF(0.0, 0.0));
        }
        return std::abs(direction.y()) >= std::abs(direction.x()) ? Qt::SplitHCursor : Qt::SplitVCursor;
    }
};

PDFAppEditContentSelectTool::PDFAppEditContentSelectTool(PDFAppEditContentContext* context) :
    PDFAppEditContentTool(context),
    m_shading(std::make_unique<PDFAppEditContentShadingTool>(context))
{
    // The engine of the handles of a shading is a tool of the same controller, which is never registered nor active:
    // it is driven by this tool only (getShadingHandles)
}

PDFAppEditContentSelectTool::~PDFAppEditContentSelectTool() = default;

PDFAppEditContentScene* PDFAppEditContentSelectTool::getScene() const
{
    return getContext() ? getContext()->getScene() : nullptr;
}

PDFAppEditContentView* PDFAppEditContentSelectTool::getView() const
{
    return getContext() ? getContext()->getView() : nullptr;
}

PDFAppEditContentSelection* PDFAppEditContentSelectTool::getSelection() const
{
    return getContext() ? getContext()->getSelection() : nullptr;
}

qreal PDFAppEditContentSelectTool::getPixelSize() const
{
    const PDFAppEditContentScene* scene = getScene();
    return scene ? scene->getPixelSize() : 1.0;
}

void PDFAppEditContentSelectTool::deactivate()
{
    // A drag of the objects out of the canvas ends (its exec returns; the tool checks its controller afterwards)
    if (m_isNodesDragging)
    {
        m_isNodesDragging = false;
        QDrag::cancel();
    }
    abortGesture();
    m_shading->deactivate();
}

std::vector<PDFContentNodeReference> PDFAppEditContentSelectTool::getMovableSelection() const
{
    // R7-4: the one rule of the lock of the context (a locked ancestor locks its children too)
    const PDFAppEditContentContext* context = getContext();
    return context ? context->getChangeableSelection() : std::vector<PDFContentNodeReference>();
}

bool PDFAppEditContentSelectTool::isGestureTouched(const PDFContentChange& change) const
{
    // The nodes of the gesture (the node under the press of a gesture, which has not started yet, too)
    std::set<PDFContentNodeReference> gestureNodes(m_nodes.cbegin(), m_nodes.cend());
    if (m_pressNode.isValid())
    {
        gestureNodes.insert(m_pressNode);
    }
    const PDFAppEditContentContext* context = getContext();
    if (gestureNodes.empty() || !context)
    {
        return false;
    }

    std::set<PDFContentNodeReference> touched(change.changedNodes.cbegin(), change.changedNodes.cend());
    touched.insert(change.removedNodes.cbegin(), change.removedNodes.cend());

    // A node of the gesture or one of its ancestors changed (a moved group moves its children), or the node is gone. A
    // walk up is bounded by the depth of a tree of the core.
    const PDFContentEditSession* session = context->getSession();
    for (const PDFContentNodeReference& node : gestureNodes)
    {
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : PDFContentContainerPointer();
        if (!container || !container->getNode(node.node))
        {
            return true;
        }

        PDFContentNodeId current = node.node;
        for (int depth = 0; depth <= PDFContentContainer::MAXIMUM_DEPTH + 2 && current.isValid(); ++depth)
        {
            if (touched.count(PDFContentNodeReference{ node.container, current }))
            {
                return true;
            }
            const PDFContentNodePointer parent = container->getParent(current);
            current = parent ? parent->getId() : PDFContentNodeId();
        }
    }

    // A descendant of a node of the gesture changed or was added (its box is another one now)
    std::vector<PDFContentNodeReference> inside(change.changedNodes.cbegin(), change.changedNodes.cend());
    inside.insert(inside.end(), change.addedNodes.cbegin(), change.addedNodes.cend());
    for (const PDFContentNodeReference& node : inside)
    {
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : PDFContentContainerPointer();
        const PDFContentNodePointer target = container ? container->getNode(node.node) : PDFContentNodePointer();
        PDFContentNodeId current = target ? target->getParentId() : PDFContentNodeId();
        for (int depth = 0; depth <= PDFContentContainer::MAXIMUM_DEPTH + 2 && current.isValid(); ++depth)
        {
            if (gestureNodes.count(PDFContentNodeReference{ node.container, current }))
            {
                return true;
            }
            const PDFContentNodePointer parent = container->getParent(current);
            current = parent ? parent->getId() : PDFContentNodeId();
        }
    }
    return false;
}

void PDFAppEditContentSelectTool::modelChanged(const PDFContentChange& change)
{
    // Stage E5: the drag of a number of the reading order ends at every change of the model (contract 10 of
    // pdfappeditcontentreadingorder.h: the items are numbers of the model before the change)
    if (m_gesture == Gesture::ReadingOrderNumber || m_pendingGesture == Gesture::ReadingOrderNumber)
    {
        abortGesture();
    }

    // R6-21: a gesture, whose nodes changed under it (an undo by Ctrl+Z with the button held, a command of a key), ends
    // without a command: the release executes nothing, the scene drops the gesture transform
    switch (m_gesture)
    {
        case Gesture::Pending:
        case Gesture::Move:
        case Gesture::Resize:
        case Gesture::Rotate:
            if (isGestureTouched(change))
            {
                abortGesture();
            }
            break;

        case Gesture::None:
        case Gesture::RubberBand:
        case Gesture::Guide:
        case Gesture::ShadingHandle:
        case Gesture::ReadingOrderNumber:
            break;
    }

    // Stage E4: the handles of the shading follow the model (a drag of a handle ends, when its object changed under it)
    updateShadingHandles();
}

void PDFAppEditContentSelectTool::activate(const PDFAppEditContentToolRequest& request)
{
    PDFAppEditContentTool::activate(request);
    updateShadingHandles();
}

void PDFAppEditContentSelectTool::selectionChanged()
{
    updateShadingHandles();
}

void PDFAppEditContentSelectTool::updateShadingHandles()
{
    const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(getContext());
    if (target.hasHandles())
    {
        // The engine reads the target again (a new version of the shading; a drag over an old one ends)
        PDFAppEditContentToolRequest request;
        request.target = target.node;
        m_shading->activate(request);
    }
    else if (m_shading->getTarget().isValid() || m_shading->isDragActive())
    {
        m_shading->deactivate();
        update();
    }

    if (m_gesture == Gesture::ShadingHandle && !m_shading->isDragActive())
    {
        m_gesture = Gesture::None;
        update();
    }
}

QMimeData* PDFAppEditContentSelectTool::createNodesMimeData(const PDFAppEditContentContext* context, const std::vector<PDFContentNodeReference>& nodes)
{
    const PDFContentEditSession* session = context ? context->getSession() : nullptr;
    const PDFContentContainerPointer container = session && !nodes.empty() ? session->getContainer(nodes.front().container) : PDFContentContainerPointer();
    if (!container || nodes.size() > PDFContentCommand::MAXIMUM_NODES_OF_COMMAND)
    {
        return nullptr;
    }

    // The layout of the rows of the tab Objects: the key of the container, its version, the number and the identifiers
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    const PDFContentContainerKey& key = container->getKey();
    stream << qint32(key.kind) << qint64(key.pageIndex) << qint64(key.reference.objectNumber) << qint64(key.reference.generation) << quint64(container->getVersion())
           << quint32(nodes.size());
    for (const PDFContentNodeReference& node : nodes)
    {
        if (node.container != key)
        {
            return nullptr;
        }
        stream << quint64(node.node.value);
    }

    QMimeData* data = new QMimeData();
    data->setData(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE), bytes);
    return data;
}

bool PDFAppEditContentSelectTool::startNodesDrag()
{
    // The nodes, which cannot be dragged (too many, of two containers): no drag, the move goes on
    PDFAppEditContentView* view = getView();
    std::unique_ptr<QMimeData> data(view ? createNodesMimeData(getContext(), m_nodes) : nullptr);
    if (!data)
    {
        return false;
    }

    // The move ends without a command (the objects are back), the drag replaces it
    abortGesture();

    // The allowed nested event loop (CLAUDE.md: QDrag::exec): anything may be closed meanwhile - afterwards the tool
    // touches itself only while its controller (the owner of the tool) lives and is not retired; Qt deletes the drag
    // and its data
    QDrag* drag = new QDrag(view);
    drag->setMimeData(data.release());
    QPointer<PDFAppEditContentToolController> controller(getController());
    m_isNodesDragging = true;
    drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
    if (!controller || PDFDeferredDeletion::isRetired(controller.data()))
    {
        return true;
    }
    m_isNodesDragging = false;
    update();
    return true;
}

QTransform PDFAppEditContentSelectTool::getResizeTransform(const QRectF& box, int handleValue, const QPointF& point, bool isAspectKept)
{
    using Handle = PDFAppEditContentSelectionItem::Handle;

    const Handle handle = Handle(handleValue);
    const QPointF anchor = PDFAppEditContentSelectionItem::getHandlePoint(box, PDFAppEditContentSelectionItem::getOppositeHandle(handle));
    const QPointF start = PDFAppEditContentSelectionItem::getHandlePoint(box, handle);
    const bool isHorizontal = handle != Handle::Top && handle != Handle::Bottom;
    const bool isVertical = handle != Handle::Left && handle != Handle::Right;

    // The scale of each axis: the distance of the point from the anchor against the distance of the handle; an axis
    // without an extent stays
    const qreal startX = start.x() - anchor.x();
    const qreal startY = start.y() - anchor.y();
    qreal scaleX = isHorizontal && !qFuzzyIsNull(startX) ? (point.x() - anchor.x()) / startX : 1.0;
    qreal scaleY = isVertical && !qFuzzyIsNull(startY) ? (point.y() - anchor.y()) / startY : 1.0;
    if (isAspectKept)
    {
        // One scale: the larger one of a corner, the moved axis of an edge (the signs of each axis stay)
        qreal scale = 1.0;
        if (isHorizontal && isVertical)
        {
            scale = qMax(qAbs(scaleX), qAbs(scaleY));
            scaleX = std::copysign(scale, scaleX);
            scaleY = std::copysign(scale, scaleY);
        }
        else
        {
            scale = isHorizontal ? qAbs(scaleX) : qAbs(scaleY);
            scaleX = isHorizontal ? scaleX : scale;
            scaleY = isVertical ? scaleY : scale;
        }
    }
    if (!std::isfinite(scaleX) || !std::isfinite(scaleY))
    {
        return QTransform();
    }

    // Around the anchor: to the origin, the scale, back
    return QTransform::fromTranslate(-anchor.x(), -anchor.y()) * QTransform::fromScale(scaleX, scaleY) * QTransform::fromTranslate(anchor.x(), anchor.y());
}

QTransform PDFAppEditContentSelectTool::getRotationTransform(const QPointF& center, const QPointF& start, const QPointF& point, bool isSnapped)
{
    const qreal startAngle = std::atan2(start.y() - center.y(), start.x() - center.x());
    const qreal angle = std::atan2(point.y() - center.y(), point.x() - center.x());
    qreal degrees = qRadiansToDegrees(angle - startAngle);
    if (isSnapped)
    {
        degrees = std::round(degrees / 15.0) * 15.0;
    }

    QTransform rotation;
    rotation.rotate(degrees);
    return QTransform::fromTranslate(-center.x(), -center.y()) * rotation * QTransform::fromTranslate(center.x(), center.y());
}

void PDFAppEditContentSelectTool::mousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    using Helper = PDFAppEditContentSelectToolHelper;
    using Handle = PDFAppEditContentSelectionItem::Handle;

    PDFAppEditContentContext* context = getContext();
    PDFAppEditContentScene* scene = getScene();
    PDFAppEditContentSelection* selection = getSelection();
    if (!context || !scene || !selection)
    {
        return;
    }

    abortGesture();
    m_pressPoint = scenePoint;
    m_currentPoint = scenePoint;
    m_modifiers = event->modifiers();
    m_isToggleDeferred = false;
    m_pressNode = PDFContentNodeReference();
    m_pendingGesture = Gesture::None;
    const qreal pixelSize = getPixelSize();
    const std::vector<PDFContentNodeReference> nodes = scene->getNodesAt(scenePoint, Helper::HIT_TOLERANCE * pixelSize, true);

    // The right button: an object, which is not selected, becomes the selection (the context menu follows from the view)
    if (event->button() == Qt::RightButton)
    {
        for (const PDFContentNodeReference& node : nodes)
        {
            if (!scene->getLockingNode(node).isValid())
            {
                if (!selection->contains(node))
                {
                    selection->setNode(node);
                }
                break;
            }
        }
        return;
    }
    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    // A handle of the selection: a resize or a rotation, behind the distance of a drag of the system (R6-10: a click on
    // a handle with a jitter of the hand changes nothing). Stage E4 (decision 8 of the last fixes): the handles of the
    // frame win over the handles of a shading (those are displaced away from them) and over the object.
    const Handle handle = scene->getSelectionItem()->getHandleAt(scenePoint, pixelSize);
    if (handle != Handle::None)
    {
        m_nodes = getMovableSelection();
        if (!m_nodes.empty())
        {
            m_gesture = Gesture::Pending;
            m_pendingGesture = handle == Handle::Rotation ? Gesture::Rotate : Gesture::Resize;
            m_handle = int(handle);
            m_startBox = scene->getSelectionItem()->getHandleBox();
            m_isAspectDefault = true;
            const PDFContentContainerPointer container = context->getContainer();
            for (const PDFContentNodeReference& node : m_nodes)
            {
                const PDFContentNodePointer target = container && node.container == container->getKey() ? container->getNode(node.node) : PDFContentNodePointer();
                m_isAspectDefault = m_isAspectDefault && target && PDFAppEditContentSelectToolHelper::isImage(*target);
            }
            m_transform = QTransform();
            update();
            return;
        }
    }

    // Stage E4: a handle of the shading of the selection lies over the object - the press drags it (the engine of the
    // handles: one EditShading at the release)
    if (m_shading->getTarget().hasHandles() && m_shading->getHandleAt(scenePoint))
    {
        m_shading->mousePress(event, scenePoint);
        m_gesture = m_shading->isDragActive() ? Gesture::ShadingHandle : Gesture::None;
        update();
        return;
    }

    // Stage E3, P32: a guide under the point is dragged (the guides lie over the content; zadani_gui.md 4.15: a drop on a
    // ruler removes it). A click on it without a drag changes nothing: the drag starts behind the drag distance (R6-10)
    // and moves the guide by the way of the pointer from the press, so the grab offset stays.
    if (const PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(context))
    {
        if (const std::optional<std::pair<Qt::Orientation, int>> guide = snapping->findGuide(scenePoint, Helper::HIT_TOLERANCE * pixelSize))
        {
            const std::vector<PDFReal> guides = snapping->getGuides(guide->first);
            m_gesture = Gesture::Pending;
            m_pendingGesture = Gesture::Guide;
            m_guideOrientation = guide->first;
            m_guideIndex = guide->second;
            m_guideStart = guides[size_t(guide->second)];
            m_guidePage = context->getPageIndex();
            m_isGuideOverRuler = false;
            update();
            return;
        }
    }

    // Stage E5: a badge of the reading order (contract 10 of pdfappeditcontentreadingorder.h; asked before the objects,
    // only while the numbers are shown and the editing is allowed): a click selects its tag, a drag onto another badge
    // moves the tag - both behind the drag distance at the release (the service keeps the item, the tool its gesture)
    if (PDFAppEditContentReadingOrderService* order = context->isEditingAllowed() ? PDFAppEditContentReadingOrderService::find(context) : nullptr)
    {
        const int index = order->getItemAt(event->position());
        if (index >= 0)
        {
            order->pressNumber(size_t(index));
            m_gesture = Gesture::Pending;
            m_pendingGesture = Gesture::ReadingOrderNumber;
            update();
            return;
        }
    }

    // The objects under the point from the top (the leaves at any depth, owner 2026-11-28): the first one, which is not
    // locked (a click goes through a locked object, whose frame and card are shown, -locked-click; an object inside of
    // a locked group shows that group); Alt walks down through them
    const bool isAlt = m_modifiers.testFlag(Qt::AltModifier);
    PDFContentNodeReference lockedNode;
    std::vector<PDFContentNodeReference> unlocked;
    for (const PDFContentNodeReference& node : nodes)
    {
        const PDFContentNodeReference lockingNode = scene->getLockingNode(node);
        if (lockingNode.isValid())
        {
            if (!lockedNode.isValid() && unlocked.empty())
            {
                lockedNode = lockingNode;
            }
        }
        else
        {
            unlocked.push_back(node);
        }
    }

    PDFContentNodeReference target;
    if (isAlt && !unlocked.empty())
    {
        m_cycleIndex = unlocked == m_cycleNodes ? (m_cycleIndex + 1) % unlocked.size() : 0;
        m_cycleNodes = unlocked;
        target = unlocked[m_cycleIndex];
    }
    else if (!unlocked.empty())
    {
        m_cycleNodes.clear();
        target = unlocked.front();
    }
    m_pressNode = target;

    // The selection changes (its slots may close the tool)
    const bool isAdding = m_modifiers.testFlag(Qt::ShiftModifier) || m_modifiers.testFlag(Qt::ControlModifier);
    if (!target.isValid())
    {
        if (!isAdding)
        {
            selection->clear();
        }
    }
    else if (m_modifiers.testFlag(Qt::ControlModifier) && selection->contains(target))
    {
        // Ctrl + click on a selected object removes it at the release, unless it is dragged (a copy)
        m_isToggleDeferred = true;
    }
    else if (isAdding)
    {
        selection->addNode(target);
    }
    else if (selection->contains(target))
    {
        selection->setKeyNode(target);
    }
    else
    {
        selection->setNode(target);
    }
    if (!isAlive())
    {
        return;
    }

    if (lockedNode.isValid())
    {
        // The frame with the name of the locked object and its card, until the selection changes
        QPointer<PDFAppEditContentContext> guard(context);
        context->setLockedClickNode(lockedNode);
        if (guard && isAlive())
        {
            context->setCardRequested(QString::fromLatin1(PDFAppEditContentCardIds::LOCKED_OBJECT), true);
        }
        if (!isAlive())
        {
            return;
        }
    }

    m_gesture = target.isValid() ? Gesture::Pending : Gesture::RubberBand;
    m_pendingGesture = target.isValid() ? Gesture::Move : Gesture::None;
    m_nodes = getMovableSelection();
    update();
}

void PDFAppEditContentSelectTool::mouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    m_currentPoint = scenePoint;
    m_modifiers = event->modifiers();
    if (m_gesture == Gesture::None)
    {
        return;
    }

    if (m_gesture == Gesture::Guide)
    {
        updateGuideGesture(event);
        return;
    }

    if (m_gesture == Gesture::ShadingHandle)
    {
        // The engine follows the pointer from the model of the press (it asks for the repaint itself)
        m_shading->mouseMove(event, scenePoint);
        return;
    }

    if (m_gesture == Gesture::ReadingOrderNumber || (m_gesture == Gesture::Pending && m_pendingGesture == Gesture::ReadingOrderNumber))
    {
        // Stage E5: the dragged badge follows the pointer behind the drag distance; the service marks the badge under it
        // as the target. A press, which the service has forgotten meanwhile (its items were computed again), ends.
        PDFAppEditContentReadingOrderService* order = PDFAppEditContentReadingOrderService::find(getContext());
        if (!order || order->getPressedIndex() < 0)
        {
            abortGesture();
            return;
        }
        if (m_gesture == Gesture::Pending)
        {
            const qreal distance = QLineF(m_pressPoint, scenePoint).length() / getPixelSize();
            if (distance < QApplication::startDragDistance())
            {
                return;
            }
            m_gesture = Gesture::ReadingOrderNumber;
        }
        order->moveDrag(event->position());
        if (isAlive())
        {
            update();
        }
        return;
    }

    // Stage E4 (decision 7 of the last fixes): the moved selection over the list of the tab Layers becomes a drag of its
    // objects; the move ends without a command. Elsewhere, beyond the edge of the view too, the move goes on (the view
    // keeps the mouse); a copy by Ctrl and nodes, which cannot be dragged, stay a move. The last call: the drag runs its
    // own event loop. Stage E5 (the skeleton): the same over a place a tab entry names (PDFAppEditContentTabEntry::
    // isNodesDropTargetAt - the tag rows of the tab Structure).
    if (m_gesture == Gesture::Move && !m_modifiers.testFlag(Qt::ControlModifier) &&
        (PDFAppEditContentLayersTab::isTreeAt(getContext(), event->globalPosition().toPoint()) ||
         getContext()->isNodesDropTargetAt(event->globalPosition().toPoint())) && startNodesDrag())
    {
        return;
    }

    if (m_gesture == Gesture::Pending)
    {
        // A move, a resize or a rotation starts behind the distance of a drag of the system; the gesture then follows
        // the pointer from the point of the press (no jump)
        const qreal distance = QLineF(m_pressPoint, scenePoint).length() / getPixelSize();
        if (distance < QApplication::startDragDistance())
        {
            return;
        }
        if (m_pendingGesture == Gesture::Guide)
        {
            m_gesture = Gesture::Guide;
            updateGuideGesture(event);
            return;
        }
        m_nodes = getMovableSelection();
        if (m_nodes.empty() || m_pendingGesture == Gesture::None)
        {
            m_gesture = Gesture::None;
            return;
        }
        m_gesture = m_pendingGesture;
        m_isToggleDeferred = false;

        // Stage E3, P32: the box of the moved nodes snaps (measured once, at the start of the move)
        m_moveBox = m_gesture == Gesture::Move ? PDFAppEditContentSelectToolHelper::getNodesBox(getContext(), m_nodes) : QRectF();
    }

    updateGesture();
}

void PDFAppEditContentSelectTool::updateGuideGesture(QMouseEvent* event)
{
    // The guide follows the pointer across its direction; over a ruler the release removes it (no command: the guides
    // belong to the session, zadani_gui.md 4.26)
    PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(getContext());
    if (!snapping || m_guideIndex < 0)
    {
        return;
    }

    // By the way of the pointer since the press (the guide does not jump to the pointer), on the page of the press
    m_isGuideOverRuler = PDFAppEditContentSelectToolHelper::isOverRuler(getView(), event);
    const QPointF delta = m_currentPoint - m_pressPoint;
    const qreal position = m_guideStart + (m_guideOrientation == Qt::Vertical ? delta.x() : delta.y());
    snapping->moveGuide(m_guidePage, m_guideOrientation, m_guideIndex, position);
    if (isAlive())
    {
        update();
    }
}

void PDFAppEditContentSelectTool::updateGesture()
{
    PDFAppEditContentScene* scene = getScene();
    if (!scene)
    {
        return;
    }

    const bool isShift = m_modifiers.testFlag(Qt::ShiftModifier);
    switch (m_gesture)
    {
        case Gesture::Move:
        {
            // Shift: only along the axis of the larger move
            QPointF delta = m_currentPoint - m_pressPoint;
            PDFContentSnapEdges edges = PDFContentSnapEdge::All;
            if (isShift)
            {
                if (qAbs(delta.x()) >= qAbs(delta.y()))
                {
                    delta.setY(0.0);
                    edges = PDFContentSnapEdge::Left | PDFContentSnapEdge::HorizontalCenter | PDFContentSnapEdge::Right;
                }
                else
                {
                    delta.setX(0.0);
                    edges = PDFContentSnapEdge::Bottom | PDFContentSnapEdge::VerticalCenter | PDFContentSnapEdge::Top;
                }
            }

            // Stage E3, P32: the moved box snaps (zadani_gui.md 4.16; Alt switches it off - the helper of the base); the
            // moved nodes do not attract themselves. Shift keeps the axis: only the lines of that axis snap.
            if (!m_moveBox.isNull())
            {
                delta += snapRectangle(m_moveBox.translated(delta), m_modifiers, edges, m_nodes);
            }
            m_transform = QTransform::fromTranslate(delta.x(), delta.y());
            break;
        }

        case Gesture::Resize:
        {
            // An image keeps its proportions (Shift frees them), the other objects the reverse (zadani_gui.md 4.16)
            // The handle moves by the move of the pointer (R6-10: the grab point keeps its distance from the edge)
            const bool isAspectKept = m_isAspectDefault != isShift;
            using Handle = PDFAppEditContentSelectionItem::Handle;
            QPointF handlePoint = PDFAppEditContentSelectionItem::getHandlePoint(m_startBox, Handle(m_handle)) + (m_currentPoint - m_pressPoint);

            // Stage E3, P32: the edges the handle moves snap; the handle moves by the offset of the snap
            const QPointF anchor = PDFAppEditContentSelectionItem::getHandlePoint(m_startBox, PDFAppEditContentSelectionItem::getOppositeHandle(Handle(m_handle)));
            const PDFContentSnapEdges edges = PDFAppEditContentSelectToolHelper::getResizeEdges(Handle(m_handle), handlePoint, anchor);
            if (edges)
            {
                const QRectF box = getResizeTransform(m_startBox, m_handle, handlePoint, isAspectKept).mapRect(m_startBox);
                handlePoint += snapRectangle(box, m_modifiers, edges, m_nodes);
            }
            m_transform = getResizeTransform(m_startBox, m_handle, handlePoint, isAspectKept);

            // Not smaller than a pixel: the scale is not degenerate
            const QRectF result = m_transform.mapRect(m_startBox);
            const qreal minimum = PDFAppEditContentSelectToolHelper::MINIMUM_SIZE * getPixelSize();
            const bool isFlat = (m_startBox.width() > 0.0 && result.width() < minimum) || (m_startBox.height() > 0.0 && result.height() < minimum);
            if (isFlat || !m_transform.isInvertible())
            {
                m_transform = QTransform();
            }
            break;
        }

        case Gesture::Rotate:
            // Around the center of the box at the press; the angle from the point of the press (on the rotation
            // handle, which itself moves with the frame)
            m_transform = getRotationTransform(m_startBox.center(), m_pressPoint, m_currentPoint, isShift);
            break;

        case Gesture::RubberBand:
            update();
            return;

        case Gesture::None:
        case Gesture::Pending:
        case Gesture::Guide:
        case Gesture::ShadingHandle:
        case Gesture::ReadingOrderNumber:
            return;
    }

    // The items follow the gesture (a complex page: only the frames)
    scene->setGestureTransform(m_nodes, m_transform);
    update();
}

void PDFAppEditContentSelectTool::mouseRelease(QMouseEvent* event, const QPointF& scenePoint)
{
    m_currentPoint = scenePoint;
    m_modifiers = event->modifiers();
    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    switch (m_gesture)
    {
        case Gesture::ShadingHandle:
            // Stage E4: one EditShading of the engine at the release; its slots may close the tool (the last call)
            m_gesture = Gesture::None;
            m_shading->mouseRelease(event, scenePoint);
            return;

        case Gesture::ReadingOrderNumber:
        {
            // Stage E5: over another badge ONE MoveTag from the event loop, elsewhere nothing; the last call (the service
            // emits)
            m_gesture = Gesture::None;
            m_pendingGesture = Gesture::None;
            update();
            if (PDFAppEditContentReadingOrderService* order = PDFAppEditContentReadingOrderService::find(getContext()))
            {
                order->finishDrag();
            }
            return;
        }

        case Gesture::Pending:
        {
            if (m_pendingGesture == Gesture::ReadingOrderNumber)
            {
                // Stage E5: a click on a badge without a move selects its tag (the card Tag stands instead of the card of
                // the reading order); the last call - the slots of the structure selection may close the tool
                m_gesture = Gesture::None;
                m_pendingGesture = Gesture::None;
                update();
                if (PDFAppEditContentReadingOrderService* order = PDFAppEditContentReadingOrderService::find(getContext()))
                {
                    order->clickNumber();
                }
                return;
            }

            // A click without a drag: Ctrl + click on a selected object removes it
            const bool isToggle = m_isToggleDeferred;
            const PDFContentNodeReference node = m_pressNode;
            m_gesture = Gesture::None;
            m_pendingGesture = Gesture::None;
            m_guideIndex = -1;
            if (isToggle && getSelection())
            {
                getSelection()->removeNode(node);
            }
            break;
        }

        case Gesture::RubberBand:
        {
            // The objects inside of the rectangle (Shift / Ctrl add them)
            m_gesture = Gesture::None;
            PDFAppEditContentScene* scene = getScene();
            PDFAppEditContentSelection* selection = getSelection();
            if (scene && selection)
            {
                const qreal minimum = PDFAppEditContentSelectToolHelper::MINIMUM_SIZE * getPixelSize();
                const QRectF rectangle = QRectF(m_pressPoint, m_currentPoint).normalized();
                if (rectangle.width() > minimum || rectangle.height() > minimum)
                {
                    std::vector<PDFContentNodeReference> nodes = scene->getNodesIn(rectangle);
                    if (m_modifiers.testFlag(Qt::ShiftModifier) || m_modifiers.testFlag(Qt::ControlModifier))
                    {
                        std::vector<PDFContentNodeReference> united = selection->getNodes();
                        united.insert(united.end(), nodes.begin(), nodes.end());
                        nodes = std::move(united);
                    }
                    selection->setNodes(nodes);
                }
            }
            break;
        }

        case Gesture::Move:
        case Gesture::Resize:
        case Gesture::Rotate:
            finishGesture();
            return;

        case Gesture::Guide:
        {
            // Stage E3, P32: the guide stays where it was dropped; dropped on a ruler, it is removed
            updateGuideGesture(event);
            const bool isRemoved = m_isGuideOverRuler;
            const Qt::Orientation orientation = m_guideOrientation;
            const int index = m_guideIndex;
            m_gesture = Gesture::None;
            m_guideIndex = -1;
            m_isGuideOverRuler = false;
            PDFAppEditContentSnapping* snapping = isAlive() ? PDFAppEditContentSnapping::getInstance(getContext()) : nullptr;
            if (snapping && isRemoved)
            {
                snapping->removeGuide(orientation, index);
            }
            break;
        }

        case Gesture::None:
            break;
    }

    if (isAlive())
    {
        update();
    }
}

void PDFAppEditContentSelectTool::finishGesture()
{
    PDFAppEditContentContext* context = getContext();
    const Gesture gesture = m_gesture;
    const QTransform transform = m_transform;
    const std::vector<PDFContentNodeReference> nodes = m_nodes;
    const bool isCopy = gesture == Gesture::Move && m_modifiers.testFlag(Qt::ControlModifier);
    abortGesture();
    if (!context || nodes.empty() || (transform.isIdentity() && !isCopy))
    {
        update();
        return;
    }

    // Stage E4: the gesture is a matrix T of the default space of the page; inside of a level of the isolation the
    // command takes it in the space of the edited container: C x T x C^-1 with C the matrix of the container to the
    // page (QTransform maps row vectors: a point p of the container goes to p x C on the page, is moved there by T and
    // goes back by C^-1). The page itself has C = the identity.
    QTransform commandTransform = transform;
    const std::optional<QTransform> containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), context->getContainerKey(), context->getIsolationPath());
    if (containerToPage && containerToPage->isInvertible())
    {
        commandTransform = *containerToPage * transform * containerToPage->inverted();
    }

    // One command of the gesture (Copy with the move for Ctrl, else Transform); its slots may close the tool. A
    // resize by a handle is the resize of the core (zadani.md 12.2, QE.6: a path takes it into its coordinates and
    // holds its line width; PDFContentCommandFactory::createResize) - a move and a rotation stay the matrix.
    PDFContentCommandPointer command = isCopy ? PDFContentCommandFactory::createCopy(nodes, context->getEditedRoot(), -1, commandTransform)
                                              : (gesture == Gesture::Resize ? PDFContentCommandFactory::createResize(nodes, commandTransform)
                                                                            : PDFContentCommandFactory::createTransform(nodes, commandTransform));
    context->execute(command);
    if (isAlive())
    {
        update();
    }
}

void PDFAppEditContentSelectTool::abortGesture()
{
    const bool wasActive = m_gesture != Gesture::None;
    const bool wasGuide = m_gesture == Gesture::Guide;
    const bool wasNumber = m_gesture == Gesture::ReadingOrderNumber || m_pendingGesture == Gesture::ReadingOrderNumber;
    if (m_gesture == Gesture::ShadingHandle && m_shading->isDragActive())
    {
        // Stage E4: the handle of the shading goes back (no command)
        m_shading->cancel();
    }
    if (wasNumber)
    {
        // Stage E5: the dragged badge of the reading order goes back (no command)
        if (PDFAppEditContentReadingOrderService* order = PDFAppEditContentReadingOrderService::find(getContext()))
        {
            order->cancelDrag();
        }
    }
    m_gesture = Gesture::None;
    m_pendingGesture = Gesture::None;
    m_transform = QTransform();
    m_nodes.clear();
    m_isToggleDeferred = false;
    m_moveBox = QRectF();
    if (PDFAppEditContentScene* scene = getScene())
    {
        scene->clearGestureTransform();
    }

    // Stage E3, P32: the lines of the snap go; a dragged guide returns to its place (Esc, another tool) - the guide of the
    // page of the drag, also when the page changed meanwhile (the change ends the gesture after the context shows the new
    // page)
    endSnap();
    const int guideIndex = std::exchange(m_guideIndex, -1);
    if (wasGuide && guideIndex >= 0)
    {
        if (PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(getContext()))
        {
            snapping->moveGuide(m_guidePage, m_guideOrientation, guideIndex, m_guideStart);
        }
    }
    if (wasActive && isAlive())
    {
        update();
    }
}

void PDFAppEditContentSelectTool::mouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint)
{
    using Helper = PDFAppEditContentSelectToolHelper;

    PDFAppEditContentContext* context = getContext();
    PDFAppEditContentScene* scene = getScene();
    if (!context || !scene || event->button() != Qt::LeftButton)
    {
        return;
    }

    abortGesture();

    // Stage E5 (R26-5): a double click on a badge of the reading order is a double click on the number - asked before
    // the objects, as the press asks it; the object under the badge is not opened
    if (const PDFAppEditContentReadingOrderService* order = PDFAppEditContentReadingOrderService::find(context); order && order->getItemAt(event->position()) >= 0)
    {
        return;
    }

    const std::vector<PDFContentNodeReference> nodes = scene->getNodesAt(scenePoint, Helper::HIT_TOLERANCE * getPixelSize(), false);
    if (nodes.empty())
    {
        // The dimmed page inside of a group: the group is left (zadani_gui.md 4.27)
        if (!context->getIsolationPath().empty())
        {
            context->requestLeaveIsolation(1);
        }
        return;
    }

    // The editor tool of the object (typing, nodes, crop), else the inside of a form use (stage E4). A click selects the
    // object itself (owner 2026-11-28), so the canvas enters only a form use; a group is entered by Enter or from the
    // tree (zadani_gui.md 4.16).
    const PDFContentNodeReference node = nodes.front();
    if (!context->getToolController()->activateEditorTool(node) && isAlive())
    {
        const PDFContentContainerPointer container = context->getContainer();
        const PDFContentNodePointer target = container ? container->getNode(node.node) : PDFContentNodePointer();
        if (target && target->getKind() == PDFContentNodeKind::FormUse)
        {
            context->requestIsolation(node);
        }
    }
}

bool PDFAppEditContentSelectTool::keyPress(QKeyEvent* event)
{
    using Helper = PDFAppEditContentSelectToolHelper;

    PDFAppEditContentContext* context = getContext();
    PDFAppEditContentSelection* selection = getSelection();
    if (!context || !selection)
    {
        return false;
    }

    // Stage E4: the keys of the handles of a shading (Tab / Shift+Tab walks them, the arrows move the focused one); the
    // last call - a move is a command, whose slots may close the tool
    if (m_gesture == Gesture::None && m_shading->getTarget().hasHandles() && m_shading->keyPress(event))
    {
        return true;
    }

    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    switch (event->key())
    {
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        {
            if (modifiers & ~Qt::ShiftModifier)
            {
                return false;
            }

            // By 1 pt (Shift: 10 pt) in the directions of the screen (zadani_gui.md 4.15)
            const std::vector<PDFContentNodeReference> nodes = getMovableSelection();
            if (nodes.empty() || m_gesture != Gesture::None)
            {
                return !nodes.empty();
            }

            const qreal step = modifiers.testFlag(Qt::ShiftModifier) ? 10.0 : 1.0;
            const PDFAppEditContentView* view = getView();
            const QPointF right = Helper::getSceneDirection(view, QPointF(1.0, 0.0), QPointF(1.0, 0.0));
            const QPointF up = Helper::getSceneDirection(view, QPointF(0.0, -1.0), QPointF(0.0, 1.0));
            QPointF delta;
            switch (event->key())
            {
                case Qt::Key_Left:  delta = -right; break;
                case Qt::Key_Right: delta = right; break;
                case Qt::Key_Up:    delta = up; break;
                default:            delta = -up; break;
            }
            delta *= step;

            // Rounded to the axes of the page (the rotations of /Rotate are by 90 degrees)
            delta = QPointF(std::round(delta.x() * 1000.0) / 1000.0, std::round(delta.y() * 1000.0) / 1000.0);

            // Stage E4: the move of the page in the space of the edited container, C x T x C^-1 (as at the end of a drag)
            QTransform move = QTransform::fromTranslate(delta.x(), delta.y());
            const std::optional<QTransform> containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), context->getContainerKey(), context->getIsolationPath());
            if (containerToPage && containerToPage->isInvertible())
            {
                move = *containerToPage * move * containerToPage->inverted();
            }
            context->execute(PDFContentCommandFactory::createTransform(nodes, move));
            return true;
        }

        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            // The action of P12 owns what is deleted (pe1_skeleton_notes.md 11, R3-7)
            if (modifiers == Qt::NoModifier && !selection->isEmpty())
            {
                return context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::DELETE_SELECTION));
            }
            return false;

        case Qt::Key_Return:
        case Qt::Key_Enter:
        {
            // The contextual transition of the one selected object (zadani_gui.md 4.16)
            if (modifiers != Qt::NoModifier || selection->getCount() != 1)
            {
                return false;
            }

            const PDFContentNodeReference node = selection->getKeyNode();
            if (!context->getToolController()->activateEditorTool(node) && isAlive())
            {
                const PDFContentContainerPointer container = context->getContainer();
                const PDFContentNodePointer target = container ? container->getNode(node.node) : PDFContentNodePointer();
                if (target && (target->getKind() == PDFContentNodeKind::Group || target->getKind() == PDFContentNodeKind::MarkedContent || target->getKind() == PDFContentNodeKind::FormUse))
                {
                    context->requestIsolation(node);
                }
            }
            return true;
        }

        default:
            break;
    }

    return false;
}

void PDFAppEditContentSelectTool::modifiersChanged(Qt::KeyboardModifiers modifiers)
{
    m_modifiers = modifiers;
    if (m_gesture == Gesture::Move || m_gesture == Gesture::Resize || m_gesture == Gesture::Rotate)
    {
        updateGesture();
    }
}

bool PDFAppEditContentSelectTool::cancel()
{
    // Esc ends a drag without a command (KE.16); without a drag only the focus of the keyboard on a handle of a shading
    // is taken away (stage E4), else Select has nothing to cancel
    if (m_gesture == Gesture::None)
    {
        return m_shading->cancel();
    }

    abortGesture();
    return true;
}

bool PDFAppEditContentSelectTool::isDragActive() const
{
    return m_gesture != Gesture::None;
}

QString PDFAppEditContentSelectTool::getStatusText() const
{
    // Stage E3, P32: a snap in effect is said instead of the hint of the gesture (the frame -snapping)
    const QString snapText = getSnapText();
    QString gestureText;
    switch (m_gesture)
    {
        case Gesture::Move:
            gestureText = snapText.isEmpty() ? tr("Drag to move - Shift keeps the direction, Ctrl makes a copy") : tr("%1 · hold Alt to move without snapping").arg(snapText);
            break;

        case Gesture::Resize:
            if (!snapText.isEmpty())
            {
                gestureText = tr("%1 · hold Alt to resize without snapping").arg(snapText);
            }
            else
            {
                gestureText = m_isAspectDefault ? tr("Drag to resize - Shift frees the proportions") : tr("Drag to resize - Shift keeps the proportions");
            }
            break;

        case Gesture::Rotate:
            gestureText = tr("Drag to rotate - Shift turns by 15°");
            break;

        default:
            break;
    }

    if (!gestureText.isEmpty())
    {
        // Stage E4 (zadani_gui.md 4.27): inside of a form or a pattern cell the part of the dragged objects outside of
        // the clip of the level is not drawn - the status says so while their box leaves it (a hair inside: an object,
        // which fills the box exactly, does not leave it)
        const PDFAppEditContentScene* scene = getScene();
        const std::optional<QPainterPath>* clip = scene ? &scene->getContentClip() : nullptr;
        const QRectF box = m_transform.mapRect(m_gesture == Gesture::Move ? m_moveBox : m_startBox).adjusted(0.01, 0.01, -0.01, -0.01);
        if (clip && *clip && !box.isNull() &&
            !((*clip)->contains(box.topLeft()) && (*clip)->contains(box.topRight()) && (*clip)->contains(box.bottomLeft()) && (*clip)->contains(box.bottomRight())))
        {
            const bool isCell = getContext()->getContainerKey().kind == PDFContentContainerKey::Kind::PatternCell;
            gestureText = tr("%1 · %2").arg(gestureText, isCell ? tr("outside of the pattern cell it is cut off") : tr("outside of the box of the form it is cut off"));
        }
        return gestureText;
    }

    switch (m_gesture)
    {
        case Gesture::Move:
        case Gesture::Resize:
        case Gesture::Rotate:
            break;

        case Gesture::ShadingHandle:
            return m_shading->getStatusText();

        case Gesture::RubberBand:
            return tr("Drag to select the objects inside of the rectangle");

        case Gesture::Guide:
            return tr("Drag the guide · drop it on a ruler to remove it · Esc puts it back");

        case Gesture::ReadingOrderNumber:
        {
            // Stage E5: the dragged number of the reading order (the texts of the service)
            const PDFAppEditContentReadingOrderService* order = PDFAppEditContentReadingOrderService::find(getContext());
            return order ? order->getDragStatusText() : QString();
        }

        case Gesture::None:
        {
            // The selected objects of the frames -path-selected, -path-operations, -clip-made, -image-selected
            const QString selectionText = getSelectionStatusText();
            if (!selectionText.isEmpty())
            {
                return selectionText;
            }

            // Nothing selected with the grid or the rulers shown: the frame -grid-rulers
            const PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(getContext());
            const QString gridText = snapping ? snapping->getGridStatusText() : QString();
            const PDFAppEditContentSelection* selection = getSelection();
            if (gridText.isEmpty() && selection && selection->isEmpty())
            {
                // Nothing selected: the frame -nothing-selected
                return tr("Click an object to select it · double-click a text to type in it · Ctrl+A selects everything on the page");
            }
            return gridText;
        }

        case Gesture::Pending:
            break;
    }
    return QString();
}

QString PDFAppEditContentSelectTool::getSelectionStatusText() const
{
    const PDFAppEditContentContext* context = getContext();
    const PDFAppEditContentSelection* selection = getSelection();
    const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
    if (!selection || !container || selection->isEmpty())
    {
        return QString();
    }

    // Stage E4: the handles of a shading are shown (the frame -shading)
    if (m_shading->getTarget().hasHandles())
    {
        return m_shading->getStatusText();
    }

    // One object: a path, a clipping group, an image (the hints of the frames; a group made in this session is the one,
    // which the tool Clipping Path or Make Clipping Group has just made)
    const std::vector<PDFContentNodeReference>& nodes = selection->getNodes();
    if (nodes.size() == 1)
    {
        const PDFContentNodePointer node = nodes.front().container == container->getKey() ? container->getNode(nodes.front().node) : PDFContentNodePointer();
        if (!node)
        {
            return QString();
        }

        // Stage E4: a path or a text filled with a tiling pattern (the frame -tiling-pattern)
        if (node->getKind() == PDFContentNodeKind::Path || node->getKind() == PDFContentNodeKind::TextObject)
        {
            const PDFObject pattern = PDFContentPatterns::getPatternOfNode(context->getSession(), nodes.front().container, nodes.front().node, false);
            const std::optional<PDFContentPatternInfo> info = pattern.isReference() ? PDFContentPatterns::describe(context->getSession(), pattern) : std::nullopt;
            if (info && info->kind != PDFContentPatternInfo::Kind::Shading)
            {
                return tr("The fill is a tiling pattern · Edit Pattern Cell opens the cell like a group");
            }
        }

        switch (node->getKind())
        {
            case PDFContentNodeKind::FormUse:
            {
                // Stage E4: a use of a form (the frame -form-xobject) or of a transparency group (-transparency-group)
                if (PDFContentTransparencyGroups::isGroup(context->getSession(), nodes.front().container, nodes.front().node))
                {
                    return tr("Transparency group selected · opacity and blend mode apply to the group as a whole");
                }
                const PDFContentSharedUses uses = PDFAppEditContentGroupCards::getUses(context, node->getData().xobject);
                const QString count = PDFAppLocale::formatNumber(uses.count);
                return uses.isExact ? tr("Form XObject selected · it is used %1× in the document · double-click or Enter edits its content").arg(count)
                                    : tr("Form XObject selected · it is used at least %1× in the document · double-click or Enter edits its content").arg(count);
            }

            case PDFContentNodeKind::Path:
                return node->getData().paint.isClippingPath() ? QString() : tr("Path selected · drag to move · double-click or Enter edits its nodes");

            case PDFContentNodeKind::Image:
                return tr("Image selected · drag a handle to resize, the proportions are kept · Shift resizes freely · double-click crops it");

            case PDFContentNodeKind::TextObject:
                // The frame edit-content-v2 (P62c's report: the text of the frame was missing)
                return tr("Text block selected · drag to move · double-click to type in it · Ctrl+drag copies");

            case PDFContentNodeKind::Group:
            {
                const PDFContentNodeId clipId = PDFContentShapeCommands::getClippingPath(*container, node->getId());
                const PDFContentNodePointer clip = clipId.isValid() ? container->getNode(clipId) : PDFContentNodePointer();
                if (!clip)
                {
                    return QString();
                }
                if (node->getId().value < PDFContentEditSession::FIRST_SESSION_NODE_ID)
                {
                    return tr("Clipping group selected · Enter enters the group · its clipping path is shown dashed");
                }
                switch (PDFAppEditContentTools::getPathShape(clip->getData().path))
                {
                    case PDFAppEditContentTools::PathShape::Rectangle:
                        return tr("Clipping group made · the drawn rectangle is its clipping path · double-click the group to enter it");
                    case PDFAppEditContentTools::PathShape::Ellipse:
                        return tr("Clipping group made · the drawn ellipse is its clipping path · double-click the group to enter it");
                    case PDFAppEditContentTools::PathShape::Other:
                        break;
                }
                return tr("Clipping group made · the key object is its clipping path · double-click the group to enter it");
            }

            default:
                return QString();
        }
    }

    // Paths only (two and more, the frame -path-operations): the path operations of the card Arrange
    for (const PDFContentNodeReference& reference : nodes)
    {
        const PDFContentNodePointer node = reference.container == container->getKey() ? container->getNode(reference.node) : PDFContentNodePointer();
        if (!node || node->getKind() != PDFContentNodeKind::Path || node->getData().paint.isClippingPath())
        {
            return QString();
        }
    }
    return tr("%Ln path(s) selected · path operations are in the Arrange card · the result keeps the look of the key object", nullptr, int(nodes.size()));
}

QCursor PDFAppEditContentSelectTool::getCursor(const QPointF& scenePoint) const
{
    using Helper = PDFAppEditContentSelectToolHelper;
    using Handle = PDFAppEditContentSelectionItem::Handle;

    const PDFAppEditContentScene* scene = getScene();
    if (!scene)
    {
        return QCursor(Qt::ArrowCursor);
    }

    switch (m_gesture)
    {
        case Gesture::Move:
            return QCursor(Qt::SizeAllCursor);

        case Gesture::Resize:
        case Gesture::Rotate:
            return QCursor(Helper::getHandleCursor(getView(), m_startBox, Handle(m_handle)));

        case Gesture::Pending:
            if (m_pendingGesture == Gesture::Resize || m_pendingGesture == Gesture::Rotate)
            {
                return QCursor(Helper::getHandleCursor(getView(), m_startBox, Handle(m_handle)));
            }
            break;

        case Gesture::Guide:
            return QCursor(Helper::getGuideCursor(getView(), m_guideOrientation));

        case Gesture::ShadingHandle:
            return QCursor(Qt::SizeAllCursor);

        default:
            break;
    }

    // The order of mousePress: the handles of the frame, then a handle of the shading of the selection (stage E4)
    const Handle handle = scene->getSelectionItem()->getHandleAt(scenePoint, scene->getPixelSize());
    if (handle != Handle::None)
    {
        return QCursor(Helper::getHandleCursor(getView(), scene->getSelectionItem()->getHandleBox(), handle));
    }
    if (m_gesture == Gesture::None && m_shading->getTarget().hasHandles() && m_shading->getHandleAt(scenePoint))
    {
        return QCursor(Qt::SizeAllCursor);
    }

    // Stage E3, P32: over a guide (a press drags it)
    if (const PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(getContext()))
    {
        if (const std::optional<std::pair<Qt::Orientation, int>> guide = snapping->findGuide(scenePoint, Helper::HIT_TOLERANCE * scene->getPixelSize()))
        {
            return QCursor(Helper::getGuideCursor(getView(), guide->first));
        }
    }
    return QCursor(Qt::ArrowCursor);
}

void PDFAppEditContentSelectTool::paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const
{
    // Stage E4: the axis and the handles of the shading of the selection (the engine guards the painter state itself)
    if (m_shading->getTarget().hasHandles())
    {
        m_shading->paint(painter, paintContext);
    }

    if (m_gesture != Gesture::RubberBand)
    {
        return;
    }

    // The rectangle of the selection (the painter state is the caller's)
    const QRectF rectangle = QRectF(m_pressPoint, m_currentPoint).normalized();
    QColor fill = PDFThemeManager::getInstance()->getColor(PDFThemeColors::BorderFocus);
    fill.setAlphaF(0.12f);
    QPen pen(PDFThemeManager::getInstance()->getColor(PDFThemeColors::BorderFocus));
    pen.setCosmetic(true);
    pen.setWidthF(1.0);
    painter->setPen(pen);
    painter->setBrush(fill);
    painter->drawRect(rectangle);
}

QRectF PDFAppEditContentSelectTool::getPreviewRectangle(qreal pixelSize) const
{
    // R6-11: the rubber band is painted (its pen is cosmetic, 1 px wide and antialiased: a pixel on each side) and, stage
    // E4, the handles of a shading
    QRectF result = m_shading->getTarget().hasHandles() ? m_shading->getPreviewRectangle(pixelSize) : QRectF();
    if (m_gesture != Gesture::RubberBand)
    {
        return result;
    }

    const qreal margin = 2.0 * pixelSize;
    const QRectF band = QRectF(m_pressPoint, m_currentPoint).normalized().adjusted(-margin, -margin, margin, margin);
    return result.isNull() ? band : result.united(band);
}

// ---------------------------------------------------------------- registration

/// The entry of the tool Select
class PDFAppEditContentSelectToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentSelectToolEntry)

public:
    PDFAppEditContentSelectToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::SELECT, .place = Place::Toolbar, .order = 100,
                                              .translate = &PDFAppEditContentSelectToolEntry::tr,
                                              .title = QT_TR_NOOP("Select"),
                                              .description = QT_TR_NOOP("Select, move, resize and rotate objects"),
                                              .iconName = "cursor", .key = QKeySequence(Qt::Key_V) })
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentSelectTool>(context); }
};

/// Select Enclosing Group (PDFAppEditContentActionIds::SELECT_ENCLOSING_GROUP): the context menu of the selection, the
/// group of the grouping rows (after Group, Ungroup and Make Clipping Group of E3); no key
class PDFAppEditContentSelectEnclosingGroupEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentSelectEnclosingGroupEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    /// The order inside of PDFAppEditContentMenuIds::GROUP_GROUPING (Group 100, Ungroup 200)
    static constexpr int ORDER = 400;

    PDFAppEditContentSelectEnclosingGroupEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::SELECT_ENCLOSING_GROUP,
                                                .translate = &PDFAppEditContentSelectEnclosingGroupEntry::tr,
                                                .title = QT_TR_NOOP("Select Enclosing Group"), .iconName = "select-rect",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT,
                                                                             PDFAppEditContentMenuIds::GROUP_GROUPING, ORDER) } })
    {
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        // The first selected node with an enclosing group decides (the menu asks it once per opening)
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        if (!selection || !context->isEditingAllowed())
        {
            return false;
        }
        for (const PDFContentNodeReference& node : selection->getNodes())
        {
            if (getEnclosingGroup(context, node).isValid())
            {
                return true;
            }
        }
        return false;
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        if (!selection)
        {
            return;
        }

        // The enclosing group of each node in the order of the selection (each group once: the selection
        // deduplicates); a node at the top of the edited root stays
        std::vector<PDFContentNodeReference> nodes;
        for (const PDFContentNodeReference& node : selection->getNodes())
        {
            const PDFContentNodeReference group = getEnclosingGroup(context, node);
            nodes.push_back(group.isValid() ? group : node);
        }

        // The last call: the slots of the selection run
        selection->setNodes(nodes);
    }

private:
    /// The parent Group or Marked content of the node inside of the edited root, which is a row of the tree (a tagged
    /// sequence of one object is the row of its object: the walk goes above it); not valid at the top of the edited
    /// root. Bounded by the depth of the tree.
    static PDFContentNodeReference getEnclosingGroup(const PDFAppEditContentContext* context, const PDFContentNodeReference& node)
    {
        const PDFContentNodeReference editedRoot = context->getEditedRoot();
        const PDFContentContainerPointer container = context->getContainer();
        if (!container || node.container != container->getKey() || editedRoot.container != node.container || node.node == editedRoot.node)
        {
            return PDFContentNodeReference();
        }

        PDFContentNodeId current = node.node;
        for (int depth = 0; depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            const PDFContentNodePointer parent = container->getParent(current);
            if (!parent || parent->getId() == editedRoot.node)
            {
                return PDFContentNodeReference();
            }
            const PDFContentNodeKind kind = parent->getKind();
            if (kind != PDFContentNodeKind::Group && kind != PDFContentNodeKind::MarkedContent)
            {
                return PDFContentNodeReference();
            }
            if (PDFAppEditContentObjectsModel::getRowNodeOfChild(*parent) == parent.get())
            {
                return PDFContentNodeReference{ node.container, parent->getId() };
            }
            current = parent->getId();
        }
        return PDFContentNodeReference();
    }
};

void PDFAppEditContentTools::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addTool(std::make_unique<PDFAppEditContentSelectToolEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentSelectEnclosingGroupEntry>());
}

PDFAppEditContentTools::PathShape PDFAppEditContentTools::getPathShape(const PDFContentPath& path)
{
    if (path.isRectangle())
    {
        return PathShape::Rectangle;
    }

    // The ellipse of PDFContentShapes::createEllipse (and of most producers): m, four c, h
    const std::vector<PDFContentPath::Segment>& segments = path.getSegments();
    if (segments.size() != 6 || segments.front().type != PDFContentPath::SegmentType::MoveTo || segments.back().type != PDFContentPath::SegmentType::Close)
    {
        return PathShape::Other;
    }
    for (size_t i = 1; i < 5; ++i)
    {
        if (segments[i].type != PDFContentPath::SegmentType::CurveTo)
        {
            return PathShape::Other;
        }
    }
    return PathShape::Ellipse;
}

QString PDFAppEditContentTools::getPathShapeName(PathShape shape)
{
    switch (shape)
    {
        case PathShape::Rectangle:
            return tr("Rectangle");
        case PathShape::Ellipse:
            return tr("Ellipse");
        case PathShape::Other:
            break;
    }
    return QString();
}

}   // namespace pdf

#include "moc_pdfappeditcontenttools.cpp"
