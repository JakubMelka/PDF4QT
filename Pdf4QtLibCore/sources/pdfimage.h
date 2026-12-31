// pdfimage.h | Pdf4QtLibCore/sources/pdfimage.h | rev 1.8.0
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

#ifndef PDFIMAGE_H
#define PDFIMAGE_H

#include "pdfobject.h"
#include "pdfcolorspaces.h"
#include "pdfoperationcontrol.h"

#include <QByteArray>
#include <QSize>

#include <array>
#include <atomic>
#include <memory>

class QByteArray;

namespace pdf
{
class PDFStream;
class PDFDocument;
class PDFObjectStorage;
class PDFRenderErrorReporter;

/// An opt-in request for a temporary display image. It accompanies one
/// rendering pass, never the final page, a print or an exported image.
class PDF4QTLIBCORESHARED_EXPORT PDFImagePreview final : public PDFOperationControl
{
public:
    explicit PDFImagePreview(const PDFOperationControl* control, int minimumEdge) :
        m_control(control), m_minimumEdge(qMax(1, minimumEdge)) { }

    bool isOperationCanceled() const override { return PDFOperationControl::isOperationCanceled(m_control); }
    bool wasReduced() const { return m_reduced.load(std::memory_order_relaxed); }

private:
    friend class PDFImage;
    const PDFOperationControl* m_control;
    const int m_minimumEdge;
    mutable std::atomic_bool m_reduced = false;
};

/// Alternate image object. Defines alternate image, which
/// can be shown in some circumstances instead of main image.
class PDFAlternateImage
{
public:
    explicit inline PDFAlternateImage() = default;

    /// Parses alternate image dictionary object.
    /// \param storage Object storage
    /// \param object Alternate image object
    static PDFAlternateImage parse(const PDFObjectStorage* storage, PDFObject object);

    PDFObjectReference getImage() const { return m_image; }
    PDFObjectReference getOc() const { return m_oc; }
    bool isDefaultForPrinting() const { return m_defaultForPrinting; }

private:
    PDFObjectReference m_image;
    PDFObjectReference m_oc;
    bool m_defaultForPrinting = false;
};

class PDF4QTLIBCORESHARED_EXPORT PDFImage
{
public:
    PDFImage() = default;

    /// Creates image from the content and the dictionary. If image can't be created, then exception is thrown.
    /// \param document Document
    /// \param stream Stream with image
    /// \param colorSpace Color space of the image
    /// \param isSoftMask Is it a soft mask image?
    /// \param renderingIntent Default rendering intent of the image
    /// \param errorReporter Error reporter for reporting errors (or warnings)
    static PDFImage createImage(const PDFDocument* document,
                                const PDFStream* stream,
                                PDFColorSpacePointer colorSpace,
                                bool isSoftMask,
                                RenderingIntent renderingIntent,
                                PDFRenderErrorReporter* errorReporter);

    static PDFImage createImage(const PDFDocument* document,
                                const PDFStream* stream,
                                PDFColorSpacePointer colorSpace,
                                bool isSoftMask,
                                RenderingIntent renderingIntent,
                                PDFRenderErrorReporter* errorReporter,
                                const PDFOperationControl* control);

    enum class ImageCompression
    {
        Flate,          ///< FlateDecode compressed data with PNG predictor
        JPEG,           ///< DCTDecode
        JPEG2000,       ///< JPXDecode
        RunLength,      ///< RunLengthDecode
        CCITTGroup4,    ///< CCITTFaxDecode, pure two dimensional encoding (K = -1), bitonal images only
        JBIG2           ///< JBIG2Decode, single generic region, bitonal images only
    };

    enum class ImageColorMode
    {
        Preserve,       ///< Preserve source characteristics
        Color,          ///< Force DeviceRGB output
        Grayscale,      ///< Force DeviceGray output
        Monochrome      ///< 1-bit DeviceGray with decode array [0 1]
    };

    /// Resampling filter used when scaling the image before encoding.
    enum class ResampleFilter
    {
        Nearest,  ///< Legacy value, handled as Auto.
        Bilinear, ///< Legacy value, handled as Auto.
        Bicubic,  ///< Catmull-Rom interpolation.
        Lanczos,  ///< Lanczos with three lobes.
        Auto,     ///< Select a filter according to the scale.
        Area      ///< Average pixel coverage for downsampling.
    };

    /// Specifies how to handle alpha when encoding to a PDF image stream.
    enum class AlphaHandling
    {
        FlattenToWhite,         ///< Composite onto white background.
        DropAlphaPreserveColors ///< Preserve RGB, drop alpha (for separate soft mask).
    };

