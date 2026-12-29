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
    void largeOutlines_data();
    void largeOutlines();
    void crowdedCell();
    void dashes();
    void zeroLengthLines();
    void closedAndOpenLines();
    void widthsOfLines();
    void thinAreas();
    void largeCurves();
    void hugeCoordinates();
    void invalidNumbers();
    void incompleteGeometry();
    void hostileComplexity();
    void cachedOutlines();
    void emptyAndFullAreas();
    void partsOfPlane();

private:
    using Helper = RasterCoverageTestHelper;
    using Polygon = RasterCoverageTestHelper::Polygon;
    using Element = RasterCoverageTestHelper::Element;

    static constexpr QRect PAGE = QRect(0, 0, 24, 20);

    /// Coverage of the union of rectangles (left, top, right, bottom), which do not overlap
    static std::vector<double> getRectangleCoverage(const std::vector<std::array<double, 4>>& rectangles, const QRect& area = PAGE);

    static PDFRasterStroke createPen(double width, Qt::PenCapStyle cap = Qt::FlatCap, const std::vector<PDFReal>& dash = { }, double phase = 0.0);
};

std::vector<double> RasterCoverageTest::getRectangleCoverage(const std::vector<std::array<double, 4>>& rectangles, const QRect& area)
{
    std::vector<double> coverage;
    for (int y = area.top(); y <= area.bottom(); ++y)
    {
        for (int x = area.left(); x <= area.right(); ++x)
        {
            double value = 0.0;
            for (const auto& [left, top, right, bottom] : rectangles)
            {
                value += std::max(0.0, std::min(right, x + 1.0) - std::max(left, double(x))) * std::max(0.0, std::min(bottom, y + 1.0) - std::max(top, double(y)));
            }
            coverage.push_back(value);
        }
    }
    return coverage;
}

PDFRasterStroke RasterCoverageTest::createPen(double width, Qt::PenCapStyle cap, const std::vector<PDFReal>& dash, double phase)
{
    PDFRasterStroke stroke;
    stroke.width = width;
    stroke.cap = cap;
    stroke.dash = PDFLineDashPattern(dash, phase);
    return stroke;
}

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

void RasterCoverageTest::largeOutlines_data()
{
    QTest::addColumn<double>("grid");
    QTest::addColumn<bool>("isCut");

    QTest::newRow("random") << 0.0 << false;
    // Lines along the sides of the cells, 128 x 64 pixels, and vertices in their corners
    QTest::newRow("grid of cells") << 64.0 << false;
    QTest::newRow("cut by the page") << 0.0 << true;
}

void RasterCoverageTest::largeOutlines()
{
    QFETCH(double, grid);
    QFETCH(bool, isCut);

    // Each side of a polygon is divided to thousands of parts: the area is the same, but the outline is normalized by cells
    std::mt19937 generator(7);
    const QRect page = isCut ? QRect(60, 40, 300, 200) : QRect(0, 0, 400, 280);
    for (int i = 0; i < 12; ++i)
    {
        std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, 1 + i % 2, 4 + i % 3, 300.0, grid);
        if (isCut)
        {
            polygons[0][0] = QPointF(-1500.0, 100.0);
            polygons[0][1] = QPointF(200.0, 1700.0);
        }
        std::vector<Polygon> dividedPolygons;
        for (const Polygon& polygon : polygons)
        {
            Polygon& dividedPolygon = dividedPolygons.emplace_back();
            for (size_t j = 0; j < polygon.size(); ++j)
            {
                const QPointF& start = polygon[j];
                const QPointF& end = polygon[(j + 1) % polygon.size()];
                const int count = isCut ? 30000 : 1200;
                for (int k = 0; k < count; ++k)
                {
                    dividedPolygon.push_back(start + (end - start) * (double(k) / count));
                }
            }
        }

        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(dividedPolygons, fillRule), QTransform(), page, true);
            QVERIFY(!shape.isNormalized());
            const double error = Helper::getError(Helper::render(shape, page), Helper::getExactCoverage(polygons, fillRule, page));
            QVERIFY2(error < Helper::ROUNDING, qPrintable(QString("%1 %2").arg(i).arg(error)));
            QVERIFY(Helper::isIndependentOfDivision(shape, page, generator));
        }
    }
}

