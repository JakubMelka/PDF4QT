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

#ifndef PDFTILERENDERER_H
#define PDFTILERENDERER_H

#include "pdfglobal.h"
#include "pdfrastercoverage.h"
#include "pdfrasterdrawlist.h"

#include <QRect>

#include <array>
#include <memory>
#include <vector>

namespace pdf
{
class PDFGraphicsKernelMemory;
class PDFOperationControl;
class PDFRasterSink;
struct PDFGraphicsKernelTable;

/// Draws the tiles of a draw list, each from the beginning to the end by the formulas of the chapter 3 of
/// roadmap/transparency-renderer-speed.md. One object is used by one thread: it has the buffers of the size of a tile, and
/// nothing is allocated for an object of the page. Each tile depends only on the draw list, so the result has the same bits for
/// every size and order of the tiles and for every part of the picture.
class PDF4QTLIBCORESHARED_EXPORT PDFTileRenderer
{
public:
    /// \param drawList The draw list, it has to be valid as long as the renderer
    /// \param sink Takes the finished tiles
    explicit PDFTileRenderer(const PDFRasterDrawList& drawList, PDFRasterSink& sink);

    /// Draws a nested list (a soft mask, a cell of a pattern) for a tile of another renderer: in its thread and in its memory
    /// (PDFRasterDrawList::getNestedMemorySize)
    /// \param drawList Valid list with the same size of the tiles
    /// \param outer Renderer that is just drawing a tile, it cannot be used before the end of this one
    explicit PDFTileRenderer(const PDFRasterDrawList& drawList, PDFTileRenderer& outer);
    ~PDFTileRenderer();

    PDFTileRenderer(const PDFTileRenderer&) = delete;
    PDFTileRenderer& operator=(const PDFTileRenderer&) = delete;

    /// Draws one tile. An invalid draw list draws nothing.
    /// \returns false, if the draw list is not valid, or the operation was canceled: the sink does not get the tile then
    bool drawTile(int tile, const PDFOperationControl* operationControl = nullptr);

    /// Draws the tiles with a part of the picture one after another
    /// \returns false, if the draw list is not valid, or the operation was canceled
    bool draw(const QRect& part, const PDFOperationControl* operationControl = nullptr);

    /// Errors of the drawing. What is known before it is in PDFRasterDrawList::getErrors.
    const QList<PDFRenderError>& getErrors() const { return m_errors; }

    // For the sources of colors and the masks

    /// Memory of the tile; what is taken from it has to be released by a mark
    PDFGraphicsKernelMemory& getMemory() { return *m_memory; }
    PDFRasterShape::Workspace& getWorkspace() { return *m_workspace; }

    /// Is the drawing of the tile canceled? Then the values do not matter any more, the sink does not get the tile.
    bool isCanceled();

    using Mask = PDFRasterComponents::Mask;

    /// The result of the group of a nested list: its color times alpha without the backdrop, its alpha and its shape (chapter 3 of the plan).
    /// The planes begin at the corner of the area and have rows of the length of a tile.
    struct GroupPlanes
    {
        QRect area;             ///< At most a tile, the left side is a multiple of 16
        std::array<float*, PDFRasterComponents::MAXIMUM> colors = { };
        float* alpha = nullptr;
        float* shape = nullptr;                                             ///< nullptr, if the list is opaque: the shape is the alpha
        Mask painted = 0;       ///< Colors that are initialized, the others are zero
        bool isEmpty = true;    ///< Nothing has been painted, no plane is initialized
        std::array<const float*, PDFRasterComponents::MAXIMUM> backdropColors = { };    ///< The initial backdrop times its alpha, nullptr = zero
        const float* backdropAlpha = nullptr;
    };

    /// Takes the planes for the result of a nested list, or of more of them, from the memory
    /// \param area Pixels of the planes
    /// \param components Components of the groups of the lists
    /// \param isShape Are the lists not opaque?
    GroupPlanes takePlanes(const QRect& area, Mask components, bool isShape);

    /// Only for a nested renderer: can its list moved by the vector change all the pixels of the area? The others are not initialized by drawNested.
    bool isInside(const QRect& area, const QPointF& offset) const;

