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

#ifndef RASTERTESTREFERENCE_H
#define RASTERTESTREFERENCE_H

// The reference compositor of the tests of the transparency renderer (roadmap/transparency-renderer-speed.md,
// chapter 7): the transparent imaging model of ISO 32000-2, clause 11, computed for ONE point of the page, in
// double precision, by the general formulas of 11.4.8 as they stand - with the color of the group mixed with the
// backdrop, the divisions by the alpha and the removal of the backdrop at the end. The shortened formulas of the
// chapter 3 and the shortcuts of the chapter 4 of that document are used nowhere here: this code is the independent
// check of them.
//
// It shares no code with Pdf4QtLibCore: only the standard library and Qt6::Core (QByteArray) are used.
//
// Colors are kept as PDF writes them: 0 - 1, additive in a gray and an RGB space, tints in a CMYK space and of a spot
// ink. They are complemented only around the blend function (11.3.4).
//
// Readings of the text, where it leaves a question open:
//  - R1. The hard clip is a part of the object shape (11.5.1, NOTE 2 calls it a mask of shapes); a group and an implicit
//        group get it once, as a whole. So does a text object with text knockout: the clip cannot change inside of it.
//  - R2. A mask of an image (/SMask) stands in the place of the soft mask of the graphics state (11.6.4.3), so AIS
//        decides about it too.
//  - R3. A combined fill and stroke with overprint and equal alphas (11.7.4.4, first item): the soft mask of the
//        graphics state is applied together with the alpha to the group, not to its two parts.
//  - R4. An object painted with overprint and a blend mode other than Normal (11.7.4.3): the alpha and the mask belong
//        to the implicit group. Applied to the object inside of it, they give the same result.
//  - R5. A Separation or DeviceN color that reverts to its alternate space DeviceCMYK is not a color given directly in
//        DeviceCMYK, so OPM 1 does not apply to it (8.6.7; Table 146, "other cases of DeviceCMYK"), but all its
//        process components are specified (11.7.4.3, NOTE 2).
//  - R6. OPM 1 applies in every group with a blending space of the CMYK kind, also with a profile: 11.7.2 keeps the full
//        semantics of DeviceCMYK for objects given in it.
//  - R7. The overprint of an object painted by a shading pattern or by sh is decided by the color space of the shading;
//        an object painted by a tiling pattern gets the color of a group, so its overprint has no effect (Table 146, last
//        row). The objects inside of the cell use the overprint of their own graphics state.
//  - R8. The colorants Cyan, Magenta, Yellow and Black of a Separation or DeviceN space are the process components of any
//        blending space of the CMYK kind (11.7.2); in a gray or an RGB one the color reverts to its alternate space.
//  - R9. The conversion of DeviceCMYK to RGB is that of 10.4.2.5, 1 - min(1, c + k) (owner 2026-12-28). It is only in
//        convertDeviceColor. The cases of the catalog compare the process colors of a CMYK page too, which do not need it.
//
// The blend functions ColorDodge, ColorBurn, Hue and Saturation have a jump, or divide by a small difference of colors. A
// difference up to RasterReferenceBlend::DEAD_ZONE is taken for a rounding of this code. Where the inputs are so near to
// a jump that also a correct renderer in 32-bit floats can give another color, the result is marked (isIllConditioned).

