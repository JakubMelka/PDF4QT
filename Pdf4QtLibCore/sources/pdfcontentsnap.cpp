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

// The snap engine. The contract is the head of pdfcontentsnap.h: the index is plain sorted data built once per version of
// a container, a query looks only at the neighborhood of its point or rectangle (binary searches, the cells of the points)
// and compares at most MAXIMUM_QUERY_CANDIDATES candidates per probe.

#include "pdfcontentsnap.h"

#include "pdfcontentdisplay.h"
#include "pdfcontentstate.h"

#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>

namespace pdf
{

/// The data of an index (plain values; the engine reads them through PDFContentSnapIndex::Impl, which is this class)
class PDFContentSnapIndexData
{
public:
    /// A vertical (x = position) or a horizontal (y = position) line of an object
    struct Line
    {
        PDFReal position = 0.0;     ///< x of a vertical line, y of a horizontal one
        PDFReal from = 0.0;         ///< Its extent along the other axis (the box of its object)
        PDFReal to = 0.0;
        PDFContentNodeId node;
        quint32 box = 0;            ///< The index of the box of its object in boxes
        PDFContentSnapTargetKind kind = PDFContentSnapTargetKind::Edge;
        PDFContentSnapFeature feature = PDFContentSnapFeature::None;
    };

    /// A point of an object in its cell
    struct Point
    {
        QPointF point;
        qint64 cellX = 0;
        qint64 cellY = 0;
        PDFContentNodeId node;
        PDFContentSnapFeature feature = PDFContentSnapFeature::None;
    };

    quint64 containerVersion = 0;
    std::vector<QRectF> boxes;              ///< The box of each node, which gave candidates (in the space of the queries)
    std::vector<Line> verticalLines;        ///< Sorted by position
    std::vector<Line> horizontalLines;      ///< Sorted by position
    std::vector<Point> points;              ///< Sorted by (cellX, cellY), in a cell by (x, y, node, feature): an order independent of the order of the content
    bool isTruncated = false;
    bool isBoxesOnly = false;

    /// The cell of a coordinate (clamped, so that no coordinate overflows the integer)
    static qint64 getCell(PDFReal value)
    {
        constexpr PDFReal LIMIT = 1.0e15;
        return qint64(std::floor(qBound(-LIMIT, value / PDFContentSnapIndex::CELL_SIZE, LIMIT)));
    }

    static bool isLessLine(const Line& left, const Line& right) { return left.position < right.position; }

    /// The cells only (the search of the points of a cell)
    static bool isLessCell(const Point& left, const Point& right)
    {
        return left.cellX < right.cellX || (left.cellX == right.cellX && left.cellY < right.cellY);
    }

    /// The order of the index: the cell, then the point, then the node and the feature (a total order)
    static bool isLessPoint(const Point& left, const Point& right)
    {
        return std::make_tuple(left.cellX, left.cellY, left.point.x(), left.point.y(), left.node.value, int(left.feature)) <
               std::make_tuple(right.cellX, right.cellY, right.point.x(), right.point.y(), right.node.value, int(right.feature));
    }
};

class PDFContentSnapIndex::Impl : public PDFContentSnapIndexData
{
};

/// The building of an index (static functions)
class PDFContentSnapIndexBuilder
{
public:
    PDFContentSnapIndexBuilder() = delete;

    using Data = PDFContentSnapIndexData;

    /// A matrix of finite numbers, which can be inverted
    static bool isRegular(const QTransform& matrix)
    {
        const PDFReal values[] = { matrix.m11(), matrix.m12(), matrix.m13(), matrix.m21(), matrix.m22(), matrix.m23(), matrix.m31(), matrix.m32(), matrix.m33() };
        for (const PDFReal value : values)
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }
        return matrix.isInvertible();
    }

    static bool isFinite(const QPointF& point) { return std::isfinite(point.x()) && std::isfinite(point.y()); }
    static bool isFinite(const QRectF& rectangle) { return isFinite(rectangle.topLeft()) && isFinite(rectangle.bottomRight()); }

    /// The kinds, whose nodes give candidates (a leaf of the drawing; a text object as a whole)
    static bool isCandidateKind(PDFContentNodeKind kind)
    {
        switch (kind)
        {
            case PDFContentNodeKind::Path:
            case PDFContentNodeKind::TextObject:
            case PDFContentNodeKind::Image:
            case PDFContentNodeKind::FormUse:
            case PDFContentNodeKind::Shading:
            case PDFContentNodeKind::Opaque:
                return true;

            default:
                return false;
        }
    }

    /// The candidate nodes below the root in the order of the content: one walk, each node once, not deeper than
    /// PDFContentContainer::MAXIMUM_DEPTH + 2 levels
    static std::vector<const PDFContentNode*> getCandidateNodes(const PDFContentNode& root)
    {
        std::vector<const PDFContentNode*> result;
        if (isCandidateKind(root.getKind()))
        {
            result.push_back(&root);
            return result;
        }

        struct Item
        {
            const PDFContentNode* node = nullptr;
            int depth = 0;
        };

        std::vector<Item> stack;
        stack.push_back(Item{ &root, 0 });
        while (!stack.empty())
        {
            const Item item = stack.back();
            stack.pop_back();

            const PDFContentNodeKind kind = item.node->getKind();
            if (isCandidateKind(kind) && item.node != &root)
            {
                result.push_back(item.node);
                continue;
            }

            const bool hasChildren = kind == PDFContentNodeKind::Root || kind == PDFContentNodeKind::Group || kind == PDFContentNodeKind::MarkedContent;
            if (!hasChildren || item.depth > PDFContentContainer::MAXIMUM_DEPTH + 2)
            {
                continue;
            }

            const std::vector<PDFContentNodePointer>& children = item.node->getChildren();
            for (auto it = children.crbegin(); it != children.crend(); ++it)
            {
                stack.push_back(Item{ it->get(), item.depth + 1 });
            }
        }
        return result;
    }

