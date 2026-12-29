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

#include "pdfimagedatareader.h"

#include "pdfcontentimages.h"
#include "pdfcontentpaintdevice.h"

namespace pdf
{

PDFImageDataReader::PDFImageDataReader(const QByteArray& data, const QByteArray& format) :
    m_data(data)
{
    // A format named svg goes to the SVG plugin without a look at the content, so such bytes are an SVG too
    if (format.toLower().startsWith("svg") || PDFContentImageFactory::isSvg(data))
    {
        PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(data, PDFContentSvgPurpose::Picture);
        m_data = std::move(check.data);
        m_errorText = std::move(check.errorText);
    }

    m_buffer.setBuffer(&m_data);
    m_buffer.open(QBuffer::ReadOnly);
    m_reader.setDevice(&m_buffer);
    if (!format.isEmpty())
    {
        m_reader.setFormat(format);
    }
}

PDFImageDataReader::RasterStatus PDFImageDataReader::readRaster(const QByteArray& data, const QList<QByteArray>& formats, qint64 maximumPixelCount, QImage* image, QByteArray* format, qint64* pixelCount)
{
    *image = QImage();
    if (PDFContentImageFactory::isSvg(data))
    {
        return RasterStatus::NotAllowed;
    }

    QByteArray bytes = data;
    QBuffer buffer(&bytes);
    buffer.open(QBuffer::ReadOnly);

    // Only the start of the bytes is looked at here, nothing is decoded
    const QByteArray contentFormat = QImageReader::imageFormat(&buffer);
    if (format)
    {
        *format = contentFormat;
    }
    if (contentFormat.isEmpty())
    {
        return RasterStatus::Damaged;
    }
    if (contentFormat.startsWith("svg") || (!formats.isEmpty() && !formats.contains(contentFormat)))
    {
        return RasterStatus::NotAllowed;
    }

    // The plugin of the format, no search by the content any more
    buffer.seek(0);
    QImageReader reader(&buffer, contentFormat);
    reader.setAutoDetectImageFormat(false);
    const QSize size = reader.size();
    if (size.isValid())
    {
        const qint64 count = qint64(size.width()) * qint64(size.height());
        if (count > maximumPixelCount)
        {
            return RasterStatus::NotAllowed;
        }
        if (pixelCount)
        {
            *pixelCount += count;
        }
    }

    // Without a size in the header the limit of the memory of one picture of Qt remains (QImageReader::allocationLimit)
    *image = reader.read();
    if (image->isNull())
    {
        return RasterStatus::Damaged;
    }
    const qint64 count = qint64(image->width()) * qint64(image->height());
    if (count > maximumPixelCount)
    {
        *image = QImage();
        return RasterStatus::NotAllowed;
    }
    if (!size.isValid() && pixelCount)
    {
        *pixelCount += count;
    }
    return RasterStatus::Read;
}

}   // namespace pdf
