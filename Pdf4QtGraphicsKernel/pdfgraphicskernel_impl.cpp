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

// The kernels of PDFGraphicsKernelTable. This file is compiled once for each instruction set with other flags and
// another name of the class (CMakeLists.txt). The rules are in roadmap/transparency-renderer-speed.md, chapter 5.4,
// and the gate UnitTests/graphics_kernel_code.py checks the machine code:
//
// - Nothing but pdfgraphicskernel.h is included. A function of another header would be compiled in every set.
// - Every function belongs to the class of the set, a helper is PDF4QT_KERNEL_INLINE.
// - A kernel is one simple loop without conditions and calls, the only selection is minimum and maximum. Every loop
//   has to be vectorized; a loop that cannot be is marked "// NOT VECTORIZED: reason".
// - A division has a guarded divisor.
// - No minimum and no multiplication of integers in a loop: SSE2 does not have them and MSVC adds a second loop with SSE4.1.

#include "pdfgraphicskernel.h"

#if !defined(PDF4QT_KERNEL_CLASS) || !defined(PDF4QT_KERNEL_TABLE) || !defined(PDF4QT_KERNEL_SET)
#error "The instruction set is defined by Pdf4QtGraphicsKernel/CMakeLists.txt"
#endif

#define PDF4QT_RESTRICT __restrict

#if defined(_MSC_VER) && !defined(__clang__)
#define PDF4QT_KERNEL_INLINE __forceinline
extern "C" float sqrtf(float value);
#pragma intrinsic(sqrtf)
#define PDF4QT_KERNEL_SQRT(value) sqrtf(value)
#else
#define PDF4QT_KERNEL_INLINE inline __attribute__((always_inline))
#define PDF4QT_KERNEL_SQRT(value) __builtin_sqrtf(value)
#endif

// Debug builds check the rules of the rows (pdfgraphicskernel.h): the first \p writtenCount rows are written
#if defined(NDEBUG)
#define PDF4QT_CHECK_ROWS(writtenCount, ...)
#else
#define PDF4QT_CHECK_ROWS(writtenCount, ...) \
    { \
        const Row rows[] = { __VA_ARGS__ }; \
        checkRows(rows, writtenCount, static_cast<int>(sizeof(rows) / sizeof(rows[0])), count); \
    }
#endif

namespace pdf
{

class PDF4QT_KERNEL_CLASS
{
public:
    static const PDFGraphicsKernelTable s_table;

private:
    static constexpr float EPSILON = 0.000001f;    ///< Smallest divisor
    static constexpr float ROUNDING = 1.0f / 262144.0f; ///< 32 units of the last place of 1, \sa removeRounding
    static constexpr float GRAY = 1.0f / 65536.0f;      ///< Saturation of a gray, one step of 16 bits, \sa getSaturationFactor
    static constexpr int ROW_MASK = ~15;           ///< A multiple of 16 pixels, then the compilers add no loop for the rest
    static constexpr int BLOCK_SIZE = 64;          ///< Pixels of a row computed in more steps

#if !defined(NDEBUG)
    /// The first pixel of a row and the size of a pixel, which can have more values
    struct Row
    {
        Row(const float* data, int valueCount = 1);
        Row(const int* data, int valueCount = 1);
        Row(const unsigned int* data, int valueCount = 1);
        Row(const unsigned short* data, int valueCount = 1);
        Row(const unsigned char* data, int valueCount = 1);

        const char* m_begin;
        int m_pixelSize;
    };

    static void checkRows(const Row* rows, int writtenCount, int rowCount, int count);
#endif

    // Helpers
    static float min(float a, float b);
    static float max(float a, float b);
    static double min(double a, double b);
    static double max(double a, double b);
    static int min(int a, int b);
    static int toInteger(float value, float maximum);
    static float getLuminosity(float r, float g, float b);
    static float getSaturation(float r, float g, float b);
    static float getSaturationFactor(float required, float saturation);
    static float getClip(float luminosity, float dr, float dg, float db);
    static float removeRounding(float value, float ab);
    static float modeMultiply(float pb, float ab, float cs);
    static float modeScreen(float pb, float ab, float cs);
    static float modeOverlay(float pb, float ab, float cs);
    static float modeDarken(float pb, float ab, float cs);
    static float modeLighten(float pb, float ab, float cs);
    static float modeColorDodge(float pb, float ab, float cs);
    static float modeColorBurn(float pb, float ab, float cs);
    static float modeHardLight(float pb, float ab, float cs);
    static float modeSoftLight(float pb, float ab, float cs);
    static float modeDifference(float pb, float ab, float cs);
    static float modeExclusion(float pb, float ab, float cs);
    static float modeTintSoftLight(float pb, float ab, float cs);
    static float modeTintDifference(float pb, float ab, float cs);
    static float modeTintExclusion(float pb, float ab, float cs);

