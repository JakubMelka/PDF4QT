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

// Edit Content, stage E3, package P32: the service of snapping and of the guides, the overlays of the grid, of the
// guides and of the snap lines, the rows of the menu View (the frames -snapping, -grid-rulers, -menus-view, -pen).

#include "pdfappeditcontentgrid.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfcontenteditsession.h"
#include "pdfpainterutils.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include <QFontMetricsF>
#include <QGraphicsItem>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionGraphicsItem>

#include <cmath>

namespace pdf
{

/// Helpers of this file (static functions only)
class PDFAppEditContentGridHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGridHelper)

public:
    PDFAppEditContentGridHelper() = delete;

    /// The overlays cover the whole canvas (a guide spans it; the scene repaints only the areas it is asked to)
    static constexpr qreal OVERLAY_EXTENT = 1.0e6;

    /// The lines of the grid are at least this far apart on the screen (pixels); a denser grid draws every n-th line
    static constexpr qreal MINIMUM_GRID_PIXELS = 4.0;

    /// The margin of the labels around the lines of a snap (pixels; the labels are at most this wide)
    static constexpr qreal LABEL_MARGIN = 240.0;

    /// The snap mark of a point (the frame -pen: a circle of 14 px, a line of 2 px) and the labels (radius 4, padding
    /// 2 / 5, 6 px from what they describe)
    static constexpr qreal MARK_DIAMETER = 14.0;
    static constexpr qreal MARK_WIDTH = 2.0;
    static constexpr qreal LABEL_RADIUS = 4.0;
    static constexpr qreal LABEL_PADDING_X = 5.0;
    static constexpr qreal LABEL_PADDING_Y = 2.0;
    static constexpr qreal LABEL_GAP = 6.0;
    static constexpr int LABEL_FONT_SIZE = 10;

    /// The grid is drawn and snaps: SHOW_GRID
    static bool isGridShown(const PDFAppEditContentContext* context)
    {
        return context && context->getOptions()->getBool(QLatin1String(PDFAppEditContentOptions::SHOW_GRID));
    }

    static bool isGuidesShown(const PDFAppEditContentContext* context)
    {
        return context && context->getOptions()->getBool(QLatin1String(PDFAppEditContentOptions::SHOW_GUIDES));
    }

    /// The spacing of the grid in points (the stored option; nothing for a spacing, which is not finite or not positive)
    static std::optional<qreal> getGridSpacing(const PDFAppEditContentContext* context)
    {
        bool isValid = false;
        const qreal spacing = context ? context->getOptions()->getValue(QLatin1String(PDFAppEditContentOptions::GRID_SPACING)).toDouble(&isValid) : 0.0;
        if (!isValid || !std::isfinite(spacing) || spacing <= 0.0)
        {
            return std::nullopt;
        }
        return spacing;
    }

    /// The crossing of the grid and the zero of the rulers: the lower left or the upper left corner of the crop box
    /// (the option GRID_ORIGIN; the y axis of the page space is up)
    static QPointF getOrigin(const PDFAppEditContentContext* context, const QRectF& pageBox)
    {
        const QString origin = context ? context->getOptions()->getValue(QLatin1String(PDFAppEditContentOptions::GRID_ORIGIN)).toString() : QString();
        const QRectF box = pageBox.normalized();
        return origin == QLatin1String("top-left") ? QPointF(box.left(), box.bottom()) : QPointF(box.left(), box.top());
    }

    /// The noun of an object for the texts of an edge ("the text", "the path")
    static QString getObjectNoun(const PDFContentNode* node)
    {
        switch (node ? node->getKind() : PDFContentNodeKind::Opaque)
        {
            case PDFContentNodeKind::TextObject:
                return tr("the text");
            case PDFContentNodeKind::Path:
                return tr("the path");
            case PDFContentNodeKind::Image:
                return tr("the image");
            case PDFContentNodeKind::Shading:
                return tr("the shading");
            case PDFContentNodeKind::FormUse:
                return tr("the form");
            default:
                return tr("the object");
        }
    }

    /// A vertical or a horizontal line of the device moved to the centers of its pixels (a line of 1 px is drawn
    /// sharp, not over two half pixels)
    static QLineF alignToPixels(const QLineF& line)
    {
        QLineF result = line;
        if (std::abs(line.dx()) < 0.5)
        {
            const qreal x = std::floor((line.x1() + line.x2()) * 0.5) + 0.5;
            result.setLine(x, line.y1(), x, line.y2());
        }
        else if (std::abs(line.dy()) < 0.5)
        {
            const qreal y = std::floor((line.y1() + line.y2()) * 0.5) + 0.5;
            result.setLine(line.x1(), y, line.x2(), y);
        }
        return result;
    }

    /// Unites the box of a line (grown by 1) with the rectangle; nothing for a null line
    static void uniteLine(QRectF* rectangle, const QLineF& line)
    {
        if (!line.isNull())
        {
            const QRectF box = QRectF(line.p1(), line.p2()).normalized().adjusted(-1.0, -1.0, 1.0, 1.0);
            *rectangle = rectangle->isNull() ? box : rectangle->united(box);
        }
    }

    /// The two answers draw the same lines and labels (no repaint is needed)
    static bool isSameDrawing(const PDFContentSnapResult& left, const PDFContentSnapResult& right)
    {
        if (left.horizontal.line != right.horizontal.line || left.vertical.line != right.vertical.line ||
            left.horizontal.kind != right.horizontal.kind || left.vertical.kind != right.vertical.kind ||
            left.position != right.position || left.spacings.size() != right.spacings.size())
        {
            return false;
        }
        for (size_t i = 0; i < left.spacings.size(); ++i)
        {
            if (left.spacings[i].line != right.spacings[i].line || left.spacings[i].node != right.spacings[i].node)
            {
                return false;
            }
        }
        return true;
    }

    /// A label of the canvas in the coordinates of the device: a rounded rectangle of \p fill with the text in the
    /// color of a text on an accent. \p anchor is the point the label stands at; \p alignment says, which corner or edge
    /// of the label it is (Qt::AlignLeft | Qt::AlignVCenter: the label begins at the anchor, centered vertically).
    static void drawLabel(QPainter* painter, const QString& text, const QPointF& anchor, Qt::Alignment alignment, const QColor& fill)
    {
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, LABEL_FONT_SIZE);
        const QFontMetricsF metrics(font);
        const QSizeF size(metrics.horizontalAdvance(text) + 2.0 * LABEL_PADDING_X, metrics.height() + 2.0 * LABEL_PADDING_Y);
        QPointF topLeft = anchor;
        if (alignment.testFlag(Qt::AlignRight))
        {
            topLeft.rx() -= size.width();
        }
        else if (alignment.testFlag(Qt::AlignHCenter))
        {
            topLeft.rx() -= size.width() * 0.5;
        }
        if (alignment.testFlag(Qt::AlignBottom))
        {
            topLeft.ry() -= size.height();
        }
        else if (alignment.testFlag(Qt::AlignVCenter))
        {
            topLeft.ry() -= size.height() * 0.5;
        }

        const QRectF rectangle(topLeft, size);
        painter->setPen(Qt::NoPen);
        painter->setBrush(fill);
        painter->drawRoundedRect(rectangle, LABEL_RADIUS, LABEL_RADIUS);
        painter->setFont(font);
        painter->setPen(PDFThemeManager::getInstance()->getColor(PDFThemeColors::IconOnAccent));
        painter->drawText(rectangle, Qt::AlignCenter, text);
    }
};

