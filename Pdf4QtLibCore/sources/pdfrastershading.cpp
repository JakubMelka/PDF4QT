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
#include <mutex>
#include <optional>
#include <tuple>
#include <utility>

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
        // The circles grow over everything. Without the extension of the smaller end, the area inside of it is left; an extended one has the zero radius.
        const std::optional<Circle>& smaller = start ? start : end;
        if (smaller->radius == 0.0)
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
    // of the full one. For nearly touching ones it is nearly so, the lines have to be the exact ones: PDFShadingGeometry paints up to them.
    const Circle& first = start ? *start : *end;
    const PDFReal direction = start ? 1.0 : -1.0;
    const PDFReal angle = std::acos(std::clamp(-direction * difference / length, -1.0, 1.0));
    const PDFReal firstAngle = start ? axisAngle : axisAngle + PI;
    const PDFReal reach = distance + std::hypot(first.center.x() - geometry.getCenter(0.0).x(), first.center.y() - geometry.getCenter(0.0).y());
    const QPointF along = getDirection(firstAngle) * reach;
    const QPointF upperLine = getDirection(firstAngle + angle - 0.5 * PI) * reach;
    const QPointF lowerLine = getDirection(firstAngle - angle + 0.5 * PI) * reach;
    if (isTangent)
    {
        // All the next circles are around the first one, nothing is painted inside of it
        addCircle(region, first);
    }
    addArc(region, first, firstAngle + angle, firstAngle - angle + 2.0 * PI, true);
    const QPointF upper = first.center + first.radius * getDirection(firstAngle + angle);
    const QPointF lower = first.center + first.radius * getDirection(firstAngle - angle);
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

    /// Input of the functions for a parameter from 0 to 1, exactly the ends of the domain for 0 and 1
    static PDFReal getInput(PDFReal start, PDFReal end, PDFReal parameter) { return start * (1.0 - parameter) + end * parameter; }

    const PDFRasterObjectColorConversion& getConversion() const { return m_conversion; }
    const std::vector<PDFFunctionPtr>& getFunctions() const { return m_functions; }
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

private:
    std::vector<PDFFunctionPtr> m_functions;
    size_t m_inputCount;
    size_t m_componentCount;
    PDFRasterObjectColorConversion m_conversion;    ///< It limits the colors to the ranges of the components (Table 77)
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
//  PDFRasterShadingInterpolation
// ---------------------------------------------------------------------------------------------------------------------

/// Tints of an axial or radial shading interpolated between exact ones (ISO 32000-2, 10.7.3). The color depends only on the parameter from 0 to 1, but the
/// functions, the tint transformation and the conversion are much more expensive than the rest of a pixel.
///
/// The parameter is divided into cells and each cell into 16 parts of the same size. The tints in the ends of the parts (nodes) are exact, in a part they
/// are linear. A cell is computed when the first pixel needs it, from the shading only, so it does not matter which pixel, tile or thread asks.
///
/// **The error** is tested in three points of a part against the exact tints. The tolerance is a half of the largest allowed error 1 / 1024. The other half is
/// for the bends between two tested points, whose size is estimated from the change of the slope around them. In a part with a larger error the caller has to
/// compute the colors exactly. That is also a part with a jump known from the function (a bound of a stitching function), a part of a cell where a function
/// fails, and one whose tints are not numbers. The places where a known function only bends (the samples of a sampled function) are tested too.
///
/// **What is not guaranteed:** a PostScript function and a tint transformation can have a peak or a pair of jumps between two tested points, that is in
/// 1 / 16 of a cell: a half of a pixel at most to the length of 2048 pixels, about one pixel at 3000 to 4096 pixels, more in a longer shading. It is not seen then. A single jump is seen, if it is larger than the allowed error.
class PDFRasterShadingInterpolation
{
public:
    static constexpr int PART_COUNT = 16;

    /// \param colors Colors with functions of one variable
    /// \param start Input of the functions for the parameter 0
    /// \param end Input of the functions for the parameter 1
    /// \param cellCount Result of getCellCount
    /// \param firstCell First cell with the parameters of the objects
    /// \param tableCellCount Number of the cells with the parameters of the objects. The other ones have no tables, their colors are exact.
    explicit PDFRasterShadingInterpolation(std::shared_ptr<const PDFRasterShadingColors> colors, PDFReal start, PDFReal end, int cellCount, int firstCell, int tableCellCount);

    /// Number of the colors computed for a cell of a smooth shading
    static constexpr int getCellColorCount() { return PART_COUNT + 1; }

