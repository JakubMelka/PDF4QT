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

#ifndef PDFGRAPHICSKERNEL_H
#define PDFGRAPHICSKERNEL_H

#include "pdf4qtgraphicskernel_export.h"

// The loops over pixels of the renderer (roadmap/transparency-renderer-speed.md, chapter 5.4). This header has
// only declarations and no include of the standard library: an inline function or a template would be compiled in
// every instruction set and the linker would keep one copy for all of them. The gate is
// UnitTests/graphics_kernel_code.py.
//
// Rules of all functions of the table, checked by the debug builds:
//
// - Every row starts at a multiple of 64 bytes, the number of the pixels is a multiple of 16
//   (PDFGraphicsKernelMemory). Exceptions are named at the function.
// - A row that is written overlaps no other row of the call. A row that is read and written is passed once.
//   The rows that are only read may be the same.
// - Every set gives the same bits. Finite input gives finite output, a row of coverage 0 changes nothing.
//
// Names of the values: a color is a component of a plane, 0 to 1. "Times alpha" is a color multiplied by an alpha,
// 0 to the alpha. A plane has either additive values (0 is dark) or tints (0 is no ink, the complement). Unless a
// function says something else, its formula is the same for both.

namespace pdf
{

/// Instruction set, for which the kernels are compiled
enum class PDFGraphicsKernelSet
{
    Scalar,     ///< Not vectorized, only for tests (built with PDF4QT_BUILD_TESTS)
    Default,    ///< Default of the compiler, on processors other than x64 and ARM64
    Sse2,
    Avx2,
    Avx512,
    Neon,
    Count
};

/// How the set was chosen
enum class PDFGraphicsKernelChoice
{
    Widest,     ///< The widest supported set
    Forced,     ///< By the variable PDF4QT_GRAPHICS_KERNEL
    Refused     ///< The variable names an unknown or unsupported set, the widest one is used
};

struct PDFGraphicsKernelSelection
{
    PDFGraphicsKernelSet set;
    PDFGraphicsKernelChoice choice;
};

/// Registers of CPUID and XGETBV of an x64 processor
struct PDFGraphicsKernelProcessor
{
    unsigned int leaf1Ecx;          ///< Leaf 1
    unsigned int leaf7Ebx;          ///< Leaf 7, subleaf 0; zero, when the processor does not have it
    unsigned int extendedLeaf1Ecx;  ///< Leaf 0x80000001; zero, when the processor does not have it
    unsigned int xcr0;              ///< Registers saved by the system; zero, when XGETBV is not available
};

/// Separable blend modes. Normal is missing: its result is the source color, so nothing is computed
/// (\sa PDFGraphicsKernelTable::accumulate). Compatible is the same as Normal.
enum class PDFGraphicsKernelBlendMode
{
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
    Count
};

/// Blend modes of three components together
enum class PDFGraphicsKernelNonseparableBlendMode
{
    Hue,
    Saturation,
    Color,
    Luminosity,
    Count
};

/// Kind of the values of a plane
enum class PDFGraphicsKernelPlane
{
    Additive,
    Tint,
    Count
};

/// Kernels of one instruction set. The last parameter is always the number of the pixels.
struct PDFGraphicsKernelTable
{
    PDFGraphicsKernelSet set;

    // ---------------------------------------------------------------------------------------------
    // Rows of coverage, masks and alphas; any values unless a range is given
    // ---------------------------------------------------------------------------------------------

    /// target = value
    void (*fill)(float* target, float value, int count);

    /// target = source * factor
    void (*scale)(float* target, const float* source, float factor, int count);

    /// target = target + source * factor. Sum of weighted rows, for example the reducing of an image by rows.
    void (*addScaled)(float* target, const float* source, float factor, int count);

    /// target = first * second. Intersection of masks, a color times its alpha.
    void (*multiply)(float* target, const float* first, const float* second, int count);

    /// target = target * source
    void (*multiplyBy)(float* target, const float* source, int count);

    /// target = first + second - first * second, computed as (1 - second) * first + second. Union of shapes and of alphas
    /// (0 to 1). The alpha of the backdrop: first = a0 (initial backdrop), second = a (group). In this order it is rounded
    /// as its color times alpha in \p over, so a full plane is exactly full; in the other one it differs by rounding.
    void (*unite)(float* target, const float* first, const float* second, int count);

