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

#ifndef PDFRASTERCOLORS_H
#define PDFRASTERCOLORS_H

#include "pdfglobal.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"

#include <QByteArray>
#include <QStringList>

#include <algorithm>
#include <array>
#include <compare>
#include <memory>
#include <utility>
#include <vector>

namespace pdf
{

class PDFGraphicsKernelMemory;

// The planes of the new renderer (roadmap/transparency-renderer-speed.md, chapter 3): every plane of a color has tints, that is
// also the complements of the components of a gray and an RGB space, multiplied by the alpha. So "nothing is painted" is
// zero in every plane, and a plane that nobody has painted does not exist. The first components are those of the blending
// space, the spot inks are always behind MAXIMUM_PROCESS of them. So an ink has the same number in every group.

/// The numbers of the planes of colors
struct PDFRasterComponents
{
    static constexpr int MAXIMUM_PROCESS = 4;
    static constexpr int MAXIMUM_INKS = 32;
    static constexpr int MAXIMUM = MAXIMUM_PROCESS + MAXIMUM_INKS;

    /// A bit for each component
    using Mask = quint64;

    static constexpr Mask getMask(int component) { return Mask(1) << component; }

    /// The number of the plane of a spot ink
    static constexpr int getInk(int ink) { return MAXIMUM_PROCESS + ink; }

    /// All planes of a group: the components of its space and the inks
    static constexpr Mask getAll(int processCount, int inkCount) { return (getMask(processCount) - 1) | ((getMask(inkCount) - 1) << MAXIMUM_PROCESS); }
};

/// How a color is converted: the parameters of the graphic state at the moment of its painting (8.6.5.8, 8.6.5.9)
struct PDFRasterConversionMode
{
    PDFRasterConversionMode() = default;
    PDFRasterConversionMode(RenderingIntent renderingIntent, BlackPointCompensationMode compensation = BlackPointCompensationMode::Default) :
        intent(renderingIntent),
        blackPointCompensation(compensation)
    {

    }

    RenderingIntent intent = RenderingIntent::RelativeColorimetric;
    BlackPointCompensationMode blackPointCompensation = BlackPointCompensationMode::Default;

    auto operator<=>(const PDFRasterConversionMode&) const = default;
};

/// Help for the spaces of the groups and of the colors
class PDF4QTLIBCORESHARED_EXPORT PDFRasterColorSpaceHelper
{
public:
    PDFRasterColorSpaceHelper() = delete;

    static bool isDevice(const PDFAbstractColorSpace* space);

    /// The device space with the same number of components as a blending space, which has 1, 3 or 4
    static PDFColorSpacePointer createDevice(size_t componentCount);

    /// Can a group be composited in the space (11.3.4)?
    static bool isBlendingSpace(const PDFColorSpacePointer& space) { return space && space->isBlendColorSpace(); }

    /// Limits the value to 0 ... 1, not a number gives 0
    template<typename Value>
    static Value clamp(Value value) { return value > Value(0) ? std::min(value, Value(1)) : Value(0); }

    /// Has a color of the space to be converted to another space first? /All is painted without its alternate space.
    static bool hasNextSpace(const PDFAbstractColorSpace* space);

    /// The base space of an Indexed space, the alternate space of a Separation or DeviceN space
    static PDFColorSpacePointer getNextSpace(const PDFAbstractColorSpace* space);

