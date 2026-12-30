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
#include "pdfoperationcontrol.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_set>
#include <utility>

namespace pdf
{

PDFRasterSource::~PDFRasterSource() = default;
PDFRasterMask::~PDFRasterMask() = default;
PDFRasterSourceFactory::~PDFRasterSourceFactory() = default;

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterColorConversion
// ---------------------------------------------------------------------------------------------------------------------

/// Help for the spaces of the groups
class PDFRasterColorSpaceHelper
{
public:
    PDFRasterColorSpaceHelper() = delete;

    static bool isDevice(const PDFAbstractColorSpace* space)
    {
        switch (space->getColorSpace())
        {
            case PDFAbstractColorSpace::ColorSpace::DeviceGray:
            case PDFAbstractColorSpace::ColorSpace::DeviceRGB:
            case PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
                return true;

            default:
                return false;
        }
    }

    /// The device space with the same number of components as a blending space, which has 1, 3 or 4
    static PDFColorSpacePointer createDevice(size_t componentCount)
    {
        if (componentCount == 1)
        {
            return PDFColorSpacePointer(new PDFDeviceGrayColorSpace());
        }
        return componentCount == 3 ? PDFColorSpacePointer(new PDFDeviceRGBColorSpace()) : PDFColorSpacePointer(new PDFDeviceCMYKColorSpace());
    }

    /// Can a group be composited in the space (11.3.4)?
    static bool isBlendingSpace(const PDFColorSpacePointer& space) { return space && space->isBlendColorSpace(); }

