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

// Edit Content: the tool Clipping Path and the actions of the clipping (the head of pdfappeditcontenttools_clip.h).

#include "pdfappeditcontenttools_clip.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"

#include "pdfcontentcommands_shapes.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentshapes.h"
#include "pdfpainterutils.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace pdf
{

/// Helpers of the clipping (static functions only)
class PDFAppEditContentClipToolsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentClipToolsHelper)

public:
    PDFAppEditContentClipToolsHelper() = delete;

    static constexpr const char* SHAPE_ELLIPSE = "ellipse";

    /// The selected clipping group of the changeable selection (one node), not valid otherwise
    static PDFContentNodeReference getSelectedClippingGroup(const PDFAppEditContentContext* context)
    {
        const std::vector<PDFContentNodeReference> nodes = context ? context->getChangeableSelection() : std::vector<PDFContentNodeReference>();
        const PDFContentContainerPointer container = nodes.size() == 1 ? context->getSession()->getContainer(nodes.front().container) : PDFContentContainerPointer();
        if (!container || !PDFContentShapeCommands::getClippingPath(*container, nodes.front().node).isValid())
        {
            return PDFContentNodeReference();
        }
        return nodes.front();
    }

    /// The matrix of the container of the edited root to the page; no value without one
    static std::optional<QTransform> getContainerToPage(const PDFAppEditContentContext* context, const PDFContentContainerKey& key)
    {
        const PDFContentEditSession* session = context->getSession();
        return session ? PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*session, key, context->getIsolationPath()) : std::nullopt;
    }

    /// The nodes from the edited root (first) down to the node (last); empty, when the node does not lie below the root
    /// (bounded by the depth of the container)
    static std::vector<PDFContentNodeId> getChain(const PDFContentContainer& container, PDFContentNodeId node, PDFContentNodeId root)
    {
        std::vector<PDFContentNodeId> chain;
        for (int depth = 0; node.isValid() && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            chain.push_back(node);
            if (node == root)
            {
                std::reverse(chain.begin(), chain.end());
                return chain;
            }
            const PDFContentNodePointer pointer = container.getNode(node);
            node = pointer ? pointer->getParentId() : PDFContentNodeId();
        }
        return std::vector<PDFContentNodeId>();
    }

    /// The box of a leaf in the default space of the page for isMeeting: the box of the one policy of the box
    /// (getPageBoundingBox), also when it has no width or no height (a horizontal or a vertical line); a path of one
    /// point (a dot), whose box has neither, is given as "no box" by getPageBoundingBox (a null rectangle) - its point is
    /// taken from the box of the leaf (PDFContentContainer::getDrawnLeafBoundingBox measures a path also without an
    /// extent). No value for a leaf without a box.
    static std::optional<QRectF> getLeafBox(const PDFAppEditContentContext* context, const PDFContentContainer& container, const PDFContentNodeReference& leaf, const PDFContentNode& node)
    {
        const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(context, leaf);
        if (!box.isNull())
        {
            return box;
        }
        if (node.getKind() != PDFContentNodeKind::Path || node.getData().path.isEmpty())
        {
            return std::nullopt;
        }
        const std::optional<QTransform> containerToPage = getContainerToPage(context, leaf.container);
        if (!containerToPage)
        {
            return std::nullopt;
        }
        return QRectF(containerToPage->map(container.getDrawnLeafBoundingBox(node).topLeft()), QSizeF(0.0, 0.0));
    }

    /// The box meets the shape by closed intervals in both axes: a box without a width or a height (a horizontal or a
    /// vertical line, a dot) meets it too - QRectF::intersects takes such a box as null and never meets it
    /// (PDFGeometryUtils has no such test)
    static bool isMeeting(const QRectF& box, const QRectF& shape)
    {
        return box.left() <= shape.right() && shape.left() <= box.right() && box.top() <= shape.bottom() && shape.top() <= box.bottom();
    }

    /// The objects the tool clips (zadani_gui.md 4.16: "without a selection it clips everything the shape covers"):
    ///  - the changeable selection;
    ///  - without one the objects themselves under the shape - the leaves a click and the rectangle of Select take
    ///    (owner 2026-11-28; PDFAppEditContentScene::getSelectableLeaves), whose boxes meet the shape (isMeeting: a
    ///    horizontal or a vertical line and a dot too), except a leaf, which changes the clipping path of the objects
    ///    behind it (a clip without q, its own clipping path); they are clipped at the level where they share a
    ///    parent: the nodes below that parent, which hold them - so a page written as one wrapping group is entered,
    ///    and only the covered objects are clipped. A node of that level, which holds an object the shape does not
    ///    cover (the covered objects lie in different groups), would hide that object: refused with \p errorText,
    ///    which says what to select. A clip without q of that level, which lies between the clipped nodes (the rule
    ///    of MakeClippingGroup: the nodes behind it would lose it), is refused here with the tool's own text, which
    ///    says what to select - the user selected nothing, the clip is not shown.
    /// Cost: one walk over the selectable leaves, a box and a walk up the parents per leaf (bounded by the depth),
    /// one walk over the children of the common parent.
    /// \returns false with \p errorText for a refusal; true with \p nodes (empty: nothing to clip)
    static bool getClippedNodes(const PDFAppEditContentContext* context, const QRectF& pageBox, std::vector<PDFContentNodeReference>* nodes, QString* errorText)
    {
        *nodes = context->getChangeableSelection();
        if (!nodes->empty())
        {
            return true;
        }

        const PDFAppEditContentScene* scene = context->getScene();
        const PDFContentNodeReference root = context->getEditedRoot();
        const PDFContentContainerPointer container = root.isValid() ? context->getSession()->getContainer(root.container) : PDFContentContainerPointer();
        if (!scene || !container)
        {
            return true;
        }

        // The covered leaves (content order) and their chains from the root
        const std::vector<PDFContentNodeReference> leaves = scene->getSelectableLeaves();
        std::vector<std::vector<PDFContentNodeId>> chains;
        size_t common = std::numeric_limits<size_t>::max();
        for (const PDFContentNodeReference& leaf : leaves)
        {
            const PDFContentNodePointer node = leaf.container == root.container ? container->getNode(leaf.node) : PDFContentNodePointer();
            if (!node || node->hasClipEffect() || node->getData().paint.isClippingPath() || !context->isNodeChangeable(leaf))
            {
                continue;
            }
            const std::optional<QRectF> box = getLeafBox(context, *container, leaf, *node);
            if (!box || !isMeeting(*box, pageBox))
            {
                continue;
            }
            std::vector<PDFContentNodeId> chain = getChain(*container, leaf.node, root.node);
            if (chain.size() < 2)
            {
                continue;
            }

            // The common parent is a strict ancestor of every leaf: the common prefix, shorter than each chain
            size_t prefix = 0;
            const std::vector<PDFContentNodeId>& first = chains.empty() ? chain : chains.front();
            while (prefix < first.size() && prefix < chain.size() && first[prefix] == chain[prefix])
            {
                ++prefix;
            }
            common = std::min({ common, prefix, chain.size() - 1 });
            chains.push_back(std::move(chain));
        }
        if (chains.empty())
        {
            return true;
        }

        // The nodes of the level below the common parent, which hold the covered leaves (in the order of the content)
        std::set<PDFContentNodeId> clipped;
        for (const std::vector<PDFContentNodeId>& chain : chains)
        {
            const PDFContentNodeId node = chain[common];
            if (clipped.insert(node).second)
            {
                nodes->push_back(PDFContentNodeReference{ root.container, node });
            }
        }

        // A node of that level must not hold an object the shape does not cover (it would disappear outside the shape)
        std::set<PDFContentNodeId> covered;
        for (const std::vector<PDFContentNodeId>& chain : chains)
        {
            covered.insert(chain.back());
        }
        for (const PDFContentNodeReference& leaf : leaves)
        {
            const PDFContentNodePointer node = leaf.container == root.container ? container->getNode(leaf.node) : PDFContentNodePointer();
            if (!node || covered.count(leaf.node) || clipped.count(leaf.node) || node->hasClipEffect() || node->getData().paint.isClippingPath())
            {
                continue;
            }
            const std::vector<PDFContentNodeId> chain = getChain(*container, leaf.node, root.node);
            if (chain.size() > common && clipped.count(chain[common]))
            {
                nodes->clear();
                *errorText = tr("The shape covers only a part of a group, whose other objects would disappear. Select the objects to clip, or enter the group first.");
                return false;
            }
        }

        // A clip without q among the children of the common parent, between the first and the last clipped node (the rule
        // of MakeClippingGroup): the user selected nothing and does not see the clip - the tool says what to select
        const PDFContentNodePointer parent = common > 0 ? container->getNode(chains.front()[common - 1]) : PDFContentNodePointer();
        if (parent)
        {
            const std::vector<PDFContentNodePointer>& children = parent->getChildren();
            size_t firstClipped = children.size();
            size_t lastClipped = 0;
            for (size_t i = 0; i < children.size(); ++i)
            {
                if (clipped.count(children[i]->getId()))
                {
                    firstClipped = std::min(firstClipped, i);
                    lastClipped = i;
                }
            }
            for (size_t i = firstClipped + 1; i < lastClipped; ++i)
            {
                const PDFContentNodePointer& child = children[i];
                if (!clipped.count(child->getId()) && (child->hasClipEffect() || child->getLeak().isClipChanged))
                {
                    nodes->clear();
                    *errorText = tr("The shape covers objects on both sides of a clipping path, which clips everything painted after it. Select only the objects painted before it, or only those painted after it, then draw the shape again.");
                    return false;
                }
            }
        }
        return true;
    }
};