    /// Returns the number of the cells for the length in pixels, in which the parameter goes from 0 to 1. A cell has four to eight pixels.
    static int getCellCount(PDFReal length)
    {
        constexpr int MINIMUM = 4;
        constexpr int MAXIMUM = 256;
        constexpr PDFReal CELL_LENGTH = 8.0;
        int count = MINIMUM;
        while (count < MAXIMUM && count * CELL_LENGTH < length)
        {
            count *= 2;
        }
        return count;
    }

    /// Size of the memory in bytes
    static qint64 getMemorySize(const PDFRasterShadingColors& colors, int cellCount)
    {
        return qint64(getTableSize(cellCount)) * std::popcount(colors.getConversion().getComponents()) * qint64(sizeof(float)) + cellCount * qint64(sizeof(Cell));
    }

    /// Size of the memory in bytes taken from the memory of the renderer to compute a cell, without that of the conversion
    static qint64 getWorkingMemorySize(const PDFRasterShadingColors& colors)
    {
        return qint64(MAXIMUM_BATCH) * qint64(colors.getComponentCount() + size_t(std::popcount(colors.getConversion().getComponents()))) * qint64(sizeof(float));
    }

    /// Finds the positions of the parameters of one tile
    class Cursor
    {
    public:
        explicit Cursor(const PDFRasterShadingInterpolation& interpolation, PDFGraphicsKernelMemory& memory) :
            m_interpolation(interpolation),
            m_memory(memory),
            m_partCount(interpolation.m_partCount)
        {

        }

        /// Returns the position in the tables, or a negative number, if the color has to be computed exactly
        /// \param parameter From 0 to 1
        float getPosition(PDFReal parameter)
        {
            const PDFReal position = parameter * m_partCount;
            const int part = std::min(int(position), m_partCount - 1);
            const int cell = part / PART_COUNT;
            if (cell != m_cell)
            {
                m_cell = cell;
                m_exactParts = m_interpolation.getExactParts(cell, m_memory);
                m_difference = PDFReal(getTableOffset(cell - m_interpolation.m_firstCell) - cell * PART_COUNT);
            }

            // The tables have under 2^13 values, so a float has at least 2^-11 of a part
            return (m_exactParts >> (part - cell * PART_COUNT)) & 1 ? -1.0f : float(position + m_difference);
        }

    private:
        const PDFRasterShadingInterpolation& m_interpolation;
        PDFGraphicsKernelMemory& m_memory;
        int m_partCount;
        int m_cell = -1;
        quint32 m_exactParts = 0;
        PDFReal m_difference = 0.0;
    };

    /// Returns the table of a component for PDFGraphicsKernelTable::interpolate. The position 0 has the tint 0.
    const float* getTable(int component) const { return m_tables[size_t(component)]; }

private:
    /// Colors computed at once
    static constexpr int MAXIMUM_BATCH = 64;

    /// The tests of the error in a part
    static constexpr int TEST_COUNT = 3;

    static constexpr float TOLERANCE = 1.0f / 2048.0f;

    using Tints = std::array<float, PDFRasterComponents::MAXIMUM>;

    /// The nodes of a cell, and the last one once more: the kernel reads the next value too
    static constexpr int CELL_SIZE = PART_COUNT + 2;
    static constexpr int FIRST_OFFSET = 2;

    using Values = std::array<Tints, MAXIMUM_BATCH>;

    static constexpr quint32 ALL_PARTS = (quint32(1) << PART_COUNT) - 1;

    struct Cell
    {
        std::once_flag flag;
        quint32 exactParts = 0;     ///< A bit for each part with the exact colors
    };

    /// \param cell From the first one with a table
    static constexpr int getTableOffset(int cell) { return FIRST_OFFSET + cell * CELL_SIZE; }
    static constexpr size_t getTableSize(int cellCount) { return size_t(getTableOffset(cellCount)); }

    /// Returns the parts of the cell that have to be computed exactly. The cell is computed by the first call.
    quint32 getExactParts(int cell, PDFGraphicsKernelMemory& memory) const
    {
        const int index = cell - m_firstCell;
        if (index < 0 || index >= m_tableCellCount)
        {
            return ALL_PARTS;
        }
        std::call_once(m_cells[size_t(index)].flag, [&]() { m_cells[size_t(index)].exactParts = computeCell(cell, memory); });
        return m_cells[size_t(index)].exactParts;
    }

    quint32 computeCell(int cell, PDFGraphicsKernelMemory& memory) const;

    /// Computes the exact tints of the parameters (at most MAXIMUM_BATCH ones)
    /// \returns false, if a function failed
    bool computeTints(const PDFReal* parameters, int count, Values& tints, PDFGraphicsKernelMemory& memory) const;

