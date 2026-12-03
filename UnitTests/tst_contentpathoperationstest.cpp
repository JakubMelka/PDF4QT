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

// Edit Content, stage E3, the core (zadani_jadro.md 4.13): the operations with paths - the geometry
// (pdfcontentpathoperations.*), the command PathOperation and the color of the eyedropper (pdfcontentcommands_paths.*).
// The rows are the ones the heads of those two headers name.
//
// A result is compared as a region, never by the order of its segments (that is Qt's): its area is the number of the
// centers of the cells of a grid of 1/8 pt, which lie inside of it by its own fill rule, times the area of a cell -
// exact for the rectangles of integer corners of the rows, whose edges never pass through a center - and single points
// are tested inside or outside. The test decides "inside" itself: the winding number of the point (curves divided into
// 64 lines), even-odd = an odd winding number, nonzero = a winding number other than 0 (ISO 32000-2, 8.5.3.3).

#include "contenttestdocuments.h"

#include "pdfcontentcommands.h"
#include "pdfcontentcommands_paths.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentjson.h"
#include "pdfcontentpathoperations.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentstructure.h"
#include "pdfcontentundostack.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonObject>

#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

using namespace pdf;

using Documents = pdftest::ContentTestDocuments;
using Key = PDFContentContainerKey;
using Kind = PDFContentNodeKind;
using Operation = PDFContentPathOperations::Operation;
using Operations = PDFContentPathOperations;

/// The regions of the rows: paths written by hand and the test of the inside of a point
class ContentPathOperationsTestHelper
{
public:
    ContentPathOperationsTestHelper() = delete;

    /// The side of a cell of the grid of the area
    static constexpr qreal CELL = 0.125;

    /// The closed square (x0, y0) - (x1, y1) as m, three l, h (counterclockwise for x0 < x1, y0 < y1)
    static void addSquare(PDFContentPath* path, qreal x0, qreal y0, qreal x1, qreal y1)
    {
        path->moveTo(QPointF(x0, y0));
        path->lineTo(QPointF(x1, y0));
        path->lineTo(QPointF(x1, y1));
        path->lineTo(QPointF(x0, y1));
        path->close();
    }

    static PDFContentPathRegion square(qreal x0, qreal y0, qreal x1, qreal y1, bool isEvenOdd = false)
    {
        PDFContentPathRegion region;
        addSquare(&region.path, x0, y0, x1, y1);
        region.isEvenOdd = isEvenOdd;
        return region;
    }

    /// The ring of the row evenOddOperand: the square (0, 0) - (10, 10) and the square (2, 2) - (8, 8) inside of it,
    /// the same direction
    static PDFContentPathRegion ring(bool isEvenOdd)
    {
        PDFContentPathRegion region;
        addSquare(&region.path, 0, 0, 10, 10);
        addSquare(&region.path, 2, 2, 8, 8);
        region.isEvenOdd = isEvenOdd;
        return region;
    }

    /// A circle by four Bezier curves with the constant 0.5522847498 (the written form of an ellipse of
    /// pdfcontentshapes.h, contract 6), counterclockwise from the right
    static PDFContentPathRegion circle(QPointF center, qreal radius)
    {
        const qreal k = 0.5522847498 * radius;
        const qreal x = center.x();
        const qreal y = center.y();
        PDFContentPathRegion region;
        region.path.moveTo(QPointF(x + radius, y));
        region.path.curveTo(QPointF(x + radius, y + k), QPointF(x + k, y + radius), QPointF(x, y + radius));
        region.path.curveTo(QPointF(x - k, y + radius), QPointF(x - radius, y + k), QPointF(x - radius, y));
        region.path.curveTo(QPointF(x - radius, y - k), QPointF(x - k, y - radius), QPointF(x, y - radius));
        region.path.curveTo(QPointF(x + k, y - radius), QPointF(x + radius, y - k), QPointF(x + radius, y));
        region.path.close();
        return region;
    }

    /// A wave of \p count curves, each 80 wide and 60 high in its control points (QPathSegments::addPath divides it
    /// into min(64, 80 x 2 x 3.14 / 6) - 1 = 63 lines), closed below by two lines and the closing line: 63 x count + 3
    /// lines, one subpath
    static PDFContentPathRegion wave(int count)
    {
        PDFContentPathRegion region;
        region.path.moveTo(QPointF(0, 0));
        for (int i = 0; i < count; ++i)
        {
            const qreal x = 80.0 * i;
            region.path.curveTo(QPointF(x + 20, 60), QPointF(x + 60, 60), QPointF(x + 80, 0));
        }
        region.path.lineTo(QPointF(80.0 * count, -100));
        region.path.lineTo(QPointF(0, -100));
        region.path.close();
        return region;
    }

    /// Two zigzags of \p count (even) edges as two subpaths of one operand: the first from (0, 0) up and down to
    /// (500, 0), the edges spanning the height 500, closed by (500, -10), (0, -10); the second the same mirrored by
    /// the diagonal x = y. Every edge of one crosses every edge of the other, except the two edges from (0, 0), which
    /// share that point: count x count - 1 crossings; 2 x (count + 3) lines (no crossing elsewhere: the closing lines
    /// lie outside of the square of the zigzags)
    static PDFContentPathRegion zigzags(int count)
    {
        PDFContentPathRegion region;
        for (const bool isMirrored : { false, true })
        {
            const auto map = [isMirrored](qreal x, qreal y) { return isMirrored ? QPointF(y, x) : QPointF(x, y); };
            region.path.moveTo(map(0, -10));
            region.path.lineTo(map(0, 0));
            for (int i = 1; i <= count; ++i)
            {
                region.path.lineTo(map(500.0 * i / count, (i % 2) ? 500.0 : 0.0));
            }
            region.path.lineTo(map(500, -10));
            region.path.close();
        }
        return region;
    }

    /// \p count thin stripes along the diagonal (each two long curves bent a little and two short lines) side by side
    /// without a crossing: every curve is 63 long lines, which overlap the lines of all other stripes in both axes
    static PDFContentPathRegion hatch(int count)
    {
        PDFContentPathRegion region;
        for (int i = 0; i < count; ++i)
        {
            const QPointF p0(i * 0.5, 0);
            const QPointF p1(i * 0.5 + 100000, 100000);
            region.path.moveTo(p0);
            region.path.curveTo(p0 + QPointF(30000, 30001), p0 + QPointF(60000, 60001), p1);
            region.path.lineTo(p1 + QPointF(0.2, 0));
            region.path.curveTo(p0 + QPointF(60000.2, 60001), p0 + QPointF(30000.2, 30001), p0 + QPointF(0.2, 0));
            region.path.close();
        }
        return region;
    }

    /// A square of the side 10 far to the right (x from 1 000 000 + 20 i), whose bounds meet no other operand of the
    /// rows of the work (Qt joins such operands without dividing them into lines: the rows run fast)
    static PDFContentPathRegion farSquare(int i) { return square(1000000 + 20 * i, 0, 1000010 + 20 * i, 10); }

    /// The triangle (x0, y0), (x1, y0), (x0, y1): an operand, which is no rectangle (QPathClipper has shortcuts for a
    /// rectangle operand of Intersect)
    static PDFContentPathRegion triangle(qreal x0, qreal y0, qreal x1, qreal y1)
    {
        PDFContentPathRegion region;
        region.path.moveTo(QPointF(x0, y0));
        region.path.lineTo(QPointF(x1, y0));
        region.path.lineTo(QPointF(x0, y1));
        region.path.close();
        return region;
    }

    /// One zigzag of \p count (even) edges as an operand: from (0, -10) to (0, 0), then up and down to (500, 0), the
    /// edges spanning the height 500, closed by (500, -10); \p isMirrored: mirrored by the diagonal x = y. The two
    /// cross count x count - 1 times (every edge of one every edge of the other, except the two edges from (0, 0),
    /// which share that point); count + 3 lines each
    static PDFContentPathRegion zigzag(int count, bool isMirrored)
    {
        const auto map = [isMirrored](qreal x, qreal y) { return isMirrored ? QPointF(y, x) : QPointF(x, y); };
        PDFContentPathRegion region;
        region.path.moveTo(map(0, -10));
        region.path.lineTo(map(0, 0));
        for (int i = 1; i <= count; ++i)
        {
            region.path.lineTo(map(500.0 * i / count, (i % 2) ? 500.0 : 0.0));
        }
        region.path.lineTo(map(500, -10));
        region.path.close();
        return region;
    }

    /// The faces stacked along y (the costliest input of the clipper per unit of the estimate): a polygon from (-100, 0)
    /// to (25, 0), then \p count S curves stacked upward, each 64 high, its control points x = 25, 125, -25, 75 (the
    /// next one mirrored: 75, -25, 125, 25), so each is 150 wide in its control points - 63 lines (QPathSegments::
    /// addPath) - and crosses the line x = 50 three times, at none of the points of its lines (it passes x = 50 at
    /// t = 1 / 2, and the lines end at t = i / 63); then back to (-100, 64 count) and closed. And the rectangle x 50
    /// ... 200, y -10 ... 64 count + 10. Lines 63 count + 3 + 4, crossings 3 count, subpaths 2; count even (the last
    /// curve ends at x = 25, so the line back crosses nothing).
    static std::vector<PDFContentPathRegion> stackedFaces(int count)
    {
        PDFContentPathRegion wave;
        const qreal top = 64.0 * count;
        wave.path.moveTo(QPointF(-100, 0));
        wave.path.lineTo(QPointF(25, 0));
        for (int i = 0; i < count; ++i)
        {
            const qreal y = 64.0 * i;
            const qreal sign = (i % 2) ? -1.0 : 1.0;
            wave.path.curveTo(QPointF(50 + 75 * sign, y + 64.0 / 3.0), QPointF(50 - 75 * sign, y + 128.0 / 3.0), QPointF(50 + 25 * sign, y + 64));
        }
        wave.path.lineTo(QPointF(-100, top));
        wave.path.close();

        PDFContentPathRegion rectangle;
        addSquare(&rectangle.path, 50, -10, 200, top + 10);
        return { wave, rectangle };
    }

