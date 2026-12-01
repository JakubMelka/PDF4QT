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

// Edit Content, stage E3, package P32: the snap engine. The contract is the head of pdfcontentsnap.h. The bodies
// below are the placeholders of the skeleton of the stage: an index has no candidates and nothing snaps; the package
// replaces them.

#include "pdfcontentsnap.h"

namespace pdf
{

/// The data of an index (the package fills it; the placeholder keeps the version of the container only)
class PDFContentSnapIndex::Impl
{
public:
    quint64 containerVersion = 0;
};

PDFContentSnapIndex::PDFContentSnapIndex() :
    m_impl(std::make_unique<Impl>())
{

}

PDFContentSnapIndex::~PDFContentSnapIndex() = default;

PDFContentSnapIndexPointer PDFContentSnapIndex::create(const PDFContentContainer& container, PDFContentNodeId rootId, const QTransform& containerToSpace)
{
    Q_UNUSED(rootId);
    Q_UNUSED(containerToSpace);

    std::shared_ptr<PDFContentSnapIndex> index = std::make_shared<PDFContentSnapIndex>();
    index->m_impl->containerVersion = container.getVersion();
    return index;
}

quint64 PDFContentSnapIndex::getContainerVersion() const
{
    return m_impl->containerVersion;
}

size_t PDFContentSnapIndex::getNodeCount() const
{
    return 0;
}

size_t PDFContentSnapIndex::getPointCount() const
{
    return 0;
}

size_t PDFContentSnapIndex::getLineCount() const
{
    return 0;
}

bool PDFContentSnapIndex::isTruncated() const
{
    return false;
}

bool PDFContentSnapIndex::isBoxesOnly() const
{
    return false;
}

PDFContentSnapResult PDFContentSnapEngine::snapPoint(const PDFContentSnapIndex* index, const PDFContentSnapOptions& options, const QPointF& point)
{
    Q_UNUSED(index);
    Q_UNUSED(options);

    PDFContentSnapResult result;
    result.position = point;
    return result;
}

PDFContentSnapResult PDFContentSnapEngine::snapRectangle(const PDFContentSnapIndex* index, const PDFContentSnapOptions& options, const QRectF& rectangle, PDFContentSnapEdges movingEdges)
{
    Q_UNUSED(index);
    Q_UNUSED(options);
    Q_UNUSED(movingEdges);

    PDFContentSnapResult result;
    result.position = rectangle.normalized().topLeft();
    return result;
}

}   // namespace pdf
