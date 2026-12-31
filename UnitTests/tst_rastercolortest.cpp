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

#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfdocument.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfparser.h"
#include "pdfrastercolors.h"
#include "pdfrasterdrawlist.h"
#include "pdfrastersink.h"
#include "pdftilerenderer.h"
#include "rastertestdrawer.h"
#include "rastertestpages.h"
#include "rastertesttree.h"

#include <QtTest>

#include <lcms2.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <utility>
#include <vector>

using namespace pdftest;

/// Overprint, spot inks and conversions of colors of the new transparency renderer. The expected values are computed from ISO 32000-2: 8.6.5
/// to 8.6.7, 10.4.2, 11.6.6 and 11.7.
class RasterColorTest : public QObject
{
    Q_OBJECT

private slots:
    void overprintTable_data();
    void overprintTable();
    void overprintOfOtherOperation();
    void overprintInBlendModes_data();
    void overprintInBlendModes();
    void overprintInNonseparableModes_data();
    void overprintInNonseparableModes();
    void overprintInGroups();
    void overprintOfGroupIsIgnored();
    void overprintOfTilingPattern();
    void overprintOfFillAndStroke();
    void overprintOfOverlappingGlyphs();
    void overprintSwitchedOff();
    void sourceWithPaintedComponents();
    void stencilWithConstantColor();
    void inksOfList();
    void tints_data();
    void tints();
    void convertedRows();
    void convertedRowsOfManyColors();
    void convertedRowsInUsedMemory();
    void convertedGroup_data();
    void convertedGroup();
    void groupOutOfGamut();
    void groupsWithoutProfiles();
    void objectsWithoutProfiles();
    void numbersOutOfRange();
    void zeroComponents();
    void effectiveSpaces();
    void deviceSpaceOfGroup();
    void defaultSpaceIsSpaceOfGroup_data();
    void defaultSpaceIsSpaceOfGroup();
    void overprintModeWithDefaultCmyk();
    void equalProfiles();
    void equalSpaces();
    void rangeOfGroupSpace_data();
    void rangeOfGroupSpace();
    void labProfile_data();
    void labProfile();
    void labProfileOfGroup();
    void brokenProfile();
    void nearestValidColors_data();
    void nearestValidColors();
    void nearestValidColorsOfPage();
    void inkInGroupOfOtherSpace();
    void blackPointCompensation_data();
    void blackPointCompensation();
    void kindsOfSpaces();
    void contentFilter_data();
    void contentFilter();
    void filterOfSoftMask();
    void filterOfWrongIndices();
    void stencilWithoutPattern_data();
    void stencilWithoutPattern();

private:
    using Node = RasterTestTreeNode;
    using Model = RasterColorSpace::Model;
    using Mask = pdf::PDFRasterComponents::Mask;
    using Settings = pdf::PDFRasterDrawListSettings;
    using Filter = pdf::PDFRasterContentFilter;
    using Conversion = pdf::PDFRasterObjectColorConversion;
    using Values = std::vector<double>;

    static constexpr int SPOT = pdf::PDFRasterComponents::MAXIMUM_PROCESS;

    /// The process inks and Orange of the backdrop
    static const Values& getBackdrop()
    {
        static const Values backdrop = { 0.2, 0.4, 0.6, 0.8, 0.6 };
        return backdrop;
    }

    /// A page in DeviceCMYK completely covered by the backdrop
    static void addBackdrop(RasterTestPage& page)
    {
        page.setGroup("/CS /DeviceCMYK");
        const QByteArray space = page.addColorSpace(page.createDeviceN({ "Cyan", "Magenta", "Yellow", "Black", "Orange" }, std::vector<Values>(5, Values(4, 0.0))));
        page.add(space + " cs " + RasterTestPage::numbers(getBackdrop()) + " scn 0 0 200 200 re f ");
    }

    static RasterTestImage draw(RasterTestPage& page, const RasterTestDrawOptions& options)
    {
        static const RasterTestTileDrawer drawer(RasterTestImage::Kind::PageGroup);
        return drawer.draw(page.build(), 0, options);
    }

    static RasterTestImage draw(RasterTestPage& page)
    {
        RasterTestDrawOptions options;
        options.spotInks = { "Orange" };
        return draw(page, options);
    }

    /// Compares the channels at the pixel, an empty text is a success
    static QString compare(const RasterTestImage& image, int x, int y, const Values& expected, double tolerance = 2.0e-6)
    {
        if (!image.isValid() || !image.errors.empty() || size_t(image.channels.size()) < expected.size())
        {
            return "Nothing was drawn: " + image.errors.join("; ");
        }
        for (size_t i = 0; i < expected.size(); ++i)
        {
            const double value = double(image.getValue(x, y, qsizetype(i)));
            if (!(std::abs(value - expected[i]) <= tolerance))
            {
                return QString("%1: %2, expected %3").arg(QString::fromLatin1(image.channels[qsizetype(i)])).arg(value, 0, 'g', 8).arg(expected[i], 0, 'g', 8);
            }
        }
        return QString();
    }

    /// A color of the table: its space, its components, and what it paints
    struct TableColor
    {
        QByteArray name;
        QByteArray space;
        Values color;
        Values tints;               ///< Of the process inks and Orange
        int painted = 0;            ///< Components specified by the space, as bits
        int paintedMode1 = 0;       ///< The same for OPM 1, if the color is the current color
        bool isSampled = true;      ///< Can it be the color of an image and of a shading?
    };

    static std::vector<TableColor> getTableColors(RasterTestPage& page)
    {
        // Table 146, and 8.6.7 for OPM 1: only the row "DeviceCMYK, specified directly" depends on it
        const auto separation = [](const QByteArray& name, const Values& fullTint) { return RasterTestPage::createSeparation(name, "/DeviceCMYK", { 0, 0, 0, 0 }, fullTint); };
        std::vector<TableColor> colors = {
            { "DeviceCMYK", "/DeviceCMYK", { 0.2, 0, 0.8, 0 }, { 0.2, 0, 0.8, 0, 0 }, 0x0F, 0x05 },
            { "DeviceCMYK, all zero", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0, 0, 0, 0 }, 0x0F, 0x00 },
            { "DeviceCMYK, no zero", "/DeviceCMYK", { 0.2, 0.4, 0.6, 0.2 }, { 0.2, 0.4, 0.6, 0.2, 0 }, 0x0F, 0x0F },
            // 10.4.2.3: K = 1 - gray
            { "DeviceGray", "/DeviceGray", { 0.8 }, { 0, 0, 0, 0.2, 0 }, 0x0F, 0x0F },
            { "DeviceGray, white", "/DeviceGray", { 1.0 }, { 0, 0, 0, 0, 0 }, 0x0F, 0x0F },
            // 10.4.2.4 with the whole undercolor removal: K = 1 - max(R, G, B) here
            { "DeviceRGB", "/DeviceRGB", { 1.0, 0.6, 0.2 }, { 0, 0.4, 0.8, 0, 0 }, 0x0F, 0x0F },
            { "Separation Cyan", separation("Cyan", { 1, 0, 0, 0 }), { 0.4 }, { 0.4, 0, 0, 0, 0 }, 0x01, 0x01 },
            { "Separation Black, 0", separation("Black", { 0, 0, 0, 1 }), { 0 }, { 0, 0, 0, 0, 0 }, 0x08, 0x08 },
            { "Separation Orange", separation("Orange", { 0, 0.5, 1, 0 }), { 0.2 }, { 0, 0, 0, 0, 0.2 }, 0x10, 0x10 },
            { "Separation Orange, 0", separation("Orange", { 0, 0.5, 1, 0 }), { 0 }, { 0, 0, 0, 0, 0 }, 0x10, 0x10 },
            // The alternate space DeviceCMYK is not a color given directly, so all four are painted also with OPM 1 (R5)
            { "Separation without its ink", separation("Lime", { 0.4, 0, 0.8, 0 }), { 0.5 }, { 0.2, 0, 0.4, 0, 0 }, 0x0F, 0x0F },
            { "DeviceN Orange Magenta", page.createDeviceN({ "Orange", "Magenta" }, { { 0, 0.5, 1, 0 }, { 0, 1, 0, 0 } }), { 0.4, 0 }, { 0, 0, 0, 0, 0.4 }, 0x12, 0x12 },
            { "DeviceN with None", page.createDeviceN({ "None", "Yellow" }, { { 0, 0, 0, 0 }, { 0, 0, 1, 0 } }), { 0.4, 0.8 }, { 0, 0, 0.8, 0, 0 }, 0x04, 0x04 },
            { "DeviceN without one ink", page.createDeviceN({ "Orange", "Lime" }, { { 0, 0.5, 1, 0 }, { 0.5, 0, 0.5, 0 } }), { 0.4, 0.8 }, { 0.4, 0.2, 0.8, 0, 0 }, 0x0F, 0x0F },
            { "Separation All", separation("All", { 1, 1, 1, 1 }), { 0.4 }, { 0.4, 0.4, 0.4, 0.4, 0.4 }, 0x1F, 0x1F, false },
            { "Separation None", separation("None", { 1, 1, 1, 1 }), { 0.4 }, { 0, 0, 0, 0, 0 }, 0, 0, false },
            { "DeviceN only None", page.createDeviceN({ "None", "None" }, { { 1, 0, 0, 0 }, { 0, 1, 0, 0 } }), { 0.4, 0.8 }, { 0, 0, 0, 0, 0 }, 0, 0, false } };
        return colors;
    }

    /// A group with the colors of an RGB, a gray or a CMYK space
    static pdf::PDFRasterGroupColorsPointer createGroup(std::vector<pdf::PDFColorSpacePointer> spaces, std::vector<QByteArray> inks)
    {
        const auto colors = std::make_shared<pdf::PDFRasterGroupColors>();
        colors->spaces = std::move(spaces);
        colors->inks = std::move(inks);
        colors->cms = pdf::PDFCMSPointer(new pdf::PDFCMSGeneric());
        return colors;
    }

    static pdf::PDFRasterGroupColorsPointer createGroup(Model model, std::vector<QByteArray> inks) { return createGroup({ RasterTestTree::createSpace(model) }, std::move(inks)); }

    /// The color in sRGB from 0 to 1, limited to its gamut
    static Values getSrgbFromLab(const Values& lab);

    static pdf::PDFRasterConversionMode getMode() { return pdf::PDFRasterConversionMode(); }

    static pdf::PDFColorSpacePointer parseSpace(const QByteArray& text, const pdf::PDFDocument& document = pdf::PDFDocument())
    {
        pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, parser.getObject());
    }

    static pdf::PDFCMSPointer createLittleCms() { return RasterTestDrawer::createColorManagement(pdf::PDFDocument(), RasterTestDrawOptions::ColorManagement::LittleCms); }

    static pdf::PDFColorSpacePointer createIndexed(pdf::PDFColorSpacePointer base, const QByteArray& table, int maximum)
    {
        return pdf::PDFColorSpacePointer(new pdf::PDFIndexedColorSpace(std::move(base), QByteArray(table), maximum));
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Overprint
// ---------------------------------------------------------------------------------------------------------------------

void RasterColorTest::overprintTable_data()
{
    QTest::addColumn<QByteArray>("object");
    QTest::addColumn<bool>("isStroke");
    QTest::addColumn<bool>("isSampled");
    const auto add = [](const char* name, const QByteArray& object, bool isStroke, bool isSampled) { QTest::newRow(name) << object << isStroke << isSampled; };
    // SPACE, COLOR, FONT, STENCIL, IMAGE, SHADING and PATTERN are replaced; every object covers the center of the page
    add("fill", "SPACE cs COLOR scn 50 50 100 100 re f", false, false);
    add("stroke", "SPACE CS COLOR SCN 80 w 20 100 m 180 100 l S", true, false);
    add("text", "SPACE cs COLOR scn BT FONT 100 Tf 50 50 Td (A) Tj ET", false, false);
    add("stroked text", "SPACE CS COLOR SCN 1 Tr 40 w BT FONT 100 Tf 100 50 Td (A) Tj ET", true, false);
    add("glyphs", "SPACE cs COLOR scn 0 Tr BT FONT 80 Tf 1 0 0 1 55 60 Tm (A) Tj 1 0 0 1 65 50 Tm (A) Tj ET", false, false);
    add("stencil mask", "SPACE cs COLOR scn q 100 0 0 100 50 50 cm STENCIL Do Q", false, false);
    add("image", "q 100 0 0 100 50 50 cm IMAGE Do Q", false, true);
    add("sh", "q 50 50 100 100 re W n SHADING sh Q", false, true);
    add("shading pattern", "/Pattern cs PATTERN scn 50 50 100 100 re f", false, true);
    add("stroked shading pattern", "/Pattern CS PATTERN SCN 80 w 20 100 m 180 100 l S", true, true);
    add("stencil mask with a shading pattern", "/Pattern cs PATTERN scn q 100 0 0 100 50 50 cm STENCIL Do Q", false, true);
}

void RasterColorTest::overprintTable()
{
    QFETCH(QByteArray, object);
    QFETCH(bool, isStroke);
    QFETCH(bool, isSampled);

    RasterTestPage unused;
    const size_t colorCount = getTableColors(unused).size();
    int checkedCount = 0;
    for (size_t index = 0; index < colorCount; ++index)
    {
        for (int mode = 0; mode < 3; ++mode)
        {
            RasterTestPage page;
            addBackdrop(page);
            const TableColor color = getTableColors(page)[index];
            if (isSampled && !color.isSampled)
            {
                continue;
            }

            QByteArray content = object;
            const QByteArray shading = "/ShadingType 2 /ColorSpace " + color.space + " /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction(color.color, color.color);
            if (content.contains("FONT"))
            {
                content.replace("FONT", page.addOutlineFont());
            }
            if (content.contains("STENCIL"))
            {
                content.replace("STENCIL", page.addImage(RasterTestImageData{ 1, 1, 1, QByteArray(), { 0 }, "/ImageMask true" }));
            }
            if (content.contains("IMAGE"))
            {
                std::vector<unsigned int> samples;
                for (const double value : color.color)
                {
                    samples.push_back((unsigned int)(std::lround(value * 255.0)));
                }
                // The tint 0.5 is not in 8 bits
                const bool isHalf = color.color.front() == 0.5;
                content.replace("IMAGE", page.addImage(RasterTestImageData{ 1, 1, 8, color.space, samples, isHalf ? "/Decode [0.5 0.5]" : "" }));
            }
            content.replace("SHADING", content.contains("SHADING") ? page.addShading(shading) : QByteArray());
            content.replace("PATTERN", content.contains("PATTERN") ? page.addShadingPattern(shading) : QByteArray());
            content.replace("SPACE", page.addColorSpace(color.space));
            content.replace("COLOR", RasterTestPage::numbers(color.color));

            // The parameter of the other operation is off: it must not have an effect
            const QByteArray parameters = mode == 0 ? "/OP false /op false" : isStroke ? "/OP true /op false" : "/OP false /op true";
            page.add(page.addState(parameters + " /OPM " + (mode == 2 ? "1" : "0")) + " gs " + content);

            const int painted = mode == 0 ? (color.painted != 0 ? 0x1F : 0) : mode == 2 && !isSampled ? color.paintedMode1 : color.painted;
            const bool isNone = color.painted == 0;
            Values expected = getBackdrop();
            for (size_t i = 0; i < expected.size(); ++i)
            {
                expected[i] = !isNone && ((painted >> i) & 1) ? color.tints[i] : expected[i];
            }
            expected.push_back(1.0);
            const RasterTestImage image = draw(page);
            const QString failure = compare(image, 100, 100, expected);
            QVERIFY2(failure.isEmpty(), qPrintable(QString("%1, overprint %2: %3").arg(QString::fromLatin1(color.name)).arg(mode).arg(failure)));
            expected = getBackdrop();
            QCOMPARE(compare(image, 5, 5, expected), QString());
            ++checkedCount;
        }
    }
    QCOMPARE(checkedCount, isSampled ? 42 : 51);
}

void RasterColorTest::overprintOfOtherOperation()
{
    // Only OP without op sets both (Table 57); op decides about the fill then
    const std::array<std::pair<const char*, bool>, 4> cases = { { { "/OP true", true }, { "/OP true /op false", false }, { "/op true", true }, { "/OP false", false } } };
    for (const auto& [parameters, isKept] : cases)
    {
        RasterTestPage page;
        addBackdrop(page);
        page.add(page.addState(parameters) + " gs " + page.addColorSpace(RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 })) + " cs 0.2 scn 50 50 100 100 re f");
        QCOMPARE(compare(draw(page), 100, 100, isKept ? Values{ 0.2, 0.4, 0.6, 0.8, 0.2 } : Values{ 0, 0, 0, 0, 0.2 }), QString());
    }
}

