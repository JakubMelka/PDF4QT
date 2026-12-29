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

// Tests of the rasterizer of the new transparency renderer (PDFRasterShape): fills and strokes.
//
// The expected coverage is computed in the tests from the geometry. ExactCoverage divides a row of pixels at all the vertices, crossings of
// two edges and crossings of an edge with a side of a pixel: between them, the covered length of each pixel is a linear function
// of y, so its value in the middle gives the exact area. It is slow and has nothing common with the tested code.

#include <QtTest>

#include "pdfgraphicskernelmemory.h"
#include "pdfpainterutils.h"
#include "pdfrastercoverage.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <random>

using namespace pdf;

/// Coverage of a rectangle of pixels
struct RasterCoverageImage
{
    QRect area;
    std::vector<float> values;
    PDFRasterFill fill = PDFRasterFill::Empty;

    float get(int x, int y) const { return values[size_t(y - area.top()) * size_t(area.width()) + size_t(x - area.left())]; }
};

class RasterCoverageTestHelper
{
public:
    RasterCoverageTestHelper() = delete;

    using Element = PDFRasterGeometry::Element;
    using Polygon = std::vector<QPointF>;

    /// Error of the additions in units of 2^-24 and of the margin at 0 and 1 (PDFRasterShape)
    static constexpr double ROUNDING = 1.0 / 262144.0;

    static void finish(PDFRasterGeometry& geometry)
    {
        QRectF bounds;
        for (const QPointF& point : geometry.points)
        {
            bounds = bounds.isNull() ? QRectF(point, QSizeF(1e-9, 1e-9)) : bounds.united(QRectF(point, QSizeF(1e-9, 1e-9)));
        }
        geometry.bounds = bounds;
    }

