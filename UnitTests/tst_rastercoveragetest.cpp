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

// Tests of the rasterizer of the new transparency renderer (PDFRasterShape): fills and strokes. The expected coverage is computed from the
// geometry (rastercoveragetesthelper.h) or from the definition of a stroke.

#include <QtTest>

#include "pdfpainterutils.h"
#include "rastercoveragetestdata.h"
#include "rastercoveragetesthelper.h"

#include <array>
#include <iterator>
#include <numbers>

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

/// Definition of a stroke of curves (ISO 32000-2, 8.4.3): the area passed by a line of the length of the line width, which is perpendicular to the
/// tangent, with the joins and the caps in the directions of the tangents. In a cusp the line turns, so it passes its circle. The polygons have one
/// orientation, their union by the nonzero rule is the stroke.
struct RasterCurveStrokeReference
{
    using Polygon = std::vector<QPointF>;

    struct Sample
    {
        QPointF point;
        QPointF direction;
    };

    double width = 1.0;
    Qt::PenJoinStyle join = Qt::SvgMiterJoin;
    Qt::PenCapStyle cap = Qt::FlatCap;
    double miterLimit = 10.0;
    std::vector<std::vector<Sample>> curves;
    std::vector<Polygon> polygons;

    static double cross(const QPointF& a, const QPointF& b) { return a.x() * b.y() - a.y() * b.x(); }
    static QPointF getUnit(const QPointF& vector) { return vector / std::hypot(vector.x(), vector.y()); }

    static QPointF getPoint(const std::array<QPointF, 4>& points, double t)
    {
        const double s = 1.0 - t;
        return points[0] * (s * s * s) + points[1] * (3.0 * s * s * t) + points[2] * (3.0 * s * t * t) + points[3] * (t * t * t);
    }

    /// Adds the points between two parameters, so near that the direction changes by 0.03 at most, and evenly
    static void addSamples(std::vector<Sample>& samples, const std::array<QPointF, 4>& points, double start, double end, const QPointF& endDirection)
    {
        const QPointF startDirection = samples.back().direction;
        const double t = 0.5 * (start + end);
        const double s = 1.0 - t;
        const QPointF derivative = (points[1] - points[0]) * (s * s) + (points[2] - points[1]) * (2.0 * s * t) + (points[3] - points[2]) * (t * t);
        const bool isEven = std::abs(cross(startDirection + endDirection, derivative)) < 0.0005 * 2.0 * std::hypot(derivative.x(), derivative.y());
        const bool isNear = isEven && QPointF::dotProduct(startDirection, endDirection) > std::cos(0.03) && end - start < 0.05;
        if (!isNear && end - start > 1e-12)
        {
            if (std::hypot(derivative.x(), derivative.y()) > 1e-12)
            {
                addSamples(samples, points, start, t, getUnit(derivative));
                addSamples(samples, points, t, end, endDirection);
                return;
            }

            // A cusp: the curve comes to the point and leaves it in the directions of the second derivative
            const QPointF second = getUnit((points[2] - 2.0 * points[1] + points[0]) * s + (points[3] - 2.0 * points[2] + points[1]) * t);
            addSamples(samples, points, start, t, -second);
            samples.push_back(Sample{ getPoint(points, t), second });
            addSamples(samples, points, t, end, endDirection);
            return;
        }
        samples.push_back(Sample{ getPoint(points, end), endDirection });
    }

    /// \param points Control points. The direction at an end goes to the nearest other point.
    void addCurve(const std::array<QPointF, 4>& points)
    {
        const QPointF second = *std::find_if(points.cbegin(), points.cend(), [&points](const QPointF& point) { return point != points[0]; });
        const QPointF beforeLast = *std::find_if(points.crbegin(), points.crend(), [&points](const QPointF& point) { return point != points[3]; });
        std::vector<Sample> samples = { Sample{ points[0], getUnit(second - points[0]) } };
        addSamples(samples, points, 0.0, 1.0, getUnit(points[3] - beforeLast));
        curves.push_back(samples);
    }

    /// Is there a place of the pen on the first curve, where it covers the point? The point is on the perpendicular line where the sign of the distance
    /// along the curve changes.
    bool isPenAt(const QPointF& point) const
    {
        const std::vector<Sample>& samples = curves.front();
        double previous = 0.0;
        for (size_t i = 0; i < samples.size(); ++i)
        {
            const QPointF distance = point - samples[i].point;
            const double along = QPointF::dotProduct(distance, samples[i].direction);
            if (i > 0 && (along > 0.0) != (previous > 0.0))
            {
                // In a cusp the pen turns at one point, else the perpendicular line is between two samples
                const double across = samples[i].point == samples[i - 1].point ? std::hypot(distance.x(), distance.y()) : std::abs(cross(samples[i].direction, distance));
                if (across <= 0.5 * width)
                {
                    return true;
                }
            }
            previous = along;
        }
        return false;
    }

    void addLine(const QPointF& start, const QPointF& end) { curves.push_back({ Sample{ start, getUnit(end - start) }, Sample{ end, getUnit(end - start) } }); }

    /// The part of the first curve between two lengths
    void addDash(double start, double end)
    {
        const std::vector<Sample>& curve = curves.front();
        std::vector<Sample> dash;
        double length = 0.0;
        for (size_t i = 1; i < curve.size(); ++i)
        {
            const QPointF line = curve[i].point - curve[i - 1].point;
            const double lineLength = std::hypot(line.x(), line.y());
            for (const double position : { start, end })
            {
                if (position >= length && position < length + lineLength)
                {
                    const double part = (position - length) / lineLength;
                    dash.push_back(Sample{ curve[i - 1].point + line * part, getUnit(curve[i - 1].direction * (1.0 - part) + curve[i].direction * part) });
                }
            }
            length += lineLength;
            if (length > start && length < end)
            {
                dash.push_back(curve[i]);
            }
        }
        curves.push_back(dash);
    }

    void addPolygon(Polygon polygon)
    {
        double area = 0.0;
        for (size_t i = 0; i < polygon.size(); ++i)
        {
            area += cross(polygon[i] - polygon[0], polygon[(i + 1) % polygon.size()] - polygon[0]);
        }
        if (area < 0.0)
        {
            std::reverse(polygon.begin(), polygon.end());
        }
        polygons.push_back(std::move(polygon));
    }

    QPointF getSide(const QPointF& direction, double side) const { return QPointF(-direction.y(), direction.x()) * (0.5 * width * side); }

    void addFan(const QPointF& center, const QPointF& start, double angle)
    {
        Polygon polygon = { center };
        constexpr int COUNT = 100;
        for (int i = 0; i <= COUNT; ++i)
        {
            const double part = angle * i / COUNT;
            polygon.push_back(center + QPointF(start.x() * std::cos(part) - start.y() * std::sin(part), start.x() * std::sin(part) + start.y() * std::cos(part)));
        }
        addPolygon(polygon);
    }

    void addCap(const QPointF& point, const QPointF& outward)
    {
        const QPointF side = getSide(outward, 1.0);
        const QPointF forward = outward * (0.5 * width);
        if (cap == Qt::SquareCap)
        {
            addPolygon({ point + side, point + side + forward, point - side + forward, point - side });
        }
        else if (cap == Qt::RoundCap)
        {
            addFan(point, side, -std::numbers::pi);
        }
    }

    /// Creates the polygons of the curves from the first one
    void create(size_t first, size_t last, bool isClosed)
    {
        for (size_t index = first; index <= last; ++index)
        {
            const std::vector<Sample>& samples = curves[index];
            for (const double side : { -1.0, 1.0 })
            {
                // One polygon from the center line to the side as far as the perpendicular lines do not cross each other
                Polygon area = { samples.front().point };
                Polygon opposite = { samples.front().point + getSide(samples.front().direction, side) };
                auto finishArea = [&]()
                {
                    if (area.size() > 1)
                    {
                        area.insert(area.end(), opposite.crbegin(), opposite.crend());
                        addPolygon(area);
                    }
                };
                for (size_t i = 1; i < samples.size(); ++i)
                {
                    const double turn = std::atan2(cross(samples[i - 1].direction, samples[i].direction), QPointF::dotProduct(samples[i - 1].direction, samples[i].direction));
                    if (std::abs(turn) > 0.1)
                    {
                        addFan(samples[i].point, getSide(samples[i - 1].direction, side), turn);
                        finishArea();
                        area = { samples[i].point };
                        opposite = { samples[i].point + getSide(samples[i].direction, side) };
                        continue;
                    }

                    // The perpendicular lines cross each other behind the center of the curvature
                    const QPointF& start = samples[i - 1].point;
                    const QPointF& end = samples[i].point;
                    const QPointF startSide = getSide(samples[i - 1].direction, side);
                    const QPointF endSide = getSide(samples[i].direction, side);
                    const double divisor = cross(startSide, endSide);
                    const double startPart = divisor != 0.0 ? cross(end - start, endSide) / divisor : -1.0;
                    const double endPart = divisor != 0.0 ? cross(end - start, startSide) / divisor : -1.0;
                    if (startPart > 0.0 && startPart < 1.0 && endPart > 0.0 && endPart < 1.0)
                    {
                        const QPointF crossing = start + startSide * startPart;
                        addPolygon({ start, end, crossing });
                        addPolygon({ start + startSide, end + endSide, crossing });
                        finishArea();
                        area.clear();
                        opposite.clear();
                    }
                    area.push_back(end);
                    opposite.push_back(end + endSide);
                }
                finishArea();
            }

            if (index == last && !isClosed)
            {
                continue;
            }
            const QPointF& point = samples.back().point;
            const QPointF& direction = samples.back().direction;
            const QPointF& nextDirection = curves[index == last ? first : index + 1].front().direction;
            const double sine = cross(direction, nextDirection);
            const double cosine = QPointF::dotProduct(direction, nextDirection);
            const QPointF side = getSide(direction, sine > 0.0 ? -1.0 : 1.0);
            const QPointF nextSide = getSide(nextDirection, sine > 0.0 ? -1.0 : 1.0);
            const double halfCosine = std::sqrt(0.5 * (1.0 + cosine));
            if (join == Qt::RoundJoin)
            {
                addFan(point, side, std::atan2(sine, cosine));
            }
            else if (join == Qt::SvgMiterJoin && 1.0 / halfCosine <= miterLimit)
            {
                addPolygon({ point, point + side, point + (side + nextSide) / (1.0 + cosine), point + nextSide });
            }
            else
            {
                addPolygon({ point, point + side, point + nextSide });
            }
        }
        if (!isClosed)
        {
            addCap(curves[first].front().point, -curves[first].front().direction);
            addCap(curves[last].back().point, curves[last].back().direction);
        }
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
    void nearOutlines_data();
    void nearOutlines();
    void sameBitsForEveryDivision();
    void curvesInTolerance();
    void strokesByDefinition_data();
    void strokesByDefinition();
    void strokesOfCurves();
    void capCorners_data();
    void capCorners();
    void endsOfCurves_data();
    void endsOfCurves();
    void tightCurves_data();
    void tightCurves();
    void randomTightCurves_data();
    void randomTightCurves();
    void manyTightCurves();
    void capsOfWidenedPen();
    void joinsOfCurves_data();
    void joinsOfCurves();
    void miterLimitOfCurves();
    void miterAtLimit();
    void dashesOfCurves_data();
    void dashesOfCurves();
    void zeroDashOfCurve();
    void shortDashOfTightCurve();
    void pointDashOfCurve();
    void curvesAtOnePoint();
    void largeOutlines_data();
    void largeOutlines();
    void cellsAgainstWholeOutline();
    void foundOutlines();
    void randomCells_data();
    void randomCells();
    void rotatedChart();
    void crowdedCell();
    void crowdedCellByLines();
    void crossedSharedOutline();
    void degenerateOutlines();
    void largePage();
    void dashes();
    void zeroLengthLines();
    void closedAndOpenLines();
    void widthsOfLines();
    void thinAreas();
    void largeCurves();
    void wideLinesOfCurves();
    void hugeCoordinates();
    void invalidNumbers();
    void incompleteGeometry();
    void hostileComplexity();
    void tooManyPointsOfCurves();
    void cachedOutlines();
    void emptyAndFullAreas();
    void partsOfPlane();
    void verticalEdgesOfTiles();
    void countedWork();
    void curvesOfOneSide();
    void randomLargeCurves();
    void sharpTurns();
    void openLoop();
    void nearlyRectangles();
    void thinAreasInAllDirections();
    void smallDashes();
    void penInTurnedSpace();
    void joinOutOfPage();
    void dashedCurveOutOfPage();
    void missingPoints();
    void boundsOfSharedOutline();
    void sharedCurvesOverOrigin();
    void longEdgeOfIndex();
    void openSubpathsBesideClosed();
    void turnOfCurve();
    void shortEdgeAtSideOfPage();
    void quietRowsOfCrowdedCell();
    void flatCurves();
    void lineOfMoreCurves();
    void tinyTurnOfWideLine();
    void nearlyRectanglesOfElements();
    void beginningWithoutLine();

private:
    using Helper = RasterCoverageTestHelper;
    using Polygon = RasterCoverageTestHelper::Polygon;
    using Element = RasterCoverageTestHelper::Element;

    static constexpr QRect PAGE = QRect(0, 0, 24, 20);

    /// Points of the cubic curve, without the first one
    static Polygon getCurvePoints(const std::array<QPointF, 4>& points, int count);

    /// Coverage of the union of rectangles (left, top, right, bottom), which do not overlap
    static std::vector<double> getRectangleCoverage(const std::vector<std::array<double, 4>>& rectangles, const QRect& area = PAGE);

    static PDFRasterClipNode createClipNode(const PDFRasterGeometry& geometry)
    {
        PDFRasterClipNode node;
        node.type = PDFRasterClipNode::Type::Path;
        node.path = std::make_shared<const PDFRasterGeometry>(geometry);
        return node;
    }

    static PDFRasterStroke createPen(double width, Qt::PenCapStyle cap = Qt::FlatCap, const std::vector<PDFReal>& dash = { }, double phase = 0.0);

    using CurvePoints = std::array<QPointF, 4>;

    /// The picture of the polygons of the reference. It is computed four times larger: with many edges in a pixel the area is not exact.
    static RasterCoverageImage renderReference(const RasterCurveStrokeReference& reference, const QTransform& matrix);

    /// A random curve in the middle of the page
    /// \param kind Any one, with a cusp, nearly with a cusp, with legs of very different lengths
    static CurvePoints createTightCurve(int kind, std::mt19937& generator);

    /// Curves one after another: the first point, then three points of each curve, or one point of a line in a list of one point
    static PDFRasterGeometry createCurves(const QPointF& start, const std::vector<std::vector<QPointF>>& curves, bool isClosed = false);

    /// Compares the stroke with its definition by the same rasterizer, which is exact for polygons (randomPolygons)
    static void compareStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& matrix, const RasterCurveStrokeReference& reference, double tolerance)
    {
        compareStroke(geometry, stroke, matrix, reference, matrix, tolerance);
    }
    static void compareStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& matrix, const RasterCurveStrokeReference& reference,
                              const QTransform& referenceMatrix, double tolerance);

    /// Two sides in a pixel, each one in the tolerance of the flattening, and the lines between the points of the sides
    static constexpr double CURVE_ERROR = 3.0 * PDFRasterShape::FLATTENING_TOLERANCE;
};

RasterCoverageTest::Polygon RasterCoverageTest::getCurvePoints(const std::array<QPointF, 4>& points, int count)
{
    Polygon result;
    for (int i = 1; i < count; ++i)
    {
        const double t = double(i) / count;
        const double s = 1.0 - t;
        result.push_back(points[0] * s * s * s + points[1] * 3.0 * s * s * t + points[2] * 3.0 * s * t * t + points[3] * t * t * t);
    }
    result.push_back(points[3]);
    return result;
}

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

    // Without an area
    for (const Polygon& points : { Helper::createRectangle(2.25, 5.5, 12.0, 5.5), Helper::createRectangle(2.25, 5.5, 2.25, 9.0), Helper::createRectangle(2.0, 5.0, 12.0, 5.0) })
    {
        QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ points }), QTransform(), PAGE, false).isEmpty());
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

void RasterCoverageTest::nearOutlines_data()
{
    QTest::addColumn<double>("shift");

    // Each polygon once more, its points are moved: edges, which nearly coincide
    for (const double shift : { 0.0, 1e-15, 1e-12, 1e-9, 1e-7, 1e-5, 1e-3 })
    {
        QTest::addRow("%g", shift) << shift;
    }
}

void RasterCoverageTest::nearOutlines()
{
    QFETCH(double, shift);

    std::mt19937 generator(14);
    std::uniform_real_distribution<double> movement(-1.0, 1.0);
    for (int i = 0; i < 80; ++i)
    {
        std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, 3, 6, 20.0, 0.0);
        const std::vector<Polygon> copy = polygons;
        for (Polygon polygon : copy)
        {
            for (QPointF& point : polygon)
            {
                point += QPointF(movement(generator), movement(generator)) * shift;
            }
            if (i % 2 == 0)
            {
                std::reverse(polygon.begin(), polygon.end());
            }
            polygons.push_back(polygon);
        }
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(polygons, fillRule), QTransform(), PAGE, false);
            QVERIFY(shape.isNormalized());
            const double error = Helper::getError(Helper::render(shape, PAGE), Helper::getExactCoverage(polygons, fillRule, PAGE));
            QVERIFY2(error < 1.5 * Helper::ROUNDING, qPrintable(QString("%1 %2 %3").arg(i).arg(int(fillRule)).arg(error)));
        }
    }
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
    QTest::newRow("miter-of-Qt-butt") << Qt::MiterJoin << Qt::FlatCap << 3.0;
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

    // Nothing inside of a curve is a join: the style of the joins does not matter. The curves turn by a right angle in a small place, the pens are wide.
    // The last curve does so in a small part of its parameter only, just before its end.
    std::vector<std::vector<QPointF>> curves;
    for (const double size : { 0.02, 0.5, 4.0 })
    {
        curves.push_back({ QPointF(8.0, 8.0), QPointF(8.0 + 0.55 * size, 8.0), QPointF(8.0 + size, 8.0 + 0.45 * size), QPointF(8.0 + size, 8.0 + size) });
    }
    curves.push_back({ QPointF(2.0, 8.0), QPointF(9.0, 8.0), QPointF(9.02, 8.02), QPointF(9.02, 8.04) });
    for (const std::vector<QPointF>& points : curves)
    {
        PDFRasterGeometry geometry;
        geometry.elements = { Element::Move, Element::Cubic };
        geometry.points = points;
        Helper::finish(geometry);
        std::vector<RasterCoverageImage> images;
        for (const Qt::PenJoinStyle join : { Qt::RoundJoin, Qt::BevelJoin, Qt::SvgMiterJoin })
        {
            PDFRasterStroke stroke = createPen(12.0);
            stroke.join = join;
            images.push_back(Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE));
        }
        const std::vector<double> expected(images[0].values.cbegin(), images[0].values.cend());
        QVERIFY(Helper::getError(images[1], expected) < 3.0 * PDFRasterShape::FLATTENING_TOLERANCE);
        QVERIFY(Helper::getError(images[2], expected) < 3.0 * PDFRasterShape::FLATTENING_TOLERANCE);
    }
}

PDFRasterGeometry RasterCoverageTest::createCurves(const QPointF& start, const std::vector<std::vector<QPointF>>& curves, bool isClosed)
{
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move };
    geometry.points = { start };
    for (const std::vector<QPointF>& points : curves)
    {
        geometry.elements.push_back(points.size() == 3 ? Element::Cubic : Element::Line);
        geometry.points.insert(geometry.points.end(), points.cbegin(), points.cend());
    }
    if (isClosed)
    {
        geometry.elements.push_back(Element::Close);
    }
    Helper::finish(geometry);
    return geometry;
}

