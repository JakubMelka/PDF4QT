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

#include "pdfwidgettool.h"
#include "pdfdrawwidget.h"
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfwidgetutils.h"
#include "pdfpainterutils.h"
#include "pdfcms.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetformmanager.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QWheelEvent>
#include <QClipboard>
#include <QApplication>
#include <QVector2D>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

/// The registration of an active tool as a draw interface of the proxy, which lives outside of the subtree of
/// the tool: it ends with the activity of the tool, by the retire of the tool or by its deletion
class PDFWidgetToolDrawToken : public PDFLifetimeToken
{
private:
    using BaseClass = PDFLifetimeToken;

public:
    explicit PDFWidgetToolDrawToken(PDFWidgetTool* tool, PDFDrawWidgetProxy* proxy) :
        BaseClass(tool),
        m_proxy(proxy),
        m_drawInterface(tool)
    {
        setObjectName(QStringLiteral("toolDrawToken"));
        if (m_proxy)
        {
            m_proxy->registerDrawInterface(m_drawInterface);
        }
    }

    virtual ~PDFWidgetToolDrawToken() override
    {
        releaseToken();
    }

protected:
    virtual void release() override
    {
        PDFDrawWidgetProxy* proxy = m_proxy.data();
        if (!proxy)
        {
            return;
        }
        proxy->unregisterDrawInterface(m_drawInterface);

        // The tool has been closed alone: the canvas, which stays, repaints without it (a deactivation of the
        // tool asks for it itself)
        if (PDFDeferredDeletion::isRetired(this) && !PDFDeferredDeletion::isRetired(proxy))
        {
            Q_EMIT proxy->repaintNeeded();
        }
    }

private:
    QPointer<PDFDrawWidgetProxy> m_proxy;
    IDocumentDrawInterface* m_drawInterface = nullptr;
};

PDFWidgetTool::PDFWidgetTool(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(parent),
    m_active(false),
    m_document(nullptr),
    m_proxy(proxy)
{

}

PDFWidgetTool::~PDFWidgetTool()
{
    // A tool destroyed while it is active (the application deletes it) must not stay
    // registered as a draw interface of the proxy, not even until its children go. Only the
    // registration is removed - no virtual function is called and no signal is emitted from
    // the destructor (the tool manager forgets the tool at its signal destroyed).
    delete m_drawToken;
    m_drawToken = nullptr;
}

void PDFWidgetTool::setDocument(const PDFModifiedDocument& document)
{
    if (m_document != document)
    {
        // We must turn off the tool, if we are changing the document. We turn off tool,
        // only if whole document is being reset.
        if (document.hasReset())
        {
            setActive(false);
        }

        m_document = document;

        for (PDFWidgetTool* tool : m_toolStack)
        {
            tool->setDocument(document);
        }
    }
}

void PDFWidgetTool::setActive(bool active)
{
    // A tool of a view, which is gone, has nothing to work on: it is not activated (every
    // activation of a tool uses its proxy), nor is a retired one; a deactivation goes on
    // without the proxy
    if (active && (!m_proxy || PDFDeferredDeletion::isRetired(this)))
    {
        return;
    }

    if (m_active != active)
    {
        m_active = active;

        delete m_drawToken;
        m_drawToken = active ? new PDFWidgetToolDrawToken(this, m_proxy.data()) : nullptr;

        setActiveImpl(active);
        requestRepaint();
        Q_EMIT toolActivityChanged(active);
    }
}

void PDFWidgetTool::requestRepaint() const
{
    if (PDFDrawWidgetProxy* proxy = m_proxy.data())
    {
        Q_EMIT proxy->repaintNeeded();
    }
}

void PDFWidgetTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->shortcutOverrideEvent(widget, event);
    }
}

void PDFWidgetTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->keyPressEvent(widget, event);
    }
}

void PDFWidgetTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->keyReleaseEvent(widget, event);
    }
}

void PDFWidgetTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mousePressEvent(widget, event);
    }
}

void PDFWidgetTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mouseDoubleClickEvent(widget, event);
    }
}

void PDFWidgetTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mouseReleaseEvent(widget, event);
    }
}

void PDFWidgetTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mouseMoveEvent(widget, event);
    }
}

void PDFWidgetTool::wheelEvent(QWidget* widget, QWheelEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->wheelEvent(widget, event);
    }
}

const std::optional<QCursor>& PDFWidgetTool::getCursor() const
{
    // If we have active subtool, return its mouse cursor
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        return tool->getCursor();
    }

    return m_cursor;
}

void PDFWidgetTool::setActiveImpl(bool active)
{
    // A tool of the stack runs foreign code (its signals), which may change the stack: a copy
    // is walked
    const std::vector<PDFWidgetTool*> toolStack = m_toolStack;
    for (PDFWidgetTool* tool : toolStack)
    {
        tool->setActive(active);
    }
}

PDFWidgetTool* PDFWidgetTool::getTopToolstackTool() const
{
    if (!m_toolStack.empty())
    {
        return m_toolStack.back();
    }

    return nullptr;
}

void PDFWidgetTool::drawCross(QPainter* painter, QRect rect, QPoint point, std::optional<int> markSize)
{
    drawCross(painter, rect, point, markSize, QColor());
}

void PDFWidgetTool::drawCross(QPainter* painter, QRect rect, QPoint point, std::optional<int> markSize, const QColor& color)
{
    QPoint hleft = point;
    QPoint hright = point;
    QPoint vtop = point;
    QPoint vbottom = point;

    if (markSize)
    {
        hleft.setX(hleft.x() - markSize.value());
        hright.setX(hright.x() + markSize.value());
        vtop.setY(vtop.y() - markSize.value());
        vbottom.setY(vbottom.y() + markSize.value());
    }
    else
    {
        hleft.setX(0);
        hright.setX(rect.width());
        vtop.setY(0);
        vbottom.setY(rect.height());
    }

    // Jakub Melka: The cross without a color must stay visible regardless of the page
    // background color (white page, dark page via inverted colors, dark UI theme, etc.).
    // CompositionMode_Difference draws the inverse of whatever is underneath,
    // so a white pen is guaranteed to contrast with both light and dark content.
    PDFPainterStateGuard guard(painter);
    if (color.isValid())
    {
        // A color of the theme of the application, drawn as it is
        painter->setPen(color);
    }
    else
    {
        painter->setCompositionMode(QPainter::CompositionMode_Difference);
        painter->setPen(Qt::white);
    }
    painter->drawLine(hleft, hright);
    painter->drawLine(vtop, vbottom);
}

void PDFWidgetTool::addTool(PDFWidgetTool* tool)
{
    tool->setActive(isActive());
    PDFDeferredDeletion::connect(tool, &PDFWidgetTool::messageDisplayRequest, this, &PDFWidgetTool::messageDisplayRequest);
    m_toolStack.push_back(tool);
}

void PDFWidgetTool::removeTool()
{
    disconnect(m_toolStack.back(), &PDFWidgetTool::messageDisplayRequest, this, &PDFWidgetTool::messageDisplayRequest);
    m_toolStack.back()->setActive(false);
    m_toolStack.pop_back();
}

