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

// The default color spaces (ISO 32000-2, 8.6.5.6): each content uses those of its own resources. Each page has squares painted by the
// device color spaces in a content of one kind. The default color spaces of the test change the colors by a simple rule, so the
// expected color of each square is known. It is painted on another page without any default color space, and both pages are drawn the
// same way, by the normal view and by the new renderer. The colors in the recorded scene are compared too, so also what the new renderer
// does not draw yet is tested.

#include "rastertestdrawer.h"
#include "rastertestpages.h"

#include "pdfcms.h"
#include "pdfdecodedimage.h"
#include "pdfdocument.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpagecontentprocessor.h"
#include "pdfrasterscenerecorder.h"

#include <QTest>

#include <map>
#include <vector>

using namespace pdf;
using namespace pdftest;

class DefaultColorSpacesTest : public QObject
{
    Q_OBJECT

private slots:
    void contents_data();
    void contents();
    void repeatedContents();
    void namesInResources_data();
    void namesInResources();
    void invalidNamesInResources_data();
    void invalidNamesInResources();
    void reservedNamesInResources();
    void invalidDefaultColorSpaces_data();
    void invalidDefaultColorSpaces();

private:
    /// Whose default color spaces are used
    enum class Owner
    {
        Device,     ///< None, the device color spaces themselves
        Page,
        Form
    };

    using Color = std::vector<double>;

    /// The place, where the content with the squares is
    enum class Place
    {
        Form,
        Cell,
        Glyph,          ///< Of a Type 3 font with d0
        UncoloredGlyph, ///< With d1, its color operators are ignored
        SoftMask
    };

    /// Colors of the squares of a page, as the operator g, rg or k
    using Squares = std::map<int, QByteArray>;

    /// The /ColorSpace dictionary with all three default color spaces
    static QByteArray addDefaultColorSpaces(RasterTestPage& page, Owner owner);

    /// The color in the device color space (by the number of the components) after the change by the default color space of the owner
    static Color getColor(Owner owner, const Color& color);

    /// The operator, which paints the color in a device color space
    static QByteArray getOperator(const Color& color);

    static QPointF getCorner(int square) { return QPointF(10.0 * (square % 20), 20.0 * (square / 20)); }
    static QByteArray fillSquare(int square) { return RasterTestPage::rect(QRectF(getCorner(square), QSizeF(10, 10))) + "f "; }
    static QByteArray strokeSquare(int square);

    /// All ways, by which a color is set in the device color spaces, each paints one square
    /// \param isImage Paint also inline images
    static QByteArray createSquares(int firstSquare, Owner owner, bool isImage, Squares* squares);

    /// Paints the content (it is in the space of the page) at the place
    /// \param resources /Resources of the content, empty = none
    static QByteArray usePlace(RasterTestPage& page, Place place, const QByteArray& content, const QByteArray& resources);

    /// The page, where the colors are set without default color spaces
    static PDFDocument createExpectedPage(const Squares& squares, Place place);

    /// Draws the page in all ways and compares the squares
    static void compareSquares(const PDFDocument& document, const Squares& squares, Place place);

    /// Compares the colors of the squares in the recorded scene
    static void compareScene(const PDFDocument& document, const Squares& squares);
};

/// Remembers the color spaces of the painted paths
class ColorSpaceProcessor : public PDFPageContentProcessor
{
public:
    using PDFPageContentProcessor::PDFPageContentProcessor;
    using PDFPageContentProcessor::getRenderErrors;

    std::vector<PDFColorSpacePointer> colorSpaces;
    std::vector<PDFColor> colors;

protected:
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override
    {
        Q_UNUSED(path);
        Q_UNUSED(stroke);
        Q_UNUSED(fill);
        Q_UNUSED(text);
        Q_UNUSED(fillRule);
        colorSpaces.push_back(getGraphicState()->getFillColorSpacePointer());
        colors.push_back(getGraphicState()->getFillColorOriginal());
    }
};

QByteArray DefaultColorSpacesTest::addDefaultColorSpaces(RasterTestPage& page, Owner owner)
{
    // The alternate space of each one is the device space, which it replaces: it is the device space itself there
    const bool isPage = owner == Owner::Page;
    auto addFunction = [&page](int count, const QByteArray& program)
    {
        const QByteArray range = QByteArray("0 1 ").repeated(count);
        return page.addStream("/FunctionType 4 /Domain [" + range + "] /Range [" + range + "]", program);
    };
    const QByteArray gray = RasterTestPage::createSeparation("InkG", "/DeviceGray", { isPage ? 1.0 : 0.5 }, { isPage ? 0.0 : 1.0 });
    const QByteArray rgb = "[/DeviceN [/InkR /InkS /InkT] /DeviceRGB " + addFunction(3, isPage ? "{ 3 -1 roll }" : "{ 3 1 roll }") + "]";
    const QByteArray cmyk = "[/DeviceN [/InkC /InkM /InkY /InkK] /DeviceCMYK " + addFunction(4, isPage ? "{ exch 4 1 roll }" : "{ 4 -1 roll exch }") + "]";
    return "/DefaultGray " + gray + " /DefaultRGB " + rgb + " /DefaultCMYK " + cmyk;
}

