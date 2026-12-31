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

// The choice of the instruction set. This file is compiled for the basic processor: nothing of another set may be used
// here.

#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS // getenv
#endif

#include "pdfgraphicskernel.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(PDF4QT_GRAPHICS_KERNEL_X64)
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif

namespace pdf
{

class PDFGraphicsKernelHelper
{
public:
    /// Has the value all bits of the mask?
    static bool hasBits(unsigned int value, unsigned int mask);

    static unsigned int getBit(PDFGraphicsKernelSet set);

#if defined(PDF4QT_GRAPHICS_KERNEL_X64)
    /// Registers EAX, EBX, ECX and EDX of a leaf of CPUID; zeros, when the processor does not have the leaf
    static void readCpuid(unsigned int leaf, unsigned int (&registers)[4]);

    static PDFGraphicsKernelProcessor readProcessor();
#endif
};

bool PDFGraphicsKernelHelper::hasBits(unsigned int value, unsigned int mask)
{
    return (value & mask) == mask;
}

unsigned int PDFGraphicsKernelHelper::getBit(PDFGraphicsKernelSet set)
{
    return 1u << static_cast<unsigned int>(set);
}

#if defined(PDF4QT_GRAPHICS_KERNEL_X64)
void PDFGraphicsKernelHelper::readCpuid(unsigned int leaf, unsigned int (&registers)[4])
{
    // The leaf 0 or 0x80000000 has the last leaf of its range
#if defined(_MSC_VER) && !defined(__clang__)
    int values[4] = { };
    __cpuid(values, static_cast<int>(leaf & 0x80000000u));
    if (static_cast<unsigned int>(values[0]) >= leaf)
    {
        __cpuidex(values, static_cast<int>(leaf), 0);
        for (int i = 0; i < 4; ++i)
        {
            registers[i] = static_cast<unsigned int>(values[i]);
        }
        return;
    }
#else
    if (__get_cpuid_count(leaf, 0, &registers[0], &registers[1], &registers[2], &registers[3]))
    {
        return;
    }
#endif

    for (unsigned int& value : registers)
    {
        value = 0;
    }
}

PDFGraphicsKernelProcessor PDFGraphicsKernelHelper::readProcessor()
{
    PDFGraphicsKernelProcessor processor = { };
    unsigned int registers[4] = { };

    readCpuid(1, registers);
    processor.leaf1Ecx = registers[2];
    readCpuid(7, registers);
    processor.leaf7Ebx = registers[1];
    readCpuid(0x80000001u, registers);
    processor.extendedLeaf1Ecx = registers[2];

    constexpr unsigned int OSXSAVE = 1u << 27;
    if (hasBits(processor.leaf1Ecx, OSXSAVE))
    {
#if defined(_MSC_VER) && !defined(__clang__)
        processor.xcr0 = static_cast<unsigned int>(_xgetbv(0));
#else
        // The built-in function needs the flag -mxsave, so the instruction is written directly
        unsigned int high = 0;
        __asm__ __volatile__("xgetbv" : "=a"(processor.xcr0), "=d"(high) : "c"(0));
#endif
    }

    return processor;
}
#endif

const PDFGraphicsKernelTable& PDFGraphicsKernel::get()
{
    static const PDFGraphicsKernelTable& table = *getTable(getSelection().set);
    return table;
}

PDFGraphicsKernelSelection PDFGraphicsKernel::getSelection()
{
    static const PDFGraphicsKernelSelection selection = select(getSupportedSets(), std::getenv("PDF4QT_GRAPHICS_KERNEL"));
    return selection;
}

const PDFGraphicsKernelTable* PDFGraphicsKernel::getTable(PDFGraphicsKernelSet set)
{
    return getTable(set, getSupportedSets());
}

const PDFGraphicsKernelTable* PDFGraphicsKernel::getTable(PDFGraphicsKernelSet set, unsigned int supportedSets)
{
    if (set < PDFGraphicsKernelSet::Scalar || set >= PDFGraphicsKernelSet::Count ||
        !PDFGraphicsKernelHelper::hasBits(supportedSets, PDFGraphicsKernelHelper::getBit(set)))
    {
        return nullptr;
    }

    switch (set)
    {
#if defined(PDF4QT_GRAPHICS_KERNEL_SCALAR)
        case PDFGraphicsKernelSet::Scalar:
            return getTableScalar();
#endif

#if defined(PDF4QT_GRAPHICS_KERNEL_X64)
        case PDFGraphicsKernelSet::Sse2:
            return getTableSse2();

        case PDFGraphicsKernelSet::Avx2:
            return getTableAvx2();

        case PDFGraphicsKernelSet::Avx512:
            return getTableAvx512();
#elif defined(PDF4QT_GRAPHICS_KERNEL_ARM64)
        case PDFGraphicsKernelSet::Neon:
            return getTableNeon();
#else
        case PDFGraphicsKernelSet::Default:
            return getTableDefault();
#endif

        default:
            return nullptr;
    }
}

const char* PDFGraphicsKernel::getName(PDFGraphicsKernelSet set)
{
    switch (set)
    {
        case PDFGraphicsKernelSet::Scalar:
            return "scalar";
        case PDFGraphicsKernelSet::Default:
            return "default";
        case PDFGraphicsKernelSet::Sse2:
            return "sse2";
        case PDFGraphicsKernelSet::Avx2:
            return "avx2";
        case PDFGraphicsKernelSet::Avx512:
            return "avx512";
        case PDFGraphicsKernelSet::Neon:
            return "neon";
        default:
            return "";
    }
}

unsigned int PDFGraphicsKernel::getX64Sets(const PDFGraphicsKernelProcessor& processor)
{
    unsigned int sets = PDFGraphicsKernelHelper::getBit(PDFGraphicsKernelSet::Sse2);

    // Everything the compilers may use with /arch:AVX2 and -march=x86-64-v3
    constexpr unsigned int LEAF_1_ECX = (1u << 0) |     // SSE3
                                        (1u << 9) |     // SSSE3
                                        (1u << 12) |    // FMA
                                        (1u << 13) |    // CMPXCHG16B
                                        (1u << 19) |    // SSE4.1
                                        (1u << 20) |    // SSE4.2
                                        (1u << 22) |    // MOVBE
                                        (1u << 23) |    // POPCNT
                                        (1u << 27) |    // OSXSAVE
                                        (1u << 28) |    // AVX
                                        (1u << 29);     // F16C
    constexpr unsigned int LEAF_7_EBX = (1u << 3) |     // BMI1
                                        (1u << 5) |     // AVX2
                                        (1u << 8);      // BMI2
    constexpr unsigned int EXTENDED_LEAF_1_ECX = (1u << 0) |    // LAHF, SAHF
                                                 (1u << 5);     // LZCNT
    constexpr unsigned int XCR0_YMM = (1u << 1) | (1u << 2);    // XMM, YMM
    if (!PDFGraphicsKernelHelper::hasBits(processor.leaf1Ecx, LEAF_1_ECX) ||
        !PDFGraphicsKernelHelper::hasBits(processor.leaf7Ebx, LEAF_7_EBX) ||
        !PDFGraphicsKernelHelper::hasBits(processor.extendedLeaf1Ecx, EXTENDED_LEAF_1_ECX) ||
        !PDFGraphicsKernelHelper::hasBits(processor.xcr0, XCR0_YMM))
    {
        return sets;
    }
    sets |= PDFGraphicsKernelHelper::getBit(PDFGraphicsKernelSet::Avx2);

    constexpr unsigned int LEAF_7_EBX_512 = (1u << 16) |    // F
                                            (1u << 17) |    // DQ
                                            (1u << 28) |    // CD
                                            (1u << 30) |    // BW
                                            (1u << 31);     // VL
    constexpr unsigned int XCR0_ZMM = (1u << 5) | (1u << 6) | (1u << 7);    // Masks, high half of ZMM0 - 15, ZMM16 - 31
    if (PDFGraphicsKernelHelper::hasBits(processor.leaf7Ebx, LEAF_7_EBX_512) &&
        PDFGraphicsKernelHelper::hasBits(processor.xcr0, XCR0_ZMM))
    {
        sets |= PDFGraphicsKernelHelper::getBit(PDFGraphicsKernelSet::Avx512);
    }

    return sets;
}

PDFGraphicsKernelSelection PDFGraphicsKernel::select(unsigned int supportedSets, const char* request)
{
    // From the widest one
    constexpr PDFGraphicsKernelSet SETS[] =
    {
        PDFGraphicsKernelSet::Avx512,
        PDFGraphicsKernelSet::Avx2,
        PDFGraphicsKernelSet::Sse2,
        PDFGraphicsKernelSet::Neon,
        PDFGraphicsKernelSet::Default,
        PDFGraphicsKernelSet::Scalar
    };

    PDFGraphicsKernelSelection selection = { PDFGraphicsKernelSet::Scalar, PDFGraphicsKernelChoice::Widest };
    for (const PDFGraphicsKernelSet set : SETS)
    {
        if (PDFGraphicsKernelHelper::hasBits(supportedSets, PDFGraphicsKernelHelper::getBit(set)))
        {
            selection.set = set;
            break;
        }
    }

    if (request && *request)
    {
        selection.choice = PDFGraphicsKernelChoice::Refused;
        for (const PDFGraphicsKernelSet set : SETS)
        {
            if (std::strcmp(request, getName(set)) == 0 && PDFGraphicsKernelHelper::hasBits(supportedSets, PDFGraphicsKernelHelper::getBit(set)))
            {
                selection.set = set;
                selection.choice = PDFGraphicsKernelChoice::Forced;
            }
        }
    }

    return selection;
}

unsigned int PDFGraphicsKernel::getSupportedSets()
{
#if defined(PDF4QT_GRAPHICS_KERNEL_X64)
    static const unsigned int processorSets = getX64Sets(PDFGraphicsKernelHelper::readProcessor());
#elif defined(PDF4QT_GRAPHICS_KERNEL_ARM64)
    const unsigned int processorSets = PDFGraphicsKernelHelper::getBit(PDFGraphicsKernelSet::Neon);
#else
    const unsigned int processorSets = PDFGraphicsKernelHelper::getBit(PDFGraphicsKernelSet::Default);
#endif

#if defined(PDF4QT_GRAPHICS_KERNEL_SCALAR)
    return processorSets | PDFGraphicsKernelHelper::getBit(PDFGraphicsKernelSet::Scalar);
#else
    return processorSets;
#endif
}

void PDFGraphicsKernel::reportBrokenRule(Rule rule)
{
    const char* message = nullptr;
    switch (rule)
    {
        case Rule::PixelCount:
            message = "the number of the pixels is not a multiple of 16";
            break;
        case Rule::Alignment:
            message = "a row is not aligned to 64 bytes";
            break;
        case Rule::Overlap:
            message = "a written row overlaps another row";
            break;
    }
    std::fprintf(stderr, "Pdf4QtGraphicsKernel: %s\n", message);
    std::fflush(stderr);
    std::abort();
}

}   // namespace pdf
