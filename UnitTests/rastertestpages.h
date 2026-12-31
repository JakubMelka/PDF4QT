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


#ifndef RASTERTESTPAGES_H
#define RASTERTESTPAGES_H

// The synthetic pages of the tests of the transparency renderer (roadmap/transparency-renderer-speed.md, chapter 7):
// a builder of a page from the text of its content stream and of its resources, the ways of drawing behind one
// interface, and the comparison of areas and of whole pictures in floats.
//
// How to write a page: every object is given as the text of a PDF object, every function that adds a resource returns
// its name for the content stream.
//
//     RasterTestPage page;
//     page.setGroup("/CS /DeviceCMYK");
//     const QByteArray state = page.addState("/ca 0.5 /BM /Multiply");
//     page.add(state + " gs 0 1 0 0 k 20 20 100 100 re f");
//     const pdf::PDFDocument document = page.build();
//
// How to add a renderer: derive from RasterTestDrawer.
//
// The header needs only Pdf4QtLibCore, Qt6::Core and Qt6::Gui.

#include "rastertestreference.h"

#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfobject.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QMap>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFOperationControl;
class PDFPage;
}   // namespace pdf

namespace pdftest
{

/// ICC profiles made by LittleCMS in memory
class RasterTestProfiles
{
public:
    RasterTestProfiles() = delete;

    /// A profile of a gray space with the gamma
    /// \param black Y of the color 0
    static QByteArray createGray(double gamma, double black = 0.0);

    /// A profile of an RGB space with the primaries of sRGB (white D65) and the gamma. For the gamma 1 its Y is
    /// 0.2126 R + 0.7152 G + 0.0722 B (getSrgbLuminosity).
    static QByteArray createRgb(double gamma);

    /// The matrix of the profile createWideRgb: the primaries (rows) in linear sRGB. They are outside of sRGB, their sum
    /// is white (1, 1, 1).
    static const std::vector<std::vector<double>>& getWidePrimaries();

    /// A profile of an RGB space (gamma 1), whose saturated colors are outside of sRGB
    static QByteArray createWideRgb();

    /// A profile of a CMYK space with the tables of both directions. The color of c, m, y, k is the linear sRGB color
    /// ((1 - c) (1 - k), (1 - m) (1 - k), (1 - y) (1 - k)).
    /// \param isVersion4 A profile of the version 4 (tables of the type mAB), else 2.1
    /// \param isWide The components of the color are those of createWideRgb, not of sRGB
    static QByteArray createCmyk(bool isVersion4 = false, bool isWide = false);

    /// A profile of an RGB space that shows the used rendering intent: the color (1, 1, 1) is red for the intent
    /// Perceptual, green for RelativeColorimetric and blue for Saturation (saturated colors of sRGB). Black is black, so
    /// the black point compensation has no effect.
    static QByteArray createIntentRgb();

    /// A profile of a color space (class spac), whose colors are L*a*b* themselves
    static QByteArray createLab();

    /// Y of a linear sRGB color, the white has 1 (IEC 61966-2-1)
    static double getSrgbLuminosity(double r, double g, double b) { return 0.2126 * r + 0.7152 * g + 0.0722 * b; }

private:
    static void* createWideRgbProfile();
    static QByteArray saveAndClose(void* profile);
};

/// Samples of an image XObject
struct RasterTestImageData
{
    int width = 0;
    int height = 0;
    int bitsPerComponent = 8;

    /// The text of /ColorSpace; empty for a stencil mask
    QByteArray colorSpace;

    /// The samples as they are stored: by rows from the top, by components, each from 0 to 2^bits - 1
    std::vector<unsigned int> samples;

    /// More entries of the dictionary: /Decode, /Mask, /SMask, /ImageMask, /Matte, ...
    QByteArray entries;

