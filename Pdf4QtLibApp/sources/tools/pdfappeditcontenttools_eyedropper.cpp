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

// Edit Content, stage E3: the eyedropper and the actions of the path operations (the head of
// pdfappeditcontenttools_eyedropper.h).

#include "pdfappeditcontenttools_eyedropper.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfapplocale.h"
#include "pdfcontentcommands.h"
#include "pdfcontentjson.h"
#include "pdfdeferreddeletion.h"
#include "pdfpainterutils.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include <QFontMetricsF>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <vector>

namespace pdf
{

/// The tool active before the eyedropper: a child of the controller, which follows its activeToolChanged (a tool is
/// no QObject; the controller tells nobody which tool it leaves)
class PDFAppEditContentEyedropperTracker : public QObject
{
public:
    explicit PDFAppEditContentEyedropperTracker(PDFAppEditContentToolController* controller) :
        QObject(controller)
    {
        PDFDeferredDeletion::connect(controller, &PDFAppEditContentToolController::activeToolChanged, this, &PDFAppEditContentEyedropperTracker::onActiveToolChanged);
    }

    /// The last active tool, which is not the eyedropper (Select at the start)
    const QString& getToolId() const { return m_toolId; }

private:
    void onActiveToolChanged(const QString& toolId)
    {
        if (toolId != QLatin1String(PDFAppEditContentToolIds::EYEDROPPER))
        {
            m_toolId = toolId;
        }
    }

    QString m_toolId = QString::fromLatin1(PDFAppEditContentToolIds::SELECT);
};

/// The sizes of the frame -eyedropper (pixels of the screen)
class PDFAppEditContentEyedropperHelper
{
public:
    PDFAppEditContentEyedropperHelper() = delete;

    static constexpr qreal LABEL_GAP = 6.0;             ///< The label right of the hover outline
    static constexpr qreal LABEL_RISE = 2.0;            ///< The top of the label above the top of the outline
    static constexpr qreal LABEL_PADDING_X = 5.0;
    static constexpr qreal LABEL_PADDING_Y = 2.0;
    static constexpr qreal LABEL_RADIUS = 4.0;
    static constexpr int LABEL_FONT_SIZE = 10;          ///< Inter Medium 10

    static QFont getLabelFont() { return PDFThemeFonts::getFont(QFont::Medium, LABEL_FONT_SIZE); }

    static QSizeF getLabelSize(const QString& label)
    {
        const QFontMetricsF metrics(getLabelFont());
        return QSizeF(metrics.horizontalAdvance(label) + 2.0 * LABEL_PADDING_X, metrics.height() + 2.0 * LABEL_PADDING_Y);
    }

    static QColor getColor(PDFThemeColors::Color color) { return PDFThemeManager::getInstance()->getColor(color); }

    static QString formatComponent(PDFReal value) { return PDFAppLocale::getUiLocale().toString(value, 'f', 2); }

