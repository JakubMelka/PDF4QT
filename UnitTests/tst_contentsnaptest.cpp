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

// Edit Content, stage E3, package P32, the core (zadani_jadro.md 4.13): the snapping - the index of the targets of
// a page and the engine, which answers a point and a rectangle (pdfcontentsnap.*). The rows are those of the head of
// pdfcontentsnap.h; every expected value is worked out by hand from the hand-written content (the page of the rows is
// [0 0 600 800], the space of the queries is the default space of the page, y up). The call of the tools
// (PDFAppEditContentTool::snapPoint, snapRectangle) is tested by UnitTestsAppToolContentSkeleton and
// UnitTestsAppToolContentGrid.

#include <QtTest>

#include "contenttestdocuments.h"

#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentsnap.h"

#include <cmath>
#include <limits>

using namespace pdf;

using Documents = pdftest::ContentTestDocuments;
using Engine = PDFContentSnapEngine;
using Index = PDFContentSnapIndex;
using Kind = PDFContentSnapTargetKind;
using Feature = PDFContentSnapFeature;
using Edge = PDFContentSnapEdge;

/// A session over a page of a hand-written content
class ContentSnapTestFixture : public pdftest::ContentSessionFixture
{
public:
    explicit ContentSnapTestFixture(const pdf::PDFDocument& document) :
        pdftest::ContentSessionFixture(document)
    {
        key = loadPage(0);
    }

    /// A page with the content and no resources
    static pdf::PDFDocument createDocument(const QByteArray& content)
    {
        return Documents::createDocument(content, &Documents::createNoResources);
    }

    PDFContentContainerPointer container() const { return session()->getContainer(key); }

    std::vector<PDFContentNodeId> paths() const { return getNodeIds(key, PDFContentNodeKind::Path); }

    /// The index of the whole page in the space of the page
    PDFContentSnapIndexPointer index() const { return Index::create(*container(), PDFContentNodeId(), QTransform()); }

    PDFContentContainerKey key;
};

/// Helpers of the test
class ContentSnapTestHelper
{
public:
    ContentSnapTestHelper() = delete;

    /// The options of the rows: objects only, the page [0 0 600 800]
    static PDFContentSnapOptions options(PDFReal tolerance)
    {
        PDFContentSnapOptions result;
        result.isSnapToObjects = true;
        result.isSnapToGrid = false;
        result.isSnapToGuides = false;
        result.tolerance = tolerance;
        result.pageBox = QRectF(0.0, 0.0, 600.0, 800.0);
        return result;
    }

    static bool isSame(PDFReal actual, PDFReal expected)
    {
        const bool isSame = std::abs(actual - expected) < 1.0e-9;
        if (!isSame)
        {
            qWarning() << "value" << actual << "expected" << expected;
        }
        return isSame;
    }

    static bool isSame(const QPointF& actual, const QPointF& expected)
    {
        return isSame(actual.x(), expected.x()) && isSame(actual.y(), expected.y());
    }

    /// The content of \p count rectangles 100 200 50 20 (the same box each)
    static QByteArray manyRectangles(size_t count)
    {
        QByteArray content;
        content.reserve(qsizetype(count * 20));
        for (size_t i = 0; i < count; ++i)
        {
            content += "100 200 50 20 re f\n";
        }
        return content;
    }

    /// The rectangle of the rows: "100 200 50 20 re f"
    static QByteArray rectangle() { return QByteArrayLiteral("100 200 50 20 re f\n"); }
};

class ContentSnapTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void indexOfPath();
    void indexWithoutLineWidth();
    void indexUnderOverride();
    void indexOfText();
    void indexOfSubtreeAndSpace();
    void pointToCorner();
    void pointAxesIndependent();
    void pointOutOfTolerance();
    void pointNearestAcrossCells();
    void pointNearestInDenseCell();
    void pointTieUnderMatrix();
    void excludedWithoutBudget();
    void rectangleEdges();
    void rectangleMovingEdges();
    void rectangleCenterToPage();
    void grid();
    void guides();
    void priorityOnTie();
    void spacing();
    void spacingLabelWithAlignment();
    void excludedNodes();
    void optionsOff();
    void hostileInput();
    void bounds();
    void complexBySegments();
};

void ContentSnapTest::indexOfPath()
{
    // "100 200 50 20 re f": the box gives the lines x = 100, 125, 150 and y = 200, 210, 220 and its nine points; the
    // path gives the end points of its segments m 100 200, l 150 200, l 150 220, l 100 220 (h has none)
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    QVERIFY(fixture.container());
    const PDFContentSnapIndexPointer index = fixture.index();
    QCOMPARE(index->getContainerVersion(), fixture.container()->getVersion());
    QCOMPARE(index->getNodeCount(), size_t(1));
    QCOMPARE(index->getLineCount(), size_t(6));
    QCOMPARE(index->getPointCount(), size_t(9 + 4));
    QVERIFY(!index->isTruncated());
    QVERIFY(!index->isBoxesOnly());

    // The three vertical lines (a point far from every other candidate: the page is not given)
    PDFContentSnapOptions options = H::options(2.0);
    options.pageBox = QRectF();
    const PDFReal xs[] = { 100.0, 125.0, 150.0 };
    const Kind xKinds[] = { Kind::Edge, Kind::Center, Kind::Edge };
    const Feature xFeatures[] = { Feature::LowEdge, Feature::Middle, Feature::HighEdge };
    for (int i = 0; i < 3; ++i)
    {
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), options, QPointF(xs[i] + 1.0, 500.0));
        QVERIFY(H::isSame(result.position, QPointF(xs[i], 500.0)));
        QCOMPARE(result.horizontal.kind, xKinds[i]);
        QCOMPARE(result.horizontal.feature, xFeatures[i]);
        QCOMPARE(result.horizontal.node, fixture.paths().front());
        QVERIFY(!result.vertical.isSnapped());
    }

    // The three horizontal lines
    const PDFReal ys[] = { 200.0, 210.0, 220.0 };
    for (const PDFReal y : ys)
    {
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), options, QPointF(400.0, y - 1.5));
        QVERIFY(H::isSame(result.position, QPointF(400.0, y)));
        QVERIFY(!result.horizontal.isSnapped());
    }

    // A point of the box (the middle of the bottom edge) and an end point of the path (a corner)
    const PDFContentSnapResult middle = Engine::snapPoint(index.get(), options, QPointF(126.0, 201.0));
    QVERIFY(H::isSame(middle.position, QPointF(125.0, 200.0)));
    QCOMPARE(middle.horizontal.kind, Kind::Point);
    QCOMPARE(middle.horizontal.feature, Feature::EdgeMiddle);
    const PDFContentSnapResult center = Engine::snapPoint(index.get(), options, QPointF(124.0, 211.0));
    QVERIFY(H::isSame(center.position, QPointF(125.0, 210.0)));
    QCOMPARE(center.vertical.feature, Feature::BoxCenter);
}

