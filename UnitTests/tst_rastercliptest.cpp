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

// Tests of the clips of the new transparency renderer (PDFRasterClips): nested clips, the intersection of a clip with a painted shape, text
// as a clip, masks. The expected coverage is the area computed in the tests.

#include <QtTest>

#include "rastercoveragetestdata.h"
#include "rastercoveragetesthelper.h"

#include <array>
#include <numbers>

class RasterClipTest : public QObject
{
    Q_OBJECT

private slots:
    void sharedEdges_data();
    void sharedEdges();
    void nestedClips();
    void nothingVisible();
    void textClip();
    void randomClips_data();
    void randomClips();
    void shapesInClips();
    void limitOfEdges();
    void paintedClippingPath();
    void samePathOverLimit();
    void largeClips();
    void sameBitsForEveryDivision();
    void textOfManyGlyphs();
    void deepNesting();
    void limitOfWork();
    void cutByRectangle_data();
    void cutByRectangle();
    void cutByPage_data();
    void cutByPage();
    void clipsByCells_data();
    void clipsByCells();
    void shapesInCutClips();
    void countedWork();
    void nearClips_data();
    void nearClips();
    void foundOutlines();
    void nestedToDepthTen();

private:
    using Type = PDFRasterClipNode::Type;
    using Element = PDFRasterGeometry::Element;
    using Helper = RasterCoverageTestHelper;
    using Polygon = RasterCoverageTestHelper::Polygon;

    static constexpr QRect PAGE = QRect(0, 0, 20, 20);

    /// Rounding of the coverage (PDFRasterShape). The intersections are exact.
    static constexpr double ROUNDING = RasterCoverageTestHelper::ROUNDING;
    /// Each edge in a pixel is rounded to 2^-24, here are about a hundred of them
    static constexpr double MANY_EDGES_ROUNDING = 1.0 / 131072.0;

    static PDFRasterGeometryPointer createGeometry(const std::vector<Polygon>& polygons, Qt::FillRule fillRule = Qt::WindingFill);
    static PDFRasterClipNode createNode(int parent, const std::vector<Polygon>& polygons, Qt::FillRule fillRule = Qt::WindingFill);
    static Polygon createRectangle(double left, double top, double right, double bottom) { return Helper::createRectangle(left, top, right, bottom); }

    /// Regular polygon
    static Polygon createCircle(const QPointF& center, double radius, int count);

    using Function = std::function<PDFRasterFill(const PDFRasterPlane&, PDFRasterShape::Workspace&)>;
    static std::vector<double> render(const Function& getCoverage, const QRect& area = PAGE);
    static std::vector<double> render(const PDFRasterClips& clips, int clip, const QRect& area = PAGE);
    static std::vector<double> render(const PDFRasterShape& shape, const QRect& area = PAGE);
    static double getValue(const std::vector<double>& values, int x, int y) { return values[size_t(y * PAGE.width() + x)]; }
    static double getDifference(const std::vector<double>& first, const std::vector<double>& second);
};

PDFRasterGeometryPointer RasterClipTest::createGeometry(const std::vector<Polygon>& polygons, Qt::FillRule fillRule)
{
    return std::make_shared<const PDFRasterGeometry>(Helper::createGeometry(polygons, fillRule));
}

PDFRasterClipNode RasterClipTest::createNode(int parent, const std::vector<Polygon>& polygons, Qt::FillRule fillRule)
{
    PDFRasterClipNode node;
    node.type = Type::Path;
    node.parent = parent;
    node.path = createGeometry(polygons, fillRule);
    return node;
}

RasterClipTest::Polygon RasterClipTest::createCircle(const QPointF& center, double radius, int count)
{
    Polygon polygon;
    for (int i = 0; i < count; ++i)
    {
        const double angle = 2.0 * std::numbers::pi * i / count;
        polygon.push_back(center + QPointF(radius * std::cos(angle), radius * std::sin(angle)));
    }
    return polygon;
}

std::vector<double> RasterClipTest::render(const Function& getCoverage, const QRect& area)
{
    PDFRasterShape::Workspace workspace;
    const RasterCoverageImage image = Helper::render(getCoverage, area, workspace);
    return std::vector<double>(image.values.cbegin(), image.values.cend());
}

std::vector<double> RasterClipTest::render(const PDFRasterClips& clips, int clip, const QRect& area)
{
    return render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return clips.getCoverage(clip, plane, workspace); }, area);
}

std::vector<double> RasterClipTest::render(const PDFRasterShape& shape, const QRect& area)
{
    return render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return shape.getCoverage(plane, workspace); }, area);
}

double RasterClipTest::getDifference(const std::vector<double>& first, const std::vector<double>& second)
{
    double result = 0.0;
    for (size_t i = 0; i < first.size(); ++i)
    {
        const double difference = std::abs(first[i] - second[i]);
        result = difference <= result ? result : (std::isnan(difference) ? 1000.0 : difference);
    }
    return first.size() == second.size() ? result : 1000.0;
}

void RasterClipTest::sharedEdges_data()
{
    QTest::addColumn<bool>("isShapeRectangle");
    QTest::addColumn<bool>("isClipRectangle");

    QTest::newRow("rectangle-rectangle") << true << true;
    QTest::newRow("rectangle-polygon") << true << false;
    QTest::newRow("polygon-rectangle") << false << true;
    QTest::newRow("polygon-polygon") << false << false;
}

void RasterClipTest::sharedEdges()
{
    QFETCH(bool, isShapeRectangle);
    QFETCH(bool, isClipRectangle);

    // Both have the left side x = 4.5 and the top y = 3.25, the polygons have one more slanted side on the right
    const Polygon rectangle = createRectangle(4.5, 3.25, 12.0, 15.0);
    const Polygon polygon = { QPointF(4.5, 3.25), QPointF(14.0, 3.25), QPointF(18.0, 15.0), QPointF(4.5, 15.0) };
    const Polygon& shapePolygon = isShapeRectangle ? rectangle : polygon;
    const Polygon& clipPolygon = isClipRectangle ? rectangle : polygon;

    // The clip as a child of the same clip: it is the same area
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { clipPolygon }), createNode(1, { shapePolygon }) }, QTransform(), PAGE);
    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ shapePolygon }), QTransform(), PAGE, false);
    QVERIFY(clips.intersect(&shape, 1));

    for (const std::vector<double>& values : { render(shape), render(clips, 2) })
    {
        QVERIFY(std::abs(getValue(values, 4, 8) - 0.5) < ROUNDING);
        QVERIFY(std::abs(getValue(values, 8, 3) - 0.75) < ROUNDING);
        QVERIFY(std::abs(getValue(values, 4, 3) - 0.375) < ROUNDING);
        QCOMPARE(getValue(values, 8, 8), 1.0);
        QCOMPARE(getValue(values, 3, 8), 0.0);
        // The right side is the rectangle, if any of them is it
        const double expected = isShapeRectangle || isClipRectangle ? 0.0 : 1.0;
        QCOMPARE(getValue(values, 13, 8), expected);
    }
}

