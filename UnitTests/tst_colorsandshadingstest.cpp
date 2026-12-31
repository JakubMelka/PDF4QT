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

// Tests of the colors, images and shadings of the normal page view (QPainter and Blend2D) and of the
// classes behind them: the blend functions, the geometry of axial and radial shadings and PDFFlatArray.
//
// Every page is built in memory: 200 x 200 points, drawn with a given number of pixels per point. The
// expected colors are computed in the tests by the formulas of ISO 32000-2, never copied from a run. The
// generic color management is used (device colors are shown as they are), unless a test says otherwise.

#include <QtTest>

#include "pdfblendfunction.h"
#include "pdfblpainter.h"
#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfdocument.h"
#include "pdfdocumentreader.h"
#include "pdfexception.h"
#include "pdfflatarray.h"
#include "pdffont.h"
#include "pdfimage.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfoperationcontrol.h"
#include "pdfpainter.h"
#include "pdfpattern.h"
#include "pdfrenderer.h"
#include "pdfshadinggeometry.h"
#include "pdftransparencyrenderer.h"

#include <QColor>
#include <QImage>
#include <QPainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <random>

using namespace pdf;

/// The pages, their drawing and the formulas of the specification (static members only)
class ColorsAndShadingsTestHelper
{
public:
    ColorsAndShadingsTestHelper() = delete;

    using Color = std::array<double, 3>;

    enum class Engine
    {
        Direct,         ///< QPainter, without the compiled page
        Compiled,       ///< Compiled page drawn by QPainter
        Blend2D,        ///< Compiled page drawn by Blend2D
        Transparency    ///< PDFTransparencyRenderer (only its sampler of shadings is tested)
    };

    static constexpr int PAGE_SIZE = 200;

    /// Engines of the normal page view
    static const std::vector<Engine>& getViewEngines()
    {
        static const std::vector<Engine> engines = { Engine::Direct, Engine::Compiled, Engine::Blend2D };
        return engines;
    }

    static const char* getName(Engine engine)
    {
        switch (engine)
        {
            case Engine::Direct:
                return "direct";
            case Engine::Compiled:
                return "compiled";
            case Engine::Blend2D:
                return "Blend2D";
            case Engine::Transparency:
                return "transparency";
        }
        return "";
    }

    static QByteArray createStream(const QByteArray& dictionary, const QByteArray& data)
    {
        return "<< " + dictionary + " /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream";
    }

    /// Image of 8 bits per component (if it isn't in the entries)
    static QByteArray createImage(int width, int height, const QByteArray& entries, const QByteArray& data)
    {
        return createStream("/Type /XObject /Subtype /Image /Width " + QByteArray::number(width) + " /Height " + QByteArray::number(height) + " " + entries, data);
    }

    static QByteArray toBytes(std::initializer_list<int> values)
    {
        QByteArray result;
        for (int value : values)
        {
            result.append(char(value));
        }
        return result;
    }

    /// Document of one page. The objects are numbered from 5.
    static PDFDocument createDocument(const QByteArray& resources, const QByteArray& content, const std::vector<QByteArray>& objects)
    {
        std::vector<QByteArray> allObjects = { "<< /Type /Catalog /Pages 2 0 R >>",
                                               "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                                               "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R /Resources << " + resources + " >> /Group << /S /Transparency /CS /DeviceRGB >> >>",
                                               createStream(QByteArray(), content) };
        allObjects.insert(allObjects.end(), objects.cbegin(), objects.cend());

        QByteArray data = "%PDF-2.0\n";
        QByteArray table;
        for (size_t i = 0; i < allObjects.size(); ++i)
        {
            table += QByteArray::number(data.size()).rightJustified(10, '0') + " 00000 n \n";
            data += QByteArray::number(int(i + 1)) + " 0 obj\n" + allObjects[i] + "\nendobj\n";
        }
        const QByteArray size = QByteArray::number(int(allObjects.size() + 1));
        const QByteArray tableOffset = QByteArray::number(data.size());
        data += "xref\n0 " + size + "\n0000000000 65535 f \n" + table + "trailer\n<< /Size " + size + " /Root 1 0 R >>\nstartxref\n" + tableOffset + "\n%%EOF\n";

        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
        PDFDocument document = reader.readFromBuffer(data);
        return reader.getReadingResult() == PDFDocumentReader::Result::OK ? document : PDFDocument();
    }

    /// Draws the page on the white paper
    static QImage draw(PDFDocument& document, Engine engine, int scale, const PDFCMS* customCms = nullptr)
    {
        const PDFPage* page = document.getCatalog()->getPage(0);
        const PDFCMSGeneric genericCms;
        const PDFCMS* cms = customCms ? customCms : &genericCms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(&document, &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(&document, &activity));

        const QSize size(PAGE_SIZE * scale, PAGE_SIZE * scale);
        const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRect(QPoint(0, 0), size));

        if (engine == Engine::Transparency)
        {
            PDFInkMapper inkMapper(nullptr, &document);
            PDFTransparencyRenderer renderer(page, &document, &fontCache, &iccProfileCache, cms, &activity, &inkMapper, PDFTransparencyRendererSettings(), matrix);
            renderer.beginPaint(size);
            renderer.processContents();
            renderer.endPaint();
            return renderer.toImage(false, true, PDFRGB{ 1.0f, 1.0f, 1.0f }).convertToFormat(QImage::Format_ARGB32);
        }

        const PDFRenderer::Features features = PDFRenderer::Features(PDFRenderer::Antialiasing | PDFRenderer::TextAntialiasing);
        PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms, &activity, features, PDFMeshQualitySettings());

        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        if (engine == Engine::Direct)
        {
            QPainter painter(&image);
            renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(size)), 0);
        }
        else
        {
            PDFPrecompiledPage compiledPage;
            renderer.compile(&compiledPage, 0);

            if (engine == Engine::Compiled)
            {
                QPainter painter(&image);
                compiledPage.draw(&painter, page->getCropBox(), matrix, features, 1.0);
            }
            else
            {
                PDFBLPaintDevice device(image, false);
                QPainter painter(&device);
                painter.fillRect(QRect(QPoint(0, 0), size), Qt::white);
                compiledPage.draw(&painter, page->getCropBox(), matrix, features, 1.0);
            }
        }
        return image.convertToFormat(QImage::Format_ARGB32);
    }

    /// Color of the pixel, in which the point of the page lies
    static Color getColor(const QImage& image, double x, double y)
    {
        const double scale = image.width() / double(PAGE_SIZE);
        const QRgb pixel = image.pixel(int(std::floor(x * scale)), int(std::floor((PAGE_SIZE - y) * scale)));
        return { qRed(pixel) / 255.0, qGreen(pixel) / 255.0, qBlue(pixel) / 255.0 };
    }

    static bool isEqual(const Color& left, const Color& right, double tolerance)
    {
        for (size_t i = 0; i < left.size(); ++i)
        {
            if (!(std::abs(left[i] - right[i]) <= tolerance))
            {
                return false;
            }
        }
        return true;
    }

    static QByteArray toText(const Color& color)
    {
        return "(" + QByteArray::number(color[0], 'f', 3) + " " + QByteArray::number(color[1], 'f', 3) + " " + QByteArray::number(color[2], 'f', 3) + ")";
    }

    struct Point
    {
        double x = 0.0;
        double y = 0.0;
        Color color = { };
    };

    /// Draws the page by the engines, and returns the first difference from the expected colors (or an empty text)
    static QByteArray compare(PDFDocument document, const std::vector<Point>& points, double tolerance, int scale = 1,
                              const std::vector<Engine>& engines = getViewEngines(), const PDFCMS* cms = nullptr)
    {
        if (!document.getCatalog() || document.getCatalog()->getPageCount() != 1)
        {
            return "the document can't be read";
        }

        for (const Engine engine : engines)
        {
            const QImage image = draw(document, engine, scale, cms);
            for (const Point& point : points)
            {
                const Color color = getColor(image, point.x, point.y);
                if (!isEqual(color, point.color, tolerance))
                {
                    return QByteArray(getName(engine)) + " at (" + QByteArray::number(point.x) + ", " + QByteArray::number(point.y) + "): " +
                           toText(color) + ", expected " + toText(point.color);
                }
            }
        }
        return QByteArray();
    }

    /// The color over the white paper with the opacity (Normal, 11.3.6)
    static Color overPaper(const Color& color, double alpha)
    {
        return { 1.0 - alpha + alpha * color[0], 1.0 - alpha + alpha * color[1], 1.0 - alpha + alpha * color[2] };
    }

    /// CIE Lab with the white point D65 to sRGB: 8.6.5.4, the matrix and the transfer function of IEC 61966-2-1. The white
    /// point [0.9505 1.0000 1.0890] of the pages is the white of sRGB.
    static Color labToRGB(double L, double a, double b)
    {
        auto g = [](double x) { return x >= 6.0 / 29.0 ? x * x * x : 108.0 / 841.0 * (x - 4.0 / 29.0); };
        const double m = (L + 16.0) / 116.0;
        const double X = 0.9505 * g(m + a / 500.0);
        const double Y = g(m);
        const double Z = 1.0890 * g(m - b / 200.0);
        return { toSRGB(3.2406 * X - 1.5372 * Y - 0.4986 * Z), toSRGB(-0.9689 * X + 1.8758 * Y + 0.0415 * Z), toSRGB(0.0557 * X - 0.2040 * Y + 1.0570 * Z) };
    }

    /// DeviceCMYK to DeviceRGB without color profiles (10.4.2.5)
    static Color cmykToRGB(double c, double m, double y, double k)
    {
        return { 1.0 - std::min(1.0, c + k), 1.0 - std::min(1.0, m + k), 1.0 - std::min(1.0, y + k) };
    }

    static double toSRGB(double linear)
    {
        linear = qBound(0.0, linear, 1.0);
        return linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
    }

    /// Color management LittleCMS with the settings of the application (sRGB output)
    static PDFCMSPointer createLittleCMS(PDFCMSManager* manager, PDFCMSSettings::ColorAdaptationXYZ adaptation)
    {
        PDFCMSSettings settings = manager->getDefaultSettings();
        settings.system = PDFCMSSettings::System::LittleCMS2;
        settings.colorAdaptationXYZ = adaptation;
        manager->setSettings(settings);
        return manager->getCurrentCMS();
    }

    /// Creates the color space from its definition
    static PDFColorSpacePointer createColorSpace(const QByteArray& definition)
    {
        PDFDocument document = createDocument("/ColorSpace << /C " + definition + " >>", QByteArray(), { });
        const PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
        const PDFDictionary* colorSpaces = document.getDictionaryFromObject(resources->get("ColorSpace"));
        return PDFAbstractColorSpace::createColorSpace(colorSpaces, &document, nullptr, document.getObject(colorSpaces->get("C")));
    }

    /// Creates the shading /S of the page
    static PDFPatternPtr createShading(const PDFDocument& document)
    {
        const PDFCMSGeneric cms;
        PDFRenderErrorReporterDummy reporter;
        const PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
        const PDFDictionary* shadings = document.getDictionaryFromObject(resources->get("Shading"));
        return PDFPattern::createShadingPattern(nullptr, &document, nullptr, shadings->get("S"), QTransform(), PDFObject(), &cms, RenderingIntent::Perceptual, &reporter, false);
    }

    /// Creates the mesh of the shading for the whole page
    static PDFMesh createMesh(const PDFPatternPtr& pattern, PDFMeshLimit* limit = nullptr)
    {
        const PDFCMSGeneric cms;
        PDFRenderErrorReporterDummy reporter;
        PDFMeshQualitySettings settings;
        settings.deviceSpaceMeshingArea = QRectF(0, 0, PAGE_SIZE, PAGE_SIZE);
        settings.initResolution();
        return pattern->getShadingPattern()->createMesh(settings, &cms, RenderingIntent::Perceptual, &reporter, nullptr, limit);
    }

    /// The parameter of a point of a radial shading by its definition (8.7.4.5.4): the greatest allowed s, for which
    /// the point lies on the circle. It is found by a search from the greatest s to the least one, not by the solution of an
    /// equation. It returns nullopt, when the point is close to a place, where the result changes, so
    /// the search can't decide.
    static std::optional<double> findRadialParameter(QPointF c0, double r0, QPointF c1, double r1, bool extendStart, bool extendEnd, QPointF point)
    {
        const double last = extendEnd ? 40.0 : 1.0;
        const double first = extendStart ? -40.0 : 0.0;
        auto distance = [&](double s) { return std::hypot(point.x() - c0.x() - s * (c1.x() - c0.x()), point.y() - c0.y() - s * (c1.y() - c0.y())) - (r0 + s * (r1 - r0)); };
        auto radius = [&](double s) { return r0 + s * (r1 - r0); };

        constexpr int STEPS = 40000;
        double previous = last;
        bool isClose = radius(last) >= 0.0 && std::abs(distance(last)) < 1e-3;
        for (int i = 1; i <= STEPS; ++i)
        {
            const double current = last + (first - last) * i / STEPS;
            if (radius(previous) < 0.0 || radius(current) < 0.0)
            {
                previous = current;
                continue;
            }

            if ((distance(previous) > 0.0) != (distance(current) > 0.0))
            {
                double low = current;
                double high = previous;
                for (int j = 0; j < 60; ++j)
                {
                    const double middle = 0.5 * (low + high);
                    ((distance(middle) > 0.0) == (distance(high) > 0.0) ? high : low) = middle;
                }
                return isClose ? std::nullopt : std::make_optional(qBound(0.0, 0.5 * (low + high), 1.0));
            }

            isClose = isClose || std::abs(distance(current)) < 1e-3;
            previous = current;
        }
        return isClose ? std::nullopt : std::make_optional(PDFShadingGeometry::NOT_PAINTED);
    }
};

using Helper = ColorsAndShadingsTestHelper;

/// Counts the triangles of the meshes of a page
class MeshCounter : public PDFPageContentProcessor
{
public:
    explicit MeshCounter(const PDFDocument* document, const PDFFontCache* fontCache, const PDFICCProfileCache* iccProfileCache, const PDFCMS* cms, const PDFOptionalContentActivity* activity) :
        PDFPageContentProcessor(document->getCatalog()->getPage(0), document, fontCache, iccProfileCache, cms, activity, QTransform(), PDFMeshQualitySettings())
    {

    }

    /// Returns numbers of triangles of all meshes of the page
    static std::vector<size_t> getCounts(PDFDocument document)
    {
        const PDFCMSGeneric cms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(&document, &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(&document, &activity));
        MeshCounter counter(&document, &fontCache, &iccProfileCache, &cms, &activity);
        counter.processContents();
        return counter.m_counts;
    }

protected:
    virtual void performMeshPainting(const PDFMesh& mesh) override { m_counts.push_back(mesh.getTriangles().size()); }

private:
    std::vector<size_t> m_counts;
};

class ColorsAndShadingsTest : public QObject
{
    Q_OBJECT

private slots:
    void flatArray();
    void blendSeparable();
    void blendNonseparable();
    void blendNonseparableCMYK();

    void axialGeometry();
    void radialGeometry();
    void radialGeometryDegenerated();
    void radialGeometryApex();
    void radialGeometryAlmostTangent();
    void geometryInvalid();
    void geometryRange();

    void wrongRanges_data();
    void wrongRanges();
    void labColors_data();
    void labColors();
    void labImages();
    void indexedImageDecode();
    void jpeg2000Decode();
    void whitePoint();
    void colorSpaceTransform();
    void colorSpaceTransformD50();
    void genericTransferFunction();
    void bradfordAdaptation();
    void genericWhitePoint();
    void labDarkColors();
    void deviceColorConversion();
    void deviceCMYKOutsideOfPage();
    void deviceCMYKColors();
    void separationAll();
    void indexedImages();
    void colorKeyMask();
    void imageOfManyBits();
    void imageRefused();
    void imageErrors();
    void colorSpaceEquality();

    void softMaskOverMask();
    void softMaskValues();
    void softMaskBits();
    void matte_data();
    void matte();
    void matteWithAnotherSize();

    void shadingColors_data();
    void shadingColors();
    void shadingWithoutSeams_data();
    void shadingWithoutSeams();
    void shadingEdge();
    void shadingBackground();
    void shadingBoundingBox();
    void shadingDataPadding();
    void shadingBoundingBoxAndBackground();
    void shadingStrokeOpacity();
    void shadingLatticeDiagonal();
    void shadingFunctionOfParameter();
    void shadingTint_data();
    void shadingTint();
    void shadingSampledTint();
    void shadingProfileTable();
    void shadingNarrowStripeOfMesh();
    void shadingNone();
    void shadingOverlap();
    void shadingInClipAndBlendMode();
    void shadingSmallGradient();
    void shadingWithoutFunction();
    void shadingDomain();
    void shadingStitchedFunction();
    void shadingPatchFlags_data();
    void shadingPatchFlags();
    void shadingTriangleFlags();
    void shadingPatchFold();
    void shadingPatchCurvedEdge();
    void shadingIndexed();
    void shadingSmallPath();
    void shadingVisiblePart();
    void shadingLimit();
    void shadingComparison();
    void shadingThinArea();
    void shadingUnderClip();
    void shadingFunctions_data();
    void shadingFunctions();
    void shadingWithoutArea();
    void shadingMeshNone();
    void shadingMeshColorRounding();
    void shadingMeshOfManyParts();
    void shadingPatchShapes();
    void shadingInvalidData();
};

void ColorsAndShadingsTest::flatArray()
{
    using Array = PDFFlatArray<float, 4>;

    // The item at a fixed index, in the flat block and in the variable one
    Array array(1.0f, 2.0f, 3.0f);
    QCOMPARE(array.get<0>(), 1.0f);
    QCOMPARE(array.get<1>(), 2.0f);
    QCOMPARE(array.get<2>(), 3.0f);
    array.push_back(4.0f);
    array.push_back(5.0f);
    array.push_back(6.0f);
    const Array& constArray = array;
    QCOMPARE(constArray.get<3>(), 4.0f);
    QCOMPARE(constArray.get<4>(), 5.0f);
    QCOMPARE(constArray.get<5>(), 6.0f);
    array.get<1>() = 20.0f;
    array.get<5>() = 60.0f;
    QCOMPARE(array[1], 20.0f);
    QCOMPARE(array[5], 60.0f);

    // Items, which are removed by a resize, are not back after another one
    array.resize(2);
    QCOMPARE(array.size(), size_t(2));
    array.resize(6);
    QCOMPARE(array.size(), size_t(6));
    const std::array<float, 6> expected = { 1.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    for (size_t i = 0; i < expected.size(); ++i)
    {
        QCOMPARE(array[i], expected[i]);
    }

    array = Array(7.0f, 8.0f, 9.0f);
    array.clear();
    array.resize(3);
    QVERIFY(array == Array(0.0f, 0.0f, 0.0f));
}

void ColorsAndShadingsTest::blendSeparable()
{
    // Table 134, each function written in another way than in the library, in double
    auto multiply = [](double b, double s) { return b * s; };
    auto screen = [](double b, double s) { return 1.0 - (1.0 - b) * (1.0 - s); };
    auto hardLight = [&](double b, double s) { return s <= 0.5 ? multiply(b, 2.0 * s) : screen(b, 2.0 * s - 1.0); };
    auto formula = [&](BlendMode mode, double b, double s) -> double
    {
        switch (mode)
        {
            case BlendMode::Normal:
            case BlendMode::Compatible:
                return s;
            case BlendMode::Multiply:
                return multiply(b, s);
            case BlendMode::Screen:
                return screen(b, s);
            case BlendMode::Overlay:
                return hardLight(s, b);
            case BlendMode::Darken:
                return 0.5 * (b + s - std::abs(b - s));
            case BlendMode::Lighten:
                return 0.5 * (b + s + std::abs(b - s));
            case BlendMode::ColorDodge:
                return b == 0.0 ? 0.0 : (s == 1.0 ? 1.0 : std::min(1.0, b / (1.0 - s)));
            case BlendMode::ColorBurn:
                return b == 1.0 ? 1.0 : (s == 0.0 ? 0.0 : 1.0 - std::min(1.0, (1.0 - b) / s));
            case BlendMode::HardLight:
                return hardLight(b, s);
            case BlendMode::SoftLight:
            {
                const double d = b <= 0.25 ? 16.0 * b * b * b - 12.0 * b * b + 4.0 * b : std::sqrt(b);
                return s <= 0.5 ? b - (1.0 - 2.0 * s) * (b - b * b) : b + (2.0 * s - 1.0) * (d - b);
            }
            case BlendMode::Difference:
                return std::max(b, s) - std::min(b, s);
            case BlendMode::Exclusion:
                return b * (1.0 - s) + s * (1.0 - b);
            default:
                return std::numeric_limits<double>::quiet_NaN();
        }
    };

    for (const BlendMode mode : PDFBlendModeInfo::getBlendModes())
    {
        if (!PDFBlendModeInfo::isSeparable(mode))
        {
            continue;
        }
        for (int i = 0; i <= 16; ++i)
        {
            for (int j = 0; j <= 16; ++j)
            {
                // Multiples of 1 / 16 are exact, so also the special cases 0, 0.25, 0.5 and 1 are tested
                const double b = i / 16.0;
                const double s = j / 16.0;
                const double value = PDFBlendFunction::blend(mode, float(b), float(s));
                QVERIFY2(std::abs(value - formula(mode, b, s)) < 1e-6, qPrintable(QString("%1 %2 %3: %4").arg(PDFBlendModeInfo::getBlendModeName(mode)).arg(b).arg(s).arg(value)));
            }
        }
    }
}

/// Second formula of the functions of 11.3.5.3. SetSat is one linear map of all three components (the least one goes to
/// 0 and the greatest one to s). SetLum moves the color along the gray axis and ClipColor scales it to the gray of the
/// same luminosity just as much as it is needed, so both are one multiplication of the difference from the gray.
class NonseparableFormula
{
public:
    using Color = std::array<double, 3>;

    static double getLuminosity(const Color& c) { return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]; }
    static double getMinimum(const Color& c) { return std::min({ c[0], c[1], c[2] }); }
    static double getMaximum(const Color& c) { return std::max({ c[0], c[1], c[2] }); }
    static double getSaturation(const Color& c) { return getMaximum(c) - getMinimum(c); }

    static Color setSaturation(const Color& c, double s)
    {
        const double minimum = getMinimum(c);
        const double range = getSaturation(c);
        const double ratio = range > 0.0 ? s / range : 0.0;
        return { (c[0] - minimum) * ratio, (c[1] - minimum) * ratio, (c[2] - minimum) * ratio };
    }

    static Color setLuminosity(const Color& c, double l)
    {
        const double luminosity = getLuminosity(c);
        const double below = luminosity - getMinimum(c);
        const double above = getMaximum(c) - luminosity;
        double ratio = 1.0;
        if (below > l)
        {
            ratio = std::min(ratio, l / below);
        }
        if (above > 1.0 - l)
        {
            ratio = std::min(ratio, (1.0 - l) / above);
        }
        return { l + (c[0] - luminosity) * ratio, l + (c[1] - luminosity) * ratio, l + (c[2] - luminosity) * ratio };
    }

    static Color blend(BlendMode mode, const Color& b, const Color& s)
    {
        switch (mode)
        {
            case BlendMode::Hue:
                return setLuminosity(setSaturation(s, getSaturation(b)), getLuminosity(b));
            case BlendMode::Saturation:
                return setLuminosity(setSaturation(b, getSaturation(s)), getLuminosity(b));
            case BlendMode::Color:
                return setLuminosity(s, getLuminosity(b));
            default:
                return setLuminosity(b, getLuminosity(s));
        }
    }

    static const std::vector<BlendMode>& getModes()
    {
        static const std::vector<BlendMode> modes = { BlendMode::Hue, BlendMode::Saturation, BlendMode::Color, BlendMode::Luminosity };
        return modes;
    }
};

void ColorsAndShadingsTest::blendNonseparable()
{
    // By hand: Cb = (0.2, 0.8, 0.5), Cs = (0.9, 0.3, 0.6). Hue: Sat(Cb) = 0.6, SetSat(Cs) = (0.6, 0, 0.3), its Lum
    // is 0.18 + 0.033 = 0.213, Lum(Cb) = 0.06 + 0.472 + 0.055 = 0.587, so all components grow
    // by 0.374: (0.974, 0.374, 0.674). Nothing is clipped.
    const PDFRGB hue = PDFBlendFunction::blend_Nonseparable(BlendMode::Hue, PDFRGB{ 0.2f, 0.8f, 0.5f }, PDFRGB{ 0.9f, 0.3f, 0.6f });
    QVERIFY(std::abs(hue[0] - 0.974f) < 1e-6f && std::abs(hue[1] - 0.374f) < 1e-6f && std::abs(hue[2] - 0.674f) < 1e-6f);

    std::mt19937 generator(20261227);
    std::uniform_int_distribution<int> distribution(0, 20);
    for (int i = 0; i < 20000; ++i)
    {
        // Twentieths give also equal components, grays, 0 and 1
        std::array<double, 6> v = { };
        std::generate(v.begin(), v.end(), [&]() { return distribution(generator) / 20.0; });

        for (const BlendMode mode : NonseparableFormula::getModes())
        {
            const PDFRGB color = PDFBlendFunction::blend_Nonseparable(mode, PDFRGB{ float(v[0]), float(v[1]), float(v[2]) }, PDFRGB{ float(v[3]), float(v[4]), float(v[5]) });
            const NonseparableFormula::Color expected = NonseparableFormula::blend(mode, { v[0], v[1], v[2] }, { v[3], v[4], v[5] });
            for (size_t j = 0; j < 3; ++j)
            {
                QVERIFY2(std::abs(color[j] - expected[j]) < 1e-5, qPrintable(QString("%1, row %2: %3 != %4").arg(PDFBlendModeInfo::getBlendModeName(mode)).arg(i).arg(color[j]).arg(expected[j])));
            }

            // Gray (11.3.5.3: by the conversion to RGB and back) has no hue and saturation
            const PDFGray gray = PDFBlendFunction::blend_Nonseparable(mode, PDFGray(v[0]), PDFGray(v[3]));
            QVERIFY(std::abs(gray - (mode == BlendMode::Luminosity ? v[3] : v[0])) < 1e-6);
        }
    }
}

void ColorsAndShadingsTest::blendNonseparableCMYK()
{
    // 11.3.5.3: C, M, Y are complemented (without K), K is of the backdrop, for Luminosity of the source
    std::mt19937 generator(4);
    std::uniform_int_distribution<int> distribution(0, 20);
    for (int i = 0; i < 20000; ++i)
    {
        PDFCMYK b = { };
        PDFCMYK s = { };
        NonseparableFormula::Color complementB = { };
        NonseparableFormula::Color complementS = { };
        for (size_t j = 0; j < 4; ++j)
        {
            const double valueB = distribution(generator) / 20.0;
            const double valueS = distribution(generator) / 20.0;
            b[j] = float(valueB);
            s[j] = float(valueS);
            if (j < 3)
            {
                complementB[j] = 1.0 - valueB;
                complementS[j] = 1.0 - valueS;
            }
        }

        for (const BlendMode mode : NonseparableFormula::getModes())
        {
            const PDFCMYK color = PDFBlendFunction::blend_Nonseparable(mode, b, s);
            const NonseparableFormula::Color expected = NonseparableFormula::blend(mode, complementB, complementS);
            for (size_t j = 0; j < 3; ++j)
            {
                QVERIFY2(std::abs(color[j] - (1.0 - expected[j])) < 1e-5, qPrintable(QString("%1, row %2").arg(PDFBlendModeInfo::getBlendModeName(mode)).arg(i)));
            }
            QCOMPARE(color[3], mode == BlendMode::Luminosity ? s[3] : b[3]);
        }
    }
}

void ColorsAndShadingsTest::axialGeometry()
{
    // Axis from (10, 20) to (50, 50), its length is 50
    const PDFShadingGeometry geometry = PDFShadingGeometry::createAxial(QPointF(10, 20), QPointF(50, 50), false, false);
    QVERIFY(!geometry.isEmpty());
    QVERIFY(!geometry.isRadial());

    // The unit vectors along the axis (0.8, 0.6) and perpendicular to it (-0.6, 0.8)
    for (double s : { 0.0, 0.25, 0.7, 1.0 })
    {
        for (double w : { -300.0, 0.0, 17.0 })
        {
            const QPointF point(10 + 50 * s * 0.8 - 0.6 * w, 20 + 50 * s * 0.6 + 0.8 * w);
            const PDFReal parameter = geometry.getParameter(point + QPointF(0.8, 0.6) * (s == 0.0 ? 1e-9 : (s == 1.0 ? -1e-9 : 0.0)));
            QVERIFY(std::abs(parameter - s) < 1e-9);
        }
    }

    const QPointF before(2, 14);
    const QPointF behind(58, 56);
    QCOMPARE(geometry.getParameter(before), PDFShadingGeometry::NOT_PAINTED);
    QCOMPARE(geometry.getParameter(behind), PDFShadingGeometry::NOT_PAINTED);
    const PDFShadingGeometry extendedStart = PDFShadingGeometry::createAxial(QPointF(10, 20), QPointF(50, 50), true, false);
    QCOMPARE(extendedStart.getParameter(before), 0.0);
    QCOMPARE(extendedStart.getParameter(behind), PDFShadingGeometry::NOT_PAINTED);
    const PDFShadingGeometry extendedEnd = PDFShadingGeometry::createAxial(QPointF(10, 20), QPointF(50, 50), false, true);
    QCOMPARE(extendedEnd.getParameter(before), PDFShadingGeometry::NOT_PAINTED);
    QCOMPARE(extendedEnd.getParameter(behind), 1.0);

    // A row of points
    std::vector<PDFReal> parameters(500, 5.0);
    const QPointF start(-20.25, 11.5);
    const QPointF step(0.2, 0.125);
    geometry.getParameters(start, step, parameters.size(), parameters.data());
    for (size_t i = 0; i < parameters.size(); ++i)
    {
        QCOMPARE(parameters[i], geometry.getParameter(start + step * double(i)));
    }

    // Table 79: nothing is painted, if both points are the same, also with the extension
    const PDFShadingGeometry empty = PDFShadingGeometry::createAxial(QPointF(10, 20), QPointF(10, 20), true, true);
    QVERIFY(empty.isEmpty());
    QCOMPARE(empty.getParameter(QPointF(10, 20)), PDFShadingGeometry::NOT_PAINTED);
    QCOMPARE(empty.getParameter(QPointF(100, 20)), PDFShadingGeometry::NOT_PAINTED);
    QVERIFY(PDFShadingGeometry::createAxial(QPointF(10, 20), QPointF(std::numeric_limits<double>::infinity(), 20), true, true).isEmpty());
}

