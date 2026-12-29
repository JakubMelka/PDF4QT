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

#include <optional>
#include <random>
#include <vector>

namespace pdftest
{

struct RasterTestTreeNode
{
    enum class Type
    {
        Fill,
        Stroke,         ///< The stroke of rects[0]
        FillStroke,     ///< The operator B: rects[0] filled by color and stroked by strokeColor
        Text,           ///< Every rectangle is a glyph, filled by color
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
    bool isOverprint = false;           ///< Both OP and op
    std::optional<QRectF> clip;

    bool isTextKnockout = true;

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
};

struct RasterTestTree
{
    QSize size = QSize(16, 6);
    RasterColorSpace::Model pageSpace = RasterColorSpace::Model::RGB;
    bool isPageKnockout = false;
    std::vector<RasterTestTreeNode> children;

    pdf::PDFRasterScene createScene() const;

    /// The elements of the page group at the pixel
    std::vector<RasterReferenceElement> getElements(int x, int y) const;

    /// The result of the page group at the pixel by the reference compositor
    RasterReferenceCompositor::Result getExpected(int x, int y) const;

    /// Settings of the draw list with the simple conversions between the device spaces
    pdf::PDFRasterDrawListSettings createSettings() const;

    /// Result of a drawing: rows, pixels, the components as PDF writes them and the alpha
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

    /// Draws the tree and compares it. An empty text is a success.
    QString check(const pdf::PDFRasterDrawListSettings& settings, double tolerance) const;

    /// Leaves out nodes, as long as the check fails
    RasterTestTree reduce(const pdf::PDFRasterDrawListSettings& settings, double tolerance) const;

    QString toString() const;

    static pdf::BlendMode getBlendMode(RasterBlendMode blendMode);
    static pdf::PDFColorSpacePointer createSpace(RasterColorSpace::Model model);
    static pdf::PDFRasterGeometryPointer createGeometry(const std::vector<QRectF>& rects);

    /// The area of the pixel inside of the rectangle
    static double getCoverage(const QRectF& rect, int x, int y);
};

/// Random trees; a seed gives the same tree on every platform
class RasterTestTreeGenerator
{
public:
    explicit RasterTestTreeGenerator(quint64 seed) : m_generator(seed) { }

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

    std::mt19937_64 m_generator;
};

}   // namespace pdftest

#endif // RASTERTESTTREE_H
