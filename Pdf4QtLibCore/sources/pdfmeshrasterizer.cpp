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

#include "pdfmeshrasterizer.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace pdf
{

PDFMeshRasterizer::PDFMeshRasterizer(QImage* image, int topRow) :
    m_bits(image->bits()),
    m_bytesPerLine(image->bytesPerLine()),
    m_width(image->width()),
    m_height(image->height()),
    m_topRow(topRow),
    m_sampleIndices(size_t(image->width()) * size_t(image->height()), -1),
    m_dividedPixelCounts(image->height(), 0)
{
    Q_ASSERT(image->format() == QImage::Format_ARGB32_Premultiplied);
}

int PDFMeshRasterizer::getFirstIndex(PDFReal value, int maximum)
{
    if (!(value > 0.0))
    {
        return 0;
    }
    if (value >= maximum)
    {
        return maximum;
    }

    // Round up
    const int index = static_cast<int>(value);
    return index < value ? index + 1 : index;
}

void PDFMeshRasterizer::addTriangle(const std::array<QPointF, 3>& points, QRgb color)
{
    PDFReal minimumX = std::numeric_limits<PDFReal>::infinity();
    PDFReal minimumY = std::numeric_limits<PDFReal>::infinity();
    PDFReal maximumX = -minimumX;
    PDFReal maximumY = -minimumY;
    for (const QPointF& point : points)
    {
        if (!std::isfinite(point.x()) || !std::isfinite(point.y()))
        {
            return;
        }
        minimumX = qMin(minimumX, point.x());
        minimumY = qMin(minimumY, point.y());
        maximumX = qMax(maximumX, point.x());
        maximumY = qMax(maximumY, point.y());
    }

    if (maximumX <= 0.0 || minimumX >= m_width || maximumY <= m_topRow || minimumY >= PDFReal(m_topRow) + m_height)
    {
        return;
    }

    // Edges from the top point to the bottom one
    std::array<Edge, 3> edges;
    int edgeCount = 0;
    for (size_t i = 0; i < points.size(); ++i)
    {
        QPointF top = points[i];
        QPointF bottom = points[(i + 1) % points.size()];
        if (top.y() == bottom.y())
        {
            continue;
        }
        if (top.y() > bottom.y())
        {
            std::swap(top, bottom);
        }

        Edge& edge = edges[edgeCount++];
        edge.x = top.x();
        edge.y = top.y();
        edge.bottom = bottom.y();
        edge.slope = (bottom.x() - top.x()) / (bottom.y() - top.y());
    }

    // Positions of the samples in a pixel. The columns are the van der Corput sequence, so the samples are regularly
    // distributed. The samples are a bit shifted, so they do not lie on edges with nice coordinates: if a triangle
    // has a vertex in the middle of an edge of its neighbor, then the edges differ by the rounding.
    constexpr PDFReal SAMPLE_STEP = 1.0 / SAMPLE_COUNT;
    constexpr PDFReal FIRST_SAMPLE_Y = 0.5 * SAMPLE_STEP + 0.0000311;
    constexpr PDFReal FIRST_SAMPLE_X = 0.5 * SAMPLE_STEP + 0.0000173;
    constexpr std::array<int, SAMPLE_COUNT> SAMPLE_COLUMNS = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };

    const int firstRow = int(std::floor(qMax(minimumY - m_topRow, 0.0)));
    const int lastRow = int(std::floor(qMin(maximumY - m_topRow, PDFReal(m_height - 1))));
    std::array<Span, SAMPLE_COUNT> spans;
    std::array<PDFReal, SAMPLE_COUNT> lefts;
    std::array<PDFReal, SAMPLE_COUNT> rights;

    for (int row = firstRow; row <= lastRow; ++row)
    {
        lefts.fill(std::numeric_limits<PDFReal>::infinity());
        rights.fill(-std::numeric_limits<PDFReal>::infinity());

        const PDFReal firstY = PDFReal(m_topRow) + row + FIRST_SAMPLE_Y;
        for (int i = 0; i < edgeCount; ++i)
        {
            // The edge is computed in the same way for both triangles, to which
            // it belongs, so the same samples are to the left of it.
            const Edge& edge = edges[i];
            const int start = getFirstIndex((edge.y - firstY) * SAMPLE_COUNT, SAMPLE_COUNT);
            const int end = getFirstIndex((edge.bottom - firstY) * SAMPLE_COUNT, SAMPLE_COUNT);
            const PDFReal firstX = edge.x + (firstY - edge.y) * edge.slope;
            const PDFReal step = edge.slope * SAMPLE_STEP;
            for (int j = start; j < end; ++j)
            {
                const PDFReal x = firstX + j * step;
                lefts[j] = qMin(lefts[j], x);
                rights[j] = qMax(rights[j], x);
            }
        }

        for (int i = 0; i < SAMPLE_COUNT; ++i)
        {
            const PDFReal sampleX = FIRST_SAMPLE_X + SAMPLE_COLUMNS[i] * SAMPLE_STEP;
            spans[i].start = getFirstIndex(lefts[i] - sampleX, m_width);
            spans[i].end = getFirstIndex(rights[i] - sampleX, m_width);
        }

        paintRow(row, spans, color | 0xFF000000);
    }
}

