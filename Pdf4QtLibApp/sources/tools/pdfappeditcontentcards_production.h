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

#ifndef PDFAPPEDITCONTENTCARDS_PRODUCTION_H
#define PDFAPPEDITCONTENTCARDS_PRODUCTION_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E4, package P41 (colors and print). Plan: zadani_gui.md 4.19 (the card Print production),
// zadani.md KE.11; the frame -print-production. Core: pdfcontentcommands_color.h, contract 3 (SetProduction: what is
// set for which object, the values Mixed and Inherited, the sentence about the canvas and the Preview).
//
// What this file registers: the card PDFAppEditContentCardIds::PRINT_PRODUCTION - shown for a selection with at least
// one object SetProduction takes (a path, a text, an image, a shading, a use of a form), collapsed by default with
// the summary of the frame ("Overprint off · Relative colorimetric"); the row Text knockout only when a text is
// selected. The card class is private to the .cpp.

/// The entries of this file for the registry: the card Print production
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentProductionCards
{
public:
    PDFAppEditContentProductionCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_PRODUCTION_H