// ---------------------------------------------------------------- the tool Clipping Path

/// The tool Clipping Path (C; the frame -clip-draw)
class PDFAppEditContentClipTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentClipTool)

public:
    using H = PDFAppEditContentClipToolsHelper;

    explicit PDFAppEditContentClipTool(PDFAppEditContentContext* context) :
        PDFAppEditContentTool(context)
    {
    }

    virtual void deactivate() override
    {
        m_isPressed = false;
        endSnap();
    }

    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        m_isPressed = true;
        m_modifiers = event->modifiers();
        m_pressPoint = snapPoint(scenePoint, m_modifiers);
        m_currentPoint = m_pressPoint;
        update();
    }

    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override
    {
        m_modifiers = event->modifiers();
        if (m_isPressed)
        {
            m_currentPoint = snapPoint(scenePoint, m_modifiers);
            update();
        }
    }

    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton || !m_isPressed)
        {
            return;
        }
        m_modifiers = event->modifiers();
        m_currentPoint = snapPoint(scenePoint, m_modifiers);
        const std::optional<QRectF> box = getBox();
        m_isPressed = false;
        endSnap();
        update();
        if (!box)
        {
            return;
        }

        // MakeClippingGroup of the shape (form b) over the clipped objects, in the space of their container
        std::vector<PDFContentNodeReference> nodes;
        QString errorText;
        if (!H::getClippedNodes(getContext(), *box, &nodes, &errorText))
        {
            PDFAppEditContentNoticeRequest notice;
            notice.id = QStringLiteral("editContentClippingTool");
            notice.kind = PDFAppEditContentNoticeRequest::Kind::Event;
            notice.severity = PDFAppEditContentNoticeRequest::Severity::Information;
            notice.text = errorText;
            getContext()->showNotice(notice);
            return;
        }
        const std::optional<QTransform> containerToPage = nodes.empty() ? std::nullopt : H::getContainerToPage(getContext(), nodes.front().container);
        if (!containerToPage || !containerToPage->isInvertible())
        {
            return;
        }

        const PDFContentPath path = createPath(*box).transformed(containerToPage->inverted());
        const bool isEvenOdd = getContext()->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::CLIPPING_EVEN_ODD));
        if (getContext()->execute(PDFContentShapeCommands::createMakeClippingGroup(path, isEvenOdd, nodes)) && isAlive())
        {
            getController()->finishGesture();
        }
    }

    virtual void modifiersChanged(Qt::KeyboardModifiers modifiers) override
    {
        m_modifiers = modifiers;
        update();
    }

    virtual bool cancel() override
    {
        if (m_isPressed)
        {
            m_isPressed = false;
            endSnap();
            update();
            return true;
        }
        return false;
    }

    virtual bool isDragActive() const override { return m_isPressed; }

    virtual QString getStatusText() const override
    {
        return isEllipse() ? tr("Clipping path: drag a shape over the selected object · release to make the clipping group · Shift keeps a circle · Esc cancels")
                           : tr("Clipping path: drag a shape over the selected object · release to make the clipping group · Shift keeps a square · Esc cancels");
    }

    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override
    {
        PDFAppEditContentToolSelectionInfo info;
        info.badge = tr("New");
        info.title = tr("New clipping path");
        // The frame -clip-draw names one clipped object ("Ellipse · clips Form XObject"); more are counted
        const std::vector<PDFContentNodeReference> selection = getContext()->getChangeableSelection();
        const int count = int(qMin<size_t>(selection.size(), size_t(std::numeric_limits<int>::max())));
        const QString shape = isEllipse() ? tr("Ellipse") : tr("Rectangle");
        const PDFContentContainerPointer container = count == 1 ? getContext()->getSession()->getContainer(selection.front().container) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(selection.front().node) : PDFContentNodePointer();
        if (node)
        {
            info.subtitle = tr("%1 · clips %2").arg(shape, PDFAppEditContentCardTools::getKindTitle(*node, getContext()->getSession()->getDocument()));
        }
        else
        {
            info.subtitle = count > 0 ? tr("%1 · clips %Ln object(s)", nullptr, count).arg(shape) : tr("%1 · clips every object it covers").arg(shape);
        }
        info.note = tr("The shape is not painted. After the release the selected objects are shown only inside it and become a clipping group. Without a selection it clips every object it covers.");
        return info;
    }

    virtual QCursor getCursor(const QPointF& scenePoint) const override
    {
        Q_UNUSED(scenePoint);
        return QCursor(Qt::CrossCursor);
    }

    virtual QRectF getPreviewRectangle(qreal pixelSize) const override
    {
        const std::optional<QRectF> box = getBox();
        if (!box)
        {
            return QRectF();
        }
        const qreal margin = 8.0 * pixelSize;
        return box->adjusted(-margin, -margin, margin, margin);
    }

    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override
    {
        Q_UNUSED(paintContext);
        const std::optional<QRectF> box = getBox();
        if (!box)
        {
            return;
        }

        // The shape is shown as the dashed outline of a clipping path (1.5 px of the accent, the frame -clip-draw)
        PDFPainterStateGuard guard(painter);
        painter->setRenderHint(QPainter::Antialiasing);
        QPen pen(PDFThemeManager::getInstance()->getColor(PDFThemeColors::BgAccent));
        pen.setCosmetic(true);
        pen.setWidthF(1.5);
        pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        if (isEllipse())
        {
            painter->drawEllipse(*box);
        }
        else
        {
            painter->drawRect(*box);
        }
    }

