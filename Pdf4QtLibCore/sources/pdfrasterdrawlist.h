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
#include "pdfrastercoverage.h"
#include "pdfrasterscene.h"

#include <QFlags>
#include <QList>
#include <QRect>
#include <QSize>
#include <QTransform>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

class PDFGraphicsKernelMemory;
class PDFOperationControl;
class PDFTileRenderer;
struct PDFRasterDrawListSettings;

// The planes of the new renderer (roadmap/transparency-renderer-speed.md, chapter 3): every plane of a color has tints, that is
// also the complements of the components of a gray and an RGB space, multiplied by the alpha. So "nothing is painted" is
// zero in every plane, and a plane that nobody has painted does not exist. The first components are those of the blending
// space, the spot inks follow them.

/// The numbers of the planes of colors
struct PDFRasterComponents
{
    static constexpr int MAXIMUM_PROCESS = 4;
    static constexpr int MAXIMUM_INKS = 32;
    static constexpr int MAXIMUM = MAXIMUM_PROCESS + MAXIMUM_INKS;

    /// A bit for each component
    using Mask = quint64;

    static constexpr Mask getMask(int component) { return Mask(1) << component; }
};

/// Conversion of colors from one blending space to another one, by the color management. A space that it cannot convert is
/// replaced by the device space with the same number of components. Immutable, for more threads.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterColorConversion
{
public:
    explicit PDFRasterColorConversion(PDFColorSpacePointer source, PDFColorSpacePointer target, PDFCMSPointer cms, RenderingIntent intent);

    /// Are both spaces the same?
    bool isIdentity() const { return m_isIdentity; }

    int getSourceCount() const { return m_sourceCount; }
    int getTargetCount() const { return m_targetCount; }

    /// Converts the rows of the colors times alpha to the rows of the colors (tints, not multiplied by the alpha). Only the
    /// pixels with an alpha over 0 are converted, and equal pixels mostly once; the others get 0.
    /// \param colors Planes of the source components, nullptr = zero
    /// \param alpha Plane of the alpha
    /// \param target Planes of the target components
    /// \param rowLength Distance of two rows of all planes
    /// \param count Number of the pixels of a row, a multiple of 16
    /// \param rowCount Number of the rows
    /// \param memory Memory with at least getMemorySize free bytes
    void convert(const float* const* colors, const float* alpha, float* const* target, int rowLength, int count, int rowCount, PDFGraphicsKernelMemory& memory) const;

    /// Size of the working memory of \p convert in bytes for \p count rows of \p count pixels at most
    qint64 getMemorySize(int count) const;

    /// Converts one color as PDF writes it: gray to CMYK is K = 1 - gray (10.4.2.3), the others are done by the color management
    /// \returns false, if it is not possible
    static bool convertColors(const PDFAbstractColorSpace* source, const PDFAbstractColorSpace* target, const PDFCMS* cms, RenderingIntent intent, PDFColorBuffer input, PDFColorBuffer output);

private:
    /// Colors converted by one call of the color management; it would start more threads for more of them, which must not be
    /// done in a tile
    static constexpr int BLOCK_SIZE = 4096;

    static constexpr int TABLE_BITS = 12;
    static constexpr int TABLE_SIZE = 1 << TABLE_BITS;

    /// Finds the pixels of a row that differ from the previous one (not zero)
    void findChanges(int* changes, const float* const* colors, const float* alpha, qsizetype offset, int count) const;

    PDFColorSpacePointer m_source;
    PDFColorSpacePointer m_target;
    PDFCMSPointer m_cms;
    RenderingIntent m_intent = RenderingIntent::RelativeColorimetric;
    int m_sourceCount = 0;
    int m_targetCount = 0;
    bool m_isIdentity = false;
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
        float* shape = nullptr;             ///< Object shape, also /Mask of an image (PDFRasterImage::isExplicitMask); nullptr, if hasShape is false
        float* opacity = nullptr;           ///< /SMask of an image, it takes part as the soft mask does (AIS); nullptr, if hasOpacity is false
        float* alpha = nullptr;             ///< Object alpha, 0 to the shape: a tiling pattern is a group (11.6.7). It is never shape, whatever AIS is; nullptr, if hasAlpha is false.
    };

    PDFRasterSource() = default;
    virtual ~PDFRasterSource();
    PDFRasterSource(const PDFRasterSource&) = delete;
    PDFRasterSource& operator=(const PDFRasterSource&) = delete;

    /// Components that can be other than 0
    virtual PDFRasterComponents::Mask getComponents() const = 0;

    /// Is there a pixel with the shape under 1?
    virtual bool hasShape() const = 0;

    /// Is there a pixel whose value of /SMask is under 1?
    virtual bool hasOpacity() const = 0;

    /// Is there a pixel whose object alpha is under its shape?
    virtual bool hasAlpha() const = 0;

    /// Pixels of the page that can be painted, for the whole page and never for a drawn part of it; the shape of the others is 0.
    /// The objects are cut by it. An empty rectangle: the source paints nothing.
    virtual QRect getBounds() const;

    /// Working memory of \p getRows in bytes, taken from PDFTileRenderer::getMemory
    virtual qint64 getMemorySize(int tileSize) const { Q_UNUSED(tileSize); return 0; }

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

    /// Working memory of \p getValues in bytes, taken from PDFTileRenderer::getMemory
    virtual qint64 getMemorySize(int tileSize) const { Q_UNUSED(tileSize); return 0; }

    /// Computes the mask of the pixels of the plane. It is called once for a tile. The values have to depend only on the pixel.
    virtual PDFRasterFill getValues(const PDFRasterPlane& plane, PDFTileRenderer& renderer) const = 0;
};