void RasterColorTest::overprintInBlendModes_data()
{
    QTest::addColumn<QByteArray>("mode");
    QTest::addColumn<Values>("kept");
    // 11.7.4.3: the object is painted by CompatibleOverprint into a non-isolated group, which has the color of the backdrop in the components
    // that are not specified. Then the group is blended: B(cb, cb) in additive values, cb = 0.8, 0.6, 0.4, 0.2 and 0.4 for Orange.
    const Values additive = { 0.8, 0.6, 0.4, 0.2, 0.4 };
    const auto add = [&additive](const char* mode, const std::function<double(double)>& function)
    {
        Values kept;
        for (const double value : additive)
        {
            kept.push_back(1.0 - function(value));
        }
        QTest::newRow(mode) << QByteArray(mode) << kept;
    };
    const auto hardLight = [](double c) { return c <= 0.5 ? c * 2 * c : c + (2 * c - 1) - c * (2 * c - 1); };
    add("Normal", [](double c) { return c; });
    add("Multiply", [](double c) { return c * c; });
    add("Screen", [](double c) { return c + c - c * c; });
    add("Overlay", hardLight);
    add("HardLight", hardLight);
    add("Darken", [](double c) { return c; });
    add("Lighten", [](double c) { return c; });
    add("ColorDodge", [](double c) { return std::min(1.0, c / (1.0 - c)); });
    add("ColorBurn", [](double c) { return 1.0 - std::min(1.0, (1.0 - c) / c); });
}

void RasterColorTest::overprintInBlendModes()
{
    QFETCH(QByteArray, mode);
    QFETCH(Values, kept);

    // Magenta alone; with the alpha 0.5 the result is the mean of the backdrop and of the blended color
    for (const double alpha : { 1.0, 0.5 })
    {
        RasterTestPage page;
        addBackdrop(page);
        const QByteArray space = page.addColorSpace(RasterTestPage::createSeparation("Magenta", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 1, 0, 0 }));
        page.add(page.addState("/op true /BM /" + mode + " /ca " + RasterTestPage::number(alpha)) + " gs " + space + " cs 0 scn 50 50 100 100 re f");
        const RasterTestImage image = draw(page);
        for (const size_t i : { 0, 2, 3, 4 })
        {
            const double expected = (1.0 - alpha) * getBackdrop()[i] + alpha * kept[i];
            QVERIFY2(std::abs(double(image.getValue(100, 100, qsizetype(i))) - expected) < 2.0e-6, qPrintable(QString("%1: %2, expected %3").arg(i).arg(double(image.getValue(100, 100, qsizetype(i)))).arg(expected)));
        }
    }
}

void RasterColorTest::overprintInNonseparableModes_data()
{
    QTest::addColumn<QByteArray>("mode");
    QTest::addColumn<QByteArray>("color");
    QTest::addColumn<Values>("additive");
    QTest::addColumn<double>("black");
    // 11.3.5.3 with the additive color Cb = (0.8, 0.6, 0.4) of the backdrop, Lum(Cb) = 0.638, Sat(Cb) = 0.4. The black is that of the
    // source only for Luminosity.
    // Cs = (0.7, 0.5, 0.4), whose yellow is that of the backdrop: Lum(Cs) = 0.549, Sat(Cs) = 0.3
    const QByteArray yellow = "0.3 0.5 0 0.1";
    QTest::newRow("Hue, yellow") << QByteArray("Hue") << yellow << Values{ 0.839333333, 0.572666667, 0.439333333 } << 0.8;
    QTest::newRow("Saturation, yellow") << QByteArray("Saturation") << yellow << Values{ 0.7595, 0.6095, 0.4595 } << 0.8;
    QTest::newRow("Color, yellow") << QByteArray("Color") << yellow << Values{ 0.789, 0.589, 0.489 } << 0.8;
    QTest::newRow("Luminosity, yellow") << QByteArray("Luminosity") << yellow << Values{ 0.711, 0.511, 0.311 } << 0.1;
    // Cs = (0.8, 0.5, 0.7), whose cyan is that of the backdrop: Lum(Cs) = 0.612, Sat(Cs) = 0.3
    const QByteArray cyan = "0 0.5 0.3 0.1";
    QTest::newRow("Hue, cyan") << QByteArray("Hue") << cyan << Values{ 0.888666667, 0.488666667, 0.755333333 } << 0.8;
    QTest::newRow("Saturation, cyan") << QByteArray("Saturation") << cyan << Values{ 0.7595, 0.6095, 0.4595 } << 0.8;
    QTest::newRow("Color, cyan") << QByteArray("Color") << cyan << Values{ 0.826, 0.526, 0.726 } << 0.8;
    QTest::newRow("Luminosity, cyan") << QByteArray("Luminosity") << cyan << Values{ 0.774, 0.574, 0.374 } << 0.1;
}

void RasterColorTest::overprintInNonseparableModes()
{
    QFETCH(QByteArray, mode);
    QFETCH(QByteArray, color);
    QFETCH(Values, additive);
    QFETCH(double, black);

    // The overprint mode 1 keeps the zero component. A non-isolated group sees the same backdrop, so it gives the same color,
    // also with an object beside the pixel; with the alpha 0.5 it is the mean with the backdrop. Orange is not specified by the object.
    for (const bool isGroup : { false, true })
    {
        RasterTestPage page;
        addBackdrop(page);
        const QByteArray content = page.addState("/op true /OPM 1 /BM /" + mode) + " gs " + color + " k 97 50 53 100 re f";
        page.add(isGroup ? page.addState("/ca 0.5") + " gs " + page.addGroup("1 1 1 1 k 90 50 5 100 re f " + content, false, false) + " Do" : content);
        const RasterTestImage image = draw(page);
        const Values expected = { 1.0 - additive[0], 1.0 - additive[1], 1.0 - additive[2], black, 0.6 };
        for (size_t i = 0; i < expected.size(); ++i)
        {
            const double value = image.getValue(100, 100, qsizetype(i));
            const double result = isGroup ? (getBackdrop()[i] + expected[i]) / 2 : expected[i];
            QVERIFY2(std::abs(value - result) < 2.0e-6, qPrintable(QString("%1, %2: %3, expected %4").arg(isGroup).arg(i).arg(value).arg(result)));
        }
    }
}

void RasterColorTest::overprintInGroups()
{
    // Cyan 0.4 painted with overprint in a group over the backdrop. In front of it, the group has yellow 0.8 with overprint too.
    // - Isolated: nothing of the page is under the objects, so the group has only cyan and yellow, the others are 0.
    // - Not isolated: the backdrop of the page stays in the components that are not painted.
    // - Knockout: the yellow of the group is not under the cyan, but the initial backdrop is.
    struct Case
    {
        bool isIsolated;
        bool isKnockout;
        Values expected;
    };
    const std::vector<Case> cases = { { true, false, { 0.4, 0, 0.8, 0, 0, 1 } },
                                      { true, true, { 0.4, 0, 0, 0, 0, 1 } },
                                      { false, false, { 0.4, 0.4, 0.8, 0.8, 0.6, 1 } },
                                      { false, true, { 0.4, 0.4, 0.6, 0.8, 0.6, 1 } } };
    for (const Case& testCase : cases)
    {
        RasterTestPage page;
        addBackdrop(page);
        const auto space = [&page](const QByteArray& name) { return page.addColorSpace(RasterTestPage::createSeparation(name, "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0, 0, 1 })); };
        const QByteArray content = page.addState("/op true") + " gs " + space("Yellow") + " cs 0.8 scn 40 40 120 120 re f " + space("Cyan") + " cs 0.4 scn 50 50 100 100 re f";
        page.add(page.addGroup(content, testCase.isIsolated, testCase.isKnockout) + " Do");
        const QString failure = compare(draw(page), 100, 100, testCase.expected);
        QVERIFY2(failure.isEmpty(), qPrintable(QString("I %1 K %2: %3").arg(testCase.isIsolated).arg(testCase.isKnockout).arg(failure)));
    }
}

void RasterColorTest::overprintOfGroupIsIgnored()
{
    // 11.7.4.3 at its end: a group paints all components, whatever the parameters are at its Do. They are inherited by its content (11.6.6),
    // where the backdrop of an isolated group is empty.
    RasterTestPage page;
    addBackdrop(page);
    page.add(page.addState("/OP true /op true /OPM 1") + " gs " + page.addGroup("0 0.4 0 0 k 50 50 100 100 re f", true, false) + " Do");
    QCOMPARE(compare(draw(page), 100, 100, { 0, 0.4, 0, 0, 0, 1 }), QString());
}

void RasterColorTest::overprintOfTilingPattern()
{
    // Table 146, the last row: a tiling pattern is a group, so the overprint of the painted object has no effect and everything is painted. An
    // object of the cell has the overprint of its own state, the backdrop of the painted object is under it (the group is not isolated, 11.6.7).
    for (const bool isInCell : { false, true })
    {
        for (const bool isStencil : { false, true })
        {
            RasterTestPage page;
            addBackdrop(page);
            const QByteArray state = page.addState("/op true /OP true /OPM 1") + " gs ";
            const QByteArray pattern = page.addTilingPattern(QByteArray(isInCell ? state : QByteArray()) + "0.4 0 0 0 k 0 0 40 40 re f", QRectF(0, 0, 40, 40), 40, 40);
            const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, QByteArray(), { 0 }, "/ImageMask true" });
            page.add((isInCell ? QByteArray() : state) + "/Pattern cs " + pattern + " scn " + (isStencil ? QByteArray("100 0 0 100 50 50 cm " + stencil + " Do") : QByteArray("50 50 100 100 re f")));
            const Values expected = isInCell ? Values{ 0.4, 0.4, 0.6, 0.8, 0.6, 1 } : Values{ 0.4, 0, 0, 0, 0, 1 };
            const QString failure = compare(draw(page), 100, 100, expected);
            QVERIFY2(failure.isEmpty(), qPrintable(QString("In the cell %1, stencil %2: %3").arg(isInCell).arg(isStencil).arg(failure)));
        }
    }
}

void RasterColorTest::overprintOfFillAndStroke()
{
    // 11.7.4.4. Fill Orange 0.2, stroke cyan 0.4 (40 units wide), so the points are: fill (100, 100), both (75, 100), stroke (55, 100).
    const auto drawPage = [](const QByteArray& state)
    {
        RasterTestPage page;
        addBackdrop(page);
        const auto space = [&page](const QByteArray& name) { return page.addColorSpace(RasterTestPage::createSeparation(name, "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0, 0, 1 })); };
        page.add(page.addState(state) + " gs " + space("Orange") + " cs 0.2 scn " + space("Cyan") + " CS 0.4 SCN 40 w 65 65 70 70 re B");
        return draw(page);
    };

    // Both parameters and equal alphas: a non-knockout group, the stroke keeps the Orange of the fill. Then the alpha 0.5.
    const RasterTestImage both = drawPage("/OP true /op true /CA 0.5 /ca 0.5");
    QCOMPARE(compare(both, 100, 100, { 0.2, 0.4, 0.6, 0.8, 0.4, 1 }), QString());
    QCOMPARE(compare(both, 75, 100, { 0.3, 0.4, 0.6, 0.8, 0.4, 1 }), QString());
    QCOMPARE(compare(both, 55, 100, { 0.3, 0.4, 0.6, 0.8, 0.6, 1 }), QString());

    // Other alphas: a knockout group, the stroke is over the backdrop of the page
    const RasterTestImage different = drawPage("/OP true /op true /CA 0.5 /ca 1");
    QCOMPARE(compare(different, 100, 100, { 0.2, 0.4, 0.6, 0.8, 0.2, 1 }), QString());
    QCOMPARE(compare(different, 75, 100, { 0.3, 0.4, 0.6, 0.8, 0.6, 1 }), QString());

    // Only the overprint of the stroke: a knockout group too. The fill paints 0 to the process inks.
    const RasterTestImage strokeOnly = drawPage("/OP true /op false");
    QCOMPARE(compare(strokeOnly, 100, 100, { 0, 0, 0, 0, 0.2, 1 }), QString());
    QCOMPARE(compare(strokeOnly, 75, 100, { 0.4, 0.4, 0.6, 0.8, 0.6, 1 }), QString());
}

void RasterColorTest::overprintOfOverlappingGlyphs()
{
    // Two glyphs filled by cyan and stroked by Orange, without the text knockout. The second fill is over the stroke of the first glyph: it keeps
    // its Orange. Without the overprint of the fill it is erased.
    const RasterSourceColor cyan = RasterSourceColor::cmyk(0.4, 0, 0, 0);
    const RasterSourceColor orange = RasterSourceColor::separation("Orange", 0.5, RasterColorSpace::gray(), { 0.0 });
    for (int overprint = 0; overprint < 4; ++overprint)
    {
        RasterTestTree tree;
        tree.size = QSize(24, 12);
        tree.pageSpace = Model::CMYK;
        tree.spotInks = { "Orange" };
        Node text = Node::text({ QRectF(2, 2, 8, 8), QRectF(6, 2, 12, 8) }, cyan, false).withOverprint(1);
        text.type = Node::Type::TextFillStroke;
        text.strokeColor = orange;
        text.isFillOverprint = overprint & 1;
        text.isStrokeOverprint = overprint & 2;
        tree.children = { Node::fill(QRectF(0, 0, 24, 12), RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.4)), text };
        const Settings settings = tree.createSettings();
        QCOMPARE(tree.check(settings, 1.0e-6), QString());

        // The right side of the first glyph (x = 10) is in the fill of the second one
        const RasterTestTree::Image image = tree.draw(settings);
        const float* pixel = image.values.data() + (6 * 24 + 10) * image.channelCount;
        QVERIFY(std::abs(pixel[0] - 0.4f) < 1.0e-6f);
        QVERIFY(std::abs(pixel[4] - (overprint & 1 ? 0.5f : 0.0f)) < 1.0e-6f);
    }
}

void RasterColorTest::overprintSwitchedOff()
{
    // As if OP and op were false everywhere, also in the choice of the group of B
    RasterTestTree tree;
    tree.pageSpace = Model::CMYK;
    tree.spotInks = { "Orange" };
    const RasterSourceColor orange = RasterSourceColor::separation("Orange", 0.5, RasterColorSpace::gray(), { 0.0 });
    const RasterSourceColor cyan = RasterSourceColor::cmyk(0.4, 0, 0, 0);
    tree.children = { Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.4)), Node::fillStroke(QRectF(3, 2, 6, 2), 2.0, orange, cyan).withOverprint(1).withAlpha(0.5),
                      Node::fill(QRectF(10, 1, 4, 4), RasterSourceColor::cmyk(0, 0, 0, 0.5)).withOverprint(1) };
    RasterTestTree withoutOverprint = tree;
    for (Node& node : withoutOverprint.children)
    {
        node.isFillOverprint = false;
        node.isStrokeOverprint = false;
    }

    Settings settings = tree.createSettings();
    QVERIFY(tree.check(settings, 1.0e-6).isEmpty());
    QVERIFY(!withoutOverprint.check(settings, 1.0e-6).isEmpty() == false);
    settings.isOverprintUsed = false;
    QCOMPARE(withoutOverprint.compare(tree.draw(settings), 1.0e-6), QString());
    QVERIFY(!tree.check(settings, 1.0e-6).isEmpty());
}

/// A source of one color; the components without a value are not written
class RasterColorTestSource : public pdf::PDFRasterSource
{
public:
    explicit RasterColorTestSource(std::array<float, 5> tints, quint64 components, std::optional<quint64> painted) : m_tints(tints), m_components(components), m_painted(painted) { }

    virtual quint64 getComponents() const override { return m_components; }
    virtual quint64 getPaintedComponents() const override { return m_painted ? *m_painted : PDFRasterSource::getPaintedComponents(); }
    virtual bool hasShape() const override { return true; }
    virtual bool hasOpacity() const override { return false; }
    virtual bool hasAlpha() const override { return false; }
    virtual void getRows(const Rows& rows, pdf::PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(renderer);
        for (int y = 0; y < rows.area.height(); ++y)
        {
            for (int x = 0; x < rows.area.width() || x % 16 != 0; ++x)
            {
                const qsizetype index = qsizetype(y) * rows.rowLength + x;
                rows.shape[index] = 0.5f;
                for (size_t i = 0; i < m_tints.size(); ++i)
                {
                    if (float* plane = rows.colors[i])
                    {
                        plane[index] = m_tints[i];
                        colorCount += 1;
                    }
                }
            }
        }
    }

    mutable int colorCount = 0;     ///< Written values of colors

private:
    std::array<float, 5> m_tints;
    quint64 m_components;
    std::optional<quint64> m_painted;
};

class RasterColorTestFactory : public pdf::PDFRasterSourceFactory
{
public:
    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request&) const override { return source; }
    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
    {
        maskFilter = request.settings->filter;
        return nullptr;
    }

    std::shared_ptr<const pdf::PDFRasterSource> source;
    mutable pdf::PDFRasterContentFilter maskFilter;
};

