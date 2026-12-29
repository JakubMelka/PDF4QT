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

#include "pdfpathboolean.h"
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
    void largeClips();
    void sameBitsForEveryDivision();
    void textOfManyGlyphs();
    void deepNesting();
    void limitOfWork();
    void flatPolygons();

private:
    using Type = PDFRasterClipNode::Type;
    using Element = PDFRasterGeometry::Element;
    using Helper = RasterCoverageTestHelper;
    using Polygon = RasterCoverageTestHelper::Polygon;

    static constexpr QRect PAGE = QRect(0, 0, 20, 20);

    /// Rounding of the coverage (PDFRasterShape) and of the grid of Clipper2, 1/65536 pixel, with more edges in a pixel
    static constexpr double ROUNDING = 1.0 / 20000.0;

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

        // The same path with the other fill rule is the same area too. If the outlines are not normalized, it is not known, so the masks are multiplied.
        shape = PDFRasterShape::createFill(Helper::createGeometry({ createCircle(QPointF(100.0, 100.0), 80.3, count) }, Qt::OddEvenFill), QTransform(), page, true);
        QCOMPARE(clips.intersect(&shape, 1), count == 1500);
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
    QVERIFY(getDifference(render(clips, 1, page), Helper::getExactCoverage({ Helper::Area{ { outline } } }, page)) < ROUNDING);
    QVERIFY(getDifference(render(clips, 2, page), expected) < ROUNDING);
    QVERIFY(getDifference(render(clips, 5, page), expected) < ROUNDING);
    const std::vector<double> expectedNested = Helper::getExactCoverage({ Helper::Area{ { outline } }, Helper::Area{ { rectangle } }, Helper::Area{ { secondRectangle } } }, page);
    QVERIFY(getDifference(render(clips, 3, page), expectedNested) < ROUNDING);

    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ rectangle }), QTransform(), page, true);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(getDifference(render(shape, page), expected) < ROUNDING);

    // A rectangle, which does not touch it
    shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(250.0, 0.0, 290.0, 90.0) }), QTransform(), page, true);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(shape.isEmpty());

    // They have a common pixel, but no common area
    shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(240.7, 0.0, 290.0, 90.0) }), QTransform(), page, true);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(shape.isEmpty());

    // The same large outline as in the clip, but one of both is cut: they are not the same area
    shape = PDFRasterShape::createFill(*createGeometry({ polygon }), QTransform(), page, true);
    QVERIFY(!clips.intersect(&shape, 2));
    QVERIFY(clips.intersect(&shape, 4));
    QVERIFY(getDifference(render(shape, page), expected) < ROUNDING);
    QVERIFY(!clips.intersect(&shape, 1));
    QVERIFY(getDifference(render(shape, page), expected) < ROUNDING);

    // The complex shape painted with another clip is multiplied
    shape = PDFRasterShape::createFill(*createGeometry({ { QPointF(0.0, 0.0), QPointF(300.0, 0.0), QPointF(0.0, 200.0) } }), QTransform(), page, true);
    QVERIFY(!clips.intersect(&shape, 1));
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
    // Thousands of nested clips, which cannot be intersected, and an invalid parent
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

void RasterClipTest::flatPolygons()
{
    // Two overlapping squares by the even-odd rule have a hole; the second operand has the nonzero rule
    PDFFlatPolygons squares;
    squares.points = { QPointF(0.0, 0.0), QPointF(4.0, 0.0), QPointF(4.0, 4.0), QPointF(0.0, 4.0), QPointF(2.0, 2.0), QPointF(6.0, 2.0), QPointF(6.0, 6.0), QPointF(2.0, 6.0) };
    squares.ends = { 4, 8 };
    PDFFlatPolygons half;
    half.points = { QPointF(0.0, 0.0), QPointF(3.0, 0.0), QPointF(3.0, 10.0), QPointF(0.0, 10.0) };
    half.ends = { 4 };
    auto getArea = [](const PDFFlatPolygons& polygons)
    {
        double area = 0.0;
        size_t begin = 0;
        for (const size_t end : polygons.ends)
        {
            for (size_t i = begin; i < end; ++i)
            {
                const QPointF& next = polygons.points[i + 1 < end ? i + 1 : begin];
                area += 0.5 * (polygons.points[i].x() * next.y() - polygons.points[i].y() * next.x());
            }
            begin = end;
        }
        return std::abs(area);
    };

    PDFFlatPolygons result;
    // In x < 3: the first square has 3 * 4, the second one 1 * 4, their common part 1 * 2
    QVERIFY(PDFPathBoolean::intersect(squares, Qt::OddEvenFill, half, Qt::WindingFill, 1.0 / 1024.0, &result));
    QCOMPARE(getArea(result), 12.0 + 4.0 - 2.0 * 2.0);
    QVERIFY(PDFPathBoolean::intersect(half, Qt::WindingFill, squares, Qt::OddEvenFill, 1.0 / 1024.0, &result));
    QCOMPARE(getArea(result), 12.0);
    QVERIFY(PDFPathBoolean::intersect(squares, Qt::WindingFill, half, Qt::WindingFill, 1.0 / 1024.0, &result));
    QCOMPARE(getArea(result), 14.0);

    // The points are on the grid
    half.points[1].setX(3.3);
    half.points[2].setX(3.3);
    QVERIFY(PDFPathBoolean::intersect(squares, Qt::WindingFill, half, Qt::WindingFill, 0.25, &result));
    QCOMPARE(getArea(result), 3.25 * 4.0 + 1.25 * 4.0 - 1.25 * 2.0);

    // Numbers, which do not fit into the grid
    for (const double value : { 1.0e300, std::numeric_limits<double>::quiet_NaN(), -std::numeric_limits<double>::infinity() })
    {
        PDFFlatPolygons invalid = half;
        invalid.points[1].setX(value);
        QVERIFY(!PDFPathBoolean::intersect(squares, Qt::WindingFill, invalid, Qt::WindingFill, 0.25, &result));
        QVERIFY(result.points.empty() && result.ends.empty());
        invalid = half;
        invalid.points[1].setY(value);
        QVERIFY(!PDFPathBoolean::intersect(invalid, Qt::WindingFill, squares, Qt::WindingFill, 0.25, &result));
    }
}

QTEST_GUILESS_MAIN(RasterClipTest)

#include "tst_rastercliptest.moc"
