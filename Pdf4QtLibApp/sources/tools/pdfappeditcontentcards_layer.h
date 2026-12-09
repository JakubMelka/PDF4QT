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

#ifndef PDFAPPEDITCONTENTCARDS_LAYER_H
#define PDFAPPEDITCONTENTCARDS_LAYER_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E4, package P42 (layers). Plan: zadani_gui.md 4.19 (the cards Layer, Content of the layer,
// Actions; Layer and tag); the frames -layers, -layers-new, -layers-hidden, -layers-assign.
//
// What this file registers:
//  - the card PDFAppEditContentCardIds::LAYER (with Content of the layer and Actions): shown while a layer is selected
//    in the tab Layers (the service LAYERS) and no object is selected. The name, Visible in the editor
//    (setLayerHidden - no command), Initial state, When printing, When exporting, Locked in the Layers panel of
//    viewers: each change is one SetLayerProperties / RenameLayer command.
//  - the card PDFAppEditContentCardIds::LAYER_AND_TAG: the row Layer (a combo: None, the layers; "Mixed" for a
//    selection in more layers; AssignLayer). An object under a membership dictionary or with /OC of its XObject shows
//    the fact as a label and the combo disabled (PDFContentLayers::getLayerOfNode).
//    THE ROW TAG OF STAGE E5: this card offers its place to the rows of other packages, as the card Transparency
//    of pdfappeditcontentcards_appearance.cpp does (the model to copy: its constructor and updateCardRows) - when it
//    is built, it asks PDFAppEditContentRegistry::getCardRows(LAYER_AND_TAG), creates the row of every entry under
//    the row Layer (PDFAppEditContentCardRowEntry::createRow, a child of the card) and shows each row while its entry
//    says isShown, asked at every update of the card. Package P52 of stage E5 registers its row Tag so, without a
//    change of this file. In this stage no such row is registered and the card has the row Layer only; the test of
//    the card registers a row of its own to prove the place.
//    After the review R27 of stage E5 (R27-1): the card is never collapsed and has no link (every frame draws it open)
//    - the row Layer, the rows of the other packages right under it (the row Tag), the fact, and the note of the layers
//    of the frame -layers-assign, which is shown while the tab Layers is the current tab - all of it the content of
//    the card, no summary.
//
// The card classes are private to the .cpp.

/// The entries of this file for the registry: the cards Layer and Layer and tag
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentLayerCards
{
public:
    PDFAppEditContentLayerCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_LAYER_H
