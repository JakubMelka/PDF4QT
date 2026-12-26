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

#include "pdfscannedpage.h"
#include "pdfdocumenttool.h"
#include "pdfexception.h"
#include "pdfjbig2encoder.h"
#include "pdfoperationcontrol.h"
#include "pdfscannedpagecodec.h"

#include <QFile>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <zlib.h>

namespace pdf
{

/// Functions of this file
class PDFScannedPageHelper
{
public:
    PDFScannedPageHelper() = delete;

    /// The resolution of the page (see PDFScannedPageCoder::encode)
    static double getResolution(double headerResolution, double setResolution);

    /// A resolution, which a scanner can have
    static bool isResolution(double resolution);

    /// The stream of the image XObject of a page without a loss (ISO 32000-2, 8.9.5): its coded bytes unchanged. The
    /// color space comes from PDFImagePageFactory.
    static PDFObject createImageStream(const PDFScannedPage::Data& page, QByteArray coded);

    /// Codes the rows of the page into the file and fills the sections, the thumbnail and the blank page
    /// \returns false for a canceled run (no text) and for a failure (its text)
    static bool encodeRows(PDFScannedPageRowReader* reader, PDFScannedPageFileWriter* file, const PDFScannedPageCoder::Settings& settings, PDFScannedPage::Data* page, QString* errorMessage);

private:
    /// Rows between two looks at the cancellation
    static constexpr int CANCELLATION_ROWS = 16;

