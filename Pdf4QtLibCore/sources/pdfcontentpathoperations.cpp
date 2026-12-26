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

// Edit Content, stage E3: the boolean operations of paths. The contract is the head of pdfcontentpathoperations.h.
//
// What the boolean operations of QPainterPath do (read in qtbase/src/gui/painting/qpainterpath.cpp and
// qpathclipper.cpp of Qt 6.11.2, and proved by the rows of tst_contentpathoperationstest.cpp):
//  - the inside of an operand is decided by its own fill rule (QPathClipper keeps a mask per operand: the winding
//    number for Qt::WindingFill, its lowest bit for Qt::OddEvenFill);
//  - an open subpath is closed implicitly (QPathSegments::addPath adds the closing segment);
//  - a curve is flattened into at most 64 line segments in the general case; the simple cases (bounds, which do not
//    meet, two rectangles, an empty operand) return an operand as it is, curves and its own fill rule included, or a
//    path made of the operands (the union of operands with bounds, which do not meet: the operands one after the
//    other, the one of the nonzero rule simplified first, when the rules differ);
//  - the general case returns a path of the even-odd rule (the default of QPainterPath).
// So the rule of the result is read from the result of every step, never assumed.
//
// Subpaths without an area (every point, control points included, on one line: a line, a point) are left out of the
// operands and of the result: they are no part of a region by any fill rule, and Qt passes them through its simple
// cases (a line, whose bounds do not meet the other operand, would come back as a subpath of the union - stroked by a
// key object, which is only stroked). An operand, which has no subpath with an area, is refused (hasArea).
//
// The work of Qt is bounded before a painter path exists: the lines Qt divides the operands into, their crossings
// (a sweep of our own with a bounded number of comparisons) and an estimate of the work of the fold (the head of the
// header says where the numbers come from).

#include "pdfcontentpathoperations.h"

#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// The steps of PDFContentPathOperations::compute; every QPainterPath lives inside of one call of compute
class PDFContentPathOperationsHelper
{
public:
    PDFContentPathOperationsHelper() = delete;

    using Segment = PDFContentPath::Segment;
    using SegmentType = PDFContentPath::SegmentType;

    /// The number of the points of a segment of the type
    static int getPointCount(SegmentType type)
    {
        switch (type)
        {
            case SegmentType::MoveTo:
            case SegmentType::LineTo:
                return 1;

            case SegmentType::CurveTo:
                return 3;

            case SegmentType::Close:
                return 0;
        }
        return 0;
    }

    /// The point is finite and within +- PDFContentPathOperations::MAXIMUM_COORDINATE
    static bool isPointInBounds(const QPointF& point)
    {
        return std::isfinite(point.x()) && std::isfinite(point.y()) &&
               std::abs(point.x()) <= PDFContentPathOperations::MAXIMUM_COORDINATE &&
               std::abs(point.y()) <= PDFContentPathOperations::MAXIMUM_COORDINATE;
    }

    /// Every point of a subpath (control points included) lies on one line: the subpath encloses no area
    static bool isWithoutArea(const std::vector<Segment>& subpath)
    {
        std::vector<QPointF> points;
        for (const Segment& segment : subpath)
        {
            for (int i = 0; i < getPointCount(segment.type); ++i)
            {
                points.push_back(segment.points[i]);
            }
        }

        if (points.size() < 3)
        {
            return true;
        }

        // The line through the first point and the point farthest from it; a point off that line by more than a
        // relative tolerance gives an area
        const QPointF origin = points.front();
        QPointF direction;
        qreal length = 0.0;
        for (const QPointF& point : points)
        {
            const QPointF difference = point - origin;
            const qreal distance = std::hypot(difference.x(), difference.y());
            if (distance > length)
            {
                length = distance;
                direction = difference;
            }
        }

        if (length <= 0.0)
        {
            return true;
        }

        const qreal tolerance = length * 1e-12;
        for (const QPointF& point : points)
        {
            const QPointF difference = point - origin;
            const qreal distance = std::abs(direction.x() * difference.y() - direction.y() * difference.x()) / length;
            if (distance > tolerance)
            {
                return false;
            }
        }
        return true;
    }

