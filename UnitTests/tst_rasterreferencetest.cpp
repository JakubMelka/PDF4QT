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


// The tests of the test base of the new transparency renderer (roadmap/transparency-renderer-speed.md, chapter 7): the
// reference compositor (rastertestreference.h), the synthetic pages (rastertestpages.h), the random ones with their
// reduction (rastertestscene.h) and the catalog (rastertestcatalog.h). No renderer is tested here: the normal view only
// confirms that the description and the page agree, on pages that it draws correctly.
//
// PDF4QT_RASTER_RANDOM_COUNT and PDF4QT_RASTER_RANDOM_SEED (a number or "time") start a longer run of random trees and
// pages, PDF4QT_RASTER_DRAW_CATALOG=1 prints the result of the normal view for every case of the catalog.

#include <QtTest>

#include "rastertestcatalog.h"
#include "rastertestpages.h"
#include "rastertestreference.h"
#include "rastertestscene.h"

#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdfpage.h"

#include <QMap>
#include <QSet>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <random>

using namespace pdftest;
using Element = RasterReferenceElement;
using Color = RasterSourceColor;
using ElementState = RasterReferenceState;
using Mode = RasterBlendMode;

/// Random trees with fractional shapes, and the comparison of results (static members and one generator)
class RasterReferenceTestHelper
{
public:
    explicit RasterReferenceTestHelper(quint64 seed) : m_generator(seed) { }

    using Elements = std::vector<Element>;
    using Result = RasterReferenceCompositor::Result;

    double getNumber() { return double(m_generator() >> 11) * 0x1.0p-53; }
    int getInteger(int maximum) { return int(m_generator() % quint64(maximum)); }
    bool isChance(int percent) { return getInteger(100) < percent; }

    /// A shape or an alpha: often one of the limits
    double getFactor() { return isChance(15) ? 0.0 : isChance(35) ? 1.0 : getNumber(); }

    Color getColor()
    {
        if (isChance(20))
        {
            return Color::separation("Spot", getNumber(), RasterColorSpace::rgb(), { getNumber(), getNumber(), getNumber() });
        }
        return Color::rgb(getNumber(), getNumber(), getNumber());
    }

    struct Options
    {
        bool isBlendMode = true;
        bool isOpacity = true;      ///< Else the opacity is 1, only the shape changes
        bool isAlphaShape = true;
        bool isOverprint = true;
        int maximumDepth = 3;

        /// Without Hue and Saturation, which are not continuous: SetSat turns the rounding of a neutral color into a
        /// full saturation (11.3.5.3, the note about SetSat). A neutral color arises in nested groups (a group with
        /// one gray element, a result of these modes), so two exact ways of the computation can differ there.
        bool isContinuous = true;
    };

    static bool isContinuous(Mode mode) { return mode != Mode::Hue && mode != Mode::Saturation; }

    ElementState getState(const Options& options)
    {
        ElementState state;
        if (options.isBlendMode && isChance(70))
        {
            do
            {
                state.blendMode = RasterReferenceBlend::getAllModes()[size_t(getInteger(16))];
            } while (options.isContinuous && !isContinuous(state.blendMode));
        }
        state.isAlphaShape = !options.isOpacity || (options.isAlphaShape && isChance(30));
        if (options.isOpacity || options.isAlphaShape)
        {
            state.fillAlpha = getFactor();
            state.strokeAlpha = getFactor();
        }
        state.isFillOverprint = options.isOverprint && isChance(30);
        state.isStrokeOverprint = state.isFillOverprint;
        state.clip = isChance(20) ? getNumber() : 1.0;
        return state;
    }

    Element getElement(const Options& options, int depth = 0)
    {
        const ElementState state = getState(options);
        if (depth < options.maximumDepth && isChance(40))
        {
            return Element::group(state, isChance(50), isChance(50), getElements(options, depth + 1));
        }
        return Element::fill(state, getFactor(), getColor());
    }

    Elements getElements(const Options& options, int depth = 0)
    {
        Elements elements;
        const int count = 1 + getInteger(3);
        for (int i = 0; i < count; ++i)
        {
            elements.push_back(getElement(options, depth));
        }
        return elements;
    }

    Result getBackdrop()
    {
        Result backdrop;
        backdrop.process = { getNumber(), getNumber(), getNumber() };
        backdrop.spots = { getNumber() };
        backdrop.alpha = getFactor();
        backdrop.shape = 1.0;
        return backdrop;
    }

    static const RasterReferenceCompositor& getCompositor()
    {
        static const RasterReferenceCompositor compositor({ RasterColorSpace::rgb(), { "Spot" }, nullptr, nullptr });
        return compositor;
    }

    static Result composite(const Result& backdrop, const Elements& elements, bool isIsolated, bool isKnockout)
    {
        return getCompositor().compositeGroup(backdrop, elements, isIsolated, isKnockout, { RasterColorSpace::rgb() });
    }

    /// Composites the elements into a group with the kind of the parent of \p other: both have the same place in a
    /// random stack, so also the influence on the later elements is compared
    bool isEqualInStack(const Elements& first, const Elements& second, bool isParentKnockout)
    {
        Options options;
        options.maximumDepth = 1;
        const Result backdrop = getBackdrop();
        const Elements before = getElements(options);
        const Elements after = getElements(options);
        const bool isParentIsolated = isChance(50);
        const auto composite = [&](const Elements& middle)
        {
            Elements elements = before;
            elements.insert(elements.end(), middle.cbegin(), middle.cend());
            elements.insert(elements.end(), after.cbegin(), after.cend());
            return RasterReferenceTestHelper::composite(backdrop, elements, isParentIsolated, isParentKnockout);
        };
        return isEqual(composite(first), composite(second));
    }

    /// The difference of the shapes, of the alphas and of the colors times the alpha (the color is undefined for 0)
    static double getDifference(const Result& first, const Result& second)
    {
        double difference = std::max(std::abs(first.shape - second.shape), std::abs(first.alpha - second.alpha));
        for (size_t i = 0; i < first.process.size(); ++i)
        {
            difference = std::max(difference, std::abs(first.process[i] * first.alpha - second.process.at(i) * second.alpha));
        }
        for (size_t i = 0; i < first.spots.size(); ++i)
        {
            difference = std::max(difference, std::abs(first.spots[i] * first.alpha - second.spots.at(i) * second.alpha));
        }
        return difference;
    }

    static constexpr double TOLERANCE = 1e-9;
    static bool isEqual(const Result& first, const Result& second) { return getDifference(first, second) < TOLERANCE; }

    static QByteArray toText(const Result& result)
    {
        QStringList texts;
        for (double value : result.process)
        {
            texts << QString::number(value, 'g', 12);
        }
        for (double value : result.spots)
        {
            texts << "spot " + QString::number(value, 'g', 12);
        }
        return QString("color %1, shape %2, alpha %3").arg(texts.join(' ')).arg(result.shape, 0, 'g', 12).arg(result.alpha, 0, 'g', 12).toLatin1();
    }

    static bool isNear(const RasterColorValues& values, const RasterColorValues& expected, double tolerance = 1e-9)
    {
        if (values.size() != expected.size())
        {
            return false;
        }
        for (size_t i = 0; i < values.size(); ++i)
        {
            if (!(std::abs(values[i] - expected[i]) <= tolerance))
            {
                return false;
            }
        }
        return true;
    }

    static QByteArray toText(const RasterColorValues& values)
    {
        QStringList texts;
        for (double value : values)
        {
            texts << QString::number(value, 'g', 12);
        }
        return "(" + texts.join(' ').toLatin1() + ")";
    }

private:
    std::mt19937_64 m_generator;
};

using Helper = RasterReferenceTestHelper;

#define COMPARE_VALUES(actual, ...) \
    do \
    { \
        const RasterColorValues actualValues = (actual); \
        const RasterColorValues expectedValues = __VA_ARGS__; \
        QVERIFY2(Helper::isNear(actualValues, expectedValues), (Helper::toText(actualValues) + ", expected " + Helper::toText(expectedValues)).constData()); \
    } while (false)

class RasterReferenceTest : public QObject
{
    Q_OBJECT

private slots:
    // The reference compositor: blend functions
    void separableModes_data();
    void separableModes();
    void nonseparableModes();
    void propertiesOfModes();
    void nonseparableInCmykAndGray();

    // Hand-computed groups
    void singleObjects();
    void shapeAndOpacity();
    void groupsByHand();
    void nestedGroupInKnockout();
    void colorSpacesOfGroups();
    void deadZones();
    void softMasks();
    void implicitGroups();
    void patterns();
    void sourceColors();
    void overprintTable();
    void overprintByHand();

    // The properties of the model
    void groupWithoutEffect();
    void propertiesOfGroups();

    // The formulas of the chapters 3 and 4 of the task
    void shortFormulas();
    void shortcutText();
    void shortcutFillStroke();
    void shortcutOverprint();
    void shortcutGroups();
    void shortcutMultiplyOnPaper();

    // The pages
    void pageBuilder();
    void profiles();
    void comparison();
    void sceneAreas();
    void sceneMatrices();
    void writtenStates();
    void randomScenesParse();
    void randomSimplePages();
    void reduction();

    // The catalog
    void catalogTopics();
    void catalogPages_data();
    void catalogPages();
    void catalogNormalView_data();
    void catalogNormalView();
    void equalPages_data();
    void equalPages();
};

// ---------------------------------------------------------------------------------------------------------------------
//  Blend functions
// ---------------------------------------------------------------------------------------------------------------------

void RasterReferenceTest::separableModes_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<double>("backdrop");
    QTest::addColumn<double>("source");
    QTest::addColumn<double>("expected");

    // Worked by hand from Table 134; both branches of every function and its limits
    const auto add = [](const char* name, Mode mode, double cb, double cs, double expected) { QTest::newRow(name) << int(mode) << cb << cs << expected; };
    add("normal", Mode::Normal, 0.3, 0.8, 0.8);
    add("multiply", Mode::Multiply, 0.4, 0.5, 0.2);
    add("screen", Mode::Screen, 0.4, 0.5, 0.7);                         // 1 - 0.6 x 0.5
    add("overlay dark backdrop", Mode::Overlay, 0.25, 0.6, 0.3);        // Multiply(0.6, 0.5)
    add("overlay light backdrop", Mode::Overlay, 0.75, 0.6, 0.8);       // Screen(0.6, 0.5) = 1 - 0.4 x 0.5
    add("darken", Mode::Darken, 0.3, 0.8, 0.3);
    add("lighten", Mode::Lighten, 0.3, 0.8, 0.8);
    add("dodge", Mode::ColorDodge, 0.2, 0.6, 0.5);                      // 0.2 / 0.4
    add("dodge limit", Mode::ColorDodge, 0.5, 0.6, 1.0);                // 0.5 >= 0.4
    add("dodge of 0 by 1", Mode::ColorDodge, 0.0, 1.0, 0.0);            // ISO 32000-2; PDF Reference 1.7: 1
    add("dodge by 1", Mode::ColorDodge, 0.1, 1.0, 1.0);
    add("burn", Mode::ColorBurn, 0.8, 0.5, 0.6);                        // 1 - 0.2 / 0.5
    add("burn limit", Mode::ColorBurn, 0.4, 0.5, 0.0);                  // 0.6 >= 0.5
    add("burn of 1 by 0", Mode::ColorBurn, 1.0, 0.0, 1.0);              // ISO 32000-2; PDF Reference 1.7: 0
    add("burn by 0", Mode::ColorBurn, 0.9, 0.0, 0.0);
    add("hard light dark", Mode::HardLight, 0.6, 0.25, 0.3);
    add("hard light light", Mode::HardLight, 0.6, 0.75, 0.8);
    add("soft light dark", Mode::SoftLight, 0.4, 0.25, 0.28);           // 0.4 - 0.5 x 0.4 x 0.6
    add("soft light light", Mode::SoftLight, 0.64, 0.75, 0.72);         // 0.64 + 0.5 x (0.8 - 0.64)
    add("soft light dark backdrop", Mode::SoftLight, 0.25, 1.0, 0.5);   // D = ((4 - 12) 0.25 + 4) 0.25 = 0.5
    add("soft light small backdrop", Mode::SoftLight, 0.1, 1.0, 0.296); // ((1.6 - 12) 0.1 + 4) 0.1
    add("difference", Mode::Difference, 0.3, 0.8, 0.5);
    add("exclusion", Mode::Exclusion, 0.3, 0.8, 0.62);                  // 1.1 - 0.48
}

void RasterReferenceTest::separableModes()
{
    QFETCH(int, mode);
    QFETCH(double, backdrop);
    QFETCH(double, source);
    QFETCH(double, expected);

    const double result = RasterReferenceBlend::blendComponent(Mode(mode), backdrop, source);
    QVERIFY2(std::abs(result - expected) < 1e-12, qPrintable(QString::number(result, 'g', 15)));
}

void RasterReferenceTest::nonseparableModes()
{
    // C_b = (0.6, 0.4, 0.2): Lum = 0.18 + 0.236 + 0.022 = 0.438, Sat = 0.4
    // C_s = (0.2, 0.8, 0.5): Lum = 0.06 + 0.472 + 0.055 = 0.587, Sat = 0.6
    const RasterColorValues cb = { 0.6, 0.4, 0.2 };
    const RasterColorValues cs = { 0.2, 0.8, 0.5 };

    // Hue: SetSat(C_s, 0.4) = (0, 0.4, 0.3 x 0.4 / 0.6 = 0.2), its Lum = 0.236 + 0.022 = 0.258, moved by 0.18
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Hue, cb, cs), { 0.18, 0.58, 0.38 });

    // Saturation: SetSat(C_b, 0.6) = (0.6, 0.3, 0), its Lum = 0.18 + 0.177 = 0.357, moved by 0.081
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Saturation, cb, cs), { 0.681, 0.381, 0.081 });

    // Color: C_s moved by 0.438 - 0.587 = -0.149. Luminosity: C_b moved by 0.149
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Color, cb, cs), { 0.051, 0.651, 0.351 });
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Luminosity, cb, cs), { 0.749, 0.549, 0.349 });

    // ClipColor under 0: red (1, 0, 0) with the luminosity 0.1 is (0.8, -0.2, -0.2), n = -0.2; every component
    // l + (c - l) l / (l - n) = 0.1 + (c - 0.1) / 3 gives (1 / 3, 0, 0)
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Color, { 0.1, 0.1, 0.1 }, { 1.0, 0.0, 0.0 }), { 1.0 / 3.0, 0.0, 0.0 });

    // ClipColor over 1: red with the luminosity 0.8 is (1.5, 0.5, 0.5), x = 1.5; 0.8 + (c - 0.8) 0.2 / 0.7 gives
    // (1, 5 / 7, 5 / 7)
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Color, { 0.8, 0.8, 0.8 }, { 1.0, 0.0, 0.0 }), { 1.0, 5.0 / 7.0, 5.0 / 7.0 });

    // A neutral color has no hue: SetSat gives (0, 0, 0), so the result is the gray of the luminosity of the backdrop
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Hue, cb, { 0.5, 0.5, 0.5 }), { 0.438, 0.438, 0.438 });
}

