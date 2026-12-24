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

// Edit Content: the editing of the nodes of a path (the head of pdfappeditcontenttools_nodes.h).

#include "pdfappeditcontenttools_nodes.h"

#include "pdfappcommand.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfdocumenttoolgui.h"

#include "pdfcontentcommands_shapes.h"
#include "pdfcontenteditsession.h"
#include "pdfpainterutils.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace pdf
{

/// Helpers of the tool of the nodes (static functions only)
class PDFAppEditContentNodeToolsHelper
{
public:
    PDFAppEditContentNodeToolsHelper() = delete;

    static constexpr qreal NODE_SIZE = 7.0;             ///< A node mark (pe3_figma_texts.md section 0)
    static constexpr qreal CONTROL_SIZE = 6.0;          ///< A control point
    static constexpr qreal HIT_DISTANCE = 6.0;          ///< Pixels of the screen
    static constexpr int SEGMENT_SAMPLES = 32;          ///< The steps of findSegment per segment

    static QColor getThemeColor(PDFThemeColors::Color color) { return PDFThemeManager::getInstance()->getColor(color); }

    static qreal distance(const QPointF& left, const QPointF& right) { return std::hypot(left.x() - right.x(), left.y() - right.y()); }

    static QPointF bezier(const QPointF& p0, const QPointF& p1, const QPointF& p2, const QPointF& p3, qreal t)
    {
        const qreal u = 1.0 - t;
        return p0 * (u * u * u) + p1 * (3.0 * u * u * t) + p2 * (3.0 * u * t * t) + p3 * (t * t * t);
    }

    static qreal getPixelSize(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentScene* scene = context ? context->getScene() : nullptr;
        return scene ? scene->getPixelSize() : 1.0;
    }

    /// A direction of the screen in the scene (\p screenVector in pixels) as a unit vector; \p fallback without a view
    /// (the rule of the arrows of the tool Select)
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

    /// The node is \p ancestor or lies below it (one walk up the parents, bounded by the depth of the container)
    static bool isSelfOrDescendant(const PDFContentContainer& container, PDFContentNodeId node, PDFContentNodeId ancestor)
    {
        for (int depth = 0; node.isValid() && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            if (node == ancestor)
            {
                return true;
            }
            const PDFContentNodePointer pointer = container.getNode(node);
            if (!pointer)
            {
                return false;
            }
            node = pointer->getParentId();
        }
        return false;
    }

    /// The matrix from the space of the node to the page (the effective override x the CTM of the state x the matrix
    /// of the container); no value, when it cannot be found or inverted
    static std::optional<QTransform> getNodeToPageMatrix(const PDFAppEditContentContext* context, const PDFContentNodeReference& node)
    {
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : PDFContentContainerPointer();
        const PDFContentNodePointer pointer = container ? container->getNode(node.node) : PDFContentNodePointer();
        const std::optional<QTransform> containerToPage = pointer ? PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*session, node.container, context->getIsolationPath())
                                                                  : std::nullopt;
        if (!containerToPage || !pointer->getState())
        {
            return std::nullopt;
        }
        const std::optional<PDFContentStateOverride> override = container->getEffectiveOverride(node.node);
        const QTransform matrix = (override ? override->transform : QTransform()) * pointer->getState()->getCurrentTransformationMatrix() * *containerToPage;
        return matrix.isInvertible() ? std::optional<QTransform>(matrix) : std::nullopt;
    }

    static void drawMark(QPainter* painter, const QPointF& scenePoint, qreal size, bool isCircle, bool isFilled)
    {
        PDFPainterStateGuard guard(painter);
        const QPointF center = painter->worldTransform().map(scenePoint);
        painter->setWorldTransform(QTransform());
        const QRectF rectangle(center.x() - size * 0.5, center.y() - size * 0.5, size, size);
        painter->setPen(QPen(getThemeColor(PDFThemeColors::BgAccent), 1.5));
        painter->setBrush(getThemeColor(isFilled ? PDFThemeColors::BgAccent : PDFThemeColors::BgSurface));
        if (isCircle)
        {
            painter->drawEllipse(rectangle);
        }
        else
        {
            painter->drawRect(rectangle);
        }
    }
};

// ---------------------------------------------------------------- PDFAppEditContentNodePath

PDFAppEditContentNodePath PDFAppEditContentNodePath::fromPath(const PDFContentPath& path)
{
    PDFAppEditContentNodePath result;
    std::optional<QPointF> closedStart;
    for (const PDFContentPath::Segment& segment : path.getSegments())
    {
        if (segment.type != PDFContentPath::SegmentType::MoveTo && segment.type != PDFContentPath::SegmentType::Close && closedStart)
        {
            // A segment after h without m begins at the first point of the closed subpath
            Subpath subpath;
            subpath.nodes.push_back(Node{ *closedStart, *closedStart, *closedStart });
            result.subpaths.push_back(std::move(subpath));
            closedStart.reset();
        }

        switch (segment.type)
        {
            case PDFContentPath::SegmentType::MoveTo:
            {
                Subpath subpath;
                subpath.nodes.push_back(Node{ segment.points[0], segment.points[0], segment.points[0] });
                result.subpaths.push_back(std::move(subpath));
                closedStart.reset();
                break;
            }

            case PDFContentPath::SegmentType::LineTo:
                if (!result.subpaths.empty())
                {
                    result.subpaths.back().nodes.push_back(Node{ segment.points[0], segment.points[0], segment.points[0] });
                }
                break;

            case PDFContentPath::SegmentType::CurveTo:
                if (!result.subpaths.empty() && !result.subpaths.back().nodes.empty())
                {
                    result.subpaths.back().nodes.back().out = segment.points[0];
                    result.subpaths.back().nodes.push_back(Node{ segment.points[2], segment.points[1], segment.points[2] });
                }
                break;

            case PDFContentPath::SegmentType::Close:
                if (!result.subpaths.empty() && !result.subpaths.back().isClosed)
                {
                    Subpath& subpath = result.subpaths.back();
                    subpath.isClosed = true;
                    if (subpath.nodes.size() > 2 && subpath.nodes.back().point == subpath.nodes.front().point)
                    {
                        // The last node is the first one again (the closing segment is explicit): merged
                        subpath.nodes.front().in = subpath.nodes.back().in;
                        subpath.nodes.pop_back();
                    }
                    closedStart = subpath.nodes.front().point;
                }
                break;
        }
    }
    return result;
}