void ColorsAndShadingsTest::radialGeometry()
{
    struct Circles
    {
        QPointF c0;
        double r0;
        QPointF c1;
        double r1;
    };

    const std::vector<Circles> testCases =
    {
        { QPointF(100, 100), 20, QPointF(100, 100), 80 },   // Common center
        { QPointF(100, 100), 80, QPointF(100, 100), 0 },
        { QPointF(90, 100), 10, QPointF(110, 95), 80 },     // One circle in another one
        { QPointF(110, 95), 80, QPointF(90, 100), 10 },
        { QPointF(60, 100), 0, QPointF(100, 100), 80 },     // Different radii
        { QPointF(50, 60), 30, QPointF(150, 130), 30 },     // Equal radii
        { QPointF(60, 100), 10, QPointF(140, 110), 40 },    // Separate circles, a cone
        { QPointF(60, 100), 40, QPointF(140, 110), 10 },
        { QPointF(80, 100), 0, QPointF(150, 100), 30 },
        { QPointF(80, 100), 30, QPointF(100, 100), 40 }     // Intersecting ones
    };

    std::mt19937 generator(3);
    std::uniform_real_distribution<double> distribution(-20.0, 220.0);
    int painted = 0;
    int unpainted = 0;
    for (size_t i = 0; i < testCases.size(); ++i)
    {
        const Circles& circles = testCases[i];
        for (int extension = 0; extension < 4; ++extension)
        {
            const bool extendStart = extension & 1;
            const bool extendEnd = extension & 2;
            const PDFShadingGeometry geometry = PDFShadingGeometry::createRadial(circles.c0, circles.r0, circles.c1, circles.r1, extendStart, extendEnd);
            QVERIFY(geometry.isRadial());

            for (int j = 0; j < 25; ++j)
            {
                const QPointF point(distribution(generator), distribution(generator));
                const std::optional<double> expected = Helper::findRadialParameter(circles.c0, circles.r0, circles.c1, circles.r1, extendStart, extendEnd, point);
                if (!expected)
                {
                    continue;
                }
                const PDFReal parameter = geometry.getParameter(point);
                QVERIFY2(std::abs(parameter - *expected) < 1e-6, qPrintable(QString("circles %1, extension %2, point %3 %4: %5 != %6").arg(i).arg(extension).arg(point.x()).arg(point.y()).arg(parameter).arg(*expected)));
                ++(PDFShadingGeometry::isPainted(parameter) ? painted : unpainted);
            }

            std::vector<PDFReal> parameters(300, 5.0);
            const QPointF start(-19.75, 40.5);
            const QPointF step(0.75, 0.25);
            geometry.getParameters(start, step, parameters.size(), parameters.data());
            for (size_t j = 0; j < parameters.size(); ++j)
            {
                QCOMPARE(parameters[j], geometry.getParameter(start + step * double(j)));
            }
        }
    }
    QVERIFY(painted > 200);
    QVERIFY(unpainted > 200);
}

void ColorsAndShadingsTest::radialGeometryDegenerated()
{
    // Circles with the center (10 s, 0) and with the radius 10 s have a common tangent x = 0 in the origin. The point
    // (x, y) lies on the one with s = (x^2 + y^2) / (20 x), if x is positive, and on none, if it is negative.
    const PDFShadingGeometry tangent = PDFShadingGeometry::createRadial(QPointF(0, 0), 0, QPointF(10, 0), 10, true, true);
    QVERIFY(std::abs(tangent.getParameter(QPointF(5, 5)) - 0.5) < 1e-12);
    QVERIFY(std::abs(tangent.getParameter(QPointF(1, 3)) - 0.5) < 1e-12);
    QCOMPARE(tangent.getParameter(QPointF(1, 10)), 1.0);
    QCOMPARE(tangent.getParameter(QPointF(-1, 10)), PDFShadingGeometry::NOT_PAINTED);

    // The coordinates are rounded in documents: the center moves a bit faster than the radius grows. The point must not
    // be painted by a circle, which is a million times larger.
    const PDFShadingGeometry nearTangent = PDFShadingGeometry::createRadial(QPointF(0, 0), 0, QPointF(10.000001, 0), 10, true, true);
    QVERIFY(std::abs(nearTangent.getParameter(QPointF(5, 5)) - 0.5) < 1e-5);

    // Table 80: both radii are zero; a negative radius; the same circles
    QVERIFY(PDFShadingGeometry::createRadial(QPointF(0, 0), 0, QPointF(10, 0), 0, true, true).isEmpty());
    QVERIFY(PDFShadingGeometry::createRadial(QPointF(0, 0), 5, QPointF(10, 0), -5, true, true).isEmpty());
    QVERIFY(PDFShadingGeometry::createRadial(QPointF(3, 3), 5, QPointF(3, 3), 5, true, true).isEmpty());
    QVERIFY(PDFShadingGeometry().isEmpty());
    QCOMPARE(PDFShadingGeometry().getParameter(QPointF(0, 0)), PDFShadingGeometry::NOT_PAINTED);
}

void ColorsAndShadingsTest::radialGeometryApex()
{
    // The apex of the circles is painted by the extension also when its circle (with zero radius) is computed with a rounding
    // error. The coordinates are random, so many different errors occur. The points close to the apex are painted too.
    std::mt19937 generator(11);
    std::uniform_real_distribution<double> distribution(0.0, 1.0);
    for (int i = 0; i < 20000; ++i)
    {
        const double size = std::pow(10.0, 6.0 * distribution(generator));
        const QPointF startCenter(600.0 * distribution(generator), 800.0 * distribution(generator));
        const double startRadius = size * (0.5 + 0.5 * distribution(generator));
        const double endRadius = startRadius * (0.3 + 0.6 * distribution(generator));
        const double radiusChange = endRadius - startRadius;

        // One circle is inside of the other one: the center moves slower than the radius changes
        const double angle = 2.0 * M_PI * distribution(generator);
        const double centerChange = std::abs(radiusChange) * (i % 4 == 0 ? 0.0 : 0.99 * distribution(generator));
        const QPointF centerVector(centerChange * std::cos(angle), centerChange * std::sin(angle));
        const QPointF apex = startCenter + centerVector * (startRadius / -radiusChange);

        const PDFShadingGeometry shrinking = PDFShadingGeometry::createRadial(startCenter, startRadius, startCenter + centerVector, endRadius, true, true);
        const PDFShadingGeometry growing = PDFShadingGeometry::createRadial(startCenter + centerVector, endRadius, startCenter, startRadius, true, true);
        const QPointF offset = i % 2 ? QPointF() : QPointF(1e-7, -1e-7);
        QCOMPARE(shrinking.getParameter(apex + offset), 1.0);
        QCOMPARE(growing.getParameter(apex + offset), 0.0);
    }

    // The point next to the common point of all circles is painted, the area behind the common tangent isn't
    const PDFShadingGeometry tangent = PDFShadingGeometry::createRadial(QPointF(100, 100), 0, QPointF(110, 100), 10, true, true);
    QCOMPARE(tangent.getParameter(QPointF(101, 180)), 1.0);
    QCOMPARE(tangent.getParameter(QPointF(99, 180)), PDFShadingGeometry::NOT_PAINTED);

    // Range of the parameter for the strips: the circle through (101, 180) has s = (1 + 6400) / 20 = 320
    QVERIFY(tangent.getParameterRange(QRectF(0, 0, 200, 200)).end >= 320.05);

    // A point, which isn't finite
    const double infinity = std::numeric_limits<double>::infinity();
    for (const PDFShadingGeometry& geometry : { tangent, PDFShadingGeometry::createAxial(QPointF(0, 0), QPointF(1, 0), true, true) })
    {
        QCOMPARE(geometry.getParameter(QPointF(infinity, 0)), PDFShadingGeometry::NOT_PAINTED);
        QCOMPARE(geometry.getParameter(QPointF(0, std::numeric_limits<double>::quiet_NaN())), PDFShadingGeometry::NOT_PAINTED);
    }
}

void ColorsAndShadingsTest::radialGeometryAlmostTangent()
{
    // The distance of the centers is almost the difference of the radii: 30 and 30 +- 0.01 (a cone, and a circle inside of another one). A point
    // of the circle s has the parameter s, or a greater one, on whose circle it lies too.
    std::mt19937 generator(7);
    std::uniform_real_distribution<double> distribution(0.0, 1.0);
    for (const double distance : { 30.01, 29.99 })
    {
        for (const bool isReversed : { false, true })
        {
            const QPointF c0(100, 100);
            const QPointF c1(100 + distance, 100);
            const PDFShadingGeometry geometry = isReversed ? PDFShadingGeometry::createRadial(c1, 40, c0, 10, false, false) : PDFShadingGeometry::createRadial(c0, 10, c1, 40, false, false);
            for (int i = 0; i < 2000; ++i)
            {
                const double s = 0.001 + 0.998 * distribution(generator);
                const double angle = 2.0 * M_PI * distribution(generator);
                const QPointF point = geometry.getCenter(s) + geometry.getRadius(s) * QPointF(std::cos(angle), std::sin(angle));
                const double parameter = geometry.getParameter(point);
                QVERIFY(parameter >= s - 1e-6);
                const QPointF vector = point - geometry.getCenter(parameter);
                QVERIFY(std::abs(std::hypot(vector.x(), vector.y()) - geometry.getRadius(parameter)) < 1e-6);
            }

            // Points out of all circles, and inside of all of them
            QCOMPARE(geometry.getParameter(QPointF(80, 100)), PDFShadingGeometry::NOT_PAINTED);
            QCOMPARE(geometry.getParameter(QPointF(100, 160)), PDFShadingGeometry::NOT_PAINTED);
            QCOMPARE(geometry.getParameter(QPointF(100, 100)), PDFShadingGeometry::NOT_PAINTED);
        }
    }

    // On the line through the apex, perpendicular to the axis, there is no circle
    QCOMPARE(PDFShadingGeometry::createRadial(QPointF(100, 100), 0, QPointF(130.01, 100), 30, true, true).getParameter(QPointF(100, 150)), PDFShadingGeometry::NOT_PAINTED);

    // The start circle is a point: it lies on the circle 0, and also the apex, where all circles are closer to each other
    for (const double distance : { 30.01, 29.99 })
    {
        const PDFShadingGeometry point = PDFShadingGeometry::createRadial(QPointF(100, 100), 0, QPointF(100 + distance, 100), 30, true, true);
        QVERIFY(PDFShadingGeometry::isPainted(point.getParameter(QPointF(100, 100))));
        const PDFShadingGeometry apex = PDFShadingGeometry::createRadial(QPointF(100 + distance, 100), 45, QPointF(100, 100), 15, true, true);
        QVERIFY(PDFShadingGeometry::isPainted(apex.getParameter(QPointF(100 - 0.5 * distance, 100))));
    }
}

void ColorsAndShadingsTest::geometryInvalid()
{
    // Coordinates, which are not finite, and radii, which are not allowed, paint nothing
    const double infinity = std::numeric_limits<double>::infinity();
    const QPointF point(10, 20);
    for (const QPointF& invalid : { QPointF(infinity, 20), QPointF(10, infinity) })
    {
        QVERIFY(PDFShadingGeometry::createAxial(invalid, point, true, true).isEmpty());
        QVERIFY(PDFShadingGeometry::createAxial(point, invalid, true, true).isEmpty());
        QVERIFY(PDFShadingGeometry::createRadial(invalid, 1, point, 2, true, true).isEmpty());
        QVERIFY(PDFShadingGeometry::createRadial(point, 1, invalid, 2, true, true).isEmpty());
    }
    QVERIFY(PDFShadingGeometry::createRadial(point, infinity, point, 2, true, true).isEmpty());
    QVERIFY(PDFShadingGeometry::createRadial(point, -1, QPointF(0, 0), 2, true, true).isEmpty());
    QVERIFY(PDFShadingGeometry::createRadial(point, 2, QPointF(0, 0), -1, true, true).isEmpty());

    // An empty geometry has no range of parameters, and touches nothing. The parameters of a row with an invalid step.
    const PDFShadingGeometry empty;
    const QRectF area(0, 0, 200, 200);
    QVERIFY(empty.getParameterRange(area).start > empty.getParameterRange(area).end);
    QVERIFY(!empty.isTouched(area, { 0.0, 1.0 }));
    const PDFShadingGeometry axial = PDFShadingGeometry::createAxial(QPointF(100, 0), QPointF(200, 0), false, false);
    for (const QPointF& step : { QPointF(infinity, 0), QPointF(0, infinity) })
    {
        std::vector<PDFReal> parameters(3, 5.0);
        axial.getParameters(QPointF(150, 0), step, parameters.size(), parameters.data());
        QCOMPARE(parameters, std::vector<PDFReal>(3, PDFShadingGeometry::NOT_PAINTED));
    }

    // Lines of the axial geometry: the area from 120 to 140 has the parameters 0.2 to 0.4
    const QRectF part(120, 0, 20, 10);
    QVERIFY(axial.isTouched(part, { 0.0, 0.25 }));
    QVERIFY(axial.isTouched(part, { 0.3, 0.9 }));
    QVERIFY(!axial.isTouched(part, { 0.0, 0.19 }));
    QVERIFY(!axial.isTouched(part, { 0.41, 0.9 }));
}

void ColorsAndShadingsTest::geometryRange()
{
    // The strips between the parameters of the range have to paint every painted point of the area: the point
    // lies on a circle, whose (not bounded) parameter is in the range. The circles are composed of quads.
    const QRectF area(0, 0, 200, 200);
    const std::vector<PDFShadingGeometry> geometries =
    {
        PDFShadingGeometry::createRadial(QPointF(60, 100), 10, QPointF(100, 90), 20, true, true),
        PDFShadingGeometry::createRadial(QPointF(100, 100), 10, QPointF(105, 100), 20, true, true),
        PDFShadingGeometry::createRadial(QPointF(100, 100), 0, QPointF(110, 100), 10, true, true),
        PDFShadingGeometry::createRadial(QPointF(100, 100), 30, QPointF(110, 105), 30, true, true),
        PDFShadingGeometry::createRadial(QPointF(100, 100), 30, QPointF(120, 105), 5, true, true)
    };

    for (size_t i = 0; i < geometries.size(); ++i)
    {
        const PDFShadingGeometry& geometry = geometries[i];
        const PDFShadingGeometry::Range range = geometry.getParameterRange(area);
        QVERIFY(range.start <= 0.0 && range.end >= 1.0);

        const std::vector<PDFReal> angles = geometry.getAngles(360, true);
        QVERIFY(std::is_sorted(angles.cbegin(), angles.cend()));
        QVERIFY(angles.back() - angles.front() < 2.0 * M_PI);

        auto isCovered = [&](const PDFShadingGeometry::Range& strip, QPointF point)
        {
            for (size_t j = 0; j < angles.size(); ++j)
            {
                const double angle1 = angles[j];
                const double angle2 = angles[(j + 1) % angles.size()];
                auto getPoint = [&](double s, double angle) { return geometry.getCenter(s) + geometry.getRadius(s) * QPointF(std::cos(angle), std::sin(angle)); };
                const QPolygonF quad = { getPoint(strip.start, angle1), getPoint(strip.start, angle2), getPoint(strip.end, angle2), getPoint(strip.end, angle1) };
                for (const QPolygonF& triangle : { QPolygonF({ quad[0], quad[1], quad[2] }), QPolygonF({ quad[0], quad[2], quad[3] }) })
                {
                    if (triangle.containsPoint(point, Qt::WindingFill))
                    {
                        return true;
                    }
                }
            }
            return false;
        };

        for (int x = 3; x < 200; x += 21)
        {
            for (int y = 5; y < 200; y += 19)
            {
                const QPointF point(x, y);
                const PDFReal parameter = geometry.getParameter(point);

                // Points next to the edges of the painted area depend on the replacement of arcs by lines
                bool isEdge = false;
                for (const QPointF& offset : { QPointF(1, 0), QPointF(-1, 0), QPointF(0, 1), QPointF(0, -1) })
                {
                    isEdge = isEdge || PDFShadingGeometry::isPainted(geometry.getParameter(point + offset)) != PDFShadingGeometry::isPainted(parameter);
                }
                if (!isEdge)
                {
                    QVERIFY2(isCovered(range, point) == PDFShadingGeometry::isPainted(parameter), qPrintable(QString("%1: %2 %3").arg(i).arg(x).arg(y)));
                }

                // A part of the range, which paints the area, is never refused
                if (parameter > 0.0 && parameter < 1.0)
                {
                    QVERIFY(geometry.isTouched(QRectF(x - 1, y - 1, 2, 2), { parameter - 0.01, parameter + 0.01 }));
                }
            }
        }
    }

    // A small area, which is crossed only by some of the circles
    const PDFShadingGeometry growing = PDFShadingGeometry::createRadial(QPointF(0, 0), 0, QPointF(0, 0), 100, false, false);
    QVERIFY(growing.isTouched(QRectF(50, 0, 1, 1), { 0.0, 1.0 }));
    QVERIFY(growing.isTouched(QRectF(50, 0, 1, 1), { 0.4, 0.6 }));
    QVERIFY(!growing.isTouched(QRectF(50, 0, 1, 1), { 0.0, 0.4 }));
    QVERIFY(!growing.isTouched(QRectF(50, 0, 1, 1), { 0.6, 1.0 }));

    // Circles out of the area, and circles around the area
    QVERIFY(!geometries[0].isTouched(QRectF(0, 0, 10, 10), { 0.0, 1.0 }));
    const PDFShadingGeometry large = PDFShadingGeometry::createRadial(QPointF(0, 0), 100, QPointF(0, 0), 200, false, false);
    QVERIFY(!large.isTouched(QRectF(0, 0, 10, 10), { 0.0, 1.0 }));
}

void ColorsAndShadingsTest::wrongRanges_data()
{
    // Tables 64 and 65: the minimum is before the maximum. An array with another order, with too large numbers, with an item that is not a number or of
    // another size is not valid, so it has no effect, also on the components with a right pair.
    QTest::addColumn<QByteArray>("space");
    QTest::addColumn<QByteArray>("range");
    QTest::addColumn<QList<double>>("expected");
    const QByteArray lab = "[/Lab << /WhitePoint [0.9505 1.0000 1.0890] $ >>]";
    const QByteArray huge = QByteArray("9").repeated(60) + ".0";
    const QList<double> labDefault = { 0, 100, -100, 100, -100, 100 };
    QTest::newRow("Lab, none") << lab << QByteArray() << labDefault;
    QTest::newRow("Lab, right") << lab << QByteArray("/Range [-20 30 5 5]") << QList<double>{ 0, 100, -20, 30, 5, 5 };
    QTest::newRow("Lab, order") << lab << QByteArray("/Range [127 -128 127 -128]") << labDefault;
    QTest::newRow("Lab, order of one pair") << lab << QByteArray("/Range [-20 20 20 -20]") << labDefault;
    QTest::newRow("Lab, large number") << lab << "/Range [-20 20 0 " + huge + "]" << labDefault;
    QTest::newRow("Lab, large negative number") << lab << "/Range [-" + huge + " 20 -20 20]" << labDefault;
    QTest::newRow("Lab, size") << lab << QByteArray("/Range [-20 20]") << labDefault;
    QTest::newRow("Lab, longer") << lab << QByteArray("/Range [-50 50 -50 50 0 1]") << labDefault;
    QTest::newRow("Lab, not a number") << lab << QByteArray("/Range [/X 50 -50 50]") << labDefault;
    for (const int count : { 1, 3, 4 })
    {
        const QByteArray space = "ICCBased " + QByteArray::number(count);
        QList<double> all;
        QList<double> part;
        QByteArray order = "/Range [";
        QByteArray pair = "/Range [";
        QByteArray large = "/Range [";
        QByteArray right = "/Range [";
        for (int i = 0; i < count; ++i)
        {
            all << 0.0 << 1.0;
            part << 0.25 << 0.5;
            order += "1 0 ";
            pair += i + 1 < count ? "0.25 0.5 " : "0.5 0.25 ";
            large += "0.25 " + (i + 1 < count ? QByteArray("0.5 ") : huge);
            right += "0.25 0.5 ";
        }
        QTest::newRow((space + ", none").constData()) << space << QByteArray() << all;
        QTest::newRow((space + ", right").constData()) << space << right + "]" << part;
        QTest::newRow((space + ", longer").constData()) << space << right + "0.25 0.5]" << all;
        QTest::newRow((space + ", not a number").constData()) << space << QByteArray(right).replace("[0.25", "[/X") + "]" << all;
        QTest::newRow((space + ", order").constData()) << space << order + "]" << all;
        QTest::newRow((space + ", order of one pair").constData()) << space << pair + "]" << all;
        QTest::newRow((space + ", large number").constData()) << space << large + "]" << all;
    }
}

void ColorsAndShadingsTest::wrongRanges()
{
    QFETCH(QByteArray, space);
    QFETCH(QByteArray, range);
    QFETCH(QList<double>, expected);
    const auto create = [&space](const QByteArray& entry)
    {
        const bool isProfile = space.startsWith("ICCBased");
        const QByteArray profile = Helper::createStream(isProfile ? "/N " + space.last(1) + " " + entry : QByteArray(), "no profile");
        const QByteArray definition = isProfile ? QByteArray("[/ICCBased 5 0 R]") : QByteArray(space).replace("$", entry);
        PDFDocument document = Helper::createDocument("/ColorSpace << /C " + definition + " >>", QByteArray(), { profile });
        const PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
        const PDFDictionary* colorSpaces = document.getDictionaryFromObject(resources->get("ColorSpace"));
        return PDFAbstractColorSpace::createColorSpace(colorSpaces, &document, nullptr, document.getObject(colorSpaces->get("C")));
    };
    const PDFColorSpacePointer colorSpace = create(range);
    QVERIFY(colorSpace);
    QCOMPARE(qsizetype(2 * colorSpace->getColorComponentCount()), expected.size());
    const bool isLab = colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Lab;
    PDFColor color;
    PDFColor limited;
    for (size_t i = 0; i < colorSpace->getColorComponentCount(); ++i)
    {
        const auto [minimum, maximum] = colorSpace->getColorComponentRange(i);
        QCOMPARE(double(minimum), expected[qsizetype(2 * i)]);
        QCOMPARE(double(maximum), expected[qsizetype(2 * i + 1)]);

        // Out of the narrow ranges
        const float value = isLab ? (i == 0 ? 60.0f : 45.0f) : i % 2 == 0 ? 0.75f : 0.125f;
        color.push_back(value);
        limited.push_back(float(std::clamp(double(value), expected[qsizetype(2 * i)], expected[qsizetype(2 * i + 1)])));
    }

    // The color is that of the color cut to the ranges in the space without the entry
    const PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    const PDFColorSpacePointer plain = create(QByteArray());
    QCOMPARE(colorSpace->getColor(color, &cms, RenderingIntent::Perceptual, &reporter), plain->getColor(limited, &cms, RenderingIntent::Perceptual, &reporter));
}

void ColorsAndShadingsTest::labColors_data()
{
    QTest::addColumn<QByteArray>("resources");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QList<double>>("lab");

    const QByteArray range = "[/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-128 127 -128 127] >>]";
    const QByteArray defaultRange = "[/Lab << /WhitePoint [0.9505 1.0000 1.0890] >>]";
    const QByteArray spaces = "/ColorSpace << /C " + range + " /D " + defaultRange + " /I [/ICCBased 5 0 R] >> ";

    // 8.6.5.4: the operands are L*, a*, b*. The components are real values in an ICCBased space with such a range too (8.6.5.5).
    QTest::newRow("fill gray") << spaces << QByteArray("/C cs 50 0 0 sc 0 0 200 200 re f") << QList<double>{ 50, 0, 0 };
    QTest::newRow("fill color") << spaces << QByteArray("/C cs 60 20 -30 scn 0 0 200 200 re f") << QList<double>{ 60, 20, -30 };
    QTest::newRow("stroke") << spaces << QByteArray("/C CS 60 -20 30 SC 180 w 0 100 m 200 100 l S") << QList<double>{ 60, -20, 30 };
    QTest::newRow("ICCBased") << spaces << QByteArray("/I cs 60 20 -30 scn 0 0 200 200 re f") << QList<double>{ 60, 20, -30 };

    // Table 64: the default range is -100 to 100, values out of the range are adjusted
    QTest::newRow("range") << spaces << QByteArray("/D cs 20 0 -120 scn 0 0 200 200 re f") << QList<double>{ 20, 0, -100 };

    // A wrong range has no effect at all, also its right pair
    const QByteArray wrongSpaces = "/ColorSpace << /N [/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [/X 50 -50 50] >>] /L [/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-50 50 -50 50 0 1] >>] >>";
    QTest::newRow("range with an item that is not a number") << wrongSpaces << QByteArray("/N cs 40 0 -80 scn 0 0 200 200 re f") << QList<double>{ 40, 0, -80 };
    QTest::newRow("longer range") << wrongSpaces << QByteArray("/L cs 40 0 -80 scn 0 0 200 200 re f") << QList<double>{ 40, 0, -80 };

    const QByteArray function = "/Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [40 20 -30] /C1 [80 20 -30] >>";
    QTest::newRow("shading") << QByteArray("/Shading << /S << /ShadingType 2 /ColorSpace " + range + " /Coords [0 0 0 200] " + function + " >> >>")
                             << QByteArray("/S sh") << QList<double>{ 60, 20, -30 };
    QTest::newRow("background") << QByteArray("/Pattern << /P << /PatternType 2 /Shading << /ShadingType 2 /ColorSpace " + range + " /Background [60 20 -30] /Coords [0 0 0 1] " + function + " >> >> >>")
                                << QByteArray("/Pattern cs /P scn 0 0 200 200 re f") << QList<double>{ 60, 20, -30 };
    QTest::newRow("separation") << QByteArray("/ColorSpace << /C [/Separation /Ink " + range + " << /FunctionType 2 /N 1 /Domain [0 1] /C0 [100 0 0] /C1 [20 40 -60] >>] >>")
                                << QByteArray("/C cs 0.5 scn 0 0 200 200 re f") << QList<double>{ 60, 20, -30 };
    QTest::newRow("uncolored pattern") << QByteArray("/ColorSpace << /C [/Pattern " + range + "] >> /Pattern << /P 6 0 R >>")
                                       << QByteArray("/C cs 60 20 -30 /P scn 0 0 200 200 re f") << QList<double>{ 60, 20, -30 };
}