private:
    bool isEllipse() const
    {
        return getContext()->getOptions()->getValue(QString::fromLatin1(PDFAppEditContentOptions::CLIPPING_SHAPE)).toString() == QLatin1String(H::SHAPE_ELLIPSE);
    }

    PDFContentPath createPath(const QRectF& box) const
    {
        return isEllipse() ? PDFContentShapes::createEllipse(box) : PDFContentShapes::createRectangle(box);
    }

    /// The box of the drag (Shift: a square / a circle); none for a click
    std::optional<QRectF> getBox() const
    {
        if (!m_isPressed)
        {
            return std::nullopt;
        }
        const PDFAppEditContentScene* scene = getContext()->getScene();
        const qreal pixelSize = scene ? scene->getPixelSize() : 1.0;
        QPointF delta = m_currentPoint - m_pressPoint;
        if (std::hypot(delta.x(), delta.y()) < QApplication::startDragDistance() * pixelSize)
        {
            return std::nullopt;
        }
        if (m_modifiers.testFlag(Qt::ShiftModifier))
        {
            const qreal side = qMax(std::abs(delta.x()), std::abs(delta.y()));
            delta = QPointF(delta.x() < 0.0 ? -side : side, delta.y() < 0.0 ? -side : side);
        }
        const QRectF box = QRectF(m_pressPoint, m_pressPoint + delta).normalized();
        return box.width() > 0.0 && box.height() > 0.0 ? std::optional<QRectF>(box) : std::nullopt;
    }

    bool m_isPressed = false;
    QPointF m_pressPoint;
    QPointF m_currentPoint;
    Qt::KeyboardModifiers m_modifiers = Qt::NoModifier;
};

