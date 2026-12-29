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

#ifndef PDFSHADINGCOLORS_H
#define PDFSHADINGCOLORS_H

#include "pdffunction.h"

#include <functional>
#include <vector>

namespace pdf
{

/// Colors of an axial or radial shading as a piecewise linear function of the parameter of its geometry (from 0
/// to 1, \sa PDFShadingGeometry). The colors can be in any color space, with any number of components: they are
/// computed after the color function is applied and after the color is converted to the target color
/// space, so nothing of it is needed, when the shading is painted.
///
/// The stops are dense, where the color isn't linear. A jump of the color is stored
/// as two stops with the same parameter, so it is sharp at any zoom.
///
/// The object doesn't change after it is created, so it can be used from more threads at once.
class PDF4QTLIBCORESHARED_EXPORT PDFShadingColors
{
public:
    /// Function, which computes the color (all its components) for the parameter
    using ColorFunction = std::function<void(PDFReal parameter, float* color)>;

    /// What is known about the color function between its break points. The values
    /// are ordered, so the smoothness of two chained functions is the greater one.
    enum class Smoothness
    {
        Smooth,     ///< The function is smooth
        Table,      ///< The function can go through a table with tens of samples in a dimension (ICC profile)
        Unknown     ///< The function can have narrow stripes and jumps
    };

    /// Creates an object without colors
    explicit PDFShadingColors() = default;

    /// Finds the stops of the colors
    /// \param componentCount Number of the components of the color
    /// \param colorFunction Function, which computes the color for the parameter (from 0 to 1)
    /// \param breakPoints Parameters, where the function isn't smooth. If they are not known, then the
    ///        array is empty, and \p smoothness is Smoothness::Unknown.
    /// \param smoothness Smoothness of the function between the break points. If it isn't smooth, then more
    ///        colors are computed, and jumps are searched (a very narrow stripe can be missed).
    /// \param tolerance Tolerance of the components of the color
    static PDFShadingColors create(size_t componentCount,
                                   const ColorFunction& colorFunction,
                                   std::vector<PDFFunction::BreakPoint> breakPoints,
                                   Smoothness smoothness,
                                   float tolerance);

    /// Returns true, if there are no colors
    bool isEmpty() const { return m_stops.empty(); }

    /// Returns number of the components of the color
    size_t getComponentCount() const { return m_componentCount; }

    /// Returns number of the stops
    size_t getStopCount() const { return m_stops.size(); }

    /// Returns the parameter of the stop. The parameters are not
    /// decreasing, the first one is 0, and the last one is 1.
    PDFReal getStopParameter(size_t index) const { return m_stops[index].parameter; }

    /// Returns the color of the stop
    const float* getStopColor(size_t index) const { return m_components.data() + index * m_componentCount; }

    /// Returns the parameters, where the color jumps
    std::vector<PDFFunction::BreakPoint> getJumps() const;

    /// Computes the color for the parameter. The parameter lesser than 0 (greater
    /// than 1) has the color of the start (end).
    /// \param parameter Parameter
    /// \param[out] color Buffer for all components of the color
    /// \returns Variation of the color, \sa getVariation
    PDFReal getColor(PDFReal parameter, float* color) const;

    /// Returns the variation of the color from the start to the parameter: the sum of the changes of the color, each change
    /// is the largest one of its components. So two parameters with a similar variation have a similar
    /// color, and there is no stripe with another color between them.
    PDFReal getVariation(PDFReal parameter) const;

    /// Returns variation of the color between the start and the end of the shading
    PDFReal getTotalVariation() const { return isEmpty() ? 0.0 : m_stops.back().variation; }

    /// Returns the parameter (the greatest one) with the variation of the color
    PDFReal getParameter(PDFReal variation) const;

    /// Returns estimate of number of bytes, which this object occupies in memory (without its own size)
    qint64 getMemoryConsumptionEstimate() const;

private:
    static constexpr size_t getMinimalPartCount(Smoothness smoothness)
    {
        return smoothness == Smoothness::Smooth ? SMOOTH_PART_COUNT : (smoothness == Smoothness::Table ? TABLE_PART_COUNT : UNKNOWN_PART_COUNT);
    }

    struct Stop
    {
        PDFReal parameter = 0.0;
        PDFReal variation = 0.0;
    };

    /// Position between two stops
    struct Position
    {
        size_t index = 0;   ///< Index of the first stop
        PDFReal ratio = 0.0;
    };

    /// Number of colors, which are tested at least, if the function is smooth between the break points
    static constexpr size_t SMOOTH_PART_COUNT = 8;

    /// Number of colors, which are tested at least, if the function can go through a table
    static constexpr size_t TABLE_PART_COUNT = 64;

    /// Number of colors, which are tested at least, if nothing is known about the function
    static constexpr size_t UNKNOWN_PART_COUNT = 256;

    /// If there are more stops, then the parts between them are not divided any more
    static constexpr size_t MAXIMUM_STOP_COUNT = 4096;

    /// If the color changes in a part of this length, then it is a jump
    static constexpr PDFReal JUMP_LENGTH = 1.0 / (1 << 22);

    /// Distance from a jump, where the color before it (behind it) is computed
    static constexpr PDFReal JUMP_DISTANCE = 1.0 / (1 << 30);

    Position getPosition(PDFReal parameter) const;

    size_t m_componentCount = 0;
    std::vector<Stop> m_stops;
    std::vector<float> m_components;    ///< Components of the colors of all stops
};

}   // namespace pdf

#endif // PDFSHADINGCOLORS_H
