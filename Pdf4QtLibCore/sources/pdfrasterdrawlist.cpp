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

#include "pdfrasterdrawlist.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfrasterimage.h"
#include "pdfoperationcontrol.h"
#include "pdfpattern.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace pdf
{

PDFRasterSource::~PDFRasterSource() = default;

QRect PDFRasterSource::getBounds() const
{
    // More than the largest page, on both sides
    constexpr int MAXIMUM_COORDINATE = 1 << 29;
    return QRect(QPoint(-MAXIMUM_COORDINATE, -MAXIMUM_COORDINATE), QPoint(MAXIMUM_COORDINATE, MAXIMUM_COORDINATE));
}

PDFRasterContentFilter::Colors PDFRasterContentFilter::getColor(const PDFAbstractColorSpace* space)
{
    using ColorSpace = PDFAbstractColorSpace::ColorSpace;

    // The base space of an Indexed space is never an Indexed one
    if (space && space->getColorSpace() == ColorSpace::Indexed)
    {
        space = static_cast<const PDFIndexedColorSpace*>(space)->getBaseColorSpace().data();
    }

    switch (space ? space->getColorSpace() : ColorSpace::Invalid)
    {
        case ColorSpace::DeviceGray:
            return DeviceGray;
        case ColorSpace::DeviceRGB:
            return DeviceRGB;
        case ColorSpace::DeviceCMYK:
            return DeviceCMYK;
        case ColorSpace::ICCBased:
            return ICCBased;
        case ColorSpace::CalGray:
        case ColorSpace::CalRGB:
        case ColorSpace::Lab:
            return Calibrated;
        case ColorSpace::Separation:
        case ColorSpace::DeviceN:
            return Spot;
        default:
            return Colors();
    }
}

bool PDFRasterSourceFactory::Request::takeBudget(qint64 work, qint64 memory) const
{
    if (nesting.preparation->takeBudget(work, memory))
    {
        return true;
    }
    reportError(RenderErrorType::Error, PDFTranslationContext::tr("The shadings, patterns and images of the page are too complex, some of them are not painted."));
    return false;
}

PDFRasterMask::~PDFRasterMask() = default;
PDFRasterSourceFactory::~PDFRasterSourceFactory() = default;

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterDrawListBuilder
// ---------------------------------------------------------------------------------------------------------------------

/// Creates a draw list: a tree of nodes from the scene, on which the shortcuts are applied from the innermost groups, then the
/// arrays of the list.
class PDFRasterDrawListBuilder
{
public:
    explicit PDFRasterDrawListBuilder(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings, const PDFRasterDrawListRoot& root, PDFRasterDrawList& list);

    void build();

private:
    using Shortcut = PDFRasterDrawListSettings::Shortcut;
    using Mask = PDFRasterComponents::Mask;

    /// Color of an object
    struct Paint
    {
        bool isPainted = false;
        double alpha = 1.0;
        std::vector<float> color;   ///< Tints of the components of the group; empty = the colors are in the source
        int source = -1;
        Mask kept = 0;              ///< Components kept by the overprint
    };

    /// An element with everything in it
    struct Node
    {
        QRect bounds;
        BlendMode blendMode = BlendMode::Normal;
        bool isAlphaShape = false;
        std::array<int, 2> clips = { 0, 0 };
        int mask = -1;
        Paint fill;                 ///< The alpha of a group is here
        Paint stroke;
        std::vector<PDFRasterDrawPart> parts;
        bool isCover = false;

        bool isGroup = false;
        bool isIsolated = false;
        bool isKnockout = false;
        int space = 0;
        int conversion = -1;
        std::vector<Node> children;
    };

    using Nodes = std::vector<Node>;

    /// Everything on which a source depends besides the settings of the list. Objects with the same key have one source.
    struct SourceKey
    {
        PDFRasterPaint::Type type = PDFRasterPaint::Type::None;     ///< Shading or Tiling
        int index = -1;                         ///< In the array of the scene, which belongs to the type
        std::vector<int> spaces;                ///< Context::spaces, a device space can mean each of them (11.7.2)
        std::array<quint64, 9> matrix = { };    ///< Bits of the matrix of the item, if the source depends on it
        int renderingIntent = 0;                ///< Of the item, if the source depends on it
        int blackPointCompensation = 0;
        bool isBackdrop = false;                ///< Request::isBackdrop, if the source depends on it

        bool operator<(const SourceKey& other) const
        {
            return std::tie(type, index, spaces, matrix, renderingIntent, blackPointCompensation, isBackdrop) <
                   std::tie(other.type, other.index, other.spaces, other.matrix, other.renderingIntent, other.blackPointCompensation, other.isBackdrop);
        }
    };

    /// The group in which an item is
    struct Context
    {
        int space = 0;
        std::vector<int> spaces;    ///< Different spaces of the groups from the page to this one, without those of a parent repeated by its child
        PDFRasterGroupColorsPointer colors;
        bool isKnockout = false;
        bool isBackdrop = false;    ///< Can the initial backdrop have a color?
        int depth = 0;
    };

    bool isShortcut(Shortcut shortcut) const { return m_settings.shortcuts.testFlag(shortcut); }

    // Root

    /// Sets the inks, the spaces around the root and its own one
    void setRootColors(Context* context);
    void setVisibleArea();
    std::shared_ptr<const PDFRasterClips> createClips() const;

    void reportError(RenderErrorType type, const QString& message);
    void reportNotPrepared();

    // Colors

    /// \returns the index of the space, or -1, if there are too many of them
    int addSpace(const PDFColorSpacePointer& space);
    int addConversion(int source, int target, PDFRasterConversionMode mode);

    /// Takes the spot inks of the settings
    void addInks();

    PDFRasterGroupColorsPointer createGroupColors(const Context* parent, int space) const;
    const PDFRasterObjectColorConversion& getConversion(const PDFColorSpacePointer& space, const Context& context, PDFRasterConversionMode mode);
    static PDFRasterConversionMode getMode(const PDFRasterItem& item) { return { item.state.renderingIntent, item.state.blackPointCompensation }; }

    /// Does the filter of the content hide the part of the item painted by \p paint?
    bool isHidden(const PDFRasterItem& item, const PDFRasterPaint& paint) const;
    bool isOverprinted(const PDFRasterItem& item, bool isStroke) const { return m_settings.isOverprintUsed && (isStroke ? item.state.overprint.overprintStroking : item.state.overprint.overprintFilling); }

    /// Components of the group that the overprint of the item keeps, if its color specifies only the \p painted ones
    Mask getKeptComponents(const PDFRasterItem& item, bool isStroke, const Context& context, Mask painted) const;

    /// \returns false, if the item cannot be painted
    bool preparePaint(const PDFRasterItem& item, const PDFRasterPaint& paint, bool isStroke, const Context& context, Paint& result);
    /// Joined images (PDFRasterSourceFactory::Request::strips)
    using Strips = std::vector<PDFRasterSourceFactory::Strip>;

    bool prepareSource(const PDFRasterItem& item, bool isStroke, const Context& context, Paint& result, const Strips& strips = Strips());

    /// Creates the source, or finds a shared one
    /// \returns the index in the list, or -1
    int addSource(const PDFRasterItem& item, bool isStroke, const Context& context, const Strips& strips);

    /// Can there be a color under an object of the group?
    static bool isBackdrop(const Context& context) { return !context.isKnockout || context.isBackdrop; }

    /// Is B, or a glyph in the text rendering mode 2, a non-knockout group, whose stroke is painted over the fill (11.7.4.4)?
    bool isOverprintGroup(const PDFRasterItem& item) const;

    /// Can the source of an object see a color under it? The stroke of B can see the fill.
    bool isSourceBackdrop(const PDFRasterItem& item, bool isStroke, const Context& context) const { return isBackdrop(context) || (isStroke && isOverprintGroup(item)); }

    /// Is an object of the group painted over nothing, so its blend mode and its overprint have no effect?
    bool isEmptyBackdrop(const Context& context) const { return !isBackdrop(context) && isShortcut(Shortcut::KnockoutNormal); }

    /// The key of a source, which can be shared by more objects
    std::optional<SourceKey> getSourceKey(const PDFRasterItem& item, bool isStroke, const Context& context) const;

    /// Pixels that the paint can change
    QRect getPaintBounds(const Paint& paint) const;
    PDFRasterSourceFactory::ErrorFunction createErrorFunction() { return [this](RenderErrorType type, const QString& message) { reportError(type, message); }; }

    /// \param depth Groups around the item
    /// \param mask Is changed only to the index of the mask
    bool prepareMask(const PDFRasterItem& item, int depth, int& mask);

    // Items

    /// Is the item surely out of the visible part of the page? It is a quick test of its box.
    bool isOutside(const PDFRasterItem& item) const;

    void addItem(const PDFRasterItem& item, const Context& context, Nodes& nodes);
    void addPath(const PDFRasterItem& item, const Context& context, Nodes& nodes);
    void addGlyphs(const PDFRasterItem& item, const Context& context, Nodes& nodes);
    void addArea(const PDFRasterItem& item, const Context& context, Nodes& nodes);
    void addImage(const PDFRasterItem& item, const Context& context, Nodes& nodes);

    /// Adds an image, or joined images as one object
    /// \param shape The area of all of them
    /// \param clip Clip, 0 = none
    void addImage(const PDFRasterItem& item, PDFRasterShape&& shape, int clip, const Strips& strips, const Context& context, Nodes& nodes);

    /// Adds the images from the item \p begin on, if there are strips thinner than a pixel among them
    /// \param checkedEnd The first item, which has not been searched yet
    /// \returns the first item that is not added yet
    size_t addStrips(const std::vector<int>& items, size_t begin, size_t& checkedEnd, const Context& context, Nodes& nodes);

    /// Adds images as one object
    void addJoined(const Strips& strips, int clip, const Context& context, Nodes& nodes);

    /// Area of the clip, if it is a rectangle parallel to the axes
    const std::optional<QRectF>& getClipBox(int clip);

    /// Adds an image, or joined images, of a nested list. Its sides are rounded in the drawing, so it can be moved.
    void addMovedImage(const PDFRasterItem& item, PDFRasterImageArea&& area, int clip, const Strips& strips, const Context& context, Nodes& nodes);
    void addGroup(const PDFRasterItem& item, const Context& context, Nodes& nodes);
    Nodes createChildren(const PDFRasterGroup& group, const Context& context);

    Node createNode(const PDFRasterItem& item, const Context& context) const;
    int addShape(PDFRasterShape&& shape);
    void addPart(int fill, int stroke, Node& node);

    /// Adds an object that is filled and stroked; as the group of 11.7.4.4, if it has to be
    void addFillStroke(const PDFRasterItem& item, Node&& node, const Context& context, Nodes& nodes);

    /// Adds an object, if it can change something
    void addObject(Node&& node, const Context& context, Nodes& nodes);

    // Shortcuts

    void addGroupNode(Node&& node, const Context& context, Nodes& nodes);

    /// Replaces the group by its only element, if the element can have the properties of both
    void replaceBySingleElement(Node& node) const;

    /// Is only Normal without the overprint used by the elements, also by those of nested non-isolated groups and in the cells of patterns?
    /// Nothing depends on the color of the backdrop then.
    bool isNormalOnly(const Nodes& nodes) const;

    static bool isOverprinted(const Node& node) { return (node.fill.kept | node.stroke.kept) != 0; }

    /// Is the object painted by a color that depends on the backdrop?
    bool isBackdropUsed(const Paint& paint) const { return paint.source >= 0 && m_list.m_sources[paint.source]->isBackdropUsed(); }
    bool isBackdropUsed(const Node& node) const { return isBackdropUsed(node.fill) || isBackdropUsed(node.stroke); }

    /// Is the opacity of all elements 1, that is their alpha is their shape?
    bool isOpaque(const Nodes& nodes) const;
    bool isOpaque(const Node& node) const;
    bool isOpaque(const Paint& paint, const Node& node) const;

    /// Has the source of the color an opacity of its own?
    bool isTranslucent(const Paint& paint) const;
    static bool isPlain(const Node& node) { return node.blendMode == BlendMode::Normal && node.fill.alpha == 1.0 && node.mask < 0; }

    bool hasFreeClip(const Node& node);

    /// Covers the clip the rectangle completely? It is decided from the geometry, the time does not depend on the size of the picture. A
    /// clip that is not simple (text) never does.
    bool isClipFull(int clip, const QRect& rect);

    // The list

    int addColor(const std::vector<float>& color);

    /// Stored tints of a color in a group with the space: all planes up to the last one
    int getColorSize(int space) const { return m_list.m_inks.empty() ? m_list.m_spaceComponentCounts[space] : PDFRasterComponents::getInk(int(m_list.m_inks.size())); }
    PDFRasterDrawPaint createDrawPaint(const Paint& paint);
    void flatten(int groupIndex, Nodes&& nodes);
    void finishGroups();
    Mask getPaintComponents(const PDFRasterDrawPaint& paint, int space, Mask components) const;
    qint64 getMemorySize(int groupIndex, const PDFRasterDrawGroup* parent) const;

    /// Counts the planes kept for the clips and masks, and finds, whether everything can be moved
    void finishElements();
    void createBins();

    /// Is the preparation canceled, or has the page too many objects?
    bool isStopped();

    /// Pixels of a row for the test of a clip
    static constexpr int CLIP_ROW = 16;

    /// In m_masks: a mask over the limits
    static constexpr int REFUSED_MASK = -2;

    const PDFRasterScene& m_scene;
    const PDFRasterDrawListSettings& m_settings;
    PDFRasterDrawListSettings m_maskSettings;   ///< For the lists of soft masks
    const PDFRasterDrawListRoot& m_root;
    const std::shared_ptr<PDFRasterPreparation> m_preparation;
    PDFRasterDrawList& m_list;
    QRect m_page;                           ///< The whole picture
    QRect m_visible;                        ///< Its part inside of the visible box of the page
    int m_boxClip = 0;                      ///< Clip of everything (the bounding box of a cell), 0 = none

    // A page can have thousands of masks, so a list must not cost anything for all the groups and masks of the scene
    std::unordered_set<int> m_visitedGroups;

    std::map<int, int> m_masks;             ///< Index in the list for the soft masks of the scene, -1 = not created, REFUSED_MASK
    std::map<std::tuple<int, int, PDFRasterConversionMode>, int> m_conversions; ///< Source, target

    using ObjectConversionKey = std::tuple<const PDFAbstractColorSpace*, PDFRasterGroupColorsPointer, PDFRasterConversionMode>;
    std::map<ObjectConversionKey, PDFRasterObjectColorConversion> m_objectConversions;
    std::map<SourceKey, int> m_sharedSources;           ///< Index in the list, -1 = not created
    std::map<int, std::optional<QRectF>> m_clipBoxes;   ///< getClipBox
    PDFGraphicsKernelMemory m_memory;
    PDFRasterShape::Workspace m_workspace;
    PDFRasterOutlineCache m_outlineCache;
};

PDFRasterDrawListBuilder::PDFRasterDrawListBuilder(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings, const PDFRasterDrawListRoot& root, PDFRasterDrawList& list) :
    m_scene(scene),
    m_settings(settings),
    m_maskSettings(settings),
    m_root(root),
    m_preparation(root.nesting.preparation ? root.nesting.preparation : std::make_shared<PDFRasterPreparation>(settings)),
    m_list(list),
    m_page(QPoint(0, 0), settings.size),
    m_visible(m_page)
{
    m_maskSettings.filter = PDFRasterContentFilter();
}

void PDFRasterDrawListBuilder::reportError(RenderErrorType type, const QString& message)
{
    const auto isSame = [&message](const PDFRenderError& error) { return error.message == message; };
    QList<PDFRenderError>& errors = m_preparation->errors;
    if (std::none_of(errors.cbegin(), errors.cend(), isSame))
    {
        errors.push_back(PDFRenderError(type, message));
    }
}

void PDFRasterDrawListBuilder::reportNotPrepared()
{
    // A safety net: the sources report the reasons that they know by themselves and are created then
    reportError(RenderErrorType::Error, PDFTranslationContext::tr("An image, a shading, a pattern or a soft mask cannot be prepared, the objects with it are not painted."));
}

void PDFRasterDrawListBuilder::setRootColors(Context* context)
{
    if (m_root.kind == PDFRasterDrawListRoot::Kind::Cell && m_root.groupColors)
    {
        for (const PDFColorSpacePointer& space : m_root.groupColors->spaces)
        {
            context->space = std::max(addSpace(space), 0);
            context->spaces.push_back(context->space);
        }
        m_list.m_inks = m_root.groupColors->inks;
        context->colors = m_root.groupColors;
        return;
    }

    // The space of a group of the scene, or of its parent; a page group without a space has that of the output
    const auto getSpace = [](const PDFColorSpacePointer& space, const PDFColorSpacePointer& defaultSpace)
    {
        for (const PDFColorSpacePointer& candidate : { space, defaultSpace })
        {
            if (PDFRasterColorSpaceHelper::isBlendingSpace(candidate))
            {
                return candidate;
            }
        }
        return PDFRasterColorSpaceHelper::createDevice(3);
    };

    addSpace(getSpace(m_scene.groups[size_t(m_root.group)].colorSpace, m_root.kind == PDFRasterDrawListRoot::Kind::Page ? m_settings.pageColorSpace : PDFColorSpacePointer()));
    context->spaces.push_back(0);
    if (m_root.kind != PDFRasterDrawListRoot::Kind::SoftMask)
    {
        addInks();
    }
    context->colors = createGroupColors(nullptr, 0);
}

void PDFRasterDrawListBuilder::setVisibleArea()
{
    if (m_root.kind != PDFRasterDrawListRoot::Kind::Page)
    {
        m_visible = m_boxClip != 0 ? m_list.m_clips->getBounds(m_boxClip) : m_page;
        return;
    }

    // Pixels touched by the visible box of the page. A small error of the matrix must not add a row of pixels.
    const QRectF pageBox = m_settings.toDevice.mapRect(m_scene.pageBox);
    if (pageBox.isValid() && std::isfinite(pageBox.right() + pageBox.bottom()))
    {
        constexpr double EPSILON = 1e-6;
        const QRectF box = pageBox.intersected(QRectF(m_page));
        const int left = qFloor(box.left() + EPSILON);
        const int top = qFloor(box.top() + EPSILON);
        m_visible = QRect(QPoint(left, top), QPoint(qCeil(box.right() - EPSILON) - 1, qCeil(box.bottom() - EPSILON) - 1)).intersected(m_page);
    }
}

std::shared_ptr<const PDFRasterClips> PDFRasterDrawListBuilder::createClips() const
{
    using Mode = PDFRasterClips::Mode;
    if (m_root.kind != PDFRasterDrawListRoot::Kind::Cell)
    {
        return m_root.clips ? m_root.clips : std::make_shared<PDFRasterClips>(m_scene.clips, m_settings.toDevice, m_page, Mode::OnDemand, m_settings.operationControl);
    }

    // The clips of a cell are in the space of the pattern, and its bounding box clips each of them
    using Element = PDFRasterGeometry::Element;
    const std::shared_ptr<PDFRasterGeometry> box = std::make_shared<PDFRasterGeometry>();
    const QRectF& rect = m_root.boundingBox;
    box->bounds = rect;
    box->elements = { Element::Move, Element::Line, Element::Line, Element::Line, Element::Close };
    box->points = { rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft() };
    return std::make_shared<PDFRasterClips>(m_scene.clips, m_settings.toDevice, m_page, Mode::OnDemand, m_settings.operationControl, PDFRasterClipLimits(), box,
                                            m_root.clips ? m_root.clips->getBudget() : PDFRasterClipBudgetPointer());
}

void PDFRasterDrawListBuilder::build()
{
    m_list.m_size = m_settings.size;
    m_list.m_tileSize = m_settings.tileSize;
    m_list.m_shortcuts = m_settings.shortcuts;
    m_list.m_cms = m_settings.cms;
    m_list.m_pageIntent = m_settings.pageIntent;

    const bool isTileSizeValid = m_settings.tileSize == 64 || m_settings.tileSize == 128 || m_settings.tileSize == 256;
    constexpr int MAXIMUM_SIZE = 1 << 20;
    const bool isRootValid = m_root.group >= 0 && size_t(m_root.group) < m_scene.groups.size();
    if (!isTileSizeValid || m_settings.size.isEmpty() || m_settings.size.width() > MAXIMUM_SIZE || m_settings.size.height() > MAXIMUM_SIZE || !m_settings.cms || !isRootValid || m_scene.clips.empty())
    {
        addSpace(PDFRasterColorSpaceHelper::createDevice(3));
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The page cannot be drawn, its size or parameters are not valid."));
        return;
    }

    m_preparation->elementCount += m_root.kind != PDFRasterDrawListRoot::Kind::Page ? PDFRasterPreparation::LIST_COST : 0;
    m_preparation->elementCount += m_root.kind == PDFRasterDrawListRoot::Kind::Cell ? qint64(m_scene.clips.size()) / PDFRasterPreparation::CLIPS_OF_ELEMENT : 0;
    if (m_preparation->elementCount > m_settings.maximumElementCount)
    {
        m_preparation->isTooLarge = true;
        return;
    }

    const PDFRasterGroup& rootGroup = m_scene.groups[size_t(m_root.group)];
    Context context;
    setRootColors(&context);

    const std::shared_ptr<const PDFRasterClips> clips = createClips();
    m_list.m_clips = clips;
    m_boxClip = clips->getBoxClip();
    setVisibleArea();
    m_memory.allocate(CLIP_ROW * sizeof(float));

    context.isKnockout = rootGroup.knockout;
    context.isBackdrop = m_root.isBackdrop;
    context.depth = m_root.nesting.depth;
    m_visitedGroups.insert(m_root.group);
    Nodes nodes = createChildren(rootGroup, context);
    if (clips != m_root.clips)
    {
        std::const_pointer_cast<PDFRasterClips>(clips)->endPreparation();
    }
    // The clips of an object can be empty only because of the cancellation
    if (m_preparation->isCanceled || clips->isCanceled())
    {
        m_preparation->isCanceled = true;
        return;
    }
    if (m_preparation->isTooLarge)
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The page has too many objects."));
        return;
    }

    if (clips->isSimplified())
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The clipping paths of the page are too complex, some of them are simplified."));
    }

    // The shape of a nested list is needed by the element painted by it
    m_list.m_isOpaque = isOpaque(nodes);
    PDFRasterDrawGroup group;
    group.bounds = m_visible;
    group.space = context.space;
    group.isKnockout = rootGroup.knockout;
    const bool isShapeOfKind = m_root.kind == PDFRasterDrawListRoot::Kind::Cell ? !m_list.m_isOpaque : m_settings.isPageShapeUsed && m_root.kind == PDFRasterDrawListRoot::Kind::Page;
    group.isShapeUsed = m_root.isShapeNeeded || isShapeOfKind;
    group.isBackdropUsed = m_root.isBackdrop && !(isShortcut(Shortcut::IsolateNormal) && isNormalOnly(nodes));
    m_list.m_groups.push_back(group);
    flatten(0, std::move(nodes));
    finishGroups();
    finishElements();

    qint64 maskSize = 0;
    for (const std::shared_ptr<const PDFRasterMask>& mask : m_list.m_masks)
    {
        maskSize = std::max(maskSize, mask->getMemorySize(m_settings.tileSize));
    }
    m_list.m_memorySize = getMemorySize(0, nullptr) + maskSize;
    if (m_list.m_memorySize > m_settings.maximumMemory)
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The page needs too much memory."));
        return;
    }

    m_list.m_tileColumns = (m_settings.size.width() + m_settings.tileSize - 1) / m_settings.tileSize;
    m_list.m_tileRows = (m_settings.size.height() + m_settings.tileSize - 1) / m_settings.tileSize;
    createBins();
    m_list.m_isValid = true;
}

