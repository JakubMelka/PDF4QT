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

// Tests of the classes, which paint shadings: the break points of the functions, the stops of the colors
// (PDFShadingColors), the gradient of axial and radial shadings (PDFShadingGradient) with its painter, the rasterizer
// of triangles and PDFMesh.
//
// The expected colors are computed in the tests from the definition of the shading: the parameter of a point
// (PDFShadingGeometry has its own tests in tst_colorsandshadingstest.cpp) is the input of the color function. The
// smoothed pixels are compared with the average of many points of the pixel.

#include <QtTest>

#include "pdfblpainter.h"
#include "pdfcolorconvertor.h"
#include "pdfexecutionpolicy.h"
#include "pdffunction.h"
#include "pdfmeshrasterizer.h"
#include "pdfpattern.h"
#include "pdfshadingcolors.h"
#include "pdfshadinggeometry.h"
#include "pdfshadinggradient.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QPicture>
#include <QScopeGuard>
#include <QSvgGenerator>
#include <QSvgRenderer>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <random>

using namespace pdf;

/// Pictures and the reference colors (static members only)
class ShadingGradientTestHelper
{
public:
    ShadingGradientTestHelper() = delete;

    using Color = std::array<float, 3>;
    using ColorFunction = std::function<Color(double parameter)>;

    static constexpr float TOLERANCE = 0.5f / 255.0f;

    static PDFShadingColors createColors(const ColorFunction& function, std::vector<PDFFunction::BreakPoint> breakPoints = { }, bool isSmooth = true)
    {
        auto getColor = [&function](PDFReal parameter, float* color)
        {
            const Color value = function(parameter);
            std::copy(value.cbegin(), value.cend(), color);
        };
        return PDFShadingColors::create(3, getColor, std::move(breakPoints), isSmooth ? PDFShadingColors::Smoothness::Smooth : PDFShadingColors::Smoothness::Unknown, TOLERANCE);
    }

    static Color getColor(const PDFShadingColors& colors, double parameter)
    {
        Color color = { };
        colors.getColor(parameter, color.data());
        return color;
    }

    static float getDifference(const Color& left, const Color& right)
    {
        return std::max({ std::abs(left[0] - right[0]), std::abs(left[1] - right[1]), std::abs(left[2] - right[2]) });
    }

    static Color toColor(QRgb pixel) { return { qRed(pixel) / 255.0f, qGreen(pixel) / 255.0f, qBlue(pixel) / 255.0f }; }

    static QImage createImage(int width, int height, QColor color)
    {
        QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
        image.fill(color);
        return image;
    }

    /// Red at the start, blue at the end, and the green component isn't linear
    static Color getSmoothColor(double s) { return { float(1.0 - s), float(0.5 * s * s), float(s) }; }

    /// Three parts with jumps of the color, in the parameters 0.35 and 0.6
    static Color getJumpingColor(double s)
    {
        if (s < 0.35)
        {
            return { 1.0f, float(s), 0.0f };
        }
        return s < 0.6 ? Color{ 0.0f, 0.2f, 1.0f } : Color{ float(s), 1.0f, 0.3f };
    }

    static std::vector<PDFFunction::BreakPoint> getJumps() { return { { 0.35, true }, { 0.6, true } }; }

    /// Geometries of all kinds in the area 200 x 200
    static std::vector<PDFShadingGeometry> getGeometries(bool extendStart, bool extendEnd)
    {
        return { PDFShadingGeometry::createAxial(QPointF(30, 40), QPointF(150, 110), extendStart, extendEnd),
                 PDFShadingGeometry::createRadial(QPointF(100, 100), 15, QPointF(100, 100), 80, extendStart, extendEnd),    // Common center
                 PDFShadingGeometry::createRadial(QPointF(90, 100), 70, QPointF(110, 95), 12, extendStart, extendEnd),      // One circle in another one, smaller end
                 PDFShadingGeometry::createRadial(QPointF(60, 90), 10, QPointF(130, 120), 35, extendStart, extendEnd),      // A cone
                 PDFShadingGeometry::createRadial(QPointF(130, 120), 35, QPointF(60, 90), 0, extendStart, extendEnd),       // A cone, which ends in its apex
                 PDFShadingGeometry::createRadial(QPointF(80, 90), 40, QPointF(120, 105), 40, extendStart, extendEnd),      // Equal radii, the circles intersect
                 PDFShadingGeometry::createRadial(QPointF(60, 100), 0, QPointF(100, 100), 40, extendStart, extendEnd) };    // Circles with a common point
    }

    /// Compares the picture with the gradient painted over the background. Returns
    /// the first difference, or an empty text.
    static QByteArray compare(const QImage& image, const PDFShadingGeometry& geometry, const ColorFunction& function, const QTransform& matrix, Color background,
                              float tolerance, float smoothedTolerance)
    {
        const QTransform inverted = matrix.inverted();
        auto getReference = [&](double x, double y)
        {
            const PDFReal parameter = geometry.getParameter(inverted.map(QPointF(x, y)));
            return PDFShadingGeometry::isPainted(parameter) ? function(parameter) : background;
        };

        int smoothCount = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const Color color = toColor(image.pixel(x, y));
                const Color center = getReference(x + 0.5, y + 0.5);

                bool isSmooth = true;
                for (int i = 0; i < 25 && isSmooth; ++i)
                {
                    isSmooth = getDifference(center, getReference(x - 0.75 + (i % 5) * 0.625, y - 0.75 + (i / 5) * 0.625)) < 0.04f;
                }

                Color expected = center;
                if (!isSmooth)
                {
                    constexpr int SAMPLES = 8;
                    expected = { };
                    for (int i = 0; i < SAMPLES * SAMPLES; ++i)
                    {
                        const Color sample = getReference(x + (i % SAMPLES + 0.5) / SAMPLES, y + (i / SAMPLES + 0.5) / SAMPLES);
                        for (size_t j = 0; j < sample.size(); ++j)
                        {
                            expected[j] += sample[j] / (SAMPLES * SAMPLES);
                        }
                    }
                }
                smoothCount += isSmooth ? 1 : 0;

                // A part of the shading, which contains the middle of no pixel in the neighborhood (the apex of a cone), doesn't have to be painted
                bool isThin = !isSmooth;
                for (const QPointF& offset : { QPointF(0, 0), QPointF(-1, 0), QPointF(1, 0), QPointF(0, -1), QPointF(0, 1) })
                {
                    isThin = isThin && !PDFShadingGeometry::isPainted(geometry.getParameter(inverted.map(QPointF(x + 0.5, y + 0.5) + offset)));
                }
                if (isThin && getDifference(color, background) <= smoothedTolerance)
                {
                    continue;
                }

                if (getDifference(color, expected) > (isSmooth ? tolerance : smoothedTolerance))
                {
                    auto toText = [](const Color& value) { return QByteArray::number(value[0], 'f', 3) + " " + QByteArray::number(value[1], 'f', 3) + " " + QByteArray::number(value[2], 'f', 3); };
                    return "pixel " + QByteArray::number(x) + " " + QByteArray::number(y) + (isSmooth ? "" : " (smoothed)") + " is " + toText(color) + ", expected " + toText(expected);
                }
            }
        }
        return smoothCount > image.width() * image.height() / 4 ? QByteArray() : QByteArray("there are only few pixels to compare");
    }

    /// Paints the mesh to the picture by QPainter
    static QImage paint(const PDFMesh& mesh, int width, int height, const QTransform& matrix, double alpha, QColor paper = Qt::white)
    {
        QImage image = createImage(width, height, paper);
        QPainter painter(&image);
        painter.setWorldTransform(matrix);
        mesh.paint(&painter, alpha);
        painter.end();
        return image;
    }

    static PDFMesh createGradientMesh(const PDFShadingGeometry& geometry, const PDFShadingColors& colors, const QTransform& matrix, const QRectF& area)
    {
        PDFMesh mesh;
        mesh.setArea(area);
        mesh.setGradient(PDFShadingGradient(geometry, colors, matrix, area));
        return mesh;
    }

    /// Exponential function of one variable with one output
    static PDFFunctionPtr createExponential(double domainStart, double domainEnd)
    {
        return std::make_shared<PDFExponentialFunction>(1, 1, std::vector<PDFReal>{ domainStart, domainEnd }, std::vector<PDFReal>(), std::vector<PDFReal>{ 0.0 }, std::vector<PDFReal>{ 1.0 }, 1.0);
    }
};

using Helper = ShadingGradientTestHelper;

class ShadingGradientTest : public QObject
{
    Q_OBJECT

private slots:
    void breakPoints();
    void breakPointsLimit();

    void colorsLinear();
    void colorsCurved();
    void colorsJump();
    void colorsUnknownJump();
    void colorsTable();
    void colorsStartAndEnd();
    void colorsNoise();

    void sampledFunctionEncode();
    void meshBackgroundWithoutColor();
    void painterColors_data();
    void painterColors();
    void painterZoom();
    void painterTable();
    void strips();
    void stripsWithGap();
    void stripsLimit();
    void shapes_data();
    void shapes();
    void triangles();
    void convertColors();
    void emptyGradient();

    void rasterizerCoverage();
    void rasterizerOrder();
    void rasterizerInvalidPoints();

    void meshTransform();
    void meshThreads();
    void meshBoundingPath();
    void meshArea();
    void meshVectorFileWithOpacity();
    void meshVectorFileSize();
    void meshPrinterResolution();
    void meshNothingToPaint();
    void meshMemory();
    void meshShapesOfTriangles();
    void meshConvertColors();
    void meshBlend2D();
};

