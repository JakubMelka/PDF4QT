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

#include "pdfimage.h"
#include "pdfdocument.h"
#include "pdfconstants.h"
#include "pdfexception.h"
#include "pdfutils.h"
#include "pdfjbig2decoder.h"
#include "pdfccittfaxdecoder.h"
#include "pdfccittfaxencoder.h"
#include "pdfjbig2encoder.h"
#include "pdfstreamfilters.h"
#include "pdfimageconversion.h"
#include "pdfjpegerrormanager.h"

#include <openjpeg.h>

#include <array>
#include <algorithm>
#include <limits>
#include <cstring>
#include <memory>
#include <QScopeGuard>
#include <QString>
#include <cstdint>

#include "pdfdbgheap.h"

namespace pdf
{

namespace image
{

struct PreparedImageData
{
    QByteArray pixels;
    int width = 0;
    int height = 0;
    int components = 0;
    int bitsPerComponent = 0;
    int stride = 0;
    PDFImage::ImageColorMode colorMode = PDFImage::ImageColorMode::Color;
    std::vector<PDFReal> decode;
};

static int clampThreshold(int threshold)
{
    return std::clamp(threshold, 0, 255);
}

static Qt::TransformationMode getTransformationMode(PDFImage::ResampleFilter filter)
{
    switch (filter)
    {
        case PDFImage::ResampleFilter::Nearest:
            return Qt::FastTransformation;

        case PDFImage::ResampleFilter::Bilinear:
        case PDFImage::ResampleFilter::Bicubic:
        case PDFImage::ResampleFilter::Lanczos:
            return Qt::SmoothTransformation;
    }

    return Qt::SmoothTransformation;
}

static QImage normalizeImageToArgb32(const QImage& source,
                                     PDFImage::AlphaHandling alphaHandling,
                                     bool& hadTransparency)
{
    QImage normalized = source.convertToFormat(QImage::Format_RGBA8888);
    if (normalized.isNull())
    {
        throw PDFException(PDFTranslationContext::tr("Failed to normalize image for monochrome conversion."));
    }

    QImage result(normalized.size(), QImage::Format_ARGB32);
    if (result.isNull())
    {
        throw PDFException(PDFTranslationContext::tr("Failed to allocate intermediate image buffer."));
    }

    hadTransparency = false;

    for (int y = 0; y < normalized.height(); ++y)
    {
        const uchar* src = normalized.constScanLine(y);
        QRgb* dst = reinterpret_cast<QRgb*>(result.scanLine(y));

        for (int x = 0; x < normalized.width(); ++x)
        {
            const int r = src[0];
            const int g = src[1];
            const int b = src[2];
            const int a = src[3];

            if (a != 255)
            {
                hadTransparency = true;
            }

            if (alphaHandling == PDFImage::AlphaHandling::DropAlphaPreserveColors)
            {
                dst[x] = qRgba(r, g, b, 255);
            }
            else
            {
                const int blendedR = (r * a + 255 * (255 - a)) / 255;
                const int blendedG = (g * a + 255 * (255 - a)) / 255;
                const int blendedB = (b * a + 255 * (255 - a)) / 255;
                dst[x] = qRgba(blendedR, blendedG, blendedB, 255);
            }
            src += 4;
        }
    }

    return result;
}

static PreparedImageData prepareImageData(const QImage& source,
                                          const PDFImage::ImageEncodeOptions& options,
                                          PDFRenderErrorReporter* reporter)
{
    if (source.isNull())
    {
        throw PDFException(PDFTranslationContext::tr("Cannot encode empty image."));
    }

    QImage working = source;
    if (options.targetSize.isValid() && !options.targetSize.isEmpty() && options.targetSize != working.size())
    {
        working = source.scaled(options.targetSize, Qt::IgnoreAspectRatio, getTransformationMode(options.resampleFilter));
    }

    if (working.width() <= 0 || working.height() <= 0)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid target size for image encoding."));
    }

    PDFImage::ImageColorMode resolvedMode = options.colorMode;
    if (resolvedMode == PDFImage::ImageColorMode::Preserve)
    {
        // Preserve the most specific source representation we can infer from
        // QImage itself. Monochrome inputs should remain 1-bit instead of being
        // widened to 8-bit grayscale during a round-trip encode.
        if (working.format() == QImage::Format_Mono || working.format() == QImage::Format_MonoLSB)
        {
            resolvedMode = PDFImage::ImageColorMode::Monochrome;
        }
        else
        {
            resolvedMode = working.isGrayscale() ? PDFImage::ImageColorMode::Grayscale : PDFImage::ImageColorMode::Color;
        }
    }

    const bool supportsBinaryMonochrome =
        options.compression == PDFImage::ImageCompression::Flate ||
        options.compression == PDFImage::ImageCompression::RunLength ||
        options.compression == PDFImage::ImageCompression::CCITTGroup4 ||
        options.compression == PDFImage::ImageCompression::JBIG2;

    // The fax and JBIG2 filters encode only bitonal images, so the image is converted
    // to monochrome, whatever the requested color mode is
    const bool isMonochromeOnly =
        options.compression == PDFImage::ImageCompression::CCITTGroup4 ||
        options.compression == PDFImage::ImageCompression::JBIG2;

    if (isMonochromeOnly && resolvedMode != PDFImage::ImageColorMode::Monochrome)
    {
        if (reporter)
        {
            reporter->reportRenderErrorOnce(RenderErrorType::Warning,
                PDFTranslationContext::tr("Selected compression supports only 1-bit monochrome images; the image is converted to monochrome."));
        }
        resolvedMode = PDFImage::ImageColorMode::Monochrome;
    }

    PreparedImageData prepared;
    prepared.width = working.width();
    prepared.height = working.height();
    bool hadTransparency = false;
    QImage flattened = normalizeImageToArgb32(working, options.alphaHandling, hadTransparency);
    if (flattened.isNull())
    {
        throw PDFException(PDFTranslationContext::tr("There is not enough memory to encode the image."));
    }

    if (resolvedMode == PDFImage::ImageColorMode::Monochrome && !supportsBinaryMonochrome)
    {
        if (reporter)
        {
            reporter->reportRenderErrorOnce(RenderErrorType::Warning,
                PDFTranslationContext::tr("Selected compression does not support 1-bit monochrome images; grayscale encoding will be used instead."));
        }
        resolvedMode = PDFImage::ImageColorMode::Grayscale;
    }

    prepared.colorMode = resolvedMode;

    switch (resolvedMode)
    {
        case PDFImage::ImageColorMode::Color:
        {
            prepared.components = 3;
            prepared.bitsPerComponent = 8;
            prepared.stride = prepared.components * prepared.width;
            prepared.pixels.resize(prepared.stride * prepared.height);

            for (int y = 0; y < prepared.height; ++y)
            {
                const QRgb* src = reinterpret_cast<const QRgb*>(flattened.constScanLine(y));
                uchar* dst = reinterpret_cast<uchar*>(prepared.pixels.data() + y * prepared.stride);

                for (int x = 0; x < prepared.width; ++x)
                {
                    const QRgb pixel = src[x];
                    *dst++ = static_cast<uchar>(qRed(pixel));
                    *dst++ = static_cast<uchar>(qGreen(pixel));
                    *dst++ = static_cast<uchar>(qBlue(pixel));
                }
            }
            break;
        }

        case PDFImage::ImageColorMode::Grayscale:
        {
            prepared.components = 1;
            prepared.bitsPerComponent = 8;
            prepared.stride = prepared.width;
            prepared.pixels.resize(prepared.stride * prepared.height);

            for (int y = 0; y < prepared.height; ++y)
            {
                const QRgb* src = reinterpret_cast<const QRgb*>(flattened.constScanLine(y));
                uchar* dst = reinterpret_cast<uchar*>(prepared.pixels.data() + y * prepared.stride);

                if (options.grayTable)
                {
                    const std::array<uchar, 256>& grayTable = *options.grayTable;
                    for (int x = 0; x < prepared.width; ++x)
                    {
                        dst[x] = grayTable[qGray(src[x])];
                    }
                }
                else
                {
                    for (int x = 0; x < prepared.width; ++x)
                    {
                        dst[x] = static_cast<uchar>(qGray(src[x]));
                    }
                }
            }
            break;
        }

        case PDFImage::ImageColorMode::Monochrome:
        {
            prepared.components = 1;
            prepared.bitsPerComponent = 1;
            prepared.stride = (prepared.width + 7) / 8;
            prepared.decode = { 0.0, 1.0 };
            prepared.pixels.resize(prepared.stride * prepared.height);
            std::memset(prepared.pixels.data(), 0, prepared.pixels.size());

            PDFImageConversion conversion;
            conversion.setImage(flattened);
            if (options.monochromeThreshold < 0)
            {
                conversion.setConversionMethod(PDFImageConversion::ConversionMethod::Automatic);
            }
            else
            {
                conversion.setConversionMethod(PDFImageConversion::ConversionMethod::Manual);
                conversion.setThreshold(clampThreshold(options.monochromeThreshold));
            }

            if (!conversion.convert())
            {
                throw PDFException(PDFTranslationContext::tr("Failed to convert image to monochrome."));
            }

            const QImage bitonal = conversion.getConvertedImage();
            if (bitonal.isNull() || bitonal.format() != QImage::Format_Mono)
            {
                throw PDFException(PDFTranslationContext::tr("Unexpected pixel format after monochrome conversion."));
            }

            const int bytesPerLine = bitonal.bytesPerLine();
            for (int y = 0; y < prepared.height; ++y)
            {
                const uchar* srcLine = bitonal.constScanLine(y);
                uchar* dstLine = reinterpret_cast<uchar*>(prepared.pixels.data() + y * prepared.stride);
                std::memcpy(dstLine, srcLine, std::min(prepared.stride, bytesPerLine));
            }
            break;
        }

        default:
            throw PDFException(PDFTranslationContext::tr("Unsupported image color mode."));
    }

    if (hadTransparency && reporter && options.alphaHandling == PDFImage::AlphaHandling::FlattenToWhite)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Warning,
            PDFTranslationContext::tr("Image alpha channel was composited onto white background during encoding."));
    }

    return prepared;
}

static QByteArray createPngPredictorBuffer(const PreparedImageData& data, bool enablePredictor)
{
    if (!enablePredictor)
    {
        return data.pixels;
    }

    const int rowLength = data.stride;
    QByteArray result((rowLength + 1) * data.height, 0);
    const char* src = data.pixels.constData();
    char* dst = result.data();

    for (int y = 0; y < data.height; ++y)
    {
        *dst++ = 0;
        std::memcpy(dst, src, rowLength);
        dst += rowLength;
        src += rowLength;
    }

    return result;
}