// Colors

void PDFRasterDrawListBuilder::addInks()
{
    // /All and /None are no inks, and the process colorants are components of the groups
    static const std::array<QByteArray, 6> OTHER_NAMES = { "All", "None", "Cyan", "Magenta", "Yellow", "Black" };
    std::vector<QByteArray>& inks = m_list.m_inks;
    for (const QByteArray& ink : m_settings.inks)
    {
        if (std::find(OTHER_NAMES.cbegin(), OTHER_NAMES.cend(), ink) != OTHER_NAMES.cend() || std::find(inks.cbegin(), inks.cend(), ink) != inks.cend())
        {
            continue;
        }
        if (inks.size() == size_t(PDFRasterComponents::MAXIMUM_INKS))
        {
            reportError(RenderErrorType::Warning, PDFTranslationContext::tr("The output has too many spot inks, some of them are painted by the process colors."));
            break;
        }
        inks.push_back(ink);
    }
}

int PDFRasterDrawListBuilder::addSpace(const PDFColorSpacePointer& space)
{
    std::vector<PDFColorSpacePointer>& spaces = m_list.m_spaces;
    const auto it = std::find_if(spaces.cbegin(), spaces.cend(), [&space](const PDFColorSpacePointer& other) { return other->equals(space.data()); });
    if (it != spaces.cend())
    {
        return int(std::distance(spaces.cbegin(), it));
    }
    if (!spaces.empty() && int(spaces.size()) >= m_settings.maximumSpaceCount)
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The transparency groups have too many color spaces."));
        return -1;
    }

    spaces.push_back(space);
    m_list.m_spaceComponentCounts.push_back(int(space->getColorComponentCount()));
    return int(spaces.size()) - 1;
}