PDFContentPath PDFAppEditContentNodePath::toPath() const
{
    PDFContentPath path;
    for (const Subpath& subpath : subpaths)
    {
        if (subpath.nodes.empty())
        {
            continue;
        }

        path.moveTo(subpath.nodes.front().point);
        const size_t count = subpath.nodes.size();
        const size_t segmentCount = subpath.isClosed ? count : count - 1;
        for (size_t i = 0; i < segmentCount; ++i)
        {
            const Node& from = subpath.nodes[i];
            const Node& to = subpath.nodes[(i + 1) % count];
            const bool isLast = subpath.isClosed && i + 1 == count;
            if (from.out == from.point && to.in == to.point)
            {
                if (!isLast)
                {
                    path.lineTo(to.point);
                }
            }
            else
            {
                path.curveTo(from.out, to.in, to.point);
            }
        }
        if (subpath.isClosed)
        {
            path.close();
        }
    }
    return path;
}

PDFAppEditContentNodePath PDFAppEditContentNodePath::transformed(const QTransform& matrix) const
{
    PDFAppEditContentNodePath result = *this;
    for (Subpath& subpath : result.subpaths)
    {
        for (Node& node : subpath.nodes)
        {
            node.point = matrix.map(node.point);
            node.in = matrix.map(node.in);
            node.out = matrix.map(node.out);
        }
    }
    return result;
}

size_t PDFAppEditContentNodePath::getNodeCount() const
{
    size_t count = 0;
    for (const Subpath& subpath : subpaths)
    {
        count += subpath.nodes.size();
    }
    return count;
}

bool PDFAppEditContentNodePath::locate(size_t index, size_t* subpath, size_t* node) const
{
    for (size_t i = 0; i < subpaths.size(); ++i)
    {
        if (index < subpaths[i].nodes.size())
        {
            *subpath = i;
            *node = index;
            return true;
        }
        index -= subpaths[i].nodes.size();
    }
    return false;
}

const PDFAppEditContentNodePath::Node* PDFAppEditContentNodePath::getNode(size_t index) const
{
    size_t subpath = 0;
    size_t node = 0;
    return locate(index, &subpath, &node) ? &subpaths[subpath].nodes[node] : nullptr;
}

PDFAppEditContentNodePath::Node* PDFAppEditContentNodePath::getMutableNode(size_t index)
{
    size_t subpath = 0;
    size_t node = 0;
    return locate(index, &subpath, &node) ? &subpaths[subpath].nodes[node] : nullptr;
}

bool PDFAppEditContentNodePath::isClosed(size_t index) const
{
    size_t subpath = 0;
    size_t node = 0;
    return locate(index, &subpath, &node) && subpaths[subpath].isClosed;
}

void PDFAppEditContentNodePath::moveNode(size_t index, const QPointF& point)
{
    if (Node* node = getMutableNode(index))
    {
        const QPointF delta = point - node->point;
        node->point = point;
        node->in += delta;
        node->out += delta;
    }
}

void PDFAppEditContentNodePath::setControlPoint(size_t index, bool isOut, const QPointF& point, bool isMirrored)
{
    if (Node* node = getMutableNode(index))
    {
        (isOut ? node->out : node->in) = point;
        if (isMirrored)
        {
            (isOut ? node->in : node->out) = node->point * 2.0 - point;
        }
    }
}

void PDFAppEditContentNodePath::setCorner(size_t index)
{
    if (Node* node = getMutableNode(index))
    {
        node->in = node->point;
        node->out = node->point;
    }
}

void PDFAppEditContentNodePath::setSmooth(size_t index)
{
    size_t subpathIndex = 0;
    size_t nodeIndex = 0;
    if (!locate(index, &subpathIndex, &nodeIndex))
    {
        return;
    }

    Subpath& subpath = subpaths[subpathIndex];
    const size_t count = subpath.nodes.size();
    Node& node = subpath.nodes[nodeIndex];
    const bool hasPrevious = nodeIndex > 0 || subpath.isClosed;
    const bool hasNext = nodeIndex + 1 < count || subpath.isClosed;
    const QPointF previous = hasPrevious ? subpath.nodes[(nodeIndex + count - 1) % count].point : node.point;
    const QPointF next = hasNext ? subpath.nodes[(nodeIndex + 1) % count].point : node.point;
    const QPointF tangent = (next - previous) / 6.0;
    node.in = node.point - tangent;
    node.out = node.point + tangent;
}

