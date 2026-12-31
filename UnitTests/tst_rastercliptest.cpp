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
#include "pdfoperationcontrol.h"

#include <array>
#include <numbers>

/// Is canceled for one question only
class RasterClipTestControl : public PDFOperationControl
{
public:
    explicit RasterClipTestControl(int canceledQuestion) : m_canceledQuestion(canceledQuestion) { }

    virtual bool isOperationCanceled() const override { return ++m_count == m_canceledQuestion; }
    int getCount() const { return m_count; }

private:
    int m_canceledQuestion;
    mutable int m_count = 0;
};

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
    void preparationOnDemand();
    void sharedPreparation();
    void limitsOfPreparation_data();
    void limitsOfPreparation();
    void replacedByBoxes();
    void boxesAndMasks();
    void budgetsAtLimit();
    void masksAtLimit();
    void rememberedMasks();
    void canceledPreparation();
    void canceledCoverage();
    void movedShapes();
    void boxOfCell();
    void masksInBox();
    void complexShapesInTurnedBox();
    void fullPixels();
    void sharedBudget();
    void largeOutlineInRectangle();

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
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { createCircle(QPointF(90.0, 70.0), 80.0, 90) }), createNode(1, { createCircle(QPointF(100.0, 80.0), 75.0, 33000) }),
                                 createNode(2, Helper::createRandomPolygons(generator, 1, 8, 150.0, 0.0)), text, createNode(0, { createCircle(QPointF(90.0, 70.0), 80.0, 6000) }),
                                 createNode(5, { createRectangle(30.3, 20.0, 150.0, 170.0) }) }, QTransform(), page);
    // The second circle is really a mask, and so are the others in it
    for (const int clip : { 1, 2, 3 })
    {
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createCircle(QPointF(90.0, 75.0), 60.0, 40) }), QTransform(), page, false);
        QCOMPARE(clips.intersect(&shape, clip), clip == 1);
    }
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

void RasterClipTest::movedShapes()
{
    // A cell of a tiling pattern is prepared once and drawn moved: it is the same as the shape, the stroke and the clip prepared at the place. The
    // pixels of the page of the cell do not limit it.
    const QRect cellPage(0, 0, 14, 14);
    const Polygon triangle = { QPointF(1.25, 1.5), QPointF(8.0, 4.0), QPointF(2.5, 7.75) };
    const Polygon clipTriangle = { QPointF(1.0, 6.5), QPointF(4.0, 0.5), QPointF(8.5, 7.0) };
    const PDFRasterStroke pen{ 1.5 };
    int movedCount = 0;
    for (const QPointF& offset : { QPointF(0.0, 0.0), QPointF(5.0, 7.0), QPointF(3.3, 10.6), QPointF(-4.7, 12.25), QPointF(11.125, -2.0), QPointF(40.0, 0.0), QPointF(0.0, 6.5), QPointF(0.0, 1.0), QPointF(1.0, 0.0) })
    {
        const QTransform place = QTransform::fromTranslate(offset.x(), offset.y());
        const auto renderMoved = [&](const PDFRasterShape& shape) { return render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return shape.getCoverage(plane, offset, workspace); }); };
        for (const Polygon& polygon : { createRectangle(1.25, 2.5, 7.75, 6.125), triangle })
        {
            const PDFRasterGeometryPointer geometry = createGeometry({ polygon });
            const PDFRasterShape fill = PDFRasterShape::createFill(*geometry, QTransform(), cellPage, false);
            const PDFRasterShape stroke = PDFRasterShape::createStroke(*geometry, pen, QTransform(), cellPage);
            QVERIFY(fill.isMovable() && stroke.isMovable());
            const std::vector<double> values = renderMoved(fill);
            QVERIFY(getDifference(values, render(PDFRasterShape::createFill(*geometry, place, PAGE, false))) < 2.0 * ROUNDING);
            QVERIFY(getDifference(renderMoved(stroke), render(PDFRasterShape::createStroke(*geometry, pen, place, PAGE))) < 4.0 * ROUNDING);
            movedCount += std::any_of(values.cbegin(), values.cend(), [](double value) { return value > 0.0; }) ? 1 : 0;
        }

        const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { triangle }), createNode(1, { clipTriangle }), createNode(0, { createRectangle(20, 20, 30, 30) }) };
        const PDFRasterClips clips(nodes, QTransform(), cellPage);
        const PDFRasterClips expectedClips(nodes, place, PAGE);
        for (const int clip : { 0, 1, 2 })
        {
            QVERIFY(clips.isMovable(clip));
            const std::vector<double> values = render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return clips.getCoverage(clip, plane, offset, workspace); });
            QVERIFY(getDifference(values, render(expectedClips, clip)) < 2.0 * ROUNDING);
        }

        // A clip out of the cell stays empty
        const std::vector<double> values = render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return clips.getCoverage(3, plane, offset, workspace); });
        QVERIFY(std::all_of(values.cbegin(), values.cend(), [](double value) { return value == 0.0; }));
    }
    // All the places but one are visible
    QCOMPARE(movedCount, 16);

    // The mask of a text is made of the pixels of the page
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.parent = 0;
    text.glyphs.push_back(PDFRasterGlyph{ createGeometry({ triangle }), QTransform() });
    const PDFRasterClips clips({ PDFRasterClipNode(), text }, QTransform(), cellPage);
    QVERIFY(clips.isMovable(0));
    QVERIFY(!clips.isMovable(1));

    // An outline with an index of its edges: also a part of the plane finds the moved ones
    const PDFRasterGeometryPointer circle = createGeometry({ createCircle(QPointF(7.0, 7.0), 6.0, 2000) });
    const PDFRasterShape largeShape = PDFRasterShape::createFill(*circle, QTransform(), cellPage, false);
    QVERIFY(largeShape.isMovable());
    for (const QPointF& offset : { QPointF(0.0, 9.5), QPointF(3.25, -5.5), QPointF(2.0, 4.0) })
    {
        const std::vector<double> expected = render(PDFRasterShape::createFill(*circle, QTransform::fromTranslate(offset.x(), offset.y()), PAGE, false));
        for (const int top : { 0, 4, 9, 15 })
        {
            const QRect area(0, top, PAGE.width(), 5);
            const std::vector<double> values = render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return largeShape.getCoverage(plane, offset, workspace); }, area);
            QVERIFY(getDifference(values, std::vector<double>(expected.cbegin() + top * PAGE.width(), expected.cbegin() + (top + 5) * PAGE.width())) < MANY_EDGES_ROUNDING);
        }
    }

    // An outline normalized only by the cells of the page cannot be moved
    const PDFRasterClips largeClips({ PDFRasterClipNode(), createNode(0, { createCircle(QPointF(7.0, 7.0), 6.0, 6000) }) }, QTransform(), cellPage);
    QVERIFY(!largeClips.isMovable(1));
}

void RasterClipTest::boxOfCell()
{
    // The bounding box of a cell clips all the nodes. A clip with the same side is intersected exactly: a half stays a half.
    const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { createRectangle(2.5, 0.0, 12.0, 10.0) }), createNode(1, { { QPointF(0.0, 0.0), QPointF(16.0, 0.0), QPointF(0.0, 16.0) } }) };
    const PDFRasterGeometryPointer box = createGeometry({ createRectangle(2.5, 3.0, 10.25, 15.0) });
    const PDFRasterClips clips(nodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), box);
    QCOMPARE(clips.getBoxClip(), 3);
    for (const int clip : { 0, 1, 2, 3 })
    {
        const std::vector<double> values = render(clips, clip);
        const bool isBoxOnly = clip == 0 || clip == 3;
        QVERIFY(std::abs(getValue(values, 2, 5) - 0.5) < ROUNDING);
        QCOMPARE(getValue(values, 5, 5), 1.0);
        QCOMPARE(getValue(values, 5, 2), 0.0);
        QCOMPARE(getValue(values, 11, 4), 0.0);
        QVERIFY(std::abs(getValue(values, 10, 4) - 0.25) < ROUNDING);
        QCOMPARE(getValue(values, 4, 13), isBoxOnly ? 1.0 : 0.0);
        QCOMPARE(getValue(values, 9, 9), clip == 2 ? 0.0 : 1.0);
    }

    // The box is turned with the cell: a rhombus
    const PDFRasterClips turnedClips(nodes, QTransform(1.0, 1.0, -1.0, 1.0, 10.0, 0.0), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), createGeometry({ createRectangle(0.0, 0.0, 8.0, 8.0) }));
    const std::vector<double> values = render(turnedClips, 0);
    QCOMPARE(getValue(values, 10, 8), 1.0);
    QCOMPARE(getValue(values, 3, 3), 0.0);
    QVERIFY(std::abs(getValue(values, 10, 0) - 0.5) < ROUNDING);

    // Without a box, 0 is everywhere
    QCOMPARE(PDFRasterClips(nodes, QTransform(), PAGE).getBoxClip(), 0);

    // The box itself, also when it gets out of the page
    QCOMPARE(clips.getBox(), std::optional<QRectF>(QRectF(2.5, 3.0, 7.75, 12.0)));
    QCOMPARE(PDFRasterClips(nodes, QTransform::fromTranslate(-5.0, 10.0), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), box).getBox(), std::optional<QRectF>(QRectF(-2.5, 13.0, 7.75, 12.0)));
    QVERIFY(!turnedClips.getBox());
    QVERIFY(!PDFRasterClips(nodes, QTransform(), PAGE).getBox());
}