    /// Adds the known places in the space of the parameter, where the functions jump or bend
    void addBreakPoints();

    std::shared_ptr<const PDFRasterShadingColors> m_colors;
    PDFReal m_start;
    PDFReal m_end;
    int m_partCount;
    int m_firstCell;
    int m_tableCellCount;
    std::vector<int> m_components;                                  ///< Used planes
    std::vector<PDFFunction::BreakPoint> m_breakPoints;             ///< Sorted
    std::array<float*, PDFRasterComponents::MAXIMUM> m_tables = { };
    std::unique_ptr<float[]> m_values;                              ///< The tables, a cell is written only by the thread that computes it
    std::unique_ptr<Cell[]> m_cells;
};

PDFRasterShadingInterpolation::PDFRasterShadingInterpolation(std::shared_ptr<const PDFRasterShadingColors> colors, PDFReal start, PDFReal end, int cellCount, int firstCell, int tableCellCount) :
    m_colors(std::move(colors)),
    m_start(start),
    m_end(end),
    m_partCount(cellCount * PART_COUNT),
    m_firstCell(firstCell),
    m_tableCellCount(tableCellCount),
    m_cells(std::make_unique<Cell[]>(size_t(tableCellCount)))
{
    const PDFRasterComponents::Mask components = m_colors->getConversion().getComponents();
    const size_t tableSize = getTableSize(tableCellCount);
    m_values = std::make_unique_for_overwrite<float[]>(tableSize * size_t(std::popcount(components)));
    for (int component = 0; component < PDFRasterComponents::MAXIMUM; ++component)
    {
        if ((components >> component) & 1)
        {
            float* table = m_values.get() + m_components.size() * tableSize;
            std::fill_n(table, FIRST_OFFSET, 0.0f);
            m_tables[size_t(component)] = table;
            m_components.push_back(component);
        }
    }
    addBreakPoints();
}

void PDFRasterShadingInterpolation::addBreakPoints()
{
    constexpr size_t MAXIMUM_COUNT = 4096;
    const PDFReal minimum = std::min(m_start, m_end);
    const PDFReal maximum = std::max(m_start, m_end);
    for (const PDFFunctionPtr& function : m_colors->getFunctions())
    {
        std::vector<PDFFunction::BreakPoint> breakPoints;
        if (!function->addBreakPoints(minimum, maximum, MAXIMUM_COUNT, breakPoints))
        {
            // Not all of them are known, at least the bounds are
            if (const PDFStitchingFunction* stitchingFunction = dynamic_cast<const PDFStitchingFunction*>(function.get()))
            {
                for (const PDFReal bound : stitchingFunction->getBounds())
                {
                    breakPoints.push_back({ bound, true });
                }
            }
        }
        m_breakPoints.insert(m_breakPoints.end(), breakPoints.cbegin(), breakPoints.cend());
    }
    for (PDFFunction::BreakPoint& breakPoint : m_breakPoints)
    {
        breakPoint.x = (breakPoint.x - m_start) / (m_end - m_start);
    }
    std::sort(m_breakPoints.begin(), m_breakPoints.end(), [](const PDFFunction::BreakPoint& first, const PDFFunction::BreakPoint& second) { return first.x < second.x; });
}

bool PDFRasterShadingInterpolation::computeTints(const PDFReal* parameters, int count, Values& tints, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    std::array<PDFReal, MAXIMUM_BATCH> inputs = { };
    for (int i = 0; i < MAXIMUM_BATCH; ++i)
    {
        inputs[size_t(i)] = PDFRasterShadingColors::getInput(m_start, m_end, parameters[std::min(i, count - 1)]);
    }

    // The conversion takes whole 16 colors
    const int paddedCount = (count + 15) / 16 * 16;
    float* colors = memory.takeFloats(size_t(MAXIMUM_BATCH) * m_colors->getComponentCount());
    std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
    for (const int component : m_components)
    {
        planes[size_t(component)] = memory.takeFloats(MAXIMUM_BATCH);
    }
    const bool isApplied = m_colors->applyFunctions(inputs.data(), size_t(paddedCount), colors);
    m_colors->getConversion().convert(colors, planes.data(), paddedCount, memory);
    for (int i = 0; i < count; ++i)
    {
        for (size_t j = 0; j < m_components.size(); ++j)
        {
            tints[size_t(i)][j] = planes[size_t(m_components[j])][i];
        }
    }
    memory.release(mark);
    return isApplied;
}