void RasterCoverageTest::compareStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& matrix, const RasterCurveStrokeReference& reference,
                                       const QTransform& referenceMatrix, double tolerance)
{
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, stroke, matrix, PAGE), PAGE);
    const RasterCoverageImage expected = renderReference(reference, referenceMatrix);
    QVERIFY(Helper::getSum(expected) > 0.0);
    double error = 0.0;
    QPoint pixel;
    for (int y = PAGE.top(); y <= PAGE.bottom(); ++y)
    {
        for (int x = PAGE.left(); x <= PAGE.right(); ++x)
        {
            const double difference = std::abs(double(image.get(x, y)) - expected.get(x, y));
            if (!(difference <= error))
            {
                error = difference;
                pixel = QPoint(x, y);
            }
        }
    }
    QVERIFY2(error < tolerance, qPrintable(QString("[%1, %2]: %3, expected %4").arg(pixel.x()).arg(pixel.y()).arg(image.get(pixel.x(), pixel.y())).arg(expected.get(pixel.x(), pixel.y()))));
}

void RasterCoverageTest::capCorners_data()
{
    QTest::addColumn<Qt::PenCapStyle>("cap");
    QTest::addColumn<bool>("isReversed");
    QTest::addColumn<bool>("isDashed");
    QTest::addColumn<double>("end");
    QTest::addColumn<bool>("isAfterPoint");
    for (const bool isReversed : { false, true })
    {
        QTest::newRow(isReversed ? "butt, at the end, after a point" : "butt, at the beginning, after a point") << Qt::FlatCap << isReversed << false << 8.0 << true;
        for (const bool isDashed : { false, true })
        {
            const QByteArray suffix = QByteArray(isReversed ? ", at the end" : ", at the beginning") + (isDashed ? ", dashed" : "");
            QTest::newRow("butt" + suffix) << Qt::FlatCap << isReversed << isDashed << 8.0 << false;
            QTest::newRow("square" + suffix) << Qt::SquareCap << isReversed << isDashed << 1.0 << false;
        }
    }
}

void RasterCoverageTest::capCorners()
{
    // 8.4.3.3: the curve leaves the point [8, 10] along the axis x and bends down. So the end of its area is the line x = 8, for the square cap x = 1, from
    // y = 3 to y = 17: the pixels before it are empty and those behind it full, also in the corners.
    QFETCH(Qt::PenCapStyle, cap);
    QFETCH(bool, isReversed);
    QFETCH(bool, isDashed);
    QFETCH(double, end);
    QFETCH(bool, isAfterPoint);
    std::vector<QPointF> points = { QPointF(8.0, 10.0), QPointF(19.0, 10.0), QPointF(26.0, 17.0), QPointF(26.0, 30.0) };
    if (isReversed)
    {
        std::reverse(points.begin(), points.end());
    }
    const PDFRasterStroke stroke = createPen(14.0, cap, isDashed ? std::vector<PDFReal>{ 1000.0, 1.0 } : std::vector<PDFReal>());
    PDFRasterGeometry geometry = createCurves(points[0], { { points[1], points[2], points[3] } });
    if (isAfterPoint)
    {
        // Subpaths of one point are left out, they paint nothing without a round or square cap (8.5.3.2)
        const PDFRasterGeometry point = createCurves(QPointF(15.0, 5.0), { { QPointF(15.0, 5.0) } });
        geometry.elements.insert(geometry.elements.begin(), point.elements.cbegin(), point.elements.cend());
        geometry.points.insert(geometry.points.begin(), point.points.cbegin(), point.points.cend());
        Helper::finish(geometry);
    }
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE);
    const int column = int(end);
    for (int y = PAGE.top(); y <= PAGE.bottom(); ++y)
    {
        for (int x = 0; x < column; ++x)
        {
            QVERIFY2(image.get(x, y) < Helper::ROUNDING, qPrintable(QString("[%1, %2]: %3").arg(x).arg(y).arg(image.get(x, y))));
        }
        const double expected = y >= 3 && y < 17 ? 1.0 : 0.0;
        if (y != 3 && y != 17)
        {
            QVERIFY2(std::abs(image.get(column, y) - expected) < Helper::ROUNDING, qPrintable(QString("[%1, %2]: %3").arg(column).arg(y).arg(image.get(column, y))));
        }
    }

    // The sides at the corners are bent by a small part of a pixel, x * x / (2 * radius). The radius of the curve is 25.9 there, those of its sides 32.9
    // and 18.9, so the parts of the pixels are 1 / (6 * radius).
    const bool isSquare = cap == Qt::SquareCap;
    QVERIFY(std::abs(image.get(column, 3) - (isSquare ? 1.0 : 1.0 - 1.0 / (6.0 * 32.9))) < CURVE_ERROR);
    QVERIFY(std::abs(image.get(column, 17) - (isSquare ? 0.0 : 1.0 / (6.0 * 18.9))) < CURVE_ERROR);
}

void RasterCoverageTest::endsOfCurves_data()
{
    QTest::addColumn<CurvePoints>("points");
    QTest::addColumn<double>("width");
    QTest::addColumn<QTransform>("matrix");
    const CurvePoints bent = { QPointF(6.0, 7.0), QPointF(13.0, 6.0), QPointF(17.0, 9.0), QPointF(16.0, 15.0) };
    QTest::newRow("bent") << bent << 9.0 << QTransform();
    QTest::newRow("thin") << bent << 1.3 << QTransform();
    QTest::newRow("two bends") << CurvePoints{ QPointF(5.0, 12.0), QPointF(11.0, 3.0), QPointF(12.0, 19.0), QPointF(18.0, 8.0) } << 4.0 << QTransform();

    QTest::newRow("line") << CurvePoints{ bent[0], bent[0], bent[3], bent[3] } << 5.0 << QTransform();
    QTest::newRow("line by one point") << CurvePoints{ bent[0], bent[0], bent[0], bent[3] } << 5.0 << QTransform();

    // The pen is an ellipse there
    QTest::newRow("turned") << bent << 7.0 << QTransform().translate(12.0, 9.0).rotate(37.0).translate(-12.0, -10.0);
    QTest::newRow("skewed") << bent << 7.0 << QTransform(1.0, 0.2, -0.6, 0.7, 6.0, 0.0);
    QTest::newRow("mirrored") << bent << 7.0 << QTransform(-1.1, 0.0, 0.3, 0.8, 21.0, 1.0);
    QTest::newRow("flat pen") << CurvePoints{ QPointF(6.0, 480.0), QPointF(6.0, 720.0), QPointF(11.0, 1040.0), QPointF(16.0, 1040.0) } << 8.0 << QTransform::fromScale(1.0, 1.0 / 80.0);
    QTest::newRow("flat pen, turned") << CurvePoints{ QPointF(6.0, 480.0), QPointF(6.0, 720.0), QPointF(11.0, 1040.0), QPointF(16.0, 1040.0) } << 8.0 << QTransform::fromScale(1.0, 1.0 / 80.0) * QTransform(0.8, 0.6, -0.6, 0.8, 8.0, -6.0);
    QTest::newRow("in a large unit") << CurvePoints{ bent[0] * 0.001, bent[1] * 0.001, bent[2] * 0.001, bent[3] * 0.001 } << 0.007 << QTransform::fromScale(1000.0, 900.0);
}

void RasterCoverageTest::tightCurves_data()
{
    // The radius of the curve is less than that of the pen
    QTest::addColumn<CurvePoints>("points");
    QTest::addColumn<double>("width");
    QTest::addColumn<QTransform>("matrix");
    QTest::newRow("tight") << CurvePoints{ QPointF(10.0, 10.0), QPointF(11.1, 10.0), QPointF(12.0, 10.9), QPointF(12.0, 12.0) } << 12.0 << QTransform();
    QTest::newRow("tight end") << CurvePoints{ QPointF(4.0, 8.0), QPointF(12.0, 8.0), QPointF(13.0, 8.2), QPointF(13.0, 9.0) } << 8.0 << QTransform();
    QTest::newRow("tight end, skewed") << CurvePoints{ QPointF(4.0, 8.0), QPointF(12.0, 8.0), QPointF(13.0, 8.2), QPointF(13.0, 9.0) } << 8.0 << QTransform(1.0, 0.2, -0.5, 0.7, 5.0, 1.0);
    QTest::newRow("shorter than a pixel") << CurvePoints{ QPointF(12.0, 10.0), QPointF(12.2, 10.0), QPointF(12.4, 10.1), QPointF(12.5, 10.3) } << 10.0 << QTransform();
    QTest::newRow("much shorter than a pixel") << CurvePoints{ QPointF(12.0, 10.0), QPointF(12.01, 10.0), QPointF(12.02, 10.01), QPointF(12.02, 10.02) } << 10.0 << QTransform();

    // The control point at the end is the end itself: the direction is that to the next one. The radius is zero there.
    QTest::newRow("no first direction") << CurvePoints{ QPointF(6.0, 7.0), QPointF(6.0, 7.0), QPointF(17.0, 9.0), QPointF(16.0, 15.0) } << 9.0 << QTransform();
    QTest::newRow("no last direction") << CurvePoints{ QPointF(6.0, 7.0), QPointF(13.0, 6.0), QPointF(16.0, 15.0), QPointF(16.0, 15.0) } << 9.0 << QTransform();

    const QTransform skewed(1.0, 0.2, -0.5, 0.7, 5.0, 1.0);
    const CurvePoints cusp = { QPointF(6.0, 14.0), QPointF(18.0, 5.0), QPointF(6.0, 5.0), QPointF(18.0, 14.0) };
    QTest::newRow("cusp") << cusp << 7.0 << QTransform();

    // [t - 0.3, t - 0.3] to the powers 2 and 3: the control points of [18 * u * u, 30 * u * u * u] + [8, 9]
    const auto getCuspPoint = [](double first, double second, double third)
    {
        const double u = first - 0.3;
        const double v = second - 0.3;
        const double w = third - 0.3;
        return QPointF(8.0 + 18.0 * (u * v + v * w + u * w) / 3.0, 9.0 + 30.0 * u * v * w);
    };
    QTest::newRow("cusp at another parameter") << CurvePoints{ getCuspPoint(0, 0, 0), getCuspPoint(0, 0, 1), getCuspPoint(0, 1, 1), getCuspPoint(1, 1, 1) } << 6.0 << QTransform();
    QTest::newRow("cusp, thin pen") << cusp << 1.5 << QTransform();
    QTest::newRow("cusp, skewed") << cusp << 7.0 << skewed;

    // A cusp whose points are rounded far from the origin: the legs of its pieces are only the rounding there
    CurvePoints farCusp = { QPointF(11.79860374954831, 8.1835821235840402), QPointF(8.9318359944412737, 9.8889075249690297), QPointF(10.626062788436002, 8.8283516361279109), QPointF(9.6252305448812248, 9.4873311784933527) };
    std::for_each(farCusp.begin(), farCusp.end(), [](QPointF& point) { point.rx() += 600.0; });
    QTest::newRow("cusp far from the origin") << farCusp << 10.243295066258659 << QTransform::fromTranslate(-600.0, 0.0) * skewed;

    // The sides cross each other near the end of a line; the pen turns beside a cusp by the longer and by the shorter way
    QTest::newRow("sides crossed near an end") << CurvePoints{ QPointF(8.5995457758475666, 7.8839200476934046), QPointF(10.593921229176935, 3.9367155322628262), QPointF(17.598267747777001, 6.6333473988634335), QPointF(7.5169675299162542, 3.198525943886362) } << 8.3827354579954978 << skewed;
    const auto getFar = [](CurvePoints points)
    {
        std::for_each(points.begin(), points.end(), [](QPointF& point) { point.rx() += 600.0; });
        return points;
    };
    QTest::newRow("longer way beside a cusp") << getFar({ QPointF(13.677852939785305, 9.0653692925000087), QPointF(12.4494328263953, 6.1995306249953845), QPointF(13.083172815613159, 8.1771195014424372), QPointF(12.769007491055012, 6.8273947820290717) }) << 14.724719654046771 << QTransform::fromTranslate(-600.0, 0.0) * skewed;
    QTest::newRow("shorter way beside a cusp") << getFar({ QPointF(14.204795274263713, 8.3637405179637376), QPointF(13.382288059836196, 5.5854759957692348), QPointF(14.455661472381241, 7.0194169416536605), QPointF(13.502716115113422, 6.2865434314872175) }) << 11.473349788939046 << QTransform::fromTranslate(-600.0, 0.0) * skewed;
    QTest::newRow("small cusp") << CurvePoints{ QPointF(11.0, 11.0), QPointF(13.0, 9.0), QPointF(11.0, 9.0), QPointF(13.0, 11.0) } << 12.0 << QTransform();
    QTest::newRow("near a cusp") << CurvePoints{ QPointF(6.0, 14.0), QPointF(17.8, 5.0), QPointF(6.2, 5.0), QPointF(18.0, 14.0) } << 7.0 << QTransform();
    const CurvePoints loop = { QPointF(6.0, 14.0), QPointF(24.0, 3.0), QPointF(0.0, 3.0), QPointF(18.0, 14.0) };
    QTest::newRow("loop") << loop << 4.0 << QTransform();
    QTest::newRow("loop, wide pen") << loop << 9.0 << QTransform();
    QTest::newRow("loop, skewed") << loop << 4.0 << skewed;
    QTest::newRow("both control points on one side") << CurvePoints{ QPointF(8.0, 14.0), QPointF(8.0, 6.0), QPointF(16.0, 6.0), QPointF(16.0, 14.0) } << 10.0 << QTransform();
    QTest::newRow("both control points on one side, skewed") << CurvePoints{ QPointF(8.0, 14.0), QPointF(8.0, 6.0), QPointF(16.0, 6.0), QPointF(16.0, 14.0) } << 10.0 << skewed;
    QTest::newRow("the curve returns by the same line") << CurvePoints{ QPointF(8.0, 10.0), QPointF(18.0, 10.0), QPointF(18.0, 10.0), QPointF(10.0, 10.0) } << 5.0 << QTransform();
}

void RasterCoverageTest::tightCurves()
{
    // 8.5.3.2: the area is the union of all places of the pen, also on the side that the curve is bent to
    QFETCH(CurvePoints, points);
    QFETCH(double, width);
    QFETCH(QTransform, matrix);
    for (const Qt::PenCapStyle cap : { Qt::FlatCap, Qt::SquareCap, Qt::RoundCap })
    {
        for (const std::vector<PDFReal>& dash : { std::vector<PDFReal>(), std::vector<PDFReal>{ 1e5, 1.0 } })
        {
            RasterCurveStrokeReference reference;
            reference.width = width;
            reference.cap = cap;
            reference.addCurve(points);
            reference.create(0, 0, false);
            compareStroke(createCurves(points[0], { { points[1], points[2], points[3] } }), createPen(width, cap, dash), matrix, reference, CURVE_ERROR);
            if (QTest::currentTestFailed())
            {
                qWarning() << "Cap" << cap << "dashed" << !dash.empty();
                return;
            }
        }
    }

    // The same by the places of the pen themselves, without polygons
    RasterCurveStrokeReference reference;
    reference.width = width;
    reference.addCurve(points);
    const QTransform inverted = matrix.inverted();
    constexpr int SAMPLES = 32;
    const std::vector<double> expected = Helper::getSampledCoverage([&](double x, double y) { return reference.isPenAt(inverted.map(QPointF(x, y))); }, PAGE, SAMPLES);
    const double error = Helper::getError(Helper::render(PDFRasterShape::createStroke(createCurves(points[0], { { points[1], points[2], points[3] } }), createPen(width), matrix, PAGE), PAGE), expected);
    QVERIFY2(error < 1.5 / SAMPLES + CURVE_ERROR, qPrintable(QString::number(error)));
}

void RasterCoverageTest::randomTightCurves_data()
{
    QTest::addColumn<int>("kind");
    QTest::newRow("any") << 0;
    QTest::newRow("cusps") << 1;
    QTest::newRow("nearly cusps") << 2;
    QTest::newRow("sharp bends") << 3;
}

RasterCoverageImage RasterCoverageTest::renderReference(const RasterCurveStrokeReference& reference, const QTransform& matrix)
{
    constexpr int SCALE = 4;
    const QRect page(PAGE.topLeft() * SCALE, PAGE.size() * SCALE);
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createFill(Helper::createGeometry(reference.polygons), matrix * QTransform::fromScale(SCALE, SCALE), page, false), page);
    RasterCoverageImage result = Helper::render(PDFRasterShape(), PAGE);
    for (int y = PAGE.top(); y <= PAGE.bottom(); ++y)
    {
        for (int x = PAGE.left(); x <= PAGE.right(); ++x)
        {
            double sum = 0.0;
            for (int i = 0; i < SCALE * SCALE; ++i)
            {
                sum += image.get(SCALE * x + i % SCALE, SCALE * y + i / SCALE);
            }
            result.values[size_t(y - PAGE.top()) * size_t(PAGE.width()) + size_t(x - PAGE.left())] = float(sum / (SCALE * SCALE));
        }
    }
    return result;
}

RasterCoverageTest::CurvePoints RasterCoverageTest::createTightCurve(int kind, std::mt19937& generator)
{
    std::uniform_real_distribution<double> position(-1.0, 1.0);
    const double size = std::array<double, 3>{ 1.0, 3.0, 7.0 }[generator() % 3];
    const auto getVector = [&]() { return QPointF(size * position(generator), size * position(generator)); };
    const QPointF start = QPointF(12.0, 10.0) + getVector();
    std::array<QPointF, 3> legs = { getVector(), getVector(), getVector() };
    if (kind == 0)
    {
        return { start, QPointF(12.0, 10.0) + legs[0], QPointF(12.0, 10.0) + legs[1], QPointF(12.0, 10.0) + legs[2] };
    }
    if (kind == 3)
    {
        // Legs of very different lengths
        for (QPointF& leg : legs)
        {
            leg *= std::pow(10.0, position(generator) - 1.0);
        }
        legs[generator() % 3] = getVector();
    }
    else
    {
        // The derivative is zero at the parameter t, or it is small there
        const double t = 0.5 + 0.4 * position(generator);
        const double s = 1.0 - t;
        legs[1] = (legs[0] * (s * s) + legs[2] * (t * t)) / (-2.0 * s * t);
        if (kind == 2)
        {
            legs[1] += getVector() * std::pow(10.0, 2.5 * position(generator) - 3.5);
        }
    }
    return { start, start + legs[0], start + legs[0] + legs[1], start + legs[0] + legs[1] + legs[2] };
}