    /// The closed polygons of a path: curves divided into 64 lines; a segment after a Close begins at the start of
    /// the closed subpath
    static std::vector<std::vector<QPointF>> getPolygons(const PDFContentPath& path)
    {
        std::vector<std::vector<QPointF>> polygons;
        QPointF start;
        bool isOpen = false;
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            switch (segment.type)
            {
                case PDFContentPath::SegmentType::MoveTo:
                    polygons.push_back({ segment.points[0] });
                    start = segment.points[0];
                    isOpen = true;
                    break;

                case PDFContentPath::SegmentType::LineTo:
                    if (!isOpen)
                    {
                        polygons.push_back({ start });
                        isOpen = true;
                    }
                    polygons.back().push_back(segment.points[0]);
                    break;

                case PDFContentPath::SegmentType::CurveTo:
                {
                    if (!isOpen)
                    {
                        polygons.push_back({ start });
                        isOpen = true;
                    }
                    const QPointF p0 = polygons.back().back();
                    for (int i = 1; i <= 64; ++i)
                    {
                        const qreal t = qreal(i) / 64.0;
                        const qreal u = 1.0 - t;
                        polygons.back().push_back(u * u * u * p0 + 3 * u * u * t * segment.points[0] + 3 * u * t * t * segment.points[1] + t * t * t * segment.points[2]);
                    }
                    break;
                }

                case PDFContentPath::SegmentType::Close:
                    isOpen = false;
                    break;
            }
        }
        return polygons;
    }

    /// The winding number of the point (every polygon closed)
    static int getWindingNumber(const std::vector<std::vector<QPointF>>& polygons, QPointF point)
    {
        int winding = 0;
        for (const std::vector<QPointF>& polygon : polygons)
        {
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const QPointF a = polygon[i];
                const QPointF b = polygon[(i + 1) % polygon.size()];
                const qreal side = (b.x() - a.x()) * (point.y() - a.y()) - (point.x() - a.x()) * (b.y() - a.y());
                if (a.y() <= point.y())
                {
                    if (b.y() > point.y() && side > 0)
                    {
                        ++winding;
                    }
                }
                else if (b.y() <= point.y() && side < 0)
                {
                    --winding;
                }
            }
        }
        return winding;
    }

    static bool isInside(const std::vector<std::vector<QPointF>>& polygons, bool isEvenOdd, QPointF point)
    {
        const int winding = getWindingNumber(polygons, point);
        return isEvenOdd ? (winding % 2 != 0) : (winding != 0);
    }

    static bool isInside(const PDFContentPathRegion& region, QPointF point)
    {
        return isInside(getPolygons(region.path), region.isEvenOdd, point);
    }

    /// The area of the region: the centers of the cells of CELL inside of it (the grid starts at an integer)
    static qreal getArea(const PDFContentPathRegion& region)
    {
        const std::vector<std::vector<QPointF>> polygons = getPolygons(region.path);
        QRectF bounds;
        for (const std::vector<QPointF>& polygon : polygons)
        {
            for (const QPointF& point : polygon)
            {
                bounds = bounds.united(QRectF(point, QSizeF(0.0, 0.0)).adjusted(-0.001, -0.001, 0.001, 0.001));
            }
        }

        const qreal left = std::floor(bounds.left());
        const qreal bottom = std::floor(bounds.top());
        const int columns = int(std::ceil((std::ceil(bounds.right()) - left) / CELL));
        const int rows = int(std::ceil((std::ceil(bounds.bottom()) - bottom) / CELL));
        qint64 count = 0;
        for (int row = 0; row < rows; ++row)
        {
            for (int column = 0; column < columns; ++column)
            {
                const QPointF center(left + (column + 0.5) * CELL, bottom + (row + 0.5) * CELL);
                if (isInside(polygons, region.isEvenOdd, center))
                {
                    ++count;
                }
            }
        }
        return qreal(count) * CELL * CELL;
    }

    /// The number of the subpaths (MoveTo segments)
    static int getSubpathCount(const PDFContentPath& path)
    {
        int count = 0;
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            if (segment.type == PDFContentPath::SegmentType::MoveTo)
            {
                ++count;
            }
        }
        return count;
    }

    /// The region of a Path node in the default space of its container: its path under its override and its state
    /// (E = the matrix of the override x the CTM), the rule of its fill (an outline only: nonzero)
    static PDFContentPathRegion getNodeRegion(const PDFContentNodePointer& node)
    {
        PDFContentPathRegion region;
        if (!node || !node->getState())
        {
            return region;
        }
        const PDFContentNode::Data& data = node->getData();
        const QTransform overrideMatrix = data.override ? data.override->transform : QTransform();
        region.path = data.path.transformed(overrideMatrix * node->getState()->getCurrentTransformationMatrix());
        region.isEvenOdd = data.paint.fill && data.paint.fillEvenOdd;
        return region;
    }
};

using Helper = ContentPathOperationsTestHelper;

/// A session over a document of the test
class ContentPathOperationsFixture : public pdftest::ContentSessionFixture
{
public:
    using ContentSessionFixture::ContentSessionFixture;

    Key page() { return loadPage(0); }

    /// The node of a kind by its order in the content (not valid, when there is none)
    PDFContentNodeReference node(const Key& key, Kind kind, size_t index = 0) const
    {
        const std::vector<PDFContentNodeId> ids = getNodeIds(key, kind);
        return index < ids.size() ? PDFContentNodeReference{ key, ids[index] } : PDFContentNodeReference();
    }

    size_t count(const Key& key, Kind kind) const { return getNodeIds(key, kind).size(); }

    PDFContentNodePointer get(const PDFContentNodeReference& reference) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(reference.container);
        return container ? container->getNode(reference.node) : nullptr;
    }

    /// The written content of the current version of a container, white space collapsed
    QByteArray written(const Key& key) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        if (!container)
        {
            return QByteArray("<not loaded>");
        }

        const PDFContentStreamWriteResult result = PDFContentStreamWriter::write(*container);
        if (!result.isSuccess())
        {
            return QByteArray("<error>");
        }
        return Documents::tokens(result.content);
    }

    /// The region of the only Path node of the page
    PDFContentPathRegion region(const Key& key) const { return Helper::getNodeRegion(get(node(key, Kind::Path, 0))); }
};

class ContentPathOperationsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void operationNames();

    // The geometry (pdfcontentpathoperations.h)
    void unite();
    void intersect();
    void subtract();
    void exclude();
    void evenOddOperand();
    void openSubpath();
    void curves();
    void threeOperands();
    void emptyResults();
    void degenerate();
    void bounds();
    void workBounds();
    void resultBound();
    void ruleOfResult();

    // The command (pdfcontentcommands_paths.h)
    void uniteKeepsKeyAppearance();
    void subtractByContentOrder();
    void differentSpaces();
    void underOverride();
    void strokedKey();
    void commandEvenOddOperand();
    void resultRule();
    void moreOperands();
    void refusals();
    void structureOfRemoved();
    void undoRedoJson();

    void keyWithPatternFill();

    // The color of the eyedropper
    void eyedropperColor();
    void eyedropperDisplayColor();

private:
    /// The squares A = (0, 0) - (10, 10) and B = (5, 5) - (15, 15) of the head of pdfcontentpathoperations.h
    static std::vector<PDFContentPathRegion> squaresAB() { return { Helper::square(0, 0, 10, 10), Helper::square(5, 5, 15, 15) }; }

    static PDFDocument createDocument(const QByteArray& content) { return Documents::createDocument(content, &Documents::createNoResources); }
};

void ContentPathOperationsTest::operationNames()
{
    // pdfcontentpathoperations.h and the contract of the command (pdfcontentcommands_paths.h): the value of the key
    // "operation" of the JSON of the command is one of "unite", "subtract", "intersect", "exclude" - lower case,
    // nothing else is an operation
    QCOMPARE(Operations::getOperationName(Operation::Unite), QByteArray("unite"));
    QCOMPARE(Operations::getOperationName(Operation::Subtract), QByteArray("subtract"));
    QCOMPARE(Operations::getOperationName(Operation::Intersect), QByteArray("intersect"));
    QCOMPARE(Operations::getOperationName(Operation::Exclude), QByteArray("exclude"));

    QVERIFY(Operations::getOperation("unite") == Operation::Unite);
    QVERIFY(Operations::getOperation("subtract") == Operation::Subtract);
    QVERIFY(Operations::getOperation("intersect") == Operation::Intersect);
    QVERIFY(Operations::getOperation("exclude") == Operation::Exclude);

    for (const char* name : { "", "Unite", "UNITE", "unite ", " unite", "union", "difference", "xor", "divide" })
    {
        QVERIFY2(!Operations::getOperation(name).has_value(), name);
    }
    QVERIFY(!Operations::getOperation(QByteArray()).has_value());
    QVERIFY(!Operations::getOperation(QByteArray("unite\0", 6)).has_value());
}

// -------------------------------------------------------------------------------------------------
//  The geometry
// -------------------------------------------------------------------------------------------------

void ContentPathOperationsTest::unite()
{
    // A u B: 100 + 100 - 25 (the overlap (5, 5) - (10, 10))
    QString errorText;
    const std::optional<PDFContentPathRegion> result = Operations::compute(Operation::Unite, squaresAB(), &errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*result), 175.0);
    QVERIFY(Helper::isInside(*result, QPointF(2, 2)));
    QVERIFY(Helper::isInside(*result, QPointF(7, 7)));
    QVERIFY(Helper::isInside(*result, QPointF(12, 12)));
    QVERIFY(!Helper::isInside(*result, QPointF(12, 2)));
    QVERIFY(!Helper::isInside(*result, QPointF(2, 12)));
}

void ContentPathOperationsTest::intersect()
{
    QString errorText;
    const std::optional<PDFContentPathRegion> result = Operations::compute(Operation::Intersect, squaresAB(), &errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*result), 25.0);
    QVERIFY(Helper::isInside(*result, QPointF(7, 7)));
    QVERIFY(!Helper::isInside(*result, QPointF(2, 2)));
    QVERIFY(!Helper::isInside(*result, QPointF(12, 12)));
}

