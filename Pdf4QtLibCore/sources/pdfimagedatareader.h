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

#ifndef PDFIMAGEDATAREADER_H
#define PDFIMAGEDATAREADER_H

#include "pdfglobal.h"

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QImageReader>
#include <QList>
#include <QString>

namespace pdf
{

/// Reader of the bytes of a picture, which come from outside of the application: a file of the user, the clipboard, an
/// image of a document. A QImageReader finds the plugin by the content, and the SVG plugin of Qt reads the files and the
/// network addresses the SVG names (pdfcontentpaintdevice.h, contract 4). So every such picture is read here:
///  - getReader reads a picture of any format; of an SVG only the bytes written by the check pass
///    (PDFContentPaintDevice::checkSvg for a picture), which name nothing outside of themselves. A refused SVG is a
///    reader without data and getErrorText.
///  - readRaster decodes a raster picture only, an SVG never.
///
/// The object is bound to its buffer (not copied, not moved); any thread, one thread at a time.
class PDF4QTLIBCORESHARED_EXPORT PDFImageDataReader
{
public:
    /// \param data The bytes of the picture
    /// \param format Format of QImageReader (QImageReader::setFormat); empty = by the content
    explicit PDFImageDataReader(const QByteArray& data, const QByteArray& format = QByteArray());

    PDFImageDataReader(const PDFImageDataReader&) = delete;
    PDFImageDataReader& operator=(const PDFImageDataReader&) = delete;

    /// The reader at the start of the bytes (the owner stays this object)
    QImageReader& getReader() { return m_reader; }

    /// Why an SVG is refused (translated); empty for every other picture
    const QString& getErrorText() const { return m_errorText; }

    enum class RasterStatus
    {
        Read,           ///< The picture is decoded
        Damaged,        ///< No picture Qt can decode
        NotAllowed      ///< An SVG, a format, which is not in the list, or more pixels than the limit
    };

    /// Decodes a raster picture (its first frame). The format is found by the content and the picture is decoded by the
    /// plugin of that format only; the size in the header is checked before anything is decoded.
    /// \param data The bytes of the picture
    /// \param formats The allowed formats of QImageReader; empty = every raster format
    /// \param maximumPixelCount The most pixels of the picture
    /// \param[out] image The picture; null when the result is not Read
    /// \param[out] format The format found by the content; may be nullptr
    /// \param[in,out] pixelCount The pixels of the header are added before the picture is decoded; may be nullptr
    static RasterStatus readRaster(const QByteArray& data, const QList<QByteArray>& formats, qint64 maximumPixelCount, QImage* image, QByteArray* format = nullptr, qint64* pixelCount = nullptr);

private:
    QByteArray m_data;
    QBuffer m_buffer;
    QImageReader m_reader;
    QString m_errorText;
};

}   // namespace pdf

#endif // PDFIMAGEDATAREADER_H
