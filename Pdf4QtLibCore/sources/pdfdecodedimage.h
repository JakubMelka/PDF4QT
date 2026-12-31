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

#ifndef PDFDECODEDIMAGE_H
#define PDFDECODEDIMAGE_H

#include "pdfglobal.h"
#include "pdfcolorspaces.h"

#include <QByteArray>
#include <QMutex>
#include <QSize>

#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFGraphicsKernelMemory;
class PDFImage;
class PDFOperationControl;

/// Samples of an image that make the pixels of a row, or the rows that make the rows of a picture. The value of the pixel i is
///
///     first[i] * s[0] + inner[i] * (s[1] + ... + s[n]) + beforeLast[i] * s[n + 1] + last[i] * s[n + 2],
///
/// where n = innerCount[i] and s begins at the sample start[i]. The sum of the weights is 1. Samples with the weight 0 can be behind the end.
struct PDFImageFilter
{
    int* start = nullptr;
    int* innerCount = nullptr;
    float* first = nullptr;
    float* inner = nullptr;
    float* beforeLast = nullptr;
    float* last = nullptr;

    int count = 0;              ///< Number of the pixels, a multiple of 16
    int begin = 0;              ///< The first used sample
    int end = 0;                ///< Behind the last used sample
    int maximumInnerCount = 0;
    bool isNearest = false;     ///< Every pixel is one sample, start[i]
};

/// One axis of an image and the pixels on it: the pixel p covers the samples from origin + step * p to origin + step * (p + 1). The numbers of
/// the pixels are those of the whole picture, so what a pixel gets does not depend on the drawn part.
class PDF4QTLIBCORESHARED_EXPORT PDFImageAxis
{
public:
    enum class Mode
    {
        Nearest,    ///< The sample under the middle of the pixel
        Smooth,     ///< Interpolation of two samples in the middle of the pixel
        Mean        ///< Mean of the samples over the part of the pixel inside of the image, each by its part in the pixel
    };

    /// \param origin Position of the side of the pixel 0
    /// \param step Samples in a pixel, negative for a mirrored image
    /// \param extent Size of the image in samples; the last sample of a level can be only partly inside
    /// \param mode Mode
    explicit PDFImageAxis(double origin, double step, double extent, Mode mode) : m_origin(origin), m_step(step), m_extent(extent), m_mode(mode) { }

    /// Samples in a pixel, from which the mean is computed. An image, whose samples have the size of the pixels, stays sharp at every position.
    static constexpr double MINIMUM_REDUCTION = 1.0 + 1e-6;

    /// The middle of a pixel nearer to the side of two samples than this one is at the side, it belongs to the next one. The cells of a pattern are at
    /// rounded places, and such pixels must not be different in them.
    static constexpr double SIDE_TOLERANCE = 2e-6;

    /// The mean for a reduction, else the nearest sample or the interpolation
    static Mode getMode(double step, bool isSmooth);

    Mode getMode() const { return m_mode; }
    double getStep() const { return m_step; }

    /// Largest number of samples used by \p pixelCount pixels
    qint64 getMaximumSampleCount(int pixelCount) const;

    /// Memory of a filter in bytes
    static qint64 getFilterMemorySize(int pixelCount);

    /// Creates the filter for \p count pixels (a multiple of 16) from the pixel \p first. A pixel out of the image gets the nearest sample.
    PDFImageFilter createFilter(int first, int count, PDFGraphicsKernelMemory& memory) const;

    /// Changes the filter to that for the pixels from \p first
    void updateFilter(PDFImageFilter& filter, int first) const;

private:
    double m_origin;
    double m_step;
    double m_extent;
    Mode m_mode;
};

/// Samples of an image or of a mask in one resolution, immutable, for more threads. The samples stay in their original depth. A reduced
/// one (a level) has 16 bits; the first level of an image of 1 bit has the numbers of its samples 1, exactly.
class PDF4QTLIBCORESHARED_EXPORT PDFDecodedImagePlane
{
public:
    PDFDecodedImagePlane(const PDFDecodedImagePlane&) = delete;
    PDFDecodedImagePlane& operator=(const PDFDecodedImagePlane&) = delete;