    /// The subpaths of a path in their order. A segment before the first MoveTo continues from the point (0, 0), as
    /// QPainterPath does; a segment after a Close begins a new subpath at the start of the closed one (ISO 32000-2,
    /// 8.5.2.1: h makes the start point of the subpath the current point).
    static std::vector<std::vector<Segment>> getSubpaths(const PDFContentPath& path)
    {
        std::vector<std::vector<Segment>> result;
        std::vector<Segment> current;
        QPointF start;

        for (const Segment& segment : path.getSegments())
        {
            if (segment.type == SegmentType::MoveTo)
            {
                if (!current.empty())
                {
                    result.push_back(std::move(current));
                    current.clear();
                }
                start = segment.points[0];
                current.push_back(segment);
                continue;
            }

            if (current.empty())
            {
                // A segment without its MoveTo: the subpath begins at the start of the previous one
                Segment moveTo;
                moveTo.type = SegmentType::MoveTo;
                moveTo.points[0] = start;
                current.push_back(moveTo);
            }

            current.push_back(segment);
            if (segment.type == SegmentType::Close)
            {
                result.push_back(std::move(current));
                current.clear();
            }
        }

        if (!current.empty())
        {
            result.push_back(std::move(current));
        }
        return result;
    }

    /// The operand as a painter path of its rule; its subpaths without an area are left out
    static QPainterPath toPainterPath(const PDFContentPathRegion& region)
    {
        QPainterPath path;
        path.setFillRule(region.isEvenOdd ? Qt::OddEvenFill : Qt::WindingFill);

        for (const std::vector<Segment>& subpath : getSubpaths(region.path))
        {
            if (isWithoutArea(subpath))
            {
                continue;
            }

            for (const Segment& segment : subpath)
            {
                switch (segment.type)
                {
                    case SegmentType::MoveTo:
                        path.moveTo(segment.points[0]);
                        break;

                    case SegmentType::LineTo:
                        path.lineTo(segment.points[0]);
                        break;

                    case SegmentType::CurveTo:
                        path.cubicTo(segment.points[0], segment.points[1], segment.points[2]);
                        break;

                    case SegmentType::Close:
                        path.closeSubpath();
                        break;
                }
            }

            // Filling closes an open subpath (ISO 32000-2, 8.5.3.1); the clipper of Qt does too, a closed subpath
            // makes it plain
            path.closeSubpath();
        }

        return path;
    }

    /// The number of the segments of a painter path (a curve is one segment)
    static size_t getSegmentCount(const QPainterPath& path)
    {
        size_t count = 0;
        for (int i = 0; i < path.elementCount(); ++i)
        {
            if (path.elementAt(i).type != QPainterPath::CurveToDataElement)
            {
                ++count;
            }
        }
        return count;
    }

    /// Appends a subpath of the result: its last line back to its start is left out (the Close draws it), then the
    /// Close. A subpath without an area is left out.
    static void appendSubpath(std::vector<Segment> subpath, PDFContentPath* path)
    {
        if (subpath.size() < 2 || isWithoutArea(subpath))
        {
            return;
        }

        const QPointF start = subpath.front().points[0];
        if (subpath.back().type == SegmentType::LineTo && subpath.back().points[0] == start && subpath.size() > 2)
        {
            subpath.pop_back();
        }

        for (const Segment& segment : subpath)
        {
            switch (segment.type)
            {
                case SegmentType::MoveTo:
                    path->moveTo(segment.points[0]);
                    break;

                case SegmentType::LineTo:
                    path->lineTo(segment.points[0]);
                    break;

                case SegmentType::CurveTo:
                    path->curveTo(segment.points[0], segment.points[1], segment.points[2]);
                    break;

                case SegmentType::Close:
                    break;
            }
        }
        path->close();
    }