void RasterClipTest::masksInBox()
{
    // Two glyphs without a common pixel, cut by the box and by another clip at whole pixels (it is multiplied): the same areas as those of a clip by their path, which is intersected exactly.
    // Also over the limits, when they are created again for each drawn part.
    const Polygon triangle = { QPointF(1.0, 1.0), QPointF(8.0, 2.0), QPointF(2.0, 14.0) };
    const Polygon rhombus = { QPointF(9.0, 9.0), QPointF(13.0, 5.0), QPointF(17.0, 9.0), QPointF(13.0, 13.0) };
    const PDFRasterClipNode outer = createNode(0, { createRectangle(0.0, 4.0, 20.0, 11.0) });
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.parent = 1;
    text.glyphs = { PDFRasterGlyph{ createGeometry({ triangle }), QTransform() }, PDFRasterGlyph{ createGeometry({ rhombus }), QTransform() } };
    const PDFRasterGeometryPointer box = createGeometry({ createRectangle(2.375, 3.0, 12.25, 15.0) });
    const std::vector<double> expected = render(PDFRasterClips({ PDFRasterClipNode(), outer, createNode(1, { triangle, rhombus }) }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), box), 2);
    QVERIFY(getValue(expected, 2, 5) > 0.5);
    for (const bool isRepeated : { false, true })
    {
        PDFRasterClipLimits limits;
        limits.size = isRepeated ? 0 : limits.size;
        const PDFRasterClips clips({ PDFRasterClipNode(), outer, text }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, limits, box);
        QVERIFY(!clips.isSimplified());
        QVERIFY2(getDifference(render(clips, 2), expected) < 4.0 * ROUNDING, qPrintable(QString::number(getDifference(render(clips, 2), expected))));

        // One glyph
        PDFRasterClipNode glyph = text;
        glyph.glyphs.pop_back();
        const std::vector<double> expectedGlyph = render(PDFRasterClips({ PDFRasterClipNode(), outer, createNode(1, { triangle }) }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), box), 2);
        QVERIFY(getDifference(render(PDFRasterClips({ PDFRasterClipNode(), outer, glyph }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, limits, box), 2), expectedGlyph) < 4.0 * ROUNDING);
    }

    // The new outline of a cut glyph is a part of the budget, a glyph inside of the box has none
    text.parent = 0;
    text.glyphs.pop_back();
    const auto getBudget = [&text](const PDFRasterGeometryPointer& usedBox)
    {
        return *PDFRasterClips({ PDFRasterClipNode(), text }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), usedBox).getBudget();
    };
    const PDFRasterClips boxClips({ PDFRasterClipNode() }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), box);
    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ triangle }), QTransform(), PAGE, false);
    QVERIFY(boxClips.intersect(&shape, boxClips.getBoxClip()));
    const PDFRasterClipBudget cutBudget = getBudget(box);
    const PDFRasterClipBudget wholeBudget = getBudget(createGeometry({ createRectangle(0.0, 0.0, 20.0, 20.0) }));
    QVERIFY(shape.getDataSize() > 0);
    QCOMPARE(cutBudget.size - wholeBudget.size, qint64(shape.getDataSize()));
    QCOMPARE(cutBudget.normalizedSize - wholeBudget.normalizedSize, qint64(shape.getDataSize()));
    QCOMPARE(cutBudget.work, wholeBudget.work);
}

void RasterClipTest::complexShapesInTurnedBox()
{
    // A turned box and a shape of many edges are not intersected. The clips say that they are simplified, but nothing gets out of the box.
    const PDFRasterGeometryPointer box = createGeometry({ { QPointF(8.0, 2.0), QPointF(14.0, 8.0), QPointF(8.0, 14.0), QPointF(2.0, 8.0) } });
    const Polygon circle = createCircle(QPointF(8.0, 5.0), 4.0, 40000);
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.glyphs = { PDFRasterGlyph{ createGeometry({ circle }), QTransform() } };
    const PDFRasterClips clips({ PDFRasterClipNode(), text }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), box);
    QVERIFY(clips.isSimplified());
    const std::vector<double> values = render(clips, 1);
    QVERIFY(std::abs(getValue(values, 8, 6) - 1.0) < ROUNDING);
    QCOMPARE(getValue(values, 4, 3), 0.0);
    QCOMPARE(getValue(values, 8, 12), 0.0);
    QVERIFY(!PDFRasterClips({ PDFRasterClipNode() }, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, PDFRasterClipLimits(), box).isSimplified());

    // A shape beside a side of the box is empty, although its pixels are those of the side. Another one has to be multiplied.
    const auto isCut = [&](const Polygon& polygon, bool* isEmpty)
    {
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ polygon }), QTransform(), PAGE, false);
        const bool result = clips.intersect(&shape, clips.getBoxClip());
        *isEmpty = shape.isEmpty();
        return result;
    };
    bool isEmpty = false;
    QVERIFY(isCut(createCircle(QPointF(3.4, 3.4), 1.2, 40000), &isEmpty));
    QVERIFY(isEmpty);
    QVERIFY(isCut(createCircle(QPointF(1.5, 6.5), 0.9, 40000), &isEmpty));
    QVERIFY(isEmpty);
    QVERIFY(!isCut(circle, &isEmpty));
    QVERIFY(!isEmpty);
    QVERIFY(!isCut(createCircle(QPointF(13.0, 8.0), 1.5, 40000), &isEmpty));
    QVERIFY(!isEmpty);
}

void RasterClipTest::fullPixels()
{
    // Only the whole pixels of a rectangle, also of a moved one. Nothing is known about other clips.
    const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { createRectangle(2.5, 3.0, 10.25, 15.0) }), createNode(0, { { QPointF(-20.0, -20.0), QPointF(90.0, -20.0), QPointF(-20.0, 90.0) } }), createNode(0, { createRectangle(30, 30, 40, 40) }), createNode(0, { createRectangle(5.25, 5.25, 5.75, 5.75) }), createNode(0, { createRectangle(5.25, 1.0, 5.75, 15.0) }), createNode(0, { createRectangle(1.0, 5.25, 15.0, 5.75) }) };
    const PDFRasterClips clips(nodes, QTransform(), PAGE);
    QCOMPARE(clips.getFullPixels(1, QPointF()), QRect(QPoint(3, 3), QPoint(9, 14)));
    QCOMPARE(clips.getFullPixels(1, QPointF(0.5, 0.25)), QRect(QPoint(3, 4), QPoint(9, 14)));
    QCOMPARE(clips.getFullPixels(1, QPointF(-5.25, 100.0)), QRect(QPoint(-2, 103), QPoint(4, 114)));
    // A clip inside of one pixel, column or row has none. QRect::contains must not swap the sides of an inverted rectangle.
    for (const int clip : { 0, 2, 3, 4, 5, 6 })
    {
        QVERIFY(clips.getFullPixels(clip, QPointF()).isEmpty());
        QVERIFY(!clips.getFullPixels(clip, QPointF()).contains(QRect(5, 5, 1, 1)));
    }

    // A rectangle clipped by a text is no rectangle, for the first text and for the next one
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.glyphs.push_back(PDFRasterGlyph{ createGeometry({ { QPointF(1.0, 1.0), QPointF(18.0, 2.0), QPointF(2.0, 18.0) } }), QTransform() });
    std::vector<PDFRasterClipNode> textNodes = { PDFRasterClipNode(), createNode(0, { createRectangle(2.0, 3.0, 10.0, 15.0) }) };
    for (int i = 0; i < 3; ++i)
    {
        text.parent = 1 + i;
        textNodes.push_back(text);
    }
    const PDFRasterClips textClips(textNodes, QTransform(), PAGE);
    QCOMPARE(textClips.getRectangle(1), std::optional<QRectF>(QRectF(2.0, 3.0, 8.0, 12.0)));
    QCOMPARE(textClips.getFullPixels(1, QPointF()), QRect(2, 3, 8, 12));
    for (const int clip : { 2, 3, 4 })
    {
        QVERIFY(!textClips.getRectangle(clip));
        QVERIFY(textClips.getFullPixels(clip, QPointF()).isEmpty());
    }
}