void ContentPathOperationsTest::subtract()
{
    // A - B: the first operand without the second (100 - 25)
    QString errorText;
    const std::optional<PDFContentPathRegion> first = Operations::compute(Operation::Subtract, squaresAB(), &errorText);
    QVERIFY2(first, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*first), 75.0);
    QVERIFY(Helper::isInside(*first, QPointF(2, 2)));
    QVERIFY(Helper::isInside(*first, QPointF(8, 2)));
    QVERIFY(!Helper::isInside(*first, QPointF(7, 7)));
    QVERIFY(!Helper::isInside(*first, QPointF(12, 12)));

    // B - A: the order decides
    const std::optional<PDFContentPathRegion> second = Operations::compute(Operation::Subtract, { Helper::square(5, 5, 15, 15), Helper::square(0, 0, 10, 10) }, &errorText);
    QVERIFY2(second, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*second), 75.0);
    QVERIFY(Helper::isInside(*second, QPointF(12, 12)));
    QVERIFY(!Helper::isInside(*second, QPointF(7, 7)));
    QVERIFY(!Helper::isInside(*second, QPointF(2, 2)));
}

void ContentPathOperationsTest::exclude()
{
    // The points inside of exactly one of the two: 175 - 25
    QString errorText;
    const std::optional<PDFContentPathRegion> result = Operations::compute(Operation::Exclude, squaresAB(), &errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*result), 150.0);
    QVERIFY(Helper::isInside(*result, QPointF(2, 2)));
    QVERIFY(Helper::isInside(*result, QPointF(12, 12)));
    QVERIFY(!Helper::isInside(*result, QPointF(7, 7)));
    QVERIFY(!Helper::isInside(*result, QPointF(12, 2)));
}

void ContentPathOperationsTest::evenOddOperand()
{
    // The ring A' by the even-odd rule is 100 - 36 = 64; with the square (4, 4) - (6, 6) in its hole 68
    QString errorText;
    const std::optional<PDFContentPathRegion> evenOdd = Operations::compute(Operation::Unite, { Helper::ring(true), Helper::square(4, 4, 6, 6) }, &errorText);
    QVERIFY2(evenOdd, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*evenOdd), 68.0);
    QVERIFY(Helper::isInside(*evenOdd, QPointF(1, 1)));
    QVERIFY(!Helper::isInside(*evenOdd, QPointF(3, 3)));
    QVERIFY(Helper::isInside(*evenOdd, QPointF(5, 5)));

    // The same path by the nonzero rule is the whole square (both subpaths turn the same way)
    const std::optional<PDFContentPathRegion> nonZero = Operations::compute(Operation::Unite, { Helper::ring(false), Helper::square(4, 4, 6, 6) }, &errorText);
    QVERIFY2(nonZero, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*nonZero), 100.0);
    QVERIFY(Helper::isInside(*nonZero, QPointF(3, 3)));

    // The rule of the second operand counts as well: the square (4, 4) - (6, 6) united with the ring
    const std::optional<PDFContentPathRegion> second = Operations::compute(Operation::Unite, { Helper::square(4, 4, 6, 6), Helper::ring(true) }, &errorText);
    QVERIFY2(second, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*second), 68.0);
}

void ContentPathOperationsTest::openSubpath()
{
    // "0 0 m 10 0 l 10 10 l 0 10 l" without h: filling closes it (ISO 32000-2, 8.5.3.1) - the square A
    PDFContentPathRegion open;
    open.path.moveTo(QPointF(0, 0));
    open.path.lineTo(QPointF(10, 0));
    open.path.lineTo(QPointF(10, 10));
    open.path.lineTo(QPointF(0, 10));

    QString errorText;
    const std::optional<PDFContentPathRegion> united = Operations::compute(Operation::Unite, { open, Helper::square(5, 5, 15, 15) }, &errorText);
    QVERIFY2(united, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*united), 175.0);

    const std::optional<PDFContentPathRegion> intersected = Operations::compute(Operation::Intersect, { open, Helper::square(5, 5, 15, 15) }, &errorText);
    QVERIFY2(intersected, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*intersected), 25.0);

    // Every subpath of the result ends by a Close
    for (const std::optional<PDFContentPathRegion>& result : { united, intersected })
    {
        const std::vector<PDFContentPath::Segment>& segments = result->path.getSegments();
        QVERIFY(!segments.empty());
        QVERIFY(segments.front().type == PDFContentPath::SegmentType::MoveTo);
        QVERIFY(segments.back().type == PDFContentPath::SegmentType::Close);
        for (size_t i = 1; i < segments.size(); ++i)
        {
            if (segments[i].type == PDFContentPath::SegmentType::MoveTo)
            {
                QVERIFY(segments[i - 1].type == PDFContentPath::SegmentType::Close);
            }
        }
    }
}

void ContentPathOperationsTest::curves()
{
    // Two circles of the radius r = 10 with the centers d = 10 apart: the lens of the intersection has the area
    // 2 r^2 acos(d / 2r) - (d / 2) sqrt(4 r^2 - d^2) = 200 acos(0.5) - 5 sqrt(300) = 122.837; the union 2 pi r^2 minus
    // that. Within 1 %: the circles are Bezier approximations and Qt flattens the curves into lines.
    const qreal lens = 200.0 * std::acos(0.5) - 5.0 * std::sqrt(300.0);
    const qreal circleArea = std::numbers::pi * 100.0;
    const std::vector<PDFContentPathRegion> circles = { Helper::circle(QPointF(0, 0), 10), Helper::circle(QPointF(10, 0), 10) };

    QString errorText;
    const std::optional<PDFContentPathRegion> intersected = Operations::compute(Operation::Intersect, circles, &errorText);
    QVERIFY2(intersected, qPrintable(errorText));
    const qreal intersectedArea = Helper::getArea(*intersected);
    QVERIFY2(std::abs(intersectedArea - lens) <= 0.01 * lens, qPrintable(QString::number(intersectedArea)));
    QVERIFY(Helper::isInside(*intersected, QPointF(5, 0)));
    QVERIFY(!Helper::isInside(*intersected, QPointF(-5, 0)));

    const std::optional<PDFContentPathRegion> united = Operations::compute(Operation::Unite, circles, &errorText);
    QVERIFY2(united, qPrintable(errorText));
    const qreal unitedArea = Helper::getArea(*united);
    QVERIFY2(std::abs(unitedArea - (2.0 * circleArea - lens)) <= 0.01 * (2.0 * circleArea - lens), qPrintable(QString::number(unitedArea)));
}

void ContentPathOperationsTest::threeOperands()
{
    // Three squares in a row, each overlapping the next by a half: (0, 0) - (20, 10), one region
    QString errorText;
    const std::optional<PDFContentPathRegion> result = Operations::compute(Operation::Unite, { Helper::square(0, 0, 10, 10), Helper::square(5, 0, 15, 10), Helper::square(10, 0, 20, 10) }, &errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*result), 200.0);
    QCOMPARE(Helper::getSubpathCount(result->path), 1);
    for (int x = 1; x < 20; ++x)
    {
        QVERIFY(Helper::isInside(*result, QPointF(x + 0.5, 5)));
    }

    // Folded in the order of the operands: ((A - B) - C) of the same squares is (0, 0) - (5, 10)
    const std::optional<PDFContentPathRegion> subtracted = Operations::compute(Operation::Subtract, { Helper::square(0, 0, 10, 10), Helper::square(5, 0, 15, 10), Helper::square(10, 0, 20, 10) }, &errorText);
    QVERIFY2(subtracted, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*subtracted), 50.0);

    // Exclude of three: the points inside of an odd number of them - (0, 0) - (5, 10), (10, 0) - (15, 10) inside of
    // two? no: (5, 10) - (10, 10) is in A and B (even), (10, 15) in B and C (even); (0, 5) and (15, 20) in one: 100
    const std::optional<PDFContentPathRegion> excluded = Operations::compute(Operation::Exclude, { Helper::square(0, 0, 10, 10), Helper::square(5, 0, 15, 10), Helper::square(10, 0, 20, 10) }, &errorText);
    QVERIFY2(excluded, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*excluded), 100.0);
    QVERIFY(Helper::isInside(*excluded, QPointF(2, 5)));
    QVERIFY(!Helper::isInside(*excluded, QPointF(7, 5)));
    QVERIFY(!Helper::isInside(*excluded, QPointF(12, 5)));
    QVERIFY(Helper::isInside(*excluded, QPointF(17, 5)));
}

void ContentPathOperationsTest::emptyResults()
{
    const QString emptyText = QStringLiteral("The result of the operation is empty.");

    // Two squares apart have no common point
    QString errorText;
    QVERIFY(!Operations::compute(Operation::Intersect, { Helper::square(0, 0, 10, 10), Helper::square(20, 0, 30, 10) }, &errorText));
    QCOMPARE(errorText, emptyText);

    // A square without itself; a square excluded with itself
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Subtract, { Helper::square(0, 0, 10, 10), Helper::square(0, 0, 10, 10) }, &errorText));
    QCOMPARE(errorText, emptyText);
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Exclude, { Helper::square(0, 0, 10, 10), Helper::square(0, 0, 10, 10) }, &errorText));
    QCOMPARE(errorText, emptyText);

    // A square without a larger one covering it
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Subtract, { Helper::square(2, 2, 4, 4), Helper::square(0, 0, 10, 10) }, &errorText));
    QCOMPARE(errorText, emptyText);
}

