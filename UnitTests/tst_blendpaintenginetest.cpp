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

// The paint engine of Blend2D (pdfblpainter.*) used by a QPainter: the primitives, pens, brushes, images, composition modes
// and clips. Every shape has an area or a color, which is computed here from its geometry; the area is measured as the sum of
// the coverages of the pixels.

#include <QtTest>

#include "pdfblpainter.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QLinearGradient>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

using namespace pdf;

using PaintFunction = std::function<void(QPainter&)>;

/// Drawing and measuring (static members only)
class BlendPaintEngineTestHelper
{
public:
    BlendPaintEngineTestHelper() = delete;

    static constexpr int SIZE = 200;

    /// Draws on white background
    static QImage draw(const PaintFunction& paint, bool isMultithreaded = false)
    {
        QImage image(SIZE, SIZE, QImage::Format_ARGB32_Premultiplied);
        {
            PDFBLPaintDevice device(image, isMultithreaded);
            QPainter painter(&device);
            painter.fillRect(QRect(0, 0, SIZE, SIZE), Qt::white);
            paint(painter);
        }
        return image;
    }

    /// Area in pixels covered by black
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

    static bool isColor(const QImage& image, int x, int y, double red, double green, double blue, double tolerance)
    {
        const QColor color = QColor::fromRgba(image.pixel(x, y));
        const bool isEqual = std::abs(color.redF() - red) <= tolerance && std::abs(color.greenF() - green) <= tolerance && std::abs(color.blueF() - blue) <= tolerance;
        if (!isEqual)
        {
            qWarning("The pixel %d %d is %.3f %.3f %.3f, expected %.3f %.3f %.3f", x, y, color.redF(), color.greenF(), color.blueF(), red, green, blue);
        }
        return isEqual;
    }

    static QPen createPen(double width, Qt::PenCapStyle capStyle = Qt::FlatCap, Qt::PenJoinStyle joinStyle = Qt::MiterJoin)
    {
        return QPen(Qt::black, width, Qt::SolidLine, capStyle, joinStyle);
    }

    static QPen createDashedPen(double width, QList<qreal> pattern, double offset = 0.0, bool isCosmetic = false)
    {
        QPen pen = createPen(width);
        pen.setDashPattern(pattern);
        pen.setDashOffset(offset);
        pen.setCosmetic(isCosmetic);
        return pen;
    }

    /// A circle as a polygon
    static QPainterPath createCircle(QPointF center, double radius, int pointCount)
    {
        QPolygonF polygon;
        for (int i = 0; i < pointCount; ++i)
        {
            const double angle = 2.0 * M_PI * i / pointCount;
            polygon << center + radius * QPointF(std::cos(angle), std::sin(angle));
        }
        QPainterPath path;
        path.addPolygon(polygon);
        path.closeSubpath();
        return path;
    }

    static QPainterPath createPolygon(const QPolygonF& polygon)
    {
        QPainterPath path;
        path.addPolygon(polygon);
        path.closeSubpath();
        return path;
    }

    /// Blend function of ISO 32000-2, 11.3.5.2, Table 134
    static double blend(QPainter::CompositionMode mode, double cb, double cs)
    {
        switch (mode)
        {
            case QPainter::CompositionMode_Multiply:
                return cb * cs;
            case QPainter::CompositionMode_Screen:
                return cb + cs - cb * cs;
            case QPainter::CompositionMode_Overlay:
                return blend(QPainter::CompositionMode_HardLight, cs, cb);
            case QPainter::CompositionMode_Darken:
                return qMin(cb, cs);
            case QPainter::CompositionMode_Lighten:
                return qMax(cb, cs);
            case QPainter::CompositionMode_ColorDodge:
                return qMin(1.0, cb / (1.0 - cs));
            case QPainter::CompositionMode_ColorBurn:
                return 1.0 - qMin(1.0, (1.0 - cb) / cs);
            case QPainter::CompositionMode_HardLight:
                return cs <= 0.5 ? blend(QPainter::CompositionMode_Multiply, cb, 2.0 * cs) : blend(QPainter::CompositionMode_Screen, cb, 2.0 * cs - 1.0);
            case QPainter::CompositionMode_SoftLight:
            {
                const double d = cb <= 0.25 ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : std::sqrt(cb);
                return cs <= 0.5 ? cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb) : cb + (2.0 * cs - 1.0) * (d - cb);
            }
            case QPainter::CompositionMode_Difference:
                return std::abs(cb - cs);
            case QPainter::CompositionMode_Exclusion:
                return cb + cs - 2.0 * cb * cs;
            default:
                qFatal("Wrong blend mode.");
                return 0.0;
        }
    }
};

using Helper = BlendPaintEngineTestHelper;

class BlendPaintEngineTest : public QObject
{
    Q_OBJECT

public:
    /// The fonts and the pixmaps need QGuiApplication, no window is shown
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    void metrics();
    void oneBeginAndEnd();
    void compositionModes_data();
    void compositionModes();
    void coveredArea_data();
    void coveredArea();
    void linearGradient();
    void radialGradient();
    void images();
    void imageSourceRectangle();
    void imageTooLarge();
    void tiledPixmapWithAlpha();
    void text();

private:
    static void addShapeRows();
    static void addPenRows();
    static void addClipRows();
};

Q_DECLARE_METATYPE(PaintFunction)

