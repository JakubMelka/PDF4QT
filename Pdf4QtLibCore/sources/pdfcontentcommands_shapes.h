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

#ifndef PDFCONTENTCOMMANDS_SHAPES_H
#define PDFCONTENTCOMMANDS_SHAPES_H

#include "pdfcontentcommands.h"
#include "pdfcontentnode.h"
#include "pdfcontentstate.h"
#include "pdfglobal.h"

#include <QCoreApplication>

#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E3, package P31 (shapes, pen, nodes, clipping). Plan: zadani_jadro.md 4.5 (the commands
// AddPath, EditPath, MakeClippingGroup, ReleaseClipping and their JSON types), 4.4 (R-1, R-2, R-3), 4.10 (clipping
// group). A command file of the core over pdfcontentcommandengine.h, as pdfcontentarrange.* and
// pdfcontentcommands_text.*.
//
// This header is public and installed: it must not include pdfcontentcommandengine.h (the .cpp does). The JSON
// types are registered by the static registration of the .cpp (PDFContentCommandFactory::registerType); the same
// registration sets the function of the resize of a path (PDFContentCommandFactory::setPathResizeFunction(
// &PDFContentShapes::resizePath); contract 1 of pdfcontentshapes.h).
//
// The declarations and the comments are the contract of the package (the skeleton of the stage, 2026-12-01). Until
// the package writes a body, a create function returns nullptr (PDFAppEditContentContext::execute refuses a null
// command) and no JSON type is registered.
//
// Common to the four commands: nodes of one container; a node inside of a text object, an Opaque node, a StateRun, a
// MarkedPoint and a node, which the content does not close, are refused with the texts of Transform / Group; a
// command over a read-only container is refused (PDFContentCommand). Every path a command is given has at most
// PDFContentShapes::MAXIMUM_JSON_SEGMENTS segments and finite coordinates, else the command is refused. The work
// of a command is the nodes it names and their subtrees, each once (the bounds of PDFContentCommand).
//
// =====================================================================================================================
// CONTRACT 6 (commands) - A NEW PATH AND THE GEOMETRY OF AN EDITED ONE
// =====================================================================================================================
//
// AddPath (JSON "add_path": "parent", "index", "path" (PDFContentShapes::writePathJson), and the appearance:
// "fillColor", "strokeColor" (PDFContentJson::writeColor; a missing key: no fill / no stroke), "evenOdd" (bool),
// "lineWidth", "dash" ([[lengths], phase]), "lineCap", "lineJoin", "miterLimit"):
//  - The path is given in the default space of the container of the parent. The new node is a Path with a new
//    identifier of the session (PDFContentEditSession::allocateNodeId), inserted at the index of the children of the
//    parent as they are before the command (-1 or beyond the append index: PDFContentContainer::getAppendIndex - the
//    topmost place, which is still read as content). The parent is a Root, a Group or a MarkedContent outside of a
//    text object (the checks of PDFContentPlaceCommand::checkParent, checkPlace).
//  - Its state is the state of its place (PDFContentCommandWork::getStateAt), as for every moved or new node; its
//    operations are none (isModified: it is written from Data::path and Data::paint). R-1: nothing around it
//    changes - everything it needs is in its wrap. The override of the new node:
//      transform   CTM(place)^-1 - inside of the wrap the matrix is the identity, so the coordinates and the line
//                  width are in the default space of the container (R-2 with the identity as the source matrix;
//                  refused, when CTM(place) cannot be inverted). The identity: no cm.
//      properties  always: LineWidth, LineCap, LineJoin, MiterLimit, DashPattern of the appearance; FillColor, when
//                  it fills; StrokeColor, when it strokes. And what must not be inherited from the place: AlphaFilling
//                  and AlphaStroking 1 and BlendMode Normal, each only when the state of the place differs from it;
//                  SoftMask None, when the place has a soft mask (R-6); OverprintFilling and OverprintStroking false
//                  (/op false /OP false of the same ExtGState), when the place has either on - ISO 32000-2, 8.6.7: with
//                  overprint and /OPM 1 a CMYK component 0 leaves the colorant below unchanged, so the chosen color
//                  would not be what is painted. Nothing else (the overprint mode /OPM - without overprint it has no
//                  effect -, a transfer function, rendering intent, flatness and the halftone family stay those of the
//                  place).
//    Written: "q [M cm] [/GSn gs] <colors> <w J j M d> <path> <painting operator> Q".
//    In the cell of an uncolored tiling pattern (PDFContentContainer::isColorIgnored) the path is made without its
//    two colors (ISO 32000-2, 8.7.3.3): the colors of the appearance say only, whether it is filled and stroked (fix
//    wave E4, decision 3; FX24a's request 3).
//  - The painting operator by the appearance: f / f* (fill), S (stroke), B / B* (both). A path with neither is
//    refused; an empty path is refused. Colors: device spaces only in this stage (DeviceGray, DeviceRGB, DeviceCMYK,
//    components 0 ... 1), as set_appearance; anything else is refused. Line width >= 0 and finite, miter limit >= 1,
//    cap and join 0 ... 2, a dash of at most 128 finite elements, not all zero (ISO 32000-2, 8.4.3).
//  - The box of the node (PDFContentNode::getBoundingBox) is the box of its path at the state of its place, as the
//    builder measures it (the path mapped by M x CTM(place) = the path itself: its box in the default space).
//  - The new node is the first added node of the change (PDFContentCommandWork::setAddedNodeAsObject): the views
//    select it, a script names it by "as".
//  - Tagged content: a path added inside of a tagged sequence belongs to it (its parent); added to the root of a
//    tagged page it is untagged (the fact notTagged of the tool). No layer.
//  - The Pen (zadani_gui.md 4.16; the frame -pen shows the path in the tree while it is drawn): AddPath takes an
//    open path of two points (m, l) - the smallest path of the Pen, added with its second click - and every further
//    click is an EditPath with the path extended by one segment. A path of one point (m alone) is refused: the first
//    click of the Pen is a state of the tool, no command.
//
// EditPath (JSON "edit_path": "id", "path" (optional), "clipRule" ("nonzero" / "evenodd", optional), "mergeKey"
// (optional)):
//  - \p path replaces Data::path of a Path node - also of a clipping path and of a path, which paints and clips. It
//    is given in the SPACE OF THE NODE (the coordinates Data::path has; the tool of the nodes maps the pointer by the
//    inverse of the matrix of the display state of the node). isModified = true; the box as resizePath sets it.
//    The painting operator stays, with one change: closeBeforePaint (s, b, b*) is cleared - the caller gives the path
//    as it is painted (the tool closes the last subpath by h, when it loads a path painted by s, b or b*; ISO
//    32000-2, 8.5.3.1: s = h S). The override, the states and the place of the node do not change; R-5 and R-6 need
//    nothing (nothing moves as a whole).
//  - \p clipRule sets W (false) or W* (true) of a path with a clip (a clipping path, a path, which paints and
//    clips); refused for a path without a clip. The card Clipping (Rule) calls it without a path.
//  - At least one of the two is given; a command, which sets what the node has, is refused as unchanged. An empty
//    path and a path of one point are refused (delete the node instead).
//  - Merge: with a following EditPath of the same node within the merge interval, when both have the same
//    \p mergeKey other than 0 (the steps of the fields X and Y of the card Node: one key per field and node of the
//    path). The key 0 never merges: a drag of a node is one command at its release, a click of the Pen is one undo
//    step per node.
//
// =====================================================================================================================
// CONTRACT 2 - CLIPPING (zadani_jadro.md 4.10; ISO 32000-2, 8.5.4 "Clipping path operators", 8.4.2 q / Q)
// =====================================================================================================================
//
// A clipping group of this file is a closed Group node (q ... Q, PDFContentContainer::isUnclosed false), whose first
// child, which is no StateRun, is a clipping path (a Path with PDFContentPathPaint::isClippingPath: W n or W* n), and
// none of whose other children changes the clipping path (PDFContentNode::hasClipEffect, PDFContentStateLeak::
// isClipChanged). getClippingPath answers it; the card Clipping and the commands use this one definition. (The tab
// Objects calls every group with a clipping child a Clipping group; a group, which is one there and none here, has
// no Release.) The written form of a group made here:
//      q                      the Group (a generated q; saveDepth 1)
//      <path> W n             its first child: the clipping path, W (nonzero winding number rule) or W* (even-odd
//                             rule), then n - "n ... to change the clipping path without painting" (8.5.3.1, 8.5.4)
//      <nodes>                the clipped nodes in their order
//      Q
// The clip ends with the Q of the group (8.4.2: Q restores the clipping path), so nothing outside of the group is
// clipped by it.
//
// MakeClippingGroup, two forms (JSON "make_clipping_group": "ids" = the clipped nodes; and "clip" = the identifier
// of the path, or "path" = a geometry with "evenOdd"):
//  (a) an existing path becomes the clip (the row Make Clipping Group of the context menu: the key object of the
//      selection is the clip, the other selected objects are clipped);
//  (b) a new shape is the clip (the tool Clipping Path): a path in the default space of the container with its rule.
//  - The clipped nodes: at least one; all children of ONE parent (a Root, a Group or a MarkedContent), as Group
//    ("Only objects of one parent can be grouped."); they need not be neighbors. In (a) the clip is a Path of the
//    same parent, which is none of them, paints or not, and has no clipping effect yet (a path, which clips already,
//    is refused: "The path is a clipping path already."). A text never becomes the clip here (its clip is the
//    rendering mode 4 - 7 of the text model, not this command).
//  - What moves, in which order (R-2, R-3; the rule of Group: zadani_jadro.md 4.4 "Group and MakeClippingGroup move
//    object nodes only"): the group is inserted at the place of the first clipped node in the order of the content
//    (PDFContentCommandWork::insertGroup with the state of that place); the clipped nodes are moved into it in their
//    order (PDFContentPlaceCommand::moveAndPlace: each gets the state of its new place and the difference to the
//    state it saw into its override, R-2; a node, which leaks, is wrapped there and leaves a residual state run at
//    its old place, R-3). The state runs between the clipped nodes stay where they are. So the clipped nodes are
//    painted as before, at the place of the first of them: an object, which lay between two of them and is not
//    clipped, is painted after them all now - the same change of the order Group makes.
//  - A clipped node, which itself changes the clipping path (a path with W, a text with the rendering mode 4 - 7, a
//    marked content holding one), is refused by the rule of Group: unless everything painted behind it in the parent
//    is clipped too, its clip would end at the Q of the new group for the content left outside.
//  - A node, which is not clipped (not named and not the clip of (a)) and changes the clipping path (hasClipEffect or
//    PDFContentStateLeak::isClipChanged: a clip set without q), and lies between the first and the last named node
//    (the clipped nodes and the clip of (a)) in the parent, is refused: the nodes behind it would be moved in front of
//    it into the group and lose its clip (zadani_jadro.md 4.4: a node the user did not touch sees the same state).
//    The same rule holds for Group (pdfcontentcommands.cpp).
//  - The clipping path is the first child of the group (index 0, in front of every moved node):
//      (a) the path node keeps its identifier. Its painting is remembered (Data::paintBeforeClip = its paint) and
//          its place among the clipped nodes (Data::paintBeforeClipNext = the clipped node painted right after it,
//          none when it was painted after all of them; Data::paintBeforeClipIndex = the number of the clipped nodes
//          painted before it), and it becomes n with W or W* - W*, when it filled by the even-odd rule (f*, B*, b*), else W; closeBeforePaint
//          is cleared (a clipping path is closed implicitly, 8.5.4); hasClipEffect = true. Then it is moved into
//          the group as every clipped node. Because a node with a clipping effect has no wrap, its override is not
//          written around it: the stream writer writes its path in place, mapped by the matrix of the override
//          (PDFContentStreamWriter), and ignores the properties - which stay in the override: its colors, line
//          width and the other differences R-2 baked are its appearance, kept for the release. Its leak says
//          isClipChanged (PDFContentCommandHelper::makeLeak).
//      (b) a new Path node (a new identifier of the session), isModified, hasClipEffect, paint n with W or W*,
//          no paintBeforeClip, the state of its place; its path is the given one mapped by CTM(place)^-1 (refused,
//          when it cannot be inverted) - a clipping path cannot have a wrap, so its coordinates are in the space of
//          the place. No override.
//    The box of the group is the box of its clipped nodes (not clipped by the path).
//  - The group is the first added node of the change (the views select it).
//  - Tags and layers: the clipped nodes do not leave their parent, so a sequence of the structure and a layer, which
//    is their parent, hold the group with them (as Group). Nothing of the structure model changes.
//
// ReleaseClipping (JSON "release_clipping_group": "id" = the group): the inverse as far as the order of the content
// allows.
//  - Refused for a node, which is no clipping group of this file (getClippingPath not valid), with the text of the
//    reason: no group, not closed, no clipping path as its first object, more clips inside.
//  - The clipping path: with paintBeforeClip it is a painted path again - paint = paintBeforeClip, the clip None,
//    hasClipEffect false, paintBeforeClip, paintBeforeClipIndex and paintBeforeClipNext cleared; it can have a wrap
//    again, so its override (kept since Make) is written around it: it is painted as it was, at the place it had
//    among the clipped nodes - right before paintBeforeClipNext, while that node is a child of the group (a clipped
//    node deleted or reordered inside of the group meanwhile does not put the path above a node it stood behind);
//    else behind paintBeforeClipIndex of the other children (behind all of them, when the group has fewer now) -, so
//    Make and then Release keep the order of painting. Without paintBeforeClip (a clipping path of the document, the
//    shape drawn by the tool) it is deleted (no residual run: a path does not leak).
//  - Then the group is dissolved as Ungroup dissolves a group (R-3): every child, which is no StateRun, moves in
//    front of the group in its order (the restored path at its place among them) with the difference of the states inside and outside (R-2,
//    PDFContentCommandWork::placeNode); the state runs of the group die with it; the group is erased.
//  - The moved children are the added / changed nodes the views select.
//
// A clip set without q (a clipping path, which is a child of the root or not the first object of its group: it holds
// to the end of its parent, 8.5.4): the tool may select it (View > Clipping paths), move and resize it (Transform,
// createResize: rewritten in place), edit its nodes and its rule (EditPath), delete it (Delete: the clip is gone,
// which is the point of the action) and reorder it by the rules of Reorder. It may not: release it (it is no group),
// take it as the clip of MakeClippingGroup, group it without everything behind it (Group refuses).
//
// Test rows (UnitTestsContentShapes; the written content compared as bytes, lines joined by a line feed):
//   addPathAtIdentity          an empty page, add_path "10 20 30 40 re" stroked black (DeviceGray 0), width 2:
//                              "q\n0 G\n2 w\n0 J\n0 j\n10 M\n[] 0 d\n10 20 30 40 re\nS\nQ" (the order of the operators
//                              of an override is the order of PDFContentStreamWriter: colors, then the line
//                              parameters in the order of the properties); the nodes before it are byte for byte.
//   addPathUnderMatrix         the content "0.5 0 0 0.5 0 0 cm" (no q) and add_path at the end: the wrap begins
//                              "q\n2 0 0 2 0 0 cm"; the line width written is the given one.
//   addPathResetsTransparency  the place has /GS1 gs with /ca 0.5: the wrap sets an ExtGState with exactly /ca 1.
//   addPathResetsOverprint     the place has /GS1 gs with /op true /OPM 1: the wrap sets an ExtGState with /OP false
//                              /op false; a place without overprint: no such ExtGState.
//   addPathRefusals            no fill and no stroke; an empty path; a color, which is no device color; a parent
//                              inside of a text; a singular matrix of the place.
//   addThenEditPath            add_path "0 0 m 10 0 l" then edit_path "0 0 m 10 0 l 10 10 l": one node, two undo
//                              steps, the written path has three operators.
//   editPathKeepsPaint         "0 0 m 10 0 l 10 10 l s" edited: written with "h" in the path and "S" (no "s").
//   editPathMergeKey           two edits with the key 7 within the interval are one step; with the key 0 two.
//   editPathClipRule           "0 0 10 10 re W n" with clipRule evenodd: "0 0 10 10 re\nW* n".
//   makeFromPath               "1 0 0 rg 0 0 100 100 re f 0 0 1 rg 10 10 30 30 re f", the second path the clip of
//                              the first: "q\n10 10 30 30 re\nW n\nq 1 0 0 rg\n0 0 100 100 re f\nQ\nQ"-like content:
//                              the group at the place of the first path, the clip first, the first path with its red
//                              baked (it stood in front of "0 0 1 rg"); the residual run "0 0 1 rg" stays for what
//                              follows. The clip node has paintBeforeClip (fill, nonzero) and blue in its override.
//   makeFromShape              the same page, an ellipse as a new clip over both paths, even-odd: "W* n".
//   makeNotNeighbors           A, B, C with A and C clipped: written order group(clip, A, C), B.
//   makeRefusals               nodes of two parents; a clipped path with W, whose clip would be lost; the clip among
//                              the clipped nodes; a clip, which clips already; a text as the clip.
//   releaseRestoresPaint       makeFromPath then release: the blue path is painted blue again (a wrap with
//                              "0 0 1 rg" or its place state) on top of the red one as before the make, no group,
//                              no W.
//   releaseKeepsOrder          the clip at the bottom, in the middle of nodes, which are not neighbors, and its place
//                              clamped, when the group lost a node: the order of painting as before the make.
//   makeUnselectedClip         an unselected clip set without q between the clipped nodes: refused.
//   releaseDeletesDrawnClip    makeFromShape then release: the ellipse is gone, the two paths as before the make.
//   releaseOfDocumentGroup     "q 0 0 50 50 re W n 1 0 0 rg 0 0 100 100 re f Q" released: "1 0 0 rg" is baked into
//                              the wrap of the path (R-2), no group, no clip.
//   releaseRefusals            a plain group; a group, whose clip is not its first object; a group with two clips.
//   everyCommandUndoRedo       apply, revert, apply of each command gives the same model and identifiers.
//   everyCommandJson           toJson then fromJson then execute on a fresh session gives the same written content.
// Mutations to name: W instead of W* for an even-odd path; the clip appended behind the clipped nodes; the paint
// not restored at the release; the bake of a clipped node left out; closeBeforePaint kept by EditPath.
//
// Threads: static, reentrant create functions; a command lives in the thread of its session.

