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

#include <QtTest>

#include "pdfpathboolean.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

class PathBooleanTest : public QObject
{
    Q_OBJECT

private slots:
    void testEmptyOperands();
    void testDisjointPaths();
    void testDisjointPathsKeepCurves();
    void testRectangles();
    void testFillRuleOfOperands();
    void testMixedFillRules();
    void testSubtractionMakesHole();
    void testAlmostCoincidentEdges();
    void testCoincidentEdges_data();
    void testCoincidentEdges();
    void testDegenerateInput();
    void testHugeAndTinyCoordinates();
    void testFillRulesInColumns_data();
    void testFillRulesInColumns();
    void testOperandsKeepCurves();
    void testInvalidNumbers();
    void testInfiniteExtent();
    void testFlattening();
    void testGridOfWorkingSpace();
    void testUniteSubpaths_data();
    void testUniteSubpaths();
    void testUniteSubpathsWithoutArea();

private:
    /// Returns the area of the filled region of the path
    static pdf::PDFReal getArea(const QPainterPath& path);

    /// Verifies the area of the path. The coordinates of the result are snapped
    /// to a grid, which is relative to the size of the geometry, so the areas
    /// can never be compared exactly.
    static void verifyArea(const QPainterPath& path, pdf::PDFReal expectedArea);

    static QPainterPath createPolygon(const std::vector<QPointF>& points, Qt::FillRule fillRule);
    static QPainterPath createRectangle(QRectF rect, Qt::FillRule fillRule);

    static int getCurveCount(const QPainterPath& path);

    /// Rectangles of the height 10, each is given by its left and right side. All of them go in the same direction.
    using Columns = std::vector<std::array<int, 2>>;

    /// Is the column from \p x to x + 1 filled? Every rectangle over it adds 1 to the winding number.
    static bool isFilled(const Columns& columns, Qt::FillRule fillRule, int x);

    static QPainterPath createColumns(const Columns& columns, Qt::FillRule fillRule);
};

pdf::PDFReal PathBooleanTest::getArea(const QPainterPath& path)
{
    // Jakub Melka: we deliberately sum up the signed areas of the subpaths
    // instead of using QPainterPath::toFillPolygons. toFillPolygons resolves the
    // overlaps using QPathClipper, i.e. exactly the code, which these functions
    // replace, so the test would inherit its precision problems. The results of
    // the tested functions have their outer boundaries and holes oriented
    // consistently, so the signed sum is the filled area. The paths used as the
    // expected values below are simple polygons, for which it holds as well.
    // The coordinates are taken relative to the center of the path. Without it
    // the terms of the shoelace formula would be huge compared to the area for a
    // small geometry, which lies far from the origin, and would cancel out.
    const QPointF center = path.controlPointRect().center();

    pdf::PDFReal area = 0.0;

    for (const QPolygonF& polygon : path.toSubpathPolygons())
    {
        for (int i = 0, count = polygon.size(); i < count; ++i)
        {
            const QPointF current = polygon[i] - center;
            const QPointF next = polygon[(i + 1) % count] - center;
            area += (current.x() * next.y() - next.x() * current.y()) * 0.5;
        }
    }

    return std::abs(area);
}

void PathBooleanTest::verifyArea(const QPainterPath& path, pdf::PDFReal expectedArea)
{
    const pdf::PDFReal area = getArea(path);
    const pdf::PDFReal tolerance = qMax(std::abs(expectedArea) * 1e-6, 1e-9);

    QVERIFY2(std::abs(area - expectedArea) <= tolerance,
             qPrintable(QString("area = %1, expected = %2").arg(area, 0, 'g', 12).arg(expectedArea, 0, 'g', 12)));
}

QPainterPath PathBooleanTest::createPolygon(const std::vector<QPointF>& points, Qt::FillRule fillRule)
{
    QPainterPath path;
    path.setFillRule(fillRule);

    for (size_t i = 0; i < points.size(); ++i)
    {
        if (i == 0)
        {
            path.moveTo(points[i]);
        }
        else
        {
            path.lineTo(points[i]);
        }
    }

    path.closeSubpath();
    return path;
}

