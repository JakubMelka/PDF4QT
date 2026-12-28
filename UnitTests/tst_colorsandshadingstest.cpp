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
#include "pdfpainter.h"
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
    void geometryRange();

    void labColors_data();
    void labColors();
    void labImages();
    void indexedImageDecode();
    void jpeg2000Decode();
    void whitePoint();
    void colorSpaceTransform();
    void genericTransferFunction();
    void bradfordAdaptation();

    void softMaskOverMask();
    void softMaskValues();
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
    void shadingFunctionOfParameter();
    void shadingNone();
    void shadingOverlap();
    void shadingInClipAndBlendMode();
    void shadingSmallGradient();
    void shadingWithoutFunction();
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
            // The generic conversion of DeviceCMYK of the library
            rgb = { (1 - color[0]) * (1 - color[3]), (1 - color[1]) * (1 - color[3]), (1 - color[2]) * (1 - color[3]) };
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
    }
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

void ColorsAndShadingsTest::shadingNone()
{
    // 8.6.6.4: the colorant None never produces any visible output
    const QByteArray space = "[/Separation /None /DeviceGray << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>]";
    const QByteArray shading = "/Shading << /S << /ShadingType 2 /ColorSpace " + space + " /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [1] >> >> >>";
    const QByteArray difference = Helper::compare(Helper::createDocument(shading, "/S sh", { }), { { 100.5, 100.5, { 1, 1, 1 } } }, 0.0);
    QVERIFY2(difference.isEmpty(), difference.constData());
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

QTEST_MAIN(ColorsAndShadingsTest)

#include "tst_colorsandshadingstest.moc"
