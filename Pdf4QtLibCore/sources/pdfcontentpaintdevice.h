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

namespace pdf
{

// Edit Content, stage E3, package P33 (SVG). Plan: zadani_jadro.md 4.9 ("SVG": QSvgRenderer draws into a device,
// which makes Path nodes in a group; the text of the SVG goes to paths), zadani_overeni.md 6.2 (16 MiB, 100 000
// paths), 6.3 (a QPainterPath never leaves its thread). The picture read here is placed by the command AddImage of
// pdfcontentcommands_images.h as one Group of Path nodes.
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
//      only without AssumeTrustedSource) - a file of a few kilobytes can ask for 10^10 drawings.
//  (e) http and https are never fetched (QImage opens files only); a CSS @import is parsed and ignored.
//  (f) A filter, a mask, and an opacity below 1 on a group with more children are drawn into an off-screen QImage
//      first (QSvgNode::draw, drawIntoBuffer), whose size is the bounds of the node under the transform of the
//      painter: a huge viewBox does not allocate by itself, the target rectangle of the render decides. Each buffer
//      is refused by Qt above QImageReader::allocationLimit (256 MB). Such a node reaches the paint engine as a
//      picture, not as paths.
//  (g) More than 2048 open elements stop the parse (unfinishedElementsLimit).
//
// So the options alone are not enough. readSvg does this, in this order, and nothing else touches the bytes:
//  1. Limits of the bytes: empty - refused; more than MAXIMUM_SIZE (16 MiB) - refused; the gzip magic 1F 8B -
//     refused ("A compressed SVG file cannot be placed."): (c).
//  2. The check pass: one QXmlStreamReader over the bytes with setNamespaceProcessing(false) - the names as Qt's
//     handler sees them - and no entity resolver (an external entity is never read; the internal ones are bounded by
//     QXmlStreamReader::entityExpansionLimit). It refuses the file ("The SVG file refers to another file." /
//     "The SVG file is too complex." / "The SVG file cannot be read."), when it meets
//       - a processing instruction with the target xml-stylesheet: (b);
//       - an element image, whose reference (xlink:href, else href), trimmed, does not begin with "data:": (a). An
//         image with a data URL is allowed - it is inside of the bytes - and is drawn as a picture, which the device
//         drops (item 5);
//       - more than MAXIMUM_ELEMENTS elements, an XML error, a first element, which is not svg;
//       - a drawing weight above MAXIMUM_DRAWINGS: the weight of an element is 1 + the weights of its children, the
//         weight of a use is the weight of its target (the element with that id; 1 without one). It is computed after
//         the pass over the array of the elements (parent, id, target) without recursion, each element once (a memo),
//         with a "being computed" mark - a cycle is refused: (d).
//     The pass keeps one small record per element and no text.
//  3. The render: QSvgRenderer with setOptions(QtSvg::DisableSMILAnimations | QtSvg::DisableCSSAnimations) - never
//     AssumeTrustedSource (the nesting limit of 32 stays), not Tiny12FeaturesOnly (symbols are used by ordinary
//     files) - setAnimationEnabled(false), load(the same bytes). load false: refused. Because the bytes passed the
//     check pass, Qt finds no reference to a file in them: nothing outside of the given bytes is read. Fonts of the
//     system are read to draw the text of the SVG (item 6).
//  4. The size: the default size of the renderer (its width / height or its viewBox, in the pixels of CSS: 96 a
//     inch) x 72 / 96 points; not finite, <= 0 or above 14 400 points a side: scaled into 3 ... 14 400 points with
//     its ratio (PDFImagePageFactory::getBoundedSize). The render target is the rectangle (0, 0, w, h) scaled so that
//     its longer side is at most RENDER_SIZE units - so every off-screen buffer of (f) has at most
//     (1.2 x RENDER_SIZE)^2 pixels - and the recorded coordinates are scaled back to points.
//  5. The device (PDFContentPaintDevice, a QPaintDevice with its own QPaintEngine; the pattern is
//     PDFContentEditorPaintEngine of pdfpagecontenteditorcontentstreambuilder.h): every painted QPainterPath becomes
//     one PDFContentVectorPath - its elements converted at once to a PDFContentPath in the space of the picture
//     (points, the y axis UP: the y of Qt is flipped by the height), with the pen, the brush and the opacity of the
//     state of the painter: fill = the color of a solid brush (a gradient: the color of its first stop, counted in
//     approximatedFills; a texture or a pattern: no fill, counted), the fill rule of the path, stroke = the color of a
//     solid pen with its width (a cosmetic pen: 1 unit), cap, join, miter limit and dash (in units of the width, as
//     Qt gives them, multiplied by the width), each opacity = the opacity of the painter x the alpha of the color.
//     A path without a fill and without a stroke, or fully transparent, is left out. Rectangles, ellipses, lines and
//     polygons arrive as paths (the engine declares no other primitive). The clip of the painter is ignored
//     (ignoredClips counts the paths painted under a clip other than the whole picture). Pictures (drawImage,
//     drawPixmap, drawTiledPixmap: the data URL images and the buffers of (f)) are dropped and counted
//     (droppedPictures). The QPainterPath objects never leave the call.
//     Bounds while drawing: at most MAXIMUM_PATHS paths and MAXIMUM_SEGMENTS segments together; over either the
//     device stops recording and readSvg refuses the file ("The SVG file is too complex.") - never a part of a
//     drawing.
//  6. Text: Qt draws it with a font of the system; the engine takes it as the outline path of its glyphs (the default
//     QPaintEngine::drawTextItem). A font, whose OS/2 table forbids embedding (PDFContentFontProvider::
//     isEmbeddingPermitted over QRawFont::fontTable("OS/2")), is not turned into outlines: the text is left out and
//     counted (droppedTexts), as the fallback fonts of the text refuse such a font (zadani_overeni.md 6.4, S-68).
//  7. The result has no node: the picture is plain data; the command places it (pdfcontentcommands_images.h).
//
// Thread: readSvg runs in one thread from the bytes to the result (QSvgRenderer, QPainter and every QPainterPath are
// local to the call); it needs a QGuiApplication (fonts). The GUI calls it in the GUI thread at the placement; the
// time is bounded by MAXIMUM_DRAWINGS drawings.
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
//   svgExternalImageRefused   <image xlink:href="C:/x.png">, href="x.png", href="\\\\host\\share\\x.png",
//                             href="http://example.com/x.png": each refused by the check pass; the row also proves
//                             that no file is opened - the href names a file the test has created, and the picture of
//                             that file never appears (the row is refused before Qt sees the bytes).
//   svgStylesheetRefused      <?xml-stylesheet type="text/css" href="style.css"?>: refused.
//   svgDataImageDropped       an image with a data: URL: accepted, droppedPictures 1, the paths around it present.
//   svgGzipRefused            bytes beginning 1F 8B.
//   svgUseBomb                ten levels of groups, each used ten times by the next: refused by the weight
//                             (10^10 > MAXIMUM_DRAWINGS) in the check pass - the row must end within the time limit
//                             of a unit test; a cycle of use: refused.
//   svgUseAllowed             one symbol used three times: three paths.
//   svgHugeViewBox            viewBox="0 0 1e9 1e9" with one rectangle: the size bounded to 14 400 points, one path,
//                             finite coordinates.
//   svgLimits                 MAXIMUM_PATHS + 1 rectangles: refused (the file is made by the test in memory: about
//                             4 MB of text); more than MAXIMUM_SIZE bytes: refused by the length alone - the row
//                             gives a QByteArray of MAXIMUM_SIZE + 1 zero bytes (16 MiB: allowed).
//   svgNotSvg                 an XML with another root, a text, an empty array.
// Mutations to name: the check of image left out; the check of the processing instruction left out; the weight of
// use counted as 1; the gzip check left out; the y axis not flipped; a part of a drawing returned over the limit.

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
    int droppedPictures = 0;                    ///< Raster parts left out
    int droppedTexts = 0;                       ///< Texts left out (a font, which forbids embedding)
    int approximatedFills = 0;                  ///< Gradients and patterns painted by one color or left out
    int ignoredClips = 0;                       ///< Paths painted without the clipping path of the SVG
};

using PDFContentVectorPicturePointer = std::shared_ptr<const PDFContentVectorPicture>;

/// Reads an SVG file into paths (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentPaintDevice
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentPaintDevice)

public:
    PDFContentPaintDevice() = delete;

    /// Limits (zadani_overeni.md 6.2; the head of this file)
    static constexpr qsizetype MAXIMUM_SIZE = qsizetype(16) * 1024 * 1024;  ///< Bytes of the file
    static constexpr size_t MAXIMUM_PATHS = 99999;          ///< Paths of a picture: with their group PDFContentCommand::MAXIMUM_NODES_OF_COMMAND nodes
    static constexpr size_t MAXIMUM_SEGMENTS = 1000000;     ///< Segments of all paths together
    static constexpr size_t MAXIMUM_ELEMENTS = 1000000;     ///< Elements of the XML
    static constexpr quint64 MAXIMUM_DRAWINGS = 1000000;    ///< The drawing weight of the document (the expansion of use)
    static constexpr int RENDER_SIZE = 1000;                ///< The longer side of the render target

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
