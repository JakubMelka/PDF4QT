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

#ifndef PDFCOLORSPACES_H
#define PDFCOLORSPACES_H

#include "pdfcolor.h"
#include "pdffunction.h"
#include "pdfobject.h"
#include "pdfutils.h"
#include "pdfoperationcontrol.h"

#include <QColor>
#include <QImage>
#include <QMutex>
#include <QSharedPointer>

#include <functional>
#include <set>
#include <utility>
#include <vector>

namespace pdf
{
class PDFCMS;
class PDFArray;
class PDFObject;
class PDFStream;
class PDFPattern;
class PDFDocument;
class PDFDictionary;
class PDFAbstractColorSpace;
class PDFPatternColorSpace;
class PDFRenderErrorReporter;

using PDFColorSpacePointer = QSharedPointer<PDFAbstractColorSpace>;
using PDFColorBuffer = PDFBuffer<PDFColorComponent>;
using PDFConstColorBuffer = PDFBuffer<const PDFColorComponent>;

static constexpr const int COLOR_SPACE_MAX_LEVEL_OF_RECURSION = 12;

static constexpr const char* COLOR_SPACE_DICTIONARY = "ColorSpace";

static constexpr const char* COLOR_SPACE_NAME_DEVICE_GRAY = "DeviceGray";
static constexpr const char* COLOR_SPACE_NAME_DEVICE_RGB = "DeviceRGB";
static constexpr const char* COLOR_SPACE_NAME_DEVICE_CMYK = "DeviceCMYK";

static constexpr const char* COLOR_SPACE_NAME_ABBREVIATION_DEVICE_GRAY = "G";
static constexpr const char* COLOR_SPACE_NAME_ABBREVIATION_DEVICE_RGB = "RGB";
static constexpr const char* COLOR_SPACE_NAME_ABBREVIATION_DEVICE_CMYK = "CMYK";
static constexpr const char* COLOR_SPACE_NAME_ABBREVIATION_CAL_CMYK = "CalCMYK";

static constexpr const char* COLOR_SPACE_NAME_DEFAULT_GRAY = "DefaultGray";
static constexpr const char* COLOR_SPACE_NAME_DEFAULT_RGB = "DefaultRGB";
static constexpr const char* COLOR_SPACE_NAME_DEFAULT_CMYK = "DefaultCMYK";

static constexpr const char* COLOR_SPACE_NAME_CAL_GRAY = "CalGray";
static constexpr const char* COLOR_SPACE_NAME_CAL_RGB = "CalRGB";
static constexpr const char* COLOR_SPACE_NAME_LAB = "Lab";
static constexpr const char* COLOR_SPACE_NAME_ICCBASED = "ICCBased";
static constexpr const char* COLOR_SPACE_NAME_INDEXED = "Indexed";
static constexpr const char* COLOR_SPACE_NAME_SEPARATION = "Separation";
static constexpr const char* COLOR_SPACE_NAME_DEVICE_N = "DeviceN";
static constexpr const char* COLOR_SPACE_NAME_PATTERN = "Pattern";

static constexpr const char* CAL_WHITE_POINT = "WhitePoint";
static constexpr const char* CAL_BLACK_POINT = "BlackPoint";
static constexpr const char* CAL_GAMMA = "Gamma";
static constexpr const char* CAL_MATRIX = "Matrix";

/// Ranges of the components of the spaces Lab and ICCBased
static constexpr const char* COLOR_COMPONENT_RANGE = "Range";

static constexpr const char* ICCBASED_ALTERNATE = "Alternate";
static constexpr const char* ICCBASED_N = "N";

enum class BlackPointCompensationMode
{
    Default,
    ON,
    OFF
};

/// Image raw data - containing data for image. Image data are row-ordered, and by components.
/// So the row can be for 3-components RGB like 'RGBRGBRGB...RGB', where size of row in bytes is 3 * width of image.
class PDF4QTLIBCORESHARED_EXPORT PDFImageData
{
public:

    enum class MaskingType
    {
        None,
        ColorKeyMasking,    ///< Masking by color key
        ImageMask,          ///< Masking by 1-bit image (see "ImageMask" entry in image's dictionary), current color from the graphic state is used to paint an image
        SoftMask,           ///< Image is masked by soft mask
    };

    explicit PDFImageData() :
        m_components(0),
        m_bitsPerComponent(0),
        m_width(0),
        m_height(0),
        m_stride(0),
        m_maskingType(MaskingType::None)
    {

    }

    explicit inline PDFImageData(unsigned int components,
                                 unsigned int bitsPerComponent,
                                 unsigned int width,
                                 unsigned int height,
                                 unsigned int stride,
                                 MaskingType maskingType,
                                 QByteArray data,
                                 std::vector<PDFInteger>&& colorKeyMask,
                                 std::vector<PDFReal>&& decode,
                                 std::vector<PDFReal>&& matte) :
        m_components(components),
        m_bitsPerComponent(bitsPerComponent),
        m_width(width),
        m_height(height),
        m_stride(stride),
        m_maskingType(maskingType),
        m_data(qMove(data)),
        m_colorKeyMask(qMove(colorKeyMask)),
        m_decode(qMove(decode)),
        m_matte(qMove(matte))
    {

    }

    unsigned int getComponents() const { return m_components; }
    unsigned int getBitsPerComponent() const { return m_bitsPerComponent; }
    unsigned int getWidth() const { return m_width; }
    unsigned int getHeight() const { return m_height; }
    unsigned int getStride() const { return m_stride; }
    MaskingType getMaskingType() const { return m_maskingType; }
    const QByteArray& getData() const { return m_data; }
    const std::vector<PDFInteger>& getColorKeyMask() const { return m_colorKeyMask; }
    const std::vector<PDFReal>& getDecode() const { return m_decode; }
    const std::vector<PDFReal>& getMatte() const { return m_matte; }