    /// The result as a plain path: MoveTo, LineTo, CurveTo and a Close at the end of every subpath
    /// \returns false, when a point is not finite
    static bool fromPainterPath(const QPainterPath& painterPath, PDFContentPath* path)
    {
        std::vector<Segment> subpath;
        const int count = painterPath.elementCount();
        for (int i = 0; i < count; ++i)
        {
            const QPainterPath::Element& element = painterPath.elementAt(i);
            Segment segment;
            segment.points[0] = QPointF(element.x, element.y);

            switch (element.type)
            {
                case QPainterPath::MoveToElement:
                    appendSubpath(std::move(subpath), path);
                    subpath.clear();
                    segment.type = SegmentType::MoveTo;
                    break;

                case QPainterPath::LineToElement:
                    segment.type = SegmentType::LineTo;
                    break;

                case QPainterPath::CurveToElement:
                {
                    // A curve is three elements: the first control point, then two data elements
                    if (i + 2 >= count)
                    {
                        return false;
                    }
                    const QPainterPath::Element& second = painterPath.elementAt(i + 1);
                    const QPainterPath::Element& end = painterPath.elementAt(i + 2);
                    segment.type = SegmentType::CurveTo;
                    segment.points[1] = QPointF(second.x, second.y);
                    segment.points[2] = QPointF(end.x, end.y);
                    i += 2;
                    break;
                }

                case QPainterPath::CurveToDataElement:
                    // Never alone: a data element is read with its curve
                    return false;
            }

            for (int j = 0; j < getPointCount(segment.type); ++j)
            {
                if (!std::isfinite(segment.points[j].x()) || !std::isfinite(segment.points[j].y()))
                {
                    return false;
                }
            }

            if (subpath.empty() && segment.type != SegmentType::MoveTo)
            {
                // Qt begins every subpath by a MoveTo; a path, which does not, starts at (0, 0)
                Segment moveTo;
                moveTo.type = SegmentType::MoveTo;
                subpath.push_back(moveTo);
            }
            subpath.push_back(segment);
        }

        appendSubpath(std::move(subpath), path);
        return true;
    }

    /// A line of an operand as the clipper of Qt makes it (QPathSegments::addPath)
    struct Line
    {
        QPointF p1;
        QPointF p2;
        size_t operand = 0;     ///< The index of its operand
    };

    /// The result of the count of the crossings
    enum class CrossingCount
    {
        Within,             ///< At most the maximum of the crossings, found within the maximum of the tests
        TooManyCrossings,   ///< More crossings than the maximum
        TooManyTests        ///< The tests ran out before the count was complete
    };

    /// The number of the lines, into which QPathSegments::addPath of Qt 6.11.2 divides a curve: the threshold
    /// min(64, max(width, height) of the bounds of its four points x 2 x 3.14 / 6), at least 3, gives threshold - 1
    /// lines; a curve, whose control points coincide with its ends (isLine of qpathclipper.cpp), is one line. Qt
    /// compares the points with a tolerance, this exactly: a curve, which Qt takes as a line, may count more lines here,
    /// never fewer.
    static int getCurveLineCount(QPointF p0, QPointF p1, QPointF p2, QPointF p3)
    {
        if ((p0 == p1 && p2 == p3) || (p0 == p1 && p1 == p2) || (p1 == p2 && p2 == p3))
        {
            return 1;
        }

        const qreal width = std::max({ p0.x(), p1.x(), p2.x(), p3.x() }) - std::min({ p0.x(), p1.x(), p2.x(), p3.x() });
        const qreal height = std::max({ p0.y(), p1.y(), p2.y(), p3.y() }) - std::min({ p0.y(), p1.y(), p2.y(), p3.y() });
        const int threshold = std::max(3, int(std::min(64.0, std::max(width, height) * (2.0 * 3.14 / 6.0))));
        return threshold - 1;
    }

    /// The point of the cubic Bezier curve at the parameter t
    static QPointF getCurvePoint(QPointF p0, QPointF p1, QPointF p2, QPointF p3, qreal t)
    {
        const qreal u = 1.0 - t;
        return u * u * u * p0 + 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t * p3;
    }