QPainterPath PathBooleanTest::createRectangle(QRectF rect, Qt::FillRule fillRule)
{
    QPainterPath path;
    path.setFillRule(fillRule);
    path.addRect(rect);
    return path;
}

int PathBooleanTest::getCurveCount(const QPainterPath& path)
{
    int count = 0;
    for (int i = 0; i < path.elementCount(); ++i)
    {
        count += path.elementAt(i).isCurveTo() ? 1 : 0;
    }
    return count;
}

bool PathBooleanTest::isFilled(const Columns& columns, Qt::FillRule fillRule, int x)
{
    int winding = 0;
    for (const std::array<int, 2>& column : columns)
    {
        winding += column[0] <= x && x < column[1] ? 1 : 0;
    }
    return fillRule == Qt::OddEvenFill ? winding % 2 != 0 : winding != 0;
}

QPainterPath PathBooleanTest::createColumns(const Columns& columns, Qt::FillRule fillRule)
{
    QPainterPath path;
    path.setFillRule(fillRule);
    for (const std::array<int, 2>& column : columns)
    {
        path.addRect(QRectF(column[0], 0, column[1] - column[0], 10));
    }
    return path;
}

void PathBooleanTest::testEmptyOperands()
{
    QPainterPath empty;
    QPainterPath rectangle = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);

    QVERIFY(pdf::PDFPathBoolean::intersect(rectangle, empty).isEmpty());
    QVERIFY(pdf::PDFPathBoolean::intersect(empty, rectangle).isEmpty());
    QVERIFY(pdf::PDFPathBoolean::intersect(empty, empty).isEmpty());

    verifyArea(pdf::PDFPathBoolean::subtract(rectangle, empty), 100.0);
    QVERIFY(pdf::PDFPathBoolean::subtract(empty, rectangle).isEmpty());

    verifyArea(pdf::PDFPathBoolean::unite(rectangle, empty), 100.0);
    verifyArea(pdf::PDFPathBoolean::unite(empty, rectangle), 100.0);
    QVERIFY(pdf::PDFPathBoolean::unite(empty, empty).isEmpty());
}

void PathBooleanTest::testDisjointPaths()
{
    QPainterPath first = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);
    QPainterPath second = createRectangle(QRectF(100, 100, 10, 10), Qt::OddEvenFill);

    QVERIFY(pdf::PDFPathBoolean::intersect(first, second).isEmpty());
    verifyArea(pdf::PDFPathBoolean::subtract(first, second), 100.0);
    verifyArea(pdf::PDFPathBoolean::unite(first, second), 200.0);

    // The same, but with operands, which have different fill rules, so the
    // shortcut for disjoint paths cannot be used for the union
    QPainterPath third = createRectangle(QRectF(100, 100, 10, 10), Qt::WindingFill);
    verifyArea(pdf::PDFPathBoolean::unite(first, third), 200.0);
}

void PathBooleanTest::testDisjointPathsKeepCurves()
{
    // A path, which cannot be touched by the operation, must be returned
    // unchanged - including its curves. Precompiled pages store paths in the
    // page space and paint them at an arbitrary zoom, so flattening them
    // during redaction would be visible.
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, 10, 10));

    QPainterPath farAway = createRectangle(QRectF(100, 100, 10, 10), Qt::OddEvenFill);
    QPainterPath result = pdf::PDFPathBoolean::subtract(circle, farAway);

    QCOMPARE(result.elementCount(), circle.elementCount());

    bool hasCurve = false;
    for (int i = 0; i < result.elementCount(); ++i)
    {
        hasCurve = hasCurve || result.elementAt(i).isCurveTo();
    }
    QVERIFY(hasCurve);
}

void PathBooleanTest::testRectangles()
{
    QPainterPath first = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);
    QPainterPath second = createRectangle(QRectF(5, 5, 10, 10), Qt::OddEvenFill);

    verifyArea(pdf::PDFPathBoolean::intersect(first, second), 25.0);
    verifyArea(pdf::PDFPathBoolean::subtract(first, second), 75.0);
    verifyArea(pdf::PDFPathBoolean::unite(first, second), 175.0);

    // A closed square: four lines and no other point
    QCOMPARE(pdf::PDFPathBoolean::intersect(first, second).elementCount(), 5);

    // Intersection is commutative, difference is not
    verifyArea(pdf::PDFPathBoolean::intersect(second, first), 25.0);
    verifyArea(pdf::PDFPathBoolean::subtract(second, first), 75.0);
}

