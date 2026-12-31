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

#ifndef PDFRASTERDRAWLIST_H
#define PDFRASTERDRAWLIST_H

#include "pdfglobal.h"
#include "pdfblendfunction.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfexception.h"
#include "pdfrastercolors.h"
#include "pdfrastercoverage.h"
#include "pdfrasterscene.h"

#include <QByteArray>
#include <QFlags>
#include <QList>
#include <QRect>
#include <QSize>
#include <QTransform>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

namespace pdf
{

class PDFGraphicsKernelMemory;
class PDFOperationControl;
class PDFRasterImageColors;
class PDFTileRenderer;
struct PDFShadingMeshData;
struct PDFRasterDrawListSettings;
struct PDFRasterPreparation;

/// How many times a rectangle of a list is painted on the page. Only the speed can depend on it, never a color.
struct PDFRasterDrawing
{
    QRect area;             ///< Pixels of the list
    double count = 1.0;     ///< In the cell of a pattern the mean of its pixels. It is estimated.
    bool isMoved = false;   ///< Is the list drawn moved, by a vector that is not a whole number of pixels?
};

/// Colors of an object that is not painted by one color: an image, a shading, a tiling pattern. It is immutable, more threads
/// use it at once; everything of one tile is in the memory of the renderer, which is passed to it.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterSource
{
public:
    /// The rows to be filled. The pixel [x, y] of the page is at [(y - area.top()) * rowLength + x - area.left()] of each plane.
    /// The left side of the area is a multiple of 16, the rows have to be filled up to the next multiple of 16 with finite numbers.
    struct Rows
    {
        QRect area;
        int rowLength = 0;
        float* const* colors = nullptr;     ///< Tints of the components (not multiplied by the alpha), nullptr for those that are not in getComponents
        float* shape = nullptr;             ///< Object shape, also /Mask of an image (8.9.6.3) and a stencil mask; nullptr, if hasShape is false
        float* opacity = nullptr;           ///< /SMask of an image, it takes part as the soft mask does (AIS); nullptr, if hasOpacity is false
        float* alpha = nullptr;             ///< Object alpha, 0 to the shape: a tiling pattern is a group (11.6.7). It is never shape, whatever AIS is; nullptr, if hasAlpha is false.

        /// The colors are moved by this vector: the pixel [x, y] has the color of [x - offset.x(), y - offset.y()] of the source. It is not a
        /// whole number of pixels. It is zero, if isMovable is false.
        QPointF offset;

        // The backdrop of the painted object, if isBackdropUsed is true
        const float* const* backdropColors = nullptr;   ///< Tints times alpha; a component is nullptr, if it is zero
        const float* backdropAlpha = nullptr;           ///< nullptr = zero
    };

    PDFRasterSource() = default;
    virtual ~PDFRasterSource();
    PDFRasterSource(const PDFRasterSource&) = delete;
    PDFRasterSource& operator=(const PDFRasterSource&) = delete;

    /// Components that can be other than 0
    virtual PDFRasterComponents::Mask getComponents() const = 0;

    /// Components that the color space of the source specifies: PDFRasterObjectColorConversion::getComponents. With the overprint the other
    /// ones keep the backdrop (11.7.4.3, Table 146), without it they are painted by 0. An implicit group, that is a tiling pattern, paints all
    /// of them: the overprint of the painted object has no effect on it, the objects of its cell have their own one.
    virtual PDFRasterComponents::Mask getPaintedComponents() const { return ~PDFRasterComponents::Mask(0); }

    /// Is there a pixel with the shape under 1?
    virtual bool hasShape() const = 0;

    /// Is there a pixel whose value of /SMask is under 1?
    virtual bool hasOpacity() const = 0;

    /// Is there a pixel whose object alpha is under its shape?
    virtual bool hasAlpha() const = 0;

    /// Pixels of the page that can be painted, for the whole page and never for a drawn part of it; the shape of the others is 0.
    /// The objects are cut by it. An empty rectangle: the source paints nothing.
    virtual QRect getBounds() const;

    /// Can it be drawn at another place (Rows::offset)? The cell of a pattern is prepared once and drawn at many places then. If something in
    /// the cell is not movable, the cell is prepared again for each place.
    virtual bool isMovable() const { return false; }

    /// Does the color depend on the backdrop of the object (a blend mode in the cell of a pattern)?
    virtual bool isBackdropUsed() const { return false; }

    /// Estimated time of the drawing of the pixels, beyond that of an object with one color. The unit is a filled pixel: one pixel of one object
    /// in all its components, about a nanosecond. An element without its pixels is PDFRasterPreparation::ELEMENT_WORK of them.
    virtual qint64 getWork(const QRect& bounds) const { Q_UNUSED(bounds); return 0; }

    /// The part of this work limited by PDFRasterDrawListSettings::maximumWork. A pattern leaves out one drawing of its cell, which is as the content
    /// of the page.
    virtual qint64 getLimitedWork(const QRect& bounds) const { return getWork(bounds); }

    /// An error saying that the source is painted, but not exactly. It is reported with the first object that it paints, so a source over the limit of the
    /// work has only the error of the limit.
    virtual QString getError() const { return QString(); }

    /// Working memory of \p getRows in bytes, taken from PDFTileRenderer::getMemory
    virtual qint64 getMemorySize(int tileSize) const { Q_UNUSED(tileSize); return 0; }

    /// Tells the source the pixels of an object of the list that is painted by it. It is called once for each object of the finished list in the thread of the
    /// preparation, then \p finishObjects is called, both before getMemorySize and getRows. A source whose object is not known only does not use what
    /// it could prepare for its objects.
    virtual void addObject(const QRect& bounds) const { Q_UNUSED(bounds); }

    /// All objects are known. The source can prepare data that make its drawing faster, the colors must not depend on the drawn part of the page.
    virtual void finishObjects(PDFRasterPreparation& preparation) const { Q_UNUSED(preparation); }

    /// Tells the source the pixels that are really painted by it: those of one object, in the cell of a pattern with all its visible places. It is called only
    /// when the whole list of the page is known, or before a cell is drawn in the preparation; then \p finishDrawings is called. Both can be repeated.
    virtual void addDrawing(const PDFRasterDrawing& drawing) const { Q_UNUSED(drawing); }

    /// The drawings of the list are known. The source can prepare data that make its drawing faster, but the bits of the colors must be the same without them.
    virtual void finishDrawings(PDFRasterPreparation& preparation) const { Q_UNUSED(preparation); }

    /// Fills the rows. The values have to depend only on the pixel, not on the area.
    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const = 0;
};

/// Values of a soft mask. Immutable, for more threads.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterMask
{
public:
    PDFRasterMask() = default;
    virtual ~PDFRasterMask();
    PDFRasterMask(const PDFRasterMask&) = delete;
    PDFRasterMask& operator=(const PDFRasterMask&) = delete;

    /// Can it be drawn at another place (the parameter offset)?
    virtual bool isMovable() const { return false; }

    /// Estimated time of the drawing of the whole mask (PDFRasterSource::getWork)
    virtual qint64 getWork() const { return 0; }

    /// The part of this work limited by PDFRasterDrawListSettings::maximumWork
    virtual qint64 getLimitedWork() const { return getWork(); }

    /// The value of all pixels of the area moved by the vector (PDFRasterSource::Rows::offset), if it is known without drawing
    virtual std::optional<float> getConstant(const QRect& area, const QPointF& offset) const { Q_UNUSED(area); Q_UNUSED(offset); return std::nullopt; }

    /// Working memory of \p getValues in bytes, taken from PDFTileRenderer::getMemory
    virtual qint64 getMemorySize(int tileSize) const { Q_UNUSED(tileSize); return 0; }

    /// The pixels of the mask that are really painted (PDFRasterDrawList::addDrawing)
    virtual void addDrawing(const PDFRasterDrawing& drawing, PDFRasterPreparation& preparation) const { Q_UNUSED(drawing); Q_UNUSED(preparation); }

    /// Computes the mask of the pixels of the plane. It is called once for a tile. The values have to depend only on the pixel.
    /// \param offset The mask is moved by it, it is zero if isMovable is false (PDFRasterSource::Rows::offset)
    virtual PDFRasterFill getValues(const PDFRasterPlane& plane, const QPointF& offset, PDFTileRenderer& renderer) const = 0;
};

/// Where a list is among the lists nested in each other
struct PDFRasterNesting
{
    int depth = 0;                                          ///< Groups, masks and cells around the root of the list
    std::shared_ptr<PDFRasterPreparation> preparation;      ///< Of the page and of everything nested in it, nullptr = a new one
};

/// Creates the sources of the colors and the masks during the preparation of the draw list
class PDF4QTLIBCORESHARED_EXPORT PDFRasterSourceFactory
{
public:
    /// Adds an error to PDFRasterDrawList::getErrors, equal messages only once
    using ErrorFunction = std::function<void(RenderErrorType type, const QString& message)>;