void BlendPaintEngineTest::metrics()
{
    // 4000 and 2000 dots per meter are 101.6 and 50.8 dots per inch, 120 and 80 pixels are 30 and 40 millimeters
    QImage image(120, 80, QImage::Format_ARGB32_Premultiplied);
    image.setDotsPerMeterX(4000);
    image.setDotsPerMeterY(2000);
    image.setDevicePixelRatio(1.25);

    class MetricDevice : public PDFBLPaintDevice
    {
    public:
        using PDFBLPaintDevice::PDFBLPaintDevice;
        using PDFBLPaintDevice::metric;
    };
    const MetricDevice device(image, false);

    QCOMPARE(device.width(), 120);
    QCOMPARE(device.height(), 80);
    QCOMPARE(device.widthMM(), 30);
    QCOMPARE(device.heightMM(), 40);
    QCOMPARE(device.logicalDpiX(), 102);
    QCOMPARE(device.logicalDpiY(), 51);
    QCOMPARE(device.physicalDpiX(), 102);
    QCOMPARE(device.physicalDpiY(), 51);
    QCOMPARE(device.depth(), 32);
    QCOMPARE(device.colorCount(), 0);
    QCOMPARE(device.devicePixelRatioF(), 1.25);
    // The metrics of Qt before 6.8
    QCOMPARE(device.metric(QPaintDevice::PdmDevicePixelRatio), 1);
    QCOMPARE(device.metric(QPaintDevice::PdmDevicePixelRatioScaled), qRound(1.25 * QPaintDevice::devicePixelRatioFScale()));
    QCOMPARE(device.paintEngine()->type(), QPaintEngine::User);
}

void BlendPaintEngineTest::oneBeginAndEnd()
{
    // A second beginning is refused and the drawing goes on; there is nothing to be ended before the beginning and after the end
    QImage image(Helper::SIZE, Helper::SIZE, QImage::Format_ARGB32_Premultiplied);
    PDFBLPaintDevice device(image, false);
    QVERIFY(!device.paintEngine()->end());
    {
        QPainter painter(&device);
        painter.fillRect(QRect(0, 0, Helper::SIZE, Helper::SIZE), Qt::white);
        QVERIFY(!device.paintEngine()->begin(&device));
        painter.fillRect(QRect(0, 0, 100, 50), Qt::black);
    }
    QCOMPARE(Helper::getInk(image), 5000.0);
    QVERIFY(!device.paintEngine()->end());

    // An image without pixels cannot be painted
    QImage emptyImage;
    PDFBLPaintDevice emptyDevice(emptyImage, false);
    QPainter painter;
    QVERIFY(!painter.begin(&emptyDevice));
    QVERIFY(!painter.isActive());
}

void BlendPaintEngineTest::compositionModes_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<int>("factors");

    // Porter and Duff: source * Fa + destination * Fb, the factors are 0, 1, the alpha of the other one (A), and 1 - this alpha (I). The number
    // is 10 * Fa + Fb, -1 is a blend mode.
    enum Factor { Zero, One, A, I };
    auto addMode = [](const char* name, QPainter::CompositionMode mode, int sourceFactor, int destinationFactor) { QTest::newRow(name) << int(mode) << 10 * sourceFactor + destinationFactor; };
    addMode("source over", QPainter::CompositionMode_SourceOver, One, I);
    addMode("destination over", QPainter::CompositionMode_DestinationOver, I, One);
    addMode("clear", QPainter::CompositionMode_Clear, Zero, Zero);
    addMode("source", QPainter::CompositionMode_Source, One, Zero);
    addMode("destination", QPainter::CompositionMode_Destination, Zero, One);
    addMode("source in", QPainter::CompositionMode_SourceIn, A, Zero);
    addMode("destination in", QPainter::CompositionMode_DestinationIn, Zero, A);
    addMode("source out", QPainter::CompositionMode_SourceOut, I, Zero);
    addMode("destination out", QPainter::CompositionMode_DestinationOut, Zero, I);
    addMode("source atop", QPainter::CompositionMode_SourceAtop, A, I);
    addMode("destination atop", QPainter::CompositionMode_DestinationAtop, I, A);
    addMode("xor", QPainter::CompositionMode_Xor, I, I);
    addMode("plus", QPainter::CompositionMode_Plus, One, One);

    QTest::newRow("Multiply") << int(QPainter::CompositionMode_Multiply) << -1;
    QTest::newRow("Screen") << int(QPainter::CompositionMode_Screen) << -1;
    QTest::newRow("Overlay") << int(QPainter::CompositionMode_Overlay) << -1;
    QTest::newRow("Darken") << int(QPainter::CompositionMode_Darken) << -1;
    QTest::newRow("Lighten") << int(QPainter::CompositionMode_Lighten) << -1;
    QTest::newRow("ColorDodge") << int(QPainter::CompositionMode_ColorDodge) << -1;
    QTest::newRow("ColorBurn") << int(QPainter::CompositionMode_ColorBurn) << -1;
    QTest::newRow("HardLight") << int(QPainter::CompositionMode_HardLight) << -1;
    QTest::newRow("SoftLight") << int(QPainter::CompositionMode_SoftLight) << -1;
    QTest::newRow("Difference") << int(QPainter::CompositionMode_Difference) << -1;
    QTest::newRow("Exclusion") << int(QPainter::CompositionMode_Exclusion) << -1;
}

void BlendPaintEngineTest::compositionModes()
{
    QFETCH(int, mode);
    QFETCH(int, factors);
    const QPainter::CompositionMode compositionMode = QPainter::CompositionMode(mode);

    const double source[3] = { 0.3, 0.9, 0.6 };
    const double backdrop[3] = { 0.8, 0.4, 0.1 };
    for (const double backdropAlpha : { 1.0, 0.6 })
    {
        const double sourceAlpha = 0.4;
        QImage image(4, 4, QImage::Format_ARGB32_Premultiplied);
        {
            PDFBLPaintDevice device(image, false);
            QPainter painter(&device);
            painter.fillRect(QRect(0, 0, 4, 4), QColor::fromRgbF(float(backdrop[0]), float(backdrop[1]), float(backdrop[2]), float(backdropAlpha)));
            painter.setCompositionMode(compositionMode);
            painter.fillRect(QRect(0, 0, 4, 4), QColor::fromRgbF(float(source[0]), float(source[1]), float(source[2]), float(sourceAlpha)));
        }

        auto getFactor = [](int factor, double alpha) { return factor == 0 ? 0.0 : factor == 1 ? 1.0 : factor == 2 ? alpha : 1.0 - alpha; };
        const double sourceFactor = getFactor(factors / 10, backdropAlpha);
        const double backdropFactor = getFactor(factors % 10, sourceAlpha);
        const QRgb pixel = reinterpret_cast<const QRgb*>(image.constScanLine(1))[1];
        const int components[4] = { qRed(pixel), qGreen(pixel), qBlue(pixel), qAlpha(pixel) };
        for (int i = 0; i < 4; ++i)
        {
            double expected = 0.0;
            if (factors >= 0)
            {
                const double s = i < 3 ? source[i] : 1.0;
                const double b = i < 3 ? backdrop[i] : 1.0;
                expected = qMin(1.0, sourceFactor * sourceAlpha * s + backdropFactor * backdropAlpha * b);
            }
            else if (i < 3)
            {
                // ISO 32000-2, 11.3.6, multiplied by the alpha of the result
                expected = (1.0 - sourceAlpha) * backdropAlpha * backdrop[i] + sourceAlpha * ((1.0 - backdropAlpha) * source[i] + backdropAlpha * Helper::blend(compositionMode, backdrop[i], source[i]));
            }
            else
            {
                expected = sourceAlpha + backdropAlpha - sourceAlpha * backdropAlpha;
            }
            // The colors times the alphas are rounded to 1 / 255 before and after the composition
            QVERIFY2(std::abs(components[i] - 255.0 * expected) <= 2.5, qPrintable(QString("Component %1 is %2, expected %3, backdrop alpha %4").arg(i).arg(components[i]).arg(255.0 * expected).arg(backdropAlpha)));
        }
    }
}

