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

#ifndef PDFSCANNEDPAGE_H
#define PDFSCANNEDPAGE_H

#include "pdfglobal.h"
#include "pdfimagepagefactory.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QImage>
#include <QSize>
#include <QSizeF>
#include <QString>

#include <memory>
#include <optional>
#include <vector>

class QFile;

namespace pdf
{

class PDFDocumentToolTemporaryFile;
class PDFOperationControl;

/// The bytes of one page as they come from a scanner: in the memory up to a limit, then in a temporary file (plan
/// 6.3 point 1). A driver writes with seeks (the header of a BMP is written again at the end), so it is a random
/// access store. Not a QObject and not a QIODevice: it goes from the thread of a driver to the thread that codes the
/// page. Used by one thread at a time; the hand-over is the caller's (a lock, a call in the same thread).
///
/// The amount of the data is not trusted: a write beyond MAXIMUM_SIZE is refused and hasFailed stays true.
class PDF4QTLIBCORESHARED_EXPORT PDFScannedRawData
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFScannedRawData)

public:
    /// Bytes kept in the memory (A4, 300 dpi, color has 25 MB)
    static constexpr qint64 DEFAULT_MEMORY_LIMIT = qint64(64) * 1024 * 1024;

    /// Most bytes of a page (160 million pixels of 3 x 16 bits with their header)
    static constexpr qint64 MAXIMUM_SIZE = qint64(1024) * 1024 * 1024;

    /// \param temporaryFolder Folder of the temporary file (PDFDocumentToolContext::temporaryFolder); empty = of the system
    /// \param memoryLimit Bytes kept in the memory (tests set a small one)
    explicit PDFScannedRawData(QString temporaryFolder, qint64 memoryLimit = DEFAULT_MEMORY_LIMIT);
    ~PDFScannedRawData();

    PDFScannedRawData(const PDFScannedRawData&) = delete;
    PDFScannedRawData& operator=(const PDFScannedRawData&) = delete;

    /// Writes at the position and moves it; a gap after the end is filled by zeros. \returns false, when nothing or
    /// not all was written (the size, the disk): the page cannot be used.
    bool write(const void* data, qint64 size);

    /// Reads at most \p size bytes at the position and moves it. \returns the number of the bytes, -1 = an error
    qint64 read(void* data, qint64 size);

    /// Sets the position (0 to MAXIMUM_SIZE, also behind the end)
    bool seek(qint64 position);
    qint64 getPosition() const { return m_position; }
    qint64 getSize() const { return m_size; }

    /// Cuts the data or fills them by zeros to the size (IStream::SetSize)
    bool setSize(qint64 size);

    /// All bytes in the memory (small pages, tests); empty with an error
    QByteArray readAll();

    /// The data are in a temporary file
    bool isInFile() const { return m_file != nullptr; }

    /// A write failed
    bool hasFailed() const { return m_hasFailed; }

    /// Translated reason of the failure
    const QString& getErrorMessage() const { return m_errorMessage; }

private:
    bool fail(const QString& message);
    bool moveToFile();

    QString m_temporaryFolder;
    qint64 m_memoryLimit = DEFAULT_MEMORY_LIMIT;
    qint64 m_position = 0;
    qint64 m_size = 0;
    QByteArray m_memory;
    std::shared_ptr<PDFDocumentToolTemporaryFile> m_temporaryFile;  ///< Deletes the file with the data
    std::unique_ptr<QFile> m_file;
    bool m_hasFailed = false;
    QString m_errorMessage;
};

/// One page as a scanner has delivered it, before it is coded: the bytes and how to read them. The backend of a
/// scanner fills it, PDFScannedPageCoder checks every value (nothing here is trusted, plan 6.4).
class PDF4QTLIBCORESHARED_EXPORT PDFScannedRawPage
{
public:
    enum class Format
    {
        Bmp,    ///< A BMP file: its header says everything (the size may differ from the size asked of the scanner)
        Rows    ///< Rows from the top, described by the members below
    };

    explicit PDFScannedRawPage(QString temporaryFolder, qint64 memoryLimit = PDFScannedRawData::DEFAULT_MEMORY_LIMIT);

    Format format = Format::Bmp;

    QSize size;                 ///< Pixels of Rows; a height of 0 or less = as many rows as there are in the data
    qint64 bytesPerLine = 0;    ///< Bytes of a row of Rows with its padding
    int bitsPerSample = 8;      ///< Rows: 1, 8 or 16 (16 bits in the order of the bytes of this computer)
    int channels = 3;           ///< Rows: 1 or 3 (red, green, blue)
    bool isOneBlack = true;     ///< Rows of 1 bit: the bit 1 is black (SANE)
    double resolutionX = 0.0;   ///< Resolution in dpi the scanner was set to (read back from the driver); the header of a BMP wins, when it gives a valid one (PDFScannedPage::MINIMUM_RESOLUTION to MAXIMUM_RESOLUTION) near this one (PDFScannedPageCoder::encode), each axis alone; without any 300 dpi
    double resolutionY = 0.0;

