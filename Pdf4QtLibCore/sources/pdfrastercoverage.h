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

#ifndef PDFRASTERCOVERAGE_H
#define PDFRASTERCOVERAGE_H

#include "pdfglobal.h"
#include "pdfrasterscene.h"

#include <QRect>
#include <QRectF>
#include <QTransform>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFOperationControl;
class PDFRasterOutline;
class PDFRasterShapeBuilder;

/// Plane of floats of a part of the page. The first value of a row is aligned for the kernels, the pixel [x, y] of the page
/// is at data[(y - area.top()) * rowLength + x - area.left()].
struct PDF4QTLIBCORESHARED_EXPORT PDFRasterPlane
{
    float* data = nullptr;
    int rowLength = 0;
    QRect area;

    float* getRow(int y) const { return data + qsizetype(y - area.top()) * rowLength; }

    /// Returns the smallest part of the plane, which contains the common area of the plane and of the rectangle and whose rows are
    /// aligned for the kernels. Its columns begin and end at a multiple of 16 pixels from the left side of this plane (or at its right
    /// side). A small shape needs only this part. The area is empty, if there is no common area.
    PDFRasterPlane getPart(const QRect& rectangle) const;
};

/// What is in an area. Empty and Full are found without computing the pixels, the content of the plane is undefined then. A plane, which
/// is Partial, can have only zeros or only ones too.
enum class PDFRasterFill
{
    Empty,
    Full,
    Partial
};

/// Flattened outlines of the glyphs for the preparation of one scene. The same outline is painted at many places by the same linear part
/// of the matrix; it is flattened once and the shapes share it. The shapes are the same bits with the cache and without it. For one
/// thread. The geometries have to live as long as the cache.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterOutlineCache
{
public:
    PDFRasterOutlineCache();
    ~PDFRasterOutlineCache();

    PDFRasterOutlineCache(const PDFRasterOutlineCache&) = delete;
    PDFRasterOutlineCache& operator=(const PDFRasterOutlineCache&) = delete;

private:
    friend class PDFRasterClips;
    friend class PDFRasterShapeBuilder;

    struct Data;
    std::unique_ptr<Data> m_data;
};