void RasterCoverageTest::crowdedCell()
{
    // A scribble of 700 lines in one cell has about 700 * 700 / 6 crossings, far over the limit. A square on its right side is crossed by nothing
    // and stays exact. It is there 301 times: the winding number does not fit into the 32 bits of a row.
    std::mt19937 generator(8);
    std::uniform_real_distribution<double> positionX(1.0, 90.0);
    std::uniform_real_distribution<double> positionY(1.0, 60.0);
    std::vector<Polygon> polygons(1);
    for (int i = 0; i < 700; ++i)
    {
        polygons[0].emplace_back(positionX(generator), positionY(generator));
    }
    polygons.insert(polygons.end(), 301, Helper::createRectangle(100.5, 10.0, 110.0, 20.0));

    const QRect page(0, 0, 200, 100);
    for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
    {
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(polygons, fillRule), QTransform(), page, false);
        QVERIFY(!shape.isNormalized());
        const RasterCoverageImage image = Helper::render(shape, page);
        for (const float value : image.values)
        {
            QVERIFY(value >= 0.0f && value <= 1.0f);
        }
        QCOMPARE(image.get(105, 15), 1.0f);
        QCOMPARE(image.get(95, 15), 0.0f);
        QCOMPARE(image.get(112, 15), 0.0f);
        QCOMPARE(image.get(0, 0), 0.0f);
        // 301 halves: limited to 1 by the nonzero rule, 150.5 is folded to 0.5 by the even-odd one
        QVERIFY(std::abs(image.get(100, 15) - (fillRule == Qt::WindingFill ? 1.0 : 0.5)) < Helper::ROUNDING);
        QVERIFY(Helper::isIndependentOfDivision(shape, page, generator));
    }
}

void RasterCoverageTest::dashes()
{
    const PDFRasterGeometry line = Helper::createLine({ QPointF(1.0, 5.25), QPointF(21.0, 5.25) });

    // Dashes 3, gaps 2, the first dash is without its first 1: 1-3, 5-8, 10-13, 15-18, 20-21
    PDFRasterShape shape = PDFRasterShape::createStroke(line, createPen(1.0, Qt::FlatCap, { 3.0, 2.0 }, 1.0), QTransform(), PAGE);
    QVERIFY(Helper::getError(Helper::render(shape, PAGE), getRectangleCoverage({ { 1.0, 4.75, 3.0, 5.75 }, { 5.0, 4.75, 8.0, 5.75 }, { 10.0, 4.75, 13.0, 5.75 }, { 15.0, 4.75, 18.0, 5.75 }, { 20.0, 4.75, 21.0, 5.75 } })) < Helper::ROUNDING);

    // An odd array: 4.5 and 4.5 by turns; projecting caps add the half of the width 1
    shape = PDFRasterShape::createStroke(line, createPen(1.0, Qt::SquareCap, { 4.5 }), QTransform(), PAGE);
    QVERIFY(Helper::getError(Helper::render(shape, PAGE), getRectangleCoverage({ { 0.5, 4.75, 6.0, 5.75 }, { 9.5, 4.75, 15.0, 5.75 }, { 18.5, 4.75, 21.5, 5.75 } })) < Helper::ROUNDING);

    // The dashes are in the user space, also for the line width 0, whose width is one pixel
    shape = PDFRasterShape::createStroke(Helper::createLine({ QPointF(0.0, 1.0), QPointF(10.0, 1.0) }), createPen(0.0, Qt::FlatCap, { 2.0, 3.0 }), QTransform(2.0, 0.0, 0.0, 8.0, 1.0, 1.0), PAGE);
    QVERIFY(Helper::getError(Helper::render(shape, PAGE), getRectangleCoverage({ { 1.0, 8.5, 5.0, 9.5 }, { 11.0, 8.5, 15.0, 9.5 } })) < Helper::ROUNDING);

    // Dashes along a curve: the length of the semicircle by one cubic curve is from its many points
    PDFRasterGeometry curve;
    curve.elements = { Element::Move, Element::Cubic };
    curve.points = { QPointF(4.0, 16.0), QPointF(4.0, 0.0), QPointF(20.0, 0.0), QPointF(20.0, 16.0) };
    Helper::finish(curve);
    double length = 0.0;
    QPointF previous = curve.points[0];
    for (int i = 1; i <= 10000; ++i)
    {
        const double t = i / 10000.0;
        const double s = 1.0 - t;
        const QPointF point = curve.points[0] * s * s * s + curve.points[1] * 3.0 * s * s * t + curve.points[2] * 3.0 * s * t * t + curve.points[3] * t * t * t;
        length += std::hypot(point.x() - previous.x(), point.y() - previous.y());
        previous = point;
    }
    // Exactly the first and the last quarter are painted
    shape = PDFRasterShape::createStroke(curve, createPen(1.0, Qt::FlatCap, { 0.25 * length, 0.5 * length }), QTransform(), PAGE);
    const double sum = Helper::getSum(Helper::render(shape, PAGE));
    QVERIFY2(std::abs(sum - 0.5 * length) < 0.02, qPrintable(QString("%1 %2").arg(sum).arg(length)));
}