void RasterCoverageTest::randomTightCurves()
{
    // Curves in a small place, with loops, cusps and sharp bends, by thin and wide pens. The curve is divided by its control polygon, which does not say
    // where it turns the most.
    QFETCH(int, kind);
    std::mt19937 generator(Helper::getSeed(19));
    std::uniform_real_distribution<double> width(0.3, 15.0);
    const int count = Helper::getRunCount(250);
    for (int i = 0; i < count; ++i)
    {
        const CurvePoints points = createTightCurve(kind, generator);
        const bool isDashed = i % 5 == 4;
        RasterCurveStrokeReference reference;
        reference.width = width(generator);
        reference.cap = i % 4 < 2 ? Qt::FlatCap : Qt::SquareCap;
        reference.addCurve(points);
        reference.create(0, 0, false);
        const QTransform matrix = i % 7 < 4 ? QTransform() : QTransform(1.0, 0.2, -0.5, 0.7, 5.0, 1.0);

        // Large coordinates have a larger rounding in the device.
        const QPointF offset(i % 3 == 2 ? 600.0 : 0.0, 0.0);
        const PDFRasterGeometry geometry = createCurves(points[0] + offset, { { points[1] + offset, points[2] + offset, points[3] + offset } });
        const PDFRasterStroke stroke = createPen(reference.width, reference.cap, isDashed ? std::vector<PDFReal>{ 1000.0, 1.0 } : std::vector<PDFReal>());
        compareStroke(geometry, stroke, QTransform::fromTranslate(-offset.x(), -offset.y()) * matrix, reference, matrix, CURVE_ERROR);
        if (QTest::currentTestFailed())
        {
            qWarning().noquote() << QString("Curve %1, width %2").arg(i).arg(reference.width, 0, 'g', 17);
            std::for_each(points.cbegin(), points.cend(), [](const QPointF& point) { qWarning().noquote() << QString("%1 %2").arg(point.x(), 0, 'g', 17).arg(point.y(), 0, 'g', 17); });
            return;
        }
    }
}

void RasterCoverageTest::manyTightCurves()
{
    // When there are too many points of the curves, the tolerance is larger. Thin lines have to stay nearly the same area, also in the cusps and the bends.
    constexpr int COUNT = 320;
    constexpr int STEP = 5;
    const std::array<QPointF, 3> points = { QPointF(3.0, -2.0), QPointF(-1.95, 5.2), QPointF(5.0, 4.0) };
    const QRect page(0, 0, COUNT * STEP, COUNT * STEP);
    const auto createRows = [&points](int rowCount)
    {
        PDFRasterGeometry curves;
        for (int row = 0; row < rowCount; ++row)
        {
            curves.elements.push_back(Element::Move);
            curves.points.push_back(QPointF(0.0, row * STEP + 4.0));
            for (int column = 0; column < COUNT; ++column)
            {
                curves.elements.push_back(Element::Cubic);
                std::transform(points.cbegin(), points.cend(), std::back_inserter(curves.points), [&](const QPointF& point) { return point + QPointF(column * STEP, row * STEP); });
            }
        }
        Helper::finish(curves);
        return curves;
    };
    const auto getArea = [&](int rowCount) { return Helper::getSum(Helper::render(PDFRasterShape::createStroke(createRows(rowCount), createPen(0.5), QTransform(), page), page)) / rowCount; };
    const double expected = getArea(1);
    const double area = getArea(COUNT);
    QVERIFY(expected > 0.0);
    QVERIFY2(std::abs(area - expected) < 0.1 * expected, qPrintable(QString("%1, expected %2").arg(area).arg(expected)));
}

void RasterCoverageTest::capsOfWidenedPen()
{
    // The pen has 8 x 0.0016 pixels, its shorter axis is widened to 0.1 of a pixel. That is the same as the pen of the width 8 in a space with the scale
    // 1 / 80, where the directions of the curve are other ones than in the user space. The second curve goes to its end along the longer axis: it turns by a
    // large angle in the space of the pen, but not in the device.
    for (const CurvePoints& points : { CurvePoints{ QPointF(5.0, 40000.0), QPointF(9.0, 40200.0), QPointF(13.0, 40500.0), QPointF(17.0, 41000.0) },
                                       CurvePoints{ QPointF(6.0, 30000.0), QPointF(6.0, 45000.0), QPointF(11.0, 65000.0), QPointF(16.0, 65000.0) } })
    {
        CurvePoints scaledPoints = points;
        std::for_each(scaledPoints.begin(), scaledPoints.end(), [](QPointF& point) { point.ry() *= 0.016; });
        RasterCurveStrokeReference reference;
        reference.width = 8.0;
        reference.cap = Qt::SquareCap;
        reference.addCurve(scaledPoints);
        reference.create(0, 0, false);
        compareStroke(createCurves(points[0], { { points[1], points[2], points[3] } }), createPen(8.0, Qt::SquareCap), QTransform::fromScale(1.0, 0.0002), reference, QTransform::fromScale(1.0, 1.0 / 80.0), CURVE_ERROR);
        if (QTest::currentTestFailed())
        {
            return;
        }
    }
}

void RasterCoverageTest::endsOfCurves()
{
    // The caps of both ends against the definition by the tangents
    QFETCH(CurvePoints, points);
    QFETCH(double, width);
    QFETCH(QTransform, matrix);
    for (const Qt::PenCapStyle cap : { Qt::FlatCap, Qt::SquareCap, Qt::RoundCap })
    {
        for (const std::vector<PDFReal>& dash : { std::vector<PDFReal>(), std::vector<PDFReal>{ 1e5, 1.0 } })
        {
            RasterCurveStrokeReference reference;
            reference.width = width;
            reference.cap = cap;
            reference.addCurve(points);
            reference.create(0, 0, false);
            compareStroke(createCurves(points[0], { { points[1], points[2], points[3] } }), createPen(width, cap, dash), matrix, reference, CURVE_ERROR);
            if (QTest::currentTestFailed())
            {
                qWarning() << "Cap" << cap << "dashed" << !dash.empty();
                return;
            }
        }
    }
}

void RasterCoverageTest::joinsOfCurves_data()
{
    // Each curve has three points, a line has one
    QTest::addColumn<std::vector<std::vector<QPointF>>>("curves");
    QTest::addColumn<bool>("isClosed");
    QTest::addColumn<double>("width");
    QTest::addColumn<QTransform>("matrix");
    using Curves = std::vector<std::vector<QPointF>>;
    const std::vector<QPointF> bent = { QPointF(9.0, 7.0), QPointF(13.0, 9.0), QPointF(14.0, 14.0) };
    const QTransform skewed(1.0, 0.2, -0.5, 0.7, 5.0, 1.0);
    QTest::newRow("curve and line") << Curves{ bent, { QPointF(20.0, 9.0) } } << false << 6.0 << QTransform();
    QTest::newRow("curve and line to the other side") << Curves{ bent, { QPointF(6.0, 13.0) } } << false << 6.0 << QTransform();
    QTest::newRow("line and curve") << Curves{ { QPointF(5.0, 15.0) }, { QPointF(7.0, 10.0), QPointF(12.0, 7.0), QPointF(18.0, 9.0) } } << false << 5.0 << QTransform();
    QTest::newRow("two curves") << Curves{ bent, { QPointF(15.0, 9.0), QPointF(18.0, 7.0), QPointF(21.0, 8.0) } } << false << 5.0 << QTransform();
    QTest::newRow("two smooth curves") << Curves{ bent, { QPointF(15.0, 19.0), QPointF(18.0, 17.0), QPointF(21.0, 14.0) } } << false << 6.0 << QTransform();
    QTest::newRow("smooth curve and line") << Curves{ bent, { QPointF(14.6, 17.0) } } << false << 7.0 << QTransform();
    QTest::newRow("closed") << Curves{ bent, { QPointF(10.0, 15.0), QPointF(6.0, 14.0), QPointF(5.0, 7.0) } } << true << 3.0 << QTransform();
    QTest::newRow("closed by a line") << Curves{ bent, { QPointF(7.0, 16.0) } } << true << 3.0 << QTransform();
    QTest::newRow("skewed") << Curves{ bent, { QPointF(20.0, 9.0) } } << false << 6.0 << skewed;
    QTest::newRow("mirrored") << Curves{ bent, { QPointF(20.0, 9.0) } } << false << 6.0 << QTransform(-1.0, 0.0, 0.2, 0.9, 21.0, 0.0);
    QTest::newRow("tight curves") << Curves{ { QPointF(5.0, 9.0), QPointF(10.0, 8.6), QPointF(10.0, 9.5) }, { QPointF(10.5, 9.0), QPointF(11.0, 9.0), QPointF(15.0, 9.0) } } << false << 7.0 << QTransform();
    QTest::newRow("closed curve") << Curves{ { QPointF(23.0, 9.0), QPointF(5.0, 22.0), QPointF(5.0, 7.0) } } << true << 5.0 << QTransform();
    QTest::newRow("small closed curve") << Curves{ { QPointF(9.0, 8.0), QPointF(5.5, 11.0), QPointF(5.0, 7.0) } } << true << 6.0 << QTransform();
    QTest::newRow("small closed curve, skewed") << Curves{ { QPointF(9.0, 8.0), QPointF(5.5, 11.0), QPointF(5.0, 7.0) } } << true << 6.0 << skewed;
    QTest::newRow("curve shorter than a pixel") << Curves{ { QPointF(9.0, 8.0) }, { QPointF(9.2, 8.0), QPointF(9.4, 8.1), QPointF(9.4, 8.3) }, { QPointF(16.0, 9.0) } } << false << 8.0 << QTransform();
}

void RasterCoverageTest::joinsOfCurves()
{
    // 8.4.3.4: the joins have the directions of the tangents, the size of a miter is that of the angle between them (8.4.3.5)
    using Curves = std::vector<std::vector<QPointF>>;
    QFETCH(Curves, curves);
    QFETCH(bool, isClosed);
    QFETCH(double, width);
    QFETCH(QTransform, matrix);
    const QPointF start(5.0, 7.0);
    for (const Qt::PenJoinStyle join : { Qt::SvgMiterJoin, Qt::RoundJoin, Qt::BevelJoin })
    {
        for (const std::vector<PDFReal>& dash : { std::vector<PDFReal>(), std::vector<PDFReal>{ 1e5, 1.0 } })
        {
            RasterCurveStrokeReference reference;
            reference.width = width;
            reference.join = join;
            QPointF current = start;
            for (const std::vector<QPointF>& points : curves)
            {
                if (points.size() == 3)
                {
                    reference.addCurve({ current, points[0], points[1], points[2] });
                }
                else
                {
                    reference.addLine(current, points[0]);
                }
                current = points.back();
            }
            if (isClosed && current != start)
            {
                reference.addLine(current, start);
            }
            reference.create(0, reference.curves.size() - 1, isClosed);
            PDFRasterStroke stroke = createPen(width, Qt::FlatCap, dash);
            stroke.join = join;
            stroke.miterLimit = reference.miterLimit;
            compareStroke(createCurves(start, curves, isClosed), stroke, matrix, reference, CURVE_ERROR);
            if (QTest::currentTestFailed())
            {
                qWarning() << "Join" << join << "dashed" << !dash.empty();
                return;
            }
        }
    }
}

void RasterCoverageTest::miterLimitOfCurves()
{
    // The curve comes to the point [12, 10] in the direction of the axis x, bent from one of the sides, and the line turns by 120 degrees. The miter is
    // 1 / cos(60 degrees) = 2 times longer than the line width (8.4.3.5).
    for (const double bend : { -5.0, 5.0 })
    {
        for (const double turn : { -120.0, 120.0 })
        {
            for (const double miterLimit : { 1.99, 2.01 })
            {
                const QPointF start(3.0, 10.0 + bend);
                const std::vector<QPointF> curve = { QPointF(5.0, 10.0 + 0.3 * bend), QPointF(8.0, 10.0), QPointF(12.0, 10.0) };
                const double angle = turn * std::numbers::pi / 180.0;
                const QPointF end = curve.back() + QPointF(std::cos(angle), std::sin(angle)) * 6.0;
                RasterCurveStrokeReference reference;
                reference.width = 8.0;
                reference.miterLimit = miterLimit;
                reference.addCurve({ start, curve[0], curve[1], curve[2] });
                reference.addLine(curve.back(), end);
                reference.create(0, 1, false);
                PDFRasterStroke stroke = createPen(8.0);
                stroke.miterLimit = miterLimit;
                compareStroke(createCurves(start, { curve, { end } }), stroke, QTransform(), reference, CURVE_ERROR);
                if (QTest::currentTestFailed())
                {
                    qWarning() << "Bend" << bend << "turn" << turn << "limit" << miterLimit;
                    return;
                }
            }
        }
    }
}

void RasterCoverageTest::miterAtLimit()
{
    // 8.4.3.5: only a miter over the limit is a bevel. The limit is exactly the length of the miter; two straight curves are the same as two lines.
    for (const auto& [angle, limit] : { std::pair<double, double>(60.0, 2.0), std::pair<double, double>(90.0, std::numbers::sqrt2) })
    {
        for (int i = 0; i < 60; ++i)
        {
            const auto getEnd = [](double degrees) { return QPointF(12.0, 10.0) + 9.0 * QPointF(std::cos(degrees * std::numbers::pi / 180.0), std::sin(degrees * std::numbers::pi / 180.0)); };
            const QPointF start = getEnd(6.0 * i);
            const QPointF center(12.0, 10.0);
            const QPointF end = getEnd(6.0 * i + angle);
            for (const bool isMiter : { false, true })
            {
                RasterCurveStrokeReference reference;
                reference.width = 4.0;
                reference.miterLimit = isMiter ? 10.0 : 1.0;
                reference.addLine(start, center);
                reference.addLine(center, end);
                reference.create(0, 1, false);
                PDFRasterStroke stroke = createPen(4.0);
                stroke.miterLimit = isMiter ? limit : 0.999999 * limit;
                compareStroke(createCurves(start, { { center }, { end } }), stroke, QTransform(), reference, CURVE_ERROR);
                compareStroke(createCurves(start, { { start + (center - start) / 3.0, start + (center - start) / 1.5, center }, { center + (end - center) / 3.0, center + (end - center) / 1.5, end } }),
                              stroke, QTransform(), reference, CURVE_ERROR);
                if (QTest::currentTestFailed())
                {
                    qWarning() << "Angle" << angle << "turned by" << 6 * i << "miter" << isMiter;
                    return;
                }
            }
        }
    }
}

void RasterCoverageTest::dashesOfCurves_data()
{
    QTest::addColumn<double>("dash");
    QTest::addColumn<double>("gap");
    QTest::addColumn<double>("phase");
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<CurvePoints>("points");
    const QTransform skewed(1.0, 0.2, -0.5, 0.7, 5.0, 1.0);
    const CurvePoints bent = { QPointF(4.0, 8.0), QPointF(12.0, 3.0), QPointF(19.0, 7.0), QPointF(16.0, 16.0) };
    const CurvePoints loop = { QPointF(6.0, 14.0), QPointF(24.0, 3.0), QPointF(0.0, 3.0), QPointF(18.0, 14.0) };
    QTest::newRow("long") << 5.3 << 3.1 << 0.0 << QTransform() << bent;
    QTest::newRow("phase") << 4.7 << 2.0 << 2.9 << QTransform() << bent;
    QTest::newRow("beginning by a gap") << 4.0 << 3.0 << 5.5 << QTransform() << bent;
    QTest::newRow("shorter than the lines of the curve") << 0.05 << 2.7 << 0.0 << QTransform() << bent;
    QTest::newRow("skewed") << 5.3 << 3.1 << 0.0 << skewed << bent;
    QTest::newRow("shorter than the lines, skewed") << 0.05 << 2.7 << 0.0 << skewed << bent;
    QTest::newRow("loop") << 5.3 << 3.1 << 1.0 << QTransform() << loop;
    QTest::newRow("loop, skewed") << 2.3 << 2.1 << 1.0 << skewed << loop;
    QTest::newRow("cusp") << 4.3 << 2.5 << 1.0 << QTransform() << CurvePoints{ QPointF(6.0, 14.0), QPointF(18.0, 5.0), QPointF(6.0, 5.0), QPointF(18.0, 14.0) };
}

void RasterCoverageTest::dashesOfCurves()
{
    // The dashes end inside of the curve, their caps are perpendicular to it there
    QFETCH(double, dash);
    QFETCH(double, gap);
    QFETCH(double, phase);
    QFETCH(QTransform, matrix);
    QFETCH(CurvePoints, points);
    for (const Qt::PenCapStyle cap : { Qt::FlatCap, Qt::SquareCap, Qt::RoundCap })
    {
        RasterCurveStrokeReference reference;
        reference.width = 7.0;
        reference.cap = cap;
        reference.addCurve(points);
        for (double position = -phase; position < 40.0; position += dash + gap)
        {
            if (position + dash > 0.0)
            {
                reference.addDash(std::max(position, 0.0), position + dash);
                if (reference.curves.back().size() < 2)
                {
                    reference.curves.pop_back();
                    break;
                }
                reference.create(reference.curves.size() - 1, reference.curves.size() - 1, false);
            }
        }
        compareStroke(createCurves(points[0], { { points[1], points[2], points[3] } }), createPen(7.0, cap, { dash, gap }, phase), matrix, reference, CURVE_ERROR);
        if (QTest::currentTestFailed())
        {
            qWarning() << "Cap" << cap;
            return;
        }
    }

    // A dash goes over the beginning of a closed line, there is a join (8.4.3.4): 3 at the end of the closing line and 6 in the curve
    RasterCurveStrokeReference reference;
    reference.width = 5.0;
    reference.addCurve(points);
    double length = 0.0;
    for (size_t i = 1; i < reference.curves[0].size(); ++i)
    {
        const QPointF line = reference.curves[0][i].point - reference.curves[0][i - 1].point;
        length += std::hypot(line.x(), line.y());
    }
    const QPointF closing = points[0] - points[3];
    length += std::hypot(closing.x(), closing.y());
    reference.addLine(points[0] - RasterCurveStrokeReference::getUnit(closing) * 3.0, points[0]);
    reference.addDash(0.0, 6.0);
    reference.create(1, 2, false);
    compareStroke(createCurves(points[0], { { points[1], points[2], points[3] } }, true), createPen(5.0, Qt::FlatCap, { 6.0, length - 9.0 }), matrix, reference, CURVE_ERROR);
}

void RasterCoverageTest::zeroDashOfCurve()
{
    // A dash of zero length with flat caps paints nothing (8.4.3.6), and the dash after it has the caps in the directions of its own places of the curve
    const CurvePoints points = { QPointF(4.0, 8.0), QPointF(12.0, 3.0), QPointF(19.0, 7.0), QPointF(16.0, 16.0) };
    RasterCurveStrokeReference reference;
    reference.width = 7.0;
    reference.addCurve(points);
    reference.addDash(8.0, 13.0);
    reference.create(1, 1, false);
    compareStroke(createCurves(points[0], { { points[1], points[2], points[3] } }), createPen(7.0, Qt::FlatCap, { 0.0, 8.0, 5.0, 1000.0 }), QTransform(), reference, CURVE_ERROR);
}

void RasterCoverageTest::shortDashOfTightCurve()
{
    // A quarter of a circle with the radius 5 and a pen with the radius 9: the ends of a dash cross each other in the center of the circle, so there are two
    // triangles with a common point. The dash is shorter than the lines of the divided curve.
    const double control = 5.0 * 4.0 / 3.0 * (std::numbers::sqrt2 - 1.0);
    const CurvePoints points = { QPointF(12.0, 5.0), QPointF(12.0 + control, 5.0), QPointF(17.0, 10.0 - control), QPointF(17.0, 10.0) };
    for (const double start : { 1.0, 3.07, 5.2 })
    {
        RasterCurveStrokeReference reference;
        reference.width = 18.0;
        reference.addCurve(points);
        reference.addDash(start, start + 0.2);
        reference.create(1, 1, false);
        compareStroke(createCurves(points[0], { { points[1], points[2], points[3] } }), createPen(18.0, Qt::FlatCap, { 0.2, 1000.0 }, 1000.2 - start), QTransform(), reference, CURVE_ERROR);
        if (QTest::currentTestFailed())
        {
            qWarning() << "Start" << start;
            return;
        }
    }
}