DefaultColorSpacesTest::Color DefaultColorSpacesTest::getColor(Owner owner, const Color& color)
{
    if (owner == Owner::Device)
    {
        return color;
    }

    // The same as the functions of addDefaultColorSpaces
    const bool isPage = owner == Owner::Page;
    switch (color.size())
    {
        case 1:
            return { isPage ? 1.0 - color[0] : 0.5 + 0.5 * color[0] };
        case 3:
            return isPage ? Color{ color[1], color[2], color[0] } : Color{ color[2], color[0], color[1] };
        default:
            return isPage ? Color{ color[2], color[0], color[1], color[3] } : Color{ color[1], color[2], color[0], color[3] };
    }
}

QByteArray DefaultColorSpacesTest::getOperator(const Color& color)
{
    return RasterTestPage::numbers(color) + (color.size() == 1 ? " g " : color.size() == 3 ? " rg " : " k ");
}

QByteArray DefaultColorSpacesTest::strokeSquare(int square)
{
    const QPointF corner = getCorner(square);
    return "10 w " + RasterTestPage::numbers({ corner.x(), corner.y() + 5.0 }) + " m " + RasterTestPage::numbers({ corner.x() + 10.0, corner.y() + 5.0 }) + " l S ";
}

QByteArray DefaultColorSpacesTest::createSquares(int firstSquare, Owner owner, bool isImage, Squares* squares)
{
    struct Space
    {
        QByteArray name;
        QByteArray shortName;
        QByteArray fillOperator;
        QByteArray strokeOperator;
        Color color;
        Color initialColor;     // 8.6.4.2 - 8.6.4.4
        QByteArray sample;
        Color sampleColor;
    };
    const std::vector<Space> spaces = {
        { "/DeviceGray", "/G", " g ", " G ", { 0.25 }, { 0 }, QByteArray(1, '\0'), { 0 } },
        { "/DeviceRGB", "/RGB", " rg ", " RG ", { 1, 0.5, 0 }, { 0, 0, 0 }, QByteArray("\xFF\0\0", 3), { 1, 0, 0 } },
        { "/DeviceCMYK", "/CMYK", " k ", " K ", { 0.5, 1, 0, 0 }, { 0, 0, 0, 1 }, QByteArray("\xFF\0\0\0", 4), { 1, 0, 0, 0 } }
    };

    QByteArray content;
    int square = firstSquare;
    auto addSquare = [&](const QByteArray& setColor, bool isStroke, const Color& color)
    {
        content += setColor + (isStroke ? strokeSquare(square) : fillSquare(square));
        (*squares)[square++] = getOperator(getColor(owner, color));
    };
    for (const Space& space : spaces)
    {
        const QByteArray color = RasterTestPage::numbers(space.color);
        // Another color is before the operator cs, so the square does not have it from the operator before
        addSquare(color + space.fillOperator, false, space.color);
        addSquare(color + space.strokeOperator, true, space.color);
        addSquare(space.name + " cs ", false, space.initialColor);
        addSquare(space.name + " CS ", true, space.initialColor);
        addSquare(color + " sc ", false, space.color);
        addSquare(color + " SCN ", true, space.color);
        if (isImage)
        {
            const QPointF corner = getCorner(square);
            content += "q " + RasterTestPage::concat(QTransform(10, 0, 0, 10, corner.x(), corner.y())) + "BI /W 1 /H 1 /BPC 8 /CS " + space.shortName + " ID " + space.sample + " EI Q ";
            (*squares)[square++] = getOperator(getColor(owner, space.sampleColor));
        }
    }
    return content;
}