    // Kernels
    static void fill(float* PDF4QT_RESTRICT target, float value, int count);
    static void scale(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, float factor, int count);
    static void addScaled(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, float factor, int count);
    static void multiply(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT second, int count);
    static void multiplyBy(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count);
    static void unite(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT second, int count);
    static void uniteWith(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count);
    static void complement(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count);
    static void subtract(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT second, int count);
    static void clamp(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, float minimum, float maximum, int count);
    static void runningCoverage(float* PDF4QT_RESTRICT target, const int* PDF4QT_RESTRICT differences, int start, int count);
    static void over(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT top, const float* PDF4QT_RESTRICT alpha, const float* PDF4QT_RESTRICT bottom, int count);
    static void overConstant(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT top, const float* PDF4QT_RESTRICT alpha, float bottom, int count);
    static void accumulate(float* PDF4QT_RESTRICT group, const float* PDF4QT_RESTRICT keep, const float* PDF4QT_RESTRICT alpha, const float* PDF4QT_RESTRICT color, int count);
    static void accumulateConstant(float* PDF4QT_RESTRICT group, const float* PDF4QT_RESTRICT keep, const float* PDF4QT_RESTRICT alpha, float color, int count);
    static void accumulatePremultiplied(float* PDF4QT_RESTRICT group, const float* PDF4QT_RESTRICT keep, const float* PDF4QT_RESTRICT source, int count);
    static void fillStrokeAlpha(float* PDF4QT_RESTRICT fillWeight, float* PDF4QT_RESTRICT alpha, const float* PDF4QT_RESTRICT fillAlpha, const float* PDF4QT_RESTRICT strokeShape, const float* PDF4QT_RESTRICT strokeAlpha, int count);
    static void mix(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT firstWeight, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT secondWeight, const float* PDF4QT_RESTRICT second, int count);
    static void mixConstant(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT firstWeight, float first, const float* PDF4QT_RESTRICT secondWeight, float second, int count);
    static void unpremultiply(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, const float* PDF4QT_RESTRICT alpha, int count);
    static void blendMultiply(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendMultiplyConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendScreen(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendScreenConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendOverlay(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendOverlayConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendDarken(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendDarkenConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendLighten(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendLightenConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendColorDodge(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendColorDodgeConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendColorBurn(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendColorBurnConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendHardLight(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendHardLightConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendSoftLight(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendSoftLightConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendDifference(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendDifferenceConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendExclusion(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendExclusionConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendTintSoftLight(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendTintSoftLightConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendTintDifference(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendTintDifferenceConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendTintExclusion(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count);
    static void blendTintExclusionConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count);
    static void blendHue(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count);
    static void blendHueConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count);
    static void blendSaturation(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count);
    static void blendSaturationConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count);
    static void blendColor(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count);
    static void blendColorConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count);
    static void blendLuminosity(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count);
    static void blendLuminosityConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count);
    static void convertFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, float scale, float offset, int count);
    static void convertFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, float scale, float offset, int count);
    static void extractFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, int stride, float scale, float offset, int count);
    static void extractFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, int stride, float scale, float offset, int count);
    static void interleave(float* PDF4QT_RESTRICT target, const float* const* sources, int sourceCount, float scale, int count);
    static void deinterleave(float* const* targets, int targetCount, const float* PDF4QT_RESTRICT source, float scale, int count);
    static void convertToUInt8(unsigned char* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count);
    static void convertToUInt16(unsigned short* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count);
    static void packArgb32(unsigned int* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT red, const float* PDF4QT_RESTRICT green, const float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT alpha, int count);
    static void packRgba64(unsigned short* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT red, const float* PDF4QT_RESTRICT green, const float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT alpha, int count);
    static void reduceHalf(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT upper, const float* PDF4QT_RESTRICT lower, int count);
    static void imagePositions(int* PDF4QT_RESTRICT index, float* PDF4QT_RESTRICT fraction, double start, double step, int first, double maximum, int lastIndex, int count);
    static void addRowOffset(int* PDF4QT_RESTRICT index, const int* PDF4QT_RESTRICT row, int stride, int count);
    static void gather(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, int count);
    static void sampleBilinear(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, int right, int down, const float* PDF4QT_RESTRICT x, const float* PDF4QT_RESTRICT y, int count);
    static void addScaledFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, float factor, int count);
    static void addScaledFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, float factor, int count);
    static void addProductFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, const float* PDF4QT_RESTRICT weights, float factor, int count);
    static void addProductFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, const float* PDF4QT_RESTRICT weights, float factor, int count);
    static void mixColumns(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int stride, const int* PDF4QT_RESTRICT index, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT beforeLast, const float* PDF4QT_RESTRICT last, int count);
    static void swapBytes(unsigned short* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, int count);
    static void gatherFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, float factor, int count);
    static void gatherFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, float factor, int count);
    static void reduceColumns(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int stride, const int* PDF4QT_RESTRICT index, const int* PDF4QT_RESTRICT innerCount, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT inner, const float* PDF4QT_RESTRICT beforeLast, const float* PDF4QT_RESTRICT last, int count);
    static void reducePixels(float* const* targets, int componentCount, const float* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, const int* PDF4QT_RESTRICT innerCount, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT inner, const float* PDF4QT_RESTRICT beforeLast, const float* PDF4QT_RESTRICT last, int count);
    static void combine3(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source0, const float* PDF4QT_RESTRICT source1, const float* PDF4QT_RESTRICT source2, const float* PDF4QT_RESTRICT coefficients, int count);
    static void combine4(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source0, const float* PDF4QT_RESTRICT source1, const float* PDF4QT_RESTRICT source2, const float* PDF4QT_RESTRICT source3, const float* PDF4QT_RESTRICT coefficients, int count);
    static void interpolate(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT table, const float* PDF4QT_RESTRICT position, int count);
    static void combine(float* PDF4QT_RESTRICT target, const float* const* sources, int sourceCount, const float* PDF4QT_RESTRICT coefficients, int count);
    static float sum(const float* PDF4QT_RESTRICT source, int count);
};

#if !defined(NDEBUG)
PDF4QT_KERNEL_CLASS::Row::Row(const float* data, int valueCount) :
    m_begin(reinterpret_cast<const char*>(data)),
    m_pixelSize(valueCount * static_cast<int>(sizeof(*data)))
{
}

PDF4QT_KERNEL_CLASS::Row::Row(const int* data, int valueCount) :
    m_begin(reinterpret_cast<const char*>(data)),
    m_pixelSize(valueCount * static_cast<int>(sizeof(*data)))
{
}

PDF4QT_KERNEL_CLASS::Row::Row(const unsigned int* data, int valueCount) :
    m_begin(reinterpret_cast<const char*>(data)),
    m_pixelSize(valueCount * static_cast<int>(sizeof(*data)))
{
}

PDF4QT_KERNEL_CLASS::Row::Row(const unsigned short* data, int valueCount) :
    m_begin(reinterpret_cast<const char*>(data)),
    m_pixelSize(valueCount * static_cast<int>(sizeof(*data)))
{
}

PDF4QT_KERNEL_CLASS::Row::Row(const unsigned char* data, int valueCount) :
    m_begin(reinterpret_cast<const char*>(data)),
    m_pixelSize(valueCount * static_cast<int>(sizeof(*data)))
{
}

