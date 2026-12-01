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

// Edit Content, stage E3, package P33: the sources of new images. The contract is the head of pdfcontentimages.h.
// The bodies below are the placeholders of the skeleton of the stage: every image is refused with a text; the
// package replaces them.

#include "pdfcontentimages.h"

#include "pdfcontenteditsession.h"

namespace pdf
{

PDFContentImageSource::PDFContentImageSource() = default;

PDFContentImageSource::~PDFContentImageSource() = default;

PDFObjectReference PDFContentImageFactory::getSoftMaskPlaceholder()
{
    return PDFObjectReference(1, PDFContentEditSession::NEW_OBJECT_GENERATION);
}

PDFObjectReference PDFContentImageFactory::getIccProfilePlaceholder()
{
    return PDFObjectReference(2, PDFContentEditSession::NEW_OBJECT_GENERATION);
}

bool PDFContentImageFactory::isSvg(const QByteArray& data)
{
    Q_UNUSED(data);
    return false;
}

PDFContentImageSourcePointer PDFContentImageFactory::read(const QByteArray& data, const QString& fileName, QString* errorText)
{
    Q_UNUSED(data);
    Q_UNUSED(fileName);

    if (errorText)
    {
        *errorText = tr("Images cannot be placed yet.");
    }
    return nullptr;
}

PDFContentImageSourcePointer PDFContentImageFactory::readFile(const QString& filePath, QString* errorText)
{
    Q_UNUSED(filePath);

    if (errorText)
    {
        *errorText = tr("Images cannot be placed yet.");
    }
    return nullptr;
}

QByteArray PDFContentImageFactory::readFileData(const QString& filePath, qint64 maximumSize, QString* errorText)
{
    Q_UNUSED(filePath);
    Q_UNUSED(maximumSize);

    if (errorText)
    {
        *errorText = tr("Images cannot be placed yet.");
    }
    return QByteArray();
}

PDFContentImageSourcePointer PDFContentImageFactory::create(const QImage& image, QString* errorText)
{
    Q_UNUSED(image);

    if (errorText)
    {
        *errorText = tr("Images cannot be placed yet.");
    }
    return nullptr;
}

PDFObjectReference PDFContentImageFactory::addToSession(PDFContentEditSession* session, const PDFContentImageSource& source, bool isInterpolated)
{
    Q_UNUSED(session);
    Q_UNUSED(source);
    Q_UNUSED(isInterpolated);
    return PDFObjectReference();
}

}   // namespace pdf