void BlendPaintEngineTest::coveredArea_data()
{
    QTest::addColumn<PaintFunction>("paint");
    QTest::addColumn<double>("area");
    QTest::addColumn<double>("tolerance");

    addShapeRows();
    addPenRows();
    addClipRows();
}

void BlendPaintEngineTest::addShapeRows()
{
    // Rectangles 100 x 60 and 20 x 20: areas 6000 and 400, circumferences 320 and 80. The stroke of the width 4 covers its length times 4, its outer
    // half is around the filled rectangle: 104 * 64 + 24 * 24. A pixel with a half of the coverage has 127 or 128 of 255.
    static constexpr QRect RECTS[] = { QRect(50, 50, 100, 60), QRect(10, 150, 20, 20) };
    static const QRectF RECTS_F[] = { RECTS[0], RECTS[1] };
    auto addRects = [](const char* name, QPen pen, QBrush brush, double scale, double area)
    {
        auto prepare = [=](QPainter& painter)
        {
            painter.setPen(pen);
            painter.setBrush(brush);
            painter.scale(scale, scale);
        };
        QTest::newRow(qPrintable(QString("rectangles, %1").arg(name))) << PaintFunction([=](QPainter& painter) { prepare(painter); painter.drawRects(RECTS, 2); }) << area << 5e-3 * area;
        QTest::newRow(qPrintable(QString("rectangles of real numbers, %1").arg(name))) << PaintFunction([=](QPainter& painter) { prepare(painter); painter.drawRects(RECTS_F, 2); }) << area << 5e-3 * area;
    };
    addRects("fill", Qt::NoPen, Qt::black, 1.0, 6400.0);
    addRects("stroke", Helper::createPen(4.0), Qt::NoBrush, 1.0, 1600.0);
    addRects("fill and stroke", Helper::createPen(4.0), Qt::black, 1.0, 7232.0);
    // The dashes have 12 units and the gaps 8: 16 dashes of the first rectangle and 4 of the second one. All corners are multiples of 20, so a dash
    // begins there and none is bent.
    addRects("dashes", Helper::createDashedPen(4.0, { 3, 2 }), Qt::NoBrush, 1.0, 20 * 12 * 4.0);
    // The width 0 is one pixel in any scale
    addRects("cosmetic stroke", Helper::createPen(0.0), Qt::NoBrush, 0.5, 200.0);
    QTest::newRow("rectangles, outside of the clip") << PaintFunction([](QPainter& painter) { painter.setClipRect(QRect(0, 0, 30, 30)); painter.setBrush(Qt::black); painter.drawRects(RECTS, 1); painter.drawRects(RECTS_F, 1); }) << 0.0 << 0.0;

    // Shapes of 10^120 units (PDFDeviceGeometry::Range; QPainterPath refuses 10^128): the quadrant from (100, 100) and a line of the width 10 through the whole picture of 200 x 200
    const QPolygonF largeTriangle({ QPointF(100, 100), QPointF(1e120, 100), QPointF(100, 1e120) });
    QTest::newRow("large triangle") << PaintFunction([=](QPainter& painter) { painter.setPen(Qt::NoPen); painter.setBrush(Qt::black); painter.drawPolygon(largeTriangle); }) << 10000.0 << 1.0;
    QTest::newRow("large rectangle") << PaintFunction([](QPainter& painter) { painter.setPen(Qt::NoPen); painter.setBrush(Qt::black); painter.drawRect(QRectF(100, 100, 1e120, 1e120)); }) << 10000.0 << 1.0;
    QTest::newRow("large clip") << PaintFunction([=](QPainter& painter) { QPainterPath clip; clip.addPolygon(largeTriangle); clip.closeSubpath(); painter.setClipPath(clip); painter.fillRect(QRect(0, 0, 200, 200), Qt::black); }) << 10000.0 << 1.0;
    QTest::newRow("long line") << PaintFunction([](QPainter& painter) { painter.setPen(Helper::createPen(10.0)); painter.drawLine(QLineF(-1e120, 100, 1e120, 100)); }) << 2000.0 << 1.0;
    QTest::newRow("long path") << PaintFunction([](QPainter& painter) { QPainterPath path(QPointF(-1e120, 100)); path.lineTo(1e120, 100); painter.setPen(Helper::createPen(10.0)); painter.drawPath(path); }) << 2000.0 << 1.0;
    QTest::newRow("long cosmetic path") << PaintFunction([](QPainter& painter) { QPainterPath path(QPointF(-1e120, 200)); path.lineTo(1e120, 200); QPen pen = Helper::createPen(10.0); pen.setCosmetic(true); painter.scale(0.5, 0.5); painter.setPen(pen); painter.drawPath(path); }) << 2000.0 << 1.0;

    // The matrix overflows, so the place of the curve is not known (Blend2D does not end)
    QTest::newRow("stroke of infinite coordinates") << PaintFunction([](QPainter& painter) { QPainterPath path; path.cubicTo(84, 20, -1e12, 59, 79, 18); painter.setTransform(QTransform(1, -1e300, -1, -2, 71, 39)); painter.setPen(Helper::createPen(1.0)); painter.drawPath(path); }) << 0.0 << 0.0;

    // Ellipses with the half axes 50 and 30
    const double ellipseArea = M_PI * 50.0 * 30.0;
    QTest::newRow("ellipse") << PaintFunction([](QPainter& painter) { painter.setPen(Qt::NoPen); painter.setBrush(Qt::black); painter.drawEllipse(RECTS[0]); }) << ellipseArea << 10.0;
    QTest::newRow("ellipse of real numbers") << PaintFunction([](QPainter& painter) { painter.setPen(Qt::NoPen); painter.setBrush(Qt::black); painter.drawEllipse(RECTS_F[0]); }) << ellipseArea << 10.0;
    QTest::newRow("stroke of a circle") << PaintFunction([](QPainter& painter) { painter.setPen(Helper::createPen(4.0)); painter.drawEllipse(QPointF(100, 100), 40, 40); }) << 2.0 * M_PI * 40.0 * 4.0 << 5.0;
    QTest::newRow("nothing to be painted") << PaintFunction([](QPainter& painter) { painter.setPen(Qt::NoPen); painter.drawEllipse(RECTS[0]); painter.setBrush(Qt::black); painter.drawPath(QPainterPath()); painter.drawLine(10, 10, 100, 10); painter.drawPoint(50, 50); }) << 0.0 << 0.0;

    // A square of the side 100, and a square of the side 50 inside of it, which has the same direction: it is a hole of the even-odd rule only
    static const QPolygon POLYGON({ QPoint(20, 20), QPoint(120, 20), QPoint(120, 120), QPoint(20, 120), QPoint(20, 20), QPoint(45, 45), QPoint(95, 45), QPoint(95, 95), QPoint(45, 95), QPoint(45, 45) });
    auto addPolygons = [](const char* name, QPen pen, QBrush brush, auto draw, double area)
    {
        QTest::newRow(qPrintable(QString("polygon, %1").arg(name))) << PaintFunction([=](QPainter& painter) { painter.setPen(pen); painter.setBrush(brush); draw(painter, POLYGON); }) << area << 1.0;
        QTest::newRow(qPrintable(QString("polygon of real numbers, %1").arg(name))) << PaintFunction([=](QPainter& painter) { painter.setPen(pen); painter.setBrush(brush); draw(painter, QPolygonF(POLYGON)); }) << area << 1.0;
    };
    addPolygons("even-odd rule", Qt::NoPen, Qt::black, [](QPainter& painter, const auto& polygon) { painter.drawPolygon(polygon, Qt::OddEvenFill); }, 7500.0);
    addPolygons("nonzero rule", Qt::NoPen, Qt::black, [](QPainter& painter, const auto& polygon) { painter.drawPolygon(polygon, Qt::WindingFill); }, 10000.0);
    addPolygons("convex", Qt::NoPen, Qt::black, [](QPainter& painter, const auto& polygon) { painter.drawConvexPolygon(polygon.constData(), 4); }, 10000.0);
    // Four sides of the square and three sides of it, the area is the length times the width (the miters replace the overlaps in the corners)
    addPolygons("closed stroke", Helper::createPen(2.0), Qt::NoBrush, [](QPainter& painter, const auto& polygon) { painter.drawPolygon(polygon.constData(), 4); }, 800.0);
    // Dashes of 10 units and gaps of 10 units, the corners are multiples of 20
    addPolygons("dashed stroke", Helper::createDashedPen(2.0, { 5, 5 }), Qt::NoBrush, [](QPainter& painter, const auto& polygon) { painter.drawPolygon(polygon.constData(), 4); }, 400.0);
    addPolygons("polyline is open and not filled", Helper::createPen(2.0), Qt::black, [](QPainter& painter, const auto& polygon) { painter.drawPolyline(polygon.constData(), 4); }, 600.0);
}