    /// Appends the lines of the operand as the clipper of Qt sees it (toPainterPath: the subpaths without an area left
    /// out, every subpath closed by a line back to its start, a curve divided as getCurveLineCount says). Stops, when
    /// there are more than \p limit lines, so the vector never holds more than \p limit + 64 lines.
    /// \param operand The index of the operand, written into its lines
    /// \param subpaths Increased by the number of its subpaths with an area
    /// \returns false, when the lines are more than \p limit
    static bool appendLines(const PDFContentPathRegion& region, size_t operand, size_t limit, std::vector<Line>* lines, size_t* subpaths)
    {
        for (const std::vector<Segment>& subpath : getSubpaths(region.path))
        {
            if (isWithoutArea(subpath))
            {
                continue;
            }

            ++*subpaths;
            const QPointF start = subpath.front().points[0];
            QPointF last = start;
            for (const Segment& segment : subpath)
            {
                switch (segment.type)
                {
                    case SegmentType::MoveTo:
                    case SegmentType::Close:
                        break;

                    case SegmentType::LineTo:
                        lines->push_back(Line{ last, segment.points[0], operand });
                        last = segment.points[0];
                        break;

                    case SegmentType::CurveTo:
                    {
                        const int count = getCurveLineCount(last, segment.points[0], segment.points[1], segment.points[2]);
                        QPointF previous = last;
                        for (int i = 1; i <= count; ++i)
                        {
                            const QPointF point = (i == count) ? segment.points[2] : getCurvePoint(last, segment.points[0], segment.points[1], segment.points[2], qreal(i) / qreal(count));
                            lines->push_back(Line{ previous, point, operand });
                            previous = point;
                        }
                        last = segment.points[2];
                        break;
                    }
                }

                if (lines->size() > limit)
                {
                    return false;
                }
            }

            if (last != start)
            {
                lines->push_back(Line{ last, start, operand });
            }

            if (lines->size() > limit)
            {
                return false;
            }
        }
        return true;
    }

