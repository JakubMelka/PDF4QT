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

#ifndef PDFCONTENTPATHOPERATIONS_H
#define PDFCONTENTPATHOPERATIONS_H

#include "pdfcontentnode.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E3, package P34 (path operations). Plan: zadani_jadro.md 4.13 (PDFContentPathOperations: unite,
// subtract, intersect, exclude through QPainterPath inside of one call; the result is a path with the appearance of
// the key object), zadani_overeni.md 6.2, 6.3 ("a QPainterPath is used by one thread only; PDFContentPath goes
// between threads"). The geometry only: the command is pdfcontentcommands_paths.h.
//
// The declarations and the comments are the contract of the package (the skeleton of the stage, 2026-12-01); the
// bodies are the package's (pdfcontentpathoperations.cpp says what Qt does with the operands).
//
// =====================================================================================================================
// CONTRACT 5 (geometry) - PATH OPERATIONS
// =====================================================================================================================
//
// An operand is a region of the plane: a path with the rule, by which its inside is decided (ISO 32000-2, 8.5.3.3:
// the nonzero winding number rule, f; the even-odd rule, f*). Every subpath, which is open, is closed implicitly, as
// filling closes it (8.5.3.3.1). All operands are in ONE space - the command maps them (pdfcontentcommands_paths.h).
//
//  - Unite: the points inside of any operand. Intersect: the points inside of every operand. Exclude: the points
//    inside of an odd number of the operands (for two: the union without the overlap). Subtract: the points inside of
//    the first operand and of no other one (the command gives the object painted first - the back one - as the first
//    operand: "the front objects are subtracted from the back one").
//  - The computation: each operand becomes a local QPainterPath (moveTo, lineTo, cubicTo, closeSubpath; its fill
//    rule Qt::WindingFill or Qt::OddEvenFill) and the operands are folded in their order by QPainterPath::united /
//    intersected / subtracted (Exclude of A and B: A.subtracted(B) united with B.subtracted(A)). Every QPainterPath
//    is created, used and destroyed inside of the one call, in the calling thread; none is kept, returned or shared.
//    The result is converted back at once: MoveTo, LineTo, CurveTo (three elements) and a Close at the end of every
//    subpath (the result of Qt is closed subpaths).
//  - The rule of the result: the fill rule Qt reports for the result path (QPainterPath::fillRule), read from the
//    result of every step and never assumed. In Qt 6.11.2 (qpathclipper.cpp, QPathClipper::clip) the clipper returns
//    one of its operands as it is, with the rule of that operand, in its simple cases (bounds, which do not meet; an
//    empty operand; two rectangles) and a new path of the even-odd rule (the default of QPainterPath) otherwise.
//  - Qt may flatten a curve near an intersection into lines ("Bezier curves may be flattened to line segments due
//    to numerical instability", QPainterPath::united): the result may have more segments than its operands. It is
//    refused above MAXIMUM_RESULT_SEGMENTS.
//  - Bounds of the input, checked before a QPainterPath is made: at most MAXIMUM_OPERANDS operands; at most
//    MAXIMUM_SEGMENTS segments of all operands together (a curve is one segment); every coordinate finite and within
//    +- MAXIMUM_COORDINATE (the clipper works in a fixed precision relative to the bounds). Over a bound: no value,
//    with a text.
//  - Bounds of the work, checked before a QPainterPath is made, so that one call in the GUI thread stays about one
//    second (QPathClipper of Qt 6.11.2, qpathclipper.cpp: QPathSegments::addPath divides a curve into min(64,
//    max(width, height of its control points) x 2 x 3.14 / 6) - 1 lines; SegmentTree finds every crossing of every
//    two lines of both paths of a step, an operand's own lines included, and splits both lines there;
//    QPathClipper::doClip then runs one horizontal scan line per iteration - at most one iteration per face, as many
//    as the faces stacked along y, which share no scan line - and every iteration reads all edges twice (the tallest
//    edge not handled, findCrossings) and searches the sorted y coordinates of the vertices from their start
//    (qFuzzyFind): the work of a step grows with the faces x (2 x the edges + the vertices), not with the segments):
//      (a) the lines of all operands, as Qt divides them: at most MAXIMUM_LINES (the count stops above it);
//      (b) the crossings of those lines, counted by a sweep of their own (two lines, which only share an end point,
//          do not cross - as in Qt): at most MAXIMUM_CROSSINGS (the count stops above it); the sweep compares a line
//          with the lines still open at its start along the axis, in which the lines overlap less, and stops after
//          MAXIMUM_CROSSING_TESTS comparisons (lines lying side by side in both axes) - so the count itself is bounded;
//      (c) the estimate of the work of the fold: for the step k = 1 ... n - 1, with L the lines, C the crossings and
//          S the subpaths of the operands 0 ... k: the faces F = C + S + 1, the edges E = L + 2 C, the vertices
//          V = L + C (at most those of the step), the step costs F x (2 E + V); five times for Exclude (three clips
//          per step), summed: at most MAXIMUM_WORK.
//    Over a bound: no value, with a text that says what to do ("simplify the paths or combine fewer of them").
//    Where the numbers come from (one measurement in a release build on the machine of the author, 2026-12-02, the
//    clipper of Qt alone, the input of two operands unless said): the costliest inputs per unit of (c) are the faces
//    stacked along y - a polygon, whose side is a wave of N S curves (150 x 64 in their control points, 63 lines, each
//    crossing the line x = 50 three times), and a rectangle over that line: about 1.2 - 1.5 ns per unit (N = 250:
//    3.8e7 units 0.06 s; 500: 1.5e8, 0.21 s; 1000: 6.1e8, 0.78 s; 1100: 7.4e8, 0.95 - 0.98 s, Subtract 1.0 s; 1110:
//    7.55e8 refused; 2000: 2.4e9, 3.0 - 3.2 s), the same input turned by 90 degrees (the faces side by side, one scan
//    line for all) 2.4e9 units in 0.14 s; crossing zigzags 0.2 ns per unit (two of 108 edges, 11 663 crossings:
//    6.9e8 units, 0.14 s). 7.5e8 units are about one second for the stacked faces. MAXIMUM_CROSSINGS: a step with C
//    crossings costs at least 5 C^2 units (F > C, E > 2 C, V > C), so more than about 12 247 crossings in one step
//    are over MAXIMUM_WORK anyway. 131 072 lines without crossings take 0.15 s; 2e7 comparisons of the count about
//    0.25 s. The estimate is safe, not tight: it sums the crossings of all operands up to the step, so an input,
//    whose crossings Unite removes in its first steps (many overlapping round shapes), may be refused though Qt is
//    fast - Unite of 40 circles of 4 curves (r = 60), every two overlapping (6.0e8 units), takes 8 ms, of 44 (8.9e8)
//    is refused; of circles of 8 curves (r = 80) the refusal starts at 38 (36 computed in 13 ms), Exclude of 4 / 8
//    curves at 30 / 26 (28 / 24 computed in 0.22 / 0.25 s).
//  - Degenerate operands: an operand without an area (one line, one point, an empty path: hasArea is false) is
//    refused before the operation with the text getWithoutAreaText - as an empty region it would change nothing and
//    the command would delete it without a trace. A subpath without an area of an operand, which has an area, is left
//    out (it is no part of a region by any fill rule). A result without a segment is no value with the text "The
//    result of the operation is empty.".
//
// Thread: static, reentrant; any thread, one thread per call.
//
// Test rows (UnitTestsContentPathOperations, tst_contentpathoperationstest.cpp; the results compared as regions -
// the area by the shoelace formula of the result of lines, and points inside / outside by a point-in-path test of
// the test itself - never by the order of the segments, which is Qt's):
//   A = the square (0, 0) - (10, 10), B = the square (5, 5) - (15, 15), both nonzero:
//   unite            area 175 (100 + 100 - 25); (2, 2), (7, 7), (12, 12) inside; (12, 2) outside.
//   intersect        area 25; (7, 7) inside; (2, 2) and (12, 12) outside.
//   subtract         A - B: area 75; (2, 2) inside, (7, 7) outside. B - A: (12, 12) inside, (7, 7) outside.
//   exclude          area 150; (2, 2) and (12, 12) inside, (7, 7) outside.
//   evenOddOperand   A' = the square (0, 0) - (10, 10) with the square (2, 2) - (8, 8) inside, the same direction,
//                    even-odd (a ring of the area 64): unite with the square (4, 4) - (6, 6) has the area 68; the
//                    same path taken as nonzero is the full square: area 100.
//   openSubpath      "0 0 m 10 0 l 10 10 l 0 10 l" (not closed) counts as the closed square.
//   curves           two circles of the radius 10 (PDFContentShapes::createEllipse) with the centers 10 apart:
//                    the area of the intersection is 2 r^2 acos(d / 2r) - (d / 2) sqrt(4 r^2 - d^2) = 122.84 within
//                    1 % (the circles are Bezier approximations and Qt may flatten).
//   threeOperands    unite of three squares in a row, each overlapping the next by a half: one region.
//   emptyResults     intersect of two squares apart; subtract of a square from itself: no value, the text.
//   degenerate       a line, a point, a curve on one line as an operand of any operation: no value, the text of
//                    getWithoutAreaText; a square with a line as its second subpath: the line is left out.
//   bounds           MAXIMUM_OPERANDS + 1 operands; MAXIMUM_SEGMENTS + 1 segments; a coordinate of 1e12; NaN: no
//                    value, the text, and the call returns at once.
//   workBounds       an input just over each bound of the work (lines, crossings, comparisons, the estimate; Exclude
//                    five times) refused with its text, an input under it computed - of operands, which meet (Qt
//                    clips them, none of its shortcuts); under the estimate the faces stacked along y (about 1 s).
//   ruleOfResult     the reported rule fills exactly the region (a point test of a result with a hole: the ring
//                    A' united with a square outside keeps its hole).
// Mutations to name: subtract with the operands swapped; exclude as unite; the rule of an operand ignored; the
// rule of the result fixed to nonzero; a bound removed.