void RasterClipTest::nestedClips()
{
    // A diamond in a rectangle in a triangle, each of them cuts a corner: exact areas of the pixels cut by the diagonals
    const Polygon rectangle = createRectangle(2.5, 2.5, 14.5, 14.5);
    const Polygon triangle = { QPointF(0.0, 0.0), QPointF(17.0, 0.0), QPointF(0.0, 17.0) };
    const Polygon diamond = { QPointF(8.0, -4.0), QPointF(20.0, 8.0), QPointF(8.0, 20.0), QPointF(-4.0, 8.0) };
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { rectangle }), createNode(1, { triangle }), createNode(2, { diamond }) }, QTransform(), PAGE);

    const std::vector<double> values = render(clips, 3);
    for (int y = 0; y < PAGE.height(); ++y)
    {
        for (int x = 0; x < PAGE.width(); ++x)
        {
            // Sampled in the test: the functions of the three areas
            int count = 0;
            for (int i = 0; i < 64 * 64; ++i)
            {
                const double px = x + (i % 64 + 0.5) / 64.0;
                const double py = y + (i / 64 + 0.5) / 64.0;
                const bool isInside = px > 2.5 && px < 14.5 && py > 2.5 && py < 14.5 && px + py < 17.0 && std::abs(px - 8.0) + std::abs(py - 8.0) < 12.0;
                count += isInside ? 1 : 0;
            }
            QVERIFY(std::abs(getValue(values, x, y) - count / 4096.0) < 1.0 / 64.0 + ROUNDING);
        }
    }
    QCOMPARE(clips.getBounds(0), PAGE);
    QCOMPARE(clips.getBounds(1), QRect(2, 2, 13, 13));
}

void RasterClipTest::nothingVisible()
{
    PDFRasterClipNode everything;
    everything.type = Type::Everything;
    PDFRasterClipNode withoutPath;
    withoutPath.type = Type::Path;
    PDFRasterClipNode emptyText;
    emptyText.type = Type::Text;
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { createRectangle(1.0, 1.0, 5.0, 5.0) }), createNode(1, { createRectangle(6.0, 1.0, 9.0, 5.0) }),
                                 createNode(2, { createRectangle(0.0, 0.0, 20.0, 20.0) }), everything, withoutPath, emptyText,
                                 createNode(0, { createRectangle(3.0, 3.0, 3.0, 9.0) }), createNode(0, { createRectangle(1.0, 1.0, std::numeric_limits<double>::infinity(), 9.0) }) }, QTransform(), PAGE);
    for (const int clip : { 2, 3, 4, 5, 6, 7, 8, 9, -1 })
    {
        QVERIFY(clips.getBounds(clip).isEmpty());
        QCOMPARE(render(clips, clip), std::vector<double>(400, 0.0));
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(0.0, 0.0, 20.0, 20.0) }), QTransform(), PAGE, false);
        QVERIFY(clips.intersect(&shape, clip));
        QVERIFY(shape.isEmpty());
    }

    // The root clips nothing
    QCOMPARE(render(clips, 0), std::vector<double>(400, 1.0));
    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(0.5, 0.0, 20.0, 20.0) }), QTransform(), PAGE, false);
    QVERIFY(clips.intersect(&shape, 0));
    QCOMPARE(getValue(render(shape), 0, 5), 0.5);
}

void RasterClipTest::textClip()
{
    // Two glyphs, squares of the size 1, one of them is moved by a half of a pixel. In the pixel [5, 5] both cover a half:
    // 1 - 0.5 * 0.5 = 0.75.
    const PDFRasterGeometryPointer outline = createGeometry({ createRectangle(0.0, 0.0, 1.0, 1.0) });
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.parent = 1;
    text.matrix = QTransform::fromScale(4.0, 4.0);
    text.glyphs = { PDFRasterGlyph{ outline, QTransform::fromTranslate(0.375, 1.0) }, PDFRasterGlyph{ outline, QTransform::fromTranslate(1.375, 1.0) }, PDFRasterGlyph{ outline, QTransform::fromTranslate(3.0, 3.0) } };
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { createRectangle(0.0, 4.5, 20.0, 20.0) }), text }, QTransform(), PAGE);

    const std::vector<double> values = render(clips, 2);
    QVERIFY(std::abs(getValue(values, 1, 6) - 0.5) < ROUNDING);
    QCOMPARE(getValue(values, 3, 6), 1.0);
    QVERIFY(std::abs(getValue(values, 5, 6) - 0.75) < ROUNDING);
    QCOMPARE(getValue(values, 7, 6), 1.0);
    QVERIFY(std::abs(getValue(values, 7, 4) - 0.5) < ROUNDING);     // By the rectangle
    QCOMPARE(getValue(values, 11, 6), 0.0);
    QCOMPARE(getValue(values, 13, 13), 1.0);
    QCOMPARE(getValue(values, 13, 6), 0.0);

    // A shape is not intersected with a text
    PDFRasterShape shape = PDFRasterShape::createFill(*outline, QTransform::fromScale(20.0, 20.0), PAGE, false);
    QVERIFY(!clips.intersect(&shape, 2));
    QCOMPARE(render(shape), std::vector<double>(400, 1.0));
}

void RasterClipTest::randomClips_data()
{
    QTest::addColumn<double>("scale");
    QTest::addColumn<double>("grid");

    QTest::newRow("common") << 1.0 << 0.0;
    // Vertices on edges and common edges
    QTest::newRow("grid of quarters") << 1.0 << 0.25;
    // A clip drawn at a high magnification: the page is a small part of it, the shapes are cut by the page first
    QTest::newRow("magnified 1000 times") << 1000.0 << 0.0;
    QTest::newRow("magnified 100000 times") << 100000.0 << 0.0;
}

void RasterClipTest::randomClips()
{
    QFETCH(double, scale);
    QFETCH(double, grid);

    std::mt19937 generator(21);
    double largestError = 0.0;
    for (int i = 0; i < 60; ++i)
    {
        // Three nested clips with both fill rules, everything is magnified around a point near to the sides
        const QTransform matrix(scale, 0.0, 0.0, scale, 10.0 - 10.0 * scale, 10.0 - 10.0 * scale);
        std::vector<Helper::Area> areas;
        std::vector<PDFRasterClipNode> nodes(1);
        for (int j = 0; j < 3; ++j)
        {
            Helper::Area area;
            area.polygons = Helper::createRandomPolygons(generator, 1 + j % 2, 5, 20.0, grid);
            area.fillRule = (i + j) % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
            if (scale > 1.0)
            {
                // A vertex near to the page
                area.polygons[0][0] = QPointF(10.0, 10.0) + (area.polygons[0][0] - QPointF(10.0, 10.0)) / scale;
            }
            nodes.push_back(createNode(j, area.polygons, area.fillRule));
            for (Polygon& polygon : area.polygons)
            {
                for (QPointF& point : polygon)
                {
                    point = matrix.map(point);
                }
            }
            areas.push_back(area);
        }

        const PDFRasterClips clips(nodes, matrix, PAGE);
        for (int j = 1; j <= 3; ++j)
        {
            const std::vector<double> expected = Helper::getExactCoverage(std::vector<Helper::Area>(areas.cbegin(), areas.cbegin() + j), PAGE);
            const double error = getDifference(render(clips, j), expected);
            QVERIFY2(error < ROUNDING, qPrintable(QString("%1 %2 %3").arg(i).arg(j).arg(error)));
            largestError = std::max(largestError, error);
        }
    }
    qInfo() << "Largest error" << largestError;
}