void BlendPaintEngineTest::addPenRows()
{
    // A line of the length 100 and the width 10. Blend2D draws a circle as a polygon, the error of a small one is a fifth of a pixel times its
    // circumference at most.
    auto addLine = [](const char* name, QPen pen, double scale, double area, double tolerance)
    {
        QTest::newRow(qPrintable(QString("line, %1").arg(name))) << PaintFunction([=](QPainter& painter) { painter.setPen(pen); painter.scale(scale, scale); painter.drawLine(QLineF(50 / scale, 100 / scale, 150 / scale, 100 / scale)); }) << area << tolerance;
    };
    addLine("butt caps", Helper::createPen(10.0), 1.0, 1000.0, 1.0);
    addLine("projecting caps", Helper::createPen(10.0, Qt::SquareCap), 1.0, 1100.0, 1.0);
    addLine("round caps", Helper::createPen(10.0, Qt::RoundCap), 1.0, 1000.0 + 25.0 * M_PI, 2.5);
    addLine("scaled", Helper::createPen(10.0), 0.5, 500.0, 1.0);

    // A pattern is in units of the width; for a cosmetic pen, and for the width 0, all is in pixels
    addLine("dashes", Helper::createDashedPen(10.0, { 1, 1 }), 1.0, 500.0, 1.0);
    addLine("dashes with an offset", Helper::createDashedPen(10.0, { 3, 5 }, 2.0), 1.0, (10.0 + 30.0) * 10.0, 1.0);
    addLine("scaled dashes", Helper::createDashedPen(10.0, { 1, 3 }), 0.5, 5 * 5.0 * 5.0, 1.0);
    addLine("cosmetic", []() { QPen pen = Helper::createPen(6.0); pen.setCosmetic(true); return pen; }(), 0.5, 600.0, 1.0);
    addLine("cosmetic dashes", Helper::createDashedPen(6.0, { 1, 4 }, 0.0, true), 0.5, (6 + 6 + 6 + 6) * 6.0, 1.0);
    addLine("dashes of the width 0", Helper::createDashedPen(0.0, { 10, 10 }), 0.5, 50.0, 1.0);
    addLine("in a gap", Helper::createDashedPen(10.0, { 1, 1000 }, 500.0), 1.0, 0.0, 0.0);
    // A pattern without a length (8.4.3.6 does not allow it) is a solid line
    addLine("pattern of zero length", Helper::createDashedPen(10.0, { 0, 0 }), 1.0, 1000.0, 1.0);

    // A path of 100 lines has 83333 dashes, or 125000, that is more than the limit of 100000, and then it is solid
    for (const auto& [dashLength, area] : { std::pair(0.06, 5000.0), std::pair(0.04, 10000.0) })
    {
        const QPen pen = Helper::createDashedPen(1.0, { dashLength, dashLength });
        QTest::newRow(qPrintable(QString("lines with dashes of the length %1").arg(dashLength))) << PaintFunction([pen](QPainter& painter)
        {
            QPainterPath path;
            for (int i = 0; i < 100; ++i)
            {
                path.moveTo(50, 1.5 + 1.9 * i);
                path.lineTo(150, 1.5 + 1.9 * i);
            }
            painter.strokePath(path, pen);
        }) << area << 0.02 * area;
    }

    // Two lines of the width 20 with a right angle: they have 2 * 100 * 20 and a common square of 10 x 10. The square of 10 x 10 at the outer side of the
    // corner is whole for a miter, a triangle for a bevel and a quarter of a circle for a round join. The miter has the length sqrt(2) of the width.
    auto addJoin = [](const char* name, Qt::PenJoinStyle joinStyle, double miterLimit, double cornerArea)
    {
        QPen pen = Helper::createPen(20.0, Qt::FlatCap, joinStyle);
        pen.setMiterLimit(miterLimit);
        QTest::newRow(qPrintable(QString("join, %1").arg(name))) << PaintFunction([=](QPainter& painter) { painter.setPen(pen); painter.drawPolyline(QPolygonF({ QPointF(50, 60), QPointF(150, 60), QPointF(150, 160) })); }) << 3900.0 + cornerArea << 1.5;
    };
    addJoin("miter", Qt::MiterJoin, 2.0, 100.0);
    addJoin("miter with a limit", Qt::SvgMiterJoin, 1.5, 100.0);
    addJoin("miter over the limit", Qt::SvgMiterJoin, 1.3, 50.0);
    addJoin("bevel", Qt::BevelJoin, 2.0, 50.0);
    addJoin("round", Qt::RoundJoin, 2.0, 25.0 * M_PI);

    // Points are circles, or squares for the other caps; those of a cosmetic pen have their size in pixels, at least one. The third
    // point is outside of the clip.
    static constexpr QPoint POINTS[] = { QPoint(40, 40), QPoint(80, 40), QPoint(170, 170) };
    static const QPointF POINTS_F[] = { POINTS[0], POINTS[1], POINTS[2] };
    auto addPoints = [](const char* name, QPen pen, double area, double tolerance)
    {
        auto prepare = [=](QPainter& painter)
        {
            painter.setClipRect(QRect(0, 0, 150, 150));
            painter.setPen(pen);
            painter.scale(0.5, 0.5);
        };
        QTest::newRow(qPrintable(QString("points, %1").arg(name))) << PaintFunction([=](QPainter& painter) { prepare(painter); painter.drawPoints(POINTS, 2); painter.resetTransform(); painter.drawPoints(POINTS + 2, 1); }) << area << tolerance;
        QTest::newRow(qPrintable(QString("points of real numbers, %1").arg(name))) << PaintFunction([=](QPainter& painter) { prepare(painter); painter.drawPoints(POINTS_F, 2); painter.resetTransform(); painter.drawPoints(POINTS_F + 2, 1); }) << area << tolerance;
    };
    addPoints("round", Helper::createPen(20.0, Qt::RoundCap), 2 * 25.0 * M_PI, 5.0);
    addPoints("square", Helper::createPen(20.0, Qt::SquareCap), 200.0, 0.5);
    addPoints("butt", Helper::createPen(20.0), 200.0, 0.5);
    addPoints("width 0", Helper::createPen(0.0), 2.0, 0.05);
    addPoints("cosmetic", []() { QPen pen = Helper::createPen(6.0); pen.setCosmetic(true); return pen; }(), 72.0, 0.3);
}