#include <QByteArray>

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace pdftest
{

/// The blend modes of ISO 32000-2, Tables 134 and 135 (Compatible is the same as Normal and has no value of its own)
enum class RasterBlendMode
{
    Normal,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    ColorDodge,
    ColorBurn,
    HardLight,
    SoftLight,
    Difference,
    Exclusion,
    Hue,
    Saturation,
    Color,
    Luminosity
};

/// Values of the components of a color
using RasterColorValues = std::vector<double>;

/// The blend functions of ISO 32000-2, 11.3.5. All arguments and results are additive values.
class RasterReferenceBlend
{
public:
    RasterReferenceBlend() = delete;

    /// Differences up to this number come from the rounding of doubles: a color 1e-17 is 0 for ColorDodge, two components
    /// that differ by 1e-17 are equal for SetSat
    static constexpr double DEAD_ZONE = 1e-9;

    /// All 16 blend modes
    static const std::vector<RasterBlendMode>& getAllModes();

    /// The name of the blend mode in a PDF file (the value of /BM)
    static QByteArray getName(RasterBlendMode mode);

    /// Is it a mode of Table 134?
    static bool isSeparable(RasterBlendMode mode);

    /// Is B(1, 1) = 1? (11.7.4.2; all separable modes but Difference and Exclusion)
    static bool isWhitePreserving(RasterBlendMode mode);

    /// The mode used for the spot inks: a mode that is not separable or not white-preserving is replaced by Normal
    /// (11.7.4.2)
    static RasterBlendMode getSpotMode(RasterBlendMode mode);

    /// The blend function of a separable mode for one component
    static double blendComponent(RasterBlendMode mode, double cb, double cs);

    /// The blend function of a nonseparable mode for red, green and blue
    static RasterColorValues blendRgb(RasterBlendMode mode, const RasterColorValues& cb, const RasterColorValues& cs);

    /// The luminosity of a color, the weights 0.3, 0.59, 0.11 (11.3.5.3)
    static double getLuminosity(const RasterColorValues& rgb);

    /// Is the separable function so steep at this place that an error of a few units of 1e-6 is visible in its result?
    static bool isIllConditioned(RasterBlendMode mode, double cb, double cs);

    /// The same for a nonseparable mode: a nearly neutral color, whose saturation is magnified by SetSat
    static bool isIllConditionedRgb(RasterBlendMode mode, const RasterColorValues& cb, const RasterColorValues& cs);

private:
    static RasterColorValues setLuminosity(const RasterColorValues& color, double luminosity);
    static RasterColorValues clipColor(const RasterColorValues& color);
    static double getSaturation(const RasterColorValues& color);
    static RasterColorValues setSaturation(const RasterColorValues& color, double saturation);
};

/// A blending color space: one of the three device spaces, or a CIE-based space of the same kind (a profile of the test)
struct RasterColorSpace
{
    enum class Model
    {
        Gray,
        RGB,
        CMYK
    };

    Model model = Model::RGB;

    /// The name of the profile of a CIE-based space, empty for a device space
    QByteArray profile;

    static RasterColorSpace gray() { return RasterColorSpace{ Model::Gray, QByteArray() }; }
    static RasterColorSpace rgb() { return RasterColorSpace{ Model::RGB, QByteArray() }; }
    static RasterColorSpace cmyk() { return RasterColorSpace{ Model::CMYK, QByteArray() }; }
    static RasterColorSpace cie(Model model, QByteArray profile) { return RasterColorSpace{ model, std::move(profile) }; }

    int getComponentCount() const;
    bool isSubtractive() const { return model == Model::CMYK; }
    bool isDevice() const { return profile.isEmpty(); }

    /// The value of a component that means "nothing is painted here": the tint 0, or the additive value 1 (11.7.3)
    double getUnpaintedValue() const { return isSubtractive() ? 0.0 : 1.0; }

    /// The initial color of the space - black (8.6.8, Table 142 for /BC)
    RasterColorValues getBlack() const;

    bool operator==(const RasterColorSpace& other) const = default;
};

/// The color of an elementary object
struct RasterSourceColor
{
    enum class Kind
    {
        Process,    ///< A color of a device or a CIE-based space
        Colorants   ///< A color of a Separation or a DeviceN space
    };

    Kind kind = Kind::Process;

    /// The space of \p values; for the colorants the alternate space
    RasterColorSpace space;

    /// The components; for the colorants the color in the alternate space (the result of the tint transformation)
    RasterColorValues values;

    /// The names and the tints of the colorants (also /All, /None and the names of the process colorants)
    std::vector<std::pair<QByteArray, double>> colorants;

    /// The color does not come from the current color, but from an image or a shading (OPM 1 has no effect, 8.6.7)
    bool isSampled = false;

    static RasterSourceColor process(RasterColorSpace space, RasterColorValues values);
    static RasterSourceColor gray(double gray) { return process(RasterColorSpace::gray(), { gray }); }
    static RasterSourceColor rgb(double r, double g, double b) { return process(RasterColorSpace::rgb(), { r, g, b }); }
    static RasterSourceColor cmyk(double c, double m, double y, double k) { return process(RasterColorSpace::cmyk(), { c, m, y, k }); }
    static RasterSourceColor separation(QByteArray name, double tint, RasterColorSpace alternateSpace, RasterColorValues alternateValues);
    static RasterSourceColor deviceN(std::vector<std::pair<QByteArray, double>> colorants, RasterColorSpace alternateSpace, RasterColorValues alternateValues);

    /// The same color coming from an image or a shading
    RasterSourceColor sampled() const;
};

struct RasterReferenceMask;

/// The parameters of the graphics state that matter for the compositing, at one point
struct RasterReferenceState
{
    RasterBlendMode blendMode = RasterBlendMode::Normal;

    double fillAlpha = 1.0;                                 ///< ca
    double strokeAlpha = 1.0;                               ///< CA
    bool isAlphaShape = false;                              ///< AIS
    std::shared_ptr<const RasterReferenceMask> softMask;    ///< SMask, null for /None
    bool isFillOverprint = false;                           ///< op
    bool isStrokeOverprint = false;                         ///< OP
    int overprintMode = 0;                                  ///< OPM
    double clip = 1.0;                                      ///< Coverage of the clipping path
};

/// One element of a group at one point of the page (11.4.3)
struct RasterReferenceElement
{
    enum class Type
    {
        Object,     ///< An elementary object
        Group       ///< A group, explicit or implicit
    };

    Type type = Type::Object;

    // An elementary object

    double shape = 1.0;             ///< Object shape; the object opacity is always 1 (11.6.4.2)
    RasterSourceColor color;
    bool isOverprint = false;
    int overprintMode = 0;

    // A group

    bool isIsolated = false;
    bool isKnockout = false;
    std::optional<RasterColorSpace> colorSpace;     ///< /CS; ignored in a group that is not isolated
    std::vector<RasterReferenceElement> elements;

    /// Non-isolated groups that cover different parts of the pixel, their clip is this part: cells of a pattern beside each other. None of them sees
    /// another one, the results are added by the areas. If the sum is over 1, it is the mean of the groups.
    bool isAreaSum = false;

    /// Can the areas of the sum have a narrow common strip? Otherwise a sum of the areas over the pixel is an error of the test.
    bool hasStrip = false;

    // Both

    RasterBlendMode blendMode = RasterBlendMode::Normal;
    double alpha = 1.0;
    bool isAlphaShape = false;
    std::shared_ptr<const RasterReferenceMask> softMask;
    std::optional<double> imageMask;                ///< The value of the mask of an image, replaces softMask
    double clip = 1.0;

    /// The fill of a path (or a glyph) by a color
    static RasterReferenceElement fill(const RasterReferenceState& state, double shape, RasterSourceColor color);

    /// The stroke of a path (or a glyph) by a color
    static RasterReferenceElement stroke(const RasterReferenceState& state, double shape, RasterSourceColor color);

    /// The operators B, b and the text rendering modes 2, 6: one element, the implicit group of 11.7.4.4
    static RasterReferenceElement fillAndStroke(const RasterReferenceState& state, double fillShape, RasterSourceColor fillColor, double strokeShape, RasterSourceColor strokeColor);

    /// An image; \p imageMask is the value of its /SMask (a masked pixel of the other masks has the shape 0)
    static RasterReferenceElement image(const RasterReferenceState& state, double shape, RasterSourceColor color, std::optional<double> imageMask = std::nullopt);

    /// A transparency group XObject painted by Do (11.6.6)
    static RasterReferenceElement group(const RasterReferenceState& state, bool isIsolated, bool isKnockout, std::vector<RasterReferenceElement> elements, std::optional<RasterColorSpace> colorSpace = std::nullopt);

    /// A text object with text knockout (9.3.8); the glyphs carry the parameters of their graphics state but the clip,
    /// which belongs to the whole object (R1). With TK false the glyphs are elements of the parent, each with its clip, so
    /// nothing is created for them.
    static RasterReferenceElement textKnockout(std::vector<RasterReferenceElement> glyphs, double clip = 1.0);

    /// An object painted by a tiling pattern: \p cell are the elements of the cell at this point (11.6.7)
    static RasterReferenceElement tilingPattern(const RasterReferenceState& state, double shape, std::vector<RasterReferenceElement> cell, bool isStroke = false);

    /// An object painted by a shading pattern: the shading (\p shadingShape is 0, where it paints nothing) over its
    /// /Background (11.6.7). The result is one color of the space of the shading.
    static RasterReferenceElement shadingPattern(const RasterReferenceState& state, double shape, double shadingShape, RasterSourceColor shadingColor, std::optional<RasterSourceColor> background, bool isStroke = false);
};

/// A soft mask at one point (11.5, 11.6.5.1)
struct RasterReferenceMask
{
    enum class Type
    {
        Alpha,
        Luminosity
    };

    Type type = Type::Luminosity;

    /// The transparency group /G; its parameters of the graphics state are not used
    RasterReferenceElement group;

    /// /BC in the space of the group; empty = black
    RasterColorValues backdrop;

    /// /TR; empty = identity. The result is clamped to 0 - 1.
    std::function<double(double)> transfer;
};

/// The compositor
class RasterReferenceCompositor
{
public:
    /// The conversion of a color between two blending color spaces
    using Converter = std::function<RasterColorValues(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to)>;

    /// The luminosity of a color of a CIE-based space (Y of XYZ, 11.5.3)
    using Luminosity = std::function<double(const RasterColorValues& values, const RasterColorSpace& space)>;

    struct Settings
    {
        /// The blending space of the page group (11.4.7)
        RasterColorSpace pageSpace;

        /// The spot inks that are available on the output device
        std::vector<QByteArray> spotInks;

        /// The conversion; the default is convertDeviceColor
        Converter converter;

        /// The luminosity of a CIE-based space; the default is the one of the device space of the same kind
        Luminosity luminosity;
    };

    /// The result of a group: its color, shape and alpha without the backdrop. The color is undefined for the alpha 0.
    struct Result
    {
        RasterColorValues process;
        RasterColorValues spots;
        double shape = 0.0;
        double alpha = 0.0;

        /// A blend function was used near to its jump (RasterReferenceBlend::isIllConditioned), so a renderer may differ
        bool isIllConditioned = false;
    };

    explicit RasterReferenceCompositor(Settings settings);

    const Settings& getSettings() const { return m_settings; }

    /// The page group: isolated, without the paper (11.4.7)
    Result compositePage(const std::vector<RasterReferenceElement>& elements, bool isKnockout = false) const;

    /// The spaces of a group and of its ancestors, from the page group to the group itself
    using Spaces = std::vector<RasterColorSpace>;

    /// The function Composite of 11.4.8 for the elements of a group in the last space of \p spaces
    /// \param backdrop The backdrop of the group: its color and alpha
    Result compositeGroup(const Result& backdrop, const std::vector<RasterReferenceElement>& elements, bool isIsolated, bool isKnockout, const Spaces& spaces) const;

    /// The sum of groups that cover different parts of the pixel (RasterReferenceElement::isAreaSum)
    Result compositeAreas(const Result& backdrop, const RasterReferenceElement& areaSum, const Spaces& spaces) const;

    /// The value of a soft mask (11.5.2, 11.5.3)
    /// \param isIllConditioned Is set to true, if the value is ill-conditioned (Result::isIllConditioned)
    double getMaskValue(const RasterReferenceMask& mask, bool* isIllConditioned = nullptr) const;

    /// The result of the page group on an opaque paper of the color \p paper (of the space of the page group), 11.4.7
    RasterColorValues compositeOnPaper(const Result& page, const RasterColorValues& paper) const;

    /// The result of the page group on white paper, in RGB: the group is converted to RGB first, then composited with
    /// the paper. The spot inks must not be available (an additive device shows their alternate color).
    RasterColorValues compositeOnWhitePaperRgb(const Result& page) const;

    /// The simple conversions of 10.4.2 between device spaces. RGB to CMYK: black generation and undercolor removal are
    /// the identity. The only place of these conversions in the test base (R9).
    static RasterColorValues convertDeviceColor(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to);

    /// The luminosity of a color of a device space (11.5.3, 10.4.2.2, 10.4.2.3)
    static double getDeviceLuminosity(const RasterColorValues& values, const RasterColorSpace& space);

    /// The source color of an object in a group: all components, and which of them the color specifies
    struct ResolvedColor
    {
        bool isPainting = true;             ///< False for the colorant /None: the object has no effect
        RasterColorValues process;
        std::vector<bool> isProcessPainted; ///< Else the special blend function of 11.7.4.3 returns the backdrop
        RasterColorValues spots;
        std::vector<bool> isSpotPainted;
    };

    /// The source color of an object in a group of the last space of \p spaces (11.7.3, Table 146)
    ResolvedColor resolveColor(const RasterSourceColor& color, const Spaces& spaces, int overprintMode) const;

    /// A device space inside of a group (or of an ancestor) with a CIE-based space of the same kind is that space (11.7.2)
    static RasterColorSpace getEffectiveSpace(const RasterColorSpace& space, const Spaces& spaces);

private:
    static double unite(double b, double s) { return b + s - b * s; }

    /// The blend function of all components (values as PDF writes them)
    void blend(RasterBlendMode mode, const RasterColorSpace& space, const Result& backdrop, const Result& source, Result* result) const;

    RasterColorValues convert(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to) const;

    Settings m_settings;
};

}   // namespace pdftest

#endif // RASTERTESTREFERENCE_H
