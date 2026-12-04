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

// Edit Content, the core (zadani.md 12.2, zadani_jadro.md 4.10, 4.13): the shapes and the resize of a path
// (pdfcontentshapes.*), the commands of the paths and of the clipping groups (pdfcontentcommands_shapes.*). The rows
// are the rows the heads of those two headers name; the expected values are worked out by hand there and below. The
// base of the resize (who is asked, with which matrix, what is written around the call) is tested by
// UnitTestsContentCommands with a function of its own (resizeIsTransformWithoutFunction, resizeCallsTheFunction,
// resizeAroundTheFunction, resizeJsonAndMerge, matchSizeIsResize); the rows here run with the function this package
// registers (PDFContentShapes::resizePath).

#include <QtTest>

#include "contenttestdocuments.h"

#include "pdfcontentarrange.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_shapes.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentshapes.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentundostack.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QPainterPath>

#include <cmath>
#include <functional>

using namespace pdf;

using Documents = pdftest::ContentTestDocuments;
using Factory = PDFContentCommandFactory;
using Key = PDFContentContainerKey;
using Kind = PDFContentNodeKind;
using Property = PDFContentStateProperty;

/// A session over a document of the test
class ContentShapesFixture : public pdftest::ContentSessionFixture
{
public:
    using ContentSessionFixture::ContentSessionFixture;

    /// The key of a page, whose container is loaded (not valid, when it cannot be loaded)
    Key page(PDFInteger pageIndex = 0) { return loadPage(pageIndex); }

    /// The node of a kind by its order in the tree (not valid, when there is none)
    PDFContentNodeReference node(const Key& key, Kind kind, size_t index = 0) const
    {
        const std::vector<PDFContentNodeId> ids = getNodeIds(key, kind);
        return index < ids.size() ? PDFContentNodeReference{ key, ids[index] } : PDFContentNodeReference();
    }

    std::vector<PDFContentNodeId> nodes(const Key& key, Kind kind) const { return getNodeIds(key, kind); }

    PDFContentNodePointer get(const PDFContentNodeReference& reference) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(reference.container);
        return container ? container->getNode(reference.node) : nullptr;
    }

    /// The written content of the current version of a container as its tokens (white space collapsed); the errors
    /// of the writer instead, when it fails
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
            QByteArray text("<error>");
            for (const PDFContentWriteError& error : result.errors)
            {
                text += ' ' + error.text.toUtf8();
            }
            return text;
        }

        return Documents::tokens(result.content);
    }

    /// The resources the writer gives with the content of a container
    PDFContentResources resources(const Key& key) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        return container ? PDFContentStreamWriter::write(*container).resources : PDFContentResources();
    }

    /// The written document (the preview of the first page) loaded again by a new session: its first page
    std::unique_ptr<ContentShapesFixture> reloaded() const
    {
        PDFContentWriteResult result;
        const PDFDocumentPointer document = writePagePreview(&result);
        if (!document)
        {
            return nullptr;
        }
        return std::make_unique<ContentShapesFixture>(*document);
    }
};

class ContentShapesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // Contract 1: the resize of a path
    void resizeKeepsLineWidth();
    void resizeUnderRotatedMatrix();
    void resizeUnderScaledMatrix();
    void resizeKeepsRectangleFlipped();
    void resizeMapsEveryOperator();
    void resizeComposesWithOverride();
    void resizeClippingPath();
    void resizeBelowGroupIsMatrix();
    void resizeThroughMarkedContent();
    void resizeOtherKindsAreMatrix();
    void resizeMovesPattern();
    void resizeUnderSoftMask();
    void resizeUndoGivesBytes();
    void resizeRefusals();
    void resizeMergesSteps();
    void matchSizeResizesPath();
    void resizePathFunction();

    // Contract 6: the shapes and the JSON of a path
    void rectangleGeometry();
    void roundedRectangleGeometry();
    void ellipseGeometry();
    void lineDotAndMarks();
    void marksAreOneClosedOutline();
    void notFiniteGivesEmpty();
    void freehandCorner();
    void freehandLine();
    void freehandLimits();
    void pathJson();
    void pathJsonRefusals();

    // Contract 6: AddPath, EditPath
    void addPathAtIdentity();
    void addPathUnderMatrix();
    void addPathResetsTransparency();
    void addPathResetsOverprint();
    void addPathRefusals();
    void addThenEditPath();
    void editPathKeepsPaint();
    void editPathMergeKey();
    void editPathClipRule();
    void editPathRefusals();
    void addAndEditJson();

    // Contract 2: clipping
    void makeFromPath();
    void makeFromShape();
    void makeNotNeighbors();
    void makeRefusals();
    void makeUnselectedClip();
    void releaseRestoresPaint();
    void releaseKeepsOrder();
    void releaseDeletesDrawnClip();
    void releaseOfDocumentGroup();
    void releaseRefusals();
    void clippingPathDefinition();
    void everyCommandUndoRedo();
    void everyCommandJson();