PDFSelectTextTool::PDFSelectTextTool(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(proxy, parent),
    m_isCursorOverText(false)
{

}

void PDFSelectTextTool::drawPage(QPainter* painter,
                                 PDFInteger pageIndex,
                                 const PDFPrecompiledPage* compiledPage,
                                 PDFTextLayoutGetter& layoutGetter,
                                 const QTransform& pagePointToDevicePointMatrix,
                                 const PDFColorConvertor& convertor,
                                 QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(errors);

    pdf::PDFTextSelectionPainter textSelectionPainter(&m_textSelection);

    // The selection is drawn by the theme (Figma 877:134209: bg/accent-subtle, no border)
    textSelectionPainter.setThemeColor(getProxy()->getViewColors().selection);
    textSelectionPainter.draw(painter, pageIndex, layoutGetter, pagePointToDevicePointMatrix, convertor);
}

void PDFSelectTextTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        // A link is followed by the annotation manager, which gets the press after
        // the tools (the press is not accepted, the selection stays)
        if (event->modifiers() == Qt::NoModifier)
        {
            const PDFWidgetAnnotationManager* annotationManager = getProxy()->getAnnotationManager();
            if (annotationManager && annotationManager->getLinkActionAt(event->pos()))
            {
                m_selectionInfo = SelectionInfo();
                return;
            }
        }

        // A field of a form is filled by the form manager, which gets the press after
        // the tools (the text tool is the default tool of the application), unless the
        // selected text becomes a text markup (setAnnotationsSelectable)
        PDFWidgetFormManager* formManager = m_isAnnotationsSelectable && getProxy()->getWidget() ? getProxy()->getWidget()->getFormManager() : nullptr;
        if (formManager && formManager->isEditorAt(widget, event->pos()))
        {
            m_selectionInfo = SelectionInfo();
            setSelection(pdf::PDFTextSelection());
            updateCursor();
            return;
        }

        // An annotation (its handle, a rubber band) is selected and edited by the
        // annotation manager, which gets the press after the tools
        if (isAnnotationInteractionAt(event->pos(), event->modifiers()))
        {
            m_selectionInfo = SelectionInfo();
            setSelection(pdf::PDFTextSelection());
            m_isCursorOverAnnotation = true;
            updateCursor();
            return;
        }

        // A text selection starts - a click elsewhere deselects the annotations
        if (m_isAnnotationsSelectable)
        {
            if (PDFWidgetAnnotationManager* annotationManager = getProxy()->getAnnotationManager())
            {
                // The signal of the selection runs the code of the application, which may end the tool or
                // close the view
                annotationManager->clearSelection();
                if (!isActive() || PDFDeferredDeletion::isRetired(this))
                {
                    return;
                }
            }
        }

        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
        if (pageIndex != -1)
        {
            m_selectionInfo.pageIndex = pageIndex;
            m_selectionInfo.selectionStartPoint = pagePoint;
            event->accept();
        }
        else
        {
            m_selectionInfo = SelectionInfo();
        }

        setSelection(pdf::PDFTextSelection());
        updateCursor();
    }
}

void PDFSelectTextTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        if (m_selectionInfo.pageIndex != -1)
        {
            QPointF pagePoint;
            const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);

            if (m_selectionInfo.pageIndex == pageIndex)
            {
                // Jakub Melka: handle the selection
                PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
                setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint));
            }
            else
            {
                setSelection(pdf::PDFTextSelection());
            }

            m_selectionInfo = SelectionInfo();
            event->accept();
            updateCursor();
        }
    }
}

void PDFSelectTextTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    // We must make text layout. This is fast, because text layout is being
    // created only, if it doesn't exist. This function is also called only,
    // if tool is active.
    getProxy()->getTextLayoutCompiler()->makeTextLayout();

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
    PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
    m_isCursorOverText = textLayout.isHoveringOverTextBlock(pagePoint);

    if (m_selectionInfo.pageIndex != -1)
    {
        m_isCursorOverAnnotation = false;

        if (m_selectionInfo.pageIndex == pageIndex)
        {
            // Jakub Melka: handle the selection
            setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint));
        }
        else
        {
            setSelection(pdf::PDFTextSelection());
        }

        event->accept();
    }
    else
    {
        // The cursor of the annotation manager is shown over an annotation (its handles).
        // The manager gets the move after the tool, so its hover is updated by this move
        // first - its cursor would be that of the last move (once per move in the dispatch
        // of the draw widget, PDFWidgetAnnotationManager::MouseMoveScope)
        if (PDFWidgetAnnotationManager* manager = m_isAnnotationsSelectable ? getProxy()->getAnnotationManager() : nullptr)
        {
            manager->updateHover(event);
        }
        const PDFWidgetAnnotationManager* annotationManager = m_isAnnotationsSelectable ? getProxy()->getAnnotationManager() : nullptr;
        m_isCursorOverAnnotation = annotationManager && (annotationManager->getCursor().has_value() || isAnnotationInteractionAt(event->pos(), event->modifiers()));
    }

    updateCursor();
}

void PDFSelectTextTool::setAnnotationsSelectable(bool annotationsSelectable)
{
    if (m_isAnnotationsSelectable != annotationsSelectable)
    {
        m_isAnnotationsSelectable = annotationsSelectable;
        m_isCursorOverAnnotation = false;
        updateCursor();
    }
}

bool PDFSelectTextTool::isAnnotationInteractionAt(QPoint position, Qt::KeyboardModifiers modifiers) const
{
    if (!m_isAnnotationsSelectable)
    {
        return false;
    }

    const PDFWidgetAnnotationManager* annotationManager = getProxy()->getAnnotationManager();
    return annotationManager && annotationManager->isInteractionAt(position, modifiers);
}

void PDFSelectTextTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (m_isAnnotationsSelectable && event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier)
    {
        // Escape clears the text selection, without it the annotation manager gets it
        if (hasSelection())
        {
            setSelection(pdf::PDFTextSelection());
            event->accept();
        }
        return;
    }

    BaseClass::keyPressEvent(widget, event);
}

void PDFSelectTextTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        pdf::PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
        if (!compiler->isTextLayoutReady())
        {
            compiler->makeTextLayout();
        }
    }
    else
    {
        // Just clear the text selection
        setSelection(PDFTextSelection());
    }
}

void PDFSelectTextTool::updateCursor()
{
    if (isActive())
    {
        if (m_isCursorOverAnnotation && m_isAnnotationsSelectable)
        {
            // The annotation manager shows its cursor (handles, a movable annotation)
            unsetCursor();
        }
        else if (m_isCursorOverText)
        {
            setCursor(QCursor(Qt::IBeamCursor));
        }
        else
        {
            setCursor(QCursor(Qt::ArrowCursor));
        }
    }
}