    void setMaskingType(MaskingType maskingType) { m_maskingType = maskingType; }
    void setDecode(std::vector<PDFReal> decode) { m_decode = qMove(decode); }

    /// Returns number of color channels
    unsigned int getColorChannels() const { return m_components; }

    bool isValid() const { return m_width && m_height && m_components && m_bitsPerComponent; }

    /// Returns the row \p rowIndex, getStride() bytes of the data. Throws PDFException, when they
    /// are not all in the data (in every build).
    const unsigned char* getRow(unsigned int rowIndex) const;

private:
    unsigned int m_components;
    unsigned int m_bitsPerComponent;
    unsigned int m_width;
    unsigned int m_height;
    unsigned int m_stride;
    MaskingType m_maskingType;

    QByteArray m_data;

    /// Mask entry of the image. If it is empty, no color key masking is induced.
    /// If it is not empty, then it should contain 2 x number of color components,
    /// consisting of [ min_0, max_0, min_1, max_1, ... , min_n, max_n ].
    std::vector<PDFInteger> m_colorKeyMask;

    /// Decode array. If it is empty, then no decoding is performed. If it is nonempty,
    /// then contains n pairs of numbers, where n is number of color components. If ImageMask
    /// in the image dictionary is true, then decode array should be [0 1] or [1 0].
    std::vector<PDFReal> m_decode;

    /// Matte color (color, agains which is image preblended, when using soft masking
    /// image (defined for soft masks).
    std::vector<PDFReal> m_matte;
};

using PDFColor3 = std::array<PDFColorComponent, 3>;

/// Matrix for color component multiplication (for example, conversion between some color spaces)
template<size_t Rows, size_t Cols>
class PDFColorComponentMatrix
{
public:
    explicit constexpr inline PDFColorComponentMatrix() : m_values() { }

    template<typename... Components>
    explicit constexpr inline PDFColorComponentMatrix(Components... components) : m_values({ static_cast<PDFColorComponent>(components)... }) { }

    bool operator==(const PDFColorComponentMatrix&) const = default;
    bool operator!=(const PDFColorComponentMatrix&) const = default;

    std::array<PDFColorComponent, Rows> operator*(const std::array<PDFColorComponent, Cols>& color) const
    {
        std::array<PDFColorComponent, Rows> result = { };

        for (size_t row = 0; row < Rows; ++row)
        {
            for (size_t column = 0; column < Cols; ++column)
            {
                result[row] += m_values[row * Cols + column] * color[column];
            }
        }

        return result;
    }

    inline PDFColorComponent getValue(size_t row, size_t column) const
    {
        return m_values[row * Cols + column];
    }
    inline void setValue(size_t row, size_t column, PDFColorComponent value)
    {
        m_values[row * Cols + column] = value;
    }

    void transpose()
    {
        Q_ASSERT(Rows == Cols);

        for (size_t row = 0; row < Rows; ++row)
        {
            for (size_t column = row; column < Cols; ++column)
            {
                const size_t index1 = row * Cols + column;
                const size_t index2 = column * Cols + row;
                std::swap(m_values[index1], m_values[index2]);
            }
        }
    }

    void makeIdentity()
    {
        Q_ASSERT(Rows == Cols);

        m_values = { };

        for (size_t row = 0; row < Rows; ++row)
        {
            const size_t index = row * Cols + row;
            m_values[index] = PDFColorComponent(1.0f);
        }
    }

    void makeDiagonal(auto diagonalItems)
    {
        Q_ASSERT(Rows == Cols);
        Q_ASSERT(diagonalItems.size() == Rows);

        m_values = { };

        for (size_t row = 0; row < Rows; ++row)
        {
            const size_t index = row * Cols + row;
            m_values[index] = diagonalItems[row];
        }
    }

    void multiplyByFactor(PDFColorComponent factor)
    {
        for (auto it = begin(); it != end(); ++it)
        {
            *it *= factor;
        }
    }

    inline typename std::array<PDFColorComponent, Rows * Cols>::iterator begin() { return m_values.begin(); }
    inline typename std::array<PDFColorComponent, Rows * Cols>::iterator end() { return m_values.end(); }

private:
    std::array<PDFColorComponent, Rows * Cols> m_values;
};

template<size_t i, size_t k, size_t j>
static inline PDFColorComponentMatrix<i, j> operator*(const PDFColorComponentMatrix<i, k>& left, const PDFColorComponentMatrix<k, j>& right)
{
    PDFColorComponentMatrix<i, j> result;

    for (size_t ci = 0; ci < i; ++ci)
    {
        for (size_t cj = 0; cj < j; ++cj)
        {
            PDFColorComponent value = 0.0f;

            for (size_t ck = 0; ck < k; ++ck)
            {
                value += left.getValue(ci, ck) * right.getValue(ck, cj);
            }

            result.setValue(ci, cj, value);
        }
    }

    return result;
}

using PDFColorComponentMatrix_3x3 = PDFColorComponentMatrix<3, 3>;

/// Conversions between the device color spaces without color profiles (ISO 32000-2, 10.4.2). They are used, if
/// the color management system doesn't convert the color. Input components are clipped to the range from 0 to 1.
class PDF4QTLIBCORESHARED_EXPORT PDFDeviceColorConversion
{
public:
    PDFDeviceColorConversion() = delete;

    using CMYK = std::array<PDFColorComponent, 4>;

    /// 10.4.2.2
    static PDFColorComponent getGrayFromRGB(const PDFColor3& rgb);

    /// 10.4.2.3
    static CMYK getCMYKFromGray(PDFColorComponent gray);

    /// 10.4.2.3
    static PDFColorComponent getGrayFromCMYK(const CMYK& cmyk);

    /// 10.4.2.4. Black generation and undercolor removal are not supported, both functions
    /// return their input. The result is converted by \p getRGBFromCMYK back to the same color.
    static CMYK getCMYKFromRGB(const PDFColor3& rgb);