private:
    static PDFDocument plainDocument(const QByteArray& content) { return Documents::createDocument(content, &Documents::createNoResources); }

    /// A page with the image /Im1 (1 x 1, DeviceGray), the form /Fm1 and the font /F1 (Helvetica)
    static PDFDocument objectsDocument(const QByteArray& content)
    {
        return Documents::createDocument(content, [](PDFDocumentBuilder* builder)
        {
            const PDFObject image = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                          { "Subtype", PDFObject::createName("Image") },
                                                                          { "Width", PDFObject::createInteger(1) },
                                                                          { "Height", PDFObject::createInteger(1) },
                                                                          { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                                          { "BitsPerComponent", PDFObject::createInteger(8) } }, QByteArray(1, '\x40'));
            const PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                         { "Subtype", PDFObject::createName("Form") },
                                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 100, 100 }) } }, "0 0 10 10 re f");
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", image }, { "Fm1", form } }));
            resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", Documents::addStandardFontObject(builder, "Helvetica") } }));
            return resources;
        });
    }

    /// A page with the colored tiling pattern /P1 of /Matrix [1 0 0 1 0 0]
    static PDFDocument patternDocument(const QByteArray& content)
    {
        return Documents::createDocument(content, [](PDFDocumentBuilder* builder)
        {
            const PDFObject pattern = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                                            { "PatternType", PDFObject::createInteger(1) },
                                                                            { "PaintType", PDFObject::createInteger(1) },
                                                                            { "TilingType", PDFObject::createInteger(1) },
                                                                            { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                            { "XStep", PDFObject::createInteger(10) },
                                                                            { "YStep", PDFObject::createInteger(10) },
                                                                            { "Matrix", Documents::createIntegerArrayObject({ 1, 0, 0, 1, 0, 0 }) },
                                                                            { "Resources", Documents::createDictionaryObject({ }) } },
                                                                 "1 0 0 rg 0 0 5 5 re f");
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P1", pattern } }));
            return resources;
        });
    }

    static QTransform matrix(qreal a, qreal b, qreal c, qreal d, qreal e, qreal f) { return QTransform(a, b, c, d, e, f); }

    /// A page with the graphics state /GS1, which sets /ca 0.5
    static PDFDocument transparencyDocument(const QByteArray& content)
    {
        return Documents::createDocument(content, [](PDFDocumentBuilder* builder)
        {
            Q_UNUSED(builder);
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("ExtGState"),
                               Documents::createDictionaryObject({ { "GS1", Documents::createDictionaryObject({ { "Type", PDFObject::createName("ExtGState") }, { "ca", PDFObject::createReal(0.5) } }) } }));
            return resources;
        });
    }

    /// One segment of an expected path: the operator ('m', 'l', 'c', 'h') and its numbers
    struct ExpectedSegment
    {
        char type;
        std::vector<qreal> numbers;
    };

    /// The path has exactly the segments, its numbers within the tolerance
    static bool isPath(const PDFContentPath& path, const std::vector<ExpectedSegment>& expected, qreal tolerance = 1e-8)
    {
        const std::vector<PDFContentPath::Segment>& segments = path.getSegments();
        if (segments.size() != expected.size())
        {
            qWarning() << "segments" << segments.size() << "expected" << expected.size();
            return false;
        }

        for (size_t i = 0; i < segments.size(); ++i)
        {
            const PDFContentPath::Segment& segment = segments[i];
            const char type = segment.type == PDFContentPath::SegmentType::MoveTo ? 'm' : segment.type == PDFContentPath::SegmentType::LineTo ? 'l' :
                              segment.type == PDFContentPath::SegmentType::CurveTo ? 'c' : 'h';
            const size_t count = type == 'c' ? 3 : type == 'h' ? 0 : 1;
            if (type != expected[i].type || expected[i].numbers.size() != count * 2)
            {
                qWarning() << "segment" << i << "is" << type << "expected" << expected[i].type;
                return false;
            }

            for (size_t j = 0; j < count; ++j)
            {
                if (qAbs(segment.points[j].x() - expected[i].numbers[2 * j]) > tolerance || qAbs(segment.points[j].y() - expected[i].numbers[2 * j + 1]) > tolerance)
                {
                    qWarning() << "segment" << i << "point" << j << segment.points[j] << "expected" << expected[i].numbers[2 * j] << expected[i].numbers[2 * j + 1];
                    return false;
                }
            }
        }
        return true;
    }

    /// The appearance of the rows of the contract: stroked by DeviceGray 0 of the width 2, the other line properties
    /// at their defaults (0 J, 0 j, 10 M, a solid line)
    static PDFContentShapeAppearance blackStroke(PDFReal width = 2.0)
    {
        PDFContentShapeAppearance appearance;
        PDFContentColorValue black;
        black.deviceSpace = "DeviceGray";
        black.components = { 0.0 };
        appearance.strokeColor = black;
        appearance.lineWidth = width;
        return appearance;
    }

    static PDFContentPath rectanglePath(const QRectF& rectangle)
    {
        PDFContentPath path;
        path.addRectangle(rectangle);
        return path;
    }

    /// A path of points: the first by m, the others by l; \p isClosed adds h
    static PDFContentPath polyline(const std::vector<QPointF>& points, bool isClosed = false)
    {
        PDFContentPath path;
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
        if (isClosed)
        {
            path.close();
        }
        return path;
    }

    static PDFReal number(const PDFObject& object) { return object.isReal() ? object.getReal() : object.isInt() ? PDFReal(object.getInteger()) : qQNaN(); }

    static bool isSame(const QTransform& actual, const QTransform& expected, qreal tolerance = 1e-9)
    {
        return qAbs(actual.m11() - expected.m11()) < tolerance && qAbs(actual.m12() - expected.m12()) < tolerance && qAbs(actual.m21() - expected.m21()) < tolerance &&
               qAbs(actual.m22() - expected.m22()) < tolerance && qAbs(actual.dx() - expected.dx()) < tolerance && qAbs(actual.dy() - expected.dy()) < tolerance;
    }

    static bool isSame(const QRectF& actual, const QRectF& expected, qreal tolerance = 1e-9)
    {
        const bool result = qAbs(actual.x() - expected.x()) < tolerance && qAbs(actual.y() - expected.y()) < tolerance &&
                            qAbs(actual.width() - expected.width()) < tolerance && qAbs(actual.height() - expected.height()) < tolerance;
        if (!result)
        {
            qWarning() << "box" << actual << "expected" << expected;
        }
        return result;
    }

    /// The matrix of the pattern, which a node has as its fill color in its override (null without one)
    static PDFObject overridePatternMatrix(const ContentShapesFixture& fixture, const PDFContentNodeReference& node)
    {
        const PDFContentNodePointer pointer = fixture.get(node);
        if (!pointer || !pointer->getOverride() || !pointer->getOverride()->properties.count(Property::FillColor))
        {
            return PDFObject();
        }

        const PDFObject pattern = pointer->getOverride()->properties.at(Property::FillColor).color.patternObject;
        const PDFObject copy = pattern.isReference() ? fixture.session()->getNewObject(pattern.getReference()) : PDFObject();
        return copy.isStream() ? copy.getStream()->getDictionary()->get("Matrix") : PDFObject();
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 1 (pdfcontentshapes.h): the resize of a path by rewriting its coordinates (zadani.md 12.2, QE.6)
// ---------------------------------------------------------------------------------------------------------------------

void ContentShapesTest::resizeKeepsLineWidth()
{
    // 12.2: "a rectangle with a 2 pt outline stretched to twice its width has 2 pt on all sides after the write and a
    // new load". T = [2 0 0 1 -100 0] (twice the width about the left edge x = 100), E the identity, D = T:
    // x -> 2 x - 100: (100, 100, 50, 20) -> (100, 100, 100, 20); no q, no cm (contract 1, item 6)
    ContentShapesFixture fixture(plainDocument("2 w 100 100 50 20 re S"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ path }, matrix(2, 0, 0, 1, -100, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("2 w 100 100 100 20 re S"));
    QVERIFY(fixture.get(path)->getOverride() == nullptr);
    QVERIFY(fixture.get(path)->isModified());
    QVERIFY(isSame(fixture.get(path)->getBoundingBox(), QRectF(100, 100, 100, 20)));

    // The document writer and a new load: the line width 2, the matrix the identity, the box (100, 100, 100, 20)
    const std::unique_ptr<ContentShapesFixture> reloaded = fixture.reloaded();
    QVERIFY(reloaded);
    const Key reloadedKey = reloaded->page();
    const PDFContentNodePointer node = reloaded->get(reloaded->node(reloadedKey, Kind::Path, 0));
    QVERIFY(node && node->getState());
    QCOMPARE(node->getState()->getState().getLineWidth(), 2.0);
    QVERIFY(node->getState()->getCurrentTransformationMatrix().isIdentity());
    QVERIFY(isSame(node->getBoundingBox(), QRectF(100, 100, 100, 20)));
    QRectF rectangle;
    QVERIFY(node->getData().path.isRectangle(&rectangle));
    QCOMPARE(rectangle, QRectF(100, 100, 100, 20));
}

void ContentShapesTest::resizeUnderRotatedMatrix()
{
    // Contract 1, item 4: CTM = [0.8 0.6 -0.6 0.8 0 0], T = [2 0 0 1 0 0]: D = [1.64 -0.48 -0.48 1.36 0 0], no scale,
    // so "0 0 10 10 re" is written by its four mapped corners (0, 0), (16.4, -4.8), (11.6, 8.8), (-4.8, 13.6) and h.
    // "2 w" stays in front of it, the matrix of the state stays.
    ContentShapesFixture fixture(plainDocument("q 0.8 0.6 -0.6 0.8 0 0 cm 2 w 0 0 10 10 re S Q"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ path }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 0.8 0.6 -0.6 0.8 0 0 cm 2 w 0 0 m 16.4 -4.8 l 11.6 8.8 l -4.8 13.6 l h S Q"));
    QVERIFY(fixture.get(path)->getOverride() == nullptr);
    QVERIFY(isSame(fixture.get(path)->getState()->getCurrentTransformationMatrix(), matrix(0.8, 0.6, -0.6, 0.8, 0, 0)));

    // 12.2: "the same under a rotated CTM" - after the write and a new load the line width is 2 under the same CTM,
    // the box on the page is the box of the square (0, 0, 10, 10) x CTM x T: x CTM the corners (0, 0), (8, 6), (2, 14),
    // (-6, 8), x T (twice the x) (0, 0), (16, 6), (4, 14), (-12, 8) - the x from -12 to 16, the y from 0 to 14
    const std::unique_ptr<ContentShapesFixture> reloaded = fixture.reloaded();
    QVERIFY(reloaded);
    const Key reloadedKey = reloaded->page();
    const PDFContentNodePointer node = reloaded->get(reloaded->node(reloadedKey, Kind::Path, 0));
    QVERIFY(node && node->getState());
    QCOMPARE(node->getState()->getState().getLineWidth(), 2.0);
    QVERIFY(isSame(node->getState()->getCurrentTransformationMatrix(), matrix(0.8, 0.6, -0.6, 0.8, 0, 0), 1e-6));
    QVERIFY(isSame(node->getBoundingBox(), QRectF(-12, 0, 28, 14), 1e-4));
}

void ContentShapesTest::resizeUnderScaledMatrix()
{
    // Contract 1, item 4: CTM = [0.5 0 0 0.5 20 30], T = [2 0 0 1 0 0]: D = [2 0 0 1 40 0]; "0 0 10 10 re" -> "40 0 20 10 re"
    ContentShapesFixture fixture(plainDocument("q 0.5 0 0 0.5 20 30 cm 0 0 10 10 re f Q"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ fixture.node(key, Kind::Path, 0) }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 0.5 0 0 0.5 20 30 cm 40 0 20 10 re f Q"));
}

void ContentShapesTest::resizeKeepsRectangleFlipped()
{
    // A flip about x = 20, T = [-1 0 0 1 40 0]: the origin (10, 10) -> (30, 10), the width 20 x -1 = -20; "re" stays
    // with its negative width (ISO 32000-2, 8.5.2.1: the same subpath, its direction reversed) - not normalized
    ContentShapesFixture fixture(plainDocument("10 10 20 5 re f"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ fixture.node(key, Kind::Path, 0) }, matrix(-1, 0, 0, 1, 40, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("30 10 -20 5 re f"));
}

void ContentShapesTest::resizeMapsEveryOperator()
{
    // D = [2 0 0 3 1 1]: (x, y) -> (2 x + 1, 3 y + 1). m 0 0 -> 1 1; l 10 0 -> 21 1; c 10 0 20 10 20 20 -> 21 1 41 31
    // 41 61; v 30 20 40 30 (the first control point is the current point 20 20) -> c 41 61 61 61 81 91; y 50 40 60 50
    // (the second control point is the end point) -> c 101 121 121 151 121 151; h
    ContentShapesFixture fixture(plainDocument("0 0 m 10 0 l 10 0 20 10 20 20 c 30 20 40 30 v 50 40 60 50 y h S"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ fixture.node(key, Kind::Path, 0) }, matrix(2, 0, 0, 3, 1, 1)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 1 m 21 1 l 21 1 41 31 41 61 c 41 61 61 61 81 91 c 101 121 121 151 121 151 c h S"));
}

void ContentShapesTest::resizeComposesWithOverride()
{
    // Moved by M = [1 0 0 1 100 0] (a wrap), then twice as wide about the left edge of the moved box x = 110:
    // T = [2 0 0 1 -110 0], E = M, D = E x T x E^-1: x -> x + 100 -> 2 x + 90 -> 2 x - 10: [2 0 0 1 -10 0];
    // (10, 10, 20, 5) -> (10, 10, 40, 5); the wrap of the move stays (D = T would give "-90 10 40 5 re")
    ContentShapesFixture fixture(plainDocument("10 10 20 5 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createTransform({ path }, matrix(1, 0, 0, 1, 100, 0)), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(Factory::createResize({ path }, matrix(2, 0, 0, 1, -110, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 1 0 0 1 100 0 cm 10 10 40 5 re f Q"));
    QVERIFY(isSame(fixture.get(path)->getOverride()->transform, matrix(1, 0, 0, 1, 100, 0)));
}

void ContentShapesTest::resizeClippingPath()
{
    // A clipping path follows the same rule (contract 1, item 3) and is written in place (item 6), the group unchanged
    ContentShapesFixture fixture(plainDocument("q 0 0 10 10 re W n 0 0 50 50 re f Q"));
    const Key key = fixture.page();
    const PDFContentNodeReference clip = fixture.node(key, Kind::Path, 0);
    QVERIFY(fixture.get(clip)->getData().paint.isClippingPath());
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ clip }, matrix(2, 0, 0, 2, 0, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 0 0 20 20 re W n 0 0 50 50 re f Q"));
    QVERIFY(fixture.get(clip)->getData().paint.isClippingPath());

    // A path, which paints and clips at the root ("re W f"), is rewritten in place as well (it has a clipping effect,
    // so no wrap: D = T = [2 0 0 2 0 0], E the identity); the path behind it unchanged
    ContentShapesFixture paintsAndClips(plainDocument("0 0 10 10 re W f 0 0 50 50 re f"));
    const Key paintsAndClipsKey = paintsAndClips.page();
    QVERIFY2(paintsAndClips.execute(Factory::createResize({ paintsAndClips.node(paintsAndClipsKey, Kind::Path, 0) }, matrix(2, 0, 0, 2, 0, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(paintsAndClips.written(paintsAndClipsKey), QByteArray("0 0 20 20 re W f 0 0 50 50 re f"));

    // One resize of a path and an image (the selection of both): the path by its coordinates, "0 0 10 10 re" -> "0 0 20
    // 10 re"; the image under CTM = [10 0 0 10 20 0] by the wrap W = CTM x T x CTM^-1 = [20 0 0 10 40 0] x
    // [0.1 0 0 0.1 -2 0] = [2 0 0 1 2 0]
    ContentShapesFixture mixed(objectsDocument("0 0 10 10 re f q 10 0 0 10 20 0 cm /Im1 Do Q"));
    const Key mixedKey = mixed.page();
    QVERIFY2(mixed.execute(Factory::createResize({ mixed.node(mixedKey, Kind::Path, 0), mixed.node(mixedKey, Kind::Image, 0) }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(mixed.written(mixedKey), QByteArray("0 0 20 10 re f q 10 0 0 10 20 0 cm q 2 0 0 1 2 0 cm /Im1 Do Q Q"));
}

void ContentShapesTest::resizeBelowGroupIsMatrix()
{
    // 12.2: a group is scaled as a whole, its lines included - the path below a named Group gets the wrap
    QString errorText;
    {
        ContentShapesFixture fixture(plainDocument("q 1 w 0 0 10 10 re S Q"));
        const Key key = fixture.page();
        QVERIFY2(fixture.execute(Factory::createResize({ fixture.node(key, Kind::Group, 0) }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("q 1 w q 2 0 0 1 0 0 cm 0 0 10 10 re S Q Q"));
    }

    // The same command naming the Path: its coordinates
    {
        ContentShapesFixture fixture(plainDocument("q 1 w 0 0 10 10 re S Q"));
        const Key key = fixture.page();
        QVERIFY2(fixture.execute(Factory::createResize({ fixture.node(key, Kind::Path, 0) }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("q 1 w 0 0 20 10 re S Q"));
    }
}

void ContentShapesTest::resizeThroughMarkedContent()
{
    // A marked content is no group of the user: the path below the named one takes the resize into its coordinates
    ContentShapesFixture fixture(plainDocument("/Span BMC 0 0 10 10 re f EMC"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ fixture.node(key, Kind::MarkedContent, 0) }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("/Span BMC 0 0 20 10 re f EMC"));
}

void ContentShapesTest::resizeOtherKindsAreMatrix()
{
    // Contract 1, item 3: an image, a text and a form use named by createResize get the wrap of Transform. The image
    // under [10 0 0 10 0 0]: inside of the wrap T' = CTM x D x CTM^-1 = [2 0 0 1 0 0]
    struct Case
    {
        const char* name;
        QByteArray content;
        Kind kind;
        QByteArray expected;    ///< Empty: compared with createTransform only
    };

    const std::vector<Case> cases = {
        { "image", "q 10 0 0 10 0 0 cm /Im1 Do Q", Kind::Image, "q 10 0 0 10 0 0 cm q 2 0 0 1 0 0 cm /Im1 Do Q Q" },
        { "form", "/Fm1 Do", Kind::FormUse, "q 2 0 0 1 0 0 cm /Fm1 Do Q" },
        { "text", "BT /F1 10 Tf 5 5 Td (A) Tj ET", Kind::TextObject, QByteArray() },
    };

    for (const Case& item : cases)
    {
        ContentShapesFixture resized(objectsDocument(item.content));
        const Key resizedKey = resized.page();
        QString errorText;
        QVERIFY2(resized.execute(Factory::createResize({ resized.node(resizedKey, item.kind, 0) }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));

        ContentShapesFixture transformed(objectsDocument(item.content));
        const Key transformedKey = transformed.page();
        QVERIFY2(transformed.execute(Factory::createTransform({ transformed.node(transformedKey, item.kind, 0) }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
        QVERIFY2(resized.written(resizedKey) == transformed.written(transformedKey), item.name);
        QVERIFY2(resized.written(resizedKey).contains("2 0 0 1 0 0 cm"), item.name);
        if (!item.expected.isEmpty())
        {
            QCOMPARE(resized.written(resizedKey), item.expected);
        }
    }
}

void ContentShapesTest::resizeMovesPattern()
{
    // R-5 (contract 1, item 6): the coordinates are rewritten AND the override sets a copy of the pattern with /Matrix x
    // T = [1 0 0 1 0 0] x [2 0 0 1 0 0] = [2 0 0 1 0 0]; the wrap has no cm
    ContentShapesFixture fixture(patternDocument("/Pattern cs /P1 scn 0 0 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ path }, matrix(2, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
    const QByteArray written = fixture.written(key);
    QVERIFY2(written.startsWith("/Pattern cs /P1 scn q /Pattern cs /P"), written.constData());
    QVERIFY2(written.endsWith("scn 0 0 20 10 re f Q"), written.constData());
    QVERIFY2(!written.contains(" cm"), written.constData());
    QVERIFY(fixture.get(path)->getOverride() && fixture.get(path)->getOverride()->transform.isIdentity());
    QCOMPARE(overridePatternMatrix(fixture, path), Documents::createNumberArrayObject({ 2, 0, 0, 1, 0, 0 }));
}

void ContentShapesTest::resizeUnderSoftMask()
{
    // R-6 (ISO 32000-2, 11.6.5.1: the space of a soft mask is the matrix of its group x the CTM at the gs, which set
    // it): the soft mask of /GS1 of createSoftMaskDocument was set under the identity. The red rectangle "0 0 200 100 re
    // f" under it resized by T = [0.5 0 0 1 0 0] (half its width about x = 0): its coordinates are rewritten ("0 0 100
    // 100 re", contract 1), and the mask moves by T with it - the override sets it again under the absolute matrix T
    // (the identity x T). After the write and a new load: the CTM of the path the identity, its rectangle (0, 0, 100,
    // 100), the mask set under T.
    ContentShapesFixture fixture(Documents::createSoftMaskDocument());
    const Key key = fixture.page();
    const PDFContentNodeReference red = fixture.node(key, Kind::Path, 0);
    QVERIFY(fixture.get(red)->getState()->hasSoftMask());
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ red }, matrix(0.5, 0, 0, 1, 0, 0)), &errorText), qPrintable(errorText));
    QRectF rectangle;
    QVERIFY(fixture.get(red)->getData().path.isRectangle(&rectangle));
    QCOMPARE(rectangle, QRectF(0, 0, 100, 100));
    QVERIFY(fixture.get(red)->getOverride());
    QVERIFY(isSame(fixture.get(red)->getOverride()->properties.at(Property::SoftMask).matrix, matrix(0.5, 0, 0, 1, 0, 0)));

    const std::unique_ptr<ContentShapesFixture> reloaded = fixture.reloaded();
    QVERIFY(reloaded);
    const Key reloadedKey = reloaded->page();
    const PDFContentNodePointer node = reloaded->get(reloaded->node(reloadedKey, Kind::Path, 0));
    QVERIFY(node && node->getState() && node->getSymbolicState());
    QVERIFY(node->getState()->hasSoftMask());
    QVERIFY(isSame(node->getState()->getCurrentTransformationMatrix(), QTransform(), 1e-9));
    QVERIFY(isSame(node->getSymbolicState()->getSoftMaskMatrix(), matrix(0.5, 0, 0, 1, 0, 0), 1e-9));
    QVERIFY(node->getData().path.isRectangle(&rectangle));
    QCOMPARE(rectangle, QRectF(0, 0, 100, 100));
}

void ContentShapesTest::resizeUndoGivesBytes()
{
    // Contract 1, item 7: undo puts the version before the command back - the node is not modified and is written by
    // its original bytes; redo gives the resized path again
    ContentShapesFixture fixture(plainDocument("2 w 100 100 50 20 re S"));
    PDFContentEditSession* session = fixture.session();
    const Key key = fixture.page();
    const PDFContentContainerPointer before = session->getContainer(key);
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createResize({ fixture.node(key, Kind::Path, 0) }, matrix(2, 0, 0, 1, -100, 0)), &errorText), qPrintable(errorText));
    QVERIFY(!session->getContainer(key)->isUnchanged());
    QVERIFY(session->undo().has_value());
    QVERIFY(session->getContainer(key)->isUnchanged());
    QCOMPARE(session->getContainer(key), before);
    QVERIFY(!fixture.get(fixture.node(key, Kind::Path, 0))->isModified());
    QCOMPARE(PDFContentStreamWriter::write(*session->getContainer(key)).content, QByteArray("2 w 100 100 50 20 re S"));
    QVERIFY(session->redo().has_value());
    QCOMPARE(fixture.written(key), QByteArray("2 w 100 100 100 20 re S"));
}

void ContentShapesTest::resizeRefusals()
{
    // Contract 1, items 5 and 6: a D, which maps a coordinate out of the finite numbers, is refused by resizePath (not
    // as unchanged), the model unchanged. The point (10^10, 0) under T = [10^300 0 0 1 0 0] (E the identity, D = T, a
    // regular matrix of finite numbers) is 10^310 - not a finite double.
    // (The row "E singular" of the contract is no row: a singular CTM never reaches a node - the content processor
    // drops such a cm, the coordinator's decision of 2026-12-02.)
    ContentShapesFixture fixture(plainDocument("0 0 m 10000000000 0 l S"));
    PDFContentEditSession* session = fixture.session();
    const Key key = fixture.page();
    const PDFContentContainerPointer before = session->getContainer(key);
    const PDFContentCommandPointer command = Factory::createResize({ fixture.node(key, Kind::Path, 0) }, matrix(1e300, 0, 0, 1, 0, 0));
    QString errorText;
    QVERIFY(!fixture.execute(command, &errorText));
    QCOMPARE(errorText, PDFContentShapes::tr("A coordinate of the path is not a finite number."));
    QVERIFY(!command->isRefusedAsUnchanged());
    QCOMPARE(session->getContainer(key), before);
    QCOMPARE(session->getUndoStack()->getCount(), size_t(0));
}

void ContentShapesTest::resizeMergesSteps()
{
    // Contract 1, item 7: two resizes of the same node right after each other are one undo step, whose written path is
    // the path of both (x -> 2 x -> 6 x: "0 0 60 10 re"); a transform between them is not merged
    {
        ContentShapesFixture fixture(plainDocument("0 0 10 10 re f"));
        PDFContentEditSession* session = fixture.session();
        const Key key = fixture.page();
        const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
        QVERIFY(fixture.execute(Factory::createResize({ path }, matrix(2, 0, 0, 1, 0, 0))));
        QVERIFY(fixture.execute(Factory::createResize({ path }, matrix(3, 0, 0, 1, 0, 0))));
        QCOMPARE(session->getUndoStack()->getCount(), size_t(1));
        QCOMPARE(fixture.written(key), QByteArray("0 0 60 10 re f"));
        QVERIFY(session->undo().has_value());
        QCOMPARE(fixture.written(key), QByteArray("0 0 10 10 re f"));
    }

    {
        ContentShapesFixture fixture(plainDocument("0 0 10 10 re f"));
        PDFContentEditSession* session = fixture.session();
        const Key key = fixture.page();
        const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
        QVERIFY(fixture.execute(Factory::createResize({ path }, matrix(2, 0, 0, 1, 0, 0))));
        QVERIFY(fixture.execute(Factory::createTransform({ path }, matrix(1, 0, 0, 1, 5, 0))));
        QVERIFY(fixture.execute(Factory::createResize({ path }, matrix(3, 0, 0, 1, 0, 0))));
        QCOMPARE(session->getUndoStack()->getCount(), size_t(3));
    }
}

void ContentShapesTest::matchSizeResizesPath()
{
    // The page of ContentArrangeTest::commandContainerToPage: A (0, 0, 10, 10) and B (30, 5, 10, 20) in a container,
    // which maps to the page by C = [2 0 0 2 10 20]; B matched to the size of A about its upper left corner: in the
    // container [1 0 0 0.5 0 12.5] (y 5 -> 15, the height 20 -> 10); E is the identity, D = T
    ContentShapesFixture fixture(plainDocument("0 0 10 10 re f 30 5 10 20 re f"));
    const Key key = fixture.page();
    QString errorText;
    const PDFContentCommandPointer command = PDFContentArrange::createCommand(PDFContentArrange::Operation::MatchSize, { fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) },
                                                                              { QRectF(10, 20, 20, 20), QRectF(70, 30, 20, 40) }, 0, QRectF(0, 0, 200, 200), QTransform(2, 0, 0, 2, 10, 20), &errorText);
    QVERIFY2(command, qPrintable(errorText));
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0 0 10 10 re f 30 15 10 10 re f"));
}

void ContentShapesTest::resizePathFunction()
{
    // The function itself (contract 1, item 5): the path mapped, the node modified, the box of the builder (the path
    // under the matrix of the state, [1 0 0 1 5 5] here: the rectangle (1, 0, 10, 10) twice as wide is (2, 0, 20, 10),
    // on the page at (7, 5)); nothing else changes
    ContentShapesFixture fixture(plainDocument("q 1 0 0 1 5 5 cm 1 0 0 rg 1 0 10 10 re f Q"));
    const Key key = fixture.page();
    const PDFContentNodeReference reference = fixture.node(key, Kind::Path, 0);
    PDFContentNode::Data data = fixture.get(reference)->getData();
    const PDFContentPathPaint paint = data.paint;
    QString errorText;
    QVERIFY(PDFContentShapes::resizePath(&data, matrix(2, 0, 0, 1, 0, 0), &errorText));
    QRectF rectangle;
    QVERIFY(data.path.isRectangle(&rectangle));
    QCOMPARE(rectangle, QRectF(2, 0, 20, 10));
    QVERIFY(data.isModified);
    QVERIFY(isSame(data.boundingBox, QRectF(7, 5, 20, 10)));
    QCOMPARE(data.paint.fill, paint.fill);
    QVERIFY(!data.override.has_value());

    // No path: refused, nothing changes
    PDFContentNode::Data group = fixture.get(fixture.node(key, Kind::Group, 0))->getData();
    QVERIFY(!PDFContentShapes::resizePath(&group, matrix(2, 0, 0, 1, 0, 0), &errorText));
    QCOMPARE(errorText, PDFContentShapes::tr("The object is not a path."));
    QVERIFY(!group.isModified);

    // A coordinate, which is not finite: refused, the data as they were
    PDFContentNode::Data original = fixture.get(reference)->getData();
    PDFContentNode::Data overflow = original;
    QVERIFY(!PDFContentShapes::resizePath(&overflow, matrix(1e308, 0, 0, 1, 0, 0), &errorText));
    QCOMPARE(errorText, PDFContentShapes::tr("A coordinate of the path is not a finite number."));
    QVERIFY(!overflow.isModified);
    QCOMPARE(overflow.path.getSegments().size(), original.path.getSegments().size());
    QCOMPARE(overflow.path.getSegments()[1].points[0], original.path.getSegments()[1].points[0]);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 6 (pdfcontentshapes.h): the shapes and the JSON of a path
// ---------------------------------------------------------------------------------------------------------------------

void ContentShapesTest::rectangleGeometry()
{
    // One rectangle of re, normalized: (10, 20, -30, 40) is x 10 - 30 = -20 ... 10, so (-20, 20, 30, 40)
    QRectF rectangle;
    QVERIFY(PDFContentShapes::createRectangle(QRectF(10, 20, -30, 40)).isRectangle(&rectangle));
    QCOMPARE(rectangle, QRectF(-20, 20, 30, 40));

    // Without a width: the line of its diagonal, m (10, 20) l (10, 60)
    const PDFContentPath line = PDFContentShapes::createRectangle(QRectF(10, 20, 0, 40));
    QVERIFY(!line.isRectangle());
    QVERIFY(isPath(line, { { 'm', { 10, 20 } }, { 'l', { 10, 60 } } }));
}

void ContentShapesTest::roundedRectangleGeometry()
{
    // The box (0, 0, 100, 50), r = 10, k = 5.522847498 (the head of pdfcontentshapes.h)
    const qreal k = 5.522847498;
    QVERIFY(isPath(PDFContentShapes::createRoundedRectangle(QRectF(0, 0, 100, 50), 10),
                   { { 'm', { 10, 0 } }, { 'l', { 90, 0 } }, { 'c', { 90 + k, 0, 100, 10 - k, 100, 10 } },
                     { 'l', { 100, 40 } }, { 'c', { 100, 40 + k, 90 + k, 50, 90, 50 } },
                     { 'l', { 10, 50 } }, { 'c', { 10 - k, 50, 0, 40 + k, 0, 40 } },
                     { 'l', { 0, 10 } }, { 'c', { 0, 10 - k, 10 - k, 0, 10, 0 } }, { 'h', { } } }));

    // r = 25 = h / 2: the vertical lines have the length 0 and are left out; a larger radius is clamped to 25
    const qreal k25 = 13.807118745;
    const std::vector<ExpectedSegment> half = { { 'm', { 25, 0 } }, { 'l', { 75, 0 } }, { 'c', { 75 + k25, 0, 100, 25 - k25, 100, 25 } },
                                                { 'c', { 100, 25 + k25, 75 + k25, 50, 75, 50 } }, { 'l', { 25, 50 } }, { 'c', { 25 - k25, 50, 0, 25 + k25, 0, 25 } },
                                                { 'c', { 0, 25 - k25, 25 - k25, 0, 25, 0 } }, { 'h', { } } };
    QVERIFY(isPath(PDFContentShapes::createRoundedRectangle(QRectF(0, 0, 100, 50), 25), half));
    QVERIFY(isPath(PDFContentShapes::createRoundedRectangle(QRectF(0, 0, 100, 50), 1000), half));

    // r = 0 and a negative r: the rectangle of re
    QVERIFY(PDFContentShapes::createRoundedRectangle(QRectF(0, 0, 100, 50), 0).isRectangle());
    QVERIFY(PDFContentShapes::createRoundedRectangle(QRectF(0, 0, 100, 50), -5).isRectangle());
}

void ContentShapesTest::ellipseGeometry()
{
    // The row of the contract: the box (0, 0, 200, 100), counterclockwise from the right
    QVERIFY(isPath(PDFContentShapes::createEllipse(QRectF(0, 0, 200, 100)),
                   { { 'm', { 200, 50 } },
                     { 'c', { 200, 77.61423749, 155.22847498, 100, 100, 100 } },
                     { 'c', { 44.77152502, 100, 0, 77.61423749, 0, 50 } },
                     { 'c', { 0, 22.38576251, 44.77152502, 0, 100, 0 } },
                     { 'c', { 155.22847498, 0, 200, 22.38576251, 200, 50 } },
                     { 'h', { } } }));
}

void ContentShapesTest::lineDotAndMarks()
{
    QVERIFY(isPath(PDFContentShapes::createLine(QPointF(1, 2), QPointF(3, 4)), { { 'm', { 1, 2 } }, { 'l', { 3, 4 } } }));

    // A dot of the diameter 4 around (10, 20) is the ellipse of the box (8, 18, 4, 4): r = 2, k = 1.1045694996
    const qreal k = 1.1045694996;
    const std::vector<ExpectedSegment> dot = { { 'm', { 12, 20 } }, { 'c', { 12, 20 + k, 10 + k, 22, 10, 22 } }, { 'c', { 10 - k, 22, 8, 20 + k, 8, 20 } },
                                               { 'c', { 8, 20 - k, 10 - k, 18, 10, 18 } }, { 'c', { 10 + k, 18, 12, 20 - k, 12, 20 } }, { 'h', { } } };
    QVERIFY(isPath(PDFContentShapes::createDot(QPointF(10, 20), 4), dot));

    // Below MINIMUM_DOT_DIAMETER (1): the diameter 1 - the box (9.5, 19.5, 1, 1)
    QCOMPARE(PDFContentShapes::createDot(QPointF(10, 20), 0.2).getBoundingBox(), QRectF(9.5, 19.5, 1, 1));

    // The marks in the box (0, 0, 100, 50) are closed outlines now, no longer the open polylines of three / four points
    // stroked by the line width (the owner, 2026-12-04: "just lines"); the start, the operators and the end by the
    // contract (pdfcontentshapes.h: the check m, l, 2 c, l, 2 c, l, l, 2 c, h; the cross m, then l, 2 c, l per arm
    // with the last l drawn by h), the start the first constant of the table scaled by (100, 50). The geometry of
    // the outlines: marksAreOneClosedOutline.
    const auto operators = [](const PDFContentPath& path)
    {
        QByteArray result;
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            result += segment.type == PDFContentPath::SegmentType::MoveTo ? 'm' : segment.type == PDFContentPath::SegmentType::LineTo ? 'l' :
                      segment.type == PDFContentPath::SegmentType::CurveTo ? 'c' : 'h';
        }
        return result;
    };
    const PDFContentPath check = PDFContentShapes::createCheckMark(QRectF(0, 0, 100, 50));
    const PDFContentPath cross = PDFContentShapes::createCrossMark(QRectF(0, 0, 100, 50));
    QCOMPARE(operators(check), QByteArray("mlcclccllcch"));
    QCOMPARE(operators(cross), QByteArray("mlccllccllccllcch"));
    QVERIFY(qAbs(check.getSegments().front().points[0].x() - 7.51) < 1e-9 && qAbs(check.getSegments().front().points[0].y() - 21.97) < 1e-9);
    QVERIFY(qAbs(cross.getSegments().front().points[0].x() - 62.12) < 1e-9 && qAbs(cross.getSegments().front().points[0].y() - 25.0) < 1e-9);
}

void ContentShapesTest::marksAreOneClosedOutline()
{
    // pdfcontentshapes.h, the check mark and the cross mark: one closed subpath, counterclockwise, every point inside the
    // box, scaled by (u, v) -> (x + u w, y + v h), no self-intersection, the same numbers in every run. Expected values
    // by hand (the comment of the table in pdfcontentshapes.cpp): the outline of the stroke of the glyph of the icon
    // with the half width r = 0.9 / 10.5 = 0.0857143 of the box -
    //   check: the arms A (0.135714, 0.5) - B (0.392857, 0.242857) - C (0.864286, 0.757143), L1 = 0.363656,
    //          L2 = 0.697664, the turn at B t = 92.4896 degrees: the area 2 r (L1 + L2) + pi r^2 + r^2 t / 2 -
    //          r^2 tan(t / 2) = 0.181941 + 0.023081 + 0.005930 - 0.007674 = 0.203278 of the unit box; spans u 0.05 ...
    //          0.95 (A.x - r, C.x + r), v 0.157143 ... 0.842857 (B.y - r, C.y + r);
    //   cross: two capsules of the length L = (0.864286 - 0.135714) sqrt(2) = 1.030366 (each 2 r L + pi r^2 =
    //          0.199715) without their square overlap (2 r)^2 = 0.029388: 0.370042; spans 0.05 ... 0.95 in u and v.
    // The constants are rounded to 4 decimals and the curves are Bezier arcs: the areas within 0.2 %, the spans
    // within 2e-4.
    struct Mark
    {
        const char* name;
        std::function<PDFContentPath(const QRectF&)> create;
        qreal area;
        QRectF span;
    };
    const Mark marks[] = { { "check", &PDFContentShapes::createCheckMark, 0.203278, QRectF(QPointF(0.05, 0.157143), QPointF(0.95, 0.842857)) },
                           { "cross", &PDFContentShapes::createCrossMark, 0.370042, QRectF(QPointF(0.05, 0.05), QPointF(0.95, 0.95)) } };

    const auto toPainterPath = [](const PDFContentPath& path, Qt::FillRule rule)
    {
        QPainterPath result;
        result.setFillRule(rule);
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            switch (segment.type)
            {
                case PDFContentPath::SegmentType::MoveTo:
                    result.moveTo(segment.points[0]);
                    break;
                case PDFContentPath::SegmentType::LineTo:
                    result.lineTo(segment.points[0]);
                    break;
                case PDFContentPath::SegmentType::CurveTo:
                    result.cubicTo(segment.points[0], segment.points[1], segment.points[2]);
                    break;
                case PDFContentPath::SegmentType::Close:
                    result.closeSubpath();
                    break;
            }
        }
        return result;
    };
    // The signed area of the flattened path by the shoelace formula (positive: counterclockwise with y up) and the
    // number of its subpaths
    const auto signedArea = [](const QPainterPath& path)
    {
        qreal area = 0.0;
        for (const QPolygonF& polygon : path.toSubpathPolygons())
        {
            for (qsizetype i = 0; i < polygon.size(); ++i)
            {
                const QPointF& a = polygon[i];
                const QPointF& b = polygon[(i + 1) % polygon.size()];
                area += a.x() * b.y() - b.x() * a.y();
            }
        }
        return area * 0.5;
    };
    const auto subpathCount = [](const QPainterPath& path)
    {
        int count = 0;
        for (int i = 0; i < path.elementCount(); ++i)
        {
            count += path.elementAt(i).isMoveTo() ? 1 : 0;
        }
        return count;
    };

    // The geometry is measured on the box of 1000 x 1000 (Qt flattens a curve by a fixed tolerance of its units: the
    // unit box itself would be flattened too coarsely for the areas)
    const qreal size = 1000.0;
    const QRectF large(0, 0, size, size);
    for (const Mark& mark : marks)
    {
        const PDFContentPath path = mark.create(large);
        const std::vector<PDFContentPath::Segment>& segments = path.getSegments();

        // One closed subpath: one m at the start, h only at the end
        QVERIFY2(segments.size() > 2 && segments.front().type == PDFContentPath::SegmentType::MoveTo && segments.back().type == PDFContentPath::SegmentType::Close, mark.name);
        for (size_t i = 1; i + 1 < segments.size(); ++i)
        {
            QVERIFY2(segments[i].type == PDFContentPath::SegmentType::LineTo || segments[i].type == PDFContentPath::SegmentType::CurveTo, mark.name);
        }

        // Every point inside the box (the control points too: the box of the builder)
        QVERIFY2(large.contains(path.getBoundingBox()), mark.name);

        // The span of the outline itself and the area, counterclockwise
        const QPainterPath winding = toPainterPath(path, Qt::WindingFill);
        const QRectF span = winding.boundingRect();
        const qreal spanTolerance = 2e-4 * size;
        QVERIFY2(qAbs(span.left() - mark.span.left() * size) < spanTolerance && qAbs(span.right() - mark.span.right() * size) < spanTolerance &&
                 qAbs(span.top() - mark.span.top() * size) < spanTolerance && qAbs(span.bottom() - mark.span.bottom() * size) < spanTolerance,
                 qPrintable(QStringLiteral("%1 %2 %3 %4 %5").arg(mark.name).arg(span.left()).arg(span.top()).arg(span.right()).arg(span.bottom())));
        const qreal area = signedArea(winding);
        const qreal expectedArea = mark.area * size * size;
        QVERIFY2(qAbs(area - expectedArea) < expectedArea * 0.002, qPrintable(QStringLiteral("%1 %2").arg(mark.name).arg(area)));

        // No self-intersection: the outline made simple by Qt (QPainterPath::simplified joins what overlaps and splits a
        // crossing into subpaths) is still one subpath of the same area, by the nonzero rule and by the even-odd rule
        // alike - an outline, which crosses itself, or two overlapping bars give more subpaths or another area
        const QPainterPath simple = winding.simplified();
        const QPainterPath simpleEvenOdd = toPainterPath(path, Qt::OddEvenFill).simplified();
        QCOMPARE(subpathCount(simple), 1);
        QCOMPARE(subpathCount(simpleEvenOdd), 1);
        QVERIFY2(qAbs(qAbs(signedArea(simple)) - area) < area * 1e-3, mark.name);
        QVERIFY2(qAbs(qAbs(signedArea(simpleEvenOdd)) - area) < area * 1e-3, mark.name);

        // Scaled with the box from the unit box (a box, which is not a square, stretches it; a box given from the other
        // corner is the same box), the same numbers in every run
        const PDFContentPath unit = mark.create(QRectF(0, 0, 1, 1));
        const std::vector<PDFContentPath::Segment>& unitSegments = unit.getSegments();
        QCOMPARE(unitSegments.size(), segments.size());
        for (const QRectF& box : { QRectF(10, 20, 200, 100), QRectF(210, 120, -200, -100) })
        {
            const PDFContentPath scaled = mark.create(box);
            QCOMPARE(scaled.getSegments().size(), unitSegments.size());
            for (size_t i = 0; i < unitSegments.size(); ++i)
            {
                const PDFContentPath::SegmentType type = unitSegments[i].type;
                QVERIFY(scaled.getSegments()[i].type == type);
                const size_t count = type == PDFContentPath::SegmentType::CurveTo ? 3 : (type == PDFContentPath::SegmentType::Close ? 0 : 1);
                for (size_t j = 0; j < count; ++j)
                {
                    const QPointF expected(10 + 200 * unitSegments[i].points[j].x(), 20 + 100 * unitSegments[i].points[j].y());
                    QVERIFY2(qAbs(scaled.getSegments()[i].points[j].x() - expected.x()) < 1e-9 && qAbs(scaled.getSegments()[i].points[j].y() - expected.y()) < 1e-9, mark.name);
                }
            }
        }
        const PDFContentPath again = mark.create(large);
        for (size_t i = 0; i < segments.size(); ++i)
        {
            QVERIFY(again.getSegments()[i].type == segments[i].type);
            QVERIFY(again.getSegments()[i].points[0] == segments[i].points[0] && again.getSegments()[i].points[1] == segments[i].points[1] && again.getSegments()[i].points[2] == segments[i].points[2]);
        }
    }

    // The cross is symmetric in both axes: (u, v), (1 - u, v) and (u, 1 - v) are all inside or all outside
    const QPainterPath cross = toPainterPath(PDFContentShapes::createCrossMark(large), Qt::WindingFill);
    for (const QPointF& point : { QPointF(200, 200), QPointF(500, 600), QPointF(900, 870), QPointF(500, 200), QPointF(300, 500) })
    {
        const bool inside = cross.contains(point);
        QCOMPARE(cross.contains(QPointF(size - point.x(), point.y())), inside);
        QCOMPARE(cross.contains(QPointF(point.x(), size - point.y())), inside);
    }
    QVERIFY(cross.contains(QPointF(200, 200)) && cross.contains(QPointF(500, 500)) && cross.contains(QPointF(900, 870)) && !cross.contains(QPointF(500, 200)) && !cross.contains(QPointF(300, 500)));
}

void ContentShapesTest::notFiniteGivesEmpty()
{
    // "an argument, which is not finite, gives an empty path"
    const qreal inf = qInf();
    QVERIFY(PDFContentShapes::createRectangle(QRectF(0, 0, inf, 1)).isEmpty());
    QVERIFY(PDFContentShapes::createRoundedRectangle(QRectF(0, 0, 10, 10), qQNaN()).isEmpty());
    QVERIFY(PDFContentShapes::createEllipse(QRectF(inf, 0, 1, 1)).isEmpty());
    QVERIFY(PDFContentShapes::createLine(QPointF(0, 0), QPointF(qQNaN(), 0)).isEmpty());
    QVERIFY(PDFContentShapes::createDot(QPointF(0, 0), inf).isEmpty());
    QVERIFY(PDFContentShapes::createCheckMark(QRectF(0, 0, inf, 1)).isEmpty());
    QVERIFY(PDFContentShapes::createCrossMark(QRectF(0, qQNaN(), 1, 1)).isEmpty());
}

void ContentShapesTest::freehandCorner()
{
    // The row of the contract: (0, 0), (30, 0), (60, 0), (60, 30), (60, 60), the tolerance 1. The chord (0, 0) - (60, 60):
    // (60, 0) is the farthest (60 / sqrt(2)); the other two lie on the chords of the halves. Kept: (0, 0), (60, 0),
    // (60, 60); Catmull-Rom: c 10 0 50 -10 60 0; c 70 10 60 50 60 60
    const std::vector<QPointF> points = { QPointF(0, 0), QPointF(30, 0), QPointF(60, 0), QPointF(60, 30), QPointF(60, 60) };
    QVERIFY(isPath(PDFContentShapes::createFreehand(points, 1), { { 'm', { 0, 0 } }, { 'c', { 10, 0, 50, -10, 60, 0 } }, { 'c', { 70, 10, 60, 50, 60, 60 } } }));

    // A repeated point and a point, which is not finite, are left out first; a tolerance, which is not finite, is 0
    const std::vector<QPointF> noisy = { QPointF(0, 0), QPointF(0, 0), QPointF(30, 0), QPointF(qInf(), 3), QPointF(60, 0), QPointF(60, 30), QPointF(60, 60) };
    QVERIFY(isPath(PDFContentShapes::createFreehand(noisy, qQNaN()), { { 'm', { 0, 0 } }, { 'c', { 10, 0, 50, -10, 60, 0 } }, { 'c', { 70, 10, 60, 50, 60, 60 } } }));
}

void ContentShapesTest::freehandLine()
{
    // Collinear points: m P0, l Pn; one point (also one repeated): an empty path
    QVERIFY(isPath(PDFContentShapes::createFreehand({ QPointF(0, 0), QPointF(1, 1), QPointF(2, 2), QPointF(5, 5) }, 0.5), { { 'm', { 0, 0 } }, { 'l', { 5, 5 } } }));
    QVERIFY(PDFContentShapes::createFreehand({ QPointF(3, 3), QPointF(3, 3) }, 1).isEmpty());
    QVERIFY(PDFContentShapes::createFreehand({ }, 1).isEmpty());

    // A point 2 from the chord stays with the tolerance 1, is left out with the tolerance 3
    const std::vector<QPointF> bump = { QPointF(0, 0), QPointF(10, 2), QPointF(20, 0) };
    QCOMPARE(PDFContentShapes::createFreehand(bump, 1).getSegments().size(), size_t(3));
    QVERIFY(isPath(PDFContentShapes::createFreehand(bump, 3), { { 'm', { 0, 0 } }, { 'l', { 20, 0 } } }));
}

void ContentShapesTest::freehandLimits()
{
    // More than MAXIMUM_FREEHAND_INPUT_POINTS: an empty path
    std::vector<QPointF> tooMany(PDFContentShapes::MAXIMUM_FREEHAND_INPUT_POINTS + 1);
    for (size_t i = 0; i < tooMany.size(); ++i)
    {
        tooMany[i] = QPointF(qreal(i), qreal(i % 2));
    }
    QVERIFY(PDFContentShapes::createFreehand(tooMany, 0).isEmpty());

    // 100 000 points of a circle: thinned to MAXIMUM_FREEHAND_POINTS, the first and the last point kept, so at most
    // MAXIMUM_FREEHAND_POINTS segments (m and the curves)
    std::vector<QPointF> circle;
    for (int i = 0; i < 100000; ++i)
    {
        const qreal angle = 2.0 * M_PI * qreal(i) / 100000.0;
        circle.emplace_back(100.0 * std::cos(angle), 100.0 * std::sin(angle));
    }
    const PDFContentPath path = PDFContentShapes::createFreehand(circle, 0);
    QVERIFY(path.getSegments().size() >= 2);
    QVERIFY(path.getSegments().size() <= PDFContentShapes::MAXIMUM_FREEHAND_POINTS);
    QCOMPARE(path.getSegments().front().points[0], circle.front());
    QCOMPARE(path.getSegments().back().points[2], circle.back());
}

void ContentShapesTest::pathJson()
{
    // A rectangle of re is ["re", x, y, w, h], the only item; every other path by its segments
    const PDFContentPath rectangle = rectanglePath(QRectF(10, 20, -30, 40));
    const QJsonArray rectangleJson = PDFContentShapes::writePathJson(rectangle);
    QJsonArray expectedRectangle;
    expectedRectangle.append(QJsonArray({ "re", 10, 20, -30, 40 }));
    QCOMPARE(rectangleJson, expectedRectangle);

    PDFContentPath path;
    path.moveTo(QPointF(1, 2));
    path.lineTo(QPointF(3, 4));
    path.curveTo(QPointF(5, 6), QPointF(7, 8), QPointF(9, 10));
    path.close();
    const QJsonArray json = PDFContentShapes::writePathJson(path);
    QCOMPARE(json, QJsonArray({ QJsonArray({ "m", 1, 2 }), QJsonArray({ "l", 3, 4 }), QJsonArray({ "c", 5, 6, 7, 8, 9, 10 }), QJsonArray({ "h" }) }));

    QString errorText;
    const std::optional<PDFContentPath> readRectangle = PDFContentShapes::readPathJson(rectangleJson, &errorText);
    QVERIFY2(readRectangle, qPrintable(errorText));
    QRectF read;
    QVERIFY(readRectangle->isRectangle(&read));
    QCOMPARE(read, QRectF(10, 20, -30, 40));

    const std::optional<PDFContentPath> readPath = PDFContentShapes::readPathJson(json, &errorText);
    QVERIFY2(readPath, qPrintable(errorText));
    QVERIFY(isPath(*readPath, { { 'm', { 1, 2 } }, { 'l', { 3, 4 } }, { 'c', { 5, 6, 7, 8, 9, 10 } }, { 'h', { } } }));
}

void ContentShapesTest::pathJsonRefusals()
{
    struct Case
    {
        const char* name;
        QJsonValue value;
    };

    QJsonArray tooLong;
    tooLong.append(QJsonArray({ "m", 0, 0 }));
    for (size_t i = 0; i < PDFContentShapes::MAXIMUM_JSON_SEGMENTS; ++i)
    {
        tooLong.append(QJsonArray({ "h" }));
    }

    const std::vector<Case> cases = {
        { "no array", QJsonValue(QStringLiteral("m 0 0")) },
        { "segment is no array", QJsonArray({ QStringLiteral("m") }) },
        { "unknown operator", QJsonArray({ QJsonArray({ "z", 1, 2 }) }) },
        { "too few numbers", QJsonArray({ QJsonArray({ "m", 1 }) }) },
        { "too many numbers", QJsonArray({ QJsonArray({ "l", 1, 2, 3 }) }) },
        { "a string for a number", QJsonArray({ QJsonArray({ "m", "1", 2 }) }) },
        { "not finite", QJsonArray({ QJsonArray({ "m", qInf(), 2 }) }) },
        { "a segment before m", QJsonArray({ QJsonArray({ "l", 1, 2 }), QJsonArray({ "m", 0, 0 }) }) },
        { "h before m", QJsonArray({ QJsonArray({ "h" }) }) },
        { "re among others", QJsonArray({ QJsonArray({ "m", 0, 0 }), QJsonArray({ "re", 0, 0, 1, 1 }) }) },
        { "more than the limit", tooLong },
    };

    for (const Case& item : cases)
    {
        QString errorText;
        QVERIFY2(!PDFContentShapes::readPathJson(item.value, &errorText), item.name);
        QVERIFY2(!errorText.isEmpty(), item.name);
    }

    // The limit itself is read: MAXIMUM_JSON_SEGMENTS segments
    tooLong.removeLast();
    QString errorText;
    QVERIFY2(PDFContentShapes::readPathJson(tooLong, &errorText), qPrintable(errorText));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 6 (pdfcontentcommands_shapes.h): AddPath, EditPath
// ---------------------------------------------------------------------------------------------------------------------

void ContentShapesTest::addPathAtIdentity()
{
    // The row of the contract: an empty page, "10 20 30 40 re" stroked by DeviceGray 0 of the width 2:
    // "q 0 G 2 w 0 J 0 j 10 M [] 0 d 10 20 30 40 re S Q" (the colors, then the line properties in the order of the
    // properties; the identity matrix of the place gives no cm)
    {
        ContentShapesFixture fixture(plainDocument(""));
        const Key key = fixture.page();
        QString errorText;
        const PDFContentCommandPointer command = PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::Root, 0), -1, rectanglePath(QRectF(10, 20, 30, 40)), blackStroke());
        QVERIFY(command);
        QCOMPARE(command->getType(), QByteArray("add_path"));
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("q 0 G 2 w 0 J 0 j 10 M [ ] 0 d 10 20 30 40 re S Q"));

        // The new node: a Path of the session, the first added node of the change, its box the box in the default space
        const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
        QCOMPARE(command->getChange().addedNodes.front(), path);
        QVERIFY(path.node.value >= PDFContentEditSession::FIRST_SESSION_NODE_ID);
        QVERIFY(isSame(fixture.get(path)->getBoundingBox(), QRectF(10, 20, 30, 40)));
        QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
    }

    // The nodes before it are written byte for byte; -1 is the end
    {
        ContentShapesFixture fixture(plainDocument("1 0 0 rg 0 0 5 5 re f"));
        const Key key = fixture.page();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::Root, 0), -1, rectanglePath(QRectF(10, 20, 30, 40)), blackStroke()), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg 0 0 5 5 re f q 0 G 2 w 0 J 0 j 10 M [ ] 0 d 10 20 30 40 re S Q"));
    }

    // At the index 0: in front of the first node; the fill by the even-odd rule (f*) with both colors: B*
    {
        ContentShapesFixture fixture(plainDocument("0 0 5 5 re f"));
        const Key key = fixture.page();
        PDFContentShapeAppearance appearance = blackStroke(1);
        PDFContentColorValue red;
        red.deviceSpace = "DeviceRGB";
        red.components = { 1.0, 0.0, 0.0 };
        appearance.fillColor = red;
        appearance.isFillEvenOdd = true;
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::Root, 0), 0, rectanglePath(QRectF(1, 2, 3, 4)), appearance), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("q 0 G 1 0 0 rg 1 w 0 J 0 j 10 M [ ] 0 d 1 2 3 4 re B* Q 0 0 5 5 re f"));
    }
}

void ContentShapesTest::addPathUnderMatrix()
{
    // The content "0.5 0 0 0.5 0 0 cm" (no q): at the end the CTM is [0.5 0 0 0.5 0 0], the wrap sets its inverse
    // [2 0 0 2 0 0], so the coordinates and the line width given are of the default space
    ContentShapesFixture fixture(plainDocument("0.5 0 0 0.5 0 0 cm"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::Root, 0), -1, rectanglePath(QRectF(10, 20, 30, 40)), blackStroke()), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0.5 0 0 0.5 0 0 cm q 2 0 0 2 0 0 cm 0 G 2 w 0 J 0 j 10 M [ ] 0 d 10 20 30 40 re S Q"));

    // The drawn box is the rectangle in the default space
    const PDFContentContainerPointer container = fixture.session()->getContainer(key);
    QVERIFY(isSame(container->getDrawnBoundingBox(fixture.node(key, Kind::Path, 0).node), QRectF(10, 20, 30, 40)));
}

void ContentShapesTest::addPathResetsTransparency()
{
    // The place has /GS1 gs with /ca 0.5: the wrap sets an ExtGState with exactly /ca 1 (the stroke alpha, the blend
    // mode and the soft mask of the place are the defaults - nothing else is reset)
    ContentShapesFixture fixture(transparencyDocument("/GS1 gs"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::Root, 0), -1, rectanglePath(QRectF(10, 20, 30, 40)), blackStroke()), &errorText), qPrintable(errorText));

    const QByteArray written = fixture.written(key);
    const QList<QByteArray> tokens = written.split(' ');
    QVERIFY2(tokens.size() > 4 && tokens[0] == "/GS1" && tokens[1] == "gs" && tokens[2] == "q" && tokens[4] == "gs", written.constData());
    QVERIFY2(written.endsWith("gs 0 G 2 w 0 J 0 j 10 M [ ] 0 d 10 20 30 40 re S Q"), written.constData());

    const PDFObject extGState = fixture.resources(key).getObject(PDFContentResourceCategory::ExtGState, tokens[3].mid(1));
    const PDFObject dictionaryObject = extGState.isReference() ? fixture.session()->getNewObject(extGState.getReference()) : extGState;
    QVERIFY(dictionaryObject.isDictionary());
    const PDFDictionary* dictionary = dictionaryObject.getDictionary();
    for (size_t i = 0; i < dictionary->getCount(); ++i)
    {
        const QByteArray name = dictionary->getKey(i).getString();
        QVERIFY2(name == "ca" || name == "Type", name.constData());
    }
    QCOMPARE(number(dictionary->get("ca")), 1.0);
}

void ContentShapesTest::addPathResetsOverprint()
{
    // ISO 32000-2, 8.6.7: with overprint on and /OPM 1 a DeviceCMYK component 0 leaves the colorant below unchanged, so
    // the white "0 0 0 0 k" of the next shape would paint nothing on the separations. The wrap of the new path sets an
    // ExtGState with exactly /OP false and /op false, when the place has either on (/op true /OPM 1: the fill only;
    // /OP true: both, as op takes the value of OP when it is missing, 8.6.7 Table 57); /OPM stays the one of the place.
    struct Case
    {
        const char* name;
        std::vector<std::pair<QByteArray, PDFObject>> entries;
    };

    const std::vector<Case> cases = {
        { "op and OPM", { { "Type", PDFObject::createName("ExtGState") }, { "op", PDFObject::createBool(true) }, { "OPM", PDFObject::createInteger(1) } } },
        { "OP", { { "Type", PDFObject::createName("ExtGState") }, { "OP", PDFObject::createBool(true) } } },
    };

    PDFContentShapeAppearance white = blackStroke();
    PDFContentColorValue cmykWhite;
    cmykWhite.deviceSpace = "DeviceCMYK";
    cmykWhite.components = { 0.0, 0.0, 0.0, 0.0 };
    white.fillColor = cmykWhite;

    for (const Case& item : cases)
    {
        const std::vector<std::pair<QByteArray, PDFObject>> entries = item.entries;
        ContentShapesFixture fixture(Documents::createDocument("/GS1 gs", [&entries](PDFDocumentBuilder* builder)
        {
            Q_UNUSED(builder);
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("ExtGState"), Documents::createDictionaryObject({ { "GS1", Documents::createDictionaryObject(entries) } }));
            return resources;
        }));
        const Key key = fixture.page();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::Root, 0), -1, rectanglePath(QRectF(10, 20, 30, 40)), white), &errorText), qPrintable(errorText));

        const QByteArray written = fixture.written(key);
        const QList<QByteArray> tokens = written.split(' ');
        QVERIFY2(tokens.size() > 4 && tokens[0] == "/GS1" && tokens[1] == "gs" && tokens[2] == "q" && tokens[4] == "gs", written.constData());
        QVERIFY2(written.endsWith("gs 0 G 0 0 0 0 k 2 w 0 J 0 j 10 M [ ] 0 d 10 20 30 40 re B Q"), written.constData());

        const PDFObject extGState = fixture.resources(key).getObject(PDFContentResourceCategory::ExtGState, tokens[3].mid(1));
        const PDFObject dictionaryObject = extGState.isReference() ? fixture.session()->getNewObject(extGState.getReference()) : extGState;
        QVERIFY2(dictionaryObject.isDictionary(), item.name);
        const PDFDictionary* dictionary = dictionaryObject.getDictionary();
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const QByteArray name = dictionary->getKey(i).getString();
            QVERIFY2(name == "OP" || name == "op" || name == "Type", name.constData());
        }
        QVERIFY2(dictionary->get("OP").isBool() && !dictionary->get("OP").getBool(), item.name);
        QVERIFY2(dictionary->get("op").isBool() && !dictionary->get("op").getBool(), item.name);
    }

    // A place without overprint (/OPM 1 alone has no effect): no ExtGState in the wrap
    ContentShapesFixture plain(plainDocument(""));
    const Key plainKey = plain.page();
    QString errorText;
    QVERIFY2(plain.execute(PDFContentShapeCommands::createAddPath(plain.node(plainKey, Kind::Root, 0), -1, rectanglePath(QRectF(10, 20, 30, 40)), white), &errorText), qPrintable(errorText));
    QCOMPARE(plain.written(plainKey), QByteArray("q 0 G 0 0 0 0 k 2 w 0 J 0 j 10 M [ ] 0 d 10 20 30 40 re B Q"));
}