void ShadingGradientTest::breakPoints()
{
    using BreakPoints = std::vector<PDFFunction::BreakPoint>;
    auto get = [](const PDFFunction& function, double start, double end)
    {
        BreakPoints points;
        const bool isKnown = function.addBreakPoints(start, end, 100, points);
        std::sort(points.begin(), points.end(), [](const PDFFunction::BreakPoint& left, const PDFFunction::BreakPoint& right) { return left.x < right.x; });
        QByteArray text = isKnown ? "" : "unknown";
        for (const PDFFunction::BreakPoint& point : points)
        {
            text += (point.isJump ? "J" : "K") + QByteArray::number(point.x, 'g', 6) + " ";
        }
        return text.trimmed();
    };

    QCOMPARE(get(PDFIdentityFunction(), 0, 1), QByteArray());

    // The input is clipped to the domain, so the slope changes at its ends (7.10.1)
    QCOMPARE(get(*Helper::createExponential(0.2, 0.7), 0, 1), QByteArray("K0.2 K0.7"));
    QCOMPARE(get(*Helper::createExponential(0, 1), 0, 1), QByteArray());

    // Five samples of a function with the domain [0 2]: they are in 0, 0.5, 1, 1.5 and 2. An
    // encoding [4 0] is the same in the opposite direction, [1 3] has the samples 1, 2 and 3 in 0, 1 and 2.
    // x^2 is monotone only on each side of zero, the other functions are monotone in their domain
    auto createPower = [](PDFReal start, PDFReal end, PDFReal exponent) { return PDFExponentialFunction(1, 1, { start, end }, { }, { 0 }, { 1 }, exponent); };
    QCOMPARE(get(createPower(-1, 1, 2), -0.75, 0.75), QByteArray("K0"));
    QCOMPARE(get(createPower(-1, 1, 1), -0.75, 0.75), QByteArray());
    QCOMPARE(get(createPower(-1, -0.25, 2), -0.75, 0.75), QByteArray("K-0.25"));
    QCOMPARE(get(createPower(0.25, 1, 2), -0.75, 0.75), QByteArray("K0.25"));
    std::vector<PDFFunction::BreakPoint> full(10);
    QVERIFY(!createPower(-1, 1, 2).addBreakPoints(-0.75, 0.75, full.size(), full));
    QCOMPARE(full.size(), size_t(10));

    auto createSampled = [](std::vector<PDFReal> encode) { return PDFSampledFunction(1, 1, { 0, 2 }, { 0, 1 }, { 5 }, { 0, 1, 0, 1, 0 }, std::move(encode), { 0, 1 }, 1.0, 1); };
    QCOMPARE(get(createSampled({ 0, 4 }), -1, 3), QByteArray("K0 K0.5 K1 K1.5 K2"));
    QCOMPARE(get(createSampled({ 0, 4 }), 0.6, 1.5), QByteArray("K1"));
    QCOMPARE(get(createSampled({ 4, 0 }), 0, 2), QByteArray("K0.5 K1 K1.5"));
    QCOMPARE(get(createSampled({ 1, 3 }), 0, 2), QByteArray("K1"));
    QCOMPARE(get(createSampled({ 2, 2 }), 0, 2), QByteArray());

    // A function of two variables has no break points of one variable
    const PDFSampledFunction surface(2, 1, { 0, 1, 0, 1 }, { 0, 1 }, { 2, 2 }, { 0, 1, 0, 1 }, { 0, 1, 0, 1 }, { 0, 1 }, 1.0, 1);
    QCOMPARE(get(surface, 0, 1), QByteArray("unknown"));

    // 7.10.4: the parts [0 0.4], [0.4 0.4] and [0.4 1]. The first one has the input from 1 to 0 of a function with the domain from 0.5, so
    // its break point 0.5 is in 0.2. The last one has a constant input, so there is no break point in it.
    const PDFFunctionPtr partial = Helper::createExponential(0.5, 2.0);
    const PDFStitchingFunction stitching(1, 1, { 0, 1 }, { }, { PDFStitchingFunction::PartialFunction(partial, 0, 0.4, 1, 0),
                                                                PDFStitchingFunction::PartialFunction(partial, 0.4, 0.4, 0, 1),
                                                                PDFStitchingFunction::PartialFunction(partial, 0.4, 1, 0.7, 0.7) });
    QCOMPARE(get(stitching, 0.1, 0.9), QByteArray("K0.2 J0.4 J0.4"));
    QCOMPARE(get(stitching, 0.25, 0.35), QByteArray());
    QCOMPARE(get(stitching, 0.1, 0.4), QByteArray("K0.2"));
    QVERIFY(get(stitching, -1, 2).startsWith("J0 "));

    // A partial function, which isn't known
    class UnknownFunction : public PDFFunction
    {
    public:
        UnknownFunction() : PDFFunction(1, 1, { 0, 1 }, { }) { }
        virtual FunctionResult apply(const_iterator, const_iterator, iterator, iterator) const override { return true; }
    };
    const PDFStitchingFunction unknown(1, 1, { 0, 1 }, { }, { PDFStitchingFunction::PartialFunction(std::make_shared<UnknownFunction>(), 0, 1, 0, 1) });
    QCOMPARE(get(unknown, 0, 1), QByteArray("unknown"));
}

