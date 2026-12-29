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

// The helpers of the painters (pdfpainterutils.*): the pens and brushes of a graphic state, rectangles and clips, and the geometry
// of thin shapes, lines and dashes (PDFDeviceGeometry) for the shapes that a usual page does not have. The pages are in
// tst_pagedrawingtest.cpp. The expected numbers are computed from the geometry of the shapes and from the rule in pdfpainterutils.h.

#include <QtTest>

#include "pdfpagecontentprocessor.h"
#include "pdfpainterutils.h"
#include "pdfpathboolean.h"

#include <QGuiApplication>
#include <QImage>
#include <QPaintDevice>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRegularExpression>

#include <cmath>
#include <limits>
#include <vector>

using namespace pdf;

/// A device that only says its type
class TestPaintDevice : public QPaintDevice
{
public:
    explicit TestPaintDevice(int type) : m_type(type) { }

    virtual int devType() const override { return m_type; }
    virtual QPaintEngine* paintEngine() const override { return nullptr; }

private:
    int m_type;
};

/// Paths and measuring (static members only)
class PainterUtilsTestHelper
{
public:
    PainterUtilsTestHelper() = delete;

    static constexpr double INF = std::numeric_limits<double>::infinity();

    static QPainterPath createPolyline(const QPolygonF& points)
    {
        QPainterPath path;
        path.addPolygon(points);
        return path;
    }

    /// A rectangle by its corners in the usual order, a side can have zero length
    static QPainterPath createRectangle(double x, double y, double width, double height)
    {
        QPainterPath path;
        path.moveTo(x, y);
        path.lineTo(x + width, y);
        path.lineTo(x + width, y + height);
        path.lineTo(x, y + height);
        path.closeSubpath();
        return path;
    }

    /// Area of the path with the nonzero rule, which has one orientation and does not cross itself
    static double getArea(const QPainterPath& path)
    {
        double area = 0.0;
        for (const QPolygonF& polygon : path.simplified().toSubpathPolygons())
        {
            for (int i = 0; i + 1 < polygon.size(); ++i)
            {
                area += 0.5 * (polygon[i].x() * polygon[i + 1].y() - polygon[i + 1].x() * polygon[i].y());
            }
        }
        return std::abs(area);
    }

    static double getInk(const QImage& image)
    {
        double ink = 0.0;
        for (int row = 0; row < image.height(); ++row)
        {
            for (int column = 0; column < image.width(); ++column)
            {
                ink += 1.0 - qGreen(image.pixel(column, row)) / 255.0;
            }
        }
        return ink;
    }

    /// Distance of the point from the beginning of the line, measured along the line
    static double getDistance(const QPolygonF& line, const QPointF& point)
    {
        double begin = 0.0;
        for (int i = 0; i + 1 < line.size(); ++i)
        {
            const QPointF segment = line[i + 1] - line[i];
            const double length = std::hypot(segment.x(), segment.y());
            const QPointF difference = point - line[i];
            const double along = QPointF::dotProduct(difference, segment) / length;
            const double across = (difference.x() * segment.y() - difference.y() * segment.x()) / length;
            if (std::abs(across) < 1e-3 && along > -0.02 && along < length - 0.02)
            {
                return begin + along;
            }
            begin += length;
        }
        return begin;
    }

    static double getLength(const QPolygonF& line)
    {
        double length = 0.0;
        for (int i = 0; i + 1 < line.size(); ++i)
        {
            length += QLineF(line[i], line[i + 1]).length();
        }
        return length;
    }
};

using Helper = PainterUtilsTestHelper;

class PainterUtilsTest : public QObject
{
    Q_OBJECT

public:
    /// The fonts need QGuiApplication, no window is shown
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    // PDFPainterHelper
    void bubble_data();
    void bubble();
    void penAndBrushOfState();
    void unitOfWidePen_data();
    void unitOfWidePen();
    void pixelDevices_data();
    void pixelDevices();
    void rectangles_data();
    void rectangles();
    void thinClips_data();
    void thinClips();
    void thinClipsInsideOfOthers_data();
    void thinClipsInsideOfOthers();
    void thinClipOfManyObjects();
    void thinClipOnDeviceWithOffset();
    void rangeOfCoordinates_data();
    void rangeOfCoordinates();
    void limitedShapes();
    void imagesOfHugeSize();
    void inactivePainter();
    void objectsUnderThinClip();
    void imageWithRoundedSides();
    void thinPartsOfClip();
    void dashesOfLongLines();
    void largePens();
    void fillWithStroke_data();
    void fillWithStroke();

    // PDFDeviceGeometry
    void nothingToStroke();
    void strokeOutline_data();
    void strokeOutline();
    void dashes_data();
    void dashes();
    void dashesOfSmallScale();
    void dashesOfHugeCurve();
    void solidStrokeWithPoint();
    void minimumSubpathWidth_data();
    void minimumSubpathWidth();
    void thinAreaBesideCurves();
    void areaIsKept_data();
    void areaIsKept();
    void singlePointIsNotFilled();
    void holeTestIsLimited();
    void segmentOfEmptyPath();
};

void PainterUtilsTest::bubble_data()
{
    QTest::addColumn<int>("alignment");
    QTest::addColumn<double>("horizontalPart");
    QTest::addColumn<double>("verticalPart");

    // Position of the point in the bubble: 0 is its left (top) side, 1 the right (bottom) one
    QTest::newRow("right below") << int(Qt::AlignRight | Qt::AlignBottom) << 0.0 << 0.0;
    QTest::newRow("left above") << int(Qt::AlignLeft | Qt::AlignTop) << 1.0 << 1.0;
    QTest::newRow("centered") << int(Qt::AlignCenter) << 0.5 << 0.5;
}

void PainterUtilsTest::bubble()
{
    QFETCH(int, alignment);
    QFETCH(double, horizontalPart);
    QFETCH(double, verticalPart);

    QImage image(400, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setPen(Qt::green);
    const QPoint point(200, 100);
    const QRect rect = PDFPainterHelper::drawBubble(&painter, point, Qt::red, "Bubble", Qt::Alignment(alignment));
    QCOMPARE(painter.pen().color(), QColor(Qt::green));
    QCOMPARE(painter.brush().style(), Qt::NoBrush);
    QVERIFY(!painter.testRenderHint(QPainter::Antialiasing));

    QVERIFY(rect.width() > painter.fontMetrics().horizontalAdvance("Bubble"));
    QVERIFY(rect.height() > painter.fontMetrics().height());
    QVERIFY(std::abs(point.x() - rect.x() - horizontalPart * rect.width()) <= 1.0);
    QVERIFY(std::abs(point.y() - rect.y() - verticalPart * rect.height()) <= 1.0);
    painter.end();

    // The bubble fills the rectangle except of its corners
    QCOMPARE(image.pixelColor(rect.center().x(), rect.top() + 2), QColor(Qt::red));
    QCOMPARE(image.pixelColor(rect.center().x(), rect.bottom() - 2), QColor(Qt::red));
    QCOMPARE(image.pixelColor(rect.left() + 2, rect.center().y()), QColor(Qt::red));
    QCOMPARE(image.pixelColor(rect.right() - 2, rect.center().y()), QColor(Qt::red));
    QCOMPARE(image.pixelColor(rect.topLeft()), QColor(Qt::white));
    QCOMPARE(image.pixelColor(rect.center().x(), rect.top() - 2), QColor(Qt::white));
    QCOMPARE(image.pixelColor(rect.center().x(), rect.bottom() + 2), QColor(Qt::white));
}

void PainterUtilsTest::penAndBrushOfState()
{
    PDFPageContentProcessorState state;
    state.setLineWidth(3.0);
    state.setLineCapStyle(Qt::RoundCap);
    state.setLineJoinStyle(Qt::MiterJoin);
    state.setMitterLimit(7.0);

    // No color, and the transparent color of the space /None paint nothing
    for (const QColor& color : { QColor(), QColor(Qt::transparent) })
    {
        state.setStrokeColor(color, PDFColor());
        state.setFillColor(color, PDFColor());
        QCOMPARE(PDFPainterHelper::createPenFromState(&state, 1.0).style(), Qt::NoPen);
        QCOMPARE(PDFPainterHelper::createBrushFromState(&state, 1.0).style(), Qt::NoBrush);
    }

    state.setStrokeColor(Qt::red, PDFColor());
    state.setFillColor(Qt::blue, PDFColor());
    const QPen pen = PDFPainterHelper::createPenFromState(&state, 0.4);
    QCOMPARE(pen.style(), Qt::SolidLine);
    QCOMPARE(pen.widthF(), 3.0);
    QCOMPARE(pen.capStyle(), Qt::RoundCap);
    // 8.4.3.5: a miter over the limit is a bevel
    QCOMPARE(pen.joinStyle(), Qt::SvgMiterJoin);
    QCOMPARE(pen.miterLimit(), 7.0);
    QCOMPARE(pen.color().rgb(), QColor(Qt::red).rgb());
    QVERIFY(std::abs(pen.color().alphaF() - 0.4f) < 0.001f);
    const QBrush brush = PDFPainterHelper::createBrushFromState(&state, 0.6);
    QCOMPARE(brush.style(), Qt::SolidPattern);
    QCOMPARE(brush.color().rgb(), QColor(Qt::blue).rgb());
    QVERIFY(std::abs(brush.color().alphaF() - 0.6f) < 0.001f);

    // The lengths are in units of the width; an array of zeros is a solid line (8.4.3.6)
    state.setLineJoinStyle(Qt::RoundJoin);
    state.setLineDashPattern(PDFLineDashPattern({ 6.0, 9.0 }, 3.0));
    const QPen dashedPen = PDFPainterHelper::createPenFromState(&state, 1.0);
    QCOMPARE(dashedPen.dashPattern(), QList<qreal>({ 2.0, 3.0 }));
    QCOMPARE(dashedPen.dashOffset(), 1.0);
    QCOMPARE(dashedPen.joinStyle(), Qt::RoundJoin);
    state.setLineDashPattern(PDFLineDashPattern({ 0.0, 0.0 }, 3.0));
    QCOMPARE(PDFPainterHelper::createPenFromState(&state, 1.0).style(), Qt::SolidLine);
}

void PainterUtilsTest::unitOfWidePen_data()
{
    QTest::addColumn<double>("width");
    QTest::addColumn<double>("unit");

    // QPen has widths under 32768 = 2^15; the unit of the others is a power of two, which makes them 512 = 2^9 to 1024
    QTest::newRow("0") << 0.0 << 1.0;
    QTest::newRow("1") << 1.0 << 1.0;
    QTest::newRow("under 2^15") << 32767.99 << 1.0;
    QTest::newRow("2^15") << 32768.0 << 64.0;
    QTest::newRow("40000") << 40000.0 << 64.0;
    QTest::newRow("under 2^16") << 65535.0 << 64.0;
    QTest::newRow("2^16") << 65536.0 << 128.0;
    QTest::newRow("2^100") << std::ldexp(1.0, 100) << std::ldexp(1.0, 91);
    QTest::newRow("infinity") << std::numeric_limits<double>::infinity() << 1.0;
    QTest::newRow("not a number") << std::numeric_limits<double>::quiet_NaN() << 1.0;
}

void PainterUtilsTest::unitOfWidePen()
{
    QFETCH(double, width);
    QFETCH(double, unit);
    QCOMPARE(PDFPainterHelper::getPenUnit(width), unit);

    if (!std::isfinite(width) || !(width > 0.0))
    {
        return;
    }

    // The dashes are in units of the width, so they do not depend on the unit
    PDFPageContentProcessorState state;
    state.setStrokeColor(Qt::black, PDFColor());
    state.setLineWidth(width);
    state.setLineDashPattern(PDFLineDashPattern({ 2.0 * width, 3.0 * width }, 0.5 * width));
    const QPen pen = PDFPainterHelper::createPenFromState(&state, 1.0);
    QCOMPARE(pen.widthF() * unit, width);
    QCOMPARE(pen.dashPattern(), QList<qreal>({ 2.0, 3.0 }));
    QCOMPARE(pen.dashOffset(), 0.5);

    // The outline of a line of ten widths, in the user space: the first dash begins at 0, the last one is from 9.5 to its end
    QPainterPath line;
    line.lineTo(10.0 * width, 0.0);
    const QRectF box = PDFDeviceGeometry(QTransform::fromScale(100.0 / width, 100.0 / width)).getStrokeOutline(line, pen, unit).boundingRect();
    const QRectF expectedBox(0.0, -0.5 * width, 10.0 * width, width);
    const PDFReal tolerance = 1e-9 * width;
    QVERIFY(std::abs(box.left() - expectedBox.left()) <= tolerance && std::abs(box.right() - expectedBox.right()) <= tolerance);
    QVERIFY(std::abs(box.top() - expectedBox.top()) <= tolerance && std::abs(box.bottom() - expectedBox.bottom()) <= tolerance);
}

void PainterUtilsTest::pixelDevices_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<bool>("isPixelDevice");
    QTest::newRow("widget") << int(QInternal::Widget) << true;
    QTest::newRow("pixmap") << int(QInternal::Pixmap) << true;
    QTest::newRow("image") << int(QInternal::Image) << true;
    QTest::newRow("pixel buffer") << int(QInternal::Pbuffer) << true;
    QTest::newRow("frame buffer") << int(QInternal::FramebufferObject) << true;
    QTest::newRow("raster") << int(QInternal::CustomRaster) << true;
    QTest::newRow("paint buffer") << int(QInternal::PaintBuffer) << true;
    QTest::newRow("OpenGL") << int(QInternal::OpenGL) << true;
    QTest::newRow("printer") << int(QInternal::Printer) << false;
    QTest::newRow("picture") << int(QInternal::Picture) << false;
}

