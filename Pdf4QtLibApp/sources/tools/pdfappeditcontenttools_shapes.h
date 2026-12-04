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

#ifndef PDFAPPEDITCONTENTTOOLS_SHAPES_H
#define PDFAPPEDITCONTENTTOOLS_SHAPES_H

#include "pdfappglobal.h"
#include "pdfcontentcommands_shapes.h"

#include <QCoreApplication>
#include <QSizeF>
#include <QString>

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;
class PDFAppEditContentTool;

// Edit Content, stage E3, package P31 (shapes, pen, freehand). Plan: zadani_gui.md 4.16 (the rows Shape, Pen,
// Freehand, Multiple of the table of the tools), the frames -menus-shape, -new-shape, -pen, -freehand, -multiple;
// the core: pdfcontentshapes.h (the geometry), pdfcontentcommands_shapes.h (AddPath, EditPath). The tools snap by
// PDFAppEditContentTool::snapPoint / snapRectangle (pdfappeditcontenttools.h) and say their cards by
// PDFAppEditContentToolEntry::getCardIds. The tool classes are private to the .cpp.
//
// What the tools do (the gestures of 4.16, the texts of the frames):
//  - The nine shapes of the menu Shape: a drag draws the shape in its box (Shift: a square, a circle, a line by 45
//    degrees), a click places it in the default size DEFAULT_SHAPE_SIZE with its upper left corner at the point; one
//    AddPath at the release, at the end of the edited root. With Multiple a click places the size of the last drawn
//    shape, a Shift+drag draws a new one. A dot: a click places it with its center at the point, of the diameter
//    max(DEFAULT_DOT_DIAMETER, the line width of the next shape); a drag places the circle inscribed in the square,
//    which Ellipse draws of the same drag with Shift (anchored at the press point, the larger side of the drag), at
//    least PDFContentShapes::MINIMUM_DOT_DIAMETER; a drag shorter than the drag distance of the system is a click. The
//    size of a dot is in points of the page (the zoom and the rotation of the page do not change it).
//  - Pen: the first click is a state of the tool (one node is no path); the second click adds the path (AddPath of
//    m, l / c), every further click is one EditPath (a drag makes a curve node). Backspace removes the last node,
//    Enter or a double click ends the drawing, a click on the first node closes the path (h) and ends it; Esc, a
//    change of the tool, of the page, Preview end the drawing and keep the path (owner 2026-12-01).
//  - Freehand: the points of a drag (at most PDFContentShapes::MAXIMUM_FREEHAND_INPUT_POINTS) become one smoothed
//    path at the release (PDFContentShapes::createFreehand, the tolerance of FREEHAND_TOLERANCE pixels).
//  - The appearance is the next shape of the options (PDFAppEditContentOptions::NEXT_SHAPE_*): the lines are stroked
//    only; a dot, a check mark and a cross mark (outlines with a body, pdfcontentshapes.h) are filled by the stroke
//    color and not stroked (the rule of the fill nonzero); without a stroke of the next shape they have no paint and
//    AddPath refuses them (nothing is placed).

/// The entries of this file for the registry: the nine tools of the menu Shape (PDFAppEditContentToolIds::SHAPE_*),
/// the tools Pen and Freehand
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentShapeTools
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentShapeTools)

public:
    PDFAppEditContentShapeTools() = delete;

    /// The size of a shape placed by a click (points; the old Editor placed shapes by a drag only)
    static constexpr qreal DEFAULT_SHAPE_SIZE = 72.0;

    /// The diameter of a dot placed by a click, unless the line width of the next shape is larger (points of the page:
    /// about the body of a bullet beside a text of 11 pt)
    static constexpr qreal DEFAULT_DOT_DIAMETER = 8.0;

    /// The radius of a rounded rectangle relative to its shorter side (the rule of the old Editor,
    /// PDFPageContentElementRectangle: a quarter of the shorter side)
    static constexpr qreal ROUNDED_RADIUS_RATIO = 0.25;

    /// The tolerance of the simplification of a freehand curve in pixels of the screen
    static constexpr qreal FREEHAND_TOLERANCE = 1.0;

    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The appearance of the next shape from the options of the context (NEXT_SHAPE_*): the fill and the stroke by
    /// their switches and colors (an unreadable color: none), the line properties clamped to their ranges
    static PDFContentShapeAppearance getNextShapeAppearance(const PDFAppEditContentContext* context);

    /// The size of a box as the frames write it on the canvas: "131 × 39 pt" (whole points in the locale of the user
    /// interface)
    static QString formatSize(const QSizeF& size);

    /// The points of the drag the tool Freehand has taken so far (a point closer than a pixel of the screen to the last
    /// one is not taken); 0 for another tool (tests)
    static size_t getFreehandPointCount(const PDFAppEditContentTool* tool);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_SHAPES_H
