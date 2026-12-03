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

#ifndef PDFCONTENTSNAP_H
#define PDFCONTENTSNAP_H

#include "pdfcontentnode.h"
#include "pdfglobal.h"

#include <QLineF>
#include <QPointF>
#include <QRectF>
#include <QTransform>

#include <memory>
#include <set>
#include <vector>

namespace pdf
{

// Edit Content, stage E3, package P32 (snapping). Plan: zadani_jadro.md 4.13 (PDFContentSnapEngine), zadani_gui.md
// 4.16 ("Snapping": the scene draws the guide lines, Alt switches it off), 4.24 (a complex page: a query looks only
// at the neighborhood), zadani_overeni.md 6.2, 6.3. Plain geometry: nothing here knows a session, a command or a GUI.
//
// The declarations and the comments are the contract between the snap engine (P32), the service of the GUI, which
// asks it (PDFAppEditContentSnapService, pdfappeditcontenttools.h; P32) and the tools, which ask the service
// (PDFAppEditContentTool::snapPoint / snapRectangle: the tool Select of P32 in this stage, the shapes and the pen of
// P31, the placing of an image of P33). Written by the skeleton of the stage (2026-12-01); the bodies are P32's. A
// body, which is not written yet, answers "nothing snaps" (an index without candidates, a result with the position
// unchanged).
//
// The space: ONE space with the y axis up, which the caller chooses - the GUI gives everything in the default space
// of the page shown (the scene); the candidates of a container, which is no page (the content of a form being
// edited), are mapped by the matrix the caller gives. Tolerances and lengths are in the units of that space.
//
// Two steps:
//  1. PDFContentSnapIndex::create builds the candidates of the nodes of a container once per version of the
//     container (not per move of the pointer): an immutable value of plain data, which may be built in a worker and
//     is shared freely.
//  2. PDFContentSnapEngine::snapPoint / snapRectangle answer one move of the pointer from the index and from the
//     options (the page, the grid, the guides are no candidates of the index: they are computed for the query).
//
// The candidates of a node (a leaf at any depth below the given root: a Path, a TextObject, an Image, a Shading, a
// FormUse; never a StateRun, a MarkedPoint, an Opaque node without a box; a hidden node is given as excluded by the
// caller):
//  - its box as the written content draws it, WITHOUT the line width (PDFContentContainer::getDrawnBoundingBox - the
//    one box of the selection frame, of Position and size and of Arrange), mapped to the space: the three vertical
//    lines x = left, center, right, the three horizontal lines y = bottom, center, top, and the nine points of their
//    crossings (the corners, the middles of the edges, the center);
//  - a Path: the end points of its segments (never the control points), at most MAXIMUM_PATH_POINTS of one path (a
//    path with more gives its box only);
//  - a TextObject: the baseline of each of its lines, which is parallel to an axis of the space (a horizontal or a
//    vertical line; a rotated text gives its box only), at most MAXIMUM_TEXT_LINES of one text.
// Bounds of the index (hostile content): the nodes are walked once, not deeper than PDFContentContainer::
// MAXIMUM_DEPTH + 2; at most MAXIMUM_NODES nodes give candidates (the first ones in the order of the content; the
// index says isTruncated beyond); above COMPLEX_NODES nodes with a box or above COMPLEX_SEGMENTS segments of all
// paths together (the two limits of the complex page of zadani.md QE.10: 20 000 objects or 500 000 segments of paths)
// every node gives its box only - no points of paths, no baselines. So an index has at most MAXIMUM_NODES x 9 box
// points + COMPLEX_NODES x (MAXIMUM_PATH_POINTS or MAXIMUM_TEXT_LINES) other candidates.
// The index is sorted: the vertical lines by x, the horizontal lines by y, the points in a uniform grid of cells of
// CELL_SIZE units.
//
// A query (the bound for a complex page, zadani_gui.md 4.24): it looks only at the neighborhood - a binary search
// of the lines within the tolerance of each edge and center of the query (O(log n) + the lines found), the cells of
// the points within the tolerance of the query point (at most 9 cells), and for the spacing the boxes, which overlap
// the query rectangle grown by SPACING_REACH in the direction of an axis. The bound is PER PROBE: a query makes at
// most PDFContentSnapEngine::MAXIMUM_QUERY_PROBES probes (a line of the rectangle, a neighbor search of the spacing,
// the points of the query point), and each probe compares at most MAXIMUM_QUERY_CANDIDATES candidates, the nearest
// first - so a query compares at most MAXIMUM_QUERY_PROBES x MAXIMUM_QUERY_CANDIDATES. The points of a probe: in
// every cell the tolerance reaches, the points are sorted by x (then y, the node, the feature - an order independent
// of the order of the content); the probe compares them across all those cells in the order of their distance in x
// to the query, and stops when that distance exceeds the tolerance or reaches the best distance found (then the
// answer is the nearest point within the tolerance) or after MAXIMUM_QUERY_CANDIDATES points (a dense neighborhood:
// the answer is the nearest of the points nearest in x - deterministic, whatever the order of the nodes; points of
// the same x are taken in the order of the index, by their y upward). Of two
// points at the same distance - within 1e-9, so the matrices of a moved path or of a form, multiplied in another
// order for the corner of a box than for a node, do not decide - the one earlier in the order of PDFContentSnapFeature
// wins (a corner of a box before a node of a path at the same place: "Corner of Shading" of the frame -pen), then the
// smaller node identifier. The candidates of the excluded nodes are skipped without using up the budget of the probe
// (at most PDFContentSnapEngine::MAXIMUM_QUERY_EXCLUDED of them per probe). A query never walks the nodes and never
// allocates in proportion to the container.
//
// What snaps to what:
//  - snapPoint (a new node of the pen, a corner of a new shape, a node being dragged): the point snaps to a candidate
//    point within the tolerance in both axes (the nearest wins; it gives both axes), else each axis by itself to the
//    nearest line of that axis within the tolerance (a line of an object, of the page, of the grid, a guide).
//  - snapRectangle (a move of the selection, a resize, a placed image): the offset, by which the rectangle moves.
//    Per axis the three lines of the rectangle (left, center, right; bottom, center, top) are compared with the
//    lines of that axis; the smallest distance within the tolerance wins, on a tie the order objects, guides, page,
//    grid; the two axes are independent. \p movingEdges limits the lines of the rectangle, which may snap (a resize
//    by the handle Right snaps only the right edge: the offset is then the move of that edge).
//  - Spacing (rectangles only, with snapToObjects): along an axis, among the boxes, which overlap the rectangle in the
//    other axis, the nearest one before and the nearest one behind the rectangle are its neighbors; G = the gaps
//    between two consecutive boxes of that row or column (at most MAXIMUM_QUERY_CANDIDATES gaps nearest to the
//    rectangle). The rectangle snaps to the position, at which its gap to a neighbor equals a gap of G (within the
//    tolerance). An alignment of the same axis wins over a spacing. A result reports the gap to the nearest neighbor
//    of the snapped rectangle in each axis it snapped in the other one too (the label "21 pt" of the frame
//    -snapping: the rectangle aligned in x shows its distance in y).
//  - The page: the four edges and the two center lines of options.pageBox (the crop box), with snapToObjects.
//  - The grid (snapToGrid): the lines x = origin.x + k x spacing, y = origin.y + k x spacing, k an integer; the
//    nearest line is computed, nothing is stored. A spacing, which is not finite or <= 0, is no grid.
//  - The guides (snapToGuides): the lines of options.verticalGuides (x) and horizontalGuides (y), at most
//    MAXIMUM_GUIDES of each (the rest is ignored).
//  - Excluded nodes (the nodes being moved, hidden nodes) give no candidate: the index stores the node of each
//    candidate, a query skips the candidates of the excluded set.
// A tolerance, which is not finite or <= 0, a query point or rectangle, which is not finite, and options with
// everything off answer "nothing snaps": the position unchanged, no lines.
//
// The result: the snapped position (snapPoint) or the offset (snapRectangle), per axis what it snapped to (the
// kind and the node - the GUI makes the text of the status bar and the label at the pointer of them: "Corner of
// Shading", "the left edge of the text"), the guide lines to draw (each from the snapped line of the query to the
// candidate, extended over both: a segment in the space) and the spacing labels (the segment of the gap and its
// length).
//
// Threads: PDFContentSnapIndex is immutable (std::shared_ptr<const>), any thread; create is static and reentrant and
// reads only the immutable container (a worker may build it; the GUI of P32 builds it in the GUI thread from the
// event loop, once per version, and drops a result of an older version). The engine functions are static and
// reentrant.
//
// Test rows (UnitTestsContentSnap, tst_contentsnaptest.cpp; a page [0 0 600 800], expected values by hand):
//   indexOfPath               "100 200 50 20 re f": lines x = 100, 125, 150 and y = 200, 210, 220; the points of the
//                             path (100, 200), (150, 200), (150, 220), (100, 220).
//   indexWithoutLineWidth     "10 w 100 200 50 20 re S" has the same lines (the box without the line width).
//   indexUnderOverride        the same path moved by Transform [1 0 0 1 10 0]: x = 110, 135, 160.
//   pointToCorner             the point (151.5, 221) with the tolerance 3 snaps to (150, 220), kind Point.
//   pointAxesIndependent      (151.5, 400) snaps x to 150 (kind Edge), y stays 400.
//   pointOutOfTolerance       (154, 224) with the tolerance 3 stays.
//   rectangleEdges            the rectangle (148.6, 300, 40, 10) snaps by the offset (1.4, 0): its left edge to
//                             x = 150; (58.8, 300, 40, 10): its right edge 98.8 to x = 100 by (1.2, 0); the nearer
//                             of two candidates wins.
//   rectangleMovingEdges      with movingEdges = Right only the right edge snaps.
//   rectangleCenterToPage     the center of a rectangle near x = 300 snaps to the center line of the page.
//   grid                      spacing 36, origin (0, 0): the point (37.5, 70.8) snaps to (36, 72); the origin
//                             (0, 800) of the top left corner: y lines at 800 - 36 k.
//   guides                    a vertical guide at x = 175: the left edge 173.2 snaps by 1.8; kind Guide.
//   priorityOnTie             an object line and a grid line at the same distance: the object wins.
//   spacing                   A (100, 500, 50, 20), B (100, 460, 50, 20) (gap 20); the rectangle (100, 418.7, 50,
//                             20) snaps by (0, 1.3) to the gap 20 below B, with the label 20.
//   spacingLabelWithAlignment the frame -snapping: aligned in x, the label is the gap in y to the nearest box.
//   excludedNodes             the candidates of an excluded node do not snap.
//   optionsOff                each of snapToObjects / snapToGrid / snapToGuides off removes its candidates.
//   hostileInput              a not finite query, tolerance 0, a NaN spacing, an empty container: unchanged.
//   bounds                    a container of MAXIMUM_NODES + 10 paths: isTruncated; above COMPLEX_NODES no path
//                             points; a query on it compares at most MAXIMUM_QUERY_PROBES x
//                             MAXIMUM_QUERY_CANDIDATES candidates (PDFContentSnapResult::comparedCandidates).
//   pointNearestAcrossCells   tolerance 3: a dense cell (0, 0) of 8 rectangles (104 points, none within 3) and one
//                             path node at (64.5, 10) in the cell (1, 0): (63.5, 10) snaps to it, in either order of
//                             the content.
//   pointNearestInDenseCell   more than MAXIMUM_QUERY_CANDIDATES points in one cell, the nearest one written last:
//                             it wins, and the same result for the content in the reverse order; a column of 109
//                             points nearer in x than the nearest point: the budget ends the probe, the answer is
//                             the nearest of the compared points.
//   pointTieUnderMatrix       a corner of a box and a node of a path at one place in a space scaled by 1 / 3, 0.1,
//                             1 / 7: the corner wins from every side.
//   excludedWithoutBudget     an excluded column of points and 75 excluded lines nearer than the candidate of
//                             another object: the probe skips them and snaps to that candidate.
// Mutations to name: the box with the line width; the tolerance compared with the wrong sign; the two axes snapped
// together; the grid origin ignored; an excluded node not skipped; the limit of a query removed.

class PDFContentSnapIndex;
using PDFContentSnapIndexPointer = std::shared_ptr<const PDFContentSnapIndex>;

/// What a position snapped to
enum class PDFContentSnapTargetKind
{
    None,           ///< The axis did not snap
    Point,          ///< A point of an object: a corner, the middle of an edge or the center of its box, an end point of a segment of a path
    Edge,           ///< A line of the box of an object (left, right, bottom, top)
    Center,         ///< A center line of the box of an object
    Baseline,       ///< The baseline of a line of a text
    PageEdge,
    PageCenter,
    Grid,
    Guide,
    Spacing         ///< An equal gap between objects
};

/// Which part of its object a candidate is (package P32: the texts of the GUI, "the left edge of the text", "Corner
/// of Shading"). In the space of the queries the y axis is up: the low edge of a vertical line is the left one, of a
/// horizontal line the bottom one.
enum class PDFContentSnapFeature
{
    None,           ///< The grid, a guide, a spacing
    LowEdge,        ///< Edge, PageEdge: the left or the bottom edge
    HighEdge,       ///< Edge, PageEdge: the right or the top edge
    Middle,         ///< Center, PageCenter: a center line
    Corner,         ///< Point: a corner of the box
    EdgeMiddle,     ///< Point: the middle of an edge of the box
    BoxCenter,      ///< Point: the center of the box
    PathNode,       ///< Point: an end point of a segment of a path
    Baseline        ///< Baseline: a baseline of a text
};

/// What one axis of a result snapped to (a plain value)
struct PDFContentSnapTarget
{
    PDFContentSnapTargetKind kind = PDFContentSnapTargetKind::None;
    PDFContentNodeId node;      ///< The object of the candidate; not valid for the page, the grid and a guide
    QLineF line;                ///< The guide line to draw, in the space of the query; a null line: none
    PDFContentSnapFeature feature = PDFContentSnapFeature::None;   ///< Package P32: which part of its object the candidate is

