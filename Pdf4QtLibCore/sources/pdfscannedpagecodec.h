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

#ifndef PDFSCANNEDPAGECODEC_H
#define PDFSCANNEDPAGECODEC_H

#include "pdfscannedpage.h"

#include <QImage>
#include <QPointF>
#include <QRect>

#include <array>
#include <memory>
#include <vector>

class QFile;

namespace pdf
{

/// THE ROWS OF A SCANNED PAGE, an internal header of Pdf4QtLibCore (nothing is exported): only pdfscannedpage.cpp uses
/// it. Every class works row by row from the top of the page, so the memory does not grow with the page.
///
/// A row is in one of three forms, named by PDFScannedPage::Color:
///  - Color: 3 bytes a pixel (red, green, blue);
///  - Grayscale: 1 byte a pixel;
///  - BlackAndWhite: 1 bit a pixel, the most significant bit first, the bit 1 is black, the unused bits of
///    the last byte say nothing.
class PDFScannedPageRow
{
public:
    PDFScannedPageRow() = delete;

    using Color = PDFScannedPage::Color;

    /// Bytes of a row
    static qsizetype getSize(Color color, int width);

    /// Samples of a pixel (1 or 3)
    static int getChannels(Color color) { return color == Color::Color ? 3 : 1; }

    /// The form with less colors: what the user asked for, or what the scanner has sent (gray never becomes color)
    static Color getLesser(Color first, Color second);

    /// Converts a row to a form with the same or less colors. The gray value is qGray, the threshold compares the
    /// lightness of HSL (both as PDFImageConversion).
    /// \param threshold Lightness, from which a pixel is white (only to BlackAndWhite)
    static void convert(Color sourceColor, const uchar* source, Color targetColor, uchar* target, int width, int threshold);

    /// The row with 1 byte a sample: black and white becomes 0 and 255, the others are copied
    static void expand(Color color, const uchar* source, uchar* target, int width);

    /// Lightness of HSL as QColor::lightness and PDFImageConversion
    static int getLightness(int red, int green, int blue);
};

/// Reads the rows of the raw page of a scanner. Nothing of the page is trusted: open checks every number in 64 bits
/// before anything is allocated, and that the data have all rows.
class PDFScannedPageRowReader
{
public:
    /// Checks the page. \returns false and the translated reason, when it cannot be read
    bool open(PDFScannedRawPage* rawPage, QString* errorMessage);

    /// After a failed open: only the limits of a page are the reason, every row the header speaks about is there
    bool isTooLarge() const { return m_isTooLarge; }

    /// False = the header has no height, the page has as many rows as came
    bool isHeightKnown() const { return m_isHeightKnown; }

    QSize getSize() const { return m_size; }

    /// What the scanner has sent (a palette of two colors other than black and white is Grayscale or Color)
    PDFScannedPage::Color getColor() const { return m_color; }

    /// Resolution of the header of a BMP in dpi, 0 = not given
    QPointF getHeaderResolution() const { return m_headerResolution; }

    /// Reads the row (from the top) in the form of getColor. \returns false, when the data cannot be read
    bool readRow(int row, uchar* samples);

private:
    /// How the samples of the data are read
    enum class Layout
    {
        Bits,           ///< 1 bit, the bit 1 is black or white
        Palette,        ///< 1, 4 or 8 bits, an index to the palette
        Gray8,
        Gray16,
        Rgb8,
        Rgb16,
        Bgr24,
        Bgrx32          ///< 32 bits with the masks of the colors
    };

    bool openBmp(QString* errorMessage);
    bool openRows(QString* errorMessage);

    /// Checks the size of the page and of its data, the common end of both formats
    bool setSize(qint64 width, qint64 height, qint64 offset, qint64 stride, qint64 rowSize, QString* errorMessage);
    void setPalette(const QByteArray& palette, int entrySize, int bitCount);

    static double getDotsPerInch(qint32 dotsPerMeter);

    static constexpr double INCHES_PER_METER = 39.37007874015748;

