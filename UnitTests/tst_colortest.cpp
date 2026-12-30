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

// PDFColor, the color of any color space by value, and its limit of 32 components. The number of components is decided by the document
// in several places: in the color spaces (DeviceN alone or inside of another space), in the operands of scn, in /BC of a soft mask and
// in /Background of a shading. Each of them is tested with 31, 32 and 33 components, what is over the limit is refused with an error.

#include "rastertestpages.h"

#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdfdecodedimage.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfmeshqualitysettings.h"
#include "pdfoptionalcontent.h"
#include "pdfpagecontentprocessor.h"
#include "pdfpattern.h"
#include "pdfrasterscenerecorder.h"

#include <QTest>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <type_traits>
#include <vector>

using namespace pdf;
using namespace pdftest;

/// Remembers the colors of the painted paths
class ColorTestProcessor : public PDFPageContentProcessor
{
public:
    using PDFPageContentProcessor::PDFPageContentProcessor;

    std::vector<PDFColor> fillColors;
    std::vector<PDFColor> strokeColors;
    std::vector<PDFColorSpacePointer> fillColorSpaces;
    std::vector<PDFColorSpacePointer> strokeColorSpaces;

protected:
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override
    {
        Q_UNUSED(path);
        Q_UNUSED(stroke);
        Q_UNUSED(fill);
        Q_UNUSED(text);
        Q_UNUSED(fillRule);
        fillColors.push_back(getGraphicState()->getFillColorOriginal());
        strokeColors.push_back(getGraphicState()->getStrokeColorOriginal());
        fillColorSpaces.push_back(getGraphicState()->getFillColorSpacePointer());
        strokeColorSpaces.push_back(getGraphicState()->getStrokeColorSpacePointer());
    }
};

class ColorTest : public QObject
{
    Q_OBJECT

private slots:
    void construction();
    void changes();
    void unusedValues();
    void overLimit();
    void equality();
    void convertToColor();

    void colorSpaces_data();
    void colorSpaces();
    void iccBased_data();
    void iccBased();
    void operators_data();
    void operators();
    void sceneColorRange();
    void uncoloredPattern_data();
    void uncoloredPattern();
    void backdropColor_data();
    void backdropColor();
    void shadingBackground_data();
    void shadingBackground();
    void images_data();
    void images();

private:
    static constexpr int LIMIT = 32;

    static void addCounts();

    /// All items behind the components are zero
    static bool isRestZero(const PDFColor& color);

    /// The tint of the colorant \p index: different for each one, a multiple of 1 / 64
    static double getTint(int index) { return (index + 1) / 64.0; }

    /// The tints of all colorants, with a space behind each one
    static QByteArray getTints(int count);

    /// The mean of the tints
    static double getMeanTint(int count) { return (count + 1) / 128.0; }

    /// [/DeviceN [/Ink0 ... ] /DeviceGray f]: the gray is the mean of the tints, so it depends on each of them
    static QByteArray createDeviceN(RasterTestPage& page, int count, const QByteArray& attributes = QByteArray());

    /// Copies one number to \p count numbers
    static QByteArray createCopyFunction(RasterTestPage& page, int count);

    /// The space of the resources of the page
    static PDFColorSpacePointer getColorSpace(const PDFDocument& document, const QByteArray& name);

    static PDFRasterScenePointer record(const PDFDocument& document, QList<PDFRenderError>* errors);
};

void ColorTest::addCounts()
{
    QTest::addColumn<int>("count");
    for (const int count : { LIMIT - 1, LIMIT, LIMIT + 1 })
    {
        QTest::addRow("%d", count) << count;
    }
}

bool ColorTest::isRestZero(const PDFColor& color)
{
    for (size_t i = color.size(); i < PDFColor::MAXIMUM_SIZE; ++i)
    {
        if (color.getValues()[i] != 0.0f)
        {
            return false;
        }
    }
    return true;
}

QByteArray ColorTest::getTints(int count)
{
    QByteArray result;
    for (int i = 0; i < count; ++i)
    {
        result += RasterTestPage::number(getTint(i)) + " ";
    }
    return result;
}

