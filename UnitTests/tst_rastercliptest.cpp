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

#include "pdfgraphicskernelmemory.h"
#include "pdfpathboolean.h"
#include "pdfrastercoverage.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <random>

using namespace pdf;

class RasterClipTest : public QObject
{
    Q_OBJECT

private slots:
    void sharedEdges_data();
    void sharedEdges();
    void nestedClips();
    void nothingVisible();
    void textClip();

private:
    using Type = PDFRasterClipNode::Type;
    using Element = PDFRasterGeometry::Element;
    using Polygon = std::vector<QPointF>;

    static constexpr QRect PAGE = QRect(0, 0, 20, 20);

    /// Rounding of the coverage (PDFRasterShape) and of the grid of Clipper2, 1/65536 pixel, with more edges in a pixel
    static constexpr double ROUNDING = 1.0 / 20000.0;

    static PDFRasterGeometryPointer createGeometry(const std::vector<Polygon>& polygons, Qt::FillRule fillRule = Qt::WindingFill);
    static PDFRasterClipNode createNode(int parent, const std::vector<Polygon>& polygons, Qt::FillRule fillRule = Qt::WindingFill);
    static Polygon createRectangle(double left, double top, double right, double bottom);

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
    PDFRasterGeometry geometry;
    geometry.fillRule = fillRule;
    for (const Polygon& polygon : polygons)
    {
        for (const QPointF& point : polygon)
        {
            geometry.elements.push_back(&point == &polygon.front() ? Element::Move : Element::Line);
            geometry.points.push_back(point);
        }
        geometry.elements.push_back(Element::Close);
    }
    return std::make_shared<const PDFRasterGeometry>(std::move(geometry));
}

PDFRasterClipNode RasterClipTest::createNode(int parent, const std::vector<Polygon>& polygons, Qt::FillRule fillRule)
{
    PDFRasterClipNode node;
    node.type = Type::Path;
    node.parent = parent;
    node.path = createGeometry(polygons, fillRule);
    return node;
}

RasterClipTest::Polygon RasterClipTest::createRectangle(double left, double top, double right, double bottom)
{
    return { QPointF(left, top), QPointF(right, top), QPointF(right, bottom), QPointF(left, bottom) };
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
    PDFGraphicsKernelMemory memory;
    PDFRasterPlane plane;
    plane.area = area;
    plane.rowLength = PDFGraphicsKernelMemory::getRowLength(area.width(), 4);
    const size_t count = size_t(plane.rowLength) * size_t(area.height());
    memory.allocate(count * sizeof(float));
    plane.data = memory.takeFloats(count);
    std::fill(plane.data, plane.data + count, -7.0f);

    PDFRasterShape::Workspace workspace;
    const PDFRasterFill fill = getCoverage(plane, workspace);
    std::vector<double> values;
    for (int y = area.top(); y <= area.bottom(); ++y)
    {
        for (int x = 0; x < area.width(); ++x)
        {
            values.push_back(fill == PDFRasterFill::Partial ? plane.getRow(y)[x] : (fill == PDFRasterFill::Full ? 1.0 : 0.0));
        }
    }
    return values;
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

QTEST_GUILESS_MAIN(RasterClipTest)

#include "tst_rastercliptest.moc"