void ContentSnapTest::indexWithoutLineWidth()
{
    // "10 w 100 200 50 20 re S" has the box without the line width (the painted extent would be 95 195 60 30): the same
    // lines x = 100, 125, 150, nothing at x = 95 or 155
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(QByteArrayLiteral("10 w 100 200 50 20 re S\n")));
    const PDFContentSnapIndexPointer index = fixture.index();
    QCOMPARE(index->getLineCount(), size_t(6));

    PDFContentSnapOptions options = H::options(1.0);
    options.pageBox = QRectF();
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), options, QPointF(150.5, 500.0)).position, QPointF(150.0, 500.0)));
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(155.5, 500.0)).isSnapped());
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(94.5, 500.0)).isSnapped());
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), options, QPointF(400.0, 219.5)).position, QPointF(400.0, 220.0)));
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(400.0, 225.5)).isSnapped());
}

void ContentSnapTest::indexUnderOverride()
{
    // The rectangle moved by Transform [1 0 0 1 10 0]: its box is drawn at 110 200 50 20 (x = 110, 135, 160), the
    // index of the new version of the container has the moved lines and none of the old ones. A triangle 200 300 m
    // 260 300 l 220 340 l h moved the same way: its apex (230, 340) is an end point of the path, no point of its box
    // (210 .. 270 x 300 .. 340: the middle of the top edge is 240)
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle() + QByteArrayLiteral("200 300 m 260 300 l 220 340 l h f\n")));
    const PDFContentNodeReference path{ fixture.key, fixture.paths().front() };
    const PDFContentNodeReference triangle{ fixture.key, fixture.paths().back() };
    QVERIFY(fixture.execute(PDFContentCommandFactory::createTransform({ path, triangle }, QTransform::fromTranslate(10.0, 0.0))));

    const PDFContentSnapIndexPointer index = fixture.index();
    QCOMPARE(index->getContainerVersion(), fixture.container()->getVersion());
    PDFContentSnapOptions options = H::options(1.0);
    options.pageBox = QRectF();
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), options, QPointF(110.5, 500.0)).position, QPointF(110.0, 500.0)));
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), options, QPointF(134.5, 500.0)).position, QPointF(135.0, 500.0)));
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), options, QPointF(160.5, 500.0)).position, QPointF(160.0, 500.0)));
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(125.5, 500.0)).isSnapped());
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(100.5, 500.0)).isSnapped());

    // The end points of the path are moved too: the corner (160, 220) of the rectangle, the apex (230, 340) of the
    // triangle (not at 220, 340)
    const PDFContentSnapResult corner = Engine::snapPoint(index.get(), options, QPointF(160.6, 220.6));
    QVERIFY(H::isSame(corner.position, QPointF(160.0, 220.0)));
    QCOMPARE(corner.horizontal.kind, Kind::Point);
    const PDFContentSnapResult apex = Engine::snapPoint(index.get(), options, QPointF(230.6, 340.6));
    QVERIFY(H::isSame(apex.position, QPointF(230.0, 340.0)));
    QCOMPARE(apex.horizontal.feature, Feature::PathNode);
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(220.6, 340.6)).horizontal.isSnapped());
}

void ContentSnapTest::indexOfText()
{
    // "BT /F1 10 Tf 100 300 Td (Ag) Tj ET": one line of text; its base line y = 300 is a horizontal line of the kind
    // Baseline. The box of the glyphs reaches below it (the descender of g, or the cell from -0.2 x 10 = -2 of a glyph
    // without an outline) and above it (A, or the cell up to 10), its center line at least 1.5 above y = 300, so the
    // base line is the one candidate within 1 of the bottom edge y = 300.8 of the rectangle. The rectangle is far from
    // every vertical line of the text (x 400).
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(Documents::createFontsDocument(QByteArrayLiteral("BT /F1 10 Tf 100 300 Td (Ag) Tj ET\n")));
    QVERIFY(fixture.container());
    const PDFContentSnapIndexPointer index = fixture.index();
    QCOMPARE(index->getNodeCount(), size_t(1));
    QCOMPARE(index->getLineCount(), size_t(6 + 1));

    PDFContentSnapOptions options = H::options(1.0);
    options.pageBox = QRectF();
    const PDFContentSnapResult result = Engine::snapRectangle(index.get(), options, QRectF(400.0, 300.8, 20.0, 30.0));
    QVERIFY(H::isSame(result.offset, QPointF(0.0, -0.8)));
    QCOMPARE(result.vertical.kind, Kind::Baseline);
    QCOMPARE(result.vertical.feature, Feature::Baseline);
    QCOMPARE(result.vertical.node, fixture.getNodeIds(fixture.key, PDFContentNodeKind::TextObject).front());
}