void ContentPathOperationsTest::degenerate()
{
    // An operand without an area (a line through the square, a line beside it, a point, a curve whose points lie on
    // one line) is refused by every operation, in either position, with the text of getWithoutAreaText: as an empty
    // region it would change nothing, and the command would delete it without a trace. (This row asserted before that
    // Unite and Subtract leave the square unchanged; the operand is refused now so that nothing vanishes unseen.)
    PDFContentPathRegion through;
    through.path.moveTo(QPointF(-5, 5));
    through.path.lineTo(QPointF(20, 5));
    PDFContentPathRegion beside;
    beside.path.moveTo(QPointF(20, 5));
    beside.path.lineTo(QPointF(30, 5));
    PDFContentPathRegion point;
    point.path.moveTo(QPointF(3, 3));
    point.path.lineTo(QPointF(3, 3));
    point.path.close();
    PDFContentPathRegion collinearCurve;
    collinearCurve.path.moveTo(QPointF(0, 0));
    collinearCurve.path.curveTo(QPointF(5, 5), QPointF(10, 10), QPointF(20, 20));
    collinearCurve.path.close();

    const QString withoutAreaText = QStringLiteral("A path, which encloses no area (a line or a point), cannot be combined; select paths with an area.");
    QCOMPARE(Operations::getWithoutAreaText(), withoutAreaText);

    QString errorText;
    for (const PDFContentPathRegion& line : { through, beside, point, collinearCurve, PDFContentPathRegion() })
    {
        QVERIFY(!Operations::hasArea(line.path));
        for (const Operation operation : { Operation::Unite, Operation::Subtract, Operation::Intersect, Operation::Exclude })
        {
            errorText.clear();
            QVERIFY(!Operations::compute(operation, { Helper::square(0, 0, 10, 10), line }, &errorText));
            QCOMPARE(errorText, withoutAreaText);
            errorText.clear();
            QVERIFY(!Operations::compute(operation, { line, Helper::square(0, 0, 10, 10) }, &errorText));
            QCOMPARE(errorText, withoutAreaText);
        }
    }

    // Two operands without an area
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, { through, beside }, &errorText));
    QCOMPARE(errorText, withoutAreaText);

    // An area: a square; a triangle of one curve (its control point off the line of its ends); a square, whose second
    // subpath is a line - the operand has an area, the line is left out of the region and of the result (no subpath
    // of it in the union)
    QVERIFY(Operations::hasArea(Helper::square(0, 0, 10, 10).path));
    PDFContentPathRegion bulge;
    bulge.path.moveTo(QPointF(0, 0));
    bulge.path.curveTo(QPointF(5, 10), QPointF(5, 10), QPointF(10, 0));
    QVERIFY(Operations::hasArea(bulge.path));
    PDFContentPathRegion squareWithLine = Helper::square(0, 0, 10, 10);
    squareWithLine.path.moveTo(QPointF(20, 5));
    squareWithLine.path.lineTo(QPointF(30, 5));
    QVERIFY(Operations::hasArea(squareWithLine.path));
    const std::optional<PDFContentPathRegion> united = Operations::compute(Operation::Unite, { squareWithLine, Helper::square(5, 0, 15, 10) }, &errorText);
    QVERIFY2(united, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*united), 150.0);
    QCOMPARE(Helper::getSubpathCount(united->path), 1);
}

void ContentPathOperationsTest::bounds()
{
    QString errorText;

    // Fewer than two operands
    QVERIFY(!Operations::compute(Operation::Unite, { Helper::square(0, 0, 10, 10) }, &errorText));
    QVERIFY(!errorText.isEmpty());
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, { }, &errorText));
    QVERIFY(!errorText.isEmpty());

    // MAXIMUM_OPERANDS squares (i, 0) - (i + 2, 2) united: (0, 0) - (65, 2); one more is refused
    std::vector<PDFContentPathRegion> operands;
    for (size_t i = 0; i < Operations::MAXIMUM_OPERANDS; ++i)
    {
        operands.push_back(Helper::square(qreal(i), 0, qreal(i + 2), 2));
    }
    const std::optional<PDFContentPathRegion> atBound = Operations::compute(Operation::Unite, operands, &errorText);
    QVERIFY2(atBound, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*atBound), 130.0);

    operands.push_back(Helper::square(64, 0, 66, 2));
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, operands, &errorText));
    QCOMPARE(errorText, QStringLiteral("A path operation combines at most 64 path(s)."));

    // MAXIMUM_SEGMENTS segments of all operands together: the square (5 segments) and a polygon around the point
    // (5, 5) of the radius 4 (m, n - 1 lines, h); one segment more is refused
    const auto polygon = [](size_t segmentCount)
    {
        PDFContentPathRegion region;
        const size_t vertices = segmentCount - 1;
        for (size_t i = 0; i < vertices; ++i)
        {
            const qreal angle = 2.0 * std::numbers::pi * qreal(i) / qreal(vertices);
            const QPointF point(12.0 + 4.0 * std::cos(angle), 5.0 + 4.0 * std::sin(angle));
            if (i == 0)
            {
                region.path.moveTo(point);
            }
            else
            {
                region.path.lineTo(point);
            }
        }
        region.path.close();
        return region;
    };
    const std::optional<PDFContentPathRegion> segmentsAtBound = Operations::compute(Operation::Unite, { Helper::square(0, 0, 10, 10), polygon(Operations::MAXIMUM_SEGMENTS - 5) }, &errorText);
    QVERIFY2(segmentsAtBound, qPrintable(errorText));
    QCOMPARE(segmentsAtBound->path.getSegments().empty(), false);

    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, { Helper::square(0, 0, 10, 10), polygon(Operations::MAXIMUM_SEGMENTS - 4) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The paths have more than %1 segment(s) together.").arg(QLocale().toString(4096)));

    // A coordinate of 1e12, not a number, an infinity
    for (const qreal value : { 1e12, -1e12, Operations::MAXIMUM_COORDINATE * 1.001, std::numeric_limits<qreal>::quiet_NaN(), std::numeric_limits<qreal>::infinity() })
    {
        PDFContentPathRegion far = Helper::square(0, 0, 10, 10);
        far.path.lineTo(QPointF(value, 5));
        errorText.clear();
        QVERIFY(!Operations::compute(Operation::Unite, { Helper::square(0, 0, 10, 10), far }, &errorText));
        QVERIFY2(errorText.startsWith(QStringLiteral("A coordinate of a path is not a finite number")), qPrintable(errorText));

        // A control point counts too
        PDFContentPathRegion control = Helper::square(0, 0, 10, 10);
        control.path.curveTo(QPointF(1, value), QPointF(2, 2), QPointF(3, 3));
        errorText.clear();
        QVERIFY(!Operations::compute(Operation::Intersect, { control, Helper::square(0, 0, 10, 10) }, &errorText));
        QVERIFY2(errorText.startsWith(QStringLiteral("A coordinate of a path is not a finite number")), qPrintable(errorText));
    }
}

void ContentPathOperationsTest::workBounds()
{
    // The work of the clipper of Qt is bounded before it runs (the head of pdfcontentpathoperations.h). Each input over
    // a bound is refused by its text, which only the checks in front of Qt give; each input under it is computed, and
    // its operands meet (no rectangle of Intersect, bounds which overlap): Qt really clips them - none of the shortcuts
    // of QPathClipper::clip (bounds, which do not meet, return the operands as they are). The row under the estimate
    // runs about one second in a release build (it is the slowest input the bounds accept).
    QString errorText;
    const QString linesText = QStringLiteral("The paths have more than %1 line(s) together (a curve counts as the lines the computation divides it into); simplify the paths or combine fewer of them.").arg(QLocale().toString(131072));
    const QString crossingsText = QStringLiteral("The paths cross too many times; simplify the paths or combine fewer of them.");
    const QString testsText = QStringLiteral("The paths have too many lines side by side to be combined in a moment; simplify the paths or combine fewer of them.");
    const QString workText = QStringLiteral("The paths are too complex to be combined in a moment; simplify the paths or combine fewer of them.");
    QCOMPARE(Operations::MAXIMUM_LINES, size_t(131072));
    QCOMPARE(Operations::MAXIMUM_CROSSINGS, size_t(12000));
    QCOMPARE(Operations::MAXIMUM_CROSSING_TESTS, size_t(20000000));
    QCOMPARE(Operations::MAXIMUM_WORK, 7.5e8);

    // (a) The lines: a wave of 2080 curves is 63 x 2080 + 3 = 131 043 lines, with the triangle (-10, -50), (40, -50),
    // (-10, 80) over its left end 131 046 <= 131 072: the intersection is computed (a part of the first curve); 2081
    // curves are 131 106 lines: refused
    const std::optional<PDFContentPathRegion> linesUnder = Operations::compute(Operation::Intersect, { Helper::wave(2080), Helper::triangle(-10, -50, 40, 80) }, &errorText);
    QVERIFY2(linesUnder, qPrintable(errorText));
    QVERIFY(Helper::isInside(*linesUnder, QPointF(1, -10)));
    QVERIFY(!Helper::isInside(*linesUnder, QPointF(60, -10)));
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Intersect, { Helper::wave(2081), Helper::triangle(-10, -50, 40, 80) }, &errorText));
    QCOMPARE(errorText, linesText);

    // (b) The crossings: two zigzags of 108 edges (111 lines each) cross 108 x 108 - 1 = 11 663 times (<= 12 000), the
    // estimate (11 663 + 2 + 1) x (2 x (222 + 23 326) + (222 + 11 663)) = 11 666 x 58 981 = 688 072 346 <= 7.5e8:
    // computed; of 110 edges 12 099 times: refused, in either order. The crossings of the lines of one operand count
    // (Qt splits them as well): the two zigzags of 110 edges as the two subpaths of one operand are refused too.
    const std::optional<PDFContentPathRegion> crossingsUnder = Operations::compute(Operation::Unite, { Helper::zigzag(108, false), Helper::zigzag(108, true) }, &errorText);
    QVERIFY2(crossingsUnder, qPrintable(errorText));
    QVERIFY(Helper::isInside(*crossingsUnder, QPointF(500.0 / 108.0, 250)));      // under the first peak of the first zigzag
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, { Helper::zigzag(110, false), Helper::zigzag(110, true) }, &errorText));
    QCOMPARE(errorText, crossingsText);
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, { Helper::zigzag(110, true), Helper::zigzag(110, false) }, &errorText));
    QCOMPARE(errorText, crossingsText);
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, { Helper::zigzags(110), Helper::triangle(0, 0, 100, 100) }, &errorText));
    QCOMPARE(errorText, crossingsText);

    // (c) The tests of the count: 800 stripes of 128 long lines each lie side by side in both axes - the sweep would
    // compare every line with about two thousand open ones, more than MAXIMUM_CROSSING_TESTS: refused; 100 stripes
    // intersected with the triangle (-1, -1), (30, -1), (-1, 30) over their lower ends: computed
    const std::optional<PDFContentPathRegion> testsUnder = Operations::compute(Operation::Intersect, { Helper::hatch(100), Helper::triangle(-1, -1, 30, 30) }, &errorText);
    QVERIFY2(testsUnder, qPrintable(errorText));
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Intersect, { Helper::hatch(800), Helper::triangle(-1, -1, 30, 30) }, &errorText));
    QCOMPARE(errorText, testsText);

    // (d) The work: the faces stacked along y (stackedFaces: lines 63 N + 7, crossings 3 N, subpaths 2), one step:
    // F = 3 N + 3, E = 63 N + 7 + 6 N = 69 N + 7, V = 66 N + 7, the step costs F x (2 E + V) = (3 N + 3) x (204 N + 21):
    //   N = 1100: 3 303 x 224 421 = 741 262 563 <= 7.5e8: computed (Unite: the polygon with the rectangle)
    //   N = 1110: 3 333 x 226 461 = 754 794 513 > 7.5e8: refused
    //   N = 500, Exclude: five times 1 503 x 102 021 = 766 687 815 > 7.5e8: refused; Unite of them: computed
    const std::optional<PDFContentPathRegion> workUnder = Operations::compute(Operation::Unite, Helper::stackedFaces(1100), &errorText);
    QVERIFY2(workUnder, qPrintable(errorText));
    QVERIFY(Helper::isInside(*workUnder, QPointF(150, 32000)));
    QVERIFY(Helper::isInside(*workUnder, QPointF(0, 32000)));
    QVERIFY(!Helper::isInside(*workUnder, QPointF(250, 32000)));
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Unite, Helper::stackedFaces(1110), &errorText));
    QCOMPARE(errorText, workText);
    errorText.clear();
    QVERIFY(!Operations::compute(Operation::Exclude, Helper::stackedFaces(500), &errorText));
    QCOMPARE(errorText, workText);
    errorText.clear();
    QVERIFY2(Operations::compute(Operation::Unite, Helper::stackedFaces(500), &errorText), qPrintable(errorText));
}