    static qreal getCross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }

    /// The two lines meet as SegmentTree::produceIntersectionsLeaf of Qt finds a crossing: they have a common point,
    /// unless they only share an end point (lines of one subpath one after the other). Lines on one line, which
    /// overlap, meet.
    static bool isMeeting(const Line& a, const Line& b)
    {
        if (a.p1 == b.p1 || a.p1 == b.p2 || a.p2 == b.p1 || a.p2 == b.p2)
        {
            return false;
        }

        if (std::max(a.p1.x(), a.p2.x()) < std::min(b.p1.x(), b.p2.x()) || std::max(b.p1.x(), b.p2.x()) < std::min(a.p1.x(), a.p2.x()) ||
            std::max(a.p1.y(), a.p2.y()) < std::min(b.p1.y(), b.p2.y()) || std::max(b.p1.y(), b.p2.y()) < std::min(a.p1.y(), a.p2.y()))
        {
            return false;
        }

        const QPointF directionA = a.p2 - a.p1;
        const QPointF directionB = b.p2 - b.p1;
        const qreal d1 = getCross(directionA, b.p1 - a.p1);
        const qreal d2 = getCross(directionA, b.p2 - a.p1);
        const qreal d3 = getCross(directionB, a.p1 - b.p1);
        const qreal d4 = getCross(directionB, a.p2 - b.p1);
        return ((d1 <= 0.0 && d2 >= 0.0) || (d1 >= 0.0 && d2 <= 0.0)) && ((d3 <= 0.0 && d4 >= 0.0) || (d3 >= 0.0 && d4 <= 0.0));
    }

    /// Counts the pairs of the lines, which meet (isMeeting; the lines of all operands together, the lines of one
    /// operand among themselves too - the clipper of Qt puts both paths of a step into one list and splits every line
    /// at every crossing). A sweep along the axis, in which the lines are shorter together: the lines sorted by their
    /// lower end in that axis, each compared with the lines still open at its start. Every look at an open line is one
    /// test (the comparisons and the removal of a closed line), so the pass is bounded by \p maximumTests whatever the
    /// lines are; it stops at the first crossing over \p maximumCrossings.
    /// \param crossingsByOperand The crossings found (up to the stop), each counted at the higher index of the operands
    ///        of its two lines (so the sum up to k is the number of the crossings of the operands 0 ... k); its size is
    ///        the number of the operands
    /// \param tests The tests made (up to the stop)
    static CrossingCount countCrossings(const std::vector<Line>& lines, size_t maximumCrossings, size_t maximumTests, std::vector<size_t>* crossingsByOperand, size_t* tests)
    {
        size_t crossings = 0;
        *tests = 0;

        // The axis, along which fewer lines overlap on average: the sum of the extents of the lines in it divided by
        // the range all lines span in it
        qreal extentX = 0.0;
        qreal extentY = 0.0;
        QRectF bounds;
        for (const Line& line : lines)
        {
            extentX += std::abs(line.p2.x() - line.p1.x());
            extentY += std::abs(line.p2.y() - line.p1.y());
            bounds = bounds.united(QRectF(line.p1, line.p2).normalized());
        }
        const bool isAlongX = extentX * std::max(bounds.height(), 1.0) <= extentY * std::max(bounds.width(), 1.0);

        const auto getLow = [isAlongX](const Line& line) { return isAlongX ? std::min(line.p1.x(), line.p2.x()) : std::min(line.p1.y(), line.p2.y()); };
        const auto getHigh = [isAlongX](const Line& line) { return isAlongX ? std::max(line.p1.x(), line.p2.x()) : std::max(line.p1.y(), line.p2.y()); };

        std::vector<Line> sorted = lines;
        std::sort(sorted.begin(), sorted.end(), [&getLow](const Line& left, const Line& right) { return getLow(left) < getLow(right); });

        // The open lines and their upper ends, side by side in memory (a test reads them in a row)
        std::vector<Line> open;
        std::vector<qreal> openHigh;
        for (const Line& line : sorted)
        {
            const qreal low = getLow(line);
            size_t k = 0;
            while (k < open.size())
            {
                if (++*tests > maximumTests)
                {
                    return CrossingCount::TooManyTests;
                }

                if (openHigh[k] < low)
                {
                    // Closed before this line begins: it meets no later line either
                    open[k] = open.back();
                    open.pop_back();
                    openHigh[k] = openHigh.back();
                    openHigh.pop_back();
                    continue;
                }

                if (isMeeting(line, open[k]))
                {
                    ++(*crossingsByOperand)[std::max(line.operand, open[k].operand)];
                    if (++crossings > maximumCrossings)
                    {
                        return CrossingCount::TooManyCrossings;
                    }
                }
                ++k;
            }
            open.push_back(line);
            openHigh.push_back(getHigh(line));
        }

        return CrossingCount::Within;
    }

    /// The estimate of the work of the clipper of Qt for the fold over the operands (the head of the header). The step
    /// k = 1 ... n - 1 clips the result of the operands 0 ... k - 1 with the operand k: its edges E are at most the
    /// lines of the operands 0 ... k and two pieces more for each of their crossings, its vertices V at most the lines
    /// and one more for each crossing, the faces F they bound at most one per crossing, one per subpath and the
    /// outside. QPathClipper::doClip (qpathclipper.cpp) runs one scan line per iteration, at most one iteration per
    /// face (each iteration handles both faces of its edge, whose faces were not both handled: the faces stacked along
    /// y, which share no scan line, take one iteration each), and an iteration reads every edge twice (the tallest
    /// edge not handled, then findCrossings) and searches the sorted y coordinates of the vertices from their start
    /// (qFuzzyFind, linear): the step costs F x (2 E + V). Exclude makes three clips per step: five times (measured).
    static PDFReal getWork(PDFContentPathOperations::Operation operation, const std::vector<size_t>& linesByOperand, const std::vector<size_t>& subpathsByOperand, const std::vector<size_t>& crossingsByOperand)
    {
        PDFReal work = 0.0;
        PDFReal lines = 0.0;
        PDFReal subpaths = 0.0;
        PDFReal crossings = 0.0;
        for (size_t k = 0; k < linesByOperand.size(); ++k)
        {
            lines += PDFReal(linesByOperand[k]);
            subpaths += PDFReal(subpathsByOperand[k]);
            crossings += PDFReal(crossingsByOperand[k]);
            if (k > 0)
            {
                const PDFReal edges = lines + 2.0 * crossings;
                const PDFReal vertices = lines + crossings;
                const PDFReal faces = crossings + subpaths + 1.0;
                work += faces * (2.0 * edges + vertices);
            }
        }
        return operation == PDFContentPathOperations::Operation::Exclude ? 5.0 * work : work;
    }

    /// One step of the fold: the result so far and the next operand
    static QPainterPath apply(PDFContentPathOperations::Operation operation, const QPainterPath& result, const QPainterPath& operand)
    {
        switch (operation)
        {
            case PDFContentPathOperations::Operation::Unite:
                return result.united(operand);

            case PDFContentPathOperations::Operation::Subtract:
                return result.subtracted(operand);

            case PDFContentPathOperations::Operation::Intersect:
                return result.intersected(operand);

            case PDFContentPathOperations::Operation::Exclude:
            {
                // The points inside of exactly one of the two: (A - B) united with (B - A)
                const QPainterPath first = result.subtracted(operand);
                const QPainterPath second = operand.subtracted(result);
                return first.united(second);
            }
        }
        return QPainterPath();
    }
};