    /// 10.4.2.5
    static PDFColor3 getRGBFromCMYK(const CMYK& cmyk);

    /// Returns the color, in which a DeviceCMYK color outside of the page content (for example, a color of an
    /// annotation) is drawn or shown. It is the same color, which the page content has: converted by the color
    /// management system, or by 10.4.2.5, if there is none, or if it doesn't convert the color.
    /// \param cmyk Color
    /// \param cms Color management system (can be nullptr)
    /// \param intent Rendering intent for the color management system (the default one is the one of a new
    ///        graphic state of the page content)
    static QColor getColorFromCMYK(const CMYK& cmyk, const PDFCMS* cms = nullptr, RenderingIntent intent = RenderingIntent::RelativeColorimetric);

    /// Returns the color in the RGB model of Qt. A color of the CMYK model of Qt is converted by 10.4.2.5, Qt
    /// itself uses another formula.
    static QColor getRGBColor(const QColor& color);

    /// Returns the image with the samples converted from DeviceCMYK to RGB by 10.4.2.5, if it is a CMYK image,
    /// otherwise the image itself. The color profile of the image is not used.
    static QImage getRGBImage(const QImage& image);

private:
    static constexpr PDFColorComponent clip01(PDFColorComponent component) { return qBound(0.0f, component, 1.0f); }
};

/// Decoded ICC profile of a stream
struct PDFDecodedICCProfile
{
    QByteArray data;        ///< Decoded data of the profile
    QByteArray checksum;    ///< MD5 checksum of the decoded data
};

/// Cache of the decoded ICC profiles of a document and of their checksums. A single
/// ICC profile is often used by a large number of color spaces (for example, each page
/// of a document has its own color space dictionary, which refers to the same stream
/// with the profile). Decoding of the profile and computing of its checksum for each
/// of these color spaces is expensive, so recently used profiles are stored here.
/// The cache is created at the place, where the pages of a document are processed (next
/// to the font cache), and it is passed to the content processors of all the pages,
/// so a profile is decoded only once. The cache is thread safe.
///
/// The cache belongs to a single version of a document. Decoded data depend not only
/// on the stream, but also on the objects of the document, to which the stream refers
/// (filters and their parameters), and these objects can be different in another version
/// of the document, which shares the stream. So \p setDocument must be called for each
/// new version of the document, before its pages are processed.
class PDF4QTLIBCORESHARED_EXPORT PDFICCProfileCache
{
public:
    explicit PDFICCProfileCache() = default;

    /// Sets the document, whose profiles are stored in the cache. Stored profiles are
    /// removed, also when the same pointer is set again (a pointer cannot tell two versions
    /// of a document apart, a new version can be created at the address of the old one).
    /// \param document Document
    void setDocument(const PDFDocument* document);

    /// Returns the decoded ICC profile of the stream. If the document is not the document
    /// of the cache, then the profile is decoded, and it is not stored in the cache.
    /// \param document Document, which contains the stream
    /// \param streamObject Object with the stream of the ICC profile (not a reference)
    PDFDecodedICCProfile getProfile(const PDFDocument* document, const PDFObject& streamObject) const;

    /// Decodes the ICC profile of the stream and computes its checksum
    /// \param document Document, which contains the stream
    /// \param streamObject Object with the stream of the ICC profile (not a reference)
    static PDFDecodedICCProfile decodeProfile(const PDFDocument* document, const PDFObject& streamObject);

private:
    struct Item
    {
        /// Stream is the key of the cache. The object is stored, so the stream
        /// lives at least as long as the item, and its address cannot be reused
        /// by another stream. Streams and the objects of a document are immutable,
        /// so the same stream always has the same decoded data in the document.
        PDFObject streamObject;
        PDFDecodedICCProfile profile;
    };

    /// Maximal number of stored profiles
    static constexpr size_t CACHE_SIZE = 16;

    mutable QMutex m_mutex;

    /// Document of the stored profiles
    const PDFDocument* m_document = nullptr;

    /// Number of calls of \p setDocument, a profile decoded
    /// for the previous document must not be stored
    size_t m_documentChangeCount = 0;

    /// Stored profiles, most recently used one is the first
    mutable std::vector<Item> m_items;
};

/// Represents PDF's color space (abstract class). Contains functions for parsing
/// color spaces.
class PDF4QTLIBCORESHARED_EXPORT PDFAbstractColorSpace
{
public:
    explicit PDFAbstractColorSpace() = default;
    virtual ~PDFAbstractColorSpace() = default;

    enum class ColorSpace
    {
        DeviceGray,
        DeviceRGB,
        DeviceCMYK,
        CalGray,
        CalRGB,
        Lab,
        ICCBased,
        Indexed,
        Separation,
        DeviceN,
        Pattern,
        Invalid
    };

    /// Returns color space identification
    virtual ColorSpace getColorSpace() const = 0;

    /// Returns true, if two color spaces are equal: each color means the same in both of them. All what a color depends on is compared, also the
    /// functions of the tints. The same object is found at once. The spaces /Pattern are equal only, if they are the same object.
    virtual bool equals(const PDFAbstractColorSpace* other) const;

    /// Returns true, if this color space can be used for blending (an ICCBased space of L*a*b* cannot, ISO 32000-2, 11.6.6)
    bool isBlendColorSpace() const;