quint32 PDFRasterShadingInterpolation::computeCell(int cell, PDFGraphicsKernelMemory& memory) const
{
    const PDFReal partCount = m_partCount;
    const int firstPart = cell * PART_COUNT;
    const size_t componentCount = m_components.size();

    // The nodes. Their number is a power of two, so nothing is rounded in their parameters.
    std::array<PDFReal, MAXIMUM_BATCH> parameters = { };
    for (int i = 0; i <= PART_COUNT; ++i)
    {
        parameters[size_t(i)] = PDFReal(firstPart + i) / partCount;
    }
    Values nodes;
    bool isApplied = computeTints(parameters.data(), PART_COUNT + 1, nodes, memory);
    for (size_t j = 0; j < componentCount; ++j)
    {
        float* table = m_tables[size_t(m_components[j])] + getTableOffset(cell - m_firstCell);
        for (int i = 0; i <= PART_COUNT; ++i)
        {
            table[i] = nodes[size_t(i)][j];
        }
        table[PART_COUNT + 1] = table[PART_COUNT];
    }

    // Is the exact value near the interpolated one between two nodes? Not a number is not.
    const auto isNear = [componentCount](const Tints& first, const Tints& second, float ratio, const Tints& exact)
    {
        for (size_t j = 0; j < componentCount; ++j)
        {
            if (!(std::abs(first[j] + (second[j] - first[j]) * ratio - exact[j]) <= TOLERANCE))
            {
                return false;
            }
        }
        return true;
    };

    // A bend between two tested points, also a sharp minimum, differs from the line between them by about a half of the change of the slope around them
    const auto isStraight = [componentCount](const Tints& previous, const Tints& tints, const Tints& next)
    {
        for (size_t j = 0; j < componentCount; ++j)
        {
            if (!(std::abs(previous[j] - 2.0f * tints[j] + next[j]) <= TOLERANCE))
            {
                return false;
            }
        }
        return true;
    };

    // When every fourth node would be enough, the others have tested it
    constexpr int STEP = TEST_COUNT + 1;
    bool isSmooth = true;
    for (int i = 0; i < PART_COUNT && isSmooth; ++i)
    {
        const int first = i / STEP * STEP;
        isSmooth = isNear(nodes[size_t(first)], nodes[size_t(first + STEP)], float(i - first) / STEP, nodes[size_t(i)]) && (i == 0 || isStraight(nodes[size_t(i - 1)], nodes[size_t(i)], nodes[size_t(i + 1)]));
    }

    quint32 exactParts = 0;
    if (!isSmooth)
    {
        for (int i = 0; i < PART_COUNT * TEST_COUNT; ++i)
        {
            parameters[size_t(i)] = (PDFReal(firstPart + i / TEST_COUNT) + PDFReal(i % TEST_COUNT + 1) / STEP) / partCount;
        }
        Values tests;
        isApplied = computeTints(parameters.data(), PART_COUNT * TEST_COUNT, tests, memory) && isApplied;
        for (int i = 0; i < PART_COUNT * TEST_COUNT; ++i)
        {
            const int part = i / TEST_COUNT;
            const bool isPartNear = isNear(nodes[size_t(part)], nodes[size_t(part + 1)], float(i % TEST_COUNT + 1) / STEP, tests[size_t(i)]);
            exactParts |= quint32(isPartNear ? 0 : 1) << part;
        }

        // The nodes and the tested points in one sequence, a node is a part of the interval on both sides of it
        const auto getTints = [&](int i) -> const Tints& { return i % STEP == 0 ? nodes[size_t(i / STEP)] : tests[size_t(i / STEP * TEST_COUNT + i % STEP - 1)]; };
        for (int i = 1; i < PART_COUNT * STEP; ++i)
        {
            if (!isStraight(getTints(i - 1), getTints(i), getTints(i + 1)))
            {
                exactParts |= quint32(1) << ((i - 1) / STEP) | quint32(1) << (i / STEP);
            }
        }
    }

    // The known places. A jump can be in the next part by the rounding, and in a node it is in both parts.
    constexpr PDFReal ROUNDING = 1.0e-9;
    const PDFReal start = PDFReal(firstPart) / partCount - ROUNDING;
    const PDFReal end = PDFReal(firstPart + PART_COUNT) / partCount + ROUNDING;
    const auto getPart = [&](PDFReal parameter) { return std::clamp(int(std::floor(parameter * partCount)) - firstPart, 0, PART_COUNT - 1); };
    auto it = std::lower_bound(m_breakPoints.cbegin(), m_breakPoints.cend(), start, [](const PDFFunction::BreakPoint& breakPoint, PDFReal value) { return breakPoint.x < value; });
    while (it != m_breakPoints.cend() && it->x <= end)
    {
        int count = 0;
        for (; it != m_breakPoints.cend() && it->x <= end && count < MAXIMUM_BATCH; ++it)
        {
            const int part = getPart(it->x);
            if (it->isJump)
            {
                exactParts |= quint32(1) << getPart(it->x - ROUNDING) | quint32(1) << getPart(it->x + ROUNDING);
            }
            else if (((exactParts >> part) & 1) == 0)
            {
                parameters[size_t(count++)] = std::clamp(it->x, 0.0, 1.0);
            }
        }
        if (count == 0)
        {
            continue;
        }
        Values bends;
        isApplied = computeTints(parameters.data(), count, bends, memory) && isApplied;
        for (int i = 0; i < count; ++i)
        {
            const int part = getPart(parameters[size_t(i)]);
            const float ratio = float(parameters[size_t(i)] * partCount - PDFReal(firstPart + part));
            exactParts |= quint32(isNear(nodes[size_t(part)], nodes[size_t(part + 1)], ratio, bends[size_t(i)]) ? 0 : 1) << part;
        }
    }
    return isApplied ? exactParts : ALL_PARTS;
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
        float* clipShape = nullptr;             ///< The coverage of the clips, also when it is 1 everywhere and \p shape is nullptr; nullptr without clips
        int* indices = nullptr;                 ///< Rows of \p count indices of the colors, 0 = no color
        bool isOneRow = false;                  ///< All rows have the indices of the first one
        float* positions = nullptr;             ///< With the interpolation: rows of \p count positions in its tables, for the pixels with the index 0
        int* exactCounts = nullptr;             ///< With the interpolation: how many pixels of a row have an index
        PDFRasterShadingColorTable* table = nullptr;
        PDFGraphicsKernelMemory* memory = nullptr;
        PDFTileRenderer* renderer = nullptr;

        /// Is the pixel under a clip not painted?
        bool isEmpty(int x, int y) const { return shape && shape[qsizetype(y) * count + x] == 0.0f; }
        int* getIndices(int y) const { return indices + qsizetype(y) * count; }
        float* getPositions(int y) const { return positions + qsizetype(y) * count; }

        /// Position of the corner of the pixel [x, y] of the tile in the page of the source
        QPointF getPosition(int x, int y) const { return QPointF(area.left() + x - offset.x(), area.top() + y - offset.y()); }
    };

    /// Computes the indices of the colors of the pixels in the area. The shape is initialized.
    virtual void computeTile(Tile& tile) const = 0;

    /// Working memory of \p computeTile in bytes
    virtual qint64 getTileMemorySize(int tileSize) const { Q_UNUSED(tileSize); return 0; }

    void setBounds(const QRect& bounds) { m_bounds = m_bounds.intersected(bounds); }
    const PDFRasterShadingColors& getColors() const { return *m_parameters.colors; }
    const Parameters& getParameters() const { return m_parameters; }

    /// Only for finishObjects. Without it all colors are exact.
    void setInterpolation(std::shared_ptr<const PDFRasterShadingInterpolation> interpolation) const { m_interpolation = std::move(interpolation); }
    const PDFRasterShadingInterpolation* getInterpolation() const { return m_interpolation.get(); }