    static void addLine(std::vector<Data::Line>* lines, PDFReal position, PDFReal from, PDFReal to, PDFContentNodeId node, quint32 box,
                        PDFContentSnapTargetKind kind, PDFContentSnapFeature feature)
    {
        Data::Line line;
        line.position = position;
        line.from = qMin(from, to);
        line.to = qMax(from, to);
        line.node = node;
        line.box = box;
        line.kind = kind;
        line.feature = feature;
        lines->push_back(line);
    }

    static void addPoint(Data* data, const QPointF& point, PDFContentNodeId node, PDFContentSnapFeature feature)
    {
        if (!isFinite(point))
        {
            return;
        }

        Data::Point item;
        item.point = point;
        item.cellX = Data::getCell(point.x());
        item.cellY = Data::getCell(point.y());
        item.node = node;
        item.feature = feature;
        data->points.push_back(item);
    }

    /// The lines and the nine points of a box
    static void addBox(Data* data, const QRectF& box, PDFContentNodeId node)
    {
        using Kind = PDFContentSnapTargetKind;
        using Feature = PDFContentSnapFeature;

        const quint32 boxIndex = quint32(data->boxes.size());
        data->boxes.push_back(box);

        const PDFReal left = box.left();
        const PDFReal right = box.right();
        const PDFReal bottom = box.top();       // the y axis is up: the smaller y is the bottom of the page
        const PDFReal top = box.bottom();
        const PDFReal centerX = (left + right) * 0.5;
        const PDFReal centerY = (bottom + top) * 0.5;

        addLine(&data->verticalLines, left, bottom, top, node, boxIndex, Kind::Edge, Feature::LowEdge);
        addLine(&data->verticalLines, centerX, bottom, top, node, boxIndex, Kind::Center, Feature::Middle);
        addLine(&data->verticalLines, right, bottom, top, node, boxIndex, Kind::Edge, Feature::HighEdge);
        addLine(&data->horizontalLines, bottom, left, right, node, boxIndex, Kind::Edge, Feature::LowEdge);
        addLine(&data->horizontalLines, centerY, left, right, node, boxIndex, Kind::Center, Feature::Middle);
        addLine(&data->horizontalLines, top, left, right, node, boxIndex, Kind::Edge, Feature::HighEdge);

        const PDFReal xs[] = { left, centerX, right };
        const PDFReal ys[] = { bottom, centerY, top };
        for (int i = 0; i < 3; ++i)
        {
            for (int j = 0; j < 3; ++j)
            {
                const bool isCenterX = i == 1;
                const bool isCenterY = j == 1;
                const Feature feature = (isCenterX && isCenterY) ? Feature::BoxCenter : ((isCenterX || isCenterY) ? Feature::EdgeMiddle : Feature::Corner);
                addPoint(data, QPointF(xs[i], ys[j]), node, feature);
            }
        }
    }

    /// The end points of the segments of a path (never the control points), at most MAXIMUM_PATH_POINTS
    static void addPathPoints(Data* data, const PDFContentContainer& container, const PDFContentNode& node, const QTransform& containerToSpace)
    {
        const PDFContentResolvedStatePointer& state = node.getState();
        const std::vector<PDFContentPath::Segment>& segments = node.getData().path.getSegments();
        if (!state || segments.empty())
        {
            return;
        }

        size_t count = 0;
        for (const PDFContentPath::Segment& segment : segments)
        {
            if (segment.type != PDFContentPath::SegmentType::Close)
            {
                ++count;
            }
        }
        if (count > PDFContentSnapIndex::MAXIMUM_PATH_POINTS)
        {
            return;
        }

        // The matrix, with which the written content draws the path: T x CTM (no value: a matrix on the way cannot be
        // inverted - the path gives its box only)
        const std::optional<PDFContentStateOverride> override = container.getEffectiveOverride(node.getId());
        if (!override)
        {
            return;
        }
        const QTransform matrix = override->transform * state->getCurrentTransformationMatrix() * containerToSpace;
        for (const PDFContentPath::Segment& segment : segments)
        {
            switch (segment.type)
            {
                case PDFContentPath::SegmentType::MoveTo:
                case PDFContentPath::SegmentType::LineTo:
                    addPoint(data, matrix.map(segment.points[0]), node.getId(), PDFContentSnapFeature::PathNode);
                    break;

                case PDFContentPath::SegmentType::CurveTo:
                    addPoint(data, matrix.map(segment.points[2]), node.getId(), PDFContentSnapFeature::PathNode);
                    break;

                case PDFContentPath::SegmentType::Close:
                    break;
            }
        }
    }