void PathBooleanTest::testFillRuleOfOperands()
{
    // Two concentric squares in the same direction. Using the even-odd fill rule
    // the inner square is a hole, using the non-zero fill rule it is filled.
    auto createConcentricSquares = [](Qt::FillRule fillRule)
    {
        QPainterPath path;
        path.setFillRule(fillRule);
        path.addRect(QRectF(0, 0, 10, 10));
        path.addRect(QRectF(2.5, 2.5, 5, 5));
        return path;
    };

    QPainterPath clipPath = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);

    const pdf::PDFReal oddEvenArea = getArea(pdf::PDFPathBoolean::intersect(createConcentricSquares(Qt::OddEvenFill), clipPath));
    const pdf::PDFReal windingArea = getArea(pdf::PDFPathBoolean::intersect(createConcentricSquares(Qt::WindingFill), clipPath));

    // Even-odd: outer square without the inner one; non-zero: the whole square
    QVERIFY(qAbs(oddEvenArea - 75.0) < 1e-4);
    QVERIFY(qAbs(windingArea - 100.0) < 1e-4);
}

void PathBooleanTest::testMixedFillRules()
{
    // The clipping path uses the even-odd fill rule and has a hole, the clipped
    // path uses the non-zero fill rule. The fill rule of each operand must be
    // resolved using that operand's own rule.
    QPainterPath clipPath;
    clipPath.setFillRule(Qt::OddEvenFill);
    clipPath.addRect(QRectF(0, 0, 10, 10));
    clipPath.addRect(QRectF(2.5, 2.5, 5, 5));

    QPainterPath path = createRectangle(QRectF(0, 0, 10, 10), Qt::WindingFill);

    // 100 (path) intersected with 75 (square with a hole) = 75
    verifyArea(pdf::PDFPathBoolean::intersect(path, clipPath), 75.0);
    verifyArea(pdf::PDFPathBoolean::intersect(clipPath, path), 75.0);

    // The whole square minus the square with a hole leaves the hole
    verifyArea(pdf::PDFPathBoolean::subtract(path, clipPath), 25.0);

    // Union of both is the full square
    verifyArea(pdf::PDFPathBoolean::unite(path, clipPath), 100.0);
}

void PathBooleanTest::testSubtractionMakesHole()
{
    QPainterPath outer = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);
    QPainterPath inner = createRectangle(QRectF(2.5, 2.5, 5, 5), Qt::OddEvenFill);

    QPainterPath result = pdf::PDFPathBoolean::subtract(outer, inner);
    verifyArea(result, 75.0);

    // The hole must really be a hole, not just a second boundary
    QVERIFY(result.contains(QPointF(1.0, 1.0)));
    QVERIFY(!result.contains(QPointF(5.0, 5.0)));
}

void PathBooleanTest::testAlmostCoincidentEdges()
{
    // Issue #328. The tile of a rotated tiling pattern paints a rectangle, which
    // is a hair larger than the pattern bounding box used to clip the tile
    // (the content stream scales by 208.90261, the /BBox is 208.9026), so two
    // edges of the clipping path are almost - but not exactly - coincident with
    // two edges of the clipped path. QPainterPath::intersected returns the whole
    // unclipped diamond for this input.
    //
    // The coordinates are the ones captured from the renderer.
    QPainterPath diamond = createPolygon({ { 458.24737091045876, 403.24463489026584 },
                                           { 525.44893208691985, 336.07626552267232 },
                                           { 458.24737091045876, 268.90884605494404 },
                                           { 391.04580973399766, 336.07721542253751 } }, Qt::WindingFill);

    QPainterPath clipPath = createPolygon({ { 413.61325218221629, 313.52092578633687 },
                                            { 391.04581295088235, 336.07721863778789 },
                                            { 413.61325218221629, 358.6331924965383 } }, Qt::OddEvenFill);

    // The clipping triangle lies inside the diamond, so the intersection is the
    // triangle itself
    const pdf::PDFReal expectedArea = getArea(clipPath);
    QVERIFY(expectedArea > 500.0 && expectedArea < 520.0);

    const QPainterPath result = pdf::PDFPathBoolean::intersect(diamond, clipPath);
    QVERIFY(qAbs(getArea(result) - expectedArea) < 1.0);

    // The result must not escape the clipping path
    QVERIFY(clipPath.controlPointRect().adjusted(-0.1, -0.1, 0.1, 0.1).contains(result.controlPointRect()));
}