void ContentShapesTest::addPathRefusals()
{
    ContentShapesFixture fixture(objectsDocument("BT /F1 10 Tf 5 5 Td (A) Tj ET"));
    const Key key = fixture.page();
    const PDFContentNodeReference root = fixture.node(key, Kind::Root, 0);
    const PDFContentContainerPointer before = fixture.session()->getContainer(key);

    PDFContentColorValue pattern;
    pattern.deviceSpace = "DeviceRGB";
    pattern.components = { 1.0, 0.5 };
    PDFContentShapeAppearance wrongColor = blackStroke();
    wrongColor.strokeColor = pattern;
    PDFContentShapeAppearance nothing = blackStroke();
    nothing.strokeColor.reset();
    PDFContentShapeAppearance wrongWidth = blackStroke(-1);
    PDFContentShapeAppearance wrongMiter = blackStroke();
    wrongMiter.miterLimit = 0.5;
    PDFContentShapeAppearance wrongDash = blackStroke();
    wrongDash.dash = PDFLineDashPattern({ 0.0, 0.0 }, 0.0);

    PDFContentPath onePoint;
    onePoint.moveTo(QPointF(1, 1));
    PDFContentPath notFinite = polyline({ QPointF(0, 0), QPointF(qInf(), 1) });

    struct Case
    {
        const char* name;
        PDFContentCommandPointer command;
    };

    const std::vector<Case> cases = {
        { "no fill and no stroke", PDFContentShapeCommands::createAddPath(root, -1, rectanglePath(QRectF(0, 0, 1, 1)), nothing) },
        { "an empty path", PDFContentShapeCommands::createAddPath(root, -1, PDFContentPath(), blackStroke()) },
        { "a path of one point", PDFContentShapeCommands::createAddPath(root, -1, onePoint, blackStroke()) },
        { "a point not finite", PDFContentShapeCommands::createAddPath(root, -1, notFinite, blackStroke()) },
        { "no device color", PDFContentShapeCommands::createAddPath(root, -1, rectanglePath(QRectF(0, 0, 1, 1)), wrongColor) },
        { "a negative width", PDFContentShapeCommands::createAddPath(root, -1, rectanglePath(QRectF(0, 0, 1, 1)), wrongWidth) },
        { "a miter limit below 1", PDFContentShapeCommands::createAddPath(root, -1, rectanglePath(QRectF(0, 0, 1, 1)), wrongMiter) },
        { "a dash of zeros", PDFContentShapeCommands::createAddPath(root, -1, rectanglePath(QRectF(0, 0, 1, 1)), wrongDash) },
        { "a parent inside of a text", PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::TextObject, 0), -1, rectanglePath(QRectF(0, 0, 1, 1)), blackStroke()) },
        { "a leaf as the parent", PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::TextShow, 0), -1, rectanglePath(QRectF(0, 0, 1, 1)), blackStroke()) },
    };

    // (The row "a singular matrix of the place" of the contract is no row: a singular CTM never reaches a node - the
    // content processor drops such a cm, the coordinator's decision of 2026-12-02.)
    for (const Case& item : cases)
    {
        QString errorText;
        QVERIFY2(item.command, item.name);
        QVERIFY2(!fixture.execute(item.command, &errorText), item.name);
        QVERIFY2(!errorText.isEmpty(), item.name);
        QVERIFY2(!item.command->isRefusedAsUnchanged(), item.name);
        QVERIFY2(fixture.session()->getContainer(key) == before, item.name);
    }
}