QByteArray DefaultColorSpacesTest::usePlace(RasterTestPage& page, Place place, const QByteArray& content, const QByteArray& resources)
{
    const QByteArray box = " /BBox [0 0 200 200] ";
    const QByteArray entry = resources.isEmpty() ? QByteArray() : " /Resources " + resources;
    switch (place)
    {
        case Place::Form:
            return page.addResource("XObject", page.addStream("/Subtype /Form" + box + entry, content)) + " Do ";

        case Place::Cell:
            return "q /Pattern cs " + page.addResource("Pattern", page.addStream("/PatternType 1 /PaintType 1 /TilingType 1 /XStep 200 /YStep 200" + box + entry, content)) + " scn 0 0 200 200 re f Q ";

        case Place::Glyph:
        case Place::UncoloredGlyph:
        {
            const QByteArray glyph = page.addStream(QByteArray(), (place == Place::Glyph ? "200 0 d0 " : "200 0 0 0 200 200 d1 ") + content);
            const QByteArray font = "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 200 200] /FontMatrix [1 0 0 1 0 0] /CharProcs << /A " + glyph +
                                    " >> /Encoding << /Differences [65 /A] >> /FirstChar 65 /LastChar 65 /Widths [200]" + entry + " >>";
            return "BT " + page.addResource("Font", page.addObject(font)) + " 1 Tf (A) Tj ET ";
        }

        case Place::SoftMask:
        {
            const QByteArray form = page.addStream("/Subtype /Form /Group << /S /Transparency /I true >>" + box + entry, content);
            return "q " + page.addMaskState("<< /S /Luminosity /G " + form + " >>") + " gs 0 0 200 200 re f Q ";
        }
    }
    return QByteArray();
}

PDFDocument DefaultColorSpacesTest::createExpectedPage(const Squares& squares, Place place)
{
    // A soft mask is a mask here too: its squares are between those of the page
    RasterTestPage page;
    QByteArray before;
    QByteArray inside;
    QByteArray after;
    for (const auto& [square, color] : squares)
    {
        (square == 0 ? before : square < 40 ? inside : after) += color + fillSquare(square);
    }
    page.add(before + (place == Place::SoftMask ? squares.at(0) + usePlace(page, place, inside, "<< >>") : inside) + after);
    return page.build();
}

void DefaultColorSpacesTest::contents_data()
{
    QTest::addColumn<int>("place");
    QTest::addColumn<bool>("isPageDefault");
    QTest::addColumn<QByteArray>("outerResources");     // Of a form, in which the content is used; empty = on the page
    QTest::addColumn<QByteArray>("resources");          // FORM = the default color spaces of the form
    QTest::addColumn<int>("owner");
    QTest::addColumn<int>("grayOwner");
    QTest::addColumn<bool>("isImage");                  // Also inline images

    const std::vector<std::pair<const char*, Place>> places = { { "form", Place::Form }, { "cell", Place::Cell }, { "glyph d0", Place::Glyph }, { "glyph d1", Place::UncoloredGlyph }, { "soft mask", Place::SoftMask } };
    const QByteArray form = "<< /ColorSpace << FORM >> >>";
    const QByteArray grayOnly = "<< /ColorSpace << GRAY >> >>";
    const QByteArray otherSpace = "<< /ColorSpace << /Other /DeviceRGB >> >>";
    for (const auto& [name, place] : places)
    {
        auto addRow = [&](const char* text, bool isPageDefault, const QByteArray& outerResources, const QByteArray& resources, Owner owner, Owner grayOwner)
        {
            QTest::addRow("%s: %s", name, text) << int(place) << isPageDefault << outerResources << resources << int(owner) << int(grayOwner) << false;
            QTest::addRow("%s with images: %s", name, text) << int(place) << isPageDefault << outerResources << resources << int(owner) << int(grayOwner) << true;
        };
        addRow("page and content", true, QByteArray(), form, Owner::Form, Owner::Form);
        addRow("content only", false, QByteArray(), form, Owner::Form, Owner::Form);
        addRow("nothing", false, QByteArray(), "<< >>", Owner::Device, Owner::Device);
        // 7.8.3: the names of the page are not valid in a content with its own resources
        addRow("page, content without color spaces", true, QByteArray(), "<< >>", Owner::Device, Owner::Device);
        addRow("page, content with another color space", true, QByteArray(), otherSpace, Owner::Device, Owner::Device);
        addRow("page, content with one default", true, QByteArray(), grayOnly, Owner::Device, Owner::Form);
        addRow("page, content without resources", true, QByteArray(), QByteArray(), Owner::Page, Owner::Page);
        // Inside of a form
        addRow("form, content without resources", true, form, QByteArray(), Owner::Form, Owner::Form);
        addRow("form, content without color spaces", true, form, "<< >>", Owner::Device, Owner::Device);
        addRow("form without color spaces, content", true, "<< >>", form, Owner::Form, Owner::Form);
        // NOTES.txt 7.8.3: what the form does not define is found in the page
        addRow("form with another color space, content without resources", true, otherSpace, QByteArray(), Owner::Page, Owner::Page);
        addRow("form with one default, content without resources", true, grayOnly, QByteArray(), Owner::Page, Owner::Form);
    }
}