    /// Level of zlib for the pages without a loss: the noise of a scan gains only 1 % at the level 6, which takes twice
    /// the time (a color page of 600 dpi 5 s, and a feeder waits for it)
    static constexpr int LOSSLESS_LEVEL = 4;
};

// ------------------------------------------------------------------ PDFScannedRawData

PDFScannedRawData::PDFScannedRawData(QString temporaryFolder, qint64 memoryLimit) :
    m_temporaryFolder(std::move(temporaryFolder)),
    m_memoryLimit(std::clamp<qint64>(memoryLimit, 0, DEFAULT_MEMORY_LIMIT))
{

}

PDFScannedRawData::~PDFScannedRawData()
{
    // The open file cannot be deleted on Windows: it is closed before its temporary file goes
    m_file.reset();
}

bool PDFScannedRawData::fail(const QString& message)
{
    if (!m_hasFailed)
    {
        m_hasFailed = true;
        m_errorMessage = message;
    }
    return false;
}

bool PDFScannedRawData::moveToFile()
{
    QString error;
    m_temporaryFile = PDFDocumentToolTemporaryFile::create(m_temporaryFolder, QStringLiteral(".scan"), &error);
    if (!m_temporaryFile)
    {
        return fail(error);
    }

    m_file = std::make_unique<QFile>(m_temporaryFile->getFilePath());
    if (!m_file->open(QIODevice::ReadWrite) || m_file->write(m_memory) != m_memory.size())
    {
        return fail(tr("The scanned page cannot be stored: %1").arg(m_file->errorString()));
    }
    m_memory = QByteArray();
    return true;
}

bool PDFScannedRawData::setSize(qint64 size)
{
    if (m_hasFailed)
    {
        return false;
    }
    if (size < 0 || size > MAXIMUM_SIZE)
    {
        return fail(tr("The scanner has sent more data than a page can have."));
    }
    if (!m_file && size > m_memoryLimit && !moveToFile())
    {
        return false;
    }

    if (m_file)
    {
        if (!m_file->resize(size))
        {
            return fail(tr("The scanned page cannot be stored: %1").arg(m_file->errorString()));
        }
    }
    else
    {
        m_memory.resize(qsizetype(size), '\0');
    }
    m_size = size;
    return true;
}

bool PDFScannedRawData::write(const void* data, qint64 size)
{
    if (m_hasFailed)
    {
        return false;
    }
    if (size < 0 || size > MAXIMUM_SIZE - m_position)
    {
        return fail(tr("The scanner has sent more data than a page can have."));
    }
    if (size == 0)
    {
        return true;
    }

    const qint64 end = m_position + size;
    if (m_file || end > m_memoryLimit)
    {
        // A gap behind the end is filled by zeros (the same in the memory and in the file)
        if ((!m_file && !moveToFile()) || (m_position > m_size && !setSize(m_position)))
        {
            return false;
        }
        if (!m_file->seek(m_position) || m_file->write(static_cast<const char*>(data), size) != size)
        {
            return fail(tr("The scanned page cannot be stored: %1").arg(m_file->errorString()));
        }
    }
    else
    {
        if (end > m_memory.size())
        {
            m_memory.resize(qsizetype(end), '\0');
        }
        std::memcpy(m_memory.data() + m_position, data, size_t(size));
    }
    m_position = end;
    m_size = std::max(m_size, end);
    return true;
}

qint64 PDFScannedRawData::read(void* data, qint64 size)
{
    const qint64 count = std::min(size, m_size - m_position);
    if (m_hasFailed || size < 0)
    {
        return -1;
    }
    if (count <= 0)
    {
        return 0;
    }

    if (m_file)
    {
        if (!m_file->seek(m_position) || m_file->read(static_cast<char*>(data), count) != count)
        {
            return -1;
        }
    }
    else
    {
        std::memcpy(data, m_memory.constData() + m_position, size_t(count));
    }
    m_position += count;
    return count;
}

bool PDFScannedRawData::seek(qint64 position)
{
    if (position < 0 || position > MAXIMUM_SIZE)
    {
        return false;
    }
    m_position = position;
    return true;
}

QByteArray PDFScannedRawData::readAll()
{
    if (m_hasFailed)
    {
        return QByteArray();
    }
    if (!m_file)
    {
        return m_memory;
    }

    const qint64 position = m_position;
    QByteArray data(qsizetype(m_size), Qt::Uninitialized);
    m_position = 0;
    const bool isRead = read(data.data(), m_size) == m_size;
    m_position = position;
    return isRead ? data : QByteArray();
}

// ------------------------------------------------------------------ PDFScannedRawPage

PDFScannedRawPage::PDFScannedRawPage(QString temporaryFolder, qint64 memoryLimit) :
    data(std::move(temporaryFolder), memoryLimit)
{

}

// ------------------------------------------------------------------ PDFScannedPage

PDFScannedPage::PDFScannedPage(Data data) :
    m_data(std::make_shared<const Data>(std::move(data)))
{

}

QSize PDFScannedPage::getPixelSize() const
{
    return m_data ? m_data->pixelSize : QSize();
}

double PDFScannedPage::getResolutionX() const
{
    return m_data ? m_data->resolutionX : 0.0;
}

double PDFScannedPage::getResolutionY() const
{
    return m_data ? m_data->resolutionY : 0.0;
}

PDFScannedPage::Color PDFScannedPage::getColor() const
{
    return m_data ? m_data->color : Color::Color;
}

PDFScannedPage::Coding PDFScannedPage::getCoding() const
{
    return m_data ? m_data->coding : Coding::Jpeg;
}

qint64 PDFScannedPage::getCodedSize() const
{
    return m_data ? m_data->coded.size : 0;
}

QImage PDFScannedPage::getThumbnail() const
{
    return m_data ? m_data->thumbnail : QImage();
}

bool PDFScannedPage::isBlank() const
{
    return m_data && m_data->isBlank;
}

QSizeF PDFScannedPage::getPageSize() const
{
    if (!m_data || m_data->pixelSize.isEmpty())
    {
        return QSizeF();
    }
    static constexpr double POINTS_PER_INCH = 72.0;
    return PDFImagePageFactory::getBoundedSize(QSizeF(m_data->pixelSize.width() / m_data->resolutionX * POINTS_PER_INCH, m_data->pixelSize.height() / m_data->resolutionY * POINTS_PER_INCH));
}

QString PDFScannedPage::getUnreadableText()
{
    return tr("The scanned page cannot be read, its temporary file is missing or damaged. Scan the page again.");
}

bool PDFScannedPage::openSection(QFile* file, const Section& section)
{
    if (file->fileName().isEmpty() || !file->open(QIODevice::ReadOnly) || file->size() < section.offset + section.size || !file->seek(section.offset))
    {
        return false;
    }

    std::vector<uchar> buffer(size_t(std::min<qint64>(section.size, 1024 * 1024)));
    quint32 checksum = 0;
    for (qint64 remaining = section.size; remaining > 0;)
    {
        const qint64 count = file->read(reinterpret_cast<char*>(buffer.data()), std::min(remaining, qint64(buffer.size())));
        if (count <= 0)
        {
            return false;
        }
        checksum = quint32(crc32_z(checksum, buffer.data(), size_t(count)));
        remaining -= count;
    }
    return checksum == section.checksum && file->seek(section.offset);
}

std::optional<PDFImagePageFactory::Frame> PDFScannedPage::createFrame(QString* errorMessage) const
{
    QFile file(m_data && m_data->file ? m_data->file->getFilePath() : QString());
    QByteArray coded;
    if (m_data && openSection(&file, m_data->coded))
    {
        coded = file.read(m_data->coded.size);
    }
    if (coded.isEmpty() || coded.size() != m_data->coded.size)
    {
        if (errorMessage)
        {
            *errorMessage = getUnreadableText();
        }
        return std::nullopt;
    }

    // The bytes are those of the coder (the checksum), so nothing is decoded and the limit of a foreign picture does not
    // apply (QS.10)
    PDFImagePageFactory::Frame frame;
    frame.size = m_data->pixelSize;
    frame.resolutionX = m_data->resolutionX;
    frame.resolutionY = m_data->resolutionY;
    const int components = PDFScannedPageRow::getChannels(m_data->color);
    if (m_data->coding == Coding::Jpeg)
    {
        frame.jpegData = std::move(coded);
        frame.jpegSize = m_data->pixelSize;
        frame.jpegComponents = components;
    }
    else
    {
        frame.codedImage = PDFScannedPageHelper::createImageStream(*m_data, std::move(coded));
        frame.codedComponents = components;
    }
    return frame;
}

QImage PDFScannedPage::createImage(QSize maximumSize, QString* errorMessage) const
{
    QFile file(m_data && m_data->file ? m_data->file->getFilePath() : QString());
    if (m_data && openSection(&file, m_data->shown))
    {
        // The full size within the limit of a decoded picture
        const QSize pixelSize = m_data->pixelSize;
        const double pixelCount = double(pixelSize.width()) * pixelSize.height();
        const double scale = std::min(std::sqrt(double(PDFImagePageFactory::MAXIMUM_PIXEL_COUNT) / pixelCount), 1.0);
        const QSize largestSize = scale < 1.0 ? QSize(qFloor(pixelSize.width() * scale), qFloor(pixelSize.height() * scale)).expandedTo(QSize(1, 1)) : pixelSize;
        const QSize targetSize = PDFScannedPageScaler::getTargetSize(pixelSize, maximumSize.isEmpty() ? largestSize : maximumSize.boundedTo(largestSize));

        try
        {
            QByteArray jpeg;
            std::unique_ptr<PDFScannedPageRowDecoder> decoder;
            if (m_data->coding == Coding::Jpeg)
            {
                jpeg = file.read(m_data->shown.size);
                decoder = PDFScannedPageRowDecoder::createJpeg(&jpeg, pixelSize, m_data->color, targetSize);
            }
            else
            {
                decoder = PDFScannedPageRowDecoder::createFlate(&file, m_data->shown.size, pixelSize, m_data->color);
            }

            const QSize decodedSize = decoder->getSize();
            const int width = decodedSize.width();
            PDFScannedPageScaler scaler(decodedSize, targetSize, PDFScannedPageRow::getChannels(m_data->color));
            std::vector<uchar> row(size_t(PDFScannedPageRow::getSize(m_data->color, width)));
            std::vector<uchar> samples(size_t(width) * size_t(PDFScannedPageRow::getChannels(m_data->color)));
            for (int y = 0; y < decodedSize.height(); ++y)
            {
                decoder->readRow(row.data());
                PDFScannedPageRow::expand(m_data->color, row.data(), samples.data(), width);
                scaler.addRow(samples.data());
            }
            return scaler.getImage();
        }
        catch (const PDFException&)
        {
            // Damaged data, the reason is of no use for the user
        }
    }

    if (errorMessage)
    {
        *errorMessage = getUnreadableText();
    }
    return QImage();
}

// ------------------------------------------------------------------ PDFScannedPageHelper

bool PDFScannedPageHelper::isResolution(double resolution)
{
    return std::isfinite(resolution) && resolution >= PDFScannedPage::MINIMUM_RESOLUTION && resolution <= PDFScannedPage::MAXIMUM_RESOLUTION;
}

double PDFScannedPageHelper::getResolution(double headerResolution, double setResolution)
{
    static constexpr double MAXIMUM_DIFFERENCE = 0.1;
    if (isResolution(setResolution))
    {
        const bool isHeaderUsed = isResolution(headerResolution) && std::abs(headerResolution - setResolution) <= MAXIMUM_DIFFERENCE * setResolution;
        return isHeaderUsed ? headerResolution : setResolution;
    }
    return isResolution(headerResolution) ? headerResolution : PDFImagePageFactory::DEFAULT_RESOLUTION;
}

PDFObject PDFScannedPageHelper::createImageStream(const PDFScannedPage::Data& page, QByteArray coded)
{
    const bool isBitonal = page.coding == PDFScannedPage::Coding::Bitonal;
    const int bitsPerComponent = isBitonal ? 1 : 8;
    PDFDictionaryBuilder dictionary;
    dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    dictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
    dictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(page.pixelSize.width()));
    dictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(page.pixelSize.height()));
    dictionary.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(bitsPerComponent));
    if (isBitonal)
    {
        // 7.4.7: the filter gives 0 for a black pixel, which is the black of DeviceGray
        dictionary.addEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("JBIG2Decode"));
    }
    else
    {
        PDFDictionaryBuilder parameters;
        parameters.addEntry(PDFInplaceOrMemoryString("Predictor"), PDFObject::createInteger(15));
        parameters.addEntry(PDFInplaceOrMemoryString("Colors"), PDFObject::createInteger(PDFScannedPageRow::getChannels(page.color)));
        parameters.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(bitsPerComponent));
        parameters.addEntry(PDFInplaceOrMemoryString("Columns"), PDFObject::createInteger(page.pixelSize.width()));
        dictionary.addEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
        dictionary.addEntry(PDFInplaceOrMemoryString("DecodeParms"), PDFObject::createDictionary(std::move(parameters)));
    }
    dictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(coded.size()));
    return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(coded)));
}