void RasterClipTest::shapesInClips()
{
    // Painted shapes with a clip of another kind: inside of it, outside, crossed; the clip is a rectangle, a polygon, or both
    std::mt19937 generator(22);
    std::uniform_real_distribution<double> position(0.0, 20.0);
    const Polygon rectangle = createRectangle(3.25, 2.5, 17.75, 16.0);
    // A ring: a shape in its hole is outside
    const Helper::Area ring{ { createCircle(QPointF(10.0, 10.0), 9.5, 12), createCircle(QPointF(10.0, 10.0), 5.0, 9) }, Qt::OddEvenFill };
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { rectangle }), createNode(0, ring.polygons, ring.fillRule), createNode(1, ring.polygons, ring.fillRule), createNode(2, { rectangle }) }, QTransform(), PAGE);
    const std::vector<std::vector<Helper::Area>> clipAreas = { { }, { Helper::Area{ { rectangle } } }, { ring }, { Helper::Area{ { rectangle } }, ring }, { Helper::Area{ { rectangle } }, ring } };

    for (int i = 0; i < 300; ++i)
    {
        Polygon polygon;
        const QPointF center(position(generator), position(generator));
        const double size = i % 3 == 0 ? 1.5 : 10.0;
        if (i % 4 == 0)
        {
            polygon = createRectangle(center.x() - 0.5 * size, center.y() - 0.3 * size, center.x() + 0.5 * size, center.y() + 0.3 * size);
        }
        else
        {
            for (int j = 0; j < 4; ++j)
            {
                polygon.push_back(center + QPointF(position(generator) - 10.0, position(generator) - 10.0) * (0.1 * size));
            }
        }

        for (int clip = 1; clip < 5; ++clip)
        {
            // Also as a glyph, whose outline has a position
            Polygon movedPolygon = polygon;
            const QPointF offset = i % 2 == 0 ? QPointF(3.7, -1.2) : QPointF(0.0, 7.1);
            for (QPointF& point : movedPolygon)
            {
                point -= offset;
            }
            PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ movedPolygon }), QTransform::fromTranslate(offset.x(), offset.y()), PAGE, i % 5 == 0);
            QVERIFY(clips.intersect(&shape, clip));
            std::vector<Helper::Area> areas = clipAreas[size_t(clip)];
            areas.push_back(Helper::Area{ { polygon } });
            const double error = getDifference(render(shape), Helper::getExactCoverage(areas, PAGE));
            QVERIFY2(error < ROUNDING, qPrintable(QString("%1 %2 %3").arg(i).arg(clip).arg(error)));
        }
    }
}

void RasterClipTest::limitOfEdges()
{
    // Two circles, whose outlines are in the same pixel only near to their two crossings
    const QRect page(0, 0, 200, 200);
    constexpr int LIMIT = int(PDFRasterClips::MAXIMUM_INTERSECTED_EDGES);
    std::array<std::vector<double>, 2> results;
    for (const int side : { 0, 1 })
    {
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { createCircle(QPointF(80.0, 90.0), 60.0, LIMIT / 2) }) }, QTransform(), page);
        const PDFRasterGeometryPointer circle = createGeometry({ createCircle(QPointF(120.0, 100.0), 60.0, LIMIT / 2 + side) });
        PDFRasterShape shape = PDFRasterShape::createFill(*circle, QTransform(), page, false);
        const std::vector<double> shapeValues = render(shape, page);
        const std::vector<double> clipValues = render(clips, 1, page);

        // One edge over the limit: the masks have to be multiplied, as the nested clips are
        QCOMPARE(clips.intersect(&shape, 1), side == 0);
        results[size_t(side)] = render(shape, page);
        if (side == 1)
        {
            QCOMPARE(results[1], shapeValues);
            PDFRasterClipNode second = createNode(1, { });
            second.path = circle;
            const PDFRasterClips nestedClips({ PDFRasterClipNode(), createNode(0, { createCircle(QPointF(80.0, 90.0), 60.0, LIMIT / 2) }), second }, QTransform(), page);
            const std::vector<double> nestedValues = render(nestedClips, 2, page);
            PDFRasterShape square = PDFRasterShape::createFill(*createGeometry({ createRectangle(0.0, 0.0, 200.0, 200.0) }), QTransform(), page, false);
            QVERIFY(!nestedClips.intersect(&square, 2));

            size_t crossedCount = 0;
            for (size_t i = 0; i < clipValues.size(); ++i)
            {
                QVERIFY(std::abs(nestedValues[i] - shapeValues[i] * clipValues[i]) < 1e-6);
                const bool isCrossedByBoth = clipValues[i] > 0.0 && clipValues[i] < 1.0 && shapeValues[i] > 0.0 && shapeValues[i] < 1.0;
                crossedCount += isCrossedByBoth ? 1 : 0;
                // The circles with one edge more or less differ by their flattening: the height of a segment of the circle
                const double flattening = 60.0 * (1.0 - std::cos(std::numbers::pi / (LIMIT / 2)));
                QVERIFY(isCrossedByBoth || std::abs(nestedValues[i] - results[0][i]) < 3.0 * flattening);
            }
            QVERIFY(crossedCount > 0 && crossedCount < 20);
        }
    }
}

void RasterClipTest::paintedClippingPath()
{
    // The operators W and f with the same path, over the limit of edges, and an outline normalized by cells: the coverage is not squared
    const QRect page(0, 0, 200, 200);
    for (const int count : { 1500, 9000 })
    {
        const PDFRasterGeometryPointer circle = createGeometry({ createCircle(QPointF(100.0, 100.0), 80.3, count) });
        PDFRasterClipNode node = createNode(0, { });
        node.path = circle;
        const PDFRasterClips clips({ PDFRasterClipNode(), node }, QTransform(), page);
        PDFRasterShape shape = PDFRasterShape::createFill(*circle, QTransform(), page, true);
        QCOMPARE(shape.isNormalized(), count == 1500);
        const std::vector<double> expected = render(shape, page);
        QVERIFY(clips.intersect(&shape, 1));
        QCOMPARE(render(shape, page), expected);
        QCOMPARE(render(clips, 1, page), expected);

        // The same path with the other fill rule is the same area too
        shape = PDFRasterShape::createFill(Helper::createGeometry({ createCircle(QPointF(100.0, 100.0), 80.3, count) }, Qt::OddEvenFill), QTransform(), page, true);
        QVERIFY(clips.intersect(&shape, 1));
        const double error = getDifference(render(shape, page), expected);
        QVERIFY2(error < MANY_EDGES_ROUNDING, qPrintable(QString::number(error)));
    }
}

void RasterClipTest::samePathOverLimit()
{
    // The operators W and f with the same path over the limit of the intersected edges: it is known without an intersection, that it is the same area.
    // With another rule, at another place, or cut on one side, it is not known.
    const QRect page(0, 0, 200, 200);
    const Polygon circle = createCircle(QPointF(100.0, 100.0), 80.3, 20000);
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { circle }), createNode(1, { createRectangle(10.5, 60.5, 120.0, 130.0) }) }, QTransform(), page);
    const PDFRasterGeometryPointer geometry = createGeometry({ circle });
    const PDFRasterGeometryPointer otherGeometry = createGeometry({ circle }, Qt::OddEvenFill);

    PDFRasterShape shape = PDFRasterShape::createFill(*geometry, QTransform(), page, true);
    const std::vector<double> expected = render(shape, page);
    QVERIFY(clips.intersect(&shape, 1));
    QCOMPARE(render(shape, page), expected);
    // One clip is cut, the shape is not, and the other way round
    QVERIFY(!clips.intersect(&shape, 2));
    PDFRasterShape rectangle = PDFRasterShape::createFill(*createGeometry({ createRectangle(10.5, 60.5, 120.0, 130.0) }), QTransform(), page, true);
    QVERIFY(clips.intersect(&rectangle, 1));
    QVERIFY(!clips.intersect(&rectangle, 1));

    shape = PDFRasterShape::createFill(*otherGeometry, QTransform(), page, true);
    QVERIFY(!clips.intersect(&shape, 1));

    // A glyph has the edges of its outline and a position: the same edges are not the same area then
    const Polygon small = createCircle(QPointF(100.0, 100.0), 20.0, 50);
    const PDFRasterClips smallClips({ PDFRasterClipNode(), createNode(0, { small }) }, QTransform(), page);
    for (const QPointF& offset : { QPointF(5.0, 0.0), QPointF(0.0, 5.0) })
    {
        Polygon moved = small;
        for (QPointF& point : moved)
        {
            point += offset;
        }
        shape = PDFRasterShape::createFill(*createGeometry({ small }), QTransform::fromTranslate(offset.x(), offset.y()), page, false);
        QVERIFY(smallClips.intersect(&shape, 1));
        QVERIFY(getDifference(render(shape, page), Helper::getExactCoverage({ Helper::Area{ { small } }, Helper::Area{ { moved } } }, page)) < ROUNDING);
    }
}