void RasterCoverageTest::zeroLengthLines()
{
    // ISO 32000-2, 8.5.3.2: a point has round caps only, a circle. A single operator m paints nothing.
    PDFRasterGeometry closedPoint;
    closedPoint.elements = { Element::Move, Element::Close };
    closedPoint.points = { QPointF(8.0, 9.0) };
    PDFRasterGeometry point = closedPoint;
    point.elements = { Element::Move, Element::Line };
    point.points.push_back(point.points.front());
    PDFRasterGeometry movedPoint = closedPoint;
    movedPoint.elements = { Element::Move };

    const double area = std::numbers::pi * 3.0 * 3.0;
    for (const PDFRasterGeometry& geometry : { closedPoint, point })
    {
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, createPen(6.0, Qt::RoundCap), QTransform(), PAGE), PAGE);
        // The circle is a polygon inside of it and two circles in the distance of 1/100 of the width
        QVERIFY(std::abs(Helper::getSum(image) - area) < 2.0 * std::numbers::pi * 3.0 * PDFRasterShape::FLATTENING_TOLERANCE + 0.06 * 6.0);
        QCOMPARE(image.get(8, 9), 1.0f);
        QVERIFY(PDFRasterShape::createStroke(geometry, createPen(6.0, Qt::SquareCap), QTransform(), PAGE).isEmpty());
        QVERIFY(PDFRasterShape::createStroke(geometry, createPen(6.0, Qt::FlatCap), QTransform(), PAGE).isEmpty());
    }
    QVERIFY(PDFRasterShape::createStroke(movedPoint, createPen(6.0, Qt::RoundCap), QTransform(), PAGE).isEmpty());

    // Dashes of zero length (8.4.3.6): projecting caps are squares, butt caps nothing
    const PDFRasterGeometry line = Helper::createLine({ QPointF(4.0, 5.0), QPointF(18.0, 5.0) });
    const PDFRasterShape squares = PDFRasterShape::createStroke(line, createPen(2.0, Qt::SquareCap, { 0.0, 6.0 }), QTransform(), PAGE);
    // The dash stands for a point by 1/100 of the width
    QVERIFY(Helper::getError(Helper::render(squares, PAGE), getRectangleCoverage({ { 3.0, 4.0, 5.0, 6.0 }, { 9.0, 4.0, 11.0, 6.0 }, { 15.0, 4.0, 17.0, 6.0 } })) < 0.011);
    QVERIFY(PDFRasterShape::createStroke(line, createPen(2.0, Qt::FlatCap, { 0.0, 6.0 }), QTransform(), PAGE).isEmpty());
}

void RasterCoverageTest::closedAndOpenLines()
{
    // A square with the corner [5, 5]: the pixel [4, 4] belongs only to the join in the corner
    const Polygon square = { QPointF(5.0, 5.0), QPointF(15.0, 5.0), QPointF(15.0, 15.0), QPointF(5.0, 15.0) };
    Polygon returning = square;
    returning.push_back(square.front());

    // 40 = 3 * (8 + 3) + 7, so the line ends in a dash
    for (const std::vector<PDFReal>& dash : { std::vector<PDFReal>(), std::vector<PDFReal>{ 8.0, 3.0 } })
    {
        const RasterCoverageImage closed = Helper::render(PDFRasterShape::createStroke(Helper::createLine(square, true), createPen(2.0, Qt::FlatCap, dash), QTransform(), PAGE), PAGE);
        QCOMPARE(closed.get(4, 4), 1.0f);
        QCOMPARE(closed.get(5, 4), 1.0f);

        // Only the operator h closes a path (8.5.2.1), the return to the first point does not
        const RasterCoverageImage open = Helper::render(PDFRasterShape::createStroke(Helper::createLine(returning, false), createPen(2.0, Qt::FlatCap, dash), QTransform(), PAGE), PAGE);
        QCOMPARE(open.get(4, 4), 0.0f);
        QCOMPARE(open.get(5, 4), 1.0f);

        // Both at once
        const RasterCoverageImage both = Helper::render(PDFRasterShape::createStroke(Helper::createLine(returning, true), createPen(2.0, Qt::FlatCap, dash), QTransform(), PAGE), PAGE);
        QCOMPARE(both.get(4, 4), 1.0f);
    }
}