    /// Returns default color for the color space
    virtual QColor getDefaultColor(const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const;

    /// Returns default color in original color space (not transformed to QColor)
    virtual PDFColor getDefaultColorOriginal() const = 0;

    /// Returns transformed color for given input color. Color is transformed using color
    /// management system (cms), if color management system fails, and returns invalid color,
    /// then generic solution for color transformation is used (which is often not valid).
    /// Caller can also specify rendering intent and error reporter, where color management
    /// system can write errors during color transformation.
    ///
    /// The components of the color are the values of the color space, as a content stream, a shading or
    /// a decoded image give them (a color of Lab is for example 50, -20, 10), never fractions of their
    /// ranges. \sa getColorComponentRange
    /// \param color Input color
    /// \param cms Color management system
    /// \param intent Rendering intent
    /// \param reporter Error reporter
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const = 0;

    /// Returns color component count
    virtual size_t getColorComponentCount() const = 0;

    /// Returns the range (minimum, maximum) of the values of the color component. It is 0 to 1 for
    /// most of the color spaces, Lab and ICCBased color spaces define their own ranges.
    /// \param componentIndex Index of the color component
    virtual std::pair<PDFColorComponent, PDFColorComponent> getColorComponentRange(size_t componentIndex) const;

    /// Returns the decode array of an image, which has no /Decode entry (ISO 32000-2, Table 88). It
    /// maps the samples to the values of the color components.
    /// \param bitsPerComponent Number of bits of a sample
    virtual std::vector<PDFReal> getDefaultDecode(unsigned int bitsPerComponent) const;

    /// Returns true, if samples of an image without /Decode entry are fractions of 1 for all
    /// color components (the default decode is [0 1 0 1 ...])
    bool isDefaultDecode01() const;

    /// Transforms image data to result image. If the soft mask has a matte color, then the colors
    /// of the image are un-premultiplied before they are converted (ISO 32000-2, 11.6.5.2).
    /// \param imageData Image data
    /// \param softMask Soft mask (for alpha channel)
    /// \param cms Color management system
    /// \param intent Rendering intent
    /// \param reporter Error reporter
    /// \param operationControl Operation control
    virtual QImage getImage(const PDFImageData& imageData,
                            const PDFImageData& softMask,
                            const PDFCMS* cms,
                            RenderingIntent intent,
                            PDFRenderErrorReporter* reporter,
                            const PDFOperationControl* operationControl) const;

    /// Fills RGB buffer using colors from \p colors (values of the color components, as in
    /// \p getColor). Colors are transformed by this color space (or color management system is used). Buffer
    /// must be big enough to contain all 8-bit RGB data.
    /// \param Colors Input color buffer
    /// \param intent Rendering intent
    /// \param outputBuffer 8-bit RGB output buffer
    /// \param cms Color management system
    /// \param reporter Render error reporter
    virtual void fillRGBBuffer(const std::vector<float>& colors,
                               unsigned char* outputBuffer,
                               RenderingIntent intent,
                               const PDFCMS* cms,
                               PDFRenderErrorReporter* reporter) const;

    /// If this class is pattern space, returns this, otherwise returns nullptr.
    virtual const PDFPatternColorSpace* asPatternColorSpace() const { return nullptr; }

    /// Checks, if number of color components is OK, and if yes, converts them to the QColor value.
    /// If they are not OK, exception is thrown. \sa getColor
    /// \param color Input color
    /// \param cms Color management system
    /// \param intent Rendering intent
    /// \param reporter Error reporter
    QColor getCheckedColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const;

    /// Creates alpha mask from soft image data. Exception is thrown, if something fails.
    /// \param softMask Soft mask
    static QImage createAlphaMask(const PDFImageData& softMask);

    /// Throws an exception for a decoded image without its pixels (out of memory): it is never written into
    static void checkImageAllocated(const QImage& image);

    /// Parses the desired color space. If desired color space is not found, then exception is thrown.
    /// If everything is OK, then shared pointer to the new color space is returned.
    /// \param colorSpaceDictionary Dictionary containing color spaces of the page
    /// \param document Document (for loading objects)
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param colorSpace Identification of color space (either name or array), must be a direct object
    static PDFColorSpacePointer createColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                 const PDFDocument* document,
                                                 const PDFICCProfileCache* iccProfileCache,
                                                 const PDFObject& colorSpace);

    /// Creates device color space by name. Color space can be created by this function only, if
    /// it is simple - one of the basic device color spaces (gray, RGB or CMYK).
    /// \param colorSpaceDictionary Dictionary containing color spaces of the page
    /// \param document Document (for loading objects)
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param name Name of the color space
    static PDFColorSpacePointer createDeviceColorSpaceByName(const PDFDictionary* colorSpaceDictionary,
                                                             const PDFDocument* document,
                                                             const PDFICCProfileCache* iccProfileCache,
                                                             const QByteArray& name);

    /// Converts a vector of real numbers to the PDFColor
    static PDFColor convertToColor(const std::vector<PDFReal>& components);

    /// Returns true, if two colors are equal (considering the tolerance). So, if one
    /// of the color components differs more than \p tolerance from the another, then
    /// false is returned. If colors have different number of components, false is returned.
    /// \param color1 First color
    /// \param color2 Second color
    /// \param tolerance Color tolerance
    static bool isColorEqual(const PDFColor& color1, const PDFColor& color2, PDFReal tolerance);

    /// Mix colors according the given ratio.
    /// \param color1 First color
    /// \param color2 Second color
    /// \param ratio Mixing ratio
    static PDFColor mixColors(const PDFColor& color1, const PDFColor& color2, PDFReal ratio);

    /// Transforms color from source color space to target color space. Target color space
    /// must be blend color space. Input and output colors are values of the color components,
    /// as in \p getColor.
    /// \param source Source color space
    /// \param target Target color space (must be blend color space)
    /// \param cms Color management system
    /// \param intent Rendering intent
    /// \param input Input color buffer
    /// \param output Output color buffer, must match size of input  color buffer
    /// \param reporter Error reporter
    /// \param blackPointCompensation Black point compensation (ISO 32000-2, 8.6.5.9)
    static bool transform(const PDFAbstractColorSpace* source,
                          const PDFAbstractColorSpace* target,
                          const PDFCMS* cms,
                          RenderingIntent intent,
                          const PDFColorBuffer input,
                          PDFColorBuffer output,
                          PDFRenderErrorReporter* reporter,
                          BlackPointCompensationMode blackPointCompensation = BlackPointCompensationMode::Default);

protected:
    /// Converts a row of the colors of an image (values of the color components) to the 8-bit RGB
    /// values. It is called from more threads at once, and it can change the colors.
    /// \param row Row of the image
    /// \param colors Colors of the row
    /// \param outputBuffer 8-bit RGB output buffer
    using ImageRowConverter = std::function<void(unsigned int row, std::vector<float>& colors, unsigned char* outputBuffer)>;