// ---------------------------------------------------------------- PDFAppEditContentSnapping

PDFAppEditContentSnapping::PDFAppEditContentSnapping(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    m_context(context)
{
    setObjectName(QStringLiteral("editContentSnapping"));
    if (!context)
    {
        return;
    }

    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentSnapping::onSessionReplaced);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentSnapping::onPageChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentSnapping::onContainerChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::previewActiveChanged, this, &PDFAppEditContentSnapping::onPreviewActiveChanged);
    PDFDeferredDeletion::connect(context->getOptions(), &PDFAppEditContentOptions::changed, this, &PDFAppEditContentSnapping::onOptionChanged);
    PDFDeferredDeletion::connect(context->getSelection(), &PDFAppEditContentSelection::changed, this, &PDFAppEditContentSnapping::onSelectionChanged);
    PDFDeferredDeletion::connect(context->getToolController(), &PDFAppEditContentToolController::activeToolChanged, this, &PDFAppEditContentSnapping::onActiveToolChanged);
    connectSession();
}

PDFAppEditContentSnapping::~PDFAppEditContentSnapping() = default;

PDFAppEditContentSnapping* PDFAppEditContentSnapping::getInstance(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentSnapping*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::SNAPPING))) : nullptr;
}

void PDFAppEditContentSnapping::connectSession()
{
    if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
    {
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::editorStateChanged, this, &PDFAppEditContentSnapping::onEditorStateChanged, Qt::UniqueConnection);
    }
}

PDFContentSnapOptions PDFAppEditContentSnapping::getOptions() const
{
    using H = PDFAppEditContentGridHelper;

    PDFContentSnapOptions options;
    const PDFAppEditContentContext* context = m_context.data();
    if (!context)
    {
        options.isSnapToObjects = false;
        return options;
    }

    const PDFAppEditContentOptions* values = context->getOptions();
    options.isSnapToObjects = values->getBool(QLatin1String(PDFAppEditContentOptions::SNAP_TO_OBJECTS));
    options.isSnapToGrid = H::isGridShown(context) && values->getBool(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GRID));
    options.isSnapToGuides = H::isGuidesShown(context) && values->getBool(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GUIDES));

    const PDFAppEditContentView* view = context->getView();
    options.tolerance = SNAP_TOLERANCE * (view ? view->getPixelSize() : 1.0);
    options.pageBox = PDFAppEditContentCardTools::getPageBox(context);
    options.gridSpacing = H::getGridSpacing(context).value_or(0.0);
    options.gridOrigin = H::getOrigin(context, options.pageBox);
    if (options.isSnapToGuides)
    {
        options.verticalGuides = getGuides(Qt::Vertical);
        options.horizontalGuides = getGuides(Qt::Horizontal);
    }
    return options;
}

const PDFContentSnapIndex* PDFAppEditContentSnapping::ensureIndex()
{
    const PDFAppEditContentContext* context = m_context.data();
    const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
    const std::optional<QTransform> matrix = container ? PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), container->getKey(), context->getIsolationPath())
                                                       : std::optional<QTransform>();
    if (!container || !matrix)
    {
        m_index.reset();
        return nullptr;
    }

    // Once per version of the container, per edited root and per matrix of the isolation path - never per move
    const PDFContentNodeId root = context->getEditedRoot().node;
    if (m_index && m_indexKey == container->getKey() && m_indexVersion == container->getVersion() && m_indexRoot == root && m_indexMatrix == *matrix)
    {
        return m_index.get();
    }

    m_index = PDFContentSnapIndex::create(*container, root, *matrix);
    m_indexKey = container->getKey();
    m_indexVersion = container->getVersion();
    m_indexRoot = root;
    m_indexMatrix = *matrix;
    ++m_indexBuildCount;
    m_isHiddenDirty = true;
    m_isExcludedValid = false;
    return m_index.get();
}

void PDFAppEditContentSnapping::updateExcludedNodes(const std::vector<PDFContentNodeReference>& excludedNodes)
{
    const PDFAppEditContentContext* context = m_context.data();
    const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
    if (!container)
    {
        m_queryOptions.excludedNodes.clear();
        m_isExcludedValid = false;
        return;
    }

    // The leaves hidden in the editor: one walk over the edited root after a change of the state of the editor or a
    // new index (each node once, not deeper than the depth limit of the core)
    if (m_isHiddenDirty)
    {
        m_hiddenLeaves.clear();
        const PDFContentEditSession* session = context->getSession();
        const PDFContentNodePointer root = container->getNode(context->getEditedRoot().node);
        struct Item
        {
            const PDFContentNode* node = nullptr;
            int depth = 0;
            bool isHidden = false;
        };
        std::vector<Item> stack;
        if (root)
        {
            stack.push_back(Item{ root.get(), 0, false });
        }
        while (!stack.empty())
        {
            const Item item = stack.back();
            stack.pop_back();
            const bool isHidden = item.isHidden || session->isNodeHidden(PDFContentNodeReference{ container->getKey(), item.node->getId() });
            if (isHidden)
            {
                m_hiddenLeaves.insert(item.node->getId());
            }
            if (item.depth <= PDFContentContainer::MAXIMUM_DEPTH + 2)
            {
                for (const PDFContentNodePointer& child : item.node->getChildren())
                {
                    stack.push_back(Item{ child.get(), item.depth + 1, isHidden });
                }
            }
        }
        m_isHiddenDirty = false;
        m_isExcludedValid = false;
    }

    if (m_isExcludedValid && excludedNodes == m_excludedReferences)
    {
        return;
    }

    // The given nodes with their subtrees (a moved group excludes its leaves), once per gesture
    std::set<PDFContentNodeId> excluded = m_hiddenLeaves;
    std::vector<std::pair<const PDFContentNode*, int>> stack;
    for (const PDFContentNodeReference& reference : excludedNodes)
    {
        const PDFContentNodePointer node = reference.container == container->getKey() ? container->getNode(reference.node) : PDFContentNodePointer();
        if (node)
        {
            stack.emplace_back(node.get(), 0);
        }
    }
    while (!stack.empty())
    {
        const auto [node, depth] = stack.back();
        stack.pop_back();
        if (!excluded.insert(node->getId()).second || depth > PDFContentContainer::MAXIMUM_DEPTH + 2)
        {
            continue;
        }
        for (const PDFContentNodePointer& child : node->getChildren())
        {
            stack.emplace_back(child.get(), depth + 1);
        }
    }

    m_queryOptions.excludedNodes = std::move(excluded);
    m_excludedReferences = excludedNodes;
    m_isExcludedValid = true;
}