QByteArray ColorTest::createDeviceN(RasterTestPage& page, int count, const QByteArray& attributes)
{
    QByteArray names;
    for (int i = 0; i < count; ++i)
    {
        names += "/Ink" + QByteArray::number(i) + " ";
    }
    const QByteArray function = page.addStream("/FunctionType 4 /Domain [" + QByteArray("0 1 ").repeated(count) + "] /Range [0 1]", "{ " + QByteArray("add ").repeated(count - 1) + QByteArray::number(count) + " div }");
    return "[/DeviceN [" + names + "] /DeviceGray " + function + " " + attributes + "]";
}

QByteArray ColorTest::createCopyFunction(RasterTestPage& page, int count)
{
    return page.addStream("/FunctionType 4 /Domain [0 1] /Range [" + QByteArray("0 1 ").repeated(count) + "]", "{ " + QByteArray("dup ").repeated(count - 1) + "}");
}

PDFColorSpacePointer ColorTest::getColorSpace(const PDFDocument& document, const QByteArray& name)
{
    const PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
    const PDFDictionary* spaces = document.getDictionaryFromObject(resources->get("ColorSpace"));
    return PDFAbstractColorSpace::createColorSpace(spaces, &document, nullptr, document.getObject(spaces->get(name.mid(1))));
}

PDFRasterScenePointer ColorTest::record(const PDFDocument& document, QList<PDFRenderError>* errors)
{
    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    return PDFRasterSceneRecorder::record(document.getCatalog()->getPage(0), &document, &fontCache, nullptr, &cms, &activity, nullptr, errors);
}

void ColorTest::construction()
{
    // The limit of the format (ISO 32000-2, Annex C)
    QCOMPARE(PDFColor::MAXIMUM_SIZE, size_t(LIMIT));

    const PDFColor empty;
    QCOMPARE(empty.size(), size_t(0));
    QVERIFY(empty.empty());
    QVERIFY(isRestZero(empty));

    const PDFColor gray(0.25f);
    QCOMPARE(gray.size(), size_t(1));
    QVERIFY(!gray.empty());
    QCOMPARE(gray[0], 0.25f);
    QCOMPARE(gray.back(), 0.25f);
    QVERIFY(isRestZero(gray));

    const PDFColor color(1.0f, 2.0f, 3.0f, 4.0f, 5.0f);
    QCOMPARE(color.size(), size_t(5));
    for (size_t i = 0; i < color.size(); ++i)
    {
        QCOMPARE(color[i], float(i + 1));
        QCOMPARE(color.getValues()[i], float(i + 1));
    }
    QCOMPARE(color.get<0>(), 1.0f);
    QCOMPARE(color.get<4>(), 5.0f);
    QCOMPARE(color.back(), 5.0f);
    QVERIFY(isRestZero(color));

    // A color has no memory of its own, so it can be copied as bytes also with many components
    QVERIFY(std::is_trivially_copyable_v<PDFColor>);
    QVERIFY(sizeof(PDFColor) <= (LIMIT + 1) * sizeof(float));
}

void ColorTest::changes()
{
    PDFColor color;
    for (int i = 0; i < LIMIT; ++i)
    {
        color.push_back(float(i + 1));
        QCOMPARE(color.size(), size_t(i + 1));
        QCOMPARE(color.back(), float(i + 1));
        QVERIFY(isRestZero(color));
    }
    for (int i = 0; i < LIMIT; ++i)
    {
        QCOMPARE(color[size_t(i)], float(i + 1));
    }

    color[LIMIT - 1] = 100.0f;
    color.get<1>() = 200.0f;
    QCOMPARE(color.back(), 100.0f);
    QCOMPARE(color[1], 200.0f);

    const PDFColor copy = color;
    color.pop_back();
    QCOMPARE(color.size(), size_t(LIMIT - 1));
    QCOMPARE(color.back(), float(LIMIT - 1));
    QCOMPARE(copy.size(), size_t(LIMIT));
    QCOMPARE(copy.back(), 100.0f);

    color.resize(LIMIT);
    QCOMPARE(color.size(), size_t(LIMIT));
    QCOMPARE(color.back(), 0.0f);
    QCOMPARE(color[LIMIT - 2], float(LIMIT - 1));

    color.resize(2);
    QCOMPARE(color.size(), size_t(2));
    QCOMPARE(color[0], 1.0f);
    QCOMPARE(color[1], 200.0f);

    color.clear();
    QVERIFY(color.empty());
    color.push_back(7.0f);
    QVERIFY(color == PDFColor(7.0f));
}