    static PDFRasterGeometry createGeometry(const std::vector<Polygon>& polygons, Qt::FillRule fillRule = Qt::WindingFill, bool isClosed = true)
    {
        PDFRasterGeometry geometry;
        geometry.fillRule = fillRule;
        for (const Polygon& polygon : polygons)
        {
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                geometry.elements.push_back(i == 0 ? Element::Move : Element::Line);
                geometry.points.push_back(polygon[i]);
            }
            if (isClosed)
            {
                geometry.elements.push_back(Element::Close);
            }
        }
        finish(geometry);
        return geometry;
    }

    static PDFRasterGeometry createLine(const Polygon& points, bool isClosed = false) { return createGeometry({ points }, Qt::WindingFill, isClosed); }

    static Polygon createRectangle(double left, double top, double right, double bottom)
    {
        return { QPointF(left, top), QPointF(right, top), QPointF(right, bottom), QPointF(left, bottom) };
    }

    /// Computes the coverage of the area by one call
    static RasterCoverageImage render(const std::function<PDFRasterFill(const PDFRasterPlane&, PDFRasterShape::Workspace&)>& getCoverage, const QRect& area,
                                      PDFRasterShape::Workspace& workspace, int extraRowLength = 0)
    {
        PDFGraphicsKernelMemory memory;
        PDFRasterPlane plane;
        plane.area = area;
        plane.rowLength = PDFGraphicsKernelMemory::getRowLength(area.width(), 4) + extraRowLength;
        const size_t count = size_t(plane.rowLength) * size_t(area.height());
        memory.allocate(count * sizeof(float));
        plane.data = memory.takeFloats(count);
        std::fill(plane.data, plane.data + count, -7.0f);

        RasterCoverageImage image;
        image.area = area;
        image.fill = getCoverage(plane, workspace);
        image.values.reserve(size_t(area.width()) * size_t(area.height()));
        for (int y = area.top(); y <= area.bottom(); ++y)
        {
            for (int x = 0; x < area.width(); ++x)
            {
                image.values.push_back(image.fill == PDFRasterFill::Partial ? plane.getRow(y)[x] : (image.fill == PDFRasterFill::Full ? 1.0f : 0.0f));
            }
            if (image.fill == PDFRasterFill::Partial)
            {
                // The values behind the area are 0, the kernels read them. Nothing is written after them.
                for (int x = area.width(); x < plane.rowLength; ++x)
                {
                    const float expected = x < PDFGraphicsKernelMemory::getRowLength(area.width(), 4) ? 0.0f : -7.0f;
                    if (plane.getRow(y)[x] != expected)
                    {
                        qWarning() << "Wrong value behind the row" << y << x << plane.getRow(y)[x];
                        image.values.back() = std::numeric_limits<float>::quiet_NaN();
                    }
                }
            }
        }
        return image;
    }

    static RasterCoverageImage render(const PDFRasterShape& shape, const QRect& area)
    {
        PDFRasterShape::Workspace workspace;
        return render([&shape](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return shape.getCoverage(plane, usedWorkspace); }, area, workspace);
    }

    /// Exact coverage of the pixels by polygons, for a few edges and pixels
    static std::vector<double> getExactCoverage(const std::vector<Polygon>& polygons, Qt::FillRule fillRule, const QRect& area)
    {
        struct Edge
        {
            QPointF top;
            QPointF bottom;
            int winding = 0;

            double getX(double y) const { return top.x() + (bottom.x() - top.x()) * (y - top.y()) / (bottom.y() - top.y()); }
        };

        std::vector<Edge> edges;
        std::vector<double> stops;
        for (const Polygon& polygon : polygons)
        {
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const QPointF start = polygon[i];
                const QPointF end = polygon[(i + 1) % polygon.size()];
                stops.push_back(start.y());
                if (start.y() < end.y())
                {
                    edges.push_back(Edge{ start, end, 1 });
                }
                else if (start.y() > end.y())
                {
                    edges.push_back(Edge{ end, start, -1 });
                }
            }
        }
        for (size_t i = 0; i < edges.size(); ++i)
        {
            const Edge& first = edges[i];
            for (int x = area.left(); x <= area.left() + area.width(); ++x)
            {
                if (first.top.x() != first.bottom.x())
                {
                    stops.push_back(first.top.y() + (x - first.top.x()) * (first.bottom.y() - first.top.y()) / (first.bottom.x() - first.top.x()));
                }
            }
            for (size_t j = 0; j < i; ++j)
            {
                const Edge& second = edges[j];
                const double top = std::max(first.top.y(), second.top.y());
                const double bottom = std::min(first.bottom.y(), second.bottom.y());
                if (top < bottom)
                {
                    const double topDistance = first.getX(top) - second.getX(top);
                    const double bottomDistance = first.getX(bottom) - second.getX(bottom);
                    if (topDistance * bottomDistance < 0.0)
                    {
                        stops.push_back(top + (bottom - top) * topDistance / (topDistance - bottomDistance));
                    }
                }
            }
        }
        for (int y = area.top(); y <= area.top() + area.height(); ++y)
        {
            stops.push_back(y);
        }
        std::sort(stops.begin(), stops.end());

        std::vector<double> coverage(size_t(area.width()) * size_t(area.height()), 0.0);
        std::vector<std::pair<double, int>> crossings;
        for (size_t i = 0; i + 1 < stops.size(); ++i)
        {
            const double y = 0.5 * (stops[i] + stops[i + 1]);
            const double height = stops[i + 1] - stops[i];
            const int row = int(std::floor(y)) - area.top();
            if (!(height > 0.0) || row < 0 || row >= area.height())
            {
                continue;
            }

            crossings.clear();
            for (const Edge& edge : edges)
            {
                if (edge.top.y() < y && edge.bottom.y() > y)
                {
                    crossings.emplace_back(edge.getX(y), edge.winding);
                }
            }
            std::sort(crossings.begin(), crossings.end());
            int winding = 0;
            for (size_t j = 0; j + 1 < crossings.size(); ++j)
            {
                winding += crossings[j].second;
                if (fillRule == Qt::WindingFill ? winding == 0 : winding % 2 == 0)
                {
                    continue;
                }
                const double left = crossings[j].first;
                const double right = crossings[j + 1].first;
                for (int column = std::max(int(std::floor(left)) - area.left(), 0); column < area.width() && area.left() + column < right; ++column)
                {
                    const double pixel = area.left() + column;
                    coverage[size_t(row) * size_t(area.width()) + size_t(column)] += height * std::max(0.0, std::min(right, pixel + 1.0) - std::max(left, pixel));
                }
            }
        }
        return coverage;
    }

    /// Largest difference of the coverage from the expected one
    static double getError(const RasterCoverageImage& image, const std::vector<double>& expected)
    {
        double error = 0.0;
        for (size_t i = 0; i < expected.size(); ++i)
        {
            // Not a number is the largest error
            const double difference = std::abs(double(image.values[i]) - expected[i]);
            error = difference <= error ? error : (std::isnan(difference) ? 1000.0 : difference);
        }
        return error;
    }

    /// Part of each pixel, where the function is true, from samples x samples points
    static std::vector<double> getSampledCoverage(const std::function<bool(double, double)>& isInside, const QRect& area, int samples)
    {
        std::vector<double> coverage;
        for (int y = area.top(); y <= area.bottom(); ++y)
        {
            for (int x = area.left(); x <= area.right(); ++x)
            {
                int count = 0;
                for (int i = 0; i < samples * samples; ++i)
                {
                    count += isInside(x + (i % samples + 0.5) / samples, y + (i / samples + 0.5) / samples) ? 1 : 0;
                }
                coverage.push_back(double(count) / (samples * samples));
            }
        }
        return coverage;
    }

    static double getSum(const RasterCoverageImage& image)
    {
        double sum = 0.0;
        for (const float value : image.values)
        {
            sum += value;
        }
        return sum;
    }

    static double getDistance(const QPointF& point, const QPointF& start, const QPointF& end)
    {
        const QPointF direction = end - start;
        const double length = QPointF::dotProduct(direction, direction);
        const double position = length > 0.0 ? std::clamp(QPointF::dotProduct(point - start, direction) / length, 0.0, 1.0) : 0.0;
        const QPointF difference = point - start - direction * position;
        return std::hypot(difference.x(), difference.y());
    }

    static std::vector<Polygon> createRandomPolygons(std::mt19937& generator, int polygonCount, int pointCount, double size, double grid)
    {
        std::uniform_real_distribution<double> position(-0.2 * size, 1.2 * size);
        std::vector<Polygon> polygons(static_cast<size_t>(polygonCount));
        for (Polygon& polygon : polygons)
        {
            for (int i = 0; i < pointCount; ++i)
            {
                double x = position(generator);
                double y = position(generator);
                if (grid > 0.0)
                {
                    x = std::round(x / grid) * grid;
                    y = std::round(y / grid) * grid;
                }
                polygon.emplace_back(x, y);
            }
        }
        return polygons;
    }

    /// The same pixels computed by random parts of the area in a random order have to be the same bits
    static bool isIndependentOfDivision(const std::function<PDFRasterFill(const PDFRasterPlane&, PDFRasterShape::Workspace&)>& getCoverage, const QRect& area, std::mt19937& generator)
    {
        PDFRasterShape::Workspace workspace;
        const RasterCoverageImage whole = render(getCoverage, area, workspace);

        std::vector<QRect> parts = { area };
        for (int i = 0; i < 30; ++i)
        {
            const size_t index = std::uniform_int_distribution<size_t>(0, parts.size() - 1)(generator);
            const QRect part = parts[index];
            const bool isVertical = (generator() & 1) != 0;
            const int size = isVertical ? part.width() : part.height();
            if (size < 2)
            {
                continue;
            }
            const int first = std::uniform_int_distribution<int>(1, size - 1)(generator);
            parts[index] = isVertical ? QRect(part.left(), part.top(), first, part.height()) : QRect(part.left(), part.top(), part.width(), first);
            parts.push_back(isVertical ? QRect(part.left() + first, part.top(), size - first, part.height()) : QRect(part.left(), part.top() + first, part.width(), size - first));
        }
        std::shuffle(parts.begin(), parts.end(), generator);

        for (const QRect& part : parts)
        {
            const RasterCoverageImage image = render(getCoverage, part, workspace, 16 * int(generator() % 3));
            for (int y = part.top(); y <= part.bottom(); ++y)
            {
                for (int x = part.left(); x <= part.right(); ++x)
                {
                    if (std::bit_cast<quint32>(image.get(x, y)) != std::bit_cast<quint32>(whole.get(x, y)))
                    {
                        qWarning() << "Pixel" << x << y << "of the part" << part << image.get(x, y) << "whole" << whole.get(x, y);
                        return false;
                    }
                }
            }
        }
        return true;
    }

    static bool isIndependentOfDivision(const PDFRasterShape& shape, const QRect& area, std::mt19937& generator)
    {
        return isIndependentOfDivision([&shape](const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) { return shape.getCoverage(plane, workspace); }, area, generator);
    }
};