QPointF PDFAppEditContentSnapping::snapPoint(const QPointF& pagePoint, const std::vector<PDFContentNodeReference>& excludedNodes)
{
    if (!m_context || !m_context->isEditingAllowed())
    {
        endSnap();
        return pagePoint;
    }

    const PDFContentSnapIndex* index = ensureIndex();
    updateExcludedNodes(excludedNodes);
    PDFContentSnapOptions options = getOptions();
    options.excludedNodes = std::move(m_queryOptions.excludedNodes);
    m_queryOptions = std::move(options);
    const PDFContentSnapResult result = PDFContentSnapEngine::snapPoint(index, m_queryOptions, pagePoint);
    setResult(result, true);
    return result.position;
}

QPointF PDFAppEditContentSnapping::snapRectangle(const QRectF& pageRectangle, PDFContentSnapEdges movingEdges, const std::vector<PDFContentNodeReference>& excludedNodes)
{
    if (!m_context || !m_context->isEditingAllowed())
    {
        endSnap();
        return QPointF();
    }

    const PDFContentSnapIndex* index = ensureIndex();
    updateExcludedNodes(excludedNodes);
    PDFContentSnapOptions options = getOptions();
    options.excludedNodes = std::move(m_queryOptions.excludedNodes);
    m_queryOptions = std::move(options);
    const PDFContentSnapResult result = PDFContentSnapEngine::snapRectangle(index, m_queryOptions, pageRectangle, movingEdges);
    setResult(result, false);
    return result.offset;
}

void PDFAppEditContentSnapping::setResult(const PDFContentSnapResult& result, bool isPoint)
{
    using H = PDFAppEditContentGridHelper;

    // The lines are shown while something snapped; the scene repaints the old and the new lines only when they differ
    const bool isShown = result.isSnapped() || !result.spacings.empty();
    if (isShown == m_isSnapShown && (!isShown || (isPoint == m_isLastQueryPoint && H::isSameDrawing(result, m_lastResult))))
    {
        m_lastResult = result;
        m_isLastQueryPoint = isPoint;
        return;
    }

    const QRectF oldRectangle = getResultRectangle(m_lastResult, m_isSnapShown);
    m_lastResult = result;
    m_isLastQueryPoint = isPoint;
    m_isSnapShown = isShown;
    updateScene(oldRectangle.united(getResultRectangle(m_lastResult, m_isSnapShown)));
}

void PDFAppEditContentSnapping::endSnap()
{
    if (!m_isSnapShown)
    {
        m_lastResult = PDFContentSnapResult();
        return;
    }

    const QRectF rectangle = getResultRectangle(m_lastResult, m_isSnapShown);
    m_isSnapShown = false;
    m_lastResult = PDFContentSnapResult();
    updateScene(rectangle);
}

QRectF PDFAppEditContentSnapping::getResultRectangle(const PDFContentSnapResult& result, bool isShown) const
{
    if (!isShown)
    {
        return QRectF();
    }

    using H = PDFAppEditContentGridHelper;

    QRectF rectangle;
    H::uniteLine(&rectangle, result.horizontal.line);
    H::uniteLine(&rectangle, result.vertical.line);
    for (const PDFContentSnapSpacing& spacing : result.spacings)
    {
        H::uniteLine(&rectangle, spacing.line);
    }
    if (result.horizontal.kind == PDFContentSnapTargetKind::Point)
    {
        H::uniteLine(&rectangle, QLineF(result.position - QPointF(1.0, 1.0), result.position + QPointF(1.0, 1.0)));
    }

    const PDFAppEditContentView* view = m_context ? m_context->getView() : nullptr;
    const qreal margin = PDFAppEditContentGridHelper::LABEL_MARGIN * (view ? view->getPixelSize() : 1.0);
    return rectangle.adjusted(-margin, -margin, margin, margin);
}

void PDFAppEditContentSnapping::updateScene(const QRectF& rectangle)
{
    PDFAppEditContentScene* scene = m_context ? m_context->getScene() : nullptr;
    if (scene && !rectangle.isNull())
    {
        scene->update(rectangle);
    }
}

void PDFAppEditContentSnapping::updateWholeScene()
{
    if (PDFAppEditContentScene* scene = m_context ? m_context->getScene() : nullptr)
    {
        scene->update();
    }
}

QString PDFAppEditContentSnapping::getNodeTitle(PDFContentNodeId node) const
{
    const PDFContentContainerPointer container = m_context ? m_context->getContainer() : PDFContentContainerPointer();
    const PDFContentNodePointer target = container ? container->getNode(node) : PDFContentNodePointer();
    if (!target)
    {
        return PDFAppEditContentGridHelper::tr("object");
    }
    return PDFAppEditContentCardTools::getKindTitle(*target, m_context->getSession()->getDocument());
}

QString PDFAppEditContentSnapping::getTargetText(const PDFContentSnapTarget& target, bool isVertical) const
{
    using H = PDFAppEditContentGridHelper;
    using Feature = PDFContentSnapFeature;

    const PDFContentContainerPointer container = m_context ? m_context->getContainer() : PDFContentContainerPointer();
    const PDFContentNodePointer node = container && target.node.isValid() ? container->getNode(target.node) : PDFContentNodePointer();
    const QString noun = H::getObjectNoun(node.get());
    switch (target.kind)
    {
        case PDFContentSnapTargetKind::Edge:
            if (isVertical)
            {
                return target.feature == Feature::LowEdge ? H::tr("the left edge of %1").arg(noun) : H::tr("the right edge of %1").arg(noun);
            }
            return target.feature == Feature::LowEdge ? H::tr("the bottom edge of %1").arg(noun) : H::tr("the top edge of %1").arg(noun);

        case PDFContentSnapTargetKind::Center:
            return H::tr("the center of %1").arg(noun);

        case PDFContentSnapTargetKind::Baseline:
            return H::tr("the baseline of %1").arg(noun);

        case PDFContentSnapTargetKind::PageEdge:
            if (isVertical)
            {
                return target.feature == Feature::LowEdge ? H::tr("the left edge of the page") : H::tr("the right edge of the page");
            }
            return target.feature == Feature::LowEdge ? H::tr("the bottom edge of the page") : H::tr("the top edge of the page");

        case PDFContentSnapTargetKind::PageCenter:
            return H::tr("the center of the page");

        case PDFContentSnapTargetKind::Grid:
            return H::tr("the grid");

        case PDFContentSnapTargetKind::Guide:
            return H::tr("a guide");

        case PDFContentSnapTargetKind::Point:
        case PDFContentSnapTargetKind::Spacing:
        case PDFContentSnapTargetKind::None:
            break;
    }
    return QString();
}