void PathBooleanTest::testCoincidentEdges_data()
{
    QTest::addColumn<double>("offset");

    // The clipping triangle shares its apex with the left vertex of the diamond.
    // The offset moves the apex along the diagonal, from well inside the diamond,
    // through the exactly coincident position, to well outside of it.
    for (int i = -8; i <= 8; ++i)
    {
        const double offset = (i == 0) ? 0.0 : std::pow(10.0, double(i) * 0.5 - 4.0) * ((i < 0) ? -1.0 : 1.0);
        QTest::addRow("offset=%g", offset) << offset;
    }
}

void PathBooleanTest::testCoincidentEdges()
{
    QFETCH(double, offset);

    // A diamond with its left vertex at the origin and a triangle cut off it by
    // a vertical line. The apex of the triangle is moved by the offset, so it is
    // exactly on, slightly inside or slightly outside the diamond vertex.
    const double size = 100.0;
    QPainterPath diamond = createPolygon({ { 0.0, 0.0 },
                                           { size, -size },
                                           { 2.0 * size, 0.0 },
                                           { size, size } }, Qt::WindingFill);

    const double cut = 20.0;
    QPainterPath clipPath = createPolygon({ { cut, -cut },
                                            { offset, offset },
                                            { cut, cut } }, Qt::OddEvenFill);

    const QPainterPath result = pdf::PDFPathBoolean::intersect(diamond, clipPath);

    // Whatever the offset is, the result must never be bigger than the clipping
    // path, and it must never escape its bounding box - that is the failure mode
    // of issue #328. The tolerance covers the grid, to which the coordinates of
    // the result are snapped; the failure mode itself is off by a factor of 50,
    // so it is detected regardless.
    QVERIFY(getArea(result) <= getArea(clipPath) * (1.0 + 1e-5) + 1e-6);
    QVERIFY(clipPath.controlPointRect().adjusted(-1e-3, -1e-3, 1e-3, 1e-3).contains(result.controlPointRect()));

    // For a non-negative offset the whole triangle lies inside the diamond
    if (offset >= 0.0)
    {
        verifyArea(result, getArea(clipPath));
    }
}

void PathBooleanTest::testDegenerateInput()
{
    QPainterPath rectangle = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);

    // A path degenerated to a line has no area
    QPainterPath line;
    line.moveTo(0, 5);
    line.lineTo(10, 5);

    QVERIFY(pdf::PDFPathBoolean::intersect(rectangle, line).isEmpty());
    verifyArea(pdf::PDFPathBoolean::subtract(rectangle, line), 100.0);

    // A path degenerated to a single point
    QPainterPath point;
    point.moveTo(5, 5);
    point.lineTo(5, 5);

    QVERIFY(pdf::PDFPathBoolean::intersect(rectangle, point).isEmpty());

    // A triangle, which is not closed, has an area: a filled path is closed implicitly (8.5.3.3)
    QPainterPath triangle;
    triangle.moveTo(1, 1);
    triangle.lineTo(5, 1);
    triangle.lineTo(1, 5);
    QCOMPARE(triangle.elementCount(), 3);
    verifyArea(pdf::PDFPathBoolean::intersect(rectangle, triangle), 8.0);
    verifyArea(pdf::PDFPathBoolean::subtract(rectangle, triangle), 92.0);
    verifyArea(pdf::PDFPathBoolean::uniteSubpaths(triangle), 8.0);

    // Both operands degenerated - this must not divide by a zero extent
    QVERIFY(pdf::PDFPathBoolean::intersect(point, point).isEmpty());
}