    bool isSnapped() const { return kind != PDFContentSnapTargetKind::None; }
};

/// A spacing label of a result (the frame -snapping: "21 pt")
struct PDFContentSnapSpacing
{
    QLineF line;                ///< The segment of the gap (from an edge of the rectangle to the edge of the neighbor)
    PDFReal length = 0.0;       ///< Its length in the units of the space
    PDFContentNodeId node;      ///< The neighbor
};

/// The edges of a rectangle, which may snap
enum class PDFContentSnapEdge
{
    Left = 0x01,
    HorizontalCenter = 0x02,
    Right = 0x04,
    Bottom = 0x08,
    VerticalCenter = 0x10,
    Top = 0x20,
    All = 0x3F
};
Q_DECLARE_FLAGS(PDFContentSnapEdges, PDFContentSnapEdge)
Q_DECLARE_OPERATORS_FOR_FLAGS(PDFContentSnapEdges)

/// What a query snaps to besides the index (a plain value; the GUI fills it from the stored options of the tool and
/// from the guides of its session)
struct PDFContentSnapOptions
{
    bool isSnapToObjects = true;                ///< The candidates of the index, the page, the spacing
    bool isSnapToGrid = false;
    bool isSnapToGuides = false;
    PDFReal tolerance = 0.0;                    ///< In the units of the space (the GUI: 6 px of the screen)
    QRectF pageBox;                             ///< The crop box of the page in the space; a null rectangle: no page candidates
    PDFReal gridSpacing = 0.0;                  ///< > 0 and finite, else no grid
    QPointF gridOrigin;                         ///< A crossing of the grid (the lower left or the upper left corner of the page)
    std::vector<PDFReal> verticalGuides;        ///< The x of each vertical guide
    std::vector<PDFReal> horizontalGuides;      ///< The y of each horizontal guide
    std::set<PDFContentNodeId> excludedNodes;   ///< Nodes, whose candidates do not snap (the moved nodes with their subtrees are given by their leaves, hidden nodes)
};

/// The answer of a query (a plain value)
struct PDFContentSnapResult
{
    QPointF position;                           ///< snapPoint: the snapped point (the query point, when nothing snaps)
    QPointF offset;                             ///< snapRectangle: the move of the rectangle (0, 0, when nothing snaps); snapPoint: position - the query point
    PDFContentSnapTarget horizontal;            ///< What the x of the position snapped to (a vertical line or a point)
    PDFContentSnapTarget vertical;              ///< What the y snapped to
    std::vector<PDFContentSnapSpacing> spacings;
    size_t comparedCandidates = 0;              ///< The candidates the query compared (the tests of the bound)

