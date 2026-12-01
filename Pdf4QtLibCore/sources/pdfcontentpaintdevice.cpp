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

// Edit Content, stage E3, package P33: an SVG file read into paths. The contract is the head of
// pdfcontentpaintdevice.h. The body below is the placeholder of the skeleton of the stage: every SVG is refused with
// a text and no byte of it is given to QSvgRenderer; the package replaces it.

#include "pdfcontentpaintdevice.h"

namespace pdf
{

PDFContentVectorPicturePointer PDFContentPaintDevice::readSvg(const QByteArray& data, const QString& fileName, QString* errorText)
{
    Q_UNUSED(data);
    Q_UNUSED(fileName);

    if (errorText)
    {
        *errorText = tr("SVG files cannot be placed yet.");
    }
    return nullptr;
}

}   // namespace pdf