void ColorTest::unusedValues()
{
    PDFColor full;
    for (int i = 0; i < LIMIT; ++i)
    {
        full.push_back(float(i + 1));
    }

    for (int size = 0; size <= LIMIT; ++size)
    {
        PDFColor resized = full;
        resized.resize(size_t(size));
        QCOMPARE(resized.size(), size_t(size));
        QVERIFY(isRestZero(resized));

        // The removed components are not back
        resized.resize(LIMIT);
        for (int i = 0; i < LIMIT; ++i)
        {
            QCOMPARE(resized[size_t(i)], i < size ? float(i + 1) : 0.0f);
        }
    }

    PDFColor shortened = full;
    shortened.pop_back();
    QVERIFY(isRestZero(shortened));

    PDFColor cleared = full;
    cleared.clear();
    QVERIFY(isRestZero(cleared));

    // A longer color replaced by a shorter one
    PDFColor assigned = full;
    assigned = PDFColor(1.0f, 2.0f);
    QCOMPARE(assigned.size(), size_t(2));
    QVERIFY(isRestZero(assigned));
}

void ColorTest::overLimit()
{
#ifdef QT_NO_DEBUG
    // An error of the caller (an assertion stops a debug build): nothing is written out of the color
    struct
    {
        PDFColor color;
        std::array<float, 40> behind;
    } data;
    data.behind.fill(5.0f);

    PDFColor& color = data.color;
    color.pop_back();
    QVERIFY(color.empty());
    QCOMPARE(color.back(), 0.0f);

    for (int i = 0; i < LIMIT + 8; ++i)
    {
        color.push_back(float(i + 1));
    }
    QCOMPARE(color.size(), size_t(LIMIT));
    QCOMPARE(color.back(), float(LIMIT));

    color.resize(LIMIT + 8);
    QCOMPARE(color.size(), size_t(LIMIT));
    QCOMPARE(color.back(), float(LIMIT));

    color.clear();
    color.resize(std::numeric_limits<size_t>::max());
    QCOMPARE(color.size(), size_t(LIMIT));
    QCOMPARE(color.back(), 0.0f);

    QVERIFY(std::all_of(data.behind.cbegin(), data.behind.cend(), [](float value) { return value == 5.0f; }));
#else
    QSKIP("An assertion stops a debug build.");
#endif
}

void ColorTest::equality()
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    QVERIFY(PDFColor() == PDFColor());
    QVERIFY(PDFColor(1.0f, 2.0f) == PDFColor(1.0f, 2.0f));
    QVERIFY(PDFColor(1.0f, 2.0f) != PDFColor(1.0f, 3.0f));
    QVERIFY(PDFColor(1.0f, 2.0f) != PDFColor(3.0f, 2.0f));
    QVERIFY(PDFColor(0.0f) != PDFColor());
    QVERIFY(PDFColor(1.0f) != PDFColor(1.0f, 0.0f));
    QVERIFY(PDFColor(0.0f) == PDFColor(-0.0f));
    QVERIFY(PDFColor(nan) != PDFColor(nan));

    PDFColor left;
    left.resize(LIMIT);
    PDFColor right = left;
    QVERIFY(left == right);
    right[LIMIT - 1] = 1.0f;
    QVERIFY(left != right);
}

void ColorTest::convertToColor()
{
    std::vector<PDFReal> components;
    for (int i = 0; i < LIMIT; ++i)
    {
        components.push_back(getTint(i));
        const PDFColor color = PDFAbstractColorSpace::convertToColor(components);
        QCOMPARE(color.size(), size_t(i + 1));
        QCOMPARE(color.back(), float(getTint(i)));
    }
    components.push_back(0.5);
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFAbstractColorSpace::convertToColor(components));
}

void ColorTest::colorSpaces_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<int>("count");
    for (const char* kind : { "DeviceN", "NChannel", "alternate of Separation", "alternate of DeviceN", "base of Indexed", "base of Pattern", "process space", "colorant", "default space" })
    {
        for (const int count : { LIMIT - 1, LIMIT, LIMIT + 1 })
        {
            QTest::addRow("%s, %d", kind, count) << QString::fromLatin1(kind) << count;
        }
    }
}

