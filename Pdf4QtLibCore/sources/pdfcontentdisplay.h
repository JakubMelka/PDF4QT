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

#ifndef PDFCONTENTDISPLAY_H
#define PDFCONTENTDISPLAY_H

#include "pdfblendfunction.h"
#include "pdfcontentnode.h"
#include "pdffont.h"
#include "pdfpagecontentprocessor.h"

#include <QColor>
#include <QImage>
#include <QLineF>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace pdf
{
class PDFCMS;
class PDFContentFontProvider;
class PDFDocument;
class PDFICCProfileCache;
class PDFOperationControl;

// Edit Content, stage E1, package P10: the display queries of the core - what the canvas of the tool
// draws from (pe1_skeleton_notes.md 8.4, items 1 - 7 and 9). Plan: zadani_gui.md 4.14 - 4.17,
// zadani_jadro.md 4.2, 4.7, zadani_overeni.md 6.2, 6.3.
//
// Threads and ownership of every type of this header: plain immutable values (numbers, QColor,
// QTransform with its type computed, PDFContentPath, PDFObject values, QImage) and shared pointers
// to const data, which co-own what they point to (the realized fonts, whose glyph outlines the text
// points to). A result is made in any thread and read by any number of threads; nothing of it needs
// the GUI thread, an event loop, a QPainterPath or a cache of the caller after the call. Every
// function of PDFContentDisplay is reentrant: it reads the immutable container and, where it takes
// one, the document, the color management and the ICC cache, which must outlive the call only.

/// What a display query needs besides the container. Raw pointers of the caller: they must outlive
/// the call only; nothing of the result points to them.
struct PDFContentDisplayContext
{
    /// The document of the container. nullptr: a color of an override in a space, which is no
    /// device space, stays unconverted (PDFContentDisplayColor::Kind::Unconverted), and the boxes
    /// of a form use and of a shading are the boxes the builder measured.
    const PDFDocument* document = nullptr;

    /// Color management of the conversion of the colors of an override; nullptr = the generic
    /// conversion (PDFCMSGeneric). The colors of the builder are converted already (with the color
    /// management of the session, when it built the container).
    const PDFCMS* cms = nullptr;

    /// Decoded ICC profiles of the document; may be nullptr
    const PDFICCProfileCache* iccProfileCache = nullptr;

    /// The new objects of the session by their provisional references (PDFContentEditSnapshot::
    /// newObjects): a pattern, which exists only in the session (the copy of rule R-5 made when an
    /// object is moved, ISO 32000-2, 8.7.3.1), is read from here. nullptr: the document only (a
    /// pattern of a moved object is not found then).
    const std::map<PDFObjectReference, PDFObject>* newObjects = nullptr;

    /// The fallback fonts of the session (PDFContentEditSession::getFontProvider): a glyph of a text
    /// show in a Type 3 font of this provider (new and typed text, zadani.md QE.1; the font named by
    /// the symbolic state of the show and equal to PDFContentFontProvider::getFont of that
    /// reference) gets the outline of its glyph procedure (PDFContentFontProvider::getGlyphPath),
    /// filled by the nonzero winding number rule as the procedure fills it. The provider is used in
    /// the thread of its session only: a caller in another thread leaves it nullptr, and the glyphs
    /// of such a font are drawn as the glyphs of a Type 3 font of the document then (the outlines
    /// collected from their glyph procedures, getText; stage E2, fix package FX11).
    const PDFContentFontProvider* fontProvider = nullptr;
};

/// One level of a path of uses: a content, which draws the next container of the path (zadani_gui.md
/// 4.15: the scene draws an isolated form in place, under the matrix of its use).
struct PDFContentDisplayUse
{
    PDFContentContainerPointer container;   ///< The content, which draws the next container (the page for the first level)
    PDFContentNodeId node;                  ///< The FormUse of the next container (a form), or the node painted with the pattern of the next container (a pattern cell)
};

/// A path of uses from the outer content (index 0, usually the page) down to the content, which draws
/// the container of a query. Empty = the default space of the container itself.
using PDFContentDisplayUsePath = std::vector<PDFContentDisplayUse>;

/// A fill or a stroke color as the canvas draws it
struct PDFContentDisplayColor
{
    enum class Kind
    {
        Color,          ///< \p color is the display color
        Pattern,        ///< A pattern (\p patternObject): \p color is the converted color of an uncolored tiling pattern (/PaintType 2), an invalid QColor for every other pattern
        Unconverted     ///< A color of an override, which this query cannot convert (\p value): a space other than DeviceGray, DeviceRGB, DeviceCMYK without a document in the context, a space the document cannot create, or a wrong number of components
    };

    Kind kind = Kind::Color;
    QColor color;                   ///< An opaque RGB color (the alpha is PDFContentDisplayState::alphaFilling / alphaStroking)
    PDFContentColorValue value;     ///< The color as the override sets it; empty for a color of the builder
    PDFObject patternObject;        ///< Pattern: the pattern as the content names it (a reference; a provisional reference of a copy of R-5)
    bool isOverridden = false;      ///< The color comes from the effective override of the node
};

/// The state, with which the written content draws a node: the state of the builder at the beginning
/// of the node (PDFContentNode::getState) with the effective override applied
/// (PDFContentContainer::getEffectiveOverride: the own override of the node and the wraps of its
/// ancestors). Values of PDF (not of Qt) except the cap and the join.
struct PDFContentDisplayState
{
    /// The space of the node -> the target space: T x CTM (T = the transform of the effective
    /// override, CTM = the matrix of the state of the node), followed by the matrix of the container
    /// to the target space (getContainerMatrix) when a path of uses is given
    QTransform matrix;

    PDFReal lineWidth = 1.0;                        ///< In the space of the node; 0 = the thinnest line of the device
    PDFLineDashPattern dashPattern;
    Qt::PenCapStyle lineCap = Qt::FlatCap;
    Qt::PenJoinStyle lineJoin = Qt::MiterJoin;
    PDFReal miterLimit = 10.0;
    PDFReal alphaStroking = 1.0;
    PDFReal alphaFilling = 1.0;
    BlendMode blendMode = BlendMode::Normal;
    TextRenderingMode textRenderingMode = TextRenderingMode::Fill;
    PDFContentDisplayColor fillColor;
    PDFContentDisplayColor strokeColor;
    bool hasSoftMask = false;                       ///< A soft mask is in effect (the canvas does not draw it, zadani_gui.md 4.15)
    PDFOverprintMode overprintMode;                 ///< Not drawn by the canvas (KE.11)

    /// The properties the effective override sets (the others are the values of the builder)
    PDFContentStatePropertySet overriddenProperties;
};

/// The box of a node
struct PDFContentDisplayBox
{
    QRectF box;                 ///< In the target space; empty, when nothing is painted or the extent is unknown
    bool isValid = false;       ///< The node exists and the matrices on the way can be used (else \p box is empty)
    bool isUnknown = false;     ///< The node paints something of an unknown extent: an Opaque node without a box of the builder, a Shading without /BBox outside of every clip, a form use without a box (also a node with such a node below it)
};

/// One glyph of a text for drawing
struct PDFContentDisplayGlyph
{
    /// The outline (in the glyph space), owned by a realized font of PDFContentDisplayText::realizedFonts
    /// or, for a glyph of a Type 3 font - a fallback font of the session (PDFContentDisplayContext::
    /// fontProvider) or a font of the document, whose glyph procedure is run (getText) - by
    /// PDFContentDisplayText::glyphOutlines (valid as long as the text lives); nullptr = no outline: a
    /// glyph of a Type 3 font, which keeps its cell (a colored glyph, a procedure the outline cannot
    /// give, no document in the context), a glyph missing in the font program, a font, which was not
    /// realized - the canvas draws \p cell. An empty outline paints nothing (the glyph of a space).
    const PDFGlyphOutline* outline = nullptr;

    /// The advance cell in the glyph space: x from 0 to w0 x |Tfs| (w0 of PDFContentTextLayout::getWidth; the
    /// move of the text matrix, when the dictionary has no width), y from -0.2 |Tfs| to |Tfs| (as the
    /// builder measures a glyph without an outline); normalized. A font of the vertical writing mode
    /// (ISO 32000-2, 9.7.4.3): y from 0 to w1 x |Tfs| (the vertical displacement w1 of /W2, else of
    /// /DW2, -1 by default: downward), x from -|Tfs| / 2 to |Tfs| / 2 in the text space (divided by
    /// |Th| in the glyph space) - centered on the origin, where the glyph is placed
    QRectF cell;

    /// Glyph space -> target space: [Th x s 0 0 s 0 Ts] x Tm x (the matrix of the display state of
    /// the text show). The glyph space is the space of the realized font (text space scaled by
    /// |Tfs|, s = the sign of Tfs, Th = Tz / 100, Ts = the rise), as PDFContentTextItem::outline.
    QTransform matrix;

    /// Text space of the glyph (Tm before the glyph, no font size, no scaling, no rise) -> target space
    QTransform textMatrix;

    QByteArray codeBytes;               ///< The bytes of the character code (1 to 4)
    unsigned int code = 0;              ///< The bytes as a big-endian number
    QString unicode;                    ///< Its text (PDFContentTextLayout::getUnicode); empty = no Unicode value
    size_t run = 0;                     ///< Index of its text show in PDFContentDisplayText::runs
    size_t itemIndex = 0;               ///< Index of its item in the text items of the show (PDFContentNode::Data::textItems)
};

/// One text show (Tj, TJ, ', ") of a text object with the state it is drawn with
struct PDFContentDisplayTextRun
{
    PDFContentNodeId node;              ///< The TextShow
    PDFContentDisplayState state;       ///< Its display state (colors, rendering mode, line width of a stroked text)
    size_t firstGlyph = 0;              ///< Its glyphs in PDFContentDisplayText::glyphs
    size_t glyphCount = 0;
    bool isType3 = false;               ///< A Type 3 font: the rendering mode does not apply (ISO 32000-2, 9.3.6; zadani_jadro.md 4.7)
    bool isVertical = false;            ///< A font of the vertical writing mode (/WMode 1)
    bool isInvisible = false;           ///< Rendering mode 3 (Invisible), not a Type 3 font
    bool isClipping = false;            ///< Rendering mode 4 - 7, not a Type 3 font
    bool isComplete = true;             ///< PDFContentNode::Data::isTextComplete: the positions are those of the standard
};

/// A line of a text: consecutive glyphs on one base line (definition: PDFContentDisplay::getText)
struct PDFContentDisplayTextLine
{
    size_t firstGlyph = 0;
    size_t glyphCount = 0;
    QTransform matrix;                  ///< The line space (the text space of its first glyph) -> target space
    QRectF rectangle;                   ///< In the line space: the union of the outline boxes and of the cells of its glyphs
    QRectF boundingBox;                 ///< In the target space: the union of the glyph boxes (outline box, else the cell)
    QLineF baseline;                    ///< In the target space: from the origin of the first glyph to the end of the cell of the last one (vertical: to the origin of the last one), at the rise 0
    bool isVertical = false;            ///< A column of a font of the vertical writing mode
    bool isInvisible = false;           ///< Every glyph of the line is of a run with isInvisible
    bool isClipping = false;            ///< A glyph of the line is of a run with isClipping
};

/// The text of a text object for drawing. Threads and ownership: immutable once made; it co-owns the
/// realized fonts its outlines belong to, so it is read by any thread as long as it lives.
struct PDFContentDisplayText
{
    PDFContentNodeId node;                              ///< The TextObject
    std::vector<PDFRealizedFontPointer> realizedFonts;  ///< Keeps the outlines of the glyphs alive
    std::vector<std::shared_ptr<const PDFGlyphOutline>> glyphOutlines;  ///< Keeps the outlines of the glyphs of the Type 3 fonts alive (the fallback fonts of the session: one per code and font size of a show; the fonts of the document: one per font, code and font size of the text) - plain immutable data
    std::vector<PDFContentDisplayTextRun> runs;        ///< The text shows in the order of the content
    std::vector<PDFContentDisplayGlyph> glyphs;         ///< The glyphs in the order of the content (spacers are not glyphs)
    std::vector<PDFContentDisplayTextLine> lines;       ///< The lines in the order of their first glyphs; every glyph is in exactly one
    QRectF boundingBox;                                 ///< In the target space: the union of the glyph boxes
    bool isInvisible = false;                           ///< Every run is invisible (and there is a glyph)
    bool isClipping = false;                            ///< A run clips

    /// Glyphs of a Type 3 font of the document, which are colored (ISO 32000-2, 9.6.4, Table 111: d0
    /// with a color operator, gs, a shading or an image, which is no mask) and keep their cells:
    /// drawing them needs a picture of each glyph (stage E2, fix package FX11)
    size_t coloredGlyphCount = 0;
};

using PDFContentDisplayTextPointer = std::shared_ptr<const PDFContentDisplayText>;

/// Options of the decoding of an image for the display (item 4)
struct PDFContentDisplayImageOptions
{
    /// Most pixels of the result (zadani_overeni.md 6.2: 4 megapixels); a larger image is decoded and
    /// scaled down to fit, keeping its aspect ratio
    qint64 maximumPixels = 4000000;

    /// The page the image is shown on: the processor needs a page (the resources a form or a pattern
    /// cell without /Resources of its own inherits). Ignored for a page container (its own index).
    PDFInteger pageIndex = -1;

    const PDFCMS* cms = nullptr;                        ///< Color management; nullptr = the generic one
    const PDFICCProfileCache* iccProfileCache = nullptr; ///< May be nullptr

    /// The new objects of the session (PDFContentDisplayContext::newObjects; must outlive the call,
    /// the worker holds the snapshot, whose map it is): the patterns of moved objects
    const std::map<PDFObjectReference, PDFObject>* newObjects = nullptr;
};

/// The decoded image of an Image node
struct PDFContentDisplayImage
{
    enum class Status
    {
        Decoded,        ///< \p image is the picture
        NotImage,       ///< The node is no Image node, or the container or the document is missing
        TooLarge,       ///< /Width x /Height of the image or of its mask above MAXIMUM_DECODED_PIXELS (or not positive), or the size in the JPEG / JPEG 2000 data too large: refused before any decoding
        Failed,         ///< The image cannot be decoded (\p errorText), also JPEG / JPEG 2000 data refused by their header (decodeImage)
        Canceled        ///< The operation control canceled the work
    };

    Status status = Status::NotImage;
    QImage image;               ///< Decoded: at most maximumPixels pixels; ARGB32 premultiplied; row 0 is the top of the image (v = 1 of the unit square)
    QSize sourceSize;           ///< /Width and /Height of the image
    QTransform matrix;          ///< The unit square of the image -> the default space of the container (the matrix of the display state of the node)
    bool isImageMask = false;   ///< A stencil mask: painted with the fill color of the display state of the node
    QString errorText;          ///< Failed: a translated reason
};

/// A clipping path in effect for a node (item 5)
struct PDFContentDisplayClip
{
    PDFContentNodeId node;                  ///< The node, which sets the clip: a Path with W / W*, or a TextObject, which clips by text
    PDFContentPath path;                    ///< The path in the default space of the container (empty for a text clip)
    Qt::FillRule fillRule = Qt::WindingFill;
    bool isText = false;                    ///< A clip by text: the glyphs of getText of \p node, whose runs clip
};

/// The clipping paths a node is drawn under inside of its container
struct PDFContentDisplayClipChain
{
    std::vector<PDFContentDisplayClip> clips;   ///< In the order of the content; the clip region is their intersection
    bool isValid = false;                       ///< The node exists
    bool isUnknown = false;                     ///< An Opaque node before the node may have changed the clip (its leak is unknown)
};

/// Counts of a container for the notice of a complex page (item 6)
struct PDFContentDisplayCounts
{
    size_t nodeCount = 0;           ///< Every node (PDFContentContainer::getNodeCount)
    size_t pathCount = 0;           ///< Path nodes
    size_t pathSegmentCount = 0;    ///< The segments of all Path nodes (PDFContentPath::getSegments; a rectangle is 5)
    size_t glyphCount = 0;          ///< Glyph items of all TextShow nodes
    size_t imageCount = 0;          ///< Image nodes
};

/// A shading for the display (item 7)
struct PDFContentDisplayShading
{
    enum class Status
    {
        Done,
        NotShading,         ///< Neither a Shading node nor a node painted with a shading pattern; or the container or the document is missing
        NotImplemented,     ///< Not returned any more (every type is drawn since the fix package FX1 of stage E1); kept for the callers
        TooLarge,           ///< A mesh above MAXIMUM_MESH_TRIANGLES (refused while it is meshed, before it is painted), or no picture fits the limit of pixels
        Failed,             ///< The shading cannot be read or meshed (\p errorText), or the extent of its picture is empty
        Canceled
    };

    enum class Kind
    {
        Axial,              ///< A linear gradient: \p start, \p end, \p stops
        Radial,             ///< A radial gradient: \p start, \p startRadius, \p end, \p endRadius, \p stops
        Picture             ///< Another type (1 function based, 4 - 7 meshes): \p picture over \p pictureRectangle
    };

    struct Stop
    {
        PDFReal position = 0.0;     ///< 0 ... 1 along the domain
        QColor color;               ///< The display color
    };

    Status status = Status::NotShading;
    Kind kind = Kind::Axial;
    QTransform matrix;              ///< Shading space -> the default space of the container
    QPointF start;
    QPointF end;
    PDFReal startRadius = 0.0;
    PDFReal endRadius = 0.0;
    bool extendStart = false;
    bool extendEnd = false;
    std::vector<Stop> stops;        ///< At most MAXIMUM_GRADIENT_STOPS
    QColor backgroundColor;         ///< /Background of a shading pattern (invalid without one; a picture has it painted already)
    QImage picture;                 ///< Picture: the shading painted (ARGB32 premultiplied, opaque colors, transparent where it paints nothing; row 0 is the top of \p pictureRectangle)
    QRectF pictureRectangle;        ///< Picture: the rectangle of the picture in the default space of the container (the box of the node, see getShading)
    QString errorText;
};

/// The cell of a tiling pattern for the display (item 7)
/// A cell of a tiling pattern as an edit session has it (PDFContentDisplay::writeSessionCell): the content the writer of
/// the editor gives and the resources the cell is painted with. A plain value.
struct PDFContentDisplaySessionCell
{
    QByteArray content;
    PDFObject resources;
};

/// The cells an edit session has changed: the reference of the pattern -> its cell (immutable, given to a job)
using PDFContentDisplaySessionCells = std::map<PDFObjectReference, PDFContentDisplaySessionCell>;
using PDFContentDisplaySessionCellsPointer = std::shared_ptr<const PDFContentDisplaySessionCells>;

struct PDFContentDisplayTilingCell
{
    enum class Status
    {
        Done,
        NotTilingPattern,   ///< The node is not painted with a tiling pattern; or the container or the document is missing
        NotImplemented,
        TooLarge,
        Failed,
        Canceled
    };

    Status status = Status::NotTilingPattern;
    QImage picture;                 ///< One cell (/BBox of the pattern), at most maximumPixels
    QRectF cellRectangle;           ///< /BBox in the pattern space
    QTransform matrix;              ///< Pattern space -> the default space of the container (/Matrix of the pattern)
    PDFReal xStep = 0.0;
    PDFReal yStep = 0.0;
    QString errorText;
};

/// Display queries over an immutable container (static functions only). Plan: pe1_skeleton_notes.md
/// 8.4; the brief of package P10 (pe1_p10.md).
class PDF4QTLIBCORESHARED_EXPORT PDFContentDisplay
{
public:
    PDFContentDisplay() = delete;

    /// Most levels of a path of uses (PDFContentEditSession::MAXIMUM_CONTAINER_NESTING)
    static constexpr int MAXIMUM_USE_DEPTH = 32;

    /// Images with more pixels than this are not decoded (zadani_overeni.md 6.2: 2^31)
    static constexpr qint64 MAXIMUM_DECODED_PIXELS = qint64(1) << 31;

    /// Most stops of a gradient (item 7)
    static constexpr int MAXIMUM_GRADIENT_STOPS = 256;

    /// Most triangles of a mesh drawn for the display (zadani_overeni.md 6.2)
    static constexpr qint64 MAXIMUM_MESH_TRIANGLES = 200000;

    // ---- item 1: display state ----

    /// The display state of a node in the default space of its container.
    /// Thread: any. Cost: the depth of the node (getEffectiveOverride) and the conversion of the
    /// colors of an override (a color space of the document is created for a color, which is no
    /// device color); nothing is cached - one call per node and rebuilt item.
    /// \returns no value for an unknown node, a node without a state, and when a matrix on the way
    ///          cannot be inverted (getEffectiveOverride)
    static std::optional<PDFContentDisplayState> getDisplayState(const PDFContentContainer& container,
                                                                 PDFContentNodeId id,
                                                                 const PDFContentDisplayContext& context);

    /// The same in the target space of a path of uses (getContainerMatrix)
    /// \returns no value also when the path is not valid (getContainerMatrix)
    static std::optional<PDFContentDisplayState> getDisplayState(const PDFContentContainer& container,
                                                                 PDFContentNodeId id,
                                                                 const PDFContentDisplayContext& context,
                                                                 const PDFContentDisplayUsePath& uses);

    /// The matrix from the default space of \p container to the default space of the first content of
    /// the path (the page): for a form the /Matrix of the form x the matrix of the display state of its
    /// FormUse (T x CTM of the use), for a pattern cell the /Matrix of the pattern (ISO 32000-2, 8.7.3.1:
    /// pattern space -> the default space of the content, which uses it), level by level outward.
    /// Identity for an empty path. One visited set of the container keys of the path and of
    /// \p container: a key met twice (a cycle) gives no value.
    /// Thread: any. Cost: the length of the path times the depth of the uses.
    /// \returns no value, when the path is longer than MAXIMUM_USE_DEPTH, a level has no container or
    ///          no such node, the node of a level does not draw the next container (a FormUse of
    ///          another form, a node not painted with the pattern of a pattern cell, a page as an
    ///          inner container), a key is met twice, or a matrix cannot be inverted
    static std::optional<QTransform> getContainerMatrix(const PDFContentContainer& container, const PDFContentDisplayUsePath& uses);

    /// The same with a context: a level of a pattern cell, whose node is painted with a copy of the
    /// pattern of the cell, which exists only in the session (rule R-5: an object moved by a matrix D
    /// paints with a copy of /Matrix x D; context.newObjects), takes the /Matrix of the copy. A copy
    /// is a new object, whose stream has the bytes of the stream of the pattern of the cell (the
    /// pattern of the document; context.document) and whose dictionary has its entries, /Matrix
    /// aside. getDisplayState, getBoundingBox and getText with a path of uses take their context
    /// here.
    static std::optional<QTransform> getContainerMatrix(const PDFContentContainer& container, const PDFContentDisplayUsePath& uses, const PDFContentDisplayContext& context);

    // ---- item 2: bounding boxes ----

    /// The box of a node in the default space of its container after the effective override:
    ///  - Path: its points (control points included) under the matrix of the display state; a stroked
    ///    path also its solid stroke (the line width, the cap, the join and the miter limit of the
    ///    display state in the space of the node; a dash pattern only takes parts away); the line
    ///    width 0 adds nothing; a path, which paints nothing (n: its fill and its stroke switched
    ///    off, PDFContentCommandFactory::createSetAppearance, or a clipping path), its points - the
    ///    box it fills, when its fill is switched on again;
    ///  - Image: the unit square under the matrix;
    ///  - FormUse: /BBox of the form under its /Matrix and the matrix (the document of the context;
    ///    without it the box of the builder moved by the override);
    ///  - TextObject, TextShow: the union of the glyph boxes of getText;
    ///  - Shading: /BBox of the shading (the document of the context) intersected with the boxes of the
    ///    clips in effect (getClipChain); without both the extent is unknown (isUnknown);
    ///  - Root, Group, MarkedContent: the union of the children (not deeper than
    ///    PDFContentContainer::MAXIMUM_DEPTH + 2 levels: below them the box of the builder);
    ///  - Opaque: the box of the builder moved by the override; none known: empty and isUnknown;
    ///  - StateRun, MarkedPoint: empty.
    /// Thread: any. Cost: the size of the subtree (a stroked path: its segments).
    static PDFContentDisplayBox getBoundingBox(const PDFContentContainer& container,
                                               PDFContentNodeId id,
                                               const PDFContentDisplayContext& context);

    /// The same in the target space of a path of uses: every leaf is measured under the whole matrix
    /// (not the box of the box)
    static PDFContentDisplayBox getBoundingBox(const PDFContentContainer& container,
                                               PDFContentNodeId id,
                                               const PDFContentDisplayContext& context,
                                               const PDFContentDisplayUsePath& uses);

    // ---- item 3: text for drawing ----

    /// The glyphs of a text object as the written content draws them, and its split into lines.
    /// Positions: the layout of the builder by the standard (PDFContentNode::Data::textItems of its
    /// TextShow nodes, also inside of nested marked content); an override never changes them (the
    /// text properties of an override are the values the node was laid out with, R-2), it moves
    /// the glyphs (matrix) and gives the colors and the rendering mode.
    ///
    /// A line: the glyphs are taken in the order of the content; the next glyph g2 stays in the line of
    /// the previous glyph g1, when both are of the same writing mode and, with the text space of g1
    /// (its Tm, no rise) as the frame: horizontal - the origin of g2 is at |y| <= 0.001 x |Tfs of g1|
    /// and the x axis of g2 points along +x (its y component at most 0.001 of its x component);
    /// vertical - the origin of g2 at |x| <= 0.001 x |Tfs of g1| and the y axis of g2 along +y. A
    /// glyph of a matrix, which cannot be inverted, begins a line. So a jump along the base line (Td on
    /// the same line, a TJ number) keeps the line, and the text rise (a superscript) is not a new
    /// line; a return to an earlier base line later in the content is a new line.
    /// A font, which cannot be realized, gives glyphs without an outline, never an error.
    /// A glyph of a Type 3 font of the document (stage E2, fix package FX11) gets the outline its glyph
    /// procedure paints, mapped by /FontMatrix x |Tfs| as the glyphs of the fallback fonts: run by the
    /// processor of the library in the resources of the font, else of the container; an uncolored
    /// glyph only (d1, or d0 without a color) - a colored one keeps its cell and is counted in
    /// PDFContentDisplayText::coloredGlyphCount. What a procedure gives, its limits, the budget of one
    /// call (PDFContentDisplay::getBoundingBox shares one over its walk) and the process-wide cache of
    /// the outlines (by the font object and the code; a mutex): pdfcontenttype3outline.h. Without a
    /// document in the context the glyphs keep their cells.
    /// Thread: any. Cost: the glyphs of the text object; a Type 3 glyph not cached yet: its procedure,
    /// at most PDFContentType3OutlineCollector::MAXIMUM_GLYPH_WORK units, at most 16 times that per call.
    /// \returns nullptr for an unknown node and for a node, which is no TextObject (or whose state
    ///          cannot be computed)
    static PDFContentDisplayTextPointer getText(const PDFContentContainer& container,
                                                PDFContentNodeId textObjectId,
                                                const PDFContentDisplayContext& context);

    /// The same in the target space of a path of uses
    static PDFContentDisplayTextPointer getText(const PDFContentContainer& container,
                                                PDFContentNodeId textObjectId,
                                                const PDFContentDisplayContext& context,
                                                const PDFContentDisplayUsePath& uses);

    // ---- item 4: image for display ----

    /// Decodes the image of an Image node (an image XObject or an inline image, /Decode, /SMask and
    /// /Mask as the alpha, /ImageMask in the fill color of the display state, through the color
    /// management) by the image decoding of the processor, under the resources of the container (a
    /// form or a pattern cell without /Resources of its own: the resources it was built with -
    /// those of the content drawing it, else of the page, NOTES.txt 7.8.3 - with the entries an
    /// editor added over them). Refused before anything is decoded: /Width x /Height of the image
    /// and of its mask above MAXIMUM_DECODED_PIXELS (TooLarge); for the data of DCTDecode and
    /// JPXDecode (whose decoders allocate by the size in the data, not by the dictionary) the size
    /// read from the JPEG frame header (SOF) or the JPEG 2000 SIZ / ihdr above the limit or above
    /// 2^32 samples of the 32-bit buffer of the JPEG decoder (TooLarge), a size, which differs from
    /// /Width and /Height, a header, which cannot be read, and JPEG data without EOI behind their
    /// scan (Failed: the decoder would not end on such data). An image of a new object of the
    /// session (a provisional reference, stage E3) is not available here (Failed).
    /// Thread: a worker (also any other thread); it creates and destroys its own processor and
    /// caches. Cost: the decoding of the whole image and a scaling. Cancelable by \p control.
    /// \param document The document (must outlive the call; the worker holds it)
    /// \param container The container of the node (held by the caller)
    static PDFContentDisplayImage decodeImage(const PDFDocument* document,
                                              const PDFContentContainerPointer& container,
                                              PDFContentNodeId id,
                                              const PDFContentDisplayImageOptions& options,
                                              const PDFOperationControl* control);

    // ---- item 5: clip in effect ----

    /// The clipping paths a node is drawn under inside of its container: the W / W* paths and the
    /// clipping text objects before it inside of the enclosing q ... Q (also those inside of a marked
    /// content before it, which leaks its clip), in the order of the content. The clip of the node
    /// itself is not one (W applies after the painting of its path). Clips of the uses around the
    /// container are not included (getContainerMatrix, /BBox of a form).
    /// Thread: any. Cost: the nodes before the node inside of its ancestors.
    static PDFContentDisplayClipChain getClipChain(const PDFContentContainer& container, PDFContentNodeId id);

    /// The nodes the clip of a node applies to: the roots of the subtrees after it up to the end of the
    /// enclosing q ... Q (through the end of a marked content or of a text object around it), in the
    /// order of the content. A TextShow, which clips, clips at the end of its text object.
    /// \returns empty for a node without a clipping effect (PDFContentNode::hasClipEffect) and for an
    ///          unknown node
    static std::vector<PDFContentNodeId> getClippedNodes(const PDFContentContainer& container, PDFContentNodeId clipNodeId);

    // ---- item 6: counts ----

    /// Counts of the container for the complex-page notice (QE.10). Computed once per version
    /// (PDFContentContainer::getVersion; a small process-wide cache of the last versions, guarded by
    /// a mutex). Thread: any. Cost: the nodes of the container at the first call of a version.
    static PDFContentDisplayCounts getCounts(const PDFContentContainer& container);

    // ---- item 7: shadings and patterns ----

    /// The shading of a Shading node (sh) or of a node painted with a shading pattern (\p isStroke:
    /// the stroke color, else the fill color): an axial or a radial shading (types 2, 3) as values of
    /// a gradient - the functions sampled at MAXIMUM_GRADIENT_STOPS points of the domain into display
    /// colors, \p matrix the shading space of the node (sh) or the /Matrix of the pattern.
    /// The other types - 1 (function based) and the meshes 4 - 7 - give the kind Picture: the shading
    /// meshed and painted by the meshing of the renderer (PDFShadingPattern::createMesh, its default
    /// quality, ISO 32000-2, 8.7.4.5.2 - 8.7.4.5.8) into a picture of at most options.maximumPixels
    /// pixels (the aspect ratio of \p pictureRectangle), clipped by /BBox of the shading.
    /// \p pictureRectangle is the box of the node in the default space of its container
    /// (getBoundingBox: the path filled or stroked with the pattern; for sh /BBox and the clips),
    /// intersected with the box of the container (the media box of a page, /BBox of a form); the
    /// box of the container alone, when the box of the node is not known. A mesh of more than
    /// MAXIMUM_MESH_TRIANGLES triangles is refused while it is meshed (Status::TooLarge, nothing is
    /// painted). /Background: \p backgroundColor of a pattern (sh ignores it); a picture has it
    /// painted where the shading paints nothing.
    /// A pattern, which exists only in the session (a moved object, R-5), is read from
    /// options.newObjects.
    /// \p options: the color management, maximumPixels (a picture); pageIndex is not used.
    /// Thread: a worker (also any other thread; the picture is painted by a QPainter on a QImage of
    /// its own). Cost: the creation of the shading and 256 evaluations of its function; a picture:
    /// the meshing (bounded by MAXIMUM_MESH_TRIANGLES) and the painting of the triangles.
    /// Cancelable: between the steps, during the meshing and between blocks of triangles painted.
    static PDFContentDisplayShading getShading(const PDFDocument* document,
                                               const PDFContentContainerPointer& container,
                                               PDFContentNodeId id,
                                               bool isStroke,
                                               const PDFContentDisplayImageOptions& options,
                                               const PDFOperationControl* control);

    /// The cell of the tiling pattern a node is painted with (\p isStroke as getShading): /BBox of the
    /// pattern painted by the painter of the renderer into a picture, which fills the budget
    /// options.maximumPixels with the aspect ratio of /BBox (the caller gives the budget of its zoom;
    /// the size is checked before the picture is allocated); transparent where the cell paints
    /// nothing. An uncolored pattern (/PaintType 2) is painted in the color of the node (ISO 32000-2,
    /// 8.7.3.3). \p matrix is /Matrix (pattern space -> the default space of the container), the steps
    /// /XStep and /YStep; the canvas repeats the picture itself. A pattern, which exists only in the
    /// session (the copy of a moved object, R-5, with its own /Matrix), is read from
    /// options.newObjects.
    /// Thread: a worker (QPainter on a QImage of its own; it creates its own font cache). Cost: the
    /// painting of the cell. Cancelable.
    static PDFContentDisplayTilingCell getTilingCell(const PDFDocument* document,
                                                     const PDFContentContainerPointer& container,
                                                     PDFContentNodeId id,
                                                     bool isStroke,
                                                     const PDFContentDisplayImageOptions& options,
                                                     const PDFOperationControl* control);

    /// The same, the cell painted from \p cell, when it is given: the container of the cell of the pattern in an edit
    /// session (PDFContentContainerKey::createPatternCell of the pattern), as the session has it now, so an edited cell
    /// shows its edits before they are written (F1); the content is the container written by PDFContentStreamWriter,
    /// the resources those the writer gave over those the cell inherits. A cell the writer refuses is painted from the
    /// document. Limits: an object, which exists only in the session and which the written cell names by a reference
    /// (a pasted image, the pattern copy of an override), is not drawn; a pattern used INSIDE of the cell is painted
    /// from the document (this overload knows no other cell of the session - the overload with
    /// PDFContentDisplaySessionCells paints the nested cells). /BBox, /Matrix and the steps are of the pattern.
    static PDFContentDisplayTilingCell getTilingCell(const PDFDocument* document,
                                                     const PDFContentContainerPointer& container,
                                                     PDFContentNodeId id,
                                                     bool isStroke,
                                                     const PDFContentDisplayImageOptions& options,
                                                     const PDFOperationControl* control,
                                                     const PDFContentContainerPointer& cell);

    /// The resources, with which the cell of a tiling pattern is painted (the one source of getTilingCell and of a
    /// caller, which asks what the cell can draw): of \p cell, the container of the cell in an edit session (its own
    /// resources over those it inherits), else /Resources of the pattern stream \p pattern of the document. Null, when
    /// there are none (a cell without resources of its own inherits those of the content drawing it, ISO 32000-2,
    /// 7.8.3).
    static PDFObject getTilingCellResources(const PDFDocument* document, PDFObjectReference pattern, const PDFContentContainer* cell);

    /// The reference of the pattern, which the fill (\p isStroke false) or the stroke of a node is
    /// painted with: the override of the session first, then the state of the content (the source of
    /// the color of getTilingCell and getShading). Not valid, when the paint has no pattern, the node
    /// is unknown or the pattern is a direct object (a shading pattern may be one). The scene asks it
    /// to find the items, which paint with a changed pattern cell (contract 8, R20-12).
    /// Thread: any. Cost: the override of the node (its ancestors up to the root).
    static PDFObjectReference getPatternReference(const PDFContentContainer& container, PDFContentNodeId id, bool isStroke);

    // ---- The nested cell (the open part of F1, FX38): the cells an edit session has changed, wherever a tile draws them ----
    //
    // The scene gives a job the cells the session has CHANGED (a cell only loaded is painted from the document - its
    // container is the loaded one, PDFContentContainer::isUnchanged), each written once in the thread of the session
    // (writeSessionCell; the scene keeps them for the version of the container) - an immutable map, the worker never
    // reads the session. getTilingCell paints the outer cell from the map (or from the document) and gives the painter
    // the resources of substituteSessionCells: every /Pattern (a tiling pattern) and /XObject (a form) entry of the
    // resources, which reaches a changed cell, is replaced by a DIRECT COPY of its stream - the content of the session's
    // cell (or the decoded content of the document's object, when only something below it changed), its own resources
    // substituted the same way. One walk with ONE visited set: an object reached by two paths is copied once and shared
    // (a node shared by two paths); an object reached again inside of its own copy (a cell, which draws itself through
    // its resources: a cycle) keeps its reference to the DOCUMENT's object there - so the copies are a finite tree, the
    // renderer, which has no cycle guard of tiling patterns (SECURITY_TODO.md; not changed here), paints at most
    // MAXIMUM_SESSION_CELL_DEPTH levels of copies and then the document's cells, as it did before the substitution. The
    // bounds: MAXIMUM_SESSION_CELL_DEPTH levels, MAXIMUM_SESSION_CELL_COPIES copies and MAXIMUM_SESSION_CELL_BYTES bytes
    // of their content per walk; beyond them the reference of the document stays (its old cell is painted) and nothing
    // fails. The same walk tells the scene, which patterns reach a changed cell (\p reached), so the items it paints
    // again after a command inside of a cell are those, whose tiles the walk would change (one source).
    // Limit: an object, which exists only in the session and which a written cell names by a reference (a pasted image,
    // the pattern copy of an override), is not drawn (it is no object of the document).

    static constexpr int MAXIMUM_SESSION_CELL_DEPTH = 8;                        ///< Nested patterns and forms a substitution copies
    static constexpr int MAXIMUM_SESSION_CELL_COPIES = 256;                     ///< Copies of one substitution
    static constexpr qint64 MAXIMUM_SESSION_CELL_BYTES = 16 * 1024 * 1024;      ///< Bytes of the content of the copies of one substitution

    /// The cell \p cell of an edit session written by PDFContentStreamWriter (reentrant; the immutable container) with
    /// the resources it is painted with (its written resources over those it inherits); no value, when the writer
    /// refuses it (the cell of the document is painted then)
    static std::optional<PDFContentDisplaySessionCell> writeSessionCell(const PDFDocument* document, const PDFContentContainer& cell);

    /// \p resources with every entry of /Pattern and /XObject, which reaches a cell of \p cells, replaced by a direct
    /// copy (see above). \p pattern is the pattern, whose cell these resources are (it counts as entered: a use of it
    /// inside is a cycle); not valid for other resources. \p reached gets every tiling pattern the walk entered (may
    /// be nullptr). \p copies gets the number of the copies (may be nullptr; the rows of the bounds).
    /// Thread: any (the document and the map are immutable).
    static PDFObject substituteSessionCells(const PDFDocument* document,
                                            const PDFObject& resources,
                                            const PDFContentDisplaySessionCells& cells,
                                            PDFObjectReference pattern,
                                            std::set<PDFObjectReference>* reached,
                                            int* copies);

    /// The tiling patterns, whose tiles a change of a cell of \p cells may change: \p pattern itself and every tiling
    /// pattern its cell reaches through the walk of substituteSessionCells (the session's cell of \p pattern, when it
    /// is in \p cells, else the document's)
    static std::set<PDFObjectReference> getReachedPatterns(const PDFDocument* document, PDFObjectReference pattern, const PDFContentDisplaySessionCells& cells);

    /// getTilingCell with the changed cells of a session: the cell of the pattern of the node from \p cells (else from
    /// the document), its resources substituted by substituteSessionCells
    static PDFContentDisplayTilingCell getTilingCell(const PDFDocument* document,
                                                     const PDFContentContainerPointer& container,
                                                     PDFContentNodeId id,
                                                     bool isStroke,
                                                     const PDFContentDisplayImageOptions& options,
                                                     const PDFOperationControl* control,
                                                     const PDFContentDisplaySessionCellsPointer& cells);
};

}   // namespace pdf

#endif // PDFCONTENTDISPLAY_H