/// Definition of a stroke in the user space: the union of the rectangles of the segments, of the joins and of the caps (ISO 32000-2, 8.4.3)
struct RasterStrokeReference
{
    std::vector<QPointF> points;
    bool isClosed = false;
    double width = 1.0;
    Qt::PenJoinStyle join = Qt::SvgMiterJoin;
    Qt::PenCapStyle cap = Qt::FlatCap;
    double miterLimit = 10.0;

    static double dot(const QPointF& a, const QPointF& b) { return QPointF::dotProduct(a, b); }
    static double cross(const QPointF& a, const QPointF& b) { return a.x() * b.y() - a.y() * b.x(); }

    struct Segment
    {
        QPointF start;
        QPointF end;
        QPointF direction;
        double length = 0.0;
    };
    std::vector<Segment> segments;

    /// Creates the segments from the points
    void prepare()
    {
        for (size_t i = 0; i + (isClosed ? 0 : 1) < points.size(); ++i)
        {
            Segment segment{ points[i], points[(i + 1) % points.size()], QPointF(), 0.0 };
            segment.length = std::hypot(segment.end.x() - segment.start.x(), segment.end.y() - segment.start.y());
            segment.direction = (segment.end - segment.start) / segment.length;
            segments.push_back(segment);
        }
    }