void ColorsAndShadingsTest::labColors()
{
    QFETCH(QByteArray, resources);
    QFETCH(QByteArray, content);
    QFETCH(QList<double>, lab);

    // The profile can't be read by the generic color management, which uses the alternate color space
    const QByteArray profile = Helper::createStream("/N 3 /Range [0 100 -128 127 -128 127] /Alternate [/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-128 127 -128 127] >>]", "no profile");
    const QByteArray cell = Helper::createStream("/PatternType 1 /PaintType 2 /TilingType 1 /BBox [0 0 200 200] /XStep 200 /YStep 200 /Resources << >>", "0 0 200 200 re f");
    const Helper::Color color = Helper::labToRGB(lab[0], lab[1], lab[2]);
    const QByteArray difference = Helper::compare(Helper::createDocument(resources, content, { profile, cell }), { { 100.5, 100.5, color } }, 0.012);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::labImages()
{
    // Two pixels of 8 bits. Table 88: without /Decode the samples are mapped to 0 - 100 and to the /Range (-128 to 127, so a byte v is
    // the value v - 128). With /Decode they are mapped by it. The bytes of a color table of an Indexed space are mapped as
    // the samples without /Decode (8.6.6.3).
    const QByteArray lab = "[/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-128 127 -128 127] >>]";
    const QByteArray data = Helper::toBytes({ 153, 148, 98, 204, 108, 158 });
    const std::vector<Helper::Point> points = { { 50.5, 100.5, Helper::labToRGB(60, 20, -30) }, { 150.5, 100.5, Helper::labToRGB(80, -20, 30) } };
    const QByteArray resources = "/XObject << /I 5 0 R >>";
    const QByteArray content = "200 0 0 200 0 0 cm /I Do";
    const QByteArray mask = "/SMask 6 0 R";
    const QByteArray maskImage = Helper::createImage(1, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8", Helper::toBytes({ 255 }));

    QByteArray table = "<";
    table += data.toHex() + ">";

    const QByteArray iccBased = "[/ICCBased 7 0 R]";
    const QByteArray profile = Helper::createStream("/N 3 /Range [0 100 -128 127 -128 127] /Alternate " + lab, "no profile");

    // Decode [0 50 ...]: L of the first pixel is 153 / 255 * 50 = 30, a and b are the halves too
    const std::vector<Helper::Point> halfPoints = { { 50.5, 100.5, Helper::labToRGB(30, 10, -15) }, { 150.5, 100.5, Helper::labToRGB(40, -10, 15) } };

    const std::vector<std::pair<QByteArray, std::vector<Helper::Point>>> images =
    {
        { Helper::createImage(2, 1, "/BitsPerComponent 8 /ColorSpace " + lab, data), points },
        { Helper::createImage(2, 1, "/BitsPerComponent 8 /ColorSpace " + lab + mask, data), points },
        { Helper::createImage(2, 1, "/BitsPerComponent 8 /ColorSpace " + lab + " /Mask [0 0 0 0 0 0]", data), points },
        { Helper::createImage(2, 1, "/BitsPerComponent 8 /Decode [0 100 -128 127 -128 127] /ColorSpace " + lab, data), points },
        { Helper::createImage(2, 1, "/BitsPerComponent 8 /Decode [0 50 -64 63.5 -64 63.5] /ColorSpace " + lab, data), halfPoints },
        { Helper::createImage(2, 1, "/BitsPerComponent 8 /ColorSpace [/Indexed " + lab + " 1 " + table + "]", Helper::toBytes({ 0, 1 })), points },
        { Helper::createImage(2, 1, "/BitsPerComponent 8 /ColorSpace " + iccBased, data), points }
    };
    for (size_t i = 0; i < images.size(); ++i)
    {
        // The transparency renderer converts the same samples by PDFAbstractColorSpace::transform, which has no generic
        // conversion of CIE based colors, so it is not here
        const QByteArray difference = Helper::compare(Helper::createDocument(resources, content, { images[i].first, maskImage, profile }), images[i].second, 0.012);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::indexedImageDecode()
{
    // Four colors: red, green, blue, black. The samples are 0, 1, 2, 3 of 2 bits, /Decode [3 0] reverses them, [0 1.2] gives
    // 0, 0.4, 0.8 and 1.2, which are rounded to 0, 0, 1 and 1 (8.6.6.3).
    const QByteArray space = "/ColorSpace [/Indexed /DeviceRGB 3 <FF0000 00FF00 0000FF 000000>] /BitsPerComponent 2";
    const QByteArray data = Helper::toBytes({ 0x1B });
    const std::vector<Helper::Color> colors = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 0 } };
    const QByteArray maskImage = Helper::createImage(1, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8", Helper::toBytes({ 255 }));

    const std::vector<std::pair<QByteArray, std::vector<size_t>>> decodes = { { "", { 0, 1, 2, 3 } }, { "/Decode [3 0]", { 3, 2, 1, 0 } }, { "/Decode [0 1.2]", { 0, 0, 1, 1 } } };
    for (const auto& decode : decodes)
    {
        for (const QByteArray& mask : { QByteArray(), QByteArray(" /SMask 6 0 R") })
        {
            std::vector<Helper::Point> points;
            for (size_t i = 0; i < 4; ++i)
            {
                points.push_back({ 25.5 + 50.0 * double(i), 100.5, colors[decode.second[i]] });
            }
            const QByteArray image = Helper::createImage(4, 1, space + decode.first + mask, data);
            const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image, maskImage }), points, 0.012);
            QVERIFY2(difference.isEmpty(), (decode.first + mask + ": " + difference).constData());
        }
    }
}

void ColorsAndShadingsTest::jpeg2000Decode()
{
    // Table 87: /Decode is ignored, when the filter is JPXDecode and /ColorSpace is absent
    QImage picture(64, 64, QImage::Format_RGB888);
    picture.fill(QColor(204, 102, 51));
    PDFImage::ImageEncodeOptions options;
    options.compression = PDFImage::ImageCompression::JPEG2000;
    const PDFStream stream = PDFImage::createStreamFromImage(picture, options);
    const QByteArray data = *stream.getContent();

    const Helper::Color color = { 0.8, 0.4, 0.2 };
    const Helper::Color inverted = { 0.2, 0.6, 0.8 };
    for (const auto& [space, expected] : { std::make_pair(QByteArray(), color), std::make_pair(QByteArray("/ColorSpace /DeviceRGB "), inverted) })
    {
        const QByteArray image = Helper::createImage(64, 64, space + "/Filter /JPXDecode /Decode [1 0 1 0 1 0]", data);
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image }), { { 100.5, 100.5, expected } }, 0.012);
        QVERIFY2(difference.isEmpty(), (space + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::whitePoint()
{
    // 8.6.5.3: the white point of a CIE based space is the lightest achromatic color of the output, so it is white, and the neutral
    // colors are gray. 8.6.5.4: L* = 50 has Y = ((50 + 16) / 116)^3 = 0.184187, CalGray with gamma 2.2 the same Y for
    // the gray 0.184187^(1 / 2.2) = 0.463546. Output is sRGB, the gray of this Y is toSRGB(Y) = 0.4663.
    using Adaptation = PDFCMSSettings::ColorAdaptationXYZ;
    const double Y = std::pow(66.0 / 116.0, 3.0);
    const double gray = Helper::toSRGB(Y);

    for (const Adaptation adaptation : { Adaptation::XYZScaling, Adaptation::CAT97, Adaptation::CAT02, Adaptation::Bradford })
    {
        PDFCMSManager manager(nullptr);
        const PDFCMSPointer cms = Helper::createLittleCMS(&manager, adaptation);
        PDFRenderErrorReporterDummy reporter;

        // White points D65, D50 and A
        for (const QByteArray& white : { QByteArray("[0.9505 1.0000 1.0890]"), QByteArray("[0.9642 1.0000 0.8249]"), QByteArray("[1.0985 1.0000 0.3558]") })
        {
            const PDFColorSpacePointer lab = Helper::createColorSpace("[/Lab << /WhitePoint " + white + " >>]");
            const PDFColorSpacePointer calGray = Helper::createColorSpace("[/CalGray << /Gamma 2.2 /WhitePoint " + white + " >>]");

            const std::vector<std::tuple<PDFColorSpacePointer, PDFColor, double>> colors =
            {
                { lab, PDFColor(100.0f, 0.0f, 0.0f), 1.0 },
                { lab, PDFColor(50.0f, 0.0f, 0.0f), gray },
                { calGray, PDFColor(1.0f), 1.0 },
                { calGray, PDFColor(float(std::pow(Y, 1.0 / 2.2))), gray }
            };
            for (const auto& [colorSpace, color, expected] : colors)
            {
                const QColor result = colorSpace->getColor(color, cms.data(), RenderingIntent::RelativeColorimetric, &reporter);
                const Helper::Color value = { result.redF(), result.greenF(), result.blueF() };
                QVERIFY2(Helper::isEqual(value, { expected, expected, expected }, 0.008), (white + ": " + Helper::toText(value)).constData());

                // The same color of an image
                std::vector<float> buffer;
                for (size_t i = 0; i < color.size(); ++i)
                {
                    buffer.push_back(color[i]);
                }
                std::array<unsigned char, 3> rgb = { };
                colorSpace->fillRGBBuffer(buffer, rgb.data(), RenderingIntent::RelativeColorimetric, cms.data(), &reporter);
                const Helper::Color imageValue = { rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0 };
                QVERIFY2(Helper::isEqual(imageValue, { expected, expected, expected }, 0.012), (white + ": " + Helper::toText(imageValue)).constData());
            }
        }
    }
}

void ColorsAndShadingsTest::colorSpaceTransform()
{
    PDFCMSManager manager(nullptr);
    const PDFCMSPointer cms = Helper::createLittleCMS(&manager, PDFCMSSettings::ColorAdaptationXYZ::Bradford);
    PDFRenderErrorReporterDummy reporter;

    const PDFColorSpacePointer rgb = Helper::createColorSpace("/DeviceRGB");
    const PDFColorSpacePointer lab = Helper::createColorSpace("[/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-128 127 -128 127] >>]");
    const PDFColorSpacePointer calGray = Helper::createColorSpace("[/CalGray << /Gamma 2.2 /WhitePoint [0.9505 1.0000 1.0890] >>]");
    const PDFColorSpacePointer indexed = Helper::createColorSpace("[/Indexed [/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-128 127 -128 127] >>] 1 <000000 999462>]");

    // The primaries of sRGB and gamma 2.2
    const PDFColorSpacePointer calRGB = Helper::createColorSpace("[/CalRGB << /WhitePoint [0.9505 1.0000 1.0890] /Gamma [2.2 2.2 2.2] /Matrix [0.4124 0.2126 0.0193 0.3576 0.7152 0.1192 0.1805 0.0722 0.9505] >>]");

    auto transform = [&](const PDFColorSpacePointer& source, const PDFColorSpacePointer& target, std::vector<float> input)
    {
        std::vector<float> output(target->getColorComponentCount(), -1.0f);
        const bool isOk = PDFAbstractColorSpace::transform(source.data(), target.data(), cms.data(), RenderingIntent::RelativeColorimetric,
                                                           PDFColorBuffer(input.data(), input.size()), PDFColorBuffer(output.data(), output.size()), &reporter);
        Helper::Color result = { -1.0, -1.0, -1.0 };
        for (size_t i = 0; isOk && i < result.size(); ++i)
        {
            result[i] = output[qMin(i, output.size() - 1)];
        }
        return result;
    };
    auto check = [](const Helper::Color& value, const Helper::Color& expected) { return Helper::isEqual(value, expected, 0.01); };

    // Input are the values of the components (Lab 60 20 -30), not the fractions of the ranges
    const Helper::Color color = Helper::labToRGB(60, 20, -30);
    QVERIFY(check(transform(lab, rgb, { 100, 0, 0 }), { 1, 1, 1 }));
    QVERIFY2(check(transform(lab, rgb, { 60, 20, -30 }), color), Helper::toText(transform(lab, rgb, { 60, 20, -30 })).constData());
    QVERIFY(check(transform(indexed, rgb, { 1 }), color));

    // The white of CalGray and CalRGB is the white of the target, and back
    QVERIFY(check(transform(calGray, rgb, { 1 }), { 1, 1, 1 }));
    QVERIFY(check(transform(calRGB, rgb, { 1, 1, 1 }), { 1, 1, 1 }));
    QVERIFY(check(transform(calRGB, rgb, { 1, 0, 0 }), { 1, 0, 0 }));
    QVERIFY(check(transform(rgb, calGray, { 1, 1, 1 }), { 1, 1, 1 }));
    QVERIFY(check(transform(rgb, calRGB, { 1, 1, 1 }), { 1, 1, 1 }));

    // The gray of CalGray is by Y: the green of sRGB has Y = 0.7152, so the gray is 0.7152^(1 / 2.2) = 0.8587. The gray 0.5 of
    // sRGB has the linear value ((0.5 + 0.055) / 1.055)^2.4 = 0.2140, so it is 0.2140^(1 / 2.2) = 0.4961.
    const double green = std::pow(0.7152, 1.0 / 2.2);
    const double half = std::pow(std::pow(0.555 / 1.055, 2.4), 1.0 / 2.2);
    QVERIFY2(check(transform(rgb, calGray, { 0, 1, 0 }), { green, green, green }), Helper::toText(transform(rgb, calGray, { 0, 1, 0 })).constData());
    QVERIFY(check(transform(rgb, calGray, { 0.5, 0.5, 0.5 }), { half, half, half }));
    QVERIFY2(check(transform(rgb, calRGB, { 0.5, 0.5, 0.5 }), { half, half, half }), Helper::toText(transform(rgb, calRGB, { 0.5, 0.5, 0.5 })).constData());
}

void ColorsAndShadingsTest::colorSpaceTransformD50()
{
    // The white point of these spaces is D50, which is the one of the profile connection space, so nothing is adapted. The white and neutral
    // colors are the ones of the target (8.6.5.3), L* = 50 has Y = ((50 + 16) / 116)^3 (8.6.5.4).
    PDFCMSManager manager(nullptr);
    const PDFCMSPointer cms = Helper::createLittleCMS(&manager, PDFCMSSettings::ColorAdaptationXYZ::Bradford);
    PDFRenderErrorReporterDummy reporter;

    const PDFColorSpacePointer rgb = Helper::createColorSpace("/DeviceRGB");
    const PDFColorSpacePointer lab = Helper::createColorSpace("[/Lab << /WhitePoint [0.9642 1.0000 0.8249] >>]");
    const PDFColorSpacePointer calGray = Helper::createColorSpace("[/CalGray << /Gamma 2.2 /WhitePoint [0.9642 1.0000 0.8249] >>]");

    // The primaries of sRGB adapted from D65 to D50 by Bradford, the rows of the matrix are X, Y, Z of R, G, B, their sum is the white point
    const PDFColorSpacePointer calRGB = Helper::createColorSpace("[/CalRGB << /WhitePoint [0.9642 1.0000 0.8249] /Gamma [2.2 2.2 2.2] /Matrix [0.4360 0.2225 0.0139 0.3851 0.7169 0.0971 0.1431 0.0606 0.7139] >>]");

    auto check = [&](const PDFColorSpacePointer& source, const PDFColorSpacePointer& target, std::vector<float> input, std::vector<double> expected, double tolerance = 0.01)
    {
        std::vector<float> output(target->getColorComponentCount(), -1.0f);
        QVERIFY(PDFAbstractColorSpace::transform(source.data(), target.data(), cms.data(), RenderingIntent::RelativeColorimetric,
                                                 PDFColorBuffer(input.data(), input.size()), PDFColorBuffer(output.data(), output.size()), &reporter));
        QCOMPARE(output.size(), expected.size());
        for (size_t i = 0; i < output.size(); ++i)
        {
            QVERIFY2(std::abs(output[i] - expected[i]) < tolerance, qPrintable(QString("component %1: %2, expected %3").arg(i).arg(output[i]).arg(expected[i])));
        }
    };

    const double Y = std::pow(66.0 / 116.0, 3.0);
    const double gray = Helper::toSRGB(Y);
    const double calibrated = std::pow(Y, 1.0 / 2.2);
    check(lab, rgb, { 100, 0, 0 }, { 1, 1, 1 });
    check(lab, rgb, { 50, 0, 0 }, { gray, gray, gray });
    check(calGray, rgb, { 1 }, { 1, 1, 1 });
    check(calGray, rgb, { float(calibrated) }, { gray, gray, gray });
    check(calRGB, rgb, { 1, 0, 0 }, { 1, 0, 0 });
    check(calRGB, rgb, { 0, 0, 1 }, { 0, 0, 1 });
    check(rgb, calGray, { 1, 1, 1 }, { 1 });
    check(rgb, calGray, { float(gray), float(gray), float(gray) }, { calibrated });
    check(rgb, calRGB, { 1, 1, 1 }, { 1, 1, 1 });

    // The numbers of the matrix are rounded to 0.00005, so the linear zero can be up to about 0.00015, which is 0.00015^(1 / 2.2) = 0.018
    check(rgb, calRGB, { 0, 1, 0 }, { 0, 1, 0 }, 0.02);
}

void ColorsAndShadingsTest::genericTransferFunction()
{
    // The generic color management shows device colors as they are (sRGB), so colors by CIE need its transfer function. CalGray
    // with gamma 1: the value is Y. CalRGB with the primaries of sRGB and gamma 1: values are linear sRGB.
    const PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    const PDFColorSpacePointer calGray = Helper::createColorSpace("[/CalGray << /WhitePoint [0.9505 1.0000 1.0890] >>]");
    const PDFColorSpacePointer calRGB = Helper::createColorSpace("[/CalRGB << /WhitePoint [0.9505 1.0000 1.0890] /Matrix [0.4124 0.2126 0.0193 0.3576 0.7152 0.1192 0.1805 0.0722 0.9505] >>]");

    for (double value : { 0.0, 0.002, 0.2, 0.5, 1.0 })
    {
        const double expected = Helper::toSRGB(value);
        const QColor gray = calGray->getColor(PDFColor(float(value)), &cms, RenderingIntent::Perceptual, &reporter);
        QVERIFY(Helper::isEqual({ gray.redF(), gray.greenF(), gray.blueF() }, { expected, expected, expected }, 0.002));

        const QColor rgb = calRGB->getColor(PDFColor(float(value), 0.3f, 1.0f), &cms, RenderingIntent::Perceptual, &reporter);
        QVERIFY(Helper::isEqual({ rgb.redF(), rgb.greenF(), rgb.blueF() }, { expected, Helper::toSRGB(0.3), 1.0 }, 0.003));
    }
}

void ColorsAndShadingsTest::bradfordAdaptation()
{
    // The method of Bradford: A = M^-1 * diag(M * target / M * source) * M with the matrix M of its cone responses. The product M * A must
    // be the scaled matrix M, so the inverse matrix isn't needed here.
    const std::array<std::array<double, 3>, 3> M = { { { 0.8951, 0.2664, -0.1614 }, { -0.7502, 1.7135, 0.0367 }, { 0.0389, -0.0685, 1.0296 } } };
    const std::array<double, 3> source = { 0.9505, 1.0000, 1.0890 };
    const std::array<double, 3> target = { 0.9642, 1.0000, 0.8249 };
    const PDFColorComponentMatrix_3x3 A = PDFChromaticAdaptationXYZ::createWhitepointChromaticAdaptation({ 0.9642f, 1.0f, 0.8249f }, { 0.9505f, 1.0f, 1.0890f }, PDFCMSSettings::ColorAdaptationXYZ::Bradford);

    for (size_t row = 0; row < 3; ++row)
    {
        double sourceResponse = 0.0;
        double targetResponse = 0.0;
        for (size_t i = 0; i < 3; ++i)
        {
            sourceResponse += M[row][i] * source[i];
            targetResponse += M[row][i] * target[i];
        }
        for (size_t column = 0; column < 3; ++column)
        {
            double product = 0.0;
            for (size_t i = 0; i < 3; ++i)
            {
                product += M[row][i] * A.getValue(i, column);
            }
            QVERIFY(std::abs(product - targetResponse / sourceResponse * M[row][column]) < 1e-5);
        }
    }
}

void ColorsAndShadingsTest::genericWhitePoint()
{
    // Without color profiles: the color is adapted from the white point of its color space to the white of sRGB by the method of Bradford, as
    // with them. M is the matrix of the cone responses, its inverse matrix is found by Cramer's rule.
    using Vector = std::array<double, 3>;
    using Matrix = std::array<Vector, 3>;
    const Matrix M = { { { 0.8951, 0.2664, -0.1614 }, { -0.7502, 1.7135, 0.0367 }, { 0.0389, -0.0685, 1.0296 } } };
    auto multiply = [](const Matrix& matrix, const Vector& vector)
    {
        Vector result = { };
        for (size_t i = 0; i < 9; ++i)
        {
            result[i / 3] += matrix[i / 3][i % 3] * vector[i % 3];
        }
        return result;
    };
    auto getDeterminant = [](const Matrix& m)
    {
        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    };
    auto solve = [&](const Matrix& matrix, const Vector& right)
    {
        Vector result = { };
        for (size_t i = 0; i < 3; ++i)
        {
            Matrix replaced = matrix;
            for (size_t row = 0; row < 3; ++row)
            {
                replaced[row][i] = right[row];
            }
            result[i] = getDeterminant(replaced) / getDeterminant(matrix);
        }
        return result;
    };

    const Vector whiteD65 = { 0.9505, 1.0, 1.0890 };
    auto toRGB = [&](const Vector& XYZ, const Vector& white)
    {
        const Vector sourceResponse = multiply(M, white);
        const Vector targetResponse = multiply(M, whiteD65);
        Vector response = multiply(M, XYZ);
        for (size_t i = 0; i < 3; ++i)
        {
            response[i] *= targetResponse[i] / sourceResponse[i];
        }
        const Vector linear = multiply({ { { 3.2406, -1.5372, -0.4986 }, { -0.9689, 1.8758, 0.0415 }, { 0.0557, -0.2040, 1.0570 } } }, solve(M, response));
        return Helper::Color{ Helper::toSRGB(linear[0]), Helper::toSRGB(linear[1]), Helper::toSRGB(linear[2]) };
    };

    const PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    for (const Vector& white : { whiteD65, Vector{ 0.9642, 1.0, 0.8249 }, Vector{ 1.0985, 1.0, 0.3558 } })   // D65, D50, A
    {
        const QByteArray whiteText = QByteArray::number(white[0]) + " " + QByteArray::number(white[1]) + " " + QByteArray::number(white[2]);
        const PDFColorSpacePointer lab = Helper::createColorSpace("[/Lab << /WhitePoint [" + whiteText + "] /Range [-128 127 -128 127] >>]");
        const PDFColorSpacePointer calRGB = Helper::createColorSpace("[/CalRGB << /WhitePoint [" + whiteText + "] /Matrix [0.5 0.3 0.1 0.3 0.6 0.1 0.1 0.1 0.5] >>]");
        const PDFColorSpacePointer calGray = Helper::createColorSpace("[/CalGray << /WhitePoint [" + whiteText + "] /Gamma 2 >>]");
        auto check = [&](const PDFColorSpacePointer& colorSpace, const PDFColor& color, const Helper::Color& expected)
        {
            const QColor value = colorSpace->getColor(color, &cms, RenderingIntent::RelativeColorimetric, &reporter);
            return Helper::isEqual({ value.redF(), value.greenF(), value.blueF() }, expected, 0.004);
        };

        for (const Vector& color : { Vector{ 60, 20, -30 }, Vector{ 100, 0, 0 }, Vector{ 40, -10, 25 } })
        {
            auto g = [](double x) { return x >= 6.0 / 29.0 ? x * x * x : 108.0 / 841.0 * (x - 4.0 / 29.0); };
            const double m = (color[0] + 16.0) / 116.0;
            const Vector XYZ = { white[0] * g(m + color[1] / 500.0), white[1] * g(m), white[2] * g(m - color[2] / 200.0) };
            QVERIFY(check(lab, PDFColor(float(color[0]), float(color[1]), float(color[2])), toRGB(XYZ, white)));
        }

        // X = 0.5 A + 0.3 B + 0.1 C, Y = 0.3 A + 0.6 B + 0.1 C, Z = 0.1 A + 0.1 B + 0.5 C
        QVERIFY(check(calRGB, PDFColor(0.5f, 0.6f, 0.4f), toRGB({ 0.47, 0.55, 0.31 }, white)));
        const double gray = Helper::toSRGB(0.49);
        QVERIFY(check(calGray, PDFColor(0.7f), { gray, gray, gray }));
        QVERIFY(check(calGray, PDFColor(1.0f), { 1, 1, 1 }));
    }
}

void ColorsAndShadingsTest::labDarkColors()
{
    // 8.6.5.4: the function g is linear for the values under 6 / 29, which is L* = 8. The colors with all combinations of
    // the linear and cubic part: neutral, (a* / 500 and -b* / 200 are added), with both management systems.
    PDFCMSManager manager(nullptr);
    const PDFCMSPointer littleCms = Helper::createLittleCMS(&manager, PDFCMSSettings::ColorAdaptationXYZ::Bradford);
    const PDFCMSGeneric genericCms;
    PDFRenderErrorReporterDummy reporter;
    const PDFColorSpacePointer lab = Helper::createColorSpace("[/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-128 127 -128 127] >>]");
    for (const PDFCMS* cms : std::initializer_list<const PDFCMS*>{ &genericCms, littleCms.data() })
    {
        for (const Helper::Color& color : { Helper::Color{ 2, 0, 0 }, Helper::Color{ 5, 0, 0 }, Helper::Color{ 7.9, 0, 0 }, Helper::Color{ 8.1, 0, 0 }, Helper::Color{ 7, 10, -10 }, Helper::Color{ 12, -2, 6 }, Helper::Color{ 0, 0, 0 } })
        {
            const QColor value = lab->getColor(PDFColor(float(color[0]), float(color[1]), float(color[2])), cms, RenderingIntent::RelativeColorimetric, &reporter);
            const Helper::Color expected = Helper::labToRGB(color[0], color[1], color[2]);
            QVERIFY2(Helper::isEqual({ value.redF(), value.greenF(), value.blueF() }, expected, 0.006), (Helper::toText(color) + ": " + Helper::toText(expected)).constData());
        }
    }
}

void ColorsAndShadingsTest::deviceCMYKOutsideOfPage()
{
    // 10.4.2.5: r = 1 - min(1, c + k), ...; the colors drawn outside of the page content are the same as the ones of
    // the page. Qt converts by (1 - c)(1 - k): another color, when neither the ink nor the black is 0 or 1.
    using Conversion = PDFDeviceColorConversion;
    PDFCMSManager manager(nullptr);
    const PDFCMSPointer littleCms = Helper::createLittleCMS(&manager, PDFCMSSettings::ColorAdaptationXYZ::Bradford);
    const PDFCMSGeneric genericCms;
    const PDFColorSpacePointer page = Helper::createColorSpace("/DeviceCMYK");
    PDFRenderErrorReporterDummy reporter;
    bool isProfileUsed = false;
    for (const Conversion::CMYK& cmyk : { Conversion::CMYK{ 0.5f, 0.2f, 0.0f, 0.5f }, Conversion::CMYK{ 0.8f, 0.0f, 0.1f, 0.4f }, Conversion::CMYK{ 0.0f, 0.0f, 0.0f, 1.0f }, Conversion::CMYK{ 0.0f, 1.0f, 0.3f, 0.0f } })
    {
        const Helper::Color expected = Helper::cmykToRGB(cmyk[0], cmyk[1], cmyk[2], cmyk[3]);
        for (const PDFCMS* cms : std::initializer_list<const PDFCMS*>{ nullptr, &genericCms })
        {
            const QColor color = Conversion::getColorFromCMYK(cmyk, cms);
            QCOMPARE(color.spec(), QColor::Rgb);
            QVERIFY2(Helper::isEqual({ color.redF(), color.greenF(), color.blueF() }, expected, 1e-4), Helper::toText(expected).constData());
        }

        const QColor managed = Conversion::getColorFromCMYK(cmyk, littleCms.data(), RenderingIntent::RelativeColorimetric);
        QCOMPARE(managed, page->getColor(PDFColor(cmyk[0], cmyk[1], cmyk[2], cmyk[3]), littleCms.data(), RenderingIntent::RelativeColorimetric, &reporter));
        isProfileUsed = isProfileUsed || !Helper::isEqual({ managed.redF(), managed.greenF(), managed.blueF() }, expected, 0.05);
    }
    QVERIFY(isProfileUsed);

    // A color of the CMYK model of Qt: 1 - (0.5 + 0.5) = 0, 1 - (0.2 + 0.5) = 0.3, 1 - (0 + 0.5) = 0.5; the others stay
    const QColor converted = Conversion::getRGBColor(QColor::fromCmykF(0.5f, 0.2f, 0.0f, 0.5f, 0.25f));
    QCOMPARE(converted.spec(), QColor::Rgb);
    QVERIFY(Helper::isEqual({ converted.redF(), converted.greenF(), converted.blueF() }, { 0.0, 0.3, 0.5 }, 1e-4));
    QVERIFY(std::abs(converted.alphaF() - 0.25) < 1e-4);
    QCOMPARE(Conversion::getRGBColor(QColor(10, 20, 30, 40)), QColor(10, 20, 30, 40));
    QCOMPARE(Conversion::getRGBColor(QColor::fromHsv(0, 255, 255)), QColor(255, 0, 0));

    // An image, 255 is the full ink: 255 - min(255, 64 + 32) = 159, 255 - min(255, 128 + 32) = 95, 240 + 32 > 255 gives 0
    QImage image(3, 2, QImage::Format_CMYK8888);
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            uchar* pixel = image.scanLine(y) + 4 * x;
            const bool isWhite = x == 1 && y == 1;
            pixel[0] = isWhite ? 0 : 64;
            pixel[1] = isWhite ? 0 : 128;
            pixel[2] = isWhite ? 0 : 240;
            pixel[3] = isWhite ? 0 : 32;
        }
    }
    image.setDotsPerMeterX(5000);
    image.setDotsPerMeterY(6000);
    image.setDevicePixelRatio(2.0);
    const QImage rgbImage = Conversion::getRGBImage(image);
    QCOMPARE(rgbImage.format(), QImage::Format_RGB32);
    QCOMPARE(rgbImage.size(), image.size());
    QCOMPARE(rgbImage.dotsPerMeterX(), 5000);
    QCOMPARE(rgbImage.dotsPerMeterY(), 6000);
    QCOMPARE(rgbImage.devicePixelRatio(), 2.0);
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            QCOMPARE(rgbImage.pixel(x, y), x == 1 && y == 1 ? qRgb(255, 255, 255) : qRgb(159, 95, 0));
        }
    }
    QVERIFY(Conversion::getRGBImage(QImage()).isNull());
    const QImage otherImage(2, 2, QImage::Format_Grayscale8);
    QCOMPARE(Conversion::getRGBImage(otherImage).format(), QImage::Format_Grayscale8);
}

