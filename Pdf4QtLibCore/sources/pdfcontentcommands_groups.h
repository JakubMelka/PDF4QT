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

#ifndef PDFCONTENTCOMMANDS_GROUPS_H
#define PDFCONTENTCOMMANDS_GROUPS_H

#include "pdfcontentcolor.h"
#include "pdfcontentcommands.h"
#include "pdfcontentgroups.h"
#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfshadingwriter.h"

#include <QCoreApplication>
#include <QString>

#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading). Plan: zadani_jadro.md 4.5 (the commands
// MakeFormUnique, SetPatternFill, EditShading, and the two commands of the transparency groups), 4.8 - 4.10; zadani.md
// KE.27, QE.16. A command file of the core over pdfcontentcommandengine.h.
//
// This header is public and installed: it must not include pdfcontentcommandengine.h (the .cpp does). The JSON types
// are registered by the static registration of the .cpp. The declarations and the comments are the contract of the
// package; the bodies are in pdfcontentcommands_groups.cpp.
//
// The contracts of MakeFormUnique (8), SetTransparencyGroup and MakeTransparencyGroup (9) are in pdfcontentgroups.h,
// the model and the writer of a shading (10) in pdfshadingwriter.h. Here: the two commands of the patterns.
//
// =====================================================================================================================
// CONTRACT 10 (command) - EDIT SHADING (JSON "edit_shading": "id", "stroke", "shading")
// =====================================================================================================================
//
//  - In: one node - a Path or a TextObject, whose fill (or stroke: isStroking) is a shading pattern, or a Shading node
//    (the operator sh) - and the new model (PDFContentShadingModel, checked by PDFShadingWriter::check).
//  - The command NEVER changes an object of the document: the edited shading becomes a NEW object of the session, of
//    this one node.
//      a pattern fill / stroke: a new pattern object (PDFShadingWriter::writePattern: the new shading dictionary
//        inside, the /Matrix and the /ExtGState of the old pattern) and the override of the node with FillColor /
//        StrokeColor = the pattern color of the new object (PDFContentColorValue: patternObject = the provisional
//        reference; written as "/Pattern cs /<name> scn" - contract 11);
//      a Shading node: a new shading object (PDFShadingWriter::write) and the node naming it (the node modified; the
//        stream writer writes "/<name> sh" with a name of the /Shading resources of the container).
//    Every other object, which used the old pattern or shading - on this page or elsewhere -, keeps the old one,
//    unchanged. So the card Shading never says "used by N objects" and asks nothing: the first edit gives the object
//    its own shading (as a move gives it its own pattern by R-5 since stage E0).
//  - A change of the color space (the combo Color space of the card) is this command with a model, whose space is the
//    new one and whose stop colors were converted by PDFContentColorConverter::convert (the intent: the rendering
//    intent of the node) - the GUI prepares the model; the targets are those of the converter (the device spaces,
//    CalGray, CalRGB and ICCBased spaces of the document). One step of undo.
//  - Refused with a text: a node without a shading ("The object has no shading."); a shading of another type than 2
//    and 3, or one, which cannot be read ("Only axial and radial shadings can be edited."); what
//    PDFShadingWriter::check refuses; a node of the cell of an uncolored tiling pattern (ISO 32000-2, 8.7.3.3: no
//    shading there - "A shading cannot be used inside of the cell of an uncolored pattern."); a read-only container.
//    Refused as unchanged, when the model equals the model read from the current shading of the node (the stops
//    within 1e-9).
//  - Merged with the EditShading before it of the same node and paint within the merge time, when both have the
//    SAME merge key other than 0 - the rule of EditPath ("mergeKey" of the JSON, optional; one key per drag of one
//    handle or per field of the card): a command without a key is never merged, so two clicks of the card, or a
//    stop moved and then a stop added, are two steps of undo. The merged command names the last new object, and the
//    object of the command merged away is dropped (PDFContentEditSession::removeNewObject - as the pattern copies
//    of a move by the arrow keys).
//  - Undo: the difference of the container; the new objects by PDFContentCommand::getNewObjects. Text: "Edit Shading".
//  - JSON: "shading" = { "type": "axial" | "radial", "coords": [ numbers ], "extend": [ bool, bool ], "space": as in
//    set_color (pdfcontentcommands_color.h; with "spaceOf"), "stops": [ { "offset": n, "color": [ numbers ],
//    "exponent": n } ] }. "space" is OPTIONAL: without it the shading keeps the color space it has, and toJson writes
//    it only for a command, which changes the space - the space of a shading is a value of the shading dictionary
//    (8.7.4.3) and need not be a resource of any content, so a script could not name it; a changed space is one of
//    PDFContentColorConverter (a device space, or a space of the /ColorSpace resources).
//  - Added by the implementation: a Shading node (the operator sh) names its new object by a NEW entry of the
//    /Shading resources of the container at once (a node carries the name of its shading, not its object); the entry
//    of an earlier edit of the same node stays in the resources (as the old /XObject entry after ReplaceImage and
//    MakeFormUnique), so a merge of such commands is one step of undo, but drops no object. A path or a text, whose
//    paint is not a shading pattern (also a tiling pattern), has no shading.
//
// Test rows (UnitTestsContentGroups):
//   editPatternNewObject    two paths filled with the same pattern 9 0 R (an axial shading); the end point of the
//                           first is moved: the first path names a new object (a provisional reference) with the new
//                           /Coords and the old /Matrix; the second path and 9 0 obj are unchanged; the written
//                           document has both patterns.
//   editOperatorNewObject   "/Sh0 sh" twice on a page; the first is edited: "/Sh1 sh /Sh0 sh" with /Sh1 the new
//                           shading; /Sh0 unchanged.
//   editStops               a stop added at 0.5: the function is the type 3 of the row writeThreeStops.
//   editSampledFirstChange  a shading with a type 4 function: before the command the document object is the
//                           original; after it the node names a shading with a type 3 function of 15 pieces.
//   editSpace               DeviceGray stops 0 and 1 changed to DeviceRGB (the generic color management): the stops
//                           are 0 0 0 and 1 1 1, /ColorSpace /DeviceRGB.
//   editMerged              three commands of one drag: one undo step; the session has one new object of them left.
//   editRefusals            a path with a plain color; a mesh shading; equal end points; a path of an uncolored cell:
//                           the model unchanged, the texts.
//   editUnchanged           the model read from the node given back: refused as unchanged.
//   editUndoRedoJson        apply, revert, apply; toJson, fromJson, execute on a fresh session.
//
// =====================================================================================================================
// CONTRACT 11 - TILING PATTERNS AND SET PATTERN FILL (JSON "set_pattern_fill": "ids", "stroke", "pattern" | "new",
// "base")
// =====================================================================================================================
//
//  - In: nodes (Path and TextObject leaves, as SetColor takes them); the paint (the fill, or the stroke); and ONE of:
//    an existing pattern of the document (a reference - a tiling pattern or a shading pattern), or a new shading
//    (axial or radial; PDFShadingWriter::createNew per node from its own box and fill color). No new TILING pattern
//    is made in this stage (zadani.md QE.16).
//  - The patterns to choose from (the choice behind "Pattern..." of a paint row; PDFContentPatterns::list): the
//    /Pattern entries of the resources of the LOADED containers, each object once (by its reference), in the order of
//    the container keys and of the resource names, at most MAXIMUM_LISTED_PATTERNS; then the two rows of the new
//    shadings. No walk over the document (the rule of the color spaces, pdfcontentcolor.h).
//  - Written (ISO 32000-2, 8.7.3.2, 8.7.3.3, 8.6.6.2):
//      a colored tiling pattern (/PaintType 1) and a shading pattern (/PatternType 2):
//          "/Pattern cs /<name> scn" (stroking: CS, SCN) - PDFContentColorValue with no color space object, no
//          components and patternObject = the reference; <name> a name of the /Pattern resources of the container
//          (PDFContentResources::addObject(Pattern, "P", reference): the existing name, else a new one).
//      an UNCOLORED tiling pattern (/PaintType 2): it needs the space [/Pattern <base>] and the components of the base
//          color: "/<cs> cs c1 ... cn /<name> scn". The space is the DIRECT ARRAY [/Pattern <base>] added to the
//          /ColorSpace resources of the container (PDFContentResources::addObject(ColorSpace, "CS", the array): an
//          equal entry is reused) - <base> the name of a device space or the object of a space of the document by
//          reference. This direct two-item array in a resource dictionary is the ONE exception to "the editor creates
//          no color space object" (pdfcontentcolor.h): no indirect object is created, and the base space is still used
//          by reference. PDFContentColorValue: colorSpaceObject = the array, components = the base color,
//          patternObject = the reference.
//          The base color: the parameter "base" (a PDFContentColor; not a Pattern); without it the plain color the
//          paint of the node has now (its space as the base), and DeviceGray 0, when the paint is a pattern or has no
//          readable color. It is checked by PDFContentColorSpaces::check.
//  - The pattern is used BY REFERENCE, in the space it has: its /Matrix maps the pattern space to the default space
//    of the container of the node (ISO 32000-2, 8.7.2), whichever container it was listed from - the tiles do not
//    follow the object, they are anchored to the page (or to the form); a later move of the object copies the pattern
//    by R-5 as for every pattern. No copy is made by this command.
//  - A new shading: one new pattern object of the session per node (PDFShadingWriter::writePattern of
//    PDFShadingWriter::write of createNew).
//  - The paint switch: a fill pattern for a path, which is not filled, switches the fill on (PDFContentPaintSwitches,
//    as the check box of the card would) - choosing a pattern, which then shows nothing, would look like a failure.
//  - Refused with a text: a pattern, which is none ("The object is not a pattern."); a base color for a colored
//    pattern is ignored, not refused; a node of the cell of an uncolored tiling pattern ("A pattern cannot be used
//    inside of the cell of an uncolored pattern."); a pattern, whose own cell contains the node (the cell would paint
//    itself: "A pattern cannot be used inside of its own cell."); nodes, which are no Path and no TextObject, are
//    skipped, and the command is refused, when nothing is left; refused as unchanged, when every node has that
//    pattern (and base color) already.
//  - Undo, JSON as every model command; "pattern" names a pattern as a color space is named in set_color: "/<resource
//    name>" of the original /Pattern resources of the container of the first node, or of "patternOf": "<node id>".
//
// The cell of a tiling pattern (Edit Pattern Cell; since stage E0 the cell is a container of its own -
// PDFContentContainerKey::createPatternCell(reference) - with /BBox as its box, its own /Resources, and
// PDFContentContainer::isColorIgnored for /PaintType 2):
//  - its space is the pattern space: the default space of the container, which uses it, times /Matrix (the isolation
//    maps it by that matrix; /XStep and /YStep are shown by the card and not edited in this stage; the canvas shows
//    ONE cell);
//  - it is SHARED by every object, which uses the pattern: the card Tiling pattern says "Used by N objects"
//    (PDFContentSharedContent::getUses, contract 8) and the isolation bar shows the tag of the shared content;
//  - a pattern, which is a new object of the session (a copy made by R-5 after a move), has a read-only cell until
//    the changes are applied (contract 8): Edit Pattern Cell enters it, the content is shown and cannot be changed;
//  - inside of an UNCOLORED cell (ISO 32000-2, 8.7.3.3: the content stream shall not set a color - no color
//    operators, no images other than stencil masks, no shadings) every command, whose result sets a color there,
//    is refused by the ONE check of the engine (PDFContentCommandWork::checkUncoloredCells: set_appearance with a
//    color, set_color, convert_color, add_image, a paste of content with a color, ...) with its one text, "The
//    cell of an uncolored pattern takes its color from the object that uses it; a color cannot be set inside of
//    it."; SetPatternFill and EditShading refuse earlier with their more specific texts (above). A NEW PATH
//    (add_path: the shapes, the pen) is made there WITHOUT color operators (the decision 3 of the fix wave of E4;
//    PDFContentAddPathCommand::compute drops the two colors of its override): the colors of its appearance say
//    only, whether it is filled and stroked, and the path takes the color of the object, which uses the pattern.
//  - the identifier of a node of a cell in a script: "p3:57#fill/12" - the page, the path of form uses down to the
//    node, which uses the pattern, "#fill" or "#stroke", then the node of the cell (a cell inside of a cell repeats
//    it). The form is fixed here; it is implemented with the list of stage E6 (no reader of a script names a cell
//    before): until then PDFContentJson::writeNodeId gives no identifier for a node of a cell, and a command inside
//    of a cell works through the session and the snapshot only.
//
// Test rows (UnitTestsContentGroups):
//   patternColored          "0 0 10 10 re f", a colored tiling pattern 9 0 R of the page resources (/P0): "q /Pattern
//                           cs /P0 scn 0 0 10 10 re f Q"; the resources have one /Pattern entry.
//   patternShading          a shading pattern: the same form.
//   patternStroke           "0 0 10 10 re S", isStroking: "/Pattern CS /P0 SCN".
//   patternUncolored        an uncolored pattern 10 0 R, the path filled with "1 0 0 rg" before: "q /CS0 cs 1 0 0 /P1
//                           scn 0 0 10 10 re f Q" with /ColorSpace << /CS0 [/Pattern /DeviceRGB] >> (a direct array;
//                           the document has no new object); with "base" = an ICCBased color of 8 0 R: /CS0 [/Pattern
//                           8 0 R].
//   patternUncoloredDefault the path filled with a pattern before: the base is DeviceGray 0: "/CS0 cs 0 /P1 scn" with
//                           [/Pattern /DeviceGray].
//   patternSpaceReused      two paths with the same uncolored pattern and base space: one /ColorSpace entry.
//   patternOtherContainer   a pattern listed from page 1 for a path of page 2: /Pattern of page 2 has the same
//                           reference; no new object.
//   patternSwitchesFillOn   "0 0 10 10 re S" (not filled), a fill pattern: the path is painted by B.
//   patternNewAxial         "new": "axial": pdfshadingwriter.h, the row newAxial, per node.
//   patternListed           the list of a session with two loaded pages, which share one pattern and have one each:
//                           three patterns, the shared one once; a page not loaded adds nothing.
//   patternRefusals         a reference, which is no pattern; a node of an uncolored cell; a node of the own cell of
//                           the pattern; an image alone: the texts, the model unchanged.
//   patternMovedAfter       the path moved by (10, 0) after the command: its pattern is a copy with /Matrix moved by
//                           (10, 0) (R-5 of E0, unchanged), the original object is unchanged.
//   patternCellShared       two paths use one pattern; a path of its cell is deleted: both paths show the changed
//                           cell; getUses is 2, exact.
//   patternCellReadOnlyCopy the cell of a pattern copied by a move is read-only until the write.
//   patternUndoRedoJson     apply, revert, apply; toJson, fromJson, execute on a fresh session.
// Mutations to name: the base space written as a new indirect object; the components of the base left out; "/Pattern
// cs" written for an uncolored pattern; the pattern copied at the command; the fill not switched on; the list read
// from the document; EditShading changing the shared object.