void PainterUtilsTest::pixelDevices()
{
    QFETCH(int, type);
    QFETCH(bool, isPixelDevice);
    const TestPaintDevice device(type);
    QCOMPARE(PDFPainterHelper::isPixelDevice(&device), isPixelDevice);
}

void PainterUtilsTest::rectangles_data()
{
    QTest::addColumn<QPainterPath>("path");
    QTest::addColumn<double>("tolerance");
    QTest::addColumn<QRectF>("rectangle");

    const QRectF none;
    auto addPolyline = [](const char* name, const QPolygonF& points, const QRectF& rectangle, double tolerance = 0.0) { QTest::newRow(name) << Helper::createPolyline(points) << tolerance << rectangle; };
    addPolyline("the first side is horizontal", { { 1, 2 }, { 11, 2 }, { 11, 7 }, { 1, 7 }, { 1, 2 } }, QRectF(1, 2, 10, 5));
    addPolyline("the first side is vertical", { { 11, 7 }, { 11, 2 }, { 1, 2 }, { 1, 7 }, { 11, 7 } }, QRectF(1, 2, 10, 5));
    addPolyline("four points", { { 1, 2 }, { 11, 2 }, { 11, 7 }, { 1, 7 } }, QRectF(1, 2, 10, 5));
    addPolyline("three points", { { 1, 2 }, { 11, 2 }, { 11, 7 } }, none);
    addPolyline("six points", { { 1, 2 }, { 11, 2 }, { 11, 7 }, { 1, 7 }, { 1, 2 }, { 11, 2 } }, none);
    addPolyline("the end has another x", { { 1, 2 }, { 11, 2 }, { 11, 7 }, { 1, 7 }, { 3, 2 } }, none);
    addPolyline("the end has another y", { { 1, 2 }, { 11, 2 }, { 11, 7 }, { 1, 7 }, { 1, 3 } }, none);
    // One side is slanted, the sides are the first one to the fourth one
    addPolyline("horizontal, side 1", { { 0, 1 }, { 10, 0 }, { 10, 5 }, { 0, 5 }, { 0, 1 } }, none);
    addPolyline("horizontal, side 2", { { 0, 0 }, { 10, 0 }, { 11, 5 }, { 0, 5 }, { 0, 0 } }, none);
    addPolyline("horizontal, side 3", { { 0, 0 }, { 10, 0 }, { 10, 5 }, { 0, 6 }, { 0, 0 } }, none);
    addPolyline("horizontal, side 4", { { 0, 0 }, { 10, 0 }, { 10, 5 }, { 1, 5 }, { 0, 0 } }, none);
    addPolyline("vertical, side 2", { { 0, 0 }, { 0, 10 }, { 5, 11 }, { 5, 0 }, { 0, 0 } }, none);
    addPolyline("vertical, side 3", { { 0, 0 }, { 0, 10 }, { 5, 10 }, { 6, 0 }, { 0, 0 } }, none);
    addPolyline("vertical, side 4", { { 0, 0 }, { 0, 10 }, { 5, 10 }, { 5, 1 }, { 0, 0 } }, none);
    addPolyline("inside of the tolerance", { { 0, 0 }, { 10, 0.0009 }, { 10, 5 }, { 0, 5 }, { 0, 0 } }, QRectF(0, 0, 10, 5), 0.001);
    addPolyline("over the tolerance", { { 0, 0 }, { 10, 0.0011 }, { 10, 5 }, { 0, 5 }, { 0, 0 } }, none, 0.001);

    QPainterPath curve;
    curve.moveTo(0, 0);
    curve.cubicTo(10, 0, 10, 5, 0, 5);
    curve.closeSubpath();
    QTest::newRow("curve") << curve << 0.0 << none;
    QPainterPath subpaths;
    subpaths.moveTo(0, 0);
    subpaths.lineTo(10, 0);
    subpaths.moveTo(10, 5);
    subpaths.lineTo(0, 5);
    QTest::newRow("two subpaths") << subpaths << 0.0 << none;
}

void PainterUtilsTest::rectangles()
{
    QFETCH(QPainterPath, path);
    QFETCH(double, tolerance);
    QFETCH(QRectF, rectangle);

    QRectF result;
    QCOMPARE(PDFPainterHelper::isRectangle(path, &result, tolerance), !rectangle.isNull());
    QCOMPARE(result, rectangle);
}

void PainterUtilsTest::thinClips_data()
{
    QTest::addColumn<QPainterPath>("path");
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<double>("area");

    // The visible area is the area of the clip. QPainter alone would round the thin rectangles to whole pixels.
    QTest::newRow("horizontal") << Helper::createRectangle(10, 50.25, 180, 0.5) << QTransform() << 90.0;
    QTest::newRow("vertical") << Helper::createRectangle(50.25, 10, 0.5, 180) << QTransform() << 90.0;
    QTest::newRow("vertical in two columns") << Helper::createRectangle(50.75, 10, 0.5, 180) << QTransform() << 90.0;
    // The clip goes over the edges of the image: its visible part has no end
    QTest::newRow("horizontal, over the whole width") << Helper::createRectangle(-10, 50.25, 300, 0.5) << QTransform() << 100.0;
    QTest::newRow("horizontal, in the first row") << Helper::createRectangle(-10, -0.25, 300, 0.75) << QTransform() << 100.0;
    QTest::newRow("vertical, over the whole height") << Helper::createRectangle(50.25, -10, 0.5, 300) << QTransform() << 100.0;
    QTest::newRow("vertical, in the first column") << Helper::createRectangle(-0.25, -10, 0.75, 300) << QTransform() << 100.0;
    QTest::newRow("vertical, in the last column") << Helper::createRectangle(199.5, -10, 0.75, 300) << QTransform() << 100.0;
    QTest::newRow("horizontal, turned by the matrix") << Helper::createRectangle(10, -50.75, 180, 0.5) << QTransform(0, 1, -1, 0, 0, 0) << 90.0;
    QTest::newRow("small square") << Helper::createRectangle(5.1, 6.1, 0.08, 0.08) << QTransform::fromScale(10, 10) << 0.64;
    // The triangle of the base 180 and the height 1.5
    QTest::newRow("triangle") << Helper::createPolyline({ { 10, 50 }, { 190, 50 }, { 190, 51.5 }, { 10, 50 } }) << QTransform() << 135.0;
    QTest::newRow("rectangle, which is not thin") << Helper::createRectangle(10, 50, 180, 20) << QTransform() << 3600.0;
    QTest::newRow("matrix without an inverse") << Helper::createRectangle(10, 50, 180, 20) << QTransform::fromScale(1, 0) << 0.0;
}