private:
    Parameters m_parameters;
    mutable std::shared_ptr<const PDFRasterShadingInterpolation> m_interpolation;   ///< Written only during the preparation, before the first drawing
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
    const qint64 interpolationSize = m_interpolation ? PDFRasterShadingInterpolation::getWorkingMemorySize(getColors()) + (pixelCount + PDFGraphicsKernelMemory::getRowLength(tileSize, sizeof(int))) * qint64(sizeof(float)) : 0;
    return interpolationSize + PDFRasterShadingColorTable::getMemorySize(getColors(), m_parameters.inputCount, pixelCount) + getColors().getConversion().getMemorySize(BLOCK_SIZE) + planeCount * pixelCount * qint64(sizeof(float)) + getTileMemorySize(tileSize);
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

    tile.clipShape = shape;

    // The colors, each one once
    tile.indices = memory.takeIntegers(pixelCount);
    PDFRasterShadingColorTable table(getColors(), m_parameters.inputCount, rows.colors, pixelCount, memory);
    tile.table = &table;
    if (m_interpolation)
    {
        // A pixel without a color has the tint 0
        tile.positions = memory.takeFloats(pixelCount);
        tile.exactCounts = memory.takeIntegers(size_t(rows.area.height()));
        std::fill_n(tile.positions, pixelCount, 0.0f);
        std::fill_n(tile.exactCounts, rows.area.height(), 0);
    }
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
            const int* indices = tile.getIndices(tile.isOneRow ? 0 : y);
            if (!tile.positions)
            {
                kernel.gather(row, table.getTints(component), indices, tile.count);
            }
            else
            {
                kernel.interpolate(row, m_interpolation->getTable(component), tile.getPositions(y), tile.count);
                for (int x = 0; x < tile.count && tile.exactCounts[y] > 0; ++x)
                {
                    row[x] = indices[x] > 0 ? table.getTints(component)[indices[x]] : row[x];
                }
            }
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
    /// \param isInterpolated Can the colors be interpolated?
    explicit PDFRasterParameterShadingSource(Parameters&& parameters, const PDFRasterShadingTransform& toShading, const PDFSingleDimensionShading& shading, bool isInterpolated) :
        PDFRasterShadingSource(std::move(parameters)),
        m_toShading(toShading),
        m_geometry(shading.getGeometry()),
        m_domainStart(shading.getDomainStart()),
        m_domainEnd(shading.getDomainEnd()),
        m_length(isInterpolated && m_domainStart != m_domainEnd ? getLength(m_geometry, getParameters().toDevice, toShading) : 0.0)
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

    virtual void addObject(const QRect& bounds) const override;
    virtual void finishObjects(PDFRasterPreparation& preparation) const override;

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
    /// Returns the length in pixels, in which the parameter goes from 0 to 1, or 0, if a tile has only a few colors
    static PDFReal getLength(const PDFShadingGeometry& geometry, const QTransform& toDevice, const PDFRasterShadingTransform& toShading);

    /// Parameters from 0 to 1 of all points of the rectangle, the result can be larger
    std::pair<PDFReal, PDFReal> getParameterRange(const QRect& rect) const;

    PDFReal getInput(PDFReal parameter) const { return PDFRasterShadingColors::getInput(m_domainStart, m_domainEnd, parameter); }

    /// Sets the color of a pixel by the interpolation, or exactly
    void setInterpolatedColor(Tile& tile, PDFRasterShadingInterpolation::Cursor& cursor, int x, int y, PDFReal parameter) const
    {
        const float position = cursor.getPosition(parameter);
        int& index = tile.getIndices(y)[x];
        if (position >= 0.0f)
        {
            tile.getPositions(y)[x] = position;
            index = 0;
        }
        else
        {
            index = tile.table->addInput(getInput(parameter));
            ++tile.exactCounts[y];
        }
    }

    /// An axis that is not parallel to the rows nor to the columns
    void computeInterpolatedAxial(Tile& tile) const
    {
        PDFRasterShadingInterpolation::Cursor cursor(*getInterpolation(), *tile.memory);
        for (int y = 0; y < tile.area.height(); ++y)
        {
            const PDFReal rowParameter = m_parameter + (tile.getPosition(0, y).y() + 0.5) * m_parameterY;
            for (int x = 0; x < tile.count; ++x)
            {
                if (tile.isEmpty(x, y))
                {
                    tile.getIndices(y)[x] = 0;
                    continue;
                }
                setInterpolatedColor(tile, cursor, x, y, limit(rowParameter + (tile.getPosition(x, y).x() + 0.5) * m_parameterX));
            }
        }
    }

    void computeAxial(Tile& tile) const
    {
        if (getInterpolation())
        {
            computeInterpolatedAxial(tile);
            return;
        }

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
        std::optional<PDFRasterShadingInterpolation::Cursor> cursor;
        if (getInterpolation())
        {
            cursor.emplace(*getInterpolation(), *tile.memory);
        }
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
                    // Only a corner without any painted point. The clip can cover it by the rounding.
                    indices[x] = 0;
                    tile.shape = tile.clipShape;
                    if (tile.shape)
                    {
                        tile.shape[qsizetype(y) * tile.count + x] = 0.0f;
                    }
                    continue;
                }
                if (cursor)
                {
                    setInterpolatedColor(tile, *cursor, x, y, parameter);
                }
                else
                {
                    indices[x] = tile.table->addInput(getInput(parameter));
                }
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
    PDFReal m_length = 0.0;         ///< Of the interpolated colors by getLength, 0 = all colors are exact

    // The objects painted by the source, written only during the preparation
    mutable PDFReal m_minimum = 1.0;    ///< Range of their parameters
    mutable PDFReal m_maximum = 0.0;
    mutable qint64 m_pixelCount = 0;
};