void RasterReferenceTest::propertiesOfModes()
{
    Helper helper(1);
    for (int i = 0; i < 20000; ++i)
    {
        const double cb = helper.isChance(10) ? double(helper.getInteger(2)) : helper.getNumber();
        const double cs = helper.isChance(10) ? double(helper.getInteger(2)) : helper.getNumber();
        for (Mode mode : RasterReferenceBlend::getAllModes())
        {
            if (!RasterReferenceBlend::isSeparable(mode))
            {
                continue;
            }
            const double value = RasterReferenceBlend::blendComponent(mode, cb, cs);
            QVERIFY(value >= -1e-12 && value <= 1.0 + 1e-12);
        }

        // Painting with black (ColorDodge) and white (ColorBurn, Multiply, Darken) changes nothing; HardLight with the
        // exchanged colors is Overlay
        QCOMPARE(RasterReferenceBlend::blendComponent(Mode::ColorDodge, cb, 0.0), cb);
        QVERIFY(std::abs(RasterReferenceBlend::blendComponent(Mode::ColorBurn, cb, 1.0) - cb) < 1e-12);
        QCOMPARE(RasterReferenceBlend::blendComponent(Mode::Multiply, cb, 1.0), cb);
        QCOMPARE(RasterReferenceBlend::blendComponent(Mode::Darken, cb, 1.0), cb);
        QCOMPARE(RasterReferenceBlend::blendComponent(Mode::Overlay, cb, cs), RasterReferenceBlend::blendComponent(Mode::HardLight, cs, cb));

        // The nonseparable modes: the luminosity is that of the backdrop, or of the source for Luminosity
        const RasterColorValues backdrop = { cb, helper.getNumber(), helper.getNumber() };
        const RasterColorValues source = { cs, helper.getNumber(), helper.getNumber() };
        for (Mode mode : { Mode::Hue, Mode::Saturation, Mode::Color, Mode::Luminosity })
        {
            const RasterColorValues result = RasterReferenceBlend::blendRgb(mode, backdrop, source);
            const double expected = RasterReferenceBlend::getLuminosity(mode == Mode::Luminosity ? source : backdrop);
            QVERIFY2(std::abs(RasterReferenceBlend::getLuminosity(result) - expected) < 1e-9, RasterReferenceBlend::getName(mode).constData());
            for (double value : result)
            {
                QVERIFY(value >= -1e-9 && value <= 1.0 + 1e-9);
            }
        }
    }

    // A color out of the range by its rounding (11.3.2)
    QCOMPARE(RasterReferenceBlend::blendComponent(Mode::ColorDodge, -1e-17, 1.0), 0.0);
    QCOMPARE(RasterReferenceBlend::blendComponent(Mode::ColorBurn, 1.0 + 1e-15, 0.0), 1.0);

    // 11.7.4.2: which modes are used for the spot inks
    int spotModes = 0;
    for (Mode mode : RasterReferenceBlend::getAllModes())
    {
        const bool isKept = RasterReferenceBlend::getSpotMode(mode) == mode;
        QCOMPARE(isKept, RasterReferenceBlend::isSeparable(mode) && std::abs(RasterReferenceBlend::blendComponent(mode, 1.0, 1.0) - 1.0) < 1e-12);
        spotModes += isKept ? 1 : 0;
    }
    QCOMPARE(spotModes, 10);
}

void RasterReferenceTest::nonseparableInCmykAndGray()
{
    // The complements of C, M, Y are the colors of nonseparableModes: Hue (0.18, 0.58, 0.38) gives the tints
    // (0.82, 0.42, 0.62), the black is that of the backdrop; Luminosity takes the black of the source
    const RasterReferenceCompositor cmyk({ RasterColorSpace::cmyk(), { }, nullptr, nullptr });
    ElementState hue;
    hue.blendMode = Mode::Hue;
    ElementState luminosity;
    luminosity.blendMode = Mode::Luminosity;
    const Element backdrop = Element::fill(ElementState(), 1.0, Color::cmyk(0.4, 0.6, 0.8, 0.3));
    const Color source = Color::cmyk(0.8, 0.2, 0.5, 0.7);
    COMPARE_VALUES(cmyk.compositePage({ backdrop, Element::fill(hue, 1.0, source) }).process, { 0.82, 0.42, 0.62, 0.3 });
    COMPARE_VALUES(cmyk.compositePage({ backdrop, Element::fill(luminosity, 1.0, source) }).process, { 0.251, 0.451, 0.651, 0.7 });

    // In a gray space by the conversion to RGB (11.3.5.3): the three modes keep the backdrop, Luminosity paints the source
    const RasterReferenceCompositor gray({ RasterColorSpace::gray(), { }, nullptr, nullptr });
    for (Mode mode : { Mode::Hue, Mode::Saturation, Mode::Color, Mode::Luminosity })
    {
        ElementState state;
        state.blendMode = mode;
        COMPARE_VALUES(gray.compositePage({ Element::fill(ElementState(), 1.0, Color::gray(0.3)), Element::fill(state, 1.0, Color::gray(0.8)) }).process, { mode == Mode::Luminosity ? 0.8 : 0.3 });
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Groups by hand
// ---------------------------------------------------------------------------------------------------------------------

void RasterReferenceTest::singleObjects()
{
    const RasterReferenceCompositor& compositor = Helper::getCompositor();
    ElementState state;
    state.fillAlpha = 0.25;

    // One object on the empty page keeps its color; on the paper 0.75 (1, 1, 1) + 0.25 (0.2, 0.6, 1) = (0.8, 0.9, 1)
    Helper::Result result = compositor.compositePage({ Element::fill(state, 1.0, Color::rgb(0.2, 0.6, 1.0)) });
    COMPARE_VALUES(result.process, { 0.2, 0.6, 1.0 });
    QCOMPARE(result.alpha, 0.25);
    QCOMPARE(result.shape, 1.0);
    COMPARE_VALUES(compositor.compositeOnPaper(result, { 1.0, 1.0, 1.0 }), { 0.8, 0.9, 1.0 });

    // Multiply of the alpha 0.5 over the alpha 0.5: a = 0.75; a C = 0.5 x 0.5 C_b + 0.5 (0.5 C_s + 0.5 C_b C_s).
    // For C_b = 0.8, C_s = 0.4: 0.2 + 0.5 (0.2 + 0.16) = 0.38, C = 0.38 / 0.75
    state.fillAlpha = 0.5;
    ElementState multiply = state;
    multiply.blendMode = Mode::Multiply;
    result = compositor.compositePage({ Element::fill(state, 1.0, Color::rgb(0.8, 0.8, 0.8)), Element::fill(multiply, 1.0, Color::rgb(0.4, 0.4, 0.4)) });
    QCOMPARE(result.alpha, 0.75);
    COMPARE_VALUES(result.process, { 0.38 / 0.75, 0.38 / 0.75, 0.38 / 0.75 });

    // In CMYK the same numbers are the complements: tints 0.2 and 0.6 give 1 - 0.38 / 0.75
    const RasterReferenceCompositor cmyk({ RasterColorSpace::cmyk(), { }, nullptr, nullptr });
    result = cmyk.compositePage({ Element::fill(state, 1.0, Color::cmyk(0.2, 0.2, 0.2, 0.2)), Element::fill(multiply, 1.0, Color::cmyk(0.6, 0.6, 0.6, 0.6)) });
    const double tint = 1.0 - 0.38 / 0.75;
    COMPARE_VALUES(result.process, { tint, tint, tint, tint });

    // Nothing is painted: the alpha 0, and the color does not matter
    QCOMPARE(compositor.compositePage({ }).alpha, 0.0);
    QCOMPARE(compositor.compositePage({ Element::fill(state, 0.0, Color::gray(0.0)) }).shape, 0.0);
}

void RasterReferenceTest::shapeAndOpacity()
{
    // The alpha 0.4 as an opacity and as a shape (AIS), in a knockout group over opaque red:
    //  opacity: the red is gone, blue with the alpha 0.4;
    //  shape:   a = 0.6 x 1 + 0.4 = 1, C = 0.6 red + 0.4 blue
    const Element red = Element::fill(ElementState(), 1.0, Color::rgb(1.0, 0.0, 0.0));
    ElementState opacity;
    opacity.fillAlpha = 0.4;
    ElementState shape = opacity;
    shape.isAlphaShape = true;

    Helper::Result result = Helper::composite(Helper::Result(), { red, Element::fill(opacity, 1.0, Color::rgb(0.0, 0.0, 1.0)) }, true, true);
    COMPARE_VALUES(result.process, { 0.0, 0.0, 1.0 });
    QCOMPARE(result.alpha, 0.4);
    QCOMPARE(result.shape, 1.0);

    result = Helper::composite(Helper::Result(), { red, Element::fill(shape, 1.0, Color::rgb(0.0, 0.0, 1.0)) }, true, true);
    COMPARE_VALUES(result.process, { 0.6, 0.0, 0.4 });
    QCOMPARE(result.alpha, 1.0);

    // A mask is the shape or the opacity too, and a mask of an image replaces the one of the state
    auto mask = std::make_shared<RasterReferenceMask>();
    mask->type = RasterReferenceMask::Type::Luminosity;
    mask->group = Element::group(ElementState(), true, false, { Element::fill(ElementState(), 1.0, Color::gray(0.4)) }, RasterColorSpace::gray());
    ElementState masked;
    masked.softMask = mask;
    result = Helper::composite(Helper::Result(), { red, Element::fill(masked, 1.0, Color::rgb(0.0, 0.0, 1.0)) }, true, true);
    QVERIFY(std::abs(result.alpha - 0.4) < 1e-12);
    masked.isAlphaShape = true;
    result = Helper::composite(Helper::Result(), { red, Element::fill(masked, 1.0, Color::rgb(0.0, 0.0, 1.0)) }, true, true);
    QVERIFY(std::abs(result.alpha - 1.0) < 1e-12);
    COMPARE_VALUES(result.process, { 0.6, 0.0, 0.4 });
    result = Helper::composite(Helper::Result(), { Element::image(masked, 1.0, Color::rgb(0.0, 0.0, 1.0), 0.7) }, true, false);
    QCOMPARE(result.alpha, 0.7);
    QCOMPARE(result.shape, 0.7);
    masked.isAlphaShape = false;
    result = Helper::composite(Helper::Result(), { Element::image(masked, 1.0, Color::rgb(0.0, 0.0, 1.0), 0.7) }, true, false);
    QCOMPARE(result.alpha, 0.7);
    QCOMPARE(result.shape, 1.0);

    // A clip is a shape: over the red of a knockout group half of it stays
    ElementState clipped;
    clipped.clip = 0.5;
    result = Helper::composite(Helper::Result(), { red, Element::fill(clipped, 1.0, Color::rgb(0.0, 0.0, 1.0)) }, true, true);
    COMPARE_VALUES(result.process, { 0.5, 0.0, 0.5 });
}

void RasterReferenceTest::groupsByHand()
{
    // The page: opaque 0.5. The group: 0.8 by Normal, then 0.6 by Multiply, both opaque (one component is enough).
    //  isolated:                 0.8 x 0.6 = 0.48
    //  non-isolated:             the same, the first object covers the backdrop
    //  isolated knockout:        the backdrop is transparent, so 0.6
    //  non-isolated knockout:    Multiply with the initial backdrop, 0.5 x 0.6 = 0.3
    const auto createGray = [](double value) { return Color::rgb(value, value, value); };
    ElementState multiply;
    multiply.blendMode = Mode::Multiply;
    const Element page = Element::fill(ElementState(), 1.0, createGray(0.5));
    const Helper::Elements opaque = { Element::fill(ElementState(), 1.0, createGray(0.8)), Element::fill(multiply, 1.0, createGray(0.6)) };
    const auto compositeOpaque = [&](bool isIsolated, bool isKnockout) { return Helper::getCompositor().compositePage({ page, Element::group(ElementState(), isIsolated, isKnockout, opaque) }).process.front(); };
    QVERIFY(std::abs(compositeOpaque(true, false) - 0.48) < 1e-12);
    QVERIFY(std::abs(compositeOpaque(false, false) - 0.48) < 1e-12);
    QVERIFY(std::abs(compositeOpaque(true, true) - 0.6) < 1e-12);
    QVERIFY(std::abs(compositeOpaque(false, true) - 0.3) < 1e-12);

    // Only the Multiply object with the alpha 0.5 in the group, the group painted with the alpha 0.5:
    //  isolated:     the group is 0.6 with the alpha 0.5; 0.75 x 0.5 + 0.25 x 0.6 = 0.525
    //  non-isolated: the group is 0.3 with the alpha 0.5 (the backdrop is removed); 0.75 x 0.5 + 0.25 x 0.3 = 0.45
    ElementState half;
    half.fillAlpha = 0.5;
    ElementState halfMultiply = half;
    halfMultiply.blendMode = Mode::Multiply;
    const Helper::Elements single = { Element::fill(halfMultiply, 1.0, createGray(0.6)) };
    QVERIFY(std::abs(Helper::getCompositor().compositePage({ page, Element::group(half, true, false, single) }).process.front() - 0.525) < 1e-12);
    QVERIFY(std::abs(Helper::getCompositor().compositePage({ page, Element::group(half, false, false, single) }).process.front() - 0.45) < 1e-12);

    // The group alone: its color and alpha do not contain the backdrop
    Helper::Result backdrop;
    backdrop.process = { 0.5, 0.5, 0.5 };
    backdrop.alpha = 1.0;
    const Helper::Result group = Helper::composite(backdrop, single, false, false);
    COMPARE_VALUES(group.process, { 0.3, 0.3, 0.3 });
    QCOMPARE(group.alpha, 0.5);
}

void RasterReferenceTest::nestedGroupInKnockout()
{
    // The page 0.5; a non-isolated knockout group: 0.9, then a non-isolated group with 0.4 by Multiply. The inner group
    // blends with the initial backdrop of the outer one: 0.5 x 0.4 = 0.2, not 0.9 x 0.4 = 0.36 (11.4.6, NOTE 6)
    const auto createGray = [](double value) { return Color::rgb(value, value, value); };
    ElementState multiply;
    multiply.blendMode = Mode::Multiply;
    const Element inner = Element::group(ElementState(), false, false, { Element::fill(multiply, 1.0, createGray(0.4)) });
    const auto composite = [&](bool isKnockout)
    {
        return Helper::getCompositor().compositePage({ Element::fill(ElementState(), 1.0, createGray(0.5)),
                                                       Element::group(ElementState(), false, isKnockout, { Element::fill(ElementState(), 1.0, createGray(0.9)), inner }) }).process.front();
    };
    QVERIFY(std::abs(composite(true) - 0.2) < 1e-12);
    QVERIFY(std::abs(composite(false) - 0.36) < 1e-12);
}

void RasterReferenceTest::colorSpacesOfGroups()
{
    // An isolated DeviceGray group on an RGB page: (0.5, 0.2, 0.1) is 0.15 + 0.118 + 0.011 = 0.279, back (0.279, ...)
    const Helper::Elements elements = { Element::fill(ElementState(), 1.0, Color::rgb(0.5, 0.2, 0.1)) };
    COMPARE_VALUES(Helper::getCompositor().compositePage({ Element::group(ElementState(), true, false, elements, RasterColorSpace::gray()) }).process, { 0.279, 0.279, 0.279 });

    // The space of a group that is not isolated is ignored
    COMPARE_VALUES(Helper::getCompositor().compositePage({ Element::group(ElementState(), false, false, elements, RasterColorSpace::gray()) }).process, { 0.5, 0.2, 0.1 });

    // The simple conversions of 10.4.2
    using Compositor = RasterReferenceCompositor;
    COMPARE_VALUES(Compositor::convertDeviceColor({ 0.3 }, RasterColorSpace::gray(), RasterColorSpace::cmyk()), { 0.0, 0.0, 0.0, 0.7 });
    COMPARE_VALUES(Compositor::convertDeviceColor({ 0.9, 0.5, 0.2 }, RasterColorSpace::rgb(), RasterColorSpace::cmyk()), { 0.0, 0.4, 0.7, 0.1 });
    COMPARE_VALUES(Compositor::convertDeviceColor({ 0.1, 0.5, 0.9, 0.2 }, RasterColorSpace::cmyk(), RasterColorSpace::rgb()), { 0.7, 0.3, 0.0 });
    COMPARE_VALUES(Compositor::convertDeviceColor({ 0.1, 0.2, 0.3, 0.4 }, RasterColorSpace::cmyk(), RasterColorSpace::gray()), { 1.0 - (0.03 + 0.118 + 0.033 + 0.4) });

    // 11.7.2: a device space in a group with a CIE-based space of the same kind (also of an ancestor) is that space
    const RasterColorSpace cie = RasterColorSpace::cie(RasterColorSpace::Model::RGB, "rgb");
    QCOMPARE(Compositor::getEffectiveSpace(RasterColorSpace::rgb(), { cie, RasterColorSpace::gray() }) == cie, true);
    QCOMPARE(Compositor::getEffectiveSpace(RasterColorSpace::cmyk(), { cie }) == RasterColorSpace::cmyk(), true);

    // So /CS /DeviceRGB of a group in a CIE-based RGB group needs no conversion, neither for the group nor for its objects
    int conversions = 0;
    const Compositor cieCompositor({ cie, { }, [&conversions](const RasterColorValues& values, const RasterColorSpace&, const RasterColorSpace&) { ++conversions; return values; }, nullptr });
    COMPARE_VALUES(cieCompositor.compositePage({ Element::group(ElementState(), true, false, elements, RasterColorSpace::rgb()) }).process, { 0.5, 0.2, 0.1 });
    QCOMPARE(conversions, 0);

    // OPM 1 is for a color given in DeviceCMYK itself, not for one of an ICCBased space with four components (8.6.7),
    // here in the group of the same space (R6)
    const RasterColorSpace cieCmyk = RasterColorSpace::cie(RasterColorSpace::Model::CMYK, "cmyk");
    const std::vector<bool> isDevicePainted = cieCompositor.resolveColor(Color::cmyk(0.2, 0.0, 0.7, 0.0), { cieCmyk }, 1).isProcessPainted;
    const std::vector<bool> isIccPainted = cieCompositor.resolveColor(Color::process(cieCmyk, { 0.2, 0.0, 0.7, 0.0 }), { cieCmyk }, 1).isProcessPainted;
    QVERIFY(isDevicePainted == std::vector<bool>({ true, false, true, false }));
    QVERIFY(isIccPainted == std::vector<bool>({ true, true, true, true }));
}

void RasterReferenceTest::deadZones()
{
    // A difference that comes only from the rounding of doubles is zero: the backdrop 1e-16 stays 0 by ColorDodge under the
    // source 1, and a gray with such a difference of its components has no hue
    QCOMPARE(RasterReferenceBlend::blendComponent(Mode::ColorDodge, 1e-16, 1.0), 0.0);
    QCOMPARE(RasterReferenceBlend::blendComponent(Mode::ColorBurn, 1.0 - 1e-16, 0.0), 1.0);
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Hue, { 0.6, 0.4, 0.2 }, { 0.5, 0.5 + 1e-15, 0.5 }), { 0.438, 0.438, 0.438 });
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Saturation, { 0.5, 0.5 + 1e-15, 0.5 }, { 0.6, 0.4, 0.2 }), { 0.5, 0.5, 0.5 });

    // Beyond it the functions are exact: 1e-7 / 0.5; the hue of (0, 1e-6, 0) is a full green
    QCOMPARE(RasterReferenceBlend::blendComponent(Mode::ColorDodge, 1e-7, 0.5), 2e-7);
    QCOMPARE(RasterReferenceBlend::blendComponent(Mode::ColorDodge, 1e-7, 1.0), 1.0);
    COMPARE_VALUES(RasterReferenceBlend::blendRgb(Mode::Hue, { 0.6, 0.4, 0.2 }, { 0.0, 1e-6, 0.0 }), { 0.202, 0.602, 0.202 });

    // There a renderer in floats can have another result, so such places are marked: 1e-5 / 0.05 and 0.005 / 0.01, but not
    // 0.2 / 0.5, the backdrop 0 and a result limited to 1
    QVERIFY(RasterReferenceBlend::isIllConditioned(Mode::ColorDodge, 1e-5, 0.95));
    QVERIFY(RasterReferenceBlend::isIllConditioned(Mode::ColorDodge, 0.005, 0.99));
    QVERIFY(RasterReferenceBlend::isIllConditioned(Mode::ColorBurn, 1.0 - 1e-5, 0.05));
    QVERIFY(!RasterReferenceBlend::isIllConditioned(Mode::ColorDodge, 0.2, 0.5));
    QVERIFY(!RasterReferenceBlend::isIllConditioned(Mode::ColorDodge, 0.0, 1.0));
    QVERIFY(!RasterReferenceBlend::isIllConditioned(Mode::ColorDodge, 0.5, 1.0));
    QVERIFY(!RasterReferenceBlend::isIllConditioned(Mode::Multiply, 1e-5, 0.95));
    QVERIFY(RasterReferenceBlend::isIllConditionedRgb(Mode::Hue, { 0.6, 0.4, 0.2 }, { 0.5, 0.50001, 0.5 }));
    QVERIFY(!RasterReferenceBlend::isIllConditionedRgb(Mode::Hue, { 0.6, 0.4, 0.2 }, { 0.5, 0.5, 0.5 }));
    QVERIFY(!RasterReferenceBlend::isIllConditionedRgb(Mode::Color, { 0.6, 0.4, 0.2 }, { 0.5, 0.50001, 0.5 }));

    // The mark goes through a group and through a mask to the page, but not from an object that is not seen
    const RasterReferenceCompositor& compositor = Helper::getCompositor();
    ElementState dodge;
    dodge.blendMode = Mode::ColorDodge;
    const Helper::Elements steep = { Element::fill(ElementState(), 1.0, Color::rgb(1e-5, 0.5, 0.5)), Element::fill(dodge, 1.0, Color::rgb(0.95, 0.0, 0.0)) };
    const Element group = Element::group(ElementState(), true, false, steep, RasterColorSpace::rgb());
    QVERIFY(compositor.compositePage({ group }).isIllConditioned);
    ElementState masked;
    auto mask = std::make_shared<RasterReferenceMask>();
    mask->group = group;
    masked.softMask = mask;
    QVERIFY(compositor.compositePage({ Element::fill(masked, 1.0, Color::rgb(1.0, 0.0, 0.0)) }).isIllConditioned);
    ElementState hidden;
    hidden.clip = 0.0;
    QVERIFY(!compositor.compositePage({ Element::group(hidden, true, false, steep) }).isIllConditioned);
    QVERIFY(!compositor.compositePage({ steep.front() }).isIllConditioned);
}

