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

#ifndef PDFSHADINGWRITER_H
#define PDFSHADINGWRITER_H

#include "pdfcontentcolor.h"
#include "pdfcontentnode.h"
#include "pdfglobal.h"
#include "pdfobject.h"

#include <QCoreApplication>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <optional>
#include <vector>

namespace pdf
{
class PDFContentEditSession;

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading). Plan: zadani_jadro.md 4.9 (shadings), 4.4
// (R-5); zadani_gui.md 4.19 (the card Shading), 4.16 (the tool SHADING: the end points and the stops on the canvas);
// zadani.md KE.27. The declarations and the comments are the contract of the package; the bodies are in
// pdfshadingwriter.cpp, the commands EditShading and SetPatternFill in pdfcontentcommands_groups.h.
//
// =====================================================================================================================
// CONTRACT 10 - SHADINGS: THE MODEL OF AN AXIAL AND A RADIAL SHADING, ITS READING AND ITS WRITING
// =====================================================================================================================
//
// The model (PDFContentShadingModel): { type, points, radii, stops, extend, space } of a shading of type 2 (axial) or
// 3 (radial) - ISO 32000-2, 8.7.4.5.3 and 8.7.4.5.4. The shadings of the types 1 and 4 - 7 are read only as far as
// "type" (PDFContentShadingModel::isEditable false): the editor shows them (a mesh with at most the triangles of
// PDFMeshLimit - 200 000 - as the renderer bounds it), moves and transforms them as every object, and EditShading
// refuses them ("Only axial and radial shadings can be edited."; the note of the card says the same).
//
//   points, radii   /Coords [x0 y0 x1 y1] (axial) or [x0 y0 r0 x1 y1 r1] (radial), in the space of the shading: for a
//                   shading pattern the PATTERN SPACE, for the operator sh the user space at the operator.
//   extend          /Extend [before after]; default [false false].
//   space           /ColorSpace as a PDFContentColorSpace (PDFContentColorSpaces::resolve). A shading may use every
//                   space but Pattern (8.7.4.3); a shading with a /Function may not use Indexed (8.7.4.5.1) - the types
//                   2 and 3 always have a function, so a model never has Indexed or Pattern.
//   stops           at least 2, at most MAXIMUM_STOPS, ordered by the offset; the first has the offset 0 and the last
//                   the offset 1 (the end points of the axis ARE the first and the last stop: the frame -shading); each
//                   has the color in the space of the shading (the components as the function gives them) and the
//                   exponent of the piece, which STARTS at it (1 = linear; not used at the last stop). Two neighbors
//                   with the same offset are a hard edge (the color jumps there); three stops with one offset, and two
//                   stops with the offset 0 or with the offset 1, are not valid.
//
// Reading (PDFShadingWriter::read; the thread of the session). The parameter t of the shading runs over its /Domain
// [t0 t1] (default [0 1]); the offset of a stop is (t - t0) / (t1 - t0). The function is read EXACTLY in these cases
// (isExact true) - ISO 32000-2, 7.10.3 (type 2, exponential interpolation) and 7.10.4 (type 3, stitching):
//   (a) one type 2 function, whose /Domain contains the domain of the shading (8.7.4.5.3: "Each function's domain
//       shall be a superset of that of the shading dictionary"), when the domain of the shading is [0 1]: two stops,
//       C0 at 0 and C1 at 1 (defaults C0 [0], C1 [1]), the exponent N. A type 2 function does NOT scale its input by
//       /Domain (7.10.3: y = C0 + x^N (C1 - C0) for the input x itself), so with another domain [t0 t1] the ends are
//       not C0 and C1: with N = 1 the function is still linear and is read exactly as the two stops f(t0) and f(t1)
//       with the exponent 1; with another N it is sampled;
//   (b) one type 3 function with /Domain equal to the domain of the shading, whose k pieces are all of type 2 and each
//       encoded [0 1], or [e0 e1] with N = 1 (any pair inside of the domain of the piece - [1 0]: the piece runs
//       backward, its C0 and C1 are swapped; the ends of the piece are its values at e0 and e1): the stops are, per
//       piece i, (the start of its subdomain, its first color, its N) and (the end of its subdomain, its last color);
//       two successive stops with the same offset AND the same color are merged into one. Two equal bounds inside of
//       the domain (not valid by 7.10.4: the bounds increase) make a piece no input reaches: it is skipped. A bound
//       EQUAL TO AN END OF THE DOMAIN is valid in ISO 32000-2 (7.10.4: the first interval is then the one point
//       Domain0, the last one the one point Domain1, each with the value of its own function - the color beyond an
//       extended end of the shading): no stop of the model says that, so such a function is sampled;
//   (c) an array of n functions, one per component, which are all of the form (a), or all of the form (b) with the
//       same subdomains, and per piece the same N: combined into the stops of (a) / (b);
//   and only when every color of a stop lies inside of the /Range of its function (of the piece and of the stitching
//   function), when it has one, and inside of the range of its component of the color space (8.7.4.5.3: "If the value
//   returned by the function for a given colour component is out of range, it shall be adjusted to the nearest valid
//   value" - a clamped end makes the piece no exponential any more), and only when the stops are not more than
//   MAXIMUM_STOPS.
// Every other function (a sampled function of type 0, a PostScript calculator of type 4, a stitching of other pieces,
// another domain) is read by SAMPLING (isExact false): SAMPLED_STOPS = 16 stops at the offsets j / 15, j = 0 ... 15,
// each with the value of the function at t0 + (j / 15)(t1 - t0) (PDFFunction::apply; a function, which fails at
// a point, makes the shading not editable), adjusted into the range of its component of the color space as a reader
// adjusts it, and the exponent 1. A shading, whose function cannot be created at all (not a function, a function
// inside of itself, deeper than 8 functions or more than 4096 function objects - the bounds of the walk over the
// functions -, another number of outputs than the color space has components), whose /Coords are not 4 / 6 numbers,
// whose /Domain has two equal numbers or whose color space is none of a shading, is read with its type and is not
// editable. The samples are taken when the model is READ for the
// card; the document changes only at the first EditShading - a shading, which is not touched, is never rewritten, and
// its card shows the 16 stops with the note of the package that they approximate the original function.
//
// Writing (PDFShadingWriter::write: the model and the old shading dictionary -> a new shading dictionary; contract
// "EditShading" in pdfcontentcommands_groups.h says where it goes). The keys:
//   /ShadingType   2 or 3
//   /ColorSpace    the device space by its name, or the object of the space as it is (by reference)
//   /Coords        the 4 or 6 numbers
//   /Domain        [0 1]
//   /Extend        [before after]
//   /Function      a DIRECT dictionary:
//                    2 stops:   << /FunctionType 2 /Domain [0 1] /C0 [c...] /C1 [c...] /N n >>
//                    n > 2:     << /FunctionType 3 /Domain [0 1] /Functions [f1 ... fk] /Bounds [b1 ... bk-1] /Encode
//                               [0 1 0 1 ...] >> with one direct type 2 dictionary per PAIR of neighbor stops with
//                               different offsets (C0 = the color of the first, C1 = the color of the second, N = the
//                               exponent of the first, /Domain [0 1]) and the bounds = the offsets, at which a piece
//                               ends and the next begins. A hard edge is no piece: it is the jump between C1 of the
//                               piece before and C0 of the piece behind at the same bound. So /Bounds is strictly
//                               increasing and inside of (0, 1) (7.10.4), and k - 1 bounds stand for k pieces.
//                  No /Range is written (the colors are checked by PDFContentColorSpaces::check before).
//   kept from the old dictionary, as the objects they are: /BBox, /AntiAlias, and /Background - converted into the new
//   space by PDFContentColorConverter, when the space of the model differs from the old one (when it cannot be
//   converted, the change of the space is refused). Every other key of the old dictionary is dropped (the old
//   /Function, /Domain, /Extend, /Coords, /ColorSpace are replaced; a shading of type 2 or 3 has no other keys in ISO
//   32000-2).
//   A shading pattern around it (PDFShadingWriter::writePattern): << /Type /Pattern /PatternType 2 /Shading <the new
//   dictionary, direct> /Matrix [the matrix of the model of the pattern] /ExtGState <kept as it is> >>.
//
// The space of the handles on the canvas (the tool SHADING; PDFShadingWriter::getShadingToContainerMatrix):
//   - a shading pattern (a fill or a stroke of a path or a text): the pattern space = the DEFAULT space of the
//     container (the page, or the form) times the pattern /Matrix (ISO 32000-2, 8.7.3.1) - NEVER the current
//     transformation matrix of the object. Worked example: the content "0 1 -1 0 300 0 cm /Pattern cs /P0 scn 0 0 100
//     50 re f" (the content rotated by 90 degrees) with /P0 << /PatternType 2 /Matrix [1 0 0 1 50 60] /Shading <<
//     /ShadingType 2 /Coords [0 0 100 0] ... >> >>: the handles stand at (50, 60) and (150, 60) of the page - a
//     horizontal axis, although the rectangle is drawn upright from (300, 0) to (250, 100).
//   - the operator sh (a Shading node): the user space at the operator = the current transformation matrix of the
//     node under its override (PDFContentContainer::getEffectiveOverride: T x CTM). Example: "1 0 0 1 20 30 cm /Sh0
//     sh" with /Coords [0 0 100 0]: the handles at (20, 30) and (120, 30).
//   The container space is mapped to the page by PDFAppEditContentGeometryHelper::getContainerToPageMatrix (the GUI).
//   A move of the object by D (the Transform command) moves a pattern with it by rule R-5: the pattern is copied with
//   /Matrix x D (PDFContentCommandHelper::copyPattern, since stage E0), so the handles follow the object; this
//   contract adds nothing to it.
//
// A NEW shading as a fill (the choice "New axial shading" / "New radial shading" behind "Pattern..."; SetPatternFill
// in pdfcontentcommands_groups.h; PDFShadingWriter::createNew):
//   - the box of the object: (x0, y0, w, h) = PDFContentContainer::getDrawnBoundingBox in the space of the container
//     (w or h equal to 0 is taken as 1);
//   - the pattern matrix: /Matrix [w 0 0 h x0 y0] - the unit square of the pattern space is the box. Example: the box
//     (100, 200) - (150, 220) gives [50 0 0 20 100 200];
//   - axial: /Coords [0 0 1 0] (the axis runs from the left edge to the right edge); radial: /Coords [0.5 0.5 0 0.5 0.5
//     0.5] (from the center to the ellipse inscribed in the box);
//   - /Extend [true true];
//   - two stops: the fill color of the object at 0 and white at 1, in the space of the fill color - white is 1
//     (DeviceGray, CalGray), 1 1 1 (DeviceRGB, CalRGB), 0 0 0 0 (DeviceCMYK), by /N as these for an ICCBased space,
//     whose ranges are 0 ... 1, 100 0 0 (Lab), the tint 0 of every colorant (Separation, DeviceN: no ink). When the
//     fill is a pattern, has no readable color, or its space is Indexed or an ICCBased space with other ranges: the
//     space is DeviceRGB and the first stop is the color of the display (PDFContentColorSpaces::getDisplayColor; black,
//     when there is none).
//
// Checks (PDFShadingWriter::check; each refusal with its text, translated):
//   "A shading needs at least two color stops."                                (fewer than 2)
//   "A shading cannot have more than %1 color stops."                          (MAXIMUM_STOPS)
//   "The color stops of a shading are not in order."                           (offsets not ascending, the first not 0,
//                                                                               the last not 1, three at one offset, two
//                                                                               at 0 or at 1)
//   "The start and the end of an axial shading are the same point."            (within 1e-9 of the larger coordinate)
//   "The radius of a radial shading cannot be negative."
//   "Both circles of a radial shading are the same point."                     (the same center and both radii 0)
//   "Both radii of a radial shading are zero."                                 (two centers and both radii 0: ISO
//                                                                               32000-2, 8.7.4.5.4, the table of the
//                                                                               entries - "if both are 0, nothing shall
//                                                                               be painted"; the PDF 1.7 reference does
//                                                                               not say it)
//   "A value of the shading is not a number."                                  (a coordinate, a radius, an offset, an
//                                                                               exponent, which is not finite; an
//                                                                               exponent <= 0)
//   "A shading cannot use this color space."                                   (Pattern, Indexed, not valid)
//   "Only axial and radial shadings can be edited."                            (a model of another type)
//   and the texts of PDFContentColorSpaces::check for a stop color.
// check also sets the exponents nothing uses to 1 (of the last stop, and of the first stop of a hard edge: no piece
// starts there), so two models, which write the same function, are equal.
//
// Thread: the thread of the session. Bounds: MAXIMUM_STOPS; the pieces of a stitching function read exactly at most
// MAXIMUM_STOPS - 1 (more: sampled); the depth of the functions as PDFFunction::createFunction bounds it. Undo: nothing
// here changes the model.
//
// Test rows (UnitTestsContentGroups - the rows "shading of type 2 and 3; a new shading" of zadani_overeni.md chapter 8
// belong to this program, not to UnitTestsContentColor):
//   readExponential         /Function << /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 2 >>, DeviceRGB:
//                           stops (0, 1 0 0, exponent 2), (1, 0 0 1); isExact.
//   readExponentialDefaults no /C0, /C1 in DeviceGray: stops 0 and 1 with the colors [0] and [1].
//   readStitching           /FunctionType 3 /Bounds [0.25 0.5] /Encode [0 1 0 1 0 1] with three type 2 pieces
//                           red->green, green->blue, blue->white: four stops at 0, 0.25, 0.5, 1; isExact.
//   readStitchingHardEdge   two pieces red->red and blue->blue with /Bounds [0.4]: stops (0, red), (0.4, red), (0.4,
//                           blue), (1, blue).
//   readStitchingReversed   a piece with /Encode [1 0] and N = 1, C0 red, C1 blue: the stops of that piece are blue,
//                           then red; with N = 2: sampled.
//   readDomain              a shading with /Domain [2 4] and a type 3 function of the same domain with /Bounds [2.5]:
//                           the middle stop has the offset 0.25.
//   readComponentArray      /Function [f g h] (three type 2 functions with N = 1): combined into two stops; with
//                           different N: sampled.
//   readSampled             a type 4 function { dup mul } in DeviceGray: 16 stops, the stop j has the offset j / 15 and
//                           the color (j / 15)^2 (by hand: 0, 0.00444, 0.01778, ..., 1); isExact false.
//   readOtherTypes          the types 1, 4, 5, 6, 7: isEditable false, the type read; a mesh above the limit is not
//                           shown as triangles (the row of the display).
//   writeTwoStops           stops (0, 1 0 0, N 1), (1, 0 0 1) axial with the coordinates 0 0 100 0, extend both:
//                           << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 100 0] /Domain [0 1] /Extend [true
//                           true] /Function << /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >> >>.
//   writeThreeStops         a third stop (0.25, 0 1 0): /FunctionType 3 with two pieces, /Bounds [0.25], /Encode [0 1 0
//                           1].
//   writeHardEdge           the stops of readStitchingHardEdge: two pieces, /Bounds [0.4] - not three pieces and no
//                           bound twice.
//   writeKeepsKeys          the old dictionary has /BBox [0 0 5 5], /Background [1 1 1], /AntiAlias true and a
//                           /Function of type 0: the new one has the three keys with the same values and the new
//                           function; the old /Domain [2 4] is replaced by [0 1].
//   writeSpaceByReference   an ICCBased space 8 0 R: /ColorSpace 8 0 R.
//   writeBackgroundConverted the space changed from DeviceGray to DeviceRGB with /Background [0.5] and the generic
//                           color management: /Background [0.5 0.5 0.5].
//   roundTrip               read(write(model)) equals the model for the models of the rows above (the offsets, the
//                           colors and the exponents within 1e-9).
//   roundTripRendered       a shading read exactly and written again renders the same bitmap as the original (axial
//                           and radial, with and without extend).
//   checkRefusals           one stop; MAXIMUM_STOPS + 1 stops; offsets 0, 0.6, 0.4, 1; three stops at 0.5; two at 0;
//                           equal end points; a radius -1; the same center with both radii 0; a not-a-number
//                           coordinate; an exponent 0; the space Pattern and Indexed: each its text.
//   handlesPattern          the worked example of the pattern above: (50, 60) and (150, 60).
//   handlesOperator         the worked example of sh above: (20, 30) and (120, 30); after a Transform of the node by
//                           the translation (5, 5): (25, 35) and (125, 35).
//   newAxial                a path with the box (100, 200) - (150, 220) and the fill 1 0 0 rg: /Matrix [50 0 0 20 100
//                           200], /Coords [0 0 1 0], /Extend [true true], stops (0, 1 0 0), (1, 1 1 1), DeviceRGB.
//   newRadial               the same path: /Coords [0.5 0.5 0 0.5 0.5 0.5].
//   newWhitePerSpace        a fill in DeviceCMYK: white 0 0 0 0; in a Separation: the tint 0; in Lab: 100 0 0; a pattern
//                           fill: DeviceRGB with a black first stop.
//   newDegenerateBox        a horizontal line (the height 0): /Matrix [w 0 0 1 x0 y0].
// Mutations to name: the bounds not normalized by the domain; a hard edge written as a piece of the width 0; C0 and
// C1 not swapped for /Encode [1 0]; the samples taken at j / 16; /Background dropped; the handles mapped by the
// current transformation matrix of the object; the matrix of a new shading without the origin of the box; white of
// DeviceCMYK written as 1 1 1 1.