void DefaultColorSpacesTest::contents()
{
    QFETCH(int, place);
    QFETCH(bool, isPageDefault);
    QFETCH(QByteArray, outerResources);
    QFETCH(QByteArray, resources);
    QFETCH(int, owner);
    QFETCH(int, grayOwner);
    QFETCH(bool, isImage);
    const Place contentPlace = Place(place);
    const Owner pageOwner = isPageDefault ? Owner::Page : Owner::Device;

    RasterTestPage page;
    if (isPageDefault)
    {
        const QByteArray spaces = addDefaultColorSpaces(page, Owner::Page);
        const qsizetype rgb = spaces.indexOf("/DefaultRGB ");
        const qsizetype cmyk = spaces.indexOf("/DefaultCMYK ");
        page.setResource("ColorSpace", "DefaultGray", spaces.first(rgb).mid(13));
        page.setResource("ColorSpace", "DefaultRGB", spaces.first(cmyk).mid(rgb + 12));
        page.setResource("ColorSpace", "DefaultCMYK", spaces.mid(cmyk + 13));
    }
    const QByteArray formSpaces = addDefaultColorSpaces(page, Owner::Form);
    const QByteArray formGray = formSpaces.first(formSpaces.indexOf("/DefaultRGB "));
    for (QByteArray* text : { &outerResources, &resources })
    {
        text->replace("FORM", formSpaces).replace("GRAY", formGray);
    }

    // The color set before the content keeps the space, by which it was set
    const Color before = { 0.25 };
    Squares squares;
    squares[0] = getOperator(getColor(pageOwner, before));
    const QByteArray beginning = "0.25 g 0.25 G ";

    const bool isUncolored = contentPlace == Place::UncoloredGlyph;
    QByteArray content = fillSquare(1) + strokeSquare(2);
    // The initial color of a cell is black in DeviceGray of the cell (8.6.4.2, 11.6.7)
    const Color initial = contentPlace == Place::Cell ? getColor(Owner(grayOwner), { 0 }) : getColor(pageOwner, before);
    squares[1] = squares[2] = getOperator(initial);

    Squares all;
    Squares grays;
    content += createSquares(3, Owner(owner), isImage && !isUncolored, &all);
    createSquares(3, Owner(grayOwner), isImage && !isUncolored, &grays);
    // The first 7 squares (6 without the image) are of DeviceGray
    const int grayEnd = 3 + (isImage && !isUncolored ? 7 : 6);
    for (const auto& [square, color] : all)
    {
        squares[square] = isUncolored ? getOperator(initial) : square < grayEnd ? grays.at(square) : color;
    }
    QVERIFY(squares.rbegin()->first < 40);

    // The end of the content restores the spaces of the page
    QByteArray use = usePlace(page, contentPlace, content, resources);
    if (!outerResources.isEmpty())
    {
        // The name of the content has to be in the resources of the form
        const std::vector<std::pair<QByteArray, QByteArray>> categories = { { "Form", "XObject" }, { "Cell", "Pattern" }, { "Glyph", "Font" }, { "UncoloredGlyph", "Font" }, { "SoftMask", "ExtGState" } };
        const QByteArray category = categories.at(size_t(place)).second;
        const qsizetype start = use.indexOf("/R");
        const QByteArray name = use.mid(start + 1, use.indexOf(' ', start) - start - 1);
        const int number = page.addObject("null").split(' ').front().toInt() - 1;
        outerResources.chop(2);
        outerResources += "/" + category + " << /" + name + " " + QByteArray::number(number) + " 0 R >> >>";
        // DeviceGray after the content: again of the form
        use = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 200 200] /Resources " + outerResources, use + "0.25 g " + fillSquare(80))) + " Do ";
        const Owner outerOwner = outerResources.contains("/DefaultGray") ? Owner::Form : Owner::Device;
        squares[80] = getOperator(getColor(outerOwner, before));
    }
    // The initial color of the page is black in its DeviceGray (8.6.4.2)
    squares[81] = squares[82] = getOperator(getColor(pageOwner, { 0 }));
    page.add(fillSquare(81) + strokeSquare(82) + beginning + fillSquare(0) + use + fillSquare(40) + strokeSquare(41) + createSquares(42, pageOwner, isImage, &squares));
    squares[40] = squares[41] = squares[0];
    const PDFDocument document = page.build();
    compareSquares(document, squares, contentPlace);
    if (!QTest::currentTestFailed())
    {
        compareScene(document, squares);
    }
}

