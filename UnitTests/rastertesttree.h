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

#ifndef RASTERTESTTREE_H
#define RASTERTESTTREE_H

// Trees of groups given directly as a pdf::PDFRasterScene, without a page, its content stream and the recorder, for the tests of the
// compositor (roadmap/transparency-renderer-speed.md, chapters 3 and 4). One description gives
//  - the scene (RasterTestTree::createScene), and
//  - the elements at one pixel for the reference compositor (RasterTestTree::getElements).
//
// The picture has the units of pixels and y goes down. All shapes are rectangles, their edges can be anywhere in a pixel: the coverage
// of a pixel is the area computed here, so the shapes are fractional too.

#include "pdfrasterdrawlist.h"
#include "pdfrasterscene.h"
#include "rastertestreference.h"

#include <QRectF>
#include <QSize>
#include <QString>

#include <memory>
#include <optional>
#include <random>
#include <utility>
#include <vector>

namespace pdftest
{

struct RasterTestTreeMask;
struct RasterTestTreeTiling;

struct RasterTestTreeNode
{
    enum class Type
    {
        Fill,
        Stroke,         ///< The stroke of rects[0]
        FillStroke,     ///< The operator B: rects[0] filled by color and stroked by strokeColor
        Text,           ///< Every rectangle is a glyph, filled by color
        TextStroke,     ///< The same in the text rendering mode 1
        TextFillStroke, ///< The same in the text rendering mode 2
        Group
    };

    Type type = Type::Fill;
    std::vector<QRectF> rects;
    double lineWidth = 2.0;
    RasterSourceColor color = RasterSourceColor::gray(0.0);
    RasterSourceColor strokeColor = RasterSourceColor::gray(0.0);

    RasterBlendMode blendMode = RasterBlendMode::Normal;
    double fillAlpha = 1.0;
    double strokeAlpha = 1.0;
    bool isAlphaShape = false;
    bool isFillOverprint = false;
    bool isStrokeOverprint = false;
    int overprintMode = 0;
    std::optional<QRectF> clip;

    /// The soft mask RasterTestTree::getMaskValue
    bool isMasked = false;

    /// A soft mask made from a group, in place of the other one
    std::shared_ptr<const RasterTestTreeMask> softMask;

    /// The fill, or the only paint of the object, is this tiling pattern in place of the color
    std::shared_ptr<const RasterTestTreeTiling> tiling;

    /// Painted by RasterTestTree::getSourceColor in place of the color (also the stroke): a color that changes with the
    /// pixel, as those of images and shadings. Its shape and its opacity can change too.
    bool isSource = false;
    bool isStrokeSource = true;         ///< B: false = only the fill is painted by the source, the stroke by its color
    bool isSourceShape = false;
    bool isSourceOpacity = false;       ///< As /SMask of an image
    bool isSourceAlpha = false;         ///< Object alpha, as a tiling pattern
    bool isSourceInk = false;           ///< The source has the first spot ink, if the tree has one, else the process components

    bool isTextKnockout = true;

    /// Fill: rects[0] is the area of a stencil mask that paints everything. Its sides are rounded as those of an image.
    bool isImage = false;

    bool isIsolated = false;
    bool isKnockout = false;
    std::optional<RasterColorSpace::Model> colorSpace;
    std::vector<RasterTestTreeNode> children;

    static RasterTestTreeNode fill(QRectF rect, RasterSourceColor color, RasterBlendMode blendMode = RasterBlendMode::Normal, double alpha = 1.0);
    static RasterTestTreeNode fillStroke(QRectF rect, double lineWidth, RasterSourceColor color, RasterSourceColor strokeColor);
    static RasterTestTreeNode text(std::vector<QRectF> glyphs, RasterSourceColor color, bool isTextKnockout = true);
    static RasterTestTreeNode group(bool isIsolated, bool isKnockout, std::vector<RasterTestTreeNode> children);

    RasterTestTreeNode withAlpha(double alpha, bool isShape = false) const;
    RasterTestTreeNode withMode(RasterBlendMode mode) const;
    RasterTestTreeNode withClip(QRectF rect) const;
    RasterTestTreeNode withSpace(RasterColorSpace::Model model) const;
    RasterTestTreeNode withOverprint(int mode = 0) const;
    RasterTestTreeNode withMask() const;
    RasterTestTreeNode withMask(RasterTestTreeMask newMask) const;
    RasterTestTreeNode withTiling(RasterTestTreeTiling newTiling) const;
    RasterTestTreeNode withSource(bool isShape, bool isOpacity, bool isAlpha = false) const;
    RasterTestTreeNode asImage() const;
};

/// Soft mask of the graphic state (11.6.5.1)
struct RasterTestTreeMask
{
    bool isLuminosity = true;
    RasterTestTreeNode group;                               ///< Its parameters of a painted group are not used
    std::vector<double> backdrop;                           ///< /BC, empty = black
    std::optional<std::pair<double, double>> transfer;      ///< /TR, the linear function with these values for 0 and 1
};

/// Tiling pattern (11.6.7). The pattern matrix is a translation, so the space of the pattern has pixels too.
struct RasterTestTreeTiling
{
    QRectF box;
    double xStep = 1.0;
    double yStep = 1.0;
    QPointF origin;
    std::vector<RasterTestTreeNode> children;
};

struct RasterTestTree
{
    QSize size = QSize(16, 6);
    RasterColorSpace::Model pageSpace = RasterColorSpace::Model::RGB;
    bool isPageKnockout = false;
    std::vector<QByteArray> spotInks;   ///< Inks of the output
    std::vector<RasterTestTreeNode> children;