bool PDFAppEditContentNodePath::insertNode(size_t index, qreal t)
{
    size_t subpathIndex = 0;
    size_t nodeIndex = 0;
    if (!locate(index, &subpathIndex, &nodeIndex))
    {
        return false;
    }

    Subpath& subpath = subpaths[subpathIndex];
    const size_t count = subpath.nodes.size();
    if (nodeIndex + 1 >= count && !subpath.isClosed)
    {
        return false;
    }

    t = qBound(0.0, t, 1.0);
    const size_t nextIndex = (nodeIndex + 1) % count;
    Node& from = subpath.nodes[nodeIndex];
    Node& to = subpath.nodes[nextIndex];
    Node inserted;
    if (from.out == from.point && to.in == to.point)
    {
        // A line: a corner at the point of t
        inserted.point = from.point + (to.point - from.point) * t;
        inserted.in = inserted.point;
        inserted.out = inserted.point;
    }
    else
    {
        // De Casteljau: the curve split at t into two curves of the same shape
        const QPointF p01 = from.point + (from.out - from.point) * t;
        const QPointF p12 = from.out + (to.in - from.out) * t;
        const QPointF p23 = to.in + (to.point - to.in) * t;
        const QPointF p012 = p01 + (p12 - p01) * t;
        const QPointF p123 = p12 + (p23 - p12) * t;
        inserted.point = p012 + (p123 - p012) * t;
        inserted.in = p012;
        inserted.out = p123;
        from.out = p01;
        to.in = p23;
    }
    subpath.nodes.insert(subpath.nodes.begin() + std::ptrdiff_t(nodeIndex + 1), inserted);
    return true;
}

bool PDFAppEditContentNodePath::removeNode(size_t index)
{
    size_t subpathIndex = 0;
    size_t nodeIndex = 0;
    if (!locate(index, &subpathIndex, &nodeIndex) || subpaths[subpathIndex].nodes.size() <= 2)
    {
        return false;
    }
    subpaths[subpathIndex].nodes.erase(subpaths[subpathIndex].nodes.begin() + std::ptrdiff_t(nodeIndex));
    return true;
}

bool PDFAppEditContentNodePath::setClosed(size_t index, bool isClosed)
{
    size_t subpathIndex = 0;
    size_t nodeIndex = 0;
    if (!locate(index, &subpathIndex, &nodeIndex))
    {
        return false;
    }
    subpaths[subpathIndex].isClosed = isClosed;
    return true;
}

std::optional<std::pair<size_t, qreal>> PDFAppEditContentNodePath::findSegment(const QPointF& point, qreal tolerance) const
{
    using H = PDFAppEditContentNodeToolsHelper;

    std::optional<std::pair<size_t, qreal>> result;
    qreal best = tolerance;
    size_t first = 0;
    for (const Subpath& subpath : subpaths)
    {
        const size_t count = subpath.nodes.size();
        const size_t segmentCount = count < 2 ? 0 : (subpath.isClosed ? count : count - 1);
        for (size_t i = 0; i < segmentCount; ++i)
        {
            const Node& from = subpath.nodes[i];
            const Node& to = subpath.nodes[(i + 1) % count];
            const bool isLine = from.out == from.point && to.in == to.point;
            for (int step = 1; step < H::SEGMENT_SAMPLES; ++step)
            {
                // The parameter of insertNode: of a line its length, of a curve the parameter of the Bezier curve
                const qreal t = qreal(step) / qreal(H::SEGMENT_SAMPLES);
                const QPointF sample = isLine ? from.point + (to.point - from.point) * t : H::bezier(from.point, from.out, to.in, to.point, t);
                const qreal current = H::distance(sample, point);
                if (current <= best)
                {
                    best = current;
                    result = std::make_pair(first + i, t);
                }
            }
        }
        first += count;
    }
    return result;
}

// ---------------------------------------------------------------- PDFAppEditContentNodeTool

PDFAppEditContentNodeTool::PDFAppEditContentNodeTool(PDFAppEditContentContext* context) :
    PDFAppEditContentTool(context)
{
}

PDFAppEditContentNodeTool::~PDFAppEditContentNodeTool() = default;

void PDFAppEditContentNodeTool::activate(const PDFAppEditContentToolRequest& request)
{
    m_target = request.target;
    m_selectedNodes.clear();
    m_currentNode = -1;
    loadTarget();
    update();
}

void PDFAppEditContentNodeTool::deactivate()
{
    endDrag();
    m_target = PDFContentNodeReference();
    m_nodePath = PDFAppEditContentNodePath();
    rebuildIndex();
    m_selectedNodes.clear();
    m_currentNode = -1;
}

void PDFAppEditContentNodeTool::endDrag()
{
    if (m_isPressed)
    {
        m_nodePath = m_dragStart;
    }
    m_isPressed = false;
    m_isDragged = false;
    m_dragKind = HitKind::None;
    m_dragNode = 0;
    m_dragStart = PDFAppEditContentNodePath();
    endSnap();
}

bool PDFAppEditContentNodeTool::loadTarget()
{
    using H = PDFAppEditContentNodeToolsHelper;

    // A new version of the nodes (an own edit, an undo, a redo, another command): a drag over the old ones ends here
    endDrag();

    const PDFContentEditSession* session = getContext()->getSession();
    const PDFContentContainerPointer container = session && m_target.isValid() ? session->getContainer(m_target.container) : PDFContentContainerPointer();
    const PDFContentNodePointer node = container ? container->getNode(m_target.node) : PDFContentNodePointer();
    const std::optional<QTransform> nodeToPage = node ? H::getNodeToPageMatrix(getContext(), m_target) : std::nullopt;
    if (!node || node->getKind() != PDFContentNodeKind::Path || !nodeToPage)
    {
        m_nodePath = PDFAppEditContentNodePath();
        rebuildIndex();
        m_selectedNodes.clear();
        m_currentNode = -1;
        return false;
    }

    m_isClippingPath = node->getData().paint.isClippingPath();
    m_isRectangle = node->getData().path.isRectangle();
    m_pageToNode = nodeToPage->inverted();
    m_nodePath = PDFAppEditContentNodePath::fromPath(node->getData().path).transformed(*nodeToPage);

    // A path painted by s, b or b* is closed by its painting: its last subpath is shown closed (EditPath writes it with h)
    if (node->getData().paint.closeBeforePaint && !m_nodePath.subpaths.empty())
    {
        m_nodePath.subpaths.back().isClosed = true;
    }
    rebuildIndex();

    const size_t count = m_nodeCount;
    for (auto it = m_selectedNodes.begin(); it != m_selectedNodes.end();)
    {
        it = *it < count ? std::next(it) : m_selectedNodes.erase(it);
    }
    if (m_currentNode >= int(count))
    {
        m_currentNode = m_selectedNodes.empty() ? -1 : int(*m_selectedNodes.rbegin());
    }
    return true;
}