void BlendPaintEngineTest::addClipRows()
{
    // Everything under the clip is painted, twice, so the clip cannot be a part of the shape
    auto addClip = [](const char* name, PaintFunction clip, double area, double tolerance)
    {
        QTest::newRow(qPrintable(QString("clip, %1").arg(name))) << PaintFunction([=](QPainter& painter)
        {
            clip(painter);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            painter.drawRect(QRect(0, 0, 200, 200));
            painter.drawRect(QRect(0, 0, 200, 200));
        }) << area << tolerance;
    };

    static const QPainterPath TRIANGLE = Helper::createPolygon({ QPointF(20, 20), QPointF(180, 20), QPointF(20, 180) });
    addClip("rectangle", [](QPainter& painter) { painter.setClipRect(QRect(10, 20, 30, 40)); }, 1200.0, 0.0);
    QTest::newRow("clip, rectangle of real numbers") << PaintFunction([](QPainter& painter) { painter.setClipRect(QRectF(10.5, 20, 30, 40)); painter.fillRect(QRect(0, 0, 200, 200), Qt::black); }) << 1200.0 << 0.5;
    addClip("rectangle of zero size", [](QPainter& painter) { painter.setClipRect(QRectF(0, 0, 0, 0)); }, 0.0, 0.0);
    addClip("region", [](QPainter& painter) { painter.setClipRegion(QRegion(10, 10, 50, 50).united(QRegion(40, 40, 50, 50))); }, 2500.0 + 2500.0 - 400.0, 0.5);
    addClip("region and a path", [](QPainter& painter) { painter.setClipPath(TRIANGLE); painter.setClipRegion(QRegion(0, 0, 50, 50), Qt::IntersectClip); }, 900.0, 0.5);
    addClip("switched off", [](QPainter& painter) { painter.setClipPath(TRIANGLE); painter.setClipping(false); }, 40000.0, 0.0);
    addClip("removed", [](QPainter& painter) { painter.setClipPath(TRIANGLE); painter.setClipPath(QPainterPath(), Qt::NoClip); }, 40000.0, 0.0);
    addClip("horizontal line", [](QPainter& painter) { painter.setClipPath(Helper::createPolygon({ QPointF(10, 50), QPointF(100, 50), QPointF(30, 50) })); }, 0.0, 0.0);
    addClip("vertical line", [](QPainter& painter) { painter.setClipPath(Helper::createPolygon({ QPointF(50, 10), QPointF(50, 100), QPointF(50, 30) })); }, 0.0, 0.0);
    addClip("rectangle and a triangle, which do not meet", [](QPainter& painter) { painter.setClipRect(QRect(150, 150, 40, 40)); painter.setClipPath(TRIANGLE, Qt::IntersectClip); }, 0.0, 0.0);
    addClip("path after an empty clip", [](QPainter& painter) { painter.setClipRect(QRectF(0, 0, 0, 0)); painter.setClipPath(TRIANGLE, Qt::IntersectClip); }, 0.0, 0.0);
    // The bounding rectangles of the two triangles overlap, the triangles do not
    addClip("two triangles, which do not meet", [](QPainter& painter) { painter.setClipPath(TRIANGLE); painter.setClipPath(Helper::createPolygon({ QPointF(180, 180), QPointF(180, 30), QPointF(30, 180) }), Qt::IntersectClip); }, 0.0, 0.0);
    addClip("triangle outside of the device", [](QPainter& painter) { painter.setClipPath(TRIANGLE.translated(300, 0)); }, 0.0, 0.0);

    // Two circles of the radius 60, whose centers have the distance 40: 2 r^2 acos(d / 2r) - d / 2 sqrt(4 r^2 - d^2). A polygon of 600 points has
    // too many elements to be intersected with another one, one of 100 points does not.
    const double lensArea = 2.0 * 3600.0 * std::acos(40.0 / 120.0) - 20.0 * std::sqrt(4.0 * 3600.0 - 1600.0);
    for (const auto& [firstCount, secondCount] : { std::pair(600, 600), std::pair(100, 600), std::pair(600, 100), std::pair(100, 100) })
    {
        addClip(qPrintable(QString("circles of %1 and %2 points").arg(firstCount).arg(secondCount)), [=](QPainter& painter)
        {
            painter.setClipPath(Helper::createCircle(QPointF(80, 100), 60.0, firstCount));
            painter.setClipPath(Helper::createCircle(QPointF(120, 100), 60.0, secondCount), Qt::IntersectClip);
        }, lensArea, 12.0);
    }
    // Twenty circles in each other, all with many points. The last radius is 80 - 19 * 2 = 42.
    addClip("many circles", [](QPainter& painter)
    {
        for (int i = 0; i < 20; ++i)
        {
            painter.setClipPath(Helper::createCircle(QPointF(100, 100), 80.0 - 2.0 * i, 600), i == 0 ? Qt::ReplaceClip : Qt::IntersectClip);
        }
    }, M_PI * 42.0 * 42.0, 5.0);

    // The part of a line of the width 20 inside of the triangle x > 20, y > 20, x + y < 200: the columns from 20 to 200 - y, for y from 46 to 66 their mean
    // is 200 - 56 - 20 = 124. The rows from 64 are in another tile of the clip (64 x 64 pixels) than the center of the line.
    auto addLine = [](const char* name, QPen pen, QTransform matrix)
    {
        QTest::newRow(qPrintable(QString("clip of a line, %1").arg(name))) << PaintFunction([=](QPainter& painter)
        {
            painter.setClipPath(TRIANGLE);
            painter.setTransform(matrix);
            painter.setPen(pen);
            const QLineF line = matrix.inverted().map(QLineF(0, 56, 200, 56));
            painter.drawLine(line);
            painter.drawLine(line);
        }) << 124.0 * 20.0 << 3.0;
    };
    addLine("in the user space", Helper::createPen(2.0), QTransform::fromScale(10, 10));
    addLine("cosmetic", []() { QPen pen = Helper::createPen(20.0); pen.setCosmetic(true); return pen; }(), QTransform::fromScale(0.01, 0.01));

    // The coordinates of the rectangle in pixels are not numbers (infinity - infinity) in the direction x, y or in both. Nothing can be expected of it, but
    // the clip holds, and the next object is right.
    for (const auto& [name, matrix] : { std::pair("x", QTransform(1e200, 0, 1e200, 1e-119, 100, 100)), std::pair("y", QTransform(1e-119, 1e200, 0, 1e200, 100, 100)), std::pair("x and y", QTransform(1e200, 1e200, -1e200, 1e200, 0, 0)) })
    {
        QTest::newRow(qPrintable(QString("clip of infinite coordinates, %1").arg(name))) << PaintFunction([matrix](QPainter& painter)
        {
            painter.setClipPath(TRIANGLE);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            painter.setTransform(matrix);
            painter.drawPath(Helper::createPolygon({ QPointF(-1e120, -1e120), QPointF(1e120, -1e120), QPointF(1e120, 1e120), QPointF(-1e120, 1e120) }));
            painter.resetTransform();
            painter.drawRect(QRect(0, 0, 200, 200));
        }) << 12800.0 << 2.0;
    }

    // The half of the angle at (60, 120) has the tangent 5 / 50, so the miter ends 5 / sin(5.71) = 50.25 to the right of it, in another tile. Its
    // part under the clip x + y < 200 ends at x = 80.
    QPen miterPen = Helper::createPen(10.0, Qt::FlatCap, Qt::MiterJoin);
    miterPen.setMiterLimit(20.0);
    QPolygonF clippedShape;
    const double sine = 5.0 / std::hypot(5.0, 50.0);
    const double cosine = 50.0 / std::hypot(5.0, 50.0);
    // The outline: the butt ends of both lines, the miter and the inner corner
    clippedShape << QPointF(10, 115) + 5.0 * QPointF(sine, -cosine) << QPointF(60 + 5.0 / sine, 120) << QPointF(10, 125) + 5.0 * QPointF(sine, cosine) << QPointF(10, 125) - 5.0 * QPointF(sine, cosine) << QPointF(60 - 5.0 / sine, 120) << QPointF(10, 115) - 5.0 * QPointF(sine, -cosine);
    QPainterPath expectedShape = Helper::createPolygon(clippedShape).intersected(TRIANGLE);
    double expectedArea = 0.0;
    for (const QPolygonF& polygon : expectedShape.toSubpathPolygons())
    {
        double area = 0.0;
        for (int i = 0; i + 1 < polygon.size(); ++i)
        {
            area += 0.5 * (polygon[i].x() * polygon[i + 1].y() - polygon[i + 1].x() * polygon[i].y());
        }
        expectedArea += std::abs(area);
    }
    QTest::newRow("clip of a miter") << PaintFunction([=](QPainter& painter)
    {
        painter.setClipPath(TRIANGLE);
        painter.setPen(miterPen);
        painter.drawPolyline(QPolygonF({ QPointF(10, 115), QPointF(60, 120), QPointF(10, 125) }));
    }) << expectedArea << 3.0;
}