void ContentShapesTest::addThenEditPath()
{
    // The Pen: add_path "0 0 m 10 0 l", then edit_path "0 0 m 10 0 l 10 10 l" (the space of the node is the default
    // space here: the place has the identity matrix) - one node, two undo steps, three path operators written
    ContentShapesFixture fixture(plainDocument(""));
    PDFContentEditSession* session = fixture.session();
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createAddPath(fixture.node(key, Kind::Root, 0), -1, polyline({ QPointF(0, 0), QPointF(10, 0) }), blackStroke(1)), &errorText),
             qPrintable(errorText));
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    const PDFContentCommandPointer edit = PDFContentShapeCommands::createEditPath(path, polyline({ QPointF(0, 0), QPointF(10, 0), QPointF(10, 10) }), std::nullopt);
    QCOMPARE(edit->getType(), QByteArray("edit_path"));
    QVERIFY2(fixture.execute(edit, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.nodes(key, Kind::Path).size(), size_t(1));
    QCOMPARE(fixture.node(key, Kind::Path, 0), path);
    QCOMPARE(session->getUndoStack()->getCount(), size_t(2));
    QCOMPARE(fixture.written(key), QByteArray("q 0 G 1 w 0 J 0 j 10 M [ ] 0 d 0 0 m 10 0 l 10 10 l S Q"));
    QVERIFY(isSame(fixture.get(path)->getBoundingBox(), QRectF(0, 0, 10, 10)));

    // Undo, node by node
    QVERIFY(session->undo().has_value());
    QCOMPARE(fixture.written(key), QByteArray("q 0 G 1 w 0 J 0 j 10 M [ ] 0 d 0 0 m 10 0 l S Q"));
    QVERIFY(session->undo().has_value());
    QCOMPARE(fixture.written(key), QByteArray(""));
}