    /// The base lines of a text, which are parallel to an axis of the space (at most MAXIMUM_TEXT_LINES of them)
    static void addBaselines(Data* data, const PDFContentContainer& container, const PDFContentNode& node, const QTransform& containerToSpace, quint32 boxIndex)
    {
        const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(container, node.getId(), PDFContentDisplayContext());
        if (!text)
        {
            return;
        }

        const size_t lineCount = qMin(text->lines.size(), PDFContentSnapIndex::MAXIMUM_TEXT_LINES);
        for (size_t i = 0; i < lineCount; ++i)
        {
            const QLineF baseline = containerToSpace.map(text->lines[i].baseline);
            const PDFReal dx = baseline.dx();
            const PDFReal dy = baseline.dy();
            if (!isFinite(baseline.p1()) || !isFinite(baseline.p2()))
            {
                continue;
            }

            constexpr PDFReal PARALLEL = 1.0e-6;
            if (qAbs(dx) > 0.0 && qAbs(dy) <= PARALLEL * qAbs(dx))
            {
                addLine(&data->horizontalLines, baseline.y1(), baseline.x1(), baseline.x2(), node.getId(), boxIndex, PDFContentSnapTargetKind::Baseline, PDFContentSnapFeature::Baseline);
            }
            else if (qAbs(dy) > 0.0 && qAbs(dx) <= PARALLEL * qAbs(dy))
            {
                addLine(&data->verticalLines, baseline.x1(), baseline.y1(), baseline.y2(), node.getId(), boxIndex, PDFContentSnapTargetKind::Baseline, PDFContentSnapFeature::Baseline);
            }
        }
    }
};

PDFContentSnapIndex::PDFContentSnapIndex() :
    m_impl(std::make_unique<Impl>())
{

}

PDFContentSnapIndex::~PDFContentSnapIndex() = default;

PDFContentSnapIndexPointer PDFContentSnapIndex::create(const PDFContentContainer& container, PDFContentNodeId rootId, const QTransform& containerToSpace)
{
    using Builder = PDFContentSnapIndexBuilder;

    std::shared_ptr<PDFContentSnapIndex> index = std::make_shared<PDFContentSnapIndex>();
    Impl* data = index->m_impl.get();
    data->containerVersion = container.getVersion();

    const PDFContentNodePointer root = rootId.isValid() ? container.getNode(rootId) : container.getRoot();
    if (!root || !Builder::isRegular(containerToSpace))
    {
        return index;
    }

    // The nodes with a box of the builder and the segments of the paths decide a complex page (boxes only) before
    // anything is measured (zadani.md QE.10: 20 000 objects or 500 000 segments of paths)
    const std::vector<const PDFContentNode*> nodes = Builder::getCandidateNodes(*root);
    size_t boxCount = 0;
    size_t segmentCount = 0;
    for (const PDFContentNode* node : nodes)
    {
        if (!node->getBoundingBox().isNull() || node->getKind() == PDFContentNodeKind::Path)
        {
            ++boxCount;
        }
        if (node->getKind() == PDFContentNodeKind::Path)
        {
            segmentCount += node->getData().path.getSegments().size();
        }
    }
    data->isBoxesOnly = boxCount > COMPLEX_NODES || segmentCount > COMPLEX_SEGMENTS;

    for (const PDFContentNode* node : nodes)
    {
        // The box without the line width, as the selection frame, Position and size and Arrange measure it
        const QRectF drawnBox = container.getDrawnBoundingBox(node->getId());
        if (drawnBox.isNull() || !Builder::isFinite(drawnBox))
        {
            continue;
        }
        const QRectF box = containerToSpace.mapRect(drawnBox).normalized();
        if (!Builder::isFinite(box))
        {
            continue;
        }

        if (data->boxes.size() >= MAXIMUM_NODES)
        {
            data->isTruncated = true;
            break;
        }

        const quint32 boxIndex = quint32(data->boxes.size());
        Builder::addBox(data, box, node->getId());
        if (data->isBoxesOnly)
        {
            continue;
        }

        if (node->getKind() == PDFContentNodeKind::Path)
        {
            Builder::addPathPoints(data, container, *node, containerToSpace);
        }
        else if (node->getKind() == PDFContentNodeKind::TextObject)
        {
            Builder::addBaselines(data, container, *node, containerToSpace, boxIndex);
        }
    }

    std::stable_sort(data->verticalLines.begin(), data->verticalLines.end(), &PDFContentSnapIndexData::isLessLine);
    std::stable_sort(data->horizontalLines.begin(), data->horizontalLines.end(), &PDFContentSnapIndexData::isLessLine);
    std::stable_sort(data->points.begin(), data->points.end(), &PDFContentSnapIndexData::isLessPoint);
    return index;
}

quint64 PDFContentSnapIndex::getContainerVersion() const
{
    return m_impl->containerVersion;
}

size_t PDFContentSnapIndex::getNodeCount() const
{
    return m_impl->boxes.size();
}

size_t PDFContentSnapIndex::getPointCount() const
{
    return m_impl->points.size();
}

size_t PDFContentSnapIndex::getLineCount() const
{
    return m_impl->verticalLines.size() + m_impl->horizontalLines.size();
}

bool PDFContentSnapIndex::isTruncated() const
{
    return m_impl->isTruncated;
}

bool PDFContentSnapIndex::isBoxesOnly() const
{
    return m_impl->isBoxesOnly;
}

/// One query of the engine: the options, the index and the count of the compared candidates
class PDFContentSnapQuery
{
public:
    using Data = PDFContentSnapIndexData;
    using Kind = PDFContentSnapTargetKind;
    using Feature = PDFContentSnapFeature;

    /// The priorities on a tie (the head of pdfcontentsnap.h: objects, guides, page, grid)
    enum Priority
    {
        PRIORITY_OBJECT = 0,
        PRIORITY_GUIDE = 1,
        PRIORITY_PAGE = 2,
        PRIORITY_GRID = 3,
        PRIORITY_NONE = 100
    };

    /// Two distances are the same (a tie)
    static constexpr PDFReal TIE = 1.0e-9;