void DefaultColorSpacesTest::compareSquares(const PDFDocument& document, const Squares& squares, Place place)
{
    const PDFDocument expectedDocument = createExpectedPage(squares, place);
    const RasterTestDrawOptions options;
    RasterTestDrawer::Drawers drawers;
    if (place != Place::SoftMask)
    {
        // The normal view has no soft masks
        drawers = RasterTestDrawer::createNormalDrawers();
    }
    drawers.push_back(std::make_unique<RasterTestTileDrawer>(RasterTestImage::Kind::Paper));

    for (const auto& drawer : drawers)
    {
        const RasterTestImage image = drawer->draw(document, 0, options);
        const RasterTestImage expected = drawer->draw(expectedDocument, 0, options);
        QVERIFY(image.isValid() && expected.isValid());
        const QStringList errors = place == Place::UncoloredGlyph ? QStringList("Color operators are not allowed in a glyph of a Type 3 font, which begins with d1.") : QStringList();
        QVERIFY2(image.errors == errors && expected.errors.isEmpty(), qPrintable(drawer->getName() + ": " + image.errors.join("; ") + expected.errors.join("; ")));
        for (const auto& [square, color] : squares)
        {
            const QPointF corner = getCorner(square);
            const int x = int(corner.x()) + 5;
            const int y = image.height - 1 - (int(corner.y()) + 5);
            for (qsizetype channel = 0; channel < image.channels.size(); ++channel)
            {
                const float value = image.getValue(x, y, channel);
                const float expectedValue = expected.getValue(x, y, channel);
                QVERIFY2(std::abs(value - expectedValue) < 1.5f / 255.0f, qPrintable(QString("%1, square %2 (%3), channel %4: %5, expected %6").arg(drawer->getName()).arg(square)
                                                                                     .arg(QString::fromLatin1(color)).arg(channel).arg(value).arg(expectedValue)));
            }
        }
    }
}

void DefaultColorSpacesTest::compareScene(const PDFDocument& document, const Squares& squares)
{
    PDFFontCache fontCache(256, 256);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    const PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    const PDFRasterScenePointer scene = PDFRasterSceneRecorder::record(document.getCatalog()->getPage(0), &document, &fontCache, &iccProfileCache, &cms, &activity, nullptr, nullptr);
    QVERIFY(scene);

    // The squares are in the space of the page in all contents
    std::map<int, QColor> colors;
    for (const PDFRasterItem& item : scene->items)
    {
        PDFColorSpacePointer colorSpace;
        PDFColor color;
        QRectF box;
        if (item.type == PDFRasterItem::Type::Path)
        {
            const PDFRasterPaint& paint = item.fill.type == PDFRasterPaint::Type::Color ? item.fill : item.strokePaint;
            colorSpace = paint.colorSpace;
            for (size_t i = 0; i < paint.color.size(); ++i)
            {
                color.push_back(paint.color[i]);
            }
            box = item.matrix.mapRect(item.path->bounds);
        }
        else if (item.type == PDFRasterItem::Type::Image)
        {
            const PDFDecodedImage& image = *scene->images.at(size_t(item.image));
            colorSpace = image.getColorSpace();
            for (const char sample : image.getImageData().getData().first(qsizetype(colorSpace->getColorComponentCount())))
            {
                color.push_back(static_cast<unsigned char>(sample) / 255.0f);
            }
            box = item.matrix.mapRect(QRectF(0, 0, 1, 1));
        }
        if (colorSpace && box.width() < 11.0)
        {
            const int square = int(box.center().x() / 10.0) + 20 * int(box.center().y() / 20.0);
            QVERIFY(!colors.count(square));
            colors[square] = colorSpace->getColor(color, &cms, RenderingIntent::Perceptual, &reporter);
        }
    }

    QCOMPARE(colors.size(), squares.size());
    for (const auto& [square, text] : squares)
    {
        PDFColor color;
        QByteArrayList numbers = text.simplified().split(' ');
        numbers.removeLast();
        for (const QByteArray& number : numbers)
        {
            color.push_back(number.toFloat());
        }
        const PDFColorSpacePointer colorSpace = PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document, nullptr, color.size() == 1 ? "DeviceGray" : color.size() == 3 ? "DeviceRGB" : "DeviceCMYK");
        const QColor expected = colorSpace->getColor(color, &cms, RenderingIntent::Perceptual, &reporter);
        QVERIFY2(colors.at(square).rgb() == expected.rgb(), qPrintable(QString("scene, square %1 (%2): %3, expected %4").arg(square).arg(QString::fromLatin1(text), colors.at(square).name(), expected.name())));
    }
}

