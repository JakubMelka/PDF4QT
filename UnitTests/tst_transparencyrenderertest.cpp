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

// The compositing of PDFTransparencyRenderer (the renderer of the preview of Edit Content, Output Preview, Ink
// Coverage and Soft Proofing), pixel by pixel against the formulas of ISO 32000-2, clause 11: the result of a group
// composited into its parent (11.4.6, 11.4.8), the implicit knockout group of a text object (9.3.8) and the soft
// masks of a soft-mask dictionary (11.5.2, 11.5.3, 11.6.5.1, Table 142).
//
// Every page is built in memory: one page of 200 x 200 points rendered into 200 x 200 pixels, so the pixel (x, y)
// is the page point (x, 200 - y). The text rows use a Type 3 font whose only glyph "A" is the uncolored (d1) square
// 0 0 1000 1000 in glyph space (FontMatrix 0.001): at 100 Tf after "50 50 Td" the glyph is the page square
// 50 - 150. The expected colors are worked by hand in the comment of each row by the compositing formula of
// 11.3.6 / 11.4.8 for one pixel,
//     a_g = (1 - f_s) a_g,i-1 + (f_s - a_s) a_g,b + a_s,  C = ((1 - f_s) a_i-1 C_i-1 + (f_s - a_s) a_b C_b
//           + a_s ((1 - a_b) C_s + a_b B(C_b, C_s))) / a_i,
// with a_g,b = 0 and a_b = a_0 in a knockout group, a_g,b = a_g,i-1 and a_b = a_i-1 otherwise; a page is composited
// onto the white paper by Normal at the end (11.4.7). A channel value v is the byte v x 255 (the renderer truncates;
// the tolerance of two covers it).

#include <QtTest>

#include "contenttestdocuments.h"
#include "rastertestpages.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfrenderer.h"
#include "pdftransparencyrenderer.h"

#include <QColor>
#include <QImage>
#include <QPoint>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;

/// The documents and the rendering of the rows (static members only)
class TransparencyRendererTestHelper
{
public:
    TransparencyRendererTestHelper() = delete;

    /// A transparency group attributes dictionary (/S /Transparency) with /I, /K and, when given, /CS
    static PDFObject createGroup(bool isIsolated, bool isKnockout, const char* colorSpace = nullptr)
    {
        Documents::DictionaryEntries entries = { { "S", PDFObject::createName("Transparency") },
                                                 { "I", PDFObject::createBool(isIsolated) },
                                                 { "K", PDFObject::createBool(isKnockout) } };
        if (colorSpace)
        {
            entries.emplace_back("CS", PDFObject::createName(colorSpace));
        }
        return Documents::createDictionaryObject(std::move(entries));
    }

    /// A graphics state parameter dictionary of the entries
    static PDFObject createState(Documents::DictionaryEntries entries) { return Documents::createDictionaryObject(std::move(entries)); }

    /// A form XObject of the whole page (/BBox [0 0 200 200]) with the content and the entries (/Group, /Resources)
    static PDFObject addForm(PDFDocumentBuilder* builder, QByteArray content, Documents::DictionaryEntries entries)
    {
        entries.emplace_back("Type", PDFObject::createName("XObject"));
        entries.emplace_back("Subtype", PDFObject::createName("Form"));
        entries.emplace_back("BBox", Documents::createNumberArrayObject({ 0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE }));
        return Documents::addStreamObject(builder, std::move(entries), std::move(content));
    }

