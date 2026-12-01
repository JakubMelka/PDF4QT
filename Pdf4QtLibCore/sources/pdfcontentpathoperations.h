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
// bodies are the package's. A body, which is not written yet, returns no value with a text.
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
//  - Bounds, checked before a QPainterPath is made: at most MAXIMUM_OPERANDS operands; at most MAXIMUM_SEGMENTS
//    segments of all operands together (a curve is one segment; the clipper of Qt looks for the intersections of
//    every pair of segments, which may meet - the bound keeps one call in the GUI thread below a moment); every
//    coordinate finite and within +- MAXIMUM_COORDINATE (the clipper works in a fixed precision relative to the
//    bounds). Over a bound: no value, with a text.
//  - Degenerate operands: an operand without an area (one line, one point, an empty path) is an empty region - Unite
//    leaves the others, Intersect gives nothing, Subtract of it changes nothing. A result without a segment is no
//    value with the text "The result of the operation is empty.".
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
//   degenerate       a line as an operand of unite: the other operand unchanged in area.
//   bounds           MAXIMUM_OPERANDS + 1 operands; MAXIMUM_SEGMENTS + 1 segments; a coordinate of 1e12; NaN: no
//                    value, the text, and the call returns at once.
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

    /// The name of the operation in the JSON of the command ("unite", "subtract", "intersect", "exclude")
    static QByteArray getOperationName(Operation operation);
    static std::optional<Operation> getOperation(const QByteArray& name);

    /// Computes the operation over the operands in their order (see the head of this file).
    /// \param operation The operation
    /// \param operands The regions, all in one space; at least two
    /// \param errorText Translated reason, when there is no result
    /// \returns no value: fewer than two operands, a bound, an empty result. The body of the skeleton returns no
    ///          value ("Path operations are not available yet.").
    static std::optional<PDFContentPathRegion> compute(Operation operation, const std::vector<PDFContentPathRegion>& operands, QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTPATHOPERATIONS_H
