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

// Tests of the normalization of outlines and of the intersection of two outlines (PDFRasterResolver) by their output edges.
//
// The oracle works with small integer coordinates. Every decision of it - where edges cross, in which order they are, whether they
// are on one place - is made in exact rational arithmetic in 64-bit integers, a double number is only the final position. Clipper2 is the second
// independent way.
//
// Outlines with nearly coincident edges, whose numbers cannot be small integers, have an oracle in doubles: an error of its positions
// changes the compared areas only by itself.
//
// The random tests run shortly by default. PDF4QT_RASTER_RESOLVER_RUNS is the number of the outlines, or of the pairs of them, of a long run,
// PDF4QT_RASTER_RESOLVER_SEED its seed.

#include <QtTest>

#include "pdfrasterresolver.h"

#include "clipper2/clipper.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <random>
#include <vector>

using namespace pdf;

/// Point with integer coordinates
struct ResolverTestPoint
{
    qint64 x = 0;
    qint64 y = 0;

    bool operator==(const ResolverTestPoint& other) const = default;
};

class RasterResolverTestHelper
{
public:
    RasterResolverTestHelper() = delete;

    using Edges = std::vector<PDFRasterEdge>;
    using IntegerPolygon = std::vector<ResolverTestPoint>;
    using Polygon = std::vector<QPointF>;

    /// Part of a horizontal line, which is inside
    struct Interval
    {
        double left = 0.0;
        double right = 0.0;
    };
    using Intervals = std::vector<Interval>;

    /// The area at one height: it is the same up to the slopes in a whole band, whose middle it is
    struct Row
    {
        double y = 0.0;
        double height = 0.0;
        Intervals intervals;
    };

    /// Nonnegative fraction
    struct Fraction
    {
        qint64 numerator = 0;
        qint64 denominator = 1;

        bool operator<(const Fraction& other) const { return numerator * other.denominator < other.numerator * denominator; }
        bool operator==(const Fraction& other) const { return numerator * other.denominator == other.numerator * denominator; }
    };

    static bool isInside(int winding, Qt::FillRule fillRule) { return fillRule == Qt::WindingFill ? winding != 0 : winding % 2 != 0; }

    /// Outline with its fill rule
    struct IntegerArea
    {
        std::vector<IntegerPolygon> polygons;
        Qt::FillRule fillRule = Qt::WindingFill;
    };

    struct Area
    {
        std::vector<Polygon> polygons;
        Qt::FillRule fillRule = Qt::WindingFill;
    };

    /// Exact common area of outlines with the coordinates 0 to 64 by the bands between all the vertices and crossings
    static std::vector<Row> getExactRows(const std::vector<IntegerArea>& areas);
    static std::vector<Row> getExactRows(const std::vector<IntegerPolygon>& polygons, Qt::FillRule fillRule) { return getExactRows({ IntegerArea{ polygons, fillRule } }); }

    /// The same in doubles for any numbers
    static std::vector<Row> getRows(const std::vector<Area>& areas);

    /// Edges of two outlines for PDFRasterResolver::intersect
    static Edges createEdges(const std::vector<Polygon>& first, const std::vector<Polygon>& second)
    {
        Edges edges = createEdges(first);
        for (PDFRasterEdge edge : createEdges(second))
        {
            edge.operand = 1;
            edges.push_back(edge);
        }
        return edges;
    }

    static Edges createEdges(const std::vector<Polygon>& polygons)
    {
        Edges edges;
        for (const Polygon& polygon : polygons)
        {
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const QPointF& start = polygon[i];
                const QPointF& end = polygon[(i + 1) % polygon.size()];
                if (start.y() != end.y())
                {
                    edges.emplace_back(start, end);
                }
            }
        }
        return edges;
    }

    static std::vector<Polygon> convert(const std::vector<IntegerPolygon>& polygons)
    {
        std::vector<Polygon> result;
        for (const IntegerPolygon& polygon : polygons)
        {
            Polygon& converted = result.emplace_back();
            for (const ResolverTestPoint& point : polygon)
            {
                converted.emplace_back(double(point.x), double(point.y));
            }
        }
        return result;
    }

    /// Intervals of the edges at the height. The windings have to be 0 or 1 everywhere, except of intervals under the tolerance.
    /// \returns false, if the edges are not closed, or if another winding number is there
    static bool getIntervals(const Edges& edges, double y, double tolerance, Intervals* intervals);

    /// Length of the parts, which are only in one of the sorted sets of intervals
    static double getDifference(const Intervals& first, const Intervals& second);

    /// Checks everything, what has to hold for each output. Returns an empty text, if it is right.
    /// \param tolerance Error of a position
    static QString checkOutput(const Edges& input, const Edges& output, double tolerance);

    /// Compares the output with the oracle
    /// \param minimumHeight Lower bands are not compared (only their areas)
    static QString compare(const std::vector<Row>& rows, const Edges& output, double tolerance, double minimumHeight = 0.0);

    static double getArea(const std::vector<Row>& rows)
    {
        double area = 0.0;
        for (const Row& row : rows)
        {
            for (const Interval& interval : row.intervals)
            {
                area += (interval.right - interval.left) * row.height;
            }
        }
        return area;
    }

    /// Area of the output: the area on the right side of each edge, with its sign
    static double getArea(const Edges& edges)
    {
        double area = 0.0;
        for (const PDFRasterEdge& edge : edges)
        {
            area -= 0.5 * (edge.x1 + edge.x2) * (edge.y2 - edge.y1) * edge.winding;
        }
        return area;
    }

    static QString getText(const std::vector<Polygon>& polygons)
    {
        QString text;
        for (const Polygon& polygon : polygons)
        {
            text += "{ ";
            for (const QPointF& point : polygon)
            {
                text += QString("(%1, %2) ").arg(point.x(), 0, 'g', 17).arg(point.y(), 0, 'g', 17);
            }
            text += "} ";
        }
        return text;
    }
};