void PathBooleanTest::testHugeAndTinyCoordinates()
{
    // The working space is normalized, so neither the magnitude of the
    // coordinates nor the size of the geometry may matter.
    for (double scale : { 1e-6, 1e-3, 1.0, 1e3, 1e6 })
    {
        for (double origin : { 0.0, 1e6, -1e6 })
        {
            QPainterPath first = createRectangle(QRectF(origin, origin, 10.0 * scale, 10.0 * scale), Qt::OddEvenFill);
            QPainterPath second = createRectangle(QRectF(origin + 5.0 * scale, origin + 5.0 * scale, 10.0 * scale, 10.0 * scale), Qt::OddEvenFill);

            const pdf::PDFReal expectedArea = 25.0 * scale * scale;
            const pdf::PDFReal area = getArea(pdf::PDFPathBoolean::intersect(first, second));

            QVERIFY2(qAbs(area - expectedArea) < expectedArea * 1e-4,
                     qPrintable(QString("scale = %1, origin = %2, area = %3, expected = %4").arg(scale).arg(origin).arg(area).arg(expectedArea)));
        }
    }
}

void PathBooleanTest::testFillRulesInColumns_data()
{
    QTest::addColumn<Qt::FillRule>("firstRule");
    QTest::addColumn<Qt::FillRule>("secondRule");

    QTest::newRow("even-odd, even-odd") << Qt::OddEvenFill << Qt::OddEvenFill;
    QTest::newRow("even-odd, nonzero") << Qt::OddEvenFill << Qt::WindingFill;
    QTest::newRow("nonzero, even-odd") << Qt::WindingFill << Qt::OddEvenFill;
    QTest::newRow("nonzero, nonzero") << Qt::WindingFill << Qt::WindingFill;
}

void PathBooleanTest::testFillRulesInColumns()
{
    // Both operands overlap themselves, so each of them has another area by the other fill rule. The first one has fewer elements than the
    // second one, then more of them: the smaller one is normalized.
    QFETCH(Qt::FillRule, firstRule);
    QFETCH(Qt::FillRule, secondRule);
    const Columns few = { { 0, 10 }, { 5, 16 } };
    const Columns many = { { 3, 8 }, { 7, 12 }, { 11, 20 }, { 14, 18 } };
    for (const auto& [first, second] : { std::make_pair(few, many), std::make_pair(many, few), std::make_pair(few, few) })
    {
        const QPainterPath path = createColumns(first, firstRule);
        const QPainterPath otherPath = createColumns(second, secondRule);
        const QPainterPath intersection = pdf::PDFPathBoolean::intersect(path, otherPath);
        const QPainterPath difference = pdf::PDFPathBoolean::subtract(path, otherPath);
        const QPainterPath unitedPath = pdf::PDFPathBoolean::unite(path, otherPath);
        std::array<int, 3> areas = { };
        for (int x = 0; x < 20; ++x)
        {
            const bool isFirst = isFilled(first, firstRule, x);
            const bool isSecond = isFilled(second, secondRule, x);
            const QPointF point(x + 0.5, 5.0);
            QCOMPARE(intersection.contains(point), isFirst && isSecond);
            QCOMPARE(difference.contains(point), isFirst && !isSecond);
            QCOMPARE(unitedPath.contains(point), isFirst || isSecond);
            areas[0] += isFirst && isSecond ? 10 : 0;
            areas[1] += isFirst && !isSecond ? 10 : 0;
            areas[2] += isFirst || isSecond ? 10 : 0;
        }
        verifyArea(intersection, areas[0]);
        verifyArea(difference, areas[1]);
        verifyArea(unitedPath, areas[2]);
    }
}