/// Returns the view of the prepared monochrome samples for the bitonal encoders. The
/// samples are DeviceGray with the decode array [0 1], so the black pixel is 0.
static PDFBitonalBitmapView createBitonalBitmapView(const PreparedImageData& data)
{
    Q_ASSERT(data.colorMode == PDFImage::ImageColorMode::Monochrome);
    Q_ASSERT(data.bitsPerComponent == 1);

    PDFBitonalBitmapView view;
    view.data = reinterpret_cast<const uint8_t*>(data.pixels.constData());
    view.width = data.width;
    view.height = data.height;
    view.stride = data.stride;
    view.isOneBlack = false;
    return view;
}

static QByteArray encodeRunLength(const QByteArray& input)
{
    QByteArray output;
    output.reserve(input.size() + input.size() / 2);

    const auto* data = reinterpret_cast<const uint8_t*>(input.constData());
    const int length = input.size();
    int index = 0;

    while (index < length)
    {
        int runLength = 1;
        while (runLength < 128 && index + runLength < length && data[index] == data[index + runLength])
        {
            ++runLength;
        }

        if (runLength > 1)
        {
            output.append(static_cast<char>(257 - runLength));
            output.append(static_cast<char>(data[index]));
            index += runLength;
        }
        else
        {
            int literalStart = index;
            ++index;

            while (index < length)
            {
                runLength = 1;
                while (runLength < 128 && index + runLength < length && data[index] == data[index + runLength])
                {
                    ++runLength;
                }

                if (runLength > 1 || (index - literalStart) >= 128)
                {
                    break;
                }

                ++index;
            }

            const int literalLength = index - literalStart;
            output.append(static_cast<char>(literalLength - 1));
            output.append(reinterpret_cast<const char*>(data + literalStart), literalLength);
        }
    }

    output.append(static_cast<char>(128));
    return output;
}

struct PDFJPEGDestination
{
    jpeg_destination_mgr manager;
    QByteArray* buffer = nullptr;
    std::array<JOCTET, 4096> storage = { };
};

static void jpegInitDestination(j_compress_ptr cinfo)
{
    auto destination = reinterpret_cast<PDFJPEGDestination*>(cinfo->dest);
    destination->manager.next_output_byte = destination->storage.data();
    destination->manager.free_in_buffer = destination->storage.size();
}

static boolean jpegEmptyOutputBuffer(j_compress_ptr cinfo)
{
    auto destination = reinterpret_cast<PDFJPEGDestination*>(cinfo->dest);
    destination->buffer->append(reinterpret_cast<const char*>(destination->storage.data()),
                                static_cast<int>(destination->storage.size()));
    destination->manager.next_output_byte = destination->storage.data();
    destination->manager.free_in_buffer = destination->storage.size();
    return TRUE;
}

static void jpegTermDestination(j_compress_ptr cinfo)
{
    auto destination = reinterpret_cast<PDFJPEGDestination*>(cinfo->dest);
    const size_t remaining = destination->storage.size() - destination->manager.free_in_buffer;
    if (remaining)
    {
        destination->buffer->append(reinterpret_cast<const char*>(destination->storage.data()),
                                    static_cast<int>(remaining));
    }
}

static QByteArray encodeJPEG(const PreparedImageData& data, int quality)
{
    if (data.bitsPerComponent != 8 || (data.components != 1 && data.components != 3))
    {
        throw PDFException(PDFTranslationContext::tr("JPEG encoder supports only 8-bit grayscale or RGB images."));
    }

    PDFJpegErrorManager errorManager;
    jpeg_compress_struct codec = { };
    codec.err = errorManager.get();
    auto codecGuard = qScopeGuard([&codec]() { jpeg_destroy_compress(&codec); });

    QByteArray result;
    PDFJPEGDestination destination;
    destination.manager.init_destination = jpegInitDestination;
    destination.manager.empty_output_buffer = jpegEmptyOutputBuffer;
    destination.manager.term_destination = jpegTermDestination;
    destination.manager.next_output_byte = nullptr;
    destination.manager.free_in_buffer = 0;
    destination.buffer = &result;

    const bool isEncoded = errorManager.call([&]()
    {
        jpeg_create_compress(&codec);
        codec.dest = reinterpret_cast<jpeg_destination_mgr*>(&destination);
        codec.image_width = data.width;
        codec.image_height = data.height;
        codec.input_components = data.components;
        codec.in_color_space = (data.components == 3) ? JCS_RGB : JCS_GRAYSCALE;

        jpeg_set_defaults(&codec);
        jpeg_set_quality(&codec, std::clamp(quality, 0, 100), TRUE);
        jpeg_start_compress(&codec, TRUE);

        while (codec.next_scanline < codec.image_height)
        {
            const JSAMPLE* rowPtr = reinterpret_cast<const JSAMPLE*>(data.pixels.constData() + codec.next_scanline * data.stride);
            JSAMPROW row = const_cast<JSAMPROW>(rowPtr);
            jpeg_write_scanlines(&codec, &row, 1);
        }

        jpeg_finish_compress(&codec);
    });
    if (!isEncoded)
    {
        throw PDFException(PDFTranslationContext::tr("Error writing JPEG image: %1.").arg(errorManager.getMessage()));
    }

    return result;
}

struct PDFJPEG2000EncodeStream
{
    QByteArray* buffer = nullptr;
    size_t position = 0;
};

static OPJ_SIZE_T jpeg2000Write(void* p_buffer, OPJ_SIZE_T p_nb_bytes, void* p_user_data)
{
    auto stream = reinterpret_cast<PDFJPEG2000EncodeStream*>(p_user_data);
    if (!stream || !stream->buffer)
    {
        return static_cast<OPJ_SIZE_T>(-1);
    }

    const size_t requiredSize = stream->position + static_cast<size_t>(p_nb_bytes);
    if (stream->buffer->size() < static_cast<int>(requiredSize))
    {
        stream->buffer->resize(static_cast<int>(requiredSize));
    }

    std::memcpy(stream->buffer->data() + stream->position, p_buffer, static_cast<size_t>(p_nb_bytes));
    stream->position = requiredSize;
    return p_nb_bytes;
}

static OPJ_OFF_T jpeg2000Skip(OPJ_OFF_T p_nb_bytes, void* p_user_data)
{
    if (p_nb_bytes < 0)
    {
        return -1;
    }

    auto stream = reinterpret_cast<PDFJPEG2000EncodeStream*>(p_user_data);
    if (!stream || !stream->buffer)
    {
        return -1;
    }

    const size_t newPosition = stream->position + static_cast<size_t>(p_nb_bytes);
    if (stream->buffer->size() < static_cast<int>(newPosition))
    {
        stream->buffer->resize(static_cast<int>(newPosition));
    }

    stream->position = newPosition;
    return p_nb_bytes;
}

static OPJ_BOOL jpeg2000Seek(OPJ_OFF_T p_nb_bytes, void* p_user_data)
{
    if (p_nb_bytes < 0)
    {
        return OPJ_FALSE;
    }

    auto stream = reinterpret_cast<PDFJPEG2000EncodeStream*>(p_user_data);
    if (!stream || !stream->buffer)
    {
        return OPJ_FALSE;
    }

    const size_t newPosition = static_cast<size_t>(p_nb_bytes);
    if (stream->buffer->size() < static_cast<int>(newPosition))
    {
        stream->buffer->resize(static_cast<int>(newPosition));
    }

    stream->position = newPosition;
    return OPJ_TRUE;
}

struct PDFJPEG2000EncodeMessages
{
    std::vector<QString> warnings;
    std::vector<QString> errors;
};

static void jpeg2000WarningCallback(const char* message, void* userData)
{
    auto context = reinterpret_cast<PDFJPEG2000EncodeMessages*>(userData);
    context->warnings.emplace_back(QString::fromLatin1(message));
}

static void jpeg2000ErrorCallback(const char* message, void* userData)
{
    auto context = reinterpret_cast<PDFJPEG2000EncodeMessages*>(userData);
    context->errors.emplace_back(QString::fromLatin1(message));
}

static QByteArray encodeJPEG2000(const PreparedImageData& data,
                                 float rate,
                                 PDFRenderErrorReporter* reporter)
{
    if (data.bitsPerComponent != 8 || (data.components != 1 && data.components != 3))
    {
        throw PDFException(PDFTranslationContext::tr("JPEG 2000 encoder supports only 8-bit grayscale or RGB images."));
    }

    opj_cparameters_t parameters;
    opj_set_default_encoder_parameters(&parameters);
    parameters.tcp_numlayers = 1;
    parameters.irreversible = rate > 0.0f;
    parameters.tcp_rates[0] = rate > 0.0f ? rate : 0.0f;
    parameters.cp_disto_alloc = 1;
    parameters.cp_fixed_quality = 0;
    parameters.tcp_mct = (data.components == 3) ? 1 : 0;

    std::vector<opj_image_cmptparm_t> componentParameters(static_cast<size_t>(data.components));
    for (auto& component : componentParameters)
    {
        std::memset(&component, 0, sizeof(component));
        component.prec = data.bitsPerComponent;
        component.sgnd = 0;
        component.dx = 1;
        component.dy = 1;
        component.w = data.width;
        component.h = data.height;
    }

    OPJ_COLOR_SPACE colorSpace = (data.components == 3) ? OPJ_CLRSPC_SRGB : OPJ_CLRSPC_GRAY;
    opj_image_t* image = opj_image_create(data.components, componentParameters.data(), colorSpace);
    if (!image)
    {
        throw PDFException(PDFTranslationContext::tr("Failed to allocate JPEG 2000 image structure."));
    }

    image->x0 = 0;
    image->y0 = 0;
    image->x1 = data.width;
    image->y1 = data.height;

    const uint8_t* src = reinterpret_cast<const uint8_t*>(data.pixels.constData());
    for (int comp = 0; comp < data.components; ++comp)
    {
        image->comps[comp].prec = data.bitsPerComponent;
        image->comps[comp].sgnd = 0;
        image->comps[comp].dx = 1;
        image->comps[comp].dy = 1;
    }

    for (int y = 0; y < data.height; ++y)
    {
        for (int x = 0; x < data.width; ++x)
        {
            const int index = y * data.width + x;
            if (data.components == 3)
            {
                const uint8_t* pixel = src + y * data.stride + x * 3;
                image->comps[0].data[index] = pixel[0];
                image->comps[1].data[index] = pixel[1];
                image->comps[2].data[index] = pixel[2];
            }
            else
            {
                image->comps[0].data[index] = src[y * data.stride + x];
            }
        }
    }

    opj_codec_t* codec = opj_create_compress(OPJ_CODEC_JP2);
    if (!codec)
    {
        opj_image_destroy(image);
        throw PDFException(PDFTranslationContext::tr("Failed to create JPEG 2000 encoder."));
    }

    PDFJPEG2000EncodeMessages messages;
    opj_set_warning_handler(codec, jpeg2000WarningCallback, &messages);
    opj_set_error_handler(codec, jpeg2000ErrorCallback, &messages);

    if (!opj_setup_encoder(codec, &parameters, image))
    {
        opj_destroy_codec(codec);
        opj_image_destroy(image);
        throw PDFException(PDFTranslationContext::tr("Failed to setup JPEG 2000 encoder."));
    }

    PDFJPEG2000EncodeStream streamContext;
    QByteArray result;
    streamContext.buffer = &result;
    streamContext.position = 0;

    opj_stream_t* stream = opj_stream_create(1 << 16, OPJ_FALSE);
    if (!stream)
    {
        opj_destroy_codec(codec);
        opj_image_destroy(image);
        throw PDFException(PDFTranslationContext::tr("Failed to create JPEG 2000 stream."));
    }

    opj_stream_set_user_data(stream, &streamContext, nullptr);
    opj_stream_set_user_data_length(stream, 0);
    opj_stream_set_write_function(stream, jpeg2000Write);
    opj_stream_set_skip_function(stream, jpeg2000Skip);
    opj_stream_set_seek_function(stream, jpeg2000Seek);

    bool success = opj_start_compress(codec, image, stream);
    if (success)
    {
        success = opj_encode(codec, stream);
    }
    if (success)
    {
        success = opj_end_compress(codec, stream);
    }

    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    opj_image_destroy(image);

    result.resize(static_cast<int>(streamContext.position));

    if (!messages.errors.empty())
    {
        throw PDFException(PDFTranslationContext::tr("JPEG 2000 encoder error: %1").arg(messages.errors.front()));
    }

    if (!success)
    {
        throw PDFException(PDFTranslationContext::tr("JPEG 2000 encoder failed to write image."));
    }

    if (reporter)
    {
        for (const QString& warning : messages.warnings)
        {
            reporter->reportRenderErrorOnce(RenderErrorType::Warning,
                PDFTranslationContext::tr("JPEG 2000 warning: %1").arg(warning));
        }
    }

    return result;
}

}   // namespace image