void PDFAppEditContentNodeTool::rebuildIndex()
{
    // One pass over the subpaths: the global index of the first node of each one
    m_subpathStarts.clear();
    m_subpathStarts.reserve(m_nodePath.subpaths.size());
    size_t count = 0;
    for (const PDFAppEditContentNodePath::Subpath& subpath : m_nodePath.subpaths)
    {
        m_subpathStarts.push_back(count);
        count += subpath.nodes.size();
    }
    m_nodeCount = count;
}

bool PDFAppEditContentNodeTool::locateNode(size_t index, size_t* subpath, size_t* node) const
{
    if (index >= m_nodeCount || m_subpathStarts.empty())
    {
        return false;
    }

    // The last subpath, which starts at the index or before it (an empty subpath starts where the next one does - the
    // last of equal starts is the one with the node)
    const auto it = std::upper_bound(m_subpathStarts.cbegin(), m_subpathStarts.cend(), index);
    const size_t found = size_t(std::distance(m_subpathStarts.cbegin(), it)) - 1;
    *subpath = found;
    *node = index - m_subpathStarts[found];
    return *node < m_nodePath.subpaths[found].nodes.size();
}

const PDFAppEditContentNodePath::Node* PDFAppEditContentNodeTool::getIndexedNode(const PDFAppEditContentNodePath& path, size_t index) const
{
    size_t subpath = 0;
    size_t node = 0;
    if (!locateNode(index, &subpath, &node) || subpath >= path.subpaths.size() || node >= path.subpaths[subpath].nodes.size())
    {
        return nullptr;
    }
    return &path.subpaths[subpath].nodes[node];
}

PDFAppEditContentNodePath::Node* PDFAppEditContentNodeTool::getIndexedNode(PDFAppEditContentNodePath& path, size_t index) const
{
    size_t subpath = 0;
    size_t node = 0;
    if (!locateNode(index, &subpath, &node) || subpath >= path.subpaths.size() || node >= path.subpaths[subpath].nodes.size())
    {
        return nullptr;
    }
    return &path.subpaths[subpath].nodes[node];
}

bool PDFAppEditContentNodeTool::executeEdit(const PDFAppEditContentNodePath& nodePath, quint64 mergeKey)
{
    if (!m_target.isValid())
    {
        return false;
    }

    // An edit, which changes nothing (the same kind of node clicked again, the same value typed, a node dragged back to
    // its place), is no command: the core would refuse it as unchanged and a notice would say so
    if (nodePath == m_nodePath)
    {
        update();
        return true;
    }

    const PDFContentCommandPointer command = PDFContentShapeCommands::createEditPath(m_target, nodePath.toPath().transformed(m_pageToNode), std::nullopt, mergeKey);
    m_isExecuting = true;
    const bool result = getContext()->execute(command);
    if (!isAlive())
    {
        return false;
    }
    m_isExecuting = false;
    loadTarget();
    update();
    return result;
}

void PDFAppEditContentNodeTool::setSelectedNodes(const std::set<size_t>& nodes, int currentNode)
{
    m_selectedNodes = nodes;
    m_currentNode = currentNode;
    update();
}

quint64 PDFAppEditContentNodeTool::getMergeKey(int field, size_t node)
{
    return (quint64(node) << 4) | quint64(field & 0xF) | (quint64(1) << 40);
}

void PDFAppEditContentNodeTool::moveCurrentNode(const QPointF& pagePoint, quint64 mergeKey)
{
    if (m_currentNode < 0)
    {
        return;
    }
    endDrag();
    PDFAppEditContentNodePath nodePath = m_nodePath;
    nodePath.moveNode(size_t(m_currentNode), pagePoint);
    executeEdit(nodePath, mergeKey);
}

void PDFAppEditContentNodeTool::setCurrentNodeSmooth(bool isSmooth)
{
    if (m_currentNode < 0)
    {
        return;
    }
    // A node, which is smooth already, keeps its control points (Smooth would compute them again by the chord rule and
    // change the curve)
    endDrag();
    const PDFAppEditContentNodePath::Node* current = getIndexedNode(m_nodePath, size_t(m_currentNode));
    if (!current || (isSmooth && current->isSmooth()))
    {
        update();
        return;
    }

    PDFAppEditContentNodePath nodePath = m_nodePath;
    if (isSmooth)
    {
        nodePath.setSmooth(size_t(m_currentNode));
    }
    else
    {
        nodePath.setCorner(size_t(m_currentNode));
    }
    executeEdit(nodePath, 0);
}

void PDFAppEditContentNodeTool::addNodeAfterCurrent()
{
    if (m_currentNode < 0)
    {
        return;
    }
    endDrag();
    PDFAppEditContentNodePath nodePath = m_nodePath;
    if (nodePath.insertNode(size_t(m_currentNode)) && executeEdit(nodePath, 0) && isAlive())
    {
        setSelectedNodes({ size_t(m_currentNode + 1) }, m_currentNode + 1);
    }
}