void RasterClipTest::sharedBudget()
{
    // The clips of a page and of the cells of its patterns have the same limits together: the work of the first ones is missing in the second ones
    const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { createCircle(QPointF(10.0, 10.0), 8.0, 50) }) };
    const auto isIntersected = [](const PDFRasterClips& clips)
    {
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createCircle(QPointF(11.0, 10.0), 8.0, 50) }), QTransform(), PAGE, false);
        return clips.intersect(&shape, 1);
    };
    const PDFRasterClips first(nodes, QTransform(), PAGE);
    QVERIFY(isIntersected(first));
    const qint64 usedWork = PDFRasterClipLimits().intersectionWork - first.getRemainingWork();
    QVERIFY(usedWork > 0);

    PDFRasterClipLimits limits;
    limits.intersectionWork = usedWork;
    const PDFRasterClips page(nodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, limits);
    const PDFRasterClips cell(nodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, limits, nullptr, page.getBudget());
    const PDFRasterClips other(nodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, limits);
    QVERIFY(page.getBudget() == cell.getBudget());
    QVERIFY(isIntersected(page));
    QCOMPARE(cell.getRemainingWork(), page.getRemainingWork());
    QVERIFY(!isIntersected(cell));
    QVERIFY(isIntersected(other));

    // Also the size
    QVERIFY(other.getBudget()->size > 0);
    QCOMPARE(page.getBudget()->size, 2 * other.getBudget()->size);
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
    QVERIFY(intersectedCounts[0] < PDFRasterClipLimits().intersectionWork / (3600 * 4 * 5) * 2);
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
    const std::array<Polygon, 4> rectangles = { createRectangle(1.0, 70.5, 130.75, 120.25), createRectangle(60.25, 70.5, 199.0, 120.25), createRectangle(60.25, 1.0, 130.75, 120.25), createRectangle(60.25, 70.5, 130.75, 199.0) };
    const Helper::Area circle{ { createCircle(QPointF(100.0, 100.0), 90.0, 5000) } };
    const Helper::Area ring{ { createCircle(QPointF(100.0, 100.0), 90.0, 5000), createCircle(QPointF(100.0, 100.0), 85.0, 5000) }, Qt::OddEvenFill };
    const Helper::Area doubleCircle{ ring.polygons, Qt::WindingFill };
    // The area of the circles at the tested shapes
    const Helper::Area square{ { createRectangle(20.0, 20.0, 180.0, 180.0) } };

    const std::array<Helper::Area, 3> outlines = { circle, ring, doubleCircle };
    for (size_t i = 0; i < outlines.size() * rectangles.size(); ++i)
    {
        const Helper::Area& outline = outlines[i / rectangles.size()];
        const Polygon& rectangle = rectangles[i % rectangles.size()];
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
    QCOMPARE(clips.getRemainingWork(), PDFRasterClipLimits().intersectionWork);
    qint64 remainingWork = PDFRasterClipLimits().intersectionWork;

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
    const qint64 work = PDFRasterClipLimits().intersectionWork - combClips.getRemainingWork();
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

void RasterClipTest::preparationOnDemand()
{
    // 0 root, 1 a rectangle, 2 a circle in 1, 3 a circle in 2, 4 a circle in the root, 5 a wrong parent
    const Polygon circle = createCircle(QPointF(10.0, 10.0), 7.0, 20);
    const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { createRectangle(1.0, 1.0, 12.5, 19.0) }), createNode(1, { circle }), createNode(2, { createCircle(QPointF(8.0, 8.0), 6.0, 20) }),
                                                   createNode(0, { createCircle(QPointF(9.0, 9.0), 6.0, 20) }), createNode(5, { circle }) };
    const PDFRasterClips everything(nodes, QTransform(), PAGE);
    QCOMPARE(everything.getPreparedCount(), size_t(5));

    PDFRasterClips clips(nodes, QTransform(), PAGE, PDFRasterClips::Mode::OnDemand);
    QCOMPARE(clips.getPreparedCount(), size_t(0));
    QCOMPARE(clips.getBounds(-1), QRect());
    QCOMPARE(clips.getBounds(6), QRect());
    QVERIFY(clips.getBounds(5).isEmpty());
    QCOMPARE(clips.getPreparedCount(), size_t(0));
    // With its parents, each of them once
    QCOMPARE(clips.getBounds(2), everything.getBounds(2));
    QCOMPARE(clips.getPreparedCount(), size_t(3));
    QCOMPARE(clips.getBounds(1), everything.getBounds(1));
    QCOMPARE(clips.getPreparedCount(), size_t(3));
    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(0.0, 0.0, 20.0, 20.0) }), QTransform(), PAGE, false);
    QVERIFY(clips.intersect(&shape, 3));
    QCOMPARE(clips.getPreparedCount(), size_t(4));
    QCOMPARE(render(clips, 3), render(everything, 3));
    QCOMPARE(render(shape), render(everything, 3));

    // Nothing changes after the end. A clip, which nobody has asked for, is empty and it is not silent: an assertion fails in the debug build. The
    // root, a wrong index and a clip, which is really empty, are not missing.
    clips.endPreparation();
    QCOMPARE(clips.getBounds(0), PAGE);
    QCOMPARE(render(clips, 2), render(everything, 2));
    QVERIFY(clips.getBounds(5).isEmpty() && clips.getBounds(-1).isEmpty() && clips.getBounds(6).isEmpty());
    QVERIFY(!clips.hasMissing());
#ifdef QT_NO_DEBUG
    QCOMPARE(render(clips, 4), std::vector<double>(400, 0.0));
    QVERIFY(clips.hasMissing());
    QCOMPARE(clips.getPreparedCount(), size_t(4));

    PDFRasterClips otherClips(nodes, QTransform(), PAGE, PDFRasterClips::Mode::OnDemand);
    otherClips.endPreparation();
    QCOMPARE(otherClips.getBounds(0), PAGE);
    QVERIFY(!otherClips.hasMissing());
    QVERIFY(otherClips.getBounds(1).isEmpty());
    QVERIFY(otherClips.hasMissing());

    // Only a root is prepared by the end, not a path in its place
    const std::vector<PDFRasterClipNode> pathNodes = { createNode(-1, { circle }) };
    PDFRasterClips pathClips(pathNodes, QTransform(), PAGE, PDFRasterClips::Mode::OnDemand);
    pathClips.endPreparation();
    QCOMPARE(pathClips.getPreparedCount(), size_t(0));
    QVERIFY(pathClips.getBounds(0).isEmpty());
    QVERIFY(pathClips.hasMissing());
#endif
    // The root is prepared by the end also after a clip without a parent, which hides everything and does not need it
    const std::vector<PDFRasterClipNode> freeNodes = { PDFRasterClipNode(), createNode(-1, { circle }) };
    PDFRasterClips freeClips(freeNodes, QTransform(), PAGE, PDFRasterClips::Mode::OnDemand);
    QVERIFY(freeClips.getBounds(1).isEmpty());
    freeClips.endPreparation();
    QCOMPARE(freeClips.getBounds(0), PAGE);
    QVERIFY(!freeClips.hasMissing());

    const std::vector<PDFRasterClipNode> noNodes;
    PDFRasterClips noClips(noNodes, QTransform(), PAGE, PDFRasterClips::Mode::OnDemand);
    noClips.endPreparation();
    QCOMPARE(noClips.getPreparedCount(), size_t(0));
    QVERIFY(noClips.getBounds(0).isEmpty());
    QVERIFY(!noClips.hasMissing());
    QVERIFY(!clips.isSimplified() && !clips.isCanceled());

    // A text prepares its parents too
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.parent = 1;
    text.glyphs = { PDFRasterGlyph{ createGeometry({ circle }), QTransform() } };
    const std::vector<PDFRasterClipNode> textNodes = { nodes[0], nodes[1], text };
    const PDFRasterClips textClips(textNodes, QTransform(), PAGE, PDFRasterClips::Mode::OnDemand);
    QCOMPARE(textClips.getBounds(2), QRect(3, 3, 10, 14));
    QCOMPARE(textClips.getPreparedCount(), size_t(3));
    QCOMPARE(render(textClips, 2), render(PDFRasterClips(textNodes, QTransform(), PAGE), 2));
}