using namespace image;

/// Samples of a JPEG 2000 image as they are stored in PDFImageData. The data have 1 to 31 bits, the
/// image 8 or 16: a color with the largest sample is the largest sample there too. The indices of an
/// Indexed image stay as they are, an image mask has 1 bit.
class PDFJPEG2000Samples
{
public:
    /// \param precision Bits of a sample, 1 to 31
    /// \param isSigned Signed samples begin with -2^(precision - 1)
    /// \param isIndexed Indexed color space
    /// \param isImageMask Image mask
    explicit PDFJPEG2000Samples(unsigned int precision, bool isSigned, bool isIndexed, bool isImageMask) :
        m_correction(isSigned ? qint64(1) << (precision - 1) : 0),
        m_maximum((qint64(1) << precision) - 1),
        m_isIndexed(isIndexed)
    {
        // Samples of 1, 2 and 4 bits are exact in 8 bits, those of 3 bits are not even in 16 bits
        m_bitsPerComponent = precision == 1 && isImageMask ? 1 : isIndexed || 8 % precision == 0 ? 8 : 16;
        m_target = (qint64(1) << m_bitsPerComponent) - 1;
        if (precision <= TABLE_PRECISION)
        {
            m_table.resize(size_t(m_maximum) + 1);
            for (qint64 i = 0; i <= m_maximum; ++i)
            {
                m_table[size_t(i)] = static_cast<unsigned short>(convertValue(i));
            }
        }
    }

    unsigned int getBitsPerComponent() const { return m_bitsPerComponent; }

    /// The ranges of the samples of a color key: the converted samples have the same order. Two samples
    /// can be the same only for more than 16 bits.
    void convertColorKey(std::vector<PDFInteger>& colorKey) const
    {
        for (PDFInteger& value : colorKey)
        {
            // A number out of the samples stays out of them
            value = value < 0 ? -1 : value > m_maximum ? m_target + 1 : convertValue(value);
        }
    }

    /// Decode of the indices maps the largest sample of the data, not that of 8 bits
    void convertDecode(std::vector<PDFReal>& decode) const
    {
        if (m_isIndexed && decode.size() >= 2)
        {
            decode[1] = decode[0] + (decode[1] - decode[0]) * PDFReal(m_target) / PDFReal(m_maximum);
        }
    }

    /// Stores the samples of a component into a row
    /// \param target The row, filled by zeros
    /// \param source Samples of the component
    /// \param component Component
    /// \param componentCount Number of the components in the row
    /// \param count Number of the pixels
    void convertRow(unsigned char* target, const OPJ_INT32* source, size_t component, size_t componentCount, size_t count) const
    {
        for (size_t i = 0; i < count; ++i)
        {
            const qint64 value = std::clamp(qint64(source[i]) + m_correction, qint64(0), m_maximum);
            const unsigned int sample = !m_table.empty() ? m_table[size_t(value)] : static_cast<unsigned int>(convertValue(value));
            const size_t index = i * componentCount + component;
            switch (m_bitsPerComponent)
            {
                case 1:
                    target[index / 8] |= static_cast<unsigned char>(sample << (7 - index % 8));
                    break;

                case 8:
                    target[index] = static_cast<unsigned char>(sample);
                    break;

                default:
                    target[2 * index] = static_cast<unsigned char>(sample >> 8);
                    target[2 * index + 1] = static_cast<unsigned char>(sample & 0xFF);
                    break;
            }
        }
    }

private:
    static constexpr unsigned int TABLE_PRECISION = 16;

    /// The nearest sample of the image, the products fit into 64 bits
    qint64 convertValue(qint64 value) const { return m_isIndexed ? qMin(value, m_target) : (value * m_target + m_maximum / 2) / m_maximum; }

    qint64 m_correction;
    qint64 m_maximum;       ///< The largest sample of the data
    qint64 m_target = 0;    ///< The largest sample of the image
    unsigned int m_bitsPerComponent = 8;
    bool m_isIndexed;
    std::vector<unsigned short> m_table;
};

struct PDFJPEG2000ImageData
{
    const QByteArray* byteArray = nullptr;
    OPJ_SIZE_T position = 0;
    std::vector<PDFRenderError> errors;

    static OPJ_SIZE_T read(void* p_buffer, OPJ_SIZE_T p_nb_bytes, void* p_user_data);
    static OPJ_BOOL seek(OPJ_OFF_T p_nb_bytes, void* p_user_data);
    static OPJ_OFF_T skip(OPJ_OFF_T p_nb_bytes, void* p_user_data);
};

struct PDFJPEGDCTSource
{
    jpeg_source_mgr sourceManager;
    const QByteArray* buffer = nullptr;
    int startByte = 0;
    bool isEndOfDataReached = false;    ///< libjpeg asked for data behind the end of the buffer (no EOI marker before it)
};

/// Helper of PDFImage::createImage: the limits of the decoded samples, shared by all its branches
/// (DCT, JPEG 2000, raw data), and the checks of the sizes against them
class PDFImageHelper
{
public:
    /// The most pixels of a decoded image: 2^31, the limit of the decoded images the project
    /// uses elsewhere (PDFContentDisplay::MAXIMUM_DECODED_PIXELS)
    static constexpr quint64 MAXIMUM_DECODED_PIXELS = quint64(1) << 31;

    /// The most bytes of the decoded samples: PDFImageData keeps the stride in unsigned int and its
    /// consumers compute the offset of a row (row x stride) in unsigned int, so the data must be
    /// addressable by 32 bits; QByteArray must be able to hold them as well
    static constexpr quint64 MAXIMUM_DECODED_BYTES = std::min<quint64>(std::numeric_limits<quint32>::max(), quint64(QByteArray::maxSize()));

    /// The end of image marker, which the source gives libjpeg behind the end of the data (as the
    /// standard source manager of libjpeg does): libjpeg then ends the image by its own recovery of
    /// a premature end of data (the missing coefficients are zero), it never suspends
    static constexpr JOCTET END_OF_IMAGE[2] = { 0xFF, JPEG_EOI };

    /// Checks the size of the decoded image by output_width, output_height and output_components
    /// of \p codec (computed in 64 bits). A size of zero or above the limits throws PDFException.
    static void checkDecodedSize(const jpeg_decompress_struct* codec);

    /// Computes the bytes of a row (\p bitsPerPixel bits per pixel, the row padded to whole bytes)
    /// and of all rows of an image of \p width x \p height pixels in 64 bits.
    /// \returns false for a size of zero and for a size above MAXIMUM_DECODED_PIXELS or
    ///          MAXIMUM_DECODED_BYTES (the outputs are not set then); every product is computed
    ///          only after a division shows that it fits
    static bool computeDataSize(quint64 width, quint64 height, quint64 bitsPerPixel, quint64& rowBytes, quint64& dataBytes);

    /// Checks the size of the components of a JPEG 2000 image read by opj_read_header (their
    /// w and h, the decoding allocates w x h samples of each of them): every component within
    /// MAXIMUM_DECODED_PIXELS, the samples of all components together within MAXIMUM_DECODED_BYTES
    /// (the size in PDFImageData is checked again after the decoding). \returns the error, an empty
    /// string when the size is within the limits
    static QString checkJPEG2000Size(const opj_image_t* image);

    /// Device color space of a JPEG 2000 image without a color space of its own, by the number of its
    /// components without the opacity (ISO 32000-2, 7.4.9)
    /// \returns null for another number of them
    static PDFColorSpacePointer createJPEG2000ColorSpace(const opj_image_t* image);

    /// Prepares the samples of a raw (not image-coded) image of \p width x \p height pixels: the
    /// stride and the size of the data are computed in 64 bits and checked against the limits
    /// (PDFRendererException above them), then the size is compared with the length of \p data.
    /// Shorter data are padded with zero bytes (a warning is reported) when \p isPaddedWhenShort,
    /// refused (PDFRendererException) otherwise.
    /// \returns the stride (bytes of a row), zero for zero components (the data are not valid then,
    ///          see PDFImageData::isValid, and left as they are)
    static unsigned int prepareRawData(QByteArray& data,
                                       unsigned int components,
                                       unsigned int bitsPerComponent,
                                       unsigned int width,
                                       unsigned int height,
                                       bool isPaddedWhenShort,
                                       PDFRenderErrorReporter* errorReporter);

    /// Checks, that the samples of valid \p imageData (see PDFImageData::isValid) hold its rows:
    /// its size within the limits, the stride at least the bytes of a row, the data at least
    /// stride x height bytes; every consumer of PDFImageData relies on it. Throws
    /// PDFRendererException otherwise.
    static void checkImageData(const PDFImageData& imageData);
};