QString PDFSelectTextTool::getSelectedText(const std::vector<PDFInteger>& pageIndices) const
{
    if (m_textSelection.isEmpty() || !getDocument())
    {
        return QString();
    }

    // Jakub Melka: we must obey document permissions
    if (!getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::CopyContent))
    {
        return QString();
    }

    QStringList result;

    auto it = m_textSelection.begin();
    auto itEnd = m_textSelection.nextPageRange(it);
    while (it != m_textSelection.end())
    {
        const PDFInteger pageIndex = it->start.pageIndex;

        // Jakub Melka: text can be selected on a page, which the caller is not
        // interested in - for example the user has scrolled away from the page
        // with the selected text
        if (pageIndices.empty() || std::find(pageIndices.cbegin(), pageIndices.cend(), pageIndex) != pageIndices.cend())
        {
            PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
            result << textLayout.getTextFromSelection(it, itEnd, pageIndex);
        }

        it = itEnd;
        itEnd = m_textSelection.nextPageRange(it);
    }

    return result.join("\n\n");
}

void PDFSelectTextTool::copyText()
{
    if (isActive())
    {
        QString text = getSelectedText();
        if (!text.isEmpty())
        {
            QApplication::clipboard()->setText(text, QClipboard::Clipboard);
        }
    }
}

void PDFSelectTextTool::selectAll()
{
    if (isActive())
    {
        setSelection(getProxy()->getTextLayoutCompiler()->getTextSelectionAll(Qt::yellow));
    }
}

void PDFSelectTextTool::deselect()
{
    if (isActive())
    {
        setSelection(pdf::PDFTextSelection());
    }
}

void PDFSelectTextTool::setSelection(PDFTextSelection&& textSelection)
{
    if (m_textSelection != textSelection)
    {
        m_textSelection = qMove(textSelection);
        requestRepaint();
        Q_EMIT selectionChanged();
    }
}

PDFToolManager::PDFToolManager(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(parent),
    m_predefinedTools()
{
    m_predefinedTools[SelectTextTool] = new PDFSelectTextTool(proxy, this);
    m_predefinedTools[SelectTableTool] = new PDFSelectTableTool(proxy, this);
    m_predefinedTools[MagnifierTool] = new PDFMagnifierTool(proxy, this);
    m_predefinedTools[ScreenshotTool] = new PDFScreenshotTool(proxy, this);
    m_predefinedTools[ExtractImageTool] = new PDFExtractImageTool(proxy, this);

    for (PDFWidgetTool* tool : m_predefinedTools)
    {
        addTool(tool);
    }
}

void PDFToolManager::addTool(PDFWidgetTool* tool)
{
    m_tools.insert(tool);
    m_toolObjects[tool] = tool;

    // A tool of the application belongs to its owner (the creator of the annotations, a part of a tool panel),
    // not to the manager
    PDFDeferredDeletion::connect(tool, &PDFWidgetTool::messageDisplayRequest, this, &PDFToolManager::messageDisplayRequest);
    PDFDeferredDeletion::connect(tool, &PDFWidgetTool::toolActivityChanged, this, &PDFToolManager::onToolActivityChanged);
    PDFDeferredDeletion::connect(PDFDeferredDeletion::getNotifier(tool), &PDFLifetimeNotifier::aboutToBeDeleted, this, &PDFToolManager::onToolRetired);
    connect(tool, &QObject::destroyed, this, &PDFToolManager::onToolDestroyed);
}

void PDFToolManager::setDocument(const PDFModifiedDocument& document)
{
    for (PDFWidgetTool* tool : getTools())
    {
        if (isRegistered(tool))
        {
            tool->setDocument(document);
        }
    }
}

void PDFToolManager::setActiveTool(PDFWidgetTool* tool)
{
    // The switch is one change of the activity (no transient "no tool")
    ++m_activityChangeNesting;

    PDFWidgetTool* activeTool = getActiveTool();
    if (activeTool && activeTool != tool)
    {
        activeTool->setActive(false);
    }

    Q_ASSERT(!getActiveTool() || getActiveTool() == tool);

    if (tool)
    {
        tool->setActive(true);
    }

    --m_activityChangeNesting;
    notifyActiveTool();
}

void PDFToolManager::notifyActiveTool()
{
    if (m_activityChangeNesting > 0)
    {
        return;
    }

    PDFWidgetTool* activeTool = getActiveTool();
    if (activeTool != m_notifiedActiveTool)
    {
        m_notifiedActiveTool = activeTool;
        Q_EMIT activeToolChanged(activeTool);
    }
}

void PDFToolManager::setActiveTool(PredefinedTools tool)
{
    setActiveTool(getPredefinedTool(tool));
}

PDFWidgetTool* PDFToolManager::getPredefinedTool(PredefinedTools tool) const
{
    if (tool < 0 || tool >= ToolEnd)
    {
        return nullptr;
    }
    return m_predefinedTools[tool];
}

PDFWidgetTool* PDFToolManager::getActiveTool() const
{
    for (PDFWidgetTool* tool : m_tools)
    {
        if (tool->isActive())
        {
            return tool;
        }
    }

    return nullptr;
}

PDFMagnifierTool* PDFToolManager::getMagnifierTool() const
{
    return qobject_cast<PDFMagnifierTool*>(m_predefinedTools[MagnifierTool]);
}

PDFSelectTextTool* PDFToolManager::getSelectTextTool() const
{
    return qobject_cast<PDFSelectTextTool*>(m_predefinedTools[SelectTextTool]);
}

bool PDFToolManager::isTablePicked() const
{
    const PDFSelectTableTool* selectTableTool = qobject_cast<const PDFSelectTableTool*>(m_predefinedTools[SelectTableTool]);
    return selectTableTool && selectTableTool->isActive() && selectTableTool->isTablePicked();
}

void PDFToolManager::setCopyKeySequences(const QList<QKeySequence>& keys)
{
    if (PDFSelectTableTool* selectTableTool = qobject_cast<PDFSelectTableTool*>(m_predefinedTools[SelectTableTool]))
    {
        selectTableTool->setCopyKeySequences(keys);
    }
}

void PDFToolManager::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->shortcutOverrideEvent(widget, event);
    }
}

void PDFToolManager::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    event->ignore();

    // Escape key cancels current tool. The text selection tool, which lets the
    // annotations be edited, is the default tool of the application - it
    // handles the key itself (PDFSelectTextTool::setAnnotationsSelectable).
    PDFWidgetTool* activeTool = getActiveTool();
    const PDFSelectTextTool* selectTextTool = qobject_cast<const PDFSelectTextTool*>(activeTool);
    const bool isEscapeHandledByTool = selectTextTool && selectTextTool->isAnnotationsSelectable();
    if (event->key() == Qt::Key_Escape && activeTool && !isEscapeHandledByTool)
    {
        activeTool->setActive(false);
        event->accept();
        return;
    }

    if (activeTool)
    {
        activeTool->keyPressEvent(widget, event);
    }
}

void PDFToolManager::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->keyReleaseEvent(widget, event);
    }
}

void PDFToolManager::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mousePressEvent(widget, event);
    }
}

void PDFToolManager::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mouseDoubleClickEvent(widget, event);
    }
}

void PDFToolManager::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mouseReleaseEvent(widget, event);
    }
}

void PDFToolManager::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mouseMoveEvent(widget, event);
    }
}

void PDFToolManager::wheelEvent(QWidget* widget, QWheelEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->wheelEvent(widget, event);
    }
}