int PDFRasterDrawListBuilder::addConversion(int source, int target, PDFRasterConversionMode mode)
{
    const std::tuple<int, int, PDFRasterConversionMode> key(source, target, mode);
    const auto it = m_conversions.find(key);
    if (it != m_conversions.cend())
    {
        return it->second;
    }

    const int index = int(m_list.m_conversions.size());
    m_list.m_conversions.push_back(std::make_shared<PDFRasterColorConversion>(m_list.m_spaces[source], m_list.m_spaces[target], m_settings.cms, mode));
    m_conversions.emplace(key, index);
    return index;
}

PDFRasterGroupColorsPointer PDFRasterDrawListBuilder::createGroupColors(const Context* parent, int space) const
{
    const std::shared_ptr<PDFRasterGroupColors> colors = std::make_shared<PDFRasterGroupColors>();
    if (parent)
    {
        *colors = *parent->colors;
    }
    else
    {
        colors->inks = m_list.m_inks;
        colors->cms = m_settings.cms;
    }
    colors->spaces.push_back(m_list.m_spaces[space]);
    return colors;
}

const PDFRasterObjectColorConversion& PDFRasterDrawListBuilder::getConversion(const PDFColorSpacePointer& space, const Context& context, PDFRasterConversionMode mode)
{
    // The spaces live as long as the scene, the colors of the groups are in the key too
    const ObjectConversionKey key(space.data(), context.colors, mode);
    auto it = m_objectConversions.find(key);
    if (it == m_objectConversions.end())
    {
        it = m_objectConversions.emplace(key, PDFRasterObjectColorConversion(space, context.colors, mode)).first;
    }
    return it->second;
}

bool PDFRasterDrawListBuilder::isHidden(const PDFRasterItem& item, const PDFRasterPaint& paint) const
{
    using Filter = PDFRasterContentFilter;
    using ItemType = PDFRasterItem::Type;

    // The color of a tiling pattern is that of the objects in its cell
    const PDFAbstractColorSpace* space = nullptr;
    Filter::Contents contents;
    if (paint.type == PDFRasterPaint::Type::Color)
    {
        contents = item.type == ItemType::Glyphs ? Filter::Text : Filter::Vectors;
        space = paint.colorSpace.data();
    }
    else if (paint.type == PDFRasterPaint::Type::Tiling)
    {
        contents = Filter::Patterns;
    }
    else if (paint.type == PDFRasterPaint::Type::Shading)
    {
        contents = Filter::Shadings;
        const bool isValid = paint.pattern >= 0 && size_t(paint.pattern) < m_scene.shadings.size() && m_scene.shadings[size_t(paint.pattern)].pattern;
        const PDFShadingPattern* pattern = isValid ? m_scene.shadings[size_t(paint.pattern)].pattern->getShadingPattern() : nullptr;
        space = pattern ? pattern->getColorSpace() : nullptr;
    }

    if (item.type == ItemType::Image || item.type == ItemType::StencilMask)
    {
        contents = Filter::Images;
        if (item.type == ItemType::Image)
        {
            space = item.image >= 0 && size_t(item.image) < m_scene.images.size() ? m_scene.images[size_t(item.image)]->getColorSpace().data() : nullptr;
        }
    }
    return (contents & m_settings.filter.hiddenContents) || (Filter::getColor(space) & m_settings.filter.hiddenColors);
}

PDFRasterDrawListBuilder::Mask PDFRasterDrawListBuilder::getKeptComponents(const PDFRasterItem& item, bool isStroke, const Context& context, Mask painted) const
{
    return isOverprinted(item, isStroke) && !m_root.isAlphaOnly ? context.colors->getComponents() & ~painted : 0;
}

bool PDFRasterDrawListBuilder::preparePaint(const PDFRasterItem& item, const PDFRasterPaint& paint, bool isStroke, const Context& context, Paint& result)
{
    result.alpha = PDFRasterColorSpaceHelper::clamp(isStroke ? item.state.strokeAlpha : item.state.fillAlpha);
    if (isHidden(item, paint))
    {
        return true;
    }

    switch (paint.type)
    {
        case PDFRasterPaint::Type::None:
            return true;
        case PDFRasterPaint::Type::Shading:
            return prepareSource(item, isStroke, context, result);
        case PDFRasterPaint::Type::Tiling:
            return prepareSource(item, isStroke, context, result);
        case PDFRasterPaint::Type::Color:
            break;
    }

    if (!paint.colorSpace || paint.colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Pattern || paint.colorSpace->getColorComponentCount() != paint.color.size())
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The color of an object is not valid."));
        return false;
    }

    const PDFRasterObjectColorConversion& conversion = getConversion(paint.colorSpace, context, getMode(item));
    if (!conversion.isPainted())
    {
        return true;
    }

    std::array<PDFColorComponent, PDFColor::MAXIMUM_SIZE> color = { };
    for (size_t i = 0; i < paint.color.size(); ++i)
    {
        color[i] = paint.color[i];
    }

    // With the nonzero overprint mode the zeros of a color given directly in DeviceCMYK are not painted (Table 146, the first row)
    const Mask zeros = item.state.overprint.overprintMode == 1 ? conversion.getZeroComponents(color.data(), paint.isDefaultCmyk) : 0;
    result.kept = getKeptComponents(item, isStroke, context, conversion.getComponents() & ~zeros);
    result.isPainted = true;
    if (m_root.isAlphaOnly)
    {
        // The object is painted, but by no component
        result.color.assign(size_t(getColorSize(context.space)), 0.0f);
        return true;
    }
    const PDFRasterObjectColorConversion::Tints tints = conversion.getTints(color.data());
    result.color.assign(tints.cbegin(), tints.cbegin() + getColorSize(context.space));
    return true;
}

bool PDFRasterDrawListBuilder::prepareSource(const PDFRasterItem& item, bool isStroke, const Context& context, Paint& result, const Strips& strips)
{
    result.source = addSource(item, isStroke, context, strips);
    result.isPainted = result.source >= 0;
    if (result.isPainted && result.color.empty())
    {
        result.kept = getKeptComponents(item, isStroke, context, m_list.m_sources[result.source]->getPaintedComponents());
    }
    return result.isPainted;
}

int PDFRasterDrawListBuilder::addSource(const PDFRasterItem& item, bool isStroke, const Context& context, const Strips& strips)
{
    const std::optional<SourceKey> key = getSourceKey(item, isStroke, context);
    if (const auto it = key ? m_sharedSources.find(*key) : m_sharedSources.end(); it != m_sharedSources.end())
    {
        return it->second;
    }

    std::shared_ptr<const PDFRasterSource> paintSource;
    if (item.type == PDFRasterItem::Type::StencilMask && (item.fill.type == PDFRasterPaint::Type::Tiling || item.fill.type == PDFRasterPaint::Type::Shading))
    {
        // The pattern is prepared as for any other object, the stencil gives only the shape
        PDFRasterItem paintItem;
        paintItem.state = item.state;
        paintItem.matrix = item.matrix;
        paintItem.fill = item.fill;
        Paint paint;
        if (!prepareSource(paintItem, false, context, paint))
        {
            return -1;
        }
        paintSource = m_list.m_sources[size_t(paint.source)];
    }

    std::shared_ptr<const PDFRasterSource> source;
    if (m_settings.sourceFactory)
    {
        PDFRasterSourceFactory::Request request;
        request.scene = &m_scene;
        request.item = &item;
        request.isStroke = isStroke;
        request.colorSpace = m_list.m_spaces[context.space];
        request.groupColors = context.colors;
        request.isBackdrop = !m_root.isAlphaOnly && isSourceBackdrop(item, isStroke, context);
        request.paintSource = std::move(paintSource);
        request.strips = strips;
        request.nesting = PDFRasterNesting{ context.depth + 1, m_preparation };
        request.settings = &m_settings;
        request.clips = m_list.m_clips;
        request.reportError = createErrorFunction();
        source = m_settings.sourceFactory->createSource(request);
    }
    if (key)
    {
        m_sharedSources[*key] = source ? int(m_list.m_sources.size()) : -1;
    }
    if (!source)
    {
        // It is no error, if the creation was canceled; the list is not valid then
        if (!isStopped())
        {
            reportNotPrepared();
        }
        return -1;
    }

    m_list.m_sources.push_back(std::move(source));
    return int(m_list.m_sources.size()) - 1;
}

std::optional<PDFRasterDrawListBuilder::SourceKey> PDFRasterDrawListBuilder::getSourceKey(const PDFRasterItem& item, bool isStroke, const Context& context) const
{
    const PDFRasterPaint& paint = isStroke ? item.strokePaint : item.fill;
    const bool isImage = item.type == PDFRasterItem::Type::Image || item.type == PDFRasterItem::Type::StencilMask;
    if (isImage || (paint.type != PDFRasterPaint::Type::Shading && paint.type != PDFRasterPaint::Type::Tiling))
    {
        return std::nullopt;
    }

    // The matrix of a pattern and the rendering intent of a shading are in the scene with it
    SourceKey key;
    key.isBackdrop = paint.type == PDFRasterPaint::Type::Tiling && isSourceBackdrop(item, isStroke, context);
    key.type = paint.type;
    key.index = paint.pattern;
    key.spaces = context.spaces;
    return key;
}

