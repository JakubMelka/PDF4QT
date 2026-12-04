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

#ifndef PDFCONTENTSHAPES_H
#define PDFCONTENTSHAPES_H

#include "pdfcontentnode.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E3, package P31 (shapes). Plan: zadani_jadro.md 4.13 (shapes), 4.4 (the canonical writing of
// a path), zadani.md 12.2 (QE.6: the resize of a path - binding word by word), zadani_overeni.md 6.2. The geometry
// of the shapes of the tools and the one function, which takes a resize into the coordinates of a path. Plain
// geometry: nothing here knows a session, a command or a GUI.
//
// The declarations and the comments of this header are the contract of the package (written by the skeleton of the
// stage, 2026-12-01); the bodies are the package's. A body, which is not written yet, returns the failure its
// function documents.
//
// =====================================================================================================================
// CONTRACT 1 - THE RESIZE OF A PATH BY REWRITING ITS COORDINATES (zadani.md 12.2, QE.6)
// =====================================================================================================================
//
// The rule of the owner: when a path is resized, its line width holds. So a resize is not written as a matrix around
// the path (q ... cm ... Q scales the pen with the path); the operands of its path construction operators are
// rewritten and everything else of the path stays byte for byte in meaning.
//
// 1. Who calls what (so that this package writes only its own files).
//    - The commands of a resize are PDFContentCommandFactory::createResize (one matrix), createTransformEach with
//      TransformEachOperation::Resize (one matrix per node) and Match size of PDFContentArrange. They exist in the
//      base files (pdfcontentcommands.*, pdfcontentcommandengine.h, pdfcontentarrange.cpp) and call
//      PDFContentCommandWork::setPathResize(true); everything else they do is Transform.
//    - For a Path node of such a command the engine (PDFContentCommandWork::transformLeaf) computes the matrix D below
//      and calls the function set by PDFContentCommandFactory::setPathResizeFunction with the data of the node. That
//      function is PDFContentShapes::resizePath; pdfcontentcommands_shapes.cpp sets it by its static registration
//      (one line: PDFContentCommandFactory::setPathResizeFunction(&PDFContentShapes::resizePath)).
//    - While no function is set, a resize writes exactly what Transform writes (the matrix): the state before P31.
//
// 2. Which changes rewrite the coordinates and which stay a matrix. The caller says it by the command it creates;
//    a matrix is never inspected and never split:
//      resize by the handles of the selection, the fields W and H, a flip   -> createResize
//      Match width / height / size                                          -> PDFContentArrange (match_size)
//      a resize of each object by its own matrix                            -> createTransformEach(..., Resize)
//      a move (drag, arrows, X, Y, Align, Distribute), a rotation, the      -> createTransform / createTransformEach
//      fields Scale in X, Scale in Y and Shear of the matrix of the card       (Transform, Rotate, Scale, Shear):
//      Position and size, the "transform" of a script                          the matrix (R-1), as before
//    A resize takes its WHOLE matrix into the coordinates, the move it contains included (a scale about the opposite
//    handle is a scale and a move): no wrap is added for it. A change, which is both a resize and a rotation, does
//    not exist in the GUI; a script, which gives a rotation to a resize, gets the rotation written into the
//    coordinates too - well defined, the line width holds.
//
// 3. Which nodes. A Path node - also a clipping path (W n) and a path, which paints and clips - which the command
//    names itself, or reaches from a named node through MarkedContent nodes only (a tag or a layer around a path is
//    no group of the user). NOT: a Path below a named Group (q ... Q): a group is scaled as a whole by the matrix,
//    its lines included (12.2); a text, an image, a form use, a shading: the matrix, as before. In a selection of
//    more objects each object is resized by itself, so the paths of the selection hold their line widths.
//
// 4. The matrix D (the engine computes it; resizePath gets it ready).
//    QTransform multiplies row vectors: p x A x B maps the point p by A first, then by B (QTransform::map(p) of the
//    product A * B). With
//      CTM = the current transformation matrix of the state of the node (PDFContentNode::getState),
//      M   = the matrix of the own override of the node (the identity without one),
//      E   = M * CTM          - the space of the node (the coordinates of its path) -> the default space of its
//                               container, as the written content draws it (q M cm <path> Q under CTM),
//      T   = the matrix of the command in the default space of the container,
//    the path must be drawn at p x E x T instead of p x E, with E unchanged: p' x E = p x E x T, so
//      p' = p x D,   D = E * T * E.inverted()        (in the code: effective * displacement * effectiveInverted)
//    zadani.md 12.2 writes the same matrix as "D = CTM^-1 x T x CTM" for column vectors (D x p); in the row vectors
//    of the code the order of the factors is the reverse. The mutation of the test is the reversed order.
//    Worked example: CTM = [0.8 0.6 -0.6 0.8 0 0] (a rotation by the angle of the 3-4-5 triangle), no override,
//    T = [2 0 0 1 0 0] (twice the width in the space of the container).
//      p = (x, y):  p x E = (0.8 x - 0.6 y, 0.6 x + 0.8 y);  x T = (1.6 x - 1.2 y, 0.6 x + 0.8 y);
//      x E^-1 (E^-1 = [0.8 -0.6 0.6 0.8 0 0]: (X, Y) -> (0.8 X + 0.6 Y, -0.6 X + 0.8 Y)) =
//      (1.28 x - 0.96 y + 0.36 x + 0.48 y, -0.96 x + 0.72 y + 0.48 x + 0.64 y) = (1.64 x - 0.48 y, -0.48 x + 1.36 y)
//      D = [1.64 -0.48 -0.48 1.36 0 0] (determinant 2.2304 - 0.2304 = 2).
//      The rectangle "0 0 10 10 re" becomes the points (0, 0), (16.4, -4.8), (11.6, 8.8), (-4.8, 13.6): D is no scale,
//      so it is written "0 0 m 16.4 -4.8 l 11.6 8.8 l -4.8 13.6 l h". Check on the page: (16.4, -4.8) x CTM =
//      (13.12 + 2.88, 9.84 - 3.84) = (16, 6) = (10, 0) x CTM x T = (8, 6) x T. (The reversed order gives
//      [1.64 0.48 0.48 1.36 0 0].)
//    A CTM without a rotation, [0.5 0 0 0.5 20 30], with the same T: (x, y) -> (0.5 x + 20, 0.5 y + 30) ->
//      (x + 40, 0.5 y + 30) -> (2 x + 40, y): D = [2 0 0 1 40 0]; "0 0 10 10 re" stays "40 0 20 10 re".
//
// 5. What resizePath does with the path (PDFContentPath, the operators of ISO 32000-2, 8.5.2.1, Table 58).
//    Every point of every segment is mapped by D - the point of m and l, the three points of c (v and y are read as c
//    by the tree builder: their missing control point is a point of the model and is mapped as every other), the
//    rectangle of re; h has no point. It is PDFContentPath::transformed(D), which also keeps the rule of re:
//      re stays re (written "x y w h re"), exactly when D only scales and moves (D.m12() == 0 and D.m21() == 0) and
//      the path is one rectangle of re: the new operands are (x, y) x D, w x D.m11(), h x D.m22(). A flip gives a
//      negative width or height - still the same subpath by 8.5.2.1 (x y m, (x + w) y l, (x + w) (y + h) l,
//      x (y + h) l, h), with its direction reversed, as the flip reverses every path; nothing is normalized.
//      Otherwise (D rotates or shears, or the path is more than one rectangle) the rectangle is the five segments
//      m, l, l, l, h of its mapped corners.
//    The painting operator (PDFContentPathPaint: n, f, f*, S, s, B, B*, b, b*, W, W*) does not change. The line width,
//    the dash, the cap, the join, the miter limit and the colors are not touched: they are values of the state and
//    of the override, which resizePath never writes, and they are painted in the space E, which did not change -
//    that is the whole point. (A stroke under an E, which is not a similarity, has the same pen as before too.)
//    The node is written canonically afterwards (isModified; PDFContentStreamWriter: "A Path with isModified is
//    written from Data::path and Data::paint", numbers by PDFContentStreamText - the shortest text, which reads back
//    as the same single precision value, at most 9 significant digits, no exponent).
//
// 6. What the engine does around the call (the base file; nothing for the package to write, but its tests see it).
//    - The override of the node is kept as it is: its matrix M stays, the resize composes with it through E. A path
//      without an override gets none: no q, no cm, no Q is added by a resize.
//    - R-5: a pattern (tiling or shading) in the fill or in the stroke of the path moves with it as with the matrix: a
//      copy with /Matrix x T is set by the override (which then exists, with the matrix it had). R-6: a soft mask
//      in effect is set again in its space moved by T. A clipping path has neither (it paints nothing).
//    - A node with a clipping effect is never wrapped: the stream writer writes its path in place (W n), mapped by
//      the matrix of its override, when it has one.
//    - Refusals of the command (nothing changes): a state, which is not known; an E, which cannot be inverted; a D,
//      which is not a regular matrix of finite numbers (PDFGeometryUtils::isRegularMatrix; zadani_overeni.md 6.2); the
//      refusal of resizePath; everything Transform refuses.
//
// 7. Undo, redo, merging, rounding.
//    - Undo puts the version of the container before the command back (PDFContentContainerDifference): the node is
//      the node it was - not modified, its operations the original ones - and is written by its original bytes.
//    - A resize by the handles is ONE command: the tool Select computes the matrix of the whole gesture from the box
//      at the press and executes it at the release. The steps of a field (the arrows, the wheel) are commands merged
//      within the merge interval; a merged command is the result of its steps one after the other.
//    - Decision: resizePath maps the stored coordinates once per command, in double precision, and keeps nothing
//      else (no copy of the original operands, no accumulated matrix). Reason: k successive resizes differ from one
//      resize by their product by k rounding errors of double precision at most (k x 2^-52 relative), the product of
//      k matrices collects the same k errors, and the written numbers have single precision (9 significant digits at
//      most) - the difference is below what is written for every k a session can reach (10^8 steps would be needed),
//      while a second copy of the geometry in the node could go stale under every other command, which edits the
//      path (EditPath, PathOperation). A resize and its inverse leave a modified node with the same written numbers,
//      not the original bytes; Undo is the way back to the bytes.
//
// 8. Bound and thread. One pass over the segments of the path (the tree builder bounds the operations of a container
//    by PDFContentContainer::MAXIMUM_OPERATION_COUNT); no allocation beyond the new path. The thread of the session,
//    inside of the apply of the command; reentrant.
//
// 9. Test rows (UnitTestsContentShapes, tst_contentshapestest.cpp; expected values by hand, never from a run; the
//    written content compared as bytes, where the numbers are exact in single precision, as the rows below are).
//      resizeKeepsLineWidth        "2 w 100 100 50 20 re S", createResize [2 0 0 1 -100 0] (twice the width about
//                                  the left edge x = 100): written "2 w\n100 100 100 20 re\nS" - no q, no cm; after
//                                  the document writer and a new load the node has the line width 2 and the matrix
//                                  [1 0 0 1 0 0], its box is (100, 100, 100, 20) (12.2: "2 pt on all sides").
//                                  Mutation: the function is not called (the matrix of the wrap) - "q 2 0 0 1 -100 0 cm".
//      resizeUnderRotatedMatrix    "q 0.8 0.6 -0.6 0.8 0 0 cm 2 w 0 0 10 10 re S Q", createResize [2 0 0 1 0 0]:
//                                  the path "0 0 m\n16.4 -4.8 l\n11.6 8.8 l\n-4.8 13.6 l\nh" (item 4), "2 w" unchanged
//                                  in front of it, the state matrix unchanged. Mutation: D = E^-1 x T x E.
//      resizeUnderScaledMatrix     "q 0.5 0 0 0.5 20 30 cm 0 0 10 10 re f Q", createResize [2 0 0 1 0 0]:
//                                  "40 0 20 10 re" (item 4).
//      resizeKeepsRectangleFlipped "10 10 20 5 re f", createResize [-1 0 0 1 40 0] (a flip about x = 20):
//                                  "30 10 -20 5 re". Mutation: the rectangle normalized ("10 10 20 5 re").
//      resizeMapsEveryOperator     "0 0 m 10 0 l 10 0 20 10 20 20 c 30 20 40 30 v 50 40 60 50 y h S" with
//                                  D = [2 0 0 3 1 1]: every point (x, y) is (2 x + 1, 3 y + 1) - m 1 1, l 21 1,
//                                  c 21 1 41 31 41 61, c (v: the first control point is the current point 41 61)
//                                  41 61 61 61 81 91, c (y: the second control point is the end point) 101 121
//                                  121 151 121 151, h. Mutation: the control points are not mapped.
//      resizeComposesWithOverride  "10 10 20 5 re f" moved before by createTransform [1 0 0 1 100 0] (override
//                                  M = [1 0 0 1 100 0]), then createResize [2 0 0 1 -110 0] (about the left edge of
//                                  the moved box, x = 110): E = M, D = E x T x E^-1 = [2 0 0 1 -10 0]; written
//                                  "q 1 0 0 1 100 0 cm 10 10 40 5 re f Q" (the wrap of the move kept, the
//                                  coordinates resized). Mutation: D = T ("-90 10 40 5 re").
//      resizeClippingPath          "q 0 0 10 10 re W n 0 0 50 50 re f Q", createResize of the clipping path by
//                                  [2 0 0 2 0 0]: "0 0 20 20 re W n" in place, no wrap, the group unchanged.
//      resizeBelowGroupIsMatrix    "q 1 w 0 0 10 10 re S Q": createResize of the Group by [2 0 0 1 0 0] writes the
//                                  wrap "q 2 0 0 1 0 0 cm" around the path (12.2: a group is scaled as a whole);
//                                  the same command naming the Path writes "0 0 20 10 re".
//      resizeThroughMarkedContent  "/Span BMC 0 0 10 10 re f EMC": createResize of the MarkedContent by
//                                  [2 0 0 1 0 0] writes "0 0 20 10 re" (no wrap).
//      resizeOtherKindsAreMatrix   an image, a text and a form use named by createResize get the wrap of Transform.
//      resizeMovesPattern          a path filled with a tiling pattern /P1 of /Matrix [1 0 0 1 0 0], createResize
//                                  [2 0 0 1 0 0]: the coordinates rewritten AND the override sets a copy of the
//                                  pattern with /Matrix [2 0 0 1 0 0] (R-5), the wrap has no cm.
//      resizeUndoGivesBytes        after undo the container is unchanged (PDFContentContainer::isUnchanged) and
//                                  the written content is the original bytes.
//      resizeRefusals              E singular ("q 0 0 0 0 0 0 cm ..."), D not finite (coordinates of 1e300 scaled
//                                  by 1e300): refused, not as unchanged, the model unchanged.
//      resizeMergesSteps           two createResize of the same node within the merge interval are one undo step,
//                                  whose written path is the path of both; a createTransform between is not merged.
//      matchSizeResizesPath        PDFContentArrange MatchSize of two paths (the second block of
//                                  ContentArrangeTest::commandContainerToPage): "0 0 10 10 re f 30 15 10 10 re f".
//    The rows of the existing tests, which assert the matrix of a resized path today and change with this package:
//      tst_contentarrangetest.cpp   ContentArrangeTest::commandContainerToPage - the block "Match size to A":
//                                   "q 1 0 0 0.5 0 12.5 cm 30 5 10 20 re f Q" becomes "30 15 10 10 re" (D = T, the
//                                   state matrix is the identity); the JSON of the command stays.
//                                   ContentArrangeTest::commandJsonReplay, the data row "match size" (the written
//                                   content of the live session and of the replay); every other row of that file
//                                   (commandAlign, commandGroupMovesOnce, commandOnRotatedPage) only moves and stays.
//      tst_apptoolcontentcardstest.cpp   AppToolContentCardsTest::rotationAndFlip, lockedObjectsLeftAlone,
//                                   rotatedPageDirections (the clicks on "editContentFlipHorizontally" followed
//                                   by "state.matrix.m11() == -1.0" / "m22() == -1.0"): after a flip the matrix of
//                                   the state stays 1 and the box is the flipped box; positionAndSize (W, H) asserts
//                                   boxes only and stays.
//      tst_apptoolcontentcanvastest.cpp  resizeByHandle, gesturesOnNestedObject assert boxes only and stay; they get
//                                   a new assertion (the matrix of the display state of the path is unchanged).
//      tst_contentcommandstest.cpp, tst_contentroundtriptest.cpp   no row changes: they call createTransform, which
//                                   stays the matrix. The rows resizeIsTransformWithoutFunction and
//                                   resizeCallsTheFunction of tst_contentcommandstest.cpp (the skeleton) hold with
//                                   and without the package (they set their own function).
//
// =====================================================================================================================
// CONTRACT 6 - NEW SHAPES (zadani_jadro.md 4.13; the commands AddPath, EditPath: pdfcontentcommands_shapes.h)
// =====================================================================================================================
//
// Every function returns a path in the space the caller gives its arguments in (the tools: the default space of the
// edited container, y up). A shape function never fails on finite arguments; an argument, which is not finite, gives
// an empty path (the command refuses an empty path). The constant of the circle is KAPPA = 0.5522847498 (the brief:
// four Bezier curves; (4 / 3) x tan(pi / 8)).
//
//  - Rectangle: one rectangle of re, normalized - x = the smaller x, y = the smaller y, w > 0, h > 0: written
//    "x y w h re" (PDFContentPath::addRectangle). A rectangle without a width or a height is a line (createLine of
//    its diagonal).
//  - Rounded rectangle, radius r clamped to 0 ... min(w, h) / 2 (r = 0: the rectangle): counterclockwise from the
//    lower edge, k = KAPPA x r:
//      m (x + r, y);  l (x + w - r, y);  c (x + w - r + k, y) (x + w, y + r - k) (x + w, y + r);
//      l (x + w, y + h - r);  c (x + w, y + h - r + k) (x + w - r + k, y + h) (x + w - r, y + h);
//      l (x + r, y + h);  c (x + r - k, y + h) (x, y + h - r + k) (x, y + h - r);
//      l (x, y + r);  c (x, y + r - k) (x + r - k, y) (x + r, y);  h
//    (a line of the length 0 between two corners - r = w / 2 or h / 2 - is left out).
//  - Ellipse in the box (x, y, w, h), center (cx, cy), radii rx = w / 2, ry = h / 2, kx = KAPPA x rx, ky = KAPPA x ry,
//    counterclockwise from the right:
//      m (cx + rx, cy);  c (cx + rx, cy + ky) (cx + kx, cy + ry) (cx, cy + ry);  c (cx - kx, cy + ry) (cx - rx, cy + ky)
//      (cx - rx, cy);  c (cx - rx, cy - ky) (cx - kx, cy - ry) (cx, cy - ry);  c (cx + kx, cy - ry) (cx + rx, cy - ky)
//      (cx + rx, cy);  h
//    Row ellipseGeometry: the box (0, 0, 200, 100): m 200 50; c 200 77.61423749 155.22847498 100 100 100;
//    c 44.77152502 100 0 77.61423749 0 50; c 0 22.38576251 44.77152502 0 100 0; c 155.22847498 0 200 22.38576251
//    200 50; h (compared as numbers within 1e-8: they are not exact in single precision).
//  - Line: m p1, l p2 (open). The tools Horizontal line and Vertical line give it two points with the same y / x.
//  - Dot: the ellipse of the box of the diameter d around the center (a filled circle), d at least
//    MINIMUM_DOT_DIAMETER. The tool Dot gives d (pdfappeditcontenttools_shapes.h: a click the larger of its default
//    diameter and the line width of the next shape, a drag the dragged size) and paints it by a fill in the stroke
//    color of the next shape. Not a line of the length 0 with a round cap: the renderers of Qt drop such a line.
//  - Check mark, cross mark in the box (x, y, w, h): ONE closed subpath each, an outline with a body - the outline of
//    the stroke of the glyph of the icon of the tool (icons/mark-accept.svg, mark-reject.svg of Pdf4QtLibFluent) with
//    round ends and the outer side of the joint round (cubic curves), its inner corners sharp. Defined in the unit
//    box (constants of pdfcontentshapes.cpp, PDFContentShapesHelper::CHECK_MARK / CROSS_MARK, with the comment how
//    they were made), mapped by (u, v) -> (x + u w, y + v h) of the normalized box: a box, which is not a square,
//    stretches it; the same numbers in every run. Counterclockwise, no self-intersection, every point (the control
//    points too) inside the box. The check: a short left arm down to the joint, a long right arm up, the outline
//    spans 0.05 ... 0.95 in u, 0.157 ... 0.843 in v, the arms 0.171 wide (12 segments: m, l, 2 c, l, 2 c, l, l, 2 c,
//    h). The cross: the union of two bars of the same width 0.171 crossing in the center, written as one outline
//    (no overlapping subpaths: a fill by either rule and a stroke around it look the same, and Node editing shows one
//    shape), spanning 0.05 ... 0.95 in both axes (17 segments: m, then per arm l, 2 c, l - the last l is the h).
//    The tools fill both in the stroke color of the next shape and stroke neither, as the dot.
//  - Freehand curve (createFreehand): the points of the pointer in their order, at most MAXIMUM_FREEHAND_INPUT_POINTS
//    (more: an empty path - the tool stops adding points at the limit); points, which are not finite, and a point
//    equal to the one before it are left out. Then
//      (1) more than MAXIMUM_FREEHAND_POINTS points are thinned evenly to that number (every k-th point, the first
//          and the last kept), so the next step is bounded;
//      (2) the Ramer-Douglas-Peucker simplification with the tolerance (the distance of a left out point from the
//          chord), without recursion (an explicit stack; the work is at most the square of MAXIMUM_FREEHAND_POINTS);
//      (3) one point: an empty path. Two points: m P0, l P1. More: m P0 and, for each i, the curve to P(i + 1) with
//          the control points P(i) + (P(i + 1) - P(i - 1)) / 6 and P(i + 1) - (P(i + 2) - P(i)) / 6, where
//          P(-1) = P(0) and P(n + 1) = P(n) (the Catmull-Rom spline through the kept points). The path is open.
//    Row freehandCorner: (0, 0), (30, 0), (60, 0), (60, 30), (60, 60) with the tolerance 1: the kept points are
//    (0, 0), (60, 0), (60, 60); m 0 0; c 10 0 50 -10 60 0; c 70 10 60 50 60 60.
//    Row freehandLine: collinear points give "m P0, l Pn". Row freehandLimits: MAXIMUM_FREEHAND_INPUT_POINTS + 1
//    points give an empty path; 100 000 points of a circle give at most MAXIMUM_FREEHAND_POINTS segments.
//
// The JSON of a path (the operations add_path, edit_path, make_clipping_group of pdfcontentcommands_shapes.h): an
// array of segments, each an array: ["m", x, y], ["l", x, y], ["c", x1, y1, x2, y2, x3, y3], ["h"], and
// ["re", x, y, w, h] for a path, which is one rectangle (the only item then). readPathJson refuses (no value, with a
// text): anything else, a number, which is not finite, more than MAXIMUM_JSON_SEGMENTS segments, a segment before
// the first m or re.
//
// Threads: every function is static and reentrant; a QPainterPath is never used.