    /// The best candidate of one axis
    struct Candidate
    {
        PDFReal offset = 0.0;           ///< The candidate minus the probe
        PDFReal probe = 0.0;            ///< The line of the query, which snaps
        int priority = PRIORITY_NONE;
        Kind kind = Kind::None;
        Feature feature = Feature::None;
        PDFContentNodeId node;
        PDFReal from = 0.0;             ///< The extent of the candidate along the other axis (none for the grid and a guide)
        PDFReal to = 0.0;
        bool hasExtent = false;

        bool isValid() const { return priority != PRIORITY_NONE; }
    };

    /// A neighbor of a rectangle for the spacing
    struct Neighbor
    {
        QRectF box;
        PDFContentNodeId node;
    };

    PDFContentSnapQuery(const Data* data, const PDFContentSnapOptions& options) :
        m_data(options.isSnapToObjects ? data : nullptr),
        m_options(options)
    {

    }

    size_t getComparedCandidates() const { return m_compared; }

    /// The query may snap: a positive finite tolerance and something to snap to
    bool isActive() const
    {
        const bool isTolerance = std::isfinite(m_options.tolerance) && m_options.tolerance > 0.0;
        return isTolerance && (m_options.isSnapToObjects || isGrid() || m_options.isSnapToGuides);
    }

    PDFReal getTolerance() const { return m_options.tolerance; }

    bool isGrid() const { return m_options.isSnapToGrid && std::isfinite(m_options.gridSpacing) && m_options.gridSpacing > 0.0 && std::isfinite(m_options.gridOrigin.x()) && std::isfinite(m_options.gridOrigin.y()); }

    bool isExcluded(PDFContentNodeId node) const { return m_options.excludedNodes.count(node) > 0; }

    /// The candidate replaces the best one: nearer, or as near and of a higher priority
    static bool isBetter(const Candidate& candidate, const Candidate& best)
    {
        if (!best.isValid())
        {
            return true;
        }
        const PDFReal distance = qAbs(candidate.offset);
        const PDFReal bestDistance = qAbs(best.offset);
        if (distance < bestDistance - TIE)
        {
            return true;
        }
        return distance <= bestDistance + TIE && candidate.priority < best.priority;
    }

    void consider(Candidate* best, const Candidate& candidate) const
    {
        if (qAbs(candidate.offset) <= m_options.tolerance && isBetter(candidate, *best))
        {
            *best = candidate;
        }
    }

    /// The nearest line of an object to the probe within the tolerance (\p isVertical: a vertical line, x); the lines
    /// are walked outward from the probe, the nearer side first, at most MAXIMUM_QUERY_CANDIDATES of them
    void findObjectLine(bool isVertical, PDFReal probe, Candidate* best)
    {
        if (!m_data)
        {
            return;
        }

        const std::vector<Data::Line>& lines = isVertical ? m_data->verticalLines : m_data->horizontalLines;
        Data::Line key;
        key.position = probe;
        const auto split = std::lower_bound(lines.cbegin(), lines.cend(), key, &Data::isLessLine);
        auto below = split;     // the next line below the probe is below - 1
        auto above = split;
        const PDFReal tolerance = m_options.tolerance;
        size_t compared = 0;
        size_t skipped = 0;
        while (compared < PDFContentSnapEngine::MAXIMUM_QUERY_CANDIDATES && skipped < PDFContentSnapEngine::MAXIMUM_QUERY_EXCLUDED)
        {
            const bool hasBelow = below != lines.cbegin() && probe - std::prev(below)->position <= tolerance;
            const bool hasAbove = above != lines.cend() && above->position - probe <= tolerance;
            if (!hasBelow && !hasAbove)
            {
                break;
            }

            const Data::Line* line = nullptr;
            if (hasBelow && (!hasAbove || probe - std::prev(below)->position <= above->position - probe))
            {
                --below;
                line = &*below;
            }
            else
            {
                line = &*above;
                ++above;
            }

            // A line of an excluded node does not use up the budget of the probe (a dense dragged object would hide the
            // lines of the others); the excluded ones have a budget of their own
            if (isExcluded(line->node))
            {
                ++skipped;
                continue;
            }
            ++compared;
            ++m_compared;

            Candidate candidate;
            candidate.offset = line->position - probe;
            candidate.probe = probe;
            candidate.priority = PRIORITY_OBJECT;
            candidate.kind = line->kind;
            candidate.feature = line->feature;
            candidate.node = line->node;
            candidate.from = line->from;
            candidate.to = line->to;
            candidate.hasExtent = true;
            consider(best, candidate);

            // The lines come in the order of their distance: the first one, which is not excluded, is the nearest
            break;
        }
    }

    /// The edges and the center line of the page
    void findPageLines(bool isVertical, PDFReal probe, Candidate* best) const
    {
        const QRectF& page = m_options.pageBox;
        if (!m_options.isSnapToObjects || page.isNull() || !PDFContentSnapIndexBuilder::isFinite(page))
        {
            return;
        }

        const QRectF box = page.normalized();
        const PDFReal low = isVertical ? box.left() : box.top();
        const PDFReal high = isVertical ? box.right() : box.bottom();
        const PDFReal values[] = { low, (low + high) * 0.5, high };
        const Feature features[] = { Feature::LowEdge, Feature::Middle, Feature::HighEdge };
        for (int i = 0; i < 3; ++i)
        {
            Candidate candidate;
            candidate.offset = values[i] - probe;
            candidate.probe = probe;
            candidate.priority = PRIORITY_PAGE;
            candidate.kind = i == 1 ? Kind::PageCenter : Kind::PageEdge;
            candidate.feature = features[i];
            candidate.from = isVertical ? box.top() : box.left();
            candidate.to = isVertical ? box.bottom() : box.right();
            candidate.hasExtent = true;
            consider(best, candidate);
        }
    }