QRect PDFRasterDrawListBuilder::getPaintBounds(const Paint& paint) const
{
    if (!paint.isPainted)
    {
        return QRect();
    }
    return paint.source >= 0 ? m_visible.intersected(m_list.m_sources[paint.source]->getBounds()) : m_visible;
}

bool PDFRasterDrawListBuilder::prepareMask(const PDFRasterItem& item, int depth, int& mask)
{
    const int index = item.state.softMask;
    if (index < 0)
    {
        return true;
    }
    if (size_t(index) >= m_scene.softMasks.size())
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The soft mask of an object is not valid."));
        return false;
    }

    const auto [it, isNew] = m_masks.emplace(index, -1);
    if (isNew)
    {
        std::shared_ptr<const PDFRasterMask> softMask;
        if (m_settings.sourceFactory)
        {
            PDFRasterSourceFactory::MaskRequest request;
            request.scene = &m_scene;
            request.softMask = index;
            request.settings = &m_maskSettings;
            request.clips = m_list.m_clips;
            request.reportError = createErrorFunction();
            request.nesting = PDFRasterNesting{ depth + 1, m_preparation };
            softMask = m_settings.sourceFactory->createMask(request);
        }
        if (softMask && softMask->getLimitedWork() > m_settings.maximumWork - m_list.m_limitedWork)
        {
            reportError(RenderErrorType::Error, PDFTranslationContext::tr("A soft mask is too complex, the objects with it are not painted."));
            it->second = REFUSED_MASK;
        }
        else if (softMask)
        {
            it->second = int(m_list.m_masks.size());
            m_list.m_limitedWork += softMask->getLimitedWork();
            m_list.m_masks.push_back(std::move(softMask));
        }
    }

    if (it->second < 0)
    {
        if (it->second != REFUSED_MASK)
        {
            reportNotPrepared();
        }
        return false;
    }
    mask = it->second;
    return true;
}

// Items

PDFRasterDrawListBuilder::Nodes PDFRasterDrawListBuilder::createChildren(const PDFRasterGroup& group, const Context& context)
{
    Nodes nodes;
    size_t checkedEnd = 0;
    for (size_t i = 0; i < group.items.size(); ++i)
    {
        if (isStopped())
        {
            break;
        }
        const int index = group.items[i];
        if (index >= 0 && size_t(index) < m_scene.items.size())
        {
            const size_t end = addStrips(group.items, i, checkedEnd, context, nodes);
            if (end != i)
            {
                i = end - 1;
                continue;
            }
            addItem(m_scene.items[index], context, nodes);
        }
    }
    return nodes;
}

PDFRasterDrawListBuilder::Node PDFRasterDrawListBuilder::createNode(const PDFRasterItem& item, const Context& context) const
{
    Node node;
    node.blendMode = item.state.blendMode;
    // The modes of PDF are before Compatible in the enumeration, the internal ones after it
    if (node.blendMode >= BlendMode::Compatible || isEmptyBackdrop(context) || m_root.isAlphaOnly)
    {
        node.blendMode = BlendMode::Normal;
    }
    node.isAlphaShape = item.state.alphaIsShape;
    node.clips[0] = item.state.clip > 0 && size_t(item.state.clip) < m_scene.clips.size() ? item.state.clip : 0;
    node.space = context.space;
    return node;
}

int PDFRasterDrawListBuilder::addShape(PDFRasterShape&& shape)
{
    if (m_boxClip != 0 && !m_list.m_clips->intersect(&shape, m_boxClip))
    {
        // Such a shape covers the pixels at the sides of the box a little more, it does not get out of them
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("An object of a pattern is too complex, it is not cut exactly by the bounding box of the cell."));
    }
    if (shape.isEmpty() || !shape.getBounds().intersects(m_visible))
    {
        return -1;
    }
    m_list.m_shapes.push_back(std::move(shape));
    return int(m_list.m_shapes.size()) - 1;
}

void PDFRasterDrawListBuilder::addPart(int fill, int stroke, Node& node)
{
    if (fill < 0 && stroke < 0)
    {
        return;
    }

    PDFRasterDrawPart part;
    part.fill = fill;
    part.stroke = stroke;
    part.bounds = fill >= 0 ? m_list.m_shapes[fill].getBounds() : QRect();
    part.bounds = stroke >= 0 ? part.bounds.united(m_list.m_shapes[stroke].getBounds()) : part.bounds;
    node.bounds = node.bounds.united(part.bounds);
    node.parts.push_back(part);
}

bool PDFRasterDrawListBuilder::isOutside(const PDFRasterItem& item) const
{
    QRectF box;
    if (item.type == PDFRasterItem::Type::Path && item.path && item.strokePaint.type == PDFRasterPaint::Type::None)
    {
        box = item.path->bounds;
    }
    else if (item.type == PDFRasterItem::Type::Image || item.type == PDFRasterItem::Type::StencilMask)
    {
        box = QRectF(0, 0, 1, 1);
    }
    else
    {
        return false;
    }

    // A thin shape is widened by less than a pixel, and so are the sides of an image. The box of large numbers is rounded: it is not used.
    constexpr double MAXIMUM_COORDINATE = 1.0e9;
    constexpr double MARGIN = 2.0;
    const QRectF deviceBox = (item.matrix * m_settings.toDevice).mapRect(box);
    const double largest = std::max({ std::abs(deviceBox.left()), std::abs(deviceBox.top()), std::abs(deviceBox.right()), std::abs(deviceBox.bottom()) });
    const double sum = deviceBox.left() + deviceBox.top() + deviceBox.right() + deviceBox.bottom();
    return std::isfinite(sum) && largest <= MAXIMUM_COORDINATE &&
           (deviceBox.right() < m_visible.left() - MARGIN || deviceBox.left() > m_visible.right() + 1 + MARGIN || deviceBox.bottom() < m_visible.top() - MARGIN || deviceBox.top() > m_visible.bottom() + 1 + MARGIN);
}

void PDFRasterDrawListBuilder::addItem(const PDFRasterItem& item, const Context& context, Nodes& nodes)
{
    if (isOutside(item))
    {
        // Its clip is not prepared for nothing
        return;
    }

    if (item.state.clip > 0 && size_t(item.state.clip) < m_scene.clips.size() && !m_list.m_clips->getBounds(item.state.clip).intersects(m_visible))
    {
        return;
    }

    switch (item.type)
    {
        case PDFRasterItem::Type::Path:
            addPath(item, context, nodes);
            break;
        case PDFRasterItem::Type::Glyphs:
            addGlyphs(item, context, nodes);
            break;
        case PDFRasterItem::Type::Image:
        case PDFRasterItem::Type::StencilMask:
            addImage(item, context, nodes);
            break;
        case PDFRasterItem::Type::Shading:
            addArea(item, context, nodes);
            break;
        case PDFRasterItem::Type::Group:
            addGroup(item, context, nodes);
            break;
    }
}

void PDFRasterDrawListBuilder::addPath(const PDFRasterItem& item, const Context& context, Nodes& nodes)
{
    Node node = createNode(item, context);
    if (!item.path || !preparePaint(item, item.fill, false, context, node.fill) || !preparePaint(item, item.strokePaint, true, context, node.stroke) || !prepareMask(item, context.depth, node.mask))
    {
        return;
    }

    const QTransform toDevice = item.matrix * m_settings.toDevice;
    const int fill = node.fill.isPainted ? addShape(PDFRasterShape::createFill(*item.path, toDevice, m_page, true)) : -1;
    const int stroke = node.stroke.isPainted ? addShape(PDFRasterShape::createStroke(*item.path, item.stroke, toDevice, m_page)) : -1;

    if (fill < 0 && stroke < 0)
    {
        return;
    }

    if (fill < 0 || stroke < 0)
    {
        // Only one shape is visible. An edge shared with the clip is counted once. Both shapes of B have one clip as a whole, so it
        // is not a part of them.
        PDFRasterShape& shape = m_list.m_shapes[size_t(std::max(fill, stroke))];
        (fill < 0 ? node.fill : node.stroke) = Paint();
        if (node.clips[0] != 0 && m_list.m_clips->intersect(&shape, node.clips[0]))
        {
            node.clips[0] = 0;
        }
        node.isCover = shape.isRectangle();
    }
    addPart(fill, stroke, node);
    addFillStroke(item, std::move(node), context, nodes);
}

void PDFRasterDrawListBuilder::addGlyphs(const PDFRasterItem& item, const Context& context, Nodes& nodes)
{
    Node node = createNode(item, context);
    if (!preparePaint(item, item.fill, false, context, node.fill) || !preparePaint(item, item.strokePaint, true, context, node.stroke) || !prepareMask(item, context.depth, node.mask))
    {
        return;
    }

    const QTransform toDevice = item.matrix * m_settings.toDevice;
    size_t glyphCount = 0;
    for (const PDFRasterGlyph& glyph : item.glyphs)
    {
        // A run can have millions of glyphs
        constexpr size_t CONTROL_PERIOD = 256;
        if (++glyphCount % CONTROL_PERIOD == 0 && isStopped())
        {
            return;
        }
        if (!glyph.outline)
        {
            continue;
        }

        const int fill = node.fill.isPainted ? addShape(PDFRasterShape::createFill(*glyph.outline, glyph.matrix * toDevice, m_page, false, &m_outlineCache)) : -1;
        int stroke = -1;
        if (node.stroke.isPainted)
        {
            // The pen is in the space of the item, so the outline has to be there too
            PDFRasterGeometry outline = *glyph.outline;
            for (QPointF& point : outline.points)
            {
                point = glyph.matrix.map(point);
            }
            outline.bounds = glyph.matrix.mapRect(outline.bounds);
            stroke = addShape(PDFRasterShape::createStroke(outline, item.stroke, toDevice, m_page));
        }
        addPart(fill, stroke, node);
    }

    if (node.parts.size() < 2)
    {
        addFillStroke(item, std::move(node), context, nodes);
        return;
    }

    if (!item.isTextKnockout)
    {
        // The glyphs are composited one after another. It is their union only for opaque glyphs painted by Normal, and where
        // the clip does not cut them: two glyphs over each other under a half covered pixel of the clip are not one half.
        // With the overprint, a part of a glyph can keep what the other part of the previous one has painted.
        const bool isPartKept = node.fill.isPainted && node.stroke.isPainted && isOverprinted(node);
        const bool isUnion = isShortcut(Shortcut::TextUnion) && node.blendMode == BlendMode::Normal && !isBackdropUsed(node) && !isPartKept && isOpaque(node) && hasFreeClip(node);
        if (!isUnion)
        {
            for (const PDFRasterDrawPart& part : node.parts)
            {
                Node glyphNode = node;
                glyphNode.parts = { part };
                glyphNode.bounds = part.bounds;
                addFillStroke(item, std::move(glyphNode), context, nodes);
            }
            return;
        }
    }
    else if (!isShortcut(Shortcut::TextUnion))
    {
        // The text object as it is defined: a knockout group with an element for each glyph, the clip belongs to the group
        Node group;
        group.isGroup = true;
        group.isKnockout = true;
        group.space = context.space;
        group.clips = node.clips;
        node.clips = { 0, 0 };

        Context groupContext = context;
        groupContext.isKnockout = true;
        groupContext.isBackdrop = isBackdrop(context);
        for (const PDFRasterDrawPart& part : node.parts)
        {
            Node glyphNode = node;
            glyphNode.parts = { part };
            glyphNode.bounds = part.bounds;
            addFillStroke(item, std::move(glyphNode), groupContext, group.children);
        }
        addGroupNode(std::move(group), context, nodes);
        return;
    }

    addFillStroke(item, std::move(node), context, nodes);
}