void RasterCoverageTest::pointDashOfCurve()
{
    // 8.4.3.6: a dash of zero length with square caps is a square in the direction of the curve. It is at the beginning of the curve of capCorners, so its
    // sides are x = 1 and x = 15, moved by a half of the length 0.14, which stands for zero (PDFDeviceGeometry).
    // The ends of this length are in the line of the divided curve, so they are not exactly in the tangent.
    const PDFRasterGeometry geometry = createCurves(QPointF(8.0, 10.0), { { QPointF(19.0, 10.0), QPointF(26.0, 17.0), QPointF(26.0, 30.0) } });
    const PDFRasterShape shape = PDFRasterShape::createStroke(geometry, createPen(14.0, Qt::SquareCap, { 0.0, 1000.0 }), QTransform(), PAGE);
    QVERIFY(Helper::getError(Helper::render(shape, PAGE), getRectangleCoverage({ { 0.93, 3.0, 15.07, 17.0 } })) < CURVE_ERROR);
}

void RasterCoverageTest::curvesAtOnePoint()
{
    // 8.5.3.2: a curve with all points at one place is a point: a circle for the round caps, nothing for the others. The circle has a line of 1/100 of its
    // diameter between its halves (PDFDeviceGeometry), the area 0.06 * 6.
    const QPointF point(12.0, 10.0);
    for (const std::vector<PDFReal>& dash : { std::vector<PDFReal>(), std::vector<PDFReal>{ 5.0, 1.0 } })
    {
        const PDFRasterGeometry curve = createCurves(point, { { point, point, point } });
        QVERIFY(PDFRasterShape::createStroke(curve, createPen(6.0, Qt::FlatCap, dash), QTransform(), PAGE).isEmpty());
        QVERIFY(PDFRasterShape::createStroke(curve, createPen(6.0, Qt::SquareCap, dash), QTransform(), PAGE).isEmpty());
        const double area = Helper::getSum(Helper::render(PDFRasterShape::createStroke(curve, createPen(6.0, Qt::RoundCap, dash), QTransform(), PAGE), PAGE));
        QVERIFY(std::abs(area - 9.0 * std::numbers::pi) < 6.0 * std::numbers::pi * PDFRasterShape::FLATTENING_TOLERANCE + 0.36);
    }

    // The same as a part of a line: a curve without a length is not in the line and has no direction, so the joins are not changed
    const std::vector<QPointF> none = { QPointF(12.0, 10.0), QPointF(12.0, 10.0), QPointF(12.0, 10.0) };
    const PDFRasterStroke pen = createPen(6.0, Qt::SquareCap);
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(createCurves(QPointF(5.0, 8.0), { { point }, none, { QPointF(15.0, 17.0) } }), pen, QTransform(), PAGE), PAGE);
    const RasterCoverageImage line = Helper::render(PDFRasterShape::createStroke(createCurves(QPointF(5.0, 8.0), { { point }, { QPointF(15.0, 17.0) } }), pen, QTransform(), PAGE), PAGE);
    QVERIFY(image.values == line.values);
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

void RasterCoverageTest::cellsAgainstWholeOutline()
{
    // The same outline normalized at once (a shape, which can be shared) and by cells: no boundary of the cells may be visible
    std::mt19937 generator(12);
    const QRect page(0, 0, 500, 300);
    double largestDifference = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, 2, 5, 350.0, 0.0);
        if (i % 4 == 0)
        {
            // Everything around the boundaries is inside
            polygons = { { QPointF(3.3, 2.2), QPointF(490.1, 5.5), QPointF(480.7, 290.3), QPointF(8.8, 280.4) } };
        }
        std::vector<Polygon> dividedPolygons;
        for (const Polygon& polygon : polygons)
        {
            // A wave along each side, its amplitude is a half of a pixel
            Polygon& dividedPolygon = dividedPolygons.emplace_back();
            for (size_t j = 0; j < polygon.size(); ++j)
            {
                const QPointF side = polygon[(j + 1) % polygon.size()] - polygon[j];
                for (int k = 0; k < 1500; ++k)
                {
                    const QPointF normal = QPointF(-side.y(), side.x()) / std::hypot(side.x(), side.y());
                    dividedPolygon.push_back(polygon[j] + side * (k / 1500.0) + normal * (0.5 * std::sin(0.31 * k)));
                }
            }
        }

        const PDFRasterGeometry geometry = Helper::createGeometry(dividedPolygons, i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill);
        const PDFRasterShape whole = PDFRasterShape::createFill(geometry, QTransform(), page, false);
        const PDFRasterShape divided = PDFRasterShape::createFill(geometry, QTransform(), page, true);
        QVERIFY(whole.isNormalized());
        QVERIFY(!divided.isNormalized());
        const RasterCoverageImage wholeImage = Helper::render(whole, page);
        const RasterCoverageImage dividedImage = Helper::render(divided, page);
        for (int y = 0; y < page.height(); ++y)
        {
            for (int x = 0; x < page.width(); ++x)
            {
                const double difference = std::abs(double(wholeImage.get(x, y)) - double(dividedImage.get(x, y)));
                largestDifference = std::max(largestDifference, difference);
                QVERIFY2(difference < 2.0e-6, qPrintable(QString("%1: [%2, %3] %4").arg(i).arg(x).arg(y).arg(difference)));
                // Inside and outside there is no trace of a cell
                QCOMPARE(dividedImage.get(x, y) == 1.0f, wholeImage.get(x, y) == 1.0f);
                QCOMPARE(dividedImage.get(x, y) == 0.0f, wholeImage.get(x, y) == 0.0f);
            }
        }
        if (i % 4 == 0)
        {
            for (const int x : { 127, 128, 255, 256, 383, 384 })
            {
                for (int y = 20; y < 270; ++y)
                {
                    QCOMPARE(dividedImage.get(x, y), 1.0f);
                }
            }
        }
    }
    qInfo() << "Largest difference" << largestDifference;
}

void RasterCoverageTest::foundOutlines()
{
    // Each outline is drawn alone, normalized at once and by cells
    const QRect page(-20, -20, 700, 500);
    int areaCount = 0;
    for (const RasterCoverageTestCase& testCase : RasterCoverageTestData::getCases())
    {
        for (const Helper::Area& area : testCase.areas)
        {
            const QRect tested(-4, -4, 210, 270);
            const std::vector<double> expected = Helper::getExactCoverage(area.polygons, area.fillRule, tested);
            const std::vector<Polygon> largePolygons = Helper::addSquares(area.polygons, QPointF(300.0, 300.0));
            const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(area.polygons, area.fillRule), QTransform(), page, false);
            double error = Helper::getError(Helper::render(shape, tested), expected);
            QVERIFY2(error < 2.0 * Helper::ROUNDING, qPrintable(QString("%1: %2").arg(testCase.name).arg(error)));

            // A clip is not widened and it has the index
            const PDFRasterClips clips({ PDFRasterClipNode(), createClipNode(Helper::createGeometry(largePolygons, area.fillRule)) }, QTransform(), page);
            PDFRasterShape::Workspace workspace;
            error = Helper::getError(Helper::render([&clips](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(1, plane, usedWorkspace); }, tested, workspace), expected);
            QVERIFY2(error < 2.0 * Helper::ROUNDING, qPrintable(QString("%1 by cells: %2").arg(testCase.name).arg(error)));
            ++areaCount;
        }
    }
    QCOMPARE(areaCount, 17);
}

void RasterCoverageTest::randomCells_data()
{
    QTest::addColumn<QPointF>("corner");
    QTest::addColumn<bool>("hasIndex");

    QTest::newRow("index") << QPointF(128.0, 64.0) << true;
    QTest::newRow("without-index") << QPointF(128.0, 64.0) << false;
    // The smallest numbers and the change of the sign
    QTest::newRow("zero") << QPointF(0.0, 0.0) << true;
    QTest::newRow("negative") << QPointF(-128.0, -64.0) << true;
}

void RasterCoverageTest::randomCells()
{
    QFETCH(QPointF, corner);
    QFETCH(bool, hasIndex);

    // Outlines around a corner of four cells with vertices on their boundaries and next to them. Squares, or a scribble, far from the tested pixels
    // make the outline large or crowded, so it is normalized by cells.
    std::mt19937 generator(Helper::getSeed(30));
    const QRect page(-200, -120, 700, 420);
    const QRect tested(int(corner.x()) - 14, int(corner.y()) - 14, 30, 30);
    std::uniform_real_distribution<double> position(0.0, 60.0);
    Polygon scribble;
    for (int i = 0; i < 420; ++i)
    {
        scribble.emplace_back(300.0 + 2.0 * position(generator), 200.0 + position(generator));
    }

    const int count = Helper::getRunCount(hasIndex ? 1500 : 500);
    for (int i = 0; i < count; ++i)
    {
        const std::vector<Polygon> polygons = Helper::createCellPolygons(corner, generator);
        std::vector<Polygon> largePolygons = polygons;
        if (hasIndex)
        {
            largePolygons = Helper::addSquares(polygons, QPointF(300.0, 200.0));
        }
        else
        {
            largePolygons.push_back(scribble);
        }
        const Qt::FillRule fillRule = i % 2 == 0 ? Qt::WindingFill : Qt::OddEvenFill;

        // A widened outline would be another one than expected, if a random polygon is thin. Such a polygon is moved to the whole outline of thick ones.
        const PDFRasterGeometry geometry = Helper::createGeometry(largePolygons, fillRule);
        const PDFRasterClips clips({ PDFRasterClipNode(), createClipNode(geometry) }, QTransform(), page);
        const PDFRasterShape shape = PDFRasterShape::createFill(geometry, QTransform(), page, false);
        PDFRasterShape::Workspace workspace;
        const RasterCoverageImage image = hasIndex ? Helper::render([&clips](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return clips.getCoverage(1, plane, usedWorkspace); }, tested, workspace)
                                                   : Helper::render(shape, tested);
        QVERIFY(hasIndex || !shape.isNormalized());
        const double error = Helper::getError(image, Helper::getExactCoverage(polygons, fillRule, tested));
        const bool isRight = error < Helper::ROUNDING;
        QVERIFY2(isRight, isRight ? "" : qPrintable(QString("%1: %2, rule %3: %4").arg(i).arg(error).arg(int(fillRule)).arg(Helper::getText(polygons))));
        if (i % 10 == 0)
        {
            QVERIFY(Helper::isIndependentOfDivision([&](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return hasIndex ? clips.getCoverage(1, plane, usedWorkspace) : shape.getCoverage(plane, usedWorkspace); }, tested, generator));
        }
    }
}

void RasterCoverageTest::rotatedChart()
{
    // 2352 bars in one path, turned by the matrix with cos and sin of 270 degrees, as programs write it. The rounding of the matrix makes the
    // vertical sides slanted by one ulp around the columns of the cells.
    const QTransform matrix(-1.83697e-16, -1.0, 1.0, -1.83697e-16, 0.0, 1600.0);
    const QRect page(0, 0, 1600, 1600);
    std::mt19937 generator(31);
    std::vector<Polygon> polygons;
    std::vector<double> expected(size_t(page.width()) * size_t(page.height()), 0.0);
    for (int i = 2; i < 198; ++i)
    {
        for (int j = 0; j < 12; ++j)
        {
            const double x = 8.0 * i;
            const double y = 20.0 + 130.0 * j;
            const double length = 60.0 + 0.25 * double(generator() % 260);
            polygons.push_back(Helper::createRectangle(y, x, y + length, x + 5.0));
            // On the page it is the rectangle x to x + 5, 1600 - y - length to 1600 - y
            const double top = 1600.0 - y - length;
            for (int row = int(std::floor(top)); row < 1600 - int(y); ++row)
            {
                for (int column = int(x); column < int(x) + 5; ++column)
                {
                    expected[size_t(row) * size_t(page.width()) + size_t(column)] = std::min(1.0, row + 1.0 - top);
                }
            }
        }
    }
    const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(polygons), matrix, page, true);
    QVERIFY(!shape.isNormalized());
    const double error = Helper::getError(Helper::render(shape, page), expected);
    QVERIFY2(error < Helper::ROUNDING, qPrintable(QString::number(error)));
}

void RasterCoverageTest::crowdedCell()
{
    // Scribbles with many crossings in one cell. The first one is exact: about 100000 crossings. The second one has too many edges for it, over 2048, so
    // it is computed from horizontal lines. The squares on the right side are crossed by nothing and they are exact in both. They are there 301 and 303
    // times: the winding numbers are far over the range of 32 bits of a row.
    for (const int count : { 700, 2500 })
    {
        std::mt19937 generator(8);
        std::uniform_real_distribution<double> positionX(1.0, 90.0);
        std::uniform_real_distribution<double> positionY(1.0, 60.0);
        std::vector<Polygon> polygons(1);
        for (int i = 0; i < count; ++i)
        {
            polygons[0].emplace_back(positionX(generator), positionY(generator));
        }
        polygons.insert(polygons.end(), 301, Helper::createRectangle(100.5, 10.0, 110.0, 20.0));
        polygons.insert(polygons.end(), 303, Helper::createRectangle(100.5, 30.0, 110.0, 40.0));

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
            QVERIFY(std::abs(image.get(100, 15) - 0.5) < Helper::ROUNDING);
            QVERIFY(std::abs(image.get(100, 35) - 0.5) < Helper::ROUNDING);
            QVERIFY(Helper::isIndependentOfDivision(shape, page, generator));
        }
    }
}

void RasterCoverageTest::crowdedCellByLines()
{
    // Two sets of slanted stripes, 650 and 650 with four sides each, in one cell. They have over 2048 edges and 4 * 650 * 650 crossings, far over the limit
    // 16384 + 4 * 2600, so the coverage is computed from horizontal lines. The distance of the stripes is 0.1 pixel, their width 0.05.
    std::vector<Polygon> polygons;
    for (int i = 0; i < 650; ++i)
    {
        const double position = 0.1 * i;
        polygons.push_back({ QPointF(20.0 + position, -1.0), QPointF(20.05 + position, -1.0), QPointF(21.05 + position, 65.0), QPointF(21.0 + position, 65.0) });
        polygons.push_back({ QPointF(10.0, position), QPointF(95.0, position + 1.0), QPointF(95.0, position + 1.05), QPointF(10.0, position + 0.05) });
    }
    // A hole and a full place in the middle of them would need more edges; a pixel under the full square is exactly 1, one without any stripe exactly 0
    polygons.push_back(Helper::createRectangle(40.0, 30.0, 45.0, 35.0));
    const QRect page(0, 0, 200, 100);
    const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(polygons), QTransform(), page, false);
    QVERIFY(!shape.isNormalized());
    const RasterCoverageImage image = Helper::render(shape, page);
    for (int y = 30; y < 35; ++y)
    {
        for (int x = 40; x < 45; ++x)
        {
            QCOMPARE(image.get(x, y), 1.0f);
        }
        QCOMPARE(image.get(5, y), 0.0f);
        QCOMPARE(image.get(100, y), 0.0f);
    }

    // Exact coverage of some pixels from the stripes, which are there
    double largestError = 0.0;
    double errorSum = 0.0;
    for (const QPoint& pixel : { QPoint(50, 10), QPoint(33, 40), QPoint(70, 55), QPoint(30, 5), QPoint(80, 20), QPoint(15, 20), QPoint(15, 45) })
    {
        const QRect area(pixel, QSize(1, 1));
        std::vector<Polygon> nearPolygons;
        for (const Polygon& polygon : polygons)
        {
            const auto [minimumX, maximumX] = std::minmax({ polygon[0].x(), polygon[1].x(), polygon[2].x(), polygon[3].x() });
            const auto [minimumY, maximumY] = std::minmax({ polygon[0].y(), polygon[1].y(), polygon[2].y(), polygon[3].y() });
            if (minimumX < pixel.x() + 1.0 && maximumX > pixel.x() && minimumY < pixel.y() + 1.0 && maximumY > pixel.y())
            {
                nearPolygons.push_back(polygon);
            }
        }
        const double expected = Helper::getExactCoverage(nearPolygons, Qt::WindingFill, area)[0];
        const double error = std::abs(image.get(pixel.x(), pixel.y()) - expected);
        largestError = std::max(largestError, error);
        errorSum += error;
        // One or both sets of stripes cover a half of the pixel each
        QVERIFY(std::abs(expected - (pixel.x() < 20 ? 0.5 : 0.75)) < 0.01);
    }
    // About 1450 edges are in a row, so it has 16 lines. Each horizontal edge moves the mean by at most a half of the distance of the lines, and the upper and
    // lower sides of the stripes compensate each other, so the error is under that of one edge.
    qInfo() << "Largest error" << largestError << "mean" << errorSum / 7.0;
    QVERIFY(largestError < 0.5 / 16.0);
    std::mt19937 generator(32);
    QVERIFY(Helper::isIndependentOfDivision(shape, page, generator));

    // The number of the lines is the largest power of two up to 256, so that all of them have at most 32768 edges, that is 32 for 1024 edges and 16 for
    // 1026. The upper sides of two rectangles are at 0.27 and 0.30 of a pixel: the covered lines are those at (k + 0.5) / 32 or (k + 0.5) / 16 under them.
    // Up to 2048 edges and 147456 + 4 n crossings a cell is exact. Over 32768 edges there is still one line, in the middle of the pixel.
    struct Data
    {
        int pointCount = 0;
        double bottomRange = 0.0;   // How far on the side a line from the top to the bottom ends, 1 = anywhere
        double firstCoverage = 0.0;
        double secondCoverage = 0.0;
    };
    for (const auto& [pointCount, bottomRange, firstCoverage, secondCoverage] : { Data{ 1020, 1.0, 23.0 / 32.0, 22.0 / 32.0 }, Data{ 1022, 1.0, 12.0 / 16.0, 11.0 / 16.0 },
                                                                                  Data{ 2044, 0.05, 0.73, 0.7 }, Data{ 2046, 0.05, 6.0 / 8.0, 6.0 / 8.0 },
                                                                                  Data{ 34000, 1.0, 1.0, 1.0 } })
    {
        std::uniform_real_distribution<double> position(0.0, 1.0);
        Polygon scribble;
        for (int i = 0; i < pointCount; ++i)
        {
            // From the top to the bottom and back; a scribble with a small range goes slowly to the right side
            const double x = bottomRange == 1.0 ? position(generator) : double(i) / pointCount + bottomRange * position(generator);
            scribble.emplace_back(2.0 + 80.0 * x, i % 2 == 0 ? -2.0 : 66.0);
        }
        const PDFRasterShape crowdedShape = PDFRasterShape::createFill(Helper::createGeometry({ scribble, Helper::createRectangle(100.0, 20.27, 105.0, 30.0), Helper::createRectangle(110.0, 20.30, 115.0, 30.0) }), QTransform(), page, false);
        QVERIFY(!crowdedShape.isNormalized());
        const RasterCoverageImage crowdedImage = Helper::render(crowdedShape, page);
        QVERIFY2(std::abs(crowdedImage.get(102, 20) - firstCoverage) < Helper::ROUNDING, qPrintable(QString("%1: %2").arg(pointCount).arg(crowdedImage.get(102, 20))));
        QVERIFY2(std::abs(crowdedImage.get(112, 20) - secondCoverage) < Helper::ROUNDING, qPrintable(QString("%1: %2").arg(pointCount).arg(crowdedImage.get(112, 20))));
        QCOMPARE(crowdedImage.get(102, 25), 1.0f);
        QCOMPARE(crowdedImage.get(107, 25), 0.0f);
    }

    // Only the edges in the row count, not those of the whole cell: the scribble is above it. 63 rectangles have 126 edges in the rows from 50, and one or two
    // more make 128 of them and 130: 256 lines, or 128. The covered lines are those at (k + 0.5) / 256 under 0.27, that is from k = 69, and under 0.3 from 77.
    for (const int extraCount : { 1, 2 })
    {
        std::uniform_real_distribution<double> scribblePosition(2.0, 82.0);
        std::vector<Polygon> crowdedPolygons(1);
        for (int i = 0; i < 2500; ++i)
        {
            crowdedPolygons.front().emplace_back(scribblePosition(generator), i % 2 == 0 ? 1.0 : 49.0);
        }
        for (int i = 0; i < 61; ++i)
        {
            crowdedPolygons.push_back(Helper::createRectangle(2.0 + i, 50.0, 2.5 + i, 60.0));
        }
        crowdedPolygons.push_back(Helper::createRectangle(100.0, 52.27, 105.0, 58.0));
        crowdedPolygons.push_back(Helper::createRectangle(110.0, 52.30, 115.0, 58.0));
        for (int i = 0; i < extraCount; ++i)
        {
            crowdedPolygons.push_back(Helper::createRectangle(90.0 + 2.0 * i, 50.0, 91.0 + 2.0 * i, 60.0));
        }
        const PDFRasterShape crowdedShape = PDFRasterShape::createFill(Helper::createGeometry(crowdedPolygons), QTransform(), page, false);
        const RasterCoverageImage crowdedImage = Helper::render(crowdedShape, page);
        QVERIFY2(std::abs(crowdedImage.get(102, 52) - (extraCount == 1 ? 187.0 / 256.0 : 93.0 / 128.0)) < 1e-6, qPrintable(QString::number(crowdedImage.get(102, 52), 'g', 9)));
        QVERIFY2(std::abs(crowdedImage.get(112, 52) - (extraCount == 1 ? 179.0 / 256.0 : 90.0 / 128.0)) < 1e-6, qPrintable(QString::number(crowdedImage.get(112, 52), 'g', 9)));
        QCOMPARE(crowdedImage.get(102, 55), 1.0f);
        QCOMPARE(crowdedImage.get(107, 55), 0.0f);
    }

    // The bound of the error: nearly horizontal lines cover the whole pixels, so V is at most the number
    // of their edges in a pixel.
    {
        std::uniform_real_distribution<double> linePosition(5.0, 60.0);
        std::uniform_real_distribution<double> lineSlope(-0.3, 0.3);
        std::vector<Polygon> crowdedPolygons;
        for (int i = 0; i < 4000; ++i)
        {
            const double y1 = linePosition(generator);
            const double y2 = y1 + lineSlope(generator);
            crowdedPolygons.push_back({ QPointF(5.0, y1), QPointF(120.0, y2), QPointF(120.0, y2 + 0.03), QPointF(5.0, y1 + 0.03) });
        }
        const PDFRasterShape crowdedShape = PDFRasterShape::createFill(Helper::createGeometry(crowdedPolygons), QTransform(), page, false);
        const RasterCoverageImage crowdedImage = Helper::render(crowdedShape, page);
        for (const QPoint& pixel : { QPoint(20, 12), QPoint(60, 30), QPoint(100, 47), QPoint(80, 55) })
        {
            // Union of the lines at the middle of the pixel; they are nearly horizontal, so the coverage is a little different: 0.003 on a half of a pixel
            double edgeCount = 0.0;
            std::vector<std::pair<double, double>> intervals;
            for (const Polygon& polygon : crowdedPolygons)
            {
                const double y = polygon[0].y() + (polygon[1].y() - polygon[0].y()) * (pixel.x() + 0.5 - 5.0) / 115.0;
                if (y < pixel.y() + 1.0 && y + 0.03 > pixel.y())
                {
                    intervals.emplace_back(std::max(y, double(pixel.y())), std::min(y + 0.03, pixel.y() + 1.0));
                    edgeCount += 2.0;
                }
            }
            std::sort(intervals.begin(), intervals.end());
            double expected = 0.0;
            double end = 0.0;
            for (const auto& [first, last] : intervals)
            {
                expected += std::max(0.0, last - std::max(first, end));
                end = std::max(end, last);
            }
            // 260 to 520 edges are in a row, that is 64 or 128 lines
            const double error = std::abs(crowdedImage.get(pixel.x(), pixel.y()) - expected);
            QVERIFY2(error < edgeCount / (2.0 * 64.0), qPrintable(QString("%1 %2").arg(error).arg(edgeCount)));
            QVERIFY2(error < 0.08, qPrintable(QString("%1 %2").arg(error).arg(edgeCount)));
        }
    }

    // Vertices exactly at the lines, which are at odd multiples of 1/32: one edge ends there and another one begins, together they are one side
    std::uniform_real_distribution<double> position(2.0, 82.0);
    Polygon scribble;
    for (int i = 0; i < 1500; ++i)
    {
        scribble.emplace_back(position(generator), i % 2 == 0 ? -2.0 : 66.0);
    }
    // The right side is divided only at the lines: its edges go from one line to the next one
    Polygon divided = { QPointF(100.0, 20.0), QPointF(105.0, 20.0) };
    for (int i = 1; i < 32; i += 2)
    {
        divided.emplace_back(105.0, 25.0 + i / 32.0);
    }
    divided.insert(divided.end(), { QPointF(105.0, 30.0), QPointF(100.0, 30.0) });
    for (int i = 32; i >= 0; --i)
    {
        divided.emplace_back(100.0, 25.0 + i / 32.0);
    }
    // A hole by the even-odd rule, and a line there and back, which has no area on its side
    const Polygon inner = Helper::createRectangle(101.0, 22.0, 104.0, 29.0);
    const Polygon sliver = { QPointF(107.5, 22.0), QPointF(107.5, 29.0), QPointF(107.5, 24.5) };
    for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
    {
        const PDFRasterShape dividedShape = PDFRasterShape::createFill(Helper::createGeometry({ scribble, divided, inner, sliver }, fillRule), QTransform(), page, false);
        QVERIFY(!dividedShape.isNormalized());
        const RasterCoverageImage dividedImage = Helper::render(dividedShape, page);
        for (int y = 24; y < 27; ++y)
        {
            QCOMPARE(dividedImage.get(97, y), 0.0f);
            QCOMPARE(dividedImage.get(100, y), 1.0f);
            QCOMPARE(dividedImage.get(102, y), fillRule == Qt::WindingFill ? 1.0f : 0.0f);
            QCOMPARE(dividedImage.get(104, y), 1.0f);
            for (int x = 105; x < 128; ++x)
            {
                QCOMPARE(dividedImage.get(x, y), 0.0f);
            }
        }
    }
}