/// Creates the sources of the colors and the masks during the preparation of the draw list
class PDF4QTLIBCORESHARED_EXPORT PDFRasterSourceFactory
{
public:
    /// Adds an error to PDFRasterDrawList::getErrors, equal messages only once
    using ErrorFunction = std::function<void(RenderErrorType type, const QString& message)>;

    struct Request
    {
        const PDFRasterScene* scene = nullptr;
        const PDFRasterItem* item = nullptr;
        bool isStroke = false;                      ///< The source of \p strokePaint of the item, else of \p fill or of the image
        PDFColorSpacePointer colorSpace;            ///< Blending space of the group with the item
        const PDFRasterDrawListSettings* settings = nullptr;    ///< Of the draw list: the matrix, the size, the color management, ...
        std::shared_ptr<const PDFRasterClips> clips;            ///< Prepared clips of the scene, also for the lists of masks and cells
        ErrorFunction reportError;                  ///< For the errors of the preparation, never empty
    };

    struct MaskRequest
    {
        const PDFRasterScene* scene = nullptr;
        int softMask = -1;
        const PDFRasterDrawListSettings* settings = nullptr;
        std::shared_ptr<const PDFRasterClips> clips;
        ErrorFunction reportError;
    };

    PDFRasterSourceFactory() = default;
    virtual ~PDFRasterSourceFactory();
    PDFRasterSourceFactory(const PDFRasterSourceFactory&) = delete;
    PDFRasterSourceFactory& operator=(const PDFRasterSourceFactory&) = delete;

    /// Creates the source of the colors of an image, a shading or a pattern; nullptr, if it is not implemented. The source of a shading
    /// is used for all objects painted by it in groups with the same blending spaces, so it must not depend on the item.
    virtual std::shared_ptr<const PDFRasterSource> createSource(const Request& request) const = 0;

    /// Creates a soft mask of the scene; nullptr, if it is not implemented
    virtual std::shared_ptr<const PDFRasterMask> createMask(const MaskRequest& request) const = 0;
};

/// One color of an object
struct PDFRasterDrawPaint
{
    bool isPainted = false;
    float alpha = 1.0f;         ///< Constant alpha
    int color = -1;             ///< PDFRasterDrawList::getColor, if there is no source
    int source = -1;            ///< PDFRasterDrawList::getSource
};

/// Shapes of an object that are painted together. A path has one part, a run of glyphs a part for each glyph; a later part
/// knocks out the earlier ones.
struct PDFRasterDrawPart
{
    int fill = -1;              ///< PDFRasterDrawList::getShape, -1 = none
    int stroke = -1;
    QRect bounds;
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
        AllShortcuts        = 0x00FF
    };
    Q_DECLARE_FLAGS(Shortcuts, Shortcut)

    QSize size;                                 ///< The whole picture in pixels, never the drawn part
    QTransform toDevice;                        ///< From the page to the pixels
    int tileSize = 128;                         ///< 64, 128 or 256
    PDFCMSPointer cms;

    /// Blending space of the page, if its page group does not have one (the space of the output device, 11.4.7)
    PDFColorSpacePointer pageColorSpace;

    RenderingIntent pageIntent = RenderingIntent::RelativeColorimetric; ///< For the conversion of the page group
    Shortcuts shortcuts = AllShortcuts;
    const PDFRasterSourceFactory* sourceFactory = nullptr;  ///< Used only during the creation
    const PDFOperationControl* operationControl = nullptr;  ///< Used only during the creation; a canceled list is not valid
    int maximumDepth = 64;                                  ///< Nesting of groups
    int maximumSpaceCount = 256;                            ///< Different blending spaces; the next groups have the space of their parent
    int maximumElementCount = 5000000;
    qint64 maximumMemory = qint64(512) * 1024 * 1024;       ///< Memory for the buffers of one thread
};