void RasterColorTest::sourceWithPaintedComponents()
{
    // A source decides what the overprint keeps: a source that does not say it (a tiling pattern is a group) paints everything. It can have fewer
    // values than painted components: the others are 0. The shape is one half.
    RasterTestTree tree;
    tree.pageSpace = Model::CMYK;
    tree.spotInks = { "Orange" };
    tree.children = { Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::cmyk(0.2, 0.4, 0.6, 0.8)), Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::cmyk(0, 0, 0, 0)).withOverprint() };
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[0].items[1])];
    item.fill = pdf::PDFRasterPaint();
    item.fill.type = pdf::PDFRasterPaint::Type::Tiling;
    item.fill.pattern = 0;

    struct Case
    {
        std::optional<quint64> painted;
        quint64 kept;
        std::array<float, 5> expected;
    };
    const std::vector<Case> cases = { { std::nullopt, 0x00, { 0.4f, 0.2f, 0.3f, 0.4f, 0.1f } }, { 0x11, 0x0E, { 0.4f, 0.4f, 0.6f, 0.8f, 0.1f } }, { 0x13, 0x0C, { 0.4f, 0.2f, 0.6f, 0.8f, 0.1f } } };
    for (const Case& testCase : cases)
    {
        RasterColorTestFactory factory;
        factory.source = std::make_shared<RasterColorTestSource>(std::array<float, 5>{ 0.6f, 0.0f, 0.0f, 0.0f, 0.2f }, 0x11, testCase.painted);
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const pdf::PDFRasterDrawList drawList(scene, settings);
        QCOMPARE(drawList.getElement(drawList.getGroup(0).firstElement + 1).fill.kept, testCase.kept);
        pdf::PDFRasterFloatSink sink(drawList);
        pdf::PDFTileRenderer(drawList, sink).draw(QRect(QPoint(0, 0), tree.size));
        for (size_t i = 0; i < testCase.expected.size(); ++i)
        {
            QVERIFY2(std::abs(sink.getValues()[i] - testCase.expected[i]) < 1.0e-6f, qPrintable(QString("%1: %2").arg(i).arg(sink.getValues()[i])));
        }
    }
}

void RasterColorTest::stencilWithConstantColor()
{
    // The color is converted by the draw list, with OPM 1 too; the source gives the shape 0.5 and its colors are never asked for
    RasterTestTree tree;
    tree.pageSpace = Model::CMYK;
    tree.spotInks = { "Orange" };
    tree.children = { Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::cmyk(0.2, 0.4, 0.6, 0.8)), Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::cmyk(0.6, 0, 0, 0)).withOverprint(1) };
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[0].items[1])];
    item.type = pdf::PDFRasterItem::Type::StencilMask;
    item.matrix = QTransform::fromScale(16, 6);

    RasterColorTestFactory factory;
    const auto source = std::make_shared<RasterColorTestSource>(std::array<float, 5>{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f }, 0x1F, 0x1F);
    factory.source = source;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QCOMPARE(drawList.getElement(drawList.getGroup(0).firstElement + 1).fill.kept, quint64(0x1E));
    QCOMPARE(drawList.getGroup(0).components, quint64(0x0F));
    pdf::PDFRasterFloatSink sink(drawList);
    pdf::PDFTileRenderer(drawList, sink).draw(QRect(QPoint(0, 0), tree.size));
    const std::array<float, 6> expected = { 0.4f, 0.4f, 0.6f, 0.8f, 0.0f, 1.0f };
    for (size_t i = 0; i < expected.size(); ++i)
    {
        QVERIFY(std::abs(sink.getValues()[i] - expected[i]) < 1.0e-6f);
    }
    QCOMPARE(source->colorCount, 0);

    // A stencil in the colorant None has no effect and does not ask for its source
    item.fill.colorSpace.reset(new pdf::PDFSeparationColorSpace("None", RasterTestTree::createSpace(Model::Gray), nullptr));
    item.fill.color = pdf::PDFRasterColor(0.5f);
    QCOMPARE(pdf::PDFRasterDrawList(scene, settings).getElementCount(), 1);
}

void RasterColorTest::inksOfList()
{
    // /All, /None and the process colorants are no spot inks, an ink is only once; more than 32 of them are painted by their alternate color
    RasterTestTree tree;
    tree.pageSpace = Model::CMYK;
    std::vector<QByteArray> inks = { "All", "Orange", "None", "Cyan", "Orange", "Magenta", "Yellow", "Black", "Lime", "Red" };
    tree.spotInks = inks;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), tree.createSettings());
    QCOMPARE(drawList.getInks(), (std::vector<QByteArray>{ "Orange", "Lime", "Red" }));
    QVERIFY(drawList.getErrors().empty());

    for (const int count : { 32, 33, 40 })
    {
        tree.spotInks.clear();
        for (int i = 0; i < count; ++i)
        {
            tree.spotInks.push_back("Ink" + QByteArray::number(i));
        }
        const RasterColorSpace cmyk = RasterColorSpace::cmyk();
        tree.children = { Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::separation(tree.spotInks.back(), 0.5, cmyk, { 0.1, 0.2, 0.3, 0.4 })), Node::fill(QRectF(8, 0, 8, 6), RasterSourceColor::separation("Ink31", 0.7, cmyk, { 0.1, 0.2, 0.3, 0.4 })) };
        const RasterTestTree::Image image = tree.draw(tree.createSettings());
        QCOMPARE(image.errors.size(), count > 32 ? 1 : 0);
        QVERIFY(image.errors.empty() || image.errors.front().type == pdf::RenderErrorType::Warning);
        QCOMPARE(image.channelCount, 4 + 32 + 1);
        QCOMPARE(image.values[1], count > 32 ? 0.2f : 0.0f);
        QCOMPARE(image.values[4 + 31], count > 32 ? 0.0f : 0.5f);
        QCOMPARE(image.values[8 * 37 + 1], 0.0f);
        QCOMPARE(image.values[8 * 37 + 4 + 31], 0.7f);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Conversions
// ---------------------------------------------------------------------------------------------------------------------

void RasterColorTest::tints_data()
{
    QTest::addColumn<int>("group");
    QTest::addColumn<int>("color");
    QTest::addColumn<QList<double>>("expected");
    QTest::addColumn<int>("components");
    // The colors of the test: 0 gray 0.3, 1 RGB (0.9, 0.5, 0.1), 2 CMYK (0.1, 0.2, 0.3, 0.4), 3 Separation Orange, 4 Separation without its ink,
    // 5 /All, 6 /None, 7 Indexed over DeviceN [Black Orange], 8 DeviceN of 6 inks
    const auto add = [](const char* name, Model group, int color, const QList<double>& expected, int components) { QTest::newRow(name) << int(group) << color << expected << components; };
    add("gray in gray", Model::Gray, 0, { 0.7 }, 0x01);
    add("gray in RGB", Model::RGB, 0, { 0.7, 0.7, 0.7 }, 0x07);
    add("gray in CMYK", Model::CMYK, 0, { 0, 0, 0, 0.7 }, 0x0F);
    // 10.4.2.2: 0.3 R + 0.59 G + 0.11 B = 0.27 + 0.295 + 0.011
    add("RGB in gray", Model::Gray, 1, { 1 - 0.576 }, 0x01);
    add("RGB in RGB", Model::RGB, 1, { 0.1, 0.5, 0.9 }, 0x07);
    add("RGB in CMYK", Model::CMYK, 1, { 0, 0.4, 0.8, 0.1 }, 0x0F);
    // 10.4.2.3: 1 - min(1, 0.3 C + 0.59 M + 0.11 Y + K) = 1 - (0.03 + 0.118 + 0.033 + 0.4)
    add("CMYK in gray", Model::Gray, 2, { 0.581 }, 0x01);
    // 10.4.2.5: the tints are min(1, C + K)
    add("CMYK in RGB", Model::RGB, 2, { 0.5, 0.6, 0.7 }, 0x07);
    add("CMYK in CMYK", Model::CMYK, 2, { 0.1, 0.2, 0.3, 0.4 }, 0x0F);
    add("ink in RGB", Model::RGB, 3, { 0, 0, 0, 0, 0.25 }, 0x10);
    add("ink in CMYK", Model::CMYK, 3, { 0, 0, 0, 0, 0.25 }, 0x10);
    add("missing ink in RGB", Model::RGB, 4, { 0.5, 0.6, 0.7 }, 0x07);
    add("missing ink in CMYK", Model::CMYK, 4, { 0.1, 0.2, 0.3, 0.4 }, 0x0F);
    add("All in gray", Model::Gray, 5, { 0.25, 0, 0, 0, 0.25, 0.25 }, 0x31);
    add("All in RGB", Model::RGB, 5, { 0.25, 0.25, 0.25, 0, 0.25, 0.25 }, 0x37);
    add("All in CMYK", Model::CMYK, 5, { 0.25, 0.25, 0.25, 0.25, 0.25, 0.25 }, 0x3F);
    add("None", Model::CMYK, 6, { }, 0);
    add("Indexed in CMYK", Model::CMYK, 7, { 0, 0, 0, 0.8, 0.4 }, 0x18);
    // Black is not a colorant of RGB: through the alternate space
    add("Indexed in RGB", Model::RGB, 7, { 0.5, 0.6, 0.7 }, 0x07);
    add("DeviceN in CMYK", Model::CMYK, 8, { 0.4, 0.3, 0.2, 0.1, 0.5, 0.6 }, 0x3F);
    add("DeviceN in gray", Model::Gray, 8, { 0.581 }, 0x01);
}

/// The colors of RasterColorTest::tints
class RasterColorTestColors
{
public:
    RasterColorTestColors() = delete;

    struct Color
    {
        pdf::PDFColorSpacePointer space;
        std::vector<float> values;
    };

    static std::vector<Color> getColors()
    {
        const RasterColorSpace cmyk = RasterColorSpace::cmyk();
        const RasterColorValues alternate = { 0.1, 0.2, 0.3, 0.4 };
        const std::vector<RasterSourceColor> colors = { RasterSourceColor::gray(0.3), RasterSourceColor::rgb(0.9, 0.5, 0.1), RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.4),
                                                        RasterSourceColor::separation("Orange", 0.25, cmyk, alternate), RasterSourceColor::separation("Missing", 0.25, cmyk, alternate),
                                                        RasterSourceColor::separation("All", 0.25, cmyk, alternate), RasterSourceColor::separation("None", 0.25, cmyk, alternate) };
        std::vector<Color> result;
        for (const RasterSourceColor& color : colors)
        {
            const pdf::PDFRasterColor values = RasterTestTree::createColor(color);
            Color item{ RasterTestTree::createSpace(color), { } };
            for (size_t i = 0; i < values.size(); ++i)
            {
                item.values.push_back(values[i]);
            }
            result.push_back(std::move(item));
        }

        // The color 1 of the table: Black 204 / 255, Orange 102 / 255
        const pdf::PDFColorSpacePointer base = RasterTestTree::createSpace(RasterSourceColor::deviceN({ { "Black", 0.0 }, { "Orange", 0.0 } }, cmyk, alternate));
        result.push_back(Color{ pdf::PDFColorSpacePointer(new pdf::PDFIndexedColorSpace(base, QByteArray::fromHex("0102CC66"), 1)), { 1.0f } });
        const RasterSourceColor inks = RasterSourceColor::deviceN({ { "Black", 0.1 }, { "Lime", 0.6 }, { "Magenta", 0.3 }, { "Cyan", 0.4 }, { "Orange", 0.5 }, { "Yellow", 0.2 } }, cmyk, alternate);
        result.push_back(Color{ RasterTestTree::createSpace(inks), { 0.1f, 0.6f, 0.3f, 0.4f, 0.5f, 0.2f } });
        return result;
    }
};

void RasterColorTest::tints()
{
    QFETCH(int, group);
    QFETCH(int, color);
    QFETCH(QList<double>, expected);
    QFETCH(int, components);

    const RasterColorTestColors::Color source = RasterColorTestColors::getColors()[size_t(color)];
    const Conversion conversion(source.space, createGroup(Model(group), { "Orange", "Lime" }), getMode());
    QCOMPARE(int(conversion.getComponents()), components);
    QCOMPARE(conversion.isPainted(), components != 0);
    QCOMPARE(conversion.getSourceCount(), int(source.values.size()));
    const Conversion::Tints result = conversion.getTints(source.values.data());
    for (size_t i = 0; i < result.size(); ++i)
    {
        const double value = i < size_t(expected.size()) ? expected[qsizetype(i)] : 0.0;
        QVERIFY2(std::abs(double(result[i]) - value) < 1.0e-6, qPrintable(QString("%1: %2, expected %3").arg(i).arg(double(result[i])).arg(value)));
    }
}

void RasterColorTest::convertedRows()
{
    // The rows have the same bits as the single colors; only the painted planes are written, also with values out of the range (their colors are
    // in nearestValidColors) and not numbers, whose result is only limited
    std::mt19937 generator(7);
    const float infinity = std::numeric_limits<float>::infinity();
    const std::vector<RasterColorTestColors::Color> colors = RasterColorTestColors::getColors();
    for (const Model model : { Model::Gray, Model::RGB, Model::CMYK })
    {
        for (size_t index = 0; index < colors.size(); ++index)
        {
            const Conversion conversion(colors[index].space, createGroup(model, { "Orange", "Lime" }), getMode());
            const int count = 48;
            const int sourceCount = conversion.getSourceCount();
            pdf::PDFGraphicsKernelMemory memory;
            const quint64 planeSize = quint64(count) * sizeof(float);
            memory.allocate(quint64(sourceCount) * planeSize + 6 * planeSize + 7 * 64 + quint64(conversion.getMemorySize(count)));
            float* source = memory.takeFloats(quint64(count * sourceCount));
            for (int i = 0; i < count * sourceCount; ++i)
            {
                // Some colors are repeated
                source[i] = i % 5 == 0 && i >= sourceCount ? source[i - sourceCount] : float(generator() % 1201) / 1000.0f - 0.1f;
            }
            const std::array<float, 3> wrong = { infinity, -infinity, std::numeric_limits<float>::quiet_NaN() };
            const bool isIndexed = index == 7;
            for (size_t i = 0; i < wrong.size() && !isIndexed; ++i)
            {
                source[i * size_t(sourceCount)] = wrong[i];
            }

            std::array<float*, pdf::PDFRasterComponents::MAXIMUM> planes = { };
            for (int i = 0; i < 6; ++i)
            {
                planes[size_t(i)] = memory.takeFloats(count);
                std::fill_n(planes[size_t(i)], count, -7.0f);
            }
            float* const missing = planes[4];
            planes[4] = model == Model::RGB ? nullptr : missing;
            const quint64 mark = memory.getMark();
            conversion.convert(source, planes.data(), count, memory);
            QCOMPARE(memory.getMark(), mark);
            for (int x = 0; x < count; ++x)
            {
                const bool isFinite = std::all_of(source + x * sourceCount, source + (x + 1) * sourceCount, [](float value) { return std::isfinite(value); });
                const Conversion::Tints expected = conversion.getTints(source + x * sourceCount);
                for (int i = 0; i < 6; ++i)
                {
                    const bool isPainted = conversion.getComponents() & pdf::PDFRasterComponents::getMask(i);
                    const float value = planes[size_t(i)] ? planes[size_t(i)][x] : -7.0f;
                    if (!planes[size_t(i)])
                    {
                        QCOMPARE(missing[x], -7.0f);
                    }
                    else if (!isPainted)
                    {
                        QCOMPARE(value, -7.0f);
                    }
                    else if (isFinite)
                    {
                        QVERIFY2(value == expected[size_t(i)], qPrintable(QString("Group %1, color %2, pixel %3, plane %4: %5, %6").arg(int(model)).arg(index).arg(x).arg(i).arg(double(value)).arg(double(expected[size_t(i)]))));
                    }
                    QVERIFY(!isPainted || !planes[size_t(i)] || (value >= 0.0f && value <= 1.0f));
                }
            }
        }
    }
}