    /// Initializes all planes by zeros
    void clearPlanes(GroupPlanes& planes) const;

    /// Initializes the pixels of all planes by zeros again
    /// \param pixels Changed pixels, results of drawNested
    void clearPixels(GroupPlanes& planes, const QRect& pixels) const;

    /// Adds the planes in the pixels: both groups cover different areas also inside of a pixel. The target has to be initialized.
    /// \param pixels Result of drawNested
    void addPlanes(GroupPlanes& target, const GroupPlanes& source, const QRect& pixels) const;

    /// Divides the colors and the alpha of a sum of groups by its shape, where it is over 1: the groups had a small common area. The shape stays, it
    /// is limited at the end. The planes have to be initialized.
    /// \param pixels Changed pixels, results of drawNested
    void limitPlanes(GroupPlanes& planes, const QRect& pixels) const;

    /// Paints a group by Normal over the target in the pixels, with the shape as another element of its group. The target has to be initialized.
    /// \param pixels Changed pixels, results of drawNested
    void paintPlanes(GroupPlanes& target, const GroupPlanes& source, const QRect& pixels) const;

    /// Sets the initial backdrop of a group, which is painted into another one by paintPlanes: what is in it over its own initial backdrop (11.4.8)
    /// \param planes The group
    /// \param parent The other group, it is initialized
    /// \param united Planes for the result without a shape; they are not used, if the parent has no initial backdrop
    /// \param pixels Pixels where the group is painted
    void setBackdrop(GroupPlanes& planes, const GroupPlanes& parent, const GroupPlanes& united, const QRect& pixels) const;

    /// Only for a nested renderer: paints the elements of its list over what is in the planes. If they are empty, only the returned
    /// pixels are initialized.
    /// \param part Changed pixels, a part of the area
    /// \param offset The picture is moved by this vector; zero for a list that is not movable
    /// \returns the pixels that can be changed, their left side and width are multiples of 16 (or they end at the area)
    QRect drawNested(GroupPlanes& planes, const QRect& part, const QPointF& offset);

private:

    /// Part of the tile aligned for the kernels
    struct Region
    {
        QRect area;             ///< The left side is a multiple of 16
        qsizetype offset = 0;   ///< Of the first pixel in the planes
        int count = 0;          ///< Pixels of a row for the kernels, a multiple of 16
        int rows = 0;

        bool isEmpty() const { return rows <= 0; }
    };

    /// Buffers of a group. The planes have the size of the tile and only the region is used. The backdrop are the planes of the
    /// parent, if the parent has none of its own, else computed ones; nullptr is zero.
    struct Buffers
    {
        const PDFRasterDrawGroup* group = nullptr;
        Region region;
        std::array<float*, PDFRasterComponents::MAXIMUM> colors = { };
        Mask painted = 0;       ///< Planes that are initialized, the others are zero
        bool isEmpty = true;    ///< Nothing has been painted, the planes of the alpha and of the shape are not initialized
        float* alpha = nullptr;
        float* shape = nullptr;
        std::array<const float*, PDFRasterComponents::MAXIMUM> backdropColors = { };
        const float* backdropAlpha = nullptr;
    };

    /// Coverage of a clip, or a soft mask in the tile
    struct CachedPlane
    {
        int index = -1;
        PDFRasterFill fill = PDFRasterFill::Empty;
        float* data = nullptr;
        quint64 lastUse = 0;
    };

    using CachedPlanes = std::vector<CachedPlane>;

    /// Colors of an object, or of a group
    struct Layer
    {
        const float* constants = nullptr;       ///< One color, else the planes
        std::array<const float*, PDFRasterComponents::MAXIMUM> planes = { };    ///< nullptr = zero
        const float* weight = nullptr;          ///< Row: what the color is multiplied by
        Mask kept = 0;                          ///< Components whose color is the one of the backdrop (overprint)

        bool isKept(int component) const { return (kept & PDFRasterComponents::getMask(component)) != 0; }
        bool isZero(int component) const { return !isKept(component) && (constants ? constants[component] == 0.0f : !planes[size_t(component)]); }
    };