void ContentShapesTest::editPathKeepsPaint()
{
    // "0 0 m 10 0 l 10 10 l s" edited: the caller gives the path as it is painted (with h), the painting stays a stroke
    // without the close of s: "... h S" (ISO 32000-2, 8.5.3.1: s = h S)
    ContentShapesFixture fixture(plainDocument("0 0 m 10 0 l 10 10 l s"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    QVERIFY(fixture.get(path)->getData().paint.closeBeforePaint);
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createEditPath(path, polyline({ QPointF(0, 0), QPointF(10, 0), QPointF(10, 10) }, true), std::nullopt), &errorText),
             qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0 0 m 10 0 l 10 10 l h S"));
    QVERIFY(!fixture.get(path)->getData().paint.closeBeforePaint);
    QVERIFY(fixture.get(path)->getData().paint.stroke);
}

void ContentShapesTest::editPathMergeKey()
{
    // Two edits with the key 7 right after each other are one step (its result is the last path); with the key 0 two
    for (const quint64 mergeKey : { quint64(7), quint64(0) })
    {
        ContentShapesFixture fixture(plainDocument("0 0 m 10 0 l S"));
        PDFContentEditSession* session = fixture.session();
        const Key key = fixture.page();
        const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
        QVERIFY(fixture.execute(PDFContentShapeCommands::createEditPath(path, polyline({ QPointF(0, 0), QPointF(11, 0) }), std::nullopt, mergeKey)));
        QVERIFY(fixture.execute(PDFContentShapeCommands::createEditPath(path, polyline({ QPointF(0, 0), QPointF(12, 0) }), std::nullopt, mergeKey)));
        QCOMPARE(session->getUndoStack()->getCount(), size_t(mergeKey == 0 ? 2 : 1));
        QCOMPARE(fixture.written(key), QByteArray("0 0 m 12 0 l S"));
        QVERIFY(session->undo().has_value());
        QCOMPARE(fixture.written(key), mergeKey == 0 ? QByteArray("0 0 m 11 0 l S") : QByteArray("0 0 m 10 0 l S"));
    }

    // Another key is another step
    ContentShapesFixture fixture(plainDocument("0 0 m 10 0 l S"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    QVERIFY(fixture.execute(PDFContentShapeCommands::createEditPath(path, polyline({ QPointF(0, 0), QPointF(11, 0) }), std::nullopt, 7)));
    QVERIFY(fixture.execute(PDFContentShapeCommands::createEditPath(path, polyline({ QPointF(0, 0), QPointF(12, 0) }), std::nullopt, 8)));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(2));
}

void ContentShapesTest::editPathClipRule()
{
    // "0 0 10 10 re W n" with the rule evenodd: W* (ISO 32000-2, 8.5.4); the path stays
    ContentShapesFixture fixture(plainDocument("0 0 10 10 re W n"));
    const Key key = fixture.page();
    const PDFContentNodeReference clip = fixture.node(key, Kind::Path, 0);
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createEditPath(clip, std::nullopt, true), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0 0 10 10 re W* n"));
    QCOMPARE(fixture.get(clip)->getData().paint.clip, PDFContentPathPaint::Clip::EvenOdd);

    // Back to nonzero: W
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createEditPath(clip, std::nullopt, false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0 0 10 10 re W n"));

    // A path, which paints and clips ("re W f"), with a new path and the rule even-odd in one command: the path is
    // replaced, W* clips by the even-odd rule, f still paints it (the painting stays, 8.5.4)
    ContentShapesFixture both(plainDocument("0 0 10 10 re W f 0 0 50 50 re f"));
    const Key bothKey = both.page();
    const PDFContentNodeReference paintsAndClips = both.node(bothKey, Kind::Path, 0);
    QVERIFY2(both.execute(PDFContentShapeCommands::createEditPath(paintsAndClips, polyline({ QPointF(0, 0), QPointF(10, 0), QPointF(5, 10) }), true), &errorText), qPrintable(errorText));
    QCOMPARE(both.written(bothKey), QByteArray("0 0 m 10 0 l 5 10 l W* f 0 0 50 50 re f"));
    QCOMPARE(both.get(paintsAndClips)->getData().paint.clip, PDFContentPathPaint::Clip::EvenOdd);
    QVERIFY(both.get(paintsAndClips)->getData().paint.fill);
    QCOMPARE(both.session()->getUndoStack()->getCount(), size_t(1));
}

void ContentShapesTest::editPathRefusals()
{
    ContentShapesFixture fixture(plainDocument("0 0 10 10 re f q 0 0 5 5 re W n Q"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path, 0);
    const PDFContentContainerPointer before = fixture.session()->getContainer(key);
    PDFContentPath onePoint;
    onePoint.moveTo(QPointF(1, 1));

    struct Case
    {
        const char* name;
        PDFContentCommandPointer command;
        bool isUnchanged;
    };

    const std::vector<Case> cases = {
        { "nothing to change", PDFContentShapeCommands::createEditPath(path, std::nullopt, std::nullopt), false },
        { "not a path", PDFContentShapeCommands::createEditPath(fixture.node(key, Kind::Group, 0), polyline({ QPointF(0, 0), QPointF(1, 1) }), std::nullopt), false },
        { "a rule of a path without a clip", PDFContentShapeCommands::createEditPath(path, std::nullopt, true), false },
        { "an empty path", PDFContentShapeCommands::createEditPath(path, PDFContentPath(), std::nullopt), false },
        { "a path of one point", PDFContentShapeCommands::createEditPath(path, onePoint, std::nullopt), false },
        { "the same path", PDFContentShapeCommands::createEditPath(path, rectanglePath(QRectF(0, 0, 10, 10)), std::nullopt), true },
        { "the same rule", PDFContentShapeCommands::createEditPath(fixture.node(key, Kind::Path, 1), std::nullopt, false), true },
    };

    for (const Case& item : cases)
    {
        QString errorText;
        QVERIFY2(!fixture.execute(item.command, &errorText), item.name);
        QVERIFY2(!errorText.isEmpty(), item.name);
        QVERIFY2(item.command->isRefusedAsUnchanged() == item.isUnchanged, item.name);
        QVERIFY2(fixture.session()->getContainer(key) == before, item.name);
    }
}

void ContentShapesTest::addAndEditJson()
{
    // toJson, fromJson on a fresh session of the same document, execute: the same written content
    const QByteArray content("0 0 5 5 re f q 0 0 50 50 re W n Q");
    ContentShapesFixture live(plainDocument(content));
    const Key key = live.page();
    PDFContentShapeAppearance appearance = blackStroke(3);
    appearance.dash = PDFLineDashPattern({ 3.0, 2.0 }, 1.0);
    appearance.lineCap = 1;
    appearance.lineJoin = 2;
    appearance.miterLimit = 4;
    PDFContentColorValue cyan;
    cyan.deviceSpace = "DeviceCMYK";
    cyan.components = { 1.0, 0.0, 0.0, 0.0 };
    appearance.fillColor = cyan;

    std::vector<PDFContentCommandPointer> commands;
    commands.push_back(PDFContentShapeCommands::createAddPath(live.node(key, Kind::Root, 0), 1, polyline({ QPointF(1, 1), QPointF(20, 1), QPointF(20, 9) }, true), appearance));
    commands.push_back(PDFContentShapeCommands::createEditPath(live.node(key, Kind::Path, 0), polyline({ QPointF(0, 0), QPointF(6, 0), QPointF(6, 6) }), std::nullopt, 5));
    commands.push_back(PDFContentShapeCommands::createEditPath(live.node(key, Kind::Path, 1), std::nullopt, true));

    ContentShapesFixture replay(plainDocument(content));
    const Key replayKey = replay.page();
    for (const PDFContentCommandPointer& command : commands)
    {
        QString errorText;
        QVERIFY2(live.execute(command, &errorText), qPrintable(errorText));

        const QJsonObject json = command->toJson();
        std::vector<QString> errors;
        const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
        QVERIFY2(read && errors.empty(), errors.empty() ? "no command" : qPrintable(errors.front()));
        QCOMPARE(read->toJson(), json);
        QVERIFY2(replay.execute(read, &errorText), qPrintable(errorText));
        QCOMPARE(replay.written(replayKey), live.written(key));
    }

    // The new path in front of the group (index 1): the stroke color, the fill color, the line properties; filled and
    // stroked by the nonzero rule: B. The first path rewritten, the clip with W*.
    QCOMPARE(live.written(key), QByteArray("0 0 m 6 0 l 6 6 l f q 0 G 1 0 0 0 k 3 w 1 J 2 j 4 M [ 3 2 ] 1 d 1 1 m 20 1 l 20 9 l h B Q q 0 0 50 50 re W* n Q"));

    // The JSON keys of the contract
    const QJsonObject add = commands[0]->toJson();
    QCOMPARE(add.value("type").toString(), QStringLiteral("add_path"));
    QCOMPARE(add.value("dash").toArray(), QJsonArray({ QJsonArray({ 3, 2 }), 1 }));
    QCOMPARE(add.value("lineWidth").toDouble(), 3.0);
    QCOMPARE(add.value("evenOdd").toBool(), false);
    QCOMPARE(commands[2]->toJson().value("clipRule").toString(), QStringLiteral("evenodd"));
    QCOMPARE(commands[1]->toJson().value("mergeKey").toInteger(), qint64(5));

    // Refusals of the reader name the key
    struct Case
    {
        const char* name;
        QJsonObject object;
        QString prefix;
    };

    auto changed = [](QJsonObject object, const char* key, const QJsonValue& value)
    {
        object.insert(QLatin1String(key), value);
        return object;
    };

    const QString path = QStringLiteral("operations.items[2]");
    const std::vector<Case> cases = {
        { "path of a wrong segment", changed(add, "path", QJsonArray({ QJsonArray({ "q" }) })), path + ".path: " },
        { "color", changed(add, "fillColor", QStringLiteral("red")), path + ".fillColor: " },
        { "dash", changed(add, "dash", QJsonArray({ 1, 2 })), path + ".dash: " },
        { "cap", changed(add, "lineCap", 3), path + ".lineCap: " },
        { "even-odd", changed(add, "evenOdd", 1), path + ".evenOdd: " },
        { "unknown key", changed(add, "radius", 1), path + ": " },
        { "rule", changed(commands[2]->toJson(), "clipRule", QStringLiteral("winding")), path + ".clipRule: " },
        { "merge key", changed(commands[1]->toJson(), "mergeKey", -1), path + ".mergeKey: " },
    };

    for (const Case& item : cases)
    {
        std::vector<QString> errors;
        QVERIFY2(Factory::fromJson(item.object, replay.session(), path, &errors) == nullptr, item.name);
        QVERIFY2(!errors.empty() && errors.front().startsWith(item.prefix), errors.empty() ? item.name : qPrintable(errors.front()));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 2 (pdfcontentcommands_shapes.h): clipping
// ---------------------------------------------------------------------------------------------------------------------

void ContentShapesTest::makeFromPath()
{
    // "1 0 0 rg 0 0 100 100 re f 0 0 1 rg 10 10 30 30 re f": the second (blue) path becomes the clip of the first (red).
    // The group stands at the place of the red path (its state: the red fill), the clip is its first child - "W n" (the
    // blue path filled by the nonzero rule), the red path follows unchanged (it saw red, it sees red). The state run
    // "0 0 1 rg" stays where it was for what follows. The clip keeps its painting for the release (paintBeforeClip:
    // a fill, nonzero) and its blue in its override (R-2: it moved from the blue state into the red one) - not written,
    // a clipping path paints nothing.
    ContentShapesFixture fixture(plainDocument("1 0 0 rg 0 0 100 100 re f 0 0 1 rg 10 10 30 30 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference red = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference blue = fixture.node(key, Kind::Path, 1);
    QString errorText;
    const PDFContentCommandPointer command = PDFContentShapeCommands::createMakeClippingGroup(blue, { red });
    QCOMPARE(command->getType(), QByteArray("make_clipping_group"));
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg q 10 10 30 30 re W n 0 0 100 100 re f Q 0 0 1 rg"));

    const PDFContentNodeReference group = fixture.node(key, Kind::Group, 0);
    QCOMPARE(command->getChange().addedNodes.front(), group);
    const PDFContentContainerPointer container = fixture.session()->getContainer(key);
    QCOMPARE(PDFContentShapeCommands::getClippingPath(*container, group.node), blue.node);
    QCOMPARE(container->getNode(group.node)->getChildren().front()->getId(), blue.node);

    const PDFContentNode::Data& clip = fixture.get(blue)->getData();
    QVERIFY(clip.hasClipEffect);
    QVERIFY(clip.paint.isClippingPath());
    QCOMPARE(clip.paint.clip, PDFContentPathPaint::Clip::NonZero);
    QVERIFY(clip.paintBeforeClip.has_value());
    QVERIFY(clip.paintBeforeClip->fill && !clip.paintBeforeClip->stroke && !clip.paintBeforeClip->fillEvenOdd);
    QVERIFY(clip.override && clip.override->properties.count(Property::FillColor));
    QCOMPARE(clip.override->properties.at(Property::FillColor).color.components, std::vector<PDFReal>({ 0.0, 0.0, 1.0 }));

    // A path filled by the even-odd rule clips by W*
    ContentShapesFixture evenOdd(plainDocument("0 0 100 100 re f 10 10 30 30 re f*"));
    const Key evenOddKey = evenOdd.page();
    QVERIFY2(evenOdd.execute(PDFContentShapeCommands::createMakeClippingGroup(evenOdd.node(evenOddKey, Kind::Path, 1), { evenOdd.node(evenOddKey, Kind::Path, 0) }), &errorText),
             qPrintable(errorText));
    QCOMPARE(evenOdd.written(evenOddKey), QByteArray("q 10 10 30 30 re W* n 0 0 100 100 re f Q"));
}

void ContentShapesTest::makeFromShape()
{
    // The same page, an ellipse in the box (0, 0, 60, 60) as a new clip over both paths, even-odd: "W* n". The red path
    // sees red as before; the blue one is behind the red one inside of the group, where the fill is red: its blue is
    // baked into a wrap (R-2); "0 0 1 rg" stays behind the group for what follows.
    ContentShapesFixture fixture(plainDocument("1 0 0 rg 0 0 100 100 re f 0 0 1 rg 10 10 30 30 re f"));
    const Key key = fixture.page();
    const PDFContentPath ellipse = PDFContentShapes::createEllipse(QRectF(0, 0, 60, 60));
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(ellipse, true, { fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) }), &errorText),
             qPrintable(errorText));

    const QByteArray written = fixture.written(key);
    QVERIFY2(written.startsWith("1 0 0 rg q 60 30 m "), written.constData());
    QVERIFY2(written.endsWith(" h W* n 0 0 100 100 re f q 0 0 1 rg 10 10 30 30 re f Q Q 0 0 1 rg"), written.constData());

    // The clip: a new node of the session, the ellipse in the space of the place (the identity), no painting to give back
    const PDFContentNodeReference group = fixture.node(key, Kind::Group, 0);
    const PDFContentNodeId clipId = PDFContentShapeCommands::getClippingPath(*fixture.session()->getContainer(key), group.node);
    QVERIFY(clipId.value >= PDFContentEditSession::FIRST_SESSION_NODE_ID);
    const PDFContentNode::Data& clip = fixture.get(PDFContentNodeReference{ key, clipId })->getData();
    QCOMPARE(clip.paint.clip, PDFContentPathPaint::Clip::EvenOdd);
    QVERIFY(!clip.paintBeforeClip.has_value());
    QVERIFY(!clip.override.has_value());
    QCOMPARE(clip.path.getSegments().size(), ellipse.getSegments().size());
    QCOMPARE(clip.path.getSegments()[1].points[2], ellipse.getSegments()[1].points[2]);

    // Under a matrix: the path is given in the default space and written in the space of the place
    ContentShapesFixture scaled(plainDocument("2 0 0 2 0 0 cm 0 0 10 10 re f"));
    const Key scaledKey = scaled.page();
    QVERIFY2(scaled.execute(PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 10, 10)), false, { scaled.node(scaledKey, Kind::Path, 0) }), &errorText),
             qPrintable(errorText));
    QCOMPARE(scaled.written(scaledKey), QByteArray("2 0 0 2 0 0 cm q 0 0 5 5 re W n 0 0 10 10 re f Q"));
}

void ContentShapesTest::makeNotNeighbors()
{
    // A, B, C with A and C clipped: the group at the place of A holds the clip, A, C; B is painted after them now
    ContentShapesFixture fixture(plainDocument("0 0 5 5 re f 10 0 5 5 re f 20 0 5 5 re f"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 50, 50)), false,
                                                                             { fixture.node(key, Kind::Path, 2), fixture.node(key, Kind::Path, 0) }), &errorText),
             qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 0 0 50 50 re W n 0 0 5 5 re f 20 0 5 5 re f Q 10 0 5 5 re f"));

    // The box of the group is the box of its clipped nodes (not clipped by the path)
    QVERIFY(isSame(fixture.get(fixture.node(key, Kind::Group, 0))->getBoundingBox(), QRectF(0, 0, 25, 5)));
}

