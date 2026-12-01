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

// Edit Content, stage E3, package P33: the commands AddImage, ReplaceImage, CropImage, SetImageProperties. The
// contract is the head of pdfcontentcommands_images.h. The bodies below are the placeholders of the skeleton of the
// stage: no command is created and no JSON type is registered; the package replaces them.

#include "pdfcontentcommands_images.h"

namespace pdf
{

PDFContentCommandPointer PDFContentImageCommands::createAddImage(PDFContentNodeReference parent, PDFInteger index, PDFContentImageSourcePointer image, const QTransform& matrix, bool isInterpolated)
{
    Q_UNUSED(parent);
    Q_UNUSED(index);
    Q_UNUSED(image);
    Q_UNUSED(matrix);
    Q_UNUSED(isInterpolated);
    return nullptr;
}

PDFContentCommandPointer PDFContentImageCommands::createAddVectorPicture(PDFContentNodeReference parent, PDFInteger index, PDFContentVectorPicturePointer picture, const QTransform& matrix)
{
    Q_UNUSED(parent);
    Q_UNUSED(index);
    Q_UNUSED(picture);
    Q_UNUSED(matrix);
    return nullptr;
}

PDFContentCommandPointer PDFContentImageCommands::createReplaceImage(PDFContentNodeReference image, PDFContentImageSourcePointer source, bool isInterpolated)
{
    Q_UNUSED(image);
    Q_UNUSED(source);
    Q_UNUSED(isInterpolated);
    return nullptr;
}

PDFContentCommandPointer PDFContentImageCommands::createCropImage(PDFContentNodeReference image, const QRectF& rectangle, bool isDiscard)
{
    Q_UNUSED(image);
    Q_UNUSED(rectangle);
    Q_UNUSED(isDiscard);
    return nullptr;
}

PDFContentCommandPointer PDFContentImageCommands::createSetImageProperties(PDFContentNodeReference image, bool isInterpolated)
{
    Q_UNUSED(image);
    Q_UNUSED(isInterpolated);
    return nullptr;
}

PDFContentNodeId PDFContentImageCommands::getCropGroup(const PDFContentContainer& container, PDFContentNodeId imageId)
{
    Q_UNUSED(container);
    Q_UNUSED(imageId);
    return PDFContentNodeId();
}

std::optional<QRectF> PDFContentImageCommands::getCropRectangle(const PDFContentContainer& container, PDFContentNodeId imageId)
{
    Q_UNUSED(container);
    Q_UNUSED(imageId);
    return std::nullopt;
}

}   // namespace pdf