bool PDFScannedPageHelper::encodeRows(PDFScannedPageRowReader* reader, PDFScannedPageFileWriter* file, const PDFScannedPageCoder::Settings& settings, PDFScannedPage::Data* page, QString* errorMessage)
{
    using Coder = PDFScannedPageCoder;
    const PDFScannedPage::Color sourceColor = reader->getColor();
    const QSize size = page->pixelSize;
    const int width = size.width();
    const bool isBitonal = page->coding == PDFScannedPage::Coding::Bitonal;
    const QString incomplete = Coder::tr("The scanner has not sent the whole page.");

    int threshold = 0;
    if (isBitonal && sourceColor != PDFScannedPage::Color::BlackAndWhite)
    {
        threshold = PDFScannedPageThreshold::calculate(reader, settings.control);
        if (threshold < 0)
        {
            *errorMessage = PDFOperationControl::isOperationCanceled(settings.control) ? QString() : incomplete;
            return false;
        }
    }

    std::unique_ptr<PDFScannedPageRowWriter> writer;
    if (page->coding == PDFScannedPage::Coding::Jpeg)
    {
        const bool isHigh = settings.quality == Coder::Quality::High;
        writer = PDFScannedPageRowWriter::createJpeg(file, size, page->color, isHigh ? Coder::JPEG_QUALITY_HIGH : Coder::JPEG_QUALITY_STANDARD, !isHigh, QPointF(page->resolutionX, page->resolutionY));
    }
    else
    {
        // The rows of a black and white page are only for the canvas
        writer = PDFScannedPageRowWriter::createFlate(file, size, page->color, isBitonal ? Z_BEST_SPEED : LOSSLESS_LEVEL);
    }

    const int channels = PDFScannedPageRow::getChannels(page->color);
    const qsizetype rowSize = PDFScannedPageRow::getSize(page->color, width);
    std::vector<uchar> sourceRow(size_t(PDFScannedPageRow::getSize(sourceColor, width)));
    std::vector<uchar> row(size_t(rowSize), 0);
    std::vector<uchar> samples(size_t(width) * size_t(channels));
    std::vector<uchar> bitmap(isBitonal ? size_t(rowSize) * size_t(size.height()) : 0);
    PDFScannedPageScaler thumbnail(size, PDFScannedPageScaler::getTargetSize(size, QSize(Coder::THUMBNAIL_SIDE, Coder::THUMBNAIL_SIDE)), channels);
    PDFScannedPageBlankDetector blankDetector(size, page->resolutionX, page->resolutionY);
    for (int y = 0; y < size.height(); ++y)
    {
        if (y % CANCELLATION_ROWS == 0 && PDFOperationControl::isOperationCanceled(settings.control))
        {
            return false;
        }
        if (!reader->readRow(y, sourceRow.data()))
        {
            *errorMessage = incomplete;
            return false;
        }

        // The blank page is looked for in what the scanner has sent, the threshold would hide a pale text
        blankDetector.addRow(sourceRow.data(), sourceColor);
        PDFScannedPageRow::convert(sourceColor, sourceRow.data(), page->color, row.data(), width, threshold);
        writer->writeRow(row.data());
        PDFScannedPageRow::expand(page->color, row.data(), samples.data(), width);
        thumbnail.addRow(samples.data());
        if (isBitonal)
        {
            std::memcpy(bitmap.data() + size_t(y) * size_t(rowSize), row.data(), size_t(rowSize));
        }
        if (file->hasFailed())
        {
            *errorMessage = file->getErrorMessage();
            return false;
        }
    }
    writer->finish();
    page->shown = file->finishSection();
    page->coded = page->shown;
    page->thumbnail = thumbnail.getImage().convertToFormat(QImage::Format_RGB32);
    page->isBlank = blankDetector.isBlank();

    if (isBitonal)
    {
        if (PDFOperationControl::isOperationCanceled(settings.control))
        {
            return false;
        }
        PDFBitonalBitmapView view;
        view.data = bitmap.data();
        view.width = width;
        view.height = size.height();
        view.stride = int(rowSize);
        view.isOneBlack = true;
        const QByteArray coded = PDFJBIG2Encoder(view, PDFJBIG2EncoderParameters()).encodeEmbeddedStream();
        file->write(coded.constData(), coded.size());
        page->coded = file->finishSection();
    }
    return true;
}

