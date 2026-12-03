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

#ifndef PDFCONTENTCOMMANDS_PATHS_H
#define PDFCONTENTCOMMANDS_PATHS_H

#include "pdfcontentcommands.h"
#include "pdfcontentpathoperations.h"
#include "pdfglobal.h"

#include <QColor>
#include <QCoreApplication>

#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E3, package P34 (path operations). Plan: zadani_jadro.md 4.5 (the command PathOperation, JSON
// "path_operation"), 4.13, 4.4 (R-1, R-3). A command file of the core over pdfcontentcommandengine.h, as
// pdfcontentarrange.* and pdfcontentcommands_text.*.
//
// This header is public and installed: it must not include pdfcontentcommandengine.h (the .cpp does). The JSON type
// is registered by the static registration of the .cpp. The declarations and the comments are the contract of the
// package (the skeleton of the stage, 2026-12-01); the body is in pdfcontentcommands_paths.cpp.
//
// =====================================================================================================================
// CONTRACT 5 (command) - PATH OPERATION (JSON "path_operation": "operation", "id" = the key object, "ids" = the others)
// =====================================================================================================================
//
//  - The operands: the key object and at least one other object, all Path nodes of ONE container, distinct, each
//    painted (a fill, a stroke or both). Refused with a text: a node of another kind (a text is converted to paths
//    first), a clipping path and a path with a clip (PDFContentNode::hasClipEffect: its clip would be lost or kept by
//    guess), a node inside of a text, a node the content does not close, more than
//    PDFContentPathOperations::MAXIMUM_OPERANDS operands and what PDFContentPathOperations::compute refuses - among
//    it an operand, which encloses no area (PDFContentPathOperations::hasArea: a stroked line, the cross mark of the
//    tool), so no operand is deleted without a trace.
//  - The two paths are in different spaces: each is drawn under its own matrix E = (the matrix of its override) x
//    (the current transformation matrix of its state). The operation runs in the DEFAULT SPACE OF THE CONTAINER: each
//    operand is its path mapped by its own E (PDFContentPath::transformed(E); row vectors: p x E). A path, whose E is
//    not a regular matrix of finite numbers, is refused.
//  - The region of an operand (PDFContentPathOperations): a path, which fills, by its fill rule - even-odd for f*,
//    B*, b*, else nonzero; a path, which is only stroked (an outline only), by the area it encloses under the nonzero
//    winding number rule - the outline is NOT widened into an area by its line width; open subpaths are closed
//    implicitly, as filling closes them.
//  - The order of the operands for PDFContentPathOperations::compute: the order of the content (the object painted
//    first is the first operand). So Subtract takes the front objects away from the back one, whichever of them is
//    the key object (the frame -path-operations: "Subtract (front object from the back one)").
//  - The result is written in the space of the KEY OBJECT and has its appearance ("the result keeps the look of the
//    key object"): the key node stays the node it is - its identifier, its place in the order of the content, its
//    state, its override (colors, line width, dash, a pattern, transparency), its tag and its layer - and only its
//    geometry and its rule change: Data::path = the result mapped by E(key)^-1, isModified = true, the box as
//    PDFContentShapes::resizePath sets it; paint: stroke as before; fill as before with fillEvenOdd = the rule of
//    the result; closeBeforePaint cleared (the result is closed subpaths). A key object, which was only stroked,
//    stays only stroked: the outline of the result is stroked. R-1: nothing around the key node changes; R-5 and
//    R-6 need nothing (the pattern and the mask of the key object stay where they are).
//  - Every other operand is removed as Delete removes it (PDFContentCommandWork::removeNode: R-3 - a path does not
//    leak, so no residual run; the consistency of the structure of zadani_jadro.md 4.12: a sequence, which loses its
//    last content, loses its wrap and its place in the structure - the rules of the Delete command).
//  - The key node is the changed node the views keep selected; the removed nodes are told as removed.
//  - Refused as an error (not as unchanged): an empty result.
//  - One computation: PDFContentPathOperations::compute is called once, inside of apply, in the thread of the
//    session; no QPainterPath exists before or after it.
//  - Undo, redo and JSON as every model command; never merged.
//
// Test rows (UnitTestsContentPathOperations; the written content read back and compared as a region, see
// pdfcontentpathoperations.h; the operators around the path compared as bytes):
//   uniteKeepsKeyAppearance    "1 0 0 rg 0 0 10 10 re f 0 0 1 rg 5 5 10 10 re f", unite with the first path as the
//                              key: one path remains at the place of the first, filled red (its color operator
//                              "1 0 0 rg" still stands in front of it; "0 0 1 rg" stays as a state run), its region
//                              has the area 175; the second path is gone. With the second as the key: one blue path
//                              at the place of the second.
//   subtractByContentOrder     the same page, subtract: the region is the first square without the second (area 75)
//                              for either key object; the appearance and the place are those of the key.
//   differentSpaces            "q 2 0 0 2 0 0 cm 0 0 5 5 re f Q 5 5 10 10 re f" (the first square is (0, 0) - (10, 10)
//                              on the page), unite with the first as the key: the written path is in the space of
//                              the first (inside of its q ... cm ... Q, its coordinates half of the page's: the region
//                              mapped by [2 0 0 2 0 0] has the area 175).
//   underOverride              the key moved by Transform before: the result is written inside of its wrap.
//   strokedKey                 a key painted by S: the result is painted by S; an operand painted by S counts by
//                              its enclosed area.
//   evenOddOperand             an operand painted by f* counts by the even-odd rule.
//   resultRule                 the painting operator of the result is f* exactly when the region reports even-odd.
//   moreOperands               three squares united into one path.
//   refusals                   a text, an image, a clipping path, a path with W, nodes of two containers, one node
//                              only, an empty result, a stroked line as an operand: the model unchanged.
//   structureOfRemoved         the removed operand was the only content of a tagged sequence: the sequence leaves
//                              the structure as after Delete.
//   undoRedoJson               apply, revert, apply; toJson, fromJson, execute on a fresh session.
// Mutations to name: the operands not mapped by their matrices; the result written in the space of the container;
// the order of the operands by the key instead of by the content; the other operand kept; the stroke widened.