void ShadingGradientTest::breakPointsLimit()
{
    // The number of break points is limited in each place, where they are added
    std::vector<PDFStitchingFunction::PartialFunction> parts;
    for (int i = 0; i < 10; ++i)
    {
        parts.emplace_back(Helper::createExponential(0.25, 0.75), i / 10.0, (i + 1) / 10.0, 0, 1);
    }
    const PDFStitchingFunction stitching(1, 1, { 0, 1 }, { }, std::move(parts));
    const PDFSampledFunction sampled(1, 1, { 0, 1 }, { 0, 1 }, { 5 }, { 0, 1, 0, 1, 0 }, { 0, 4 }, { 0, 1 }, 1.0, 1);

    // The array contains points of other functions, and it is full, or it has a place for one more point
    for (const size_t count : { 99, 100 })
    {
        std::vector<PDFFunction::BreakPoint> points(count);
        QVERIFY(!sampled.addBreakPoints(-1, 2, 100, points));
        QCOMPARE(points.size(), size_t(100));
        points.resize(count);
        QVERIFY(!sampled.addBreakPoints(0.1, 0.9, 100, points));
    }

    // A function with an empty domain has a single value, it isn't handled here
    std::vector<PDFFunction::BreakPoint> emptyPoints;
    QVERIFY(!PDFSampledFunction(1, 1, { 1, 1 }, { 0, 1 }, { 2 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, 1.0, 1).addBreakPoints(0, 2, 100, emptyPoints));

    const PDFFunctionPtr exponential = Helper::createExponential(0.25, 0.75);
    for (const PDFFunction* function : std::initializer_list<const PDFFunction*>{ &stitching, &sampled, exponential.get() })
    {
        std::vector<PDFFunction::BreakPoint> all;
        QVERIFY(function->addBreakPoints(-1, 2, 1000, all));
        QVERIFY(all.size() >= 2);
        for (size_t count = 0; count < all.size(); ++count)
        {
            std::vector<PDFFunction::BreakPoint> points;
            QVERIFY(!function->addBreakPoints(-1, 2, count, points));
            QVERIFY(points.size() <= count);
        }
    }
}

void ShadingGradientTest::colorsLinear()
{
    // Linear colors need only few stops. The variation is the change of the component, which changes most.
    const PDFShadingColors colors = Helper::createColors([](double s) { return Helper::Color{ float(0.8 - 0.6 * s), 0.25f, float(0.4 * s) }; });
    QCOMPARE(colors.getComponentCount(), size_t(3));
    QVERIFY(colors.getStopCount() <= 10);
    QCOMPARE(colors.getStopParameter(0), 0.0);
    QCOMPARE(colors.getStopParameter(colors.getStopCount() - 1), 1.0);
    QVERIFY(std::abs(colors.getStopColor(0)[0] - 0.8f) < 1e-6f);
    QVERIFY(colors.getJumps().empty());
    QVERIFY(std::abs(colors.getTotalVariation() - 0.6) < 1e-5);
    for (const double s : { 0.0, 0.123, 0.5, 0.99, 1.0 })
    {
        const Helper::Color expected = { float(0.8 - 0.6 * s), 0.25f, float(0.4 * s) };
        QVERIFY(Helper::getDifference(Helper::getColor(colors, s), expected) < 1e-5f);
        QVERIFY(std::abs(colors.getVariation(s) - 0.6 * s) < 1e-5);
        QVERIFY(std::abs(colors.getParameter(0.6 * s) - s) < 1e-4);
    }

    // The colors of the start and of the end are used out of the range, and also for a value, which isn't a number
    QCOMPARE(Helper::getColor(colors, -3.0), Helper::getColor(colors, 0.0));
    QCOMPARE(Helper::getColor(colors, 7.0), Helper::getColor(colors, 1.0));
    QCOMPARE(Helper::getColor(colors, std::numeric_limits<double>::quiet_NaN()), Helper::getColor(colors, 0.0));
    QCOMPARE(colors.getParameter(-1.0), 0.0);
    QCOMPARE(colors.getParameter(5.0), 1.0);

    // Colors of another color space with one component
    const PDFShadingColors gray = PDFShadingColors::create(1, [](PDFReal s, float* color) { color[0] = float(s); }, { }, PDFShadingColors::Smoothness::Smooth, 0.01f);
    float value = 0.0f;
    gray.getColor(0.3, &value);
    QCOMPARE(gray.getComponentCount(), size_t(1));
    QVERIFY(std::abs(value - 0.3f) < 1e-6f);

    QVERIFY(PDFShadingColors().isEmpty());
    QCOMPARE(PDFShadingColors().getTotalVariation(), 0.0);
}

void ShadingGradientTest::colorsCurved()
{
    // The error of the piecewise linear function is about the tolerance. The variation of a function, which goes
    // up and down, is the sum of both changes.
    const std::vector<Helper::ColorFunction> functions =
    {
        [](double s) { return Helper::Color{ float(std::pow(s, 40.0)), 0.0f, 1.0f }; },
        [](double s) { return Helper::Color{ float(std::sqrt(s)), float(1.0 - s * s * s), 0.5f }; },
        [](double s) { return Helper::Color{ float(0.5 + 0.5 * std::sin(30.0 * s)), 0.0f, 0.0f }; }
    };
    for (size_t i = 0; i < functions.size(); ++i)
    {
        const PDFShadingColors colors = Helper::createColors(functions[i]);
        QVERIFY(colors.getStopCount() < 400);
        for (int j = 0; j <= 5000; ++j)
        {
            const double s = j / 5000.0;
            const float difference = Helper::getDifference(Helper::getColor(colors, s), functions[i](s));
            QVERIFY2(difference < 2.0f * Helper::TOLERANCE, qPrintable(QString("%1: %2 has the error %3").arg(i).arg(s).arg(difference)));
        }
    }

    // sin(30 s) has 9 whole changes from -1 to 1 up to s = 19 pi / 60 = 0.9948, and it starts in 0: 0.5 + 9 + the rest 0.5 + 0.5 sin(30)
    const PDFShadingColors waves = Helper::createColors(functions[2]);
    QVERIFY(std::abs(waves.getTotalVariation() - (0.5 + 9.0 + 0.5 * (1.0 + std::sin(30.0)))) < 0.03);
}

void ShadingGradientTest::colorsJump()
{
    // Known jumps have no error in their place, colors on both sides are exact
    const PDFShadingColors colors = Helper::createColors(Helper::getJumpingColor, Helper::getJumps());
    const std::vector<PDFFunction::BreakPoint> jumps = colors.getJumps();
    QCOMPARE(jumps.size(), size_t(2));
    QCOMPARE(jumps[0].x, 0.35);
    QCOMPARE(jumps[1].x, 0.6);
    QVERIFY(jumps[0].isJump);
    for (const double s : { 0.35 - 1e-7, 0.35 + 1e-7, 0.6 - 1e-7, 0.6 + 1e-7, 0.2, 0.5, 0.9 })
    {
        QVERIFY(Helper::getDifference(Helper::getColor(colors, s), Helper::getJumpingColor(s)) < 1e-4f);
    }

    // The variation: 0.35 for the green component, the jump (1, 0.35, 0) to (0, 0.2, 1), nothing, the jump to (0.6, 1, 0.3), 0.4
    QVERIFY(std::abs(colors.getTotalVariation() - (0.35 + 1.0 + 0.8 + 0.4)) < 1e-4);
    QVERIFY(std::abs(colors.getVariation(0.35 - 1e-9) - 0.35) < 1e-4);
    QVERIFY(std::abs(colors.getVariation(0.35 + 1e-9) - 1.35) < 1e-4);
    QCOMPARE(colors.getParameter(0.8), 0.35);
    QCOMPARE(colors.getParameter(2.0), 0.6);

    // A break point, which is no jump, doesn't add two stops, the points out of the range and too close ones are ignored
    const PDFShadingColors smooth = Helper::createColors(Helper::getSmoothColor, { { 0.5, true }, { 0.5 + 1e-12, false }, { 0.7, false }, { -2.0, true }, { 3.0, true }, { 1.0 - 1e-12, true } });
    QVERIFY(smooth.getJumps().empty());
    QCOMPARE(smooth.getStopParameter(smooth.getStopCount() - 1), 1.0);
    for (size_t i = 1; i < smooth.getStopCount(); ++i)
    {
        QVERIFY(smooth.getStopParameter(i - 1) < smooth.getStopParameter(i));
    }

    // Two close points, only one of them is a jump: it must not be lost
    // (and two close points without a jump don't make one)
    QVERIFY(Helper::createColors(Helper::getSmoothColor, { { 0.4, false }, { 0.4 + 1e-12, false } }).getJumps().empty());
    const PDFShadingColors close = Helper::createColors(Helper::getJumpingColor, { { 0.35 - 1e-12, false }, { 0.35, true }, { 0.6, true } });
    QCOMPARE(close.getJumps().size(), size_t(2));
    QVERIFY(std::abs(close.getJumps().front().x - 0.35) < 1e-11);
}

void ShadingGradientTest::colorsUnknownJump()
{
    // Nothing is known about the function, so the jumps are searched. A stripe wider than 1 / 256 is always found.
    const double start = 0.37712345;
    const double end = start + 1.0 / 250.0;
    const PDFShadingColors colors = Helper::createColors([&](double s) { return s > start && s < end ? Helper::Color{ 1, 0, 0 } : Helper::Color{ 0, 0, 1 }; }, { }, false);
    const std::vector<PDFFunction::BreakPoint> jumps = colors.getJumps();
    QCOMPARE(jumps.size(), size_t(2));
    QVERIFY(std::abs(jumps[0].x - start) < 1e-6);
    QVERIFY(std::abs(jumps[1].x - end) < 1e-6);
    QVERIFY(Helper::getDifference(Helper::getColor(colors, 0.5 * (start + end)), { 1, 0, 0 }) < 1e-6f);
    QVERIFY(Helper::getDifference(Helper::getColor(colors, start - 1e-6), { 0, 0, 1 }) < 1e-6f);
    QVERIFY(colors.getStopCount() < 400);
}

void ShadingGradientTest::colorsTable()
{
    // A table with 33 samples (as ICC profiles have them) is linear between the samples. Only one of them, on any place, has another color.
    for (int peak = 1; peak < 32; ++peak)
    {
        auto getColor = [peak](PDFReal s, float* color) { color[0] = float(qMax(0.0, 1.0 - std::abs(s * 32.0 - peak))); };
        const PDFShadingColors colors = PDFShadingColors::create(1, getColor, { }, PDFShadingColors::Smoothness::Table, Helper::TOLERANCE);
        for (const double distance : { -1.5, -0.5, 0.0, 0.5, 1.5 })
        {
            const double s = (peak + distance) / 32.0;
            float color = -1.0f;
            colors.getColor(s, &color);
            QVERIFY2(std::abs(color - qMax(0.0, 1.0 - std::abs(distance))) < 0.004, qPrintable(QString("peak %1, distance %2: %3").arg(peak).arg(distance).arg(color)));
        }
    }
}

void ShadingGradientTest::colorsStartAndEnd()
{
    // The color exactly at the start and at the end can differ from the color next to it. The first (last) one is used
    // for the extension (Table 79), the other ones for the shading itself.
    auto function = [](double s) { return s <= 0.0 ? Helper::Color{ 1, 0, 0 } : (s >= 1.0 ? Helper::Color{ 0, 1, 0 } : Helper::Color{ 0, 0, float(s) }); };
    const PDFShadingColors colors = Helper::createColors(function);
    QCOMPARE(Helper::getColor(colors, 0.0), (Helper::Color{ 1, 0, 0 }));
    QCOMPARE(Helper::getColor(colors, 1.0), (Helper::Color{ 0, 1, 0 }));
    const std::vector<PDFFunction::BreakPoint> jumps = colors.getJumps();
    QCOMPARE(jumps.size(), size_t(2));
    QCOMPARE(jumps[0].x, 0.0);
    QCOMPARE(jumps[1].x, 1.0);
    for (const double s : { 1e-6, 0.5, 1.0 - 1e-6 })
    {
        QVERIFY(Helper::getDifference(Helper::getColor(colors, s), { 0, 0, float(s) }) < 1e-5f);
    }
}

void ShadingGradientTest::colorsNoise()
{
    // Hostile functions: the number of the evaluations and of the stops is limited
    std::mt19937 generator(1);
    std::uniform_real_distribution<float> distribution(0.0f, 1.0f);
    for (const PDFShadingColors::Smoothness smoothness : { PDFShadingColors::Smoothness::Smooth, PDFShadingColors::Smoothness::Table, PDFShadingColors::Smoothness::Unknown })
    {
        size_t evaluationCount = 0;
        auto getColor = [&](PDFReal, float* color)
        {
            ++evaluationCount;
            color[0] = distribution(generator);
        };
        const PDFShadingColors colors = PDFShadingColors::create(1, getColor, { }, smoothness, Helper::TOLERANCE);
        QVERIFY(colors.getStopCount() > 1000);
        QVERIFY(colors.getStopCount() < 10000);
        QVERIFY(evaluationCount < 20000);
    }

    // Many break points
    std::vector<PDFFunction::BreakPoint> breakPoints;
    for (int i = 0; i < 1000; ++i)
    {
        breakPoints.push_back({ i / 1000.0, true });
    }
    const PDFShadingColors stripes = Helper::createColors([](double s) { return int(s * 1000.0) % 2 ? Helper::Color{ 1, 1, 1 } : Helper::Color{ 0, 0, 0 }; }, breakPoints);
    for (int i = 0; i < 1000; ++i)
    {
        const float value = i % 2 ? 1.0f : 0.0f;
        QCOMPARE(Helper::getColor(stripes, (i + 0.5) / 1000.0), (Helper::Color{ value, value, value }));
    }
}

void ShadingGradientTest::sampledFunctionEncode()
{
    // 7.10.2: the encoded value is clipped to the range of the samples from 0 to Size - 1, so the function is constant out of it
    auto check = [](const PDFSampledFunction& function, std::vector<PDFReal> input, double expected)
    {
        PDFReal output = -1.0;
        QVERIFY(function.apply(input.data(), input.data() + input.size(), &output, &output + 1));
        QVERIFY2(std::abs(output - expected) < 1e-9, qPrintable(QString("%1, expected %2").arg(output).arg(expected)));
    };

    // Samples 0.2, 0.6, 1 and /Encode [-1 4]: e = 5 x - 1
    const PDFSampledFunction line(1, 1, { 0, 1 }, { 0, 1 }, { 3 }, { 0.2, 0.6, 1.0 }, { -1, 4 }, { 0, 1 }, 1.0, 1);
    for (const auto& [x, expected] : { std::pair(0.0, 0.2), std::pair(0.1, 0.2), std::pair(0.3, 0.4), std::pair(0.4, 0.6), std::pair(0.5, 0.8), std::pair(0.6, 1.0), std::pair(0.7, 1.0), std::pair(0.8, 1.0), std::pair(1.0, 1.0) })
    {
        check(line, { x }, expected);
    }

    // A single sample
    const PDFSampledFunction constant(1, 1, { 0, 1 }, { 0, 1 }, { 1 }, { 0.7 }, { 0, 1 }, { 0, 1 }, 1.0, 1);
    for (const double x : { 0.0, 0.5, 1.0 })
    {
        check(constant, { x }, 0.7);
    }

    // Two inputs, the first one changes fastest: samples f(0, 0) = 0, f(1, 0) = 0.2, f(0, 1) = 0.4, f(1, 1) = 1, /Encode [0 2 0 2]: e = 2 x
    const PDFSampledFunction surface(2, 1, { 0, 1, 0, 1 }, { 0, 1 }, { 2, 2 }, { 0, 0.2, 0.4, 1.0 }, { 0, 2, 0, 2 }, { 0, 1 }, 1.0, 1);
    check(surface, { 0.5, 0.0 }, 0.2);
    check(surface, { 0.75, 0.0 }, 0.2);
    check(surface, { 0.0, 0.8 }, 0.4);
    check(surface, { 0.75, 0.25 }, 0.6);
    check(surface, { 1.0, 1.0 }, 1.0);
}

void ShadingGradientTest::meshBackgroundWithoutColor()
{
    // A background without a valid color isn't painted
    QPainterPath background;
    background.addRect(0, 0, 20, 20);
    PDFMesh mesh;
    mesh.addTriangle({ mesh.addVertex(QPointF(0, 0)), mesh.addVertex(QPointF(10, 0)), mesh.addVertex(QPointF(0, 10)), qRgb(255, 0, 0) });
    mesh.setBackgroundPath(background);
    for (const QColor& color : { QColor(), QColor(Qt::yellow) })
    {
        mesh.setBackgroundColor(color);
        const QImage image = Helper::paint(mesh, 20, 20, QTransform(), 1.0);
        QCOMPARE(image.pixel(2, 2), qRgb(255, 0, 0));
        QCOMPARE(image.pixel(15, 15), color.isValid() ? qRgb(255, 255, 0) : qRgb(255, 255, 255));
    }
}

void ShadingGradientTest::painterColors_data()
{
    QTest::addColumn<int>("geometryIndex");
    QTest::addColumn<bool>("extendStart");
    QTest::addColumn<bool>("extendEnd");
    QTest::addColumn<bool>("isJumping");

    const std::array<const char*, 7> names = { "axial", "common center", "smaller end", "cone", "apex", "equal radii", "common point" };
    for (int i = 0; i < int(names.size()); ++i)
    {
        for (int j = 0; j < 8; ++j)
        {
            const bool extendStart = j & 1;
            const bool extendEnd = j & 2;
            const bool isJumping = j & 4;
            QTest::addRow("%s%s%s%s", names[i], extendStart ? ", extended start" : "", extendEnd ? ", extended end" : "", isJumping ? ", jumps" : "") << i << extendStart << extendEnd << isJumping;
        }
    }
}

void ShadingGradientTest::painterColors()
{
    QFETCH(int, geometryIndex);
    QFETCH(bool, extendStart);
    QFETCH(bool, extendEnd);
    QFETCH(bool, isJumping);

    // The picture is painted by parts with a rotated and skewed matrix. The background is green.
    const PDFShadingGeometry geometry = Helper::getGeometries(extendStart, extendEnd)[geometryIndex];
    const Helper::ColorFunction function = isJumping ? Helper::getJumpingColor : Helper::getSmoothColor;
    const PDFShadingColors colors = Helper::createColors(function, isJumping ? Helper::getJumps() : std::vector<PDFFunction::BreakPoint>());
    const QTransform matrix(0.9, 0.2, -0.3, 1.1, 20, -30);

    const PDFShadingGradient gradient(geometry, colors, matrix, QRectF(0, 0, 200, 200));
    for (const double scale : { 0.6, 1.7 })
    {
        const QTransform toPixels(scale, 0, 0, -scale, 0, 200 * scale);
        const int size = qRound(200 * scale);
        QImage image = Helper::createImage(size, size, Qt::green);
        const PDFShadingGradientPainter painter(gradient, toPixels, size_t(size) * size);
        for (int top = 0; top < size; top += 37)
        {
            const int height = qMin(37, size - top);
            QImage part(image.scanLine(top), size, height, image.bytesPerLine(), image.format());
            painter.paint(&part, top);
        }

        // The tolerance of the smoothed pixels: they have 16 samples, and the pixels, whose change is under 32 / 255, are not smoothed
        const QByteArray difference = Helper::compare(image, geometry, function, matrix * toPixels, { 0, 1, 0 }, 0.007f, 0.16f);
        QVERIFY2(difference.isEmpty(), ("scale " + QByteArray::number(scale) + ": " + difference).constData());
    }
}

void ShadingGradientTest::painterZoom()
{
    // The jumps are sharp in a zoom, where the table of colors is too coarse: the axis has 2 million pixels, so an item of
    // the table with 4096 colors has 488 pixels. The jump 0.35 is in the pixel 700 000.
    const PDFShadingGeometry geometry = PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(2, 0), false, false);
    const PDFShadingGradient gradient(geometry, Helper::createColors(Helper::getJumpingColor, Helper::getJumps()), QTransform(), QRectF(0, 0, 2, 2));
    for (const double jump : { 0.35, 0.6 })
    {
        // The jump is in the middle of the pixel 100
        const QTransform matrix(1e6, 0, 0, 1e6, 100.5 - 2e6 * jump, 0);
        QImage image = Helper::createImage(200, 3, Qt::white);
        PDFShadingGradientPainter(gradient, matrix, 4000000).paint(&image, 0);

        const Helper::Color left = Helper::getJumpingColor(jump - 1e-9);
        const Helper::Color right = Helper::getJumpingColor(jump + 1e-9);
        for (const int x : { 0, 50, 98, 99 })
        {
            QVERIFY2(Helper::getDifference(Helper::toColor(image.pixel(x, 1)), left) < 0.006f, qPrintable(QString::number(x)));
        }
        for (const int x : { 101, 102, 150, 199 })
        {
            QVERIFY2(Helper::getDifference(Helper::toColor(image.pixel(x, 1)), right) < 0.006f, qPrintable(QString::number(x)));
        }
        const Helper::Color middle = Helper::toColor(image.pixel(100, 1));
        for (size_t i = 0; i < middle.size(); ++i)
        {
            QVERIFY(std::abs(middle[i] - 0.5f * (left[i] + right[i])) < 0.04f);
        }
    }

    // A steep change without a jump: from 0.5 to 0.5001, it is 200 pixels in this zoom
    auto ramp = [](double s) { const float value = float(qBound(0.0, (s - 0.5) * 10000.0, 1.0)); return Helper::Color{ value, value, value }; };
    const PDFShadingGradient steep(geometry, Helper::createColors(ramp, { { 0.5, false }, { 0.5001, false } }), QTransform(), QRectF(0, 0, 2, 2));
    QImage image = Helper::createImage(200, 1, Qt::white);
    PDFShadingGradientPainter(steep, QTransform(1e6, 0, 0, 1e6, -1e6, 0), 4000000).paint(&image, 0);
    for (int x = 0; x < 200; ++x)
    {
        const float expected = (x + 0.5f) / 200.0f;
        QVERIFY(Helper::getDifference(Helper::toColor(image.pixel(x, 0)), { expected, expected, expected }) < 0.012f);
    }
}

