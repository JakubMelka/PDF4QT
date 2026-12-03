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

// Edit Content (shapes): the geometry of the shapes and the resize of a path. The contract is the head of
// pdfcontentshapes.h.

#include "pdfcontentshapes.h"

#include <QJsonValue>

#include <cmath>
#include <limits>
#include <utility>

namespace pdf
{

/// Private helpers of the shapes (static functions only)
class PDFContentShapesHelper
{
public:
    PDFContentShapesHelper() = delete;

    /// The number of points a segment of the type has
    static size_t getPointCount(PDFContentPath::SegmentType type)
    {
        switch (type)
        {
            case PDFContentPath::SegmentType::MoveTo:
            case PDFContentPath::SegmentType::LineTo:
                return 1;

            case PDFContentPath::SegmentType::CurveTo:
                return 3;

            case PDFContentPath::SegmentType::Close:
                return 0;
        }
        return 0;
    }

    static bool isFinite(const QPointF& point) { return std::isfinite(point.x()) && std::isfinite(point.y()); }

    static bool isFinite(const QRectF& rectangle)
    {
        return std::isfinite(rectangle.x()) && std::isfinite(rectangle.y()) && std::isfinite(rectangle.width()) && std::isfinite(rectangle.height());
    }

    /// The distance of a point from the line through two points (from the first point, when they are equal)
    static PDFReal getDistanceFromChord(const QPointF& point, const QPointF& first, const QPointF& last)
    {
        const QPointF chord = last - first;
        const PDFReal length = std::hypot(chord.x(), chord.y());
        const QPointF offset = point - first;
        if (!(length > 0.0))
        {
            return std::hypot(offset.x(), offset.y());
        }
        return std::abs(chord.x() * offset.y() - chord.y() * offset.x()) / length;
    }

    /// The Ramer-Douglas-Peucker simplification without recursion: an explicit stack of the ranges still to split.
    /// Each range is scanned once and splits into two smaller ones, so the work is at most the square of the count.
    static std::vector<QPointF> simplify(const std::vector<QPointF>& points, PDFReal tolerance)
    {
        if (points.size() < 3)
        {
            return points;
        }

        std::vector<bool> isKept(points.size(), false);
        isKept.front() = true;
        isKept.back() = true;

        std::vector<std::pair<size_t, size_t>> stack;
        stack.emplace_back(0, points.size() - 1);
        while (!stack.empty())
        {
            const auto [first, last] = stack.back();
            stack.pop_back();

            PDFReal maximum = -1.0;
            size_t farthest = first;
            for (size_t i = first + 1; i < last; ++i)
            {
                const PDFReal distance = getDistanceFromChord(points[i], points[first], points[last]);
                if (distance > maximum)
                {
                    maximum = distance;
                    farthest = i;
                }
            }

            if (farthest != first && maximum > tolerance)
            {
                isKept[farthest] = true;
                stack.emplace_back(first, farthest);
                stack.emplace_back(farthest, last);
            }
        }

        std::vector<QPointF> result;
        for (size_t i = 0; i < points.size(); ++i)
        {
            if (isKept[i])
            {
                result.push_back(points[i]);
            }
        }
        return result;
    }

    /// Every point of the path (and the rectangle of "re") is a finite number
    static bool isFinite(const PDFContentPath& path)
    {
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            for (size_t i = 0; i < getPointCount(segment.type); ++i)
            {
                if (!isFinite(segment.points[i]))
                {
                    return false;
                }
            }
        }

        QRectF rectangle;
        if (path.isRectangle(&rectangle))
        {
            return std::isfinite(rectangle.x()) && std::isfinite(rectangle.y()) && std::isfinite(rectangle.width()) && std::isfinite(rectangle.height());
        }
        return true;
    }
};

bool PDFContentShapes::resizePath(PDFContentNode::Data* data, const QTransform& matrix, QString* errorText)
{
    if (!data || data->kind != PDFContentNodeKind::Path)
    {
        if (errorText)
        {
            *errorText = tr("The object is not a path.");
        }
        return false;
    }

    // Contract 1, item 5: every point of every segment mapped by D (PDFContentPath::transformed keeps
    // "re" exactly when D only scales and moves); the paint, the override and the states stay
    PDFContentPath path = data->path.transformed(matrix);
    if (!PDFContentShapesHelper::isFinite(path))
    {
        if (errorText)
        {
            *errorText = tr("A coordinate of the path is not a finite number.");
        }
        return false;
    }

    data->path = std::move(path);
    data->isModified = true;
    if (data->state)
    {
        // The box of the builder: the path under the matrix of the state, without the override
        data->boundingBox = data->path.transformed(data->state->getCurrentTransformationMatrix()).getBoundingBox();
    }
    return true;
}