    /// Reads a row of an image as 8-bit RGB values. It is called from more threads at once.
    /// \param row Row of the image
    /// \param outputBuffer 8-bit RGB output buffer
    /// \param alphaValues If it is not nullptr, then it is a buffer for zeros for the pixels masked
    ///        by the color key mask of the image, and 255 for the other ones
    using ImageRowReader = std::function<void(unsigned int row, unsigned char* outputBuffer, unsigned char* alphaValues)>;

    /// Creates the image from the image data and from its mask, colors are converted by the converter
    /// \param imageData Image data
    /// \param softMask Soft mask (for alpha channel)
    /// \param converter Converter of the colors
    /// \param operationControl Operation control
    QImage createImageFromRows(const PDFImageData& imageData,
                               const PDFImageData& softMask,
                               const ImageRowConverter& converter,
                               const PDFOperationControl* operationControl) const;

    /// Creates the image from the rows read by the reader, and from the mask of the image
    /// \param imageData Image data
    /// \param softMask Soft mask (for alpha channel)
    /// \param reader Reader of the rows
    /// \param operationControl Operation control
    static QImage createImageFromRowReader(const PDFImageData& imageData,
                                           const PDFImageData& softMask,
                                           const ImageRowReader& reader,
                                           const PDFOperationControl* operationControl);

    static QSize getLargerSizeByArea(QSize s1, QSize s2);

    /// Clips the color component to range [0, 1]
    static constexpr PDFColorComponent clip01(PDFColorComponent component) { return qBound<PDFColorComponent>(PDFColorComponent(0.0), component, PDFColorComponent(1.0)); }

    /// Clips the color to range [0 1] in all components
    static constexpr PDFColor3 clip01(const PDFColor3& color)
    {
        PDFColor3 result = color;

        for (PDFColorComponent& component : result)
        {
            component = clip01(component);
        }

        return result;
    }

    /// Parses the desired color space. If desired color space is not found, then exception is thrown.
    /// If everything is OK, then shared pointer to the new color space is returned.
    /// \param colorSpaceDictionary Dictionary containing color spaces of the page
    /// \param document Document (for loading objects)
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param colorSpace Identification of color space (either name or array), must be a direct object
    /// \param recursion Recursion guard
    /// \param usedNames Names, which were already parsed
    static PDFColorSpacePointer createColorSpaceImpl(const PDFDictionary* colorSpaceDictionary,
                                                     const PDFDocument* document,
                                                     const PDFICCProfileCache* iccProfileCache,
                                                     const PDFObject& colorSpace,
                                                     int recursion,
                                                     std::set<QByteArray>& usedNames);

    /// Creates device color space by name. Color space can be created by this function only, if
    /// it is simple - one of the basic device color spaces (gray, RGB or CMYK).
    /// \param colorSpaceDictionary Dictionary containing color spaces of the page
    /// \param document Document (for loading objects)
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param name Name of the color space
    /// \param usedNames Names, which were already parsed
    static PDFColorSpacePointer createDeviceColorSpaceByNameImpl(const PDFDictionary* colorSpaceDictionary,
                                                                 const PDFDocument* document,
                                                                 const PDFICCProfileCache* iccProfileCache,
                                                                 const QByteArray& name,
                                                                 int recursion,
                                                                 std::set<QByteArray>& usedNames);

    /// Reads the ranges of the components (the entry Range). An array of another size, or with an item that is not a finite number, or with a minimum over
    /// the maximum, is not valid, all the ranges stay as they are then.
    /// \param document Document
    /// \param dictionary Dictionary with the entry
    /// \param ranges The minimum and the maximum of each component
    /// \param count Count of the numbers
    static void readRanges(const PDFDocument* document, const PDFDictionary* dictionary, PDFColorComponent* ranges, size_t count);

    /// Converts XYZ value to the standard RGB value (linear). No gamma correction is applied.
    /// Default transformation matrix is applied.
    /// \param xyzColor Color in XYZ space
    static PDFColor3 convertXYZtoRGB(const PDFColor3& xyzColor);

    /// Multiplies color by factor
    /// \param color Color to be multiplied
    /// \param factor Multiplication factor
    static constexpr PDFColor3 colorMultiplyByFactor(const PDFColor3& color, PDFColorComponent factor)
    {
        PDFColor3 result = color;
        for (PDFColorComponent& component : result)
        {
            component *= factor;
        }
        return result;
    }

    /// Multiplies color by factors (stored in components of the color)
    /// \param color Color to be multiplied
    /// \param factor Multiplication factors
    static constexpr PDFColor3 colorMultiplyByFactors(const PDFColor3& color, const PDFColor3& factors)
    {
        PDFColor3 result = { };
        for (size_t i = 0; i < color.size(); ++i)
        {
            result[i] = color[i] * factors[i];
        }
        return result;
    }

    /// Powers color by factors (stored in components of the color)
    /// \param color Color to be multiplied
    /// \param factor Power factors
    static constexpr PDFColor3 colorPowerByFactors(const PDFColor3& color, const PDFColor3& factors)
    {
        PDFColor3 result = { };
        for (size_t i = 0; i < color.size(); ++i)
        {
            result[i] = std::pow(color[i], factors[i]);
        }
        return result;
    }