void PDFMeshRasterizer::paintRow(int row, const std::array<Span, SAMPLE_COUNT>& spans, QRgb color)
{
    // Pixels, whose all samples are covered
    Span covered = spans.front();
    for (const Span& span : spans)
    {
        covered.start = qMax(covered.start, span.start);
        covered.end = qMin(covered.end, span.end);
    }

    if (covered.start < covered.end)
    {
        QRgb* pixels = getPixels(row);
        std::fill(pixels + covered.start, pixels + covered.end, color);

        if (m_dividedPixelCounts[row] > 0)
        {
            int* sampleIndices = m_sampleIndices.data() + size_t(row) * m_width;
            for (int column = covered.start; column < covered.end; ++column)
            {
                if (sampleIndices[column] >= 0)
                {
                    m_freeSamples.push_back(sampleIndices[column]);
                    sampleIndices[column] = -1;
                    --m_dividedPixelCounts[row];
                }
            }
        }
    }
    else
    {
        // No such pixel
        covered.start = m_width;
        covered.end = m_width;
    }

    for (int i = 0; i < SAMPLE_COUNT; ++i)
    {
        for (int column = spans[i].start, end = qMin(spans[i].end, covered.start); column < end; ++column)
        {
            setSample(row, column, i, color);
        }
        for (int column = qMax(spans[i].start, covered.end); column < spans[i].end; ++column)
        {
            setSample(row, column, i, color);
        }
    }
}

void PDFMeshRasterizer::setSample(int row, int column, int sampleIndex, QRgb color)
{
    int& index = m_sampleIndices[size_t(row) * m_width + column];
    if (index < 0)
    {
        const QRgb pixel = getPixels(row)[column];
        if (pixel == color)
        {
            return;
        }

        if (!m_freeSamples.empty())
        {
            index = m_freeSamples.back();
            m_freeSamples.pop_back();
        }
        else
        {
            index = int(m_samples.size());
            m_samples.emplace_back();
        }
        m_samples[index].fill(pixel);
        ++m_dividedPixelCounts[row];
    }
    m_samples[index][sampleIndex] = color;
}

void PDFMeshRasterizer::finish()
{
    for (int row = 0; row < m_height; ++row)
    {
        if (m_dividedPixelCounts[row] == 0)
        {
            continue;
        }

        QRgb* pixels = getPixels(row);
        int* sampleIndices = m_sampleIndices.data() + size_t(row) * m_width;
        for (int column = 0; column < m_width; ++column)
        {
            if (sampleIndices[column] < 0)
            {
                continue;
            }

            unsigned int red = SAMPLE_COUNT / 2;
            unsigned int green = SAMPLE_COUNT / 2;
            unsigned int blue = SAMPLE_COUNT / 2;
            unsigned int alpha = SAMPLE_COUNT / 2;
            for (const QRgb sample : m_samples[sampleIndices[column]])
            {
                red += qRed(sample);
                green += qGreen(sample);
                blue += qBlue(sample);
                alpha += qAlpha(sample);
            }
            pixels[column] = qRgba(red / SAMPLE_COUNT, green / SAMPLE_COUNT, blue / SAMPLE_COUNT, alpha / SAMPLE_COUNT);
            sampleIndices[column] = -1;
        }
        m_dividedPixelCounts[row] = 0;
    }

    m_samples.clear();
    m_freeSamples.clear();
}

}   // namespace pdf