void PainterUtilsTest::thinClips()
{
    QFETCH(QPainterPath, path);
    QFETCH(QTransform, matrix);
    QFETCH(double, area);

    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.setTransform(matrix);
        PDFPainterClip clip(&painter, true);
        clip.intersect(path);
        painter.resetTransform();
        clip.drawPath(Helper::createRectangle(0, 0, 200, 200), Qt::NoPen, Qt::black, false, 0.0);
    }
    const double ink = Helper::getInk(image);
    // The coordinates are rounded to 1 / 64 of a pixel, and one more pixel is allowed to have the coverage 2 / 255
    QVERIFY2(std::abs(ink - area) <= 0.02 * area + 0.01, qPrintable(QString("%1, expected %2").arg(ink).arg(area)));
}

void PainterUtilsTest::thinClipsInsideOfOthers_data()
{
    QTest::addColumn<QList<QRectF>>("clips");
    QTest::addColumn<QPoint>("pixel");
    QTest::addColumn<double>("coverage");
    QTest::addColumn<double>("area");

    // The clips are intersected one after another. The coverage of a pixel is its part inside of the thin rectangle, whatever is the order of the clips. The
    // others have whole pixels. (QPainter rounds the coordinates to 1 / 64 of a pixel.)
    const QRectF outer(50, 20, 100, 160);
    QTest::newRow("row with the sides of the outer clip") << QList<QRectF>{ outer, QRectF(50, 99.5, 100, 0.5) } << QPoint(100, 99) << 0.5 << 50.0;
    QTest::newRow("row longer than the outer clip") << QList<QRectF>{ outer, QRectF(0, 99.625, 200, 0.3125) } << QPoint(50, 99) << 0.3125 << 31.25;
    QTest::newRow("row, then a narrower clip") << QList<QRectF>{ QRectF(0, 99.5, 200, 0.5), outer } << QPoint(149, 99) << 0.5 << 50.0;
    QTest::newRow("column with the sides of the outer clip") << QList<QRectF>{ outer, QRectF(99.5, 20, 0.5, 160) } << QPoint(99, 20) << 0.5 << 80.0;
    QTest::newRow("column shorter than the outer clip") << QList<QRectF>{ outer, QRectF(99.25, 40, 0.25, 60) } << QPoint(99, 60) << 0.25 << 15.0;
    QTest::newRow("column at the side of the outer clip") << QList<QRectF>{ outer, QRectF(50, 40, 0.5, 60) } << QPoint(50, 99) << 0.5 << 30.0;
    QTest::newRow("two rows") << QList<QRectF>{ outer, QRectF(50, 99.75, 100, 0.5) } << QPoint(100, 99) << 0.25 << 50.0;
    QTest::newRow("two rows of different coverages") << QList<QRectF>{ outer, QRectF(50, 99.75, 100, 0.9) } << QPoint(100, 100) << 0.65 << 90.0;
    QTest::newRow("two rows of different coverages, then a narrow clip") << QList<QRectF>{ QRectF(0, 99.75, 200, 0.9), QRectF(97, 0, 2, 200) } << QPoint(98, 99) << 0.25 << 1.8;
    QTest::newRow("two rows of different coverages, then a clip to the first one") << QList<QRectF>{ QRectF(0, 99.75, 200, 0.9), QRectF(0, 0, 200, 100) } << QPoint(98, 99) << 0.25 << 50.0;
    QTest::newRow("two rows of different coverages, then a clip to the second one") << QList<QRectF>{ QRectF(0, 99.75, 200, 0.9), QRectF(0, 100, 200, 100) } << QPoint(98, 100) << 0.65 << 130.0;
    QTest::newRow("three rows, only the middle one is visible") << QList<QRectF>{ QRectF(0, 100, 200, 1), QRectF(0, 99.75, 200, 1.5) } << QPoint(100, 100) << 1.0 << 200.0;
    QTest::newRow("two rows, only the second one is visible") << QList<QRectF>{ QRectF(0, 100, 200, 1), QRectF(0, 99.75, 200, 0.75) } << QPoint(100, 100) << 0.5 << 100.0;
    QTest::newRow("two columns of different coverages") << QList<QRectF>{ outer, QRectF(99.75, 20, 0.9, 160) } << QPoint(100, 100) << 0.65 << 144.0;
    QTest::newRow("small square") << QList<QRectF>{ outer, QRectF(100.25, 100.5, 0.5, 0.5) } << QPoint(100, 100) << 0.25 << 0.25;
    QTest::newRow("two thin clips") << QList<QRectF>{ QRectF(50, 99.5, 100, 0.5), QRectF(99.5, 20, 0.5, 160) } << QPoint(99, 99) << 0.25 << 0.25;
    QTest::newRow("row three times") << QList<QRectF>{ QRectF(50, 99.5, 100, 0.5), QRectF(50, 99.5, 100, 0.5), QRectF(50, 99.5, 100, 0.5) } << QPoint(100, 99) << 0.5 << 50.0;
    QTest::newRow("row lost by the rounding of the outer clip") << QList<QRectF>{ QRectF(50, 20, 100, 80.375), QRectF(50, 100.125, 100, 0.75) } << QPoint(100, 100) << 0.25 << 25.0;
    QTest::newRow("row of two clips, which are not thin") << QList<QRectF>{ QRectF(50, 20, 100, 80.375), QRectF(50, 100.125, 100, 60) } << QPoint(100, 100) << 0.25 << 25.0;
    QTest::newRow("clips in different parts of a pixel") << QList<QRectF>{ QRectF(50, 100.1, 100, 0.3), QRectF(50, 100.4, 100, 60) } << QPoint(100, 100) << 0.0 << 0.0;
    QTest::newRow("clips in different parts of a pixel, then the first one") << QList<QRectF>{ QRectF(50, 100.1, 100, 0.3), QRectF(50, 100.6, 100, 0.3), QRectF(50, 100.1, 100, 0.3) } << QPoint(100, 100) << 0.0 << 0.0;
    // A clip from one pixel is left to QPainter: whole pixels
    QTest::newRow("clip of 1.3 pixels") << QList<QRectF>{ QRectF(50, 100.3, 100, 1.3) } << QPoint(100, 100) << 1.0 << 200.0;
    QTest::newRow("beside the outer clip") << QList<QRectF>{ outer, QRectF(20.5, 20, 0.5, 160) } << QPoint(50, 20) << 0.0 << 0.0;
    QTest::newRow("beside the device") << QList<QRectF>{ QRectF(300, 50, 1, 100) } << QPoint(0, 0) << 0.0 << 0.0;
}

void PainterUtilsTest::thinClipsInsideOfOthers()
{
    QFETCH(QList<QRectF>, clips);
    QFETCH(QPoint, pixel);
    QFETCH(double, coverage);
    QFETCH(double, area);

    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        PDFPainterClip painterClip(&painter, true);
        painter.save();
        painterClip.save();
        for (const QRectF& clip : clips)
        {
            painterClip.intersect(Helper::createRectangle(clip.x(), clip.y(), clip.width(), clip.height()));
        }
        painterClip.drawPath(Helper::createRectangle(0, 0, 200, 200), Qt::NoPen, Qt::black, false, 0.0);
        painter.restore();
        painterClip.restore();
        // The clip ends with its state
        painterClip.drawPath(Helper::createRectangle(0, 199, 1, 1), Qt::NoPen, Qt::black, false, 0.0);
    }
    QCOMPARE(qGray(image.pixel(0, 199)), 0);
    const double value = 1.0 - qGray(image.pixel(pixel)) / 255.0;
    QVERIFY2(std::abs(value - coverage) <= 3.0 / 255.0, qPrintable(QString("%1, expected %2").arg(value).arg(coverage)));
    const double ink = Helper::getInk(image) - 1.0;
    QVERIFY2(std::abs(ink - area) <= 0.02 * area + 0.01, qPrintable(QString("%1, expected %2").arg(ink).arg(area)));
}

void PainterUtilsTest::thinClipOfManyObjects()
{
    // Nothing is painted beside a thin clip, also by many objects (200 times a coverage of 1 / 255 would be more than a half)
    for (const QRectF& clip : { QRectF(100, 50, 1, 100), QRectF(50, 100, 100, 1), QRectF(50, 99.75, 100, 0.9), QRectF(300, 50, 1, 100), QRectF(50, -20, 100, 0.5) })
    {
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        {
            QPainter painter(&image);
            PDFPainterClip painterClip(&painter, true);
            painterClip.intersect(Helper::createRectangle(clip.x(), clip.y(), clip.width(), clip.height()));
            for (int i = 0; i < 200; ++i)
            {
                painterClip.drawPath(Helper::createRectangle(0, 0, 200, 200), Qt::NoPen, Qt::black, false, 0.0);
                painterClip.drawPicture([&painter]() { painter.fillRect(QRect(0, 0, 200, 200), Qt::black); });
            }
        }
        const QRect pixels = clip.toAlignedRect();
        for (int y = 0; y < 200; ++y)
        {
            for (int x = 0; x < 200; ++x)
            {
                if (!pixels.contains(x, y))
                {
                    QCOMPARE(image.pixel(x, y), qRgb(255, 255, 255));
                }
            }
        }
    }
}

