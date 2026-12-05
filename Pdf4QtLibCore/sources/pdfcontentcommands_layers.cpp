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

#include "pdfcontentcommands_layers.h"

namespace pdf
{

// Edit Content, stage E4, package P42. The contract is the head of pdfcontentcommands_layers.h. Until the package
// writes the commands, every factory gives no command (PDFContentEditSession::execute refuses a null command with its
// text) and no JSON type is registered here (PDFContentCommandFactory::fromJson refuses the layer types as unknown
// types, as before).

PDFContentCommandPointer PDFContentLayerCommands::createAddLayer(QString name)
{
    Q_UNUSED(name);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentLayerCommands::createRenameLayer(PDFObjectReference layer, QString name)
{
    Q_UNUSED(layer);
    Q_UNUSED(name);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentLayerCommands::createSetLayerProperties(PDFObjectReference layer, PDFContentLayerProperties properties)
{
    Q_UNUSED(layer);
    Q_UNUSED(properties);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentLayerCommands::createReorderLayer(PDFObjectReference layer, PDFObjectReference parent, PDFInteger index)
{
    Q_UNUSED(layer);
    Q_UNUSED(parent);
    Q_UNUSED(index);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentLayerCommands::createDeleteLayer(PDFObjectReference layer, PDFContentLayerContentMode mode, PDFContentLayerUsagePointer usage)
{
    Q_UNUSED(layer);
    Q_UNUSED(mode);
    Q_UNUSED(usage);
    return PDFContentCommandPointer();
}

PDFContentCommandPointer PDFContentLayerCommands::createAssignLayer(std::vector<PDFContentNodeReference> nodes, PDFObjectReference layer)
{
    Q_UNUSED(nodes);
    Q_UNUSED(layer);
    return PDFContentCommandPointer();
}

PDFObjectReference PDFContentLayerCommands::getAddedLayer(const PDFContentCommandPointer& command)
{
    Q_UNUSED(command);
    return PDFObjectReference();
}

}   // namespace pdf