void BlendPaintEngineTest::coveredArea()
{
    QFETCH(PaintFunction, paint);
    QFETCH(double, area);
    QFETCH(double, tolerance);

    for (const bool isMultithreaded : { false, true })
    {
        const double ink = Helper::getInk(Helper::draw(paint, isMultithreaded));
        QVERIFY2(std::abs(ink - area) <= tolerance + 1e-6, qPrintable(QString("The area is %1, expected %2").arg(ink).arg(area)));
    }
}

void BlendPaintEngineTest::linearGradient()
{
    // From red through green (at 0.25) to the transparent blue, along the diagonal from (50, 50) to (150, 150). The position of a point is
    // its projection to the diagonal, the pixel (x, y) has its center in x + 0.5, y + 0.5.
    QLinearGradient gradient(50, 50, 150, 150);
    gradient.setColorAt(0.0, Qt::red);
    gradient.setColorAt(0.25, QColor(0, 255, 0));
    gradient.setColorAt(1.0, QColor(0, 255, 0, 0));
    const QImage image = Helper::draw([&](QPainter& painter) { painter.fillRect(QRect(0, 0, 200, 200), gradient); });

    for (const QPoint point : { QPoint(10, 10), QPoint(60, 60), QPoint(100, 30), QPoint(80, 80), QPoint(130, 90), QPoint(190, 190) })
    {
        const double position = qBound(0.0, (point.x() + 0.5 + point.y() + 0.5 - 100.0) / 200.0, 1.0);
        const double green = qMin(position / 0.25, 1.0);
        const double alpha = position < 0.25 ? 1.0 : 1.0 - (position - 0.25) / 0.75;
        // Over the white background
        QVERIFY(Helper::isColor(image, point.x(), point.y(), (1.0 - green) * alpha + 1.0 - alpha, green * alpha + 1.0 - alpha, 1.0 - alpha, 0.015));
    }
}