const std::optional<QCursor>& PDFToolManager::getCursor() const
{
    if (PDFWidgetTool* tool = getActiveTool())
    {
        return tool->getCursor();
    }

    static const std::optional<QCursor> dummy;
    return dummy;
}

void PDFToolManager::onToolActivityChanged(bool active)
{
    PDFWidgetTool* tool = qobject_cast<PDFWidgetTool*>(sender());

    // The deactivation of the other tools below is a part of this change
    ++m_activityChangeNesting;

    if (active)
    {
        // When tool is activated outside, we must deactivate old active tool
        for (PDFWidgetTool* currentTool : getTools())
        {
            if (isRegistered(currentTool) && currentTool->isActive() && currentTool != tool)
            {
                currentTool->setActive(false);
            }
        }
    }

    --m_activityChangeNesting;
    notifyActiveTool();
}

void PDFToolManager::onToolRetired(QObject* object)
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        onToolDestroyed(object);
    }
}

void PDFToolManager::onToolDestroyed(QObject* object)
{
    // The tool is being destroyed (or it is retired) - its members are not used, the pointer
    // of the tool is the one stored, when the tool was alive
    auto it = m_toolObjects.find(object);
    if (it == m_toolObjects.end())
    {
        return;
    }

    PDFWidgetTool* tool = it->second;
    m_toolObjects.erase(it);
    m_tools.erase(tool);

    for (PDFWidgetTool*& predefinedTool : m_predefinedTools)
    {
        if (predefinedTool == tool)
        {
            predefinedTool = nullptr;
        }
    }

    // An active tool has been closed - the listeners learn, that no tool is active
    // (the closed tool is never passed to them)
    if (m_notifiedActiveTool == tool)
    {
        m_notifiedActiveTool = nullptr;
        if (getActiveTool())
        {
            notifyActiveTool();
        }
        else if (m_activityChangeNesting == 0)
        {
            Q_EMIT activeToolChanged(nullptr);
        }
    }
}

PDFMagnifierTool::PDFMagnifierTool(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(proxy, parent),
    m_isDrawing(false),
    m_magnifierSize(400),
    m_magnifierZoom(2.0)
{
    setCursor(Qt::BlankCursor);
}

void PDFMagnifierTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
}

void PDFMagnifierTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
}

void PDFMagnifierTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
    QPoint mousePos = event->pos();
    if (m_mousePos != mousePos)
    {
        m_mousePos = mousePos;
        requestRepaint();
    }
}

void PDFMagnifierTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    // Jakub Melka: we are drawing the pages again (into the magnified area), so
    // this function can be re-entered. Drawing the pages inside the magnifier must
    // never draw the magnifier again - that would be an infinite recursion.
    if (!m_mousePos.has_value() || m_isDrawing)
    {
        return;
    }

    const QPoint mousePos = *m_mousePos;
    PDFBoolGuard guard(m_isDrawing);

    const int magnifierRadius = qMax(m_magnifierSize / 2, 1);

    QPainterPath path;
    path.addEllipse(mousePos, magnifierRadius, magnifierRadius);

    // The colors of the theme of the application (PDFDrawWidgetProxy::setViewColors):
    // the shadow below the circle and its outline (magnifier 1234:164735)
    const PDFViewColors viewColors = getProxy()->getViewColors();
    const QWidget* widget = getProxy()->getWidget();
    const QPointF shadowCenter = QPointF(mousePos) + QPointF(0.0, widget ? PDFWidgetUtils::scaleDPI_y(widget, 4) : 4);
    drawCircleShadow(painter, shadowCenter, magnifierRadius, viewColors.magnifierShadow, widget ? PDFWidgetUtils::scaleDPI_x(widget, 16) : 16);

    painter->save();

    // Clip the painter path for magnifier
    painter->setClipPath(path, Qt::IntersectClip);
    painter->fillRect(rect, getProxy()->getPaperColor());

    painter->scale(m_magnifierZoom, m_magnifierZoom);

    // Jakub Melka: this must be explained. We want to display the origin (mouse position)
    // at the same position to remain under scaling. If scale == 1, then we translate
    // by -mousePos + mousePos = (0, 0). Otherwise we are mousePos / scale away
    // from the original position. Example:
    //      mousePos = (100, 100), scale = 2
    //      we are translating by -(100, 100) + (50, 50) = -(50, 50),
    // because origin at (100, 100) is now at position (50, 50) after scale. So, if it has to remain
    // the same, we must translate by -(50, 50).
    painter->translate(mousePos * (1.0 / m_magnifierZoom - 1.0));
    getProxy()->drawPages(painter, rect, getProxy()->getFeatures());
    painter->restore();

    // 1 px border/strong inside of the circle
    PDFPainterStateGuard stateGuard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    QPen pen(viewColors.magnifierBorder, 1.0);
    pen.setCosmetic(true);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    const PDFReal outlineRadius = qMax(PDFReal(magnifierRadius) - 0.5, 0.0);
    painter->drawEllipse(QPointF(mousePos), outlineRadius, outlineRadius);
}

void PDFMagnifierTool::drawCircleShadow(QPainter* painter, QPointF center, PDFReal radius, const QColor& color, PDFReal blur)
{
    if (!painter || !color.isValid() || color.alpha() == 0 || !qIsFinite(radius) || radius <= 0.0 || !qIsFinite(blur))
    {
        return;
    }

    // A drop shadow of Figma: the circle blurred by the Gaussian of the standard
    // deviation blur / 2 - its profile across the edge is the error function, drawn
    // by the stops of a radial gradient from radius - blur to radius + blur
    const PDFReal boundedBlur = qBound(0.0, blur, 64.0);
    const PDFReal outerRadius = radius + boundedBlur;
    if (outerRadius <= 0.0)
    {
        return;
    }

    QRadialGradient gradient(center, outerRadius);
    const PDFReal sigma = qMax(boundedBlur * 0.5, 0.5);
    constexpr int STOP_COUNT = 16;
    for (int i = 0; i <= STOP_COUNT; ++i)
    {
        const PDFReal distance = qMax(radius - boundedBlur, 0.0) + (outerRadius - qMax(radius - boundedBlur, 0.0)) * i / STOP_COUNT;
        const PDFReal coverage = 0.5 * std::erfc((distance - radius) / (sigma * std::sqrt(2.0)));
        QColor stopColor = color;
        stopColor.setAlphaF(float(color.alphaF() * qBound(0.0, coverage, 1.0)));
        gradient.setColorAt(qBound(0.0, distance / outerRadius, 1.0), stopColor);
    }
    if (radius - boundedBlur > 0.0)
    {
        gradient.setColorAt(0.0, color);
    }

    PDFPainterStateGuard stateGuard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(gradient);
    painter->drawEllipse(center, outerRadius, outerRadius);
}

void PDFMagnifierTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        m_mousePos = std::nullopt;
        m_isDrawing = false;
    }
}

PDFReal PDFMagnifierTool::getMagnifierZoom() const
{
    return m_magnifierZoom;
}

void PDFMagnifierTool::setMagnifierZoom(const PDFReal& magnifierZoom)
{
    m_magnifierZoom = magnifierZoom;
}