    /// Limits the value to 0 ... 1, not a number gives 0
    template<typename Value>
    static Value clamp(Value value) { return value > Value(0) ? std::min(value, Value(1)) : Value(0); }
};

PDFRasterColorConversion::PDFRasterColorConversion(PDFColorSpacePointer source, PDFColorSpacePointer target, PDFCMSPointer cms, RenderingIntent intent) :
    m_source(std::move(source)),
    m_target(std::move(target)),
    m_cms(std::move(cms)),
    m_intent(intent),
    m_sourceCount(int(m_source->getColorComponentCount())),
    m_targetCount(int(m_target->getColorComponentCount())),
    m_isIdentity(m_source->equals(m_target.data()))
{
    if (!m_isIdentity)
    {
        // A color management without profiles does not know a CIE-based space
        std::array<PDFColorComponent, PDFRasterComponents::MAXIMUM_PROCESS> input = { 0.5f, 0.5f, 0.5f, 0.5f };
        std::array<PDFColorComponent, PDFRasterComponents::MAXIMUM_PROCESS> output = { };
        if (!convertColors(m_source.data(), m_target.data(), m_cms.data(), m_intent, PDFColorBuffer(input.data(), size_t(m_sourceCount)), PDFColorBuffer(output.data(), size_t(m_targetCount))))
        {
            m_source = PDFRasterColorSpaceHelper::createDevice(size_t(m_sourceCount));
            m_target = PDFRasterColorSpaceHelper::createDevice(size_t(m_targetCount));
            m_isIdentity = m_source->equals(m_target.data());
        }
    }
}

bool PDFRasterColorConversion::convertColors(const PDFAbstractColorSpace* source, const PDFAbstractColorSpace* target, const PDFCMS* cms, RenderingIntent intent, PDFColorBuffer input, PDFColorBuffer output)
{
    if (source->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceGray && target->getColorComponentCount() == 4)
    {
        // Only the black ink, a profile would make four inks of it
        for (size_t i = 0; i < input.size(); ++i)
        {
            const PDFDeviceColorConversion::CMYK cmyk = PDFDeviceColorConversion::getCMYKFromGray(input[i]);
            std::copy(cmyk.cbegin(), cmyk.cend(), output.begin() + 4 * i);
        }
        return true;
    }

    return PDFAbstractColorSpace::transform(source, target, cms, intent, input, output, nullptr);
}

qint64 PDFRasterColorConversion::getMemorySize(int count) const
{
    // The colors as pixels, their results as pixels and as planes, the indices, all of them with the pixels that have no color; a row and
    // the table
    const qint64 pixelCount = qint64(count) * count + 16;
    const qint64 planeCount = m_sourceCount + 2 * m_targetCount + 1;
    return (planeCount * pixelCount + count + TABLE_SIZE) * qint64(sizeof(float));
}

void PDFRasterColorConversion::convert(const float* const* colors, const float* alpha, float* const* target, int rowLength, int count, int rowCount, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();

    // Each color is converted once, the index says which one is the color of a pixel. The index 0 are the pixels without a color.
    const size_t capacity = size_t(count) * size_t(rowCount) + 16;
    const size_t sourceCount = size_t(m_sourceCount);
    const size_t targetCount = size_t(m_targetCount);
    float* input = memory.takeFloats(capacity * sourceCount);
    int* indices = memory.takeIntegers(capacity);
    int* changes = memory.takeIntegers(size_t(count));
    int* table = memory.takeIntegers(TABLE_SIZE);
    std::fill_n(table, size_t(TABLE_SIZE), 0);

    size_t colorCount = 1;
    std::array<float, PDFRasterComponents::MAXIMUM_PROCESS> color = { };
    for (int row = 0; row < rowCount; ++row)
    {
        const qsizetype offset = qsizetype(row) * rowLength;
        findChanges(changes, colors, alpha, offset, count);

        const float* alphaRow = alpha + offset;
        int* indexRow = indices + qsizetype(row) * count;
        int index = 0;
        for (int x = 0; x < count; ++x)
        {
            if (changes[x] != 0)
            {
                index = 0;
                if (alphaRow[x] > 0.0f)
                {
                    // The same as the kernel unpremultiply; the components of a gray and an RGB space are not tints
                    const float divisor = std::max(alphaRow[x], 0.000001f);
                    quint32 hash = 0;
                    for (size_t i = 0; i < sourceCount; ++i)
                    {
                        const float tint = colors[i] ? PDFRasterColorSpaceHelper::clamp(colors[i][offset + x] / divisor) : 0.0f;
                        color[i] = m_sourceCount == PDFRasterComponents::MAXIMUM_PROCESS ? tint : 1.0f - tint;
                        hash = (hash ^ std::bit_cast<quint32>(color[i])) * 0x9E3779B1u;
                    }

                    // The table remembers the last color of each hash, so most of the repeated colors are found
                    int& entry = table[hash >> (32 - TABLE_BITS)];
                    if (entry == 0 || std::memcmp(input + size_t(entry) * sourceCount, color.data(), sourceCount * sizeof(float)) != 0)
                    {
                        std::copy_n(color.cbegin(), sourceCount, input + colorCount * sourceCount);
                        entry = int(colorCount++);
                    }
                    index = entry;
                }
            }
            indexRow[x] = index;
        }
    }

    // The color management gets only so many colors at once, that it does not start other threads
    const int paddedCount = PDFGraphicsKernelMemory::getRowLength(int(colorCount), sizeof(float));
    float* output = memory.takeFloats(size_t(paddedCount) * targetCount);
    std::fill_n(output, size_t(paddedCount) * targetCount, 0.0f);
    for (size_t first = 1; first < colorCount; first += BLOCK_SIZE)
    {
        const size_t size = std::min(colorCount - first, size_t(BLOCK_SIZE));
        convertColors(m_source.data(), m_target.data(), m_cms.data(), m_intent, PDFColorBuffer(input + first * sourceCount, size * sourceCount), PDFColorBuffer(output + first * targetCount, size * targetCount));
    }

    std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> planes = { };
    for (size_t i = 0; i < targetCount; ++i)
    {
        planes[i] = memory.takeFloats(size_t(paddedCount));
    }
    kernel.deinterleave(planes.data(), m_targetCount, output, 1.0f, paddedCount);
    for (size_t i = 0; i < targetCount; ++i)
    {
        float* tints = output;
        kernel.clamp(tints, planes[i], 0.0f, 1.0f, paddedCount);
        if (m_targetCount != PDFRasterComponents::MAXIMUM_PROCESS)
        {
            kernel.complement(planes[i], tints, paddedCount);
            tints = planes[i];
        }
        tints[0] = 0.0f;
        for (int row = 0; row < rowCount; ++row)
        {
            kernel.gather(target[i] + qsizetype(row) * rowLength, tints, indices + qsizetype(row) * count, count);
        }
    }

    memory.release(mark);
}

void PDFRasterColorConversion::findChanges(int* changes, const float* const* colors, const float* alpha, qsizetype offset, int count) const
{
    std::fill_n(changes, count, 0);
    for (int i = -1; i < m_sourceCount; ++i)
    {
        const float* plane = i < 0 ? alpha : colors[i];
        if (!plane)
        {
            continue;
        }

        const float* row = plane + offset;
        for (int x = 1; x < count; ++x)
        {
            changes[x] |= std::bit_cast<int>(row[x]) ^ std::bit_cast<int>(row[x - 1]);
        }
    }
    changes[0] = 1;
}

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
        std::vector<float> color;   ///< Tints of the components of the group
        int source = -1;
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

    /// The group in which an item is
    struct Context
    {
        int space = 0;
        std::vector<int> spaces;    ///< Spaces of all groups from the page to this one
        bool isKnockout = false;
        bool isBackdrop = false;    ///< Can the initial backdrop have a color?
        int depth = 0;
    };

    bool isShortcut(Shortcut shortcut) const { return m_settings.shortcuts.testFlag(shortcut); }

    // Root

    /// Adds the spaces around the root and its own one
    void setRootSpaces(Context* context);
    void setVisibleArea();
    std::shared_ptr<const PDFRasterClips> createClips() const;

    void reportError(RenderErrorType type, const QString& message);
    void reportMissing(PDFRasterDrawList::Feature feature);

    // Colors

    /// \returns the index of the space, or -1, if there are too many of them
    int addSpace(const PDFColorSpacePointer& space);
    int addConversion(int source, int target, RenderingIntent intent);