void ContentSnapTest::indexOfSubtreeAndSpace()
{
    // The root of the index is a group: only its leaves give candidates; the space of the queries is the space of the
    // container scaled by 2 (the box 100 200 50 20 of the group is 200 400 100 40 there)
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(QByteArrayLiteral("q 100 200 50 20 re f Q 300 300 10 10 re f\n")));
    const std::vector<PDFContentNodeId> groups = fixture.getNodeIds(fixture.key, PDFContentNodeKind::Group);
    QCOMPARE(groups.size(), size_t(1));

    const PDFContentSnapIndexPointer index = Index::create(*fixture.container(), groups.front(), QTransform::fromScale(2.0, 2.0));
    QCOMPARE(index->getNodeCount(), size_t(1));
    PDFContentSnapOptions options = H::options(1.0);
    options.pageBox = QRectF();
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), options, QPointF(300.5, 1000.0)).position, QPointF(300.0, 1000.0)));
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), options, QPointF(1000.0, 439.5)).position, QPointF(1000.0, 440.0)));
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(600.5, 1000.0)).isSnapped());     // the other rectangle (x 300 .. 310 scaled)
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(150.5, 1000.0)).isSnapped());     // the unscaled right edge

    // An unknown root: no candidates
    QCOMPARE(Index::create(*fixture.container(), PDFContentNodeId{ 999999 }, QTransform())->getNodeCount(), size_t(0));
}

void ContentSnapTest::pointToCorner()
{
    // The point (151.5, 221) with the tolerance 3 snaps to the corner (150, 220): a point in both axes
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(3.0), QPointF(151.5, 221.0));
    QVERIFY(H::isSame(result.position, QPointF(150.0, 220.0)));
    QVERIFY(H::isSame(result.offset, QPointF(-1.5, -1.0)));
    QCOMPARE(result.horizontal.kind, Kind::Point);
    QCOMPARE(result.vertical.kind, Kind::Point);
    QCOMPARE(result.horizontal.node, fixture.paths().front());
    QVERIFY(result.horizontal.feature == Feature::Corner || result.horizontal.feature == Feature::PathNode);
}

void ContentSnapTest::pointAxesIndependent()
{
    // (151.5, 400) snaps x to the edge x = 150; y stays 400 (it lies on the center line y = 400 of the page: distance 0)
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(3.0), QPointF(151.5, 400.0));
    QVERIFY(H::isSame(result.position, QPointF(150.0, 400.0)));
    QCOMPARE(result.horizontal.kind, Kind::Edge);
    QCOMPARE(result.horizontal.feature, Feature::HighEdge);

    // (151.5, 390): nothing near in y - x snaps alone, y is not snapped
    const PDFContentSnapResult alone = Engine::snapPoint(index.get(), H::options(3.0), QPointF(151.5, 390.0));
    QVERIFY(H::isSame(alone.position, QPointF(150.0, 390.0)));
    QCOMPARE(alone.horizontal.kind, Kind::Edge);
    QVERIFY(!alone.vertical.isSnapped());

    // The guide line of the x snap: the edge x = 150 from the bottom of the box (200) to the point (390)
    QVERIFY(H::isSame(alone.horizontal.line.p1(), QPointF(150.0, 200.0)));
    QVERIFY(H::isSame(alone.horizontal.line.p2(), QPointF(150.0, 390.0)));
}

void ContentSnapTest::pointOutOfTolerance()
{
    // (154, 224) is 4 from x = 150 and y = 220: with the tolerance 3 it stays
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(3.0), QPointF(154.0, 224.0));
    QVERIFY(!result.isSnapped());
    QVERIFY(H::isSame(result.position, QPointF(154.0, 224.0)));
    QVERIFY(H::isSame(result.offset, QPointF(0.0, 0.0)));

    // Exactly at the tolerance it snaps (the tolerance is included)
    QVERIFY(H::isSame(Engine::snapPoint(index.get(), H::options(4.0), QPointF(154.0, 390.0)).position, QPointF(150.0, 390.0)));
}

void ContentSnapTest::pointNearestAcrossCells()
{
    // Tolerance 3, CELL_SIZE 64. The cell (0, 0) holds 8 squares "6i 30 4 4 re f" (13 points each, 104 points: none
    // within 3 of the query) and the start (30, 0) of the path "30 0 m 64.5 10 l 100 0 l 110 40 l S", whose node
    // (64.5, 10) lies in the cell (1, 0), 1 from the query (63.5, 10). The node lies on no line of the box of the path
    // (x = 30, 70, 110; y = 0, 20, 40) and of the squares: only the point snaps it. Expected: (64.5, 10), kind Point,
    // feature PathNode - with the path in front of the squares and behind them.
    using H = ContentSnapTestHelper;
    QByteArray squares;
    for (int i = 0; i < 8; ++i)
    {
        squares += QByteArray::number(6 * i) + " 30 4 4 re f\n";
    }
    const QByteArray path = "30 0 m 64.5 10 l 100 0 l 110 40 l S\n";

    for (const QByteArray& content : { squares + path, path + squares })
    {
        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(content));
        const PDFContentSnapIndexPointer index = fixture.index();
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(3.0), QPointF(63.5, 10.0));
        QVERIFY(H::isSame(result.position, QPointF(64.5, 10.0)));
        QCOMPARE(result.horizontal.kind, Kind::Point);
        QCOMPARE(result.horizontal.feature, Feature::PathNode);
        QCOMPARE(result.vertical.kind, Kind::Point);
        QVERIFY(result.comparedCandidates <= Engine::MAXIMUM_QUERY_PROBES * Engine::MAXIMUM_QUERY_CANDIDATES);
    }

    // A tie: the corner (150, 220) of the box of "100 200 50 20 re f" is a node of the path too. The head of
    // pdfcontentsnap.h: the corner of the box wins (the frame -pen: "Corner of ..."), from either side of the point
    ContentSnapTestFixture tie(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer tieIndex = tie.index();
    for (const QPointF& query : { QPointF(151.5, 221.0), QPointF(148.5, 219.0) })
    {
        const PDFContentSnapResult result = Engine::snapPoint(tieIndex.get(), H::options(3.0), query);
        QVERIFY(H::isSame(result.position, QPointF(150.0, 220.0)));
        QCOMPARE(result.horizontal.feature, Feature::Corner);
    }
}