void PainterUtilsTest::thinClipOnDeviceWithOffset()
{
    // A part of an image, as a child widget is a part of the buffer of its window: QPainter paints with an offset
    class PartDevice : public QPaintDevice
    {
    public:
        explicit PartDevice(QImage* image, const QRect& rect) : m_image(image), m_rect(rect) { }
        virtual QPaintEngine* paintEngine() const override { return m_image->paintEngine(); }

    protected:
        virtual int metric(PaintDeviceMetric metric) const override
        {
            switch (metric)
            {
                case PdmWidth: return m_rect.width();
                case PdmHeight: return m_rect.height();
                case PdmDevicePixelRatio: return 1;
                case PdmDevicePixelRatioScaled: return int(devicePixelRatioFScale());
                default: return m_image->logicalDpiX();
            }
        }
        virtual QPaintDevice* redirected(QPoint* offset) const override
        {
            *offset = -m_rect.topLeft();
            return m_image;
        }

    private:
        QImage* m_image;
        QRect m_rect;
    };

    for (const int offset : { 0, 40, 120 })
    {
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        PartDevice device(&image, QRect(offset, offset, 80, 60));
        {
            QPainter painter(&device);
            QVERIFY(PDFPainterHelper::getVisibleDeviceArea(&painter).contains(QRectF(offset, offset, 80, 60)));
            PDFPainterClip clip(&painter, true);
            clip.intersect(Helper::createRectangle(10, 50, 60, 0.5));
            clip.drawPath(Helper::createRectangle(0, 0, 80, 60), Qt::NoPen, Qt::black, false, 0.0);
        }
        const double value = 1.0 - qGray(image.pixel(offset + 40, offset + 50)) / 255.0;
        QVERIFY2(std::abs(value - 0.5) <= 2.0 / 255.0, qPrintable(QString::number(value)));
        const double ink = Helper::getInk(image);
        QVERIFY2(std::abs(ink - 30.0) <= 0.3, qPrintable(QString::number(ink)));
    }
}

void PainterUtilsTest::rangeOfCoordinates_data()
{
    using Range = PDFDeviceGeometry::Range;
    QTest::addColumn<QPainterPath>("path");
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<int>("range");

    const QPainterPath square = Helper::createRectangle(0, 0, 1, 1);
    QTest::newRow("empty path") << QPainterPath() << QTransform() << int(Range::Drawable);
    QTest::newRow("ordinary") << square << QTransform::fromScale(100, 100) << int(Range::Drawable);
    QTest::newRow("largest") << square << QTransform::fromScale(1.0e9, 1) << int(Range::Drawable);
    QTest::newRow("larger, x") << square << QTransform::fromScale(1.1e9, 1) << int(Range::Large);
    QTest::newRow("larger, -y") << square << QTransform::fromScale(1, -1.1e9) << int(Range::Large);
    QTest::newRow("large, finite") << square << QTransform::fromScale(1e300, 1e300) << int(Range::Large);
    QTest::newRow("overflow") << Helper::createRectangle(0, 0, 1e10, 1) << QTransform::fromScale(1e300, 1) << int(Range::Invalid);
    QTest::newRow("infinite matrix") << square << QTransform(Helper::INF, 0, 0, 1, 0, 0) << int(Range::Invalid);
    QTest::newRow("not a number") << square << QTransform(1, 0, 0, 1, std::numeric_limits<double>::quiet_NaN(), 0) << int(Range::Invalid);
    // Only the third point is infinity - infinity
    QTest::newRow("one point is not a number") << QTransform(1e300, 0, -1e300, 1, 0, 0).map(Helper::createPolyline({ { 1, 1 }, { 5, 5 }, { 1e10, 1e10 }, { 2, 2 } })) << QTransform() << int(Range::Invalid);
}

void PainterUtilsTest::rangeOfCoordinates()
{
    using Range = PDFDeviceGeometry::Range;
    QFETCH(QPainterPath, path);
    QFETCH(QTransform, matrix);
    QFETCH(int, range);

    QCOMPARE(int(PDFDeviceGeometry::getRange(path, matrix)), range);
    const QPainterPath drawablePath = PDFDeviceGeometry::getDrawablePath(path, matrix);
    if (range == int(Range::Drawable))
    {
        QCOMPARE(drawablePath, path);
    }
    else
    {
        QCOMPARE(drawablePath.isEmpty(), range == int(Range::Invalid));
        QCOMPARE(int(PDFDeviceGeometry::getRange(drawablePath, matrix)), int(Range::Drawable));
    }
    const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(matrix).getStroke(path, QPen(Qt::black, 0.0));
    QCOMPARE(int(PDFDeviceGeometry::getRange(stroke.path, stroke.matrix)), int(Range::Drawable));
}

void PainterUtilsTest::limitedShapes()
{
    auto draw = [](const QPainterPath& path, const QPen& pen, const QBrush& brush, const QTransform& matrix)
    {
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setTransform(matrix);
        PDFPainterHelper::drawPath(&painter, path, pen, brush, false, 0.0);
        painter.end();
        return Helper::getInk(image);
    };
    auto compare = [](double value, double expected) { return std::abs(value - expected) <= 0.01 * expected; };

    // A triangle and a square with a hole (both rules), whose sides are in the picture and whose corners are 10^12 away
    const QPainterPath triangle = Helper::createPolyline({ { 100, 100 }, { 1e12, 100 }, { 100, 1e12 }, { 100, 100 } });
    QVERIFY(compare(draw(triangle, Qt::NoPen, Qt::black, QTransform()), 100.0 * 100.0));
    QPainterPath frame = Helper::createRectangle(-1e12, -1e12, 2e12, 2e12);
    frame.addPath(Helper::createRectangle(50, 50, 100, 100));
    frame.setFillRule(Qt::OddEvenFill);
    QVERIFY(compare(draw(frame, Qt::NoPen, Qt::black, QTransform()), 40000.0 - 10000.0));
    QVERIFY(compare(draw(triangle, Qt::NoPen, Qt::black, QTransform::fromScale(1e-3, 1e-3) * QTransform::fromScale(1e3, 1e3)), 100.0 * 100.0));

    // The lines: from the left to the right, around the square, closed with one corner outside, and a corner of a closed line, where it begins
    QPen pen(Qt::black, 10.0, Qt::SolidLine, Qt::FlatCap, Qt::SvgMiterJoin);
    QVERIFY(compare(draw(Helper::createPolyline({ { -1e12, 100 }, { 1e12, 100 } }), pen, Qt::NoBrush, QTransform()), 2000.0));
    QVERIFY(compare(draw(Helper::createPolyline({ { 100, 50 }, { 100, 1e12 } }), pen, Qt::NoBrush, QTransform()), 1500.0));
    // Two arms of the length 100 and the width 10 from the outer corner (95, 95)
    QPainterPath corner;
    corner.moveTo(100, 100);
    corner.lineTo(1e12, 100);
    corner.lineTo(1e12, 1e12);
    corner.lineTo(100, 1e12);
    corner.closeSubpath();
    QVERIFY(compare(draw(corner, pen, Qt::NoBrush, QTransform()), 105.0 * 10.0 * 2.0 - 100.0));

    // The line beside the picture, a pen larger than all coordinates, and a miter limit of 10^12
    QCOMPARE(draw(Helper::createPolyline({ { -1e12, 300 }, { 1e12, 300 } }), pen, Qt::NoBrush, QTransform()), 0.0);
    QCOMPARE(draw(Helper::createPolyline({ { 0, 100 }, { 200, 100 } }), pen, Qt::NoBrush, QTransform(1e300, 0, 0, 1, 0, 0)), 0.0);
    pen.setMiterLimit(1e12);
    QVERIFY(compare(draw(Helper::createPolyline({ { 50, 150 }, { 50, 50 }, { 150, 50 } }), pen, Qt::NoBrush, QTransform()), 105.0 * 10.0 * 2.0 - 100.0));

    // The miter of a very sharp corner (the angle is 10^-11) and of the largest limit would end 10^12 away
    pen.setMiterLimit(1e300);
    const QPainterPath sharpOutline = PDFDeviceGeometry(QTransform()).getStrokeOutline(Helper::createPolyline({ { 0, 100 }, { 100, 100 }, { 0, 100 + 1e-9 } }), pen);
    QVERIFY(!sharpOutline.isEmpty());
    QCOMPARE(int(PDFDeviceGeometry::getRange(sharpOutline, QTransform())), int(PDFDeviceGeometry::Range::Drawable));

    // The operations with an invalid path: it has no area (the implementation of Qt does not end)
    const QPainterPath invalidPath = QTransform(1e300, 0, 0, 1, 0, 0).map(Helper::createRectangle(0, 0, 1e10, 10));
    const QPainterPath square = Helper::createRectangle(0, 0, 10, 10);
    QVERIFY(PDFPathBoolean::intersect(square, invalidPath).isEmpty());
    QCOMPARE(PDFPathBoolean::subtract(square, invalidPath), square);
    QVERIFY(PDFPathBoolean::subtract(invalidPath, square).isEmpty());
    QCOMPARE(PDFPathBoolean::unite(square, invalidPath), square);
    QCOMPARE(PDFPathBoolean::unite(invalidPath, square), square);
    QVERIFY(PDFPathBoolean::uniteSubpaths(invalidPath).isEmpty());
}