void RasterClipTest::sharedPreparation()
{
    // The same path in the same clip is one node, also as another object with the same points. Another point, rule, matrix, or parent makes another one.
    const Polygon circle = createCircle(QPointF(10.0, 10.0), 7.0, 20);
    Polygon otherCircle = circle;
    otherCircle.back() += QPointF(0.25, 0.0);
    std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { circle }), createNode(0, { circle }), createNode(0, { otherCircle }), createNode(0, { circle }, Qt::OddEvenFill), createNode(0, { circle }), createNode(1, { circle }), createNode(2, { circle }) };
    nodes[5].matrix = QTransform::fromTranslate(0.0, 0.25);
    PDFRasterClipNode line = nodes[1];
    PDFRasterGeometry geometry = *line.path;
    geometry.elements.pop_back();
    line.path = std::make_shared<const PDFRasterGeometry>(geometry);
    nodes.push_back(line);

    PDFRasterClips clips(nodes, QTransform(), PAGE, PDFRasterClips::Mode::OnDemand);
    const std::array<size_t, 9> counts = { 1, 2, 2, 3, 4, 5, 6, 6, 7 };
    for (int clip = 0; clip < 9; ++clip)
    {
        clips.getBounds(clip);
        QVERIFY2(clips.getPreparedCount() == counts[size_t(clip)], qPrintable(QString("%1 %2").arg(clip).arg(clips.getPreparedCount())));
    }
    Polygon movedCircle = circle;
    for (QPointF& point : movedCircle)
    {
        point += QPointF(0.0, 0.25);
    }
    const std::vector<const Polygon*> polygons = { nullptr, &circle, &circle, &otherCircle, &circle, &movedCircle, &circle, &circle, &circle };
    for (int clip = 1; clip < 9; ++clip)
    {
        QVERIFY(getDifference(render(clips, clip), Helper::getExactCoverage({ Helper::Area{ { *polygons[size_t(clip)] } } }, PAGE)) < ROUNDING);
    }

    // A thousand of the same clips needs the work and the memory of one: the limit of the second one is not reached
    std::vector<PDFRasterClipNode> manyNodes(1);
    const Polygon largeCircle = createCircle(QPointF(10.0, 10.0), 7.0, 5000);
    for (int i = 0; i < 1000; ++i)
    {
        manyNodes.push_back(createNode(0, { largeCircle }));
    }
    manyNodes.push_back(createNode(0, { otherCircle }));
    PDFRasterClipLimits limits;
    limits.work = 1;
    const PDFRasterClips manyClips(manyNodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, limits);
    QVERIFY(!manyClips.isSimplified());
    QCOMPARE(manyClips.getPreparedCount(), size_t(3));
}

void RasterClipTest::limitsOfPreparation_data()
{
    QTest::addColumn<int>("step");

    // The steps of the description of PDFRasterClips
    QTest::newRow("no limit") << 1;
    QTest::newRow("normalized by cells, work") << 2;
    QTest::newRow("normalized by cells, size") << 3;
    QTest::newRow("nothing is kept, work") << 4;
    QTest::newRow("nothing is kept, size") << 5;
}

void RasterClipTest::limitsOfPreparation()
{
    QFETCH(int, step);

    PDFRasterClipLimits limits;
    limits.normalizationWork = step == 2 ? 0 : limits.normalizationWork;
    limits.normalizedSize = step == 3 ? 0 : limits.normalizedSize;
    limits.work = step == 4 ? 0 : limits.work;
    limits.size = step == 5 ? 0 : limits.size;
    const bool isKept = step < 4;

    std::mt19937 generator(Helper::getSeed(46));
    const int count = Helper::getRunCount(60);
    for (int i = 0; i < count; ++i)
    {
        // A path in the root, a rectangle in it, another path in both; a rectangle and a path in it; a text in the path
        const Helper::Area first{ Helper::createRandomPolygons(generator, 2, 6, 20.0, i % 3 == 0 ? 0.5 : 0.0), i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill };
        const Helper::Area second{ Helper::createRandomPolygons(generator, 1, 7, 20.0, 0.0), i % 4 < 2 ? Qt::WindingFill : Qt::OddEvenFill };
        const Helper::Area rectangle{ { createRectangle(3.25, 2.5, 16.0, 17.75) } };
        const Polygon glyph = createCircle(QPointF(0.0, 0.0), 3.0, 12);
        PDFRasterClipNode text;
        text.type = Type::Text;
        text.parent = 1;
        const PDFRasterGeometryPointer glyphGeometry = createGeometry({ glyph });
        std::vector<Helper::Area> glyphAreas;
        for (const QPointF& position : { QPointF(4.3, 5.2), QPointF(7.1, 6.4), QPointF(14.0, 12.6) })
        {
            text.glyphs.push_back(PDFRasterGlyph{ glyphGeometry, QTransform::fromTranslate(position.x(), position.y()) });
            glyphAreas.push_back(Helper::Area{ { glyph } });
            for (QPointF& point : glyphAreas.back().polygons.front())
            {
                point += position;
            }
        }
        const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, first.polygons, first.fillRule), createNode(1, rectangle.polygons), createNode(2, second.polygons, second.fillRule),
                                                       createNode(0, rectangle.polygons), createNode(4, first.polygons, first.fillRule), text };
        const PDFRasterClips clips(nodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, nullptr, limits);
        QVERIFY(!clips.isSimplified());

        // The product, where the shapes are not intersected
        auto multiply = [](std::vector<double> values, const std::vector<double>& others)
        {
            for (size_t j = 0; j < values.size(); ++j)
            {
                values[j] *= others[j];
            }
            return values;
        };
        const std::vector<double> firstCoverage = Helper::getExactCoverage({ first }, PAGE);
        const std::vector<double> rectangleCoverage = Helper::getExactCoverage({ rectangle }, PAGE);
        const std::vector<double> secondCoverage = Helper::getExactCoverage({ second }, PAGE);
        const std::vector<double> bothCoverage = Helper::getExactCoverage({ first, rectangle }, PAGE);
        std::vector<double> textCoverage(400, 1.0);
        for (const Helper::Area& area : glyphAreas)
        {
            const std::vector<double> glyphCoverage = Helper::getExactCoverage({ area }, PAGE);
            for (size_t j = 0; j < textCoverage.size(); ++j)
            {
                textCoverage[j] *= 1.0 - glyphCoverage[j];
            }
        }
        for (double& value : textCoverage)
        {
            value = 1.0 - value;
        }
        const std::array<std::vector<double>, 7> expected = { std::vector<double>(400, 1.0), firstCoverage, isKept ? bothCoverage : multiply(firstCoverage, rectangleCoverage),
                                                              isKept ? Helper::getExactCoverage({ first, rectangle, second }, PAGE) : multiply(multiply(firstCoverage, rectangleCoverage), secondCoverage),
                                                              rectangleCoverage, isKept ? bothCoverage : multiply(firstCoverage, rectangleCoverage), multiply(firstCoverage, textCoverage) };
        for (int clip = 0; clip < 7; ++clip)
        {
            // The glyphs have a rounding each
            const double error = getDifference(render(clips, clip), expected[size_t(clip)]);
            QVERIFY2(error < 3.0 * ROUNDING, qPrintable(QString("%1 clip %2: %3").arg(i).arg(clip).arg(error)));
        }
        QVERIFY(Helper::isIndependentOfDivision([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return clips.getCoverage(1 + i % 6, plane, workspace); }, PAGE, generator));
    }
}