void ColorsAndShadingsTest::deviceColorConversion()
{
    // 10.4.2: the conversions between the device color spaces, here by the formulas for a grid of colors
    using Conversion = PDFDeviceColorConversion;
    auto isNear = [](double left, double right) { return std::abs(left - right) < 1e-6; };
    const std::array<float, 5> values = { 0.0f, 0.2f, 0.5f, 0.7f, 1.0f };
    for (const float r : values)
    {
        // 10.4.2.3: the gray is the complement of the black
        const Conversion::CMYK gray = Conversion::getCMYKFromGray(r);
        QVERIFY(isNear(gray[0], 0) && isNear(gray[1], 0) && isNear(gray[2], 0) && isNear(gray[3], 1.0 - r));
        QVERIFY(isNear(Conversion::getGrayFromCMYK(gray), r));

        for (const float g : values)
        {
            for (const float b : values)
            {
                QVERIFY(isNear(Conversion::getGrayFromRGB({ r, g, b }), 0.3 * r + 0.59 * g + 0.11 * b));

                // 10.4.2.4 with BG(k) = UCR(k) = k: the least of the complements is replaced by the black, and 10.4.2.5 gives the same color back
                const Conversion::CMYK cmyk = Conversion::getCMYKFromRGB({ r, g, b });
                const double k = 1.0 - std::max({ r, g, b });
                QVERIFY(isNear(cmyk[0], 1.0 - r - k) && isNear(cmyk[1], 1.0 - g - k) && isNear(cmyk[2], 1.0 - b - k) && isNear(cmyk[3], k));
                const PDFColor3 rgb = Conversion::getRGBFromCMYK(cmyk);
                QVERIFY(isNear(rgb[0], r) && isNear(rgb[1], g) && isNear(rgb[2], b));

                // The same numbers as cyan, magenta and yellow, also with a sum over 1
                for (const float black : values)
                {
                    const Helper::Color expected = Helper::cmykToRGB(r, g, b, black);
                    const PDFColor3 color = Conversion::getRGBFromCMYK({ r, g, b, black });
                    QVERIFY(isNear(color[0], expected[0]) && isNear(color[1], expected[1]) && isNear(color[2], expected[2]));
                    QVERIFY(isNear(Conversion::getGrayFromCMYK({ r, g, b, black }), 1.0 - std::min(1.0, 0.3 * r + 0.59 * g + 0.11 * b + black)));
                }
            }
        }
    }

    // Values out of the range are clipped
    QVERIFY(isNear(Conversion::getRGBFromCMYK({ -1.0f, 0.5f, 2.0f, 0.0f })[0], 1.0));
    QVERIFY(isNear(Conversion::getRGBFromCMYK({ -1.0f, 0.5f, 2.0f, -0.5f })[1], 0.5));
    QVERIFY(isNear(Conversion::getCMYKFromRGB({ 2.0f, 0.5f, -1.0f })[2], 1.0));
    QVERIFY(isNear(Conversion::getGrayFromCMYK({ 2.0f, 0.0f, 0.0f, -1.0f }), 0.7));

    // The transformation between the color spaces, when the color management system doesn't do it
    const PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    const PDFColorSpacePointer gray = Helper::createColorSpace("/DeviceGray");
    const PDFColorSpacePointer rgb = Helper::createColorSpace("/DeviceRGB");
    const PDFColorSpacePointer cmyk = Helper::createColorSpace("/DeviceCMYK");
    auto transform = [&](const PDFColorSpacePointer& source, const PDFColorSpacePointer& target, std::vector<float> input)
    {
        // Two colors at once, the second one is the same
        const size_t inputCount = input.size();
        const size_t outputCount = target->getColorComponentCount();
        for (size_t i = 0; i < inputCount; ++i)
        {
            input.push_back(input[i]);
        }
        std::vector<float> output(2 * outputCount, -1.0f);
        const bool isOk = PDFAbstractColorSpace::transform(source.data(), target.data(), &cms, RenderingIntent::Perceptual, PDFColorBuffer(input.data(), input.size()), PDFColorBuffer(output.data(), output.size()), &reporter);
        QByteArray text = isOk && std::equal(output.cbegin(), output.cbegin() + outputCount, output.cbegin() + outputCount) ? "" : "wrong ";
        for (size_t i = 0; i < outputCount; ++i)
        {
            text += QByteArray::number(std::abs(output[i]), 'f', 3) + " ";
        }
        return text.trimmed();
    };
    QCOMPARE(transform(gray, rgb, { 0.3f }), QByteArray("0.300 0.300 0.300"));
    QCOMPARE(transform(gray, cmyk, { 0.3f }), QByteArray("0.000 0.000 0.000 0.700"));
    QCOMPARE(transform(rgb, gray, { 0.2f, 0.5f, 1.0f }), QByteArray("0.465"));              // 0.06 + 0.295 + 0.11
    QCOMPARE(transform(rgb, cmyk, { 0.2f, 0.5f, 0.6f }), QByteArray("0.400 0.100 0.000 0.400"));
    QCOMPARE(transform(cmyk, gray, { 0.2f, 0.5f, 0.6f, 0.1f }), QByteArray("0.479"));       // 1 - (0.06 + 0.295 + 0.066 + 0.1)
    QCOMPARE(transform(cmyk, rgb, { 0.2f, 0.5f, 0.6f, 0.45f }), QByteArray("0.350 0.050 0.000"));

    // A spot color goes through its alternate color space: the tint 0.5 is the magenta 0.5
    const PDFColorSpacePointer spot = Helper::createColorSpace("[/Separation /Spot /DeviceCMYK << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0 0 0 0] /C1 [0 1 0 0.2] >>]");
    QCOMPARE(transform(spot, rgb, { 0.5f }), QByteArray("0.900 0.400 0.900"));

    // Colors by CIE can't be converted without color profiles here, and it is reported
    QVERIFY(transform(Helper::createColorSpace("[/Lab << /WhitePoint [0.9505 1 1.089] >>]"), rgb, { 50, 0, 0 }).startsWith("wrong"));
}

void ColorsAndShadingsTest::deviceCMYKColors()
{
    // 10.4.2.5: a plain color, an image and a shading have the same color without color profiles, also when the sum of an ink and of the black is over 1
    for (const std::array<int, 4>& bytes : { std::array<int, 4>{ 51, 102, 0, 0 }, std::array<int, 4>{ 51, 102, 0, 102 }, std::array<int, 4>{ 204, 102, 0, 153 }, std::array<int, 4>{ 0, 0, 0, 255 }, std::array<int, 4>{ 255, 255, 255, 255 } })
    {
        QByteArray components;
        for (const int value : bytes)
        {
            components += QByteArray::number(value / 255.0) + " ";
        }
        const Helper::Color color = Helper::cmykToRGB(bytes[0] / 255.0, bytes[1] / 255.0, bytes[2] / 255.0, bytes[3] / 255.0);

        const QByteArray resources = "/XObject << /I 5 0 R >> /Shading << /A << /ShadingType 2 /ColorSpace /DeviceCMYK /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [" + components + "] /C1 [" + components + "] >> >> /T 6 0 R >>";
        const QByteArray content = components + "k 0 0 50 200 re f q 50 0 0 200 50 0 cm /I Do Q q 100 0 50 200 re W n /A sh Q /T sh";
        const QByteArray image = Helper::createImage(1, 1, "/ColorSpace /DeviceCMYK /BitsPerComponent 8", Helper::toBytes({ bytes[0], bytes[1], bytes[2], bytes[3] }));
        QByteArray vertices;
        for (const std::array<int, 2>& point : { std::array<int, 2>{ 150, 0 }, std::array<int, 2>{ 250, 0 }, std::array<int, 2>{ 150, 250 } })
        {
            vertices += Helper::toBytes({ 0, point[0], point[1], bytes[0], bytes[1], bytes[2], bytes[3] });
        }
        const QByteArray triangle = Helper::createStream("/ShadingType 4 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceCMYK /Decode [0 255 0 255 0 1 0 1 0 1 0 1]", vertices);
        const QByteArray difference = Helper::compare(Helper::createDocument(resources, content, { image, triangle }),
                                                      { { 25.5, 50.5, color }, { 75.5, 50.5, color }, { 125.5, 50.5, color }, { 160.5, 50.5, color } }, 0.004);
        QVERIFY2(difference.isEmpty(), (components + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::separationAll()
{
    // 8.6.6.4: the colorant All applies the tint to all colorants. The tint 1 is black in each color space: CMYK (1, 1, 1, 1),
    // RGB (0, 0, 0), Lab (0, 0, 0). The alternate color space and the tint transform (it gives white here) are ignored.
    const PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    const QByteArray function = "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [";
    const PDFColorSpacePointer withCMYK = Helper::createColorSpace("[/Separation /All /DeviceCMYK " + function + "0 0 0 0] /C1 [0 0 0 0] >>]");
    const PDFColorSpacePointer withRGB = Helper::createColorSpace("[/Separation /All /DeviceRGB " + function + "1 1 1] /C1 [1 1 1] >>]");
    const PDFColorSpacePointer withLab = Helper::createColorSpace("[/Separation /All [/Lab << /WhitePoint [0.9505 1 1.089] >>] " + function + "100 0 0] /C1 [100 0 0] >>]");
    const PDFColorSpacePointer other = Helper::createColorSpace("[/Separation /Spot /DeviceCMYK " + function + "0 0 0 0] /C1 [0 1 0 0] >>]");

    auto toBase = [](const PDFColorSpacePointer& colorSpace, std::vector<float> tints)
    {
        return static_cast<const PDFSeparationColorSpace*>(colorSpace.data())->transformColorsToBaseColorSpace(PDFColorBuffer(tints.data(), tints.size()));
    };
    QCOMPARE(toBase(withCMYK, { 1.0f, 0.25f }), (std::vector<float>{ 1.0f, 1.0f, 1.0f, 1.0f, 0.25f, 0.25f, 0.25f, 0.25f }));
    QCOMPARE(toBase(withRGB, { 0.0f, 0.25f }), (std::vector<float>{ 1.0f, 1.0f, 1.0f, 0.75f, 0.75f, 0.75f }));
    QCOMPARE(toBase(withLab, { 0.25f, 3.0f }), (std::vector<float>{ 75.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f }));
    QCOMPARE(toBase(other, { 0.5f }), (std::vector<float>{ 0.0f, 0.5f, 0.0f, 0.0f }));

    // The target color space decides, whatever the alternate one is
    for (const PDFColorSpacePointer& colorSpace : { withCMYK, withRGB, withLab })
    {
        for (const QByteArray& target : { QByteArray("/DeviceCMYK"), QByteArray("/DeviceRGB"), QByteArray("/DeviceGray") })
        {
            const PDFColorSpacePointer targetColorSpace = Helper::createColorSpace(target);
            const size_t componentCount = targetColorSpace->getColorComponentCount();
            std::vector<float> input = { 0.25f, 1.0f };
            std::vector<float> output(2 * componentCount, -1.0f);
            QVERIFY(PDFAbstractColorSpace::transform(colorSpace.data(), targetColorSpace.data(), &cms, RenderingIntent::Perceptual, PDFColorBuffer(input.data(), input.size()), PDFColorBuffer(output.data(), output.size()), &reporter));
            for (size_t i = 0; i < output.size(); ++i)
            {
                const float tint = i < componentCount ? 0.25f : 1.0f;
                QCOMPARE(output[i], componentCount == 4 ? tint : 1.0f - tint);
            }
        }
    }
}

void ColorsAndShadingsTest::indexedImages()
{
    // Images with an Indexed color space of 1, 2, 4, 8 and 16 bits: the sample is the index, or it is decoded (Table 87), rounded, and adjusted to
    // the nearest valid one (8.6.6.3). The table has 6 colors: the color i is (i / 5, 1 - i / 5, 0.2).
    QByteArray table;
    for (int i = 0; i < 6; ++i)
    {
        table += Helper::toBytes({ 51 * i, 255 - 51 * i, 51 });
    }
    for (const int bits : { 1, 2, 4, 8, 16 })
    {
        for (const bool isDecoded : { false, true })
        {
            const int maximum = (1 << bits) - 1;
            const std::vector<int> samples = { 0, std::min(1, maximum), std::min(2, maximum), std::min(3, maximum), std::min(5, maximum), std::min(9, maximum), maximum, 0 };
            QByteArray data(bits * int(samples.size()) / 8, 0);
            for (size_t i = 0; i < samples.size(); ++i)
            {
                for (int bit = 0; bit < bits; ++bit)
                {
                    if (samples[i] & (1 << (bits - 1 - bit)))
                    {
                        const int position = int(i) * bits + bit;
                        data[position / 8] = char(data[position / 8] | (0x80 >> (position % 8)));
                    }
                }
            }

            // The decoding [4 0] is from the index 4 to the index 0
            std::vector<Helper::Point> points;
            for (size_t i = 0; i < samples.size(); ++i)
            {
                const double value = isDecoded ? 4.0 - 4.0 * samples[i] / maximum : samples[i];
                const int index = std::clamp(int(std::floor(value + 0.5)), 0, 5);
                points.push_back({ 12.5 + 25.0 * double(i), 100.5, { index / 5.0, 1.0 - index / 5.0, 0.2 } });
            }

            const QByteArray image = Helper::createImage(int(samples.size()), 1, "/BitsPerComponent " + QByteArray::number(bits) + " /ColorSpace [/Indexed /DeviceRGB 5 <" + table.toHex() + ">]" + (isDecoded ? " /Decode [4 0]" : ""), data);
            const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image }), points, 0.005);
            QVERIFY2(difference.isEmpty(), (QByteArray::number(bits) + (isDecoded ? " bits, decoded: " : " bits: ") + difference).constData());
        }
    }
}

void ColorsAndShadingsTest::colorKeyMask()
{
    // 8.9.6.4: the pixel is masked, when all its samples (before the decoding) are in the closed ranges
    // The enlarged image can be interpolated, so the points are near the middles of the pixels.
    const Helper::Color white = { 1, 1, 1 };
    auto gray = [](int value) { return Helper::Color{ value / 255.0, value / 255.0, value / 255.0 }; };
    const QByteArray grayImage = Helper::createImage(5, 1, "/BitsPerComponent 8 /ColorSpace /DeviceGray /Mask [50 100]", Helper::toBytes({ 49, 50, 75, 100, 101 }));
    const QByteArray indexedImage = Helper::createImage(5, 1, "/BitsPerComponent 8 /ColorSpace [/Indexed /DeviceGray 4 <0A141E2832>] /Mask [1 3]", Helper::toBytes({ 0, 1, 2, 3, 4 }));
    const QByteArray indexedImage16 = Helper::createImage(5, 1, "/BitsPerComponent 16 /ColorSpace [/Indexed /DeviceGray 4 <0A141E2832>] /Mask [1 3]", Helper::toBytes({ 0, 0, 0, 1, 0, 2, 0, 3, 0, 4 }));
    const QByteArray rgbImage = Helper::createImage(5, 1, "/BitsPerComponent 8 /ColorSpace /DeviceRGB /Mask [10 20 0 255 30 30]", Helper::toBytes({ 9, 9, 30, 10, 0, 30, 20, 255, 30, 15, 7, 30, 15, 15, 31 }));

    struct TestCase
    {
        QByteArray image;
        Helper::Color first;
        Helper::Color last;
    };
    for (const TestCase& testCase : { TestCase{ grayImage, gray(49), gray(101) }, TestCase{ indexedImage, gray(10), gray(50) }, TestCase{ indexedImage16, gray(10), gray(50) },
                                      TestCase{ rgbImage, { 9 / 255.0, 9 / 255.0, 30 / 255.0 }, { 15 / 255.0, 15 / 255.0, 31 / 255.0 } } })
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { testCase.image }),
                                                      { { 20.5, 100, testCase.first }, { 60.5, 100, white }, { 100.5, 100, white }, { 140.5, 100, white }, { 180.5, 100, testCase.last } }, 0.012);
        QVERIFY2(difference.isEmpty(), (testCase.image.left(140).simplified() + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::imageOfManyBits()
{
    // 8.9.5.2: a sample of n bits is mapped linearly from 0 - (2^n - 1) to /Decode. More than 16 bits aren't allowed by Table 87, but such
    // images are read by the same formula. The samples are 0.25 and 0.8 of the range.
    for (const auto& [bits, decode, isInverted] : { std::tuple(24, QByteArray(), false), std::tuple(24, QByteArray(" /Decode [1 0]"), true), std::tuple(32, QByteArray(" /Decode [1 0]"), true), std::tuple(32, QByteArray(" /Decode [0 1]"), false) })
    {
        QByteArray samples;
        std::vector<Helper::Point> points;
        for (const double value : { 0.25, 0.8 })
        {
            const quint64 sample = quint64(std::llround(value * double((quint64(1) << bits) - 1)));
            for (int shift = bits - 8; shift >= 0; shift -= 8)
            {
                samples += char((sample >> shift) & 0xFF);
            }
            const double gray = isInverted ? 1.0 - value : value;
            points.push_back({ points.empty() ? 50.5 : 150.5, 100.5, { gray, gray, gray } });
        }
        const QByteArray image = Helper::createImage(2, 1, "/ColorSpace /DeviceGray /BitsPerComponent " + QByteArray::number(bits) + decode, samples);
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image }), points, 0.005);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(bits) + decode + ": " + difference).constData());
    }

    // Each row has its own samples, the first one is at the top
    for (const int bits : { 4, 16, 24 })
    {
        QByteArray samples;
        for (const int row : { 0, 1, 2, 3 })
        {
            samples += QByteArray(2 * bits / 8, char(0x11 * (2 + 4 * row)));
        }
        const QByteArray image = Helper::createImage(2, 4, "/ColorSpace /DeviceGray /BitsPerComponent " + QByteArray::number(bits), samples);
        std::vector<Helper::Point> points;
        for (const int row : { 0, 1, 2, 3 })
        {
            const double gray = (2 + 4 * row) / 15.0;
            points.push_back({ 50.5, 175.5 - 50.0 * row, { gray, gray, gray } });
        }
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image }), points, 0.005);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(bits) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::imageRefused()
{
    // An image, which can't be read, isn't painted, and the rest of the page is: /SMask has to be a stream (Table 87), and an image mask has one bit per
    // component (Table 87), but these JPEG 2000 data have colors with 8 bits.
    QImage picture(64, 64, QImage::Format_RGB888);
    picture.fill(QColor(204, 102, 51));
    PDFImage::ImageEncodeOptions options;
    options.compression = PDFImage::ImageCompression::JPEG2000;
    const PDFStream stream = PDFImage::createStreamFromImage(picture, options);

    const std::vector<QByteArray> images =
    {
        Helper::createImage(1, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8 /SMask /None", Helper::toBytes({ 0 })),
        Helper::createImage(1, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8 /SMask << /Width 1 /Height 1 >>", Helper::toBytes({ 0 })),
        Helper::createImage(64, 64, "/ImageMask true /Filter /JPXDecode", *stream.getContent()),
        Helper::createImage(64, 64, "/ImageMask true /Filter /JPXDecode /Decode [1 0]", *stream.getContent())
    };
    for (const QByteArray& image : images)
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "q 100 0 0 200 0 0 cm /I Do Q 0 0 1 rg 100 0 100 200 re f", { image }),
                                                      { { 50.5, 100.5, { 1, 1, 1 } }, { 150.5, 100.5, { 0, 0, 1 } } }, 0.0);
        QVERIFY2(difference.isEmpty(), (image.left(140).simplified() + ": " + difference).constData());
    }

    // The invalid soft mask is an error of the rendering
    const PDFDocument document = Helper::createDocument(QByteArray(), QByteArray(), { images.front() });
    const PDFObject& object = document.getObjectByReference(PDFObjectReference(5, 0));
    QVERIFY(object.isStream());
    PDFRenderErrorReporterDummy reporter;
    QVERIFY_THROWS_EXCEPTION(PDFRendererException, PDFImage::createImage(&document, object.getStream(), Helper::createColorSpace("/DeviceGray"), false, RenderingIntent::Perceptual, &reporter));
}

void ColorsAndShadingsTest::imageErrors()
{
    // Images, whose data don't agree with their description, are refused by an exception, and they are never read out of their data
    class CanceledControl : public PDFOperationControl
    {
    public:
        virtual bool isOperationCanceled() const override { return true; }
    };

    const PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    using MaskingType = PDFImageData::MaskingType;
    const PDFColorSpacePointer rgb = Helper::createColorSpace("/DeviceRGB");
    const PDFColorSpacePointer indexed = Helper::createColorSpace("[/Indexed /DeviceRGB 1 <FF000000FF00>]");
    auto getImage = [&](const PDFColorSpacePointer& colorSpace, const PDFImageData& data, const PDFImageData& mask = PDFImageData(), const PDFOperationControl* control = nullptr)
    {
        return colorSpace->getImage(data, mask, &cms, RenderingIntent::Perceptual, &reporter, control);
    };
    const QByteArray pixels = Helper::toBytes({ 255, 0, 0, 0, 255, 0 });

    // Correct ones: a red and a green pixel
    QCOMPARE(getImage(rgb, PDFImageData(3, 8, 2, 1, 6, MaskingType::None, pixels, { }, { }, { })).pixel(1, 0), qRgb(0, 255, 0));
    QCOMPARE(getImage(indexed, PDFImageData(1, 8, 2, 1, 2, MaskingType::None, Helper::toBytes({ 0, 1 }), { }, { }, { })).pixel(1, 0), qRgb(0, 255, 0));

    // Without a size
    QVERIFY(getImage(rgb, PDFImageData()).isNull());
    QVERIFY(getImage(indexed, PDFImageData()).isNull());

    // Another number of components, a wrong size of /Decode and of the color key mask, a stencil mask, too few data
    QVERIFY_THROWS_EXCEPTION(PDFException, getImage(rgb, PDFImageData(1, 8, 2, 1, 2, MaskingType::None, pixels, { }, { }, { })));
    QVERIFY_THROWS_EXCEPTION(PDFException, getImage(rgb, PDFImageData(3, 8, 2, 1, 6, MaskingType::None, pixels, { }, { 0.0, 1.0 }, { })));
    QVERIFY_THROWS_EXCEPTION(PDFException, getImage(rgb, PDFImageData(3, 8, 2, 1, 6, MaskingType::ColorKeyMasking, pixels, { 0, 1 }, { }, { })));
    QVERIFY_THROWS_EXCEPTION(PDFException, getImage(indexed, PDFImageData(1, 8, 2, 1, 2, MaskingType::ColorKeyMasking, pixels, { 0 }, { }, { })));
    QVERIFY_THROWS_EXCEPTION(PDFRendererException, getImage(rgb, PDFImageData(3, 8, 2, 1, 6, MaskingType::ImageMask, pixels, { }, { }, { })));
    QVERIFY_THROWS_EXCEPTION(PDFException, getImage(indexed, PDFImageData(1, 8, 2, 100, 2, MaskingType::None, pixels, { }, { }, { })));

    // A canceled operation gives an image of the right size, whose pixels are not converted
    const CanceledControl control;
    QCOMPARE(getImage(rgb, PDFImageData(3, 8, 2, 1, 6, MaskingType::None, pixels, { }, { }, { }), PDFImageData(), &control).pixel(1, 0), qRgb(255, 255, 255));

    // 11.6.5.2: under the alpha 0 the preblended color is the matte color, and nothing is divided by zero. The pixel is transparent. A
    // matte color of a mask without data is not used.
    const PDFImageData matteMask(1, 8, 2, 1, 2, MaskingType::None, Helper::toBytes({ 255, 0 }), { }, { }, { 0.0, 1.0, 0.0 });
    const QImage image = getImage(rgb, PDFImageData(3, 8, 2, 1, 6, MaskingType::SoftMask, pixels, { }, { }, { }), matteMask);
    QCOMPARE(image.pixel(0, 0), qRgb(255, 0, 0));
    QCOMPARE(qAlpha(image.pixel(1, 0)), 0);
    QVERIFY_THROWS_EXCEPTION(PDFException, getImage(rgb, PDFImageData(3, 8, 2, 1, 6, MaskingType::SoftMask, pixels, { }, { }, { }), PDFImageData(1, 8, 0, 0, 0, MaskingType::None, QByteArray(), { }, { }, { 0.0, 1.0, 0.0 })));
}

void ColorsAndShadingsTest::colorSpaceEquality()
{
    // Color spaces with the same parameters are equal, so a color isn't converted between them
    const std::vector<QByteArray> definitions =
    {
        "[/CalRGB << /WhitePoint [0.9505 1 1.089] >>]", "[/CalRGB << /WhitePoint [0.9642 1 0.8249] >>]", "[/CalGray << /WhitePoint [0.9505 1 1.089] >>]",
        "[/CalGray << /WhitePoint [0.9642 1 0.8249] >>]", "[/Lab << /WhitePoint [0.9505 1 1.089] >>]", "[/Lab << /WhitePoint [0.9642 1 0.8249] >>]", "/DeviceRGB"
    };
    for (size_t i = 0; i < definitions.size(); ++i)
    {
        for (size_t j = 0; j < definitions.size(); ++j)
        {
            QCOMPARE(Helper::createColorSpace(definitions[i])->equals(Helper::createColorSpace(definitions[j]).data()), i == j);
        }
    }

    // 8.6.5.2: the values of the white point must be positive, a wrong one is replaced by D65
    const PDFColorSpacePointer standard = Helper::createColorSpace("[/CalGray << /WhitePoint [0.9505 1 1.089] >>]");
    for (const QByteArray& whitePoint : { QByteArray("[0 1 1.089]"), QByteArray("[0.9 -1 1.089]"), "[0.9 1 1" + QByteArray(40, '0') + "]" })
    {
        QVERIFY(Helper::createColorSpace("[/CalGray << /WhitePoint " + whitePoint + " >>]")->equals(standard.data()));
    }

    // The range of the component of an Indexed color space is the range of the indices
    const std::pair<PDFColorComponent, PDFColorComponent> range = Helper::createColorSpace("[/Indexed /DeviceGray 5 <000102030405>]")->getColorComponentRange(0);
    QCOMPARE(range.first, 0.0f);
    QCOMPARE(range.second, 5.0f);
}

void ColorsAndShadingsTest::softMaskOverMask()
{
    // Table 87: /SMask overrides /Mask. The image is red, /SMask has the opacity 1 in the left half and 0.2 (51 / 255) in the right one. A stencil
    // /Mask masks out the left half (the sample 1), the color key mask masks out the whole image.
    const QByteArray softMask = Helper::createImage(2, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8", Helper::toBytes({ 255, 51 }));
    const QByteArray stencilMask = Helper::createImage(2, 1, "/ImageMask true /BitsPerComponent 1", Helper::toBytes({ 0x80 }));
    const std::vector<Helper::Point> points = { { 50.5, 100.5, { 1, 0, 0 } }, { 150.5, 100.5, Helper::overPaper({ 1, 0, 0 }, 0.2) } };

    for (const QByteArray& mask : { QByteArray("/Mask 7 0 R"), QByteArray("/Mask [255 255 0 0 0 0]") })
    {
        const QByteArray image = Helper::createImage(2, 1, "/ColorSpace /DeviceRGB /BitsPerComponent 8 /SMask 6 0 R " + mask, Helper::toBytes({ 255, 0, 0, 255, 0, 0 }));
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image, softMask, stencilMask }), points, 0.006);
        QVERIFY2(difference.isEmpty(), (mask + ": " + difference).constData());
    }

    // Without /SMask the masks work
    const QByteArray image = Helper::createImage(2, 1, "/ColorSpace /DeviceRGB /BitsPerComponent 8 /Mask 7 0 R", Helper::toBytes({ 255, 0, 0, 255, 0, 0 }));
    const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image, softMask, stencilMask }),
                                                  { { 50.5, 100.5, { 1, 1, 1 } }, { 150.5, 100.5, { 1, 0, 0 } } }, 0.006);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::softMaskValues()
{
    // The opacity of a sample v of n bits is v / (2^n - 1), or its /Decode, rounded to 8 bits: with [1 0] and 8 bits it
    // is exactly 255 - v, with 4 bits it is 255 - 17 v
    QByteArray samples8(256, 0);
    QByteArray samples4(8, 0);
    for (int i = 0; i < 256; ++i)
    {
        samples8[i] = char(i);
    }
    for (int i = 0; i < 8; ++i)
    {
        samples4[i] = char((2 * i) * 16 + 2 * i + 1);
    }

    const QImage mask8 = PDFAbstractColorSpace::createAlphaMask(PDFImageData(1, 8, 256, 1, 256, PDFImageData::MaskingType::None, samples8, { }, { 1.0, 0.0 }, { }));
    for (int i = 0; i < 256; ++i)
    {
        QCOMPARE(int(mask8.constScanLine(0)[i]), 255 - i);
    }
    const QImage mask4 = PDFAbstractColorSpace::createAlphaMask(PDFImageData(1, 4, 16, 1, 8, PDFImageData::MaskingType::None, samples4, { }, { 1.0, 0.0 }, { }));
    for (int i = 0; i < 16; ++i)
    {
        QCOMPARE(int(mask4.constScanLine(0)[i]), 255 - 17 * i);
    }
}

