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

// Edit Content: the tool Shading (the head of pdfappeditcontenttools_shading.h).

#include "pdfappeditcontenttools_shading.h"

#include "pdfappeditcontentcards_color.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"

#include "pdfcontentcommands.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontenteditsession.h"
#include "pdfpainterutils.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Helpers of the tool Shading (static functions only)
class PDFAppEditContentShadingToolsHelper
{
public:
    PDFAppEditContentShadingToolsHelper() = delete;

    static constexpr qreal STOP_SIZE = 12.0;            ///< A color stop: 12 x 12 with a 2 px white ring (the frame -shading)
    static constexpr qreal RADIUS_SIZE = 7.0;           ///< The handle of a radius (the look of a node mark)
    static constexpr qreal HIT_DISTANCE = 7.0;          ///< Pixels of the screen
    static constexpr int SWATCH_PIECE_SAMPLES = 8;      ///< The colors of a piece in the picture of a swatch (its exponent)
    static constexpr PDFReal END_GAP = 0.001;           ///< The least distance of a dragged stop between from an end point (an offset)

    static QColor getThemeColor(PDFThemeColors::Color color) { return PDFThemeManager::getInstance()->getColor(color); }

    static constexpr qreal FOCUS_RING_SIZE = 20.0;      ///< The ring of the handle the keyboard moves (pixels)

    static qreal distance(const QPointF& left, const QPointF& right) { return std::hypot(left.x() - right.x(), left.y() - right.y()); }

    /// A direction of the screen as a unit vector of the scene (the view flips and rotates the page); \p fallback
    /// without a view (the tool Select moves an object the same way)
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

    static qreal getPixelSize(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentScene* scene = context ? context->getScene() : nullptr;
        return scene ? scene->getPixelSize() : 1.0;
    }

    /// The place of a handle is taken: it lies in the hit area of a handle of the frame (within \p frameReach along
    /// both axes) or within \p reach of a handle placed before it
    static bool isPlaceTaken(const QPointF& point, const std::vector<QPointF>& frameHandles, qreal frameReach, const std::vector<QPointF>& placed, qreal reach)
    {
        for (const QPointF& frameHandle : frameHandles)
        {
            if (qAbs(frameHandle.x() - point.x()) <= frameReach && qAbs(frameHandle.y() - point.y()) <= frameReach)
            {
                return true;
            }
        }
        for (const QPointF& other : placed)
        {
            if (distance(other, point) <= reach)
            {
                return true;
            }
        }
        return false;
    }

    /// The color of a piece at its parameter (ISO 32000-2, 7.10.3: C0 + t^N (C1 - C0))
    static std::vector<PDFReal> interpolate(const PDFContentShadingStop& from, const PDFContentShadingStop& to, PDFReal t)
    {
        std::vector<PDFReal> color = from.color;
        const PDFReal factor = std::pow(std::clamp(t, 0.0, 1.0), from.exponent > 0.0 ? from.exponent : 1.0);
        for (size_t i = 0; i < color.size() && i < to.color.size(); ++i)
        {
            color[i] = from.color[i] + factor * (to.color[i] - from.color[i]);
        }
        return color;
    }

    /// The circle of a radial shading as a path of the space of the shading
    static QPainterPath getCircle(const QPointF& center, qreal radius)
    {
        QPainterPath path;
        path.addEllipse(center, radius, radius);
        return path;
    }

    /// A mark of a handle of the size in pixels: a stop is a circle of its color with a white ring, a radius handle a
    /// white square with the accent border
    static void drawMark(QPainter* painter, const QPointF& scenePoint, qreal size, const std::optional<QColor>& stopColor)
    {
        PDFPainterStateGuard guard(painter);
        const QPointF center = painter->worldTransform().map(scenePoint);
        painter->setWorldTransform(QTransform());
        const QRectF rectangle(center.x() - size * 0.5, center.y() - size * 0.5, size, size);
        if (stopColor)
        {
            painter->setPen(QPen(getThemeColor(PDFThemeColors::BgSurface), 2.0));
            painter->setBrush(*stopColor);
            painter->drawEllipse(rectangle);
        }
        else
        {
            painter->setPen(QPen(getThemeColor(PDFThemeColors::BgAccent), 1.5));
            painter->setBrush(getThemeColor(PDFThemeColors::BgSurface));
            painter->drawRect(rectangle);
        }
    }
};

// ---------------------------------------------------------------- PDFAppEditContentShadingTarget