void PainterUtilsTest::imagesOfHugeSize()
{
    // 4 x 4 samples, the matrix makes a sample 10^10 pixels. The part, which is left, are the samples in the area and those beside them.
    QImage image(4, 4, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            image.setPixel(x, y, qRgb(50 * x, 50 * y, 0));
        }
    }
    const QRectF area(0, 0, 200, 200);

    QImage ordinaryImage = image;
    QTransform ordinaryMatrix = QTransform::fromScale(100, 100);
    QVERIFY(PDFPainterHelper::prepareImage(&ordinaryImage, &ordinaryMatrix, QTransform(), area));
    QCOMPARE(ordinaryImage, image);
    QCOMPARE(ordinaryMatrix, QTransform::fromScale(100, 100));

    // The samples alone are too large. Then the unit square from -0.4 to 1.2 of 10^9: the point 0 is in the quarter of the width, at the edge of the samples 0 and 1, and in the quarter of the
    // height from below, at the edge of the last two rows
    QImage largeImage = image;
    QTransform largeMatrix(4e9, 0, 0, 4e9, -1e9, -1e9);
    QVERIFY(!PDFPainterHelper::prepareImage(&largeImage, &largeMatrix, QTransform(), area));
    largeMatrix = QTransform(1.6e9, 0, 0, 1.6e9, -0.4e9, -0.4e9);
    largeImage = image;
    QVERIFY(PDFPainterHelper::prepareImage(&largeImage, &largeMatrix, QTransform(), area));
    QCOMPARE(largeImage, image.copy(QRect(0, 1, 3, 3)));
    const QRectF box = largeMatrix.mapRect(QRectF(0, 0, 1, 1));
    QVERIFY(std::abs(box.left() + 0.4e9) < 1.0 && std::abs(box.right() - 0.8e9) < 1.0);
    QVERIFY(std::abs(box.top() + 0.4e9) < 1.0 && std::abs(box.bottom() - 0.8e9) < 1.0);

    // Beside the area, an overflow, no image
    QTransform outerMatrix(4e9, 0, 0, 4e9, 1e9, 0);
    QVERIFY(!PDFPainterHelper::prepareImage(&largeImage, &outerMatrix, QTransform(), area));
    QTransform invalidMatrix(1e300, 0, 0, 1, 0, 0);
    QVERIFY(!PDFPainterHelper::prepareImage(&largeImage, &invalidMatrix, QTransform::fromScale(1e10, 1), area));
    QImage noImage;
    QVERIFY(!PDFPainterHelper::prepareImage(&noImage, &ordinaryMatrix, QTransform(), area));
}

void PainterUtilsTest::inactivePainter()
{
    // A picture, which could not be allocated
    QImage noImage;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("QPainter::begin.*"));
    QPainter painter(&noImage);
    QVERIFY(!painter.isActive());
    PDFPainterHelper::intersectClip(&painter, Helper::createRectangle(0, 0, 10, 10), true);
    PDFPainterClip clip(&painter, true);
    clip.intersect(Helper::createRectangle(0, 0, 10, 0.5));
    QVERIFY(!clip.isThin());
}

void PainterUtilsTest::objectsUnderThinClip()
{
    // A clip of the height 0.5 or 0.3. An object, whose edge is the edge of the clip, has the coverage of the clip: its edge is not smoothed twice.
    auto draw = [](const QRectF& clip, const std::function<void(QPainter&, PDFPainterClip&)>& paint)
    {
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        PDFPainterClip painterClip(&painter, true);
        painterClip.intersect(Helper::createRectangle(clip.x(), clip.y(), clip.width(), clip.height()));
        paint(painter, painterClip);
        painter.end();
        return Helper::getInk(image);
    };
    auto isNear = [](double value, double expected) { return std::abs(value - expected) <= 0.02 * expected; };

    const QRectF row(50, 100, 100, 0.5);
    QVERIFY(isNear(draw(row, [&](QPainter&, PDFPainterClip& clip) { clip.drawPath(Helper::createRectangle(50, 100, 100, 0.5), Qt::NoPen, Qt::black, false, 0.0); }), 50.0));
    // The upper half of the clip, and the whole clip by a glyph
    QVERIFY(isNear(draw(row, [&](QPainter&, PDFPainterClip& clip) { clip.drawPath(Helper::createRectangle(50, 90, 100, 10.25), Qt::NoPen, Qt::black, false, 0.0); }), 25.0));
    QVERIFY(isNear(draw(row, [&](QPainter&, PDFPainterClip& clip) { clip.drawPath(Helper::createRectangle(0, 0, 200, 200), Qt::NoPen, Qt::black, true, 0.0); }), 50.0));
    // A stroke of the width 4 from 60 to 90, and in pens of the unit 2
    const QPainterPath line = Helper::createPolyline({ { 60, 100 }, { 90, 100 } });
    QVERIFY(isNear(draw(row, [&](QPainter&, PDFPainterClip& clip) { clip.drawPath(line, QPen(Qt::black, 4.0, Qt::SolidLine, Qt::FlatCap), Qt::NoBrush, false, 0.0); }), 15.0));
    QVERIFY(isNear(draw(row, [&](QPainter&, PDFPainterClip& clip) { clip.drawPath(line, QPen(Qt::black, 2.0, Qt::SolidLine, Qt::FlatCap), Qt::NoBrush, false, 0.0, 2.0); }), 15.0));
    // The opacity of the painter is of the object, the state of the painter stays
    QVERIFY(isNear(draw(row, [&](QPainter& painter, PDFPainterClip& clip)
    {
        painter.setOpacity(0.5);
        painter.translate(10, 0);
        clip.drawPath(Helper::createRectangle(0, 0, 200, 200), Qt::NoPen, Qt::black, false, 0.0);
        QCOMPARE(painter.worldTransform(), QTransform::fromTranslate(10, 0));
        QCOMPARE(painter.opacity(), 0.5);
    }), 25.0));

    // A picture: whole pixels of the rounded clip (the row from 100.2 to 100.8 is rounded to one pixel), or the coverage of the lost row
    auto drawPicture = [](QPainter& painter, PDFPainterClip& clip) { clip.drawPicture([&painter]() { painter.fillRect(QRect(0, 0, 200, 200), Qt::black); }); };
    QVERIFY(isNear(draw(QRectF(50, 100.2, 100, 0.6), drawPicture), 100.0));
    QVERIFY(isNear(draw(QRectF(50, 100.2, 100, 0.25), drawPicture), 25.0));
    QVERIFY(isNear(draw(QRectF(50, 99.75, 100, 0.5), drawPicture), 100.0 * 0.5));
    QVERIFY(isNear(draw(QRectF(100.25, 50, 0.2, 100), drawPicture), 20.0));
    QVERIFY(std::abs(draw(QRectF(100.1, 100.1, 0.3, 0.3), drawPicture) - 0.09) <= 0.01);
    QVERIFY(isNear(draw(QRectF(50, 100, 100, 1), drawPicture), 100.0));
}

