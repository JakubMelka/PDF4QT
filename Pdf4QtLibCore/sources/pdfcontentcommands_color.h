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

#ifndef PDFCONTENTCOMMANDS_COLOR_H
#define PDFCONTENTCOMMANDS_COLOR_H

#include "pdfcontentcolor.h"
#include "pdfcontentcommands.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>

#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E4, package P41 (colors and print). Plan: zadani_jadro.md 4.5 (the commands SetColor - an
// extension of SetAppearance -, ConvertColor, SetProduction), 4.8, 4.4 (R-1, R-4); zadani.md KE.11. A command file of
// the core over pdfcontentcommandengine.h, as pdfcontentcommands_paths.*.
//
// This header is public and installed: it must not include pdfcontentcommandengine.h (the .cpp does). The JSON types
// are registered by the static registration of the .cpp. The declarations and the comments are the contract of the
// package; the bodies are in pdfcontentcommands_color.cpp.
//
// All three commands are model commands over PDFContentCommandWork::setProperties (the engine of E0): the change is
// an override of the node (R-1), which the stream writer writes inside of a wrap "q ... Q" around the node
// (PDFContentStreamWriter: appendOverride) - so the state of every neighbor is what it was, and nothing has to be
// "closed" after the node by the command. Undo, redo and the JSON form as every model command; two commands of the
// same kind over the same nodes within the merge time of the undo stack are merged (a dragged value), as
// set_appearance is. The command set_appearance of E0 (PDFContentCommandFactory::createSetAppearance) is NOT changed:
// it still takes the device spaces only.
//
// =====================================================================================================================
// CONTRACT 1 (command) - SET COLOR (JSON "set_color")
// =====================================================================================================================
//
//  - In: nodes (distinct, of loaded containers, which are not read-only), a fill color and / or a stroke color
//    (PDFContentColor; at least one). Each color is checked and clamped by PDFContentColorSpaces::check.
//  - The nodes: as set_appearance takes them (setProperties with isAppearance = true): Path and TextObject leaves; of
//    a Group, a marked content or a clipping group its leaves; a node of another kind in the selection (an image,
//    a shading, a use of a form) is skipped, and the command is refused, when it colors nothing.
//  - Out: the override of each node gets FillColor / StrokeColor = PDFContentColor::toValue(). The paint switches are
//    not touched (a stroke color for a path, which is not stroked, is set and shows after the stroke is switched on).
//  - Written: pdfcontentcolor.h, contract 1 (g / rg / k; "/<name> cs ... scn"); the color space by reference in the
//    resources of the container of the node.
//  - Refused with a text: a pattern as the color ("A pattern is set by the command Set Pattern Fill."); a color of
//    a space, which is not valid; a node of the cell of an uncolored tiling pattern (PDFContentContainer::
//    isColorIgnored) - by the ONE check of the engine (PDFContentCommandWork::checkUncoloredCells) with its ONE
//    text, "The cell of an uncolored pattern takes its color from the object that uses it; a color cannot be set
//    inside of it."; this command has no check and no text of its own for it; a Separation of the colorant /None is
//    NOT refused (it paints nothing - the card says so); what setProperties refuses (a read-only container, an
//    Opaque node, an unknown node, a limit);
//    every node has the color already -> refused as unchanged (PDFContentCommand::isRefusedAsUnchanged).
//  - JSON: { "type": "set_color", "ids": [ ... ], "fill": <color>, "stroke": <color> } with <color> =
//    { "space": "DeviceGray" | "DeviceRGB" | "DeviceCMYK" | "/<resource name>", "spaceOf": "<node id>",
//    "components": [ numbers ] }. "/<resource name>" is a name of the /ColorSpace resources as they were read from the
//    document (never a name the editor allocated: it is not stable) of the container of "spaceOf" - a node id of
//    PDFContentJson -, or, without "spaceOf", of the container of the first node of "ids". toJson writes the name, under
//    which the object of the space is in the original resources of the container of the first node; when it is in none,
//    it looks for a loaded container, which has it, and writes its first node as "spaceOf"; a space, which no original
//    resource names (cannot happen for a space of PDFContentColorSpaces::list), makes toJson write "space": null and
//    fromJson refuse it. The values are read and written by the ONE reader and
//    writer of a color with its space, PDFContentJson::readSpaceColor / writeSpaceColor / readColorSpace /
//    writeColorSpace / getColorSpaceName ("base" of set_pattern_fill and "space" of edit_shading use the same;
//    PDFContentJson::readColor stays device only).
//  - Bounds: the nodes by PDFContentCommand::MAXIMUM_NODES_OF_COMMAND; the components by
//    PDFContentColorSpace::MAXIMUM_COMPONENTS.
//
// Test rows (UnitTestsContentColor; the bytes of the written content compared token by token):
//   setColorDevice          "0 0 10 10 re f", set_color fill DeviceCMYK (0.1, 0.2, 0.3, 0.4): the page content is
//                           "q 0.1 0.2 0.3 0.4 k 0 0 10 10 re f Q" and the resources are unchanged.
//   setColorIcc             the page has /ColorSpace << /CS0 8 0 R >> (ICCBased, /N 3); fill "/CS0" (0.25, 0.5, 0.75):
//                           "q /CS0 cs 0.25 0.5 0.75 scn 0 0 10 10 re f Q"; the resources still have exactly one
//                           /ColorSpace entry.
//   setColorStroke          "0 0 10 10 re S", stroke of the same space: "/CS0 CS 0.25 0.5 0.75 SCN".
//   setColorSeparation      [/Separation /Spot /DeviceCMYK f] with the tint 0.5: "/CS1 cs 0.5 scn".
//   setColorLab             Lab with the default /Range, (50, -20, 30): "/CS2 cs 50 -20 30 scn"; (150, 0, 0) is
//                           written as "100 0 0".
//   setColorIndexed         an object already in [/Indexed /DeviceRGB 3 ...]: the index 2.4 is written as "2".
//   setColorOtherContainer  pdfcontentcolor.h, the row writtenByReference.
//   setColorText            "BT /F1 12 Tf (A) Tj ET": the wrap stands around BT ... ET.
//   setColorSkips           a path and an image selected: the path is colored, the image is unchanged; an image alone:
//                           refused.
//   setColorRefusals        a pattern value; a node of an uncolored pattern cell (set_color and convert_color: the
//                           text of the engine); two components for an ICCBased space of /N 3: the model unchanged,
//                           the texts above.
//   setColorUnchanged       the same color twice: the second command isRefusedAsUnchanged.
//   setColorUndoRedoJson    apply, revert, apply; toJson, fromJson, execute on a fresh session gives the same content.
//   setColorJsonSpaceOf     a path of a form, which inherits its resources from the page, colored with a space of the
//                           page: toJson has "spaceOf", fromJson on a fresh session writes the same content.
// Mutations to name: the space written as a device operator; the stroke color set for the fill; the uncolored cell not
// refused; the components not clamped; set_appearance accepting a space with an object.
//
// =====================================================================================================================
// CONTRACT 2 - CONVERT COLOR (JSON "convert_color")
// =====================================================================================================================
//
//  - In: nodes; the target space (PDFContentColorConverter::isTarget: DeviceGray, DeviceRGB, DeviceCMYK, or an
//    ICCBased space of PDFContentColorSpaces::list with a profile of gray, RGB or CMYK data; a CalGray or CalRGB space
//    is a blending space, but no target of this command - see the refusals); which paints (fill, stroke or both).
//  - The nodes: as SetColor takes them. For each node and each asked paint: the color of the node - of its effective
//    override, else the color the content sets at its beginning (as PDFContentEyedropper::getPaintColor reads it; a
//    text object: the color of its first show) - is converted from ITS OWN space into the target, with the rendering
//    intent of that node (its override, else its state). A selection of more objects in more spaces is converted
//    object by object; nothing is converted through a common intermediate space.
//  - Left alone, not an error: a paint, which is in the target space already (PDFContentColorSpace::isEqual); a paint
//    with a pattern (a tiling pattern or a shading: its colors are converted by the cards of package P43 - the base
//    color of an uncolored pattern is left too); a node without that paint in the content (a path, which is only
//    filled, has no stroke color to convert: its stroke color stays what the state has); a node, whose color space
//    cannot be read.
//  - A TEXT OF MORE COLORS (fix wave E4, decision 2): a text object, whose shows have more than one color of an asked
//    paint (ISO 32000-2, 8.6.8: a color operator inside of BT ... ET sets the color of the shows behind it; "more than
//    one" is judged over the shows, which paint that part by their rendering mode, 9.3.6, Table 104; a text, where it
//    cannot be told - a show, whose color cannot be read, more than PDFContentEyedropper::MAXIMUM_VISITED_NODES
//    nodes -, counts as one of more colors), is converted SHOW BY SHOW: PDFContentTextCommands::rewriteRunColors
//    rewrites the text object canonically (the text writer of stage E2) and every run, which paints an asked paint,
//    gets the conversion of ITS OWN color, from its own space with its own intent. A run of a pattern, of a color,
//    which cannot be read, and in the target space already keeps its color; a run, which does not paint the part
//    (Tr 3, 7; a stroke-only run for the fill), too. Nothing else of the text changes: the positions of the shows
//    (no layout), the spacings, the rendering modes (a clipping text is rewritten in place, R-1), the marked content
//    inside (MCIDs, layer wrappers); behind the last show the colors are set back to what the original text left
//    behind (R-3; 9.3.8: "changes made to graphics state parameters within the text object shall persist beyond the
//    end of the text object"), so the content behind the text keeps its color. The text counts as ONE converted
//    paint per asked paint (the method of its first converted run, the color management first). A text of one color
//    is converted as a whole as before (its wrap suppresses the operators inside, R-1).
//      What truly cannot be converted show by show: a text, which the model cannot rewrite (PDFContentTextModel::
//    isEditable false - a show without a font, an unknown operator inside, a glyph without a width, a vertical font,
//    a right-to-left glyph, a read-only or unclosed container). It is left alone and counted by
//    PDFContentColorConversionResult::keptTextCount.
//  - A TEXT OF A TYPE 3 FONT, WHOSE GLYPHS SET THEIR OWN COLORS (R25-7; ISO 32000-2, 9.6.4, Table 111: a glyph
//    described with d0 "specifies both its shape and its colour"; with d1 its color operators are ignored, 8.6.8): a
//    text object, a show of which shows a d0 glyph, whose description sets a color (g, G, rg, RG, k, K, cs, CS, sc,
//    SC, scn, SCN) or paints content with colors of its own (Do, sh, an inline image) - or which cannot be read -,
//    keeps its look whatever the color of the text is: it is left alone (one or more colors, both paints) and counted
//    by keptTextCount, never as converted. A d0 glyph without these operators paints with the color it inherits, so
//    its text is converted as any other.
//    The command is refused ("None of the selected objects has a color, which can be converted."; the refusal of the
//    first kept text - "A text of several colors cannot be converted, because it cannot be edited. %1" with the reason
//    of the model, or "A text of a Type 3 font, whose glyphs set their own colors, cannot be converted." -, when such a
//    text was among them), when it converts nothing, and refused as unchanged, when every paint is in the target space
//    already.
//  - Refused with a text: a target, which is no target - Indexed ("A color cannot be converted into an indexed color
//    space."), Lab, Separation, DeviceN, Pattern, an ICCBased space of another profile ("A color cannot be converted
//    into this color space."), CalGray, CalRGB ("A color cannot be converted into a CalGray or CalRGB color space.":
//    the old core reads no gamma and no matrix of a target - SECURITY_TODO.md item 89); an ICCBased target while the
//    color management of the session is off ("The color management is off: a color cannot be converted into an ICC
//    profile."); a refusal of the rewrite of a text of more colors (the text of the text writer); a node of the cell
//    of an uncolored pattern (as SetColor: the check and the text of the engine).
//  - Choosing a spot color of the menu is NOT a conversion: it is set_color with PDFContentColor::createInitial (the
//    tint 1.00). Choosing a row of the groups "Device" and "Profiles in the document" is this command.
//  - Out / written: as SetColor with the converted color.
//  - The notice of the card ("convert-color", since E1) stays the GUI's; the command returns the number of the
//    converted paints by getConvertedCount of its text ("Convert Color of 3 Objects"), and by getConversionResult WHO
//    converted them: the color management of the session (with the profiles of its call: an ICC profile of the
//    document by its description, a device space by its kind and the name of its device profile, PDFCMS::
//    getDeviceProfileName) or the formulas of ISO 32000-2, 10.4.2 of step 4 below (PDFContentColorConversionResult).
//
// The conversion of one color (PDFContentColorConverter::convert), in this order:
//   1. The source is a pattern, or the target is no target: no value.
//   2. The color management: PDFContentEditSession::getCms() - the object the session was created with (the color
//      management of the application: PDFAppEditContentContext gives it; a run of the tool gives the one of its
//      document; PDFCMSGeneric, when none was given). It is called in the thread of the session only, never from
//      a worker, and one call converts one color (no buffer of a size the document chooses).
//   3. PDFAbstractColorSpace::transform(source space, target space, cms, intent, input, output, reporter) with the
//      spaces made by PDFAbstractColorSpace::createColorSpace from the objects (a device space: createDeviceColorSpace)
//      and a reporter, which collects nothing. The input is the components as the content has them - transform
//      itself normalizes Lab and clamps ICCBased by /Range, and takes Indexed, Separation and DeviceN through their
//      base / alternate space (check the convention of each family against pdfcolorspaces.cpp, when you write the
//      row of that family). When it returns true, its output is the result.
//   4. When it returns false (the generic color management converts nothing: PDFCMSGeneric::transformColorSpace) and
//      the target is a device space, the formulas of ISO 32000-2, 10.4.2 are used, with the black generation and the
//      undercolor removal BG(k) = UCR(k) = k:
//        gray -> RGB:   r = g = b = gray                    RGB -> gray:  gray = 0.3 r + 0.59 g + 0.11 b
//        gray -> CMYK:  c = m = y = 0, k = 1 - gray         CMYK -> gray: gray = 1 - min(1, 0.3 c + 0.59 m + 0.11 y + k)
//        RGB -> CMYK:   c' = 1 - r, m' = 1 - g, y' = 1 - b, k = min(c', m', y'), (c' - k, m' - k, y' - k, k)
//        CMYK -> RGB:   r = 1 - min(1, c + k), g = 1 - min(1, m + k), b = 1 - min(1, y + k)
//      A source, which is no device space, is first taken to DeviceRGB by the color of the display
//      (PDFAbstractColorSpace::getColor with the generic color management: red, green, blue of the QColor as numbers
//      0 ... 1) and then by the formulas. When the target is no device space: no value (the text of the ICC target
//      above; a CalGray / CalRGB target never comes here - it is refused in step 1).
//   5. Every component of the result is rounded to CONVERTED_DECIMALS decimals (half away from zero) and clamped into
//      its range.
//
// Test rows (UnitTestsContentColor). A value "from the color management" is never copied from a run: the rows with
// numbers use the generic color management (step 4, worked out by hand below) or a color management of the test.
//   convertDeviceByFormulas   with PDFCMSGeneric (rounded to 4 decimals):
//                             gray 0.25             -> RGB (0.25, 0.25, 0.25);  -> CMYK (0, 0, 0, 0.75)
//                             RGB (0.2, 0.4, 0.6)   -> gray 0.362 (0.06 + 0.236 + 0.066);  -> CMYK (0.4, 0.2, 0, 0.4)
//                             CMYK (0.1, 0.2, 0.3, 0.4) -> RGB (0.5, 0.4, 0.3);  -> gray 0.419 (1 - (0.03 + 0.118 +
//                             0.033 + 0.4))
//                             CMYK (0.5, 0.5, 0.5, 0.8) -> RGB (0, 0, 0) (the minimum with 1)
//   convertWritten            "0.2 0.4 0.6 rg 0 0 10 10 re f", convert the fill to DeviceCMYK: the path is wrapped as
//                             "q 0.4 0.2 0 0.4 k 0 0 10 10 re f Q"; "0.2 0.4 0.6 rg" still stands in front (a state run).
//   convertUsesSessionCms     the session is created with a color management of the test (derived from PDFCMSGeneric),
//                             whose transformColorSpace writes the input reversed into the output, records the intent
//                             and returns true: RGB (0.1, 0.2, 0.3) -> DeviceRGB target of ANOTHER object (a CalRGB
//                             space) gives (0.3, 0.2, 0.1); the recorded intent is the intent of the object - a path
//                             after "/Perceptual ri" records Perceptual, a path with no ri RelativeColorimetric (the
//                             default of ISO 32000-2, 8.6.5.8).
//   convertIdentity           the same test color management returning the input: an ICCBased color converted into
//                             a second ICCBased object of the same profile bytes keeps its components within 10^-4,
//                             and the written space is the second object.
//   convertPerObject          two paths, one DeviceGray 0.25 and one DeviceCMYK (0.1, 0.2, 0.3, 0.4), to DeviceRGB:
//                             (0.25, 0.25, 0.25) and (0.5, 0.4, 0.3) - each from its own space.
//   convertSkips              a path already in the target, a path filled with a pattern and a gray path: only the gray
//                             path changes; a selection of the first two alone: refused (the first alone: as unchanged).
//   convertStrokeOnly         isStroke only: the fill of a path painted by B keeps its color.
//   convertRefusedTargets     Indexed, Lab, Separation, DeviceN, Pattern as the target: the texts above; an ICCBased
//                             target with PDFCMSGeneric: the text above; the model unchanged.
//   convertNonDeviceGeneric   with PDFCMSGeneric a Separation color (tint 1, alternate DeviceCMYK, the tint transform
//                             x -> (0, x, x, 0)) to DeviceGray: the display color of CMYK (0, 1, 1, 0) is the device
//                             red (1, 0, 0) - the generic conversion of the old core makes a QColor of the CMYK
//                             values, whose red is (1 - c)(1 - k); the input is chosen so that it and the formula of
//                             ISO 32000-2, 10.4.2 agree -, so gray = 0.3.
//   convertUndoRedoJson       apply, revert, apply; toJson ("space" as in set_color, "fill", "stroke"), fromJson.
//   convertTextOfMoreColors   "BT /F1 12 Tf 1 0 0 rg (Red) Tj 0 0 1 rg (Blue) Tj ET 0 0 10 10 re f" to DeviceCMYK:
//                             the text is rewritten show by show - "0 1 1 0 k" in front of "Red", "1 1 0 0 k" in front
//                             of "Blue", "0 0 1 rg" set back behind the last show (9.3.8); read again, the shows are
//                             CMYK (0, 1, 1, 0) and (1, 1, 0, 0), the path behind stays RGB (0, 0, 1), "Blue" begins at
//                             22.008 (Helvetica R e d at 12 points); undo gives the text back; a text of more colors,
//                             whose first show has no font: kept (keptTextCount 1) and alone refused with the reason of
//                             the model; a text, which sets the same color twice, is converted as a whole.
//   convertType3ColoredGlyphs a Type 3 font: A = d0 with "0 1 0 rg", B = d1, C = d0 without a color operator; red texts
//                             of A, B, C and a red path to DeviceCMYK: B, C and the path converted (0, 1, 1, 0), the
//                             text of A kept (keptTextCount 1) and unchanged; A alone: refused with the text above.
//   convertResultFormulas, convertResultColorManagement, convertResultCopied, convertResultMixed
//                             getConversionResult: the counts per method, the profiles and the intent of "first"
//                             (a color management of the test, which records its calls), the two "mixed" flags.
//   convertLabNormalized      Lab (50, 20, -30) with /Range [-128 127 -128 127] and the white point (1, 1, 1) reaches
//                             the color management as XYZ (0.2258, 0.1842, 0.3716) (8.6.5.4, by hand in the row).
//   convertCalTargetsRefused  a CalGray and a CalRGB target with a converting color management: refused, the color
//                             management never asked.
// Mutations to name: the intent of the object replaced by RelativeColorimetric; the color management of the session
// not used (a new PDFCMSGeneric); k of RGB -> CMYK left 0; the result not rounded; a pattern converted to its tint;
// an object in the target space counted as converted; a text of more colors converted as a whole; the method of the
// result always "color management"; "first" the first paint instead of the first managed one; Lab not normalized;
// a Cal target given to the old core.
//
// =====================================================================================================================
// CONTRACT 3 - SET PRODUCTION: OVERPRINT, RENDERING INTENT, TEXT KNOCKOUT (JSON "set_production")
// =====================================================================================================================
//
//  - In: nodes; PDFContentProduction - any of: the overprint of the fill (/op), of the stroke (/OP), the overprint
//    mode (/OPM 0 or 1), the rendering intent (one of the four names of ISO 32000-2, 8.6.5.8), the text knockout
//    (/TK). At least one value.
//  - The nodes: the leaves setProperties takes with isAppearance = false - Path, TextObject, Image, InlineImage,
//    Shading and a use of a form (the state at the Do is the state the content of the form starts with, ISO 32000-2,
//    8.10.1: the value reaches the content of the form, where the form does not set it itself; a transparency group
//    is a form: its card has Print production). Of a Group, a marked content or a clipping group its leaves.
//    The text knockout is set for TextObject nodes only (ISO 32000-2, 9.3.8: it applies to a text object as a whole
//    and is set outside of BT ... ET - the wrap of the override stands around the text object); the other nodes of
//    the selection are skipped for it, and a command of the text knockout alone without a text is refused ("Text
//    knockout applies to text only.").
//  - Out: the override of each node gets OverprintFilling / OverprintStroking (Boolean), OverprintMode (Integer),
//    RenderingIntent (Name), TextKnockout (Boolean).
//  - Written (the ExtGState writer of E0, PDFContentExtGStateWriter; ISO 32000-2, 8.4.5, the table of the entries of
//    a graphics state parameter dictionary): one dictionary per node with exactly the asked keys of /OP, /op, /OPM,
//    /TK (beside the other ExtGState keys of the override of that node), shared inside of a container by equal
//    content, written as "/<name> gs" inside of the wrap. /OP without /op sets both in a reader, so the writer of E0
//    adds /op with the current value of the node, when the override has /OP only: after "set the stroke overprint on"
//    for an object with both off the dictionary is << /OP true /op false >>. /op alone is written alone. The
//    rendering intent is the operator "/<intent> ri" inside of the wrap, never the key /RI.
//  - R-1: the wrap "q ... Q" of the override; nothing behind the node changes. R-3: nothing leaks.
//  - Refused with a text: an overprint mode other than 0 and 1; an intent name other than AbsoluteColorimetric,
//    RelativeColorimetric, Saturation, Perceptual ("The rendering intent is not one of the four intents of PDF.");
//    what setProperties refuses; refused as unchanged, when every node has the values already.
//  - The values of the card (read by the GUI from the model, no command): of one node the value of its effective
//    override, else of the resolved state at its beginning (PDFContentNode::getState). "Mixed": two nodes of the
//    selection differ. "Inherited": the node is in a form or a pattern cell, has no override of the property and its
//    symbolic state says PDFContentSymbolicState::isInherited - the value is the one of the place of the first use,
//    unknown for every other use; the label Inherited stands where Mixed would stand, and a change writes the explicit
//    value. On a page an inherited value is the default of the standard and is shown as a value: overprint off,
//    mode 0, RelativeColorimetric, text knockout on.
//  - The decision of stage E3 stays: a new path switches the overprint off, where it is on at its place
//    (pdfcontentcommands_shapes.cpp); this command does not change it.
//  - Nothing of this is painted on the canvas of the editor. The Preview (PDFTransparencyRenderer) draws the text
//    knockout - a knockout group per text object, 9.3.8 (FX29: row textKnockout of UnitTestsTransparencyRenderer) -
//    and the overprint, when the application simulates it
//    (zadani.md KE.11). The card says that with its callout (the sentence of the frame -print-production was replaced
//    by the decision 6 of the fix wave of E4): "Overprint and text knockout change how inks mix on paper. Preview in
//    the toolbar shows the text knockout, and the overprint when Simulate overprint is on."
//  - JSON: { "type": "set_production", "ids": [ ... ], "overprintFill": bool, "overprintStroke": bool,
//    "overprintMode": 0 | 1, "intent": "<name>", "textKnockout": bool } - every key but "type" and "ids" optional.
//
// Test rows (UnitTestsContentColor; the ExtGState dictionary of the resources read back and compared key by key):
//   productionFillOverprint   "0 0 10 10 re f 20 0 10 10 re f", overprintFill true for the first path:
//                             "q /<gs> gs 0 0 10 10 re f Q 20 0 10 10 re f" with <gs> = << /op true >> (one key; a
//                             /Type key, when the writer of E0 writes one, is not counted); the second path is
//                             byte for byte what it was.
//   productionStrokeOverprint overprintStroke true alone: << /OP true /op false >>; for a path after "/G1 gs" with
//                             /G1 << /op true >>: << /OP true /op true >>.
//   productionMode            overprintMode 1: << /OPM 1 >>; 2: refused.
//   productionBoth            overprintFill, overprintStroke and overprintMode in one command: one dictionary
//                             << /OP true /op true /OPM 1 >> and one gs.
//   productionShared          the same values for two paths of one page: one ExtGState resource, two gs.
//   productionIntent          intent Saturation: "q /Saturation ri 0 0 10 10 re f Q", no ExtGState; "Foo": refused.
//   productionTextKnockout    textKnockout false for a path and a text object: only the text object is wrapped, with
//                             << /TK false >>, and the wrap stands outside of BT ... ET; for a path alone: refused.
//   productionFormUse         a use of a form: "q /<gs> gs /Fm0 Do Q".
//   productionNeighbors       "/Perceptual ri 0 0 10 10 re f 20 0 10 10 re f", intent Saturation for the first: the
//                             second path is still drawn under Perceptual (the state at its beginning read back from
//                             the rebuilt page).
//   productionUnchanged       overprintFill false for a path of a page without any gs: refused as unchanged.
//   productionUndoRedoJson    apply, revert, apply; toJson, fromJson, execute on a fresh session.
// Mutations to name: /op not completed beside /OP; the intent written as /RI of the ExtGState; the text knockout set
// for a path; the override applied without a wrap (a state run instead); OPM accepted as any integer.