    /// Converts the colors to this space
    static std::vector<PDFColorComponent> convertToNextSpace(const PDFAbstractColorSpace* space, const PDFColorBuffer& colors);
};

/// Conversion of colors from one blending space to another one, by the color management. A space that it cannot convert is
/// replaced by the device space with the same number of components. Immutable, for more threads.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterColorConversion
{
public:
    explicit PDFRasterColorConversion(PDFColorSpacePointer source, PDFColorSpacePointer target, PDFCMSPointer cms, PDFRasterConversionMode mode);

    /// Are both spaces the same?
    bool isIdentity() const { return m_isIdentity; }

    int getSourceCount() const { return m_sourceCount; }
    int getTargetCount() const { return m_targetCount; }

    /// Converts the rows of the colors times alpha to the rows of the colors (tints, not multiplied by the alpha). Only the
    /// pixels with an alpha over 0 are converted, and equal pixels mostly once; the others get 0.
    /// \param colors Planes of the source components, nullptr = zero
    /// \param alpha Plane of the alpha
    /// \param target Planes of the target components
    /// \param rowLength Distance of two rows of all planes
    /// \param count Number of the pixels of a row, a multiple of 16
    /// \param rowCount Number of the rows
    /// \param memory Memory with at least getMemorySize free bytes
    void convert(const float* const* colors, const float* alpha, float* const* target, int rowLength, int count, int rowCount, PDFGraphicsKernelMemory& memory) const;

    /// Size of the working memory of \p convert in bytes for \p count rows of \p count pixels at most
    qint64 getMemorySize(int count) const;

    /// Converts one color as PDF writes it: gray to CMYK is K = 1 - gray (10.4.2.3), the others are done by the color management
    /// \returns false, if it is not possible
    static bool convertColors(const PDFAbstractColorSpace* source, const PDFAbstractColorSpace* target, const PDFCMS* cms, PDFRasterConversionMode mode, PDFColorBuffer input, PDFColorBuffer output);

private:
    /// Finds the pixels of a row that differ from the previous one (not zero)
    void findChanges(int* changes, const float* const* colors, const float* alpha, qsizetype offset, int count) const;

    PDFColorSpacePointer m_source;
    PDFColorSpacePointer m_target;
    PDFCMSPointer m_cms;
    PDFRasterConversionMode m_mode;
    int m_sourceCount = 0;
    int m_targetCount = 0;
    bool m_isIdentity = false;
};

/// The colors of a group, the target of the colors of the objects in it
struct PDF4QTLIBCORESHARED_EXPORT PDFRasterGroupColors
{
    std::vector<PDFColorSpacePointer> spaces;   ///< Blending spaces of all groups from the page to this one, which is the last (at least one)
    std::vector<QByteArray> inks;               ///< Spot inks of the output; empty inside of a soft mask (11.6.5.1)
    PDFCMSPointer cms;

    const PDFColorSpacePointer& getSpace() const { return spaces.back(); }
    int getProcessCount() const { return int(spaces.back()->getColorComponentCount()); }
    PDFRasterComponents::Mask getComponents() const { return PDFRasterComponents::getAll(getProcessCount(), int(inks.size())); }