    /// Converts RGB values of range [0.0, 1.0] to standard QColor
    /// \param color Color to be converted
    static inline QColor fromRGB01(const PDFColor3& color)
    {
        PDFColorComponent r = clip01(color[0]);
        PDFColorComponent g = clip01(color[1]);
        PDFColorComponent b = clip01(color[2]);

        QColor result(QColor::Rgb);
        result.setRgbF(r, g, b, 1.0);
        return result;
    }
};

class PDFDeviceGrayColorSpace : public PDFAbstractColorSpace
{
public:
    explicit PDFDeviceGrayColorSpace() = default;
    virtual ~PDFDeviceGrayColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::DeviceGray; }
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;
    virtual void fillRGBBuffer(const std::vector<float>& colors,unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const override;
};

class PDFDeviceRGBColorSpace : public PDFAbstractColorSpace
{
public:
    explicit PDFDeviceRGBColorSpace() = default;
    virtual ~PDFDeviceRGBColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::DeviceRGB; }
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;
    virtual void fillRGBBuffer(const std::vector<float>& colors,unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const override;
};

class PDFDeviceCMYKColorSpace : public PDFAbstractColorSpace
{
public:
    explicit PDFDeviceCMYKColorSpace() = default;
    virtual ~PDFDeviceCMYKColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::DeviceCMYK; }
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;
    virtual void fillRGBBuffer(const std::vector<float>& colors,unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const override;
};

class PDFXYZColorSpace : public PDFAbstractColorSpace
{
public:
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual bool equals(const PDFAbstractColorSpace* other) const override;

    const PDFColor3& getWhitePoint() const { return m_whitePoint; }

    /// Returns the CIE XYZ values of the color (relative to the white point of the
    /// color space, the white has the values of the white point)
    /// \param color Color, getColorComponentCount() values of the color components
    virtual PDFColor3 getXYZ(const PDFColorComponent* color) const = 0;

    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual void fillRGBBuffer(const std::vector<float>& colors, unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const override;

protected:
    explicit PDFXYZColorSpace(PDFColor3 whitePoint);
    virtual ~PDFXYZColorSpace() = default;

    /// Reads the white point of the color space. A white point, which is not valid
    /// (its values must be positive), is replaced by the standard one (D65).
    static PDFColor3 readWhitePoint(const PDFDocument* document, const PDFDictionary* dictionary);

    PDFColor3 m_whitePoint;

    /// Matrix, which converts the CIE XYZ values to the linear values of the sRGB color space. The white
    /// point is adapted (by the Bradford method) to the white point of sRGB, so it is
    /// converted to (1.0, 1.0, 1.0). It is used, if the color management system doesn't convert the color.
    PDFColorComponentMatrix<3, 3> m_matrixXYZtoRGB;
};

class PDFCalGrayColorSpace : public PDFXYZColorSpace
{
public:
    explicit PDFCalGrayColorSpace(PDFColor3 whitePoint, PDFColor3 blackPoint, PDFColorComponent gamma);
    virtual ~PDFCalGrayColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::CalGray; }
    virtual bool equals(const PDFAbstractColorSpace* other) const override;
    virtual PDFColor3 getXYZ(const PDFColorComponent* color) const override;
    virtual size_t getColorComponentCount() const override;

    PDFColorComponent getGamma() const { return m_gamma; }
    const PDFColor3& getBlackPoint() const  { return m_blackPoint; }

    /// Creates CalGray color space from provided values.
    /// \param document Document
    /// \param dictionary Dictionary
    static PDFColorSpacePointer createCalGrayColorSpace(const PDFDocument* document, const PDFDictionary* dictionary);

private:
    PDFColor3 m_blackPoint;
    PDFColorComponent m_gamma;
};

class PDFCalRGBColorSpace : public PDFXYZColorSpace
{
public:
    explicit PDFCalRGBColorSpace(PDFColor3 whitePoint, PDFColor3 blackPoint, PDFColor3 gamma, PDFColorComponentMatrix_3x3 matrix);
    virtual ~PDFCalRGBColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::CalRGB; }
    virtual bool equals(const PDFAbstractColorSpace* other) const override;
    virtual PDFColor3 getXYZ(const PDFColorComponent* color) const override;
    virtual size_t getColorComponentCount() const override;

    /// Creates CalRGB color space from provided values.
    /// \param document Document
    /// \param dictionary Dictionary
    static PDFColorSpacePointer createCalRGBColorSpace(const PDFDocument* document, const PDFDictionary* dictionary);

    PDFColor3 getBlackPoint() const;
    PDFColor3 getGamma() const;
    const PDFColorComponentMatrix_3x3& getMatrix() const;

private:
    PDFColor3 m_blackPoint;
    PDFColor3 m_gamma;
    PDFColorComponentMatrix_3x3 m_matrix;
};

class PDFLabColorSpace : public PDFXYZColorSpace
{
public:
    explicit PDFLabColorSpace(PDFColor3 whitePoint, PDFColor3 blackPoint, PDFColorComponent aMin, PDFColorComponent aMax, PDFColorComponent bMin, PDFColorComponent bMax);
    virtual ~PDFLabColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::Lab; }
    virtual bool equals(const PDFAbstractColorSpace* other) const override;
    virtual PDFColor3 getXYZ(const PDFColorComponent* color) const override;
    virtual size_t getColorComponentCount() const override;
    virtual std::pair<PDFColorComponent, PDFColorComponent> getColorComponentRange(size_t componentIndex) const override;

    /// Creates Lab color space from provided values.
    /// \param document Document
    /// \param dictionary Dictionary
    static PDFColorSpacePointer createLabColorSpace(const PDFDocument* document, const PDFDictionary* dictionary);

    PDFColorComponent getAMin() const;
    PDFColorComponent getAMax() const;
    PDFColorComponent getBMin() const;
    PDFColorComponent getBMax() const;

    PDFColor3 getBlackPoint() const;