    /// Number of the columns and rows of the samples
    int getColumnCount() const { return m_columnCount; }
    int getRowCount() const { return m_rowCount; }

    /// Size in samples. The last column and the last row of a level can be only partly inside, then it is not an integer.
    double getWidth() const { return double(m_width) / m_scaleX; }
    double getHeight() const { return double(m_height) / m_scaleY; }

    /// Number of the samples of the image in one sample of this plane in each direction, 1 for the image itself
    int getScaleX() const { return m_scaleX; }
    int getScaleY() const { return m_scaleY; }

    /// Number of the values of a pixel: the components of the image, or of the base space of an Indexed one
    int getComponentCount() const { return m_componentCount; }

    /// Is it an image of 1 bit, or a level of it?
    bool isBitonal() const { return m_isBitonal; }

    /// Do the samples have different weights (the alpha of an image with a mask)?
    bool isWeighted() const { return m_weights || !m_colorKey.empty(); }

    /// The samples of the pixels of a row, prepared for all the rows of a drawn part together
    struct Columns
    {
        /// Rows of the mask and their weights
        struct MaskRow
        {
            int start = 0;
            int innerCount = 0;
            std::array<float, 4> weights = { };

            bool operator==(const MaskRow&) const = default;
        };

        PDFImageFilter filter;
        const int* indices = nullptr;       ///< Of the first number of each pixel in the used samples
        int readCount = 0;                  ///< Number of the used samples, a multiple of 16

        // A weighted plane: the samples of the mask for the used samples, and the last computed row of the weights
        PDFImageFilter maskFilter;
        const int* maskIndices = nullptr;
        PDFImageFilter maskRows;
        int maskFirstRow = 0;
        MaskRow maskRow;
        int weightRow = -1;                 ///< Row of the samples, to which the weights belong
        const int* weightIndices = nullptr; ///< Of each pixel in the weights
        float* weights = nullptr;
        float* factors = nullptr;           ///< The weight for each number of the samples, only if they are not equal
        std::optional<float> equalWeight;   ///< 0 or 1, if all the used samples of the row have it: large parts of masks are transparent or opaque
    };

    /// Prepares the columns for the pixels of a row
    /// \param axis The pixels in the columns of this plane
    /// \param first The first pixel
    /// \param count Number of the pixels, a multiple of 16
    /// \param memory Memory with at least PDFImageAxis::getFilterMemorySize and getColumnsMemorySize free bytes
    Columns createColumns(const PDFImageAxis& axis, int first, int count, PDFGraphicsKernelMemory& memory) const;