// ---------------------------------------------------------------- entries

/// The tool Clipping Path of the toolbar (C)
class PDFAppEditContentClipToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentClipToolEntry)

public:
    PDFAppEditContentClipToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::CLIPPING_PATH, .place = Place::Toolbar, .order = 700,
                                              .translate = &PDFAppEditContentClipToolEntry::tr,
                                              .title = QT_TR_NOOP("Clipping Path"),
                                              .description = QT_TR_NOOP("Draw a shape; objects are shown only inside it"),
                                              .iconName = "clip-path", .key = QKeySequence(Qt::Key_C) })
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentClipTool>(context); }

    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        // The frame -clip-draw: Selection, Clipping, Arrange
        Q_UNUSED(context);
        using Ids = PDFAppEditContentCardIds;
        return { QString::fromLatin1(Ids::SELECTION), QString::fromLatin1(Ids::CLIPPING), QString::fromLatin1(Ids::ARRANGE) };
    }
};

/// Make Clipping Group (the context menu, the group of the grouping): the key object of the selection - a path - is the
/// clip, the other selected objects of its parent are clipped (form a of contract 2)
class PDFAppEditContentMakeClippingGroupEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentMakeClippingGroupEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentMakeClippingGroupEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::MAKE_CLIPPING_GROUP, .translate = &PDFAppEditContentMakeClippingGroupEntry::tr,
                                                .title = QT_TR_NOOP("Make Clipping Group"), .iconName = "clip-path",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_GROUPING, 300) } })
    {
    }

    /// The clip (the key object) and the clipped objects of the selection; false, when the selection has no such pair
    static bool getOperands(const PDFAppEditContentContext* context, PDFContentNodeReference* clip, std::vector<PDFContentNodeReference>* nodes)
    {
        const std::vector<PDFContentNodeReference> selection = context->getChangeableSelection();
        const PDFContentNodeReference key = context->getSelection()->getKeyNode();
        const PDFContentContainerPointer container = key.isValid() ? context->getSession()->getContainer(key.container) : PDFContentContainerPointer();
        const PDFContentNodePointer keyNode = container ? container->getNode(key.node) : PDFContentNodePointer();
        if (selection.size() < 2 || !keyNode || keyNode->getKind() != PDFContentNodeKind::Path || keyNode->hasClipEffect() ||
            std::find(selection.cbegin(), selection.cend(), key) == selection.cend())
        {
            return false;
        }

        *clip = key;
        nodes->clear();
        for (const PDFContentNodeReference& node : selection)
        {
            if (node != key)
            {
                nodes->push_back(node);
            }
        }
        return true;
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        PDFContentNodeReference clip;
        std::vector<PDFContentNodeReference> nodes;
        return context->isEditingAllowed() && getOperands(context, &clip, &nodes);
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        PDFContentNodeReference clip;
        std::vector<PDFContentNodeReference> nodes;
        if (getOperands(context, &clip, &nodes))
        {
            context->execute(PDFContentShapeCommands::createMakeClippingGroup(clip, std::move(nodes)));
        }
    }
};