private:
    PDFColor3 m_blackPoint;
    PDFColorComponent m_aMin;
    PDFColorComponent m_aMax;
    PDFColorComponent m_bMin;
    PDFColorComponent m_bMax;
};

class PDFICCBasedColorSpace : public PDFAbstractColorSpace
{
public:
    static constexpr const size_t MAX_COLOR_COMPONENTS = 4;
    using Ranges = std::array<PDFColorComponent, MAX_COLOR_COMPONENTS * 2>;

    explicit PDFICCBasedColorSpace(PDFColorSpacePointer alternateColorSpace, Ranges range, QByteArray iccProfileData, PDFObjectReference metadata);

    /// Constructs the color space from the ICC profile data, of which the checksum is already known
    explicit PDFICCBasedColorSpace(PDFColorSpacePointer alternateColorSpace, Ranges range, QByteArray iccProfileData, QByteArray iccProfileDataChecksum, PDFObjectReference metadata);
    virtual ~PDFICCBasedColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::ICCBased; }
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;
    virtual std::pair<PDFColorComponent, PDFColorComponent> getColorComponentRange(size_t componentIndex) const override;
    virtual void fillRGBBuffer(const std::vector<float>& colors, unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const override;
    virtual bool equals(const PDFAbstractColorSpace* other) const override;

    PDFObjectReference getMetadata() const { return m_metadata; }

    /// Creates ICC based color space from provided values.
    /// \param colorSpaceDictionary Color space dictionary
    /// \param document Document
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param streamObject Object with the stream of the ICC profile
    /// \param recursion Recursion guard
    /// \param usedNames Names, which were already parsed
    static PDFColorSpacePointer createICCBasedColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                         const PDFDocument* document,
                                                         const PDFICCProfileCache* iccProfileCache,
                                                         const PDFObject& streamObject,
                                                         int recursion,
                                                         std::set<QByteArray>& usedNames);

    /// Ranges of the components of the colors that the profile describes (ISO 32000-2, Table 68), used without a valid /Range
    /// \param iccProfileData Data of the profile
    /// \param componentCount Number of the components of the color space
    static Ranges getProfileRanges(const QByteArray& iccProfileData, size_t componentCount);

    /// Are the colors in L*a*b*? The other spaces of a profile have the components from 0 to 1.
    bool isLab() const { return isLabProfile(m_iccProfileData, getColorComponentCount()); }

    const Ranges& getRange() const;
    const QByteArray& getIccProfileData() const;
    const QByteArray& getIccProfileDataChecksum() const;
    const PDFAbstractColorSpace* getAlternateColorSpace() const;

private:
    /// Is it a profile of a space with this number of components, which the color management can use? It is decided by its header only.
    bool isProfileKnown() const;

    static bool isLabProfile(const QByteArray& iccProfileData, size_t componentCount);

    /// The space used when the color management does not convert the profile. The values of L*a*b* mean nothing in another space, so the space
    /// Lab with the white point of the profiles (D50) is used in place of it.
    static PDFColorSpacePointer getUsableAlternateColorSpace(PDFColorSpacePointer alternateColorSpace, const Ranges& range, const QByteArray& iccProfileData);

    PDFColorSpacePointer m_alternateColorSpace;
    Ranges m_range;
    QByteArray m_iccProfileData;
    QByteArray m_iccProfileDataChecksum;
    PDFObjectReference m_metadata;
};

class PDF4QTLIBCORESHARED_EXPORT PDFIndexedColorSpace : public PDFAbstractColorSpace
{
public:
    explicit PDFIndexedColorSpace(PDFColorSpacePointer baseColorSpace, QByteArray&& colors, int maxValue);
    virtual ~PDFIndexedColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::Indexed; }
    virtual bool equals(const PDFAbstractColorSpace* other) const override;
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;
    virtual std::pair<PDFColorComponent, PDFColorComponent> getColorComponentRange(size_t componentIndex) const override;
    virtual std::vector<PDFReal> getDefaultDecode(unsigned int bitsPerComponent) const override;
    virtual QImage getImage(const PDFImageData& imageData,
                            const PDFImageData& softMask,
                            const PDFCMS* cms,
                            RenderingIntent intent,
                            PDFRenderErrorReporter* reporter,
                            const PDFOperationControl* operationControl) const override;

    /// Creates indexed color space from provided values.
    /// \param colorSpaceDictionary Color space dictionary
    /// \param document Document
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param array Array with indexed color space definition
    /// \param recursion Recursion guard
    /// \param usedNames Names, which were already parsed
    static PDFColorSpacePointer createIndexedColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                        const PDFDocument* document,
                                                        const PDFICCProfileCache* iccProfileCache,
                                                        const PDFArray* array,
                                                        int recursion,
                                                        std::set<QByteArray>& usedNames);

    PDFColorSpacePointer getBaseColorSpace() const;

    /// Returns colors of the color table for the indices, as values of the
    /// color components of the base color space
    /// \param buffer Indices to the color table
    std::vector<PDFColorComponent> transformColorsToBaseColorSpace(const PDFColorBuffer buffer) const;

    int getMaxValue() const;
    const QByteArray& getColors() const;

private:
    static constexpr const int MIN_VALUE = 0;
    static constexpr const int MAX_VALUE = 255;

    /// Returns the index to the color table for the value of the color component (it is
    /// rounded, and adjusted to the nearest valid one, if it is out of range)
    int getColorIndex(PDFColorComponent value) const;

    PDFColorSpacePointer m_baseColorSpace;
    QByteArray m_colors;
    int m_maxValue;
};