/// A pattern of PDFContentPatterns::list
struct PDFContentPatternInfo
{
    enum class Kind
    {
        ColoredTiling,      ///< /PatternType 1 /PaintType 1
        UncoloredTiling,    ///< /PatternType 1 /PaintType 2
        Shading             ///< /PatternType 2
    };

    PDFObject object;                           ///< The pattern as it is in the resources (a reference; a direct dictionary for a shading pattern written so)
    Kind kind = Kind::Shading;
    PDFContentContainerKey container;           ///< The first loaded container, whose resources name it
    QByteArray resourceName;                    ///< Its name there
    int shadingType = 0;                        ///< Shading: /ShadingType
};

/// The patterns of the document for the editor (contract 11). Static; the thread of the session.
class PDF4QTLIBCORESHARED_EXPORT PDFContentPatterns
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentPatterns)

public:
    PDFContentPatterns() = delete;

    /// The most patterns list returns
    static constexpr size_t MAXIMUM_LISTED_PATTERNS = 256;

    /// The patterns of the loaded containers (contract 11, "The patterns to choose from")
    /// \param session The session
    /// \param isTruncated Set, when more patterns exist than the bound (may be nullptr)
    static std::vector<PDFContentPatternInfo> list(const PDFContentEditSession* session, bool* isTruncated);

    /// Describes a pattern object; no value for an object, which is no pattern
    static std::optional<PDFContentPatternInfo> describe(const PDFContentEditSession* session, const PDFObject& pattern);

    /// The pattern of the fill or of the stroke of a node (of its effective override, else of the content); a null
    /// object for a node without one
    static PDFObject getPatternOfNode(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node, bool isStroking);
};