PDFReal PDFRasterParameterShadingSource::getLength(const PDFShadingGeometry& geometry, const QTransform& toDevice, const PDFRasterShadingTransform& toShading)
{
    const QPointF axis = geometry.getAxis();
    if (geometry.isRadial())
    {
        const PDFReal scale = std::max(std::hypot(toDevice.m11(), toDevice.m12()), std::hypot(toDevice.m21(), toDevice.m22()));
        return (std::hypot(axis.x(), axis.y()) + std::abs(geometry.getRadius(1.0) - geometry.getRadius(0.0))) * scale;
    }

    // The change of the parameter by one pixel in both directions. If one of them is zero, a tile has only so many colors as columns or rows.
    const PDFReal lengthSquared = axis.x() * axis.x() + axis.y() * axis.y();
    const PDFReal parameterX = (toShading.m11 * axis.x() + toShading.m12 * axis.y()) / lengthSquared;
    const PDFReal parameterY = (toShading.m21 * axis.x() + toShading.m22 * axis.y()) / lengthSquared;
    return parameterX != 0.0 && parameterY != 0.0 ? 1.0 / std::hypot(parameterX, parameterY) : 0.0;
}

std::pair<PDFReal, PDFReal> PDFRasterParameterShadingSource::getParameterRange(const QRect& rect) const
{
    const QRectF area(rect);
    PDFReal minimum = 0.0;
    PDFReal maximum = 1.0;
    if (!m_geometry.isRadial())
    {
        const PDFReal parameter = m_parameter + area.left() * m_parameterX + area.top() * m_parameterY;
        const PDFReal width = area.width() * m_parameterX;
        const PDFReal height = area.height() * m_parameterY;
        minimum = parameter + std::min(width, 0.0) + std::min(height, 0.0);
        maximum = parameter + std::max(width, 0.0) + std::max(height, 0.0);
    }
    else if (const PDFReal startRadius = m_geometry.getRadius(0.0), radius = m_geometry.getRadius(1.0) - startRadius; m_geometry.getAxis().isNull() && radius != 0.0)
    {
        // The parameter is the distance from the common center, that is between those of the circle around the rectangle
        const QPointF middle = m_toShading.map(area.center().x(), area.center().y());
        const QPointF first = m_toShading.map(area.left(), area.top()) - middle;
        const QPointF second = m_toShading.map(area.right(), area.top()) - middle;
        const PDFReal size = std::max(std::hypot(first.x(), first.y()), std::hypot(second.x(), second.y()));
        const QPointF point = middle - m_geometry.getCenter(0.0);
        const PDFReal distance = std::hypot(point.x(), point.y());
        std::tie(minimum, maximum) = std::minmax({ (std::max(distance - size, 0.0) - startRadius) / radius, (distance + size - startRadius) / radius });
    }
    if (!std::isfinite(minimum) || !std::isfinite(maximum))
    {
        return std::make_pair(0.0, 1.0);
    }
    return std::make_pair(std::clamp(minimum, 0.0, 1.0), std::clamp(maximum, 0.0, 1.0));
}

