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

#ifndef PDFRASTERIMAGE_H
#define PDFRASTERIMAGE_H

#include "pdfglobal.h"
#include "pdfdecodedimage.h"
#include "pdfrasterdrawlist.h"

#include <QRect>
#include <QSize>
#include <QTransform>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

/// Pixels of an image, or of its mask, for one matrix (roadmap/transparency-renderer-speed.md, 5.7, Images). It is immutable, and a value of a
/// pixel depends only on the pixel, never on the area it is computed for.
///
///  - An image parallel to the axes of the device, also mirrored or turned by 90 degrees: the exact mean over the part of the pixel inside of
///    the image, in a direction in which it is enlarged the sample under the middle of the pixel, or the interpolation of two samples.
///  - Another matrix: an image to be reduced is divided into cells of the size of a pixel first, with the exact mean of each of them, and they
///    are interpolated in the middle of the pixel; the samples of an enlarged one are used in place of the cells.
class PDFRasterImageSampler
{
public:
    /// Smallest shift of a corner of the image in pixels, by which it is not parallel to the axes
    static constexpr double PARALLEL_TOLERANCE = 1.0 / 1024.0;

    enum class Direction
    {
        Rows,       ///< The rows of the image are rows of the device
        Columns,    ///< The rows of the image are columns of the device
        Other
    };

    static Direction getDirection(const QTransform& toDevice);

    /// Has the matrix (from the unit square of the image to the device) only finite numbers and an inverse?
    static bool isInvertible(const QTransform& toDevice);

    /// \param toDevice From the unit square to the device, an invertible matrix
    /// \param size Size of the image in samples
    /// \param isSmooth Interpolation of an enlarged image
    explicit PDFRasterImageSampler(const QTransform& toDevice, QSize size, bool isSmooth);

    /// Numbers read for a pixel, at least one for each component
    double getReadCount() const { return std::max(m_x.reduction / m_plane->getScaleX(), 1.0) * std::max(m_y.reduction / m_plane->getScaleY(), 1.0) * m_plane->getComponentCount(); }

    /// Samples of the image in a pixel, for the choice of a level
    double getReductionX() const { return m_x.reduction; }
    double getReductionY() const { return m_y.reduction; }

    /// \param plane The image or its level for the reductions
    void setPlane(PDFDecodedImagePlanePointer plane);

    const PDFDecodedImagePlanePointer& getPlane() const { return m_plane; }

    /// Is every pixel one sample?
    bool isNearest() const { return m_x.mode == PDFImageAxis::Mode::Nearest && m_y.mode == PDFImageAxis::Mode::Nearest; }

    /// Computes the pixels of the area, rounded to 16 bits.
    /// \param area The first pixels and the number of the rows
    /// \param count Pixels of a row, a multiple of 16; the rows are one after another
    /// \param targets Planes of the values
    /// \param weights Plane of the weights of a weighted image; nullptr = they are not used, which is right only for the nearest samples
    /// \param memory Memory with at least getMemorySize free bytes
    /// \param offset The image is moved by this vector (PDFRasterSource::Rows::offset)
    void getPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory, const QPointF& offset = QPointF()) const;

    /// Working memory for a tile in bytes
    qint64 getMemorySize(int tileSize) const;