PDFContentPath PDFContentShapes::createRectangle(const QRectF& rectangle)
{
    if (!PDFContentShapesHelper::isFinite(rectangle))
    {
        return PDFContentPath();
    }

    const QRectF normalized = rectangle.normalized();
    if (!(normalized.width() > 0.0) || !(normalized.height() > 0.0))
    {
        // A rectangle without a width or a height is the line of its diagonal
        return createLine(rectangle.topLeft(), rectangle.bottomRight());
    }

    PDFContentPath path;
    path.addRectangle(normalized);
    return path;
}

PDFContentPath PDFContentShapes::createRoundedRectangle(const QRectF& rectangle, PDFReal radius)
{
    if (!PDFContentShapesHelper::isFinite(rectangle) || !std::isfinite(radius))
    {
        return PDFContentPath();
    }

    const QRectF normalized = rectangle.normalized();
    const PDFReal x = normalized.x();
    const PDFReal y = normalized.y();
    const PDFReal w = normalized.width();
    const PDFReal h = normalized.height();
    const PDFReal r = qBound(0.0, radius, qMin(w, h) * 0.5);
    if (!(r > 0.0) || !(w > 0.0) || !(h > 0.0))
    {
        return createRectangle(rectangle);
    }

    // Counterclockwise from the lower edge (the head of pdfcontentshapes.h); a line of the length 0 between two
    // corners (r = w / 2 or h / 2) is left out
    const PDFReal k = KAPPA * r;
    PDFContentPath path;
    path.moveTo(QPointF(x + r, y));
    if (x + w - r != x + r)
    {
        path.lineTo(QPointF(x + w - r, y));
    }
    path.curveTo(QPointF(x + w - r + k, y), QPointF(x + w, y + r - k), QPointF(x + w, y + r));
    if (y + h - r != y + r)
    {
        path.lineTo(QPointF(x + w, y + h - r));
    }
    path.curveTo(QPointF(x + w, y + h - r + k), QPointF(x + w - r + k, y + h), QPointF(x + w - r, y + h));
    if (x + r != x + w - r)
    {
        path.lineTo(QPointF(x + r, y + h));
    }
    path.curveTo(QPointF(x + r - k, y + h), QPointF(x, y + h - r + k), QPointF(x, y + h - r));
    if (y + r != y + h - r)
    {
        path.lineTo(QPointF(x, y + r));
    }
    path.curveTo(QPointF(x, y + r - k), QPointF(x + r - k, y), QPointF(x + r, y));
    path.close();
    return path;
}

PDFContentPath PDFContentShapes::createEllipse(const QRectF& rectangle)
{
    if (!PDFContentShapesHelper::isFinite(rectangle))
    {
        return PDFContentPath();
    }

    // Four Bezier curves counterclockwise from the right (the head of pdfcontentshapes.h)
    const QRectF normalized = rectangle.normalized();
    const PDFReal rx = normalized.width() * 0.5;
    const PDFReal ry = normalized.height() * 0.5;
    const PDFReal cx = normalized.x() + rx;
    const PDFReal cy = normalized.y() + ry;
    const PDFReal kx = KAPPA * rx;
    const PDFReal ky = KAPPA * ry;

    PDFContentPath path;
    path.moveTo(QPointF(cx + rx, cy));
    path.curveTo(QPointF(cx + rx, cy + ky), QPointF(cx + kx, cy + ry), QPointF(cx, cy + ry));
    path.curveTo(QPointF(cx - kx, cy + ry), QPointF(cx - rx, cy + ky), QPointF(cx - rx, cy));
    path.curveTo(QPointF(cx - rx, cy - ky), QPointF(cx - kx, cy - ry), QPointF(cx, cy - ry));
    path.curveTo(QPointF(cx + kx, cy - ry), QPointF(cx + rx, cy - ky), QPointF(cx + rx, cy));
    path.close();
    return path;
}

PDFContentPath PDFContentShapes::createLine(const QPointF& start, const QPointF& end)
{
    if (!PDFContentShapesHelper::isFinite(start) || !PDFContentShapesHelper::isFinite(end))
    {
        return PDFContentPath();
    }

    PDFContentPath path;
    path.moveTo(start);
    path.lineTo(end);
    return path;
}