void BlendPaintEngineTest::radialGradient()
{
    // The circles go from the focal one (center (80, 100), radius 10) to the circle with the center (100, 100) and the radius 60. The one of the position
    // t has the center 80 + 20 t and the radius 10 + 50 t: on the row of the centers, its right point is 90 + 70 t and its left one 70 - 30 t.
    QRadialGradient gradient(QPointF(100, 100), 60, QPointF(80, 100), 10);
    gradient.setColorAt(0.0, Qt::black);
    gradient.setColorAt(1.0, Qt::white);
    const QImage image = Helper::draw([&](QPainter& painter) { painter.fillRect(QRect(0, 0, 200, 200), gradient); });

    for (const int x : { 91, 100, 125, 150 })
    {
        const double gray = (x + 0.5 - 90.0) / 70.0;
        QVERIFY(Helper::isColor(image, x, 100, gray, gray, gray, 0.015));
    }
    for (const int x : { 45, 55, 68 })
    {
        const double gray = (70.0 - x - 0.5) / 30.0;
        QVERIFY(Helper::isColor(image, x, 100, gray, gray, gray, 0.02));
    }
    QVERIFY(Helper::isColor(image, 190, 100, 1.0, 1.0, 1.0, 0.005));

    // From the point (80, 100): the center 80 + 20 t and the radius 60 t, so the right point is 80 + 80 t and the left one 80 - 40 t. (QPainter draws a
    // gradient with a focal radius by itself, this one is drawn by the engine.)
    QRadialGradient pointGradient(QPointF(100, 100), 60, QPointF(80, 100));
    pointGradient.setColorAt(0.0, Qt::black);
    pointGradient.setColorAt(1.0, Qt::white);
    const QImage pointImage = Helper::draw([&](QPainter& painter) { painter.fillRect(QRect(0, 0, 200, 200), pointGradient); });
    for (const int x : { 45, 60, 75, 85, 100, 125, 150 })
    {
        const double gray = x < 80 ? (80.0 - x - 0.5) / 40.0 : (x + 0.5 - 80.0) / 80.0;
        QVERIFY(Helper::isColor(pointImage, x, 100, gray, gray, gray, 0.02));
    }
}

void BlendPaintEngineTest::images()
{
    // Two pixels, red and blue with the alpha 0.5, each of them is enlarged to 50 x 50. The colors are read in the centers of the pixels.
    for (const QImage::Format format : { QImage::Format_ARGB32, QImage::Format_ARGB32_Premultiplied })
    {
        QImage source(2, 1, QImage::Format_ARGB32);
        source.setPixel(0, 0, qRgba(255, 0, 0, 255));
        source.setPixel(1, 0, qRgba(0, 0, 255, 128));
        source.convertTo(format);
        const QPixmap pixmap = QPixmap::fromImage(source);

        const QImage image = Helper::draw([&](QPainter& painter)
        {
            painter.drawImage(QRectF(20, 20, 100, 50), source);
            painter.drawPixmap(QRectF(20, 100, 100, 50), pixmap, QRectF(pixmap.rect()));
            // Outside of the clip
            painter.setClipRect(QRect(0, 0, 200, 150));
            painter.drawImage(QRectF(20, 160, 100, 30), source);
        });
        for (const int y : { 45, 125 })
        {
            QVERIFY(Helper::isColor(image, 45, y, 1.0, 0.0, 0.0, 0.03));
            QVERIFY(Helper::isColor(image, 95, y, 0.5, 0.5, 1.0, 0.03));
            QVERIFY(Helper::isColor(image, 18, y, 1.0, 1.0, 1.0, 0.0));
            QVERIFY(Helper::isColor(image, 121, y, 1.0, 1.0, 1.0, 0.0));
        }
        QVERIFY(Helper::isColor(image, 45, 175, 1.0, 1.0, 1.0, 0.0));
    }
}

