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


#ifndef RASTERTESTSCENE_H
#define RASTERTESTSCENE_H

// The description of a synthetic page made of rectangles (roadmap/transparency-renderer-speed.md, chapter 7, "Computed
// pages" and "Random pages"). One description gives
//  - the page (RasterScene::createPage, by RasterTestPage), and
//  - the elements at a point of the page for the reference compositor (RasterScene::getElements), so also the expected
//    color of every area between the edges of the rectangles (RasterScene::getAreas).
//
// RasterSceneGenerator makes random scenes from a seed, RasterSceneReducer makes a failing scene smaller.
//
// All coordinates are those of the content stream that the object is in: the page [0 0 200 200], a form with its /Matrix, a
// cell of a pattern. The matrices keep the rectangles parallel to the axes. An edge of any rectangle divides the page into
// areas; the middle of an area is far enough from every edge.

#include "rastertestpages.h"
#include "rastertestreference.h"

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <utility>
#include <vector>

namespace pdftest
{

struct RasterSceneMask;

/// The parameters of the graphics state of one node. All of them are written to the page, so nothing is inherited.
struct RasterSceneState
{
    RasterBlendMode blendMode = RasterBlendMode::Normal;
    double fillAlpha = 1.0;
    double strokeAlpha = 1.0;
    bool isAlphaShape = false;
    std::shared_ptr<const RasterSceneMask> softMask;
    bool isFillOverprint = false;
    bool isStrokeOverprint = false;
    int overprintMode = 0;

    /// The clipping paths, each is a rectangle; the clip is their intersection
    std::vector<QRectF> clips;
};

/// One object of a scene
struct RasterSceneNode
{
    enum class Type
    {
        Fill,               ///< All rectangles in one path (nonzero rule, so an overlap is painted once), colors[0]
        Stroke,             ///< The stroke of the rectangles (lineWidth), colors[0]
        FillStroke,         ///< The operator B: the fill colors[0], the stroke colors[1]
        Text,               ///< One text object: every rectangle is one glyph of a Type 3 font, with a color of its own
        Shading,            ///< The operator sh with a constant color colors[0] in the rectangle rects[0]. With colors[1] the rectangle is /BBox of the shading and the color its /Background, which sh ignores.
        ShadingPattern,     ///< A fill of rects[0] by a shading of the area rects[1], colors[0], with the optional /Background colors[1]
        TilingPattern,      ///< A fill of rects[0] by a pattern: the cell is rects[1], repeated by step, the children are in the coordinates of the cell
        Image,              ///< An image of rects[0], divided into equal columns, one for each color; imageMask has one value for each column
        Stencil,            ///< A stencil mask of rects[0] painted by colors[0]; imageMask has 1 for a painted column, else 0
        Form,               ///< A form without a group
        Group               ///< A transparency group
    };

    /// What is painted by a pattern: rects[0] is filled or stroked (lineWidth), or it is one glyph
    enum class Paint
    {
        Fill,
        Stroke,
        Text
    };

    Type type = Type::Fill;
    RasterSceneState state;
    std::vector<QRectF> rects;
    std::vector<RasterSourceColor> colors;
    double lineWidth = 8.0;

    /// /SMask of an image, one value for each column; empty = none
    std::vector<double> imageMask;

    /// /SMask has only one sample for each column, the image one for each unit of the page
    bool isCoarseMask = false;

    /// The object painted by a pattern
    Paint paint = Paint::Fill;

    /// /XStep and /YStep of a tiling pattern, at least the size of the cell, or negative; 0 = the size of the cell
    QSizeF step = QSizeF(0.0, 0.0);

    /// /Matrix of a form, of a group or of a pattern
    QTransform matrix;

    /// /BBox of a form or of a group in its own coordinates; empty = everything
    std::optional<QRectF> box;

    /// /TK of a text object
    bool isTextKnockout = true;

    bool isIsolated = false;
    bool isKnockout = false;
    std::optional<RasterColorSpace> colorSpace;
    std::vector<RasterSceneNode> children;

    // Short ways to write a node