    bool isSnapped() const { return horizontal.isSnapped() || vertical.isSnapped(); }
};

/// The candidates of the nodes of one version of a container (see the head of this file).
///
/// Threads and ownership: immutable after create; shared by std::shared_ptr<const>; plain data, which point to
/// nothing (node identifiers and numbers only) - it does not keep the container alive.
class PDF4QTLIBCORESHARED_EXPORT PDFContentSnapIndex
{
public:
    /// Bounds (the head of this file)
    static constexpr size_t MAXIMUM_NODES = 100000;
    static constexpr size_t COMPLEX_NODES = 20000;
    static constexpr size_t COMPLEX_SEGMENTS = 500000;
    static constexpr size_t MAXIMUM_PATH_POINTS = 256;
    static constexpr size_t MAXIMUM_TEXT_LINES = 256;
    static constexpr PDFReal CELL_SIZE = 64.0;

    PDFContentSnapIndex();
    ~PDFContentSnapIndex();

    PDFContentSnapIndex(const PDFContentSnapIndex&) = delete;
    PDFContentSnapIndex& operator=(const PDFContentSnapIndex&) = delete;

    /// Builds the index of the leaves below a node of a container.
    /// \param container The container (read only during the call)
    /// \param rootId The node, whose subtree gives the candidates (the edited root of the GUI); a node, which is
    ///        not valid: the root of the container
    /// \param containerToSpace The default space of the container -> the space of the queries (the identity for a
    ///        page); a matrix, which is not a regular matrix of finite numbers, gives an empty index
    /// \returns never nullptr; an index without candidates for an unknown root. The body of the skeleton returns
    ///          an empty index.
    static PDFContentSnapIndexPointer create(const PDFContentContainer& container, PDFContentNodeId rootId, const QTransform& containerToSpace);