void RasterClipTest::largeClips()
{
    // A clip with thousands of edges is cut by a rectangle and it cuts a rectangle, with common edges at x = 40.5. The upper side of the clip is
    // divided to 6000 parts.
    const QRect page(0, 0, 300, 200);
    Polygon polygon;
    for (int i = 0; i < 6000; ++i)
    {
        polygon.emplace_back(40.5 + 200.0 * i / 6000.0, 20.0 + 30.0 * i / 6000.0);
    }
    polygon.insert(polygon.end(), { QPointF(240.5, 50.0), QPointF(240.5, 150.0), QPointF(40.5, 180.0) });
    const Polygon outline = { QPointF(40.5, 20.0), QPointF(240.5, 50.0), QPointF(240.5, 150.0), QPointF(40.5, 180.0) };
    const Polygon rectangle = createRectangle(40.5, 10.0, 200.25, 100.75);
    const Polygon secondRectangle = createRectangle(30.0, 30.5, 180.5, 190.0);

    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { polygon }), createNode(1, { rectangle }), createNode(2, { secondRectangle }), createNode(0, { rectangle }), createNode(4, { polygon }) }, QTransform(), page);
    const std::vector<double> expected = Helper::getExactCoverage({ Helper::Area{ { outline } }, Helper::Area{ { rectangle } } }, page);
    QVERIFY(getDifference(render(clips, 1, page), Helper::getExactCoverage({ Helper::Area{ { outline } } }, page)) < MANY_EDGES_ROUNDING);
    QVERIFY(getDifference(render(clips, 2, page), expected) < MANY_EDGES_ROUNDING);
    QVERIFY(getDifference(render(clips, 5, page), expected) < MANY_EDGES_ROUNDING);
    const std::vector<double> expectedNested = Helper::getExactCoverage({ Helper::Area{ { outline } }, Helper::Area{ { rectangle } }, Helper::Area{ { secondRectangle } } }, page);
    QVERIFY(getDifference(render(clips, 3, page), expectedNested) < MANY_EDGES_ROUNDING);

    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ rectangle }), QTransform(), page, true);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(getDifference(render(shape, page), expected) < MANY_EDGES_ROUNDING);

    // A rectangle, which does not touch it
    shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(250.0, 0.0, 290.0, 90.0) }), QTransform(), page, true);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(shape.isEmpty());

    // They have a common pixel, but no common area
    shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(240.7, 0.0, 290.0, 90.0) }), QTransform(), page, true);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(shape.isEmpty());

    // The same large outline as in the clip, also when one of both is cut
    for (const int clip : { 2, 4, 5 })
    {
        shape = PDFRasterShape::createFill(*createGeometry({ polygon }), QTransform(), page, true);
        QVERIFY(clips.intersect(&shape, clip));
        double error = getDifference(render(shape, page), expected);
        QVERIFY2(error < MANY_EDGES_ROUNDING, qPrintable(QString("%1 %2").arg(clip).arg(error)));
        QVERIFY(clips.intersect(&shape, 1));
        error = getDifference(render(shape, page), expected);
        QVERIFY2(error < MANY_EDGES_ROUNDING, qPrintable(QString("%1 %2").arg(clip).arg(error)));
    }

    // Another shape crosses the large outline
    const Polygon triangle = { QPointF(0.0, 0.0), QPointF(300.0, 0.0), QPointF(0.0, 200.0) };
    shape = PDFRasterShape::createFill(*createGeometry({ triangle }), QTransform(), page, true);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(getDifference(render(shape, page), Helper::getExactCoverage({ Helper::Area{ { outline } }, Helper::Area{ { triangle } } }, page)) < MANY_EDGES_ROUNDING);
}

void RasterClipTest::sameBitsForEveryDivision()
{
    std::mt19937 generator(23);
    const QRect page(0, 0, 180, 150);
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.parent = 3;
    const PDFRasterGeometryPointer glyph = createGeometry({ createCircle(QPointF(0.0, 0.0), 1.0, 30) });
    for (int i = 0; i < 60; ++i)
    {
        text.glyphs.push_back(PDFRasterGlyph{ glyph, QTransform(12.0, 0.0, 0.0, 12.0, 3.3 * i, 10.0 + 2.1 * i) });
    }
    // Shapes, a mask of a shape over the limit of edges, a cut large outline and a text
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { createCircle(QPointF(90.0, 70.0), 80.0, 90) }), createNode(1, { createCircle(QPointF(100.0, 80.0), 75.0, 700) }),
                                 createNode(2, Helper::createRandomPolygons(generator, 1, 8, 150.0, 0.0)), text, createNode(0, { createCircle(QPointF(90.0, 70.0), 80.0, 6000) }),
                                 createNode(5, { createRectangle(30.3, 20.0, 150.0, 170.0) }) }, QTransform(), page);
    for (int clip = 0; clip < 7; ++clip)
    {
        for (int i = 0; i < 5; ++i)
        {
            QVERIFY(Helper::isIndependentOfDivision([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return clips.getCoverage(clip, plane, workspace); }, page, generator));
        }
    }
}

void RasterClipTest::textOfManyGlyphs()
{
    // Rows of squares 0.5 x 0.5, each covers a quarter of its pixel; the last glyph is as large as the page in the second clip
    const PDFRasterGeometryPointer square = createGeometry({ createRectangle(0.0, 0.0, 0.5, 0.5) });
    PDFRasterClipNode text;
    text.type = Type::Text;
    for (int i = 0; i < 400; ++i)
    {
        text.glyphs.push_back(PDFRasterGlyph{ square, QTransform::fromTranslate(i % 20 + 0.25, i / 20 + 0.25) });
    }
    text.glyphs.push_back(PDFRasterGlyph());
    PDFRasterClipNode fullText = text;
    fullText.glyphs.push_back(PDFRasterGlyph{ square, QTransform::fromScale(100.0, 100.0) });
    PDFRasterClipNode partlyFullText = text;
    partlyFullText.glyphs.push_back(PDFRasterGlyph{ square, QTransform(32.0, 0.0, 0.0, 100.0, 0.0, 0.0) });
    PDFRasterClipNode nestedText = text;
    nestedText.parent = 1;

    const PDFRasterClips clips({ PDFRasterClipNode(), text, fullText, partlyFullText, nestedText }, QTransform(), PAGE);
    QVERIFY(getDifference(render(clips, 1), std::vector<double>(400, 0.25)) < ROUNDING);
    QVERIFY(getDifference(render(clips, 2), std::vector<double>(400, 1.0)) == 0.0);
    QCOMPARE(getValue(render(clips, 3), 5, 5), 1.0);
    QVERIFY(std::abs(getValue(render(clips, 3), 17, 5) - 0.25) < ROUNDING);
    // Two texts are multiplied
    QVERIFY(getDifference(render(clips, 4), std::vector<double>(400, 0.0625)) < ROUNDING);
    // A part without a glyph
    const PDFRasterClips oneGlyph({ PDFRasterClipNode(), [&]() { PDFRasterClipNode node; node.type = Type::Text; node.glyphs = { text.glyphs[0], text.glyphs[399] }; return node; }() }, QTransform(), PAGE);
    QCOMPARE(render(oneGlyph, 1, QRect(8, 8, 4, 4)), std::vector<double>(16, 0.0));
}