class PDF4QTLIBCORESHARED_EXPORT PDFSeparationColorSpace : public PDFAbstractColorSpace
{
public:
    explicit PDFSeparationColorSpace(QByteArray&& colorName, PDFColorSpacePointer alternateColorSpace, PDFFunctionPtr tintTransform);
    virtual ~PDFSeparationColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::Separation; }
    virtual bool equals(const PDFAbstractColorSpace* other) const override;
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;

    bool isNone() const { return m_isNone; }
    bool isAll() const { return m_isAll; }

    std::vector<PDFColorComponent> transformColorsToBaseColorSpace(const PDFColorBuffer buffer) const;

    /// Returns the color, which applies the tint of the colorant All to all colorants of the color space. A color space
    /// with additive colors has an inverted tint: the tint 1.0 is black (ISO 32000-2, 8.6.6.4).
    /// \param tint Tint
    /// \param colorSpace Color space of the result (it is not Indexed, Separation, DeviceN or Pattern)
    static std::vector<PDFColorComponent> getAllColorantsColor(PDFColorComponent tint, const PDFAbstractColorSpace* colorSpace);

    /// Creates separation color space from provided values.
    /// \param colorSpaceDictionary Color space dictionary
    /// \param document Document
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param array Array with separation color space definition
    /// \param recursion Recursion guard
    /// \param usedNames Names, which were already parsed
    static PDFColorSpacePointer createSeparationColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                           const PDFDocument* document,
                                                           const PDFICCProfileCache* iccProfileCache,
                                                           const PDFArray* array,
                                                           int recursion,
                                                           std::set<QByteArray>& usedNames);

    PDFColorSpacePointer getAlternateColorSpace() const;
    const PDFFunctionPtr& getTintTransform() const { return m_tintTransform; }
    const QByteArray& getColorName() const;

private:
    QByteArray m_colorName;
    PDFColorSpacePointer m_alternateColorSpace;
    PDFFunctionPtr m_tintTransform;
    bool m_isNone;
    bool m_isAll;
};

class PDF4QTLIBCORESHARED_EXPORT PDFDeviceNColorSpace : public PDFAbstractColorSpace
{
public:

    enum class Type
    {
        DeviceN,
        NChannel
    };

    struct ColorantInfo
    {
        QByteArray name;
        PDFColorSpacePointer separationColorSpace;
        PDFReal solidity = 0.0;
        PDFFunctionPtr dotGain;
    };

    using Colorants = std::vector<ColorantInfo>;

    explicit PDFDeviceNColorSpace(Type type,
                                  Colorants&& colorants,
                                  PDFColorSpacePointer alternateColorSpace,
                                  PDFColorSpacePointer processColorSpace,
                                  PDFFunctionPtr tintTransform,
                                  std::vector<QByteArray>&& colorantsPrintingOrder,
                                  std::vector<QByteArray> processColorSpaceComponents);
    virtual ~PDFDeviceNColorSpace() = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::DeviceN; }
    virtual bool equals(const PDFAbstractColorSpace* other) const override;
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;

    /// Returns type of DeviceN color space
    Type getType() const { return m_type; }

    const Colorants& getColorants() const { return m_colorants; }
    const PDFColorSpacePointer& getAlternateColorSpace() const { return m_alternateColorSpace; }
    const PDFColorSpacePointer& getProcessColorSpace() const { return m_processColorSpace; }
    const PDFFunctionPtr& getTintTransform() const { return m_tintTransform; }
    const std::vector<QByteArray>& getPrintingOrder() const { return m_colorantsPrintingOrder; }
    const std::vector<QByteArray>& getProcessColorSpaceComponents() const { return m_processColorSpaceComponents; }
    bool isNone() const { return m_isNone; }

    std::vector<PDFColorComponent> transformColorsToBaseColorSpace(const PDFColorBuffer buffer) const;

    /// Creates DeviceN color space from provided values.
    /// \param colorSpaceDictionary Color space dictionary
    /// \param document Document
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param array Array with DeviceN color space definition
    /// \param recursion Recursion guard
    /// \param usedNames Names, which were already parsed
    static PDFColorSpacePointer createDeviceNColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                        const PDFDocument* document,
                                                        const PDFICCProfileCache* iccProfileCache,
                                                        const PDFArray* array,
                                                        int recursion,
                                                        std::set<QByteArray>& usedNames);

private:
    Type m_type;
    Colorants m_colorants;
    PDFColorSpacePointer m_alternateColorSpace;
    PDFColorSpacePointer m_processColorSpace;
    PDFFunctionPtr m_tintTransform;
    std::vector<QByteArray> m_colorantsPrintingOrder;
    std::vector<QByteArray> m_processColorSpaceComponents;
    bool m_isNone;
};

class PDFPatternColorSpace : public PDFAbstractColorSpace
{
public:
    explicit PDFPatternColorSpace(std::shared_ptr<PDFPattern>&& pattern, PDFColorSpacePointer&& uncoloredPatternColorSpace, PDFColor uncoloredPatternColor) :
        m_pattern(qMove(pattern)),
        m_uncoloredPatternColorSpace(qMove(uncoloredPatternColorSpace)),
        m_uncoloredPatternColor(qMove(uncoloredPatternColor))
    {

    }

    virtual ~PDFPatternColorSpace() override = default;

    virtual ColorSpace getColorSpace() const override { return ColorSpace::Pattern; }
    virtual bool equals(const PDFAbstractColorSpace* other) const override;
    virtual QColor getDefaultColor(const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual PDFColor getDefaultColorOriginal() const override;
    virtual QColor getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override;
    virtual size_t getColorComponentCount() const override;
    virtual const PDFPatternColorSpace* asPatternColorSpace() const override { return this; }

    const PDFPattern* getPattern() const { return m_pattern.get(); }
    PDFColorSpacePointer getUncoloredPatternColorSpace() const { return m_uncoloredPatternColorSpace; }
    PDFColor getUncoloredPatternColor() const { return m_uncoloredPatternColor; }

private:
     std::shared_ptr<PDFPattern> m_pattern;
     PDFColorSpacePointer m_uncoloredPatternColorSpace;
     PDFColor m_uncoloredPatternColor;
};

}   // namespace pdf

#endif // PDFCOLORSPACES_H
