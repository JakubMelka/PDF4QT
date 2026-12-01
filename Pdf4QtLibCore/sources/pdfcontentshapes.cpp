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

// Edit Content, stage E3, package P31 (shapes): the geometry of the shapes and the resize of a path. The contract is
// the head of pdfcontentshapes.h. The bodies below are the placeholders of the skeleton of the stage: each returns
// the failure its function documents; the package replaces them.

#include "pdfcontentshapes.h"

#include <QJsonValue>

namespace pdf
{

bool PDFContentShapes::resizePath(PDFContentNode::Data* data, const QTransform& matrix, QString* errorText)
{
    Q_UNUSED(data);
    Q_UNUSED(matrix);

    if (errorText)
    {
        *errorText = tr("The resize of a path is not available yet.");
    }
    return false;
}

PDFContentPath PDFContentShapes::createRectangle(const QRectF& rectangle)
{
    Q_UNUSED(rectangle);
    return PDFContentPath();
}

PDFContentPath PDFContentShapes::createRoundedRectangle(const QRectF& rectangle, PDFReal radius)
{
    Q_UNUSED(rectangle);
    Q_UNUSED(radius);
    return PDFContentPath();
}

PDFContentPath PDFContentShapes::createEllipse(const QRectF& rectangle)
{
    Q_UNUSED(rectangle);
    return PDFContentPath();
}

PDFContentPath PDFContentShapes::createLine(const QPointF& start, const QPointF& end)
{
    Q_UNUSED(start);
    Q_UNUSED(end);
    return PDFContentPath();
}

PDFContentPath PDFContentShapes::createDot(const QPointF& center, PDFReal diameter)
{
    Q_UNUSED(center);
    Q_UNUSED(diameter);
    return PDFContentPath();
}

PDFContentPath PDFContentShapes::createCheckMark(const QRectF& rectangle)
{
    Q_UNUSED(rectangle);
    return PDFContentPath();
}

PDFContentPath PDFContentShapes::createCrossMark(const QRectF& rectangle)
{
    Q_UNUSED(rectangle);
    return PDFContentPath();
}

PDFContentPath PDFContentShapes::createFreehand(const std::vector<QPointF>& points, PDFReal tolerance)
{
    Q_UNUSED(points);
    Q_UNUSED(tolerance);
    return PDFContentPath();
}

QJsonArray PDFContentShapes::writePathJson(const PDFContentPath& path)
{
    Q_UNUSED(path);
    return QJsonArray();
}

std::optional<PDFContentPath> PDFContentShapes::readPathJson(const QJsonValue& value, QString* errorText)
{
    Q_UNUSED(value);

    if (errorText)
    {
        *errorText = tr("The path of the operation cannot be read yet.");
    }
    return std::nullopt;
}

}   // namespace pdf