void PathBooleanTest::testOperandsKeepCurves()
{
    // An operation, whose result is known without a computation, returns the operands as they are, with their curves and their fill rule
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, 10, 10));
    QPainterPath otherCircle;
    otherCircle.addEllipse(QRectF(100, 0, 10, 10));
    QCOMPARE(getCurveCount(circle), 4);

    for (const Qt::FillRule fillRule : { Qt::OddEvenFill, Qt::WindingFill })
    {
        circle.setFillRule(fillRule);
        otherCircle.setFillRule(fillRule);
        QCOMPARE(pdf::PDFPathBoolean::subtract(circle, otherCircle), circle);
        QCOMPARE(pdf::PDFPathBoolean::subtract(circle, QPainterPath()), circle);
        QCOMPARE(pdf::PDFPathBoolean::unite(circle, QPainterPath()), circle);
        QCOMPARE(pdf::PDFPathBoolean::unite(QPainterPath(), circle), circle);
        const QPainterPath unitedPath = pdf::PDFPathBoolean::unite(circle, otherCircle);
        QCOMPARE(getCurveCount(unitedPath), 8);
        QCOMPARE(unitedPath.fillRule(), fillRule);
        QVERIFY(unitedPath.contains(QPointF(5, 5)) && unitedPath.contains(QPointF(105, 5)));
    }

    // One path cannot have two fill rules, so this has to be computed. Two circles over each other are a circle by the nonzero rule only.
    circle.addEllipse(QRectF(0, 0, 10, 10));
    circle.setFillRule(Qt::WindingFill);
    otherCircle.addEllipse(QRectF(100, 0, 10, 10));
    otherCircle.addEllipse(QRectF(200, 0, 10, 10));
    otherCircle.setFillRule(Qt::OddEvenFill);
    const QPainterPath unitedPath = pdf::PDFPathBoolean::unite(circle, otherCircle);
    QCOMPARE(getCurveCount(unitedPath), 0);
    QVERIFY(unitedPath.contains(QPointF(5, 5)));
    QVERIFY(!unitedPath.contains(QPointF(105, 5)));
    QVERIFY(unitedPath.contains(QPointF(205, 5)));
}

void PathBooleanTest::testInvalidNumbers()
{
    // A path with a coordinate, which is not a number or is infinite, has no area. Only one coordinate is changed, so the bounding box,
    // which leaves out the points that are not numbers, can look right.
    const QPainterPath square = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);
    const double infinity = std::numeric_limits<double>::infinity();
    for (const double value : { std::numeric_limits<double>::quiet_NaN(), infinity, -infinity })
    {
        for (int element = 0; element < square.elementCount(); ++element)
        {
            for (const bool isHorizontal : { true, false })
            {
                QPainterPath invalid = createRectangle(QRectF(5, 5, 10, 10), Qt::OddEvenFill);
                const QPainterPath::Element position = invalid.elementAt(element);
                invalid.setElementPositionAt(element, isHorizontal ? value : position.x, isHorizontal ? position.y : value);

                QVERIFY(pdf::PDFPathBoolean::intersect(square, invalid).isEmpty());
                QVERIFY(pdf::PDFPathBoolean::intersect(invalid, square).isEmpty());
                QCOMPARE(pdf::PDFPathBoolean::subtract(square, invalid), square);
                QVERIFY(pdf::PDFPathBoolean::subtract(invalid, square).isEmpty());
                QCOMPARE(pdf::PDFPathBoolean::unite(square, invalid), square);
                QCOMPARE(pdf::PDFPathBoolean::unite(invalid, square), square);
                QVERIFY(pdf::PDFPathBoolean::unite(invalid, invalid).isEmpty());
                QVERIFY(pdf::PDFPathBoolean::uniteSubpaths(invalid).isEmpty());
            }
        }
    }
}