QString PDFAppEditContentSnapping::getPointLabel() const
{
    using H = PDFAppEditContentGridHelper;

    if (!m_isSnapShown || m_lastResult.horizontal.kind != PDFContentSnapTargetKind::Point)
    {
        return QString();
    }

    const QString title = getNodeTitle(m_lastResult.horizontal.node);
    switch (m_lastResult.horizontal.feature)
    {
        case PDFContentSnapFeature::Corner:
            return H::tr("Corner of %1").arg(title);
        case PDFContentSnapFeature::EdgeMiddle:
            return H::tr("Middle of an edge of %1").arg(title);
        case PDFContentSnapFeature::BoxCenter:
            return H::tr("Center of %1").arg(title);
        default:
            return H::tr("Node of %1").arg(title);
    }
}

QString PDFAppEditContentSnapping::getSpacingLabel(const PDFContentSnapSpacing& spacing) const
{
    const double factor = PDFAppEditContentCardTools::getUnitFactor(m_context);
    return PDFAppEditContentGridHelper::tr("%1 %2").arg(PDFAppEditContentCardTools::formatReal(spacing.length / factor, 1), PDFAppEditContentCardTools::getUnitSuffix(m_context));
}

QString PDFAppEditContentSnapping::getEmbeddedTargetText(const PDFContentSnapTarget& target, bool isVertical) const
{
    using H = PDFAppEditContentGridHelper;
    using Feature = PDFContentSnapFeature;

    // The frame -new-shape: "Rectangle: release to finish · the left edge is aligned with the text · ..."
    const PDFContentContainerPointer container = m_context ? m_context->getContainer() : PDFContentContainerPointer();
    const PDFContentNodePointer node = container && target.node.isValid() ? container->getNode(target.node) : PDFContentNodePointer();
    const QString noun = H::getObjectNoun(node.get());
    switch (target.kind)
    {
        case PDFContentSnapTargetKind::Edge:
            if (isVertical)
            {
                return target.feature == Feature::LowEdge ? H::tr("the left edge is aligned with %1").arg(noun) : H::tr("the right edge is aligned with %1").arg(noun);
            }
            return target.feature == Feature::LowEdge ? H::tr("the bottom edge is aligned with %1").arg(noun) : H::tr("the top edge is aligned with %1").arg(noun);

        case PDFContentSnapTargetKind::Center:
            return H::tr("the center is aligned with %1").arg(noun);

        case PDFContentSnapTargetKind::Baseline:
            return H::tr("aligned with the baseline of %1").arg(noun);

        case PDFContentSnapTargetKind::PageEdge:
            if (isVertical)
            {
                return target.feature == Feature::LowEdge ? H::tr("the left edge is aligned with the page") : H::tr("the right edge is aligned with the page");
            }
            return target.feature == Feature::LowEdge ? H::tr("the bottom edge is aligned with the page") : H::tr("the top edge is aligned with the page");

        case PDFContentSnapTargetKind::PageCenter:
            return H::tr("the center is aligned with the page");

        case PDFContentSnapTargetKind::Grid:
            return H::tr("snapped to the grid");

        case PDFContentSnapTargetKind::Guide:
            return H::tr("snapped to a guide");

        case PDFContentSnapTargetKind::Point:
        case PDFContentSnapTargetKind::Spacing:
        case PDFContentSnapTargetKind::None:
            break;
    }
    return QString();
}

QString PDFAppEditContentSnapping::getSnapText() const
{
    return getAnswerText(false);
}

QString PDFAppEditContentSnapping::getEmbeddedSnapText() const
{
    return getAnswerText(true);
}

QString PDFAppEditContentSnapping::getSnappedPointText() const
{
    using H = PDFAppEditContentGridHelper;

    if (!m_isSnapShown || !m_context || m_lastResult.horizontal.kind != PDFContentSnapTargetKind::Point)
    {
        return QString();
    }

    // The frame -pen: "3 nodes · the next node snaps to a corner"
    switch (m_lastResult.horizontal.feature)
    {
        case PDFContentSnapFeature::Corner:
            return H::tr("a corner");
        case PDFContentSnapFeature::EdgeMiddle:
            return H::tr("the middle of an edge");
        case PDFContentSnapFeature::BoxCenter:
            return H::tr("a center");
        default:
            return H::tr("a node");
    }
}

QString PDFAppEditContentSnapping::getAnswerText(bool isEmbedded) const
{
    using H = PDFAppEditContentGridHelper;

    if (!m_isSnapShown || !m_context)
    {
        return QString();
    }

    // A point: "Snapped to a corner of Shading" (the frame -pen; in a sentence "snapped to a corner of Shading")
    QStringList parts;
    if (m_lastResult.horizontal.kind == PDFContentSnapTargetKind::Point)
    {
        const QString title = getNodeTitle(m_lastResult.horizontal.node);
        QString point;
        switch (m_lastResult.horizontal.feature)
        {
            case PDFContentSnapFeature::Corner:
                point = H::tr("a corner of %1").arg(title);
                break;
            case PDFContentSnapFeature::EdgeMiddle:
                point = H::tr("the middle of an edge of %1").arg(title);
                break;
            case PDFContentSnapFeature::BoxCenter:
                point = H::tr("the center of %1").arg(title);
                break;
            default:
                point = H::tr("a node of %1").arg(title);
                break;
        }
        if (isEmbedded)
        {
            return H::tr("snapped to %1").arg(point);
        }
        parts << point;
    }
    else
    {
        // Each axis, then the spacing labels: "Snapped to the left edge of the text and 21 pt below Shading" (-snapping)
        const QString horizontal = isEmbedded ? getEmbeddedTargetText(m_lastResult.horizontal, true) : getTargetText(m_lastResult.horizontal, true);
        const QString vertical = isEmbedded ? getEmbeddedTargetText(m_lastResult.vertical, false) : getTargetText(m_lastResult.vertical, false);
        if (!horizontal.isEmpty())
        {
            parts << horizontal;
        }
        if (!vertical.isEmpty() && vertical != horizontal)
        {
            parts << vertical;
        }
        for (const PDFContentSnapSpacing& spacing : m_lastResult.spacings)
        {
            const QString length = getSpacingLabel(spacing);
            const QString title = getNodeTitle(spacing.node);
            const QPointF direction = spacing.line.p2() - spacing.line.p1();
            if (std::abs(direction.y()) >= std::abs(direction.x()))
            {
                parts << (direction.y() > 0.0 ? H::tr("%1 below %2").arg(length, title) : H::tr("%1 above %2").arg(length, title));
            }
            else
            {
                parts << (direction.x() > 0.0 ? H::tr("%1 left of %2").arg(length, title) : H::tr("%1 right of %2").arg(length, title));
            }
        }
    }

    if (parts.isEmpty())
    {
        return QString();
    }

    QString text = parts.front();
    for (qsizetype i = 1; i < parts.size(); ++i)
    {
        text = H::tr("%1 and %2").arg(text, parts[i]);
    }
    return isEmbedded ? text : H::tr("Snapped to %1").arg(text);
}