    /// The Type 3 font of the rows: the glyph "A" is the uncolored square 0 0 1000 1000 (d1) of the width 1000
    static PDFObject addSquareFont(PDFDocumentBuilder* builder)
    {
        PDFObject glyph = Documents::addStreamObject(builder, Documents::DictionaryEntries(), QByteArray("1000 0 0 0 1000 1000 d1 0 0 1000 1000 re f"));
        PDFArrayBuilder differences;
        differences.appendItem(PDFObject::createInteger(65));
        differences.appendItem(PDFObject::createName("square"));
        return Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                                 { "Subtype", PDFObject::createName("Type3") },
                                                                                 { "FontBBox", Documents::createNumberArrayObject({ 0, 0, 1000, 1000 }) },
                                                                                 { "FontMatrix", Documents::createNumberArrayObject({ 0.001, 0, 0, 0.001, 0, 0 }) },
                                                                                 { "CharProcs", Documents::createDictionaryObject({ { "square", glyph } }) },
                                                                                 { "Encoding", Documents::createDictionaryObject({ { "Type", PDFObject::createName("Encoding") },
                                                                                                                                  { "Differences", PDFObject::createArray(std::move(differences)) } }) },
                                                                                 { "FirstChar", PDFObject::createInteger(65) },
                                                                                 { "LastChar", PDFObject::createInteger(65) },
                                                                                 { "Widths", Documents::createNumberArrayObject({ 1000 }) },
                                                                                 { "Resources", Documents::createDictionaryObject({ }) } }));
    }

    /// A document of one page with the content and the resources. The page group blends in DeviceRGB (its /Group
    /// /CS, 11.4.7, Table 145), so the expected colors are averages of RGB values; without it the renderer blends the
    /// page in its process color space (DeviceCMYK), in which 0.5 red over black is (0, 0.5, 0.5, 0.5), i.e. the RGB
    /// (0.5, 0.25, 0.25).
    static PDFDocument createDocument(PDFDocumentBuilder* builder, QByteArray content, Documents::DictionaryEntries resources, const char* blendColorSpace = "DeviceRGB")
    {
        const PDFObjectReference pageReference = builder->appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
        builder->mergeTo(pageReference, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(builder, Documents::DictionaryEntries(), std::move(content)) },
                                                                            { "Resources", Documents::createDictionaryObject(std::move(resources)) },
                                                                            { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") },
                                                                                                                          { "CS", PDFObject::createName(blendColorSpace) } }) } }));
        return builder->build();
    }

    /// The first page composited by PDFTransparencyRenderer into 200 x 200 pixels: with \p usePaper onto the white
    /// paper (an opaque image), else the page group itself (its color and its alpha, 11.4.7)
    /// \param[out] errors The rendering errors (can be nullptr)
    static QImage render(const PDFDocument& document, bool usePaper = true, QStringList* errors = nullptr)
    {
        const PDFPage* page = document.getCatalog()->getPage(0);

        PDFCMSGeneric cms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));

        const QSize imageSize(Documents::PAGE_SIZE, Documents::PAGE_SIZE);
        PDFInkMapper inkMapper(nullptr, &document);
        PDFTransparencyRendererSettings settings;
        const QTransform pagePointToDevicePoint = PDFRenderer::createPagePointToDevicePointMatrix(page, QRect(QPoint(0, 0), imageSize));
        PDFTransparencyRenderer renderer(page, &document, &fontCache, &iccProfileCache, &cms, &activity, &inkMapper, settings, pagePointToDevicePoint);
        renderer.beginPaint(imageSize);
        for (const PDFRenderError& error : renderer.processContents())
        {
            if (errors)
            {
                errors->append(error.message);
            }
        }
        renderer.endPaint();
        return renderer.toImage(false, usePaper, PDFRGB{ 1.0f, 1.0f, 1.0f });
    }

    /// The color of the page point (x, y) of the image (the pixel (x, 200 - y))
    static QColor at(const QImage& image, int x, int y) { return QColor::fromRgba(image.pixel(x, Documents::PAGE_SIZE - y)); }

    /// The text "the color - expected" of a failed comparison
    static QByteArray describe(const QColor& color, double red, double green, double blue, std::optional<double> alpha)
    {
        QString text = QString("(%1, %2, %3, %4), expected (%5, %6, %7").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha())
                           .arg(red * 255.0).arg(green * 255.0).arg(blue * 255.0);
        text += alpha ? QString(", %1)").arg(*alpha * 255.0) : QString(")");
        return text.toLatin1();
    }

    /// The color is (red, green, blue[, alpha]) - the values from 0 to 1 - within two of 255 per channel
    static bool isColor(const QColor& color, double red, double green, double blue, std::optional<double> alpha = std::nullopt)
    {
        auto isNear = [](int value, double expected) { return std::abs(value - expected * 255.0) <= 2.0; };
        return isNear(color.red(), red) && isNear(color.green(), green) && isNear(color.blue(), blue) && (!alpha || isNear(color.alpha(), *alpha));
    }

    /// The page with the soft mask /GSs (the dictionary \p softMask; its /G is a form of the content and the group)
    /// in effect while a red square covers the whole page (Normal, opacity 1)
    static QImage renderMaskedRed(QByteArray maskContent, PDFObject group, const char* subtype, std::optional<std::vector<PDFReal>> backdropColor,
                                  Documents::DictionaryEntries maskStates = { })
    {
        PDFDocumentBuilder builder;
        Documents::DictionaryEntries formEntries = { { "Group", std::move(group) } };
        if (!maskStates.empty())
        {
            formEntries.emplace_back("Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject(std::move(maskStates)) } }));
        }
        PDFObject form = addForm(&builder, std::move(maskContent), std::move(formEntries));
        Documents::DictionaryEntries mask = { { "Type", PDFObject::createName("Mask") }, { "S", PDFObject::createName(subtype) }, { "G", form } };
        if (backdropColor)
        {
            mask.emplace_back("BC", Documents::createNumberArrayObject(*backdropColor));
        }
        const PDFObject softMaskState = createState({ { "SMask", Documents::createDictionaryObject(std::move(mask)) } });
        const PDFDocument document = createDocument(&builder, "/GSs gs 1 0 0 rg 0 0 200 200 re f",
                                                    { { "ExtGState", Documents::createDictionaryObject({ { "GSs", softMaskState } }) } });
        return render(document);
    }

    /// The first point (x, y) of the page, at which every pixel of the 3 x 3 neighborhood is dark (all channels at
    /// most 64) in \p inside and white (all channels at least 250) in \p outside
    static std::optional<QPoint> findPoint(const QImage& inside, const QImage& outside)
    {
        auto isEveryPixel = [](const QImage& image, int x, int y, bool isDark)
        {
            for (int dy = -1; dy <= 1; ++dy)
            {
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const QColor color = at(image, x + dx, y + dy);
                    const bool isMatching = isDark ? (color.red() <= 64 && color.green() <= 64 && color.blue() <= 64)
                                                   : (color.red() >= 250 && color.green() >= 250 && color.blue() >= 250);
                    if (!isMatching)
                    {
                        return false;
                    }
                }
            }
            return true;
        };

        for (int y = 3; y < Documents::PAGE_SIZE - 3; ++y)
        {
            for (int x = 3; x < Documents::PAGE_SIZE - 3; ++x)
            {
                if (isEveryPixel(inside, x, y, true) && isEveryPixel(outside, x, y, false))
                {
                    return QPoint(x, y);
                }
            }
        }
        return std::nullopt;
    }
};

using Helper = TransparencyRendererTestHelper;

class TransparencyRendererTest : public QObject
{
    Q_OBJECT

private slots:
    // R25-1: the result of a group and of the text group composited into the parent (9.3.8, 11.4.6, 11.4.8)
    void textOpacityOverBlack();
    void colorWithoutTransformationToCMYK();
    void textMultiplyOnPage();
    void textMultiplyInNonIsolatedForm();
    void textSoftMask();
    void textFillStrokeOpacity();
    void knockoutParentNonKnockoutChild();
    void nonKnockoutParentKnockoutChild();

    // R25-2: the soft mask of a soft-mask dictionary (11.5.2, 11.5.3, 11.6.5.1, Table 142)
    void luminosityMaskBackdropBlack();
    void luminosityMaskBackdropWhite();
    void luminosityMaskHalfGray();
    void luminosityMaskNonIsolatedBlend();
    void alphaMaskIgnoresBackdrop();

    // The state inherited by the content of a soft mask (11.6.5.1, 11.6.6)
    void repeatedSoftMask_data();
    void repeatedSoftMask();
    void repeatedSoftMaskOfColorSpaces();
    void inheritedState();

    // FX29: the text knockout (9.3.8, 11.4.6)
    void textKnockout();
};

void TransparencyRendererTest::colorWithoutTransformationToCMYK()
{
    // A CalRGB color in a page group of DeviceCMYK, which the generic color management does not transform: it is
    // converted over its RGB color (r, g, b) by ISO 32000-2, 10.4.2.4 (k = 1 - max(r, g, b), c = 1 - r - k, ...), so the
    // conversion of the page to RGB by 10.4.2.5 gives (r, g, b) back
    PDFDocumentBuilder builder;
    PDFArrayBuilder colorSpace;
    colorSpace.appendItem(PDFObject::createName("CalRGB"));
    colorSpace.appendItem(Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) } }));
    const PDFObject space = PDFObject::createArray(std::move(colorSpace));
    const PDFDocument document = Helper::createDocument(&builder, "/C cs 0.2 0.1 0.05 sc 0 0 200 200 re f", { { "ColorSpace", Documents::createDictionaryObject({ { "C", space } }) } }, "DeviceCMYK");

    const PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    const PDFColorSpacePointer calRGB = PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, space);
    const QColor expected = calRGB->getColor(PDFColor(0.2f, 0.1f, 0.05f), &cms, RenderingIntent::RelativeColorimetric, &reporter);
    QVERIFY(expected.isValid());
    QVERIFY(expected.red() > expected.green() + 20 && expected.red() < 200);
    const QColor color = Helper::at(Helper::render(document), 100, 100);
    QVERIFY2(Helper::isColor(color, expected.redF(), expected.greenF(), expected.blueF()), Helper::describe(color, expected.redF(), expected.greenF(), expected.blueF(), std::nullopt).constData());
}

