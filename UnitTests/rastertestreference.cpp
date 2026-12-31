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

#include "rastertestreference.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace pdftest
{

// ---------------------------------------------------------------------------------------------------------------------
//  Blend functions (ISO 32000-2, 11.3.5)
// ---------------------------------------------------------------------------------------------------------------------

const std::vector<RasterBlendMode>& RasterReferenceBlend::getAllModes()
{
    static const std::vector<RasterBlendMode> modes = {
        RasterBlendMode::Normal, RasterBlendMode::Multiply, RasterBlendMode::Screen, RasterBlendMode::Overlay,
        RasterBlendMode::Darken, RasterBlendMode::Lighten, RasterBlendMode::ColorDodge, RasterBlendMode::ColorBurn,
        RasterBlendMode::HardLight, RasterBlendMode::SoftLight, RasterBlendMode::Difference, RasterBlendMode::Exclusion,
        RasterBlendMode::Hue, RasterBlendMode::Saturation, RasterBlendMode::Color, RasterBlendMode::Luminosity
    };
    return modes;
}

QByteArray RasterReferenceBlend::getName(RasterBlendMode mode)
{
    switch (mode)
    {
        case RasterBlendMode::Normal:
            return "Normal";
        case RasterBlendMode::Multiply:
            return "Multiply";
        case RasterBlendMode::Screen:
            return "Screen";
        case RasterBlendMode::Overlay:
            return "Overlay";
        case RasterBlendMode::Darken:
            return "Darken";
        case RasterBlendMode::Lighten:
            return "Lighten";
        case RasterBlendMode::ColorDodge:
            return "ColorDodge";
        case RasterBlendMode::ColorBurn:
            return "ColorBurn";
        case RasterBlendMode::HardLight:
            return "HardLight";
        case RasterBlendMode::SoftLight:
            return "SoftLight";
        case RasterBlendMode::Difference:
            return "Difference";
        case RasterBlendMode::Exclusion:
            return "Exclusion";
        case RasterBlendMode::Hue:
            return "Hue";
        case RasterBlendMode::Saturation:
            return "Saturation";
        case RasterBlendMode::Color:
            return "Color";
        case RasterBlendMode::Luminosity:
            return "Luminosity";
    }

    throw std::logic_error("unknown blend mode");
}

bool RasterReferenceBlend::isSeparable(RasterBlendMode mode)
{
    return mode != RasterBlendMode::Hue && mode != RasterBlendMode::Saturation && mode != RasterBlendMode::Color && mode != RasterBlendMode::Luminosity;
}

bool RasterReferenceBlend::isWhitePreserving(RasterBlendMode mode)
{
    return isSeparable(mode) && mode != RasterBlendMode::Difference && mode != RasterBlendMode::Exclusion;
}

RasterBlendMode RasterReferenceBlend::getSpotMode(RasterBlendMode mode)
{
    return isSeparable(mode) && isWhitePreserving(mode) ? mode : RasterBlendMode::Normal;
}

double RasterReferenceBlend::blendComponent(RasterBlendMode mode, double cb, double cs)
{
    // A computed color can be out of the range by its rounding. ColorDodge and ColorBurn would then divide by zero
    // (a backdrop -1e-17 and a source 1), which 11.3.2 does not allow.
    cb = std::clamp(cb, 0.0, 1.0);
    cs = std::clamp(cs, 0.0, 1.0);

    switch (mode)
    {
        case RasterBlendMode::Normal:
            return cs;

        case RasterBlendMode::Multiply:
            return cb * cs;

        case RasterBlendMode::Screen:
            return 1.0 - (1.0 - cb) * (1.0 - cs);

        case RasterBlendMode::Overlay:
            return blendComponent(RasterBlendMode::HardLight, cs, cb);

        case RasterBlendMode::Darken:
            return std::min(cb, cs);

        case RasterBlendMode::Lighten:
            return std::max(cb, cs);

        case RasterBlendMode::ColorDodge:
            // The backdrop 0 stays 0 also for the source 1 (ISO 32000-2, Table 134; PDF Reference 1.7 has 1 here)
            if (cb <= DEAD_ZONE)
            {
                return 0.0;
            }
            if (cb >= 1.0 - cs)
            {
                return 1.0;
            }
            return cb / (1.0 - cs);

        case RasterBlendMode::ColorBurn:
            // The backdrop 1 stays 1 also for the source 0 (ISO 32000-2, Table 134; PDF Reference 1.7 has 0 here)
            if (cb >= 1.0 - DEAD_ZONE)
            {
                return 1.0;
            }
            if (1.0 - cb >= cs)
            {
                return 0.0;
            }
            return 1.0 - (1.0 - cb) / cs;

        case RasterBlendMode::HardLight:
            if (cs <= 0.5)
            {
                return blendComponent(RasterBlendMode::Multiply, cb, 2.0 * cs);
            }
            return blendComponent(RasterBlendMode::Screen, cb, 2.0 * cs - 1.0);

        case RasterBlendMode::SoftLight:
        {
            if (cs <= 0.5)
            {
                return cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb);
            }
            const double d = cb <= 0.25 ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : std::sqrt(cb);
            return cb + (2.0 * cs - 1.0) * (d - cb);
        }

        case RasterBlendMode::Difference:
            return std::abs(cb - cs);

        case RasterBlendMode::Exclusion:
            return cb + cs - 2.0 * cb * cs;

        case RasterBlendMode::Hue:
        case RasterBlendMode::Saturation:
        case RasterBlendMode::Color:
        case RasterBlendMode::Luminosity:
            break;
    }

    throw std::logic_error("the blend mode is not separable");
}