/// Shape in the device: polygons with their fill rule, immutable. All coordinates are absolute, y goes down.
///
/// **The coverage of a pixel** is the area of the part of the pixel, which is inside of the shape by its fill rule. That holds also where
/// several edges cross one pixel, where the shape crosses itself, and where its parts overlap or have a common edge. The accumulated
/// signed areas of the edges would not be enough for it, so the outline is normalized: PDFRasterResolver (pdfrasterresolver.h) keeps
/// only those parts of the edges, which are on the boundary of the area. The winding number is then 0 or 1 everywhere, by both fill
/// rules, and the sum of the exact areas of the edges is the coverage. It is done once, when the shape is created. An outline with thousands
/// of edges or with many crossings is normalized by fixed cells of the page (PDFRasterCellGrid), when they are drawn; the result
/// is the same up to the rounding. The errors are:
///  - the flattening of curves, FLATTENING_TOLERANCE pixels at most between the curve and its polygon, so the coverage differs by at
///    most the tolerance times the length of the curve in the pixel;
///  - the rounding: the areas are added in units of 2^-24 and a coverage closer than 2^-19 to 0 or 1 is exactly 0 or 1. The error is under
///    2^-18 for a pixel with less than 60 edges.
///  - A cell with more than 147456 crossings (18 in each pixel) and 4 more for each edge, or 16384 and 4 for each edge in a cell with over 2048 edges, is
///    not normalized. Its coverage is the mean of up to 32 horizontal lines in each row, which are exact in their direction and use the fill rule. So
///    a pixel, which is whole inside or outside, is right, and a horizontal edge moves a pixel by at most a half of the distance of the lines, 1/64.
///    An outline without an index, which cannot be normalized, is always drawn by cells too.
///
/// The sum of a row of normalized edges is from 0 to 2^24, so it always fits into 32 bits (the partial sums may wrap, which changes nothing).
///
/// The coverage depends only on the shape and on the pixel, never on the area, for which it is computed: the values are the same bits for
/// every division of the page into tiles, for every order and for every part of the page.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterShape
{
public:
    /// Largest distance of a flattened curve from the curve in pixels
    static constexpr PDFReal FLATTENING_TOLERANCE = 1.0 / 256.0;

    /// Buffers of one thread, reused from call to call
    class PDF4QTLIBCORESHARED_EXPORT Workspace
    {
    public:
        Workspace();
        ~Workspace();

        /// Returns the work of all the calls since the last one of this function, in units of about 10 ns, and begins again from zero. It is computed
        /// from the numbers of the edges, crossings and lines, never from the time, so it is always the same for the same calls.
        quint64 takeWork();

        /// Was some PDFRasterClips::getCoverage since the last call of this function canceled? What was drawn with it is not right.
        bool takeCanceled();

        Workspace(const Workspace&) = delete;
        Workspace& operator=(const Workspace&) = delete;

    private:
        friend class PDFRasterShape;
        friend class PDFRasterClips;

        struct Data;
        std::unique_ptr<Data> m_data;
    };

    /// Filled area. Thin subpaths are widened by PDFDeviceGeometry, except of the glyphs and clips.
    /// \param geometry Geometry
    /// \param toDevice From the geometry to the device
    /// \param page The whole picture (never the drawn part of it): larger shapes are cut by it
    /// \param isWidened Has a thin subpath the minimal width?
    /// \param cache Outlines of the glyphs, or nullptr. It is used only for the shapes, which are not widened.
    static PDFRasterShape createFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page, bool isWidened, PDFRasterOutlineCache* cache = nullptr);

    /// A rectangle in the device, never widened
    static PDFRasterShape createRectangle(const QRectF& box, const QRect& page);

    /// Outline of a stroke with its dashes, by the rules of PDFDeviceGeometry
    static PDFRasterShape createStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& toDevice, const QRect& page);

    /// Pixels touched by the shape, inside of the page
    const QRect& getBounds() const { return m_bounds; }
    bool isEmpty() const { return m_bounds.isEmpty(); }

    /// Is the shape one rectangle with the sides parallel to the axes?
    bool isRectangle() const { return m_isRectangle; }

    /// Box of the shape in the device, exactly the sides of a rectangle
    QRectF getBox() const { return QRectF(QPointF(m_left, m_top), QPointF(m_right, m_bottom)); }

    /// Number of the edges of the outline, 0 for a rectangle
    size_t getEdgeCount() const;

    /// Was the outline normalized at its creation? A large one is normalized by cells, when it is drawn.
    bool isNormalized() const;

    /// Number of the edges, which are computed, when the whole shape is drawn once: those of a normalized outline, or those of all its cells. If there
    /// are too many cells for an index, each of them goes through all the edges. It is known before the drawing and does not depend on the tiles, so
    /// a limit of the work of a page can be computed from it.
    size_t getDrawnEdgeCount() const;

    /// Work of the creation of the outline, in the units of Workspace::takeWork. The glyphs of a cache share it.
    size_t getWork() const;

    /// Size of the outline in bytes. The glyphs of a cache share it.
    size_t getDataSize() const;

    /// Computes the coverage of the pixels of the plane. The pixels outside of the page are not defined, the values behind the area in the
    /// rows of the plane are 0.
    PDFRasterFill getCoverage(const PDFRasterPlane& plane, Workspace& workspace) const;

    /// Can the shape be drawn moved by any vector? An outline, which is normalized by the cells of the page, cannot.
    bool isMovable() const { return isNormalized(); }

    /// Computes the coverage of the shape moved by the vector (a cell of a tiling pattern). The page does not limit it then. The shape has to be movable.
    PDFRasterFill getCoverage(const PDFRasterPlane& plane, const QPointF& offset, Workspace& workspace) const;