void TransparencyRendererTest::textOpacityOverBlack()
{
    // A red text of ca 0.5 (TK true, the initial value) over a black area: 0 g 0 0 200 100 re f, the glyph square 50 -
    // 150. 9.3.8: the text group is a non-isolated knockout group, its result is composited "using the Normal blend
    // mode and alpha and soft mask values of 1.0"; each glyph is painted with ca 0.5.
    //  - Over the black (page point (100, 75)): in the group a_0 = 1, the glyph a_s = 0.5, a_g = 0.5, C = 0.5 black +
    //    0.5 red = (0.5, 0, 0); the result of the group (11.4.4, the backdrop removed) is red of alpha 0.5; composited
    //    onto the page (a_b = 1, Normal, alpha 1): (1 - 0.5) black + 0.5 red = (0.5, 0, 0).
    //  - Over the empty page (point (100, 125)): red of alpha 0.5 on the page, over the white paper (1, 0.5, 0.5).
    //  - The black alone (point (20, 20)): (0, 0, 0).
    PDFDocumentBuilder builder;
    const PDFObject font = Helper::addSquareFont(&builder);
    const PDFDocument document = Helper::createDocument(&builder, "0 g 0 0 200 100 re f /GSh gs 1 0 0 rg BT /T3 100 Tf 50 50 Td (A) Tj ET",
                                                        { { "Font", Documents::createDictionaryObject({ { "T3", font } }) },
                                                          { "ExtGState", Documents::createDictionaryObject({ { "GSh", Helper::createState({ { "ca", PDFObject::createReal(0.5) } }) } }) } });
    const QImage image = Helper::render(document);

    const QColor overBlack = Helper::at(image, 100, 75);
    const QColor overPaper = Helper::at(image, 100, 125);
    const QColor black = Helper::at(image, 20, 20);
    QVERIFY2(Helper::isColor(black, 0, 0, 0), Helper::describe(black, 0, 0, 0, std::nullopt).constData());
    QVERIFY2(Helper::isColor(overBlack, 0.5, 0, 0), Helper::describe(overBlack, 0.5, 0, 0, std::nullopt).constData());
    QVERIFY2(Helper::isColor(overPaper, 1, 0.5, 0.5), Helper::describe(overPaper, 1, 0.5, 0.5, std::nullopt).constData());
}

void TransparencyRendererTest::textMultiplyOnPage()
{
    // A red text of the blend mode Multiply (opacity 1) over a gray 0.5 page: the glyph in the text group (a_0 = 1,
    // the backdrop gray) gives B(C_b, C_s) = (0.5 x 1, 0.5 x 0, 0.5 x 0) = (0.5, 0, 0) of alpha 1 (11.3.5, Table 134
    // Multiply); the group composited by Normal (9.3.8): (0.5, 0, 0). Blended twice it would be (0.25, 0, 0).
    PDFDocumentBuilder builder;
    const PDFObject font = Helper::addSquareFont(&builder);
    const PDFDocument document = Helper::createDocument(&builder, "0.5 g 0 0 200 200 re f /GSm gs 1 0 0 rg BT /T3 100 Tf 50 50 Td (A) Tj ET",
                                                        { { "Font", Documents::createDictionaryObject({ { "T3", font } }) },
                                                          { "ExtGState", Documents::createDictionaryObject({ { "GSm", Helper::createState({ { "BM", PDFObject::createName("Multiply") } }) } }) } });
    const QImage image = Helper::render(document);

    const QColor glyph = Helper::at(image, 100, 100);
    const QColor gray = Helper::at(image, 20, 20);
    QVERIFY2(Helper::isColor(gray, 0.5, 0.5, 0.5), Helper::describe(gray, 0.5, 0.5, 0.5, std::nullopt).constData());
    QVERIFY2(Helper::isColor(glyph, 0.5, 0, 0), Helper::describe(glyph, 0.5, 0, 0, std::nullopt).constData());
}

void TransparencyRendererTest::textMultiplyInNonIsolatedForm()
{
    // The same Multiply text inside a non-isolated, non-knockout form group (/I false /K false) drawn over the gray
    // 0.5 page. The form group: a_0 = 1, the backdrop gray (11.4.5 non-isolated). The text group inside it: a_0 = 1,
    // the glyph gives B(gray, red) = (0.5, 0, 0) of alpha 1; the text group composited into the form by Normal and
    // alpha 1 (9.3.8): (0.5, 0, 0); the form composited onto the page by Normal: (0.5, 0, 0). Composited again by
    // Multiply it would be B(gray, (0.5, 0, 0)) = (0.25, 0, 0).
    PDFDocumentBuilder builder;
    const PDFObject font = Helper::addSquareFont(&builder);
    const PDFObject form = Helper::addForm(&builder, "/GSm gs 1 0 0 rg BT /T3 100 Tf 50 50 Td (A) Tj ET",
                                           { { "Group", Helper::createGroup(false, false) },
                                             { "Resources", Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "T3", font } }) },
                                                                                               { "ExtGState", Documents::createDictionaryObject({ { "GSm", Helper::createState({ { "BM", PDFObject::createName("Multiply") } }) } }) } }) } });
    const PDFDocument document = Helper::createDocument(&builder, "0.5 g 0 0 200 200 re f /Fm0 Do", { { "XObject", Documents::createDictionaryObject({ { "Fm0", form } }) } });
    const QImage image = Helper::render(document);

    const QColor glyph = Helper::at(image, 100, 100);
    const QColor gray = Helper::at(image, 20, 20);
    QVERIFY2(Helper::isColor(gray, 0.5, 0.5, 0.5), Helper::describe(gray, 0.5, 0.5, 0.5, std::nullopt).constData());
    QVERIFY2(Helper::isColor(glyph, 0.5, 0, 0), Helper::describe(glyph, 0.5, 0, 0, std::nullopt).constData());
}

