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

#include "pdfcontentcommands_color.h"

namespace pdf
{

// Edit Content, stage E4, package P41. The contract is the head of pdfcontentcommands_color.h. Until the package
// writes the commands, every factory gives no command (PDFContentEditSession::execute refuses a null command with its
// text) and no JSON type is registered here (PDFContentCommandFactory::fromJson refuses "set_color", "convert_color"
// and "set_production" as unknown types, as before).

PDFContentCommandPointer PDFContentColorCommands::createSetColor(std::vector<PDFContentNodeReference> nodes, std::optional<PDFContentColor> fill, std::optional<PDFContentColor> stroke)
{
    Q_UNUSED(nodes);
    Q_UNUSED(fill);
    Q_UNUSED(stroke);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentColorCommands::createConvertColor(std::vector<PDFContentNodeReference> nodes, PDFContentColorSpace target, bool isFill, bool isStroke)
{
    Q_UNUSED(nodes);
    Q_UNUSED(target);
    Q_UNUSED(isFill);
    Q_UNUSED(isStroke);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentColorCommands::createSetProduction(std::vector<PDFContentNodeReference> nodes, PDFContentProduction production)
{
    Q_UNUSED(nodes);
    Q_UNUSED(production);
    return PDFContentCommandPointer();
}

size_t PDFContentColorCommands::getConvertedCount(const PDFContentCommandPointer& command)
{
    Q_UNUSED(command);
    return 0;
}

}   // namespace pdf