void PDFAppEditContentNodeTool::removeSelectedNodes()
{
    // From the last one, so the indices of the others stay; a node, whose subpath would keep less than two, stays.
    // During a drag (Delete while the button is held) the drag ends first: the nodes are removed from the nodes of the
    // document, and the drag never goes on over the old structure.
    if (!canRemoveSelectedNodes())
    {
        return;
    }
    endDrag();
    PDFAppEditContentNodePath nodePath = m_nodePath;
    bool isRemoved = false;
    for (auto it = m_selectedNodes.rbegin(); it != m_selectedNodes.rend(); ++it)
    {
        isRemoved = nodePath.removeNode(*it) || isRemoved;
    }
    if (isRemoved && executeEdit(nodePath, 0) && isAlive())
    {
        setSelectedNodes({ }, -1);
    }
}

void PDFAppEditContentNodeTool::setCurrentSubpathClosed(bool isClosed)
{
    endDrag();
    PDFAppEditContentNodePath nodePath = m_nodePath;
    const size_t node = m_currentNode >= 0 ? size_t(m_currentNode) : 0;
    if (nodePath.setClosed(node, isClosed))
    {
        executeEdit(nodePath, 0);
    }
}

void PDFAppEditContentNodeTool::moveSelectedNodes(const QPointF& delta, quint64 mergeKey)
{
    if (m_selectedNodes.empty())
    {
        return;
    }

    // One pass over the selected nodes, each found by the index
    endDrag();
    PDFAppEditContentNodePath nodePath = m_nodePath;
    for (const size_t index : m_selectedNodes)
    {
        if (PDFAppEditContentNodePath::Node* node = getIndexedNode(nodePath, index))
        {
            node->point += delta;
            node->in += delta;
            node->out += delta;
        }
    }
    executeEdit(nodePath, mergeKey);
}

bool PDFAppEditContentNodeTool::selectNextNode(bool isForward)
{
    if (m_nodeCount == 0)
    {
        return false;
    }

    size_t next = 0;
    if (m_currentNode < 0)
    {
        next = isForward ? 0 : m_nodeCount - 1;
    }
    else if (isForward ? size_t(m_currentNode) + 1 >= m_nodeCount : m_currentNode == 0)
    {
        // Past the last node (before the first one): no wrap, the walk leaves the nodes
        return false;
    }
    else
    {
        next = isForward ? size_t(m_currentNode) + 1 : size_t(m_currentNode) - 1;
    }
    setSelectedNodes({ next }, int(next));
    return true;
}

bool PDFAppEditContentNodeTool::canRemoveSelectedNodes() const
{
    // A subpath keeps two nodes at least (PDFAppEditContentNodePath::removeNode)
    for (const size_t index : m_selectedNodes)
    {
        size_t subpath = 0;
        size_t node = 0;
        if (locateNode(index, &subpath, &node) && m_nodePath.subpaths[subpath].nodes.size() > 2)
        {
            return true;
        }
    }
    return false;
}

PDFAppEditContentNodeTool::HitKind PDFAppEditContentNodeTool::hitTest(const QPointF& scenePoint, size_t* node) const
{
    using H = PDFAppEditContentNodeToolsHelper;
    const qreal tolerance = H::HIT_DISTANCE * H::getPixelSize(getContext());

    // The control points of the current node first (they lie over other nodes)
    if (m_currentNode >= 0)
    {
        if (const PDFAppEditContentNodePath::Node* current = getIndexedNode(m_nodePath, size_t(m_currentNode)))
        {
            *node = size_t(m_currentNode);
            if (current->out != current->point && H::distance(current->out, scenePoint) <= tolerance)
            {
                return HitKind::ControlOut;
            }
            if (current->in != current->point && H::distance(current->in, scenePoint) <= tolerance)
            {
                return HitKind::ControlIn;
            }
        }
    }

    // One pass over the subpaths with a running index (never a search of the subpath per node)
    size_t index = 0;
    for (const PDFAppEditContentNodePath::Subpath& subpath : m_nodePath.subpaths)
    {
        for (const PDFAppEditContentNodePath::Node& current : subpath.nodes)
        {
            if (H::distance(current.point, scenePoint) <= tolerance)
            {
                *node = index;
                return HitKind::Node;
            }
            ++index;
        }
    }
    return HitKind::None;
}

void PDFAppEditContentNodeTool::mousePress(QMouseEvent* event, const QPointF& scenePoint)
{
    if (event->button() != Qt::LeftButton || !m_target.isValid())
    {
        return;
    }

    m_modifiers = event->modifiers();
    size_t node = 0;
    const HitKind hit = hitTest(scenePoint, &node);
    if (hit == HitKind::Node)
    {
        // Shift + click adds the node to the selection (or takes it away); a click selects it alone, unless it is selected
        if (m_modifiers.testFlag(Qt::ShiftModifier))
        {
            if (!m_selectedNodes.erase(node))
            {
                m_selectedNodes.insert(node);
            }
        }
        else if (!m_selectedNodes.count(node))
        {
            m_selectedNodes = { node };
        }
        m_currentNode = m_selectedNodes.count(node) ? int(node) : (m_selectedNodes.empty() ? -1 : int(*m_selectedNodes.rbegin()));
    }
    else if (hit == HitKind::None && !m_modifiers.testFlag(Qt::ShiftModifier))
    {
        m_selectedNodes.clear();
        m_currentNode = -1;
    }

    m_dragKind = hit;
    m_dragNode = node;
    m_isPressed = hit != HitKind::None;
    m_isDragged = false;
    m_pressPoint = scenePoint;
    m_currentPoint = scenePoint;
    m_dragStart = m_nodePath;
    update();
}