PDFObject PDFAppEditContentShadingTarget::getShadingObject(const PDFContentEditSession* session, const PDFContentNodeReference& node, bool* isStroking)
{
    *isStroking = false;
    const PDFContentContainerPointer container = session && node.isValid() ? session->getContainer(node.container) : PDFContentContainerPointer();
    const PDFContentNodePointer pointer = container ? container->getNode(node.node) : PDFContentNodePointer();
    if (!pointer)
    {
        return PDFObject();
    }

    switch (pointer->getKind())
    {
        case PDFContentNodeKind::Shading:
            // sh names a resource of the /Shading dictionary of its container
            return container->getResources().getObject(PDFContentResourceCategory::Shading, pointer->getData().resourceName);

        case PDFContentNodeKind::Path:
        case PDFContentNodeKind::TextObject:
        {
            // The fill first, then the stroke (a shading pattern: /PatternType 2 with its /Shading)
            for (const bool stroking : { false, true })
            {
                const PDFObject pattern = PDFContentPatterns::getPatternOfNode(session, node.container, node.node, stroking);
                const std::optional<PDFContentPatternInfo> info = pattern.isNull() ? std::nullopt : PDFContentPatterns::describe(session, pattern);
                if (!info || info->kind != PDFContentPatternInfo::Kind::Shading)
                {
                    continue;
                }

                const PDFObject dereferenced = session->getObject(pattern);
                const PDFDictionary* dictionary = dereferenced.isDictionary() ? dereferenced.getDictionary() : nullptr;
                if (dictionary)
                {
                    *isStroking = stroking;
                    return dictionary->get("Shading");
                }
            }
            return PDFObject();
        }

        default:
            break;
    }
    return PDFObject();
}

PDFAppEditContentShadingTarget PDFAppEditContentShadingTarget::read(const PDFAppEditContentContext* context, const PDFContentNodeReference& node)
{
    PDFAppEditContentShadingTarget target;
    const PDFContentEditSession* session = context ? context->getSession() : nullptr;
    bool isStroking = false;
    const PDFObject shading = getShadingObject(session, node, &isStroking);
    if (shading.isNull())
    {
        return target;
    }

    QString errorText;
    const std::optional<PDFContentShadingModel> model = PDFShadingWriter::read(session, shading, &errorText);
    if (!model)
    {
        return target;
    }

    target.node = node;
    target.isStroking = isStroking;
    target.model = *model;

    const PDFContentContainerPointer container = session->getContainer(node.container);
    if (const PDFContentNodePointer pointer = container ? container->getNode(node.node) : PDFContentNodePointer())
    {
        target.intent = PDFAppEditContentShadingModels::getNodeIntent(*pointer);
    }

    // The space of the shading to the container (the contract: the pattern space, or the user space at sh), then the
    // container to the page through the levels of the isolation (Qt maps row vectors: the first matrix acts first)
    const std::optional<QTransform> shadingToContainer = PDFShadingWriter::getShadingToContainerMatrix(session, node.container, node.node, isStroking);
    const std::optional<QTransform> containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*session, node.container, context->getIsolationPath());
    if (shadingToContainer && containerToPage)
    {
        const QTransform shadingToPage = *shadingToContainer * *containerToPage;
        if (shadingToPage.isInvertible())
        {
            target.shadingToPage = shadingToPage;
        }
    }
    return target;
}

PDFAppEditContentShadingTarget PDFAppEditContentShadingTarget::readSelection(const PDFAppEditContentContext* context)
{
    const std::vector<PDFContentNodeReference> nodes = context ? context->getChangeableSelection() : std::vector<PDFContentNodeReference>();
    return nodes.size() == 1 ? read(context, nodes.front()) : PDFAppEditContentShadingTarget();
}

bool PDFAppEditContentShadingTarget::execute(PDFAppEditContentContext* context, const PDFAppEditContentShadingTarget& target, const PDFContentShadingModel& model, quint64 mergeKey)
{
    if (!context || !target.isEditable())
    {
        return false;
    }

    // A model equal to the one of the document is no command (the core would refuse it as unchanged and a notice
    // would say so)
    if (PDFAppEditContentShadingModels::isEqual(model, target.model))
    {
        return true;
    }
    return context->execute(PDFContentGroupCommands::createEditShading(target.node, target.isStroking, model, mergeKey));
}

// ---------------------------------------------------------------- PDFAppEditContentShadingModels

QPointF PDFAppEditContentShadingModels::getStopPoint(const PDFContentShadingModel& model, size_t stop)
{
    const PDFReal offset = stop < model.stops.size() ? model.stops[stop].offset : 0.0;
    return model.start + (model.end - model.start) * offset;
}

QPointF PDFAppEditContentShadingModels::getRadiusPoint(const PDFContentShadingModel& model, bool isEnd)
{
    return isEnd ? model.end + QPointF(model.endRadius, 0.0) : model.start + QPointF(model.startRadius, 0.0);
}