void ShadingGradientTest::painterTable()
{
    // The table is small for few pixels
    const PDFShadingGradient gradient(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(100, 0), true, true), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 100, 100));
    QCOMPARE(PDFShadingGradientPainter(gradient, QTransform(), 1).getTableSize(), size_t(64));
    QCOMPARE(PDFShadingGradientPainter(gradient, QTransform(), 1000).getTableSize(), size_t(1000));
    QCOMPARE(PDFShadingGradientPainter(gradient, QTransform(), 100000000).getTableSize(), size_t(4097));

    // Colors don't depend on the size of the table
    QImage small = Helper::createImage(100, 1, Qt::white);
    QImage large = small;
    PDFShadingGradientPainter(gradient, QTransform(), 1).paint(&small, 0);
    PDFShadingGradientPainter(gradient, QTransform(), 100000).paint(&large, 0);
    for (int x = 0; x < 100; ++x)
    {
        const Helper::Color expected = Helper::getSmoothColor((x + 0.5) / 100.0);
        QVERIFY(Helper::getDifference(Helper::toColor(small.pixel(x, 0)), expected) < 0.008f);
        QVERIFY(Helper::getDifference(Helper::toColor(large.pixel(x, 0)), expected) < 0.008f);
    }
}

void ShadingGradientTest::strips()
{
    // The strips are consecutive, their colors differ from the shading at most by 1.5 levels of the color, the jumps
    // are at their ends, and the extensions have the color of the start and of the end
    const PDFShadingGeometry geometry = PDFShadingGeometry::createAxial(QPointF(50, 0), QPointF(150, 0), true, true);
    const PDFShadingGradient gradient(geometry, Helper::createColors(Helper::getJumpingColor, Helper::getJumps()), QTransform(), QRectF(0, 0, 200, 200));
    const std::vector<PDFShadingGradient::Strip> strips = gradient.createStrips();
    QVERIFY(strips.size() > 50);

    QVERIFY(strips.front().isExtension && strips.back().isExtension);
    QCOMPARE(strips.front().start, -0.5);
    QCOMPARE(strips.front().end, 0.0);
    QCOMPARE(strips.back().start, 1.0);
    QCOMPARE(strips.back().end, 1.5);
    QVERIFY(Helper::getDifference(Helper::toColor(strips.front().color), Helper::getJumpingColor(0.0)) < 0.005f);
    QVERIFY(Helper::getDifference(Helper::toColor(strips.back().color), Helper::getJumpingColor(1.0)) < 0.005f);
    for (size_t i = 1; i < strips.size(); ++i)
    {
        QCOMPARE(strips[i].start, strips[i - 1].end);
        QVERIFY(strips[i].start < strips[i].end);
        if (!strips[i].isExtension)
        {
            for (const double s : { strips[i].start + 1e-9, strips[i].end - 1e-9 })
            {
                QVERIFY(Helper::getDifference(Helper::toColor(strips[i].color), Helper::getJumpingColor(s)) < 2.6f / 255.0f);
            }
        }
    }

    // A single color is a single strip. Only the strips, which touch the area, are created.
    const PDFShadingColors red = Helper::createColors([](double) { return Helper::Color{ 1, 0, 0 }; });
    const PDFShadingGeometry notExtended = PDFShadingGeometry::createAxial(QPointF(50, 0), QPointF(150, 0), false, false);
    const std::vector<PDFShadingGradient::Strip> single = PDFShadingGradient(notExtended, red, QTransform(), QRectF(0, 0, 100, 200)).createStrips();
    QCOMPARE(single.size(), size_t(1));
    QCOMPARE(single.front().start, 0.0);
    QCOMPARE(single.front().end, 0.5);
    QVERIFY(PDFShadingGradient(notExtended, red, QTransform(), QRectF(160, 0, 100, 200)).createStrips().empty());

    const PDFShadingGeometry rings = PDFShadingGeometry::createRadial(QPointF(0, 0), 0, QPointF(0, 0), 100, false, false);
    const std::vector<PDFShadingGradient::Strip> touched = PDFShadingGradient(rings, Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(70, 0, 10, 10)).createStrips();
    QVERIFY(!touched.empty());
    QVERIFY(touched.front().end >= 0.7 && touched.front().start > 0.6);
    QVERIFY(touched.back().start <= std::hypot(80, 10) / 100.0 && touched.back().end < 0.9);
}

