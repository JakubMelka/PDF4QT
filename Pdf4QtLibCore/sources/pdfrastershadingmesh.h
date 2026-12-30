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

#ifndef PDFRASTERSHADINGMESH_H
#define PDFRASTERSHADINGMESH_H

#include "pdfglobal.h"
#include "pdfpattern.h"

#include <QPointF>
#include <QRect>
#include <QTransform>

#include <array>
#include <memory>
#include <vector>

namespace pdf
{

/// Limits of one shading against hostile documents. They are counted for the whole page before the drawing, never measured, so the result is the same
/// for every division into tiles.
struct PDFRasterShadingLimits
{
    /// Vertices, or patches of a mesh. What is behind them in the document is not painted.
    size_t vertexCount = size_t(1) << 21;
    size_t patchCount = size_t(1) << 20;

    /// Cells into which all the patches are divided on the page. Over it, all of them are divided less.
    qint64 cellCount = qint64(1) << 24;

    /// Pixels of the page in the boxes of all the triangles or patches. Over it, the lowest ones are not painted.
    qint64 pixelCount = qint64(1) << 31;

    /// Largest coordinate in pixels. A triangle or a patch with a larger one is not painted.
    PDFReal coordinate = 1.0e12;
};

/// A mesh of triangles or patches (shadings of types 4 to 7) prepared for one matrix and one page. It has only the triangles and patches of the document;
/// a patch is divided into small triangles, when a tile is drawn, and they are forgotten at once. Immutable, for more threads.
///
/// **What is computed for a pixel:**
///  - The color is that of the center of the pixel: of the last triangle or patch that contains it. A patch that folds over itself has there the point with the
///    largest v, then with the largest u (ISO 32000-2, 8.7.4.5.7). Where only the edge of the mesh touches the pixel, it is the point in the middle
///    of the touched samples.
///  - The shape is the part of 64 samples of the pixel that are inside of some triangle. An edge between two triangles is thus not visible with any alpha,
///    overlapping parts are not counted twice, and the outer edge of the mesh is smooth.
///
/// The samples are tested only in the pixels touched by an edge that has not the same number of triangles on both sides: the number of the triangles over
/// all points of another pixel is the same, so it is whole inside or outside.
///
/// **No gap and no overlap.** Is a point on the left or on the right side of an edge is computed from the two ends of the edge in a fixed order, so both
/// triangles with this edge get the same bits of the same number. A patch is a grid of 2^a x 2^b cells of two triangles. Its four outer curves are replaced
/// by polylines of 2^c parts; c and the points depend only on the curve, so they are the same in the neighboring patch. The vertices of the grid
/// between the points of the polyline lie on its lines, and the triangles there use the whole line as their edge.
///
/// **The distance from the true surface** is under 1/8 of a pixel, that of an outer curve under 1/32: the numbers a, b and c are the smallest ones for which the largest
/// possible distance of a point of a triangle from the point of the surface with the same u, v is small enough. It is bounded by the second differences of the
/// control points.
class PDFRasterShadingMesh
{
public:
    /// What is in the pixels of a tile
    struct Pixels
    {
        /// Values of \p items for a pixel that no triangle touches
        static constexpr int NOTHING = -1;

        QRect area;                     ///< Inside of the page
        QPointF offset;                 ///< The mesh is moved by it (PDFRasterSource::Rows::offset)
        int rowLength = 0;              ///< Distance of two rows
        int* items = nullptr;           ///< The triangle or the patch, whose color the pixel has
        float* u = nullptr;             ///< Its parameters: of a patch, or the weights of the second and of the third vertex of a triangle
        float* v = nullptr;
        quint64* samples = nullptr;     ///< Touched samples
        int* marks = nullptr;           ///< Working memory: pixels, whose samples have to be tested
        int* rows = nullptr;            ///< Working memory, two values for each row
    };

    /// \param data The mesh, the points are in the space of the shading
    /// \param toDevice From the space of the shading to the pixels of the page
    /// \param page The whole page
    /// \param tileSize Size of the tiles for which the triangles are sorted; the others are drawn too, only slower
    explicit PDFRasterShadingMesh(PDFShadingMeshData&& data, const QTransform& toDevice, const QRect& page, int tileSize, const PDFRasterShadingLimits& limits);