void RasterClipTest::replacedByBoxes()
{
    // Over the limit of the outlines, a path with 4096 points is right, one with 4097 is its box; a rectangle needs nothing and is always right
    const QRect page(0, 0, 60, 60);
    PDFRasterClipLimits limits;
    limits.size = 0;
    for (const int count : { 4096, 4097 })
    {
        const Polygon circle = createCircle(QPointF(30.25, 30.5), 20.0, count);
        const Polygon rectangle = createRectangle(5.5, 5.25, 40.75, 42.5);
        PDFRasterClipNode text;
        text.type = Type::Text;
        text.glyphs = { PDFRasterGlyph{ createGeometry({ createCircle(QPointF(0.0, 0.0), 4.0, 12) }), QTransform::fromTranslate(8.0, 8.0) }, PDFRasterGlyph{ createGeometry({ circle }), QTransform() } };
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { circle }), createNode(1, { rectangle }), createNode(0, { rectangle }), createNode(3, { circle }), text }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        const bool isBox = count == 4097;
        QCOMPARE(clips.isSimplified(), isBox);

        double left = 100.0;
        double top = 100.0;
        double right = 0.0;
        double bottom = 0.0;
        for (const QPointF& point : circle)
        {
            left = std::min(left, point.x());
            top = std::min(top, point.y());
            right = std::max(right, point.x());
            bottom = std::max(bottom, point.y());
        }
        const Helper::Area area{ { isBox ? createRectangle(left, top, right, bottom) : circle } };
        const std::vector<double> circleCoverage = Helper::getExactCoverage({ area }, page);
        const std::vector<double> rectangleCoverage = Helper::getExactCoverage({ Helper::Area{ { rectangle } } }, page);
        std::vector<double> product = circleCoverage;
        for (size_t i = 0; i < product.size(); ++i)
        {
            product[i] *= rectangleCoverage[i];
        }
        // The first rectangle is the shape of the node, the second one a mask
        QVERIFY(getDifference(render(clips, 1, page), circleCoverage) < MANY_EDGES_ROUNDING);
        QVERIFY(getDifference(render(clips, 3, page), rectangleCoverage) < ROUNDING);
        QVERIFY(getDifference(render(clips, 4, page), product) < MANY_EDGES_ROUNDING);
        // The rectangle in the box: the box is a mask and the rectangle becomes the shape of the node
        QVERIFY(getDifference(render(clips, 2, page), product) < MANY_EDGES_ROUNDING);
        const std::vector<double> textCoverage = render(clips, 5, page);
        for (size_t i = 0; i < product.size(); ++i)
        {
            QVERIFY(textCoverage[i] >= circleCoverage[i] - MANY_EDGES_ROUNDING);
        }
        QCOMPARE(textCoverage[size_t(8 * 60 + 8)], 1.0);
        QCOMPARE(clips.getBounds(1), QRectF(QPointF(left, top), QPointF(right, bottom)).toAlignedRect());
    }
}

