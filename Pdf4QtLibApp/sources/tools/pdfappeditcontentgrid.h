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

#ifndef PDFAPPEDITCONTENTGRID_H
#define PDFAPPEDITCONTENTGRID_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P32 (snapping, grid, guides). Plan: zadani_gui.md 4.15 ("Rulers, grid, guides":
// the scene draws the grid; a guide is made by a drag out of a ruler and goes by a drag back; the guides belong to
// the session), 4.16 ("Snapping"), 4.24, 4.26; the frames -snapping, -grid-rulers, -menus-view; the core:
// pdfcontentsnap.h. This file registers
//  - the service PDFAppEditContentServiceIds::SNAPPING: a PDFAppEditContentSnapService (pdfappeditcontenttools.h:
//    the one call of the tools, PDFAppEditContentTool::snapPoint / snapRectangle / endSnap), which builds the snap
//    index of the shown container once per version, answers the tools by PDFContentSnapEngine, keeps the lines of
//    the snap in progress for the overlay and keeps the guides of each page (until the tool closes: no undo, not
//    stored);
//  - the overlays of the layers Grid, Guides and SnapLines (PDFAppEditContentSceneLayer; permanent items, which read
//    the service and the options, when they paint; colors by the tokens of the theme);
//  - the rows of the menu View of this stage: VIEW_RULERS (Ctrl+R), VIEW_GRID (Ctrl+'), VIEW_GUIDES,
//    VIEW_SNAP_OBJECTS, VIEW_SNAP_GRID (checked when SNAP_TO_GRID and SNAP_TO_GUIDES are both on; sets both),
//    VIEW_GRID_AND_UNITS (requests the card Grid and units).
// The classes are private to the .cpp, except what the rulers and the tests of the package need (added here by the
// package).

/// The entries of this file for the registry (see above)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentGrid
{
public:
    PDFAppEditContentGrid() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTGRID_H