/// The commands of the forms, the transparency groups, the patterns and the shadings (see the head of this file and
/// pdfcontentgroups.h)
class PDF4QTLIBCORESHARED_EXPORT PDFContentGroupCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentGroupCommands)

public:
    PDFContentGroupCommands() = delete;

    /// JSON keys (besides "type", "id" and "ids")
    static constexpr const char* KEY_STROKE = "stroke";
    static constexpr const char* KEY_SHADING = "shading";
    static constexpr const char* KEY_PATTERN = "pattern";
    static constexpr const char* KEY_PATTERN_OF = "patternOf";
    static constexpr const char* KEY_NEW = "new";
    static constexpr const char* KEY_BASE = "base";
    static constexpr const char* KEY_ISOLATED = "isolated";
    static constexpr const char* KEY_KNOCKOUT = "knockout";
    static constexpr const char* KEY_SPACE = "space";
    static constexpr const char* KEY_MERGE_KEY = "mergeKey";

    /// The kind of a new shading of SetPatternFill
    enum class NewShading
    {
        Axial,
        Radial
    };

    /// MakeFormUnique, JSON "make_form_unique" (pdfcontentgroups.h, contract 8)
    static PDFContentCommandPointer createMakeFormUnique(PDFContentNodeReference use);

    /// SetTransparencyGroup, JSON "set_transparency_group" (pdfcontentgroups.h, contract 9)
    /// \param use The use of the form, which is a transparency group
    /// \param isIsolated /I (no value: left)
    /// \param isKnockout /K (no value: left)
    /// \param space /CS: no value - left; a space, which is not valid (a default PDFContentColorSpace) - none
    static PDFContentCommandPointer createSetTransparencyGroup(PDFContentNodeReference use, std::optional<bool> isIsolated, std::optional<bool> isKnockout, std::optional<PDFContentColorSpace> space);

    /// MakeTransparencyGroup, JSON "make_transparency_group" (pdfcontentgroups.h, contract 9)
    static PDFContentCommandPointer createMakeTransparencyGroup(std::vector<PDFContentNodeReference> nodes);

    /// SetPatternFill with an existing pattern, JSON "set_pattern_fill" (contract 11)
    /// \param nodes The nodes
    /// \param isStroking The stroke (else the fill)
    /// \param pattern The pattern (a reference)
    /// \param base The base color of an uncolored pattern (no value: by the contract)
    static PDFContentCommandPointer createSetPatternFill(std::vector<PDFContentNodeReference> nodes, bool isStroking, PDFObjectReference pattern, std::optional<PDFContentColor> base);

    /// SetPatternFill with a new shading per node, JSON "set_pattern_fill" with "new" (contract 11)
    static PDFContentCommandPointer createSetNewShadingFill(std::vector<PDFContentNodeReference> nodes, bool isStroking, NewShading kind);

    /// EditShading, JSON "edit_shading" (contract 10, command)
    /// \param node A Path or a TextObject with a shading pattern, or a Shading node
    /// \param isStroking The pattern of the stroke (else of the fill); not used for a Shading node
    /// \param model The new model
    /// \param mergeKey 0: never merged; else merged with the next EditShading of the same node and paint with the
    ///        same key (as PDFContentShapeCommands::createEditPath)
    static PDFContentCommandPointer createEditShading(PDFContentNodeReference node, bool isStroking, PDFContentShadingModel model, quint64 mergeKey = 0);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_GROUPS_H
