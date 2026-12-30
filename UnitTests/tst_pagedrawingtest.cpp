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

// The drawing of a page by the engines of the normal view (the shared content processor, PDFPainter,
// PDFPrecompiledPage and the paint engine of Blend2D). Each page is written in the test itself, it is drawn directly
// by QPainter, from the compiled page by QPainter, and from the compiled page by Blend2D, and the colors are compared
// with those computed from ISO 32000-2. A page has 200 x 200 points and it is drawn on white paper, usually to 200 x 200
// pixels, so the pixel in the column x and the row 199 - y is the square of the page from (x, y) to (x + 1, y + 1).
//
// The colors: the source over the backdrop of the alpha 1 is C = (1 - a) * Cb + a * Cs (11.3.3, blend mode Normal), so a red
// object (1 0 0) with the alpha 0.5 over the white paper is (1, 0.5, 0.5).
//
// The features, which QPainter does not have (soft masks, transparency groups), are tested by what the content
// processor tells to its descendant, and by PDFTransparencyRenderer.

#include <QtTest>

#include "pdfannotation.h"
#include "pdfblpainter.h"
#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfdocument.h"
#include "pdfdocumentreader.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfpagecontentprocessor.h"
#include "pdfpainter.h"
#include "pdfpainterutils.h"
#include "pdfpattern.h"
#include "pdfrenderer.h"
#include "pdftextlayout.h"
#include "pdftransparencyrenderer.h"
#include "truetypetestfonts.h"

#include <QBuffer>
#include <QColor>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPen>
#include <QPicture>
#include <QPixmap>

#include <cmath>
#include <functional>
#include <random>
#include <vector>

using namespace pdf;

/// An object of the page document: a dictionary, or a stream
struct PageObject
{
    static PageObject dictionary(QByteArray content) { return { std::move(content), QByteArray(), false }; }
    static PageObject stream(QByteArray entries, QByteArray content) { return { std::move(entries), std::move(content), true }; }

    /// A form XObject with the box of the whole page
    static PageObject form(QByteArray entries, QByteArray content) { return stream("/Type /XObject /Subtype /Form /BBox [0 0 200 200] " + entries, std::move(content)); }

    /// An image XObject, its samples are in hexadecimal digits
    static PageObject image(QByteArray entries, QByteArray content) { return stream("/Type /XObject /Subtype /Image /Filter /ASCIIHexDecode " + entries, std::move(content)); }

    /// A tiling pattern, whose cells touch each other
    static PageObject tiling(int size, QByteArray entries, QByteArray content)
    {
        const QByteArray number = QByteArray::number(size);
        return stream("/PatternType 1 /TilingType 1 /BBox [0 0 " + number + " " + number + "] /XStep " + number + " /YStep " + number + " " + entries, std::move(content));
    }

    QByteArray entries;
    QByteArray content;
    bool isStream = false;
};

/// A page: its resources, its content, and the other objects of the document (the first one is 5 0 R)
struct TestPage
{
    QByteArray resources;
    QByteArray content;
    std::vector<PageObject> objects;
};

/// Expected color of the page around the point
struct TestColor
{
    double x = 0.0;
    double y = 0.0;
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
};

enum class TestEngine
{
    Direct,         ///< PDFPainter on an image
    Compiled,       ///< PDFPrecompiledPage by QPainter on an image
    Blend2D,        ///< PDFPrecompiledPage by QPainter on PDFBLPaintDevice, one thread
    Blend2DThreads  ///< The same with more threads
};

static constexpr TestEngine TEST_ENGINES[] = { TestEngine::Direct, TestEngine::Compiled, TestEngine::Blend2D, TestEngine::Blend2DThreads };

/// Documents, drawing and comparing of pages (static members only)
class PageDrawingTestHelper
{
public:
    PageDrawingTestHelper() = delete;

    static constexpr int PAGE_SIZE = 200;

    /// A clip by a hexagon with the vertices (100, 10), (190, 60), (190, 140), (100, 190), (10, 140), (10, 60)
    static constexpr const char* HEXAGON_CLIP = "100 10 m 190 60 l 190 140 l 100 190 l 10 140 l 10 60 l h W n ";

    /// Shading type 2 of the constant color red from x = 0 to x = 200
    static constexpr const char* RED_SHADING = "/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [1 0 0] >> ";

    static const char* getEngineName(TestEngine engine)
    {
        switch (engine)
        {
            case TestEngine::Direct:
                return "direct";
            case TestEngine::Compiled:
                return "compiled";
            case TestEngine::Blend2D:
                return "Blend2D";
            default:
                return "Blend2D with threads";
        }
    }

    static PDFDocument createDocument(const TestPage& page)
    {
        std::vector<QByteArray> objects;
        auto createStream = [](const QByteArray& entries, const QByteArray& content)
        {
            return QByteArray("<< " + entries + " /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");
        };
        objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
        objects.push_back("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R /Resources << " + page.resources + " >> /Group << /S /Transparency /CS /DeviceRGB >> >>");
        objects.push_back(createStream(QByteArray(), page.content));
        for (const PageObject& object : page.objects)
        {
            objects.push_back(object.isStream ? createStream(object.entries, object.content) : object.entries);
        }

        QByteArray data = "%PDF-1.7\n";
        QByteArray table = "0000000000 65535 f \n";
        for (size_t i = 0; i < objects.size(); ++i)
        {
            table += QByteArray::number(data.size()).rightJustified(10, '0') + " 00000 n \n";
            data += QByteArray::number(int(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }
        const QByteArray tablePosition = QByteArray::number(data.size());
        const QByteArray size = QByteArray::number(int(objects.size() + 1));
        data += "xref\n0 " + size + "\n" + table + "trailer\n<< /Size " + size + " /Root 1 0 R >>\nstartxref\n" + tablePosition + "\n%%EOF\n";

        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
        PDFDocument document = reader.readFromBuffer(data);
        if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
        {
            qFatal("Document of the test is wrong.");
        }
        return document;
    }

    /// Everything needed to process a page
    class Context
    {
    public:
        explicit Context(const PDFDocument* document) :
            document(document),
            page(document->getCatalog()->getPage(0)),
            fontCache(32, 32),
            activity(document, OCUsage::View, nullptr)
        {
            fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(document), &activity));
            iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(document), &activity));
        }

        const PDFDocument* document;
        const PDFPage* page;
        PDFCMSGeneric cms;
        PDFFontCache fontCache;
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity;
    };

    /// Draws the page on white paper
    /// \param document Document
    /// \param engine Engine
    /// \param size Size of the image, the whole page is drawn to it
    static QImage draw(const PDFDocument& document, TestEngine engine, QSize size = QSize(PAGE_SIZE, PAGE_SIZE))
    {
        Context context(&document);
        const PDFRenderer::Features features = PDFRenderer::Features(PDFRenderer::Antialiasing | PDFRenderer::TextAntialiasing | PDFRenderer::SmoothImages);
        const PDFRenderer renderer(&document, &context.fontCache, &context.iccProfileCache, &context.cms, &context.activity, features, PDFMeshQualitySettings());
        const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(context.page, QRect(QPoint(0, 0), size));

        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);

        if (engine == TestEngine::Direct)
        {
            QPainter painter(&image);
            renderer.render(&painter, QRectF(QPointF(0, 0), size), 0);
            return image;
        }

        PDFPrecompiledPage compiledPage;
        renderer.compile(&compiledPage, 0);
        if (engine == TestEngine::Compiled)
        {
            QPainter painter(&image);
            compiledPage.draw(&painter, context.page->getCropBox(), matrix, features, 1.0);
        }
        else
        {
            PDFBLPaintDevice device(image, engine == TestEngine::Blend2DThreads);
            QPainter painter(&device);
            painter.fillRect(QRect(QPoint(0, 0), size), Qt::white);
            compiledPage.draw(&painter, context.page->getCropBox(), matrix, features, 1.0);
        }
        return image;
    }

    /// Draws the page by PDFTransparencyRenderer
    static QImage drawTransparency(const PDFDocument& document, QList<PDFRenderError>* errors = nullptr)
    {
        Context context(&document);
        const QSize size(PAGE_SIZE, PAGE_SIZE);
        PDFInkMapper inkMapper(nullptr, &document);
        PDFTransparencyRenderer renderer(context.page, &document, &context.fontCache, &context.iccProfileCache, &context.cms, &context.activity, &inkMapper, PDFTransparencyRendererSettings(),
                                         PDFRenderer::createPagePointToDevicePointMatrix(context.page, QRect(QPoint(0, 0), size)));
        renderer.beginPaint(size);
        const QList<PDFRenderError> renderErrors = renderer.processContents();
        renderer.endPaint();
        if (errors)
        {
            *errors = renderErrors;
        }
        return renderer.toImage(false, true, PDFRGB{ 1.0f, 1.0f, 1.0f });
    }

    /// Color of the pixel, which contains the point of the page
    static QColor getColor(const QImage& image, double x, double y)
    {
        const int column = qBound(0, int(std::floor(x * image.width() / PAGE_SIZE)), image.width() - 1);
        const int row = qBound(0, image.height() - 1 - int(std::floor(y * image.height() / PAGE_SIZE)), image.height() - 1);
        return QColor::fromRgba(image.pixel(column, row));
    }

    /// Compares the colors of the image, the difference is at most \p tolerance (the default is three steps of 255: the
    /// rounding of the alpha, of the color and of the result)
    /// \returns Description of the wrong colors, empty = all are right
    static QByteArray compare(const QImage& image, const std::vector<TestColor>& colors, double tolerance = 3.0 / 255.0)
    {
        QByteArray result;
        for (const TestColor& expected : colors)
        {
            const QColor color = getColor(image, expected.x, expected.y);
            if (std::abs(color.redF() - expected.red) > tolerance + 1e-6 || std::abs(color.greenF() - expected.green) > tolerance + 1e-6 || std::abs(color.blueF() - expected.blue) > tolerance + 1e-6)
            {
                result += QString::asprintf(" (%g, %g) is %.3f %.3f %.3f, expected %.3f %.3f %.3f;", expected.x, expected.y, color.redF(), color.greenF(), color.blueF(), expected.red, expected.green, expected.blue).toLatin1();
            }
        }
        return result;
    }

    /// Draws the page by all engines and compares the colors
    static QByteArray check(const TestPage& page, const std::vector<TestColor>& colors, double tolerance = 3.0 / 255.0)
    {
        const PDFDocument document = createDocument(page);
        QByteArray result;
        for (const TestEngine engine : TEST_ENGINES)
        {
            const QByteArray difference = compare(draw(document, engine), colors, tolerance);
            if (!difference.isEmpty())
            {
                result += QByteArray("\n") + getEngineName(engine) + ":" + difference;
            }
        }
        return result;
    }

    /// Area covered by the ink (in pixels): the sum of 1 - green over the pixels of the rectangle. The objects are red or
    /// black, so it is the sum of the coverages of the pixels.
    /// \param rect Rectangle in pixels
    static double getInk(const QImage& image, QRect rect)
    {
        rect = rect.intersected(image.rect());
        double ink = 0.0;
        for (int row = rect.top(); row <= rect.bottom(); ++row)
        {
            for (int column = rect.left(); column <= rect.right(); ++column)
            {
                ink += 1.0 - qGreen(image.pixel(column, row)) / 255.0;
            }
        }
        return ink;
    }

    /// The embedded TrueType font /T of the page (LiberationSans of the resources of the library): the objects from \p index
    static std::vector<PageObject> createFont(int index)
    {
        QFile file(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
        if (!file.open(QFile::ReadOnly))
        {
            qFatal("The font of the library is missing.");
        }
        return createFont(index, file.readAll(), "600 ");
    }

    /// A font of the font program \p data (TrueType), all of its characters have the width \p width
    static std::vector<PageObject> createFont(int index, const QByteArray& data, const QByteArray& width)
    {
        const QByteArray descriptor = QByteArray::number(index + 1);
        const QByteArray fontFile = QByteArray::number(index + 2);
        QByteArray widths;
        for (int code = 32; code <= 126; ++code)
        {
            widths += width;
        }
        return { PageObject::dictionary("<< /Type /Font /Subtype /TrueType /BaseFont /LiberationSans /FirstChar 32 /LastChar 126 /Widths [" + widths + "] /Encoding /WinAnsiEncoding /FontDescriptor " + descriptor + " 0 R >>"),
                 PageObject::dictionary("<< /Type /FontDescriptor /FontName /LiberationSans /Flags 32 /FontBBox [-544 -303 1302 980] /ItalicAngle 0 /Ascent 905 /Descent -212 /CapHeight 729 /StemV 80 /FontFile2 " + fontFile + " 0 R >>"),
                 PageObject::stream(QByteArray(), data) };
    }

    /// A TrueType font of 1000 units, whose contours overlap: "A" are the squares 100 - 700 and 300 - 900 of the same direction, and
    /// the square 150 - 250 of the opposite one, "B" is the second square, "C" the first square of the opposite direction
    static QByteArray createOverlappingFont()
    {
        using Fonts = pdftest::TrueTypeTestFonts;
        auto reversed = [](std::vector<Fonts::Point> contour)
        {
            std::reverse(contour.begin(), contour.end());
            return contour;
        };

        const std::vector<Fonts::Point> first = Fonts::createRectangleContour(100, 100, 700, 700);
        const std::vector<Fonts::Point> second = Fonts::createRectangleContour(300, 300, 900, 900);
        Fonts::Description description;
        description.glyphs.resize(4);
        description.glyphs[1].contours = { first, second, reversed(Fonts::createRectangleContour(150, 150, 250, 250)) };
        description.glyphs[2].contours = { second };
        description.glyphs[3].contours = { reversed(first) };
        // The left side bearing is the left side of the box, so the outline is not moved
        description.glyphs[1].leftSideBearing = 100;
        description.glyphs[2].leftSideBearing = 300;
        description.glyphs[3].leftSideBearing = 100;
        Fonts::Tables tables = Fonts::createTables(description);
        tables["cmap"] = Fonts::createCmapTable({ { 'A', 1 }, { 'B', 2 }, { 'C', 3 } });
        return Fonts::createFontFile(tables);
    }

    /// A Type 3 font with the glyph "a", the unit square of the glyph space is the unit square of the text space
    static PageObject createType3Font(QByteArray procedureReference, QByteArray resources = QByteArray())
    {
        return PageObject::dictionary("<< /Type /Font /Subtype /Type3 /FontBBox [0 0 1 1] /FontMatrix [1 0 0 1 0 0] /FirstChar 97 /LastChar 97 /Widths [1] /Encoding << /Type /Encoding /Differences [97 /a] >> "
                                      "/CharProcs << /a " + procedureReference + " >> /Resources << " + resources + " >> >>");
    }
};

using Helper = PageDrawingTestHelper;

/// Records what the content processor tells to its descendant
class RecordingProcessor : public PDFPageContentProcessor
{
    using BaseClass = PDFPageContentProcessor;

public:
    explicit RecordingProcessor(Helper::Context* context) :
        BaseClass(context->page, context->document, &context->fontCache, &context->iccProfileCache, &context->cms, &context->activity, QTransform(), PDFMeshQualitySettings())
    {

    }

    using Painting = PDFTilingPatternPainting;

    struct Group
    {
        bool hasColorSpace = false;
        bool isIsolated = false;
        PDFReal alpha = 0.0;
    };

    QStringList events;
    std::vector<QTransform> softMaskMatrices;                   ///< Matrix at each change of the soft mask (an identity without a mask)
    std::vector<bool> softMaskPresences;
    std::vector<Group> groups;
    std::vector<PDFTilingPatternPainting> tilingPatterns;
    std::vector<QPainterPath> clips;
    std::vector<QPainterPath> strokes;
    int textClipCount = 0;

protected:
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override
    {
        Q_UNUSED(fillRule);
        QString event = QString("paint%1%2%3").arg(fill ? " fill" : "", stroke ? " stroke" : "", text ? " text" : "");
        event += QString(" w%1 ca%2").arg(getGraphicState()->getLineWidth()).arg(getGraphicState()->getAlphaFilling());
        events << event;
        if (stroke)
        {
            strokes.push_back(path);
        }
    }

    virtual void performBeginFillAndStroke(bool text) override { events << (text ? "begin B text" : "begin B"); }
    virtual void performEndFillAndStroke(bool text) override { events << (text ? "end B text" : "end B"); }

    virtual void performBeginTilingPattern(const PDFTilingPatternPainting& painting) override
    {
        events << QString("begin pattern%1 a%2").arg(painting.stroke ? " stroke" : "").arg(painting.alpha);
        tilingPatterns.push_back(painting);
    }

    virtual void performEndTilingPattern(const PDFTilingPatternPainting& painting) override
    {
        events << QString("end pattern a%1 ca%2").arg(painting.alpha).arg(getGraphicState()->getAlphaFilling());
    }

    virtual void performMeshPainting(const PDFMesh& mesh) override
    {
        Q_UNUSED(mesh);
        events << "mesh";
    }

    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override
    {
        events << (fillRule == Qt::WindingFill ? "clip" : "clip even-odd");
        clips.push_back(getCurrentWorldMatrix().map(path));
    }

    virtual void performTextClipping(const QPainterPath& path, Qt::FillRule fillRule) override
    {
        ++textClipCount;
        BaseClass::performTextClipping(path, fillRule);
    }

    virtual void performClipEverything() override { events << "clip everything"; }

    virtual void performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override
    {
        if (order == ProcessOrder::BeforeOperation)
        {
            groups.push_back(Group{ bool(transparencyGroup.colorSpacePointer), transparencyGroup.isolated, getGraphicState()->getAlphaFilling() });
        }
    }

    virtual void performUpdateGraphicsState(const PDFPageContentProcessorState& state) override
    {
        if (state.getStateFlags().testFlag(PDFPageContentProcessorState::StateSoftMask))
        {
            softMaskMatrices.push_back(state.getSoftMaskMatrix());
            softMaskPresences.push_back(state.getSoftMask() != nullptr);
        }
        BaseClass::performUpdateGraphicsState(state);
    }
};

class PageDrawingTest : public QObject
{
    Q_OBJECT

public:
    /// The fonts and the pixmaps need QGuiApplication, no window is shown
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    // The pages with expected colors, drawn by all engines
    void colors_data();
    void colors();

    // Areas of thin lines, thin shapes and clips
    void coveredArea_data();
    void coveredArea();
    void wideLines_data();
    void wideLines();
    void wideLineOnVectorDevice();
    void smallTextIsNotWidened();
    void strokeOfFilledText();
    void thinPatternAreas_data();
    void thinPatternAreas();
    void onlyObjectOfClip_data();
    void onlyObjectOfClip();
    void clipIsSmoothedOnce();
    void textClip_data();
    void textClip();
    void textClipOfManyGlyphs();
    void glyphOutlines_data();
    void glyphOutlines();

    // What the content processor tells to its descendant
    void fillAndStrokeHooks_data();
    void fillAndStrokeHooks();
    void tilingPatternHooks();
    void clippingHooks_data();
    void clippingHooks();
    void pathOperators_data();
    void pathOperators();
    void suppressedKinds_data();
    void suppressedKinds();
    void renderingIntentInUncoloredPattern();
    void initialRenderingIntent();
    void softMaskMatrix();
    void transparencyGroupColorSpace_data();
    void transparencyGroupColorSpace();
    void textClipIsCollected();
    void patternCellInsideTextObject();
    void emptyClipByDefault();
    void tilingPatternDrawsItself_data();
    void tilingPatternDrawsItself();
    void tilingPatternsNestedTooDeeply();
    void visibleTilingCells_data();
    void visibleTilingCells();
    void visibleTilingCellsOfHugeNumbers();

    // Only the visible cells of a tiling pattern are painted, the picture is the same
    void visibleTilingCellsPicture_data();
    void visibleTilingCellsPicture();
    void hostileNumbers_data();
    void hostileNumbers();
    void randomPages_data();
    void randomPages();
    void manyDashesAndSubpaths();
    void manyClips_data();
    void manyClips();
    void largeShapesOnVectorDevice();
    void imageInStrips_data();
    void imageInStrips();
    void thinShadingInItsClip();
    void noiseIsAveragedOnCompiledPage_data();
    void noiseIsAveragedOnCompiledPage();
    void magnifiedStencilMaskOfPattern_data();
    void magnifiedStencilMaskOfPattern();

    // A stencil mask, whose shape is too complex for a path, painted by a pattern
    void noisyStencilMask_data();
    void noisyStencilMask();
    void noisyStencilMaskIsReduced();
    void noisyStencilMaskIsAveraged_data();
    void noisyStencilMaskIsAveraged();
    void noisyStencilMaskWithoutImage_data();
    void noisyStencilMaskWithoutImage();

    // The same features in PDFTransparencyRenderer
    void transparencyRenderer_data();
    void transparencyRenderer();

    // PDFPrecompiledPage and PDFPainter used by others than the page view
    void mergedClips_data();
    void mergedClips();
    void unbalancedRestoreInCompiledPage();
    void realTextInNone();
    void annotationWithConvertedColors();

    // The paint engine of Blend2D used by a painter directly
    void blendEngineLines();
    void blendEngineTiledPixmap();
    void blendEngineManyClips();
    void blendEngineManyObjectsUnderClip();
    void blendEngineClipOfAnotherParent();
    void blendEngineMiterUnderClip();
    void blendEngineOpacityUnderClip();

    // PDFPainterHelper
    void vectorDeviceKeepsWidth();

    // PDFDeviceGeometry
    void penWidth_data();
    void penWidth();
    void dashes_data();
    void dashes();
    void dashesOnCurve();
    void dashCountIsLimited();
    void thinAreas_data();
    void thinAreas();

private:
    static void addAlphaRows();
    static TestPage createHostilePage(const QByteArray& content);
    static QByteArray drawHostilePage(const QByteArray& content);
    static void addColorRows();
    static void addLineRows();
    static void addClipRows();
    static void addPatternRows();
    static void addPathRows();

    static void addRow(const char* name, TestPage page, std::vector<TestColor> colors);
};

Q_DECLARE_METATYPE(TestPage)
Q_DECLARE_METATYPE(std::vector<TestColor>)

void PageDrawingTest::addRow(const char* name, TestPage page, std::vector<TestColor> colors)
{
    QTest::newRow(name) << std::move(page) << std::move(colors);
}

void PageDrawingTest::colors_data()
{
    QTest::addColumn<TestPage>("page");
    QTest::addColumn<std::vector<TestColor>>("colors");

    addAlphaRows();
    addColorRows();
    addLineRows();
    addClipRows();
    addPatternRows();
    addPathRows();
}

void PageDrawingTest::colors()
{
    QFETCH(TestPage, page);
    QFETCH(std::vector<TestColor>, colors);

    const QByteArray difference = Helper::check(page, colors);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::addAlphaRows()
{
    const QByteArray states = "/ExtGState << /F << /ca 0.5 /CA 1 >> /S << /CA 0.5 /ca 1 >> /B << /ca 0.5 /CA 0.5 >> /O << /ca 1 /CA 1 >> /M << /BM /Multiply >> >> ";
    const QByteArray redImage = "/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceRGB";
    const QByteArray group = "/Group << /S /Transparency >> ";
    const QByteArray isolatedGroup = "/Group << /S /Transparency /I true >> ";
    const QByteArray xobjects = "/XObject << /X 5 0 R /Y 6 0 R >> ";

    // ISO 32000-2, 11.6.4.4: CA is the alpha of a stroke, ca the alpha of all the others: red of 0.5 over white is
    // (1, 0.5, 0.5)
    addRow("alpha of a stroke", { states, "/S gs 1 0 0 RG 40 w 20 100 m 180 100 l S", {} }, { { 100, 100, 1, 0.5, 0.5 } });
    addRow("alpha of a dashed stroke", { states, "/S gs 1 0 0 RG 40 w [80 20] 0 d 20 100 m 180 100 l S", {} }, { { 60, 100, 1, 0.5, 0.5 }, { 110, 100, 1, 1, 1 } });
    addRow("alpha of a stroke of width 0", { states, "/S gs 1 0 0 RG 0 w 20 100.5 m 180 100.5 l S", {} }, { { 100, 100.5, 1, 0.5, 0.5 } });
    addRow("alpha of a stroke under a clip", { states, QByteArray(Helper::HEXAGON_CLIP) + "/S gs 1 0 0 RG 40 w 20 90 m 180 110 l S", {} }, { { 100, 100, 1, 0.5, 0.5 } });
    addRow("alpha of a fill", { states, "/F gs 1 0 0 rg 50 50 100 100 re f", {} }, { { 100, 100, 1, 0.5, 0.5 } });
    addRow("alpha of an image", { states + xobjects, "/F gs 100 0 0 100 50 50 cm /X Do", { PageObject::image(redImage, "FF0000>") } }, { { 100, 100, 1, 0.5, 0.5 } });
    addRow("alpha of a stencil mask", { states + xobjects, "/F gs 1 0 0 rg 100 0 0 100 50 50 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 1 /ImageMask true", "00>") } }, { { 100, 100, 1, 0.5, 0.5 } });

    // 11.6.6: ca of the moment of Do belongs to the group as a whole, CA has no meaning for it; both start at 1 inside
    addRow("stroke in a group with ca", { states + xobjects, "/F gs /X Do", { PageObject::form(group, "1 0 0 RG 40 w 20 100 m 180 100 l S") } }, { { 100, 100, 1, 0.5, 0.5 } });
    addRow("stroke in a group with CA", { states + xobjects, "/S gs /X Do", { PageObject::form(group, "1 0 0 RG 40 w 20 100 m 180 100 l S") } }, { { 100, 100, 1, 0, 0 } });
    addRow("isolated group in a group with ca", { states + xobjects, "/F gs /X Do", { PageObject::form(group + "/Resources << /XObject << /Y 6 0 R >> >>", "/Y Do"), PageObject::form(isolatedGroup, "1 0 0 rg 50 50 100 100 re f") } }, { { 100, 100, 1, 0.5, 0.5 } });
    // The alpha of the object times the alphas of both groups: 0.5 * 0.5 * 0.5 = 0.125, white over it 0.875
    addRow("alphas of nested groups", { states + xobjects, "/F gs /X Do", { PageObject::form(isolatedGroup + "/Resources << " + states + "/XObject << /Y 6 0 R >> >>", "/F gs /Y Do"), PageObject::form(isolatedGroup + "/Resources << " + states + " >>", "/S gs 1 0 0 RG 40 w 20 100 m 180 100 l S") } }, { { 100, 100, 1, 0.875, 0.875 } });
    addRow("image in a group with ca", { states + xobjects, "/F gs /X Do", { PageObject::form(group + "/Resources << /XObject << /Y 6 0 R >> >>", "100 0 0 100 50 50 cm /Y Do"), PageObject::image(redImage, "FF0000>") } }, { { 100, 100, 1, 0.5, 0.5 } });
    addRow("alpha after a group", { states + xobjects, "/F gs /X Do 1 0 0 rg 50 50 100 100 re f", { PageObject::form(group, "0 0 1 rg 0 0 20 20 re f") } }, { { 10, 10, 0.5, 0.5, 1 }, { 100, 100, 1, 0.5, 0.5 } });

    // 11.6.6: a group of another subtype is an ordinary form, which inherits the alphas
    addRow("group of another subtype", { states + xobjects, "/B gs /X Do", { PageObject::form("/Group << /S /Other >> ", "1 0 0 rg 0 0 100 200 re f 1 0 0 RG 40 w 150 0 m 150 200 l S") } }, { { 50, 100, 1, 0.5, 0.5 }, { 150, 100, 1, 0.5, 0.5 } });

    // 11.6.6: a color space, which cannot be used for blending, is refused, the one of the parent is used
    addRow("group in the Pattern space", { xobjects, "/X Do", { PageObject::form("/Group << /S /Transparency /I true /CS /Pattern >> ", "1 0 0 rg 50 50 100 100 re f") } }, { { 100, 100, 1, 0, 0 } });
    addRow("group in a space, which cannot be read", { xobjects, "/X Do", { PageObject::form("/Group << /S /Transparency /I true /CS [/ICCBased 77 0 R] >> ", "1 0 0 rg 50 50 100 100 re f") } }, { { 100, 100, 1, 0, 0 } });
}