void PainterUtilsTest::imageWithRoundedSides()
{
    // An image of four samples (black, white, black, white) from 10.3 to 51.3, in two rows of samples from 20.4 to 30.4, or turned by 90 degrees. Its sides are
    // rounded to 10 and 51, 20 and 30. The first sample ends at 10.3 + 41 / 4 = 20.55, so the pixel from 20 to 21 with the center 20.5 is black; it would be
    // white, if the whole image were moved to the rounded sides (20.25).
    QImage samples(4, 2, QImage::Format_RGB32);
    for (int x = 0; x < 4; ++x)
    {
        samples.setPixel(x, 0, x % 2 == 0 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
        samples.setPixel(x, 1, x % 2 == 0 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
    }
    for (const bool isTurned : { false, true })
    {
        QImage image(60, 60, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::red);
        {
            QPainter painter(&image);
            const PDFPainterClip clip(&painter, true);
            painter.setTransform(isTurned ? QTransform(0.0, 41.0, 10.0, 0.0, 20.4, 10.3) : QTransform(41.0, 0.0, 0.0, 10.0, 10.3, 20.4));
            clip.drawImage(samples);
        }
        auto getPixel = [&image, isTurned](int along, int across) { return isTurned ? image.pixel(across, along) : image.pixel(along, across); };
        for (const int across : { 20, 25, 29 })
        {
            QCOMPARE(getPixel(9, across), qRgb(255, 0, 0));
            QCOMPARE(getPixel(10, across), qRgb(0, 0, 0));
            QCOMPARE(getPixel(11, across), qRgb(0, 0, 0));
            QCOMPARE(getPixel(22, across), qRgb(255, 255, 255));
            QCOMPARE(getPixel(50, across), qRgb(255, 255, 255));
            QCOMPARE(getPixel(51, across), qRgb(255, 0, 0));
        }
        QCOMPARE(getPixel(20, 25), qRgb(0, 0, 0));
        QCOMPARE(getPixel(12, 19), qRgb(255, 0, 0));
        QCOMPARE(getPixel(12, 30), qRgb(255, 0, 0));
    }

    // An image, which is not there
    QImage image(60, 60, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        PDFPainterClip(&painter, true).drawImage(QImage());
    }
    QCOMPARE(Helper::getInk(image), 0.0);
}

void PainterUtilsTest::thinPartsOfClip()
{
    // A clip of more rectangles, whose thin part is alone after the next clip
    auto draw = [](const QPainterPath& firstClip, bool isClippedBefore)
    {
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        if (isClippedBefore)
        {
            painter.setClipRect(QRect(0, 0, 100, 200));
        }
        PDFPainterClip clip(&painter, true);
        clip.intersect(firstClip);
        clip.intersect(Helper::createRectangle(50, 90, 100, 20));
        clip.drawPath(Helper::createRectangle(0, 0, 200, 200), Qt::NoPen, Qt::black, false, 0.0);
        painter.end();
        return Helper::getInk(image);
    };
    QPainterPath rows = Helper::createRectangle(0, 99.5, 200, 0.5);
    rows.addPath(Helper::createRectangle(0, 49.5, 200, 0.5));
    QVERIFY(std::abs(draw(rows, false) - 50.0) <= 1.0);
    // The clip of the painter itself is never lost
    QVERIFY(std::abs(draw(rows, true) - 25.0) <= 0.5);
    QVERIFY(std::abs(draw(Helper::createRectangle(0, 99.5, 200, 0.5), true) - 25.0) <= 0.5);
    // A row under a clip of another shape
    const QPainterPath triangle = Helper::createPolyline({ { 0, 0 }, { 200, 0 }, { 100, 400 }, { 0, 0 } });
    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        PDFPainterClip clip(&painter, true);
        clip.intersect(triangle);
        clip.intersect(Helper::createRectangle(0, 99.5, 200, 0.5));
        clip.drawPath(Helper::createRectangle(0, 0, 200, 200), Qt::NoPen, Qt::black, false, 0.0);
    }
    // The triangle has the width 200 * (1 - y / 400) at y
    QVERIFY(std::abs(Helper::getInk(image) - 0.5 * 200.0 * (1.0 - 99.75 / 400.0)) <= 1.5);
}

void PainterUtilsTest::dashesOfLongLines()
{
    // 8.4.3.6: the dashes 10, the gaps 10 of a line from -10^6 - 4 to 10^6. The page has the phase of the length before it: the dashes begin at the
    // multiples of 20 minus 4.
    QPen pen(Qt::black, 4.0, Qt::CustomDashLine, Qt::FlatCap);
    pen.setDashPattern({ 2.5, 2.5 });
    auto getDashes = [&pen](const QPainterPath& path, const QTransform& matrix)
    {
        std::vector<double> starts;
        const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(matrix).getStroke(path, pen);
        for (int i = 0; i + 1 < stroke.path.elementCount(); ++i)
        {
            const QPointF start = stroke.matrix.map(QPointF(stroke.path.elementAt(i).x, stroke.path.elementAt(i).y));
            if (stroke.path.elementAt(i).isMoveTo() && start.x() >= 0.0 && start.x() < 200.0 && std::abs(start.y()) < 1.0)
            {
                starts.push_back(start.x());
            }
        }
        return starts;
    };
    auto check = [](const std::vector<double>& starts, double first, double tolerance)
    {
        if (starts.size() != 10)
        {
            return false;
        }
        for (size_t i = 0; i < starts.size(); ++i)
        {
            if (std::abs(starts[i] - (first + 20.0 * double(i))) > tolerance)
            {
                return false;
            }
        }
        return true;
    };
    QVERIFY(check(getDashes(Helper::createPolyline({ { -1000004, 0 }, { 1000000, 0 } }), QTransform()), 16.0, 1e-3));
    QVERIFY(check(getDashes(Helper::createPolyline({ { -1e10 - 4, 0 }, { 1e10, 0 } }), QTransform()), 16.0, 1e-3));

    // A curve before the line: its length is the integral of its speed (the rule of Simpson)
    const std::array<QPointF, 4> curve = { QPointF(-1e6, 1e6), QPointF(-1.6e6, 1e6), QPointF(-1.5e6, 0), QPointF(-1e6, 0) };
    auto getSpeed = [&curve](double t)
    {
        const QPointF derivative = (curve[1] - curve[0]) * (3.0 * (1.0 - t) * (1.0 - t)) + (curve[2] - curve[1]) * (6.0 * (1.0 - t) * t) + (curve[3] - curve[2]) * (3.0 * t * t);
        return std::hypot(derivative.x(), derivative.y());
    };
    constexpr int STEPS = 10000;
    double length = getSpeed(0.0) + getSpeed(1.0);
    for (int i = 1; i < STEPS; ++i)
    {
        length += getSpeed(double(i) / STEPS) * (i % 2 == 1 ? 4.0 : 2.0);
    }
    length /= 3.0 * STEPS;
    QPainterPath path(curve[0]);
    path.cubicTo(curve[1], curve[2], curve[3]);
    path.lineTo(1e6, 0);
    const double phase = std::fmod(length + 1e6, 20.0);
    QVERIFY(check(getDashes(path, QTransform()), 20.0 - phase, 0.1));

    // Too many dashes near of the device are a solid line
    const PDFDeviceGeometry::Stroke solidStroke = PDFDeviceGeometry(QTransform::fromScale(1e-3, 1e-3)).getStroke(Helper::createPolyline({ { -1e9, 0 }, { 1e9, 0 } }), pen);
    QCOMPARE(solidStroke.path.elementCount(), 2);
}

void PainterUtilsTest::largePens()
{
    // A pen larger than all coordinates (10^9 pixels): its line covers the area under y = 100, or the whole picture, or it is far away
    const QTransform matrix;
    for (const auto& [center, area] : { std::pair(100.0 - 1e9, 200.0 * 100.0), std::pair(100.0, 200.0 * 200.0), std::pair(-1.1e9, 0.0) })
    {
        QPen pen(Qt::black, 1000.0, Qt::SolidLine, Qt::FlatCap);
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        PDFPainterHelper::drawPath(&painter, Helper::createPolyline({ { -1e6, center }, { 1e6, center } }), pen, Qt::NoBrush, false, 0.0, 2e6);
        painter.end();
        QVERIFY2(std::abs(Helper::getInk(image) - area) <= 1e-3 * area + 1e-6, qPrintable(QString::number(Helper::getInk(image))));
    }
}

void PainterUtilsTest::fillWithStroke_data()
{
    QTest::addColumn<QPainterPath>("path");
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QPen>("pen");
    QTest::addColumn<double>("area");
    QTest::addColumn<double>("tolerance");

    // The fill and the stroke in one color: the rectangle 100 x 60 and the outer half of its stroke
    const QPainterPath rectangle = Helper::createRectangle(50, 50, 100, 60);
    QPen pen(Qt::black, 4.0, Qt::SolidLine, Qt::FlatCap, Qt::SvgMiterJoin);
    QTest::newRow("solid") << rectangle << QTransform() << pen << 104.0 * 64.0 << 3.0;
    // 16 dashes of the length 12, each of them begins in a multiple of 20 (as the corners do) and has the half of the width outside
    pen.setDashPattern({ 3, 2 });
    QTest::newRow("dashed") << rectangle << QTransform() << pen << 6000.0 + 16 * 12 * 2.0 << 3.0;
    // The line of the width 0 is one pixel in both directions, although the scales are different
    QTest::newRow("width 0, two scales") << Helper::createRectangle(500, 5, 1000, 6) << QTransform::fromScale(0.1, 10) << QPen(Qt::black, 0.0) << 101.0 * 61.0 << 4.0;
    // The filled area is thin, only the stroke of the width 4 is seen
    QTest::newRow("stroke of a thin area") << Helper::createRectangle(50, 100, 100, 0.02) << QTransform() << QPen(Qt::black, 4.0, Qt::SolidLine, Qt::FlatCap, Qt::SvgMiterJoin) << 104.0 * 4.02 << 3.0;
    QTest::newRow("pen of zero size") << rectangle << QTransform::fromScale(0, 0) << QPen(Qt::black, 4.0) << 0.0 << 0.0;
}

void PainterUtilsTest::fillWithStroke()
{
    QFETCH(QPainterPath, path);
    QFETCH(QTransform, matrix);
    QFETCH(QPen, pen);
    QFETCH(double, area);
    QFETCH(double, tolerance);

    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setTransform(matrix);
        PDFPainterHelper::drawPath(&painter, path, pen, Qt::black, false, 0.0);
        QCOMPARE(painter.transform(), matrix);
    }
    const double ink = Helper::getInk(image);
    QVERIFY2(std::abs(ink - area) <= tolerance, qPrintable(QString("%1, expected %2").arg(ink).arg(area)));
}

void PainterUtilsTest::nothingToStroke()
{
    const QPainterPath line = Helper::createPolyline({ { 0, 0 }, { 100, 0 } });
    const QPen pen(Qt::black, 2.0);

    const PDFDeviceGeometry geometry{ QTransform() };
    QCOMPARE(geometry.getStroke(line, Qt::NoPen).pen.style(), Qt::NoPen);
    QVERIFY(geometry.getStroke(line, Qt::NoPen).path.isEmpty());
    QVERIFY(geometry.getStrokeOutline(line, Qt::NoPen).isEmpty());
    QVERIFY(geometry.getStroke(QPainterPath(), pen).path.isEmpty());
    QVERIFY(geometry.getStrokeOutline(QPainterPath(), pen).isEmpty());

    // The pen has no size in the device, an infinite one, or a different one at each place
    for (const QTransform& matrix : { QTransform::fromScale(0, 0), QTransform::fromScale(Helper::INF, 1), QTransform(1, 0, 0.01, 0, 1, 0, 0, 0, 1) })
    {
        const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(matrix).getStroke(line, pen);
        QCOMPARE(stroke.pen.style(), Qt::NoPen);
        QVERIFY(stroke.path.isEmpty());
    }

    // The outline is in the user space, which cannot be computed from the device
    QVERIFY(PDFDeviceGeometry(QTransform::fromScale(1, 0)).getStrokeOutline(line, pen).isEmpty());
}