void RasterColorTest::convertedRowsOfManyColors()
{
    // More different colors than a block and than the table of the colors have, each has its own result
    const int count = 128 * 128;
    const Conversion conversion(RasterTestTree::createSpace(Model::RGB), createGroup(Model::CMYK, { }), getMode());
    pdf::PDFGraphicsKernelMemory memory;
    memory.allocate(quint64(7 * count) * sizeof(float) + quint64(conversion.getMemorySize(count)));
    float* source = memory.takeFloats(3 * count);
    std::array<float*, pdf::PDFRasterComponents::MAXIMUM> planes = { };
    for (int i = 0; i < 4; ++i)
    {
        planes[size_t(i)] = memory.takeFloats(count);
    }
    for (int i = 0; i < count; ++i)
    {
        source[3 * i] = float(i % 128) / 127.0f;
        source[3 * i + 1] = float(i / 128) / 127.0f;
        source[3 * i + 2] = 0.0f;
    }
    conversion.convert(source, planes.data(), count, memory);
    for (int i = 0; i < count; ++i)
    {
        // K = 1 - max(R, G, B), C = 1 - R - K, ...
        const double r = double(source[3 * i]);
        const double g = double(source[3 * i + 1]);
        const double white = std::max(r, g);
        const std::array<double, 4> expected = { white - r, white - g, white, 1.0 - white };
        for (size_t j = 0; j < expected.size(); ++j)
        {
            QVERIFY(std::abs(double(planes[j][i]) - expected[j]) < 1.0e-6);
        }
    }
}

void RasterColorTest::convertedRowsInUsedMemory()
{
    // The memory of a tile is used again and again: what the conversion before has left there must not be taken for a color of this one
    const Conversion conversion(RasterTestTree::createSpace(Model::RGB), createGroup(Model::CMYK, { }), getMode());
    pdf::PDFGraphicsKernelMemory memory;
    memory.allocate(7 * 64 * 4 + quint64(conversion.getMemorySize(64)));
    float* source = memory.takeFloats(3 * 64);
    std::array<float*, pdf::PDFRasterComponents::MAXIMUM> planes = { };
    for (int i = 0; i < 4; ++i)
    {
        planes[size_t(i)] = memory.takeFloats(64);
    }
    for (int run = 0; run < 3; ++run)
    {
        // 64 colors; then only the last ones of them; then all in the other order
        for (int i = 0; i < 64; ++i)
        {
            const int index = run == 0 ? i : run == 1 ? 60 + i % 4 : 63 - i;
            source[3 * i] = float(index) / 64.0f;
            source[3 * i + 1] = 0.5f;
            source[3 * i + 2] = 1.0f;
        }
        conversion.convert(source, planes.data(), 64, memory);
        for (int i = 0; i < 64; ++i)
        {
            const Conversion::Tints expected = conversion.getTints(source + 3 * i);
            for (size_t j = 0; j < 4; ++j)
            {
                QVERIFY2(planes[j][i] == expected[j], qPrintable(QString("Run %1, pixel %2, plane %3").arg(run).arg(i).arg(j)));
            }
        }
    }
}

void RasterColorTest::convertedGroup_data()
{
    QTest::addColumn<int>("source");
    QTest::addColumn<int>("target");
    for (const int source : { 0, 1, 2 })
    {
        for (const int target : { 0, 1, 2 })
        {
            QTest::addRow("%d to %d", source, target) << source << target;
        }
    }
}

void RasterColorTest::convertedGroup()
{
    // Colors times alpha of a group to the space of its parent, each pixel by 10.4.2. The pixels with the alpha 0 are 0 in all planes, a plane that
    // nobody has painted is not given, and the rows are longer than the converted part.
    QFETCH(int, source);
    QFETCH(int, target);
    const RasterColorSpace sourceSpace{ Model(source), QByteArray() };
    const RasterColorSpace targetSpace{ Model(target), QByteArray() };
    const pdf::PDFRasterColorConversion conversion(RasterTestTree::createSpace(Model(source)), RasterTestTree::createSpace(Model(target)), pdf::PDFCMSPointer(new pdf::PDFCMSGeneric()), getMode());
    QCOMPARE(conversion.isIdentity(), source == target);
    QCOMPARE(conversion.getSourceCount(), sourceSpace.getComponentCount());
    QCOMPARE(conversion.getTargetCount(), targetSpace.getComponentCount());

    constexpr int ROW = 64;
    constexpr int COUNT = 32;
    constexpr int ROWS = 32;
    pdf::PDFGraphicsKernelMemory planesMemory;
    planesMemory.allocate(9 * ROW * ROWS * sizeof(float));
    std::mt19937 generator(11);
    float* alpha = planesMemory.takeFloats(ROW * ROWS);
    std::array<float*, 4> colors = { };
    std::array<float*, 4> result = { };
    for (size_t i = 0; i < colors.size(); ++i)
    {
        colors[i] = planesMemory.takeFloats(ROW * ROWS);
        result[i] = planesMemory.takeFloats(ROW * ROWS);
        std::fill_n(result[i], ROW * ROWS, -3.0f);
    }
    for (int i = 0; i < ROW * ROWS; ++i)
    {
        // Pixels without anything, with the same color as the one before, only with another alpha, and new ones
        const int kind = i % 7;
        alpha[i] = kind == 2 || kind == 3 ? 0.0f : kind == 4 && i > 0 ? alpha[i - 1] : float(1 + generator() % 64) / 64.0f;
        for (float* plane : colors)
        {
            const float tint = float(generator() % 65) / 64.0f;
            plane[i] = kind == 6 ? plane[i - 1] / std::max(alpha[i - 1], 0.001f) * alpha[i] : kind == 5 ? plane[i - 1] : tint * alpha[i];
        }
    }

    // The memory has exactly the size that the conversion asks for
    const int emptyPlane = conversion.getSourceCount() - 1;
    std::array<const float*, 4> sources = { colors[0], colors[1], colors[2], colors[3] };
    sources[size_t(emptyPlane)] = source == 0 ? colors[0] : nullptr;
    pdf::PDFGraphicsKernelMemory memory;
    memory.allocate(quint64(conversion.getMemorySize(COUNT)));
    conversion.convert(sources.data(), alpha, result.data(), ROW, COUNT, ROWS, memory);
    QCOMPARE(memory.getMark(), quint64(0));
    for (int y = 0; y < ROWS; ++y)
    {
        for (int x = 0; x < ROW; ++x)
        {
            const int index = y * ROW + x;
            Values expected(targetSpace.getComponentCount(), 0.0);
            if (alpha[index] > 0.0f)
            {
                RasterColorValues values;
                for (int i = 0; i < conversion.getSourceCount(); ++i)
                {
                    const double tint = sources[size_t(i)] ? std::min(1.0, double(sources[size_t(i)][index]) / double(alpha[index])) : 0.0;
                    values.push_back(sourceSpace.isSubtractive() ? tint : 1.0 - tint);
                }
                expected = RasterReferenceCompositor::convertDeviceColor(values, sourceSpace, targetSpace);
                for (double& value : expected)
                {
                    value = targetSpace.isSubtractive() ? value : 1.0 - value;
                }
            }
            for (size_t i = 0; i < result.size(); ++i)
            {
                const double value = i < expected.size() && x < COUNT ? expected[i] : -3.0;
                QVERIFY2(std::abs(double(result[i][index]) - value) < 1.0e-6, qPrintable(QString("Pixel %1 %2, plane %3: %4, expected %5").arg(x).arg(y).arg(i).arg(double(result[i][index])).arg(value)));
            }
        }
    }

    // Gray is only the black ink, also with profiles, which would make it from four inks (11.7.5.3 and 10.4.2.3)
    if (source == 0 && target == 2)
    {
        const pdf::PDFRasterColorConversion profileConversion(RasterTestTree::createSpace(Model::Gray), RasterTestTree::createSpace(Model::CMYK), createLittleCms(), getMode());
        const std::vector<float> black(result[3], result[3] + COUNT);
        profileConversion.convert(sources.data(), alpha, result.data(), ROW, COUNT, ROWS, memory);
        QVERIFY(std::equal(black.cbegin(), black.cend(), result[3]));
        QVERIFY(std::all_of(result[0], result[0] + COUNT, [](float value) { return value == 0.0f; }));
    }
}

void RasterColorTest::groupOutOfGamut()
{
    // The saturated colors of the wide profile are out of sRGB. They are limited: a component over 1 would be a negative tint, and a byte over 255.
    RasterTestPage page;
    const QByteArray profile = page.createIccBased(RasterTestProfiles::createWideRgb(), 3);
    const pdf::PDFDocument document = page.build();
    const pdf::PDFRasterColorConversion conversion(parseSpace(profile, document), RasterTestTree::createSpace(Model::RGB), createLittleCms(), getMode());
    pdf::PDFGraphicsKernelMemory memory;
    memory.allocate(7 * 64 + quint64(conversion.getMemorySize(16)));
    std::array<float*, 7> planes = { };
    for (float*& plane : planes)
    {
        plane = memory.takeFloats(16);
    }
    for (int i = 0; i < 16; ++i)
    {
        // All combinations of 0 and 1
        for (int j = 0; j < 3; ++j)
        {
            planes[size_t(j)][i] = i >> j & 1 ? 1.0f : 0.0f;
        }
        planes[6][i] = 1.0f;
    }
    conversion.convert(planes.data(), planes[6], planes.data() + 3, 16, 16, 1, memory);
    int limitedCount = 0;
    for (int j = 0; j < 3; ++j)
    {
        for (int i = 0; i < 16; ++i)
        {
            const float tint = planes[size_t(3 + j)][i];
            QVERIFY2(tint >= 0.0f && tint <= 1.0f, qPrintable(QString::number(double(tint))));
            limitedCount += tint == 0.0f || tint == 1.0f ? 1 : 0;
        }
    }
    // Each of the six colors has two components out of the range at least in one of them, black and white are the same
    QVERIFY2(limitedCount >= 24, qPrintable(QString::number(limitedCount)));
}

void RasterColorTest::groupsWithoutProfiles()
{
    // A color management without profiles cannot convert a CIE-based space of a group: it is taken for the device space with the same components
    const pdf::PDFCMSPointer cms(new pdf::PDFCMSGeneric());
    RasterTestPage page;
    const QByteArray cmykProfile = page.createIccBased(RasterTestProfiles::createCmyk(), 4);
    const QByteArray grayProfile = page.createIccBased(RasterTestProfiles::createGray(1.0), 1);
    const QByteArray rgbProfile = page.createIccBased(RasterTestProfiles::createRgb(1.0), 3);
    const pdf::PDFDocument document = page.build();
    const std::array<pdf::PDFColorSpacePointer, 3> profiles = { parseSpace(grayProfile, document), parseSpace(rgbProfile, document), parseSpace(cmykProfile, document) };

    pdf::PDFGraphicsKernelMemory planesMemory;
    planesMemory.allocate(9 * 16 * sizeof(float));
    std::array<float*, 9> planes = { };
    for (size_t i = 0; i < planes.size(); ++i)
    {
        planes[i] = planesMemory.takeFloats(16);
        std::fill_n(planes[i], 16, i == 8 ? 1.0f : 0.1f * float(i + 1));
    }
    for (size_t source = 0; source < profiles.size(); ++source)
    {
        for (size_t target = 0; target < profiles.size(); ++target)
        {
            const RasterColorSpace sourceSpace{ Model(source), QByteArray() };
            const RasterColorSpace targetSpace{ Model(target), QByteArray() };
            const pdf::PDFRasterColorConversion conversion(profiles[source], RasterTestTree::createSpace(Model(target)), cms, getMode());
            QCOMPARE(conversion.isIdentity(), source == target);
            pdf::PDFGraphicsKernelMemory memory;
            memory.allocate(quint64(conversion.getMemorySize(16)));
            conversion.convert(planes.data(), planes[8], planes.data() + 4, 16, 16, 1, memory);
            RasterColorValues values;
            for (int i = 0; i < sourceSpace.getComponentCount(); ++i)
            {
                values.push_back(sourceSpace.isSubtractive() ? 0.1 * (i + 1) : 1.0 - 0.1 * (i + 1));
            }
            const RasterColorValues expected = RasterReferenceCompositor::convertDeviceColor(values, sourceSpace, targetSpace);
            for (size_t i = 0; i < expected.size(); ++i)
            {
                QVERIFY(std::abs(double(planes[4 + i][7]) - (targetSpace.isSubtractive() ? expected[i] : 1.0 - expected[i])) < 1.0e-6);
            }
        }
    }
}

void RasterColorTest::objectsWithoutProfiles()
{
    // A color of a CIE-based space is taken from the normal view then: its color in RGB, converted by 10.4.2. More colors at once give the same.
    const pdf::PDFColorSpacePointer space = parseSpace("[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [1 1 1] /Matrix [0.4124 0.2126 0.0193 0.3576 0.7152 0.1192 0.1805 0.0722 0.9505] >>]");
    const pdf::PDFCMSGeneric cms;
    pdf::PDFRenderErrorReporterDummy reporter;
    for (const Model model : { Model::Gray, Model::RGB, Model::CMYK })
    {
        const Conversion conversion(space, createGroup(model, { }), getMode());
        const std::array<std::array<float, 3>, 2> colors = { { { 0.9f, 0.4f, 0.1f }, { 0.2f, 0.3f, 0.8f } } };
        pdf::PDFGraphicsKernelMemory memory;
        memory.allocate(8 * 64 * sizeof(float) + quint64(conversion.getMemorySize(16)));
        float* source = memory.takeFloats(48);
        std::array<float*, pdf::PDFRasterComponents::MAXIMUM> planes = { };
        for (int i = 0; i < 48; ++i)
        {
            source[i] = colors[size_t(i / 3 % 2)][size_t(i % 3)];
        }
        for (int i = 0; i < 4; ++i)
        {
            planes[size_t(i)] = memory.takeFloats(16);
        }
        conversion.convert(source, planes.data(), 16, memory);
        for (size_t index = 0; index < colors.size(); ++index)
        {
            const QColor view = space->getColor(pdf::PDFColor(colors[index][0], colors[index][1], colors[index][2]), &cms, pdf::RenderingIntent::RelativeColorimetric, &reporter);
            const RasterColorSpace target{ model, QByteArray() };
            const RasterColorValues expected = RasterReferenceCompositor::convertDeviceColor({ view.redF(), view.greenF(), view.blueF() }, RasterColorSpace::rgb(), target);
            const Conversion::Tints result = conversion.getTints(colors[index].data());
            for (size_t i = 0; i < expected.size(); ++i)
            {
                const double tint = target.isSubtractive() ? expected[i] : 1.0 - expected[i];
                QVERIFY(std::abs(double(result[i]) - tint) < 1.0e-5);
                QCOMPARE(planes[i][index], result[i]);
                QCOMPARE(planes[i][14 + index], result[i]);
            }
        }
    }
}