/// The values of the command SetProduction: a value of each property the command sets, no value for a property it
/// leaves as it is
struct PDFContentProduction
{
    std::optional<bool> overprintFilling;       ///< /op
    std::optional<bool> overprintStroking;      ///< /OP
    std::optional<PDFInteger> overprintMode;    ///< /OPM: 0 or 1
    std::optional<QByteArray> renderingIntent;  ///< ri: AbsoluteColorimetric, RelativeColorimetric, Saturation or Perceptual
    std::optional<bool> textKnockout;           ///< /TK (text objects only)

    bool isEmpty() const { return !overprintFilling && !overprintStroking && !overprintMode && !renderingIntent && !textKnockout; }
    bool operator==(const PDFContentProduction&) const = default;
};

/// What the last apply of a ConvertColor command did (PDFContentColorCommands::getConversionResult)
struct PDFContentColorConversionResult
{
    size_t managedCount = 0;            ///< Paints converted by the color management of the session
    size_t formulaCount = 0;            ///< Paints converted by the formulas of ISO 32000-2, 10.4.2 (the color management converted nothing)
    size_t copiedCount = 0;             ///< Paints, whose components were copied (PDFContentColorConversion::Method::Copied)
    size_t keptTextCount = 0;           ///< Text objects left alone: of more than one color of an asked paint (ISO 32000-2, 8.6.8), which the text writer cannot rewrite show by show (PDFContentTextModel::isEditable false; contract 2, "A text of more colors") - a text it can rewrite is converted show by show and counted as converted -, and texts of a Type 3 font, whose glyphs set their own colors (contract 2, R25-7; any number of colors)
    PDFContentColorConversion first;   ///< The conversion of the first paint the color management converted (the order of the nodes of the command, the fill before the stroke); when it converted none, of the first converted paint; Method::None, when nothing was converted
    bool isSourceProfileMixed = false;  ///< The paints the color management converted came from more than one source profile (first.sourceProfile is the one of the first; the target profile is one for the whole command)
    bool isIntentMixed = false;         ///< The paints the color management converted had more than one rendering intent (first.intent is the one of the first)