void ContentSnapTest::pointNearestInDenseCell()
{
    // Tolerance 3, the query (32, 32). One path: from (200, 300) to 70 nodes at y = 34.5 with x from 29.1 to 34.9
    // (each at least 2.5 from the query), then the node (32.3, 32.2), 0.36 from the query - the nearest point, written
    // last. Its box (29.1 ... 200, 32.2 ... 300) gives the point (29.1, 32.2) within the tolerance (2.91 away). The cell
    // (0, 0) holds more than MAXIMUM_QUERY_CANDIDATES points within the tolerance in x; the nearest one wins: (32.3,
    // 32.2), kind Point, feature PathNode - and the same for the path written in the reverse order.
    using H = ContentSnapTestHelper;
    std::vector<QPointF> nodes = { QPointF(200.0, 300.0) };
    for (int k = 0; k < 70; ++k)
    {
        nodes.push_back(QPointF(29.1 + k * 5.8 / 69.0, 34.5));
    }
    nodes.push_back(QPointF(32.3, 32.2));
    QVERIFY(nodes.size() > Engine::MAXIMUM_QUERY_CANDIDATES);

    for (const bool isReversed : { false, true })
    {
        std::vector<QPointF> ordered = nodes;
        if (isReversed)
        {
            std::reverse(ordered.begin(), ordered.end());
        }

        QByteArray content;
        for (size_t i = 0; i < ordered.size(); ++i)
        {
            content += QByteArray::number(ordered[i].x(), 'f', 4) + " " + QByteArray::number(ordered[i].y(), 'f', 4) + (i == 0 ? " m\n" : " l\n");
        }
        content += "S\n";

        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(content));
        const PDFContentSnapIndexPointer index = fixture.index();
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(3.0), QPointF(32.0, 32.0));
        QVERIFY(H::isSame(result.position, QPointF(32.3, 32.2)));
        QCOMPARE(result.horizontal.kind, Kind::Point);
        QCOMPARE(result.horizontal.feature, Feature::PathNode);
        QVERIFY(result.comparedCandidates <= Engine::MAXIMUM_QUERY_PROBES * Engine::MAXIMUM_QUERY_CANDIDATES);
    }

    // The budget reached: the query (32, 32), a column of 100 nodes at x = 32.01, y = 34.00, 34.01, ... 34.99 (its box
    // has no width: its 9 points lie at (32.01, 34), (32.01, 34.495), (32.01, 34.99)), and a triangle 33 32.1 m 33.5
    // 32.1 l 33 32.6 l h, whose corner (33, 32.1) is the nearest point (1.005 away). The points nearest in x are the 109
    // of the column (|dx| 0.01), taken in the order of the index (by y upward); the probe compares MAXIMUM_QUERY_CANDIDATES
    // = 64 of them - from y = 34 to about 34.6 - and stops: the answer is the nearest of those, the bottom of the column
    // (32.01, 34), 2.00002 away, where a corner of the box and the first node of the column coincide - the corner wins.
    // The triangle is never compared (it is 1 away in x).
    {
        QByteArray column = "32.01 34 m\n";
        for (int k = 1; k < 100; ++k)
        {
            column += "32.01 " + QByteArray::number(34.0 + k * 0.01, 'f', 2) + " l\n";
        }
        column += "S\n";
        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(column + "33 32.1 m 33.5 32.1 l 33 32.6 l h f\n"));
        const PDFContentSnapIndexPointer index = fixture.index();
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(3.0), QPointF(32.0, 32.0));
        QVERIFY(H::isSame(result.position, QPointF(32.01, 34.0)));
        QCOMPARE(result.horizontal.kind, Kind::Point);
        QCOMPARE(result.horizontal.feature, Feature::Corner);
        QCOMPARE(result.horizontal.node, fixture.paths().front());
    }
}

void ContentSnapTest::pointTieUnderMatrix()
{
    // The corner (150, 220) of the box of "100 200 50 20 re f" is a node of the path too. In the space scaled by 1 / 3
    // the corner of the box is mapped as the rectangle (100 / 3 + 50 / 3 for its right edge) and the node as the point
    // (150 / 3): two doubles, which need not be equal - the tie of the distances is decided within 1e-9, the corner of
    // the box wins (the head of pdfcontentsnap.h), from either side of the point. Expected (50, 220 / 3), Corner.
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    for (const PDFReal scale : { 1.0 / 3.0, 0.1, 1.0 / 7.0 })
    {
        const PDFContentSnapIndexPointer index = Index::create(*fixture.container(), PDFContentNodeId(), QTransform::fromScale(scale, scale));
        const QPointF corner(150.0 * scale, 220.0 * scale);
        for (const QPointF& offset : { QPointF(0.4, 0.3), QPointF(-0.3, -0.4), QPointF(0.35, -0.2), QPointF(-0.2, 0.35) })
        {
            PDFContentSnapOptions options = H::options(0.6);
            options.pageBox = QRectF();
            const PDFContentSnapResult result = Engine::snapPoint(index.get(), options, corner + offset);
            QVERIFY(H::isSame(result.position, corner));
            QCOMPARE(result.horizontal.kind, Kind::Point);
            QCOMPARE(result.horizontal.feature, Feature::Corner);
        }
    }
}

void ContentSnapTest::excludedWithoutBudget()
{
    // The candidates of an excluded node (the dragged object) do not use up the budget of a probe.
    // Points: the column of the row pointNearestInDenseCell (109 points at x = 32.01, |dx| 0.01) is excluded; the
    // triangle's corner (33, 32.1) is the nearest point of the others: the query (32, 32) snaps to it (Corner).
    using H = ContentSnapTestHelper;
    QByteArray column = "32.01 34 m\n";
    for (int k = 1; k < 100; ++k)
    {
        column += "32.01 " + QByteArray::number(34.0 + k * 0.01, 'f', 2) + " l\n";
    }
    column += "S\n";
    {
        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(column + "33 32.1 m 33.5 32.1 l 33 32.6 l h f\n"));
        const PDFContentSnapIndexPointer index = fixture.index();
        PDFContentSnapOptions options = H::options(3.0);
        options.excludedNodes = { fixture.paths().front() };
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), options, QPointF(32.0, 32.0));
        QVERIFY(H::isSame(result.position, QPointF(33.0, 32.1)));
        QCOMPARE(result.horizontal.kind, Kind::Point);
        QCOMPARE(result.horizontal.node, fixture.paths().back());
    }

    // Lines: 25 excluded rectangles "x 500 0.001 10 re f", x = 32.01 + 0.01 i, give 75 vertical lines within 0.27 of
    // x = 32; the left edge x = 33 of the rectangle "33 600 5 5 re f" is the nearest line of the others. The query
    // (32, 300) has no point and no horizontal line within 3: x snaps to 33 (LowEdge of that rectangle), y stays.
    {
        QByteArray content;
        for (int i = 0; i < 25; ++i)
        {
            content += QByteArray::number(32.01 + 0.01 * i, 'f', 2) + " 500 0.001 10 re f\n";
        }
        content += "33 600 5 5 re f\n";
        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(content));
        const PDFContentSnapIndexPointer index = fixture.index();
        const std::vector<PDFContentNodeId> paths = fixture.paths();
        PDFContentSnapOptions options = H::options(3.0);
        options.excludedNodes = std::set<PDFContentNodeId>(paths.cbegin(), paths.cend() - 1);
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), options, QPointF(32.0, 300.0));
        QVERIFY(H::isSame(result.position, QPointF(33.0, 300.0)));
        QCOMPARE(result.horizontal.kind, Kind::Edge);
        QCOMPARE(result.horizontal.feature, Feature::LowEdge);
        QCOMPARE(result.horizontal.node, paths.back());
        QVERIFY(!result.vertical.isSnapped());
    }
}