    /// target = target + source - target * source, rounded as \p accumulatePremultiplied with keep = source
    void (*uniteWith)(float* target, const float* source, int count);

    /// target = 1 - source. Additive values to tints and back.
    void (*complement)(float* target, const float* source, int count);

    /// target = first - second. The complement of a color times alpha: first is the alpha.
    void (*subtract)(float* target, const float* first, const float* second, int count);

    /// target = source limited to minimum ... maximum; not a number gives the minimum
    void (*clamp)(float* target, const float* source, float minimum, float maximum, int count);

    /// Coverage from its differences between the neighboring pixels, in units of 2^-24:
    /// sum[i] = start + differences[0] + ... + differences[i] in 32 bits (the addition wraps modulo 2^32),
    /// target[i] = (sum[i] - 32) / (2^24 - 64) limited to 0 ... 1. The 32 units on both sides are the noise of edges that
    /// two shapes have in common: a sum up to 32 is exactly 0, from 2^24 - 32 exactly 1. A row can be computed in parts, start is
    /// then the last sum of the part before.
    void (*runningCoverage)(float* target, const int* differences, int start, int count);

    // ---------------------------------------------------------------------------------------------
    // Compositing. G is the color of a group times its alpha without the backdrop, a its alpha, f its shape,
    // P0 the color times alpha of the initial backdrop and a0 its alpha; fs and as are the shape and the alpha of
    // the element, Pb the color times alpha of its backdrop, ab the alpha of the backdrop, Cs the source color and
    // S the color to be painted, S = (1 - ab) * Cs + ab * B(Pb / ab, Cs). All of them are 0 to 1.
    // ---------------------------------------------------------------------------------------------

    /// target = top + (1 - alpha) * bottom, where top is a color times alpha. It is:
    /// - the backdrop Pb of a non-knockout group: top = G, alpha = a, bottom = P0;
    /// - S of a component whose blend function returns the backdrop (K of CMYK and gray for Hue, Saturation and
    ///   Color; the overprint of Normal): top = Pb, alpha = ab, bottom = Cs.
    void (*over)(float* target, const float* top, const float* alpha, const float* bottom, int count);

    /// The same with one color under the row: the paper, the color /BC of a soft mask. The source color of an ink,
    /// which is not painted by an overprinted object with a blend mode other than Normal, is top = Pb, alpha = ab,
    /// bottom = 1 in a plane of additive values (bottom = 0 in a plane of tints, that is Pb itself).
    void (*overConstant)(float* target, const float* top, const float* alpha, float bottom, int count);

    /// group = (1 - keep) * group + alpha * color. An element painted into the plane G of its group: color = S (Cs for
    /// Normal), alpha = as, keep = as in a non-knockout group and fs in a knockout group.
    /// A group painted by Normal: color = its G, alpha = its mask and constant alpha, keep = its alpha or shape
    /// multiplied by them.
    void (*accumulate)(float* group, const float* keep, const float* alpha, const float* color, int count);
    void (*accumulateConstant)(float* group, const float* keep, const float* alpha, float color, int count);

    /// group = (1 - keep) * group + source, where source is a color times alpha: an element by \p mix, a group
    /// painted by Normal with the alpha 1. The alpha of the group: group = a, source = as.
    void (*accumulatePremultiplied)(float* group, const float* keep, const float* source, int count);

    /// Alphas of a path that is filled and stroked at once (B) as a knockout group. fillAlpha = f1 * q1 is the alpha of
    /// the fill, strokeShape = f2 the shape and strokeAlpha = f2 * q2 the alpha of the stroke.
    /// fillWeight = (1 - strokeShape) * fillAlpha, alpha = fillWeight + strokeAlpha.
    /// The color times alpha is mix(fillWeight, S1, strokeAlpha, S2), the shape is the union of f1 and f2.
    void (*fillStrokeAlpha)(float* fillWeight, float* alpha, const float* fillAlpha, const float* strokeShape, const float* strokeAlpha, int count);

    /// target = firstWeight * first + secondWeight * second
    void (*mix)(float* target, const float* firstWeight, const float* first, const float* secondWeight, const float* second, int count);
    void (*mixConstant)(float* target, const float* firstWeight, float first, const float* secondWeight, float second, int count);