    /// The eyedropper, when it is the active tool of the context
    static const PDFAppEditContentEyedropperTool* getActiveTool(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentToolController* controller = context ? context->getToolController() : nullptr;
        if (!controller || controller->getActiveToolId() != QLatin1String(PDFAppEditContentToolIds::EYEDROPPER))
        {
            return nullptr;
        }
        return dynamic_cast<const PDFAppEditContentEyedropperTool*>(controller->getActiveTool());
    }
};

// ---------------------------------------------------------------- the eyedropper

PDFAppEditContentEyedropperTool::PDFAppEditContentEyedropperTool(PDFAppEditContentContext* context) :
    PDFAppEditContentTool(context)
{
    if (PDFAppEditContentToolController* controller = getController())
    {
        m_tracker = new PDFAppEditContentEyedropperTracker(controller);
    }
}

PDFAppEditContentEyedropperTool::~PDFAppEditContentEyedropperTool() = default;

bool PDFAppEditContentEyedropperTool::isCreationTool(const QString& toolId)
{
    using Ids = PDFAppEditContentToolIds;
    for (const char* id : { Ids::SHAPE_RECTANGLE, Ids::SHAPE_ROUNDED_RECTANGLE, Ids::SHAPE_ELLIPSE, Ids::SHAPE_LINE, Ids::SHAPE_HORIZONTAL_LINE,
                            Ids::SHAPE_VERTICAL_LINE, Ids::SHAPE_DOT, Ids::SHAPE_CHECK_MARK, Ids::SHAPE_CROSS_MARK, Ids::PEN, Ids::FREEHAND })
    {
        if (toolId == QLatin1String(id))
        {
            return true;
        }
    }
    return false;
}

void PDFAppEditContentEyedropperTool::activate(const PDFAppEditContentToolRequest& request)
{
    m_isStrokeRow = request.argument.toString() == QLatin1String(ROW_STROKE);

    // The tool before the eyedropper (the controller has made the eyedropper the active one already, its
    // activeToolChanged comes after this call): a creation tool means the next shape
    const PDFAppEditContentEyedropperTracker* tracker = static_cast<const PDFAppEditContentEyedropperTracker*>(m_tracker.data());
    const QString previous = tracker ? tracker->getToolId() : QString();
    m_isNextShapeTarget = isCreationTool(previous);
    m_returnToolId = m_isNextShapeTarget ? previous : QString();
    clearHover();
    update();
}

void PDFAppEditContentEyedropperTool::deactivate()
{
    clearHover();
    update();
}

bool PDFAppEditContentEyedropperTool::isTakingStroke(Qt::KeyboardModifiers modifiers) const
{
    return m_isStrokeRow != modifiers.testFlag(Qt::ShiftModifier);
}

QString PDFAppEditContentEyedropperTool::getColorText(const PDFContentEyedropper::PickedColor& color)
{
    using Helper = PDFAppEditContentEyedropperHelper;

    const std::vector<PDFReal>& components = color.value.color.components;
    QStringList values;
    const bool isDevice = color.family == "DeviceGray" || color.family == "DeviceRGB" || color.family == "DeviceCMYK";
    for (const PDFReal component : components)
    {
        // A component of a device space in percent, as the card Fill and stroke shows it (owner 2026-12-04: one decimal,
        // no trailing zero); another space (a tint, Lab, ICC) keeps its own numbers
        values << (isDevice ? PDFAppEditContentCardTools::formatReal(component * 100.0, 1) : Helper::formatComponent(component));
    }

    // A device color: "DeviceRGB · 100 / 0 / 0 %"
    if (isDevice)
    {
        return tr("%1 · %2").arg(QString::fromLatin1(color.family), tr("%1 %").arg(values.join(QStringLiteral(" / "))));
    }

    // The frame -eyedropper: "PANTONE 286 C · 0.85"
    if (!color.colorant.isEmpty())
    {
        return tr("%1 · %2").arg(QString::fromLatin1(color.colorant), values.join(QLatin1Char(' ')));
    }

    if (!color.family.isEmpty())
    {
        return tr("%1 · %2").arg(QString::fromLatin1(color.family), values.join(QLatin1Char(' ')));
    }

    return values.join(QLatin1Char(' '));
}

QString PDFAppEditContentEyedropperTool::getLabel(const std::optional<PDFContentEyedropper::PickedColor>& color, bool isStroke)
{
    if (!color)
    {
        return tr("No color");
    }

    if (!color->isPainted)
    {
        return isStroke ? tr("No stroke") : tr("No fill");
    }

    const QString part = isStroke ? tr("Stroke") : tr("Fill");
    if (color->value.color.isPattern())
    {
        return tr("%1 · Pattern").arg(part);
    }
    return tr("%1 · %2").arg(part, getColorText(*color));
}

void PDFAppEditContentEyedropperTool::clearHover()
{
    m_hoverNode = PDFContentNodeReference();
    m_hoverBox = QRectF();
    m_pointerLabel.clear();
    m_hasHoverPoint = false;
}

void PDFAppEditContentEyedropperTool::updateHover(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers)
{
    PDFAppEditContentContext* context = getContext();
    PDFAppEditContentScene* scene = context ? context->getScene() : nullptr;
    const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();

    m_hoverPoint = scenePoint;
    m_hasHoverPoint = true;

    // The topmost object under the pointer (a locked one too: its color is only read)
    PDFContentNodeReference node;
    if (scene && container)
    {
        const std::vector<PDFContentNodeReference> nodes = scene->getNodesAt(scenePoint, PDFAppEditContentSnapService::SNAP_TOLERANCE * scene->getPixelSize(), true);
        if (!nodes.empty())
        {
            node = nodes.front();
        }
    }

    QRectF box;
    QString label;
    if (node.isValid() && node.container == container->getKey())
    {
        const bool isStroke = isTakingStroke(modifiers);
        box = PDFAppEditContentGeometryHelper::getPageBoundingBox(context, node);
        label = getLabel(PDFContentEyedropper::getPaintColor(*container, node.node, isStroke, nullptr), isStroke);
    }
    else
    {
        node = PDFContentNodeReference();
    }

    if (node != m_hoverNode || box != m_hoverBox || label != m_pointerLabel)
    {
        m_hoverNode = node;
        m_hoverBox = box;
        m_pointerLabel = label;
        update();
    }
}

void PDFAppEditContentEyedropperTool::showNotice(const QString& text)
{
    if (PDFAppEditContentContext* context = getContext())
    {
        PDFAppEditContentNoticeRequest notice;
        notice.id = QLatin1String(NOTICE_ID);
        notice.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        notice.severity = PDFAppEditContentNoticeRequest::Severity::Information;
        notice.text = text;
        context->showNotice(notice);
    }
}

void PDFAppEditContentEyedropperTool::pick(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers)
{
    updateHover(scenePoint, modifiers);

    PDFAppEditContentContext* context = getContext();
    const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
    if (!context || !container || !m_hoverNode.isValid())
    {
        return;
    }

    const bool isStroke = isTakingStroke(modifiers);
    QString errorText;
    const std::optional<PDFContentEyedropper::PickedColor> color = PDFContentEyedropper::getPaintColor(*container, m_hoverNode.node, isStroke, &errorText);
    if (!color)
    {
        showNotice(tr("The object has no fill or stroke color. Click a path or a text."));
        return;
    }

    if (!color->isPainted)
    {
        showNotice(isStroke ? tr("The object paints no stroke, so it has no stroke color to take. Click an object with a stroke.")
                            : tr("The object paints no fill, so it has no fill color to take. Click an object with a fill."));
        return;
    }

    if (color->value.color.isPattern())
    {
        showNotice(tr("A pattern or a shading has no single color, the eyedropper takes plain colors only. Click an object of a plain color."));
        return;
    }

    if (m_isNextShapeTarget)
    {
        // The next shape keeps a device color (PDFAppEditContentOptions::NEXT_SHAPE_FILL_COLOR): a device color as it
        // is, another one as its display color in DeviceRGB
        PDFContentColorValue value = color->value.color;
        if (value.deviceSpace.isEmpty())
        {
            if (!color->displayColor.isValid())
            {
                showNotice(tr("The color of the object cannot be used for the next shape. Click an object of another color."));
                return;
            }
            value = PDFContentColorValue();
            value.deviceSpace = "DeviceRGB";
            for (const float component : { color->displayColor.redF(), color->displayColor.greenF(), color->displayColor.blueF() })
            {
                value.components.push_back(std::round(PDFReal(component) * 10000.0) / 10000.0);
            }
        }

        const QJsonValue json = PDFContentJson::writeColor(value);
        const QString text = QString::fromUtf8(QJsonDocument(json.toObject()).toJson(QJsonDocument::Compact));
        PDFAppEditContentOptions* options = context->getOptions();
        options->setValue(QLatin1String(m_isStrokeRow ? PDFAppEditContentOptions::NEXT_SHAPE_STROKE_COLOR : PDFAppEditContentOptions::NEXT_SHAPE_FILL_COLOR), text);
        if (isAlive())
        {
            options = getContext()->getOptions();
            options->setValue(QLatin1String(m_isStrokeRow ? PDFAppEditContentOptions::NEXT_SHAPE_STROKE : PDFAppEditContentOptions::NEXT_SHAPE_FILL), true);
        }
        return;
    }

    // The changeable selection gets the color into the row of the button, and the painting of the row on
    std::vector<PDFContentNodeReference> nodes = context->getChangeableSelection();
    if (nodes.empty())
    {
        showNotice(tr("Nothing is selected to take the color. Select the objects, whose color you want to change, first."));
        return;
    }

    std::map<PDFContentStateProperty, PDFContentStateValue> properties;
    properties[m_isStrokeRow ? PDFContentStateProperty::StrokeColor : PDFContentStateProperty::FillColor] = color->value;
    PDFContentPaintSwitches switches;
    if (m_isStrokeRow)
    {
        switches.stroke = true;
    }
    else
    {
        switches.fill = true;
    }

    // The last call: the slots of the session may close the tool
    context->execute(PDFContentCommandFactory::createSetAppearance(std::move(nodes), std::move(properties), switches));
}

void PDFAppEditContentEyedropperTool::mousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    if (event->button() == Qt::LeftButton)
    {
        pick(scenePoint, event->modifiers());
    }
}