void ContentSnapTest::rectangleEdges()
{
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();

    // (148.6, 300, 40, 10): its left edge 148.6 snaps to x = 150 by (1.4, 0); y 300, 305, 310 has nothing within 3
    const PDFContentSnapResult left = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(148.6, 300.0, 40.0, 10.0));
    QVERIFY(H::isSame(left.offset, QPointF(1.4, 0.0)));
    QCOMPARE(left.horizontal.kind, Kind::Edge);
    QCOMPARE(left.horizontal.feature, Feature::HighEdge);
    QVERIFY(!left.vertical.isSnapped());
    QVERIFY(H::isSame(left.position, QPointF(150.0, 300.0)));

    // (58.8, 300, 40, 10): its right edge 98.8 snaps to x = 100 by (1.2, 0)
    const PDFContentSnapResult right = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(58.8, 300.0, 40.0, 10.0));
    QVERIFY(H::isSame(right.offset, QPointF(1.2, 0.0)));
    QCOMPARE(right.horizontal.feature, Feature::LowEdge);

    // The nearer of two candidates wins: (99, 300, 52.5, 10) - left 99 -> 100 is 1, right 151.5 -> 150 is 1.5, center
    // 125.25 -> 125 is 0.25: the center
    const PDFContentSnapResult center = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(99.0, 300.0, 52.5, 10.0));
    QVERIFY(H::isSame(center.offset, QPointF(-0.25, 0.0)));
    QCOMPARE(center.horizontal.kind, Kind::Center);

    // The guide line: x = 125 over the box (y 200 .. 220) and the moved rectangle (y 300 .. 310)
    QVERIFY(H::isSame(center.horizontal.line.p1(), QPointF(125.0, 200.0)));
    QVERIFY(H::isSame(center.horizontal.line.p2(), QPointF(125.0, 310.0)));
}

void ContentSnapTest::rectangleMovingEdges()
{
    // (98.8, 300, 49.9, 10): left 98.8 -> 100 is 1.2, right 148.7 -> 150 is 1.3. A move takes the left edge, a resize by
    // the handle Right only the right edge.
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    const QRectF rectangle(98.8, 300.0, 49.9, 10.0);
    QVERIFY(H::isSame(Engine::snapRectangle(index.get(), H::options(3.0), rectangle).offset, QPointF(1.2, 0.0)));
    const PDFContentSnapResult right = Engine::snapRectangle(index.get(), H::options(3.0), rectangle, Edge::Right);
    QVERIFY(H::isSame(right.offset, QPointF(1.3, 0.0)));
    QCOMPARE(right.horizontal.feature, Feature::HighEdge);
    QVERIFY(!Engine::snapRectangle(index.get(), H::options(3.0), rectangle, Edge::Top).isSnapped());
}

void ContentSnapTest::rectangleCenterToPage()
{
    // (279, 300, 40, 10): its center 299 snaps to the center line x = 300 of the page by (1, 0)
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    const PDFContentSnapResult result = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(279.0, 300.0, 40.0, 10.0));
    QVERIFY(H::isSame(result.offset, QPointF(1.0, 0.0)));
    QCOMPARE(result.horizontal.kind, Kind::PageCenter);
    QVERIFY(!result.horizontal.node.isValid());

    // The guide line over the page (y 0 .. 800)
    QVERIFY(H::isSame(result.horizontal.line.p1(), QPointF(300.0, 0.0)));
    QVERIFY(H::isSame(result.horizontal.line.p2(), QPointF(300.0, 800.0)));

    // The edge of the page: the left edge 1.5 -> 0
    const PDFContentSnapResult edge = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(1.5, 600.0, 10.0, 10.0));
    QVERIFY(H::isSame(edge.offset, QPointF(-1.5, 0.0)));
    QCOMPARE(edge.horizontal.kind, Kind::PageEdge);
    QCOMPARE(edge.horizontal.feature, Feature::LowEdge);
}

void ContentSnapTest::grid()
{
    // Spacing 36, origin (0, 0): the point (37.5, 70.8) snaps to the crossing (36, 72), each axis by itself
    using H = ContentSnapTestHelper;
    PDFContentSnapOptions options = H::options(3.0);
    options.isSnapToObjects = false;
    options.isSnapToGrid = true;
    options.gridSpacing = 36.0;
    options.gridOrigin = QPointF(0.0, 0.0);
    const PDFContentSnapResult result = Engine::snapPoint(nullptr, options, QPointF(37.5, 70.8));
    QVERIFY(H::isSame(result.position, QPointF(36.0, 72.0)));
    QCOMPARE(result.horizontal.kind, Kind::Grid);
    QCOMPARE(result.vertical.kind, Kind::Grid);

    // The origin (0, 800) of the top left corner: the lines y = 800 - 36 k (8, 44, 80, ..., 764): 70.8 is 9.2 from 80, so
    // y stays; 765.2 snaps to 764
    options.gridOrigin = QPointF(0.0, 800.0);
    const PDFContentSnapResult top = Engine::snapPoint(nullptr, options, QPointF(37.5, 70.8));
    QVERIFY(H::isSame(top.position, QPointF(36.0, 70.8)));
    QVERIFY(!top.vertical.isSnapped());
    QVERIFY(H::isSame(Engine::snapPoint(nullptr, options, QPointF(37.5, 765.2)).position, QPointF(36.0, 764.0)));
    QVERIFY(H::isSame(Engine::snapPoint(nullptr, options, QPointF(37.5, 46.0)).position, QPointF(36.0, 44.0)));

    // A rectangle: its bottom edge 71 snaps to 72 (origin (0, 0)), its left edge 35 to 36
    options.gridOrigin = QPointF(0.0, 0.0);
    const PDFContentSnapResult rectangle = Engine::snapRectangle(nullptr, options, QRectF(35.0, 71.0, 10.0, 10.0));
    QVERIFY(H::isSame(rectangle.offset, QPointF(1.0, 1.0)));
}