/// A color stop of a shading
struct PDFContentShadingStop
{
    PDFReal offset = 0.0;               ///< 0 ... 1 along the parameter of the shading
    std::vector<PDFReal> color;         ///< The components in the space of the shading
    PDFReal exponent = 1.0;             ///< /N of the piece, which starts at this stop (1: linear)

    bool operator==(const PDFContentShadingStop&) const = default;
};

/// The model of a shading (see the head of this file). A plain value.
struct PDFContentShadingModel
{
    int shadingType = 0;                        ///< /ShadingType 1 ... 7; 0: not read
    bool isEditable = false;                    ///< Type 2 or 3 with a function, which could be read or sampled
    bool isExact = false;                       ///< The stops are the function exactly (not samples)
    QPointF start;                              ///< x0 y0
    QPointF end;                                ///< x1 y1
    PDFReal startRadius = 0.0;                  ///< r0 (radial)
    PDFReal endRadius = 0.0;                    ///< r1 (radial)
    bool isExtendedBefore = false;              ///< /Extend, the first value
    bool isExtendedAfter = false;               ///< /Extend, the second value
    PDFContentColorSpace space;                 ///< /ColorSpace
    std::vector<PDFContentShadingStop> stops;

    bool isAxial() const { return shadingType == 2; }
    bool isRadial() const { return shadingType == 3; }
};