void RasterCoverageTest::crossedSharedOutline()
{
    // More than 20000 crossings are over the limit of an outline, but not of a cell. A shape, which is not widened, can be shared at more positions,
    // so it has no index of cells; the other one has it. Both are exact and the same.
    std::mt19937 generator(13);
    const QRect page(0, 0, 300, 200);
    std::uniform_real_distribution<double> positionX(-20.0, 330.0);
    std::uniform_real_distribution<double> positionY(-10.0, 190.0);
    Polygon scribble;
    for (int i = 0; i < 500; ++i)
    {
        scribble.emplace_back(positionX(generator), positionY(generator));
    }
    const QPointF offset(-10.3, 5.6);
    Polygon movedScribble = scribble;
    for (QPointF& point : movedScribble)
    {
        point += offset;
    }

    for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
    {
        const PDFRasterGeometry geometry = Helper::createGeometry({ scribble }, fillRule);
        const std::vector<double> expected = Helper::getExactCoverage({ movedScribble }, fillRule, page);
        PDFRasterOutlineCache cache;
        for (const bool isWidened : { false, true })
        {
            const PDFRasterShape shape = PDFRasterShape::createFill(geometry, QTransform::fromTranslate(offset.x(), offset.y()), page, isWidened, &cache);
            QVERIFY(!shape.isNormalized());
            const double error = Helper::getError(Helper::render(shape, page), expected);
            QVERIFY2(error < 2.0 * Helper::ROUNDING, qPrintable(QString::number(error)));
            QVERIFY(Helper::isIndependentOfDivision(shape, page, generator));
        }

        // A thin subpath cannot be united with it, it keeps its width
        const Polygon thin = Helper::createRectangle(3.0, 199.0, 13.0, 199.01);
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ scribble, thin }, fillRule), QTransform(), page, true);
        const RasterCoverageImage image = Helper::render(shape, page);
        QVERIFY(std::abs(image.get(5, 199) - 0.01) < Helper::ROUNDING);
    }
}

void RasterCoverageTest::degenerateOutlines()
{
    QElapsedTimer timer;
    timer.start();

    // A star with 10001 points, whose lines nearly go through its center: 5 * 10^7 crossings. By the nonzero rule everything is inside to the crossings
    // of the neighboring lines in the distance R * cos(k * a) / cos((k - 1) * a) from the center, a = pi / 10001, k = 5000.
    const QRect page(0, 0, 900, 900);
    Polygon star;
    for (int i = 0; i < 10001; ++i)
    {
        const double angle = 2.0 * std::numbers::pi * ((qint64(i) * 5000) % 10001) / 10001;
        star.emplace_back(450.0 + 400.0 * std::cos(angle), 450.0 + 400.0 * std::sin(angle));
    }
    const double angle = std::numbers::pi / 10001;
    const double innerRadius = 400.0 * std::cos(5000 * angle) / std::cos(4999 * angle);
    for (const bool isWidened : { false, true })
    {
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const RasterCoverageImage image = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ star }, fillRule), QTransform(), page, isWidened), QRect(300, 300, 550, 200));
            for (int y = image.area.top(); y <= image.area.bottom(); ++y)
            {
                for (int x = image.area.left(); x <= image.area.right(); ++x)
                {
                    const float value = image.get(x, y);
                    const double distance = std::hypot(x + 0.5 - 450.0, y + 0.5 - 450.0);
                    QVERIFY(value >= 0.0f && value <= 1.0f);
                    QVERIFY(distance < 401.0 || value == 0.0f);
                    QVERIFY(fillRule == Qt::OddEvenFill || distance > innerRadius - 1.0 || value == 1.0f);
                }
            }
        }
    }

    // Coordinates around 2^20, whose rounding is 2^-33 pixel, with vertices on the boundaries of the rows and columns
    std::mt19937 generator(15);
    const QRect farPage(1048576 - 12, -1048576 - 10, 24, 20);
    for (int i = 0; i < 40; ++i)
    {
        std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, 3, 5, 20.0, i % 2 == 0 ? 0.0 : 1.0);
        for (Polygon& polygon : polygons)
        {
            for (QPointF& point : polygon)
            {
                point += QPointF(farPage.left(), farPage.top());
            }
        }
        for (const bool isWidened : { false, true })
        {
            const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(polygons), QTransform(), farPage, isWidened);
            const double error = Helper::getError(Helper::render(shape, farPage), Helper::getExactCoverage(polygons, Qt::WindingFill, farPage));
            QVERIFY2(error < 2.0 * Helper::ROUNDING, qPrintable(QString("%1 %2").arg(i).arg(error)));
        }
    }

    // The same outline many times in both directions: the winding numbers are far from 1, the area is that of one
    std::vector<Polygon> repeatedPolygons;
    const std::vector<Polygon> polygons = Helper::createRandomPolygons(generator, 1, 6, 20.0, 0.0);
    for (int i = 0; i < 31; ++i)
    {
        repeatedPolygons.push_back(polygons[0]);
        if (i % 3 == 0)
        {
            std::reverse(repeatedPolygons.back().begin(), repeatedPolygons.back().end());
        }
    }
    // 31 = 11 + 20: both rules see an odd number of outlines and a sum, which is not zero
    for (const bool isWidened : { false, true })
    {
        for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
        {
            const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(repeatedPolygons, fillRule), QTransform(), PAGE, isWidened);
            const double error = Helper::getError(Helper::render(shape, PAGE), Helper::getExactCoverage(polygons, fillRule, PAGE));
            QVERIFY2(error < 2.0 * Helper::ROUNDING, qPrintable(QString::number(error)));
        }
    }
    QVERIFY(timer.elapsed() < 20000 * std::max(qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"), 1));
}

void RasterCoverageTest::largePage()
{
    // A page so large, that there would be more cells than the limit, and outlines, whose edges are in more of them. The index is left
    // out then, the coverage is the same.
    const QRect tile(20000, 30000, 128, 100);
    const QRect hugePage(0, 0, 2000000, 2000000);
    Polygon triangle;
    for (int i = 0; i < 6000; ++i)
    {
        triangle.emplace_back(0.3 + 300.0 * i, 0.2 + 300.0 * i);
    }
    triangle.emplace_back(0.3, 300.0 * 5999 + 0.2);
    const PDFRasterShape triangleShape = PDFRasterShape::createFill(Helper::createGeometry({ triangle }), QTransform(), hugePage, true);
    QVERIFY(triangleShape.getDataSize() < 2000000);
    const std::vector<double> expected = Helper::getExactCoverage({ { triangle.front(), triangle[5999], triangle.back() } }, Qt::WindingFill, QRect(20000, 20000, 60, 50));
    QVERIFY(Helper::getError(Helper::render(triangleShape, QRect(20000, 20000, 60, 50)), expected) < Helper::ROUNDING);
    QCOMPARE(Helper::render(triangleShape, tile).fill, PDFRasterFill::Full);

    // Horizontal stripes of the height 0.1 in the distance of 0.2. The sides of the first one are not among the edges, but they cross all columns;
    // the edges of the second one are slanted and go through all columns. The third one is turned, so its edges go through all rows and no column.
    const QRect page(0, 0, 32000, 32000);
    for (const auto& [slope, isTurned] : { std::pair<double, bool>(0.0, false), std::pair<double, bool>(0.05, false), std::pair<double, bool>(0.05, true) })
    {
        for (const int count : { 3000, 30000 })
        {
            Polygon stripes;
            for (int i = 0; i < count; ++i)
            {
                const double y = 0.2 * i;
                stripes.insert(stripes.end(), { QPointF(0.0, y), QPointF(32000.0, y + slope), QPointF(32000.0, y + 0.1 + slope), QPointF(0.0, y + 0.1) });
            }
            for (QPointF& point : stripes)
            {
                point = isTurned ? QPointF(point.y(), point.x()) : point;
            }
            const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ stripes }), QTransform(), page, true);
            QVERIFY(!shape.isNormalized() || count == 3000);
            // Over the limit there is no index: 120000 edges with 48 bytes in vectors, which can have a reserve
            QVERIFY2(count == 3000 || shape.getDataSize() < 20000000, qPrintable(QString::number(shape.getDataSize())));
            const RasterCoverageImage image = Helper::render(shape, isTurned ? QRect(300, 16000, 80, 200) : QRect(16000, 300, 200, 80));
            for (const float value : image.values)
            {
                QVERIFY(std::abs(value - 0.5) < 2.0 * Helper::ROUNDING);
            }
        }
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

    // Also behind another closed subpath
    PDFRasterGeometry twoSubpaths;
    twoSubpaths.elements = { Element::Move, Element::Line, Element::Line, Element::Close, Element::Move, Element::Close };
    twoSubpaths.points = { QPointF(2.0, 2.0), QPointF(5.0, 2.0), QPointF(5.0, 5.0), QPointF(14.0, 12.0) };
    Helper::finish(twoSubpaths);
    const RasterCoverageImage twoImage = Helper::render(PDFRasterShape::createStroke(twoSubpaths, createPen(6.0, Qt::RoundCap), QTransform(), PAGE), PAGE);
    QCOMPARE(twoImage.get(14, 12), 1.0f);
    QCOMPARE(twoImage.get(14, 13), 1.0f);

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

    // There and back: the turn has round, but not mitered joins. The line ends at its first point, but it is not closed.
    PDFRasterStroke turnStroke = createPen(4.0);
    const PDFRasterGeometry turnLine = Helper::createLine({ QPointF(5.0, 10.0), QPointF(15.0, 10.0), QPointF(5.0, 10.0) });
    QVERIFY(Helper::getError(Helper::render(PDFRasterShape::createStroke(turnLine, turnStroke, QTransform(), PAGE), PAGE), getRectangleCoverage({ { 5.0, 8.0, 15.0, 12.0 } })) < Helper::ROUNDING);
    turnStroke.join = Qt::RoundJoin;
    QVERIFY(std::abs(Helper::getSum(Helper::render(PDFRasterShape::createStroke(turnLine, turnStroke, QTransform(), PAGE), PAGE)) - 40.0 - 0.5 * std::numbers::pi * 4.0) < 2.0 * std::numbers::pi * PDFRasterShape::FLATTENING_TOLERANCE);

    // The operator h makes a join at both ends of such a line, with flat caps too
    const PDFRasterGeometry closedLine = Helper::createLine({ QPointF(5.0, 10.0), QPointF(15.0, 10.0) }, true);
    QVERIFY(std::abs(Helper::getSum(Helper::render(PDFRasterShape::createStroke(closedLine, turnStroke, QTransform(), PAGE), PAGE)) - 40.0 - std::numbers::pi * 4.0) < 4.0 * std::numbers::pi * PDFRasterShape::FLATTENING_TOLERANCE);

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
    // Two curves with such a width, the second one begins at the end of the first one
    PDFRasterGeometry curves;
    curves.elements = { Element::Move, Element::Cubic, Element::Cubic };
    curves.points = { QPointF(3.0, 10.0), QPointF(5.0, 16.0), QPointF(9.0, 16.0), QPointF(12.0, 12.0), QPointF(15.0, 8.0), QPointF(19.0, 9.0), QPointF(20.0, 15.0) };
    Helper::finish(curves);
    PDFRasterGeometry largeCurves = curves;
    for (QPointF& point : largeCurves.points)
    {
        point *= 10000.0;
    }
    Helper::finish(largeCurves);
    const RasterCoverageImage curveImage = Helper::render(PDFRasterShape::createStroke(curves, createPen(4.0), QTransform(), PAGE), PAGE);
    const RasterCoverageImage largeCurveImage = Helper::render(PDFRasterShape::createStroke(largeCurves, createPen(40000.0), QTransform::fromScale(1e-4, 1e-4), PAGE), PAGE);
    for (int y = 0; y < PAGE.height(); ++y)
    {
        for (int x = 0; x < PAGE.width(); ++x)
        {
            QVERIFY(std::abs(curveImage.get(x, y) - largeCurveImage.get(x, y)) < 2.0 * PDFRasterShape::FLATTENING_TOLERANCE);
        }
    }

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

    // A curve with a line, and only one of them in the page
    PDFRasterGeometry dot;
    dot.elements = { Element::Move, Element::Cubic, Element::Close, Element::Move, Element::Line };
    dot.points = { QPointF(4.0, 4.0), QPointF(4.0, 12.0), QPointF(14.0, 12.0), QPointF(14.0, 4.0), QPointF(2.0, 17.0), QPointF(12.0, 17.0) };
    Helper::finish(dot);
    // The area between the curve and its chord: y - 4 = 24 * t * (1 - t), dx / dt = 60 * t * (1 - t)
    double curveArea = 0.0;
    for (int i = 0; i < 100000; ++i)
    {
        const double t = (i + 0.5) / 100000.0;
        curveArea += 24.0 * t * (1.0 - t) * 60.0 * t * (1.0 - t) / 100000.0;
    }
    QVERIFY(std::abs(Helper::getSum(Helper::render(PDFRasterShape::createFill(dot, QTransform(), PAGE, true), PAGE)) - curveArea - 2.5) < 0.05);
    const Polygon farThin = Helper::createRectangle(500.0, 5.0, 510.0, 5.02);
    const Polygon farThick = Helper::createRectangle(500.0, 5.0, 510.0, 15.0);
    QVERIFY(std::abs(getArea({ thick, farThin }, true) - 50.0) < 1e-3);
    QVERIFY(std::abs(getArea({ thin, farThick }, true) - 1.0) < 1e-3);

    // The widened line goes 2 pixels into the thick rectangle and 4 out of it: the common part is counted once
    const Polygon crossing = Helper::createRectangle(10.0, 12.0, 16.0, 12.01);
    for (const Qt::FillRule fillRule : { Qt::WindingFill, Qt::OddEvenFill })
    {
        QVERIFY(std::abs(getArea({ thick, crossing }, true, fillRule) - 50.4) < 1e-3);
    }

    // One with an area of only 0.2 pixels, a half of it out of the thick rectangle
    QVERIFY(std::abs(getArea({ thick, Helper::createRectangle(11.0, 12.0, 13.0, 12.01) }, true) - 50.1) < 1e-3);

    // The same in a mirrored user space (the usual one of PDF) and in one, which is not
    for (const double sign : { -1.0, 1.0 })
    {
        const QTransform matrix(1.0, 0.0, 0.0, sign, 0.0, sign < 0.0 ? 20.0 : 0.0);
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ thick, crossing }), matrix, PAGE, true);
        QVERIFY(std::abs(Helper::getSum(Helper::render(shape, PAGE)) - 50.4) < 1e-3);
    }

    // The other subpath, which is not a rectangle, has to be at the place of the matrix too: the line without an area is far from it, 10 x 0.25
    const Polygon triangle = { QPointF(1.0, 1.0), QPointF(9.0, 2.0), QPointF(3.0, 8.0) };
    const Polygon farLine = { QPointF(1.0, 14.0), QPointF(11.0, 14.0) };
    const RasterCoverageImage movedImage = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ triangle, farLine }), QTransform::fromTranslate(3.25, 2.5), PAGE, true), PAGE);
    Polygon movedTriangle = triangle;
    for (QPointF& point : movedTriangle)
    {
        point += QPointF(3.25, 2.5);
    }
    const Polygon movedLine = Helper::createRectangle(4.25, 16.5 - 0.125, 14.25, 16.5 + 0.125);
    QVERIFY(Helper::getError(movedImage, Helper::getExactCoverage({ movedTriangle, movedLine }, Qt::WindingFill, PAGE)) < Helper::ROUNDING);

    // Lines without an area in two directions: more crossings than the limit of an outline. Each has the width 0.25 and nothing of them is lost, with
    // another subpath in the path and without it.
    const QRect page(0, 0, 300, 300);
    std::vector<Polygon> grid;
    for (int i = 0; i < 90; ++i)
    {
        const double position = 3.0 * i + 1.5;
        grid.push_back({ QPointF(position, 0.0), QPointF(position + 0.1, 270.0) });
        grid.push_back({ QPointF(270.0, position + 0.1), QPointF(0.0, position) });
    }
    for (const bool hasOther : { false, true })
    {
        if (hasOther)
        {
            // It is drawn in the opposite direction
            grid.push_back({ QPointF(280.0, 280.0), QPointF(280.0, 290.0), QPointF(290.0, 290.0), QPointF(290.0, 280.0) });
            grid.push_back({ QPointF(12.0, 12.0), QPointF(12.0, 15.0), QPointF(15.0, 15.0), QPointF(15.0, 12.0) });
        }
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(grid, Qt::OddEvenFill), QTransform(), page, true);
        QVERIFY(!shape.isNormalized());
        const RasterCoverageImage image = Helper::render(shape, page);
        for (int i = 0; i < 89; ++i)
        {
            // The pixel of a line, a pixel with a crossing (0.25 + 0.25 - 0.25 * 0.25), and a pixel without a line
            QVERIFY(std::abs(image.get(3 * i + 1, 48) - 0.25) < 1e-3);
            QVERIFY(std::abs(image.get(3 * i + 1, 61) - 0.4375) < 1e-3);
            QCOMPARE(image.get(3 * i + 2, 48), 0.0f);
        }
        QCOMPARE(image.get(285, 285), hasOther ? 1.0f : 0.0f);
        QCOMPARE(image.get(13, 13), hasOther ? 1.0f : image.get(16, 13));
        if (hasOther)
        {
            QCOMPARE(image.get(12, 12), 1.0f);
            QCOMPARE(image.get(14, 14), 1.0f);
        }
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

        // The same with x and y exchanged
        PDFRasterGeometry turnedGeometry = geometry;
        for (QPointF& point : turnedGeometry.points)
        {
            point = QPointF(point.y(), point.x());
        }
        const RasterCoverageImage turnedImage = Helper::render(PDFRasterShape::createFill(turnedGeometry, QTransform(), PAGE, false), PAGE);
        for (int y = 0; y < PAGE.height(); ++y)
        {
            for (int x = 0; x < PAGE.height(); ++x)
            {
                QVERIFY(std::abs(turnedImage.get(y, x) - expected[size_t(y * PAGE.width() + x)]) < 1.5 * PDFRasterShape::FLATTENING_TOLERANCE);
            }
        }

        geometry.elements.pop_back();
        if (size == 1.0e5)
        {
            // The upper side of a line of the width 900 around the curve, which is 450 pixels under the page
            PDFRasterGeometry lowerGeometry = geometry;
            for (QPointF& point : lowerGeometry.points)
            {
                point.ry() += 450.0;
            }
            const double wideError = Helper::getError(Helper::render(PDFRasterShape::createStroke(lowerGeometry, createPen(900.0), QTransform(), PAGE), PAGE), expected);
            QVERIFY2(wideError < 3.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString::number(wideError)));
        }
        const PDFRasterShape stroke = PDFRasterShape::createStroke(geometry, createPen(3.0), QTransform(), PAGE);
        const double strokeError = Helper::getError(Helper::render(stroke, PAGE), expectedStroke);
        QVERIFY2(strokeError < 3.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1: %2").arg(size).arg(strokeError)));
        // The part outside of the page is not divided
        QVERIFY(stroke.getEdgeCount() < 2000);
    }
}