void ColorTest::colorSpaces()
{
    QFETCH(QString, kind);
    QFETCH(int, count);

    // The space with the count of the components is used alone, or by another space
    RasterTestPage page;
    const QByteArray deviceN = createDeviceN(page, count);
    QByteArray text = deviceN;
    PDFColor color;
    double expectedGray = getMeanTint(count);
    if (kind == "DeviceN" || kind == "NChannel")
    {
        for (int i = 0; i < qMin(count, LIMIT); ++i)
        {
            color.push_back(float(getTint(i)));
        }
        if (kind == "NChannel")
        {
            text = createDeviceN(page, count, "<< /Subtype /NChannel >>");
        }
    }
    else if (kind == "alternate of Separation")
    {
        text = "[/Separation /Spot " + deviceN + " " + createCopyFunction(page, count) + "]";
        color = PDFColor(0.25f);
        expectedGray = 0.25;
    }
    else if (kind == "alternate of DeviceN")
    {
        text = "[/DeviceN [/Spot] " + deviceN + " " + createCopyFunction(page, count) + "]";
        color = PDFColor(0.25f);
        expectedGray = 0.25;
    }
    else if (kind == "base of Indexed")
    {
        // The second color of the table: 0, 1, ..., count - 1
        QByteArray table(count, '\xFF');
        for (int i = 0; i < count; ++i)
        {
            table.append(char(4 * i));
        }
        text = "[/Indexed " + deviceN + " 1 <" + table.toHex() + ">]";
        color = PDFColor(1.0f);
        expectedGray = 2.0 * (count - 1) / 255.0;
    }
    else if (kind == "base of Pattern")
    {
        text = "[/Pattern " + deviceN + "]";
    }
    else if (kind == "process space")
    {
        text = createDeviceN(page, 1, "<< /Subtype /NChannel /Process << /ColorSpace " + deviceN + " /Components [/Ink0] >> >>");
        color = PDFColor(0.25f);
        expectedGray = 0.25;
    }
    else if (kind == "colorant")
    {
        text = createDeviceN(page, 1, "<< /Subtype /NChannel /Colorants << /Ink0 " + deviceN + " >> >>");
        color = PDFColor(0.25f);
        expectedGray = 0.25;
    }
    else
    {
        QCOMPARE(kind, QString("default space"));
        page.setResource("ColorSpace", "DefaultGray", deviceN);
        text = "/DeviceGray";
        for (int i = 0; i < qMin(count, LIMIT); ++i)
        {
            color.push_back(float(getTint(i)));
        }
    }

    const QByteArray name = page.addColorSpace(text);
    const PDFDocument document = page.build();
    if (count > LIMIT)
    {
        QVERIFY_THROWS_EXCEPTION(PDFException, getColorSpace(document, name));
        return;
    }

    PDFColorSpacePointer colorSpace = getColorSpace(document, name);
    QVERIFY(colorSpace);
    if (kind == "base of Pattern")
    {
        colorSpace = colorSpace->asPatternColorSpace()->getUncoloredPatternColorSpace();
        color = colorSpace->getDefaultColorOriginal();
        expectedGray = 1.0;
    }
    QCOMPARE(colorSpace->getColorComponentCount(), color.size());

    // Every component has its place in the color, the initial value of a tint is 1 (8.6.6.5)
    const PDFColor defaultColor = colorSpace->getDefaultColorOriginal();
    QCOMPARE(defaultColor.size(), color.size());
    QVERIFY(isRestZero(defaultColor));
    if (kind != "base of Indexed")
    {
        for (size_t i = 0; i < defaultColor.size(); ++i)
        {
            QCOMPARE(defaultColor[i], 1.0f);
        }
    }

    PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    const QColor result = colorSpace->getCheckedColor(color, &cms, RenderingIntent::Perceptual, &reporter);
    QVERIFY2(std::abs(result.redF() - expectedGray) < 1.0 / 512.0, qPrintable(QString("%1, expected %2").arg(result.redF()).arg(expectedGray)));
    QCOMPARE(result.red(), result.green());
    QCOMPARE(result.red(), result.blue());
}