void ShadingGradientTest::stripsWithGap()
{
    // A circle with the radius 50 moves from x = 0 to 200. The point (100, 0) is touched by its right side for s = 0.25, then it is inside of the
    // circle, and then it is touched by the left side for s = 0.75. The last color is visible.
    const PDFShadingGeometry geometry = PDFShadingGeometry::createRadial(QPointF(0, 0), 50, QPointF(200, 0), 50, false, false);
    const PDFShadingGradient gradient(geometry, Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(99, -1, 2, 2));
    const std::vector<PDFShadingGradient::Strip> strips = gradient.createStrips();
    int gapCount = 0;
    for (size_t i = 1; i < strips.size(); ++i)
    {
        gapCount += strips[i].start > strips[i - 1].end ? 1 : 0;
    }
    QCOMPARE(gapCount, 1);
    QVERIFY(strips.front().start > 0.2 && strips.back().end < 0.8);

    // The shapes before the gap are not extended over it
    QImage image = Helper::createImage(200, 100, Qt::white);
    {
        QPainter painter(&image);
        painter.translate(0, 50);
        for (const PDFShadingGradient::Shape& shape : gradient.createShapes())
        {
            painter.fillPath(shape.path, QColor(shape.color));
        }
    }
    QVERIFY(Helper::getDifference(Helper::toColor(image.pixel(100, 50)), Helper::getSmoothColor(0.7525)) < 0.02f);
    QCOMPARE(image.pixel(100, 3), qRgb(255, 255, 255));
}

void ShadingGradientTest::stripsLimit()
{
    // A thousand of black and white stripes has the variation 1000, so the strips would have only 3 levels each: their number is limited
    std::vector<PDFFunction::BreakPoint> breakPoints;
    for (int i = 0; i < 1000; ++i)
    {
        breakPoints.push_back({ i / 1000.0, true });
    }
    const PDFShadingColors colors = Helper::createColors([](double s) { return int(s * 1000.0) % 2 ? Helper::Color{ 1, 1, 1 } : Helper::Color{ 0, 0, 0 }; }, breakPoints);
    QVERIFY(colors.getTotalVariation() > 990.0);
    const PDFShadingGradient gradient(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(1000, 0), false, false), colors, QTransform(), QRectF(0, 0, 1000, 10));
    const std::vector<PDFShadingGradient::Strip> strips = gradient.createStrips();
    QCOMPARE(strips.size(), size_t(1000));
    QCOMPARE(strips[10].color, qRgb(0, 0, 0));
    QCOMPARE(strips[11].color, qRgb(255, 255, 255));

    // A saw with 1000 smooth teeth needs more strips
    auto saw = [](double s) { const float value = float(std::abs(2.0 * (s * 500.0 - std::floor(s * 500.0)) - 1.0)); return Helper::Color{ value, value, value }; };
    for (PDFFunction::BreakPoint& breakPoint : breakPoints)
    {
        breakPoint.isJump = false;
    }
    const PDFShadingGradient sawGradient(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(1000, 0), false, false), Helper::createColors(saw, breakPoints), QTransform(), QRectF(0, 0, 1000, 10));
    QVERIFY(sawGradient.getColors().getTotalVariation() > 990.0);
    QVERIFY(sawGradient.createStrips().size() <= 4096);
    QVERIFY(sawGradient.createStrips().size() > 3000);
}

void ShadingGradientTest::shapes_data()
{
    painterColors_data();
}

void ShadingGradientTest::shapes()
{
    QFETCH(int, geometryIndex);
    QFETCH(bool, extendStart);
    QFETCH(bool, extendEnd);
    QFETCH(bool, isJumping);

    // The shapes painted one over another give the same picture as the painter. A strip has a constant color. If it is thinner than
    // a pixel, then a bit of the background is visible. The smoothed edges of more shapes are painted over
    // each other, so only the other pixels are compared.
    const PDFShadingGeometry geometry = Helper::getGeometries(extendStart, extendEnd)[geometryIndex];
    const Helper::ColorFunction function = isJumping ? Helper::getJumpingColor : Helper::getSmoothColor;
    const PDFShadingColors colors = Helper::createColors(function, isJumping ? Helper::getJumps() : std::vector<PDFFunction::BreakPoint>());
    const QTransform matrix(0.9, 0.2, -0.3, 1.1, 20, -30);
    const PDFShadingGradient gradient(geometry, colors, matrix, QRectF(0, 0, 200, 200));

    const std::vector<PDFShadingGradient::Shape> shapes = gradient.createShapes();
    QCOMPARE(shapes.size(), gradient.createStrips().size());

    const double scale = 1.5;
    QImage image = Helper::createImage(300, 300, Qt::green);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setWorldTransform(QTransform::fromScale(scale, scale));
        for (const PDFShadingGradient::Shape& shape : shapes)
        {
            painter.fillPath(shape.path, QColor(shape.color));
        }
    }
    const QByteArray difference = Helper::compare(image, geometry, function, matrix * QTransform::fromScale(scale, scale), { 0, 1, 0 }, 0.03f, 1.0f);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ShadingGradientTest::triangles()
{
    // The triangles, which are used by the redaction, cover the same area with the same colors. There are no triangles out of the area.
    const QTransform matrix(0.9, 0.2, -0.3, 1.1, 20, -30);
    const QRectF area(0, 0, 200, 200);
    for (const bool isExtended : { false, true })
    {
        const std::vector<PDFShadingGeometry> geometries = Helper::getGeometries(isExtended, isExtended);
        for (size_t i = 0; i < geometries.size(); ++i)
        {
            const PDFShadingGradient gradient(geometries[i], Helper::createColors(Helper::getSmoothColor), matrix, area);
            PDFMesh mesh;
            gradient.addTriangles(mesh);
            QVERIFY(!mesh.getTriangles().empty());
            QVERIFY(mesh.getTriangles().size() < 100000);
            for (const PDFMesh::Triangle& triangle : mesh.getTriangles())
            {
                const QRectF box = QPolygonF({ mesh.getVertex(triangle.v1), mesh.getVertex(triangle.v2), mesh.getVertex(triangle.v3) }).boundingRect();
                QVERIFY(box.left() < 400 && box.top() < 400);
            }

            const QImage image = Helper::paint(mesh, 200, 200, QTransform(), 1.0, Qt::green);
            const QByteArray difference = Helper::compare(image, geometries[i], Helper::getSmoothColor, matrix, { 0, 1, 0 }, 0.02f, 0.2f);
            QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + (isExtended ? ", extended: " : ": ") + difference).constData());
        }
    }

    // Rings with the radius from 400 to 600 around the area: only the quads, which touch it, are created, from each side
    for (const QPointF& center : { QPointF(-400, 100), QPointF(600, 100), QPointF(100, -400), QPointF(100, 600) })
    {
        PDFMesh part;
        const PDFShadingGeometry ring = PDFShadingGeometry::createRadial(center, 400, center, 600, false, false);
        PDFShadingGradient(ring, Helper::createColors(Helper::getSmoothColor), QTransform(), area).addTriangles(part);
        QVERIFY(!part.getTriangles().empty());
        for (const PDFMesh::Triangle& triangle : part.getTriangles())
        {
            // A quad is up to 11 points long
            const QRectF box = QPolygonF({ part.getVertex(triangle.v1), part.getVertex(triangle.v2), part.getVertex(triangle.v3) }).boundingRect();
            QVERIFY(box.intersects(area.adjusted(-12, -12, 12, 12)));
        }
        const QImage image = Helper::paint(part, 200, 200, QTransform(), 1.0, Qt::green);
        const QByteArray difference = Helper::compare(image, ring, Helper::getSmoothColor, QTransform(), { 0, 1, 0 }, 0.02f, 0.2f);
        QVERIFY2(difference.isEmpty(), difference.constData());
    }

    // Nothing touches the area
    PDFMesh empty;
    PDFShadingGradient(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(10, 0), false, false), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(100, 0, 10, 10)).addTriangles(empty);
    QVERIFY(empty.isEmpty());
}

void ShadingGradientTest::convertColors()
{
    // The bitonal conversion of the gray scale is a jump, also when the original colors are linear. The colors
    // of the converted stops can't be simply interpolated.
    const PDFShadingGeometry geometry = PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(256, 0), true, true);
    PDFShadingGradient gradient(geometry, Helper::createColors([](double s) { return Helper::Color{ float(s), float(s), float(s) }; }), QTransform(), QRectF(0, 0, 256, 1));
    PDFShadingGradient inverted = gradient;

    PDFColorConvertor convertor;
    convertor.setMode(PDFColorConvertor::Mode::Bitonal);
    convertor.setBitonalThreshold(100);
    gradient.convertColors(convertor);
    QImage image = Helper::createImage(256, 1, Qt::green);
    PDFShadingGradientPainter(gradient, QTransform(), 256).paint(&image, 0);
    int changeCount = 0;
    for (int x = 1; x < 256; ++x)
    {
        const QRgb pixel = image.pixel(x, 0);
        changeCount += pixel != image.pixel(x - 1, 0) ? 1 : 0;
        if (std::abs(x - 100) > 2)
        {
            QCOMPARE(pixel, x < 100 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
        }
    }
    QVERIFY(changeCount <= 2);
    QCOMPARE(gradient.getColors().getJumps().size(), size_t(1));

    PDFColorConvertor inverter;
    inverter.setMode(PDFColorConvertor::Mode::Grayscale);
    inverted.convertColors(inverter);
    PDFShadingGradientPainter(inverted, QTransform(), 256).paint(&image, 0);
    QVERIFY(Helper::getDifference(Helper::toColor(image.pixel(64, 0)), { 0.25f, 0.25f, 0.25f }) < 0.012f);

    // Jumps of the original colors stay sharp
    PDFShadingGradient jumping(geometry, Helper::createColors(Helper::getJumpingColor, Helper::getJumps()), QTransform(), QRectF(0, 0, 256, 1));
    jumping.convertColors(inverter);
    QCOMPARE(jumping.getColors().getJumps().size(), size_t(2));
    QCOMPARE(jumping.getColors().getJumps()[0].x, 0.35);

    PDFShadingGradient empty;
    empty.convertColors(convertor);
    QVERIFY(empty.isEmpty());
}