int PDFMagnifierTool::getMagnifierSize() const
{
    return m_magnifierSize;
}

void PDFMagnifierTool::setMagnifierSize(int magnifierSize)
{
    m_magnifierSize = magnifierSize;
}

PDFPickTool::PDFPickTool(PDFDrawWidgetProxy* proxy, PDFPickTool::Mode mode, QObject* parent) :
    BaseClass(proxy, parent),
    m_mode(mode),
    m_pageIndex(-1),
    m_drawSelectionRectangle(true),
    m_hideLargeCross(false),
    m_snapToAnnotations(false)
{
    switch (m_mode)
    {
    case pdf::PDFPickTool::Mode::Points:
    case pdf::PDFPickTool::Mode::Rectangles:
        setCursor(Qt::BlankCursor);
        break;

    case pdf::PDFPickTool::Mode::Images:
        setCursor(Qt::CrossCursor);
        break;

    default:
        Q_ASSERT(false);
        break;
    }

    m_snapper.setSnapPointPixelSize(PDFWidgetUtils::scaleDPI_x(proxy->getWidget(), 10));
    m_snapper.setSnapPointTolerance(m_snapper.getSnapPointPixelSize());

    PDFDeferredDeletion::connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFPickTool::buildSnapData);
    PDFDeferredDeletion::connect(proxy, &PDFDrawWidgetProxy::pageImageChanged, this, &PDFPickTool::buildSnapData);
}

void PDFPickTool::drawPage(QPainter* painter,
                           PDFInteger pageIndex,
                           const PDFPrecompiledPage* compiledPage,
                           PDFTextLayoutGetter& layoutGetter,
                           const QTransform& pagePointToDevicePointMatrix,
                           const PDFColorConvertor& convertor,
                           QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    if (!isActive())
    {
        return;
    }

    // If we are picking rectangles, then draw current selection rectangle
    if (m_mode == Mode::Rectangles && m_drawSelectionRectangle && m_pageIndex == pageIndex && !m_pickedPoints.empty())
    {
        QPoint p1 = pagePointToDevicePointMatrix.map(m_pickedPoints.back()).toPoint();
        QPoint p2 = m_snapper.getSnappedPoint().toPoint();

        int xMin = qMin(p1.x(), p2.x());
        int xMax = qMax(p1.x(), p2.x());
        int yMin = qMin(p1.y(), p2.y());
        int yMax = qMax(p1.y(), p2.y());

        QRect selectionRectangle(xMin, yMin, xMax - xMin, yMax - yMin);
        if (selectionRectangle.isValid())
        {
            painter->fillRect(selectionRectangle, getSelectionRectangleColor(convertor));
        }
    }

    if (m_mode == Mode::Images && m_snapper.getSnappedImage())
    {
        const PDFSnapper::ViewportSnapImage* snappedImage = m_snapper.getSnappedImage();
        painter->fillPath(snappedImage->viewportPath, getSelectionRectangleColor(convertor));
    }
}

void PDFPickTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    if (!isActive())
    {
        return;
    }

    if (m_mode != Mode::Images)
    {
        // The colors of the theme of the application (PDFDrawWidgetProxy::setViewColors)
        const PDFViewColors viewColors = getProxy()->getViewColors();
        m_snapper.drawSnapPoints(painter, viewColors.annotationPoint, viewColors.snapMarker);

        std::optional<int> markSize;
        if (m_hideLargeCross)
        {
            markSize = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 4);
        }

        drawCross(painter, rect, m_snapper.getSnappedPoint().toPoint(), markSize, viewColors.pickCross);
    }
}

void PDFPickTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    // The middle button scrolls the pages automatically (the draw widget) in every tool
    if (event->button() == Qt::MiddleButton)
    {
        return;
    }

    event->accept();

    if (event->button() == Qt::LeftButton)
    {
        switch (m_mode)
        {
            case Mode::Points:
            case Mode::Rectangles:
            {
                // Try to perform pick point
                QPointF pagePoint;
                PDFInteger pageIndex = getProxy()->getPageUnderPoint(m_snapper.getSnappedPoint(), &pagePoint);
                if (pageIndex != -1 &&    // We have picked some point on page
                    (m_pageIndex == -1 || m_pageIndex == pageIndex)) // We are under current page
                {
                    m_pageIndex = pageIndex;
                    m_pickedPoints.push_back(pagePoint);
                    m_snapper.setReferencePoint(pageIndex, pagePoint);

                    // Emit signal about picked point
                    Q_EMIT pointPicked(pageIndex, pagePoint);

                    if (m_mode == Mode::Rectangles && m_pickedPoints.size() == 2)
                    {
                        QPointF first = m_pickedPoints.front();
                        QPointF second = m_pickedPoints.back();

                        const qreal xMin = qMin(first.x(), second.x());
                        const qreal xMax = qMax(first.x(), second.x());
                        const qreal yMin = qMin(first.y(), second.y());
                        const qreal yMax = qMax(first.y(), second.y());

                        QRectF pageRectangle(xMin, yMin, xMax - xMin, yMax - yMin);
                        Q_EMIT rectanglePicked(pageIndex, pageRectangle);

                        // We must reset tool, to pick next rectangle
                        resetTool();
                    }

                    buildSnapData();
                    requestRepaint();
                }
                break;
            }

            case pdf::PDFPickTool::Mode::Images:
            {
                // Try to perform pick image
                if (const PDFSnapper::ViewportSnapImage* snappedImage = m_snapper.getSnappedImage())
                {
                    // A copy: a receiver may change the snapped images
                    const QImage image = snappedImage->image;
                    Q_EMIT imagePicked(image);
                }
                break;
            }

            default:
            {
                Q_ASSERT(false);
                break;
            }
        }
    }
    else if (event->button() == Qt::RightButton && m_mode != Mode::Images)
    {
        // Reset tool to enable new picking (right button means reset the tool)
        resetTool();
    }
}

void PDFPickTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
}

void PDFPickTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
    // The exact position - the picked point of the page is not rounded
    const QPointF mousePos = event->position();
    if (m_mousePosition != mousePos)
    {
        m_mousePosition = mousePos;
        m_snapper.updateSnappedPoint(m_mousePosition);

        requestRepaint();
    }
}

void PDFPickTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_C)
    {
        m_hideLargeCross = !m_hideLargeCross;
        requestRepaint();
        event->accept();
        return;
    }

    BaseClass::keyPressEvent(widget, event);
}

QPointF PDFPickTool::getSnappedPoint() const
{
    return m_snapper.getSnappedPoint();
}

QPointF PDFPickTool::getStaticOrthogonalPoint(const QPointF& referencePoint, const QPointF& originalPoint)
{
    QPointF p1(referencePoint.x(), originalPoint.y());
    QPointF p2(originalPoint.x(), referencePoint.y());

    QVector2D v1(originalPoint - p1);
    QVector2D v2(originalPoint - p2);

    const qreal length1 = v1.length();
    const qreal length2 = v2.length();

    if (length1 < length2)
    {
        return p1;
    }
    else
    {
        return p2;
    }
}