void RasterReferenceTest::softMasks()
{
    using Type = RasterReferenceMask::Type;
    const RasterReferenceCompositor& compositor = Helper::getCompositor();
    ElementState half;
    half.fillAlpha = 0.5;

    // Luminosity: 0.8 with the alpha 0.5 over /BC 0.2 = 0.5; over the default black 0.4
    RasterReferenceMask mask;
    mask.type = Type::Luminosity;
    mask.group = Element::group(ElementState(), true, false, { Element::fill(half, 1.0, Color::gray(0.8)) }, RasterColorSpace::gray());
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.4) < 1e-12);
    mask.backdrop = { 0.2 };
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.5) < 1e-12);

    // Outside of the group only /BC; /TR is applied there too, and its result is clamped
    mask.group.elements.clear();
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.2) < 1e-12);
    mask.transfer = [](double x) { return 1.0 - x; };
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.8) < 1e-12);
    mask.transfer = [](double x) { return 7.0 * x; };
    QCOMPARE(compositor.getMaskValue(mask), 1.0);
    mask.transfer = [](double x) { return x - 0.7; };
    QCOMPARE(compositor.getMaskValue(mask), 0.0);

    // Multiply in a group that is not isolated sees /BC: 0.5 x 0.8 = 0.4; in an isolated one 0.8
    ElementState multiply;
    multiply.blendMode = Mode::Multiply;
    mask.transfer = nullptr;
    mask.backdrop = { 0.5 };
    mask.group.elements = { Element::fill(multiply, 1.0, Color::gray(0.8)) };
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.8) < 1e-12);
    mask.group.isIsolated = false;
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.4) < 1e-12);

    // The luminosity of RGB and CMYK (11.5.3): 0.3 x 0.2 + 0.59 x 0.4 + 0.11 x 0.6 = 0.362;
    // 1 - (0.3 x 0.4 + 0.59 x 0.2 + 0.11 x 0.06 + 0.5) = 0.2554
    mask.backdrop.clear();
    mask.group = Element::group(ElementState(), true, false, { Element::fill(ElementState(), 1.0, Color::rgb(0.2, 0.4, 0.6)) }, RasterColorSpace::rgb());
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.362) < 1e-12);
    mask.group = Element::group(ElementState(), true, false, { Element::fill(ElementState(), 1.0, Color::cmyk(0.4, 0.2, 0.06, 0.5)) }, RasterColorSpace::cmyk());
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.2554) < 1e-12);

    // A spot ink is not available in the mask: its alternate color is used
    mask.group = Element::group(ElementState(), true, false, { Element::fill(ElementState(), 1.0, Color::separation("Spot", 1.0, RasterColorSpace::rgb(), { 0.2, 0.4, 0.6 })) }, RasterColorSpace::rgb());
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.362) < 1e-12);

    // Alpha: only the alpha of the group, 1 - 0.5 x 0.5 = 0.75; an empty group has 0
    mask.type = Type::Alpha;
    mask.group = Element::group(ElementState(), true, false, { Element::fill(half, 1.0, Color::gray(0.1)), Element::fill(half, 1.0, Color::gray(0.9)) }, RasterColorSpace::gray());
    QVERIFY(std::abs(compositor.getMaskValue(mask) - 0.75) < 1e-12);
    mask.group.elements.clear();
    QCOMPARE(compositor.getMaskValue(mask), 0.0);
}

void RasterReferenceTest::implicitGroups()
{
    const RasterReferenceCompositor& compositor = Helper::getCompositor();
    const Color red = Color::rgb(1.0, 0.0, 0.0);
    const Color blue = Color::rgb(0.0, 0.0, 1.0);
    ElementState half;
    half.fillAlpha = 0.5;
    half.strokeAlpha = 0.5;

    // B with the alpha 0.5: in the common part only the stroke. Without the group it would be 2/3 blue and 1/3 red with
    // the alpha 0.75.
    Helper::Result result = compositor.compositePage({ Element::fillAndStroke(half, 1.0, red, 1.0, blue) });
    COMPARE_VALUES(result.process, { 0.0, 0.0, 1.0 });
    QCOMPARE(result.alpha, 0.5);

    // Two glyphs with the alpha 0.5 and text knockout: the second one; without it both
    const Element first = Element::fill(half, 1.0, red);
    const Element second = Element::fill(half, 1.0, blue);
    result = compositor.compositePage({ Element::textKnockout({ first, second }) });
    COMPARE_VALUES(result.process, { 0.0, 0.0, 1.0 });
    QCOMPARE(result.alpha, 0.5);
    result = compositor.compositePage({ first, second });
    COMPARE_VALUES(result.process, { 1.0 / 3.0, 0.0, 2.0 / 3.0 });
    QCOMPARE(result.alpha, 0.75);

    // B with overprint (both parameters) and equal alphas: the stroke (0, 0.7, 0, 0) prints over the fill
    // (0.8, 0, 0, 0) with OPM 1, the group (0.8, 0.7, 0, 0) has the alpha 0.5
    const RasterReferenceCompositor cmyk({ RasterColorSpace::cmyk(), { }, nullptr, nullptr });
    ElementState overprint = half;
    overprint.isFillOverprint = true;
    overprint.isStrokeOverprint = true;
    overprint.overprintMode = 1;
    const Color cyan = Color::cmyk(0.8, 0.0, 0.0, 0.0);
    const Color magenta = Color::cmyk(0.0, 0.7, 0.0, 0.0);
    result = cmyk.compositePage({ Element::fillAndStroke(overprint, 1.0, cyan, 1.0, magenta) });
    COMPARE_VALUES(result.process, { 0.8, 0.7, 0.0, 0.0 });
    QCOMPARE(result.alpha, 0.5);

    // The clip and the soft mask are applied once, to the group: 0.5 x 0.6 x the alpha 0.5
    ElementState masked = overprint;
    masked.clip = 0.5;
    auto mask = std::make_shared<RasterReferenceMask>();
    mask->group = Element::group(ElementState(), true, false, { Element::fill(ElementState(), 1.0, Color::gray(0.6)) }, RasterColorSpace::gray());
    masked.softMask = mask;
    result = cmyk.compositePage({ Element::fillAndStroke(masked, 1.0, cyan, 1.0, magenta) });
    COMPARE_VALUES(result.process, { 0.8, 0.7, 0.0, 0.0 });
    QCOMPARE(result.shape, 0.5);
    QVERIFY(std::abs(result.alpha - 0.15) < 1e-12);

    // The same for the knockout group of B without overprint, and for a text object with text knockout: the clip 0.5 is the
    // alpha of the whole object, two opaque glyphs do not give 0.75
    ElementState clipped;
    clipped.clip = 0.5;
    result = compositor.compositePage({ Element::fillAndStroke(clipped, 1.0, red, 1.0, blue) });
    COMPARE_VALUES(result.process, { 0.0, 0.0, 1.0 });
    QCOMPARE(result.alpha, 0.5);
    result = compositor.compositePage({ Element::textKnockout({ Element::fill(ElementState(), 1.0, red), Element::fill(ElementState(), 1.0, blue) }, 0.5) });
    COMPARE_VALUES(result.process, { 0.0, 0.0, 1.0 });
    QCOMPARE(result.alpha, 0.5);

    // With only one of the parameters, or with different alphas, the stroke knocks the fill out
    overprint.isFillOverprint = false;
    COMPARE_VALUES(cmyk.compositePage({ Element::fillAndStroke(overprint, 1.0, cyan, 1.0, magenta) }).process, { 0.0, 0.7, 0.0, 0.0 });
    overprint.isFillOverprint = true;
    overprint.fillAlpha = 0.6;
    COMPARE_VALUES(cmyk.compositePage({ Element::fillAndStroke(overprint, 1.0, cyan, 1.0, magenta) }).process, { 0.0, 0.7, 0.0, 0.0 });
}

