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

#include "pdfrastersources.h"
#include "pdfrasterimage.h"
#include "pdfrasterpattern.h"
#include "pdfrastershading.h"
#include "pdfrastersoftmask.h"
#include "pdfdbgheap.h"

namespace pdf
{

PDFRasterContentFactory::~PDFRasterContentFactory() = default;

std::shared_ptr<const PDFRasterSource> PDFRasterContentFactory::createSource(const Request& request) const
{
    const PDFRasterItem& item = *request.item;
    if (item.type == PDFRasterItem::Type::Image || item.type == PDFRasterItem::Type::StencilMask)
    {
        return PDFRasterImageFactory::createSource(request);
    }

    switch ((request.isStroke ? item.strokePaint : item.fill).type)
    {
        case PDFRasterPaint::Type::Shading:
            return PDFRasterShadingFactory::createSource(request);

        case PDFRasterPaint::Type::Tiling:
            return PDFRasterPatternFactory::createSource(request);

        case PDFRasterPaint::Type::None:
        case PDFRasterPaint::Type::Color:
            break;
    }

    return nullptr;
}

std::shared_ptr<const PDFRasterMask> PDFRasterContentFactory::createMask(const MaskRequest& request) const
{
    return PDFRasterSoftMaskFactory::createMask(request);
}

}   // namespace pdf
