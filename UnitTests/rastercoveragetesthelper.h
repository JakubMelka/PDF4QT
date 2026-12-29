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

// Computation of the exact coverage for the tests of the rasterizer (tst_rastercoveragetest.cpp, tst_rastercliptest.cpp).
//
// getExactCoverage divides a row of pixels at all the vertices, crossings of two edges and crossings of an edge with a side of a pixel: between
// them, the covered length of each pixel is a linear function of y, so its value in the middle gives the exact area. It is slow
// and has nothing common with the tested code.

#ifndef RASTERCOVERAGETESTHELPER_H
#define RASTERCOVERAGETESTHELPER_H

#include "pdfgraphicskernelmemory.h"
#include "pdfrastercoverage.h"

#include <QDebug>

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <random>
#include <vector>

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

    /// Polygons with their fill rule
    struct Area
    {
        std::vector<Polygon> polygons;
        Qt::FillRule fillRule = Qt::WindingFill;
    };

    /// Exact coverage of the pixels by polygons, for a few edges and pixels
    static std::vector<double> getExactCoverage(const std::vector<Polygon>& polygons, Qt::FillRule fillRule, const QRect& area)
    {
        return getExactCoverage({ Area{ polygons, fillRule } }, area);
    }

    /// Exact coverage of the pixels by the common part of areas
    static std::vector<double> getExactCoverage(const std::vector<Area>& areas, const QRect& area)
    {
        struct Edge
        {
            QPointF top;
            QPointF bottom;
            int winding = 0;
            size_t area = 0;

            /// Both are computed from the nearer end, so an end at 1e100 has no influence on the rounding
            double getX(double y) const
            {
                const bool isTopNear = y - top.y() < bottom.y() - y;
                const QPointF& end = isTopNear ? top : bottom;
                return end.x() + (bottom.x() - top.x()) * ((y - end.y()) / (bottom.y() - top.y()));
            }

            double getY(double x) const
            {
                const QPointF& end = std::abs(x - top.x()) < std::abs(bottom.x() - x) ? top : bottom;
                return end.y() + (bottom.y() - top.y()) * ((x - end.x()) / (bottom.x() - top.x()));
            }
        };

        std::vector<Edge> edges;
        std::vector<double> stops;
        for (size_t index = 0; index < areas.size(); ++index)
        {
            for (const Polygon& polygon : areas[index].polygons)
            {
                for (size_t i = 0; i < polygon.size(); ++i)
                {
                    const QPointF start = polygon[i];
                    const QPointF end = polygon[(i + 1) % polygon.size()];
                    stops.push_back(start.y());
                    if (start.y() != end.y())
                    {
                        const bool isDown = start.y() < end.y();
                        edges.push_back(Edge{ isDown ? start : end, isDown ? end : start, isDown ? 1 : -1, index });
                    }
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
                    stops.push_back(first.getY(x));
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
        std::vector<std::pair<double, const Edge*>> crossings;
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
                    crossings.emplace_back(edge.getX(y), &edge);
                }
            }
            std::sort(crossings.begin(), crossings.end());
            std::vector<int> windings(areas.size(), 0);
            for (size_t j = 0; j + 1 < crossings.size(); ++j)
            {
                windings[crossings[j].second->area] += crossings[j].second->winding;
                bool isInside = true;
                for (size_t index = 0; index < areas.size(); ++index)
                {
                    isInside = isInside && (areas[index].fillRule == Qt::WindingFill ? windings[index] != 0 : windings[index] % 2 != 0);
                }
                if (!isInside)
                {
                    continue;
                }
                const double left = std::max(crossings[j].first, double(area.left()));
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

    /// Moves the value by up to so many ulp in both directions
    static double moveByUlps(double value, int maximum, std::mt19937& generator)
    {
        const int steps = int(generator() % unsigned(2 * maximum + 1)) - maximum;
        for (int i = 0; i < std::abs(steps); ++i)
        {
            value = std::nextafter(value, steps > 0 ? 1e300 : -1e300);
        }
        return value;
    }

    /// Adds small squares, which make a large outline from a small one: it is normalized by cells then. They are in the rectangle 160 x 60 from the point.
    static std::vector<Polygon> addSquares(std::vector<Polygon> polygons, const QPointF& point)
    {
        for (int i = 0; i < 2400; ++i)
        {
            const double x = point.x() + 2.0 * (i % 80);
            const double y = point.y() + 2.0 * (i / 80);
            polygons.push_back(createRectangle(x, y, x + 1.0, y + 1.0));
        }
        return polygons;
    }

    /// Coordinates around a boundary of cells: on it and on other whole pixels, moved by some ulp or not, between the pixels, and far ones
    static double createCellCoordinate(double boundary, std::mt19937& generator)
    {
        std::uniform_real_distribution<double> distribution(-12.0, 12.0);
        switch (generator() % 6)
        {
            case 0:
                return boundary;
            case 1:
                return moveByUlps(boundary, 4, generator);
            case 2:
                return moveByUlps(boundary + std::round(distribution(generator)), 2, generator);
            case 3:
                return boundary + 0.5 * std::round(distribution(generator));
            case 4:
                return boundary + (generator() % 8 == 0 ? 200.0 : 1.0) * distribution(generator);
            default:
                return boundary + distribution(generator);
        }
    }

    /// Random polygons around a corner of cells: general ones, thin ones along the boundaries, and turned rectangles, whose vertices have the rounding of
    /// a matrix with the cosine and the sine of 270 degrees
    static std::vector<Polygon> createCellPolygons(const QPointF& corner, std::mt19937& generator)
    {
        std::vector<Polygon> polygons(1 + generator() % 3);
        for (Polygon& polygon : polygons)
        {
            const unsigned kind = generator() % 4;
            if (kind == 0)
            {
                const double x = createCellCoordinate(corner.x(), generator);
                const double y = createCellCoordinate(corner.y(), generator);
                const double width = 0.25 * double(generator() % 60);
                const double height = 0.25 * double(generator() % 60);
                const QTransform matrix(-1.83697e-16, -1.0, 1.0, -1.83697e-16, 0.0, 400.0);
                for (const QPointF& point : createRectangle(400.0 - y - height, x, 400.0 - y, x + width))
                {
                    polygon.push_back(matrix.map(point));
                }
                continue;
            }
            if (kind == 1)
            {
                // A side, which goes nearly along a boundary
                const bool isVertical = generator() % 2 == 0;
                const double boundary = isVertical ? corner.x() : corner.y();
                const double begin = createCellCoordinate(isVertical ? corner.y() : corner.x(), generator);
                const double end = createCellCoordinate(isVertical ? corner.y() : corner.x(), generator);
                polygon = { QPointF(moveByUlps(boundary, 3, generator), begin), QPointF(moveByUlps(boundary, 3, generator), end),
                            QPointF(createCellCoordinate(boundary, generator), end), QPointF(createCellCoordinate(boundary, generator), begin) };
                for (QPointF& point : polygon)
                {
                    point = isVertical ? point : QPointF(point.y(), point.x());
                }
                continue;
            }
            for (unsigned i = 0; i < 3 + generator() % 6; ++i)
            {
                polygon.emplace_back(createCellCoordinate(corner.x(), generator), createCellCoordinate(corner.y(), generator));
            }
        }
        return polygons;
    }

    /// Number of the repetitions of a random test: the usual one, or a part of PDF4QT_RASTER_COVERAGE_RUNS for a long run
    static int getRunCount(int count) { return std::max(count, qEnvironmentVariableIntValue("PDF4QT_RASTER_COVERAGE_RUNS")); }

    /// Seed of a random test, moved by PDF4QT_RASTER_COVERAGE_SEED
    static unsigned getSeed(unsigned seed) { return seed + 1000 * unsigned(qEnvironmentVariableIntValue("PDF4QT_RASTER_COVERAGE_SEED")); }

    /// Text of the polygons with all digits for a failed test
    static QString getText(const std::vector<Polygon>& polygons)
    {
        QString text;
        for (const Polygon& polygon : polygons)
        {
            text += "{ ";
            for (const QPointF& point : polygon)
            {
                text += QString("(%1, %2) ").arg(point.x(), 0, 'g', 17).arg(point.y(), 0, 'g', 17);
            }
            text += "} ";
        }
        return text;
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

#endif // RASTERCOVERAGETESTHELPER_H