void TransparencyRendererTest::textSoftMask()
{
    // A red text over black under an alpha soft mask of the value 0.5 everywhere (/S /Alpha, /G an isolated group
    // painting the whole page at ca 0.5: its group alpha is 0.5, 11.5.2). Each glyph is painted with the mask: in the
    // text group a_s = 0.5, C = 0.5 black + 0.5 red = (0.5, 0, 0); the group composited with "soft mask values of
    // 1.0" (9.3.8): (0.5, 0, 0). Masked twice it would be 0.25 red over black: (0.25, 0, 0).
    PDFDocumentBuilder builder;
    const PDFObject font = Helper::addSquareFont(&builder);
    const PDFObject maskForm = Helper::addForm(&builder, "/GSa gs 0 g 0 0 200 200 re f",
                                               { { "Group", Helper::createGroup(true, false, "DeviceRGB") },
                                                 { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GSa", Helper::createState({ { "ca", PDFObject::createReal(0.5) } }) } }) } }) } });
    const PDFObject mask = Documents::createDictionaryObject({ { "Type", PDFObject::createName("Mask") }, { "S", PDFObject::createName("Alpha") }, { "G", maskForm } });
    const PDFDocument document = Helper::createDocument(&builder, "0 g 0 0 200 200 re f /GSs gs 1 0 0 rg BT /T3 100 Tf 50 50 Td (A) Tj ET",
                                                        { { "Font", Documents::createDictionaryObject({ { "T3", font } }) },
                                                          { "ExtGState", Documents::createDictionaryObject({ { "GSs", Helper::createState({ { "SMask", mask } }) } }) } });
    const QImage image = Helper::render(document);

    const QColor glyph = Helper::at(image, 100, 100);
    QVERIFY2(Helper::isColor(glyph, 0.5, 0, 0), Helper::describe(glyph, 0.5, 0, 0, std::nullopt).constData());
}

void TransparencyRendererTest::textFillStrokeOpacity()
{
    // A text of the rendering mode 2 (fill, then stroke; Table 104) of Helvetica "H" at 200 Tf over black: the fill
    // red of ca 0.5, the stroke blue of CA 0.25, the line width 8. The points are found by two opaque black renders of
    // the same text (only the geometry is taken from them): a point inside the fill but outside the stroke, and a
    // point of the outer half of the stroke outside the fill.
    //  - Fill only: in the text group (a_0 = 1) a_s = 0.5, C = (0.5, 0, 0); the group composited by Normal and alpha
    //    1 (9.3.8): (0.5, 0, 0).
    //  - Stroke only: a_s = 0.25, C = 0.75 black + 0.25 blue = (0, 0, 0.25).
    // Composited again with the fill's ca (0.5) and as a knockout of the page, both points would show the paper.
    auto document = [](QByteArray content)
    {
        PDFDocumentBuilder builder;
        const PDFObject font = Documents::addStandardFontObject(&builder, "Helvetica");
        return Helper::createDocument(&builder, std::move(content),
                                      { { "Font", Documents::createDictionaryObject({ { "F1", font } }) },
                                        { "ExtGState", Documents::createDictionaryObject({ { "GSo", Helper::createState({ { "ca", PDFObject::createReal(0.5) },
                                                                                                                         { "CA", PDFObject::createReal(0.25) } }) } }) } });
    };

    const QImage fillOnly = Helper::render(document("0 g 8 w BT /F1 200 Tf 0 Tr 30 20 Td (H) Tj ET"));
    const QImage strokeOnly = Helper::render(document("0 G 8 w BT /F1 200 Tf 1 Tr 30 20 Td (H) Tj ET"));
    const std::optional<QPoint> fillPoint = Helper::findPoint(fillOnly, strokeOnly);
    const std::optional<QPoint> strokePoint = Helper::findPoint(strokeOnly, fillOnly);
    QVERIFY2(fillPoint && strokePoint, "The glyph has no point of the fill alone or of the stroke alone (no font?)");

    const QImage image = Helper::render(document("0 g 0 0 200 200 re f /GSo gs 1 0 0 rg 0 0 1 RG 8 w BT /F1 200 Tf 2 Tr 30 20 Td (H) Tj ET"));
    const QColor fill = Helper::at(image, fillPoint->x(), fillPoint->y());
    const QColor stroke = Helper::at(image, strokePoint->x(), strokePoint->y());
    QVERIFY2(Helper::isColor(fill, 0.5, 0, 0), Helper::describe(fill, 0.5, 0, 0, std::nullopt).constData());
    QVERIFY2(Helper::isColor(stroke, 0, 0, 0.25), Helper::describe(stroke, 0, 0, 0.25, std::nullopt).constData());
}

void TransparencyRendererTest::knockoutParentNonKnockoutChild()
{
    // An isolated KNOCKOUT group G1 (/I true /K true) on the empty page: a red square 20 - 120 of ca 0.5, then the
    // form G2 (/I true /K false) with a green square 80 - 180 of ca 0.5 (G2 itself drawn at opacity 1). G2 is an
    // element of G1, so it is composited by the flag of G1 (11.4.8: a_g,b = 0, a_b = a_0 = 0, 11.4.6):
    //  - the overlap (point (100, 100)): a_g = (1 - 1) 0.5 + (1 - 0.5) 0 + 0.5 = 0.5, C = C_s = green: the red is
    //    knocked out; the page group: green of alpha 0.5. Non-knockout it would be alpha 0.75.
    //  - the red alone (point (50, 50)) and the green alone (point (150, 150)): alpha 0.5.
    // Visible as a soft mask: the same G1 as the group of an /Alpha soft mask (11.5.2) over a blue page square: the
    // mask at the overlap is 0.5, the blue of alpha 0.5 over the white paper (0.5, 0.5, 1) (0.75 would give (0.25,
    // 0.25, 1)).
    auto addGroups = [](PDFDocumentBuilder* builder)
    {
        const PDFObject half = Helper::createState({ { "ca", PDFObject::createReal(0.5) } });
        const PDFObject inner = Helper::addForm(builder, "/GSa gs 0 1 0 rg 80 80 100 100 re f",
                                                { { "Group", Helper::createGroup(true, false, "DeviceRGB") },
                                                  { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GSa", half } }) } }) } });
        return Helper::addForm(builder, "q /GSa gs 1 0 0 rg 20 20 100 100 re f Q /Fm2 Do",
                               { { "Group", Helper::createGroup(true, true, "DeviceRGB") },
                                 { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GSa", half } }) },
                                                                                   { "XObject", Documents::createDictionaryObject({ { "Fm2", inner } }) } }) } });
    };

    PDFDocumentBuilder builder;
    const PDFObject outer = addGroups(&builder);
    const QImage image = Helper::render(Helper::createDocument(&builder, "/Fm1 Do", { { "XObject", Documents::createDictionaryObject({ { "Fm1", outer } }) } }), false);
    const QColor overlap = Helper::at(image, 100, 100);
    const QColor red = Helper::at(image, 50, 50);
    const QColor green = Helper::at(image, 150, 150);
    QVERIFY2(Helper::isColor(red, 1, 0, 0, 0.5), Helper::describe(red, 1, 0, 0, 0.5).constData());
    QVERIFY2(Helper::isColor(green, 0, 1, 0, 0.5), Helper::describe(green, 0, 1, 0, 0.5).constData());
    QVERIFY2(Helper::isColor(overlap, 0, 1, 0, 0.5), Helper::describe(overlap, 0, 1, 0, 0.5).constData());

    PDFDocumentBuilder maskBuilder;
    const PDFObject maskGroup = addGroups(&maskBuilder);
    const PDFObject mask = Documents::createDictionaryObject({ { "Type", PDFObject::createName("Mask") }, { "S", PDFObject::createName("Alpha") }, { "G", maskGroup } });
    const QImage masked = Helper::render(Helper::createDocument(&maskBuilder, "/GSs gs 0 0 1 rg 0 0 200 200 re f",
                                                                { { "ExtGState", Documents::createDictionaryObject({ { "GSs", Helper::createState({ { "SMask", mask } }) } }) } }));
    const QColor maskedOverlap = Helper::at(masked, 100, 100);
    QVERIFY2(Helper::isColor(maskedOverlap, 0.5, 0.5, 1), Helper::describe(maskedOverlap, 0.5, 0.5, 1, std::nullopt).constData());
}

void TransparencyRendererTest::nonKnockoutParentKnockoutChild()
{
    // The reverse: G1 isolated, NOT knockout (/I true /K false), the red square 20 - 120 of ca 0.5, then G2 (/I true
    // /K true) with the green square 80 - 180 of ca 0.5. G2 is composited by the flag of G1 (11.4.8: a_g,b = a_g,i-1
    // = 0.5, a_b = a_i-1 = 0.5, C_b = red):
    //  - the overlap: a_g = (1 - 1) 0.5 + (1 - 0.5) 0.5 + 0.5 = 0.75, C = ((1 - 0.5) 0.5 red + 0.5 green) / 0.75 =
    //    (1/3, 2/3, 0); over the white paper: 0.25 white + 0.75 C = (0.5, 0.75, 0.25). As a knockout of G1 it would be
    //    green of alpha 0.5: (0.5, 1, 0.5).
    PDFDocumentBuilder builder;
    const PDFObject half = Helper::createState({ { "ca", PDFObject::createReal(0.5) } });
    const PDFObject inner = Helper::addForm(&builder, "/GSa gs 0 1 0 rg 80 80 100 100 re f",
                                            { { "Group", Helper::createGroup(true, true, "DeviceRGB") },
                                              { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GSa", half } }) } }) } });
    const PDFObject outer = Helper::addForm(&builder, "q /GSa gs 1 0 0 rg 20 20 100 100 re f Q /Fm2 Do",
                                            { { "Group", Helper::createGroup(true, false, "DeviceRGB") },
                                              { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GSa", half } }) },
                                                                                                { "XObject", Documents::createDictionaryObject({ { "Fm2", inner } }) } }) } });
    const PDFDocument document = Helper::createDocument(&builder, "/Fm1 Do", { { "XObject", Documents::createDictionaryObject({ { "Fm1", outer } }) } });

    const QImage image = Helper::render(document);
    const QColor overlap = Helper::at(image, 100, 100);
    QVERIFY2(Helper::isColor(overlap, 0.5, 0.75, 0.25), Helper::describe(overlap, 0.5, 0.75, 0.25, std::nullopt).constData());

    const QImage pageGroup = Helper::render(document, false);
    const QColor groupOverlap = Helper::at(pageGroup, 100, 100);
    QVERIFY2(Helper::isColor(groupOverlap, 1.0 / 3.0, 2.0 / 3.0, 0, 0.75), Helper::describe(groupOverlap, 1.0 / 3.0, 2.0 / 3.0, 0, 0.75).constData());
}

void TransparencyRendererTest::luminosityMaskBackdropBlack()
{
    // /S /Luminosity, no /BC (Table 142: the initial color of /CS DeviceRGB, black), /G an isolated group with a
    // white square 50 - 150. 11.5.3: C = (1 - a) C_0 + a C; inside a = 1, C = white, luminosity 1 (0.30 + 0.59 +
    // 0.11); outside (11.6.5.1: the luminosity of BC) 0. The red page square: red inside, the white paper outside.
    const QImage image = Helper::renderMaskedRed("1 g 50 50 100 100 re f", Helper::createGroup(true, false, "DeviceRGB"), "Luminosity", std::nullopt);
    const QColor inside = Helper::at(image, 100, 100);
    const QColor outside = Helper::at(image, 20, 20);
    QVERIFY2(Helper::isColor(inside, 1, 0, 0), Helper::describe(inside, 1, 0, 0, std::nullopt).constData());
    QVERIFY2(Helper::isColor(outside, 1, 1, 1), Helper::describe(outside, 1, 1, 1, std::nullopt).constData());
}

void TransparencyRendererTest::luminosityMaskBackdropWhite()
{
    // The same mask with /BC [1 1 1]: inside the white square C = white (1), outside the luminosity of BC = 1
    // (11.6.5.1): the red square is shown everywhere.
    const QImage image = Helper::renderMaskedRed("1 g 50 50 100 100 re f", Helper::createGroup(true, false, "DeviceRGB"), "Luminosity", std::vector<PDFReal>{ 1, 1, 1 });
    const QColor inside = Helper::at(image, 100, 100);
    const QColor outside = Helper::at(image, 20, 20);
    QVERIFY2(Helper::isColor(inside, 1, 0, 0), Helper::describe(inside, 1, 0, 0, std::nullopt).constData());
    QVERIFY2(Helper::isColor(outside, 1, 0, 0), Helper::describe(outside, 1, 0, 0, std::nullopt).constData());
}

void TransparencyRendererTest::luminosityMaskHalfGray()
{
    // /G: a gray 0.5 square 50 - 150 at ca 0.5 (a = 0.5, C = 0.5) - 11.5.3: C = (1 - 0.5) C_0 + 0.5 x 0.5:
    //  - BC black (absent): 0.25 inside, 0 outside: the red of alpha 0.25 over the white paper (1, 0.75, 0.75);
    //  - BC white: 0.5 + 0.25 = 0.75 inside, 1 outside: (1, 0.25, 0.25) inside, red outside.
    const Documents::DictionaryEntries states = { { "GSa", Helper::createState({ { "ca", PDFObject::createReal(0.5) } }) } };
    const QImage black = Helper::renderMaskedRed("/GSa gs 0.5 g 50 50 100 100 re f", Helper::createGroup(true, false, "DeviceRGB"), "Luminosity", std::nullopt, states);
    const QColor blackInside = Helper::at(black, 100, 100);
    const QColor blackOutside = Helper::at(black, 20, 20);
    QVERIFY2(Helper::isColor(blackInside, 1, 0.75, 0.75), Helper::describe(blackInside, 1, 0.75, 0.75, std::nullopt).constData());
    QVERIFY2(Helper::isColor(blackOutside, 1, 1, 1), Helper::describe(blackOutside, 1, 1, 1, std::nullopt).constData());

    const QImage white = Helper::renderMaskedRed("/GSa gs 0.5 g 50 50 100 100 re f", Helper::createGroup(true, false, "DeviceRGB"), "Luminosity", std::vector<PDFReal>{ 1, 1, 1 }, states);
    const QColor whiteInside = Helper::at(white, 100, 100);
    const QColor whiteOutside = Helper::at(white, 20, 20);
    QVERIFY2(Helper::isColor(whiteInside, 1, 0.25, 0.25), Helper::describe(whiteInside, 1, 0.25, 0.25, std::nullopt).constData());
    QVERIFY2(Helper::isColor(whiteOutside, 1, 0, 0), Helper::describe(whiteOutside, 1, 0, 0, std::nullopt).constData());
}

void TransparencyRendererTest::luminosityMaskNonIsolatedBlend()
{
    // 11.5.3: "G may be any kind of group - isolated or not". /CS DeviceGray, /BC [0.5], /G a white square 50 - 150
    // of the blend mode Multiply:
    //  - G NOT isolated: its elements are composited with the opaque backdrop BC (11.4.5): inside B(0.5, 1) =
    //    0.5 x 1 = 0.5, outside 0.5: the mask 0.5 everywhere, the red of alpha 0.5 over the paper (1, 0.5, 0.5).
    //  - G isolated: the square is composited onto a transparent backdrop (C = white) and the group onto BC by
    //    Normal: inside 1 (red), outside 0.5 ((1, 0.5, 0.5)).
    const Documents::DictionaryEntries states = { { "GSm", Helper::createState({ { "BM", PDFObject::createName("Multiply") } }) } };
    const QImage nonIsolated = Helper::renderMaskedRed("/GSm gs 1 g 50 50 100 100 re f", Helper::createGroup(false, false, "DeviceGray"), "Luminosity", std::vector<PDFReal>{ 0.5 }, states);
    const QColor nonIsolatedInside = Helper::at(nonIsolated, 100, 100);
    const QColor nonIsolatedOutside = Helper::at(nonIsolated, 20, 20);
    QVERIFY2(Helper::isColor(nonIsolatedInside, 1, 0.5, 0.5), Helper::describe(nonIsolatedInside, 1, 0.5, 0.5, std::nullopt).constData());
    QVERIFY2(Helper::isColor(nonIsolatedOutside, 1, 0.5, 0.5), Helper::describe(nonIsolatedOutside, 1, 0.5, 0.5, std::nullopt).constData());

    const QImage isolated = Helper::renderMaskedRed("/GSm gs 1 g 50 50 100 100 re f", Helper::createGroup(true, false, "DeviceGray"), "Luminosity", std::vector<PDFReal>{ 0.5 }, states);
    const QColor isolatedInside = Helper::at(isolated, 100, 100);
    const QColor isolatedOutside = Helper::at(isolated, 20, 20);
    QVERIFY2(Helper::isColor(isolatedInside, 1, 0, 0), Helper::describe(isolatedInside, 1, 0, 0, std::nullopt).constData());
    QVERIFY2(Helper::isColor(isolatedOutside, 1, 0.5, 0.5), Helper::describe(isolatedOutside, 1, 0.5, 0.5, std::nullopt).constData());
}

void TransparencyRendererTest::alphaMaskIgnoresBackdrop()
{
    // /S /Alpha with /BC [1 1 1] - BC "shall be consulted only if the subtype S is Luminosity" (Table 142). /G: a black
    // square 50 - 150 at ca 0.5: the group alpha 0.5 inside, 0 outside (11.5.2, NOTE 2): the red of alpha 0.5 inside
    // (1, 0.5, 0.5), the white paper outside.
    const Documents::DictionaryEntries states = { { "GSa", Helper::createState({ { "ca", PDFObject::createReal(0.5) } }) } };
    const QImage image = Helper::renderMaskedRed("/GSa gs 0 g 50 50 100 100 re f", Helper::createGroup(true, false, "DeviceRGB"), "Alpha", std::vector<PDFReal>{ 1, 1, 1 }, states);
    const QColor inside = Helper::at(image, 100, 100);
    const QColor outside = Helper::at(image, 20, 20);
    QVERIFY2(Helper::isColor(inside, 1, 0.5, 0.5), Helper::describe(inside, 1, 0.5, 0.5, std::nullopt).constData());
    QVERIFY2(Helper::isColor(outside, 1, 1, 1), Helper::describe(outside, 1, 1, 1, std::nullopt).constData());
}

void TransparencyRendererTest::textKnockout()
{
    // FX29, extra item A: does the renderer draw the text knockout of ISO 32000-2, 9.3.8? One text object of two red
    // glyphs of ca 0.5 on the empty page: the squares 20 - 120 and 70 - 170 (x), 50 - 150 (y); the overlap 70 - 120.
    //  - /TK true: the text object is a non-isolated KNOCKOUT group (9.3.8), so the later glyph is composited onto the
    //    initial backdrop of the group, not onto the earlier glyph (11.4.6: a_g,b = 0, a_b = a_0 = 0): the overlap is
    //    a_g = (1 - 1) 0.5 + (1 - 0.5) 0 + 0.5 = 0.5, red - the same as a single glyph; over the white paper (11.4.7)
    //    0.5 white + 0.5 red = (1, 0.5, 0.5).
    //  - /TK false: the glyphs are elements of the page group composited one onto the other (11.3.6): a_g = 0.5 +
    //    (1 - 0.5) 0.5 = 0.75, red; over the paper (1, 0.25, 0.25).
    //  A single glyph (point (40, 100)) is (1, 0.5, 0.5) in both.
    for (const bool isKnockout : { true, false })
    {
        PDFDocumentBuilder builder;
        const PDFObject font = Helper::addSquareFont(&builder);
        const PDFDocument document = Helper::createDocument(&builder, "/GSk gs 1 0 0 rg BT /T3 100 Tf 20 50 Td (A) Tj 50 0 Td (A) Tj ET",
                                                            { { "Font", Documents::createDictionaryObject({ { "T3", font } }) },
                                                              { "ExtGState", Documents::createDictionaryObject({ { "GSk", Helper::createState({ { "ca", PDFObject::createReal(0.5) },
                                                                                                                                               { "TK", PDFObject::createBool(isKnockout) } }) } }) } });
        const QImage image = Helper::render(document);
        const QColor single = Helper::at(image, 40, 100);
        const QColor overlap = Helper::at(image, 95, 100);
        const double overlapGreen = isKnockout ? 0.5 : 0.25;
        QVERIFY2(Helper::isColor(single, 1, 0.5, 0.5), Helper::describe(single, 1, 0.5, 0.5, std::nullopt).constData());
        QVERIFY2(Helper::isColor(overlap, 1, overlapGreen, overlapGreen), Helper::describe(overlap, 1, overlapGreen, overlapGreen, std::nullopt).constData());
    }
}

void TransparencyRendererTest::repeatedSoftMask_data()
{
    QTest::addColumn<QByteArray>("mask");           // The content of the group of the luminosity mask /MASK
    QTest::addColumn<QByteArray>("content");        // LEFT and RIGHT paint a half of the page by red
    QTest::addColumn<double>("left");               // The luminosity of the mask
    QTest::addColumn<double>("right");
    QTest::addColumn<int>("drawnMaskCount");

    const QByteArray fill = "0 0 200 200 re f";
    const QByteArray stroke = "200 w 100 0 m 100 200 l S";
    QTest::newRow("fill color") << fill << QByteArray("0.2 g /MASK gs LEFT 0.8 g /MASK gs RIGHT") << 0.2 << 0.8 << 2;
    QTest::newRow("stroke color") << stroke << QByteArray("0.2 G /MASK gs LEFT 0.8 G /MASK gs RIGHT") << 0.2 << 0.8 << 2;
    QTest::newRow("color space") << fill << QByteArray("0.2 g /MASK gs LEFT 0.8 0.8 0.8 rg /MASK gs RIGHT") << 0.2 << 0.8 << 2;
    QTest::newRow("the same color") << fill << QByteArray("0.2 g /MASK gs LEFT 0.2 g /MASK gs RIGHT") << 0.2 << 0.2 << 1;
    // What the mask does not use does not matter
    QTest::newRow("own color") << QByteArray("0.6 g " + fill) << QByteArray("0.2 g 0.2 G /MASK gs LEFT 0.8 g 0.8 G /MASK gs RIGHT") << 0.6 << 0.6 << 1;
    QTest::newRow("parameters of the transparency") << fill << QByteArray("0.2 g /ALPHA gs /MASK gs /OPAQUE gs LEFT 0.2 g /MASK gs RIGHT") << 0.2 << 0.2 << 1;
    QTest::newRow("color inherited by a stencil mask") << QByteArray("200 0 0 200 0 0 cm BI /IM true /W 1 /H 1 /BPC 1 ID " + QByteArray(1, '\0') + " EI") << QByteArray("0.2 g /MASK gs LEFT 0.8 g /MASK gs RIGHT") << 0.2 << 0.8 << 2;
    // 8.6.6.4: nothing is painted by /None
    QTest::newRow("color space /None") << fill << QByteArray("/NONE cs 1 scn /MASK gs LEFT 0.8 g /MASK gs RIGHT") << 0.0 << 0.8 << 2;
    QTest::newRow("stencil mask and /None") << QByteArray("200 0 0 200 0 0 cm BI /IM true /W 1 /H 1 /BPC 1 ID " + QByteArray(1, '\0') + " EI") << QByteArray("/NONE cs 1 scn /MASK gs LEFT 0.8 g /MASK gs RIGHT") << 0.0 << 0.8 << 2;
    QTest::newRow("pattern") << fill << QByteArray("/Pattern cs /WHITE scn /MASK gs LEFT 0.8 g /MASK gs RIGHT") << 1.0 << 0.8 << 2;
    QTest::newRow("stroking pattern") << stroke << QByteArray("/Pattern CS /WHITE SCN /MASK gs LEFT 0.8 G /MASK gs RIGHT") << 1.0 << 0.8 << 2;
    QTest::newRow("line width") << QByteArray("1 G 0 100 m 200 100 l S") << QByteArray("10 w /MASK gs LEFT 190 w /MASK gs RIGHT") << 0.0 << 1.0 << 2;
    QTest::newRow("matrix") << QByteArray("1 g 0 0 200 100 re f") << QByteArray("/MASK gs LEFT q 1 0 0 1 0 100 cm /MASK gs 1 0 0 1 0 -100 cm RIGHT Q") << 0.0 << 1.0 << 2;
    // The mask inside of the mask inherits the color of the page through it
    QTest::newRow("color of a mask inside") << QByteArray("/INNER gs 1 g " + fill) << QByteArray("0.2 g /MASK gs LEFT 0.8 g /MASK gs RIGHT") << 0.2 << 0.8 << 2;
    QTest::newRow("own color for a mask inside") << QByteArray("0.6 g 0.6 G /INNER gs 1 g " + fill) << QByteArray("0.2 g /MASK gs LEFT 0.8 g /MASK gs RIGHT") << 0.6 << 0.6 << 1;
    // The mask is saved and restored with the graphic state
    QTest::newRow("restored mask") << fill << QByteArray("0.2 g /MASK gs q 0.8 g /MASK gs RIGHT Q LEFT") << 0.2 << 0.8 << 2;
    QTest::newRow("restored mask again") << fill << QByteArray("0.2 g /MASK gs q 0.8 g /MASK gs RIGHT Q /MASK gs LEFT") << 0.2 << 0.8 << 2;
    QTest::newRow("in a form") << fill << QByteArray("0.2 g /MASK gs LEFT 0.8 g /FORM Do") << 0.2 << 0.8 << 2;
    QTest::newRow("in a form, the same state") << fill << QByteArray("0.2 g /MASK gs LEFT 0.2 g /FORM Do") << 0.2 << 0.2 << 1;
    QTest::newRow("no mask between") << fill << QByteArray("0.2 g /MASK gs LEFT /NOMASK gs 0.2 g /MASK gs RIGHT") << 0.2 << 0.2 << 1;
    QTest::newRow("no mask") << fill << QByteArray("0.2 g /MASK gs LEFT /NOMASK gs RIGHT") << 0.2 << 1.0 << 1;
    // The clip of the moment of gs does not belong to the mask
    QTest::newRow("clip") << QByteArray("/Pattern cs /WHITE scn " + fill) << QByteArray("q 0 0 10 10 re W n /MASK gs Q /MASK gs LEFT RIGHT") << 1.0 << 1.0 << 1;
    QTest::newRow("singular matrix") << QByteArray("1 g " + fill) << QByteArray("q 1 1 1 1 0 0 cm /MASK gs Q /MASK gs LEFT RIGHT") << 1.0 << 1.0 << 1;
    // Pages set the same mask again and again
    QTest::newRow("repeated") << fill << QByteArray("0.2 g " + QByteArray("/MASK gs ").repeated(1000) + "LEFT RIGHT") << 0.2 << 0.2 << 1;
    QTest::newRow("repeated after a color") << fill << QByteArray(QByteArray("0.2 g /MASK gs 1 0 0 rg ").repeated(1000) + "LEFT RIGHT") << 0.2 << 0.2 << 1;
    QTest::newRow("repeated in q and Q") << fill << QByteArray("0.2 g " + QByteArray("q /MASK gs Q ").repeated(1000) + "/MASK gs LEFT RIGHT") << 0.2 << 0.2 << 1;
}

void TransparencyRendererTest::repeatedSoftMask()
{
    // 11.6.5.1, 11.6.6: the content of the group of a soft mask inherits the graphic state of the moment, when gs has set the mask. The page
    // is painted by red through the mask of the luminosity m over the white paper: (1, 1 - m, 1 - m).
    QFETCH(QByteArray, mask);
    QFETCH(QByteArray, content);
    QFETCH(double, left);
    QFETCH(double, right);
    QFETCH(int, drawnMaskCount);

    pdftest::RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    mask.replace("/INNER", page.addMaskState(page.createSoftMask("Luminosity", page.addGroup("0 0 200 200 re f", true, false, "/DeviceRGB"))));
    const QByteArray white = page.addTilingPattern("1 g 0 0 20 20 re f", QRectF(0, 0, 20, 20), 20, 20);
    mask.replace("/WHITE", white);

    // The wrong /BC is an error each time, when the mask is drawn. The black backdrop is used in its place.
    const QByteArray maskState = page.addMaskState(page.createSoftMask("Luminosity", page.addGroup(mask, true, false, "/DeviceRGB"), "/BC [1]"));
    const QByteArray paintRight = "1 0 0 rg 100 0 100 200 re f ";
    content.replace("/FORM", page.addForm(maskState + " gs " + paintRight));
    content.replace("/MASK", maskState).replace("LEFT", "1 0 0 rg 0 0 100 200 re f ").replace("RIGHT", paintRight).replace("/WHITE", white);
    content.replace("/NOMASK", page.addState("/SMask /None")).replace("/ALPHA", page.addState("/ca 0.5 /CA 0.5 /BM /Multiply")).replace("/OPAQUE", page.addState("/ca 1 /CA 1 /BM /Normal"));
    content.replace("/NONE", page.addColorSpace(pdftest::RasterTestPage::createSeparation("None", "/DeviceGray", { 1 }, { 0 })));
    page.add(content);

    QStringList errors;
    const QImage image = Helper::render(page.build(), true, &errors);
    const QColor leftColor = Helper::at(image, 50, 150);
    const QColor rightColor = Helper::at(image, 150, 150);
    QVERIFY2(Helper::isColor(leftColor, 1, 1 - left, 1 - left), Helper::describe(leftColor, 1, 1 - left, 1 - left, std::nullopt).constData());
    QVERIFY2(Helper::isColor(rightColor, 1, 1 - right, 1 - right), Helper::describe(rightColor, 1, 1 - right, 1 - right, std::nullopt).constData());
    QCOMPARE(errors.count("Invalid backdrop color of soft mask - it has 1 components, the color space of the group has 3."), drawnMaskCount);
}

void TransparencyRendererTest::repeatedSoftMaskOfColorSpaces()
{
    // 8.6.5.6: /CS of the group of the mask is remapped by the resources of the mask; without them by those of the content, which sets it. So
    // the page and the form with another /DefaultRGB have two masks.
    for (const bool isOwnResources : { true, false })
    {
        pdftest::RasterTestPage page;
        page.setGroup("/CS /DeviceRGB");
        const QByteArray group = page.addStream(QByteArray("/Subtype /Form /BBox [0 0 200 200] /Group << /S /Transparency /I true /CS /DeviceRGB >>") + (isOwnResources ? " /Resources << >>" : ""), "1 g 0 0 200 200 re f");
        const QByteArray state = page.addObject("<< /SMask << /S /Luminosity /G " + group + " /BC [1] >> >>");
        const QByteArray form = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 200 200] /Resources << /ExtGState << /M " + state +
                                                                          " >> /ColorSpace << /DefaultRGB [/CalRGB << /WhitePoint [0.95 1 1.09] >>] >> >>", "/M gs 0 0 9 9 re f"));
        page.add(page.addResource("ExtGState", state) + " gs 0 0 9 9 re f " + form + " Do");
        QStringList errors;
        Helper::render(page.build(), true, &errors);
        QCOMPARE(errors.count("Invalid backdrop color of soft mask - it has 1 components, the color space of the group has 3."), isOwnResources ? 1 : 2);
    }
}

void TransparencyRendererTest::inheritedState()
{
    // Each parameter, which has an effect on the content of a soft mask, makes another state (11.6.6). The parameters of the transparency
    // begin with their initial values and the colors are compared apart.
    using State = PDFPageContentProcessorState;
    PDFDocumentBuilder builder;
    const PDFObject fontObject = Helper::addSquareFont(&builder);
    const PDFDocument document = builder.build();
    const PDFFontPointer font = PDFFont::createFont(fontObject, "Font", &document);
    const std::vector<std::pair<const char*, std::function<void(State&)>>> inherited = {
        { "line width", [](State& state) { state.setLineWidth(2.0); } },
        { "line cap", [](State& state) { state.setLineCapStyle(Qt::RoundCap); } },
        { "line join", [](State& state) { state.setLineJoinStyle(Qt::RoundJoin); } },
        { "miter limit", [](State& state) { state.setMitterLimit(2.0); } },
        { "dash", [](State& state) { state.setLineDashPattern(PDFLineDashPattern({ 1.0, 2.0 }, 0.0)); } },
        { "intent", [](State& state) { state.setRenderingIntent(RenderingIntent::Saturation); } },
        { "black point compensation", [](State& state) { state.setBlackPointCompensationMode(BlackPointCompensationMode::ON); } },
        { "alpha is shape", [](State& state) { state.setAlphaIsShape(true); } },
        { "overprint", [](State& state) { state.setOverprintMode(PDFOverprintMode{ false, true, 1 }); } },
        { "character spacing", [](State& state) { state.setTextCharacterSpacing(1.0); } },
        { "word spacing", [](State& state) { state.setTextWordSpacing(1.0); } },
        { "horizontal scaling", [](State& state) { state.setTextHorizontalScaling(50.0); } },
        { "leading", [](State& state) { state.setTextLeading(1.0); } },
        { "font", [&font](State& state) { state.setTextFont(font); } },
        { "font size", [](State& state) { state.setTextFontSize(5.0); } },
        { "text rendering mode", [](State& state) { state.setTextRenderingMode(TextRenderingMode::Stroke); } },
        { "text rise", [](State& state) { state.setTextRise(1.0); } },
        { "text knockout", [](State& state) { state.setTextKnockout(false); } }
    };
    const std::vector<std::pair<const char*, std::function<void(State&)>>> others = {
        { "matrix", [](State& state) { state.setCurrentTransformationMatrix(QTransform(2, 0, 0, 2, 0, 0)); } },
        { "fill color", [](State& state) { state.setFillColor(Qt::red, PDFColor(1.0f)); } },
        { "stroke color", [](State& state) { state.setStrokeColor(Qt::red, PDFColor(1.0f)); } },
        { "alpha", [](State& state) { state.setAlphaFilling(0.5); state.setAlphaStroking(0.5); } },
        { "blend mode", [](State& state) { state.setBlendMode(BlendMode::Multiply); } },
        { "clip", [](State& state) { state.setClippingArea(QRectF(0, 0, 1, 1)); } }
    };

    const State state;
    QVERIFY(state.isSoftMaskContentStateEqual(State()));
    for (const auto& [name, change] : inherited)
    {
        State changedState;
        change(changedState);
        QVERIFY2(!state.isSoftMaskContentStateEqual(changedState) && changedState.isSoftMaskContentStateEqual(State(changedState)), name);
    }
    for (const auto& [name, change] : others)
    {
        State changedState;
        change(changedState);
        QVERIFY2(state.isSoftMaskContentStateEqual(changedState), name);
    }
}

QTEST_MAIN(TransparencyRendererTest)

#include "tst_transparencyrenderertest.moc"