double RasterReferenceBlend::getLuminosity(const RasterColorValues& rgb)
{
    return 0.3 * rgb.at(0) + 0.59 * rgb.at(1) + 0.11 * rgb.at(2);
}

RasterColorValues RasterReferenceBlend::clipColor(const RasterColorValues& color)
{
    RasterColorValues result = color;
    const double l = getLuminosity(color);
    const double n = std::min({ color[0], color[1], color[2] });
    const double x = std::max({ color[0], color[1], color[2] });

    // The differences from l can be 0 only by rounding (a gray color a little outside of the range): the color stays
    if (n < 0.0 && l > n)
    {
        for (double& component : result)
        {
            component = l + (component - l) * l / (l - n);
        }
    }

    if (x > 1.0 && x > l)
    {
        for (double& component : result)
        {
            component = l + (component - l) * (1.0 - l) / (x - l);
        }
    }

    return result;
}

RasterColorValues RasterReferenceBlend::setLuminosity(const RasterColorValues& color, double luminosity)
{
    const double d = luminosity - getLuminosity(color);
    return clipColor({ color.at(0) + d, color.at(1) + d, color.at(2) + d });
}

double RasterReferenceBlend::getSaturation(const RasterColorValues& color)
{
    return std::max({ color.at(0), color.at(1), color.at(2) }) - std::min({ color.at(0), color.at(1), color.at(2) });
}

RasterColorValues RasterReferenceBlend::setSaturation(const RasterColorValues& color, double saturation)
{
    // The indices of the minimal, the middle and the maximal component
    std::array<size_t, 3> order = { 0, 1, 2 };
    std::stable_sort(order.begin(), order.end(), [&color](size_t left, size_t right) { return color.at(left) < color.at(right); });

    const double minimum = color.at(order[0]);
    const double middle = color.at(order[1]);
    const double maximum = color.at(order[2]);

    RasterColorValues result(3, 0.0);
    if (maximum - minimum > DEAD_ZONE)
    {
        result[order[1]] = (middle - minimum) * saturation / (maximum - minimum);
        result[order[2]] = saturation;
    }
    return result;
}

bool RasterReferenceBlend::isIllConditioned(RasterBlendMode mode, double cb, double cs)
{
    if (mode == RasterBlendMode::ColorBurn)
    {
        // The complement of ColorDodge
        return isIllConditioned(RasterBlendMode::ColorDodge, 1.0 - cb, 1.0 - cs);
    }
    if (mode != RasterBlendMode::ColorDodge || cb <= DEAD_ZONE)
    {
        return false;
    }

    // cb / d. A renderer takes a backdrop of less than about two steps of 16 bits for zero, and an error of 1e-6 of a
    // color is magnified 1 / d times. Where the result is limited to 1, the error does not matter.
    constexpr double SMALL_BACKDROP = 2.0 / 65536.0;
    const double d = 1.0 - cs;
    return (cb < SMALL_BACKDROP && d < 0.2) || (d < 0.02 && cb < 1.01 * d);
}

bool RasterReferenceBlend::isIllConditionedRgb(RasterBlendMode mode, const RasterColorValues& cb, const RasterColorValues& cs)
{
    if (mode != RasterBlendMode::Hue && mode != RasterBlendMode::Saturation)
    {
        return false;
    }

    // The saturation of one color is changed to that of the other one
    const double saturation = getSaturation(mode == RasterBlendMode::Hue ? cs : cb);
    const double required = getSaturation(mode == RasterBlendMode::Hue ? cb : cs);
    return saturation > DEAD_ZONE && required > saturation && (saturation < 4.0 / 65536.0 || saturation < 0.01 * required);
}