PDFContentPath PDFContentShapes::createDot(const QPointF& center, PDFReal diameter)
{
    if (!PDFContentShapesHelper::isFinite(center) || !std::isfinite(diameter))
    {
        return PDFContentPath();
    }

    const PDFReal size = qMax(diameter, MINIMUM_DOT_DIAMETER);
    return createEllipse(QRectF(center.x() - size * 0.5, center.y() - size * 0.5, size, size));
}

PDFContentPath PDFContentShapes::createCheckMark(const QRectF& rectangle)
{
    if (!PDFContentShapesHelper::isFinite(rectangle))
    {
        return PDFContentPath();
    }

    const QRectF box = rectangle.normalized();
    const PDFReal x = box.x();
    const PDFReal y = box.y();
    const PDFReal w = box.width();
    const PDFReal h = box.height();

    PDFContentPath path;
    path.moveTo(QPointF(x + 0.10 * w, y + 0.50 * h));
    path.lineTo(QPointF(x + 0.40 * w, y + 0.15 * h));
    path.lineTo(QPointF(x + 0.90 * w, y + 0.85 * h));
    return path;
}

PDFContentPath PDFContentShapes::createCrossMark(const QRectF& rectangle)
{
    if (!PDFContentShapesHelper::isFinite(rectangle))
    {
        return PDFContentPath();
    }

    const QRectF box = rectangle.normalized();
    const PDFReal x = box.x();
    const PDFReal y = box.y();
    const PDFReal w = box.width();
    const PDFReal h = box.height();

    PDFContentPath path;
    path.moveTo(QPointF(x + 0.15 * w, y + 0.15 * h));
    path.lineTo(QPointF(x + 0.85 * w, y + 0.85 * h));
    path.moveTo(QPointF(x + 0.15 * w, y + 0.85 * h));
    path.lineTo(QPointF(x + 0.85 * w, y + 0.15 * h));
    return path;
}

PDFContentPath PDFContentShapes::createFreehand(const std::vector<QPointF>& points, PDFReal tolerance)
{
    if (points.size() > MAXIMUM_FREEHAND_INPUT_POINTS)
    {
        return PDFContentPath();
    }

    if (!std::isfinite(tolerance) || tolerance < 0.0)
    {
        tolerance = 0.0;
    }

    // The points, which are finite and differ from the point before them (one pass, bounded by the input limit)
    std::vector<QPointF> kept;
    kept.reserve(points.size());
    for (const QPointF& point : points)
    {
        if (PDFContentShapesHelper::isFinite(point) && (kept.empty() || kept.back() != point))
        {
            kept.push_back(point);
        }
    }

    // (1) Thinned evenly to MAXIMUM_FREEHAND_POINTS, the first and the last point kept
    if (kept.size() > MAXIMUM_FREEHAND_POINTS)
    {
        std::vector<QPointF> thinned;
        thinned.reserve(MAXIMUM_FREEHAND_POINTS);
        const size_t last = kept.size() - 1;
        for (size_t i = 0; i < MAXIMUM_FREEHAND_POINTS; ++i)
        {
            const size_t index = (i * last) / (MAXIMUM_FREEHAND_POINTS - 1);
            thinned.push_back(kept[index]);
        }
        kept = std::move(thinned);
    }

    // (2) Ramer-Douglas-Peucker with an explicit stack: a point between two kept points stays, when its distance from
    // their chord is above the tolerance (the work is at most the square of MAXIMUM_FREEHAND_POINTS)
    const std::vector<QPointF> simplified = PDFContentShapesHelper::simplify(kept, tolerance);

    // (3) The Catmull-Rom spline through the kept points
    PDFContentPath path;
    if (simplified.size() < 2)
    {
        return path;
    }

    path.moveTo(simplified.front());
    if (simplified.size() == 2)
    {
        path.lineTo(simplified.back());
        return path;
    }

    const size_t count = simplified.size();
    for (size_t i = 0; i + 1 < count; ++i)
    {
        const QPointF& previous = simplified[i > 0 ? i - 1 : 0];
        const QPointF& current = simplified[i];
        const QPointF& next = simplified[i + 1];
        const QPointF& afterNext = simplified[i + 2 < count ? i + 2 : count - 1];
        path.curveTo(current + (next - previous) / 6.0, next - (afterNext - current) / 6.0, next);
    }
    return path;
}