void ShadingGradientTest::emptyGradient()
{
    const PDFShadingColors colors = Helper::createColors(Helper::getSmoothColor);
    const PDFShadingGeometry geometry = PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(100, 0), true, true);
    const QRectF area(0, 0, 100, 100);

    // A matrix without an inverse, a geometry, which paints nothing, and no colors
    for (const PDFShadingGradient& gradient : { PDFShadingGradient(), PDFShadingGradient(geometry, colors, QTransform(1, 0, 1, 0, 0, 0), area),
                                                PDFShadingGradient(PDFShadingGeometry(), colors, QTransform(), area), PDFShadingGradient(geometry, PDFShadingColors(), QTransform(), area) })
    {
        QVERIFY(gradient.isEmpty());
        QVERIFY(gradient.createStrips().empty());
        QVERIFY(gradient.createShapes().empty());
    }

    const PDFShadingGradient gradient(geometry, colors, QTransform(), area);
    QVERIFY(!gradient.isEmpty());
    QVERIFY(gradient.getMemoryConsumptionEstimate() > 0);
    QVERIFY(gradient.getMemoryConsumptionEstimate() < 10000);
}

void ShadingGradientTest::rasterizerCoverage()
{
    // The alpha of a pixel is the covered part of it: a triangle with the vertices (2, 1), (12, 1) and (2, 11)
    QImage image = Helper::createImage(16, 16, Qt::transparent);
    PDFMeshRasterizer rasterizer(&image, 0);
    rasterizer.addTriangle({ QPointF(2, 1), QPointF(12, 1), QPointF(2, 11) }, qRgb(255, 0, 0));
    rasterizer.finish();
    for (int y = 0; y < 16; ++y)
    {
        for (int x = 0; x < 16; ++x)
        {
            // The hypotenuse is x + y = 13, it goes through the corners of the pixels
            const int alpha = qAlpha(image.pixel(x, y));
            const bool isInside = x >= 2 && y >= 1;
            const int expected = isInside && x + y + 2 <= 13 ? 255 : (isInside && x + y + 1 == 13 ? 128 : 0);
            // Four samples lie on the diagonal of a pixel
            QVERIFY2(std::abs(alpha - expected) <= 32, qPrintable(QString("%1 %2: %3").arg(x).arg(y).arg(alpha)));
        }
    }

    // Vertical and horizontal edges have 16 levels: 3 / 16 of a pixel
    QImage edge = Helper::createImage(4, 4, Qt::transparent);
    PDFMeshRasterizer edgeRasterizer(&edge, 10);
    const double left = 1.0 - 3.0 / 16.0;
    edgeRasterizer.addTriangle({ QPointF(left, 9), QPointF(9, 9), QPointF(left, 40) }, qRgb(0, 0, 255));
    edgeRasterizer.finish();
    QCOMPARE(qAlpha(edge.pixel(0, 0)), (3 * 255 + 8) / 16);
    QCOMPARE(edge.pixel(1, 0), qRgb(0, 0, 255));

    // The samples have different rows and columns, each of them is in its own sixteenth of the pixel
    std::array<int, PDFMeshRasterizer::SAMPLE_COUNT> columns = { };
    for (int i = 0; i < PDFMeshRasterizer::SAMPLE_COUNT; ++i)
    {
        const QPointF position = PDFMeshRasterizer::getSamplePosition(i);
        QCOMPARE(int(position.y() * PDFMeshRasterizer::SAMPLE_COUNT), i);
        ++columns[size_t(position.x() * PDFMeshRasterizer::SAMPLE_COUNT)];
    }
    QVERIFY(std::all_of(columns.cbegin(), columns.cend(), [](int count) { return count == 1; }));
}

void ShadingGradientTest::rasterizerOrder()
{
    // The last triangle is visible: also in the pixels divided by the previous triangles, which are then covered as a whole
    const std::array<QPointF, 3> small = { QPointF(1.3, 1.2), QPointF(6.4, 2.1), QPointF(2.2, 6.7) };
    const std::array<QPointF, 3> large = { QPointF(-20, -20), QPointF(60, -20), QPointF(-20, 60) };
    QImage image = Helper::createImage(8, 8, Qt::transparent);
    PDFMeshRasterizer rasterizer(&image, 0);
    rasterizer.addTriangle(small, qRgb(255, 0, 0));
    rasterizer.addTriangle(large, qRgb(0, 255, 0));
    rasterizer.addTriangle({ QPointF(0, 0), QPointF(4, 0), QPointF(0, 4) }, qRgb(0, 0, 255));
    rasterizer.finish();
    QCOMPARE(image.pixel(7, 7), qRgb(0, 255, 0));
    QCOMPARE(image.pixel(3, 3), qRgb(0, 255, 0));
    QCOMPARE(image.pixel(0, 0), qRgb(0, 0, 255));

    // The diagonal has a half of both triangles, and nothing of the first one
    const QRgb diagonal = image.pixel(2, 1);
    QCOMPARE(qRed(diagonal), 0);
    QCOMPARE(qAlpha(diagonal), 255);
    QCOMPARE(qGreen(diagonal) + qBlue(diagonal), 255);
    QVERIFY(std::abs(qGreen(diagonal) - 128) <= 32);

    // A fan of triangles has no gaps and no overlaps: the picture is opaque
    QImage fan = Helper::createImage(40, 40, Qt::transparent);
    PDFMeshRasterizer fanRasterizer(&fan, 0);
    const QPointF center(17.37, 21.81);
    for (int i = 0; i < 25; ++i)
    {
        auto getPoint = [&](int index) { return center + 100.0 * QPointF(std::cos(index * M_PI / 12.5), std::sin(index * M_PI / 12.5)); };
        fanRasterizer.addTriangle({ center, getPoint(i), getPoint(i + 1) }, qRgb(10 * i, 0, 0));
    }
    fanRasterizer.finish();
    for (int i = 0; i < 1600; ++i)
    {
        QCOMPARE(qAlpha(fan.pixel(i % 40, i / 40)), 255);
    }
}

void ShadingGradientTest::rasterizerInvalidPoints()
{
    // Triangles without an area, with a point, which isn't finite, and out of the picture on each side change nothing. Huge ones are painted.
    const double infinity = std::numeric_limits<double>::infinity();
    const double notNumber = std::numeric_limits<double>::quiet_NaN();
    QImage image = Helper::createImage(8, 8, Qt::white);
    PDFMeshRasterizer rasterizer(&image, 4);
    rasterizer.addTriangle({ QPointF(infinity, 0), QPointF(5, 5), QPointF(0, 5) }, qRgb(255, 0, 0));
    rasterizer.addTriangle({ QPointF(0, 0), QPointF(5, notNumber), QPointF(0, 5) }, qRgb(255, 0, 0));
    rasterizer.addTriangle({ QPointF(-5, 0), QPointF(-1, 20), QPointF(-9, 20) }, qRgb(255, 0, 0));
    rasterizer.addTriangle({ QPointF(9, 0), QPointF(12, 20), QPointF(10, 20) }, qRgb(255, 0, 0));
    rasterizer.addTriangle({ QPointF(0, 0), QPointF(8, 0), QPointF(4, 3) }, qRgb(255, 0, 0));
    rasterizer.addTriangle({ QPointF(0, 13), QPointF(8, 13), QPointF(4, 20) }, qRgb(255, 0, 0));
    rasterizer.addTriangle({ QPointF(0, 5), QPointF(8, 5), QPointF(4, 5) }, qRgb(255, 0, 0));
    rasterizer.finish();
    QVERIFY(image == Helper::createImage(8, 8, Qt::white));

    rasterizer.addTriangle({ QPointF(-1e12, -1e12), QPointF(1e12, -1e12), QPointF(0, 1e12) }, qRgb(255, 0, 0));
    rasterizer.finish();
    QCOMPARE(image.pixel(0, 0), qRgb(255, 0, 0));
    QCOMPARE(image.pixel(7, 7), qRgb(255, 0, 0));
}

void ShadingGradientTest::meshTransform()
{
    // A transformed mesh painted without a matrix is the same as the original one painted with the matrix
    PDFMesh mesh = Helper::createGradientMesh(PDFShadingGeometry::createRadial(QPointF(20, 20), 2, QPointF(30, 25), 14, false, true), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 50, 50));
    QPainterPath background;
    background.addRect(5, 5, 40, 30);
    mesh.setBackgroundPath(background);
    mesh.setBackgroundColor(Qt::yellow);
    QPainterPath bounds;
    bounds.addEllipse(2, 2, 40, 36);
    mesh.setBoundingPath(bounds);

    PDFMesh triangles;
    triangles.setArea(QRectF(0, 0, 50, 50));
    triangles.addTriangle({ triangles.addVertex(QPointF(5, 5)), triangles.addVertex(QPointF(45, 10)), triangles.addVertex(QPointF(20, 60)), qRgb(255, 0, 0) });

    PDFMesh withoutArea = triangles;
    withoutArea.setArea(QRectF());

    PDFMesh clipped = triangles;
    QPainterPath shadingPath;
    shadingPath.addRect(8, 8, 15, 15);
    clipped.setShadingPath(shadingPath);
    clipped.setBackgroundPath(background);
    clipped.setBackgroundColor(Qt::yellow);

    const QTransform matrix(3, 0, 0, -2, 10, 110);
    for (PDFMesh* current : { &mesh, &triangles, &withoutArea, &clipped })
    {
        const QImage expected = Helper::paint(*current, 180, 120, matrix, 0.7);
        current->transform(matrix);
        const QImage image = Helper::paint(*current, 180, 120, QTransform(), 0.7);
        for (int i = 0; i < 180 * 120; ++i)
        {
            QVERIFY(Helper::getDifference(Helper::toColor(image.pixel(i % 180, i / 180)), Helper::toColor(expected.pixel(i % 180, i / 180))) < 0.02f);
        }
        QVERIFY(expected != Helper::createImage(180, 120, Qt::white));
    }
}

