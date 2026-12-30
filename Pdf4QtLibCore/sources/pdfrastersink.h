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

#include <QByteArray>
#include <QImage>
#include <QRect>
#include <QRectF>

#include <array>
#include <atomic>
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
    const float* shape = nullptr;           ///< nullptr, if PDFRasterDrawListSettings::isPageShapeUsed is false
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

/// Picture in RGB on the paper: rounded and limited to 0 ... 1. It is the picture of a device with the process colorants only, so the draw list
/// must not have spot inks: PDFRasterInkPicture shows them.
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

/// Amounts of the inks on the paper: the page group converted to the space of the output, its tints times alpha. So an ink painted with the
/// opacity 0.5 leaves a half of its tint. A part of the sinks for the tools of the prepress.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterInkOutput
{
public:
    using Mask = PDFRasterComponents::Mask;

    /// \param drawList Draw list, its page intent is used
    /// \param space Process colorants of the output: a blending space, mostly DeviceCMYK
    explicit PDFRasterInkOutput(const PDFRasterDrawList& drawList, PDFColorSpacePointer space);

    /// Rows of the amounts by the numbers of PDFRasterComponents; nullptr = nothing is painted
    using Planes = std::array<const float*, PDFRasterComponents::MAXIMUM>;

    /// \param tile Tile, which is not empty. The planes are in its memory until the caller releases it.
    Planes getPlanes(const PDFRasterTile& tile) const;
    qint64 getMemorySize(int tileSize) const;

    const PDFColorSpacePointer& getSpace() const { return m_space; }
    int getProcessCount() const { return m_conversion.getTargetCount(); }
    const std::vector<QByteArray>& getInks() const { return m_inks; }
    Mask getComponents() const { return PDFRasterComponents::getAll(getProcessCount(), int(m_inks.size())); }

private:
    PDFColorSpacePointer m_space;
    PDFRasterColorConversion m_conversion;
    std::vector<QByteArray> m_inks;
};

/// The amounts of the inks in 16 bits for Output Preview. A tile has planes only for the inks that are painted in it.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterInkSink : public PDFRasterSink
{
public:
    // Planes behind those of PDFRasterComponents
    static constexpr int ALPHA = PDFRasterComponents::MAXIMUM;
    static constexpr int SHAPE = ALPHA + 1;     ///< Only with PDFRasterDrawListSettings::isPageShapeUsed
    static constexpr int PLANES = SHAPE + 1;

    /// \param drawList Draw list
    /// \param space Process colorants of the output: a blending space
    explicit PDFRasterInkSink(const PDFRasterDrawList& drawList, PDFColorSpacePointer space);
    virtual ~PDFRasterInkSink() override;

    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void addTile(const PDFRasterTile& tile) override;

    const PDFRasterInkOutput& getOutput() const { return m_output; }
    const PDFCMSPointer& getCms() const { return m_cms; }
    RenderingIntent getIntent() const { return m_intent; }
    QSize getSize() const { return m_size; }
    int getTileSize() const { return m_tileSize; }
    int getTileCount() const { return int(m_tiles.size()); }
    QRect getTileRect(int tile) const;

    /// Values 0 to 65535 of a tile, the rows have the width of its rectangle
    /// \param tile Index of the tile
    /// \param plane Number of PDFRasterComponents, ALPHA or SHAPE
    /// \returns nullptr, if all are zero
    const quint16* getPlane(int tile, int plane) const;

    /// The value at a pixel, 0 out of the picture
    double getValue(int plane, QPoint pixel) const;

    /// Bytes of all planes
    qint64 getSizeInBytes() const;

private:
    using Tile = std::array<std::vector<quint16>, PLANES>;

    PDFRasterInkOutput m_output;
    PDFCMSPointer m_cms;
    RenderingIntent m_intent;
    QSize m_size;
    int m_tileSize = 0;
    int m_columns = 0;
    std::vector<Tile> m_tiles;      ///< Each is written once, by the thread that has drawn it
};

