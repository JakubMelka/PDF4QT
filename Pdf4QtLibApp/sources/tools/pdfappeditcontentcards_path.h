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

#ifndef PDFAPPEDITCONTENTCARDS_PATH_H
#define PDFAPPEDITCONTENTCARDS_PATH_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P31 (cards of the paths). Plan: zadani_gui.md 4.19, the rows Node (X, Y, Corner /
// Smooth / Add / Remove, Closed path; command EditPath) and Clipping (Shape, Rule, Edit Clipping Path, Release;
// commands MakeClippingGroup, ReleaseClipping, EditPath); the frames -path-nodes, -clip-draw, -clip-made, -clip-edit.
// The card Clipping by its state (coordinator 2026-12-01): Shape + Rule while the tool Clipping Path draws; Rule +
// the two buttons on a selected clipping group; Rule only while its path is edited. The buttons start the actions
// PDFAppEditContentActionIds::EDIT_CLIPPING_PATH and RELEASE_CLIPPING. The card classes are private to the .cpp.

/// The entries of this file for the registry: the cards Node and Clipping
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentPathCards
{
public:
    PDFAppEditContentPathCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_PATH_H