void PDFAppEditContentEyedropperTool::mouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    updateHover(scenePoint, event->modifiers());
}

void PDFAppEditContentEyedropperTool::modifiersChanged(Qt::KeyboardModifiers modifiers)
{
    // Shift changes the part the label names
    if (m_hasHoverPoint)
    {
        updateHover(m_hoverPoint, modifiers);
    }
}

bool PDFAppEditContentEyedropperTool::cancel()
{
    // Esc: back to the creation tool, whose next shape got the color; otherwise the controller returns to Select
    PDFAppEditContentToolController* controller = getController();
    if (!m_returnToolId.isEmpty() && controller && controller->getTool(m_returnToolId))
    {
        // The last call: activateTool deactivates this tool and emits
        return controller->activateTool(m_returnToolId);
    }
    return false;
}

QString PDFAppEditContentEyedropperTool::getStatusText() const
{
    // The frame -eyedropper; the stroke variant mirrors it (coordinator, item 13)
    return m_isStrokeRow ? tr("Eyedropper for the stroke: click an object to take its stroke color · Shift+click takes its fill color · Esc finishes")
                         : tr("Eyedropper for the fill: click an object to take its fill color · Shift+click takes its stroke color · Esc finishes");
}

QString PDFAppEditContentEyedropperTool::getModeLabel() const
{
    return m_isStrokeRow ? tr("Eyedropper · stroke color") : tr("Eyedropper · fill color");
}