/// Picture of the inks on the paper (Output Preview with the simulated separations). It is created again when only the inks or the paper
/// are changed, without a new drawing of the page. The color of a spot ink is that of its alternate space added to the process inks. The inks
/// are transparent, the paper is visible through all of them - also where a white object was painted.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterInkPicture
{
public:
    /// How a spot ink looks like
    struct Ink
    {
        QByteArray name;
        PDFColorSpacePointer colorSpace;    ///< Separation or DeviceN space with the ink
        int component = 0;                  ///< Of the ink in the space
    };

    struct Settings
    {
        std::vector<Ink> inks;              ///< In any order. An ink of the output, which is not here, is not visible.
        PDFRasterComponents::Mask activeComponents = ~PDFRasterComponents::Mask(0);    ///< Visible inks by the numbers of PDFRasterComponents
        PDFRGB paper = { 1.0f, 1.0f, 1.0f };
    };

    /// \param sink Finished sink, it has to be valid as long as the picture is drawn
    /// \param settings Inks and paper
    explicit PDFRasterInkPicture(const PDFRasterInkSink& sink, const Settings& settings);

    /// Draws a tile, more threads can draw different ones at once
    /// \param tile Index of the tile
    /// \param memory Memory of the thread, it is allocated here
    void drawTile(int tile, PDFGraphicsKernelMemory& memory);

    /// Draws all tiles
    void draw();

    /// QImage::Format_ARGB32
    const QImage& getImage() const { return m_image; }

private:
    struct InkConversion
    {
        int plane = 0;
        int component = 0;
        PDFRasterObjectColorConversion conversion;
    };

    /// Unpacks a plane to floats
    /// \param stride Distance of the pixels in the target, the values between them are not changed
    /// \param row Working row
    /// \param values Working row
    void readPlane(float* target, int tile, int plane, int stride, unsigned short* row, float* values) const;

    const PDFRasterInkSink& m_sink;
    PDFRasterComponents::Mask m_activeComponents;
    PDFRGB m_paper;
    PDFRasterColorConversion m_conversion;
    std::vector<InkConversion> m_inks;
    QImage m_image;
    uchar* m_bits = nullptr;
    qsizetype m_bytesPerLine = 0;
};

/// Sums of the inks for Ink Coverage, no pixels are kept. The amounts are rounded to 16 bits and added as whole numbers, so the result does not
/// depend on the size and the order of the tiles and on the threads.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterCoverageSink : public PDFRasterSink
{
public:
    struct Settings
    {
        /// Pixels of the box of the page (the trim box), \sa getPixels. The limits and the peak are measured only in it.
        QRect box;
        PDFRasterComponents::Mask activeComponents = ~PDFRasterComponents::Mask(0);    ///< Inks of the total coverage and of the rich black
        double coverageLimit = 3.0;         ///< Total area coverage, 1 = 100 % of one ink
        double richBlackLimit = 0.95;       ///< Rich black: at least this black together with another process ink
        int peakSize = 1;                   ///< Side of the square in pixels, whose mean coverage is searched for the peak; an odd one over 1 is made even
    };

    struct Result
    {
        /// Sum of the amounts, 1 = one pixel of the full ink, by the numbers of PDFRasterComponents
        std::array<double, PDFRasterComponents::MAXIMUM> pageSums = { };
        std::array<double, PDFRasterComponents::MAXIMUM> boxSums = { };
        qint64 boxPixels = 0;               ///< Pixels of the box in the picture
        qint64 pixelsOverLimit = 0;         ///< Of the box
        qint64 richBlackPixels = 0;         ///< Of the box
        double peak = 0.0;                  ///< Highest mean total coverage of a square of the box
    };

    /// Smallest amount of cyan, magenta and yellow that makes a black rich. A smaller one is an error of the conversion.
    static constexpr double PRESENT_INK = 1.0e-4;

    explicit PDFRasterCoverageSink(const PDFRasterDrawList& drawList, PDFColorSpacePointer space, const Settings& settings);
    virtual ~PDFRasterCoverageSink() override;

    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void addTile(const PDFRasterTile& tile) override;

    const PDFRasterInkOutput& getOutput() const { return m_output; }

    /// The result, when all tiles are drawn
    Result getResult() const;

    /// The pixels with their centers in the box
    static QRect getPixels(const QRectF& deviceBox);

private:
    using Sum = std::atomic<quint64>;
    using Mask = PDFRasterComponents::Mask;

    /// Working rows of a tile
    static constexpr int ROWS = 10;

    /// Adds the total coverages of a row to the cells and finds the highest one of a pixel
    void addCells(const float* totals, int y, int left, int right);

    PDFRasterInkOutput m_output;
    QRect m_page;
    QRect m_box;                            ///< Inside of the page
    Mask m_activeComponents;
    float m_coverageLimit = 0.0f;           ///< Highest allowed sum of the values
    float m_blackLimit = 0.0f;              ///< Smallest black of a rich black minus 1
    int m_cellSize = 0;                     ///< The squares begin at each cell and have two of them in both directions
    int m_cellColumns = 0;
    std::array<Sum, PDFRasterComponents::MAXIMUM> m_pageSums = { };
    std::array<Sum, PDFRasterComponents::MAXIMUM> m_boxSums = { };
    Sum m_pixelsOverLimit = 0;
    Sum m_richBlackPixels = 0;
    Sum m_maximum = 0;                      ///< Of one pixel
    std::vector<Sum> m_cells;               ///< Empty = the peak is that of one pixel
};

}   // namespace pdf

#endif // PDFRASTERSINK_H