RasterColorValues RasterReferenceBlend::blendRgb(RasterBlendMode mode, const RasterColorValues& cb, const RasterColorValues& cs)
{
    switch (mode)
    {
        case RasterBlendMode::Hue:
            return setLuminosity(setSaturation(cs, getSaturation(cb)), getLuminosity(cb));
        case RasterBlendMode::Saturation:
            return setLuminosity(setSaturation(cb, getSaturation(cs)), getLuminosity(cb));
        case RasterBlendMode::Color:
            return setLuminosity(cs, getLuminosity(cb));
        case RasterBlendMode::Luminosity:
            return setLuminosity(cb, getLuminosity(cs));
        default:
            break;
    }

    throw std::logic_error("the blend mode is separable");
}

// ---------------------------------------------------------------------------------------------------------------------
//  Colors
// ---------------------------------------------------------------------------------------------------------------------

int RasterColorSpace::getComponentCount() const
{
    switch (model)
    {
        case Model::Gray:
            return 1;
        case Model::RGB:
            return 3;
        case Model::CMYK:
            return 4;
    }

    throw std::logic_error("unknown model of a color space");
}

RasterColorValues RasterColorSpace::getBlack() const
{
    switch (model)
    {
        case Model::Gray:
            return { 0.0 };
        case Model::RGB:
            return { 0.0, 0.0, 0.0 };
        case Model::CMYK:
            return { 0.0, 0.0, 0.0, 1.0 };
    }

    throw std::logic_error("unknown model of a color space");
}

RasterSourceColor RasterSourceColor::process(RasterColorSpace space, RasterColorValues values)
{
    if (int(values.size()) != space.getComponentCount())
    {
        throw std::invalid_argument("wrong number of the components of a color");
    }

    RasterSourceColor color;
    color.space = std::move(space);
    color.values = std::move(values);
    return color;
}

RasterSourceColor RasterSourceColor::separation(QByteArray name, double tint, RasterColorSpace alternateSpace, RasterColorValues alternateValues)
{
    return deviceN({ { std::move(name), tint } }, std::move(alternateSpace), std::move(alternateValues));
}

RasterSourceColor RasterSourceColor::deviceN(std::vector<std::pair<QByteArray, double>> colorants, RasterColorSpace alternateSpace, RasterColorValues alternateValues)
{
    RasterSourceColor color = process(std::move(alternateSpace), std::move(alternateValues));
    color.kind = Kind::Colorants;
    color.colorants = std::move(colorants);
    return color;
}