void PDFRasterDrawListBuilder::addArea(const PDFRasterItem& item, const Context& context, Nodes& nodes)
{
    if (isHidden(item, item.fill))
    {
        return;
    }

    Node node = createNode(item, context);
    node.fill.alpha = PDFRasterColorSpaceHelper::clamp(item.state.fillAlpha);
    node.bounds = m_visible;
    if (!node.bounds.intersects(m_visible))
    {
        // The source is not created for nothing
        return;
    }

    if (prepareSource(item, false, context, node.fill) && prepareMask(item, context.depth, node.mask))
    {
        addObject(std::move(node), context, nodes);
    }
}

void PDFRasterDrawListBuilder::addImage(const PDFRasterItem& item, const Context& context, Nodes& nodes)
{
    if (isHidden(item, item.fill))
    {
        return;
    }

    // The area of the image is a shape as any other, only its sides are rounded
    int clip = createNode(item, context).clips[0];
    const QTransform toDevice = item.matrix * m_settings.toDevice;
    if (const std::optional<QRectF> box = m_boxClip != 0 ? PDFRasterImageFactory::getParallelBox(toDevice) : std::nullopt)
    {
        const std::optional<QRectF> clipBox = clip != 0 ? m_list.m_clips->getRectangle(clip) : std::nullopt;
        addMovedImage(item, PDFRasterImageFactory::createArea(clipBox ? box->intersected(*clipBox) : *box), clipBox ? 0 : clip, Strips(), context, nodes);
        return;
    }
    PDFRasterShape shape = PDFRasterImageFactory::createShape(toDevice, m_page, *m_list.m_clips, clip);
    addImage(item, std::move(shape), clip, Strips(), context, nodes);
}

void PDFRasterDrawListBuilder::addImage(const PDFRasterItem& item, PDFRasterShape&& shape, int clip, const Strips& strips, const Context& context, Nodes& nodes)
{
    Node node = createNode(item, context);
    node.fill.alpha = PDFRasterColorSpaceHelper::clamp(item.state.fillAlpha);
    node.clips[0] = clip;

    // The source is not created for an invisible one
    if (shape.isEmpty() || !shape.getBounds().intersects(m_visible))
    {
        return;
    }
    if (item.type == PDFRasterItem::Type::StencilMask && item.fill.type == PDFRasterPaint::Type::Color && (!preparePaint(item, item.fill, false, context, node.fill) || !node.fill.isPainted))
    {
        return;
    }
    if (!prepareSource(item, false, context, node.fill, strips) || !prepareMask(item, context.depth, node.mask))
    {
        return;
    }
    node.isCover = shape.isRectangle();
    addPart(addShape(std::move(shape)), -1, node);
    addObject(std::move(node), context, nodes);
}

void PDFRasterDrawListBuilder::addMovedImage(const PDFRasterItem& item, PDFRasterImageArea&& area, int clip, const Strips& strips, const Context& context, Nodes& nodes)
{
    // All the pixels that the image can touch at any place are those touched by its exact area
    area.cell = m_list.m_clips->getBox();
    const PDFRasterShape touched = PDFRasterShape::createRectangle(area.box, m_page);
    const size_t shapeCount = m_list.m_shapes.size();
    addImage(item, PDFRasterShape::createRectangle(QRectF(touched.getBounds() & m_visible), m_page), clip, strips, context, nodes);
    if (m_list.m_shapes.size() > shapeCount)
    {
        area.shape = int(shapeCount);
        m_list.m_imageAreas.push_back(std::move(area));
    }
}

const std::optional<QRectF>& PDFRasterDrawListBuilder::getClipBox(int clip)
{
    const auto [it, isNew] = m_clipBoxes.emplace(clip, std::nullopt);
    if (isNew)
    {
        PDFRasterShape shape = PDFRasterImageFactory::createExactShape(QTransform(m_page.width(), 0.0, 0.0, m_page.height(), m_page.left(), m_page.top()), m_page);
        if (m_list.m_clips->intersect(&shape, clip) && (shape.isEmpty() || shape.isRectangle()))
        {
            it->second = shape.isEmpty() ? QRectF() : shape.getBox();
        }
    }
    return it->second;
}

size_t PDFRasterDrawListBuilder::addStrips(const std::vector<int>& items, size_t begin, size_t& checkedEnd, const Context& context, Nodes& nodes)
{
    const auto getImage = [&](size_t position) -> const PDFRasterItem*
    {
        const int index = position < items.size() ? items[position] : -1;
        const PDFRasterItem* item = index >= 0 && size_t(index) < m_scene.items.size() ? &m_scene.items[size_t(index)] : nullptr;
        const bool isImage = item && (item->type == PDFRasterItem::Type::Image || item->type == PDFRasterItem::Type::StencilMask);
        return isImage && !isHidden(*item, item->fill) ? item : nullptr;
    };
    if (begin < checkedEnd || !getImage(begin) || !getImage(begin + 1))
    {
        return begin;
    }

    // The images beside each other that can be one object. A clip with the shape of a rectangle cuts their areas.
    const std::optional<QRectF> cellBox = m_list.m_clips->getBox();
    PDFRasterImageStrips neighbors;
    Strips strips;
    int commonClip = 0;
    size_t end = begin;
    for (const PDFRasterItem* item = getImage(end); item && !isStopped(); item = getImage(++end))
    {
        const std::optional<QRectF> box = PDFRasterImageFactory::getParallelBox(item->matrix * m_settings.toDevice);
        if (!box)
        {
            break;
        }
        const int clip = createNode(*item, context).clips[0];
        const std::optional<QRectF> clipBox = clip == 0 ? std::nullopt : m_boxClip != 0 ? m_list.m_clips->getRectangle(clip) : getClipBox(clip);
        const int remainingClip = clipBox ? 0 : clip;
        if (!strips.empty() && (remainingClip != commonClip || !PDFRasterImageStrips::isEqual(*strips.front().item, *item, m_scene, m_settings)))
        {
            break;
        }
        const QRectF clippedArea = clipBox ? box->intersected(*clipBox) : *box;
        const QRectF area = cellBox ? clippedArea.intersected(*cellBox) : clippedArea;
        if (!neighbors.add(area))
        {
            break;
        }
        strips.push_back(PDFRasterSourceFactory::Strip{ item, area, PDFRasterColorSpaceHelper::clamp(item->state.fillAlpha) });
        commonClip = remainingClip;
    }

    // Those that fill a rectangle. The next ones are only a part of a band, they begin another object. In a cell it has to be the same at each place.
    const bool isMoved = m_boxClip != 0;
    strips.resize(neighbors.getCompleteCount(), PDFRasterSourceFactory::Strip());
    end = begin + strips.size();
    if (strips.size() < 2 || std::none_of(strips.cbegin(), strips.cend(), [isMoved](const PDFRasterSourceFactory::Strip& strip) { return isMoved ? PDFRasterImageStrips::isThinSomewhere(strip.area) : PDFRasterImageStrips::isThin(strip.area); }))
    {
        // Every pixel belongs to one of them by the rounding of the sides. They are not searched again.
        checkedEnd = end;
        return begin;
    }
    addJoined(strips, commonClip, context, nodes);
    return end;
}

void PDFRasterDrawListBuilder::addJoined(const Strips& strips, int clip, const Context& context, Nodes& nodes)
{
    // The object is the box of all the images, the areas inside of it are the shape of the source. An equal alpha stays that of the object.
    Strips joined = strips;
    const bool isAlphaEqual = std::all_of(strips.cbegin(), strips.cend(), [&strips](const PDFRasterSourceFactory::Strip& strip) { return strip.alpha == strips.front().alpha; });
    for (PDFRasterSourceFactory::Strip& strip : joined)
    {
        strip.alpha = isAlphaEqual ? 1.0 : strip.alpha;
    }
    PDFRasterItem item = *strips.front().item;
    item.state.fillAlpha = isAlphaEqual ? item.state.fillAlpha : 1.0;
    PDFRasterImageArea area = PDFRasterImageStrips::createArea(strips);
    if (m_boxClip != 0)
    {
        addMovedImage(item, std::move(area), clip, joined, context, nodes);
        return;
    }
    PDFRasterShape shape = PDFRasterShape::createRectangle(PDFRasterImageFactory::getPaintedArea(area, QPointF()), m_page);
    clip = clip != 0 && m_list.m_clips->intersect(&shape, clip) ? 0 : clip;
    addImage(item, std::move(shape), clip, joined, context, nodes);
}

bool PDFRasterDrawListBuilder::isOverprintGroup(const PDFRasterItem& item) const
{
    const auto isPainted = [](const PDFRasterPaint& paint) { return paint.type != PDFRasterPaint::Type::None; };
    return isPainted(item.fill) && isPainted(item.strokePaint) && isOverprinted(item, false) && isOverprinted(item, true) &&
           PDFRasterColorSpaceHelper::clamp(item.state.fillAlpha) == PDFRasterColorSpaceHelper::clamp(item.state.strokeAlpha);
}

void PDFRasterDrawListBuilder::addFillStroke(const PDFRasterItem& item, Node&& node, const Context& context, Nodes& nodes)
{
    if (!node.fill.isPainted || !node.stroke.isPainted)
    {
        addObject(std::move(node), context, nodes);
        return;
    }

    // 11.7.4.4: with both parameters of overprint and equal alphas, the parts are opaque and the parameters belong to a
    // non-knockout group. With Normal it is the same as the knockout group, if the alpha is not a part of the shape (AIS) and the
    // color of the stroke has no opacity of its own: the fill is visible through it then. So it is, if the overprint of the stroke keeps
    // a component, or if the objects in the cell of its pattern see the fill.
    const bool isOverprintedGroup = isOverprintGroup(item);
    const bool isStrokeDependent = node.stroke.kept != 0 || isTranslucent(node.stroke) || isBackdropUsed(node.stroke);
    const bool isGroup = !isShortcut(Shortcut::FillStroke) || (isOverprintedGroup && (node.blendMode != BlendMode::Normal || node.isAlphaShape || isStrokeDependent));
    if (!isGroup)
    {
        addObject(std::move(node), context, nodes);
        return;
    }

    // The parts of a run of glyphs knock each other out by one group; only the group with the overprint is one for each glyph
    const bool isEachGlyph = isOverprintedGroup && node.parts.size() > 1;
    Node group;
    group.isGroup = true;
    group.isKnockout = !isOverprintedGroup || isEachGlyph;
    group.space = context.space;
    group.clips = node.clips;
    node.clips = { 0, 0 };

    Context groupContext = context;
    groupContext.isKnockout = group.isKnockout;
    groupContext.isBackdrop = isBackdrop(context);
    if (isEachGlyph)
    {
        for (const PDFRasterDrawPart& part : node.parts)
        {
            Node glyphNode = node;
            glyphNode.parts = { part };
            addFillStroke(item, std::move(glyphNode), groupContext, group.children);
        }
        addGroupNode(std::move(group), context, nodes);
        return;
    }
    if (isOverprintedGroup)
    {
        group.blendMode = node.blendMode;
        group.isAlphaShape = node.isAlphaShape;
        group.mask = node.mask;
        group.fill.alpha = node.fill.alpha;
        node.blendMode = BlendMode::Normal;
        node.mask = -1;
        node.fill.alpha = 1.0;
        node.stroke.alpha = 1.0;
    }

    for (const PDFRasterDrawPart& part : node.parts)
    {
        for (const bool isStroke : { false, true })
        {
            const int shape = isStroke ? part.stroke : part.fill;
            if (shape < 0)
            {
                continue;
            }

            Node partNode = node;
            partNode.parts.clear();
            partNode.bounds = QRect();
            partNode.fill = isStroke ? Paint() : node.fill;
            partNode.stroke = isStroke ? node.stroke : Paint();
            addPart(isStroke ? -1 : shape, isStroke ? shape : -1, partNode);
            addObject(std::move(partNode), groupContext, group.children);
        }
    }
    addGroupNode(std::move(group), context, nodes);
}