void ContentSnapTest::guides()
{
    // A vertical guide at x = 175: the left edge 173.2 of the rectangle snaps by 1.8; a horizontal guide at y = 282
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    PDFContentSnapOptions options = H::options(3.0);
    options.isSnapToGuides = true;
    options.verticalGuides = { 175.0 };
    options.horizontalGuides = { 282.0 };
    const PDFContentSnapResult result = Engine::snapRectangle(index.get(), options, QRectF(173.2, 300.0, 10.0, 10.0));
    QVERIFY(H::isSame(result.offset, QPointF(1.8, 0.0)));
    QCOMPARE(result.horizontal.kind, Kind::Guide);
    QVERIFY(!result.horizontal.node.isValid());

    const PDFContentSnapResult point = Engine::snapPoint(index.get(), options, QPointF(500.0, 283.0));
    QVERIFY(H::isSame(point.position, QPointF(500.0, 282.0)));
    QCOMPARE(point.vertical.kind, Kind::Guide);

    // At most MAXIMUM_GUIDES of each direction: a guide behind them is ignored
    std::vector<PDFReal> many(Engine::MAXIMUM_GUIDES, 10000.0);
    many.push_back(175.0);
    options.verticalGuides = many;
    QVERIFY(!Engine::snapRectangle(index.get(), options, QRectF(173.2, 300.0, 10.0, 10.0)).horizontal.isSnapped());
}

void ContentSnapTest::priorityOnTie()
{
    // An object line and a grid line at the same distance: the left edge 104 (only the left edge moves) is 4 from the
    // edge x = 100 of the object and 4 from the grid line x = 108 (36 x 3): the object wins (the order objects, guides,
    // page, grid)
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    PDFContentSnapOptions options = H::options(5.0);
    options.isSnapToGrid = true;
    options.gridSpacing = 36.0;
    const PDFContentSnapResult objectAndGrid = Engine::snapRectangle(index.get(), options, QRectF(104.0, 600.0, 10.0, 10.0), Edge::Left);
    QVERIFY(H::isSame(objectAndGrid.offset, QPointF(-4.0, 0.0)));
    QCOMPARE(objectAndGrid.horizontal.kind, Kind::Edge);

    // A guide and the page: the left edge 302 is 2 from the guide 304 and 2 from the center line 300 of the page: the guide
    options.isSnapToGrid = false;
    options.isSnapToGuides = true;
    options.verticalGuides = { 304.0 };
    const PDFContentSnapResult guideAndPage = Engine::snapRectangle(index.get(), options, QRectF(302.0, 600.0, 10.0, 10.0), Edge::Left);
    QVERIFY(H::isSame(guideAndPage.offset, QPointF(2.0, 0.0)));
    QCOMPARE(guideAndPage.horizontal.kind, Kind::Guide);

    // An object and a guide: 104 between the edge 100 and the guide 108 - the object
    options.verticalGuides = { 108.0 };
    QCOMPARE(Engine::snapRectangle(index.get(), options, QRectF(104.0, 600.0, 10.0, 10.0), Edge::Left).horizontal.kind, Kind::Edge);

    // The page and the grid: 4 between the page edge 0 and the grid line 8 (spacing 8, origin 0): the page
    options.isSnapToGuides = false;
    options.isSnapToGrid = true;
    options.gridSpacing = 8.0;
    const PDFContentSnapResult pageAndGrid = Engine::snapRectangle(index.get(), options, QRectF(4.0, 600.0, 10.0, 10.0), Edge::Left);
    QVERIFY(H::isSame(pageAndGrid.offset, QPointF(-4.0, 0.0)));
    QCOMPARE(pageAndGrid.horizontal.kind, Kind::PageEdge);
}

void ContentSnapTest::spacing()
{
    // A (100, 500, 50, 20) and B (100, 460, 50, 20) have the gap 20 (B top 480, A bottom 500). The rectangle
    // (100, 418.7, 50, 20) is 21.3 below B; it snaps by (0, 1.3) to the gap 20 below B (its top 440). Its x is aligned
    // with A and B already (offset 0). One label: the gap 20 in y to B, at x = 125 from y 440 to 460.
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(QByteArrayLiteral("100 500 50 20 re f\n100 460 50 20 re f\n")));
    const PDFContentSnapIndexPointer index = fixture.index();
    const std::vector<PDFContentNodeId> paths = fixture.paths();
    QCOMPARE(paths.size(), size_t(2));

    const PDFContentSnapResult result = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(100.0, 418.7, 50.0, 20.0));
    QVERIFY(H::isSame(result.offset, QPointF(0.0, 1.3)));
    QCOMPARE(result.vertical.kind, Kind::Spacing);
    QCOMPARE(result.vertical.node, paths[1]);
    QCOMPARE(result.horizontal.kind, Kind::Edge);
    QCOMPARE(result.spacings.size(), size_t(1));
    QVERIFY(H::isSame(result.spacings.front().length, 20.0));
    QCOMPARE(result.spacings.front().node, paths[1]);
    QVERIFY(H::isSame(result.spacings.front().line.p1(), QPointF(125.0, 440.0)));
    QVERIFY(H::isSame(result.spacings.front().line.p2(), QPointF(125.0, 460.0)));

    // The same above A: the rectangle (100, 541.2, 50, 20) is 21.2 above A; it snaps by -1.2 (its bottom 540 = A top 520
    // + 20). The label goes from the edge of the rectangle (540) down to the edge of A (520).
    const PDFContentSnapResult above = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(100.0, 541.2, 50.0, 20.0));
    QVERIFY(H::isSame(above.offset, QPointF(0.0, -1.2)));
    QCOMPARE(above.vertical.node, paths[0]);
    QCOMPARE(above.spacings.size(), size_t(1));
    QVERIFY(H::isSame(above.spacings.front().line.p1(), QPointF(125.0, 540.0)));
    QVERIFY(H::isSame(above.spacings.front().line.p2(), QPointF(125.0, 520.0)));

    // An alignment of the same axis wins over a spacing: the top edge 438.7 of the first rectangle reaches a horizontal
    // guide at y = 436.7 by -2, farther than the spacing (1.3) - the alignment wins
    PDFContentSnapOptions options = H::options(3.0);
    options.isSnapToGuides = true;
    options.horizontalGuides = { 436.7 };
    const PDFContentSnapResult guide = Engine::snapRectangle(index.get(), options, QRectF(100.0, 418.7, 50.0, 20.0));
    QVERIFY(H::isSame(guide.offset, QPointF(0.0, -2.0)));
    QCOMPARE(guide.vertical.kind, Kind::Guide);
}