    /// Random samples; the smallest and the largest value are more often than the others
    static RasterTestImageData createRandom(int width, int height, int bits, int componentCount, QByteArray colorSpace, unsigned int seed, QByteArray entries = QByteArray());
};

/// How an image is stored in JPEG 2000
struct RasterTestJpeg2000Options
{
    bool hasOpacity = false;    ///< The last component is the opacity
    bool isSigned = false;      ///< The samples begin with -2^(bits - 1)
    bool isCodestream = false;  ///< Without the file format JP2, so the data have no color space
    std::function<void(QByteArray&)> changeData;    ///< Makes wrong data
};

/// Samples of an image as fractions of the largest one, by their definition
class RasterTestImageReference
{
public:
    explicit RasterTestImageReference(const RasterTestImageData& image) :
        width(image.width),
        height(image.height),
        componentCount(int(image.samples.size() / (size_t(image.width) * size_t(image.height)))),
        value([image, count = componentCount](int x, int y, int component)
        {
            return image.samples[(size_t(y) * size_t(image.width) + size_t(x)) * size_t(count) + size_t(component)] / (std::pow(2.0, image.bitsPerComponent) - 1.0);
        })
    {

    }

    /// Mean of the values times their weights over the rectangle; behind the components is the mean of the weights
    std::vector<double> getMean(double left, double right, double top, double bottom) const
    {
        std::vector<double> sums(size_t(componentCount) + 1, 0.0);
        const double area = (right - left) * (bottom - top);
        for (int y = int(std::floor(top)); y < std::min(height, int(std::ceil(bottom))); ++y)
        {
            for (int x = int(std::floor(left)); x < std::min(width, int(std::ceil(right))); ++x)
            {
                const double part = (std::min(right, x + 1.0) - std::max(left, double(x))) * (std::min(bottom, y + 1.0) - std::max(top, double(y))) / area;
                const double sampleWeight = weight ? weight(x, y) : 1.0;
                for (int i = 0; i < componentCount; ++i)
                {
                    sums[size_t(i)] += part * sampleWeight * value(x, y, i);
                }
                sums.back() += part * sampleWeight;
            }
        }
        return sums;
    }

    int width;
    int height;
    int componentCount;
    std::function<double(int, int, int)> value;
    std::function<double(int, int)> weight;     ///< Empty = 1
};

/// The data of a mesh shading (types 4 to 7): one item after another. The coordinates and the components have 16 bits, the
/// flag 8 bits, so every item has whole bytes (8.7.4.5.5).
class RasterTestMeshData
{
public:
    /// \param step The coordinates are multiples of the step from \p origin; 1 / 256 or another power of two gives them exactly
    explicit RasterTestMeshData(double origin = 0.0, double step = 1.0 / 256.0) : m_origin(origin), m_step(step) { }

    RasterTestMeshData& addFlag(int flag);
    RasterTestMeshData& addPoint(const QPointF& point);

    /// Components of a color, or the parameter of /Function, 0 - 1
    RasterTestMeshData& addColor(const std::vector<double>& components);

    const QByteArray& getData() const { return m_data; }

    /// /BitsPerCoordinate, /BitsPerComponent and /Decode; /BitsPerFlag is not in the type 5
    QByteArray getEntries(int componentCount, bool isFlag = true) const;

private:
    void addNumber(double value);

    double m_origin;
    double m_step;
    QByteArray m_data;
};

/// A builder of a document with one page. All resources are in one dictionary used by the page, by its forms, patterns,
/// soft masks and glyphs, so a name is valid everywhere.
class RasterTestPage
{
public:
    explicit RasterTestPage(QRectF mediaBox = QRectF(0, 0, 200, 200));

    // The page

    /// Appends to the content stream of the page
    RasterTestPage& add(const QByteArray& content);

    /// The transparency group of the page, for example "/CS /DeviceCMYK"
    RasterTestPage& setGroup(const QByteArray& entries);

    /// More entries of the page dictionary, for example "/Rotate 90"
    RasterTestPage& setPageEntries(const QByteArray& entries);

    const QByteArray& getContent() const { return m_content; }

    pdf::PDFDocument build();

    // Texts

    /// A number without an exponent, exact to 9 decimal places
    static QByteArray number(double value);

    /// Numbers separated by spaces
    static QByteArray numbers(const std::vector<double>& values);

    /// "x y width height re "
    static QByteArray rect(const QRectF& rectangle);

    /// "a b c d e f cm "
    static QByteArray concat(const QTransform& matrix);