bool PDFImageHelper::computeDataSize(quint64 width, quint64 height, quint64 bitsPerPixel, quint64& rowBytes, quint64& dataBytes)
{
    if (width == 0 || height == 0 || bitsPerPixel == 0)
    {
        return false;
    }

    // width x height <= 2^31 and width x bitsPerPixel <= 8 x MAXIMUM_DECODED_BYTES (< 2^36): both fit
    if (width > MAXIMUM_DECODED_PIXELS / height || bitsPerPixel > (MAXIMUM_DECODED_BYTES * 8) / width)
    {
        return false;
    }

    const quint64 bytesOfRow = (width * bitsPerPixel + 7) / 8;
    if (bytesOfRow > MAXIMUM_DECODED_BYTES / height)
    {
        return false;
    }

    rowBytes = bytesOfRow;
    dataBytes = bytesOfRow * height;
    return true;
}

PDFColorSpacePointer PDFImageHelper::createJPEG2000ColorSpace(const opj_image_t* image)
{
    const auto componentCount = image->comps ? std::count_if(image->comps, image->comps + image->numcomps, [](const opj_image_comp_t& component) { return !component.alpha; }) : 0;
    switch (componentCount)
    {
        case 1:
            return PDFColorSpacePointer(new PDFDeviceGrayColorSpace());

        case 3:
            return PDFColorSpacePointer(new PDFDeviceRGBColorSpace());

        case 4:
            return PDFColorSpacePointer(new PDFDeviceCMYKColorSpace());

        default:
            return PDFColorSpacePointer();
    }
}

QString PDFImageHelper::checkJPEG2000Size(const opj_image_t* image)
{
    if (!image->comps || image->numcomps == 0)
    {
        return PDFTranslationContext::tr("Invalid size of JPEG 2000 image (%1 components).").arg(image->numcomps);
    }

    const quint64 componentCount = image->numcomps;
    quint64 sampleCount = 0;
    for (quint64 i = 0; i < componentCount; ++i)
    {
        const quint64 width = image->comps[i].w;
        const quint64 height = image->comps[i].h;

        if (width == 0 || height == 0)
        {
            return PDFTranslationContext::tr("Invalid size of JPEG 2000 image (%1 x %2 pixels, %3 components).").arg(width).arg(height).arg(componentCount);
        }

        // A component has at most 2^31 samples, at most 16384 components (Csiz): the sum fits
        if (width > MAXIMUM_DECODED_PIXELS / height || (sampleCount += width * height) > MAXIMUM_DECODED_BYTES)
        {
            return PDFTranslationContext::tr("JPEG 2000 image is too large (%1 x %2 pixels, %3 components).").arg(image->comps[0].w).arg(image->comps[0].h).arg(componentCount);
        }
    }

    return QString();
}

unsigned int PDFImageHelper::prepareRawData(QByteArray& data,
                                            unsigned int components,
                                            unsigned int bitsPerComponent,
                                            unsigned int width,
                                            unsigned int height,
                                            bool isPaddedWhenShort,
                                            PDFRenderErrorReporter* errorReporter)
{
    if (components == 0)
    {
        return 0;
    }

    quint64 rowBytes = 0;
    quint64 dataBytes = 0;
    if (!computeDataSize(width, height, quint64(components) * quint64(bitsPerComponent), rowBytes, dataBytes))
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Image is too large (%1 x %2 pixels, %3 components of %4 bits).").arg(width).arg(height).arg(components).arg(bitsPerComponent));
    }

    // Below the limits the size fits into qsizetype
    const qsizetype size = qsizetype(dataBytes);
    if (data.size() < size)
    {
        if (!isPaddedWhenShort)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Image data are too short: %1 of %2 bytes.").arg(data.size()).arg(size));
        }

        if (errorReporter)
        {
            errorReporter->reportRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("Soft mask data are too short: %1 of %2 bytes, the missing samples are zero.").arg(data.size()).arg(size));
        }
        data.resize(size, '\0');
    }

    return static_cast<unsigned int>(rowBytes);
}

void PDFImageHelper::checkImageData(const PDFImageData& imageData)
{
    if (!imageData.isValid())
    {
        return;
    }

    const quint64 height = imageData.getHeight();
    quint64 rowBytes = 0;
    quint64 dataBytes = 0;

    // The stride and the height are 32-bit numbers: their product fits into 64 bits
    if (!computeDataSize(imageData.getWidth(), height, quint64(imageData.getComponents()) * quint64(imageData.getBitsPerComponent()), rowBytes, dataBytes) ||
        imageData.getStride() < rowBytes ||
        quint64(imageData.getStride()) * height > quint64(imageData.getData().size()))
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid image data (%1 x %2 pixels, %3 components of %4 bits, %5 bytes).")
                                   .arg(imageData.getWidth()).arg(imageData.getHeight()).arg(imageData.getComponents()).arg(imageData.getBitsPerComponent()).arg(imageData.getData().size()));
    }
}

void PDFImageHelper::checkDecodedSize(const jpeg_decompress_struct* codec)
{
    const quint64 width = codec->output_width;
    const quint64 height = codec->output_height;
    const quint64 components = codec->output_components > 0 ? quint64(codec->output_components) : 0;

    QString error;
    if (width == 0 || height == 0 || components == 0)
    {
        error = PDFTranslationContext::tr("Invalid size of JPEG (DCT) image (%1 x %2 pixels, %3 components).").arg(width).arg(height).arg(components);
    }
    else if (width > MAXIMUM_DECODED_PIXELS / height || width * height > MAXIMUM_DECODED_BYTES / components)
    {
        // Both divisions keep every product within 64 bits
        error = PDFTranslationContext::tr("JPEG (DCT) image is too large (%1 x %2 pixels, %3 components).").arg(width).arg(height).arg(components);
    }

    if (!error.isEmpty())
    {
        throw PDFException(error);
    }
}

