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

#include "pdfgraphicskernelmemory.h"

#include <cstddef>
#include <limits>
#include <new>

namespace pdf
{

class PDFGraphicsKernelMemoryHelper
{
public:
    static constexpr PDFGraphicsKernelMemory::Mark ALIGNMENT = 64;
    static constexpr PDFGraphicsKernelMemory::Mark MAXIMUM_SIZE = (std::numeric_limits<std::ptrdiff_t>::max)() - ALIGNMENT;

    /// The smallest multiple of the alignment not under \p size (at most MAXIMUM_SIZE)
    static PDFGraphicsKernelMemory::Mark getAlignedSize(PDFGraphicsKernelMemory::Mark size);
};

PDFGraphicsKernelMemory::Mark PDFGraphicsKernelMemoryHelper::getAlignedSize(PDFGraphicsKernelMemory::Mark size)
{
    return (size + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
}

PDFGraphicsKernelMemory::PDFGraphicsKernelMemory() :
    m_block(nullptr),
    m_size(0),
    m_taken(0)
{
}

PDFGraphicsKernelMemory::~PDFGraphicsKernelMemory()
{
    ::operator delete(m_block, std::align_val_t(PDFGraphicsKernelMemoryHelper::ALIGNMENT));
}

int PDFGraphicsKernelMemory::getRowLength(int count, int pixelSize)
{
    if (count <= 0 || pixelSize <= 0)
    {
        return 0;
    }

    const int unit = pixelSize < 4 ? 64 / pixelSize : 16;
    const int maximumLength = (std::numeric_limits<int>::max)() / unit * unit;
    return count > maximumLength ? maximumLength : ((count - 1) / unit + 1) * unit;
}

bool PDFGraphicsKernelMemory::allocate(Mark size)
{
    m_taken = 0;
    if (size > PDFGraphicsKernelMemoryHelper::MAXIMUM_SIZE)
    {
        return false;
    }

    const Mark alignedSize = PDFGraphicsKernelMemoryHelper::getAlignedSize(size);
    if (alignedSize > m_size)
    {
        constexpr std::align_val_t ALIGNMENT{ PDFGraphicsKernelMemoryHelper::ALIGNMENT };
        ::operator delete(m_block, ALIGNMENT);
        m_block = nullptr;
        m_size = 0;
        m_block = ::operator new(static_cast<std::size_t>(alignedSize), ALIGNMENT);
        m_size = alignedSize;
    }

    return true;
}

PDFGraphicsKernelMemory::Mark PDFGraphicsKernelMemory::getSize() const
{
    return m_size;
}

float* PDFGraphicsKernelMemory::takeFloats(Mark count)
{
    return static_cast<float*>(take(count, sizeof(float)));
}

int* PDFGraphicsKernelMemory::takeIntegers(Mark count)
{
    return static_cast<int*>(take(count, sizeof(int)));
}

unsigned short* PDFGraphicsKernelMemory::takeShorts(Mark count)
{
    return static_cast<unsigned short*>(take(count, sizeof(unsigned short)));
}

unsigned char* PDFGraphicsKernelMemory::takeBytes(Mark count)
{
    return static_cast<unsigned char*>(take(count, sizeof(unsigned char)));
}

PDFGraphicsKernelMemory::Mark PDFGraphicsKernelMemory::getMark() const
{
    return m_taken;
}

void PDFGraphicsKernelMemory::release(Mark mark)
{
    if (mark < m_taken)
    {
        m_taken = mark;
    }
}

void* PDFGraphicsKernelMemory::take(Mark count, Mark itemSize)
{
    const Mark rest = m_size - m_taken;
    if (count > rest / itemSize)
    {
        return nullptr;
    }

    void* data = static_cast<char*>(m_block) + m_taken;
    m_taken += PDFGraphicsKernelMemoryHelper::getAlignedSize(count * itemSize);
    return data;
}

}   // namespace pdf