void RasterCoverageTest::widthsOfLines()
{
    const PDFRasterGeometry horizontalLine = Helper::createLine({ QPointF(2.0, 10.0), QPointF(20.0, 10.0) });
    const PDFRasterGeometry verticalLine = Helper::createLine({ QPointF(10.0, 2.0), QPointF(10.0, 18.0) });
    auto getWidth = [&](const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& matrix, double length)
    {
        return Helper::getSum(Helper::render(PDFRasterShape::createStroke(geometry, stroke, matrix, QRect(0, 0, 40, 40)), QRect(0, 0, 40, 40))) / length;
    };
    PDFRasterStroke filledToo = createPen(0.02);
    filledToo.isFilledToo = true;
    PDFRasterStroke filledHairline = createPen(0.0);
    filledHairline.isFilledToo = true;

    // The rule of PDFDeviceGeometry
    QVERIFY(std::abs(getWidth(horizontalLine, createPen(0.5), QTransform(), 18.0) - 0.5) < 1e-3);
    QVERIFY(std::abs(getWidth(horizontalLine, createPen(0.0), QTransform::fromScale(1.5, 0.5), 27.0) - 1.0) < 1e-3);
    QVERIFY(std::abs(getWidth(horizontalLine, createPen(0.02), QTransform(), 18.0) - 0.1) < 1e-3);
    QVERIFY(std::abs(getWidth(horizontalLine, filledToo, QTransform(), 18.0) - 0.02) < 1e-3);
    QVERIFY(std::abs(getWidth(horizontalLine, filledHairline, QTransform(), 18.0) - 1.0) < 1e-3);

    // A pen of 0.5 x 0.01 pixel: only its short axis is lengthened
    const QTransform flat = QTransform::fromScale(1.0, 0.02);
    QVERIFY(std::abs(getWidth(horizontalLine, createPen(0.5), flat, 18.0) - 0.1) < 1e-3);
    QVERIFY(std::abs(getWidth(verticalLine, createPen(0.5), flat, 0.32) - 0.5) < 1e-2);

    // QPen refuses this width
    const PDFRasterGeometry largeLine = Helper::createLine({ QPointF(20000.0, 100000.0), QPointF(200000.0, 100000.0) });
    QVERIFY(std::abs(getWidth(largeLine, createPen(40000.0), QTransform::fromScale(1e-4, 1e-4), 18.0) - 4.0) < 1e-3);
    // A negative width is not allowed, it is taken as 0
    QVERIFY(std::abs(getWidth(horizontalLine, createPen(-3.0), QTransform(), 18.0) - 1.0) < 1e-3);
}

void RasterCoverageTest::thinAreas()
{
    auto getArea = [](const std::vector<Polygon>& polygons, bool isWidened, Qt::FillRule fillRule = Qt::WindingFill)
    {
        return Helper::getSum(Helper::render(PDFRasterShape::createFill(Helper::createGeometry(polygons, fillRule), QTransform(), PAGE, isWidened), PAGE));
    };

    // The rule of PDFDeviceGeometry: 0.1 pixel, without an area 0.25 pixel
    const Polygon thin = Helper::createRectangle(2.0, 5.0, 12.0, 5.02);
    const Polygon line = { QPointF(2.0, 8.0), QPointF(12.0, 8.0) };
    const Polygon thick = Helper::createRectangle(2.0, 10.0, 12.0, 15.0);
    QVERIFY(std::abs(getArea({ thin }, true) - 1.0) < 1e-3);
    QVERIFY(std::abs(getArea({ thin }, false) - 0.2) < 1e-3);
    QVERIFY(std::abs(getArea({ line }, true) - 2.5) < 1e-3);
    QCOMPARE(getArea({ line }, false), 0.0);
    QVERIFY(std::abs(getArea({ thick }, true) - 50.0) < 1e-3);
    QVERIFY(std::abs(getArea({ thin, thick, line }, true) - 53.5) < 1e-3);

    // The widened line goes 2 pixels into the thick rectangle and 4 out of it: the common part is counted once
    const Polygon crossing = Helper::createRectangle(10.0, 12.0, 16.0, 12.01);
    for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
    {
        QVERIFY(std::abs(getArea({ thick, crossing }, true, fillRule) - 50.4) < 1e-3);
    }

    // Subpaths with an area much smaller than their box, but not thin
    Polygon spiral;
    for (int i = 0; i < 40; ++i)
    {
        spiral.emplace_back(10.0 + 0.2 * i * std::cos(0.8 * i), 10.0 + 0.2 * i * std::sin(0.8 * i));
    }
    QCOMPARE(getArea({ spiral }, true), getArea({ spiral }, false));
}