void DefaultColorSpacesTest::repeatedContents()
{
    // A content without default color spaces has the same objects as the page, and the default ones are created once for one dictionary
    RasterTestPage page;
    const QByteArray spaces = addDefaultColorSpaces(page, Owner::Form);
    const QByteArray plain = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 9 9] /Resources << /ColorSpace << /Other /DeviceGray >> >>", "0 g 0 0 9 9 re f 0 0 0 rg 0 0 9 9 re f /DeviceRGB cs 0 0 9 9 re f"));
    const QByteArray other = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 9 9] /Resources << /ColorSpace << " + spaces + " >> >>", "0 g 0 0 9 9 re f 0 0 0 rg 0 0 9 9 re f /DeviceRGB cs 0 0 9 9 re f"));
    page.add("0 g 0 0 9 9 re f 0 0 0 rg 0 0 9 9 re f /DeviceRGB cs 0 0 9 9 re f " + plain + " Do " + other + " Do " + plain + " Do " + other + " Do 0 g 0 0 9 9 re f 0 0 0 rg 0 0 9 9 re f /DeviceRGB cs 0 0 9 9 re f");
    const PDFDocument document = page.build();

    PDFFontCache fontCache(256, 256);
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    PDFCMSGeneric cms;
    ColorSpaceProcessor processor(document.getCatalog()->getPage(0), &document, &fontCache, nullptr, &cms, &activity, QTransform(), PDFMeshQualitySettings());
    processor.processContents();
    QVERIFY(processor.getRenderErrors().isEmpty());
    QCOMPARE(processor.colorSpaces.size(), size_t(18));
    for (size_t i = 0; i < processor.colorSpaces.size(); ++i)
    {
        const size_t content = i / 3;
        const bool isOther = content == 2 || content == 4;
        const PDFColorSpacePointer& first = processor.colorSpaces[(isOther ? 6 : 0) + (i % 3 == 0 ? 0 : 1)];
        QCOMPARE(processor.colorSpaces[i].data(), first.data());
        // The values are not changed by the default color space
        QVERIFY(processor.colors[i] == (i % 3 == 0 ? PDFColor(0.0f) : PDFColor(0.0f, 0.0f, 0.0f)));
    }
    QVERIFY(processor.colorSpaces[0]->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceGray);
    QVERIFY(processor.colorSpaces[1]->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceRGB);
    QVERIFY(processor.colorSpaces[6]->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Separation);
    QVERIFY(processor.colorSpaces[7]->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceN);

    // The errors and the colors are the same in the next processing
    processor.colorSpaces.clear();
    processor.processContents();
    QVERIFY(processor.colorSpaces.size() == 18 && processor.colorSpaces[0] == processor.colorSpaces[3] && processor.colorSpaces[6] == processor.colorSpaces[12]);
}

void DefaultColorSpacesTest::namesInResources_data()
{
    QTest::addColumn<QByteArray>("object");
    QTest::newRow("name") << QByteArray("/SPACE");
    QTest::newRow("array") << QByteArray("[/SPACE]");
    QTest::newRow("array with a parameter") << QByteArray("[/SPACE null]");
    QTest::newRow("name of an array") << QByteArray("/OtherSPACE");
    QTest::newRow("array with a name") << QByteArray("[/OtherSPACE]");
}