void ContentSnapTest::spacingLabelWithAlignment()
{
    // The frame -snapping: the rectangle (101.2, 450, 30, 10) is aligned in x (its left edge to x = 100 of A by -1.2);
    // the label is its gap in y to the nearest box A (100, 500, 50, 20): 500 - 460 = 40, at the middle of the overlap in
    // x (100 .. 130): x = 115
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(QByteArrayLiteral("100 500 50 20 re f\n")));
    const PDFContentSnapIndexPointer index = fixture.index();
    const PDFContentSnapResult result = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(101.2, 450.0, 30.0, 10.0));
    QVERIFY(H::isSame(result.offset, QPointF(-1.2, 0.0)));
    QVERIFY(!result.vertical.isSnapped());
    QCOMPARE(result.spacings.size(), size_t(1));
    QVERIFY(H::isSame(result.spacings.front().length, 40.0));
    QCOMPARE(result.spacings.front().node, fixture.paths().front());
    QVERIFY(H::isSame(result.spacings.front().line.p1(), QPointF(115.0, 460.0)));
    QVERIFY(H::isSame(result.spacings.front().line.p2(), QPointF(115.0, 500.0)));

    // Nothing snapped (x 113, 121, 129 are 4 or more from 100, 125, 150): no label
    const PDFContentSnapResult free = Engine::snapRectangle(index.get(), H::options(3.0), QRectF(113.0, 450.0, 16.0, 10.0));
    QVERIFY(!free.isSnapped());
    QVERIFY(free.spacings.empty());
}

void ContentSnapTest::excludedNodes()
{
    // The candidates of an excluded node do not snap (the moved object does not attract itself); the page still does
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    PDFContentSnapOptions options = H::options(3.0);
    options.excludedNodes = { fixture.paths().front() };
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(151.5, 221.0)).isSnapped());
    QVERIFY(!Engine::snapRectangle(index.get(), options, QRectF(148.6, 300.0, 40.0, 10.0)).isSnapped());
    QCOMPARE(Engine::snapRectangle(index.get(), options, QRectF(279.0, 300.0, 40.0, 10.0)).horizontal.kind, Kind::PageCenter);
}

void ContentSnapTest::optionsOff()
{
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();

    // Objects off: neither the index nor the page
    PDFContentSnapOptions options = H::options(3.0);
    options.isSnapToObjects = false;
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(151.5, 221.0)).isSnapped());
    QVERIFY(!Engine::snapRectangle(index.get(), options, QRectF(279.0, 300.0, 40.0, 10.0)).isSnapped());

    // The grid off (its spacing set): nothing
    options.gridSpacing = 36.0;
    QVERIFY(!Engine::snapPoint(index.get(), options, QPointF(37.5, 70.8)).isSnapped());

    // The guides off (a guide set): nothing
    options.verticalGuides = { 175.0 };
    QVERIFY(!Engine::snapRectangle(index.get(), options, QRectF(173.2, 300.0, 10.0, 10.0)).isSnapped());

    // Each one on alone snaps
    options.isSnapToGuides = true;
    QCOMPARE(Engine::snapRectangle(index.get(), options, QRectF(173.2, 300.0, 10.0, 10.0)).horizontal.kind, Kind::Guide);
    options.isSnapToGuides = false;
    options.isSnapToGrid = true;
    QCOMPARE(Engine::snapPoint(index.get(), options, QPointF(37.5, 70.8)).horizontal.kind, Kind::Grid);
}

void ContentSnapTest::hostileInput()
{
    using H = ContentSnapTestHelper;
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::rectangle()));
    const PDFContentSnapIndexPointer index = fixture.index();
    const PDFReal nan = std::numeric_limits<PDFReal>::quiet_NaN();
    const PDFReal infinity = std::numeric_limits<PDFReal>::infinity();

    // A query, which is not finite: unchanged
    const PDFContentSnapResult notFinite = Engine::snapPoint(index.get(), H::options(3.0), QPointF(nan, 221.0));
    QVERIFY(!notFinite.isSnapped());
    QVERIFY(!Engine::snapRectangle(index.get(), H::options(3.0), QRectF(148.6, 300.0, infinity, 10.0)).isSnapped());

    // The tolerance 0, a negative and a NaN tolerance: unchanged
    for (const PDFReal tolerance : { 0.0, -3.0, nan, infinity })
    {
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(tolerance), QPointF(151.5, 221.0));
        QVERIFY(!result.isSnapped());
        QVERIFY(H::isSame(result.position, QPointF(151.5, 221.0)));
    }

    // A NaN or a negative spacing of the grid: no grid
    PDFContentSnapOptions options = H::options(3.0);
    options.isSnapToObjects = false;
    options.isSnapToGrid = true;
    for (const PDFReal spacing : { nan, 0.0, -36.0, infinity })
    {
        options.gridSpacing = spacing;
        QVERIFY(!Engine::snapPoint(nullptr, options, QPointF(37.5, 70.8)).isSnapped());
    }

    // A guide, which is not finite, is skipped
    options.isSnapToGrid = false;
    options.isSnapToGuides = true;
    options.verticalGuides = { nan, infinity };
    QVERIFY(!Engine::snapPoint(nullptr, options, QPointF(37.5, 70.8)).isSnapped());

    // An empty container, a singular matrix of the space: an index without candidates
    ContentSnapTestFixture empty(ContentSnapTestFixture::createDocument(QByteArray()));
    QCOMPARE(empty.index()->getNodeCount(), size_t(0));
    QVERIFY(!Engine::snapPoint(empty.index().get(), H::options(3.0), QPointF(151.5, 221.0)).isSnapped());
    QCOMPARE(Index::create(*fixture.container(), PDFContentNodeId(), QTransform(0.0, 0.0, 0.0, 0.0, 0.0, 0.0))->getNodeCount(), size_t(0));
    QCOMPARE(Index::create(*fixture.container(), PDFContentNodeId(), QTransform(nan, 0.0, 0.0, 1.0, 0.0, 0.0))->getNodeCount(), size_t(0));

    // No index: the page still snaps
    QCOMPARE(Engine::snapRectangle(nullptr, H::options(3.0), QRectF(279.0, 300.0, 40.0, 10.0)).horizontal.kind, Kind::PageCenter);
}