void RasterCoverageTest::largeCurves()
{
    // The parabola y = 10 + (x - 12)^2 / (2 * radius) as one curve, which is much larger than the page. The curve with the control points of
    // x(t) = 12 + size * (2t - 1), y(t) = 10 + (x(t) - 12)^2 / (2 * radius) is exact.
    for (const double size : { 500.0, 1.0e5, 1.0e7 })
    {
        const double height = 0.02 * size;
        const double radius = size * size / (2.0 * height);
        PDFRasterGeometry geometry;
        geometry.elements = { Element::Move, Element::Cubic, Element::Close };
        geometry.points = { QPointF(12.0 - size, 10.0 + height), QPointF(12.0 - size / 3.0, 10.0 - height / 3.0), QPointF(12.0 + size / 3.0, 10.0 - height / 3.0), QPointF(12.0 + size, 10.0 + height) };
        Helper::finish(geometry);

        // The area is over the parabola; the pixel is divided to columns
        std::vector<double> expected;
        std::vector<double> expectedStroke;
        for (int y = 0; y < PAGE.height(); ++y)
        {
            for (int x = 0; x < PAGE.width(); ++x)
            {
                double area = 0.0;
                double strokeArea = 0.0;
                for (int i = 0; i < 100; ++i)
                {
                    const double distance = x + (i + 0.5) / 100.0 - 12.0;
                    const double curve = 10.0 + distance * distance / (2.0 * radius);
                    // The width of the line along y
                    const double half = 1.5 * std::hypot(1.0, distance / radius);
                    area += std::clamp(y + 1.0 - curve, 0.0, 1.0) / 100.0;
                    strokeArea += std::max(0.0, std::min(curve + half, y + 1.0) - std::max(curve - half, double(y))) / 100.0;
                }
                expected.push_back(area);
                expectedStroke.push_back(strokeArea);
            }
        }
        const double error = Helper::getError(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE), expected);
        QVERIFY2(error < 1.5 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1: %2").arg(size).arg(error)));

        geometry.elements.pop_back();
        const PDFRasterShape stroke = PDFRasterShape::createStroke(geometry, createPen(3.0), QTransform(), PAGE);
        const double strokeError = Helper::getError(Helper::render(stroke, PAGE), expectedStroke);
        QVERIFY2(strokeError < 3.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1: %2").arg(size).arg(strokeError)));
        // The part outside of the page is not divided
        QVERIFY(stroke.getEdgeCount() < 2000);
    }
}

void RasterCoverageTest::hugeCoordinates()
{
    const std::vector<double> fullPage(size_t(PAGE.width() * PAGE.height()), 1.0);
    for (const double size : { 1.0e4, 1.0e10, 1.0e30, 1.0e200, 1.0e307 })
    {
        // A rectangle with the left side in the page, a triangle with the diagonal x = y, whose upper right half is painted
        const Polygon rectangle = Helper::createRectangle(3.5, -size, size, size);
        QVERIFY(Helper::getError(Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ rectangle }), QTransform(), PAGE, true), PAGE), getRectangleCoverage({ { 3.5, 0.0, 24.0, 20.0 } })) < Helper::ROUNDING);
        const Polygon triangle = { QPointF(-size, -size), QPointF(size, -size), QPointF(size, size) };
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ triangle }), QTransform(), PAGE, true), PAGE);
        QCOMPARE(image.get(12, 4), 1.0f);
        QCOMPARE(image.get(4, 12), 0.0f);
        if (size < 1.0e12)
        {
            QVERIFY(std::abs(image.get(7, 7) - 0.5) < 1e-3);
        }

        // A line through the page and a pen as large
        const RasterCoverageImage line = Helper::render(PDFRasterShape::createStroke(Helper::createLine({ QPointF(-size, 5.0), QPointF(size, 5.0) }), createPen(2.0), QTransform(), PAGE), PAGE);
        if (size < 1.0e150)
        {
            QVERIFY(Helper::getError(line, getRectangleCoverage({ { 0.0, 4.0, 24.0, 6.0 } })) < 1e-3);
        }
        if (size < 1.0e9)
        {
            const PDFRasterShape pen = PDFRasterShape::createStroke(Helper::createLine({ QPointF(5.0, 5.0), QPointF(6.0, 6.0) }), createPen(size, Qt::RoundCap), QTransform(), PAGE);
            QCOMPARE(Helper::getError(Helper::render(pen, PAGE), fullPage), 0.0);
        }
    }

    // Outside of the page on each side
    for (const QPointF& offset : { QPointF(-1.0e5, 0.0), QPointF(1.0e5, 0.0), QPointF(0.0, -1.0e5), QPointF(0.0, 1.0e5), QPointF(30.0, 0.0), QPointF(0.0, 30.0) })
    {
        const PDFRasterGeometry triangle = Helper::createGeometry({ { offset, offset + QPointF(5.0, 0.0), offset + QPointF(0.0, 5.0) } });
        QVERIFY(PDFRasterShape::createFill(triangle, QTransform(), PAGE, true).isEmpty());
        QVERIFY(PDFRasterShape::createFill(triangle, QTransform(), PAGE, false).isEmpty());
        QVERIFY(PDFRasterShape::createStroke(triangle, createPen(1.0), QTransform(), PAGE).isEmpty());
    }

    // A page, which does not begin at zero
    const QRect page(-50, -30, 40, 20);
    const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ Helper::createRectangle(-45.5, -100.0, -20.0, -15.5) }), QTransform(), page, false);
    QCOMPARE(shape.getBounds(), QRect(-46, -30, 26, 15));
    QVERIFY(Helper::getError(Helper::render(shape, page), getRectangleCoverage({ { -45.5, -30.0, -20.0, -15.5 } }, page)) < Helper::ROUNDING);
    std::mt19937 generator(9);
    std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, 2, 5, 40.0, 0.0);
    for (Polygon& polygon : polygons)
    {
        for (QPointF& point : polygon)
        {
            point += QPointF(-50.0, -30.0);
        }
    }
    const PDFRasterShape movedShape = PDFRasterShape::createFill(Helper::createGeometry(polygons), QTransform(), page, false);
    QVERIFY(Helper::getError(Helper::render(movedShape, page), Helper::getExactCoverage(polygons, Qt::WindingFill, page)) < Helper::ROUNDING);
}

