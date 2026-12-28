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

// A bad example of graphics_kernel_code.py --self-test: a template, as from a header of the standard library, which is
// compiled in every instruction set under the same name

namespace pdf
{
class PDF4QT_KERNEL_CLASS
{
public:
    static void accumulate(float* __restrict target, const float* __restrict keep, const float* __restrict source, int count);
};

template<typename T>
void accumulateShared(T* __restrict target, const T* __restrict source, int count)
{
    for (int i = 0; i < count; ++i)
    {
        target[i] = target[i] * source[i];
    }
}

template void accumulateShared<float>(float* __restrict target, const float* __restrict source, int count);

void PDF4QT_KERNEL_CLASS::accumulate(float* __restrict target, const float* __restrict keep, const float* __restrict, int count)
{
    accumulateShared(target, keep, count);
}

}   // namespace pdf