    /// The version of the container the index was built from (PDFContentContainer::getVersion; 0 for an empty
    /// index made without a container)
    quint64 getContainerVersion() const;

    /// The numbers of the candidates (tests, the bounds)
    size_t getNodeCount() const;        ///< The nodes, which gave candidates
    size_t getPointCount() const;
    size_t getLineCount() const;        ///< Vertical and horizontal lines together

    /// More than MAXIMUM_NODES nodes had a box: the rest gave no candidate
    bool isTruncated() const;

    /// More than COMPLEX_NODES nodes had a box, or the paths had more than COMPLEX_SEGMENTS segments: boxes only
    bool isBoxesOnly() const;

private:
    friend class PDFContentSnapEngine;

    class Impl;
    std::unique_ptr<Impl> m_impl;
};

/// The queries of snapping (see the head of this file). Static, reentrant.
class PDF4QTLIBCORESHARED_EXPORT PDFContentSnapEngine
{
public:
    PDFContentSnapEngine() = delete;

    /// Bounds of a query (the head of this file)
    static constexpr size_t MAXIMUM_QUERY_CANDIDATES = 64;
    static constexpr size_t MAXIMUM_GUIDES = 1000;
    static constexpr PDFReal SPACING_REACH = 2000.0;

    /// Package P32: the probes of one query, each of which compares at most MAXIMUM_QUERY_CANDIDATES candidates of the
    /// index (a rectangle: its six lines, the neighbors before and behind it in both axes for the spacing, the same
    /// again for the two spacing labels of the snapped rectangle; a point: its cells and its two lines), so
    /// PDFContentSnapResult::comparedCandidates is at most MAXIMUM_QUERY_PROBES x MAXIMUM_QUERY_CANDIDATES. The cells
    /// of the points of one probe are those within the tolerance, which is taken as at most
    /// PDFContentSnapIndex::CELL_SIZE for the points (so at most 9 cells).
    static constexpr size_t MAXIMUM_QUERY_PROBES = 14;