void PainterUtilsTest::strokeOutline_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QPolygonF>("line");
    QTest::addColumn<double>("width");
    QTest::addColumn<bool>("isWidened");
    QTest::addColumn<double>("area");

    // Area in the device: the length of the line times the width of the pen across it; the pen has butt caps. A width under 0.1 is 0.1, and the
    // width 0 is 1.
    const QPolygonF horizontal({ QPointF(0, 0), QPointF(1000, 0) });
    const QPolygonF vertical({ QPointF(0, 0), QPointF(0, 10) });
    const QTransform flat = QTransform::fromScale(0.01, 5);
    QTest::newRow("one scale") << QTransform::fromScale(2, 2) << vertical << 3.0 << true << 20.0 * 6.0;
    QTest::newRow("two scales, along the shorter axis") << flat << horizontal << 2.0 << true << 10.0 * 10.0;
    QTest::newRow("two scales, along the longer axis") << flat << vertical << 2.0 << true << 50.0 * 0.1;
    QTest::newRow("two scales, not widened") << flat << vertical << 2.0 << false << 50.0 * 0.02;
    QTest::newRow("width 0") << flat << vertical << 0.0 << true << 50.0 * 1.0;
}

void PainterUtilsTest::strokeOutline()
{
    QFETCH(QTransform, matrix);
    QFETCH(QPolygonF, line);
    QFETCH(double, width);
    QFETCH(bool, isWidened);
    QFETCH(double, area);

    const QPen pen(Qt::black, width, Qt::SolidLine, Qt::FlatCap);
    const QPainterPath outline = PDFDeviceGeometry(matrix, 1.0, isWidened).getStrokeOutline(Helper::createPolyline(line), pen);
    QCOMPARE(outline.fillRule(), Qt::WindingFill);
    const double outlineArea = Helper::getArea(outline) * matrix.determinant();
    QVERIFY2(std::abs(outlineArea - area) < 1e-3 * area, qPrintable(QString("%1, expected %2").arg(outlineArea).arg(area)));
}

void PainterUtilsTest::dashes_data()
{
    QTest::addColumn<QPolygonF>("line");
    QTest::addColumn<QList<qreal>>("pattern");
    QTest::addColumn<double>("offset");
    QTest::addColumn<QList<double>>("expected");

    // The dashes (begin, end) as distances along a line of the length 100, by hand from 8.4.3.6; the caps are butt and the width is 1. The square has the
    // side 25.
    const QPolygonF open({ QPointF(0, 0), QPointF(100, 0) });
    const QPolygonF closed({ { 0, 0 }, { 25, 0 }, { 25, 25 }, { 0, 25 }, { 0, 0 } });
    QTest::newRow("negative offset") << open << QList<qreal>{ 30, 20 } << -10.0 << QList<double>{ 10, 40, 60, 90 };
    QTest::newRow("gap of zero length at the beginning") << open << QList<qreal>{ 10, 0, 10, 20 } << 10.0 << QList<double>{ 0, 10, 30, 40, 40, 50, 70, 80, 80, 90 };
    QTest::newRow("dashes of zero length") << open << QList<qreal>{ 0, 30 } << 0.0 << QList<double>{ };
    QTest::newRow("every second dash of zero length") << open << QList<qreal>{ 0, 20, 30, 10 } << 0.0 << QList<double>{ 20, 50, 80, 100 };
    // A pattern without a length is a solid line, an infinite offset is none
    QTest::newRow("zeros") << open << QList<qreal>{ 0, 0 } << 0.0 << QList<double>{ 0, 100 };
    QTest::newRow("infinite dash") << open << QList<qreal>{ Helper::INF, 1 } << 5.0 << QList<double>{ 0, 100 };
    QTest::newRow("infinite gap") << open << QList<qreal>{ 7, Helper::INF } << 5.0 << QList<double>{ 0, 2 };
    QTest::newRow("infinite offset") << open << QList<qreal>{ 30, 20 } << Helper::INF << QList<double>{ 0, 30, 50, 80 };

    QTest::newRow("closed, begins in a gap") << closed << QList<qreal>{ 30, 20 } << 40.0 << QList<double>{ 10, 40, 60, 90 };
    QTest::newRow("closed, begins in a gap and ends in a dash") << closed << QList<qreal>{ 30, 25 } << 35.0 << QList<double>{ 20, 50, 75, 100 };
    QTest::newRow("closed, one dash") << closed << QList<qreal>{ 200, 1 } << 0.0 << QList<double>{ 0, 100 };
    // The first dash has zero length and butt caps, so there is nothing to be joined with the last one
    QTest::newRow("closed, begins by a dash of zero length") << closed << QList<qreal>{ 0, 20, 30, 10 } << 0.0 << QList<double>{ 20, 50, 80, 100 };
    // The dash after the gap of zero length begins the line, the last one 90 - 100 continues by it
    QTest::newRow("closed, gap of zero length at the beginning") << closed << QList<qreal>{ 10, 0, 20, 15 } << 10.0 << QList<double>{ 35, 45, 45, 65, 80, 90, 90, 120 };
    QTest::newRow("closed, joined") << closed << QList<qreal>{ 30, 20 } << 10.0 << QList<double>{ 40, 70, 90, 120 };

    // A segment of zero length does not end a dash
    QTest::newRow("repeated point") << QPolygonF({ { 0, 0 }, { 40, 0 }, { 40, 0 }, { 100, 0 } }) << QList<qreal>{ 30, 20 } << 0.0 << QList<double>{ 0, 30, 50, 80 };
}

void PainterUtilsTest::dashes()
{
    QFETCH(QPolygonF, line);
    QFETCH(QList<qreal>, pattern);
    QFETCH(double, offset);
    QFETCH(QList<double>, expected);

    // QPainterPath leaves out a point which is repeated, but a point can be moved to another one later
    QPainterPath path;
    path.moveTo(line.front());
    for (int i = 1; i < line.size(); ++i)
    {
        path.lineTo(line[i] + QPointF(0, 1000.0 + i));
        path.setElementPositionAt(i, line[i].x(), line[i].y());
    }
    QCOMPARE(path.elementCount(), int(line.size()));

    QPen pen(Qt::black, 1.0, Qt::SolidLine, Qt::FlatCap);
    pen.setDashPattern(pattern);
    pen.setDashOffset(offset);
    const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(QTransform::fromScale(3, 3)).getStroke(path, pen);
    QCOMPARE(stroke.pen.style(), Qt::SolidLine);

    QList<double> dashes;
    for (const QPolygonF& dash : stroke.path.toSubpathPolygons())
    {
        const double begin = Helper::getDistance(line, dash.front());
        dashes << begin << begin + Helper::getLength(dash);
    }
    QCOMPARE(dashes.size(), expected.size());
    for (int i = 0; i < dashes.size(); ++i)
    {
        QVERIFY2(std::abs(dashes[i] - expected[i]) < 1e-3, qPrintable(QString("%1: %2, expected %3").arg(i).arg(dashes[i]).arg(expected[i])));
    }
}

void PainterUtilsTest::dashesOfSmallScale()
{
    // A half of a circle with the radius 1e9 in the scale 1e-7 has the radius 100 pixels. Its dashes of 1e8 units are arcs of a tenth of a radian:
    // the length pi has 16 of them and the last one is shorter.
    QPainterPath path;
    path.moveTo(1e9, 0);
    path.arcTo(QRectF(-1e9, -1e9, 2e9, 2e9), 0, 180);
    QPen pen(Qt::black, 2e7, Qt::SolidLine, Qt::FlatCap);
    pen.setDashPattern({ 5, 5 });
    const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(QTransform::fromScale(1e-7, 1e-7)).getStroke(path, pen);
    const QList<QPolygonF> dashes = stroke.path.toSubpathPolygons();
    QCOMPARE(int(dashes.size()), 16);
    for (int i = 0; i < 15; ++i)
    {
        const QPolygonF dash = stroke.matrix.map(dashes[i]);
        QVERIFY(std::abs(std::hypot(dash.front().x(), dash.front().y()) - 100.0) < 0.1);
        QVERIFY(std::abs(std::atan2(-dash.front().y(), dash.front().x()) - 0.2 * i) < 0.005);
        QVERIFY(std::abs(std::atan2(-dash.back().y(), dash.back().x()) - 0.2 * i - 0.1) < 0.005);
    }
}

void PainterUtilsTest::dashesOfHugeCurve()
{
    // The coordinates of the curve are infinite in the scale of the device. There are only a few dashes, and the computation has to end.
    QPainterPath path;
    path.moveTo(0, 0);
    path.cubicTo(1e100, 0, 1e100, 1e100, 0, 1e100);
    QCOMPARE(path.elementCount(), 4);
    QPen pen(Qt::black, 1.0);
    pen.setDashPattern({ 1e99, 1e99 });
    QVERIFY(PDFDeviceGeometry(QTransform::fromScale(1e220, 1e220)).getStroke(path, pen).path.isEmpty());
}

void PainterUtilsTest::solidStrokeWithPoint()
{
    // A line, a curve and a closed point with round caps: the point is a circle, the others are as they were, whatever is the space of the
    // center line. A single point at the end is not painted (8.5.3.2).
    QPainterPath path;
    path.moveTo(10, 10);
    path.lineTo(1000, 10);
    path.cubicTo(1000, 20, 1500, 20, 1500, 10);
    path.moveTo(3000, 30);
    path.lineTo(3000 + 1e-7, 30);
    path.moveTo(4000, 50);
    const QPen pen(Qt::black, 2.0, Qt::SolidLine, Qt::RoundCap);

    for (const QTransform& matrix : { QTransform::fromScale(2, 2), QTransform::fromScale(0.01, 5) })
    {
        const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(matrix).getStroke(path, pen);
        QCOMPARE(stroke.isUserSpace, matrix.m11() == matrix.m22());
        const QPainterPath line = stroke.matrix.map(stroke.path);
        QCOMPARE(line.elementCount(), 7);
        for (int i = 0; i < 5; ++i)
        {
            const QPointF difference = QPointF(line.elementAt(i)) - matrix.map(QPointF(path.elementAt(i)));
            QVERIFY(std::hypot(difference.x(), difference.y()) < 1e-6);
        }
        QVERIFY(line.elementAt(5).isMoveTo());
        const QPointF begin = line.elementAt(5);
        const QPointF end = line.elementAt(6);
        const QPointF difference = 0.5 * (begin + end) - matrix.map(QPointF(3000, 30));
        QVERIFY(std::hypot(difference.x(), difference.y()) < 1e-6);
        QVERIFY(QLineF(begin, end).length() > 0.0 && QLineF(begin, end).length() < 0.11);
    }
}