void ColorsAndShadingsTest::softMaskBits()
{
    // A black image, whose soft mask has 1, 2, 4, 8 and 16 bits, on the page: the opacity is the sample divided by its maximum
    const QByteArray image = Helper::createImage(1, 1, "/BitsPerComponent 8 /ColorSpace /DeviceGray /SMask 6 0 R", Helper::toBytes({ 0 }));
    for (const int bits : { 1, 2, 4, 8, 16 })
    {
        const int maximum = (1 << bits) - 1;
        const int sample = bits == 1 ? 1 : maximum / 3;
        const QByteArray data = bits == 16 ? Helper::toBytes({ sample >> 8, sample & 0xFF }) : Helper::toBytes({ sample << (8 - bits) });
        const QByteArray mask = Helper::createImage(1, 1, "/ColorSpace /DeviceGray /BitsPerComponent " + QByteArray::number(bits), data);
        const double value = 1.0 - double(sample) / maximum;
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image, mask }), { { 100.5, 100.5, { value, value, value } } }, 0.005);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(bits) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::matte_data()
{
    QTest::addColumn<QByteArray>("colorSpace");
    QTest::addColumn<QList<double>>("color");       // Color of the image before the preblending
    QTest::addColumn<QList<double>>("matteColor");
    QTest::addColumn<QList<double>>("decode");      // Empty = none
    QTest::addColumn<bool>("isIndexed");

    QTest::newRow("RGB, black matte") << QByteArray("/DeviceRGB") << QList<double>{ 0.8, 0.4, 0.2 } << QList<double>{ 0, 0, 0 } << QList<double>() << false;
    QTest::newRow("RGB, color matte") << QByteArray("/DeviceRGB") << QList<double>{ 0.8, 0.4, 0.2 } << QList<double>{ 0.2, 1, 0.6 } << QList<double>() << false;
    QTest::newRow("RGB, decode") << QByteArray("/DeviceRGB") << QList<double>{ 0.8, 0.4, 0.2 } << QList<double>{ 0.2, 1, 0.6 } << QList<double>{ 1, 0, 1, 0, 1, 0 } << false;
    QTest::newRow("gray") << QByteArray("/DeviceGray") << QList<double>{ 0.4 } << QList<double>{ 1 } << QList<double>() << false;
    QTest::newRow("CMYK") << QByteArray("/DeviceCMYK") << QList<double>{ 0.8, 0.4, 0.2, 0.2 } << QList<double>{ 0, 0, 0, 0 } << QList<double>() << false;
    QTest::newRow("Lab") << QByteArray("[/Lab << /WhitePoint [0.9505 1.0000 1.0890] /Range [-128 127 -128 127] >>]") << QList<double>{ 60, 20, -30 } << QList<double>{ 100, 0, 0 } << QList<double>() << false;
    QTest::newRow("Indexed RGB") << QByteArray("/DeviceRGB") << QList<double>{ 0.8, 0.4, 0.2 } << QList<double>{ 0.2, 1, 0.6 } << QList<double>() << true;
}

void ColorsAndShadingsTest::matte()
{
    QFETCH(QByteArray, colorSpace);
    QFETCH(QList<double>, color);
    QFETCH(QList<double>, matteColor);
    QFETCH(QList<double>, decode);
    QFETCH(bool, isIndexed);

    // 11.6.5.2: the samples are c' = m + alpha * (c - m), computed with the decoded values in the color space of the image (the colors of
    // the table for an Indexed one). The picture is the same as of the image with the colors c. Alphas are 1, 0.6, 0.4 and 0.2.
    const std::vector<int> alphas = { 255, 153, 102, 51 };
    const bool isLab = colorSpace.contains("Lab");
    const QList<double> defaultRange = isLab ? QList<double>{ 0, 100, -128, 127, -128, 127 } : QList<double>{ 0, 1, 0, 1, 0, 1, 0, 1 };

    QByteArray samples;
    QByteArray matteText;
    QByteArray decodeText;
    for (const int alpha : alphas)
    {
        for (int i = 0; i < color.size(); ++i)
        {
            const QList<double>& range = decode.isEmpty() ? defaultRange : decode;
            const double value = matteColor[i] + alpha / 255.0 * (color[i] - matteColor[i]);
            samples.append(char(qRound((value - range[2 * i]) / (range[2 * i + 1] - range[2 * i]) * 255.0)));
        }
    }
    for (const double value : matteColor)
    {
        matteText += QByteArray::number(value) + " ";
    }
    if (!decode.isEmpty())
    {
        decodeText = "/Decode [";
        for (const double value : decode)
        {
            decodeText += QByteArray::number(value) + " ";
        }
        decodeText += "] ";
    }

    Helper::Color rgb = { };
    switch (color.size())
    {
        case 1:
            rgb = { color[0], color[0], color[0] };
            break;
        case 4:
            rgb = Helper::cmykToRGB(color[0], color[1], color[2], color[3]);
            break;
        default:
            rgb = isLab ? Helper::labToRGB(color[0], color[1], color[2]) : Helper::Color{ color[0], color[1], color[2] };
            break;
    }

    std::vector<Helper::Point> points;
    for (size_t i = 0; i < alphas.size(); ++i)
    {
        points.push_back({ 25.5 + 50.0 * double(i), 100.5, Helper::overPaper(rgb, alphas[i] / 255.0) });
    }

    QByteArray image;
    if (isIndexed)
    {
        image = Helper::createImage(4, 1, "/BitsPerComponent 8 /SMask 6 0 R /ColorSpace [/Indexed " + colorSpace + " 3 <" + samples.toHex() + ">]", Helper::toBytes({ 0, 1, 2, 3 }));
    }
    else
    {
        image = Helper::createImage(4, 1, "/BitsPerComponent 8 /SMask 6 0 R /ColorSpace " + colorSpace + decodeText, samples);
    }

    QByteArray maskSamples;
    for (const int alpha : alphas)
    {
        maskSamples.append(char(alpha));
    }
    const QByteArray mask = Helper::createImage(4, 1, "/BitsPerComponent 8 /ColorSpace /DeviceGray /Matte [" + matteText + "]", maskSamples);

    // An error of the rounding of a sample (0.5 / 255) is divided by alpha, and then multiplied by it
    const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image, mask }), points, 0.014);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::matteWithAnotherSize()
{
    // Table 143: a mask with /Matte must have the size of the image. When it hasn't, then nothing is read out of the mask, and each pixel is
    // un-premultiplied by the mask in its place. Mask of 2 x 2 pixels has the alpha 0.4 on the left and 1 on the right, the image has 4 x 1 pixels
    // with the color (0.8, 0.4, 0.2) preblended with black by these alphas. The same with a mask of 8 x 1 pixels.
    const std::vector<int> left = { qRound(0.8 * 102), qRound(0.4 * 102), qRound(0.2 * 102) };
    const std::vector<int> right = { 204, 102, 51 };
    QByteArray samples;
    for (const std::vector<int>& pixel : { left, left, right, right })
    {
        for (int value : pixel)
        {
            samples.append(char(value));
        }
    }
    const QByteArray image = Helper::createImage(4, 1, "/BitsPerComponent 8 /SMask 6 0 R /ColorSpace /DeviceRGB", samples);
    const std::vector<QByteArray> masks =
    {
        Helper::createImage(2, 2, "/BitsPerComponent 8 /ColorSpace /DeviceGray /Matte [0 0 0]", Helper::toBytes({ 102, 255, 102, 255 })),
        Helper::createImage(8, 1, "/BitsPerComponent 8 /ColorSpace /DeviceGray /Matte [0 0 0]", Helper::toBytes({ 102, 102, 102, 102, 255, 255, 255, 255 }))
    };
    for (const QByteArray& mask : masks)
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image, mask }),
                                                      { { 25.5, 100.5, Helper::overPaper({ 0.8, 0.4, 0.2 }, 0.4) }, { 175.5, 100.5, { 0.8, 0.4, 0.2 } } }, 0.014);
        QVERIFY2(difference.isEmpty(), (mask.left(60).simplified() + ": " + difference).constData());
    }

    // The mask has 3 pixels with the alphas 0.2, 0.4 and 1, the image has 4 of them. The middle of the second pixel of the image is in 0.375 of
    // the width, so in the second pixel of the mask. The middles of the third one and of the last one are in 0.625 and 0.875.
    QByteArray oddSamples;
    for (const int alpha : { 51, 102, 102, 255 })
    {
        for (const double value : { 0.8, 0.4, 0.2 })
        {
            oddSamples.append(char(qRound(value * alpha)));
        }
    }
    const QByteArray oddImage = Helper::createImage(4, 1, "/BitsPerComponent 8 /SMask 6 0 R /ColorSpace /DeviceRGB", oddSamples);
    const QByteArray oddMask = Helper::createImage(3, 1, "/BitsPerComponent 8 /ColorSpace /DeviceGray /Matte [0 0 0]", Helper::toBytes({ 51, 102, 255 }));
    const QByteArray oddDifference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { oddImage, oddMask }),
                                                     { { 25.5, 100.5, Helper::overPaper({ 0.8, 0.4, 0.2 }, 0.2) }, { 75.5, 100.5, Helper::overPaper({ 0.8, 0.4, 0.2 }, 0.4) }, { 175.5, 100.5, { 0.8, 0.4, 0.2 } } }, 0.014);
    QVERIFY2(oddDifference.isEmpty(), oddDifference.constData());

    // A mask with a better resolution than the image without a matte color: the image is enlarged to the size of the mask
    const QByteArray plainImage = Helper::createImage(2, 1, "/BitsPerComponent 8 /SMask 6 0 R /ColorSpace /DeviceRGB", Helper::toBytes({ 204, 102, 51, 0, 51, 255 }));
    const QByteArray plainMask = Helper::createImage(4, 1, "/BitsPerComponent 8 /ColorSpace /DeviceGray", Helper::toBytes({ 255, 51, 102, 0 }));
    const QByteArray plainDifference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { plainImage, plainMask }),
                                                       { { 25.5, 100.5, { 0.8, 0.4, 0.2 } }, { 75.5, 100.5, Helper::overPaper({ 0.8, 0.4, 0.2 }, 0.2) }, { 125.5, 100.5, Helper::overPaper({ 0, 0.2, 1 }, 0.4) }, { 175.5, 100.5, { 1, 1, 1 } } }, 0.014);
    QVERIFY2(plainDifference.isEmpty(), plainDifference.constData());

    // A matte color with a wrong number of components is ignored
    const QByteArray wrongMask = Helper::createImage(4, 1, "/BitsPerComponent 8 /ColorSpace /DeviceGray /Matte [0]", Helper::toBytes({ 255, 255, 255, 255 }));
    const QByteArray difference = Helper::compare(Helper::createDocument("/XObject << /I 5 0 R >>", "200 0 0 200 0 0 cm /I Do", { image, wrongMask }), { { 175.5, 100.5, { 0.8, 0.4, 0.2 } } }, 0.005);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingColors_data()
{
    QTest::addColumn<QByteArray>("shading");
    QTest::addColumn<QByteArray>("matrix");
    QTest::addColumn<QList<QList<double>>>("points");   // x, y, parameter (negative = not painted)

    // The color is (1 - t, 0, t) with t = s. The points are in the page.
    using Points = QList<QList<double>>;
    const QByteArray identity = "[1 0 0 1 0 0]";

    // 50: a common center, s = (d - 20) / 60 for the distance d from the center
    QTest::newRow("common center") << QByteArray("/ShadingType 3 /Coords [100 100 20 100 100 80]") << identity
                                   << Points{ { 100.5, 100.5, -1 }, { 100.5, 150.5, 30.5 / 60 }, { 135.5, 100.5, 15.5 / 60 }, { 172.5, 100.5, 52.5 / 60 }, { 100.5, 185.5, -1 }, { 5.5, 5.5, -1 } };
    QTest::newRow("common center, extended") << QByteArray("/ShadingType 3 /Extend [true true] /Coords [100 100 20 100 100 80]") << identity
                                             << Points{ { 100.5, 100.5, 0 }, { 100.5, 150.5, 30.5 / 60 }, { 100.5, 185.5, 1 }, { 2.5, 2.5, 1 } };

    // 51: circles with the center (60 + 40 s) and with the radius 80 s. On the axis to the right of the point 60: x = 60 + 120 s, to the
    // left x = 60 - 40 s. Above the point (100, 100): 40^2 (1 - s)^2 + h^2 = 80^2 s^2, for h = 50.5 is s = 0.638817.
    const double s = (-3200 + std::sqrt(3200.0 * 3200.0 + 4 * 4800.0 * (1600 + 50.5 * 50.5))) / (2 * 4800.0);
    QTest::newRow("different radii") << QByteArray("/ShadingType 3 /Coords [60 100 0 100 100 80]") << identity
                                     << Points{ { 120.5, 100.1, 60.5 / 120 }, { 150.5, 100.1, 90.5 / 120 }, { 40.5, 100.1, 19.5 / 40 }, { 100, 150.5, s }, { 185.5, 100, -1 } };

    // 52: from the greater circle to the smaller one. Nothing is painted out of the start circle, inside of the end
    // circle the last color is by the extension. s = (80 - d) / 60 for the common center.
    QTest::newRow("smaller end") << QByteArray("/ShadingType 3 /Extend [false true] /Coords [100 100 80 100 100 20]") << identity
                                 << Points{ { 190.5, 100.5, -1 }, { 10.5, 10.5, -1 }, { 140.5, 100.5, 39.5 / 60 }, { 100.5, 100.5, 1 } };
    // Eccentric: center 80 + 40 s, radius 70 - 60 s, to the right x = 150 - 20 s, to the left x = 10 + 100 s
    QTest::newRow("smaller end, eccentric") << QByteArray("/ShadingType 3 /Extend [false true] /Coords [80 100 70 120 100 10]") << identity
                                            << Points{ { 60.5, 100.1, 50.5 / 100 }, { 140.5, 100.1, 9.5 / 20 }, { 160.5, 100.5, -1 }, { 3.5, 100.5, -1 }, { 120.5, 100.5, 1 } };

    // A cone: center 60 + 60 s, radius 10 + 20 s; on the axis the right point is x = 70 + 80 s, it is the greatest s... of the left point
    // x = 50 + 40 s, when the point lies on both: x = 80 gives s = 0.125 and s = 0.75.
    QTest::newRow("cone") << QByteArray("/ShadingType 3 /Coords [60 100 10 120 100 30]") << identity
                          << Points{ { 80.5, 100.1, 30.5 / 40 }, { 100.5, 100.1, 30.5 / 80 }, { 140.5, 100.1, 70.5 / 80 }, { 160.5, 100.5, -1 }, { 45.5, 100.5, -1 } };
    // The apex of the cone is at s = -0.5: the point 30
    QTest::newRow("cone, extended") << QByteArray("/ShadingType 3 /Extend [true true] /Coords [60 100 10 120 100 30]") << identity
                                    << Points{ { 80.5, 100.1, 30.5 / 40 }, { 100.5, 100.1, 1 }, { 190.5, 100.5, 1 }, { 190.5, 130.5, 1 }, { 40.5, 100.5, 0 }, { 25.5, 100.5, -1 }, { 60.5, 150.5, -1 } };

    // Equal radii: a strip with the height 60. The right point of the circle is x = 80 + 60 s, the left one x = 20 + 60 s
    QTest::newRow("equal radii") << QByteArray("/ShadingType 3 /Extend [false true] /Coords [50 100 30 110 100 30]") << identity
                                 << Points{ { 50.5, 100.1, 30.5 / 60 }, { 100.5, 100.1, 1 }, { 180.5, 100.5, 1 }, { 180.5, 135.5, -1 }, { 15.5, 100.5, -1 } };

    // 53: the matrix [2 0 0 1 0 0], so (x, y) of the page is (x / 2, y) of the pattern. Radial: ellipses.
    QTest::newRow("radial, scaled") << QByteArray("/ShadingType 3 /Coords [50 100 0 50 100 40]") << QByteArray("[2 0 0 1 0 0]")
                                    << Points{ { 140.5, 100.1, 20.25 / 40 }, { 100, 120.5, 20.5 / 40 }, { 170.5, 100.1, 35.25 / 40 }, { 100, 145.5, -1 }, { 185.5, 100.5, -1 } };

    // Matrix [1 0 1 1 0 0]: x of the page is x + y of the pattern, y is the same. Lines of the axis along x are slanted: s = (x - y) / 100.
    QTest::newRow("axial, skewed") << QByteArray("/ShadingType 2 /Coords [0 0 100 0]") << QByteArray("[1 0 1 1 0 0]")
                                   << Points{ { 50.5, 10.5, 0.4 }, { 110.5, 60.5, 0.5 }, { 150.5, 130.5, 0.2 }, { 50.5, 60.5, -1 }, { 160.5, 40.5, -1 } };
    // An axis, which is not parallel to the scaled axes: from (0, 0) to (50, 50) of the pattern, s = (x / 2 + y) / 100
    QTest::newRow("axial, scaled") << QByteArray("/ShadingType 2 /Extend [true false] /Coords [0 0 50 50]") << QByteArray("[2 0 0 1 0 0]")
                                   << Points{ { 60.5, 20.5, 0.5075 }, { 20.5, 60.5, 0.7075 }, { 100.5, 10.5, 0.6075 }, { 150.5, 60.5, -1 } };
    QTest::newRow("axial, extended") << QByteArray("/ShadingType 2 /Extend [true true] /Coords [50 0 150 0]") << identity
                                     << Points{ { 20.5, 50.5, 0 }, { 75.5, 50.5, 0.255 }, { 180.5, 150.5, 1 } };

    // 54, Table 79 and Table 80: nothing is painted
    QTest::newRow("axial, both points equal") << QByteArray("/ShadingType 2 /Extend [true true] /Coords [100 100 100 100]") << identity
                                              << Points{ { 50.5, 100.5, -1 }, { 100.5, 100.5, -1 }, { 150.5, 100.5, -1 } };
    QTest::newRow("radial, zero radii") << QByteArray("/ShadingType 3 /Extend [true true] /Coords [50 100 0 150 100 0]") << identity
                                        << Points{ { 50.5, 100.5, -1 }, { 100.5, 100.5, -1 }, { 190.5, 100.5, -1 } };
}

void ColorsAndShadingsTest::shadingColors()
{
    QFETCH(QByteArray, shading);
    QFETCH(QByteArray, matrix);
    QFETCH(QList<QList<double>>, points);

    const QByteArray function = " /ColorSpace /DeviceRGB /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] >> ";
    const QByteArray shadingDictionary = "<< " + shading + function;

    std::vector<Helper::Point> withoutBackground;
    std::vector<Helper::Point> withBackground;
    for (const QList<double>& point : points)
    {
        const bool isPainted = point[2] >= 0.0;
        const Helper::Color color = { 1.0 - point[2], 0.0, point[2] };
        withoutBackground.push_back({ point[0], point[1], isPainted ? color : Helper::Color{ 1, 1, 1 } });
        withBackground.push_back({ point[0], point[1], isPainted ? color : Helper::Color{ 0, 1, 0 } });
    }

    // The tolerance: a strip of one color has the difference of colors up to 1 % at its ends, so 0.5 % from its middle, a pixel has
    // the size of one point, and the colors are rounded. The transparency renderer computes the color in the
    // corner of a pixel, which is another half of a point.
    const double tolerance = 0.015;
    const std::vector<Helper::Engine> transparencyEngine = { Helper::Engine::Transparency };
    const QByteArray resources = "/Pattern << /P << /PatternType 2 /Matrix " + matrix + " /Shading " + shadingDictionary + ">> >> >>";
    const QByteArray content = "/Pattern cs /P scn 0 0 200 200 re f";
    QByteArray difference = Helper::compare(Helper::createDocument(resources, content, { }), withoutBackground, tolerance);
    QVERIFY2(difference.isEmpty(), difference.constData());
    difference = Helper::compare(Helper::createDocument(resources, content, { }), withoutBackground, tolerance, 3);
    QVERIFY2(difference.isEmpty(), ("scale 3, " + difference).constData());
    difference = Helper::compare(Helper::createDocument(resources, content, { }), withoutBackground, 0.03, 1, transparencyEngine);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // The background (Table 77) is everywhere, where the shading isn't
    const QByteArray backgroundResources = "/Pattern << /P << /PatternType 2 /Matrix " + matrix + " /Shading " + shadingDictionary + "/Background [0 1 0] >> >> >>";
    difference = Helper::compare(Helper::createDocument(backgroundResources, content, { }), withBackground, tolerance);
    QVERIFY2(difference.isEmpty(), ("background, " + difference).constData());
    difference = Helper::compare(Helper::createDocument(backgroundResources, content, { }), withBackground, 0.03, 1, transparencyEngine);
    QVERIFY2(difference.isEmpty(), ("background, " + difference).constData());

    // The operator sh uses the current user space, and it ignores the background
    const QByteArray shResources = "/Shading << /S " + shadingDictionary + "/Background [0 1 0] >> >>";
    difference = Helper::compare(Helper::createDocument(shResources, matrix.mid(1, matrix.size() - 2) + " cm /S sh", { }), withoutBackground, tolerance);
    QVERIFY2(difference.isEmpty(), ("sh, " + difference).constData());
}

void ColorsAndShadingsTest::shadingWithoutSeams_data()
{
    QTest::addColumn<QByteArray>("shading");
    QTest::addColumn<QByteArray>("data");

    // The red component changes, so the mesh has many triangles, the green one is 0 and the blue one is 1 everywhere. The shading
    // covers at least the square from 20 to 180.
    const QByteArray function = "/Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 1] /C1 [0 0 1] >>";
    const QByteArray space = " /ColorSpace /DeviceRGB ";
    const QByteArray decode = " /BitsPerComponent 8 /Decode [0 255 0 255 0 1 0 1 0 1]";
    QTest::newRow("function based") << QByteArray("<< /ShadingType 1 /Domain [0 200 0 200] /Function 5 0 R" + space + ">>") << QByteArray();
    QTest::newRow("axial") << QByteArray("<< /ShadingType 2 /Coords [3 10 190 60] /Extend [true true]" + function + space + ">>") << QByteArray();
    QTest::newRow("radial") << QByteArray("<< /ShadingType 3 /Coords [90 100 0 100 100 60] /Extend [true true]" + function + space + ">>") << QByteArray();
    QTest::newRow("free-form triangles") << QByteArray("/ShadingType 4 /BitsPerCoordinate 8 /BitsPerFlag 8" + space + decode)
                                         << Helper::toBytes({ 0, 10, 10, 255, 0, 255, 0, 190, 10, 0, 0, 255, 0, 190, 190, 255, 0, 255, 2, 10, 190, 0, 0, 255 });
    QTest::newRow("lattice") << QByteArray("/ShadingType 5 /VerticesPerRow 2 /BitsPerCoordinate 8" + space + decode)
                             << Helper::toBytes({ 10, 10, 255, 0, 255, 190, 10, 0, 0, 255, 10, 97, 100, 0, 255, 190, 111, 50, 0, 255, 10, 190, 255, 0, 255, 190, 190, 0, 0, 255 });
    // The edges of the patches are curved and the left patch has a much greater change of colors, so the triangles
    // of both patches have different sizes at their common edge
    QTest::newRow("Coons patches") << QByteArray("/ShadingType 6 /BitsPerCoordinate 8 /BitsPerFlag 8" + space + decode)
                                   << Helper::toBytes({ 0, 10, 10, 0, 70, 0, 130, 10, 190, 40, 200, 70, 200, 101, 190, 131, 130, 71, 70, 101, 10, 70, 0, 40, 0, 255, 0, 255, 0, 0, 255, 100, 0, 255, 100, 0, 255,
                                                        2, 130, 0, 160, 0, 190, 10, 200, 70, 200, 130, 190, 190, 160, 200, 130, 200, 100, 0, 255, 100, 0, 255 });
    QTest::newRow("tensor-product patch") << QByteArray("/ShadingType 7 /BitsPerCoordinate 8 /BitsPerFlag 8" + space + decode)
                                          << Helper::toBytes({ 0, 10, 10, 0, 70, 0, 130, 10, 190, 70, 200, 130, 200, 190, 190, 200, 130, 200, 70, 190, 10, 130, 0, 70, 0, 90, 50, 70, 130, 130, 150, 130, 70, 255, 0, 255, 0, 0, 255, 255, 0, 255, 0, 0, 255 });
}

void ColorsAndShadingsTest::shadingWithoutSeams()
{
    QFETCH(QByteArray, shading);
    QFETCH(QByteArray, data);

    // 36: with the opacity 0.5 over the white paper the green component is 0.5 and the blue one is 1 in each pixel. A seam between
    // the triangles is lighter, an overlap is darker. One step of rounding of the opacity and of the color is allowed.
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 200 0 200] /Range [0 1 0 1 0 1]", "{ pop 200 div 0 1 }");
    const QByteArray meshShading = Helper::createStream(shading, data);
    const QByteArray shadingObject = data.isEmpty() ? shading : meshShading;

    for (const QByteArray& alpha : { QByteArray("0.5"), QByteArray("1") })
    {
        PDFDocument document = Helper::createDocument("/ExtGState << /G << /ca " + alpha + " >> >> /Shading << /S 6 0 R >>", "/G gs /S sh", { calculator, shadingObject });
        const double green = 1.0 - alpha.toDouble();
        for (const int scale : { 1, 3 })
        {
            for (const Helper::Engine engine : Helper::getViewEngines())
            {
                const QImage image = Helper::draw(document, engine, scale);
                QCOMPARE(image.width(), 200 * scale);
                double minimumRed = 1.0;
                double maximumRed = 0.0;
                QByteArray difference;
                for (int y = 20 * scale; y < 180 * scale && difference.isEmpty(); ++y)
                {
                    for (int x = 20 * scale; x < 180 * scale; ++x)
                    {
                        const QRgb pixel = image.pixel(x, y);
                        if (std::abs(qGreen(pixel) / 255.0 - green) > 0.006 || qBlue(pixel) < 254)
                        {
                            difference = "pixel " + QByteArray::number(x) + " " + QByteArray::number(y) + " is " + QByteArray::number(pixel, 16);
                            break;
                        }
                        minimumRed = std::min(minimumRed, qRed(pixel) / 255.0);
                        maximumRed = std::max(maximumRed, qRed(pixel) / 255.0);
                    }
                }
                QVERIFY2(difference.isEmpty(), (QByteArray(Helper::getName(engine)) + ", scale " + QByteArray::number(scale) + ", alpha " + alpha + ": " + difference).constData());

                // The shading is really there, and it changes
                QVERIFY(maximumRed - minimumRed > 0.35 * alpha.toDouble());
            }
        }
    }
}

void ColorsAndShadingsTest::shadingEdge()
{
    // 37: the edge of a shading without /Extend is sharp in its place at each scale. Axial from 50 to 150, radial with
    // the radius 50 and the center (100, 100). In the scale 8 a pixel has 0.125 of a point.
    const QByteArray function = " /ColorSpace /DeviceRGB /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> >> >>";
    const std::vector<Helper::Point> points = { { 50.2, 100.1, { 1, 0, 0 } }, { 49.8, 100.1, { 1, 1, 1 } }, { 149.8, 100.1, { 1, 0, 0 } }, { 150.2, 100.1, { 1, 1, 1 } } };
    for (const QByteArray& shading : { QByteArray("/ShadingType 2 /Coords [50 0 150 0]"), QByteArray("/ShadingType 3 /Coords [100 100 0 100 100 50]") })
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S << " + shading + function, "/S sh", { }), points, 0.005, 8);
        QVERIFY2(difference.isEmpty(), (shading + ": " + difference).constData());
    }

    // The edge is smoothed by the covered part of the pixel: the shading from 50.25 covers 0.75 of the pixel 50. A picture
    // of 16 samples has the exact value here.
    const std::vector<Helper::Point> partial = { { 50.5, 100.5, Helper::overPaper({ 1, 0, 0 }, 0.75) }, { 49.5, 100.5, { 1, 1, 1 } }, { 51.5, 100.5, { 1, 0, 0 } } };
    const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S << /ShadingType 2 /Coords [50.25 0 150 0]" + function, "/S sh", { }), partial, 0.006);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingBackground()
{
    // Table 77: the background fills the area, which isn't painted by the shading, also if the shading paints nothing. With an opacity it is
    // not visible under the shading. The function based shading has the domain 50 - 150 in both directions, the triangle has the vertices (50, 50),
    // (150, 50) and (50, 150). They are red, the background is green, the path is the page without the lowest 10 points.
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 200 0 200] /Range [0 1 0 1 0 1]", "{ pop pop 1 0 0 }");
    const QByteArray triangle = "/ShadingType 4 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Background [0 1 0] /Decode [0 255 0 255 0 1 0 1 0 1]";
    const QByteArray triangleData = Helper::toBytes({ 0, 50, 50, 255, 0, 0, 0, 150, 50, 255, 0, 0, 0, 50, 150, 255, 0, 0 });
    const Helper::Color red = { 1, 0, 0 };
    const Helper::Color green = { 0, 1, 0 };
    const Helper::Color white = { 1, 1, 1 };

    struct TestCase
    {
        QByteArray shading;
        bool isPainted;
    };
    const std::vector<TestCase> testCases =
    {
        { "<< /ShadingType 1 /ColorSpace /DeviceRGB /Background [0 1 0] /Domain [50 150 50 150] /Function 5 0 R >>", true },
        { Helper::createStream(triangle, triangleData), true },
        { Helper::createStream(triangle, QByteArray()), false },    // No triangles
        { "<< /ShadingType 2 /ColorSpace /DeviceRGB /Background [0 1 0] /Coords [70 70 70 70] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> >>", false },
        { "<< /ShadingType 3 /ColorSpace /DeviceRGB /Background [0 1 0] /Coords [70 70 0 90 90 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> >>", false }
    };

    for (size_t i = 0; i < testCases.size(); ++i)
    {
        for (const double alpha : { 1.0, 0.5 })
        {
            const QByteArray resources = "/ExtGState << /G << /ca " + QByteArray::number(alpha) + " >> >> /Pattern << /P << /PatternType 2 /Shading 6 0 R >> >>";
            const std::vector<Helper::Point> points = { { 70.5, 70.5, Helper::overPaper(testCases[i].isPainted ? red : green, alpha) },
                                                        { 20.5, 100.5, Helper::overPaper(green, alpha) },
                                                        { 170.5, 170.5, Helper::overPaper(green, alpha) },
                                                        { 100.5, 5.5, white } };
            const QByteArray difference = Helper::compare(Helper::createDocument(resources, "/G gs /Pattern cs /P scn 0 10 200 190 re f", { calculator, testCases[i].shading }), points, 0.006);
            QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());
        }
    }
}