std::vector<PDFReal> PDFAppEditContentSnapping::getGuides(Qt::Orientation orientation) const
{
    const PDFInteger pageIndex = m_context ? m_context->getPageIndex() : -1;
    const auto it = m_guides.find(pageIndex);
    if (it == m_guides.cend())
    {
        return std::vector<PDFReal>();
    }
    return orientation == Qt::Vertical ? it->second.vertical : it->second.horizontal;
}

int PDFAppEditContentSnapping::addGuide(Qt::Orientation orientation, PDFReal position)
{
    const PDFInteger pageIndex = m_context ? m_context->getPageIndex() : -1;
    if (pageIndex < 0 || !std::isfinite(position))
    {
        return -1;
    }

    PageGuides& guides = m_guides[pageIndex];
    std::vector<PDFReal>& positions = orientation == Qt::Vertical ? guides.vertical : guides.horizontal;
    if (positions.size() >= PDFContentSnapEngine::MAXIMUM_GUIDES)
    {
        return -1;
    }

    positions.push_back(position);
    const int index = int(positions.size()) - 1;
    updateWholeScene();
    if (m_context)
    {
        m_context->getToolController()->requestStateUpdate();
    }
    Q_EMIT guidesChanged();
    return index;
}

void PDFAppEditContentSnapping::moveGuide(Qt::Orientation orientation, int index, PDFReal position)
{
    moveGuide(m_context ? m_context->getPageIndex() : -1, orientation, index, position);
}

void PDFAppEditContentSnapping::moveGuide(PDFInteger pageIndex, Qt::Orientation orientation, int index, PDFReal position)
{
    const auto it = m_guides.find(pageIndex);
    if (it == m_guides.end() || !std::isfinite(position))
    {
        return;
    }

    std::vector<PDFReal>& positions = orientation == Qt::Vertical ? it->second.vertical : it->second.horizontal;
    if (index < 0 || size_t(index) >= positions.size() || positions[size_t(index)] == position)
    {
        return;
    }

    positions[size_t(index)] = position;
    updateWholeScene();
    Q_EMIT guidesChanged();
}

void PDFAppEditContentSnapping::removeGuide(Qt::Orientation orientation, int index)
{
    const PDFInteger pageIndex = m_context ? m_context->getPageIndex() : -1;
    const auto it = m_guides.find(pageIndex);
    if (it == m_guides.end())
    {
        return;
    }

    std::vector<PDFReal>& positions = orientation == Qt::Vertical ? it->second.vertical : it->second.horizontal;
    if (index < 0 || size_t(index) >= positions.size())
    {
        return;
    }

    positions.erase(positions.begin() + index);
    updateWholeScene();
    if (m_context)
    {
        m_context->getToolController()->requestStateUpdate();
    }
    Q_EMIT guidesChanged();
}

std::optional<std::pair<Qt::Orientation, int>> PDFAppEditContentSnapping::findGuide(const QPointF& pagePoint, qreal tolerance) const
{
    if (!PDFAppEditContentGridHelper::isGuidesShown(m_context) || m_context->isPreviewActive())
    {
        return std::nullopt;
    }

    std::optional<std::pair<Qt::Orientation, int>> result;
    qreal best = tolerance;
    for (const Qt::Orientation orientation : { Qt::Vertical, Qt::Horizontal })
    {
        const std::vector<PDFReal> guides = getGuides(orientation);
        const qreal coordinate = orientation == Qt::Vertical ? pagePoint.x() : pagePoint.y();
        for (size_t i = 0; i < guides.size(); ++i)
        {
            const qreal distance = std::abs(guides[i] - coordinate);
            if (distance <= best)
            {
                best = distance;
                result = std::make_pair(orientation, int(i));
            }
        }
    }
    return result;
}

void PDFAppEditContentSnapping::setDraggedGuide(Qt::Orientation orientation, std::optional<PDFReal> position)
{
    if (position && !std::isfinite(*position))
    {
        position.reset();
    }
    if (m_draggedOrientation == orientation && m_draggedGuide == position)
    {
        return;
    }

    m_draggedOrientation = orientation;
    m_draggedGuide = position;
    updateWholeScene();
}

std::optional<PDFReal> PDFAppEditContentSnapping::getDraggedGuide(Qt::Orientation* orientation) const
{
    if (orientation)
    {
        *orientation = m_draggedOrientation;
    }
    return m_draggedGuide;
}

