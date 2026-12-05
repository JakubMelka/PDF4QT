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

#include "pdfshadingwriter.h"

#include "pdfcontenteditsession.h"

namespace pdf
{

// Edit Content, stage E4, package P43. The contract is the head of pdfshadingwriter.h. Until the package writes it,
// no shading is read (no value with the text below), nothing is written and a node has no space of a shading.

/// The text of a function, which the package has not written yet
class PDFShadingWriterHelper
{
public:
    PDFShadingWriterHelper() = delete;

    static void setNotAvailable(QString* errorText)
    {
        if (errorText)
        {
            *errorText = PDFShadingWriter::tr("Shadings cannot be edited yet.");
        }
    }
};

std::optional<PDFContentShadingModel> PDFShadingWriter::read(const PDFContentEditSession* session, const PDFObject& shading, QString* errorText)
{
    Q_UNUSED(session);
    Q_UNUSED(shading);
    PDFShadingWriterHelper::setNotAvailable(errorText);
    return std::nullopt;
}

bool PDFShadingWriter::check(PDFContentShadingModel* model, QString* errorText)
{
    Q_UNUSED(model);
    PDFShadingWriterHelper::setNotAvailable(errorText);
    return false;
}

PDFObject PDFShadingWriter::write(const PDFContentEditSession* session, const PDFContentShadingModel& model, const PDFObject& oldShading, QString* errorText)
{
    Q_UNUSED(session);
    Q_UNUSED(model);
    Q_UNUSED(oldShading);
    PDFShadingWriterHelper::setNotAvailable(errorText);
    return PDFObject();
}

PDFObject PDFShadingWriter::writePattern(const PDFObject& shading, const QTransform& matrix, const PDFObject& oldPattern)
{
    Q_UNUSED(shading);
    Q_UNUSED(matrix);
    Q_UNUSED(oldPattern);
    return PDFObject();
}

PDFContentShadingModel PDFShadingWriter::createNew(bool isRadial, const QRectF& box, const std::optional<PDFContentColor>& fillColor, QTransform* matrix)
{
    Q_UNUSED(isRadial);
    Q_UNUSED(box);
    Q_UNUSED(fillColor);

    if (matrix)
    {
        *matrix = QTransform();
    }
    return PDFContentShadingModel();
}

std::optional<QTransform> PDFShadingWriter::getShadingToContainerMatrix(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node, bool isStroking)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(node);
    Q_UNUSED(isStroking);
    return std::nullopt;
}

}   // namespace pdf