    /// The path of a cross of two bars inside of the square
    static QByteArray cross(const QRectF& square);

    /// The parts of the square covered by cross(), and those that are not
    static std::vector<QRectF> getCrossBars(const QRectF& square);
    static std::vector<QRectF> getCrossGaps(const QRectF& square);

    // Objects; the result is the text of a reference, "12 0 R"

    QByteArray addObject(const QByteArray& object);
    QByteArray addStream(const QByteArray& entries, const QByteArray& data);

    /// Adds the object \p value (a text) to the category of the resources, returns its name with the slash
    QByteArray addResource(const QByteArray& category, const QByteArray& value);

    /// Sets the object of the given name in the resources, for the names with a meaning (/DefaultRGB)
    void setResource(const QByteArray& category, const QByteArray& name, const QByteArray& value) { m_resourceTexts[category][name] = value; }

    // Resources; the result is the name for the content stream

    /// A graphics state parameter dictionary with the entries
    QByteArray addState(const QByteArray& entries);

    /// A form XObject without a group
    QByteArray addForm(const QByteArray& content, const QByteArray& entries = QByteArray(), QRectF box = QRectF());

    /// A transparency group XObject
    /// \param colorSpace The text of /CS, empty = none
    QByteArray addGroup(const QByteArray& content, bool isIsolated, bool isKnockout, const QByteArray& colorSpace = QByteArray(), const QByteArray& entries = QByteArray(), QRectF box = QRectF());

    /// A graphics state with the soft mask
    /// \param mask The result of createSoftMask
    QByteArray addMaskState(const QByteArray& mask) { return addState("/SMask " + mask); }

    /// A color space
    QByteArray addColorSpace(const QByteArray& colorSpace);

    /// An image XObject
    QByteArray addImage(const RasterTestImageData& image);

    /// A tiling pattern. An uncolored one is painted in the space [/Pattern <base>].
    QByteArray addTilingPattern(const QByteArray& content, QRectF box, double xStep, double yStep, const QTransform& matrix = QTransform(), bool isColored = true);

    /// A shading for the operator sh
    QByteArray addShading(const QByteArray& entries);

    /// A mesh shading (types 4 to 7) for the operator sh; its /ColorSpace, /ShadingType and so on are in \p entries
    QByteArray addMeshShading(const QByteArray& entries, const RasterTestMeshData& mesh, int componentCount, bool isFlag = true);

    /// An image in JPEG 2000 with 8 bits in DeviceRGB, whose fourth component is the opacity (/SMaskInData). All pixels are equal.
    QByteArray addJpeg2000Image(int size, const std::vector<unsigned int>& components, const QByteArray& entries);

    /// The reference to an image in JPEG 2000 without a loss. Its samples have the opacity as the last component, if there is any.
    /// \param componentCount Number of the components with the opacity
    QByteArray addJpeg2000ImageObject(const RasterTestImageData& image, int componentCount, const RasterTestJpeg2000Options& options = RasterTestJpeg2000Options());

    /// A shading pattern
    /// \param shading The entries of the shading
    /// \param entries More entries of the pattern (/Matrix, /ExtGState)
    QByteArray addShadingPattern(const QByteArray& shading, const QByteArray& entries = QByteArray());

    /// A shading pattern of the shading added by addShading or addMeshShading
    QByteArray addPatternOfShading(const QByteArray& shading, const QByteArray& entries = QByteArray());

    /// The output intent of the document (14.11.5) with the profile
    RasterTestPage& setOutputIntent(const QByteArray& profile, int componentCount);

    /// A Type 3 font with the glyphs from the character A on; the glyph space is the text space (/FontMatrix is the
    /// identity) and the width of a glyph is 1
    QByteArray addType3Font(const std::vector<QByteArray>& glyphs);

    /// The Type 3 font with the only glyph A, the uncolored unit square
    QByteArray addSquareFont();

    /// A TrueType font with the only glyph A, the unit square with the advance 1. The text rendering modes have no
    /// effect on a Type 3 font (9.3.6), so a text with a stroke or a clip needs a font with outlines.
    QByteArray addOutlineFont();