QString PDFAppEditContentEyedropperTool::getModeIconName() const
{
    // The pill of the frame -eyedropper: icon/eyedropper
    return QStringLiteral("eyedropper");
}

PDFAppEditContentToolSelectionInfo PDFAppEditContentEyedropperTool::getSelectionInfo() const
{
    // The selection is described by the card itself (the frame -eyedropper); the next shape has no object to describe
    PDFAppEditContentToolSelectionInfo info;
    if (m_isNextShapeTarget)
    {
        info.badge = tr("New");
        info.title = tr("Appearance of the next shape");
        info.subtitle = getModeLabel();
        info.note = m_isStrokeRow ? tr("The color the eyedropper takes becomes the stroke of the next shape. Esc returns to the shape tool.")
                                  : tr("The color the eyedropper takes becomes the fill of the next shape. Esc returns to the shape tool.");
    }
    return info;
}

QCursor PDFAppEditContentEyedropperTool::getCursor(const QPointF& scenePoint) const
{
    Q_UNUSED(scenePoint);
    return QCursor(Qt::CrossCursor);
}

void PDFAppEditContentEyedropperTool::paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const
{
    using Helper = PDFAppEditContentEyedropperHelper;
    Q_UNUSED(paintContext);

    if (m_hoverBox.isNull())
    {
        return;
    }

    // The hover outline: 1 px bg/accent, no fill (the painter state is the caller's)
    QPen pen(Helper::getColor(PDFThemeColors::BgAccent));
    pen.setCosmetic(true);
    pen.setWidthF(1.0);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(m_hoverBox);

    if (m_pointerLabel.isEmpty())
    {
        return;
    }

    // The pointer label in the coordinates of the device (the view flips and turns the scene): 6 px right of the
    // outline, its top 2 px above the top of the outline
    const QRectF device = painter->worldTransform().mapRect(m_hoverBox);
    PDFPainterStateGuard guard(painter);
    painter->resetTransform();
    painter->setRenderHint(QPainter::Antialiasing, true);
    const QSizeF size = Helper::getLabelSize(m_pointerLabel);
    const QRectF label(QPointF(device.right() + Helper::LABEL_GAP, device.top() - Helper::LABEL_RISE), size);
    painter->setPen(Qt::NoPen);
    painter->setBrush(Helper::getColor(PDFThemeColors::BgAccent));
    painter->drawRoundedRect(label, Helper::LABEL_RADIUS, Helper::LABEL_RADIUS);
    painter->setFont(Helper::getLabelFont());
    painter->setPen(Helper::getColor(PDFThemeColors::IconOnAccent));
    painter->drawText(label, Qt::AlignCenter, m_pointerLabel);
}

