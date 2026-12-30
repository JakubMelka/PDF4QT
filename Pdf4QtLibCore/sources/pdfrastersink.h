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

#ifndef PDFRASTERSINK_H
#define PDFRASTERSINK_H

#include "pdfglobal.h"
#include "pdfrasterdrawlist.h"

#include <QImage>
#include <QRect>

#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

/// Finished tile: the result of the page group without the paper
struct PDFRasterTile
{
    QRect rect;                             ///< Pixels of the picture; the planes begin at its corner
    int rowLength = 0;                      ///< Pixels of a row in the planes, all of them are initialized
    int componentCount = 0;                 ///< Components of the blending space of the page
    int inkCount = 0;                       ///< Spot inks, PDFRasterDrawList::getInks
    const float* const* colors = nullptr;   ///< Planes of the tints times alpha by the numbers of PDFRasterComponents; nullptr = nothing is painted
    const float* alpha = nullptr;
    bool isEmpty = false;                   ///< Nothing is painted, all planes are zero
    PDFGraphicsKernelMemory* memory = nullptr;  ///< At least PDFRasterSink::getMemorySize free bytes
};

/// Takes the finished tiles, so nobody has to hold the planes of the whole picture
class PDF4QTLIBCORESHARED_EXPORT PDFRasterSink
{
public:
    PDFRasterSink() = default;
    virtual ~PDFRasterSink();
    PDFRasterSink(const PDFRasterSink&) = delete;
    PDFRasterSink& operator=(const PDFRasterSink&) = delete;

    /// Working memory of \p addTile in bytes
    virtual qint64 getMemorySize(int tileSize) const = 0;

    /// Takes a tile. It can be called from more threads at once, each with another tile.
    virtual void addTile(const PDFRasterTile& tile) = 0;
};

/// Picture in RGB on the paper: rounded and limited to 0 ... 1
class PDF4QTLIBCORESHARED_EXPORT PDFRasterImageSink : public PDFRasterSink
{
public:
    enum class Depth
    {
        Bits8,      ///< QImage::Format_ARGB32
        Bits16      ///< QImage::Format_RGBA64
    };

    /// \param drawList Draw list
    /// \param depth Bits of a component
    /// \param paper Color of the paper (additive), or nothing: then the picture is transparent where nothing is painted (its color is white)
    explicit PDFRasterImageSink(const PDFRasterDrawList& drawList, Depth depth, std::optional<PDFRGB> paper);
    virtual ~PDFRasterImageSink() override;

    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void addTile(const PDFRasterTile& tile) override;

    /// The picture. The tiles that were not drawn have the color of the paper.
    const QImage& getImage() const { return m_image; }

private:
    /// Pixels of the rows of the additive components, 4 or 8 bytes each
    void packPixels(unsigned short* pixels, const float* red, const float* green, const float* blue, const float* alpha, int count) const;
    size_t getPixelSize() const { return m_depth == Depth::Bits8 ? sizeof(QRgb) : sizeof(QRgba64); }

    Depth m_depth;
    std::optional<PDFRGB> m_paper;
    PDFRasterColorConversion m_conversion;
    QImage m_image;
    uchar* m_bits = nullptr;        ///< Written from more threads, so the picture must not be asked for them
    qsizetype m_bytesPerLine = 0;
};

/// The result of the page group in floats: the components as PDF writes them (additive, or tints; not multiplied by the
/// alpha), the tints of the spot inks and the alpha. The color of a pixel with the alpha 0 is 0 in all tints.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterFloatSink : public PDFRasterSink
{
public:
    explicit PDFRasterFloatSink(const PDFRasterDrawList& drawList);
    virtual ~PDFRasterFloatSink() override;

    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void addTile(const PDFRasterTile& tile) override;

    /// The components, the inks and the alpha
    int getChannelCount() const { return m_componentCount + m_inkCount + 1; }

    /// Rows from the top, pixels, channels
    const std::vector<float>& getValues() const { return m_values; }

private:
    bool isAdditive() const { return m_componentCount != PDFRasterComponents::MAXIMUM_PROCESS; }

    QSize m_size;
    int m_componentCount = 0;
    int m_inkCount = 0;
    std::vector<float> m_values;
};

}   // namespace pdf

#endif // PDFRASTERSINK_H