/// Reads and writes axial and radial shadings (see the head of this file). Static; the thread of the session.
class PDF4QTLIBCORESHARED_EXPORT PDFShadingWriter
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFShadingWriter)

public:
    PDFShadingWriter() = delete;

    static constexpr size_t MAXIMUM_STOPS = 256;    ///< The stops of a model
    static constexpr int SAMPLED_STOPS = 16;        ///< The stops of a function, which is not read exactly

    /// Reads a shading dictionary (or the stream of a mesh: only its type).
    /// \param session The session (objects are read through it)
    /// \param shading The shading: a reference or a direct object
    /// \param errorText Translated reason, when there is no value
    /// \returns no value for an object, which is no shading
    static std::optional<PDFContentShadingModel> read(const PDFContentEditSession* session, const PDFObject& shading, QString* errorText);

    /// Checks a model (the head of this file, "Checks"); the colors of the stops are clamped as
    /// PDFContentColorSpaces::check clamps them
    static bool check(PDFContentShadingModel* model, QString* errorText);

    /// The new shading dictionary of a checked model
    /// \param session The session
    /// \param model The model (isEditable)
    /// \param oldShading The dictionary it replaces (its kept keys are copied); null for a new shading
    /// \param errorText Translated reason of a failure
    /// \returns a null object with \p errorText
    static PDFObject write(const PDFContentEditSession* session, const PDFContentShadingModel& model, const PDFObject& oldShading, QString* errorText);

    /// A shading pattern dictionary around a shading dictionary
    /// \param shading The shading dictionary (written directly)
    /// \param matrix /Matrix of the pattern (not written for the identity)
    /// \param oldPattern The dictionary of the pattern it replaces (its /ExtGState is kept; a reference is read by
    ///        the caller - this function has no session); null for a new pattern
    static PDFObject writePattern(const PDFObject& shading, const QTransform& matrix, const PDFObject& oldPattern);

    /// The model and the pattern matrix of a new shading of an object (the head of this file, "A NEW shading")
    /// \param isRadial A radial shading (else an axial one)
    /// \param box The drawn box of the object in the space of its container
    /// \param fillColor The fill color of the object; no value, when it has none, which can be used
    /// \param matrix The pattern matrix
    static PDFContentShadingModel createNew(bool isRadial, const QRectF& box, const std::optional<PDFContentColor>& fillColor, QTransform* matrix);

    /// The space of a fill color can be the space of a new shading (the head of this file, "A NEW shading"): every
    /// family but Pattern and Indexed, an ICCBased space only with 1, 3 or 4 components of the ranges 0 ... 1.
    /// createNew uses DeviceRGB for a color of any other space; a caller with a session gives the color of the
    /// display then (PDFContentColorSpaces::getDisplayColor).
    static bool isSpaceOfNewShading(const PDFContentColorSpace& space);

    /// The matrix from the space of the shading of a node to the default space of its container (the head of this
    /// file, "The space of the handles"): for a pattern fill or stroke the pattern matrix, for a Shading node the
    /// current transformation matrix under its override.
    /// \param session The session
    /// \param container The container of the node
    /// \param node A Path or a TextObject with a shading pattern, or a Shading node
    /// \param isStroking The pattern of the stroke (else of the fill); not used for a Shading node
    /// \returns no value for a node without a shading
    static std::optional<QTransform> getShadingToContainerMatrix(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node, bool isStroking);
};

}   // namespace pdf

#endif // PDFSHADINGWRITER_H