/// The geometry of the shapes of Edit Content and the resize of a path (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentShapes
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentShapes)

public:
    PDFContentShapes() = delete;

    /// (4 / 3) x tan(pi / 8): the distance of the control points of a quarter of a circle of the radius 1
    static constexpr PDFReal KAPPA = 0.5522847498;

    /// The smallest diameter of a dot (points; the lower bound of createDot)
    static constexpr PDFReal MINIMUM_DOT_DIAMETER = 1.0;

    /// The most points createFreehand takes (more: an empty path) and the most it simplifies (more are thinned)
    static constexpr size_t MAXIMUM_FREEHAND_INPUT_POINTS = 1000000;
    static constexpr size_t MAXIMUM_FREEHAND_POINTS = 4096;

    /// The most segments of a path of a script (readPathJson)
    static constexpr size_t MAXIMUM_JSON_SEGMENTS = 100000;

    // ---- contract 1 ----

    /// Takes a resize into the coordinates of the path of a Path node (the head of this file, contract 1, items 5
    /// and 8): data->path = data->path.transformed(matrix); data->isModified = true; data->boundingBox = the box of
    /// the new path under the current transformation matrix of data->state (the box of the builder: every point,
    /// control points included; a null rectangle for a path without points; unchanged without a state). Nothing else
    /// of the data changes - not the paint, not the override, not the states, not paintBeforeClip and its index.
    /// \param data The data of a Path node (not nullptr)
    /// \param matrix The matrix D of item 4: regular, of finite numbers (the engine has checked it)
    /// \param errorText Translated reason of a refusal
    /// \returns false and changes nothing: a node, which is no Path; a coordinate of the result, which is not
    ///          finite ("A coordinate of the path is not a finite number."). The body of the skeleton refuses every
    ///          call ("The resize of a path is not available yet."); it is not set as the function of the engine.
    static bool resizePath(PDFContentNode::Data* data, const QTransform& matrix, QString* errorText);

    // ---- contract 6 ----

    static PDFContentPath createRectangle(const QRectF& rectangle);
    static PDFContentPath createRoundedRectangle(const QRectF& rectangle, PDFReal radius);
    static PDFContentPath createEllipse(const QRectF& rectangle);
    static PDFContentPath createLine(const QPointF& start, const QPointF& end);
    static PDFContentPath createDot(const QPointF& center, PDFReal diameter);
    static PDFContentPath createCheckMark(const QRectF& rectangle);
    static PDFContentPath createCrossMark(const QRectF& rectangle);

    /// The smoothed curve of the points of the pointer (the head of this file)
    /// \param points The points in their order
    /// \param tolerance The tolerance of the simplification in the units of the points; not finite or < 0: 0
    static PDFContentPath createFreehand(const std::vector<QPointF>& points, PDFReal tolerance);

    /// The JSON of a path (the head of this file)
    static QJsonArray writePathJson(const PDFContentPath& path);
    static std::optional<PDFContentPath> readPathJson(const QJsonValue& value, QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTSHAPES_H
