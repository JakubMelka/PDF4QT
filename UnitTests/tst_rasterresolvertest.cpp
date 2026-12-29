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

// Tests of the normalization of outlines (PDFRasterResolver) by its output edges.
//
// The oracle works with small integer coordinates. Every decision of it - where edges cross, in which order they are, whether they
// are on one place - is made in exact rational arithmetic in 64-bit integers, a double number is only the final position. Clipper2 is the second
// independent way.
//
// randomOutlines runs shortly by default. PDF4QT_RASTER_RESOLVER_RUNS is the number of the outlines of a long run,
// PDF4QT_RASTER_RESOLVER_SEED its seed.

#include <QtTest>

#include "pdfpathboolean.h"
#include "pdfrasterresolver.h"

#include <algorithm>
#include <array>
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

    /// Exact area of polygons with the coordinates 0 to 64 by the bands between all the vertices and crossings
    static std::vector<Row> getExactRows(const std::vector<IntegerPolygon>& polygons, Qt::FillRule fillRule);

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
    static QString compare(const std::vector<Row>& rows, const Edges& output, double tolerance);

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

std::vector<RasterResolverTestHelper::Row> RasterResolverTestHelper::getExactRows(const std::vector<IntegerPolygon>& polygons, Qt::FillRule fillRule)
{
    struct Edge
    {
        ResolverTestPoint top;
        ResolverTestPoint bottom;
        int winding = 0;
    };

    std::vector<Edge> edges;
    std::vector<Fraction> stops;
    for (const IntegerPolygon& polygon : polygons)
    {
        for (size_t i = 0; i < polygon.size(); ++i)
        {
            const ResolverTestPoint& start = polygon[i];
            const ResolverTestPoint& end = polygon[(i + 1) % polygon.size()];
            stops.push_back(Fraction{ start.y, 1 });
            if (start.y != end.y)
            {
                edges.push_back(start.y < end.y ? Edge{ start, end, 1 } : Edge{ end, start, -1 });
            }
        }
    }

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
    std::vector<std::pair<Fraction, int>> crossings;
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
                crossings.emplace_back(Fraction{ edge.top.x * d * dy + (n - edge.top.y * d) * (edge.bottom.x - edge.top.x), dy }, edge.winding);
            }
        }
        std::sort(crossings.begin(), crossings.end(), [](const auto& first, const auto& second) { return first.first < second.first; });

        Row row;
        row.y = double(n) / double(d);
        row.height = double(bottom.numerator * top.denominator - top.numerator * bottom.denominator) / double(top.denominator * bottom.denominator);
        int winding = 0;
        for (size_t j = 0; j < crossings.size();)
        {
            // All edges at one place together
            const Fraction position = crossings[j].first;
            const bool wasInside = isInside(winding, fillRule);
            for (; j < crossings.size() && crossings[j].first == position; ++j)
            {
                winding += crossings[j].second;
            }
            const double x = double(position.numerator) / (double(position.denominator) * double(d));
            const bool isInsideNow = isInside(winding, fillRule);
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

QString RasterResolverTestHelper::compare(const std::vector<Row>& rows, const Edges& output, double tolerance)
{
    Intervals intervals;
    for (const Row& row : rows)
    {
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
    // Clipper2 normalizes the same outlines by an operation with a rectangle around them. The oracle is the judge, where they differ.
    std::mt19937_64 generator(3);
    PDFFlatPolygons everything;
    everything.points = { QPointF(-10.0, -10.0), QPointF(100.0, -10.0), QPointF(100.0, 100.0), QPointF(-10.0, 100.0) };
    everything.ends = { 4 };
    int differenceCount = 0;
    int outlineCount = 0;
    for (int i = 0; i < 7000; ++i)
    {
        const std::vector<IntegerPolygon> polygons = createOutline(Kind(i % int(Kind::Count)), generator);
        PDFFlatPolygons flatPolygons;
        for (const Polygon& polygon : Helper::convert(polygons))
        {
            flatPolygons.points.insert(flatPolygons.points.end(), polygon.cbegin(), polygon.cend());
            flatPolygons.ends.push_back(flatPolygons.points.size());
        }
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            PDFFlatPolygons result;
            QVERIFY(PDFPathBoolean::intersect(flatPolygons, fillRule, everything, fillRule, 1.0 / 16777216.0, &result));
            double clipperArea = 0.0;
            size_t begin = 0;
            for (const size_t end : result.ends)
            {
                for (size_t j = begin; j < end; ++j)
                {
                    const QPointF& point = result.points[j];
                    const QPointF& next = result.points[j + 1 < end ? j + 1 : begin];
                    clipperArea += 0.5 * (point.x() * next.y() - point.y() * next.x());
                }
                begin = end;
            }

            Edges output = Helper::createEdges(Helper::convert(polygons));
            PDFRasterResolver resolver;
            QVERIFY(resolver.resolve(&output, fillRule));
            const double exactArea = Helper::getArea(Helper::getExactRows(polygons, fillRule));
            QVERIFY(std::abs(Helper::getArea(output) - exactArea) < 1e-8);
            ++outlineCount;
            differenceCount += std::abs(std::abs(clipperArea) - exactArea) < 1e-4 ? 0 : 1;
        }
    }
    qInfo() << "Clipper2 differs from the exact area for" << differenceCount << "of" << outlineCount;
    // It has its own errors in outlines with many common points, but it is right nearly always
    QVERIFY(differenceCount < outlineCount / 50);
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
    QVERIFY(isInTime(timer, 10000));
}

QTEST_GUILESS_MAIN(RasterResolverTest)

#include "tst_rasterresolvertest.moc"