void ContentPathOperationsTest::resultBound()
{
    // Qt flattens a curve of the general case into lines (QPathSegments::addPath: min(64, max(width, height of the
    // bounds of the curve) x 2 x 3.14 / 6) - 1 lines; 63 lines for a curve, whose bounds are at least 62 units long).
    // A wave of 2000 curves of the bounds 80 x 45 united with a rectangle over its left end gives about
    // 2000 x 63 = 126 000 segments: more than MAXIMUM_RESULT_SEGMENTS, so the result is refused, though the operands
    // have 2004 + 5 segments only. (A wave of curves 40 wide gives 2000 x 40 = 80 000 segments: within the bound - a
    // run of the row, before it was changed to the curves of 80, gave 79 998.)
    PDFContentPathRegion wave;
    wave.path.moveTo(QPointF(0, 0));
    for (int i = 0; i < 2000; ++i)
    {
        const qreal x = 80.0 * i;
        wave.path.curveTo(QPointF(x + 20, 60), QPointF(x + 60, 60), QPointF(x + 80, 0));
    }
    wave.path.lineTo(QPointF(160000, -100));
    wave.path.lineTo(QPointF(0, -100));
    wave.path.close();

    QString errorText;
    QVERIFY(!Operations::compute(Operation::Unite, { wave, Helper::square(-10, -200, 10, 50) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The result of the operation has more than %1 segment(s).").arg(QLocale().toString(100000)));

    // The same wave united with a square below its middle: the curves are kept as they are (Qt joins operands, whose
    // bounds do not meet), the result is within the bound
    const std::optional<PDFContentPathRegion> joined = Operations::compute(Operation::Unite, { wave, Helper::square(0, -300, 10, -200) }, &errorText);
    QVERIFY2(joined, qPrintable(errorText));
}

void ContentPathOperationsTest::ruleOfResult()
{
    // The reported rule fills exactly the region: the ring A' (even-odd) united with a square outside of it keeps its
    // hole, in both orders (Qt joins operands, whose bounds do not meet, into one path)
    QString errorText;
    for (const bool isRingFirst : { true, false })
    {
        const std::vector<PDFContentPathRegion> operands = isRingFirst ? std::vector<PDFContentPathRegion>{ Helper::ring(true), Helper::square(20, 0, 30, 10) }
                                                                       : std::vector<PDFContentPathRegion>{ Helper::square(20, 0, 30, 10), Helper::ring(true) };
        const std::optional<PDFContentPathRegion> result = Operations::compute(Operation::Unite, operands, &errorText);
        QVERIFY2(result, qPrintable(errorText));
        QCOMPARE(Helper::getArea(*result), 164.0);
        QVERIFY(Helper::isInside(*result, QPointF(1, 1)));
        QVERIFY(!Helper::isInside(*result, QPointF(5, 5)));
        QVERIFY(Helper::isInside(*result, QPointF(25, 5)));
    }

    // Two squares, the second inside of the first (nonzero): Qt gives the first back with its rule. The square
    // (2, 2) - (4, 4) turning the other way inside of the ring (nonzero) is a hole by the nonzero rule.
    PDFContentPathRegion holed;
    Helper::addSquare(&holed.path, 0, 0, 10, 10);
    Helper::addSquare(&holed.path, 4, 2, 2, 4);
    const std::optional<PDFContentPathRegion> nonZero = Operations::compute(Operation::Unite, { holed, Helper::square(20, 0, 30, 10) }, &errorText);
    QVERIFY2(nonZero, qPrintable(errorText));
    QCOMPARE(Helper::getArea(*nonZero), 196.0);
    QVERIFY(!Helper::isInside(*nonZero, QPointF(3, 3)));
    QVERIFY(Helper::isInside(*nonZero, QPointF(5, 5)));
}

// -------------------------------------------------------------------------------------------------
//  The command
// -------------------------------------------------------------------------------------------------

void ContentPathOperationsTest::uniteKeepsKeyAppearance()
{
    // "1 0 0 rg 0 0 10 10 re f 0 0 1 rg 5 5 10 10 re f": the first path is red, the second blue
    const PDFDocument document = createDocument("1 0 0 rg 0 0 10 10 re f 0 0 1 rg 5 5 10 10 re f");

    for (const bool isFirstKey : { true, false })
    {
        ContentPathOperationsFixture fixture(document);
        const Key key = fixture.page();
        const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
        const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);
        const PDFContentNodeReference keyNode = isFirstKey ? first : second;
        const PDFContentNodeReference other = isFirstKey ? second : first;

        QString errorText;
        const PDFContentCommandPointer command = PDFContentPathCommands::createPathOperation(Operation::Unite, keyNode, { other });
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

        // One path remains: the key node at its place with its color operator in front of it; the other color stays
        // as a state run (the second color operator of the content). Two overlapping squares are the general case
        // of Qt, whose result has the even-odd rule (row resultRule): f*.
        QCOMPARE(fixture.count(key, Kind::Path), size_t(1));
        QCOMPARE(fixture.node(key, Kind::Path, 0), keyNode);
        QVERIFY(!fixture.get(other));
        const QByteArray written = fixture.written(key);
        if (isFirstKey)
        {
            QVERIFY2(written.startsWith("1 0 0 rg 0 0 m ") && written.endsWith(" h f* 0 0 1 rg"), written.constData());
        }
        else
        {
            QVERIFY2(written.startsWith("1 0 0 rg 0 0 1 rg ") && written.endsWith(" h f*"), written.constData());
        }

        const PDFContentPathRegion region = fixture.region(key);
        QCOMPARE(Helper::getArea(region), 175.0);
        QVERIFY(fixture.get(keyNode)->isModified());

        // The box of the builder of the new path: every point under the CTM (the identity here)
        QCOMPARE(fixture.get(keyNode)->getBoundingBox(), QRectF(0, 0, 15, 15));

        // What the views keep: the key node changed, the other one removed
        QVERIFY(std::find(command->getChange().changedNodes.cbegin(), command->getChange().changedNodes.cend(), keyNode) != command->getChange().changedNodes.cend());
        QVERIFY(std::find(command->getChange().removedNodes.cbegin(), command->getChange().removedNodes.cend(), other) != command->getChange().removedNodes.cend());

        // The document writer and a new load: one path of the area 175, red or blue as the key object
        PDFContentWriteResult writeResult;
        const PDFDocumentPointer rewritten = fixture.writePagePreview(&writeResult);
        QVERIFY(rewritten);
        ContentPathOperationsFixture reread(*rewritten);
        const Key rereadKey = reread.page();
        QCOMPARE(reread.count(rereadKey, Kind::Path), size_t(1));
        QCOMPARE(Helper::getArea(reread.region(rereadKey)), 175.0);
        const PDFContentNodePointer rereadPath = reread.get(reread.node(rereadKey, Kind::Path, 0));
        const PDFColor fill = rereadPath->getState()->getState().getFillColorOriginal();
        QCOMPARE(fill.size(), size_t(3));
        QCOMPARE(PDFReal(fill[0]), isFirstKey ? 1.0 : 0.0);
        QCOMPARE(PDFReal(fill[2]), isFirstKey ? 0.0 : 1.0);
    }
}

void ContentPathOperationsTest::subtractByContentOrder()
{
    // The first square without the second, whichever is the key object: the front objects are taken away from the
    // back one (the frame -path-operations: "Subtract (front object from the back one)")
    const PDFDocument document = createDocument("1 0 0 rg 0 0 10 10 re f 0 0 1 rg 5 5 10 10 re f");

    for (const bool isFirstKey : { true, false })
    {
        ContentPathOperationsFixture fixture(document);
        const Key key = fixture.page();
        const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
        const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Subtract, isFirstKey ? first : second, { isFirstKey ? second : first }), &errorText), qPrintable(errorText));

        const PDFContentPathRegion region = fixture.region(key);
        QCOMPARE(Helper::getArea(region), 75.0);
        QVERIFY(Helper::isInside(region, QPointF(2, 2)));
        QVERIFY(!Helper::isInside(region, QPointF(7, 7)));
        QVERIFY(!Helper::isInside(region, QPointF(12, 12)));

        // The place and the color are those of the key
        QCOMPARE(fixture.node(key, Kind::Path, 0), isFirstKey ? first : second);
        const QByteArray written = fixture.written(key);
        QVERIFY2(isFirstKey ? written.endsWith(" f* 0 0 1 rg") : written.startsWith("1 0 0 rg 0 0 1 rg "), written.constData());
    }
}