    PDFScannedRawData data;
};

/// A page of a scan, coded and stored in its temporary file (plan 6.3 point 3). A value: copies share the immutable
/// data, the last copy deletes the file - so a removed page can come back by Undo as long as a step holds it. Only
/// the thumbnail is in the memory. The functions are const and reentrant; a copy may be used by any thread.
///
/// The turn of the user is not here (PDFDocumentToolScan::Page): the coded page never changes.
class PDF4QTLIBCORESHARED_EXPORT PDFScannedPage
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFScannedPage)

public:
    /// What the page is
    enum class Color
    {
        Color,
        Grayscale,
        BlackAndWhite
    };

    /// How the bytes of the file are coded (written by PDFScannedPageCoder, read by createFrame and createImage only)
    enum class Coding
    {
        Jpeg,       ///< Color or gray, the bytes of a JPEG (DCTDecode)
        Lossless,   ///< Color or gray without a loss (FlateDecode with the predictors of PNG)
        Bitonal     ///< Black and white without a loss (JBIG2Decode, one generic region)
    };

    /// Range of the resolution of a scanned page in dpi. It is wider than the one of a foreign picture
    /// (PDFImagePageFactory): a scanner says what it has done, so 50 or 4800 dpi are true.
    static constexpr double MINIMUM_RESOLUTION = 10.0;
    static constexpr double MAXIMUM_RESOLUTION = 9600.0;

    /// Bytes of the file of the page with their CRC-32: the file lies in a temporary folder, where a cleaner or
    /// another program may delete, cut or rewrite it
    struct Section
    {
        qint64 offset = 0;
        qint64 size = 0;
        quint32 checksum = 0;
    };

    /// The data of a page (PDFScannedPageCoder fills them)
    struct Data
    {
        std::shared_ptr<PDFDocumentToolTemporaryFile> file;
        Section coded;                  ///< The bytes for the PDF (the estimated size is the sum of their sizes)
        Section shown;                  ///< The bytes createImage decodes: the same ones; for Bitonal the rows by Flate, because JBIG2 is decoded only as a whole and slowly
        QSize pixelSize;
        double resolutionX = 0.0;       ///< dpi, MINIMUM_RESOLUTION to MAXIMUM_RESOLUTION
        double resolutionY = 0.0;
        Color color = Color::Color;
        Coding coding = Coding::Jpeg;
        QImage thumbnail;               ///< At most PDFScannedPageCoder::THUMBNAIL_SIDE pixels
        bool isBlank = false;           ///< Nothing is on the page (QS.6: only said, never removed by itself)
    };

    PDFScannedPage() = default;
    explicit PDFScannedPage(Data data);

    bool isValid() const { return m_data != nullptr; }

    QSize getPixelSize() const;
    double getResolutionX() const;
    double getResolutionY() const;
    Color getColor() const;
    Coding getCoding() const;
    qint64 getCodedSize() const;
    QImage getThumbnail() const;
    bool isBlank() const;

    /// Size of the page of the PDF in points by its pixels and its resolution (both may differ in x and y), within the
    /// limits of a page (PDFImagePageFactory::getBoundedSize). The turn of the user is not applied.
    QSizeF getPageSize() const;

    /// The two pages are the same scan
    bool isSame(const PDFScannedPage& other) const { return m_data == other.m_data; }

    /// The page for PDFImagePageFactory::createPage (with getPageSize as the size of the page: the frame has only the
    /// resolutions of a foreign picture): the coded bytes, nothing is compressed a second time. Reads the file.
    /// \returns std::nullopt and the translated reason, when the file is missing or damaged
    std::optional<PDFImagePageFactory::Frame> createFrame(QString* errorMessage) const;

    /// The picture of the page scaled into \p maximumSize (empty = full size) for the canvas, never larger than the
    /// page and than PDFImagePageFactory::MAXIMUM_PIXEL_COUNT (a page of 1200 dpi is made smaller). Format_RGB32 for a
    /// color page, else Format_Grayscale8. Reads and decodes the file row by row: only the picture of the result and
    /// the bytes of a JPEG are in the memory. It runs in a worker. A null image and the translated reason on a failure.
    QImage createImage(QSize maximumSize, QString* errorMessage) const;

private:
    /// Opens the file at the start of the section, when its bytes are those the coder has written
    static bool openSection(QFile* file, const Section& section);
    static QString getUnreadableText();

    std::shared_ptr<const Data> m_data;
};

