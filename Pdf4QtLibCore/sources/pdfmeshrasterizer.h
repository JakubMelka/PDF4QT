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

#ifndef PDFMESHRASTERIZER_H
#define PDFMESHRASTERIZER_H

#include "pdfglobal.h"

#include <QColor>
#include <QImage>
#include <QPointF>

#include <array>
#include <vector>

namespace pdf
{

/// Paints opaque triangles of a mesh to the image. Triangles, which have a common edge, are joined
/// without a seam and without an overlap, and only the edge of the whole mesh is smoothed.
///
/// A smoothed triangle can't be simply composited over its neighbor: both cover only a part of the
/// pixels at the common edge, so what is under the mesh is visible through them. So, a pixel, which is not
/// covered by a single triangle, is divided into samples, each sample belongs to exactly one of the
/// neighboring triangles (the last painted one, if the triangles overlap), and the color of
/// the pixel is the average of its samples.
class PDF4QTLIBCORESHARED_EXPORT PDFMeshRasterizer
{
public:
    /// Number of samples of a pixel. Each of them has its own row and its own column,
    /// so horizontal and vertical edges have the finest possible smoothing.
    static constexpr int SAMPLE_COUNT = 16;

    /// Returns the position of the sample in a pixel (coordinates are from 0 to 1)
    /// \param index Index of the sample (from 0 to SAMPLE_COUNT - 1), samples are ordered by the ordinate
    static constexpr QPointF getSamplePosition(int index)
    {
        return QPointF(FIRST_SAMPLE_X + SAMPLE_COLUMNS[index] * SAMPLE_STEP, FIRST_SAMPLE_Y + index * SAMPLE_STEP);
    }

    /// Creates the rasterizer.
    /// \param image Target image in the format Format_ARGB32_Premultiplied. Triangles are painted
    ///        over its content. The image must exist longer than the rasterizer.
    /// \param topRow The ordinate of the top row of the image (a large area is painted by
    ///        parts, coordinates of triangles are relative to the whole area)
    explicit PDFMeshRasterizer(QImage* image, int topRow);

    /// Paints the triangle over the triangles painted before
    /// \param points Vertices of the triangle, in pixels
    /// \param color Color of the triangle (it is opaque)
    void addTriangle(const std::array<QPointF, 3>& points, QRgb color);

    /// Stores colors of the divided pixels to the image. Must
    /// be called after all triangles are painted.
    void finish();

private:
    // Positions of the samples in a pixel. The columns are the van der Corput sequence, so the samples are regularly
    // distributed. The samples are a bit shifted, so they do not lie on edges with nice coordinates: if a triangle
    // has a vertex in the middle of an edge of its neighbor, then the edges differ by the rounding.
    static constexpr PDFReal SAMPLE_STEP = 1.0 / SAMPLE_COUNT;
    static constexpr PDFReal FIRST_SAMPLE_Y = 0.5 * SAMPLE_STEP + 0.0000311;
    static constexpr PDFReal FIRST_SAMPLE_X = 0.5 * SAMPLE_STEP + 0.0000173;
    static constexpr std::array<int, SAMPLE_COUNT> SAMPLE_COLUMNS = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };

    using Samples = std::array<QRgb, SAMPLE_COUNT>;

    /// Range of columns of pixels, whose sample is covered by the triangle
    struct Span
    {
        int start = 0;
        int end = 0;
    };

    /// Edge of a triangle, the first point is the top one
    struct Edge
    {
        PDFReal x = 0.0;
        PDFReal y = 0.0;
        PDFReal bottom = 0.0;
        PDFReal slope = 0.0;
    };

    /// Returns index of the first sample (in the direction, in which the index grows by 1 with each unit of
    /// \p value), whose position is not lesser than zero. It is bounded to the range from 0 to \p maximum.
    static int getFirstIndex(PDFReal value, int maximum);

    /// Paints single row of pixels
    void paintRow(int row, const std::array<Span, SAMPLE_COUNT>& spans, QRgb color);

    /// Sets a sample of the pixel
    void setSample(int row, int column, int sampleIndex, QRgb color);

    QRgb* getPixels(int row) { return reinterpret_cast<QRgb*>(m_bits + row * m_bytesPerLine); }

    uchar* m_bits = nullptr;
    qsizetype m_bytesPerLine = 0;
    int m_width = 0;
    int m_height = 0;
    int m_topRow = 0;

    std::vector<int> m_sampleIndices;       ///< For each pixel index to m_samples, or -1, when it is not divided
    std::vector<int> m_dividedPixelCounts;  ///< Number of divided pixels for each row
    std::vector<Samples> m_samples;
    std::vector<int> m_freeSamples;         ///< Unused items of m_samples
};

}   // namespace pdf

#endif // PDFMESHRASTERIZER_H