    /// One of images that are painted together as one object
    struct Strip
    {
        const PDFRasterItem* item = nullptr;
        QRectF area;                                ///< On the device, exact, cut by the clip
        double alpha = 1.0;                         ///< Constant opacity of the image inside of the object
    };

    struct PDF4QTLIBCORESHARED_EXPORT Request
    {
        const PDFRasterScene* scene = nullptr;
        const PDFRasterItem* item = nullptr;
        bool isStroke = false;                      ///< The source of \p strokePaint of the item, else of \p fill or of the image
        PDFColorSpacePointer colorSpace;            ///< Blending space of the group with the item
        PDFRasterGroupColorsPointer groupColors;    ///< Everything about the colors of this group, for PDFRasterObjectColorConversion

        /// Can there be a color under the item? If not, a source never needs its backdrop.
        bool isBackdrop = false;

        /// Stencil mask painted by a pattern: the source of the pattern, prepared once for all items. The source of the stencil takes its
        /// colors, shape and alpha.
        std::shared_ptr<const PDFRasterSource> paintSource;

        /// Images painted together as one object (PDFRasterImageStrips), \p item is the first of them. Empty for a single image.
        std::vector<Strip> strips;

        PDFRasterNesting nesting;                   ///< For the lists of cells
        const PDFRasterDrawListSettings* settings = nullptr;    ///< Of the draw list: the matrix, the size, the color management, ...
        std::shared_ptr<const PDFRasterClips> clips;            ///< Prepared clips of the scene, also for the lists of masks and cells
        ErrorFunction reportError;                  ///< For the errors of the preparation, never empty