void ContentShapesTest::makeRefusals()
{
    ContentShapesFixture fixture(objectsDocument("0 0 5 5 re f q 10 0 5 5 re f Q 0 0 50 50 re W n 20 0 5 5 re f 30 0 5 5 re f BT /F1 10 Tf (A) Tj ET"));
    const Key key = fixture.page();
    const PDFContentContainerPointer before = fixture.session()->getContainer(key);
    const PDFContentNodeReference a = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference inGroup = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference clipping = fixture.node(key, Kind::Path, 2);
    const PDFContentNodeReference c = fixture.node(key, Kind::Path, 3);
    const PDFContentNodeReference d = fixture.node(key, Kind::Path, 4);
    const PDFContentNodeReference text = fixture.node(key, Kind::TextObject, 0);
    QVERIFY(fixture.get(clipping)->getData().paint.isClippingPath());

    struct Case
    {
        const char* name;
        PDFContentCommandPointer command;
    };

    const std::vector<Case> cases = {
        { "no object", PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 1, 1)), false, { }) },
        { "nodes of two parents", PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 1, 1)), false, { a, inGroup }) },
        { "a clipped path with W, whose clip would be lost", PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 1, 1)), false, { clipping, c }) },
        { "the clip among the clipped nodes", PDFContentShapeCommands::createMakeClippingGroup(c, { c, d }) },
        { "a clip, which clips already", PDFContentShapeCommands::createMakeClippingGroup(clipping, { d }) },
        { "a text as the clip", PDFContentShapeCommands::createMakeClippingGroup(text, { d }) },
        { "a clip of another parent", PDFContentShapeCommands::createMakeClippingGroup(inGroup, { a }) },
        { "an empty shape", PDFContentShapeCommands::createMakeClippingGroup(PDFContentPath(), false, { a }) },
    };

    for (const Case& item : cases)
    {
        QString errorText;
        QVERIFY2(!fixture.execute(item.command, &errorText), item.name);
        QVERIFY2(!errorText.isEmpty(), item.name);
        QVERIFY2(fixture.session()->getContainer(key) == before, item.name);
    }

    // The clip with W together with everything behind it is clipped: allowed (the group then holds both clips)
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 1, 1)), false, { clipping, c, d, text }), &errorText), qPrintable(errorText));
}

