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

#include "pdfcontentcommands_groups.h"

#include "pdfcontenteditsession.h"

namespace pdf
{

// Edit Content, stage E4, package P43. The contract is the head of pdfcontentcommands_groups.h (and of
// pdfcontentgroups.h, pdfshadingwriter.h). Until the package writes the commands, every factory gives no command
// (PDFContentEditSession::execute refuses a null command with its text), no JSON type is registered here, and the
// list of the patterns is empty.

std::vector<PDFContentPatternInfo> PDFContentPatterns::list(const PDFContentEditSession* session, bool* isTruncated)
{
    Q_UNUSED(session);

    if (isTruncated)
    {
        *isTruncated = false;
    }
    return std::vector<PDFContentPatternInfo>();
}

std::optional<PDFContentPatternInfo> PDFContentPatterns::describe(const PDFContentEditSession* session, const PDFObject& pattern)
{
    Q_UNUSED(session);
    Q_UNUSED(pattern);
    return std::nullopt;
}

PDFObject PDFContentPatterns::getPatternOfNode(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node, bool isStroking)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(node);
    Q_UNUSED(isStroking);
    return PDFObject();
}

PDFContentCommandPointer PDFContentGroupCommands::createMakeFormUnique(PDFContentNodeReference use)
{
    Q_UNUSED(use);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentGroupCommands::createSetTransparencyGroup(PDFContentNodeReference use, std::optional<bool> isIsolated, std::optional<bool> isKnockout, std::optional<PDFContentColorSpace> space)
{
    Q_UNUSED(use);
    Q_UNUSED(isIsolated);
    Q_UNUSED(isKnockout);
    Q_UNUSED(space);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentGroupCommands::createMakeTransparencyGroup(std::vector<PDFContentNodeReference> nodes)
{
    Q_UNUSED(nodes);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentGroupCommands::createSetPatternFill(std::vector<PDFContentNodeReference> nodes, bool isStroking, PDFObjectReference pattern, std::optional<PDFContentColor> base)
{
    Q_UNUSED(nodes);
    Q_UNUSED(isStroking);
    Q_UNUSED(pattern);
    Q_UNUSED(base);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentGroupCommands::createSetNewShadingFill(std::vector<PDFContentNodeReference> nodes, bool isStroking, NewShading kind)
{
    Q_UNUSED(nodes);
    Q_UNUSED(isStroking);
    Q_UNUSED(kind);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentGroupCommands::createEditShading(PDFContentNodeReference node, bool isStroking, PDFContentShadingModel model)
{
    Q_UNUSED(node);
    Q_UNUSED(isStroking);
    Q_UNUSED(model);
    return PDFContentCommandPointer();
}

}   // namespace pdf