QByteArray PDFContentPathOperations::getOperationName(Operation operation)
{
    switch (operation)
    {
        case Operation::Unite:
            return QByteArrayLiteral("unite");
        case Operation::Subtract:
            return QByteArrayLiteral("subtract");
        case Operation::Intersect:
            return QByteArrayLiteral("intersect");
        case Operation::Exclude:
            return QByteArrayLiteral("exclude");
    }
    return QByteArray();
}

std::optional<PDFContentPathOperations::Operation> PDFContentPathOperations::getOperation(const QByteArray& name)
{
    for (const Operation operation : { Operation::Unite, Operation::Subtract, Operation::Intersect, Operation::Exclude })
    {
        if (name == getOperationName(operation))
        {
            return operation;
        }
    }
    return std::nullopt;
}

bool PDFContentPathOperations::hasArea(const PDFContentPath& path)
{
    for (const std::vector<PDFContentPath::Segment>& subpath : PDFContentPathOperationsHelper::getSubpaths(path))
    {
        if (!PDFContentPathOperationsHelper::isWithoutArea(subpath))
        {
            return true;
        }
    }
    return false;
}

QString PDFContentPathOperations::getWithoutAreaText()
{
    return tr("A path, which encloses no area (a line or a point), cannot be combined; select paths with an area.");
}