void PDFAppEditContentNodeTool::mouseMove(QMouseEvent* event, const QPointF& scenePoint)
{
    using H = PDFAppEditContentNodeToolsHelper;
    m_modifiers = event->modifiers();
    if (!m_isPressed)
    {
        return;
    }

    m_isDragged = m_isDragged || H::distance(scenePoint, m_pressPoint) >= QApplication::startDragDistance() * H::getPixelSize(getContext());
    if (!m_isDragged)
    {
        return;
    }

    // The nodes move from where they were at the press (no rounding error collects); the dragged node snaps. The
    // structure of the nodes stays during a drag, so the index holds for m_dragStart too.
    m_nodePath = m_dragStart;
    const PDFAppEditContentNodePath::Node* dragged = getIndexedNode(m_dragStart, m_dragNode);
    if (!dragged)
    {
        return;
    }
    if (m_dragKind == HitKind::Node)
    {
        const QPointF target = snapPoint(scenePoint, m_modifiers, { m_target });
        const QPointF delta = target - dragged->point;
        for (const size_t index : m_selectedNodes)
        {
            if (PDFAppEditContentNodePath::Node* node = getIndexedNode(m_nodePath, index))
            {
                node->point += delta;
                node->in += delta;
                node->out += delta;
            }
        }
        m_currentPoint = target;
    }
    else if (PDFAppEditContentNodePath::Node* node = getIndexedNode(m_nodePath, m_dragNode))
    {
        // A control point: Alt breaks a smooth node (the other control point stays)
        const bool isMirrored = !m_modifiers.testFlag(Qt::AltModifier);
        const bool isOut = m_dragKind == HitKind::ControlOut;
        (isOut ? node->out : node->in) = scenePoint;
        if (isMirrored)
        {
            (isOut ? node->in : node->out) = node->point * 2.0 - scenePoint;
        }
        m_currentPoint = scenePoint;
    }
    update();
}

void PDFAppEditContentNodeTool::mouseRelease(QMouseEvent* event, const QPointF& scenePoint)
{
    Q_UNUSED(scenePoint);
    if (event->button() != Qt::LeftButton || !m_isPressed)
    {
        return;
    }

    // One command at the release (contract 6: the key 0 never merges); the drag ends first, the nodes of the document
    // are those of the press
    const bool isDragged = m_isDragged;
    const PDFAppEditContentNodePath edited = m_nodePath;
    endDrag();
    if (!isDragged)
    {
        update();
        return;
    }
    executeEdit(edited, 0);
}

void PDFAppEditContentNodeTool::mouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint)
{
    using H = PDFAppEditContentNodeToolsHelper;
    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    // A double click on a segment adds a node there; on a node (its first click selected it) nothing - the samples of a
    // short segment near its end lie within the tolerance of the node and would add a second node beside it
    size_t hitNode = 0;
    if (hitTest(scenePoint, &hitNode) != HitKind::None)
    {
        return;
    }
    const std::optional<std::pair<size_t, qreal>> segment = m_nodePath.findSegment(scenePoint, H::HIT_DISTANCE * H::getPixelSize(getContext()));
    if (!segment)
    {
        return;
    }
    endDrag();
    PDFAppEditContentNodePath nodePath = m_nodePath;
    if (nodePath.insertNode(segment->first, segment->second) && executeEdit(nodePath, 0) && isAlive())
    {
        setSelectedNodes({ segment->first + 1 }, int(segment->first + 1));
    }
}

bool PDFAppEditContentNodeTool::keyPress(QKeyEvent* event)
{
    using H = PDFAppEditContentNodeToolsHelper;

    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    switch (event->key())
    {
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            // The key, when no application command took it (Backspace; Delete rebound in Settings); taken while nodes are
            // selected, so it never reaches the deleting of the object
            if (m_selectedNodes.empty())
            {
                return false;
            }
            removeSelectedNodes();
            return true;

        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            // The next / the previous node (the view gives Tab to the tool before it walks the objects). During a drag
            // the key is taken and does nothing (a walk of the objects would end the mode and drop the drag); past the
            // last node (before the first one) it is not taken: the focus leaves the canvas (hasOwnTabWalk)
            if (modifiers & ~Qt::ShiftModifier)
            {
                return false;
            }
            if (m_isPressed)
            {
                return true;
            }
            return selectNextNode(event->key() == Qt::Key_Tab && !modifiers.testFlag(Qt::ShiftModifier));

        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        {
            // By 1 pt (Shift: 10 pt) in the directions of the screen, as the tool Select moves an object
            if (m_selectedNodes.empty() || m_isPressed || (modifiers & ~Qt::ShiftModifier))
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
            moveSelectedNodes(delta, getMergeKey(FIELD_ARROWS, *m_selectedNodes.begin()));
            return true;
        }

        default:
            break;
    }
    return false;
}

PDFAppToolCommandState PDFAppEditContentNodeTool::getApplicationCommandState(const QString& commandId) const
{
    // Delete (edit.delete) belongs to the nodes while the mode lasts: enabled when a selected node can go, else disabled -
    // never NotHandled, so the action of the selection never deletes the edited path (or the clipping group) from here
    if (commandId == PDFAppCommands::deleteSelection() && m_target.isValid())
    {
        return canRemoveSelectedNodes() ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }
    return PDFAppToolCommandState::NotHandled;
}

void PDFAppEditContentNodeTool::handleApplicationCommand(const QString& commandId)
{
    if (commandId == PDFAppCommands::deleteSelection())
    {
        removeSelectedNodes();
    }
}

bool PDFAppEditContentNodeTool::hasOwnTabWalk() const
{
    return m_target.isValid();
}

std::vector<PDFAppToolKey> PDFAppEditContentNodeTool::getPageKeys() const
{
    using K = PDFAppEditContentKeyboard;

    PDFAppToolKeyGroup group;
    if (m_target.isValid())
    {
        const bool isSelected = !m_selectedNodes.empty();
        const QString reason = isSelected ? QString() : K::tr("Select a node first");
        group.add(K::tr("Next node"), QKeySequence(Qt::Key_Tab));
        group.add(K::tr("Previous node"), QKeySequence(Qt::SHIFT | Qt::Key_Tab));
        group.add(-1, K::tr("Move the nodes by 1 pt"), PDFAppToolKey::getArrows()).setAvailable(isSelected, reason);
        group.add(-1, K::tr("Move the nodes by 10 pt"), PDFAppToolKey::getArrows(Qt::ShiftModifier)).setAvailable(isSelected, reason);
        group.add(-1, K::tr("Remove the nodes"), { QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace) }).setAvailable(isSelected, reason);
    }
    return group.keys;
}