QRectF PDFAppEditContentEyedropperTool::getPreviewRectangle(qreal pixelSize) const
{
    using Helper = PDFAppEditContentEyedropperHelper;

    if (m_hoverBox.isNull())
    {
        return QRectF();
    }

    // The outline (a pixel around it for the antialiasing) and the label beside it in any direction of the view (it
    // is placed in the coordinates of the device: the view may flip or turn the scene)
    const QSizeF size = m_pointerLabel.isEmpty() ? QSizeF() : Helper::getLabelSize(m_pointerLabel);
    const qreal margin = (std::max(size.width(), size.height()) + Helper::LABEL_GAP + Helper::LABEL_RISE + 2.0) * pixelSize;
    return m_hoverBox.adjusted(-margin, -margin, margin, margin);
}

void PDFAppEditContentEyedropperTool::modelChanged(const PDFContentChange& change)
{
    // The object under the pointer changed or is gone: its outline and its label are read again at the next move
    const bool isRemoved = std::find(change.removedNodes.cbegin(), change.removedNodes.cend(), m_hoverNode) != change.removedNodes.cend();
    const bool isChanged = std::find(change.changedNodes.cbegin(), change.changedNodes.cend(), m_hoverNode) != change.changedNodes.cend();
    if (m_hoverNode.isValid() && (isRemoved || isChanged))
    {
        clearHover();
        update();
    }
}

// ---------------------------------------------------------------- the entries

/// The entry of the eyedropper (a mode: no button, no key)
class PDFAppEditContentEyedropperToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentEyedropperToolEntry)

public:
    PDFAppEditContentEyedropperToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::EYEDROPPER, .place = Place::Mode, .order = 900,
                                              .translate = &PDFAppEditContentEyedropperToolEntry::tr,
                                              .title = QT_TR_NOOP("Eyedropper"),
                                              .description = QT_TR_NOOP("Takes the fill or the stroke color of an object") })
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentEyedropperTool>(context); }

    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        // The next shape: the cards of the creation tools (the frames -new-shape, -menus-shape); the selection: every
        // card of the selection (the frame -eyedropper)
        if (PDFAppEditContentEyedropperTools::isNextShapeTarget(context))
        {
            return { QLatin1String(PDFAppEditContentCardIds::SELECTION), QLatin1String(PDFAppEditContentCardIds::FILL_AND_STROKE),
                     QLatin1String(PDFAppEditContentCardIds::TRANSPARENCY), QLatin1String(PDFAppEditContentCardIds::ARRANGE) };
        }
        return QStringList();
    }
};

/// Unite, Subtract, Intersect, Exclude (PathOperation with the key object of the selection)
class PDFAppEditContentPathOperationEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentPathOperationEntry)

public:
    using Operation = PDFContentPathOperations::Operation;

    PDFAppEditContentPathOperationEntry(Operation operation, PDFAppEditContentActionDescriptor descriptor) :
        PDFAppEditContentDescribedActionEntry(std::move(descriptor)),
        m_operation(operation)
    {
    }

    /// The four entries in the order of the frame -path-operations (the row of the card Arrange; no menu, no key)
    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        using D = PDFAppEditContentActionDescriptor;
        const PDFAppEditContentTranslateFunction translate = &PDFAppEditContentPathOperationEntry::tr;

        registry->addAction(std::make_unique<PDFAppEditContentPathOperationEntry>(Operation::Unite, D{
            .id = PDFAppEditContentActionIds::PATH_UNITE, .translate = translate, .title = QT_TR_NOOP("Unite"), .iconName = "path-union" }));
        registry->addAction(std::make_unique<PDFAppEditContentPathOperationEntry>(Operation::Subtract, D{
            .id = PDFAppEditContentActionIds::PATH_SUBTRACT, .translate = translate, .title = QT_TR_NOOP("Subtract"), .iconName = "path-subtract" }));
        registry->addAction(std::make_unique<PDFAppEditContentPathOperationEntry>(Operation::Intersect, D{
            .id = PDFAppEditContentActionIds::PATH_INTERSECT, .translate = translate, .title = QT_TR_NOOP("Intersect"), .iconName = "path-intersect" }));
        registry->addAction(std::make_unique<PDFAppEditContentPathOperationEntry>(Operation::Exclude, D{
            .id = PDFAppEditContentActionIds::PATH_EXCLUDE, .translate = translate, .title = QT_TR_NOOP("Exclude"), .iconName = "path-exclude" }));
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentEyedropperTools::getPathOperationsDisabledReason(context).isEmpty();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // The nodes at the moment the user acts: the changeable selection; the key object is the key node of the
        // selection (the last selected one), when it may be changed, else the last changeable node (as Arrange)
        std::vector<PDFContentNodeReference> nodes = context->getChangeableSelection();
        if (nodes.size() < 2)
        {
            return;
        }

        PDFContentNodeReference key = context->getSelection()->getKeyNode();
        auto it = std::find(nodes.begin(), nodes.end(), key);
        if (it == nodes.end())
        {
            it = std::prev(nodes.end());
            key = *it;
        }
        nodes.erase(it);

        // The last call: the slots of the session may close the tool
        context->execute(PDFContentPathCommands::createPathOperation(m_operation, key, std::move(nodes)));
    }