void ColorTest::iccBased_data()
{
    QTest::addColumn<int>("count");
    QTest::addColumn<bool>("isAlternate");
    QTest::addColumn<bool>("isValid");

    // /N is 1, 3 or 4 (8.6.5.5)
    QTest::newRow("N 1") << 1 << false << true;
    QTest::newRow("N 3") << 3 << false << true;
    QTest::newRow("N 4") << 4 << false << true;
    QTest::newRow("N 5") << 5 << false << false;
    QTest::newRow("N 31") << 31 << false << false;
    QTest::newRow("N 32") << 32 << false << false;
    QTest::newRow("N 33") << 33 << false << false;
    QTest::newRow("alternate 4") << 4 << true << true;
    QTest::newRow("alternate 5") << 5 << true << false;
    QTest::newRow("alternate 31") << 31 << true << false;
    QTest::newRow("alternate 32") << 32 << true << false;
    QTest::newRow("alternate 33") << 33 << true << false;
}

void ColorTest::iccBased()
{
    QFETCH(int, count);
    QFETCH(bool, isAlternate);
    QFETCH(bool, isValid);

    RasterTestPage page;
    const QByteArray alternate = isAlternate ? " /Alternate " + createDeviceN(page, count) : QByteArray();
    const QByteArray name = page.addColorSpace("[/ICCBased " + page.addStream("/N " + QByteArray::number(count) + alternate, "profile") + "]");
    const PDFDocument document = page.build();
    if (isValid)
    {
        const PDFColorSpacePointer colorSpace = getColorSpace(document, name);
        QCOMPARE(colorSpace->getColorComponentCount(), size_t(count));
        QCOMPARE(colorSpace->getDefaultColorOriginal().size(), size_t(count));
    }
    else
    {
        QVERIFY_THROWS_EXCEPTION(PDFException, getColorSpace(document, name));
    }
}

void ColorTest::operators_data()
{
    addCounts();
}

void ColorTest::operators()
{
    QFETCH(int, count);

    // The color of a refused space is not set, the current one stays
    RasterTestPage page;
    const QByteArray name = page.addColorSpace(createDeviceN(page, count));
    const QByteArray tints = getTints(count);
    page.add("0.5 g 0.75 G " + name + " cs 0 0 10 10 re f " + tints + "scn " + name + " CS " + tints + "SCN 0 0 10 10 re B "
             "0.25 g 0.5 G " + name + " cs " + tints + "sc " + name + " CS " + tints + "SC 0 0 10 10 re B");
    const PDFDocument document = page.build();

    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    ColorTestProcessor processor(document.getCatalog()->getPage(0), &document, &fontCache, nullptr, &cms, &activity, QTransform(), PDFMeshQualitySettings());
    const QList<PDFRenderError> errors = processor.processContents();
    QCOMPARE(processor.fillColors.size(), size_t(3));

    QList<PDFRenderError> sceneErrors;
    const PDFRasterScenePointer scene = record(document, &sceneErrors);
    QCOMPARE(scene->items.size(), size_t(3));

    const bool isValid = count <= LIMIT;
    QCOMPARE(errors.isEmpty(), isValid);
    QCOMPARE(sceneErrors.isEmpty(), isValid);
    if (!isValid)
    {
        QVERIFY(processor.fillColors[0] == PDFColor(0.5f));
        QVERIFY(processor.fillColors[1] == PDFColor(0.5f));
        QVERIFY(processor.strokeColors[1] == PDFColor(0.75f));
        QVERIFY(processor.fillColors[2] == PDFColor(0.25f));
        QVERIFY(processor.strokeColors[2] == PDFColor(0.5f));
        return;
    }

    PDFColor initial;
    PDFColor expected;
    for (int i = 0; i < count; ++i)
    {
        initial.push_back(1.0f);
        expected.push_back(float(getTint(i)));
    }
    QVERIFY(processor.fillColors[0] == initial);
    for (size_t i = 1; i < 3; ++i)
    {
        QVERIFY(processor.fillColors[i] == expected);
        QVERIFY(processor.strokeColors[i] == expected);

        // The scene has the same components
        for (const PDFRasterPaint* paint : { &scene->items[i].fill, &scene->items[i].strokePaint })
        {
            QCOMPARE(paint->color.size(), size_t(count));
            for (int j = 0; j < count; ++j)
            {
                QCOMPARE(paint->color[size_t(j)], float(getTint(j)));
            }
        }
    }
}

void ColorTest::sceneColorRange()
{
    // The components of a scene are at most a million on both sides, far out of the range of every color space
    RasterTestPage page;
    page.add("-20000000 0.5 20000000 rg 0 0 10 10 re f");
    const PDFDocument document = page.build();
    QList<PDFRenderError> errors;
    const PDFRasterScenePointer scene = record(document, &errors);
    QVERIFY(errors.isEmpty());
    QCOMPARE(scene->items.size(), size_t(1));
    QVERIFY(scene->items.front().fill.color == PDFRasterColor(-1.0e6f, 0.5f, 1.0e6f));
}