void ContentPathOperationsTest::differentSpaces()
{
    // "q 2 0 0 2 0 0 cm 0 0 5 5 re f Q 5 5 10 10 re f": the first square is (0, 0) - (10, 10) on the page. Unite with
    // the first as the key: the result is written inside of its q ... cm ... Q in its space (the coordinates half of
    // the page's: its own area 175 / 4); mapped by [2 0 0 2 0 0] it is the region of the area 175.
    ContentPathOperationsFixture fixture(createDocument("q 2 0 0 2 0 0 cm 0 0 5 5 re f Q 5 5 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, first, { second }), &errorText), qPrintable(errorText));

    const QByteArray written = fixture.written(key);
    QVERIFY2(written.startsWith("q 2 0 0 2 0 0 cm ") && written.endsWith(" f* Q"), written.constData());

    PDFContentPathRegion own;
    own.path = fixture.get(first)->getData().path;
    QCOMPARE(Helper::getArea(own), 43.75);
    QCOMPARE(Helper::getArea(fixture.region(key)), 175.0);
    QVERIFY(Helper::isInside(fixture.region(key), QPointF(12, 12)));
    QVERIFY(Helper::isInside(own, QPointF(6, 6)));

    // The key in front: the second square as the key, the first one (under its matrix) removed with its group
    ContentPathOperationsFixture other(createDocument("q 2 0 0 2 0 0 cm 0 0 5 5 re f Q 5 5 10 10 re f"));
    const Key otherKey = other.page();
    QVERIFY2(other.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, other.node(otherKey, Kind::Path, 1), { other.node(otherKey, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    PDFContentPathRegion page;
    page.path = other.get(other.node(otherKey, Kind::Path, 0))->getData().path;
    QCOMPARE(Helper::getArea(page), 175.0);
    QVERIFY2(other.written(otherKey).startsWith("q 2 0 0 2 0 0 cm Q "), other.written(otherKey).constData());
}

void ContentPathOperationsTest::underOverride()
{
    // The key moved by Transform first: [1 0 0 1 5 0] puts it at (5, 0) - (15, 10) by its wrap. United with the square
    // (5, 5) - (15, 15): the region (5, 0) - (15, 15) of the area 150; written inside of the wrap of the move.
    ContentPathOperationsFixture fixture(createDocument("0 0 10 10 re f 5 5 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentCommandFactory::createTransform({ first }, QTransform::fromTranslate(5, 0)), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, first, { second }), &errorText), qPrintable(errorText));

    const QByteArray written = fixture.written(key);
    QVERIFY2(written.startsWith("q 1 0 0 1 5 0 cm ") && written.endsWith(" f* Q"), written.constData());

    const PDFContentPathRegion region = fixture.region(key);
    QCOMPARE(Helper::getArea(region), 150.0);
    QVERIFY(Helper::isInside(region, QPointF(10, 2)));
    QVERIFY(Helper::isInside(region, QPointF(10, 12)));
    QVERIFY(!Helper::isInside(region, QPointF(2, 2)));
}

void ContentPathOperationsTest::strokedKey()
{
    // A key painted by S: the result is painted by S. An operand painted by S counts by the area it encloses (the
    // outline is not widened by its line width of 4)
    ContentPathOperationsFixture fixture(createDocument("4 w 0 0 10 10 re S 5 5 10 10 re f"));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, fixture.node(key, Kind::Path, 0), { fixture.node(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
    const QByteArray written = fixture.written(key);
    QVERIFY2(written.startsWith("4 w ") && written.endsWith(" S"), written.constData());
    const PDFContentNodePointer path = fixture.get(fixture.node(key, Kind::Path, 0));
    QVERIFY(path->getData().paint.stroke && !path->getData().paint.fill);

    PDFContentPathRegion region;
    region.path = path->getData().path;
    QCOMPARE(Helper::getArea(region), 175.0);

    // The filled one as the key: filled, the stroked operand by its enclosed area
    ContentPathOperationsFixture other(createDocument("4 w 0 0 10 10 re S 5 5 10 10 re f"));
    const Key otherKey = other.page();
    QVERIFY2(other.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, other.node(otherKey, Kind::Path, 1), { other.node(otherKey, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    QVERIFY(other.get(other.node(otherKey, Kind::Path, 0))->getData().paint.fill);
    QCOMPARE(Helper::getArea(other.region(otherKey)), 175.0);
    QVERIFY(Helper::isInside(other.region(otherKey), QPointF(1, 1)));
    QVERIFY(!Helper::isInside(other.region(otherKey), QPointF(-1, 5)));
}

void ContentPathOperationsTest::commandEvenOddOperand()
{
    // The ring painted by f* counts by the even-odd rule: united with the square (4, 4) - (6, 6) the area is 64 + 4
    ContentPathOperationsFixture fixture(createDocument("0 0 m 10 0 l 10 10 l 0 10 l h 2 2 m 8 2 l 8 8 l 2 8 l h f* 4 4 2 2 re f"));
    const Key key = fixture.page();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, fixture.node(key, Kind::Path, 1), { fixture.node(key, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    const PDFContentPathRegion region = fixture.region(key);
    QCOMPARE(Helper::getArea(region), 68.0);
    QVERIFY(!Helper::isInside(region, QPointF(3, 3)));
    QVERIFY(Helper::isInside(region, QPointF(5, 5)));
    QVERIFY(Helper::isInside(region, QPointF(1, 1)));
}

void ContentPathOperationsTest::resultRule()
{
    // The painting operator of the result is f* exactly when the region reports the even-odd rule. Two overlapping
    // squares are the general case of Qt (a path of the even-odd rule); a square united with a square inside of it is
    // the first square given back with its own rule (nonzero).
    struct Row
    {
        QByteArray content;
        QByteArray paint;
    };

    for (const Row& row : { Row{ "0 0 10 10 re f 5 5 10 10 re f", "f*" }, Row{ "0 0 10 10 re f 2 2 2 2 re f", "f" } })
    {
        ContentPathOperationsFixture fixture(createDocument(row.content));
        const Key key = fixture.page();
        const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
        const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);

        // The region the geometry reports for the same operands
        QString errorText;
        const std::optional<PDFContentPathRegion> expected = Operations::compute(Operation::Unite, { Helper::getNodeRegion(fixture.get(first)), Helper::getNodeRegion(fixture.get(second)) }, &errorText);
        QVERIFY2(expected, qPrintable(errorText));
        QCOMPARE(expected->isEvenOdd, row.paint == "f*");

        QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, first, { second }), &errorText), qPrintable(errorText));
        const QByteArray written = fixture.written(key);
        QVERIFY2(written.endsWith(" " + row.paint), written.constData());
        QCOMPARE(fixture.get(first)->getData().paint.fillEvenOdd, expected->isEvenOdd);
    }
}

void ContentPathOperationsTest::moreOperands()
{
    // Three squares united into one path at the place of the key (the middle one)
    ContentPathOperationsFixture fixture(createDocument("0 0 10 10 re f 0 1 0 rg 5 0 10 10 re f 10 0 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference middle = fixture.node(key, Kind::Path, 1);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, middle, { fixture.node(key, Kind::Path, 2), fixture.node(key, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.count(key, Kind::Path), size_t(1));
    QCOMPARE(fixture.node(key, Kind::Path, 0), middle);
    QCOMPARE(Helper::getArea(fixture.region(key)), 200.0);
    const QByteArray written = fixture.written(key);
    QVERIFY2(written.startsWith("0 1 0 rg ") , written.constData());
    QCOMPARE(fixture.session()->getUndoStack()->getUndoText(), QStringLiteral("Unite 3 Path(s)"));
}

void ContentPathOperationsTest::refusals()
{
    // Each refused with a text; the model unchanged (the same version of the container)
    const QByteArray content = "BT /F1 12 Tf 20 150 Td (A) Tj ET 0 0 10 10 re f 5 5 10 10 re f q 0 0 50 50 re W n 1 1 2 2 re f Q 60 60 10 10 re W f 100 100 10 10 re f";
    const PDFDocument document = Documents::createDocument(content, [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", Documents::addStandardFontObject(builder, "Helvetica") } }));
        return resources;
    });

    ContentPathOperationsFixture fixture(document);
    const Key key = fixture.page();
    const PDFContentContainerPointer before = fixture.session()->getContainer(key);
    const PDFContentNodeReference square = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference other = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference clip = fixture.node(key, Kind::Path, 2);
    const PDFContentNodeReference clipped = fixture.node(key, Kind::Path, 3);
    const PDFContentNodeReference clipping = fixture.node(key, Kind::Path, 4);
    const PDFContentNodeReference apart = fixture.node(key, Kind::Path, 5);
    const PDFContentNodeReference text = fixture.node(key, Kind::TextObject, 0);
    QVERIFY(apart.isValid() && clipped.isValid());
    QVERIFY(fixture.get(clip)->getData().paint.isClippingPath());
    QVERIFY(fixture.get(clipping)->getData().paint.clip == PDFContentPathPaint::Clip::NonZero);
    QVERIFY(fixture.get(clipping)->getData().paint.fill);

    const auto refused = [&fixture, &key, &before](const PDFContentCommandPointer& command, const QString& expected)
    {
        QString errorText;
        const bool isApplied = fixture.execute(command, &errorText);
        const bool isUnchanged = fixture.session()->getContainer(key) == before;
        return !isApplied && isUnchanged && errorText == expected && !command->isRefusedAsUnchanged();
    };

    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, square, { text }), QStringLiteral("Only paths can be combined; convert a text to paths first.")));
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, text, { square }), QStringLiteral("Only paths can be combined; convert a text to paths first.")));
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, square, { clip }), QStringLiteral("A clipping path or a path, which clips, cannot be combined.")));
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, clipping, { square }), QStringLiteral("A clipping path or a path, which clips, cannot be combined.")));
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, square, { }), QStringLiteral("A path operation needs at least two paths.")));
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, square, { square }), QStringLiteral("The change names an object twice.")));
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Intersect, square, { apart }), QStringLiteral("The result of the operation is empty.")));
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, square, { PDFContentNodeReference{ key, PDFContentNodeId{ 999999 } } }), QStringLiteral("The object does not exist.")));

    // More operands than the bound, before anything is read
    std::vector<PDFContentNodeReference> many;
    for (quint64 i = 0; i < PDFContentPathOperations::MAXIMUM_OPERANDS; ++i)
    {
        many.push_back(PDFContentNodeReference{ key, PDFContentNodeId{ 1000000 + i } });
    }
    QVERIFY(refused(PDFContentPathCommands::createPathOperation(Operation::Unite, square, many), QStringLiteral("A path operation combines at most 64 path(s).")));

    // A path, which paints nothing (n without a clip)
    ContentPathOperationsFixture unpainted(createDocument("0 0 10 10 re n 5 5 10 10 re f"));
    const Key unpaintedKey = unpainted.page();
    QString errorText;
    QVERIFY(!unpainted.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, unpainted.node(unpaintedKey, Kind::Path, 1), { unpainted.node(unpaintedKey, Kind::Path, 0) }), &errorText));
    QCOMPARE(errorText, QStringLiteral("A path, which paints nothing, cannot be combined."));

    // A stroked line and the cross mark of the tool (two open subpaths of two points) enclose no area: refused in
    // either role and for every operation, nothing removed - the model is the same version, both paths stay
    for (const QByteArray& line : { QByteArray("0 0 m 100 0 l S"), QByteArray("0 0 m 10 10 l 0 10 m 10 0 l S") })
    {
        ContentPathOperationsFixture lines(createDocument("0 0 10 10 re f " + line));
        const Key linesKey = lines.page();
        const PDFContentContainerPointer linesBefore = lines.session()->getContainer(linesKey);
        const PDFContentNodeReference filled = lines.node(linesKey, Kind::Path, 0);
        const PDFContentNodeReference stroked = lines.node(linesKey, Kind::Path, 1);
        for (const Operation operation : { Operation::Unite, Operation::Subtract, Operation::Intersect, Operation::Exclude })
        {
            for (const bool isLineKey : { false, true })
            {
                errorText.clear();
                QVERIFY(!lines.execute(PDFContentPathCommands::createPathOperation(operation, isLineKey ? stroked : filled, { isLineKey ? filled : stroked }), &errorText));
                QCOMPARE(errorText, QStringLiteral("A path, which encloses no area (a line or a point), cannot be combined; select paths with an area."));
                QVERIFY(lines.session()->getContainer(linesKey) == linesBefore);
            }
        }
        QCOMPARE(lines.count(linesKey, Kind::Path), size_t(2));
    }

    // An image; nodes of two containers (a path of a form and a form use of the page)
    ContentPathOperationsFixture image(Documents::createInlineImageDocument(Documents::InlineImageVariant::Plain));
    const Key imageKey = image.page();
    QVERIFY(!image.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, image.node(imageKey, Kind::Path, 0), { image.node(imageKey, Kind::Image, 0) }), &errorText));
    QCOMPARE(errorText, QStringLiteral("Only paths can be combined; convert a text to paths first."));

    ContentPathOperationsFixture forms(Documents::createFormDocument());
    const Key formsPage = forms.page();
    const PDFContentNodeReference use = forms.node(formsPage, Kind::FormUse, 0);
    const Key formKey = Key::createForm(forms.get(use)->getData().xobject);
    QVERIFY(forms.loadContainer(formKey));
    const PDFContentNodeReference formPath = forms.node(formKey, Kind::Path, 0);
    QVERIFY(formPath.isValid());
    QVERIFY(!forms.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, formPath, { use }), &errorText));
    QCOMPARE(errorText, QStringLiteral("The paths of a path operation must be in one content."));
}