void DefaultColorSpacesTest::namesInResources()
{
    // 8.6.3, 8.6.5.6: a color space of the resources, which only stands for a device color space, is replaced by the default color space of
    // the same resources as its name in the content: for the operators, uncolored patterns, images and shadings
    QFETCH(QByteArray, object);
    struct Space
    {
        QByteArray name;
        Color color;
        Color initialColor;         // 8.6.4.2 - 8.6.4.4
        QByteArray sample;
        Color sampleColor;
    };
    const std::vector<Space> spaces = { { "DeviceGray", { 0.25 }, { 0 }, QByteArray(1, '\xFF'), { 1 } },
                                        { "DeviceRGB", { 1, 0.5, 0 }, { 0, 0, 0 }, QByteArray("\xFF\0\0", 3), { 1, 0, 0 } },
                                        { "DeviceCMYK", { 0.5, 1, 0, 0 }, { 0, 0, 0, 1 }, QByteArray("\xFF\0\0\0", 4), { 1, 0, 0, 0 } } };
    // The patterns and the shadings are on another page, because they are not compared in the scene
    for (const int kind : { 0, 1, 2, 3 })
    {
        const Owner owner = kind & 1 ? Owner::Form : Owner::Device;
        const bool isPatternPage = kind & 2;
        RasterTestPage page;
        QByteArray colorSpaces = owner == Owner::Form ? addDefaultColorSpaces(page, owner) : QByteArray();
        QByteArray patterns;
        QByteArray shadings;
        QByteArray content;
        QByteArray patternContent;
        Squares squares;
        Squares patternSquares;
        int square = 0;
        for (const Space& space : spaces)
        {
            const QByteArray value = QByteArray(object).replace("SPACE", space.name);
            const QByteArray numbers = RasterTestPage::numbers(space.color);
            colorSpaces += " /Other" + space.name + " [/" + space.name + "] /N" + space.name + " " + value + " /P" + space.name + " [/Pattern " + value + "]";
            patterns += " /T" + space.name + " " + page.addStream("/PatternType 1 /PaintType 2 /TilingType 1 /BBox [0 0 200 200] /XStep 200 /YStep 200 /Resources << >>", "0 0 200 200 re f");
            shadings += " /S" + space.name + " << /ShadingType 2 /ColorSpace " + value + " /Coords [0 0 200 0] /Extend [true true] /Function " + RasterTestPage::createExponentialFunction(space.color, space.color) + " >>";
            const auto addSquare = [&](const QByteArray& setColor, bool isStroke, const Color& color)
            {
                content += setColor + (isStroke ? strokeSquare(square) : fillSquare(square));
                squares[square++] = getOperator(getColor(owner, color));
            };
            addSquare("1 0 1 rg /N" + space.name + " cs ", false, space.initialColor);
            addSquare(numbers + " sc ", false, space.color);
            addSquare("1 0 1 RG /N" + space.name + " CS ", true, space.initialColor);
            addSquare(numbers + " SCN ", true, space.color);
            const QPointF corner = getCorner(square);
            addSquare("q " + RasterTestPage::concat(QTransform(10, 0, 0, 10, corner.x(), corner.y())) + "BI /W 1 /H 1 /BPC 8 /CS /N" + space.name + " ID " + space.sample + " EI Q n ", false, space.sampleColor);
            // Only the image paints its square
            content.chop(fillSquare(square - 1).size());

            patternSquares[square] = getOperator(getColor(owner, space.color));
            patternContent += "/P" + space.name + " cs " + numbers + " /T" + space.name + " scn " + fillSquare(square++);
            patternSquares[square] = getOperator(getColor(owner, space.color));
            patternContent += "/P" + space.name + " CS " + numbers + " /T" + space.name + " SCN " + strokeSquare(square++);
            patternSquares[square] = getOperator(getColor(owner, space.color));
            patternContent += "q " + fillSquare(square++).replace("f ", "W n ") + "/S" + space.name + " sh Q ";
        }

        const QByteArray resources = "<< /ColorSpace <<" + colorSpaces + " >> /Pattern <<" + patterns + " >> /Shading <<" + shadings + " >> >>";
        page.add(usePlace(page, Place::Form, isPatternPage ? patternContent : content, resources));
        const PDFDocument document = page.build();
        compareSquares(document, isPatternPage ? patternSquares : squares, Place::Form);
        if (!isPatternPage && !QTest::currentTestFailed())
        {
            compareScene(document, squares);
        }
        if (QTest::currentTestFailed())
        {
            return;
        }
    }
}

void DefaultColorSpacesTest::invalidNamesInResources_data()
{
    QTest::addColumn<QByteArray>("object");
    QTest::newRow("no color spaces") << QByteArray();
    QTest::newRow("no such name") << QByteArray("/Missing");
    QTest::newRow("cycle") << QByteArray("/Other");
    QTest::newRow("cycle of arrays") << QByteArray("[/Other]");
    QTest::newRow("cycle under a pattern") << QByteArray("[/Pattern /Other]");
    QTest::newRow("empty array") << QByteArray("[]");
    QTest::newRow("array with a number") << QByteArray("[5]");
    QTest::newRow("array with numbers") << QByteArray("[5 /DeviceGray]");
    QTest::newRow("unknown family") << QByteArray("[/Strange /DeviceGray]");
    QTest::newRow("string") << QByteArray("(DeviceGray)");
    QTest::newRow("string with a name of the resources") << QByteArray("(Gray)");
    QTest::newRow("array with a string") << QByteArray("[(DeviceGray)]");
    QTest::newRow("pattern as a string") << QByteArray("[(Pattern) /DeviceGray]");
    QTest::newRow("number") << QByteArray("5");
}

void DefaultColorSpacesTest::invalidNamesInResources()
{
    // What is no color space is an error, the color before it stays
    QFETCH(QByteArray, object);
    RasterTestPage page;
    if (!object.isEmpty())
    {
        page.setResource("ColorSpace", "Name", object);
        page.setResource("ColorSpace", "Gray", "/DeviceGray");
        page.setResource("ColorSpace", "Other", "[/Name]");
    }
    page.add("1 0 0 rg /Name cs 0 0 9 9 re f");
    const PDFDocument document = page.build();
    PDFFontCache fontCache(256, 256);
    PDFCMSGeneric cms;
    ColorSpaceProcessor processor(document.getCatalog()->getPage(0), &document, &fontCache, nullptr, &cms, nullptr, QTransform(), PDFMeshQualitySettings());
    QCOMPARE(processor.processContents().size(), 1);
    QCOMPARE(processor.colorSpaces.size(), size_t(1));
    QVERIFY(processor.colorSpaces.front()->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceRGB);
    QCOMPARE(processor.colors.front()[0], 1.0f);
}