void RasterClipTest::boxesAndMasks()
{
    const QRect page(0, 0, 60, 60);
    const Polygon circle = createCircle(QPointF(30.0, 30.0), 25.0, 50);
    const std::vector<double> circleCoverage = Helper::getExactCoverage({ Helper::Area{ { circle } } }, page);
    auto multiply = [](std::vector<double> values, const std::vector<double>& others)
    {
        for (size_t i = 0; i < values.size(); ++i)
        {
            values[i] *= others[i];
        }
        return values;
    };

    // Over the limit of the normalization, 50 nested rectangles in a complicated clip are one rectangle, not 50 masks
    PDFRasterClipLimits limits;
    limits.normalizationWork = 1;
    std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { circle }) };
    for (int i = 0; i < 50; ++i)
    {
        nodes.push_back(createNode(i + 1, { createRectangle(1.0 + 0.25 * i, 1.5 + 0.2 * i, 40.25 + 0.2 * i, 45.5 + 0.1 * i) }));
    }
    const PDFRasterClips rectangles(nodes, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
    QVERIFY(!rectangles.isSimplified());
    QVERIFY(getDifference(render(rectangles, 51, page), multiply(circleCoverage, Helper::getExactCoverage({ Helper::Area{ { createRectangle(13.25, 11.3, 40.25, 45.5) } } }, page))) < 2.0 * ROUNDING);

    // Nothing is kept: three nested boxes of large paths are one rectangle, whose half covered pixels are not multiplied. A text and a small path in it are
    // masks as usual.
    limits = PDFRasterClipLimits();
    limits.size = 0;
    const Polygon large = createCircle(QPointF(30.5, 30.0), 20.0, 5000);
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.parent = 3;
    const Polygon glyph = createCircle(QPointF(0.0, 0.0), 6.0, 12);
    text.glyphs = { PDFRasterGlyph{ createGeometry({ glyph }), QTransform::fromTranslate(12.0, 20.0) }, PDFRasterGlyph{ createGeometry({ glyph }), QTransform::fromTranslate(31.0, 27.0) } };
    const PDFRasterClips boxes({ PDFRasterClipNode(), createNode(0, { large }), createNode(1, { large }), createNode(2, { large }), text, createNode(3, { circle }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
    QVERIFY(boxes.isSimplified());
    // From 10.5 to 50.5, and from 10 to 50; the circle has points at the angles 0, 90, 180 and 270
    const std::vector<double> boxCoverage = Helper::getExactCoverage({ Helper::Area{ { createRectangle(10.5, 10.0, 50.5, 50.0) } } }, page);
    QVERIFY(getDifference(render(boxes, 3, page), boxCoverage) < ROUNDING);
    std::vector<double> textCoverage(circleCoverage.size(), 0.0);
    for (const QPointF& position : { QPointF(12.0, 20.0), QPointF(31.0, 27.0) })
    {
        Polygon movedGlyph = glyph;
        for (QPointF& point : movedGlyph)
        {
            point += position;
        }
        const std::vector<double> glyphCoverage = Helper::getExactCoverage({ Helper::Area{ { movedGlyph } } }, page);
        for (size_t i = 0; i < textCoverage.size(); ++i)
        {
            textCoverage[i] += glyphCoverage[i];
        }
    }
    QVERIFY(getDifference(render(boxes, 4, page), multiply(textCoverage, boxCoverage)) < 2.0 * ROUNDING);
    QVERIFY(getDifference(render(boxes, 5, page), multiply(circleCoverage, boxCoverage)) < 2.0 * ROUNDING);

    // No mask is allowed: the box of the path and the box of all the glyphs
    limits.maskCount = 0;
    const PDFRasterClips noMasks({ PDFRasterClipNode(), createNode(0, { circle }), [&text]() { PDFRasterClipNode node = text; node.parent = 0; return node; }() }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
    QVERIFY(noMasks.isSimplified());
    double top = 100.0;
    double bottom = 0.0;
    for (const QPointF& point : circle)
    {
        top = std::min(top, point.y());
        bottom = std::max(bottom, point.y());
    }
    QVERIFY(getDifference(render(noMasks, 1, page), Helper::getExactCoverage({ Helper::Area{ { createRectangle(5.0, top, 55.0, bottom) } } }, page)) < 2.0 * ROUNDING);
    QVERIFY(getDifference(render(noMasks, 2, page), Helper::getExactCoverage({ Helper::Area{ { createRectangle(6.0, 14.0, 37.0, 33.0) } } }, page)) < 2.0 * ROUNDING);
}

void RasterClipTest::budgetsAtLimit()
{
    // The first path is counted by its points (4 each), its normalization and its size; at the limit, the second one is over it already. The second path has
    // more points than 4096, so it is a box over the limit.
    const QRect page(0, 0, 60, 60);
    const Polygon first = createCircle(QPointF(30.0, 30.0), 25.0, 50);
    const Polygon second = createCircle(QPointF(30.0, 30.0), 20.0, 5000);
    const PDFRasterShape firstShape = PDFRasterShape::createFill(*createGeometry({ first }), QTransform(), page, true);
    const qint64 work = 4 * 50 + qint64(firstShape.getWork());
    const qint64 size = qint64(firstShape.getDataSize());
    // The nodes, the masks and the data of the paths count too: the root and the first clip with its path
    constexpr qint64 NODE_SIZE = PDFRasterClipLimits::NODE_SIZE;
    constexpr qint64 PATH_SIZE = PDFRasterClipLimits::PATH_SIZE;
    constexpr qint64 MASK_SIZE = PDFRasterClipLimits::MASK_SIZE;
    for (const bool isWork : { true, false })
    {
        for (const qint64 difference : { 0, 1 })
        {
            PDFRasterClipLimits limits;
            (isWork ? limits.work : limits.size) = (isWork ? work : size + 2 * NODE_SIZE + PATH_SIZE) + difference;
            const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { first }), createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
            QCOMPARE(clips.isSimplified(), difference == 0);
        }
    }

    // The normalized outlines without the points. Over it, a rectangle in a complicated clip is a mask, so nothing is intersected with it.
    for (const bool isWork : { true, false })
    {
        for (const qint64 difference : { 0, 1 })
        {
            PDFRasterClipLimits limits;
            (isWork ? limits.normalizationWork : limits.normalizedSize) = (isWork ? qint64(firstShape.getWork()) : size) + difference;
            const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { first }), createNode(1, { createRectangle(20.5, 1.0, 40.0, 59.0) }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
            PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(1.0, 1.0, 59.0, 59.0) }), QTransform(), page, false);
            QCOMPARE(clips.intersect(&shape, 2), difference == 1);
            QVERIFY(!clips.isSimplified());
        }
    }

    // An intersection makes a new outline, its size counts too
    const PDFRasterClips pair({ PDFRasterClipNode(), createNode(0, { first }) }, QTransform(), page);
    const Polygon third = createCircle(QPointF(40.0, 30.0), 25.0, 50);
    PDFRasterShape commonShape = PDFRasterShape::createFill(*createGeometry({ third }), QTransform(), page, true);
    const qint64 thirdSize = qint64(commonShape.getDataSize());
    QVERIFY(pair.intersect(&commonShape, 1));
    for (const qint64 difference : { 0, 1 })
    {
        PDFRasterClipLimits limits;
        limits.size = size + thirdSize + qint64(commonShape.getDataSize()) + 3 * NODE_SIZE + 2 * PATH_SIZE + difference;
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { first }), createNode(1, { third }), createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        QCOMPARE(clips.isSimplified(), difference == 0);

        // It is a normalized one
        limits = PDFRasterClipLimits();
        limits.normalizedSize = size + thirdSize + qint64(commonShape.getDataSize()) + difference;
        const PDFRasterClips normalizedClips({ PDFRasterClipNode(), createNode(0, { first }), createNode(1, { third }), createNode(2, { createRectangle(20.5, 1.0, 40.0, 59.0) }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(1.0, 1.0, 59.0, 59.0) }), QTransform(), page, false);
        QCOMPARE(normalizedClips.intersect(&shape, 3), difference == 1);
    }

    // Nested rectangles have no outline, but their nodes are not for free
    for (const qint64 difference : { 0, 1 })
    {
        std::vector<PDFRasterClipNode> nodes(1);
        for (int i = 0; i < 20; ++i)
        {
            nodes.push_back(createNode(i, { createRectangle(1.0 + 0.1 * i, 1.0, 50.0, 50.0) }));
        }
        nodes.push_back(createNode(0, { second }));
        PDFRasterClipLimits limits;
        limits.size = 21 * NODE_SIZE + difference;
        QCOMPARE(PDFRasterClips(nodes, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits).isSimplified(), difference == 0);
    }

    // A path, which is prepared again for each part, has its data and a mask: the third clip is over the last limit
    for (const qint64 difference : { 0, 1 })
    {
        PDFRasterClipLimits limits;
        limits.size = 0;
        limits.maximumSize = 2 * NODE_SIZE + PATH_SIZE + MASK_SIZE + difference;
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { first }), createNode(1, { createCircle(QPointF(30.0, 30.0), 10.0, 50) }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        QCOMPARE(clips.isSimplified(), difference == 0);
        QCOMPARE(clips.getPreparedCount(), size_t(difference == 0 ? 2 : 3));
    }

    // The limits of the plan (5.7): 512 MB and 1 GB
    QCOMPARE(PDFRasterClipLimits().size, qint64(536870912));
    QCOMPARE(PDFRasterClipLimits().maximumSize, qint64(1073741824));

    // Over the last limit, a clip and a text have the area of the parent, without a node: the root and the first clip fill it
    PDFRasterClipNode innerText;
    innerText.type = Type::Text;
    innerText.parent = 1;
    innerText.glyphs = { PDFRasterGlyph{ createGeometry({ createCircle(QPointF(30.0, 30.0), 5.0, 20) }), QTransform() } };
    for (const qint64 difference : { 0, 1 })
    {
        PDFRasterClipLimits limits;
        limits.maximumSize = size + 2 * NODE_SIZE + PATH_SIZE + difference;
        for (const PDFRasterClipNode& innerNode : { createNode(1, { createCircle(QPointF(30.0, 30.0), 10.0, 50) }), innerText })
        {
            const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { first }), innerNode }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
            QCOMPARE(clips.isSimplified(), difference == 0);
            QCOMPARE(clips.getPreparedCount(), size_t(difference == 0 ? 2 : 3));
            QCOMPARE(render(clips, 2, page) == render(clips, 1, page), difference == 0);
        }
    }

    // A clip inside of another one is the same outline, and so is a large one cut by a rectangle: nothing new is counted
    const Polygon inner = createCircle(QPointF(30.0, 30.0), 10.0, 50);
    {
        PDFRasterClipLimits limits;
        limits.size = size + qint64(PDFRasterShape::createFill(*createGeometry({ inner }), QTransform(), page, true).getDataSize()) + 3 * NODE_SIZE + 2 * PATH_SIZE + 1;
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { first }), createNode(1, { inner }), createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        QVERIFY(!clips.isSimplified());

        limits.size = qint64(PDFRasterShape::createFill(*createGeometry({ second }), QTransform(), page, true).getDataSize()) + 3 * NODE_SIZE + PATH_SIZE + 1;
        const PDFRasterClips cutClips({ PDFRasterClipNode(), createNode(0, { second }), createNode(1, { createRectangle(20.5, 1.0, 40.0, 59.0) }), createNode(0, { createCircle(QPointF(30.0, 30.0), 21.0, 5000) }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        QVERIFY(!cutClips.isSimplified());
    }

    // A path with a wrong number hides everything also over the limits
    {
        PDFRasterClipLimits limits;
        limits.size = 0;
        Polygon wrong = inner;
        wrong[3].setX(std::numeric_limits<double>::infinity());
        const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { wrong }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        QVERIFY(clips.getBounds(1).isEmpty());
    }

    // A glyph of too many points is replaced by its box over the limits, but not one out of the page: nothing visible is simplified, the text is the same
    for (const bool isInPage : { true, false })
    {
        PDFRasterClipLimits limits;
        limits.size = 0;
        PDFRasterClipNode visibleText;
        visibleText.type = Type::Text;
        visibleText.glyphs = { PDFRasterGlyph{ createGeometry({ createCircle(QPointF(15.0, 15.0), 5.0, 20) }), QTransform() } };
        PDFRasterClipNode otherText = visibleText;
        otherText.glyphs.push_back(PDFRasterGlyph{ createGeometry({ createCircle(QPointF(isInPage ? 40.0 : 100.0, 40.0), 10.0, 5000) }), QTransform() });
        const PDFRasterClips clips({ PDFRasterClipNode(), visibleText, otherText }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        QCOMPARE(clips.isSimplified(), isInPage);
        QCOMPARE(clips.getBounds(1), QRect(10, 10, 10, 10));
        QCOMPARE(clips.getBounds(2), isInPage ? QRect(10, 10, 40, 40) : QRect(10, 10, 10, 10));
        QCOMPARE(render(clips, 2, page) == render(clips, 1, page), !isInPage);
    }

    // The glyphs share an outline, so it is counted once: 4 units for each glyph and one outline. Each kept shape has its size.
    const PDFRasterGeometryPointer glyph = createGeometry({ createCircle(QPointF(0.0, 0.0), 2.0, 20) });
    const PDFRasterShape glyphShape = PDFRasterShape::createFill(*glyph, QTransform::fromTranslate(10.0, 10.0), page, false);
    PDFRasterClipNode text;
    text.type = Type::Text;
    for (int i = 0; i < 10; ++i)
    {
        text.glyphs.push_back(PDFRasterGlyph{ glyph, QTransform::fromTranslate(5.0 + 5.0 * i, 10.0) });
    }
    for (const bool isWork : { true, false })
    {
        for (const qint64 difference : { 0, 1 })
        {
            PDFRasterClipLimits limits;
            (isWork ? limits.work : limits.size) = (isWork ? 10 * 4 + qint64(glyphShape.getWork()) : 10 * qint64(sizeof(PDFRasterShape)) + qint64(glyphShape.getDataSize()) + 2 * NODE_SIZE + MASK_SIZE) + difference;
            const PDFRasterClips clips({ PDFRasterClipNode(), text, createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
            QCOMPARE(clips.isSimplified(), difference == 0);

            // Its normalization counts as that of a path: a rectangle in the next path is a mask then
            limits = PDFRasterClipLimits();
            (isWork ? limits.normalizationWork : limits.normalizedSize) = qint64(isWork ? glyphShape.getWork() + firstShape.getWork() : glyphShape.getDataSize() + firstShape.getDataSize()) + difference;
            const PDFRasterClips normalizedClips({ PDFRasterClipNode(), text, createNode(0, { first }), createNode(2, { createRectangle(20.5, 1.0, 40.0, 59.0) }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
            PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ createRectangle(1.0, 1.0, 59.0, 59.0) }), QTransform(), page, false);
            QCOMPARE(normalizedClips.intersect(&shape, 3), difference == 1);

            // Normalized by cells, each of them has its own outline: 20 edges with 6 units, each of them in one cell with 2 units
            if (isWork)
            {
                limits = PDFRasterClipLimits();
                limits.work = 10 * (4 + 20 * (6 + 2)) + difference;
                limits.normalizationWork = 0;
                const PDFRasterClips cellClips({ PDFRasterClipNode(), text, createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
                QCOMPARE(cellClips.isSimplified(), difference == 0);

                // The first glyph is over the limit of the normalization: the others are normalized by cells, although the outline is there already
                limits.work = 10 * 4 + qint64(glyphShape.getWork()) + 9 * 20 * (6 + 2) + difference;
                limits.normalizationWork = qint64(glyphShape.getWork());
                const PDFRasterClips mixedClips({ PDFRasterClipNode(), text, createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
                QCOMPARE(mixedClips.isSimplified(), difference == 0);
            }
        }
    }

    // Normalized by cells, the glyphs do not share anything: each of them has at least its 20 edges in the memory
    {
        PDFRasterClipLimits limits;
        limits.normalizationWork = 0;
        limits.size = 10 * qint64(sizeof(PDFRasterShape)) + 10 * 20 * 7 * qint64(sizeof(double)) + 2 * NODE_SIZE + MASK_SIZE;
        QVERIFY(PDFRasterClips({ PDFRasterClipNode(), text, createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits).isSimplified());
    }

    // A glyph much larger than the page is cut by it, so it is not shared either
    PDFRasterClipNode largeText = text;
    largeText.glyphs = { PDFRasterGlyph{ glyph, QTransform::fromScale(1000.0, 1000.0) } };
    const qint64 largeSize = qint64(sizeof(PDFRasterShape)) + qint64(PDFRasterShape::createFill(*glyph, QTransform::fromScale(1000.0, 1000.0), page, false).getDataSize());
    for (const qint64 difference : { 0, 1 })
    {
        PDFRasterClipLimits limits;
        limits.size = largeSize + 2 * NODE_SIZE + MASK_SIZE + difference;
        QCOMPARE(PDFRasterClips({ PDFRasterClipNode(), largeText, createNode(0, { second }) }, QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits).isSimplified(), difference == 0);
    }
}

void RasterClipTest::masksAtLimit()
{
    // Nested texts are always masks. The 33rd one is replaced by its box, and so is the 34th one: both boxes are one rectangle. Each text covers a half of
    // the pixels in the column 4, whole pixels to the column 15, and it has a glyph out of the common area.
    const QRect page(0, 0, 40, 20);
    std::vector<PDFRasterClipNode> nodes(1);
    const PDFRasterGeometryPointer rectangle = createGeometry({ createRectangle(4.5, 2.0, 16.0, 18.0) });
    for (int i = 0; i < 34; ++i)
    {
        PDFRasterClipNode text;
        text.type = Type::Text;
        text.parent = i;
        text.glyphs = { PDFRasterGlyph{ rectangle, i == 33 ? QTransform::fromTranslate(0.0, 1.0) : QTransform() }, PDFRasterGlyph{ createGeometry({ createRectangle(20.25, 2.0, 30.0, 18.0) }), QTransform::fromTranslate(0.0, i == 0 ? 100.0 : (i == 33 ? 1.0 : 0.0)) } };
        nodes.push_back(text);
    }
    for (const int count : { 32, 33, 34 })
    {
        const PDFRasterClips clips(std::vector<PDFRasterClipNode>(nodes.cbegin(), nodes.cbegin() + count + 1), QTransform(), page);
        QCOMPARE(clips.isSimplified(), count > 32);
        const std::vector<double> values = render(clips, count, page);
        auto get = [&values](int x, int y) { return values[size_t(y * 40 + x)]; };
        // The box begins at 4.5 too, so it is one more half: 2^-33 for one box or both of them
        QVERIFY(std::abs(get(4, 5) / std::ldexp(1.0, count == 32 ? -32 : -33) - 1.0) < 1e-3);
        QCOMPARE(get(10, 5), 1.0);
        QCOMPARE(get(10, 2), count == 34 ? 0.0 : 1.0);
        QCOMPARE(get(17, 5), 0.0);
        QCOMPARE(get(25, 5), 0.0);
        QCOMPARE(clips.getBounds(count).top(), count == 34 ? 3 : 2);
    }

    // Boxes and rectangles are not counted, and another limit
    for (const int maskCount : { 0, 1, 2 })
    {
        PDFRasterClipLimits limits;
        limits.maskCount = maskCount;
        const PDFRasterClips clips(std::vector<PDFRasterClipNode>(nodes.cbegin(), nodes.cbegin() + 3), QTransform(), page, PDFRasterClips::Mode::Everything, nullptr, limits);
        QCOMPARE(clips.isSimplified(), maskCount < 2);
        const std::vector<double> values = render(clips, 2, page);
        QVERIFY(std::abs(values[size_t(5 * 40 + 4)] - (maskCount == 0 ? 0.5 : 0.25)) < 1e-5);
        QCOMPARE(values[size_t(5 * 40 + 10)], 1.0);
    }
}

void RasterClipTest::rememberedMasks()
{
    // Clips of texts in each other in a random order, in different parts of the page and of two objects by one workspace: the same bits as each of them with a
    // new workspace, whatever is remembered
    std::mt19937 generator(Helper::getSeed(47));
    const PDFRasterGeometryPointer glyph = createGeometry({ createCircle(QPointF(0.0, 0.0), 9.0, 30) });
    std::array<std::vector<PDFRasterClipNode>, 2> nodes = { std::vector<PDFRasterClipNode>(1), std::vector<PDFRasterClipNode>(1) };
    std::uniform_real_distribution<double> position(8.0, 12.0);
    for (std::vector<PDFRasterClipNode>& list : nodes)
    {
        for (int i = 0; i < 20; ++i)
        {
            PDFRasterClipNode text;
            text.type = Type::Text;
            // Mostly a chain with some branches
            text.parent = i % 5 == 4 ? i / 2 : i;
            text.glyphs = { PDFRasterGlyph{ glyph, QTransform::fromTranslate(position(generator), position(generator)) }, PDFRasterGlyph{ glyph, QTransform::fromTranslate(position(generator), 6.0 + position(generator)) } };
            list.push_back(text);
        }
        list.push_back(createNode(7, { createCircle(QPointF(9.0, 11.0), 8.0, 25) }));
    }
    const PDFRasterClips first(nodes[0], QTransform(), PAGE);
    const PDFRasterClips second(nodes[1], QTransform(), PAGE);

    PDFRasterShape::Workspace workspace;
    for (int i = 0; i < 2000; ++i)
    {
        const PDFRasterClips& clips = generator() % 4 == 0 ? second : first;
        const int clip = int(generator() % 22);
        const QRect area = generator() % 3 == 0 ? QRect(0, 0, 16, 16) : (generator() % 2 == 0 ? PAGE : QRect(16, 4, 4, 11));
        auto getCoverage = [&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(clip, plane, usedWorkspace); };
        const RasterCoverageImage image = Helper::render(getCoverage, area, workspace, i % 7 == 0 ? 16 : 0);
        PDFRasterShape::Workspace newWorkspace;
        const RasterCoverageImage expected = Helper::render(getCoverage, area, newWorkspace);
        QVERIFY(image.fill == expected.fill && image.values == expected.values);
    }

    // Each mask is computed once, when the clips of a chain are drawn one after another
    const PDFRasterClips chain(std::vector<PDFRasterClipNode>(nodes[0].cbegin(), nodes[0].cbegin() + 5), QTransform(), PAGE);
    auto getWork = [&](int clip, PDFRasterShape::Workspace& usedWorkspace)
    {
        Helper::render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& innerWorkspace) { return chain.getCoverage(clip, plane, innerWorkspace); }, PAGE, usedWorkspace);
        return usedWorkspace.takeWork();
    };
    PDFRasterShape::Workspace chainWorkspace;
    quint64 sum = 0;
    for (int clip = 1; clip < 5; ++clip)
    {
        sum += getWork(clip, chainWorkspace);
        PDFRasterShape::Workspace newWorkspace;
        QCOMPARE(getWork(clip, newWorkspace), sum);
        QCOMPARE(getWork(clip, chainWorkspace), quint64(0));
    }
    QVERIFY(sum > 0);
}

void RasterClipTest::canceledPreparation()
{
    // The control is asked for each node, whose parent is visible, and in a text for each 256 glyphs. It is final.
    PDFRasterClipNode text;
    text.type = Type::Text;
    text.parent = 1;
    text.glyphs.resize(600, PDFRasterGlyph{ createGeometry({ createRectangle(0.0, 0.0, 9.0, 9.0) }), QTransform() });
    const std::vector<PDFRasterClipNode> nodes = { PDFRasterClipNode(), createNode(0, { createRectangle(1.0, 1.0, 9.0, 9.0) }), createNode(1, { createRectangle(1.0, 1.0, 2.0, 2.0) }), createNode(0, { createRectangle(30.0, 1.0, 40.0, 2.0) }),
                                                   createNode(3, { createRectangle(1.0, 1.0, 2.0, 2.0) }), text, createNode(0, { createRectangle(1.0, 1.0, 5.0, 5.0) }) };
    const RasterClipTestControl free(0);
    const PDFRasterClips all(nodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, &free);
    QCOMPARE(free.getCount(), 7);
    QVERIFY(!all.isCanceled());
    QCOMPARE(all.getPreparedCount(), size_t(5));
    for (int question = 1; question < 8; ++question)
    {
        const RasterClipTestControl control(question);
        const PDFRasterClips clips(nodes, QTransform(), PAGE, PDFRasterClips::Mode::Everything, &control);
        QVERIFY(clips.isCanceled());
        QCOMPARE(control.getCount(), question);
        QVERIFY(clips.getBounds(6).isEmpty());
        QCOMPARE(clips.getBounds(1).isEmpty(), question == 1);
        QCOMPARE(clips.getBounds(0), PAGE);
    }
}

void RasterClipTest::canceledCoverage()
{
    // Three masks: the control is asked before each of them, only if they are not remembered
    const PDFRasterGeometryPointer glyph = createGeometry({ createCircle(QPointF(10.0, 10.0), 9.0, 30) });
    std::vector<PDFRasterClipNode> nodes(1);
    for (int i = 0; i < 3; ++i)
    {
        PDFRasterClipNode text;
        text.type = Type::Text;
        text.parent = i;
        text.glyphs = { PDFRasterGlyph{ glyph, QTransform() } };
        nodes.push_back(text);
    }
    nodes.push_back(createNode(0, { createCircle(QPointF(10.0, 10.0), 9.0, 30) }));
    const PDFRasterClips clips(nodes, QTransform(), PAGE);
    const std::vector<double> expected = render(clips, 3);
    for (int question = 1; question < 5; ++question)
    {
        PDFRasterShape::Workspace workspace;
        QVERIFY(!workspace.takeCanceled());
        const RasterClipTestControl control(question);
        const RasterCoverageImage image = Helper::render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(3, plane, usedWorkspace, &control); }, PAGE, workspace);
        QCOMPARE(control.getCount(), std::min(question, 3));
        QCOMPARE(workspace.takeCanceled(), question < 4);
        QVERIFY(!workspace.takeCanceled());
        QCOMPARE(image.fill == PDFRasterFill::Empty, question < 4);
        // Nothing of the canceled one is remembered
        const RasterClipTestControl free(0);
        const RasterCoverageImage next = Helper::render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(3, plane, usedWorkspace, &free); }, PAGE, workspace);
        QCOMPARE(free.getCount(), question < 4 ? 3 : 0);
        QCOMPARE(std::vector<double>(next.values.cbegin(), next.values.cend()), expected);
        // Another clip between them
        Helper::render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(1, plane, usedWorkspace, &free); }, PAGE, workspace);
        QCOMPARE(free.getCount(), question < 4 ? 4 : 1);
        QCOMPARE(render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(4, plane, usedWorkspace, &free); }), render(clips, 4));
        QCOMPARE(free.getCount(), question < 4 ? 4 : 1);
    }

    // One mask with four glyphs, one of them is out of the drawn part: the control is asked for the mask and for each glyph in the part
    PDFRasterClipNode text;
    text.type = Type::Text;
    for (const double position : { 0.0, 1.0, 2.0, 100.0 })
    {
        text.glyphs.push_back(PDFRasterGlyph{ createGeometry({ createCircle(QPointF(8.0, 8.0), 4.0, 20) }), QTransform::fromTranslate(position, 0.0) });
    }
    const PDFRasterClips textClips({ PDFRasterClipNode(), text }, QTransform(), QRect(0, 0, 200, 20));
    PDFRasterShape::Workspace textWorkspace;
    for (int question = 1; question < 6; ++question)
    {
        const RasterClipTestControl textControl(question);
        auto getCoverage = [&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return textClips.getCoverage(1, plane, usedWorkspace, &textControl); };
        const RasterCoverageImage image = Helper::render(getCoverage, PAGE, textWorkspace);
        QCOMPARE(textControl.getCount(), std::min(question, 4));
        QCOMPARE(textWorkspace.takeCanceled(), question < 5);
        QCOMPARE(image.fill == PDFRasterFill::Empty, question < 5);
        if (question == 5)
        {
            QCOMPARE(std::vector<double>(image.values.cbegin(), image.values.cend()), render(textClips, 1));
        }
    }

    // The product of the first mask is remembered, and the drawing of the third one is canceled after the second one: the product is not that of the first one
    PDFRasterShape::Workspace workspace;
    auto draw = [&](int clip, const PDFOperationControl* control)
    {
        const RasterCoverageImage image = Helper::render([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(clip, plane, usedWorkspace, control); }, PAGE, workspace);
        return std::vector<double>(image.values.cbegin(), image.values.cend());
    };
    const RasterClipTestControl control(2);
    QCOMPARE(draw(1, nullptr), render(clips, 1));
    draw(3, &control);
    QVERIFY(workspace.takeCanceled());
    QCOMPARE(draw(1, nullptr), render(clips, 1));
}

