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

#ifndef PDFCONTENTPAINTDEVICE_H
#define PDFCONTENTPAINTDEVICE_H

#include "pdfcontentnode.h"
#include "pdfcontentstate.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QSizeF>
#include <QString>

#include <memory>
#include <optional>
#include <vector>

class QSvgRenderer;

namespace pdf
{

// Edit Content, stage E3, package P33 (SVG). QSvgRenderer draws into a device, which makes Path nodes in a group;
// the text of the SVG goes to paths. At most 16 MiB and 100 000 paths; a QPainterPath never leaves its thread. The
// picture read here is placed by the command AddImage of pdfcontentcommands_images.h as one Group of Path nodes.
//
// The declarations and the comments are the contract of the package (the skeleton of the stage, 2026-12-01); the
// bodies are the package's. A body, which is not written yet, refuses every SVG with a text.
//
// =====================================================================================================================
// CONTRACT 4 - SVG: NOTHING OUTSIDE OF THE GIVEN BYTES IS EVER READ
// =====================================================================================================================
//
// What QSvgRenderer of Qt 6.11.2 does with a hostile file (read in E:\Programming\Qt\6.11.2\Src\qtsvg\src\svg -
// qsvghandler.cpp, qsvgdocument.cpp, qsvgnode.cpp - not guessed; the line numbers are of that version):
//  (a) <image xlink:href="..."> (also href): a value, which begins with "data", is decoded as a data URL; EVERY other
//      value - and a data URL, which fails to decode - is given to QImage(fileName) (qsvghandler.cpp, createImageNode,
//      line 2014): a local file, a relative path against the current folder of the process, a UNC path
//      (\\server\share\x.png: a connection to another machine). The option QtSvg::AssumeTrustedSource only decides,
//      whether a referenced SVG file is rendered too; without it QImageReader::imageFormat(fileName) still opens the
//      file to look at it. NO OPTION switches the file access off.
//  (b) <?xml-stylesheet type="text/css" href="..."?>: QSvgHandler::processingInstruction opens and reads the file
//      (line 4258), whatever the options are.
//  (c) QSvgRenderer::load(QByteArray) inflates data, which begin with the gzip magic 1F 8B, up to 2 GiB
//      (qsvgdocument.cpp, qt_inflateSvgzDataFrom): the limit of the file size does not bound the document.
//  (d) <use> names a target of the same document only (the first character of the reference is dropped, the rest is
//      an identifier): no other file, no network. A cycle of <use> or of patterns is found after the parse
//      (detectCycles) and the whole document is discarded - load returns false. But <use> multiplies: a target with
//      uses inside is drawn again by every use of it, 32 nested nodes deep (QtSvg::renderingMaxNestedNodes, applied
//      only without AssumeTrustedSource), and EVERY use Qt reaches computes the bounds of its whole target first
//      (QSvgNode::draw, shouldDrawNode) - a file of a few kilobytes can ask for 10^10 steps. Qt's own bound is in
//      the draw only: below a use of the document, QSvgUse::drawCommand draws no more nested uses after 256 + 2 x
//      the level of them, once they are more than 3 levels deep - silently (a debug message), so such a picture
//      would be drawn in part (the check pass refuses it: item 2); the bounds are not bounded at all.
//  (e) http and https are never fetched (QImage opens files only); a CSS @import is parsed and ignored.
//  (f) A filter, a mask, a path with a marker and a node with a painter opacity below 1, which has more than one child
//      (a group, a symbol) or a marker, are drawn into an off-screen QImage first (QSvgNode::draw, drawIntoBuffer,
//      requiresGroupRendering), whose size is the bounds of the node under the transform of the painter, NOT clipped
//      to the target of the render: a rectangle of 7000 units in a viewBox of 1000 is a buffer of 196 MB. Each buffer
//      is refused by Qt only above QImageReader::allocationLimit (256 MB) and is filled by the raster engine. Such a
//      node reaches the paint engine as a picture, not as paths. The painter opacity is the product of the opacities
//      of the node and of everything drawn around it - an opacity on a group reaches every group inside of it.
//  (g) More than 2048 open elements stop the parse (unfinishedElementsLimit).
//  (h) Work, which the elements multiply (qsvgstructure.cpp, qsvggraphics.cpp): a marker is drawn whole at every
//      vertex of the path it marks; every shape filled by a pattern renders the pattern into a new QImage
//      (QSvgPattern::patternImage, no cache); a text is laid out and turned into outlines character by character; an
//      image of a data URL is decoded and kept in memory as long as the renderer lives.
//  (i) Style sheets (<style>, the attribute style, qsvgcsshandler.cpp and QCss::StyleSelector of qtbase): every
//      element is matched against every rule, which is not indexed by an identifier or a type (a class, "*"), and a
//      descendant combinator walks the ancestors; a rule can give any element an opacity, a mask, a filter or a
//      marker. The identifier of an element is id, else xml:id (someId; a use and a selector find it so).
//
// So the options alone are not enough. NOTHING REACHES QSvgRenderer THAT THE CHECK PASS HAS NOT WRITTEN AND WEIGHED:
// readSvg does this, in this order, and nothing else touches the bytes:
//  1. Limits of the bytes: empty - refused; more than MAXIMUM_SIZE (16 MiB) - refused; the gzip magic 1F 8B -
//     refused ("A compressed SVG file cannot be placed. Unpack it and choose the .svg file."): (c).
//  2. The check pass (checkSvg) WRITES the bytes Qt gets: one QXmlStreamReader over the bytes with
//     setNamespaceProcessing(false) - the names as Qt's handler sees them - and no entity resolver (an external entity
//     is never read), one QXmlStreamWriter of a new document (it writes no control character and escapes every
//     value). It copies ONLY what Qt draws as paths:
//       - the elements svg (the root), g, defs, switch, symbol, use (a reference "#id" only), rect, circle, ellipse,
//         line, polyline, polygon, path, text, textArea, tspan, tbreak, linearGradient, radialGradient, stop (the
//         FIRST one of a gradient), solidColor - each where Qt's handler accepts it; the characters of the texts; an
//         element a is transparent (its children go to its parent, as in Qt);
//       - of their attributes: id (id, else xml:id, as Qt takes it), xml:space, the lengths and key words of their
//         geometry (a shape: x, y, width, height, rx, ry, cx, cy, r, x1, y1, x2, y2; a text, a tspan: x, y, width,
//         height; a use: x, y; a gradient: x1, y1, x2, y2, cx, cy, r, fx, fy, fr, gradientUnits, gradientTransform,
//         spreadMethod, color, color-opacity and xlink:href "#id"; solidColor: solid-color, solid-opacity; a symbol
//         with a viewBox: x, y, width, height, preserveAspectRatio, overflow; g, switch, defs: none) and the
//         conditions requiredFeatures, requiredExtensions, requiredFormats, requiredFonts, systemLanguage ONLY on a
//         child of a switch (Qt uses them nowhere else) - each a text of at most MAXIMUM_VALUE_LENGTH characters,
//         which Qt reads once by a linear reader (QSvgUtils::parseLength, toDouble, a comparison);
//       - the NUMBERS, which Qt parses in full, are written AGAIN from the tokens of the check pass - sign, digits,
//         fraction, exponent, at most 64 characters, one space between two - so that Qt reads exactly the numbers the
//         pass counted and bounded (Qt's own readers take "1-2-3" for three numbers and "1e30.5" for 1e30): the path
//         data d (to the first error, as SVG says; a path begins with a moveto), the points of a polyline and of a
//         polygon, a dash array, the viewBox of a symbol and - when it is four numbers - of the root, the width and
//         the height of the root (the number and the unit Qt chops from the end). A symbol ALWAYS gets a viewBox of
//         four numbers: its own, else "0 0 1 1" with overflow="visible" and no size - the identity, as Qt draws a
//         symbol without one (only its clip differs; the device ignores clips) - because Qt asks the document for its
//         viewBox at every symbol without one, which for a document without one are the bounds of everything;
//       - the presentation properties fill, stroke and their parts, color, display, visibility, the font, text-anchor,
//         transform, vector-effect, the stops; from the attribute of an element, then from the rules of the style
//         sheets before it, then from its attribute style - resolved HERE and written as plain attributes, so the
//         style sheet engine of Qt never runs ((i): no <style>, no attribute style, no class reaches Qt) - except the
//         stroke of a text: a text and a textArea get stroke="none" (it overrides a stroke of a container or of a use
//         around them), a tspan no stroke property at all (item 6). The rules
//         understood are compound selectors of a type (or "*"), classes and identifiers, ordered as Qt orders them
//         (the specificity, then the order); a rule with another selector (a combinator, a pseudo class, an attribute)
//         and an at-rule are left out;
//       - opacity only on a leaf (a shape, a text): the opacity of a container (svg, g, symbol, switch) is multiplied
//         into the opacities of the leaves inside of it, so no group of Qt is drawn into a buffer ((f)); the opacity of
//         a use and of defs is left out;
//     and leaves out, counted in the result: every image (a data URL or a file: (a), (h) - Qt never sees an
//     address, nothing is decoded) as a picture; pattern, mask, filter, marker, an SVG font, the properties mask,
//     filter, marker-start, -mid, -end, a dash array of more than MAXIMUM_DASH_ENTRIES numbers, a value longer than
//     MAXIMUM_VALUE_LENGTH characters (a font-family longer than MAXIMUM_FONT_FAMILY_LENGTH: Qt asks the font
//     database for every family of the list), the conditions of a child of a switch, of which one is longer than
//     1024 characters (the child is then never chosen), a moved group opacity, the opacity of a use, a left out rule
//     and the processing instruction xml-stylesheet ((b)) as effects; the stroke of a text as leftTextStrokes - a
//     text counted once, when it had a stroke of its own, of a tspan in it or of a container around it in the file
//     (a stroke it would get through a use is removed too, but not counted: the pass does not know the uses of a
//     text when it writes the text); silently everything Qt ignores anyway or the
//     device does not use: a nested svg, title, desc, metadata, animations, scripts, foreignObject, unknown elements,
//     comments, other processing instructions, the stops of a gradient after its first one (the device paints a
//     gradient by the color of its first stop, and Qt adds a stop by a search and a copy of all the stops before
//     it), an identifier or a reference longer than a value (it names nothing), the attribute preserveAspectRatio of
//     the root (Qt 6.11.2 reads it of a symbol and of a marker only), a number of the width or of the height of the
//     root, which is not finite.
//
//     THE BOUNDS OF THE CHECK PASS. Each is a named constant with its reason at its declaration; a file over one is
//     refused before Qt sees a byte - "The SVG file is too complex." (the root rows: "The SVG file cannot be read."):
//       - while reading: MAXIMUM_ELEMENTS elements of the XML, MAXIMUM_DEPTH open elements ((g)),
//         MAXIMUM_ENTITY_CHARACTERS characters the entity references may expand to (counted from the declarations,
//         before the reader expands one), MAXIMUM_WRITTEN_ELEMENTS written elements (the nodes Qt keeps),
//         MAXIMUM_WRITTEN_SIZE written bytes, MAXIMUM_STYLE_RULES selectors and MAXIMUM_STYLE_WORK steps of the style
//         sheets (the characters of a style sheet, every rule looked at for an element and every declaration applied
//         to it count 1 - counted before the step is done);
//       - the root: its width and height a number of at most 10^7 in size (Qt converts them to int; an inch is 96),
//         the numbers of its viewBox at most 10^9 - "1e30.5", which Qt would read as 1e30, is refused, not cut;
//       - after the pass, over the array of the written elements (computeWork of the .cpp: no recursion, each element
//         and each identifier computed once, a node met again while it is computed is a cycle: (d)):
//         the steps of all the walks of Qt at most MAXIMUM_DRAWINGS, the nested nodes Qt recurses along - the targets
//         of the uses followed - at most MAXIMUM_NESTING, the characters of the texts Qt lays out in one draw - the
//         targets of the uses counted at every use, a line break of a textArea as one character - at most
//         MAXIMUM_TEXT_CHARACTERS, a chain of gradient references at most MAXIMUM_GRADIENT_CHAIN (a cycle of them is
//         a chain, which is too long), and no use Qt would leave out of the draw ((d): followed in the order of the
//         draw of Qt through the nodes with a use inside, the nested uses below each use of the document counted as
//         QSvgUse::drawCommand counts them - a use with more than 3 uses around it, which meets more than 256 + 2 x
//         their number counted before it, is refused; the target of a use are all the elements of its identifier,
//         a switch all its children, a symbol drawn also outside of a use: the count is never below Qt's).
//     The steps (the unit is the cost of one element of a path in a draw of Qt, about 0.1 microseconds): Qt does not
//     walk the document once - a use computes the bounds of its whole target before it draws it, a symbol and a
//     switch the bounds of all their children, a document without a viewBox the bounds of everything (for the size and
//     for the render), detectCycles walks the document with every use followed. For an element
//       own draw   = 1 + the elements of its path (line 2, rect 17, circle and ellipse 13, a polyline and a polygon
//                    their points + 1, a path the elements Qt makes of d, at most 0x7fff + 12) + the characters of
//                    its conditions (a child of a switch) + TEXT_WEIGHT (a text, a tspan: its fonts) + its characters
//                    x CHARACTER_WEIGHT (in a textArea x AREA_CHARACTER_WEIGHT: Qt breaks them into lines) +
//                    CHARACTER_WEIGHT for a tbreak (a paragraph of Qt with a layout of its own);
//       own bounds = STROKE_WEIGHT x (1 + the elements of its path) + the same text terms (a tspan, a tbreak, a
//                    gradient, a stop, a solid color are no node of Qt: the text terms only);
//       bounds     = own bounds + the bounds of its children (a use: + the bounds of its target);
//       draw       = own draw + the draws of its children; a use: + the bounds and the draw of its target; a symbol
//                    and a switch: + the bounds of their children; defs: own draw + bounds of its children /
//                    STROKE_WEIGHT + 1 (never drawn - the walk of detectCycles only).
//     The target of a use are the written elements of its identifier together (Qt takes one of them; no target: none).
//     The document: draw(root) + bounds(root) / STROKE_WEIGHT + 1 (detectCycles) + PARSE_WEIGHT x the written elements
//     (the parse, with the warning Qt writes for a use or a fill, which names nothing) + 3 x bounds(root), when the
//     root has no viewBox for Qt - 5 x, when its width or its height is in percent (QSvgDocument::viewBox caches
//     bounds, which are not null, only; bounds, which stay null, are walked again at every call: the size in
//     loadDocument, the size in defaultSize - twice each for a size in percent - and mapSourceToTarget in the
//     render). It has one, when the pass wrote its viewBox from four numbers with a width and a
//     height above 10^-6, or - without the attribute - when its width and its height are both such numbers (Qt makes
//     the viewBox of them: createSvgNode); a viewBox of another form is written as it is and weighed as none.
//
//     THE SAME PASS FOR A PAINTER (PDFContentSvgPurpose::Picture, 2026-12): an SVG, which is not read into paths, but
//     drawn as it is by QSvgRenderer (Sign by Hand, the image pages: loadSvg, PDFImageDataReader). The same bounds and
//     the same elements, and what only the paths cannot keep is written too:
//       - an image of a data URL, whose bytes are a raster picture: it is decoded here first (so Qt never takes the
//         address for the name of a file: (a)) and written as a data URL of its own; at most MAXIMUM_PICTURE_PIXELS
//         pixels together (Qt keeps every one of them decoded), a step for PICTURE_PIXELS_PER_STEP pixels of a draw.
//         leftPictures counts an address, an SVG inside of the SVG and a picture over the limit; a picture nobody can
//         decode is left out silently, as Qt does it;
//       - MAXIMUM_GRADIENT_STOPS stops of a gradient (the next ones: an effect);
//       - the stroke of a text.
//  3. The render of the written bytes: QSvgRenderer with setOptions(QtSvg::DisableSMILAnimations |
//     QtSvg::DisableCSSAnimations) - never AssumeTrustedSource (the nesting limit of 32 stays), not Tiny12FeaturesOnly
//     (symbols are used by ordinary files) - setAnimationEnabled(false), load(the written bytes). load false: refused.
//     The written bytes hold no reference to a file, no picture, no buffer node: nothing outside of the given bytes is
//     read and the work of Qt is the weight. Fonts of the system are read to draw the text of the SVG (item 6).
//  4. The size: the default size of the renderer (its width / height or its viewBox, in the pixels of CSS: 96 a
//     inch) x 72 / 96 points; not finite, <= 0 or above 14 400 points a side: scaled into 3 ... 14 400 points with
//     its ratio (PDFImagePageFactory::getBoundedSize). The render target is the rectangle (0, 0, w, h) scaled so that
//     its longer side is at most RENDER_SIZE units, and the recorded coordinates are scaled back to points. (The
//     target does not bound a buffer of (f): the check pass leaves no node, which Qt would draw into one.)
//  5. The device (PDFContentPaintDevice, a QPaintDevice with its own QPaintEngine): every painted QPainterPath becomes
//     one PDFContentVectorPath - its elements converted at once to a PDFContentPath in the space of the picture
//     (points, the y axis UP: the y of Qt is flipped by the height), with the pen, the brush and the opacity of the
//     state of the painter: fill = the color of a solid brush (a gradient: the color of its first stop, counted in
//     approximatedFills; a texture or a pattern: no fill, counted), the fill rule of the path, stroke = the color of a
//     solid pen with its width (a cosmetic pen: 1 unit), cap, join, miter limit and dash (in units of the width, as
//     Qt gives them, multiplied by the width), each opacity = the opacity of the painter x the alpha of the color.
//     A path without a fill and without a stroke, or fully transparent, is left out. Rectangles, ellipses, lines and
//     polygons arrive as paths (the engine declares no other primitive). The clip of the painter is ignored
//     (ignoredClips counts the paths painted under a clip other than the whole picture). Pictures (drawImage,
//     drawPixmap, drawTiledPixmap - none comes from the written bytes; a defense only) are dropped and counted
//     (droppedPictures, with the images the check pass left out). The QPainterPath objects never leave the call.
//     Bounds while drawing: at most MAXIMUM_PATHS paths and MAXIMUM_SEGMENTS segments together; over either the
//     device stops recording and readSvg refuses the file ("The SVG file is too complex.") - never a part of a
//     drawing. The points of a polygon are counted BEFORE its path is built (Qt hands over a polygon of any length) -
//     of a polygon, which is painted (one without a visible fill and stroke - a fill of the opacity 0 - is left out
//     before, as every such path), the outlines of a text glyph by glyph.
//  6. Text: Qt draws it with a font of the system (QSvgText::draw_helper), only its FILL - the check pass gives no text
//     a stroke (item 2):
//       - the fill through the engine's drawTextItem. The engine does NOT use the default QPaintEngine::drawTextItem,
//         which asks a color font for a bitmap of every glyph at the size of the font and builds the outline of the
//         whole item before a bound is seen. It lays the characters of the item out again by the public classes
//         (QTextLayout, one line, no wrapping, the direction of the item, the font of the item WITHOUT its
//         capitalization - Qt's own layout of an SVG text applies no small capitals) and adds the outline of every
//         glyph (QRawFont::pathForGlyph at the position of its glyph run) up to MAXIMUM_SEGMENTS. Each glyph run has
//         the font it is really drawn with (a fallback font too): a font, whose OS/2 table forbids embedding
//         (PDFContentFontProvider::isEmbeddingPermitted over QRawFont::fontTable("OS/2")), is not turned into
//         outlines - the text of the run is left out and counted (droppedTexts), as the fallback fonts of the text
//         refuse such a font (S-68). A font without outlines (no table "head": the box glyphs
//         of a platform without fonts, a raster font) gives the outline of a glyph by tracing a bitmap of the size of
//         the font: such a run is taken only when no glyph box is above MAXIMUM_TRACED_FONT_SIZE and the boxes of all
//         such glyphs of the picture stay within MAXIMUM_TRACED_PIXELS; else it is left out and counted too;
//       - the STROKE is never drawn: Qt would build the outline of the glyphs of a stroked text itself (QTextLine::
//         draw: QFontEngine::addOutlineToPath) and call drawPath - the engine would see a path, not a text, so neither
//         the permission of the font nor the two bounds of a font without outlines could be applied to it. So the
//         check pass writes stroke="none" on every text and textArea and no stroke on a tspan, and counts a text,
//         which had a stroke (leftTextStrokes; the tool names it in its notice): a loss of the picture for a text
//         drawn as an outline, but the permission of the font covers everything of a text, which is recorded.
//     The work is bounded by MAXIMUM_TEXT_CHARACTERS and the text terms of the steps (item 2).
//  7. The result has no node: the picture is plain data; the command places it (pdfcontentcommands_images.h).
//
// Thread: readSvg and checkSvg run in one thread from the bytes to the result (QSvgRenderer, QPainter, the device and
// every QPainterPath are local to the call) - any thread, while a QGuiApplication exists (fonts). The documentation of
// Qt allows it: QPainter paints in a worker on a device, which is no widget and no pixmap ("Threads and QObjects":
// painting outside of the GUI thread; qpainter.cpp checks the thread only for drawPixmap and drawTiledPixmap, which the
// written bytes never cause), QFont and QRawFont are reentrant, a QSvgRenderer lives in the thread that made it
// (the image plugin of Qt renders SVG in the threads of QImageReader). The GUI reads an SVG in the same worker job as
// the file of an image (pdfappeditcontenttools_image.h).
//
// Time, memory and stack of one call (the call cannot be interrupted: the application waits for it, when it is closed
// while a file is read): the check pass is linear in the bytes plus the style work - KNOWN LIMIT: the internal subset
// of a document type declaration (<!DOCTYPE svg [ ... ]>) is processed by QXmlStreamReader before the pass sees a
// token and is not bounded by it (an <!ATTLIST> of many definitions, parameter entities - recorded in
// SECURITY_TODO.md); only the references of the general entities are bounded (MAXIMUM_ENTITY_CHARACTERS); Qt's
// part is bounded by the steps,
// the characters and the written elements. Measured with these constants (Release, the worst input found that the
// bounds accept, Qt 6.11.2, 2026-12): the check pass at most 0.9 s (238 000 rectangles in 14 MB), Qt at most 3.2 s
// (20 000 stroked characters of a CJK font with 110 000 to 250 000 uses, which name nothing), together at most 3.4 s;
// every single bound alone stays below 2 s (20 000 stroked CJK characters - a stroke of a text no longer reaches Qt
// since then), the peak of the memory below 420 MB. KNOWN LIMITS (measured 2026-12-03, not weighed, recorded for
// SECURITY_TODO.md): the stroker of Qt (QPainterPathStroker in the bounds of a use, a symbol, a switch) costs more
// per curve with the stroke width and at a cusp - a path of 10 900 cusp curves used 101 times takes Qt 0.9 s at a
// width of 1, 12.4 s at 100 and 45.8 s at 5000; nine such paths in 15 switches 1.2 s, 16.7 s and 61.2 s; and the
// written elements with a dash array of 63 numbers take about 3 KB each in Qt's tree (156 616 accepted: +485 MB),
// 99 999 recorded paths with it +376 MB.
// The stack: the reader and the check pass do not recurse (the walk over the written elements has its own stack on
// the heap); Qt recurses along at most MAXIMUM_NESTING nodes - no larger stack is needed for the worker.
//
// Test rows (UnitTestsContentImages, tst_contentimagestest.cpp; every SVG is a string of the test):
//   svgRectangle              <svg width="96" height="48"><rect x="0" y="0" width="48" height="24" fill="#ff0000"/>
//                             </svg>: the size 72 x 36 points; one path, a rectangle (0, 18) - (36, 36) in the
//                             space of the picture (y up: the top half), fill (1, 0, 0), no stroke.
//   svgStroke                 a line with stroke-width 4 and stroke-dasharray "8 4" at 96 px wide = 72 pt: the
//                             width 3, the dash [6 3].
//   svgOpacity                fill-opacity 0.5: fillOpacity 0.5.
//   svgEvenOdd                fill-rule evenodd: isFillEvenOdd.
//   svgTextToPaths            a <text> gives at least one path and no node of another kind.
//   svgExternalImageLeftOut   <image xlink:href="C:/x.png">, href="x.png", href="\\\\host\\share\\x.png",
//                             href="http://example.com/x.png", data URLs: each left out by the check pass (the
//                             written bytes hold no image and no address), droppedPictures 1, the rectangle beside
//                             it placed; the href names a file the test has created, and the picture of that file
//                             never appears.
//   svgStylesheetLeftOut      <?xml-stylesheet type="text/css" href="style.css"?>: not written, one effect.
//   svgDataImageDropped       an image with a data: URL: left out, droppedPictures 1, the paths around it present.
//   svgGzipRefused            bytes beginning 1F 8B.
//   svgUseBomb                levels of groups, each used ten times by the next: six levels (552 012 346 steps by
//                             hand) and ten levels refused by the steps in the check pass - the row must end within
//                             the time limit of a unit test; three levels (321 346 steps) read: 1000 paths; a
//                             cycle of use: refused; the same bomb of xml:id: refused.
//   svgHostileWork            each ends fast, refused or reduced before Qt: a marker bomb, a pattern-fill bomb, an
//                             opacity-group bomb (by an attribute, by style, by a rule), a text bomb, 48 large
//                             embedded pictures, an entity bomb, a style sheet bomb.
//   svgStyleResolved          a rule of a class, of a type and of an identifier, the attribute style: the written
//                             attributes and the colors of the paths; a group opacity on the leaves.
//   svgPaintedInWorker        readSvg of a text in a thread of the pool gives the paths it gives in the GUI thread.
//   svgUseAllowed             one symbol used three times: three paths.
//   svgHugeViewBox            viewBox="0 0 1e9 1e9" with one rectangle: the size bounded to 14 400 points, one path,
//                             finite coordinates; a width, a height or a number of the viewBox beyond its bound
//                             ("1e30.5", "1e12 x", "+1e8e", " 10000001in"): refused by the check pass.
//   svgLimits                 MAXIMUM_PATHS + 1 rectangles: refused (the file is made by the test in memory: about
//                             4 MB of text); more than MAXIMUM_SIZE bytes: refused by the length alone - the row
//                             gives a QByteArray of MAXIMUM_SIZE + 1 zero bytes (16 MiB: allowed);
//                             MAXIMUM_WRITTEN_ELEMENTS: 249 999 groups in the root written, one more refused.
//   svgNotSvg                 an XML with another root, a text, an empty array.
//   svgReferenceChains        the nesting with the uses followed (32 nodes placed, 33 and a chain of 20 000 uses
//                             refused by the check pass), 30 nested groups placed and 31 refused, a chain of 16
//                             gradient references painted and of 17 and of 20 000 refused.
//   svgWorkOfTheWalks         the steps by hand, each case at the bound accepted and one point more refused: a
//                             polygon used 100 times, a polygon in 15 nested switches, a polygon without a viewBox
//                             (three walks of the bounds of the document; five with a size in percent);
//                             the forms of the root, which are a viewBox for Qt and which are not.
//   svgStyleWork              200 000 at-rules, 200 000 unknown declarations, a class repeated 20 000 times (one
//                             class), 60 000 rules of two classes on an element of 50 000: read in a moment; a style
//                             text over MAXIMUM_STYLE_WORK, more than MAXIMUM_STYLE_RULES selectors, 2001 rules
//                             looked at by 2000 elements: refused.
//   svgGeometryRewritten      the numbers written again (d, points, a dash array, the viewBox of the root and of a
//                             symbol, the width and the height of the root: "96abcpx" as "96px"), a symbol without
//                             a viewBox drawn as before, only the first stop, no preserveAspectRatio of the root.
//   svgTextBounds             MAXIMUM_TEXT_CHARACTERS with the uses counted; the steps of the texts, of the tspans,
//                             of the line breaks (each one character) and of the characters of a textArea by hand,
//                             at the bound and one over; a font-family of 257 characters left out.
//   svgTextOutlineAsQt        a text in a font of the test (Liberation Sans of the resources of the library): the
//                             outline of the fill (the layout of the engine) is Qt's own outline of the same items
//                             (the layout of QSvgText::draw_helper drawn by the test, each item by the default
//                             QPaintEngine::drawTextItem), point by point - plain, small capitals asked, anchored in
//                             the middle, a tspan of another size, right to left beside left to right.
//   svgTextStrokeLeftOut      a stroked text: its fill only, no stroke written (stroke="none"), one text counted; a
//                             stroke of a group around a text (the rectangle beside keeps it), of a tspan; a stroked
//                             text of a font, which forbids embedding (fsType 0x0002 of the test font): nothing of it.
//   svgNestedUsesDrawnWhole   four levels of ten uses refused (Qt would draw 237 of 10 000 rectangles), three placed
//                             (1000 paths); the largest chains Qt draws whole placed whole (262 uses at the level 4,
//                             263 at the level 5) and one more refused; the count starts again at every use of the
//                             document; a use naming nothing is not counted.
//   svgInvisiblePolygonLeftOut  a polygon of 1 000 001 points with a fill of the opacity 0 and no stroke left out,
//                             the square beside it placed; with a visible fill: refused.
//   svgTextWithoutOutlines    (a platform, whose default font has no table "head": offscreen) a glyph box of 1024
//                             taken and of 1025 left out with droppedTexts; the sum of the boxes over
//                             MAXIMUM_TRACED_PIXELS: the second text left out.
//   svgValuesBounded          a value of 4097 characters (an attribute, a transform, an identifier, a reference)
//                             left out; a condition of 1025 characters of a child of a switch: the child never
//                             chosen; conditions outside of a switch not written; a viewBox of three numbers written
//                             as it is, a long one refused.
// Mutations to name: the element image written; the target of a use not followed (in the draw, in the bounds); the
// identifier xml:id not taken; a marker, a pattern written; a group opacity written; the characters of a text not
// weighed or not counted; a line break not weighed; the characters of a textArea weighed as those of a text; the
// bound of the nesting, of the gradient chain, of the written elements left out; a symbol or a switch weighed as a
// group; the term of a document without a viewBox left out; a viewBox assumed for every root; the term of the parse
// left out; the width of the root copied as it is; the path data copied as they are; every stop written; the
// viewBox of a symbol not written; the capitalization of the font kept; the default drawTextItem called; the bounds
// of a font without outlines left out; the gzip check left out; the y axis not flipped; a part of a drawing returned
// over the limit; the nested uses not followed, a use naming nothing counted, the 2 x level of Qt's bound left out;
// the stroke of a text written, of a tspan written; the painted test of a polygon left out; two walks of the bounds
// of a document without a viewBox, a size in percent not weighed.

/// One painted path of a vector picture (a plain value)
struct PDFContentVectorPath
{
    PDFContentPath path;                    ///< In the space of the picture: points, the origin at its lower left corner, y up
    std::optional<QColor> fillColor;        ///< sRGB, opaque (the opacity is fillOpacity); no value: not filled
    std::optional<QColor> strokeColor;      ///< No value: not stroked
    bool isFillEvenOdd = false;
    PDFReal fillOpacity = 1.0;              ///< 0 ... 1
    PDFReal strokeOpacity = 1.0;
    PDFReal lineWidth = 1.0;                ///< In the units of the space of the picture
    PDFInteger lineCap = 0;                 ///< 0 butt, 1 round, 2 projecting square
    PDFInteger lineJoin = 0;                ///< 0 miter, 1 round, 2 bevel
    PDFReal miterLimit = 10.0;              ///< The miter limit of PDF (the ratio of the miter length to the line width), converted from Qt's
    PDFLineDashPattern dash;                ///< In the units of the space of the picture
};

/// A vector picture read from an SVG file: what the command AddImage places as a group of paths.
///
/// Threads and ownership: an immutable value after readSvg; shared by std::shared_ptr<const> between the tool, the
/// command and the undo stack.
struct PDFContentVectorPicture
{
    std::vector<PDFContentVectorPath> paths;    ///< In the order they are painted
    QSizeF size;                                ///< The size of the picture in points
    QString fileName;                           ///< The name shown; may be empty
    int droppedPictures = 0;                    ///< Raster parts left out (the images of the SVG)
    int droppedTexts = 0;                       ///< Texts left out (a font, which forbids embedding; a font without outlines beyond its bounds: item 6)
    int approximatedFills = 0;                  ///< Gradients and patterns painted by one color or left out
    int ignoredClips = 0;                       ///< Paths painted without the clipping path of the SVG
    int droppedEffects = 0;                     ///< Effects left out by the check pass (item 2: patterns, masks, filters, markers, group opacities, rules)
    int droppedTextStrokes = 0;                 ///< Texts, whose stroke the check pass left out (item 6: the outline of a text is never drawn)
};

using PDFContentVectorPicturePointer = std::shared_ptr<const PDFContentVectorPicture>;

/// What the bytes written by the check pass are for (the head of this file, item 2)
enum class PDFContentSvgPurpose
{
    Paths,      ///< readSvg: the picture is read into paths
    Picture     ///< QSvgRenderer draws the bytes with a painter: raster pictures, whole gradients and strokes of texts stay
};

/// What the check pass gives QSvgRenderer (the head of this file, item 2)
struct PDFContentSvgCheckResult
{
    QByteArray data;            ///< The SVG written for Qt; empty when the file is refused
    QString errorText;          ///< The translated reason of a refusal
    int leftPictures = 0;       ///< Images left out
    int leftEffects = 0;        ///< Effects left out (item 2)
    int leftTextStrokes = 0;    ///< Texts with a stroke (their own, of a tspan or of a container around them), which is left out (item 6)
};

/// Reads an SVG file into paths (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentPaintDevice
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentPaintDevice)