    pdf::PDFRasterScene createScene() const;

    /// The elements of the page group at the pixel
    std::vector<RasterReferenceElement> getElements(int x, int y) const;

    /// The result of the page group at the pixel by the reference compositor
    RasterReferenceCompositor::Result getExpected(int x, int y) const;

    /// Settings of the draw list with the simple conversions between the device spaces, and with the sources of colors and the mask of
    /// the trees
    pdf::PDFRasterDrawListSettings createSettings() const;

    /// Result of a drawing: rows, pixels, the components as PDF writes them, the tints of the spot inks and the alpha
    struct Image
    {
        int channelCount = 0;
        std::vector<float> values;
        QList<pdf::PDFRenderError> errors;
    };

    /// Draws the tree
    Image draw(const pdf::PDFRasterDrawListSettings& settings) const;

    /// Compares the picture with the reference compositor. The tolerance is that of a color times its alpha. An empty text is a success.
    QString compare(const Image& image, double tolerance) const;

    /// The same, \p expectedPixels are the results of the reference compositor for the pixels of this tree. The empty ones are computed.
    QString compare(const Image& image, double tolerance, std::vector<std::optional<RasterReferenceCompositor::Result>>& expectedPixels) const;

    /// Draws the tree and compares it. An empty text is a success.
    QString check(const pdf::PDFRasterDrawListSettings& settings, double tolerance) const;
    QString check(const pdf::PDFRasterDrawListSettings& settings, double tolerance, std::vector<std::optional<RasterReferenceCompositor::Result>>& expectedPixels) const;

    /// Leaves out nodes and their parameters, as long as the check fails
    RasterTestTree reduce(const pdf::PDFRasterDrawListSettings& settings, double tolerance) const;

    QString toString() const;

    static pdf::BlendMode getBlendMode(RasterBlendMode blendMode);
    static pdf::PDFColorSpacePointer createSpace(RasterColorSpace::Model model);

    /// The space of a color: also a Separation or a DeviceN space, whose tint transformation always gives the alternate color of this color
    static pdf::PDFColorSpacePointer createSpace(const RasterSourceColor& color);

    /// The components of the color in its space
    static pdf::PDFRasterColor createColor(const RasterSourceColor& color);
    static pdf::PDFRasterGeometryPointer createGeometry(const std::vector<QRectF>& rects);

    // The source of the colors and the mask at a pixel

    static double getMaskValue(int x, int y) { return ((3 * x + 5 * y) % 9) / 8.0; }
    static double getSourceShape(int x, int y) { return ((x + 2 * y) % 5) / 4.0; }
    static double getSourceOpacity(int x, int y) { return ((2 * x + y) % 4 + 1) / 4.0; }

    /// The object alpha of the source divided by its shape
    static double getSourceAlpha(int x, int y) { return ((x + y) % 3 + 1) / 4.0; }
    static RasterSourceColor getSourceColor(RasterColorSpace::Model model, int x, int y);

    /// The tint of a source with a spot ink
    static double getSourceTint(int x, int y) { return ((x + 3 * y) % 11) / 10.0; }

    /// The area of the pixel inside of the rectangle
    static double getCoverage(const QRectF& rect, int x, int y);
};

/// Random trees, also with spot inks and overprint; a seed gives the same tree on every platform
class RasterTestTreeGenerator
{
public:
    explicit RasterTestTreeGenerator(quint64 seed) : m_generator(seed) { }

    /// Uses also soft masks and tiling patterns made from groups. The trees without them are not changed by it.
    /// \param isFractional The cells are at any part of a pixel. The box cuts their content, or it is smaller than a pixel, and images fill it.
    void setNested(bool isMask, bool isTiling, bool isFractional = false)
    {
        m_isMask = isMask;
        m_isTiling = isTiling;
        m_isFractional = isFractional;
    }

    /// The boxes of the cells are often a little larger than the steps, as from rounded numbers. Only with setNested.
    void setStrips(bool isStrip) { m_isStrip = isStrip; }

    /// \param pageSpace Space of the page
    /// \param size Size of the picture
    /// \param maximumDepth Nesting of the groups
    /// \param maximumChildren Elements of a group
    RasterTestTree create(RasterColorSpace::Model pageSpace, QSize size, int maximumDepth, int maximumChildren);

private:
    int getInteger(int maximum) { return int(m_generator() % quint64(maximum)); }
    bool isChance(int percent) { return getInteger(100) < percent; }
    double getValue() { return getInteger(4) == 0 ? double(getInteger(2)) : getInteger(1001) / 1000.0; }
    QRectF getRect(QSize size);
    RasterSourceColor getColor();
    RasterTestTreeNode createNode(QSize size, int depth, int maximumChildren);
    std::vector<RasterTestTreeNode> createNodes(QSize size, int depth, int maximumChildren);
    RasterTestTreeMask createMask(QSize size, int depth, int maximumChildren);
    RasterTestTreeTiling createTiling(QSize size, int depth, int maximumChildren);

    /// A cell of any size at any part of a pixel, whose content goes to the sides of the box and over them
    RasterTestTreeTiling createCutTiling(QSize size, int depth, int maximumChildren);

    std::mt19937_64 m_generator;
    std::vector<QByteArray> m_spotInks;
    bool m_isMask = false;
    bool m_isTiling = false;
    bool m_isFractional = false;
    bool m_isStrip = false;
    int m_nesting = 0;          ///< Masks and patterns around the node
};

}   // namespace pdftest

#endif // RASTERTESTTREE_H