void ContentPathOperationsTest::structureOfRemoved()
{
    // The tagged page of Documents::createTaggedDocument: the artifact rectangle (0, 0) - (200, 10) and the figure
    // square (20, 20) - (70, 70), the only content of the sequence /Figure << /MCID 3 >>. Unite with the artifact as
    // the key: the figure square is removed as Delete removes it - its sequence loses its wrap and its place in the
    // structure (the element Figure keeps no marked content), the result stays inside of /Artifact BMC ... EMC.
    ContentPathOperationsFixture fixture(Documents::createTaggedDocument());
    const Key key = fixture.page();
    const PDFContentNodeReference artifact = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference figure = fixture.node(key, Kind::Path, 1);
    QVERIFY(fixture.written(key).contains("/Figure << /MCID 3 >> BDC 20 20 50 50 re f EMC"));

    QString errorText;
    const PDFContentCommandPointer command = PDFContentPathCommands::createPathOperation(Operation::Unite, artifact, { figure });
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QVERIFY(command->getChange().isStructureChanged);

    const QByteArray written = fixture.written(key);
    QVERIFY2(!written.contains("/Figure") && written.contains("/Artifact BMC ") && written.endsWith(" f EMC"), written.constData());
    QCOMPARE(Helper::getArea(fixture.region(key)), 4500.0);

    const PDFContentStructureModelPointer structure = fixture.session()->getStructure();
    QVERIFY(structure);
    QCOMPARE(structure->getElementOfMarkedContent(0, 3), PDFContentStructureElementId(-1));
    QVERIFY(structure->getElementOfMarkedContent(0, 0) >= 0);
    for (const PDFContentStructureElement& element : structure->getElements())
    {
        if (element.type == "Figure")
        {
            for (const PDFContentStructureChild& child : element.children)
            {
                QVERIFY(child.kind != PDFContentStructureChild::Kind::MarkedContent && child.kind != PDFContentStructureChild::Kind::MarkedContentReference);
            }
        }
    }

    // Undo gives the sequence and its element back
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.written(key).contains("/Figure << /MCID 3 >> BDC 20 20 50 50 re f EMC"));
    QVERIFY(fixture.session()->getStructure()->getElementOfMarkedContent(0, 3) >= 0);
}

void ContentPathOperationsTest::undoRedoJson()
{
    const PDFDocument document = createDocument("1 0 0 rg 0 0 10 10 re f 0 0 1 rg 5 5 10 10 re f");
    ContentPathOperationsFixture fixture(document);
    const Key key = fixture.page();
    const PDFContentContainerPointer before = fixture.session()->getContainer(key);
    const QByteArray writtenBefore = fixture.written(key);
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);

    QString errorText;
    const PDFContentCommandPointer command = PDFContentPathCommands::createPathOperation(Operation::Exclude, second, { first });
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const PDFContentContainerPointer after = fixture.session()->getContainer(key);
    const QByteArray writtenAfter = fixture.written(key);
    QVERIFY(after != before);
    QCOMPARE(Helper::getArea(fixture.region(key)), 150.0);
    QCOMPARE(command->getText(), QStringLiteral("Exclude 2 Path(s)"));

    // Apply, revert, apply: the versions and the bytes
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.session()->getContainer(key), before);
    QCOMPARE(fixture.written(key), writtenBefore);
    QVERIFY(fixture.session()->getContainer(key)->isUnchanged());
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), writtenAfter);

    // Never merged: a second operation right after is a step of its own
    const size_t steps = fixture.session()->getUndoStack()->getCount();
    ContentPathOperationsFixture twice(createDocument("0 0 10 10 re f 5 5 10 10 re f 10 10 10 10 re f"));
    const Key twiceKey = twice.page();
    QVERIFY(twice.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, twice.node(twiceKey, Kind::Path, 0), { twice.node(twiceKey, Kind::Path, 1) })));
    QVERIFY(twice.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, twice.node(twiceKey, Kind::Path, 0), { twice.node(twiceKey, Kind::Path, 1) })));
    QCOMPARE(twice.session()->getUndoStack()->getCount(), size_t(2));
    QCOMPARE(steps, size_t(1));

    // JSON: the type, the operation, the key as "id", the others as "ids"
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value(QStringLiteral("type")).toString(), QStringLiteral("path_operation"));
    QCOMPARE(json.value(QStringLiteral("operation")).toString(), QStringLiteral("exclude"));
    QCOMPARE(json.value(QStringLiteral("id")).toString(), QStringLiteral("p1:%1").arg(second.node.value));
    QCOMPARE(json.value(QStringLiteral("ids")).toArray(), QJsonArray({ QStringLiteral("p1:%1").arg(first.node.value) }));

    // Executed on a fresh session: the same content
    ContentPathOperationsFixture replay(document);
    const Key replayKey = replay.page();
    std::vector<QString> errors;
    const PDFContentCommandPointer replayed = PDFContentCommandFactory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(replayed, errors.empty() ? "" : qPrintable(errors.front()));
    QVERIFY2(replay.execute(replayed, &errorText), qPrintable(errorText));
    QCOMPARE(replay.written(replayKey), writtenAfter);

    // Errors of the JSON with their paths (a session, where both objects exist)
    ContentPathOperationsFixture fresh(document);
    QVERIFY(fresh.page().isValid());
    QVERIFY(PDFContentCommandFactory::fromJson(json, fresh.session(), QStringLiteral("operations.items[1]"), &errors));
    QJsonObject wrong = json;
    wrong.insert(QStringLiteral("operation"), QStringLiteral("union"));
    errors.clear();
    QVERIFY(!PDFContentCommandFactory::fromJson(wrong, fresh.session(), QStringLiteral("operations.items[1]"), &errors));
    QCOMPARE(errors.size(), size_t(1));
    QVERIFY(errors.front().startsWith(QStringLiteral("operations.items[1].operation: ")));

    QJsonObject noKey = json;
    noKey.remove(QStringLiteral("id"));
    errors.clear();
    QVERIFY(!PDFContentCommandFactory::fromJson(noKey, fresh.session(), QStringLiteral("operations.items[1]"), &errors));
    QCOMPARE(errors.size(), size_t(1));
    QVERIFY(errors.front().startsWith(QStringLiteral("operations.items[1].id: ")));

    QJsonObject noOthers = json;
    noOthers.remove(QStringLiteral("ids"));
    errors.clear();
    QVERIFY(!PDFContentCommandFactory::fromJson(noOthers, fresh.session(), QStringLiteral("operations.items[1]"), &errors));
    QCOMPARE(errors.size(), size_t(1));
    QVERIFY(errors.front().startsWith(QStringLiteral("operations.items[1].ids: ")));

    QJsonObject unknown = json;
    unknown.insert(QStringLiteral("matrix"), QJsonArray({ 1, 0, 0, 1, 0, 0 }));
    errors.clear();
    QVERIFY(!PDFContentCommandFactory::fromJson(unknown, fresh.session(), QStringLiteral("operations.items[1]"), &errors));
    QCOMPARE(errors.size(), size_t(1));
}

// -------------------------------------------------------------------------------------------------
//  The color of the eyedropper
// -------------------------------------------------------------------------------------------------