void ColorTest::uncoloredPattern_data()
{
    QTest::addColumn<int>("count");
    QTest::addColumn<bool>("isStroke");
    for (const int count : { LIMIT - 1, LIMIT, LIMIT + 1 })
    {
        QTest::addRow("fill, %d", count) << count << false;
        QTest::addRow("stroke, %d", count) << count << true;
    }
}

void ColorTest::uncoloredPattern()
{
    QFETCH(int, count);
    QFETCH(bool, isStroke);

    // The number of the operands is not compared with the space, before the pattern is painted. A refused operator sets no pattern, which
    // is the second error.
    const bool isValid = count <= LIMIT;
    RasterTestPage page;
    const QByteArray pattern = page.addTilingPattern("0 0 10 10 re f", QRectF(0, 0, 10, 10), 10, 10, QTransform(), false);
    const QByteArray name = page.addColorSpace("[/Pattern " + createDeviceN(page, qMin(count, LIMIT)) + "]");
    page.add(name + (isStroke ? " CS " : " cs ") + getTints(count) + pattern + (isStroke ? " SCN" : " scn") + " 20 20 30 30 re " + (isStroke ? "S" : "f"));
    const PDFDocument document = page.build();

    QList<PDFRenderError> errors;
    const PDFRasterScenePointer scene = record(document, &errors);
    QCOMPARE(errors.size(), isValid ? 0 : 2);
    QCOMPARE(scene->tilings.size(), isValid ? size_t(1) : size_t(0));
    if (isValid)
    {
        const PDFRasterGroup& cell = scene->groups[size_t(scene->tilings.front().cell)];
        const PDFRasterPaint& paint = scene->items[size_t(cell.items.front())].fill;
        QCOMPARE(paint.color.size(), size_t(count));
        for (int i = 0; i < count; ++i)
        {
            QCOMPARE(paint.color[size_t(i)], float(getTint(i)));
        }
    }
    else
    {
        QVERIFY2(errors.front().message.contains("33") && errors.front().message.contains("32"), qPrintable(errors.front().message));
    }
}

void ColorTest::backdropColor_data()
{
    addCounts();
    QTest::newRow("3") << 3;
}

void ColorTest::backdropColor()
{
    QFETCH(int, count);

    // A blending space has at most four components, so each of the long colors is wrong: the mask is used with the default backdrop,
    // which is black, and the error is reported
    RasterTestPage page;
    const QByteArray group = page.addGroup("1 g 0 0 100 100 re f", true, false, "/DeviceRGB");
    const QByteArray state = page.addMaskState(page.createSoftMask("Luminosity", group, "/BC [" + getTints(count) + "]"));
    page.add(state + " gs 0 0 50 50 re f");
    const PDFDocument document = page.build();

    QList<PDFRenderError> errors;
    const PDFRasterScenePointer scene = record(document, &errors);
    QCOMPARE(scene->softMasks.size(), size_t(1));
    QCOMPARE(scene->items[size_t(scene->groups.front().items.front())].state.softMask, 0);

    const PDFColor& backdrop = scene->softMasks.front().backdrop;
    if (count == 3)
    {
        QVERIFY(errors.isEmpty());
        QVERIFY(backdrop == PDFColor(float(getTint(0)), float(getTint(1)), float(getTint(2))));
    }
    else
    {
        QCOMPARE(errors.size(), 1);
        QVERIFY2(errors.front().message.contains(QString::number(count)), qPrintable(errors.front().message));
        QCOMPARE(errors.front().message.contains("group has 3"), count <= LIMIT);
        QVERIFY(backdrop.empty() || backdrop == PDFColor(0.0f, 0.0f, 0.0f));
    }
}

void ColorTest::shadingBackground_data()
{
    QTest::addColumn<int>("count");
    QTest::addColumn<int>("backgroundCount");
    QTest::addColumn<bool>("isValid");
    QTest::newRow("31") << 31 << 31 << true;
    QTest::newRow("32") << 32 << 32 << true;
    QTest::newRow("space over the limit") << 33 << 33 << false;
    QTest::newRow("background over the limit") << 32 << 33 << false;
    QTest::newRow("short background") << 32 << 31 << false;
    QTest::newRow("no background") << 32 << 0 << true;
}

