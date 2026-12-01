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

#ifndef PDFAPPEDITCONTENTCARDS_GRID_H
#define PDFAPPEDITCONTENTCARDS_GRID_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P32 (the card Grid and units). Plan: zadani_gui.md 4.19, the row Grid and units
// (nothing selected + Grid and Units... of the menu View: PDFAppEditContentContext::isCardRequested(GRID_AND_UNITS)),
// 4.26 (stored options); the frame -grid-rulers: Units, Grid spacing, Origin, the check boxes Snap to the grid and
// Snap to guides (PDFAppEditContentOptions::UNITS, GRID_SPACING, GRID_ORIGIN, SNAP_TO_GRID, SNAP_TO_GUIDES). The
// card changes options, no model: PDFAppEditContentCardEntry::isChangingModel is false. The card class is private
// to the .cpp.

/// The entries of this file for the registry: the card Grid and units
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentGridCards
{
public:
    PDFAppEditContentGridCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_GRID_H