PDFReal PDFAppEditContentShadingModels::getAxisOffset(const PDFContentShadingModel& model, const QPointF& point)
{
    const QPointF axis = model.end - model.start;
    const PDFReal lengthSquared = QPointF::dotProduct(axis, axis);
    return lengthSquared > 0.0 ? QPointF::dotProduct(point - model.start, axis) / lengthSquared : 0.0;
}

PDFContentShadingModel PDFAppEditContentShadingModels::withType(const PDFContentShadingModel& model, int shadingType)
{
    PDFContentShadingModel result = model;
    if (model.shadingType == shadingType || (shadingType != 2 && shadingType != 3))
    {
        return result;
    }

    result.shadingType = shadingType;
    if (shadingType == 3)
    {
        // Axial -> radial: the circles around the start, the end circle reaches the end point
        const QPointF axis = model.end - model.start;
        result.end = model.start;
        result.startRadius = 0.0;
        result.endRadius = std::hypot(axis.x(), axis.y());
    }
    else
    {
        // Radial -> axial: from the center of the end circle along x by the larger radius
        const PDFReal radius = std::max(model.startRadius, model.endRadius);
        result.start = model.end;
        result.end = model.end + QPointF(radius > 0.0 ? radius : 1.0, 0.0);
        result.startRadius = 0.0;
        result.endRadius = 0.0;
    }
    return result;
}

std::optional<PDFContentShadingModel> PDFAppEditContentShadingModels::withStopAdded(const PDFContentShadingModel& model)
{
    if (model.stops.size() < 2 || model.stops.size() >= PDFShadingWriter::MAXIMUM_STOPS)
    {
        return std::nullopt;
    }

    // The widest gap (the first of equal ones)
    size_t piece = 0;
    PDFReal widest = -1.0;
    for (size_t i = 0; i + 1 < model.stops.size(); ++i)
    {
        const PDFReal gap = model.stops[i + 1].offset - model.stops[i].offset;
        if (gap > widest)
        {
            widest = gap;
            piece = i;
        }
    }

    const PDFContentShadingStop& from = model.stops[piece];
    const PDFContentShadingStop& to = model.stops[piece + 1];
    PDFContentShadingStop stop;
    stop.offset = (from.offset + to.offset) * 0.5;
    stop.color = PDFAppEditContentShadingToolsHelper::interpolate(from, to, 0.5);
    stop.exponent = from.exponent;

    PDFContentShadingModel result = model;
    result.stops.insert(result.stops.begin() + std::ptrdiff_t(piece + 1), std::move(stop));
    return result;
}

std::optional<PDFContentShadingModel> PDFAppEditContentShadingModels::withStopRemoved(const PDFContentShadingModel& model, size_t stop)
{
    if (model.stops.size() <= 2 || stop >= model.stops.size())
    {
        return std::nullopt;
    }

    PDFContentShadingModel result = model;
    result.stops.erase(result.stops.begin() + std::ptrdiff_t(stop));
    result.stops.front().offset = 0.0;
    result.stops.back().offset = 1.0;
    return result;
}

std::optional<PDFContentShadingModel> PDFAppEditContentShadingModels::withSpace(const PDFContentEditSession* session, const PDFContentShadingModel& model,
                                                                                 const PDFContentColorSpace& space, RenderingIntent intent, QString* errorText)
{
    PDFContentShadingModel result = model;
    result.space = space;
    for (PDFContentShadingStop& stop : result.stops)
    {
        PDFContentColor source;
        source.space = model.space;
        source.components = stop.color;
        const std::optional<PDFContentColor> converted = PDFContentColorConverter::convert(session, source, space, intent, errorText);
        if (!converted)
        {
            return std::nullopt;
        }
        stop.color = converted->components;
    }
    return result;
}

QColor PDFAppEditContentShadingModels::getDisplayColor(const PDFContentEditSession* session, const PDFContentShadingModel& model, size_t stop, RenderingIntent intent)
{
    if (stop >= model.stops.size())
    {
        return QColor();
    }

    PDFContentColor color;
    color.space = model.space;
    color.components = model.stops[stop].color;
    return PDFContentColorSpaces::getDisplayColor(session, color, intent);
}

QString PDFAppEditContentShadingModels::getComponentsText(const PDFContentShadingStop& stop)
{
    QStringList texts;
    const QLocale locale = PDFAppLocale::getUiLocale();
    for (const PDFReal value : stop.color)
    {
        texts << locale.toString(value, 'f', 2);
    }
    return texts.join(QStringLiteral(" · "));
}

