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

#include <QGuiApplication>
#include <QImage>
#include <QPaintDevice>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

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
    QTest::newRow("horizontal, in the first row") << Helper::createRectangle(-10, -0.5, 300, 1) << QTransform() << 100.0;
    QTest::newRow("vertical, over the whole height") << Helper::createRectangle(50.25, -10, 0.5, 300) << QTransform() << 100.0;
    QTest::newRow("vertical, in the first column") << Helper::createRectangle(-0.5, -10, 1, 300) << QTransform() << 100.0;
    QTest::newRow("vertical, in the last column") << Helper::createRectangle(199.5, -10, 1, 300) << QTransform() << 100.0;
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
        PDFPainterHelper::intersectClip(&painter, path, true);
        painter.resetTransform();
        painter.fillRect(QRect(0, 0, 200, 200), Qt::black);
    }
    const double ink = Helper::getInk(image);
    // The coordinates are rounded to 1 / 64 of a pixel, and one more pixel is allowed to have the coverage 2 / 255
    QVERIFY2(std::abs(ink - area) <= 0.02 * area + 0.01, qPrintable(QString("%1, expected %2").arg(ink).arg(area)));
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
