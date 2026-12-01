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

#ifndef PDFAPPEDITCONTENTTOOLS_NODES_H
#define PDFAPPEDITCONTENTTOOLS_NODES_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P31 (the editing of the nodes of a path). Plan: zadani_gui.md 4.16 (the row
// "editing of the nodes"), the frames -path-nodes, -clip-edit; the core: pdfcontentcommands_shapes.h (EditPath: the
// path in the space of the node). The tool is a mode (PDFAppEditContentToolIds::NODES): the editor of a Path node
// (PDFAppEditContentToolEntry::isEditorOf - a double click, Enter) and the target of the action Edit Clipping Path;
// its handles are painted by its paint (the preview of the tool), no scene item. Its cards by getCardIds: a path -
// Selection, Node, Fill and stroke, Position and size; a clipping path - Selection, Node, Clipping, Position and
// size. The tool class is private to the .cpp.

/// The entries of this file for the registry: the tool of the nodes
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentNodeTools
{
public:
    PDFAppEditContentNodeTools() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_NODES_H
