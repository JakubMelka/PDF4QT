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

#ifndef PDFRASTERSOFTMASK_H
#define PDFRASTERSOFTMASK_H

#include "pdfglobal.h"
#include "pdfrasterdrawlist.h"

#include <memory>

namespace pdf
{

/// Soft masks of the graphic state in the tile renderer (roadmap/transparency-renderer-speed.md, 5.7)
class PDFRasterSoftMaskFactory
{
public:
    PDFRasterSoftMaskFactory() = delete;

    /// Creates a soft mask of the scene. A mask that cannot be prepared hides everything, and the error is reported.
    static std::shared_ptr<const PDFRasterMask> createMask(const PDFRasterSourceFactory::MaskRequest& request);
};

}   // namespace pdf

#endif // PDFRASTERSOFTMASK_H