void PDF4QT_KERNEL_CLASS::checkRows(const Row* rows, int writtenCount, int rowCount, int count)
{
    if (count < 0 || (count & 15) != 0)
    {
        PDFGraphicsKernel::reportBrokenRule("the number of the pixels is not a multiple of 16");
    }

    for (int i = 0; i < rowCount; ++i)
    {
        if (reinterpret_cast<unsigned long long>(rows[i].m_begin) % 64 != 0)
        {
            PDFGraphicsKernel::reportBrokenRule("a row is not aligned to 64 bytes");
        }

        for (int j = 0; j < writtenCount; ++j)
        {
            if (i != j && rows[i].m_begin < rows[j].m_begin + count * rows[j].m_pixelSize && rows[j].m_begin < rows[i].m_begin + count * rows[i].m_pixelSize)
            {
                PDFGraphicsKernel::reportBrokenRule("a written row overlaps another row");
            }
        }
    }
}
#endif

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::min(float a, float b)
{
    return a < b ? a : b;
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::max(float a, float b)
{
    return a > b ? a : b;
}

PDF4QT_KERNEL_INLINE double PDF4QT_KERNEL_CLASS::min(double a, double b)
{
    return a < b ? a : b;
}

PDF4QT_KERNEL_INLINE double PDF4QT_KERNEL_CLASS::max(double a, double b)
{
    return a > b ? a : b;
}

PDF4QT_KERNEL_INLINE int PDF4QT_KERNEL_CLASS::min(int a, int b)
{
    return a < b ? a : b;
}

PDF4QT_KERNEL_INLINE int PDF4QT_KERNEL_CLASS::toInteger(float value, float maximum)
{
    return static_cast<int>(min(max(value, 0.0f), 1.0f) * maximum + 0.5f);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::getLuminosity(float r, float g, float b)
{
    return 0.3f * r + 0.59f * g + 0.11f * b;
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::getSaturation(float r, float g, float b)
{
    return max(max(r, g), b) - min(min(r, g), b);
}

// The number that changes the given saturation to the required one in SetSat. The components of a gray differ by rounding,
// and a division by this difference would make a color of it. So a saturation up to GRAY gives 0, as of a gray, and from
// 2 * GRAY the number is exact.
PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::getSaturationFactor(float required, float saturation)
{
    const float weight = min(max(saturation - GRAY, 0.0f) * (1.0f / GRAY), 1.0f);
    return required * weight / max(saturation, GRAY);
}

// ClipColor in the function SetLum: dr, dg, db are the distances of the color from its luminosity, which will be the
// given one. Returns the number they have to be multiplied by, so that no component is under 0 or over 1. The limits
// are the same for the complements.
PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::getClip(float luminosity, float dr, float dg, float db)
{
    const float lowest = max(-min(min(dr, dg), db), EPSILON);
    const float highest = max(max(max(dr, dg), db), EPSILON);
    return min(min(luminosity / lowest, (1.0f - luminosity) / highest), 1.0f);
}

// Separable blend modes: ab * B(pb / ab, cs), where pb is the color of the backdrop times its alpha ab and cs the color
// of the source, in additive values. Multiplied by ab, most of them need no division. In a plane of tints, 1 - B(1 - tb,
// 1 - ts) is Screen for Multiply, Lighten for Darken, ColorDodge for ColorBurn and vice versa, Overlay and HardLight are
// the same (see the table at the end of the file); the others have their own function.

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeMultiply(float pb, float, float cs)
{
    return pb * cs;
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeScreen(float pb, float ab, float cs)
{
    return pb + ab * cs - pb * cs;
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeOverlay(float pb, float ab, float cs)
{
    return cs * min(2.0f * pb, ab) + (1.0f - cs) * max(2.0f * pb - ab, 0.0f);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeDarken(float pb, float ab, float cs)
{
    return min(pb, ab * cs);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeLighten(float pb, float ab, float cs)
{
    return max(pb, ab * cs);
}

// The part of the backdrop that ColorDodge and ColorBurn divide by a number down to EPSILON: a value of a few units of the
// last place of ab, which is only the rounding of the alpha and of the color of a full backdrop, must be 0, or it would be
// magnified to a visible color. A value under ab * ROUNDING is 0, from 2 * ab * ROUNDING (a half of a step of 16 bits) it
// is exact.
PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::removeRounding(float value, float ab)
{
    return max(min(2.0f * (value - ab * ROUNDING), value), 0.0f);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeColorDodge(float pb, float ab, float cs)
{
    return min(removeRounding(pb, ab) / max(1.0f - cs, EPSILON), ab);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeColorBurn(float pb, float ab, float cs)
{
    return max(ab - removeRounding(ab - pb, ab) / max(cs, EPSILON), 0.0f);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeHardLight(float pb, float ab, float cs)
{
    return pb * min(2.0f * cs, 1.0f) + max(2.0f * cs - 1.0f, 0.0f) * (ab - pb);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeSoftLight(float pb, float ab, float cs)
{
    const float cb = pb / max(ab, EPSILON);
    const float low = min(cb, 0.25f);
    const float d = ((16.0f * low - 12.0f) * low + 4.0f) * low + PDF4QT_KERNEL_SQRT(max(cb, 0.25f)) - 0.5f;
    const float weight = 2.0f * cs - 1.0f;
    return ab * (cb + min(weight, 0.0f) * cb * (1.0f - cb) + max(weight, 0.0f) * (d - cb));
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeDifference(float pb, float ab, float cs)
{
    const float source = ab * cs;
    return max(pb, source) - min(pb, source);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeExclusion(float pb, float ab, float cs)
{
    return pb + ab * cs - 2.0f * pb * cs;
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeTintSoftLight(float pb, float ab, float cs)
{
    return ab - modeSoftLight(ab - pb, ab, 1.0f - cs);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeTintDifference(float pb, float ab, float cs)
{
    return ab - modeDifference(pb, ab, cs);
}

PDF4QT_KERNEL_INLINE float PDF4QT_KERNEL_CLASS::modeTintExclusion(float pb, float ab, float cs)
{
    return ab - modeExclusion(pb, ab, cs);
}

void PDF4QT_KERNEL_CLASS::fill(float* PDF4QT_RESTRICT target, float value, int count)
{
    PDF4QT_CHECK_ROWS(1, target);
    const int end = count & ROW_MASK;
    // The addition keeps MSVC from "rep stos", which is slow for a short row
    for (int i = 0; i < end; ++i)
    {
        target[i] = value + 0.0f;
    }
}

void PDF4QT_KERNEL_CLASS::scale(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = source[i] * factor;
    }
}

void PDF4QT_KERNEL_CLASS::addScaled(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = target[i] + source[i] * factor;
    }
}

void PDF4QT_KERNEL_CLASS::multiply(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT second, int count)
{
    PDF4QT_CHECK_ROWS(1, target, first, second);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = first[i] * second[i];
    }
}

void PDF4QT_KERNEL_CLASS::multiplyBy(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = target[i] * source[i];
    }
}

void PDF4QT_KERNEL_CLASS::unite(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT second, int count)
{
    PDF4QT_CHECK_ROWS(1, target, first, second);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = (1.0f - second[i]) * first[i] + second[i];
    }
}

void PDF4QT_KERNEL_CLASS::uniteWith(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = (1.0f - source[i]) * target[i] + source[i];
    }
}

void PDF4QT_KERNEL_CLASS::complement(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = 1.0f - source[i];
    }
}

void PDF4QT_KERNEL_CLASS::subtract(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT second, int count)
{
    PDF4QT_CHECK_ROWS(1, target, first, second);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = first[i] - second[i];
    }
}

void PDF4QT_KERNEL_CLASS::clamp(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, float minimum, float maximum, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = min(max(source[i], minimum), maximum);
    }
}

void PDF4QT_KERNEL_CLASS::runningCoverage(float* PDF4QT_RESTRICT target, const int* PDF4QT_RESTRICT differences, int start, int count)
{
    PDF4QT_CHECK_ROWS(1, target, differences);

    // A sum by logarithmic steps is vectorized only by Clang, with MSVC it was three times slower than one scalar loop. The
    // scalar sum with a vectorized conversion is two to three times faster with all compilers (rows of 64 and 256 pixels).
    unsigned int sum = static_cast<unsigned int>(start);
    const int end = count & ROW_MASK;
    for (int blockStart = 0; blockStart < end; blockStart += BLOCK_SIZE) // NOT VECTORIZED: a loop over the blocks
    {
        const int size = min(end - blockStart, BLOCK_SIZE);
        const int* PDF4QT_RESTRICT differencesBlock = differences + blockStart;
        float* PDF4QT_RESTRICT targetBlock = target + blockStart;
        int sums[BLOCK_SIZE];
        for (int i = 0; i < size; i += 4) // NOT VECTORIZED: every sum needs the one before it
        {
            sum += static_cast<unsigned int>(differencesBlock[i]);
            sums[i] = static_cast<int>(sum);
            sum += static_cast<unsigned int>(differencesBlock[i + 1]);
            sums[i + 1] = static_cast<int>(sum);
            sum += static_cast<unsigned int>(differencesBlock[i + 2]);
            sums[i + 2] = static_cast<int>(sum);
            sum += static_cast<unsigned int>(differencesBlock[i + 3]);
            sums[i + 3] = static_cast<int>(sum);
        }
        for (int i = 0; i < size; ++i)
        {
            targetBlock[i] = min(max((static_cast<float>(sums[i]) - 32.0f) * (1.0f / 16777152.0f), 0.0f), 1.0f);
        }
    }
}

void PDF4QT_KERNEL_CLASS::over(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT top, const float* PDF4QT_RESTRICT alpha, const float* PDF4QT_RESTRICT bottom, int count)
{
    PDF4QT_CHECK_ROWS(1, target, top, alpha, bottom);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = top[i] + (1.0f - alpha[i]) * bottom[i];
    }
}

void PDF4QT_KERNEL_CLASS::overConstant(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT top, const float* PDF4QT_RESTRICT alpha, float bottom, int count)
{
    PDF4QT_CHECK_ROWS(1, target, top, alpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = top[i] + (1.0f - alpha[i]) * bottom;
    }
}

void PDF4QT_KERNEL_CLASS::accumulate(float* PDF4QT_RESTRICT group, const float* PDF4QT_RESTRICT keep, const float* PDF4QT_RESTRICT alpha, const float* PDF4QT_RESTRICT color, int count)
{
    PDF4QT_CHECK_ROWS(1, group, keep, alpha, color);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        group[i] = (1.0f - keep[i]) * group[i] + alpha[i] * color[i];
    }
}

void PDF4QT_KERNEL_CLASS::accumulateConstant(float* PDF4QT_RESTRICT group, const float* PDF4QT_RESTRICT keep, const float* PDF4QT_RESTRICT alpha, float color, int count)
{
    PDF4QT_CHECK_ROWS(1, group, keep, alpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        group[i] = (1.0f - keep[i]) * group[i] + alpha[i] * color;
    }
}

void PDF4QT_KERNEL_CLASS::accumulatePremultiplied(float* PDF4QT_RESTRICT group, const float* PDF4QT_RESTRICT keep, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, group, keep, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        group[i] = (1.0f - keep[i]) * group[i] + source[i];
    }
}

void PDF4QT_KERNEL_CLASS::fillStrokeAlpha(float* PDF4QT_RESTRICT fillWeight, float* PDF4QT_RESTRICT alpha, const float* PDF4QT_RESTRICT fillAlpha, const float* PDF4QT_RESTRICT strokeShape, const float* PDF4QT_RESTRICT strokeAlpha, int count)
{
    PDF4QT_CHECK_ROWS(2, fillWeight, alpha, fillAlpha, strokeShape, strokeAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float weight = (1.0f - strokeShape[i]) * fillAlpha[i];
        fillWeight[i] = weight;
        alpha[i] = weight + strokeAlpha[i];
    }
}

void PDF4QT_KERNEL_CLASS::mix(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT firstWeight, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT secondWeight, const float* PDF4QT_RESTRICT second, int count)
{
    PDF4QT_CHECK_ROWS(1, target, firstWeight, first, secondWeight, second);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = firstWeight[i] * first[i] + secondWeight[i] * second[i];
    }
}

void PDF4QT_KERNEL_CLASS::mixConstant(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT firstWeight, float first, const float* PDF4QT_RESTRICT secondWeight, float second, int count)
{
    PDF4QT_CHECK_ROWS(1, target, firstWeight, secondWeight);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = firstWeight[i] * first + secondWeight[i] * second;
    }
}

void PDF4QT_KERNEL_CLASS::unpremultiply(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, const float* PDF4QT_RESTRICT alpha, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source, alpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = min(max(source[i] / max(alpha[i], EPSILON), 0.0f), 1.0f);
    }
}