    /// An optional content group for "/OC <name> BDC ... EMC"
    QByteArray addLayer(bool isVisible);

    /// An optional content membership dictionary
    /// \param layers The names of the groups returned by addLayer
    /// \param policy /P, for example "/AllOff"
    QByteArray addLayerMembership(const QByteArrayList& layers, const QByteArray& policy);

    // Parts of resources; the result is the text of an object

    /// A soft-mask dictionary
    /// \param type "Luminosity" or "Alpha"
    /// \param group The name of a group (addGroup)
    /// \param entries More entries (/BC, /TR)
    QByteArray createSoftMask(const QByteArray& type, const QByteArray& group, const QByteArray& entries = QByteArray());

    /// A function of type 2: c0 + x^n (c1 - c0)
    static QByteArray createExponentialFunction(const std::vector<double>& c0, const std::vector<double>& c1, double exponent = 1.0);

    /// A Separation space with a linear tint transformation from the white to \p fullTint
    static QByteArray createSeparation(const QByteArray& name, const QByteArray& alternateSpace, const std::vector<double>& noTint, const std::vector<double>& fullTint);

    /// A DeviceN space with the alternate space DeviceCMYK. Its color is the sum of the tints times the colors of the
    /// inks (rows), at most 1 in each component.
    QByteArray createDeviceN(const QByteArrayList& names, const std::vector<std::vector<double>>& inks);

    /// An ICCBased space
    QByteArray createIccBased(const QByteArray& profile, int componentCount);

    /// An Indexed space with a table of 8-bit components
    static QByteArray createIndexed(const QByteArray& baseSpace, const std::vector<unsigned char>& table, int componentCount);

    /// The reference to an image, for /SMask and /Mask of another image
    QByteArray addImageObject(const RasterTestImageData& image);

private:
    /// Parses the text of an object
    static pdf::PDFObject parse(const QByteArray& text);

    /// The program of the font addOutlineFont
    static QByteArray createOutlineFontProgram();

    /// The packed samples, rows are aligned to bytes
    static QByteArray packSamples(const RasterTestImageData& image, int componentCount);

    QRectF m_mediaBox;
    pdf::PDFDocumentBuilder m_builder;
    pdf::PDFObjectReference m_resources;
    QByteArray m_content;
    QByteArray m_groupEntries;
    QByteArray m_pageEntries;
    QByteArray m_outputIntent;
    QMap<QByteArray, QMap<QByteArray, QByteArray>> m_resourceTexts;
    QByteArrayList m_layers;
    QByteArrayList m_hiddenLayers;
    int m_nextName = 1;
};

/// A drawn page in floats
struct RasterTestImage
{
    enum class Kind
    {
        Paper,      ///< Red, green and blue on the white paper
        PageGroup   ///< The result of the page group: its process components and spot inks as PDF writes them (not multiplied by the alpha), and the alpha
    };

    Kind kind = Kind::Paper;
    int width = 0;
    int height = 0;

    /// The names of the channels: Red, Green, Blue - or those of getProcessChannels, the names of the spot inks, Alpha
    QByteArrayList channels;

    /// Rows from the top, pixels, channels
    std::vector<float> values;

    /// The rendering errors
    QStringList errors;

    bool isValid() const { return width > 0 && height > 0 && values.size() == size_t(width) * size_t(height) * size_t(channels.size()); }
    float getValue(int x, int y, qsizetype channel) const { return values[(size_t(y) * size_t(width) + size_t(x)) * size_t(channels.size()) + size_t(channel)]; }

    /// The names of the process components of a space
    static QByteArrayList getProcessChannels(RasterColorSpace::Model model);
};

/// The parameters of one drawing
struct RasterTestDrawOptions
{
    enum class ColorManagement
    {
        Simple,     ///< PDFCMSGeneric: the simple conversions between the device spaces
        LittleCms   ///< The default settings of the color management with LittleCMS, only DeviceCMYK has the profile of the tests
    };

    QSize size = QSize(200, 200);
    ColorManagement colorManagement = ColorManagement::Simple;