void RasterClipTest::deepNesting()
{
    // Thousands of nested clips and an invalid parent
    std::vector<PDFRasterClipNode> nodes(1);
    const PDFRasterGeometryPointer circle = createGeometry({ createCircle(QPointF(10.0, 10.0), 9.0, 600) });
    for (int i = 0; i < 20000; ++i)
    {
        PDFRasterClipNode node = createNode(i, { });
        node.path = createGeometry({ createCircle(QPointF(10.0, 10.0), 9.0 + 0.0001 * (i % 100), 600) });
        if (i > 200)
        {
            node.path = i % 2 == 0 ? circle : nodes[2].path;
        }
        nodes.push_back(node);
    }
    PDFRasterClipNode invalidParent = createNode(30000, { createRectangle(0.0, 0.0, 20.0, 20.0) });
    nodes.push_back(invalidParent);
    invalidParent.parent = -5;
    nodes.push_back(invalidParent);

    const PDFRasterClips clips(nodes, QTransform(), PAGE);
    const std::vector<double> values = render(clips, 20000);
    QCOMPARE(getValue(values, 10, 10), 1.0);
    QCOMPARE(getValue(values, 0, 0), 0.0);
    QVERIFY(clips.getBounds(20001).isEmpty());
    QVERIFY(clips.getBounds(20002).isEmpty());
}

void RasterClipTest::limitOfWork()
{
    // Two crossed combs with 60 teeth have 3600 common squares. Thousands of objects under such a clip would take minutes.
    const QRect page(0, 0, 400, 400);
    auto createComb = [](bool isTurned, double offset)
    {
        Polygon polygon;
        for (int i = 0; i < 60; ++i)
        {
            const double x = 10.0 + offset + 6.0 * i;
            polygon.insert(polygon.end(), { QPointF(x, 5.0), QPointF(x, 390.0), QPointF(x + 3.0, 390.0), QPointF(x + 3.0, 5.0) });
        }
        for (QPointF& point : polygon)
        {
            point = isTurned ? QPointF(point.y(), point.x()) : point;
        }
        return polygon;
    };
    const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { createComb(false, 0.0) }) };

    std::array<int, 2> intersectedCounts = { 0, 0 };
    std::array<std::vector<double>, 2> lastValues;
    QElapsedTimer timer;
    timer.start();
    for (const int run : { 0, 1 })
    {
        const PDFRasterClips clips(nodes, QTransform(), page);
        bool isLimitReached = false;
        for (int i = 0; i < 3000; ++i)
        {
            // Rectangles between them need the work too
            const Polygon polygon = i % 4 == 0 ? createRectangle(3.0 + 0.001 * i, 7.0, 380.0, 370.0) : createComb(true, 0.001 * i);
            PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ polygon }), QTransform(), page, true);
            const PDFRasterShape paintedShape = shape;
            const bool isIntersected = clips.intersect(&shape, 1);
            QVERIFY(!isLimitReached || !isIntersected);
            isLimitReached = isLimitReached || !isIntersected;
            intersectedCounts[size_t(run)] += isIntersected ? 1 : 0;
            if (i == 0 || i == 1)
            {
                QVERIFY(isIntersected);
            }
            if (!isIntersected)
            {
                // The shape is as it was, for the multiplication
                QCOMPARE(shape.getBounds(), paintedShape.getBounds());
                QCOMPARE(shape.getEdgeCount(), paintedShape.getEdgeCount());
            }
            lastValues[size_t(run)] = i == 2999 ? render(shape, QRect(10, 10, 60, 60)) : std::vector<double>();
        }
        QVERIFY(isLimitReached);

        // A rectangular clip and a shape out of the clip need no work
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(395.0, 5.0, 399.0, 50.0) }), QTransform(), page, true);
        QVERIFY(clips.intersect(&shape, 1));
        QVERIFY(shape.isEmpty());
    }
    // The limit is not a time, so it is always at the same object
    QCOMPARE(intersectedCounts[0], intersectedCounts[1]);
    QCOMPARE(lastValues[0], lastValues[1]);
    // The crossings of one pair are 3600 squares with 4 points and 5 units
    QVERIFY(intersectedCounts[0] < PDFRasterClips::MAXIMUM_WORK / (3600 * 4 * 5) * 2);
    qInfo() << "Intersected" << intersectedCounts[0] << "time of one run" << timer.elapsed() / 2 << "ms";
}

void RasterClipTest::cutByRectangle_data()
{
    QTest::addColumn<QRectF>("rectangle");
    QTest::addColumn<bool>("isByCells");

    // Fractional sides, sides between pixels, and sides on the boundary of the cells at x = 128 and y = 64
    for (const bool isByCells : { false, true })
    {
        const char* text = isByCells ? "cells" : "outline";
        QTest::addRow("fractions, %s", text) << QRectF(QPointF(122.25, 58.375), QPointF(133.625, 69.8125)) << isByCells;
        QTest::addRow("pixels, %s", text) << QRectF(QPointF(123.0, 59.0), QPointF(134.0, 70.0)) << isByCells;
        QTest::addRow("left and top at the cell, %s", text) << QRectF(QPointF(128.0, 64.0), QPointF(135.5, 70.5)) << isByCells;
        QTest::addRow("right and bottom at the cell, %s", text) << QRectF(QPointF(120.5, 57.5), QPointF(128.0, 64.0)) << isByCells;
        QTest::addRow("in one pixel, %s", text) << QRectF(QPointF(127.25, 63.25), QPointF(127.75, 63.5)) << isByCells;
    }
}