    /// The nearest line of the grid (computed, nothing is stored)
    void findGridLine(bool isVertical, PDFReal probe, Candidate* best) const
    {
        if (!isGrid())
        {
            return;
        }

        const PDFReal origin = isVertical ? m_options.gridOrigin.x() : m_options.gridOrigin.y();
        const PDFReal spacing = m_options.gridSpacing;
        const PDFReal step = std::round((probe - origin) / spacing);
        const PDFReal value = origin + step * spacing;
        if (!std::isfinite(value))
        {
            return;
        }

        Candidate candidate;
        candidate.offset = value - probe;
        candidate.probe = probe;
        candidate.priority = PRIORITY_GRID;
        candidate.kind = Kind::Grid;
        consider(best, candidate);
    }

    /// The nearest guide (at most MAXIMUM_GUIDES of each direction)
    void findGuide(bool isVertical, PDFReal probe, Candidate* best) const
    {
        if (!m_options.isSnapToGuides)
        {
            return;
        }

        const std::vector<PDFReal>& guides = isVertical ? m_options.verticalGuides : m_options.horizontalGuides;
        const size_t count = qMin(guides.size(), PDFContentSnapEngine::MAXIMUM_GUIDES);
        for (size_t i = 0; i < count; ++i)
        {
            if (!std::isfinite(guides[i]))
            {
                continue;
            }

            Candidate candidate;
            candidate.offset = guides[i] - probe;
            candidate.probe = probe;
            candidate.priority = PRIORITY_GUIDE;
            candidate.kind = Kind::Guide;
            consider(best, candidate);
        }
    }

    /// Every candidate of one probe line
    void findLine(bool isVertical, PDFReal probe, Candidate* best)
    {
        findObjectLine(isVertical, probe, best);
        findGuide(isVertical, probe, best);
        findPageLines(isVertical, probe, best);
        findGridLine(isVertical, probe, best);
    }

    /// The nearest point of an object within the tolerance in both axes, among all cells the tolerance reaches (at
    /// most 9). The points of a cell are sorted by x (the order of the index, independent of the order of the
    /// content); in each cell a binary search finds the place of the query x, and two cursors per cell walk away from
    /// it (one to smaller x, one to larger x). Each step takes the point with the smallest |dx| of all cursors (on a
    /// tie the first cursor in the order of the cells), so the points are compared in the order of their distance in x
    /// across the cells. The walk ends when |dx| exceeds the tolerance, when |dx| exceeds the best distance found
    /// (the distance of every point left is at least its |dx|: the answer is the nearest point), or after
    /// MAXIMUM_QUERY_CANDIDATES points (a dense neighborhood: the answer is the nearest of the compared points, which
    /// are the points nearest to the query in x). A tie in the distance is decided by isPreferred (a corner of a box
    /// before a node of a path at the same place). So the answer depends on the points of the index only, not on the
    /// order of the nodes.
    bool findPoint(const QPointF& point, const Data::Point** result)
    {
        *result = nullptr;
        if (!m_data || m_data->points.empty())
        {
            return false;
        }

        // A cursor over the points of one cell: [begin, end) its range, below / above the next indices to take
        struct Cursor
        {
            size_t begin = 0;
            size_t end = 0;
            size_t below = 0;   ///< The next point to smaller x is below - 1 (none, when below == begin)
            size_t above = 0;   ///< The next point to larger x is above (none, when above == end)
        };

        const std::vector<Data::Point>& points = m_data->points;
        const PDFReal tolerance = qMin(m_options.tolerance, PDFContentSnapIndex::CELL_SIZE);
        const qint64 firstX = Data::getCell(point.x() - tolerance);
        const qint64 lastX = Data::getCell(point.x() + tolerance);
        const qint64 firstY = Data::getCell(point.y() - tolerance);
        const qint64 lastY = Data::getCell(point.y() + tolerance);

        std::array<Cursor, 9> cursors;
        size_t cursorCount = 0;
        for (qint64 cellX = firstX; cellX <= lastX && cursorCount < cursors.size(); ++cellX)
        {
            for (qint64 cellY = firstY; cellY <= lastY && cursorCount < cursors.size(); ++cellY)
            {
                Data::Point key;
                key.cellX = cellX;
                key.cellY = cellY;
                const auto range = std::equal_range(points.cbegin(), points.cend(), key, &Data::isLessCell);
                if (range.first == range.second)
                {
                    continue;
                }

                const auto split = std::lower_bound(range.first, range.second, point.x(), [](const Data::Point& item, PDFReal x) { return item.point.x() < x; });
                Cursor& cursor = cursors[cursorCount++];
                cursor.begin = size_t(range.first - points.cbegin());
                cursor.end = size_t(range.second - points.cbegin());
                cursor.below = size_t(split - points.cbegin());
                cursor.above = cursor.below;
            }
        }

        PDFReal bestDistance = std::numeric_limits<PDFReal>::infinity();
        size_t compared = 0;
        size_t skipped = 0;
        while (compared < PDFContentSnapEngine::MAXIMUM_QUERY_CANDIDATES && skipped < PDFContentSnapEngine::MAXIMUM_QUERY_EXCLUDED)
        {
            // The point nearest in x of all cursors
            PDFReal nearestDx = std::numeric_limits<PDFReal>::infinity();
            Cursor* nearestCursor = nullptr;
            bool isNearestBelow = false;
            for (size_t i = 0; i < cursorCount; ++i)
            {
                Cursor& cursor = cursors[i];
                if (cursor.below > cursor.begin && point.x() - points[cursor.below - 1].point.x() < nearestDx)
                {
                    nearestDx = point.x() - points[cursor.below - 1].point.x();
                    nearestCursor = &cursor;
                    isNearestBelow = true;
                }
                if (cursor.above < cursor.end && points[cursor.above].point.x() - point.x() < nearestDx)
                {
                    nearestDx = points[cursor.above].point.x() - point.x();
                    nearestCursor = &cursor;
                    isNearestBelow = false;
                }
            }

            // A point at |dx| within TIE of the best distance may still tie with it
            if (!nearestCursor || nearestDx > tolerance || nearestDx > bestDistance + TIE)
            {
                break;
            }

            // A point of an excluded node (the dragged object, the edited path) does not use up the budget of the probe:
            // a dense excluded neighborhood would hide the points of the others; the excluded ones have a budget of
            // their own
            const Data::Point& candidate = isNearestBelow ? points[--nearestCursor->below] : points[nearestCursor->above++];
            if (isExcluded(candidate.node))
            {
                ++skipped;
                continue;
            }
            ++compared;
            ++m_compared;

            const QPointF delta = candidate.point - point;
            if (qAbs(delta.y()) > tolerance)
            {
                continue;
            }

            // Two distances within TIE are a tie (a corner of a box and a node of a path at the same place differ in the
            // last bits, when their matrices are multiplied in another order): isPreferred decides it
            const PDFReal distance = std::hypot(delta.x(), delta.y());
            const bool isNearer = distance < bestDistance - TIE;
            const bool isTie = !isNearer && distance <= bestDistance + TIE && *result && isPreferred(candidate, **result);
            if (isNearer || isTie)
            {
                bestDistance = std::min(bestDistance, distance);
                *result = &candidate;
            }
        }
        return *result != nullptr;
    }