    /// A device space in a group with a CIE-based space of the same kind is this space (11.7.2)
    PDFColorSpacePointer getEffectiveSpace(const PDFColorSpacePointer& space, const std::vector<int>& spaces) const;

    /// Converts a color to the components of the space of the group, as PDF writes them
    void convertColor(const PDFColorSpacePointer& space, std::vector<PDFColorComponent> color, const Context& context, RenderingIntent intent, std::vector<PDFColorComponent>& result) const;

    /// Result of an attempt to find the colorants of a Separation or DeviceN color among the process colorants of the group
    enum class Colorants
    {
        None,       ///< Nothing is painted
        Process,    ///< All colorants are process ones, the result is ready
        Alternate   ///< The color has to go through the alternate space
    };

    static Colorants getProcessColorants(const PDFAbstractColorSpace* space, const std::vector<PDFColorComponent>& color, bool isCmyk, std::vector<PDFColorComponent>& result, bool& isPartial);

    /// \returns false, if the item cannot be painted
    bool preparePaint(const PDFRasterItem& item, const PDFRasterPaint& paint, bool isStroke, const Context& context, Paint& result);
    bool prepareSource(const PDFRasterItem& item, bool isStroke, const Context& context, PDFRasterDrawList::Feature feature, Paint& result);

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
    void addGroup(const PDFRasterItem& item, const Context& context, Nodes& nodes);
    Nodes createChildren(const PDFRasterGroup& group, const Context& context);

    Node createNode(const PDFRasterItem& item, const Context& context) const;
    int addShape(PDFRasterShape&& shape);
    void addPart(int fill, int stroke, Node& node);

    /// Adds an object that is filled and stroked; as the group of 11.7.4.4, if it has to be
    void addFillStroke(const PDFRasterItem& item, Node&& node, const Context& context, Nodes& nodes);

    /// Adds an object, if it can change something
    void addObject(Node&& node, Nodes& nodes);

    // Shortcuts

    void addGroupNode(Node&& node, const Context& context, Nodes& nodes);

    /// Replaces the group by its only element, if the element can have the properties of both
    void replaceBySingleElement(Node& node) const;

    /// Is only Normal used by the elements, also by those of nested non-isolated groups and in the cells of patterns?
    bool isNormalOnly(const Nodes& nodes) const;

    /// Is the object painted by a color that depends on the backdrop?
    bool isBackdropUsed(const Paint& paint) const { return paint.source >= 0 && m_list.m_sources[paint.source]->isBackdropUsed(); }
    bool isBackdropUsed(const Node& node) const { return isBackdropUsed(node.fill) || isBackdropUsed(node.stroke); }

    /// Is everything in the clip, so it has no effect? False says nothing.
    bool isContained(const Nodes& nodes, int clip) const;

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
    PDFRasterDrawPaint createDrawPaint(const Paint& paint);
    void flatten(int groupIndex, Nodes&& nodes);
    void finishGroups();
    Mask getPaintComponents(const PDFRasterDrawPaint& paint, int componentCount) const;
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
    const PDFRasterDrawListRoot& m_root;
    const std::shared_ptr<PDFRasterPreparation> m_preparation;
    PDFRasterDrawList& m_list;
    QRect m_page;                           ///< The whole picture
    QRect m_visible;                        ///< Its part inside of the visible box of the page
    int m_boxClip = 0;                      ///< Clip of everything (the bounding box of a cell), 0 = none

    // A page can have thousands of masks, so a list must not cost anything for all the groups and masks of the scene
    std::unordered_set<int> m_visitedGroups;
    std::map<int, int> m_masks;             ///< Index in the list for the soft masks of the scene, -1 = not implemented, REFUSED_MASK
    std::map<std::array<int, 3>, int> m_conversions;    ///< Source, target, intent
    PDFGraphicsKernelMemory m_memory;
    PDFRasterShape::Workspace m_workspace;
    PDFRasterOutlineCache m_outlineCache;
};