void RasterClipTest::cutByRectangle()
{
    QFETCH(QRectF, rectangle);
    QFETCH(bool, isByCells);

    // The points are on the sides of the rectangle, some ulp from them, inside and on all the sides outside, so edges go through the corners, along the
    // sides, behind them, touch them, and cross any two of them. The result is used further as an operand, where its missing side would open it.
    std::mt19937 generator(Helper::getSeed(41));
    const QRect page(0, 0, 700, 420);
    const QRect tested(114, 50, 28, 28);
    auto createValue = [&generator](double first, double last)
    {
        std::uniform_real_distribution<double> distribution(-6.0, 6.0);
        const double side = generator() % 2 == 0 ? first : last;
        switch (generator() % 6)
        {
            case 0:
            case 1:
                return side;
            case 2:
                return Helper::moveByUlps(side, 3, generator);
            case 3:
                return first + (last - first) * 0.125 * double(generator() % 9);
            case 4:
                return side + distribution(generator);
            default:
                return side + (side == first ? -1.0 : 1.0) * double(1 + generator() % 3) * (generator() % 6 == 0 ? 40.0 : 1.0);
        }
    };
    const Polygon rectanglePolygon = createRectangle(rectangle.left(), rectangle.top(), rectangle.right(), rectangle.bottom());
    // A triangle crossing the sides, for the use of the result. It has a side behind the right side.
    const Polygon triangle = { QPointF(120.0, 52.0), QPointF(139.5, 60.0), QPointF(125.0, 76.0) };

    // Far from the tested pixels, more crossings than the limit of an outline: a painted shape with it is not normalized and has no index
    std::uniform_real_distribution<double> scribblePosition(0.0, 60.0);
    Polygon scribble;
    for (int i = 0; i < 420; ++i)
    {
        scribble.emplace_back(300.0 + 2.0 * scribblePosition(generator), 200.0 + scribblePosition(generator));
    }

    const int count = Helper::getRunCount(isByCells ? 600 : 3000);
    std::array<int, 2> visibleCounts = { 0, 0 };
    for (int i = 0; i < count; ++i)
    {
        Helper::Area area;
        area.fillRule = i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
        area.polygons.resize(1 + generator() % 2);
        for (Polygon& polygon : area.polygons)
        {
            const size_t pointCount = 3 + generator() % 3;
            while (polygon.size() < pointCount)
            {
                polygon.emplace_back(createValue(rectangle.left(), rectangle.right()), createValue(rectangle.top(), rectangle.bottom()));
            }
        }
        const std::vector<Polygon> polygons = isByCells ? Helper::addSquares(area.polygons, QPointF(300.0, 200.0)) : area.polygons;

        // The outline in the rectangle, the rectangle in the outline, and both with the triangle: after the cut, and before it
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, polygons, area.fillRule), createNode(1, { rectanglePolygon }), createNode(0, { rectanglePolygon }), createNode(3, polygons, area.fillRule),
                                     createNode(2, { triangle }), createNode(0, { triangle }), createNode(6, polygons, area.fillRule), createNode(7, { rectanglePolygon }) }, QTransform(), page);
        const std::vector<double> expected = Helper::getExactCoverage({ area, Helper::Area{ { rectanglePolygon } } }, tested);
        const std::vector<double> expectedTriangle = Helper::getExactCoverage({ area, Helper::Area{ { rectanglePolygon } }, Helper::Area{ { triangle } } }, tested);
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ rectanglePolygon }), QTransform(), page, false);
        QVERIFY(clips.intersect(&shape, 1));
        PDFRasterShape triangleShape = PDFRasterShape::createFill(*createGeometry({ triangle }), QTransform(), page, false);
        QVERIFY(clips.intersect(&triangleShape, 2));
        const std::array<double, 6> errors = { getDifference(render(clips, 2, tested), expected), getDifference(render(clips, 4, tested), expected), getDifference(render(shape, tested), expected),
                                               getDifference(render(clips, 5, tested), expectedTriangle), getDifference(render(clips, 8, tested), expectedTriangle), getDifference(render(triangleShape, tested), expectedTriangle) };
        for (size_t j = 0; j < errors.size(); ++j)
        {
            const bool isRight = errors[j] < ROUNDING;
            QVERIFY2(isRight, isRight ? "" : qPrintable(QString("%1 %2: %3, rule %4: %5").arg(i).arg(j).arg(errors[j]).arg(int(area.fillRule)).arg(Helper::getText(area.polygons))));
        }
        if (isByCells)
        {
            // The same without an index, cut by the rectangle and then intersected with the triangle
            std::vector<Polygon> crowdedPolygons = area.polygons;
            crowdedPolygons.push_back(scribble);
            PDFRasterShape crowdedShape = PDFRasterShape::createFill(*createGeometry(crowdedPolygons, area.fillRule), QTransform(), page, false);
            QVERIFY(!crowdedShape.isNormalized());
            QVERIFY(clips.intersect(&crowdedShape, 3));
            double error = getDifference(render(crowdedShape, tested), expected);
            QVERIFY(clips.intersect(&crowdedShape, 6));
            error = std::max(error, getDifference(render(crowdedShape, tested), expectedTriangle));
            const bool isRight = error < ROUNDING;
            QVERIFY2(isRight, isRight ? "" : qPrintable(QString("%1 without an index: %2, rule %3: %4").arg(i).arg(error).arg(int(area.fillRule)).arg(Helper::getText(area.polygons))));
        }
        visibleCounts[0] += std::any_of(expected.cbegin(), expected.cend(), [](double value) { return value > 0.0; }) ? 1 : 0;
        visibleCounts[1] += std::any_of(expectedTriangle.cbegin(), expectedTriangle.cend(), [](double value) { return value > 0.0; }) ? 1 : 0;
    }
    QVERIFY(visibleCounts[0] > count / 2);
    QVERIFY(visibleCounts[1] > count / 4);
}

void RasterClipTest::cutByPage_data()
{
    QTest::addColumn<QPoint>("corner");

    // The smallest numbers are around zero, the sides at other places have neighbors at the distance of an ulp
    QTest::newRow("left and top at zero") << QPoint(0, 0);
    QTest::newRow("right and bottom at zero") << QPoint(-20, -20);
    QTest::newRow("far") << QPoint(100, 40);
}

void RasterClipTest::cutByPage()
{
    QFETCH(QPoint, corner);

    // An outline, which goes far out of the page, is cut by it first. Points on the sides, next to them (the difference of two such numbers can be the
    // smallest number, whose half is zero), and far out of the page up to 1e100
    std::mt19937 generator(Helper::getSeed(45));
    const QRect page(corner, QSize(20, 20));
    constexpr double SMALLEST = std::numeric_limits<double>::denorm_min();
    auto createValue = [&generator](int first)
    {
        const double side = first + (generator() % 2 == 0 ? 0.0 : 20.0);
        const double sign = generator() % 2 == 0 ? -1.0 : 1.0;
        switch (generator() % 8)
        {
            case 0:
                return side;
            case 1:
                return side + sign * SMALLEST * double(1 + generator() % 4);
            case 2:
                return Helper::moveByUlps(side, 4, generator);
            case 3:
                return side + sign * std::ldexp(1.0, -int(generator() % 1074));
            case 4:
                return side + sign * 300.0;
            case 5:
                return sign * (generator() % 4 == 0 ? 1e100 : 1e5);
            default:
                return first + 20.0 * double(generator() % 1000) / 999.0;
        }
    };
    const int count = Helper::getRunCount(4000);
    int visibleCount = 0;
    for (int i = 0; i < count; ++i)
    {
        Helper::Area area;
        area.fillRule = i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
        // The first point is far, so the outline is always cut
        Polygon polygon = { QPointF(createValue(corner.x()), corner.y() + (generator() % 2 == 0 ? -1000.0 : 1000.0)) };
        for (unsigned j = 0; j < 2 + generator() % 6; ++j)
        {
            polygon.emplace_back(createValue(corner.x()), createValue(corner.y()));
        }
        area.polygons.push_back(polygon);

        const std::vector<double> expected = Helper::getExactCoverage({ area }, page);
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, area.polygons, area.fillRule) }, QTransform(), page);
        const double error = getDifference(render(clips, 1, page), expected);
        const bool isRight = error < ROUNDING;
        QVERIFY2(isRight, isRight ? "" : qPrintable(QString("%1: %2, rule %3: %4").arg(i).arg(error).arg(int(area.fillRule)).arg(Helper::getText(area.polygons))));
        visibleCount += std::any_of(expected.cbegin(), expected.cend(), [](double value) { return value > 0.0; }) ? 1 : 0;
    }
    QVERIFY(visibleCount > count / 2);
}

void RasterClipTest::clipsByCells_data()
{
    QTest::addColumn<bool>("isFirstLarge");
    QTest::addColumn<bool>("isSecondLarge");

    QTest::newRow("shape by cells") << true << false;
    QTest::newRow("clip by cells") << false << true;
    QTest::newRow("both by cells") << true << true;
}

void RasterClipTest::clipsByCells()
{
    QFETCH(bool, isFirstLarge);
    QFETCH(bool, isSecondLarge);

    // Outlines, which are not normalized, are operands with their own fill rules, cut by a rectangle or not
    std::mt19937 generator(Helper::getSeed(42));
    const QRect page(0, 0, 700, 420);
    const QPointF corner(128.0, 64.0);
    const QRect tested(114, 50, 30, 30);
    const Polygon rectangle = createRectangle(121.5, 57.25, 134.75, 71.0);
    const int count = Helper::getRunCount(500);
    for (int i = 0; i < count; ++i)
    {
        const Helper::Area first{ Helper::createCellPolygons(corner, generator), i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill };
        const Helper::Area second{ i % 5 == 0 ? first.polygons : Helper::createCellPolygons(corner, generator), i % 4 < 2 ? Qt::WindingFill : Qt::OddEvenFill };
        // The squares of both are at different places, so they are not in the common part
        const std::vector<Polygon> firstPolygons = isFirstLarge ? Helper::addSquares(first.polygons, QPointF(300.0, 200.0)) : first.polygons;
        const std::vector<Polygon> secondPolygons = isSecondLarge ? Helper::addSquares(second.polygons, QPointF(300.0, 300.0)) : second.polygons;
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, firstPolygons, first.fillRule), createNode(1, secondPolygons, second.fillRule),
                                     createNode(1, { rectangle }), createNode(3, secondPolygons, second.fillRule), createNode(0, { rectangle }), createNode(5, secondPolygons, second.fillRule), createNode(6, firstPolygons, first.fillRule) }, QTransform(), page);
        const std::vector<double> expected = Helper::getExactCoverage({ first, second }, tested);
        const std::vector<double> expectedCut = Helper::getExactCoverage({ first, second, Helper::Area{ { rectangle } } }, tested);
        const std::array<double, 3> errors = { getDifference(render(clips, 2, tested), expected), getDifference(render(clips, 4, tested), expectedCut), getDifference(render(clips, 7, tested), expectedCut) };
        for (size_t j = 0; j < errors.size(); ++j)
        {
            const bool isRight = errors[j] < ROUNDING;
            QVERIFY2(isRight, isRight ? "" : qPrintable(QString("%1 %2: %3, rules %4 %5: %6 and %7").arg(i).arg(j).arg(errors[j]).arg(int(first.fillRule)).arg(int(second.fillRule)).arg(Helper::getText(first.polygons), Helper::getText(second.polygons))));
        }
    }
}