void PathBooleanTest::testInfiniteExtent()
{
    // The coordinates are numbers, but the size of the path is not: it has no area, as a path with an infinite coordinate
    // (QPainterPath takes such coordinates only from a matrix.)
    const QTransform wideMatrix = QTransform::fromScale(1.0e308, 1.0);
    const QPainterPath square = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);
    const QPainterPath wide = wideMatrix.map(createRectangle(QRectF(-1.5, 0, 3, 10), Qt::WindingFill));
    const QPainterPath high = QTransform::fromScale(1.0, 1.0e308).map(createRectangle(QRectF(0, -1.5, 10, 3), Qt::WindingFill));
    for (const QPainterPath& path : { wide, high })
    {
        QCOMPARE(path.elementCount(), 5);
        QVERIFY(std::isinf(std::max(path.controlPointRect().width(), path.controlPointRect().height())));
        QVERIFY(pdf::PDFPathBoolean::intersect(square, path).isEmpty());
        QVERIFY(pdf::PDFPathBoolean::intersect(path, square).isEmpty());
        QCOMPARE(pdf::PDFPathBoolean::subtract(square, path), square);
        QCOMPARE(pdf::PDFPathBoolean::unite(square, path), square);
        QCOMPARE(pdf::PDFPathBoolean::unite(path, square), square);
        QVERIFY(pdf::PDFPathBoolean::uniteSubpaths(path).isEmpty());
    }

    // Both paths have a size, but the distance between them has none. Both are kept, when nothing has to be computed for it, else the first one.
    const QPainterPath left = wideMatrix.map(createRectangle(QRectF(-1.5, 0, 0.5, 10), Qt::OddEvenFill));
    const QPainterPath right = wideMatrix.map(createRectangle(QRectF(1.0, 0, 0.5, 10), Qt::OddEvenFill));
    const QPainterPath otherRight = wideMatrix.map(createRectangle(QRectF(1.0, 0, 0.5, 10), Qt::WindingFill));
    QVERIFY(left.elementCount() == 5 && right.elementCount() == 5 && otherRight.elementCount() == 5);
    QVERIFY(pdf::PDFPathBoolean::intersect(left, right).isEmpty());
    QCOMPARE(pdf::PDFPathBoolean::subtract(left, right), left);
    QCOMPARE(pdf::PDFPathBoolean::unite(left, right).elementCount(), left.elementCount() + right.elementCount());
    QCOMPARE(pdf::PDFPathBoolean::unite(left, otherRight), left);

    // Both have a size and a common part, but their common box has no size: no result can be computed
    const QPainterPath leftPart = wideMatrix.map(createRectangle(QRectF(-1.5, 0, 1.6, 10), Qt::OddEvenFill));
    const QPainterPath rightPart = wideMatrix.map(createRectangle(QRectF(0, 0, 1.5, 10), Qt::OddEvenFill));
    QVERIFY(std::isfinite(leftPart.controlPointRect().width()) && std::isfinite(rightPart.controlPointRect().width()));
    QVERIFY(pdf::PDFPathBoolean::intersect(leftPart, rightPart).isEmpty());

    // Two points at the same place have no size at all
    const QTransform pointMatrix(0, 0, 0, 0, 5, 5);
    const QPainterPath point = pointMatrix.map(square);
    const QPainterPath otherPoint = pointMatrix.map(createRectangle(QRectF(0, 0, 10, 10), Qt::WindingFill));
    QVERIFY(point.elementCount() == 5 && otherPoint.elementCount() == 5);
    QCOMPARE(pdf::PDFPathBoolean::unite(point, otherPoint), point);
    QVERIFY(pdf::PDFPathBoolean::intersect(point, otherPoint).isEmpty());
}

void PathBooleanTest::testFlattening()
{
    // A curve is replaced by lines with an error of 1 / 8192 of the size of both operands, whatever is their size, their position and the
    // longer side of their box
    for (const double scale : { 1.0e-3, 1.0, 1.0e3 })
    {
        std::array<qsizetype, 2> circleCounts = { };
        for (const QSizeF& size : { QSizeF(10, 10), QSizeF(10, 1), QSizeF(1, 10) })
        {
            const QPointF center(3.0e4 * scale, -2.0e4 * scale);
            const double a = 0.5 * size.width() * scale;
            const double b = 0.5 * size.height() * scale;
            QPainterPath ellipse;
            ellipse.addEllipse(center, a, b);
            const QRectF box = ellipse.boundingRect();
            const QPainterPath square = createRectangle(box.adjusted(-0.1 * a, -0.1 * b, 0.1 * a, 0.1 * b), Qt::OddEvenFill);
            const double extent = 1.1 * 10.0 * scale;
            const std::array<QPainterPath, 2> paths = { pdf::PDFPathBoolean::intersect(ellipse, square), pdf::PDFPathBoolean::uniteSubpaths(ellipse) };
            for (size_t index = 0; index < paths.size(); ++index)
            {
                const QPainterPath& path = paths[index];
                QCOMPARE(getCurveCount(path), 0);
                QCOMPARE(path.fillRule(), Qt::WindingFill);
                const QList<QPolygonF> polygons = path.toSubpathPolygons();
                QCOMPARE(polygons.size(), 1);
                QVERIFY(polygons.front().size() < 300);
                QVERIFY(polygons.front().isClosed());
                // The error depends on the longer side, so a narrow ellipse does not need more lines than the circle
                circleCounts[index] = std::max(circleCounts[index], a == b ? polygons.front().size() : qsizetype(0));
                QVERIFY(polygons.front().size() <= circleCounts[index]);
                for (int i = 0; i + 1 < polygons.front().size(); ++i)
                {
                    // The middles of the lines, in the circle with the radius 1. Four curves approximate a circle with an error of 0.0003.
                    const QPointF middle = 0.5 * (polygons.front()[i] + polygons.front()[i + 1]) - center;
                    const double radius = std::hypot(middle.x() / a, middle.y() / b);
                    QVERIFY(std::abs(radius - 1.0) <= extent / 8192.0 / std::min(a, b) + 0.0003);
                }
            }
        }
    }
}