Q_DECLARE_OPERATORS_FOR_FLAGS(PDFRasterDrawListSettings::Shortcuts)

/// A scene prepared for drawing by one matrix and one size: shapes, clips, colors converted to the space of their group, groups
/// without those that have no effect, elements sorted into tiles. It is immutable, more threads draw it at once.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterDrawList
{
public:
    /// What the renderer cannot draw yet. Items with it are left out with an error of the type NotImplemented.
    enum Feature
    {
        NoFeature       = 0x0000,
        FeatureImage    = 0x0001,   ///< Images and stencil masks
        FeatureShading  = 0x0002,
        FeatureTiling   = 0x0004,
        FeatureSoftMask = 0x0008,
        FeatureOverprint = 0x0010   ///< Overprint that keeps a component of the backdrop
    };
    Q_DECLARE_FLAGS(Features, Feature)

    explicit PDFRasterDrawList(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings);
    ~PDFRasterDrawList();

    PDFRasterDrawList(const PDFRasterDrawList&) = delete;
    PDFRasterDrawList& operator=(const PDFRasterDrawList&) = delete;

    /// Can it be drawn? If not, the reason is in the errors, or the preparation was canceled.
    bool isValid() const { return m_isValid; }

    const QList<PDFRenderError>& getErrors() const { return m_errors; }
    Features getMissingFeatures() const { return m_missingFeatures; }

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

    // Content; the group 0 is the page

    int getGroupCount() const { return int(m_groups.size()); }
    const PDFRasterDrawGroup& getGroup(int index) const { return m_groups[index]; }
    int getElementCount() const { return int(m_elements.size()); }
    const PDFRasterDrawElement& getElement(int index) const { return m_elements[index]; }
    const PDFRasterDrawPart& getPart(int index) const { return m_parts[index]; }
    const PDFRasterShape& getShape(int index) const { return m_shapes[index]; }
    const PDFRasterClips& getClips() const { return *m_clips; }
    const float* getColor(int index) const { return m_colors.data() + index; }
    const PDFRasterSource& getSource(int index) const { return *m_sources[index]; }
    const PDFRasterMask& getMask(int index) const { return *m_masks[index]; }
    const PDFColorSpacePointer& getSpace(int index) const { return m_spaces[index]; }
    int getSpaceComponentCount(int index) const { return m_spaceComponentCounts[index]; }
    const PDFRasterColorConversion& getConversion(int index) const { return *m_conversions[index]; }
    PDFRasterDrawListSettings::Shortcuts getShortcuts() const { return m_shortcuts; }

    /// Blending space of the page group
    const PDFColorSpacePointer& getPageColorSpace() const { return m_spaces.front(); }
    const PDFCMSPointer& getCms() const { return m_cms; }
    RenderingIntent getPageIntent() const { return m_pageIntent; }

    /// Memory for the buffers of one thread in bytes
    qint64 getMemorySize() const { return m_memorySize; }

private:
    friend class PDFRasterDrawListBuilder;

    /// An element in more tiles is not sorted into them
    static constexpr int MAXIMUM_BINS = 16;

    bool m_isValid = false;
    QSize m_size;
    int m_tileSize = 0;
    int m_tileColumns = 0;
    int m_tileRows = 0;
    qint64 m_memorySize = 0;
    PDFRasterDrawListSettings::Shortcuts m_shortcuts;
    PDFCMSPointer m_cms;
    RenderingIntent m_pageIntent = RenderingIntent::RelativeColorimetric;
    QList<PDFRenderError> m_errors;
    Features m_missingFeatures;

    std::vector<PDFRasterDrawGroup> m_groups;
    std::vector<PDFRasterDrawElement> m_elements;
    std::vector<PDFRasterDrawPart> m_parts;
    std::vector<PDFRasterShape> m_shapes;
    std::vector<float> m_colors;
    std::vector<std::shared_ptr<const PDFRasterSource>> m_sources;
    std::vector<std::shared_ptr<const PDFRasterMask>> m_masks;
    std::vector<PDFColorSpacePointer> m_spaces;
    std::vector<int> m_spaceComponentCounts;
    std::vector<std::shared_ptr<const PDFRasterColorConversion>> m_conversions;
    std::shared_ptr<const PDFRasterClips> m_clips;

    /// Beginnings of the bins in m_binItems, one more than the tiles of the group
    std::vector<int> m_binOffsets;
    std::vector<int> m_binItems;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(PDFRasterDrawList::Features)

}   // namespace pdf

#endif // PDFRASTERDRAWLIST_H