    static RasterSceneNode fill(QRectF rect, RasterSourceColor color, RasterSceneState state = RasterSceneState());
    static RasterSceneNode stroke(QRectF rect, double lineWidth, RasterSourceColor color, RasterSceneState state = RasterSceneState());
    static RasterSceneNode fillStroke(QRectF rect, double lineWidth, RasterSourceColor fillColor, RasterSourceColor strokeColor, RasterSceneState state = RasterSceneState());
    static RasterSceneNode text(std::vector<QRectF> glyphs, std::vector<RasterSourceColor> colors, RasterSceneState state = RasterSceneState(), bool isKnockout = true);
    static RasterSceneNode image(QRectF rect, std::vector<RasterSourceColor> columns, std::vector<double> mask = { }, RasterSceneState state = RasterSceneState());
    static RasterSceneNode shading(QRectF rect, RasterSourceColor color, RasterSceneState state = RasterSceneState());
    static RasterSceneNode shadingPattern(QRectF rect, QRectF shadingRect, RasterSourceColor color, std::optional<RasterSourceColor> background, RasterSceneState state = RasterSceneState());
    static RasterSceneNode tilingPattern(QRectF rect, QRectF cell, std::vector<RasterSceneNode> children, RasterSceneState state = RasterSceneState());
    static RasterSceneNode group(bool isIsolated, bool isKnockout, std::vector<RasterSceneNode> children, RasterSceneState state = RasterSceneState(), std::optional<RasterColorSpace> colorSpace = std::nullopt);
    static RasterSceneNode form(std::vector<RasterSceneNode> children, RasterSceneState state = RasterSceneState());
    static RasterSceneNode stencil(QRectF rect, std::vector<double> columns, RasterSourceColor color, RasterSceneState state = RasterSceneState());

    /// The node with /Matrix and /BBox
    RasterSceneNode with(const QTransform& nodeMatrix, std::optional<QRectF> nodeBox = std::nullopt) const;
};

/// A soft mask dictionary of a scene
struct RasterSceneMask
{
    RasterReferenceMask::Type type = RasterReferenceMask::Type::Luminosity;

    /// The node of the type Group with a color space, also with /Matrix and /BBox; its state is not used
    RasterSceneNode group;

    /// /BC; empty = none
    RasterColorValues backdrop;

    /// /TR as the linear function c0 + x (c1 - c0)
    std::optional<std::pair<double, double>> transfer;
};

/// A page made of rectangles
struct RasterScene
{
    static constexpr double PAGE_SIZE = 200.0;
    static constexpr double MINIMUM_AREA_SIZE = 4.0;

    /// The space of the page group; always written to the page
    RasterColorSpace pageSpace;

    /// /K of the page group
    bool isPageKnockout = false;

    /// The parameters with their initial values are not written, where they have these values already: all of them on the
    /// page, only the blend mode, the alpha constants and the soft mask in a group, in a mask and in a cell of a pattern
    /// (11.6.6, 11.6.7: AIS, the overprint and the others are inherited). In a form everything is written.
    bool isInitialStateOmitted = false;

    std::vector<RasterSceneNode> children;

    /// An ink of the scenes: its color for the tint 1 in DeviceCMYK (the alternate space of its Separation and DeviceN
    /// spaces). The names are Orange, Lime, Violet and Silver, and Red, Green, Blue: inks with the names of the additive
    /// primaries.
    static RasterColorValues getInkColor(const QByteArray& name);

    /// A color of one ink; \p name can be also a process colorant, All and None
    static RasterSourceColor separation(const QByteArray& name, double tint) { return deviceN({ { name, tint } }); }

    /// A color of more inks, the alternate color is the sum of the inks (at most 1)
    static RasterSourceColor deviceN(std::vector<std::pair<QByteArray, double>> colorants);

    /// The profiles of the CIE-based spaces: "gray", "rgb" and "cmyk" are the profiles of RasterTestProfiles (gamma 1)
    static QByteArray createProfile(const RasterColorSpace& space);

    /// The conversion on a page with profiles (RasterTestDrawOptions::ColorManagement::LittleCms) by LittleCMS directly, in floats without its
    /// tables and its cache. The device spaces have the profiles of the color management: sRGB, a gray of the gamma 2.2 with the white of 6500 K,
    /// and "cmyk". DeviceGray is only the black ink (10.4.2.3).
    static RasterColorValues convertByProfiles(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to);

    /// The luminosity of a color of a space with a profile: Y of its XYZ in the connection space of the profiles (11.5.3), by LittleCMS too
    static double getProfileLuminosity(const RasterColorValues& values, const RasterColorSpace& space);

    /// The spot inks used by the scene in the order of their first use, without the process colorants
    std::vector<QByteArray> getInks() const;

    /// The content of the page
    void writePage(RasterTestPage& page) const;
    pdf::PDFDocument createPage() const;

    /// The elements of the page group at the point
    std::vector<RasterReferenceElement> getElements(QPointF point) const;

    /// The areas between all edges, each with its expected colors. The edges have to be at least MINIMUM_AREA_SIZE
    /// apart (else an exception), so that every area has pixels inside.
    /// \param inks The available spot inks for the result of the page group; the color on the paper is computed without
    ///             any, because an additive device shows the alternate color (8.6.6.4)
    /// An area whose result is ill-conditioned is marked (RasterTestArea::isIllConditioned).
    std::vector<RasterTestArea> getAreas(const std::vector<QByteArray>& inks) const;

    /// The areas with all inks of the scene (getInks)
    std::vector<RasterTestArea> getAreas() const { return getAreas(getInks()); }

    /// A readable description, one line for each node
    QString toString() const;