QPixmap PDFAppEditContentShadingModels::createSwatch(const PDFContentEditSession* session, const PDFContentShadingModel& model, RenderingIntent intent, const QSize& size, qreal devicePixelRatio)
{
    using H = PDFAppEditContentShadingToolsHelper;
    if (!model.isEditable || (!model.isAxial() && !model.isRadial()) || model.stops.size() < 2 || size.isEmpty())
    {
        return QPixmap();
    }

    const qreal ratio = devicePixelRatio > 0.0 ? devicePixelRatio : 1.0;
    QPixmap pixmap(QSize(qRound(size.width() * ratio), qRound(size.height() * ratio)));
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);

    const QRectF rectangle(QPointF(0.0, 0.0), QSizeF(size));
    QGradient* gradient = nullptr;
    QLinearGradient linear(rectangle.left(), rectangle.center().y(), rectangle.right(), rectangle.center().y());
    QRadialGradient radial(rectangle.center(), std::min(rectangle.width(), rectangle.height()) * 0.5);
    gradient = model.isRadial() ? static_cast<QGradient*>(&radial) : static_cast<QGradient*>(&linear);

    // Each piece sampled by its exponent; a hard edge (two stops at one offset) keeps both colors a hair apart
    PDFReal lastPosition = -1.0;
    for (size_t i = 0; i + 1 < model.stops.size(); ++i)
    {
        const PDFContentShadingStop& from = model.stops[i];
        const PDFContentShadingStop& to = model.stops[i + 1];
        for (int sample = 0; sample <= H::SWATCH_PIECE_SAMPLES; ++sample)
        {
            const PDFReal t = PDFReal(sample) / PDFReal(H::SWATCH_PIECE_SAMPLES);
            PDFReal position = std::clamp(from.offset + t * (to.offset - from.offset), 0.0, 1.0);
            if (position <= lastPosition)
            {
                position = std::min(1.0, lastPosition + 1e-6);
            }
            lastPosition = position;

            PDFContentColor color;
            color.space = model.space;
            color.components = H::interpolate(from, to, t);
            gradient->setColorAt(position, PDFContentColorSpaces::getDisplayColor(session, color, intent));
        }
    }

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(*gradient);
    painter.drawRect(rectangle);
    painter.end();
    return pixmap;
}

RenderingIntent PDFAppEditContentShadingModels::getIntent(const QByteArray& name)
{
    if (name == "AbsoluteColorimetric")
    {
        return RenderingIntent::AbsoluteColorimetric;
    }
    if (name == "Saturation")
    {
        return RenderingIntent::Saturation;
    }
    if (name == "Perceptual")
    {
        return RenderingIntent::Perceptual;
    }
    return RenderingIntent::RelativeColorimetric;
}

RenderingIntent PDFAppEditContentShadingModels::getNodeIntent(const PDFContentNode& node)
{
    return getIntent(PDFAppEditContentColorCards::getNodeIntent(node));
}

bool PDFAppEditContentShadingModels::isEqual(const PDFContentShadingModel& left, const PDFContentShadingModel& right)
{
    return left.shadingType == right.shadingType && left.isEditable == right.isEditable && left.isExact == right.isExact && left.start == right.start &&
           left.end == right.end && left.startRadius == right.startRadius && left.endRadius == right.endRadius && left.isExtendedBefore == right.isExtendedBefore &&
           left.isExtendedAfter == right.isExtendedAfter && left.space.isEqual(right.space) && left.stops == right.stops;
}

// ---------------------------------------------------------------- PDFAppEditContentShadingTool

PDFAppEditContentShadingTool::PDFAppEditContentShadingTool(PDFAppEditContentContext* context) :
    PDFAppEditContentTool(context)
{
}

PDFAppEditContentShadingTool::~PDFAppEditContentShadingTool() = default;

void PDFAppEditContentShadingTool::activate(const PDFAppEditContentToolRequest& request)
{
    // Another object: the focus of the keyboard is not of its handles
    if (request.target != m_node)
    {
        m_focusedHandle.reset();
    }
    m_node = request.target;
    if (!loadTarget())
    {
        // Nothing to edit (a mesh, a node without a shading): the mode ends from the event loop
        getController()->requestToolEnd(this);
    }
    update();
}

void PDFAppEditContentShadingTool::deactivate()
{
    endDrag();
    m_focusedHandle.reset();
    m_node = PDFContentNodeReference();
    m_target = PDFAppEditContentShadingTarget();
    m_model = PDFContentShadingModel();
}

void PDFAppEditContentShadingTool::endDrag()
{
    m_isPressed = false;
    m_isDragged = false;
    m_dragHandle.reset();
    m_model = m_target.model;
    endSnap();
}

