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

#ifndef PDFGRAPHICSKERNELMEMORY_H
#define PDFGRAPHICSKERNELMEMORY_H

#include "pdf4qtgraphicskernel_export.h"

// Only declarations, as in pdfgraphicskernel.h
namespace pdf
{

/// The aligned memory of the rows for the kernels, one object for each thread. It owns one block, which is divided into
/// planes from its beginning; every plane starts at a multiple of 64 bytes and has whole 64 bytes. No other code
/// allocates planes. The planes are released in the reverse order by a mark, as the buffers of nested groups are:
///
///     const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
///     float* plane = memory.takeFloats(count);
///     ...
///     memory.release(mark);
class PDFGraphicsKernelMemory
{
public:
    using Mark = unsigned long long;

    PDF4QTGRAPHICSKERNELSHARED_EXPORT PDFGraphicsKernelMemory();
    PDF4QTGRAPHICSKERNELSHARED_EXPORT ~PDFGraphicsKernelMemory();

    PDFGraphicsKernelMemory(const PDFGraphicsKernelMemory&) = delete;
    PDFGraphicsKernelMemory& operator=(const PDFGraphicsKernelMemory&) = delete;

    /// Number of the pixels of a row in the memory, so that every row of a plane is aligned: the smallest multiple of 16
    /// floats, 32 shorts or 64 bytes not under \p count. \p pixelSize is 4, 2 or 1. Returns 0 for a count that is not positive
    /// or whose multiple does not fit into int.
    PDF4QTGRAPHICSKERNELSHARED_EXPORT static int getRowLength(int count, int pixelSize);

    /// Allocates a block of at least \p size bytes and releases all planes. The block is kept, when it is large enough.
    /// The content is not initialized. The size comes from the budget of the caller, false is returned only for a size
    /// that cannot be represented.
    PDF4QTGRAPHICSKERNELSHARED_EXPORT bool allocate(Mark size);

    /// Size of the block in bytes, a multiple of 64
    PDF4QTGRAPHICSKERNELSHARED_EXPORT Mark getSize() const;

    /// Memory for \p count values, not initialized; nullptr, when the rest of the block is smaller
    PDF4QTGRAPHICSKERNELSHARED_EXPORT float* takeFloats(Mark count);
    PDF4QTGRAPHICSKERNELSHARED_EXPORT int* takeIntegers(Mark count);
    PDF4QTGRAPHICSKERNELSHARED_EXPORT unsigned short* takeShorts(Mark count);
    PDF4QTGRAPHICSKERNELSHARED_EXPORT unsigned char* takeBytes(Mark count);

    /// Bytes taken from the block, a multiple of 64
    PDF4QTGRAPHICSKERNELSHARED_EXPORT Mark getMark() const;

    /// Releases everything taken after the mark, a mark returned by \p getMark. A mark over the present one does nothing.
    PDF4QTGRAPHICSKERNELSHARED_EXPORT void release(Mark mark);

private:
    void* take(Mark count, Mark itemSize);

    void* m_block;
    Mark m_size;
    Mark m_taken;
};

}   // namespace pdf

#endif // PDFGRAPHICSKERNELMEMORY_H