void ColorsAndShadingsTest::shadingBoundingBox()
{
    // Table 77: /BBox is a temporary clip of each type of shading
    const QByteArray triangle = Helper::createStream("/ShadingType 4 /BBox [20 20 60 200] /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]",
                                                     Helper::toBytes({ 0, 0, 0, 255, 0, 0, 0, 200, 0, 255, 0, 0, 0, 0, 200, 255, 0, 0 }));
    const QByteArray axial = "<< /ShadingType 2 /BBox [20 20 60 200] /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> >>";
    const std::vector<Helper::Point> points = { { 40.5, 40.5, { 1, 0, 0 } }, { 10.5, 40.5, { 1, 1, 1 } }, { 40.5, 10.5, { 1, 1, 1 } }, { 70.5, 40.5, { 1, 1, 1 } } };
    for (const QByteArray& shading : { triangle, axial })
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shading }), points, 0.005);
        QVERIFY2(difference.isEmpty(), difference.constData());

        // A box without an area clips everything, also that with zeros only (NOTES.txt, 8.5.4)
        for (const QByteArray& box : { QByteArray("[0 0 0 0]"), QByteArray("[40 20 40 200]"), QByteArray("[20 40 60 40]") })
        {
            QByteArray emptyShading = shading;
            emptyShading.replace("[20 20 60 200]", box);
            const std::vector<Helper::Point> emptyPoints = { { 40.5, 40.5, { 1, 1, 1 } }, { 10.5, 10.5, { 1, 1, 1 } }, { 0.5, 0.5, { 1, 1, 1 } } };
            const QByteArray emptyDifference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { emptyShading }), emptyPoints, 0.005);
            QVERIFY2(emptyDifference.isEmpty(), (box + ": " + emptyDifference).constData());
        }
    }
}

void ColorsAndShadingsTest::shadingDataPadding()
{
    // 8.7.4.5.7: the patches follow each other without a padding, so the data can end inside of a byte: a flag of 2 bits, 12 points and 4 colors of 8 bits. The rest
    // of the byte and one more byte are not data of another patch.
    QString bits = "00";
    for (const int value : { 20, 20, 20, 70, 20, 130, 20, 180, 70, 180, 130, 180, 180, 180, 180, 130, 180, 70, 180, 20, 130, 20, 70, 20, 255, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0 })
    {
        bits += QString::number(value, 2).rightJustified(8, '0');
    }
    bits = bits.leftJustified((bits.size() + 7) / 8 * 8, '0');
    QByteArray data;
    for (qsizetype i = 0; i < bits.size(); i += 8)
    {
        data += char(bits.mid(i, 8).toUInt(nullptr, 2));
    }
    const std::vector<Helper::Point> points = { { 100.5, 100.5, { 1, 0, 0 } }, { 30.5, 170.5, { 1, 0, 0 } }, { 10.5, 100.5, { 1, 1, 1 } } };
    for (const QByteArray& surplus : { QByteArray(), QByteArray("\n") })
    {
        const QByteArray shading = Helper::createStream("/ShadingType 6 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 2 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]", data + surplus);
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shading }), points, 0.005);
        QVERIFY2(difference.isEmpty(), difference.constData());
    }
}

void ColorsAndShadingsTest::shadingBoundingBoxAndBackground()
{
    // Table 77: the background of a pattern is in all parts of the painted area, which are outside of the bounds of the shading, so also outside of
    // /BBox, and the shading is only in /BBox. The painted path is (10, 10) - (110, 110), its opacity is 0.5. The operator sh paints no background.
    const QByteArray entries = " /BBox [20 20 60 200] /Background [0 0 1] /ColorSpace /DeviceRGB";
    const QByteArray triangle = Helper::createStream("/ShadingType 4" + entries + " /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /Decode [0 255 0 255 0 1 0 1 0 1]",
                                                     Helper::toBytes({ 0, 0, 0, 255, 0, 0, 0, 200, 0, 255, 0, 0, 0, 0, 200, 255, 0, 0 }));
    const QByteArray axial = "<< /ShadingType 2" + entries + " /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> >>";
    const Helper::Color white = { 1, 1, 1 };
    for (const QByteArray& shading : { triangle, axial })
    {
        for (const double alpha : { 1.0, 0.5 })
        {
            const Helper::Color red = Helper::overPaper({ 1, 0, 0 }, alpha);
            const Helper::Color blue = Helper::overPaper({ 0, 0, 1 }, alpha);
            const QByteArray resources = "/ExtGState << /G << /ca " + QByteArray::number(alpha) + " >> >> /Pattern << /P << /PatternType 2 /Shading 5 0 R >> >>";
            const QByteArray difference = Helper::compare(Helper::createDocument(resources, "/G gs /Pattern cs /P scn 10 10 100 100 re f", { shading }),
                                                          { { 40.5, 40.5, red }, { 15.5, 40.5, blue }, { 40.5, 15.5, blue }, { 80.5, 40.5, blue }, { 5.5, 40.5, white }, { 40.5, 120.5, white } }, 0.005);
            QVERIFY2(difference.isEmpty(), difference.constData());
        }

        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shading }), { { 40.5, 40.5, { 1, 0, 0 } }, { 15.5, 40.5, white }, { 80.5, 40.5, white } }, 0.005);
        QVERIFY2(difference.isEmpty(), difference.constData());
    }
}

void ColorsAndShadingsTest::shadingStrokeOpacity()
{
    // 11.6.4.4: strokes have the opacity CA, and fills have the opacity ca, also when they are painted by a shading. The opacity of the pattern itself
    // (/ExtGState) is used in place of the one of the page.
    const QByteArray shading = "/Shading << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> >>";
    const QByteArray resources = "/ExtGState << /G << /CA 0.25 /ca 0.75 >> >> /Pattern << /P << /PatternType 2 " + shading + " >> /Q << /PatternType 2 /ExtGState << /CA 0.5 /ca 0.1 >> " + shading + " >> >>";
    const QByteArray content = "/G gs /Pattern cs /P scn /Pattern CS /P SCN 20 w 20 50 m 180 50 l S 20 100 160 20 re f /Q SCN 20 150 m 180 150 l S 0 0 1 rg 20 180 160 10 re f";
    const QByteArray difference = Helper::compare(Helper::createDocument(resources, content, { }),
                                                  { { 100.5, 50.5, Helper::overPaper({ 1, 0, 0 }, 0.25) }, { 100.5, 110.5, Helper::overPaper({ 1, 0, 0 }, 0.75) },
                                                    { 100.5, 150.5, Helper::overPaper({ 1, 0, 0 }, 0.5) }, { 100.5, 185.5, Helper::overPaper({ 0, 0, 1 }, 0.75) } }, 0.005);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingLatticeDiagonal()
{
    // 8.7.4.5.6: a cell with the vertices (i, j), (i, j + 1), (i + 1, j), (i + 1, j + 1) has the triangles from the first and from the last three of them. The vertices
    // of the first row are red, the second row has a red and a blue one: only the triangle with the last vertex is mixed, its color goes from the common edge
    // from (0, 200) to (200, 0) to the corner (200, 200), so blue is (x + y - 200) / 200.
    const QByteArray lattice = Helper::createStream("/ShadingType 5 /VerticesPerRow 2 /ColorSpace /DeviceRGB /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 255 0 255 0 1 0 1 0 1]",
                                                    Helper::toBytes({ 0, 0, 255, 0, 0, 200, 0, 255, 0, 0, 0, 200, 255, 0, 0, 200, 200, 0, 0, 255 }));
    std::vector<Helper::Engine> engines = Helper::getViewEngines();
    engines.push_back(Helper::Engine::Transparency);
    std::vector<Helper::Point> points;
    for (const QPointF& point : { QPointF(20.5, 20.5), QPointF(60.5, 60.5), QPointF(20.5, 150.5), QPointF(150.5, 20.5), QPointF(180.5, 60.5), QPointF(60.5, 180.5), QPointF(140.5, 140.5), QPointF(180.5, 180.5) })
    {
        const double blue = qMax(0.0, (point.x() + point.y() - 200.0) / 200.0);
        points.push_back({ point.x(), point.y(), { 1.0 - blue, 0.0, blue } });
    }
    const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { lattice }), points, 0.015, 1, engines);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingFunctionOfParameter()
{
    // 8.7.4.5.5 and 8.7.4.5.7: with /Function the parameter is interpolated, and then the function gives the color. The function is 4 t (1 - t) for the
    // green component: black for t = 0 and t = 1, green in the middle. The parameter goes from 0 to 1 in the direction x from 0 to 200.
    const QByteArray function = Helper::createStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ dup 1 exch sub mul 4 mul 0 exch 0 }");
    const QByteArray entries = " /Function 5 0 R /ColorSpace /DeviceRGB /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 255 0 255 0 1]";
    const std::vector<QByteArray> shadings =
    {
        Helper::createStream("/ShadingType 4 /BitsPerFlag 8" + entries, Helper::toBytes({ 0, 0, 0, 0, 0, 200, 0, 255, 0, 200, 200, 255, 2, 0, 200, 0 })),
        Helper::createStream("/ShadingType 5 /VerticesPerRow 2" + entries, Helper::toBytes({ 0, 0, 0, 200, 0, 255, 0, 200, 0, 200, 200, 255 })),
        Helper::createStream("/ShadingType 6 /BitsPerFlag 8" + entries, Helper::toBytes({ 0, 0, 0, 0, 67, 0, 133, 0, 200, 67, 200, 133, 200, 200, 200, 200, 133, 200, 67, 200, 0, 133, 0, 67, 0, 0, 0, 255, 255 }))
    };

    std::vector<Helper::Point> points;
    for (const double x : { 10.5, 50.5, 100.5, 160.5 })
    {
        const double t = x / 200.0;
        points.push_back({ x, 70.5, { 0.0, 4.0 * t * (1.0 - t), 0.0 } });
    }
    for (size_t i = 0; i < shadings.size(); ++i)
    {
        // A triangle has the size of about 1 point, the greatest change of the color is 4 / 200 per point
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh", { function, shadings[i] }), points, 0.035);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::shadingTint_data()
{
    // The tint transformation gives red for the tint from 0.51 to 0.55, and white for other ones. The page has 200 points, so the tint x / 200 is red from 102 to 110.
    QTest::addColumn<QByteArray>("colorSpace");
    QTest::addColumn<QByteArray>("function");
    QTest::addColumn<QList<double>>("stripes");     // The start and the end of each red stripe

    const QByteArray white = "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 1 1] /C1 [1 1 1] >>";
    const QByteArray red = "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >>";
    const QByteArray stitching = "<< /FunctionType 3 /Domain [0 1] /Bounds [0.51 0.55] /Encode [0 1 0 1 0 1] /Functions [" + white + red + white + "] >>";
    const QByteArray separation = "[/Separation /Spot /DeviceRGB " + stitching + "]";
    const QByteArray calculator = "[/Separation /Spot /DeviceRGB 6 0 R]";
    const QByteArray linear = "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [0] /C1 [1] >>";
    const QByteArray reversed = "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>";
    const QByteArray square = "<< /FunctionType 2 /N 2 /Domain [0 1] /C0 [0] /C1 [1] >>";

    QTest::newRow("stitching") << separation << linear << QList<double>{ 102, 110 };
    QTest::newRow("calculator") << calculator << linear << QList<double>{ 102, 110 };
    QTest::newRow("DeviceN") << QByteArray("[/DeviceN [/Spot] /DeviceRGB " + stitching + "]") << linear << QList<double>{ 102, 110 };
    QTest::newRow("DeviceN with two colorants") << QByteArray("[/DeviceN [/Spot /Other] /DeviceRGB 7 0 R]") << QByteArray("<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [0 1] /C1 [1 0] >>") << QList<double>{ 102, 110 };

    // 1 - x / 200 is from 0.51 to 0.55 for x from 90 to 98, (x / 200)^2 for x from 200 sqrt(0.51) to 200 sqrt(0.55)
    QTest::newRow("decreasing") << separation << reversed << QList<double>{ 90, 98 };
    QTest::newRow("square") << separation << square << QList<double>{ 200.0 * std::sqrt(0.51), 200.0 * std::sqrt(0.55) };

    // The function goes to 1 in the first half, and back in the other one: x / 100 from 0.51 to 0.55, and 2 - x / 100
    QTest::newRow("there and back") << separation << QByteArray("<< /FunctionType 3 /Domain [0 1] /Bounds [0.5] /Encode [0 1 1 0] /Functions [" + linear + linear + "] >>") << QList<double>{ 51, 55, 145, 149 };

    // The square of the tint from -1 to 1: |x / 100 - 1| from sqrt(0.51) to sqrt(0.55)
    QTest::newRow("both sides of zero") << separation << QByteArray("<< /FunctionType 3 /Domain [0 1] /Bounds [] /Encode [-1 1] /Functions [<< /FunctionType 2 /N 2 /Domain [-1 1] /C0 [0] /C1 [1] >>] >>")
                                        << QList<double>{ 100.0 - 100.0 * std::sqrt(0.55), 100.0 - 100.0 * std::sqrt(0.51), 100.0 + 100.0 * std::sqrt(0.51), 100.0 + 100.0 * std::sqrt(0.55) };

    // The tint is x / 200 up to the sample 0.5 in the middle, and 0.5 + 2 (x / 200 - 0.5) after it. It is red from 0.5 to 0.54, so a jump of the color is just in a break point of the function: x from 100 to 104
    QTest::newRow("jump in a sample") << QByteArray("[/Separation /Spot /DeviceRGB << /FunctionType 3 /Domain [0 1] /Bounds [0.5 0.54] /Encode [0 1 0 1 0 1] /Functions [" + white + red + white + "] >>]") << QByteArray("8 0 R") << QList<double>{ 100, 104 };

    // The tint goes there and back over 1000 samples of the tint transformation, so there are too many break points. The samples from 510 to 549 (of 999) are red.
    QTest::newRow("many samples") << QByteArray("[/Separation /Spot /DeviceRGB 9 0 R]") << QByteArray("<< /FunctionType 3 /Domain [0 1] /Bounds [0.5] /Encode [0 1 1 0] /Functions [" + linear + linear + "] >>")
                                  << QList<double>{ 100 * 509.5 / 999, 100 * 549.5 / 999, 200 - 100 * 549.5 / 999, 200 - 100 * 509.5 / 999 };

    // The index is round(255 x / 200), the entries 130 - 140 are red (8.6.6.3)
    QByteArray table = QByteArray("FFFFFF").repeated(256);
    table.replace(130 * 6, 11 * 6, QByteArray("FF0000").repeated(11));
    QTest::newRow("Indexed") << QByteArray("[/Indexed /DeviceRGB 255 <" + table + ">]") << QByteArray("<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [0] /C1 [255] >>") << QList<double>{ 129.5 / 255 * 200, 140.5 / 255 * 200 };

    // The tint 0.505 is constant from x = 60 to 72, and it is red. Before and after it the tint is 0 and 1.
    QTest::newRow("constant part") << QByteArray("[/Separation /Spot /DeviceRGB << /FunctionType 3 /Domain [0 1] /Bounds [0.4999 0.5101] /Encode [0 1 0 1 0 1] /Functions [" + white + red + white + "] >>]")
                                   << QByteArray("<< /FunctionType 3 /Domain [0 1] /Bounds [0.3 0.36] /Encode [0 0 0 1 1 1] /Functions [" + linear + "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [0.505] /C1 [0.505] >>" + linear + "] >>") << QList<double>{ 60, 72 };
}

void ColorsAndShadingsTest::shadingTint()
{
    QFETCH(QByteArray, colorSpace);
    QFETCH(QByteArray, function);
    QFETCH(QList<double>, stripes);

    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ dup 0.51 ge exch 0.55 lt and { 1 0 0 } { 1 1 1 } ifelse }");
    const QByteArray calculator2 = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ pop dup 0.51 ge exch 0.55 lt and { 1 0 0 } { 1 1 1 } ifelse }");
    const QByteArray sampled = Helper::createStream("/FunctionType 0 /Domain [0 1] /Range [0 1] /Decode [0 1.5] /Size [3] /BitsPerSample 2", Helper::toBytes({ 0x1C }));
    QByteArray samples(3000, char(-1));
    for (int i = 510; i < 550; ++i)
    {
        samples[3 * i + 1] = 0;
        samples[3 * i + 2] = 0;
    }
    const QByteArray manySamples = Helper::createStream("/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1] /Size [1000] /BitsPerSample 8", samples);
    const QByteArray entries = " /ColorSpace " + colorSpace + " /Function " + function;
    const QByteArray meshEntries = entries + " /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1]";
    const std::vector<QByteArray> shadings =
    {
        "<< /ShadingType 2 /Coords [0 0 200 0]" + entries + " >>",
        "<< /ShadingType 3 /Coords [0 100 0 0 100 200]" + entries + " >>",
        Helper::createStream("/ShadingType 4 /BitsPerFlag 8" + meshEntries, Helper::toBytes({ 0, 0, 0, 0, 0, 255, 0, 255, 0, 0, 255, 0, 1, 255, 255, 255 })),
        Helper::createStream("/ShadingType 5 /VerticesPerRow 2" + meshEntries, Helper::toBytes({ 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255 })),
        Helper::createStream("/ShadingType 6 /BitsPerFlag 8" + meshEntries, Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 0, 0, 255, 255 })),
    };

    // The scale is 8, so a pixel has 0.125 of a point. Triangles of a mesh can have 1 / 200 of the page at least, and they have a single color, so their edge is up to one point away.
    for (size_t i = 0; i < shadings.size(); ++i)
    {
        const double distance = i < 2 ? 0.2 : 1.3;
        std::vector<Helper::Point> points;
        for (int j = 0; j < stripes.size(); j += 2)
        {
            const double start = stripes[j];
            const double end = stripes[j + 1];
            points.push_back({ start - distance, 100.0, { 1, 1, 1 } });
            points.push_back({ start + distance, 100.0, { 1, 0, 0 } });
            points.push_back({ 0.5 * (start + end), 100.0, { 1, 0, 0 } });
            points.push_back({ end - distance, 100.0, { 1, 0, 0 } });
            points.push_back({ end + distance, 100.0, { 1, 1, 1 } });
        }
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shadings[i], calculator, calculator2, sampled, manySamples }), points, 0.01, 8);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::shadingSampledTint()
{
    // The tint transformation has 64 samples, one of them is 1, and the others are 0. It is linear between them, so the gray is max(0, 1 - |63 x / 200 - peak|). The
    // same shading as a mesh has the tint without a color function.
    for (const int peak : { 1, 22, 30, 45, 50, 62 })
    {
        QByteArray samples(64, char(0));
        samples[peak] = char(-1);
        const QByteArray tint = Helper::createStream("/FunctionType 0 /Domain [0 1] /Range [0 1] /Size [64] /BitsPerSample 8", samples);
        const QByteArray axial = "<< /ShadingType 2 /Coords [0 0 200 0] /ColorSpace [/Separation /Spot /DeviceGray 5 0 R] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0] /C1 [1] >> >>";
        const QByteArray lattice = Helper::createStream("/ShadingType 5 /VerticesPerRow 2 /ColorSpace [/Separation /Spot /DeviceGray 5 0 R] /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1]",
                                                        Helper::toBytes({ 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255 }));
        for (const QByteArray& shading : { axial, lattice })
        {
            std::vector<Helper::Point> points;
            for (const double offset : { -1.5, -0.75, -0.25, 0.0, 0.25, 0.75, 1.5 })
            {
                const double x = (peak + offset) * 200.0 / 63.0;
                if (x > 0.5 && x < 199.5)
                {
                    const double gray = qMax(0.0, 1.0 - std::abs(offset));
                    points.push_back({ x, 100.0, { gray, gray, gray } });
                }
            }

            // A pixel has 0.04 of the gray, a triangle about 0.3
            const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh", { tint, shading }), points, shading == axial ? 0.045 : 0.35, 8);
            QVERIFY2(difference.isEmpty(), (QByteArray::number(peak) + ": " + difference).constData());
        }
    }
}

void ColorsAndShadingsTest::shadingProfileTable()
{
    // An ICC profile (ICC.1:2001-04, version 2) of a gray device with the table A2B0 (lut16Type): 33 samples of L*a*b*, all of them are white, only one is black. In
    // the shading from 0 to 1 is black at x = 200 peak / 32, and white one sample from it, and further.
    for (const int peak : { 3, 14, 17, 27 })
    {
        QByteArray table;
        auto add16 = [&table](int value) { table += Helper::toBytes({ value >> 8, value & 0xFF }); };
        auto add32 = [&add16](int value) { add16(value >> 16); add16(value & 0xFFFF); };
        table += "mft2";
        add32(0);
        table += Helper::toBytes({ 1, 3, 33, 0 });      // Inputs, outputs, samples
        for (const int value : { 0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x10000 })
        {
            add32(value);
        }
        add16(2);   // Samples of the input and output curves, which are identities
        add16(2);
        add16(0);
        add16(0xFFFF);
        for (int i = 0; i < 33; ++i)
        {
            add16(i == peak ? 0 : 0xFF00);
            add16(0x8000);
            add16(0x8000);
        }
        for (int i = 0; i < 3; ++i)
        {
            add16(0);
            add16(0xFFFF);
        }

        const QByteArray lut = std::exchange(table, QByteArray());
        add32(128 + 4 + 12 + int(lut.size()));
        add32(0);
        add32(0x02200000);
        table += "scnrGRAYLab ";
        table += QByteArray(12, char(0));
        table += "acsp";
        table += QByteArray(28, char(0));
        add32(0xF6D6);      // White point D50 of the profile connection space
        add32(0x10000);
        add32(0xD32D);
        table += QByteArray(128 - table.size(), char(0));
        add32(1);
        table += "A2B0";
        add32(128 + 4 + 12);
        add32(int(lut.size()));
        const QByteArray profile = Helper::createStream("/N 1 /Alternate /DeviceGray", table + lut);

        PDFCMSManager manager(nullptr);
        const PDFCMSPointer cms = Helper::createLittleCMS(&manager, PDFCMSSettings::ColorAdaptationXYZ::Bradford);
        const QByteArray shading = "/Shading << /S << /ShadingType 2 /Coords [0 0 200 0] /ColorSpace [/ICCBased 5 0 R] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0] /C1 [1] >> >> >>";
        const double x = 200.0 * peak / 32.0;
        std::vector<Helper::Point> points;
        for (const double distance : { -2.0, -1.0, 1.0, 2.0 })
        {
            points.push_back({ x + distance * 200.0 / 32.0, 100.0, { 1, 1, 1 } });
        }
        points.push_back({ x, 100.0, { 0, 0, 0 } });
        const QByteArray difference = Helper::compare(Helper::createDocument(shading, "/S sh", { profile }), points, 0.06, 8, Helper::getViewEngines(), cms.data());
        QVERIFY2(difference.isEmpty(), (QByteArray::number(peak) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::shadingNarrowStripeOfMesh()
{
    // The color function of a mesh is black from 0.6 to 0.62, and white elsewhere, so the stripe is from 120 to 124.
    const QByteArray function = Helper::createStream("/FunctionType 4 /Domain [0 1] /Range [0 1]", "{ dup 0.6 ge exch 0.62 lt and { 0 } { 1 } ifelse }");
    const QByteArray entries = " /Function 5 0 R /ColorSpace /DeviceGray /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1]";
    const std::vector<QByteArray> shadings =
    {
        Helper::createStream("/ShadingType 5 /VerticesPerRow 2" + entries, Helper::toBytes({ 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255 })),
        Helper::createStream("/ShadingType 6 /BitsPerFlag 8" + entries, Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 0, 0, 255, 255 }))
    };
    for (const QByteArray& shading : shadings)
    {
        std::vector<Helper::Point> points;
        for (const double y : { 20.0, 100.0, 180.0 })
        {
            points.insert(points.end(), { { 118.7, y, { 1, 1, 1 } }, { 122.0, y, { 0, 0, 0 } }, { 125.3, y, { 1, 1, 1 } } });
        }
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh", { function, shading }), points, 0.01, 8);
        QVERIFY2(difference.isEmpty(), difference.constData());
    }

    // The base space of an Indexed one has a tint transformation. The indices 0 - 255 are the tints 0 - 1, and the tint is interpolated (8.7.4.4), so it is black from 0.6 to
    // 0.62 too: the function above is the tint transformation.
    QByteArray table;
    for (int i = 0; i < 256; ++i)
    {
        table += char(uchar(i));
    }
    const QByteArray indexed = Helper::createStream("/ShadingType 5 /VerticesPerRow 2 /ColorSpace [/Indexed [/Separation /Spot /DeviceGray 5 0 R] 255 <" + table.toHex() + ">] /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 255]",
                                                    Helper::toBytes({ 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255 }));
    const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh", { function, indexed }), { { 118.7, 100.0, { 1, 1, 1 } }, { 122.0, 100.0, { 0, 0, 0 } }, { 125.3, 100.0, { 1, 1, 1 } } }, 0.01, 8);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // The function fails under 0.5 (the stack is empty), and it is the identity above it. Only parameters from 0.6 to 1 are in the mesh, so it is painted.
    const QByteArray failing = Helper::createStream("/FunctionType 4 /Domain [0 1] /Range [0 1]", "{ dup 0.5 lt { pop pop } if }");
    const QByteArray partial = Helper::createStream("/ShadingType 5 /VerticesPerRow 2" + entries, Helper::toBytes({ 0, 0, 153, 255, 0, 255, 0, 255, 153, 255, 255, 255 }));
    const QByteArray partialDifference = Helper::compare(Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh", { failing, partial }), { { 50.5, 100.5, { 0.7, 0.7, 0.7 } }, { 150.5, 100.5, { 0.9, 0.9, 0.9 } } }, 0.015);
    QVERIFY2(partialDifference.isEmpty(), partialDifference.constData());

    // A function with a wrong number of outputs is an error: the shading isn't painted, and the rest of the page is
    const QByteArray wrongEntries = " /ColorSpace [/Separation /Spot /DeviceGray 5 0 R] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0 0] /C1 [1 1] >>";
    for (const QByteArray& shading : { QByteArray("<< /ShadingType 2 /Coords [0 0 200 0]" + wrongEntries + " >>"),
                                       Helper::createStream("/ShadingType 5 /VerticesPerRow 2 /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1]" + wrongEntries, Helper::toBytes({ 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255 })) })
    {
        const QByteArray errorDifference = Helper::compare(Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh 0 0 1 rg 0 0 50 50 re f", { function, shading }), { { 25.5, 25.5, { 0, 0, 1 } }, { 122.5, 100.5, { 1, 1, 1 } } }, 0.0);
        QVERIFY2(errorDifference.isEmpty(), errorDifference.constData());
    }
}

void ColorsAndShadingsTest::shadingNone()
{
    // 8.6.6.4: the colorant None never produces any visible output
    const QByteArray space = "[/Separation /None /DeviceGray << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>]";
    const QByteArray shading = "/Shading << /S << /ShadingType 2 /ColorSpace " + space + " /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [1] >> >> >>";
    QByteArray difference = Helper::compare(Helper::createDocument(shading, "/S sh", { }), { { 100.5, 100.5, { 1, 1, 1 } } }, 0.0);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // 8.6.6.5: DeviceN, whose all colorants are None, paints nothing too, for each type of a shading. The tint transform gives black. A
    // DeviceN with another colorant is painted.
    const QByteArray tint = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1]", "{ pop pop 0 }");
    const QByteArray function = "/Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 1] /C1 [1 1] >>";
    const QByteArray function2 = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1]", "{ }");
    const QByteArray meshEntries = " /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1 0 1]";
    const QByteArray patch = Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 9, 9, 9, 9, 9, 9, 9, 9 });
    for (const bool isNone : { true, false })
    {
        const QByteArray colorSpace = QByteArray(" /ColorSpace [/DeviceN [/None ") + (isNone ? "/None" : "/Spot") + "] /DeviceGray 5 0 R]";
        const std::vector<QByteArray> shadings =
        {
            "<< /ShadingType 1 /Function 6 0 R /Matrix [200 0 0 200 0 0]" + colorSpace + " >>",
            "<< /ShadingType 2 /Coords [0 0 200 0] " + function + colorSpace + " >>",
            Helper::createStream("/ShadingType 4 /BitsPerFlag 8" + colorSpace + meshEntries, Helper::toBytes({ 0, 0, 0, 9, 9, 0, 255, 0, 9, 9, 0, 0, 255, 9, 9 })),
            Helper::createStream("/ShadingType 5 /VerticesPerRow 2" + colorSpace + meshEntries, Helper::toBytes({ 0, 0, 9, 9, 255, 0, 9, 9, 0, 255, 9, 9, 255, 255, 9, 9 })),
            Helper::createStream("/ShadingType 6 /BitsPerFlag 8" + colorSpace + meshEntries, patch),
            Helper::createStream("/ShadingType 7 /BitsPerFlag 8" + colorSpace + meshEntries, patch.left(25) + Helper::toBytes({ 85, 85, 85, 170, 170, 170, 170, 85 }) + patch.right(8))
        };
        for (const QByteArray& shadingObject : shadings)
        {
            difference = Helper::compare(Helper::createDocument("/Shading << /S 7 0 R >>", "0 0 1 rg 0 0 200 200 re f /S sh", { tint, function2, shadingObject }), { { 50.5, 60.5, isNone ? Helper::Color{ 0, 0, 1 } : Helper::Color{ 0, 0, 0 } } }, 0.0);
            QVERIFY2(difference.isEmpty(), (shadingObject.left(60).simplified() + ": " + difference).constData());
        }
    }
}