void RasterReferenceTest::patterns()
{
    const RasterReferenceCompositor& compositor = Helper::getCompositor();
    const auto createGray = [](double value) { return Color::rgb(value, value, value); };
    ElementState half;
    half.fillAlpha = 0.5;
    ElementState multiply;
    multiply.blendMode = Mode::Multiply;

    // The page 0.5, the cell: 0.8, then 0.6 by Multiply = 0.48; painted with the alpha 0.5: 0.49
    const Element page = Element::fill(ElementState(), 1.0, createGray(0.5));
    const Helper::Elements cell = { Element::fill(ElementState(), 1.0, createGray(0.8)), Element::fill(multiply, 1.0, createGray(0.6)) };
    QVERIFY(std::abs(compositor.compositePage({ page, Element::tilingPattern(half, 1.0, cell) }).process.front() - 0.49) < 1e-12);

    // The cell blends with the page: Multiply alone gives 0.5 x 0.6 = 0.3, with the alpha 0.5: 0.4
    QVERIFY(std::abs(compositor.compositePage({ page, Element::tilingPattern(half, 1.0, { cell.back() }) }).process.front() - 0.4) < 1e-12);

    // Outside of the path nothing is painted
    QCOMPARE(compositor.compositePage({ Element::tilingPattern(half, 0.0, cell) }).shape, 0.0);

    // A shading pattern: the shape 0.25 of the shading over its background, 0.75 x 0.2 + 0.25 x 0.6 = 0.3. The result has
    // to be that of the implicit knockout group of 11.6.7.
    const Element shading = Element::shadingPattern(half, 1.0, 0.25, createGray(0.6), createGray(0.2));
    const Helper::Result result = compositor.compositePage({ shading });
    COMPARE_VALUES(result.process, { 0.3, 0.3, 0.3 });
    QCOMPARE(result.alpha, 0.5);
    const Element group = Element::group(half, false, true, { Element::fill(ElementState(), 1.0, createGray(0.2)), Element::fill(ElementState(), 0.25, createGray(0.6)) });
    QVERIFY(Helper::isEqual(compositor.compositePage({ page, shading }), compositor.compositePage({ page, group })));

    // A stroke by a pattern uses CA, 0.8, not ca, 0.5
    ElementState different = half;
    different.strokeAlpha = 0.8;
    QCOMPARE(compositor.compositePage({ Element::tilingPattern(different, 1.0, cell, true) }).alpha, 0.8);
    QCOMPARE(compositor.compositePage({ Element::tilingPattern(different, 1.0, cell, false) }).alpha, 0.5);
    QCOMPARE(compositor.compositePage({ Element::shadingPattern(different, 1.0, 1.0, createGray(0.6), std::nullopt, true) }).alpha, 0.8);

    // A shading is not a color given directly, so OPM 1 does not keep the components 0 of the backdrop (8.6.7)
    const RasterReferenceCompositor cmyk({ RasterColorSpace::cmyk(), { }, nullptr, nullptr });
    ElementState overprint;
    overprint.isFillOverprint = true;
    overprint.overprintMode = 1;
    const Element inks = Element::fill(ElementState(), 1.0, Color::cmyk(0.5, 0.5, 0.5, 0.5));
    COMPARE_VALUES(cmyk.compositePage({ inks, Element::shadingPattern(overprint, 1.0, 1.0, Color::cmyk(0.2, 0.0, 0.7, 0.0), std::nullopt) }).process, { 0.2, 0.0, 0.7, 0.0 });
    COMPARE_VALUES(cmyk.compositePage({ inks, Element::fill(overprint, 1.0, Color::cmyk(0.2, 0.0, 0.7, 0.0)) }).process, { 0.2, 0.5, 0.7, 0.5 });

    // Without a background the shape is that of the shading
    QCOMPARE(compositor.compositePage({ Element::shadingPattern(half, 1.0, 0.0, createGray(0.6), std::nullopt) }).shape, 0.0);
}

void RasterReferenceTest::sourceColors()
{
    const RasterReferenceCompositor::Spaces rgb = { RasterColorSpace::rgb() };
    const RasterReferenceCompositor::Spaces cmyk = { RasterColorSpace::cmyk() };
    const RasterReferenceCompositor compositor({ RasterColorSpace::cmyk(), { "Orange", "Green" }, nullptr, nullptr });
    const RasterColorValues alternate = { 0.0, 0.25, 0.5, 0.0 };

    // A spot ink: nothing in the process components - the tint 0 or the additive value 1 - and in the other ink
    RasterReferenceCompositor::ResolvedColor color = compositor.resolveColor(Color::separation("Green", 0.5, RasterColorSpace::cmyk(), alternate), cmyk, 0);
    COMPARE_VALUES(color.process, { 0.0, 0.0, 0.0, 0.0 });
    COMPARE_VALUES(color.spots, { 0.0, 0.5 });
    COMPARE_VALUES(compositor.resolveColor(Color::separation("Green", 0.5, RasterColorSpace::cmyk(), alternate), rgb, 0).process, { 1.0, 1.0, 1.0 });

    // All: the tint in every ink, complemented in additive components (8.6.6.4)
    color = compositor.resolveColor(Color::separation("All", 0.7, RasterColorSpace::cmyk(), alternate), rgb, 0);
    COMPARE_VALUES(color.process, { 0.3, 0.3, 0.3 });
    COMPARE_VALUES(color.spots, { 0.7, 0.7 });
    COMPARE_VALUES(compositor.resolveColor(Color::separation("All", 0.7, RasterColorSpace::cmyk(), alternate), cmyk, 0).process, { 0.7, 0.7, 0.7, 0.7 });

    // None: the object does nothing, also in a knockout group (the red stays)
    QVERIFY(!compositor.resolveColor(Color::separation("None", 1.0, RasterColorSpace::cmyk(), alternate), cmyk, 0).isPainting);
    const Element red = Element::fill(ElementState(), 1.0, Color::rgb(1.0, 0.0, 0.0));
    COMPARE_VALUES(Helper::composite(Helper::Result(), { red, Element::fill(ElementState(), 1.0, Color::separation("None", 1.0, RasterColorSpace::cmyk(), alternate)) }, true, true).process, { 1.0, 0.0, 0.0 });

    // An ink that is not available: the alternate color with all process components specified; one missing ink of a
    // DeviceN color sends all of it there
    color = compositor.resolveColor(Color::separation("Violet", 0.5, RasterColorSpace::cmyk(), alternate), cmyk, 1);
    COMPARE_VALUES(color.process, alternate);
    QCOMPARE(std::count(color.isProcessPainted.cbegin(), color.isProcessPainted.cend(), true), std::ptrdiff_t(4));
    color = compositor.resolveColor(Color::deviceN({ { "Green", 0.5 }, { "Violet", 0.5 } }, RasterColorSpace::cmyk(), alternate), cmyk, 0);
    COMPARE_VALUES(color.process, alternate);
    COMPARE_VALUES(color.spots, { 0.0, 0.0 });

    // The process colorants of a DeviceN color are components of a CMYK group, but not of an RGB one
    const Color mixed = Color::deviceN({ { "Black", 0.3 }, { "None", 0.9 }, { "Orange", 0.6 } }, RasterColorSpace::cmyk(), alternate);
    color = compositor.resolveColor(mixed, cmyk, 0);
    COMPARE_VALUES(color.process, { 0.0, 0.0, 0.0, 0.3 });
    COMPARE_VALUES(color.spots, { 0.6, 0.0 });
    COMPARE_VALUES(compositor.resolveColor(mixed, rgb, 0).process, { 1.0, 0.75, 0.5 });
}

void RasterReferenceTest::overprintTable()
{
    // Every cell of Table 146, expressed as "the source" or "the backdrop" for each component. The backdrop has the
    // tint 0.5 everywhere, so a component with 0.5 was kept.
    const RasterReferenceCompositor cmyk({ RasterColorSpace::cmyk(), { "Named", "Other" }, nullptr, nullptr });
    const RasterReferenceCompositor rgb({ RasterColorSpace::rgb(), { "Named", "Other" }, nullptr, nullptr });
    const RasterColorValues alternate = { 0.0, 0.0, 0.0, 0.0 };

    struct Row
    {
        const char* name;
        const RasterReferenceCompositor* compositor;
        Color color;
        std::array<RasterColorValues, 3> expected;  // OP false; OP true, OPM 0; OP true, OPM 1 - process components, Named, Other
    };
    const double b = 0.5;
    const std::vector<Row> rows = {
        // DeviceCMYK given directly: C, M, Y, K and the spot inks
        { "DeviceCMYK", &cmyk, Color::cmyk(0.2, 0.0, 0.7, 0.0), { { { 0.2, 0.0, 0.7, 0.0, 0.0, 0.0 }, { 0.2, 0.0, 0.7, 0.0, b, b }, { 0.2, b, 0.7, b, b, b } } } },
        // DeviceCMYK in a group with other process components: 1 - 0.2, 1 - 0, 1 - 0.7
        { "DeviceCMYK in RGB", &rgb, Color::cmyk(0.2, 0.0, 0.7, 0.0), { { { 0.8, 1.0, 0.3, 0.0, 0.0 }, { 0.8, 1.0, 0.3, b, b }, { 0.8, 1.0, 0.3, b, b } } } },
        // Another process space, and DeviceCMYK that is not given directly (an image, a shading)
        { "DeviceGray", &cmyk, Color::gray(0.4), { { { 0.0, 0.0, 0.0, 0.6, 0.0, 0.0 }, { 0.0, 0.0, 0.0, 0.6, b, b }, { 0.0, 0.0, 0.0, 0.6, b, b } } } },
        { "DeviceCMYK image", &cmyk, Color::cmyk(0.2, 0.0, 0.7, 0.0).sampled(), { { { 0.2, 0.0, 0.7, 0.0, 0.0, 0.0 }, { 0.2, 0.0, 0.7, 0.0, b, b }, { 0.2, 0.0, 0.7, 0.0, b, b } } } },
        // Separation and DeviceN: the process components, the named and the other spot ink. The tint 0 is painted too.
        { "Separation", &cmyk, Color::separation("Named", 0.8, RasterColorSpace::cmyk(), alternate), { { { 0.0, 0.0, 0.0, 0.0, 0.8, 0.0 }, { b, b, b, b, 0.8, b }, { b, b, b, b, 0.8, b } } } },
        { "Separation in RGB", &rgb, Color::separation("Named", 0.8, RasterColorSpace::cmyk(), alternate), { { { 1.0, 1.0, 1.0, 0.8, 0.0 }, { b, b, b, 0.8, b }, { b, b, b, 0.8, b } } } },
        { "Separation of the tint 0", &cmyk, Color::separation("Named", 0.0, RasterColorSpace::cmyk(), alternate), { { { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 }, { b, b, b, b, 0.0, b }, { b, b, b, b, 0.0, b } } } },
        { "Separation Magenta", &cmyk, Color::separation("Magenta", 0.8, RasterColorSpace::cmyk(), alternate), { { { 0.0, 0.8, 0.0, 0.0, 0.0, 0.0 }, { b, 0.8, b, b, b, b }, { b, 0.8, b, b, b, b } } } },
        { "DeviceN", &cmyk, Color::deviceN({ { "Cyan", 0.0 }, { "Other", 0.3 } }, RasterColorSpace::cmyk(), alternate), { { { 0.0, 0.0, 0.0, 0.0, 0.0, 0.3 }, { 0.0, b, b, b, b, 0.3 }, { 0.0, b, b, b, b, 0.3 } } } } };

    for (const Row& row : rows)
    {
        const bool isCmyk = row.compositor == &cmyk;
        const Element backdrop = Element::fill(ElementState(), 1.0, Color::separation("All", 0.5, RasterColorSpace::cmyk(), alternate));
        for (int column = 0; column < 3; ++column)
        {
            ElementState state;
            state.isFillOverprint = column > 0;
            state.overprintMode = column == 2 ? 1 : 0;
            const Helper::Result result = row.compositor->compositePage({ backdrop, Element::fill(state, 1.0, row.color) });
            RasterColorValues values = result.process;
            values.insert(values.end(), result.spots.cbegin(), result.spots.cend());
            QCOMPARE(values.size(), size_t(isCmyk ? 6 : 5));
            QVERIFY2(Helper::isNear(values, row.expected[size_t(column)]), (QByteArray(row.name) + " " + QByteArray::number(column) + ": " + Helper::toText(values)).constData());

            // The last row of the table: a group paints all components, whatever its state is
            const Helper::Result group = row.compositor->compositePage({ backdrop, Element::group(state, true, false, { Element::fill(ElementState(), 1.0, row.color) }) });
            values = group.process;
            values.insert(values.end(), group.spots.cbegin(), group.spots.cend());
            QVERIFY2(Helper::isNear(values, row.expected[0]), (QByteArray(row.name) + " in a group: " + Helper::toText(values)).constData());
        }
    }
}

void RasterReferenceTest::overprintByHand()
{
    // The backdrop has the tint 0.4 and the alpha 1. A spot ink is painted with overprint and the alpha 0.5: the process
    // tint stays 0.4. Without overprint it is half erased, 0.2.
    const RasterReferenceCompositor cmyk({ RasterColorSpace::cmyk(), { "Spot" }, nullptr, nullptr });
    const Element backdrop = Element::fill(ElementState(), 1.0, Color::cmyk(0.4, 0.4, 0.4, 0.4));
    const Color spot = Color::separation("Spot", 0.6, RasterColorSpace::cmyk(), { 0.0, 0.0, 0.0, 0.0 });
    ElementState state;
    state.fillAlpha = 0.5;
    Helper::Result result = cmyk.compositePage({ backdrop, Element::fill(state, 1.0, spot) });
    COMPARE_VALUES(result.process, { 0.2, 0.2, 0.2, 0.2 });
    COMPARE_VALUES(result.spots, { 0.3 });
    state.isFillOverprint = true;
    result = cmyk.compositePage({ backdrop, Element::fill(state, 1.0, spot) });
    COMPARE_VALUES(result.process, { 0.4, 0.4, 0.4, 0.4 });
    COMPARE_VALUES(result.spots, { 0.3 });

    // With Multiply (11.7.4.3): the implicit group has the color of the backdrop in the kept component, the additive 0.6;
    // it is multiplied with the backdrop, 0.36, and with the alpha 0.5: 0.48, the tint 0.52.
    state.blendMode = Mode::Multiply;
    result = cmyk.compositePage({ backdrop, Element::fill(state, 1.0, spot) });
    COMPARE_VALUES(result.process, { 0.52, 0.52, 0.52, 0.52 });

    // A blend mode that is not white-preserving is replaced by Normal for the spot ink: over the tint 0.3, Difference with
    // the tint 0.6 gives 0.6 (the function itself would give the additive 0.7 - 0.4 = 0.3, the tint 0.7)
    const Element spotBackdrop = Element::fill(ElementState(), 1.0, Color::separation("Spot", 0.3, RasterColorSpace::cmyk(), { 0.0, 0.0, 0.0, 0.0 }));
    ElementState difference;
    difference.blendMode = Mode::Difference;
    COMPARE_VALUES(cmyk.compositePage({ spotBackdrop, Element::fill(difference, 1.0, spot) }).spots, { 0.6 });
    difference.blendMode = Mode::Multiply;
    COMPARE_VALUES(cmyk.compositePage({ spotBackdrop, Element::fill(difference, 1.0, spot) }).spots, { 1.0 - 0.7 * 0.4 });
}

// ---------------------------------------------------------------------------------------------------------------------
//  Properties of the model
// ---------------------------------------------------------------------------------------------------------------------

void RasterReferenceTest::groupWithoutEffect()
{
    // 11.4.4, NOTE 5: a non-isolated group with the knockout of its parent, painted by Normal and 1, has no effect
    Helper helper(RasterRandomPages::getFirstSeed(2));
    int differentKnockout = 0;
    const int count = RasterRandomPages::getCount(5000);
    for (int i = 0; i < count; ++i)
    {
        const Helper::Elements elements = helper.getElements(Helper::Options());
        const bool isKnockout = helper.isChance(50);
        QVERIFY2(helper.isEqualInStack(elements, { Element::group(ElementState(), false, isKnockout, elements) }, isKnockout), QByteArray::number(i).constData());
        differentKnockout += helper.isEqualInStack(elements, { Element::group(ElementState(), false, !isKnockout, elements) }, isKnockout) ? 0 : 1;
    }

    // The check sees a difference, when the condition does not hold
    QVERIFY(differentKnockout > count / 10);
}