/// The appearance of a new path (AddPath): what the card Fill and stroke shows for the next shape
struct PDFContentShapeAppearance
{
    std::optional<PDFContentColorValue> fillColor;      ///< A device color; no value: the path is not filled
    std::optional<PDFContentColorValue> strokeColor;    ///< A device color; no value: the path is not stroked
    bool isFillEvenOdd = false;                         ///< f* / B* instead of f / B
    PDFReal lineWidth = 1.0;                            ///< w (points of the default space of the container)
    PDFLineDashPattern dash;                            ///< d; the default: a solid line
    PDFInteger lineCap = 0;                             ///< J: 0 butt, 1 round, 2 projecting square
    PDFInteger lineJoin = 0;                            ///< j: 0 miter, 1 round, 2 bevel
    PDFReal miterLimit = 10.0;                          ///< M
};

/// The commands of the shapes and of the clipping (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentShapeCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentShapeCommands)

public:
    PDFContentShapeCommands() = delete;

    /// JSON keys of the operations of this file (besides "type", "id", "ids", "parent", "index")
    static constexpr const char* KEY_PATH = "path";
    static constexpr const char* KEY_CLIP = "clip";
    static constexpr const char* KEY_EVEN_ODD = "evenOdd";
    static constexpr const char* KEY_CLIP_RULE = "clipRule";
    static constexpr const char* KEY_MERGE_KEY = "mergeKey";
    static constexpr const char* KEY_FILL_COLOR = "fillColor";
    static constexpr const char* KEY_STROKE_COLOR = "strokeColor";
    static constexpr const char* KEY_LINE_WIDTH = "lineWidth";
    static constexpr const char* KEY_DASH = "dash";
    static constexpr const char* KEY_LINE_CAP = "lineCap";
    static constexpr const char* KEY_LINE_JOIN = "lineJoin";
    static constexpr const char* KEY_MITER_LIMIT = "miterLimit";

    /// AddPath, JSON "add_path" (contract 6)
    /// \param parent The parent of the new path
    /// \param index Index among the children of the parent as they are before the command, -1 = at the end
    /// \param path The path in the default space of the container of the parent
    /// \param appearance How it is painted
    static PDFContentCommandPointer createAddPath(PDFContentNodeReference parent, PDFInteger index, PDFContentPath path, PDFContentShapeAppearance appearance);

    /// EditPath, JSON "edit_path" (contract 6)
    /// \param node A Path node
    /// \param path The new path in the space of the node; no value: the path stays
    /// \param isClipEvenOdd The rule of the clip of the node (true: W*); no value: it stays
    /// \param mergeKey 0: never merged; else merged with the next EditPath of the node with the same key
    static PDFContentCommandPointer createEditPath(PDFContentNodeReference node, std::optional<PDFContentPath> path, std::optional<bool> isClipEvenOdd, quint64 mergeKey = 0);

    /// MakeClippingGroup, JSON "make_clipping_group", form (a) of contract 2: an existing path becomes the clip
    /// \param clip A Path node of the parent of the clipped nodes
    /// \param nodes The clipped nodes (children of one parent, distinct, without \p clip)
    static PDFContentCommandPointer createMakeClippingGroup(PDFContentNodeReference clip, std::vector<PDFContentNodeReference> nodes);

    /// MakeClippingGroup, form (b): a new shape is the clip
    /// \param path The clipping path in the default space of the container of the nodes
    /// \param isEvenOdd W* instead of W
    /// \param nodes The clipped nodes (children of one parent, distinct)
    static PDFContentCommandPointer createMakeClippingGroup(PDFContentPath path, bool isEvenOdd, std::vector<PDFContentNodeReference> nodes);

    /// ReleaseClipping, JSON "release_clipping_group" (contract 2)
    static PDFContentCommandPointer createReleaseClippingGroup(PDFContentNodeReference group);

    /// The clipping path of a clipping group of this file (the definition of contract 2): the first child of the
    /// Group, which is no StateRun. Not valid for every other node (no group, an unclosed one, no clipping path as
    /// its first object, another child, which changes the clipping path). One pass over the children of the node.
    /// Any thread (the container is immutable).
    static PDFContentNodeId getClippingPath(const PDFContentContainer& container, PDFContentNodeId groupId);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_SHAPES_H