    /// Of two points at the same distance: the part of the box before the node of a path (the order of
    /// PDFContentSnapFeature: a corner, the middle of an edge, the center, then a node), then the smaller node
    /// identifier, then the smaller x, then the smaller y - a choice independent of the order, in which they were found
    static bool isPreferred(const Data::Point& candidate, const Data::Point& best)
    {
        return std::make_tuple(int(candidate.feature), candidate.node.value, candidate.point.x(), candidate.point.y()) <
               std::make_tuple(int(best.feature), best.node.value, best.point.x(), best.point.y());
    }

    /// The boxes of the objects in the row (\p isVertical false: before / behind in x) or in the column (true: below /
    /// above in y) of the rectangle, which overlap it in the other axis and do not reach into it: the nearest first, at
    /// most MAXIMUM_QUERY_CANDIDATES lines compared, not farther than SPACING_REACH. \p isAfter: the side of the larger
    /// coordinates.
    std::vector<Neighbor> findNeighbors(const QRectF& rectangle, bool isVertical, bool isAfter)
    {
        std::vector<Neighbor> result;
        if (!m_data)
        {
            return result;
        }

        const std::vector<Data::Line>& lines = isVertical ? m_data->horizontalLines : m_data->verticalLines;
        const PDFReal low = isVertical ? rectangle.top() : rectangle.left();
        const PDFReal high = isVertical ? rectangle.bottom() : rectangle.right();
        const PDFReal otherLow = isVertical ? rectangle.left() : rectangle.top();
        const PDFReal otherHigh = isVertical ? rectangle.right() : rectangle.bottom();
        const PDFReal reach = PDFContentSnapEngine::SPACING_REACH;

        Data::Line key;
        size_t compared = 0;
        if (isAfter)
        {
            // The low edges at or behind the high edge of the rectangle, ascending
            key.position = high;
            for (auto it = std::lower_bound(lines.cbegin(), lines.cend(), key, &Data::isLessLine);
                 it != lines.cend() && it->position - high <= reach && compared < PDFContentSnapEngine::MAXIMUM_QUERY_CANDIDATES; ++it)
            {
                ++compared;
                ++m_compared;
                addNeighbor(*it, Feature::LowEdge, otherLow, otherHigh, isVertical, &result);
            }
        }
        else
        {
            // The high edges at or before the low edge of the rectangle, descending
            key.position = low;
            auto it = std::upper_bound(lines.cbegin(), lines.cend(), key, &Data::isLessLine);
            while (it != lines.cbegin() && compared < PDFContentSnapEngine::MAXIMUM_QUERY_CANDIDATES)
            {
                --it;
                if (low - it->position > reach)
                {
                    break;
                }
                ++compared;
                ++m_compared;
                addNeighbor(*it, Feature::HighEdge, otherLow, otherHigh, isVertical, &result);
            }
        }
        return result;
    }

