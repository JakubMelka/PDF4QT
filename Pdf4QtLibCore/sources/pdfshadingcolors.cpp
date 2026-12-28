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

#include "pdfshadingcolors.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Creates the stops of the colors of a shading
class PDFShadingColorsBuilder
{
public:
    explicit PDFShadingColorsBuilder(size_t componentCount, const PDFShadingColors::ColorFunction& colorFunction, float tolerance) :
        m_componentCount(componentCount),
        m_colorFunction(colorFunction),
        m_tolerance(tolerance)
    {

    }

    /// Part of the shading starting in a node ends in the next one
    struct Node
    {
        PDFReal parameter = 0.0;
        size_t color = 0;       ///< Index of the color
        bool isTested = false;  ///< The part must be tested, if the color is linear in it
    };

    /// Computes the color, and returns its index
    size_t addColor(PDFReal parameter)
    {
        const size_t index = m_colors.size() / m_componentCount;
        m_colors.resize(m_colors.size() + m_componentCount, 0.0f);
        m_colorFunction(parameter, m_colors.data() + index * m_componentCount);
        return index;
    }

    const float* getColor(size_t index) const { return m_colors.data() + index * m_componentCount; }

    /// Returns the largest difference of the components of two colors
    float getDifference(size_t color1, size_t color2) const
    {
        const float* components1 = getColor(color1);
        const float* components2 = getColor(color2);
        float difference = 0.0f;
        for (size_t i = 0; i < m_componentCount; ++i)
        {
            difference = qMax(difference, std::fabs(components1[i] - components2[i]));
        }
        return difference;
    }

    /// Returns true, if the color is in the middle of two other colors
    bool isMiddle(size_t color, size_t color1, size_t color2) const
    {
        const float* components = getColor(color);
        const float* components1 = getColor(color1);
        const float* components2 = getColor(color2);
        for (size_t i = 0; i < m_componentCount; ++i)
        {
            if (!(std::fabs(components[i] - 0.5f * (components1[i] + components2[i])) <= m_tolerance))
            {
                return false;
            }
        }
        return true;
    }

    void addNode(PDFReal parameter, size_t color, bool isTested) { m_nodes.push_back({ parameter, color, isTested }); }

    /// Divides the parts, whose color isn't linear
    /// \param maximumCount No part is divided, if there are more nodes
    /// \param jumpLength Length of a part, which isn't divided, and is replaced by a jump
    void divide(size_t maximumCount, PDFReal jumpLength)
    {
        bool isDivided = true;
        while (isDivided && m_nodes.size() <= maximumCount)
        {
            isDivided = false;

            std::vector<Node> nodes;
            nodes.reserve(2 * m_nodes.size());
            for (size_t i = 0; i < m_nodes.size(); ++i)
            {
                Node node = m_nodes[i];
                if (!node.isTested)
                {
                    nodes.push_back(node);
                    continue;
                }

                const Node& nextNode = m_nodes[i + 1];
                const PDFReal middle = 0.5 * (node.parameter + nextNode.parameter);
                const size_t color = addColor(middle);
                if (isMiddle(color, node.color, nextNode.color))
                {
                    node.isTested = false;
                    nodes.push_back(node);
                }
                else if (nextNode.parameter - node.parameter <= jumpLength)
                {
                    node.isTested = false;
                    nodes.push_back(node);
                    nodes.push_back({ middle, node.color, false });
                    nodes.push_back({ middle, nextNode.color, false });
                }
                else
                {
                    nodes.push_back(node);
                    nodes.push_back({ middle, color, true });
                    isDivided = true;
                }
            }
            m_nodes = std::move(nodes);
        }
    }

    const std::vector<Node>& getNodes() const { return m_nodes; }

private:
    size_t m_componentCount;
    const PDFShadingColors::ColorFunction& m_colorFunction;
    float m_tolerance;
    std::vector<Node> m_nodes;
    std::vector<float> m_colors;
};