RasterSourceColor RasterSourceColor::sampled() const
{
    RasterSourceColor color = *this;
    color.isSampled = true;
    return color;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Elements
// ---------------------------------------------------------------------------------------------------------------------

RasterReferenceElement RasterReferenceElement::fill(const RasterReferenceState& state, double shape, RasterSourceColor color)
{
    RasterReferenceElement element;
    element.type = Type::Object;
    element.shape = shape;
    element.color = std::move(color);
    element.isOverprint = state.isFillOverprint;
    element.overprintMode = state.overprintMode;
    element.blendMode = state.blendMode;
    element.alpha = state.fillAlpha;
    element.isAlphaShape = state.isAlphaShape;
    element.softMask = state.softMask;
    element.clip = state.clip;
    return element;
}

RasterReferenceElement RasterReferenceElement::stroke(const RasterReferenceState& state, double shape, RasterSourceColor color)
{
    RasterReferenceElement element = fill(state, shape, std::move(color));
    element.isOverprint = state.isStrokeOverprint;
    element.alpha = state.strokeAlpha;
    return element;
}

RasterReferenceElement RasterReferenceElement::image(const RasterReferenceState& state, double shape, RasterSourceColor color, std::optional<double> imageMask)
{
    RasterReferenceElement element = fill(state, shape, color.sampled());
    element.imageMask = imageMask;
    return element;
}

RasterReferenceElement RasterReferenceElement::group(const RasterReferenceState& state, bool isIsolated, bool isKnockout, std::vector<RasterReferenceElement> elements, std::optional<RasterColorSpace> colorSpace)
{
    RasterReferenceElement element;
    element.type = Type::Group;
    element.isIsolated = isIsolated;
    element.isKnockout = isKnockout;
    element.colorSpace = std::move(colorSpace);
    element.elements = std::move(elements);
    element.blendMode = state.blendMode;
    element.alpha = state.fillAlpha;
    element.isAlphaShape = state.isAlphaShape;
    element.softMask = state.softMask;
    element.clip = state.clip;
    return element;
}

RasterReferenceElement RasterReferenceElement::fillAndStroke(const RasterReferenceState& state, double fillShape, RasterSourceColor fillColor, double strokeShape, RasterSourceColor strokeColor)
{
    // The clip belongs to the whole object (R1)
    RasterReferenceState partState = state;
    partState.clip = 1.0;

    RasterReferenceState groupState;
    groupState.clip = state.clip;

    // ISO 32000-2, 11.7.4.4: both overprint parameters have to be true (PDF Reference 1.7: "the overprint parameter")
    if (state.isFillOverprint && state.isStrokeOverprint && state.fillAlpha == state.strokeAlpha)
    {
        // The parts are painted opaquely by the special overprinting blend mode, the group by the alpha, the mask
        // and the blend mode of the graphics state
        partState.blendMode = RasterBlendMode::Normal;
        partState.fillAlpha = 1.0;
        partState.strokeAlpha = 1.0;
        partState.softMask = nullptr;

        groupState = state;
        return group(groupState, false, false, { fill(partState, fillShape, std::move(fillColor)), stroke(partState, strokeShape, std::move(strokeColor)) });
    }

    return group(groupState, false, true, { fill(partState, fillShape, std::move(fillColor)), stroke(partState, strokeShape, std::move(strokeColor)) });
}

RasterReferenceElement RasterReferenceElement::textKnockout(std::vector<RasterReferenceElement> glyphs, double clip)
{
    RasterReferenceState groupState;
    groupState.clip = clip;
    return group(groupState, false, true, std::move(glyphs));
}

RasterReferenceElement RasterReferenceElement::tilingPattern(const RasterReferenceState& state, double shape, std::vector<RasterReferenceElement> cell, bool isStroke)
{
    // The path cuts the cells as a clip does: the shape and the opacity come from the cell, inside of the path
    RasterReferenceState groupState = state;
    groupState.clip = state.clip * shape;
    groupState.fillAlpha = isStroke ? state.strokeAlpha : state.fillAlpha;
    return group(groupState, false, false, std::move(cell));
}

RasterReferenceElement RasterReferenceElement::shadingPattern(const RasterReferenceState& state, double shape, double shadingShape, RasterSourceColor shadingColor, std::optional<RasterSourceColor> background, bool isStroke)
{
    // The implicit knockout group has two opaque elements of one color space, the background everywhere and the
    // shading above it: its shape is 1 with a background, else that of the shading, and its color is the average
    // weighted by the shape of the shading.
    RasterSourceColor color = shadingColor.sampled();
    double patternShape = shadingShape;
    if (background)
    {
        patternShape = 1.0;
        for (size_t i = 0; i < color.values.size(); ++i)
        {
            color.values[i] = (1.0 - shadingShape) * background->values.at(i) + shadingShape * color.values[i];
        }
        for (size_t i = 0; i < color.colorants.size(); ++i)
        {
            color.colorants[i].second = (1.0 - shadingShape) * background->colorants.at(i).second + shadingShape * color.colorants[i].second;
        }
    }

    return isStroke ? stroke(state, shape * patternShape, std::move(color)) : fill(state, shape * patternShape, std::move(color));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Compositor
// ---------------------------------------------------------------------------------------------------------------------

RasterReferenceCompositor::RasterReferenceCompositor(Settings settings) :
    m_settings(std::move(settings))
{

}

RasterColorValues RasterReferenceCompositor::convertDeviceColor(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to)
{
    using Model = RasterColorSpace::Model;

    if (from.model == to.model)
    {
        return values;
    }

    if (from.model == Model::Gray)
    {
        const double gray = values.at(0);
        return to.model == Model::RGB ? RasterColorValues{ gray, gray, gray } : RasterColorValues{ 0.0, 0.0, 0.0, 1.0 - gray };
    }

    if (from.model == Model::RGB)
    {
        if (to.model == Model::Gray)
        {
            return { 0.3 * values.at(0) + 0.59 * values.at(1) + 0.11 * values.at(2) };
        }

        const double c = 1.0 - values.at(0);
        const double m = 1.0 - values.at(1);
        const double y = 1.0 - values.at(2);
        const double k = std::min({ c, m, y });
        return { c - k, m - k, y - k, k };
    }

    const double k = values.at(3);
    if (to.model == Model::Gray)
    {
        return { 1.0 - std::min(1.0, 0.3 * values.at(0) + 0.59 * values.at(1) + 0.11 * values.at(2) + k) };
    }
    return { 1.0 - std::min(1.0, values.at(0) + k), 1.0 - std::min(1.0, values.at(1) + k), 1.0 - std::min(1.0, values.at(2) + k) };
}

double RasterReferenceCompositor::getDeviceLuminosity(const RasterColorValues& values, const RasterColorSpace& space)
{
    return convertDeviceColor(values, space, RasterColorSpace::gray()).at(0);
}

RasterColorValues RasterReferenceCompositor::convert(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to) const
{
    if (from == to)
    {
        return values;
    }

    return m_settings.converter ? m_settings.converter(values, from, to) : convertDeviceColor(values, from, to);
}

RasterColorSpace RasterReferenceCompositor::getEffectiveSpace(const RasterColorSpace& space, const Spaces& spaces)
{
    if (space.isDevice())
    {
        for (auto it = spaces.rbegin(); it != spaces.rend(); ++it)
        {
            if (!it->isDevice() && it->model == space.model)
            {
                return *it;
            }
        }
    }
    return space;
}

RasterReferenceCompositor::ResolvedColor RasterReferenceCompositor::resolveColor(const RasterSourceColor& color, const Spaces& spaces, int overprintMode) const
{
    const RasterColorSpace& space = spaces.back();
    const size_t processCount = size_t(space.getComponentCount());
    const size_t spotCount = m_settings.spotInks.size();

    // What an object does not specify is painted as "nothing" (11.7.3)
    ResolvedColor result;
    result.process.assign(processCount, space.getUnpaintedValue());
    result.isProcessPainted.assign(processCount, false);
    result.spots.assign(spotCount, 0.0);
    result.isSpotPainted.assign(spotCount, false);

    if (color.kind == RasterSourceColor::Kind::Colorants)
    {
        if (color.colorants.size() == 1 && color.colorants.front().first == "All")
        {
            const double tint = color.colorants.front().second;
            result.process.assign(processCount, space.isSubtractive() ? tint : 1.0 - tint);
            result.isProcessPainted.assign(processCount, true);
            result.spots.assign(spotCount, tint);
            result.isSpotPainted.assign(spotCount, true);
            return result;
        }

        // The index of a colorant: a process component, or a spot ink behind them; -1 = not available
        static const std::array<QByteArray, 4> processNames = { "Cyan", "Magenta", "Yellow", "Black" };
        bool isEveryColorantNone = true;
        bool isEveryColorantAvailable = true;
        for (const auto& [name, tint] : color.colorants)
        {
            if (name == "None")
            {
                continue;
            }
            isEveryColorantNone = false;

            const auto itProcess = std::find(processNames.cbegin(), processNames.cend(), name);
            const auto itSpot = std::find(m_settings.spotInks.cbegin(), m_settings.spotInks.cend(), name);
            if (itProcess != processNames.cend())
            {
                if (space.model != RasterColorSpace::Model::CMYK)
                {
                    isEveryColorantAvailable = false;
                    break;
                }
                const size_t index = size_t(std::distance(processNames.cbegin(), itProcess));
                result.process[index] = tint;
                result.isProcessPainted[index] = true;
            }
            else if (itSpot != m_settings.spotInks.cend())
            {
                const size_t index = size_t(std::distance(m_settings.spotInks.cbegin(), itSpot));
                result.spots[index] = tint;
                result.isSpotPainted[index] = true;
            }
            else
            {
                isEveryColorantAvailable = false;
                break;
            }
        }

        if (isEveryColorantNone)
        {
            result.isPainting = false;
            return result;
        }

        if (isEveryColorantAvailable)
        {
            return result;
        }

        // One missing colorant sends the whole color to the alternate space (8.6.6.5)
        result.spots.assign(spotCount, 0.0);
        result.isSpotPainted.assign(spotCount, false);
    }

    result.process = convert(color.values, getEffectiveSpace(color.space, spaces), space);
    result.isProcessPainted.assign(processCount, true);

    // Table 146, the first row: the component 0 of a color given directly in DeviceCMYK keeps the backdrop
    const bool isDirectDeviceCMYK = color.kind == RasterSourceColor::Kind::Process && !color.isSampled &&
                                    color.space == RasterColorSpace::cmyk() && space.model == RasterColorSpace::Model::CMYK;
    if (overprintMode == 1 && isDirectDeviceCMYK)
    {
        for (size_t i = 0; i < processCount; ++i)
        {
            result.isProcessPainted[i] = color.values[i] != 0.0;
        }
    }

    return result;
}

void RasterReferenceCompositor::blend(RasterBlendMode mode, const RasterColorSpace& space, const Result& backdrop, const Result& source, Result* result) const
{
    auto complement = [](RasterColorValues values)
    {
        for (double& value : values)
        {
            value = 1.0 - value;
        }
        return values;
    };

    // The process components
    result->isIllConditioned = false;
    const RasterColorValues cb = space.isSubtractive() ? complement(backdrop.process) : backdrop.process;
    const RasterColorValues cs = space.isSubtractive() ? complement(source.process) : source.process;
    RasterColorValues cr(cs.size(), 0.0);

    if (RasterReferenceBlend::isSeparable(mode))
    {
        for (size_t i = 0; i < cs.size(); ++i)
        {
            cr[i] = RasterReferenceBlend::blendComponent(mode, cb[i], cs[i]);
            result->isIllConditioned = result->isIllConditioned || RasterReferenceBlend::isIllConditioned(mode, cb[i], cs[i]);
        }
    }
    else if (space.model == RasterColorSpace::Model::Gray)
    {
        // By the conversion to RGB and back (11.3.5.3); the weights of the luminosity add up to 1
        const RasterColorValues rgb = RasterReferenceBlend::blendRgb(mode, { cb[0], cb[0], cb[0] }, { cs[0], cs[0], cs[0] });
        cr[0] = RasterReferenceBlend::getLuminosity(rgb);
    }
    else
    {
        // The complements of C, M, Y are red, green and blue; the black has a rule of its own (11.3.5.3)
        const RasterColorValues rgb = RasterReferenceBlend::blendRgb(mode, { cb[0], cb[1], cb[2] }, { cs[0], cs[1], cs[2] });
        std::copy(rgb.cbegin(), rgb.cend(), cr.begin());
        result->isIllConditioned = RasterReferenceBlend::isIllConditionedRgb(mode, { cb[0], cb[1], cb[2] }, { cs[0], cs[1], cs[2] });
        if (space.model == RasterColorSpace::Model::CMYK)
        {
            cr[3] = mode == RasterBlendMode::Luminosity ? cs[3] : cb[3];
        }
    }

    result->process = space.isSubtractive() ? complement(cr) : cr;

    // The spot inks are tints
    const RasterBlendMode spotMode = RasterReferenceBlend::getSpotMode(mode);
    result->spots.resize(source.spots.size());
    for (size_t i = 0; i < source.spots.size(); ++i)
    {
        result->spots[i] = 1.0 - RasterReferenceBlend::blendComponent(spotMode, 1.0 - backdrop.spots[i], 1.0 - source.spots[i]);
        result->isIllConditioned = result->isIllConditioned || RasterReferenceBlend::isIllConditioned(spotMode, 1.0 - backdrop.spots[i], 1.0 - source.spots[i]);
    }
}

double RasterReferenceCompositor::getMaskValue(const RasterReferenceMask& mask, bool* isIllConditioned) const
{
    // The spot inks are not available in the group of a mask (11.6.5.1)
    Settings settings = m_settings;
    settings.pageSpace = mask.group.colorSpace.value_or(m_settings.pageSpace);
    settings.spotInks.clear();
    const RasterReferenceCompositor compositor(settings);
    const RasterColorSpace& space = settings.pageSpace;

    Result backdrop;
    double value = 0.0;
    if (mask.type == RasterReferenceMask::Type::Alpha)
    {
        // The backdrop has no influence on the alpha, neither have the colors
        backdrop.process = space.getBlack();
        value = compositor.compositeGroup(backdrop, mask.group.elements, mask.group.isIsolated, mask.group.isKnockout, { space }).alpha;
    }
    else
    {
        backdrop.process = mask.backdrop.empty() ? space.getBlack() : mask.backdrop;
        backdrop.alpha = 1.0;
        backdrop.shape = 1.0;

        const Result group = compositor.compositeGroup(backdrop, mask.group.elements, mask.group.isIsolated, mask.group.isKnockout, { space });
        if (isIllConditioned && group.isIllConditioned)
        {
            *isIllConditioned = true;
        }
        const RasterColorValues color = compositor.compositeOnPaper(group, backdrop.process);
        value = !space.isDevice() && m_settings.luminosity ? m_settings.luminosity(color, space) : getDeviceLuminosity(color, space);
    }

    if (mask.transfer)
    {
        value = mask.transfer(value);
    }
    return std::clamp(value, 0.0, 1.0);
}

RasterReferenceCompositor::Result RasterReferenceCompositor::compositeGroup(const Result& backdrop, const std::vector<RasterReferenceElement>& elements, bool isIsolated, bool isKnockout, const Spaces& spaces) const
{
    const RasterColorSpace& space = spaces.back();
    const size_t processCount = size_t(space.getComponentCount());
    const size_t spotCount = m_settings.spotInks.size();

    // The initial backdrop: the color C_0 and the alpha a_0
    Result initial = backdrop;
    initial.spots.resize(spotCount, 0.0);
    if (isIsolated)
    {
        initial.process.assign(processCount, 0.0);
        initial.spots.assign(spotCount, 0.0);
        initial.alpha = 0.0;
    }
    const double a0 = initial.alpha;

    // The accumulated color with the backdrop C_i, the alpha a_i, and the shape and the alpha of the group f_gi, a_gi
    Result current = initial;
    double fg = 0.0;
    double ag = 0.0;
    bool isIllConditioned = false;

    for (const RasterReferenceElement& originalElement : elements)
    {
        RasterReferenceElement element = originalElement;

        if (element.type == RasterReferenceElement::Type::Object && element.isOverprint && element.blendMode != RasterBlendMode::Normal)
        {
            // The implicit group of 11.7.4.3: the object is painted by the special blend function into a non-isolated,
            // non-knockout group, which is then painted by the blend mode of the graphics state
            RasterReferenceElement object = element;
            object.blendMode = RasterBlendMode::Normal;
            object.alpha = 1.0;
            object.softMask = nullptr;
            object.imageMask = std::nullopt;
            object.clip = 1.0;

            element.type = RasterReferenceElement::Type::Group;
            element.isIsolated = false;
            element.isKnockout = false;
            element.colorSpace = std::nullopt;
            element.elements = { object };
        }

        // The backdrop of the element: C_b, a_b, a_gb with b = 0 in a knockout group, else i - 1
        const Result& elementBackdrop = isKnockout ? initial : current;
        const double ab = elementBackdrop.alpha;
        const double agb = isKnockout ? 0.0 : ag;

        // C_s, f_j, a_j
        Result source;
        std::vector<bool> isProcessPainted(processCount, true);
        std::vector<bool> isSpotPainted(spotCount, true);
        if (element.type == RasterReferenceElement::Type::Group)
        {
            // Only an isolated group has a space of its own (11.6.6)
            Spaces elementSpaces = spaces;
            elementSpaces.push_back(element.isIsolated && element.colorSpace ? getEffectiveSpace(*element.colorSpace, spaces) : space);
            source = element.isAreaSum ? compositeAreas(elementBackdrop, element, elementSpaces) : compositeGroup(elementBackdrop, element.elements, element.isIsolated, element.isKnockout, elementSpaces);
            source.process = convert(source.process, elementSpaces.back(), space);
        }
        else
        {
            const ResolvedColor color = resolveColor(element.color, spaces, element.overprintMode);
            if (!color.isPainting)
            {
                continue;
            }
            source.process = color.process;
            source.spots = color.spots;
            source.shape = element.shape;
            source.alpha = element.shape;
            if (element.isOverprint)
            {
                isProcessPainted = color.isProcessPainted;
                isSpotPainted = color.isSpotPainted;
            }
        }
        source.shape *= element.clip;
        source.alpha *= element.clip;

        // f_m, q_m, f_k, q_k
        double maskValue = 1.0;
        if (element.imageMask)
        {
            maskValue = *element.imageMask;
        }
        else if (element.softMask)
        {
            maskValue = getMaskValue(*element.softMask, &isIllConditioned);
        }
        const double fm = element.isAlphaShape ? maskValue : 1.0;
        const double qm = element.isAlphaShape ? 1.0 : maskValue;
        const double fk = element.isAlphaShape ? element.alpha : 1.0;
        const double qk = element.isAlphaShape ? 1.0 : element.alpha;

        const double fs = source.shape * fm * fk;
        const double as = source.alpha * (fm * qm) * (fk * qk);

        // The blend function; a component that the overprint keeps has the value of the backdrop
        Result blended;
        blend(element.blendMode, space, elementBackdrop, source, &blended);
        constexpr double VISIBLE_WEIGHT = 1e-5;
        isIllConditioned = isIllConditioned || (blended.isIllConditioned && ab * as > VISIBLE_WEIGHT) || (source.isIllConditioned && as > VISIBLE_WEIGHT);
        for (size_t i = 0; i < processCount; ++i)
        {
            if (!isProcessPainted[i])
            {
                blended.process[i] = elementBackdrop.process[i];
            }
        }
        for (size_t i = 0; i < spotCount; ++i)
        {
            if (!isSpotPainted[i])
            {
                blended.spots[i] = elementBackdrop.spots[i];
            }
        }

        // f_gi, a_gi, a_i
        fg = unite(fg, fs);
        ag = (1.0 - fs) * ag + (fs - as) * agb + as;
        const double previousAlpha = current.alpha;
        const double alpha = unite(a0, ag);

        // C_t, C_i; an undefined color (the alpha 0) gets the value 0
        auto compositeComponent = [&](double previous, double cb, double cs, double b)
        {
            const double ct = (fs - as) * ab * cb + as * ((1.0 - ab) * cs + ab * b);
            return alpha > 0.0 ? ((1.0 - fs) * previousAlpha * previous + ct) / alpha : 0.0;
        };

        Result next;
        next.alpha = alpha;
        next.process.resize(processCount);
        next.spots.resize(spotCount);
        for (size_t i = 0; i < processCount; ++i)
        {
            next.process[i] = compositeComponent(current.process[i], elementBackdrop.process[i], source.process[i], blended.process[i]);
        }
        for (size_t i = 0; i < spotCount; ++i)
        {
            next.spots[i] = compositeComponent(current.spots[i], elementBackdrop.spots[i], source.spots[i], blended.spots[i]);
        }
        current = std::move(next);
    }

    // The result without the backdrop
    Result result;
    result.shape = fg;
    result.alpha = ag;
    result.isIllConditioned = isIllConditioned;
    result.process.resize(processCount);
    result.spots.resize(spotCount);
    auto removeBackdrop = [&](double cn, double c0) { return ag > 0.0 ? cn + (cn - c0) * (a0 / ag - a0) : 0.0; };
    for (size_t i = 0; i < processCount; ++i)
    {
        result.process[i] = removeBackdrop(current.process[i], initial.process[i]);
    }
    for (size_t i = 0; i < spotCount; ++i)
    {
        result.spots[i] = removeBackdrop(current.spots[i], initial.spots[i]);
    }
    return result;
}

RasterReferenceCompositor::Result RasterReferenceCompositor::compositeAreas(const Result& backdrop, const RasterReferenceElement& areaSum, const Spaces& spaces) const
{
    // The means of the shape, of the alpha and of the color times alpha
    Result sum;
    sum.process.resize(size_t(spaces.back().getComponentCount()), 0.0);
    sum.spots.resize(m_settings.spotInks.size(), 0.0);
    double areaCount = 0.0;
    for (const RasterReferenceElement& area : areaSum.elements)
    {
        areaCount += area.clip;
        const Result result = compositeGroup(backdrop, area.elements, false, false, spaces);
        const double weight = area.clip * result.alpha;
        sum.shape += area.clip * result.shape;
        sum.alpha += weight;
        sum.isIllConditioned = sum.isIllConditioned || result.isIllConditioned;
        std::transform(sum.process.cbegin(), sum.process.cend(), result.process.cbegin(), sum.process.begin(), [weight](double value, double color) { return value + weight * color; });
        std::transform(sum.spots.cbegin(), sum.spots.cend(), result.spots.cbegin(), sum.spots.begin(), [weight](double value, double color) { return value + weight * color; });
    }
    for (RasterColorValues* values : { &sum.process, &sum.spots })
    {
        for (double& value : *values)
        {
            value = sum.alpha > 0.0 ? value / sum.alpha : 0.0;
        }
    }

    // Only areas with a narrow common strip can be more than the pixel
    if (!areaSum.hasStrip && areaCount > 1.0 + 1e-9)
    {
        throw std::logic_error("the cells of a pattern cover a part of a pixel twice");
    }
    const double divisor = std::max(sum.shape, 1.0);
    sum.shape /= divisor;
    sum.alpha /= divisor;
    return sum;
}

RasterReferenceCompositor::Result RasterReferenceCompositor::compositePage(const std::vector<RasterReferenceElement>& elements, bool isKnockout) const
{
    return compositeGroup(Result(), elements, true, isKnockout, { m_settings.pageSpace });
}

RasterColorValues RasterReferenceCompositor::compositeOnPaper(const Result& page, const RasterColorValues& paper) const
{
    RasterColorValues result = paper;
    for (size_t i = 0; i < paper.size(); ++i)
    {
        result[i] = (1.0 - page.alpha) * paper[i] + page.alpha * page.process.at(i);
    }
    return result;
}

RasterColorValues RasterReferenceCompositor::compositeOnWhitePaperRgb(const Result& page) const
{
    Result converted = page;
    converted.process = convert(page.process, m_settings.pageSpace, RasterColorSpace::rgb());
    return compositeOnPaper(converted, { 1.0, 1.0, 1.0 });
}

}   // namespace pdftest
