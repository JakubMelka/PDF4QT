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

#ifndef PDFRASTERSCENE_H
#define PDFRASTERSCENE_H

#include "pdfglobal.h"
#include "pdfblendfunction.h"
#include "pdfcolorspaces.h"
#include "pdfflatarray.h"
#include "pdffunction.h"
#include "pdfimage.h"
#include "pdfpagecontentprocessor.h"
#include "pdfpattern.h"

#include <QRectF>
#include <QTransform>

#include <memory>
#include <vector>

namespace pdf
{

/// Path as plain data (roadmap/transparency-renderer-speed.md, 5.1). It is immutable after its creation, so more threads can
/// read it at once.
///
/// Every subpath begins by Move and has at least one other element. A subpath of zero length (a point with caps, ISO 32000-2,
/// 8.5.3.2) has a segment of a negligible length (PDFDeviceGeometry::addZeroLengthSegment). In a stroked path, a subpath, which
/// returns to its beginning without the operator h, ends at a negligible distance from it, so it has caps and no join.
struct PDFRasterGeometry
{
    enum class Element : quint8
    {
        Move,   ///< One point, begins a subpath
        Line,   ///< One point
        Cubic,  ///< Three points: two control points and the end
        Close   ///< No point, a straight line to the beginning of the subpath
    };

    std::vector<Element> elements;
    std::vector<QPointF> points;
    Qt::FillRule fillRule = Qt::WindingFill;

    /// Bounding box of all points, with the control points. Its right and bottom sides are rounded (QRectF has a width), so a point
    /// can be out of it by the last bit.
    QRectF bounds;

    bool isEmpty() const { return elements.empty(); }
};

using PDFRasterGeometryPointer = std::shared_ptr<const PDFRasterGeometry>;

/// Parameters of a line in the user space (ISO 32000-2, 8.4.3)
struct PDFRasterStroke
{
    PDFReal width = 1.0;
    Qt::PenCapStyle cap = Qt::FlatCap;
    Qt::PenJoinStyle join = Qt::SvgMiterJoin;
    PDFReal miterLimit = 10.0;
    PDFLineDashPattern dash;

    /// The path is filled by the same operator (B, text modes 2 and 6), a thin stroke is not widened then (PDFDeviceGeometry)
    bool isFilledToo = false;
};

/// Components of a color of the scene. PDFColor has room for the components of every color space, a scene of a large page would
/// be half as large again with it (two paints in each item).
using PDFRasterColor = PDFFlatArray<PDFColorComponent, 4>;

/// What an area is painted with
struct PDFRasterPaint
{
    enum class Type
    {
        None,       ///< Nothing is painted (also the color space /None)
        Color,
        Shading,    ///< PDFRasterScene::shadings
        Tiling      ///< PDFRasterScene::tilings
    };

    Type type = Type::None;
    PDFColorSpacePointer colorSpace;    ///< Color: the original color space, never a pattern
    PDFRasterColor color;               ///< Color: the original components
    int pattern = -1;                   ///< Shading, Tiling: the index
};

/// Parameters of the compositing of one item, from the graphic state at the moment of its painting
struct PDFRasterState
{
    int clip = 0;                       ///< PDFRasterScene::clips, 0 = not clipped
    int softMask = -1;                  ///< PDFRasterScene::softMasks, -1 = none. An image with a mask of its own never has one (11.6.4.3).
    PDFReal fillAlpha = 1.0;            ///< ca; the alpha of images, shadings and groups too
    PDFReal strokeAlpha = 1.0;          ///< CA
    BlendMode blendMode = BlendMode::Normal;    ///< Never Compatible, Invalid or an internal mode
    bool alphaIsShape = false;
    PDFOverprintMode overprint;
    RenderingIntent renderingIntent = RenderingIntent::RelativeColorimetric;    ///< Never Auto or Unknown; the one of the image for an image
    BlackPointCompensationMode blackPointCompensation = BlackPointCompensationMode::Default;    ///< Belongs to the conversion of colors as the intent (11.6.6)

    bool operator==(const PDFRasterState&) const = default;
};

/// Glyph of a run
struct PDFRasterGlyph
{
    PDFRasterGeometryPointer outline;   ///< Shared by all glyphs of the same outline
    QTransform matrix;                  ///< From the outline to the space of the item
};

/// One painted object. Items are painted in the order, in which their group has them. "The page" of the matrices is the default
/// user space of the page; for everything inside of the cell of a tiling pattern it is the space of the pattern.
struct PDFRasterItem
{
    enum class Type
    {
        Path,       ///< Filled, stroked or both by one operator (one object by 11.7.4.4)
        Glyphs,     ///< Glyphs of one text object with the same paint and state. Glyphs of a text knockout group, which overlap, are separate elements.
        Image,      ///< Image with its masks, the unit square of the item space
        StencilMask,///< Image mask painted by \p fill, the unit square of the item space
        Shading,    ///< Operator sh: \p fill has the shading, painted is the whole clip
        Group       ///< PDFRasterScene::groups
    };

    Type type = Type::Path;
    PDFRasterState state;
    QTransform matrix;                  ///< From the space of the item to the page (default user space)

    PDFRasterGeometryPointer path;      ///< Path
    PDFRasterPaint fill;                ///< Path, Glyphs, StencilMask, Shading; type None = not filled
    PDFRasterPaint strokePaint;         ///< Path, Glyphs; type None = not stroked
    PDFRasterStroke stroke;             ///< Path, Glyphs; in the item space
    std::vector<PDFRasterGlyph> glyphs; ///< Glyphs