    /// Planes of a source of colors
    struct SourcePlanes
    {
        const PDFRasterDrawPaint* paint = nullptr;
        std::array<float*, PDFRasterComponents::MAXIMUM> colors = { };
        float* shape = nullptr;
        float* opacity = nullptr;
        float* alpha = nullptr;
    };

    struct ObjectMasks
    {
        std::array<const float*, 2> clips = { };    ///< Planes, nullptr = full
        const float* mask = nullptr;
    };

    /// Takes the planes of the clips and of the masks
    void takeCachedPlanes();
    void resetCachedPlanes();

    Region getRegion(const QRect& rect) const { return getRegion(rect, m_tileRect); }

    /// \param area Pixels of the planes, the first one is at their beginning
    Region getRegion(const QRect& rect, const QRect& area) const;

    /// Pixels touched by a rectangle of the list, which is moved
    QRect getMovedRect(const QRect& rect) const;
    float* takePlane();
    void clearRegion(float* plane, const Region& region) const;

    /// Takes the planes and draws the elements of the group in the tile
    /// \param first The first one in m_elements, the others are behind it
    void drawElements(Buffers& buffers, size_t first);

    /// Draws the elements to the planes and takes them from the stack
    void paintElements(Buffers& buffers, size_t first);

    /// Puts the elements of the group, which can change the pixels, to the stack
    void addElements(int group, const QRect& area);

    /// Initializes the planes of the alpha and of the shape before the first painting
    void initialize(Buffers& buffers) const;
    size_t getFirstVisible(const Buffers& buffers, size_t first, size_t last);
    void drawObject(Buffers& buffers, const PDFRasterDrawElement& element);
    void drawSingle(Buffers& buffers, const PDFRasterDrawElement& element, const Region& region, const ObjectMasks& masks);
    void drawFillStroke(Buffers& buffers, const PDFRasterDrawElement& element, const Region& region, const ObjectMasks& masks);
    void drawGroup(Buffers& parent, const PDFRasterDrawElement& element);
    void createBackdrop(Buffers& parent, Buffers& buffers);

    /// Gets the clips and the mask of an element
    /// \param buffers The group, into which the element is painted
    /// \returns false, if nothing is visible
    bool getMasks(const Buffers& buffers, const PDFRasterDrawElement& element, ObjectMasks& masks);

    /// Has an element no effect, where its mask is 0? The shape without the alpha still erases in a knockout group.
    bool isMaskSkipped(const Buffers& buffers, const PDFRasterDrawElement& element) const;

    /// Is it known without drawing, that nothing of a group is visible in the region because of its mask?
    bool isMaskedOut(const Buffers& buffers, const Region& region, const PDFRasterDrawElement& element) const;
    PDFRasterFill getCachedPlane(CachedPlanes& planes, int index, bool isClip, const float*& data);

    /// Computes the coverage of the bounding box of a cell in the drawn pixels, if it matters
    /// \param first The first one of the drawn elements in m_elements
    /// \returns false, if all the pixels are out of the box
    bool prepareBox(const Region& region, size_t first);

    /// Divides the coverage in the region by the coverage of the box (PDFRasterDrawList::isBoxApplied)
    void divideByBox(float* plane, const Region& region) const;

    /// Computes the coverage of a shape
    /// \param data Plane for the coverage. It is set to nullptr, if the region is full.
    /// \returns false, if the coverage is zero
    bool getCoverage(int shape, const Region& region, float*& data);

    SourcePlanes getSourcePlanes(Buffers& buffers, const PDFRasterDrawPaint& paint, const Region& region);
    Layer getLayer(const SourcePlanes& source) const;

    /// Rows of the shape and of the alpha of an element
    struct ShapeAlpha
    {
        const float* shape = nullptr;
        const float* alpha = nullptr;
    };

    /// Computes the shape and the alpha of a row of a painted shape. The result are the rows of the targets, or the coverage.
    /// \param shapeTarget Working row
    /// \param alphaTarget Working row
    /// \param coverage Row of the coverage
    ShapeAlpha getShapeAlpha(float* shapeTarget, float* alphaTarget, const float* coverage, const PDFRasterDrawElement& element, const SourcePlanes& source, const ObjectMasks& masks, qsizetype offset, int count) const;