void ContentShapesTest::makeUnselectedClip()
{
    // "0 0 5 5 re f 0 0 3 3 re W n 10 0 5 5 re f": the third path C lies behind a clip set without q (W n at the root)
    // and is invisible (outside of 0 0 3 3). Clipping A and C would move C in front of the W n into the group, where
    // it is no longer clipped by it (zadani_jadro.md 4.4: a node, which the user did not touch, sees the same state;
    // ISO 32000-2, 8.5.4: the clip holds to the end of its parent). Refused with the text, the model unchanged - in
    // both forms. Nodes on one side of the clip are clipped as before.
    const QString expected = QStringLiteral("A clipping path lies between the objects to clip: the objects behind it would lose it. Clip it together with them, or clip objects on one side of it.");
    ContentShapesFixture fixture(plainDocument("0 0 5 5 re f 0 0 3 3 re W n 10 0 5 5 re f 20 0 5 5 re f"));
    const Key key = fixture.page();
    const PDFContentContainerPointer before = fixture.session()->getContainer(key);
    const PDFContentNodeReference a = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference clipping = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference c = fixture.node(key, Kind::Path, 2);
    const PDFContentNodeReference d = fixture.node(key, Kind::Path, 3);
    QVERIFY(fixture.get(clipping)->getData().paint.isClippingPath());

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 50, 50)), false, { a, c }), &errorText));
    QCOMPARE(errorText, expected);
    QVERIFY(fixture.session()->getContainer(key) == before);

    // Form (a): the clip D and the clipped A - the named nodes A and D enclose the clip set without q
    errorText.clear();
    QVERIFY(!fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(d, { a }), &errorText));
    QCOMPARE(errorText, expected);
    QVERIFY(fixture.session()->getContainer(key) == before);

    // C and D behind the clip: they stay behind it (the group stands at the place of C)
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 50, 50)), false, { c, d }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0 0 5 5 re f 0 0 3 3 re W n q 0 0 50 50 re W n 10 0 5 5 re f 20 0 5 5 re f Q"));
}