    /// Options used to encode a QImage into a PDF image stream.
    struct ImageEncodeOptions
    {
        ImageCompression compression = ImageCompression::Flate;
        ImageColorMode colorMode = ImageColorMode::Preserve;
        QSize targetSize;                       ///< Invalid size keeps original dimensions
        int jpegQuality = 85;                   ///< 0-100 quality for baseline JPEG
        float jpeg2000Rate = 0.0f;              ///< >0 for lossy ratio, 0.0 for lossless
        int monochromeThreshold = 128;          ///< Threshold for monochrome conversion (<0 selects automatic)
        bool enablePngPredictor = true;         ///< Adds PNG predictor metadata for Flate
        ResampleFilter resampleFilter = ResampleFilter::Auto; ///< Resampling filter for scaling
        AlphaHandling alphaHandling = AlphaHandling::FlattenToWhite; ///< Alpha compositing mode
        std::shared_ptr<const std::array<uchar, 256>> grayTable; ///< Written sample of each shown gray tone (createGrayTable), nullptr = the tone itself
    };

    /// A decoded image holds the colors, which are shown: the samples of a DeviceGray image
    /// went through the color management. Written as they are, they would go through it again
    /// at the next reading, and dark tones get darker with each run (30 is shown as 24, then
    /// as 17). The table gives the sample of DeviceGray, which the same color management shows as
    /// the tone: index = the shown tone, value = the sample, the closest one for a tone,
    /// which no sample gives.
    /// \param cms Color management, which has decoded the image
    /// \returns The table, nullptr when each sample is shown as it is (a table is not needed)
    static std::shared_ptr<const std::array<uchar, 256>> createGrayTable(const PDFCMS* cms);

    /// Colors of DeviceRGB are shown as they are by the color management (within 3 of 255 per
    /// channel, the rounding of a transformation). They are not with an output intent of another
    /// RGB space: a decoded image written as DeviceRGB would go through that space again.
    /// \param cms Color management, which has decoded the image
    static bool isDeviceRGBShownExactly(const PDFCMS* cms);

    /// Resizes the image for both the encoder and its preview. An empty size keeps the original.
    static QImage resizeForEncoding(const QImage& image, QSize targetSize, ResampleFilter filter);

    /// Creates PDF stream representing supplied image.
    static PDFStream createStreamFromImage(const QImage& image,
                                           const ImageEncodeOptions& options,
                                           PDFRenderErrorReporter* reporter = nullptr);

    /// Returns image transformed from image data and color space
    QImage getImage(const PDFCMS* cms,
                    PDFRenderErrorReporter* reporter,
                    const PDFOperationControl* operationControl) const;

    /// Returns rendering intent of the image
    RenderingIntent getRenderingIntent() const { return m_renderingIntent; }

    /// Color space of image samples
    const PDFColorSpacePointer& getColorSpace() const { return m_colorSpace; }

    /// Should PDF processor perform interpolation on this image?
    bool isInterpolated() const { return m_interpolate; }

    /// Array of alternate images
    const std::vector<PDFAlternateImage>& getAlternates() const { return m_alternates; }

    /// Returns name of image, under which is referenced in resources dictionary.
    /// It was mandatory in PDF 1.0, otherwise it is optional and now it is deprecated
    /// in PDF 2.0 specification.
    const QByteArray& getName() const { return m_name; }

    /// Returns idenfitier to structural parent in structure tree
    PDFInteger getStructuralParent() const { return m_structuralParent; }

    /// Web capture content set identifier
    const QByteArray& getWebCaptureContentSetID() const { return m_webCaptureContentSetId; }

    const PDFObject& getOPI() const { return m_OPI; }
    const PDFObject& getOC() const { return m_OC; }
    const PDFObject& getMetadata() const { return m_metadata; }
    const PDFObject& getAssociatedFiles() const { return m_associatedFiles; }
    const PDFObject& getMeasure() const { return m_measure; }
    const PDFObject& getPointData() const { return m_pointData; }

    const PDFImageData& getImageData() const { return m_imageData; }
    const PDFImageData& getSoftMaskData() const { return m_softMask; }

    /// Returns true, if all pixels of the image are opaque and black or white, so the
    /// image can be converted to 1-bit monochrome image without a loss of information
    static bool canBeConvertedToMonochromatic(const QImage& image);

private:
    PDFImageData m_imageData;
    PDFImageData m_softMask;
    PDFColorSpacePointer m_colorSpace;
    RenderingIntent m_renderingIntent = RenderingIntent::Perceptual;
    bool m_interpolate = false;
    std::vector<PDFAlternateImage> m_alternates;
    QByteArray m_name;
    QByteArray m_webCaptureContentSetId;
    PDFInteger m_structuralParent = 0;
    PDFObject m_OPI;
    PDFObject m_OC;
    PDFObject m_metadata;
    PDFObject m_associatedFiles;
    PDFObject m_measure;
    PDFObject m_pointData;
};

}   // namespace pdf

#endif // PDFIMAGE_H
