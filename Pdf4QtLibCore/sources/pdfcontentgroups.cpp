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

#include "pdfcontentgroups.h"

#include "pdfcontenteditsession.h"
#include "pdfdocument.h"

namespace pdf
{

// Edit Content, stage E4, package P43. The contract is the head of pdfcontentgroups.h. Until the package writes it:
// the owners of the document are not known (an incomplete result), a use is counted as nothing, and no form is
// a transparency group for the editor - the cards and the tab Objects show what they showed before.

PDFContentSharedOwnersPointer PDFContentSharedContent::collectOwners(const PDFDocument* document, quint64 replacedObjectsRevision, const PDFOperationControl* control)
{
    Q_UNUSED(control);

    if (!document)
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentSharedOwners> owners = std::make_shared<PDFContentSharedOwners>();
    owners->replacedObjectsRevision = replacedObjectsRevision;
    owners->isComplete = false;
    return owners;
}

PDFContentSharedUses PDFContentSharedContent::getUses(const PDFContentEditSession* session, const PDFContentSharedOwners* owners, PDFObjectReference object)
{
    Q_UNUSED(session);
    Q_UNUSED(owners);
    Q_UNUSED(object);
    return PDFContentSharedUses();
}

bool PDFContentTransparencyGroups::isGroup(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(node);
    return false;
}

std::optional<PDFContentTransparencyGroup> PDFContentTransparencyGroups::getGroup(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(node);
    return std::nullopt;
}

QRectF PDFContentTransparencyGroups::getGroupBox(const PDFContentEditSession* session, const PDFContentContainerKey& container, const std::vector<PDFContentNodeId>& nodes)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(nodes);
    return QRectF();
}

}   // namespace pdf