    /// The equal gaps of one axis (a spacing): the rectangle moves, so that its gap to the nearest neighbor equals a gap
    /// between two consecutive neighbors on either side. \p isLowMoving / \p isHighMoving: the edges, which may move.
    void findSpacing(const QRectF& rectangle, bool isVertical, bool isLowMoving, bool isHighMoving, Candidate* best)
    {
        if (!m_data || (!isLowMoving && !isHighMoving))
        {
            return;
        }

        const std::vector<Neighbor> before = findNeighbors(rectangle, isVertical, false);
        const std::vector<Neighbor> after = findNeighbors(rectangle, isVertical, true);

        // The gaps between consecutive neighbors (positive ones only: boxes, which overlap, have none)
        std::vector<PDFReal> gaps;
        for (size_t i = 0; i + 1 < after.size(); ++i)
        {
            const PDFReal gap = getLow(after[i + 1].box, isVertical) - getHigh(after[i].box, isVertical);
            if (gap > 0.0)
            {
                gaps.push_back(gap);
            }
        }
        for (size_t i = 0; i + 1 < before.size(); ++i)
        {
            const PDFReal gap = getLow(before[i].box, isVertical) - getHigh(before[i + 1].box, isVertical);
            if (gap > 0.0)
            {
                gaps.push_back(gap);
            }
        }

        const PDFReal low = isVertical ? rectangle.top() : rectangle.left();
        const PDFReal high = isVertical ? rectangle.bottom() : rectangle.right();
        for (const PDFReal gap : gaps)
        {
            if (isHighMoving && !after.empty())
            {
                Candidate candidate;
                candidate.probe = high;
                candidate.offset = getLow(after.front().box, isVertical) - gap - high;
                candidate.priority = PRIORITY_OBJECT;
                candidate.kind = Kind::Spacing;
                candidate.node = after.front().node;
                consider(best, candidate);
            }
            if (isLowMoving && !before.empty())
            {
                Candidate candidate;
                candidate.probe = low;
                candidate.offset = getHigh(before.front().box, isVertical) + gap - low;
                candidate.priority = PRIORITY_OBJECT;
                candidate.kind = Kind::Spacing;
                candidate.node = before.front().node;
                consider(best, candidate);
            }
        }
    }

    /// The label of the gap between the rectangle and its nearest neighbor in the axis (none without a neighbor)
    void addSpacingLabel(const QRectF& rectangle, bool isVertical, std::vector<PDFContentSnapSpacing>* spacings)
    {
        if (!m_data)
        {
            return;
        }

        const std::vector<Neighbor> before = findNeighbors(rectangle, isVertical, false);
        const std::vector<Neighbor> after = findNeighbors(rectangle, isVertical, true);
        const PDFReal low = isVertical ? rectangle.top() : rectangle.left();
        const PDFReal high = isVertical ? rectangle.bottom() : rectangle.right();
        const PDFReal gapBefore = before.empty() ? std::numeric_limits<PDFReal>::infinity() : low - getHigh(before.front().box, isVertical);
        const PDFReal gapAfter = after.empty() ? std::numeric_limits<PDFReal>::infinity() : getLow(after.front().box, isVertical) - high;
        const bool isAfter = gapAfter < gapBefore;
        const PDFReal gap = isAfter ? gapAfter : gapBefore;
        if (!std::isfinite(gap) || gap <= TIE)
        {
            return;
        }

        const Neighbor& neighbor = isAfter ? after.front() : before.front();
        const PDFReal overlapLow = qMax(isVertical ? rectangle.left() : rectangle.top(), isVertical ? neighbor.box.left() : neighbor.box.top());
        const PDFReal overlapHigh = qMin(isVertical ? rectangle.right() : rectangle.bottom(), isVertical ? neighbor.box.right() : neighbor.box.bottom());
        const PDFReal across = (overlapLow + overlapHigh) * 0.5;

        // From the edge of the rectangle to the edge of the neighbor (its direction tells the side of the neighbor)
        const PDFReal from = isAfter ? high : low;
        const PDFReal to = isAfter ? getLow(neighbor.box, isVertical) : getHigh(neighbor.box, isVertical);

        PDFContentSnapSpacing spacing;
        spacing.line = isVertical ? QLineF(across, from, across, to) : QLineF(from, across, to, across);
        spacing.length = gap;
        spacing.node = neighbor.node;
        spacings->push_back(spacing);
    }

    /// The target of the best candidate of an axis with its guide line over the query extent [queryFrom, queryTo]
    static PDFContentSnapTarget getTarget(const Candidate& candidate, bool isVertical, PDFReal queryFrom, PDFReal queryTo)
    {
        PDFContentSnapTarget target;
        if (!candidate.isValid())
        {
            return target;
        }

        target.kind = candidate.kind;
        target.node = candidate.node;
        target.feature = candidate.feature;
        if (candidate.kind == Kind::Spacing)
        {
            // The spacing labels show the gap
            return target;
        }

        const PDFReal value = candidate.probe + candidate.offset;
        const PDFReal from = candidate.hasExtent ? qMin(candidate.from, queryFrom) : queryFrom;
        const PDFReal to = candidate.hasExtent ? qMax(candidate.to, queryTo) : queryTo;
        if (to - from > 0.0)
        {
            target.line = isVertical ? QLineF(value, from, value, to) : QLineF(from, value, to, value);
        }
        return target;
    }

private:
    static PDFReal getLow(const QRectF& box, bool isVertical) { return isVertical ? box.top() : box.left(); }
    static PDFReal getHigh(const QRectF& box, bool isVertical) { return isVertical ? box.bottom() : box.right(); }