// ------------------------------------------------------------------ PDFScannedPageCoder

PDFScannedPage PDFScannedPageCoder::encode(PDFScannedRawPage& rawPage, const Settings& settings, QString* errorMessage)
{
    QString dummy;
    QString& error = errorMessage ? *errorMessage : dummy;
    error.clear();

    PDFScannedPageRowReader reader;
    if (!reader.open(&rawPage, &error) || PDFOperationControl::isOperationCanceled(settings.control))
    {
        return PDFScannedPage();
    }

    PDFScannedPage::Data page;
    page.pixelSize = reader.getSize();
    page.resolutionX = PDFScannedPageHelper::getResolution(reader.getHeaderResolution().x(), rawPage.resolutionX);
    page.resolutionY = PDFScannedPageHelper::getResolution(reader.getHeaderResolution().y(), rawPage.resolutionY);
    page.color = PDFScannedPageRow::getLesser(settings.color, reader.getColor());
    if (page.color == PDFScannedPage::Color::BlackAndWhite)
    {
        page.coding = PDFScannedPage::Coding::Bitonal;
    }
    else
    {
        page.coding = settings.quality == Quality::Lossless ? PDFScannedPage::Coding::Lossless : PDFScannedPage::Coding::Jpeg;
    }

    page.file = PDFDocumentToolTemporaryFile::create(settings.temporaryFolder, QStringLiteral(".page"), &error);
    if (!page.file)
    {
        return PDFScannedPage();
    }

    // The file is closed before the page or a failure lets it go (an open file cannot be deleted on Windows)
    PDFScannedPageFileWriter file;
    if (!file.open(page.file->getFilePath()))
    {
        error = file.getErrorMessage();
        return PDFScannedPage();
    }
    bool isCoded = false;
    try
    {
        isCoded = PDFScannedPageHelper::encodeRows(&reader, &file, settings, &page, &error);
    }
    catch (const PDFException& exception)
    {
        error = tr("The scanned page cannot be stored: %1").arg(exception.getMessage());
    }
    if (!file.close() && isCoded)
    {
        isCoded = false;
        error = file.getErrorMessage();
    }
    return isCoded ? PDFScannedPage(std::move(page)) : PDFScannedPage();
}