    bool contains(const QPointF& point) const
    {
        const double radius = 0.5 * width;
        const double squaredRadius = radius * radius;
        for (size_t i = 0; i < segments.size(); ++i)
        {
            const auto& [start, end, direction, length] = segments[i];
            const double along = dot(point - start, direction);
            const double across = std::abs(cross(direction, point - start));
            const bool isFirst = !isClosed && i == 0;
            const bool isLast = !isClosed && i + 1 == segments.size();
            const double before = isFirst && cap == Qt::SquareCap ? radius : 0.0;
            const double after = isLast && cap == Qt::SquareCap ? radius : 0.0;
            if (across <= radius && along >= -before && along <= length + after)
            {
                return true;
            }
            if (cap == Qt::RoundCap && ((isFirst && along <= 0.0 && dot(point - start, point - start) <= squaredRadius) ||
                                        (isLast && along >= length && dot(point - end, point - end) <= squaredRadius)))
            {
                return true;
            }

            if (isLast)
            {
                continue;
            }
            const QPointF nextDirection = segments[(i + 1) % segments.size()].direction;
            const QPointF relative = point - end;

            // The wedge between the ends of the outer sides: in front of the end of this segment, behind the beginning of the next one
            const double side = cross(direction, nextDirection) > 0.0 ? -1.0 : 1.0;
            const QPointF normal(-direction.y() * side, direction.x() * side);
            const QPointF nextNormal(-nextDirection.y() * side, nextDirection.x() * side);
            if (dot(relative, direction) >= 0.0 && dot(relative, nextDirection) <= 0.0)
            {
                if (join == Qt::RoundJoin)
                {
                    if (dot(relative, relative) <= squaredRadius)
                    {
                        return true;
                    }
                    continue;
                }

                const QPointF middle = normal + nextNormal;
                const double middleLength = std::hypot(middle.x(), middle.y());
                // Angle between the segments: the sine of its half is the cosine of the half of the turn
                const double sine = 0.5 * middleLength;
                const bool isMiter = join != Qt::BevelJoin && sine > 0.0 && 1.0 / sine <= miterLimit;
                if (isMiter ? (dot(relative, normal) <= radius && dot(relative, nextNormal) <= radius) : (sine > 0.0 && dot(relative, middle / middleLength) <= radius * sine))
                {
                    return true;
                }
            }
        }
        return false;
    }
};