void PageDrawingTest::addColorRows()
{
    const QByteArray tint = "<< /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>";
    const QByteArray none = "/ColorSpace << /N [/Separation /None /DeviceGray " + tint + "] >> /XObject << /X 5 0 R >> ";

    // 8.6.6.4: painting in /None has no effect
    addRow("fill in None", { none, "/N cs 1 scn 0 0 200 200 re f", {} }, { { 100, 100, 1, 1, 1 } });
    addRow("stroke in None", { none, "/N CS 1 SCN 40 w 0 100 m 200 100 l S", {} }, { { 100, 100, 1, 1, 1 } });
    addRow("fill in None and stroke in red", { none, "/N cs 1 scn 1 0 0 RG 20 w 50 50 100 100 re B", {} }, { { 100, 100, 1, 1, 1 }, { 50, 100, 1, 0, 0 } });
    addRow("stencil mask in None", { none, "/N cs 1 scn 200 0 0 200 0 0 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 1 /ImageMask true", "00>") } }, { { 100, 100, 1, 1, 1 } });
    addRow("image in None", { none, "200 0 0 200 0 0 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace [/Separation /None /DeviceGray " + tint + "]", "FF>") } }, { { 100, 100, 1, 1, 1 } });
    // 8.6.6.5: a DeviceN space, all of whose colorants are None, paints nothing; 8.6.6.3: an Indexed space has the colors of its base
    addRow("fill in DeviceN of None", { "/ColorSpace << /N [/DeviceN [/None /None] /DeviceGray 5 0 R] >>", "/N cs 1 1 scn 0 0 200 200 re f", { PageObject::stream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1]", "{pop pop 0}") } }, { { 100, 100, 1, 1, 1 } });
    addRow("fill in DeviceN with one None", { "/ColorSpace << /N [/DeviceN [/None /Spot] /DeviceGray 5 0 R] >>", "/N cs 1 1 scn 0 0 200 200 re f", { PageObject::stream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1]", "{pop pop 0}") } }, { { 100, 100, 0, 0, 0 } });
    addRow("image in DeviceN of None", { "/XObject << /X 6 0 R >>", "200 0 0 200 0 0 cm /X Do", { PageObject::stream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1]", "{pop pop 0}"), PageObject::image("/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace [/DeviceN [/None /None] /DeviceGray 5 0 R]", "FFFF>") } }, { { 100, 100, 1, 1, 1 } });
    addRow("image in Indexed over None", { "/XObject << /X 5 0 R >>", "200 0 0 200 0 0 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace [/Indexed [/Separation /None /DeviceGray " + tint + "] 1 <FFFF>]", "00>") } }, { { 100, 100, 1, 1, 1 } });
    // The samples cannot be decoded and there is no color space: nothing is painted, the next object is
    addRow("wrong image without a color space", { "/XObject << /X 5 0 R >>", "q 200 0 0 200 0 0 cm /X Do Q 1 0 0 rg 0 0 100 100 re f", { PageObject::stream("/Type /XObject /Subtype /Image /Width 1 /Height 1 /BitsPerComponent 8 /Filter /JPXDecode", "wrong") } }, { { 50, 50, 1, 0, 0 }, { 150, 150, 1, 1, 1 } });
    addRow("damaged JPEG without a color space", { "/XObject << /X 5 0 R >>", "q 200 0 0 200 0 0 cm /X Do Q 1 0 0 rg 0 0 100 100 re f", { PageObject::stream("/Type /XObject /Subtype /Image /Width 1 /Height 1 /BitsPerComponent 8 /Filter /DCTDecode", "wrong") } }, { { 50, 50, 1, 0, 0 }, { 150, 150, 1, 1, 1 } });
    addRow("image in Indexed", { "/XObject << /X 5 0 R >>", "200 0 0 200 0 0 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace [/Indexed [/Separation /Spot /DeviceGray " + tint + "] 1 <FFFF>]", "00>") } }, { { 100, 100, 0, 0, 0 } });
    addRow("shading in None", { "/Shading << /S << /ShadingType 2 /ColorSpace [/Separation /None /DeviceGray " + tint + "] /Coords [0 0 200 0] /Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [1] >> >> >>", "/S sh", {} }, { { 100, 100, 1, 1, 1 } });

    // 8.6.8: the color operators, ri and sh are ignored in a glyph of d1 and in the contents inside of it. The glyph has the
    // color of the text: red. A glyph of d0 has its own colors.
    const QByteArray font = "/Font << /T 5 0 R >> ";
    const QByteArray shading = QByteArray("/Shading << /S << ") + Helper::RED_SHADING + ">> >> ";
    addRow("rg in a glyph of d1", { font, "1 0 0 rg BT /T 100 Tf 50 50 Td (a) Tj ET", { Helper::createType3Font("6 0 R"), PageObject::stream("", "1 0 0 0 1 1 d1 0 0 1 rg 0 0 1 1 re f") } }, { { 100, 100, 1, 0, 0 } });
    addRow("cs and scn in a glyph of d1", { font, "1 0 0 rg BT /T 100 Tf 50 50 Td (a) Tj ET", { Helper::createType3Font("6 0 R", "/ColorSpace << /C /DeviceGray >>"), PageObject::stream("", "1 0 0 0 1 1 d1 /C cs 0 scn 0 0 1 1 re f") } }, { { 100, 100, 1, 0, 0 } });
    addRow("sh in a glyph of d1", { font, "0 0 1 rg BT /T 100 Tf 50 50 Td (a) Tj ET", { Helper::createType3Font("6 0 R", shading), PageObject::stream("", "1 0 0 0 1 1 d1 /S sh 0 0 0.5 1 re f") } }, { { 75, 100, 0, 0, 1 }, { 125, 100, 1, 1, 1 } });
    addRow("form in a glyph of d1", { font, "1 0 0 rg BT /T 100 Tf 50 50 Td (a) Tj ET", { Helper::createType3Font("6 0 R", "/XObject << /X 7 0 R >>"), PageObject::stream("", "1 0 0 0 1 1 d1 /X Do"), PageObject::form("", "0 0 1 rg 0 0 1 1 re f") } }, { { 100, 100, 1, 0, 0 } });
    // 9.6.4: the glyph of d1 has only a shape, its color is the current one of the text. It can be a colored pattern (8.7.3.2), whose cell is not invoked by the
    // description of the glyph, so it sets its own colors. The cell of 20 units: red to x = 10, then blue. An uncolored pattern has the color of the text.
    const QByteArray patternFont = "/Font << /T 5 0 R >> /Pattern << /P 7 0 R >> /ColorSpace << /U [/Pattern /DeviceRGB] >>";
    const PageObject stripes = PageObject::tiling(20, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 10 20 re f 0 0 1 rg 10 0 10 20 re f");
    const PageObject uncoloredStripes = PageObject::tiling(20, "/PaintType 2 /Resources << >>", "1 0 0 rg 0 0 10 20 re f");
    const PageObject shapeOfGlyph = PageObject::stream("", "1 0 0 0 1 1 d1 0 1 0 rg 0 0 1 1 re f");
    const QByteArray patternText = " BT /T 100 Tf 50 50 Td (a) Tj ET ";
    addRow("colored pattern of a glyph of d1", { patternFont, "/Pattern cs /P scn" + patternText, { Helper::createType3Font("6 0 R"), shapeOfGlyph, stripes } }, { { 65, 100, 1, 0, 0 }, { 75, 100, 0, 0, 1 }, { 105, 55, 1, 0, 0 }, { 115, 145, 0, 0, 1 }, { 25, 100, 1, 1, 1 } });
    addRow("uncolored pattern of a glyph of d1", { patternFont, "/U cs 0 1 0 /P scn" + patternText, { Helper::createType3Font("6 0 R"), shapeOfGlyph, uncoloredStripes } }, { { 65, 100, 0, 1, 0 }, { 75, 100, 1, 1, 1 }, { 105, 55, 0, 1, 0 } });
    addRow("two glyphs of d1 painted by a colored pattern", { patternFont, "/Pattern cs /P scn BT /T 50 Tf 40 50 Td (aa) Tj ET", { Helper::createType3Font("6 0 R"), PageObject::stream("", "1 0 0 0 1 1 d1 0 0 1 0.5 re f 0 1 0 rg 0 0.5 1 0.5 re f"), stripes } }, { { 45, 60, 1, 0, 0 }, { 55, 90, 0, 0, 1 }, { 105, 60, 1, 0, 0 }, { 115, 90, 0, 0, 1 } });
    // 8.7.2: the parent content of a pattern of the resources of the font is the glyph procedure, so the pattern is in the glyph space. The cell of 2 x 2 units of
    // this space is red to x = 1 / 2, then blue, and green over y = 1 / 2; the glyph of the size 100 begins at [50, 50], two glyphs of the size 50 at 40 and 90.
    // The shading is red to y = 1 / 2, then blue. A font without resources uses the pattern of the page, which is in the space of the page.
    const QByteArray glyphPatterns = "/Pattern << /P 7 0 R /S << /PatternType 2 /Shading << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0.49 0 0.51] /Extend [true true] "
                                     "/Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] >> >> >> >>";
    const PageObject glyphStripes = PageObject::tiling(2, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 0.5 0.5 re f 0 0 1 rg 0.5 0 1.5 0.5 re f 0 1 0 rg 0 0.5 2 1.5 re f");
    const PageObject patternGlyph = PageObject::stream("", "1 0 d0 /Pattern cs /P scn 0 0 1 1 re f");
    addRow("pattern of the resources of a Type 3 font", { font, "BT /T 100 Tf 50 50 Td (a) Tj ET", { Helper::createType3Font("6 0 R", glyphPatterns), patternGlyph, glyphStripes } }, { { 55, 90, 1, 0, 0 }, { 95, 60, 1, 0, 0 }, { 105, 90, 0, 0, 1 }, { 145, 60, 0, 0, 1 }, { 55, 110, 0, 1, 0 }, { 145, 140, 0, 1, 0 } });
    addRow("pattern of the resources of a Type 3 font in two glyphs", { font, "BT /T 50 Tf 40 50 Td (aa) Tj ET", { Helper::createType3Font("6 0 R", glyphPatterns), patternGlyph, glyphStripes } }, { { 45, 60, 1, 0, 0 }, { 60, 60, 1, 0, 0 }, { 70, 60, 0, 0, 1 }, { 60, 80, 0, 1, 0 }, { 95, 60, 1, 0, 0 }, { 110, 60, 1, 0, 0 }, { 120, 60, 0, 0, 1 }, { 120, 80, 0, 1, 0 } });
    addRow("shading pattern of the resources of a Type 3 font", { font, "BT /T 100 Tf 50 50 Td (a) Tj ET", { Helper::createType3Font("6 0 R", glyphPatterns), PageObject::stream("", "1 0 d0 /Pattern cs /S scn 0 0 1 1 re f") } }, { { 100, 60, 1, 0, 0 }, { 60, 90, 1, 0, 0 }, { 60, 110, 0, 0, 1 }, { 140, 140, 0, 0, 1 } });
    addRow("pattern of the page in a glyph of a font without resources", { patternFont, "BT /T 100 Tf 50 50 Td (a) Tj ET", { PageObject::dictionary("<< /Type /Font /Subtype /Type3 /FontBBox [0 0 1 1] /FontMatrix [1 0 0 1 0 0] /FirstChar 97 /LastChar 97 /Widths [1] "
        "/Encoding << /Type /Encoding /Differences [97 /a] >> /CharProcs << /a 6 0 R >> >>"), patternGlyph, stripes } }, { { 65, 100, 1, 0, 0 }, { 75, 100, 0, 0, 1 }, { 105, 55, 1, 0, 0 } });
    addRow("rg in a glyph of d0", { font, "1 0 0 rg BT /T 100 Tf 50 50 Td (a) Tj ET", { Helper::createType3Font("6 0 R"), PageObject::stream("", "1 0 d0 0 0 1 rg 0 0 1 1 re f") } }, { { 100, 100, 0, 0, 1 } });
    addRow("rg after a glyph of d1", { font, "1 0 0 rg BT /T 100 Tf 50 50 Td (a) Tj ET 0 0 1 rg 0 0 40 40 re f", { Helper::createType3Font("6 0 R"), PageObject::stream("", "1 0 0 0 1 1 d1 0 0 1 1 re f") } }, { { 100, 100, 1, 0, 0 }, { 20, 20, 0, 0, 1 } });

    // 8.9.6.2: the samples 0 of a stencil mask are painted by the current color, which can be a pattern. The mask of 2 x 2
    // samples has the painted ones on the left in the upper row and on the right in the lower one.
    const QByteArray mask = "/Width 2 /Height 2 /BitsPerComponent 1 /ImageMask true";
    const std::vector<TestColor> maskColors = { { 75, 125, 1, 0, 0 }, { 125, 75, 1, 0, 0 }, { 125, 125, 1, 1, 1 }, { 75, 75, 1, 1, 1 }, { 40, 125, 1, 1, 1 } };
    addRow("stencil mask of a shading", { QByteArray("/XObject << /X 5 0 R >> /Pattern << /P << /PatternType 2 /Shading << ") + Helper::RED_SHADING + ">> >> >>", "/Pattern cs /P scn 100 0 0 100 50 50 cm /X Do", { PageObject::image(mask, "40 80>") } }, maskColors);
    addRow("stencil mask of a tiling pattern", { "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn 100 0 0 100 50 50 cm /X Do", { PageObject::image(mask, "40 80>"), PageObject::tiling(20, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 20 20 re f") } }, maskColors);
    // The painted samples: the first column in the upper row, the first two in the lower one; and no painted sample
    addRow("stencil mask of a pattern, rows of different lengths", { "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do", { PageObject::image("/Width 4 /Height 2 /BitsPerComponent 1 /ImageMask true", "70 30>"), PageObject::tiling(20, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 20 20 re f") } },
           { { 25, 150, 1, 0, 0 }, { 75, 150, 1, 1, 1 }, { 25, 50, 1, 0, 0 }, { 75, 50, 1, 0, 0 }, { 125, 50, 1, 1, 1 }, { 125, 150, 1, 1, 1 } });
    addRow("stencil mask of a pattern without a painted sample", { "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do", { PageObject::image("/Width 4 /Height 2 /BitsPerComponent 1 /ImageMask true", "F0 F0>"), PageObject::tiling(20, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 20 20 re f") } }, { { 25, 150, 1, 1, 1 }, { 100, 100, 1, 1, 1 } });
    addRow("stencil mask of an uncolored pattern", { "/ColorSpace << /C [/Pattern /DeviceRGB] >> /XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/C cs 1 0 0 /P scn 100 0 0 100 50 50 cm /X Do", { PageObject::image(mask, "40 80>"), PageObject::tiling(20, "/PaintType 2 /Resources << >>", "0 0 20 20 re f") } }, maskColors);
}

void PageDrawingTest::addLineRows()
{
    // 8.4.3.6, Table 55: the array is used cyclically: 10 on, 20 off, 30 on, 10 off, 20 on, 30 off, 10 on ...
    addRow("odd dash array", { "", "1 0 0 RG 40 w [10 20 30] 0 d 0 100 m 200 100 l S", {} }, { { 5, 100, 1, 0, 0 }, { 20, 100, 1, 1, 1 }, { 45, 100, 1, 0, 0 }, { 65, 100, 1, 1, 1 }, { 80, 100, 1, 0, 0 }, { 105, 100, 1, 1, 1 }, { 125, 100, 1, 0, 0 } });
    // The phase is a distance in the user space: 40 units into [40 40] is the beginning of the gap
    addRow("dash phase of a wide line", { "", "1 0 0 RG 20 w [40 40] 40 d 0 100 m 200 100 l S", {} }, { { 20, 100, 1, 1, 1 }, { 60, 100, 1, 0, 0 }, { 100, 100, 1, 1, 1 } });
    addRow("dash phase of a narrow line", { "", "1 0 0 RG 0.5 w [40 40] 40 d 0 100.5 m 200 100.5 l S", {} }, { { 20, 100, 1, 1, 1 }, { 60, 100, 1, 0.5, 0.5 }, { 100, 100, 1, 1, 1 } });
    // A negative phase is increased by twice the sum of the lengths: -20 + 160 = 140, that is 60 units into the pattern of 80
    addRow("negative dash phase", { "", "1 0 0 RG 20 w [40 40] -20 d 0 100 m 200 100 l S", {} }, { { 10, 100, 1, 1, 1 }, { 40, 100, 1, 0, 0 }, { 80, 100, 1, 1, 1 } });
    // 8.4.3.2, 8.4.3.6: the thinnest line has dashes too
    addRow("dashed line of width 0", { "", "1 0 0 RG 0 w [60 60] 0 d 0 100.5 m 200 100.5 l S", {} }, { { 30, 100, 1, 0, 0 }, { 90, 100, 1, 1, 1 }, { 150, 100, 1, 0, 0 } });
    addRow("dashed line of width 0 with a phase", { "", "1 0 0 RG 0 w [60 60] 60 d 0 100.5 m 200 100.5 l S", {} }, { { 30, 100, 1, 1, 1 }, { 90, 100, 1, 0, 0 } });
    // The perimeter is 320 = 3 * 100 + 20, so the line of [60 40] ends by a dash and it is joined with the first one (8.4.3.4)
    addRow("dashes joined at the end of a closed line", { "", "1 0 0 RG 20 w [60 40] 0 d 60 60 80 80 re S", {} }, { { 52, 52, 1, 0, 0 }, { 80, 60, 1, 0, 0 }, { 130, 60, 1, 1, 1 } });
    addRow("closed line", { "", "1 0 0 RG 20 w 60 60 80 80 re S", {} }, { { 52, 52, 1, 0, 0 }, { 148, 52, 1, 0, 0 }, { 52, 148, 1, 0, 0 }, { 148, 148, 1, 0, 0 }, { 100, 100, 1, 1, 1 } });

    // 8.5.3.2: only h (and re, s, b) joins the end with the beginning. A line, which returns to its beginning by itself, has two butt
    // caps there: the corner outside of (60, 60) is not painted, all the others are.
    const std::vector<TestColor> openCorner = { { 52, 52, 1, 1, 1 }, { 148, 52, 1, 0, 0 }, { 52, 148, 1, 0, 0 }, { 148, 148, 1, 0, 0 }, { 60, 80, 1, 0, 0 } };
    const std::vector<TestColor> closedCorner = { { 52, 52, 1, 0, 0 }, { 148, 52, 1, 0, 0 }, { 52, 148, 1, 0, 0 }, { 148, 148, 1, 0, 0 }, { 60, 80, 1, 0, 0 } };
    const QByteArray returningLine = "1 0 0 RG 20 w 60 60 m 140 60 l 140 140 l 60 140 l 60 60 l ";
    addRow("line returning to its beginning", { "", returningLine + "S", {} }, openCorner);
    addRow("line returning to its beginning, then another one", { "", returningLine + "10 10 m 20 10 l S", {} }, openCorner);
    addRow("line returning to its beginning under a clip", { "", QByteArray(Helper::HEXAGON_CLIP) + returningLine + "S", {} }, { { 52, 52, 1, 1, 1 }, { 148, 52, 1, 0, 0 } });
    addRow("line returning to its beginning, closed", { "", returningLine + "h S", {} }, closedCorner);
    addRow("line returning to its beginning, closed by s", { "", returningLine + "s", {} }, closedCorner);
    addRow("closed line before another one", { "", "1 0 0 RG 20 w 60 60 80 80 re 10 10 m 20 10 l S", {} }, closedCorner);

    // 8.4.3.5: the half of the angle has the tangent 60 / 100, so it is 30.96 degrees and the ratio of the miter length is
    // 1 / sin(30.96) = 1.944. The miter ends 10 * 1.944 = 19.4 above the corner (100, 140), the bevel 10 * sin(30.96) = 5.1.
    addRow("miter under the limit", { "", "1 0 0 RG 20 w 1.99 M 40 40 m 100 140 l 160 40 l S", {} }, { { 100, 143, 1, 0, 0 }, { 100, 150, 1, 0, 0 }, { 100, 155, 1, 0, 0 } });
    addRow("miter over the limit", { "", "1 0 0 RG 20 w 1.90 M 40 40 m 100 140 l 160 40 l S", {} }, { { 100, 143, 1, 0, 0 }, { 100, 147, 1, 1, 1 }, { 100, 150, 1, 1, 1 } });
    addRow("sharp miter over the limit", { "", "1 0 0 RG 10 w 4 M 20 90 m 150 100 l 20 110 l S", {} }, { { 100, 96, 1, 0, 0 }, { 158, 100, 1, 1, 1 }, { 165, 100, 1, 1, 1 } });
    addRow("miter over the limit under a clip", { "", QByteArray(Helper::HEXAGON_CLIP) + "1 0 0 RG 10 w 4 M 20 90 m 150 100 l 20 110 l S", {} }, { { 100, 96, 1, 0, 0 }, { 158, 100, 1, 1, 1 } });

    // 8.5.3.2: a subpath of zero length is a circle for the round caps, otherwise nothing; a point, which is not closed, is nothing
    const std::vector<TestColor> circle = { { 100, 100, 1, 0, 0 }, { 115, 100, 1, 0, 0 }, { 84, 100, 1, 0, 0 }, { 117, 117, 1, 1, 1 } };
    const std::vector<TestColor> nothing = { { 100, 100, 1, 1, 1 }, { 95, 100, 1, 1, 1 }, { 103, 103, 1, 1, 1 } };
    addRow("line of zero length, round caps", { "", "1 0 0 RG 40 w 1 J 100 100 m 100 100 l S", {} }, circle);
    addRow("curve of zero length, round caps", { "", "1 0 0 RG 40 w 1 J 100 100 m 100 100 100 100 100 100 c S", {} }, circle);
    addRow("closed point, round caps", { "", "1 0 0 RG 40 w 1 J 100 100 m h S", {} }, circle);
    addRow("closed point by s, round caps", { "", "1 0 0 RG 40 w 1 J 100 100 m s", {} }, circle);
    addRow("rectangle of zero size, round caps", { "", "1 0 0 RG 40 w 1 J 100 100 0 0 re S", {} }, circle);
    addRow("dashed line of zero length, round caps", { "", "1 0 0 RG 40 w 1 J [5 5] 0 d 100 100 m 100 100 l S", {} }, circle);
    addRow("line of zero length, butt caps", { "", "1 0 0 RG 40 w 0 J 100 100 m 100 100 l S", {} }, nothing);
    addRow("line of zero length, square caps", { "", "1 0 0 RG 40 w 2 J 100 100 m 100 100 l S", {} }, nothing);
    addRow("open point, round caps", { "", "1 0 0 RG 40 w 1 J 20 20 m 60 20 l 100 100 m S", {} }, { { 40, 20, 1, 0, 0 }, { 100, 100, 1, 1, 1 } });
    addRow("point before a line", { "", "1 0 0 RG 40 w 1 J 100 100 m 100 100 l 20 20 m 60 20 l S", {} }, { { 40, 20, 1, 0, 0 }, { 100, 100, 1, 0, 0 } });

    // 8.5.3.2: the dashes of zero length have always their caps, turned by the direction of the line. The dashes are at the
    // distances 0, 40, 80 ... A square of the side 20 along the diagonal has its corners 14.1 from its center.
    addRow("dashes of zero length, round caps", { "", "1 0 0 RG 20 w 1 J [0 40] 0 d 20 100 m 180 100 l S", {} }, { { 60, 100, 1, 0, 0 }, { 67, 100, 1, 0, 0 }, { 51, 91, 1, 1, 1 }, { 80, 100, 1, 1, 1 }, { 100, 100, 1, 0, 0 } });
    addRow("dashes of zero length, square caps", { "", "1 0 0 RG 20 w 2 J [0 40] 0 d 20 100 m 180 100 l S", {} }, { { 60, 100, 1, 0, 0 }, { 51, 91, 1, 0, 0 }, { 80, 100, 1, 1, 1 } });
    addRow("dashes of zero length on a diagonal, square caps", { "", "1 0 0 RG 20 w 2 J [0 56.568542] 0 d 0 0 m 200 200 l S", {} }, { { 80, 80, 1, 0, 0 }, { 92, 80, 1, 0, 0 }, { 80, 67, 1, 0, 0 }, { 89, 89, 1, 1, 1 }, { 100, 100, 1, 1, 1 } });
    addRow("dashes of zero length, butt caps", { "", "1 0 0 RG 20 w 0 J [0 40] 0 d 20 100 m 180 100 l S", {} }, { { 60, 100, 1, 1, 1 }, { 80, 100, 1, 1, 1 } });
}

void PageDrawingTest::addClipRows()
{
    const QByteArray hexagon = Helper::HEXAGON_CLIP;
    const QByteArray redImage = "/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceRGB";

    // 8.5.4: the operator W does not change the clip at its place, but after the path has been painted. The stroke of the width 40
    // reaches 20 units to both sides of the rectangle, all of it is painted. The next object is clipped.
    addRow("W with a stroke", { "", "1 0 0 RG 40 w 60 60 80 80 re W S 0 0 1 rg 0 0 200 200 re f", {} }, { { 50, 100, 1, 0, 0 }, { 70, 100, 0, 0, 1 }, { 100, 100, 0, 0, 1 }, { 30, 100, 1, 1, 1 } });
    addRow("W* with a fill and a stroke", { "", "0 1 0 rg 1 0 0 RG 40 w 60 60 80 80 re W* B", {} }, { { 50, 100, 1, 0, 0 }, { 70, 100, 1, 0, 0 }, { 100, 100, 0, 1, 0 } });
    addRow("W with a fill", { "", "1 0 0 rg 60 60 80 80 re W f 0 0 1 rg 0 0 200 100 re f", {} }, { { 100, 120, 1, 0, 0 }, { 100, 80, 0, 0, 1 }, { 30, 80, 1, 1, 1 } });

    // 8.5.4, 8.5.3.3: the fill rule of a clip
    addRow("clip by the nonzero rule", { "", "40 40 80 80 re 80 80 80 80 re W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 100, 100, 1, 0, 0 }, { 60, 60, 1, 0, 0 }, { 140, 140, 1, 0, 0 }, { 20, 20, 1, 1, 1 } });
    addRow("clip by the even-odd rule", { "", "40 40 80 80 re 80 80 80 80 re W* n 1 0 0 rg 0 0 200 200 re f", {} }, { { 100, 100, 1, 1, 1 }, { 60, 60, 1, 0, 0 }, { 140, 140, 1, 0, 0 }, { 20, 20, 1, 1, 1 } });
    addRow("clips by both rules", { "", "40 40 80 80 re 80 80 80 80 re W n 0 0 100 200 re 50 0 20 200 re W* n 1 0 0 rg 0 0 200 200 re f", {} }, { { 90, 90, 1, 0, 0 }, { 60, 60, 1, 1, 1 }, { 45, 60, 1, 0, 0 }, { 110, 110, 1, 1, 1 } });

    addRow("horizontal line under a clip", { "", hexagon + "1 0 0 RG 40 w 20 100 m 180 100 l S", {} }, { { 100, 100, 1, 0, 0 }, { 100, 115, 1, 0, 0 }, { 100, 125, 1, 1, 1 } });
    addRow("vertical line under a clip", { "", hexagon + "1 0 0 RG 40 w 100 20 m 100 180 l S", {} }, { { 100, 100, 1, 0, 0 }, { 85, 100, 1, 0, 0 } });
    addRow("wide line with its axis outside of the clip", { "", "100 10 m 190 60 l 190 100 l 100 110 l 10 100 l 10 60 l h W n 1 0 0 RG 60 w 20 121 m 180 122 l S", {} }, { { 100, 100, 1, 0, 0 }, { 100, 85, 1, 1, 1 }, { 100, 120, 1, 1, 1 } });
    addRow("image of one sample under a clip", { "/XObject << /X 5 0 R >>", hexagon + "200 0 0 200 0 0 cm /X Do", { PageObject::image(redImage, "FF0000>") } }, { { 100, 100, 1, 0, 0 }, { 5, 5, 1, 1, 1 }, { 195, 195, 1, 1, 1 }, { 20, 20, 1, 1, 1 } });
    addRow("small image under a clip", { "/XObject << /X 5 0 R >>", "100 100 m 145 100 l 145 145 l 120 160 l 100 145 l h W n 200 0 0 200 0 0 cm /X Do", { PageObject::image("/Width 4 /Height 4 /BitsPerComponent 8 /ColorSpace /DeviceGray", "00000000000000000000000000000000>") } }, { { 110, 110, 0, 0, 0 }, { 140, 140, 0, 0, 0 }, { 120, 155, 0, 0, 0 }, { 148, 110, 1, 1, 1 }, { 97, 120, 1, 1, 1 } });
    addRow("shading under a clip", { QByteArray("/Shading << /S << ") + Helper::RED_SHADING + ">> >>", hexagon + "/S sh", {} }, { { 100, 100, 1, 0, 0 }, { 50, 100, 1, 0, 0 }, { 5, 5, 1, 1, 1 } });
    // A thin clip (0.3 of a pixel, or 0.5 in a pixel for a color and a shading): the coverage of the clip is there only once
    addRow("image under a thin clip", { "/XObject << /X 5 0 R >>", "20 100.2 100 0.3 re W n 200 0 0 200 0 0 cm /X Do", { PageObject::image(redImage, "FF0000>") } }, { { 60, 100, 1, 0.7, 0.7 }, { 60, 101, 1, 1, 1 }, { 60, 99, 1, 1, 1 } });
    addRow("shading under a thin clip", { QByteArray("/Shading << /S << ") + Helper::RED_SHADING + ">> >>", "20 100 100 0.5 re W n 20 100 100 0.5 re W n /S sh", {} }, { { 60, 100, 1, 0.5, 0.5 }, { 60, 101, 1, 1, 1 }, { 60, 99, 1, 1, 1 } });
    addRow("tiling pattern under two thin rectangles", { "/Pattern << /P 5 0 R >>", "20 100 100 0.5 re 20 120 100 0.5 re W n /Pattern cs /P scn 0 0 200 200 re f", { PageObject::tiling(10, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 10 10 re f") } }, { { 63, 100, 1, 0.5, 0.5 }, { 63, 120, 1, 0.5, 0.5 }, { 63, 101, 1, 1, 1 } });
    // 8.7.2: the matrix of a pattern maps to the default space of the content stream, in which the pattern is defined as a resource. The stripe of 40 units is
    // red to x = 20, then blue. The form has the matrix [2 0 0 2 10 0]: the pattern of the page keeps its size and its place, when the form only
    // inherits the current color, but a pattern of the resources of the form is in the space of the form.
    const PageObject wideStripes = PageObject::tiling(40, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 20 40 re f 0 0 1 rg 20 0 20 40 re f");
    const QByteArray formAndPattern = "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R /S << /PatternType 2 /Shading << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [99 0 101 0] /Extend [true true] "
                                      "/Function << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] >> >> >> >> ";
    const QByteArray formMatrix = "/Matrix [2 0 0 2 10 0] ";
    const std::vector<TestColor> stripesOfPage = { { 45, 50, 1, 0, 0 }, { 55, 50, 1, 0, 0 }, { 65, 50, 0, 0, 1 }, { 75, 50, 0, 0, 1 }, { 85, 50, 1, 0, 0 }, { 95, 50, 1, 0, 0 }, { 105, 50, 0, 0, 1 } };
    const std::vector<TestColor> stripesOfForm = { { 15, 50, 1, 0, 0 }, { 45, 50, 1, 0, 0 }, { 55, 50, 0, 0, 1 }, { 85, 50, 0, 0, 1 }, { 95, 50, 1, 0, 0 }, { 125, 50, 1, 0, 0 } };
    addRow("pattern of the page inherited by a form", { formAndPattern, "/Pattern cs /P scn /X Do", { PageObject::form(formMatrix + "/Resources << >>", "0 0 90 90 re f"), wideStripes } }, stripesOfPage);
    addRow("pattern of the page inherited by a stroke of a form", { formAndPattern, "/Pattern CS /P SCN /X Do", { PageObject::form(formMatrix + "/Resources << >>", "20 w 0 25 m 90 25 l S"), wideStripes } }, stripesOfPage);
    addRow("pattern of the page inherited by a group", { formAndPattern, "/Pattern cs /P scn /X Do", { PageObject::form(formMatrix + "/Group << /S /Transparency /I true /CS /DeviceRGB >> /Resources << >>", "0 0 90 90 re f"), wideStripes } }, stripesOfPage);
    addRow("pattern of the page inherited by a form of a form", { formAndPattern, "/Pattern cs /P scn /X Do", { PageObject::form(formMatrix + "/Resources << /XObject << /Y 7 0 R >> >>", "3 0 0 3 5 5 cm /Y Do"), wideStripes, PageObject::form("/Resources << >>", "0 0 90 90 re f") } }, stripesOfPage);
    addRow("pattern of the resources of a form", { formAndPattern, "/Pattern cs /P scn /X Do", { PageObject::form(formMatrix + "/Resources << /Pattern << /P 6 0 R >> >>", "/Pattern cs /P scn 0 0 90 90 re f"), wideStripes } }, stripesOfForm);
    addRow("pattern of the page after a form", { formAndPattern, "/Pattern cs /P scn /X Do 0 0 200 200 re f", { PageObject::form(formMatrix + "/Resources << /Pattern << /P 6 0 R >> >>", "/Pattern cs /P scn 0 0 90 90 re f"), wideStripes } }, stripesOfPage);
    addRow("shading pattern of the page inherited by a form", { formAndPattern, "/Pattern cs /S scn /X Do", { PageObject::form(formMatrix + "/Resources << >>", "0 0 90 90 re f"), wideStripes } }, { { 50, 50, 1, 0, 0 }, { 95, 50, 1, 0, 0 }, { 105, 50, 0, 0, 1 }, { 150, 50, 0, 0, 1 } });
    // 8.7.3.1: a cell starts with the graphics state of the beginning of the parent content of the pattern, so with the line width 1 of the page and not with
    // the width 40 of the state inherited by the form. The cell of 40 units has a vertical line at x = 20.
    addRow("state of the cells of a pattern inherited by a form", { formAndPattern, "/Pattern cs /P scn 40 w /X Do", { PageObject::form("/Resources << >>", "0 0 200 200 re f"), PageObject::tiling(40, "/PaintType 1 /Resources << >>", "20 0 m 20 40 l S") } }, { { 25, 50, 1, 1, 1 }, { 50, 50, 1, 1, 1 }, { 95, 50, 1, 1, 1 } });
    // Yellow (1 1 0) multiplied by cyan (0 1 1) is green (0 1 0), 11.3.5.2
    addRow("blend mode under a clip", { "/ExtGState << /M << /BM /Multiply >> >>", "1 1 0 rg 0 0 200 200 re f " + hexagon + "/M gs 0 1 1 rg 0 0 200 200 re f", {} }, { { 100, 100, 0, 1, 0 }, { 5, 5, 1, 1, 0 } });

    addRow("clip restored by Q", { "", "q " + hexagon + "1 0 0 rg 0 0 200 200 re f Q 0 0 1 rg 0 0 200 100 re f", {} }, { { 5, 5, 0, 0, 1 }, { 100, 80, 0, 0, 1 }, { 100, 120, 1, 0, 0 }, { 5, 195, 1, 1, 1 } });
    addRow("rectangle inside of a clip", { "", hexagon + "60 60 80 80 re W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 100, 100, 1, 0, 0 }, { 50, 100, 1, 1, 1 } });
    // The same clip is restored twice, each time with another rectangle inside of it
    addRow("objects under rectangles inside of a clip", { "", hexagon + "q 0 0 100 200 re W n 1 0 0 rg 0 0 200 200 re f Q q 100 0 100 200 re W n 0 0 1 rg 0 0 200 200 re f Q 0 1 0 rg 0 90 200 20 re f", {} }, { { 50, 70, 1, 0, 0 }, { 150, 70, 0, 0, 1 }, { 50, 100, 0, 1, 0 }, { 150, 100, 0, 1, 0 }, { 5, 5, 1, 1, 1 }, { 195, 5, 1, 1, 1 }, { 5, 100, 1, 1, 1 } });
    addRow("two different clips", { "", "q " + hexagon + "1 0 0 rg 0 0 200 100 re f Q q 0 100 m 100 200 l 200 100 l h W n 0 0 1 rg 0 0 200 200 re f Q", {} }, { { 100, 50, 1, 0, 0 }, { 100, 150, 0, 0, 1 }, { 20, 180, 1, 1, 1 }, { 5, 5, 1, 1, 1 } });
    addRow("two clips, which do not overlap", { "", "10 10 40 40 re W n 100 100 50 50 re W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 30, 30, 1, 1, 1 }, { 120, 120, 1, 1, 1 }, { 180, 20, 1, 1, 1 } });
    addRow("two shapes, which do not overlap", { "", "10 10 m 60 10 l 10 60 l h W n 190 190 m 140 190 l 190 140 l h W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 20, 20, 1, 1, 1 }, { 180, 180, 1, 1, 1 }, { 100, 100, 1, 1, 1 } });

    // 8.5.4: a clip without an area leaves nothing
    addRow("clip by a rectangle of zero size", { "", "50 50 0 0 re W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 100, 100, 1, 1, 1 }, { 50, 50, 1, 1, 1 } });
    addRow("clip by a rectangle of zero height", { "", "50 50 100 0 re W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 100, 100, 1, 1, 1 }, { 100, 50, 1, 1, 1 } });
    addRow("clip by one point", { "", "50 50 m W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 100, 100, 1, 1, 1 } });
    addRow("clip by one point, then Q", { "", "q 50 50 m W* n 1 0 0 rg 0 0 200 200 re f Q 0 0 1 rg 0 0 100 100 re f", {} }, { { 50, 50, 0, 0, 1 }, { 150, 150, 1, 1, 1 } });
    addRow("clip by one point, image", { "/XObject << /X 5 0 R >>", "50 50 m W n 200 0 0 200 0 0 cm /X Do", { PageObject::image(redImage, "FF0000>") } }, { { 100, 100, 1, 1, 1 } });
    addRow("W without a path", { "", "W n 1 0 0 rg 0 0 200 200 re f", {} }, { { 100, 100, 1, 0, 0 } });
    addRow("form with a box of zero size", { "/XObject << /X 5 0 R >>", "/X Do 0 0 1 rg 0 0 50 50 re f", { PageObject::stream("/Type /XObject /Subtype /Form /BBox [100 100 100 100]", "1 0 0 rg 0 0 200 200 re f") } }, { { 100, 100, 1, 1, 1 }, { 25, 25, 0, 0, 1 } });
    addRow("form with a box of zeros", { "/XObject << /X 5 0 R >>", "/X Do", { PageObject::stream("/Type /XObject /Subtype /Form /BBox [0 0 0 0]", "1 0 0 rg 0 0 200 200 re f") } }, { { 100, 100, 1, 1, 1 } });
    addRow("form without a box", { "/XObject << /X 5 0 R >>", "/X Do", { PageObject::stream("/Type /XObject /Subtype /Form", "1 0 0 rg 0 0 200 200 re f") } }, { { 100, 100, 1, 0, 0 } });
}

void PageDrawingTest::addPatternRows()
{
    // The matrix moves the path by 50, the shading is clipped by its /BBox in the space of the pattern, which is the page
    // (8.7.4.5.1): x from 0 to 100. The path covers x from 50 to 150, so x from 50 to 100 is painted.
    const QByteArray boxedShading = QByteArray("<< ") + Helper::RED_SHADING + "/BBox [0 0 100 200] >>";
    const QByteArray boxedPattern = "/Pattern << /P << /PatternType 2 /Shading " + boxedShading + " >> >> ";
    const std::vector<TestColor> boxedColors = { { 75, 100, 1, 0, 0 }, { 25, 100, 1, 1, 1 }, { 125, 100, 1, 1, 1 }, { 75, 20, 1, 1, 1 } };
    addRow("fill by a shading with a box", { boxedPattern, "/Pattern cs /P scn 1 0 0 1 50 0 cm 0 50 100 100 re f", {} }, boxedColors);
    addRow("stroke by a shading with a box", { boxedPattern, "/Pattern CS /P SCN 1 0 0 1 50 0 cm 40 w 0 100 m 100 100 l S", {} }, boxedColors);
    addRow("path outside of the box of its shading", { boxedPattern, "/Pattern cs /P scn 1 0 0 1 50 0 cm 60 50 80 100 re f", {} }, { { 75, 100, 1, 1, 1 }, { 125, 100, 1, 1, 1 }, { 150, 100, 1, 1, 1 } });
    // Table 75: /ExtGState of a shading pattern holds only for the pattern
    addRow("graphics state of a shading pattern", { QByteArray("/Pattern << /P << /PatternType 2 /ExtGState << /ca 0.5 >> /Shading << ") + Helper::RED_SHADING + ">> >> >>", "/Pattern cs /P scn 0 100 200 100 re f 1 0 0 rg 0 0 200 100 re f", {} }, { { 100, 150, 1, 0.5, 0.5 }, { 100, 50, 1, 0, 0 } });
    // The space of sh is the current user space: the box covers x from 50 to 100 of the page
    addRow("sh with a box", { QByteArray("/Shading << /S << ") + Helper::RED_SHADING + "/BBox [0 0 50 200] >> >>", "1 0 0 1 50 0 cm /S sh", {} }, { { 75, 100, 1, 0, 0 }, { 25, 100, 1, 1, 1 }, { 125, 100, 1, 1, 1 } });

    // 8.7.3.1: a cell starts with the graphics state of the beginning of the content, in which is the pattern defined. The line in the
    // cell has the width 1 and no dashes: one row of pixels.
    const QByteArray patterns = "/Pattern << /P 5 0 R >> ";
    addRow("line parameters are not inherited by a cell", { patterns, "40 w [5 5] 0 d /Pattern cs /P scn 0 0 200 200 re f", { PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 RG 0 50.5 m 100 50.5 l S") } }, { { 52, 50.5, 1, 0, 0 }, { 57, 50.5, 1, 0, 0 }, { 50, 60, 1, 1, 1 } });
    // The width 40 is set before the form begins, 5 inside of it. The cell of the pattern of the form has the width 40.
    addRow("cell of a pattern of a form", { "/XObject << /X 5 0 R >>", "40 w /X Do", { PageObject::form("/Resources << /Pattern << /P 6 0 R >> >>", "5 w /Pattern cs /P scn 0 0 200 200 re f"), PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 RG 0 50 m 100 50 l S") } }, { { 50, 50, 1, 0, 0 }, { 50, 65, 1, 0, 0 }, { 50, 75, 1, 1, 1 } });
    // The form begins with the width 40, but it has ended before the pattern of the page is painted: the state of the beginning of the page
    addRow("cell of a pattern after a form", { "/XObject << /X 6 0 R >> " + patterns, "40 w /X Do /Pattern cs /P scn 0 0 200 200 re f", { PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 RG 0 50.5 m 100 50.5 l S"), PageObject::form("", "0 0 1 rg 0 0 1 1 re f") } }, { { 50, 50.5, 1, 0, 0 }, { 50, 60, 1, 1, 1 } });
    addRow("uncolored pattern keeps its color", { "/ColorSpace << /C [/Pattern /DeviceRGB] >> " + patterns, "0 1 0 rg /C cs 1 0 0 /P scn 0 0 200 200 re f", { PageObject::tiling(50, "/PaintType 2 /Resources << >>", "0 0 1 rg 0 0 50 50 re f") } }, { { 25, 25, 1, 0, 0 }, { 125, 25, 1, 0, 0 } });

    // 11.6.7: the alpha and the blend mode of the object belong to the pattern as a whole, the cell starts with the alpha 1
    const QByteArray states = "/ExtGState << /F << /ca 0.5 >> /S << /CA 0.5 >> /O << /ca 1 >> /M << /BM /Multiply >> >> ";
    addRow("alpha 1 inside of a cell", { states + patterns, "/F gs /Pattern cs /P scn 0 0 200 200 re f", { PageObject::tiling(100, "/PaintType 1 /Resources << " + states + ">>", "/O gs 1 0 0 rg 0 0 100 100 re f") } }, { { 50, 50, 1, 0.5, 0.5 } });
    addRow("alpha of a pattern", { states + patterns, "/F gs /Pattern cs /P scn 0 0 200 200 re f", { PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 100 100 re f") } }, { { 50, 50, 1, 0.5, 0.5 } });
    addRow("alpha of a stroke by a pattern", { states + patterns, "/S gs /Pattern CS /P SCN 40 w 0 100 m 200 100 l S", { PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 100 100 re f") } }, { { 50, 110, 1, 0.5, 0.5 }, { 50, 50, 1, 1, 1 } });
    addRow("blend mode of a pattern", { states + patterns, "1 1 0 rg 0 0 200 200 re f /M gs /Pattern cs /P scn 0 0 200 200 re f", { PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 1 1 rg 0 0 100 100 re f") } }, { { 50, 50, 0, 1, 0 } });

    // B with a pattern: the plain fill is under the stroke, whatever paints it
    addRow("plain fill, stroke by a pattern", { patterns, "0 0 1 rg /Pattern CS /P SCN 40 w 50 50 100 100 re B", { PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 100 100 re f") } }, { { 100, 100, 0, 0, 1 }, { 60, 100, 1, 0, 0 }, { 40, 100, 1, 0, 0 } });
    addRow("stroke by a pattern, zero-length dashes", { patterns, "/Pattern CS /P SCN 20 w 1 J [0 40] 0 d 20 100 m 180 100 l S", { PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 100 100 re f") } }, { { 60, 100, 1, 0, 0 }, { 80, 100, 1, 1, 1 } });
}

void PageDrawingTest::addPathRows()
{
    // 8.5.3.1: a painting operator ends the path, also when it fails. The shading of the type 9 does not exist.
    const QByteArray wrongPattern = "/Pattern << /P << /PatternType 2 /Shading << /ShadingType 9 /ColorSpace /DeviceRGB >> >> >>";
    addRow("path after a failed painting", { wrongPattern, "/Pattern cs /P scn 10 10 50 50 re f 1 0 0 rg 120 120 50 50 re f", {} }, { { 30, 30, 1, 1, 1 }, { 140, 140, 1, 0, 0 } });
    addRow("path left by a form", { "/XObject << /X 5 0 R >>", "/X Do 1 0 0 rg 120 120 50 50 re f", { PageObject::form("", "0 0 100 100 re") } }, { { 30, 30, 1, 1, 1 }, { 140, 140, 1, 0, 0 } });

    // 8.3.4: a matrix without an inverse maps everything to a line, so nothing with an area remains. It ends by Q.
    addRow("matrix without an inverse", { "", "q 1 0 0 0 0 0 cm 1 0 0 rg 50 50 100 100 re f Q 0 0 1 rg 0 0 50 50 re f", {} }, { { 100, 100, 1, 1, 1 }, { 25, 25, 0, 0, 1 } });
    addRow("matrix after a matrix without an inverse", { "", "0 0 0 0 0 0 cm 1 0 0 1 0 0 cm 1 0 0 rg 50 50 100 100 re f", {} }, { { 100, 100, 1, 1, 1 } });
    addRow("stencil mask of a pattern under a matrix without an inverse", { "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn 200 0 0 200 0 0 cm 0 0 0 1 0 0 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 1 /ImageMask true", "00>"), PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 0 100 100 re f") } }, { { 100, 100, 1, 1, 1 }, { 0, 100, 1, 1, 1 } });
    addRow("image under a matrix without an inverse", { "/XObject << /X 5 0 R >>", "200 0 0 200 0 0 cm 0 0 0 1 0 0 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceRGB", "FF0000>") } }, { { 100, 100, 1, 1, 1 } });
}

void PageDrawingTest::coveredArea_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<int>("size");
    QTest::addColumn<double>("area");
    QTest::addColumn<double>("tolerance");

    // The minimal width of a shape (PDFDeviceGeometry, ISO 32000-2, 10.7.4): the area in pixels is the length of the thin
    // shape times 0.1, and times 0.25 for a filled shape without any area. QPainter rounds the coordinates to 1 / 64 of a pixel, so the
    // tolerance of a thin shape is 1 / 64 of a pixel times its length (160 / 64 = 2.5).
    QTest::newRow("rectangle of zero height") << QByteArray("20 100.5 160 0 re f") << 200 << 40.0 << 2.5;
    QTest::newRow("rectangle of zero width") << QByteArray("100.5 20 0 160 re f*") << 200 << 40.0 << 2.5;
    QTest::newRow("line, which is filled") << QByteArray("20 100.5 m 180 100.5 l f") << 200 << 40.0 << 2.5;
    QTest::newRow("rectangle of zero size") << QByteArray("100.5 100.5 0 0 re f") << 200 << 0.0625 << 0.004;
    QTest::newRow("thin rectangle between the rows") << QByteArray("20 99.99 160 0.02 re f") << 200 << 16.0 << 2.5;
    QTest::newRow("thin rectangle of a negative size") << QByteArray("180 100.51 -160 -0.02 re f") << 200 << 16.0 << 2.5;
    // A fifth of a pixel is seen, so it is not widened
    QTest::newRow("narrow rectangle, which is not thin") << QByteArray("20 100.4 160 0.2 re f") << 200 << 32.0 << 2.5;
    QTest::newRow("rectangle, which is not thin") << QByteArray("20 100 160 2 re f") << 200 << 320.0 << 3.2;
    // One quarter of the size: the height 0.2 is 0.05 of a pixel, the length 160 is 40 pixels
    QTest::newRow("rectangle thin only on a small page") << QByteArray("20 100 160 0.2 re f") << 50 << 4.0 << 0.65;
    // The longest side is sqrt(2) * 100, the extent of the parallelogram along it is longer by 0.1 / sqrt(2), its width is 0.0707
    QTest::newRow("thin slanted shape") << QByteArray("20 20 m 120 120 l 120 120.1 l 20 20.1 l h f") << 200 << 14.15 << 2.2;
    // Eight rectangles of one path at one place cover together two pixels, that is one. The even-odd rule must not subtract them.
    QTest::newRow("thin rectangles over each other") << QByteArray("20 100.5 160 0 re ").repeated(8) + "f*" << 200 << 160.0 << 1.6;
    // A thin hole stays as it is: 160 * 160 - 100 * 0.02
    QTest::newRow("thin hole") << QByteArray("20 20 160 160 re 50 100.4 100 0.02 re f*") << 200 << 25598.0 << 1.5;
    QTest::newRow("thin rectangle beside a thick one") << QByteArray("20 20 160 20 re 20 100.4 160 0.02 re f") << 200 << 3216.0 << 2.5;

    QTest::newRow("thin line") << QByteArray("0.02 w 20 100.5 m 180 100.5 l S") << 200 << 16.0 << 2.5;
    QTest::newRow("narrow line, which is not thin") << QByteArray("0.2 w 20 100.5 m 180 100.5 l S") << 200 << 32.0 << 2.5;
    QTest::newRow("line of zero width") << QByteArray("0 w 20 100 m 180 100 l S") << 200 << 160.0 << 3.2;
    QTest::newRow("thin slanted line") << QByteArray("0.02 w 20 20 m 120 120 l S") << 200 << 14.142 << 1.5;
    QTest::newRow("thin line under a clip") << QByteArray("50 0 m 150 0 l 150 200 l 50 200 l 49 100 l h W n 0.02 w 20 50.5 m 180 50.5 l S") << 200 << 10.05 << 1.6;
    QTest::newRow("dashes of a thin line") << QByteArray("0.02 w [10 10] 0 d 20 100.5 m 180 100.5 l S") << 200 << 8.0 << 1.3;
    // The stroke of a filled object keeps its width, whatever is its color: 50.02 * 50.02 (the widened one: 50.1 * 50.1 = 2510)
    QTest::newRow("thin stroke of a filled area") << QByteArray("0.02 w 50 50 50 50 re B") << 200 << 50.02 * 50.02 << 3.0;
    QTest::newRow("thin stroke of another color") << QByteArray("0.02 w 1 0 0 RG 50 50 50 50 re B") << 200 << 50.02 * 50.02 << 3.0;
    QTest::newRow("stroke of zero width of a filled area") << QByteArray("0 w 50 50 50 50 re B") << 200 << 51.0 * 51.0 << 5.0;
    QTest::newRow("stroke of zero width of another color") << QByteArray("0 w 1 0 0 RG 50 50 50 50 re B") << 200 << 51.0 * 51.0 << 5.0;
    QTest::newRow("line, which is not thin") << QByteArray("2 w 20 100 m 180 100 l S") << 200 << 320.0 << 3.2;
    // The matrix has the scales 1 and 0.01, so the pen of the width 5 is an ellipse of 5 x 0.05 pixels. Its shorter axis is
    // lengthened: a horizontal line has the thickness 0.1, a vertical one 5.
    QTest::newRow("horizontal line of a flat pen") << QByteArray("1 0 0 0.01 0 0 cm 5 w 20 10050 m 180 10050 l S") << 200 << 16.0 << 2.5;
    QTest::newRow("vertical line of a flat pen") << QByteArray("1 0 0 0.01 0 0 cm 5 w 100 2000 m 100 18000 l S") << 200 << 800.0 << 8.0;
    // The same turned by the matrix: the scales along the diagonals
    QTest::newRow("line of a slanted flat pen") << QByteArray("0.70710678 0.70710678 -0.0070710678 0.0070710678 100 0 cm 5 w 20 0 m 100 0 l S") << 200 << 8.0 << 1.3;
    // The dashes are measured in the user space: 8 dashes of 1000 units are 8 dashes of 10 pixels
    QTest::newRow("dashes of a flat pen") << QByteArray("1 0 0 0.01 0 0 cm 5 w [1000 1000] 0 d 100 2000 m 100 18000 l S") << 200 << 400.0 << 6.0;

    // The area of the hexagon: the rectangle 180 x 80 and two triangles of the base 180 and the height 50
    QTest::newRow("clip by a hexagon") << QByteArray("100 10 m 190 60 l 190 140 l 100 190 l 10 140 l 10 60 l h W n 0 0 200 200 re f") << 200 << 14400.0 + 9000.0 << 25.0;
    // A thin clip has its own coverage also inside of another clip, whose sides it touches, and it does not paint beside itself
    QTest::newRow("thin clip inside of a clip with the same sides") << QByteArray("50 20 100 160 re W n 50 100 100 0.5 re W n 0 0 200 200 re f") << 200 << 50.0 << 1.0;
    QTest::newRow("thin column inside of a clip with the same sides") << QByteArray("50 20 100 160 re W n 100 20 0.5 160 re W n 0 0 200 200 re f") << 200 << 80.0 << 1.6;
    QTest::newRow("thin clip and 200 objects") << QByteArray("100 50 1 100 re W n ") + QByteArray("0 0 200 200 re f ").repeated(200) << 200 << 100.0 << 0.0;
    QTest::newRow("thin clip outside of the page and 200 objects") << QByteArray("300 50 1 100 re W n ") + QByteArray("0 0 200 200 re f ").repeated(200) << 200 << 0.0 << 0.0;
    QTest::newRow("thin clip three times") << QByteArray("50 100 100 0.5 re W n ").repeated(3) + "0 0 200 200 re f" << 200 << 50.0 << 1.0;
    QTest::newRow("thin area in its own clip") << QByteArray("50 100 100 0.5 re W n 50 100 100 0.5 re f") << 200 << 50.0 << 1.0;
    QTest::newRow("cells of a table of the height of a pixel") << QByteArray("q 50 100 100 4.5 re W n 50 100 100 4.5 re W n 50 100 100 4.5 re f Q q 50 50 100 4.5 re W n 50 50 100 4.5 re W n 50 50 100 4.5 re f Q") << 40 << 20.0 * 1.8 << 1.0;

    // Curves and lines much larger than the page. The arc is a quarter of a circle, its middle is in the center of the page and it is a line under 45 degrees
    // there: the side of the center of the circle is a half of the page, and a stroke of the width 4 is the square less two triangles.
    for (const double radius : { 1e8, 3e9, 1e12 })
    {
        constexpr double CONTROL = 0.5522847498;
        const double center = 100.0 - radius * (4.0 + 3.0 * CONTROL) / 8.0;
        auto point = [center, radius](double x, double y) { return QByteArray::number(center + x * radius, 'f', 4) + " " + QByteArray::number(center + y * radius, 'f', 4) + " "; };
        const QByteArray arc = point(1, 0) + "%1 " + point(1, CONTROL) + point(CONTROL, 1) + point(0, 1) + "c ";
        const QByteArray area = point(0, 0) + "m " + QByteArray(arc).replace("%1", "l") + "h ";
        const double cornerSide = 200.0 - 2.0 * std::sqrt(2.0);
        QTest::addRow("arc of the radius %g, fill", radius) << area + "f" << 200 << 20000.0 << 20.0;
        QTest::addRow("arc of the radius %g, clip", radius) << area + "W n 0 0 200 200 re f" << 200 << 20000.0 << 20.0;
        QTest::addRow("arc of the radius %g, stroke", radius) << "4 w " + QByteArray(arc).replace("%1", "m") + "S" << 200 << 40000.0 - cornerSide * cornerSide << 8.0;
    }
    // The edge of a line of the width 1.2 x 10^9 is y = 100
    QTest::newRow("line wider than all coordinates") << QByteArray("1200000000 w 0 -599999900 m 200 -599999900 l S") << 200 << 20000.0 << 20.0;
    // The dashes 10 and the gaps 10 of a line, which is much longer than the page
    QTest::newRow("dashes of a long line") << QByteArray("4 w [10 10] 0 d -1000000 100 m 1000000 100 l S") << 200 << 400.0 << 1.0;
    QTest::newRow("dashes of a very long line") << QByteArray("4 w [10 10] 0 d -10000000000 100 m 10000000000 100 l S") << 200 << 400.0 << 1.0;

    QTest::newRow("clip by a hexagon and a rectangle") << QByteArray("100 10 m 190 60 l 190 140 l 100 190 l 10 140 l 10 60 l h W n 0 0 100 200 re W n 0 0 200 200 re f") << 200 << 11700.0 << 15.0;
}

void PageDrawingTest::coveredArea()
{
    QFETCH(QByteArray, content);
    QFETCH(int, size);
    QFETCH(double, area);
    QFETCH(double, tolerance);

    const PDFDocument document = Helper::createDocument({ "", content, {} });
    for (const TestEngine engine : TEST_ENGINES)
    {
        const QImage image = Helper::draw(document, engine, QSize(size, size));
        const double ink = Helper::getInk(image, image.rect());
        if (qstrcmp(QTest::currentDataTag(), "thin slanted line") == 0 && (engine == TestEngine::Direct || engine == TestEngine::Compiled))
        {
            // QPainter draws the lines of the width up to one pixel by another algorithm: the width is measured in each column
            // of a line under 45 degrees, not perpendicularly to it
            QVERIFY2(std::abs(ink - 10.0) <= tolerance, qPrintable(QString::number(ink)));
            continue;
        }
        QVERIFY2(std::abs(ink - area) <= tolerance, qPrintable(QString("%1: the area is %2, expected %3").arg(Helper::getEngineName(engine)).arg(ink).arg(area)));
    }
}

void PageDrawingTest::wideLines_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<double>("area");
    QTest::addColumn<double>("tolerance");
    QTest::addColumn<std::vector<TestColor>>("colors");

    // 8.4.3.2: the line width is a length of the user space, so under the matrix 0.001 the width 40000 is 40 pixels. All the expected values
    // are of the page: the line from 20 to 180 is the rectangle 160 x 40 around y = 100.
    const QByteArray matrix = "0.001 0 0 0.001 0 0 cm ";
    const QByteArray line = "20000 100000 m 180000 100000 l S";
    const std::vector<TestColor> wholeLine = { { 25, 85, 0, 0, 0 }, { 100, 115, 0, 0, 0 }, { 175, 85, 0, 0, 0 }, { 100, 75, 1, 1, 1 }, { 100, 125, 1, 1, 1 }, { 10, 100, 1, 1, 1 } };
    QTest::newRow("line") << matrix + "40000 w " + line << 160.0 * 40.0 << 2.5 << wholeLine;
    QTest::newRow("largest width of a pen") << matrix + "32767 w " + line << 160.0 * 32.767 << 5.0 << std::vector<TestColor>{ { 100, 86, 0, 0, 0 }, { 100, 114, 0, 0, 0 }, { 100, 80, 1, 1, 1 } };
    QTest::newRow("first larger width") << matrix + "32768 w " + line << 160.0 * 32.768 << 5.0 << std::vector<TestColor>{ { 100, 86, 0, 0, 0 }, { 100, 114, 0, 0, 0 }, { 100, 80, 1, 1, 1 } };
    QTest::newRow("matrix 0.00001") << QByteArray("0.00001 0 0 0.00001 0 0 cm 4000000 w 2000000 10000000 m 18000000 10000000 l S") << 160.0 * 40.0 << 2.5 << wholeLine;
    // The pen is an ellipse 400 x 40, a horizontal line has the thickness 40
    QTest::newRow("matrix of two scales") << QByteArray("0.01 0 0 0.001 0 0 cm 40000 w 2000 100000 m 18000 100000 l S") << 160.0 * 40.0 << 2.5 << wholeLine;
    QTest::newRow("line after it") << "q " + matrix + "40000 w " + line + " Q 2 w 20 20 m 180 20 l S" << 160.0 * 42.0 << 2.5 << wholeLine;

    // 8.4.3.6: the dashes are lengths of the user space too. The phase 40 is the beginning of the gap 20 - 60, then the dash 60 - 100.
    const std::vector<TestColor> dashes = { { 40, 100, 1, 1, 1 }, { 80, 85, 0, 0, 0 }, { 120, 100, 1, 1, 1 }, { 160, 115, 0, 0, 0 } };
    QTest::newRow("dashes") << matrix + "40000 w [40000 40000] 40000 d " + line << 80.0 * 40.0 << 2.5 << dashes;
    QTest::newRow("phase of many periods") << matrix + "40000 w [40000 40000] 80000040000 d " + line << 80.0 * 40.0 << 2.5 << dashes;
    QTest::newRow("dashes much shorter than the width") << matrix + "40000 w [2000 2000] 0 d " + line << 80.0 * 40.0 << 2.5 << std::vector<TestColor>{ { 20.5, 85, 0, 0, 0 }, { 23.5, 85, 1, 1, 1 } };
    // The line is 0.08 wide, so it is widened to 0.1
    QTest::newRow("dashes of a thin line") << QByteArray("0.000002 0 0 0.000002 0 0 cm 40000 w [20000000 20000000] 0 d 10000000 50250000 m 90000000 50250000 l S") << 80.0 * 0.1 << 1.3 << std::vector<TestColor>();

    // 8.4.3.3, 8.5.3.2: a point with round caps is a circle of the radius 20 (a line of 0.01 of its width stands for the point: 0.4 x 40 more)
    QTest::newRow("point with round caps") << matrix + "40000 w 1 J 100000 100000 m 100000 100000 l S" << 400.0 * 3.14159265 << 16.0 << std::vector<TestColor>{ { 100, 118, 0, 0, 0 }, { 116, 116, 1, 1, 1 } };

    // 8.4.3.5: a right angle in (60, 60) has the miter length sqrt(2) of the width, its corner is (40, 40); a bevel ends at the line from (40, 60) to
    // (60, 40), half of the square 20 x 20 is missing. The line has 2 x 80 x 40, the common part 20 x 20 and the corner 20 x 20.
    const QByteArray corner = "60000 140000 m 60000 60000 l 140000 60000 l S";
    const double cornerArea = 2.0 * 80.0 * 40.0 - 20.0 * 20.0 + 20.0 * 20.0;
    QTest::newRow("miter join") << matrix + "40000 w 10 M " + corner << cornerArea << 2.5 << std::vector<TestColor>{ { 43, 43, 0, 0, 0 } };
    QTest::newRow("miter join of a huge limit") << matrix + "40000 w 1000000000 M " + corner << cornerArea << 2.5 << std::vector<TestColor>{ { 43, 43, 0, 0, 0 } };
    QTest::newRow("miter join over the limit") << matrix + "40000 w 1.4 M " + corner << cornerArea - 200.0 << 2.5 << std::vector<TestColor>{ { 43, 43, 1, 1, 1 }, { 53, 53, 0, 0, 0 } };

    // A square from 60 to 140: with the line it is a square from 40 to 160
    QTest::newRow("filled and stroked") << matrix + "40000 w 60000 60000 80000 80000 re B" << 120.0 * 120.0 << 2.5 << std::vector<TestColor>{ { 45, 45, 0, 0, 0 }, { 100, 100, 0, 0, 0 } };
    QTest::newRow("stroked by a pattern") << matrix + "/Pattern CS /P SCN 40000 w " + line << 160.0 * 40.0 << 2.5 << wholeLine;
    // The glyph "B" is the square from 60 to 180 in the size 200, the hole of its stroke is from 80 to 160; the page ends at 200
    QTest::newRow("stroked text") << matrix + "40000 w BT /T 200 Tf 1000 0 0 1000 0 0 Tm 1 Tr (B) Tj ET" << 160.0 * 160.0 - 80.0 * 80.0 << 5.0 << std::vector<TestColor>{ { 45, 100, 0, 0, 0 }, { 75, 100, 0, 0, 0 }, { 120, 120, 1, 1, 1 } };
    QTest::newRow("filled and stroked text") << matrix + "40000 w BT /T 200 Tf 1000 0 0 1000 0 0 Tm 2 Tr (B) Tj ET" << 160.0 * 160.0 << 5.0 << std::vector<TestColor>{ { 45, 100, 0, 0, 0 }, { 120, 120, 0, 0, 0 } };
    QTest::newRow("text stroked by a pattern") << matrix + "/Pattern CS /P SCN 40000 w BT /T 200 Tf 1000 0 0 1000 0 0 Tm 1 Tr (B) Tj ET" << 160.0 * 160.0 - 80.0 * 80.0 << 5.0 << std::vector<TestColor>{ { 45, 100, 0, 0, 0 }, { 120, 120, 1, 1, 1 } };

    // The minimal width 0.1 of a thin line is 50000 units of this space
    QTest::newRow("thin line of a small matrix") << QByteArray("0.000002 0 0 0.000002 0 0 cm 1 w 10000000 50250000 m 90000000 50250000 l S") << 16.0 << 2.5 << std::vector<TestColor>();
}

void PageDrawingTest::wideLines()
{
    QFETCH(QByteArray, content);
    QFETCH(double, area);
    QFETCH(double, tolerance);
    QFETCH(std::vector<TestColor>, colors);

    std::vector<PageObject> objects = Helper::createFont(5, Helper::createOverlappingFont(), "0 ");
    objects.push_back(PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 0 200 200 re f"));
    const TestPage page{ "/Font << /T 5 0 R >> /Pattern << /P 8 0 R >>", content, objects };
    const PDFDocument document = Helper::createDocument(page);
    for (const TestEngine engine : TEST_ENGINES)
    {
        const QImage image = Helper::draw(document, engine);
        const double ink = Helper::getInk(image, image.rect());
        QVERIFY2(std::abs(ink - area) <= tolerance, qPrintable(QString("%1: the area is %2, expected %3").arg(Helper::getEngineName(engine)).arg(ink).arg(area)));
    }
    const QByteArray difference = Helper::check(page, colors);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::wideLineOnVectorDevice()
{
    // The compiled page drawn to a device, which keeps the lines: the line of the width 40, then a rectangle, whose matrix is not changed by it
    const PDFDocument document = Helper::createDocument({ "", "0.001 0 0 0.001 0 0 cm 40000 w 20000 100000 m 180000 100000 l S 20000 20000 160000 10000 re f", {} });
    Helper::Context context(&document);
    const PDFRenderer renderer(&document, &context.fontCache, &context.iccProfileCache, &context.cms, &context.activity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());
    PDFPrecompiledPage compiledPage;
    renderer.compile(&compiledPage, 0);
    QPicture picture;
    {
        QPainter painter(&picture);
        compiledPage.draw(&painter, context.page->getCropBox(), QTransform(), PDFRenderer::getDefaultFeatures(), 1.0);
    }

    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.drawPicture(0, 0, picture);
    }
    const double ink = Helper::getInk(image, image.rect());
    QVERIFY2(std::abs(ink - 160.0 * 50.0) <= 5.0, qPrintable(QString::number(ink)));
}

void PageDrawingTest::smallTextIsNotWidened()
{
    // The stem of "l" of the size 5 is thinner than a half of a pixel. A glyph has the area of its outline (10.7.4 leaves the
    // glyphs to another algorithm), so the area is 1 / 400 of the area of the glyph of the size 100.
    const std::vector<PageObject> objects = Helper::createFont(5);
    const PDFDocument large = Helper::createDocument({ "/Font << /T 5 0 R >>", "BT /T 100 Tf 80 50 Td (l) Tj ET", objects });
    const PDFDocument small = Helper::createDocument({ "/Font << /T 5 0 R >>", "BT /T 5 Tf 80 50 Td (l) Tj ET", objects });
    const PDFDocument smallStroked = Helper::createDocument({ "/Font << /T 5 0 R >>", "0.001 w BT /T 5 Tf 2 Tr 80 50 Td (l) Tj ET", objects });
    for (const TestEngine engine : TEST_ENGINES)
    {
        const double largeInk = Helper::getInk(Helper::draw(large, engine), QRect(0, 0, 200, 200));
        const double smallInk = Helper::getInk(Helper::draw(small, engine), QRect(0, 0, 200, 200));
        QVERIFY2(largeInk > 500.0, qPrintable(QString::number(largeInk)));
        QVERIFY2(std::abs(smallInk - largeInk / 400.0) <= 0.1 * largeInk / 400.0, qPrintable(QString("%1: %2, expected %3").arg(Helper::getEngineName(engine)).arg(smallInk).arg(largeInk / 400.0)));

        // The same glyph with a stroke, which adds nothing to be seen: the width is 0.001
        const double strokedInk = Helper::getInk(Helper::draw(smallStroked, engine), QRect(0, 0, 200, 200));
        QVERIFY2(std::abs(strokedInk - largeInk / 400.0) <= 0.1 * largeInk / 400.0, qPrintable(QString("%1, stroked: %2, expected %3").arg(Helper::getEngineName(engine)).arg(strokedInk).arg(largeInk / 400.0)));
    }
}

void PageDrawingTest::strokeOfFilledText()
{
    // The rendering mode 2 with a thin line makes a glyph a little bolder: the line of the width 0.1 adds 0.05 on each side of the outline,
    // so the stem of "l" (100 units high, about 7 units wide in the size 100) grows by less than 2 %. A stroke of one pixel would
    // add 0.5 on each side, about 14 %. The text, which is only stroked (mode 1) by a line of the width 0.001, has the minimal width 0.1.
    const std::vector<PageObject> objects = Helper::createFont(5);
    const PDFDocument filled = Helper::createDocument({ "/Font << /T 5 0 R >>", "0.1 w BT /T 100 Tf 80 50 Td (l) Tj ET", objects });
    const PDFDocument bold = Helper::createDocument({ "/Font << /T 5 0 R >>", "0.1 w BT /T 100 Tf 2 Tr 80 50 Td (l) Tj ET", objects });
    const PDFDocument stroked = Helper::createDocument({ "/Font << /T 5 0 R >>", "0.001 w BT /T 100 Tf 1 Tr 80 50 Td (l) Tj ET", objects });
    for (const TestEngine engine : TEST_ENGINES)
    {
        const double filledInk = Helper::getInk(Helper::draw(filled, engine), QRect(0, 0, 200, 200));
        const double boldInk = Helper::getInk(Helper::draw(bold, engine), QRect(0, 0, 200, 200));
        const double strokedInk = Helper::getInk(Helper::draw(stroked, engine), QRect(0, 0, 200, 200));
        QVERIFY2(boldInk >= filledInk && boldInk <= 1.03 * filledInk, qPrintable(QString("%1: %2, filled %3").arg(Helper::getEngineName(engine)).arg(boldInk).arg(filledInk)));
        // Two sides of the height of the glyph (72.9 % of the size at least), a tenth of a pixel wide
        QVERIFY2(strokedInk >= 14.0 && strokedInk <= 20.0, qPrintable(QString("%1: %2").arg(Helper::getEngineName(engine)).arg(strokedInk)));
    }
}

void PageDrawingTest::thinPatternAreas_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<double>("area");
    QTest::addColumn<double>("compiledArea");
    QTest::addColumn<double>("tolerance");

    // The rule of the minimal width holds also for the areas painted by a pattern. The compiled page does not know the size of its pixels, it
    // has one half of a point instead of it, so its minimal widths are 0.05, 0.125 and 0.5.
    const QByteArray fill = "/Pattern cs /P scn ";
    const QByteArray stroke = "/Pattern CS /P SCN ";
    QTest::newRow("narrow rectangle") << fill + "20 100.4 160 0.2 re f" << 32.0 << 32.0 << 2.5;
    QTest::newRow("thin rectangle") << fill + "20 100.5 160 0.02 re f" << 16.0 << 8.0 << 2.5;
    QTest::newRow("rectangle of zero height") << fill + "20 100.5 160 0 re f" << 40.0 << 20.0 << 2.5;
    QTest::newRow("rectangle of zero height beside a thick one") << fill + "20 20 160 20 re 20 100.5 160 0 re f" << 3240.0 << 3220.0 << 2.5;
    QTest::newRow("thin line") << stroke + "0.02 w 20 100.5 m 180 100.5 l S" << 16.0 << 8.0 << 2.5;
    QTest::newRow("line of zero width") << stroke + "0 w 20 100.5 m 180 100.5 l S" << 160.0 << 80.0 << 2.5;
    // The stroke of a filled object is not widened: 50.02 * 50.02 (a widened one: 50.1 * 50.1 = 2510, 50.05 * 50.05 = 2505)
    QTest::newRow("thin stroke of a filled area") << stroke + "0.02 w 50 50 50 50 re B" << 2502.0 << 2502.0 << 1.9;
}

void PageDrawingTest::thinPatternAreas()
{
    QFETCH(QByteArray, content);
    QFETCH(double, area);
    QFETCH(double, compiledArea);
    QFETCH(double, tolerance);

    const PDFDocument document = Helper::createDocument({ "/Pattern << /P 5 0 R >>", content, { PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 0 200 200 re f") } });
    for (const TestEngine engine : TEST_ENGINES)
    {
        const double expected = engine == TestEngine::Direct ? area : compiledArea;
        const double ink = Helper::getInk(Helper::draw(document, engine), QRect(0, 0, 200, 200));
        QVERIFY2(std::abs(ink - expected) <= tolerance, qPrintable(QString("%1: the area is %2, expected %3").arg(Helper::getEngineName(engine)).arg(ink).arg(expected)));
    }
}

void PageDrawingTest::onlyObjectOfClip_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<double>("area");
    QTest::addColumn<double>("tolerance");

    // The clip with one filled object only can be drawn as the filled shape of the clip. The area of the hexagon is 23400 (coveredArea), its
    // lower half under y = 100 has 11700. All the objects are black, the tolerance is that of a smoothed edge.
    const QByteArray clip = Helper::HEXAGON_CLIP;
    const QByteArray shape = "100 10 m 190 60 l 190 140 l 100 190 l 10 140 l 10 60 l h ";
    QTest::newRow("area over the clip") << QByteArray("q " + clip + "0 0 200 200 re f Q") << 23400.0 << 20.0;
    QTest::newRow("area exactly around the clip") << QByteArray("q " + clip + "10 10 180 180 re f Q") << 23400.0 << 20.0;
    QTest::newRow("area over the clip under a matrix") << QByteArray("q " + clip + "2 0 0 4 0 0 cm 0 0 100 50 re f Q") << 23400.0 << 20.0;
    QTest::newRow("clip under a matrix") << QByteArray("q 0.5 0 0 2 0 0 cm 200 5 m 380 30 l 380 70 l 200 95 l 20 70 l 20 30 l h W n 2 0 0 0.5 0 0 cm 0 0 200 200 re f Q") << 23400.0 << 20.0;
    // The first matrix has ended by Q
    QTest::newRow("matrix after Q") << QByteArray("q 1 0 0 0.4 0 0 cm 0 0 5 5 re f Q q " + clip + "2 0 0 2 0 0 cm 0 0 100 100 re f Q") << 23410.0 << 20.0;
    // The edge has the coverage of the shape, not its square: that would be less by about 80
    QTest::newRow("the same shape") << QByteArray("q " + clip + shape + "f Q") << 23400.0 << 20.0;
    QTest::newRow("area over a part of the clip") << QByteArray("q " + clip + "0 0 200 100 re f Q") << 11700.0 << 20.0;
    // The matrix makes the area lower, up to y = 80: the triangle under y = 60 and the rectangle over it, 4500 + 180 * 20
    QTest::newRow("area over a part of the clip under a matrix") << QByteArray("q " + clip + "1 0 0 0.4 0 0 cm 0 0 200 200 re f Q") << 8100.0 << 20.0;
    QTest::newRow("two areas") << QByteArray("q " + clip + "0 0 200 100 re f 0 100 200 100 re f Q") << 23400.0 << 20.0;
    QTest::newRow("area and an object after it") << QByteArray("q " + clip + "0 0 200 200 re f 0 0 200 9 re f Q") << 23400.0 << 20.0;
    // The first clip is the lower half, the second one is the hexagon
    QTest::newRow("clip inside of a clip") << QByteArray("q 0 0 m 200 0 l 200 100 l 100 100 l 0 100 l h W n q " + clip + "0 0 200 200 re f Q Q") << 11700.0 << 20.0;
    // Two squares 80 x 80 with the common part 40 x 40 outside of the even-odd rule: 2 * (6400 - 1600)
    QTest::newRow("clip by the even-odd rule") << QByteArray("q 40 40 80 80 re 80 80 80 80 re W* n 0 0 200 200 re f Q") << 9600.0 << 1.0;
    // The same path with two rules: the clip is the even-odd one, the fill the nonzero one
    QTest::newRow("the same shape with another rule") << QByteArray("q 40 40 80 80 re 80 80 80 80 re W* n 40 40 80 80 re 80 80 80 80 re f Q") << 9600.0 << 1.0;
    QTest::newRow("stroke of the clip") << QByteArray("q " + clip + "400 w 0 100 m 200 100 l S Q") << 23400.0 << 20.0;
    QTest::newRow("stroke around the clip") << QByteArray("q " + clip + "4 w 5 5 190 190 re S Q") << 0.0 << 0.1;
    // A clip is exactly its area, it is not widened: a triangle of the height 0.05
    QTest::newRow("thin clip") << QByteArray("q 20 100.4 m 180 100.4 l 100 100.45 l h W n 0 0 200 200 re f Q") << 4.0 << 1.0;
}

void PageDrawingTest::onlyObjectOfClip()
{
    QFETCH(QByteArray, content);
    QFETCH(double, area);
    QFETCH(double, tolerance);

    const PDFDocument document = Helper::createDocument({ "", content, {} });
    for (const TestEngine engine : TEST_ENGINES)
    {
        if (engine == TestEngine::Direct)
        {
            // A page, which is not compiled, does not know, that the object is the only one
            continue;
        }
        const double ink = Helper::getInk(Helper::draw(document, engine), QRect(0, 0, 200, 200));
        QVERIFY2(std::abs(ink - area) <= tolerance, qPrintable(QString("%1: the area is %2, expected %3").arg(Helper::getEngineName(engine)).arg(ink).arg(area)));
    }
}

void PageDrawingTest::clipIsSmoothedOnce()
{
    // The edge of a clip in the engine of Blend2D: the coverage of a pixel at the edge is applied once to all the objects drawn under
    // the clip, so two black objects over each other cover the same area as one (23400, see coveredArea). Applied to each
    // object, a pixel covered by one half would have 1 - 0.5 * 0.5 = 0.75. The same clip set twice is the same area too: the
    // shapes are intersected, their coverages are not multiplied.
    const QByteArray clip = "100 10 m 190 60 l 190 140 l 100 190 l 10 140 l 10 60 l h W n ";
    for (const QByteArray& content : { clip + "0 0 200 200 re f 0 0 200 200 re f 0 0 200 200 re f", clip + clip + clip + "0 0 200 200 re f", "q " + clip + "0 0 200 200 re f q 0 0 200 200 re W n 0 0 200 200 re f Q 0 0 200 200 re f Q" })
    {
        const PDFDocument document = Helper::createDocument({ "", content, {} });
        for (const TestEngine engine : { TestEngine::Blend2D, TestEngine::Blend2DThreads })
        {
            const double ink = Helper::getInk(Helper::draw(document, engine), QRect(0, 0, 200, 200));
            QVERIFY2(std::abs(ink - 23400.0) <= 15.0, qPrintable(QString("%1: %2").arg(QString::fromLatin1(content)).arg(ink)));
        }
    }
}

void PageDrawingTest::textClip_data()
{
    QTest::addColumn<QByteArray>("textState");
    QTest::addColumn<QByteArray>("text");

    QTest::newRow("glyphs beside each other") << QByteArray("/T 80 Tf 10 60 Td") << QByteArray("(AB) Tj (8) Tj");
    // The advance is negative, so the glyphs overlap: they are one path of the nonzero rule (9.3.6), their common part belongs to the clip
    QTest::newRow("glyphs over each other") << QByteArray("/T 100 Tf 60 60 Td -50 Tc") << QByteArray("(HE8) Tj");
    QTest::newRow("glyphs of two sizes") << QByteArray("/T 60 Tf 10 20 Td") << QByteArray("(Ab) Tj /T 90 Tf 0 70 Td (g&) Tj");
}

void PageDrawingTest::textClip()
{
    QFETCH(QByteArray, textState);
    QFETCH(QByteArray, text);

    // The page filled under the clip by the text is the text filled by the same color
    const std::vector<PageObject> objects = Helper::createFont(5);
    const PDFDocument clipped = Helper::createDocument({ "/Font << /T 5 0 R >>", "BT 7 Tr " + textState + " " + text + " ET 0 0 200 200 re f", objects });
    const PDFDocument filled = Helper::createDocument({ "/Font << /T 5 0 R >>", "BT " + textState + " " + text + " ET", objects });
    for (const TestEngine engine : TEST_ENGINES)
    {
        const QImage clippedImage = Helper::draw(clipped, engine);
        const QImage filledImage = Helper::draw(filled, engine);
        const double ink = Helper::getInk(filledImage, filledImage.rect());
        QVERIFY(ink > 1000.0);

        double difference = 0.0;
        int darkPixels = 0;
        for (int row = 0; row < filledImage.height(); ++row)
        {
            for (int column = 0; column < filledImage.width(); ++column)
            {
                const int clippedValue = qGreen(clippedImage.pixel(column, row));
                const int filledValue = qGreen(filledImage.pixel(column, row));
                difference += std::abs(clippedValue - filledValue) / 255.0;
                darkPixels += filledValue == 0 && clippedValue > 64;
            }
        }
        // The smoothed edges of overlapping glyphs differ: the coverages of the subpaths of one path are added, two glyphs
        // are painted over each other. Nothing else differs.
        QVERIFY2(darkPixels == 0, qPrintable(QString("%1: %2 pixels").arg(Helper::getEngineName(engine)).arg(darkPixels)));
        QVERIFY2(difference <= 0.02 * ink, qPrintable(QString("%1: %2 of %3").arg(Helper::getEngineName(engine)).arg(difference).arg(ink)));
    }
}

void PageDrawingTest::textClipOfManyGlyphs()
{
    // One text object with 94 different glyphs of a font in 45 sizes, that is 4230 outlines, more than the 4096 kept by the processor. Each line is scaled
    // to the same size 3. The area painted under this clip is the area of the text painted directly.
    QByteArray characters;
    for (char character = 33; character < 127; ++character)
    {
        characters += (character == '(' || character == ')' || character == '\\' ? "\\" : "") + QByteArray(1, character);
    }
    auto createContent = [&characters](const char* mode)
    {
        QByteArray content = QByteArray("BT ") + mode + " Tr ";
        for (int size = 1; size <= 45; ++size)
        {
            const QByteArray scale = QByteArray::number(3.0 / size, 'f', 6);
            content += "/T " + QByteArray::number(size) + " Tf " + scale + " 0 0 " + scale + " 5 " + QByteArray::number(4 * size + 5) + " Tm (" + characters + ") Tj ";
        }
        return content + "ET ";
    };

    const std::vector<PageObject> font = Helper::createFont(5);
    const QSize size(800, 800);
    const QImage clippedImage = Helper::draw(Helper::createDocument({ "/Font << /T 5 0 R >>", createContent("7") + "0 0 200 200 re f", font }), TestEngine::Compiled, size);
    const QImage paintedImage = Helper::draw(Helper::createDocument({ "/Font << /T 5 0 R >>", createContent("0"), font }), TestEngine::Compiled, size);
    for (const QRect& rect : { QRect(0, 0, 800, 100), QRect(0, 350, 800, 100), QRect(0, 700, 800, 100) })
    {
        const double expected = Helper::getInk(paintedImage, rect);
        const double ink = Helper::getInk(clippedImage, rect);
        QVERIFY(expected > 1000.0);
        QVERIFY2(std::abs(ink - expected) < 0.02 * expected, qPrintable(QString("%1, expected %2").arg(ink).arg(expected)));
    }
}

void PageDrawingTest::glyphOutlines_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<std::vector<TestColor>>("colors");

    // 9.3.6: the area of a glyph is that of a path filled by the nonzero rule (8.5.3.3.2). In the size 200 the squares of "A" are 20 - 140 and
    // 60 - 180 (the winding number of the common part is 2), the square 30 - 50 of the opposite direction has the winding number 0.
    const TestColor hole{ 40, 40, 1, 1, 1 };
    const TestColor outside{ 160, 40, 1, 1, 1 };
    const TestColor white{ 100, 100, 1, 1, 1 };
    auto inside = [](double red, double green, double blue) { return std::vector<TestColor>{ { 30, 100, red, green, blue }, { 100, 100, red, green, blue }, { 160, 160, red, green, blue } }; };
    auto addRow = [](const char* name, const QByteArray& content, std::vector<TestColor> colors, std::vector<TestColor> others)
    {
        colors.insert(colors.end(), others.begin(), others.end());
        QTest::newRow(name) << QByteArray("1 0 0 rg 0 0 1 RG 4 w " + content) << std::move(colors);
    };
    const TestColor stroke{ 60, 100, 0, 0, 1 };
    const QByteArray cover = " ET 0 1 0 rg 0 0 200 200 re f";
    addRow("0 fill", "BT /T 200 Tf 0 Tr (A) Tj ET", inside(1, 0, 0), { hole, outside });
    addRow("1 stroke", "BT /T 200 Tf 1 Tr (A) Tj ET", { }, { hole, outside, stroke, white });
    addRow("2 fill and stroke", "BT /T 200 Tf 2 Tr (A) Tj ET", inside(1, 0, 0), { hole, outside, stroke });
    addRow("3 invisible", "BT /T 200 Tf 3 Tr (A) Tj ET", { }, { hole, outside, white });
    addRow("4 fill and clip", "BT /T 200 Tf 4 Tr (A) Tj" + cover, inside(0, 1, 0), { hole, outside });
    addRow("5 stroke and clip", "BT /T 200 Tf 5 Tr (A) Tj" + cover, inside(0, 1, 0), { hole, outside });
    addRow("6 fill, stroke and clip", "BT /T 200 Tf 6 Tr (A) Tj" + cover, inside(0, 1, 0), { hole, outside });
    addRow("7 clip", "BT /T 200 Tf 7 Tr (A) Tj" + cover, inside(0, 1, 0), { hole, outside });
    addRow("fill by a pattern", "/Pattern cs /P scn BT /T 200 Tf (A) Tj ET", inside(0, 1, 1), { hole, outside });
    addRow("mirrored", "BT /T 200 Tf -1 0 0 1 200 0 Tm (A) Tj ET", { { 170, 100, 1, 0, 0 }, { 100, 100, 1, 0, 0 }, { 40, 160, 1, 0, 0 } }, { { 160, 40, 1, 1, 1 }, { 40, 40, 1, 1, 1 } });

    // The glyphs are painted one at a time, so they cover each other always. In a clip they are subpaths of one path: two squares of opposite
    // directions have the winding number 0 in the common part (NOTE 2 of 9.3.6), of the same direction 2. The advance of the glyphs is 0.
    addRow("glyphs of opposite directions", "BT /T 200 Tf (BC) Tj ET", inside(1, 0, 0), { outside });
    addRow("clip by glyphs of opposite directions", "BT /T 200 Tf 7 Tr (BC) Tj" + cover, { { 30, 100, 0, 1, 0 }, { 160, 160, 0, 1, 0 } }, { outside, white });
    addRow("clip by glyphs of the same direction", "BT /T 200 Tf 7 Tr (AB) Tj" + cover, inside(0, 1, 0), { hole, outside });
}

void PageDrawingTest::glyphOutlines()
{
    QFETCH(QByteArray, content);
    QFETCH(std::vector<TestColor>, colors);

    std::vector<PageObject> objects = Helper::createFont(5, Helper::createOverlappingFont(), "0 ");
    objects.push_back(PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 1 1 rg 0 0 200 200 re f"));
    const TestPage page{ "/Font << /T 5 0 R >> /Pattern << /P 8 0 R >>", content, objects };
    const QByteArray difference = Helper::check(page, colors);
    QVERIFY2(difference.isEmpty(), difference.constData());
    const QByteArray transparencyDifference = Helper::compare(Helper::drawTransparency(Helper::createDocument(page)), colors);
    QVERIFY2(transparencyDifference.isEmpty(), transparencyDifference.constData());
}

void PageDrawingTest::fillAndStrokeHooks_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QStringList>("events");

    // The fill and the stroke of one operator are between the two calls, in the order of the painting. A pattern of the box
    // 0 0 100 100 has one cell in the painted rectangle, the cell paints "0 0 100 100 re f".
    const QStringList pattern = { "begin pattern a1", "clip", "clip", "paint fill w1 ca1", "end pattern a1 ca1" };
    const QStringList strokePattern = { "begin pattern stroke a1", "clip", "clip", "paint fill w1 ca1", "end pattern a1 ca1" };
    QTest::newRow("fill") << QByteArray("10 10 80 80 re f") << QStringList{ "paint fill w1 ca1" };
    QTest::newRow("stroke") << QByteArray("10 10 80 80 re S") << QStringList{ "paint stroke w1 ca1" };
    QTest::newRow("fill and stroke") << QByteArray("10 10 80 80 re B") << QStringList{ "begin B", "paint fill stroke w1 ca1", "end B" };
    QTest::newRow("fill and stroke, clip") << QByteArray("10 10 80 80 re W* b*") << QStringList{ "begin B", "paint fill stroke w1 ca1", "end B", "clip even-odd" };
    QTest::newRow("empty path") << QByteArray("10 10 m B") << QStringList();
    // 8.5.3.2: a stroke of zero length with butt caps paints nothing, also by a pattern
    QTest::newRow("line of zero length by a pattern") << QByteArray("/Pattern CS /P SCN 10 10 m 10 10 l S") << QStringList();
    QTest::newRow("fill by a pattern") << QByteArray("/Pattern cs /P scn 10 10 80 80 re B") << QStringList(QStringList{ "begin B" } + pattern + QStringList{ "paint stroke w1 ca1", "end B" });
    QTest::newRow("stroke by a pattern") << QByteArray("/Pattern CS /P SCN 10 10 80 80 re B") << QStringList(QStringList{ "begin B", "paint fill w1 ca1" } + strokePattern + QStringList{ "end B" });
    QTest::newRow("both by a pattern") << QByteArray("/Pattern CS /P SCN /Pattern cs /P scn 10 10 80 80 re B") << QStringList(QStringList{ "begin B" } + pattern + strokePattern + QStringList{ "end B" });
    QTest::newRow("shading and stroke") << QByteArray("/Pattern cs /S scn 10 10 80 80 re B") << QStringList{ "begin B", "mesh", "paint stroke w1 ca1", "end B" };
    // The stroke is not painted, when the fill fails, but the calls are paired
    QTest::newRow("wrong pattern") << QByteArray("/Pattern cs /W scn 10 10 80 80 re W B") << QStringList{ "begin B", "end B", "clip" };
    QTest::newRow("text") << QByteArray("BT /T 50 Tf 2 Tr 20 20 Td (I) Tj ET") << QStringList{ "begin B text", "paint fill stroke text w1 ca1", "end B text" };
}

void PageDrawingTest::fillAndStrokeHooks()
{
    QFETCH(QByteArray, content);
    QFETCH(QStringList, events);

    std::vector<PageObject> objects = Helper::createFont(5);
    objects.push_back(PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 0 100 100 re f"));
    // The matrix of the pattern W has no inverse, and the shading of the type 9 does not exist
    const PDFDocument document = Helper::createDocument({ QByteArray("/Font << /T 5 0 R >> /Pattern << /P 8 0 R /S << /PatternType 2 /Shading << ") + Helper::RED_SHADING + ">> >> /W << /PatternType 2 /ExtGState 7 /Shading << " + Helper::RED_SHADING + ">> >> >>", content, objects });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    processor.processContents();
    QCOMPARE(processor.events, events);
}

void PageDrawingTest::tilingPatternHooks()
{
    // The line width 5 and the alphas belong to the painted object, the cell starts with the initial ones. The area 0 0 150 50
    // is covered by two cells of the size 100.
    const QByteArray states = "/ExtGState << /B << /ca 0.5 /CA 0.25 /BM /Multiply /AIS true /SMask << /S /Alpha /G 6 0 R >> >> /O << /ca 0.75 >> >> ";
    const PDFDocument document = Helper::createDocument({ states + "/Pattern << /P 5 0 R >>",
                                                          "2 0 0 2 10 20 cm /B gs 0.5 0 0 0.5 -5 -10 cm 5 w /Pattern cs /P scn 0 0 150 50 re f 0 0 10 10 re f",
                                                          { PageObject::tiling(100, "/PaintType 1 /Resources << " + states + ">>", "0 0 50 50 re f /O gs 0 0 50 50 re f"), PageObject::form("/Group << /S /Transparency >>", "0 0 200 200 re f") } });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    const QList<PDFRenderError> errors = processor.processContents();
    QVERIFY2(errors.isEmpty(), qPrintable(errors.isEmpty() ? QString() : errors.front().message));

    const QStringList cell = { "clip", "paint fill w1 ca1", "paint fill w1 ca0.75" };
    QCOMPARE(processor.events, QStringList(QStringList{ "begin pattern a0.5", "clip" } + cell + cell + QStringList{ "end pattern a0.5 ca0.5" } + QStringList{ "begin pattern a0.5", "clip" } + cell + QStringList{ "end pattern a0.5 ca0.5" }));

    const RecordingProcessor::Painting& painting = processor.tilingPatterns.front();
    QVERIFY(painting.pattern != nullptr);
    QCOMPARE(painting.path.boundingRect(), QRectF(0, 0, 150, 50));
    QCOMPARE(painting.stroke, false);
    QCOMPARE(painting.blendMode, BlendMode::Multiply);
    QCOMPARE(painting.alphaIsShape, true);
    QVERIFY(painting.softMask != nullptr);
    // The matrix of the moment of gs, not the current one (11.6.5.1)
    QCOMPARE(painting.softMaskMatrix, QTransform(2, 0, 0, 2, 10, 20));

    // The mask belongs to the pattern as a whole, the cells have none: the beginning, gs, the cells of the first pattern, the end of it, and
    // the same for the second one
    QCOMPARE(processor.softMaskPresences, std::vector<bool>({ false, true, false, true, false, true }));
}

void PageDrawingTest::clippingHooks_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QStringList>("events");
    QTest::addColumn<QRectF>("clip");

    // The path of a clip is given in the user space, the recorder maps it by the current matrix
    QTest::newRow("W after the painting") << QByteArray("10 10 20 20 re W f") << QStringList{ "paint fill w1 ca1", "clip" } << QRectF(10, 10, 20, 20);
    QTest::newRow("W under a matrix") << QByteArray("2 0 0 3 5 5 cm 10 10 20 20 re W* n") << QStringList{ "clip even-odd" } << QRectF(25, 35, 40, 60);
    QTest::newRow("the last rule is used") << QByteArray("10 10 20 20 re W W* n 0 0 1 1 re n") << QStringList{ "clip even-odd" } << QRectF(10, 10, 20, 20);
    QTest::newRow("point") << QByteArray("10 10 m W n") << QStringList{ "clip everything" } << QRectF();
    QTest::newRow("line") << QByteArray("10 10 m 50 10 l W n") << QStringList{ "clip everything" } << QRectF();
    QTest::newRow("vertical line") << QByteArray("10 10 m 10 50 l W n") << QStringList{ "clip everything" } << QRectF();
    QTest::newRow("rectangle of zero size") << QByteArray("10 10 0 0 re W n") << QStringList{ "clip everything" } << QRectF();
    QTest::newRow("no path") << QByteArray("W n") << QStringList() << QRectF();
    QTest::newRow("matrix without an inverse") << QByteArray("0 0 0 0 0 0 cm 10 10 20 20 re W f") << QStringList{ "clip everything" } << QRectF();
    QTest::newRow("form") << QByteArray("1 0 0 1 5 5 cm /X Do") << QStringList{ "clip" } << QRectF(5, 5, 200, 200);
    QTest::newRow("form with a box of zero size") << QByteArray("/Z Do") << QStringList{ "clip everything" } << QRectF();
}

void PageDrawingTest::clippingHooks()
{
    QFETCH(QByteArray, content);
    QFETCH(QStringList, events);
    QFETCH(QRectF, clip);

    const PDFDocument document = Helper::createDocument({ "/XObject << /X 5 0 R /Z 6 0 R >>", content, { PageObject::form("", ""), PageObject::stream("/Type /XObject /Subtype /Form /BBox [5 5 5 5]", "") } });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    processor.processContents();
    QCOMPARE(processor.events, events);
    QCOMPARE(processor.clips.size(), size_t(clip.isNull() ? 0 : 1));
    if (!clip.isNull())
    {
        QCOMPARE(processor.clips.front().boundingRect(), clip);
    }
}

void PageDrawingTest::pathOperators_data()
{
    QTest::addColumn<QByteArray>("pathOperator");
    QTest::addColumn<bool>("isStroked");
    QTest::addColumn<bool>("isFilled");
    QTest::addColumn<bool>("isClosed");
    QTest::addColumn<bool>("isWinding");

    // ISO 32000-2, Table 59
    QTest::newRow("S") << QByteArray("S") << true << false << false << true;
    QTest::newRow("s") << QByteArray("s") << true << false << true << true;
    QTest::newRow("f") << QByteArray("f") << false << true << false << true;
    QTest::newRow("F") << QByteArray("F") << false << true << false << true;
    QTest::newRow("f*") << QByteArray("f*") << false << true << false << false;
    QTest::newRow("B") << QByteArray("B") << true << true << false << true;
    QTest::newRow("B*") << QByteArray("B*") << true << true << false << false;
    QTest::newRow("b") << QByteArray("b") << true << true << true << true;
    QTest::newRow("b*") << QByteArray("b*") << true << true << true << false;
    QTest::newRow("n") << QByteArray("n") << false << false << false << true;
}

void PageDrawingTest::pathOperators()
{
    QFETCH(QByteArray, pathOperator);
    QFETCH(bool, isStroked);
    QFETCH(bool, isFilled);
    QFETCH(bool, isClosed);
    QFETCH(bool, isWinding);

    class OperatorProcessor : public RecordingProcessor
    {
    public:
        using RecordingProcessor::RecordingProcessor;

        struct PaintedPath
        {
            QPainterPath path;
            bool stroke = false;
            bool fill = false;
            Qt::FillRule fillRule = Qt::OddEvenFill;
        };

        std::vector<PaintedPath> paintedPaths;

    protected:
        virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override
        {
            Q_UNUSED(text);
            paintedPaths.push_back(PaintedPath{ path, stroke, fill, fillRule });
        }
    };

    // The first operator has no path, and it paints nothing
    const PDFDocument document = Helper::createDocument({ "", pathOperator + " 10 10 m 90 10 l 90 90 l " + pathOperator, {} });
    Helper::Context context(&document);
    OperatorProcessor processor(&context);
    processor.processContents();
    QCOMPARE(processor.paintedPaths.size(), size_t(isStroked || isFilled ? 1 : 0));
    if (isStroked || isFilled)
    {
        const OperatorProcessor::PaintedPath& painted = processor.paintedPaths.front();
        QCOMPARE(painted.stroke, isStroked);
        QCOMPARE(painted.fill, isFilled);
        QCOMPARE(painted.path.elementCount(), isClosed ? 4 : 3);
        if (isFilled)
        {
            QCOMPARE(painted.fillRule, isWinding ? Qt::WindingFill : Qt::OddEvenFill);
            QCOMPARE(painted.path.fillRule(), painted.fillRule);
        }
    }
}

void PageDrawingTest::suppressedKinds_data()
{
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<QStringList>("events");

    // The content: a rectangle filled by a tiling pattern, one by a shading, and a stencil mask painted by the tiling pattern; the second stencil mask is
    // under a matrix without an inverse, so it is not painted at all
    const QStringList tiling = { "begin pattern a1", "clip", "clip", "paint fill w1 ca1", "end pattern a1 ca1" };
    QTest::newRow("nothing") << QByteArray() << (tiling + QStringList{ "mesh" } + tiling);
    QTest::newRow("tiling patterns") << QByteArray("tiling") << QStringList{ "mesh" };
    QTest::newRow("shadings") << QByteArray("shading") << (tiling + tiling);
    QTest::newRow("shapes") << QByteArray("shapes") << QStringList();
}

void PageDrawingTest::suppressedKinds()
{
    QFETCH(QByteArray, kind);
    QFETCH(QStringList, events);

    class SuppressingProcessor : public RecordingProcessor
    {
    public:
        explicit SuppressingProcessor(Helper::Context* context, QByteArray suppressedKind) :
            RecordingProcessor(context),
            m_suppressedKind(suppressedKind)
        {

        }

    protected:
        virtual bool isContentKindSuppressed(ContentKind contentKind) const override
        {
            switch (contentKind)
            {
                case ContentKind::Shapes:
                    return m_suppressedKind == "shapes";
                case ContentKind::Shading:
                    return m_suppressedKind == "shading";
                case ContentKind::Tiling:
                    return m_suppressedKind == "tiling";
                default:
                    return false;
            }
        }

    private:
        QByteArray m_suppressedKind;
    };

    const PDFDocument document = Helper::createDocument({ QByteArray("/XObject << /X 5 0 R >> /Pattern << /P 6 0 R /S << /PatternType 2 /Shading << ") + Helper::RED_SHADING + ">> >> >>",
                                                          "/Pattern cs /P scn 0 0 100 100 re f /S scn 0 0 100 100 re f /P scn 100 0 0 100 0 0 cm /X Do 1 0 0 0 0 0 cm /X Do",
                                                          { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 1 /ImageMask true", "00>"), PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 0 100 100 re f") } });
    Helper::Context context(&document);
    SuppressingProcessor processor(&context, kind);
    const QList<PDFRenderError> errors = processor.processContents();
    QCOMPARE(int(errors.size()), 1);
    QCOMPARE(processor.events, events);
}

void PageDrawingTest::renderingIntentInUncoloredPattern()
{
    // ISO 32000-2, 8.6.8: ri is one of the color operators, which are ignored in the cell of an uncolored pattern (8.7.3.3). In a colored one it is
    // used, and it ends with the cell. Each cell begins with the state of the beginning of the page (8.7.3.1), so with RelativeColorimetric.
    class IntentProcessor : public RecordingProcessor
    {
    public:
        using RecordingProcessor::RecordingProcessor;
        std::vector<RenderingIntent> intents;

    protected:
        virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override
        {
            Q_UNUSED(path);
            Q_UNUSED(stroke);
            Q_UNUSED(fill);
            Q_UNUSED(text);
            Q_UNUSED(fillRule);
            intents.push_back(getGraphicState()->getRenderingIntent());
        }
    };

    const QByteArray cell = "/Saturation ri 0 0 200 200 re f";
    const PDFDocument document = Helper::createDocument({ "/ColorSpace << /C [/Pattern /DeviceRGB] >> /Pattern << /P 5 0 R /Q 6 0 R >>", "/Perceptual ri /C cs 1 0 0 /P scn 0 0 200 200 re f /Pattern cs /Q scn 0 0 200 200 re f 0 g 0 0 200 200 re f",
                                                          { PageObject::tiling(200, "/PaintType 2 /Resources << >>", cell), PageObject::tiling(200, "/PaintType 1 /Resources << >>", cell) } });
    Helper::Context context(&document);
    IntentProcessor processor(&context);
    const QList<PDFRenderError> errors = processor.processContents();
    QCOMPARE(int(errors.size()), 1);
    QCOMPARE(errors.front().type, RenderErrorType::Warning);
    QCOMPARE(processor.intents, std::vector<RenderingIntent>({ RenderingIntent::RelativeColorimetric, RenderingIntent::Saturation, RenderingIntent::Perceptual }));
}

void PageDrawingTest::initialRenderingIntent()
{
    // ISO 32000-2, Table 51 and 8.6.5.8: the page begins with RelativeColorimetric, the same is used for an unknown name in ri and in gs. The cell of a
    // pattern begins with the state of the page (11.6.7), not with that of the painted object.
    class IntentProcessor : public RecordingProcessor
    {
    public:
        using RecordingProcessor::RecordingProcessor;
        std::vector<RenderingIntent> intents;

    protected:
        virtual void performPathPainting(const QPainterPath&, bool, bool, bool, Qt::FillRule) override { intents.push_back(getGraphicState()->getRenderingIntent()); }
    };

    const QByteArray fill = " 0 0 200 200 re f ";
    const PDFDocument document = Helper::createDocument({ "/ExtGState << /G << /RI /Strange >> >> /Pattern << /Q 5 0 R >>",
                                                          fill + "/Saturation ri" + fill + "/Strange ri" + fill + "/Perceptual ri" + fill + "/G gs" + fill + "/Saturation ri /Pattern cs /Q scn" + fill,
                                                          { PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 0 200 200 re f") } });
    Helper::Context context(&document);
    IntentProcessor processor(&context);
    processor.processContents();
    const RenderingIntent relative = RenderingIntent::RelativeColorimetric;
    QCOMPARE(processor.intents, std::vector<RenderingIntent>({ relative, RenderingIntent::Saturation, relative, RenderingIntent::Perceptual, relative, relative }));
}

void PageDrawingTest::softMaskMatrix()
{
    // ISO 32000-2, 11.6.5.1: the coordinate system of a soft mask is that of the moment, when gs sets it. The matrices are
    // multiplied by hand.
    const PDFDocument document = Helper::createDocument({ "/ExtGState << /G << /SMask << /S /Alpha /G 5 0 R >> >> /N << /SMask /None >> /A << /ca 0.5 >> >>",
                                                          "2 0 0 2 10 20 cm /G gs "                 // 1. the mask is set: (2 0 0 2 10 20)
                                                          "1 0 0 1 3 3 cm "                         //    the mask does not move
                                                          "q /N gs "                                // 2. no mask
                                                          "1 0 0 1 7 7 cm Q "                       // 3. the mask is back in its place
                                                          "/A gs "                                  //    a state without /SMask changes nothing
                                                          "1 0 0 1 2 2 cm /G gs "                   // 4. the same mask at another place: 10 + 2 * (3 + 2), 20 + 2 * (3 + 2)
                                                          "/G gs",                                  // 5. set again at the same place: it inherits the state of this moment (11.6.6)
                                                          { PageObject::form("/Group << /S /Transparency >>", "") } });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    processor.processContents();

    // The first change is the initialization of the state
    QCOMPARE(processor.softMaskPresences, std::vector<bool>({ false, true, false, true, true, true }));
    QCOMPARE(processor.softMaskMatrices, std::vector<QTransform>({ QTransform(), QTransform(2, 0, 0, 2, 10, 20), QTransform(), QTransform(2, 0, 0, 2, 10, 20), QTransform(2, 0, 0, 2, 20, 30), QTransform(2, 0, 0, 2, 20, 30) }));
}

void PageDrawingTest::transparencyGroupColorSpace_data()
{
    QTest::addColumn<QByteArray>("group");
    QTest::addColumn<int>("groupCount");
    QTest::addColumn<bool>("hasColorSpace");
    QTest::addColumn<int>("errorCount");

    // 11.6.6, Table 145: the space of a non-isolated group is that of its parent; Pattern, Indexed, Separation, DeviceN and Lab
    // are refused; a group of another subtype than Transparency is no group
    QTest::newRow("isolated, DeviceCMYK") << QByteArray("/S /Transparency /I true /CS /DeviceCMYK") << 1 << true << 0;
    QTest::newRow("not isolated, DeviceCMYK") << QByteArray("/S /Transparency /CS /DeviceCMYK") << 1 << false << 0;
    QTest::newRow("isolated, Pattern") << QByteArray("/S /Transparency /I true /CS /Pattern") << 1 << false << 1;
    QTest::newRow("not isolated, Pattern") << QByteArray("/S /Transparency /CS /Pattern") << 1 << false << 1;
    QTest::newRow("isolated, Lab") << QByteArray("/S /Transparency /I true /CS [/Lab << /WhitePoint [0.95 1 1.09] >>]") << 1 << false << 1;
    QTest::newRow("without a space") << QByteArray("/S /Transparency /I true") << 1 << false << 0;
    QTest::newRow("another subtype") << QByteArray("/S /Another /I true /CS /DeviceCMYK") << 0 << false << 0;
    QTest::newRow("subtype, which is not a name") << QByteArray("/S 5 /I true /CS /DeviceCMYK") << 0 << false << 0;
    // The subtype is required, a group without it is tolerated
    QTest::newRow("without a subtype") << QByteArray("/I true /CS /DeviceCMYK") << 1 << true << 0;
}

void PageDrawingTest::transparencyGroupColorSpace()
{
    QFETCH(QByteArray, group);
    QFETCH(int, groupCount);
    QFETCH(bool, hasColorSpace);
    QFETCH(int, errorCount);

    const PDFDocument document = Helper::createDocument({ "/XObject << /X 5 0 R >>", "/X Do", { PageObject::form("/Group << " + group + " >>", "0 0 10 10 re f") } });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    const QList<PDFRenderError> errors = processor.processContents();
    QCOMPARE(int(processor.groups.size()), groupCount);
    if (groupCount > 0)
    {
        QCOMPARE(processor.groups.front().hasColorSpace, hasColorSpace);
    }
    QCOMPARE(int(errors.size()), errorCount);
    QCOMPARE(processor.events, QStringList({ "clip", "paint fill w1 ca1" }));
}

void PageDrawingTest::textClipIsCollected()
{
    // 9.3.6: the glyphs of the whole text object are one path, which clips at ET. The three glyphs "l" have one subpath each. A text
    // of spaces does not clip.
    const PDFDocument document = Helper::createDocument({ "/Font << /T 5 0 R >>", "BT /T 50 Tf 7 Tr 20 20 Td (l) Tj (ll) Tj 0 0 5 5 re f ET BT /T 50 Tf 7 Tr (  ) Tj ET", Helper::createFont(5) });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    processor.processContents();
    QCOMPARE(processor.textClipCount, 1);
    QCOMPARE(processor.events, QStringList({ "paint fill w1 ca1", "clip" }));
    QCOMPARE(int(processor.clips.front().toSubpathPolygons().size()), 3);
    QCOMPARE(processor.clips.front().fillRule(), Qt::WindingFill);
}

void PageDrawingTest::patternCellInsideTextObject()
{
    // A cell is a content of its own (8.7.3.1): the text object, whose glyph is painted by the pattern, is not open in it, and a text
    // object left open by the cell ends with it
    const std::vector<PageObject> font = Helper::createFont(5);
    for (const bool isTextEnded : { true, false })
    {
        std::vector<PageObject> objects = font;
        objects.push_back(PageObject::tiling(200, "/PaintType 1 /Resources << /Font << /T 5 0 R >> >>", QByteArray("BT /T 20 Tf 10 10 Td (l) Tj ") + (isTextEnded ? "ET" : "")));
        const PDFDocument document = Helper::createDocument({ "/Font << /T 5 0 R >> /Pattern << /P 8 0 R >>", "BT /T 100 Tf 20 20 Td /Pattern cs /P scn (l) Tj 0 g (l) Tj ET BT /T 50 Tf (l) Tj ET", objects });
        Helper::Context context(&document);
        RecordingProcessor processor(&context);
        const QList<PDFRenderError> errors = processor.processContents();
        QCOMPARE(int(errors.size()), isTextEnded ? 0 : 1);
        QCOMPARE(processor.events, QStringList({ "begin pattern a1", "clip", "clip", "paint fill text w1 ca1", "end pattern a1 ca1", "paint fill text w1 ca1", "paint fill text w1 ca1" }));
    }
}

void PageDrawingTest::emptyClipByDefault()
{
    // A descendant, which knows only performClipping, gets a clip without an area as an empty path
    class ClippingProcessor : public PDFPageContentProcessor
    {
    public:
        explicit ClippingProcessor(Helper::Context* context) :
            PDFPageContentProcessor(context->page, context->document, &context->fontCache, &context->iccProfileCache, &context->cms, &context->activity, QTransform(), PDFMeshQualitySettings())
        {

        }

        std::vector<QPainterPath> clips;

    protected:
        virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override
        {
            QCOMPARE(path.fillRule(), fillRule);
            clips.push_back(path);
        }
    };

    const PDFDocument document = Helper::createDocument({ "", "10 10 50 0 re W n 10 10 20 20 re W n", {} });
    Helper::Context context(&document);
    ClippingProcessor processor(&context);
    processor.processContents();
    QCOMPARE(processor.clips.size(), size_t(2));
    QVERIFY(processor.clips[0].isEmpty());
    QCOMPARE(processor.clips[1].boundingRect(), QRectF(10, 10, 20, 20));
}

void PageDrawingTest::tilingPatternDrawsItself_data()
{
    QTest::addColumn<TestPage>("page");
    QTest::addColumn<int>("patternCount");

    // The pattern 5 paints a red cell, and then something by itself - directly, or through another pattern, a form or a glyph. The page has one
    // cell, the pattern, which is being painted, is refused.
    const QByteArray resources = "/Pattern << /P 5 0 R /Q 7 0 R >> /XObject << /X 6 0 R /Y 8 0 R >> /Font << /T 9 0 R >> ";
    const QByteArray cell = "1 0 0 rg 0 0 200 200 re f ";
    const std::vector<PageObject> others = { PageObject::image("/Width 2 /Height 2 /BitsPerComponent 1 /ImageMask true", "40 80>"),
                                             PageObject::tiling(200, "/PaintType 1 /Resources << " + resources + ">>", "/Pattern cs /P scn 0 0 200 200 re f"),
                                             PageObject::form("/Resources << " + resources + ">>", "/Pattern cs /P scn 0 0 200 200 re f"),
                                             Helper::createType3Font("10 0 R", resources),
                                             PageObject::stream("", "1 0 d0 /Pattern cs /P scn 0 0 1 1 re f") };
    auto addCycle = [&](const char* name, const QByteArray& content, const QByteArray& pageContent, int patternCount)
    {
        std::vector<PageObject> objects = { PageObject::tiling(200, "/PaintType 1 /Resources << " + resources + ">>", cell + content) };
        objects.insert(objects.end(), others.cbegin(), others.cend());
        QTest::newRow(name) << TestPage{ resources, pageContent, objects } << patternCount;
    };
    const QByteArray fill = "/Pattern cs /P scn 0 0 200 200 re f";
    addCycle("fill", fill, fill, 1);
    addCycle("stroke", "/Pattern CS /P SCN 40 w 0 100 m 200 100 l S", fill, 1);
    addCycle("painted by a stroke", fill, "/Pattern CS /P SCN 400 w 0 100 m 200 100 l S", 1);
    addCycle("stencil mask", "/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do", fill, 1);
    addCycle("stencil masks only", "/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do", "/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do", 1);
    addCycle("another pattern", "/Pattern cs /Q scn 0 0 200 200 re f", fill, 2);
    addCycle("form", "/Y Do", fill, 1);
    addCycle("glyph", "BT /T 200 Tf (a) Tj ET", fill, 1);
}

void PageDrawingTest::tilingPatternDrawsItself()
{
    QFETCH(TestPage, page);
    QFETCH(int, patternCount);

    const PDFDocument document = Helper::createDocument(page);
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    const QList<PDFRenderError> errors = processor.processContents();
    QCOMPARE(int(errors.size()), 1);
    QCOMPARE(int(processor.tilingPatterns.size()), patternCount);

    const QByteArray difference = Helper::check(page, { { 50, 150, 1, 0, 0 } });
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::tilingPatternsNestedTooDeeply()
{
    // Twenty patterns, each of them paints the left part of its cell and the next pattern: no cycle, but the depth is limited by 8. A pattern
    // used twice one after another is not nested.
    std::vector<PageObject> objects;
    for (int i = 0; i < 20; ++i)
    {
        objects.push_back(PageObject::tiling(200, "/PaintType 1 /Resources << /Pattern << /N " + QByteArray::number(6 + i) + " 0 R >> >>", i < 19 ? "/Pattern cs /N scn 0 0 200 200 re f" : "0 0 200 200 re f"));
    }
    const PDFDocument document = Helper::createDocument({ "/Pattern << /P 5 0 R /Q 23 0 R >>", "/Pattern cs /P scn 0 0 200 200 re f /Q scn 0 0 200 200 re f 0 0 200 200 re f", objects });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    const QList<PDFRenderError> errors = processor.processContents();
    QCOMPARE(int(errors.size()), 1);
    // Eight of the first chain, and twice the last two patterns
    QCOMPARE(int(processor.tilingPatterns.size()), 8 + 2 * 2);
}

void PageDrawingTest::visibleTilingCells_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<int>("cellCount");

    // 8.7.3.1: the cell k of the step 20 is 20 k - 20 k + 20. The painted area is much larger than the page 0 - 200; with the margin of two pixels
    // the cells -1 to 10 of each axis are painted. In the clip 45 - 55 it is the cell 2.
    const QByteArray fill = "/Pattern cs /P scn -100000 -100000 200000 200000 re f ";
    const QByteArray clip = "45 45 10 10 re W n ";
    QTest::newRow("page") << fill << 12 * 12;
    QTest::newRow("magnified") << QByteArray("/Pattern cs /P scn 10000000000 0 0 10000000000 0 0 cm -1 -1 2 2 re f") << 12 * 12;
    QTest::newRow("stroke") << QByteArray("/Pattern CS /P SCN 1000 w 0 100 m 200 100 l S") << 10 * 12;
    QTest::newRow("area smaller than the page") << QByteArray("/Pattern cs /P scn 41 41 30 10 re f") << 2;
    QTest::newRow("clip") << clip + fill << 1;
    QTest::newRow("clip of a magnified space") << "q 10 0 0 10 0 0 cm 4.5 4.5 1 1 re W n " + fill + "Q" << 1;
    QTest::newRow("clip restored") << "q " + clip + fill + "Q " + fill << 1 + 12 * 12;
    QTest::newRow("larger clip inside of a clip") << clip + "0 0 200 200 re W n " + fill << 1;
    QTest::newRow("clips, which do not overlap") << clip + "100 45 10 10 re W n " + fill << 0;
    QTest::newRow("clip without an area") << "45 45 10 0 re W n " + fill << 0;
    QTest::newRow("clip outside of the page") << "300 45 10 10 re W n " + fill << 0;
    QTest::newRow("form") << QByteArray("/X Do ") + fill << 1 + 12 * 12;
    // The glyph "B" is the square 30 - 90, with the margin the cells 1 to 4
    QTest::newRow("clip by a text") << "BT /T 100 Tf 7 Tr (B) Tj ET " + fill << 4 * 4;
    // Of the cell 2 (40 - 60) only 43 - 57 is visible, so the cells 8 to 11 of the step 5
    QTest::newRow("pattern in a pattern") << clip + "/Pattern cs /Q scn 0 0 200 200 re f" << 4 * 4;
    QTest::newRow("cells without an area") << QByteArray("/Pattern cs /Z scn 0 0 200 200 re f") << 0;
}

void PageDrawingTest::visibleTilingCells()
{
    QFETCH(QByteArray, content);
    QFETCH(int, cellCount);

    std::vector<PageObject> objects = { PageObject::tiling(20, "/PaintType 1 /Resources << >>", "0 0 20 20 re f"),
                                        PageObject::tiling(20, "/PaintType 1 /Resources << /Pattern << /N 7 0 R >> >>", "/Pattern cs /N scn -1000 -1000 3000 3000 re f"),
                                        PageObject::tiling(5, "/PaintType 1 /Resources << >>", "0 0 5 5 re f"),
                                        PageObject::tiling(20, "/PaintType 1 /Resources << >> /Matrix [1 0 0 0 0 0]", "0 0 20 20 re f"),
                                        PageObject::stream("/Type /XObject /Subtype /Form /BBox [45 45 55 55] /Resources << /Pattern << /P 5 0 R >> >>", "/Pattern cs /P scn -100000 -100000 200000 200000 re f") };
    const std::vector<PageObject> font = Helper::createFont(10, Helper::createOverlappingFont(), "0 ");
    objects.insert(objects.end(), font.begin(), font.end());
    const PDFDocument document = Helper::createDocument({ "/Pattern << /P 5 0 R /Q 6 0 R /Z 8 0 R >> /XObject << /X 9 0 R >> /Font << /T 10 0 R >>", content, objects });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    const QList<PDFRenderError> errors = processor.processContents();
    QCOMPARE(int(errors.size()), 0);
    QCOMPARE(int(processor.events.count("paint fill w1 ca1")), cellCount);
}

void PageDrawingTest::visibleTilingCellsOfHugeNumbers()
{
    // The matrix of the page is 10^200 (two operators cm, a real number of a document has no exponent), so the coordinates of the first two areas are
    // not finite in the device: nothing is painted (PDFDeviceGeometry::Range). The third area is finite and covers the
    // part of the page from the point 0 0. The next object is painted too.
    const QByteArray scale = "1" + QByteArray(100, '0') + " 0 0 1" + QByteArray(100, '0') + " 0 0 cm ";
    const QByteArray number = "1" + QByteArray(120, '0');
    const std::vector<std::pair<QByteArray, int>> areas = { { "0 0 " + number + " " + number, 0 }, { "-" + number + " 0 " + number + " 1", 0 }, { "0 0 1 1", 11 * 11 } };
    for (const auto& [path, cellCount] : areas)
    {
        const PDFDocument document = Helper::createDocument({ "/Pattern << /P 5 0 R >>", "q " + scale + scale + "/Pattern cs /P scn " + path + " re f Q 0 g 10 10 20 20 re f", { PageObject::tiling(20, "/PaintType 1 /Resources << >>", "0 0 20 20 re f") } });
        Helper::Context context(&document);
        RecordingProcessor processor(&context);
        processor.processContents();
        QCOMPARE(int(processor.events.count("paint fill w1 ca1")), cellCount + 1);
        QCOMPARE(processor.events.last(), QString("paint fill w1 ca1"));
    }
}

void PageDrawingTest::visibleTilingCellsPicture_data()
{
    QTest::addColumn<QByteArray>("matrix");
    QTest::addColumn<QByteArray>("box");
    QTest::addColumn<QByteArray>("clip");

    const QByteArray identity = "1 0 0 1 0 0";
    const QByteArray box = "0 0 20 20";
    QTest::newRow("page") << identity << box << QByteArray();
    QTest::newRow("clip at the edges of cells inside of pixels") << QByteArray("1 0 0 1 0.5 0.5") << box << QByteArray("40.5 60.5 80 60 re W n ");
    QTest::newRow("clip inside of pixels") << QByteArray("1 0 0 1 0.3 0.7") << box << QByteArray("41.2 62.4 77.7 58.1 re W n ");
    QTest::newRow("clip at the edges of slightly rotated cells") << QByteArray("1 0.001 -0.001 1 0.5 0.5") << box << QByteArray("40.5 60.5 80 60 re W n ");
    QTest::newRow("rotated") << QByteArray("0.8 0.6 -0.6 0.8 10 5") << box << QByteArray("30 30 120 90 re W n ");
    QTest::newRow("mirrored") << QByteArray("-1.5 0 0 2 200 0") << box << QByteArray();
    QTest::newRow("cells, which overlap") << identity << QByteArray("-7 -7 27 27") << QByteArray("40 40 60 60 re W n ");
    QTest::newRow("cells with gaps") << identity << QByteArray("3 3 17 17") << QByteArray();
}

void PageDrawingTest::visibleTilingCellsPicture()
{
    QFETCH(QByteArray, matrix);
    QFETCH(QByteArray, box);
    QFETCH(QByteArray, clip);

    // 8.7.3.1: the pattern is the cell painted at all points of the lattice, here a form drawn at the points -15 to 15 of both axes, which cover
    // more than the page
    const QByteArray cell = "1 0 0 rg -5 -5 20 12 re f 0 0 1 rg 25 5 m 2 24 l 11 11 l f";
    const QByteArray boundingBox = "/BBox [" + box + "] ";
    const PDFDocument pattern = Helper::createDocument({ "/Pattern << /P 5 0 R >>", clip + "/Pattern cs /P scn 1000000 0 0 1000000 0 0 cm -1 -1 2 2 re f",
                                                         { PageObject::stream("/PatternType 1 /PaintType 1 /TilingType 1 /XStep 20 /YStep 20 /Resources << >> /Matrix [" + matrix + "] " + boundingBox, cell) } });
    QByteArray content = clip + matrix + " cm ";
    for (int column = -15; column <= 15; ++column)
    {
        for (int row = -15; row <= 15; ++row)
        {
            content += "q 1 0 0 1 " + QByteArray::number(20 * column) + " " + QByteArray::number(20 * row) + " cm /X Do Q ";
        }
    }
    const PDFDocument forms = Helper::createDocument({ "/XObject << /X 5 0 R >>", content, { PageObject::stream("/Type /XObject /Subtype /Form " + boundingBox, cell) } });

    for (const TestEngine engine : TEST_ENGINES)
    {
        const QImage image = Helper::draw(pattern, engine);
        QVERIFY(Helper::getInk(image, image.rect()) > 500.0);
        QVERIFY2(image == Helper::draw(forms, engine), Helper::getEngineName(engine));
    }
    QVERIFY(Helper::drawTransparency(pattern) == Helper::drawTransparency(forms));
}

TestPage PageDrawingTest::createHostilePage(const QByteArray& content)
{
    // A stencil mask of noise (too many runs of samples for a path), a tiling pattern, an axial shading, two graphic states and a font
    std::mt19937 generator(1);
    QByteArray samples;
    for (int i = 0; i < 128 * 16; ++i)
    {
        samples += char(generator() & 0xFF);
    }
    std::vector<PageObject> objects = { PageObject::stream("/Type /XObject /Subtype /Image /Width 128 /Height 128 /BitsPerComponent 1 /ImageMask true", samples),
                                        PageObject::stream("/PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 12 12] /XStep 13 /YStep 14 /Matrix [1 0.1 -0.1 1 3 4] /Resources << >>", "0 0 6 6 re f 1 0 0 rg 8 8 3 1 re f"),
                                        PageObject::dictionary(QByteArray("<< /PatternType 2 /Shading << ") + Helper::RED_SHADING + "/Extend [true true] >> >>") };
    const std::vector<PageObject> font = Helper::createFont(8, Helper::createOverlappingFont(), "600 ");
    objects.insert(objects.end(), font.begin(), font.end());
    return TestPage{ "/XObject << /Noise 5 0 R >> /Pattern << /Tile 6 0 R /AxialShading 7 0 R >> /Font << /T 8 0 R >> /ExtGState << /H << /ca 0.5 /CA 0.7 >> /M << /BM /Multiply >> >>", content, std::move(objects) };
}

QByteArray PageDrawingTest::drawHostilePage(const QByteArray& content)
{
    // The next object after the content has to be right. (The state is restored, a content can leave some states open, so there is more than one Q.)
    const PDFDocument document = Helper::createDocument(createHostilePage("q " + content + " Q"));
    const qint64 limit = qint64(4000) * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    for (const TestEngine engine : TEST_ENGINES)
    {
        QElapsedTimer timer;
        timer.start();
        const QImage image = Helper::draw(document, engine);
        if (image.size() != QSize(200, 200) || timer.elapsed() > limit)
        {
            return QByteArray(Helper::getEngineName(engine)) + ": " + QByteArray::number(timer.elapsed()) + " ms";
        }
    }
    return QByteArray();
}

void PageDrawingTest::hostileNumbers_data()
{
    QTest::addColumn<QByteArray>("content");

    // Found by a review: they crashed, or their drawing did not end. Numbers like 1e300 are written out, a real number of a document has no exponent.
    const QByteArray n300 = "1" + QByteArray(300, '0');
    const QByteArray n308 = "1" + QByteArray(308, '0');
    const QByteArray n12 = "1" + QByteArray(12, '0');
    const QByteArray n20 = "1" + QByteArray(20, '0');
    QTest::newRow("picture of a pattern, overflow") << "/Pattern cs /Tile scn " + n308 + " 0 0 0.05 0 0 cm 100 0 0 80 67 16 cm /Noise Do";
    QTest::newRow("mesh of zero size") << "1 -" + n12 + " 0 -0.5585 134.5674 108.605 cm 0 -0.423 0.0803 0.7091 85.5224 0.7944 cm /Pattern cs /AxialShading scn -0.0502 -1 0 -2 -" + n12 + " -7.284 cm /Noise Do";
    QTest::newRow("clip by a clip, overflow") << "0 0 m 150 0 l 150 160 l h W n 0 0 m " + n20 + " 99.77 127.824 0 175 104.69 c 0.6875 -" + n300 + " -0.0205 " + n300 + " 109 93 cm W* n 0 0 200 200 re f";
    QTest::newRow("stroke of a curve, overflow") << "1 -" + n300 + " -1 -2 70.848 39.0172 cm 0 0 m 84.102 19.53 -" + n12 + " 58.838 79 17.656 c S";
    QTest::newRow("stroke of a curve with coordinates up to 10^9") << QByteArray("-0.7706 -0.4435 -0.5715 0.3427 50 50 cm 1 w 124.879541 175.316620 m 174.982660 172597450.9 165.039904 100.855765 4.712996 161.544135 c S");
    QTest::newRow("dashed curve") << "[3 2] 0 d 10 w 0 0 m " + n20 + " 50 -" + n20 + " 80 100 100 c S";
    QTest::newRow("huge pen") << n300 + " w 10 10 m 100 100 l 50 20 l S";
    QTest::newRow("huge miter limit") << n300 + " M 5 w 10 10 m 100 100 l 10 10.00001 l S";
    QTest::newRow("huge text") << "BT /T " + n12 + " Tf 2 Tr (AB) Tj ET";
    QTest::newRow("huge text matrix") << "BT /T 10 Tf " + n300 + " 0 0 " + n300 + " 0 0 Tm 6 Tr (AB) Tj ET 0 0 200 200 re f";
    QTest::newRow("huge image") << n300 + " 0 0 " + n300 + " 0 0 cm 0 g /Noise Do";
    QTest::newRow("huge shading") << n300 + " 0 0 " + n300 + " 0 0 cm /Pattern cs /AxialShading scn 0 0 1 1 re f";
    QTest::newRow("huge pattern") << n300 + " 0 0 " + n300 + " 0 0 cm /Pattern cs /Tile scn 0 0 " + n12 + " 1 re f /Pattern CS /Tile SCN 1 w 0 0 m 1 1 l S";
}

void PageDrawingTest::hostileNumbers()
{
    QFETCH(QByteArray, content);
    const QByteArray error = drawHostilePage(content);
    QVERIFY2(error.isEmpty(), error.constData());

    // The object after it is right
    TestPage page = createHostilePage("q " + content + " Q 1 1 1 rg 0 0 200 200 re f 1 0 0 rg 20 20 160 160 re f");
    const QByteArray difference = Helper::check(page, { { 100, 100, 1, 0, 0 }, { 10, 10, 1, 1, 1 } });
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::randomPages_data()
{
    QTest::addColumn<int>("seed");
    for (int i = 0; i < 20; ++i)
    {
        QTest::addRow("%d", i) << 1000 * i;
    }
}

void PageDrawingTest::randomPages()
{
    // Twenty pages of 25 random objects in a row, each of their numbers is extreme with the probability 1 / 12. Nothing is known of their pictures: all the
    // engines have to end soon. The generator gives the same numbers on all systems (the distributions of the library do not).
    QFETCH(int, seed);

    for (int page = 0; page < 20; ++page)
    {
        std::mt19937 generator(static_cast<std::mt19937::result_type>(seed + page));
        auto random = [&generator](int count) { return int(generator() % std::mt19937::result_type(count)); };
        auto number = [&random](double minimum, double maximum)
        {
            static constexpr double EXTREMES[] = { 0.0, 1e-9, 1e9, -1e12, 1e20, 1e38, -1e300, 1e308, 1e-300, 2147483648.0, -1e7 };
            if (random(12) == 0)
            {
                const double value = EXTREMES[random(int(std::size(EXTREMES)))];
                return QByteArray::number(value, 'f', std::abs(value) < 1.0 ? 310 : 1) + " ";
            }
            return QByteArray::number(minimum + (maximum - minimum) * random(100000) / 100000.0, 'f', 4) + " ";
        };
        auto numbers = [&number](int count, double minimum, double maximum)
        {
            QByteArray text;
            for (int i = 0; i < count; ++i)
            {
                text += number(minimum, maximum);
            }
            return text;
        };
        auto path = [&]()
        {
            QByteArray text;
            const int count = 1 + random(2);
            for (int i = 0; i < count; ++i)
            {
                switch (random(4))
                {
                    case 0: text += numbers(4, 0, 190) + "re "; break;
                    case 1: text += numbers(3, 0, 190) + number(0, 1.5) + "re "; break;
                    case 2: text += numbers(2, 0, 200) + "m " + numbers(2, 0, 200) + "l " + numbers(2, 0, 200) + "l h "; break;
                    default: text += numbers(2, 0, 200) + "m " + numbers(6, 0, 200) + "c " + numbers(2, 0, 200) + "l "; break;
                }
            }
            return text;
        };

        QByteArray content;
        for (int i = 0; i < 25; ++i)
        {
            static constexpr const char* PAINTINGS[] = { "f ", "f* ", "S ", "B ", "s ", "b* " };
            switch (random(12))
            {
                case 0: content += "Q q "; break;
                case 1: content += numbers(4, -1.2, 1.2) + numbers(2, -20, 150) + "cm "; break;
                case 2: content += path() + (random(2) ? "W n " : "W* n "); break;
                case 3: content += "[" + numbers(1 + random(3), 0, 10) + "] " + number(-10, 10) + "d " + QByteArray::number(random(3)) + " J " + QByteArray::number(random(3)) + " j "; break;
                case 4: content += number(0, 8) + "w " + number(1, 10) + "M "; break;
                case 5: content += random(2) ? "/H gs " : "/M gs "; break;
                case 6: content += random(2) ? "/Pattern cs /Tile scn /Pattern CS /AxialShading SCN " : "/Pattern cs /AxialShading scn "; break;
                case 7: content += numbers(3, 0, 1) + "rg " + numbers(3, 0, 1) + "RG "; break;
                case 8: content += "BT /T " + number(1, 60) + "Tf " + numbers(2, 0, 150) + "Td " + QByteArray::number(random(8)) + " Tr (AB) Tj ET "; break;
                case 9: content += "q " + number(20, 200) + "0 0 " + number(20, 200) + numbers(2, 0, 100) + "cm /Noise Do Q "; break;
                default: content += path() + PAINTINGS[random(6)]; break;
            }
        }

        const QByteArray error = drawHostilePage(content);
        QVERIFY2(error.isEmpty(), ("page " + QByteArray::number(seed + page) + ", " + error + "\n" + content).constData());
    }
}

void PageDrawingTest::manyDashesAndSubpaths()
{
    // 8.4.3.6: a dash array of 20000 lengths, whose phase is at its end, and 20000 short subpaths. The search of the phase for each subpath
    // would be 4 x 10^8 steps in each engine. Every subpath of the length 0.1 begins 0.5 before the end of the last gap, so nothing is painted.
    const int count = 20000;
    const QByteArray content = "[" + QByteArray("1 ").repeated(count) + "] " + QByteArray::number(count - 1) + ".5 d 1 w " + QByteArray("10 10 m 10.1 10 l ").repeated(count) + "S";
    const PDFDocument document = Helper::createDocument({ "", content, {} });
    Helper::Context context(&document);

    QElapsedTimer timer;
    timer.start();
    const QImage image = Helper::draw(document, TestEngine::Compiled);
    const qint64 elapsed = timer.elapsed();
    QCOMPARE(Helper::getInk(image, image.rect()), 0.0);
    const qint64 limit = qint64(400) * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    QVERIFY2(elapsed < limit, qPrintable(QString("%1 ms").arg(elapsed)));
}

void PageDrawingTest::manyClips_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<double>("area");
    // Nested clips: the time of one of them must not depend on their number
    QTest::newRow("thin") << QByteArray("0 100 200 0.5 re W n ").repeated(12000) + "0 0 200 200 re f" << 100.0;
    QTest::newRow("rows") << QByteArray("0 100 200 2 re W n ").repeated(12000) + "0 0 200 200 re f" << 400.0;
    QTest::newRow("page with images") << QByteArray("0 0 200 200 re W n q 10 0 0 10 50 50 cm /X Do Q ").repeated(20000) << 100.0;
}

void PageDrawingTest::manyClips()
{
    QFETCH(QByteArray, content);
    QFETCH(double, area);
    const PDFDocument document = Helper::createDocument({ "/XObject << /X 5 0 R >>", content, { PageObject::image("/Width 2 /Height 2 /BitsPerComponent 8 /ColorSpace /DeviceGray", "00000000>") } });
    const qint64 limit = qint64(1000) * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    for (const TestEngine engine : TEST_ENGINES)
    {
        QElapsedTimer timer;
        timer.start();
        const QImage image = Helper::draw(document, engine);
        const qint64 elapsed = timer.elapsed();
        QVERIFY2(std::abs(Helper::getInk(image, image.rect()) - area) <= 0.02 * area, Helper::getEngineName(engine));
        QVERIFY2(elapsed < limit, qPrintable(QString("%1: %2 ms").arg(Helper::getEngineName(engine)).arg(elapsed)));
    }
}

void PageDrawingTest::largeShapesOnVectorDevice()
{
    // The stroker of QPainter does not end for the dashes of such a curve, or the line is lost
    const PDFDocument document = Helper::createDocument({ "/ExtGState << /H << /CA 0.5 >> >>", "q /H gs [10.27] -9.75 d 100 100 m 58.3 1000000000000000000 1048576 142.2 4294967296 28 c 1000100000 39.8 108 178.3 77.6 107.1 c S Q "
                                                              "4 w [10 10] 0 d -100000000 100 m 100000000 100 l S", {} });
    Helper::Context context(&document);
    PDFPrecompiledPage compiledPage;
    const PDFRenderer::Features features = PDFRenderer::getDefaultFeatures();
    const PDFRenderer renderer(&document, &context.fontCache, &context.iccProfileCache, &context.cms, &context.activity, features, PDFMeshQualitySettings());
    renderer.compile(&compiledPage, 0);

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QElapsedTimer timer;
    timer.start();
    {
        QPdfWriter writer(&buffer);
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QSizeF(200, 200), QPageSize::Point));
        writer.setPageMargins(QMarginsF());
        QPainter painter(&writer);
        compiledPage.draw(&painter, context.page->getCropBox(), PDFRenderer::createPagePointToDevicePointMatrix(context.page, QRect(0, 0, 200, 200)), features, 1.0);
    }
    QVERIFY(timer.elapsed() < qint64(4000) * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")));

    const PDFDocument writtenDocument = PDFDocumentReader(nullptr, nullptr, true, false).readFromBuffer(data);
    const QImage image = Helper::draw(writtenDocument, TestEngine::Direct);
    // The dash from 0 to 10 and the gap from 10 to 20 of the line at y = 100
    QVERIFY(qGray(image.pixel(5, 100)) < 128);
    QVERIFY(qGray(image.pixel(15, 100)) > 128);
}

void PageDrawingTest::imageInStrips_data()
{
    QTest::addColumn<QByteArray>("before");
    QTest::addColumn<bool>("isClipped");
    QTest::addColumn<int>("size");
    for (const int size : { 60, 100, 267 })
    {
        QTest::addRow("size %d", size) << QByteArray() << false << size;
        QTest::addRow("size %d, after a path", size) << QByteArray("0 0 5 5 re f ") << false << size;
        QTest::addRow("size %d, each strip in its clip", size) << QByteArray() << true << size;
    }
}

void PageDrawingTest::imageInStrips()
{
    // A black scan in strips of the height 1.92, whose edges are inside of pixels. QPainter rounds the edges of images and clips, so there is no pale line.
    // (Blend2D smooths them.)
    QFETCH(QByteArray, before);
    QFETCH(bool, isClipped);
    QFETCH(int, size);

    QByteArray content = before;
    for (int i = 0; i < 80; ++i)
    {
        const QByteArray y = QByteArray::number(20.0 + 1.92 * i, 'f', 2);
        content += "q " + (isClipped ? "20 " + y + " 160 1.92 re W n " : QByteArray()) + "160 0 0 1.92 20 " + y + " cm /X Do Q ";
    }
    const PDFDocument document = Helper::createDocument({ "/XObject << /X 5 0 R >>", content, { PageObject::image("/Width 16 /Height 2 /BitsPerComponent 1 /ColorSpace /DeviceGray", "00000000>") } });
    for (const TestEngine engine : { TestEngine::Direct, TestEngine::Compiled })
    {
        const QImage image = Helper::draw(document, engine, QSize(size, size));
        for (int y = size / 4; y < size * 3 / 4; ++y)
        {
            QVERIFY2(qGray(image.pixel(size / 2, y)) <= 1, qPrintable(QString("%1, row %2: %3").arg(Helper::getEngineName(engine)).arg(y).arg(qGray(image.pixel(size / 2, y)))));
        }
    }
}

void PageDrawingTest::thinShadingInItsClip()
{
    // The area of a shading pattern and its clip have the same edges, so a pixel has their coverage only once. (Blend2D draws the smoothed picture of
    // the shading under a smoothed clip.)
    const PDFDocument document = Helper::createDocument({ QByteArray("/Pattern << /P << /PatternType 2 /Shading << ") + Helper::RED_SHADING + ">> >> >>", "20 100 100 0.5 re W n /Pattern cs /P scn 20 100 100 0.5 re f", {} });
    for (const TestEngine engine : { TestEngine::Direct, TestEngine::Compiled })
    {
        const QByteArray difference = Helper::compare(Helper::draw(document, engine), { { 60, 100, 1, 0.5, 0.5 }, { 60, 101, 1, 1, 1 }, { 60, 99, 1, 1, 1 } });
        QVERIFY2(difference.isEmpty(), difference.constData());
    }
}

void PageDrawingTest::noiseIsAveragedOnCompiledPage_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::newRow("pattern") << QByteArray("/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do");
    QTest::newRow("alpha") << QByteArray("/H gs 0 g 200 0 0 200 0 0 cm /X Do");
}

void PageDrawingTest::noiseIsAveragedOnCompiledPage()
{
    // A stencil mask of 1600 x 1600 samples is drawn to 200 x 200 pixels, so a pixel has 64 samples. In the left half every eighth column
    // is painted (the first one of a pixel), in the right half all the others are. Without the averaging a pixel is painted by a
    // few of its samples. The averages of bitonal images do not need the feature SmoothImages. The pattern has two colors, so its
    // picture multiplied by the mask is not bitonal.
    QFETCH(QByteArray, content);

    const int size = 1600;
    QByteArray samples;
    for (int row = 0; row < size; ++row)
    {
        // 0 is painted. The rows are shifted by a sample, so the shape has too many runs for a path.
        const uchar painted = uchar(0x80u >> (row % 8));
        samples += QByteArray(size / 16, char(uchar(~painted))) + QByteArray(size / 16, char(painted));
    }
    const PDFDocument document = Helper::createDocument({ "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >> /ExtGState << /H << /ca 0.5 >> >>", content,
                                                          { PageObject::stream("/Type /XObject /Subtype /Image /Width 1600 /Height 1600 /BitsPerComponent 1 /ImageMask true", samples), PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 0 200 200 re f 0.2 g 0 0 200 100 re f") } });
    Helper::Context context(&document);
    const PDFRenderer::Features features = PDFRenderer::Features(PDFRenderer::Antialiasing | PDFRenderer::TextAntialiasing);
    const PDFRenderer renderer(&document, &context.fontCache, &context.iccProfileCache, &context.cms, &context.activity, features, PDFMeshQualitySettings());

    QImage directImage(200, 200, QImage::Format_ARGB32_Premultiplied);
    directImage.fill(Qt::white);
    QImage compiledImage = directImage;
    {
        QPainter painter(&directImage);
        renderer.render(&painter, QRectF(0, 0, 200, 200), 0);
    }
    PDFPrecompiledPage compiledPage;
    renderer.compile(&compiledPage, 0);
    {
        QPainter painter(&compiledImage);
        compiledPage.draw(&painter, context.page->getCropBox(), PDFRenderer::createPagePointToDevicePointMatrix(context.page, QRect(0, 0, 200, 200)), features, 1.0);
    }

    for (const QPoint& pixel : { QPoint(20, 20), QPoint(51, 130), QPoint(80, 77), QPoint(120, 20), QPoint(151, 130), QPoint(180, 77) })
    {
        const int direct = qGray(directImage.pixel(pixel));
        const int compiled = qGray(compiledImage.pixel(pixel));
        QVERIFY2(std::abs(direct - compiled) <= 6, qPrintable(QString("(%1, %2): direct %3, compiled %4").arg(pixel.x()).arg(pixel.y()).arg(direct).arg(compiled)));
        // The pixels are neither the paper nor the ink
        QVERIFY(compiled > 10 && compiled < 245);
    }
    // The dark half has more ink than the pale one
    QVERIFY(qGray(compiledImage.pixel(150, 100)) + 60 < qGray(compiledImage.pixel(50, 100)));
}

void PageDrawingTest::magnifiedStencilMaskOfPattern_data()
{
    QTest::addColumn<QByteArray>("matrix");
    QTest::addColumn<std::vector<TestColor>>("colors");

    // A mask of 200 x 200 samples, a chessboard. Its lower left sample is painted. The pattern has the cells 200 x 200, the left half of a cell is
    // red, the right one cyan. Under the magnification 20000 a sample is 100 x 100.
    const std::vector<TestColor> pattern = { { 10, 10, 1, 0, 0 }, { 90, 190, 1, 0, 0 }, { 110, 10, 0, 1, 1 }, { 190, 190, 0, 1, 1 } };
    QTest::newRow("20000") << QByteArray("20000 0 0 20000 0 0") << std::vector<TestColor>{ { 10, 10, 1, 0, 0 }, { 90, 90, 1, 0, 0 }, { 110, 110, 0, 1, 1 }, { 190, 190, 0, 1, 1 }, { 50, 150, 1, 1, 1 }, { 150, 50, 1, 1, 1 } };
    QTest::newRow("20000, moved by a sample") << QByteArray("20000 0 0 20000 -10000 -10100") << std::vector<TestColor>{ { 50, 150, 1, 0, 0 }, { 150, 50, 0, 1, 1 }, { 50, 50, 1, 1, 1 }, { 150, 150, 1, 1, 1 } };
    QTest::newRow("20000, turned") << QByteArray("0 20000 -20000 0 200 0") << std::vector<TestColor>{ { 50, 150, 1, 0, 0 }, { 150, 50, 0, 1, 1 }, { 50, 50, 1, 1, 1 }, { 150, 150, 1, 1, 1 } };
    // The page is inside of one sample.
    QTest::newRow("10^6") << QByteArray("1000000 0 0 1000000 0 0") << pattern;
    QTest::newRow("10^8") << QByteArray("100000000 0 0 100000000 0 0") << pattern;
    QTest::newRow("10^10") << QByteArray("10000000000 0 0 10000000000 0 0") << pattern;
    QTest::newRow("10^10 in one direction") << QByteArray("10000000000 0 0 200 0 0") << std::vector<TestColor>{ { 50, 0.5, 1, 0, 0 }, { 150, 0.5, 0, 1, 1 }, { 50, 1.5, 1, 1, 1 }, { 50, 100.5, 1, 0, 0 } };
}

void PageDrawingTest::magnifiedStencilMaskOfPattern()
{
    QFETCH(QByteArray, matrix);
    QFETCH(std::vector<TestColor>, colors);

    // The mask is painted by a picture of the pattern (it has too many samples for a path)
    QByteArray samples;
    for (int row = 0; row < 200; ++row)
    {
        samples += QByteArray(row % 2 == 0 ? "\xAA" : "\x55").repeated(25);
    }
    const TestPage page{ "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn " + matrix + " cm /X Do",
                         { PageObject::stream("/Type /XObject /Subtype /Image /Width 200 /Height 200 /BitsPerComponent 1 /ImageMask true", samples), PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 1 1 rg 0 0 200 200 re f 1 0 0 rg 0 0 100 200 re f") } };
    const QByteArray difference = Helper::check(page, colors);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::noisyStencilMask_data()
{
    QTest::addColumn<QByteArray>("graphicState");
    QTest::addColumn<QByteArray>("matrix");
    QTest::addColumn<QColor>("backdrop");
    QTest::addColumn<QColor>("expected");

    // The pattern is cyan; over yellow with Multiply it is green, with the alpha 0.5 over white it is (0.5, 1, 1). The second matrix turns the
    // mask by 180 degrees: its first row is at the bottom from the right to the left.
    const QByteArray matrix = "200 0 0 200 0 0 cm ";
    QTest::newRow("opaque") << QByteArray() << matrix << QColor(Qt::white) << QColor(0, 255, 255);
    QTest::newRow("turned") << QByteArray() << QByteArray("-200 0 0 -200 200 200 cm ") << QColor(Qt::white) << QColor(0, 255, 255);
    QTest::newRow("alpha") << QByteArray("/F gs ") << matrix << QColor(Qt::white) << QColor(128, 255, 255);
    QTest::newRow("blend mode") << QByteArray("/M gs ") << matrix << QColor(Qt::yellow) << QColor(0, 255, 0);
}

void PageDrawingTest::noisyStencilMask()
{
    QFETCH(QByteArray, graphicState);
    QFETCH(QByteArray, matrix);
    QFETCH(QColor, backdrop);
    QFETCH(QColor, expected);

    // 200 x 200 samples, one for each pixel of the page. The painted ones (0) are a chessboard except of the first quarter of the rows and columns,
    // so there are 17500 runs of samples, much more than a path can have.
    auto isPainted = [](int column, int row) { return (column + row) % 2 == 0 && !(column < 50 && row < 50); };
    QByteArray samples;
    for (int row = 0; row < 200; ++row)
    {
        for (int column = 0; column < 200; column += 8)
        {
            int value = 0;
            for (int bit = 0; bit < 8; ++bit)
            {
                value = 2 * value + (isPainted(column + bit, row) ? 0 : 1);
            }
            samples += QByteArray::number(value, 16).rightJustified(2, '0');
        }
    }

    const QByteArray backdropFill = QByteArray::number(backdrop.redF()) + " " + QByteArray::number(backdrop.greenF()) + " " + QByteArray::number(backdrop.blueF()) + " rg 0 0 200 200 re f ";
    const PDFDocument document = Helper::createDocument({ "/ExtGState << /F << /ca 0.5 >> /M << /BM /Multiply >> >> /XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>",
                                                          backdropFill + graphicState + "/Pattern cs /P scn q " + matrix + "/X Do Q",
                                                          { PageObject::image("/Width 200 /Height 200 /BitsPerComponent 1 /ImageMask true", samples + ">"), PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 1 1 rg 0 0 100 100 re f") } });
    const bool isTurned = matrix.startsWith('-');
    for (const TestEngine engine : TEST_ENGINES)
    {
        const QImage image = Helper::draw(document, engine);
        int wrongPixels = 0;
        for (int row = 0; row < 200; ++row)
        {
            for (int column = 0; column < 200; ++column)
            {
                const QColor color = isPainted(isTurned ? 199 - column : column, isTurned ? 199 - row : row) ? expected : backdrop;
                const QRgb pixel = image.pixel(column, row);
                wrongPixels += std::abs(qRed(pixel) - color.red()) > 3 || std::abs(qGreen(pixel) - color.green()) > 3 || std::abs(qBlue(pixel) - color.blue()) > 3;
            }
        }
        QVERIFY2(wrongPixels == 0, qPrintable(QString("%1: %2 pixels").arg(Helper::getEngineName(engine)).arg(wrongPixels)));
    }
}

void PageDrawingTest::noisyStencilMaskIsReduced()
{
    // A descendant, which does not compose images, gets a path of a limited size. Each square of 2 x 2 samples has three painted ones, so the
    // mask has 10000 + 100 runs of samples, and the reduced one is painted everywhere (3 / 4 of the square is more than a half).
    QByteArray samples;
    for (int row = 0; row < 200; ++row)
    {
        samples += QByteArray(row % 2 == 0 ? "aa" : "00").repeated(25);
    }
    const PDFDocument document = Helper::createDocument({ "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do",
                                                          { PageObject::image("/Width 200 /Height 200 /BitsPerComponent 1 /ImageMask true", samples + ">"), PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 0 200 200 re f") } });
    Helper::Context context(&document);
    RecordingProcessor processor(&context);
    const QList<PDFRenderError> errors = processor.processContents();
    QVERIFY(errors.isEmpty());
    QCOMPARE(processor.events, QStringList({ "begin pattern a1", "clip", "clip", "paint fill w1 ca1", "end pattern a1 ca1" }));
    QCOMPARE(processor.clips.front().boundingRect(), QRectF(0, 0, 200, 200));
    QVERIFY2(processor.clips.front().elementCount() <= 5 * 2000, qPrintable(QString::number(processor.clips.front().elementCount())));
}

void PageDrawingTest::noisyStencilMaskIsAveraged_data()
{
    QTest::addColumn<int>("size");
    QTest::newRow("four samples in a pixel") << 400;
    // The compiled page has an image of 16 millions of pixels at most, the mask has 25
    QTest::newRow("mask larger than its image") << 5000;
}

void PageDrawingTest::noisyStencilMaskIsAveraged()
{
    // A chessboard of samples smaller than a pixel: a half of each pixel is painted by cyan, so it is (0.5, 1, 1). The first half of the columns in the upper
    // half of the rows is not painted. The pattern has a second color in its corner: a picture of one color would be scaled down as a bitonal scan, whose
    // thin lines are made darker.
    QFETCH(int, size);

    QByteArray samples;
    for (int row = 0; row < size; ++row)
    {
        const QByteArray chessboard = QByteArray(row % 2 == 0 ? "\x55" : "\xAA").repeated(size / 8);
        samples += row < size / 2 ? QByteArray(size / 16, '\xFF') + chessboard.mid(size / 16) : chessboard;
    }
    const QByteArray number = QByteArray::number(size);
    const PDFDocument document = Helper::createDocument({ "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn 200 0 0 200 0 0 cm /X Do",
                                                          { PageObject::stream("/Type /XObject /Subtype /Image /Width " + number + " /Height " + number + " /BitsPerComponent 1 /ImageMask true", samples), PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 1 1 rg 0 0 100 100 re f 1 0 0 rg 0 0 5 5 re f") } });
    for (const TestEngine engine : { TestEngine::Direct, TestEngine::Compiled })
    {
        const QImage image = Helper::draw(document, engine);
        const QByteArray difference = Helper::compare(image, { { 50.5, 97.5, 0.5, 1, 1 }, { 50.5, 30.5, 0.5, 1, 1 }, { 103.5, 140.5, 0.5, 1, 1 }, { 97.5, 103.5, 1, 1, 1 }, { 30.5, 170.5, 1, 1, 1 } }, 0.03);
        QVERIFY2(difference.isEmpty(), (Helper::getEngineName(engine) + difference).constData());
    }
}

void PageDrawingTest::noisyStencilMaskWithoutImage_data()
{
    QTest::addColumn<QByteArray>("target");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<std::vector<TestColor>>("colors");

    // A noisy mask, whose reduced shape is painted everywhere (noisyStencilMaskIsReduced)
    const QByteArray pattern = "/Pattern cs /P scn ";
    const std::vector<TestColor> cyan = { { 50, 50, 0, 1, 1 }, { 150, 120, 0, 1, 1 } };
    const std::vector<TestColor> white = { { 50, 50, 1, 1, 1 }, { 150, 120, 1, 1, 1 } };
    // A picture has no pixels, and a viewport of the painter is not a part of its world matrix: the reduced shape is painted
    QTest::newRow("picture") << QByteArray("picture") << QByteArray(pattern + "200 0 0 200 0 0 cm /X Do") << cyan;
    QTest::newRow("viewport") << QByteArray("viewport") << QByteArray(pattern + "200 0 0 200 0 0 cm /X Do") << cyan;
    // Nothing of these masks is visible
    QTest::newRow("beside the page") << QByteArray("image") << QByteArray(pattern + "200 0 0 200 300 0 cm /X Do") << white;
    QTest::newRow("form with a matrix without an inverse") << QByteArray("image") << QByteArray(pattern + "/F Do") << white;
    QTest::newRow("page of zero height") << QByteArray("zero height") << QByteArray(pattern + "200 0 0 200 0 0 cm /X Do") << white;
}

void PageDrawingTest::noisyStencilMaskWithoutImage()
{
    QFETCH(QByteArray, target);
    QFETCH(QByteArray, content);
    QFETCH(std::vector<TestColor>, colors);

    QByteArray samples;
    for (int row = 0; row < 200; ++row)
    {
        samples += QByteArray(row % 2 == 0 ? "aa" : "00").repeated(25);
    }
    const TestPage page{ "/XObject << /X 5 0 R /F 7 0 R >> /Pattern << /P 6 0 R >>", content,
                         { PageObject::image("/Width 200 /Height 200 /BitsPerComponent 1 /ImageMask true", samples + ">"), PageObject::tiling(200, "/PaintType 1 /Resources << >>", "0 1 1 rg 0 0 200 200 re f"),
                           PageObject::form("/Matrix [200 0 0 0 0 100] /Resources << /XObject << /X 5 0 R >> >>", "/X Do") } };
    if (target == "image")
    {
        const QByteArray difference = Helper::check(page, colors);
        QVERIFY2(difference.isEmpty(), difference.constData());
        return;
    }

    const PDFDocument document = Helper::createDocument(page);
    Helper::Context context(&document);
    const PDFRenderer renderer(&document, &context.fontCache, &context.iccProfileCache, &context.cms, &context.activity, PDFRenderer::Features(PDFRenderer::Antialiasing), PDFMeshQualitySettings());
    QImage image(Helper::PAGE_SIZE, Helper::PAGE_SIZE, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    const QRectF pageRect(image.rect());
    if (target == "zero height")
    {
        QPainter painter(&image);
        renderer.render(&painter, QRectF(0, 80, Helper::PAGE_SIZE, 0), 0);
    }
    else if (target == "picture")
    {
        QPicture picture;
        {
            QPainter painter(&picture);
            renderer.render(&painter, pageRect, 0);
        }
        QPainter painter(&image);
        painter.drawPicture(0, 0, picture);
    }
    else
    {
        // The page is drawn to the right half of the window and the viewport moves it back
        QPainter painter(&image);
        painter.setWindow(Helper::PAGE_SIZE, 0, Helper::PAGE_SIZE, Helper::PAGE_SIZE);
        painter.setViewport(image.rect());
        renderer.render(&painter, pageRect.translated(Helper::PAGE_SIZE, 0), 0);
    }
    const QByteArray difference = Helper::compare(image, colors);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::transparencyRenderer_data()
{
    QTest::addColumn<TestPage>("page");
    QTest::addColumn<std::vector<TestColor>>("colors");

    // The mask paints the half x > 100 by white, outside of it is the luminosity of black, so red is visible for x > 100 (11.5.3).
    // The mask is set before the matrix moves the space by 50 to the left.
    const QByteArray states = "/ExtGState << /G << /SMask << /S /Luminosity /G 5 0 R >> >> /N << /SMask /None >> /F << /ca 0.5 >> /O << /ca 1 >> /M << /BM /Multiply >> /C << /BM /Compatible >> >> ";
    const PageObject mask = PageObject::form("/Group << /S /Transparency /CS /DeviceGray >>", "1 g 100 0 100 200 re f");
    QTest::newRow("soft mask restored by Q") << TestPage{ states, "/G gs 1 0 0 1 -50 0 cm q /N gs Q 1 0 0 rg 0 0 300 200 re f", { mask } } << std::vector<TestColor>{ { 75, 100, 1, 1, 1 }, { 125, 100, 1, 0, 0 } };
    QTest::newRow("soft mask set under another matrix") << TestPage{ states, "/G gs 1 0 0 1 -50 0 cm /G gs 1 0 0 rg 0 0 300 200 re f", { mask } } << std::vector<TestColor>{ { 25, 100, 1, 1, 1 }, { 75, 100, 1, 0, 0 }, { 125, 100, 1, 0, 0 } };

    // 11.6.7: the cells are one group, in which red covers blue, and the group is painted with the alpha 0.5
    const QByteArray patterns = states + "/Pattern << /P 6 0 R >> ";
    QTest::newRow("alpha of a pattern") << TestPage{ patterns, "/F gs /Pattern cs /P scn 0 0 200 200 re f", { mask, PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 0 1 rg 0 0 100 100 re f 1 0 0 rg 0 0 100 100 re f") } } << std::vector<TestColor>{ { 50, 50, 1, 0.5, 0.5 } };
    QTest::newRow("alpha 1 in a cell") << TestPage{ patterns, "/F gs /Pattern cs /P scn 0 0 200 200 re f", { mask, PageObject::tiling(100, "/PaintType 1 /Resources << " + states + ">>", "/O gs 1 0 0 rg 0 0 100 100 re f") } } << std::vector<TestColor>{ { 50, 50, 1, 0.5, 0.5 } };
    QTest::newRow("Multiply of a pattern") << TestPage{ patterns, "1 1 0 rg 0 0 200 200 re f /M gs /Pattern cs /P scn 0 0 200 200 re f", { mask, PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 100 100 re f 0 1 1 rg 0 0 100 100 re f") } } << std::vector<TestColor>{ { 50, 50, 0, 1, 0 } };
    QTest::newRow("Compatible of a pattern") << TestPage{ patterns, "1 1 0 rg 0 0 200 200 re f /C gs /Pattern cs /P scn 0 0 200 200 re f", { mask, PageObject::tiling(100, "/PaintType 1 /Resources << >>", "0 1 1 rg 0 0 100 100 re f") } } << std::vector<TestColor>{ { 50, 50, 0, 1, 1 } };
    QTest::newRow("soft mask of a pattern") << TestPage{ patterns, "/G gs /Pattern cs /P scn 0 0 200 200 re f", { mask, PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 100 100 re f") } } << std::vector<TestColor>{ { 50, 50, 1, 1, 1 }, { 150, 50, 1, 0, 0 } };

    // 8.4.3.6: the phase 30 is the middle of the gap: 10 of the gap, then the dashes 10 - 30, 50 - 70 ...
    QTest::newRow("dashes") << TestPage{ "", "1 0 0 RG 10 w [20 20] 30 d 0 100 m 200 100 l S", {} } << std::vector<TestColor>{ { 5, 100, 1, 1, 1 }, { 20, 100, 1, 0, 0 }, { 40, 100, 1, 1, 1 }, { 60, 100, 1, 0, 0 }, { 60, 110, 1, 1, 1 } };

    // 8.5.4: a clip without an area, and two clips, which do not overlap, leave nothing
    QTest::newRow("clip without an area") << TestPage{ "", "q 50 50 100 0 re W n 1 0 0 rg 0 0 200 200 re f Q 0 0 1 rg 0 0 50 50 re f", {} } << std::vector<TestColor>{ { 100, 100, 1, 1, 1 }, { 100, 50, 1, 1, 1 }, { 25, 25, 0, 0, 1 } };
    QTest::newRow("clip without an area inside of a clip") << TestPage{ "", "50 50 100 100 re W n 100 100 m W n 1 0 0 rg 0 0 200 200 re f", {} } << std::vector<TestColor>{ { 100, 100, 1, 1, 1 }, { 25, 25, 1, 1, 1 } };
    QTest::newRow("clips, which do not overlap") << TestPage{ "", "0 0 50 50 re W n 100 100 50 50 re W n 1 0 0 rg 0 0 200 200 re f", {} } << std::vector<TestColor>{ { 25, 25, 1, 1, 1 }, { 125, 125, 1, 1, 1 }, { 75, 75, 1, 1, 1 } };

    // Item 123 of SECURITY_TODO.md: the space Pattern has no components
    QTest::newRow("group in the Pattern space") << TestPage{ "/XObject << /X 5 0 R >>", "/X Do", { PageObject::form("/Group << /S /Transparency /I true /CS /Pattern >>", "1 0 0 rg 50 50 100 100 re f") } } << std::vector<TestColor>{ { 100, 100, 1, 0, 0 } };
    QTest::newRow("stencil mask of a shading") << TestPage{ QByteArray("/XObject << /X 5 0 R >> /Pattern << /P << /PatternType 2 /Shading << ") + Helper::RED_SHADING + ">> >> >>", "/Pattern cs /P scn 100 0 0 100 50 50 cm /X Do", { PageObject::image("/Width 2 /Height 2 /BitsPerComponent 1 /ImageMask true", "40 80>") } }
                                               << std::vector<TestColor>{ { 75, 125, 1, 0, 0 }, { 125, 75, 1, 0, 0 }, { 125, 125, 1, 1, 1 }, { 75, 75, 1, 1, 1 } };
    QTest::newRow("stencil mask of a tiling pattern") << TestPage{ "/XObject << /X 5 0 R >> /Pattern << /P 6 0 R >>", "/Pattern cs /P scn 100 0 0 100 50 50 cm /X Do", { PageObject::image("/Width 1 /Height 1 /BitsPerComponent 1 /ImageMask true", "00>"), PageObject::tiling(100, "/PaintType 1 /Resources << >>", "1 0 0 rg 0 0 100 100 re f") } }
                                                      << std::vector<TestColor>{ { 75, 75, 1, 0, 0 }, { 25, 25, 1, 1, 1 } };
}

void PageDrawingTest::transparencyRenderer()
{
    QFETCH(TestPage, page);
    QFETCH(std::vector<TestColor>, colors);

    const QByteArray difference = Helper::compare(Helper::drawTransparency(Helper::createDocument(page)), colors);
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::mergedClips_data()
{
    QTest::addColumn<QTransform>("fillMatrix");
    QTest::addColumn<bool>("isPainted");

    // A rectangle under a clip by a triangle is replaced by the filled triangle, whatever is the matrix of the rectangle. Under a matrix without an
    // inverse it has no area.
    QTest::newRow("one matrix") << QTransform() << true;
    QTest::newRow("another matrix of the rectangle") << QTransform(0, 2, -2, 0, 400, 0) << true;
    QTest::newRow("matrix without an inverse") << QTransform::fromScale(1, 0) << false;
}

void PageDrawingTest::mergedClips()
{
    QFETCH(QTransform, fillMatrix);
    QFETCH(bool, isPainted);

    // The triangle (0, 0), (200, 0), (0, 200)
    QPainterPath triangle;
    triangle.addPolygon(QPolygonF({ QPointF(0, 0), QPointF(200, 0), QPointF(0, 200) }));
    triangle.closeSubpath();
    QPainterPath rectangle;
    rectangle.addRect(QRectF(-10, -10, 420, 420));

    PDFPrecompiledPage page;
    page.addSaveGraphicState();
    page.addSetWorldMatrix(QTransform());
    page.addClip(triangle);
    page.addSetWorldMatrix(fillMatrix);
    page.addPath(Qt::NoPen, Qt::black, rectangle, false);
    page.addRestoreGraphicState();
    page.optimize();

    QImage image(Helper::PAGE_SIZE, Helper::PAGE_SIZE, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        page.draw(&painter, QRectF(), QTransform(), PDFRenderer::Features(PDFRenderer::Antialiasing), 1.0);
    }
    const double ink = Helper::getInk(image, image.rect());
    QVERIFY2(std::abs(ink - (isPainted ? 20000.0 : 0.0)) < (isPainted ? 20.0 : 0.001), qPrintable(QString::number(ink)));
    QCOMPARE(qGray(image.pixel(20, 150)), isPainted ? 0 : 255);
    QCOMPARE(qGray(image.pixel(150, 20)), isPainted ? 0 : 255);
}

void PageDrawingTest::unbalancedRestoreInCompiledPage()
{
    // A restore without a save changes nothing: the clip after it is merged with the object under it as usual
    QPainterPath triangle;
    triangle.addPolygon(QPolygonF({ QPointF(0, 0), QPointF(200, 0), QPointF(0, 200) }));
    triangle.closeSubpath();
    QPainterPath rectangle;
    rectangle.addRect(QRectF(0, 0, 200, 200));

    PDFPrecompiledPage page;
    page.addRestoreGraphicState();
    page.addSaveGraphicState();
    page.addClip(triangle);
    page.addPath(Qt::NoPen, Qt::black, rectangle, false);
    page.addRestoreGraphicState();
    page.optimize();

    QImage image(Helper::PAGE_SIZE, Helper::PAGE_SIZE, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.save();
        page.draw(&painter, QRectF(), QTransform(), PDFRenderer::Features(PDFRenderer::Antialiasing), 1.0);
    }
    QVERIFY(std::abs(Helper::getInk(image, image.rect()) - 20000.0) < 20.0);
}

void PageDrawingTest::realTextInNone()
{
    // The text drawn as a text and not as its outlines (printing): the color space /None paints nothing (8.6.6.4), a red text is red
    const QByteArray resources = "/Font << /T 5 0 R >> /ColorSpace << /N [/Separation /None /DeviceGray << /FunctionType 2 /N 1 /Domain [0 1] /C0 [1] /C1 [0] >>] >>";
    const PDFDocument document = Helper::createDocument({ resources, "BT /T 100 Tf /N cs 1 scn 20 20 Td (I) Tj 1 0 0 rg 100 0 Td (I) Tj ET", Helper::createFont(5) });
    Helper::Context context(&document);
    const PDFRenderer renderer(&document, &context.fontCache, &context.iccProfileCache, &context.cms, &context.activity, PDFRenderer::Features(PDFRenderer::Antialiasing | PDFRenderer::TextAntialiasing | PDFRenderer::RealText), PDFMeshQualitySettings());
    QImage image(Helper::PAGE_SIZE, Helper::PAGE_SIZE, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        renderer.render(&painter, QRectF(image.rect()), 0);
    }
    QCOMPARE(Helper::getInk(image, QRect(0, 0, 100, 200)), 0.0);
    // The letter I of the size 100 is a stem about 9 x 72
    const double ink = Helper::getInk(image, QRect(100, 0, 100, 200));
    QVERIFY2(ink > 400.0 && ink < 1000.0, qPrintable(QString::number(ink)));
}

void PageDrawingTest::annotationWithConvertedColors()
{
    // The appearance stream of an annotation is drawn by PDFPainter with inverted colors: the red fill is cyan, the blue stroke is yellow, and
    // the objects with one of them only are right too
    const PDFDocument document = Helper::createDocument({ ">> /Annots [5 0 R] /Unused <<", "",
                                                          { PageObject::dictionary("<< /Type /Annot /Subtype /Stamp /Rect [0 0 200 200] /F 4 /AP << /N 6 0 R >> >>"),
                                                            PageObject::form("", "1 0 0 rg 0 0 1 RG 20 w 50 50 100 40 re B 50 120 40 40 re f 120 140 m 180 140 l S") } });
    Helper::Context context(&document);
    PDFCMSManager cmsManager(nullptr);
    for (const bool isInverted : { false, true })
    {
        PDFRenderer::Features features = PDFRenderer::Features(PDFRenderer::Antialiasing | PDFRenderer::DisplayAnnotations);
        if (isInverted)
        {
            features |= PDFRenderer::ColorAdjust_Invert | PDFRenderer::ColorAdjust_Annotations;
        }
        PDFAnnotationManager annotationManager(&context.fontCache, &context.iccProfileCache, &cmsManager, &context.activity, PDFMeshQualitySettings(), features, PDFAnnotationManager::Target::View, nullptr);
        annotationManager.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &context.activity));

        QImage image(Helper::PAGE_SIZE, Helper::PAGE_SIZE, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QList<PDFRenderError> errors;
        {
            QPainter painter(&image);
            PDFTextLayoutGetter layoutGetter(nullptr, 0);
            annotationManager.drawPage(&painter, 0, nullptr, layoutGetter, PDFRenderer::createPagePointToDevicePointMatrix(context.page, image.rect()), PDFColorConvertor(), errors);
        }
        QVERIFY(errors.isEmpty());
        const double x = isInverted ? 1.0 : 0.0;
        const double y = 1.0 - x;
        const QByteArray difference = Helper::compare(image, { { 100, 70, y, x, x }, { 45, 70, x, x, y }, { 70, 140, y, x, x }, { 150, 140, x, x, y }, { 20, 20, 1, 1, 1 } });
        QVERIFY2(difference.isEmpty(), difference.constData());
    }
}

void PageDrawingTest::blendEngineLines()
{
    // A line outside of the clip does not end the drawing of the others, and a clipped line has its width: the ellipse of the clip
    // covers the page from 50 to 150, the lines of the width 10 with butt caps are completely inside of it or outside of it
    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    {
        PDFBLPaintDevice device(image, false);
        QPainter painter(&device);
        painter.fillRect(QRect(0, 0, 200, 200), Qt::white);
        QPainterPath clip;
        clip.addEllipse(QRectF(50, 50, 100, 100));
        painter.setClipPath(clip);
        painter.setPen(QPen(Qt::black, 10.0, Qt::SolidLine, Qt::FlatCap));
        const QLineF lines[] = { QLineF(10, 10, 40, 10), QLineF(80, 80, 120, 80), QLineF(80, 120, 120, 120) };
        painter.drawLines(lines, 3);
    }
    QVERIFY2(std::abs(Helper::getInk(image, image.rect()) - 800.0) < 4.0, qPrintable(QString::number(Helper::getInk(image, image.rect()))));

    QImage integerImage(200, 200, QImage::Format_ARGB32_Premultiplied);
    {
        PDFBLPaintDevice device(integerImage, false);
        QPainter painter(&device);
        painter.fillRect(QRect(0, 0, 200, 200), Qt::white);
        painter.setPen(QPen(Qt::black, 10.0, Qt::SolidLine, Qt::FlatCap));
        const QLine lines[] = { QLine(80, 80, 120, 80), QLine(80, 120, 120, 120) };
        painter.drawLines(lines, 2);
    }
    QVERIFY2(std::abs(Helper::getInk(integerImage, integerImage.rect()) - 800.0) < 4.0, qPrintable(QString::number(Helper::getInk(integerImage, integerImage.rect()))));
}

void PageDrawingTest::blendEngineTiledPixmap()
{
    // QPainter::drawTiledPixmap: the point (1, 0) of the pixmap is in the left top corner of the rectangle. The pixmap has four columns,
    // the first one is black, the others are white: the black columns are 3, 7, 11 ... from the left side of the rectangle.
    QPixmap pixmap(4, 4);
    pixmap.fill(Qt::white);
    {
        QPainter painter(&pixmap);
        painter.fillRect(QRect(0, 0, 1, 4), Qt::black);
    }

    QImage image(100, 100, QImage::Format_ARGB32_Premultiplied);
    {
        PDFBLPaintDevice device(image, false);
        QPainter painter(&device);
        painter.fillRect(QRect(0, 0, 100, 100), Qt::red);
        QPainterPath clip;
        clip.addEllipse(QRectF(0, 0, 100, 100));
        clip.addRect(QRectF(0, 0, 40, 40));
        clip.setFillRule(Qt::WindingFill);
        painter.setClipPath(clip);
        painter.drawTiledPixmap(QRectF(10, 20, 80, 78), pixmap, QPointF(1, 0));
    }

    for (int column = 10; column < 90; ++column)
    {
        const QColor expected = (column - 10) % 4 == 3 ? Qt::black : Qt::white;
        QCOMPARE(QColor(image.pixel(column, 50)), expected);
    }
    QCOMPARE(QColor(image.pixel(9, 50)), QColor(Qt::red));
    QCOMPARE(QColor(image.pixel(90, 50)), QColor(Qt::red));
    QCOMPARE(QColor(image.pixel(50, 19)), QColor(Qt::red));
    // Outside of the ellipse of the clip
    QCOMPARE(QColor(image.pixel(15, 95)), QColor(Qt::red));
}

void PageDrawingTest::blendEngineManyClips()
{
    // Many clips one after another without a restore: each of them is a triangle with a corner at the origin, which contains the
    // square 0 0 20 20, and they have an edge in common. The last one is the smallest one.
    QByteArray content;
    for (int i = 0; i < 3000; ++i)
    {
        const QByteArray size = QByteArray::number(200.0 - 0.05 * i, 'f', 2);
        content += "0 0 m " + size + " 0 l 0 " + size + " l h W n ";
    }
    const PDFDocument document = Helper::createDocument({ "", content + "0 0 200 200 re f", {} });
    // The side of the last triangle is 200 - 0.05 * 2999 = 50.05, its area is 50.05 * 50.05 / 2
    for (const TestEngine engine : { TestEngine::Blend2D, TestEngine::Blend2DThreads })
    {
        const double ink = Helper::getInk(Helper::draw(document, engine), QRect(0, 0, 200, 200));
        QVERIFY2(std::abs(ink - 0.5 * 50.05 * 50.05) < 6.0, qPrintable(QString::number(ink)));
    }
}

void PageDrawingTest::blendEngineManyObjectsUnderClip()
{
    // More objects than are drawn synchronously under one clip (256): the threads have to finish them, before the clip is applied. Red over black, the
    // hexagon of the clip is 23400 (coveredArea).
    const PDFDocument document = Helper::createDocument({ "", "q " + QByteArray(Helper::HEXAGON_CLIP) + QByteArray("0 g 0 0 200 200 re f 1 0 0 rg 0 0 200 200 re f ").repeated(300) + "Q", {} });
    for (const TestEngine engine : { TestEngine::Blend2D, TestEngine::Blend2DThreads })
    {
        const QImage image = Helper::draw(document, engine);
        const double ink = Helper::getInk(image, QRect(0, 0, 200, 200));
        QVERIFY2(std::abs(ink - 23400.0) <= 20.0, qPrintable(QString::number(ink)));
        const QByteArray difference = Helper::compare(image, { { 100, 100, 1, 0, 0 }, { 5, 5, 1, 1, 1 }, { 195, 195, 1, 1, 1 } });
        QVERIFY2(difference.isEmpty(), difference.constData());
    }
}

void PageDrawingTest::blendEngineClipOfAnotherParent()
{
    // The same triangle (the lower left half of the page) inside of two different clips: the left half, then the lower one. Each clip has two
    // objects, so it cannot be replaced by a filled shape.
    const QByteArray triangle = "0 0 m 200 0 l 0 200 l h W n ";
    const QByteArray content = "q 0 0 m 100 0 l 99 100 l 100 200 l 0 200 l h W n q " + triangle + "1 0 0 rg 0 0 200 200 re f 0 0 200 200 re f Q Q "
                               "q 0 0 m 200 0 l 200 20 l 100 19 l 0 20 l h W n q " + triangle + "0 0 1 rg 0 0 200 200 re f 0 0 200 200 re f Q Q";
    const QByteArray difference = Helper::check({ "", content, {} }, { { 50, 100, 1, 0, 0 }, { 120, 60, 1, 1, 1 }, { 50, 10, 0, 0, 1 }, { 150, 10, 0, 0, 1 }, { 195, 15, 1, 1, 1 } });
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::blendEngineMiterUnderClip()
{
    // The half of the angle at (90, 100) has the tangent 5 / 80, so the miter of the line of the width 10 ends 5 / sin(3.58) = 80 to the right of
    // it. The clip has the columns up to 120 and the lowest rows of the whole page, so the end of the miter is outside of it.
    const QByteArray content = "q 0 0 m 200 0 l 200 20 l 120 20 l 120 200 l 0 200 l h W n 1 0 0 RG 10 w 20 M 10 95 m 90 100 l 10 105 l S Q";
    const QByteArray difference = Helper::check({ "", content, {} }, { { 90, 100, 1, 0, 0 }, { 110, 100, 1, 0, 0 }, { 135, 100, 1, 1, 1 }, { 150, 100, 1, 1, 1 } });
    QVERIFY2(difference.isEmpty(), difference.constData());
}

void PageDrawingTest::blendEngineOpacityUnderClip()
{
    // The opacity and the composition mode are set before the clip, and they hold for the objects under it: red with the opacity 0.5 over
    // white is (1, 0.5, 0.5)
    for (const bool isMultithreaded : { false, true })
    {
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        {
            PDFBLPaintDevice device(image, isMultithreaded);
            QPainter painter(&device);
            painter.fillRect(QRect(0, 0, 200, 200), Qt::white);
            painter.setOpacity(0.5);
            QPainterPath clip;
            clip.addEllipse(QRectF(50, 50, 100, 100));
            painter.setClipPath(clip);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::red);
            painter.drawRect(QRectF(0, 0, 200, 200));
        }
        const QByteArray difference = Helper::compare(image, { { 100, 100, 1, 0.5, 0.5 }, { 10, 10, 1, 1, 1 } });
        QVERIFY2(difference.isEmpty(), difference.constData());
    }
}

void PageDrawingTest::vectorDeviceKeepsWidth()
{
    // A picture keeps the lines and the areas as they are, it can be drawn in any size later. In the scale 100 the width 0.02 is two pixels; widened
    // to the minimal width of the picture 0.1 it would be ten pixels.
    QVERIFY(!PDFPainterHelper::isPixelDevice(nullptr));
    QPicture picture;
    QVERIFY(!PDFPainterHelper::isPixelDevice(&picture));
    {
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath line;
        line.moveTo(0.2, 0.5);
        line.lineTo(1.8, 0.5);
        QPen pen(Qt::black, 0.02);
        pen.setCapStyle(Qt::FlatCap);
        PDFPainterHelper::drawPath(&painter, line, pen, Qt::NoBrush, false, 0.0);
        QPainterPath area;
        area.addRect(QRectF(0.2, 1.0, 1.6, 0.02));
        PDFPainterHelper::drawPath(&painter, area, Qt::NoPen, Qt::black, false, 0.0);
    }

    QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
    QVERIFY(PDFPainterHelper::isPixelDevice(&image));
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.scale(100, 100);
        painter.drawPicture(0, 0, picture);
    }
    // Two shapes 160 x 2
    const double ink = Helper::getInk(image, image.rect());
    QVERIFY2(std::abs(ink - 640.0) <= 10.0, qPrintable(QString::number(ink)));
}

void PageDrawingTest::penWidth_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<double>("width");
    QTest::addColumn<double>("minorAxis");
    QTest::addColumn<double>("majorAxis");

    // Axes of the pen in pixels: those of the ellipse, to which the matrix maps the circle of the line width; an axis shorter than
    // 0.1 is 0.1 long, those of the line width 0 are 1. A rotation does not change them.
    const QTransform rotation = QTransform().rotate(30.0);
    QTest::newRow("wide") << QTransform::fromScale(2, 2) << 3.0 << 6.0 << 6.0;
    QTest::newRow("thin") << QTransform::fromScale(2, 2) << 0.01 << 0.1 << 0.1;
    QTest::newRow("zero") << QTransform::fromScale(5, 5) << 0.0 << 1.0 << 1.0;
    // The scale is so small, that the matrix has no inverse for QTransform
    QTest::newRow("tiny scale") << QTransform::fromScale(1e-7, 1e-7) << 2.0 << 0.1 << 0.1;
    QTest::newRow("zero, two scales") << QTransform::fromScale(5, 50) << 0.0 << 1.0 << 1.0;
    QTest::newRow("exactly the minimal width") << QTransform::fromScale(0.5, 0.5) << 0.2 << 0.1 << 0.1;
    QTest::newRow("two scales") << QTransform::fromScale(2, 5) << 1.0 << 2.0 << 5.0;
    QTest::newRow("one thin axis") << QTransform::fromScale(0.01, 5) << 2.0 << 0.1 << 10.0;
    QTest::newRow("one thin axis, rotated") << rotation * QTransform::fromScale(0.01, 5) * rotation << 2.0 << 0.1 << 10.0;
    QTest::newRow("one thin axis, mirrored") << rotation * QTransform::fromScale(0.01, -5) * rotation << 2.0 << 0.1 << 10.0;
    QTest::newRow("both axes thin") << rotation * QTransform::fromScale(0.01, 0.02) << 2.0 << 0.1 << 0.1;
}

void PageDrawingTest::penWidth()
{
    QFETCH(QTransform, matrix);
    QFETCH(double, width);
    QFETCH(double, minorAxis);
    QFETCH(double, majorAxis);

    QPainterPath path;
    path.moveTo(1, 2);
    path.lineTo(30, 40);
    path.cubicTo(50, 60, 70, 60, 80, 10);
    const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(matrix).getStroke(path, QPen(Qt::black, width));

    // The lengths of the axes: the radius of the pen mapped in all directions
    double shortest = 1e9;
    double longest = 0.0;
    for (int i = 0; i < 3600; ++i)
    {
        const double angle = qDegreesToRadians(0.1 * i);
        const QPointF point = stroke.matrix.map(QPointF(std::cos(angle), std::sin(angle)) * stroke.pen.widthF()) - stroke.matrix.map(QPointF(0, 0));
        const double length = std::hypot(point.x(), point.y());
        shortest = qMin(shortest, length);
        longest = qMax(longest, length);
    }
    QVERIFY2(std::abs(shortest - minorAxis) < 1e-3 * minorAxis, qPrintable(QString::number(shortest)));
    QVERIFY2(std::abs(longest - majorAxis) < 1e-3 * majorAxis, qPrintable(QString::number(longest)));

    // The center line stays in its place in the device
    const QPainterPath expected = matrix.map(path);
    const QPainterPath actual = stroke.matrix.map(stroke.path);
    QCOMPARE(actual.elementCount(), expected.elementCount());
    for (int i = 0; i < expected.elementCount(); ++i)
    {
        QVERIFY(std::abs(actual.elementAt(i).x - expected.elementAt(i).x) < 1e-6);
        QVERIFY(std::abs(actual.elementAt(i).y - expected.elementAt(i).y) < 1e-6);
    }
}

void PageDrawingTest::dashes_data()
{
    QTest::addColumn<QList<qreal>>("pattern");
    QTest::addColumn<double>("phase");
    QTest::addColumn<bool>("isClosed");
    QTest::addColumn<QList<double>>("expected");

    // The dashes (begin, end) as distances along the line of the length 100, by hand from 8.4.3.6 and its Table 55. The closed
    // line is a square of the side 25.
    QTest::newRow("[30 20] 0") << QList<qreal>{ 30, 20 } << 0.0 << false << QList<double>{ 0, 30, 50, 80 };
    QTest::newRow("[30 20] 40") << QList<qreal>{ 30, 20 } << 40.0 << false << QList<double>{ 10, 40, 60, 90 };
    QTest::newRow("[30 20] -10") << QList<qreal>{ 30, 20 } << -10.0 << false << QList<double>{ 10, 40, 60, 90 };
    QTest::newRow("[30 20] 1010") << QList<qreal>{ 30, 20 } << 1010.0 << false << QList<double>{ 0, 20, 40, 70, 90, 100 };
    QTest::newRow("[30 50] 30") << QList<qreal>{ 30, 50 } << 30.0 << false << QList<double>{ 50, 80 };
    QTest::newRow("[200 1] 0") << QList<qreal>{ 200, 1 } << 0.0 << false << QList<double>{ 0, 100 };
    QTest::newRow("[1 200] 50") << QList<qreal>{ 1, 200 } << 50.0 << false << QList<double>{ };
    QTest::newRow("[0 30] 0") << QList<qreal>{ 0, 30 } << 0.0 << false << QList<double>{ 0, 0, 30, 30, 60, 60, 90, 90 };
    QTest::newRow("[0 30] 10") << QList<qreal>{ 0, 30 } << 10.0 << false << QList<double>{ 20, 20, 50, 50, 80, 80 };
    QTest::newRow("closed [30 20] 0") << QList<qreal>{ 30, 20 } << 0.0 << true << QList<double>{ 50, 80, 0, 30 };
    // The last dash 90 - 100 continues by the first one 0 - 20
    QTest::newRow("closed [30 20] 10") << QList<qreal>{ 30, 20 } << 10.0 << true << QList<double>{ 40, 70, 90, 120 };
}

void PageDrawingTest::dashes()
{
    QFETCH(QList<qreal>, pattern);
    QFETCH(double, phase);
    QFETCH(bool, isClosed);
    QFETCH(QList<double>, expected);

    QPainterPath path;
    path.moveTo(10, 10);
    if (isClosed)
    {
        path.lineTo(35, 10);
        path.lineTo(35, 35);
        path.lineTo(10, 35);
        path.closeSubpath();
    }
    else
    {
        path.lineTo(110, 10);
    }

    // The width of the line is 2, a pen has its pattern in units of the width; and the width 0, whose unit is that of the user space
    for (const double width : { 2.0, 0.0 })
    {
        QPen pen(Qt::black, width);
        PDFLineDashPattern dashPattern(std::vector<PDFReal>(pattern.cbegin(), pattern.cend()), phase);
        dashPattern.fix();
        pen.setDashPattern(dashPattern.createForQPen(width));
        pen.setDashOffset(dashPattern.createOffsetForQPen(width));

        const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(QTransform::fromScale(3, 3)).getStroke(path, pen);
        QCOMPARE(stroke.pen.style(), Qt::SolidLine);

        QList<double> dashes;
        for (const QPolygonF& polygon : stroke.path.toSubpathPolygons())
        {
            // Distance of the first point along the line
            auto getDistance = [isClosed](const QPointF& point)
            {
                if (!isClosed || std::abs(point.y() - 10) < 0.05)
                {
                    return point.x() - 10;
                }
                if (std::abs(point.x() - 35) < 0.05)
                {
                    return 25 + point.y() - 10;
                }
                if (std::abs(point.y() - 35) < 0.05)
                {
                    return 50 + 35 - point.x();
                }
                return 75 + 35 - point.y();
            };
            double length = 0.0;
            for (int i = 0; i + 1 < polygon.size(); ++i)
            {
                length += QLineF(polygon[i], polygon[i + 1]).length();
            }
            dashes << getDistance(polygon.front()) << getDistance(polygon.front()) + length;
        }

        QCOMPARE(dashes.size(), expected.size());
        for (int i = 0; i < dashes.size(); ++i)
        {
            // A dash of zero length is replaced by a dash of one hundredth of the width
            QVERIFY2(std::abs(dashes[i] - expected[i]) < 0.03, qPrintable(QString("%1: %2").arg(i).arg(dashes[i])));
        }
    }
}

void PageDrawingTest::dashesOnCurve()
{
    // The lengths of the dashes are measured along the curve in the user space: a half of a circle with the radius 100 has the length 314.16, so the
    // pattern [10 10] has 16 dashes, and each of them is an arc of 10 units, whatever the scale of the device is. (The Bezier curves of
    // a circle have an error under 0.03 %.)
    QPainterPath path;
    path.moveTo(100, 0);
    path.arcTo(QRectF(-100, -100, 200, 200), 0, 180);
    QVERIFY(path.elementAt(1).isCurveTo());

    for (const double scale : { 0.5, 1.0, 7.0 })
    {
        QPen pen(Qt::black, 2.0);
        pen.setDashPattern({ 5, 5 });
        const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(QTransform::fromScale(scale, scale)).getStroke(path, pen);
        const QList<QPolygonF> dashes = stroke.path.toSubpathPolygons();
        QCOMPARE(int(dashes.size()), 16);
        for (int i = 0; i < 15; ++i)
        {
            // Angles of the ends of the dash in the units of the length of the arc
            const double begin = 100.0 * std::atan2(-dashes[i].front().y(), dashes[i].front().x());
            const double end = 100.0 * std::atan2(-dashes[i].back().y(), dashes[i].back().x());
            QVERIFY2(std::abs(begin - 20.0 * i) < 0.5 && std::abs(end - 20.0 * i - 10.0) < 0.5, qPrintable(QString("%1: %2 - %3").arg(i).arg(begin).arg(end)));
        }
    }
}

void PageDrawingTest::dashCountIsLimited()
{
    // The limit of 100000 dashes is one for the whole path: each of the lines below has 50000 items of the pattern, so two of them are dashed and three
    // of them are solid
    for (const int lineCount : { 2, 3 })
    {
        QPainterPath path;
        for (int i = 0; i < lineCount; ++i)
        {
            path.moveTo(0, 10 * i);
            path.lineTo(499.9, 10 * i);
        }
        QPen pen(Qt::black, 1.0);
        pen.setDashPattern({ 0.01, 0.01 });
        const PDFDeviceGeometry::Stroke stroke = PDFDeviceGeometry(QTransform()).getStroke(path, pen);
        if (lineCount == 2)
        {
            QVERIFY2(std::abs(stroke.path.elementCount() - 100000) < 100, qPrintable(QString::number(stroke.path.elementCount())));
        }
        else
        {
            QCOMPARE(stroke.path, path);
        }
        QCOMPARE(stroke.pen.style(), Qt::SolidLine);
    }
}

void PageDrawingTest::thinAreas_data()
{
    QTest::addColumn<QByteArray>("rectangles");
    QTest::addColumn<bool>("isWinding");
    QTest::addColumn<double>("scale");
    QTest::addColumn<int>("thickCount");
    QTest::addColumn<QRectF>("thinRect");

    // Rectangles "x y w h", the number of those left in the path, and the bounding rectangle of the widened ones, everything in the user
    // space: the minimal width is 0.1 / scale, for a rectangle without an area 0.25 / scale, the center stays
    QTest::newRow("wide") << QByteArray("0 0 10 10") << true << 1.0 << 1 << QRectF();
    QTest::newRow("a little over the minimal width") << QByteArray("0 0 10 0.051") << true << 2.0 << 1 << QRectF();
    QTest::newRow("thin") << QByteArray("0 0 10 0.02") << true << 2.0 << 0 << QRectF(0, -0.015, 10, 0.05);
    QTest::newRow("thin in both directions") << QByteArray("0 0 0.02 0.01") << true << 2.0 << 0 << QRectF(-0.015, -0.02, 0.05, 0.05);
    QTest::newRow("without an area beside a wide one") << QByteArray("0 0 10 10 0 20 10 0") << false << 1.0 << 1 << QRectF(0, 19.875, 10, 0.25);
    QTest::newRow("hole of the even-odd rule") << QByteArray("0 0 10 10 2 5 5 0.02") << false << 1.0 << 2 << QRectF();
    QTest::newRow("inside of a hole") << QByteArray("0 0 10 10 2 2 6 6 3 5 4 0.02") << false << 1.0 << 2 << QRectF(3, 4.96, 4, 0.1);
    QTest::newRow("inside, nonzero rule") << QByteArray("0 0 10 10 2 5 5 0.02") << true << 1.0 << 2 << QRectF();
}

void PageDrawingTest::thinAreas()
{
    QFETCH(QByteArray, rectangles);
    QFETCH(bool, isWinding);
    QFETCH(double, scale);
    QFETCH(int, thickCount);
    QFETCH(QRectF, thinRect);

    QPainterPath path;
    path.setFillRule(isWinding ? Qt::WindingFill : Qt::OddEvenFill);
    const QList<QByteArray> numbers = rectangles.split(' ');
    for (int i = 0; i + 3 < numbers.size(); i += 4)
    {
        const QPointF corner(numbers[i].toDouble(), numbers[i + 1].toDouble());
        const QSizeF size(numbers[i + 2].toDouble(), numbers[i + 3].toDouble());
        path.moveTo(corner);
        path.lineTo(corner + QPointF(size.width(), 0));
        path.lineTo(corner + QPointF(size.width(), size.height()));
        path.lineTo(corner + QPointF(0, size.height()));
        path.closeSubpath();
    }

    // The result is the same under a rotation (the matrix has only one scale)
    for (const double angle : { 0.0, 33.0 })
    {
        const QTransform matrix = QTransform().rotate(angle) * QTransform::fromScale(scale, scale);
        const PDFDeviceGeometry geometry(matrix);
        const PDFDeviceGeometry::Fill fill = geometry.getFill(path);
        QCOMPARE(int(fill.path.toSubpathPolygons().size()), thickCount);
        QCOMPARE(fill.path.fillRule(), path.fillRule());

        const QRectF rect = fill.thinPath.boundingRect();
        QVERIFY2(std::abs(rect.left() - thinRect.left()) < 1e-6 && std::abs(rect.top() - thinRect.top()) < 1e-6 && std::abs(rect.right() - thinRect.right()) < 1e-6 && std::abs(rect.bottom() - thinRect.bottom()) < 1e-6,
                 qPrintable(QString("%1 %2 %3 %4").arg(rect.left()).arg(rect.top()).arg(rect.width()).arg(rect.height())));

        // The known width of the subpaths leads to the same result
        const PDFReal minimumWidth = PDFDeviceGeometry::getMinimumSubpathWidth(path, QTransform()) * geometry.getMinimumScale();
        QCOMPARE(geometry.getFill(path, minimumWidth).thinPath.isEmpty(), fill.thinPath.isEmpty());
    }
}

QTEST_MAIN(PageDrawingTest)

#include "tst_pagedrawingtest.moc"