void ColorTest::shadingBackground()
{
    QFETCH(int, count);
    QFETCH(int, backgroundCount);
    QFETCH(bool, isValid);

    // The function gives the parameter for all components
    RasterTestPage page;
    const QByteArray background = backgroundCount > 0 ? "/Background [" + getTints(backgroundCount) + "]" : QByteArray();
    const QByteArray name = page.addShadingPattern("/ShadingType 2 /ColorSpace " + createDeviceN(page, count) + " /Coords [0 0 100 0] /Function " + createCopyFunction(page, count) + " " + background);
    const PDFDocument document = page.build();
    const PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
    const PDFObject& object = document.getDictionaryFromObject(resources->get("Pattern"))->get(name.mid(1));

    PDFCMSGeneric cms;
    PDFRenderErrorReporterDummy reporter;
    auto create = [&]() { return PDFPattern::createPattern(nullptr, &document, nullptr, object, &cms, RenderingIntent::Perceptual, &reporter); };
    if (!isValid)
    {
        QVERIFY_THROWS_EXCEPTION(PDFException, create());
        return;
    }

    const PDFPatternPtr pattern = create();
    const PDFShadingPattern* shading = pattern->getShadingPattern();
    QVERIFY(shading);
    const PDFColor& color = shading->getOriginalBackgroundColor();
    QCOMPARE(color.size(), size_t(backgroundCount));
    for (int i = 0; i < backgroundCount; ++i)
    {
        QCOMPARE(color[size_t(i)], float(getTint(i)));
    }
    QCOMPARE(shading->getBackgroundColor().isValid(), backgroundCount > 0);
    if (backgroundCount > 0)
    {
        QVERIFY(std::abs(shading->getBackgroundColor().redF() - getMeanTint(count)) < 1.0 / 512.0);
    }

    // All components in the middle of the shading
    const std::unique_ptr<PDFShadingSampler> sampler(shading->createSampler(QTransform()));
    std::vector<PDFColorComponent> sample(size_t(count), -1.0f);
    QVERIFY(sampler->sample(QPointF(25, 10), PDFColorBuffer(sample.data(), sample.size()), 0));
    for (const PDFColorComponent component : sample)
    {
        QVERIFY(std::abs(component - 0.25f) < 1e-6f);
    }
}

void ColorTest::images_data()
{
    addCounts();
}

void ColorTest::images()
{
    QFETCH(int, count);

    // Two pixels, the samples of the second one are 0, 4, 8, ...
    RasterTestPage page;
    QByteArray samples(count, '\xFF');
    for (int i = 0; i < count; ++i)
    {
        samples.append(char(4 * i));
    }
    const QByteArray name = page.addResource("XObject", page.addStream("/Subtype /Image /Width 2 /Height 1 /BitsPerComponent 8 /ColorSpace " + createDeviceN(page, count), samples));
    page.add("q 20 0 0 10 0 0 cm " + name + " Do Q 0 0 10 10 re f");
    const PDFDocument document = page.build();

    QList<PDFRenderError> errors;
    const PDFRasterScenePointer scene = record(document, &errors);
    const bool isValid = count <= LIMIT;
    QCOMPARE(errors.size(), isValid ? 0 : 1);
    QCOMPARE(scene->images.size(), isValid ? size_t(1) : size_t(0));
    QCOMPARE(scene->items.size(), isValid ? size_t(2) : size_t(1));
    if (isValid)
    {
        const PDFDecodedImage& recorded = *scene->images.front();
        QCOMPARE(recorded.getColorSpace()->getColorComponentCount(), size_t(count));
        PDFCMSGeneric cms;
        PDFRenderErrorReporterDummy reporter;
        const QImage picture = recorded.getColorSpace()->getImage(recorded.getImageData(), recorded.getMaskData(), &cms, recorded.getRenderingIntent(), &reporter, nullptr);
        QCOMPARE(picture.size(), QSize(2, 1));
        QCOMPARE(qRed(picture.pixel(0, 0)), 255);
        QVERIFY(std::abs(qRed(picture.pixel(1, 0)) - 2 * (count - 1)) <= 1);
    }
}

QTEST_MAIN(ColorTest)

#include "tst_colortest.moc"