bool PDFAppEditContentShadingTool::loadTarget()
{
    // A new version of the shading (an own edit, an undo, a redo, another command): a drag over the old one ends here
    m_target = m_node.isValid() ? PDFAppEditContentShadingTarget::read(getContext(), m_node) : PDFAppEditContentShadingTarget();
    endDrag();

    // The focused handle stays while it exists (a removed stop takes the focus with it)
    if (m_focusedHandle && *m_focusedHandle >= getHandles().size())
    {
        m_focusedHandle.reset();
    }
    return m_target.hasHandles();
}

std::vector<PDFAppEditContentShadingTool::Handle> PDFAppEditContentShadingTool::getHandles() const
{
    using Models = PDFAppEditContentShadingModels;

    std::vector<Handle> handles;
    if (!m_target.hasHandles())
    {
        return handles;
    }

    const QTransform& matrix = *m_target.shadingToPage;
    for (size_t i = 0; i < m_model.stops.size(); ++i)
    {
        const QPointF point = matrix.map(Models::getStopPoint(m_model, i));
        handles.push_back(Handle{ Handle::Kind::Stop, i, point, point, true });
    }
    if (m_model.isRadial())
    {
        // A radius 0 is not drawn nor hit: its handle would lie on the center (the card or the keyboard sets it)
        const QPointF startPoint = matrix.map(Models::getRadiusPoint(m_model, false));
        const QPointF endPoint = matrix.map(Models::getRadiusPoint(m_model, true));
        handles.push_back(Handle{ Handle::Kind::StartRadius, 0, startPoint, startPoint, m_model.startRadius > 0.0 });
        handles.push_back(Handle{ Handle::Kind::EndRadius, 0, endPoint, endPoint, m_model.endRadius > 0.0 });
    }
    placeHandles(&handles);
    return handles;
}

void PDFAppEditContentShadingTool::placeHandles(std::vector<Handle>* handles) const
{
    using H = PDFAppEditContentShadingToolsHelper;

    // The handles of the frame of the selection, which a press hits first (decision 8 of the last fixes of stage E4)
    const PDFAppEditContentContext* context = getContext();
    const PDFAppEditContentScene* scene = context ? context->getScene() : nullptr;
    const qreal pixelSize = H::getPixelSize(context);
    const std::vector<QPointF> frameHandles = scene && scene->getSelectionItem() ? scene->getSelectionItem()->getHandlePoints(pixelSize) : std::vector<QPointF>();
    const qreal frameReach = PDFAppEditContentSelectionItem::HANDLE_REACH * pixelSize;
    const qreal reach = H::HIT_DISTANCE * pixelSize;

    // The direction of the inside: a stop toward the middle of the axis, a radius handle toward its center; an axis
    // without a length (the two centers of a radial shading at one point): -y of the space of the shading
    const QTransform& matrix = *m_target.shadingToPage;
    const QPointF start = matrix.map(m_model.start);
    const QPointF end = matrix.map(m_model.end);
    const QPointF middle = (start + end) * 0.5;
    const QPointF down = matrix.map(QPointF(0.0, -1.0)) - matrix.map(QPointF(0.0, 0.0));
    std::vector<QPointF> placed;
    for (Handle& handle : *handles)
    {
        if (!handle.isShown)
        {
            continue;
        }

        QPointF direction;
        switch (handle.kind)
        {
            case Handle::Kind::Stop:
                direction = H::distance(middle, handle.point) > reach * 1e-3 ? middle - handle.point : end - start;
                break;
            case Handle::Kind::StartRadius:
                direction = start - handle.point;
                break;
            case Handle::Kind::EndRadius:
                direction = end - handle.point;
                break;
        }
        if (H::distance(direction, QPointF()) <= reach * 1e-3)
        {
            direction = down;
        }
        const qreal length = H::distance(direction, QPointF());
        direction = length > 0.0 ? direction / length : QPointF(0.0, -1.0);

        // Step by step, while the place is taken by a handle of the frame or by a handle placed before (a bounded
        // number of steps; the last step stays)
        QPointF shown = handle.point;
        for (int step = 1; step <= MAXIMUM_DISPLACEMENTS && H::isPlaceTaken(shown, frameHandles, frameReach, placed, reach); ++step)
        {
            shown = handle.point + direction * (DISPLACEMENT_PIXELS * step * pixelSize);
        }
        handle.shownPoint = shown;
        placed.push_back(shown);
    }
}

std::optional<PDFAppEditContentShadingTool::Handle> PDFAppEditContentShadingTool::hitTest(const QPointF& scenePoint) const
{
    using H = PDFAppEditContentShadingToolsHelper;
    const qreal tolerance = H::HIT_DISTANCE * H::getPixelSize(getContext());

    // From the last handle: a later one is drawn over an earlier one; a handle is hit where it is drawn (its shown
    // point), a handle, which is not shown (a radius 0), never
    const std::vector<Handle> handles = getHandles();
    for (auto it = handles.crbegin(); it != handles.crend(); ++it)
    {
        if (it->isShown && H::distance(it->shownPoint, scenePoint) <= tolerance)
        {
            return *it;
        }
    }
    return std::nullopt;
}