QJsonArray PDFContentShapes::writePathJson(const PDFContentPath& path)
{
    QJsonArray result;

    QRectF rectangle;
    if (path.isRectangle(&rectangle))
    {
        result.append(QJsonArray({ QStringLiteral("re"), rectangle.x(), rectangle.y(), rectangle.width(), rectangle.height() }));
        return result;
    }

    for (const PDFContentPath::Segment& segment : path.getSegments())
    {
        switch (segment.type)
        {
            case PDFContentPath::SegmentType::MoveTo:
                result.append(QJsonArray({ QStringLiteral("m"), segment.points[0].x(), segment.points[0].y() }));
                break;

            case PDFContentPath::SegmentType::LineTo:
                result.append(QJsonArray({ QStringLiteral("l"), segment.points[0].x(), segment.points[0].y() }));
                break;

            case PDFContentPath::SegmentType::CurveTo:
                result.append(QJsonArray({ QStringLiteral("c"), segment.points[0].x(), segment.points[0].y(), segment.points[1].x(), segment.points[1].y(),
                                           segment.points[2].x(), segment.points[2].y() }));
                break;

            case PDFContentPath::SegmentType::Close:
                result.append(QJsonArray({ QStringLiteral("h") }));
                break;
        }
    }
    return result;
}

std::optional<PDFContentPath> PDFContentShapes::readPathJson(const QJsonValue& value, QString* errorText)
{
    auto refuse = [errorText](const QString& text) -> std::optional<PDFContentPath>
    {
        if (errorText)
        {
            *errorText = text;
        }
        return std::nullopt;
    };

    if (!value.isArray())
    {
        return refuse(tr("A path is expected as a list of segments."));
    }

    const QJsonArray array = value.toArray();
    if (size_t(array.size()) > MAXIMUM_JSON_SEGMENTS)
    {
        return refuse(tr("The path has more than %Ln segment(s).", nullptr, int(MAXIMUM_JSON_SEGMENTS)));
    }

    PDFContentPath path;
    bool hasStart = false;
    for (qsizetype i = 0; i < array.size(); ++i)
    {
        const QJsonArray segment = array[i].toArray();
        const QString name = segment.isEmpty() ? QString() : segment[0].toString();

        // The numbers after the name: finite, exactly as many as the operator takes
        std::vector<PDFReal> numbers;
        for (qsizetype j = 1; j < segment.size(); ++j)
        {
            const double number = segment[j].toDouble(std::numeric_limits<double>::quiet_NaN());
            if (!segment[j].isDouble() || !std::isfinite(number))
            {
                return refuse(tr("The segment %1 of the path has a value, which is not a finite number.").arg(i));
            }
            numbers.push_back(number);
        }

        const size_t expected = name == QLatin1String("m") || name == QLatin1String("l") ? 2 : name == QLatin1String("c") ? 6 : name == QLatin1String("re") ? 4 : 0;
        const bool isKnown = !array[i].isArray() ? false : (name == QLatin1String("h") || expected > 0);
        if (!isKnown || numbers.size() != expected)
        {
            return refuse(tr("The segment %1 of the path is not one of [\"m\", x, y], [\"l\", x, y], [\"c\", x1, y1, x2, y2, x3, y3], [\"h\"], [\"re\", x, y, w, h].").arg(i));
        }

        if (name == QLatin1String("re"))
        {
            if (array.size() != 1)
            {
                return refuse(tr("A rectangle [\"re\", x, y, w, h] is the only segment of its path."));
            }
            path.addRectangle(QRectF(numbers[0], numbers[1], numbers[2], numbers[3]));
            hasStart = true;
            continue;
        }

        if (name == QLatin1String("m"))
        {
            path.moveTo(QPointF(numbers[0], numbers[1]));
            hasStart = true;
            continue;
        }

        if (!hasStart)
        {
            return refuse(tr("The segment %1 of the path is in front of its first point (\"m\").").arg(i));
        }

        if (name == QLatin1String("l"))
        {
            path.lineTo(QPointF(numbers[0], numbers[1]));
        }
        else if (name == QLatin1String("c"))
        {
            path.curveTo(QPointF(numbers[0], numbers[1]), QPointF(numbers[2], numbers[3]), QPointF(numbers[4], numbers[5]));
        }
        else
        {
            path.close();
        }
    }

    return path;
}

}   // namespace pdf