    PDFScannedRawPage* m_rawPage = nullptr;
    QSize m_size;
    PDFScannedPage::Color m_color = PDFScannedPage::Color::Color;
    QPointF m_headerResolution;
    Layout m_layout = Layout::Rgb8;
    int m_bitCount = 0;                         ///< Bits of an index of Palette
    qint64 m_offset = 0;                        ///< Position of the first row of the data
    qint64 m_stride = 0;                        ///< Bytes from a row to the next one
    bool m_isBottomUp = false;                  ///< The first row of the data is the last one of the page
    bool m_isOneBlack = true;
    bool m_isTooLarge = false;
    bool m_isHeightKnown = true;
    std::array<QRgb, 256> m_palette = { };
    std::array<int, 3> m_colorShifts = { };     ///< Bgrx32: positions of red, green, blue
    std::vector<uchar> m_buffer;                ///< Bytes of a row as they are in the data
};

/// The threshold of black and white of a page, which came with more colors: the automatic one of PDFImageConversion.
/// It gets an even sample of the pixels of a large page (every n-th pixel of every n-th row), so the memory is bounded;
/// a page up to SAMPLE_PIXEL_COUNT gives the same threshold as the conversion of the whole picture.
class PDFScannedPageThreshold
{
public:
    static constexpr qint64 SAMPLE_PIXEL_COUNT = qint64(4) * 1024 * 1024;

    /// \returns the threshold, -1 for a canceled run or unreadable data
    static int calculate(PDFScannedPageRowReader* reader, const PDFOperationControl* control);
};

/// Makes a picture smaller row by row: a pixel of the result is the mean of the area of the page it covers, computed
/// in whole numbers (a picture of the same size stays as it is, bit by bit).
class PDFScannedPageScaler
{
public:
    /// \param sourceSize Size of the page
    /// \param targetSize Size of the result, neither side larger than the source (setTargetSize of the caller)
    /// \param channels 1 (Format_Grayscale8) or 3 (Format_RGB32)
    PDFScannedPageScaler(QSize sourceSize, QSize targetSize, int channels);

    /// The next row, 1 byte a sample
    void addRow(const uchar* samples);

    /// The result, whole after the last row
    const QImage& getImage() const { return m_image; }

    /// The largest size with the sides of the page in \p maximumSize, never larger than the page
    static QSize getTargetSize(QSize sourceSize, QSize maximumSize);

private:
    /// Where a sample of the source goes: to the pixel \p target with \p weight, to the next one with \p nextWeight
    struct Share
    {
        int target = 0;
        quint32 weight = 0;
        quint32 nextWeight = 0;
    };

    static Share getShare(qint64 index, qint64 sourceLength, qint64 targetLength);
    void addToRow(std::vector<quint64>& row, quint32 weight) const;
    void finishRow();

    QSize m_sourceSize;
    QSize m_targetSize;
    int m_channels = 1;
    int m_sourceRow = 0;
    int m_targetRow = 0;
    std::vector<Share> m_columns;
    std::vector<quint32> m_line;        ///< The present row of the source with the width of the result
    std::vector<quint64> m_row;         ///< The row of the result in work
    std::vector<quint64> m_nextRow;
    QImage m_image;
};

/// Finds out whether a page is blank; the rule is in the comment of PDFScannedPageCoder::encode.
class PDFScannedPageBlankDetector
{
public:
    PDFScannedPageBlankDetector(QSize size, double resolutionX, double resolutionY);

    /// The next row as the scanner has sent it
    void addRow(const uchar* samples, PDFScannedPage::Color color);

    /// After the last row
    bool isBlank() const;

private:
    /// A connected dark spot
    struct Spot
    {
        std::vector<int> cells;
        QRect rect;
        double depth = 0.0;         ///< Largest distance of its cells from the closest edge of the page (mm)
    };

    /// An edge of the page: the cells are walked along it and from it into the page
    struct Edge
    {
        int length = 0;             ///< Cells along the edge
        int origin = 0;             ///< Index of the first cell
        int alongStep = 0;
        int depthStep = 0;
        double cellLength = 0.0;    ///< Size of a cell along the edge (mm)
        double cellDepth = 0.0;     ///< Size of a cell from the edge into the page (mm)
    };

    static QSize getGridSize(QSize size, double resolutionX, double resolutionY);

    /// Lightness, which not more than the percentage of the cells of the rectangle exceeds
    static int getPercentile(const QImage& cells, const QRect& rect, int percentage);

    /// The dark cells (1), the others are 0
    std::vector<uchar> getDarkCells() const;

    /// Measures the spot of the cell and clears it
    Spot takeSpot(std::vector<uchar>& cells, int index) const;

    std::array<Edge, 4> getEdges() const;

    /// Clears the shadows, which begin at the edge
    void clearShadows(const std::vector<uchar>& darkCells, std::vector<uchar>& cells, const Edge& edge, double borderDepth) const;

    /// The dark cells from the edge (their numbers in \p depths, from \p begin to \p end along the edge) look as a
    /// shadow, not as letters cut by the edge
    static bool isShadow(const std::vector<int>& depths, int begin, int end, const Edge& edge);