void RasterClipTest::largeOutlineInRectangle()
{
    // An outline with too many crossings is cut, when it is drawn
    std::mt19937 generator(31);
    const auto createScribble = [&generator](const QRectF& area)
    {
        Polygon polygon;
        for (int i = 0; i < 420; ++i)
        {
            polygon.emplace_back(area.left() + area.width() * (generator() % 1025) / 1024.0, area.top() + area.height() * (generator() % 1025) / 1024.0);
        }
        return polygon;
    };

    // It has no common area with the rectangle, although both are in the same pixels
    Polygon scribble = createScribble(QRectF(1.0, 5.0, 9.0, 10.0));
    scribble.emplace_back(10.3, 10.0);
    PDFRasterShape shape = PDFRasterShape::createFill(*createGeometry({ scribble }), QTransform(), PAGE, false);
    QVERIFY(!shape.isNormalized());
    QCOMPARE(shape.getBounds().right(), 10);
    const PDFRasterClips clips({ PDFRasterClipNode(), createNode(0, { createRectangle(10.6, 2.0, 15.0, 18.0) }) }, QTransform(), PAGE);
    QVERIFY(clips.intersect(&shape, 1));
    QVERIFY(shape.isEmpty());

    // Bands over more cells, cut inside of a cell in the middle of a pixel: the side of the cut is closed there. The scribble is beside them. The first outline has no index of its
    // cells, the second one, that of a clip, has it.
    const QRect page(0, 0, 300, 128);
    std::vector<Polygon> bands;
    for (int i = 0; i < 12; ++i)
    {
        bands.push_back(createRectangle(5.0, 10.0 * i + 2.0, 290.0, 10.0 * i + 7.0));
        bands.push_back({ QPointF(20.0, 10.0 * i + 1.0), QPointF(280.0, 10.0 * i + 8.0), QPointF(20.0, 10.0 * i + 8.0) });
    }
    std::vector<Polygon> polygons = bands;
    polygons.push_back(createScribble(QRectF(150.0, 20.0, 100.0, 60.0)));
    const QRect area(0, 0, 140, 110);
    for (const QRectF& box : { QRectF(30.25, 14.5, 30.25, 84.75), QRectF(-20.0, -5.0, 80.5, 104.75), QRectF(3.0, 1.5, 130.5, 62.25) })
    {
        const Polygon rectangle = createRectangle(box.left(), box.top(), box.right(), box.bottom());
        const std::vector<double> expected = Helper::getExactCoverage({ Helper::Area{ bands, Qt::WindingFill }, Helper::Area{ { rectangle }, Qt::WindingFill } }, area);
        shape = PDFRasterShape::createFill(*createGeometry(polygons), QTransform(), page, false);
        QVERIFY(!shape.isNormalized());
        const PDFRasterClips rectangleClips({ PDFRasterClipNode(), createNode(0, { rectangle }), createNode(1, polygons) }, QTransform(), page);
        QVERIFY(rectangleClips.intersect(&shape, 1));
        QVERIFY(getDifference(render(shape, area), expected) < MANY_EDGES_ROUNDING);
        QVERIFY(getDifference(render(rectangleClips, 2, area), expected) < MANY_EDGES_ROUNDING);
    }
}

QTEST_GUILESS_MAIN(RasterClipTest)

#include "tst_rastercliptest.moc"