void ContentSnapTest::bounds()
{
    using H = ContentSnapTestHelper;

    // COMPLEX_NODES rectangles: every one gives its box and its four end points; one more: boxes only
    {
        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::manyRectangles(Index::COMPLEX_NODES)));
        const PDFContentSnapIndexPointer index = fixture.index();
        QVERIFY(!index->isBoxesOnly());
        QCOMPARE(index->getPointCount(), Index::COMPLEX_NODES * (9 + 4));
    }
    {
        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::manyRectangles(Index::COMPLEX_NODES + 1)));
        const PDFContentSnapIndexPointer index = fixture.index();
        QVERIFY(index->isBoxesOnly());
        QCOMPARE(index->getPointCount(), (Index::COMPLEX_NODES + 1) * 9);
        QVERIFY(!index->isTruncated());
    }

    // MAXIMUM_NODES + 10 rectangles: the first MAXIMUM_NODES give candidates, the index says isTruncated
    ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(H::manyRectangles(Index::MAXIMUM_NODES + 10)));
    const PDFContentSnapIndexPointer index = fixture.index();
    QVERIFY(index->isTruncated());
    QVERIFY(index->isBoxesOnly());
    QCOMPARE(index->getNodeCount(), Index::MAXIMUM_NODES);
    QCOMPARE(index->getLineCount(), Index::MAXIMUM_NODES * 6);

    // A query still snaps
    PDFContentSnapOptions options = H::options(3.0);
    const PDFContentSnapResult snapped = Engine::snapRectangle(index.get(), options, QRectF(148.6, 300.0, 40.0, 10.0));
    QVERIFY(H::isSame(snapped.offset, QPointF(1.4, 0.0)));

    // Every node excluded: each probe compares at most MAXIMUM_QUERY_CANDIDATES of the 100 000 candidates at the same
    // place and nothing of the objects snaps; the rectangle (100, 222, 50, 20) has all six lines and both spacing sides
    // full of candidates
    const std::vector<PDFContentNodeId> paths = fixture.paths();
    options.excludedNodes.insert(paths.cbegin(), paths.cend());
    options.pageBox = QRectF();
    const PDFContentSnapResult excluded = Engine::snapRectangle(index.get(), options, QRectF(100.0, 222.0, 50.0, 20.0));
    QVERIFY(!excluded.isSnapped());
    QVERIFY(excluded.comparedCandidates > 0);
    QVERIFY(excluded.comparedCandidates <= Engine::MAXIMUM_QUERY_PROBES * Engine::MAXIMUM_QUERY_CANDIDATES);
    const PDFContentSnapResult point = Engine::snapPoint(index.get(), options, QPointF(101.0, 201.0));
    QVERIFY(!point.isSnapped());
    QVERIFY(point.comparedCandidates <= Engine::MAXIMUM_QUERY_PROBES * Engine::MAXIMUM_QUERY_CANDIDATES);
}

void ContentSnapTest::complexBySegments()
{
    // zadani.md QE.10: a page is complex with 20 000 objects OR 500 000 segments of paths. Two paths: one of n
    // rectangles "0 0 1 1 re" (5 segments each: m, three l, h - ISO 32000-2, 8.5.2.1) - more than MAXIMUM_PATH_POINTS
    // end points, so it gives its box only (9 points) -, and "300 300 10 10 re f" (5 segments; its box and its 4 end
    // points). n = 99 999: 499 995 + 5 = 500 000 segments, not complex: 9 + 9 + 4 = 22 points. n = 100 000: 500 005
    // segments, complex: boxes only, 18 points.
    using H = ContentSnapTestHelper;
    for (const int count : { 99999, 100000 })
    {
        QByteArray content;
        content.reserve(qsizetype(count) * 11 + 32);
        for (int i = 0; i < count; ++i)
        {
            content += "0 0 1 1 re\n";
        }
        content += "f\n300 300 10 10 re f\n";

        ContentSnapTestFixture fixture(ContentSnapTestFixture::createDocument(content));
        const PDFContentSnapIndexPointer index = fixture.index();
        QCOMPARE(index->getNodeCount(), size_t(2));
        const bool isComplex = count == 100000;
        QCOMPARE(index->isBoxesOnly(), isComplex);
        QCOMPARE(index->getPointCount(), size_t(isComplex ? 18 : 22));

        // A query still snaps to the corner (300, 310) of the small path (a corner of its box in both cases)
        const PDFContentSnapResult result = Engine::snapPoint(index.get(), H::options(2.0), QPointF(301.0, 309.5));
        QVERIFY(H::isSame(result.position, QPointF(300.0, 310.0)));
        QCOMPARE(result.horizontal.kind, Kind::Point);
    }
}

QTEST_MAIN(ContentSnapTest)

#include "tst_contentsnaptest.moc"