void RasterColorTest::numbersOutOfRange()
{
    // The components are limited to their range (8.6.4), what is not a number is 0
    const float infinity = std::numeric_limits<float>::infinity();
    const Conversion conversion(RasterTestTree::createSpace(Model::CMYK), createGroup(Model::CMYK, { }), getMode());
    const std::array<float, 4> color = { 7.0f, -7.0f, std::numeric_limits<float>::quiet_NaN(), infinity };
    const Conversion::Tints result = conversion.getTints(color.data());
    QCOMPARE((std::array<float, 4>{ result[0], result[1], result[2], result[3] }), (std::array<float, 4>{ 1.0f, 0.0f, 0.0f, 0.0f }));
    const Conversion rgbConversion(RasterTestTree::createSpace(Model::CMYK), createGroup(Model::RGB, { }), getMode());
    QCOMPARE(rgbConversion.getTints(color.data())[0], 1.0f);
    QCOMPARE(rgbConversion.getTints(color.data())[2], 0.0f);
}

void RasterColorTest::zeroComponents()
{
    // OPM 1 is only for a color given directly in DeviceCMYK in a group with four process components
    const std::array<float, 4> color = { 0.0f, 0.5f, -0.5f, 0.0f };
    const pdf::PDFColorSpacePointer cmyk = RasterTestTree::createSpace(Model::CMYK);
    QCOMPARE(Conversion(cmyk, createGroup(Model::CMYK, { "Orange" }), getMode()).getZeroComponents(color.data()), Mask(0x0D));
    QCOMPARE(Conversion(cmyk, createGroup(Model::RGB, { "Orange" }), getMode()).getZeroComponents(color.data()), Mask(0));
    const std::array<float, 1> index = { 0.0f };
    QCOMPARE(Conversion(createIndexed(cmyk, QByteArray(4, char(0)), 0), createGroup(Model::CMYK, { }), getMode()).getZeroComponents(index.data()), Mask(0));
    const RasterSourceColor separation = RasterSourceColor::separation("Missing", 0.0, RasterColorSpace::cmyk(), { 0, 0, 0, 0 });
    QCOMPARE(Conversion(RasterTestTree::createSpace(separation), createGroup(Model::CMYK, { }), getMode()).getZeroComponents(index.data()), Mask(0));
}

void RasterColorTest::effectiveSpaces()
{
    // 11.7.2: a device space means the CIE-based space of the nearest group around with the same number of components
    const auto createCalRgb = [](const QByteArray& gamma)
    {
        const pdf::PDFDocument document;
        // The parser reads the text in place, so the text has to live as long as the parser
        const QByteArray text = "[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [" + gamma + "] >>]";
        pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, parser.getObject());
    };
    const pdf::PDFColorSpacePointer outer = createCalRgb("1 1 1");
    const pdf::PDFColorSpacePointer inner = createCalRgb("2 2 2");
    const pdf::PDFColorSpacePointer rgb = RasterTestTree::createSpace(Model::RGB);
    const pdf::PDFColorSpacePointer cmyk = RasterTestTree::createSpace(Model::CMYK);
    const pdf::PDFColorSpacePointer gray = RasterTestTree::createSpace(Model::Gray);
    QCOMPARE(createGroup({ outer, inner, cmyk }, { })->getEffectiveSpace(rgb), inner);
    QCOMPARE(createGroup({ outer, rgb }, { })->getEffectiveSpace(rgb), outer);
    QCOMPARE(createGroup({ outer, inner }, { })->getEffectiveSpace(cmyk), cmyk);
    QCOMPARE(createGroup({ outer, inner }, { })->getEffectiveSpace(gray), gray);
    QCOMPARE(createGroup({ inner }, { })->getEffectiveSpace(outer), outer);
    QCOMPARE(createGroup({ rgb, cmyk }, { })->getEffectiveSpace(rgb), rgb);

    // The color is then the color of the group as it is, and so is an alternate color in DeviceRGB
    const std::array<float, 3> color = { 0.9f, 0.5f, 0.1f };
    const Conversion direct(rgb, createGroup({ inner }, { }), getMode());
    QCOMPARE(direct.getTints(color.data())[0], 1.0f - 0.9f);
    QCOMPARE(direct.getTints(color.data())[2], 1.0f - 0.1f);
    const RasterSourceColor separation = RasterSourceColor::separation("Missing", 1.0, RasterColorSpace::rgb(), { 0.75, 0.5, 0.25 });
    QCOMPARE(Conversion(RasterTestTree::createSpace(separation), createGroup({ inner }, { }), getMode()).getTints(color.data())[1], 0.5f);
}

void RasterColorTest::deviceSpaceOfGroup()
{
    // The space of a group is a device space too: /DeviceCMYK in a page with a CMYK profile is this profile, so nothing is converted. A group
    // with a space that is not allowed for blending, or a non-isolated one with a space, has the space of its parent.
    const auto drawGroup = [](const QByteArray& space, bool isIsolated)
    {
        RasterTestPage page;
        page.setGroup("/CS " + page.createIccBased(RasterTestProfiles::createCmyk(), 4));
        page.add(page.addGroup("0.2 0.4 0.6 0.1 k 50 50 100 100 re f", isIsolated, false, space) + " Do");
        RasterTestDrawOptions options;
        options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
        return draw(page, options);
    };
    const Values color = { 0.2, 0.4, 0.6, 0.1, 1.0 };
    QCOMPARE(compare(drawGroup("/DeviceCMYK", true), 100, 100, color), QString());
    QCOMPARE(compare(drawGroup("/DeviceRGB", false), 100, 100, color), QString());
    for (const QByteArray& space : { "[/Separation /Orange /DeviceGray " + RasterTestPage::createExponentialFunction({ 1 }, { 0 }) + "]", QByteArray("[/Lab << /WhitePoint [0.9505 1 1.089] >>]"), QByteArray("/Pattern") })
    {
        // With an error, but the group is painted
        RasterTestImage image = drawGroup(space, true);
        QCOMPARE(image.errors.size(), 1);
        image.errors.clear();
        QCOMPARE(compare(image, 100, 100, color), QString());
    }
    QVERIFY(!compare(drawGroup("/DeviceRGB", true), 100, 100, color).isEmpty());
}

void RasterColorTest::defaultSpaceIsSpaceOfGroup_data()
{
    QTest::addColumn<QByteArray>("defaultName");
    QTest::addColumn<QByteArray>("deviceSpace");
    QTest::addColumn<QByteArray>("color");
    QTest::addColumn<Values>("expected");
    QTest::newRow("CMYK") << QByteArray("DefaultCMYK") << QByteArray("/DeviceCMYK") << QByteArray("0 0 0 1 k") << Values{ 0, 0, 0, 1, 1 };
    QTest::newRow("CMYK, four inks") << QByteArray("DefaultCMYK") << QByteArray("/DeviceCMYK") << QByteArray("0.1 0.2 0.3 0.4 k") << Values{ 0.1, 0.2, 0.3, 0.4, 1 };
    QTest::newRow("RGB") << QByteArray("DefaultRGB") << QByteArray("/DeviceRGB") << QByteArray("0.9 0.5 0.2 rg") << Values{ 0.9, 0.5, 0.2, 1 };
    QTest::newRow("gray") << QByteArray("DefaultGray") << QByteArray("/DeviceGray") << QByteArray("0.3 g") << Values{ 0.3, 1 };
}

void RasterColorTest::defaultSpaceIsSpaceOfGroup()
{
    // 8.6.5.6, 11.7.2: a device color is passed unchanged to the default color space. When it is the profile of the group, nothing is converted;
    // a way through CIE XYZ would make 300 % of a black. So it is in a nested group in the device space, too. Another profile converts.
    QFETCH(QByteArray, defaultName);
    QFETCH(QByteArray, deviceSpace);
    QFETCH(QByteArray, color);
    QFETCH(Values, expected);

    const int componentCount = int(expected.size()) - 1;
    const auto createProfile = [componentCount](bool isOther)
    {
        return componentCount == 4 ? RasterTestProfiles::createCmyk(false, isOther) : componentCount == 3 ? RasterTestProfiles::createRgb(isOther ? 2.0 : 1.0) : RasterTestProfiles::createGray(isOther ? 2.0 : 1.0);
    };
    // A profile has the time of its creation, so two of them can differ
    const QByteArray profile = createProfile(false);
    const QByteArray otherProfile = createProfile(true);
    for (const bool isOther : { false, true })
    {
        for (const bool isNested : { false, true })
        {
            RasterTestPage page;
            page.setGroup("/CS " + page.createIccBased(profile, componentCount));
            page.setResource("ColorSpace", defaultName, page.createIccBased(isOther ? otherProfile : profile, componentCount));
            const QByteArray content = color + " 50 50 100 100 re f";
            page.add(isNested ? QByteArray(page.addGroup(content, true, false, deviceSpace) + " Do") : content);
            RasterTestDrawOptions options;
            options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
            const QString failure = compare(draw(page, options), 100, 100, expected);
            // Black is black in all of them
            QVERIFY2(failure.isEmpty() || isOther, qPrintable(QString("Nested %1: %2").arg(isNested).arg(failure)));
            QVERIFY(!isOther || !failure.isEmpty() || color == "0 0 0 1 k");
        }
    }
}

