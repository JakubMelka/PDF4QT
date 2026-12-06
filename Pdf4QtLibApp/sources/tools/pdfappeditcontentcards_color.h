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
#include "pdfcontentcolor.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

#include <vector>

namespace pdf
{

class PDFAppEditContentRegistry;
class PDFContentNode;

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
//
// DECIDED BY THE PACKAGE (P41, 2026-12-05): the paint rows of every color space are rewritten IN PLACE in
// pdfappeditcontentcards_appearance.cpp (its one owner in this stage) - the entry of FILL_AND_STROKE is NOT replaced.
// The card of stage E1 holds the appearance of the next shape (stage E3), the eyedroppers of the rows and the line
// rows, which the existing rows of tst_apptoolcontentcardstest.cpp and of the shapes test test by their object names;
// a second card would copy all of it. This file keeps what the card Fill and stroke and the card Print production
// (pdfappeditcontentcards_production.cpp) share: the rendering intents of the objects. registerParts registers
// nothing (the action COLOR_CONVERT of the registry is the item of the menu of the space, no entry of its own).

/// The entries of this file for the registry (none) and what the cards of the colors and of the print production share
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentColorCards
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentColorCards)

public:
    PDFAppEditContentColorCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The four rendering intents of PDF in the order of the combo box Intent of the card Print production (ISO
    /// 32000-2, 8.6.5.8): AbsoluteColorimetric, RelativeColorimetric, Saturation, Perceptual
    static std::vector<QByteArray> getIntentNames();

    /// The title of a rendering intent ("Relative colorimetric", the frame -print-production); the title of
    /// RelativeColorimetric for a name, which is no intent
    static QString getIntentTitle(const QByteArray& name);

    /// The rendering intent an object is drawn with: of its override, else of its state; RelativeColorimetric, when
    /// neither sets one (the default of ISO 32000-2, 8.6.5.8)
    static QByteArray getNodeIntent(const PDFContentNode& node);

    /// The title of a rendering intent of the core (the conversion notice; RelativeColorimetric for Unknown)
    static QString getIntentTitle(RenderingIntent intent);

    /// The name of a profile of a conversion of the color management for the notice "convert-color" (frame 9: "the
    /// output profile Coated FOGRA39"): an ICC profile of the document by its description; a device profile of the
    /// color management by its space (PDFCMS has no getter of the names of its profiles); the CIE XYZ of a CalGray,
    /// CalRGB or Lab space
    static QString getProfileTitle(const PDFContentColorProfile& profile);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_COLOR_H