void PDFRasterParameterShadingSource::addObject(const QRect& bounds) const
{
    const QRect area = bounds.intersected(getBounds());
    if (m_length == 0.0 || area.isEmpty())
    {
        return;
    }

    // The pixels are computed in the blocks of 16 from the edge of the page. A moved cell of a pattern has them elsewhere.
    constexpr int BLOCK_SIZE = 16;
    const auto [minimum, maximum] = getParameterRange(area.adjusted(-BLOCK_SIZE, -1, BLOCK_SIZE, 1));
    m_minimum = std::min(m_minimum, minimum);
    m_maximum = std::max(m_maximum, maximum);
    m_pixelCount += qint64(area.right() / BLOCK_SIZE - area.left() / BLOCK_SIZE + 1) * BLOCK_SIZE * area.height();
}

void PDFRasterParameterShadingSource::finishObjects(PDFRasterPreparation& preparation) const
{
    // So many pixels that also a cell with all tests of the error (almost four times more colors) does not compute more colors than the exact way. A shading
    // with more objects has the sum of their pixels.
    constexpr PDFReal MINIMUM_LENGTH = 16.0;
    constexpr qint64 PIXELS_OF_COLOR = 4;
    if (!(m_length >= MINIMUM_LENGTH) || m_pixelCount == 0)
    {
        return;
    }

    const int cellCount = PDFRasterShadingInterpolation::getCellCount(m_length);
    const int firstCell = std::min(int(m_minimum * cellCount), cellCount - 1);
    const int tableCellCount = std::min(int(m_maximum * cellCount), cellCount - 1) - firstCell + 1;
    if (m_pixelCount < PIXELS_OF_COLOR * PDFRasterShadingInterpolation::getCellColorCount() * tableCellCount || !preparation.takeOptionalMemory(PDFRasterShadingInterpolation::getMemorySize(getColors(), tableCellCount)))
    {
        return;
    }
    setInterpolation(std::make_shared<PDFRasterShadingInterpolation>(getParameters().colors, m_domainStart, m_domainEnd, cellCount, firstCell, tableCellCount));
}