PDFShadingColors PDFShadingColors::create(size_t componentCount,
                                          const ColorFunction& colorFunction,
                                          std::vector<PDFFunction::BreakPoint> breakPoints,
                                          bool isSmooth,
                                          float tolerance)
{
    // The color of the start and of the end is used for the extension of the shading, and it
    // can be different from the color close to it.
    breakPoints.push_back({ 0.0, true });
    breakPoints.push_back({ 1.0, true });
    std::erase_if(breakPoints, [](const PDFFunction::BreakPoint& breakPoint) { return !(breakPoint.x >= 0.0 && breakPoint.x <= 1.0); });
    std::sort(breakPoints.begin(), breakPoints.end(), [](const PDFFunction::BreakPoint& left, const PDFFunction::BreakPoint& right) { return left.x < right.x; });

    // Join the points, which are too close to each other
    std::vector<PDFFunction::BreakPoint> points;
    points.reserve(breakPoints.size());
    for (const PDFFunction::BreakPoint& breakPoint : breakPoints)
    {
        if (!points.empty() && breakPoint.x - points.back().x <= 4.0 * JUMP_DISTANCE)
        {
            points.back().isJump = points.back().isJump || breakPoint.isJump;
        }
        else
        {
            points.push_back(breakPoint);
        }
    }
    points.back().x = 1.0;

    PDFShadingColorsBuilder builder(componentCount, colorFunction, tolerance);
    builder.addNode(0.0, builder.addColor(0.0), false);

    const size_t intervalCount = points.size() - 1;
    const size_t minimalPartCount = isSmooth ? SMOOTH_PART_COUNT : UNKNOWN_PART_COUNT;
    const size_t partCount = qMax<size_t>(2, (minimalPartCount + intervalCount - 1) / intervalCount);
    for (size_t i = 0; i < intervalCount; ++i)
    {
        const PDFFunction::BreakPoint& start = points[i];
        const PDFFunction::BreakPoint& end = points[i + 1];

        if (start.isJump)
        {
            builder.addNode(start.x, builder.addColor(start.x + JUMP_DISTANCE), true);
        }
        for (size_t j = 1; j < partCount; ++j)
        {
            const PDFReal parameter = start.x + (end.x - start.x) * PDFReal(j) / PDFReal(partCount);
            builder.addNode(parameter, builder.addColor(parameter), true);
        }
        builder.addNode(end.x, builder.addColor(end.isJump ? end.x - JUMP_DISTANCE : end.x), !end.isJump);
    }
    builder.addNode(1.0, builder.addColor(1.0), false);
    builder.divide(MAXIMUM_STOP_COUNT, JUMP_LENGTH);

    PDFShadingColors result;
    result.m_componentCount = componentCount;

    PDFReal variation = 0.0;
    size_t lastColor = 0;
    for (const PDFShadingColorsBuilder::Node& node : builder.getNodes())
    {
        const float difference = builder.getDifference(node.color, lastColor);
        if (!result.isEmpty() && result.m_stops.back().parameter == node.parameter && difference <= tolerance)
        {
            // The color doesn't jump here
            continue;
        }

        const float* color = builder.getColor(node.color);
        variation += difference;
        result.m_stops.push_back({ node.parameter, variation });
        result.m_components.insert(result.m_components.end(), color, color + componentCount);
        lastColor = node.color;
    }
    result.m_stops.shrink_to_fit();
    result.m_components.shrink_to_fit();

    return result;
}

std::vector<PDFFunction::BreakPoint> PDFShadingColors::getJumps() const
{
    std::vector<PDFFunction::BreakPoint> jumps;
    for (size_t i = 1; i < m_stops.size(); ++i)
    {
        if (m_stops[i].parameter == m_stops[i - 1].parameter)
        {
            jumps.push_back({ m_stops[i].parameter, true });
        }
    }
    return jumps;
}

PDFShadingColors::Position PDFShadingColors::getPosition(PDFReal parameter) const
{
    Q_ASSERT(m_stops.size() >= 2);

    if (!(parameter > 0.0))
    {
        return { 0, 0.0 };
    }
    if (parameter >= 1.0)
    {
        return { m_stops.size() - 2, 1.0 };
    }

    auto it = std::upper_bound(m_stops.cbegin(), m_stops.cend(), parameter, [](PDFReal value, const Stop& stop) { return value < stop.parameter; });
    const Stop& start = *std::prev(it);
    return { size_t(std::distance(m_stops.cbegin(), it)) - 1, (parameter - start.parameter) / (it->parameter - start.parameter) };
}

PDFReal PDFShadingColors::getColor(PDFReal parameter, float* color) const
{
    const Position position = getPosition(parameter);
    const float* startColor = getStopColor(position.index);
    const float* endColor = startColor + m_componentCount;
    const float ratio = float(position.ratio);
    for (size_t i = 0; i < m_componentCount; ++i)
    {
        color[i] = startColor[i] * (1.0f - ratio) + endColor[i] * ratio;
    }

    const Stop* stop = m_stops.data() + position.index;
    return stop[0].variation + (stop[1].variation - stop[0].variation) * position.ratio;
}

PDFReal PDFShadingColors::getVariation(PDFReal parameter) const
{
    const Position position = getPosition(parameter);
    const Stop* stop = m_stops.data() + position.index;
    return stop[0].variation + (stop[1].variation - stop[0].variation) * position.ratio;
}

PDFReal PDFShadingColors::getParameter(PDFReal variation) const
{
    auto it = std::upper_bound(m_stops.cbegin(), m_stops.cend(), variation, [](PDFReal value, const Stop& stop) { return value < stop.variation; });
    if (it == m_stops.cbegin())
    {
        return 0.0;
    }
    if (it == m_stops.cend())
    {
        return 1.0;
    }

    const Stop& start = *std::prev(it);
    return start.parameter + (it->parameter - start.parameter) * (variation - start.variation) / (it->variation - start.variation);
}

qint64 PDFShadingColors::getMemoryConsumptionEstimate() const
{
    return qint64(sizeof(Stop) * m_stops.capacity() + sizeof(float) * m_components.capacity());
}

}   // namespace pdf