void PDFRasterDrawListBuilder::addObject(Node&& node, const Context& context, Nodes& nodes)
{
    if (isEmptyBackdrop(context))
    {
        // The color of the backdrop is 0 in every component
        node.fill.kept = 0;
        node.stroke.kept = 0;
    }

    // United: the fill and the stroke of one object can have different sources
    node.bounds = node.bounds.intersected(getPaintBounds(node.fill).united(getPaintBounds(node.stroke)));
    if (node.clips[0] != 0)
    {
        node.bounds = node.bounds.intersected(m_list.m_clips->getBounds(node.clips[0]));
    }

    if (node.bounds.isEmpty())
    {
        return;
    }

    if (++m_preparation->elementCount > m_settings.maximumElementCount)
    {
        m_preparation->isTooLarge = true;
        return;
    }

    // The own elements of a list are limited by their number, the repeated ones by the work
    qint64 limitedWork = 0;
    for (const Paint* paint : { &node.fill, &node.stroke })
    {
        limitedWork += paint->source >= 0 ? m_list.m_sources[paint->source]->getLimitedWork(node.bounds) : 0;
    }
    if (limitedWork > 0 && limitedWork > m_settings.maximumWork - m_list.m_limitedWork)
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("A pattern, a shading or an image is too complex, it is not painted."));
        return;
    }
    m_list.m_limitedWork += limitedWork;
    for (const Paint* paint : { &node.fill, &node.stroke })
    {
        if (const QString error = paint->source >= 0 ? m_list.m_sources[paint->source]->getError() : QString(); !error.isEmpty())
        {
            reportError(RenderErrorType::Error, error);
        }
    }

    const Paint& paint = node.fill.isPainted ? node.fill : node.stroke;

    // A source of colors, for example an image, can hide the objects under it too
    const bool isOpaque = paint.source < 0 || (!m_list.m_sources[size_t(paint.source)]->hasShape() && !isTranslucent(paint));
    node.isCover = node.isCover && node.blendMode == BlendMode::Normal && paint.alpha == 1.0 && isOpaque && paint.kept == 0 && node.mask < 0 && node.clips[0] == 0;
    nodes.push_back(std::move(node));
}

void PDFRasterDrawListBuilder::addGroup(const PDFRasterItem& item, const Context& context, Nodes& nodes)
{
    if (item.group < 0 || size_t(item.group) >= m_scene.groups.size() || !m_visitedGroups.insert(item.group).second)
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("A transparency group is not valid."));
        return;
    }

    if (context.depth >= m_settings.maximumDepth)
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The transparency groups are nested too deeply."));
        return;
    }

    const PDFRasterGroup& group = m_scene.groups[item.group];
    Node node = createNode(item, context);
    if (!prepareMask(item, context.depth, node.mask))
    {
        return;
    }
    node.isGroup = true;
    node.isIsolated = group.isolated;
    node.isKnockout = group.knockout;
    node.fill.alpha = PDFRasterColorSpaceHelper::clamp(item.state.fillAlpha);

    // Only an isolated group has a space of its own (11.6.6)
    if (group.isolated && !m_root.isAlphaOnly && PDFRasterColorSpaceHelper::isBlendingSpace(group.colorSpace))
    {
        const int space = addSpace(context.colors->getEffectiveSpace(group.colorSpace));
        if (space >= 0 && space != context.space)
        {
            node.space = space;
            node.conversion = addConversion(space, context.space, getMode(item));
        }
    }

    Context groupContext;
    groupContext.space = node.space;
    groupContext.spaces = context.spaces;
    groupContext.colors = context.colors;
    if (node.space != context.space)
    {
        groupContext.spaces.push_back(node.space);
        groupContext.colors = createGroupColors(&context, node.space);
    }
    groupContext.isKnockout = group.knockout;
    groupContext.isBackdrop = !group.isolated && isBackdrop(context);
    groupContext.depth = context.depth + 1;
    node.children = createChildren(group, groupContext);
    addGroupNode(std::move(node), context, nodes);
}

// Shortcuts

bool PDFRasterDrawListBuilder::isNormalOnly(const Nodes& nodes) const
{
    return std::all_of(nodes.cbegin(), nodes.cend(), [this](const Node& node) { return node.blendMode == BlendMode::Normal && !isBackdropUsed(node) && !isOverprinted(node) && (node.isIsolated || isNormalOnly(node.children)); });
}

bool PDFRasterDrawListBuilder::isOpaque(const Paint& paint, const Node& node) const
{
    // By AIS, the alpha and the masks are a part of the shape, but the object alpha of a pattern is not
    if (paint.source >= 0 && m_list.m_sources[paint.source]->hasAlpha())
    {
        return false;
    }
    return !paint.isPainted || node.isAlphaShape || (paint.alpha == 1.0 && !isTranslucent(paint));
}

bool PDFRasterDrawListBuilder::isTranslucent(const Paint& paint) const
{
    return paint.source >= 0 && (m_list.m_sources[paint.source]->hasOpacity() || m_list.m_sources[paint.source]->hasAlpha());
}

bool PDFRasterDrawListBuilder::isStopped()
{
    m_preparation->isCanceled = m_preparation->isCanceled || PDFOperationControl::isOperationCanceled(m_settings.operationControl);
    return m_preparation->isCanceled || m_preparation->isTooLarge;
}

bool PDFRasterDrawListBuilder::isOpaque(const Node& node) const
{
    if (node.mask >= 0 && !node.isAlphaShape)
    {
        return false;
    }
    if (node.isGroup)
    {
        return (node.fill.alpha == 1.0 || node.isAlphaShape) && isOpaque(node.children);
    }
    return isOpaque(node.fill, node) && isOpaque(node.stroke, node);
}

bool PDFRasterDrawListBuilder::isOpaque(const Nodes& nodes) const
{
    return std::all_of(nodes.cbegin(), nodes.cend(), [this](const Node& node) { return isOpaque(node); });
}

bool PDFRasterDrawListBuilder::isClipFull(int clip, const QRect& rect)
{
    if (clip == 0)
    {
        return true;
    }
    if (!m_list.m_clips->getBounds(clip).contains(rect))
    {
        return false;
    }

    // The clip leaves a rectangle that it contains as it is, and its first and last pixels are full. They are not full, if it was cut
    // inside of a pixel.
    using Element = PDFRasterGeometry::Element;
    PDFRasterGeometry geometry;
    geometry.bounds = QRectF(rect);
    geometry.elements = { Element::Move, Element::Line, Element::Line, Element::Line, Element::Close };
    geometry.points = { geometry.bounds.topLeft(), geometry.bounds.topRight(), geometry.bounds.bottomRight(), geometry.bounds.bottomLeft() };
    PDFRasterShape shape = PDFRasterShape::createFill(geometry, QTransform(), m_page, false);
    if (!m_list.m_clips->intersect(&shape, clip) || !shape.isRectangle())
    {
        return false;
    }

    const PDFGraphicsKernelMemory::Mark mark = m_memory.getMark();
    PDFRasterPlane plane;
    plane.data = m_memory.takeFloats(CLIP_ROW);
    plane.rowLength = CLIP_ROW;
    bool isFull = true;
    for (const QPoint& pixel : { rect.topLeft(), rect.bottomRight() })
    {
        plane.area = QRect(pixel, QSize(1, 1));
        isFull = isFull && shape.getCoverage(plane, m_workspace) == PDFRasterFill::Full;
    }
    m_memory.release(mark);
    return isFull;
}

bool PDFRasterDrawListBuilder::hasFreeClip(const Node& node)
{
    const QRect bounds = node.bounds.intersected(m_visible);
    return std::all_of(node.clips.cbegin(), node.clips.cend(), [this, &bounds](int clip) { return isClipFull(clip, bounds); });
}

void PDFRasterDrawListBuilder::replaceBySingleElement(Node& node) const
{
    if (node.children.size() != 1 || node.children.front().blendMode != BlendMode::Normal || node.conversion >= 0)
    {
        return;
    }
    if (isBackdropUsed(node.children.front()))
    {
        // The cell of a pattern sees the backdrop of the group, which is another one in an isolated group
        return;
    }

    Node& child = node.children.front();
    const bool isFillStroke = child.fill.isPainted && child.stroke.isPainted;
    if (isFillStroke && node.blendMode != BlendMode::Normal)
    {
        // The blend function of a mixture of two colors is not the mixture of the results
        return;
    }

    // At most two clips and one mask
    const auto isClip = [](int clip) { return clip != 0; };
    std::vector<int> clips;
    std::copy_if(child.clips.cbegin(), child.clips.cend(), std::back_inserter(clips), isClip);
    std::copy_if(node.clips.cbegin(), node.clips.cend(), std::back_inserter(clips), isClip);
    if (clips.size() > child.clips.size() || (child.mask >= 0 && node.mask >= 0))
    {
        return;
    }

    // Both alphas have to be a part of the same thing, the shape or the opacity. An alpha 1 is a part of both.
    const auto isPaintPlain = [this](const Paint& paint) { return !paint.isPainted || (paint.alpha == 1.0 && (paint.source < 0 || !m_list.m_sources[paint.source]->hasOpacity())); };
    const bool isChildPlain = child.mask < 0 && (child.isGroup ? child.fill.alpha == 1.0 : isPaintPlain(child.fill) && isPaintPlain(child.stroke));
    const bool isNodePlain = node.mask < 0 && node.fill.alpha == 1.0;
    if (!isChildPlain && !isNodePlain && child.isAlphaShape != node.isAlphaShape)
    {
        return;
    }

    // With AIS, the alpha of a run of glyphs belongs to each glyph and that of B to both its parts, but the alpha of the group
    // to all of them together
    const bool isAlphaShape = isNodePlain ? child.isAlphaShape : node.isAlphaShape;
    if ((child.parts.size() > 1 || isFillStroke) && isAlphaShape && !isNodePlain)
    {
        return;
    }

    child.isAlphaShape = isAlphaShape;
    child.fill.alpha *= node.fill.alpha;
    child.stroke.alpha *= node.fill.alpha;
    child.blendMode = node.blendMode;
    child.mask = std::max(child.mask, node.mask);
    child.clips = { 0, 0 };
    std::copy(clips.cbegin(), clips.cend(), child.clips.begin());
    child.bounds = child.bounds.intersected(node.bounds);
    child.isIsolated = child.isIsolated || node.isIsolated;
    if (node.isIsolated)
    {
        // The backdrop of the element has been empty
        child.fill.kept = 0;
        child.stroke.kept = 0;
    }
    child.isCover = child.isCover && child.blendMode == BlendMode::Normal && isNodePlain && clips.empty();

    Node element = std::move(child);
    node = std::move(element);
}