/// Types 4 to 7: a mesh (8.7.4.5.5 - 8.7.4.5.8)
class PDFRasterMeshShadingSource : public PDFRasterShadingSource
{
public:
    explicit PDFRasterMeshShadingSource(Parameters&& parameters, std::unique_ptr<const PDFRasterShadingMesh> mesh, const QString& error = QString()) :
        PDFRasterShadingSource(std::move(parameters)),
        m_mesh(std::move(mesh)),
        m_error(error)
    {
        setBounds(m_mesh->getBounds());
    }

    virtual qint64 getWork(const QRect& bounds) const override { return m_mesh->getWork(bounds); }
    virtual QString getError() const override { return m_error; }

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
    QString m_error;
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

    /// Returns the data of a mesh, nullptr if they are over the limits, or if the reading is canceled
    std::shared_ptr<const PDFShadingMeshData> getMeshData(const PDFType4567Shading& shading) const;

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
    for (const QString& error : colors->getConversion().getErrors())
    {
        m_request.reportError(RenderErrorType::Error, error);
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
    std::unique_ptr<const PDFRasterShadingMesh> mesh = std::make_unique<PDFRasterShadingMesh>(std::make_shared<PDFShadingMeshData>(), QTransform(), parameters.page, m_request.settings->tileSize, m_limits, *m_request.nesting.preparation, nullptr);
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
    return std::make_shared<PDFRasterParameterShadingSource>(std::move(parameters), m_toShading, shading, m_limits.isInterpolated);
}

std::shared_ptr<const PDFRasterSource> PDFRasterShadingSourceBuilder::createMeshShading(const PDFType4567Shading& shading, Parameters&& parameters) const
{
    using State = PDFRasterShadingMesh::State;
    const PDFRasterDrawListSettings& settings = *m_request.settings;
    const std::shared_ptr<const PDFShadingMeshData> data = getMeshData(shading);
    if (PDFOperationControl::isOperationCanceled(settings.operationControl))
    {
        return nullptr;
    }
    std::unique_ptr<const PDFRasterShadingMesh> mesh;
    if (data)
    {
        mesh = std::make_unique<PDFRasterShadingMesh>(data, m_toDevice, parameters.page, settings.tileSize, m_limits, *m_request.nesting.preparation, settings.operationControl);
    }
    if (mesh && mesh->getState() == State::Canceled)
    {
        return nullptr;
    }
    if (!mesh || mesh->getState() == State::Refused)
    {
        return createEmpty(PDFTranslationContext::tr("A mesh shading is too complex, it is not painted."));
    }

    // One mesh has one error
    QString error;
    if (!data->isComplete)
    {
        m_request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The data of a mesh shading are wrong, a part of them is not painted."));
    }
    else if (mesh->getState() == State::Simplified)
    {
        error = PDFTranslationContext::tr("A mesh shading is too complex, it is simplified.");
    }
    if (mesh->getBounds().isEmpty())
    {
        return createBackground(std::move(parameters));
    }

    parameters.isShapeFull = false;
    return std::make_shared<PDFRasterMeshShadingSource>(std::move(parameters), std::move(mesh), error);
}

std::shared_ptr<const PDFShadingMeshData> PDFRasterShadingSourceBuilder::getMeshData(const PDFType4567Shading& shading) const
{
    PDFRasterPreparation& preparation = *m_request.nesting.preparation;
    const QByteArray key = shading.getDataKey();
    if (const auto it = preparation.meshes.find(key); it != preparation.meshes.end())
    {
        return it->second;
    }

    // At least the points have to fit into the budget. The time of the reading is about that of the memory written by it.
    const ShadingType type = shading.getShadingType();
    const bool isPatchMesh = type == ShadingType::CoonsPatchMesh || type == ShadingType::TensorProductPatchMesh;
    const qint64 pointSize = qint64(sizeof(QPointF)) * (isPatchMesh ? qint64(PDFShadingMeshData::PATCH_POINT_COUNT) : 1);
    const size_t affordableCount = size_t(preparation.remainingMemory / pointSize);
    PDFShadingMeshData data = shading.readMeshData(std::min(isPatchMesh ? m_limits.patchCount : m_limits.vertexCount, affordableCount), m_request.settings->operationControl);
    const qint64 size = qint64(data.getMemorySize());
    if (data.isLimited || data.isCanceled || !preparation.takeBudget(size, size))
    {
        return nullptr;
    }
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