    /// A line of an edge, whose box is a neighbor: the edge of the side, a box overlapping the rectangle in the other axis,
    /// not excluded, not yet in the list
    void addNeighbor(const Data::Line& line, Feature feature, PDFReal otherLow, PDFReal otherHigh, bool isVertical, std::vector<Neighbor>* result) const
    {
        if (line.kind != Kind::Edge || line.feature != feature || isExcluded(line.node) || line.box >= m_data->boxes.size())
        {
            return;
        }

        const QRectF& box = m_data->boxes[line.box];
        const PDFReal boxLow = isVertical ? box.left() : box.top();
        const PDFReal boxHigh = isVertical ? box.right() : box.bottom();
        if (!(boxLow < otherHigh && boxHigh > otherLow))
        {
            return;
        }
        for (const Neighbor& neighbor : *result)
        {
            if (neighbor.node == line.node)
            {
                return;
            }
        }
        result->push_back(Neighbor{ box, line.node });
    }

    const Data* m_data = nullptr;
    const PDFContentSnapOptions& m_options;
    size_t m_compared = 0;
};

PDFContentSnapResult PDFContentSnapEngine::snapPoint(const PDFContentSnapIndex* index, const PDFContentSnapOptions& options, const QPointF& point)
{
    using Query = PDFContentSnapQuery;

    PDFContentSnapResult result;
    result.position = point;

    const PDFContentSnapIndexData* data = index ? index->m_impl.get() : nullptr;
    Query query(data, options);
    if (!query.isActive() || !PDFContentSnapIndexBuilder::isFinite(point))
    {
        return result;
    }

    // A point of an object near in both axes gives both axes
    const PDFContentSnapIndexData::Point* candidatePoint = nullptr;
    if (query.findPoint(point, &candidatePoint))
    {
        result.position = candidatePoint->point;
        result.offset = result.position - point;
        result.horizontal.kind = PDFContentSnapTargetKind::Point;
        result.horizontal.node = candidatePoint->node;
        result.horizontal.feature = candidatePoint->feature;
        result.vertical = result.horizontal;
        result.comparedCandidates = query.getComparedCandidates();
        return result;
    }

    // Else each axis by itself
    Query::Candidate horizontal;
    Query::Candidate vertical;
    query.findLine(true, point.x(), &horizontal);
    query.findLine(false, point.y(), &vertical);

    result.position = QPointF(point.x() + (horizontal.isValid() ? horizontal.offset : 0.0), point.y() + (vertical.isValid() ? vertical.offset : 0.0));
    result.offset = result.position - point;
    result.horizontal = Query::getTarget(horizontal, true, result.position.y(), result.position.y());
    result.vertical = Query::getTarget(vertical, false, result.position.x(), result.position.x());
    result.comparedCandidates = query.getComparedCandidates();
    return result;
}

PDFContentSnapResult PDFContentSnapEngine::snapRectangle(const PDFContentSnapIndex* index, const PDFContentSnapOptions& options, const QRectF& rectangle, PDFContentSnapEdges movingEdges)
{
    using Query = PDFContentSnapQuery;
    using Edge = PDFContentSnapEdge;

    const QRectF box = rectangle.normalized();
    PDFContentSnapResult result;
    result.position = box.topLeft();

    const PDFContentSnapIndexData* data = index ? index->m_impl.get() : nullptr;
    Query query(data, options);
    if (!query.isActive() || !PDFContentSnapIndexBuilder::isFinite(box))
    {
        return result;
    }

    // The alignment of each axis: the lines of the rectangle, which may move (left, center, right; bottom, center, top),
    // in that order on a tie of the same priority
    Query::Candidate horizontal;
    Query::Candidate vertical;
    const std::pair<Edge, PDFReal> verticalLines[] = { { Edge::Left, box.left() }, { Edge::HorizontalCenter, box.center().x() }, { Edge::Right, box.right() } };
    const std::pair<Edge, PDFReal> horizontalLines[] = { { Edge::Bottom, box.top() }, { Edge::VerticalCenter, box.center().y() }, { Edge::Top, box.bottom() } };
    for (const auto& line : verticalLines)
    {
        if (movingEdges.testFlag(line.first))
        {
            query.findLine(true, line.second, &horizontal);
        }
    }
    for (const auto& line : horizontalLines)
    {
        if (movingEdges.testFlag(line.first))
        {
            query.findLine(false, line.second, &vertical);
        }
    }

    // An equal spacing, where no alignment of the same axis is near (snapToObjects only: the query has no index else)
    if (!horizontal.isValid())
    {
        query.findSpacing(box, false, movingEdges.testFlag(Edge::Left), movingEdges.testFlag(Edge::Right), &horizontal);
    }
    if (!vertical.isValid())
    {
        query.findSpacing(box, true, movingEdges.testFlag(Edge::Bottom), movingEdges.testFlag(Edge::Top), &vertical);
    }

    result.offset = QPointF(horizontal.isValid() ? horizontal.offset : 0.0, vertical.isValid() ? vertical.offset : 0.0);
    result.position = box.topLeft() + result.offset;
    const QRectF snapped = box.translated(result.offset);
    result.horizontal = Query::getTarget(horizontal, true, snapped.top(), snapped.bottom());
    result.vertical = Query::getTarget(vertical, false, snapped.left(), snapped.right());

    // The spacing labels: the gap in the axis, which snapped by a spacing, and in the other axis of an axis, which
    // snapped (the frame -snapping: aligned in x, the label is the gap in y)
    if (result.vertical.kind == PDFContentSnapTargetKind::Spacing || result.horizontal.isSnapped())
    {
        query.addSpacingLabel(snapped, true, &result.spacings);
    }
    if (result.horizontal.kind == PDFContentSnapTargetKind::Spacing || result.vertical.isSnapped())
    {
        query.addSpacingLabel(snapped, false, &result.spacings);
    }

    result.comparedCandidates = query.getComparedCandidates();
    return result;
}

}   // namespace pdf