void PDFRasterDrawListBuilder::addGroupNode(Node&& node, const Context& context, Nodes& nodes)
{
    for (const Node& child : node.children)
    {
        node.bounds = node.bounds.united(child.bounds);
    }
    for (const int clip : node.clips)
    {
        node.bounds = clip != 0 ? node.bounds.intersected(m_list.m_clips->getBounds(clip)) : node.bounds;
    }
    if (node.bounds.isEmpty())
    {
        // Also a group with no children
        return;
    }

    const bool isNormal = isNormalOnly(node.children);
    if (isShortcut(Shortcut::DissolveGroups) && node.conversion < 0 && isPlain(node))
    {
        // - A non-isolated group with the same knockout: its elements belong to the parent (11.4.6)
        // - Only Normal: the backdrop has no influence, so it can be isolated too
        // - Only Normal and opaque: a knockout group makes no difference
        const bool isSameKnockout = node.isKnockout == context.isKnockout;
        const bool isDissolved = isSameKnockout ? !node.isIsolated || isNormal : isNormal && isOpaque(node.children);

        QRect childBounds;
        for (const Node& child : node.children)
        {
            childBounds = childBounds.united(child.bounds);
        }
        if (isDissolved && std::all_of(node.clips.cbegin(), node.clips.cend(), [this, &childBounds](int clip) { return isClipFull(clip, childBounds); }))
        {
            std::move(node.children.begin(), node.children.end(), std::back_inserter(nodes));
            return;
        }
    }

    if (isShortcut(Shortcut::SingleElement))
    {
        replaceBySingleElement(node);
    }
    if (isShortcut(Shortcut::IsolateNormal) && isNormal)
    {
        // It holds for a group that has just replaced its parent too
        node.isIsolated = true;
    }
    nodes.push_back(std::move(node));
}

// The list

int PDFRasterDrawListBuilder::addColor(const std::vector<float>& color)
{
    std::vector<float>& colors = m_list.m_colors;
    const int count = int(color.size());
    const int last = int(colors.size()) - count;
    if (last >= 0 && std::equal(color.cbegin(), color.cend(), colors.cbegin() + last))
    {
        // Objects after each other have often the same color
        return last;
    }
    colors.insert(colors.end(), color.cbegin(), color.cend());
    return last + count;
}

PDFRasterDrawPaint PDFRasterDrawListBuilder::createDrawPaint(const Paint& paint)
{
    PDFRasterDrawPaint result;
    result.isPainted = paint.isPainted;
    result.alpha = float(paint.alpha);
    result.source = paint.source;
    result.color = paint.isPainted && !paint.color.empty() ? addColor(paint.color) : -1;
    result.kept = paint.kept;
    return result;
}

void PDFRasterDrawListBuilder::flatten(int groupIndex, Nodes&& nodes)
{
    const int firstElement = int(m_list.m_elements.size());
    m_list.m_groups[groupIndex].firstElement = firstElement;
    m_list.m_groups[groupIndex].elementCount = int(nodes.size());
    m_list.m_elements.resize(m_list.m_elements.size() + nodes.size());

    for (size_t i = 0; i < nodes.size(); ++i)
    {
        Node& node = nodes[i];
        PDFRasterDrawElement element;
        element.bounds = node.bounds;
        element.blendMode = node.blendMode;
        element.isAlphaShape = node.isAlphaShape;
        element.clips = node.clips;
        element.mask = node.mask;
        element.isCover = node.isCover;
        element.fill = createDrawPaint(node.fill);
        element.stroke = createDrawPaint(node.stroke);
        element.firstPart = int(m_list.m_parts.size());
        element.partCount = int(node.parts.size());
        m_list.m_parts.insert(m_list.m_parts.end(), node.parts.cbegin(), node.parts.cend());

        if (node.isGroup)
        {
            const PDFRasterDrawGroup& parent = m_list.m_groups[groupIndex];
            PDFRasterDrawGroup group;
            group.bounds = node.bounds;
            group.space = node.space;
            group.conversion = node.conversion;
            group.isKnockout = node.isKnockout;
            group.isShapeUsed = parent.isKnockout || parent.isShapeUsed || !isShortcut(Shortcut::ShapeWhenNeeded);
            group.isBackdropUsed = !node.isIsolated && (!parent.isKnockout || parent.isBackdropUsed);
            element.group = int(m_list.m_groups.size());
            m_list.m_groups.push_back(group);
            flatten(element.group, std::move(node.children));
        }
        m_list.m_elements[size_t(firstElement) + i] = element;
    }
}

PDFRasterDrawListBuilder::Mask PDFRasterDrawListBuilder::getPaintComponents(const PDFRasterDrawPaint& paint, int space, Mask components) const
{
    if (paint.source >= 0 && paint.color < 0)
    {
        return m_list.m_sources[paint.source]->getComponents() & components;
    }

    Mask painted = 0;
    for (int i = 0; i < getColorSize(space) && paint.color >= 0; ++i)
    {
        painted |= m_list.m_colors[size_t(paint.color + i)] != 0.0f ? PDFRasterComponents::getMask(i) : Mask(0);
    }
    return painted;
}

void PDFRasterDrawList::addDrawing(const PDFRasterDrawing& drawing, PDFRasterPreparation& preparation) const
{
    // Each nested list is visited once, however many objects need it
    std::vector<QRect> maskAreas(m_masks.size());
    for (const PDFRasterDrawElement& element : m_elements)
    {
        const QRect area = element.bounds.intersected(drawing.area);
        if (area.isEmpty())
        {
            continue;
        }
        for (const PDFRasterDrawPaint* paint : { &element.fill, &element.stroke })
        {
            if (paint->source >= 0)
            {
                m_sources[size_t(paint->source)]->addDrawing(PDFRasterDrawing{ area, drawing.count, drawing.isMoved });
            }
        }
        if (element.mask >= 0)
        {
            maskAreas[size_t(element.mask)] |= area;
        }
    }
    for (const std::shared_ptr<const PDFRasterSource>& source : m_sources)
    {
        source->finishDrawings(preparation);
    }
    for (size_t i = 0; i < m_masks.size(); ++i)
    {
        if (!maskAreas[i].isEmpty())
        {
            m_masks[i]->addDrawing(PDFRasterDrawing{ maskAreas[i], drawing.count, drawing.isMoved }, preparation);
        }
    }
}

void PDFRasterDrawListBuilder::finishElements()
{
    std::unordered_set<int> clips;
    std::unordered_set<int> masks;
    bool isMovable = true;
    double work = 0.0;
    for (const PDFRasterDrawElement& element : m_list.m_elements)
    {
        clips.insert(element.clips.cbegin(), element.clips.cend());
        masks.insert(element.mask);
        work += double(PDFRasterPreparation::ELEMENT_WORK) * (1.0 + element.partCount) + double(element.bounds.width()) * element.bounds.height();
        for (const PDFRasterDrawPaint* paint : { &element.fill, &element.stroke })
        {
            if (paint->source >= 0)
            {
                const PDFRasterSource& source = *m_list.m_sources[size_t(paint->source)];
                isMovable = isMovable && source.isMovable();
                work += double(source.getWork(element.bounds));
                source.addObject(element.bounds);
            }
        }
    }
    for (const std::shared_ptr<const PDFRasterSource>& source : m_list.m_sources)
    {
        source->finishObjects(*m_preparation);
    }
    if (m_root.kind == PDFRasterDrawListRoot::Kind::Page)
    {
        // The others are drawn only with the objects of the page
        m_list.addDrawing(PDFRasterDrawing{ QRect(QPoint(0, 0), m_settings.size) }, *m_preparation);
    }
    clips.erase(0);
    masks.erase(-1);
    for (const int mask : masks)
    {
        work += double(m_list.m_masks[size_t(mask)]->getWork());
    }
    m_list.m_work = qint64(std::min(work, double(PDFRasterPreparation::UNLIMITED_WORK)));
    m_list.m_clipPlaneCount = int(std::min(clips.size(), size_t(PDFRasterDrawList::MAXIMUM_CLIP_PLANES)));
    m_list.m_maskPlaneCount = int(std::min(masks.size(), size_t(PDFRasterDrawList::MAXIMUM_MASK_PLANES)));

    m_list.m_isBoxApplied = m_root.kind == PDFRasterDrawListRoot::Kind::Cell;
    m_list.m_isMovable = isMovable && m_list.m_clips->isMovable(m_boxClip) && std::all_of(clips.cbegin(), clips.cend(), [this](int clip) { return m_list.m_clips->isMovable(clip); }) &&
                         std::all_of(masks.cbegin(), masks.cend(), [this](int mask) { return m_list.m_masks[size_t(mask)]->isMovable(); }) &&
                         std::all_of(m_list.m_shapes.cbegin(), m_list.m_shapes.cend(), [](const PDFRasterShape& shape) { return shape.isMovable(); });
}

void PDFRasterDrawListBuilder::finishGroups()
{
    // The groups are after their parents. What is painted in a group is known from the innermost ones.
    std::vector<PDFRasterDrawGroup>& groups = m_list.m_groups;
    if (groups.front().isBackdropUsed)
    {
        // The backdrop of a nested list is not known, it can have every component
        groups.front().components = PDFRasterComponents::getAll(m_list.m_spaceComponentCounts[groups.front().space], int(m_list.m_inks.size()));
    }
    for (int index = int(groups.size()) - 1; index >= 0; --index)
    {
        PDFRasterDrawGroup& group = groups[index];
        const int componentCount = m_list.m_spaceComponentCounts[group.space];
        const Mask processComponents = PDFRasterComponents::getAll(componentCount, 0);
        const Mask allComponents = PDFRasterComponents::getAll(componentCount, int(m_list.m_inks.size()));
        for (int i = 0; i < group.elementCount; ++i)
        {
            const PDFRasterDrawElement& element = m_list.m_elements[size_t(group.firstElement + i)];
            if (element.group >= 0)
            {
                const PDFRasterDrawGroup& child = groups[element.group];
                group.components |= child.conversion >= 0 ? processComponents | (child.components & ~PDFRasterComponents::getAll(PDFRasterComponents::MAXIMUM_PROCESS, 0)) : child.components;
            }
            else
            {
                group.components |= getPaintComponents(element.fill, group.space, allComponents) | getPaintComponents(element.stroke, group.space, allComponents);
            }

            // These modes give a process ink also from a white object over a white backdrop, or mix the components. The spot inks are not
            // blended by them (11.7.4.2).
            const bool isInkCreated = element.blendMode == BlendMode::Difference || element.blendMode == BlendMode::Exclusion;
            const bool isMixed = componentCount >= 3 && element.blendMode >= BlendMode::Hue;
            group.components |= isInkCreated ? processComponents : isMixed ? Mask(7) : Mask(0);
        }
    }

    // The color of the backdrop comes to the group by its blend functions, it can have every component of the parent
    for (const PDFRasterDrawGroup& parent : groups)
    {
        for (int i = 0; i < parent.elementCount; ++i)
        {
            const int child = m_list.m_elements[size_t(parent.firstElement + i)].group;
            if (child >= 0 && groups[child].isBackdropUsed)
            {
                groups[child].components = parent.components;
            }
        }
    }
}