void ShadingGradientTest::meshThreads()
{
    // The picture is the same with one thread and with more of them, for a gradient and for triangles
    PDFMesh gradient = Helper::createGradientMesh(PDFShadingGeometry::createRadial(QPointF(300, 400), 20, QPointF(500, 500), 200, true, false), Helper::createColors(Helper::getJumpingColor, Helper::getJumps()), QTransform(), QRectF(0, 0, 900, 1100));
    QPainterPath background;
    background.addRect(100, 100, 700, 900);
    gradient.setBackgroundPath(background);
    gradient.setBackgroundColor(Qt::yellow);

    PDFMesh triangles;
    std::mt19937 generator(5);
    std::uniform_real_distribution<double> distribution(-100.0, 1200.0);
    for (int i = 0; i < 300; ++i)
    {
        const QPointF center(distribution(generator), distribution(generator));
        auto getPoint = [&]() { return center + 0.1 * QPointF(distribution(generator), distribution(generator)); };
        triangles.addTriangle({ triangles.addVertex(getPoint()), triangles.addVertex(getPoint()), triangles.addVertex(getPoint()), QRgb(generator()) | 0xFF000000 });
    }

    const auto restore = qScopeGuard([]() { PDFExecutionPolicy::setStrategy(PDFExecutionPolicy::Strategy::PageMultithreaded); });
    for (const PDFMesh* mesh : std::initializer_list<const PDFMesh*>{ &gradient, &triangles })
    {
        PDFExecutionPolicy::setStrategy(PDFExecutionPolicy::Strategy::SingleThreaded);
        const QImage expected = Helper::paint(*mesh, 900, 1100, QTransform(), 0.5);
        QVERIFY(expected != Helper::createImage(900, 1100, Qt::white));
        PDFExecutionPolicy::setStrategy(PDFExecutionPolicy::Strategy::AlwaysMultithreaded);
        QVERIFY(Helper::paint(*mesh, 900, 1100, QTransform(), 0.5) == expected);
    }
}

void ShadingGradientTest::meshBoundingPath()
{
    // The mesh is clipped by any path. A rectangle, which contains the whole picture, isn't a clip, but a path
    // with the same points in another order, or with other edges, is.
    PDFMesh mesh = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(100, 0), true, true), Helper::createColors([](double) { return Helper::Color{ 1, 0, 0 }; }), QTransform(), QRectF(0, 0, 100, 100));

    auto createPath = [](std::initializer_list<QPointF> points)
    {
        QPainterPath path(*points.begin());
        for (const QPointF& point : points)
        {
            path.lineTo(point);
        }
        path.closeSubpath();
        return path;
    };

    struct TestCase
    {
        QPainterPath path;
        double coveredPart;     ///< Part of the picture, which is covered
    };
    const QPointF a(0, 0);
    const QPointF b(100, 0);
    const QPointF c(100, 100);
    const QPointF d(0, 100);
    QPainterPath curve;
    curve.moveTo(a);
    curve.cubicTo(b, c, d);
    curve.lineTo(a);
    QPainterPath rectangle;
    rectangle.addRect(0, 0, 100, 100);
    const std::vector<TestCase> testCases =
    {
        { rectangle, 1.0 },
        { createPath({ a, d, c, b }), 1.0 },
        { createPath({ QPointF(-50, -20), QPointF(130, -20), QPointF(130, 150), QPointF(-50, 150) }), 1.0 },
        { createPath({ a, b, a, d }), 0.0 },
        { createPath({ a, c, b, d }), 0.5 },                                                // Two triangles
        { createPath({ a, b, d }), 0.5 },
        { createPath({ a, b, c, QPointF(0, 50) }), 0.75 },
        { createPath({ a, QPointF(50, 0), QPointF(50, 100), d }), 0.5 },
        { createPath({ a, QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) }), 0.5 },
        // The curve is x = 3 t (1 - t), y = 3 t^2 - 2 t^3, the area is the integral of x dy = 18 t^2 (1 - t)^2 dt, so 18 / 30
        { curve, 0.6 }
    };
    for (size_t i = 0; i < testCases.size(); ++i)
    {
        mesh.setBoundingPath(testCases[i].path);
        const QImage image = Helper::paint(mesh, 100, 100, QTransform(), 1.0);
        double covered = 0.0;
        for (int j = 0; j < 10000; ++j)
        {
            covered += (255 - qGreen(image.pixel(j % 100, j / 100))) / (255.0 * 10000.0);
        }
        QVERIFY2(std::abs(covered - testCases[i].coveredPart) < 0.01, qPrintable(QString("%1: %2").arg(i).arg(covered)));
    }

    // The rectangle isn't parallel to the axes in the rotated picture
    mesh.setBoundingPath(rectangle);
    QTransform rotation;
    rotation.translate(50, 50);
    rotation.rotate(45);
    rotation.translate(-50, -50);
    const QImage image = Helper::paint(mesh, 100, 100, rotation, 1.0);
    QCOMPARE(image.pixel(2, 2), qRgb(255, 255, 255));
    QCOMPARE(image.pixel(50, 50), qRgb(255, 0, 0));

    // The edge of the rectangle in the middle of a pixel
    QPainterPath half;
    half.addRect(0.5, 0, 99.5, 100);
    mesh.setBoundingPath(half);
    QVERIFY(std::abs(qGreen(Helper::paint(mesh, 100, 100, QTransform(), 1.0).pixel(0, 50)) - 128) <= 2);
}

void ShadingGradientTest::meshArea()
{
    // Nothing is painted out of the area
    const PDFShadingColors red = Helper::createColors([](double) { return Helper::Color{ 1, 0, 0 }; });
    const PDFMesh gradient = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(10, 0), true, true), red, QTransform(), QRectF(20, 30, 40, 50));
    PDFMesh triangle;
    triangle.addTriangle({ triangle.addVertex(QPointF(-500, -500)), triangle.addVertex(QPointF(1000, -500)), triangle.addVertex(QPointF(-500, 1000)), qRgb(255, 0, 0) });
    QCOMPARE(Helper::paint(triangle, 100, 100, QTransform(), 1.0).pixel(5, 5), qRgb(255, 0, 0));
    triangle.setArea(QRectF(20, 30, 40, 50));

    for (const PDFMesh* mesh : std::initializer_list<const PDFMesh*>{ &gradient, &triangle })
    {
        const QImage image = Helper::paint(*mesh, 100, 100, QTransform(), 1.0);
        for (int i = 0; i < 10000; ++i)
        {
            const bool isInside = QRect(20, 30, 40, 50).contains(i % 100, i / 100);
            QCOMPARE(image.pixel(i % 100, i / 100), isInside ? qRgb(255, 0, 0) : qRgb(255, 255, 255));
        }
    }
}

void ShadingGradientTest::meshVectorFileWithOpacity()
{
    // A vector file without a known size (QPicture, SVG): the mesh with an opacity is a picture in it, the opaque one are shapes
    const PDFShadingColors red = Helper::createColors([](double) { return Helper::Color{ 1, 0, 0 }; });
    PDFMesh gradient = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(100, 0), true, true), red, QTransform(), QRectF(0, 0, 100, 100));
    PDFMesh triangle;
    triangle.addTriangle({ triangle.addVertex(QPointF(-300, -300)), triangle.addVertex(QPointF(800, -300)), triangle.addVertex(QPointF(-300, 800)), qRgb(255, 0, 0) });
    triangle.setArea(QRectF(0, 0, 100, 100));

    for (const PDFMesh* mesh : std::initializer_list<const PDFMesh*>{ &gradient, &triangle })
    {
        for (const double alpha : { 0.4, 1.0 })
        {
            QPicture picture;
            {
                QPainter painter(&picture);
                mesh->paint(&painter, alpha);
            }
            QImage pictureImage = Helper::createImage(100, 100, Qt::white);
            {
                QPainter painter(&pictureImage);
                picture.play(&painter);
            }

            QByteArray data;
            QBuffer buffer(&data);
            {
                QSvgGenerator generator;
                generator.setOutputDevice(&buffer);
                QPainter painter(&generator);
                mesh->paint(&painter, alpha);
            }
            QCOMPARE(data.contains("<image"), alpha < 1.0);
            data.replace("<svg ", "<svg viewBox=\"0 0 100 100\" ");
            QImage svgImage = Helper::createImage(100, 100, Qt::white);
            {
                QPainter painter(&svgImage);
                QSvgRenderer(data).render(&painter, QRectF(0, 0, 100, 100));
            }

            // A PDF file: the shapes are in the content of the page, the picture is an image with a mask
            QByteArray pdfData;
            QBuffer pdfBuffer(&pdfData);
            pdfBuffer.open(QIODevice::WriteOnly);
            {
                QPdfWriter writer(&pdfBuffer);
                QPainter painter(&writer);
                mesh->paint(&painter, alpha);
            }
            QCOMPARE(pdfData.contains("/Subtype /Image"), alpha < 1.0);

            const int expected = qRound(255.0 * (1.0 - alpha));
            for (const QImage& image : { pictureImage, svgImage })
            {
                QVERIFY2(std::abs(qGreen(image.pixel(50, 50)) - expected) <= 2, qPrintable(QString("%1: %2").arg(alpha).arg(qGreen(image.pixel(50, 50)))));
                QCOMPARE(qRed(image.pixel(50, 50)), 255);
            }
        }
    }
}