void RasterCoverageTest::invalidNumbers()
{
    constexpr double NAN_VALUE = std::numeric_limits<double>::quiet_NaN();
    constexpr double INFINITE = std::numeric_limits<double>::infinity();
    const Polygon square = Helper::createRectangle(2.0, 2.0, 10.0, 10.0);
    for (const double value : { NAN_VALUE, INFINITE, -INFINITE })
    {
        for (size_t count : { size_t(3), size_t(4) })
        {
            Polygon polygon(square.cbegin(), square.cbegin() + count);
            polygon[1].setX(value);
            QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), PAGE, true).isEmpty());
            QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), PAGE, false).isEmpty());
            QVERIFY(PDFRasterShape::createStroke(Helper::createLine(polygon), createPen(1.0), QTransform(), PAGE).isEmpty());
        }

        const PDFRasterGeometry geometry = Helper::createGeometry({ square });
        for (const QTransform& matrix : { QTransform(value, 0.0, 0.0, 1.0, 0.0, 0.0), QTransform(1.0, 0.0, 0.0, 1.0, value, 0.0) })
        {
            QVERIFY(PDFRasterShape::createFill(geometry, matrix, PAGE, true).isEmpty());
            QVERIFY(PDFRasterShape::createStroke(geometry, createPen(1.0), matrix, PAGE).isEmpty());
        }
        QVERIFY(PDFRasterShape::createStroke(geometry, createPen(value), QTransform(), PAGE).isEmpty());
    }

    // The numbers overflow only in the matrix
    QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ { QPointF(1e200, 0.0), QPointF(0.0, 1e200), QPointF(-1e200, 0.0) } }), QTransform::fromScale(1e200, 1e200), PAGE, true).isEmpty());

    // A singular matrix and a matrix with a perspective
    QCOMPARE(Helper::getSum(Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ square }), QTransform(1.0, 1.0, 1.0, 1.0, 0.0, 0.0), PAGE, false), PAGE)), 0.0);
    QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ square }), QTransform(1.0, 0.0, 0.1, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0), PAGE, true).isEmpty());
    QVERIFY(PDFRasterShape::createStroke(Helper::createGeometry({ square }), createPen(1.0), QTransform(1.0, 0.0, 0.1, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0), PAGE).isEmpty());
    QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ square }), QTransform(), QRect(), true).isEmpty());
    QVERIFY(PDFRasterShape::createStroke(Helper::createGeometry({ square }), createPen(1.0), QTransform(), QRect()).isEmpty());
}

void RasterCoverageTest::incompleteGeometry()
{
    // Nothing, a point, a line and lines without a beginning
    for (const std::vector<Element>& elements : { std::vector<Element>(), { Element::Close }, { Element::Move }, { Element::Move, Element::Line }, { Element::Line, Element::Line, Element::Line, Element::Close } })
    {
        PDFRasterGeometry geometry;
        geometry.elements = elements;
        geometry.points = { QPointF(1.0, 1.0), QPointF(9.0, 1.0), QPointF(9.0, 9.0) };
        QVERIFY(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false).isEmpty());
        if (elements.size() != 2)
        {
            QVERIFY(PDFRasterShape::createStroke(geometry, createPen(1.0), QTransform(), PAGE).isEmpty());
        }
        geometry.points.clear();
        QVERIFY(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false).isEmpty());
        QVERIFY(PDFRasterShape::createFill(geometry, QTransform(), PAGE, true).isEmpty());
        QVERIFY(PDFRasterShape::createStroke(geometry, createPen(1.0), QTransform(), PAGE).isEmpty());
    }

    // The last curve has not all its points, the triangle before it is painted: 8 * 8 / 2
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Line, Element::Line, Element::Close, Element::Cubic };
    geometry.points = { QPointF(1.0, 1.0), QPointF(9.0, 1.0), QPointF(9.0, 9.0), QPointF(20.0, 20.0) };
    QVERIFY(std::abs(Helper::getSum(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE)) - 32.0) < 1e-3);

    // The second subpath has no operator m: it begins at the beginning of the first one, [1, 1] (ISO 32000-2, 8.5.2.1)
    geometry.elements = { Element::Move, Element::Line, Element::Line, Element::Close, Element::Close, Element::Line, Element::Line };
    geometry.points = { QPointF(1.0, 1.0), QPointF(9.0, 1.0), QPointF(9.0, 9.0), QPointF(1.0, 18.0), QPointF(9.0, 18.0) };
    // The triangle with the base 8 and the height 17
    QVERIFY(std::abs(Helper::getSum(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE)) -
                     Helper::getSum(Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ { geometry.points[0], geometry.points[1], geometry.points[2] }, { geometry.points[0], geometry.points[3], geometry.points[4] } }), QTransform(), PAGE, false), PAGE))) < 1e-6);
    const Polygon second = { geometry.points[0], geometry.points[3], geometry.points[4] };
    const std::vector<double> expected = Helper::getExactCoverage({ { geometry.points[0], geometry.points[1], geometry.points[2] }, second }, Qt::WindingFill, PAGE);
    QVERIFY(Helper::getError(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE), expected) < Helper::ROUNDING);
}