private:
    Operation m_operation;
};

// ---------------------------------------------------------------- PDFAppEditContentEyedropperTools

void PDFAppEditContentEyedropperTools::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addTool(std::make_unique<PDFAppEditContentEyedropperToolEntry>());
    PDFAppEditContentPathOperationEntry::registerAll(registry);
}

bool PDFAppEditContentEyedropperTools::isPathOperation(const QString& actionId)
{
    using Ids = PDFAppEditContentActionIds;
    return actionId == QLatin1String(Ids::PATH_UNITE) || actionId == QLatin1String(Ids::PATH_SUBTRACT) ||
           actionId == QLatin1String(Ids::PATH_INTERSECT) || actionId == QLatin1String(Ids::PATH_EXCLUDE);
}

QString PDFAppEditContentEyedropperTools::getPathOperationsDisabledReason(const PDFAppEditContentContext* context)
{
    if (!context || !context->isEditingAllowed())
    {
        return tr("The page cannot be changed now. Turn Preview off, or wait until the page is loaded.");
    }

    const PDFContentContainerPointer container = context->getContainer();
    const std::vector<PDFContentNodeReference> nodes = context->getChangeableSelection();
    if (!container || nodes.size() < 2)
    {
        return tr("Path operations combine two or more paths. Select at least two paths.");
    }

    if (nodes.size() > PDFContentPathOperations::MAXIMUM_OPERANDS)
    {
        return tr("Path operations combine at most %Ln path(s). Select fewer paths.", nullptr, int(PDFContentPathOperations::MAXIMUM_OPERANDS));
    }

    for (const PDFContentNodeReference& reference : nodes)
    {
        const PDFContentNodePointer node = container->getNode(reference.node);
        if (!node || node->getKind() != PDFContentNodeKind::Path)
        {
            return tr("Path operations combine paths only. Leave the other objects out of the selection, or convert a text to paths first.");
        }

        const PDFContentNode::Data& data = node->getData();
        if (data.hasClipEffect || data.paint.clip != PDFContentPathPaint::Clip::None)
        {
            return tr("A clipping path or a path, which clips, cannot be combined. Leave it out of the selection.");
        }

        if (!data.paint.fill && !data.paint.stroke)
        {
            return tr("A path, which paints nothing, cannot be combined. Switch its fill or its stroke on first.");
        }

        // An operand, which encloses no area (a line, a point), is refused by the operation: the row says so before
        // (the same text as the core; one pass over the segments of the path)
        if (!PDFContentPathOperations::hasArea(data.path))
        {
            return PDFContentPathOperations::getWithoutAreaText();
        }
    }

    return QString();
}

bool PDFAppEditContentEyedropperTools::isNextShapeTarget(const PDFAppEditContentContext* context)
{
    const PDFAppEditContentEyedropperTool* tool = PDFAppEditContentEyedropperHelper::getActiveTool(context);
    return tool && tool->isNextShapeTarget();
}

QString PDFAppEditContentEyedropperTools::getActiveRow(const PDFAppEditContentContext* context)
{
    const PDFAppEditContentEyedropperTool* tool = PDFAppEditContentEyedropperHelper::getActiveTool(context);
    if (!tool)
    {
        return QString();
    }
    return QLatin1String(tool->isStrokeRow() ? PDFAppEditContentEyedropperTool::ROW_STROKE : PDFAppEditContentEyedropperTool::ROW_FILL);
}

}   // namespace pdf