std::vector<RasterResolverTestHelper::Row> RasterResolverTestHelper::getExactRows(const std::vector<IntegerArea>& areas)
{
    struct Edge
    {
        ResolverTestPoint top;
        ResolverTestPoint bottom;
        int winding = 0;
        size_t area = 0;
    };

    std::vector<Edge> edges;
    std::vector<Fraction> stops;
    for (size_t area = 0; area < areas.size(); ++area)
    {
        for (const IntegerPolygon& polygon : areas[area].polygons)
        {
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const ResolverTestPoint& start = polygon[i];
                const ResolverTestPoint& end = polygon[(i + 1) % polygon.size()];
                stops.push_back(Fraction{ start.y, 1 });
                if (start.y != end.y)
                {
                    edges.push_back(start.y < end.y ? Edge{ start, end, 1, area } : Edge{ end, start, -1, area });
                }
            }
        }
    }
    std::vector<int> windings(areas.size(), 0);
    auto isInsideAll = [&]()
    {
        bool result = true;
        for (size_t area = 0; area < areas.size(); ++area)
        {
            result = result && isInside(windings[area], areas[area].fillRule);
        }
        return result;
    };

    // Crossings of the lines inside of both edges: first.top + t * d1 = second.top + u * d2, t = numerator / denominator
    for (size_t i = 0; i < edges.size(); ++i)
    {
        for (size_t j = 0; j < i; ++j)
        {
            const Edge& first = edges[i];
            const Edge& second = edges[j];
            const qint64 dx1 = first.bottom.x - first.top.x;
            const qint64 dy1 = first.bottom.y - first.top.y;
            const qint64 dx2 = second.bottom.x - second.top.x;
            const qint64 dy2 = second.bottom.y - second.top.y;
            const qint64 px = second.top.x - first.top.x;
            const qint64 py = second.top.y - first.top.y;
            qint64 denominator = dx1 * dy2 - dy1 * dx2;
            qint64 numerator = px * dy2 - py * dx2;
            qint64 secondNumerator = px * dy1 - py * dx1;
            if (denominator < 0)
            {
                denominator = -denominator;
                numerator = -numerator;
                secondNumerator = -secondNumerator;
            }
            if (denominator != 0 && numerator >= 0 && numerator <= denominator && secondNumerator >= 0 && secondNumerator <= denominator)
            {
                stops.push_back(Fraction{ first.top.y * denominator + numerator * dy1, denominator });
            }
        }
    }
    std::sort(stops.begin(), stops.end());
    stops.erase(std::unique(stops.begin(), stops.end()), stops.end());

    std::vector<Row> rows;
    std::vector<std::pair<Fraction, const Edge*>> crossings;
    for (size_t i = 0; i + 1 < stops.size(); ++i)
    {
        // The middle of the band is n / d
        const Fraction& top = stops[i];
        const Fraction& bottom = stops[i + 1];
        const qint64 n = top.numerator * bottom.denominator + bottom.numerator * top.denominator;
        const qint64 d = 2 * top.denominator * bottom.denominator;

        // Position of an edge multiplied by d: a fraction with the denominator dy
        crossings.clear();
        for (const Edge& edge : edges)
        {
            if (edge.top.y * d < n && edge.bottom.y * d > n)
            {
                const qint64 dy = edge.bottom.y - edge.top.y;
                crossings.emplace_back(Fraction{ edge.top.x * d * dy + (n - edge.top.y * d) * (edge.bottom.x - edge.top.x), dy }, &edge);
            }
        }
        std::sort(crossings.begin(), crossings.end(), [](const auto& first, const auto& second) { return first.first < second.first; });

        Row row;
        row.y = double(n) / double(d);
        row.height = double(bottom.numerator * top.denominator - top.numerator * bottom.denominator) / double(top.denominator * bottom.denominator);
        std::fill(windings.begin(), windings.end(), 0);
        for (size_t j = 0; j < crossings.size();)
        {
            // All edges at one place together
            const Fraction position = crossings[j].first;
            const bool wasInside = isInsideAll();
            for (; j < crossings.size() && crossings[j].first == position; ++j)
            {
                windings[crossings[j].second->area] += crossings[j].second->winding;
            }
            const double x = double(position.numerator) / (double(position.denominator) * double(d));
            const bool isInsideNow = isInsideAll();
            if (!wasInside && isInsideNow)
            {
                row.intervals.push_back(Interval{ x, x });
            }
            else if (wasInside && !isInsideNow)
            {
                row.intervals.back().right = x;
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<RasterResolverTestHelper::Row> RasterResolverTestHelper::getRows(const std::vector<Area>& areas)
{
    struct Edge
    {
        QPointF top;
        QPointF bottom;
        int winding = 0;
        size_t area = 0;

        /// From the nearer end
        double getX(double y) const
        {
            const double ratio = (y - top.y()) / (bottom.y() - top.y());
            return ratio < 0.5 ? top.x() + (bottom.x() - top.x()) * ratio : bottom.x() - (bottom.x() - top.x()) * ((bottom.y() - y) / (bottom.y() - top.y()));
        }
    };

    std::vector<Edge> edges;
    std::vector<double> stops;
    for (size_t area = 0; area < areas.size(); ++area)
    {
        for (const Polygon& polygon : areas[area].polygons)
        {
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const QPointF& start = polygon[i];
                const QPointF& end = polygon[(i + 1) % polygon.size()];
                stops.push_back(start.y());
                if (start.y() != end.y())
                {
                    edges.push_back(start.y() < end.y() ? Edge{ start, end, 1, area } : Edge{ end, start, -1, area });
                }
            }
        }
    }
    for (size_t i = 0; i < edges.size(); ++i)
    {
        for (size_t j = 0; j < i; ++j)
        {
            const double top = std::max(edges[i].top.y(), edges[j].top.y());
            const double bottom = std::min(edges[i].bottom.y(), edges[j].bottom.y());
            const double topDistance = top < bottom ? edges[i].getX(top) - edges[j].getX(top) : 0.0;
            const double bottomDistance = top < bottom ? edges[i].getX(bottom) - edges[j].getX(bottom) : 0.0;
            if ((topDistance < 0.0 && bottomDistance > 0.0) || (topDistance > 0.0 && bottomDistance < 0.0))
            {
                stops.push_back(top + (bottom - top) * (topDistance / (topDistance - bottomDistance)));
            }
        }
    }
    std::sort(stops.begin(), stops.end());

    std::vector<Row> rows;
    std::vector<std::pair<double, const Edge*>> crossings;
    std::vector<int> windings(areas.size(), 0);
    for (size_t i = 0; i + 1 < stops.size(); ++i)
    {
        Row row;
        row.y = 0.5 * (stops[i] + stops[i + 1]);
        row.height = stops[i + 1] - stops[i];
        if (!(row.y > stops[i] && row.y < stops[i + 1]))
        {
            continue;
        }
        crossings.clear();
        for (const Edge& edge : edges)
        {
            if (edge.top.y() < row.y && edge.bottom.y() > row.y)
            {
                crossings.emplace_back(edge.getX(row.y), &edge);
            }
        }
        std::sort(crossings.begin(), crossings.end());
        std::fill(windings.begin(), windings.end(), 0);
        bool wasInside = false;
        for (const auto& [x, edge] : crossings)
        {
            windings[edge->area] += edge->winding;
            bool isInsideNow = true;
            for (size_t area = 0; area < areas.size(); ++area)
            {
                isInsideNow = isInsideNow && isInside(windings[area], areas[area].fillRule);
            }
            if (!wasInside && isInsideNow)
            {
                row.intervals.push_back(Interval{ x, x });
            }
            else if (wasInside && !isInsideNow)
            {
                row.intervals.back().right = x;
            }
            wasInside = isInsideNow;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

bool RasterResolverTestHelper::getIntervals(const Edges& edges, double y, double tolerance, Intervals* intervals)
{
    std::vector<std::pair<double, int>> crossings;
    for (const PDFRasterEdge& edge : edges)
    {
        // An edge can end exactly at this height, another one begins there then
        if (edge.y1 <= y && edge.y2 > y)
        {
            crossings.emplace_back(edge.x1 + (edge.x2 - edge.x1) * ((y - edge.y1) / (edge.y2 - edge.y1)), edge.winding);
        }
    }
    std::sort(crossings.begin(), crossings.end());

    intervals->clear();
    int winding = 0;
    for (size_t i = 0; i < crossings.size(); ++i)
    {
        winding += crossings[i].second;
        const double left = crossings[i].first;
        const double right = i + 1 < crossings.size() ? crossings[i + 1].first : left;
        if (winding != 0 && right > left)
        {
            if (winding != 1 && right - left > tolerance)
            {
                return false;
            }
            if (!intervals->empty() && intervals->back().right == left)
            {
                intervals->back().right = right;
            }
            else
            {
                intervals->push_back(Interval{ left, right });
            }
        }
    }
    return winding == 0;
}

double RasterResolverTestHelper::getDifference(const Intervals& first, const Intervals& second)
{
    // Change of the number of the intervals of each set at each end
    std::vector<std::array<double, 3>> ends;
    for (const Interval& interval : first)
    {
        ends.push_back({ interval.left, 1.0, 0.0 });
        ends.push_back({ interval.right, -1.0, 0.0 });
    }
    for (const Interval& interval : second)
    {
        ends.push_back({ interval.left, 0.0, 1.0 });
        ends.push_back({ interval.right, 0.0, -1.0 });
    }
    std::sort(ends.begin(), ends.end());
    double difference = 0.0;
    double firstCount = 0.0;
    double secondCount = 0.0;
    for (size_t i = 0; i + 1 < ends.size(); ++i)
    {
        firstCount += ends[i][1];
        secondCount += ends[i][2];
        difference += (firstCount > 0.0) != (secondCount > 0.0) ? ends[i + 1][0] - ends[i][0] : 0.0;
    }
    return difference;
}

QString RasterResolverTestHelper::checkOutput(const Edges& input, const Edges& output, double tolerance)
{
    std::vector<double> stops;
    for (const PDFRasterEdge& edge : output)
    {
        if (!std::isfinite(edge.x1) || !std::isfinite(edge.x2) || !(edge.y1 < edge.y2) || std::abs(edge.winding) != 1)
        {
            return "invalid edge";
        }
        stops.push_back(edge.y1);
        stops.push_back(edge.y2);

        // It is a part of an edge of the input
        const bool isPart = std::any_of(input.cbegin(), input.cend(), [&](const PDFRasterEdge& source)
        {
            auto getX = [&](double y) { return source.x1 + (source.x2 - source.x1) * ((y - source.y1) / (source.y2 - source.y1)); };
            return source.y1 <= edge.y1 && source.y2 >= edge.y2 && std::abs(getX(edge.y1) - edge.x1) <= tolerance && std::abs(getX(edge.y2) - edge.x2) <= tolerance;
        });
        if (!isPart)
        {
            return QString("edge (%1, %2) - (%3, %4) is not in the input").arg(edge.x1).arg(edge.y1).arg(edge.x2).arg(edge.y2);
        }
    }

    // Between two stops no edge begins or ends
    std::sort(stops.begin(), stops.end());
    stops.erase(std::unique(stops.begin(), stops.end()), stops.end());
    Intervals intervals;
    for (size_t i = 0; i + 1 < stops.size(); ++i)
    {
        const double y = 0.5 * (stops[i] + stops[i + 1]);
        if (y > stops[i] && y < stops[i + 1] && !getIntervals(output, y, tolerance, &intervals))
        {
            return QString("wrong winding number at y = %1").arg(y, 0, 'g', 17);
        }
    }
    return QString();
}

QString RasterResolverTestHelper::compare(const std::vector<Row>& rows, const Edges& output, double tolerance, double minimumHeight)
{
    Intervals intervals;
    for (const Row& row : rows)
    {
        if (row.height < minimumHeight)
        {
            continue;
        }
        if (!getIntervals(output, row.y, tolerance, &intervals))
        {
            return QString("wrong winding number at y = %1").arg(row.y, 0, 'g', 17);
        }
        const double difference = getDifference(row.intervals, intervals);
        if (!(difference <= tolerance))
        {
            return QString("difference %1 at y = %2").arg(difference).arg(row.y, 0, 'g', 17);
        }
    }
    const double areaDifference = std::abs(getArea(rows) - getArea(output));
    return areaDifference <= 100.0 * tolerance ? QString() : QString("difference of the areas %1").arg(areaDifference);
}

class RasterResolverTest : public QObject
{
    Q_OBJECT

private slots:
    void simpleOutlines();
    void randomOutlines_data();
    void randomOutlines();
    void movedOutlines_data();
    void movedOutlines();
    void clipperOutlines();
    void edgePositions();
    void work();
    void simpleIntersections();
    void randomIntersections_data();
    void randomIntersections();
    void nearIntersections_data();
    void nearIntersections();
    void nestedIntersections();
    void coincidentLines();
    void wrongOrderByRounding();
    void clipperIntersections();
    void intersectionLimits();
    void anyNumbers();
    void invalidEdges();
    void extremeEdges();
    void edgesThroughOnePoint();
    void crossingCounts();
    void openRightSide();
    void limits();

private:
    using Helper = RasterResolverTestHelper;
    using Edges = Helper::Edges;
    using IntegerPolygon = Helper::IntegerPolygon;
    using Polygon = Helper::Polygon;

    enum class Kind
    {
        SmallGrid,      ///< 9 x 9 points: nearly everything meets
        LargeGrid,      ///< 65 x 65 points
        Lines,          ///< Points on a few vertical and diagonal lines: overlapping edges
        Repeated,       ///< The same polygon several times, in both directions
        OnePoint,       ///< Segments through one point
        Spikes,         ///< Repeated points and lines there and back
        Rectangles,
        Count
    };

    /// Error of the positions, which are computed from coordinates up to 64 in doubles
    static constexpr double TOLERANCE = 1.0e-11;

    static std::vector<IntegerPolygon> createOutline(Kind kind, std::mt19937_64& generator);

    /// Normalizes the outline by both rules and compares it with the oracle
    static QString check(const std::vector<IntegerPolygon>& polygons);

    /// The second outline of a pair: another one, or one made from the first one
    enum class Pair
    {
        Other,          ///< Random outline of any kind
        Same,
        Reversed,
        Moved,          ///< By whole numbers, so many vertices are on the edges of the first one
        Turned,         ///< x and y exchanged: the vertices on the diagonal are common
        Neighbor,       ///< Moved by the whole width: common sides, or only touched points
        Inside,         ///< The first one twice larger, so it is around the second one
        Empty,          ///< No polygon, or one without an area
        Count
    };

    static std::vector<IntegerPolygon> createOther(Pair pair, std::vector<IntegerPolygon>* polygons, std::mt19937_64& generator);

    /// Intersects the outlines by all pairs of the rules in both orders and compares everything with the oracle
    static QString checkPair(const std::vector<IntegerPolygon>& first, const std::vector<IntegerPolygon>& second);

    static quint64 getSeed() { return qEnvironmentVariable("PDF4QT_RASTER_RESOLVER_SEED", "1").toULongLong(); }
    /// \param part Part of the long run
    static qint64 getRunCount(qint64 count, int part) { return std::max(count, qEnvironmentVariable("PDF4QT_RASTER_RESOLVER_RUNS").toLongLong() / part); }

    /// Fails, if the test is too slow
    static bool isInTime(const QElapsedTimer& timer, qint64 milliseconds)
    {
        const int factor = qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR");
        return timer.elapsed() < milliseconds * std::max(factor, 1);
    }
};

std::vector<RasterResolverTest::IntegerPolygon> RasterResolverTest::createOutline(Kind kind, std::mt19937_64& generator)
{
    auto random = [&generator](qint64 minimum, qint64 maximum) { return minimum + qint64(generator() % quint64(maximum - minimum + 1)); };

    std::vector<IntegerPolygon> polygons;
    const qint64 polygonCount = random(1, 3);
    for (qint64 i = 0; i < polygonCount; ++i)
    {
        IntegerPolygon polygon;
        const qint64 pointCount = random(3, 8);
        switch (kind)
        {
            case Kind::SmallGrid:
            case Kind::LargeGrid:
            case Kind::Repeated:
                for (qint64 j = 0; j < pointCount; ++j)
                {
                    const qint64 size = kind == Kind::LargeGrid ? 64 : 8;
                    polygon.push_back({ random(0, size), random(0, size) });
                }
                break;

            case Kind::Lines:
                for (qint64 j = 0; j < pointCount; ++j)
                {
                    const qint64 y = random(0, 16);
                    polygon.push_back({ random(0, 1) != 0 ? 8 * random(0, 2) : y, y });
                }
                break;

            case Kind::OnePoint:
                // Lines from [16 - a, 16 - b] to [16 + a, 16 + b] and a side around
                for (qint64 j = 0; j < (pointCount + 1) / 2; ++j)
                {
                    const qint64 a = random(-16, 16);
                    const qint64 b = random(-16, 16);
                    polygon.push_back({ 16 - a, 16 - b });
                    polygon.push_back({ 16 + a, 16 + b });
                }
                break;

            case Kind::Spikes:
                for (qint64 j = 0; j < pointCount; ++j)
                {
                    const ResolverTestPoint point{ random(0, 12), random(0, 12) };
                    polygon.push_back(point);
                    if (random(0, 2) == 0)
                    {
                        polygon.push_back(point);
                    }
                    if (random(0, 2) == 0)
                    {
                        polygon.push_back({ random(0, 12), random(0, 12) });
                        polygon.push_back(point);
                    }
                }
                break;

            case Kind::Rectangles:
            {
                const ResolverTestPoint corner{ random(0, 10), random(0, 10) };
                const ResolverTestPoint opposite{ random(0, 10), random(0, 10) };
                polygon = { corner, { opposite.x, corner.y }, opposite, { corner.x, opposite.y } };
                break;
            }

            case Kind::Count:
                break;
        }
        polygons.push_back(polygon);
    }

    if (kind == Kind::Repeated)
    {
        const std::vector<IntegerPolygon> copy = polygons;
        for (IntegerPolygon polygon : copy)
        {
            for (qint64 count = random(1, 3); count > 0; --count)
            {
                if (random(0, 1) != 0)
                {
                    std::reverse(polygon.begin(), polygon.end());
                }
                polygons.push_back(polygon);
            }
        }
    }
    return polygons;
}

QString RasterResolverTest::check(const std::vector<IntegerPolygon>& polygons)
{
    const std::vector<Polygon> converted = Helper::convert(polygons);
    const Edges input = Helper::createEdges(converted);
    for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
    {
        Edges output = input;
        PDFRasterResolver resolver;
        QString error = resolver.resolve(&output, fillRule) ? QString() : QString("not normalized");
        if (error.isEmpty())
        {
            error = Helper::checkOutput(input, output, TOLERANCE);
        }
        if (error.isEmpty())
        {
            error = Helper::compare(Helper::getExactRows(polygons, fillRule), output, 10.0 * TOLERANCE);
        }
        if (!error.isEmpty())
        {
            return QString("%1, %2: %3").arg(error, fillRule == Qt::WindingFill ? "nonzero" : "even-odd", Helper::getText(converted));
        }
    }
    return QString();
}

void RasterResolverTest::simpleOutlines()
{
    // The oracle against areas computed by hand. Two squares 4 x 4 with the common part 2 x 2, in the same and in the opposite directions
    const IntegerPolygon first = { { 0, 0 }, { 4, 0 }, { 4, 4 }, { 0, 4 } };
    const IntegerPolygon second = { { 2, 2 }, { 6, 2 }, { 6, 6 }, { 2, 6 } };
    const IntegerPolygon reversed(second.crbegin(), second.crend());
    QCOMPARE(Helper::getArea(Helper::getExactRows({ first, second }, Qt::WindingFill)), 28.0);
    QCOMPARE(Helper::getArea(Helper::getExactRows({ first, second }, Qt::OddEvenFill)), 24.0);
    QCOMPARE(Helper::getArea(Helper::getExactRows({ first, reversed }, Qt::WindingFill)), 24.0);
    // A bow tie of two triangles 4 x 2 / 2, crossed at [2, 2]
    const IntegerPolygon tie = { { 0, 0 }, { 4, 0 }, { 0, 4 }, { 4, 4 } };
    QCOMPARE(Helper::getArea(Helper::getExactRows({ tie }, Qt::WindingFill)), 8.0);

    for (const std::vector<IntegerPolygon>& polygons : { std::vector<IntegerPolygon>{ first, second }, { first, reversed }, { tie }, { tie, first }, { first, first }, { first, IntegerPolygon(first.crbegin(), first.crend()) } })
    {
        const QString error = check(polygons);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }

    // The edges of a simple outline are kept bit by bit, also in their number, and they have no crossing
    const std::vector<Polygon> triangle = { { QPointF(0.1, 0.2), QPointF(7.3, 1.9), QPointF(3.3, 5.7) } };
    const Edges input = Helper::createEdges(triangle);
    Edges output = input;
    PDFRasterResolver resolver;
    QVERIFY(resolver.resolve(&output, Qt::WindingFill));
    QCOMPARE(output.size(), input.size());
    QCOMPARE(resolver.getCrossingCount(), size_t(0));
    for (const PDFRasterEdge& edge : output)
    {
        QVERIFY(std::any_of(input.cbegin(), input.cend(), [&edge](const PDFRasterEdge& source)
        {
            return source.x1 == edge.x1 && source.y1 == edge.y1 && source.x2 == edge.x2 && source.y2 == edge.y2 && source.slope == edge.slope;
        }));
    }

    // Many of them with any numbers
    std::mt19937_64 generator(4);
    std::uniform_real_distribution<double> position(-1000.0, 1000.0);
    for (int i = 0; i < 2000; ++i)
    {
        const Edges source = Helper::createEdges({ { QPointF(position(generator), position(generator)), QPointF(position(generator), position(generator)), QPointF(position(generator), position(generator)) } });
        Edges result = source;
        QVERIFY(resolver.resolve(&result, Qt::OddEvenFill));
        QCOMPARE(result.size(), source.size());
        for (const PDFRasterEdge& edge : result)
        {
            QVERIFY(std::any_of(source.cbegin(), source.cend(), [&edge](const PDFRasterEdge& other) { return other.x1 == edge.x1 && other.y1 == edge.y1 && other.x2 == edge.x2 && other.y2 == edge.y2; }));
        }
    }

    // The same object again, with one crossing: the bow tie has two edges crossed and none is cut by its fill rule except of there
    output = Helper::createEdges(Helper::convert({ tie }));
    QVERIFY(resolver.resolve(&output, Qt::WindingFill));
    QCOMPARE(resolver.getCrossingCount(), size_t(1));
    QCOMPARE(output.size(), size_t(4));

    output.clear();
    QVERIFY(resolver.resolve(&output, Qt::WindingFill));
    QVERIFY(output.empty());
}

void RasterResolverTest::randomOutlines_data()
{
    QTest::addColumn<int>("kind");

    QTest::newRow("small grid") << int(Kind::SmallGrid);
    QTest::newRow("large grid") << int(Kind::LargeGrid);
    QTest::newRow("overlapping lines") << int(Kind::Lines);
    QTest::newRow("repeated outlines") << int(Kind::Repeated);
    QTest::newRow("one point") << int(Kind::OnePoint);
    QTest::newRow("spikes") << int(Kind::Spikes);
    QTest::newRow("rectangles") << int(Kind::Rectangles);
}

void RasterResolverTest::randomOutlines()
{
    QFETCH(int, kind);

    const quint64 seed = qEnvironmentVariable("PDF4QT_RASTER_RESOLVER_SEED", "1").toULongLong();
    const qint64 longRun = qEnvironmentVariable("PDF4QT_RASTER_RESOLVER_RUNS").toLongLong() / int(Kind::Count);
    const qint64 count = std::max<qint64>(longRun, 3000);
    std::mt19937_64 generator(seed * 100 + quint64(kind));
    for (qint64 i = 0; i < count; ++i)
    {
        const QString error = check(createOutline(Kind(kind), generator));
        QVERIFY2(error.isEmpty(), qPrintable(QString("%1: %2").arg(i).arg(error)));
    }
}

void RasterResolverTest::movedOutlines_data()
{
    QTest::addColumn<double>("movement");
    QTest::addColumn<QPointF>("offset");

    QTest::newRow("1 ulp") << -1.0 << QPointF();
    QTest::newRow("4 ulp") << -4.0 << QPointF();
    QTest::newRow("1e-12") << 1e-12 << QPointF();
    QTest::newRow("1e-9") << 1e-9 << QPointF();
    QTest::newRow("1e-6") << 1e-6 << QPointF();
    QTest::newRow("1 ulp at 2^20") << -1.0 << QPointF(1048576.0, -1048576.0);
    QTest::newRow("1e-6 at 2^20") << 1e-6 << QPointF(-1048576.0, 1048576.0);
}

void RasterResolverTest::movedOutlines()
{
    QFETCH(double, movement);
    QFETCH(QPointF, offset);

    // The outlines of the oracle, each point is moved a little: edges, which coincided, nearly coincide now, horizontal lines have a tiny height and
    // the points of a crossing are apart. The area can change only by the movement, except of the bands, whose height is
    // comparable with it: they are not compared.
    const qint64 count = std::max<qint64>(qEnvironmentVariable("PDF4QT_RASTER_RESOLVER_RUNS").toLongLong() / 20, 3000);
    const quint64 seed = qEnvironmentVariable("PDF4QT_RASTER_RESOLVER_SEED", "1").toULongLong();
    std::mt19937_64 generator(seed * 1000 + quint64(QTest::currentDataTag()[0]) * 7 + quint64(std::abs(movement) * 1e12));
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    const double ulp = std::nextafter(offset.isNull() ? 64.0 : 1048640.0, 2e6) - (offset.isNull() ? 64.0 : 1048640.0);
    auto move = [&](double value, double positionOffset)
    {
        value += positionOffset;
        if (movement > 0.0)
        {
            return value + movement * distribution(generator);
        }
        const int steps = int(generator() % quint64(2.0 * -movement + 1.0)) + int(movement);
        for (int i = 0; i < std::abs(steps); ++i)
        {
            value = std::nextafter(value, steps > 0 ? 1e10 : -1e10);
        }
        return value;
    };
    const double pointError = std::max(movement, 4.0 * ulp);

    for (qint64 i = 0; i < count; ++i)
    {
        const std::vector<IntegerPolygon> polygons = createOutline(Kind(i % int(Kind::Count)), generator);
        std::vector<Polygon> movedPolygons = Helper::convert(polygons);
        for (Polygon& polygon : movedPolygons)
        {
            for (QPointF& point : polygon)
            {
                point = QPointF(move(point.x(), offset.x()), move(point.y(), offset.y()));
            }
        }

        const Edges input = Helper::createEdges(movedPolygons);
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            Edges output = input;
            PDFRasterResolver resolver;
            QVERIFY(resolver.resolve(&output, fillRule));

            // An edge with a tiny height has a large slope: its position is known only up to its width at a rounded height. So the edges are
            // checked by the distance from the line in the test of the areas, here by the closed bands.
            for (const PDFRasterEdge& edge : output)
            {
                QVERIFY(std::isfinite(edge.x1) && std::isfinite(edge.x2) && edge.y1 < edge.y2 && std::abs(edge.winding) == 1);
            }
            Helper::Intervals intervals;
            const std::vector<Helper::Row> rows = Helper::getExactRows(polygons, fillRule);
            for (const Helper::Row& row : rows)
            {
                if (row.height < 20.0 * pointError)
                {
                    continue;
                }
                const bool isClosed = Helper::getIntervals(output, row.y + offset.y(), 1e-9 + 100.0 * ulp, &intervals);
                QVERIFY2(isClosed, isClosed ? "" : qPrintable(QString("%1: %2").arg(i).arg(Helper::getText(movedPolygons))));
                for (Helper::Interval& interval : intervals)
                {
                    interval.left -= offset.x();
                    interval.right -= offset.x();
                }
                // Every edge can move by the movement times its slope, which is at most 64; there are at most 100 edges
                const double difference = Helper::getDifference(row.intervals, intervals);
                const bool isSame = difference < 100.0 * 130.0 * pointError;
                QVERIFY2(isSame, isSame ? "" : qPrintable(QString("%1: %2 at %3 %4").arg(i).arg(difference).arg(row.y).arg(Helper::getText(movedPolygons))));
            }
        }
    }
}

void RasterResolverTest::clipperOutlines()
{
    // Clipper2 computes the same areas in its own way. The oracle is the judge, where they differ. Clipper2 2.0.1 does not end for some outlines with
    // nearly coincident edges, so it gets only these outlines with small integer coordinates and always the same seed: they are known to end.
    using namespace Clipper2Lib;

    std::mt19937_64 generator(3);
    int differenceCount = 0;
    int outlineCount = 0;
    for (int i = 0; i < 7000; ++i)
    {
        const std::vector<IntegerPolygon> polygons = createOutline(Kind(i % int(Kind::Count)), generator);
        Paths64 paths;
        for (const IntegerPolygon& polygon : polygons)
        {
            Path64& path = paths.emplace_back();
            for (const ResolverTestPoint& point : polygon)
            {
                path.emplace_back(point.x << 24, point.y << 24);
            }
        }
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const double clipperArea = std::abs(Area(Union(paths, fillRule == Qt::WindingFill ? FillRule::NonZero : FillRule::EvenOdd))) * std::ldexp(1.0, -48);
            Edges output = Helper::createEdges(Helper::convert(polygons));
            PDFRasterResolver resolver;
            QVERIFY(resolver.resolve(&output, fillRule));
            const double exactArea = Helper::getArea(Helper::getExactRows(polygons, fillRule));
            QVERIFY(std::abs(Helper::getArea(output) - exactArea) < 1e-8);
            ++outlineCount;
            differenceCount += std::abs(clipperArea - exactArea) < 1e-4 ? 0 : 1;
        }
    }
    qInfo() << "Clipper2 differs from the exact area for" << differenceCount << "of" << outlineCount;
    // It has its own errors in outlines with many common points, but it is right nearly always
    QVERIFY(differenceCount < outlineCount / 50);
}

std::vector<RasterResolverTest::IntegerPolygon> RasterResolverTest::createOther(Pair pair, std::vector<IntegerPolygon>* polygons, std::mt19937_64& generator)
{
    std::vector<IntegerPolygon> other = *polygons;
    ResolverTestPoint movement;
    switch (pair)
    {
        case Pair::Other:
            return createOutline(Kind(generator() % quint64(Kind::Count)), generator);

        case Pair::Same:
        case Pair::Count:
            break;

        case Pair::Reversed:
            for (IntegerPolygon& polygon : other)
            {
                std::reverse(polygon.begin(), polygon.end());
            }
            break;

        case Pair::Moved:
            movement = ResolverTestPoint{ qint64(generator() % 5), qint64(generator() % 5) };
            break;

        case Pair::Turned:
            for (IntegerPolygon& polygon : other)
            {
                for (ResolverTestPoint& point : polygon)
                {
                    std::swap(point.x, point.y);
                }
            }
            break;

        case Pair::Neighbor:
        {
            qint64 left = 64;
            qint64 right = 0;
            for (const IntegerPolygon& polygon : other)
            {
                for (const ResolverTestPoint& point : polygon)
                {
                    left = std::min(left, point.x);
                    right = std::max(right, point.x);
                }
            }
            movement.x = right - left;
            break;
        }

        case Pair::Inside:
            for (IntegerPolygon& polygon : *polygons)
            {
                for (ResolverTestPoint& point : polygon)
                {
                    point = ResolverTestPoint{ 2 * point.x, 2 * point.y };
                }
            }
            movement = ResolverTestPoint{ 8, 8 };
            break;

        case Pair::Empty:
            other.clear();
            if (generator() % 2 == 0)
            {
                other.push_back({ { 3, 0 }, { 3, 10 }, { 3, 4 } });
            }
            break;
    }
    for (IntegerPolygon& polygon : other)
    {
        for (ResolverTestPoint& point : polygon)
        {
            point = ResolverTestPoint{ point.x + movement.x, point.y + movement.y };
        }
    }
    return other;
}

QString RasterResolverTest::checkPair(const std::vector<IntegerPolygon>& first, const std::vector<IntegerPolygon>& second)
{
    const std::vector<Polygon> firstPolygons = Helper::convert(first);
    const std::vector<Polygon> secondPolygons = Helper::convert(second);
    PDFRasterResolver resolver;
    for (const Qt::FillRule firstRule : { Qt::WindingFill, Qt::OddEvenFill })
    {
        for (const Qt::FillRule secondRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const std::vector<Helper::Row> rows = Helper::getExactRows({ Helper::IntegerArea{ first, firstRule }, Helper::IntegerArea{ second, secondRule } });
            QString error;
            Edges common;
            for (const bool isExchanged : { false, true })
            {
                const Edges input = isExchanged ? Helper::createEdges(secondPolygons, firstPolygons) : Helper::createEdges(firstPolygons, secondPolygons);
                common = input;
                if (!resolver.intersect(&common, isExchanged ? secondRule : firstRule, isExchanged ? firstRule : secondRule))
                {
                    error = "not intersected";
                }
                if (std::any_of(common.cbegin(), common.cend(), [](const PDFRasterEdge& edge) { return edge.operand != 0; }))
                {
                    error = "operand of the result";
                }
                error = error.isEmpty() ? Helper::checkOutput(input, common, TOLERANCE) : error;
                error = error.isEmpty() ? Helper::compare(rows, common, 10.0 * TOLERANCE) : error;
                if (!error.isEmpty())
                {
                    error += isExchanged ? " exchanged" : "";
                    break;
                }
            }

            // The areas of both together are those of the union and of the common part
            if (error.isEmpty())
            {
                Edges firstEdges = Helper::createEdges(firstPolygons);
                Edges secondEdges = Helper::createEdges(secondPolygons);
                bool isResolved = resolver.resolve(&firstEdges, firstRule) && resolver.resolve(&secondEdges, secondRule);
                Edges unitedEdges = firstEdges;
                unitedEdges.insert(unitedEdges.end(), secondEdges.cbegin(), secondEdges.cend());
                isResolved = isResolved && resolver.resolve(&unitedEdges, Qt::WindingFill);
                const double difference = Helper::getArea(firstEdges) + Helper::getArea(secondEdges) - Helper::getArea(unitedEdges) - Helper::getArea(common);
                error = isResolved && std::abs(difference) < 1000.0 * TOLERANCE ? QString() : QString("area of the union, %1").arg(difference);
            }
            if (!error.isEmpty())
            {
                return QString("%1, rules %2 %3: %4 and %5").arg(error).arg(int(firstRule)).arg(int(secondRule)).arg(Helper::getText(firstPolygons), Helper::getText(secondPolygons));
            }
        }
    }
    return QString();
}

void RasterResolverTest::edgePositions()
{
    // The same line in both directions, from [1, 2] to [5, 10]
    for (const bool isUp : { false, true })
    {
        const PDFRasterEdge edge = isUp ? PDFRasterEdge(QPointF(5.0, 10.0), QPointF(1.0, 2.0)) : PDFRasterEdge(QPointF(1.0, 2.0), QPointF(5.0, 10.0));
        QCOMPARE(edge.x1, 1.0);
        QCOMPARE(edge.y1, 2.0);
        QCOMPARE(edge.x2, 5.0);
        QCOMPARE(edge.y2, 10.0);
        QCOMPARE(edge.slope, 0.5);
        QCOMPARE(edge.winding, isUp ? -1 : 1);
        QCOMPARE(edge.operand, 0);
        QCOMPARE(edge.getX(4.0), 2.0);
        QCOMPARE(edge.getY(2.0), 4.0);
        // Not out of the edge
        QCOMPARE(edge.getX(0.0), 1.0);
        QCOMPARE(edge.getX(20.0), 5.0);
        QCOMPARE(edge.getY(-3.0), 2.0);
        QCOMPARE(edge.getY(30.0), 10.0);
    }
    // To the left side
    const PDFRasterEdge edge(QPointF(5.0, 2.0), QPointF(1.0, 10.0));
    QCOMPARE(edge.slope, -0.5);
    QCOMPARE(edge.getX(4.0), 4.0);
    QCOMPARE(edge.getX(0.0), 5.0);
    QCOMPARE(edge.getX(20.0), 1.0);
    QCOMPARE(edge.getY(4.0), 4.0);
    QCOMPARE(edge.getY(9.0), 2.0);
    QCOMPARE(edge.getY(0.0), 10.0);

    // An infinite slope: the values are at the ends, never something, which is not a number
    const double height = std::numeric_limits<double>::denorm_min();
    for (const double side : { -1.0, 1.0 })
    {
        const PDFRasterEdge flatEdge(QPointF(-5.0 * side, 0.0), QPointF(5.0 * side, height));
        QCOMPARE(flatEdge.slope, side * std::numeric_limits<double>::infinity());
        QCOMPARE(std::abs(flatEdge.getX(0.0)), 5.0);
        QCOMPARE(flatEdge.getX(height), 5.0 * side);
        const double y = flatEdge.getY(1.0);
        QVERIFY(y == 0.0 || y == height);
    }

    // The error of a position is at most 11 * 2^-53 of the largest coordinate. The exact one is a fraction: x1 + k * dx / (1024 * dy) at the height y1 + k / 1024.
    std::mt19937_64 generator(12);
    for (int i = 0; i < 100000; ++i)
    {
        constexpr qint64 SIZE = 1 << 20;
        auto random = [&generator](qint64 minimum, qint64 maximum) { return minimum + qint64(generator() % quint64(maximum - minimum + 1)); };
        const ResolverTestPoint top{ random(-SIZE, SIZE), random(-SIZE, 0) };
        const ResolverTestPoint bottom{ random(-SIZE, SIZE), random(1, 1000) };
        const qint64 lineHeight = bottom.y - top.y;
        const qint64 k = random(1, 1024 * lineHeight - 1);
        const PDFRasterEdge line(QPointF(double(top.x), double(top.y)), QPointF(double(bottom.x), double(bottom.y)));
        // k * dx < 2^31 * 2^21, the whole part and the rest are exact
        const qint64 numerator = k * (bottom.x - top.x);
        const qint64 denominator = 1024 * lineHeight;
        const double exact = double(top.x + numerator / denominator) + double(numerator % denominator) / double(denominator);
        const double largest = double(std::max(std::abs(top.x), std::abs(bottom.x)));
        const double error = std::abs(line.getX(double(top.y) + double(k) / 1024.0) - exact);
        // Two more roundings of the exact value
        QVERIFY2(error <= 13.0 * std::ldexp(largest, -53), qPrintable(QString("%1").arg(error / std::ldexp(largest, -53))));
    }

    // Moved, it is the same line
    PDFRasterEdge movedEdge(QPointF(1.0, 2.0), QPointF(5.0, 10.0));
    movedEdge.move(3.0, 7.0);
    QVERIFY(movedEdge == PDFRasterEdge(QPointF(4.0, 9.0), QPointF(8.0, 17.0)));

    // The largest coordinate is allowed, a larger one is not
    for (const double coordinate : { PDFRasterResolver::MAXIMUM_COORDINATE, std::nextafter(PDFRasterResolver::MAXIMUM_COORDINATE, 1e200) })
    {
        for (const double sign : { -1.0, 1.0 })
        {
            Edges edges = { PDFRasterEdge(QPointF(sign * coordinate, 0.0), QPointF(1.0, 1.0)) };
            PDFRasterResolver resolver;
            QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
            QCOMPARE(edges.size(), size_t(coordinate == 1e150 ? 1 : 0));
        }
    }
}

void RasterResolverTest::work()
{
    // The numbers, from which the budget of a page is computed. A step is an edge crossed by the line in a band, and one more for the band.
    PDFRasterResolver resolver;
    auto getWork = [](size_t edges, size_t steps, size_t crossings, size_t results) { return 6 * edges + steps + 8 * crossings + 6 * results; };

    // A square: two vertical edges, one band, both are in the result
    const std::vector<Polygon> square = { { QPointF(1.0, 1.0), QPointF(5.0, 1.0), QPointF(5.0, 5.0), QPointF(1.0, 5.0) } };
    Edges edges = Helper::createEdges(square);
    QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
    QCOMPARE(resolver.getStepCount(), size_t(3));
    QCOMPARE(resolver.getWork(), getWork(2, 3, 0, 2));

    // Two crossed strips (crossingCounts): four edges in one band, four crossings, eight edges
    const std::vector<Polygon> strips = { { QPointF(0.0, 0.0), QPointF(4.0, 0.0), QPointF(24.0, 20.0), QPointF(20.0, 20.0) }, { QPointF(20.0, 0.0), QPointF(24.0, 0.0), QPointF(4.0, 20.0), QPointF(0.0, 20.0) } };
    edges = Helper::createEdges(strips);
    QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
    QCOMPARE(resolver.getStepCount(), size_t(5));
    QCOMPARE(resolver.getWork(), getWork(4, 5, 4, 8));

    // Their common part is a diamond of four edges
    edges = Helper::createEdges({ strips[0] }, { strips[1] });
    QVERIFY(resolver.intersect(&edges, Qt::WindingFill, Qt::WindingFill));
    QCOMPARE(resolver.getWork(), getWork(4, 5, 4, 4));

    // Two squares, one under the other with a gap: three bands with 2, 0 and 2 edges
    edges = Helper::createEdges({ square[0], { QPointF(1.0, 7.0), QPointF(5.0, 7.0), QPointF(5.0, 9.0), QPointF(1.0, 9.0) } });
    QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
    QCOMPARE(resolver.getStepCount(), size_t(3 + 1 + 3));
    QCOMPARE(resolver.getWork(), getWork(4, 7, 0, 4));

    // A failed call has its work too: three allowed crossings, the fourth one ends it, before the end of the band. Three crossings make the parts over
    // them: the inner two edges cross first, then two pairs at the same height.
    edges = Helper::createEdges(strips);
    QVERIFY(!resolver.resolve(&edges, Qt::WindingFill, 3));
    QCOMPARE(resolver.getCrossingCount(), size_t(4));
    QVERIFY(resolver.getWork() > getWork(4, 5, 4, 0));
    QVERIFY(resolver.getWork() <= getWork(4, 5, 4, 8));
    edges = Helper::createEdges(strips);
    QVERIFY(resolver.resolve(&edges, Qt::WindingFill, 4));
    edges = Helper::createEdges({ strips[0] }, { strips[1] });
    QVERIFY(!resolver.intersect(&edges, Qt::WindingFill, Qt::WindingFill, 3));
    edges = Helper::createEdges({ strips[0] }, { strips[1] });
    QVERIFY(resolver.intersect(&edges, Qt::WindingFill, Qt::WindingFill, 4));

    edges.clear();
    QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
    QCOMPARE(resolver.getWork(), size_t(0));

    // The usual limits, by which the shape of a page is the same in every version
    QCOMPARE(PDFRasterResolver::getMaximumCrossings(0), size_t(16384));
    QCOMPARE(PDFRasterResolver::getMaximumCrossings(10), size_t(16424));
}

void RasterResolverTest::simpleIntersections()
{
    // The oracle and the result against areas computed by hand
    const IntegerPolygon square = { { 0, 0 }, { 4, 0 }, { 4, 4 }, { 0, 4 } };
    const IntegerPolygon movedSquare = { { 2, 2 }, { 6, 2 }, { 6, 6 }, { 2, 6 } };
    const IntegerPolygon neighbor = { { 4, 0 }, { 8, 0 }, { 8, 4 }, { 4, 4 } };
    const IntegerPolygon cornerSquare = { { 4, 4 }, { 8, 4 }, { 8, 8 }, { 4, 8 } };
    const IntegerPolygon inner = { { 1, 1 }, { 3, 1 }, { 3, 3 }, { 1, 3 } };
    const IntegerPolygon tie = { { 0, 0 }, { 4, 0 }, { 0, 4 }, { 4, 4 } };
    const IntegerPolygon triangle = { { 0, 0 }, { 4, 0 }, { 0, 4 } };
    struct Data
    {
        std::vector<IntegerPolygon> first;
        std::vector<IntegerPolygon> second;
        Qt::FillRule firstRule = Qt::WindingFill;
        Qt::FillRule secondRule = Qt::WindingFill;
        double area = 0.0;
    };
    const std::vector<Data> data =
    {
        { { square }, { movedSquare }, Qt::WindingFill, Qt::WindingFill, 4.0 },
        { { square }, { square }, Qt::WindingFill, Qt::OddEvenFill, 16.0 },
        { { square }, { IntegerPolygon(square.crbegin(), square.crend()) }, Qt::WindingFill, Qt::WindingFill, 16.0 },
        { { square }, { neighbor }, Qt::WindingFill, Qt::WindingFill, 0.0 },
        { { square }, { cornerSquare }, Qt::WindingFill, Qt::WindingFill, 0.0 },
        { { square }, { inner }, Qt::OddEvenFill, Qt::WindingFill, 4.0 },
        // Each outline has its own rule: the hole is only in the even-odd one, and only in its own outline
        { { square, inner }, { square }, Qt::OddEvenFill, Qt::WindingFill, 12.0 },
        { { square, inner }, { square }, Qt::WindingFill, Qt::OddEvenFill, 16.0 },
        { { square }, { square, inner }, Qt::WindingFill, Qt::OddEvenFill, 12.0 },
        { { square }, { square, inner }, Qt::OddEvenFill, Qt::WindingFill, 16.0 },
        { { square, inner }, { inner }, Qt::OddEvenFill, Qt::WindingFill, 0.0 },
        { { square, square }, { square }, Qt::OddEvenFill, Qt::WindingFill, 0.0 },
        // The upper triangle of the tie is above both diagonals, x + y <= 4 holds for it (4) and for a half of the lower one: 4 / 2
        { { tie }, { triangle }, Qt::WindingFill, Qt::WindingFill, 4.0 },
        { { square }, { }, Qt::WindingFill, Qt::WindingFill, 0.0 },
        { { }, { square }, Qt::WindingFill, Qt::WindingFill, 0.0 },
        { { }, { }, Qt::WindingFill, Qt::WindingFill, 0.0 },
    };
    for (size_t i = 0; i < data.size(); ++i)
    {
        const double exactArea = Helper::getArea(Helper::getExactRows({ Helper::IntegerArea{ data[i].first, data[i].firstRule }, Helper::IntegerArea{ data[i].second, data[i].secondRule } }));
        QVERIFY2(exactArea == data[i].area, qPrintable(QString("%1: %2").arg(i).arg(exactArea)));
        QCOMPARE(Helper::getArea(Helper::getRows({ Helper::Area{ Helper::convert(data[i].first), data[i].firstRule }, Helper::Area{ Helper::convert(data[i].second), data[i].secondRule } })), exactArea);
        Edges edges = Helper::createEdges(Helper::convert(data[i].first), Helper::convert(data[i].second));
        PDFRasterResolver resolver;
        QVERIFY(resolver.intersect(&edges, data[i].firstRule, data[i].secondRule));
        QCOMPARE(Helper::getArea(edges), data[i].area);
        // Two coincident edges of neighbors can stay without an area between them
        QVERIFY(data[i].area == 0.0 || !edges.empty());
        QVERIFY(edges.empty() || !data[i].first.empty());
        const QString error = checkPair(data[i].first, data[i].second);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }

    // The inner outline goes through bit by bit, without a crossing
    const std::vector<Polygon> innerTriangle = { { QPointF(0.1, 0.2), QPointF(7.3, 1.9), QPointF(3.3, 5.7) } };
    const std::vector<Polygon> outer = { { QPointF(-10.0, -9.0), QPointF(20.0, -8.0), QPointF(4.0, 30.0) } };
    const Edges innerEdges = Helper::createEdges(innerTriangle);
    PDFRasterResolver resolver;
    for (const bool isExchanged : { false, true })
    {
        Edges edges = isExchanged ? Helper::createEdges(outer, innerTriangle) : Helper::createEdges(innerTriangle, outer);
        QVERIFY(resolver.intersect(&edges, Qt::WindingFill, Qt::OddEvenFill));
        QCOMPARE(resolver.getCrossingCount(), size_t(0));
        QCOMPARE(edges.size(), innerEdges.size());
        for (PDFRasterEdge edge : edges)
        {
            QVERIFY(std::any_of(innerEdges.cbegin(), innerEdges.cend(), [&edge](PDFRasterEdge source) { source.winding = edge.winding; return source == edge; }));
        }
    }

    // The same object normalizes again: nothing of the second operand stays, although the edges have it
    Edges edges = Helper::createEdges(Helper::convert({ square }));
    QVERIFY(resolver.resolve(&edges, Qt::OddEvenFill));
    QCOMPARE(Helper::getArea(edges), 16.0);
}

void RasterResolverTest::randomIntersections_data()
{
    QTest::addColumn<int>("pair");

    QTest::newRow("other") << int(Pair::Other);
    QTest::newRow("same") << int(Pair::Same);
    QTest::newRow("reversed") << int(Pair::Reversed);
    QTest::newRow("moved") << int(Pair::Moved);
    QTest::newRow("turned") << int(Pair::Turned);
    QTest::newRow("neighbor") << int(Pair::Neighbor);
    QTest::newRow("inside") << int(Pair::Inside);
    QTest::newRow("empty") << int(Pair::Empty);
}

void RasterResolverTest::randomIntersections()
{
    QFETCH(int, pair);

    std::mt19937_64 generator(getSeed() * 10000 + quint64(pair));
    const qint64 count = getRunCount(Pair(pair) == Pair::Other ? 6000 : 1400, int(Pair::Count));
    for (qint64 i = 0; i < count; ++i)
    {
        std::vector<IntegerPolygon> first = createOutline(Kind(i % int(Kind::Count)), generator);
        if (Pair(pair) == Pair::Inside && Kind(i % int(Kind::Count)) == Kind::LargeGrid)
        {
            // Twice larger numbers would not be in the range of the oracle
            continue;
        }
        const std::vector<IntegerPolygon> second = createOther(Pair(pair), &first, generator);
        const QString error = checkPair(first, second);
        QVERIFY2(error.isEmpty(), qPrintable(QString("%1: %2").arg(i).arg(error)));
    }
}

void RasterResolverTest::nearIntersections_data()
{
    QTest::addColumn<double>("movement");
    QTest::addColumn<bool>("isWhole");

    for (const double movement : { 0.0, 1e-16, 1e-15, 1e-14, 1e-13, 1e-12, 1e-11, 1e-10, 1e-9, 1e-8, 1e-7, 1e-6, 1e-5, 1e-3 })
    {
        QTest::addRow("whole outline %g", movement) << movement << true;
        QTest::addRow("each point %g", movement) << movement << false;
    }
}

void RasterResolverTest::nearIntersections()
{
    QFETCH(double, movement);
    QFETCH(bool, isWhole);

    // A shape and its copy, which is moved a little: all their edges nearly coincide. The numbers of the first one are not integers, so the additions
    // are rounded. A half of the copies has the other direction.
    std::mt19937_64 generator(getSeed() * 100000 + quint64(-std::log10(movement + 1e-30) * 10.0) + (isWhole ? 1 : 0));
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    const qint64 count = getRunCount(400, 100);
    PDFRasterResolver resolver;
    for (qint64 i = 0; i < count; ++i)
    {
        std::vector<Polygon> first = Helper::convert(createOutline(Kind(i % int(Kind::Count)), generator));
        const double angle = i % 3 == 0 ? 0.0 : distribution(generator);
        for (Polygon& polygon : first)
        {
            for (QPointF& point : polygon)
            {
                point = QPointF(point.x() * std::cos(angle) - point.y() * std::sin(angle), point.x() * std::sin(angle) + point.y() * std::cos(angle));
            }
        }
        std::vector<Polygon> second = first;
        QPointF offset(movement * distribution(generator), movement * distribution(generator));
        for (Polygon& polygon : second)
        {
            for (QPointF& point : polygon)
            {
                offset = isWhole ? offset : QPointF(movement * distribution(generator), movement * distribution(generator));
                point += offset;
            }
            if (i % 2 == 0)
            {
                std::reverse(polygon.begin(), polygon.end());
            }
        }

        for (int rules = 0; rules < 4; ++rules)
        {
            const Qt::FillRule firstRule = rules % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
            const Qt::FillRule secondRule = rules < 2 ? Qt::WindingFill : Qt::OddEvenFill;
            const std::vector<Helper::Row> rows = Helper::getRows({ Helper::Area{ first, firstRule }, Helper::Area{ second, secondRule } });
            for (const bool isExchanged : { false, true })
            {
                Edges output = isExchanged ? Helper::createEdges(second, first) : Helper::createEdges(first, second);
                QVERIFY(resolver.intersect(&output, isExchanged ? secondRule : firstRule, isExchanged ? firstRule : secondRule));
                // The positions are right up to the rounding of 1e-14 times the slope. Nearly horizontal edges have large slopes: 1e-6 is the lowest
                // compared band.
                const QString error = Helper::compare(rows, output, 1e-7, 1e-6);
                const double areaDifference = std::abs(Helper::getArea(rows) - Helper::getArea(output));
                const bool isRight = error.isEmpty() && areaDifference < 1e-9;
                QVERIFY2(isRight, isRight ? "" : qPrintable(QString("%1, rules %2, %3 area %4: %5 and %6").arg(i).arg(rules).arg(error).arg(areaDifference).arg(Helper::getText(first), Helper::getText(second))));
            }
        }
    }
}

void RasterResolverTest::nestedIntersections()
{
    // Ten nested clips: the result is the operand of the next intersection. The error of the positions grows by some units in the last place
    // for each of them, it must not be seen in the area: 10 levels * 100 edges * length 100 * 1e-14.
    std::mt19937_64 generator(getSeed() * 1000003);
    const qint64 count = getRunCount(1500, 50);
    PDFRasterResolver resolver;
    int visibleCount = 0;
    double largestDifference = 0.0;
    for (qint64 i = 0; i < count; ++i)
    {
        std::vector<Helper::IntegerArea> areas;
        Edges result;
        Edges reversedResult;
        std::vector<Edges> operands;
        for (int level = 0; level < 10; ++level)
        {
            Helper::IntegerArea area;
            area.fillRule = generator() % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
            if (level > 0 && generator() % 4 == 0)
            {
                // The same or a moved one
                area.polygons = areas[generator() % areas.size()].polygons;
                const qint64 movement = qint64(generator() % 2);
                for (IntegerPolygon& polygon : area.polygons)
                {
                    for (ResolverTestPoint& point : polygon)
                    {
                        point.x += movement;
                    }
                }
            }
            else
            {
                // A large quadrilateral, so there is something left after ten of them, sometimes with a smaller hole
                auto random = [&generator](qint64 minimum, qint64 maximum) { return minimum + qint64(generator() % quint64(maximum - minimum + 1)); };
                area.polygons.push_back({ { random(0, 12), random(0, 12) }, { random(28, 40), random(0, 12) }, { random(28, 40), random(28, 40) }, { random(0, 12), random(28, 40) } });
                if (generator() % 2 == 0)
                {
                    area.polygons.push_back({ { random(14, 26), random(14, 26) }, { random(14, 26), random(14, 26) }, { random(14, 26), random(14, 26) } });
                }
            }
            areas.push_back(area);
            operands.push_back(Helper::createEdges(Helper::convert(area.polygons)));

            auto intersectWith = [&resolver](Edges* edges, Qt::FillRule fillRule, Edges other, Qt::FillRule otherRule)
            {
                for (PDFRasterEdge& edge : other)
                {
                    edge.operand = 1;
                    edges->push_back(edge);
                }
                return resolver.intersect(edges, fillRule, otherRule);
            };
            if (level == 0)
            {
                result = operands.front();
                continue;
            }
            QVERIFY(intersectWith(&result, level == 1 ? areas[0].fillRule : Qt::WindingFill, operands.back(), area.fillRule));

            // The edges are still parts of the original lines with the same bits, after any number of operations
            for (const PDFRasterEdge& edge : result)
            {
                const bool isPart = std::any_of(operands.cbegin(), operands.cend(), [&edge](const Edges& operand)
                {
                    return std::any_of(operand.cbegin(), operand.cend(), [&edge](const PDFRasterEdge& source)
                    {
                        return edge.lineX == source.x1 && edge.lineY == source.y1 && edge.slope == source.slope && edge.y1 >= source.y1 && edge.y2 <= source.y2 &&
                               edge.x1 == (edge.y1 > source.y1 ? source.getX(edge.y1) : source.x1) && edge.x2 == (edge.y2 < source.y2 ? source.getX(edge.y2) : source.x2);
                    });
                });
                QVERIFY(isPart);
            }

            const std::vector<Helper::Row> rows = Helper::getExactRows(areas);
            const QString error = Helper::compare(rows, result, 100.0 * TOLERANCE);
            QVERIFY2(error.isEmpty(), qPrintable(QString("%1 level %2: %3").arg(i).arg(level).arg(error)));
            const double difference = std::abs(Helper::getArea(rows) - Helper::getArea(result));
            QVERIFY2(difference < 1e-9, qPrintable(QString::number(difference)));
            largestDifference = std::max(largestDifference, difference);
            if (level == 9)
            {
                visibleCount += result.empty() ? 0 : 1;
                // From the last one to the first one, also with the other place of the operand
                reversedResult = operands[9];
                for (size_t j = 9; j > 0; --j)
                {
                    QVERIFY(intersectWith(&reversedResult, j == 9 ? areas[9].fillRule : Qt::WindingFill, operands[j - 1], areas[j - 1].fillRule));
                }
                QVERIFY(std::abs(Helper::getArea(rows) - Helper::getArea(reversedResult)) < 1e-9);
            }
        }
    }
    qInfo() << "Largest error of the area" << largestDifference;
    QVERIFY(visibleCount > count / 2);
}

void RasterResolverTest::coincidentLines()
{
    // Nested clips A, B, A, B, ...: from the second one, nothing is changed any more. The edges of this outline cross each other in many points at small
    // angles; before the parts of a line had the same bits, the number of the edges doubled by each pair (57 -> 5181 after 12 of them).
    const std::vector<Polygon> outline =
    {
        { QPointF(14090.0, -200.0), QPointF(-18445.407871751147, 933.0), QPointF(5623.0, 94.0), QPointF(-9128.2790000000005, 638.0), QPointF(17300.0, -314.0) },
        { QPointF(-11910.0, 705.0), QPointF(21864.0, -473.0), QPointF(-19600.0, 1040.0), QPointF(7660.0, -10.0), QPointF(-17320.0, 894.0), QPointF(14780.0, -226.0), QPointF(-16300.0, 860.0) },
        { QPointF(-15650.0, 840.0), QPointF(20780.0, -430.0), QPointF(-7450.8999999999996, 549.60000000000002) },
        { QPointF(16900.0, -300.0), QPointF(-12300.0, 718.81561999999997), QPointF(12010.0, -70.0) },
    };
    Polygon ellipse;
    for (int i = 0; i < 40; ++i)
    {
        const double angle = std::numbers::pi * i / 20.0;
        ellipse.emplace_back(280.0 + 230.0 * std::cos(angle), 280.0 + 200.0 * std::sin(angle));
    }
    const std::array<Edges, 2> operands = { Helper::createEdges(outline), Helper::createEdges({ ellipse }) };
    const double area = Helper::getArea(Helper::getRows({ Helper::Area{ outline, Qt::OddEvenFill }, Helper::Area{ { ellipse } } }));
    QVERIFY(area > 1.0);

    PDFRasterResolver resolver;
    Edges result = operands[0];
    std::vector<size_t> counts;
    for (int level = 1; level < 41; ++level)
    {
        for (PDFRasterEdge edge : operands[size_t(level % 2)])
        {
            edge.operand = 1;
            result.push_back(edge);
        }
        QVERIFY(resolver.intersect(&result, level == 1 ? Qt::OddEvenFill : Qt::WindingFill, level % 2 == 0 ? Qt::OddEvenFill : Qt::WindingFill));
        counts.push_back(result.size());
        QVERIFY2(std::abs(Helper::getArea(result) - area) < 1e-8, qPrintable(QString("%1 %2").arg(level).arg(Helper::getArea(result) - area)));
    }
    // The crossings are found again at the same places, or one unit of the height beside them, so an edge can get a few cuts, but not more and more of them
    QVERIFY2(*std::max_element(counts.cbegin(), counts.cend()) <= counts.front() + 10, qPrintable(QString("%1 %2").arg(counts.front()).arg(*std::max_element(counts.cbegin(), counts.cend()))));

    // The copy is moved by the last bits, so the lines are other ones, and there are many stops. Each pair of lines is exchanged at most two times.
    std::mt19937_64 generator(getSeed() * 9);
    const qint64 count = getRunCount(300, 1000);
    for (qint64 i = 0; i < count; ++i)
    {
        Edges edges;
        auto random = [&generator](double size) { return size * (double(generator() % 2001) / 1000.0 - 1.0); };
        const int lineCount = 2 + int(generator() % 20);
        const QPointF top(500.0 + random(100.0), 0.0);
        const QPointF bottom(500.0 + random(400.0), 700.0);
        const double movement = std::ldexp(1.0, -45 + int(generator() % 5));
        for (int j = 0; j < lineCount; ++j)
        {
            const QPointF movedTop = top + QPointF(movement * double(generator() % 3), 0.0);
            const QPointF movedBottom = bottom + QPointF(movement * double(generator() % 3), 0.0);
            edges.push_back(j % 2 == 0 ? PDFRasterEdge(movedTop, movedBottom) : PDFRasterEdge(movedBottom, movedTop));
            edges.back().operand = int(generator() % 2);
        }
        // Short edges far on the right side: 800 stops at any heights
        for (int j = 0; j < 400; ++j)
        {
            const double y = 0.1 + 699.0 * double(generator() % 1000000) / 1e6;
            edges.emplace_back(QPointF(5000.0, y), QPointF(5000.0, y + 0.7));
        }
        QVERIFY(resolver.intersect(&edges, Qt::WindingFill, Qt::OddEvenFill));
        QVERIFY2(resolver.getCrossingCount() <= size_t(lineCount * (lineCount - 1)), qPrintable(QString("%1 %2").arg(lineCount).arg(resolver.getCrossingCount())));
    }
}

void RasterResolverTest::wrongOrderByRounding()
{
    // The largest coordinates of both lines are 1024, so they are exchanged, if they are in the wrong order by more than 2^-48 * (1024 + 1024) = 2^-37. The
    // numbers under 1024 have the last place 2^-43.
    constexpr double LIMIT = 1.0 / double(qint64(1) << 37);
    constexpr double LAST_PLACE = 1.0 / double(qint64(1) << 43);
    PDFRasterResolver resolver;
    for (const double sign : { 1.0, -1.0 })
    {
        for (const double difference : { LIMIT - LAST_PLACE, LIMIT, LIMIT + LAST_PLACE })
        {
            const PDFRasterEdge first(QPointF(1023.0 * sign, 0.0), QPointF(1024.0 * sign, 1.0));
            const PDFRasterEdge second(QPointF(1024.0 * sign, 0.0), QPointF((1024.0 - difference) * sign, 1.0));
            Edges edges = { first, second };
            QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
            QCOMPARE(resolver.getCrossingCount(), size_t(difference > LIMIT ? 1 : 0));
        }
    }

    // It is the sum of the limits of both lines: one of them has a far end
    for (const double difference : { 1.5 * LIMIT, 2.5 * LIMIT })
    {
        Edges edges = { PDFRasterEdge(QPointF(1023.0, 0.0), QPointF(1024.0, 1.0)), PDFRasterEdge(QPointF(3072.0, 0.0), QPointF(1024.0 - difference, 1.0)) };
        QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
        QCOMPARE(resolver.getCrossingCount(), size_t(difference > 2.0 * LIMIT ? 1 : 0));
    }
    // A part of a line has the limit of the whole line, whose rounding it has
    for (const double farEnd : { 1024.0, 4096.0 })
    {
        PDFRasterEdge part(QPointF(farEnd, -1.0), QPointF(1023.0, 0.0));
        part.x1 = part.x2 = 1023.0;
        part.y1 = 0.0;
        part.y2 = 1.0;
        part.lineX = farEnd;
        part.slope = 0.0;
        Edges edges = { PDFRasterEdge(QPointF(1022.0, 0.0), QPointF(1023.0 + 2.0 * LIMIT, 1.0)), part };
        QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
        QCOMPARE(resolver.getCrossingCount(), size_t(farEnd == 1024.0 ? 1 : 0));
    }

    // Many nearly coincident lines beside each other in the opposite order at the bottom, each pair of neighbors by less than the limit: nothing is
    // exchanged, unless a neighbor is over it. The area has the error of at most k T on the height.
    for (const double step : { 0.4 * LIMIT, 3.0 * LIMIT })
    {
        Edges edges;
        constexpr int COUNT = 101;
        for (int i = 0; i < COUNT; ++i)
        {
            const QPointF top(1000.0 + i * step, 0.0);
            const QPointF bottom(1000.0 + (COUNT - 1 - i) * step, 100.0);
            edges.push_back(i % 2 == 0 ? PDFRasterEdge(top, bottom) : PDFRasterEdge(bottom, top));
        }
        edges.push_back(PDFRasterEdge(QPointF(1010.0, 100.0), QPointF(1010.0, 0.0)));
        QVERIFY(resolver.resolve(&edges, Qt::OddEvenFill));
        QCOMPARE(resolver.getCrossingCount(), size_t(step < LIMIT ? 0 : COUNT * (COUNT - 1) / 2));
        // From the middle of the bundle to 1010
        const double area = 100.0 * (10.0 - 0.5 * (COUNT - 1) * step);
        QVERIFY(std::abs(std::abs(Helper::getArea(edges)) - area) < 100.0 * COUNT * std::max(step, 2.0 * LIMIT));

        // The next band puts them to the right order, when they go apart
        Edges fan;
        for (int i = 0; i < 3; ++i)
        {
            fan.emplace_back(QPointF(1000.0 + i * 0.4 * LIMIT, 0.0), QPointF(1000.0 - i, 100.0));
        }
        fan.emplace_back(QPointF(1500.0, 0.0), QPointF(1500.0, 1e-13));
        QVERIFY(resolver.resolve(&fan, Qt::OddEvenFill));
        QCOMPARE(resolver.getCrossingCount(), size_t(3));
    }
}

void RasterResolverTest::clipperIntersections()
{
    // Only fixed outlines, see clipperOutlines
    using namespace Clipper2Lib;

    std::mt19937_64 generator(6);
    int differenceCount = 0;
    int outlineCount = 0;
    for (int i = 0; i < 4000; ++i)
    {
        std::vector<IntegerPolygon> first = createOutline(Kind(i % int(Kind::Count)), generator);
        const std::vector<IntegerPolygon> second = createOther(i % 3 == 0 ? Pair::Moved : Pair::Other, &first, generator);
        std::array<Paths64, 2> paths;
        for (const int operand : { 0, 1 })
        {
            for (const IntegerPolygon& polygon : operand == 0 ? first : second)
            {
                Path64& path = paths[size_t(operand)].emplace_back();
                for (const ResolverTestPoint& point : polygon)
                {
                    path.emplace_back(point.x << 24, point.y << 24);
                }
            }
        }
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const double clipperArea = std::abs(Area(Intersect(paths[0], paths[1], fillRule == Qt::WindingFill ? FillRule::NonZero : FillRule::EvenOdd))) * std::ldexp(1.0, -48);
            Edges output = Helper::createEdges(Helper::convert(first), Helper::convert(second));
            PDFRasterResolver resolver;
            QVERIFY(resolver.intersect(&output, fillRule, fillRule));
            const double exactArea = Helper::getArea(Helper::getExactRows({ Helper::IntegerArea{ first, fillRule }, Helper::IntegerArea{ second, fillRule } }));
            QVERIFY(std::abs(Helper::getArea(output) - exactArea) < 1e-8);
            ++outlineCount;
            differenceCount += std::abs(clipperArea - exactArea) < 1e-4 ? 0 : 1;
        }
    }
    qInfo() << "Clipper2 differs from the exact area for" << differenceCount << "of" << outlineCount;
    QVERIFY(differenceCount < outlineCount / 50);
}

void RasterResolverTest::intersectionLimits()
{
    // The number of the edges for the limits is that of both outlines together. Each line of one outline crosses all the lines of the other one:
    // 132 * 132 = 17424 crossings are under 16384 + 4 * 264 = 17440, 133 * 133 = 17689 are over 16384 + 4 * 266 = 17448.
    PDFRasterResolver resolver;
    QElapsedTimer timer;
    timer.start();
    for (const int count : { 132, 133 })
    {
        Edges edges;
        for (int i = 0; i < count; ++i)
        {
            edges.emplace_back(QPointF(i, 0.0), QPointF(1000.0 + i, 100.0));
            edges.emplace_back(QPointF(1000.0 + i, 0.0), QPointF(i, 100.0));
            edges.back().operand = 1;
        }
        QCOMPARE(edges.size(), size_t(2 * count));
        QCOMPARE(resolver.intersect(&edges, Qt::WindingFill, Qt::WindingFill), count == 132);
        QCOMPARE(resolver.getCrossingCount(), size_t(count == 132 ? 132 * 132 : 16384 + 8 * 133 + 1));
        if (count == 133)
        {
            // The edges are as they were, up to their order
            QCOMPARE(edges.size(), size_t(266));
            QCOMPARE(std::count_if(edges.cbegin(), edges.cend(), [](const PDFRasterEdge& edge) { return edge.operand == 1; }), 133);
        }
    }

    // The invalid edges of both are left out: the common part of the squares stays
    Edges edges = Helper::createEdges({ { QPointF(1.0, 1.0), QPointF(5.0, 1.0), QPointF(5.0, 5.0), QPointF(1.0, 5.0) } }, { { QPointF(3.0, 2.0), QPointF(9.0, 2.0), QPointF(9.0, 9.0), QPointF(3.0, 9.0) } });
    for (const int operand : { 0, 1 })
    {
        for (const double value : { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 1e200 })
        {
            PDFRasterEdge edge = edges.front();
            edge.operand = operand;
            edge.x2 = value;
            edges.insert(edges.begin(), edge);
            edge = edges.back();
            edge.operand = operand;
            edge.y1 = value;
            edges.push_back(edge);
        }
    }
    QVERIFY(resolver.intersect(&edges, Qt::WindingFill, Qt::OddEvenFill));
    QCOMPARE(Helper::getArea(edges), 6.0);
    QVERIFY(isInTime(timer, 5000));
}

void RasterResolverTest::anyNumbers()
{
    // Any bits as numbers and a hostile mix of large, tiny and equal ones: it always ends, in the limits of the steps, with valid edges
    std::mt19937_64 generator(getSeed() * 77);
    const qint64 count = getRunCount(20000, 20);
    PDFRasterResolver resolver;
    QElapsedTimer timer;
    timer.start();
    auto createNumber = [&generator](int kind)
    {
        switch (kind)
        {
            case 0:
                return std::bit_cast<double>(quint64(generator()));
            case 1:
                return double(generator() % 4);
            case 2:
                return std::nextafter(double(generator() % 3), generator() % 2 == 0 ? 10.0 : -10.0);
            case 3:
                return std::ldexp(double(qint64(generator() % 2001) - 1000), int(generator() % 900) - 450);
            default:
                return std::ldexp(double(generator() % 5), -1074);
        }
    };
    for (qint64 i = 0; i < count; ++i)
    {
        Edges input;
        const int kind = int(generator() % 6);
        const size_t edgeCount = 1 + generator() % 40;
        for (size_t j = 0; j < edgeCount; ++j)
        {
            PDFRasterEdge edge(QPointF(createNumber(kind == 5 ? int(generator() % 5) : kind), createNumber(kind == 5 ? int(generator() % 5) : kind)),
                               QPointF(createNumber(kind == 5 ? int(generator() % 5) : kind), createNumber(kind == 5 ? int(generator() % 5) : kind)));
            edge.slope = generator() % 10 == 0 ? createNumber(0) : edge.slope;
            edge.operand = int(generator() % 2);
            input.push_back(edge);
        }
        for (const bool isIntersection : { false, true })
        {
            Edges output = input;
            const Qt::FillRule fillRule = i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
            QVERIFY(isIntersection ? resolver.intersect(&output, fillRule, i % 3 == 0 ? Qt::WindingFill : Qt::OddEvenFill) : resolver.resolve(&output, fillRule));
            // At most 2 n bands with n edges, and n (n - 1) / 2 exchanges in each of them
            QVERIFY(resolver.getStepCount() <= 2 * edgeCount * (edgeCount + 1));
            QVERIFY(resolver.getCrossingCount() <= edgeCount * edgeCount * edgeCount);
            for (const PDFRasterEdge& edge : output)
            {
                QVERIFY(std::isfinite(edge.x1) && std::isfinite(edge.x2) && edge.y1 < edge.y2 && std::abs(edge.winding) == 1);
            }
        }
    }
    QVERIFY(count > 20000 || isInTime(timer, 20000));
}

void RasterResolverTest::invalidEdges()
{
    // Not a number, infinite, without a height, turned: they are left out, whatever is their place. The others are normalized.
    constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
    constexpr double INFINITE = std::numeric_limits<double>::infinity();
    const Edges square = Helper::createEdges({ { QPointF(1.0, 1.0), QPointF(5.0, 1.0), QPointF(5.0, 5.0), QPointF(1.0, 5.0) } });
    PDFRasterEdge edge;
    edge.x1 = 2.0;
    edge.y1 = 2.0;
    edge.x2 = 3.0;
    edge.y2 = 4.0;
    edge.slope = 0.5;
    edge.winding = 1;

    std::vector<PDFRasterEdge> invalidEdges;
    for (const double value : { NAN_VALUE, INFINITE, -INFINITE })
    {
        for (double PDFRasterEdge::*member : { &PDFRasterEdge::x1, &PDFRasterEdge::y1, &PDFRasterEdge::x2, &PDFRasterEdge::y2 })
        {
            invalidEdges.push_back(edge);
            invalidEdges.back().*member = value;
        }
    }
    invalidEdges.push_back(edge);
    invalidEdges.back().slope = NAN_VALUE;
    // The difference of such numbers can overflow
    invalidEdges.push_back(edge);
    invalidEdges.back().x2 = 1.0e151;
    invalidEdges.push_back(edge);
    invalidEdges.back().y1 = -1.0e151;
    invalidEdges.push_back(edge);
    invalidEdges.back().y2 = edge.y1;
    invalidEdges.push_back(edge);
    std::swap(invalidEdges.back().y1, invalidEdges.back().y2);

    QElapsedTimer timer;
    timer.start();
    PDFRasterResolver resolver;
    for (const PDFRasterEdge& invalidEdge : invalidEdges)
    {
        for (size_t position = 0; position <= square.size(); ++position)
        {
            Edges edges = square;
            edges.insert(edges.begin() + position, invalidEdge);
            QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
            QCOMPARE(edges.size(), size_t(2));
            QCOMPARE(Helper::getArea(edges), 16.0);
        }
        Edges alone = { invalidEdge };
        QVERIFY(resolver.resolve(&alone, Qt::OddEvenFill));
        QVERIFY(alone.empty());
    }
    Edges all = invalidEdges;
    QVERIFY(resolver.resolve(&all, Qt::OddEvenFill));
    QVERIFY(all.empty());
    QVERIFY(isInTime(timer, 5000));
}

void RasterResolverTest::extremeEdges()
{
    QElapsedTimer timer;
    timer.start();
    PDFRasterResolver resolver;

    // Heights of one ulp and slopes up to an infinite one: the areas are nearly zero, or those of the large parts
    const double y = 100.0;
    const double nextY = std::nextafter(y, 200.0);
    for (const double height : { nextY - y, 1e-9, 1e-3 })
    {
        for (const double width : { 1.0, 1e6, 1e140 })
        {
            const std::vector<Polygon> polygons = { { QPointF(0.0, y), QPointF(width, y + height), QPointF(0.0, y + height) },
                                                    { QPointF(-1.0, y - 10.0), QPointF(1.0, y - 10.0), QPointF(1.0, y + 10.0), QPointF(-1.0, y + 10.0) } };
            Edges edges = Helper::createEdges(polygons);
            QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
            Helper::Intervals intervals;
            QVERIFY(Helper::getIntervals(edges, y - 5.0, 0.0, &intervals));
            QCOMPARE(intervals.size(), size_t(1));
            QCOMPARE(intervals[0].left, -1.0);
            QCOMPARE(intervals[0].right, 1.0);
            // The triangle out of the square: similar triangles
            if (width < 1e100)
            {
                const double outside = width > 1.0 ? 0.5 * height * (width - 1.0) * (width - 1.0) / width : 0.0;
                QVERIFY2(std::abs(Helper::getArea(edges) - 40.0 - outside) < 1e-7, qPrintable(QString("%1 %2 %3").arg(height).arg(width).arg(Helper::getArea(edges))));
            }
        }
    }
    // The smallest numbers and an overflowed slope
    for (const double side : { -1.0, 1.0 })
    {
        const Edges source = Helper::createEdges({ { QPointF(side * 1e140, 0.0), QPointF(side * -1e140, std::numeric_limits<double>::denorm_min()), QPointF(5.0, 3.0) } });
        QVERIFY(std::any_of(source.cbegin(), source.cend(), [](const PDFRasterEdge& edge) { return std::isinf(edge.slope); }));
        Edges tiny = source;
        QVERIFY(resolver.resolve(&tiny, Qt::WindingFill));
        QCOMPARE(tiny.size(), source.size());
        for (const PDFRasterEdge& edge : tiny)
        {
            QVERIFY(std::any_of(source.cbegin(), source.cend(), [&edge](const PDFRasterEdge& other) { return other.x1 == edge.x1 && other.y1 == edge.y1 && other.x2 == edge.x2 && other.y2 == edge.y2; }));
        }
    }

    // A star with 10001 points, every line goes nearly through the center: 5 * 10^7 crossings are over the limit, a small step has none
    for (const int step : { 5000, 1 })
    {
        Polygon star;
        for (int i = 0; i < 10001; ++i)
        {
            const double angle = 2.0 * std::numbers::pi * ((qint64(i) * step) % 10001) / 10001;
            star.emplace_back(500.0 + 400.0 * std::cos(angle), 500.0 + 400.0 * std::sin(angle));
        }
        Edges edges = Helper::createEdges({ star });
        const size_t edgeCount = edges.size();
        QCOMPARE(resolver.resolve(&edges, Qt::WindingFill), step == 1);
        QCOMPARE(edges.size(), edgeCount);
        if (step == 1)
        {
            // Area of the regular polygon
            QVERIFY(std::abs(Helper::getArea(edges) - 0.5 * 10001 * 400.0 * 400.0 * std::sin(2.0 * std::numbers::pi / 10001)) < 1e-6);
        }
    }

    // A star, which is normalized: the pentagram {101 / 50}. Its outline by the nonzero rule are 101 spikes: from the outer radius R to the crossings
    // of neighboring lines in the distance of R * cos(50 a) / cos(49 a), a = pi / 101.
    Polygon star;
    for (int i = 0; i < 101; ++i)
    {
        const double angle = 2.0 * std::numbers::pi * ((i * 50) % 101) / 101;
        star.emplace_back(1000.0 * std::cos(angle), 1000.0 * std::sin(angle));
    }
    Edges edges = Helper::createEdges({ star });
    QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
    const double angle = std::numbers::pi / 101;
    const double innerRadius = 1000.0 * std::cos(50 * angle) / std::cos(49 * angle);
    const double expectedArea = 101 * 1000.0 * innerRadius * std::sin(angle);
    QVERIFY2(std::abs(std::abs(Helper::getArea(edges)) - expectedArea) < 1e-6, qPrintable(QString("%1 %2").arg(Helper::getArea(edges)).arg(expectedArea)));
    QVERIFY(isInTime(timer, 10000));
}

void RasterResolverTest::edgesThroughOnePoint()
{
    // Lines through [32, 32] with integer ends, 64 of them, and the same shape turned; the crossing is one point for all
    IntegerPolygon fan;
    for (int i = 0; i < 64; i += 2)
    {
        fan.push_back({ i, 0 });
        fan.push_back({ 64 - i, 64 });
        fan.push_back({ 0, 64 - i });
        fan.push_back({ 64, i });
    }
    IntegerPolygon turnedFan = fan;
    for (ResolverTestPoint& point : turnedFan)
    {
        std::swap(point.x, point.y);
    }
    QElapsedTimer timer;
    timer.start();
    for (const IntegerPolygon& polygon : { fan, turnedFan })
    {
        Edges input = Helper::createEdges(Helper::convert({ polygon }));
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            Edges output = input;
            PDFRasterResolver resolver;
            QVERIFY(resolver.resolve(&output, fillRule));
            const QString error = Helper::checkOutput(input, output, 1e-9);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            const double area = Helper::getArea(Helper::getExactRows({ polygon }, fillRule));
            QVERIFY2(std::abs(Helper::getArea(output) - area) < 1e-7, qPrintable(QString("%1 %2").arg(Helper::getArea(output)).arg(area)));
        }
    }

    // Thousands of lines through one point: over the limit of the crossings, so nothing is done and the edges stay
    Edges many;
    for (int i = 0; i < 5000; ++i)
    {
        many.emplace_back(QPointF(i, 0.0), QPointF(5000.0 - i, 1000.0));
        many.emplace_back(QPointF(5000.0 - i, 1000.0), QPointF(i, 0.0));
    }
    PDFRasterResolver resolver;
    QVERIFY(!resolver.resolve(&many, Qt::WindingFill));
    QCOMPARE(many.size(), size_t(10000));
    QVERIFY(isInTime(timer, 10000));
}

void RasterResolverTest::crossingCounts()
{
    // Outlines, which only touch each other, have no crossing, and no edge is cut more times than it is needed. Edges at one point are sorted by their
    // slopes. The number is the smallest number of the exchanges.
    struct Data
    {
        std::vector<IntegerPolygon> polygons;
        size_t crossingCount = 0;
        size_t edgeCount = 0;
    };
    const std::vector<Data> data =
    {
        // Two triangles with a common upper vertex, one next to the other
        { { { { 10, 0 }, { 0, 10 }, { 5, 10 } }, { { 10, 0 }, { 15, 10 }, { 20, 10 } } }, 0, 4 },
        // The vertex of a triangle touches the left and the right side of another one in the middle of it; the side is not cut, the horizontal lines are no edges
        { { { { 0, 0 }, { 10, 10 }, { 0, 10 } }, { { 5, 5 }, { 20, 5 }, { 20, 7 } } }, 0, 4 },
        { { { { 20, 0 }, { 20, 10 }, { 10, 10 } }, { { 15, 5 }, { 0, 5 }, { 0, 7 } } }, 0, 4 },
        // A vertex under the edge, which goes through it with a larger and a smaller slope
        { { { { 0, 0 }, { 10, 10 }, { 0, 10 } }, { { 5, 5 }, { 11, 7 }, { 12, 6 } } }, 0, 5 },
        // A diamond on a diamond
        { { { { 5, 0 }, { 10, 5 }, { 5, 10 }, { 0, 5 } }, { { 5, 10 }, { 10, 15 }, { 5, 20 }, { 0, 15 } } }, 0, 8 },
        // Two crossed strips: four crossings, each of the four lines is cut to two parts outside of the other strip
        { { { { 0, 0 }, { 4, 0 }, { 24, 20 }, { 20, 20 } }, { { 20, 0 }, { 24, 0 }, { 4, 20 }, { 0, 20 } } }, 4, 8 },
    };
    for (size_t i = 0; i < data.size(); ++i)
    {
        Edges edges = Helper::createEdges(Helper::convert(data[i].polygons));
        PDFRasterResolver resolver;
        QVERIFY(resolver.resolve(&edges, Qt::WindingFill));
        QVERIFY2(resolver.getCrossingCount() == data[i].crossingCount && edges.size() == data[i].edgeCount, qPrintable(QString("%1: %2 %3").arg(i).arg(resolver.getCrossingCount()).arg(edges.size())));
        const QString error = check(data[i].polygons);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
}

void RasterResolverTest::openRightSide()
{
    // The edges on the right side of a vertical line can be missing (a cell of a large outline does not have them): on its left side the area is the
    // same.
    std::mt19937_64 generator(5);
    for (int i = 0; i < 7000; ++i)
    {
        const std::vector<IntegerPolygon> polygons = createOutline(Kind(i % int(Kind::Count)), generator);
        const double limit = 5.0;
        Edges input = Helper::createEdges(Helper::convert(polygons));
        input.erase(std::remove_if(input.begin(), input.end(), [limit](const PDFRasterEdge& edge) { return edge.x1 >= limit && edge.x2 >= limit; }), input.end());
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            Edges output = input;
            PDFRasterResolver resolver;
            QVERIFY(resolver.resolve(&output, fillRule));
            // An edge far on the right side closes everything there
            for (const Helper::Row& row : Helper::getExactRows(polygons, fillRule))
            {
                int winding = 0;
                for (const PDFRasterEdge& edge : output)
                {
                    winding += edge.y1 <= row.y && edge.y2 > row.y ? edge.winding : 0;
                }
                QVERIFY(winding == 0 || winding == 1);
                Edges closed = output;
                if (winding != 0)
                {
                    closed.emplace_back(QPointF(1000.0, row.y + 1.0), QPointF(1000.0, row.y - 1.0));
                }
                Helper::Intervals intervals;
                const bool isClosed = Helper::getIntervals(closed, row.y, TOLERANCE, &intervals);
                Helper::Intervals expected = row.intervals;
                for (Helper::Intervals* limited : { &intervals, &expected })
                {
                    for (Helper::Interval& interval : *limited)
                    {
                        interval.left = std::min(interval.left, limit);
                        interval.right = std::min(interval.right, limit);
                    }
                }
                const bool isSame = isClosed && Helper::getDifference(expected, intervals) < 10.0 * TOLERANCE;
                QVERIFY2(isSame, isSame ? "" : qPrintable(QString("%1 at %2: %3").arg(i).arg(row.y).arg(Helper::getText(Helper::convert(polygons)))));
            }
        }
    }
}

void RasterResolverTest::limits()
{
    QElapsedTimer timer;
    timer.start();
    PDFRasterResolver resolver;

    // Crossings: n lines down and n lines up, which all cross each other; exactly at the limit and one over it
    auto createCrossings = [](size_t lineCount, size_t extraEdges)
    {
        Edges edges;
        for (size_t i = 0; i < lineCount; ++i)
        {
            // Slopes from the left to the right side, each crosses all the others once
            const double position = double(i);
            edges.emplace_back(QPointF(position, 0.0), QPointF(double(lineCount) * 2.0 - position * (1.0 + 0.001 * position), 100.0));
        }
        // Edges far on the right side raise the limit
        for (size_t i = 0; i < extraEdges; ++i)
        {
            edges.emplace_back(QPointF(100000.0, 200.0 + double(i)), QPointF(100000.0, 200.5 + double(i)));
        }
        return edges;
    };
    // 188 * 187 / 2 = 17578 = 16384 + 4 * n for n = 298.5
    for (const size_t edgeCount : { size_t(298), size_t(299) })
    {
        Edges edges = createCrossings(188, edgeCount - 188);
        QCOMPARE(edges.size(), edgeCount);
        QCOMPARE(resolver.resolve(&edges, Qt::WindingFill), edgeCount == 299);
        QCOMPARE(resolver.getCrossingCount(), size_t(edgeCount == 299 ? 17578 : 16384 + 4 * 298 + 1));
    }

    // Nothing of a failed call gets into the next one, although the edges are at the same places in the memory
    Edges reusedEdges = createCrossings(188, 110);
    QVERIFY(!resolver.resolve(&reusedEdges, Qt::WindingFill));
    for (size_t i = 0; i < reusedEdges.size(); ++i)
    {
        // Parallel lines, the last two of them are crossed
        const double position = double(i);
        const double bottomPosition = i + 2 < reusedEdges.size() ? position : (i + 2 == reusedEdges.size() ? position + 2.0 : position);
        reusedEdges[i] = PDFRasterEdge(QPointF(position, 0.0), QPointF(bottomPosition, 100.0));
    }
    QVERIFY(resolver.resolve(&reusedEdges, Qt::OddEvenFill));
    QCOMPARE(resolver.getCrossingCount(), size_t(1));

    // Edges of the result: vertical and horizontal rectangles, whose horizontal lines are not among the edges, so there are no crossings
    std::vector<Polygon> combs;
    for (int i = 0; i < 300; ++i)
    {
        const double position = 4.0 * i;
        combs.push_back({ QPointF(position, 0.0), QPointF(position, 1300.0), QPointF(position + 2.0, 1300.0), QPointF(position + 2.0, 0.0) });
        combs.push_back({ QPointF(-1.0, position + 1.0), QPointF(-1.0, position + 3.0), QPointF(1300.0, position + 3.0), QPointF(1300.0, position + 1.0) });
    }
    Edges edges = Helper::createEdges(combs);
    const size_t edgeCount = edges.size();
    QVERIFY(!resolver.resolve(&edges, Qt::OddEvenFill));
    QCOMPARE(resolver.getCrossingCount(), size_t(0));
    QCOMPARE(edges.size(), edgeCount);

    // Steps: 6000 edges, which begin and end at different places and are all crossed by one line, need 2 * 6000 * 6000 / 2 of them
    edges.clear();
    for (int i = 0; i < 6000; ++i)
    {
        edges.emplace_back(QPointF(i, i), QPointF(i, 6000.0 + i));
    }
    QVERIFY(!resolver.resolve(&edges, Qt::WindingFill));
    QCOMPARE(edges.size(), size_t(6000));
    // A third of them is under the limit
    edges.resize(2000);
    QVERIFY(resolver.resolve(&edges, Qt::WindingFill));

    // Exactly at the limit: a long edges and b short ones, one after another, so there are bands with a, a + 1, a, a + 1, ... edges. The number of the steps
    // is (a + 1) + b (2 a + 3), it is 2^22 + 128 (a + b) for these numbers. One more short edge needs more steps than it allows.
    const int longCount = 1059;
    const int shortCount = 2172;
    const size_t stepLimit = (size_t(1) << 22) + 128 * size_t(longCount + shortCount);
    QCOMPARE(size_t(longCount + 1) + size_t(shortCount) * size_t(2 * longCount + 3), stepLimit);
    for (const int extraCount : { 0, 1 })
    {
        edges.clear();
        for (int i = 0; i < longCount; ++i)
        {
            edges.emplace_back(QPointF(i, 0.0), QPointF(i, 2.0 * (shortCount + 1) + 1.0));
        }
        for (int i = 0; i < shortCount + extraCount; ++i)
        {
            edges.emplace_back(QPointF(5000.0, 2.0 * i + 1.0), QPointF(5000.0, 2.0 * i + 2.0));
        }
        QCOMPARE(resolver.resolve(&edges, Qt::WindingFill), extraCount == 0);
        QVERIFY(extraCount == 0 ? resolver.getStepCount() == stepLimit : resolver.getStepCount() > stepLimit + 128);
    }

    // Edges of the result: two for each allowed crossing. The third band of three squares, one under another, has four edges of the first two behind it.
    std::vector<Polygon> squares;
    for (int i = 0; i < 3; ++i)
    {
        squares.push_back({ QPointF(0.0, 2.0 * i), QPointF(1.0, 2.0 * i), QPointF(1.0, 2.0 * i + 1.0), QPointF(0.0, 2.0 * i + 1.0) });
    }
    for (const size_t maximumCrossings : { size_t(1), size_t(2) })
    {
        edges = Helper::createEdges(squares);
        QCOMPARE(resolver.resolve(&edges, Qt::WindingFill, maximumCrossings), maximumCrossings == 2);
        QCOMPARE(edges.size(), size_t(6));
    }
    QVERIFY(isInTime(timer, 10000));
}

QTEST_GUILESS_MAIN(RasterResolverTest)

#include "tst_rasterresolvertest.moc"
