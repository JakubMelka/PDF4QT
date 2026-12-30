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

#include "pdfrastershading.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfoperationcontrol.h"
#include "pdftilerenderer.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <optional>

namespace pdf
{

/// Affine transformation without the tolerances of QTransform, for which small numbers are zero
struct PDFRasterShadingTransform
{
    PDFRasterShadingTransform() = default;
    explicit PDFRasterShadingTransform(const QTransform& matrix) :
        m11(matrix.m11()), m12(matrix.m12()), m21(matrix.m21()), m22(matrix.m22()), dx(matrix.dx()), dy(matrix.dy())
    {

    }

    QPointF map(PDFReal x, PDFReal y) const { return QPointF(x * m11 + y * m21 + dx, x * m12 + y * m22 + dy); }

    /// Returns the inverse matrix, or nothing for a singular one and for one that is not finite
    std::optional<PDFRasterShadingTransform> getInverse() const
    {
        const PDFReal determinant = m11 * m22 - m12 * m21;
        PDFRasterShadingTransform inverse;
        inverse.m11 = m22 / determinant;
        inverse.m12 = -m12 / determinant;
        inverse.m21 = -m21 / determinant;
        inverse.m22 = m11 / determinant;
        inverse.dx = (m21 * dy - m22 * dx) / determinant;
        inverse.dy = (m12 * dx - m11 * dy) / determinant;
        const PDFReal sum = inverse.m11 + inverse.m12 + inverse.m21 + inverse.m22 + inverse.dx + inverse.dy;
        return std::isfinite(sum) ? std::optional(inverse) : std::nullopt;
    }

    PDFReal m11 = 1.0;
    PDFReal m12 = 0.0;
    PDFReal m21 = 0.0;
    PDFReal m22 = 1.0;
    PDFReal dx = 0.0;
    PDFReal dy = 0.0;
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterShadingRegion
// ---------------------------------------------------------------------------------------------------------------------

/// Outlines of the areas painted by the shadings, in the space of the shading
class PDFRasterShadingRegion
{
public:
    PDFRasterShadingRegion() = delete;

    static PDFRasterGeometryPointer createPolygon(const std::vector<QPointF>& points)
    {
        PDFRasterGeometry geometry;
        addPolygon(geometry, points);
        return finish(std::move(geometry));
    }

    /// The strip of an axial shading between the lines of its ends; behind an extended end it reaches to the distance
    static PDFRasterGeometryPointer createAxial(const PDFShadingGeometry& geometry, bool isStartExtended, bool isEndExtended, PDFReal distance)
    {
        const QPointF axis = geometry.getAxis();
        const PDFReal length = std::hypot(axis.x(), axis.y());
        const QPointF along = axis / length * distance;
        const QPointF across(-along.y(), along.x());
        const QPointF start = geometry.getCenter(0.0) - (isStartExtended ? along : QPointF());
        const QPointF end = geometry.getCenter(1.0) + (isEndExtended ? along : QPointF());
        return createPolygon({ start - across, end - across, end + across, start + across });
    }

    /// The area of a radial shading. The circles move from the first to the last one, also over the ends of an extended shading. A point is painted, when some circle
    /// goes through it: it is inside of some disc, but not inside of all of them. The discs together are the convex hull of the first and of the last
    /// one, and a point in both of them is in all between.
    /// \returns nullptr, if everything is painted
    static PDFRasterGeometryPointer createRadial(const PDFShadingGeometry& geometry, bool isStartExtended, bool isEndExtended, PDFReal distance);

private:
    struct Circle
    {
        QPointF center;
        PDFReal radius = 0.0;
    };

    static constexpr PDFReal PI = 3.14159265358979323846;

    static QPointF getDirection(PDFReal angle) { return QPointF(std::cos(angle), std::sin(angle)); }

    static PDFRasterGeometryPointer finish(PDFRasterGeometry&& geometry)
    {
        // A part inside of another one is a hole
        geometry.fillRule = Qt::OddEvenFill;
        const auto [left, right] = std::minmax_element(geometry.points.cbegin(), geometry.points.cend(), [](const QPointF& first, const QPointF& second) { return first.x() < second.x(); });
        const auto [top, bottom] = std::minmax_element(geometry.points.cbegin(), geometry.points.cend(), [](const QPointF& first, const QPointF& second) { return first.y() < second.y(); });
        geometry.bounds = QRectF(QPointF(left->x(), top->y()), QPointF(right->x(), bottom->y()));
        return std::make_shared<PDFRasterGeometry>(std::move(geometry));
    }

    static void addPoint(PDFRasterGeometry& geometry, const QPointF& point, bool isFirst)
    {
        geometry.elements.push_back(isFirst ? PDFRasterGeometry::Element::Move : PDFRasterGeometry::Element::Line);
        geometry.points.push_back(point);
    }

    static void addPolygon(PDFRasterGeometry& geometry, const std::vector<QPointF>& points)
    {
        for (size_t i = 0; i < points.size(); ++i)
        {
            addPoint(geometry, points[i], i == 0);
        }
        geometry.elements.push_back(PDFRasterGeometry::Element::Close);
    }

    /// Adds an arc by Bezier curves, whose error is under 10^-8 of the radius, with a line from the last point to its beginning
    static void addArc(PDFRasterGeometry& geometry, const Circle& circle, PDFReal startAngle, PDFReal endAngle, bool isFirst)
    {
        constexpr PDFReal MAXIMUM_ANGLE = PI / 16.0;
        const int count = std::max(int(std::ceil((endAngle - startAngle) / MAXIMUM_ANGLE)), 1);
        const PDFReal step = (endAngle - startAngle) / count;
        const PDFReal tangent = 4.0 / 3.0 * std::tan(0.25 * step) * circle.radius;
        addPoint(geometry, circle.center + circle.radius * getDirection(startAngle), isFirst);
        for (int i = 0; i < count; ++i)
        {
            const QPointF start = getDirection(startAngle + i * step);
            const QPointF end = getDirection(startAngle + (i + 1) * step);
            const QPointF endPoint = circle.center + circle.radius * end;
            geometry.elements.push_back(PDFRasterGeometry::Element::Cubic);
            geometry.points.insert(geometry.points.end(), { circle.center + circle.radius * start + tangent * QPointF(-start.y(), start.x()), endPoint - tangent * QPointF(-end.y(), end.x()), endPoint });
        }
    }