void PathBooleanTest::testGridOfWorkingSpace()
{
    // Two squares with a common strip of 1e-6 of their size: the grid is finer than a tenth of it
    const QPainterPath first = createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill);
    const QPainterPath second = createRectangle(QRectF(10.0 - 2.0e-5, 0, 10, 10), Qt::OddEvenFill);
    const double area = getArea(pdf::PDFPathBoolean::intersect(first, second));
    QVERIFY2(std::abs(area - 2.0e-4) < 2.0e-5, qPrintable(QString::number(area)));
}

void PathBooleanTest::testUniteSubpaths_data()
{
    QTest::addColumn<bool>("isFirstReversed");
    QTest::addColumn<bool>("isSecondReversed");

    QTest::newRow("both forward") << false << false;
    QTest::newRow("first reversed") << true << false;
    QTest::newRow("second reversed") << false << true;
    QTest::newRow("both reversed") << true << true;
}

void PathBooleanTest::testUniteSubpaths()
{
    // An area covered by two subpaths is covered once, for all the directions and for both fill rules. The second one is once over a half of
    // the first one, once inside of it.
    QFETCH(bool, isFirstReversed);
    QFETCH(bool, isSecondReversed);
    for (const Qt::FillRule fillRule : { Qt::OddEvenFill, Qt::WindingFill })
    {
        for (const QRectF& rect : { QRectF(5, 0, 10, 10), QRectF(2, 2, 5, 5) })
        {
            QPainterPath path;
            path.setFillRule(fillRule);
            const QPainterPath first = createRectangle(QRectF(0, 0, 10, 10), fillRule);
            const QPainterPath second = createRectangle(rect, fillRule);
            path.addPath(isFirstReversed ? first.toReversed() : first);
            path.addPath(isSecondReversed ? second.toReversed() : second);
            // A line has no area
            path.moveTo(20, 20);
            path.lineTo(40, 40);

            const QPainterPath result = pdf::PDFPathBoolean::uniteSubpaths(path);
            QCOMPARE(result.fillRule(), Qt::WindingFill);
            verifyArea(result, rect.left() == 5.0 ? 150.0 : 100.0);
            QCOMPARE(result.toSubpathPolygons().size(), 1);
            QVERIFY(result.contains(QPointF(5.5, 5)));
            QVERIFY(result.contains(QPointF(1, 1)));
            QCOMPARE(result.contains(QPointF(12, 5)), rect.left() == 5.0);
        }
    }
}

void PathBooleanTest::testUniteSubpathsWithoutArea()
{
    QPainterPath line;
    line.moveTo(0, 5);
    line.lineTo(10, 5);
    const QPainterPath point = QTransform(0, 0, 0, 0, 5, 5).map(createRectangle(QRectF(0, 0, 10, 10), Qt::OddEvenFill));
    QCOMPARE(point.elementCount(), 5);
    for (const QPainterPath& path : { QPainterPath(), line, point })
    {
        const QPainterPath result = pdf::PDFPathBoolean::uniteSubpaths(path);
        QVERIFY(result.isEmpty());
        QCOMPARE(result.fillRule(), Qt::WindingFill);
    }
}

QTEST_MAIN(PathBooleanTest)

#include "tst_pathbooleantest.moc"