void PDF4QT_KERNEL_CLASS::blendMultiply(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeMultiply(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendMultiplyConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeMultiply(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendScreen(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeScreen(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendScreenConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeScreen(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendOverlay(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeOverlay(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendOverlayConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeOverlay(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendDarken(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeDarken(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendDarkenConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeDarken(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendLighten(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeLighten(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendLightenConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeLighten(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendColorDodge(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeColorDodge(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendColorDodgeConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeColorDodge(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendColorBurn(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeColorBurn(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendColorBurnConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeColorBurn(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendHardLight(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeHardLight(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendHardLightConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeHardLight(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendSoftLight(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeSoftLight(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendSoftLightConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeSoftLight(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendDifference(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeDifference(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendDifferenceConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeDifference(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendExclusion(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeExclusion(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendExclusionConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeExclusion(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendTintSoftLight(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeTintSoftLight(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendTintSoftLightConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeTintSoftLight(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendTintDifference(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeTintDifference(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendTintDifferenceConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeTintDifference(backdrop[i], ab, source);
    }
}

void PDF4QT_KERNEL_CLASS::blendTintExclusion(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float cs = source[i];
        result[i] = (1.0f - ab) * cs + modeTintExclusion(backdrop[i], ab, cs);
    }
}

void PDF4QT_KERNEL_CLASS::blendTintExclusionConstant(float* PDF4QT_RESTRICT result, const float* PDF4QT_RESTRICT backdrop, const float* PDF4QT_RESTRICT backdropAlpha, float source, int count)
{
    PDF4QT_CHECK_ROWS(1, result, backdrop, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        result[i] = (1.0f - ab) * source + modeTintExclusion(backdrop[i], ab, source);
    }
}

// Nonseparable blend modes: a color with the hue of one color (br, bg, bb is the backdrop, sr, sg, sb the source), its
// saturation (SetSat) and its luminosity (SetLum) changed. For the complements of all colors the result is the
// complement: the saturation is the same, the luminosity and the distances from it are complemented.

void PDF4QT_KERNEL_CLASS::blendHue(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha, sourceRed, sourceGreen, sourceBlue);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float sr = sourceRed[i];
        const float sg = sourceGreen[i];
        const float sb = sourceBlue[i];
        const float lowest = min(min(sr, sg), sb);
        const float factor = getSaturationFactor(getSaturation(br, bg, bb), getSaturation(sr, sg, sb));
        const float cr = (sr - lowest) * factor;
        const float cg = (sg - lowest) * factor;
        const float cb = (sb - lowest) * factor;
        const float luminosity = getLuminosity(cr, cg, cb);
        const float target = getLuminosity(br, bg, bb);
        const float dr = cr - luminosity;
        const float dg = cg - luminosity;
        const float db = cb - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sr + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sg + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sb + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::blendHueConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float lowest = min(min(sourceRed, sourceGreen), sourceBlue);
        const float factor = getSaturationFactor(getSaturation(br, bg, bb), getSaturation(sourceRed, sourceGreen, sourceBlue));
        const float cr = (sourceRed - lowest) * factor;
        const float cg = (sourceGreen - lowest) * factor;
        const float cb = (sourceBlue - lowest) * factor;
        const float luminosity = getLuminosity(cr, cg, cb);
        const float target = getLuminosity(br, bg, bb);
        const float dr = cr - luminosity;
        const float dg = cg - luminosity;
        const float db = cb - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sourceRed + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sourceGreen + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sourceBlue + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::blendSaturation(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha, sourceRed, sourceGreen, sourceBlue);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float sr = sourceRed[i];
        const float sg = sourceGreen[i];
        const float sb = sourceBlue[i];
        const float lowest = min(min(br, bg), bb);
        const float factor = getSaturationFactor(getSaturation(sr, sg, sb), getSaturation(br, bg, bb));
        const float cr = (br - lowest) * factor;
        const float cg = (bg - lowest) * factor;
        const float cb = (bb - lowest) * factor;
        const float luminosity = getLuminosity(cr, cg, cb);
        const float target = getLuminosity(br, bg, bb);
        const float dr = cr - luminosity;
        const float dg = cg - luminosity;
        const float db = cb - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sr + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sg + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sb + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::blendSaturationConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float lowest = min(min(br, bg), bb);
        const float factor = getSaturationFactor(getSaturation(sourceRed, sourceGreen, sourceBlue), getSaturation(br, bg, bb));
        const float cr = (br - lowest) * factor;
        const float cg = (bg - lowest) * factor;
        const float cb = (bb - lowest) * factor;
        const float luminosity = getLuminosity(cr, cg, cb);
        const float target = getLuminosity(br, bg, bb);
        const float dr = cr - luminosity;
        const float dg = cg - luminosity;
        const float db = cb - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sourceRed + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sourceGreen + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sourceBlue + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::blendColor(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha, sourceRed, sourceGreen, sourceBlue);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float sr = sourceRed[i];
        const float sg = sourceGreen[i];
        const float sb = sourceBlue[i];
        const float luminosity = getLuminosity(sr, sg, sb);
        const float target = getLuminosity(br, bg, bb);
        const float dr = sr - luminosity;
        const float dg = sg - luminosity;
        const float db = sb - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sr + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sg + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sb + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::blendColorConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float luminosity = getLuminosity(sourceRed, sourceGreen, sourceBlue);
        const float target = getLuminosity(br, bg, bb);
        const float dr = sourceRed - luminosity;
        const float dg = sourceGreen - luminosity;
        const float db = sourceBlue - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sourceRed + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sourceGreen + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sourceBlue + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::blendLuminosity(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, const float* PDF4QT_RESTRICT sourceRed, const float* PDF4QT_RESTRICT sourceGreen, const float* PDF4QT_RESTRICT sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha, sourceRed, sourceGreen, sourceBlue);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float sr = sourceRed[i];
        const float sg = sourceGreen[i];
        const float sb = sourceBlue[i];
        const float luminosity = getLuminosity(br, bg, bb);
        const float target = getLuminosity(sr, sg, sb);
        const float dr = br - luminosity;
        const float dg = bg - luminosity;
        const float db = bb - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sr + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sg + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sb + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::blendLuminosityConstant(float* PDF4QT_RESTRICT red, float* PDF4QT_RESTRICT green, float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT backdropRed, const float* PDF4QT_RESTRICT backdropGreen, const float* PDF4QT_RESTRICT backdropBlue, const float* PDF4QT_RESTRICT backdropAlpha, float sourceRed, float sourceGreen, float sourceBlue, int count)
{
    PDF4QT_CHECK_ROWS(3, red, green, blue, backdropRed, backdropGreen, backdropBlue, backdropAlpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const float ab = backdropAlpha[i];
        const float divisor = max(ab, EPSILON);
        const float br = backdropRed[i] / divisor;
        const float bg = backdropGreen[i] / divisor;
        const float bb = backdropBlue[i] / divisor;
        const float luminosity = getLuminosity(br, bg, bb);
        const float target = getLuminosity(sourceRed, sourceGreen, sourceBlue);
        const float dr = br - luminosity;
        const float dg = bg - luminosity;
        const float db = bb - luminosity;
        const float clip = getClip(target, dr, dg, db);
        red[i] = (1.0f - ab) * sourceRed + ab * (target + dr * clip);
        green[i] = (1.0f - ab) * sourceGreen + ab * (target + dg * clip);
        blue[i] = (1.0f - ab) * sourceBlue + ab * (target + db * clip);
    }
}

void PDF4QT_KERNEL_CLASS::convertFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, float scale, float offset, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = offset + static_cast<float>(static_cast<int>(source[i])) * scale;
    }
}

void PDF4QT_KERNEL_CLASS::convertFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, float scale, float offset, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = offset + static_cast<float>(static_cast<int>(source[i])) * scale;
    }
}

void PDF4QT_KERNEL_CLASS::extractFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, int stride, float scale, float offset, int count)
{
    PDF4QT_CHECK_ROWS(1, target);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; i += 4) // NOT VECTORIZED: the distance of the reads is not constant
    {
        // Four pixels at once, else MSVC joins this loop with the next one and vectorizes none
        target[i] = static_cast<float>(static_cast<int>(source[i * stride]));
        target[i + 1] = static_cast<float>(static_cast<int>(source[(i + 1) * stride]));
        target[i + 2] = static_cast<float>(static_cast<int>(source[(i + 2) * stride]));
        target[i + 3] = static_cast<float>(static_cast<int>(source[(i + 3) * stride]));
    }
    for (int i = 0; i < end; ++i)
    {
        target[i] = offset + target[i] * scale;
    }
}

void PDF4QT_KERNEL_CLASS::extractFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, int stride, float scale, float offset, int count)
{
    PDF4QT_CHECK_ROWS(1, target);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; i += 4) // NOT VECTORIZED: the distance of the reads is not constant
    {
        // Four pixels at once, else MSVC joins this loop with the next one and vectorizes none
        target[i] = static_cast<float>(static_cast<int>(source[i * stride]));
        target[i + 1] = static_cast<float>(static_cast<int>(source[(i + 1) * stride]));
        target[i + 2] = static_cast<float>(static_cast<int>(source[(i + 2) * stride]));
        target[i + 3] = static_cast<float>(static_cast<int>(source[(i + 3) * stride]));
    }
    for (int i = 0; i < end; ++i)
    {
        target[i] = offset + target[i] * scale;
    }
}

void PDF4QT_KERNEL_CLASS::interleave(float* PDF4QT_RESTRICT target, const float* const* sources, int sourceCount, float scale, int count)
{
    const int end = count & ROW_MASK;
    if (sourceCount == 3)
    {
        const float* PDF4QT_RESTRICT source0 = sources[0];
        const float* PDF4QT_RESTRICT source1 = sources[1];
        const float* PDF4QT_RESTRICT source2 = sources[2];
        PDF4QT_CHECK_ROWS(1, Row(target, 3), source0, source1, source2);
        for (int i = 0; i < end; ++i) // NOT VECTORIZED: the writes are interleaved
        {
            target[3 * i] = source0[i] * scale;
            target[3 * i + 1] = source1[i] * scale;
            target[3 * i + 2] = source2[i] * scale;
        }
        return;
    }

    if (sourceCount == 4)
    {
        const float* PDF4QT_RESTRICT source0 = sources[0];
        const float* PDF4QT_RESTRICT source1 = sources[1];
        const float* PDF4QT_RESTRICT source2 = sources[2];
        const float* PDF4QT_RESTRICT source3 = sources[3];
        PDF4QT_CHECK_ROWS(1, Row(target, 4), source0, source1, source2, source3);
        for (int i = 0; i < end; ++i) // NOT VECTORIZED: the writes are interleaved
        {
            target[4 * i] = source0[i] * scale;
            target[4 * i + 1] = source1[i] * scale;
            target[4 * i + 2] = source2[i] * scale;
            target[4 * i + 3] = source3[i] * scale;
        }
        return;
    }

    for (int j = 0; j < sourceCount; ++j) // NOT VECTORIZED: a loop over the rows
    {
        const float* PDF4QT_RESTRICT source = sources[j];
        PDF4QT_CHECK_ROWS(1, Row(target, sourceCount), source);
        for (int i = 0; i < end; ++i) // NOT VECTORIZED: the writes are interleaved
        {
            target[i * sourceCount + j] = source[i] * scale;
        }
    }
}

void PDF4QT_KERNEL_CLASS::deinterleave(float* const* targets, int targetCount, const float* PDF4QT_RESTRICT source, float scale, int count)
{
    const int end = count & ROW_MASK;
    if (targetCount == 3)
    {
        float* PDF4QT_RESTRICT target0 = targets[0];
        float* PDF4QT_RESTRICT target1 = targets[1];
        float* PDF4QT_RESTRICT target2 = targets[2];
        PDF4QT_CHECK_ROWS(3, target0, target1, target2, Row(source, 3));
        for (int i = 0; i < end; ++i) // NOT VECTORIZED: the reads are interleaved
        {
            target0[i] = source[3 * i] * scale;
            target1[i] = source[3 * i + 1] * scale;
            target2[i] = source[3 * i + 2] * scale;
        }
        return;
    }

    if (targetCount == 4)
    {
        float* PDF4QT_RESTRICT target0 = targets[0];
        float* PDF4QT_RESTRICT target1 = targets[1];
        float* PDF4QT_RESTRICT target2 = targets[2];
        float* PDF4QT_RESTRICT target3 = targets[3];
        PDF4QT_CHECK_ROWS(4, target0, target1, target2, target3, Row(source, 4));
        for (int i = 0; i < end; ++i) // NOT VECTORIZED: the reads are interleaved
        {
            target0[i] = source[4 * i] * scale;
            target1[i] = source[4 * i + 1] * scale;
            target2[i] = source[4 * i + 2] * scale;
            target3[i] = source[4 * i + 3] * scale;
        }
        return;
    }

    for (int j = 0; j < targetCount; ++j) // NOT VECTORIZED: a loop over the rows
    {
        float* PDF4QT_RESTRICT target = targets[j];
        PDF4QT_CHECK_ROWS(1, target, Row(source, targetCount));
        for (int i = 0; i < end; ++i) // NOT VECTORIZED: the reads are interleaved
        {
            target[i] = source[i * targetCount + j] * scale;
        }
    }
}

void PDF4QT_KERNEL_CLASS::convertToUInt8(unsigned char* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = static_cast<unsigned char>(toInteger(source[i], 255.0f));
    }
}

void PDF4QT_KERNEL_CLASS::convertToUInt16(unsigned short* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = static_cast<unsigned short>(toInteger(source[i], 65535.0f));
    }
}

void PDF4QT_KERNEL_CLASS::packArgb32(unsigned int* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT red, const float* PDF4QT_RESTRICT green, const float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT alpha, int count)
{
    PDF4QT_CHECK_ROWS(1, target, red, green, blue, alpha);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const unsigned int r = static_cast<unsigned int>(toInteger(red[i], 255.0f));
        const unsigned int g = static_cast<unsigned int>(toInteger(green[i], 255.0f));
        const unsigned int b = static_cast<unsigned int>(toInteger(blue[i], 255.0f));
        const unsigned int a = static_cast<unsigned int>(toInteger(alpha[i], 255.0f));
        target[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }
}

void PDF4QT_KERNEL_CLASS::packRgba64(unsigned short* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT red, const float* PDF4QT_RESTRICT green, const float* PDF4QT_RESTRICT blue, const float* PDF4QT_RESTRICT alpha, int count)
{
    PDF4QT_CHECK_ROWS(1, Row(target, 4), red, green, blue, alpha);
    const int end = count & ROW_MASK;
    for (int start = 0; start < end; start += BLOCK_SIZE) // NOT VECTORIZED: a loop over the blocks
    {
        const int size = min(end - start, BLOCK_SIZE);
        const float* PDF4QT_RESTRICT redBlock = red + start;
        const float* PDF4QT_RESTRICT greenBlock = green + start;
        const float* PDF4QT_RESTRICT blueBlock = blue + start;
        const float* PDF4QT_RESTRICT alphaBlock = alpha + start;
        unsigned short* PDF4QT_RESTRICT targetBlock = target + 4 * start;
        unsigned int redGreen[BLOCK_SIZE];
        unsigned int blueAlpha[BLOCK_SIZE];
        for (int i = 0; i < size; ++i)
        {
            redGreen[i] = static_cast<unsigned int>(toInteger(redBlock[i], 65535.0f)) | (static_cast<unsigned int>(toInteger(greenBlock[i], 65535.0f)) << 16);
        }
        for (int i = 0; i < size; ++i)
        {
            blueAlpha[i] = static_cast<unsigned int>(toInteger(blueBlock[i], 65535.0f)) | (static_cast<unsigned int>(toInteger(alphaBlock[i], 65535.0f)) << 16);
        }
        for (int i = 0; i < size; ++i) // NOT VECTORIZED: the writes are interleaved
        {
            targetBlock[4 * i] = static_cast<unsigned short>(redGreen[i]);
            targetBlock[4 * i + 1] = static_cast<unsigned short>(redGreen[i] >> 16);
            targetBlock[4 * i + 2] = static_cast<unsigned short>(blueAlpha[i]);
            targetBlock[4 * i + 3] = static_cast<unsigned short>(blueAlpha[i] >> 16);
        }
    }
}

void PDF4QT_KERNEL_CLASS::reduceHalf(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT upper, const float* PDF4QT_RESTRICT lower, int count)
{
    PDF4QT_CHECK_ROWS(1, target, Row(upper, 2), Row(lower, 2));
    const int end = count & ROW_MASK;
    for (int start = 0; start < end; start += BLOCK_SIZE) // NOT VECTORIZED: a loop over the blocks
    {
        const int size = min(end - start, BLOCK_SIZE);
        const int doubleSize = 2 * size;
        const float* PDF4QT_RESTRICT upperBlock = upper + 2 * start;
        const float* PDF4QT_RESTRICT lowerBlock = lower + 2 * start;
        float* PDF4QT_RESTRICT targetBlock = target + start;
        float sums[2 * BLOCK_SIZE];
        for (int i = 0; i < doubleSize; ++i)
        {
            sums[i] = (upperBlock[i] + lowerBlock[i]) * 0.25f;
        }
        for (int i = 0; i < size; ++i) // NOT VECTORIZED: the reads are interleaved
        {
            targetBlock[i] = sums[2 * i] + sums[2 * i + 1];
        }
    }
}

void PDF4QT_KERNEL_CLASS::imagePositions(int* PDF4QT_RESTRICT index, float* PDF4QT_RESTRICT fraction, double start, double step, int first, double maximum, int lastIndex, int count)
{
    PDF4QT_CHECK_ROWS(2, index, fraction);
    const double last = static_cast<double>(lastIndex);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        const double position = min(max(start + step * static_cast<double>(first + i), 0.0), maximum);
        const int integer = static_cast<int>(min(position, last));
        index[i] = integer;
        fraction[i] = static_cast<float>(position - static_cast<double>(integer));
    }
}

void PDF4QT_KERNEL_CLASS::addRowOffset(int* PDF4QT_RESTRICT index, const int* PDF4QT_RESTRICT row, int stride, int count)
{
    PDF4QT_CHECK_ROWS(1, index, row);
    const double factor = static_cast<double>(stride);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        index[i] = static_cast<int>(static_cast<double>(row[i]) * factor + static_cast<double>(index[i]));
    }
}

void PDF4QT_KERNEL_CLASS::gather(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, int count)
{
    PDF4QT_CHECK_ROWS(1, target, index);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i) // NOT VECTORIZED: reads by an index
    {
        target[i] = source[index[i]];
    }
}

void PDF4QT_KERNEL_CLASS::sampleBilinear(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, int right, int down, const float* PDF4QT_RESTRICT x, const float* PDF4QT_RESTRICT y, int count)
{
    PDF4QT_CHECK_ROWS(1, target, index, x, y);
    const int end = count & ROW_MASK;
    for (int start = 0; start < end; start += BLOCK_SIZE) // NOT VECTORIZED: a loop over the blocks
    {
        const int size = min(end - start, BLOCK_SIZE);
        const int* PDF4QT_RESTRICT indexBlock = index + start;
        const float* PDF4QT_RESTRICT xBlock = x + start;
        const float* PDF4QT_RESTRICT yBlock = y + start;
        float* PDF4QT_RESTRICT targetBlock = target + start;
        float upperLeft[BLOCK_SIZE];
        float upperRight[BLOCK_SIZE];
        float lowerLeft[BLOCK_SIZE];
        float lowerRight[BLOCK_SIZE];
        for (int i = 0; i < size; ++i) // NOT VECTORIZED: reads by an index
        {
            const float* pixel = source + indexBlock[i];
            upperLeft[i] = pixel[0];
            upperRight[i] = pixel[right];
            lowerLeft[i] = pixel[down];
            lowerRight[i] = pixel[down + right];
        }
        for (int i = 0; i < size; ++i)
        {
            const float upper = upperLeft[i] + (upperRight[i] - upperLeft[i]) * xBlock[i];
            const float lower = lowerLeft[i] + (lowerRight[i] - lowerLeft[i]) * xBlock[i];
            targetBlock[i] = upper + (lower - upper) * yBlock[i];
        }
    }
}

void PDF4QT_KERNEL_CLASS::addScaledFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = target[i] + static_cast<float>(static_cast<int>(source[i])) * factor;
    }
}

void PDF4QT_KERNEL_CLASS::addScaledFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = target[i] + static_cast<float>(static_cast<int>(source[i])) * factor;
    }
}

void PDF4QT_KERNEL_CLASS::addProductFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, const float* PDF4QT_RESTRICT weights, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target, weights);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = target[i] + static_cast<float>(static_cast<int>(source[i])) * (weights[i] * factor);
    }
}

void PDF4QT_KERNEL_CLASS::addProductFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, const float* PDF4QT_RESTRICT weights, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target, weights);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = target[i] + static_cast<float>(static_cast<int>(source[i])) * (weights[i] * factor);
    }
}

void PDF4QT_KERNEL_CLASS::swapBytes(unsigned short* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(1, target);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = static_cast<unsigned short>((source[i] << 8) | (source[i] >> 8));
    }
}

void PDF4QT_KERNEL_CLASS::gatherFromUInt8(float* PDF4QT_RESTRICT target, const unsigned char* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target, index);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i) // NOT VECTORIZED: reads by an index
    {
        target[i] = static_cast<float>(static_cast<int>(source[index[i]])) * factor;
    }
}

void PDF4QT_KERNEL_CLASS::gatherFromUInt16(float* PDF4QT_RESTRICT target, const unsigned short* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, float factor, int count)
{
    PDF4QT_CHECK_ROWS(1, target, index);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i) // NOT VECTORIZED: reads by an index
    {
        target[i] = static_cast<float>(static_cast<int>(source[index[i]])) * factor;
    }
}

void PDF4QT_KERNEL_CLASS::reduceColumns(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int stride, const int* PDF4QT_RESTRICT index, const int* PDF4QT_RESTRICT innerCount, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT inner, const float* PDF4QT_RESTRICT beforeLast, const float* PDF4QT_RESTRICT last, int count)
{
    PDF4QT_CHECK_ROWS(1, target, index, innerCount, first, inner, beforeLast, last);
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i) // NOT VECTORIZED: reads by an index
    {
        const float* pixel = source + index[i];
        const int size = innerCount[i];
        const float begin = pixel[0] * first[i];
        float sum = 0.0f;
        pixel += stride;
        for (int j = 0; j < size; ++j) // NOT VECTORIZED: a sum in the order of the pixels
        {
            sum += pixel[0];
            pixel += stride;
        }
        target[i] = begin + sum * inner[i] + pixel[0] * beforeLast[i] + pixel[stride] * last[i];
    }
}

void PDF4QT_KERNEL_CLASS::reducePixels(float* const* targets, int componentCount, const float* PDF4QT_RESTRICT source, const int* PDF4QT_RESTRICT index, const int* PDF4QT_RESTRICT innerCount, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT inner, const float* PDF4QT_RESTRICT beforeLast, const float* PDF4QT_RESTRICT last, int count)
{
    const int end = count & ROW_MASK;
    if (componentCount == 3)
    {
        float* PDF4QT_RESTRICT target0 = targets[0];
        float* PDF4QT_RESTRICT target1 = targets[1];
        float* PDF4QT_RESTRICT target2 = targets[2];
        PDF4QT_CHECK_ROWS(3, target0, target1, target2, index, innerCount, first, inner, beforeLast, last);
        for (int i = 0; i < end; ++i) // NOT VECTORIZED: reads by an index
        {
            const float* pixel = source + index[i];
            const int size = innerCount[i];
            const float firstWeight = first[i];
            const float innerWeight = inner[i];
            const float beforeLastWeight = beforeLast[i];
            const float lastWeight = last[i];
            const float begin0 = pixel[0] * firstWeight;
            const float begin1 = pixel[1] * firstWeight;
            const float begin2 = pixel[2] * firstWeight;
            float sum0 = 0.0f;
            float sum1 = 0.0f;
            float sum2 = 0.0f;
            pixel += 3;
            for (int j = 0; j < size; ++j) // NOT VECTORIZED: a sum in the order of the pixels
            {
                sum0 += pixel[0];
                sum1 += pixel[1];
                sum2 += pixel[2];
                pixel += 3;
            }
            target0[i] = begin0 + sum0 * innerWeight + pixel[0] * beforeLastWeight + pixel[3] * lastWeight;
            target1[i] = begin1 + sum1 * innerWeight + pixel[1] * beforeLastWeight + pixel[4] * lastWeight;
            target2[i] = begin2 + sum2 * innerWeight + pixel[2] * beforeLastWeight + pixel[5] * lastWeight;
        }
        return;
    }

    float* PDF4QT_RESTRICT target0 = targets[0];
    float* PDF4QT_RESTRICT target1 = targets[1];
    float* PDF4QT_RESTRICT target2 = targets[2];
    float* PDF4QT_RESTRICT target3 = targets[3];
    PDF4QT_CHECK_ROWS(4, target0, target1, target2, target3, index, innerCount, first, inner, beforeLast, last);
    for (int i = 0; i < end; ++i) // NOT VECTORIZED: reads by an index
    {
        const float* pixel = source + index[i];
        const int size = innerCount[i];
        const float firstWeight = first[i];
        const float innerWeight = inner[i];
        const float beforeLastWeight = beforeLast[i];
        const float lastWeight = last[i];
        const float begin0 = pixel[0] * firstWeight;
        const float begin1 = pixel[1] * firstWeight;
        const float begin2 = pixel[2] * firstWeight;
        const float begin3 = pixel[3] * firstWeight;
        float sum0 = 0.0f;
        float sum1 = 0.0f;
        float sum2 = 0.0f;
        float sum3 = 0.0f;
        pixel += 4;
        for (int j = 0; j < size; ++j) // NOT VECTORIZED: a sum in the order of the pixels
        {
            sum0 += pixel[0];
            sum1 += pixel[1];
            sum2 += pixel[2];
            sum3 += pixel[3];
            pixel += 4;
        }
        target0[i] = begin0 + sum0 * innerWeight + pixel[0] * beforeLastWeight + pixel[4] * lastWeight;
        target1[i] = begin1 + sum1 * innerWeight + pixel[1] * beforeLastWeight + pixel[5] * lastWeight;
        target2[i] = begin2 + sum2 * innerWeight + pixel[2] * beforeLastWeight + pixel[6] * lastWeight;
        target3[i] = begin3 + sum3 * innerWeight + pixel[3] * beforeLastWeight + pixel[7] * lastWeight;
    }
}

void PDF4QT_KERNEL_CLASS::mixColumns(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source, int stride, const int* PDF4QT_RESTRICT index, const float* PDF4QT_RESTRICT first, const float* PDF4QT_RESTRICT beforeLast, const float* PDF4QT_RESTRICT last, int count)
{
    PDF4QT_CHECK_ROWS(1, target, index, first, beforeLast, last);
    const int end = count & ROW_MASK;
    for (int start = 0; start < end; start += BLOCK_SIZE) // NOT VECTORIZED: a loop over the blocks
    {
        const int size = min(end - start, BLOCK_SIZE);
        const int* PDF4QT_RESTRICT indexBlock = index + start;
        const float* PDF4QT_RESTRICT firstBlock = first + start;
        const float* PDF4QT_RESTRICT beforeLastBlock = beforeLast + start;
        const float* PDF4QT_RESTRICT lastBlock = last + start;
        float* PDF4QT_RESTRICT targetBlock = target + start;
        float left[BLOCK_SIZE];
        float middle[BLOCK_SIZE];
        float right[BLOCK_SIZE];
        for (int i = 0; i < size; ++i) // NOT VECTORIZED: reads by an index
        {
            const float* pixel = source + indexBlock[i];
            left[i] = pixel[0];
            middle[i] = pixel[stride];
            right[i] = pixel[2 * stride];
        }
        for (int i = 0; i < size; ++i)
        {
            targetBlock[i] = left[i] * firstBlock[i] + middle[i] * beforeLastBlock[i] + right[i] * lastBlock[i];
        }
    }
}

void PDF4QT_KERNEL_CLASS::combine3(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source0, const float* PDF4QT_RESTRICT source1, const float* PDF4QT_RESTRICT source2, const float* PDF4QT_RESTRICT coefficients, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source0, source1, source2);
    const float c0 = coefficients[0];
    const float c1 = coefficients[1];
    const float c2 = coefficients[2];
    const float constant = coefficients[3];
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = c0 * source0[i] + c1 * source1[i] + c2 * source2[i] + constant;
    }
}

void PDF4QT_KERNEL_CLASS::combine4(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT source0, const float* PDF4QT_RESTRICT source1, const float* PDF4QT_RESTRICT source2, const float* PDF4QT_RESTRICT source3, const float* PDF4QT_RESTRICT coefficients, int count)
{
    PDF4QT_CHECK_ROWS(1, target, source0, source1, source2, source3);
    const float c0 = coefficients[0];
    const float c1 = coefficients[1];
    const float c2 = coefficients[2];
    const float c3 = coefficients[3];
    const float constant = coefficients[4];
    const int end = count & ROW_MASK;
    for (int i = 0; i < end; ++i)
    {
        target[i] = c0 * source0[i] + c1 * source1[i] + c2 * source2[i] + c3 * source3[i] + constant;
    }
}

void PDF4QT_KERNEL_CLASS::interpolate(float* PDF4QT_RESTRICT target, const float* PDF4QT_RESTRICT table, const float* PDF4QT_RESTRICT position, int count)
{
    PDF4QT_CHECK_ROWS(1, target, position);
    const int end = count & ROW_MASK;
    for (int start = 0; start < end; start += BLOCK_SIZE) // NOT VECTORIZED: a loop over the blocks
    {
        const int blockSize = min(end - start, BLOCK_SIZE);
        const float* PDF4QT_RESTRICT positionBlock = position + start;
        float* PDF4QT_RESTRICT targetBlock = target + start;
        int index[BLOCK_SIZE];
        float fraction[BLOCK_SIZE];
        float lower[BLOCK_SIZE];
        float upper[BLOCK_SIZE];
        for (int i = 0; i < blockSize; ++i)
        {
            const int integer = static_cast<int>(positionBlock[i]);
            index[i] = integer;
            fraction[i] = positionBlock[i] - static_cast<float>(integer);
        }
        for (int i = 0; i < blockSize; ++i) // NOT VECTORIZED: reads by an index
        {
            const float* values = table + index[i];
            lower[i] = values[0];
            upper[i] = values[1];
        }
        for (int i = 0; i < blockSize; ++i)
        {
            targetBlock[i] = lower[i] + (upper[i] - lower[i]) * fraction[i];
        }
    }
}

void PDF4QT_KERNEL_CLASS::combine(float* PDF4QT_RESTRICT target, const float* const* sources, int sourceCount, const float* PDF4QT_RESTRICT coefficients, int count)
{
    PDF4QT_CHECK_ROWS(1, target);
    const int end = count & ROW_MASK;
    const float* PDF4QT_RESTRICT firstSource = sources[0];
    const float firstCoefficient = coefficients[0];
    const float constant = coefficients[sourceCount];
    for (int i = 0; i < end; ++i)
    {
        target[i] = constant + firstSource[i] * firstCoefficient;
    }
    for (int j = 1; j < sourceCount; ++j) // NOT VECTORIZED: a loop over the rows
    {
        const float* PDF4QT_RESTRICT source = sources[j];
        const float coefficient = coefficients[j];
        PDF4QT_CHECK_ROWS(1, target, source);
        for (int i = 0; i < end; ++i)
        {
            target[i] = target[i] + source[i] * coefficient;
        }
    }
}

float PDF4QT_KERNEL_CLASS::sum(const float* PDF4QT_RESTRICT source, int count)
{
    PDF4QT_CHECK_ROWS(0, source);
    float sums[BLOCK_SIZE];
    for (int i = 0; i < BLOCK_SIZE; ++i) // NOT VECTORIZED: the count is a constant, GCC writes the zeros without a loop
    {
        sums[i] = 0.0f;
    }

    const int end = count & ROW_MASK;
    for (int start = 0; start < end; start += BLOCK_SIZE) // NOT VECTORIZED: a loop over the blocks
    {
        const int size = min(end - start, BLOCK_SIZE);
        const float* PDF4QT_RESTRICT block = source + start;
        for (int i = 0; i < size; ++i)
        {
            sums[i] = sums[i] + block[i];
        }
    }

    for (int i = 0; i < 16; ++i) // NOT VECTORIZED: the count is a constant, GCC unrolls the loop
    {
        sums[i] = (sums[i] + sums[i + 16]) + (sums[i + 32] + sums[i + 48]);
    }

    const float sum0 = (sums[0] + sums[1]) + (sums[2] + sums[3]);
    const float sum1 = (sums[4] + sums[5]) + (sums[6] + sums[7]);
    const float sum2 = (sums[8] + sums[9]) + (sums[10] + sums[11]);
    const float sum3 = (sums[12] + sums[13]) + (sums[14] + sums[15]);
    return (sum0 + sum1) + (sum2 + sum3);
}

constinit const PDFGraphicsKernelTable PDF4QT_KERNEL_CLASS::s_table =
{
    .set = PDFGraphicsKernelSet::PDF4QT_KERNEL_SET,
    .fill = fill,
    .scale = scale,
    .addScaled = addScaled,
    .multiply = multiply,
    .multiplyBy = multiplyBy,
    .unite = unite,
    .uniteWith = uniteWith,
    .complement = complement,
    .subtract = subtract,
    .clamp = clamp,
    .runningCoverage = runningCoverage,
    .over = over,
    .overConstant = overConstant,
    .accumulate = accumulate,
    .accumulateConstant = accumulateConstant,
    .accumulatePremultiplied = accumulatePremultiplied,
    .fillStrokeAlpha = fillStrokeAlpha,
    .mix = mix,
    .mixConstant = mixConstant,
    .unpremultiply = unpremultiply,
    // The first row has additive values, the second one tints (see the comment of the blend modes)
    .blend =
    {
        { blendMultiply, blendScreen, blendOverlay, blendDarken, blendLighten, blendColorDodge,
          blendColorBurn, blendHardLight, blendSoftLight, blendDifference, blendExclusion },
        { blendScreen, blendMultiply, blendOverlay, blendLighten, blendDarken, blendColorBurn,
          blendColorDodge, blendHardLight, blendTintSoftLight, blendTintDifference, blendTintExclusion },
    },
    .blendConstant =
    {
        { blendMultiplyConstant, blendScreenConstant, blendOverlayConstant, blendDarkenConstant, blendLightenConstant, blendColorDodgeConstant,
          blendColorBurnConstant, blendHardLightConstant, blendSoftLightConstant, blendDifferenceConstant, blendExclusionConstant },
        { blendScreenConstant, blendMultiplyConstant, blendOverlayConstant, blendLightenConstant, blendDarkenConstant, blendColorBurnConstant,
          blendColorDodgeConstant, blendHardLightConstant, blendTintSoftLightConstant, blendTintDifferenceConstant, blendTintExclusionConstant },
    },
    .blendNonseparable = { blendHue, blendSaturation, blendColor, blendLuminosity },
    .blendNonseparableConstant = { blendHueConstant, blendSaturationConstant, blendColorConstant, blendLuminosityConstant },
    .convertFromUInt8 = convertFromUInt8,
    .convertFromUInt16 = convertFromUInt16,
    .extractFromUInt8 = extractFromUInt8,
    .extractFromUInt16 = extractFromUInt16,
    .interleave = interleave,
    .deinterleave = deinterleave,
    .convertToUInt8 = convertToUInt8,
    .convertToUInt16 = convertToUInt16,
    .packArgb32 = packArgb32,
    .packRgba64 = packRgba64,
    .reduceHalf = reduceHalf,
    .imagePositions = imagePositions,
    .addRowOffset = addRowOffset,
    .gather = gather,
    .sampleBilinear = sampleBilinear,
    .addScaledFromUInt8 = addScaledFromUInt8,
    .addScaledFromUInt16 = addScaledFromUInt16,
    .addProductFromUInt8 = addProductFromUInt8,
    .addProductFromUInt16 = addProductFromUInt16,
    .swapBytes = swapBytes,
    .gatherFromUInt8 = gatherFromUInt8,
    .gatherFromUInt16 = gatherFromUInt16,
    .reduceColumns = reduceColumns,
    .reducePixels = reducePixels,
    .mixColumns = mixColumns,
    .combine3 = combine3,
    .combine4 = combine4,
    .combine = combine,
    .interpolate = interpolate,
    .sum = sum,
};

const PDFGraphicsKernelTable* PDFGraphicsKernel::PDF4QT_KERNEL_TABLE()
{
    return &PDF4QT_KERNEL_CLASS::s_table;
}

}   // namespace pdf