void RasterCoverageTest::wideLinesOfCurves()
{
    // The parabola y = middle + x^2 / (2 * radius) turns by about 0.5 on the whole. Its sides are parallel curves in the distance of half of the width. The
    // wider the line, the shorter are the parts of the curve: the last line needs more of them than the small curve itself.
    struct Case
    {
        double radius;
        double size;
        double half;
        double sign;    // 1 = the upper side is in the page, -1 = the lower one
    };
    for (const auto& [radius, size, half, sign] : { Case{ 400.0, 100.0, 20.0, 1.0 }, Case{ 400.0, 100.0, 20.0, -1.0 }, Case{ 80.0, 20.0, 400.0, 1.0 } })
    {
        // The side in the page has its vertex at y = 10
        const double middle = 10.0 + half * sign;
        const double height = size * size / (2.0 * radius);
        PDFRasterGeometry geometry;
        geometry.elements = { Element::Move, Element::Cubic };
        geometry.points = { QPointF(12.0 - size, middle + height), QPointF(12.0 - size / 3.0, middle - height / 3.0), QPointF(12.0 + size / 3.0, middle - height / 3.0), QPointF(12.0 + size, middle + height) };
        Helper::finish(geometry);

        // The point of the side at the parameter u is u * (1 + sign * half / (radius * normal)), middle + u^2 / (2 * radius) - sign * half / normal. Its y
        // is searched in 100 columns of each pixel.
        std::vector<double> sides;
        for (int i = 0; i < 100 * PAGE.width(); ++i)
        {
            const double x = (i + 0.5) / 100.0 - 12.0;
            double begin = -size;
            double end = size;
            for (int j = 0; j < 60; ++j)
            {
                const double u = 0.5 * (begin + end);
                const bool isBefore = u * (1.0 + sign * half / (radius * std::hypot(1.0, u / radius))) < x;
                (isBefore ? begin : end) = u;
            }
            sides.push_back(middle + begin * begin / (2.0 * radius) - sign * half / std::hypot(1.0, begin / radius));
        }
        std::vector<double> expected;
        for (int y = 0; y < PAGE.height(); ++y)
        {
            for (int x = 0; x < PAGE.width(); ++x)
            {
                double area = 0.0;
                for (int i = 0; i < 100; ++i)
                {
                    const double side = sides[size_t(100 * x + i)];
                    area += std::clamp(sign > 0.0 ? y + 1.0 - side : side - y, 0.0, 1.0) / 100.0;
                }
                expected.push_back(area);
            }
        }
        // Also in another user space, where the coordinates are far from its origin
        for (const double scale : { 1.0, 50.0, 0.02 })
        {
            const QPointF shift(scale == 1.0 ? 0.0 : 3000.0, scale == 1.0 ? 0.0 : -5000.0);
            PDFRasterGeometry movedGeometry = geometry;
            for (QPointF& point : movedGeometry.points)
            {
                point = (point - shift) / scale;
            }
            Helper::finish(movedGeometry);
            const double error = Helper::getError(Helper::render(PDFRasterShape::createStroke(movedGeometry, createPen(2.0 * half / scale), QTransform(scale, 0.0, 0.0, scale, shift.x(), shift.y()), PAGE), PAGE), expected);
            QVERIFY2(error < 3.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1 %2 %3: %4").arg(half).arg(sign).arg(scale).arg(error)));
        }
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

    // Curves with such points end
    for (const double size : { 1.0e12, 1.0e200, 1.0e307 })
    {
        PDFRasterGeometry curve;
        curve.elements = { Element::Move, Element::Cubic, Element::Cubic };
        curve.points = { QPointF(5.0, -size), QPointF(size, size), QPointF(-size, 5.0), QPointF(5.0, 5.0), QPointF(-size, -size), QPointF(size, 0.3 * size), QPointF(3.0, size) };
        for (const PDFRasterShape& shape : { PDFRasterShape::createFill(curve, QTransform(), PAGE, true), PDFRasterShape::createStroke(curve, createPen(1.0), QTransform(), PAGE) })
        {
            for (const float value : Helper::render(shape, PAGE).values)
            {
                QVERIFY(value >= 0.0f && value <= 1.0f);
            }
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

    // A pen larger than all devices (PDFDeviceGeometry::MAXIMUM_COORDINATE) and an infinite one
    const PDFRasterGeometry shortLine = Helper::createLine({ QPointF(0.0, 0.0), QPointF(1e-5, 1e-5) });
    QVERIFY(PDFRasterShape::createStroke(shortLine, createPen(1e12), QTransform(), PAGE).isEmpty());
    QVERIFY(PDFRasterShape::createStroke(shortLine, createPen(1e12), QTransform::fromScale(1e300, 1e300), PAGE).isEmpty());

    // The numbers overflow only in the matrix
    QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ { QPointF(1e200, 0.0), QPointF(0.0, 1e200), QPointF(-1e200, 0.0) } }), QTransform::fromScale(1e200, 1e200), PAGE, true).isEmpty());

    // All the points are finite, but the width of their box is not
    const Polygon widest = { QPointF(-1.7e308, 0.0), QPointF(1.7e308, 5.0), QPointF(5.0, 15.0) };
    QVERIFY(PDFRasterShape::createFill(Helper::createGeometry({ widest }), QTransform(), PAGE, false).isEmpty());
    QVERIFY(PDFRasterShape::createStroke(Helper::createLine(widest), createPen(1.0), QTransform(), PAGE).isEmpty());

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

    // Corners of a rectangle, but two lines, or without a beginning
    for (const std::vector<Element>& elements : { std::vector<Element>{ Element::Move, Element::Line, Element::Move, Element::Line }, { Element::Line, Element::Line, Element::Line, Element::Line } })
    {
        PDFRasterGeometry lines = Helper::createGeometry({ Helper::createRectangle(2.0, 2.0, 10.0, 10.0) });
        lines.elements = elements;
        QVERIFY(PDFRasterShape::createFill(lines, QTransform(), PAGE, false).isEmpty());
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

    QVERIFY2(timer.elapsed() < 30000 * std::max(qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"), 1), qPrintable(QString::number(timer.elapsed())));
}

void RasterCoverageTest::tooManyPointsOfCurves()
{
    // The parabola y = height * (x / size)^2 with its vertex in the middle of the page. The numbers are chosen so that halving it is exact. It is so large
    // that it is halved about 60 times to each side also with the largest tolerance. When there are too many such curves, each of them is one line.
    const QRect page(-10, -10, 20, 20);
    const double size = 3.0 * std::ldexp(1.0, 140);
    const QPointF first(-size, size);
    const QPointF second(size, size);
    const QPointF control1(-size / 3.0, -size / 3.0);
    const QPointF control2(size / 3.0, -size / 3.0);

    for (const int count : { 1, 25000 })
    {
        // Closed over the page: over the curve is the upper half of the page, over the line instead of the curve is the whole page
        PDFRasterGeometry area;
        PDFRasterGeometry line;
        for (int i = 0; i < count; ++i)
        {
            area.elements.insert(area.elements.end(), { i == 0 ? Element::Move : Element::Line, Element::Cubic, Element::Line });
            area.points.insert(area.points.end(), { first, control1, control2, second, QPointF(0.0, -size) });
            line.elements.insert(line.elements.end(), { Element::Move, Element::Cubic });
            line.points.insert(line.points.end(), { first, control1, control2, second });
        }
        Helper::finish(area);
        Helper::finish(line);
        const bool isLine = count > 1;

        const RasterCoverageImage areaImage = Helper::render(PDFRasterShape::createFill(area, QTransform(), page, false), page);
        QVERIFY(std::abs(Helper::getSum(areaImage) - (isLine ? 400.0 : 200.0)) < 1.0);
        const RasterCoverageImage lineImage = Helper::render(PDFRasterShape::createStroke(line, createPen(2.0), QTransform(), page), page);
        QVERIFY(std::abs(Helper::getSum(lineImage) - (isLine ? 0.0 : 40.0)) < 1.0);
    }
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
        // Some sizes, turned or not, any position, also out of the page
        const double scale = i % 3 == 0 ? 20.0 : 35.0;
        const QTransform matrix(i % 7 == 0 ? 10.0 : scale, i % 5 == 0 ? 5.0 : 0.0, 0.0, -scale, position(generator) - 10.0, position(generator) + 20.0);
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
    // A rectangle has no outline
    const PDFRasterShape rectangle = PDFRasterShape::createFill(Helper::createGeometry({ Helper::createRectangle(1.0, 1.0, 5.0, 5.0) }), QTransform(), PAGE, true);
    QVERIFY(rectangle.isRectangle() && rectangle.isNormalized());
    QCOMPARE(rectangle.getEdgeCount(), size_t(0));
    QCOMPARE(rectangle.getDataSize(), size_t(0));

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

void RasterCoverageTest::verticalEdgesOfTiles()
{
    // The vertical left and right sides of the shapes are at whole pixels, the division into tiles is exactly there, and the heights are any numbers: the
    // rounded height is taken by the pixels inside, at the side and behind it, so they are the same bits
    std::mt19937 generator(33);
    std::uniform_real_distribution<double> position(1.0, 19.0);
    PDFRasterShape::Workspace workspace;
    for (int i = 0; i < 2000; ++i)
    {
        const double left = 3.0 + double(generator() % 4);
        const double right = 14.0 + double(generator() % 4);
        const Polygon polygon = { QPointF(left, position(generator)), QPointF(right, position(generator)), QPointF(right, position(generator)), QPointF(left, position(generator)) };
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), PAGE, false);
        const RasterCoverageImage whole = Helper::render(shape, PAGE);
        for (const int column : { int(left), int(left) + 1, int(right) })
        {
            const RasterCoverageImage part = Helper::render(shape, QRect(column, 0, PAGE.width() - column, PAGE.height()));
            for (int y = 0; y < PAGE.height(); ++y)
            {
                for (int x = column; x < PAGE.width(); ++x)
                {
                    QCOMPARE(std::bit_cast<quint32>(part.get(x, y)), std::bit_cast<quint32>(whole.get(x, y)));
                }
            }
        }
    }
}

void RasterCoverageTest::countedWork()
{
    // The work is counted from the numbers of the edges, so it is always the same, and it grows with the crossings
    const QRect page(0, 0, 200, 200);
    std::mt19937 generator(34);
    auto createScribble = [&generator](int count)
    {
        std::uniform_real_distribution<double> position(1.0, 60.0);
        Polygon polygon;
        for (int i = 0; i < count; ++i)
        {
            polygon.emplace_back(2.0 * position(generator), position(generator));
        }
        return polygon;
    };
    auto getDrawingWork = [&page](const PDFRasterShape& shape, PDFRasterShape::Workspace& workspace)
    {
        Helper::render([&shape](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return shape.getCoverage(plane, usedWorkspace); }, page, workspace);
        return workspace.takeWork();
    };

    PDFRasterShape::Workspace workspace;
    QCOMPARE(workspace.takeWork(), quint64(0));
    const PDFRasterShape rectangle = PDFRasterShape::createFill(Helper::createGeometry({ Helper::createRectangle(1.0, 1.0, 50.0, 50.0) }), QTransform(), page, true);
    QCOMPARE(rectangle.getWork(), size_t(0));
    QCOMPARE(rectangle.getDrawnEdgeCount(), size_t(0));

    // A triangle over several cells, which has no use for them, by the numbers of PDFRasterResolver::getWork: 3 edges, 2 bands with 2 edges each, 3 edges of the result. Drawn, each edge has 2 units.
    const PDFRasterShape triangle = PDFRasterShape::createFill(Helper::createGeometry({ { QPointF(5.0, 5.0), QPointF(180.0, 20.0), QPointF(20.0, 160.0) } }), QTransform(), page, true);
    QCOMPARE(triangle.getWork(), size_t(6 * 3 + 2 * 3 + 6 * 3));
    QCOMPARE(triangle.getDrawnEdgeCount(), size_t(3));
    QCOMPARE(getDrawingWork(triangle, workspace), quint64(2 * 3));

    // 2400 squares, each of them in one cell, and a rectangle through three rows of cells, whose two edges are in each of them
    const std::vector<Polygon> squares = Helper::addSquares({ Helper::createRectangle(170.5, 10.0, 171.5, 190.0) }, QPointF(4.0, 4.0));
    const PDFRasterShape largeShape = PDFRasterShape::createFill(Helper::createGeometry(squares), QTransform(), page, true);
    QVERIFY(!largeShape.isNormalized());
    QCOMPARE(largeShape.getEdgeCount(), size_t(4802));
    QCOMPARE(largeShape.getDrawnEdgeCount(), size_t(4806));
    // The creation of the index has 2 units for each edge in each cell
    QCOMPARE(largeShape.getWork(), size_t(6 * 4802 + 2 * 4806));

    // The outline of a glyph has no index: each of the 3 x 2 cells goes through all the edges
    Polygon glyph = createScribble(420);
    for (QPointF& point : glyph)
    {
        point = QPointF(3.0 * point.x(), 2.0 * point.y());
    }
    PDFRasterOutlineCache cache;
    const PDFRasterShape glyphShape = PDFRasterShape::createFill(Helper::createGeometry({ glyph }), QTransform::fromTranslate(256.0, 128.0), QRect(0, 0, 700, 400), false, &cache);
    QVERIFY(!glyphShape.isNormalized());
    QCOMPARE(glyphShape.getDrawnEdgeCount(), 6 * glyphShape.getEdgeCount());

    quint64 previousWork = 0;
    for (const int count : { 10, 100, 700, 2500 })
    {
        const Polygon scribble = createScribble(count);
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ scribble }), QTransform(), page, true);
        QVERIFY(shape.getWork() >= size_t(count));
        const quint64 work = getDrawingWork(shape, workspace);
        QVERIFY(work > previousWork);
        QCOMPARE(getDrawingWork(shape, workspace), work);
        QCOMPARE(workspace.takeWork(), quint64(0));
        // Two calls are added
        Helper::render([&shape](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return shape.getCoverage(plane, usedWorkspace); }, page, workspace);
        QCOMPARE(getDrawingWork(shape, workspace), 2 * work);
        previousWork = work;

        // A cell has the same work for any columns; its sampled lines are those of the drawn rows
        if (count == 2500)
        {
            std::array<quint64, 3> works = { };
            const std::array<QRect, 3> areas = { QRect(0, 0, 128, 64), QRect(20, 0, 10, 64), QRect(0, 10, 128, 20) };
            for (size_t i = 0; i < areas.size(); ++i)
            {
                Helper::render([&shape](const PDFRasterPlane& plane, PDFRasterShape::Workspace& usedWorkspace) { return shape.getCoverage(plane, usedWorkspace); }, areas[i], workspace);
                works[i] = workspace.takeWork();
            }
            QCOMPARE(works[1], works[0]);
            // The rows, which are not drawn: the edges in each of them and the largest power of two up to 256 of lines, which go through at most 32768 edges
            quint64 expectedWork = 0;
            for (int row = 0; row < 64; ++row)
            {
                quint64 edgeCount = 0;
                for (int i = 0; i < count; ++i)
                {
                    const double y1 = scribble[size_t(i)].y();
                    const double y2 = scribble[size_t((i + 1) % count)].y();
                    edgeCount += std::min(y1, y2) < row + 1 && std::max(y1, y2) > row ? 1 : 0;
                }
                quint64 lineCount = 256;
                while (lineCount > 1 && lineCount * edgeCount > 32768)
                {
                    lineCount /= 2;
                }
                expectedWork += row >= 10 && row < 30 ? 0 : lineCount * edgeCount;
            }
            QCOMPARE(works[0] - works[2], expectedWork);
        }
    }
    // A crowded cell needs much more than its edges, but not more than the limits: 26384 crossings, twice as many edges of the result,
    // the steps and 64 rows by the lines through 32768 edges, all of them under 5 * 10^6
    QVERIFY2(previousWork > 200000 && previousWork < 5000000, qPrintable(QString::number(previousWork)));
}