QString PDFAppEditContentSnapping::getGridStatusText() const
{
    using H = PDFAppEditContentGridHelper;

    const PDFAppEditContentContext* context = m_context.data();
    if (!context || !context->getSelection()->isEmpty() || context->isPreviewActive())
    {
        return QString();
    }

    const PDFAppEditContentOptions* options = context->getOptions();
    const bool isRulers = options->getBool(QLatin1String(PDFAppEditContentOptions::SHOW_RULERS));
    const bool isGrid = H::isGridShown(context);
    if (!isRulers && !isGrid)
    {
        return QString();
    }

    // The frame -grid-rulers: "Grid 36 pt · rulers in points · 2 guides · drag a guide out of a ruler"
    QStringList parts;
    const double factor = PDFAppEditContentCardTools::getUnitFactor(context);
    if (isGrid)
    {
        parts << H::tr("Grid %1 %2").arg(PDFAppEditContentCardTools::formatReal(H::getGridSpacing(context).value_or(0.0) / factor, 2), PDFAppEditContentCardTools::getUnitSuffix(context));
    }
    if (isRulers)
    {
        const QString unit = options->getValue(QLatin1String(PDFAppEditContentOptions::UNITS)).toString();
        const QString unitName = unit == QLatin1String("mm") ? H::tr("millimeters") : (unit == QLatin1String("in") ? H::tr("inches") : H::tr("points"));
        parts << (isGrid ? H::tr("rulers in %1").arg(unitName) : H::tr("Rulers in %1").arg(unitName));
    }
    const int guideCount = int(getGuides(Qt::Vertical).size() + getGuides(Qt::Horizontal).size());
    if (H::isGuidesShown(context) && guideCount > 0)
    {
        parts << H::tr("%Ln guide(s)", nullptr, guideCount);
    }
    if (isRulers)
    {
        parts << H::tr("drag a guide out of a ruler");
    }
    return parts.join(H::tr(" · "));
}

void PDFAppEditContentSnapping::onSessionReplaced()
{
    // A new session: its nodes are other ones (the guides of the pages stay - the pages are the same)
    connectSession();
    endSnap();
    m_index.reset();
    m_isHiddenDirty = true;
    m_isExcludedValid = false;
}

void PDFAppEditContentSnapping::onPageChanged()
{
    endSnap();
    m_draggedGuide.reset();
    updateWholeScene();
    Q_EMIT guidesChanged();
}

void PDFAppEditContentSnapping::onContainerChanged()
{
    endSnap();
    m_isHiddenDirty = true;
    m_isExcludedValid = false;
}

void PDFAppEditContentSnapping::onEditorStateChanged()
{
    // Hidden or shown nodes: the excluded set is made again at the next query
    m_isHiddenDirty = true;
    m_isExcludedValid = false;
}

void PDFAppEditContentSnapping::onOptionChanged(const QString& name)
{
    // The grid and the guides are drawn by the options; the status bar of the grid follows them (from the event loop)
    const bool isDrawn = name == QLatin1String(PDFAppEditContentOptions::SHOW_GRID) || name == QLatin1String(PDFAppEditContentOptions::GRID_SPACING) ||
                         name == QLatin1String(PDFAppEditContentOptions::GRID_ORIGIN) || name == QLatin1String(PDFAppEditContentOptions::SHOW_GUIDES);
    const bool isStatus = isDrawn || name == QLatin1String(PDFAppEditContentOptions::SHOW_RULERS) || name == QLatin1String(PDFAppEditContentOptions::UNITS);
    if (isDrawn)
    {
        updateWholeScene();
    }
    if (isStatus && m_context)
    {
        m_context->getToolController()->requestStateUpdate();
    }
}

void PDFAppEditContentSnapping::onActiveToolChanged()
{
    endSnap();
}

void PDFAppEditContentSnapping::onPreviewActiveChanged()
{
    endSnap();
    updateWholeScene();
}

void PDFAppEditContentSnapping::onSelectionChanged()
{
    // The card Grid and units is requested for nothing selected: a selection ends the request (as a click ends the
    // card Locked object); the status of the grid is the status of nothing selected
    PDFAppEditContentContext* context = m_context.data();
    if (!context)
    {
        return;
    }

    const QString cardId = QString::fromLatin1(PDFAppEditContentCardIds::GRID_AND_UNITS);
    if (!context->getSelection()->isEmpty() && context->isCardRequested(cardId))
    {
        QPointer<PDFAppEditContentSnapping> guard(this);
        context->setCardRequested(cardId, false);
        if (!guard || !m_context)
        {
            return;
        }
    }
    m_context->getToolController()->requestStateUpdate();
}

// ---------------------------------------------------------------- overlays

/// The base of the overlays of this file: an item, which covers the whole canvas and reads the context, when it paints
class PDFAppEditContentGridOverlayBase : public QGraphicsItem
{
public:
    explicit PDFAppEditContentGridOverlayBase(PDFAppEditContentContext* context) :
        m_context(context)
    {
        setFlag(QGraphicsItem::ItemUsesExtendedStyleOption, true);
        setAcceptedMouseButtons(Qt::NoButton);
        setAcceptHoverEvents(false);
    }

    virtual QRectF boundingRect() const override
    {
        constexpr qreal extent = PDFAppEditContentGridHelper::OVERLAY_EXTENT;
        return QRectF(-extent, -extent, 2.0 * extent, 2.0 * extent);
    }

protected:
    /// The context, when the overlay draws something now (no Preview), else nullptr
    PDFAppEditContentContext* getShownContext() const
    {
        PDFAppEditContentContext* context = m_context.data();
        return context && !context->isPreviewActive() ? context : nullptr;
    }

    PDFAppEditContentScene* getContentScene() const { return dynamic_cast<PDFAppEditContentScene*>(scene()); }

    QPointer<PDFAppEditContentContext> m_context;
};

/// The grid (the layer Grid; the frame -grid-rulers): lines of the spacing of the option over the paper, from the origin
/// of the option, 1 px of the token bg/accent at the opacity of the light blue of the frame
class PDFAppEditContentGridOverlay : public PDFAppEditContentGridOverlayBase
{
public:
    using PDFAppEditContentGridOverlayBase::PDFAppEditContentGridOverlayBase;

    /// The opacity of the color of the lines
    static constexpr float OPACITY = 0.3f;

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(widget);
        using H = PDFAppEditContentGridHelper;

        const PDFAppEditContentContext* context = getShownContext();
        const PDFAppEditContentScene* contentScene = getContentScene();
        const std::optional<qreal> spacing = H::getGridSpacing(context);
        if (!context || !contentScene || !spacing || !H::isGridShown(context))
        {
            return;
        }

        const QRectF paper = contentScene->getPaperRectangle().normalized();
        const QRectF area = paper.intersected(option->exposedRect);
        const qreal pixelSize = contentScene->getPixelSize();
        if (area.isEmpty() || !(pixelSize > 0.0))
        {
            return;
        }

        // A dense grid draws every n-th line: the lines are at least MINIMUM_GRID_PIXELS apart on the screen, so the
        // number of the lines is bounded by the size of the exposed area in pixels
        const qreal step = *spacing * std::max(1.0, std::ceil(H::MINIMUM_GRID_PIXELS * pixelSize / *spacing));
        const QPointF origin = H::getOrigin(context, paper);

        QColor color = PDFThemeManager::getInstance()->getColor(PDFThemeColors::BgAccent);
        color.setAlphaF(OPACITY);
        QPen pen(color);
        pen.setCosmetic(true);
        pen.setWidthF(1.0);