    /// target = source / max(alpha, 0.000001) limited to 0 ... 1. The color of a group from the color times alpha;
    /// 0 for the alpha 0. An image with /Matte m (its samples are c' = m + alpha * (c - m)) has the color
    /// unpremultiply(overConstant(c', alpha, -m), alpha).
    void (*unpremultiply)(float* target, const float* source, const float* alpha, int count);

    using BlendFunction = void (*)(float* result, const float* backdrop, const float* backdropAlpha, const float* source, int count);
    using BlendConstantFunction = void (*)(float* result, const float* backdrop, const float* backdropAlpha, float source, int count);

    /// S for a separable blend mode, [PDFGraphicsKernelPlane][PDFGraphicsKernelBlendMode]: result = S, backdrop = Pb,
    /// backdropAlpha = ab, source = Cs. In a plane of tints the blend function gets the complements and its result is
    /// complemented, so S is a tint too. ColorDodge and ColorBurn take a backdrop closer than 0.000004 to 0 or 1 as 0 or 1,
    /// else a small source would magnify its rounding.
    BlendFunction blend[static_cast<int>(PDFGraphicsKernelPlane::Count)][static_cast<int>(PDFGraphicsKernelBlendMode::Count)];
    BlendConstantFunction blendConstant[static_cast<int>(PDFGraphicsKernelPlane::Count)][static_cast<int>(PDFGraphicsKernelBlendMode::Count)];

    using BlendNonseparableFunction = void (*)(float* red, float* green, float* blue,
                                               const float* backdropRed, const float* backdropGreen, const float* backdropBlue, const float* backdropAlpha,
                                               const float* sourceRed, const float* sourceGreen, const float* sourceBlue, int count);
    using BlendNonseparableConstantFunction = void (*)(float* red, float* green, float* blue,
                                                       const float* backdropRed, const float* backdropGreen, const float* backdropBlue, const float* backdropAlpha,
                                                       float sourceRed, float sourceGreen, float sourceBlue, int count);

    /// S for a nonseparable blend mode, [PDFGraphicsKernelNonseparableBlendMode], the same rows for each of the three
    /// components. The functions are the same for red, green, blue and for their complements, so C, M and Y are passed
    /// as they are. K of CMYK and a gray plane: \p over with Pb, ab and Cs for Hue, Saturation and Color, S = Cs for
    /// Luminosity. In Hue and Saturation, a color whose components differ by 0.000015 or less (one step of 16 bits) is a
    /// gray, else the rounding of a gray would become a color.
    BlendNonseparableFunction blendNonseparable[static_cast<int>(PDFGraphicsKernelNonseparableBlendMode::Count)];
    BlendNonseparableConstantFunction blendNonseparableConstant[static_cast<int>(PDFGraphicsKernelNonseparableBlendMode::Count)];

    // ---------------------------------------------------------------------------------------------
    // Conversions of the format
    // ---------------------------------------------------------------------------------------------

    /// target = offset + source * scale. Coverage and samples: scale = 1 / 255 or 1 / 65535 and offset = 0 give
    /// exactly 1 for the largest value; /Decode has other ones.
    void (*convertFromUInt8)(float* target, const unsigned char* source, float scale, float offset, int count);
    void (*convertFromUInt16)(float* target, const unsigned short* source, float scale, float offset, int count);

    /// The same for one component of pixels with interleaved components: the pixel i is source[i * stride]. The source
    /// points to the component of the first pixel and is not aligned.
    void (*extractFromUInt8)(float* target, const unsigned char* source, int stride, float scale, float offset, int count);
    void (*extractFromUInt16)(float* target, const unsigned short* source, int stride, float scale, float offset, int count);

    /// Pixels with interleaved floats for LittleCMS (TYPE_RGB_FLT, TYPE_CMYK_FLT, ...), from separate rows and back:
    /// target[i * sourceCount + j] = sources[j][i] * scale, targets[j][i] = source[i * targetCount + j] * scale.
    /// The row of the pixels has count * number of components values and is aligned. Three and four components are the
    /// fastest. LittleCMS has the inks in percents (scale 100 and 0.01) and the others in 0 to 1.
    void (*interleave)(float* target, const float* const* sources, int sourceCount, float scale, int count);
    void (*deinterleave)(float* const* targets, int targetCount, const float* source, float scale, int count);