        /// PDFRasterPreparation::takeBudget, which reports the error, when the budget of the page is used up
        bool takeBudget(qint64 work, qint64 memory) const;
    };

    struct MaskRequest
    {
        const PDFRasterScene* scene = nullptr;
        int softMask = -1;
        const PDFRasterDrawListSettings* settings = nullptr;    ///< Of the draw list, without its filter; valid only during the call
        std::shared_ptr<const PDFRasterClips> clips;
        ErrorFunction reportError;
        PDFRasterNesting nesting;                   ///< For the list of the mask
    };

    PDFRasterSourceFactory() = default;
    virtual ~PDFRasterSourceFactory();
    PDFRasterSourceFactory(const PDFRasterSourceFactory&) = delete;
    PDFRasterSourceFactory& operator=(const PDFRasterSourceFactory&) = delete;

    /// Creates the source of the colors of an image, a shading or a pattern; nullptr, if it cannot be created. The source of a shading
    /// is used for all objects painted by it in groups with the same blending spaces, so it must not depend on the item. The source of a
    /// stencil mask painted by one color gives only its shape: the color belongs to the draw list, the components of the source are not used.
    virtual std::shared_ptr<const PDFRasterSource> createSource(const Request& request) const = 0;

    /// Creates a soft mask of the scene; nullptr, if it cannot be created
    virtual std::shared_ptr<const PDFRasterMask> createMask(const MaskRequest& request) const = 0;
};

/// One color of an object
struct PDFRasterDrawPaint
{
    bool isPainted = false;
    float alpha = 1.0f;         ///< Constant alpha
    int color = -1;             ///< PDFRasterDrawList::getColor, -1 = the colors are in the source
    int source = -1;            ///< PDFRasterDrawList::getSource, -1 = none

