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

#ifndef PDFAPPEDITCONTENTCARDS_SHADING_H
#define PDFAPPEDITCONTENTCARDS_SHADING_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, the card Shading (zadani_gui.md 4.19; the frame -shading; pdfshadingwriter.h, contract 10). The card
// PDFAppEditContentCardIds::SHADING stands right after the card Selection for one selected object with a shading: a
// Path or a TextObject whose fill (else stroke) is a shading pattern, or a Shading node (the operator sh). Rows: Type,
// Color space (a change converts the stops into the chosen space - PDFContentColorConverter -, one EditShading), the
// stops (a swatch, "Stop N %", the components, a remove button disabled while two stops are left), Add stop, the two
// Extend check boxes and the note. A shading of the types 1 and 4 - 7 shows the note only. Every change is ONE
// EditShading command (PDFContentGroupCommands::createEditShading); a refused command shows the document again.
// The colors of the stops (the owner's decision of 2026-12-05, no frame): a click (Space, Enter) on the swatch of a
// stop opens the fields of its color under its row - one field per component of the space of the shading
// (PDFContentColorComponentInfo: percent for a component 0 ... 1 with one decimal, else the number of the space, an
// integer for Indexed), as a paint row shows them -, one stop open at a time (another click closes it, another object
// closes it; a stop added or removed before it - or such a step undone - keeps the SAME stop open, found by its offset,
// and a removed open stop closes its fields: R24-8); a value entered is one EditShading, the entries of one field of one stop merged into one step of Undo
// (the merge key of the field); a value typed and not confirmed is committed by PDFAppEditContentContext::
// commitPendingEdits (commitPendingEdit) and forgotten by discardPendingEdit. The Tab order follows the rows: Type,
// Color space, per stop its swatch, its fields, its remove button, then Add stop and the Extend boxes. The card
// classes are private to the .cpp.

/// The entries of this file for the registry: the card Shading
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentShadingCards
{
public:
    PDFAppEditContentShadingCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_SHADING_H
