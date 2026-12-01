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

#ifndef PDFAPPEDITCONTENTTOOLS_EYEDROPPER_H
#define PDFAPPEDITCONTENTTOOLS_EYEDROPPER_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P34 (eyedropper, path operations). Plan: zadani_gui.md 4.16 (the row "eyedropper":
// a click takes the fill color of the object into the row its button is in, Shift + click its stroke color, Esc
// ends; command SetAppearance), 4.19 (the row Path operations of the card Arrange; command PathOperation); the
// frames -eyedropper, -path-operations; the core: pdfcontentpathoperations.h, pdfcontentcommands_paths.h. This file
// registers
//  - the mode EYEDROPPER (PDFAppEditContentToolRequest::argument: "fill" / "stroke", the row of its button of the
//    card Fill and stroke; the mode label "Eyedropper · fill color" / "stroke color"; it changes the changeable
//    selection, or the appearance of the next shape, when a creation tool was active before it);
//  - the four actions PATH_UNITE, PATH_SUBTRACT, PATH_INTERSECT, PATH_EXCLUDE: enabled for two or more selected
//    paths of one container, they execute PDFContentPathCommands::createPathOperation with the key object of the
//    selection (PDFAppEditContentSelection::getKeyNode) and the other changeable nodes.
// The row Path operations of the card Arrange (pdfappeditcontentcards_geometry.cpp, owned by this package for that
// row in this stage) shows a button per registered action. The classes are private to the .cpp.

/// The entries of this file for the registry: the eyedropper and the actions of the path operations
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentEyedropperTools
{
public:
    PDFAppEditContentEyedropperTools() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_EYEDROPPER_H