PDFImage PDFImage::createImage(const PDFDocument* document,
                               const PDFStream* stream,
                               PDFColorSpacePointer colorSpace,
                               bool isSoftMask,
                               RenderingIntent renderingIntent,
                               PDFRenderErrorReporter* errorReporter)
{
    PDFImage image;
    image.m_colorSpace = colorSpace;
    image.m_renderingIntent = renderingIntent;

    const PDFDictionary* dictionary = stream->getDictionary();
    QByteArray content = document->getDecodedStream(stream);
    PDFDocumentDataLoaderDecorator loader(document);

    if (content.isEmpty())
    {
        throw PDFException(PDFTranslationContext::tr("Image has not data."));
    }

    PDFImageData::MaskingType maskingType = PDFImageData::MaskingType::None;
    std::vector<PDFInteger> mask;
    std::vector<PDFReal> decode = loader.readNumberArrayFromDictionary(dictionary, "Decode");
    bool imageMask = loader.readBooleanFromDictionary(dictionary, "ImageMask", false);
    std::vector<PDFReal> matte = loader.readNumberArrayFromDictionary(dictionary, "Matte");
    PDFInteger sMaskInData = loader.readIntegerFromDictionary(dictionary, "SMaskInData", 0);
    image.m_interpolate = loader.readBooleanFromDictionary(dictionary, "Interpolate", false);
    image.m_alternates = loader.readObjectList<PDFAlternateImage>(dictionary->get("Alternates"));
    image.m_name = loader.readNameFromDictionary(dictionary, "Name");
    image.m_structuralParent = loader.readIntegerFromDictionary(dictionary, "StructParent", 0);
    image.m_webCaptureContentSetId = loader.readStringFromDictionary(dictionary, "ID");
    image.m_OPI = dictionary->get("OPI");
    image.m_OC = dictionary->get("OC");
    image.m_metadata = dictionary->get("Metadata");
    image.m_associatedFiles = dictionary->get("AF");
    image.m_measure = dictionary->get("Measure");
    image.m_pointData = dictionary->get("PtData");

    if (isSoftMask && (imageMask || dictionary->hasKey("Mask") || dictionary->hasKey("SMask")))
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Soft mask image can't have mask / soft mask itself."));
    }

    if (!isSoftMask && !matte.empty())
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Regular image can't have Matte entry (used for soft masks)."));
    }

    // Set rendering intent
    if (dictionary->hasKey("Intent"))
    {
        QByteArray renderingIntentName = loader.readNameFromDictionary(dictionary, "Intent");
        if (renderingIntentName == "Perceptual")
        {
            image.m_renderingIntent = RenderingIntent::Perceptual;
        }
        else if (renderingIntentName == "AbsoluteColorimetric")
        {
            image.m_renderingIntent = RenderingIntent::AbsoluteColorimetric;
        }
        else if (renderingIntentName == "Saturation")
        {
            image.m_renderingIntent = RenderingIntent::Saturation;
        }
        else if (!renderingIntentName.isEmpty())
        {
            // Also an unknown name (ISO 32000-2, 8.6.5.8)
            image.m_renderingIntent = RenderingIntent::RelativeColorimetric;
        }
    }

    // The soft mask image overrides the entry Mask of the image (ISO 32000-2, Table 87)
    const PDFObject& softMaskObject = document->getObject(dictionary->get("SMask"));
    if (!softMaskObject.isNull())
    {
        // Parse soft mask image
        if (!softMaskObject.isStream())
        {
            throw PDFRendererException(RenderErrorType::NotImplemented, PDFTranslationContext::tr("Invalid soft mask object."));
        }

        PDFImage softMaskImage = createImage(document, softMaskObject.getStream(), PDFColorSpacePointer(new PDFDeviceGrayColorSpace()), true, renderingIntent, errorReporter);
        maskingType = PDFImageData::MaskingType::SoftMask;
        image.m_softMask = qMove(softMaskImage.m_imageData);
        image.m_isSoftMaskInterpolated = softMaskImage.m_interpolate;
    }
    else if (dictionary->hasKey("Mask"))
    {
        const PDFObject& object = document->getObject(dictionary->get("Mask"));
        if (object.isArray())
        {
            maskingType = PDFImageData::MaskingType::ColorKeyMasking;
            mask = loader.readIntegerArray(object);
        }
        else if (object.isStream())
        {
            PDFImage softMaskImage = createImage(document, object.getStream(), PDFColorSpacePointer(new PDFDeviceGrayColorSpace()), false, renderingIntent, errorReporter);

            if (softMaskImage.m_imageData.getMaskingType() != PDFImageData::MaskingType::ImageMask ||
                softMaskImage.m_imageData.getColorChannels() != 1 ||
                softMaskImage.m_imageData.getBitsPerComponent() != 1)
            {
                throw PDFRendererException(RenderErrorType::NotImplemented, PDFTranslationContext::tr("Invalid mask image."));
            }

            // We must alter decode, because it has opposite meaning (it is transparency)
            std::vector<PDFReal> adjustedDecode = softMaskImage.m_imageData.getDecode();
            if (adjustedDecode.size() < 2)
            {
                adjustedDecode = { 0.0, 1.0};
            }
            std::swap(adjustedDecode[0], adjustedDecode[1]);

            // Create soft mask from image
            maskingType = PDFImageData::MaskingType::SoftMask;
            image.m_softMask = qMove(softMaskImage.m_imageData);
            image.m_softMask.setMaskingType(PDFImageData::MaskingType::None);
            image.m_softMask.setDecode(qMove(adjustedDecode));
            image.m_isSoftMaskInterpolated = softMaskImage.m_interpolate;
            image.m_isExplicitMask = true;
        }
    }

    if (imageMask)
    {
        maskingType = PDFImageData::MaskingType::ImageMask;
    }

    // Retrieve filters
    PDFObject filters;
    if (dictionary->hasKey(PDF_STREAM_DICT_FILTER))
    {
        filters = document->getObject(dictionary->get(PDF_STREAM_DICT_FILTER));
    }
    else if (dictionary->hasKey(PDF_STREAM_DICT_FILE_FILTER))
    {
        filters = document->getObject(dictionary->get(PDF_STREAM_DICT_FILE_FILTER));
    }

    // Retrieve filter parameters
    PDFObject filterParameters;
    if (dictionary->hasKey(PDF_STREAM_DICT_DECODE_PARMS))
    {
        filterParameters = document->getObject(dictionary->get(PDF_STREAM_DICT_DECODE_PARMS));
    }
    else if (dictionary->hasKey(PDF_STREAM_DICT_FDECODE_PARMS))
    {
        filterParameters = document->getObject(dictionary->get(PDF_STREAM_DICT_FDECODE_PARMS));
    }

    QByteArray imageFilterName;
    if (filters.isName())
    {
        imageFilterName = filters.getString();
    }
    else if (filters.isArray())
    {
        const PDFArray* filterArray = filters.getArray();
        const size_t filterCount = filterArray->getCount();

        if (filterCount)
        {
            const PDFObject& object = document->getObject(filterArray->getItem(filterCount - 1));
            if (object.isName())
            {
                imageFilterName = object.getString();
            }
        }
    }

    const PDFDictionary* filterParamsDictionary = nullptr;
    if (filterParameters.isDictionary())
    {
        filterParamsDictionary = filterParameters.getDictionary();
    }
    else if (filterParameters.isArray())
    {
        const PDFArray* filterParametersArray = filterParameters.getArray();
        const size_t filterParamsCount = filterParametersArray->getCount();

        if (filterParamsCount)
        {
            const PDFObject& object = document->getObject(filterParametersArray->getItem(filterParamsCount - 1));
            if (object.isDictionary())
            {
                filterParamsDictionary = object.getDictionary();
            }
        }
    }

    if (imageFilterName == "DCTDecode" || imageFilterName == "DCT")
    {
        // PDF Reference 1.7, Table 3.11: ColorTransform is a parameter of the filter. Skia (every
        // PDF printed from Chrome) writes "/ColorTransform 0" next to the filter of a YCbCr JPEG,
        // where it means nothing: read from there, its Y, Cb, Cr would be drawn as R, G, B.
        int colorTransform = filterParamsDictionary ? loader.readIntegerFromDictionary(filterParamsDictionary, "ColorTransform", -1) : -1;

        PDFJpegErrorManager errorManager;
        jpeg_decompress_struct codec = { };
        codec.err = errorManager.get();
        auto codecGuard = qScopeGuard([&codec]() { jpeg_destroy_decompress(&codec); });

        // Every part of the decoding, which calls libjpeg, has no object with a destructor
        auto callCodec = [&errorManager](const auto& function)
        {
            if (!errorManager.call(function))
            {
                throw PDFException(PDFTranslationContext::tr("Error reading JPEG (DCT) image: %1.").arg(errorManager.getMessage()));
            }
        };

        PDFJPEGDCTSource source;
        source.buffer = &content;
        std::memset(&source.sourceManager, 0, sizeof(jpeg_source_mgr));

        // Fix issue, that image doesn't start with FFD8 (start of image marker). If this
        // occurs, try to find sequence FFD8, and if we can find it, then advance the buffer.
        source.startByte = qMax(content.indexOf("\xFF\xD8"), 0);
        if (source.startByte > 0 && errorReporter)
        {
            errorReporter->reportRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("Malformed data while reading JPEG stream. %1 bytes skipped.").arg(source.startByte));
        }

        auto fillInputBufferMethod = [](j_decompress_ptr decompress) -> boolean
        {
            PDFJPEGDCTSource* source = reinterpret_cast<PDFJPEGDCTSource*>(decompress->src);

            if (!source->sourceManager.next_input_byte)
            {
                const QByteArray* buffer = source->buffer;
                source->sourceManager.next_input_byte = reinterpret_cast<const JOCTET*>(buffer->constData());
                source->sourceManager.bytes_in_buffer = buffer->size();
                source->sourceManager.next_input_byte += source->startByte;
                source->sourceManager.bytes_in_buffer -= source->startByte;
                return TRUE;
            }

            // The data end before an EOI marker: a source returning FALSE would suspend libjpeg
            // (jpeg_read_scanlines returns no row), so it gets EOI and recovers by itself
            source->isEndOfDataReached = true;
            source->sourceManager.next_input_byte = PDFImageHelper::END_OF_IMAGE;
            source->sourceManager.bytes_in_buffer = sizeof(PDFImageHelper::END_OF_IMAGE);
            return TRUE;
        };

        auto skipInputDataMethod = [](j_decompress_ptr decompress, long num_bytes)
        {
            PDFJPEGDCTSource* source = reinterpret_cast<PDFJPEGDCTSource*>(decompress->src);

            const size_t skippedBytes = qMin(source->sourceManager.bytes_in_buffer, static_cast<size_t>(num_bytes));
            source->sourceManager.next_input_byte += skippedBytes;
            source->sourceManager.bytes_in_buffer -= skippedBytes;
        };

        source.sourceManager.bytes_in_buffer = 0;
        source.sourceManager.next_input_byte = nullptr;
        source.sourceManager.init_source = [](j_decompress_ptr) { };
        source.sourceManager.fill_input_buffer = fillInputBufferMethod;
        source.sourceManager.skip_input_data = skipInputDataMethod;
        source.sourceManager.resync_to_restart = jpeg_resync_to_restart;
        source.sourceManager.term_source = [](j_decompress_ptr) { };

        int headerState = JPEG_SUSPENDED;
        callCodec([&]()
        {
            jpeg_create_decompress(&codec);
            codec.src = reinterpret_cast<jpeg_source_mgr*>(&source);
            headerState = jpeg_read_header(&codec, TRUE);
        });

        if (headerState == JPEG_HEADER_OK)
        {
            // Determine color transform
            if (codec.saw_Adobe_marker)
            {
                colorTransform = codec.Adobe_transform;
            }

            // Set the input transform
            if (colorTransform > -1)
            {
                switch (codec.num_components)
                {
                    case 3:
                    {
                        codec.jpeg_color_space = colorTransform ? JCS_YCbCr : JCS_RGB;
                        break;
                    }

                    case 4:
                    {
                        codec.jpeg_color_space = colorTransform ? JCS_YCCK : JCS_CMYK;
                        break;
                    }

                    default:
                        break;
                }
            }

            // The size comes from the header of the data, not from /Width and /Height: it is checked
            // before jpeg_start_decompress allocates its working memory, and again as it started
            callCodec([&]() { jpeg_calc_output_dimensions(&codec); });
            PDFImageHelper::checkDecodedSize(&codec);
            callCodec([&]() { jpeg_start_decompress(&codec); });
            PDFImageHelper::checkDecodedSize(&codec);

            // Below the limits a row fits into JDIMENSION and the buffer into qsizetype
            const qsizetype rowStride = qsizetype(codec.output_width) * qsizetype(codec.output_components);
            const unsigned int width = codec.output_width;
            const unsigned int height = codec.output_height;
            const unsigned int components = codec.output_components;
            const unsigned int bitsPerComponent =  8;
            QByteArray buffer(rowStride * qsizetype(height), 0);

            callCodec([&codec, samples = reinterpret_cast<JSAMPLE*>(buffer.data()), rowStride, height]()
            {
                for (qsizetype row = 0; row < qsizetype(height); ++row)
                {
                    // No row only if libjpeg suspended, which the source never lets it do; the loop
                    // ends then too, and jpeg_finish_decompress refuses the image (too few scanlines)
                    JSAMPROW rowSamples = samples + row * rowStride;
                    if (jpeg_read_scanlines(&codec, &rowSamples, 1) != 1)
                    {
                        break;
                    }
                }

                jpeg_finish_decompress(&codec);
            });
            image.m_imageData = PDFImageData(components, bitsPerComponent, width, height, static_cast<unsigned int>(rowStride), maskingType, qMove(buffer), qMove(mask), qMove(decode), qMove(matte));

            if (source.isEndOfDataReached && errorReporter)
            {
                errorReporter->reportRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("Malformed data while reading JPEG stream. The data end before the end of image marker."));
            }
        }
    }
    else if (imageFilterName == "JPXDecode")
    {
        if (!colorSpace && !imageMask)
        {
            // ISO 32000-2, Table 87: the color space of the data is used, Decode is ignored
            decode.clear();
        }

        PDFJPEG2000ImageData imageData;
        imageData.byteArray = &content;
        imageData.position = 0;

        auto warningCallback = [](const char* message, void* userData)
        {
            PDFJPEG2000ImageData* data = reinterpret_cast<PDFJPEG2000ImageData*>(userData);
            data->errors.push_back(PDFRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("JPEG 2000 Warning: %1").arg(QString::fromLatin1(message))));
        };

        auto errorCallback = [](const char* message, void* userData)
        {
            PDFJPEG2000ImageData* data = reinterpret_cast<PDFJPEG2000ImageData*>(userData);
            data->errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("JPEG 2000 Error: %1").arg(QString::fromLatin1(message))));
        };

        opj_dparameters_t decompressParameters;
        opj_set_default_decoder_parameters(&decompressParameters);

        const bool isIndexed = dynamic_cast<const PDFIndexedColorSpace*>(image.m_colorSpace.data());
        if (isIndexed)
        {
            // What is this flag for? When we have indexed color space, we do not want to resolve index to color
            // using the color map in the image. Instead of that, we just get indices and resolve them using
            // our color space.
            decompressParameters.flags |= OPJ_DPARAMETERS_IGNORE_PCLR_CMAP_CDEF_FLAG;
        }

        constexpr CODEC_FORMAT formats[] = { OPJ_CODEC_J2K, OPJ_CODEC_JP2, OPJ_CODEC_JPT, OPJ_CODEC_JPP, OPJ_CODEC_JPX };
        for (CODEC_FORMAT format : formats)
        {
            opj_codec_t* codec = opj_create_decompress(format);

            if (!codec)
            {
                // Codec is not present
                continue;
            }

            opj_set_warning_handler(codec, warningCallback, &imageData);
            opj_set_error_handler(codec, errorCallback, &imageData);

            opj_stream_t* opjStream = opj_stream_create(content.size(), OPJ_TRUE);
            opj_stream_set_user_data(opjStream, &imageData, nullptr);
            opj_stream_set_user_data_length(opjStream, content.size());
            opj_stream_set_read_function(opjStream, &PDFJPEG2000ImageData::read);
            opj_stream_set_seek_function(opjStream, &PDFJPEG2000ImageData::seek);
            opj_stream_set_skip_function(opjStream, &PDFJPEG2000ImageData::skip);

            // Reset the stream position, clear the data
            imageData.position = 0;
            imageData.errors.clear();

            opj_image_t* jpegImage = nullptr;
            bool isSizeRefused = false;

            // Setup the decoder
            if (opj_setup_decoder(codec, &decompressParameters))
            {
                // Try to read the header

                if (opj_read_header(opjStream, codec, &jpegImage))
                {
                    // The size comes from the header of the codestream, not from /Width and /Height: it is
                    // checked before opj_decode allocates the samples of the components
                    const QString sizeError = PDFImageHelper::checkJPEG2000Size(jpegImage);
                    if (!sizeError.isEmpty())
                    {
                        isSizeRefused = true;
                        imageData.errors.push_back(PDFRenderError(RenderErrorType::Error, sizeError));
                    }
                    else if (opj_set_decode_area(codec, jpegImage, decompressParameters.DA_x0, decompressParameters.DA_y0, decompressParameters.DA_x1, decompressParameters.DA_y1))
                    {
                        if (opj_decode(codec, opjStream, jpegImage))
                        {
                            if (opj_end_decompress(codec, opjStream))
                            {

                            }
                        }
                    }
                }
            }

            opj_stream_destroy(opjStream);
            opj_destroy_codec(codec);

            opjStream = nullptr;
            codec = nullptr;

            if (jpegImage && isSizeRefused)
            {
                // Nothing was decoded, the error is in the list. The header was read, so the format is
                // recognized: no other format reads it (a codestream begins with SOC, a JP2 file with
                // its signature box)
                opj_image_destroy(jpegImage);
                break;
            }

            // If we have a valid image, then adjust it
            if (jpegImage)
            {
                // This image type can have color space defined in the data (definition of color space in PDF
                // is only optional). So, if we doesn't have a color space, then we must determine it from the data.
                if (!image.m_colorSpace && !imageMask)
                {
                    switch (jpegImage->color_space)
                    {
                        case OPJ_CLRSPC_SRGB:
                            image.m_colorSpace.reset(new PDFDeviceRGBColorSpace());
                            break;

                        case OPJ_CLRSPC_GRAY:
                            image.m_colorSpace.reset(new PDFDeviceGrayColorSpace());
                            break;

                        case OPJ_CLRSPC_CMYK:
                            image.m_colorSpace.reset(new PDFDeviceCMYKColorSpace());
                            break;

                        case OPJ_CLRSPC_UNKNOWN:
                        case OPJ_CLRSPC_UNSPECIFIED:
                            // 7.4.9: a device space by the number of the ordinary channels; it is also the alternate space of a profile of the data
                            image.m_colorSpace = PDFImageHelper::createJPEG2000ColorSpace(jpegImage);
                            break;

                        default:
                            break;
                    }

                    if (!image.m_colorSpace)
                    {
                        imageData.errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Unknown color space for JPEG 2000 image.")));
                    }

                    // Jakub Melka: Try to use ICC profile, if image has it
                    if (jpegImage->icc_profile_buf && jpegImage->icc_profile_len > 0 && image.m_colorSpace)
                    {
                        QByteArray iccProfileData(reinterpret_cast<const char*>(jpegImage->icc_profile_buf), jpegImage->icc_profile_len);
                        const PDFICCBasedColorSpace::Ranges ranges = PDFICCBasedColorSpace::getProfileRanges(iccProfileData, image.m_colorSpace->getColorComponentCount());
                        image.m_colorSpace.reset(new PDFICCBasedColorSpace(image.m_colorSpace, ranges, qMove(iccProfileData), PDFObjectReference()));
                    }
                }

                // First we must check, if all components are valid (i.e has same width/height/precision).
                // The components are read after opj_decode: a palette of a JP2 file (pclr) may have
                // replaced them, so their number, sizes and precision are not those of the header.

                std::vector<OPJ_UINT32> ordinaryComponents;
                std::vector<OPJ_UINT32> alphaComponents;

                bool valid = jpegImage->numcomps > 0 && jpegImage->comps;
                bool isRefused = false;     // The image is refused, the error is in the list
                const OPJ_UINT32 componentCount = valid ? jpegImage->numcomps : 0;
                ordinaryComponents.reserve(componentCount);
                for (OPJ_UINT32 i = 0; i < componentCount; ++i)
                {
                    if (jpegImage->comps[0].w != jpegImage->comps[i].w ||
                        jpegImage->comps[0].h != jpegImage->comps[i].h ||
                        jpegImage->comps[0].prec != jpegImage->comps[i].prec ||
                        jpegImage->comps[0].sgnd != jpegImage->comps[i].sgnd)
                    {
                        valid = false;
                        break;
                    }
                    else if (!jpegImage->comps[i].data)
                    {
                        // A decoded component has its w x h samples (openjpeg allocates them so); a component
                        // without them was not decoded (opj_decode failed)
                        imageData.errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("JPEG 2000 image has no decoded data.")));
                        isRefused = true;
                        break;
                    }
                    else
                    {
                        // Fill in ordinary component, or alpha component
                        if (!jpegImage->comps[i].alpha)
                        {
                            ordinaryComponents.push_back(i);
                        }
                        else
                        {
                            alphaComponents.push_back(i);
                        }
                    }
                }

                if (valid && !isRefused && (jpegImage->comps[0].prec < 1 || jpegImage->comps[0].prec > 31))
                {
                    // A palette (pclr) may declare up to 128 bits of a channel; openjpeg decodes at most 31,
                    // the shifts below are defined up to them
                    imageData.errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid precision of JPEG 2000 image (%1 bits).").arg(jpegImage->comps[0].prec)));
                    isRefused = true;
                }

                if (valid && !image.m_colorSpace && !imageMask)
                {
                    // An unknown color space of the data: the error is in the list already
                    isRefused = true;
                }

                if (isRefused)
                {
                    valid = false;
                }
                else if (valid)
                {
                    // An image mask has one component and no color space (7.4.9)
                    const size_t colorSpaceComponentCount = imageMask ? 1 : image.m_colorSpace->getColorComponentCount();
                    const bool hasAlphaChannel = !alphaComponents.empty();

                    if (colorSpaceComponentCount < ordinaryComponents.size())
                    {
                        // We have too much ordinary components
                        imageData.errors.push_back(PDFRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("JPEG 2000 image has too much non-alpha channels. Ignoring %1 channels.").arg(ordinaryComponents.size() - colorSpaceComponentCount)));
                    }

                    if (alphaComponents.size() > 1)
                    {
                        // We support only one alpha channel component
                        imageData.errors.push_back(PDFRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("JPEG 2000 image has too much alpha channels. Ignoring %1 alpha channels.").arg(alphaComponents.size() - 1)));
                    }

                    const OPJ_UINT32 w = jpegImage->comps[0].w;
                    const OPJ_UINT32 h = jpegImage->comps[0].h;
                    const OPJ_UINT32 prec = jpegImage->comps[0].prec;
                    const OPJ_UINT32 sgnd = jpegImage->comps[0].sgnd;

                    // 1 <= prec <= 31 (checked above)
                    const PDFJPEG2000Samples samples(prec, sgnd, isIndexed, imageMask);
                    samples.convertColorKey(mask);
                    samples.convertDecode(decode);

                    const size_t ordinaryComponentCount = ordinaryComponents.size();
                    const unsigned int components = static_cast<unsigned int>(qMin(ordinaryComponentCount, colorSpaceComponentCount));
                    const unsigned int bitsPerComponent = samples.getBitsPerComponent();
                    const bool isAlphaUsed = hasAlphaChannel && !imageMask && (sMaskInData == 1 || sMaskInData == 2);

                    // The size of the decoded components (64 bits, the shared limits); below the limits every
                    // size and index of the buffers fits into qsizetype
                    quint64 rowBytes = 0;
                    quint64 dataBytes = 0;
                    quint64 alphaRowBytes = 0;
                    quint64 alphaDataBytes = 0;
                    if ((components > 0 && !PDFImageHelper::computeDataSize(w, h, quint64(components) * bitsPerComponent, rowBytes, dataBytes)) ||
                        (isAlphaUsed && !PDFImageHelper::computeDataSize(w, h, bitsPerComponent, alphaRowBytes, alphaDataBytes)))
                    {
                        imageData.errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("JPEG 2000 image is too large (%1 x %2 pixels, %3 components).").arg(w).arg(h).arg(componentCount)));
                        valid = false;
                    }
                    else
                    {
                        // Every component read has w x h samples (all components have the size of the first,
                        // checked above), the rows of the buffer have w x components samples
                        const auto createData = [&samples, jpegImage, w, h](const std::vector<OPJ_UINT32>& usedComponents, quint64 size, quint64 stride)
                        {
                            QByteArray data(qsizetype(size), 0);
                            unsigned char* target = reinterpret_cast<unsigned char*>(data.data());
                            for (size_t i = 0; i < usedComponents.size(); ++i)
                            {
                                const OPJ_INT32* source = jpegImage->comps[usedComponents[i]].data;
                                for (OPJ_UINT32 row = 0; row < h; ++row)
                                {
                                    samples.convertRow(target + quint64(row) * stride, source + quint64(row) * w, i, usedComponents.size(), w);
                                }
                            }
                            return data;
                        };
                        ordinaryComponents.resize(components);
                        QByteArray imageDataBuffer = createData(ordinaryComponents, dataBytes, rowBytes);

                        image.m_imageData = PDFImageData(components, bitsPerComponent, w, h, static_cast<unsigned int>(rowBytes), maskingType, qMove(imageDataBuffer), qMove(mask), qMove(decode), qMove(matte));
                        valid = image.m_imageData.isValid();

                        // Handle the alpha channel buffer - create soft mask. If SMaskInData equals to 1, then alpha channel is used.
                        // If SMaskInData equals to 2, then premultiplied alpha channel is used.
                        if (valid && isAlphaUsed)
                        {
                            QByteArray alphaDataBuffer = createData({ alphaComponents.front() }, alphaDataBytes, alphaRowBytes);

                            if (sMaskInData == 2)
                            {
                                matte.resize(components, 0.0);
                            }

                            image.m_softMask = PDFImageData(1, bitsPerComponent, w, h, static_cast<unsigned int>(alphaRowBytes), PDFImageData::MaskingType::None, qMove(alphaDataBuffer), { }, { }, qMove(matte));
                            image.m_imageData.setMaskingType(PDFImageData::MaskingType::SoftMask);
                            image.m_isSoftMaskInterpolated = image.m_interpolate;
                            image.m_isExplicitMask = false;
                        }
                    }
                }
                else
                {
                    // Easiest way is to just add errors to the error list
                    imageData.errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Incompatible color components for JPEG 2000 image.")));
                }

                opj_image_destroy(jpegImage);

                // The image is decoded or refused. The header was read, so the format is recognized: no
                // other format reads it (a codestream begins with SOC, a JP2 file with its signature box)
                break;
            }
        }

        // Report errors, if we have any
        if (!imageData.errors.empty())
        {
            for (const PDFRenderError& error : imageData.errors)
            {
                QString message = error.message.simplified().trimmed();
                if (error.type == RenderErrorType::Error)
                {
                    throw PDFRendererException(error.type, message);
                }
                else
                {
                    errorReporter->reportRenderError(error.type, message);
                }
            }
        }
    }
    else if (imageFilterName == "CCITTFaxDecode" || imageFilterName == "CCF")
    {
        if (!filterParamsDictionary)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid parameters for filter CCITT fax decode."));
        }

        PDFCCITTFaxDecoderParameters parameters;
        parameters.maskingType = maskingType;

        parameters.K = loader.readIntegerFromDictionary(filterParamsDictionary, "K", 0);
        parameters.hasEndOfLine = loader.readBooleanFromDictionary(filterParamsDictionary, "EndOfLine", false);
        parameters.hasEncodedByteAlign = loader.readBooleanFromDictionary(filterParamsDictionary, "EncodedByteAlign", false);
        parameters.columns = loader.readIntegerFromDictionary(filterParamsDictionary, "Columns", 1728);
        parameters.rows = loader.readIntegerFromDictionary(filterParamsDictionary, "Rows", 0);
        parameters.hasEndOfBlock = loader.readBooleanFromDictionary(filterParamsDictionary, "EndOfBlock", true);
        parameters.hasBlackIsOne = loader.readBooleanFromDictionary(filterParamsDictionary, "BlackIs1", false);
        parameters.damagedRowsBeforeError = loader.readIntegerFromDictionary(filterParamsDictionary, "DamagedRowsBeforeError", 0);
        parameters.decode = !decode.empty() ? qMove(decode) : std::vector<PDFReal>({ 0.0, 1.0 });

        QByteArray imageDataBuffer = document->getDecodedStream(stream);
        PDFCCITTFaxDecoder decoder(&imageDataBuffer, parameters);
        image.m_imageData = decoder.decode();
    }
    else if (imageFilterName == "JBIG2Decode")
    {
        QByteArray data = document->getDecodedStream(stream);
        QByteArray globalData;
        if (filterParamsDictionary)
        {
            const PDFObject& globalDataObject = document->getObject(filterParamsDictionary->get("JBIG2Globals"));
            if (globalDataObject.isStream())
            {
                globalData = document->getDecodedStream(globalDataObject.getStream());
            }
        }

        PDFJBIG2Decoder decoder(qMove(data), qMove(globalData), errorReporter);
        image.m_imageData = decoder.decode(maskingType);
        image.m_imageData.setDecode(!decode.empty() ? qMove(decode) : std::vector<PDFReal>({ 0.0, 1.0 }));
    }
    else if (colorSpace || isSoftMask)
    {
        // We treat data as binary maybe compressed stream (for example by Flate/LZW method), but data can also be not compressed.
        // An image mask (an explicit /Mask, which is read here with the gray color space): ISO 32000-2,
        // Table 87 - /BitsPerComponent is optional for it and is 1
        const unsigned int components = static_cast<unsigned int>(colorSpace->getColorComponentCount());
        const unsigned int bitsPerComponent = static_cast<unsigned int>(loader.readIntegerFromDictionary(dictionary, "BitsPerComponent", imageMask ? 1 : 8));
        const unsigned int width = static_cast<unsigned int>(loader.readIntegerFromDictionary(dictionary, "Width", 0));
        const unsigned int height = static_cast<unsigned int>(loader.readIntegerFromDictionary(dictionary, "Height", 0));

        if (bitsPerComponent < 1 || bitsPerComponent > 32)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid number of bits per component (%1).").arg(bitsPerComponent));
        }

        if (width == 0 || height == 0)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid size of image (%1x%2)").arg(width).arg(height));
        }

        // The stride and the size in 64 bits, compared with the decoded data. The data of an image are
        // refused when they are shorter (its rows were read out of the data, an error, before too);
        // a soft mask is padded by zeros, its rows were copied from behind the buffer before.
        QByteArray imageDataBuffer = document->getDecodedStream(stream);
        const unsigned int stride = PDFImageHelper::prepareRawData(imageDataBuffer, components, bitsPerComponent, width, height, isSoftMask, errorReporter);
        image.m_imageData = PDFImageData(components, bitsPerComponent, width, height, stride, maskingType, qMove(imageDataBuffer), qMove(mask), qMove(decode), qMove(matte));
    }
    else if (imageMask)
    {
        // If ImageMask is set to true, then "BitsPerComponent" should have always value of 1.
        // If this entry is not specified, then the value should be implicitly 1.
        const unsigned int bitsPerComponent = static_cast<unsigned int>(loader.readIntegerFromDictionary(dictionary, "BitsPerComponent", 1));

        if (bitsPerComponent != 1)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid number bits of image mask (should be 1 bit instead of %1 bits).").arg(bitsPerComponent));
        }

        const unsigned int width = static_cast<unsigned int>(loader.readIntegerFromDictionary(dictionary, "Width", 0));
        const unsigned int height = static_cast<unsigned int>(loader.readIntegerFromDictionary(dictionary, "Height", 0));

        if (width == 0 || height == 0)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid size of image (%1x%2)").arg(width).arg(height));
        }

        // The stride and the size in 64 bits; shorter data are refused (an error, as their rows were before)
        QByteArray imageDataBuffer = document->getDecodedStream(stream);
        const unsigned int stride = PDFImageHelper::prepareRawData(imageDataBuffer, 1, bitsPerComponent, width, height, false, errorReporter);
        image.m_imageData = PDFImageData(1, bitsPerComponent, width, height, stride, maskingType, qMove(imageDataBuffer), qMove(mask), qMove(decode), qMove(matte));
    }

    // Samples of an image without the entry Decode are not fractions of 1 in a color space, which has
    // other ranges of its color components (ISO 32000-2, Table 88). The consumers of the samples
    // get the decode array then.
    if (image.m_colorSpace && !imageMask && image.m_imageData.getDecode().empty() &&
        image.m_colorSpace->getColorSpace() != PDFAbstractColorSpace::ColorSpace::Indexed && !image.m_colorSpace->isDefaultDecode01())
    {
        image.m_imageData.setDecode(image.m_colorSpace->getDefaultDecode(image.m_imageData.getBitsPerComponent()));
    }

    // Every consumer of the samples relies on it (the decoders of CCITT and JBIG2 and the branches
    // above build them so, this is the check of all of them)
    PDFImageHelper::checkImageData(image.m_imageData);
    PDFImageHelper::checkImageData(image.m_softMask);

    return image;
}

