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
#include <functional>
#include <memory>
#include <optional>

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
    void getPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;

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
    PDFImageAxis createPixelAxis(const Axis& axis, double extent, int planeScale) const;
    static PDFImageAxis createCellAxis(const Axis& axis, double extent);

    void getRowPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;
    void getColumnPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;
    void getOtherPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;

    Direction m_direction;
    Axis m_x;       ///< Columns of the image
    Axis m_y;       ///< Rows of the image
    PDFDecodedImagePlanePointer m_plane;
};

/// Images beside each other, for example the strips of a scan, painted one after another. Areas thinner than a pixel cannot be painted one by one:
/// more of them are in one pixel, and their coverages do not add up in the compositing, so stripes would be visible. They are painted as one object
/// with one source, in which a pixel is the sum of the parts of the images in it: the shape by their areas, the opacity by the shape, the color by
/// both. The images can have any masks, opacities, clips, sizes and gaps between them, only their areas must not overlap.
///
/// To the others the object is one image: the pixels with their middle inside of its box are complete, those outside of it are not painted
/// (getRoundedBox). So nothing opaque has a transparent side, whatever is painted beside it. For the same reason an image that has a pixel at least in
/// both directions looks as if it was alone: a pixel with its middle is complete, and outside of it only the thin images are painted.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterImageStrips
{
public:
    PDFRasterImageStrips() = default;

    /// Adds the area of the next image. An empty one is ignored.
    /// \returns false, if it is not beside the previous ones: it overlaps one of them, or it is a pixel or more away; then it is not added
    bool add(const QRectF& area);

    /// Is there an area without the middle of a pixel in some direction?
    bool hasThinArea() const { return m_hasThinArea; }

    /// Can the images be one object? Only the masks, the alpha and the intent can be different, the clip is not compared.
    static bool isEqual(const PDFRasterItem& first, const PDFRasterItem& second, const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings);

    /// The box of all the areas with rounded sides, as that of one image. A side is exact, if the rounding would hide a whole area.
    static QRectF getRoundedBox(const std::vector<PDFRasterSourceFactory::Strip>& strips);

private:
    /// The images by bands, which are one above another (or side by side). In a band they are side by side (or one above another). So an image has
    /// to be compared only with the whole band and with the whole area of the previous ones.
    struct Bands
    {
        bool isPossible = true;
        QRectF previous;    ///< Area of the finished bands
        QRectF band;
    };

    static bool add(Bands& bands, const QRectF& area, bool isRow);

    Bands m_rows;
    Bands m_columns;
    bool m_isEmpty = true;
    bool m_hasThinArea = false;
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

    /// The area of an image parallel to the axes, else nothing
    static std::optional<QRectF> getParallelBox(const QTransform& toDevice);

    /// The area of an image without the rounding
    static PDFRasterShape createExactShape(const QTransform& toDevice, const QRect& page);
};

}   // namespace pdf

#endif // PDFRASTERIMAGE_H