    /// Components that the overprint keeps: their source color is the color of the backdrop (11.7.4.3)
    PDFRasterComponents::Mask kept = 0;
};

/// Shapes of an object that are painted together. A path has one part, a run of glyphs a part for each glyph; a later part
/// knocks out the earlier ones.
struct PDFRasterDrawPart
{
    int fill = -1;              ///< PDFRasterDrawList::getShape, -1 = none
    int stroke = -1;
    QRect bounds;
};

/// Area of an image, or of images joined to one object, in a nested list with a bounding box: its sides are rounded for each place where the list is
/// drawn (PDFRasterImageFactory::getPaintedArea), so the picture is the same as if the cell was prepared for this place.
struct PDFRasterImageArea
{
    int shape = -1;                 ///< PDFRasterDrawPart::fill, the shape has only the pixels that can be touched
    QRectF box;                     ///< Exact area
    std::optional<QRectF> cell;     ///< Bounding box of the cell, if it is parallel to the axes

    // The sides of the joined images: if the rounding would hide a whole image, the side of the box is exact
    double firstRight = 0.0;        ///< The smallest right side
    double lastLeft = 0.0;          ///< The largest left side
    double firstBottom = 0.0;
    double lastTop = 0.0;
};

/// One element of a group: an object or another group
struct PDFRasterDrawElement
{
    QRect bounds;                               ///< Pixels that can be changed
    BlendMode blendMode = BlendMode::Normal;
    bool isAlphaShape = false;                  ///< AIS
    std::array<int, 2> clips = { 0, 0 };        ///< Clips whose coverage is multiplied, 0 = none
    int mask = -1;                              ///< PDFRasterDrawList::getMask, -1 = none

    PDFRasterDrawPaint fill;                    ///< Object: the color of the filled shapes; a group has its alpha here
    PDFRasterDrawPaint stroke;                  ///< Object: the color of the strokes
    int firstPart = 0;                          ///< Object: the shapes
    int partCount = 0;                          ///< Object without parts paints its whole bounds (by the shape of its source)

    int group = -1;                             ///< PDFRasterDrawList::getGroup, -1 = an object

    /// An opaque rectangle painted by Normal, it can hide everything under it
    bool isCover = false;
};

/// Group of elements
struct PDFRasterDrawGroup
{
    QRect bounds;
    int firstElement = 0;
    int elementCount = 0;
    int space = 0;                              ///< PDFRasterDrawList::getSpace
    int conversion = -1;                        ///< To the space of the parent, -1 = the same space
    bool isKnockout = false;
    bool isBackdropUsed = false;                ///< Not isolated, and some element needs the color of the backdrop
    bool isShapeUsed = false;                   ///< Some group above is a knockout group
    PDFRasterComponents::Mask components = 0;   ///< Components that are painted
    int firstBin = -1;                          ///< Elements sorted to tiles, -1 = they are searched
    QRect binArea;                              ///< Tiles with the bins (columns and rows of the tiles)
};

/// Objects of the page that are not drawn (the choice of the content in Output Preview). A group is never hidden, only the objects in it. The
/// objects in the cell of a tiling pattern have their own kinds. A soft mask is always complete, else it would change visible objects.
struct PDF4QTLIBCORESHARED_EXPORT PDFRasterContentFilter
{
    enum Content
    {
        Images      = 0x01,     ///< Also stencil masks
        Text        = 0x02,     ///< Painted by a color
        Vectors     = 0x04,     ///< Paths painted by a color
        Shadings    = 0x08,     ///< The operator sh and objects painted by a shading pattern
        Patterns    = 0x10      ///< Objects painted by a tiling pattern
    };
    Q_DECLARE_FLAGS(Contents, Content)

    /// Kinds of the color space of the source. A default color space (/DefaultRGB) has already replaced the device space.
    enum Color
    {
        DeviceGray  = 0x01,
        DeviceRGB   = 0x02,
        DeviceCMYK  = 0x04,
        ICCBased    = 0x08,
        Calibrated  = 0x10,     ///< CalGray, CalRGB, Lab
        Spot        = 0x20      ///< Separation, DeviceN
    };
    Q_DECLARE_FLAGS(Colors, Color)