void RasterColorTest::overprintModeWithDefaultCmyk()
{
    // 8.6.5.7, 8.6.7: the magenta 0.8 over the backdrop with OPM 1. Given in DeviceCMYK it keeps the other inks, also when /DefaultCMYK replaces
    // the space by the profile of the group (nothing is converted). Everything else paints all four.
    struct Case
    {
        const char* name;
        bool isOther;               ///< /DefaultCMYK is another profile
        QByteArray content;         ///< Paints the square 50 50 100 100
        bool isKept;
    };
    const QByteArray area = " 50 50 100 100 re f";
    const std::vector<Case> cases = { { "k", false, "0 0.8 0 0 k" + area, true },
                                      { "K", false, "0 0.8 0 0 K 100 w 50 100 m 150 100 l S", true },
                                      { "cs", false, "/DeviceCMYK cs 0 0.8 0 0 scn" + area, true },
                                      { "name in the resources", false, "NAME cs 0 0.8 0 0 scn" + area, true },
                                      { "array in the resources", false, "ARRAY cs 0 0.8 0 0 scn" + area, true },
                                      { "stroke, array in the resources", false, "ARRAY CS 0 0.8 0 0 SCN 100 w 50 100 m 150 100 l S", true },
                                      { "name of /DefaultCMYK", false, "/DefaultCMYK cs 0 0.8 0 0 scn" + area, false },
                                      { "name, another profile", true, "NAME cs 0 0.8 0 0 scn" + area, false },
                                      { "uncolored pattern, name", false, "NAMEDPATTERN cs 0 0.8 0 0 UNCOLORED scn" + area, true },
                                      { "uncolored pattern, array", false, "ARRAYPATTERN cs 0 0.8 0 0 UNCOLORED scn" + area, true },
                                      { "uncolored pattern, resources", false, "RESOURCEPATTERN cs 0 0.8 0 0 UNCOLORED scn" + area, true },
                                      { "uncolored pattern, ICCBased", false, "PROFILEPATTERN cs 0 0.8 0 0 UNCOLORED scn" + area, false },
                                      { "text", false, "0 0.8 0 0 k BT FONT 100 Tf 50 50 Td (A) Tj ET", true },
                                      { "stencil", false, "0 0.8 0 0 k q 100 0 0 100 50 50 cm STENCIL Do Q", true },
                                      { "another profile", true, "0 0.8 0 0 k" + area, false },
                                      { "nested group", false, "GROUP Do", true },
                                      { "nested group, array", false, "GROUPOFARRAY Do", true },
                                      { "ICCBased", false, "ICC cs 0 0.8 0 0 scn" + area, false },
                                      { "Separation", false, "SEPARATION cs 1 scn" + area, false },
                                      { "form with the profile of the group", true, "FORM Do", true },
                                      { "form with another profile", false, "OTHERFORM Do", false },
                                      { "color of the page in a form", false, "0 0.8 0 0 k EMPTYFORM Do", true },
                                      { "image", false, "q 100 0 0 100 50 50 cm IMAGE Do Q", false },
                                      { "image, array", false, "q 100 0 0 100 50 50 cm IMAGEOFARRAY Do Q", false },
                                      { "sh", false, "q 50 50 100 100 re W n SHADING sh Q", false },
                                      { "shading pattern", false, "/Pattern cs PATTERN scn" + area, false } };
    for (const Case& testCase : cases)
    {
        RasterTestPage page;
        const QByteArray profile = page.createIccBased(RasterTestProfiles::createCmyk(), 4);
        const QByteArray otherProfile = page.createIccBased(RasterTestProfiles::createCmyk(false, true), 4);
        page.setGroup("/CS " + profile);
        page.setResource("ColorSpace", "DefaultCMYK", testCase.isOther ? otherProfile : profile);
        const auto getResources = [](const QByteArray& defaultSpace) { return QByteArray("/Resources << /ColorSpace << /DefaultCMYK " + defaultSpace + " >> >>"); };
        const QByteArray shading = "/ShadingType 2 /ColorSpace /DeviceCMYK /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 0, 0.8, 0, 0 }, { 0, 0.8, 0, 0 });
        const QByteArray object = "0 0.8 0 0 k" + area;
        QByteArray content = testCase.content;
        const auto replace = [&content](const QByteArray& name, const std::function<QByteArray()>& create)
        {
            if (content.contains(name))
            {
                content.replace(name, create());
            }
        };
        // A longer name before the shorter one in it
        replace("NAMEDPATTERN", [&]() { return page.addColorSpace("[/Pattern /DeviceCMYK]"); });
        replace("ARRAYPATTERN", [&]() { return page.addColorSpace("[/Pattern [/DeviceCMYK]]"); });
        replace("RESOURCEPATTERN", [&]() { return page.addColorSpace("[/Pattern " + page.addColorSpace("/DeviceCMYK") + "]"); });
        replace("PROFILEPATTERN", [&]() { return page.addColorSpace("[/Pattern " + profile + "]"); });
        replace("UNCOLORED", [&]() { return page.addTilingPattern(page.addState("/op true /OPM 1") + " gs 0 0 40 40 re f", QRectF(0, 0, 40, 40), 40, 40, QTransform(), false); });
        replace("GROUPOFARRAY", [&]() { return page.addGroup(object, false, false, "[/DeviceCMYK]"); });
        replace("IMAGEOFARRAY", [&]() { return page.addImage(RasterTestImageData{ 1, 1, 8, "[/DeviceCMYK]", { 0, 204, 0, 0 }, QByteArray() }); });
        replace("NAME", [&]() { return page.addColorSpace("/DeviceCMYK"); });
        replace("ARRAY", [&]() { return page.addColorSpace("[/DeviceCMYK]"); });
        replace("EMPTYFORM", [&]() { return page.addForm(area.trimmed()); });
        replace("OTHERFORM", [&]() { return page.addForm(object, getResources(otherProfile)); });
        replace("FORM", [&]() { return page.addForm(object, getResources(profile)); });
        replace("FONT", [&]() { return page.addOutlineFont(); });
        replace("STENCIL", [&]() { return page.addImage(RasterTestImageData{ 1, 1, 1, QByteArray(), { 0 }, "/ImageMask true" }); });
        replace("IMAGE", [&]() { return page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceCMYK", { 0, 204, 0, 0 }, QByteArray() }); });
        replace("GROUP", [&]() { return page.addGroup(object, false, false, "/DeviceCMYK"); });
        replace("ICC", [&]() { return page.addColorSpace(profile); });
        replace("SEPARATION", [&]() { return page.addColorSpace(RasterTestPage::createSeparation("Missing", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.8, 0, 0 })); });
        replace("SHADING", [&]() { return page.addShading(shading); });
        replace("PATTERN", [&]() { return page.addShadingPattern(shading); });

        // The backdrop is given in the space of the group itself
        page.add(page.addColorSpace(profile) + " cs 0.2 0.4 0.6 0.3 scn 0 0 200 200 re f " + page.addState("/op true /OP true /OPM 1") + " gs " + content);
        RasterTestDrawOptions options;
        options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
        const RasterTestImage image = draw(page, options);
        QVERIFY2(image.isValid() && image.errors.empty(), qPrintable(QString("%1: %2").arg(testCase.name, image.errors.join("; "))));
        if (testCase.isKept)
        {
            const QString failure = compare(image, 100, 100, { 0.2, 0.8, 0.6, 0.3, 1 });
            QVERIFY2(failure.isEmpty(), qPrintable(QString("%1: %2").arg(testCase.name, failure)));
        }
        else
        {
            // Nothing of the cyan and of the black is left; another profile can make other tints of the magenta and the yellow
            QVERIFY2(std::abs(image.getValue(100, 100, 3)) < 0.1f && image.getValue(100, 100, 1) > 0.5f && std::abs(image.getValue(100, 100, 0) - 0.2f) > 0.05f, testCase.name);
        }
    }
}

void RasterColorTest::equalProfiles()
{
    // Two spaces with the same profile and range are equal, also when the device space behind them is another object (remapped or not)
    RasterTestPage page;
    const QByteArray rgb = RasterTestProfiles::createRgb(1.0);
    const QByteArray stream = page.addStream("/N 3", rgb);
    const std::vector<QByteArray> texts = { "[/ICCBased " + stream + "]",
                                            "[/ICCBased " + page.addStream("/N 3 /Alternate [/ICCBased " + stream + "]", rgb) + "]",
                                            "[/ICCBased " + page.addStream("/N 3 /Range [0 1 0 1 0 0.5]", rgb) + "]",
                                            "[/ICCBased " + page.addStream("/N 3", RasterTestProfiles::createRgb(2.0)) + "]",
                                            "[/ICCBased " + page.addStream("/N 4", rgb) + "]",
                                            "[/ICCBased " + page.addStream("/N 3 /Alternate /DeviceRGB", QByteArray()) + "]",
                                            "[/ICCBased " + page.addStream("/N 3 /Alternate [/ICCBased " + stream + "]", QByteArray()) + "]" };
    const pdf::PDFDocument document = page.build();
    std::vector<pdf::PDFColorSpacePointer> spaces;
    for (const QByteArray& text : texts)
    {
        spaces.push_back(parseSpace(text, document));
    }
    for (size_t i = 0; i < spaces.size(); ++i)
    {
        for (size_t j = 0; j < spaces.size(); ++j)
        {
            // The last two have no profile, so their colors are those of the alternate spaces
            const bool isEqual = i == j || (i <= 1 && j <= 1);
            QVERIFY2(spaces[i]->equals(spaces[j].data()) == isEqual, qPrintable(QString("%1 and %2").arg(i).arg(j)));
        }
    }

    // The alternate space is not used with a valid profile of gray or CMYK either
    RasterTestPage otherPage;
    const QByteArray inks = otherPage.createDeviceN({ "Orange", "Green", "Violet", "Black" }, { { 0, 0.5, 1, 0 }, { 1, 0, 1, 0 }, { 1, 1, 0, 0 }, { 0, 0, 0, 1 } });
    std::vector<std::pair<QByteArray, QByteArray>> pairs;
    for (const auto& [count, profile, alternate] : { std::tuple(QByteArray("1"), RasterTestProfiles::createGray(1.0), QByteArray("[/CalGray << /WhitePoint [0.9505 1 1.089] /Gamma 3 >>]")), std::tuple(QByteArray("4"), RasterTestProfiles::createCmyk(), inks) })
    {
        pairs.emplace_back("[/ICCBased " + otherPage.addStream("/N " + count, profile) + "]", "[/ICCBased " + otherPage.addStream("/N " + count + " /Alternate " + alternate, profile) + "]");
    }
    const pdf::PDFDocument otherDocument = otherPage.build();
    for (const auto& [first, second] : pairs)
    {
        QVERIFY2(parseSpace(first, otherDocument)->equals(parseSpace(second, otherDocument).data()), first.constData());
    }
}

void RasterColorTest::equalSpaces()
{
    // Two objects with the same definition are equal. Everything that changes a color makes them different: the first space of each group is
    // changed in one place in the others.
    RasterTestPage page;
    std::array<std::vector<std::pair<QByteArray, QByteArray>>, 2> texts;
    for (auto& list : texts)
    {
        const auto add = [&list](const QByteArray& name, const QByteArray& text) { list.emplace_back(name, text); };
        const auto separation = [](const QByteArray& function, const QByteArray& alternate = "/DeviceCMYK", const QByteArray& name = "/Orange") { return "[/Separation " + name + " " + alternate + " " + function + "]"; };
        const auto exponential = [](const QByteArray& c0, const QByteArray& c1, const QByteArray& exponent, const QByteArray& domain, const QByteArray& entries = QByteArray())
        {
            return "<< /FunctionType 2 /Domain [" + domain + "] /C0 [" + c0 + "] /C1 [" + c1 + "] /N " + exponent + entries + " >>";
        };
        const QByteArray function = exponential("0 0 0 0", "0 0.5 1 0", "1", "0 1");
        add("exponential", separation(function));
        add("C0", separation(exponential("0 0 0.1 0", "0 0.5 1 0", "1", "0 1")));
        add("C1", separation(exponential("0 0 0 0", "0 0.4 1 0", "1", "0 1")));
        add("exponent", separation(exponential("0 0 0 0", "0 0.5 1 0", "1.5", "0 1")));
        add("domain", separation(exponential("0 0 0 0", "0 0.5 1 0", "1", "0 0.5")));
        add("range", separation(exponential("0 0 0 0", "0 0.5 1 0", "1", "0 1", " /Range [0 1 0 1 0 0.5 0 1]")));
        add("colorant", separation(function, "/DeviceCMYK", "/Green"));
        add("alternate space", separation(exponential("0 0 0", "0 0.5 1", "1", "0 1"), "/DeviceRGB"));
        add("another alternate space", separation(exponential("0 0 0", "0 0.5 1", "1", "0 1"), "[/CalRGB << /WhitePoint [0.9505 1 1.089] >>]"));

        const auto sampled = [&page](const QByteArray& entries, const QByteArray& data) { return page.addStream("/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1 0 1] /BitsPerSample 8 " + entries, data); };
        const QByteArray samples("\x00\x00\x00\x00\x00\x80\xFF\x00", 8);
        add("sampled", separation(sampled("/Size [2]", samples)));
        add("samples", separation(sampled("/Size [2]", QByteArray("\x00\x00\x00\x00\x00\x81\xFF\x00", 8))));
        add("encode", separation(sampled("/Size [2] /Encode [1 0]", samples)));
        add("decode", separation(sampled("/Size [2] /Decode [0 1 0 1 0 0.5 0 1]", samples)));
        add("size", separation(sampled("/Size [1]", samples)));

        const auto stitching = [](const QByteArray& first, const QByteArray& second, const QByteArray& bounds, const QByteArray& encode)
        {
            return "<< /FunctionType 3 /Domain [0 1] /Functions [" + first + " " + second + "] /Bounds [" + bounds + "] /Encode [" + encode + "] >>";
        };
        add("stitching", separation(stitching(function, function, "0.5", "0 1 1 0")));
        add("partial function", separation(stitching(function, exponential("0 0 0 0", "0 0.5 1 0", "2", "0 1"), "0.5", "0 1 1 0")));
        add("bounds", separation(stitching(function, function, "0.6", "0 1 1 0")));
        add("first encode", separation(stitching(function, function, "0.5", "0.1 1 1 0")));
        add("second encode", separation(stitching(function, function, "0.5", "0 1 1 0.1")));

        const auto program = [&page](const QByteArray& text) { return page.addStream("/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1 0 1]", text); };
        add("program", separation(program("{ dup 0.5 mul exch 0 exch 0 }")));
        add("number of a program", separation(program("{ dup 0.6 mul exch 0 exch 0 }")));
        add("integer of a program", separation(program("{ dup 0.5 mul exch 1 exch 0 }")));
        add("type of a number of a program", separation(program("{ dup 0.5 mul exch 0.0 exch 0 }")));
        add("operator of a program", separation(program("{ dup 0.5 add exch 0 exch 0 }")));
        add("condition of a program", separation(program("{ dup 0.5 gt { 0.1 } { 0.2 } ifelse exch 0 exch 0 }")));
        add("logical value of a program", separation(program("{ true { 0.1 } { 0.2 } ifelse exch 0 exch 0 }")));
        add("another logical value of a program", separation(program("{ false { 0.1 } { 0.2 } ifelse exch 0 exch 0 }")));

        add("DeviceN", page.createDeviceN({ "Orange", "Green" }, { { 0, 0.5, 1, 0 }, { 1, 0, 1, 0 } }));
        add("function of DeviceN", page.createDeviceN({ "Orange", "Green" }, { { 0, 0.5, 1, 0 }, { 0.9, 0, 1, 0 } }));
        add("colorant of DeviceN", page.createDeviceN({ "Orange", "Lime" }, { { 0, 0.5, 1, 0 }, { 1, 0, 1, 0 } }));

        add("Indexed", "[/Indexed /DeviceRGB 1 <000000FF8000>]");
        add("table", "[/Indexed /DeviceRGB 1 <000000FF8100>]");
        add("last index", "[/Indexed /DeviceRGB 0 <000000FF8000>]");
        add("base space", "[/Indexed [/CalRGB << /WhitePoint [0.9505 1 1.089] >>] 1 <000000FF8000>]");
        add("function of the base space", "[/Indexed " + separation(function) + " 1 <00FF>]");
        add("another function of the base space", "[/Indexed " + separation(exponential("0 0 0 0", "0 0.4 1 0", "1", "0 1")) + " 1 <00FF>]");

        add("CalRGB", "[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [2 2 2] >>]");
        add("gamma of CalRGB", "[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [2 2 1.9] >>]");
        add("matrix of CalRGB", "[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [2 2 2] /Matrix [0.4 0.2 0 0.4 0.7 0.1 0.2 0.1 0.9] >>]");
        add("white point of CalRGB", "[/CalRGB << /WhitePoint [0.9642 1 0.8249] /Gamma [2 2 2] >>]");
        add("CalGray", "[/CalGray << /WhitePoint [0.9505 1 1.089] /Gamma 2 >>]");
        add("gamma of CalGray", "[/CalGray << /WhitePoint [0.9505 1 1.089] /Gamma 1.9 >>]");
        add("Lab", "[/Lab << /WhitePoint [0.9505 1 1.089] >>]");
        add("range of Lab", "[/Lab << /WhitePoint [0.9505 1 1.089] /Range [-100 100 -100 90] >>]");

        // The alternate space of a text that is no profile, and of a profile with another number of components
        for (const QByteArray& profile : { QByteArray("This is no profile, only a text. ").repeated(5), RasterTestProfiles::createGray(1.0) })
        {
            add("refused profile", "[/ICCBased " + page.addStream("/N 3 /Alternate /DeviceRGB", profile) + "]");
            add("alternate space of a refused profile", "[/ICCBased " + page.addStream("/N 3 /Alternate [/CalRGB << /WhitePoint [0.9505 1 1.089] >>]", profile) + "]");
        }
        add("refused profile of CMYK", "[/ICCBased " + page.addStream("/N 4 /Alternate /DeviceCMYK", RasterTestProfiles::createRgb(1.0)) + "]");
        add("alternate space of a refused profile of CMYK", "[/ICCBased " + page.addStream("/N 4 /Alternate " + page.createDeviceN({ "Orange", "Green", "Violet", "Black" }, { { 0, 0.5, 1, 0 }, { 1, 0, 1, 0 }, { 1, 1, 0, 0 }, { 0, 0, 0, 1 } }), RasterTestProfiles::createRgb(1.0)) + "]");
    }

    // The attributes have no effect on the colors (Table 71)
    const QByteArray deviceN = page.createDeviceN({ "Orange", "Green" }, { { 0, 0.5, 1, 0 }, { 1, 0, 1, 0 } });
    const QByteArray deviceNWithAttributes = deviceN.chopped(1) + " << /Subtype /DeviceN /MixingHints << /Solidities << /Orange 0.5 >> >> >>]";

    const pdf::PDFDocument document = page.build();
    std::array<std::vector<pdf::PDFColorSpacePointer>, 2> spaces;
    for (size_t i = 0; i < texts.size(); ++i)
    {
        for (const auto& [name, text] : texts[i])
        {
            spaces[i].push_back(parseSpace(text, document));
        }
    }
    for (size_t i = 0; i < spaces[0].size(); ++i)
    {
        QVERIFY(spaces[0][i]->equals(spaces[0][i].data()));
        for (size_t j = 0; j < spaces[1].size(); ++j)
        {
            QVERIFY2(spaces[0][i]->equals(spaces[1][j].data()) == (i == j), qPrintable(texts[0][i].first + " and " + texts[1][j].first));
        }
    }
    QVERIFY(parseSpace(deviceN, document)->equals(parseSpace(deviceNWithAttributes, document).data()));

    // The functions alone
    const pdf::PDFFunctionPtr identity = std::make_shared<pdf::PDFIdentityFunction>();
    const pdf::PDFFunctionPtr tint = static_cast<const pdf::PDFSeparationColorSpace*>(spaces[0][0].data())->getTintTransform();
    QVERIFY(pdf::PDFFunction::isEqual(identity, std::make_shared<pdf::PDFIdentityFunction>()));
    QVERIFY(!pdf::PDFFunction::isEqual(identity, tint) && !pdf::PDFFunction::isEqual(tint, identity));
    QVERIFY(!pdf::PDFFunction::isEqual(identity, nullptr) && !pdf::PDFFunction::isEqual(nullptr, identity) && pdf::PDFFunction::isEqual(nullptr, nullptr));
}

void RasterColorTest::rangeOfGroupSpace_data()
{
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::newRow("from 0.2") << 0.2 << 1.0;
    QTest::newRow("to 0.8") << 0.0 << 0.8;
    QTest::newRow("to 0.9") << 0.0 << 0.9;
}

void RasterColorTest::rangeOfGroupSpace()
{
    // 8.6.5.5: a color out of /Range is replaced by the nearest valid one, also when the group has the same space and nothing is converted
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    RasterTestPage page;
    const QByteArray range = RasterTestPage::numbers({ minimum, maximum });
    const QByteArray space = "[/ICCBased " + page.addStream("/N 3 /Range [" + range + " " + range + " " + range + "]", RasterTestProfiles::createRgb(1.0)) + "]";
    page.setGroup("/CS " + space);
    page.add(page.addShading("/ShadingType 2 /ColorSpace " + space + " /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 1, 1 })) + " sh");
    RasterTestDrawOptions options;
    options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    const RasterTestImage image = draw(page, options);
    for (const int x : { 0, 30, 100, 170, 199 })
    {
        const double value = std::clamp((x + 0.5) / 200.0, minimum, maximum);
        const QString failure = compare(image, x, 100, { value, value, value, 1.0 }, 1.0e-4);
        QVERIFY2(failure.isEmpty(), qPrintable(QString("Pixel %1: %2").arg(x).arg(failure)));
    }
}

RasterColorTest::Values RasterColorTest::getSrgbFromLab(const Values& lab)
{
    // CIE 15: L*a*b* of the white D50 to XYZ, then the matrix of sRGB adapted to D50 (Bradford) and the curve of IEC 61966-2-1
    const auto decode = [](double t) { return t >= 6.0 / 29.0 ? t * t * t : 3.0 * (6.0 / 29.0) * (6.0 / 29.0) * (t - 4.0 / 29.0); };
    const double y = (lab[0] + 16.0) / 116.0;
    const std::array<double, 3> xyz = { 0.9642 * decode(y + lab[1] / 500.0), decode(y), 0.8249 * decode(y - lab[2] / 200.0) };
    static constexpr std::array<std::array<double, 3>, 3> MATRIX = { { { 3.1338561, -1.6168667, -0.4906146 }, { -0.9787684, 1.9161415, 0.0334540 }, { 0.0719453, -0.2289914, 1.4052427 } } };
    Values rgb;
    for (const std::array<double, 3>& row : MATRIX)
    {
        const double linear = std::clamp(row[0] * xyz[0] + row[1] * xyz[1] + row[2] * xyz[2], 0.0, 1.0);
        rgb.push_back(linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055);
    }
    return rgb;
}

void RasterColorTest::labProfile_data()
{
    QTest::addColumn<QByteArray>("entries");
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    // The ranges are those of Table 68, only a valid /Range of the document limits a* and b* more
    QTest::newRow("no range") << QByteArray() << -128.0 << 127.0;
    QTest::newRow("range with a wrong number of values") << QByteArray("/Range [0 1 0 1]") << -128.0 << 127.0;
    QTest::newRow("range with the maximum before the minimum") << QByteArray("/Range [100 0 127 -128 127 -128]") << -128.0 << 127.0;
    QTest::newRow("range with one wrong pair") << QByteArray("/Range [0 100 -20 20 20 -20]") << -128.0 << 127.0;
    QTest::newRow("range with an item that is not a number") << QByteArray("/Range [0 100 /X 20 -20 20]") << -128.0 << 127.0;
    QTest::newRow("longer range") << QByteArray("/Range [0 100 -20 20 -20 20 0 1]") << -128.0 << 127.0;
    QTest::newRow("range of the profile") << QByteArray("/Range [0 100 -128 127 -128 127]") << -128.0 << 127.0;
    QTest::newRow("a part of the range") << QByteArray("/Range [0 100 -20 20 -20 20]") << -20.0 << 20.0;
    QTest::newRow("alternate space Lab") << QByteArray("/Alternate [/Lab << /WhitePoint [0.9642 1 0.8249] /Range [-128 127 -128 127] >>]") << -128.0 << 127.0;
    QTest::newRow("alternate space DeviceRGB") << QByteArray("/Alternate /DeviceRGB") << -128.0 << 127.0;
}

void RasterColorTest::labProfile()
{
    // 8.6.5.5: a profile, whose space is L*a*b*. A color of an operator and of a shading is limited to the ranges, the samples of an image and
    // the bytes of an Indexed table are scaled to them (8.9.5.2, 8.6.6.3).
    QFETCH(QByteArray, entries);
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    const std::vector<Values> colors = { { 60, 40, -30 }, { 80, -50, 50 }, { 40, 0, 0 } };

    RasterTestPage page;
    const QByteArray profile = page.addStream("/N 3 " + entries, RasterTestProfiles::createLab());
    const QByteArray space = "[/ICCBased " + profile + "]";
    const QByteArray name = page.addColorSpace(space);
    const std::vector<QByteArray> kinds = { "color", "image of 8 bits", "image of 16 bits", "Indexed image", "shading" };
    std::map<std::pair<size_t, size_t>, Values> expected;
    const auto getArea = [](size_t kind, size_t color) { return QRectF(10.0 + 30.0 * double(kind), 10.0 + 30.0 * double(color), 20.0, 20.0); };
    for (size_t i = 0; i < colors.size(); ++i)
    {
        const Values& color = colors[i];
        // The bytes, which are the color itself for the whole range: 255 steps from -128 to 127
        const std::vector<unsigned char> bytes = { static_cast<unsigned char>(std::lround(color[0] * 2.55)), static_cast<unsigned char>(color[1] + 128.0), static_cast<unsigned char>(color[2] + 128.0) };
        const auto scale = [minimum, maximum](unsigned char byte) { return minimum + (maximum - minimum) * byte / 255.0; };
        const Values limited = { color[0], std::clamp(color[1], minimum, maximum), std::clamp(color[2], minimum, maximum) };
        const Values scaled = { bytes[0] / 2.55, scale(bytes[1]), scale(bytes[2]) };
        const std::vector<RasterTestImageData> images = { { 1, 1, 8, space, { bytes[0], bytes[1], bytes[2] }, QByteArray() },
                                                          { 1, 1, 16, space, { bytes[0] * 257u, bytes[1] * 257u, bytes[2] * 257u }, QByteArray() },
                                                          { 1, 1, 8, RasterTestPage::createIndexed(space, bytes, 3), { 0 }, QByteArray() } };
        page.add(name + " cs " + RasterTestPage::numbers(color) + " sc " + RasterTestPage::rect(getArea(0, i)) + "f ");
        expected[{ 0, i }] = limited;
        for (size_t j = 0; j < images.size(); ++j)
        {
            const QRectF area = getArea(j + 1, i);
            page.add("q " + RasterTestPage::concat(QTransform(area.width(), 0, 0, area.height(), area.left(), area.top())) + page.addImage(images[j]) + " Do Q ");
            expected[{ j + 1, i }] = scaled;
        }
        const QByteArray shading = page.addShading("/ShadingType 2 /ColorSpace " + space + " /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction(color, color));
        page.add("q " + RasterTestPage::rect(getArea(4, i)) + "W n " + shading + " sh Q ");
        expected[{ 4, i }] = limited;
    }

    const pdf::PDFDocument document = page.build();
    RasterTestDrawer::Drawers drawers = RasterTestDrawer::createNormalDrawers();
    drawers.push_back(std::make_unique<RasterTestTileDrawer>(RasterTestImage::Kind::Paper));
    for (const auto colorManagement : { RasterTestDrawOptions::ColorManagement::LittleCms, RasterTestDrawOptions::ColorManagement::Simple })
    {
        RasterTestDrawOptions options;
        options.colorManagement = colorManagement;
        for (const auto& drawer : drawers)
        {
            const RasterTestImage image = drawer->draw(document, 0, options);
            QVERIFY2(image.isValid() && image.errors.isEmpty(), qPrintable(drawer->getName() + ": " + image.errors.join("; ")));
            for (const auto& [square, lab] : expected)
            {
                const QPointF center = getArea(square.first, square.second).center();
                const Values rgb = getSrgbFromLab(lab);
                for (size_t channel = 0; channel < 3; ++channel)
                {
                    const double value = image.getValue(int(center.x()), image.height - 1 - int(center.y()), qsizetype(channel));
                    QVERIFY2(std::abs(value - rgb[channel]) < 2.0 / 255.0, qPrintable(QString("%1, color management %2, %3, color %4, channel %5: %6, expected %7").arg(drawer->getName()).arg(int(colorManagement))
                                                                                     .arg(QString::fromLatin1(kinds[square.first])).arg(square.second).arg(channel).arg(value * 255.0).arg(rgb[channel] * 255.0)));
                }
            }
        }
    }
}

void RasterColorTest::labProfileOfGroup()
{
    // 11.6.6: a space with a lightness and chromaticities is not for blending, the group is painted in the space of its parent
    RasterTestPage page;
    const QByteArray space = page.createIccBased(RasterTestProfiles::createLab(), 3);
    page.setGroup("/CS /DeviceRGB");
    page.add(page.addGroup("1 0.5 0 rg 50 50 100 100 re f", true, false, space) + " Do");
    RasterTestDrawOptions options;
    options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    RasterTestImage image = draw(page, options);
    QCOMPARE(image.errors, QStringList("Transparency group blending color space is invalid."));
    image.errors.clear();
    const QString failure = compare(image, 100, 100, { 1.0, 0.5, 0.0, 1.0 });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterColorTest::brokenProfile()
{
    // The color management cannot read the profile: DeviceRGB is used by /N (Table 65), and both renderers report it once
    const std::vector<QByteArray> kinds = { "color", "image", "shading" };
    for (const QByteArray& kind : kinds)
    {
        RasterTestPage page;
        const QByteArray space = page.createIccBased("This is no profile, only a text that is long enough for the header of a profile. It has more than 128 bytes, so the reading ends by its content.", 3);
        if (kind == "color")
        {
            page.add(page.addColorSpace(space) + " cs 1 0.2 0 sc 50 50 100 100 re f");
        }
        else if (kind == "image")
        {
            page.add("100 0 0 100 50 50 cm " + page.addImage(RasterTestImageData{ 1, 1, 8, space, { 255, 51, 0 }, QByteArray() }) + " Do");
        }
        else
        {
            page.add("50 50 100 100 re W n " + page.addShading("/ShadingType 2 /ColorSpace " + space + " /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 1, 0.2, 0 }, { 1, 0.2, 0 })) + " sh");
        }

        const pdf::PDFDocument document = page.build();
        RasterTestDrawOptions options;
        options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
        RasterTestDrawer::Drawers drawers = RasterTestDrawer::createNormalDrawers();
        drawers.push_back(std::make_unique<RasterTestTileDrawer>(RasterTestImage::Kind::Paper));
        for (const auto& drawer : drawers)
        {
            RasterTestImage image = drawer->draw(document, 0, options);
            QVERIFY2(image.errors == QStringList("Conversion from icc profile space to output device using CMS failed."), qPrintable(kind + ", " + drawer->getName().toLatin1() + ": " + image.errors.join("; ").toLatin1()));
            image.errors.clear();
            const QString failure = compare(image, 100, 100, { 1.0, 0.2, 0.0 }, 1.5 / 255.0);
            QVERIFY2(failure.isEmpty(), qPrintable(kind + ", " + drawer->getName().toLatin1() + ": " + failure.toLatin1()));
        }
    }
}

void RasterColorTest::nearestValidColors_data()
{
    QTest::addColumn<QByteArray>("space");
    QTest::addColumn<QList<float>>("color");
    QTest::addColumn<QList<float>>("nearest");
    QTest::newRow("RGB over 1") << QByteArray("/DeviceRGB") << QList<float>{ 1.5f, 0.5f, 0.25f } << QList<float>{ 1.0f, 0.5f, 0.25f };
    QTest::newRow("RGB under 0 and over 1") << QByteArray("/DeviceRGB") << QList<float>{ -0.5f, 0.5f, 3.0f } << QList<float>{ 0.0f, 0.5f, 1.0f };
    QTest::newRow("CMYK") << QByteArray("/DeviceCMYK") << QList<float>{ -1.0f, 0.3f, 2.0f, 0.1f } << QList<float>{ 0.0f, 0.3f, 1.0f, 0.1f };
    QTest::newRow("gray over 1") << QByteArray("/DeviceGray") << QList<float>{ 1.25f } << QList<float>{ 1.0f };
    QTest::newRow("gray under 0") << QByteArray("/DeviceGray") << QList<float>{ -0.25f } << QList<float>{ 0.0f };
    QTest::newRow("Lab") << QByteArray("[/Lab << /WhitePoint [0.9505 1 1.089] /Range [-20 30 -40 50] >>]") << QList<float>{ 60.0f, 90.0f, -90.0f } << QList<float>{ 60.0f, 30.0f, -40.0f };
    QTest::newRow("Lab, lightness") << QByteArray("[/Lab << /WhitePoint [0.9505 1 1.089] /Range [-20 30 -40 50] >>]") << QList<float>{ 120.0f, -90.0f, 90.0f } << QList<float>{ 100.0f, -20.0f, 50.0f };
    QTest::newRow("ICC") << QByteArray("ICC [0 1 0.25 1 0 0.5]") << QList<float>{ 1.5f, -0.5f, 0.9f } << QList<float>{ 1.0f, 0.25f, 0.5f };
    QTest::newRow("ICC, range from 0.25") << QByteArray("ICC [0.25 1 0 1 0 1]") << QList<float>{ 0.1f, -0.5f, 1.5f } << QList<float>{ 0.25f, 0.0f, 1.0f };
    QTest::newRow("ICC, range to 0.5") << QByteArray("ICC [0 1 0 1 0 0.5]") << QList<float>{ 0.1f, 2.0f, 0.75f } << QList<float>{ 0.1f, 1.0f, 0.5f };
    QTest::newRow("Indexed over Lab") << QByteArray("[/Indexed [/Lab << /WhitePoint [0.9505 1 1.089] /Range [-20 30 -40 50] >>] 1 <80FF00400000>]") << QList<float>{ 7.0f } << QList<float>{ 1.0f };
    QTest::newRow("not a number") << QByteArray("/DeviceRGB") << QList<float>{ std::numeric_limits<float>::quiet_NaN(), 0.5f, std::numeric_limits<float>::infinity() } << QList<float>{ 0.0f, 0.5f, 0.0f };
}

void RasterColorTest::nearestValidColors()
{
    // 8.6.5.6 and the ranges of the spaces: a color out of the range has the same bits as the nearest valid one, in every group, also through
    // profiles, which would extrapolate; one color (a path) and rows of them (images, shadings) alike
    QFETCH(QByteArray, space);
    QFETCH(QList<float>, color);
    QFETCH(QList<float>, nearest);

    RasterTestPage page;
    const QByteArray icc = "[/ICCBased " + page.addStream("/N 3 /Range " + (space.startsWith("ICC") ? space.mid(4) : QByteArray("[0 1 0 1 0 1]")), RasterTestProfiles::createRgb(1.0)) + "]";
    const pdf::PDFDocument document = page.build();
    const pdf::PDFColorSpacePointer source = parseSpace(space.startsWith("ICC") ? icc : space, document);
    const std::vector<pdf::PDFColorSpacePointer> targets = { RasterTestTree::createSpace(Model::Gray), RasterTestTree::createSpace(Model::RGB), RasterTestTree::createSpace(Model::CMYK), parseSpace(icc, document) };
    for (const pdf::PDFCMSPointer& cms : { createLittleCms(), pdf::PDFCMSPointer(new pdf::PDFCMSGeneric()) })
    {
        for (const pdf::PDFColorSpacePointer& target : targets)
        {
            const auto group = std::make_shared<pdf::PDFRasterGroupColors>();
            group->spaces = { target };
            group->cms = cms;
            const Conversion conversion(source, group, getMode());
            const Conversion::Tints expected = conversion.getTints(nearest.constData());
            QCOMPARE(conversion.getTints(color.constData()), expected);

            const bool isFinite = std::all_of(color.cbegin(), color.cend(), [](float value) { return std::isfinite(value); });
            pdf::PDFGraphicsKernelMemory memory;
            memory.allocate(8 * 64 * sizeof(float) + quint64(conversion.getMemorySize(16)));
            float* colors = memory.takeFloats(16 * quint64(color.size()));
            for (int i = 0; i < 16 * color.size(); ++i)
            {
                const qsizetype component = i % color.size();
                colors[i] = i < color.size() ? color[component] : nearest[component];
            }
            std::array<float*, pdf::PDFRasterComponents::MAXIMUM> planes = { };
            for (int i = 0; i < 4; ++i)
            {
                planes[size_t(i)] = memory.takeFloats(16);
            }
            conversion.convert(colors, planes.data(), 16, memory);
            for (size_t i = 0; i < target->getColorComponentCount(); ++i)
            {
                QCOMPARE(planes[i][15], expected[i]);
                QVERIFY(!isFinite || planes[i][0] == expected[i]);
            }
        }
    }
}

void RasterColorTest::nearestValidColorsOfPage()
{
    // The same through the page: the color 1.5 0.5 0.25 is 1 0.5 0.25
    const auto drawPage = [](const QByteArray& content)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceCMYK");
        page.add(content + " rg 0 0 200 200 re f");
        RasterTestDrawOptions options;
        options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
        return draw(page, options);
    };
    const RasterTestImage valid = drawPage("1 0.5 0.25");
    Values expected;
    for (qsizetype i = 0; i < valid.channels.size(); ++i)
    {
        expected.push_back(double(valid.getValue(100, 100, i)));
    }
    QCOMPARE(expected.size(), size_t(5));
    QCOMPARE(compare(drawPage("1.5 0.5 0.25"), 100, 100, expected, 0.0), QString());
    QVERIFY(!compare(drawPage("0.8 0.5 0.25"), 100, 100, expected).isEmpty());
}

void RasterColorTest::inkInGroupOfOtherSpace()
{
    // Orange is only in an isolated group with another space than its parent; the page has to have its plane
    const RasterSourceColor orange = RasterSourceColor::separation("Orange", 0.6, RasterColorSpace::gray(), { 0.0 });
    for (const Model pageSpace : { Model::Gray, Model::RGB, Model::CMYK })
    {
        for (const Model groupSpace : { Model::Gray, Model::RGB, Model::CMYK })
        {
            RasterTestTree tree;
            tree.pageSpace = pageSpace;
            tree.spotInks = { "Orange" };
            const Node object = Node::fill(QRectF(0, 0, 16, 6), orange);
            tree.children = { Node::group(true, false, { object, object.withAlpha(0.5) }).withSpace(groupSpace).withAlpha(0.5) };
            const Settings settings = tree.createSettings();
            const Mask ink = pdf::PDFRasterComponents::getMask(SPOT);
            QVERIFY(pdf::PDFRasterDrawList(tree.createScene(), settings).getGroup(0).components & ink);
            const RasterTestTree::Image image = tree.draw(settings);
            QVERIFY(std::abs(image.values[size_t(image.channelCount - 2)] - 0.6f) < 1.0e-6f);
            QCOMPARE(tree.compare(image, 1.0e-6), QString());
        }
    }
}

/// A profile of an RGB space, whose black is a dark gray of the lightness 20
class RasterColorTestProfile
{
public:
    RasterColorTestProfile() = delete;

    static cmsInt32Number sample(const cmsUInt16Number in[], cmsUInt16Number out[], void*)
    {
        const cmsCIELab lab = { 20.0 + 80.0 * (double(in[0]) + in[1] + in[2]) / (3.0 * 65535.0), 0.0, 0.0 };
        cmsFloat2LabEncodedV2(out, &lab);
        return TRUE;
    }

    static QByteArray create()
    {
        cmsHPROFILE profile = cmsCreateProfilePlaceholder(nullptr);
        cmsSetProfileVersion(profile, 2.1);
        cmsSetDeviceClass(profile, cmsSigInputClass);
        cmsSetColorSpace(profile, cmsSigRgbData);
        cmsSetPCS(profile, cmsSigLabData);
        cmsWriteTag(profile, cmsSigMediaWhitePointTag, cmsD50_XYZ());
        cmsPipeline* pipeline = cmsPipelineAlloc(nullptr, 3, 3);
        cmsStage* table = cmsStageAllocCLut16bit(nullptr, 9, 3, 3, nullptr);
        cmsStageSampleCLut16bit(table, sample, nullptr, 0);
        cmsPipelineInsertStage(pipeline, cmsAT_END, table);
        for (const cmsTagSignature tag : { cmsSigAToB0Tag, cmsSigAToB1Tag, cmsSigAToB2Tag })
        {
            // The black point is searched only by a table of the intent
            cmsWriteTag(profile, tag, pipeline);
        }
        cmsPipelineFree(pipeline);
        cmsUInt32Number size = 0;
        cmsSaveProfileToMem(profile, nullptr, &size);
        QByteArray data(qsizetype(size), char(0));
        cmsSaveProfileToMem(profile, data.data(), &size);
        cmsCloseProfile(profile);
        return data;
    }
};

void RasterColorTest::blackPointCompensation_data()
{
    QTest::addColumn<QByteArray>("object");
    QTest::newRow("path") << QByteArray("SPACE cs 0 0 0 scn RECT f");
    QTest::newRow("stroke") << QByteArray("SPACE CS 0 0 0 SCN q RECT W n 400 w 0 0 m 200 200 l S Q");
    QTest::newRow("shading") << QByteArray("q RECT W n SHADING sh Q");
    QTest::newRow("image") << QByteArray("q RECT W n 200 0 0 200 0 0 cm IMAGE Do Q");
    // The compensation of the moment of the Do is for the conversion of the group, that of its content is another one (11.6.6)
    QTest::newRow("group") << QByteArray("q RECT W n GROUP Do Q");
}

void RasterColorTest::blackPointCompensation()
{
    // 8.6.5.9: ON maps the black of the source to the black of the target, OFF keeps the color: L* = 20 is Y = ((20 + 16) / 116)^3 = 0.02989, and
    // the gray of sRGB is 1.055 * Y^(1 / 2.4) - 0.055 = 0.1897. Each object has its own parameter.
    QFETCH(QByteArray, object);

    RasterTestPage page;
    const QByteArray space = page.createIccBased(RasterColorTestProfile::create(), 3);
    const QByteArray name = page.addColorSpace(space);
    const QByteArray on = page.addState("/UseBlackPtComp /ON") + " gs ";
    const QByteArray off = page.addState("/UseBlackPtComp /OFF") + " gs ";
    if (object.contains("SHADING"))
    {
        object.replace("SHADING", page.addShading("/ShadingType 2 /ColorSpace " + space + " /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 0, 0, 0 })));
    }
    if (object.contains("IMAGE"))
    {
        object.replace("IMAGE", page.addImage(RasterTestImageData{ 1, 1, 8, space, { 0, 0, 0 }, QByteArray() }));
    }
    QByteArray group;
    const auto getObject = [&](const QByteArray& state, const QByteArray& otherState, const QByteArray& rect)
    {
        QByteArray content = object;
        content.replace("SPACE", name);
        content.replace("RECT", rect + " re");
        if (content.contains("GROUP"))
        {
            content.replace("GROUP", page.addGroup(otherState + name + " cs 0 0 0 scn 0 0 200 200 re f", true, false, space));
        }
        return state + content + " ";
    };
    page.setGroup("/CS /DeviceRGB");
    page.add("/RelativeColorimetric ri " + getObject(on, off, "0 0 100 200"));
    page.add(getObject(off, on, "100 0 100 200"));
    RasterTestDrawOptions options;
    options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    const RasterTestImage image = draw(page, options);
    const double gray = 1.055 * std::pow(std::pow(36.0 / 116.0, 3.0), 1.0 / 2.4) - 0.055;
    QCOMPARE(compare(image, 50, 100, { 0, 0, 0, 1 }, 0.004), QString());
    QCOMPARE(compare(image, 150, 100, { gray, gray, gray, 1 }, 0.004), QString());
}

// ---------------------------------------------------------------------------------------------------------------------
//  Kinds of the content
// ---------------------------------------------------------------------------------------------------------------------

void RasterColorTest::kindsOfSpaces()
{
    using Space = pdf::PDFColorSpacePointer;
    const auto check = [](const Space& space, Filter::Colors expected)
    {
        return Filter::getColor(space.data()) == expected && (space->getColorSpace() == pdf::PDFAbstractColorSpace::ColorSpace::Pattern || Filter::getColor(createIndexed(space, QByteArray(32, char(0)), 0).data()) == expected);
    };
    QVERIFY(check(RasterTestTree::createSpace(Model::Gray), Filter::DeviceGray));
    QVERIFY(check(RasterTestTree::createSpace(Model::RGB), Filter::DeviceRGB));
    QVERIFY(check(RasterTestTree::createSpace(Model::CMYK), Filter::DeviceCMYK));
    QVERIFY(check(RasterTestTree::createSpace(RasterSourceColor::separation("Orange", 0, RasterColorSpace::gray(), { 0 })), Filter::Spot));
    QVERIFY(check(RasterTestTree::createSpace(RasterSourceColor::deviceN({ { "Orange", 0 }, { "Lime", 0 } }, RasterColorSpace::gray(), { 0 })), Filter::Spot));

    RasterTestPage page;
    const QByteArray icc = page.createIccBased(RasterTestProfiles::createRgb(1.0), 3);
    const pdf::PDFDocument document = page.build();
    const auto parse = [&document](const QByteArray& text)
    {
        pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, parser.getObject());
    };
    QVERIFY(check(parse(icc), Filter::ICCBased));
    QVERIFY(check(parse("[/CalGray << /WhitePoint [0.9505 1 1.089] >>]"), Filter::Calibrated));
    QVERIFY(check(parse("[/CalRGB << /WhitePoint [0.9505 1 1.089] >>]"), Filter::Calibrated));
    QVERIFY(check(parse("[/Lab << /WhitePoint [0.9505 1 1.089] >>]"), Filter::Calibrated));
    QVERIFY(check(parse("/Pattern"), Filter::Colors()));
    QCOMPARE(Filter::getColor(nullptr), Filter::Colors());
}

void RasterColorTest::contentFilter_data()
{
    QTest::addColumn<int>("contents");
    QTest::addColumn<int>("colors");
    QTest::addColumn<QByteArray>("visible");
    // The objects of the page: v vector in DeviceGray, t text in DeviceRGB, i image in DeviceCMYK, s stencil in a calibrated space, h sh in an
    // ICCBased space, p path with a shading pattern in an Indexed space over DeviceRGB is not possible, so in a Separation, b B in DeviceGray
    // and DeviceRGB, g path with a tiling pattern, whose cell has a path in DeviceGray
    const auto add = [](const char* name, int contents, int colors, const QByteArray& visible) { QTest::newRow(name) << contents << colors << visible; };
    add("everything", 0, 0, "vtishpfbg");
    add("without images", Filter::Images, 0, "vthpfbg");
    add("without text", Filter::Text, 0, "vishpfbg");
    add("without vectors", Filter::Vectors, 0, "tishp");
    add("without shadings", Filter::Shadings, 0, "vtisfbg");
    add("without patterns", Filter::Patterns, 0, "vtishpfb");
    add("only text", 0x1F & ~Filter::Text, 0, "t");
    add("without gray", 0, Filter::DeviceGray, "tishpb");
    add("without RGB", 0, Filter::DeviceRGB, "vishpfg");
    add("without CMYK", 0, Filter::DeviceCMYK, "vtshpfbg");
    add("without calibrated", 0, Filter::Calibrated, "vtihpfbg");
    add("without ICC", 0, Filter::ICCBased, "vtispfbg");
    add("without spots", 0, Filter::Spot, "vtishfbg");
    add("without gray and RGB", 0, Filter::DeviceGray | Filter::DeviceRGB, "ishp");
    add("both choices", Filter::Images, Filter::ICCBased, "vtpfbg");
}

void RasterColorTest::contentFilter()
{
    QFETCH(int, contents);
    QFETCH(int, colors);
    QFETCH(QByteArray, visible);

    RasterTestPage page;
    const QByteArray cal = page.addColorSpace("[/CalRGB << /WhitePoint [0.9505 1 1.089] >>]");
    const QByteArray separation = RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 });
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceCMYK", { 0, 0, 0, 255 }, QByteArray() });
    const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, QByteArray(), { 0 }, "/ImageMask true" });
    const QByteArray shading = page.addShading("/ShadingType 2 /ColorSpace " + page.createIccBased(RasterTestProfiles::createRgb(1.0), 3) + " /Coords [0 0 200 0] /Extend [true true] /Function " + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 0, 0, 0 }));
    const QByteArray pattern = page.addShadingPattern("/ShadingType 2 /ColorSpace " + separation + " /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 1 }, { 1 }));
    // Squares of 20 x 20 at the row y = 100; the last one (f, b) is filled in gray with a stroke in RGB around it
    page.add("0 g 0 90 20 20 re f ");
    page.add("0 0 0 rg BT " + page.addOutlineFont() + " 20 Tf 25 90 Td (A) Tj ET ");
    page.add("q 20 0 0 20 50 90 cm " + image + " Do Q ");
    page.add(cal + " cs 0 0 0 scn q 20 0 0 20 75 90 cm " + stencil + " Do Q ");
    page.add("q 100 90 20 20 re W n " + shading + " sh Q ");
    page.add("/Pattern cs " + pattern + " scn 125 90 20 20 re f ");
    page.add("0 g 0 0 0 RG 6 w 160 80 40 40 re B ");
    page.add("/Pattern cs " + page.addTilingPattern("0 g 0 0 10 10 re f", QRectF(0, 0, 10, 10), 10, 10) + " scn 0 20 40 40 re f ");
    const std::array<std::pair<char, int>, 9> places = { { { 'v', 10 }, { 't', 35 }, { 'i', 60 }, { 's', 85 }, { 'h', 110 }, { 'p', 135 }, { 'f', 180 }, { 'b', 158 }, { 'g', 20 } } };

    RasterTestDrawOptions options;
    Filter filter;
    filter.hiddenContents = Filter::Contents(contents);
    filter.hiddenColors = Filter::Colors(colors);
    const RasterTestTileDrawer drawer(RasterTestImage::Kind::PageGroup, Settings::AllShortcuts, pdf::RenderingIntent::RelativeColorimetric, filter);
    const RasterTestImage result = drawer.draw(page.build(), 0, options);
    QVERIFY2(result.isValid() && result.errors.empty(), qPrintable(result.errors.join("; ")));
    QByteArray found;
    for (const auto& [name, x] : places)
    {
        // The pattern is under the others: y = 40 of the page
        found += result.getValue(x, name == 'g' ? 160 : 100, result.channels.size() - 1) > 0.5f ? QByteArray(1, name) : QByteArray();
    }
    QCOMPARE(found, visible);
}

void RasterColorTest::filterOfSoftMask()
{
    // The mask of a visible object is not changed by the filter
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::gray(0.0)).withMask() };
    RasterColorTestFactory factory;
    factory.maskFilter.hiddenColors = Filter::Spot;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.filter.hiddenContents = Filter::Text;
    settings.filter.hiddenColors = Filter::DeviceRGB;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    QCOMPARE(drawList.getErrors().size(), 1);
    QCOMPARE(drawList.getElementCount(), 0);
    QCOMPARE(factory.maskFilter.hiddenContents, Filter::Contents());
    QCOMPARE(factory.maskFilter.hiddenColors, Filter::Colors());
}