PDFRasterDrawListBuilder::PDFRasterDrawListBuilder(const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings, const PDFRasterDrawListRoot& root, PDFRasterDrawList& list) :
    m_scene(scene),
    m_settings(settings),
    m_root(root),
    m_preparation(root.nesting.preparation ? root.nesting.preparation : std::make_shared<PDFRasterPreparation>()),
    m_list(list),
    m_page(QPoint(0, 0), settings.size),
    m_visible(m_page)
{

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

void PDFRasterDrawListBuilder::reportMissing(PDFRasterDrawList::Feature feature)
{
    m_preparation->missingFeatures.setFlag(feature);

    QString message;
    switch (feature)
    {
        case PDFRasterDrawList::FeatureImage:
            message = PDFTranslationContext::tr("Images are not implemented in the renderer of transparency.");
            break;
        case PDFRasterDrawList::FeatureShading:
            message = PDFTranslationContext::tr("Shadings are not implemented in the renderer of transparency.");
            break;
        case PDFRasterDrawList::FeatureTiling:
            message = PDFTranslationContext::tr("Tiling patterns are not implemented in the renderer of transparency.");
            break;
        case PDFRasterDrawList::FeatureSoftMask:
            message = PDFTranslationContext::tr("Soft masks are not implemented in the renderer of transparency.");
            break;
        default:
            message = PDFTranslationContext::tr("Overprint is not implemented in the renderer of transparency.");
            break;
    }
    reportError(RenderErrorType::NotImplemented, message);
}

void PDFRasterDrawListBuilder::setRootSpaces(Context* context)
{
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

    if (m_root.kind == PDFRasterDrawListRoot::Kind::Cell && !m_root.groupSpaces.empty())
    {
        for (const PDFColorSpacePointer& space : m_root.groupSpaces)
        {
            context->space = std::max(addSpace(getSpace(space, PDFColorSpacePointer())), 0);
            context->spaces.push_back(context->space);
        }
        return;
    }

    addSpace(getSpace(m_scene.groups[size_t(m_root.group)].colorSpace, m_root.kind == PDFRasterDrawListRoot::Kind::Page ? m_settings.pageColorSpace : PDFColorSpacePointer()));
    context->spaces.push_back(0);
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
    if (m_preparation->elementCount > m_settings.maximumElementCount)
    {
        m_preparation->isTooLarge = true;
        return;
    }

    const PDFRasterGroup& rootGroup = m_scene.groups[size_t(m_root.group)];
    Context context;
    setRootSpaces(&context);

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
    group.isShapeUsed = m_root.kind == PDFRasterDrawListRoot::Kind::Cell && !m_list.m_isOpaque;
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

int PDFRasterDrawListBuilder::addConversion(int source, int target, RenderingIntent intent)
{
    const std::array<int, 3> key = { source, target, int(intent) };
    const auto it = m_conversions.find(key);
    if (it != m_conversions.cend())
    {
        return it->second;
    }

    const int index = int(m_list.m_conversions.size());
    m_list.m_conversions.push_back(std::make_shared<PDFRasterColorConversion>(m_list.m_spaces[source], m_list.m_spaces[target], m_settings.cms, intent));
    m_conversions.emplace(key, index);
    return index;
}

PDFColorSpacePointer PDFRasterDrawListBuilder::getEffectiveSpace(const PDFColorSpacePointer& space, const std::vector<int>& spaces) const
{
    if (PDFRasterColorSpaceHelper::isDevice(space.data()))
    {
        for (auto it = spaces.crbegin(); it != spaces.crend(); ++it)
        {
            const PDFColorSpacePointer& groupSpace = m_list.m_spaces[*it];
            if (!PDFRasterColorSpaceHelper::isDevice(groupSpace.data()) && groupSpace->getColorComponentCount() == space->getColorComponentCount())
            {
                return groupSpace;
            }
        }
    }
    return space;
}

void PDFRasterDrawListBuilder::convertColor(const PDFColorSpacePointer& space, std::vector<PDFColorComponent> color, const Context& context, RenderingIntent intent, std::vector<PDFColorComponent>& result) const
{
    // The alternate space of a color, or the base of an Indexed one, is a space in the group too, so a device space can mean
    // the space of the group
    PDFColorBuffer buffer(color.data(), color.size());
    switch (space->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::Indexed:
        {
            const PDFIndexedColorSpace* indexedSpace = static_cast<const PDFIndexedColorSpace*>(space.data());
            convertColor(indexedSpace->getBaseColorSpace(), indexedSpace->transformColorsToBaseColorSpace(buffer), context, intent, result);
            return;
        }

        case PDFAbstractColorSpace::ColorSpace::Separation:
        {
            const PDFSeparationColorSpace* separationSpace = static_cast<const PDFSeparationColorSpace*>(space.data());
            if (!separationSpace->isAll())
            {
                convertColor(separationSpace->getAlternateColorSpace(), separationSpace->transformColorsToBaseColorSpace(buffer), context, intent, result);
                return;
            }
            break;
        }

        case PDFAbstractColorSpace::ColorSpace::DeviceN:
        {
            const PDFDeviceNColorSpace* deviceNSpace = static_cast<const PDFDeviceNColorSpace*>(space.data());
            convertColor(deviceNSpace->getAlternateColorSpace(), deviceNSpace->transformColorsToBaseColorSpace(buffer), context, intent, result);
            return;
        }

        default:
            break;
    }

    const PDFAbstractColorSpace* target = m_list.m_spaces[context.space].data();
    const PDFColorSpacePointer source = getEffectiveSpace(space, context.spaces);
    result.assign(target->getColorComponentCount(), 0.0f);
    PDFColorBuffer output(result.data(), result.size());
    if (PDFRasterColorConversion::convertColors(source.data(), target, m_settings.cms.data(), intent, buffer, output))
    {
        return;
    }

    // The color management does not know the space: through the RGB color of the normal view (black, if there is none)
    PDFColor pdfColor;
    for (const PDFColorComponent component : color)
    {
        pdfColor.push_back(component);
    }
    PDFRenderErrorReporterDummy reporter;
    const QColor rgbColor = source->getColor(pdfColor, m_settings.cms.data(), intent, &reporter);
    const PDFColorSpacePointer deviceSource = PDFRasterColorSpaceHelper::createDevice(3);
    const PDFColorSpacePointer deviceTarget = PDFRasterColorSpaceHelper::createDevice(result.size());
    std::array<PDFColorComponent, 3> rgb = { PDFColorComponent(rgbColor.redF()), PDFColorComponent(rgbColor.greenF()), PDFColorComponent(rgbColor.blueF()) };
    PDFRasterColorConversion::convertColors(deviceSource.data(), deviceTarget.data(), m_settings.cms.data(), intent, PDFColorBuffer(rgb.data(), rgb.size()), output);
}

PDFRasterDrawListBuilder::Colorants PDFRasterDrawListBuilder::getProcessColorants(const PDFAbstractColorSpace* space, const std::vector<PDFColorComponent>& color, bool isCmyk, std::vector<PDFColorComponent>& result, bool& isPartial)
{
    std::vector<QByteArray> names;
    if (space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Separation)
    {
        const PDFSeparationColorSpace* separationSpace = static_cast<const PDFSeparationColorSpace*>(space);
        if (separationSpace->isAll())
        {
            return Colorants::Alternate;
        }
        names.push_back(separationSpace->isNone() ? QByteArray("None") : separationSpace->getColorName());
    }
    else if (space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceN)
    {
        for (const PDFDeviceNColorSpace::ColorantInfo& colorant : static_cast<const PDFDeviceNColorSpace*>(space)->getColorants())
        {
            names.push_back(colorant.name);
        }
    }
    else
    {
        return Colorants::Alternate;
    }

    // The process colorants of a space of the CMYK kind (11.7.2). One missing colorant sends the whole color to the
    // alternate space (8.6.6.5).
    static constexpr std::array<const char*, 4> PROCESS_NAMES = { "Cyan", "Magenta", "Yellow", "Black" };
    std::array<bool, 4> isPainted = { };
    bool isNone = true;
    result.assign(PROCESS_NAMES.size(), 0.0f);
    for (size_t i = 0; i < names.size(); ++i)
    {
        if (names[i] == "None")
        {
            continue;
        }
        isNone = false;

        const auto it = std::find(PROCESS_NAMES.cbegin(), PROCESS_NAMES.cend(), names[i]);
        if (!isCmyk || it == PROCESS_NAMES.cend())
        {
            return Colorants::Alternate;
        }
        const size_t index = size_t(std::distance(PROCESS_NAMES.cbegin(), it));
        result[index] = color[i];
        isPainted[index] = true;
    }

    isPartial = std::find(isPainted.cbegin(), isPainted.cend(), false) != isPainted.cend();
    return isNone ? Colorants::None : Colorants::Process;
}

bool PDFRasterDrawListBuilder::preparePaint(const PDFRasterItem& item, const PDFRasterPaint& paint, bool isStroke, const Context& context, Paint& result)
{
    result.alpha = PDFRasterColorSpaceHelper::clamp(isStroke ? item.state.strokeAlpha : item.state.fillAlpha);

    switch (paint.type)
    {
        case PDFRasterPaint::Type::None:
            return true;
        case PDFRasterPaint::Type::Shading:
            return prepareSource(item, isStroke, context, PDFRasterDrawList::FeatureShading, result);
        case PDFRasterPaint::Type::Tiling:
            return prepareSource(item, isStroke, context, PDFRasterDrawList::FeatureTiling, result);
        case PDFRasterPaint::Type::Color:
            break;
    }

    std::vector<PDFColorComponent> color;
    color.reserve(paint.color.size());
    for (size_t i = 0; i < paint.color.size(); ++i)
    {
        color.push_back(std::isfinite(paint.color[i]) ? paint.color[i] : 0.0f);
    }

    const bool isCmyk = m_list.m_spaceComponentCounts[context.space] == PDFRasterComponents::MAXIMUM_PROCESS;
    bool isPartial = false;
    std::vector<PDFColorComponent> converted;
    if (!paint.colorSpace || paint.colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Pattern || paint.colorSpace->getColorComponentCount() != color.size())
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The color of an object is not valid."));
        return false;
    }

    switch (getProcessColorants(paint.colorSpace.data(), color, isCmyk, converted, isPartial))
    {
        case Colorants::None:
            return true;

        case Colorants::Process:
            break;

        case Colorants::Alternate:
        {
            convertColor(paint.colorSpace, color, context, item.state.renderingIntent, converted);

            // Table 146, the first row: with OPM 1, the component 0 of a color given directly in DeviceCMYK is not painted
            isPartial = isCmyk && item.state.overprint.overprintMode == 1 && paint.colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceCMYK &&
                        std::find(color.cbegin(), color.cend(), 0.0f) != color.cend();
            break;
        }
    }

    if (isPartial && (isStroke ? item.state.overprint.overprintStroking : item.state.overprint.overprintFilling))
    {
        reportMissing(PDFRasterDrawList::FeatureOverprint);
        return false;
    }

    result.isPainted = true;
    if (m_root.isAlphaOnly)
    {
        // The object is painted, but by no component
        result.color.assign(converted.size(), 0.0f);
        return true;
    }
    result.color.reserve(converted.size());
    for (const PDFColorComponent component : converted)
    {
        const float value = PDFRasterColorSpaceHelper::clamp(component);
        result.color.push_back(isCmyk ? value : 1.0f - value);
    }
    return true;
}

bool PDFRasterDrawListBuilder::prepareSource(const PDFRasterItem& item, bool isStroke, const Context& context, PDFRasterDrawList::Feature feature, Paint& result)
{
    std::shared_ptr<const PDFRasterSource> paintSource;
    if (item.type == PDFRasterItem::Type::StencilMask && (item.fill.type == PDFRasterPaint::Type::Tiling || item.fill.type == PDFRasterPaint::Type::Shading))
    {
        // The pattern is prepared as for any other object, the stencil gives only the shape
        PDFRasterItem paintItem;
        paintItem.state = item.state;
        paintItem.matrix = item.matrix;
        paintItem.fill = item.fill;
        Paint paint;
        if (!prepareSource(paintItem, false, context, item.fill.type == PDFRasterPaint::Type::Tiling ? PDFRasterDrawList::FeatureTiling : PDFRasterDrawList::FeatureShading, paint))
        {
            return false;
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
        for (const int space : context.spaces)
        {
            request.groupSpaces.push_back(m_list.m_spaces[space]);
        }
        request.isBackdrop = !m_root.isAlphaOnly && (!context.isKnockout || context.isBackdrop);
        request.paintSource = std::move(paintSource);
        request.nesting = PDFRasterNesting{ context.depth + 1, m_preparation };
        request.settings = &m_settings;
        request.clips = m_list.m_clips;
        source = m_settings.sourceFactory->createSource(request);
    }
    if (!source)
    {
        reportMissing(feature);
        return false;
    }

    result.isPainted = true;
    result.source = int(m_list.m_sources.size());
    m_list.m_sources.push_back(std::move(source));
    return true;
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
            request.settings = &m_settings;
            request.clips = m_list.m_clips;
            request.nesting = PDFRasterNesting{ depth + 1, m_preparation };
            softMask = m_settings.sourceFactory->createMask(request);
        }
        if (softMask && softMask->getWork() > m_settings.maximumWork - m_list.m_work)
        {
            reportError(RenderErrorType::Error, PDFTranslationContext::tr("A soft mask is too complex, the objects with it are not painted."));
            it->second = REFUSED_MASK;
        }
        else if (softMask)
        {
            it->second = int(m_list.m_masks.size());
            m_list.m_work += softMask->getWork();
            m_list.m_masks.push_back(std::move(softMask));
        }
    }

    if (it->second < 0)
    {
        if (it->second != REFUSED_MASK)
        {
            reportMissing(PDFRasterDrawList::FeatureSoftMask);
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
    for (const int index : group.items)
    {
        if (isStopped())
        {
            break;
        }
        if (index >= 0 && size_t(index) < m_scene.items.size())
        {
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
    const bool isEmptyBackdrop = context.isKnockout && !context.isBackdrop && isShortcut(Shortcut::KnockoutNormal);
    if (node.blendMode >= BlendMode::Compatible || isEmptyBackdrop || m_root.isAlphaOnly)
    {
        node.blendMode = BlendMode::Normal;
    }
    node.isAlphaShape = item.state.alphaIsShape;
    node.clips[0] = item.state.clip > 0 && size_t(item.state.clip) < m_scene.clips.size() ? item.state.clip : 0;
    if (node.clips[0] == 0 && context.depth == m_root.nesting.depth)
    {
        // The box clips a group as a whole, not its elements again
        node.clips[0] = m_boxClip;
    }
    node.space = context.space;
    return node;
}

int PDFRasterDrawListBuilder::addShape(PDFRasterShape&& shape)
{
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
        const bool isUnion = isShortcut(Shortcut::TextUnion) && node.blendMode == BlendMode::Normal && !isBackdropUsed(node) && isOpaque(node) && hasFreeClip(node);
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
    Node node = createNode(item, context);
    node.fill.alpha = PDFRasterColorSpaceHelper::clamp(item.state.fillAlpha);
    node.bounds = m_visible;
    if (item.type != PDFRasterItem::Type::Shading)
    {
        // The image with one pixel around, where its smoothed edges can be. A wrong matrix gives a box that is not valid.
        const QRectF box = (item.matrix * m_settings.toDevice).mapRect(QRectF(0, 0, 1, 1)).intersected(QRectF(m_visible).adjusted(-1, -1, 1, 1));
        node.bounds = box.isValid() ? box.toAlignedRect().adjusted(-1, -1, 1, 1) : QRect();
    }
    if (!node.bounds.intersects(m_visible))
    {
        // The source is not created for nothing
        return;
    }

    const PDFRasterDrawList::Feature feature = item.type == PDFRasterItem::Type::Shading ? PDFRasterDrawList::FeatureShading : PDFRasterDrawList::FeatureImage;
    if (!prepareSource(item, false, context, feature, node.fill) || !prepareMask(item, context.depth, node.mask))
    {
        return;
    }
    addObject(std::move(node), nodes);
}

void PDFRasterDrawListBuilder::addFillStroke(const PDFRasterItem& item, Node&& node, const Context& context, Nodes& nodes)
{
    if (!node.fill.isPainted || !node.stroke.isPainted)
    {
        addObject(std::move(node), nodes);
        return;
    }

    // 11.7.4.4: with both parameters of overprint and equal alphas, the parts are opaque and the parameters belong to a
    // non-knockout group. With Normal it is the same as the knockout group, if the alpha is not a part of the shape (AIS) and the
    // color of the stroke has no opacity of its own: the fill is visible through it then.
    const bool isOverprintGroup = item.state.overprint.overprintFilling && item.state.overprint.overprintStroking && node.fill.alpha == node.stroke.alpha;
    const bool isGroup = !isShortcut(Shortcut::FillStroke) || (isOverprintGroup && (node.blendMode != BlendMode::Normal || node.isAlphaShape || isTranslucent(node.stroke)));
    if (!isGroup)
    {
        addObject(std::move(node), nodes);
        return;
    }

    // The parts of a run of glyphs knock each other out by one group; only the group with the overprint is one for each glyph
    const bool isEachGlyph = isOverprintGroup && node.parts.size() > 1;
    Node group;
    group.isGroup = true;
    group.isKnockout = !isOverprintGroup || isEachGlyph;
    group.space = context.space;
    group.clips = node.clips;
    node.clips = { 0, 0 };

    Context groupContext = context;
    groupContext.isKnockout = group.isKnockout;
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
    if (isOverprintGroup)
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
            addObject(std::move(partNode), group.children);
        }
    }
    addGroupNode(std::move(group), context, nodes);
}

void PDFRasterDrawListBuilder::addObject(Node&& node, Nodes& nodes)
{
    node.bounds = node.bounds.intersected(m_visible);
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
    qint64 repeatedWork = 0;
    for (const Paint* paint : { &node.fill, &node.stroke })
    {
        repeatedWork += paint->source >= 0 ? m_list.m_sources[paint->source]->getWork(node.bounds) : 0;
    }
    if (repeatedWork > 0 && repeatedWork > m_settings.maximumWork - m_list.m_work)
    {
        reportError(RenderErrorType::Error, PDFTranslationContext::tr("The cells of a tiling pattern are repeated too many times, the pattern is not painted."));
        return;
    }
    m_list.m_work += repeatedWork + 1 + qint64(node.parts.size());

    const Paint& paint = node.fill.isPainted ? node.fill : node.stroke;
    node.isCover = node.isCover && node.blendMode == BlendMode::Normal && paint.alpha == 1.0 && paint.source < 0 && node.mask < 0 && node.clips[0] == 0;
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
        const int space = addSpace(getEffectiveSpace(group.colorSpace, context.spaces));
        if (space >= 0 && space != context.space)
        {
            node.space = space;
            node.conversion = addConversion(space, context.space, item.state.renderingIntent);
        }
    }

    Context groupContext;
    groupContext.space = node.space;
    groupContext.spaces = context.spaces;
    groupContext.spaces.push_back(node.space);
    groupContext.isKnockout = group.knockout;
    groupContext.isBackdrop = !group.isolated && (!context.isKnockout || context.isBackdrop);
    groupContext.depth = context.depth + 1;
    node.children = createChildren(group, groupContext);
    addGroupNode(std::move(node), context, nodes);
}

// Shortcuts

bool PDFRasterDrawListBuilder::isNormalOnly(const Nodes& nodes) const
{
    return std::all_of(nodes.cbegin(), nodes.cend(), [this](const Node& node) { return node.blendMode == BlendMode::Normal && !isBackdropUsed(node) && (node.isIsolated || isNormalOnly(node.children)); });
}

bool PDFRasterDrawListBuilder::isContained(const Nodes& nodes, int clip) const
{
    // An object without shapes (an image) has only its pixels
    const auto isShapeContained = [this, clip](int shape) { return shape < 0 || m_list.m_clips->contains(clip, m_list.m_shapes[size_t(shape)]); };
    const auto isPartContained = [&isShapeContained](const PDFRasterDrawPart& part) { return isShapeContained(part.fill) && isShapeContained(part.stroke); };
    return std::all_of(nodes.cbegin(), nodes.cend(), [&](const Node& node)
    {
        return node.isGroup ? isContained(node.children, clip) : !node.parts.empty() && std::all_of(node.parts.cbegin(), node.parts.cend(), isPartContained);
    });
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
    if (m_boxClip != 0 && node.clips[0] == m_boxClip && isContained(node.children, m_boxClip))
    {
        // The content ends at the sides of the cell. A clip would make the common edge of two cells visible.
        node.clips[0] = 0;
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
    result.color = paint.isPainted && paint.source < 0 ? addColor(paint.color) : -1;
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

PDFRasterDrawListBuilder::Mask PDFRasterDrawListBuilder::getPaintComponents(const PDFRasterDrawPaint& paint, int componentCount) const
{
    if (paint.source >= 0)
    {
        return m_list.m_sources[paint.source]->getComponents() & (PDFRasterComponents::getMask(componentCount) - 1);
    }

    Mask components = 0;
    for (int i = 0; i < componentCount && paint.color >= 0; ++i)
    {
        components |= m_list.m_colors[size_t(paint.color + i)] != 0.0f ? PDFRasterComponents::getMask(i) : Mask(0);
    }
    return components;
}

void PDFRasterDrawListBuilder::finishElements()
{
    std::unordered_set<int> clips;
    std::unordered_set<int> masks;
    bool isMovable = true;
    for (const PDFRasterDrawElement& element : m_list.m_elements)
    {
        clips.insert(element.clips.cbegin(), element.clips.cend());
        masks.insert(element.mask);
        for (const PDFRasterDrawPaint* paint : { &element.fill, &element.stroke })
        {
            isMovable = isMovable && (paint->source < 0 || m_list.m_sources[size_t(paint->source)]->isMovable());
        }
    }
    clips.erase(0);
    masks.erase(-1);
    m_list.m_clipPlaneCount = int(std::min(clips.size(), size_t(PDFRasterDrawList::MAXIMUM_CLIP_PLANES)));
    m_list.m_maskPlaneCount = int(std::min(masks.size(), size_t(PDFRasterDrawList::MAXIMUM_MASK_PLANES)));

    m_list.m_isMovable = isMovable && std::all_of(clips.cbegin(), clips.cend(), [this](int clip) { return m_list.m_clips->isMovable(clip); }) &&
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
        groups.front().components = PDFRasterComponents::getMask(m_list.m_spaceComponentCounts[groups.front().space]) - 1;
    }
    for (int index = int(groups.size()) - 1; index >= 0; --index)
    {
        PDFRasterDrawGroup& group = groups[index];
        const int componentCount = m_list.m_spaceComponentCounts[group.space];
        const Mask allComponents = PDFRasterComponents::getMask(componentCount) - 1;
        for (int i = 0; i < group.elementCount; ++i)
        {
            const PDFRasterDrawElement& element = m_list.m_elements[size_t(group.firstElement + i)];
            if (element.group >= 0)
            {
                const PDFRasterDrawGroup& child = groups[element.group];
                group.components |= child.conversion >= 0 ? allComponents : child.components;
            }
            else
            {
                group.components |= getPaintComponents(element.fill, componentCount) | getPaintComponents(element.stroke, componentCount);
            }

            // These modes give an ink also from a white object over a white backdrop, or mix the components
            const bool isInkCreated = element.blendMode == BlendMode::Difference || element.blendMode == BlendMode::Exclusion;
            const bool isMixed = componentCount >= 3 && element.blendMode >= BlendMode::Hue;
            group.components |= isInkCreated ? allComponents : isMixed ? Mask(7) : Mask(0);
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
        const int backdropCount = source.isBackdropUsed() && !group.isKnockout && group.isBackdropUsed ? std::popcount(group.components) + 1 : 0;
        return std::popcount(source.getComponents() & group.components) + (source.hasShape() ? 1 : 0) + (source.hasOpacity() ? 1 : 0) + (source.hasAlpha() ? 1 : 0) + backdropCount;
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
        listRoot.nesting.preparation = std::make_shared<PDFRasterPreparation>();
    }

    PDFRasterDrawListBuilder(scene, settings, listRoot, *this).build();
    if (isOutermost)
    {
        m_errors = std::move(listRoot.nesting.preparation->errors);
        m_missingFeatures = listRoot.nesting.preparation->missingFeatures;
    }
}

PDFRasterDrawList::~PDFRasterDrawList() = default;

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
    return m_memorySize + (m_clipPlaneCount + m_maskPlaneCount) * qint64(m_tileSize) * m_tileSize * qint64(sizeof(float));
}

bool PDFRasterDrawList::hasElements(int groupIndex, const QRect& rect) const
{
    const PDFRasterDrawGroup& group = m_groups[size_t(groupIndex)];
    const auto begin = m_elements.cbegin() + group.firstElement;
    return rect.intersects(group.bounds) && std::any_of(begin, begin + group.elementCount, [&rect](const PDFRasterDrawElement& element) { return element.bounds.intersects(rect); });
}

void PDFRasterDrawList::addElements(int groupIndex, const QRect& rect, std::vector<int>& elements) const
{
    const PDFRasterDrawGroup& group = m_groups[size_t(groupIndex)];
    const QRect groupRect = rect.intersected(group.bounds);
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