void RasterClipTest::shapesInCutClips()
{
    // Large outlines, which are not normalized, cut by a rectangle, which goes out of them on one side. Its other sides are far from their edges: only the
    // rectangle decides there, whether a small shape is inside, outside or crossed. The second outline has the winding number 2 in the middle, so by the even-odd rule nothing is there.
    const QRect page(0, 0, 200, 200);
    const std::array<Polygon, 2> rectangles = { createRectangle(1.0, 70.5, 130.75, 120.25), createRectangle(60.25, 70.5, 199.0, 120.25) };
    const std::array<Polygon, 2> otherRectangles = { createRectangle(60.25, 1.0, 130.75, 120.25), createRectangle(60.25, 70.5, 130.75, 199.0) };
    const Helper::Area circle{ { createCircle(QPointF(100.0, 100.0), 90.0, 5000) } };
    const Helper::Area ring{ { createCircle(QPointF(100.0, 100.0), 90.0, 5000), createCircle(QPointF(100.0, 100.0), 85.0, 5000) }, Qt::OddEvenFill };
    const Helper::Area doubleCircle{ ring.polygons, Qt::WindingFill };
    // The area of the circles at the tested shapes
    const Helper::Area square{ { createRectangle(20.0, 20.0, 180.0, 180.0) } };

    for (const Helper::Area& outline : { circle, ring, doubleCircle })
    for (const Polygon& rectangle : { rectangles[0], rectangles[1], otherRectangles[0], otherRectangles[1] })
    {
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, outline.polygons, outline.fillRule), createNode(1, { rectangle }) }, QTransform(), page);
        const bool isEmpty = outline.fillRule == Qt::OddEvenFill;
        for (const QPointF& center : { QPointF(60.0, 90.0), QPointF(131.0, 90.0), QPointF(90.0, 70.0), QPointF(90.0, 120.0), QPointF(60.0, 70.0), QPointF(131.0, 121.0),
                                       QPointF(90.0, 90.0), QPointF(50.0, 90.0), QPointF(140.0, 90.0), QPointF(90.0, 60.0), QPointF(90.0, 130.0), QPointF(50.0, 60.0) })
        {
            for (const Polygon& polygon : { Polygon{ center + QPointF(-3.3, -2.1), center + QPointF(3.6, -1.4), center + QPointF(0.7, 3.9) }, createRectangle(center.x() - 2.3, center.y() - 2.4, center.x() + 3.1, center.y() + 1.6) })
            {
                for (const int clip : { 1, 2 })
                {
                    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ polygon }), QTransform(), page, false);
                    QVERIFY(clips.intersect(&shape, clip));
                    const std::vector<double> expected = isEmpty ? std::vector<double>(size_t(page.width() * page.height()), 0.0)
                                                                 : Helper::getExactCoverage({ Helper::Area{ { polygon } }, square, clip == 2 ? Helper::Area{ { rectangle } } : square }, page);
                    const double error = getDifference(render(shape, page), expected);
                    QVERIFY2(error < ROUNDING, qPrintable(QString("%1 %2 clip %3: %4").arg(center.x()).arg(center.y()).arg(clip).arg(error)));
                }
            }
        }
    }
}

void RasterClipTest::countedWork()
{
    // The units of PDFRasterResolver::getWork (6 for an edge, 1 for a step, 8 for a crossing, 6 for an edge of the result), 18 for each edge of the result for its next
    // use and one for four edges, by which the shape goes
    const QRect page(0, 0, 100, 100);
    const Polygon strip = { QPointF(10.0, 10.0), QPointF(14.0, 10.0), QPointF(34.0, 30.0), QPointF(30.0, 30.0) };
    const Polygon otherStrip = { QPointF(30.0, 10.0), QPointF(34.0, 10.0), QPointF(14.0, 30.0), QPointF(10.0, 30.0) };
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { otherStrip }), createNode(0, { createRectangle(0.5, 0.5, 90.0, 90.0) }) }, QTransform(), page);
    QCOMPARE(clips.getRemainingWork(), PDFRasterClips::MAXIMUM_WORK);
    qint64 remainingWork = PDFRasterClips::MAXIMUM_WORK;

    // Two crossed strips: 4 edges, 5 steps, 4 crossings, 4 edges of the diamond
    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ strip }), QTransform(), page, false);
    QVERIFY(clips.intersect(&shape, 1));
    QCOMPARE(shape.getEdgeCount(), size_t(4));
    remainingWork -= 4 / 4 + 6 * 4 + 5 + 8 * 4 + 6 * 4 + 18 * 4;
    QCOMPARE(clips.getRemainingWork(), remainingWork);

    // A clip by a rectangle costs nothing of it, a shape outside only the pass through the edges
    shape = PDFRasterShape::createFill(*createGeometry({ strip }), QTransform(), page, false);
    QVERIFY(clips.intersect(&shape, 2));
    QCOMPARE(clips.getRemainingWork(), remainingWork);
    shape = PDFRasterShape::createFill(*createGeometry({ createCircle(QPointF(13.0, 13.0), 2.0, 41) }), QTransform(), page, false);
    const qint64 passedEdges = qint64(shape.getEdgeCount()) + 2;
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(shape.isEmpty());
    remainingWork -= passedEdges / 4;
    QCOMPARE(clips.getRemainingWork(), remainingWork);

    // A rectangle in the clip: only the edges of the result. The strip has two edges and stays whole, a part of it at the top too.
    shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(5.0, 5.0, 50.0, 20.0) }), QTransform(), page, false);
    QVERIFY(clips.intersect(&shape, 1));
    QCOMPARE(shape.getEdgeCount(), size_t(2));
    remainingWork -= 18 * 2;
    QCOMPARE(clips.getRemainingWork(), remainingWork);

    // Crossed combs over the limit of the edges of the result: a failed one costs its sweep, but not the use of the result
    std::vector<Polygon> comb;
    std::vector<Polygon> turnedComb;
    for (int i = 0; i < 400; ++i)
    {
        comb.push_back(createRectangle(1.0 + 0.2 * i, 0.5, 1.1 + 0.2 * i, 95.0));
        turnedComb.push_back(createRectangle(0.5, 1.0 + 0.2 * i, 95.0, 1.1 + 0.2 * i));
    }
    const PDFRasterClips combClips({ PDFRasterClipNode(), createNode(0, comb) }, QTransform(), page);
    shape = PDFRasterShape::createFill(*createGeometry(turnedComb), QTransform(), page, false);
    QVERIFY(!combClips.intersect(&shape, 1));
    // Two edges of the result for each allowed crossing, 131072 + 16384 + 4 * 1600, and at most a band of 800 more
    const qint64 work = PDFRasterClips::MAXIMUM_WORK - combClips.getRemainingWork();
    const qint64 resultEdges = 2 * (131072 + 16384 + 4 * 1600);
    QVERIFY2(work > 6 * resultEdges && work < 6 * (resultEdges + 1600) + 6 * 1600 + 3 * 400 * 803, qPrintable(QString::number(work)));
}