void DefaultColorSpacesTest::reservedNamesInResources()
{
    // 8.6.8, Table 73: the names of the device color spaces and of Pattern mean always these spaces, whatever the resources have under them
    RasterTestPage page;
    page.setResource("ColorSpace", "DeviceGray", "/DeviceRGB");
    page.setResource("ColorSpace", "DeviceCMYK", "/DeviceRGB");
    page.setResource("ColorSpace", "Pattern", "/DeviceRGB");
    page.add("/DeviceGray cs 0 0 9 9 re f /DeviceCMYK cs 0 0 9 9 re f /Pattern cs 0 0 9 9 re f");
    const PDFDocument document = page.build();
    PDFFontCache fontCache(256, 256);
    PDFCMSGeneric cms;
    ColorSpaceProcessor processor(document.getCatalog()->getPage(0), &document, &fontCache, nullptr, &cms, nullptr, QTransform(), PDFMeshQualitySettings());

    // The last fill has no pattern, so it is an error and nothing is painted
    QCOMPARE(processor.processContents().size(), 1);
    QCOMPARE(processor.colorSpaces.size(), size_t(2));
    QVERIFY(processor.colorSpaces[0]->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceGray);
    QVERIFY(processor.colorSpaces[1]->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceCMYK);
}

void DefaultColorSpacesTest::invalidDefaultColorSpaces_data()
{
    QTest::addColumn<QByteArray>("space");
    QTest::newRow("unknown name") << QByteArray("/Strange");
    QTest::newRow("number") << QByteArray("5");
    QTest::newRow("wrong number of components") << RasterTestPage::createSeparation("Ink", "/DeviceGray", { 0 }, { 1 });
    QTest::newRow("pattern") << QByteArray("/Pattern");
}

void DefaultColorSpacesTest::invalidDefaultColorSpaces()
{
    // It has to have the same number of components (8.6.5.6). An invalid one is an error, the device color space is used in its place. The
    // other default color spaces are valid. A name in the resources, which stands for the device color space, behaves in the same way.
    QFETCH(QByteArray, space);
    for (const int kind : { 0, 1, 2, 3, 4, 5, 6, 7 })
    {
        const bool isPage = kind & 1;
        const bool isUsed = kind & 2;
        const QByteArray name = kind & 4 ? "/NameOfRGB" : "/DeviceRGB";

        RasterTestPage page;
        const QByteArray gray = RasterTestPage::createSeparation("Ink", "/DeviceGray", { 0.5 }, { 1 });
        const QByteArray content = isUsed ? "0.5 g 0 0 9 9 re f 1 0 0 rg 0 0 9 9 re f " + name + " cs 0 1 0 sc 0 0 9 9 re f 0 0 1 rg 0 0 9 9 re f " : QByteArray("0.5 g 0 0 9 9 re f ");
        if (isPage)
        {
            page.setResource("ColorSpace", "DefaultGray", gray);
            page.setResource("ColorSpace", "DefaultRGB", space);
            page.setResource("ColorSpace", "NameOfRGB", "[/DeviceRGB]");
            page.add(content);
        }
        else
        {
            const QByteArray form = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 9 9] /Resources << /ColorSpace << /DefaultGray " + gray + " /DefaultRGB " + space + " /NameOfRGB [/DeviceRGB] >> >>", content));
            page.add(form + " Do " + form + " Do");
        }
        const PDFDocument document = page.build();
        PDFFontCache fontCache(256, 256);
        PDFCMSGeneric cms;
        ColorSpaceProcessor processor(document.getCatalog()->getPage(0), &document, &fontCache, nullptr, &cms, nullptr, QTransform(), PDFMeshQualitySettings());

        // Once for one dictionary; the resources of the page are checked also without their use
        for (int i = 0; i < 2; ++i)
        {
            const QList<PDFRenderError> errors = processor.processContents();
            QCOMPARE(errors.size(), isPage || isUsed ? 1 : 0);
        }
        QVERIFY(processor.colorSpaces.front()->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Separation);
        QCOMPARE(processor.colorSpaces.size(), size_t((isUsed ? 4 : 1) * (isPage ? 2 : 4)));
        for (size_t i = 0; isUsed && i < processor.colorSpaces.size(); ++i)
        {
            QVERIFY(processor.colorSpaces[i]->getColorSpace() == (i % 4 == 0 ? PDFAbstractColorSpace::ColorSpace::Separation : PDFAbstractColorSpace::ColorSpace::DeviceRGB));
        }
    }
}

QTEST_MAIN(DefaultColorSpacesTest)

#include "tst_defaultcolorspacestest.moc"