/// Codes a page of a scanner (plan 6.3 point 2): color and gray as JPEG or without a loss, black and white without a
/// loss; makes its thumbnail and finds out whether it is blank. Reentrant, runs in the thread of the scan.
///
/// THE PAGE IS READ AND CODED ROW BY ROW: in the memory are a few rows, the thumbnail and the grid of the blank page
/// (0.25 mm a cell); a black and white page is there whole (1 bit a pixel, at most 20 MB: JBIG2 needs all of it).
///
/// COLORS: the page never has more colors than the user asked for and than the scanner has sent (getColor of the page
/// says what it is): a gray page asked as color stays gray, a color or gray one asked as black and white is made so by
/// the automatic threshold of PDFImageConversion. 16 bits become 8.
///
/// A BLANK PAGE. A false "blank" is worse than a missed one, so in a doubt a page is not blank. The page is divided
/// into cells of 0.25 mm; a cell is the mean of the darkest channel of its pixels, which hides the noise of the
/// scanner. The paper is the 90th percentile of the cells (darker than 150 of 255 = not a blank paper), a tile of 8 mm
/// has its own paper (75th percentile, at most 24 darker than the page): the uneven light. Ink is a cell darker than
/// its paper by more than 32: the text of the other side seen through the paper stays under it. Connected cells of ink
/// are a spot, and any spot makes the page not blank but these:
///  - a shadow at an edge of the page, not deeper than 5 mm (less on a small page): the dark goes from the edge without a
///    hole, and it is a stripe or a wedge at least 20 mm long, whose border does not jump, or a dark corner, or it is
///    not deeper than half a millimeter;
///  - the edge of the paper inside of the scan: a straight line at most 1 mm wide and at least 20 mm long, within these
///    5 mm;
///  - dust: a spot of at most 4 cells (half a millimeter), when there are at most 25 of them.
/// So letters cut by the edge, an underlined header, the holes of a binder and a stripe of a dirty glass are found, and a
/// pale shadow with a frayed border sometimes too.
class PDF4QTLIBCORESHARED_EXPORT PDFScannedPageCoder
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFScannedPageCoder)

public:
    PDFScannedPageCoder() = delete;

    /// Quality of the color and gray pages (QS.2)
    enum class Quality
    {
        Standard,   ///< JPEG, quality 85, the colors in a half of the resolution (4:2:0)
        High,       ///< JPEG, quality 95, the colors in the full resolution (4:4:4)
        Lossless
    };

    /// How the page is coded
    struct Settings
    {
        PDFScannedPage::Color color = PDFScannedPage::Color::Color;     ///< What the user asked for: a scanner without a black and white mode gives gray, the coder makes it black and white
        Quality quality = Quality::Standard;
        QString temporaryFolder;                            ///< Folder of the file of the page, empty = of the system
        const PDFOperationControl* control = nullptr;       ///< Canceled: the coding ends, no page and no reason
    };

    /// Most pixels of a page (QS.10: A4 at 1200 dpi has 139 million)
    static constexpr qint64 MAXIMUM_PIXEL_COUNT = qint64(160) * 1000 * 1000;

    /// Longest side of a page in pixels (JPEG_MAX_DIMENSION of libjpeg)
    static constexpr int MAXIMUM_SIDE = 65500;

    /// Longest side of the thumbnail in pixels
    static constexpr int THUMBNAIL_SIDE = 320;

    /// A page of the size in millimeters (the area asked of the scanner; the scanner may send a row or two more or less)
    /// at the resolution can be coded: MAXIMUM_PIXEL_COUNT, MAXIMUM_SIDE. The mode does not matter: the raw data of the
    /// largest page fit into PDFScannedRawData::MAXIMUM_SIZE in every form (3 x 16 bits a pixel). Asked before a scan,
    /// because a page over the limit is found only after some minutes of scanning (PageCheck::TooLarge).
    static bool isStorable(const QSizeF& size, int resolution);

    /// The largest of the resolutions (in any order), at which a page of the size can be coded, 0 = none
    static int getLargestStorableResolution(const QSizeF& size, const std::vector<int>& resolutions);

    /// What encode would say to the raw page by its header and the amount of its data, without reading its rows
    enum class PageCheck
    {
        Readable,       ///< Every row the header speaks about is there
        UnknownHeight,  ///< Readable, but the header has no height: nobody knows whether rows are missing at the end
        Unreadable,     ///< It is no page, or a part of its rows is missing
        TooLarge        ///< Every row is there, but the page is over the limits of a page
    };
    static PageCheck checkPage(PDFScannedRawPage& rawPage);

    static constexpr int JPEG_QUALITY_STANDARD = 85;
    static constexpr int JPEG_QUALITY_HIGH = 95;

    /// Codes the page. The raw data are read from their start and stay unchanged. The resolution of a header which
    /// differs from the one the scanner was set to by more than a tenth is a constant of the driver (96 dpi of a screen):
    /// the set one is taken, the page would have a wrong size.
    /// \param rawPage The page of the scanner; its values are checked before anything is allocated
    /// \param settings How it is coded
    /// \param errorMessage Translated reason of a failure (empty for a canceled coding)
    /// \returns the page, an invalid one on a failure
    static PDFScannedPage encode(PDFScannedRawPage& rawPage, const Settings& settings, QString* errorMessage);

    /// The names of the qualities ("standard", "high", "lossless"): the values of the parameter quality
    static QString getQualityId(Quality quality);
    static Quality getQuality(const QString& qualityId);
};

}   // namespace pdf

#endif // PDFSCANNEDPAGE_H
