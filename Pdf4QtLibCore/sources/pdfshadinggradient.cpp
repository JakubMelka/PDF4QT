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

#include "pdfshadinggradient.h"
#include "pdfcolorconvertor.h"
#include "pdfmeshrasterizer.h"
#include "pdfpattern.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace pdf
{

/// Conversions of RGB colors with floating point components
class PDFShadingGradientHelper
{
public:
    static QColor toColor(const float* color)
    {
        return QColor::fromRgbF(qBound(0.0f, color[0], 1.0f), qBound(0.0f, color[1], 1.0f), qBound(0.0f, color[2], 1.0f));
    }

    /// Returns the rounded color, as a plain color is rounded (QColor::rgb cuts the lower bits off)
    static QRgb toRgb(const float* color) { return toColor(color).rgba64().toArgb32(); }

    static QRgb getColor(const PDFShadingColors& colors, PDFReal parameter)
    {
        std::array<float, 3> color = { };
        colors.getColor(parameter, color.data());
        return toRgb(color.data());
    }
};

PDFShadingGradient::PDFShadingGradient(const PDFShadingGeometry& geometry, PDFShadingColors colors, const QTransform& matrix, const QRectF& area) :
    m_matrix(matrix),
    m_area(area)
{
    if (matrix.isInvertible() && !geometry.isEmpty())
    {
        Q_ASSERT(colors.isEmpty() || colors.getComponentCount() == 3);

        m_geometry = geometry;
        m_colors = std::move(colors);
    }
}

void PDFShadingGradient::transform(const QTransform& matrix)
{
    *this = PDFShadingGradient(m_geometry, std::move(m_colors), m_matrix * matrix, matrix.mapRect(m_area));
}

void PDFShadingGradient::convertColors(const PDFColorConvertor& colorConvertor)
{
    if (isEmpty())
    {
        return;
    }

    // The conversion doesn't have to be linear or continuous
    auto getConvertedColor = [this, &colorConvertor](PDFReal parameter, float* color)
    {
        m_colors.getColor(parameter, color);
        const QColor convertedColor = colorConvertor.convert(PDFShadingGradientHelper::toColor(color), false, false);
        color[0] = convertedColor.redF();
        color[1] = convertedColor.greenF();
        color[2] = convertedColor.blueF();
    };
    m_colors = PDFShadingColors::create(3, getConvertedColor, m_colors.getJumps(), PDFShadingColors::Smoothness::Unknown, 0.5f / 255.0f);
}

std::vector<PDFShadingGradient::Strip> PDFShadingGradient::createStrips() const
{
    std::vector<Strip> strips;

    if (isEmpty())
    {
        return strips;
    }

    const QRectF area = getGeometryArea();
    const PDFShadingGeometry::Range range = m_geometry.getParameterRange(area);

    auto addStrip = [this, &strips, &area, &range](PDFReal start, PDFReal end, PDFReal colorParameter, bool isExtension)
    {
        start = qMax(start, range.start);
        end = qMin(end, range.end);
        if (start < end && m_geometry.isTouched(area, { start, end }))
        {
            strips.push_back({ start, end, PDFShadingGradientHelper::getColor(m_colors, colorParameter), isExtension });
        }
    };

    addStrip(range.start, 0.0, 0.0, true);

    // Color of a strip differs at most by the half of the tolerance
    constexpr PDFReal TOLERANCE = 3.0 / 255.0;
    const PDFReal totalVariation = m_colors.getTotalVariation();
    const int count = int(qBound(1.0, std::ceil(totalVariation / TOLERANCE), PDFReal(MAXIMUM_STRIP_COUNT)));
    PDFReal start = 0.0;
    for (int i = 1; i <= count; ++i)
    {
        const PDFReal end = i < count ? m_colors.getParameter(totalVariation * i / count) : 1.0;
        if (start < end)
        {
            addStrip(start, end, 0.5 * (start + end), false);
            start = end;
        }
    }

    addStrip(1.0, range.end, 1.0, true);
    return strips;
}

void PDFShadingGradient::addArc(QPainterPath& path, const QPointF& center, PDFReal radius, PDFReal startAngle, PDFReal endAngle)
{
    // Relative error of a cubic curve is less than 1e-8 for this angle
    constexpr PDFReal MAXIMUM_ANGLE = M_PI / 12.0;
    const int count = qMax(1, int(std::ceil(std::fabs(endAngle - startAngle) / MAXIMUM_ANGLE)));
    const PDFReal step = (endAngle - startAngle) / count;
    const PDFReal tangentLength = 4.0 / 3.0 * std::tan(0.25 * step) * radius;

    auto getDirection = [](PDFReal angle) { return QPointF(std::cos(angle), std::sin(angle)); };
    auto getNormal = [](const QPointF& vector) { return QPointF(-vector.y(), vector.x()); };

    QPointF direction = getDirection(startAngle);
    const QPointF startPoint = center + direction * radius;
    if (path.isEmpty())
    {
        path.moveTo(startPoint);
    }
    else
    {
        path.lineTo(startPoint);
    }

    for (int i = 1; i <= count; ++i)
    {
        const QPointF nextDirection = getDirection(startAngle + step * i);
        path.cubicTo(center + direction * radius + getNormal(direction) * tangentLength,
                     center + nextDirection * radius - getNormal(nextDirection) * tangentLength,
                     center + nextDirection * radius);
        direction = nextDirection;
    }
}

std::array<QPointF, 2> PDFShadingGradient::getLineVectors() const
{
    const QPointF axis = m_geometry.getAxis();
    const PDFReal axisLength = std::hypot(axis.x(), axis.y());
    const QPointF normal(-axis.y() / axisLength, axis.x() / axisLength);
    const QPointF center = m_geometry.getCenter(0.0);
    const QRectF area = getGeometryArea();

    PDFReal minimum = std::numeric_limits<PDFReal>::infinity();
    PDFReal maximum = -minimum;
    for (const QPointF& corner : { area.topLeft(), area.topRight(), area.bottomRight(), area.bottomLeft() })
    {
        const PDFReal distance = QPointF::dotProduct(corner - center, normal);
        minimum = qMin(minimum, distance);
        maximum = qMax(maximum, distance);
    }
    return { normal * minimum, normal * maximum };
}

QPainterPath PDFShadingGradient::createStripPath(PDFReal start, PDFReal end) const
{
    QPainterPath path;

    const QPointF startCenter = m_geometry.getCenter(start);
    const QPointF endCenter = m_geometry.getCenter(end);
    if (!m_geometry.isRadial())
    {
        const std::array<QPointF, 2> vectors = getLineVectors();
        path.addPolygon(QPolygonF({ startCenter + vectors[0], startCenter + vectors[1], endCenter + vectors[1], endCenter + vectors[0] }));
        path.closeSubpath();
        return path;
    }

    // The circles go through the convex hull of the start and end circle. Only points,
    // which are inside of both circles, stay inside of all of them.
    const PDFReal startRadius = m_geometry.getRadius(start);
    const PDFReal endRadius = m_geometry.getRadius(end);
    const QPointF axis = endCenter - startCenter;
    const PDFReal distance = std::hypot(axis.x(), axis.y());
    path.setFillRule(Qt::OddEvenFill);

    if (distance <= std::fabs(endRadius - startRadius))
    {
        // One of the circles is inside of the other one
        const bool isGrowing = startRadius < endRadius;
        addArc(path, isGrowing ? endCenter : startCenter, qMax(startRadius, endRadius), 0.0, 2.0 * M_PI);
        path.closeSubpath();

        const PDFReal innerRadius = qMin(startRadius, endRadius);
        if (innerRadius > 0.0)
        {
            QPainterPath hole;
            addArc(hole, isGrowing ? startCenter : endCenter, innerRadius, 0.0, 2.0 * M_PI);
            hole.closeSubpath();
            path.addPath(hole);
        }
        return path;
    }

    // Common tangents touch the circles at the angles axisAngle +- tangentAngle
    const PDFReal axisAngle = std::atan2(axis.y(), axis.x());
    const PDFReal tangentAngle = std::acos(qBound(-1.0, (startRadius - endRadius) / distance, 1.0));
    addArc(path, endCenter, endRadius, axisAngle - tangentAngle, axisAngle + tangentAngle);
    addArc(path, startCenter, startRadius, axisAngle + tangentAngle, axisAngle - tangentAngle + 2.0 * M_PI);
    path.closeSubpath();

    if (distance < startRadius + endRadius)
    {
        // Angles of the common points of the circles
        const PDFReal difference = (startRadius - endRadius) * (startRadius + endRadius);
        const PDFReal startAngle = std::acos(qBound(-1.0, (distance * distance + difference) / (2.0 * startRadius * distance), 1.0));
        const PDFReal endAngle = std::acos(qBound(-1.0, (distance * distance - difference) / (2.0 * endRadius * distance), 1.0));

        QPainterPath hole;
        addArc(hole, startCenter, startRadius, axisAngle - startAngle, axisAngle + startAngle);
        addArc(hole, endCenter, endRadius, axisAngle + M_PI - endAngle, axisAngle + M_PI + endAngle);
        hole.closeSubpath();
        path.addPath(hole);
    }

    return path;
}

std::vector<PDFShadingGradient::Shape> PDFShadingGradient::createShapes() const
{
    std::vector<Shape> shapes;

    const std::vector<Strip> strips = createStrips();
    shapes.reserve(strips.size());
    for (size_t i = 0; i < strips.size(); ++i)
    {
        // The next strips are painted over this one, so there is no seam between them. More of
        // them are needed, because they can be thinner than a pixel.
        constexpr size_t OVERLAP = 3;
        size_t last = i;
        while (last + 1 < strips.size() && last < i + OVERLAP && strips[last + 1].start == strips[last].end)
        {
            ++last;
        }
        shapes.push_back({ m_matrix.map(createStripPath(strips[i].start, strips[last].end)), strips[i].color });
    }

    return shapes;
}

void PDFShadingGradient::addTriangles(PDFMesh& mesh) const
{
    const std::vector<Strip> strips = createStrips();
    if (strips.empty())
    {
        return;
    }

    // Points of a line (its both ends), or points of a circle, are given by the center
    // and by these vectors, which are multiplied by the radius for a circle
    std::vector<QPointF> directions;
    if (m_geometry.isRadial())
    {
        PDFReal maximumRadius = qMax(m_geometry.getRadius(0.0), m_geometry.getRadius(1.0));
        bool isExtendedByGrowing = false;
        for (const Strip& strip : strips)
        {
            const PDFReal startRadius = m_geometry.getRadius(strip.start);
            const PDFReal endRadius = m_geometry.getRadius(strip.end);
            isExtendedByGrowing = isExtendedByGrowing || (strip.isExtension && (strip.start < 0.0 ? startRadius > endRadius : endRadius > startRadius));
        }

        // Length of the image of a unit vector is at most this scale (the greater singular value of the matrix)
        const PDFReal squareSum = m_matrix.m11() * m_matrix.m11() + m_matrix.m12() * m_matrix.m12() + m_matrix.m21() * m_matrix.m21() + m_matrix.m22() * m_matrix.m22();
        const PDFReal determinant = m_matrix.determinant();
        const PDFReal scale = std::sqrt(0.5 * (squareSum + std::sqrt(qMax(0.0, squareSum * squareSum - 4.0 * determinant * determinant))));

        // Distance of the arc from its chord is r * (1 - cos(a / 2)), about r * a^2 / 8
        const PDFReal tolerance = 0.0001 * qMax(m_area.width(), m_area.height());
        const PDFReal circlePartCount = std::ceil(2.0 * M_PI / std::sqrt(8.0 * tolerance / (maximumRadius * scale)));
        const size_t count = static_cast<size_t>(qBound(24.0, circlePartCount, 360.0));
        for (const PDFReal angle : m_geometry.getAngles(count, isExtendedByGrowing))
        {
            directions.emplace_back(std::cos(angle), std::sin(angle));
        }
    }
    else
    {
        const std::array<QPointF, 2> vectors = getLineVectors();
        directions.assign(vectors.cbegin(), vectors.cend());
    }

    auto getPoint = [this, &directions](PDFReal parameter, size_t index)
    {
        const PDFReal radius = m_geometry.isRadial() ? m_geometry.getRadius(parameter) : 1.0;
        return m_matrix.map(m_geometry.getCenter(parameter) + directions[index % directions.size()] * radius);
    };

    const size_t quadCount = m_geometry.isRadial() ? directions.size() : 1;
    for (const Strip& strip : strips)
    {
        for (size_t i = 0; i < quadCount; ++i)
        {
            const std::array<QPointF, 4> points = { getPoint(strip.start, i), getPoint(strip.end, i), getPoint(strip.end, i + 1), getPoint(strip.start, i + 1) };
            const auto [left, right] = std::minmax({ points[0].x(), points[1].x(), points[2].x(), points[3].x() });
            const auto [top, bottom] = std::minmax({ points[0].y(), points[1].y(), points[2].y(), points[3].y() });
            if (left > m_area.right() || right < m_area.left() || top > m_area.bottom() || bottom < m_area.top())
            {
                continue;
            }

            const uint32_t v1 = mesh.addVertex(points[0]);
            const uint32_t v2 = mesh.addVertex(points[1]);
            const uint32_t v3 = mesh.addVertex(points[2]);
            const uint32_t v4 = mesh.addVertex(points[3]);
            mesh.addQuad(v1, v2, v3, v4, strip.color);
        }
    }
}

PDFShadingGradientPainter::PDFShadingGradientPainter(const PDFShadingGradient& gradient, const QTransform& matrix, size_t pixelCount) :
    m_gradient(gradient),
    m_matrix((gradient.getMatrix() * matrix).inverted())
{
    const size_t size = qBound(MINIMAL_TABLE_SIZE, pixelCount, MAXIMUM_TABLE_SIZE);
    m_tableScale = PDFReal(size - 1);
    m_table.reserve(size + 1);
    m_table.push_back(Color());

    // Each item of the table is used for the parameters, whose distance is
    // at most the half of the step. If the color changes there, then the item can't be used.
    constexpr PDFReal MAXIMUM_CHANGE = 1.0 / 255.0;
    PDFReal startVariation = 0.0;
    for (size_t i = 0; i < size; ++i)
    {
        const PDFReal endVariation = m_gradient.getColors().getVariation((PDFReal(i) + 0.5) / m_tableScale);
        Color color = getExactColor(PDFReal(i) / m_tableScale);
        if (endVariation - startVariation > MAXIMUM_CHANGE)
        {
            color.color = EXACT_COLOR;
        }
        m_table.push_back(color);
        startVariation = endVariation;
    }
}

PDFShadingGradientPainter::Color PDFShadingGradientPainter::getExactColor(PDFReal parameter) const
{
    std::array<float, 3> color = { };
    const PDFReal variation = m_gradient.getColors().getColor(parameter, color.data());
    return { PDFShadingGradientHelper::toRgb(color.data()), int(qMin(variation * 255.0, PDFReal(MAXIMUM_VARIATION))) };
}

PDFShadingGradientPainter::Color PDFShadingGradientPainter::getColor(PDFReal parameter) const
{
    // The item for the points, which are not painted, is used also for a value, which is not a number
    const PDFReal position = parameter * m_tableScale + 1.5;
    const Color& color = m_table[int(position > 0.0 ? position : 0.0)];
    return color.color == EXACT_COLOR ? getExactColor(parameter) : color;
}

void PDFShadingGradientPainter::fillRow(Row& row, int y) const
{
    const QPointF startPoint = m_matrix.map(QPointF(-0.5, y + 0.5));
    m_gradient.getGeometry().getParameters(startPoint, QPointF(m_matrix.m11(), m_matrix.m12()), row.parameters.size(), row.parameters.data());

    for (size_t i = 0, count = row.parameters.size(); i < count; ++i)
    {
        const Color color = getColor(row.parameters[i]);
        row.colors[i] = color.color;
        row.variations[i] = color.variation;
    }
}

QRgb PDFShadingGradientPainter::getSmoothedColor(int x, int y, QRgb background) const
{
    unsigned int red = PDFMeshRasterizer::SAMPLE_COUNT / 2;
    unsigned int green = red;
    unsigned int blue = red;
    unsigned int alpha = red;
    for (int i = 0; i < PDFMeshRasterizer::SAMPLE_COUNT; ++i)
    {
        const PDFReal parameter = m_gradient.getGeometry().getParameter(m_matrix.map(QPointF(x, y) + PDFMeshRasterizer::getSamplePosition(i)));
        const QRgb color = PDFShadingGeometry::isPainted(parameter) ? getColor(parameter).color : background;
        red += qRed(color);
        green += qGreen(color);
        blue += qBlue(color);
        alpha += qAlpha(color);
    }
    return qRgba(red / PDFMeshRasterizer::SAMPLE_COUNT, green / PDFMeshRasterizer::SAMPLE_COUNT, blue / PDFMeshRasterizer::SAMPLE_COUNT, alpha / PDFMeshRasterizer::SAMPLE_COUNT);
}

void PDFShadingGradientPainter::paint(QImage* image, int topRow) const
{
    Q_ASSERT(image->format() == QImage::Format_ARGB32_Premultiplied);

    const int width = image->width();
    const size_t rowSize = size_t(width) + 2;

    Row currentRow = { std::vector<PDFReal>(rowSize), std::vector<QRgb>(rowSize), std::vector<int>(rowSize) };
    Row nextRow = currentRow;
    std::vector<int> topEdges(width, 0);
    std::vector<int> bottomEdges(width, 0);

    // Returns nonzero, if the variation between two pixels is too large
    auto isEdge = [](int variation1, int variation2) -> int
    {
        const int difference = variation1 - variation2;
        return int(difference > SMOOTHED_VARIATION) | int(difference < -SMOOTHED_VARIATION);
    };
    auto fillEdges = [width, &isEdge](std::vector<int>& edges, const Row& topRow, const Row& bottomRow)
    {
        int* target = edges.data();
        const int* top = topRow.variations.data() + 1;
        const int* bottom = bottomRow.variations.data() + 1;
        for (int x = 0; x < width; ++x)
        {
            target[x] = isEdge(top[x], bottom[x]);
        }
    };

    fillRow(nextRow, topRow - 1);
    fillRow(currentRow, topRow);
    fillEdges(topEdges, nextRow, currentRow);
    for (int row = 0; row < image->height(); ++row)
    {
        fillRow(nextRow, topRow + row + 1);
        fillEdges(bottomEdges, currentRow, nextRow);

        const int* variations = currentRow.variations.data() + 1;
        int minimalVariation = 0;
        int edgeCount = 0;
        for (int x = 0; x < width; ++x)
        {
            const int isSmoothed = topEdges[x] | bottomEdges[x] | isEdge(variations[x - 1], variations[x]) | isEdge(variations[x], variations[x + 1]);
            topEdges[x] = isSmoothed;
            edgeCount += isSmoothed;
            minimalVariation = qMin(minimalVariation, variations[x]);
        }

        QRgb* pixels = reinterpret_cast<QRgb*>(image->scanLine(row));
        const QRgb* colors = currentRow.colors.data() + 1;
        if (edgeCount == 0 && minimalVariation >= 0)
        {
            std::copy(colors, colors + width, pixels);
        }
        else
        {
            for (int x = 0; x < width; ++x)
            {
                if (topEdges[x])
                {
                    pixels[x] = getSmoothedColor(x, topRow + row, pixels[x]);
                }
                else if (variations[x] >= 0)
                {
                    pixels[x] = colors[x];
                }
            }
        }

        std::swap(currentRow, nextRow);
        std::swap(topEdges, bottomEdges);
    }
}

}   // namespace pdf