bool PDFScannedPageCoder::isStorable(const QSizeF& size, int resolution)
{
    // The raw data of the largest page fit too: 3 x 16 bits a pixel, a row filled to 4 bytes, the headers
    static_assert(MAXIMUM_PIXEL_COUNT * 6 + MAXIMUM_SIDE * qint64(4) + 4096 <= PDFScannedRawData::MAXIMUM_SIZE);

    static constexpr double MILLIMETERS_PER_INCH = 25.4;
    const double width = std::ceil(size.width() / MILLIMETERS_PER_INCH * resolution);
    const double height = std::ceil(size.height() / MILLIMETERS_PER_INCH * resolution);
    return width >= 1.0 && height >= 1.0 && width <= MAXIMUM_SIDE && height <= MAXIMUM_SIDE && width * height <= double(MAXIMUM_PIXEL_COUNT);
}

int PDFScannedPageCoder::getLargestStorableResolution(const QSizeF& size, const std::vector<int>& resolutions)
{
    int result = 0;
    for (const int resolution : resolutions)
    {
        if (resolution > result && isStorable(size, resolution))
        {
            result = resolution;
        }
    }
    return result;
}

PDFScannedPageCoder::PageCheck PDFScannedPageCoder::checkPage(PDFScannedRawPage& rawPage)
{
    QString error;
    PDFScannedPageRowReader reader;
    if (reader.open(&rawPage, &error))
    {
        return reader.isHeightKnown() ? PageCheck::Readable : PageCheck::UnknownHeight;
    }
    return reader.isTooLarge() ? PageCheck::TooLarge : PageCheck::Unreadable;
}

QString PDFScannedPageCoder::getQualityId(Quality quality)
{
    switch (quality)
    {
        case Quality::Standard:
            return QStringLiteral("standard");
        case Quality::High:
            return QStringLiteral("high");
        case Quality::Lossless:
            return QStringLiteral("lossless");
    }
    return QString();
}

PDFScannedPageCoder::Quality PDFScannedPageCoder::getQuality(const QString& qualityId)
{
    for (const Quality quality : { Quality::High, Quality::Lossless })
    {
        if (qualityId == getQualityId(quality))
        {
            return quality;
        }
    }
    return Quality::Standard;
}

}   // namespace pdf