    /// Multiplies the row by \p factors (nullptr = 1), by the constant alpha, by the mask and by the opacity of the source
    /// \returns the row of the target, or the coverage, if there is nothing to multiply
    const float* applyOpacity(float* target, const float* coverage, const float* factors, const SourcePlanes& source, const ObjectMasks& masks, qsizetype offset, int count) const;

    /// Multiplies the row by the clips
    /// \returns the row of the target, or the source, if nothing is clipped
    const float* applyClips(float* target, const float* source, const ObjectMasks& masks, qsizetype offset, int count) const;

    /// Composites one row of an element into the group: its color is the sum of the layers
    /// \param shape Row of the shape
    /// \param alpha Row of the alpha
    void compositeRow(Buffers& buffers, BlendMode blendMode, const float* shape, const float* alpha, const Layer* layers, int layerCount, qsizetype offset, int count);
    void blendRow(Buffers& buffers, BlendMode blendMode, const float* keep, const Layer* layers, int layerCount, qsizetype offset, int count);

    /// The row of the backdrop times its alpha for the component; \p target is used, if it has to be computed
    const float* getBackdropRow(const Buffers& buffers, int component, float* target, qsizetype offset, int count) const;

    /// The row of the color of a layer
    /// \param backdrop Row of the backdrop times its alpha, which is the color of a kept component
    const float* getLayerRow(const Layer& layer, int component, const float* backdrop, float* target, qsizetype offset, int count) const;

    /// Adds the row of the result of the blend function to the plane
    void accumulateRow(Buffers& buffers, int component, const float* keep, const Layer* layers, int layerCount, const float* const* rows, qsizetype offset, int count);
    float* getPaintedPlane(Buffers& buffers, int component);

    /// Paints a component by Normal, which the overprint of the only layer keeps
    void keepRow(Buffers& buffers, int component, const float* keep, const Layer& layer, qsizetype offset, int count);

    /// Numbers of the working rows
    enum Row
    {
        RowOne,
        RowZero,
        RowClip,
        RowShape,
        RowAlpha,
        RowShape2,
        RowAlpha2,
        RowWeight,
        RowWeight2,
        RowMix,
        RowBackdropAlpha,
        RowBackdrop,                                                    ///< Three components
        RowSource = RowBackdrop + 3,                                    ///< Three components
        RowBlended = RowSource + 3,                                     ///< Three components of two layers
        RowCount = RowBlended + 6
    };

    float* getRow(int row) const { return m_rows + qsizetype(row) * m_rowLength; }

    const PDFRasterDrawList& m_drawList;
    PDFRasterSink& m_sink;
    PDFTileRenderer* const m_outer = nullptr;       ///< Of a nested renderer
    const PDFGraphicsKernelTable& m_kernel;
    std::unique_ptr<PDFGraphicsKernelMemory> m_ownMemory;
    std::unique_ptr<PDFRasterShape::Workspace> m_ownWorkspace;
    PDFGraphicsKernelMemory* const m_memory;        ///< The own ones, or those of the outer renderer
    PDFRasterShape::Workspace* const m_workspace;
    const quint64 m_firstMark;                      ///< The memory taken by a nested renderer is released to it
    int m_rowLength = 0;
    float* m_rows = nullptr;
    CachedPlanes m_clips;
    CachedPlanes m_masks;
    quint64 m_useCounter = 0;
    QList<PDFRenderError> m_errors;
    const PDFOperationControl* m_operationControl = nullptr;  ///< Of the tile, which is drawn
    int m_tile = 0;
    bool m_isCanceled = false;
    QRect m_tileRect;                       ///< Pixels of the picture in the tile; of a nested renderer those of the planes
    QRect m_drawnRect;                      ///< The tile; of a nested renderer the pixels that are drawn now
    QPointF m_offset;                       ///< The nested list is moved by it
    float* m_boxPlane = nullptr;            ///< Coverage of the bounding box of a cell
    QRect m_boxPixels;                      ///< Pixels that are whole in the box
    bool m_isBoxPartial = false;            ///< Is there a drawn pixel that is not?
    std::vector<int> m_ownElements;
    std::vector<int>& m_elements;           ///< Stack of the elements of the tile for the nested groups, also of the nested renderers
};

}   // namespace pdf

#endif // PDFTILERENDERER_H