void ShadingGradientTest::meshVectorFileSize()
{
    // An opaque radial shading over a page: SVG has less than 1 MB
    const PDFMesh mesh = Helper::createGradientMesh(PDFShadingGeometry::createRadial(QPointF(300, 400), 0, QPointF(320, 400), 500, true, true), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 595, 842));
    QByteArray data;
    QBuffer buffer(&data);
    {
        QSvgGenerator generator;
        generator.setOutputDevice(&buffer);
        generator.setSize(QSize(595, 842));
        generator.setViewBox(QRect(0, 0, 595, 842));
        QPainter painter(&generator);
        mesh.paint(&painter, 1.0);
    }
    QVERIFY2(data.size() < 1000000, qPrintable(QString::number(data.size())));

    QImage image = Helper::createImage(595, 842, Qt::white);
    {
        QPainter painter(&image);
        QSvgRenderer(data).render(&painter, QRectF(0, 0, 595, 842));
    }
    const QByteArray difference = Helper::compare(image, mesh.getGradient().getGeometry(), Helper::getSmoothColor, QTransform(), { 1, 1, 1 }, 0.025f, 0.2f);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ShadingGradientTest::meshPrinterResolution()
{
    // A device with a high resolution, which isn't a raster one, gets a picture with at most 300 dots per inch. The colors
    // are on the same places. A page 2 x 2 inches with 1200 DPI.
    QByteArray data;
    QBuffer buffer(&data);
    QSvgGenerator generator;
    generator.setOutputDevice(&buffer);
    generator.setSize(QSize(2400, 2400));
    generator.setResolution(1200);
    const PDFMesh mesh = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(200, 0), true, true), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 200, 200));
    {
        QPainter painter(&generator);
        painter.scale(12, 12);
        mesh.paint(&painter, 0.5);
    }

    const qsizetype start = data.indexOf("base64,") + 7;
    const QImage picture = QImage::fromData(QByteArray::fromBase64(data.mid(start, data.indexOf('"', start) - start)));
    QCOMPARE(picture.width(), 600);
    const QRgb pixel = picture.pixel(150, 10);
    QVERIFY(std::abs(qAlpha(pixel) - 128) <= 1);
    QVERIFY(Helper::getDifference(Helper::toColor(pixel), Helper::getSmoothColor(150.5 / 600.0)) < 0.012f);
}

void ShadingGradientTest::meshNothingToPaint()
{
    const PDFMesh mesh = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(100, 0), true, true), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 100, 100));
    const QImage white = Helper::createImage(50, 50, Qt::white);

    // An empty mesh, a matrix without an inverse, a mesh out of the picture and out of the clip, a huge coordinate
    QVERIFY(Helper::paint(PDFMesh(), 50, 50, QTransform(), 1.0) == white);
    QVERIFY(Helper::paint(mesh, 50, 50, QTransform(1, 0, 0, 0, 0, 0), 1.0) == white);
    QVERIFY(Helper::paint(mesh, 50, 50, QTransform::fromTranslate(60, 0), 1.0) == white);
    QVERIFY(Helper::paint(mesh, 50, 50, QTransform::fromTranslate(0, -160), 1.0) == white);
    QVERIFY(Helper::paint(mesh, 50, 50, QTransform(), 1.0) != white);

    QImage image = white;
    {
        QPainter painter(&image);
        painter.setClipRect(200, 200, 10, 10);
        mesh.paint(&painter, 1.0);
        painter.setClipRect(10, 10, 5, 5);
        mesh.paint(&painter, 1.0);
    }
    QCOMPARE(image.pixel(9, 12), qRgb(255, 255, 255));
    QCOMPARE(image.pixel(15, 12), qRgb(255, 255, 255));
    QVERIFY(image.pixel(12, 12) != qRgb(255, 255, 255));

    QPainter inactive;
    mesh.paint(&inactive, 1.0);

    // A viewport without a size, and a picture of a vector file, which would have an absurd size
    QImage viewportImage = white;
    {
        QPainter painter(&viewportImage);
        painter.setWindow(0, 0, 50, 50);
        painter.setViewport(0, 0, 0, 0);
        mesh.paint(&painter, 1.0);
    }
    QVERIFY(viewportImage == white);
    QPicture picture;
    {
        QPainter painter(&picture);
        painter.scale(1e8, 1e8);
        mesh.paint(&painter, 0.5);
    }
    QVERIFY(picture.size() < 1000);
}

void ShadingGradientTest::meshShapesOfTriangles()
{
    // A device, which collects shapes, gets the background, and the triangles of the mesh, or those of the gradient, without outlines, in the
    // bounding path. Here it is a picture, so there are seams between the triangles, where the background is a bit visible.
    QPainterPath background;
    background.addRect(0, 0, 100, 100);
    QPainterPath bounds;
    bounds.addRect(10, 10, 80, 80);

    PDFMesh gradient = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(50, 0), QPointF(80, 0), false, false), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 100, 100));
    PDFMesh triangle;
    triangle.addTriangle({ triangle.addVertex(QPointF(50, 0)), triangle.addVertex(QPointF(80, 0)), triangle.addVertex(QPointF(80, 300)), qRgb(127, 32, 127) });
    for (PDFMesh* mesh : { &gradient, &triangle })
    {
        mesh->setBackgroundPath(background);
        mesh->setBackgroundColor(Qt::yellow);
        mesh->setBoundingPath(bounds);

        QImage image = Helper::createImage(100, 100, Qt::white);
        {
            QPainter painter(&image);
            mesh->paintTriangles(&painter);
        }
        QCOMPARE(image.pixel(5, 50), qRgb(255, 255, 255));
        QCOMPARE(image.pixel(30, 50), qRgb(255, 255, 0));
        QCOMPARE(image.pixel(85, 50), qRgb(255, 255, 0));
        QVERIFY(Helper::getDifference(Helper::toColor(image.pixel(65, 20)), Helper::getSmoothColor(15.5 / 30.0)) < 0.3f);

        // The path of the shading clips the shading, but not the background
        QPainterPath shadingPath;
        shadingPath.addRect(0, 0, 100, 25);
        mesh->setShadingPath(shadingPath);
        image.fill(Qt::white);
        {
            QPainter painter(&image);
            mesh->paintTriangles(&painter);
        }
        QCOMPARE(image.pixel(5, 50), qRgb(255, 255, 255));
        QCOMPARE(image.pixel(30, 20), qRgb(255, 255, 0));
        QCOMPARE(image.pixel(65, 40), qRgb(255, 255, 0));
        QVERIFY(Helper::getDifference(Helper::toColor(image.pixel(65, 20)), Helper::getSmoothColor(15.5 / 30.0)) < 0.3f);
    }
}

void ShadingGradientTest::meshConvertColors()
{
    // All parts of a mesh are converted: the background, the triangles and the gradient
    PDFColorConvertor convertor;
    convertor.setMode(PDFColorConvertor::Mode::InvertedColors);
    QPainterPath background;
    background.addRect(0, 0, 100, 100);

    PDFMesh gradient = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(50, 0), QPointF(80, 0), false, false), Helper::createColors([](double) { return Helper::Color{ 1, 1, 1 }; }), QTransform(), QRectF(0, 0, 100, 100));
    PDFMesh triangle;
    triangle.addTriangle({ triangle.addVertex(QPointF(50, 0)), triangle.addVertex(QPointF(80, 0)), triangle.addVertex(QPointF(80, 300)), qRgb(255, 255, 255) });
    for (PDFMesh* mesh : { &gradient, &triangle })
    {
        mesh->setBackgroundPath(background);
        mesh->setBackgroundColor(Qt::black);
        mesh->convertColors(convertor);
        const QImage image = Helper::paint(*mesh, 100, 100, QTransform(), 1.0, Qt::red);
        QCOMPARE(image.pixel(30, 50), convertor.convert(QColor(Qt::black), true, false).rgb());
        QCOMPARE(image.pixel(65, 20), convertor.convert(QColor(Qt::white), false, false).rgb());
    }
}

void ShadingGradientTest::meshBlend2D()
{
    // Blend2D with more threads draws the bands later, so each band needs its own memory. The mesh has only two small triangles in a
    // large picture, so there are bands without any of them.
    PDFMesh gradient = Helper::createGradientMesh(PDFShadingGeometry::createRadial(QPointF(500, 700), 20, QPointF(700, 900), 500, true, false), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 1500, 2000));
    PDFMesh triangles;
    for (const double top : { 10.0, 1900.0 })
    {
        triangles.addTriangle({ triangles.addVertex(QPointF(10, top)), triangles.addVertex(QPointF(1400, top + 10)), triangles.addVertex(QPointF(700, top + 50)), qRgb(255, 0, 0) });
    }
    for (const PDFMesh* mesh : std::initializer_list<const PDFMesh*>{ &gradient, &triangles })
    {
        const QImage expected = Helper::paint(*mesh, 1500, 2000, QTransform(), 1.0);
        QImage image = Helper::createImage(1500, 2000, Qt::white);
        {
            PDFBLPaintDevice device(image, true);
            QPainter painter(&device);
            painter.fillRect(0, 0, 1500, 2000, Qt::white);
            mesh->paint(&painter, 1.0);
        }
        int differenceCount = 0;
        for (int i = 0; i < 1500 * 2000; ++i)
        {
            differenceCount += Helper::getDifference(Helper::toColor(image.pixel(i % 1500, i / 1500)), Helper::toColor(expected.pixel(i % 1500, i / 1500))) > 0.01f ? 1 : 0;
        }
        QCOMPARE(differenceCount, 0);
        QCOMPARE(image.pixel(700, 1000) == qRgb(255, 255, 255), mesh == &triangles);
    }
}

void ShadingGradientTest::meshMemory()
{
    // The estimate of the memory contains the stops of the gradient, the triangles and the paths
    const PDFMesh empty;
    const PDFMesh gradient = Helper::createGradientMesh(PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(100, 0), true, true), Helper::createColors(Helper::getSmoothColor), QTransform(), QRectF(0, 0, 100, 100));
    QCOMPARE(gradient.getMemoryConsumptionEstimate(), empty.getMemoryConsumptionEstimate() + gradient.getGradient().getMemoryConsumptionEstimate());
    QVERIFY(gradient.getMemoryConsumptionEstimate() < 5000);

    PDFMesh triangles;
    triangles.reserve(3000, 1000);
    QVERIFY(triangles.getMemoryConsumptionEstimate() >= empty.getMemoryConsumptionEstimate() + 3000 * qint64(sizeof(QPointF)) + 1000 * qint64(sizeof(PDFMesh::Triangle)));
}

QTEST_MAIN(ShadingGradientTest)

#include "tst_shadinggradienttest.moc"