qint64 PDFRasterDrawListBuilder::getMemorySize(int groupIndex, const PDFRasterDrawGroup* parent) const
{
    // Exactly the planes taken by PDFTileRenderer: the colors, the alpha and the shape of the group, the colors and the alpha of its
    // backdrop, then the largest need of its elements, or that of its conversion after them. The backdrop are planes of the parent, unless
    // the painting of the parent has to be united with its own backdrop.
    const PDFRasterDrawGroup& group = m_list.m_groups[groupIndex];
    const int tileSize = m_settings.tileSize;
    const qint64 planeSize = qint64(tileSize) * tileSize * qint64(sizeof(float));
    const qint64 componentCount = std::popcount(group.components);
    const bool isBackdropComputed = group.isBackdropUsed && parent && !parent->isKnockout && parent->isBackdropUsed;
    const qint64 planeCount = componentCount + 1 + (group.isShapeUsed ? 1 : 0) + (isBackdropComputed ? componentCount + 1 : 0);

    qint64 innerSize = 0;
    if (group.conversion >= 0)
    {
        const PDFRasterColorConversion& conversion = *m_list.m_conversions[group.conversion];
        innerSize = conversion.getTargetCount() * planeSize + conversion.getMemorySize(tileSize);
    }

    const auto getSourcePlaneCount = [this, &group](const PDFRasterDrawPaint& paint) -> qint64
    {
        if (paint.source < 0)
        {
            return 0;
        }
        // The backdrop is computed as that of a child group
        const PDFRasterSource& source = *m_list.m_sources[paint.source];
        const int colorCount = paint.color < 0 ? std::popcount(source.getComponents() & group.components) : 0;
        const int backdropCount = source.isBackdropUsed() && !group.isKnockout && group.isBackdropUsed ? std::popcount(group.components) + 1 : 0;
        return colorCount + (source.hasShape() ? 1 : 0) + (source.hasOpacity() ? 1 : 0) + (source.hasAlpha() ? 1 : 0) + backdropCount;
    };
    const auto getSourceMemorySize = [this, tileSize](const PDFRasterDrawPaint& paint) { return paint.source >= 0 ? m_list.m_sources[paint.source]->getMemorySize(tileSize) : 0; };

    for (int i = 0; i < group.elementCount; ++i)
    {
        const PDFRasterDrawElement& element = m_list.m_elements[size_t(group.firstElement + i)];
        qint64 size = 0;
        if (element.group >= 0)
        {
            size = getMemorySize(element.group, &group);
        }
        else
        {
            // The weights, the shape and two coverages of B; the shape, the alpha and the coverage of a run of glyphs; the coverage
            const int objectPlaneCount = element.fill.isPainted && element.stroke.isPainted ? 5 : element.partCount > 1 ? 3 : 1;
            size = (objectPlaneCount + getSourcePlaneCount(element.fill) + getSourcePlaneCount(element.stroke)) * planeSize + std::max(getSourceMemorySize(element.fill), getSourceMemorySize(element.stroke));
        }
        innerSize = std::max(innerSize, size);
    }

    return planeCount * planeSize + innerSize;
}

void PDFRasterDrawListBuilder::createBins()
{
    // A group with a few elements for its tiles is searched, so the bins never need much more memory than the elements. For the
    // same reason a large element is not in the bins, there are only a few tiles it does not touch.
    constexpr int MINIMUM_ELEMENTS = 32;

    const int tileSize = m_list.m_tileSize;
    const auto getTiles = [tileSize](const QRect& rect) { return QRect(QPoint(rect.left() / tileSize, rect.top() / tileSize), QPoint(rect.right() / tileSize, rect.bottom() / tileSize)); };
    std::vector<int> counts;
    for (PDFRasterDrawGroup& group : m_list.m_groups)
    {
        const QRect tiles = getTiles(group.bounds);
        const qint64 tileCount = qint64(tiles.width()) * tiles.height();
        if (group.elementCount < MINIMUM_ELEMENTS || tileCount > 8 * qint64(group.elementCount))
        {
            continue;
        }

        // The first pass counts, the second one fills
        const size_t firstBin = m_list.m_binOffsets.size();
        counts.assign(size_t(tileCount) + 1, 0);
        for (const bool isFilling : { false, true })
        {
            for (int i = group.firstElement; i < group.firstElement + group.elementCount; ++i)
            {
                const QRect elementTiles = getTiles(m_list.m_elements[size_t(i)].bounds).intersected(tiles);
                const bool isLarge = qint64(elementTiles.width()) * elementTiles.height() > PDFRasterDrawList::MAXIMUM_BINS;
                for (int row = elementTiles.top(); row <= elementTiles.bottom() && !isLarge; ++row)
                {
                    for (int column = elementTiles.left(); column <= elementTiles.right(); ++column)
                    {
                        const size_t bin = size_t(row - tiles.top()) * size_t(tiles.width()) + size_t(column - tiles.left());
                        if (isFilling)
                        {
                            m_list.m_binItems[size_t(counts[bin]++)] = i;
                        }
                        else
                        {
                            ++counts[bin];
                        }
                    }
                }
                if (isLarge && isFilling)
                {
                    m_list.m_binItems[size_t(counts.back()++)] = i;
                }
                else if (isLarge)
                {
                    ++counts.back();
                }
            }

            if (!isFilling)
            {
                int offset = int(m_list.m_binItems.size());
                for (int& count : counts)
                {
                    m_list.m_binOffsets.push_back(offset);
                    offset += std::exchange(count, offset);
                }
                m_list.m_binOffsets.push_back(offset);
                m_list.m_binItems.resize(size_t(offset));
            }
        }
        group.firstBin = int(firstBin);
        group.binArea = tiles;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterDrawList
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterDrawList::PDFRasterDrawList(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings) :
    PDFRasterDrawList(scene, settings, PDFRasterDrawListRoot())
{

}

PDFRasterDrawList::PDFRasterDrawList(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings, const PDFRasterDrawListRoot& root)
{
    PDFRasterDrawListRoot listRoot = root;
    const bool isOutermost = !listRoot.nesting.preparation;
    if (isOutermost)
    {
        listRoot.nesting.preparation = std::make_shared<PDFRasterPreparation>(settings);
    }

    PDFRasterDrawListBuilder(scene, settings, listRoot, *this).build();
    if (isOutermost)
    {
        m_errors = std::move(listRoot.nesting.preparation->errors);
    }
}

PDFRasterDrawList::~PDFRasterDrawList() = default;

const PDFRasterImageArea* PDFRasterDrawList::getImageArea(int shape) const
{
    const auto it = std::lower_bound(m_imageAreas.cbegin(), m_imageAreas.cend(), shape, [](const PDFRasterImageArea& area, int value) { return area.shape < value; });
    return it != m_imageAreas.cend() && it->shape == shape ? &*it : nullptr;
}

QRect PDFRasterDrawList::getTileRect(int tile) const
{
    return QRect((tile % m_tileColumns) * m_tileSize, (tile / m_tileColumns) * m_tileSize, m_tileSize, m_tileSize).intersected(QRect(QPoint(0, 0), m_size));
}

std::vector<int> PDFRasterDrawList::getTiles(const QRect& part) const
{
    std::vector<int> tiles;
    const QRect rect = part.intersected(QRect(QPoint(0, 0), m_size));
    if (rect.isEmpty() || !m_isValid)
    {
        return tiles;
    }

    for (int row = rect.top() / m_tileSize; row <= rect.bottom() / m_tileSize; ++row)
    {
        for (int column = rect.left() / m_tileSize; column <= rect.right() / m_tileSize; ++column)
        {
            tiles.push_back(row * m_tileColumns + column);
        }
    }
    return tiles;
}

qint64 PDFRasterDrawList::getNestedMemorySize() const
{
    return m_memorySize + (m_clipPlaneCount + m_maskPlaneCount + (m_clips->getBoxClip() != 0 ? 1 : 0)) * qint64(m_tileSize) * m_tileSize * qint64(sizeof(float));
}

QRect PDFRasterDrawList::getListRect(const QRect& rect, const QPointF& offset)
{
    return QRect(QPoint(rect.left() - qCeil(offset.x()), rect.top() - qCeil(offset.y())), QPoint(rect.right() - qFloor(offset.x()), rect.bottom() - qFloor(offset.y())));
}

bool PDFRasterDrawList::hasElements(int groupIndex, const QRect& rect, const QPointF& offset) const
{
    const PDFRasterDrawGroup& group = m_groups[size_t(groupIndex)];
    const QRect groupRect = getListRect(rect, offset).intersected(group.bounds);
    const auto begin = m_elements.cbegin() + group.firstElement;
    return !groupRect.isEmpty() && std::any_of(begin, begin + group.elementCount, [&groupRect](const PDFRasterDrawElement& element) { return element.bounds.intersects(groupRect); });
}

void PDFRasterDrawList::addElements(int groupIndex, const QRect& rect, const QPointF& offset, std::vector<int>& elements) const
{
    const PDFRasterDrawGroup& group = m_groups[size_t(groupIndex)];
    const QRect groupRect = getListRect(rect, offset).intersected(group.bounds);
    const auto addElement = [&](int index)
    {
        if (m_elements[size_t(index)].bounds.intersects(groupRect))
        {
            elements.push_back(index);
        }
    };
    if (groupRect.isEmpty())
    {
        return;
    }
    if (group.firstBin < 0)
    {
        for (int i = group.firstElement; i < group.firstElement + group.elementCount; ++i)
        {
            addElement(i);
        }
        return;
    }

    // The bins with the pixels and the last one with the large elements. An element can be in more of them.
    const size_t first = elements.size();
    const auto addBin = [&](int bin)
    {
        const auto offsets = m_binOffsets.cbegin() + group.firstBin;
        std::for_each(m_binItems.cbegin() + offsets[bin], m_binItems.cbegin() + offsets[bin + 1], addElement);
    };
    for (int row = groupRect.top() / m_tileSize; row <= groupRect.bottom() / m_tileSize; ++row)
    {
        for (int column = groupRect.left() / m_tileSize; column <= groupRect.right() / m_tileSize; ++column)
        {
            addBin((row - group.binArea.top()) * group.binArea.width() + column - group.binArea.left());
        }
    }
    addBin(group.binArea.width() * group.binArea.height());
    std::sort(elements.begin() + qsizetype(first), elements.end());
    elements.erase(std::unique(elements.begin() + qsizetype(first), elements.end()), elements.end());
}

void PDFRasterDrawList::addTileElements(int groupIndex, int tile, std::vector<int>& elements) const
{
    const PDFRasterDrawGroup& group = m_groups[size_t(groupIndex)];
    const QRect rect = getTileRect(tile);
    if (group.firstBin < 0)
    {
        for (int i = group.firstElement; i < group.firstElement + group.elementCount; ++i)
        {
            if (m_elements[size_t(i)].bounds.intersects(rect))
            {
                elements.push_back(i);
            }
        }
        return;
    }

    const int column = tile % m_tileColumns;
    const int row = tile / m_tileColumns;
    if (!group.binArea.contains(column, row))
    {
        return;
    }

    // Two sorted lists: the elements of the tile and the large ones, whose bin is the last one
    const int binCount = group.binArea.width() * group.binArea.height();
    const auto offsets = m_binOffsets.cbegin() + group.firstBin;
    const int bin = (row - group.binArea.top()) * group.binArea.width() + column - group.binArea.left();
    auto it = m_binItems.cbegin() + offsets[bin];
    const auto itEnd = m_binItems.cbegin() + offsets[bin + 1];
    for (auto itLarge = m_binItems.cbegin() + offsets[binCount]; itLarge != m_binItems.cbegin() + offsets[binCount + 1]; ++itLarge)
    {
        if (!m_elements[size_t(*itLarge)].bounds.intersects(rect))
        {
            continue;
        }
        for (; it != itEnd && *it < *itLarge; ++it)
        {
            elements.push_back(*it);
        }
        elements.push_back(*itLarge);
    }
    elements.insert(elements.end(), it, itEnd);
}

}   // namespace pdf