public:
    PDFContentPaintDevice() = delete;

    /// Limits (the head of this file)
    static constexpr qsizetype MAXIMUM_SIZE = qsizetype(16) * 1024 * 1024;  ///< Bytes of the file
    static constexpr size_t MAXIMUM_PATHS = 99999;          ///< Paths of a picture: with their group PDFContentCommand::MAXIMUM_NODES_OF_COMMAND nodes
    static constexpr size_t MAXIMUM_SEGMENTS = 1000000;     ///< Segments of all paths together
    static constexpr size_t MAXIMUM_ELEMENTS = 1000000;     ///< Elements of the XML
    static constexpr size_t MAXIMUM_WRITTEN_ELEMENTS = 250000;  ///< Elements the check pass writes: each is a node of Qt's tree (0.8 - 1.1 KB measured) for the whole render
    static constexpr quint64 MAXIMUM_DRAWINGS = 20000000;   ///< The steps of all the walks of Qt over the document (item 2: a step is about 0.1 microseconds)
    static constexpr int RENDER_SIZE = 1000;                ///< The longer side of the render target
    static constexpr int MAXIMUM_DEPTH = 1024;              ///< Open elements (Qt stops at 2048)
    static constexpr quint64 MAXIMUM_ENTITY_CHARACTERS = quint64(16) * 1024 * 1024;   ///< Characters all references of internal entities may expand to
    static constexpr quint64 MAXIMUM_STYLE_WORK = 4000000;  ///< Rules looked at and declarations applied, all elements together
    static constexpr qsizetype MAXIMUM_WRITTEN_SIZE = 2 * MAXIMUM_SIZE;     ///< Bytes the check pass writes for Qt
    static constexpr int MAXIMUM_DASH_ENTRIES = 64;         ///< Numbers of a dash array
    static constexpr qsizetype MAXIMUM_VALUE_LENGTH = 4096; ///< Characters of a value the check pass copies (an attribute, a property)
    static constexpr int MAXIMUM_NESTING = 32;              ///< Nested nodes Qt recurses along, the targets of the uses followed (QtSvg::renderingMaxNestedNodes: Qt draws no deeper)
    static constexpr int MAXIMUM_GRADIENT_CHAIN = 16;       ///< References of gradients in a chain (xlink:href)
    static constexpr quint64 MAXIMUM_TEXT_CHARACTERS = 20000;   ///< Characters of all texts, the targets of the uses counted at every use
    static constexpr int MAXIMUM_STYLE_RULES = 65536;       ///< Selectors of all style sheets
    static constexpr qsizetype MAXIMUM_FONT_FAMILY_LENGTH = 256;    ///< Characters of a font-family
    static constexpr double MAXIMUM_TRACED_FONT_SIZE = 1024.0;      ///< The pixel size of a font without outlines, whose glyphs the device takes (a bitmap of that size squared a glyph)
    static constexpr double MAXIMUM_TRACED_PIXELS = 1.0e8;          ///< The pixels of all such bitmaps of a picture (4 nanoseconds a pixel measured)
    static constexpr int MAXIMUM_GRADIENT_STOPS = 64;       ///< Stops of a gradient drawn by a painter (Qt adds a stop by a search and a copy of the stops before it)
    static constexpr qint64 MAXIMUM_PICTURE_PIXELS = qint64(64) * 1024 * 1024;  ///< Pixels of all pictures of an SVG drawn by a painter (256 MB decoded, the limit of Qt for one picture)
    static constexpr quint64 PICTURE_PIXELS_PER_STEP = 8;   ///< Pixels of a picture drawn in one step
    static constexpr quint64 STROKE_WEIGHT = 4;             ///< Steps of an element of a shape, when Qt computes its bounds (QPainterPathStroker)
    static constexpr quint64 CHARACTER_WEIGHT = 256;        ///< Steps of a character of a text (shaping, outline) and of a line break of a textArea (a paragraph)
    static constexpr quint64 AREA_CHARACTER_WEIGHT = 512;   ///< Steps of a character of a textArea (Qt breaks it into lines: 50 microseconds a character measured at 20 000 lines)
    static constexpr quint64 TEXT_WEIGHT = 512;             ///< Steps of a text or a tspan besides its characters (its fonts)
    static constexpr quint64 PARSE_WEIGHT = 48;             ///< Steps of a written element in the parse of Qt, with the warning Qt writes for one it cannot use (a use or a fill, which names nothing: 4.6 microseconds measured)

    /// The check pass of item 2: the bytes Qt gets, or a refusal. Any thread; no file is read.
    static PDFContentSvgCheckResult checkSvg(const QByteArray& data, PDFContentSvgPurpose purpose = PDFContentSvgPurpose::Paths);

    /// Loads an SVG, which is drawn with a painter: \p renderer gets only the bytes the check pass writes for a picture
    /// \returns false, when the check pass or the renderer refuses the bytes
    static bool loadSvg(QSvgRenderer* renderer, const QByteArray& data);

    /// Reads an SVG.
    /// \param data The bytes of the file
    /// \param fileName The name shown (may be empty)
    /// \param errorText Translated reason of a refusal
    /// \returns nullptr with \p errorText, when the file is refused or draws no path. The body of the skeleton
    ///          refuses everything ("SVG files cannot be placed yet.").
    static PDFContentVectorPicturePointer readSvg(const QByteArray& data, const QString& fileName, QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTPAINTDEVICE_H