/// The result of a path operation: a path and the rule, by which it is filled
struct PDFContentPathRegion
{
    PDFContentPath path;        ///< Closed subpaths
    bool isEvenOdd = false;     ///< The fill rule (true: the even-odd rule)
};

/// Boolean operations of paths (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentPathOperations
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentPathOperations)

public:
    PDFContentPathOperations() = delete;

    enum class Operation
    {
        Unite,
        Subtract,
        Intersect,
        Exclude
    };

    /// Bounds (the head of this file)
    static constexpr size_t MAXIMUM_OPERANDS = 64;
    static constexpr size_t MAXIMUM_SEGMENTS = 4096;
    static constexpr size_t MAXIMUM_RESULT_SEGMENTS = 100000;
    static constexpr PDFReal MAXIMUM_COORDINATE = 1.0e9;
    static constexpr size_t MAXIMUM_LINES = 131072;
    static constexpr size_t MAXIMUM_CROSSINGS = 12000;
    static constexpr size_t MAXIMUM_CROSSING_TESTS = 20000000;
    static constexpr PDFReal MAXIMUM_WORK = 7.5e8;

    /// The name of the operation in the JSON of the command ("unite", "subtract", "intersect", "exclude")
    static QByteArray getOperationName(Operation operation);
    static std::optional<Operation> getOperation(const QByteArray& name);

    /// The path encloses an area as an operand of a path operation: at least one of its subpaths has a point (control
    /// points included), which does not lie on the line through the other points of that subpath. A line, a point and
    /// an empty path enclose none. compute and the command PathOperation refuse an operand without an area (a path,
    /// which is only stroked, counts by the area it encloses). The answer is the same in every space a regular matrix
    /// gives, so the path of a node may be given in its own space (PDFContentNode::Data::path).
    static bool hasArea(const PDFContentPath& path);

    /// The translated reason of the refusal of an operand without an area (the same text compute and the command give)
    static QString getWithoutAreaText();

    /// Computes the operation over the operands in their order (see the head of this file).
    /// \param operation The operation
    /// \param operands The regions, all in one space; at least two
    /// \param errorText Translated reason, when there is no result
    /// \returns no value: fewer than two operands, a bound, an empty result
    static std::optional<PDFContentPathRegion> compute(Operation operation, const std::vector<PDFContentPathRegion>& operands, QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTPATHOPERATIONS_H