void ColorsAndShadingsTest::shadingOverlap()
{
    // 8.7.4.5.5: a triangle painted later hides the previous one, and it is so also with an opacity (the shading is one object, 11.7.4.4). The
    // green triangle overlaps the red one.
    const QByteArray shading = Helper::createStream("/ShadingType 4 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]",
                                                    Helper::toBytes({ 0, 0, 0, 255, 0, 0, 0, 200, 0, 255, 0, 0, 0, 0, 200, 255, 0, 0, 0, 50, 0, 0, 255, 0, 0, 200, 0, 0, 255, 0, 0, 200, 200, 0, 255, 0 }));
    const std::vector<Helper::Point> points = { { 100.5, 20.5, Helper::overPaper({ 0, 1, 0 }, 0.5) }, { 20.5, 20.5, Helper::overPaper({ 1, 0, 0 }, 0.5) }, { 190.5, 100.5, Helper::overPaper({ 0, 1, 0 }, 0.5) } };
    const QByteArray difference = Helper::compare(Helper::createDocument("/ExtGState << /G << /ca 0.5 >> >> /Shading << /S 5 0 R >>", "/G gs /S sh", { shading }), points, 0.006);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingInClipAndBlendMode()
{
    // The mesh is painted through the clip and with the blend mode of the graphics state: yellow (1, 1, 0) multiplied by the
    // shading (0.4, 0.8, 0.6) is (0.4, 0.8, 0).
    const QByteArray resources = "/ExtGState << /G << /BM /Multiply >> >> /Shading << /S << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0.4 0.8 0.6] /C1 [0.4 0.8 0.6] >> >> >>";
    const std::vector<Helper::Point> points = { { 100.5, 100.5, { 0.4, 0.8, 0 } }, { 40.5, 100.5, { 1, 1, 0 } }, { 100.5, 160.5, { 1, 1, 0 } }, { 50.5, 100.5, { 0.4, 0.8, 0 } }, { 149.5, 51.5, { 0.4, 0.8, 0 } } };
    const QByteArray difference = Helper::compare(Helper::createDocument(resources, "1 1 0 rg 0 0 200 200 re f 50 50 100 100 re W n /G gs /S sh", { }), points, 0.006);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingSmallGradient()
{
    // A gradient over 8 points of the page is smooth when it is enlarged: s = (x - 96) / 8. A pixel is 1 / 8 of a point, so
    // the color of its middle is known.
    const QByteArray resources = "/Shading << /S << /ShadingType 2 /ColorSpace /DeviceGray /Coords [96 0 104 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0] /C1 [1] >> >> >>";
    std::vector<Helper::Point> points;
    for (int i = 0; i < 64; ++i)
    {
        const double s = (i + 0.5) / 64.0;
        points.push_back({ 96.0 + 8.0 * s, 100.1, { s, s, s } });
    }
    const QByteArray difference = Helper::compare(Helper::createDocument(resources, "/S sh", { }), points, 0.02, 8);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingWithoutFunction()
{
    // Tables 78, 79 and 80: /Function is required. The shading is refused, and the page is drawn.
    for (const QByteArray& shading : { QByteArray("/ShadingType 1"), QByteArray("/ShadingType 2 /Coords [0 0 200 0]"), QByteArray("/ShadingType 3 /Coords [100 100 0 100 100 50]") })
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S << /ColorSpace /DeviceRGB " + shading + " >> >>", "/S sh 0 0 1 rg 0 0 50 50 re f", { }),
                                                      { { 100.5, 100.5, { 1, 1, 1 } }, { 20.5, 20.5, { 0, 0, 1 } } }, 0.0);
        QVERIFY2(difference.isEmpty(), (shading + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::shadingDomain()
{
    // Tables 78, 79 and 80: the input of the function goes over /Domain. The function is 0.2 t, the domain [2 5]: the gray is 0.2 (2 + 3 s). For the
    // reversed domain [5 2] it is 0.2 (5 - 3 s). The function based shading has the domain [2 5] x [0 1] mapped to the page.
    const QByteArray function = " /ColorSpace /DeviceGray /Function << /FunctionType 2 /N 1 /Domain [2 5] /C0 [0] /C1 [0.2] >>";
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [2 5 0 1] /Range [0 1]", "{ pop 0.2 mul }");
    struct TestCase
    {
        QByteArray shading;
        bool isReversed;
    };
    for (const TestCase& testCase : { TestCase{ "/ShadingType 2 /Coords [0 0 200 0] /Domain [2 5]" + function, false }, TestCase{ "/ShadingType 3 /Coords [0 100 0 0 100 200] /Domain [2 5]" + function, false },
                                      TestCase{ "/ShadingType 2 /Coords [0 0 200 0] /Domain [5 2]" + function, true }, TestCase{ "/ShadingType 1 /Domain [2 5 0 1] /Matrix [66.6667 0 0 200 -133.3333 0] /ColorSpace /DeviceGray /Function 5 0 R", false } })
    {
        std::vector<Helper::Point> points;
        for (const double x : { 20.5, 50.5, 150.5 })
        {
            const double gray = testCase.isReversed ? 0.2 * (5.0 - 3.0 * x / 200.0) : 0.2 * (2.0 + 3.0 * x / 200.0);
            points.push_back({ x, 100.1, { gray, gray, gray } });
        }
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S << " + testCase.shading + " >> >>", "/S sh", { calculator }), points, 0.008);
        QVERIFY2(difference.isEmpty(), (testCase.shading.left(60) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::shadingStitchedFunction()
{
    // 7.10.4: a stitching function with jumps, in the scale 40 (8000 pixels would be the whole page, so a small part is enlarged by the matrix). The
    // axis goes from 0 to 200, the color is red up to 1 / 3, then from green to blue up to 1 / 2, and then black. There is a stripe from 0.7 to 0.7005 of
    // white color, it is 0.1 of a point wide.
    const QByteArray function = "/Function << /FunctionType 3 /Domain [0 1] /Bounds [0.33333333 0.5 0.7 0.7005] /Encode [0 1 0 1 0 1 0 1 0 1] /Functions ["
                                "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0 1 0] /C1 [0 0 1] >> "
                                "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [0 0 0] /C1 [0 0 0] >> << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 1 1] /C1 [1 1 1] >> << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0 0 0] /C1 [0 0 0] >>] >>";
    const QByteArray resources = "/Shading << /S << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] " + function + " >> >>";

    // The page shows the range of x from center - 0.5 to center + 0.5, so a pixel is 0.005 of a point
    auto draw = [&](double center, const std::vector<Helper::Point>& points)
    {
        const QByteArray matrix = "200 0 0 200 " + QByteArray::number(100.0 - 200.0 * center, 'f', 4) + " 0 cm";
        return Helper::compare(Helper::createDocument(resources, matrix + " /S sh", { }), points, 0.012);
    };
    const Helper::Color red = { 1, 0, 0 };
    const Helper::Color green = { 0, 1, 0 };
    const Helper::Color blue = { 0, 0, 1 };
    const Helper::Color black = { 0, 0, 0 };
    const Helper::Color white = { 1, 1, 1 };
    QByteArray difference = draw(200.0 / 3.0, { { 10.5, 100, red }, { 98.5, 100, red }, { 101.5, 100, green }, { 150.5, 100, { 0, 1 - 0.2525 / (100.0 / 3.0), 0.2525 / (100.0 / 3.0) } } });
    QVERIFY2(difference.isEmpty(), difference.constData());
    difference = draw(100.0, { { 98.5, 100, blue }, { 101.5, 100, black } });
    QVERIFY2(difference.isEmpty(), difference.constData());
    difference = draw(140.05, { { 88.5, 100, black }, { 91.5, 100, white }, { 108.5, 100, white }, { 111.5, 100, black } });
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingPatchFlags_data()
{
    QTest::addColumn<int>("shadingType");
    QTest::addColumn<int>("flag");
    for (const int shadingType : { 6, 7 })
    {
        for (int flag = 0; flag < 4; ++flag)
        {
            QTest::addRow("type %d, flag %d", shadingType, flag) << shadingType << flag;
        }
    }
}

void ColorsAndShadingsTest::shadingPatchFlags()
{
    QFETCH(int, shadingType);
    QFETCH(int, flag);

    // Tables 84 and 85. The first patch is the square 50 - 100. Its points are numbered from 1 to 12 around it, the corners are 1 (50, 50), 4 (50, 100),
    // 7 (100, 100) and 10 (100, 50) with the colors c1 - c4. The second patch is a square next to the edge, which it shares: the points 1 - 4
    // are the points 4 - 7, 7 - 10, or 10 - 1 of the first patch, and the colors c1, c2 are the colors of its ends. The flag 0 has its own points and colors.
    const std::array<QPointF, 4> corners = { QPointF(50, 50), QPointF(50, 100), QPointF(100, 100), QPointF(100, 50) };
    const std::array<std::array<int, 3>, 4> colors = { { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 0 } } };
    const std::array<std::array<int, 3>, 2> newColors = { { { 0, 0, 0 }, { 0, 255, 255 } } };

    QByteArray data;
    auto addPoint = [&data](const QPointF& point) { data += Helper::toBytes({ qRound(point.x()), qRound(point.y()) }); };
    auto addColor = [&data](const std::array<int, 3>& color) { data += Helper::toBytes({ color[0], color[1], color[2] }); };
    auto addPatch = [&](const std::array<QPointF, 4>& square, int firstPoint)
    {
        for (int i = firstPoint; i < 12; ++i)
        {
            addPoint(square[i / 3] + (square[(i / 3 + 1) % 4] - square[i / 3]) * (i % 3) / 3.0);
        }
        if (shadingType == 7)
        {
            for (int i = 0; i < 4; ++i)
            {
                addPoint((4.0 * square[i] + 2.0 * square[(i + 1) % 4] + square[(i + 2) % 4] + 2.0 * square[(i + 3) % 4]) / 9.0);
            }
        }
    };

    // Only two lowest bits of the flag are used
    data += Helper::toBytes({ 0xFC });
    addPatch(corners, 0);
    for (const std::array<int, 3>& color : colors)
    {
        addColor(color);
    }

    const int start = flag == 0 ? 0 : flag;
    const QPointF outward = flag == 1 ? QPointF(0, 50) : (flag == 2 ? QPointF(50, 0) : (flag == 3 ? QPointF(0, -50) : QPointF(-50, 0)));
    const QPointF first = flag == 0 ? QPointF(50, 100) : corners[start];
    const QPointF second = flag == 0 ? QPointF(50, 50) : corners[(start + 1) % 4];
    const std::array<int, 3> firstColor = flag == 0 ? std::array<int, 3>{ 255, 255, 255 } : colors[start];
    const std::array<int, 3> secondColor = flag == 0 ? std::array<int, 3>{ 255, 0, 255 } : colors[(start + 1) % 4];
    data += Helper::toBytes({ 0x58 | flag });
    addPatch({ first, second, second + outward, first + outward }, flag == 0 ? 0 : 4);
    if (flag == 0)
    {
        addColor(firstColor);
        addColor(secondColor);
    }
    addColor(newColors[0]);
    addColor(newColors[1]);

    // Bilinear interpolation in both squares
    auto getColor = [](const std::array<std::array<int, 3>, 4>& patchColors, double along, double across)
    {
        Helper::Color color = { };
        for (size_t i = 0; i < color.size(); ++i)
        {
            color[i] = ((1.0 - across) * ((1.0 - along) * patchColors[0][i] + along * patchColors[1][i]) + across * ((1.0 - along) * patchColors[3][i] + along * patchColors[2][i])) / 255.0;
        }
        return color;
    };
    std::vector<Helper::Point> points;
    for (const double along : { 0.13, 0.49, 0.83 })
    {
        for (const double across : { 0.17, 0.77 })
        {
            points.push_back({ 50.0 + 50.0 * across, 50.0 + 50.0 * along, getColor(colors, along, across) });
            const QPointF point = first + (second - first) * along + outward * across;
            points.push_back({ point.x(), point.y(), getColor({ firstColor, secondColor, newColors[0], newColors[1] }, along, across) });
        }
    }

    // A pixel is 1 / 4 of a point; a triangle has the size about 1 point and more, the color changes by 0.02 per point
    const QByteArray shading = Helper::createStream("/ShadingType " + QByteArray::number(shadingType) + " /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]", data);
    const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shading }), points, 0.03, 4);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingTriangleFlags()
{
    // 8.7.4.5.5: the flag 1 shares the side (vb, vc) of the previous triangle, 2 the side (va, vc), only two lowest bits are used. The first
    // triangle has the vertices a (0, 0), b (100, 0) and c (0, 100). The next vertex is d (100, 100) with the flag 1 (the triangle b, c, d), or
    // it is d (200, 200) with the flag 2 (the triangle a, c, d).
    const QByteArray entries = "/ShadingType 4 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]";
    const QByteArray first = Helper::toBytes({ 0x04, 0, 0, 255, 0, 0, 0x55, 100, 0, 255, 0, 0, 0xFF, 0, 100, 255, 0, 0 });
    const Helper::Color red = { 1, 0, 0 };
    const Helper::Color white = { 1, 1, 1 };
    QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { Helper::createStream(entries, first + Helper::toBytes({ 0xF9, 100, 100, 255, 0, 0 })) }),
                                            { { 20.5, 20.5, red }, { 90.5, 90.5, red }, { 120.5, 130.5, white } }, 0.0);
    QVERIFY2(difference.isEmpty(), difference.constData());
    difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { Helper::createStream(entries, first + Helper::toBytes({ 0xFE, 200, 200, 255, 0, 0 })) }),
                                 { { 20.5, 20.5, red }, { 90.5, 40.5, white }, { 120.5, 130.5, red } }, 0.0);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // The value 3 isn't valid for the triangles, so the shading is refused
    difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { Helper::createStream(entries, first + Helper::toBytes({ 3, 200, 200, 255, 0, 0 })) }), { { 20.5, 20.5, white } }, 0.0);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingPatchFold()
{
    // 8.7.4.5.7: a patch folded over itself shows the point with the largest v, and then with the largest u. In the patch C(0, v) is the edge of
    // the points 1 - 4, and the edge 4 - 7 goes in the direction u. The coordinate, which is folded, is the cubic 0, 160, 160, 40 (Bezier): f(t) = 480 t (1 - t)^2 +
    // 480 t^2 (1 - t) + 40 t^3 = 480 t (1 - t) + 40 t^3, it grows to about 129 in t = 0.541, and goes back to 40. The other coordinate is linear from 20 to 180.
    auto fold = [](double t) { return 480.0 * t * (1.0 - t) + 40.0 * t * t * t; };
    auto findLargest = [&](double value)
    {
        double low = 0.541;
        double high = 1.0;
        for (int i = 0; i < 50; ++i)
        {
            const double middle = 0.5 * (low + high);
            (fold(middle) > value ? low : high) = middle;
        }
        return low;
    };

    // The color is red = t of the folded direction, green = the other parameter
    const std::array<int, 4> folded = { 0, 160, 160, 40 };
    const std::array<int, 4> linear = { 20, 73, 127, 180 };
    for (const bool isFoldedAlongU : { true, false })
    {
        // Points 1 - 12 as (index of u, index of v)
        QByteArray data = Helper::toBytes({ 0 });
        for (const std::array<int, 2>& index : { std::array<int, 2>{ 0, 0 }, std::array<int, 2>{ 0, 1 }, std::array<int, 2>{ 0, 2 }, std::array<int, 2>{ 0, 3 }, std::array<int, 2>{ 1, 3 }, std::array<int, 2>{ 2, 3 },
                                                 std::array<int, 2>{ 3, 3 }, std::array<int, 2>{ 3, 2 }, std::array<int, 2>{ 3, 1 }, std::array<int, 2>{ 3, 0 }, std::array<int, 2>{ 2, 0 }, std::array<int, 2>{ 1, 0 } })
        {
            data += isFoldedAlongU ? Helper::toBytes({ folded[index[0]], linear[index[1]] }) : Helper::toBytes({ folded[index[1]], linear[index[0]] });
        }
        for (const std::array<int, 2>& corner : { std::array<int, 2>{ 0, 0 }, std::array<int, 2>{ 0, 255 }, std::array<int, 2>{ 255, 255 }, std::array<int, 2>{ 255, 0 } })
        {
            data += isFoldedAlongU ? Helper::toBytes({ corner[0], corner[1], 0 }) : Helper::toBytes({ corner[1], corner[0], 0 });
        }

        std::vector<Helper::Point> points;
        for (const double x : { 60.5, 80.5, 100.5, 115.5 })
        {
            for (const double y : { 60.5, 150.5 })
            {
                points.push_back({ x, y, { findLargest(x), (y - 20.0) / 160.0, 0 } });
            }
        }
        // Under 40 there is only the first part of the patch
        double first = 0.0;
        while (fold(first) < 20.5)
        {
            first += 1e-5;
        }
        points.push_back({ 20.5, 100.5, { first, 80.5 / 160.0, 0 } });

        const QByteArray shading = Helper::createStream("/ShadingType 6 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]", data);
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shading }), points, 0.02);
        QVERIFY2(difference.isEmpty(), ((isFoldedAlongU ? "u: " : "v: ") + difference).constData());
    }
}

void ColorsAndShadingsTest::shadingPatchCurvedEdge()
{
    // The upper edge of a patch with a single color is a Bezier curve with the control points (20, 60), (70, 180), (130, 180), (180, 60): in the
    // middle it is in the height (60 + 3 * 180 + 3 * 180 + 60) / 8 = 150, in the quarter in 60 + 120 * (3 * 0.25 * 0.75) = 127.5. In the scale 8 a pixel has 0.125
    // of a point. The curve is x(t) = 20 + 150 t (1 - t)^2 + 330 t^2 (1 - t) + 160 t^3.
    const QByteArray data = Helper::toBytes({ 0, 20, 20, 20, 33, 20, 47, 20, 60, 70, 180, 130, 180, 180, 60, 180, 47, 180, 33, 180, 20, 127, 20, 73, 20, 255, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0 });
    const QByteArray shading = Helper::createStream("/ShadingType 6 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]", data);
    std::vector<Helper::Point> points;
    for (const double t : { 0.1, 0.25, 0.4, 0.5, 0.75, 0.9 })
    {
        const double x = 20.0 + 150.0 * t * (1 - t) * (1 - t) + 330.0 * t * t * (1 - t) + 160.0 * t * t * t;
        const double y = 60.0 + 360.0 * t * (1 - t);
        points.push_back({ x, y - 0.6, { 1, 0, 0 } });
        points.push_back({ x, y + 0.6, { 1, 1, 1 } });
    }
    const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shading }), points, 0.0, 8);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingIndexed()
{
    // 8.7.4.4: colors of an Indexed color space are converted to its base color space, and interpolated there. The table is red, green (between them), blue: the
    // color in the middle between the indices 0 and 2 is (0.5, 0, 0.5), not green. The background is the index 1. x is from 0 to 200.
    const QByteArray entries = " /ColorSpace [/Indexed /DeviceRGB 2 <FF000000FF000000FF>] /Background [1] /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 255 0 255 0 255]";
    const std::vector<QByteArray> shadings =
    {
        Helper::createStream("/ShadingType 4 /BitsPerFlag 8" + entries, Helper::toBytes({ 0, 0, 0, 0, 0, 200, 0, 2, 0, 200, 160, 2, 2, 0, 160, 0 })),
        Helper::createStream("/ShadingType 5 /VerticesPerRow 2" + entries, Helper::toBytes({ 0, 0, 0, 200, 0, 2, 0, 160, 0, 200, 160, 2 })),
        Helper::createStream("/ShadingType 6 /BitsPerFlag 8" + entries, Helper::toBytes({ 0, 0, 0, 0, 53, 0, 107, 0, 160, 67, 160, 133, 160, 200, 160, 200, 107, 200, 53, 200, 0, 133, 0, 67, 0, 0, 0, 2, 2 })),
        Helper::createStream("/ShadingType 7 /BitsPerFlag 8" + entries, Helper::toBytes({ 0, 0, 0, 0, 53, 0, 107, 0, 160, 67, 160, 133, 160, 200, 160, 200, 107, 200, 53, 200, 0, 133, 0, 67, 0, 67, 53, 67, 107, 133, 107, 133, 53, 0, 0, 2, 2 }))
    };
    for (size_t i = 0; i < shadings.size(); ++i)
    {
        std::vector<Helper::Point> points = { { 100.5, 180.5, { 0, 1, 0 } } };
        for (const double x : { 20.5, 100.5, 150.5 })
        {
            points.push_back({ x, 70.5, { 1.0 - x / 200.0, 0, x / 200.0 } });
        }
        const PDFDocument document = Helper::createDocument("/Pattern << /P << /PatternType 2 /Shading 5 0 R >> >>", "/Pattern cs /P scn 0 0 200 200 re f", { shadings[i] });
        QByteArray difference = Helper::compare(document, points, 0.015);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());

        // The background is in the color space of the shading, which is the base one
        const PDFPatternPtr pattern = Helper::createShading(Helper::createDocument("/Shading << /S 5 0 R >>", QByteArray(), { shadings[i] }));
        const PDFColor& background = pattern->getShadingPattern()->getOriginalBackgroundColor();
        QCOMPARE(background.size(), size_t(3));
        QCOMPARE(background[0], 0.0f);
        QCOMPARE(background[1], 1.0f);
        QCOMPARE(background[2], 0.0f);

        // Without a background, by the operator sh
        points[0].color = { 1, 1, 1 };
        QByteArray shading = shadings[i];
        shading.replace("/Background [1]", "");
        difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { shading }), points, 0.015);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());

        // The sampler of the transparency renderer, it has a background for types 1 - 3 only
        points.erase(points.begin());
        difference = Helper::compare(document, points, 0.015, 1, { Helper::Engine::Transparency });
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());
    }
}

void ColorsAndShadingsTest::shadingSmallPath()
{
    // Only the part of the shading under the path is meshed. The colors under small paths are the same as in the whole page, the background
    // reaches to the edge of the path: the pixels at the edges, which are covered by a half, have a half of its opacity.
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 200 0 200] /Range [0 1 0 1 0 1]", "{ 200 div exch 200 div exch 0 }");
    const QByteArray resources = "/Pattern << /P << /PatternType 2 /Shading << /ShadingType 1 /ColorSpace /DeviceRGB /Background [0 0 1] /Domain [0 200 0 100] /Function 5 0 R >> >> >>";
    std::vector<Helper::Point> points = { { 5.5, 5.5, { 1, 1, 1 } }, { 60.5, 130.5, { 0, 0, 1 } }, { 50.5, 130.5, Helper::overPaper({ 0, 0, 1 }, 0.5) }, { 60.5, 120.5, Helper::overPaper({ 0, 0, 1 }, 0.5) }, { 48.5, 130.5, { 1, 1, 1 } } };
    for (const QPointF& point : { QPointF(20.5, 20.5), QPointF(180.5, 20.5), QPointF(100.5, 70.5), QPointF(20.5, 80.5) })
    {
        points.push_back({ point.x(), point.y(), { point.x() / 200.0, point.y() / 200.0, 0 } });
    }
    const PDFDocument document = Helper::createDocument(resources, "/Pattern cs /P scn 15 15 10 10 re f 175 15 10 10 re f 95 65 10 10 re f 15 75 10 10 re f 50.5 120.5 20 20 re f 300 300 10 10 re f", { calculator });
    const QByteArray difference = Helper::compare(document, points, 0.02);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // Nothing is computed for the path out of the page
    const std::vector<size_t> counts = MeshCounter::getCounts(document);
    QCOMPARE(counts.size(), size_t(5));
    QVERIFY(std::all_of(counts.cbegin(), counts.cend(), [](size_t count) { return count < 5000; }));
}

void ColorsAndShadingsTest::shadingVisiblePart()
{
    // The page shows only a small part of the shadings, the colors in it are right: the shadings have 50 000 x 50 000 points, and the
    // page is somewhere in the middle of them. The color is (x / 50000, y / 50000, 0) in the shading, multiplied by 50 (the function), or with a small
    // change of the color for the types 4 - 7.
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 0.5 sub 50 mul 0.5 add exch 0.5 sub 50 mul 0.5 add exch 0 }");
    const QByteArray decode = " /ColorSpace /DeviceRGB /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [-24900 25100 -24900 25100 0 1 0 1 0 1]";
    const std::vector<QByteArray> shadings =
    {
        "<< /ShadingType 1 /ColorSpace /DeviceRGB /Matrix [50000 0 0 50000 -24900 -24900] /Function 5 0 R >>",
        Helper::createStream("/ShadingType 4 /BitsPerFlag 8" + decode, Helper::toBytes({ 0, 0, 0, 0, 0, 0, 0, 255, 0, 255, 0, 0, 0, 255, 255, 255, 255, 0, 2, 0, 255, 0, 255, 0 })),
        Helper::createStream("/ShadingType 5 /VerticesPerRow 2" + decode, Helper::toBytes({ 0, 0, 0, 0, 0, 255, 0, 255, 0, 0, 0, 255, 0, 255, 0, 255, 255, 255, 255, 0 })),
        Helper::createStream("/ShadingType 6 /BitsPerFlag 8" + decode, Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 0, 0, 0, 0, 255, 0, 255, 255, 0, 255, 0, 0 }))
    };
    for (size_t i = 0; i < shadings.size(); ++i)
    {
        std::vector<Helper::Point> points;
        for (const QPointF& point : { QPointF(5.5, 7.5), QPointF(100.5, 100.5), QPointF(190.5, 40.5), QPointF(30.5, 185.5) })
        {
            const double scale = i == 0 ? 50.0 : 1.0;
            points.push_back({ point.x(), point.y(), { 0.5 + scale * (point.x() - 100.0) / 50000.0, 0.5 + scale * (point.y() - 100.0) / 50000.0, 0 } });
        }
        const PDFDocument document = Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh", { calculator, shadings[i] });
        const QByteArray difference = Helper::compare(document, points, 0.012);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());
        const std::vector<size_t> counts = MeshCounter::getCounts(document);
        QCOMPARE(counts.size(), size_t(1));

        // The page has 1 / 62500 of the area of the triangles of types 4 and 5. Their parts, which are out of the page, are not divided.
        const size_t maximumCount = i == 1 || i == 2 ? 1000 : 100000;
        QVERIFY2(counts[0] > 0 && counts[0] < maximumCount, qPrintable(QString("%1: %2").arg(i).arg(counts[0])));
    }
}