    Contents hiddenContents;
    Colors hiddenColors;

    /// The kind of a space of a color, an image or a shading; an Indexed space has the kind of its base space
    /// \returns no flag, if the space has no color of its own
    static Colors getColor(const PDFAbstractColorSpace* space);
};

/// Parameters of a draw list
struct PDFRasterDrawListSettings
{
    /// Exact shortcuts (roadmap/transparency-renderer-speed.md, chapter 4). The result is the same without them, except for rounding.
    enum Shortcut
    {
        NoShortcut          = 0x0000,
        TextUnion           = 0x0001,   ///< Glyphs with one paint are one object, not a knockout group
        FillStroke          = 0x0002,   ///< B is computed by one formula, not as a knockout group
        DissolveGroups      = 0x0004,   ///< Groups that have no effect are dissolved
        SingleElement       = 0x0008,   ///< A group with a single element is replaced by it
        IsolateNormal       = 0x0010,   ///< A non-isolated group with the mode Normal only reads no backdrop
        ShapeWhenNeeded     = 0x0020,   ///< The shape is computed only in a knockout group
        SkipCovered         = 0x0040,   ///< Elements under an opaque one are not painted
        KnockoutNormal      = 0x0080,   ///< In an isolated knockout group the backdrop is empty, so every blend mode is Normal
        SkipMasked          = 0x0100,   ///< Elements where their soft mask is 0 are not painted
        RepeatCells         = 0x0200,   ///< The cells of a pattern, which are at whole pixels, are drawn once and copied
        AllShortcuts        = 0x03FF
    };
    Q_DECLARE_FLAGS(Shortcuts, Shortcut)

    QSize size;                                 ///< The whole picture in pixels, never the drawn part
    QTransform toDevice;                        ///< From the page to the pixels
    int tileSize = 128;                         ///< 64, 128 or 256
    PDFCMSPointer cms;

    /// Blending space of the page, if its page group does not have one (the space of the output device, 11.4.7)
    PDFColorSpacePointer pageColorSpace;

    RenderingIntent pageIntent = RenderingIntent::RelativeColorimetric; ///< For the conversion of the page group

    /// Names of the spot inks of the output, at most PDFRasterComponents::MAXIMUM_INKS. A Separation or DeviceN color with another colorant is
    /// painted by its alternate space (8.6.6.4). The draw list of a soft mask has none (11.6.5.1).
    std::vector<QByteArray> inks;

    PDFRasterContentFilter filter;

    /// False: every object is painted as with the overprint off
    bool isOverprintUsed = true;

    /// The shape of the page group is needed too (PDFRasterTile::shape)
    bool isPageShapeUsed = false;

    Shortcuts shortcuts = AllShortcuts;
    bool smoothImages = false;                              ///< Interpolation of enlarged images and their masks also without /Interpolate, as in the normal view
    const PDFRasterSourceFactory* sourceFactory = nullptr;  ///< Used only during the creation
    const PDFOperationControl* operationControl = nullptr;  ///< Used only during the creation; a canceled list is not valid
    int maximumDepth = 64;                                  ///< Nesting of groups
    int maximumSpaceCount = 256;                            ///< Different blending spaces; the next groups have the space of their parent
    int maximumElementCount = 5000000;                      ///< Together with the nested lists
    qint64 maximumWork = qint64(1) << 35;                   ///< Of the drawing, PDFRasterSource::getLimitedWork: the repetitions of the cells, shadings. About 30 s of one thread.
    qint64 maximumPreparationWork = qint64(1) << 33;        ///< PDFRasterPreparation::takeBudget
    qint64 maximumPreparationMemory = qint64(1) << 29;
    qint64 maximumMemory = qint64(512) * 1024 * 1024;       ///< Memory for the buffers of one thread
};

Q_DECLARE_OPERATORS_FOR_FLAGS(PDFRasterDrawListSettings::Shortcuts)
Q_DECLARE_OPERATORS_FOR_FLAGS(PDFRasterContentFilter::Contents)
Q_DECLARE_OPERATORS_FOR_FLAGS(PDFRasterContentFilter::Colors)

/// Which group of the scene is drawn by a list. The matrix and the size of the settings are those of the list then, also of a cell.
struct PDFRasterDrawListRoot
{
    enum class Kind
    {
        Page,
        SoftMask,   ///< The group of a soft mask. It has no parent, so its space is its own one (Table 145) and it has no spot inks (11.6.5.1).
        Cell        ///< One cell of a tiling pattern in the space of the pattern, clipped by the bounding box
    };