private:
    /// Position in the image in samples: origin + stepX * x + stepY * y for the point [x, y] of the device
    struct Axis
    {
        double origin = 0.0;
        double stepX = 0.0;
        double stepY = 0.0;
        double reduction = 0.0;
        PDFImageAxis::Mode mode = PDFImageAxis::Mode::Nearest;

        // For another matrix than a parallel one
        int cellCount = 0;
        double cellSize = 1.0;      ///< In the samples of the plane
        double scale = 1.0;         ///< From the samples of the image to the cells
    };

    /// Cells used by an area
    struct Range
    {
        int begin = 0;
        int count = 0;
    };

    static void initializeCells(Axis& axis, double extent, int sampleCount, int planeScale);
    static Range getCellRange(const Axis& axis, const QRect& area);
    static qint64 getMaximumCellCount(const Axis& axis, int tileSize);
    static PDFImageAxis createPixelAxis(const Axis& axis, double extent, int planeScale);
    static PDFImageAxis createCellAxis(const Axis& axis, double extent);

    /// The axis of the moved image
    static Axis getMoved(const Axis& axis, const QPointF& offset);

    void getRowPixels(const Axis& axisX, const Axis& axisY, const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;
    void getColumnPixels(const Axis& axisX, const Axis& axisY, const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;
    void getOtherPixels(const Axis& axisX, const Axis& axisY, const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;

    Direction m_direction;
    Axis m_x;       ///< Columns of the image
    Axis m_y;       ///< Rows of the image
    PDFDecodedImagePlanePointer m_plane;
};

/// Conversion of the colors of images. An image of a space with one component (a profile of gray, CalGray, a Separation) has after its reduction only the
/// 65,536 values of PDFDecodedImagePlane::finishRow, and the color management needs a hundred times more time for a color than the rest of the drawing for a
/// pixel. So the tints of each value are computed only once, when a pixel needs them, and kept for all the tiles, threads and images with the same
/// conversion. They are the same numbers as without it. It is prepared by one thread before the drawing.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterImageColors
{
public:
    /// \param space Space of the samples
    /// \param group Group with the image
    /// \param mode Conversion of the image
    /// \param offset The color of a value is offset + value * factor. Used only for a space with one component.
    /// \param factor Factor
    explicit PDFRasterImageColors(const PDFColorSpacePointer& space, const PDFRasterGroupColorsPointer& group, PDFRasterConversionMode mode, float offset, float factor);

    /// Are two spaces the same, with all their colors? PDFAbstractColorSpace::equals does not compare the functions of the tints.
    static bool isSameSpace(const PDFAbstractColorSpace* first, const PDFAbstractColorSpace* second);

    /// The common object of the equal conversions
    static std::shared_ptr<PDFRasterImageColors> create(PDFRasterPreparation& preparation, const PDFColorSpacePointer& space, const PDFRasterGroupColorsPointer& group, PDFRasterConversionMode mode, float offset, float factor);

    /// Has it the same results as this one?
    bool isEqual(const PDFColorSpacePointer& space, const PDFRasterGroupColorsPointer& group, PDFRasterConversionMode mode, float offset, float factor) const;

    const PDFRasterObjectColorConversion& getConversion() const { return m_conversion; }

    /// Pixels to be drawn by the conversion
    void addPixels(qint64 count) { m_pixelCount += count; }

    /// Creates the table for the tints, if it is useful for the pixels added until now and if there is memory for it
    void createTable(PDFRasterPreparation& preparation);

    bool hasTable() const { return m_table != nullptr; }

    /// Converts values by the table
    /// \param values Numbers i / 65535 as PDFDecodedImagePlane::finishRow gives them, before the offset and the factor
    /// \param planes As in PDFRasterObjectColorConversion::convert
    /// \param count Number of the values, a multiple of 16
    /// \param memory Memory with at least getMemorySize free bytes
    void convert(const float* values, float* const* planes, int count, PDFGraphicsKernelMemory& memory) const;

    /// Working memory of \p convert, or of the conversion without the table
    qint64 getMemorySize(int count) const;

private:
    static constexpr int VALUE_COUNT = 65536;

    /// Fewer pixels are faster without the table, which has to be cleared. They are those of four tiles.
    static constexpr qint64 MINIMUM_PIXEL_COUNT = 65536;

    /// Can be the tints kept?
    bool isPossible() const { return m_conversion.getSourceCount() == 1 && m_conversion.isPainted() && !m_conversion.isDirect(); }

    /// Computes the tints of the values
    void computeValues(const int* values, int count, PDFGraphicsKernelMemory& memory) const;

    PDFColorSpacePointer m_space;
    PDFRasterGroupColorsPointer m_group;
    PDFRasterConversionMode m_mode;
    PDFRasterObjectColorConversion m_conversion;
    float m_offset = 0.0f;
    float m_factor = 1.0f;
    qint64 m_pixelCount = 0;
    std::vector<int> m_planes;                  ///< The painted planes

    /// The bits of the tints of each value for all the planes, increased by one; 0 = not computed yet. The first plane is written as the last one. More threads
    /// can compute the same value at once, they write the same numbers.
    std::unique_ptr<std::atomic<quint32>[]> m_table;
};

/// Images beside each other, for example the strips of a scan, painted one after another. Areas thinner than a pixel cannot be painted one by one:
/// more of them are in one pixel, and their coverages do not add up in the compositing, so stripes would be visible. They are painted as one object
/// with one source, in which a pixel is the sum of the parts of the images in it: the shape by their areas, the opacity by the shape, the color by
/// both. The images can have any masks and opacities.
///
/// The images have to fill a rectangle: it is divided into bands one above another (or side by side), and each band into images side by side (or one
/// above another). So the object is one image to the others: the pixels with their middle inside of its rounded box are complete, those outside of it
/// are not painted. With a gap or a notch in it, an opaque pixel at a side in it would be only partly painted, also when another object fills the rest.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterImageStrips
{
public:
    PDFRasterImageStrips() = default;

    /// Adds the area of the next image. An empty one (cut away by its clip) is only counted.
    /// \returns false, if the images cannot fill a rectangle with it; then it is not added
    bool add(const QRectF& area);

    /// Number of the first images that fill a rectangle. The next ones begin a band that is not finished.
    size_t getCompleteCount() const { return std::max(m_rows.completeCount, m_columns.completeCount); }

    /// Has the area no middle of a pixel in some direction?
    static bool isThin(const QRectF& area);

    /// Is it so at some place, when the area is moved? That does not depend on the place.
    static bool isThinSomewhere(const QRectF& area);

    /// Can the images be one object? Only the masks, the alpha and the intent can be different, the clip is not compared.
    static bool isEqual(const PDFRasterItem& first, const PDFRasterItem& second, const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings);

    /// The area of all of them. Its rounded sides are those of one image. A side is exact, if the rounding would hide a whole area.
    /// Known limit: only a part of an area at the side can be hidden. A line of 0.4 px at a photograph, 0.3 px of it in the pixel that is not painted,
    /// has only the other 0.1 px.
    static PDFRasterImageArea createArea(const std::vector<PDFRasterSourceFactory::Strip>& strips);

private:
    using Sides = std::pair<double, double>;

    /// The images by bands. The bands follow in one direction, the images of a band in the other one, both to any side.
    struct Bands
    {
        bool isPossible = true;
        bool isEmpty = true;
        bool isFirstBand = true;
        Sides all;                  ///< Across the bands: of all of them
        Sides length;               ///< Along a band: the length of the first band, which all of them have
        Sides band;                 ///< Along the band: of the present band
        Sides bandSides;            ///< Across the band: the sides of the present band
        size_t completeCount = 0;
    };

    /// \param across Sides in the direction in which the bands follow
    /// \param along Sides in the direction of a band
    bool add(Bands& bands, const Sides& across, const Sides& along) const;

    Bands m_rows;
    Bands m_columns;
    size_t m_count = 0;
};

/// Images and stencil masks of the tile renderer (roadmap/transparency-renderer-speed.md, 5.7, Images)
class PDF4QTLIBCORESHARED_EXPORT PDFRasterImageFactory
{
public:
    PDFRasterImageFactory() = delete;

    /// Creates the source of the colors, of the shape and of the opacity of an image. The source of a stencil mask has only the shape, the
    /// colors are those of its paint. The matrix has an inverse, for another one the area by createShape is empty.
    /// \returns nullptr for an operation that was canceled
    static std::shared_ptr<const PDFRasterSource> createSource(const PDFRasterSourceFactory::Request& request);

    /// Creates the area of an image. The sides parallel to the axes are rounded to whole pixels: only a pixel whose middle is inside is painted
    /// (10.7.4), so the strips of a scan have no pale line between them, and no pixel belongs to two of them. The sides of a clip, which is a
    /// rectangle, are rounded in the same way, because the strips are often clipped by their own outlines. PDFPainterClip::drawImage does the
    /// same in the normal view. An image thinner than a pixel with no middle of a pixel inside does not disappear, it has its exact area; images
    /// beside each other are painted together then, if they can be one object (PDFRasterImageStrips). It is decided from the matrix, so it does not
    /// depend on the tiles.
    /// \param toDevice From the unit square to the device
    /// \param page The whole picture
    /// \param clips Clips
    /// \param clip Clip of the image; 0, if it is a part of the shape already
    static PDFRasterShape createShape(const QTransform& toDevice, const QRect& page, const PDFRasterClips& clips, int& clip);

    /// The area of one image parallel to the axes, which is rounded at the place of the drawing
    static PDFRasterImageArea createArea(const QRectF& box);

    /// The painted part of the area moved by the vector: with rounded sides, cut by the box of the cell. In a pixel at the side of the cell the middle of its
    /// part inside of the box decides, and the rest of the pixel belongs to the next cell.
    static QRectF getPaintedArea(const PDFRasterImageArea& area, const QPointF& offset);

    /// The area of an image parallel to the axes, else nothing
    static std::optional<QRectF> getParallelBox(const QTransform& toDevice);

    /// The area of an image without the rounding
    static PDFRasterShape createExactShape(const QTransform& toDevice, const QRect& page);
};

}   // namespace pdf

#endif // PDFRASTERIMAGE_H