std::shared_ptr<const std::array<uchar, 256>> PDFImage::createGrayTable(const PDFCMS* cms)
{
    if (!cms)
    {
        return nullptr;
    }

    std::vector<float> colors(256);
    for (int i = 0; i < 256; ++i)
    {
        colors[i] = float(i) / 255.0f;
    }

    std::array<unsigned char, 256 * 3> shown{};
    PDFRenderErrorReporterDummy reporter;
    PDFDeviceGrayColorSpace().fillRGBBuffer(colors, shown.data(), RenderingIntent::RelativeColorimetric, cms, &reporter);

    std::shared_ptr<std::array<uchar, 256>> table = std::make_shared<std::array<uchar, 256>>();
    bool isIdentity = true;
    for (int tone = 0; tone < 256; ++tone)
    {
        // The closest shown tone; of equally close samples the one closest to the tone
        int bestSample = tone;
        int bestDistance = std::numeric_limits<int>::max();
        for (int sample = 0; sample < 256; ++sample)
        {
            const int distance = std::abs(qGray(shown[sample * 3], shown[sample * 3 + 1], shown[sample * 3 + 2]) - tone);
            if (distance < bestDistance || (distance == bestDistance && std::abs(sample - tone) < std::abs(bestSample - tone)))
            {
                bestDistance = distance;
                bestSample = sample;
            }
        }
        (*table)[tone] = uchar(bestSample);
        isIdentity = isIdentity && bestSample == tone;
    }
    return isIdentity ? nullptr : table;
}