    /// The number of the nodes (without those of the masks)
    size_t getNodeCount() const;

    /// The reference compositor for the scene
    RasterReferenceCompositor createCompositor(const std::vector<QByteArray>& inks) const;
};

/// What a random scene may contain
struct RasterSceneOptions
{
    RasterColorSpace pageSpace = RasterColorSpace::rgb();

    int maximumDepth = 3;           ///< Nesting of groups
    int maximumChildren = 4;        ///< Objects in one group
    int inkCount = 0;               ///< Spot inks, 0 to 4

    bool isAlpha = true;
    bool isAlphaShape = true;       ///< AIS
    bool isBlendMode = true;
    bool isSoftMask = true;
    bool isClip = true;
    bool isGroup = true;
    bool isGroupColorSpace = true;  ///< /CS of groups other than that of the page, also of non-isolated ones, which ignore it
    bool isMatrix = true;           ///< /Matrix and /BBox of forms, groups and patterns, steps of patterns
    bool isText = true;
    bool isStroke = true;
    bool isPattern = true;
    bool isShading = true;          ///< Also shading patterns, needs isPattern
    bool isImage = true;
    bool isOverprint = false;

    /// Everything of the model for the page space with \p inkCount inks
    static RasterSceneOptions complete(RasterColorSpace pageSpace, int inkCount);

    /// What the normal view draws exactly: opaque fills and strokes, clips, forms, opaque text, images, stencil masks and
    /// tiling patterns in DeviceRGB, Normal fills with an alpha (no other object with an alpha)
    static RasterSceneOptions simple();

    /// The options of the random pages that a transparency renderer has to draw: all three process spaces, with and
    /// without spot inks, and pages with a profile, where a device space of the same kind is the space of the profile
    static const std::vector<RasterSceneOptions>& getRandomSets();
};

/// Random scenes. The same seed gives the same scene on every platform (no distribution of the standard library).
class RasterSceneGenerator
{
public:
    RasterSceneGenerator(quint64 seed, RasterSceneOptions options);

    RasterScene create();

private:
    int getInteger(int maximum);            ///< 0 ... maximum - 1
    bool isChance(int percent) { return getInteger(100) < percent; }
    double getAlpha();
    QRectF getRect(const QRectF& area);
    QTransform getMatrix();
    RasterBlendMode getBlendMode();
    std::vector<double> getColumns(int count, bool isStencil);

    /// Another color of the same space, for /Background
    RasterSourceColor getBackground(RasterSourceColor color);
    RasterSourceColor getColor(const RasterColorSpace& space, bool isSpotAllowed);
    RasterSceneState getState(const QRectF& area, int depth, bool isMaskAllowed);
    RasterSceneNode getNode(const QRectF& area, const RasterColorSpace& space, int depth, bool isMaskContent);
    std::shared_ptr<const RasterSceneMask> getMask(const QRectF& area, int depth);

    std::mt19937_64 m_generator;
    RasterSceneOptions m_options;
    std::vector<QByteArray> m_inks;
};

/// Makes a failing scene smaller, as long as it still fails
class RasterSceneReducer
{
public:
    RasterSceneReducer() = delete;

    using IsFailing = std::function<bool(const RasterScene&)>;

    /// \param scene A failing scene
    /// \param isFailing The check of a scene
    /// \param maximumChecks The limit of the number of the checks
    static RasterScene reduce(RasterScene scene, const IsFailing& isFailing, int maximumChecks = 2000);
};

/// The runs of random pages
class RasterRandomPages
{
public:
    RasterRandomPages() = delete;

    /// The number of the random pages of a test: \p defaultCount, or the variable PDF4QT_RASTER_RANDOM_COUNT
    static int getCount(int defaultCount);

    /// The first seed: \p defaultSeed, or the variable PDF4QT_RASTER_RANDOM_SEED (a number, or "time")
    static quint64 getFirstSeed(quint64 defaultSeed);

    /// Checks one page: returns an empty text for a success, else the reason
    using Check = std::function<QString(const RasterScene&)>;

    /// Draws the page of the scene and compares its areas with \p tolerance. A rendering error is a failure. The colors on
    /// the paper of a page with a profile are less exact (the tables of the profile).
    static QString checkScene(const RasterScene& scene, const RasterTestDrawer& drawer, double tolerance);

    /// Checks \p count random pages of every set of RasterSceneOptions::getRandomSets by the drawer
    static QString runSets(quint64 firstSeed, int count, const RasterTestDrawer& drawer, double tolerance);

    /// Checks the random pages of the seeds firstSeed, firstSeed + 1, ... The first failing one is reduced; the result
    /// is its seed, the reason and the content of the reduced page. Empty = all pages passed.
    static QString run(quint64 firstSeed, int count, const RasterSceneOptions& options, const Check& check);
};

}   // namespace pdftest

#endif // RASTERTESTSCENE_H
