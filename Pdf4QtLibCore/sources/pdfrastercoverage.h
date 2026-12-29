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
#include <QTransform>

#include <memory>
#include <vector>

namespace pdf
{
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

    /// Outline of a stroke with its dashes, by the rules of PDFDeviceGeometry
    static PDFRasterShape createStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& toDevice, const QRect& page);

    /// Pixels touched by the shape, inside of the page
    const QRect& getBounds() const { return m_bounds; }
    bool isEmpty() const { return m_bounds.isEmpty(); }

    /// Is the shape one rectangle with the sides parallel to the axes?
    bool isRectangle() const { return m_isRectangle; }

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

/// Clips of a scene prepared for a matrix. Nested clips are intersected once (5.7, Intersection of shapes).
///
/// A clip is one shape and any number of masks, whose coverages are multiplied. A clip by a rectangle cuts every shape directly. Two other
/// shapes are intersected by PDFRasterResolver, exactly and without a grid, unless they have together more than MAXIMUM_INTERSECTED_EDGES edges, too
/// many crossings, or all the intersections before needed more work than MAXIMUM_WORK. All the rest is a mask: such shapes and the text.
///
/// The object is immutable for getBounds and getCoverage, which can be called by more threads. \p intersect counts the work: it is called by the
/// preparation of the scene, in one thread, for all its items in their order, not only for those in the drawn part. Then also a hostile scene,
/// which gets to the limit, is the same for every division into tiles and for every part of the page.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterClips
{
public:
    /// Most edges of two shapes, which are intersected. It does not depend on the drawn part.
    static constexpr size_t MAXIMUM_INTERSECTED_EDGES = 32768;

    /// Work of all the intersections together, in the units of PDFRasterShape::Workspace::takeWork. It is computed from the numbers of the edges and
    /// crossings, never from the time.
    static constexpr qint64 MAXIMUM_WORK = qint64(1) << 26;

    PDFRasterClips(const std::vector<PDFRasterClipNode>& nodes, const QTransform& toDevice, const QRect& page);

    /// Pixels touched by the clip
    QRect getBounds(int clip) const;

    /// Computes the coverage of the pixels of the plane by the clip with all its parents
    PDFRasterFill getCoverage(int clip, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) const;

    /// Intersects the shape with the clip, if both are simple, so a common edge is not counted twice. The clip must not be used
    /// for the result any more.
    /// \returns false, if they are not simple, or behind the limit of the work: the coverage of the shape has to be multiplied by that of the clip
    bool intersect(PDFRasterShape* shape, int clip) const;

    /// Rest of MAXIMUM_WORK. It is not positive, if the intersections have ended.
    qint64 getRemainingWork() const { return m_remainingWork; }

private:
    struct Node
    {
        QRect bounds;                   ///< Empty = nothing is visible
        bool hasShape = false;
        PDFRasterShape shape;           ///< Intersection of the simple clips
        int mask = -1;                  ///< The last mask, m_masks
    };

    struct Mask
    {
        int parent = -1;                ///< Another mask, by which this one is multiplied
        QRect bounds;
        std::vector<PDFRasterShape> shapes; ///< United by 1 - (1 - a)(1 - b): the glyphs of a text, or one shape
    };

    /// Computes the union of the shapes of a mask
    static PDFRasterFill getMaskCoverage(const Mask& mask, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace);

    std::vector<Node> m_nodes;
    std::vector<Mask> m_masks;
    mutable qint64 m_remainingWork = MAXIMUM_WORK;
};

}   // namespace pdf

#endif // PDFRASTERCOVERAGE_H