QPointF PDFPickTool::getOrthogonalPoint(const QPointF& originalPoint) const
{
    if (m_pickedPoints.empty())
    {
        return originalPoint;
    }

    QPointF referencePoint = m_pickedPoints.back();
    return getStaticOrthogonalPoint(referencePoint, originalPoint);
}

void PDFPickTool::setSnapToAnnotations(bool snapToAnnotations)
{
    if (m_snapToAnnotations != snapToAnnotations)
    {
        m_snapToAnnotations = snapToAnnotations;
        buildSnapData();
    }
}

void PDFPickTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        buildSnapData();

        Q_EMIT messageDisplayRequest(tr("Use key 'C' to show/hide large cross."), 15000);
    }
    else
    {
        // Reset tool to reinitialize it for future use. If tool
        // is activated, then it should be in initial state.
        resetTool();
        m_snapper.clear();
    }
}

void PDFPickTool::resetTool()
{
    m_pickedPoints.clear();
    m_pageIndex = -1;
    m_snapper.clearReferencePoint();

    buildSnapData();
    requestRepaint();
}

void PDFPickTool::buildSnapData()
{
    if (!isActive())
    {
        return;
    }

    if (m_mode == Mode::Images)
    {
        // Snap images
        m_snapper.buildSnapImages(getProxy()->getSnapshot());
    }
    else
    {
        // Snap points
        PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
        m_snapper.buildSnapPoints(snapshot);

        if (m_snapToAnnotations)
        {
            if (PDFWidgetAnnotationManager* annotationManager = getProxy()->getAnnotationManager())
            {
                for (const PDFWidgetSnapshot::SnapshotItem& snapshotItem : snapshot.items)
                {
                    m_snapper.addSnapInfo(snapshotItem.pageIndex,
                                          snapshotItem.pageToDeviceMatrix,
                                          annotationManager->getSnapInfo(snapshotItem.pageIndex));
                }
            }
        }
    }
}

QColor PDFPickTool::getSelectionRectangleColor(const PDFColorConvertor& convertor)
{
    QColor color(Qt::blue);
    color.setAlphaF(0.25);
    return convertor.convert(color, false, true);
}

void PDFPickTool::makeLastPointOrthogonal()
{
    auto pickedPointsCount = m_pickedPoints.size();
    if (pickedPointsCount >= 2)
    {
        m_pickedPoints[pickedPointsCount - 1] = getStaticOrthogonalPoint(m_pickedPoints[pickedPointsCount - 2], m_pickedPoints[pickedPointsCount - 1]);
    }
}

void PDFPickTool::setDrawSelectionRectangle(bool drawSelectionRectangle)
{
    m_drawSelectionRectangle = drawSelectionRectangle;
}

PDFScreenshotTool::PDFScreenshotTool(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(proxy, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFScreenshotTool::onRectanglePicked);
}

void PDFScreenshotTool::setActiveImpl(bool active)
{
    // The pick tool shows its own message first, ours is the last one shown
    BaseClass::setActiveImpl(active);
    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click two opposite corners of the area to copy it as a picture. Key C shows a large cross."), 30000);
    }
}

void PDFScreenshotTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    if (const PDFWidgetSnapshot::SnapshotItem* pageSnapshot = snapshot.getPageSnapshot(pageIndex))
    {
        // The canvas can show a reduced JPEG during compilation. Never
        // copy a temporary preview or a pending white page to the clipboard.
        if (!pageSnapshot->compiledPage || !pageSnapshot->compiledPage->isValid())
        {
            Q_EMIT messageDisplayRequest(tr("The page is still rendering. Select the area again when it is ready."), 5000);
            return;
        }

        QRect selectedRectangle = pageSnapshot->pageToDeviceMatrix.mapRect(pageRectangle).toRect();
        if (selectedRectangle.isValid())
        {
            QImage image(selectedRectangle.size(), QImage::Format_RGB888);
            if (image.isNull())
            {
                Q_EMIT messageDisplayRequest(tr("Could not allocate the selected image."), 5000);
                return;
            }
            image.fill(Qt::white);

            {
                QPainter painter(&image);
                painter.translate(-selectedRectangle.topLeft());
                getProxy()->drawPages(&painter, getProxy()->getWidget()->rect(), getProxy()->getFeatures() | PDFRenderer::DenyExtraGraphics);
            }

            QApplication::clipboard()->setImage(image, QClipboard::Clipboard);
            Q_EMIT messageDisplayRequest(tr("Page contents of size %1 x %2 pixels were copied to the clipboard.").arg(image.width()).arg(image.height()), 5000);
        }
    }
}

PDFExtractImageTool::PDFExtractImageTool(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(proxy, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Images, this);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::imagePicked, this, &PDFExtractImageTool::onImagePicked);
}

void PDFExtractImageTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);
    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click an image on the page to copy it."), 30000);
    }
}

void PDFExtractImageTool::onImagePicked(const QImage& image)
{
    // Bit 5 of ISO 32000-2, Table 22: also of a document shown while the tool was active already
    if (!image.isNull() && getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::CopyContent))
    {
        QApplication::clipboard()->setImage(image, QClipboard::Clipboard);
        Q_EMIT messageDisplayRequest(tr("Image of size %1 x %2 pixels was copied to the clipboard.").arg(image.width()).arg(image.height()), 5000);
    }
}

PDFSelectTableTool::PDFSelectTableTool(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(proxy, parent),
    m_pickTool(nullptr),
    m_pageIndex(-1),
    m_isTransposed(false),
    m_rotation(PageRotation::None)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFSelectTableTool::onRectanglePicked);

    setCursor(Qt::CrossCursor);
}

void PDFSelectTableTool::drawPage(QPainter* painter,
                                  PDFInteger pageIndex,
                                  const PDFPrecompiledPage* compiledPage,
                                  PDFTextLayoutGetter& layoutGetter,
                                  const QTransform& pagePointToDevicePointMatrix,
                                  const PDFColorConvertor& convertor,
                                  QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (isTablePicked() && pageIndex == m_pageIndex)
    {
        PDFPainterStateGuard guard(painter);
        QColor color = QColor::fromRgbF(0.0f, 0.0f, 0.5f, 0.2f);
        QRectF rectangle = pagePointToDevicePointMatrix.mapRect(m_pickedRectangle);

        const PDFReal lineWidth = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 2.0);
        QPen pen(Qt::SolidLine);
        pen.setWidthF(lineWidth);

        painter->setPen(convertor.convert(pen));
        painter->setBrush(convertor.convert(QBrush(color)));
        painter->drawRect(rectangle);

        for (const PDFReal columnPosition : m_horizontalBreaks)
        {
            QPointF startPoint(columnPosition, m_pickedRectangle.top());
            QPointF endPoint(columnPosition, m_pickedRectangle.bottom());

            painter->drawLine(pagePointToDevicePointMatrix.map(startPoint), pagePointToDevicePointMatrix.map(endPoint));
        }

        for (const PDFReal rowPosition : m_verticalBreaks)
        {
            QPointF startPoint(m_pickedRectangle.left(), rowPosition);
            QPointF endPoint(m_pickedRectangle.right(), rowPosition);

            painter->drawLine(pagePointToDevicePointMatrix.map(startPoint), pagePointToDevicePointMatrix.map(endPoint));
        }
    }
}

void PDFSelectTableTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    BaseClass::mousePressEvent(widget, event);

    if (event->isAccepted() || !isTablePicked())
    {
        return;
    }

    if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
        if (pageIndex != -1 && pageIndex == m_pageIndex && m_pickedRectangle.contains(pagePoint))
        {
            const PDFPage* page = getDocument()->getCatalog()->getPage(pageIndex);
            bool isSelectingColumns = false;

            const PageRotation rotation = getPageRotationCombined(page->getPageRotation(), getProxy()->getPageRotation());
            switch (rotation)
            {
                case pdf::PageRotation::None:
                case pdf::PageRotation::Rotate180:
                    isSelectingColumns = event->button() == Qt::LeftButton;
                    break;

                case pdf::PageRotation::Rotate90:
                case pdf::PageRotation::Rotate270:
                    isSelectingColumns = event->button() == Qt::RightButton;
                    break;

                default:
                    Q_ASSERT(false);
                    break;
            }

            const PDFReal distanceThresholdPixels = PDFWidgetUtils::scaleDPI_x(widget, 7.0);
            const PDFReal distanceThreshold = getProxy()->transformPixelToDeviceSpace(distanceThresholdPixels);

            if (isSelectingColumns)
            {
                auto it = std::find_if(m_horizontalBreaks.begin(), m_horizontalBreaks.end(), [distanceThreshold, pagePoint](const PDFReal value) { return qAbs(value - pagePoint.x()) < distanceThreshold; });
                if (it != m_horizontalBreaks.end())
                {
                    m_horizontalBreaks.erase(it);
                }
                else if (pagePoint.x() > m_pickedRectangle.left() + distanceThreshold && pagePoint.x() < m_pickedRectangle.right() - distanceThreshold)
                {
                    m_horizontalBreaks.insert(std::lower_bound(m_horizontalBreaks.begin(), m_horizontalBreaks.end(), pagePoint.x()), pagePoint.x());
                }
            }
            else
            {
                auto it = std::find_if(m_verticalBreaks.begin(), m_verticalBreaks.end(), [distanceThreshold, pagePoint](const PDFReal value) { return qAbs(value - pagePoint.y()) < distanceThreshold; });
                if (it != m_verticalBreaks.end())
                {
                    m_verticalBreaks.erase(it);
                }
                else if (pagePoint.y() > m_pickedRectangle.top() + distanceThreshold && pagePoint.y() < m_pickedRectangle.bottom() - distanceThreshold)
                {
                    m_verticalBreaks.insert(std::lower_bound(m_verticalBreaks.begin(), m_verticalBreaks.end(), pagePoint.y()), pagePoint.y());
                }
            }

            requestRepaint();
            event->accept();
        }
    }
}

void PDFSelectTableTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    BaseClass::mouseMoveEvent(widget, event);

    if (!event->isAccepted() && isTablePicked())
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
        if (pageIndex != -1 && pageIndex == m_pageIndex && m_pickedRectangle.contains(pagePoint))
        {
            setCursor(Qt::CrossCursor);
        }
        else
        {
            setCursor(Qt::ArrowCursor);
        }
    }
}

void PDFSelectTableTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (isTablePicked() && PDFWidgetUtils::isCommandKey(event, m_copyKeySequences, QKeySequence::Copy))
    {
        event->accept();
        return;
    }
}

void PDFSelectTableTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    // Without the rectangle of a table there is nothing to copy (the clipboard stays, the tool
    // goes on); the keys belong to the picking of the rectangle
    if (!isTablePicked())
    {
        BaseClass::keyPressEvent(widget, event);
        return;
    }

    if (PDFWidgetUtils::isCommandKey(event, m_copyKeySequences, QKeySequence::Copy) ||
        event->key() == Qt::Key_Return ||
        event->key() == Qt::Key_Enter)
    {
        // Bit 5 of ISO 32000-2, Table 22: also of a document shown while the tool was active already
        if (!getDocument() || !getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::CopyContent))
        {
            return;
        }

        // Create table cells
        struct TableCell
        {
            size_t row = 0;
            size_t column = 0;
            QRectF rectangle;
            QString text;
        };

        std::vector<TableCell> tableCells;
        std::vector<PDFReal> horizontalBreaks = m_horizontalBreaks;
        std::vector<PDFReal> verticalBreaks = m_verticalBreaks;

        horizontalBreaks.insert(horizontalBreaks.begin(), m_pickedRectangle.left());
        horizontalBreaks.push_back(m_pickedRectangle.right());

        verticalBreaks.insert(verticalBreaks.begin(), m_pickedRectangle.top());
        verticalBreaks.push_back(m_pickedRectangle.bottom());

        tableCells.reserve((horizontalBreaks.size() - 1) * (verticalBreaks.size() - 1));
        for (size_t rowIndex = 1; rowIndex < verticalBreaks.size(); ++rowIndex)
        {
            const PDFReal top = verticalBreaks[rowIndex - 1];
            const PDFReal bottom = verticalBreaks[rowIndex];
            const PDFReal height = bottom - top;

            for (size_t columnIndex = 1; columnIndex < horizontalBreaks.size(); ++columnIndex)
            {
                const PDFReal left = horizontalBreaks[columnIndex - 1];
                const PDFReal right = horizontalBreaks[columnIndex];
                const PDFReal width = right - left;

                TableCell cell;
                cell.row = rowIndex;
                cell.column = columnIndex;
                cell.rectangle = QRectF(left, top, width, height);

                PDFTextSelection textSelection = m_textLayout.createTextSelection(m_pageIndex, cell.rectangle.bottomLeft(), cell.rectangle.topRight(), Qt::yellow, true);
                cell.text = m_textLayout.getTextFromSelection(textSelection, m_pageIndex).trimmed();
                cell.text = cell.text.remove(QChar('\n'));

                tableCells.push_back(cell);
            }
        }

        switch (m_rotation)
        {
            case PageRotation::None:
            {
                for (TableCell& cell : tableCells)
                {
                    cell.row = verticalBreaks.size() - cell.row;
                }
                break;
            }

            default:
                break;
        }

        if (m_isTransposed)
        {
            auto comparator = [](const TableCell& left, const TableCell right)
            {
                return std::make_pair(left.column, left.row) < std::make_pair(right.column, right.row);
            };
            std::sort(tableCells.begin(), tableCells.end(), comparator);
        }
        else
        {
            auto comparator = [](const TableCell& left, const TableCell right)
            {
                return std::make_pair(left.row, left.column) < std::make_pair(right.row, right.column);
            };
            std::sort(tableCells.begin(), tableCells.end(), comparator);
        }

        // Make CSV string
        QString string;
        {
            QTextStream stream(&string, QIODevice::WriteOnly | QIODevice::Text);

            bool isFirst = true;
            for (const TableCell& tableCell : tableCells)
            {
                if ((!m_isTransposed && tableCell.column == 1) ||
                    (m_isTransposed && tableCell.row == 1))
                {
                    if (isFirst)
                    {
                        isFirst = false;
                    }
                    else
                    {
                        stream << Qt::endl;
                    }
                }

                stream << tableCell.text << ";";
            }
        }
        QApplication::clipboard()->setText(string);

        setActive(false);
        event->accept();
    }
}

void PDFSelectTableTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        addTool(m_pickTool);
        Q_EMIT messageDisplayRequest(tr("Click two opposite corners of the table."), 30000);
    }
    else
    {
        // Clear all data
        setPageIndex(-1);
        setPickedRectangle(QRectF());
        setTextLayout(PDFTextLayout());

        m_isTransposed = false;
        m_horizontalBreaks.clear();
        m_verticalBreaks.clear();
        m_rotation = PageRotation::None;

        if (getTopToolstackTool())
        {
            removeTool();
        }
    }
}

void PDFSelectTableTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    removeTool();

    setPageIndex(pageIndex);
    setPickedRectangle(pageRectangle);
    setTextLayout(getProxy()->getTextLayoutCompiler()->createTextLayout(pageIndex));

    const PDFPage* page = getDocument()->getCatalog()->getPage(pageIndex);
    const PageRotation rotation = getPageRotationCombined(page->getPageRotation(), getProxy()->getPageRotation());
    switch (rotation)
    {
        case pdf::PageRotation::None:
        case pdf::PageRotation::Rotate180:
            m_isTransposed = false;
            break;

        case pdf::PageRotation::Rotate90:
        case pdf::PageRotation::Rotate270:
            m_isTransposed = true;
            break;

        default:
            Q_ASSERT(false);
            break;
    }

    m_rotation = rotation;
    autodetectTableGeometry();

    Q_EMIT messageDisplayRequest(tr("Left click adds or removes a column border, right click a row border. Enter copies the table."), 60000);
}

void PDFSelectTableTool::autodetectTableGeometry()
{
    // Strategy: for horizontal/vertical direction,
    // detect columns/rows as follow: create overlap
    // graph for each direction, detect overlap components.
    // Then, remove "bridges" - rectangles overlapping
    // two other rectangles, and these two rectangles
    // does not overlap. These bridges are often header
    // rows / columns.

    // Detect text rectangles - divide them by lines
    std::vector<QRectF> rectangles;

    for (const PDFTextBlock& textBlock : m_textLayout.getTextBlocks())
    {
        for (const PDFTextLine& textLine : textBlock.getLines())
        {
            QRectF boundingRect = textLine.getBoundingBox().boundingRect();

            if (!m_pickedRectangle.contains(boundingRect))
            {
                continue;
            }

            rectangles.push_back(boundingRect);
        }
    }

    auto createComponents = [&](bool isHorizontal) -> std::vector<QRectF>
    {
        std::vector<QRectF> resultComponents;
        std::map<size_t, std::set<size_t>> isOverlappedGraph;

        // Create graph of overlapped rectangles
        for (size_t i = 0; i < rectangles.size(); ++i)
        {
            isOverlappedGraph[i].insert(i);

            for (size_t j = i + 1; j < rectangles.size(); ++j)
            {
                const QRectF& leftRect = rectangles[i];
                const QRectF& rightRect = rectangles[j];

                if ((isHorizontal && isRectangleHorizontallyOverlapped(leftRect, rightRect)) ||
                    (!isHorizontal && isRectangleVerticallyOverlapped(leftRect, rightRect)))
                {
                    isOverlappedGraph[i].insert(j);
                    isOverlappedGraph[j].insert(i);
                }
            }
        }

        std::set<size_t> bridges;

        // Detect bridges, i bridge <=> exist k,j, where isOverlappedGraph[i] has { k, j },
        // and isOverlappedGraph[k] has not j. Second check is not neccessary, because
        // graph is undirectional - if j is in isOverlappedGraph[k], then k is in isOverlappedGraph[j].

        for (size_t i = 0; i < rectangles.size(); ++i)
        {
            bool isBridge = false;

            for (size_t k : isOverlappedGraph[i])
            {
                if (k == i)
                {
                    continue;
                }

                for (size_t j : isOverlappedGraph[i])
                {
                    if (k == j)
                    {
                        continue;
                    }

                    if (!isOverlappedGraph[k].count(j))
                    {
                        isBridge = true;
                        break;
                    }
                }

                if (isBridge)
                {
                    break;
                }
            }

            if (isBridge)
            {
                bridges.insert(i);
            }
        }

        // Remove bridges from overlapped graph
        for (const size_t i : bridges)
        {
            isOverlappedGraph.erase(i);
        }

        for (auto& item : isOverlappedGraph)
        {
            std::set<size_t> result;
            std::set_difference(item.second.begin(), item.second.end(), bridges.begin(), bridges.end(), std::inserter(result, result.end()));
            item.second = std::move(result);
        }

        // Now, each component is a clique
        std::set<size_t> visited;

        for (auto& item : isOverlappedGraph)
        {
            if (visited.count(item.first))
            {
                continue;
            }
            visited.insert(item.second.begin(), item.second.end());

            QRectF boundingRectangle;
            for (size_t i : item.second)
            {
                boundingRectangle = boundingRectangle.united(rectangles[i]);
            }

            if (!boundingRectangle.isEmpty())
            {
                resultComponents.push_back(boundingRectangle);
            }
        }

        return resultComponents;
    };

    // Columns
    m_horizontalBreaks.clear();
    std::vector<QRectF> columnComponents = createComponents(true);
    std::sort(columnComponents.begin(), columnComponents.end(), [](const auto& left, const auto& right) { return left.center().x() < right.center().x(); });
    for (size_t i = 1; i < columnComponents.size(); ++i)
    {
        const qreal start = columnComponents[i - 1].right();
        const qreal end = columnComponents[i].left();
        const qreal middle = (start + end) * 0.5;
        m_horizontalBreaks.push_back(middle);
    }

    // Rows
    m_verticalBreaks.clear();
    std::vector<QRectF> rowComponents = createComponents(false);
    std::sort(rowComponents.begin(), rowComponents.end(), [](const auto& left, const auto& right) { return left.center().y() < right.center().y(); });
    for (size_t i = 1; i < rowComponents.size(); ++i)
    {
        const qreal start = rowComponents[i - 1].bottom();
        const qreal end = rowComponents[i].top();
        const qreal middle = (start + end) * 0.5;
        m_verticalBreaks.push_back(middle);
    }
}

bool PDFSelectTableTool::isTablePicked() const
{
    return m_pageIndex != -1 && !m_pickedRectangle.isEmpty();
}

void PDFSelectTableTool::setTextLayout(PDFTextLayout&& newTextLayout)
{
    m_textLayout = std::move(newTextLayout);
}

void PDFSelectTableTool::setPageIndex(PDFInteger newPageIndex)
{
    m_pageIndex = newPageIndex;
}

void PDFSelectTableTool::setPickedRectangle(const QRectF& newPickedRectangle)
{
    m_pickedRectangle = newPickedRectangle;
}

}   // namespace pdf

#include "moc_pdfwidgettool.cpp"