bool PDFImage::isDeviceRGBShownExactly(const PDFCMS* cms)
{
    if (!cms)
    {
        return true;
    }

    static constexpr int GRID = 5;
    static constexpr int TOLERANCE = 3;
    std::vector<float> colors;
    colors.reserve(GRID * GRID * GRID * 3);
    for (int r = 0; r < GRID; ++r)
    {
        for (int g = 0; g < GRID; ++g)
        {
            for (int b = 0; b < GRID; ++b)
            {
                colors.push_back(float(r) / float(GRID - 1));
                colors.push_back(float(g) / float(GRID - 1));
                colors.push_back(float(b) / float(GRID - 1));
            }
        }
    }

    std::vector<unsigned char> shown(colors.size());
    PDFRenderErrorReporterDummy reporter;
    PDFDeviceRGBColorSpace().fillRGBBuffer(colors, shown.data(), RenderingIntent::RelativeColorimetric, cms, &reporter);
    for (size_t i = 0; i < colors.size(); ++i)
    {
        if (std::abs(int(shown[i]) - int(colors[i] * 255.0f + 0.5f)) > TOLERANCE)
        {
            return false;
        }
    }
    return true;
}

PDFStream PDFImage::createStreamFromImage(const QImage& image,
                                          const ImageEncodeOptions& options,
                                          PDFRenderErrorReporter* reporter)
{
    PDFRenderErrorReporterDummy dummyReporter;
    if (!reporter)
    {
        reporter = &dummyReporter;
    }

    PreparedImageData prepared = prepareImageData(image, options, reporter);

    // The JBIG2 decoder limits the width and the height of a bitmap. An image exceeding
    // the limit is coded by the fax coding instead - it is lossless as well and it has
    // no such limit - because a stream, which cannot be read back, is worthless.
    ImageCompression compression = options.compression;

    if (compression == ImageCompression::JBIG2 && !PDFJBIG2Encoder::isSizeSupported(prepared.width, prepared.height))
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Warning,
            PDFTranslationContext::tr("Image of the size %1 x %2 is too large for the JBIG2 coding; the CCITT fax coding is used instead.").arg(prepared.width).arg(prepared.height));
        compression = ImageCompression::CCITTGroup4;
    }

    QByteArray encodedData;

    switch (compression)
    {
        case ImageCompression::Flate:
        {
            if (options.enablePngPredictor)
            {
                QByteArray predictorBuffer = createPngPredictorBuffer(prepared, true);
                encodedData = PDFFlateDecodeFilter::compress(predictorBuffer);
            }
            else
            {
                encodedData = PDFFlateDecodeFilter::compress(prepared.pixels);
            }
            break;
        }

        case ImageCompression::RunLength:
            encodedData = encodeRunLength(prepared.pixels);
            break;

        case ImageCompression::JPEG:
            encodedData = encodeJPEG(prepared, options.jpegQuality);
            break;

        case ImageCompression::JPEG2000:
            encodedData = encodeJPEG2000(prepared, options.jpeg2000Rate, reporter);
            break;

        case ImageCompression::CCITTGroup4:
        {
            PDFCCITTFaxEncoderParameters parameters;
            parameters.K = -1;
            PDFCCITTFaxEncoder encoder(createBitonalBitmapView(prepared), parameters);
            encodedData = encoder.encode();
            break;
        }

        case ImageCompression::JBIG2:
        {
            PDFJBIG2Encoder encoder(createBitonalBitmapView(prepared), PDFJBIG2EncoderParameters());
            encodedData = encoder.encodeEmbeddedStream();
            break;
        }
    }

    if (encodedData.isEmpty())
    {
        throw PDFException(PDFTranslationContext::tr("Encoded image stream is empty."));
    }

    PDFDictionaryBuilder dictionary;
    dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    dictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
    dictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(prepared.width));
    dictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(prepared.height));
    dictionary.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(prepared.bitsPerComponent));

    const char* filterName = nullptr;
    switch (compression)
    {
        case ImageCompression::Flate:
            filterName = "FlateDecode";
            break;

        case ImageCompression::RunLength:
            filterName = "RunLengthDecode";
            break;

        case ImageCompression::JPEG:
            filterName = "DCTDecode";
            break;

        case ImageCompression::JPEG2000:
            filterName = "JPXDecode";
            break;

        case ImageCompression::CCITTGroup4:
            filterName = "CCITTFaxDecode";
            break;

        case ImageCompression::JBIG2:
            filterName = "JBIG2Decode";
            break;
    }

    dictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_FILTER), PDFObject::createName(filterName));

    const char* colorSpaceName = (prepared.components == 3) ? COLOR_SPACE_NAME_DEVICE_RGB : COLOR_SPACE_NAME_DEVICE_GRAY;
    dictionary.addEntry(PDFInplaceOrMemoryString("ColorSpace"), PDFObject::createName(colorSpaceName));

    if (!prepared.decode.empty())
    {
        PDFArrayBuilder decodeArray;
        for (PDFReal value : prepared.decode)
        {
            decodeArray.appendItem(PDFObject::createReal(value));
        }

        dictionary.addEntry(PDFInplaceOrMemoryString("Decode"),
                            PDFObject::createArray(std::move(decodeArray)));
    }

    if (compression == ImageCompression::CCITTGroup4)
    {
        // The default values of the other parameters of the filter match the encoder -
        // the black pixel is 0, the data are terminated by the end-of-block code, there
        // are no end-of-line codes and the rows are not byte aligned
        PDFDictionaryBuilder decodeParams;
        decodeParams.addEntry(PDFInplaceOrMemoryString("K"), PDFObject::createInteger(-1));
        decodeParams.addEntry(PDFInplaceOrMemoryString("Columns"), PDFObject::createInteger(prepared.width));
        decodeParams.addEntry(PDFInplaceOrMemoryString("Rows"), PDFObject::createInteger(prepared.height));

        dictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_DECODE_PARMS),
                            PDFObject::createDictionary(std::move(decodeParams)));
    }

    if (compression == ImageCompression::Flate && options.enablePngPredictor)
    {
        PDFDictionaryBuilder decodeParams;
        decodeParams.addEntry(PDFInplaceOrMemoryString("Predictor"), PDFObject::createInteger(15));
        decodeParams.addEntry(PDFInplaceOrMemoryString("Columns"), PDFObject::createInteger(prepared.width));
        decodeParams.addEntry(PDFInplaceOrMemoryString("Colors"), PDFObject::createInteger(prepared.components));
        decodeParams.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(prepared.bitsPerComponent));

        dictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_DECODE_PARMS),
                            PDFObject::createDictionary(std::move(decodeParams)));
    }

    dictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(encodedData.size()));

    return PDFStream(std::move(dictionary), std::move(encodedData));
}