    /// target = source * 255 or 65535 rounded to the nearest number, a half up; the source is limited to 0 ... 1, not a
    /// number gives 0
    void (*convertToUInt8)(unsigned char* target, const float* source, int count);
    void (*convertToUInt16)(unsigned short* target, const float* source, int count);

    /// Pixels 0xAARRGGBB, that is QImage::Format_ARGB32 (B, G, R, A in memory), rounded and limited as above. The colors
    /// are not multiplied by the alpha.
    void (*packArgb32)(unsigned int* target, const float* red, const float* green, const float* blue, const float* alpha, int count);

    /// Pixels R, G, B, A of 16 bits, that is QImage::Format_RGBA64: the target has 4 * count values
    void (*packRgba64)(unsigned short* target, const float* red, const float* green, const float* blue, const float* alpha, int count);

    // ---------------------------------------------------------------------------------------------
    // Images. The colors are averaged and interpolated times their alpha (multiply before, unpremultiply after), then
    // a transparent pixel has no influence on the color.
    // ---------------------------------------------------------------------------------------------

    /// Reduction to a half in both directions, the mean of four pixels:
    /// target[i] = (upper[2i] + upper[2i + 1] + lower[2i] + lower[2i + 1]) / 4. The sources have 2 * count pixels.
    void (*reduceHalf)(float* target, const float* upper, const float* lower, int count);

    /// Positions in the image for the pixels first, first + 1, ... of a row. With
    /// position = start + step * (first + i) limited to 0 ... maximum (in double, no error is accumulated):
    /// index = min(integer part of position, lastIndex), fraction = position - index.
    /// - The nearest pixel: maximum = lastIndex = size - 1.
    /// - Interpolation (start is moved by -0.5): maximum = size - 1, lastIndex = max(size - 2, 0).
    /// Every start and step is allowed, 0 <= lastIndex <= maximum.
    void (*imagePositions)(int* index, float* fraction, double start, double step, int first, double maximum, int lastIndex, int count);

    /// index = index + row * stride. The result has to fit into int.
    void (*addRowOffset)(int* index, const int* row, int stride, int count);

    /// target = source[index]. The source is not aligned.
    void (*gather)(float* target, const float* source, const int* index, int count);

    /// Bilinear interpolation of the pixels index, index + right, index + down and index + down + right by the fractions
    /// x and y (0 to 1). The source is not aligned. right or down is 0 in an image one pixel wide or high.
    void (*sampleBilinear)(float* target, const float* source, const int* index, int right, int down, const float* x, const float* y, int count);

    // ---------------------------------------------------------------------------------------------
    // Images: rows of samples as a document has them. The sources are not aligned.
    // ---------------------------------------------------------------------------------------------

    /// target = target + source * factor. The mean of rows of samples.
    void (*addScaledFromUInt8)(float* target, const unsigned char* source, float factor, int count);
    void (*addScaledFromUInt16)(float* target, const unsigned short* source, float factor, int count);

    /// target = target + source * (weights * factor). The mean of rows of samples weighted by their alpha.
    void (*addProductFromUInt8)(float* target, const unsigned char* source, const float* weights, float factor, int count);
    void (*addProductFromUInt16)(float* target, const unsigned short* source, const float* weights, float factor, int count);

    /// target = source with exchanged bytes. The samples of 16 bits of a document have the higher byte first.
    void (*swapBytes)(unsigned short* target, const unsigned short* source, int count);

    /// target = source[index] * factor
    void (*gatherFromUInt8)(float* target, const unsigned char* source, const int* index, float factor, int count);
    void (*gatherFromUInt16)(float* target, const unsigned short* source, const int* index, float factor, int count);

    /// Weighted mean of neighboring pixels of a row with interleaved components, for one component. With s[j] = source[index[i] + j * stride]
    /// and n = innerCount[i] (0 or more):
    /// target[i] = first[i] * s[0] + inner[i] * (s[1] + ... + s[n]) + beforeLast[i] * s[n + 1] + last[i] * s[n + 2].
    void (*reduceColumns)(float* target, const float* source, int stride, const int* index, const int* innerCount, const float* first, const float* inner, const float* beforeLast, const float* last, int count);