PDFContentShadingModel PDFAppEditContentShadingTool::getDraggedModel(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers)
{
    // scenePoint: the new true point of the dragged handle (a drag: its point moved by the move of the pointer)
    using Models = PDFAppEditContentShadingModels;

    PDFContentShadingModel model = m_target.model;
    if (!m_dragHandle || !m_target.hasHandles())
    {
        return model;
    }

    const QTransform pageToShading = m_target.shadingToPage->inverted();
    const size_t last = model.stops.empty() ? 0 : model.stops.size() - 1;
    switch (m_dragHandle->kind)
    {
        case Handle::Kind::Stop:
        {
            const size_t stop = m_dragHandle->stop;
            if (stop == 0 || stop == last)
            {
                // An end point: a point of the page, which snaps (not to the object itself)
                const QPointF point = pageToShading.map(snapPoint(scenePoint, modifiers, { m_target.node }));
                (stop == 0 ? model.start : model.end) = point;
            }
            else if (stop < model.stops.size())
            {
                // A stop between: projected onto the axis, between its neighbors (the order of the stops stays), and
                // never at an end point (two stops at 0 or at 1 are no shading - contract 10)
                using H = PDFAppEditContentShadingToolsHelper;
                const PDFReal lower = stop == 1 ? std::max(model.stops[0].offset, H::END_GAP) : model.stops[stop - 1].offset;
                const PDFReal upper = stop + 1 == last ? std::min(model.stops[last].offset, 1.0 - H::END_GAP) : model.stops[stop + 1].offset;
                const PDFReal offset = Models::getAxisOffset(model, pageToShading.map(scenePoint));
                model.stops[stop].offset = std::clamp(offset, lower, std::max(lower, upper));
            }
            break;
        }

        case Handle::Kind::StartRadius:
        case Handle::Kind::EndRadius:
        {
            const bool isEnd = m_dragHandle->kind == Handle::Kind::EndRadius;
            const QPointF point = pageToShading.map(scenePoint);
            const QPointF center = isEnd ? model.end : model.start;
            (isEnd ? model.endRadius : model.startRadius) = std::hypot(point.x() - center.x(), point.y() - center.y());
            break;
        }
    }
    return model;
}

void PDFAppEditContentShadingTool::mousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    if (event->button() != Qt::LeftButton || !m_target.hasHandles())
    {
        return;
    }

    m_dragHandle = hitTest(scenePoint);
    m_isPressed = m_dragHandle.has_value();
    m_isDragged = false;
    m_pressPoint = scenePoint;
    m_model = m_target.model;
    update();
}

void PDFAppEditContentShadingTool::mouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    using H = PDFAppEditContentShadingToolsHelper;
    if (!m_isPressed)
    {
        return;
    }

    m_isDragged = m_isDragged || H::distance(scenePoint, m_pressPoint) >= QApplication::startDragDistance() * H::getPixelSize(getContext());
    if (!m_isDragged || !m_dragHandle)
    {
        return;
    }

    // From the model of the press (no rounding error collects): the true point of the handle moved by the move of the
    // pointer (a displaced handle and the grab offset do not jump)
    m_model = getDraggedModel(m_dragHandle->point + (scenePoint - m_pressPoint), event->modifiers());
    update();
}

void PDFAppEditContentShadingTool::mouseRelease(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(scenePoint);
    if (event->button() != Qt::LeftButton || !m_isPressed)
    {
        return;
    }

    // One command at the release; the drag ends first (the model of the document is shown until the command is in)
    const bool isDragged = m_isDragged;
    const PDFContentShadingModel model = m_model;
    const PDFAppEditContentShadingTarget target = m_target;
    endDrag();
    if (!isDragged)
    {
        update();
        return;
    }

    m_isExecuting = true;
    PDFAppEditContentShadingTarget::execute(getContext(), target, model);
    if (!isAlive())
    {
        return;
    }
    m_isExecuting = false;

    // The object gets its own new shading (contract 10): the model is read again from the node
    if (!loadTarget())
    {
        getController()->requestToolEnd(this);
    }
    update();
}

bool PDFAppEditContentShadingTool::cancel()
{
    // Esc: the drag first (the handle goes back), then the focus of the keyboard leaves the handle
    if (m_isPressed)
    {
        endDrag();
        update();
        return true;
    }
    if (m_focusedHandle)
    {
        m_focusedHandle.reset();
        update();
        return true;
    }
    return false;
}