    /// Glyphs, the text knockout at the beginning of the text object (9.3.8). True: the glyphs knock each other out, as the elements
    /// of a non-isolated knockout group. False: they are composited one after another in their order.
    bool isTextKnockout = true;

    int image = -1;                     ///< Image, StencilMask: PDFRasterScene::images
    int group = -1;                     ///< Group: PDFRasterScene::groups
};

/// Group of items. The parameters, with which the group is painted into its parent, are in the item of the type Group.
/// A clip of the items begins in the group (its chain ends in the root), the clip in effect at Do is in the item of the group.
struct PDFRasterGroup
{
    enum class Kind
    {
        Page,       ///< The page group, isolated. The index 0.
        Form,       ///< Form with /Group; a form without it leaves no trace in the scene. Also a glyph of a Type 3 font with more than one item, which is one element (9.3.8): non-isolated, non-knockout, painted by Normal and 1.
        Text,       ///< Text object with text knockout and more than one item (9.3.8): non-isolated, knockout, painted by Normal and 1. The clip is in the item of the group, the other parameters are in its items.
        SoftMask,   ///< Form /G of a soft mask
        Cell        ///< Cell of a tiling pattern
    };

    Kind kind = Kind::Form;
    bool isolated = false;
    bool knockout = false;
    PDFColorSpacePointer colorSpace;    ///< /CS allowed for a blending space; null = the space of the parent (for the page that of the output), never null for a soft mask
    std::vector<int> items;             ///< PDFRasterScene::items, never empty except of the page and of a soft mask
};

/// Node of the tree of clips: the area of the node intersected with that of its parent
struct PDFRasterClipNode
{
    enum class Type
    {
        Root,       ///< Nothing is clipped, the index 0
        Path,
        Text,       ///< Union of the glyphs (text modes 4 to 7), each rasterized alone
        Everything  ///< Nothing is visible, there is at most one such node and it has no children
    };

    Type type = Type::Root;
    int parent = 0;
    QTransform matrix;                  ///< From the space of the node to the page
    PDFRasterGeometryPointer path;      ///< Path, with its fill rule
    std::vector<PDFRasterGlyph> glyphs; ///< Text
};

/// Soft mask of the graphic state (11.6.5.2)
struct PDFRasterSoftMask
{
    enum class Type
    {
        Alpha,
        Luminosity
    };

    Type type = Type::Alpha;
    int group = -1;                     ///< PDFRasterScene::groups, the matrices of its items lead to the page already (the matrix of the moment of gs)
    PDFColor backdrop;                  ///< /BC in the color space of the group (as many components as it has), empty = black. Luminosity only.
    PDFFunctionPtr transferFunction;    ///< /TR, null = Identity
};

/// Tiling pattern of a painted area. All cells together are one non-isolated, non-knockout group (11.6.7).
struct PDFRasterTiling
{
    int cell = -1;                      ///< PDFRasterScene::groups, its items are in the space of the pattern and they are not clipped by the bounding box
    QTransform matrix;                  ///< From the space of the pattern to the page
    QRectF boundingBox;                 ///< /BBox
    PDFReal xStep = 0.0;                ///< Always positive, the sign has no effect on the lattice
    PDFReal yStep = 0.0;
};

struct PDFRasterShading
{
    std::shared_ptr<const PDFPattern> pattern;  ///< Shading pattern
    QTransform matrix;                  ///< From the space of the pattern to the page
    bool isOperator = false;            ///< Operator sh: /Background is not used

    /// For the colors of the shading. A pattern does not take them from the painted object, but from the beginning of its parent
    /// content and from its /ExtGState (11.6.7).
    RenderingIntent renderingIntent = RenderingIntent::RelativeColorimetric;
    BlackPointCompensationMode blackPointCompensation = BlackPointCompensationMode::Default;
};

/// Image as it is in the document: not converted to the space of the output
struct PDFRasterImage
{
    std::shared_ptr<const PDFImage> image;

    /// The mask in PDFImage::getSoftMaskData is an explicit mask (/Mask, 8.9.6.3): its values are the shape of the image, also when the
    /// parameter AIS is false (11.6.4.2). A soft mask (/SMask, /SMaskInData) is a shape or an opacity by AIS (11.6.4.3).
    bool isExplicitMask = false;
};

/// Immutable description of a page, independent of the resolution. It is created by PDFRasterSceneRecorder and it can be
/// drawn more times and by more threads. All numbers in it are finite. The nesting of the groups, soft masks and cells (from the page
/// to the innermost one) is limited by PDFRasterSceneLimits::maximumDepth, so they can be drawn by a recursion; there are no cycles.
struct PDFRasterScene
{
    std::vector<PDFRasterItem> items;
    std::vector<PDFRasterGroup> groups;         ///< 0 is the page group
    std::vector<PDFRasterClipNode> clips;       ///< 0 is the root; the parent of a node is always before it
    std::vector<PDFRasterSoftMask> softMasks;
    std::vector<PDFRasterTiling> tilings;
    std::vector<PDFRasterShading> shadings;
    std::vector<PDFRasterImage> images;

    QRectF pageBox;                             ///< Visible box of the page in the default user space (the media box, as PDFRenderer draws it)
};

using PDFRasterScenePointer = std::shared_ptr<const PDFRasterScene>;

}   // namespace pdf

#endif // PDFRASTERSCENE_H