    Kind kind = Kind::Page;
    int group = 0;                                      ///< PDFRasterScene::groups

    /// Cell: the colors of the group with the painted object, which are its own ones too (PDFRasterSourceFactory::Request::groupColors)
    PDFRasterGroupColorsPointer groupColors;

    /// Can the initial backdrop of the group have a color? It is given to PDFTileRenderer::drawNested.
    bool isBackdrop = false;

    /// Only the alpha of the group is needed. The colors and the blend modes have no influence on it (11.5.2).
    bool isAlphaOnly = false;

    /// Has the group to give its shape also when it is opaque? Another cell of the same pattern is not opaque.
    bool isShapeNeeded = false;

    QRectF boundingBox;                                 ///< Cell
    std::shared_ptr<const PDFRasterClips> clips;        ///< Of the list around: a soft mask has the same ones, a cell has a common budget with them
    PDFRasterNesting nesting;
};

/// A scene prepared for drawing by one matrix and one size: shapes, clips, colors converted to the space of their group, groups
/// without those that have no effect, elements sorted into tiles. It is immutable, more threads draw it at once.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterDrawList
{
public:
    explicit PDFRasterDrawList(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings);

    /// A nested list. Its errors are in those of the list of the page.
    explicit PDFRasterDrawList(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings, const PDFRasterDrawListRoot& root);
    ~PDFRasterDrawList();

    PDFRasterDrawList(const PDFRasterDrawList&) = delete;
    PDFRasterDrawList& operator=(const PDFRasterDrawList&) = delete;

    /// Can it be drawn? If not, the reason is in the errors, or the preparation was canceled.
    bool isValid() const { return m_isValid; }

    const QList<PDFRenderError>& getErrors() const { return m_errors; }

    // Tiles: numbered by rows from the top. Their size does not change the result.

    QSize getSize() const { return m_size; }
    int getTileSize() const { return m_tileSize; }
    int getTileCount() const { return m_tileColumns * m_tileRows; }

    /// Pixels of the picture in the tile
    QRect getTileRect(int tile) const;

    /// Tiles with the pixels of a part of the picture
    std::vector<int> getTiles(const QRect& part) const;

    /// Adds the elements of the group that can change the tile, in their order
    void addTileElements(int group, int tile, std::vector<int>& elements) const;

    /// The same for any pixels
    /// \param offset The picture of the list is moved by this vector (PDFTileRenderer::drawNested)
    void addElements(int group, const QRect& rect, const QPointF& offset, std::vector<int>& elements) const;

    /// Can some element of the group change the pixels?
    bool hasElements(int group, const QRect& rect, const QPointF& offset) const;

    // Content; the group 0 is the page, or the root of a nested list

    int getGroupCount() const { return int(m_groups.size()); }
    const PDFRasterDrawGroup& getGroup(int index) const { return m_groups[index]; }
    int getElementCount() const { return int(m_elements.size()); }
    const PDFRasterDrawElement& getElement(int index) const { return m_elements[index]; }
    const PDFRasterDrawPart& getPart(int index) const { return m_parts[index]; }
    const PDFRasterShape& getShape(int index) const { return m_shapes[index]; }
    size_t getShapeCount() const { return m_shapes.size(); }

    /// Entries of the bins of all the groups: an element has one for each of its tiles, or only one if it is in many of them
    size_t getBinItemCount() const { return m_binItems.size(); }

    /// Is the shape the area of an image that is rounded at the place of the drawing? Else nullptr.
    const PDFRasterImageArea* getImageArea(int shape) const;
    const PDFRasterClips& getClips() const { return *m_clips; }
    const float* getColor(int index) const { return m_colors.data() + index; }
    const PDFRasterSource& getSource(int index) const { return *m_sources[index]; }
    const PDFRasterMask& getMask(int index) const { return *m_masks[index]; }
    const PDFColorSpacePointer& getSpace(int index) const { return m_spaces[index]; }
    int getSpaceComponentCount(int index) const { return m_spaceComponentCounts[index]; }
    const PDFRasterColorConversion& getConversion(int index) const { return *m_conversions[index]; }
    PDFRasterDrawListSettings::Shortcuts getShortcuts() const { return m_shortcuts; }

    /// Spot inks: the ink i is the component PDFRasterComponents::getInk(i) of every group
    const std::vector<QByteArray>& getInks() const { return m_inks; }

    /// Blending space of the page group
    const PDFColorSpacePointer& getPageColorSpace() const { return m_spaces.front(); }
    const PDFCMSPointer& getCms() const { return m_cms; }
    RenderingIntent getPageIntent() const { return m_pageIntent; }

    /// Memory for the buffers of one thread in bytes
    qint64 getMemorySize() const { return m_memorySize; }

    /// Planes of the clips and of the masks that the renderer keeps for the next elements
    int getClipPlaneCount() const { return m_clipPlaneCount; }
    int getMaskPlaneCount() const { return m_maskPlaneCount; }

    // For nested lists

    /// Can everything be drawn moved by any vector (PDFTileRenderer::drawNested)?
    bool isMovable() const { return m_isMovable; }

    /// Is the alpha of the group its shape?
    bool isOpaque() const { return m_isOpaque; }

    /// The coverages in the list of a cell are those of the part of the pixel inside of the bounding box (PDFRasterClips::getBoxClip), so an edge
    /// common with the box is not visible in any group, mask or clip. The coverage of the box itself is applied once, to the result of the list. It is
    /// not applied to a soft mask in a cell: its values are those of the part of the pixel too.
    bool isBoxApplied() const { return m_isBoxApplied; }

    /// Estimated time of the drawing of the whole picture (PDFRasterSource::getWork)
    qint64 getWork() const { return m_work; }

    /// The part of it limited by PDFRasterDrawListSettings::maximumWork
    qint64 getLimitedWork() const { return m_limitedWork; }

    /// Tells the sources of the list and of the lists nested in it what is really painted (PDFRasterSource::addDrawing). The list of a page does it itself. One
    /// thread can call it, before the drawing.
    void addDrawing(const PDFRasterDrawing& drawing, PDFRasterPreparation& preparation) const;

    /// Memory of PDFTileRenderer for the drawing of the list inside of another one
    qint64 getNestedMemorySize() const;

private:
    friend class PDFRasterDrawListBuilder;

    /// Pixels of the list that can be seen in the rectangle, when the list is moved by the vector
    static QRect getListRect(const QRect& rect, const QPointF& offset);

    /// An element in more tiles is not sorted into them
    static constexpr int MAXIMUM_BINS = 16;

    static constexpr int MAXIMUM_CLIP_PLANES = 4;
    static constexpr int MAXIMUM_MASK_PLANES = 8;

    bool m_isValid = false;
    bool m_isMovable = false;
    bool m_isOpaque = false;
    bool m_isBoxApplied = false;
    int m_clipPlaneCount = 0;
    int m_maskPlaneCount = 0;
    qint64 m_work = 0;
    qint64 m_limitedWork = 0;
    QSize m_size;
    int m_tileSize = 0;
    int m_tileColumns = 0;
    int m_tileRows = 0;
    qint64 m_memorySize = 0;
    PDFRasterDrawListSettings::Shortcuts m_shortcuts;
    PDFCMSPointer m_cms;
    RenderingIntent m_pageIntent = RenderingIntent::RelativeColorimetric;
    QList<PDFRenderError> m_errors;

    std::vector<PDFRasterDrawGroup> m_groups;
    std::vector<PDFRasterDrawElement> m_elements;
    std::vector<PDFRasterDrawPart> m_parts;
    std::vector<PDFRasterShape> m_shapes;
    std::vector<PDFRasterImageArea> m_imageAreas;       ///< Sorted by their shape
    std::vector<float> m_colors;
    std::vector<std::shared_ptr<const PDFRasterSource>> m_sources;
    std::vector<std::shared_ptr<const PDFRasterMask>> m_masks;
    std::vector<QByteArray> m_inks;
    std::vector<PDFColorSpacePointer> m_spaces;
    std::vector<int> m_spaceComponentCounts;
    std::vector<std::shared_ptr<const PDFRasterColorConversion>> m_conversions;
    std::shared_ptr<const PDFRasterClips> m_clips;

    /// Beginnings of the bins in m_binItems, one more than the tiles of the group
    std::vector<int> m_binOffsets;
    std::vector<int> m_binItems;
};

/// State of the preparation of a page, common for its list and for all the lists nested in it: the limits hold for all of them together, a
/// document cannot multiply them by nesting. One thread uses it.
struct PDFRasterPreparation
{
    /// Every list costs as much as this number of elements
    static constexpr qint64 LIST_COST = 32;