void PainterUtilsTest::minimumSubpathWidth_data()
{
    QTest::addColumn<QPainterPath>("path");
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<double>("width");

    // The extent of the points perpendicularly to the longest segment, by hand
    const QPainterPath rectangle = Helper::createRectangle(0, 0, 10, 4);
    QTest::newRow("rectangle") << rectangle << QTransform() << 4.0;
    QTest::newRow("rectangle, turned and enlarged") << rectangle << QTransform().rotate(33).scale(2, 2) << 8.0;
    QTest::newRow("parallelogram") << Helper::createPolyline({ { 0, 0 }, { 10, 0 }, { 13, 4 }, { 3, 4 }, { 0, 0 } }) << QTransform() << 4.0;
    QTest::newRow("rectangle without a size") << rectangle << QTransform::fromScale(0, 0) << 0.0;
    QTest::newRow("triangle without a size") << Helper::createPolyline({ { 0, 0 }, { 10, 0 }, { 0, 10 }, { 0, 0 } }) << QTransform::fromScale(0, 0) << 0.0;
    // The third side is another one than the first one, only in x: the longest side is (30, -3), the farthest point from it (6, 8)
    QTest::newRow("no parallelogram in x") << Helper::createPolyline({ { 0, 0 }, { 6, 8 }, { 10, 5 }, { 30, -3 }, { 0, 0 } }) << QTransform() << (3.0 * 6.0 + 30.0 * 8.0) / std::hypot(30.0, 3.0);
    // Only in y: the longest side is (-6, -25), which goes through (10, 5), the farthest point from it is (0, 0)
    QTest::newRow("no parallelogram in y") << Helper::createPolyline({ { 0, 0 }, { 6, 8 }, { 10, 5 }, { 4, -20 }, { 0, 0 } }) << QTransform() << (25.0 * 10.0 - 6.0 * 5.0) / std::hypot(6.0, 25.0);
    // The end is not the beginning: the longest side goes from (0, 10) to (-4, 0), the farthest point from it is (3, 0)
    QTest::newRow("open in x") << Helper::createPolyline({ { 0, 0 }, { 3, 0 }, { 3, 10 }, { 0, 10 }, { -4, 0 } }) << QTransform() << 10.0 * 7.0 / std::hypot(4.0, 10.0);
    QTest::newRow("open in y") << Helper::createPolyline({ { 0, 0 }, { 10, 0 }, { 10, 3 }, { 0, 3 }, { 0, -4 } }) << QTransform() << 7.0;
    QPainterPath curve;
    curve.moveTo(0, 0);
    curve.cubicTo(0, 6, 10, 6, 10, 0);
    curve.closeSubpath();
    QTest::newRow("curve") << curve << QTransform() << 6.0;
    // The perspective divides the coordinates by 1 + y / 4: the upper side is two times shorter and at y = 2
    QTest::newRow("perspective") << rectangle << QTransform(1, 0, 0, 0, 1, 0.25, 0, 0, 1) << 2.0;
    QPainterPath two = rectangle;
    two.addPath(Helper::createRectangle(0, 20, 10, 1));
    QTest::newRow("the smaller one of two") << two << QTransform() << 1.0;
    QPainterPath point = rectangle;
    point.moveTo(50, 50);
    QTest::newRow("with a single point") << point << QTransform() << 4.0;
    QTest::newRow("no subpath") << QPainterPath() << QTransform() << Helper::INF;
    // The squares of the lengths are infinite: the width is not known, that is 0
    const QTransform huge = QTransform::fromScale(1e200, 1e200);
    QTest::newRow("huge rectangle") << rectangle << huge << 0.0;
    QTest::newRow("huge triangle") << Helper::createPolyline({ { 0, 0 }, { 10, 0 }, { 0, 10 }, { 0, 0 } }) << huge << 0.0;
}

void PainterUtilsTest::minimumSubpathWidth()
{
    QFETCH(QPainterPath, path);
    QFETCH(QTransform, matrix);
    QFETCH(double, width);
    const double result = PDFDeviceGeometry::getMinimumSubpathWidth(path, matrix);
    QVERIFY2(result == width || std::abs(result - width) < 1e-9, qPrintable(QString("%1, expected %2").arg(result).arg(width)));
}

void PainterUtilsTest::thinAreaBesideCurves()
{
    // A thin ellipse inside of a large one stays (it is a hole of the even-odd rule), a thin rectangle beside them is widened; the curves and the last
    // rectangle are kept
    QPainterPath largeEllipse;
    largeEllipse.addEllipse(QRectF(0, 0, 100, 50));
    QPainterPath thinEllipse;
    thinEllipse.addEllipse(QRectF(30, 25, 40, 0.01));
    const QPainterPath rectangle = Helper::createRectangle(200, 0, 10, 10);
    QPainterPath path = Helper::createRectangle(0, 80, 100, 0.02);
    path.addPath(largeEllipse);
    path.addPath(thinEllipse);
    path.addPath(rectangle);
    QCOMPARE(path.fillRule(), Qt::OddEvenFill);

    // The thin subpaths, which stay, are at the end
    QPainterPath expectedPath = largeEllipse;
    expectedPath.addPath(rectangle);
    expectedPath.addPath(thinEllipse);
    const PDFDeviceGeometry::Fill fill = PDFDeviceGeometry(QTransform()).getFill(path);
    QCOMPARE(fill.path, expectedPath);
    const QRectF thinRect = fill.thinPath.boundingRect();
    QVERIFY(std::abs(thinRect.top() - 79.96) < 1e-9 && std::abs(thinRect.height() - 0.1) < 1e-9 && std::abs(thinRect.left()) < 1e-9 && std::abs(thinRect.width() - 100.0) < 1e-9);
}

void PainterUtilsTest::areaIsKept_data()
{
    QTest::addColumn<QPainterPath>("path");
    QTest::addColumn<QTransform>("matrix");

    // The matrices have no minimal width in the user space; the triangle is so large in the device, that the squares of its sides are infinite
    const QPainterPath thin = Helper::createRectangle(0, 0, 100, 0.01);
    QTest::newRow("matrix without an inverse") << thin << QTransform::fromScale(1, 0);
    QTest::newRow("perspective") << thin << QTransform(1, 0, 0.01, 0, 1, 0, 0, 0, 1);
    QTest::newRow("huge triangle") << Helper::createPolyline({ { -10, -10 }, { 10, -10 }, { 0, 10 }, { -10, -10 } }) << QTransform::fromScale(1e200, 1e200);
}

void PainterUtilsTest::areaIsKept()
{
    QFETCH(QPainterPath, path);
    QFETCH(QTransform, matrix);
    const PDFDeviceGeometry geometry(matrix);
    QCOMPARE(geometry.getFill(path).path, path);
    QVERIFY(geometry.getFill(path).thinPath.isEmpty());
    QCOMPARE(geometry.getFillArea(path), path);
}

void PainterUtilsTest::singlePointIsNotFilled()
{
    // The point at the end is no subpath to be filled: only the thin rectangle is widened
    QPainterPath path = Helper::createRectangle(0, 0, 100, 0.02);
    path.moveTo(50, 50);
    const PDFDeviceGeometry::Fill fill = PDFDeviceGeometry(QTransform()).getFill(path);
    QVERIFY(fill.path.isEmpty());
    QCOMPARE(fill.thinPath.elementCount(), 5);
    QVERIFY(std::abs(fill.thinPath.boundingRect().height() - 0.1) < 1e-9);
}

void PainterUtilsTest::holeTestIsLimited()
{
    // A circle of 8000 points and thin rectangles in the corner of its bounding rectangle, so outside of the circle, and one outside of the bounding
    // rectangle. Every one is tested up to 4000000 pairs (point, rectangle) and widened. Above the limit those inside of the bounding rectangle
    // stay as they are.
    for (const int thinCount : { 400, 600 })
    {
        QPolygonF circle;
        for (int i = 0; i < 8000; ++i)
        {
            circle << 1000.0 * QPointF(std::cos(2.0 * M_PI * i / 8000), std::sin(2.0 * M_PI * i / 8000));
        }
        QPainterPath path;
        path.addPolygon(circle);
        path.closeSubpath();
        const int circleCount = path.elementCount();
        for (int i = 0; i < thinCount - 1; ++i)
        {
            path.addPath(Helper::createRectangle(900, 900 + 0.1 * i, 50, 0.01));
        }
        path.addPath(Helper::createRectangle(900, 2000, 50, 0.01));

        const PDFDeviceGeometry::Fill fill = PDFDeviceGeometry(QTransform()).getFill(path);
        const bool isTested = thinCount == 400;
        QCOMPARE(fill.thinPath.elementCount(), 5 * (isTested ? thinCount : 1));
        QCOMPARE(fill.path.elementCount(), circleCount + 5 * (isTested ? 0 : thinCount - 1));
    }
}

void PainterUtilsTest::segmentOfEmptyPath()
{
    // A path without a point has no place for the segment
    QPainterPath path;
    PDFDeviceGeometry::addZeroLengthSegment(&path);
    QCOMPARE(path.elementCount(), 0);

    path.moveTo(5e5, 7);
    PDFDeviceGeometry::addZeroLengthSegment(&path);
    QCOMPARE(path.elementCount(), 2);
    QVERIFY(PDFDeviceGeometry::hasZeroLengthSubpath(path));
}

QTEST_MAIN(PainterUtilsTest)

#include "tst_painterutilstest.moc"
