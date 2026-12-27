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


#include "rastertestcatalog.h"

#include "pdfcatalog.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace pdftest
{

using Color = RasterSourceColor;
using Element = RasterReferenceElement;
using ElementState = RasterReferenceState;
using Mode = RasterBlendMode;
using Node = RasterSceneNode;
using State = RasterSceneState;

/// The cases, one function for each or for a group of similar ones: static members only
class RasterTestCaseFactory
{
public:
    RasterTestCaseFactory() = delete;

    using Cases = std::vector<RasterTestCase>;
    using Nodes = std::vector<Node>;
    using CreateDocument = std::function<pdf::PDFDocument()>;

    // -----------------------------------------------------------------------------------------------------------------
    //  Helpers
    // -----------------------------------------------------------------------------------------------------------------

    static constexpr double S = RasterScene::PAGE_SIZE;

    static const Color& red() { static const Color color = Color::rgb(1.0, 0.0, 0.0); return color; }
    static const Color& green() { static const Color color = Color::rgb(0.0, 1.0, 0.0); return color; }
    static const Color& blue() { static const Color color = Color::rgb(0.0, 0.0, 1.0); return color; }
    static const Color& black() { static const Color color = Color::rgb(0.0, 0.0, 0.0); return color; }

    static State withAlpha(double fillAlpha, double strokeAlpha = 1.0)
    {
        State state;
        state.fillAlpha = fillAlpha;
        state.strokeAlpha = strokeAlpha;
        return state;
    }

    static State withMode(Mode mode, double fillAlpha = 1.0)
    {
        State state = withAlpha(fillAlpha);
        state.blendMode = mode;
        return state;
    }

    static State withOverprint(int overprintMode, Mode mode = Mode::Normal, double alpha = 1.0)
    {
        State state = withMode(mode, alpha);
        state.strokeAlpha = alpha;
        state.isFillOverprint = true;
        state.isStrokeOverprint = true;
        state.overprintMode = overprintMode;
        return state;
    }

    static std::shared_ptr<const RasterSceneMask> createMask(RasterReferenceMask::Type type, Nodes children, RasterColorSpace space = RasterColorSpace::gray(),
                                                             RasterColorValues backdrop = { }, std::optional<std::pair<double, double>> transfer = std::nullopt,
                                                             bool isIsolated = true, bool isKnockout = false)
    {
        auto mask = std::make_shared<RasterSceneMask>();
        mask->type = type;
        mask->group = Node::group(isIsolated, isKnockout, std::move(children), State(), std::move(space));
        mask->backdrop = std::move(backdrop);
        mask->transfer = std::move(transfer);
        return mask;
    }

    static RasterScene createScene(RasterColorSpace space, Nodes children)
    {
        RasterScene scene;
        scene.pageSpace = std::move(space);
        scene.children = std::move(children);
        return scene;
    }

    static RasterScene createRgbScene(Nodes children) { return createScene(RasterColorSpace::rgb(), std::move(children)); }
    static RasterScene createCmykScene(Nodes children) { return createScene(RasterColorSpace::cmyk(), std::move(children)); }

    /// A page with a content of its own, whose picture is the scene
    static RasterTestCase createCase(QByteArray name, QStringList topics, QString clauses, CreateDocument createDocument, const RasterScene& scene)
    {
        RasterTestCase result;
        result.name = std::move(name);
        result.topics = std::move(topics);
        result.clauses = std::move(clauses);
        result.createDocument = std::move(createDocument);
        result.areas = scene.getAreas();
        result.options.spotInks = scene.getInks();
        result.options.pageSpace = scene.pageSpace;
        if (!scene.pageSpace.isDevice())
        {
            result.options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
        }
        return result;
    }

    static RasterTestCase createCase(QByteArray name, QStringList topics, QString clauses, RasterScene scene)
    {
        return createCase(std::move(name), std::move(topics), std::move(clauses), [scene]() { return scene.createPage(); }, scene);
    }

    /// A page with areas of its own; its group is DeviceRGB without spot inks
    static RasterTestCase createCase(QByteArray name, QStringList topics, QString clauses, CreateDocument createDocument, std::vector<RasterTestArea> areas)
    {
        RasterTestCase result = createCase(std::move(name), std::move(topics), std::move(clauses), std::move(createDocument), createRgbScene({ }));
        result.areas = std::move(areas);
        return result;
    }

    /// An area of a page with the group DeviceRGB
    static RasterTestArea createArea(QRectF rect, const std::vector<Element>& elements, QString description = QString(), double margin = 1.0)
    {
        const RasterReferenceCompositor compositor = createRgbScene({ }).createCompositor({ });
        RasterTestArea area;
        area.rect = rect;
        area.pageGroup = compositor.compositePage(elements);
        area.paper = compositor.compositeOnWhitePaperRgb(*area.pageGroup);
        area.margin = margin;
        area.description = std::move(description);
        return area;
    }

    static RasterTestCase drawnByNormalView(RasterTestCase testCase)
    {
        testCase.isDrawnByNormalView = true;
        return testCase;
    }

    static RasterTestCase withErrorAllowed(RasterTestCase testCase)
    {
        testCase.isErrorAllowed = true;
        return testCase;
    }

    /// A color by LittleCMS: the tables of the profiles and the 8-bit transformations are less exact
    static RasterTestCase withColorManagement(RasterTestCase testCase, double tolerance)
    {
        testCase.options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
        testCase.tolerance = tolerance;
        return testCase;
    }

    /// An image of equal columns, one sample for each unit of the page
    static RasterTestImageData createColumns(int width, int height, int bits, QByteArray colorSpace, const std::vector<std::vector<unsigned int>>& columns, QByteArray entries = QByteArray())
    {
        RasterTestImageData image;
        image.width = width;
        image.height = height;
        image.bitsPerComponent = bits;
        image.colorSpace = std::move(colorSpace);
        image.entries = std::move(entries);
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const std::vector<unsigned int>& samples = columns[size_t(x) * columns.size() / size_t(width)];
                image.samples.insert(image.samples.end(), samples.cbegin(), samples.cend());
            }
        }
        return image;
    }

    /// "q w 0 0 h x y cm <image> Do Q"
    static QByteArray drawImage(const QByteArray& image, const QRectF& rect)
    {
        return "q " + RasterTestPage::concat(QTransform(rect.width(), 0.0, 0.0, rect.height(), rect.left(), rect.top())) + image + " Do Q ";
    }

    /// Runs the function with a new page of the group DeviceRGB and builds its document
    static CreateDocument page(std::function<void(RasterTestPage&)> write, QByteArray group = "/CS /DeviceRGB")
    {
        return [write = std::move(write), group = std::move(group)]()
        {
            RasterTestPage testPage;
            testPage.setGroup(group);
            write(testPage);
            return testPage.build();
        };
    }

    // -----------------------------------------------------------------------------------------------------------------
    //  Defects of the old renderer (chapter 1)
    // -----------------------------------------------------------------------------------------------------------------

    static void addDefects1To9(Cases& cases)
    {
        // 1. The space Pattern of a group is refused, the group has the space of its parent: red with the alpha 0.5
        const RasterScene halfRed = createRgbScene({ Node::group(true, false, { Node::fill(QRectF(40, 40, 120, 120), red(), withAlpha(0.5)) }) });
        cases.push_back(withErrorAllowed(createCase("defect-01-group-space-pattern", { "defect 1", "model Blending space" }, "11.6.6 (Table 145), 11.3.4", page([](RasterTestPage& p)
        {
            const QByteArray state = p.addState("/ca 0.5");
            p.add(p.addGroup(state + " gs 1 0 0 rg 40 40 120 120 re f", true, false, "/Pattern") + " Do");
        }), halfRed)));

        // 2. The intersection of two clips that do not touch is empty
        cases.push_back(drawnByNormalView(createCase("defect-02-disjoint-clips", { "defect 2" }, "8.5.4", page([](RasterTestPage& p)
        {
            p.add("20 20 60 60 re W n 120 120 60 60 re W n 1 0 0 rg 0 0 200 200 re f");
        }), createRgbScene({ }))));

        // 3. The clip of W is valid after the painting operator: the stroke 30 - 170 is whole, the later fill is cut to 40 - 160
        const State clipped = [] { State state; state.clips = { QRectF(40, 40, 120, 120) }; return state; }();
        cases.push_back(createCase("defect-03-clip-and-paint", { "defect 3" }, "8.5.4", page([](RasterTestPage& p)
        {
            p.add("20 w 0 0 1 RG 40 40 120 120 re W S 1 0 0 rg 0 80 200 40 re f");
        }), createRgbScene({ Node::stroke(QRectF(40, 40, 120, 120), 20, blue()), Node::fill(QRectF(0, 80, 200, 40), red(), clipped) })));

        // 4. B: the stroke does not blend with the fill under it, the inner half of the stroke is only blue
        cases.push_back(createCase("defect-04-fill-stroke-alpha", { "defect 4", "model B and text modes 2, 6" }, "11.7.4.4", createRgbScene({
            Node::fill(QRectF(0, 0, 100, 200), Color::rgb(0.2, 0.8, 0.4)),
            Node::fillStroke(QRectF(40, 40, 120, 120), 20, red(), blue(), withAlpha(0.5, 0.5)) })));

        // 5. A soft mask stays where gs put it: q cm ... Q with another mask inside must not move it
        State maskedLeft;
        maskedLeft.softMask = createMask(RasterReferenceMask::Type::Luminosity, { Node::fill(QRectF(0, 0, 100, 200), Color::gray(1.0)) });
        cases.push_back(createCase("defect-05-mask-after-restore", { "defect 5" }, "11.6.5.1, 8.4.2", page([](RasterTestPage& p)
        {
            const QByteArray left = p.addMaskState(p.createSoftMask("Luminosity", p.addGroup("1 g 0 0 100 200 re f", true, false, "/DeviceGray")));
            const QByteArray other = p.addMaskState(p.createSoftMask("Luminosity", p.addGroup("1 g 0 0 20 20 re f", true, false, "/DeviceGray")));
            p.add(left + " gs 1 0 0 1 60 0 cm q 2 0 0 2 0 0 cm " + other + " gs Q 1 0 0 rg -60 0 200 200 re f");
        }), createRgbScene({ Node::fill(QRectF(0, 0, 200, 200), red(), maskedLeft) })));

        // 6. The same mask set again under another matrix is at another place
        State maskedRight;
        maskedRight.softMask = createMask(RasterReferenceMask::Type::Luminosity, { Node::fill(QRectF(100, 0, 100, 200), Color::gray(1.0)) });
        cases.push_back(createCase("defect-06-same-mask-other-matrix", { "defect 6", "model Soft mask" }, "11.6.5.1", page([](RasterTestPage& p)
        {
            const QByteArray left = p.addMaskState(p.createSoftMask("Luminosity", p.addGroup("1 g 0 0 100 200 re f", true, false, "/DeviceGray")));
            p.add(left + " gs 1 0 0 rg 0 0 200 100 re f 1 0 0 1 100 0 cm " + left + " gs 0 0 1 rg -100 100 200 100 re f");
        }), createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), red(), maskedLeft), Node::fill(QRectF(0, 100, 200, 100), blue(), maskedRight) })));

        // 7. The alpha belongs to the pattern as a whole, its cell is computed with the alpha 1: where the two rectangles
        //    of the cell overlap, only the upper one is seen
        const RasterScene halfPattern = createRgbScene({ Node::tilingPattern(QRectF(20, 20, 160, 160), QRectF(0, 0, 40, 40),
            { Node::fill(QRectF(0, 0, 24, 40), red()), Node::fill(QRectF(8, 0, 24, 40), blue()) }, withAlpha(0.5)) });
        cases.push_back(createCase("defect-07-pattern-alpha", { "defect 7", "model Tiling pattern" }, "11.6.7", page([](RasterTestPage& p)
        {
            const QByteArray state = p.addState("/ca 0.5");
            const QByteArray pattern = p.addTilingPattern("1 0 0 rg 0 0 24 40 re f 0 0 1 rg 8 0 24 40 re f", QRectF(0, 0, 40, 40), 40, 40);
            p.add(state + " gs /Pattern cs " + pattern + " scn 20 20 160 160 re f");
        }), halfPattern));

        // 8. ca 1 inside of the cell has no influence on the alpha of the painted object (the scene sets it in the cell)
        cases.push_back(createCase("defect-08-pattern-alpha-in-cell", { "defect 8", "model Tiling pattern" }, "11.6.7", halfPattern));

        // 9. /SMask of the image (0.5 and 1) replaces the soft mask of the graphics state (0.4 everywhere)
        State masked;
        masked.softMask = createMask(RasterReferenceMask::Type::Luminosity, { Node::fill(QRectF(0, 0, 200, 200), Color::gray(0.4)) });
        cases.push_back(createCase("defect-09-image-mask-replaces-mask", { "defect 9", "model Image masks" }, "11.6.4.3", createRgbScene({
            Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.2, 0.4, 0.6)),
            Node::image(QRectF(40, 40, 120, 120), { red(), red() }, { 0.5, 1.0 }, masked) })));
    }

    static void addDefects10To16(Cases& cases)
    {
        // 10. /SMask wins over /Mask, which would hide the whole image
        cases.push_back(createCase("defect-10-soft-mask-before-mask", { "defect 10", "model Image masks" }, "11.6.4.3", page([](RasterTestPage& p)
        {
            const QByteArray softMask = p.addImageObject(createColumns(100, 100, 8, "/DeviceGray", { { 51 }, { 255 } }));
            const QByteArray image = p.addImage(createColumns(100, 100, 8, "/DeviceRGB", { { 255, 0, 0 } }, "/SMask " + softMask + " /Mask [0 255 0 255 0 255]"));
            p.add(drawImage(image, QRectF(50, 50, 100, 100)));
        }), createRgbScene({ Node::image(QRectF(50, 50, 100, 100), { red(), red() }, { 0.2, 1.0 }) })));

        // 11. A masked pixel has the shape 0, so in a knockout group it leaves the green under it. The three masks paint
        //     the left half of the image.
        const RasterScene halfImage = createRgbScene({ Node::group(true, true, { Node::fill(QRectF(20, 20, 160, 160), green()), Node::fill(QRectF(50, 50, 50, 100), red()) }) });
        const auto addMaskCase = [&cases, &halfImage](QByteArray name, std::function<QByteArray(RasterTestPage&)> createImage)
        {
            cases.push_back(createCase(std::move(name), { "defect 11", "model Image masks" }, "11.6.4.2, 11.4.6", page([createImage = std::move(createImage)](RasterTestPage& p)
            {
                const QByteArray image = createImage(p);
                p.add(p.addGroup("0 1 0 rg 20 20 160 160 re f 1 0 0 rg " + drawImage(image, QRectF(50, 50, 100, 100)), true, true) + " Do");
            }), halfImage));
        };
        addMaskCase("defect-11-knockout-stencil", [](RasterTestPage& p) { return p.addImage(createColumns(100, 100, 1, QByteArray(), { { 0 }, { 1 } }, "/ImageMask true")); });
        addMaskCase("defect-11-knockout-explicit-mask", [](RasterTestPage& p)
        {
            const QByteArray mask = p.addImageObject(createColumns(100, 100, 1, QByteArray(), { { 0 }, { 1 } }, "/ImageMask true"));
            return p.addImage(createColumns(100, 100, 8, "/DeviceRGB", { { 255, 0, 0 } }, "/Mask " + mask));
        });
        addMaskCase("defect-11-knockout-color-key", [](RasterTestPage& p) { return p.addImage(createColumns(100, 100, 8, "/DeviceRGB", { { 255, 0, 0 }, { 0, 0, 255 } }, "/Mask [0 10 0 10 200 255]")); });

        // 12. /Decode [1 0] of an Indexed image with 1 bit: the index is 1 - sample, so the columns 0, 1 are blue, red
        cases.push_back(createCase("defect-12-indexed-decode", { "defect 12" }, "8.9.5.2", page([](RasterTestPage& p)
        {
            const QByteArray image = p.addImage(createColumns(100, 100, 1, RasterTestPage::createIndexed("/DeviceRGB", { 255, 0, 0, 0, 0, 255 }, 3), { { 0 }, { 1 } }, "/Decode [1 0]"));
            p.add(drawImage(image, QRectF(50, 50, 100, 100)));
        }), createRgbScene({ Node::image(QRectF(50, 50, 100, 100), { blue(), red() }) })));

        // 13. The color key of an Indexed image is a range of indices
        cases.push_back(drawnByNormalView(createCase("defect-13-indexed-color-key", { "defect 13" }, "8.9.6.4", page([](RasterTestPage& p)
        {
            const QByteArray image = p.addImage(createColumns(100, 100, 8, RasterTestPage::createIndexed("/DeviceRGB", { 255, 0, 0, 0, 0, 255 }, 3), { { 0 }, { 1 } }, "/Mask [1 1]"));
            p.add(drawImage(image, QRectF(50, 50, 100, 100)));
        }), createRgbScene({ Node::fill(QRectF(50, 50, 50, 100), red()) }))));

        // 14. Two samples, black and white, from x = 50 to x = 150.5: they meet at x = 100.25. The pixel 100 has its
        //     center 100.5 in the white sample, its corner 100.0 in the black one. The same upside down: the samples
        //     meet at y = 99.75, the pixel from y = 99 to y = 100 has the center 99.5 in the lower sample.
        cases.push_back(createCase("defect-14-sample-at-pixel-center", { "defect 14" }, "10.7.4", page([](RasterTestPage& p)
        {
            RasterTestImageData columns;
            columns.width = 2;
            columns.height = 1;
            columns.colorSpace = "/DeviceGray";
            columns.samples = { 0, 255 };
            RasterTestImageData rows = columns;
            rows.width = 1;
            rows.height = 2;
            p.add(drawImage(p.addImage(columns), QRectF(50, 20, 100.5, 60)));
            p.add(drawImage(p.addImage(rows), QRectF(120, 49.5, 60, 100.5)));
        }), {
            createArea(QRectF(99, 30, 1, 15), { Element::fill(ElementState(), 1.0, black()) }, "left sample", 0.0),
            createArea(QRectF(100, 30, 1, 15), { Element::fill(ElementState(), 1.0, Color::gray(1.0)) }, "right sample", 0.0),
            createArea(QRectF(155, 100, 20, 1), { Element::fill(ElementState(), 1.0, black()) }, "upper sample", 0.0),
            createArea(QRectF(155, 99, 20, 1), { Element::fill(ElementState(), 1.0, Color::gray(1.0)) }, "lower sample", 0.0) }));

        // 15. A spot ink in an RGB group: the process components are not specified, so they are 1 (white), not 0
        cases.push_back(drawnByNormalView(createCase("defect-15-spot-in-rgb", { "defect 15", "model Spot inks" }, "11.7.3", createRgbScene({
            Node::fill(QRectF(20, 20, 160, 60), RasterScene::separation("Orange", 1.0)), Node::fill(QRectF(20, 100, 160, 60), RasterScene::separation("Orange", 0.4)) }))));

        // 16. The colorant All: the tint t is 1 - t in an additive component, so black for the tint 1
        cases.push_back(drawnByNormalView(createCase("defect-16-separation-all", { "defect 16" }, "8.6.6.4, 11.7.3", createRgbScene({
            Node::fill(QRectF(20, 20, 160, 60), RasterScene::separation("All", 1.0)), Node::fill(QRectF(20, 100, 160, 60), RasterScene::separation("All", 0.4)) }))));
    }

    static void addDefects17To27(Cases& cases)
    {
        const auto createModes = [](const std::vector<Mode>& modes, const Color& backdrop, const Color& source)
        {
            Nodes nodes = { Node::fill(QRectF(0, 0, 200, 160), backdrop) };
            for (size_t i = 0; i < modes.size(); ++i)
            {
                nodes.push_back(Node::fill(QRectF(8.0 + 48.0 * double(i), 40, 40, 150), source, withMode(modes[i])));
            }
            return nodes;
        };

        // 17, 18. The nonseparable modes in RGB and in CMYK (C, M, Y are complemented, the black has its own rule)
        cases.push_back(createCase("defect-17-hue-saturation", { "defect 17" }, "11.3.5.3", createRgbScene(createModes({ Mode::Hue, Mode::Saturation }, Color::rgb(0.2, 0.8, 0.5), Color::rgb(0.8, 0.5, 0.4)))));
        cases.push_back(createCase("defect-18-nonseparable-cmyk", { "defect 18", "model Subtractive colors" }, "11.3.5.3", createCmykScene(createModes(
            { Mode::Hue, Mode::Saturation, Mode::Color, Mode::Luminosity }, Color::cmyk(0.7, 0.2, 0.4, 0.2), Color::cmyk(0.1, 0.8, 0.3, 0.4)))));

        // 19. Overprint with Multiply: the inks that the object does not specify take part by the color of the backdrop
        cases.push_back(createCase("defect-19-overprint-multiply", { "defect 19", "model Overprint" }, "11.7.4.3", createCmykScene({
            Node::fill(QRectF(0, 0, 120, 200), Color::cmyk(0.6, 0.2, 0.0, 0.1)), Node::fill(QRectF(0, 0, 200, 100), RasterScene::separation("Lime", 0.5), withOverprint(0)),
            Node::fill(QRectF(40, 40, 120, 120), Color::cmyk(0.0, 0.5, 0.8, 0.0), withOverprint(1, Mode::Multiply)) })));

        // 20. /CS of a group that is not isolated is ignored: Screen is computed in DeviceCMYK
        cases.push_back(createCase("defect-20-space-of-nonisolated-group", { "defect 20", "model Blending space" }, "11.6.6, 11.7.2", createCmykScene({
            Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.8, 0.4, 0.2, 0.3)),
            Node::group(false, false, { Node::fill(QRectF(40, 40, 120, 120), Color::cmyk(0.2, 0.6, 0.9, 0.5), withMode(Mode::Screen)) }, State(), RasterColorSpace::rgb()) })));

        // 21. /TR (2 x) of a luminosity 0.8 gives 1.6, which is clamped to 1; the luminosity 0.3 gives 0.6
        State transferred;
        transferred.softMask = createMask(RasterReferenceMask::Type::Luminosity, { Node::fill(QRectF(0, 0, 100, 200), Color::gray(0.8)), Node::fill(QRectF(100, 0, 100, 200), Color::gray(0.3)) },
                                          RasterColorSpace::gray(), { }, std::make_pair(0.0, 2.0));
        cases.push_back(createCase("defect-21-transfer-above-one", { "defect 21", "model Soft mask" }, "Table 142", createRgbScene({ Node::fill(QRectF(20, 20, 160, 160), Color::rgb(0.8, 0.2, 0.1), transferred) })));

        // 22. The first glyph has a text object of its own inside; it must not end the knockout group of the outer text:
        //     where the glyphs overlap, there is only the blue of the second one with the alpha 0.5
        cases.push_back(createCase("defect-22-text-in-glyph", { "defect 22", "model Text knockout" }, "9.3.8", page([](RasterTestPage& p)
        {
            const QByteArray square = p.addSquareFont();
            const QByteArray nested = p.addType3Font({ "1 0 0 0 1 1 d1 BT " + square + " 1 Tf (A) Tj ET" });
            const QByteArray state = p.addState("/ca 0.5");
            p.add(state + " gs BT " + nested + " 1 Tf 1 0 0 rg 100 0 0 100 20 20 Tm (A) Tj " + square + " 1 Tf 0 0 1 rg 100 0 0 100 80 80 Tm (A) Tj ET");
        }), createRgbScene({ Node::text({ QRectF(20, 20, 100, 100), QRectF(80, 80, 100, 100) }, { red(), blue() }, withAlpha(0.5)) })));

        // 23. A non-isolated knockout group over gray: the red, then an object of the opacity 0, which knocks it out,
        //     then green with the shape 0.5 (AIS). The red must not come back through the partial shape.
        State halfShape = withAlpha(0.5);
        halfShape.isAlphaShape = true;
        cases.push_back(createCase("defect-23-knockout-by-transparent", { "defect 23", "model Knockout group", "model Shape and opacity", "model AIS" }, "11.4.6, 11.4.8", createRgbScene({
            Node::fill(QRectF(0, 0, 200, 100), Color::gray(0.6)),
            Node::group(false, true, { Node::fill(QRectF(20, 20, 160, 160), red()), Node::fill(QRectF(60, 20, 120, 160), blue(), withAlpha(0.0)), Node::fill(QRectF(100, 20, 80, 160), green(), halfShape) }) })));

        // 24. The dash 20 on, 20 off with the phase 10 and the width 10: on 0 - 10, 30 - 50, 70 - 90, ... The phase is
        //     in units of the user space, it is not multiplied by the width.
        std::vector<RasterTestArea> dashes;
        for (int i = 0; i < 9; ++i)
        {
            const bool isOn = i % 2 == 1;
            dashes.push_back(createArea(QRectF(10 + 20 * i, 95, 20, 10), { Element::stroke(ElementState(), isOn ? 1.0 : 0.0, black()) }, isOn ? "dash" : "gap"));
        }
        cases.push_back(createCase("defect-24-dash-phase", { "defect 24" }, "8.4.3.6", page([](RasterTestPage& p) { p.add("10 w [20 20] 10 d 0 G 0 100 m 200 100 l S"); }), std::move(dashes)));

        // 25. A line of the width 0 is one pixel wide. The page has two pixels for one unit: the line at y = 100.25 is in
        //     the row of the pixels between y = 100 and y = 100.5.
        RasterTestCase zeroWidth = createCase("defect-25-zero-width", { "defect 25" }, "8.4.3.2, 10.7.4", page([](RasterTestPage& p) { p.add("0 w 0 G 10 100.25 m 190 100.25 l S"); }), {
            createArea(QRectF(20, 100, 160, 0.5), { Element::stroke(ElementState(), 1.0, black()) }, "line", 0.0),
            createArea(QRectF(20, 100.5, 160, 0.5), { }, "above the line", 0.0),
            createArea(QRectF(20, 99.5, 160, 0.5), { }, "under the line", 0.0) });
        zeroWidth.options.size = QSize(400, 400);
        cases.push_back(std::move(zeroWidth));

        // 26. The pure green of a wide space is (-0.3, 1.3, -0.1) in linear sRGB (RasterTestProfiles::getWidePrimaries),
        //     so it is clamped to (0, 1, 0); the sum of its primaries is the white (1, 1, 1). As a fill, as an image and as
        //     the result of a group in the wide space.
        cases.push_back(drawnByNormalView(withColorManagement(createCase("defect-26-clamped-color", { "defect 26" }, "8.6.5.5", page([](RasterTestPage& p)
        {
            const QByteArray profile = p.createIccBased(RasterTestProfiles::createWideRgb(), 3);
            const QByteArray space = p.addColorSpace(profile);
            p.add(space + " cs 0 1 0 scn 20 20 80 60 re f 0 0 0 scn 20 80 80 40 re f 1 1 1 scn 20 120 80 60 re f");
            p.add(drawImage(p.addImage(createColumns(40, 60, 16, profile, { { 0, 65535, 0 } })), QRectF(100, 20, 40, 60)));
            p.add(p.addGroup(space + " cs 0 1 0 scn 140 20 40 60 re f", true, false, profile) + " Do");
        }), createRgbScene({ Node::fill(QRectF(20, 20, 160, 60), green()), Node::fill(QRectF(20, 80, 80, 40), black()), Node::fill(QRectF(20, 120, 80, 60), Color::gray(1.0)) })), 0.02)));

        //     The same for the whole page in a CMYK space with these primaries: (1, 0, 1, 0) is the pure green
        RasterTestCase clampedPage = withColorManagement(createCase("defect-26-clamped-page", { "defect 26" }, "8.6.5.5, 11.4.7", [halfPage = QRectF(0, 0, 200, 100)]()
        {
            RasterTestPage p;
            const QByteArray profile = p.createIccBased(RasterTestProfiles::createCmyk(false, true), 4);
            p.setGroup("/CS " + profile);
            p.add(p.addColorSpace(profile) + " cs 1 0 1 0 scn " + RasterTestPage::rect(halfPage) + "f");
            return p.build();
        }, createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), green()) })), 0.02);
        for (RasterTestArea& area : clampedPage.areas)
        {
            area.pageGroup->process = { 1.0, 0.0, 1.0, 0.0 };
        }
        clampedPage.options.pageSpace = RasterColorSpace::cie(RasterColorSpace::Model::CMYK, "wide cmyk");
        cases.push_back(drawnByNormalView(std::move(clampedPage)));

        // 27. One gs sets the mask together with BM, ca, AIS and op. The group of the mask starts with their initial
        //     values: its white rectangle gives the mask 1 in the left half, not 0 and not 0.5.
        State maskedMultiply = withMode(Mode::Multiply, 0.5);
        maskedMultiply.softMask = createMask(RasterReferenceMask::Type::Luminosity, { Node::fill(QRectF(0, 0, 100, 200), Color::gray(1.0)) });
        maskedMultiply.isAlphaShape = true;
        maskedMultiply.isFillOverprint = true;
        cases.push_back(createCase("defect-27-mask-with-blend-mode", { "defect 27", "model Soft mask" }, "11.6.5.1, 11.6.6", page([](RasterTestPage& p)
        {
            const QByteArray mask = p.createSoftMask("Luminosity", p.addGroup("1 g 0 0 100 200 re f", true, false, "/DeviceGray"));
            const QByteArray state = p.addState("/BM /Multiply /ca 0.5 /AIS true /op true /SMask " + mask);
            p.add("0.6 0.8 0.4 rg 0 0 200 100 re f " + state + " gs 0.8 0.4 0.2 rg 20 20 160 160 re f");
        }), createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.6, 0.8, 0.4)), Node::fill(QRectF(20, 20, 160, 160), Color::rgb(0.8, 0.4, 0.2), maskedMultiply) })));
    }

    // -----------------------------------------------------------------------------------------------------------------
    //  The model (chapter 2)
    // -----------------------------------------------------------------------------------------------------------------

    /// All 16 blend modes, each in a field of 48 x 48 units: over a backdrop of the page (the lower half of the field) a
    /// group with an opaque object and an object of the blend mode with an alpha, which also reaches over the first one
    static RasterScene createBlendModes(RasterColorSpace space, bool isIsolated, bool isKnockout, const Color& pageColor, const Color& lower, const Color& upper, double alpha)
    {
        Nodes nodes;
        const std::vector<Mode>& modes = RasterReferenceBlend::getAllModes();
        for (size_t i = 0; i < modes.size(); ++i)
        {
            const QPointF origin(4.0 + 48.0 * double(i % 4), 4.0 + 48.0 * double(i / 4));
            nodes.push_back(Node::fill(QRectF(origin, QSizeF(40, 20)), pageColor));
            nodes.push_back(Node::group(isIsolated, isKnockout, { Node::fill(QRectF(origin + QPointF(8, 8), QSizeF(16, 24)), lower),
                                                                 Node::fill(QRectF(origin + QPointF(16, 4), QSizeF(16, 32)), upper, withMode(modes[i], alpha)) }));
        }
        return createScene(std::move(space), std::move(nodes));
    }

    static void addModel(Cases& cases)
    {
        const auto add = [&cases](QByteArray name, QStringList topics, QString clauses, RasterScene scene) { cases.push_back(createCase(std::move(name), std::move(topics), std::move(clauses), std::move(scene))); };

        // One path of two rectangles that overlap is one element: the common part has the alpha only once
        Node twoRects = Node::fill(QRectF(20, 20, 100, 100), red(), withAlpha(0.5));
        twoRects.rects.push_back(QRectF(60, 60, 100, 100));
        cases.push_back(drawnByNormalView(createCase("model-element-overlapping-path", { "model Element" }, "11.6.2", createRgbScene({ Node::fill(QRectF(0, 0, 200, 40), Color::gray(0.4)), twoRects }))));

        // The opacity does not matter for knocking out, the shape does: the left object has the opacity 0.4, the right
        // one the shape 0.4, both over red in a knockout group
        State opacity = withAlpha(0.4);
        State shape = withAlpha(0.4);
        shape.isAlphaShape = true;
        add("model-shape-and-opacity", { "model Shape and opacity", "model AIS" }, "11.3.7, 11.6.4.4, 11.4.6", createRgbScene({ Node::group(true, true, { Node::fill(QRectF(0, 40, 200, 120), red()),
            Node::fill(QRectF(20, 20, 60, 160), blue(), opacity), Node::fill(QRectF(120, 20, 60, 160), blue(), shape) }) }));

        // The same with a soft mask in place of the constant
        State maskOpacity;
        maskOpacity.softMask = createMask(RasterReferenceMask::Type::Alpha, { Node::fill(QRectF(0, 0, 200, 200), Color::gray(0.0), withAlpha(0.4)) });
        State maskShape = maskOpacity;
        maskShape.isAlphaShape = true;
        add("model-ais-of-mask", { "model AIS", "model Soft mask" }, "11.6.4.3, 11.5.2", createRgbScene({ Node::group(true, true, { Node::fill(QRectF(0, 40, 200, 120), red()),
            Node::fill(QRectF(20, 20, 60, 160), blue(), maskOpacity), Node::fill(QRectF(120, 20, 60, 160), blue(), maskShape) }) }));

        // Multiply in the four kinds of groups over a colored page; the group itself is painted with an alpha
        for (int kind = 0; kind < 4; ++kind)
        {
            const bool isIsolated = kind & 1;
            const bool isKnockout = kind & 2;
            const QStringList topics = { isIsolated ? "model Isolated group" : "model Non-isolated group", isKnockout ? "model Knockout group" : "model Group as an element" };
            add(QByteArray("model-group") + (isIsolated ? "-isolated" : "-nonisolated") + (isKnockout ? "-knockout" : ""), topics, "11.4.4, 11.4.5, 11.4.6", createRgbScene({
                Node::fill(QRectF(0, 0, 200, 120), Color::rgb(0.8, 0.6, 0.4)),
                Node::group(isIsolated, isKnockout, { Node::fill(QRectF(20, 40, 100, 120), Color::rgb(0.5, 0.9, 0.7), withMode(Mode::Multiply, 0.8)),
                                                      Node::fill(QRectF(60, 60, 120, 120), Color::rgb(0.9, 0.4, 0.6), withMode(Mode::Multiply, 0.6)) }, withAlpha(0.75)) }));
        }

        // A non-isolated group in a knockout group blends with the initial backdrop of the outer group (gray), not with
        // the red painted before it
        add("model-nested-in-knockout", { "model Knockout group", "model Non-isolated group" }, "11.4.6 (NOTE 6), 11.6.6", createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.6, 0.7, 0.8)),
            Node::group(false, true, { Node::fill(QRectF(20, 20, 160, 160), Color::rgb(0.9, 0.3, 0.2)),
                                       Node::group(false, false, { Node::fill(QRectF(60, 40, 80, 120), Color::rgb(0.5, 0.5, 0.2), withMode(Mode::Multiply)) }) }) }));

        // The page group is isolated whatever its /I says, and the paper is not a part of it: over the empty page
        // ColorBurn and Difference paint the color itself
        cases.push_back(createCase("model-page-group", { "model Page group" }, "11.4.7", page([](RasterTestPage& p)
        {
            const QByteArray burn = p.addState("/BM /ColorBurn");
            const QByteArray difference = p.addState("/BM /Difference /ca 0.5");
            p.add("0.5 0.6 0.7 rg 0 0 200 100 re f " + burn + " gs 0.8 0.4 0.6 rg 20 40 60 120 re f " + difference + " gs 0.8 0.4 0.6 rg 120 40 60 120 re f");
        }, "/I false /K false /CS /DeviceRGB"), createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.5, 0.6, 0.7)),
            Node::fill(QRectF(20, 40, 60, 120), Color::rgb(0.8, 0.4, 0.6), withMode(Mode::ColorBurn)), Node::fill(QRectF(120, 40, 60, 120), Color::rgb(0.8, 0.4, 0.6), withMode(Mode::Difference, 0.5)) })));

        RasterScene knockoutPage = createRgbScene({ Node::fill(QRectF(20, 20, 120, 120), red()), Node::fill(QRectF(60, 60, 120, 120), blue(), withAlpha(0.5)) });
        knockoutPage.isPageKnockout = true;
        add("model-page-group-knockout", { "model Page group", "model Knockout group" }, "11.4.7, Table 145", knockoutPage);

        // The state of the moment of Do is used once, for the whole group; inside of it are the initial values, and CA
        // does not matter. The objects of the group set nothing.
        State groupState = withMode(Mode::Multiply, 0.5);
        groupState.softMask = createMask(RasterReferenceMask::Type::Luminosity, { Node::fill(QRectF(0, 0, 200, 200), Color::gray(0.8)) });
        groupState.clips = { QRectF(40, 0, 160, 200) };
        cases.push_back(createCase("model-group-as-element", { "model Group as an element" }, "11.6.6", page([](RasterTestPage& p)
        {
            const QByteArray mask = p.createSoftMask("Luminosity", p.addGroup("0.8 g 0 0 200 200 re f", true, false, "/DeviceGray"));
            const QByteArray state = p.addState("/BM /Multiply /ca 0.5 /CA 0.1 /SMask " + mask);
            const QByteArray group = p.addGroup("0.9 0.5 0.3 rg 20 20 100 120 re f 0.4 0.8 0.6 rg 80 60 100 120 re f", true, false);
            p.add("0.7 0.8 0.9 rg 0 0 200 100 re f 40 0 160 200 re W n " + state + " gs " + group + " Do");
        }), createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.7, 0.8, 0.9)),
            Node::group(true, false, { Node::fill(QRectF(20, 20, 100, 120), Color::rgb(0.9, 0.5, 0.3)), Node::fill(QRectF(80, 60, 100, 120), Color::rgb(0.4, 0.8, 0.6)) }, groupState) })));

        // CA alone has no effect on a group
        add("model-group-stroke-alpha", { "model Group as an element" }, "11.6.4.4", createRgbScene({ Node::group(true, false, { Node::fill(QRectF(20, 20, 160, 160), red()) }, withAlpha(1.0, 0.3)) }));

        // The spaces that a group must not have: they are refused and the space is inherited
        const RasterScene screen = createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.3, 0.5, 0.7)),
            Node::group(true, false, { Node::fill(QRectF(20, 20, 100, 160), Color::rgb(0.6, 0.2, 0.4)), Node::fill(QRectF(60, 40, 120, 120), Color::rgb(0.2, 0.7, 0.5), withMode(Mode::Screen)) }) });
        const std::vector<std::pair<QByteArray, QByteArray>> refusedSpaces = {
            { "lab", "[/Lab << /WhitePoint [0.9505 1 1.089] >>]" }, { "indexed", RasterTestPage::createIndexed("/DeviceRGB", { 0, 0, 0, 255, 255, 255 }, 3) },
            { "separation", RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 }) } };
        for (const auto& [name, space] : refusedSpaces)
        {
            cases.push_back(withErrorAllowed(createCase("model-refused-group-space-" + name, { "model Blending space" }, "11.3.4, Table 145", page([space = space](RasterTestPage& p)
            {
                const QByteArray mode = p.addState("/BM /Screen");
                p.add("0.3 0.5 0.7 rg 0 0 200 100 re f " + p.addGroup("0.6 0.2 0.4 rg 20 20 100 160 re f " + mode + " gs 0.2 0.7 0.5 rg 60 40 120 120 re f", true, false, space) + " Do");
            }), screen)));
        }

        // An isolated group in DeviceGray on an RGB page: the gray result is converted to equal components
        add("model-group-space-gray", { "model Blending space", "model Conversions" }, "11.6.6, 10.4.2.2", createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.3, 0.5, 0.7)),
            Node::group(true, false, { Node::fill(QRectF(20, 20, 100, 160), Color::gray(0.6)), Node::fill(QRectF(60, 40, 120, 120), Color::gray(0.5), withMode(Mode::Multiply)) }, withAlpha(0.5), RasterColorSpace::gray()) }));

        // DeviceGray in a CMYK group is only black: K = 1 - gray
        add("model-gray-to-cmyk", { "model Conversions", "ghent 23.0" }, "10.4.2.3", createCmykScene({ Node::fill(QRectF(20, 20, 160, 40), Color::gray(0.3)),
            Node::fill(QRectF(20, 80, 160, 40), Color::cmyk(0, 0, 0, 0.7)), Node::fill(QRectF(20, 140, 160, 40), Color::gray(0.7), withAlpha(0.5)) }));

        // Subtractive components are complemented for the blend function
        for (Mode mode : { Mode::Multiply, Mode::Screen, Mode::ColorDodge, Mode::SoftLight })
        {
            add("model-subtractive-" + RasterReferenceBlend::getName(mode).toLower(), { "model Subtractive colors" }, "11.3.4", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.3, 0.6, 0.0, 0.2)),
                Node::fill(QRectF(40, 40, 120, 120), Color::cmyk(0.5, 0.25, 0.8, 0.0), withMode(mode, 0.7)) }));
        }
    }

    static void addSoftMasks(Cases& cases)
    {
        const auto add = [&cases](QByteArray name, QStringList topics, QString clauses, RasterScene scene) { cases.push_back(createCase(std::move(name), std::move(topics), std::move(clauses), std::move(scene))); };
        const auto addMasked = [&add](QByteArray name, QStringList topics, QString clauses, std::shared_ptr<const RasterSceneMask> mask)
        {
            State state;
            state.softMask = std::move(mask);
            add(std::move(name), std::move(topics), std::move(clauses), createRgbScene({ Node::fill(QRectF(0, 0, 200, 60), Color::rgb(0.3, 0.6, 0.9)), Node::fill(QRectF(20, 20, 160, 160), Color::rgb(0.9, 0.2, 0.4), state) }));
        };
        using Type = RasterReferenceMask::Type;

        // The luminosity of an RGB group is 0.3 R + 0.59 G + 0.11 B; outside of the group it is that of /BC
        const Nodes colored = { Node::fill(QRectF(40, 0, 60, 200), Color::rgb(0.8, 0.2, 0.6), withAlpha(0.75)), Node::fill(QRectF(80, 0, 60, 200), Color::rgb(0.4, 1.0, 0.2), withMode(Mode::Multiply)) };
        addMasked("model-mask-luminosity-rgb", { "model Soft mask", "ghent 16.8" }, "11.5.3", createMask(Type::Luminosity, colored, RasterColorSpace::rgb()));
        addMasked("model-mask-backdrop", { "model Soft mask", "ghent 16.9" }, "11.5.3, Table 142", createMask(Type::Luminosity, colored, RasterColorSpace::rgb(), { 0.6, 0.8, 0.4 }));

        // A group that is not isolated blends with /BC (11.5.3); a knockout one
        addMasked("model-mask-nonisolated", { "model Soft mask" }, "11.5.3", createMask(Type::Luminosity, colored, RasterColorSpace::rgb(), { 0.6, 0.8, 0.4 }, std::nullopt, false, false));
        addMasked("model-mask-knockout", { "model Soft mask" }, "11.5.3, 11.4.6", createMask(Type::Luminosity, colored, RasterColorSpace::rgb(), { 0.6, 0.8, 0.4 }, std::nullopt, true, true));

        // The luminosity of a CMYK group is 1 - min(1, 0.3 C + 0.59 M + 0.11 Y + K) in ISO 32000-2: 0.611 for the first
        // color and 0.2554 for the second one. PDF Reference 1.7 recommends (1 - K) (0.3 (1 - C) + 0.59 (1 - M) + 0.11 (1 - Y)),
        // which gives 0.6377 and 0.3777.
        addMasked("model-mask-luminosity-cmyk", { "model Soft mask" }, "11.5.3 (EXAMPLE 2), 10.4.2.3", createMask(Type::Luminosity,
            { Node::fill(QRectF(40, 0, 40, 200), Color::cmyk(0.1, 0.1, 0.0, 0.3)), Node::fill(QRectF(120, 0, 40, 200), Color::cmyk(0.4, 0.2, 0.06, 0.5)) }, RasterColorSpace::cmyk(), { 0.0, 0.0, 0.0, 1.0 }));

        // The alpha of a group: the colors do not matter, outside of the group it is 0, and /TR inverts it
        const Nodes transparent = { Node::fill(QRectF(40, 0, 60, 200), Color::gray(0.0), withAlpha(0.5)), Node::fill(QRectF(80, 0, 60, 200), Color::gray(1.0), withAlpha(0.5)) };
        addMasked("model-mask-alpha", { "model Soft mask", "ghent 16.8" }, "11.5.2", createMask(Type::Alpha, transparent));
        addMasked("model-mask-alpha-inverted", { "model Soft mask", "ghent 16.9" }, "11.5.2, Table 142", createMask(Type::Alpha, transparent, RasterColorSpace::gray(), { }, std::make_pair(1.0, 0.0)));

        // A spot ink is not available in a mask: Orange is painted by its alternate color (0, 0.5, 1, 0), here in a CMYK
        // group, so the luminosity for the tint 1 is 1 - 0.59 x 0.5 - 0.11 = 0.595
        addMasked("model-mask-spot-ink", { "model Soft mask", "model Spot inks" }, "11.6.5.1", createMask(Type::Luminosity, { Node::fill(QRectF(40, 0, 100, 200), RasterScene::separation("Orange", 1.0)) }, RasterColorSpace::cmyk()));

        // A mask inside of the group of a mask
        State inner;
        inner.softMask = createMask(Type::Luminosity, { Node::fill(QRectF(0, 0, 200, 100), Color::gray(0.5)) }, RasterColorSpace::gray(), { 1.0 });
        addMasked("model-mask-in-mask", { "model Soft mask" }, "11.6.5.1", createMask(Type::Luminosity, { Node::fill(QRectF(40, 0, 120, 200), Color::gray(0.8), inner) }));

        // The mask of a whole group is applied once; the mask of two objects twice, where they overlap
        State masked;
        masked.softMask = createMask(Type::Luminosity, { Node::fill(QRectF(0, 0, 200, 200), Color::gray(0.5)) });
        const Node first = Node::fill(QRectF(20, 20, 100, 100), red());
        const Node second = Node::fill(QRectF(80, 80, 100, 100), blue());
        add("model-mask-of-group", { "model Group as an element", "ghent 16.9" }, "11.6.4.3 (NOTE 2)", createRgbScene({ Node::group(true, false, { first, second }, masked) }));
        add("model-mask-of-objects", { "model Soft mask" }, "11.6.4.3 (NOTE 2)", createRgbScene({ Node::fill(first.rects.front(), red(), masked), Node::fill(second.rects.front(), blue(), masked) }));

        // Text in the group of a mask, and text painted through a mask
        const Node maskText = Node::text({ QRectF(30, 30, 60, 60), QRectF(70, 70, 60, 60), QRectF(130, 30, 40, 100) }, { Color::gray(1.0), Color::gray(0.6), Color::gray(0.3) });
        addMasked("model-mask-of-text", { "model Soft mask", "ghent 16.10" }, "11.5.3, 9.3.8", createMask(Type::Luminosity, { maskText }));
        State textState = withAlpha(0.8);
        textState.softMask = createMask(Type::Luminosity, { Node::fill(QRectF(0, 0, 100, 200), Color::gray(0.75)), Node::fill(QRectF(100, 0, 100, 200), Color::gray(0.25)) });
        add("model-text-through-mask", { "model Text knockout", "ghent 16.11" }, "9.3.8, 11.6.4.3", createRgbScene({ Node::fill(QRectF(0, 0, 200, 60), Color::gray(0.5)),
            Node::text({ QRectF(20, 20, 60, 100), QRectF(60, 60, 80, 100) }, { red(), blue() }, textState) }));

        // Images with /SMask in both process spaces
        add("model-image-soft-mask-rgb", { "model Image masks" }, "11.6.5.2", createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.2, 0.5, 0.9)),
            Node::image(QRectF(20, 20, 160, 160), { Color::rgb(0.8, 0.2, 0.2), Color::rgb(0.8, 0.2, 0.2), Color::rgb(0.2, 0.8, 0.2), Color::rgb(0.2, 0.8, 0.2) }, { 0.0, 0.4, 0.6, 1.0 }, withMode(Mode::Multiply, 0.5)) }));
        add("model-image-soft-mask-cmyk", { "model Image masks", "ghent 16.6" }, "11.6.5.2", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.4, 0.0, 0.2, 0.0)),
            Node::image(QRectF(20, 20, 160, 160), { Color::cmyk(0.0, 1.0, 0.2, 0.0), Color::cmyk(0.0, 1.0, 0.2, 0.0), Color::cmyk(0.2, 0.0, 0.8, 0.4) }, { 0.2, 0.8, 0.6 }) }));

        // /Matte: the image is stored blended with the matte color, c' = m + a (c - m). For m = (1, 1, 1) and
        // c = (0.8, 0.2, 0.4): with a = 0.2 (51) c' = (0.96, 0.84, 0.88) = (244.8, 214.2, 224.4), in 16 bits
        // (62914, 55049, 57671); with a = 1 it is c, (52428, 13107, 26214)
        cases.push_back(createCase("model-image-matte", { "model Image masks" }, "11.6.5.2, Table 144", page([](RasterTestPage& p)
        {
            const QByteArray softMask = p.addImageObject(createColumns(100, 100, 8, "/DeviceGray", { { 51 }, { 255 } }, "/Matte [1 1 1]"));
            const QByteArray image = p.addImage(createColumns(100, 100, 16, "/DeviceRGB", { { 62914, 55049, 57671 }, { 52428, 13107, 26214 } }, "/SMask " + softMask));
            p.add("0.4 0.6 0.2 rg 0 0 200 100 re f " + drawImage(image, QRectF(50, 50, 100, 100)));
        }), createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.4, 0.6, 0.2)), Node::image(QRectF(50, 50, 100, 100), { Color::rgb(0.8, 0.2, 0.4), Color::rgb(0.8, 0.2, 0.4) }, { 0.2, 1.0 }) })));
    }

    static void addImplicitGroups(Cases& cases)
    {
        const auto add = [&cases](QByteArray name, QStringList topics, QString clauses, RasterScene scene) { cases.push_back(createCase(std::move(name), std::move(topics), std::move(clauses), std::move(scene))); };

        // The same three glyphs of two colors with and without text knockout
        const std::vector<QRectF> glyphs = { QRectF(20, 20, 80, 80), QRectF(60, 60, 80, 80), QRectF(120, 100, 60, 80) };
        for (bool isKnockout : { true, false })
        {
            add(isKnockout ? "model-text-knockout" : "model-text-no-knockout", { "model Text knockout" }, "9.3.8", createRgbScene({ Node::fill(QRectF(0, 0, 200, 80), Color::rgb(0.6, 0.8, 0.9)),
                Node::text(glyphs, { Color::rgb(0.9, 0.3, 0.2), Color::rgb(0.3, 0.4, 0.8), Color::rgb(0.3, 0.8, 0.4) }, withMode(Mode::Multiply, 0.6), isKnockout) }));
        }

        // The glyphs carry the parameters: gs inside of the text object changes them for the second glyph. The second
        // state must also stay after ET (a rectangle at the right).
        const RasterReferenceCompositor compositor = createRgbScene({ }).createCompositor({ });
        ElementState half;
        half.fillAlpha = 0.5;
        ElementState multiply;
        multiply.blendMode = Mode::Multiply;
        const Element grayFill = Element::fill(ElementState(), 1.0, Color::rgb(0.8, 0.6, 0.4));
        const auto createGlyphs = [&](double firstShape, double secondShape)
        {
            return Element::textKnockout({ Element::fill(half, firstShape, red()), Element::fill(multiply, secondShape, Color::rgb(0.5, 0.5, 1.0)) });
        };
        cases.push_back(createCase("model-text-state-of-glyphs", { "model Text knockout" }, "9.3.8", page([](RasterTestPage& p)
        {
            const QByteArray font = p.addSquareFont();
            const QByteArray halfState = p.addState("/ca 0.5");
            const QByteArray multiplyState = p.addState("/ca 1 /BM /Multiply");
            p.add("0.8 0.6 0.4 rg 0 0 200 200 re f " + halfState + " gs BT " + font + " 1 Tf 1 0 0 rg 80 0 0 80 20 20 Tm (A) Tj " + multiplyState + " gs 0.5 0.5 1 rg 80 0 0 80 60 60 Tm (A) Tj ET 160 20 20 160 re f");
        }), {
            createArea(QRectF(20, 20, 80, 40), { grayFill, createGlyphs(1.0, 0.0) }, "first glyph"),
            createArea(QRectF(60, 60, 40, 40), { grayFill, createGlyphs(1.0, 1.0) }, "both glyphs"),
            createArea(QRectF(60, 100, 80, 40), { grayFill, createGlyphs(0.0, 1.0) }, "second glyph"),
            createArea(QRectF(160, 20, 20, 160), { grayFill, Element::fill(multiply, 1.0, Color::rgb(0.5, 0.5, 1.0)) }, "after the text object") }));

        // The text rendering mode 2 is a combined fill and stroke of each glyph; it needs a font with outlines
        ElementState both = half;
        both.strokeAlpha = 0.5;
        const auto createGlyph = [&](double fillShape, double strokeShape) { return Element::textKnockout({ Element::fillAndStroke(both, fillShape, red(), strokeShape, blue()) }); };
        cases.push_back(createCase("model-text-fill-stroke", { "model B and text modes 2, 6" }, "11.7.4.4 (NOTE 1), 9.3.6", page([](RasterTestPage& p)
        {
            const QByteArray font = p.addOutlineFont();
            const QByteArray state = p.addState("/ca 0.5 /CA 0.5");
            p.add(state + " gs 1 0 0 rg 0 0 1 RG 20 w BT " + font + " 100 Tf 2 Tr 50 50 Td (A) Tj ET");
        }), {
            createArea(QRectF(60, 60, 80, 80), { createGlyph(1.0, 0.0) }, "fill"),
            createArea(QRectF(50, 60, 10, 80), { createGlyph(1.0, 1.0) }, "inner half of the stroke"),
            createArea(QRectF(40, 60, 10, 80), { createGlyph(0.0, 1.0) }, "outer half of the stroke"),
            createArea(QRectF(0, 0, 38, 200), { }, "empty") }));

        // B with overprint and equal alphas: the fill and the stroke are painted opaquely with overprint into one group,
        // so the magenta stroke prints over the cyan fill; then the group is painted with the alpha
        add("model-fill-stroke-overprint", { "model B and text modes 2, 6", "model Overprint" }, "11.7.4.4", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.0, 0.0, 0.6, 0.0)),
            Node::fillStroke(QRectF(40, 40, 120, 120), 24, Color::cmyk(0.8, 0.0, 0.0, 0.0), Color::cmyk(0.0, 0.7, 0.0, 0.0), withOverprint(1, Mode::Normal, 0.5)) }));

        // Different alphas, or only one of the two overprint parameters: the knockout group (ISO 32000-2 requires both
        // parameters, PDF Reference 1.7 speaks of one)
        State differentAlphas = withOverprint(1);
        differentAlphas.fillAlpha = 0.5;
        add("model-fill-stroke-overprint-alphas", { "model B and text modes 2, 6", "model Overprint" }, "11.7.4.4", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.0, 0.0, 0.6, 0.0)),
            Node::fillStroke(QRectF(40, 40, 120, 120), 24, Color::cmyk(0.8, 0.0, 0.0, 0.0), Color::cmyk(0.0, 0.7, 0.0, 0.0), differentAlphas) }));
        State onlyStroke = withOverprint(1);
        onlyStroke.isFillOverprint = false;
        add("model-fill-stroke-overprint-one", { "model B and text modes 2, 6", "model Overprint" }, "11.7.4.4", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.0, 0.0, 0.6, 0.0)),
            Node::fillStroke(QRectF(40, 40, 120, 120), 24, Color::cmyk(0.8, 0.0, 0.0, 0.0), Color::cmyk(0.0, 0.7, 0.0, 0.0), onlyStroke) }));

        // A cell with a blend mode: the cell is a non-isolated group, so Multiply sees the page under the pattern
        add("model-pattern-blend-mode", { "model Tiling pattern" }, "11.6.7", createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.6, 0.8, 0.5)),
            Node::tilingPattern(QRectF(20, 20, 160, 160), QRectF(0, 0, 40, 40), { Node::fill(QRectF(0, 0, 24, 24), Color::rgb(0.8, 0.5, 0.9)), Node::fill(QRectF(8, 8, 24, 24), Color::rgb(0.5, 0.9, 0.6), withMode(Mode::Multiply, 0.8)) }, withAlpha(0.75)) }));

        // Opaque patterns are drawn also by the normal view
        cases.push_back(drawnByNormalView(createCase("model-pattern-opaque", { "model Tiling pattern" }, "8.7.3", createRgbScene({
            Node::tilingPattern(QRectF(20, 20, 160, 160), QRectF(0, 0, 40, 40), { Node::fill(QRectF(0, 0, 24, 24), red()), Node::fill(QRectF(8, 8, 24, 24), blue()) }) }))));

        // The background of a shading pattern is under the shading and gets the same alpha and blend mode once
        add("model-shading-pattern", { "model Shading pattern" }, "11.6.7", createRgbScene({ Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.6, 0.8, 0.5)),
            Node::shadingPattern(QRectF(20, 20, 160, 160), QRectF(60, 60, 80, 80), Color::rgb(0.9, 0.3, 0.4), Color::rgb(0.3, 0.7, 0.9), withMode(Mode::Multiply, 0.5)) }));
        add("model-shading-pattern-no-background", { "model Shading pattern" }, "11.6.7, 11.6.4.2", createRgbScene({ Node::group(true, true, { Node::fill(QRectF(0, 0, 200, 100), Color::rgb(0.6, 0.8, 0.5)),
            Node::shadingPattern(QRectF(20, 20, 160, 160), QRectF(60, 60, 80, 80), Color::rgb(0.9, 0.3, 0.4), std::nullopt, withAlpha(0.5)) }) }));

        // sh ignores /Background: outside of the /BBox nothing is painted
        cases.push_back(createCase("model-sh-ignores-background", { "model Shading pattern" }, "11.6.4.2, Table 77", page([](RasterTestPage& p)
        {
            const QByteArray shading = p.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Extend [true true] /Background [0 1 0] /BBox [60 60 140 140] /Function " + RasterTestPage::createExponentialFunction({ 1, 0, 0 }, { 1, 0, 0 }));
            p.add(shading + " sh");
        }), createRgbScene({ Node::fill(QRectF(60, 60, 80, 80), red()) })));

        // An uncolored pattern: the cell has the shape, the color is that of the object
        cases.push_back(createCase("model-pattern-uncolored", { "model Tiling pattern" }, "8.7.3.3, 11.6.7", page([](RasterTestPage& p)
        {
            const QByteArray state = p.addState("/ca 0.5");
            const QByteArray space = p.addColorSpace("[/Pattern /DeviceRGB]");
            const QByteArray pattern = p.addTilingPattern("0 0 24 24 re f 8 8 24 24 re f", QRectF(0, 0, 40, 40), 40, 40, QTransform(), false);
            p.add(state + " gs " + space + " cs 1 0 0 " + pattern + " scn 20 20 160 160 re f");
        }), createRgbScene({ Node::tilingPattern(QRectF(20, 20, 160, 160), QRectF(0, 0, 40, 40), { Node::fill(QRectF(0, 0, 24, 24), red()), Node::fill(QRectF(8, 8, 24, 24), red()) }, withAlpha(0.5)) })));
    }

    /// Fields of 32 x 32 units in rows; every object of a field is painted over the same backdrop of process and spot inks
    static RasterScene createInkFields(const std::vector<Node>& objects)
    {
        Nodes nodes;
        for (size_t i = 0; i < objects.size(); ++i)
        {
            const QRectF field(4.0 + 40.0 * double(i % 5), 4.0 + 40.0 * double(i / 5), 32, 32);
            nodes.push_back(Node::fill(QRectF(field.left(), field.top(), 32, 24), RasterScene::deviceN({ { "Cyan", 0.4 }, { "Magenta", 0.2 }, { "Yellow", 0.6 }, { "Black", 0.1 }, { "Orange", 0.7 }, { "Lime", 0.3 } })));
            Node object = objects[i];
            object.rects.assign(1, QRectF(field.left() + 8, field.top() + 8, 16, 24));
            nodes.push_back(object);
        }
        return createCmykScene(std::move(nodes));
    }

    static void addInks(Cases& cases)
    {
        const auto add = [&cases](QByteArray name, QStringList topics, QString clauses, RasterScene scene) { cases.push_back(createCase(std::move(name), std::move(topics), std::move(clauses), std::move(scene))); };
        const auto createFields = [](const std::vector<Color>& colors, const std::vector<State>& states, Node::Type type = Node::Type::Fill)
        {
            std::vector<Node> objects;
            for (const Color& color : colors)
            {
                for (const State& state : states)
                {
                    Node object = Node::fill(QRectF(), color, state);
                    object.type = type;
                    objects.push_back(object);
                }
            }
            return objects;
        };
        const std::vector<State> overprints = { State(), withOverprint(0), withOverprint(1) };

        // Table 146: a color given directly in DeviceCMYK, another process color (DeviceGray), a spot ink, a process
        // colorant and a DeviceN color, each without overprint, with OPM 0 and with OPM 1
        add("model-overprint-table-1", { "model Overprint", "model Spot inks", "ghent 1.0", "ghent 1.1", "ghent 2.0", "ghent 12.0" }, "11.7.4.5 (Table 146)", createInkFields(createFields(
            { Color::cmyk(0.0, 0.8, 0.0, 0.3), Color::gray(0.4), RasterScene::separation("Orange", 0.5), RasterScene::separation("Lime", 0.0), RasterScene::separation("Magenta", 0.9) }, overprints)));
        add("model-overprint-table-2", { "model Overprint", "model Spot inks", "ghent 19.0", "ghent 19.1", "ghent 19.2" }, "11.7.4.5 (Table 146), 8.6.6.5", createInkFields(createFields(
            { RasterScene::deviceN({ { "Black", 0.8 }, { "Orange", 0.0 } }), RasterScene::deviceN({ { "Yellow", 1.0 }, { "None", 0.5 } }), RasterScene::deviceN({ { "Cyan", 0.0 }, { "Magenta", 0.0 }, { "Yellow", 0.0 }, { "Black", 0.0 } }),
              RasterScene::separation("All", 0.6), RasterScene::separation("None", 1.0) }, overprints)));

        // OPM 1 does not apply to images and shadings (8.6.7), but the spot inks stay
        const std::vector<Color> sampled = { Color::cmyk(0.0, 0.8, 0.0, 0.3), Color::cmyk(0.0, 0.0, 0.0, 0.0) };
        add("model-overprint-image", { "model Overprint", "ghent 1.0", "ghent 3.1" }, "8.6.7, 11.7.4.5 (Table 146)", createInkFields(createFields(sampled, overprints, Node::Type::Image)));
        add("model-overprint-gray-image", { "model Overprint", "ghent 3.1" }, "11.7.4.5 (Table 146)", createInkFields(createFields({ Color::gray(0.3), Color::gray(1.0) }, overprints, Node::Type::Image)));
        add("model-overprint-shading", { "model Overprint", "ghent 1.0" }, "8.6.7, 11.7.4.5 (Table 146)", createInkFields(createFields(sampled, overprints, Node::Type::Shading)));
        add("model-overprint-text", { "model Overprint", "ghent 1.0" }, "11.7.4.5 (Table 146), 9.3.8", createInkFields(createFields(sampled, overprints, Node::Type::Text)));

        // White with overprint: with OPM 1 it changes nothing in DeviceCMYK, all other whites erase the process inks
        add("ghent-white-overprint", { "ghent 4.0", "ghent 4.1", "ghent 12.0" }, "8.6.7, 11.7.4.5 (Table 146)", createInkFields(createFields(
            { Color::cmyk(0.0, 0.0, 0.0, 0.0), Color::gray(1.0), RasterScene::separation("Black", 0.0), RasterScene::deviceN({ { "Black", 0.0 }, { "Orange", 0.0 } }) }, overprints)));

        // Gray and black in four ways over process and spot inks. DeviceGray specifies all process components (also with
        // OPM 1), the colorant Black only the black.
        add("ghent-gray-and-black-overprint", { "ghent 3.0", "ghent 23.0", "ghent 19.0" }, "11.7.4.5 (Table 146), 10.4.2.3", createInkFields(createFields(
            { Color::gray(0.0), Color::cmyk(0.0, 0.0, 0.0, 1.0), RasterScene::separation("Black", 1.0), RasterScene::deviceN({ { "Black", 1.0 } }) }, overprints)));

        // A group has no overprint of its own: the parameters at its Do do not matter
        std::vector<Node> groups;
        for (const State& state : overprints)
        {
            Node group = Node::group(true, false, { }, state);
            groups.push_back(group);
        }
        RasterScene groupScene = createInkFields(groups);
        for (size_t i = 0; i < groupScene.children.size(); ++i)
        {
            Node& node = groupScene.children[i];
            if (node.type == Node::Type::Group)
            {
                node.children = { Node::fill(node.rects.front(), Color::cmyk(0.0, 0.5, 0.0, 0.0)) };
                node.rects.clear();
            }
        }
        add("model-overprint-group", { "model Overprint" }, "11.7.4.5 (Table 146, the last row)", groupScene);

        // Overprint with an alpha and with other blend modes, also those replaced by Normal for the spot inks
        std::vector<Node> blended;
        for (Mode mode : { Mode::Normal, Mode::Multiply, Mode::Screen, Mode::Difference, Mode::Luminosity })
        {
            blended.push_back(Node::fill(QRectF(), Color::cmyk(0.0, 0.8, 0.0, 0.3), withOverprint(1, mode, 0.6)));
            blended.push_back(Node::fill(QRectF(), RasterScene::separation("Orange", 0.3), withOverprint(0, mode, 0.6)));
            blended.push_back(Node::fill(QRectF(), RasterScene::separation("Orange", 0.3), withMode(mode, 0.6)));
        }
        add("model-overprint-blend-modes", { "model Overprint", "model Spot inks" }, "11.7.4.2, 11.7.4.3", createInkFields(blended));

        // An ink may have any name but those of the process colorants of CMYK (8.6.6.4): Green is an ordinary spot ink also
        // in an RGB group
        add("model-spot-ink-named-green", { "model Spot inks" }, "8.6.6.4", createCmykScene({ Node::fill(QRectF(20, 20, 160, 100), RasterScene::separation("Green", 0.6)),
            Node::fill(QRectF(60, 60, 80, 120), RasterScene::separation("Green", 0.9), withMode(Mode::Multiply)) }));
        add("model-spot-ink-named-green-rgb", { "model Spot inks" }, "8.6.6.4", createRgbScene({ Node::fill(QRectF(20, 20, 160, 160), RasterScene::separation("Green", 0.6)) }));

        // Spot inks through nested groups: they pass without a conversion, also through a group in DeviceGray
        add("model-spot-through-groups", { "model Spot inks" }, "11.7.3", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), RasterScene::separation("Orange", 0.4)),
            Node::group(true, false, { Node::fill(QRectF(20, 20, 100, 160), RasterScene::separation("Orange", 0.8), withAlpha(0.5)),
                                       Node::fill(QRectF(60, 60, 120, 120), Color::gray(0.3), withAlpha(0.5)) }, withMode(Mode::Multiply, 0.75), RasterColorSpace::gray()) }));

        // DeviceN colors of 4, 5 and 6 inks with spot inks, as fills and as images
        const std::vector<Color> deviceN = {
            RasterScene::deviceN({ { "Cyan", 0.3 }, { "Magenta", 0.1 }, { "Yellow", 0.2 }, { "Orange", 0.6 } }),
            RasterScene::deviceN({ { "Cyan", 0.2 }, { "Magenta", 0.1 }, { "Yellow", 0.0 }, { "Black", 0.3 }, { "Orange", 0.5 } }),
            RasterScene::deviceN({ { "Cyan", 0.1 }, { "Magenta", 0.0 }, { "Yellow", 0.3 }, { "Black", 0.2 }, { "Orange", 0.4 }, { "Lime", 0.25 } }) };
        add("ghent-devicen-inks", { "ghent 8.0", "ghent 8.1", "ghent 8.2", "model Spot inks" }, "8.6.6.5, 11.7.3", createInkFields(createFields(deviceN, { State(), withAlpha(0.5), withMode(Mode::Multiply) })));
        add("ghent-devicen-images", { "ghent 8.0", "ghent 8.1", "ghent 8.2" }, "8.6.6.5, 11.7.3", createInkFields(createFields(deviceN, { State(), withOverprint(0) }, Node::Type::Image)));

        // One ink of the DeviceN color is not available: the whole color goes through the alternate space
        RasterTestCase missingInk = createCase("model-devicen-missing-ink", { "model Spot inks" }, "8.6.6.5", createInkFields(createFields(deviceN, { State(), withOverprint(0) })));
        missingInk.options.spotInks = { "Lime" };
        missingInk.areas = createInkFields(createFields(deviceN, { State(), withOverprint(0) })).getAreas({ "Lime" });
        cases.push_back(std::move(missingInk));
    }

    // -----------------------------------------------------------------------------------------------------------------
    //  Topics of the Ghent suite, that are not above
    // -----------------------------------------------------------------------------------------------------------------

    static void addGhent(Cases& cases)
    {
        // Blend modes in DeviceCMYK and in spaces with a profile, in all four kinds of groups
        struct Kind
        {
            QByteArray name;
            bool isIsolated;
            bool isKnockout;
            QStringList topics;
        };
        const std::vector<Kind> kinds = { { "nonisolated", false, false, { "ghent 16.0" } }, { "nonisolated-knockout", false, true, { "ghent 16.1" } }, { "isolated", true, false, { "ghent 16.2" } }, { "isolated-knockout", true, true, { "ghent 16.2" } } };
        const RasterColorSpace cieRgb = RasterColorSpace::cie(RasterColorSpace::Model::RGB, "rgb");
        const RasterColorSpace cieCmyk = RasterColorSpace::cie(RasterColorSpace::Model::CMYK, "cmyk");
        const RasterColorSpace cieGray = RasterColorSpace::cie(RasterColorSpace::Model::Gray, "gray");
        for (const Kind& kind : kinds)
        {
            cases.push_back(createCase("ghent-blend-modes-cmyk-" + kind.name, kind.topics + QStringList({ "model Subtractive colors" }), "11.3.5, 11.4.5, 11.4.6", createBlendModes(RasterColorSpace::cmyk(), kind.isIsolated, kind.isKnockout,
                Color::cmyk(0.7, 0.1, 0.3, 0.2), Color::cmyk(0.2, 0.8, 0.4, 0.1), Color::cmyk(0.4, 0.3, 0.9, 0.35), 0.8)));
            cases.push_back(createCase("ghent-blend-modes-rgb-" + kind.name, { "model Page group" }, "11.3.5, 11.4.5, 11.4.6", createBlendModes(RasterColorSpace::rgb(), kind.isIsolated, kind.isKnockout,
                Color::rgb(0.3, 0.9, 0.7), Color::rgb(0.8, 0.2, 0.6), Color::rgb(0.6, 0.7, 0.1), 0.8)));
            cases.push_back(withColorManagement(createCase("ghent-blend-modes-icc-rgb-" + kind.name, { "ghent 16.1 (ICC)" }, "11.3.4, 11.3.5", createBlendModes(cieRgb, kind.isIsolated, kind.isKnockout,
                Color::process(cieRgb, { 0.3, 0.9, 0.7 }), Color::process(cieRgb, { 0.8, 0.2, 0.6 }), Color::process(cieRgb, { 0.6, 0.7, 0.1 }), 0.8)), 0.02));
            cases.push_back(withColorManagement(createCase("ghent-blend-modes-icc-cmyk-" + kind.name, { "ghent 16.4" }, "11.3.4, 11.3.5", createBlendModes(cieCmyk, kind.isIsolated, kind.isKnockout,
                Color::process(cieCmyk, { 0.7, 0.1, 0.3, 0.2 }), Color::process(cieCmyk, { 0.2, 0.8, 0.4, 0.1 }), Color::process(cieCmyk, { 0.4, 0.3, 0.9, 0.35 }), 0.8)), 0.04));
        }
        cases.push_back(createCase("ghent-blend-modes-gray", { "model Page group" }, "11.3.5.3", createBlendModes(RasterColorSpace::gray(), false, false, Color::gray(0.4), Color::gray(0.7), Color::gray(0.2), 0.8)));

        // A luminosity mask in a CIE-based space uses Y of XYZ: 0.2126 R + 0.7152 G + 0.0722 B for a linear space with
        // the primaries of sRGB
        State masked;
        masked.softMask = createMask(RasterReferenceMask::Type::Luminosity, { Node::fill(QRectF(0, 0, 60, 200), Color::process(cieRgb, { 1, 0, 0 })), Node::fill(QRectF(60, 0, 60, 200), Color::process(cieRgb, { 0, 1, 0 })) }, cieRgb, { 0.0, 0.0, 1.0 });
        cases.push_back(withColorManagement(createCase("model-mask-luminosity-cie", { "model Soft mask", "ghent 16.7" }, "11.5.3", createRgbScene({ Node::fill(QRectF(20, 20, 160, 160), black(), masked) })), 0.02));

        // Images in spaces with a profile, also with a soft mask; 16 bits in all spaces
        const auto createImages = [](const RasterColorSpace& space, const RasterColorValues& first, const RasterColorValues& second)
        {
            return createScene(space, { Node::image(QRectF(20, 20, 160, 80), { Color::process(space, first), Color::process(space, second) }),
                                        Node::image(QRectF(20, 120, 160, 60), { Color::process(space, first), Color::process(space, second) }, { 0.4, 0.8 }) });
        };
        cases.push_back(drawnByNormalView(createCase("ghent-image-16-bit-rgb", { "model Image masks" }, "8.9.5.1", createImages(RasterColorSpace::rgb(), { 0.8, 0.3, 0.1 }, { 0.2, 0.6, 0.9 }))));
        cases.push_back(drawnByNormalView(createCase("ghent-image-16-bit-cmyk", { "ghent 18.1" }, "8.9.5.1", createImages(RasterColorSpace::cmyk(), { 0.8, 0.3, 0.1, 0.2 }, { 0.2, 0.6, 0.9, 0.0 }))));
        cases.push_back(drawnByNormalView(createCase("ghent-image-16-bit-gray", { "ghent 18.3" }, "8.9.5.1", createImages(RasterColorSpace::gray(), { 0.35 }, { 0.8 }))));
        cases.push_back(drawnByNormalView(withColorManagement(createCase("ghent-image-16-bit-icc-rgb", { "ghent 18.0", "ghent 16.7", "ghent 20.6" }, "8.9.5.1, 8.6.5.5", createImages(cieRgb, { 0.8, 0.3, 0.1 }, { 0.2, 0.6, 0.9 })), 0.02)));
        cases.push_back(drawnByNormalView(withColorManagement(createCase("ghent-image-16-bit-icc-gray", { "ghent 18.2" }, "8.9.5.1, 8.6.5.5", createImages(cieGray, { 0.35 }, { 0.8 })), 0.02)));
        cases.push_back(drawnByNormalView(withColorManagement(createCase("ghent-image-16-bit-icc-cmyk", { "ghent 18.4" }, "8.9.5.1, 8.6.5.5", createImages(cieCmyk, { 0.8, 0.3, 0.1, 0.2 }, { 0.2, 0.6, 0.9, 0.0 })), 0.04)));

        // The same colors with profiles of the version 4 on an RGB page
        const auto createIccPage = [](bool isVersion4)
        {
            return page([isVersion4](RasterTestPage& p)
            {
                const QByteArray rgb = p.createIccBased(RasterTestProfiles::createRgb(1.0), 3);
                const QByteArray cmyk = p.createIccBased(RasterTestProfiles::createCmyk(isVersion4), 4);
                p.add(p.addColorSpace(rgb) + " cs 0.8 0.3 0.1 scn 20 20 80 80 re f " + p.addColorSpace(cmyk) + " cs 0.8 0.3 0.1 0.2 scn 100 20 80 80 re f");
                p.add(drawImage(p.addImage(createColumns(80, 60, 8, rgb, { { 51, 153, 204 } })), QRectF(20, 120, 80, 60)));
                p.add(drawImage(p.addImage(createColumns(80, 60, 8, cmyk, { { 51, 153, 204, 0 } })), QRectF(100, 120, 80, 60)));
            });
        };
        // By linear sRGB: (0.8, 0.3, 0.1); (0.2 x 0.8, 0.7 x 0.8, 0.9 x 0.8) = (0.16, 0.56, 0.72); (0.2, 0.6, 0.8);
        // (0.8, 0.4, 0.2). The page has the colors encoded by the curve of sRGB.
        const auto encode = [](double r, double g, double b)
        {
            const auto encodeComponent = [](double value) { return value <= 0.0031308 ? 12.92 * value : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055; };
            return Color::rgb(encodeComponent(r), encodeComponent(g), encodeComponent(b));
        };
        const RasterScene iccColors = createRgbScene({ Node::fill(QRectF(20, 20, 80, 80), encode(0.8, 0.3, 0.1)), Node::fill(QRectF(100, 20, 80, 80), encode(0.16, 0.56, 0.72)),
                                                       Node::fill(QRectF(20, 120, 80, 60), encode(0.2, 0.6, 0.8)), Node::fill(QRectF(100, 120, 80, 60), encode(0.8, 0.4, 0.2)) });
        cases.push_back(drawnByNormalView(withColorManagement(createCase("ghent-icc-source-profile", { "ghent 13.0", "model Conversions" }, "8.6.5.5", createIccPage(false), iccColors), 0.04)));
        cases.push_back(drawnByNormalView(withColorManagement(createCase("ghent-icc-version-4", { "ghent 20.5", "ghent 20.6" }, "8.6.5.5", createIccPage(true), iccColors), 0.04)));

        // The rendering intent: the profile gives red for Perceptual, green for RelativeColorimetric, blue for Saturation
        // (createIntentRgb). A group is converted by the intent of the moment of its Do, whatever its content uses.
        cases.push_back(withColorManagement(createCase("model-intent-of-object", { "model Conversions", "ghent 13.0" }, "11.7.5.3", page([](RasterTestPage& p)
        {
            const QByteArray space = p.addColorSpace(p.createIccBased(RasterTestProfiles::createIntentRgb(), 3));
            p.add(space + " cs 1 1 1 scn /Perceptual ri 0 0 60 200 re f /RelativeColorimetric ri 60 0 60 200 re f /Saturation ri 120 0 80 200 re f");
        }), createRgbScene({ Node::fill(QRectF(0, 0, 60, 200), red()), Node::fill(QRectF(60, 0, 60, 200), green()), Node::fill(QRectF(120, 0, 80, 200), blue()) })), 0.03));
        cases.push_back(withColorManagement(createCase("model-intent-of-group", { "model Conversions" }, "11.6.6, 11.7.5.3", page([](RasterTestPage& p)
        {
            const QByteArray space = p.createIccBased(RasterTestProfiles::createIntentRgb(), 3);
            const QByteArray name = p.addColorSpace(space);
            const auto createGroup = [&](const QByteArray& intent, const QByteArray& rect) { return p.addGroup("/" + intent + " ri " + name + " cs 1 1 1 scn " + rect + " re f", true, false, space) + " Do "; };
            p.add("/Perceptual ri " + createGroup("Saturation", "0 0 60 200") + "/RelativeColorimetric ri " + createGroup("Perceptual", "60 0 60 200") + "/Saturation ri " + createGroup("Perceptual", "120 0 80 200"));
        }), createRgbScene({ Node::fill(QRectF(0, 0, 60, 200), red()), Node::fill(QRectF(60, 0, 60, 200), green()), Node::fill(QRectF(120, 0, 80, 200), blue()) })), 0.03));

        // Overprint in a CMYK group with a profile. A color of the ICCBased space is not given in DeviceCMYK, so OPM 1
        // does not apply to it and it erases all process inks; for a DeviceCMYK color it applies.
        const auto createIccOverprint = [&](std::vector<Color> colors)
        {
            Nodes nodes = { Node::fill(QRectF(0, 0, 200, 140), Color::cmyk(0.5, 0.1, 0.4, 0.2)) };
            for (size_t i = 0; i < colors.size(); ++i)
            {
                nodes.push_back(Node::fill(QRectF(20.0 + 40.0 * double(i), 40, 24, 140), colors[i], withOverprint(1)));
            }
            return createScene(cieCmyk, std::move(nodes));
        };
        cases.push_back(withColorManagement(createCase("ghent-icc-cmyk-overprint", { "ghent 13.2", "model Overprint" }, "8.6.7, 11.7.2", createIccOverprint({ Color::process(cieCmyk, { 0.0, 0.8, 0.0, 0.0 }), Color::cmyk(0.0, 0.8, 0.0, 0.0), RasterScene::separation("Magenta", 0.8) })), 0.04));
        // (1, 0.6, 0.5) of the linear RGB space is (0, 0.4, 0.5, 0) in the CMYK space of the test
        cases.push_back(withColorManagement(createCase("ghent-icc-rgb-overprint", { "ghent 13.3", "model Overprint", "model Conversions" }, "8.6.7, 11.7.2", createIccOverprint({ Color::process(cieRgb, { 1.0, 0.6, 0.5 }) })), 0.04));

        // Shadings with a gradient: axial from black to (1, 0.5, 0) along the page, radial with a common center, and a
        // function-based one. The color of a pixel is that of its center, t = (x + 0.5) / 200.
        std::vector<RasterTestArea> gradient;
        for (int x : { 10, 55, 100, 145, 190 })
        {
            const double t = (x + 0.5) / 200.0;
            gradient.push_back(createArea(QRectF(x, 5, 1, 50), { Element::fill(ElementState(), 1.0, Color::rgb(t, 0.5 * t, 0.0)) }, "axial", 0.0));
        }
        for (int x : { 105, 115, 125, 135 })
        {
            // The pixel right of the center (100, 130) in the row of the center y = 130.5: the distance is nearly x + 0.5 - 100
            const double t = std::hypot(x + 0.5 - 100.0, 0.5) / 50.0;
            gradient.push_back(createArea(QRectF(x, 130, 1, 1), { Element::fill(ElementState(), 1.0, Color::rgb(1.0 - t, t, 0.0)) }, "radial", 0.0));
        }
        gradient.push_back(createArea(QRectF(160, 80, 1, 1), { }, "outside of the radial shading", 0.0));
        gradient.push_back(createArea(QRectF(0, 60, 40, 20), { Element::fill(ElementState(), 1.0, blue()) }, "function"));
        cases.push_back(createCase("ghent-shadings", { "ghent 6.0", "ghent 6.1", "model Shading pattern" }, "8.7.4.5", page([](RasterTestPage& p)
        {
            const QByteArray axial = p.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 0.5, 0 }));
            const QByteArray radial = p.addShading("/ShadingType 3 /ColorSpace /DeviceRGB /Coords [100 130 0 100 130 50] /Function " + RasterTestPage::createExponentialFunction({ 1, 0, 0 }, { 0, 1, 0 }));
            const QByteArray function = p.addShading("/ShadingType 1 /ColorSpace /DeviceRGB /Domain [0 40 60 80] /Function " + p.addStream("/FunctionType 4 /Domain [0 40 60 80] /Range [0 1 0 1 0 1]", "{ pop pop 0 0 1 }"));
            p.add("q 0 0 200 60 re W n " + axial + " sh Q " + radial + " sh " + function + " sh");
        }), std::move(gradient)));

        // Optional content: a visible and a hidden layer, and membership dictionaries
        cases.push_back(drawnByNormalView(createCase("ghent-layers", { "ghent 15.0", "ghent 15.1", "ghent 15.2" }, "8.11.2, 8.11.3", page([](RasterTestPage& p)
        {
            const QByteArray visible = p.addLayer(true);
            const QByteArray hidden = p.addLayer(false);
            const QByteArray anyOn = p.addLayerMembership({ visible, hidden }, "/AnyOn");
            const QByteArray allOn = p.addLayerMembership({ visible, hidden }, "/AllOn");
            const QByteArray anyOff = p.addLayerMembership({ visible, hidden }, "/AnyOff");
            const QByteArray allOff = p.addLayerMembership({ visible, hidden }, "/AllOff");
            int x = 0;
            for (const QByteArray& layer : { visible, hidden, anyOn, allOn, anyOff, allOff })
            {
                p.add("/OC " + layer + " BDC 1 0 0 rg " + RasterTestPage::number(x) + " 50 30 100 re f EMC");
                x += 32;
            }
        }), createRgbScene({ Node::fill(QRectF(0, 50, 30, 100), red()), Node::fill(QRectF(64, 50, 30, 100), red()), Node::fill(QRectF(128, 50, 30, 100), red()) }))));

        // The indicators of a color conversion: 66 % black with HardLight and ColorBurn over black and colored areas
        cases.push_back(createCase("ghent-hard-light-black", { "ghent 22.0" }, "11.3.5.2", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.0, 0.0, 0.0, 0.8)), Node::fill(QRectF(0, 100, 100, 60), Color::cmyk(0.4, 0.0, 0.0, 0.1)),
            Node::fill(QRectF(40, 40, 120, 120), Color::cmyk(0.0, 0.0, 0.0, 0.66), withMode(Mode::HardLight)) })));
        cases.push_back(createCase("ghent-color-burn-black", { "ghent 22.1" }, "11.3.5.2", createCmykScene({ Node::fill(QRectF(0, 0, 200, 100), Color::cmyk(0.0, 0.0, 0.0, 0.8)), Node::fill(QRectF(0, 100, 100, 60), Color::cmyk(0.4, 0.0, 0.0, 0.1)),
            Node::fill(QRectF(40, 40, 120, 120), Color::cmyk(0.0, 0.0, 0.0, 0.66), withMode(Mode::ColorBurn)) })));

        // Bitonal black: an image with 1 bit in DeviceGray and a stencil in DeviceGray on a CMYK page have the black
        // (0, 0, 0, 1) of a fill in DeviceCMYK
        const RasterScene bitonal = createCmykScene({ Node::fill(QRectF(0, 0, 200, 200), Color::cmyk(0.0, 0.0, 0.0, 1.0)) });
        cases.push_back(drawnByNormalView(createCase("ghent-bitonal-black", { "ghent 17.3", "ghent 23.0" }, "10.4.2.3", page([](RasterTestPage& p)
        {
            const QRectF left(20, 20, 60, 160);
            const QRectF right(120, 20, 60, 160);
            p.add("0 0 0 1 k 0 0 200 200 re f " + drawImage(p.addImage(createColumns(60, 160, 1, "/DeviceGray", { { 0 } })), left));
            p.add("0 g " + drawImage(p.addImage(createColumns(60, 160, 1, QByteArray(), { { 0 } }, "/ImageMask true")), right));
        }, "/CS /DeviceCMYK"), bitonal)));
    }

    /// The pages of the idea of the Ghent suite: a square painted directly by the computed color and in it a cross painted
    /// by the tested feature. The areas are the bars of the cross and the corners of the square.
    static RasterTestCase createSelfChecking(QByteArray name, QStringList topics, QString clauses, std::vector<double> squareColor, std::function<QByteArray(RasterTestPage&, const QByteArray& cross)> createCross)
    {
        const QRectF square(40, 40, 120, 120);
        const Color color = Color::rgb(squareColor.at(0), squareColor.at(1), squareColor.at(2));
        std::vector<RasterTestArea> areas;
        for (const QRectF& rect : RasterTestPage::getCrossBars(square))
        {
            areas.push_back(createArea(rect, { Element::fill(ElementState(), 1.0, color) }, "cross"));
        }
        for (const QRectF& rect : RasterTestPage::getCrossGaps(square))
        {
            areas.push_back(createArea(rect, { Element::fill(ElementState(), 1.0, color) }, "square"));
        }
        return createCase(std::move(name), std::move(topics), std::move(clauses), page([squareColor = std::move(squareColor), createCross = std::move(createCross), square](RasterTestPage& p)
        {
            p.add(RasterTestPage::numbers(squareColor) + " rg " + RasterTestPage::rect(square) + "f");
            p.add("q " + createCross(p, RasterTestPage::cross(square)) + " Q");
        }), std::move(areas));
    }

    static void addSelfChecking(Cases& cases)
    {
        // The cross: white under it, then (0.2, 0.6, 0.4) with the alpha 0.5 = (0.6, 0.8, 0.7)
        cases.push_back(drawnByNormalView(createSelfChecking("cross-constant-alpha", { "model Shape and opacity" }, "11.3.3", { 0.6, 0.8, 0.7 }, [](RasterTestPage& p, const QByteArray& cross)
        {
            return "1 g " + cross + "f " + p.addState("/ca 0.5") + " gs 0.2 0.6 0.4 rg " + cross + "f";
        })));

        // Multiply over white is the color itself; over (0.5, 0.8, 1) the color (0.8, 0.5, 0.6) gives (0.4, 0.4, 0.6)
        cases.push_back(drawnByNormalView(createSelfChecking("cross-multiply", { "model Page group" }, "11.3.5.2", { 0.4, 0.4, 0.6 }, [](RasterTestPage& p, const QByteArray& cross)
        {
            return "0.5 0.8 1 rg " + cross + "f " + p.addState("/BM /Multiply") + " gs 0.8 0.5 0.6 rg " + cross + "f";
        })));

        // A luminosity mask of the constant 0.25: 0.25 (0, 0.4, 0.8) + 0.75 (1, 1, 1) = (0.75, 0.85, 0.95)
        cases.push_back(createSelfChecking("cross-soft-mask", { "model Soft mask" }, "11.5.3", { 0.75, 0.85, 0.95 }, [](RasterTestPage& p, const QByteArray& cross)
        {
            const QByteArray mask = p.addMaskState(p.createSoftMask("Luminosity", p.addGroup("0.25 g 0 0 200 200 re f", true, false, "/DeviceGray")));
            return "1 g " + cross + "f " + mask + " gs 0 0.4 0.8 rg " + cross + "f";
        }));

        // A knockout group with the alpha 0.5 painted by two objects: only the upper one (0, 1, 0) is seen,
        // 0.5 (0, 1, 0) + 0.5 (1, 1, 1) = (0.5, 1, 0.5)
        cases.push_back(createSelfChecking("cross-knockout-group", { "model Knockout group" }, "11.4.6", { 0.5, 1.0, 0.5 }, [](RasterTestPage& p, const QByteArray& cross)
        {
            const QByteArray half = p.addState("/ca 0.5");
            return "1 g " + cross + "f " + p.addGroup("1 0 0 rg " + cross + "f " + half + " gs 0 1 0 rg " + cross + "f", false, true) + " Do";
        }));
    }

    // -----------------------------------------------------------------------------------------------------------------
    //  Equal pages
    // -----------------------------------------------------------------------------------------------------------------

    static RasterTestPair createPair(QByteArray name, QString clauses, std::function<void(RasterTestPage&)> first, std::function<void(RasterTestPage&)> second, std::vector<QRectF> areas, bool isDrawnByNormalView)
    {
        RasterTestPair pair;
        pair.name = std::move(name);
        pair.clauses = std::move(clauses);
        pair.createFirst = page(std::move(first));
        pair.createSecond = page(std::move(second));
        pair.areas = std::move(areas);
        pair.isDrawnByNormalView = isDrawnByNormalView;
        return pair;
    }

    static std::vector<RasterTestPair> createPairs()
    {
        std::vector<RasterTestPair> pairs;

        // Objects in a group that has no effect. Its objects blend also with the page under the group.
        const QByteArray objects = "0.9 0.2 0.3 rg 20 40 100 100 re f ";
        pairs.push_back(createPair("equal-group-without-effect", "11.4.4 (NOTE 5)", [objects](RasterTestPage& p)
        {
            const QByteArray mode = p.addState("/BM /Multiply /ca 0.7");
            p.add("0.5 0.8 0.6 rg 0 0 200 90 re f " + p.addGroup(objects + mode + " gs 0.4 0.6 0.9 rg 60 60 120 120 re f", false, false) + " Do");
        }, [objects](RasterTestPage& p)
        {
            const QByteArray mode = p.addState("/BM /Multiply /ca 0.7");
            p.add("0.5 0.8 0.6 rg 0 0 200 90 re f " + objects + mode + " gs 0.4 0.6 0.9 rg 60 60 120 120 re f");
        }, { }, false));

        // A clip and the common area. All edges are on pixels, so the whole pictures are compared.
        pairs.push_back(createPair("equal-clip", "8.5.4", [](RasterTestPage& p) { p.add("20 40 100 120 re W n 60 20 120 100 re W n 0.2 0.5 0.8 rg 0 0 200 200 re f"); },
                                   [](RasterTestPage& p) { p.add("0.2 0.5 0.8 rg 60 40 60 80 re f"); }, { }, true));

        // A soft mask of a group and /SMask of an image with the same values
        pairs.push_back(createPair("equal-soft-mask", "11.6.5.1, 11.6.5.2", [](RasterTestPage& p)
        {
            const QByteArray group = p.addGroup("0.2 g 40 40 40 120 re f 0.6 g 80 40 40 120 re f 1 g 120 40 40 120 re f", true, false, "/DeviceGray");
            p.add("0.5 0.8 0.6 rg 0 0 200 100 re f " + p.addMaskState(p.createSoftMask("Luminosity", group)) + " gs 0.8 0.2 0.4 rg 40 40 120 120 re f");
        }, [](RasterTestPage& p)
        {
            const QByteArray mask = p.addImageObject(createColumns(120, 120, 8, "/DeviceGray", { { 51 }, { 153 }, { 255 } }));
            const QByteArray image = p.addImage(createColumns(120, 120, 8, "/DeviceRGB", { { 204, 51, 102 } }, "/SMask " + mask));
            p.add("0.5 0.8 0.6 rg 0 0 200 100 re f " + drawImage(image, QRectF(40, 40, 120, 120)));
        }, { QRectF(40, 40, 40, 60), QRectF(80, 40, 40, 60), QRectF(120, 40, 40, 60), QRectF(40, 100, 40, 60), QRectF(80, 100, 40, 60), QRectF(120, 100, 40, 60), QRectF(0, 0, 40, 200) }, false));

        // A tiling pattern and its cells painted one by one in one group
        const auto createCell = [](RasterTestPage& p) { return "0.9 0.3 0.4 rg 0 0 24 24 re f " + p.addState("/BM /Multiply /ca 0.5") + " gs 0.3 0.8 0.5 rg 8 8 24 24 re f "; };
        pairs.push_back(createPair("equal-tiling-pattern", "11.6.7 (NOTE 2)", [createCell](RasterTestPage& p)
        {
            const QByteArray pattern = p.addTilingPattern(createCell(p), QRectF(0, 0, 40, 40), 40, 40);
            p.add("0.7 0.8 0.9 rg 0 0 200 100 re f " + p.addState("/ca 0.6") + " gs /Pattern cs " + pattern + " scn 40 40 120 80 re f");
        }, [createCell](RasterTestPage& p)
        {
            QByteArray cells;
            for (int row = 1; row < 3; ++row)
            {
                for (int column = 1; column < 4; ++column)
                {
                    cells += "q 1 0 0 1 " + RasterTestPage::numbers({ 40.0 * column, 40.0 * row }) + " cm " + createCell(p) + "Q ";
                }
            }
            p.add("0.7 0.8 0.9 rg 0 0 200 100 re f " + p.addState("/ca 0.6") + " gs " + p.addGroup(cells, false, false) + " Do");
        }, { }, false));

        // An axial shading and stripes one unit wide with the color of their middle, t = (i + 0.5) / 160
        pairs.push_back(createPair("equal-axial-shading", "8.7.4.5.3", [](RasterTestPage& p)
        {
            p.add("20 40 160 120 re W n " + p.addShading("/ShadingType 2 /ColorSpace /DeviceRGB /Coords [20 0 180 0] /Function " + RasterTestPage::createExponentialFunction({ 0.1, 0.9, 0.2 }, { 0.9, 0.3, 1.0 })) + " sh");
        }, [](RasterTestPage& p)
        {
            for (int i = 0; i < 160; ++i)
            {
                const double t = (i + 0.5) / 160.0;
                p.add(RasterTestPage::numbers({ 0.1 + 0.8 * t, 0.9 - 0.6 * t, 0.2 + 0.8 * t }) + " rg " + RasterTestPage::numbers({ 20.0 + i, 40.0, 1.0, 120.0 }) + " re f");
            }
        }, { QRectF(20, 40, 160, 120) }, true));
        pairs.back().tolerance = 0.012;

        // An Indexed image, an image with /Decode and the images of the final colors
        pairs.push_back(createPair("equal-indexed-and-decode", "8.6.6.3, 8.9.5.2", [](RasterTestPage& p)
        {
            const QByteArray indexed = p.addImage(createColumns(80, 160, 4, RasterTestPage::createIndexed("/DeviceRGB", { 255, 0, 0, 0, 102, 204, 51, 204, 51 }, 3), { { 2 }, { 0 }, { 1 }, { 2 } }));
            const QByteArray decoded = p.addImage(createColumns(80, 160, 8, "/DeviceRGB", { { 255, 0, 51 }, { 0, 102, 255 } }, "/Decode [1 0 0 1 0.2 0.8]"));
            p.add(drawImage(indexed, QRectF(10, 20, 80, 160)) + drawImage(decoded, QRectF(110, 20, 80, 160)));
        }, [](RasterTestPage& p)
        {
            // The decoded values: 1 - 1 = 0, 0, 0.2 + 0.2 x 0.6 = 0.32 (81.6); 1, 0.4, 0.8 - in 16 bits
            const QByteArray first = p.addImage(createColumns(80, 160, 8, "/DeviceRGB", { { 51, 204, 51 }, { 255, 0, 0 }, { 0, 102, 204 }, { 51, 204, 51 } }));
            const QByteArray second = p.addImage(createColumns(80, 160, 16, "/DeviceRGB", { { 0, 0, 20971 }, { 65535, 26214, 52428 } }));
            p.add(drawImage(first, QRectF(10, 20, 80, 160)) + drawImage(second, QRectF(110, 20, 80, 160)));
        }, { }, true));

        // 16 and 8 bits of the same values (n x 257 and n)
        pairs.push_back(createPair("equal-16-bit-image", "8.9.5.1", [](RasterTestPage& p)
        {
            p.add(drawImage(p.addImage(createColumns(160, 160, 16, "/DeviceRGB", { { 257 * 10, 257 * 200, 257 * 90 }, { 257 * 255, 0, 257 * 33 } })), QRectF(20, 20, 160, 160)));
        }, [](RasterTestPage& p)
        {
            p.add(drawImage(p.addImage(createColumns(160, 160, 8, "/DeviceRGB", { { 10, 200, 90 }, { 255, 0, 33 } })), QRectF(20, 20, 160, 160)));
        }, { }, true));

        // One gs with all parameters and more gs with one parameter each, the mask first
        const QByteArray lower = "0.5 0.8 0.6 rg 0 0 200 100 re f ";
        const QByteArray upper = " gs 0.8 0.4 0.6 rg 40 40 120 120 re f";
        const auto createHalfMask = [](RasterTestPage& p) { return p.createSoftMask("Luminosity", p.addGroup("0.5 g 0 0 200 200 re f", true, false, "/DeviceGray")); };
        pairs.push_back(createPair("equal-states", "8.4.5, 11.6.5.1", [=](RasterTestPage& p) { p.add(lower + p.addState("/SMask " + createHalfMask(p) + " /BM /Multiply /ca 0.8 /CA 0.3") + upper); },
                                   [=](RasterTestPage& p) { p.add(lower + p.addState("/CA 0.3") + " gs " + p.addState("/ca 0.8") + " gs " + p.addState("/BM /Multiply") + " gs " + p.addState("/SMask " + createHalfMask(p)) + upper); }, { }, false));

        // Content under cm and content with the computed coordinates: x' = 2 x + 20, y' = 1.5 y + 30
        pairs.push_back(createPair("equal-matrix", "8.3.4", [](RasterTestPage& p) { p.add("2 0 0 1.5 20 30 cm 0.2 0.6 0.4 rg 10 20 30 40 re f 0.9 0.3 0.1 rg 30 40 40 40 re f"); },
                                   [](RasterTestPage& p) { p.add("0.2 0.6 0.4 rg 40 60 60 60 re f 0.9 0.3 0.1 rg 80 90 80 60 re f"); }, { }, true));

        // /Rotate 90 turns the page clockwise: the point (x, y) of a square page is seen where (y, 200 - x) is on a page
        // that is not rotated
        const QByteArray picture = "0.2 0.6 0.4 rg 20 30 100 40 re f 0.9 0.3 0.1 rg 60 50 40 120 re f";
        pairs.push_back(createPair("equal-rotated-page", "7.7.3.3 (Table 31)", [picture](RasterTestPage& p) { p.setPageEntries("/Rotate 90"); p.add(picture); },
                                   [picture](RasterTestPage& p) { p.add("0 -1 1 0 0 200 cm " + picture); }, { }, true));
        return pairs;
    }

    static Cases createCases()
    {
        Cases cases;
        addDefects1To9(cases);
        addDefects10To16(cases);
        addDefects17To27(cases);
        addModel(cases);
        addSoftMasks(cases);
        addImplicitGroups(cases);
        addInks(cases);
        addGhent(cases);
        addSelfChecking(cases);
        return cases;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Catalog
// ---------------------------------------------------------------------------------------------------------------------

QString RasterTestCase::check(const RasterTestDrawer& drawer) const
{
    const pdf::PDFDocument document = createDocument();
    const RasterTestImage image = drawer.draw(document, 0, options);
    QString text = RasterTestComparison::compareAreas(image, document.getCatalog()->getPage(0), areas, tolerance);
    if (text.isEmpty() && !isErrorAllowed && !image.errors.isEmpty())
    {
        text = "Rendering errors: " + image.errors.join("; ");
    }
    return text.isEmpty() ? QString() : QString("%1, %2 (%3): %4").arg(QString::fromLatin1(name), drawer.getName(), clauses, text);
}

QString RasterTestPair::check(const RasterTestDrawer& drawer) const
{
    const pdf::PDFDocument first = createFirst();
    const pdf::PDFDocument second = createSecond();
    const RasterTestImage firstImage = drawer.draw(first, 0, options);
    const RasterTestImage secondImage = drawer.draw(second, 0, options);
    const QString text = RasterTestComparison::compareImages(firstImage, secondImage, second.getCatalog()->getPage(0), areas, tolerance);
    return text.isEmpty() ? QString() : QString("%1, %2 (%3): %4").arg(QString::fromLatin1(name), drawer.getName(), clauses, text);
}

const std::vector<RasterTestCase>& RasterTestCatalog::getCases()
{
    static const std::vector<RasterTestCase> cases = RasterTestCaseFactory::createCases();
    return cases;
}

const std::vector<RasterTestPair>& RasterTestCatalog::getPairs()
{
    static const std::vector<RasterTestPair> pairs = RasterTestCaseFactory::createPairs();
    return pairs;
}

const RasterTestCase& RasterTestCatalog::getCase(const QByteArray& name)
{
    const std::vector<RasterTestCase>& cases = getCases();
    const auto it = std::find_if(cases.cbegin(), cases.cend(), [&name](const RasterTestCase& testCase) { return testCase.name == name; });
    if (it == cases.cend())
    {
        throw std::invalid_argument("unknown case of the catalog");
    }
    return *it;
}

QStringList RasterTestCatalog::getRequiredTopics()
{
    QStringList topics;
    for (int i = 1; i <= 27; ++i)
    {
        topics << QString("defect %1").arg(i);
    }
    topics << "model Element" << "model Shape and opacity" << "model AIS" << "model Isolated group" << "model Non-isolated group" << "model Knockout group" << "model Page group"
           << "model Group as an element" << "model Blending space" << "model Subtractive colors" << "model Soft mask" << "model Image masks" << "model Text knockout"
           << "model B and text modes 2, 6" << "model Tiling pattern" << "model Shading pattern" << "model Spot inks" << "model Overprint" << "model Conversions";
    for (const char* patch : { "1.0", "1.1", "2.0", "3.0", "3.1", "4.0", "4.1", "6.0", "6.1", "8.0", "8.1", "8.2", "12.0", "13.0", "13.2", "13.3", "15.0", "15.1", "15.2", "16.0", "16.1", "16.1 (ICC)", "16.2", "16.4",
                               "16.6", "16.7", "16.8", "16.9", "16.10", "16.11", "17.3", "18.0", "18.1", "18.2", "18.3", "18.4", "19.0", "19.1", "19.2", "20.5", "20.6", "22.0", "22.1", "23.0" })
    {
        topics << QString("ghent %1").arg(patch);
    }
    return topics;
}

QStringList RasterTestCatalog::getExcludedTopics()
{
    return { "ghent 5.0, 5.1, 5.2, 9.0, 9.1: fonts and their substitution, not a matter of the renderer",
             "ghent 17.0, 17.2: the decoder of JPEG 2000, it has tests of its own; the renderer is tested from the decoded image on" };
}

}   // namespace pdftest