    /// Pixels of the page that can be touched
    const QRect& getBounds() const { return m_bounds; }

    /// Is it over the limits, so that something is not painted, or is divided less?
    bool isSimplified() const { return m_isSimplified; }

    /// Number of the triangles and of the blocks of 16 cells of the patches, which are drawn in the pixels of the page, for the limit of the work
    qint64 getWork(const QRect& bounds) const;

    /// Draws the mesh to the pixels. All of them are initialized.
    void draw(const Pixels& pixels) const;

    /// Number of the values of a color
    size_t getComponentCount() const { return m_data.componentCount; }

    /// Computes the color of a pixel
    void getColor(int item, float u, float v, float* color) const;

    /// Has the item one color?
    bool isConstant(int item) const { return m_items[size_t(item)].isConstant; }

private:
    friend class PDFRasterShadingMeshPainter;

    static constexpr size_t PATCH_POINT_COUNT = PDFShadingMeshData::PATCH_POINT_COUNT;

    /// Largest distance in pixels of the triangles from the surface with the outer curves, and of the polylines from the outer curves
    static constexpr PDFReal SURFACE_TOLERANCE = 3.0 / 32.0;
    static constexpr PDFReal CURVE_TOLERANCE = 1.0 / 32.0;

    /// Largest number of the divisions in one direction. The largest coordinates need less.
    static constexpr int MAXIMUM_LEVEL = 30;

    /// Numbers of the outer curves of a patch
    enum Side
    {
        SideBottom,     ///< v = 0
        SideTop,        ///< v = 1
        SideLeft,       ///< u = 0
        SideRight,      ///< u = 1
        SideCount
    };

    /// A triangle or a patch of the document
    struct Item
    {
        QRect bounds;               ///< Touched pixels of the page, empty = it is not drawn
        bool isConstant = false;
        quint8 levelU = 0;          ///< The grid has 2^levelU x 2^levelV cells
        quint8 levelV = 0;
        std::array<quint8, SideCount> sideLevels = { }; ///< The outer curves have 2^level parts
        quint8 outerEdges = 0;      ///< Triangle: a bit for each edge, whose two sides differ (from the first vertex to the second one, ...)
        int cellCount = 1;          ///< Patch: the cells on the page with the way to them
    };

    /// The number of an item that only touches a pixel, while a tile is drawn, and back
    static int getTouchingItem(int item) { return -2 - item; }

    std::array<QPointF, 3> getTriangle(size_t index) const
    {
        const uint32_t* vertices = m_data.triangles.data() + 3 * index;
        return { m_data.points[vertices[0]], m_data.points[vertices[1]], m_data.points[vertices[2]] };
    }

    /// Twice the area of a triangle, its sign is the orientation
    static PDFReal getArea(const QPointF& a, const QPointF& b, const QPointF& c) { return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x()); }

    const QPointF* getPatch(size_t index) const { return m_data.points.data() + index * PATCH_POINT_COUNT; }

    /// Returns the pixels of the page touched by the points
    QRect getTouchedPixels(const QPointF* points, size_t count, PDFReal maximumCoordinate);

    void computeLevels(size_t index);

    /// Finds the edges of the triangles that have not the same number of triangles on both sides
    void findOuterEdges();
    void limitCells(qint64 maximumCount);
    void limitPixels(qint64 maximumCount);
    void createBins();

    /// Calls the function for the items that can touch the area of the page, from the last one, until it returns false
    template<typename Function>
    void visitItems(const QRect& area, Function function) const;

    PDFShadingMeshData m_data;      ///< The points are in pixels
    QRect m_page;
    QRect m_bounds;
    int m_tileSize = 0;
    bool m_isSimplified = false;
    PDFReal m_margin = 1.0;         ///< Largest distance of a vertex of the grid from the control points of its part, with a reserve
    std::vector<Item> m_items;

    /// Items of the tiles of m_bounds: beginnings in m_binItems, the last bin has those that are in many tiles
    QRect m_binArea;
    std::vector<size_t> m_binOffsets;
    std::vector<int> m_binItems;
    std::vector<qint64> m_binWork;
};

}   // namespace pdf

#endif // PDFRASTERSHADINGMESH_H
