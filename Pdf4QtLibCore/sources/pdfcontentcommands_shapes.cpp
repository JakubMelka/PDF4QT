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

// Edit Content, stage E3, package P31: the commands AddPath, EditPath, MakeClippingGroup, ReleaseClipping. The
// contract is the head of pdfcontentcommands_shapes.h. The bodies below are the placeholders of the skeleton of the
// stage: no command is created, no JSON type is registered and the function of the resize of a path is not set (a
// resize is a transform by the matrix until the package sets PDFContentShapes::resizePath here).

#include "pdfcontentcommands_shapes.h"

namespace pdf
{

PDFContentCommandPointer PDFContentShapeCommands::createAddPath(PDFContentNodeReference parent, PDFInteger index, PDFContentPath path, PDFContentShapeAppearance appearance)
{
    Q_UNUSED(parent);
    Q_UNUSED(index);
    Q_UNUSED(path);
    Q_UNUSED(appearance);
    return nullptr;
}

PDFContentCommandPointer PDFContentShapeCommands::createEditPath(PDFContentNodeReference node, std::optional<PDFContentPath> path, std::optional<bool> isClipEvenOdd, quint64 mergeKey)
{
    Q_UNUSED(node);
    Q_UNUSED(path);
    Q_UNUSED(isClipEvenOdd);
    Q_UNUSED(mergeKey);
    return nullptr;
}

PDFContentCommandPointer PDFContentShapeCommands::createMakeClippingGroup(PDFContentNodeReference clip, std::vector<PDFContentNodeReference> nodes)
{
    Q_UNUSED(clip);
    Q_UNUSED(nodes);
    return nullptr;
}

PDFContentCommandPointer PDFContentShapeCommands::createMakeClippingGroup(PDFContentPath path, bool isEvenOdd, std::vector<PDFContentNodeReference> nodes)
{
    Q_UNUSED(path);
    Q_UNUSED(isEvenOdd);
    Q_UNUSED(nodes);
    return nullptr;
}

PDFContentCommandPointer PDFContentShapeCommands::createReleaseClippingGroup(PDFContentNodeReference group)
{
    Q_UNUSED(group);
    return nullptr;
}

PDFContentNodeId PDFContentShapeCommands::getClippingPath(const PDFContentContainer& container, PDFContentNodeId groupId)
{
    Q_UNUSED(container);
    Q_UNUSED(groupId);
    return PDFContentNodeId();
}

}   // namespace pdf