    /// A list of a cell has an index of all clips of the scene, so many of them cost as much as an element
    static constexpr qint64 CLIPS_OF_ELEMENT = 256;

    /// The time of an element without its pixels, in filled pixels
    static constexpr qint64 ELEMENT_WORK = 512;

    /// The largest value of a work, over every limit; sums of a few of them do not overflow
    static constexpr qint64 UNLIMITED_WORK = qint64(1) << 60;

    explicit PDFRasterPreparation(const PDFRasterDrawListSettings& settings) :
        remainingWork(settings.maximumPreparationWork),
        remainingMemory(settings.maximumPreparationMemory),
        remainingOptionalMemory(settings.maximumPreparationMemory / 8)
    {

    }

    /// Takes a part of the budget of the page for the data that a source, a mask or a cell computes in the preparation and keeps. All of them have one
    /// budget, else a small file could multiply it by the number of its objects. It can be taken in steps.
    /// \param work Time in filled pixels (PDFRasterSource::getWork)
    /// \param memory Bytes that stay in the list
    /// \returns false, if there is not enough of it. Nothing is taken then, and the data must not be computed.
    bool takeBudget(qint64 work, qint64 memory)
    {
        if (work > remainingWork || memory > remainingMemory)
        {
            return false;
        }
        remainingWork -= work;
        remainingMemory -= memory;
        return true;
    }