        PDFPainterStateGuard guard(painter);
        painter->setPen(pen);
        painter->setRenderHint(QPainter::Antialiasing, false);
        const qreal firstX = std::ceil((area.left() - origin.x()) / step);
        const qreal lastX = std::floor((area.right() - origin.x()) / step);
        for (qreal k = firstX; k <= lastX; k += 1.0)
        {
            const qreal x = origin.x() + k * step;
            painter->drawLine(QPointF(x, paper.top()), QPointF(x, paper.bottom()));
        }
        const qreal firstY = std::ceil((area.top() - origin.y()) / step);
        const qreal lastY = std::floor((area.bottom() - origin.y()) / step);
        for (qreal k = firstY; k <= lastY; k += 1.0)
        {
            const qreal y = origin.y() + k * step;
            painter->drawLine(QPointF(paper.left(), y), QPointF(paper.right(), y));
        }
    }
};

/// The guides of the shown page and the guide dragged out of a ruler (the layer Guides; the frame -grid-rulers): lines
/// over the whole canvas, 1 px of the token ink/cyan
class PDFAppEditContentGuidesOverlay : public PDFAppEditContentGridOverlayBase
{
public:
    using PDFAppEditContentGridOverlayBase::PDFAppEditContentGridOverlayBase;

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(widget);

        const PDFAppEditContentContext* context = getShownContext();
        const PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(context);
        if (!snapping)
        {
            return;
        }

        QPen pen(PDFThemeManager::getInstance()->getColor(PDFThemeColors::InkCyan));
        pen.setCosmetic(true);
        pen.setWidthF(1.0);
        PDFPainterStateGuard guard(painter);
        painter->setPen(pen);
        painter->setRenderHint(QPainter::Antialiasing, false);

        const QRectF area = option->exposedRect;
        if (PDFAppEditContentGridHelper::isGuidesShown(context))
        {
            for (const Qt::Orientation orientation : { Qt::Vertical, Qt::Horizontal })
            {
                for (const PDFReal position : snapping->getGuides(orientation))
                {
                    drawGuide(painter, area, orientation, position);
                }
            }
        }

        Qt::Orientation orientation = Qt::Vertical;
        if (const std::optional<PDFReal> dragged = snapping->getDraggedGuide(&orientation))
        {
            drawGuide(painter, area, orientation, *dragged);
        }
    }

private:
    /// A guide over the area (a vertical guide: x = position)
    static void drawGuide(QPainter* painter, const QRectF& area, Qt::Orientation orientation, qreal position)
    {
        if (orientation == Qt::Vertical)
        {
            painter->drawLine(QPointF(position, area.top()), QPointF(position, area.bottom()));
        }
        else
        {
            painter->drawLine(QPointF(area.left(), position), QPointF(area.right(), position));
        }
    }
};

/// The lines and the labels of the snap in progress (the layer SnapLines; the frames -snapping, -new-shape, -pen): the
/// alignment lines and the spacing lines 1 px of annotation/red, the spacing labels on annotation/red, the mark of a
/// snapped point (a circle of 14 px, 2 px of bg/accent) and its label on bg/accent. Drawn in the pixels of the device,
/// so the labels keep their size and are not mirrored by the axis y of the page.
class PDFAppEditContentSnapLinesOverlay : public PDFAppEditContentGridOverlayBase
{
public:
    using PDFAppEditContentGridOverlayBase::PDFAppEditContentGridOverlayBase;

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(option);
        Q_UNUSED(widget);
        using H = PDFAppEditContentGridHelper;

        const PDFAppEditContentContext* context = getShownContext();
        const PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(context);
        if (!snapping || !snapping->isSnapShown())
        {
            return;
        }

        const PDFContentSnapResult& result = snapping->getLastResult();
        const QTransform toDevice = painter->worldTransform();
        const QColor red = PDFThemeManager::getInstance()->getColor(PDFThemeColors::AnnotationRed);
        const QColor accent = PDFThemeManager::getInstance()->getColor(PDFThemeColors::BgAccent);

        PDFPainterStateGuard guard(painter);
        painter->resetTransform();
        painter->setRenderHint(QPainter::Antialiasing, true);

        QPen linePen(red);
        linePen.setWidthF(1.0);
        painter->setPen(linePen);
        for (const QLineF& line : { result.horizontal.line, result.vertical.line })
        {
            if (!line.isNull())
            {
                painter->drawLine(H::alignToPixels(toDevice.map(line)));
            }
        }

        // The spacing labels beside their lines ("21 pt", -snapping: 6 px to the right of a vertical line, centered
        // in the gap; above a horizontal one)
        for (const PDFContentSnapSpacing& spacing : result.spacings)
        {
            const QLineF line = H::alignToPixels(toDevice.map(spacing.line));
            painter->setPen(linePen);
            painter->drawLine(line);
            const QPointF center = line.center();
            const bool isVerticalOnScreen = std::abs(line.dy()) >= std::abs(line.dx());
            const QPointF anchor = isVerticalOnScreen ? QPointF(qMax(line.x1(), line.x2()) + H::LABEL_GAP, center.y())
                                                      : QPointF(center.x(), qMin(line.y1(), line.y2()) - H::LABEL_GAP);
            const Qt::Alignment alignment = isVerticalOnScreen ? (Qt::AlignLeft | Qt::AlignVCenter) : (Qt::AlignHCenter | Qt::AlignBottom);
            H::drawLabel(painter, snapping->getSpacingLabel(spacing), anchor, alignment, red);
        }

        // A snapped point: its mark and its label left of and above it (-pen: "Corner of Shading")
        if (snapping->isLastQueryPoint() && result.horizontal.kind == PDFContentSnapTargetKind::Point)
        {
            const QPointF point = toDevice.map(result.position);
            QPen markPen(accent);
            markPen.setWidthF(H::MARK_WIDTH);
            painter->setPen(markPen);
            painter->setBrush(Qt::NoBrush);
            const qreal radius = H::MARK_DIAMETER * 0.5;
            painter->drawEllipse(point, radius, radius);
            const QString label = snapping->getPointLabel();
            if (!label.isEmpty())
            {
                H::drawLabel(painter, label, point - QPointF(radius + H::LABEL_GAP, radius + H::LABEL_GAP), Qt::AlignRight | Qt::AlignBottom, accent);
            }
        }
    }
};

/// The entries of the overlays
class PDFAppEditContentGridOverlayEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("edit-content.grid"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::Grid; }
    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene*) const override { return new PDFAppEditContentGridOverlay(context); }
};

class PDFAppEditContentGuidesOverlayEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("edit-content.guides"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::Guides; }
    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene*) const override { return new PDFAppEditContentGuidesOverlay(context); }
};

class PDFAppEditContentSnapLinesOverlayEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("edit-content.snap-lines"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::SnapLines; }
    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene*) const override { return new PDFAppEditContentSnapLinesOverlay(context); }
};

/// The entry of the service SNAPPING
class PDFAppEditContentSnappingEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentServiceIds::SNAPPING); }
    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override { return new PDFAppEditContentSnapping(context, parent); }
};

// ---------------------------------------------------------------- the rows of the menu View

/// A check row of the menu View, which switches one stored option (Rulers, Grid, Guides, Objects); a display option -
/// also in Preview and during a run (it changes no content)
class PDFAppEditContentGridOptionEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGridOptionEntry)

public:
    PDFAppEditContentGridOptionEntry(const char* optionName, PDFAppEditContentActionDescriptor descriptor) :
        PDFAppEditContentDescribedActionEntry(std::move(descriptor)),
        m_optionName(optionName)
    {
    }

    /// The rows in the order of the frame -menus-view: SHOW Rulers 100, Grid 200, Guides 300; SNAP TO Objects 100
    static void registerAll(PDFAppEditContentRegistry* registry);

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

/// The row Grid of the menu View: its description says the spacing ("Every 36 pt")
class PDFAppEditContentGridShowEntry : public PDFAppEditContentGridOptionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGridShowEntry)

public:
    using PDFAppEditContentGridOptionEntry::PDFAppEditContentGridOptionEntry;

    virtual QString getDescription(const PDFAppEditContentContext* context) const override
    {
        const double spacing = context ? PDFAppEditContentGridHelper::getGridSpacing(context).value_or(0.0)
                                       : PDFAppEditContentOptions::getDefaultValue(QLatin1String(PDFAppEditContentOptions::GRID_SPACING)).toDouble();
        const double factor = PDFAppEditContentCardTools::getUnitFactor(context);
        return tr("Every %1 %2").arg(PDFAppEditContentCardTools::formatReal(spacing / factor, 2), PDFAppEditContentCardTools::getUnitSuffix(context));
    }
};

/// The row Grid and guides of SNAP TO: checked when both SNAP_TO_GRID and SNAP_TO_GUIDES are on; it sets both
class PDFAppEditContentGridSnapEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGridSnapEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentGridSnapEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::VIEW_SNAP_GRID, .translate = &PDFAppEditContentGridSnapEntry::tr,
                                                .title = QT_TR_NOOP("Grid and guides"), .iconName = "crosshair",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SNAP, 200) },
                                                .isCheckable = true })
    {
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context && context->getOptions(); }

    virtual bool isChecked(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentOptions* options = context ? context->getOptions() : nullptr;
        return options && options->getBool(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GRID)) && options->getBool(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GUIDES));
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // Both to the opposite of the check (a slot of the first change may close the tool)
        const bool isOn = !isChecked(context);
        QPointer<PDFAppEditContentContext> guard(context);
        context->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GRID), isOn);
        if (guard && guard->getOptions())
        {
            guard->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::SNAP_TO_GUIDES), isOn);
        }
    }
};

/// Grid and Units... of the menu View: the card Grid and units (it is shown with nothing selected, so the selection is
/// cleared first)
class PDFAppEditContentGridUnitsEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGridUnitsEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentGridUnitsEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::VIEW_GRID_AND_UNITS, .translate = &PDFAppEditContentGridUnitsEntry::tr,
                                                .title = QT_TR_NOOP("Grid and Units…"), .description = QT_TR_NOOP("Spacing, origin, pt · mm · in"),
                                                .iconName = "settings",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SETTINGS, 100) } })
    {
    }

    /// The card is a card of the editing view (not of Preview)
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context && !context->isPreviewActive(); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        QPointer<PDFAppEditContentContext> guard(context);
        if (!context->getSelection()->isEmpty())
        {
            context->getSelection()->clear();
        }
        if (guard)
        {
            guard->setCardRequested(QString::fromLatin1(PDFAppEditContentCardIds::GRID_AND_UNITS), true);
        }
    }
};

void PDFAppEditContentGridOptionEntry::registerAll(PDFAppEditContentRegistry* registry)
{
    using D = PDFAppEditContentActionDescriptor;
    const PDFAppEditContentTranslateFunction translate = &PDFAppEditContentGridOptionEntry::tr;

    registry->addAction(std::make_unique<PDFAppEditContentGridOptionEntry>(PDFAppEditContentOptions::SHOW_RULERS, D{
        .id = PDFAppEditContentActionIds::VIEW_RULERS, .translate = translate, .title = QT_TR_NOOP("Rulers"), .iconName = "rulers",
        .keys = { D::key(Qt::CTRL | Qt::Key_R) },
        .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SHOW, 100) }, .isCheckable = true }));
    registry->addAction(std::make_unique<PDFAppEditContentGridShowEntry>(PDFAppEditContentOptions::SHOW_GRID, D{
        .id = PDFAppEditContentActionIds::VIEW_GRID, .translate = translate, .title = QT_TR_NOOP("Grid"), .iconName = "grid-lines",
        .keys = { D::key(Qt::CTRL | Qt::Key_Apostrophe) },
        .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SHOW, 200) }, .isCheckable = true }));
    registry->addAction(std::make_unique<PDFAppEditContentGridOptionEntry>(PDFAppEditContentOptions::SHOW_GUIDES, D{
        .id = PDFAppEditContentActionIds::VIEW_GUIDES, .translate = translate, .title = QT_TR_NOOP("Guides"),
        .description = QT_TR_NOOP("Drag a guide out of a ruler"), .iconName = "guides",
        .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SHOW, 300) }, .isCheckable = true }));
    registry->addAction(std::make_unique<PDFAppEditContentGridOptionEntry>(PDFAppEditContentOptions::SNAP_TO_OBJECTS, D{
        .id = PDFAppEditContentActionIds::VIEW_SNAP_OBJECTS, .translate = translate, .title = QT_TR_NOOP("Objects"),
        .description = QT_TR_NOOP("Edges, centers and path nodes"), .iconName = "snap",
        .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SNAP, 100) }, .isCheckable = true }));
}

void PDFAppEditContentGrid::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentSnappingEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentGridOverlayEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentGuidesOverlayEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentSnapLinesOverlayEntry>());
    PDFAppEditContentGridOptionEntry::registerAll(registry);
    registry->addAction(std::make_unique<PDFAppEditContentGridSnapEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentGridUnitsEntry>());
}

}   // namespace pdf

#include "moc_pdfappeditcontentgrid.cpp"