bool PDFAppEditContentNodeTool::cancel()
{
    // Esc: the drag first (the nodes go back), then the mode ends (the controller returns to Select)
    if (m_isPressed)
    {
        endDrag();
        update();
        return true;
    }
    return false;
}

bool PDFAppEditContentNodeTool::isDragActive() const
{
    return m_isPressed;
}

QString PDFAppEditContentNodeTool::getStatusText() const
{
    const QString count = PDFAppLocale::formatNumber(PDFInteger(m_nodeCount));
    const QString current = PDFAppLocale::formatNumber(PDFInteger(m_currentNode + 1));
    if (m_isClippingPath)
    {
        return m_currentNode >= 0 ? tr("Node %1 of %2 of the clipping path · drag a node to change what is shown · Esc finishes").arg(current, count)
                                  : tr("Clipping path · click a node to select it · drag a node to change what is shown · Esc finishes");
    }
    return m_currentNode >= 0 ? tr("Node %1 of %2 · drag the node or its handles · Shift+click adds nodes to the selection · Esc finishes").arg(current, count)
                              : tr("Editing nodes · click a node to select it · a double-click on the path adds a node · Esc finishes");
}

QString PDFAppEditContentNodeTool::getModeLabel() const
{
    return m_isClippingPath ? tr("Editing the clipping path") : tr("Editing nodes");
}

QString PDFAppEditContentNodeTool::getModeIconName() const
{
    // The pill of the frames -path-nodes and -clip-edit
    return QStringLiteral("node-edit");
}

PDFAppEditContentToolSelectionInfo PDFAppEditContentNodeTool::getSelectionInfo() const
{
    PDFAppEditContentToolSelectionInfo info;
    if (!m_target.isValid())
    {
        return info;
    }

    size_t subpath = 0;
    size_t node = 0;
    const size_t current = m_currentNode >= 0 ? size_t(m_currentNode) : 0;
    const bool isClosed = locateNode(current, &subpath, &node) && m_nodePath.subpaths[subpath].isClosed;
    info.badge = m_isClippingPath ? tr("Clipping path") : tr("Path");
    info.title = m_isClippingPath ? tr("Clipping path · editing nodes") : tr("Path · editing nodes");

    // The frame -clip-edit names the shape of a clipping path first ("Rectangle · 4 nodes · closed · node 3 selected")
    QStringList subtitle;
    if (m_isClippingPath && m_isRectangle)
    {
        subtitle << tr("Rectangle");
    }
    subtitle << tr("%Ln node(s)", nullptr, int(qMin<size_t>(m_nodeCount, size_t(std::numeric_limits<int>::max())))) << (isClosed ? tr("closed") : tr("open"));
    if (m_currentNode >= 0)
    {
        subtitle << tr("node %1 selected").arg(PDFAppLocale::formatNumber(PDFInteger(m_currentNode + 1)));
    }
    info.subtitle = subtitle.join(QStringLiteral(" · "));

    // The breadcrumb; a clipping path lies in its clipping group, which the frame shortens to "…"
    info.path = { tr("Page %1").arg(PDFAppLocale::formatNumber(PDFInteger(getContext()->getPageIndex() + 1))) };
    if (m_isClippingPath)
    {
        info.path.append(QStringLiteral("…"));
    }
    info.path.append(m_isClippingPath ? tr("Clipping path") : tr("Path"));
    if (m_currentNode >= 0)
    {
        info.path.append(tr("Node %1").arg(PDFAppLocale::formatNumber(PDFInteger(m_currentNode + 1))));
    }
    return info;
}

QCursor PDFAppEditContentNodeTool::getCursor(const QPointF& scenePoint) const
{
    size_t node = 0;
    return QCursor(hitTest(scenePoint, &node) != HitKind::None ? Qt::SizeAllCursor : Qt::ArrowCursor);
}

QRectF PDFAppEditContentNodeTool::getPreviewRectangle(qreal pixelSize) const
{
    if (!m_target.isValid() || m_nodeCount == 0)
    {
        return QRectF();
    }

    // By the coordinates (QRectF::united drops a rectangle without an extent, a point); the dragged nodes were somewhere
    // else at the press: that place is repainted too
    qreal left = std::numeric_limits<qreal>::max();
    qreal top = std::numeric_limits<qreal>::max();
    qreal right = std::numeric_limits<qreal>::lowest();
    qreal bottom = std::numeric_limits<qreal>::lowest();
    for (const PDFAppEditContentNodePath* nodePath : { &m_nodePath, &m_dragStart })
    {
        for (const PDFAppEditContentNodePath::Subpath& subpath : nodePath->subpaths)
        {
            for (const PDFAppEditContentNodePath::Node& node : subpath.nodes)
            {
                for (const QPointF& point : { node.point, node.in, node.out })
                {
                    left = qMin(left, point.x());
                    top = qMin(top, point.y());
                    right = qMax(right, point.x());
                    bottom = qMax(bottom, point.y());
                }
            }
        }
    }
    const qreal margin = 10.0 * pixelSize;
    return QRectF(QPointF(left, top), QPointF(right, bottom)).adjusted(-margin, -margin, margin, margin);
}