void ContentPathOperationsTest::eyedropperColor()
{
    // The fill and the stroke color as the content set them (never converted, zadani_jadro.md 4.8), the color of an
    // override set by the editor, the first show of a text, a separation with its colorant, a pattern with its
    // object; whether the object paints the part; refusals of other objects
    using Eyedropper = PDFContentEyedropper;
    const QByteArray content = "1 0 0 rg 0 0 1 RG 0 0 10 10 re B 20 20 10 10 re f BT /F1 12 Tf 0.5 g 20 150 Td (A) Tj ET "
                               "BT /F1 12 Tf 1 Tr 20 100 Td (B) Tj ET /CS0 cs 0.85 sc 30 30 10 10 re f";
    ContentPathOperationsFixture fixture(Documents::createDocument(content, [](PDFDocumentBuilder* builder)
    {
        // /CS0 = [/Separation /PANTONE#20286#20C /DeviceCMYK << /FunctionType 2 /Domain [0 1] /C0 [0 0 0 0]
        // /C1 [1 0.5 0 0] /N 1 >>] (ISO 32000-2, 8.6.6.4)
        const PDFObject function = Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) }, { "Domain", Documents::createNumberArrayObject({ 0, 1 }) },
                                                                       { "C0", Documents::createNumberArrayObject({ 0, 0, 0, 0 }) }, { "C1", Documents::createNumberArrayObject({ 1, 0.5, 0, 0 }) },
                                                                       { "N", PDFObject::createInteger(1) } });
        const PDFObject separation = Documents::createArrayObject({ PDFObject::createName("Separation"), PDFObject::createName("PANTONE 286 C"), PDFObject::createName("DeviceCMYK"), function });
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", Documents::addStandardFontObject(builder, "Helvetica") } }));
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "CS0", separation } }));
        return resources;
    }));
    const Key key = fixture.page();
    const PDFContentNodeReference both = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference spot = fixture.node(key, Kind::Path, 2);
    const PDFContentNodeReference text = fixture.node(key, Kind::TextObject, 0);
    const PDFContentNodeReference outlined = fixture.node(key, Kind::TextObject, 1);

    QString errorText;
    std::optional<Eyedropper::PickedColor> fill = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), both.node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QVERIFY(fill->value.kind == PDFContentStateValue::Kind::Color);
    QCOMPARE(fill->value.color.deviceSpace, QByteArray("DeviceRGB"));
    QCOMPARE(fill->value.color.components, std::vector<PDFReal>({ 1.0, 0.0, 0.0 }));
    QCOMPARE(fill->family, QByteArray("DeviceRGB"));
    QVERIFY(fill->isPainted);
    std::optional<Eyedropper::PickedColor> stroke = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), both.node, true, &errorText);
    QVERIFY2(stroke, qPrintable(errorText));
    QCOMPARE(stroke->value.color.deviceSpace, QByteArray("DeviceRGB"));
    QCOMPARE(stroke->value.color.components, std::vector<PDFReal>({ 0.0, 0.0, 1.0 }));
    QVERIFY(stroke->isPainted);

    // "f" paints no stroke: the stroke color is there, the part is not painted
    stroke = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), second.node, true, &errorText);
    QVERIFY2(stroke, qPrintable(errorText));
    QVERIFY(!stroke->isPainted);

    // The text: 0.5 g inside of BT ... ET in front of its show; the rendering mode 1 (stroke) of the second text
    fill = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), text.node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QCOMPARE(fill->value.color.deviceSpace, QByteArray("DeviceGray"));
    QCOMPARE(fill->value.color.components, std::vector<PDFReal>({ 0.5 }));
    QVERIFY(fill->isPainted);
    fill = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), outlined.node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QVERIFY(!fill->isPainted);
    stroke = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), outlined.node, true, &errorText);
    QVERIFY2(stroke, qPrintable(errorText));
    QVERIFY(stroke->isPainted);

    // The separation: its colorant and its tint, the space as the content names it (not converted)
    fill = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), spot.node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QCOMPARE(fill->family, QByteArray("Separation"));
    QCOMPARE(fill->colorant, QByteArray("PANTONE 286 C"));
    QVERIFY(fill->value.color.deviceSpace.isEmpty());
    QVERIFY(!fill->value.color.colorSpaceObject.isNull());
    QCOMPARE(fill->value.color.components.size(), size_t(1));
    QCOMPARE(float(fill->value.color.components.front()), 0.85f);

    // A color set by the editor (the override) wins
    PDFContentStateValue cmyk;
    cmyk.kind = PDFContentStateValue::Kind::Color;
    cmyk.color.deviceSpace = "DeviceCMYK";
    cmyk.color.components = { 0.0, 0.0, 0.0, 1.0 };
    QVERIFY2(fixture.execute(PDFContentCommandFactory::createSetAppearance({ second }, { { PDFContentStateProperty::FillColor, cmyk } }), &errorText), qPrintable(errorText));
    fill = Eyedropper::getPaintColor(*fixture.session()->getContainer(key), second.node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QCOMPARE(fill->value.color.deviceSpace, QByteArray("DeviceCMYK"));
    QCOMPARE(fill->value.color.components, std::vector<PDFReal>({ 0.0, 0.0, 0.0, 1.0 }));
    QCOMPARE(fill->family, QByteArray("DeviceCMYK"));

    // The default of a page: black in DeviceGray (ISO 32000-2, 8.4.1)
    ContentPathOperationsFixture plain(createDocument("0 0 10 10 re f"));
    const Key plainKey = plain.page();
    fill = Eyedropper::getPaintColor(*plain.session()->getContainer(plainKey), plain.node(plainKey, Kind::Path, 0).node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QCOMPARE(fill->value.color.deviceSpace, QByteArray("DeviceGray"));
    QCOMPARE(fill->value.color.components, std::vector<PDFReal>({ 0.0 }));

    // A pattern: the pattern object is given (the caller decides)
    ContentPathOperationsFixture pattern(Documents::createTilingPatternDocument());
    const Key patternKey = pattern.page();
    fill = Eyedropper::getPaintColor(*pattern.session()->getContainer(patternKey), pattern.node(patternKey, Kind::Path, 0).node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QVERIFY(fill->value.color.isPattern());
    QCOMPARE(fill->family, QByteArray("Pattern"));

    // Not a path, not a text, not a node
    ContentPathOperationsFixture image(Documents::createInlineImageDocument(Documents::InlineImageVariant::Plain));
    const Key imageKey = image.page();
    errorText.clear();
    QVERIFY(!Eyedropper::getPaintColor(*image.session()->getContainer(imageKey), image.node(imageKey, Kind::Image, 0).node, false, &errorText));
    QCOMPARE(errorText, QStringLiteral("Only a path or a text has a fill and a stroke color."));
    errorText.clear();
    QVERIFY(!Eyedropper::getPaintColor(*image.session()->getContainer(imageKey), PDFContentNodeId{ 999999 }, false, &errorText));
    QCOMPARE(errorText, QStringLiteral("The object does not exist."));
}

void ContentPathOperationsTest::keyWithPatternFill()
{
    // The key fills with the tiling pattern /P1 (the documents of the patterns): Unite with the blue square keeps the
    // pattern - the result is the key at its place, "/Pattern cs /P1 scn" in front of it, the geometry the union of
    // (25, 25) - (65, 65) and (45, 45) - (85, 85): 1600 + 1600 - 400 = 2800; the blue color stays a state run
    ContentPathOperationsFixture fixture(Documents::createTilingPatternDocument("/Pattern cs /P1 scn 25 25 40 40 re f 0 0 1 rg 45 45 40 40 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference patterned = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference blue = fixture.node(key, Kind::Path, 1);
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentPathCommands::createPathOperation(Operation::Unite, patterned, { blue }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.count(key, Kind::Path), size_t(1));
    QCOMPARE(fixture.node(key, Kind::Path, 0), patterned);
    const QByteArray written = fixture.written(key);
    QVERIFY2(written.startsWith("/Pattern cs /P1 scn ") && written.endsWith(" f* 0 0 1 rg"), written.constData());
    QCOMPARE(Helper::getArea(fixture.region(key)), 2800.0);

    const std::optional<PDFContentEyedropper::PickedColor> fill = PDFContentEyedropper::getPaintColor(*fixture.session()->getContainer(key), patterned.node, false, &errorText);
    QVERIFY2(fill, qPrintable(errorText));
    QVERIFY(fill->value.color.isPattern());
    QCOMPARE(fill->family, QByteArray("Pattern"));
}

void ContentPathOperationsTest::eyedropperDisplayColor()
{
    // The color shown for a device color of an override (no profile): ISO 32000-2, 10.4.2 - DeviceCMYK (0.2, 0.4, 0.1,
    // 0.3): red = 1 - min(1, 0.2 + 0.3) = 0.5, green = 1 - min(1, 0.4 + 0.3) = 0.3, blue = 1 - min(1, 0.1 + 0.3) = 0.6;
    // (0.7, 0.9, 0, 0.5): the sums over 1 are clipped - (0, 0, 0.5); DeviceGray 0.25: (0.25, 0.25, 0.25)
    ContentPathOperationsFixture fixture(createDocument("0 0 10 10 re f 20 0 10 10 re f 40 0 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference first = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference second = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference third = fixture.node(key, Kind::Path, 2);
    const auto color = [](const QByteArray& space, std::vector<PDFReal> components)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Color;
        value.color.deviceSpace = space;
        value.color.components = std::move(components);
        return value;
    };
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentCommandFactory::createSetAppearance({ first }, { { PDFContentStateProperty::FillColor, color("DeviceCMYK", { 0.2, 0.4, 0.1, 0.3 }) } }), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentCommandFactory::createSetAppearance({ second }, { { PDFContentStateProperty::FillColor, color("DeviceCMYK", { 0.7, 0.9, 0.0, 0.5 }) } }), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentCommandFactory::createSetAppearance({ third }, { { PDFContentStateProperty::FillColor, color("DeviceGray", { 0.25 }) } }), &errorText), qPrintable(errorText));

    const struct
    {
        PDFContentNodeReference node;
        double red;
        double green;
        double blue;
    } rows[] = { { first, 0.5, 0.3, 0.6 }, { second, 0.0, 0.0, 0.5 }, { third, 0.25, 0.25, 0.25 } };
    for (const auto& row : rows)
    {
        const std::optional<PDFContentEyedropper::PickedColor> fill = PDFContentEyedropper::getPaintColor(*fixture.session()->getContainer(key), row.node.node, false, &errorText);
        QVERIFY2(fill, qPrintable(errorText));
        QVERIFY(fill->displayColor.isValid());
        // QColor keeps 16 bits per channel
        QVERIFY2(std::abs(fill->displayColor.redF() - row.red) < 1e-4 && std::abs(fill->displayColor.greenF() - row.green) < 1e-4 && std::abs(fill->displayColor.blueF() - row.blue) < 1e-4,
                 qPrintable(fill->displayColor.name()));
    }
}

QTEST_MAIN(ContentPathOperationsTest)

#include "tst_contentpathoperationstest.moc"