QImage PDFImage::getImage(const PDFCMS* cms,
                          PDFRenderErrorReporter* reporter,
                          const PDFOperationControl* operationControl) const
{
    const bool isImageMask = m_imageData.getMaskingType() == PDFImageData::MaskingType::ImageMask;
    if (m_colorSpace && !isImageMask)
    {
        return m_colorSpace->getImage(m_imageData, m_softMask, cms, m_renderingIntent, reporter, operationControl);
    }
    else if (isImageMask)
    {
        if (m_imageData.getBitsPerComponent() != 1)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid number bits of image mask (should be 1 bit instead of %1 bits).").arg(m_imageData.getBitsPerComponent()));
        }

        if (m_imageData.getWidth() == 0 || m_imageData.getHeight() == 0)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid size of image (%1x%2)").arg(m_imageData.getWidth()).arg(m_imageData.getHeight()));
        }

        QImage image(m_imageData.getWidth(), m_imageData.getHeight(), QImage::Format_Alpha8);
        PDFAbstractColorSpace::checkImageAllocated(image);

        const bool flip01 = !m_imageData.getDecode().empty() && qFuzzyCompare(m_imageData.getDecode().front(), 1.0);
        PDFBitReader reader(&m_imageData.getData(), m_imageData.getBitsPerComponent());

        for (unsigned int i = 0, rowCount = m_imageData.getHeight(); i < rowCount; ++i)
        {
            reader.seek(i * m_imageData.getStride());
            unsigned char* outputLine = image.scanLine(i);

            for (unsigned int j = 0; j < m_imageData.getWidth(); ++j)
            {
                const bool transparent = flip01 != static_cast<bool>(reader.read());
                *outputLine++ = transparent ? 0x00 : 0xFF;
            }
        }

        return image;
    }

    return QImage();
}

bool PDFImage::canBeConvertedToMonochromatic(const QImage& image)
{
    if (image.format() == QImage::Format_Grayscale8)
    {
        // Gray samples are always opaque
        for (int y = 0; y < image.height(); ++y)
        {
            const uchar* row = image.constScanLine(y);
            for (int x = 0; x < image.width(); ++x)
            {
                if (row[x] != 0 && row[x] != 255)
                {
                    return false;
                }
            }
        }
        return true;
    }

    // The conversion does not copy the image, if it is already in the format
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    constexpr QRgb black = 0xFF000000;
    constexpr QRgb white = 0xFFFFFFFF;
    for (int y = 0; y < argb.height(); ++y)
    {
        const QRgb* row = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x)
        {
            if (row[x] != black && row[x] != white)
            {
                return false;
            }
        }
    }
    return true;
}

OPJ_SIZE_T PDFJPEG2000ImageData::read(void* p_buffer, OPJ_SIZE_T p_nb_bytes, void* p_user_data)
{
    PDFJPEG2000ImageData* data = reinterpret_cast<PDFJPEG2000ImageData*>(p_user_data);

    // Remaining length
    OPJ_OFF_T length = static_cast<OPJ_OFF_T>(data->byteArray->size()) - data->position;

    if (length < 0)
    {
        length = 0;
    }

    if (length > static_cast<OPJ_OFF_T>(p_nb_bytes))
    {
        length = static_cast<OPJ_OFF_T>(p_nb_bytes);
    }

    if (length > 0)
    {
        std::memcpy(p_buffer, data->byteArray->constData() + data->position, length);
        data->position += length;
    }

    if (length == 0)
    {
        return (OPJ_SIZE_T) - 1;
    }

    return length;
}

OPJ_BOOL PDFJPEG2000ImageData::seek(OPJ_OFF_T p_nb_bytes, void* p_user_data)
{
    PDFJPEG2000ImageData* data = reinterpret_cast<PDFJPEG2000ImageData*>(p_user_data);

    // The position is unsigned: a negative one would make read() copy from before the data
    if (p_nb_bytes < 0 || p_nb_bytes >= data->byteArray->size())
    {
        return OPJ_FALSE;
    }

    data->position = p_nb_bytes;
    return OPJ_TRUE;
}

OPJ_OFF_T PDFJPEG2000ImageData::skip(OPJ_OFF_T p_nb_bytes, void* p_user_data)
{
    PDFJPEG2000ImageData* data = reinterpret_cast<PDFJPEG2000ImageData*>(p_user_data);

    // Remaining length
    OPJ_OFF_T length = static_cast<OPJ_OFF_T>(data->byteArray->size()) - data->position;

    if (length < 0)
    {
        length = 0;
    }

    if (length > static_cast<OPJ_OFF_T>(p_nb_bytes))
    {
        length = static_cast<OPJ_OFF_T>(p_nb_bytes);
    }

    data->position += length;
    return length;
}

PDFAlternateImage PDFAlternateImage::parse(const PDFObjectStorage* storage, PDFObject object)
{
    PDFAlternateImage result;

    if (const PDFDictionary* dictionary = storage->getDictionaryFromObject(object))
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        result.m_image = loader.readReferenceFromDictionary(dictionary, "Image");
        result.m_oc = loader.readReferenceFromDictionary(dictionary, "OC");
        result.m_defaultForPrinting = loader.readBooleanFromDictionary(dictionary, "DefaultForPrinting", false);
    }

    return result;
}

}   // namespace pdf