void RasterReferenceTest::propertiesOfGroups()
{
    Helper helper(3);
    for (int i = 0; i < 5000; ++i)
    {
        const Helper::Elements elements = helper.getElements(Helper::Options());
        const bool isKnockout = helper.isChance(50);
        const bool isIsolated = helper.isChance(50);
        const Helper::Result backdrop = helper.getBackdrop();
        const Helper::Result result = Helper::composite(backdrop, elements, isIsolated, isKnockout);

        // The ranges: the alpha is a product of the shape and of an opacity, so it is not above the shape
        QVERIFY(result.shape >= 0.0 && result.shape <= 1.0 + 1e-12);
        QVERIFY(result.alpha >= -1e-12 && result.alpha <= result.shape + 1e-12);
        QVERIFY(std::isfinite(result.process.front()));

        // 11.4.5: an isolated group does not depend on its backdrop
        QVERIFY(Helper::isEqual(Helper::composite(backdrop, elements, true, isKnockout), Helper::composite(helper.getBackdrop(), elements, true, isKnockout)));

        // The shape and the alpha of any group do not depend on the backdrop (11.4.4, NOTE 4)
        const Helper::Result other = Helper::composite(helper.getBackdrop(), elements, false, isKnockout);
        const Helper::Result isolated = Helper::composite(Helper::Result(), elements, true, isKnockout);
        QVERIFY(std::abs(other.shape - isolated.shape) < 1e-12 && std::abs(other.alpha - isolated.alpha) < 1e-9);

        // 11.4.6: an object of the shape 1 in a knockout group hides everything under it, whatever its opacity is
        ElementState state = helper.getState(Helper::Options());
        state.isAlphaShape = false;
        state.clip = 1.0;
        const Element last = Element::fill(state, 1.0, helper.getColor());
        Helper::Elements withLast = elements;
        withLast.push_back(last);
        const Helper::Result knockedOut = Helper::composite(backdrop, withLast, isIsolated, true);
        const Helper::Result alone = Helper::composite(backdrop, { last }, isIsolated, true);
        QVERIFY(Helper::isEqual(knockedOut, alone));

        // An object of the shape 0 changes nothing in any group; one of the opacity 0 nothing without knockout
        withLast.back().shape = 0.0;
        QVERIFY(Helper::isEqual(Helper::composite(backdrop, withLast, isIsolated, isKnockout), result));
        withLast.back().shape = 1.0;
        withLast.back().alpha = 0.0;
        const Helper::Result transparent = Helper::composite(backdrop, withLast, isIsolated, false);
        const Helper::Result without = Helper::composite(backdrop, elements, isIsolated, false);
        QVERIFY(std::abs(transparent.alpha - without.alpha) < 1e-12);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The formulas of the chapters 3 and 4
// ---------------------------------------------------------------------------------------------------------------------

/// The shortened formulas of the chapter 3 of the task, only for this comparison: the color of the group without the
/// backdrop and multiplied by the alpha
class RasterShortCompositor
{
public:
    struct Planes
    {
        std::array<double, 3> color = { };  ///< G, additive
        double alpha = 0.0;
        double shape = 0.0;
    };

    /// \param initial P_0 and a_0 of the backdrop
    static Planes compositeGroup(const std::vector<Element>& elements, bool isKnockout, const Planes& initial)
    {
        Planes group;
        for (const Element& element : elements)
        {
            // The backdrop of the element: that of the group with the elements before it
            Planes backdrop = initial;
            if (!isKnockout)
            {
                for (size_t i = 0; i < 3; ++i)
                {
                    backdrop.color[i] = group.color[i] + (1.0 - group.alpha) * initial.color[i];
                }
                backdrop.alpha = initial.alpha + group.alpha - initial.alpha * group.alpha;
            }

            Planes source;
            if (element.type == Element::Type::Group)
            {
                source = compositeGroup(element.elements, element.isKnockout, element.isIsolated ? Planes() : backdrop);
            }
            else
            {
                source.shape = element.shape;
                source.alpha = element.shape;
                for (size_t i = 0; i < 3; ++i)
                {
                    source.color[i] = element.shape * element.color.values[i];
                }
            }

            const double shape = element.clip * (element.isAlphaShape ? element.alpha : 1.0);
            const double fs = source.shape * shape;
            const double as = source.alpha * element.clip * element.alpha;

            // C_s and B need the colors, which are divided by the alphas only here
            std::array<double, 3> cs = { };
            std::array<double, 3> cb = { };
            for (size_t i = 0; i < 3; ++i)
            {
                cs[i] = source.alpha > 0.0 ? source.color[i] / source.alpha : 0.0;
                cb[i] = backdrop.alpha > 0.0 ? backdrop.color[i] / backdrop.alpha : 0.0;
            }
            std::vector<double> blended;
            if (RasterReferenceBlend::isSeparable(element.blendMode))
            {
                for (size_t i = 0; i < 3; ++i)
                {
                    blended.push_back(RasterReferenceBlend::blendComponent(element.blendMode, cb[i], cs[i]));
                }
            }
            else
            {
                blended = RasterReferenceBlend::blendRgb(element.blendMode, { cb[0], cb[1], cb[2] }, { cs[0], cs[1], cs[2] });
            }

            const double keep = 1.0 - (isKnockout ? fs : as);
            for (size_t i = 0; i < 3; ++i)
            {
                const double s = (1.0 - backdrop.alpha) * cs[i] + backdrop.alpha * blended[i];
                group.color[i] = keep * group.color[i] + as * s;
            }
            group.alpha = keep * group.alpha + as;
            group.shape = group.shape + fs - group.shape * fs;
        }
        return group;
    }
};

void RasterReferenceTest::shortFormulas()
{
    // The formulas of the chapter 3 against the general ones: all blend modes, all kinds of groups, fractional shapes
    // and alphas, AIS and clips; process components only (the document has the overprint in the chapter 4)
    Helper helper(RasterRandomPages::getFirstSeed(4));
    Helper::Options options;
    options.isOverprint = false;
    double maximumDifference = 0.0;
    const int count = RasterRandomPages::getCount(20000);
    for (int i = 0; i < count; ++i)
    {
        // Every fourth tree has all 16 modes, but no nested groups (Helper::Options::isContinuous)
        options.isContinuous = i % 4 != 0;
        options.maximumDepth = options.isContinuous ? 5 : 0;
        Helper::Elements elements = helper.getElements(options);
        // The spot colors use their alternate color, which is in RGB
        const RasterReferenceCompositor compositor({ RasterColorSpace::rgb(), { }, nullptr, nullptr });
        const Helper::Result backdrop = helper.getBackdrop();
        const bool isKnockout = helper.isChance(50);
        const Helper::Result expected = compositor.compositeGroup(backdrop, elements, false, isKnockout, { RasterColorSpace::rgb() });

        RasterShortCompositor::Planes initial;
        initial.alpha = backdrop.alpha;
        for (size_t j = 0; j < 3; ++j)
        {
            initial.color[j] = backdrop.process[j] * backdrop.alpha;
        }
        const RasterShortCompositor::Planes result = RasterShortCompositor::compositeGroup(elements, isKnockout, initial);
        double difference = std::max(std::abs(result.alpha - expected.alpha), std::abs(result.shape - expected.shape));
        for (size_t j = 0; j < 3; ++j)
        {
            difference = std::max(difference, std::abs(result.color[j] - expected.process[j] * expected.alpha));
        }
        maximumDifference = std::max(maximumDifference, difference);
        QVERIFY2(difference < 1e-9, QByteArray::number(i).constData());
    }
    qInfo("The largest difference of the short formulas in %d trees: %g", count, maximumDifference);
}

void RasterReferenceTest::shortcutText()
{
    // Row 1 of the chapter 4: a text object with one paint is one object with the union of the shapes of the glyphs.
    // It holds for any alpha, blend mode, overprint and mask used as the opacity, in both kinds of parents.
    Helper helper(5);
    int accumulatedShapes = 0;
    for (int i = 0; i < 5000; ++i)
    {
        ElementState state = helper.getState(Helper::Options());
        state.isAlphaShape = false;
        const Color color = helper.getColor();
        const double firstShape = helper.getFactor();
        const double secondShape = helper.getFactor();
        const double shape = firstShape + secondShape - firstShape * secondShape;
        const bool isParentKnockout = helper.isChance(50);
        const auto createText = [&](ElementState glyphState)
        {
            // The clip belongs to the whole text object (R1), also with a smoothed edge
            glyphState.clip = 1.0;
            return Element::textKnockout({ Element::fill(glyphState, firstShape, color), Element::fill(glyphState, secondShape, color) }, state.clip);
        };
        QVERIFY2(helper.isEqualInStack({ createText(state) }, { Element::fill(state, shape, color) }, isParentKnockout), QByteArray::number(i).constData());

        // It does not hold with AIS and an alpha (or a mask) under 1: the shapes of overlapping glyphs accumulate
        state.isAlphaShape = true;
        accumulatedShapes += helper.isEqualInStack({ createText(state) }, { Element::fill(state, shape, color) }, isParentKnockout) ? 0 : 1;

        // Row 2: more colors, Normal, the opacity 1, no overprint - the glyphs are painted directly
        Helper::Options opaque;
        opaque.isBlendMode = false;
        opaque.isOpacity = false;
        opaque.isOverprint = false;
        opaque.maximumDepth = 0;
        Helper::Elements glyphs = helper.getElements(opaque);
        for (Element& glyph : glyphs)
        {
            glyph.clip = 1.0;
        }
        QVERIFY2(helper.isEqualInStack({ Element::textKnockout(glyphs) }, glyphs, isParentKnockout), QByteArray::number(i).constData());
    }
    QVERIFY(accumulatedShapes > 1000);

    // The limit of the row 2: at a smoothed edge of the clip two overlapping glyphs painted directly have the alpha
    // 1 - 0.5 x 0.5, the text object 0.5
    ElementState clipped;
    clipped.clip = 0.5;
    const Element red = Element::fill(ElementState(), 1.0, Color::rgb(1.0, 0.0, 0.0));
    const Element blue = Element::fill(ElementState(), 1.0, Color::rgb(0.0, 0.0, 1.0));
    QCOMPARE(Helper::getCompositor().compositePage({ Element::textKnockout({ red, blue }, 0.5) }).alpha, 0.5);
    QCOMPARE(Helper::getCompositor().compositePage({ Element::fill(clipped, 1.0, red.color), Element::fill(clipped, 1.0, blue.color) }).alpha, 0.75);

    // The counterexample: two opaque glyphs over each other with ca 0.5 and AIS. Each has the shape 0.5, the text object
    // 1 - 0.5 x 0.5 = 0.75, but one object of the united outline has 0.5.
    ElementState state;
    state.fillAlpha = 0.5;
    state.isAlphaShape = true;
    const Element glyph = Element::fill(state, 1.0, Color::rgb(1.0, 0.0, 0.0));
    QCOMPARE(Helper::getCompositor().compositePage({ Element::textKnockout({ glyph, glyph }) }).alpha, 0.75);
    QCOMPARE(Helper::getCompositor().compositePage({ glyph }).alpha, 0.5);
}

void RasterReferenceTest::shortcutFillStroke()
{
    // B as a knockout group in one formula: the shape is the union of f1, f2, the alpha (1 - f2) f1 q1 + f2 q2 and
    // the color the average of S1, S2 with these weights, S = (1 - a_b) C_s + a_b B(C_b, C_s) of the backdrop before it
    Helper helper(6);
    for (int i = 0; i < 5000; ++i)
    {
        ElementState state = helper.getState(Helper::Options());
        state.isFillOverprint = false;
        state.isStrokeOverprint = false;
        state.isAlphaShape = false;
        state.clip = 1.0;
        const Color fillColor = Color::rgb(helper.getNumber(), helper.getNumber(), helper.getNumber());
        const Color strokeColor = Color::rgb(helper.getNumber(), helper.getNumber(), helper.getNumber());
        const double f1 = helper.getFactor();
        const double f2 = helper.getFactor();
        const Helper::Result backdrop = helper.getBackdrop();
        const Helper::Result result = Helper::composite(backdrop, { Element::fillAndStroke(state, f1, fillColor, f2, strokeColor) }, false, false);

        const auto getSource = [&](const Color& color)
        {
            RasterColorValues blended;
            if (RasterReferenceBlend::isSeparable(state.blendMode))
            {
                for (size_t j = 0; j < 3; ++j)
                {
                    blended.push_back(RasterReferenceBlend::blendComponent(state.blendMode, backdrop.process[j], color.values[j]));
                }
            }
            else
            {
                blended = RasterReferenceBlend::blendRgb(state.blendMode, backdrop.process, color.values);
            }
            for (size_t j = 0; j < 3; ++j)
            {
                blended[j] = (1.0 - backdrop.alpha) * color.values[j] + backdrop.alpha * blended[j];
            }
            return blended;
        };
        const RasterColorValues s1 = getSource(fillColor);
        const RasterColorValues s2 = getSource(strokeColor);
        const double fillWeight = (1.0 - f2) * f1 * state.fillAlpha;
        const double strokeWeight = f2 * state.strokeAlpha;
        QVERIFY(std::abs(result.alpha - (fillWeight + strokeWeight)) < 1e-12);
        QVERIFY(std::abs(result.shape - (f1 + f2 - f1 * f2)) < 1e-12);
        for (size_t j = 0; j < 3; ++j)
        {
            QVERIFY2(std::abs(result.process[j] * result.alpha - (fillWeight * s1[j] + strokeWeight * s2[j])) < 1e-9, QByteArray::number(i).constData());
        }
    }
}

void RasterReferenceTest::shortcutOverprint()
{
    // Overprint with another blend mode than Normal without the implicit group: a kept component has the additive source
    // (1 - a_b) + a_b C_b and is painted by the normal formula. Checked for the process components and the spot ink of
    // an object painted by a spot ink, in both kinds of parents.
    Helper helper(7);
    for (int i = 0; i < 5000; ++i)
    {
        ElementState state = helper.getState(Helper::Options());
        state.isFillOverprint = true;
        const double shape = helper.getFactor();
        const double tint = helper.getNumber();
        const bool isKnockout = helper.isChance(50);
        const bool isIsolated = helper.isChance(50);
        const Helper::Result backdrop = helper.getBackdrop();
        Helper::Options options;
        options.maximumDepth = 1;
        const Helper::Elements before = helper.getElements(options);
        Helper::Elements elements = before;
        elements.push_back(Element::fill(state, shape, Color::separation("Spot", tint, RasterColorSpace::rgb(), { 0.0, 0.0, 0.0 })));
        const Helper::Result expected = Helper::composite(backdrop, elements, isIsolated, isKnockout);

        // The backdrop of the object with its alpha: the initial one, or that with the elements before it
        const Helper::Result group = Helper::composite(backdrop, before, isIsolated, isKnockout);
        const double a0 = isIsolated ? 0.0 : backdrop.alpha;
        const double ag = isKnockout ? 0.0 : group.alpha;
        const double ab = a0 + ag - a0 * ag;
        RasterColorValues source(3, 1.0);
        if (ab > 0.0)
        {
            for (size_t j = 0; j < 3; ++j)
            {
                const double cb = (ag * group.process[j] + (1.0 - ag) * a0 * backdrop.process[j]) / ab;
                source[j] = std::clamp((1.0 - ab) + ab * cb, 0.0, 1.0);
            }
        }

        // The same object without overprint, whose process components are these sources
        ElementState plainState = state;
        plainState.isFillOverprint = false;
        elements.back() = Element::fill(plainState, shape, Color::process(RasterColorSpace::rgb(), source));
        const Helper::Result result = Helper::composite(backdrop, elements, isIsolated, isKnockout);
        QVERIFY(std::abs(result.alpha - expected.alpha) < 1e-12);
        for (size_t j = 0; j < 3; ++j)
        {
            QVERIFY2(std::abs(result.process[j] * result.alpha - expected.process[j] * expected.alpha) < 1e-9,
                     (QByteArray::number(i) + " " + RasterReferenceBlend::getName(state.blendMode) + " " + Helper::toText(result) + " - " + Helper::toText(expected)).constData());
        }
    }
}

void RasterReferenceTest::shortcutGroups()
{
    Helper helper(8);
    const int count = 5000;
    int overprintInIsolated = 0;
    int nestedBlendModes = 0;
    for (int i = 0; i < count; ++i)
    {
        const bool isParentKnockout = helper.isChance(50);
        const bool isKnockout = helper.isChance(50);
        const bool isIsolated = helper.isChance(50);
        const QByteArray number = QByteArray::number(i);

        Helper::Options normal;
        normal.isBlendMode = false;
        normal.isOverprint = false;
        normal.maximumDepth = 2;
        const Helper::Elements normalElements = helper.getElements(normal);

        // A non-isolated group whose elements (at all depths) use only Normal without overprint is an isolated one,
        // whatever its own alpha and blend mode are
        const ElementState groupState = helper.getState(Helper::Options());
        QVERIFY2(helper.isEqualInStack({ Element::group(groupState, false, isKnockout, normalElements) }, { Element::group(groupState, true, isKnockout, normalElements) }, isParentKnockout), number.constData());

        // Such a group (isolated or not) with the knockout of its parent, painted by Normal and 1, is dissolved
        QVERIFY2(helper.isEqualInStack({ Element::group(ElementState(), isIsolated, isParentKnockout, normalElements) }, normalElements, isParentKnockout), number.constData());

        // A knockout group whose elements use only Normal and the opacity 1 is dissolved in any parent
        Helper::Options opaque = normal;
        opaque.isOpacity = false;
        const Helper::Elements opaqueElements = helper.getElements(opaque);
        QVERIFY2(helper.isEqualInStack({ Element::group(ElementState(), isIsolated, true, opaqueElements) }, opaqueElements, isParentKnockout), number.constData());

        // A group with one Normal element without overprint: the element is painted with the product of the alphas and
        // the blend mode of the group. Both alphas have to be of the same kind (AIS).
        ElementState single = helper.getState(normal);
        ElementState outer = helper.getState(Helper::Options());
        outer.isAlphaShape = single.isAlphaShape;
        const double shape = helper.getFactor();
        const Color color = helper.getColor();
        ElementState product = outer;
        product.fillAlpha = outer.fillAlpha * single.fillAlpha;
        product.clip = outer.clip * single.clip;
        product.isFillOverprint = false;
        QVERIFY2(helper.isEqualInStack({ Element::group(outer, isIsolated, isKnockout, { Element::fill(single, shape, color) }) }, { Element::fill(product, shape, color) }, isParentKnockout), number.constData());

        // The limits of the conditions: an element with overprint in an isolated group must not be painted directly
        // (the isolated group has nothing to keep), in a non-isolated one it may
        ElementState overprint = single;
        overprint.isFillOverprint = true;
        ElementState overprintProduct = product;
        overprintProduct.isFillOverprint = true;
        QVERIFY2(helper.isEqualInStack({ Element::group(outer, false, isKnockout, { Element::fill(overprint, shape, color) }) }, { Element::fill(overprintProduct, shape, color) }, isParentKnockout), number.constData());
        overprintInIsolated += helper.isEqualInStack({ Element::group(outer, true, isKnockout, { Element::fill(overprint, shape, color) }) }, { Element::fill(overprintProduct, shape, color) }, isParentKnockout) ? 0 : 1;

        // "Elements use only Normal" means also the elements of non-isolated groups inside
        Helper::Elements hidden = { Element::group(ElementState(), false, false, helper.getElements(Helper::Options(), 3)) };
        nestedBlendModes += helper.isEqualInStack({ Element::group(ElementState(), false, false, hidden) }, { Element::group(ElementState(), true, false, hidden) }, isParentKnockout) ? 0 : 1;
    }
    QVERIFY(overprintInIsolated > count / 20);
    QVERIFY(nestedBlendModes > count / 20);
}

void RasterReferenceTest::shortcutMultiplyOnPaper()
{
    // 5.9 of the task: objects by Normal and Multiply directly on the page, composited with the white paper at the end,
    // are the same as painted over the opaque white paper. For the other modes the largest difference is printed.
    Helper helper(9);
    QMap<QByteArray, double> differences;
    for (int i = 0; i < 20000; ++i)
    {
        const Mode mode = RasterReferenceBlend::getAllModes()[size_t(i % 16)];
        ElementState normal;
        normal.fillAlpha = helper.getFactor();
        ElementState blended;
        blended.fillAlpha = helper.getFactor();
        blended.blendMode = mode;
        const Helper::Elements elements = { Element::fill(normal, helper.getFactor(), Color::rgb(helper.getNumber(), helper.getNumber(), helper.getNumber())),
                                            Element::fill(blended, helper.getFactor(), Color::rgb(helper.getNumber(), helper.getNumber(), helper.getNumber())) };
        Helper::Elements onPaper = elements;
        onPaper.insert(onPaper.begin(), Element::fill(ElementState(), 1.0, Color::rgb(1.0, 1.0, 1.0)));

        const RasterReferenceCompositor& compositor = Helper::getCompositor();
        const RasterColorValues expected = compositor.compositeOnPaper(compositor.compositePage(elements), { 1.0, 1.0, 1.0 });
        const RasterColorValues painted = compositor.compositePage(onPaper).process;
        double difference = 0.0;
        for (size_t j = 0; j < 3; ++j)
        {
            difference = std::max(difference, std::abs(expected[j] - painted[j]));
        }
        double& maximum = differences[RasterReferenceBlend::getName(mode)];
        maximum = std::max(maximum, difference);
    }

    QVERIFY(differences["Normal"] < 1e-9);
    QVERIFY(differences["Multiply"] < 1e-9);
    // Darken: over the empty page the object keeps its color and min(1, C_s) is C_s too, only a transparent object under
    // it makes a difference; Screen over the white is white
    QVERIFY(differences["Screen"] > 0.5);
    for (auto it = differences.cbegin(); it != differences.cend(); ++it)
    {
        qInfo("%s over the white paper: the largest difference %.3f", it.key().constData(), it.value());
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Pages
// ---------------------------------------------------------------------------------------------------------------------

void RasterReferenceTest::pageBuilder()
{
    QCOMPARE(RasterTestPage::number(0.1), QByteArray("0.1"));
    QCOMPARE(RasterTestPage::number(-0.0), QByteArray("0"));
    QCOMPARE(RasterTestPage::number(1e-7), QByteArray("0.0000001"));
    QCOMPARE(RasterTestPage::number(200.0), QByteArray("200"));

    // The cross and the corners of the square do not overlap and lie inside
    const QRectF square(40, 40, 120, 120);
    for (const QRectF& bar : RasterTestPage::getCrossBars(square))
    {
        QVERIFY(square.contains(bar));
        for (const QRectF& gap : RasterTestPage::getCrossGaps(square))
        {
            QVERIFY(!bar.intersects(gap));
        }
    }

    // A page that uses every function of the builder is read without an error
    RasterTestPage page(QRectF(0, 0, 100, 100));
    page.setGroup("/CS /DeviceCMYK").setPageEntries("/Rotate 90");
    const QByteArray mask = page.createSoftMask("Alpha", page.addGroup("0 g 0 0 100 100 re f", true, false), "/TR " + RasterTestPage::createExponentialFunction({ 1 }, { 0 }));
    const QByteArray deviceN = page.addColorSpace(page.createDeviceN({ "Cyan", "Orange" }, { { 1, 0, 0, 0 }, { 0, 0.5, 1, 0 } }));
    const QByteArray separation = page.addColorSpace(RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 }));
    const QByteArray icc = page.addColorSpace(page.createIccBased(RasterTestProfiles::createRgb(2.2), 3));
    RasterTestImageData image;
    image.width = 2;
    image.height = 1;
    image.bitsPerComponent = 2;
    image.colorSpace = RasterTestPage::createIndexed("/DeviceRGB", { 255, 0, 0, 0, 255, 0, 0, 0, 255 }, 3);
    image.samples = { 0, 2 };
    page.add(page.addMaskState(mask) + " gs " + deviceN + " cs 0.5 0.5 scn 0 0 10 10 re f " + separation + " CS 0.3 SCN 10 10 10 10 re S " + icc + " cs 0.1 0.2 0.3 scn 5 5 5 5 re f");
    page.add("q " + RasterTestPage::concat(QTransform(20, 0, 0, 20, 50, 50)) + page.addImage(image) + " Do Q");
    page.add("BT " + page.addSquareFont() + " 10 Tf (A) Tj " + page.addOutlineFont() + " 10 Tf (A) Tj ET");
    page.add("/Pattern cs " + page.addTilingPattern("1 g 0 0 5 5 re f", QRectF(0, 0, 10, 10), 10, 10) + " scn 0 0 50 50 re f");
    page.add(page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 })) + " scn 0 0 50 50 re f");
    page.add("/OC " + page.addLayer(true) + " BDC " + page.addForm("0 0 5 5 re f") + " Do EMC " + RasterTestPage::cross(QRectF(0, 0, 100, 100)) + "f");
    const pdf::PDFDocument document = page.build();
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    const QStringList errors = RasterTestComparison::getPageErrors(document, 0);
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join("; ")));

    // The reader does report an error: an unknown resource
    RasterTestPage wrongPage;
    wrongPage.add("/Unknown gs /Unknown Do");
    QVERIFY(!RasterTestComparison::getPageErrors(wrongPage.build(), 0).isEmpty());
}