class RasterCoverageTest : public QObject
{
    Q_OBJECT

private slots:
    void rectangles();
    void triangles();
    void randomPolygons_data();
    void randomPolygons();
    void sameBitsForEveryDivision();
    void curvesInTolerance();
    void strokesByDefinition_data();
    void strokesByDefinition();
    void strokesOfCurves();

private:
    using Helper = RasterCoverageTestHelper;
    using Polygon = RasterCoverageTestHelper::Polygon;
    using Element = RasterCoverageTestHelper::Element;

    static constexpr QRect PAGE = QRect(0, 0, 24, 20);
};

void RasterCoverageTest::rectangles()
{
    std::mt19937 generator(1);
    std::uniform_real_distribution<double> position(-3.0, 27.0);
    for (int i = 0; i < 300; ++i)
    {
        double left = position(generator);
        double top = position(generator);
        double right = left + position(generator) / (i % 3 == 0 ? 30.0 : 1.0);
        double bottom = top + position(generator) / (i % 5 == 0 ? 30.0 : 1.0);
        if (i % 7 == 0)
        {
            left = std::round(left);
            bottom = std::round(bottom);
        }

        // The sides in the user space, turned by a quarter and mirrored in some cases
        const QTransform matrix = i % 2 == 0 ? QTransform(2.0, 0.0, 0.0, -4.0, 1.0, 8.0) : QTransform(0.0, 2.0, 4.0, 0.0, 1.0, 8.0);
        const QTransform inverted = matrix.inverted();
        Polygon points = Helper::createRectangle(left, top, right, bottom);
        for (QPointF& point : points)
        {
            point = inverted.map(point);
        }
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ points }), matrix, PAGE, false);

        // The area of the common part of the pixel and of the rectangle
        std::vector<double> expected;
        for (int y = 0; y < PAGE.height(); ++y)
        {
            for (int x = 0; x < PAGE.width(); ++x)
            {
                const double width = std::min(std::max(left, right), x + 1.0) - std::max(std::min(left, right), double(x));
                const double height = std::min(std::max(top, bottom), y + 1.0) - std::max(std::min(top, bottom), double(y));
                expected.push_back(std::max(width, 0.0) * std::max(height, 0.0));
            }
        }
        const RasterCoverageImage image = Helper::render(shape, PAGE);
        QVERIFY2(Helper::getError(image, expected) < Helper::ROUNDING, qPrintable(QString("%1: %2 %3 %4 %5, bounds %6 %7 %8 %9").arg(i).arg(left).arg(top).arg(right).arg(bottom).arg(shape.getBounds().left()).arg(shape.getBounds().top()).arg(shape.getBounds().width()).arg(shape.getBounds().height())));
        QCOMPARE(shape.isRectangle(), !shape.isEmpty());
    }
}