void RasterCoverageTest::curvesOfOneSide()
{
    // One of both second differences of the control points is zero or small, the other one decides about the number of the lines. Also control points at the ends.
    const std::vector<std::array<QPointF, 4>> curves = {
        { QPointF(2.0, 2.0), QPointF(8.0, 2.0), QPointF(14.0, 2.0), QPointF(8.0, 16.0) },
        { QPointF(8.0, 16.0), QPointF(14.0, 2.0), QPointF(8.0, 2.0), QPointF(2.0, 2.0) },
        { QPointF(2.0, 3.0), QPointF(20.0, 8.0), QPointF(2.0, 3.0), QPointF(8.0, 18.0) },
        { QPointF(8.0, 18.0), QPointF(2.0, 3.0), QPointF(20.0, 8.0), QPointF(2.0, 3.0) },
        { QPointF(2.0, 2.0), QPointF(2.0, 2.0), QPointF(20.0, 4.0), QPointF(20.0, 18.0) },
        { QPointF(2.0, 2.0), QPointF(2.0, 16.0), QPointF(20.0, 18.0), QPointF(20.0, 18.0) },
        { QPointF(2.0, 2.0), QPointF(2.0, 18.0), QPointF(2.0, 18.0), QPointF(20.0, 18.0) },
        { QPointF(3.0, 3.0), QPointF(20.0, 3.0), QPointF(3.0, 17.0), QPointF(20.0, 17.0) } };
    for (const std::array<QPointF, 4>& points : curves)
    {
        // From curves with only a few lines
        for (const double scale : { 1.0, 0.1, 0.02 })
        {
            std::array<QPointF, 4> scaled = points;
            for (QPointF& point : scaled)
            {
                point = QPointF(5.3, 6.4) * (1.0 - scale) + point * scale;
            }
            PDFRasterGeometry geometry;
            geometry.elements = { Element::Move, Element::Cubic, Element::Close };
            geometry.points.assign(scaled.cbegin(), scaled.cend());
            Helper::finish(geometry);
            Polygon polygon = getCurvePoints(scaled, 1000);
            polygon.insert(polygon.begin(), scaled[0]);
            const RasterCoverageImage reference = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), PAGE, false), PAGE);
            const double error = Helper::getError(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE), std::vector<double>(reference.values.cbegin(), reference.values.cend()));
            QVERIFY2(error < 2.0 * std::numbers::sqrt2 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1: %2").arg(scale).arg(error)));
        }
    }
}

void RasterCoverageTest::randomLargeCurves()
{
    // Curves with the points far from the page, which go through it: a part of a curve is left out only when it is out of the page. The reference are lines; the last curve of a
    // point in the page would otherwise be hidden by the others, so each geometry has one curve.
    std::mt19937 generator(21);
    int count = 0;
    for (int i = 0; i < 4000 && count < 120; ++i)
    {
        std::uniform_real_distribution<double> position(-3000.0, 3000.0);
        std::array<QPointF, 4> points;
        for (QPointF& point : points)
        {
            point = QPointF(position(generator), position(generator));
        }
        // The point at 1/3 or 2/3 of the parameter is moved to the page
        const double t = i % 2 == 0 ? 1.0 / 3.0 : 2.0 / 3.0;
        const double s = 1.0 - t;
        const QPointF middle = points[0] * s * s * s + points[1] * 3.0 * s * s * t + points[2] * 3.0 * s * t * t + points[3] * t * t * t;
        if (std::abs(middle.x()) > 1500.0 || std::abs(middle.y()) > 1500.0)
        {
            continue;
        }
        for (QPointF& point : points)
        {
            point += QPointF(12.0, 10.0) - middle;
        }
        ++count;

        PDFRasterGeometry geometry;
        geometry.elements = { Element::Move, Element::Cubic, Element::Close };
        geometry.points.assign(points.cbegin(), points.cend());
        Helper::finish(geometry);
        Polygon polygon = getCurvePoints(points, 4000);
        polygon.insert(polygon.begin(), points[0]);
        const RasterCoverageImage reference = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), PAGE, false), PAGE);
        const double error = Helper::getError(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE), std::vector<double>(reference.values.cbegin(), reference.values.cend()));
        QVERIFY2(error < 2.0 * std::numbers::sqrt2 * PDFRasterShape::FLATTENING_TOLERANCE + 0.002, qPrintable(QString("%1: %2").arg(i).arg(error)));

        // The same for a line, whose caps are out of the page
        geometry.elements.pop_back();
        const RasterCoverageImage lineReference = Helper::render(PDFRasterShape::createStroke(Helper::createLine(polygon), createPen(7.0), QTransform(), PAGE), PAGE);
        const double lineError = Helper::getError(Helper::render(PDFRasterShape::createStroke(geometry, createPen(7.0), QTransform(), PAGE), PAGE), std::vector<double>(lineReference.values.cbegin(), lineReference.values.cend()));
        QVERIFY2(lineError < 4.0 * std::numbers::sqrt2 * PDFRasterShape::FLATTENING_TOLERANCE + 0.002, qPrintable(QString("line %1: %2").arg(i).arg(lineError)));
    }
    QCOMPARE(count, 120);
}

void RasterCoverageTest::sharpTurns()
{
    // There and back in all directions: a round join is a half of a circle on the outer side of the turn (8.4.3.4)
    PDFRasterStroke stroke = createPen(4.0);
    stroke.join = Qt::RoundJoin;
    for (const QPointF& direction : { QPointF(1.0, 0.0), QPointF(-1.0, 0.0), QPointF(0.0, 1.0), QPointF(0.0, -1.0), QPointF(0.6, 0.8), QPointF(-0.6, 0.8), QPointF(0.6, -0.8), QPointF(-0.8, -0.6) })
    {
        const QPointF start(12.0, 10.0);
        const QPointF end = start + 6.0 * direction;
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(Helper::createLine({ start, end, start }), stroke, QTransform(), PAGE), PAGE);
        QVERIFY(std::abs(Helper::getSum(image) - 24.0 - 2.0 * std::numbers::pi) < 2.0 * std::numbers::pi * PDFRasterShape::FLATTENING_TOLERANCE);
        const QPointF top = end + 1.2 * direction;
        QVERIFY(image.get(int(std::floor(top.x())), int(std::floor(top.y()))) > 0.4f);

        // The way back is shorter: the angle is exactly the half of a turn
        const PDFRasterGeometry line = Helper::createLine({ start, end, start + 2.0 * direction });
        const RasterCoverageImage shorter = Helper::render(PDFRasterShape::createStroke(line, stroke, QTransform(), PAGE), PAGE);
        QVERIFY(std::abs(Helper::getSum(shorter) - 24.0 - 2.0 * std::numbers::pi) < 2.0 * std::numbers::pi * PDFRasterShape::FLATTENING_TOLERANCE);
    }

    // Exact numbers in a slanted direction: the way back has exactly the opposite one
    for (const QPointF& half : { QPointF(3.0, 4.0), QPointF(-3.0, 4.0), QPointF(4.0, -3.0), QPointF(-4.0, -3.0) })
    {
        const QPointF middle(12.0, 10.0);
        const PDFRasterGeometry line = Helper::createLine({ middle, middle + half, middle - half });
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(line, stroke, QTransform(), PAGE), PAGE);
        QVERIFY(std::abs(Helper::getSum(image) - 40.0 - 2.0 * std::numbers::pi) < 2.0 * std::numbers::pi * PDFRasterShape::FLATTENING_TOLERANCE);
    }
}

void RasterCoverageTest::openLoop()
{
    // A curve that returns to its beginning is closed only by the operator h (8.5.2.1): the miter at [8, 10] is only in the closed one
    PDFRasterGeometry loop;
    loop.elements = { Element::Move, Element::Cubic };
    loop.points = { QPointF(8.0, 10.0), QPointF(18.0, 0.0), QPointF(18.0, 20.0), QPointF(8.0, 10.0) };
    Helper::finish(loop);
    QCOMPARE(Helper::render(PDFRasterShape::createStroke(loop, createPen(6.0), QTransform(), PAGE), PAGE).get(6, 9), 0.0f);
    loop.elements.push_back(Element::Close);
    QCOMPARE(Helper::render(PDFRasterShape::createStroke(loop, createPen(6.0), QTransform(), PAGE), PAGE).get(6, 9), 1.0f);
}

void RasterCoverageTest::nearlyRectangles()
{
    // Trapezoids with two right angles, from each corner and in both directions: three of the four sides are those of a rectangle
    for (int i = 0; i < 4; ++i)
    {
        for (const QPointF& shift : { QPointF(3.0, 0.0), QPointF(0.0, 3.0) })
        {
            Polygon polygon = Helper::createRectangle(4.0, 4.0, 14.0, 13.0);
            polygon[size_t(i)] += shift;
            for (int j = 0; j < 4; ++j)
            {
                std::rotate(polygon.begin(), polygon.begin() + 1, polygon.end());
                for (int k = 0; k < 2; ++k)
                {
                    std::reverse(polygon.begin(), polygon.end());
                    const std::vector<double> expected = Helper::getExactCoverage({ polygon }, Qt::WindingFill, PAGE);
                    // Four points and four points with the first one again at the end
                    Polygon repeated = polygon;
                    repeated.push_back(polygon.front());
                    for (const Polygon& points : { polygon, repeated })
                    {
                        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ points }), QTransform(), PAGE, false);
                        QVERIFY(!shape.isRectangle());
                        QVERIFY(Helper::getError(Helper::render(shape, PAGE), expected) < Helper::ROUNDING);
                    }
                }
            }
        }
    }
}

void RasterCoverageTest::thinAreasInAllDirections()
{
    // The rule of PDFDeviceGeometry: a thin area gets the width of 0.1 pixel, wherever its first point is and wherever it is in the page
    auto getArea = [](const std::vector<Polygon>& polygons) { return Helper::getSum(Helper::render(PDFRasterShape::createFill(Helper::createGeometry(polygons), QTransform(), PAGE, true), PAGE)); };
    for (const bool isVertical : { false, true })
    {
        Polygon thin = { QPointF(7.0, 5.0), QPointF(12.0, 5.0), QPointF(12.0, 5.02), QPointF(7.0, 5.02), QPointF(2.0, 5.02), QPointF(2.0, 5.0) };
        if (isVertical)
        {
            std::for_each(thin.begin(), thin.end(), [](QPointF& point) { point = point.transposed(); });
        }
        for (size_t i = 0; i < thin.size(); ++i)
        {
            std::rotate(thin.begin(), thin.begin() + 1, thin.end());
            for (int j = 0; j < 2; ++j)
            {
                std::reverse(thin.begin(), thin.end());
                QVERIFY(std::abs(getArea({ thin }) - 1.0) < 1e-3);
            }
        }
    }

    // In a slanted direction, from each corner
    for (const Polygon& points : { Polygon{ QPointF(4.0, 4.0), QPointF(10.0, 12.0), QPointF(9.984, 12.012), QPointF(3.984, 4.012) }, Polygon{ QPointF(8.0, 14.0), QPointF(16.0, 8.0), QPointF(16.012, 8.016), QPointF(8.012, 14.016) } })
    {
        Polygon slanted = points;
        for (size_t i = 0; i < slanted.size(); ++i)
        {
            std::rotate(slanted.begin(), slanted.begin() + 1, slanted.end());
            const double area = getArea({ slanted });
            QVERIFY2(std::abs(area - 1.0) < 3e-3, qPrintable(QString::number(area)));
        }
    }

    // A line without an area has the width of 0.25 pixel. It goes from the middle of a square out of it, in all directions: the common part is counted once. (Its own middle
    // is out of the square, else it would be a hole in it.)
    const QPointF center(12.0, 10.0);
    const Polygon thick = Helper::createRectangle(9.0, 7.0, 15.0, 13.0);
    for (int i = 0; i < 16; ++i)
    {
        const double angle = std::numbers::pi * i / 8.0 + 0.05;       // Beside the corners
        const QPointF direction(std::cos(angle), std::sin(angle));
        const Polygon line = { center, center + 9.0 * direction };
        const double inside = 3.0 / std::max(std::abs(direction.x()), std::abs(direction.y()));
        QVERIFY2(std::abs(getArea({ thick, line }) - 36.0 - 0.25 * (9.0 - inside)) < 2e-3, qPrintable(QString("%1: %2").arg(i).arg(getArea({ thick, line }))));
    }
}

void RasterCoverageTest::smallDashes()
{
    // Dashes shorter than 1 in the user space are dashes too, and dashes only of zeros are no dashes
    const PDFRasterGeometry line = Helper::createLine({ QPointF(0.1, 0.5), QPointF(2.1, 0.5) });
    const QTransform matrix = QTransform::fromScale(10.0, 10.0);
    const PDFRasterShape dashed = PDFRasterShape::createStroke(line, createPen(0.2, Qt::FlatCap, { 0.5, 0.25 }), matrix, PAGE);
    QVERIFY(Helper::getError(Helper::render(dashed, PAGE), getRectangleCoverage({ { 1.0, 4.0, 6.0, 6.0 }, { 8.5, 4.0, 13.5, 6.0 }, { 16.0, 4.0, 21.0, 6.0 } })) < 1e-5);
    const PDFRasterShape solid = PDFRasterShape::createStroke(line, createPen(0.2, Qt::FlatCap, { 0.0, 0.0 }), matrix, PAGE);
    QVERIFY(Helper::getError(Helper::render(solid, PAGE), getRectangleCoverage({ { 1.0, 4.0, 21.0, 6.0 } })) < 1e-5);
}

void RasterCoverageTest::penInTurnedSpace()
{
    // A point with round caps is an ellipse. The number of its sides is from the largest size of the pen in the device, in every space.
    const PDFRasterGeometry point = Helper::createLine({ QPointF(0.0, 0.0), QPointF(0.0, 0.0) });
    const std::vector<QTransform> spaces = { QTransform(), QTransform(0.0, 1.0, -1.0, 0.0, 0.0, 0.0), QTransform(0.0, 1.0, 1.0, 0.0, 0.0, 0.0), QTransform(-1.0, 0.0, 0.0, 1.0, 0.0, 0.0),
                                             QTransform(-1.0, 0.0, 0.0, -1.0, 0.0, 0.0), QTransform(0.8, 0.6, -0.6, 0.8, 0.0, 0.0), QTransform(0.8, 0.6, 0.6, -0.8, 0.0, 0.0), QTransform(1.0, 0.0, 0.0, 0.1, 0.0, 0.0),
                                             QTransform(0.0, 0.1, 1.0, 0.0, 0.0, 0.0), QTransform(0.6, 0.6, 0.5, 0.6, 0.0, 0.0) };
    for (const QTransform& space : spaces)
    {
        constexpr double RADIUS = 9.0;
        const QTransform matrix = space * QTransform::fromTranslate(12.0, 10.0);
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(point, createPen(2.0 * RADIUS, Qt::RoundCap), matrix, PAGE), PAGE);

        // The polygon is inside, at most by the tolerance; a point is two circles in the distance of 1/100 of the width
        const double area = std::numbers::pi * RADIUS * RADIUS * std::abs(space.determinant());
        const double error = 2.0 * std::numbers::pi * RADIUS * PDFRasterShape::FLATTENING_TOLERANCE + 0.02 * RADIUS * 2.0 * RADIUS;
        QVERIFY2(std::abs(Helper::getSum(image) - area) < error, qPrintable(QString("%1, expected %2").arg(Helper::getSum(image)).arg(area)));

        // A small pen in an enlarged space, and a large one in a reduced space
        for (const double scale : { 9.0, 0.05 })
        {
            const QTransform scaled = QTransform::fromScale(scale, scale) * matrix;
            const RasterCoverageImage scaledImage = Helper::render(PDFRasterShape::createStroke(point, createPen(2.0 * RADIUS / scale, Qt::RoundCap), scaled, PAGE), PAGE);
            QVERIFY2(std::abs(Helper::getSum(scaledImage) - area) < error, qPrintable(QString("%1: %2, expected %3").arg(scale).arg(Helper::getSum(scaledImage)).arg(area)));
        }
    }
}

void RasterCoverageTest::joinOutOfPage()
{
    // The miter of a line and of a curve, which meet out of the page, reaches into it. Its direction is that of the beginning of the curve, so the curve has to be divided also there.
    PDFRasterStroke stroke = createPen(20.0);
    stroke.miterLimit = 12.0;
    const std::array<QPointF, 4> points = { QPointF(-25.0, 10.0), QPointF(-85.0, 22.0), QPointF(-145.0, -60.0), QPointF(-205.0, -200.0) };
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Line, Element::Cubic };
    geometry.points = { QPointF(-205.0, -26.0), points[0], points[1], points[2], points[3] };
    Helper::finish(geometry);
    Polygon lines = getCurvePoints(points, 500);
    lines.insert(lines.begin(), { geometry.points[0], points[0] });
    for (const bool isTurned : { false, true })
    {
        const QTransform matrix = isTurned ? QTransform(-1.0, 0.0, 0.0, -1.0, 24.0, 20.0) : QTransform();
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, stroke, matrix, PAGE), PAGE);
        const RasterCoverageImage reference = Helper::render(PDFRasterShape::createStroke(Helper::createLine(lines), stroke, matrix, PAGE), PAGE);
        QVERIFY(Helper::getSum(reference) > 5.0);
        // The first line of the curve is a chord, its direction moves the point of the miter a little
        QVERIFY2(std::abs(Helper::getSum(image) - Helper::getSum(reference)) < 0.08 * Helper::getSum(reference), qPrintable(QString("%1, expected %2").arg(Helper::getSum(image)).arg(Helper::getSum(reference))));
    }
}