private:
    friend class PDFRasterClips;
    friend class PDFRasterShapeBuilder;

    PDFRasterFill getRectangleCoverage(const PDFRasterPlane& plane, Workspace& workspace) const;

    /// Computes the coverage of a shape, which is not normalized
    PDFRasterFill getCellCoverage(const PDFRasterPlane& plane, Workspace& workspace) const;

    /// Creates the edges of a cell (PDFRasterCellGrid) in the workspace
    void createCellEdges(int column, int row, Workspace& workspace) const;

    /// Calls the function for the edges, which can be between the rows
    template<typename Function>
    void visitEdges(double top, double bottom, Function function) const;

    std::shared_ptr<const PDFRasterOutline> m_outline;  ///< Null for a rectangle
    double m_x = 0.0;                                   ///< Position of the outline
    double m_y = 0.0;
    double m_left = 0.0;                                ///< Box of the shape in the device, exact
    double m_top = 0.0;
    double m_right = 0.0;
    double m_bottom = 0.0;
    QRect m_bounds;
    bool m_isRectangle = false;
    bool m_isCut = false;                               ///< The box cuts the outline (only of a shape, which is not normalized)
};

/// Budgets of the preparation of the clips. They are counted from the numbers of the points, edges, steps and crossings in the units of
/// PDFRasterShape::Workspace::takeWork and in bytes, never from the time, so what is drawn over them depends only on the scene.
struct PDFRasterClipLimits
{
    /// Work of one point of a path without the work of the edges made from it
    static constexpr qint64 POINT_WORK = 4;

    /// Memory of one prepared node, of one mask with its box, and of the data of one path or repeated glyph without its outline, in bytes
    static constexpr qint64 NODE_SIZE = 192;
    static constexpr qint64 MASK_SIZE = 256;
    static constexpr qint64 PATH_SIZE = 256;

    /// A path with more points is not prepared again and again for each drawn part
    static constexpr size_t MAXIMUM_REPEATED_POINTS = 4096;

    /// Smaller paths, that is rectangles, are not searched among the others
    static constexpr size_t MINIMUM_SHARED_POINTS = 9;

    qint64 intersectionWork = qint64(1) << 26;      ///< All the intersections together, about 0.7 s
    qint64 normalizationWork = qint64(1) << 26;     ///< Outlines normalized at once
    qint64 normalizedSize = qint64(1) << 27;        ///< Their size
    qint64 work = qint64(1) << 28;                  ///< Creation of all the outlines
    qint64 size = qint64(1) << 29;                  ///< Size of all the outlines, nodes and masks
    qint64 maximumSize = qint64(1) << 30;           ///< Nothing at all is added over it
    int maskCount = 32;                             ///< Multiplied masks of one clip
};

/// What was used of PDFRasterClipLimits. The clips of a page and those of the cells of its patterns have one budget together, so a document
/// cannot multiply the limits by nesting.
struct PDFRasterClipBudget
{
    qint64 remainingWork = 0;       ///< Of PDFRasterClipLimits::intersectionWork
    qint64 normalizationWork = 0;
    qint64 normalizedSize = 0;
    qint64 work = 0;
    qint64 size = 0;
};

using PDFRasterClipBudgetPointer = std::shared_ptr<PDFRasterClipBudget>;