void RasterColorTest::filterOfWrongIndices()
{
    // A pattern or an image that is not in the scene has no kind of colors. The filter does not hide it, and it is reported as without the filter.
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::gray(0.0)) };
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterItem& item = scene.items.front();
    item.matrix = QTransform::fromScale(8, 6);
    item.fill = pdf::PDFRasterPaint();
    RasterColorTestFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.filter.hiddenColors = Filter::Colors(0x3F);
    using Item = pdf::PDFRasterItem;
    for (const Item::Type type : { Item::Type::Image, Item::Type::Shading })
    {
        for (const int index : { -1, 0, 1, std::numeric_limits<int>::max() })
        {
            item.type = type;
            item.image = index;
            item.fill.type = type == Item::Type::Shading ? pdf::PDFRasterPaint::Type::Shading : pdf::PDFRasterPaint::Type::None;
            item.fill.pattern = index;
            const pdf::PDFRasterDrawList drawList(scene, settings);
            QVERIFY(drawList.isValid());
            QCOMPARE(drawList.getErrors().size(), 1);
            QCOMPARE(drawList.getElementCount(), 0);
        }
    }
}

/// The source of the patterns fails, that of the shadings and of the images does not
class RasterColorTestPatternFactory : public pdf::PDFRasterSourceFactory
{
public:
    /// \param missingType Patterns that cannot be created
    explicit RasterColorTestPatternFactory(pdf::PDFRasterPaint::Type missingType) : m_missingType(missingType) { }

    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        const bool isPattern = request.item->type != pdf::PDFRasterItem::Type::StencilMask && request.item->fill.type == m_missingType;
        return isPattern ? nullptr : std::make_shared<RasterColorTestSource>(std::array<float, 5>{ 0.5f, 0.0f, 0.0f, 0.0f, 0.0f }, 0x01, 0x07);
    }
    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest&) const override { return nullptr; }