void RasterCoverageTest::dashedCurveOutOfPage()
{
    // The part of a dashed curve out of the page has its length too: it moves the dashes in the page
    const std::array<QPointF, 4> points = { QPointF(-300.0, 10.0), QPointF(-200.0, 400.0), QPointF(-100.0, -40.0), QPointF(60.0, 10.0) };
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Cubic };
    geometry.points.assign(points.cbegin(), points.cend());
    Helper::finish(geometry);
    Polygon lines = getCurvePoints(points, 5000);
    lines.insert(lines.begin(), points[0]);
    const PDFRasterStroke stroke = createPen(3.0, Qt::FlatCap, { 5.0, 4.0 });
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE);
    const RasterCoverageImage reference = Helper::render(PDFRasterShape::createStroke(Helper::createLine(lines), stroke, QTransform(), PAGE), PAGE);
    QVERIFY(Helper::getSum(reference) > 10.0);
    const double error = Helper::getError(image, std::vector<double>(reference.values.cbegin(), reference.values.cend()));
    QVERIFY2(error < 0.1, qPrintable(QString::number(error)));
}

void RasterCoverageTest::missingPoints()
{
    // The elements behind the first one without its points are left out. The vector had more points, so a wrong count would find them.
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Line, Element::Line, Element::Close, Element::Cubic, Element::Line, Element::Line };
    geometry.points = { QPointF(1.0, 1.0), QPointF(9.0, 1.0), QPointF(9.0, 9.0), QPointF(20.0, 2.0), QPointF(20.0, 18.0), QPointF(12.0, 18.0), QPointF(12.0, 15.0), QPointF(2.0, 15.0) };
    geometry.points.resize(4);
    QVERIFY(std::abs(Helper::getSum(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE)) - 32.0) < 1e-3);
}

void RasterCoverageTest::boundsOfSharedOutline()
{
    // The outline of a glyph is created at the origin, here it is whole over it and on its left side
    const Polygon triangle = { QPointF(-7.0, -8.5), QPointF(-1.5, -5.0), QPointF(-6.0, -3.0) };
    PDFRasterOutlineCache cache;
    const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ triangle }), QTransform::fromTranslate(12.0, 14.0), PAGE, false, &cache);
    QCOMPARE(shape.getBounds(), QRect(QPoint(5, 5), QPoint(10, 10)));
}

void RasterCoverageTest::sharedCurvesOverOrigin()
{
    // A glyph is flattened at the origin, where it is out of the pixels of the page: its curves are divided all the same
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Cubic, Element::Cubic, Element::Close };
    geometry.points = { QPointF(-17.0, -9.0), QPointF(-17.0, -20.0), QPointF(-1.0, -20.0), QPointF(-1.0, -9.0), QPointF(-1.0, 1.5), QPointF(-17.0, -1.0), QPointF(-17.0, -9.0) };
    Helper::finish(geometry);
    const QPointF offset(20.0, 18.0);
    Polygon polygon;
    for (const size_t first : { size_t(0), size_t(3) })
    {
        const Polygon points = getCurvePoints({ geometry.points[first], geometry.points[first + 1], geometry.points[first + 2], geometry.points[first + 3] }, 1000);
        polygon.insert(polygon.end(), points.cbegin(), points.cend());
    }
    std::for_each(polygon.begin(), polygon.end(), [&offset](QPointF& point) { point += offset; });
    const RasterCoverageImage reference = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), PAGE, false), PAGE);
    PDFRasterOutlineCache cache;
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createFill(geometry, QTransform::fromTranslate(offset.x(), offset.y()), PAGE, false, &cache), PAGE);
    QVERIFY(Helper::getSum(reference) > 150.0);
    QVERIFY(Helper::getError(image, std::vector<double>(reference.values.cbegin(), reference.values.cend())) < 2.0 * std::numbers::sqrt2 * PDFRasterShape::FLATTENING_TOLERANCE);
}

void RasterCoverageTest::longEdgeOfIndex()
{
    // One side is a long edge, which begins as the first one, the other side has 600 short ones: only the rows under the first ones are drawn. The long edge is on the left side and
    // on the right one, it is the first edge in one of them.
    const QRect area(0, 12, PAGE.width(), 6);
    for (const bool isMirrored : { false, true })
    {
        Polygon polygon = { QPointF(3.0, 19.0), QPointF(3.0, 0.5) };
        for (int i = 0; i <= 600; ++i)
        {
            polygon.emplace_back(i % 2 == 0 ? 19.0 : 20.0, 1.0 + 18.0 * i / 600.0);
        }
        if (isMirrored)
        {
            std::for_each(polygon.begin(), polygon.end(), [](QPointF& point) { point.setX(24.0 - point.x()); });
        }
        const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry({ polygon }), QTransform(), PAGE, false);
        QVERIFY(shape.isNormalized() && shape.getEdgeCount() >= 512);
        const RasterCoverageImage image = Helper::render(shape, area);
        for (int y = area.top(); y <= area.bottom(); ++y)
        {
            QCOMPARE(image.get(isMirrored ? 22 : 1, y), 0.0f);
            QCOMPARE(image.get(isMirrored ? 1 : 22, y), 0.0f);
            QCOMPARE(image.get(10, y), 1.0f);
        }
    }
}

void RasterCoverageTest::openSubpathsBesideClosed()
{
    // Only the operator h closes a subpath (8.5.2.1), whatever is before it or behind it. The pixel at the corner belongs only to the join.
    const auto addSquare = [](PDFRasterGeometry* geometry, const QPointF& corner, bool isClosed)
    {
        for (const QPointF& offset : { QPointF(0.0, 0.0), QPointF(6.0, 0.0), QPointF(6.0, 6.0), QPointF(0.0, 6.0), QPointF(0.0, 0.0) })
        {
            geometry->elements.push_back(offset.isNull() && (geometry->elements.empty() || geometry->points.size() % 5 == 0) ? Element::Move : Element::Line);
            geometry->points.push_back(corner + offset);
        }
        if (isClosed)
        {
            geometry->elements.push_back(Element::Close);
        }
    };
    for (const auto& [isFirstClosed, isSecondClosed] : { std::pair(false, true), std::pair(true, false), std::pair(false, false), std::pair(true, true) })
    {
        PDFRasterGeometry geometry;
        addSquare(&geometry, QPointF(3.0, 5.0), isFirstClosed);
        addSquare(&geometry, QPointF(14.0, 5.0), isSecondClosed);
        Helper::finish(geometry);
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, createPen(2.0), QTransform(), PAGE), PAGE);
        QCOMPARE(image.get(2, 4), isFirstClosed ? 1.0f : 0.0f);
        QCOMPARE(image.get(13, 4), isSecondClosed ? 1.0f : 0.0f);
        QCOMPARE(image.get(5, 4), 1.0f);
        QCOMPARE(image.get(16, 4), 1.0f);
    }

    // A point before another subpath has its round cap
    PDFRasterGeometry point;
    point.elements = { Element::Move, Element::Line, Element::Move, Element::Line };
    point.points = { QPointF(5.0, 5.0), QPointF(5.0, 5.0), QPointF(12.0, 15.0), QPointF(20.0, 15.0) };
    Helper::finish(point);
    QCOMPARE(Helper::render(PDFRasterShape::createStroke(point, createPen(4.0, Qt::RoundCap), QTransform(), PAGE), PAGE).get(5, 5), 1.0f);
}

void RasterCoverageTest::turnOfCurve()
{
    // Curves that turn back in a place much smaller than the pen: the outer side is an arc, as with lines and round joins
    // The caps are round too: the flat ones of the lines have the directions of the first and of the last line, not those of the curve at its ends.
    PDFRasterStroke stroke = createPen(14.0, Qt::RoundCap);
    stroke.join = Qt::RoundJoin;
    for (const std::array<QPointF, 4>& points : { std::array<QPointF, 4>{ QPointF(8.0, 8.0), QPointF(9.0, 8.0), QPointF(9.0, 8.6), QPointF(8.0, 8.6) },
                                                  std::array<QPointF, 4>{ QPointF(4.0, 10.0), QPointF(12.0, 10.0), QPointF(12.0, 10.1), QPointF(4.0, 10.1) },
                                                  std::array<QPointF, 4>{ QPointF(12.0, 6.0), QPointF(16.0, 12.0), QPointF(9.0, 12.0), QPointF(13.0, 6.0) },
                                                  std::array<QPointF, 4>{ QPointF(10.0, 9.0), QPointF(10.0, 9.0), QPointF(12.0, 9.0), QPointF(12.0, 11.0) } })
    {
        PDFRasterGeometry geometry;
        geometry.elements = { Element::Move, Element::Cubic };
        geometry.points.assign(points.cbegin(), points.cend());
        Helper::finish(geometry);
        Polygon lines = getCurvePoints(points, 800);
        lines.insert(lines.begin(), points[0]);
        const RasterCoverageImage reference = Helper::render(PDFRasterShape::createStroke(Helper::createLine(lines), stroke, QTransform(), PAGE), PAGE);
        const double error = Helper::getError(Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE), std::vector<double>(reference.values.cbegin(), reference.values.cend()));
        QVERIFY2(error < 4.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1 %2: %3").arg(points[0].x()).arg(points[1].x()).arg(error)));
    }
}

void RasterCoverageTest::shortEdgeAtSideOfPage()
{
    // A shape much larger than the page is cut by it. A short edge through the side of the page is cut at the side too, not at its end.
    const Polygon polygon = { QPointF(-1.0, 5.0), QPointF(1.0, 9.0), QPointF(5000.0, 13.0), QPointF(5000.0, 2.0) };
    for (int i = 0; i < 4; ++i)
    {
        Polygon turned = polygon;
        for (QPointF& point : turned)
        {
            point = i == 0 ? point : i == 1 ? QPointF(24.0 - point.x(), point.y()) : i == 2 ? point.transposed() : QPointF(point.y(), 20.0 - point.x());
        }
        const RasterCoverageImage image = Helper::render(PDFRasterShape::createFill(Helper::createGeometry({ turned }), QTransform(), PAGE, false), PAGE);
        QVERIFY(Helper::getError(image, Helper::getExactCoverage({ turned }, Qt::WindingFill, PAGE)) < Helper::ROUNDING);
    }
}

void RasterCoverageTest::quietRowsOfCrowdedCell()
{
    // The rows under a scribble with too many edges: only a few lines cross them, in another order than they were added
    std::mt19937 generator(23);
    std::uniform_real_distribution<double> positionX(1.0, 90.0);
    std::uniform_real_distribution<double> positionY(1.0, 30.0);
    std::vector<Polygon> polygons(1);
    for (int i = 0; i < 2500; ++i)
    {
        polygons[0].emplace_back(positionX(generator), positionY(generator));
    }
    const std::vector<Polygon> triangles = { { QPointF(90.0, 38.0), QPointF(60.0, 61.0), QPointF(110.0, 58.0) }, { QPointF(40.0, 36.0), QPointF(70.0, 57.0), QPointF(5.0, 62.0) } };
    polygons.insert(polygons.end(), triangles.cbegin(), triangles.cend());
    const QRect page(0, 0, 128, 64);
    const PDFRasterShape shape = PDFRasterShape::createFill(Helper::createGeometry(polygons), QTransform(), page, false);
    QVERIFY(!shape.isNormalized());
    const RasterCoverageImage image = Helper::render(shape, page);
    const std::vector<double> expected = Helper::getExactCoverage(triangles, Qt::WindingFill, page);
    for (int y = 34; y < page.height(); ++y)
    {
        for (int x = 0; x < page.width(); ++x)
        {
            // At least 128 lines of a row, a side goes through the pixel by its whole width at most
            QVERIFY2(std::abs(image.get(x, y) - expected[size_t(y * page.width() + x)]) < 1.0 / 128.0, qPrintable(QString("%1 %2: %3").arg(x).arg(y).arg(image.get(x, y))));
        }
    }
}

void RasterCoverageTest::flatCurves()
{
    // Nearly straight lines, whose height is a square or a cube of the position. The ends differ in the direction so little that only the distance from the curve
    // decides about the number of the lines; by one line less, or by the smaller one of both differences of the control points, it would be over the tolerance.
    for (const double height : { 0.0155, 0.035, 0.13, 1.0, 4.0 })
    {
        // y = 4 h t (1 - t), y = h t^3, y = h (1 - t)^3
        for (const std::array<double, 4>& heights : { std::array<double, 4>{ 0.0, 4.0 * height / 3.0, 4.0 * height / 3.0, 0.0 }, std::array<double, 4>{ 0.0, 0.0, 0.0, height }, std::array<double, 4>{ height, 0.0, 0.0, 0.0 } })
        {
            std::array<QPointF, 4> points;
            for (size_t i = 0; i < points.size(); ++i)
            {
                points[i] = QPointF(2.0 + 20.0 * double(i) / 3.0, 9.25 + heights[i]);
            }
            PDFRasterGeometry geometry;
            geometry.elements = { Element::Move, Element::Cubic };
            geometry.points.assign(points.cbegin(), points.cend());
            Helper::finish(geometry);
            Polygon lines = getCurvePoints(points, 1000);
            lines.insert(lines.begin(), points[0]);
            const RasterCoverageImage reference = Helper::render(PDFRasterShape::createStroke(Helper::createLine(lines), createPen(1.0), QTransform(), PAGE), PAGE);
            const double error = Helper::getError(Helper::render(PDFRasterShape::createStroke(geometry, createPen(1.0), QTransform(), PAGE), PAGE), std::vector<double>(reference.values.cbegin(), reference.values.cend()));
            QVERIFY2(error < 1.5 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString("%1 %2: %3").arg(height).arg(heights[0]).arg(error)));
        }
    }
}

void RasterCoverageTest::lineOfMoreCurves()
{
    // Each curve begins where the previous one, or the line, ended
    const std::vector<QPointF> points = { QPointF(2.0, 10.0), QPointF(4.0, 2.0), QPointF(8.0, 2.0), QPointF(10.0, 10.0), QPointF(12.0, 18.0), QPointF(16.0, 18.0), QPointF(18.0, 10.0), QPointF(18.0, 7.0), QPointF(18.0, 3.0), QPointF(21.0, 2.0), QPointF(22.0, 5.0) };
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Cubic, Element::Cubic, Element::Line, Element::Cubic };
    geometry.points = points;
    Helper::finish(geometry);
    Polygon lines = { points[0] };
    for (const size_t first : { size_t(0), size_t(3), size_t(7) })
    {
        const Polygon curve = getCurvePoints({ points[first], points[first + 1], points[first + 2], points[first + 3] }, 1000);
        lines.push_back(points[first]);
        lines.insert(lines.end(), curve.cbegin(), curve.cend());
    }
    const PDFRasterStroke stroke = createPen(2.0, Qt::RoundCap);
    const RasterCoverageImage reference = Helper::render(PDFRasterShape::createStroke(Helper::createLine(lines), stroke, QTransform(), PAGE), PAGE);
    const double error = Helper::getError(Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE), std::vector<double>(reference.values.cbegin(), reference.values.cend()));
    QVERIFY2(error < 4.0 * PDFRasterShape::FLATTENING_TOLERANCE, qPrintable(QString::number(error)));
}

void RasterCoverageTest::tinyTurnOfWideLine()
{
    // The pen moves along a curve of 1/50 of a pixel, but it turns by 240 degrees: the outer side is an arc also with the bevel joins, which are only for the corners
    PDFRasterStroke stroke = createPen(14.0, Qt::FlatCap);
    stroke.join = Qt::BevelJoin;
    const QPointF center(12.0, 10.0);
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Cubic };
    geometry.points = { center, center + QPointF(0.02, 0.0), center + QPointF(0.01, 0.01 * std::numbers::sqrt3), center };
    Helper::finish(geometry);
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE);

    // The outer side of the turn is a sector of 240 degrees. (A sharp corner has nothing on its inner side.)
    const double area = Helper::getSum(image);
    QVERIFY2(area > 49.0 * std::numbers::pi * 240.0 / 360.0 - 1.0, qPrintable(QString::number(area)));
}

void RasterCoverageTest::nearlyRectanglesOfElements()
{
    // Four points of a rectangle with something more, or less, than its sides
    const QPointF a(4.0, 4.0);
    const QPointF b(14.0, 4.0);
    const QPointF c(14.0, 13.0);
    const QPointF d(4.0, 13.0);
    const QPointF e(2.0, 16.0);
    const QPointF f(1.0, 3.0);
    struct Case
    {
        std::vector<Element> elements;
        std::vector<QPointF> points;
        std::vector<Polygon> polygons;
    };
    constexpr Element MOVE = Element::Move;
    constexpr Element LINE = Element::Line;
    constexpr Element CLOSE = Element::Close;
    const std::vector<Case> cases = {
        { { MOVE, LINE, LINE, LINE, LINE }, { a, b, c, d, e }, { { a, b, c, d, e } } },
        { { MOVE, LINE, LINE, LINE, LINE, CLOSE }, { a, b, c, d, e }, { { a, b, c, d, e } } },
        { { MOVE, LINE, LINE, LINE, LINE }, { a, b, c, d, b }, { { a, b, c, d, b } } },
        { { MOVE, LINE, LINE, LINE, LINE, LINE, LINE }, { a, b, c, d, a, e, f }, { { a, b, c, d, a, e, f } } },
        { { MOVE, MOVE, LINE, LINE }, { a, b, c, d }, { { b, c, d } } },
        { { MOVE, LINE, LINE, CLOSE, MOVE, LINE, LINE }, { a, b, c, d, a, e }, { { a, b, c }, { d, a, e } } } };
    for (size_t i = 0; i < cases.size(); ++i)
    {
        PDFRasterGeometry geometry;
        geometry.elements = cases[i].elements;
        geometry.points = cases[i].points;
        Helper::finish(geometry);
        const double error = Helper::getError(Helper::render(PDFRasterShape::createFill(geometry, QTransform(), PAGE, false), PAGE), Helper::getExactCoverage(cases[i].polygons, Qt::WindingFill, PAGE));
        QVERIFY2(error < Helper::ROUNDING, qPrintable(QString("%1: %2").arg(i).arg(error)));
    }
}

void RasterCoverageTest::beginningWithoutLine()
{
    // The operator m alone draws nothing, also after a line and also with round caps (8.5.3.2)
    PDFRasterGeometry geometry;
    geometry.elements = { Element::Move, Element::Line, Element::Move, Element::Move, Element::Line, Element::Move };
    geometry.points = { QPointF(3.0, 5.0), QPointF(9.0, 5.0), QPointF(6.0, 15.0), QPointF(12.0, 13.0), QPointF(18.0, 13.0), QPointF(20.0, 4.0) };
    Helper::finish(geometry);
    const PDFRasterGeometry lines = Helper::createGeometry({ { geometry.points[0], geometry.points[1] }, { geometry.points[3], geometry.points[4] } }, Qt::WindingFill, false);
    const PDFRasterStroke stroke = createPen(3.0, Qt::RoundCap);
    const RasterCoverageImage image = Helper::render(PDFRasterShape::createStroke(geometry, stroke, QTransform(), PAGE), PAGE);
    QVERIFY(image.values == Helper::render(PDFRasterShape::createStroke(lines, stroke, QTransform(), PAGE), PAGE).values);
    QCOMPARE(image.get(20, 4), 0.0f);
    QCOMPARE(image.get(6, 15), 0.0f);
}

QTEST_GUILESS_MAIN(RasterCoverageTest)

#include "tst_rastercoveragetest.moc"