    /// The same for all the components at once: targets[k][i] is target[i] of reduceColumns for source + k and the stride componentCount, which is 3 or 4. The
    /// sums of the components do not wait for each other, so it takes about a half of the time.
    void (*reducePixels)(float* const* targets, int componentCount, const float* source, const int* index, const int* innerCount, const float* first, const float* inner, const float* beforeLast, const float* last, int count);

    /// reduceColumns without the inner pixels: target[i] = first[i] * s[0] + beforeLast[i] * s[1] + last[i] * s[2]
    void (*mixColumns)(float* target, const float* source, int stride, const int* index, const float* first, const float* beforeLast, const float* last, int count);

    // ---------------------------------------------------------------------------------------------
    // Colors; any values
    // ---------------------------------------------------------------------------------------------

    /// One row of a matrix with three, four or any number of columns:
    /// target = c[0] * source0 + c[1] * source1 + ... + c[n], the last coefficient is the constant. The result is not
    /// limited. Also the luminosity of a soft mask. sourceCount is at least 1.
    void (*combine3)(float* target, const float* source0, const float* source1, const float* source2, const float* coefficients, int count);
    void (*combine4)(float* target, const float* source0, const float* source1, const float* source2, const float* source3, const float* coefficients, int count);
    void (*combine)(float* target, const float* const* sources, int sourceCount, const float* coefficients, int count);

    /// Table with linear interpolation: target[i] = table[p] + (table[p + 1] - table[p]) * (position[i] - p), where p is the whole
    /// part of position[i]. The positions are not negative and p + 1 is in the table, which is not aligned.
    void (*interpolate)(float* target, const float* table, const float* position, int count);

    // ---------------------------------------------------------------------------------------------
    // Sums
    // ---------------------------------------------------------------------------------------------

    /// Sum of the row by 64 partial sums. Add the rows in double, in a fixed order.
    float (*sum)(const float* source, int count);
};

/// Choice of the kernels for this processor. All functions can be called from any thread.
class PDFGraphicsKernel
{
public:
    /// Kernels of the chosen set. The choice is made at the first call: the widest supported set, or the set named by
    /// the environment variable PDF4QT_GRAPHICS_KERNEL (\sa getName).
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static const PDFGraphicsKernelTable& get();

    /// How the set of \p get was chosen, for the log
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static PDFGraphicsKernelSelection getSelection();

    /// Kernels of a set; nullptr, when the set is not built or this processor does not have it
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static const PDFGraphicsKernelTable* getTable(PDFGraphicsKernelSet set);

    /// The same for a processor with the given sets (bits 1 << set)
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static const PDFGraphicsKernelTable* getTable(PDFGraphicsKernelSet set, unsigned int supportedSets);

    /// Name of a set: scalar, default, sse2, avx2, avx512, neon
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static const char* getName(PDFGraphicsKernelSet set);

    /// Sets of an x64 processor with the given registers, a bit (1 << set) for each
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static unsigned int getX64Sets(const PDFGraphicsKernelProcessor& processor);

    /// Chooses from the supported sets (bits 1 << set, at least one). \p request is the value of the environment variable,
    /// it can be nullptr or empty.
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static PDFGraphicsKernelSelection select(unsigned int supportedSets, const char* request);

private:
    /// Built sets, which this processor has, a bit (1 << set) for each
    static unsigned int getSupportedSets();

    /// A broken rule of a kernel in a debug build: writes the message and ends the program
    [[noreturn]] static void reportBrokenRule(const char* message);

    // Defined in pdfgraphicskernel_impl.cpp, each in the object of its set
    static const PDFGraphicsKernelTable* getTableScalar();
    static const PDFGraphicsKernelTable* getTableDefault();
    static const PDFGraphicsKernelTable* getTableSse2();
    static const PDFGraphicsKernelTable* getTableAvx2();
    static const PDFGraphicsKernelTable* getTableAvx512();
    static const PDFGraphicsKernelTable* getTableNeon();

    friend class PDFGraphicsKernelScalar;
    friend class PDFGraphicsKernelDefault;
    friend class PDFGraphicsKernelSse2;
    friend class PDFGraphicsKernelAvx2;
    friend class PDFGraphicsKernelAvx512;
    friend class PDFGraphicsKernelNeon;
};

}   // namespace pdf

#endif // PDFGRAPHICSKERNEL_H
