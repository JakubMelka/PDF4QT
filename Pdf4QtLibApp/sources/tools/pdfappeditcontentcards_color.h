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

#ifndef PDFAPPEDITCONTENTCARDS_COLOR_H
#define PDFAPPEDITCONTENTCARDS_COLOR_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E4, package P41 (colors and print). Plan: zadani_gui.md 4.19 (the card Fill and stroke),
// zadani.md KE.5, KE.27, QE.9; the frames -color-cmyk, -menus-color-space, -color-converted, -multi-selected. Core:
// pdfcontentcolor.h (contract 1), pdfcontentcommands_color.h (contracts 1 command, 2).
//
// What this file registers (the skeleton of the stage registers nothing - the card of stage E1 stays):
//  - the card Fill and stroke of every color space: an entry of the identifier PDFAppEditContentCardIds::
//    FILL_AND_STROKE registered with isReplacing = true (PDFAppEditContentRegistry::addCard), which REPLACES the entry
//    of pdfappeditcontentcards_appearance.cpp. Package P41 is the one owner of pdfappeditcontentcards_appearance.* in
//    this stage: what the card of E1 does and the new card needs - the paint rows with their check boxes, swatches and
//    fields, the line rows, the appearance of the next shape (the tools of E3 read it while no object is selected),
//    the button of the eyedropper, the notice "convert-color" - is MOVED into the new card or shared with it by the
//    package; the card Transparency of that file stays where it is (its group rows are of P43:
//    pdfappeditcontentcards_groups.h). After the stage one card Fill and stroke exists.
//  - a paint row: the combo of the color space with the menu of PDFContentColorSpaces::list (the groups Device,
//    Profiles in the document, Spot colors) and, when the service PDFAppEditContentServiceIds::PATTERNS exists, the row
//    "Pattern..." (PDFAppEditContentPatternService in pdfappeditcontentcontext.h: the choices, the label and the
//    swatch of a pattern paint; without the service the row shows the kind "Pattern" and offers nothing);
//    one field per component of the space (PDFContentColorComponentInfo: percent or a number, an integer for
//    Indexed); "Mixed" and "Inherited" as the code shows a mixed value since E1 (pdfcontentcommands_color.h,
//    contract 3, says when a value is inherited).
//  - choosing a space: a row of Device or of Profiles converts the color (the action PDFAppEditContentActionIds::
//    COLOR_CONVERT, one ConvertColor command, the notice of the frame -color-converted); a row of Spot colors sets
//    the tint 1.00 (SetColor with PDFContentColor::createInitial).
//  - THE ARROW KEYS OF A SWATCH ROW (a decision of the owner): an arrow key on a focused swatch only moves the focus
//    to the neighbor swatch; the color is taken by Space or Enter, as PDFColorSwatchRow of the Fluent library does
//    for the annotation colors. The place of today's behavior: pdfappeditcontentcards_appearance.cpp, the paint row
//    puts its swatch buttons into an EXCLUSIVE QButtonGroup ("paint->swatchGroup = new QButtonGroup(this);
//    setExclusive(true)") - Qt moves the check of an exclusive group with the arrow keys and so clicks the neighbor
//    (a color command and an undo step per key press). The Tab model stays: one Tab stop per swatch row.
//
// The card class is private to the .cpp.

/// The entries of this file for the registry: the card Fill and stroke of every color space, the action Convert
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentColorCards
{
public:
    PDFAppEditContentColorCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_COLOR_H