    /// The spot is a thin straight line along an edge: the edge of the paper inside of the scan
    bool isPaperEdge(const Spot& spot, double borderDepth) const;

    static constexpr double CELL_RESOLUTION = 100.0;    ///< Cells of the grid in an inch (0.25 mm)
    static constexpr int MAXIMUM_GRID_SIDE = 4096;
    static constexpr double TILE_SIDE = 8.0;            ///< Tile with its own lightness of the paper (mm)
    static constexpr int MINIMUM_PAPER = 150;           ///< Darker paper is not a blank paper
    static constexpr int MAXIMUM_PAPER_FALL = 24;      ///< A tile is at most so much darker than the page
    static constexpr int INK_CONTRAST = 32;             ///< Ink is so much darker than its paper
    static constexpr double EDGE_GAP = 0.5;             ///< A shadow begins this close to the edge; what is not deeper cannot be read, whatever it is (mm)
    static constexpr double BORDER_DEPTH = 5.0;         ///< The border of a scan is not wider (mm)
    static constexpr double BORDER_LENGTH = 20.0;       ///< A shadow along an edge and the edge of the paper inside of the scan are at least so long (mm)
    static constexpr double PAPER_EDGE_WIDTH = 1.1;     ///< The shadow of the edge of the paper inside of the scan is not wider (mm)
    static constexpr int NOISE_NEIGHBORS = 2;           ///< Cells on each side, whose noise is taken out of the border of a shadow
    static constexpr double SHADOW_JUMP = 0.6;          ///< The border of a shadow is smooth: it does not jump by more (mm)
    static constexpr int SPECK_CELLS = 5;               ///< Smaller spots are dust (a grain on the corner of four cells darkens all of them)
    static constexpr int MAXIMUM_SPECKS = 25;           ///< More of them are not dust

    PDFScannedPageScaler m_scaler;
    std::vector<uchar> m_row;
    double m_cellWidth = 0.0;           ///< Size of a cell in mm
    double m_cellHeight = 0.0;
};

/// The file of a page while it is written: remembers the first failure (the disk is full) and the checksums
class PDFScannedPageFileWriter
{
public:
    /// \param filePath Path of an existing empty file
    bool open(const QString& filePath);

    void write(const void* data, qint64 size);

    /// Ends the section, which began at the start or at the end of the section before
    PDFScannedPage::Section finishSection();

    /// \returns false, when anything was not written
    bool close();

    bool hasFailed() const { return m_hasFailed; }
    QString getErrorMessage() const;

    PDFScannedPageFileWriter();
    ~PDFScannedPageFileWriter();

private:
    std::unique_ptr<QFile> m_file;
    PDFScannedPage::Section m_section;
    bool m_hasFailed = false;
};

/// Codes rows into the file of the page. Throws PDFException for an error of the coder.
class PDFScannedPageRowWriter
{
public:
    virtual ~PDFScannedPageRowWriter() = default;
    virtual void writeRow(const uchar* samples) = 0;
    virtual void finish() = 0;

    /// JPEG (ITU-T T.81, baseline) of a color or gray page
    static std::unique_ptr<PDFScannedPageRowWriter> createJpeg(PDFScannedPageFileWriter* file, QSize size, PDFScannedPage::Color color, int quality, bool isColorSubsampled, QPointF resolution);

    /// Flate with the predictors of PNG (ISO 32000-2, 7.4.4.4: /Predictor 15) of any page
    /// \param level Level of zlib
    static std::unique_ptr<PDFScannedPageRowWriter> createFlate(PDFScannedPageFileWriter* file, QSize size, PDFScannedPage::Color color, int level);
};

/// Decodes the rows of the file of a page. Throws PDFException for damaged data.
class PDFScannedPageRowDecoder
{
public:
    virtual ~PDFScannedPageRowDecoder() = default;

    /// Size of the decoded picture; that of a JPEG may be a half, a quarter or an eighth of the page
    virtual QSize getSize() const = 0;
    virtual void readRow(uchar* samples) = 0;

    /// \param data The bytes of the JPEG, they must outlive the decoder
    /// \param size Expected size
    /// \param minimumSize The decoded picture may be smaller than the page, but not than this
    static std::unique_ptr<PDFScannedPageRowDecoder> createJpeg(const QByteArray* data, QSize size, PDFScannedPage::Color color, QSize minimumSize);

    /// \param file The open file at the start of the data
    static std::unique_ptr<PDFScannedPageRowDecoder> createFlate(QFile* file, qint64 dataSize, QSize size, PDFScannedPage::Color color);
};

}   // namespace pdf

#endif // PDFSCANNEDPAGECODEC_H