bool PDFAppEditContentShadingTool::focusNextHandle(bool isForward)
{
    const size_t count = getHandles().size();
    if (count == 0)
    {
        return false;
    }

    size_t next = 0;
    if (!m_focusedHandle)
    {
        next = isForward ? 0 : count - 1;
    }
    else if (isForward ? *m_focusedHandle + 1 >= count : *m_focusedHandle == 0)
    {
        // Past the last handle (before the first one): no wrap, the walk leaves the handles
        return false;
    }
    else
    {
        next = isForward ? *m_focusedHandle + 1 : *m_focusedHandle - 1;
    }
    m_focusedHandle = next;
    update();
    return true;
}

quint64 PDFAppEditContentShadingTool::getMergeKey(size_t handle)
{
    // One key per handle (the bit 41 keeps the keys apart from the keys of other gestures)
    return (quint64(handle) << 4) | (quint64(1) << 41);
}

bool PDFAppEditContentShadingTool::moveFocusedHandle(const QPointF& pageDelta)
{
    const std::vector<Handle> handles = getHandles();
    if (m_isPressed || !m_focusedHandle || *m_focusedHandle >= handles.size())
    {
        return false;
    }

    // The rule of a drag without snapping (Alt): the handle at its point moved by the vector
    const size_t focused = *m_focusedHandle;
    m_dragHandle = handles[focused];
    const PDFContentShadingModel model = getDraggedModel(handles[focused].point + pageDelta, Qt::AltModifier);
    m_dragHandle.reset();
    const PDFAppEditContentShadingTarget target = m_target;

    m_isExecuting = true;
    PDFAppEditContentShadingTarget::execute(getContext(), target, model, getMergeKey(focused));
    if (!isAlive())
    {
        return true;
    }
    m_isExecuting = false;

    // The object has its own new shading (contract 10): read again, the focus stays on the handle
    loadTarget();
    update();
    return true;
}

bool PDFAppEditContentShadingTool::keyPress(QKeyEvent* event)
{
    using H = PDFAppEditContentShadingToolsHelper;
    if (!m_target.hasHandles())
    {
        return false;
    }

    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    switch (event->key())
    {
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            // The next / the previous handle (as the nodes of a path); during a drag the key is taken and does nothing;
            // past the last handle (before the first one) it is not taken: the view walks on to the next (the previous)
            // object of the page (decision 6 of the last fixes of stage E4)
            if (modifiers & ~Qt::ShiftModifier)
            {
                return false;
            }
            if (m_isPressed)
            {
                return true;
            }
            return focusNextHandle(event->key() == Qt::Key_Tab && !modifiers.testFlag(Qt::ShiftModifier));

        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        {
            // By 1 pt (Shift: 10 pt) in the directions of the screen, as the tool Select moves an object; without a
            // focused handle the key is not taken (the tool Select moves the object)
            if (!m_focusedHandle || m_isPressed || (modifiers & ~Qt::ShiftModifier))
            {
                return false;
            }
            const qreal step = modifiers.testFlag(Qt::ShiftModifier) ? 10.0 : 1.0;
            const PDFAppEditContentView* view = getContext()->getView();
            const QPointF right = H::getSceneDirection(view, QPointF(1.0, 0.0), QPointF(1.0, 0.0));
            const QPointF up = H::getSceneDirection(view, QPointF(0.0, -1.0), QPointF(0.0, 1.0));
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
            moveFocusedHandle(delta);
            return true;
        }

        default:
            break;
    }
    return false;
}

bool PDFAppEditContentShadingTool::isDragActive() const
{
    return m_isPressed;
}

QString PDFAppEditContentShadingTool::getStatusText() const
{
    if (!m_target.hasHandles())
    {
        return QString();
    }
    return m_model.isRadial() ? tr("Radial shading · drag a center, a radius or a color stop on the page") : tr("Axial shading · drag the end points or a color stop on the page");
}

QCursor PDFAppEditContentShadingTool::getCursor(const QPointF& scenePoint) const
{
    return QCursor(hitTest(scenePoint) ? Qt::SizeAllCursor : Qt::ArrowCursor);
}