void RasterCoverageTest::hostileComplexity()
{
    // Time and memory have to be limited; the values have to stay from 0 to 1. The numbers are measured on a common computer with a large reserve.
    const QRect page(0, 0, 4000, 3000);
    const QRect tile(1920, 1408, 128, 128);
    std::mt19937 generator(10);
    std::uniform_real_distribution<double> position(0.0, 4000.0);
    QElapsedTimer timer;
    timer.start();

    Polygon scribble;
    for (int i = 0; i < 200000; ++i)
    {
        scribble.emplace_back(position(generator), position(generator));
    }
    const PDFRasterShape fill = PDFRasterShape::createFill(Helper::createGeometry({ scribble }, Qt::OddEvenFill), QTransform(), page, true);
    QCOMPARE(fill.getEdgeCount(), size_t(200000));
    QVERIFY(fill.getDataSize() < 400000000);

    // The last short dashes would be 4 * 10^8, a solid line takes their place
    const PDFRasterShape dashes = PDFRasterShape::createStroke(Helper::createLine(Polygon(scribble.cbegin(), scribble.cbegin() + 2000)), createPen(2.0, Qt::RoundCap, { 0.01, 0.01 }), QTransform(), page);
    QVERIFY(dashes.getEdgeCount() < 200000);

    // Round joins of a wide pen: the points of the arcs have a limit
    const PDFRasterShape arcs = PDFRasterShape::createStroke(Helper::createLine(Polygon(scribble.cbegin(), scribble.cbegin() + 20000)), [&]()
    {
        PDFRasterStroke stroke = createPen(3000.0, Qt::RoundCap);
        stroke.join = Qt::RoundJoin;
        return stroke;
    }(), QTransform(), page);
    QVERIFY(arcs.getEdgeCount() < 2000000);

    for (const PDFRasterShape& shape : { fill, dashes, arcs })
    {
        for (const float value : Helper::render(shape, tile).values)
        {
            QVERIFY(value >= 0.0f && value <= 1.0f);
        }
    }
    // Every pixel is in the wide line
    QCOMPARE(Helper::getSum(Helper::render(arcs, tile)), 128.0 * 128.0);

    // Curves with 4 * 10^6 points by the usual tolerance
    PDFRasterGeometry curves;
    const QRect largePage(0, 0, 200000, 200000);
    for (int i = 0; i < 600; ++i)
    {
        curves.elements.push_back(i == 0 ? Element::Move : Element::Cubic);
        for (int j = i == 0 ? 2 : 0; j < 3; ++j)
        {
            curves.points.emplace_back(50.0 * position(generator), 50.0 * position(generator));
        }
    }
    Helper::finish(curves);
    const PDFRasterShape curveShape = PDFRasterShape::createFill(curves, QTransform(), largePage, false);
    QVERIFY(curveShape.getEdgeCount() > 200000 && curveShape.getEdgeCount() < 1200000);
    const PDFRasterShape curveStroke = PDFRasterShape::createStroke(curves, createPen(2.0), QTransform(), largePage);
    QVERIFY(curveStroke.getEdgeCount() > 200000 && curveStroke.getEdgeCount() < 1200000);

    bool isNumber = false;
    const int factor = qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR", &isNumber);
    QVERIFY2(timer.elapsed() < 30000 * (isNumber ? std::max(factor, 1) : 1), qPrintable(QString::number(timer.elapsed())));
}

