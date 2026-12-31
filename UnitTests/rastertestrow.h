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

#ifndef RASTERTESTROW_H
#define RASTERTESTROW_H

#include <cstddef>
#include <new>
#include <vector>

namespace pdftest
{

/// Memory that begins at a multiple of 64 bytes, as the kernels of the renderer need it (pdfgraphicskernel.h)
template<typename T>
struct RasterTestRowAllocator
{
    using value_type = T;

    RasterTestRowAllocator() = default;
    template<typename Other>
    RasterTestRowAllocator(const RasterTestRowAllocator<Other>&) { }

    T* allocate(std::size_t count) { return static_cast<T*>(::operator new(count * sizeof(T), std::align_val_t(64))); }
    void deallocate(T* data, std::size_t) { ::operator delete(data, std::align_val_t(64)); }

    template<typename Other>
    bool operator==(const RasterTestRowAllocator<Other>&) const { return true; }
};

/// Values that a test gives to the renderer, or gets from it: a row, or more rows, whose length is a multiple of 16
using RasterTestRow = std::vector<float, RasterTestRowAllocator<float>>;

}   // namespace pdftest

#endif // RASTERTESTROW_H