/// Clips of a scene for a matrix. Nested clips are intersected once (5.7, Intersection of shapes).
///
/// A clip is one shape and any number of masks, whose coverages are multiplied. A clip by a rectangle cuts every shape directly. Two other
/// shapes are intersected by PDFRasterResolver, exactly and without a grid, unless they have together more than MAXIMUM_INTERSECTED_EDGES edges, too
/// many crossings, steps or edges of the result (PDFRasterResolver), or all the intersections before needed more work than
/// PDFRasterClipLimits::intersectionWork. All the rest is a mask: such shapes and the text.
///
/// **Preparation.** A clip is prepared with its parents, when it is asked for at the first time, so a clip, which no visible object uses, costs nothing.
/// The same path at the same place is prepared once, and so is the same path in the same clip. It has budgets (PDFRasterClipLimits). Each step
/// is right in its shape as long as it is possible:
///  1. An outline is normalized at once.
///  2. Over the budget of the normalization, only its edges and their index are created. Its cells are normalized, when they are drawn: the coverage is the
///     same. A rectangle in a complicated clip is multiplied and does not make a copy of the clip.
///  3. Over the budget of all the outlines, nothing is kept: a path of at most 4096 points is prepared again for each drawn part, and multiplied. The coverage
///     is the same too, only an edge common with another clip is counted twice.
///  4. A larger path is replaced by its box then, and so is what is over the limit of the multiplied masks. isSimplified says it.
///  5. The nodes and masks of the steps 3 and 4 need memory too. Over the last limit, a clip has the area of its parent (isSimplified says it).
///
/// The preparation goes on in one thread, for the clips and objects of the whole page in their order, never only for the drawn part. Then also a
/// hostile scene, which gets to the limits, is the same for every division into tiles and for every part of the page. After endPreparation
/// nothing changes and more threads can draw at once.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterClips
{
public:
    /// Most edges of two shapes, which are intersected. It does not depend on the drawn part.
    static constexpr size_t MAXIMUM_INTERSECTED_EDGES = 32768;

    enum class Mode
    {
        Everything,     ///< All the nodes are prepared by the constructor
        OnDemand        ///< A node is prepared by the first call with it. The nodes have to exist until endPreparation.
    };

    /// \param operationControl Asked for each node and 256 glyphs during the preparation. The clips of a canceled one are empty.
    /// \param box The bounding box of the cell of a pattern: a path, by which all the nodes are clipped, also the root; nullptr = none
    /// \param budget The budget of other clips, which is used together with them; nullptr = an own one
    PDFRasterClips(const std::vector<PDFRasterClipNode>& nodes, const QTransform& toDevice, const QRect& page, Mode mode = Mode::Everything,
                   const PDFOperationControl* operationControl = nullptr, const PDFRasterClipLimits& limits = PDFRasterClipLimits(),
                   PDFRasterGeometryPointer box = nullptr, PDFRasterClipBudgetPointer budget = nullptr);
    ~PDFRasterClips();

    PDFRasterClips(const PDFRasterClips&) = delete;
    PDFRasterClips& operator=(const PDFRasterClips&) = delete;

    /// Every clip, which will be drawn, has to be asked for before it (getBounds). Another one cannot be prepared later: it is empty, an assertion fails
    /// and hasMissing says it, so the page gets an error.
    void endPreparation();

    /// Was somebody asking for a clip, which was not prepared?
    bool hasMissing() const { return m_hasMissing; }

    /// Is some of the clips replaced by its box, because the scene is over the limits?
    bool isSimplified() const { return m_isSimplified; }

    /// Was the preparation canceled? It is final, also when the control forgets it.
    bool isCanceled() const { return m_isCanceled; }

    /// Pixels touched by the clip
    QRect getBounds(int clip) const;

    /// The clip by the box alone; its number is behind the nodes, because 0 means everywhere, that nothing is clipped. It is 0, if there is no box.
    int getBoxClip() const { return m_boxClip; }

    /// The box itself, not cut by the page. Nothing, if there is none, or it is not parallel to the axes.
    std::optional<QRectF> getBox() const { return m_boxClip != 0 ? getRectangle(m_boxClip) : std::nullopt; }

    /// The clip with all its parents, if it is one rectangle parallel to the axes, not cut by the page
    std::optional<QRectF> getRectangle(int clip) const;

    const PDFRasterClipBudgetPointer& getBudget() const { return m_budget; }

    /// Computes the coverage of the pixels of the plane by the clip with all its parents. The product of the masks is kept in the workspace: clips
    /// nested in each other, which are drawn after each other, compute each mask once.
    /// \param operationControl Asked before each mask and before each glyph of it in the plane. The result of a canceled call has no meaning.
    PDFRasterFill getCoverage(int clip, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace, const PDFOperationControl* operationControl = nullptr) const;

    /// Can the clip be drawn moved by any vector? A clip with a mask cannot.
    bool isMovable(int clip) const;

    /// Computes the coverage of the clip moved by the vector, as PDFRasterShape::getCoverage does. The clip has to be movable.
    PDFRasterFill getCoverage(int clip, const PDFRasterPlane& plane, const QPointF& offset, PDFRasterShape::Workspace& workspace) const;

    /// Pixels that are whole in the clip moved by the vector. Only for a rectangle, else QRect(): it is not known. It is QRect() also when there is none.
    QRect getFullPixels(int clip, const QPointF& offset) const;

    /// Intersects the shape with the clip, if both are simple, so a common edge is not counted twice. The clip must not be used
    /// for the result any more. It belongs to the preparation.
    /// \returns false, if they are not simple, or behind the limit of the work: the coverage of the shape has to be multiplied by that of the clip
    bool intersect(PDFRasterShape* shape, int clip) const;

    /// Rest of PDFRasterClipLimits::intersectionWork. It is not positive, if the intersections have ended.
    qint64 getRemainingWork() const { return m_budget->remainingWork; }

    /// Number of the prepared nodes with an area
    size_t getPreparedCount() const { return m_nodes.size() - 1; }

private:
    struct Preparation;

    struct Node
    {
        QRect bounds;                   ///< Empty = nothing is visible
        bool hasShape = false;
        PDFRasterShape shape;           ///< Intersection of the simple clips
        int mask = -1;                  ///< The last mask, m_masks
    };

    /// Path, whose shape is created for each drawn part
    struct RepeatedShape
    {
        PDFRasterGeometryPointer path;
        QTransform matrix;
        PDFRasterShape box;
    };

    struct Mask
    {
        int parent = -1;                ///< Another mask, by which this one is multiplied
        int depth = 0;                  ///< Number of the masks in the chain, without the boxes
        bool isBox = false;             ///< One rectangle
        QRect bounds;
        std::vector<PDFRasterShape> shapes;         ///< United by 1 - (1 - a)(1 - b): the glyphs of a text, or one shape; cut by the box
        std::vector<RepeatedShape> repeatedShapes;  ///< The same for those over the limits
    };

    const Node& getNode(int clip) const;

    // Preparation

    /// Is the preparation canceled?
    bool isStopped() const;

    /// Prepares a node and its parents
    void prepare(int clip) const;

    /// Creates a node, whose parent is prepared. Returns its index in m_nodes, 0 = nothing is visible.
    int createNode(int clip) const;
    int addNode(Node&& node) const;

    /// Returns false, if nothing can be kept any more
    bool createPathShape(const PDFRasterGeometryPointer& path, const QTransform& matrix, PDFRasterShape* shape, int* pathIndex) const;
    void addShape(Node* node, PDFRasterShape&& shape) const;
    Mask createTextMask(const PDFRasterClipNode& source) const;
    Mask createRepeatedMask(const PDFRasterGeometryPointer& path, const QTransform& matrix) const;
    void addMask(Node* node, Mask&& mask) const;

    // Drawing

    /// Creates the shape, cut by the box
    PDFRasterShape createRepeatedShape(const RepeatedShape& shape) const;

    /// Divides the coverage by that of the box: it is that of the part of the pixel inside of it then
    /// \param box Plane with at least the same area, nullptr = everything is inside
    static void divideByBox(const PDFRasterPlane& plane, const PDFRasterPlane* box);

    /// Computes the union of the shapes of a mask
    /// \param boxPlane Coverage of the box, nullptr = everything is inside
    /// \returns nullopt, if it is canceled
    std::optional<PDFRasterFill> getMaskCoverage(const Mask& mask, const PDFRasterPlane& plane, const PDFRasterPlane* boxPlane, PDFRasterShape::Workspace& workspace, const PDFOperationControl* operationControl) const;

    /// Computes the product of the chain of masks in the workspace
    /// \returns false, if it is canceled
    bool updateMaskProduct(int mask, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace, const PDFOperationControl* operationControl) const;

    static void multiply(const PDFRasterPlane& target, PDFRasterFill* targetFill, const PDFRasterPlane& source, PDFRasterFill sourceFill);

    static quint64 createId();

    // They change only during the preparation, by one thread
    const quint64 m_id;                     ///< Another one for each object, also at the same address
    const QRect m_page;
    mutable std::vector<int> m_indices;     ///< Index in m_nodes for each node of the scene, -1 = not prepared
    mutable std::vector<Node> m_nodes;      ///< The first one is empty
    mutable std::vector<Mask> m_masks;
    mutable bool m_isSimplified = false;
    mutable bool m_isCanceled = false;
    mutable std::atomic<bool> m_hasMissing = false;     ///< Also by the threads, which draw
    std::unique_ptr<Preparation> m_preparation;
    const PDFRasterClipBudgetPointer m_budget;
    int m_boxClip = 0;
};

}   // namespace pdf

#endif // PDFRASTERCOVERAGE_H