    static void addCircle(PDFRasterGeometry& geometry, const Circle& circle)
    {
        addArc(geometry, circle, 0.0, 2.0 * PI, true);
        geometry.elements.push_back(PDFRasterGeometry::Element::Close);
    }
};

PDFRasterGeometryPointer PDFRasterShadingRegion::createRadial(const PDFShadingGeometry& geometry, bool isStartExtended, bool isEndExtended, PDFReal distance)
{
    const QPointF axis = geometry.getAxis();
    const PDFReal length = std::hypot(axis.x(), axis.y());
    const PDFReal startRadius = geometry.getRadius(0.0);
    const PDFReal difference = geometry.getRadius(1.0) - startRadius;

    // An extension goes to the circle with the zero radius, if there is one, else the circles go on without an end. That circle can be very far, when the radii are nearly
    // equal: then the first circle is one behind the page, all points of the page are on the same side of both.
    const auto getEnd = [&](bool isStart) -> std::optional<Circle>
    {
        const bool isExtended = isStart ? isStartExtended : isEndExtended;
        PDFReal parameter = isStart ? 0.0 : 1.0;
        if (isExtended)
        {
            const bool isShrinking = isStart ? difference > 0.0 : difference < 0.0;
            if (!isShrinking)
            {
                return std::nullopt;
            }
            const PDFReal zeroParameter = -startRadius / difference;
            parameter = isStart ? std::max(zeroParameter, -distance / length) : std::min(zeroParameter, distance / length + 1.0);
            return Circle{ geometry.getCenter(parameter), parameter == zeroParameter ? 0.0 : geometry.getRadius(parameter) };
        }
        return Circle{ geometry.getCenter(parameter), geometry.getRadius(parameter) };
    };
    const std::optional<Circle> start = getEnd(true);
    const std::optional<Circle> end = getEnd(false);

    // The same tolerance as PDFShadingGeometry has for circles that touch each other in one point
    constexpr PDFReal TANGENT_TOLERANCE = 1.0e-6;
    const PDFReal discriminant = length * length - difference * difference;
    const bool isTangent = std::abs(discriminant) <= TANGENT_TOLERANCE * (length * length + difference * difference);
    const bool isNested = discriminant < 0.0 && !isTangent;
    const PDFReal axisAngle = std::atan2(axis.y(), axis.x());

    PDFRasterGeometry region;
    if (start && end)
    {
        const Circle& larger = start->radius > end->radius ? *start : *end;
        const PDFReal centerDistance = std::hypot(end->center.x() - start->center.x(), end->center.y() - start->center.y());
        const PDFReal radiusDifference = end->radius - start->radius;
        if (centerDistance <= std::abs(radiusDifference))
        {
            addCircle(region, larger);
        }
        else
        {
            // The hull: the lines touch both circles, where the direction of the movement of a point of the circle is along the line
            const PDFReal angle = std::acos(std::clamp(-radiusDifference / centerDistance, -1.0, 1.0));
            addArc(region, *end, axisAngle - angle, axisAngle + angle, true);
            addArc(region, *start, axisAngle + angle, axisAngle - angle + 2.0 * PI, false);
            region.elements.push_back(PDFRasterGeometry::Element::Close);
        }

        // The hole: the common area of both discs
        const Circle& smaller = start->radius > end->radius ? *end : *start;
        if (centerDistance <= larger.radius - smaller.radius)
        {
            addCircle(region, smaller);
        }
        else if (centerDistance < larger.radius + smaller.radius)
        {
            const auto getAngle = [centerDistance](const Circle& circle, const Circle& other)
            {
                const PDFReal cosine = (centerDistance * centerDistance + circle.radius * circle.radius - other.radius * other.radius) / (2.0 * centerDistance * circle.radius);
                return std::acos(std::clamp(cosine, -1.0, 1.0));
            };
            const PDFReal startAngle = getAngle(*start, *end);
            const PDFReal endAngle = getAngle(*end, *start);
            addArc(region, *start, axisAngle - startAngle, axisAngle + startAngle, true);
            addArc(region, *end, axisAngle + PI - endAngle, axisAngle + PI + endAngle, false);
            region.elements.push_back(PDFRasterGeometry::Element::Close);
        }
        return finish(std::move(region));
    }

    if (isNested)
    {
        // The circles grow over everything. Without the extension of the smaller end, the area inside of it is left.
        const std::optional<Circle>& smaller = start ? start : end;
        if (!smaller || smaller->radius == 0.0)
        {
            return nullptr;
        }
        const PDFReal size = distance + std::hypot(smaller->center.x(), smaller->center.y()) + smaller->radius;
        const QPointF& center = smaller->center;
        addPolygon(region, { center + QPointF(-size, -size), center + QPointF(size, -size), center + QPointF(size, size), center + QPointF(-size, size) });
        addCircle(region, *smaller);
        return finish(std::move(region));
    }

    if (!start && !end)
    {
        // Equal circles, a strip without an end on both sides
        const QPointF along = axis / length * distance;
        const QPointF across = QPointF(-axis.y(), axis.x()) / length * startRadius;
        const QPointF center = geometry.getCenter(0.0);
        return createPolygon({ center - along - across, center + along - across, center + along + across, center - along + across });
    }

    // The circles go on from one end between two lines, which touch all of them. Circles touching each other in one point grow over a half plane: the angle is a half
    // of the full one.
    const Circle& first = start ? *start : *end;
    const PDFReal direction = start ? 1.0 : -1.0;
    const PDFReal angle = std::acos(std::clamp(-direction * difference / length, -1.0, 1.0));
    const PDFReal firstAngle = start ? axisAngle : axisAngle + PI;
    const PDFReal reach = distance + std::hypot(first.center.x() - geometry.getCenter(0.0).x(), first.center.y() - geometry.getCenter(0.0).y());
    const QPointF along = getDirection(firstAngle) * reach;
    const PDFReal touchAngle = isTangent ? PI : angle;
    const QPointF upperLine = getDirection(firstAngle + touchAngle - 0.5 * PI) * reach;
    const QPointF lowerLine = getDirection(firstAngle - touchAngle + 0.5 * PI) * reach;
    if (isTangent)
    {
        // All the next circles are around the first one, nothing is painted inside of it
        addCircle(region, first);
    }
    addArc(region, first, firstAngle + touchAngle, firstAngle - touchAngle + 2.0 * PI, true);
    const QPointF upper = first.center + first.radius * getDirection(firstAngle + touchAngle);
    const QPointF lower = first.center + first.radius * getDirection(firstAngle - touchAngle);
    for (const QPointF& point : { lower + lowerLine, lower + lowerLine + along, upper + upperLine + along, upper + upperLine })
    {
        addPoint(region, point, false);
    }
    region.elements.push_back(PDFRasterGeometry::Element::Close);
    return finish(std::move(region));
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterShadingColors
// ---------------------------------------------------------------------------------------------------------------------

/// Colors of a shading: the functions with one or two inputs, or none, and the conversion to the planes of the group
class PDFRasterShadingColors
{
public:
    explicit PDFRasterShadingColors(const PDFColorSpacePointer& colorSpace, const std::vector<PDFFunctionPtr>& functions, size_t inputCount, const PDFRasterGroupColorsPointer& group, PDFRasterConversionMode mode) :
        m_functions(functions),
        m_inputCount(inputCount),
        m_componentCount(colorSpace->getColorComponentCount()),
        m_conversion(colorSpace, group, mode)
    {
        for (size_t i = 0; i < m_componentCount; ++i)
        {
            m_ranges.push_back(colorSpace->getColorComponentRange(i));
        }
    }

    /// Have the functions the right numbers of the inputs and of the outputs?
    bool isValid() const
    {
        const size_t outputCount = m_functions.size() == 1 ? m_componentCount : 1;
        return m_componentCount <= PDFColor::MAXIMUM_SIZE && (m_functions.size() <= 1 || m_functions.size() == m_componentCount) &&
               std::all_of(m_functions.cbegin(), m_functions.cend(), [this, outputCount](const PDFFunctionPtr& function) { return function && function->getInputVariableCount() == m_inputCount && function->getOutputVariableCount() == outputCount; });
    }

    /// Can the functions be computed in the ends and in the middle of their domains?
    bool isApplicable() const
    {
        if (!hasFunction())
        {
            return true;
        }

        const std::vector<PDFReal>& domain = m_functions.front()->getDomain();
        std::array<float, PDFColor::MAXIMUM_SIZE> color = { };
        for (const PDFReal ratio : { 0.0, 0.5, 1.0 })
        {
            std::array<PDFReal, 2> inputs = { };
            for (size_t i = 0; i < m_inputCount; ++i)
            {
                inputs[i] = domain[2 * i] * (1.0 - ratio) + domain[2 * i + 1] * ratio;
            }
            if (!applyFunctions(inputs.data(), 1, color.data()))
            {
                return false;
            }
        }
        return true;
    }

    const PDFRasterObjectColorConversion& getConversion() const { return m_conversion; }
    size_t getComponentCount() const { return m_componentCount; }
    bool hasFunction() const { return !m_functions.empty(); }

    /// Computes the colors of the inputs, which are one after another. A function that fails (an error of a PostScript function) gives zeros.
    /// \returns false, if some function failed
    bool applyFunctions(const PDFReal* inputs, size_t count, float* colors) const
    {
        bool isApplied = true;
        std::array<PDFReal, PDFColor::MAXIMUM_SIZE> outputs = { };
        const size_t outputCount = m_componentCount / m_functions.size();
        for (size_t i = 0; i < count; ++i)
        {
            const PDFReal* input = inputs + i * m_inputCount;
            for (size_t j = 0; j < m_functions.size(); ++j)
            {
                PDFReal* output = outputs.data() + j * outputCount;
                if (!m_functions[j]->apply(input, input + m_inputCount, output, output + outputCount))
                {
                    std::fill_n(output, outputCount, 0.0);
                    isApplied = false;
                }
            }
            std::transform(outputs.cbegin(), outputs.cbegin() + qsizetype(m_componentCount), colors + i * m_componentCount, [](PDFReal value) { return float(value); });
        }
        return isApplied;
    }

    /// Limits the colors to the ranges of their components: a value out of the range is adjusted to the nearest one (Table 78 - 84)
    void limitColors(float* colors, size_t count) const
    {
        for (size_t j = 0; j < m_componentCount; ++j)
        {
            const auto [minimum, maximum] = m_ranges[j];
            float* component = colors + j;
            for (size_t i = 0; i < count; ++i, component += m_componentCount)
            {
                // Not a number gives the minimum
                *component = *component > minimum ? std::min(*component, maximum) : minimum;
            }
        }
    }

private:
    std::vector<PDFFunctionPtr> m_functions;
    size_t m_inputCount;
    size_t m_componentCount;
    PDFRasterObjectColorConversion m_conversion;
    std::vector<std::pair<PDFColorComponent, PDFColorComponent>> m_ranges;
};

/// Colors of the pixels of a tile: each different one is computed once and has an index. The index 0 is a pixel without a color.
class PDFRasterShadingColorTable
{
public:
    /// \param planes Planes needed by the caller, nullptr for the others
    /// \param capacity Largest number of the colors
    /// \param memory Everything is taken from it and stays until the caller releases it
    explicit PDFRasterShadingColorTable(const PDFRasterShadingColors& colors, size_t inputCount, float* const* planes, size_t capacity, PDFGraphicsKernelMemory& memory);

    /// Size of the memory in bytes without the working memory of the conversion
    static qint64 getMemorySize(const PDFRasterShadingColors& colors, size_t inputCount, qint64 capacity);

    /// Adds the color for the input of a function of one variable
    int addInput(PDFReal input)
    {
        if (input == m_lastInput)
        {
            return m_lastIndex;
        }

        // The table remembers the last input of each hash
        const quint64 bits = std::bit_cast<quint64>(input);
        const size_t slot = size_t((bits * Q_UINT64_C(0x9E3779B97F4A7C15)) >> (64 - TABLE_BITS));
        if (m_tableIndices[slot] == 0 || m_tableInputs[slot] != input)
        {
            prepareColor();
            m_inputs[m_blockCount++] = input;
            m_tableInputs[slot] = input;
            m_tableIndices[slot] = int(m_firstIndex + m_blockCount - 1);
        }
        m_lastInput = input;
        m_lastIndex = m_tableIndices[slot];
        return m_lastIndex;
    }

    /// Adds the color for the inputs of a function of two variables
    int addInputs(PDFReal x, PDFReal y)
    {
        prepareColor();
        m_inputs[2 * m_blockCount] = x;
        m_inputs[2 * m_blockCount + 1] = y;
        ++m_blockCount;
        return int(m_firstIndex + m_blockCount - 1);
    }

    /// Adds a color, whose components are written to the result
    /// \param[out] index The index of the color
    float* addColor(int& index)
    {
        prepareColor();
        index = int(m_firstIndex + m_blockCount);
        return m_colors + m_blockCount++ * m_source.getComponentCount();
    }

    /// Computes the rest of the colors
    void finish();

    /// Tints of the colors by their index, nullptr for a component that is not needed
    const float* getTints(int component) const { return m_tints[size_t(component)]; }

private:
    static constexpr size_t BLOCK_SIZE = 4096;
    static constexpr int TABLE_BITS = 12;
    static constexpr size_t TABLE_SIZE = size_t(1) << TABLE_BITS;

    /// The first block of 16 colors has only that of the empty pixels, the blocks of the conversion are aligned
    static constexpr size_t FIRST_INDEX = 16;

    void prepareColor()
    {
        if (m_blockCount == BLOCK_SIZE)
        {
            finish();
        }
    }

    const PDFRasterShadingColors& m_source;
    PDFGraphicsKernelMemory& m_memory;
    std::array<float*, PDFRasterComponents::MAXIMUM> m_tints = { };
    float* m_colors = nullptr;
    PDFReal* m_inputs = nullptr;
    PDFReal* m_tableInputs = nullptr;
    int* m_tableIndices = nullptr;
    size_t m_firstIndex = FIRST_INDEX;      ///< Of the present block
    size_t m_blockCount = 0;
    PDFReal m_lastInput = std::numeric_limits<PDFReal>::quiet_NaN();
    int m_lastIndex = 0;
};

PDFRasterShadingColorTable::PDFRasterShadingColorTable(const PDFRasterShadingColors& colors, size_t inputCount, float* const* planes, size_t capacity, PDFGraphicsKernelMemory& memory) :
    m_source(colors),
    m_memory(memory)
{
    // A block is always full except of the last one, so the indices have no other holes than the first one
    const auto takeReals = [&memory](size_t count) { return reinterpret_cast<PDFReal*>(memory.takeFloats(2 * count)); };
    for (size_t i = 0; i < m_tints.size(); ++i)
    {
        if (planes[i])
        {
            m_tints[i] = memory.takeFloats(FIRST_INDEX + capacity);
            m_tints[i][0] = 0.0f;
        }
    }
    m_colors = memory.takeFloats(BLOCK_SIZE * colors.getComponentCount());
    if (inputCount > 0)
    {
        m_inputs = takeReals(BLOCK_SIZE * inputCount);
    }
    if (inputCount == 1)
    {
        m_tableInputs = takeReals(TABLE_SIZE);
        m_tableIndices = memory.takeIntegers(TABLE_SIZE);
        std::fill_n(m_tableIndices, TABLE_SIZE, 0);
    }
}

qint64 PDFRasterShadingColorTable::getMemorySize(const PDFRasterShadingColors& colors, size_t inputCount, qint64 capacity)
{
    // The capacity is rounded to whole 16 floats
    const qint64 tintCount = (qint64(FIRST_INDEX) + capacity + 15) / 16 * 16 * std::popcount(colors.getConversion().getComponents());
    const qint64 inputSize = qint64(BLOCK_SIZE) * qint64(2 * inputCount) + (inputCount == 1 ? 3 * qint64(TABLE_SIZE) : 0);
    return (tintCount + qint64(BLOCK_SIZE) * qint64(colors.getComponentCount()) + inputSize) * qint64(sizeof(float));
}

void PDFRasterShadingColorTable::finish()
{
    if (m_blockCount == 0)
    {
        return;
    }

    if (m_source.hasFunction())
    {
        m_source.applyFunctions(m_inputs, m_blockCount, m_colors);
    }
    m_source.limitColors(m_colors, m_blockCount);

    // The conversion takes whole 16 colors
    const size_t componentCount = m_source.getComponentCount();
    const size_t paddedCount = (m_blockCount + 15) / 16 * 16;
    for (size_t i = m_blockCount; i < paddedCount; ++i)
    {
        std::copy_n(m_colors, componentCount, m_colors + i * componentCount);
    }

    std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
    std::transform(m_tints.cbegin(), m_tints.cend(), planes.begin(), [this](float* tints) { return tints ? tints + m_firstIndex : nullptr; });
    m_source.getConversion().convert(m_colors, planes.data(), int(paddedCount), m_memory);
    m_firstIndex += m_blockCount;
    m_blockCount = 0;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Sources
// ---------------------------------------------------------------------------------------------------------------------

/// A wrong shading, nothing is painted
class PDFRasterEmptyShadingSource : public PDFRasterSource
{
public:
    virtual PDFRasterComponents::Mask getComponents() const override { return 0; }
    virtual bool hasShape() const override { return true; }
    virtual bool hasOpacity() const override { return false; }
    virtual bool hasAlpha() const override { return false; }
    virtual QRect getBounds() const override { return QRect(); }

    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(renderer);
        for (int y = 0; y < rows.area.height(); ++y)
        {
            std::fill_n(rows.shape + qsizetype(y) * rows.rowLength, PDFGraphicsKernelMemory::getRowLength(rows.area.width(), sizeof(float)), 0.0f);
        }
    }
};

/// The common part of all types: the clip by /BBox and by the painted area, /Background, the planes
class PDFRasterShadingSource : public PDFRasterSource
{
public:
    /// Everything that the types have in common
    struct Parameters
    {
        std::shared_ptr<const PDFRasterShadingColors> colors;
        std::optional<PDFRasterObjectColorConversion::Tints> background;
        std::vector<PDFRasterGeometryPointer> clips;    ///< In the space of the shading
        QTransform toDevice;                            ///< From the space of the shading
        QRect page;
        bool isShapeFull = true;                        ///< Everything inside of the clips is painted
        size_t inputCount = 0;
    };

    explicit PDFRasterShadingSource(Parameters&& parameters);

    virtual PDFRasterComponents::Mask getComponents() const override { return m_parameters.colors->getConversion().getComponents(); }
    virtual PDFRasterComponents::Mask getPaintedComponents() const override { return getComponents(); }
    virtual bool hasShape() const override { return !m_parameters.background && (m_clips || !m_parameters.isShapeFull); }
    virtual bool hasOpacity() const override { return false; }
    virtual bool hasAlpha() const override { return false; }
    virtual QRect getBounds() const override { return m_parameters.background ? m_parameters.page : m_bounds; }
    virtual bool isMovable() const override { return !m_clips || m_clips->isMovable(m_clip); }
    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const override;

protected:
    /// Pixels to be computed
    struct Tile
    {
        QRect area;
        QPointF offset;                         ///< Rows::offset
        int count = 0;                          ///< Pixels of a row for the kernels, a multiple of 16
        float* shape = nullptr;                 ///< Rows of \p count values: the coverage of the clips, multiplied by the shape of the type; nullptr = 1
        int* indices = nullptr;                 ///< Rows of \p count indices of the colors, 0 = no color
        bool isOneRow = false;                  ///< All rows have the indices of the first one
        PDFRasterShadingColorTable* table = nullptr;
        PDFGraphicsKernelMemory* memory = nullptr;
        PDFTileRenderer* renderer = nullptr;

        /// Is the pixel under a clip not painted?
        bool isEmpty(int x, int y) const { return shape && shape[qsizetype(y) * count + x] == 0.0f; }
        int* getIndices(int y) const { return indices + qsizetype(y) * count; }

        /// Position of the corner of the pixel [x, y] of the tile in the page of the source
        QPointF getPosition(int x, int y) const { return QPointF(area.left() + x - offset.x(), area.top() + y - offset.y()); }
    };

    /// Computes the indices of the colors of the pixels in the area. The shape is initialized.
    virtual void computeTile(Tile& tile) const = 0;

    /// Working memory of \p computeTile in bytes
    virtual qint64 getTileMemorySize(int tileSize) const { Q_UNUSED(tileSize); return 0; }

    void setBounds(const QRect& bounds) { m_bounds = m_bounds.intersected(bounds); }
    const PDFRasterShadingColors& getColors() const { return *m_parameters.colors; }

private:
    Parameters m_parameters;
    std::unique_ptr<const PDFRasterClips> m_clips;
    int m_clip = 0;                             ///< The last one
    QRect m_bounds;
};

PDFRasterShadingSource::PDFRasterShadingSource(Parameters&& parameters) :
    m_parameters(std::move(parameters)),
    m_bounds(m_parameters.page)
{
    if (m_parameters.clips.empty())
    {
        return;
    }

    // Intersected as the clips of the page, so a common edge is counted once
    std::vector<PDFRasterClipNode> nodes(1);
    for (const PDFRasterGeometryPointer& geometry : m_parameters.clips)
    {
        PDFRasterClipNode node;
        node.type = PDFRasterClipNode::Type::Path;
        node.parent = int(nodes.size()) - 1;
        node.path = geometry;
        nodes.push_back(std::move(node));
    }
    m_clip = int(nodes.size()) - 1;
    m_clips = std::make_unique<PDFRasterClips>(nodes, m_parameters.toDevice, m_parameters.page);
    m_bounds = m_clips->getBounds(m_clip).intersected(m_parameters.page);
}

qint64 PDFRasterShadingSource::getMemorySize(int tileSize) const
{
    const qint64 pixelCount = qint64(tileSize) * tileSize;
    const int planeCount = m_clips || !m_parameters.isShapeFull ? 2 : 1;    // The indices and the shape
    constexpr int BLOCK_SIZE = 4096;
    return PDFRasterShadingColorTable::getMemorySize(getColors(), m_parameters.inputCount, pixelCount) + getColors().getConversion().getMemorySize(BLOCK_SIZE) + planeCount * pixelCount * qint64(sizeof(float)) + getTileMemorySize(tileSize);
}

void PDFRasterShadingSource::getRows(const Rows& rows, PDFTileRenderer& renderer) const
{
    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();

    Tile tile;
    tile.area = rows.area;
    tile.offset = rows.offset;
    tile.count = PDFGraphicsKernelMemory::getRowLength(rows.area.width(), sizeof(float));
    tile.memory = &memory;
    tile.renderer = &renderer;
    const size_t pixelCount = size_t(tile.count) * size_t(rows.area.height());

    PDFRasterFill fill = PDFRasterFill::Full;
    float* shape = m_clips || !m_parameters.isShapeFull ? memory.takeFloats(pixelCount) : nullptr;
    if (m_clips)
    {
        PDFRasterPlane plane;
        plane.data = shape;
        plane.rowLength = tile.count;
        plane.area = rows.area;
        const bool isMoved = rows.offset.x() != 0.0 || rows.offset.y() != 0.0;
        fill = isMoved ? m_clips->getCoverage(m_clip, plane, rows.offset, renderer.getWorkspace()) : m_clips->getCoverage(m_clip, plane, renderer.getWorkspace());
    }
    if (shape && fill != PDFRasterFill::Partial)
    {
        kernel.fill(shape, fill == PDFRasterFill::Full ? 1.0f : 0.0f, int(pixelCount));
    }
    tile.shape = fill != PDFRasterFill::Full || !m_parameters.isShapeFull ? shape : nullptr;

    // The colors, each one once
    tile.indices = memory.takeIntegers(pixelCount);
    PDFRasterShadingColorTable table(getColors(), m_parameters.inputCount, rows.colors, pixelCount, memory);
    tile.table = &table;
    if (fill == PDFRasterFill::Empty)
    {
        std::fill_n(tile.indices, pixelCount, 0);
    }
    else
    {
        computeTile(tile);
        table.finish();
    }

    const bool isBackgroundMixed = m_parameters.background && shape;
    for (int component = 0; component < PDFRasterComponents::MAXIMUM; ++component)
    {
        if (!rows.colors[component])
        {
            continue;
        }

        const float background = m_parameters.background ? (*m_parameters.background)[size_t(component)] : 0.0f;
        for (int y = 0; y < rows.area.height(); ++y)
        {
            float* row = rows.colors[component] + qsizetype(y) * rows.rowLength;
            kernel.gather(row, table.getTints(component), tile.getIndices(tile.isOneRow ? 0 : y), tile.count);
            if (isBackgroundMixed && tile.shape)
            {
                // The shading knocks out the background by its shape (11.6.7): color = shape * color + (1 - shape) * background
                const PDFGraphicsKernelMemory::Mark rowMark = memory.getMark();
                float* color = memory.takeFloats(size_t(tile.count));
                const float* shapeRow = tile.shape + qsizetype(y) * tile.count;
                kernel.multiply(color, row, shapeRow, tile.count);
                kernel.overConstant(row, color, shapeRow, background, tile.count);
                memory.release(rowMark);
            }
        }
    }

    if (rows.shape)
    {
        for (int y = 0; y < rows.area.height(); ++y)
        {
            float* row = rows.shape + qsizetype(y) * rows.rowLength;
            if (tile.shape)
            {
                kernel.scale(row, tile.shape + qsizetype(y) * tile.count, 1.0f, tile.count);
            }
            else
            {
                kernel.fill(row, 1.0f, tile.count);
            }
        }
    }
    memory.release(mark);
}

/// Type 1: a function of two variables (8.7.4.5.2)
class PDFRasterFunctionShadingSource : public PDFRasterShadingSource
{
public:
    /// \param toDomain From the pixels to the space of the domain
    explicit PDFRasterFunctionShadingSource(Parameters&& parameters, const PDFRasterShadingTransform& toDomain, const QRectF& domain) :
        PDFRasterShadingSource(std::move(parameters)),
        m_toDomain(toDomain),
        m_domain(domain)
    {

    }

protected:
    virtual void computeTile(Tile& tile) const override
    {
        for (int y = 0; y < tile.area.height(); ++y)
        {
            int* indices = tile.getIndices(y);
            for (int x = 0; x < tile.count; ++x)
            {
                if (tile.isEmpty(x, y))
                {
                    indices[x] = 0;
                    continue;
                }

                // The center of a pixel on the edge can be out of the domain
                const QPointF position = tile.getPosition(x, y);
                const QPointF point = m_toDomain.map(position.x() + 0.5, position.y() + 0.5);
                indices[x] = tile.table->addInputs(std::clamp(point.x(), m_domain.left(), m_domain.right()), std::clamp(point.y(), m_domain.top(), m_domain.bottom()));
            }
        }
    }

private:
    PDFRasterShadingTransform m_toDomain;
    QRectF m_domain;
};

/// Types 2 and 3: a function of the parameter of the geometry (8.7.4.5.3, 8.7.4.5.4)
class PDFRasterParameterShadingSource : public PDFRasterShadingSource
{
public:
    /// \param toShading From the pixels to the space of the shading
    explicit PDFRasterParameterShadingSource(Parameters&& parameters, const PDFRasterShadingTransform& toShading, const PDFSingleDimensionShading& shading) :
        PDFRasterShadingSource(std::move(parameters)),
        m_toShading(toShading),
        m_geometry(shading.getGeometry()),
        m_domainStart(shading.getDomainStart()),
        m_domainEnd(shading.getDomainEnd())
    {
        if (!m_geometry.isRadial())
        {
            // The parameter is a linear function of the pixel
            const QPointF axis = m_geometry.getAxis();
            const QPointF start = m_geometry.getCenter(0.0);
            const PDFReal lengthSquared = axis.x() * axis.x() + axis.y() * axis.y();
            m_parameterX = (toShading.m11 * axis.x() + toShading.m12 * axis.y()) / lengthSquared;
            m_parameterY = (toShading.m21 * axis.x() + toShading.m22 * axis.y()) / lengthSquared;
            m_parameter = ((toShading.dx - start.x()) * axis.x() + (toShading.dy - start.y()) * axis.y()) / lengthSquared;
        }
    }

protected:
    virtual void computeTile(Tile& tile) const override
    {
        if (m_geometry.isRadial())
        {
            computeRadial(tile);
        }
        else
        {
            computeAxial(tile);
        }
    }

private:
    /// Input of the functions, exactly the ends of the domain for the parameters 0 and 1
    PDFReal getInput(PDFReal parameter) const { return m_domainStart * (1.0 - parameter) + m_domainEnd * parameter; }

    void computeAxial(Tile& tile) const
    {
        // An axis parallel to the rows: they are all the same; one parallel to the columns: a row has one color
        const bool isOneRow = m_parameterY == 0.0;
        const bool isOneColumn = m_parameterX == 0.0;
        tile.isOneRow = isOneRow;
        const int rowCount = isOneRow ? 1 : tile.area.height();
        for (int y = 0; y < rowCount; ++y)
        {
            int* indices = tile.getIndices(y);
            const PDFReal rowParameter = m_parameter + (tile.getPosition(0, y).y() + 0.5) * m_parameterY;
            if (isOneColumn)
            {
                std::fill_n(indices, tile.count, tile.table->addInput(getInput(limit(rowParameter))));
                continue;
            }
            for (int x = 0; x < tile.count; ++x)
            {
                // The rows are the same only without the shape
                const bool isEmpty = !isOneRow && tile.isEmpty(x, y);
                indices[x] = isEmpty ? 0 : tile.table->addInput(getInput(limit(rowParameter + (tile.getPosition(x, y).x() + 0.5) * m_parameterX)));
            }
        }
    }

    void computeRadial(Tile& tile) const
    {
        for (int y = 0; y < tile.area.height(); ++y)
        {
            int* indices = tile.getIndices(y);
            for (int x = 0; x < tile.count; ++x)
            {
                if (tile.isEmpty(x, y))
                {
                    indices[x] = 0;
                    continue;
                }

                const QPointF position = tile.getPosition(x, y);
                PDFReal parameter = m_geometry.getParameter(m_toShading.map(position.x() + 0.5, position.y() + 0.5));
                if (!PDFShadingGeometry::isPainted(parameter))
                {
                    parameter = getParameterOnEdge(position);
                }
                if (!PDFShadingGeometry::isPainted(parameter))
                {
                    // Only a corner without any painted point
                    indices[x] = 0;
                    if (tile.shape)
                    {
                        tile.shape[qsizetype(y) * tile.count + x] = 0.0f;
                    }
                    continue;
                }
                indices[x] = tile.table->addInput(getInput(parameter));
            }
        }
    }

    /// Returns the parameter of the painted point that is the nearest one to the center of a pixel, whose center is not painted
    PDFReal getParameterOnEdge(const QPointF& position) const
    {
        constexpr int COUNT = 8;
        PDFReal result = PDFShadingGeometry::NOT_PAINTED;
        PDFReal nearest = std::numeric_limits<PDFReal>::infinity();
        for (int i = 0; i < COUNT * COUNT; ++i)
        {
            const PDFReal sampleX = (i % COUNT + 0.5) / COUNT;
            const PDFReal sampleY = (i / COUNT + 0.5) / COUNT;
            const PDFReal distance = (sampleX - 0.5) * (sampleX - 0.5) + (sampleY - 0.5) * (sampleY - 0.5);
            const PDFReal parameter = distance < nearest ? m_geometry.getParameter(m_toShading.map(position.x() + sampleX, position.y() + sampleY)) : PDFShadingGeometry::NOT_PAINTED;
            if (PDFShadingGeometry::isPainted(parameter))
            {
                nearest = distance;
                result = parameter;
            }
        }
        return result;
    }

    /// Behind the ends, there is the color of the end: of an extended shading, or on the smooth edge of the others
    static PDFReal limit(PDFReal parameter) { return parameter > 0.0 ? std::min(parameter, 1.0) : 0.0; }

    PDFRasterShadingTransform m_toShading;
    PDFShadingGeometry m_geometry;
    PDFReal m_domainStart;
    PDFReal m_domainEnd;
    PDFReal m_parameter = 0.0;      ///< Axial: in the corner of the page
    PDFReal m_parameterX = 0.0;     ///< Its change by one pixel
    PDFReal m_parameterY = 0.0;
};

/// Types 4 to 7: a mesh (8.7.4.5.5 - 8.7.4.5.8)
class PDFRasterMeshShadingSource : public PDFRasterShadingSource
{
public:
    explicit PDFRasterMeshShadingSource(Parameters&& parameters, std::unique_ptr<const PDFRasterShadingMesh> mesh) :
        PDFRasterShadingSource(std::move(parameters)),
        m_mesh(std::move(mesh))
    {
        setBounds(m_mesh->getBounds());
    }

    virtual qint64 getWork(const QRect& bounds) const override { return m_mesh->getWork(bounds); }

protected:
    virtual qint64 getTileMemorySize(int tileSize) const override
    {
        // The items, both parameters, the samples and the marks, and two values for each row
        return (6 * qint64(tileSize) * tileSize + 2 * tileSize) * qint64(sizeof(float));
    }

    virtual void computeTile(Tile& tile) const override
    {
        PDFGraphicsKernelMemory& memory = *tile.memory;
        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        const size_t pixelCount = size_t(tile.count) * size_t(tile.area.height());
        PDFRasterShadingMesh::Pixels pixels;
        pixels.area = tile.area;
        pixels.offset = tile.offset;
        pixels.rowLength = tile.count;
        pixels.items = memory.takeIntegers(pixelCount);
        pixels.u = memory.takeFloats(pixelCount);
        pixels.v = memory.takeFloats(pixelCount);
        pixels.samples = reinterpret_cast<quint64*>(memory.takeIntegers(2 * pixelCount));
        pixels.marks = memory.takeIntegers(pixelCount);
        pixels.rows = memory.takeIntegers(2 * size_t(tile.area.height()));
        pixels.renderer = tile.renderer;
        m_mesh->draw(pixels);

        // An item of one color has the same index in more pixels one after another
        const bool hasFunction = getColors().hasFunction();
        int lastItem = PDFRasterShadingMesh::Pixels::NOTHING;
        int lastIndex = 0;
        for (int y = 0; y < tile.area.height(); ++y)
        {
            const qsizetype offset = qsizetype(y) * tile.count;
            int* indices = tile.getIndices(y);
            for (int x = 0; x < tile.count; ++x)
            {
                const qsizetype pixel = offset + x;
                const int item = x < tile.area.width() ? pixels.items[pixel] : PDFRasterShadingMesh::Pixels::NOTHING;
                const bool isPainted = item != PDFRasterShadingMesh::Pixels::NOTHING && tile.shape[pixel] > 0.0f;
                tile.shape[pixel] = isPainted ? tile.shape[pixel] * float(std::popcount(pixels.samples[pixel])) / 64.0f : 0.0f;
                if (!isPainted)
                {
                    indices[x] = 0;
                    continue;
                }

                if (item != lastItem || !m_mesh->isConstant(item))
                {
                    if (hasFunction)
                    {
                        float input = 0.0f;
                        m_mesh->getColor(item, pixels.u[pixel], pixels.v[pixel], &input);
                        lastIndex = tile.table->addInput(input);
                    }
                    else
                    {
                        float* color = tile.table->addColor(lastIndex);
                        m_mesh->getColor(item, pixels.u[pixel], pixels.v[pixel], color);
                    }
                    lastItem = item;
                }
                indices[x] = lastIndex;
            }
        }
        memory.release(mark);
    }

private:
    std::unique_ptr<const PDFRasterShadingMesh> m_mesh;
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterShadingFactory
// ---------------------------------------------------------------------------------------------------------------------

/// Creates the source of one shading
class PDFRasterShadingSourceBuilder
{
public:
    explicit PDFRasterShadingSourceBuilder(const PDFRasterSourceFactory::Request& request, const PDFRasterShadingLimits& limits) :
        m_request(request),
        m_limits(limits)
    {

    }

    std::shared_ptr<const PDFRasterSource> create();

private:
    using Parameters = PDFRasterShadingSource::Parameters;

    /// The shading is wrong, or over the limits
    std::shared_ptr<const PDFRasterSource> createEmpty(const QString& message) const
    {
        m_request.reportError(RenderErrorType::Error, message);
        return std::make_shared<PDFRasterEmptyShadingSource>();
    }

    /// Nothing is painted, or only the background
    std::shared_ptr<const PDFRasterSource> createBackground(Parameters&& parameters) const;

    std::shared_ptr<const PDFRasterSource> createFunctionShading(const PDFFunctionShading& shading, Parameters&& parameters) const;
    std::shared_ptr<const PDFRasterSource> createParameterShading(const PDFSingleDimensionShading& shading, Parameters&& parameters) const;
    std::shared_ptr<const PDFRasterSource> createMeshShading(const PDFType4567Shading& shading, Parameters&& parameters) const;

    /// Returns the data of a mesh, nullptr if they need more than the rest of the budget
    std::shared_ptr<const PDFShadingMeshData> getMeshData(const PDFType4567Shading& shading, qint64 maximumCost) const;

    /// Corners of the page in another space
    std::array<QPointF, 4> getPageCorners(const PDFRasterShadingTransform& transform) const
    {
        const QSizeF size = m_request.settings->size;
        return { transform.map(0.0, 0.0), transform.map(size.width(), 0.0), transform.map(size.width(), size.height()), transform.map(0.0, size.height()) };
    }

    static bool isInside(const std::array<QPointF, 4>& points, const QRectF& rect)
    {
        return std::all_of(points.cbegin(), points.cend(), [&rect](const QPointF& point) { return point.x() >= rect.left() && point.x() <= rect.right() && point.y() >= rect.top() && point.y() <= rect.bottom(); });
    }

    const PDFRasterSourceFactory::Request& m_request;
    const PDFRasterShadingLimits& m_limits;
    QTransform m_toDevice;                      ///< From the space of the shading
    PDFRasterShadingTransform m_toShading;      ///< Back
};

std::shared_ptr<const PDFRasterSource> PDFRasterShadingSourceBuilder::create()
{
    const PDFRasterItem& item = *m_request.item;
    const int index = (m_request.isStroke ? item.strokePaint : item.fill).pattern;
    const std::vector<PDFRasterShading>& shadings = m_request.scene->shadings;
    const PDFShadingPattern* pattern = index >= 0 && size_t(index) < shadings.size() && shadings[size_t(index)].pattern ? shadings[size_t(index)].pattern->getShadingPattern() : nullptr;
    if (!pattern || !pattern->getColorSpace())
    {
        return createEmpty(PDFTranslationContext::tr("The shading of an object is not valid."));
    }

    const PDFRasterShading& shading = shadings[size_t(index)];
    m_toDevice = shading.matrix * m_request.settings->toDevice;
    const std::optional<PDFRasterShadingTransform> toShading = PDFRasterShadingTransform(m_toDevice).getInverse();
    if (!toShading)
    {
        // The whole shading is a line or a point
        return std::make_shared<PDFRasterEmptyShadingSource>();
    }
    m_toShading = *toShading;

    const ShadingType type = pattern->getShadingType();
    const std::vector<PDFFunctionPtr>* functions = nullptr;
    Parameters parameters;
    switch (type)
    {
        case ShadingType::Function:
            functions = &static_cast<const PDFFunctionShading*>(pattern)->getFunctions();
            parameters.inputCount = 2;
            break;

        case ShadingType::Axial:
        case ShadingType::Radial:
            functions = &static_cast<const PDFSingleDimensionShading*>(pattern)->getFunctions();
            parameters.inputCount = 1;
            break;

        default:
            functions = &static_cast<const PDFType4567Shading*>(pattern)->getFunctions();
            parameters.inputCount = functions->empty() ? 0 : 1;
            break;
    }

    const std::shared_ptr<const PDFRasterShadingColors> colors = std::make_shared<PDFRasterShadingColors>(pattern->getColorSpacePtr(), *functions, parameters.inputCount, m_request.groupColors, PDFRasterConversionMode(shading.renderingIntent, shading.blackPointCompensation));
    if (!colors->isValid() || (parameters.inputCount > 0 && functions->empty()))
    {
        return createEmpty(PDFTranslationContext::tr("The function of a shading has a wrong number of inputs or outputs."));
    }
    if (!colors->isApplicable())
    {
        // It is painted, the function can fail only for some inputs
        m_request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The function of a shading has an error."));
    }
    if (!colors->getConversion().isPainted())
    {
        return std::make_shared<PDFRasterEmptyShadingSource>();
    }
    parameters.colors = colors;
    parameters.toDevice = m_toDevice;
    parameters.page = QRect(QPoint(0, 0), m_request.settings->size);

    const PDFColor& background = pattern->getOriginalBackgroundColor();
    if (!shading.isOperator && background.size() == colors->getComponentCount())
    {
        // A background with another number of components is refused, when the pattern is read
        std::array<PDFColorComponent, PDFColor::MAXIMUM_SIZE> components = { };
        for (size_t i = 0; i < background.size(); ++i)
        {
            components[i] = background[i];
        }
        colors->limitColors(components.data(), 1);
        parameters.background = colors->getConversion().getTints(components.data());
    }

    // One without an area clips everything
    const QRectF& boundingBox = pattern->getBoundingBox();
    if (pattern->hasBoundingBox() && !isInside(getPageCorners(m_toShading), boundingBox))
    {
        parameters.clips.push_back(PDFRasterShadingRegion::createPolygon({ boundingBox.topLeft(), boundingBox.topRight(), boundingBox.bottomRight(), boundingBox.bottomLeft() }));
    }

    switch (type)
    {
        case ShadingType::Function:
            return createFunctionShading(*static_cast<const PDFFunctionShading*>(pattern), std::move(parameters));

        case ShadingType::Axial:
        case ShadingType::Radial:
            return createParameterShading(*static_cast<const PDFSingleDimensionShading*>(pattern), std::move(parameters));

        default:
            return createMeshShading(*static_cast<const PDFType4567Shading*>(pattern), std::move(parameters));
    }
}

std::shared_ptr<const PDFRasterSource> PDFRasterShadingSourceBuilder::createBackground(Parameters&& parameters) const
{
    if (!parameters.background)
    {
        return std::make_shared<PDFRasterEmptyShadingSource>();
    }

    // A mesh without any triangle
    parameters.clips.clear();
    parameters.isShapeFull = false;
    std::unique_ptr<const PDFRasterShadingMesh> mesh = std::make_unique<PDFRasterShadingMesh>(std::make_shared<PDFShadingMeshData>(), QTransform(), parameters.page, m_request.settings->tileSize, m_limits, 0, nullptr);
    return std::make_shared<PDFRasterMeshShadingSource>(std::move(parameters), std::move(mesh));
}

std::shared_ptr<const PDFRasterSource> PDFRasterShadingSourceBuilder::createFunctionShading(const PDFFunctionShading& shading, Parameters&& parameters) const
{
    const QTransform& matrix = shading.getDomainToTargetTransform();
    const std::optional<PDFRasterShadingTransform> toDomain = PDFRasterShadingTransform(matrix * m_toDevice).getInverse();
    const QRectF& domain = shading.getDomain();
    if (!toDomain || !std::isfinite(domain.left() + domain.right() + domain.top() + domain.bottom()))
    {
        return createBackground(std::move(parameters));
    }

    if (!isInside(getPageCorners(*toDomain), domain))
    {
        const PDFRasterShadingTransform toTarget(matrix);
        parameters.clips.push_back(PDFRasterShadingRegion::createPolygon({ toTarget.map(domain.left(), domain.top()), toTarget.map(domain.right(), domain.top()), toTarget.map(domain.right(), domain.bottom()), toTarget.map(domain.left(), domain.bottom()) }));
    }
    return std::make_shared<PDFRasterFunctionShadingSource>(std::move(parameters), *toDomain, domain);
}

std::shared_ptr<const PDFRasterSource> PDFRasterShadingSourceBuilder::createParameterShading(const PDFSingleDimensionShading& shading, Parameters&& parameters) const
{
    const PDFShadingGeometry geometry = shading.getGeometry();
    if (geometry.isEmpty() || !std::isfinite(shading.getDomainStart()) || !std::isfinite(shading.getDomainEnd()))
    {
        return createBackground(std::move(parameters));
    }

    // Farther than the whole page from both ends
    const std::array<QPointF, 4> corners = getPageCorners(m_toShading);
    const QPointF start = geometry.getCenter(0.0);
    const QPointF end = geometry.getCenter(1.0);
    PDFReal distance = std::hypot(end.x() - start.x(), end.y() - start.y()) + geometry.getRadius(0.0) + geometry.getRadius(1.0);
    for (const QPointF& corner : corners)
    {
        distance = std::max(distance, std::hypot(corner.x() - start.x(), corner.y() - start.y()));
    }
    distance *= 4.0;

    if (geometry.isRadial())
    {
        if (PDFRasterGeometryPointer region = PDFRasterShadingRegion::createRadial(geometry, shading.isExtendStart(), shading.isExtendEnd(), distance))
        {
            parameters.clips.push_back(std::move(region));
        }
    }
    else
    {
        // Is the whole page between the ends?
        if (!std::all_of(corners.cbegin(), corners.cend(), [&geometry](const QPointF& corner) { return PDFShadingGeometry::isPainted(geometry.getParameter(corner)); }))
        {
            parameters.clips.push_back(PDFRasterShadingRegion::createAxial(geometry, shading.isExtendStart(), shading.isExtendEnd(), distance));
        }
    }
    return std::make_shared<PDFRasterParameterShadingSource>(std::move(parameters), m_toShading, shading);
}

std::shared_ptr<const PDFRasterSource> PDFRasterShadingSourceBuilder::createMeshShading(const PDFType4567Shading& shading, Parameters&& parameters) const
{
    // The page has to have objects for the rest of its content too, as for the cells of a tiling pattern
    using State = PDFRasterShadingMesh::State;
    const PDFRasterDrawListSettings& settings = *m_request.settings;
    PDFRasterPreparation& preparation = *m_request.nesting.preparation;
    const auto getMaximumCost = [&]() { return (settings.maximumElementCount - preparation.elementCount) / 2; };
    const std::shared_ptr<const PDFShadingMeshData> data = getMeshData(shading, getMaximumCost());
    if (PDFOperationControl::isOperationCanceled(settings.operationControl))
    {
        return nullptr;
    }
    std::unique_ptr<const PDFRasterShadingMesh> mesh;
    if (data)
    {
        mesh = std::make_unique<PDFRasterShadingMesh>(data, m_toDevice, parameters.page, settings.tileSize, m_limits, getMaximumCost(), settings.operationControl);
        preparation.elementCount += mesh->getPreparationCost();
    }
    if (mesh && mesh->getState() == State::Canceled)
    {
        return nullptr;
    }
    if (!mesh || mesh->getState() == State::Refused)
    {
        return createEmpty(PDFTranslationContext::tr("A mesh shading is too complex, it is not painted."));
    }

    if (!data->isComplete)
    {
        m_request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The data of a mesh shading are wrong, a part of them is not painted."));
    }
    if (mesh->getState() == State::Simplified)
    {
        m_request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("A mesh shading is too complex, it is simplified."));
    }
    if (mesh->getBounds().isEmpty())
    {
        return createBackground(std::move(parameters));
    }

    parameters.isShapeFull = false;
    return std::make_shared<PDFRasterMeshShadingSource>(std::move(parameters), std::move(mesh));
}

std::shared_ptr<const PDFShadingMeshData> PDFRasterShadingSourceBuilder::getMeshData(const PDFType4567Shading& shading, qint64 maximumCost) const
{
    PDFRasterPreparation& preparation = *m_request.nesting.preparation;
    const QByteArray key = shading.getDataKey();
    if (const auto it = preparation.meshes.find(key); it != preparation.meshes.end())
    {
        return it->second;
    }

    // At least the points have to fit into the budget
    const ShadingType type = shading.getShadingType();
    const bool isPatchMesh = type == ShadingType::CoonsPatchMesh || type == ShadingType::TensorProductPatchMesh;
    const qint64 pointSize = qint64(sizeof(QPointF)) * (isPatchMesh ? qint64(PDFShadingMeshData::PATCH_POINT_COUNT) : 1);
    const size_t affordableCount = size_t(std::max<qint64>(maximumCost, 0) * PDFRasterShadingMesh::BYTES_OF_ELEMENT / pointSize);
    PDFShadingMeshData data = shading.readMeshData(std::min(isPatchMesh ? m_limits.patchCount : m_limits.vertexCount, affordableCount), m_request.settings->operationControl);
    const qint64 cost = qint64(data.getMemorySize()) / PDFRasterShadingMesh::BYTES_OF_ELEMENT;
    if (data.isLimited || data.isCanceled || cost > maximumCost)
    {
        return nullptr;
    }

    preparation.elementCount += cost;
    return preparation.meshes.emplace(key, std::make_shared<const PDFShadingMeshData>(std::move(data))).first->second;
}

std::shared_ptr<const PDFRasterSource> PDFRasterShadingFactory::createSource(const PDFRasterSourceFactory::Request& request)
{
    return createSource(request, PDFRasterShadingLimits());
}

std::shared_ptr<const PDFRasterSource> PDFRasterShadingFactory::createSource(const PDFRasterSourceFactory::Request& request, const PDFRasterShadingLimits& limits)
{
    return PDFRasterShadingSourceBuilder(request, limits).create();
}

}   // namespace pdf