void RasterReferenceTest::profiles()
{
    // The primaries of the wide space add up to the white, and a primary has components outside of 0 - 1
    const std::vector<std::vector<double>>& primaries = RasterTestProfiles::getWidePrimaries();
    for (size_t i = 0; i < 3; ++i)
    {
        QVERIFY(std::abs(primaries[0][i] + primaries[1][i] + primaries[2][i] - 1.0) < 1e-12);
    }

    // The profiles are complete (their conversions are checked by the cases ghent-icc-* of the catalog)
    for (const QByteArray& profile : { RasterTestProfiles::createGray(1.0), RasterTestProfiles::createRgb(1.0), RasterTestProfiles::createWideRgb(), RasterTestProfiles::createCmyk(false),
                                       RasterTestProfiles::createCmyk(true), RasterTestProfiles::createIntentRgb() })
    {
        QVERIFY(profile.size() > 128);
        QCOMPARE(profile.mid(36, 4), QByteArray("acsp"));
    }
    QCOMPARE(int(RasterTestProfiles::createCmyk(false).at(8)), 2);
    QCOMPARE(int(RasterTestProfiles::createCmyk(true).at(8)), 4);
}

void RasterReferenceTest::comparison()
{
    // A picture of 20 x 20 pixels of the page 200 x 200: white, the pixel (5, 14) is (0.5, 1, 1)
    RasterTestPage page;
    const pdf::PDFDocument document = page.build();
    const pdf::PDFPage* pdfPage = document.getCatalog()->getPage(0);
    RasterTestImage image;
    image.width = 20;
    image.height = 20;
    image.channels = RasterTestImage::getProcessChannels(RasterColorSpace::Model::RGB);
    image.values.assign(20 * 20 * 3, 1.0f);
    image.values[(14 * 20 + 5) * 3] = 0.5f;

    // The pixel is the area [50 50 60 60] of the page (the rows go from the top)
    RasterTestArea area;
    area.rect = QRectF(50, 50, 10, 10);
    area.margin = 0.0;
    area.paper = { 1.0, 1.0, 1.0 };
    const QString difference = RasterTestComparison::compareAreas(image, pdfPage, { area }, 0.01);
    QVERIFY2(difference.contains("pixel (5, 14)") && difference.contains("Red 0.5000 (expected 1.0000)"), qPrintable(difference));
    area.paper = { 0.505, 1.0, 1.0 };
    QCOMPARE(RasterTestComparison::compareAreas(image, pdfPage, { area }, 0.01), QString());

    // The other pixels are white; an area is reduced by its margin
    area.paper = { 1.0, 1.0, 1.0 };
    area.rect = QRectF(60, 0, 140, 200);
    QCOMPARE(RasterTestComparison::compareAreas(image, pdfPage, { area }, 0.0), QString());
    area.rect = QRectF(50, 0, 150, 200);
    QVERIFY(!RasterTestComparison::compareAreas(image, pdfPage, { area }, 0.01).isEmpty());
    area.margin = 1.0;
    QCOMPARE(RasterTestComparison::compareAreas(image, pdfPage, { area }, 0.01), QString());

    // Nothing passes without a comparison: no area, an area without a pixel, no expected value, not a number
    QVERIFY(!RasterTestComparison::compareAreas(image, pdfPage, { }, 1.0).isEmpty());
    area.margin = 0.0;
    area.rect = QRectF(52, 52, 5, 5);
    QVERIFY(!RasterTestComparison::compareAreas(image, pdfPage, { area }, 1.0).isEmpty());
    area.rect = QRectF(0, 0, 40, 40);
    area.paper.reset();
    QVERIFY(!RasterTestComparison::compareAreas(image, pdfPage, { area }, 1.0).isEmpty());
    area.paper = { 1.0, 1.0, 1.0 };
    RasterTestImage wrongImage = image;
    wrongImage.values[(18 * 20 + 2) * 3] = std::numeric_limits<float>::quiet_NaN();
    QVERIFY(!RasterTestComparison::compareAreas(wrongImage, pdfPage, { area }, 1.0).isEmpty());
    QVERIFY(!RasterTestComparison::compareAreas(RasterTestImage(), pdfPage, { area }, 1.0).isEmpty());

    // The result of a page group: the tolerance of the color grows with 1 / alpha, that of the alpha does not
    RasterTestImage groupImage;
    groupImage.kind = RasterTestImage::Kind::PageGroup;
    groupImage.width = 20;
    groupImage.height = 20;
    groupImage.channels = { "Gray", "Alpha" };
    for (int i = 0; i < 400; ++i)
    {
        groupImage.values.push_back(0.5f);
        groupImage.values.push_back(0.1f);
    }
    RasterReferenceCompositor::Result expected;
    expected.process = { 0.55 };
    expected.alpha = 0.1;
    area.pageGroup = expected;
    QCOMPARE(RasterTestComparison::compareAreas(groupImage, pdfPage, { area }, 0.01), QString());
    area.pageGroup->process = { 0.65 };
    QVERIFY(!RasterTestComparison::compareAreas(groupImage, pdfPage, { area }, 0.01).isEmpty());
    area.pageGroup->process = { 0.5 };
    area.pageGroup->alpha = 0.12;
    QVERIFY(!RasterTestComparison::compareAreas(groupImage, pdfPage, { area }, 0.01).isEmpty());

    // The result of a page group is in floats: the value 0.6 rounded to 8 bits of a color 0.6 + 0.4 / 255 is an error, on the
    // paper it is not
    QCOMPARE(RasterTestComparison::getTolerance(RasterTestImage::Kind::PageGroup), RasterTestComparison::TOLERANCE_PAGE_GROUP);
    QCOMPARE(RasterTestComparison::getTolerance(RasterTestImage::Kind::Paper), RasterTestComparison::TOLERANCE_8_BIT);
    for (int i = 0; i < 400; ++i)
    {
        groupImage.values[size_t(2 * i)] = 0.6f;
        groupImage.values[size_t(2 * i + 1)] = 1.0f;
    }
    area.pageGroup->process = { 0.6 + 0.4 / 255.0 };
    area.pageGroup->alpha = 1.0;
    QVERIFY(!RasterTestComparison::compareAreas(groupImage, pdfPage, { area }, RasterTestComparison::TOLERANCE_PAGE_GROUP).isEmpty());
    QCOMPARE(RasterTestComparison::compareAreas(groupImage, pdfPage, { area }, RasterTestComparison::TOLERANCE_8_BIT), QString());

    // An ill-conditioned area is not compared, but a page without another one is an error
    RasterTestArea exactArea = area;
    exactArea.pageGroup->process = { 0.6 };
    area.isIllConditioned = true;
    QCOMPARE(RasterTestComparison::compareAreas(groupImage, pdfPage, { area, exactArea }, RasterTestComparison::TOLERANCE_PAGE_GROUP), QString());
    QVERIFY(!RasterTestComparison::compareAreas(groupImage, pdfPage, { area }, RasterTestComparison::TOLERANCE_PAGE_GROUP).isEmpty());

    // Whole pictures
    RasterTestImage whiteImage = image;
    whiteImage.values.assign(whiteImage.values.size(), 1.0f);
    QCOMPARE(RasterTestComparison::compareImages(image, image, pdfPage, { }, 0.0), QString());
    QVERIFY(RasterTestComparison::compareImages(image, whiteImage, pdfPage, { }, 0.1).startsWith("1 pixels differ"));
    QCOMPARE(RasterTestComparison::compareImages(image, whiteImage, pdfPage, { QRectF(100, 0, 100, 200) }, 0.1), QString());
}