    size_t getConvertedCount() const { return managedCount + formulaCount + copiedCount; }
    bool isColorManaged() const { return managedCount > 0; }    ///< The color management converted at least one paint
    bool isByFormulas() const { return formulaCount > 0; }      ///< The formulas of ISO 32000-2, 10.4.2 converted at least one paint

    bool operator==(const PDFContentColorConversionResult&) const = default;
};

/// The commands of the colors and of the print production (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentColorCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentColorCommands)

public:
    PDFContentColorCommands() = delete;

    /// JSON keys (besides "type" and "ids")
    static constexpr const char* KEY_FILL = "fill";
    static constexpr const char* KEY_STROKE = "stroke";
    static constexpr const char* KEY_SPACE = "space";
    static constexpr const char* KEY_SPACE_OF = "spaceOf";
    static constexpr const char* KEY_COMPONENTS = "components";
    static constexpr const char* KEY_OVERPRINT_FILL = "overprintFill";
    static constexpr const char* KEY_OVERPRINT_STROKE = "overprintStroke";
    static constexpr const char* KEY_OVERPRINT_MODE = "overprintMode";
    static constexpr const char* KEY_INTENT = "intent";
    static constexpr const char* KEY_TEXT_KNOCKOUT = "textKnockout";

    /// SetColor, JSON "set_color": the fill and / or the stroke color of paths and texts in any color space (contract 1)
    /// \param nodes The nodes
    /// \param fill The fill color (no value: left as it is)
    /// \param stroke The stroke color (no value: left as it is)
    static PDFContentCommandPointer createSetColor(std::vector<PDFContentNodeReference> nodes, std::optional<PDFContentColor> fill, std::optional<PDFContentColor> stroke);

    /// ConvertColor, JSON "convert_color" (contract 2)
    /// \param nodes The nodes
    /// \param target The target space (PDFContentColorConverter::isTarget)
    /// \param isFill Convert the fill colors
    /// \param isStroke Convert the stroke colors
    static PDFContentCommandPointer createConvertColor(std::vector<PDFContentNodeReference> nodes, PDFContentColorSpace target, bool isFill, bool isStroke);

    /// SetProduction, JSON "set_production" (contract 3)
    /// \param nodes The nodes
    /// \param production The values
    static PDFContentCommandPointer createSetProduction(std::vector<PDFContentNodeReference> nodes, PDFContentProduction production);

    /// The number of the paints the last apply of a ConvertColor command converted; 0 for a command of another kind,
    /// for a null pointer and before the first apply (for the notice of the card)
    static size_t getConvertedCount(const PDFContentCommandPointer& command);

    /// What the last apply of a ConvertColor command did; an empty result for a command of another kind, for a null
    /// pointer and before the first apply (for the notice of the card: frame -color-converted)
    static PDFContentColorConversionResult getConversionResult(const PDFContentCommandPointer& command);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_COLOR_H