void RasterCoverageTest::cachedOutlines()
{
    std::mt19937 generator(11);
    std::uniform_real_distribution<double> position(0.0, 60.0);
    const QRect page(0, 0, 80, 80);
    std::vector<PDFRasterGeometry> outlines;
    for (int i = 0; i < 4; ++i)
    {
        PDFRasterGeometry outline;
        outline.elements = { Element::Move, Element::Cubic, Element::Cubic, Element::Close };
        for (int j = 0; j < 7; ++j)
        {
            outline.points.emplace_back(0.01 * position(generator), 0.01 * position(generator));
        }
        Helper::finish(outline);
        outlines.push_back(outline);
    }

    PDFRasterOutlineCache cache;
    for (int i = 0; i < 200; ++i)
    {
        // Two sizes, turned or not, any position, also out of the page
        const double scale = i % 3 == 0 ? 20.0 : 35.0;
        const QTransform matrix(scale, i % 5 == 0 ? 5.0 : 0.0, 0.0, -scale, position(generator) - 10.0, position(generator) + 20.0);
        const PDFRasterGeometry& outline = outlines[size_t(i % 4)];
        const PDFRasterShape cached = PDFRasterShape::createFill(outline, matrix, page, false, &cache);
        const PDFRasterShape single = PDFRasterShape::createFill(outline, matrix, page, false);
        QCOMPARE(cached.getBounds(), single.getBounds());
        QVERIFY(Helper::render(cached, page).values == Helper::render(single, page).values);
        if (i == 7)
        {
            // Far out of the page, where the shape is cut: the cache is not used
            const QTransform large = QTransform::fromScale(50000.0, 50000.0);
            QVERIFY(Helper::render(PDFRasterShape::createFill(outline, large, page, false, &cache), page).values == Helper::render(PDFRasterShape::createFill(outline, large, page, false), page).values);
        }
    }
}

void RasterCoverageTest::emptyAndFullAreas()
{
    // Nothing is computed for the areas out of the shape and inside of it
    const QRect page(0, 0, 600, 600);
    Polygon circle;
    for (int i = 0; i < 5000; ++i)
    {
        circle.emplace_back(300.0 + 250.0 * std::cos(i * std::numbers::pi / 2500.0), 300.0 + 250.0 * std::sin(i * std::numbers::pi / 2500.0));
    }
    Polygon smallCircle;
    for (size_t i = 0; i < circle.size(); i += 50)
    {
        smallCircle.push_back(circle[i]);
    }
    for (const Polygon& polygon : { circle, smallCircle, Helper::createRectangle(100.5, 100.5, 500.5, 500.5) })
    {
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), page, true);
        QCOMPARE(Helper::render(shape, QRect(200, 200, 150, 150)).fill, PDFRasterFill::Full);
        QCOMPARE(Helper::render(shape, QRect(0, 0, 40, 40)).fill, PDFRasterFill::Empty);
        QCOMPARE(Helper::render(shape, QRect(60, 60, 20, 20)).fill, PDFRasterFill::Empty);
        QCOMPARE(Helper::render(shape, QRect(20, 200, 150, 150)).fill, PDFRasterFill::Partial);
        QCOMPARE(Helper::render(shape, QRect(200, 20, 150, 150)).fill, PDFRasterFill::Partial);
    }

    // An area over and under a shape, which has whole rows of ones
    const PDFRasterShape strip = PDFRasterShape::createFill(Helper::createGeometry({ { QPointF(-50.0, 10.0), QPointF(700.0, 10.0), QPointF(800.0, 20.0), QPointF(-50.0, 20.0) } }), QTransform(), page, false);
    QVERIFY(Helper::getError(Helper::render(strip, QRect(100, 5, 40, 20)), getRectangleCoverage({ { 0.0, 10.0, 600.0, 20.0 } }, QRect(100, 5, 40, 20))) == 0.0);
}

void RasterCoverageTest::partsOfPlane()
{
    PDFGraphicsKernelMemory memory;
    memory.allocate(64 * 40 * sizeof(float));
    PDFRasterPlane plane;
    plane.rowLength = 64;
    plane.data = memory.takeFloats(64 * 40);
    plane.area = QRect(100, 200, 50, 40);

    // Whole multiples of 16 columns from the left side, the last one ends with the plane
    PDFRasterPlane part = plane.getPart(QRect(117, 210, 3, 4));
    QCOMPARE(part.area, QRect(116, 210, 16, 4));
    QCOMPARE(part.data, plane.data + 10 * 64 + 16);
    QCOMPARE(part.rowLength, 64);
    part = plane.getPart(QRect(140, 0, 300, 201));
    QCOMPARE(part.area, QRect(132, 200, 18, 1));
    QCOMPARE(part.data, plane.data + 32);
    QCOMPARE(plane.getPart(QRect(0, 0, 1000, 1000)).area, plane.area);
    QVERIFY(plane.getPart(QRect(0, 0, 100, 1000)).area.isEmpty());
    QVERIFY(plane.getPart(QRect()).area.isEmpty());
}

QTEST_GUILESS_MAIN(RasterCoverageTest)

#include "tst_rastercoveragetest.moc"