    /// The inks that are available for the image of the kind PageGroup, in the order of its channels
    std::vector<QByteArray> spotInks;

    /// The space of the page group, if the page does not define it
    RasterColorSpace pageSpace = RasterColorSpace::rgb();

    const pdf::PDFOperationControl* control = nullptr;
};

/// One way of drawing of a page. A new renderer is added by a descendant.
class RasterTestDrawer
{
public:
    RasterTestDrawer() = default;
    virtual ~RasterTestDrawer() = default;
    RasterTestDrawer(const RasterTestDrawer&) = delete;
    RasterTestDrawer& operator=(const RasterTestDrawer&) = delete;

    virtual QString getName() const = 0;
    virtual RasterTestImage::Kind getKind() const = 0;

    /// Draws the page. An image that is not valid means that it cannot be drawn (the reason is in its errors).
    virtual RasterTestImage draw(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const = 0;

    using Drawers = std::vector<std::unique_ptr<RasterTestDrawer>>;

    /// The ways of the normal view: QPainter directly, the compiled page by QPainter, the compiled page by Blend2D
    static Drawers createNormalDrawers();

    /// The color management for the drawing
    /// With LittleCms, DeviceCMYK has the profile RasterTestProfiles::createCmyk on every computer, not the first one found in the system
    static pdf::PDFCMSPointer createColorManagement(const pdf::PDFDocument& document, RasterTestDrawOptions::ColorManagement colorManagement);
};

/// An area of the page with a known color
struct RasterTestArea
{
    /// The area in the coordinates of the page
    QRectF rect;

    /// The expected result of the page group, for an image of the kind PageGroup
    std::optional<RasterReferenceCompositor::Result> pageGroup;

    /// The expected red, green and blue on the white paper, for an image of the kind Paper
    std::optional<RasterColorValues> paper;

    /// The pixels nearer to the edge of the area are not compared (pixels)
    double margin = 1.0;

    /// A correct renderer may have another color here (RasterReferenceCompositor::Result::isIllConditioned), so the area
    /// is not compared. Only random pages have such areas, a page without any other area is an error.
    bool isIllConditioned = false;

    QString description;
};

/// Comparison of pictures. Every function returns an empty text for a success, else a readable description of the
/// failure with the place, the channel and both values.
class RasterTestComparison
{
public:
    RasterTestComparison() = delete;

    /// The tolerance for a picture with 8 bits per channel: one step and a half
    static constexpr double TOLERANCE_8_BIT = 1.5 / 255.0;

    /// The tolerance for the result of the page group, which is in floats: several steps of 16 bits, which the samples of
    /// images have, magnified by the blend functions. A renderer that rounds a color, an alpha or a mask to 8 bits
    /// anywhere on the way does not pass.
    static constexpr double TOLERANCE_PAGE_GROUP = 1e-4;

    /// The tolerance for an image of this kind
    static double getTolerance(RasterTestImage::Kind kind, double paperTolerance = TOLERANCE_8_BIT, double groupTolerance = TOLERANCE_PAGE_GROUP)
    {
        return kind == RasterTestImage::Kind::PageGroup ? groupTolerance : paperTolerance;
    }

    /// At most so many differences are described
    static constexpr int MAXIMUM_DIFFERENCES = 6;

    /// Compares all pixels inside of the areas with their expected colors. An area without a pixel, or without an
    /// expected value for this kind of image, is an error: nothing is skipped silently.
    static QString compareAreas(const RasterTestImage& image, const pdf::PDFPage* page, const std::vector<RasterTestArea>& areas, double tolerance);

    /// Compares two pictures in the areas (rectangles in the coordinates of the page), or whole, if there is none
    static QString compareImages(const RasterTestImage& image, const RasterTestImage& expected, const pdf::PDFPage* page, const std::vector<QRectF>& areas, double tolerance, double margin = 1.0);

    /// The errors of a page that is read, but not drawn: its content stream, resources, forms and fonts
    static QStringList getPageErrors(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex);

private:
    static QRect getPixels(const QRectF& area, const QTransform& matrix, double margin, const RasterTestImage& image);
};

}   // namespace pdftest

#endif // RASTERTESTPAGES_H
