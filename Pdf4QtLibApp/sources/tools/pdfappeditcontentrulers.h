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

#ifndef PDFAPPEDITCONTENTRULERS_H
#define PDFAPPEDITCONTENTRULERS_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P32 (rulers). Plan: zadani_gui.md 4.15 ("Rulers, grid, guides": the rulers are
// widgets beside the view; the rulers show the page space, which is not rotated - on a rotated page they describe
// the axis of the page, which is horizontal / vertical on the screen), the frame -grid-rulers (strips of 18 px,
// ticks every 100 and 50 pt, labels). Three canvas widget entries (PDFAppEditContentCanvasWidgetEntry: TopRuler,
// LeftRuler, RulerCorner): the canvas places them as strips over the edges of the view (the view is not made
// smaller) and follows their Show / Hide events; each widget shows itself by the option
// PDFAppEditContentOptions::SHOW_RULERS, repaints on PDFAppEditContentView::viewChanged and on a change of the
// options UNITS and GRID_ORIGIN, and maps its pixels through the view (mapToScene / mapFromScene of the view of the
// context, checked for nullptr). A drag out of a ruler makes a guide of the service SNAPPING (the ruler keeps the
// mouse while the button is down and maps the pointer to the page), a guide dropped on a ruler is removed. The
// widget classes are private to the .cpp.

/// The entries of this file for the registry: the two rulers and their corner
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentRulers
{
public:
    PDFAppEditContentRulers() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTRULERS_H