    /// The candidates of the excluded nodes, which a probe of the nearest line or of the nearest point skips: they do
    /// not use up MAXIMUM_QUERY_CANDIDATES (a dense dragged object or edited path would hide the candidates of the
    /// others) and are not counted in PDFContentSnapResult::comparedCandidates; a probe skips at most this many (then
    /// it ends as after its budget), so the work of a probe stays bounded.
    static constexpr size_t MAXIMUM_QUERY_EXCLUDED = 4096;

    /// Snaps a point.
    /// \param index The candidates of the objects; nullptr: none
    /// \returns the result (the head of this file). The body of the skeleton answers the point unchanged.
    static PDFContentSnapResult snapPoint(const PDFContentSnapIndex* index, const PDFContentSnapOptions& options, const QPointF& point);

    /// Snaps a rectangle (normalized by the engine).
    /// \param movingEdges The lines of the rectangle, which may snap (a move: All)
    /// \returns the result with the offset of the rectangle. The body of the skeleton answers the offset (0, 0).
    static PDFContentSnapResult snapRectangle(const PDFContentSnapIndex* index, const PDFContentSnapOptions& options, const QRectF& rectangle,
                                              PDFContentSnapEdges movingEdges = PDFContentSnapEdge::All);
};

}   // namespace pdf

#endif // PDFCONTENTSNAP_H