void RasterCoverageTest::triangles()
{
    // Areas of the pixels cut by the line x + y = 2.5 + position: a half of a square with the side d has d * d / 2
    for (const double offset : { 0.0, 0.25, 0.5, 0.9 })
    {
        const double size = 2.5 + offset;
        const Polygon triangle = { QPointF(0.0, 0.0), QPointF(size, 0.0), QPointF(0.0, size) };
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ triangle }), QTransform(), PAGE, false);
        const RasterCoverageImage image = Helper::render(shape, PAGE);
        QVERIFY(!shape.isRectangle());
        for (int y = 0; y < PAGE.height(); ++y)
        {
            for (int x = 0; x < PAGE.width(); ++x)
            {
                auto getArea = [](double side) { return side > 0.0 ? 0.5 * side * side : 0.0; };
                const double side = size - x - y;
                const double expected = getArea(side) - 2.0 * getArea(side - 1.0) + getArea(side - 2.0);
                QVERIFY(std::abs(image.get(x, y) - expected) < Helper::ROUNDING);
            }
        }
    }
}

void RasterCoverageTest::randomPolygons_data()
{
    QTest::addColumn<int>("polygonCount");
    QTest::addColumn<int>("pointCount");
    QTest::addColumn<double>("grid");

    QTest::newRow("triangles") << 1 << 3 << 0.0;
    QTest::newRow("crossed") << 1 << 7 << 0.0;
    QTest::newRow("more") << 4 << 5 << 0.0;
    // Vertices on edges, common edges, edges through the corners of pixels, more crossings at one point
    QTest::newRow("grid of quarters") << 3 << 5 << 0.25;
    QTest::newRow("grid of pixels") << 4 << 6 << 1.0;
    QTest::newRow("coarse grid") << 5 << 4 << 4.0;
}

void RasterCoverageTest::randomPolygons()
{
    QFETCH(int, polygonCount);
    QFETCH(int, pointCount);
    QFETCH(double, grid);

    std::mt19937 generator(2);
    double largestError = 0.0;
    for (int i = 0; i < 150; ++i)
    {
        const std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, polygonCount, pointCount, i % 3 == 0 ? 3.0 : 20.0, grid);
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(polygons, fillRule), QTransform(), PAGE, false);
            const double error = Helper::getError(Helper::render(shape, PAGE), Helper::getExactCoverage(polygons, fillRule, PAGE));
            QVERIFY(shape.isNormalized());
            QVERIFY2(error < Helper::ROUNDING, qPrintable(QString("%1 %2 %3").arg(i).arg(int(fillRule)).arg(error)));
            largestError = std::max(largestError, error);
        }
    }
    qInfo() << "Largest error" << largestError;
}

void RasterCoverageTest::sameBitsForEveryDivision()
{
    std::mt19937 generator(3);
    const QRect page(0, 0, 150, 130);
    for (int i = 0; i < 40; ++i)
    {
        const std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, 1 + i % 3, i % 4 == 0 ? 60 : 6, 140.0, 0.0);
        PDFRasterGeometry geometry = Helper::createGeometry(polygons, i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill);
        QVERIFY(Helper::isIndependentOfDivision(PDFRasterShape::createFill(geometry, QTransform(), page, false), page, generator));

        // The same points as curves
        geometry.elements.clear();
        geometry.points.resize(geometry.points.size() / 3 * 3 + (geometry.points.size() % 3 == 0 ? -2 : 1));
        geometry.elements.push_back(Element::Move);
        geometry.elements.insert(geometry.elements.end(), geometry.points.size() / 3, Element::Cubic);
        QVERIFY(Helper::isIndependentOfDivision(PDFRasterShape::createFill(geometry, QTransform(), page, false), page, generator));

        PDFRasterStroke stroke;
        stroke.width = 0.3 * i;
        stroke.join = i % 2 == 0 ? Qt::RoundJoin : Qt::SvgMiterJoin;
        QVERIFY(Helper::isIndependentOfDivision(PDFRasterShape::createStroke(geometry, stroke, QTransform(1.0, 0.1, 0.3, 0.9, 0.0, 0.0), page), page, generator));

        const PDFRasterGeometry rectangle = Helper::createGeometry({ Helper::createRectangle(polygons[0][0].x(), polygons[0][0].y(), polygons[0][1].x(), polygons[0][1].y()) });
        QVERIFY(Helper::isIndependentOfDivision(PDFRasterShape::createFill(rectangle, QTransform(), page, false), page, generator));
    }
}