/// Release (the button of the card Clipping): ReleaseClipping of the selected clipping group
class PDFAppEditContentReleaseClippingEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentReleaseClippingEntry)

public:
    PDFAppEditContentReleaseClippingEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::RELEASE_CLIPPING, .translate = &PDFAppEditContentReleaseClippingEntry::tr,
                                                .title = QT_TR_NOOP("Release"), .iconName = "clip-path" })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return PDFAppEditContentClipToolsHelper::getSelectedClippingGroup(context).isValid(); }
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context->isEditingAllowed() && isVisible(context); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const PDFContentNodeReference group = PDFAppEditContentClipToolsHelper::getSelectedClippingGroup(context);
        if (group.isValid())
        {
            context->execute(PDFContentShapeCommands::createReleaseClippingGroup(group));
        }
    }
};

/// Edit Clipping Path (the button of the card Clipping): the tool of the nodes with the clip of the selected group
class PDFAppEditContentEditClippingPathEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentEditClippingPathEntry)

public:
    PDFAppEditContentEditClippingPathEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::EDIT_CLIPPING_PATH, .translate = &PDFAppEditContentEditClippingPathEntry::tr,
                                                .title = QT_TR_NOOP("Edit Clipping Path"), .iconName = "node-edit" })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return PDFAppEditContentClipToolsHelper::getSelectedClippingGroup(context).isValid(); }
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context->isEditingAllowed() && isVisible(context); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const PDFContentNodeReference group = PDFAppEditContentClipToolsHelper::getSelectedClippingGroup(context);
        const PDFContentContainerPointer container = group.isValid() ? context->getSession()->getContainer(group.container) : PDFContentContainerPointer();
        if (!container)
        {
            return;
        }

        PDFAppEditContentToolRequest request;
        request.target = PDFContentNodeReference{ group.container, PDFContentShapeCommands::getClippingPath(*container, group.node) };
        context->getToolController()->activateTool(QString::fromLatin1(PDFAppEditContentToolIds::NODES), request);
    }
};

void PDFAppEditContentClipTools::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addTool(std::make_unique<PDFAppEditContentClipToolEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentMakeClippingGroupEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentReleaseClippingEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentEditClippingPathEntry>());
}

}   // namespace pdf
