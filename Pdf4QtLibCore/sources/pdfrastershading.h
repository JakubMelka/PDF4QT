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

#ifndef PDFRASTERSHADING_H
#define PDFRASTERSHADING_H

#include "pdfglobal.h"
#include "pdfrasterdrawlist.h"
#include "pdfrastershadingmesh.h"

#include <memory>

namespace pdf
{

/// Sources of the colors of the shadings (ISO 32000-2, 8.7.4.5) for the operator sh and for the shading patterns of fills, strokes and text.
///
/// **Colors** are computed for each pixel, there is no table of colors and nothing is interpolated between computed ones: the parameter by the exact geometry
/// in the center of the pixel, the function by its exact value, then the conversion to the planes of the group. An equal parameter is computed once.
///
/// **Shape.** The edge of the painted area is smooth. It has the exact area of the pixel for the types 1 to 3 (the domain, the ends of a shading that is not
/// extended) and for /BBox, and the part of 64 samples for a mesh (PDFRasterShadingMesh). With /Background, the shape is 1 everywhere and
/// the shading is mixed with the background by its own shape, so both are one object (11.6.7).
class PDF4QTLIBCORESHARED_EXPORT PDFRasterShadingFactory
{
public:
    PDFRasterShadingFactory() = delete;

    /// Creates the source of the colors of a shading. It does not depend on the item, only on the shading and on the group.
    /// \returns A source that paints nothing, if the shading is wrong; the reason is reported to the request.
    static std::shared_ptr<const PDFRasterSource> createSource(const PDFRasterSourceFactory::Request& request);
    static std::shared_ptr<const PDFRasterSource> createSource(const PDFRasterSourceFactory::Request& request, const PDFRasterShadingLimits& limits);
};

}   // namespace pdf

#endif // PDFRASTERSHADING_H