    /// Computes a row of pixels. The values are fractions of the largest sample, before /Decode; those of a mask are after it.
    /// \param columns The pixels of the row
    /// \param y Rows of samples of the rows of pixels
    /// \param row The row in \p y
    /// \param targets Rows of the values; those of a weighted plane are multiplied by their weight
    /// \param weights Row of the weights, used only for a weighted plane; nullptr = all the samples have the same weight
    /// \param memory Memory with at least getRowMemorySize free bytes
    void getRow(Columns& columns, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;

    /// Divides the values by their weights (nullptr = 1) and rounds the values and the weights to 16 bits, as the samples of a level are. The
    /// mean of equal samples is then the same number for every pixel.
    static void finishRow(float* const* targets, int targetCount, float* weights, int count, PDFGraphicsKernelMemory& memory);

    /// Memory of \p getRow and \p finishRow in bytes
    /// \param sampleCount Samples used by a row, at most (PDFImageAxis::getMaximumSampleCount)
    /// \param pixelCount Pixels of a row
    qint64 getRowMemorySize(qint64 sampleCount, int pixelCount) const;

    /// Memory of \p createColumns in bytes besides the filter of the pixels, with the same parameters
    qint64 getColumnsMemorySize(qint64 sampleCount, int pixelCount) const;

    /// Size of the samples of this plane in bytes
    qint64 getDataSize() const;

private:
    friend class PDFDecodedImage;

    PDFDecodedImagePlane() = default;

    /// How the samples are stored: components by pixels, by rows from the top
    enum class Format
    {
        Bytes,
        Shorts,     ///< Numbers of the processor
        Packed      ///< As in PDF: any number of bits, the highest ones first
    };

    /// Samples prepared for the kernels, in one of both
    struct SampleRow
    {
        const unsigned char* bytes = nullptr;
        const unsigned short* shorts = nullptr;
    };

    /// Numbers of a pixel in a row for the kernels: the samples, or the colors of an Indexed image
    int getStoredCount() const { return m_table.empty() ? m_sampleCount : m_componentCount; }

    /// Prepares the used samples of a row, with FILTER_MARGIN pixels and up to a multiple of 16 of them
    /// \param isRaw The samples of an Indexed image, not their colors
    SampleRow getSampleRow(int row, int begin, int end, bool isRaw, PDFGraphicsKernelMemory& memory) const;
    unsigned int getPackedSample(const unsigned char* data, qint64 index) const;

    /// The samples of a mask in the samples of a plane with another size
    static PDFImageAxis createWeightAxis(double maskSize, double size);

    /// Computes the row of the weights of the samples: the color key, or the mask in the resolution of this plane
    void updateWeights(Columns& columns, int row, PDFGraphicsKernelMemory& memory) const;

    /// The values of getRow as fractions of the stored numbers: without /Decode of a mask and without the colors m_ends
    void getStoredRow(Columns& columns, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;
    void getNearestRow(const Columns& columns, int sampleRow, float* const* targets, PDFGraphicsKernelMemory& memory) const;
    void getMeanRow(Columns& columns, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const;

    int m_width = 0;                    ///< Size of the image (not reduced)
    int m_height = 0;
    int m_scaleX = 1;
    int m_scaleY = 1;
    int m_columnCount = 0;
    int m_rowCount = 0;
    int m_componentCount = 0;           ///< Of the values
    int m_sampleCount = 0;              ///< Samples of a pixel, 1 for an Indexed image
    int m_bitsPerSample = 0;
    Format m_format = Format::Bytes;
    float m_factor = 1.0f;              ///< From the stored numbers to the fractions
    bool m_isBitonal = false;
    qint64 m_stride = 0;                ///< Bytes of a row
    QByteArray m_data;                  ///< Shared with the image, or the samples of a level

    std::vector<unsigned short> m_limited;  ///< For each component and each its sample: the part of /Decode limited to the range, with 16 bits
    std::vector<unsigned char> m_table;     ///< Colors of the samples of an Indexed image, if they are not in m_ends
    std::vector<float> m_ends;              ///< Indexed image of 1 bit: the values for 0 and for 1
    std::vector<unsigned int> m_colorKey;   ///< Minimum and maximum for each sample of a pixel
    std::shared_ptr<const PDFDecodedImagePlane> m_weights;  ///< The mask, it can have another resolution

    float m_decodeOffset = 0.0f;        ///< /Decode of a mask
    float m_decodeFactor = 1.0f;
};

using PDFDecodedImagePlanePointer = std::shared_ptr<const PDFDecodedImagePlane>;

/// Decoded image of a document with its mask, immutable: the samples as they are in the document (depth, color space, resolution of the
/// mask), and their reduced versions, which are created at the first need. It is independent of every renderer. All who draw the image
/// share one object, so a change of the zoom decodes nothing; more threads can use it at once.
///
/// What is drawn is reduced from the samples first. Then /Decode is applied (it is linear), the matte color is removed and the color is
/// converted, only for the drawn pixels. The colors of an Indexed image are those of its base space. A /Decode out of the range of a
/// component is limited for each sample (8.9.5.2), before the reduction.
///
/// **Levels.** For a large reduction the mean over a pixel is computed from a reduced image: a sample of a level is the mean of 4 x 4 samples of
/// the previous level (of 8 x 8 samples of an image of 1 bit), so the cost of a pixel does not depend on the size of the image. A sample of
/// a level cut by the side of a pixel is divided by its area. For r samples of the level in a pixel, the error is at most 1 / (2 r) of the
/// difference of the colors for each axis. An image reduced much more in one direction has levels reduced only in this direction; there can
/// be many of them for one image, so only the last ones are kept.
class PDF4QTLIBCORESHARED_EXPORT PDFDecodedImage
{
public:
    enum class MaskType
    {
        None,
        Stencil,    ///< The image has no colors, it is a mask painted by a color (/ImageMask, 8.9.6.2)
        Explicit,   ///< /Mask with an image, the shape (8.9.6.3)
        ColorKey,   ///< /Mask with ranges of the samples, the shape (8.9.6.4)
        Soft        ///< /SMask, /SMaskInData: the shape or the opacity by AIS (11.6.5.2)
    };

    /// Shares the samples of the image, nothing is copied. Throws PDFException, if the samples do not agree with the color space.
    /// \param image Image
    /// \param maximumLevelMemory Bytes for the levels of a mask that is much more detailed than the image: they are the weights of its colors
    explicit PDFDecodedImage(const PDFImage& image, qint64 maximumLevelMemory = std::numeric_limits<qint64>::max());
    ~PDFDecodedImage();

    PDFDecodedImage(const PDFDecodedImage&) = delete;
    PDFDecodedImage& operator=(const PDFDecodedImage&) = delete;

    MaskType getMaskType() const { return m_maskType; }
    bool isStencilMask() const { return m_maskType == MaskType::Stencil; }

    /// Samples as they are in the document, with their size, depth, /Decode and color key; the image and its mask with the matte color
    const PDFImageData& getImageData() const { return m_imageData; }
    const PDFImageData& getMaskData() const { return m_maskData; }

    /// Color space of the image, null for a stencil mask
    const PDFColorSpacePointer& getColorSpace() const { return m_colorSpace; }

    /// Color space of the values of PDFDecodedImagePlane: the base space of an Indexed image, else that of the image
    const PDFColorSpacePointer& getSampleColorSpace() const { return m_sampleColorSpace; }

    /// /Decode of the values, limited to the range: the numbers for the smallest and the largest sample of each component of the space of the samples
    const std::vector<float>& getDecode() const { return m_decode; }

    /// Matte color, components of the space of the samples; empty, if the colors are not blended with it. Such an image is not weighted by
    /// its mask: m + (c - m) / a for the means c of the colors and a of the mask is the weighted mean of the colors without the matte color.
    const std::vector<float>& getMatte() const { return m_matte; }

    /// Is there a matte color with another number of components? It is not used.
    bool isMatteInvalid() const { return m_isMatteInvalid; }

    RenderingIntent getRenderingIntent() const { return m_renderingIntent; }

    /// /Interpolate of the image and of its mask
    bool isInterpolated() const { return m_isInterpolated; }
    bool isMaskInterpolated() const { return m_isMaskInterpolated; }

    /// So many samples in a pixel use a level: of an image of 1 bit, of the others and of the levels. The samples of 1 bit are quick: a scan of
    /// A4 with 600 DPI and without a level needs 4 ms for 32 samples in a pixel, less than for 8. With 16 a halftone screen has an error up to
    /// 24 / 255 (cells of 8 x 8 samples) or 22 / 255 (4 x 4), a visible pattern; from 32 it is at most 8 / 255.
    static constexpr double BITONAL_LEVEL_REDUCTION = 32.0;
    static constexpr double LEVEL_REDUCTION = 8.0;

    /// Kept levels with different reductions in both directions, for the colors and for the mask
    static constexpr size_t MAXIMUM_STRETCHED_LEVELS = 2;

    /// What the creation of the missing levels needs
    struct LevelCost
    {
        qint64 work = 0;        ///< Read samples, about a nanosecond for each
        qint64 memory = 0;      ///< Bytes
    };

    LevelCost getColorsCost(double reductionX, double reductionY) const { return getCost(m_colorPart, reductionX, reductionY); }
    LevelCost getMaskCost(double reductionX, double reductionY) const { return getCost(m_maskPart, reductionX, reductionY); }

    /// Colors for a picture with these numbers of samples in a pixel (of the whole picture, never of its part). A missing level is created;
    /// other threads that need it wait. Null for a stencil mask and for a canceled operation.
    PDFDecodedImagePlanePointer getColors(double reductionX, double reductionY, const PDFOperationControl* operationControl = nullptr) const;

    /// The same for the mask. The values are its alpha, also of a stencil mask. Null, if there is no mask with samples of its own.
    /// \param reductionX Samples of the mask in a pixel
    /// \param reductionY Samples of the mask in a pixel
    /// \param operationControl Operation control
    PDFDecodedImagePlanePointer getMask(double reductionX, double reductionY, const PDFOperationControl* operationControl = nullptr) const;

    /// Size of all the samples in bytes, with the levels that are kept and those that are still used
    qint64 getMemorySize() const;

private:
    struct Part
    {
        PDFDecodedImagePlanePointer image;                  ///< Not reduced
        std::vector<PDFDecodedImagePlanePointer> levels;    ///< The last used one of those with different scales is the last of them
        std::vector<std::weak_ptr<const PDFDecodedImagePlane>> released;    ///< Not kept, but they can be used by a picture
    };

    /// Reductions of a level
    struct Scales
    {
        int x = 1;
        int y = 1;

        bool operator==(const Scales&) const = default;
    };

    static std::shared_ptr<PDFDecodedImagePlane> createPlane(const PDFImageData& data);
    static std::shared_ptr<PDFDecodedImagePlane> createMask(const PDFImageData& data, bool isStencil);
    void createColors(qint64 maximumLevelMemory);

    PDFDecodedImagePlanePointer getPlane(Part& part, double reductionX, double reductionY, const PDFOperationControl* operationControl) const;
    LevelCost getCost(const Part& part, double reductionX, double reductionY) const;
    static Scales getScales(const Part& part, double reductionX, double reductionY);

    /// The level, from which a level is created
    static Scales getParentScales(const Part& part, const Scales& scales);
    static bool isLevel(const PDFDecodedImagePlane& plane, const Scales& scales) { return plane.m_scaleX == scales.x && plane.m_scaleY == scales.y; }
    static PDFDecodedImagePlanePointer getLevel(Part& part, const Scales& scales, const PDFOperationControl* operationControl);

    /// Limits /Decode to the ranges of the components
    static void limitDecode(PDFDecodedImagePlane& plane, std::vector<PDFReal>& decode, const std::vector<std::pair<PDFReal, PDFReal>>& ranges);
    static std::shared_ptr<PDFDecodedImagePlane> createLevelPlane(const PDFDecodedImagePlane& source, int stepX, int stepY, int sampleCount, bool isCount);
    static PDFDecodedImagePlanePointer createLevel(const PDFDecodedImagePlane& source, int stepX, int stepY, const PDFOperationControl* operationControl);

    /// Fills the level with the numbers of the samples 1 in cells of 8 x 8 samples
    /// \returns false, if it was canceled
    static bool fillBitCounts(const PDFDecodedImagePlane& source, PDFDecodedImagePlane& level, const PDFOperationControl* operationControl);

    static constexpr int CONTROL_PERIOD = 64;   ///< Rows of a level between two questions for the cancellation
    static constexpr int LEVEL_STEP = 4;
    static constexpr int BITONAL_STEP = 8;
    static constexpr int MAXIMUM_SCALE = 1 << 28;

    MaskType m_maskType = MaskType::None;
    PDFColorSpacePointer m_colorSpace;
    PDFColorSpacePointer m_sampleColorSpace;
    std::vector<float> m_decode;
    std::vector<float> m_matte;
    bool m_isMatteInvalid = false;
    RenderingIntent m_renderingIntent = RenderingIntent::RelativeColorimetric;
    bool m_isInterpolated = false;
    bool m_isMaskInterpolated = false;
    PDFImageData m_imageData;
    PDFImageData m_maskData;

    mutable QMutex m_mutex;     ///< Of the levels
    mutable Part m_colorPart;
    mutable Part m_maskPart;
};

using PDFDecodedImagePointer = std::shared_ptr<const PDFDecodedImage>;

}   // namespace pdf

#endif // PDFDECODEDIMAGE_H