/// The command of the path operations (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentPathCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentPathCommands)

public:
    PDFContentPathCommands() = delete;

    /// JSON key of the operation (besides "type", "id", "ids")
    static constexpr const char* KEY_OPERATION = "operation";

    /// PathOperation, JSON "path_operation"
    /// \param operation The operation
    /// \param key The key object: the result takes its place and its appearance
    /// \param others The other operands (at least one; distinct, without \p key)
    static PDFContentCommandPointer createPathOperation(PDFContentPathOperations::Operation operation, PDFContentNodeReference key, std::vector<PDFContentNodeReference> others);
};

/// The color the eyedropper of the tool takes (zadani_gui.md 4.16, the row "eyedropper"; the GUI:
/// pdfappeditcontenttools_eyedropper.cpp): the color of the fill or of the stroke of an object as the command
/// SetAppearance sets it (PDFContentCommandFactory::createSetAppearance, the property FillColor / StrokeColor). The
/// command engine, which knows how the content set a color, is private to the core, so the GUI asks here.
///
/// Thread: static, reentrant; any thread (the container is immutable).
class PDF4QTLIBCORESHARED_EXPORT PDFContentEyedropper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentEyedropper)

public:
    PDFContentEyedropper() = delete;

    /// The most nodes the search for the first show of a text object visits (the children of a text object, its
    /// marked contents; a text object of more nodes gives the color of the first show found within the bound)
    static constexpr size_t MAXIMUM_VISITED_NODES = 100000;

    /// A color taken from an object (a plain value)
    struct PickedColor
    {
        PDFContentStateValue value;     ///< The color as SetAppearance sets it (PDFContentStateValue::Kind::Color)
        QByteArray family;              ///< The family of its color space: "DeviceGray", "DeviceRGB", "DeviceCMYK", "CalGray", "CalRGB", "Lab", "ICCBased", "Indexed", "Separation", "DeviceN", "Pattern"; empty, when it is not known
        QByteArray colorant;            ///< Separation: the name of its colorant ("PANTONE 286 C"); empty otherwise
        QColor displayColor;            ///< The color converted for the display (the converted color of the state; a device color of an override by ISO 32000-2, 10.4.2 without a profile); invalid for a pattern and for a color of an override in another space
        bool isPainted = false;         ///< The object paints this part: a path by its painting operator, a text by its rendering mode
    };

    /// The color of the fill (\p isStroking false) or of the stroke of an object: the color of its effective override
    /// (PDFContentContainer::getEffectiveOverride: a color the editor has set), else the color the content sets at
    /// the beginning of the object - its color space as the content names it (a device space, or the object of the
    /// color space of cs / CS) and its components, never converted (zadani_jadro.md 4.8); a pattern has its pattern
    /// object (PDFContentColorValue::isPattern) - the caller decides, whether it takes it. A text object gives the
    /// color of its first show (in the order of the content), whose rendering mode (of the override, else of the
    /// state) tells whether the text paints the part. The family of a color the editor has set in a space, which is
    /// no device space, is not known (empty).
    /// \param container The container of the object
    /// \param id The object: a Path, a TextObject or a TextShow
    /// \param isStroking The stroke color (else the fill color)
    /// \param errorText Translated reason, when there is no color
    /// \returns no value: an unknown node, a node of another kind, a text object without a show, a node without a
    ///          state, a color space, which is not known (the content did not set it and it is no device space)
    static std::optional<PickedColor> getPaintColor(const PDFContentContainer& container, PDFContentNodeId id, bool isStroking, QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_PATHS_H