void RasterCoverageTest::curvesInTolerance()
{
    // The reference is a polygon with 2000 points on each curve, computed by the same rasterizer, which is exact for polygons (randomPolygons)
    std::mt19937 generator(4);
    std::uniform_real_distribution<double> position(-5.0, 70.0);
    const QRect page(0, 0, 64, 64);
    double largestError = 0.0;
    for (int i = 0; i < 60; ++i)
    {
        PDFRasterGeometry geometry;
        geometry.fillRule = i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;
        geometry.elements = { Element::Move, Element::Cubic, Element::Cubic, Element::Close };
        const double scale = i % 3 == 0 ? 0.1 : 1.0;
        for (int j = 0; j < 7; ++j)
        {
            geometry.points.emplace_back(scale * position(generator), scale * position(generator));
        }
        Helper::finish(geometry);

        Polygon polygon;
        for (size_t curve = 0; curve < 2; ++curve)
        {
            for (int j = 0; j < 2000; ++j)
            {
                const double t = j / 2000.0;
                const double s = 1.0 - t;
                const QPointF* points = geometry.points.data() + 3 * curve;
                polygon.push_back(points[0] * s * s * s + points[1] * 3.0 * s * s * t + points[2] * 3.0 * s * t * t + points[3] * t * t * t);
            }
        }
        polygon.push_back(geometry.points.back());

        const RasterCoverageImage image = Helper::render(PDFRasterShape::createFill(geometry, QTransform(), page, false), page);
        const RasterCoverageImage reference = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ polygon }, geometry.fillRule), QTransform(), page, false), page);
        for (size_t j = 0; j < image.values.size(); ++j)
        {
            largestError = std::max(largestError, double(std::abs(image.values[j] - reference.values[j])));
        }
    }

    // Two curves, which cross a pixel along its diagonal, move the coverage at most by 2 * sqrt(2) * tolerance
    qInfo() << "Largest error" << largestError;
    QVERIFY(largestError > 0.0);
    QVERIFY(largestError < 2.0 * std::numbers::sqrt2 * PDFRasterShape::FLATTENING_TOLERANCE + Helper::ROUNDING);
}

void RasterCoverageTest::strokesByDefinition_data()
{
    QTest::addColumn<Qt::PenJoinStyle>("join");
    QTest::addColumn<Qt::PenCapStyle>("cap");
    QTest::addColumn<double>("miterLimit");

    QTest::newRow("miter-butt") << Qt::SvgMiterJoin << Qt::FlatCap << 10.0;
    QTest::newRow("small-miter-square") << Qt::SvgMiterJoin << Qt::SquareCap << 1.5;
    QTest::newRow("bevel-round") << Qt::BevelJoin << Qt::RoundCap << 10.0;
    QTest::newRow("round-round") << Qt::RoundJoin << Qt::RoundCap << 10.0;
    QTest::newRow("round-butt") << Qt::RoundJoin << Qt::FlatCap << 10.0;
}

