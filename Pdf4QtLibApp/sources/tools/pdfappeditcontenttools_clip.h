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

#ifndef PDFAPPEDITCONTENTTOOLS_CLIP_H
#define PDFAPPEDITCONTENTTOOLS_CLIP_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P31 (clipping). Plan: zadani_gui.md 4.16 (the row Clipping Path), the frames
// -clip-draw, -clip-made, -clip-edit; the core: pdfcontentcommands_shapes.h (contract 2: MakeClippingGroup,
// ReleaseClipping, the one definition of a clipping group - PDFContentShapeCommands::getClippingPath). The tool
// Clipping Path draws a rectangle or an ellipse (the options PDFAppEditContentOptions::CLIPPING_SHAPE and
// CLIPPING_RULE of the card Clipping) over the changeable selection; without a selection it clips the objects its
// shape covers. The actions MAKE_CLIPPING_GROUP (the row of the context menu: the key object of the selection is
// the clip), RELEASE_CLIPPING and EDIT_CLIPPING_PATH (the buttons of the card Clipping) are entries of this file.
// The tool and entry classes are private to the .cpp.

/// The entries of this file for the registry: the tool Clipping Path and the three actions of the clipping
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentClipTools
{
public:
    PDFAppEditContentClipTools() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_CLIP_H