void RasterReferenceTest::sceneAreas()
{
    // Red [20 20 120 120] and over it blue with the alpha 0.5 [80 80 180 180]; edges 0, 20, 80, 120, 180, 200
    RasterSceneState half;
    half.fillAlpha = 0.5;
    RasterScene scene;
    scene.pageSpace = RasterColorSpace::rgb();
    scene.children = { RasterSceneNode::fill(QRectF(20, 20, 100, 100), Color::rgb(1.0, 0.0, 0.0)), RasterSceneNode::fill(QRectF(80, 80, 100, 100), Color::rgb(0.0, 0.0, 1.0), half) };
    const std::vector<RasterTestArea> areas = scene.getAreas();
    QCOMPARE(areas.size(), size_t(25));

    const auto getArea = [&areas](double x, double y) { return *std::find_if(areas.cbegin(), areas.cend(), [x, y](const RasterTestArea& area) { return area.rect.contains(x, y); }); };
    COMPARE_VALUES(*getArea(10, 10).paper, { 1.0, 1.0, 1.0 });
    COMPARE_VALUES(*getArea(50, 50).paper, { 1.0, 0.0, 0.0 });
    COMPARE_VALUES(*getArea(100, 100).paper, { 0.5, 0.0, 0.5 });
    COMPARE_VALUES(*getArea(150, 150).paper, { 0.5, 0.5, 1.0 });
    QCOMPARE(getArea(150, 150).pageGroup->alpha, 0.5);
    QCOMPARE(getArea(150, 150).rect, QRectF(120, 120, 60, 60));

    // The rectangles of a pattern are repeated: the cell 40 x 40 with a square 16 x 16 in the middle
    scene.children = { RasterSceneNode::tilingPattern(QRectF(40, 40, 80, 80), QRectF(0, 0, 40, 40), { RasterSceneNode::fill(QRectF(12, 12, 16, 16), Color::rgb(1.0, 0.0, 0.0)) }) };
    // The edges in both directions: 0, 40, 52, 68, 80, 92, 108, 120, 200
    int redAreas = 0;
    const std::vector<RasterTestArea> patternAreas = scene.getAreas();
    QCOMPARE(patternAreas.size(), size_t(64));
    for (const RasterTestArea& area : patternAreas)
    {
        if (area.pageGroup->alpha == 1.0)
        {
            QCOMPARE(area.rect.size(), QSizeF(16, 16));
            ++redAreas;
        }
    }
    QCOMPARE(redAreas, 4);

    // Edges too close to each other are refused, so no area is left out silently
    scene.children = { RasterSceneNode::fill(QRectF(20, 20, 2, 100), Color::rgb(1.0, 0.0, 0.0)) };
    QVERIFY_THROWS_EXCEPTION(std::logic_error, scene.getAreas());

    // The same seed gives the same scene, another one a different scene
    const RasterSceneOptions options = RasterSceneOptions::complete(RasterColorSpace::cmyk(), 2);
    QCOMPARE(RasterSceneGenerator(17, options).create().toString(), RasterSceneGenerator(17, options).create().toString());
    QVERIFY(RasterSceneGenerator(17, options).create().toString() != RasterSceneGenerator(18, options).create().toString());
}

void RasterReferenceTest::sceneMatrices()
{
    using Node = RasterSceneNode;
    const Color red = Color::rgb(1.0, 0.0, 0.0);
    const Color blue = Color::rgb(0.0, 0.0, 1.0);

    // The bounding rectangle of the areas with this color on the paper
    const auto getBounds = [](const RasterScene& scene, const RasterColorValues& color)
    {
        QRectF bounds;
        for (const RasterTestArea& area : scene.getAreas())
        {
            if (Helper::isNear(*area.paper, color))
            {
                bounds = bounds.united(area.rect);
            }
        }
        return bounds;
    };
    RasterScene scene;
    scene.pageSpace = RasterColorSpace::rgb();

    // The rectangle [10 20 40 60] cut by the box [16 0 100 48] to [16 20 40 48] and mapped by x' = 200 - y, y' = x
    // (a quarter of a turn): [152 16 180 40]. The same for a form and for a group.
    const QTransform turned(0.0, 1.0, -1.0, 0.0, 200.0, 0.0);
    const Node rectangle = Node::fill(QRectF(10, 20, 30, 40), red);
    for (const Node& node : { Node::form({ rectangle }), Node::group(true, false, { rectangle }) })
    {
        scene.children = { node.with(turned, QRectF(16, 0, 84, 48)) };
        QCOMPARE(getBounds(scene, { 1.0, 0.0, 0.0 }), QRectF(152, 16, 28, 24));
    }

    // Both matrices: x'' = 2 (x + 8) + 20
    scene.children = { Node::form({ Node::form({ rectangle }).with(QTransform::fromTranslate(8, 0)) }).with(QTransform(2.0, 0.0, 0.0, 2.0, 20.0, 0.0)) };
    QCOMPARE(getBounds(scene, { 1.0, 0.0, 0.0 }), QRectF(56, 40, 60, 80));

    // A mask with a box: inside the luminosity 1, outside that of /BC, 0.5
    auto mask = std::make_shared<RasterSceneMask>();
    mask->group = Node::group(true, false, { Node::fill(QRectF(0, 0, 200, 200), Color::gray(1.0)) }, RasterSceneState(), RasterColorSpace::gray()).with(QTransform::fromTranslate(20, 0), QRectF(20, 40, 60, 80));
    mask->backdrop = { 0.5 };
    RasterSceneState masked;
    masked.softMask = mask;
    scene.children = { Node::fill(QRectF(0, 0, 200, 200), red, masked) };
    QCOMPARE(getBounds(scene, { 1.0, 0.0, 0.0 }), QRectF(40, 40, 60, 80));
    QCOMPARE(getBounds(scene, { 1.0, 0.5, 0.5 }), QRectF(0, 0, 200, 200));

    // The cells [0 0 24 24] with the steps 40 and 32, moved by (10, 6): in the object [0 0 100 40] the columns 10 - 34,
    // 50 - 74, 90 - 100 and the rows 6 - 30, 38 - 40 (too narrow for an area of a scene, so the object ends at 36). The
    // signs of the steps have no influence, and the /BBox cuts the content that is larger than the cell.
    for (double sign : { 1.0, -1.0 })
    {
        Node pattern = Node::tilingPattern(QRectF(0, 0, 100, 36), QRectF(0, 0, 24, 24), { Node::fill(QRectF(0, 0, 28, 24), red) }).with(QTransform::fromTranslate(10, 6));
        pattern.step = QSizeF(sign * 40.0, sign * 32.0);
        scene.children = { pattern };
        double redSize = 0.0;
        for (const RasterTestArea& area : scene.getAreas())
        {
            redSize += area.pageGroup->alpha * area.rect.width() * area.rect.height();
        }
        QCOMPARE(redSize, (24.0 + 24.0 + 10.0) * 24.0);
        QCOMPARE(getBounds(scene, { 1.0, 0.0, 0.0 }), QRectF(10, 6, 90, 24));
    }

    // A pattern as the paint of a stroke of the width 20: only its frame, [30 30 170 170] without [50 50 150 150]
    Node stroke = Node::shadingPattern(QRectF(40, 40, 120, 120), QRectF(0, 0, 100, 200), red, blue);
    stroke.paint = Node::Paint::Stroke;
    stroke.lineWidth = 20.0;
    scene.children = { stroke };
    QCOMPARE(getBounds(scene, { 1.0, 0.0, 0.0 }), QRectF(30, 30, 70, 140));
    QCOMPARE(getBounds(scene, { 0.0, 0.0, 1.0 }), QRectF(100, 30, 70, 140));
    QCOMPARE(getBounds(scene, { 1.0, 1.0, 1.0 }), QRectF(0, 0, 200, 200));

    // The column 1 of a stencil is not painted
    scene.children = { Node::stencil(QRectF(20, 20, 160, 100), { 1.0, 0.0 }, blue) };
    QCOMPARE(getBounds(scene, { 0.0, 0.0, 1.0 }), QRectF(20, 20, 80, 100));

    // Overlapping cells have no defined order, so a scene refuses them
    Node overlapping = Node::tilingPattern(QRectF(0, 0, 100, 40), QRectF(0, 0, 24, 24), { Node::fill(QRectF(0, 0, 24, 24), red) });
    overlapping.step = QSizeF(16.0, 24.0);
    scene.children = { overlapping };
    QVERIFY_THROWS_EXCEPTION(std::invalid_argument, scene.getAreas());
}

void RasterReferenceTest::writtenStates()
{
    // The parameters of a scene get to the page: the dictionaries are read back
    RasterSceneState state;
    state.blendMode = Mode::Multiply;
    state.fillAlpha = 0.25;
    state.strokeAlpha = 0.75;
    state.isAlphaShape = true;
    state.isFillOverprint = true;
    state.isStrokeOverprint = false;
    state.overprintMode = 1;
    auto mask = std::make_shared<RasterSceneMask>();
    mask->group = RasterSceneNode::group(false, true, { RasterSceneNode::fill(QRectF(0, 0, 100, 100), Color::gray(1.0)) }, RasterSceneState(), RasterColorSpace::gray())
        .with(QTransform::fromTranslate(8, 16), QRectF(0, 0, 40, 80));
    mask->backdrop = { 0.625 };
    mask->transfer = std::make_pair(1.0, 0.25);
    state.softMask = mask;
    RasterScene scene;
    scene.pageSpace = RasterColorSpace::cmyk();
    scene.isPageKnockout = true;
    scene.children = { RasterSceneNode::group(true, false, { RasterSceneNode::fill(QRectF(0, 0, 100, 100), Color::gray(0.0)) }, state, RasterColorSpace::rgb()) };

    // Finds the only dictionary of a resource category that satisfies the condition
    using Condition = std::function<bool(const pdf::PDFDictionary&)>;
    const auto find = [](const pdf::PDFDocument& document, const char* category, const Condition& condition) -> const pdf::PDFDictionary*
    {
        const pdf::PDFDictionary* resources = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources());
        const pdf::PDFDictionary* entries = document.getDictionaryFromObject(resources->get(category));
        const pdf::PDFDictionary* result = nullptr;
        for (size_t i = 0; entries && i < entries->getCount(); ++i)
        {
            const pdf::PDFDictionary* dictionary = document.getDictionaryFromObject(entries->getValue(i));
            if (dictionary && condition(*dictionary))
            {
                if (result)
                {
                    return nullptr;
                }
                result = dictionary;
            }
        }
        return result;
    };
    const auto isMultiply = [](const pdf::PDFDictionary& dictionary) { return dictionary.get("BM").isName() && dictionary.get("BM").getString() == "Multiply"; };
    const auto checkGroup = [](const pdf::PDFDocument& document, const pdf::PDFDictionary* form, bool isIsolated, bool isKnockout, const QByteArray& space)
    {
        const pdf::PDFDictionary* group = document.getDictionaryFromObject(form->get("Group"));
        return group && group->get("I") == pdf::PDFObject::createBool(isIsolated) && group->get("K") == pdf::PDFObject::createBool(isKnockout) && document.getObject(group->get("CS")).getString() == space;
    };

    const pdf::PDFDocument document = scene.createPage();
    const pdf::PDFDocumentDataLoaderDecorator loader(&document);
    const pdf::PDFDictionary* written = find(document, "ExtGState", isMultiply);
    QVERIFY(written);
    QCOMPARE(loader.readNumberFromDictionary(written, "ca", 0.0), 0.25);
    QCOMPARE(loader.readNumberFromDictionary(written, "CA", 0.0), 0.75);
    QCOMPARE(loader.readBooleanFromDictionary(written, "AIS", false), true);
    QCOMPARE(loader.readBooleanFromDictionary(written, "op", false), true);
    QCOMPARE(loader.readBooleanFromDictionary(written, "OP", true), false);
    QCOMPARE(loader.readIntegerFromDictionary(written, "OPM", 0), pdf::PDFInteger(1));
    const pdf::PDFDictionary* softMask = document.getDictionaryFromObject(written->get("SMask"));
    QVERIFY(softMask);
    QCOMPARE(softMask->get("S").getString(), QByteArray("Luminosity"));
    QVERIFY(loader.readNumberArrayFromDictionary(softMask, "BC") == std::vector<double>({ 0.625 }));
    const pdf::PDFDictionary* transfer = document.getDictionaryFromObject(softMask->get("TR"));
    QVERIFY(transfer);
    QVERIFY(loader.readNumberArrayFromDictionary(transfer, "C0") == std::vector<double>({ 1.0 }) && loader.readNumberArrayFromDictionary(transfer, "C1") == std::vector<double>({ 0.25 }));

    // The group of the mask and the group of the scene
    const pdf::PDFDictionary* maskForm = document.getDictionaryFromObject(softMask->get("G"));
    QVERIFY(maskForm && checkGroup(document, maskForm, false, true, "DeviceGray"));
    QVERIFY(loader.readNumberArrayFromDictionary(maskForm, "BBox") == std::vector<double>({ 0.0, 0.0, 40.0, 80.0 }));
    QVERIFY(loader.readNumberArrayFromDictionary(maskForm, "Matrix") == std::vector<double>({ 1.0, 0.0, 0.0, 1.0, 8.0, 16.0 }));
    QVERIFY(find(document, "XObject", [&](const pdf::PDFDictionary& form) { return checkGroup(document, &form, true, false, "DeviceRGB"); }));
    const pdf::PDFDictionary* pageGroup = document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getTransparencyGroup(&document.getStorage()));
    QVERIFY(pageGroup && pageGroup->get("K") == pdf::PDFObject::createBool(true));

    // The omitted initial values (11.6.6): on the page nothing is written, in a group only the blend mode, the alpha
    // constants and the soft mask are initial, the others are inherited from Do and have to be there
    RasterScene omitted;
    omitted.isInitialStateOmitted = true;
    omitted.children = { RasterSceneNode::fill(QRectF(0, 0, 100, 100), Color::gray(0.0)), RasterSceneNode::group(true, false, { RasterSceneNode::fill(QRectF(0, 0, 100, 100), Color::gray(0.0)) }) };
    const pdf::PDFDocument omittedDocument = omitted.createPage();
    written = find(omittedDocument, "ExtGState", [](const pdf::PDFDictionary&) { return true; });
    QVERIFY(written);
    for (const char* key : { "AIS", "op", "OP", "OPM", "TK" })
    {
        QVERIFY2(written->hasKey(key), key);
    }
    for (const char* key : { "BM", "ca", "CA", "SMask" })
    {
        QVERIFY2(!written->hasKey(key), key);
    }

    // A form inherits everything, so its content sets everything
    omitted.children = { RasterSceneNode::form({ RasterSceneNode::fill(QRectF(0, 0, 100, 100), Color::gray(0.0)) }) };
    const pdf::PDFDocument formDocument = omitted.createPage();
    written = find(formDocument, "ExtGState", [](const pdf::PDFDictionary&) { return true; });
    QVERIFY(written);
    for (const char* key : { "BM", "ca", "CA", "SMask", "AIS", "op", "OP", "OPM", "TK" })
    {
        QVERIFY2(written->hasKey(key), key);
    }

    // The page of defect 27 is written by hand: one state has the mask together with all the other parameters
    const pdf::PDFDocument defect = RasterTestCatalog::getCase("defect-27-mask-with-blend-mode").createDocument();
    written = find(defect, "ExtGState", isMultiply);
    QVERIFY(written);
    for (const char* key : { "SMask", "ca", "AIS", "op" })
    {
        QVERIFY2(written->hasKey(key), key);
    }
}