void RasterCoverageTest::strokesByDefinition()
{
    QFETCH(Qt::PenJoinStyle, join);
    QFETCH(Qt::PenCapStyle, cap);
    QFETCH(double, miterLimit);

    std::mt19937 generator(5);
    std::uniform_real_distribution<double> position(2.0, 18.0);
    const QTransform matrix(1.1, 0.3, -0.4, 0.8, 4.0, -1.0);
    const QTransform inverted = matrix.inverted();
    for (int i = 0; i < 48; ++i)
    {
        RasterStrokeReference reference;
        reference.join = join;
        reference.cap = cap;
        reference.miterLimit = miterLimit;
        reference.isClosed = i % 2 == 1;
        reference.width = i % 4 < 2 ? 1.5 : 6.0;
        for (int j = 0; j < 3 + i % 4; ++j)
        {
            // Some segments are much shorter than the line width
            const bool isShort = i % 3 == 0 && j % 2 == 1;
            reference.points.push_back(isShort ? reference.points.back() + QPointF(0.05 * position(generator) - 0.5, 0.05 * position(generator) - 0.5)
                                               : QPointF(position(generator), position(generator)));
        }

        reference.prepare();

        PDFRasterStroke stroke;
        stroke.width = reference.width;
        stroke.join = join;
        stroke.cap = cap;
        stroke.miterLimit = miterLimit;
        const PDFRasterShape shape = PDFRasterShape::createStroke(Helper::createLine(reference.points, reference.isClosed), stroke, matrix, PAGE);

        auto isInside = [&](double x, double y) { return reference.contains(inverted.map(QPointF(x, y))); };
        constexpr int SAMPLES = 32;
        const std::vector<double> expected = Helper::getSampledCoverage(isInside, PAGE, SAMPLES);
        const double error = Helper::getError(Helper::render(shape, PAGE), expected);

        // Each of two sides in a pixel is not known better than to a half of a sample, and the arcs have their tolerance
        QVERIFY2(error < 1.5 / SAMPLES + 2.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1: %2").arg(i).arg(error)));
    }
}

void RasterCoverageTest::strokesOfCurves()
{
    // Points, whose distance from the curve is at most the half of the width. Caps and joins are round, so nothing else is in the stroke.
    std::mt19937 generator(6);
    std::uniform_real_distribution<double> position(3.0, 17.0);
    for (int i = 0; i < 12; ++i)
    {
        PDFRasterGeometry geometry;
        geometry.elements = { Element::Move, Element::Cubic };
        for (int j = 0; j < 4; ++j)
        {
            geometry.points.emplace_back(position(generator), position(generator));
        }
        if (i == 0)
        {
            // A cusp
            geometry.points = { QPointF(4.0, 14.0), QPointF(18.0, 3.0), QPointF(4.0, 3.0), QPointF(18.0, 14.0) };
        }
        Helper::finish(geometry);

        std::vector<QPointF> center;
        for (int j = 0; j <= 300; ++j)
        {
            const double t = j / 300.0;
            const double s = 1.0 - t;
            center.push_back(geometry.points[0] * s * s * s + geometry.points[1] * 3.0 * s * s * t + geometry.points[2] * 3.0 * s * t * t + geometry.points[3] * t * t * t);
        }

        PDFRasterStroke stroke;
        stroke.width = i % 3 == 0 ? 8.0 : 1.3;
        stroke.join = Qt::RoundJoin;
        stroke.cap = Qt::RoundCap;
        auto isInside = [&](double x, double y)
        {
            const QPointF point(x, y);
            for (size_t j = 1; j < center.size(); ++j)
            {
                if (Helper::getDistance(point, center[j - 1], center[j]) <= 0.5 * stroke.width)
                {
                    return true;
                }
            }
            return false;
        };
        constexpr int SAMPLES = 16;
        const double error = Helper::getError(Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE), Helper::getSampledCoverage(isInside, PAGE, SAMPLES));
        QVERIFY2(error < 1.0 / SAMPLES + 2.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1: %2").arg(i).arg(error)));
    }
}

QTEST_GUILESS_MAIN(RasterCoverageTest)

#include "tst_rastercoveragetest.moc"