void BlendPaintEngineTest::imageSourceRectangle()
{
    // Six pixels: red, green, blue, black, white, red. A part of the image is stretched to the rectangle from 20 to 140: the pixel i has its center in
    // 20 + (i + 0.5 - left) * 120 / width.
    QImage source(6, 1, QImage::Format_ARGB32_Premultiplied);
    const QRgb colors[] = { qRgb(255, 0, 0), qRgb(0, 255, 0), qRgb(0, 0, 255), qRgb(0, 0, 0), qRgb(255, 255, 255), qRgb(255, 0, 0) };
    for (int i = 0; i < 6; ++i)
    {
        source.setPixel(i, 0, colors[i]);
    }

    for (const auto& [left, width] : { std::pair(1.0, 3.0), std::pair(0.5, 3.0), std::pair(1.25, 2.5), std::pair(2.25, 0.5) })
    {
        const QImage image = Helper::draw([&](QPainter& painter) { painter.drawImage(QRectF(20, 20, 120, 50), source, QRectF(left, 0, width, 1)); });
        int testedCount = 0;
        for (int i = 0; i < 6; ++i)
        {
            const double center = 20.0 + (i + 0.5 - left) * 120.0 / width;
            if (center >= 21.0 && center <= 139.0)
            {
                ++testedCount;
                QVERIFY(Helper::isColor(image, int(center), 45, qRed(colors[i]) / 255.0, qGreen(colors[i]) / 255.0, qBlue(colors[i]) / 255.0, 0.03));
            }
        }
        QVERIFY(testedCount > 0);
        QVERIFY(Helper::isColor(image, 18, 45, 1.0, 1.0, 1.0, 0.0));
        QVERIFY(Helper::isColor(image, 141, 45, 1.0, 1.0, 1.0, 0.0));
    }
}

void BlendPaintEngineTest::imageTooLarge()
{
    // Blend2D does not take an image with more than 65535 pixels in a row. It is left out, and the drawing goes on.
    QImage source(70000, 1, QImage::Format_ARGB32_Premultiplied);
    source.fill(Qt::red);
    const QImage image = Helper::draw([&](QPainter& painter)
    {
        painter.drawImage(QRectF(0, 0, 200, 100), source);
        painter.drawTiledPixmap(QRectF(0, 0, 200, 100), QPixmap::fromImage(source));
        painter.fillRect(QRect(0, 100, 200, 50), Qt::black);
    });
    QCOMPARE(Helper::getInk(image), 200.0 * 50.0);
}

void BlendPaintEngineTest::tiledPixmapWithAlpha()
{
    // A pixmap of 4 x 2 pixels, its left half is black with the alpha 0.5, the right one is transparent
    QImage tile(4, 2, QImage::Format_ARGB32_Premultiplied);
    tile.fill(Qt::transparent);
    for (int y = 0; y < 2; ++y)
    {
        tile.setPixelColor(0, y, QColor(0, 0, 0, 128));
        tile.setPixelColor(1, y, QColor(0, 0, 0, 128));
    }
    const QPixmap pixmap = QPixmap::fromImage(tile);
    const QImage image = Helper::draw([&](QPainter& painter)
    {
        painter.drawTiledPixmap(QRectF(10, 10, 80, 40), pixmap);
        painter.setClipRect(QRect(0, 0, 100, 100));
        painter.drawTiledPixmap(QRectF(110, 110, 80, 40), pixmap);
    });
    for (int x = 10; x < 90; ++x)
    {
        const double gray = (x - 10) % 4 < 2 ? 1.0 - 128.0 / 255.0 : 1.0;
        QVERIFY(Helper::isColor(image, x, 20, gray, gray, gray, 0.005));
    }
    // A half of the pixels has the half of black
    QVERIFY(std::abs(Helper::getInk(image) - 0.5 * 3200.0 * 128.0 / 255.0) < 8.0);
}

void BlendPaintEngineTest::text()
{
    // The text has the shape of its outline, and the color of the pen
    const int fontId = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
    QVERIFY(fontId >= 0);
    QFont font(QFontDatabase::applicationFontFamilies(fontId).front());
    font.setPixelSize(60);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setStyleStrategy(QFont::NoFontMerging);

    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    path.addText(QPointF(20, 100), font, "HELP");
    const double outlineInk = Helper::getInk(Helper::draw([&](QPainter& painter) { painter.fillPath(path, Qt::black); }));
    QVERIFY(outlineInk > 1000.0);

    for (const bool isMultithreaded : { false, true })
    {
        const QImage image = Helper::draw([&](QPainter& painter) { painter.setFont(font); painter.setPen(Qt::black); painter.setBrush(Qt::red); painter.drawText(QPointF(20, 100), "HELP"); }, isMultithreaded);
        const double ink = Helper::getInk(image);
        QVERIFY2(std::abs(ink - outlineInk) < 0.02 * outlineInk, qPrintable(QString("%1, expected %2").arg(ink).arg(outlineInk)));
        // The left stem of H, its width is about 5 pixels
        const QRectF letterRect = path.boundingRect();
        QVERIFY(Helper::isColor(image, int(letterRect.left()) + 2, int(letterRect.center().y()) + 10, 0.0, 0.0, 0.0, 0.0));
    }
}

QTEST_MAIN(BlendPaintEngineTest)

#include "tst_blendpaintenginetest.moc"