void ColorsAndShadingsTest::shadingLimit()
{
    // Shadings, which would have millions of triangles in the page. The number of triangles is limited, and the whole shading is painted.
    const QByteArray noise = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 1000 mul sin abs exch 1000 mul sin abs exch 1 }");
    const QByteArray decode = " /ColorSpace /DeviceRGB /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1 0 1 0 1]";

    // 300 patches over the whole page, each one with a great change of colors
    QByteArray patches;
    QByteArray triangles;
    for (int i = 0; i < 300; ++i)
    {
        patches += Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 0, 0, 255, 0, 255, 255, 255, 255, 255, 255, 0, 255 });
        triangles += Helper::toBytes({ 0, 0, 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255, 255, 255, 2, 0, 255, 0, 255, 255 });
    }

    struct TestCase
    {
        QByteArray shading;
        size_t maximumCount;    ///< The limit is 2^18 triangles, and two of them for each part of the data
    };
    const std::vector<TestCase> testCases =
    {
        { "<< /ShadingType 1 /ColorSpace /DeviceRGB /Matrix [3000000 3000000 3000000 3000100 -3000000 -3000000] /Function 5 0 R >>", 262144 + 2048 },
        { "<< /ShadingType 1 /ColorSpace /DeviceRGB /Matrix [3000 3000 3000 3100 -3000 -3000] /Function 5 0 R >>", 262144 + 2048 },
        { Helper::createStream("/ShadingType 6 /BitsPerFlag 8" + decode, patches), 262144 + 2 * 300 },
        { Helper::createStream("/ShadingType 4 /BitsPerFlag 8" + decode, triangles), 262144 + 2 * 300 }
    };
    for (size_t i = 0; i < testCases.size(); ++i)
    {
        const PDFDocument document = Helper::createDocument("/Shading << /S 6 0 R >>", "/S sh", { noise, testCases[i].shading });
        const std::vector<size_t> counts = MeshCounter::getCounts(document);
        QCOMPARE(counts.size(), size_t(1));
        QVERIFY2(counts[0] > 10000 && counts[0] <= testCases[i].maximumCount, qPrintable(QString("%1: %2").arg(i).arg(counts[0])));

        // The blue component is 1 everywhere in the shading, and the paper isn't visible
        if (i > 1)
        {
            PDFDocument drawn = document;
            const QImage image = Helper::draw(drawn, Helper::Engine::Compiled, 1);
            for (const QPointF& point : { QPointF(20.5, 30.5), QPointF(100.5, 100.5), QPointF(170.5, 120.5) })
            {
                const Helper::Color color = Helper::getColor(image, point.x(), point.y());
                QVERIFY2(Helper::isEqual(color, { point.x() / 200.0, point.y() / 200.0, 1 }, 0.06), Helper::toText(color).constData());
            }
        }
    }
}

void ColorsAndShadingsTest::shadingComparison()
{
    // The comparison of pages: two shadings with different colors in any part of the page give different
    // hashes, the same ones the same hash. The box of the page doesn't have to start in the origin.
    auto getInfo = [](const QByteArray& endColor, const QByteArray& path, const QRectF& mediaBox = QRectF(0, 0, 200, 200))
    {
        const QByteArray shading = "/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [" + endColor + "] >>";
        PDFDocument document = Helper::createDocument("/Pattern << /P << /PatternType 2 /Shading << " + shading + " >> >> >>", "/Pattern cs /P scn " + path + " re f", { });
        const PDFCMSGeneric cms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(&document, &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(&document, &activity));
        PDFRenderer renderer(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());
        PDFPrecompiledPage page;
        renderer.compile(&page, 0);
        return page.calculateGraphicPieceInfos(mediaBox, 0.001);
    };
    for (const QByteArray& path : { QByteArray("0 0 200 200"), QByteArray("150 150 40 40"), QByteArray("150 10 40 40"), QByteArray("120 180 80 20") })
    {
        const PDFPrecompiledPage::GraphicPieceInfos blue = getInfo("0 0 1", path);
        const PDFPrecompiledPage::GraphicPieceInfos green = getInfo("0 1 0", path);
        QCOMPARE(blue.size(), size_t(1));
        QVERIFY(blue[0].isShading());
        QVERIFY(blue[0].hash != green[0].hash);
        QVERIFY(blue[0].hash == getInfo("0 0 1", path)[0].hash);
    }

    const QRectF corner(120, 120, 80, 80);
    QVERIFY(getInfo("0 0 1", "150 150 40 40", corner)[0].hash != getInfo("0 1 0", "150 150 40 40", corner)[0].hash);
    QVERIFY(getInfo("0 0 1", "10 10 40 40", corner)[0].hash == getInfo("0 1 0", "10 10 40 40", corner)[0].hash);
}

void ColorsAndShadingsTest::shadingThinArea()
{
    // Thin areas filled by a shading: the pixel is painted by the part, which is covered. A rectangle of 0.3 of a point and a line of the width 0.4 have
    // this part of the opacity in one row of pixels, or in two of them together. It is the same for a gradient, triangles, and the operator sh in a thin clip.
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 200 0 200] /Range [0 1 0 1 0 1]", "{ pop pop 0 0 0 }");
    const QByteArray gradient = "<< /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [0] /C1 [0] >> >>";
    const QByteArray surface = "<< /ShadingType 1 /ColorSpace /DeviceRGB /Domain [0 200 0 200] /Function 5 0 R >>";
    struct TestCase
    {
        QByteArray content;
        double width;
    };
    const std::vector<TestCase> testCases = { { "20 100.2 100 0.3 re f", 0.3 }, { "20 99.85 100 0.3 re f", 0.3 }, { "0.4 w 20 100.5 m 120 100.5 l S", 0.4 }, { "20 100.2 100 0.3 re W n /S sh", 0.3 } };
    for (const QByteArray& shading : { gradient, surface })
    {
        for (const TestCase& testCase : testCases)
        {
            PDFDocument document = Helper::createDocument("/Shading << /S 6 0 R >> /Pattern << /P << /PatternType 2 /Shading 6 0 R >> >>", "/Pattern cs /P scn /Pattern CS /P SCN " + testCase.content, { calculator, shading });
            for (const Helper::Engine engine : Helper::getViewEngines())
            {
                const QImage image = Helper::draw(document, engine, 1);
                double covered = 0.0;
                for (int y = 95; y < 105; ++y)
                {
                    covered += 1.0 - qGreen(image.pixel(70, y)) / 255.0;
                }
                QVERIFY2(std::abs(covered - testCase.width) < 0.05, (QByteArray(Helper::getName(engine)) + ", " + testCase.content + ": " + QByteArray::number(covered)).constData());
            }
        }
    }
}

void ColorsAndShadingsTest::shadingUnderClip()
{
    // A shading under a clip has the same smoothed edge as the clipping path filled by a plain color: the edge isn't applied twice, and the
    // shading isn't lost. The shading has one color (red).
    const QByteArray path = "20.3 30.2 m 170.6 60.4 l 120.2 180.7 l 40 150 60 100 20.3 30.2 c h";
    const QByteArray shading = "/Shading << /S << /ShadingType 3 /ColorSpace /DeviceRGB /Extend [true true] /Coords [100 100 0 100 100 50] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> >> >>";
    PDFDocument plain = Helper::createDocument("", "1 0 0 rg " + path + " f", { });
    PDFDocument clipped = Helper::createDocument(shading, "q " + path + " W n /S sh Q", { });
    PDFDocument clippedWithObjects = Helper::createDocument(shading, "q " + path + " W n /S sh /S sh Q 0 0 1 rg 5 5 3 3 re f", { });
    for (const Helper::Engine engine : Helper::getViewEngines())
    {
        const QImage expected = Helper::draw(plain, engine, 1);
        const QImage image = Helper::draw(clipped, engine, 1);
        const QImage twoObjects = Helper::draw(clippedWithObjects, engine, 1);
        int edgeCount = 0;
        for (int i = 0; i < Helper::PAGE_SIZE * Helper::PAGE_SIZE; ++i)
        {
            const QPoint point(i % Helper::PAGE_SIZE, i / Helper::PAGE_SIZE);
            const int green = qGreen(expected.pixel(point));
            edgeCount += green > 20 && green < 235 ? 1 : 0;
            QVERIFY2(std::abs(qGreen(image.pixel(point)) - green) <= 12, qPrintable(QString("%1: %2 %3: %4, expected %5").arg(Helper::getName(engine)).arg(point.x()).arg(point.y()).arg(qGreen(image.pixel(point))).arg(green)));

            // The second object covers a half of the rest of the pixel, but never more than the pixel
            QVERIFY(qGreen(twoObjects.pixel(point)) <= green + 12 || point.y() >= 190);
        }
        QVERIFY(edgeCount > 100);
    }
}

void ColorsAndShadingsTest::shadingFunctions_data()
{
    QTest::addColumn<QByteArray>("shading");
    QTest::addColumn<QByteArray>("data");

    const QByteArray meshEntries = " /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1]";
    QTest::newRow("function based") << QByteArray("/ShadingType 1 /Matrix [200 0 0 200 0 0]") << QByteArray();
    QTest::newRow("axial") << QByteArray("/ShadingType 2 /Coords [0 0 200 0]") << QByteArray();
    QTest::newRow("radial") << QByteArray("/ShadingType 3 /Coords [0 100 0 0 100 200]") << QByteArray();
    QTest::newRow("free-form triangles") << QByteArray("/ShadingType 4 /BitsPerFlag 8" + meshEntries) << Helper::toBytes({ 0, 0, 0, 0, 0, 255, 0, 255, 0, 255, 255, 255, 2, 0, 255, 0 });
    QTest::newRow("lattice") << QByteArray("/ShadingType 5 /VerticesPerRow 2" + meshEntries) << Helper::toBytes({ 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255 });
    QTest::newRow("Coons patch") << QByteArray("/ShadingType 6 /BitsPerFlag 8" + meshEntries) << Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 0, 0, 255, 255 });
}

void ColorsAndShadingsTest::shadingFunctions()
{
    QFETCH(QByteArray, shading);
    QFETCH(QByteArray, data);

    // An array of functions, each one gives one component: (1 - t, 0.5 t, t) with t = x / 200. The function based shading has two inputs, the
    // other one is ignored.
    const bool isFunctionBased = shading.contains("/ShadingType 1 ");
    const QByteArray entries = isFunctionBased ? "/FunctionType 4 /Domain [0 1 0 1] /Range [0 1]" : "/FunctionType 4 /Domain [0 1] /Range [0 1]";
    const QByteArray drop = isFunctionBased ? "pop " : "";
    const std::vector<QByteArray> functions = { Helper::createStream(entries, "{ " + drop + "1 exch sub }"), Helper::createStream(entries, "{ " + drop + "0.5 mul }"), Helper::createStream(entries, "{ " + drop + "}"),
                                                Helper::createStream(entries, "{ " + drop + "pop pop pop }"), Helper::createStream(isFunctionBased ? "/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]" : "/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ pop pop pop pop }") };
    auto createDocument = [&](const QByteArray& function)
    {
        const QByteArray dictionary = shading + " /ColorSpace /DeviceRGB /Function " + function;
        std::vector<QByteArray> objects = functions;
        objects.push_back(data.isEmpty() ? "<< " + dictionary + " >>" : Helper::createStream(dictionary, data));
        return Helper::createDocument("/Shading << /S 10 0 R >>", "/S sh 0 0 1 rg 0 180 20 20 re f", objects);
    };

    std::vector<Helper::Point> points = { { 10.5, 190.5, { 0, 0, 1 } } };
    std::vector<Helper::Point> unpainted = points;
    for (const double x : { 20.5, 100.5, 180.5 })
    {
        points.push_back({ x, 100.1, { 1.0 - x / 200.0, 0.5 * x / 200.0, x / 200.0 } });
        unpainted.push_back({ x, 100.1, { 1, 1, 1 } });
    }
    std::vector<Helper::Engine> engines = Helper::getViewEngines();
    engines.push_back(Helper::Engine::Transparency);
    QByteArray difference = Helper::compare(createDocument("[5 0 R 6 0 R 7 0 R]"), points, 0.02, 1, engines);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // A function, which fails (alone, and as one of the array), and a wrong number of functions: the shading isn't painted, the rest of the page is
    for (const QByteArray& function : { QByteArray("9 0 R"), QByteArray("[5 0 R 6 0 R 8 0 R]") })
    {
        difference = Helper::compare(createDocument(function), unpainted, 0.0);
        QVERIFY2(difference.isEmpty(), (function + ": " + difference).constData());

        if (data.isEmpty())
        {
            difference = Helper::compare(createDocument(function), unpainted, 0.0, 1, { Helper::Engine::Transparency });
            QVERIFY2(difference.isEmpty(), (function + ": " + difference).constData());
        }
    }
    if (data.isEmpty())
    {
        difference = Helper::compare(createDocument("[5 0 R 6 0 R]"), unpainted, 0.0);
        QVERIFY2(difference.isEmpty(), difference.constData());
    }
}

void ColorsAndShadingsTest::shadingWithoutArea()
{
    // A matrix without an inverse maps the shading to a line, and a shading out of the page isn't visible: only the background is painted
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ pop pop 1 0 0 }");
    const QByteArray function = " /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >>";
    const QByteArray mesh = " /BitsPerFlag 8 /BitsPerCoordinate 8 /BitsPerComponent 8 /Background [0 1 0] /ColorSpace /DeviceRGB /Decode [300 400 0 100 0 1 0 1 0 1]";
    const QByteArray patch = Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0 });
    const std::vector<std::pair<QByteArray, QByteArray>> testCases =
    {
        { "[1 0 1 0 0 0]", "<< /ShadingType 1 /Background [0 1 0] /ColorSpace /DeviceRGB /Matrix [100 0 0 100 0 0] /Function 5 0 R >>" },
        { "[1 0 0 1 0 0]", "<< /ShadingType 1 /Background [0 1 0] /ColorSpace /DeviceRGB /Matrix [100 0 0 100 300 0] /Function 5 0 R >>" },
        { "[1 0 1 0 0 0]", "<< /ShadingType 2 /Background [0 1 0] /ColorSpace /DeviceRGB /Extend [true true] /Coords [0 0 100 0]" + function + " >>" },
        { "[1 0 1 0 0 0]", "<< /ShadingType 3 /Background [0 1 0] /ColorSpace /DeviceRGB /Extend [true true] /Coords [0 0 0 100 0 50]" + function + " >>" },
        { "[1 0 0 1 0 0]", Helper::createStream("/ShadingType 6" + mesh, patch) },
        { "[1 0 0 1 0 0]", Helper::createStream("/ShadingType 4" + mesh, Helper::toBytes({ 0, 0, 0, 255, 0, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255, 0, 0 })) }
    };
    std::vector<Helper::Engine> engines = Helper::getViewEngines();
    for (const auto& [matrix, shading] : testCases)
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/Pattern << /P << /PatternType 2 /Matrix " + matrix + " /Shading 6 0 R >> >>", "/Pattern cs /P scn 0 0 200 200 re f", { calculator, shading }),
                                                      { { 50.5, 50.5, { 0, 1, 0 } }, { 150.5, 0.5, { 0, 1, 0 } } }, 0.0);
        QVERIFY2(difference.isEmpty(), (shading.left(60).simplified() + ": " + difference).constData());
    }

    // The sampler of the transparency renderer with a matrix without an inverse
    const QByteArray difference = Helper::compare(Helper::createDocument("/Pattern << /P << /PatternType 2 /Matrix [1 0 1 0 0 0] /Shading 6 0 R >> >>", "/Pattern cs /P scn 0 0 200 200 re f", { calculator, testCases[2].second }),
                                                  { { 50.5, 50.5, { 0, 1, 0 } } }, 0.0, 1, { Helper::Engine::Transparency });
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void ColorsAndShadingsTest::shadingMeshNone()
{
    // 8.6.6.4 and 8.6.6.5: the shadings themselves paint nothing in the color space None, not even the background, whoever creates their mesh
    const QByteArray deviceNSpace = " /Background [1] /ColorSpace [/DeviceN [/None] /DeviceGray << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>]";
    const QByteArray space = " /Background [1] /ColorSpace [/Separation /None /DeviceGray << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>]";
    const QByteArray allSpace = " /Background [1] /ColorSpace [/Separation /All /DeviceGray << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>]";
    const QByteArray function = " /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [1] >>";
    const QByteArray mesh = " /BitsPerFlag 8 /VerticesPerRow 2 /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 200 0 200 0 1]";
    const QByteArray patch = Helper::toBytes({ 0, 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0 });
    const std::vector<std::pair<QByteArray, QByteArray>> shadings =
    {
        { "/ShadingType 1 /Matrix [200 0 0 200 0 0] /Function 5 0 R", "" },
        { "/ShadingType 2 /Coords [0 0 200 0]" + function, "" },
        { "/ShadingType 3 /Coords [100 100 0 100 100 100]" + function, "" },
        { "/ShadingType 4" + mesh, Helper::toBytes({ 0, 0, 0, 9, 0, 255, 0, 9, 0, 0, 255, 9 }) },
        { "/ShadingType 5" + mesh, Helper::toBytes({ 0, 0, 9, 255, 0, 9, 0, 255, 9, 255, 255, 9 }) },
        { "/ShadingType 6" + mesh, patch + Helper::toBytes({ 9, 9, 9, 9 }) },
        { "/ShadingType 7" + mesh, patch + Helper::toBytes({ 85, 85, 85, 170, 170, 170, 170, 85, 9, 9, 9, 9 }) }
    };
    const QByteArray surface = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1]", "{ pop }");
    for (const auto& [entries, data] : shadings)
    {
        for (const QByteArray& colorSpace : { space, deviceNSpace, allSpace })
        {
            const bool isNone = colorSpace != allSpace;
            const QByteArray dictionary = entries + colorSpace;
            const PDFDocument document = Helper::createDocument("/Shading << /S 6 0 R >>", QByteArray(), { surface, data.isEmpty() ? "<< " + dictionary + " >>" : Helper::createStream(dictionary, data) });
            const PDFMesh result = Helper::createMesh(Helper::createShading(document));
            QImage image(10, 10, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            {
                QPainter painter(&image);
                result.paint(&painter, 1.0);
            }
            QCOMPARE(result.isEmpty(), isNone);
            QCOMPARE(image.pixel(5, 5) == qRgb(255, 255, 255), isNone);
        }
    }
}

void ColorsAndShadingsTest::shadingMeshColorRounding()
{
    // The colors of triangles are rounded to 8 bits, not cut: 0.8 of the level is 1, 100.6 is 101, 200.3 is 200
    const QByteArray calculator = Helper::createStream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ pop pop 0.8 255 div 100.6 255 div 200.3 255 div }");
    QByteArray color;
    for (const double level : { 0.8, 100.6, 200.3 })
    {
        const int value = qRound(level * 257.0);
        color += Helper::toBytes({ value >> 8, value & 0xFF });
    }
    const QByteArray entries = " /VerticesPerRow 2 /BitsPerFlag 8 /BitsPerCoordinate 16 /BitsPerComponent 16 /ColorSpace /DeviceRGB /Decode [0 200 0 200 0 1 0 1 0 1]";
    auto createPoints = [](std::initializer_list<int> values)
    {
        QByteArray result;
        for (const int value : values)
        {
            result += Helper::toBytes({ value, value });
        }
        return result;
    };
    const QByteArray flag = Helper::toBytes({ 0 });
    const std::vector<QByteArray> shadings =
    {
        "<< /ShadingType 1 /ColorSpace /DeviceRGB /Matrix [200 0 0 200 0 0] /Function 5 0 R >>",
        Helper::createStream("/ShadingType 4" + entries, flag + createPoints({ 0, 0 }) + color + flag + createPoints({ 255, 0 }) + color + flag + createPoints({ 0, 255 }) + color),
        Helper::createStream("/ShadingType 5" + entries, createPoints({ 0, 0 }) + color + createPoints({ 255, 0 }) + color + createPoints({ 0, 255 }) + color + createPoints({ 255, 255 }) + color),
        Helper::createStream("/ShadingType 6" + entries, flag + createPoints({ 0, 0, 0, 85, 0, 170, 0, 255, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0 }) + color.repeated(4))
    };
    for (size_t i = 0; i < shadings.size(); ++i)
    {
        const PDFMesh mesh = Helper::createMesh(Helper::createShading(Helper::createDocument("/Shading << /S 6 0 R >>", QByteArray(), { calculator, shadings[i] })));
        QVERIFY(!mesh.getTriangles().empty());
        for (const PDFMesh::Triangle& triangle : mesh.getTriangles())
        {
            QCOMPARE(triangle.color, qRgb(1, 101, 200));
        }
    }
}

void ColorsAndShadingsTest::shadingMeshOfManyParts()
{
    // More parts of the data than MAXIMUM_TRIANGLE_COUNT: none of them is divided, and none of them is lost. A lattice
    // of 400 x 400 vertices has 2 x 399 x 399 triangles. The colors of neighbors are black and white.
    QByteArray vertices;
    for (int row = 0; row < 400; ++row)
    {
        for (int column = 0; column < 400; ++column)
        {
            const int x = column * 65535 / 399;
            const int y = row * 65535 / 399;
            vertices += Helper::toBytes({ x >> 8, x & 0xFF, y >> 8, y & 0xFF, (row + column) % 2 ? 255 : 0 });
        }
    }
    const QByteArray lattice = Helper::createStream("/ShadingType 5 /VerticesPerRow 400 /BitsPerCoordinate 16 /BitsPerComponent 8 /ColorSpace /DeviceGray /Decode [0 200 0 200 0 1]", vertices);
    const PDFMesh latticeMesh = Helper::createMesh(Helper::createShading(Helper::createDocument("/Shading << /S 5 0 R >>", QByteArray(), { lattice })));
    QCOMPARE(latticeMesh.getTriangles().size(), size_t(2 * 399 * 399));

    // 140 000 patches folded over themselves (a "bow tie" with crossed edges): two triangles for each of them. Coordinates and colors have one bit, so
    // the patch has 4 + 24 + 4 bits: the flag 0, the points, the colors.
    // Points 1 - 4 go from (0, 0) to (0, 1), 7 is (1, 0) and 10 is (1, 1).
    const QByteArray patch = Helper::toBytes({ 0x00, 0x55, 0x1A, 0xB5 });
    const QByteArray patches = Helper::createStream("/ShadingType 6 /BitsPerFlag 4 /BitsPerCoordinate 1 /BitsPerComponent 1 /ColorSpace /DeviceGray /Decode [0 200 0 200 0 1]", patch.repeated(140000));
    const PDFPatternPtr pattern = Helper::createShading(Helper::createDocument("/Shading << /S 5 0 R >>", QByteArray(), { patches }));
    QCOMPARE(Helper::createMesh(pattern).getTriangles().size(), size_t(2 * 140000));

    // The limit of the caller: refused, also if it is exceeded by the smallest number of triangles in the data
    for (const QByteArray& type : { QByteArray("4"), QByteArray("5 /VerticesPerRow 2"), QByteArray("6"), QByteArray("7") })
    {
        PDFMeshLimit limit;
        limit.maximumTriangleCount = 100;
        const QByteArray data = Helper::createStream("/ShadingType " + type + " /BitsPerFlag 8 /BitsPerCoordinate 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /Decode [0 200 0 200 0 1]", QByteArray(10000, char(0)));
        QVERIFY(Helper::createMesh(Helper::createShading(Helper::createDocument("/Shading << /S 5 0 R >>", QByteArray(), { data })), &limit).isEmpty());
        QVERIFY(limit.isExceeded);
    }

    // Two triangles of a lattice are within the limit, but their colors go from black to white over the whole page (200 points), so they are
    // divided to more than 100 parts. With a higher limit the mesh is created.
    const QByteArray cell = Helper::createStream("/ShadingType 5 /VerticesPerRow 2 /BitsPerCoordinate 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /Decode [0 200 0 200 0 1]",
                                                 Helper::toBytes({ 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 255, 255 }));
    for (const size_t maximumTriangleCount : { size_t(100), size_t(1000000) })
    {
        PDFMeshLimit limit;
        limit.maximumTriangleCount = maximumTriangleCount;
        const PDFMesh mesh = Helper::createMesh(Helper::createShading(Helper::createDocument("/Shading << /S 5 0 R >>", QByteArray(), { cell })), &limit);
        QCOMPARE(limit.isExceeded, maximumTriangleCount == 100);
        QCOMPARE(mesh.isEmpty(), maximumTriangleCount == 100);
    }
}

void ColorsAndShadingsTest::shadingPatchShapes()
{
    const QByteArray entries = "/ShadingType 6 /BitsPerCoordinate 8 /BitsPerComponent 8 /BitsPerFlag 8 /ColorSpace /DeviceRGB /Decode [0 255 0 255 0 1 0 1 0 1]";
    const QByteArray colors = Helper::toBytes({ 255, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 255 });
    const Helper::Color white = { 1, 1, 1 };

    // The control points of the edges in the direction u go 20, 140, 60, 180, so back and forth, but the edge itself goes only forth: x = 20 + 360 u (1 - u)^2 + 120 u^2 (1 - u) +
    // 160 u^3, so the patch isn't folded. The color is by u: x(0.25) = 78.4, x(0.5) = 100, x(0.75) = 121.6.
    const QByteArray straight = Helper::toBytes({ 0, 20, 20, 20, 73, 20, 127, 20, 180, 140, 180, 60, 180, 180, 180, 180, 127, 180, 73, 180, 20, 60, 20, 140, 20 });
    std::vector<Helper::Point> points = { { 15.5, 100.5, white }, { 185.5, 100.5, white } };
    for (const double u : { 0.05, 0.25, 0.5, 0.75, 0.95 })
    {
        points.push_back({ 20.0 + 360.0 * u * (1 - u) * (1 - u) + 120.0 * u * u * (1 - u) + 160.0 * u * u * u, 100.5, { 1.0 - u, 0, u } });
    }
    QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { Helper::createStream(entries, straight + colors) }), points, 0.03, 4);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // The edge 1 - 4 is a loop from the point (100, 100) back to it with the control points (20, 180) and (180, 180), its top is in
    // the height 100 + 0.75 * 80 = 160. All other points are (100, 100). The patch fills the loop.
    QByteArray loop = Helper::toBytes({ 0, 100, 100, 20, 180, 180, 180 });
    for (int i = 0; i < 9; ++i)
    {
        loop += Helper::toBytes({ 100, 100 });
    }
    const Helper::Color red = { 1, 0, 0 };
    difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { Helper::createStream(entries, loop + colors.left(3) + colors.left(3) + colors.left(6)) }),
                                 { { 100.1, 110.5, red }, { 100.1, 140.5, red }, { 100.1, 159.5, red }, { 100.1, 160.5, white }, { 100.1, 95.5, white }, { 60.5, 130.5, white } }, 0.0, 4);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // A small patch, which is divided only because its edge isn't straight: (x, y) becomes (98 + x / 50, 98 + y / 50). The edge 1 - 4 is the point A = (82, 140), the
    // opposite one is the loop from above, and lines go from A to the loop, so the patch isn't folded. Both triangles of the corners have no area, but
    // the middle of the loop is (100, 160), so the triangle A, (100, 100), (100, 160) is painted.
    QByteArray smallEntries = entries;
    smallEntries.replace("/Decode [0 255 0 255", "/Decode [98 103.1 98 103.1");
    const QByteArray smallLoop = Helper::toBytes({ 0, 82, 140, 82, 140, 82, 140, 82, 140, 88, 127, 94, 113, 100, 100, 180, 180, 20, 180, 100, 100, 94, 113, 88, 127 });
    difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh", { Helper::createStream(smallEntries, smallLoop + colors.left(3) + colors.left(3) + colors.left(6)) }),
                                 { { 99.85, 100.8, red }, { 99.85, 101.5, white }, { 99.4, 100.8, white } }, 0.0, 8);
    QVERIFY2(difference.isEmpty(), difference.constData());

    // It has two triangles, and one of them is divided once. The edge, which is a point, is no fold, so the patch isn't divided into rows.
    const PDFMesh smallMesh = Helper::createMesh(Helper::createShading(Helper::createDocument("/Shading << /S 5 0 R >>", QByteArray(), { Helper::createStream(smallEntries, smallLoop + colors.left(3) + colors.left(3) + colors.left(6)) })));
    QCOMPARE(smallMesh.getTriangles().size(), size_t(3));
}

void ColorsAndShadingsTest::shadingInvalidData()
{
    // Data, which don't contain the declared parts, are refused, and the rest of the page is painted: triangles without the end of the first one after
    // another flag, a lattice with one row, patches without a first one (the flag 1), no patches
    const QByteArray entries = " /VerticesPerRow 2 /BitsPerFlag 8 /BitsPerCoordinate 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /Decode [0 200 0 200 0 1]";
    const std::vector<QByteArray> shadings =
    {
        Helper::createStream("/ShadingType 4" + entries, Helper::toBytes({ 0, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 0, 0, 0 })),
        Helper::createStream("/ShadingType 5" + entries, Helper::toBytes({ 0, 0, 0, 255, 0, 0 })),
        Helper::createStream("/ShadingType 6" + entries, Helper::toBytes({ 1, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 9, 9 })),
        Helper::createStream("/ShadingType 7" + entries, Helper::toBytes({ 2, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 85, 85, 85, 170, 170, 170, 170, 85, 9, 9 })),
        Helper::createStream("/ShadingType 7" + entries, Helper::toBytes({ 3, 85, 255, 170, 255, 255, 255, 255, 170, 255, 85, 255, 0, 170, 0, 85, 0, 85, 85, 85, 170, 170, 170, 170, 85, 9, 9 })),
        Helper::createStream("/ShadingType 6" + entries, QByteArray()),
        Helper::createStream("/ShadingType 7" + entries, QByteArray())
    };
    std::vector<Helper::Engine> engines = Helper::getViewEngines();
    engines.push_back(Helper::Engine::Transparency);
    for (size_t i = 0; i < shadings.size(); ++i)
    {
        const QByteArray difference = Helper::compare(Helper::createDocument("/Shading << /S 5 0 R >>", "/S sh 0 0 1 rg 0 0 50 50 re f", { shadings[i] }), { { 25.5, 25.5, { 0, 0, 1 } }, { 60.5, 60.5, { 1, 1, 1 } } }, 0.0, 1, engines);
        QVERIFY2(difference.isEmpty(), (QByteArray::number(int(i)) + ": " + difference).constData());
    }
}

QTEST_MAIN(ColorsAndShadingsTest)

#include "tst_colorsandshadingstest.moc"