std::optional<PDFContentPathRegion> PDFContentPathOperations::compute(Operation operation, const std::vector<PDFContentPathRegion>& operands, QString* errorText)
{
    using Helper = PDFContentPathOperationsHelper;

    QString text;

    // The bounds are checked before a painter path exists (the head of the header)
    if (operands.size() < 2)
    {
        text = tr("A path operation needs at least two paths.");
    }
    else if (operands.size() > MAXIMUM_OPERANDS)
    {
        text = tr("A path operation combines at most %Ln path(s).", nullptr, int(MAXIMUM_OPERANDS));
    }
    else
    {
        // One pass over the segments of all operands: the count first (a bound of the whole input), then the points
        size_t segmentCount = 0;
        for (const PDFContentPathRegion& operand : operands)
        {
            segmentCount += operand.path.getSegments().size();
        }

        if (segmentCount > MAXIMUM_SEGMENTS)
        {
            text = tr("The paths have more than %Ln segment(s) together.", nullptr, int(MAXIMUM_SEGMENTS));
        }
        else
        {
            for (const PDFContentPathRegion& operand : operands)
            {
                for (const PDFContentPath::Segment& segment : operand.path.getSegments())
                {
                    for (int i = 0; i < Helper::getPointCount(segment.type); ++i)
                    {
                        if (text.isEmpty() && !Helper::isPointInBounds(segment.points[i]))
                        {
                            text = tr("A coordinate of a path is not a finite number within %1.").arg(QString::number(MAXIMUM_COORDINATE, 'g', 3));
                        }
                    }
                }
            }
        }

        // An operand without an area would be an empty region: the command would delete it without a trace, so it is
        // refused (a subpath without an area of an operand, which has one, is left out - the head of this file)
        for (const PDFContentPathRegion& operand : operands)
        {
            if (text.isEmpty() && !hasArea(operand.path))
            {
                text = getWithoutAreaText();
            }
        }
    }

    // The work of the clipper of Qt, bounded before it runs: the lines it divides the operands into and the crossings
    // of those lines (the head of the header)
    if (text.isEmpty())
    {
        std::vector<Helper::Line> lines;
        std::vector<size_t> linesByOperand(operands.size(), 0);
        std::vector<size_t> subpathsByOperand(operands.size(), 0);
        std::vector<size_t> crossingsByOperand(operands.size(), 0);
        bool isWithinLines = true;
        for (size_t i = 0; i < operands.size() && isWithinLines; ++i)
        {
            const size_t before = lines.size();
            isWithinLines = Helper::appendLines(operands[i], i, MAXIMUM_LINES, &lines, &subpathsByOperand[i]);
            linesByOperand[i] = lines.size() - before;
        }

        size_t tests = 0;
        if (!isWithinLines)
        {
            text = tr("The paths have more than %Ln line(s) together (a curve counts as the lines the computation divides it into); simplify the paths or combine fewer of them.", nullptr, int(MAXIMUM_LINES));
        }
        else
        {
            switch (Helper::countCrossings(lines, MAXIMUM_CROSSINGS, MAXIMUM_CROSSING_TESTS, &crossingsByOperand, &tests))
            {
                case Helper::CrossingCount::Within:
                    if (Helper::getWork(operation, linesByOperand, subpathsByOperand, crossingsByOperand) > MAXIMUM_WORK)
                    {
                        text = tr("The paths are too complex to be combined in a moment; simplify the paths or combine fewer of them.");
                    }
                    break;

                case Helper::CrossingCount::TooManyCrossings:
                    text = tr("The paths cross too many times; simplify the paths or combine fewer of them.");
                    break;

                case Helper::CrossingCount::TooManyTests:
                    text = tr("The paths have too many lines side by side to be combined in a moment; simplify the paths or combine fewer of them.");
                    break;
            }
        }
    }

    if (!text.isEmpty())
    {
        if (errorText)
        {
            *errorText = text;
        }
        return std::nullopt;
    }

    // The fold over the operands in their order; every painter path lives inside of this block
    PDFContentPathRegion region;
    bool isComplex = false;
    bool isWritten = true;
    {
        QPainterPath result = Helper::toPainterPath(operands.front());
        for (size_t i = 1; i < operands.size() && !isComplex; ++i)
        {
            result = Helper::apply(operation, result, Helper::toPainterPath(operands[i]));
            isComplex = Helper::getSegmentCount(result) > MAXIMUM_RESULT_SEGMENTS;
        }

        if (!isComplex)
        {
            region.isEvenOdd = result.fillRule() == Qt::OddEvenFill;
            isWritten = Helper::fromPainterPath(result, &region.path);
            isComplex = region.path.getSegments().size() > MAXIMUM_RESULT_SEGMENTS;
        }
    }

    if (isComplex)
    {
        text = tr("The result of the operation has more than %Ln segment(s).", nullptr, int(MAXIMUM_RESULT_SEGMENTS));
    }
    else if (!isWritten)
    {
        text = tr("A coordinate of the result is not a finite number.");
    }
    else if (region.path.isEmpty())
    {
        text = tr("The result of the operation is empty.");
    }

    if (!text.isEmpty())
    {
        if (errorText)
        {
            *errorText = text;
        }
        return std::nullopt;
    }

    return region;
}

}   // namespace pdf