void RasterClipTest::nearClips_data()
{
    QTest::addColumn<double>("movement");

    for (const double movement : { 0.0, 1e-16, 1e-15, 1e-14, 1e-13, 1e-12, 1e-10, 1e-8, 1e-6, 1e-5, 1e-2 })
    {
        QTest::addRow("%g", movement) << movement;
    }
}

void RasterClipTest::nearClips()
{
    QFETCH(double, movement);

    // A shape in a clip of nearly the same path, as programs write it: the area must not be squared at the edges and nothing may be lost
    std::mt19937 generator(Helper::getSeed(43));
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    const int count = Helper::getRunCount(150);
    for (int i = 0; i < count; ++i)
    {
        Helper::Area first{ i % 3 == 0 ? std::vector<Polygon>{ createCircle(QPointF(10.0 + distribution(generator), 10.0), 8.0, 3 + i % 40) } : Helper::createRandomPolygons(generator, 1 + i % 2, 6, 20.0, i % 3 == 1 ? 0.5 : 0.0),
                            i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill };
        Helper::Area second = first;
        second.fillRule = i % 4 < 2 ? Qt::WindingFill : Qt::OddEvenFill;
        const QPointF offset(movement * distribution(generator), movement * distribution(generator));
        for (Polygon& polygon : second.polygons)
        {
            for (QPointF& point : polygon)
            {
                point += i % 5 == 0 ? QPointF(movement * distribution(generator), movement * distribution(generator)) : offset;
            }
            if (i % 7 == 0)
            {
                std::reverse(polygon.begin(), polygon.end());
            }
        }
        const std::vector<double> expected = Helper::getExactCoverage({ first, second }, PAGE);
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, second.polygons, second.fillRule), createNode(1, first.polygons, first.fillRule), createNode(2, second.polygons, second.fillRule) }, QTransform(), PAGE);
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry(first.polygons, first.fillRule), QTransform(), PAGE, false);
        QVERIFY(clips.intersect(&shape, 1));
        for (const std::vector<double>& values : { render(shape), render(clips, 2), render(clips, 3) })
        {
            // Two coincident edges are rounded two times
            const double error = getDifference(values, expected);
            const bool isRight = error < 2.0 * ROUNDING;
            QVERIFY2(isRight, isRight ? "" : qPrintable(QString("%1: %2, rules %3 %4: %5").arg(i).arg(error).arg(int(first.fillRule)).arg(int(second.fillRule)).arg(Helper::getText(first.polygons))));
        }
    }
}

void RasterClipTest::foundOutlines()
{
    // Pairs of the outlines, for which a defect was found, in both orders, also moved, with other rules and with an outline normalized by cells
    const QRect page(-20, -20, 700, 500);
    int pairCount = 0;
    for (const RasterCoverageTestCase& testCase : RasterCoverageTestData::getCases())
    {
        for (size_t i = 0; i < testCase.areas.size(); ++i)
        {
            const Helper::Area& first = testCase.areas[i];
            std::vector<Helper::Area> others = { first, first };
            for (Polygon& polygon : others.back().polygons)
            {
                for (QPointF& point : polygon)
                {
                    point += QPointF(0.375, -0.625);
                }
            }
            others.front().fillRule = first.fillRule == Qt::WindingFill ? Qt::OddEvenFill : Qt::WindingFill;
            others.insert(others.end(), testCase.areas.cbegin() + i + 1, testCase.areas.cend());
            for (size_t j = 0; j < others.size(); ++j)
            {
                const Helper::Area& second = others[j];
                // The part of the page around the outline
                QRectF box;
                for (const Polygon& polygon : first.polygons)
                {
                    for (const QPointF& point : polygon)
                    {
                        box = box.united(QRectF(point, QSizeF(0.001, 0.001)));
                    }
                }
                const QRect tested = box.toAlignedRect().adjusted(-2, -2, 2, 2) & QRect(-10, -10, 230, 290);
                const std::vector<double> expected = Helper::getExactCoverage({ first, second }, tested);
                const std::vector<Polygon> largePolygons = Helper::addSquares(second.polygons, QPointF(300.0, 300.0));
                const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, first.polygons, first.fillRule), createNode(1, second.polygons, second.fillRule), createNode(0, second.polygons, second.fillRule),
                                             createNode(3, first.polygons, first.fillRule), createNode(1, largePolygons, second.fillRule) }, QTransform(), page);
                for (const int clip : { 2, 4, 5 })
                {
                    const double error = getDifference(render(clips, clip, tested), expected);
                    QVERIFY2(error < 2.0 * ROUNDING, qPrintable(QString("%1 %2 %3 %4: %5").arg(testCase.name).arg(i).arg(j).arg(clip).arg(error)));
                }
                ++pairCount;
            }
        }
    }
    qInfo() << "Pairs" << pairCount;
    // At least both changed copies of each of the 17 areas
    QVERIFY(pairCount >= 34);
}

void RasterClipTest::nestedToDepthTen()
{
    // Ten nested clips, each a large polygon with a hole or a rectangle, and the same ones from the last to the first one
    std::mt19937 generator(Helper::getSeed(44));
    std::uniform_real_distribution<double> distribution(0.0, 5.0);
    const int count = Helper::getRunCount(60);
    int visibleCount = 0;
    for (int i = 0; i < count; ++i)
    {
        std::vector<Helper::Area> areas;
        std::vector<PDFRasterClipNode> nodes(1);
        for (int level = 0; level < 10; ++level)
        {
            Helper::Area area;
            auto random = [&]() { return distribution(generator); };
            area.fillRule = generator() % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
            area.polygons.push_back({ QPointF(random(), random()), QPointF(20.0 - random(), random()), QPointF(20.0 - random(), 20.0 - random()), QPointF(random(), 20.0 - random()) });
            if (level % 3 == 1)
            {
                area.polygons.push_back({ QPointF(7.0 + random(), 7.0 + random()), QPointF(7.0 + random(), 7.0 + random()), QPointF(7.0 + random(), 7.0 + random()) });
            }
            else if (level % 4 == 2)
            {
                area.polygons = { createRectangle(random(), random(), 20.0 - random(), 20.0 - random()) };
            }
            else if (level % 4 == 3)
            {
                area = areas[size_t(level) - 2];
            }
            areas.push_back(area);
            nodes.push_back(createNode(level, area.polygons, area.fillRule));
        }
        for (int level = 9; level >= 0; --level)
        {
            nodes.push_back(createNode(level == 9 ? 0 : int(nodes.size()) - 1, areas[size_t(level)].polygons, areas[size_t(level)].fillRule));
        }

        const PDFRasterClips clips(nodes, QTransform(), PAGE);
        for (int level = 2; level <= 10; level += 2)
        {
            const std::vector<double> expected = Helper::getExactCoverage(std::vector<Helper::Area>(areas.cbegin(), areas.cbegin() + level), PAGE);
            const double error = getDifference(render(clips, level), expected);
            QVERIFY2(error < ROUNDING, qPrintable(QString("%1 %2 %3").arg(i).arg(level).arg(error)));
            if (level == 10)
            {
                const double reversedError = getDifference(render(clips, 20), expected);
                QVERIFY2(reversedError < ROUNDING, qPrintable(QString("%1 %2").arg(i).arg(reversedError)));
                visibleCount += std::any_of(expected.cbegin(), expected.cend(), [](double value) { return value > 0.0; }) ? 1 : 0;
            }
        }
    }
    QVERIFY(visibleCount > count / 2);
}

QTEST_GUILESS_MAIN(RasterClipTest)

#include "tst_rastercliptest.moc"