    /// A device space in a group with a CIE-based space of the same kind is this space (11.7.2)
    PDFColorSpacePointer getEffectiveSpace(const PDFColorSpacePointer& space) const;
};

using PDFRasterGroupColorsPointer = std::shared_ptr<const PDFRasterGroupColors>;

/// How the colors of one color space - of an object, an image or a shading - are painted in a group:
///  - Separation and DeviceN with colorants that are all inks of the output or process colorants of the group: directly these planes;
///    with a missing one through the alternate space (8.6.6.4, 8.6.6.5); /All paints all planes, /None nothing;
///  - an Indexed space through its base space;
///  - the other spaces through the color management to all process components of the group.
/// Components that are not painted are 0 without the overprint and keep the backdrop with it (11.7.3, Table 146). It is immutable,
/// more threads use it at once.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterObjectColorConversion
{
public:
    using Mask = PDFRasterComponents::Mask;
    using Tints = std::array<float, PDFRasterComponents::MAXIMUM>;

    /// \param space Color space of the colors, not a pattern
    /// \param group Group with the object (PDFRasterSourceFactory::Request::groupColors)
    /// \param mode Conversion of the object
    explicit PDFRasterObjectColorConversion(PDFColorSpacePointer space, PDFRasterGroupColorsPointer group, PDFRasterConversionMode mode);

    /// False for the colorant /None: the object has no effect at all
    bool isPainted() const { return m_components != 0; }

    /// Planes that the colors paint; the other planes of the group are kept by the overprint. It is also the result of
    /// PDFRasterSource::getComponents and getPaintedComponents.
    Mask getComponents() const { return m_components; }

    /// Process components that the nonzero overprint mode keeps for a color given directly in DeviceCMYK (OPM 1; 8.6.7, Table 146, the first
    /// row). It is not for images and shadings.
    /// \param color Components of the color
    /// \param isDefaultCmyk The color was given in DeviceCMYK and /DefaultCMYK has replaced the space. When it is the space of the group, nothing
    ///        is converted, so the color is as if it were given directly in DeviceCMYK (the implicit conversion of 8.6.5.7).
    Mask getZeroComponents(const PDFColorComponent* color, bool isDefaultCmyk = false) const;

    /// Errors of the color management, which does not convert the space; the colors go through the RGB color of the normal view then. A source of
    /// colors reports them; those of a color set by an operator are reported by the recording of the scene.
    const QStringList& getErrors() const { return m_errors; }

    /// Components of a color of the space
    int getSourceCount() const { return m_sourceCount; }

    /// Is a tint only a component of the color or its complement? Then nothing is computed for a color.
    bool isDirect() const { return m_steps.empty() && !m_sources.empty() && m_isUnitRange; }

    /// Tints of one color, 0 in the planes that are not painted
    Tints getTints(const PDFColorComponent* color) const;

    /// Converts colors, an equal one mostly once
    /// \param colors Colors one after another with getSourceCount values each, as PDF writes them (after /Decode, any finite values); it
    ///        starts at a multiple of 64 bytes. A value out of the range of the space is replaced by the nearest valid one.
    /// \param planes Planes by the numbers of PDFRasterComponents, aligned: each one gets \p count tints, not multiplied by an alpha. Only the
    ///        painted components are written, nullptr = it is not needed.
    /// \param count Number of the colors, a multiple of 16; the more of them at once, the more equal ones are found
    /// \param memory Memory with at least getMemorySize free bytes
    void convert(const float* colors, float* const* planes, int count, PDFGraphicsKernelMemory& memory) const;

    /// Size of the working memory of \p convert in bytes for at most \p count colors
    qint64 getMemorySize(int count) const;

private:
    /// Result of an attempt to find all colorants of the space among the planes
    enum class Colorants
    {
        None,
        Planes,
        Alternate
    };

    Colorants findColorants(const PDFAbstractColorSpace* space);

    /// Limits the components of the last space to the nearest valid values (8.6.4, 8.6.5.5, 8.6.5.6). The color management would extrapolate.
    void limitColors(PDFColorBuffer colors) const;

    /// The colors go through the alternate space, or are of a device or a CIE-based space
    void setConversion(PDFColorSpacePointer space);

    /// Converts colors one after another to the tints of the planes of \p m_targets one after another
    void convertColors(PDFColorBuffer colors, float* tints) const;

    PDFRasterGroupColorsPointer m_group;
    PDFRasterConversionMode m_mode;
    Mask m_components = 0;
    int m_sourceCount = 0;
    bool m_isDirectCmyk = false;
    bool m_isGroupSpace = false;                ///< The colors are given in the space of the group

    /// Indexed, Separation and DeviceN spaces that are converted to the next one
    std::vector<PDFColorSpacePointer> m_steps;
    PDFColorSpacePointer m_space;               ///< The last space, if it is converted by the color management
    PDFColorSpacePointer m_target;
    std::vector<std::pair<float, float>> m_ranges;  ///< Of the components of m_space
    bool m_isUnitRange = true;                  ///< All ranges are 0 to 1
    bool m_isDisplayColor = false;              ///< The color management does not know the space: through the RGB color of the normal view
    QStringList m_errors;

    std::vector<int> m_targets;                 ///< Painted planes
    std::vector<int> m_sources;                 ///< For each painted plane the component of the last space, -1 = zero; empty = by the color management
    bool m_isComplement = false;                ///< The components are additive
};

}   // namespace pdf

#endif // PDFRASTERCOLORS_H