void PDFAppEditContentNodeTool::paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const
{
    using H = PDFAppEditContentNodeToolsHelper;
    Q_UNUSED(paintContext);
    if (!m_target.isValid())
    {
        return;
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(Qt::NoBrush);

    // The path as it is being dragged (the item of the node shows the path of the model)
    QPen pen(H::getThemeColor(PDFThemeColors::BgAccent));
    pen.setCosmetic(true);
    pen.setWidthF(1.0);
    if (m_isClippingPath)
    {
        // A clipping path is a blue dashed outline (the frames -clip-made, -clip-edit)
        pen.setWidthF(1.5);
        pen.setStyle(Qt::DashLine);
    }
    painter->setPen(pen);
    QPainterPath outline;
    const PDFContentPath path = m_nodePath.toPath();
    for (const PDFContentPath::Segment& segment : path.getSegments())
    {
        switch (segment.type)
        {
            case PDFContentPath::SegmentType::MoveTo:
                outline.moveTo(segment.points[0]);
                break;
            case PDFContentPath::SegmentType::LineTo:
                outline.lineTo(segment.points[0]);
                break;
            case PDFContentPath::SegmentType::CurveTo:
                outline.cubicTo(segment.points[0], segment.points[1], segment.points[2]);
                break;
            case PDFContentPath::SegmentType::Close:
                outline.closeSubpath();
                break;
        }
    }
    painter->drawPath(outline);

    // The control points of the current node with their handle lines (1 px)
    if (m_currentNode >= 0)
    {
        if (const PDFAppEditContentNodePath::Node* current = getIndexedNode(m_nodePath, size_t(m_currentNode)))
        {
            QPen handlePen(H::getThemeColor(PDFThemeColors::BgAccent));
            handlePen.setCosmetic(true);
            handlePen.setWidthF(1.0);
            painter->setPen(handlePen);
            for (const QPointF& control : { current->in, current->out })
            {
                if (control != current->point)
                {
                    painter->drawLine(current->point, control);
                    H::drawMark(painter, control, H::CONTROL_SIZE, true, false);
                }
            }
        }
    }

    // The nodes: a corner a square, a smooth node a white circle, a selected node filled; one pass with a running index
    size_t index = 0;
    for (const PDFAppEditContentNodePath::Subpath& subpath : m_nodePath.subpaths)
    {
        for (const PDFAppEditContentNodePath::Node& node : subpath.nodes)
        {
            H::drawMark(painter, node.point, H::NODE_SIZE, node.isSmooth(), m_selectedNodes.count(index) > 0);
            ++index;
        }
    }
}

void PDFAppEditContentNodeTool::modelChanged(const PDFContentChange& change)
{
    Q_UNUSED(change);
    if (m_isExecuting || !m_target.isValid())
    {
        return;
    }

    // Undo, another command: the nodes are read again (loadTarget ends a drag in progress without a command). The path
    // is gone (an undo of its AddPath, a delete): the mode ends - from the event loop, never inside of the emission of
    // the session.
    if (!loadTarget())
    {
        m_target = PDFContentNodeReference();
        getController()->requestToolEnd(this);
    }
    update();
}

void PDFAppEditContentNodeTool::selectionChanged()
{
    using H = PDFAppEditContentNodeToolsHelper;

    // The selection is anything else than the edited path (another object chosen in the tree, on the canvas by a key; a
    // selection, which grew by Select All or Ctrl+click): the mode ends, so the canvas, the card Node and the cards of
    // the selection (Fill and stroke, Position and size act on every selected object) never edit different objects.
    // The path itself or an object above it (the clipping group of an edited clipping path) keeps the mode.
    const PDFAppEditContentSelection* selection = getContext()->getSelection();
    const PDFContentEditSession* session = getContext()->getSession();
    const PDFContentContainerPointer container = m_target.isValid() && session ? session->getContainer(m_target.container) : PDFContentContainerPointer();
    if (!selection || !container)
    {
        return;
    }

    const std::vector<PDFContentNodeReference>& nodes = selection->getNodes();
    bool isKept = !nodes.empty();
    for (const PDFContentNodeReference& node : nodes)
    {
        if (node.container != m_target.container || !H::isSelfOrDescendant(*container, m_target.node, node.node))
        {
            isKept = false;
            break;
        }
    }
    if (!isKept)
    {
        getController()->requestToolEnd(this);
    }
}

// ---------------------------------------------------------------- entries

/// The tool of the nodes: a mode, the editor of a path
class PDFAppEditContentNodeToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentNodeToolEntry)

public:
    PDFAppEditContentNodeToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::NODES, .place = Place::Mode, .order = 300,
                                              .translate = &PDFAppEditContentNodeToolEntry::tr,
                                              .title = QT_TR_NOOP("Editing nodes") })
    {
    }

    virtual bool isEditorOf(const PDFContentNode& node, const PDFContentContainer& container) const override
    {
        Q_UNUSED(container);
        return node.getKind() == PDFContentNodeKind::Path;
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentNodeTool>(context); }

    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        // A path: Selection, Node, Fill and stroke, Position and size; a clipping path: Clipping instead of Fill and stroke
        using Ids = PDFAppEditContentCardIds;
        const PDFContentNodeReference target = context ? context->getToolController()->getActiveToolTarget() : PDFContentNodeReference();
        const PDFContentContainerPointer container = target.isValid() ? context->getSession()->getContainer(target.container) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(target.node) : PDFContentNodePointer();
        const bool isClip = node && node->getData().paint.isClippingPath();
        return { QString::fromLatin1(Ids::SELECTION), QString::fromLatin1(Ids::NODE), QString::fromLatin1(isClip ? Ids::CLIPPING : Ids::FILL_AND_STROKE),
                 QString::fromLatin1(Ids::POSITION_AND_SIZE) };
    }
};

void PDFAppEditContentNodeTools::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addTool(std::make_unique<PDFAppEditContentNodeToolEntry>());
}

}   // namespace pdf