void ContentShapesTest::releaseRestoresPaint()
{
    // makeFromPath, then Release: the blue path is painted blue again by its wrap (the override kept since Make), the red
    // one red; no group, no W. The blue path goes back on top of the red one, where it stood before the make (one
    // clipped node was painted before it). (This row asserted the blue path in front of the red one before - covered
    // by it, the shape used as the clip would vanish after Make and Release.)
    ContentShapesFixture fixture(plainDocument("1 0 0 rg 0 0 100 100 re f 0 0 1 rg 10 10 30 30 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference red = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference blue = fixture.node(key, Kind::Path, 1);
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(blue, { red }), &errorText), qPrintable(errorText));
    const PDFContentCommandPointer release = PDFContentShapeCommands::createReleaseClippingGroup(fixture.node(key, Kind::Group, 0));
    QCOMPARE(release->getType(), QByteArray("release_clipping_group"));
    QVERIFY2(fixture.execute(release, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg 0 0 100 100 re f q 0 0 1 rg 10 10 30 30 re f Q 0 0 1 rg"));

    const PDFContentNode::Data& path = fixture.get(blue)->getData();
    QVERIFY(!path.hasClipEffect);
    QVERIFY(!path.paintBeforeClip.has_value());
    QCOMPARE(path.paintBeforeClipIndex, size_t(0));
    QVERIFY(path.paint.fill && path.paint.clip == PDFContentPathPaint::Clip::None);
    QVERIFY(fixture.nodes(key, Kind::Group).empty());
}

void ContentShapesTest::releaseKeepsOrder()
{
    // Make (a) remembers the place of the clip among the clipped nodes (the number of them painted before it) and
    // Release puts the painted path back there, so the order of painting of the clip and the clipped nodes is the one
    // before the make
    QString errorText;

    // The clip at the bottom: the red square (painted first) clips the blue one. The group stands at the place of the
    // blue square with its state (blue fill); the red clip keeps its red in its override. Released: red first (its
    // wrap gives it red), then blue.
    {
        ContentShapesFixture fixture(plainDocument("1 0 0 rg 10 10 30 30 re f 0 0 1 rg 0 0 100 100 re f"));
        const Key key = fixture.page();
        const PDFContentNodeReference red = fixture.node(key, Kind::Path, 0);
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(red, { fixture.node(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg 0 0 1 rg q 10 10 30 30 re W n 0 0 100 100 re f Q"));
        QCOMPARE(fixture.get(red)->getData().paintBeforeClipIndex, size_t(0));
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createReleaseClippingGroup(fixture.node(key, Kind::Group, 0)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg 0 0 1 rg q 1 0 0 rg 10 10 30 30 re f Q 0 0 100 100 re f"));
    }

    // The clip in the middle of nodes, which are not neighbors: A B C D, C clips A and D (B is not clipped and lies
    // between them). One clipped node (A) was painted before C. The group (C as W n, A, D) stands at the place of A,
    // B behind it; released: A, C, D in their old order, then B.
    {
        ContentShapesFixture fixture(plainDocument("0 0 5 5 re f 10 0 5 5 re f 20 0 5 5 re f 30 0 5 5 re f"));
        const Key key = fixture.page();
        const PDFContentNodeReference c = fixture.node(key, Kind::Path, 2);
        const PDFContentNodeReference d = fixture.node(key, Kind::Path, 3);
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(c, { d, fixture.node(key, Kind::Path, 0) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("q 20 0 5 5 re W n 0 0 5 5 re f 30 0 5 5 re f Q 10 0 5 5 re f"));
        QCOMPARE(fixture.get(c)->getData().paintBeforeClipIndex, size_t(1));
        QCOMPARE(fixture.get(c)->getData().paintBeforeClipNext, d.node);
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createReleaseClippingGroup(fixture.node(key, Kind::Group, 0)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("0 0 5 5 re f 20 0 5 5 re f 30 0 5 5 re f 10 0 5 5 re f"));
    }

    // The group changed meanwhile: A B C, C clips A and B (two clipped nodes before it), then B is deleted. Released,
    // the place 2 is clamped to the one node left: A, then C.
    {
        ContentShapesFixture fixture(plainDocument("0 0 5 5 re f 10 0 5 5 re f 20 0 5 5 re f"));
        const Key key = fixture.page();
        const PDFContentNodeReference b = fixture.node(key, Kind::Path, 1);
        const PDFContentNodeReference c = fixture.node(key, Kind::Path, 2);
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(c, { fixture.node(key, Kind::Path, 0), b }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("q 20 0 5 5 re W n 0 0 5 5 re f 10 0 5 5 re f Q"));
        QCOMPARE(fixture.get(c)->getData().paintBeforeClipIndex, size_t(2));
        QVERIFY(!fixture.get(c)->getData().paintBeforeClipNext.isValid());
        QVERIFY2(fixture.execute(PDFContentCommandFactory::createDelete({ b }), &errorText), qPrintable(errorText));
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createReleaseClippingGroup(fixture.node(key, Kind::Group, 0)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("0 0 5 5 re f 20 0 5 5 re f"));
    }

    // Make remembers the clipped node painted right after the clip (the clip stood behind it), and Release puts the clip
    // back right before it while it is a child of the group. A P B, P clips A and B: one clipped node (A) before P, B
    // right after it; the group (P as W n, A, B) stands at the place of A.
    for (int variant = 0; variant < 3; ++variant)
    {
        ContentShapesFixture fixture(plainDocument("0 0 5 5 re f 10 0 5 5 re f 20 0 5 5 re f"));
        const Key key = fixture.page();
        const PDFContentNodeReference a = fixture.node(key, Kind::Path, 0);
        const PDFContentNodeReference p = fixture.node(key, Kind::Path, 1);
        const PDFContentNodeReference b = fixture.node(key, Kind::Path, 2);
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(p, { a, b }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), QByteArray("q 10 0 5 5 re W n 0 0 5 5 re f 20 0 5 5 re f Q"));
        QCOMPARE(fixture.get(p)->getData().paintBeforeClipIndex, size_t(1));
        QCOMPARE(fixture.get(p)->getData().paintBeforeClipNext, b.node);
        const PDFContentNodeReference group = fixture.node(key, Kind::Group, 0);

        QByteArray expected;
        switch (variant)
        {
            case 0:
                // A (painted before P) deleted in the group: P goes back right before B - behind it, as it stood (the
                // place 1 of the count would put P above B)
                QVERIFY2(fixture.execute(PDFContentCommandFactory::createDelete({ a }), &errorText), qPrintable(errorText));
                expected = "10 0 5 5 re f 20 0 5 5 re f";
                break;
            case 1:
                // A brought to the front inside the group (P, B, A): P goes back right before B - P, B, A (the place 1
                // of the count would give B, P, A: P above B)
                QVERIFY2(fixture.execute(PDFContentCommandFactory::createReorder({ a }, group, -1, PDFContentCommandFactory::ReorderMode::KeepLayerAndTag), &errorText), qPrintable(errorText));
                QCOMPARE(fixture.written(key), QByteArray("q 10 0 5 5 re W n 20 0 5 5 re f 0 0 5 5 re f Q"));
                expected = "10 0 5 5 re f 20 0 5 5 re f 0 0 5 5 re f";
                break;
            default:
                // B (the node P stood behind) deleted: no such child any more, the count places P - behind the one
                // clipped node before it: A, P
                QVERIFY2(fixture.execute(PDFContentCommandFactory::createDelete({ b }), &errorText), qPrintable(errorText));
                expected = "0 0 5 5 re f 10 0 5 5 re f";
                break;
        }
        QVERIFY2(fixture.execute(PDFContentShapeCommands::createReleaseClippingGroup(fixture.node(key, Kind::Group, 0)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), expected);
        QVERIFY(!fixture.get(p)->getData().paintBeforeClipNext.isValid());
    }
}

void ContentShapesTest::releaseDeletesDrawnClip()
{
    // makeFromShape, then Release: the drawn ellipse is gone; the two paths paint as before the make (the blue one keeps
    // the wrap R-2 gave it in the group)
    ContentShapesFixture fixture(plainDocument("1 0 0 rg 0 0 100 100 re f 0 0 1 rg 10 10 30 30 re f"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createMakeClippingGroup(PDFContentShapes::createEllipse(QRectF(0, 0, 60, 60)), true,
                                                                             { fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) }), &errorText),
             qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createReleaseClippingGroup(fixture.node(key, Kind::Group, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg 0 0 100 100 re f q 0 0 1 rg 10 10 30 30 re f Q 0 0 1 rg"));
    QCOMPARE(fixture.nodes(key, Kind::Path).size(), size_t(2));
}

void ContentShapesTest::releaseOfDocumentGroup()
{
    // A clipping group of the document: its clip is deleted, "1 0 0 rg" inside is baked into the wrap of the path (R-2)
    ContentShapesFixture fixture(plainDocument("q 0 0 50 50 re W n 1 0 0 rg 0 0 100 100 re f Q"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentShapeCommands::createReleaseClippingGroup(fixture.node(key, Kind::Group, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 1 0 0 rg 0 0 100 100 re f Q"));
    QCOMPARE(fixture.nodes(key, Kind::Path).size(), size_t(1));
}

void ContentShapesTest::releaseRefusals()
{
    struct Case
    {
        const char* name;
        QByteArray content;
        Kind kind;
    };

    const std::vector<Case> cases = {
        { "a plain group", "q 0 0 5 5 re f Q", Kind::Group },
        { "a group, whose clip is not its first object", "q 0 0 5 5 re f 0 0 10 10 re W n 1 1 1 1 re f Q", Kind::Group },
        { "a group with two clips", "q 0 0 10 10 re W n 0 0 5 5 re W n 1 1 1 1 re f Q", Kind::Group },
        { "a group, which is not closed", "q 0 0 10 10 re W n 0 0 5 5 re f", Kind::Group },
        { "a path", "0 0 10 10 re f", Kind::Path },
    };

    for (const Case& item : cases)
    {
        ContentShapesFixture fixture(plainDocument(item.content));
        const Key key = fixture.page();
        const PDFContentContainerPointer before = fixture.session()->getContainer(key);
        const PDFContentNodeReference node = fixture.node(key, item.kind, 0);
        QVERIFY2(node.isValid(), item.name);
        QVERIFY2(!PDFContentShapeCommands::getClippingPath(*before, node.node).isValid(), item.name);
        QString errorText;
        QVERIFY2(!fixture.execute(PDFContentShapeCommands::createReleaseClippingGroup(node), &errorText), item.name);
        QVERIFY2(!errorText.isEmpty(), item.name);
        QVERIFY2(fixture.session()->getContainer(key) == before, item.name);
    }
}

void ContentShapesTest::clippingPathDefinition()
{
    // The first child, which is no state run, is the clip: "q 1 0 0 rg 0 0 10 10 re W n ... Q" is a clipping group;
    // "W* n" too; a clip set without q (a child of the root) is shown, not released
    ContentShapesFixture fixture(plainDocument("q 1 0 0 rg 0 0 10 10 re W* n 0 0 5 5 re f Q 0 0 20 20 re W n"));
    const Key key = fixture.page();
    const PDFContentContainerPointer container = fixture.session()->getContainer(key);
    QCOMPARE(PDFContentShapeCommands::getClippingPath(*container, fixture.node(key, Kind::Group, 0).node), fixture.node(key, Kind::Path, 0).node);
    QVERIFY(!PDFContentShapeCommands::getClippingPath(*container, fixture.node(key, Kind::Root, 0).node).isValid());
    QVERIFY(!PDFContentShapeCommands::getClippingPath(*container, fixture.node(key, Kind::Path, 2).node).isValid());
    QVERIFY(!PDFContentShapeCommands::getClippingPath(*container, PDFContentNodeId{ 12345 }).isValid());
}

void ContentShapesTest::everyCommandUndoRedo()
{
    // Apply, revert, apply of each command gives the same written content and the same identifiers
    struct Case
    {
        const char* name;
        QByteArray content;
        std::function<PDFContentCommandPointer(const ContentShapesFixture&, const Key&)> create;
    };

    const std::vector<Case> cases = {
        { "add_path", "0 0 5 5 re f",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createAddPath(f.node(k, Kind::Root, 0), -1, rectanglePath(QRectF(1, 1, 2, 2)), blackStroke()); } },
        { "edit_path", "0 0 5 5 re f",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createEditPath(f.node(k, Kind::Path, 0), polyline({ QPointF(0, 0), QPointF(4, 4) }), std::nullopt); } },
        { "make (a)", "0 0 5 5 re f 1 1 2 2 re f",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createMakeClippingGroup(f.node(k, Kind::Path, 1), { f.node(k, Kind::Path, 0) }); } },
        { "make (b)", "0 0 5 5 re f",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(1, 1, 2, 2)), false, { f.node(k, Kind::Path, 0) }); } },
        { "release", "q 0 0 50 50 re W n 1 0 0 rg 0 0 100 100 re f Q",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createReleaseClippingGroup(f.node(k, Kind::Group, 0)); } },
    };

    for (const Case& item : cases)
    {
        ContentShapesFixture fixture(plainDocument(item.content));
        PDFContentEditSession* session = fixture.session();
        const Key key = fixture.page();
        const QByteArray original = fixture.written(key);
        QString errorText;
        QVERIFY2(fixture.execute(item.create(fixture, key), &errorText), qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(item.name), errorText)));

        const QByteArray after = fixture.written(key);
        const std::vector<PDFContentNodeId> paths = fixture.nodes(key, Kind::Path);
        const std::vector<PDFContentNodeId> groups = fixture.nodes(key, Kind::Group);
        QVERIFY2(after != original, item.name);

        QVERIFY2(session->undo().has_value(), item.name);
        QVERIFY2(fixture.written(key) == original, item.name);
        QVERIFY2(session->getContainer(key)->isUnchanged(), item.name);
        QVERIFY2(session->redo().has_value(), item.name);
        QVERIFY2(fixture.written(key) == after, item.name);
        QVERIFY2(fixture.nodes(key, Kind::Path) == paths, item.name);
        QVERIFY2(fixture.nodes(key, Kind::Group) == groups, item.name);
    }
}

void ContentShapesTest::everyCommandJson()
{
    // toJson, then fromJson on a fresh session of the same document, then execute: the same written content
    struct Case
    {
        const char* name;
        QByteArray content;
        std::function<PDFContentCommandPointer(const ContentShapesFixture&, const Key&)> create;
    };

    const std::vector<Case> cases = {
        { "make (a)", "0 0 5 5 re f 1 1 2 2 re f*",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createMakeClippingGroup(f.node(k, Kind::Path, 1), { f.node(k, Kind::Path, 0) }); } },
        { "make (b)", "0 0 5 5 re f 9 9 1 1 re f",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createMakeClippingGroup(polyline({ QPointF(0, 0), QPointF(4, 0), QPointF(0, 4) }, true), true,
                                                                                                                       { f.node(k, Kind::Path, 0), f.node(k, Kind::Path, 1) }); } },
        { "release", "q 0 0 50 50 re W n 1 0 0 rg 0 0 100 100 re f Q",
          [](const ContentShapesFixture& f, const Key& k) { return PDFContentShapeCommands::createReleaseClippingGroup(f.node(k, Kind::Group, 0)); } },
    };

    for (const Case& item : cases)
    {
        ContentShapesFixture live(plainDocument(item.content));
        const Key key = live.page();
        const PDFContentCommandPointer command = item.create(live, key);
        const QJsonObject json = command->toJson();
        QString errorText;
        QVERIFY2(live.execute(command, &errorText), item.name);

        ContentShapesFixture replay(plainDocument(item.content));
        const Key replayKey = replay.page();
        std::vector<QString> errors;
        const PDFContentCommandPointer read = Factory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
        QVERIFY2(read && errors.empty(), errors.empty() ? item.name : qPrintable(errors.front()));
        QCOMPARE(read->toJson(), json);
        QVERIFY2(replay.execute(read, &errorText), item.name);
        QCOMPARE(replay.written(replayKey), live.written(key));
    }

    // The JSON of the two forms and its refusals
    ContentShapesFixture fixture(plainDocument("0 0 5 5 re f 1 1 2 2 re f"));
    const Key key = fixture.page();
    const QJsonObject formA = PDFContentShapeCommands::createMakeClippingGroup(fixture.node(key, Kind::Path, 1), { fixture.node(key, Kind::Path, 0) })->toJson();
    QVERIFY(formA.contains("clip") && formA.contains("ids") && !formA.contains("path"));
    const QJsonObject formB = PDFContentShapeCommands::createMakeClippingGroup(rectanglePath(QRectF(0, 0, 1, 1)), true, { fixture.node(key, Kind::Path, 0) })->toJson();
    QVERIFY(formB.contains("path") && formB.value("evenOdd").toBool() && !formB.contains("clip"));

    QJsonObject both = formA;
    both.insert("path", formB.value("path"));
    QJsonObject neither = formA;
    neither.remove("clip");
    QJsonObject ruleOfClip = formA;
    ruleOfClip.insert("evenOdd", true);
    for (const QJsonObject& wrong : { both, neither, ruleOfClip })
    {
        std::vector<QString> errors;
        QVERIFY(Factory::fromJson(wrong, fixture.session(), QStringLiteral("operations.items[0]"), &errors) == nullptr);
        QVERIFY(!errors.empty() && errors.front().startsWith(QStringLiteral("operations.items[0]")));
    }
}

QTEST_MAIN(ContentShapesTest)

#include "tst_contentshapestest.moc"