QRectF PDFAppEditContentShadingTool::getPreviewRectangle(qreal pixelSize) const
{
    using Models = PDFAppEditContentShadingModels;
    if (!m_target.hasHandles())
    {
        return QRectF();
    }

    // The handles and the circles of the shown model and of the model of the document (a drag repaints both places)
    QRectF result;
    const QTransform& matrix = *m_target.shadingToPage;
    for (const PDFContentShadingModel* model : { &m_model, &m_target.model })
    {
        QPainterPath path;
        path.moveTo(model->start);
        path.lineTo(model->end);
        if (model->isRadial())
        {
            path.addPath(PDFAppEditContentShadingToolsHelper::getCircle(model->start, model->startRadius));
            path.addPath(PDFAppEditContentShadingToolsHelper::getCircle(model->end, model->endRadius));
            path.addRect(QRectF(Models::getRadiusPoint(*model, false), QSizeF(0.0, 0.0)));
            path.addRect(QRectF(Models::getRadiusPoint(*model, true), QSizeF(0.0, 0.0)));
        }
        const QRectF bounds = matrix.map(path).boundingRect();
        result = result.isNull() ? bounds : result.united(bounds);
    }
    // (the margin holds a displaced handle too)
    const qreal margin = (PDFAppEditContentShadingToolsHelper::STOP_SIZE + 4.0 + DISPLACEMENT_PIXELS * MAXIMUM_DISPLACEMENTS) * pixelSize;
    return result.adjusted(-margin, -margin, margin, margin);
}

void PDFAppEditContentShadingTool::paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const
{
    using H = PDFAppEditContentShadingToolsHelper;
    Q_UNUSED(paintContext);
    if (!m_target.hasHandles())
    {
        return;
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(Qt::NoBrush);
    const QTransform& matrix = *m_target.shadingToPage;
    const QPointF start = matrix.map(m_model.start);
    const QPointF end = matrix.map(m_model.end);

    // The circles of a radial shading (1 px accent)
    QPen accent(H::getThemeColor(PDFThemeColors::BgAccent));
    accent.setCosmetic(true);
    accent.setWidthF(1.0);
    if (m_model.isRadial())
    {
        painter->setPen(accent);
        painter->drawPath(matrix.map(H::getCircle(m_model.start, m_model.startRadius)));
        painter->drawPath(matrix.map(H::getCircle(m_model.end, m_model.endRadius)));
    }

    // The axis: a 3 px white line under a 1 px accent line (the frame -shading)
    QPen under(H::getThemeColor(PDFThemeColors::BgSurface));
    under.setCosmetic(true);
    under.setWidthF(3.0);
    painter->setPen(under);
    painter->drawLine(start, end);
    painter->setPen(accent);
    painter->drawLine(start, end);

    // The handles: the stops in their colors, the radii as squares; the handle of the keyboard has a 2 px accent ring
    // (also a handle, which is not shown: the radius 0 on its center). A displaced handle has a thin line to its true
    // point (decision 8 of the last fixes of stage E4).
    const std::vector<Handle> handles = getHandles();
    for (const Handle& handle : handles)
    {
        if (handle.isShown && handle.shownPoint != handle.point)
        {
            painter->setPen(accent);
            painter->drawLine(handle.shownPoint, handle.point);
        }
    }
    if (m_focusedHandle && *m_focusedHandle < handles.size())
    {
        PDFPainterStateGuard ringGuard(painter);
        const Handle& focused = handles[*m_focusedHandle];
        const QPointF center = painter->worldTransform().map(focused.isShown ? focused.shownPoint : focused.point);
        painter->setWorldTransform(QTransform());
        QPen ring(H::getThemeColor(PDFThemeColors::BgAccent));
        ring.setWidthF(2.0);
        painter->setPen(ring);
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(center, H::FOCUS_RING_SIZE * 0.5, H::FOCUS_RING_SIZE * 0.5);
    }
    for (const Handle& handle : handles)
    {
        if (!handle.isShown)
        {
            continue;
        }
        if (handle.kind == Handle::Kind::Stop)
        {
            H::drawMark(painter, handle.shownPoint, H::STOP_SIZE, PDFAppEditContentShadingModels::getDisplayColor(getContext()->getSession(), m_model, handle.stop, m_target.intent));
        }
        else
        {
            H::drawMark(painter, handle.shownPoint, H::RADIUS_SIZE, std::nullopt);
        }
    }
}

void PDFAppEditContentShadingTool::modelChanged(const PDFContentChange& change)
{
    Q_UNUSED(change);
    if (m_isExecuting || !m_node.isValid())
    {
        return;
    }

    // Undo, another command: the shading is read again (a drag in progress ends without a command). The object is gone
    // or has no editable shading any more: the mode ends - from the event loop, never inside of the emission
    if (!loadTarget())
    {
        getController()->requestToolEnd(this);
    }
    update();
}

void PDFAppEditContentShadingTool::selectionChanged()
{
    // The selection is anything else than the object of the mode: the mode ends, so the canvas and the cards never
    // edit different objects
    const PDFAppEditContentSelection* selection = getContext()->getSelection();
    if (!selection || !m_node.isValid())
    {
        return;
    }

    const std::vector<PDFContentNodeReference>& nodes = selection->getNodes();
    if (nodes.size() != 1 || nodes.front() != m_node)
    {
        getController()->requestToolEnd(this);
    }
}

}   // namespace pdf