    /// Takes memory for data that only make the drawing faster. They have a small part of the budget, so an object that cannot be painted without its data
    /// is not refused because of them.
    bool takeOptionalMemory(qint64 memory)
    {
        if (memory > remainingOptionalMemory || !takeBudget(0, memory))
        {
            return false;
        }
        remainingOptionalMemory -= memory;
        return true;
    }

    qint64 remainingWork = 0;
    qint64 remainingMemory = 0;
    qint64 remainingOptionalMemory = 0;

    qint64 elementCount = 0;
    bool isTooLarge = false;
    bool isCanceled = false;
    QList<PDFRenderError> errors;

    /// The read data of the meshes by PDFType4567Shading::getDataKey, common for all the matrices and lists
    std::map<QByteArray, std::shared_ptr<const PDFShadingMeshData>> meshes;

    /// The conversions of the colors of images, common for all the images and lists (PDFRasterImageColors::create). The key has the pointers of the space
    /// and of the group, so the entry keeps them.
    struct ImageColors
    {
        PDFColorSpacePointer space;
        PDFRasterGroupColorsPointer group;
        std::shared_ptr<PDFRasterImageColors> colors;
    };
    std::map<std::tuple<const void*, const void*, PDFRasterConversionMode, float, float>, ImageColors> imageColors;

    /// The first of the different ones. Each image reads its space from the document, so equal spaces are different objects.
    std::vector<std::shared_ptr<PDFRasterImageColors>> differentImageColors;
};

}   // namespace pdf

#endif // PDFRASTERDRAWLIST_H