void RasterReferenceTest::randomScenesParse()
{
    // The random pages with everything are read without an error and have finite expected values. They have to contain
    // every kind of an object, else the generator lost something.
    const std::vector<RasterSceneOptions>& sets = RasterSceneOptions::getRandomSets();
    QString descriptions;
    size_t areaCount = 0;
    size_t illConditionedCount = 0;
    int imagesWithColumns = 0;
    int stencilsWithColumns = 0;
    const std::function<void(const std::vector<RasterSceneNode>&)> countColumns = [&](const std::vector<RasterSceneNode>& nodes)
    {
        for (const RasterSceneNode& node : nodes)
        {
            imagesWithColumns += node.type == RasterSceneNode::Type::Image && node.colors.size() > 1 ? 1 : 0;
            stencilsWithColumns += node.type == RasterSceneNode::Type::Stencil && node.imageMask.size() > 1 ? 1 : 0;
            countColumns(node.children);
        }
    };
    const int count = RasterRandomPages::getCount(200);
    const quint64 seed = RasterRandomPages::getFirstSeed(1000);
    for (int i = 0; i < count; ++i)
    {
        const RasterScene scene = RasterSceneGenerator(seed + quint64(i), sets[size_t(i) % sets.size()]).create();
        countColumns(scene.children);
        const QString description = scene.toString();
        descriptions += description;
        const QStringList errors = RasterTestComparison::getPageErrors(scene.createPage(), 0);
        QVERIFY2(errors.isEmpty(), qPrintable(QString("Seed %1: %2\n%3").arg(seed + quint64(i)).arg(errors.join("; "), description)));
        for (const RasterTestArea& area : scene.getAreas())
        {
            ++areaCount;
            illConditionedCount += area.isIllConditioned ? 1 : 0;
            for (double value : *area.paper)
            {
                QVERIFY2(value >= -1e-9 && value <= 1.0 + 1e-9, qPrintable(QString("Seed %1, [%2 %3], value %4, alpha %5, process %6\n%7").arg(seed + quint64(i)).arg(area.rect.left()).arg(area.rect.top()).arg(value, 0, 'g', 15)
                                                                                                                           .arg(area.pageGroup->alpha).arg(QString::fromLatin1(Helper::toText(area.pageGroup->process)), description)));
            }
            QCOMPARE(area.pageGroup->spots.size(), scene.getInks().size());
        }
    }

    for (const char* text : { "Fill ", "Stroke ", "FillStroke ", "Text ", "Shading ", "ShadingPattern ", "TilingPattern ", "Image ", "Form", "Group ", "SMask Alpha", "SMask Luminosity", "BC=", "TR=", "clip=", "AIS", "op=1", "OPM=1",
                              "Orange=", "Cyan=", "I=1 K=0", "I=0 K=1", "I=0 K=0", "I=1 K=1", "Page K=1", "Luminosity", "ColorBurn", "TK=0", "mask=", "Stencil ", "matrix=", "box=", "step=", "paint=stroke",
                              "paint=text", "coarse", "I=1 K=0 CS=Gray", "I=1 K=0 CS=CMYK", "I=0 K=0 CS=", "K=0 CS=CMYK ", "All=", "None=",
                              "CS=RGB:rgb", "CS=CMYK:cmyk", "initial values omitted" })
    {
        QVERIFY2(count < 200 || descriptions.contains(text), text);
    }
    QVERIFY(count < 200 || (imagesWithColumns > 10 && stencilsWithColumns > 10));

    // Nearly everything can be compared
    qInfo("%d random pages: %d areas, %d of them ill-conditioned", count, int(areaCount), int(illConditionedCount));
    QVERIFY(illConditionedCount * 100 <= areaCount);
}

void RasterReferenceTest::randomSimplePages()
{
    // The description and the page agree: what the normal view can draw - opaque objects, clips, constant alphas of
    // fills, images, forms - has the expected colors in all its three ways of drawing
    const RasterTestDrawer::Drawers drawers = RasterTestDrawer::createNormalDrawers();
    const auto check = [&drawers](const RasterScene& scene)
    {
        for (const auto& drawer : drawers)
        {
            const QString difference = RasterRandomPages::checkScene(scene, *drawer, 2.5 / 255.0);
            if (!difference.isEmpty())
            {
                return difference;
            }
        }
        return QString();
    };
    const QString failure = RasterRandomPages::run(RasterRandomPages::getFirstSeed(5000), RasterRandomPages::getCount(80), RasterSceneOptions::simple(), check);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterReferenceTest::reduction()
{
    // A made-up failure: a text object under a group with Multiply. The smallest scene has these two objects.
    std::function<bool(const std::vector<RasterSceneNode>&, bool)> contains = [&contains](const std::vector<RasterSceneNode>& nodes, bool isInside)
    {
        return std::any_of(nodes.cbegin(), nodes.cend(), [&](const RasterSceneNode& node)
        {
            const bool isMultiplyGroup = node.type == RasterSceneNode::Type::Group && node.state.blendMode == Mode::Multiply;
            return (isInside && node.type == RasterSceneNode::Type::Text) || contains(node.children, isInside || isMultiplyGroup);
        });
    };
    int checked = 0;
    for (quint64 seed = 0; checked < 5 && seed < 100000; ++seed)
    {
        const RasterScene scene = RasterSceneGenerator(seed, RasterSceneOptions::complete(RasterColorSpace::cmyk(), 2)).create();
        if (!contains(scene.children, false) || scene.getNodeCount() < 5)
        {
            continue;
        }
        ++checked;
        const RasterScene reduced = RasterSceneReducer::reduce(scene, [&contains](const RasterScene& candidate) { return contains(candidate.children, false); });
        QVERIFY2(contains(reduced.children, false), qPrintable(reduced.toString()));
        QVERIFY2(reduced.getNodeCount() == 2, qPrintable(reduced.toString()));
        const RasterSceneNode& group = reduced.children.front();
        const RasterSceneNode& text = group.children.front();
        QVERIFY2(!group.state.softMask && !text.state.softMask && text.state.blendMode == Mode::Normal && text.state.fillAlpha == 1.0 && text.state.clips.empty() && text.rects.size() == 1, qPrintable(reduced.toString()));
    }
    QCOMPARE(checked, 5);

    // The message of a failed run: the seed, the reason and the content of the reduced page
    const QString message = RasterRandomPages::run(1, 50, RasterSceneOptions::simple(), [](const RasterScene& scene) { return scene.toString().contains(" Stroke ") ? QString("the reason") : QString(); });
    QVERIFY2(message.contains("Seed ") && message.contains("to 1 objects") && message.contains("the reason") && message.contains(" re S"), qPrintable(message));
    QCOMPARE(RasterRandomPages::run(1, 5, RasterSceneOptions::simple(), [](const RasterScene&) { return QString(); }), QString());

    // A scene drawn by a way that gives an empty page: right for an empty scene, but not with a rendering error, and wrong
    // for an object. The sets of the random pages report the failure of the first page.
    class EmptyDrawer : public RasterTestDrawer
    {
    public:
        virtual QString getName() const override { return "Empty"; }
        virtual RasterTestImage::Kind getKind() const override { return RasterTestImage::Kind::Paper; }
        virtual RasterTestImage draw(const pdf::PDFDocument&, pdf::PDFInteger, const RasterTestDrawOptions& options) const override
        {
            RasterTestImage image;
            image.width = options.size.width();
            image.height = options.size.height();
            image.channels = RasterTestImage::getProcessChannels(RasterColorSpace::Model::RGB);
            image.values.assign(size_t(image.width) * size_t(image.height) * 3, 1.0f);
            image.errors = errors;
            return image;
        }
        QStringList errors;
    };
    EmptyDrawer drawer;
    RasterScene scene;
    QCOMPARE(RasterRandomPages::checkScene(scene, drawer, 0.001), QString());
    drawer.errors = { "a part is missing" };
    QVERIFY(RasterRandomPages::checkScene(scene, drawer, 0.001).contains("a part is missing"));
    drawer.errors.clear();
    scene.children = { RasterSceneNode::fill(QRectF(20, 20, 100, 100), Color::rgb(1.0, 0.0, 0.0)) };
    QVERIFY(RasterRandomPages::checkScene(scene, drawer, 0.001).contains("Empty: "));
    QVERIFY(RasterRandomPages::runSets(1, 2, drawer, 0.001).contains("Seed 1"));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Catalog
// ---------------------------------------------------------------------------------------------------------------------

void RasterReferenceTest::catalogTopics()
{
    QStringList topics;
    QSet<QByteArray> names;
    for (const RasterTestCase& testCase : RasterTestCatalog::getCases())
    {
        QVERIFY2(!names.contains(testCase.name), testCase.name.constData());
        names.insert(testCase.name);
        QVERIFY2(!testCase.topics.isEmpty() && !testCase.clauses.isEmpty() && !testCase.wrongRenderer.isEmpty(), testCase.name.constData());

        // The areas of the catalog are chosen, so all of them are compared; the group has a larger tolerance only for a reason
        QVERIFY2(std::none_of(testCase.areas.cbegin(), testCase.areas.cend(), [](const RasterTestArea& area) { return area.isIllConditioned; }), testCase.name.constData());
        const bool isGradient = testCase.topics.contains("model Mesh shading") || testCase.topics.contains("model Shading pattern");
        const bool isConverted = testCase.options.colorManagement == RasterTestDrawOptions::ColorManagement::LittleCms;
        QVERIFY2(testCase.groupTolerance == RasterTestComparison::TOLERANCE_PAGE_GROUP || isGradient || isConverted || testCase.topics.contains("model Partial coverage"), testCase.name.constData());
        topics += testCase.topics;
    }

    const QStringList requiredTopics = RasterTestCatalog::getRequiredTopics();
    for (const QString& topic : requiredTopics)
    {
        QVERIFY2(topics.contains(topic), qPrintable("There is no case for " + topic));
    }
    for (const QString& topic : topics)
    {
        QVERIFY2(requiredTopics.contains(topic), qPrintable("Unknown topic " + topic));
    }
    QCOMPARE(RasterTestCatalog::getPairs().size(), size_t(10));
}

void RasterReferenceTest::catalogPages_data()
{
    QTest::addColumn<QByteArray>("name");
    for (const RasterTestCase& testCase : RasterTestCatalog::getCases())
    {
        QTest::newRow(testCase.name.constData()) << testCase.name;
    }
}

void RasterReferenceTest::catalogPages()
{
    // The consistency of a case: the page is read without an error, every area has pixels and a complete finite value,
    // and there is something to see. Nothing is said about the drawing of the page.
    QFETCH(QByteArray, name);
    const RasterTestCase& testCase = RasterTestCatalog::getCase(name);
    const pdf::PDFDocument document = testCase.createDocument();
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    const QStringList errors = RasterTestComparison::getPageErrors(document, 0);
    QVERIFY2(errors.isEmpty() || testCase.isErrorAllowed, qPrintable(errors.join("; ")));

    // A picture made of the expected values passes, so the areas are inside of the page and do not contradict each other
    for (const RasterTestImage::Kind kind : { RasterTestImage::Kind::Paper, RasterTestImage::Kind::PageGroup })
    {
        RasterTestImage image;
        image.kind = kind;
        image.width = testCase.options.size.width();
        image.height = testCase.options.size.height();
        image.channels = kind == RasterTestImage::Kind::Paper ? RasterTestImage::getProcessChannels(RasterColorSpace::Model::RGB) : RasterTestImage::getProcessChannels(testCase.options.pageSpace.model);
        if (kind == RasterTestImage::Kind::PageGroup)
        {
            for (const QByteArray& ink : testCase.options.spotInks)
            {
                image.channels << ink;
            }
            image.channels << "Alpha";
        }
        image.values.assign(size_t(image.width) * size_t(image.height) * size_t(image.channels.size()), std::numeric_limits<float>::quiet_NaN());
        for (const RasterTestArea& area : testCase.areas)
        {
            RasterColorValues values = kind == RasterTestImage::Kind::Paper ? area.paper.value_or(RasterColorValues()) : area.pageGroup.value_or(RasterReferenceCompositor::Result()).process;
            if (kind == RasterTestImage::Kind::PageGroup)
            {
                QVERIFY(area.pageGroup.has_value());
                values.insert(values.end(), area.pageGroup->spots.cbegin(), area.pageGroup->spots.cend());
                values.push_back(area.pageGroup->alpha);
            }
            QCOMPARE(qsizetype(values.size()), image.channels.size());
            for (double value : values)
            {
                QVERIFY(value >= -1e-9 && value <= 1.0 + 1e-9);
            }

            // The page has 200 x 200 units
            const double scale = image.width / 200.0;
            for (int y = std::max(0, int(std::floor((200.0 - area.rect.bottom()) * scale))); y < std::min(image.height, int(std::ceil((200.0 - area.rect.top()) * scale))); ++y)
            {
                for (int x = std::max(0, int(std::floor(area.rect.left() * scale))); x < std::min(image.width, int(std::ceil(area.rect.right() * scale))); ++x)
                {
                    for (size_t i = 0; i < values.size(); ++i)
                    {
                        image.values[(size_t(y) * size_t(image.width) + size_t(x)) * values.size() + i] = float(values[i]);
                    }
                }
            }
        }
        const QString difference = RasterTestComparison::compareAreas(image, document.getCatalog()->getPage(0), testCase.areas, 1e-6);
        QVERIFY2(difference.isEmpty(), qPrintable(difference));
    }
}

void RasterReferenceTest::catalogNormalView_data()
{
    QTest::addColumn<QByteArray>("name");
    int count = 0;
    for (const RasterTestCase& testCase : RasterTestCatalog::getCases())
    {
        if (testCase.isDrawnByNormalView)
        {
            QTest::newRow(testCase.name.constData()) << testCase.name;
            ++count;
        }
    }
    qInfo("The normal view has to draw %d of the %d cases of the catalog. The others are only read here, no renderer draws them yet.", count, int(RasterTestCatalog::getCases().size()));
}

void RasterReferenceTest::catalogNormalView()
{
    QFETCH(QByteArray, name);
    for (const auto& drawer : RasterTestDrawer::createNormalDrawers())
    {
        const QString difference = RasterTestCatalog::getCase(name).check(*drawer);
        QVERIFY2(difference.isEmpty(), qPrintable(difference));
    }
}

void RasterReferenceTest::equalPages_data()
{
    QTest::addColumn<int>("index");
    for (size_t i = 0; i < RasterTestCatalog::getPairs().size(); ++i)
    {
        QTest::newRow(RasterTestCatalog::getPairs()[i].name.constData()) << int(i);
    }

    if (qEnvironmentVariableIntValue("PDF4QT_RASTER_DRAW_CATALOG") != 0)
    {
        for (const auto& drawer : RasterTestDrawer::createNormalDrawers())
        {
            for (const RasterTestCase& testCase : RasterTestCatalog::getCases())
            {
                const QString difference = testCase.check(*drawer);
                qInfo("%s: %s: %s", qPrintable(drawer->getName()), testCase.name.constData(), difference.isEmpty() ? "correct" : qPrintable(difference));
            }
        }
    }
}

void RasterReferenceTest::equalPages()
{
    QFETCH(int, index);
    const RasterTestPair& pair = RasterTestCatalog::getPairs()[size_t(index)];
    for (const pdf::PDFDocument& document : { pair.createFirst(), pair.createSecond() })
    {
        const QStringList errors = RasterTestComparison::getPageErrors(document, 0);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join("; ")));
    }

    for (const auto& drawer : RasterTestDrawer::createNormalDrawers())
    {
        const QString difference = pair.check(*drawer);
        if (pair.isDrawnByNormalView)
        {
            QVERIFY2(difference.isEmpty(), qPrintable(difference));
        }
        else
        {
            qInfo("%s: %s: %s, not checked yet", pair.name.constData(), qPrintable(drawer->getName()), difference.isEmpty() ? "equal" : "different");
        }
    }
}

QTEST_MAIN(RasterReferenceTest)

#include "tst_rasterreferencetest.moc"