private:
    pdf::PDFRasterPaint::Type m_missingType;
};

void RasterColorTest::stencilWithoutPattern_data()
{
    QTest::addColumn<bool>("isTiling");
    QTest::newRow("tiling") << true;
    QTest::newRow("shading") << false;
}

void RasterColorTest::stencilWithoutPattern()
{
    QFETCH(bool, isTiling);
    using PaintType = pdf::PDFRasterPaint::Type;
    const PaintType missingType = isTiling ? PaintType::Tiling : PaintType::Shading;

    // The pattern of a stencil mask cannot be created: the mask is left out. It must not be painted by the source of another object.
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::gray(0.0)), Node::fill(QRectF(8, 0, 8, 6), RasterSourceColor::gray(0.0)) };
    pdf::PDFRasterScene scene = tree.createScene();
    scene.items[0].fill = pdf::PDFRasterPaint();
    scene.items[0].fill.type = isTiling ? PaintType::Shading : PaintType::Tiling;
    scene.items[0].fill.pattern = 0;
    scene.items[1].type = pdf::PDFRasterItem::Type::StencilMask;
    scene.items[1].matrix = QTransform(8, 0, 0, 6, 8, 0);
    scene.items[1].fill = pdf::PDFRasterPaint();
    scene.items[1].fill.type = missingType;
    scene.items[1].fill.pattern = 0;
    const RasterColorTestPatternFactory factory(missingType);
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QCOMPARE(drawList.getElementCount(), 1);
    QCOMPARE(drawList.getErrors().size(), 1);
}

QTEST_MAIN(RasterColorTest)

#include "tst_rastercolortest.moc"
