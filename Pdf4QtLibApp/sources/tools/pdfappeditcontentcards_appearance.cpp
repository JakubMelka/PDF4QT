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

#include "pdfappeditcontentcards_appearance.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_color.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfapplocale.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_eyedropper.h"
#include "pdfappeditcontenttools_shapes.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfcomponentsections.h"
#include "pdfcontentcolor.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_color.h"
#include "pdfcontentdisplay.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentjson.h"
#include "pdfcontentoperation.h"
#include "pdfcontentstate.h"
#include "pdfdeferreddeletion.h"
#include "pdfexception.h"
#include "pdffluentwidgets.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMenu>
#include <QStandardItemModel>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <typeinfo>
#include <utility>

namespace pdf
{

// Edit Content, stage E1, package P13: the cards Fill and stroke (the device color spaces) and Transparency
// (the frames -path-selected, -fill-and-stroke, -color-cmyk, -transparency, -multi-selected).

/// A color of a paint as the content sets it (never converted): the color space, its
/// components and the display color
class PDFAppEditContentPaintColor
{
public:
    QByteArray space;                   ///< "DeviceGray", "DeviceRGB", "DeviceCMYK", the family of another space ("ICCBased", "Separation", "Pattern"), "Other" for a space, which is not known
    std::vector<PDFReal> components;    ///< The operands of the color (the components of a device space, the tint of a Separation, ...); empty for a pattern
    QColor color;                       ///< The display color
    QString name;                       ///< The name of a standard color as the annotation tools say it ("Red", translated); empty for a color of the page
    PDFObject spaceObject;              ///< Stage E4: the color space object of cs / CS as the resources have it (a reference or a direct array); null for a device space
    bool isInherited = false;           ///< Stage E4: the color is not set inside of the form or the pattern cell (the one of the place of the use, contract 3 of pdfcontentcommands_color.h)

    bool isDevice() const { return space == "DeviceGray" || space == "DeviceRGB" || space == "DeviceCMYK"; }

    /// The same color of the content (the display color and the name are not compared: they follow from the rest); a
    /// space of the document by its object
    bool operator==(const PDFAppEditContentPaintColor& other) const
    {
        const bool isSameSpace = (!spaceObject.isNull() || !other.spaceObject.isNull()) ? spaceObject == other.spaceObject : space == other.space;
        return isSameSpace && components == other.components && isInherited == other.isInherited;
    }
};

/// Stage E4: the color space of a paint for the combo box (a device space by its name, a space of the document by its
/// object)
class PDFAppEditContentPaintSpace
{
public:
    QByteArray space;           ///< As PDFAppEditContentPaintColor::space
    PDFObject spaceObject;      ///< As PDFAppEditContentPaintColor::spaceObject
    bool isInherited = false;

    bool operator==(const PDFAppEditContentPaintSpace& other) const
    {
        const bool isSameSpace = (!spaceObject.isNull() || !other.spaceObject.isNull()) ? spaceObject == other.spaceObject : space == other.space;
        return isSameSpace && isInherited == other.isInherited;
    }
};

/// Helpers of the appearance cards
class PDFAppEditContentAppearanceHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentAppearanceHelper)

public:
    PDFAppEditContentAppearanceHelper() = delete;

    /// Most swatches of a line of a row (-color-cmyk: seven colors and the eyedropper) and the most colors of the page
    /// a row shows
    static constexpr int SWATCH_COUNT = 7;

    /// The lines of the swatches of a row: the colors of the page, then the standard colors (the eyedropper stands in
    /// front of the first line, the second line starts under the first swatch)
    static constexpr int SWATCH_LINES = 2;

    /// The standard colors of the swatches: the palette of the annotation tools for a row inline in a panel (black,
    /// white, red, orange, yellow, green, blue - PDFColorSwatchRow, Option::Inline; their canonical values and their
    /// names) in DeviceRGB, each component its 8-bit value / 255
    static std::vector<PDFAppEditContentPaintColor> getStandardColors()
    {
        std::vector<PDFAppEditContentPaintColor> colors;
        for (const PDFColorSwatchRow::Entry& entry : PDFColorSwatchRow::getAnnotationColors(PDFColorSwatchRow::Option::Inline))
        {
            if (!entry.canonicalColor.isValid())
            {
                continue;
            }
            PDFAppEditContentPaintColor color;
            color.space = "DeviceRGB";
            color.components = { entry.canonicalColor.red() / 255.0, entry.canonicalColor.green() / 255.0, entry.canonicalColor.blue() / 255.0 };
            color.color = entry.canonicalColor;
            color.name = entry.name;
            colors.push_back(std::move(color));
        }
        return colors;
    }

    /// The swatches of a row: the colors of the page in their order, then the standard colors, which do not look as one
    /// of them (another display color), at most SWATCH_COUNT x SWATCH_LINES
    static std::vector<PDFAppEditContentPaintColor> getSwatchColors(const std::vector<PDFAppEditContentPaintColor>& pageColors)
    {
        const size_t maximum = size_t(SWATCH_COUNT * SWATCH_LINES);
        std::vector<PDFAppEditContentPaintColor> colors(pageColors.cbegin(), pageColors.cbegin() + qsizetype(std::min(pageColors.size(), maximum)));
        const size_t pageCount = colors.size();
        for (PDFAppEditContentPaintColor& standard : getStandardColors())
        {
            bool isShown = false;
            for (size_t i = 0; i < pageCount; ++i)
            {
                isShown = isShown || colors[i].color.rgb() == standard.color.rgb();
            }
            if (colors.size() < maximum && !isShown)
            {
                colors.push_back(std::move(standard));
            }
        }
        return colors;
    }

    /// The swatch selected for the color of the paint: the first one of the same color of the content (its space and
    /// its components), else the first one of the same display color in 8-bit values, or of the same color by the
    /// formulas of ISO 32000-2, 10.4.2 (a standard color in another device space: the frame -new-shape selects
    /// annotation/black for DeviceCMYK 0 0 0 1, which a profile of the color management shows as a dark gray; the
    /// written content keeps 9 digits of a component, not the exact quotient of 255); -1 for none
    static int getSelectedSwatch(const std::vector<PDFAppEditContentPaintColor>& swatches, const PDFAppEditContentPaintColor& color)
    {
        for (size_t i = 0; i < swatches.size(); ++i)
        {
            if (swatches[i] == color)
            {
                return int(i);
            }
        }
        for (size_t i = 0; color.isDevice() && color.color.isValid() && i < swatches.size(); ++i)
        {
            if (swatches[i].color.rgb() == color.color.rgb())
            {
                return int(i);
            }
        }
        if (color.isDevice() && color.space != "DeviceRGB")
        {
            const std::vector<PDFReal> rgb = convert(color, "DeviceRGB");
            const QColor deviceColor = QColor::fromRgbF(float(rgb[0]), float(rgb[1]), float(rgb[2]));
            for (size_t i = 0; i < swatches.size(); ++i)
            {
                if (swatches[i].space == "DeviceRGB" && swatches[i].color.rgb() == deviceColor.rgb())
                {
                    return int(i);
                }
            }
        }
        return -1;
    }

    /// A component of a device space as the fields show it: percent, 0 ... 100 (the content keeps 0 ... 1)
    static constexpr double PERCENT = 100.0;

    /// The blend modes of the combo box in the order of the enum (ISO 32000-2, Table 134, Table 135)
    static constexpr std::array<const char*, 16> BLEND_MODE_NAMES = { "Normal", "Multiply", "Screen", "Overlay", "Darken", "Lighten", "ColorDodge", "ColorBurn",
                                                                      "HardLight", "SoftLight", "Difference", "Exclusion", "Hue", "Saturation", "Color", "Luminosity" };

    static QString getBlendModeTitle(int index)
    {
        switch (index)
        {
            case 0: return tr("Normal");
            case 1: return tr("Multiply");
            case 2: return tr("Screen");
            case 3: return tr("Overlay");
            case 4: return tr("Darken");
            case 5: return tr("Lighten");
            case 6: return tr("Color Dodge");
            case 7: return tr("Color Burn");
            case 8: return tr("Hard Light");
            case 9: return tr("Soft Light");
            case 10: return tr("Difference");
            case 11: return tr("Exclusion");
            case 12: return tr("Hue");
            case 13: return tr("Saturation");
            case 14: return tr("Color");
            case 15: return tr("Luminosity");
            default: return QString();
        }
    }

    /// The index of the blend mode in BLEND_MODE_NAMES (Compatible is Normal), -1 for another one
    static int getBlendModeIndex(BlendMode mode)
    {
        if (mode == BlendMode::Compatible)
        {
            return 0;
        }
        const int index = int(mode);
        return index >= 0 && index < int(BLEND_MODE_NAMES.size()) ? index : -1;
    }

    /// The name of a color space of the processor
    static QByteArray getSpaceName(const PDFAbstractColorSpace* colorSpace)
    {
        if (!colorSpace)
        {
            return QByteArray();
        }

        switch (colorSpace->getColorSpace())
        {
            case PDFAbstractColorSpace::ColorSpace::DeviceGray: return "DeviceGray";
            case PDFAbstractColorSpace::ColorSpace::DeviceRGB: return "DeviceRGB";
            case PDFAbstractColorSpace::ColorSpace::DeviceCMYK: return "DeviceCMYK";
            case PDFAbstractColorSpace::ColorSpace::CalGray: return "CalGray";
            case PDFAbstractColorSpace::ColorSpace::CalRGB: return "CalRGB";
            case PDFAbstractColorSpace::ColorSpace::Lab: return "Lab";
            case PDFAbstractColorSpace::ColorSpace::ICCBased: return "ICCBased";
            case PDFAbstractColorSpace::ColorSpace::Indexed: return "Indexed";
            case PDFAbstractColorSpace::ColorSpace::Separation: return "Separation";
            case PDFAbstractColorSpace::ColorSpace::DeviceN: return "DeviceN";
            case PDFAbstractColorSpace::ColorSpace::Pattern: return "Pattern";
            case PDFAbstractColorSpace::ColorSpace::Invalid: return QByteArray();
        }
        return QByteArray();
    }

    /// The color of the paint of the leaf: the color of the effective override, else the color of the builder - the
    /// components of a device space as the numbers of the operator, which set the color (rg, k, sc ...), in double
    /// precision: the processor keeps a component as a float, and an edit of one component (onComponentEntered) must
    /// write the others as the content has them ("0.12345", not "0.123450004")
    static PDFAppEditContentPaintColor getPaintColor(const PDFContentContainer& container, const PDFContentNode& node, const PDFContentDisplayState& state, bool isFill)
    {
        PDFAppEditContentPaintColor result;
        const PDFContentDisplayColor& display = isFill ? state.fillColor : state.strokeColor;
        result.color = display.color;

        if (display.kind == PDFContentDisplayColor::Kind::Pattern)
        {
            result.space = "Pattern";
            return result;
        }

        if (display.isOverridden)
        {
            result.space = !display.value.deviceSpace.isEmpty() ? display.value.deviceSpace : QByteArray("Other");
            if (result.isDevice())
            {
                result.components = display.value.components;
            }
            else if (!display.value.colorSpaceObject.isNull() && !display.value.isPattern())
            {
                // Stage E4: a color the editor has set in a space of the document (its family is completed by the card,
                // which resolves the object - PDFAppEditContentFillAndStrokeCard::completeColor)
                result.spaceObject = display.value.colorSpaceObject;
                result.components = display.value.components;
            }
            return result;
        }

        if (!node.getState())
        {
            return result;
        }

        const PDFPageContentProcessorState& processorState = node.getState()->getState();
        result.space = getSpaceName(isFill ? processorState.getFillColorSpace() : processorState.getStrokeColorSpace());

        // Stage E4: the color of a form or of a pattern cell, which the content does not set, is the one of the place of
        // the use (contract 3 of pdfcontentcommands_color.h: Inherited)
        const PDFContentSymbolicStatePointer& symbolicState = node.getSymbolicState();
        const PDFContentStateProperty property = isFill ? PDFContentStateProperty::FillColor : PDFContentStateProperty::StrokeColor;
        result.isInherited = container.getKey().kind != PDFContentContainerKey::Kind::Page && symbolicState && symbolicState->isInherited(property);

        if (!result.isDevice() && !result.space.isEmpty() && result.space != "Pattern")
        {
            // Stage E4: a space of the document - its object as the resources have it, the components as the numbers of
            // the operator scn / SCN (double precision, as for a device space)
            const PDFContentPropertySource* source = symbolicState ? &symbolicState->getSource(property) : nullptr;
            if (source && source->origin == PDFContentPropertySource::Origin::Operator && !source->object.isNull() && source->patternObject.isNull() &&
                source->operationIndex < container.getOperations().getCount())
            {
                result.spaceObject = source->object;
                for (const PDFLexicalAnalyzer::Token& token : container.getOperations().getOperation(source->operationIndex).getOperands())
                {
                    if (token.type == PDFLexicalAnalyzer::TokenType::Integer || token.type == PDFLexicalAnalyzer::TokenType::Real)
                    {
                        result.components.push_back(token.data.toDouble());
                    }
                }
            }
            return result;
        }

        if (result.isDevice())
        {
            const PDFColor& original = isFill ? processorState.getFillColorOriginal() : processorState.getStrokeColorOriginal();
            for (size_t i = 0; i < original.size(); ++i)
            {
                result.components.push_back(original[i]);
            }

            // The numbers of the operator of the container, which set the color, when there is one with as many numbers
            const PDFContentSymbolicStatePointer& symbolic = node.getSymbolicState();
            const PDFContentPropertySource* source = symbolic ? &symbolic->getSource(isFill ? PDFContentStateProperty::FillColor : PDFContentStateProperty::StrokeColor) : nullptr;
            if (source && source->origin == PDFContentPropertySource::Origin::Operator && source->operationIndex < container.getOperations().getCount())
            {
                std::vector<PDFReal> numbers;
                for (const PDFLexicalAnalyzer::Token& token : container.getOperations().getOperation(source->operationIndex).getOperands())
                {
                    if (token.type == PDFLexicalAnalyzer::TokenType::Integer || token.type == PDFLexicalAnalyzer::TokenType::Real)
                    {
                        numbers.push_back(token.data.toDouble());
                    }
                }
                if (numbers.size() == result.components.size())
                {
                    result.components = std::move(numbers);
                }
            }
        }
        return result;
    }

    /// The leaf paints a fill / a stroke (a path by its painting operator, a text by its rendering mode)
    static bool hasFill(const PDFContentNode& node, const PDFContentDisplayState& state)
    {
        if (node.getKind() == PDFContentNodeKind::Path)
        {
            return node.getData().paint.fill;
        }
        switch (state.textRenderingMode)
        {
            case TextRenderingMode::Fill:
            case TextRenderingMode::FillStroke:
            case TextRenderingMode::FillClip:
            case TextRenderingMode::FillStrokeClip:
                return true;
            default:
                return false;
        }
    }

    static bool hasStroke(const PDFContentNode& node, const PDFContentDisplayState& state)
    {
        if (node.getKind() == PDFContentNodeKind::Path)
        {
            return node.getData().paint.stroke;
        }
        switch (state.textRenderingMode)
        {
            case TextRenderingMode::Stroke:
            case TextRenderingMode::FillStroke:
            case TextRenderingMode::StrokeClip:
            case TextRenderingMode::FillStrokeClip:
                return true;
            default:
                return false;
        }
    }

    /// The components of the display color in a device space (ISO 32000-2, 10.4.2: gray = 0.3 R + 0.59 G + 0.11 B;
    /// CMYK by the default black generation min(C, M, Y) and the full undercolor removal)
    static std::vector<PDFReal> convert(const QColor& color, const QByteArray& space)
    {
        return convert(color.redF(), color.greenF(), color.blueF(), space);
    }

    /// The color in another device space (R7-2). A color of a device space is converted from its components by ISO
    /// 32000-2, 10.4.2: gray -> RGB r = g = b = gray (10.4.2.2), gray -> CMYK (0, 0, 0, 1 - gray) (10.4.2.3), RGB ->
    /// gray 0.3 R + 0.59 G + 0.11 B (10.4.2.2), RGB -> CMYK by the black generation k = min(C, M, Y) and the full
    /// undercolor removal (10.4.2.4), CMYK -> RGB r = 1 - min(1, C + K) ... (10.4.2.5), CMYK -> gray 1 - min(1, 0.3 C +
    /// 0.59 M + 0.11 Y + K) (10.4.2.3); a color of another space (ICC, Lab, a separation) from its display color.
    static std::vector<PDFReal> convert(const PDFAppEditContentPaintColor& color, const QByteArray& space)
    {
        const std::vector<PDFReal>& c = color.components;
        if (color.space == "DeviceGray" && c.size() == 1)
        {
            if (space == "DeviceRGB")
            {
                return { round(c[0]), round(c[0]), round(c[0]) };
            }
            if (space == "DeviceCMYK")
            {
                return { 0.0, 0.0, 0.0, round(1.0 - c[0]) };
            }
        }
        if (color.space == "DeviceRGB" && c.size() == 3)
        {
            return convert(c[0], c[1], c[2], space);
        }
        if (color.space == "DeviceCMYK" && c.size() == 4)
        {
            if (space == "DeviceGray")
            {
                return { round(1.0 - std::min(1.0, 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2] + c[3])) };
            }
            if (space == "DeviceRGB")
            {
                return { round(1.0 - std::min(1.0, c[0] + c[3])), round(1.0 - std::min(1.0, c[1] + c[3])), round(1.0 - std::min(1.0, c[2] + c[3])) };
            }
        }
        return convert(color.color, space);
    }

    /// An RGB color in a device space (see convert above)
    static std::vector<PDFReal> convert(PDFReal r, PDFReal g, PDFReal b, const QByteArray& space)
    {
        if (space == "DeviceGray")
        {
            return { round(0.3 * r + 0.59 * g + 0.11 * b) };
        }
        if (space == "DeviceCMYK")
        {
            const PDFReal c = 1.0 - r;
            const PDFReal m = 1.0 - g;
            const PDFReal y = 1.0 - b;
            const PDFReal k = std::min({ c, m, y });
            return { round(c - k), round(m - k), round(y - k), round(k) };
        }
        return { round(r), round(g), round(b) };
    }

    /// A component rounded to 4 decimals (the conversion of a display color is no exact value)
    static PDFReal round(PDFReal value)
    {
        return std::round(value * 10000.0) / 10000.0;
    }

    /// The scale of a line width under the matrix (R7-6: a width in the space of the node -> the width on the page): the
    /// square root of |det| - exact for a uniform scale (a rotation, a mirror, the same scale in x and y); \p isUniform
    /// false, when the matrix scales differently by the direction (its two singular values differ; ISO 32000-2, 8.4.3.2:
    /// the line width is a length of the user space)
    static double getLineScale(const QTransform& matrix, bool* isUniform)
    {
        const double a = matrix.m11();
        const double b = matrix.m12();
        const double c = matrix.m21();
        const double d = matrix.m22();
        const double determinant = a * d - b * c;
        const double sum = a * a + b * b + c * c + d * d;

        // The singular values s1, s2: s1^2 + s2^2 = sum, s1 x s2 = |det|; they are equal iff sum^2 = 4 det^2
        if (isUniform)
        {
            *isUniform = std::abs(sum * sum - 4.0 * determinant * determinant) <= 1e-9 * sum * sum;
        }
        return std::sqrt(std::abs(determinant));
    }

    /// The labels of the components of a device space
    static QStringList getComponentLabels(const QByteArray& space)
    {
        if (space == "DeviceGray")
        {
            return { tr("Gray") };
        }
        if (space == "DeviceCMYK")
        {
            return { tr("C"), tr("M"), tr("Y"), tr("K") };
        }
        return { tr("R"), tr("G"), tr("B") };
    }

    /// Stage E4: the labels of the fields of a space of the document - the letters of a device space for the spaces
    /// with the colorants of one (CalGray, CalRGB, an ICC profile of a device alternate), "Tint" of a Separation, the
    /// colorants of a DeviceN, "L*", "a*", "b*" of Lab, "Index" of Indexed (pdfcontentcolor.h, the names of the
    /// components); one per component
    static QStringList getComponentLabels(const PDFContentColorSpace& space)
    {
        using Family = PDFContentColorFamily;
        QByteArray deviceSpace;
        switch (space.family)
        {
            case Family::DeviceGray:
            case Family::CalGray:
                deviceSpace = "DeviceGray";
                break;
            case Family::DeviceRGB:
            case Family::CalRGB:
                deviceSpace = "DeviceRGB";
                break;
            case Family::DeviceCMYK:
                deviceSpace = "DeviceCMYK";
                break;
            case Family::ICCBased:
                deviceSpace = space.baseFamily == Family::DeviceGray ? QByteArray("DeviceGray") : space.baseFamily == Family::DeviceRGB ? QByteArray("DeviceRGB")
                                                                                              : space.baseFamily == Family::DeviceCMYK ? QByteArray("DeviceCMYK") : QByteArray();
                break;
            default:
                break;
        }

        QStringList labels = !deviceSpace.isEmpty() ? getComponentLabels(deviceSpace) : QStringList();
        if (labels.size() != qsizetype(space.components.size()))
        {
            labels.clear();
            for (const PDFContentColorComponentInfo& info : space.components)
            {
                labels << info.name;
            }
        }
        return labels;
    }

    static PDFContentStateValue createColorValue(const QByteArray& space, const std::vector<PDFReal>& components)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Color;
        value.color.deviceSpace = space;
        value.color.components = components;
        return value;
    }

    static PDFContentStateValue createRealValue(PDFReal real)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Real;
        value.real = real;
        return value;
    }

    static PDFContentStateValue createIntegerValue(PDFInteger integer)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Integer;
        value.integer = integer;
        return value;
    }

    /// The selection has a painted leaf (the card Fill and stroke is shown)
    static bool hasPaintedLeaf(const PDFAppEditContentContext* context)
    {
        const PDFContentContainerPointer container = context->getContainer();
        if (!container)
        {
            return false;
        }
        bool isTruncated = false;
        return !PDFAppEditContentCardTools::getLeaves(*container, PDFAppEditContentCardTools::getSelectedNodes(context), &PDFAppEditContentCardTools::isPaintedLeaf, &isTruncated).empty();
    }

    /// The dash patterns of the combo box: Solid, Dashed, Dotted (in the units of the line)
    static PDFLineDashPattern getDashPattern(int index)
    {
        PDFLineDashPattern pattern;
        switch (index)
        {
            case 1:
                pattern.setDashArray({ 3.0, 3.0 });
                break;
            case 2:
                pattern.setDashArray({ 1.0, 2.0 });
                break;
            default:
                break;
        }
        return pattern;
    }

    /// The item of the dash pattern, -1 for another pattern
    static int getDashIndex(const PDFLineDashPattern& pattern)
    {
        for (int i = 0; i < 3; ++i)
        {
            if (getDashPattern(i) == pattern)
            {
                return i;
            }
        }
        return -1;
    }

    static int getCapIndex(Qt::PenCapStyle cap)
    {
        switch (cap)
        {
            case Qt::RoundCap: return 1;
            case Qt::SquareCap: return 2;
            default: return 0;
        }
    }

    static int getJoinIndex(Qt::PenJoinStyle join)
    {
        switch (join)
        {
            case Qt::RoundJoin: return 1;
            case Qt::BevelJoin: return 2;
            default: return 0;
        }
    }

    /// A spin box of a value of a card
    static PDFDoubleSpinBox* createRealField(QWidget* parent, double minimum, double maximum, int decimals, double step, const QString& suffix)
    {
        PDFDoubleSpinBox* field = new PDFDoubleSpinBox(parent);
        field->setRange(minimum, maximum);
        field->setDecimals(decimals);
        field->setSingleStep(step);
        field->setKeyboardTracking(false);
        if (!suffix.isEmpty())
        {
            field->setDisplaySuffix(suffix);
        }
        return field;
    }

    /// Shows the value of the selected objects in the field: the value, or the value under "Mixed" (nothing while
    /// the field has the focus: it would overwrite the entry of the user)
    static void setFieldValue(PDFDoubleSpinBox* field, const PDFAppEditContentMixedValue<double>& value, double factor = 1.0)
    {
        if (field->hasFocus())
        {
            return;
        }
        field->setValue(value.getValue().value_or(0.0) * factor);
        field->setMixed(value.isMixed());
    }
};

/// The controls of one paint (the fill or the stroke) of the card Fill and stroke
class PDFAppEditContentPaintControls
{
public:
    QCheckBox* check = nullptr;
    PDFComboBox* space = nullptr;
    QWidget* swatchRow = nullptr;
    QWidget* secondSwatchLine = nullptr;    ///< The second line of the swatches (hidden without a swatch in it)
    QButtonGroup* swatchGroup = nullptr;
    std::vector<PDFColorSwatch*> swatches;
    QWidget* values = nullptr;
    QGridLayout* valuesGrid = nullptr;      ///< Stage E4: the grid of the fields (a space of more components gets more of them)
    QString name;                           ///< "Fill", "Stroke" (the object names, not translated)
    std::vector<PDFLabel*> labels;
    std::vector<PDFDoubleSpinBox*> fields;
    std::vector<double> shownPercents;      ///< The value each field shows for the stored component (its rounding; percent or the number itself)
    std::vector<bool> isPercentField;       ///< Stage E4: the field shows percent (a component 0 ... 1), else the number

    QString title;                      ///< "Fill", "Stroke" (translated; the accessible names of the values, R7-13)

    PDFAppEditContentMixedValue<PDFAppEditContentPaintColor> color;     ///< Of the leaves with the paint, else of all (the color a switch on uses, R-1)
    PDFAppEditContentMixedValue<PDFAppEditContentPaintSpace> colorSpace;    ///< Their color spaces
    bool isPainted = false;                 ///< Some leaf has the paint
    Qt::CheckState shownState = Qt::Unchecked;  ///< The state of the check box the objects have (updateCard)
    QToolButton* eyedropper = nullptr;      ///< Stage E3: the button swatch-pick (the tool EYEDROPPER of the row)

    // Stage E4: the menu of the color space and the color of one space
    std::vector<PDFContentColorSpace> choices;      ///< The spaces of the items of the combo box (the role CHOICE_ROLE is the index)
    QString itemsKey;                               ///< The items of the combo box as they were built (rebuilt only when they change)
    std::optional<PDFContentColor> shownColor;      ///< The one color of the objects in its resolved space (no value: mixed, a pattern, a space, which cannot be read)
};

/// Stage E3: the appearance of the next shape (the frames -new-shape, -pen, -freehand, -multiple, -menus-shape): while a
/// creation tool is the active one, the cards Fill and stroke and Transparency show and set the stored options
/// PDFAppEditContentOptions::NEXT_SHAPE_* instead of the selection (one stored set for every creation tool, coordinator
/// 2026-12-02)
class PDFAppEditContentNextShapeHelper
{
public:
    PDFAppEditContentNextShapeHelper() = delete;

    /// A creation tool is the active one (a shape of the menu Shape, the pen, the freehand curve)
    static bool isNextShape(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentToolController* controller = context ? context->getToolController() : nullptr;
        if (!controller)
        {
            return false;
        }
        // Also the eyedropper started from a creation tool: it takes its color for the next shape (P34)
        const QString& toolId = controller->getActiveToolId();
        return toolId.startsWith(QLatin1String("shape.")) || toolId == QLatin1String(PDFAppEditContentToolIds::PEN) || toolId == QLatin1String(PDFAppEditContentToolIds::FREEHAND) ||
               PDFAppEditContentEyedropperTools::isNextShapeTarget(context);
    }

    /// The paint color of a device color (the display color by the color management of the session, as the shape has it
    /// on the page)
    static PDFAppEditContentPaintColor getPaintColor(const PDFAppEditContentContext* context, const PDFContentColorValue& color)
    {
        PDFAppEditContentPaintColor result;
        result.space = color.deviceSpace;
        result.components = color.components;

        const PDFContentColorFamily family = color.deviceSpace == "DeviceGray" ? PDFContentColorFamily::DeviceGray : color.deviceSpace == "DeviceRGB" ? PDFContentColorFamily::DeviceRGB
                                                                                                                 : color.deviceSpace == "DeviceCMYK" ? PDFContentColorFamily::DeviceCMYK
                                                                                                                                                     : PDFContentColorFamily::Unknown;
        if (family != PDFContentColorFamily::Unknown)
        {
            result.color = PDFContentColorSpaces::getDisplayColor(context->getSession(), PDFContentColor{ PDFContentColorSpace::createDevice(family), color.components }, RenderingIntent::RelativeColorimetric);
        }
        return result;
    }

    /// The stored color of a paint as a device color (the compact JSON of PDFContentJson::writeColor)
    static std::optional<PDFContentColorValue> getColor(const PDFAppEditContentContext* context, bool isFill)
    {
        const QJsonDocument document = QJsonDocument::fromJson(context->getOptions()->getValue(QString::fromLatin1(isFill ? PDFAppEditContentOptions::NEXT_SHAPE_FILL_COLOR
                                                                                                                         : PDFAppEditContentOptions::NEXT_SHAPE_STROKE_COLOR)).toString().toUtf8());
        QString errorText;
        return document.isObject() ? PDFContentJson::readColor(document.object(), &errorText) : std::nullopt;
    }

    static void setColor(PDFAppEditContentContext* context, bool isFill, const QByteArray& space, const std::vector<PDFReal>& components)
    {
        PDFContentColorValue color;
        color.deviceSpace = space;
        color.components = components;
        const QJsonValue json = PDFContentJson::writeColor(color);
        const QByteArray text = QJsonDocument(json.toObject()).toJson(QJsonDocument::Compact);
        context->getOptions()->setValue(QString::fromLatin1(isFill ? PDFAppEditContentOptions::NEXT_SHAPE_FILL_COLOR : PDFAppEditContentOptions::NEXT_SHAPE_STROKE_COLOR), QString::fromUtf8(text));
    }

    /// The dash of the option (the lengths separated by a space) for a pattern of the combo box Solid / Dashed / Dotted
    static QString getDashText(const PDFLineDashPattern& dash)
    {
        QStringList lengths;
        for (const PDFReal length : dash.getDashArray())
        {
            lengths << QString::number(length);
        }
        return lengths.join(QLatin1Char(' '));
    }
};

/// The card Fill and stroke in the device color spaces (stage E1; stage E4, P41, replaces the entry)
class PDFAppEditContentFillAndStrokeCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentFillAndStrokeCard)

public:
    explicit PDFAppEditContentFillAndStrokeCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::FILL_AND_STROKE), parent)
    {
        m_section = addSection(tr("Fill and stroke"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(m_section, &layout);

        createPaint(&m_fill, tr("Fill"), QStringLiteral("Fill"), content, layout);
        createPaint(&m_stroke, tr("Stroke"), QStringLiteral("Stroke"), content, layout);

        // Width and the dash pattern of a stroke (-path-selected)
        m_widthRow = new QWidget(content);
        QHBoxLayout* widthLayout = new QHBoxLayout(m_widthRow);
        widthLayout->setContentsMargins(0, 0, 0, 0);
        widthLayout->setSpacing(8);
        widthLayout->addWidget(new PDFLabel(tr("Width"), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, m_widthRow), 1);
        m_width = PDFAppEditContentAppearanceHelper::createRealField(m_widthRow, 0.0, 1000.0, 2, 0.25, PDFAppEditContentCardTools::getUnitSuffix(context));
        m_width->setObjectName(QStringLiteral("editContentStrokeWidth"));
        m_width->setAccessibleName(tr("Width"));
        m_width->setTrailingZerosHidden(true);
        m_width->setFixedWidth(86);
        m_dash = new PDFComboBox(m_widthRow);
        m_dash->setObjectName(QStringLiteral("editContentDash"));
        m_dash->setAccessibleName(tr("Dash pattern"));
        m_dash->setCompact(true);
        m_dash->addItems({ tr("Solid"), tr("Dashed"), tr("Dotted") });
        m_dash->setFixedWidth(110);
        widthLayout->addWidget(m_width);
        widthLayout->addWidget(m_dash);
        layout->addWidget(m_widthRow);

        m_note = PDFAppEditContentCardTools::createNote(QString(), content);
        m_note->setObjectName(QStringLiteral("editContentFillAndStrokeNote"));
        layout->addWidget(m_note);
        m_section->setContentWidget(content);
        m_content = content;

        // The expanded part of the stroke (Cap, Join, Miter limit): disabled while no object strokes, not hidden
        createExpanded();

        connect(m_width, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentFillAndStrokeCard::onWidthEntered);
        connect(m_dash, &PDFComboBox::activated, this, &PDFAppEditContentFillAndStrokeCard::onDashActivated);
        if (context && context->getSelection())
        {
            PDFDeferredDeletion::connect(context->getSelection(), &PDFAppEditContentSelection::changed, this, &PDFAppEditContentFillAndStrokeCard::onSelectionChanged);
        }
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        if (!container)
        {
            return;
        }

        // Stage E3: a creation tool shows the appearance of the next shape
        if (PDFAppEditContentNextShapeHelper::isNextShape(context))
        {
            updateNextShape();
            return;
        }

        // The values are read from the inspected nodes (the changeable selection, at most MAXIMUM_INSPECTED_NODES; only
        // locked objects selected: read only), never the list a command acts on (R7-1, R7-4)
        bool isTruncated = false;
        bool isChangeable = false;
        const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getInspectedNodes(context, &isTruncated, &isChangeable);
        bool isLeavesTruncated = false;
        const std::vector<PDFContentNodePointer> leaves = PDFAppEditContentCardTools::getLeaves(*container, nodes, &PDFAppEditContentCardTools::isPaintedLeaf, &isLeavesTruncated);
        const PDFContentDisplayContext displayContext = PDFAppEditContentCardTools::getDisplayContext(context);
        const QTransform containerToPage = PDFAppEditContentCardTools::getContainerToDisplayed(context).value_or(QTransform());
        const double factor = PDFAppEditContentCardTools::getUnitFactor(context);

        // The values of the leaves (bounded by MAXIMUM_INSPECTED_NODES); what is beyond the bound makes them mixed. A
        // paint, which no leaf paints, shows the values of all leaves (the color a switch on uses, R-1), disabled.
        PDFAppEditContentPaintControls* paints[] = { &m_fill, &m_stroke };
        PDFAppEditContentMixedValue<PDFAppEditContentPaintColor> allColors[2];
        PDFAppEditContentMixedValue<PDFAppEditContentPaintSpace> allSpaces[2];
        int paintedCounts[2] = { 0, 0 };
        refreshCaches();
        for (PDFAppEditContentPaintControls* paint : paints)
        {
            paint->color = PDFAppEditContentMixedValue<PDFAppEditContentPaintColor>();
            paint->colorSpace = PDFAppEditContentMixedValue<PDFAppEditContentPaintSpace>();
            paint->isPainted = false;
        }

        // The line: of the stroked leaves, else of all; the width in the space of the page (R7-6, QE.6)
        LineValues stroked;
        LineValues all;
        for (const PDFContentNodePointer& leaf : leaves)
        {
            const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*container, leaf->getId(), displayContext);
            if (!state)
            {
                continue;
            }

            const bool painted[] = { PDFAppEditContentAppearanceHelper::hasFill(*leaf, *state), PDFAppEditContentAppearanceHelper::hasStroke(*leaf, *state) };
            for (int i = 0; i < 2; ++i)
            {
                const PDFAppEditContentPaintColor color = completeColor(PDFAppEditContentAppearanceHelper::getPaintColor(*container, *leaf, *state, i == 0));
                allColors[i].add(color);
                allSpaces[i].add(getPaintSpace(color));
                if (painted[i])
                {
                    ++paintedCounts[i];
                    paints[i]->isPainted = true;
                    paints[i]->color.add(color);
                    paints[i]->colorSpace.add(getPaintSpace(color));
                }
            }

            all.add(*state, containerToPage);
            if (painted[1])
            {
                stroked.add(*state, containerToPage);
            }
        }

        if (isTruncated || isLeavesTruncated)
        {
            // Not every object was read: no value is claimed to be the value of all of them
            for (int i = 0; i < 2; ++i)
            {
                paints[i]->color.add(PDFAppEditContentPaintColor{ QByteArray("Other"), { }, QColor() });
                paints[i]->colorSpace.add(PDFAppEditContentPaintSpace{ QByteArray("Other"), PDFObject() });
                allColors[i].add(PDFAppEditContentPaintColor{ QByteArray("Other"), { }, QColor() });
                allSpaces[i].add(PDFAppEditContentPaintSpace{ QByteArray("Other"), PDFObject() });
            }
            stroked.addUnknown();
            all.addUnknown();
        }

        const int leafCount = int(leaves.size());
        for (int i = 0; i < 2; ++i)
        {
            if (!paints[i]->isPainted)
            {
                paints[i]->color = allColors[i];
                paints[i]->colorSpace = allSpaces[i];
            }
            updatePaint(paints[i], paintedCounts[i], leafCount);
        }

        // The rows of the stroke: shown, disabled while no object strokes (a switched-off paint, item 1 of FX3)
        const LineValues& line = m_stroke.isPainted ? stroked : all;
        m_widthRow->setEnabled(m_stroke.isPainted);
        m_width->setDisplaySuffix(PDFAppEditContentCardTools::getUnitSuffix(context));
        if (!m_width->hasFocus())
        {
            m_width->setValue(line.width.getValue().value_or(0.0) / factor);
            m_width->setMixed(line.width.isMixed() || line.isUneven);
        }
        setComboValue(m_dash, line.dash);
        if (m_expanded)
        {
            m_expanded->setEnabled(m_stroke.isPainted);
            setComboValue(m_cap, line.cap);
            setComboValue(m_join, line.join);
            PDFAppEditContentAppearanceHelper::setFieldValue(m_miterLimit, line.miterLimit);
        }

        // A selection of locked objects only is shown read only (R7-4)
        m_content->setEnabled(isChangeable);
        if (m_expanded)
        {
            m_expanded->setEnabled(isChangeable && m_stroke.isPainted);
        }

        updateEyedroppers();

        // The note of the frame of the state
        const bool isMixed = m_fill.color.isMixed() || m_stroke.color.isMixed() || line.width.isMixed();
        if (!isChangeable)
        {
            m_note->setText(tr("The selected objects are locked. Unlock them to change their fill and stroke."));
        }
        else if (isColorIgnoredCell(context))
        {
            m_note->setText(getColorIgnoredNote());
        }
        else if (line.isUneven)
        {
            m_note->setText(tr("The matrix of an object scales its line differently in each direction, so its width on the page depends on the direction; a width typed here is set as the average of the two."));
        }
        else if (nodes.size() > 1 && isMixed)
        {
            m_note->setText(tr("Mixed marks a value that differs between the selected objects."));
        }
        else if (m_fill.isPainted && m_stroke.isPainted)
        {
            m_note->setText(tr("Fill and stroke are two paints. Each has its own color space, swatches and values under its check box; the eyedropper of a row sets only that paint."));
        }
        else if (const QString spotNote = getSpotNote(m_fill.isPainted ? m_fill : m_stroke); !spotNote.isEmpty())
        {
            // Stage E4 (the frame -color-spot): the alternate color of a spot color
            m_note->setText(spotNote);
        }
        else
        {
            // R7-11: the first swatches are the colors of the edited content (KE.5, QE.9), not of the whole document;
            // the standard colors follow (owner 2026-12-04)
            m_note->setText(tr("The first swatches are the colors used on this page, the others are standard colors in DeviceRGB. The values are in the color space of the object; nothing is converted until you choose another space."));
        }

        // Frame 9 (-color-converted): no note under the card after a conversion, until the selection changes (R21-12)
        m_note->setVisible(!m_isNoteHiddenByConversion);
    }

    virtual void commitPendingEdit() override
    {
        // A value typed and not confirmed becomes its own command (valueEntered of the field)
        const std::vector<QPointer<PDFDoubleSpinBox>> fields = getFields();
        for (const QPointer<PDFDoubleSpinBox>& field : fields)
        {
            if (field && !PDFDeferredDeletion::isRetired(this))
            {
                field->commitEntry();
            }
        }
    }

    virtual void discardPendingEdit() override
    {
        // The typed text is forgotten: the fields show the values of the objects again (the program's setValue)
        for (PDFDoubleSpinBox* field : getFields())
        {
            if (field)
            {
                field->setValue(field->value());
            }
        }
    }

    /// FX28, the status texts of the frames: the menu of the color space (-menus-color-space), the check box of a paint
    /// while both paints are on (-fill-and-stroke), a part of a paint row - the color of a Device / ICC space or of
    /// another space by the name of the space (-color-cmyk), a spot color by its colorant (-color-spot). Nothing for a
    /// paint, which is off, mixed or a pattern, and for the next shape (a creation tool says what it does).
    virtual QString getFocusStatusText(const QWidget* focused) const override
    {
        if (!focused || PDFAppEditContentNextShapeHelper::isNextShape(getContext()))
        {
            return QString();
        }

        for (const PDFAppEditContentPaintControls* paint : { &m_fill, &m_stroke })
        {
            if (paint->space && (focused == paint->space || paint->space->isAncestorOf(focused)))
            {
                return tr("Choosing another color space converts the color of the selection");
            }

            const bool isInRow = focused == paint->check || (paint->swatchRow && paint->swatchRow->isAncestorOf(focused)) || (paint->values && paint->values->isAncestorOf(focused));
            if (!isInRow)
            {
                continue;
            }
            if (focused == paint->check && m_fill.isPainted && m_stroke.isPainted)
            {
                return tr("Fill and stroke are both on · each has its own color space, swatches and values · the stroke is painted over the fill");
            }
            return getPaintStatusText(*paint);
        }
        return QString();
    }

private:
    /// FX28: the status text of a paint row with the focus (the frames -color-cmyk, -color-spot)
    QString getPaintStatusText(const PDFAppEditContentPaintControls& paint) const
    {
        if (!paint.isPainted || paint.colorSpace.isMixed() || !paint.shownColor)
        {
            return QString();
        }

        const PDFContentColorSpace& space = paint.shownColor->space;
        const QString name = !space.label.isEmpty() ? space.label : PDFContentColorSpaces::getFamilyName(space.family);
        if (space.family == PDFContentColorFamily::Separation)
        {
            return tr("Spot color %1 · the tint is the amount of the ink").arg(name);
        }
        return &paint == &m_fill ? tr("Fill color in %1 · pick a document color, type the values or use the eyedropper").arg(name)
                                 : tr("Stroke color in %1 · pick a document color, type the values or use the eyedropper").arg(name);
    }

    /// The values of the line of the leaves (the width in points of the page, R7-6)
    struct LineValues
    {
        PDFAppEditContentMixedValue<double> width;
        PDFAppEditContentMixedValue<int> dash;
        PDFAppEditContentMixedValue<int> cap;
        PDFAppEditContentMixedValue<int> join;
        PDFAppEditContentMixedValue<double> miterLimit;
        bool isUneven = false;      ///< The matrix of a leaf scales the line differently by the direction (QE.6: Mixed and a note)

        void add(const PDFContentDisplayState& state, const QTransform& containerToPage)
        {
            bool isUniform = true;
            const double scale = PDFAppEditContentAppearanceHelper::getLineScale(state.matrix * containerToPage, &isUniform);
            isUneven = isUneven || !isUniform;
            width.add(state.lineWidth * scale, &LineValues::isSameWidth);
            dash.add(PDFAppEditContentAppearanceHelper::getDashIndex(state.dashPattern));
            cap.add(PDFAppEditContentAppearanceHelper::getCapIndex(state.lineCap));
            join.add(PDFAppEditContentAppearanceHelper::getJoinIndex(state.lineJoin));
            miterLimit.add(state.miterLimit);
        }

        void addUnknown()
        {
            width.add(-1.0);
            dash.add(-1);
            cap.add(-1);
            join.add(-1);
            miterLimit.add(-1.0);
        }

        /// Two widths of the page are the same up to the rounding of the matrices
        static bool isSameWidth(const double& left, const double& right)
        {
            return std::abs(left - right) <= 1e-9 * std::max({ 1.0, std::abs(left), std::abs(right) });
        }
    };

    /// The expanded part of a stroke: Cap, Join, Miter limit (-path-selected)
    void createExpanded()
    {
        QVBoxLayout* expandedLayout = nullptr;
        m_expanded = PDFAppEditContentCardTools::createColumn(m_section, &expandedLayout);
        m_cap = new PDFComboBox(m_expanded);
        m_cap->setObjectName(QStringLiteral("editContentCap"));
        m_cap->setCompact(true);
        m_cap->addItems({ tr("Butt"), tr("Round"), tr("Square") });
        m_join = new PDFComboBox(m_expanded);
        m_join->setObjectName(QStringLiteral("editContentJoin"));
        m_join->setCompact(true);
        m_join->addItems({ tr("Miter"), tr("Round"), tr("Bevel") });
        m_miterLimit = PDFAppEditContentAppearanceHelper::createRealField(m_expanded, 1.0, 1000.0, 2, 1.0, QString());
        m_miterLimit->setObjectName(QStringLiteral("editContentMiterLimit"));
        m_miterLimit->setTrailingZerosHidden(true);
        expandedLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Cap"), m_cap, m_expanded, 140));
        expandedLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Join"), m_join, m_expanded, 140));
        expandedLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Miter limit"), m_miterLimit, m_expanded));
        m_section->setExpandedWidget(m_expanded);

        connect(m_cap, &PDFComboBox::activated, this, &PDFAppEditContentFillAndStrokeCard::onCapActivated);
        connect(m_join, &PDFComboBox::activated, this, &PDFAppEditContentFillAndStrokeCard::onJoinActivated);
        connect(m_miterLimit, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentFillAndStrokeCard::onMiterLimitEntered);
    }

    /// The numeric fields of the card
    std::vector<QPointer<PDFDoubleSpinBox>> getFields() const
    {
        std::vector<QPointer<PDFDoubleSpinBox>> fields;
        for (const PDFAppEditContentPaintControls* paint : { &m_fill, &m_stroke })
        {
            for (PDFDoubleSpinBox* field : paint->fields)
            {
                fields.emplace_back(field);
            }
        }
        fields.emplace_back(m_width);
        fields.emplace_back(m_miterLimit);
        return fields;
    }

    void createPaint(PDFAppEditContentPaintControls* paint, const QString& title, const QString& name, QWidget* parent, QVBoxLayout* layout)
    {
        // The row: the check box (the state of the paint) and the color space
        QWidget* row = new QWidget(parent);
        QHBoxLayout* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(8);
        paint->check = new QCheckBox(title, row);
        paint->check->setObjectName(QStringLiteral("editContent%1Check").arg(name));
        paint->check->setTristate(true);
        paint->title = title;

        // The check box switches the painting of the objects on or off (set_appearance with fill / stroke): a click
        // sets the paint of all of them, the partly checked state is only shown (a mixed selection)
        connect(paint->check, &QCheckBox::clicked, this, &PDFAppEditContentFillAndStrokeCard::onCheckClicked);

        paint->space = new PDFComboBox(row);
        paint->space->setObjectName(QStringLiteral("editContent%1Space").arg(name));
        paint->space->setAccessibleName(tr("%1 color space").arg(title));
        paint->space->setFixedWidth(150);
        paint->name = name;
        rowLayout->addWidget(paint->check, 1);
        rowLayout->addWidget(paint->space);
        layout->addWidget(row);

        // The swatches: the colors used on the page (QE.9), seven at most, then the standard colors - two lines of
        // seven at most. The eyedropper comes first, on the screen and for Tab (owner 2026-12-04, unlike the frame
        // -eyedropper): a column of its own in front of the first line, so that the second line starts under the first
        // swatch
        paint->swatchRow = new QWidget(parent);
        paint->swatchRow->setObjectName(QStringLiteral("editContent%1Swatches").arg(name));
        QGridLayout* swatchLines = new QGridLayout(paint->swatchRow);
        swatchLines->setContentsMargins(0, 0, 0, 0);
        swatchLines->setSpacing(4);

        // Stage E3 (the frame -eyedropper, swatch-pick): the eyedropper of the row starts the tool EYEDROPPER with the row as
        // its argument; the button exists only, when the tool is registered ("hidden, not disabled"). Created before the
        // swatches: the chain of the focus follows the order of creation
        const PDFAppEditContentContext* context = getContext();
        if (context && context->getRegistry()->findTool(QString::fromLatin1(PDFAppEditContentToolIds::EYEDROPPER)))
        {
            paint->eyedropper = PDFAppDocumentToolbar::createToolbarButton(QStringLiteral("editContent%1Eyedropper").arg(name), QStringLiteral("eyedropper"), paint->swatchRow);
            paint->eyedropper->setIconSize(QSize(14, 14));
            paint->eyedropper->setCheckable(true);
            const QString toolTip = name == QLatin1String("Fill") ? tr("Pick the fill color from an object on the page") : tr("Pick the stroke color from an object on the page");
            paint->eyedropper->setToolTip(toolTip);
            paint->eyedropper->setAccessibleName(toolTip);
            swatchLines->addWidget(paint->eyedropper, 0, 0);
            connect(paint->eyedropper, &QToolButton::clicked, this, &PDFAppEditContentFillAndStrokeCard::onEyedropperClicked);
        }
        QWidget* firstLine = new QWidget(paint->swatchRow);
        QHBoxLayout* swatchLayout = new QHBoxLayout(firstLine);
        swatchLayout->setContentsMargins(0, 0, 0, 0);
        swatchLayout->setSpacing(4);
        paint->secondSwatchLine = new QWidget(paint->swatchRow);
        paint->secondSwatchLine->setObjectName(QStringLiteral("editContent%1SwatchLine2").arg(name));
        QHBoxLayout* secondLayout = new QHBoxLayout(paint->secondSwatchLine);
        secondLayout->setContentsMargins(0, 0, 0, 0);
        secondLayout->setSpacing(4);
        swatchLines->addWidget(firstLine, 0, 1);
        swatchLines->addWidget(paint->secondSwatchLine, 1, 1);
        swatchLines->setColumnStretch(1, 1);
        paint->swatchGroup = new QButtonGroup(this);
        paint->swatchGroup->setExclusive(true);
        for (int i = 0; i < PDFAppEditContentAppearanceHelper::SWATCH_COUNT * PDFAppEditContentAppearanceHelper::SWATCH_LINES; ++i)
        {
            const bool isFirstLine = i < PDFAppEditContentAppearanceHelper::SWATCH_COUNT;
            PDFColorSwatch* swatch = new PDFColorSwatch(isFirstLine ? firstLine : paint->secondSwatchLine);
            swatch->setObjectName(QStringLiteral("editContent%1Swatch%2").arg(name).arg(i));
            swatch->setCheckable(true);
            paint->swatchGroup->addButton(swatch, i);
            (isFirstLine ? swatchLayout : secondLayout)->addWidget(swatch);
            paint->swatches.push_back(swatch);
            connect(swatch, &PDFColorSwatch::clicked, this, &PDFAppEditContentFillAndStrokeCard::onSwatchClicked);

            // Stage E4 (owner 2026-12-05): an arrow key on a focused swatch only moves the focus (eventFilter); the
            // exclusive group would click the neighbor - a command and an undo step per key press
            swatch->installEventFilter(this);
        }
        secondLayout->addStretch(1);
        swatchLayout->addStretch(1);
        layout->addWidget(paint->swatchRow);

        // The values: up to four fields of the components, two per row (-color-cmyk), in percent 0 ... 100 with one
        // decimal (owner 2026-12-04; the form of the opacity fields); the content keeps 0 ... 1
        paint->values = new QWidget(parent);
        paint->valuesGrid = new QGridLayout(paint->values);
        paint->valuesGrid->setContentsMargins(0, 0, 0, 0);
        paint->valuesGrid->setHorizontalSpacing(6);
        paint->valuesGrid->setVerticalSpacing(6);
        ensureFields(paint, 4);
        paint->valuesGrid->setColumnStretch(1, 1);
        paint->valuesGrid->setColumnStretch(3, 1);
        layout->addWidget(paint->values);

        // Stage E4: the items of the menu of the color space (the device spaces until the first update); the keys of a
        // closed combo open its list (eventFilter, R21-5)
        updateSpaceItems(paint, nullptr, false, true);
        connect(paint->space, &PDFComboBox::activated, this, &PDFAppEditContentFillAndStrokeCard::onSpaceActivated);
        paint->space->installEventFilter(this);
    }

    /// The role of an item of the combo box of the color space: the index into PDFAppEditContentPaintControls::choices,
    /// or one of the values below
    static constexpr int CHOICE_ROLE = Qt::UserRole + 1;
    static constexpr int CHOICE_NONE = -1;          ///< A caption of a group, a separator
    static constexpr int CHOICE_PATTERN = -2;       ///< The row "Pattern..." (PDFAppEditContentPatternService)
    static constexpr int CHOICE_SHOWN = -3;         ///< The item of the paint shown, which is no choice (a pattern, a space, which is not offered)

    /// Stage E4: at least \p count fields of the components (a DeviceN has up to PDFContentColorSpace::
    /// MAXIMUM_COMPONENTS colorants); two per row (-color-cmyk), created once and only hidden afterwards
    void ensureFields(PDFAppEditContentPaintControls* paint, size_t count)
    {
        count = std::min(count, PDFContentColorSpace::MAXIMUM_COMPONENTS);
        while (paint->fields.size() < count)
        {
            const int i = int(paint->fields.size());
            PDFLabel* label = new PDFLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextSecondary, paint->values);
            PDFDoubleSpinBox* field = PDFAppEditContentAppearanceHelper::createRealField(paint->values, 0.0, PDFAppEditContentAppearanceHelper::PERCENT, 1, 1.0, tr("%"));
            field->setTrailingZerosHidden(true);
            field->setObjectName(QStringLiteral("editContent%1Value%2").arg(paint->name).arg(i));
            paint->shownPercents.push_back(0.0);
            paint->isPercentField.push_back(true);
            label->setBuddy(field);
            paint->valuesGrid->addWidget(label, i / 2, (i % 2) * 2);
            paint->valuesGrid->addWidget(field, i / 2, (i % 2) * 2 + 1);
            paint->labels.push_back(label);
            paint->fields.push_back(field);
            connect(field, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentFillAndStrokeCard::onComponentEntered);
        }
    }

    /// Stage E4: the items of the combo box of the color space (the frame -menus-color-space): the caption "Device"
    /// and the three device spaces, the caption "Profiles in the document" and the CalGray, CalRGB, Lab and ICC spaces,
    /// the caption "Spot colors" and the Separation and DeviceN spaces (PDFContentColorSpaces::list), the space of the
    /// paint shown, when it is none of them (Indexed, a pattern), and the row "Pattern..." of the service of the
    /// patterns. The next shape takes a device color only (its stored option, PDFContentJson::writeColor). The items are
    /// built again only when they change; the current item is the space of the paint.
    /// \param shown The space of the one color of the objects (nullptr: none, mixed or not known)
    /// \param isPattern The objects paint with a pattern
    /// An item of the combo box of the color space
    struct SpaceItem
    {
        QString text;
        int choice = CHOICE_NONE;
        bool isCaption = false;
        bool isSeparator = false;
    };

    /// A group of the menu of the color space: a separator (not in front of the first group), the caption, the spaces
    static void addSpaceGroup(const QString& caption, const std::vector<PDFContentColorSpace>& spaces, std::vector<PDFContentColorSpace>* choices, std::vector<SpaceItem>* items)
    {
        if (spaces.empty())
        {
            return;
        }
        if (!items->empty())
        {
            items->push_back(SpaceItem{ QString(), CHOICE_NONE, false, true });
        }
        items->push_back(SpaceItem{ caption, CHOICE_NONE, true, false });
        for (const PDFContentColorSpace& space : spaces)
        {
            items->push_back(SpaceItem{ space.label, int(choices->size()), false, false });
            choices->push_back(space);
        }
    }

    void updateSpaceItems(PDFAppEditContentPaintControls* paint, const PDFContentColorSpace* shown, bool isPattern, bool isNextShape)
    {
        using Item = SpaceItem;

        std::vector<PDFContentColorSpace> choices;
        std::vector<Item> items;
        const PDFContentColorSpaceList& list = m_spaceList;
        addSpaceGroup(tr("Device"), list.device, &choices, &items);
        if (!isNextShape)
        {
            addSpaceGroup(tr("Profiles in the document"), list.profiles, &choices, &items);
            addSpaceGroup(tr("Spot colors"), list.spots, &choices, &items);
        }

        // The space of the paint, when no item offers it
        int current = -1;
        for (size_t i = 0; shown && i < choices.size(); ++i)
        {
            if (choices[i].isEqual(*shown))
            {
                current = int(i);
            }
        }
        int shownItem = -1;
        if (isPattern || (shown && current < 0))
        {
            items.push_back(Item{ QString(), CHOICE_NONE, false, true });
            shownItem = int(items.size());
            // A pattern paint says "Pattern" (frame 6, the frames-against-the-plan item 5); its kind and name are the
            // tooltip of the combo (the cards Tiling pattern and Shading show them, R21-14)
            items.push_back(Item{ isPattern ? tr("Pattern") : shown->label, CHOICE_SHOWN, false, false });
        }
        paint->space->setToolTip(isPattern ? getPatternLabel(paint) : QString());

        // Pattern... of the service of package P43 (without it the row is not offered)
        if (!isNextShape && getPatternService())
        {
            items.push_back(Item{ QString(), CHOICE_NONE, false, true });
            items.push_back(Item{ tr("Pattern…"), CHOICE_PATTERN, false, false });
        }

        QString key;
        for (const Item& item : items)
        {
            key += QString::number(item.choice) + QLatin1Char(item.isCaption ? 'c' : item.isSeparator ? 's' : 'i') + item.text + QChar(0x1F);
        }

        paint->choices = std::move(choices);
        if (key != paint->itemsKey)
        {
            paint->itemsKey = key;
            paint->space->clear();
            for (const Item& item : items)
            {
                if (item.isSeparator)
                {
                    paint->space->insertSeparator(paint->space->count());
                    continue;
                }

                // A device space keeps its name as the data (as since stage E1)
                const int index = paint->space->count();
                const bool isDevice = item.choice >= 0 && paint->choices[size_t(item.choice)].isDevice();
                paint->space->addItem(item.text, isDevice ? QVariant(paint->choices[size_t(item.choice)].deviceSpace) : QVariant());
                paint->space->setItemData(index, item.choice, CHOICE_ROLE);
                if (item.isCaption)
                {
                    if (QStandardItemModel* model = qobject_cast<QStandardItemModel*>(paint->space->model()))
                    {
                        model->item(index)->setEnabled(false);
                    }
                }
            }
        }

        // The current item: the space of the paint (the item of the shown space, which is no choice)
        int currentIndex = -1;
        for (int i = 0; i < paint->space->count(); ++i)
        {
            const QVariant choice = paint->space->itemData(i, CHOICE_ROLE);
            if ((current >= 0 && choice.isValid() && choice.toInt() == current) || (shownItem >= 0 && choice.isValid() && choice.toInt() == CHOICE_SHOWN))
            {
                currentIndex = i;
                break;
            }
        }
        paint->space->setMixed(false);
        paint->space->setCurrentIndex(currentIndex);
    }

    /// The edited container is the cell of an uncolored tiling pattern (/PaintType 2): its color comes from the object
    /// that uses the pattern
    static bool isColorIgnoredCell(const PDFAppEditContentContext* context)
    {
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        return container && container->isColorIgnored();
    }

    /// The note of the card inside of such a cell (the one sentence of the check of the engine, as its refusal says it)
    static QString getColorIgnoredNote()
    {
        return tr("The cell of an uncolored pattern takes its color from the object that uses it; a color cannot be set inside of it.");
    }

    void updatePaint(PDFAppEditContentPaintControls* paint, int paintedCount, int leafCount)
    {
        // Tristate: some of the objects paint it (item 1 of FX3); the fields of a paint, which no object paints, are
        // disabled, not hidden
        paint->shownState = paintedCount == 0 ? Qt::Unchecked : (paintedCount == leafCount ? Qt::Checked : Qt::PartiallyChecked);
        paint->check->setCheckState(paint->shownState);
        paint->space->setEnabled(paint->isPainted);
        paint->swatchRow->setEnabled(paint->isPainted);
        paint->values->setEnabled(paint->isPainted);

        // Stage E4: the space - an item of the menu of the spaces, or the item of the shown space, which is no choice; the
        // one color in its resolved space (the fields of its components)
        const PDFAppEditContentMixedValue<PDFAppEditContentPaintColor>& color = paint->color;
        const bool isSpaceMixed = paint->colorSpace.isMixed();
        const std::optional<PDFAppEditContentPaintSpace>& paintSpace = paint->colorSpace.getValue();
        const bool isInherited = !isSpaceMixed && paintSpace && paintSpace->isInherited;
        const bool isPattern = !isSpaceMixed && paintSpace && paintSpace->space == "Pattern";
        const bool isNextShape = PDFAppEditContentNextShapeHelper::isNextShape(getContext());

        paint->shownColor = std::nullopt;
        std::optional<PDFContentColorSpace> shownSpace;
        if (!isSpaceMixed && paintSpace && !isPattern)
        {
            shownSpace = resolveSpace(*paintSpace);
        }
        if (shownSpace && !color.isMixed() && color.getValue())
        {
            PDFContentColor shown;
            shown.space = *shownSpace;
            shown.components = color.getValue()->components;
            if (shown.components.empty())
            {
                // The space is set (cs) and no color yet: the initial color of the space (ISO 32000-2, 8.6.8)
                shown.components = PDFContentColor::createInitial(*shownSpace).components;
            }
            if (shown.isValid())
            {
                paint->shownColor = std::move(shown);
            }
        }

        updateSpaceItems(paint, (shownSpace && !isInherited) ? &*shownSpace : nullptr, isPattern && !isInherited, isNextShape);

        // Inherited (contract 3 of pdfcontentcommands_color.h, the frames-against-the-plan item 18): the label stands,
        // where Mixed would stand
        paint->space->setPlaceholderText(isInherited ? tr("Inherited") : QString());
        if (isInherited)
        {
            paint->space->setCurrentIndex(-1);
        }
        paint->space->setMixed(isSpaceMixed);

        // The swatches (none selected when the colors differ). A pattern paint keeps them: a swatch is the one way to give
        // it a plain color again (ConvertColor leaves a pattern alone) - frame 6 draws none; for the owner (R21-14)
        updateSwatches(paint);

        // Decision 3 of the fix wave (FX26's request 1): inside of the cell of an uncolored tiling pattern a color has no
        // effect (ISO 32000-2, 8.7.3.3) and every command that sets one is refused - the row keeps its check box (the
        // painting) and shows no space, no swatches and no values; the note of the card says why (isColorIgnoredCell)
        const bool isColorIgnored = isColorIgnoredCell(getContext());
        paint->space->setVisible(!isColorIgnored);
        paint->swatchRow->setVisible(!isColorIgnored);

        // The values: one color of a space, whose components are known
        const bool hasValues = paint->shownColor.has_value() && !isInherited && !isColorIgnored;
        paint->values->setVisible(hasValues);
        if (hasValues)
        {
            const PDFContentColor& shown = *paint->shownColor;
            const QStringList labels = PDFAppEditContentAppearanceHelper::getComponentLabels(shown.space);
            ensureFields(paint, shown.components.size());
            for (size_t i = 0; i < paint->fields.size(); ++i)
            {
                const bool isShown = i < shown.components.size() && qsizetype(i) < labels.size();
                paint->labels[i]->setVisible(isShown);
                paint->fields[i]->setVisible(isShown);
                if (!isShown)
                {
                    continue;
                }

                // R7-13: the accessible name says which paint ("Fill R", "Stroke C")
                const PDFContentColorComponentInfo& info = shown.space.components[i];
                PDFDoubleSpinBox* field = paint->fields[i];
                paint->labels[i]->setText(labels[qsizetype(i)]);
                field->setAccessibleName(tr("%1 %2", "the paint and the component").arg(paint->title, labels[qsizetype(i)]));
                if (field->hasFocus())
                {
                    continue;
                }

                // Percent with one decimal for a component 0 ... 1 (owner 2026-12-04), else the number of the space: Lab in
                // its ranges, the integer of Indexed (pdfcontentcolor.h, contract 1)
                paint->isPercentField[i] = info.isPercent;
                const double factor = info.isPercent ? PDFAppEditContentAppearanceHelper::PERCENT : 1.0;
                field->setDecimals(info.isPercent ? 1 : (info.isInteger ? 0 : 2));
                field->setSingleStep(1.0);
                field->setDisplaySuffix(info.isPercent ? tr("%") : QString());
                field->setRange(info.minimum * factor, info.maximum * factor);

                // Shown rounded by the field; the value it shows is kept, so that an entry of the same value (Enter
                // without typing) writes nothing (onComponentEntered)
                field->setValue(shown.components[i] * factor);
                field->setMixed(false);
                paint->shownPercents[i] = field->value();
            }
        }
    }

    void updateSwatches(PDFAppEditContentPaintControls* paint)
    {
        // The colors of the page, then the standard colors (the same list for both rows; onSwatchClicked reads it); the
        // next shape takes a device color only (its stored option)
        std::vector<PDFAppEditContentPaintColor> pageColors = getDocumentColors();
        if (PDFAppEditContentNextShapeHelper::isNextShape(getContext()))
        {
            pageColors.erase(std::remove_if(pageColors.begin(), pageColors.end(), &PDFAppEditContentFillAndStrokeCard::isNotDevice), pageColors.end());
        }
        m_swatchColors = PDFAppEditContentAppearanceHelper::getSwatchColors(pageColors);
        const std::vector<PDFAppEditContentPaintColor>& colors = m_swatchColors;
        const PDFAppEditContentMixedValue<PDFAppEditContentPaintColor>& color = paint->color;
        const int selected = (!color.isMixed() && color.getValue()) ? PDFAppEditContentAppearanceHelper::getSelectedSwatch(colors, *color.getValue()) : -1;
        paint->swatchGroup->setExclusive(false);
        for (size_t i = 0; i < paint->swatches.size(); ++i)
        {
            PDFColorSwatch* swatch = paint->swatches[i];
            const bool isShown = i < colors.size();
            swatch->setVisible(isShown);
            if (!isShown)
            {
                swatch->setSelected(false);
                continue;
            }

            const PDFAppEditContentPaintColor& swatchColor = colors[i];
            swatch->setColor(swatchColor.color);
            // A color of the page is named by its space (a space of the document by its label) and value; a standard
            // color by its name as the annotation tools say it, its tooltip adds the space and value. The tooltip is set
            // each time: a swatch changes between the two kinds when the colors of the page change
            const std::optional<PDFContentColorSpace> swatchSpace = swatchColor.spaceObject.isNull() ? std::nullopt : resolveObject(swatchColor.spaceObject);
            const QString spaceName = swatchSpace ? swatchSpace->label : QString::fromLatin1(swatchColor.space);
            const QString value = QStringLiteral("%1 %2").arg(spaceName, swatchColor.color.name());
            const bool isNamed = !swatchColor.name.isEmpty();
            swatch->setColorName(isNamed ? swatchColor.name : value);
            swatch->setToolTip(isNamed ? tr("%1 · %2", "the name of a standard color and its space and value").arg(swatchColor.name, value) : value);

            // Contract 9, item 8: the swatch says its color by its accessible name (the name above - the owner, 2026-12-04)
            // and its row (Fill, Stroke) by its description
            swatch->setAccessibleDescription(paint->title);
            swatch->setSelected(int(i) == selected);
        }
        paint->secondSwatchLine->setVisible(colors.size() > size_t(PDFAppEditContentAppearanceHelper::SWATCH_COUNT));
        paint->swatchGroup->setExclusive(true);
    }

    /// The colors of the device spaces of the edited container (QE.9: the colors of the content open in the editor),
    /// in the order of their first use, at most SWATCH_COUNT; computed again for a new version of the container
    const std::vector<PDFAppEditContentPaintColor>& getDocumentColors()
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        // Keyed by the container object, not by its key and version: a session loaded again (reloadDocument) has the
        // same keys and versions for other content
        if (!container || m_colorsContainer.lock() == container)
        {
            return m_colors;
        }

        m_colors.clear();
        m_colorsContainer = container;

        // A walk over the whole container: one visit per node, MAXIMUM_INSPECTED_NODES visits at most
        PDFAppEditContentCardTools::SelectedNode root{ PDFContentNodeReference{ container->getKey(), container->getRoot()->getId() }, container->getRoot() };
        bool isTruncated = false;
        const std::vector<PDFContentNodePointer> leaves = PDFAppEditContentCardTools::getLeaves(*container, { root }, &PDFAppEditContentCardTools::isPaintedLeaf, &isTruncated);
        const PDFContentDisplayContext displayContext = PDFAppEditContentCardTools::getDisplayContext(context);
        for (const PDFContentNodePointer& leaf : leaves)
        {
            if (m_colors.size() >= size_t(PDFAppEditContentAppearanceHelper::SWATCH_COUNT))
            {
                break;
            }

            const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*container, leaf->getId(), displayContext);
            if (!state)
            {
                continue;
            }

            for (const bool isFill : { true, false })
            {
                const bool isPainted = isFill ? PDFAppEditContentAppearanceHelper::hasFill(*leaf, *state) : PDFAppEditContentAppearanceHelper::hasStroke(*leaf, *state);
                if (!isPainted)
                {
                    continue;
                }

                // A color of a device space or of a space of the document (an ICC profile, a spot color, ...) in its own
                // space with its components (P41's rest: a swatch takes the color as the page has it); not a pattern,
                // not a space, which cannot be read
                const PDFAppEditContentPaintColor color = completeColor(PDFAppEditContentAppearanceHelper::getPaintColor(*container, *leaf, *state, isFill));
                const bool isOfDocument = !color.spaceObject.isNull() && !color.components.empty() && color.space != "Pattern" && color.space != "Other";
                if ((color.isDevice() || isOfDocument) && color.color.isValid() && m_colors.size() < size_t(PDFAppEditContentAppearanceHelper::SWATCH_COUNT) &&
                    std::find(m_colors.cbegin(), m_colors.cend(), color) == m_colors.cend())
                {
                    m_colors.push_back(color);
                }
            }
        }
        return m_colors;
    }

    /// Stage E3: the controls show the stored appearance of the next shape (the frames of the creation tools)
    void updateNextShape()
    {
        PDFAppEditContentContext* context = getContext();
        const PDFContentShapeAppearance appearance = PDFAppEditContentShapeTools::getNextShapeAppearance(context);
        const PDFAppEditContentOptions* options = context->getOptions();
        PDFAppEditContentPaintControls* paints[] = { &m_fill, &m_stroke };
        for (int i = 0; i < 2; ++i)
        {
            PDFAppEditContentPaintControls* paint = paints[i];
            const bool isFill = i == 0;
            const bool isOn = options->getBool(QString::fromLatin1(isFill ? PDFAppEditContentOptions::NEXT_SHAPE_FILL : PDFAppEditContentOptions::NEXT_SHAPE_STROKE));
            const std::optional<PDFContentColorValue> color = PDFAppEditContentNextShapeHelper::getColor(context, isFill);
            paint->color = PDFAppEditContentMixedValue<PDFAppEditContentPaintColor>();
            paint->colorSpace = PDFAppEditContentMixedValue<PDFAppEditContentPaintSpace>();
            if (color)
            {
                paint->color.add(PDFAppEditContentNextShapeHelper::getPaintColor(context, *color));
                paint->colorSpace.add(PDFAppEditContentPaintSpace{ color->deviceSpace, PDFObject() });
            }
            paint->isPainted = isOn;
            updatePaint(paint, isOn ? 1 : 0, 1);
        }

        const double factor = PDFAppEditContentCardTools::getUnitFactor(context);
        m_widthRow->setEnabled(m_stroke.isPainted);
        m_width->setDisplaySuffix(PDFAppEditContentCardTools::getUnitSuffix(context));
        if (!m_width->hasFocus())
        {
            m_width->setValue(appearance.lineWidth / factor);
            m_width->setMixed(false);
        }
        PDFAppEditContentMixedValue<int> dash;
        dash.add(PDFAppEditContentAppearanceHelper::getDashIndex(appearance.dash));
        setComboValue(m_dash, dash);
        if (m_expanded)
        {
            PDFAppEditContentMixedValue<int> cap;
            cap.add(int(appearance.lineCap));
            PDFAppEditContentMixedValue<int> join;
            join.add(int(appearance.lineJoin));
            PDFAppEditContentMixedValue<double> miterLimit;
            miterLimit.add(appearance.miterLimit);
            m_expanded->setEnabled(m_stroke.isPainted);
            setComboValue(m_cap, cap);
            setComboValue(m_join, join);
            PDFAppEditContentAppearanceHelper::setFieldValue(m_miterLimit, miterLimit);
        }
        m_content->setEnabled(true);
        m_note->setText(isColorIgnoredCell(context) ? getColorIgnoredNote()
                                                    : tr("The appearance of every next shape, pen path and freehand curve; the objects already on the page keep their look."));
        updateEyedroppers();
    }

    /// Stage E3 (the frame -eyedropper): the eyedropper of the row of the active eyedropper is shown pressed
    void updateEyedroppers()
    {
        const QString row = PDFAppEditContentEyedropperTools::getActiveRow(getContext());
        for (PDFAppEditContentPaintControls* paint : { &m_fill, &m_stroke })
        {
            if (paint->eyedropper)
            {
                const QSignalBlocker blocker(paint->eyedropper);
                paint->eyedropper->setChecked(row == QLatin1String(paint == &m_fill ? PDFAppEditContentEyedropperTool::ROW_FILL : PDFAppEditContentEyedropperTool::ROW_STROKE));
            }
        }
    }

    /// Stage E3: the eyedropper of a row starts the tool of the eyedropper with the row ("fill", "stroke")
    void onEyedropperClicked()
    {
        PDFAppEditContentContext* context = getContext();
        if (!context)
        {
            return;
        }
        PDFAppEditContentToolRequest request;
        request.argument = sender() == m_fill.eyedropper ? QStringLiteral("fill") : QStringLiteral("stroke");
        context->getToolController()->activateTool(QString::fromLatin1(PDFAppEditContentToolIds::EYEDROPPER), request);
    }

    /// Stage E3: a change of the next shape: the options instead of a command (no undo step: an option of the tool)
    void setNextShapeProperties(const std::map<PDFContentStateProperty, PDFContentStateValue>& properties)
    {
        using Options = PDFAppEditContentOptions;
        PDFAppEditContentContext* context = getContext();
        PDFAppEditContentOptions* options = context ? context->getOptions() : nullptr;
        if (!options)
        {
            return;
        }

        for (const auto& [property, value] : properties)
        {
            switch (property)
            {
                case PDFContentStateProperty::FillColor:
                case PDFContentStateProperty::StrokeColor:
                    PDFAppEditContentNextShapeHelper::setColor(context, property == PDFContentStateProperty::FillColor, value.color.deviceSpace, value.color.components);
                    break;
                case PDFContentStateProperty::LineWidth:
                    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_WIDTH), value.real);
                    break;
                case PDFContentStateProperty::MiterLimit:
                    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_MITER_LIMIT), value.real);
                    break;
                case PDFContentStateProperty::LineCap:
                    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_CAP), int(value.integer));
                    break;
                case PDFContentStateProperty::LineJoin:
                    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_JOIN), int(value.integer));
                    break;
                case PDFContentStateProperty::DashPattern:
                    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_DASH), PDFAppEditContentNextShapeHelper::getDashText(value.dash));
                    break;
                default:
                    break;
            }
        }
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    PDFAppEditContentPaintControls* getPaintOf(const QObject* object)
    {
        for (PDFAppEditContentPaintControls* paint : { &m_fill, &m_stroke })
        {
            if (object == paint->space)
            {
                return paint;
            }
            for (PDFColorSwatch* swatch : paint->swatches)
            {
                if (object == swatch)
                {
                    return paint;
                }
            }
            for (PDFDoubleSpinBox* field : paint->fields)
            {
                if (object == field)
                {
                    return paint;
                }
            }
        }
        return nullptr;
    }

    PDFContentStateProperty getProperty(const PDFAppEditContentPaintControls* paint) const
    {
        return paint == &m_fill ? PDFContentStateProperty::FillColor : PDFContentStateProperty::StrokeColor;
    }

    /// Executes the change of the properties over the selected nodes (one undo step; the steps of a dragged value
    /// merge in the core, PDFContentCommand::mergeWith)
    void setProperties(std::map<PDFContentStateProperty, PDFContentStateValue> properties)
    {
        // The whole changeable selection (R7-1, R7-4), read when the user acts
        PDFAppEditContentContext* context = getContext();
        if (PDFAppEditContentNextShapeHelper::isNextShape(context))
        {
            setNextShapeProperties(properties);
            return;
        }
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(context));
        if (!context || nodes.empty())
        {
            return;
        }
        context->execute(PDFContentCommandFactory::createSetAppearance(nodes, std::move(properties)));
    }

    /// One property, a value per group of the objects
    using Groups = std::vector<std::pair<PDFContentStateValue, std::vector<PDFContentNodeReference>>>;

    /// The commands of the groups of the objects (one value of \p property per group) as one undo step
    void executeGroups(PDFContentStateProperty property, const Groups& groups)
    {
        PDFAppEditContentContext* context = getContext();
        if (!context || groups.empty())
        {
            return;
        }

        QPointer<PDFAppEditContentContext> guard(context);
        const bool isMacro = groups.size() > 1;
        if (isMacro)
        {
            context->beginMacro(tr("Change Appearance"));
        }
        for (const auto& group : groups)
        {
            if (!guard || PDFDeferredDeletion::isRetired(guard))
            {
                break;
            }
            std::map<PDFContentStateProperty, PDFContentStateValue> properties;
            properties[property] = group.first;
            guard->execute(PDFContentCommandFactory::createSetAppearance(group.second, std::move(properties)));
        }
        if (isMacro && guard)
        {
            guard->endMacro();
        }
    }

    void onCheckClicked()
    {
        // A click switches the paint on for all objects, unless all of them paint it already (then off); the check box
        // shows the state of the objects again when the command is refused (the notice of the context tells why: a
        // text of two modes, a clipping text)
        PDFAppEditContentPaintControls* paint = nullptr;
        for (PDFAppEditContentPaintControls* candidate : { &m_fill, &m_stroke })
        {
            paint = candidate->check == sender() ? candidate : paint;
        }
        PDFAppEditContentContext* context = getContext();
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(context));
        if (!paint || !context)
        {
            return;
        }

        if (PDFAppEditContentNextShapeHelper::isNextShape(context))
        {
            // Stage E3: the switch of the next shape (an option)
            const char* name = paint == &m_fill ? PDFAppEditContentOptions::NEXT_SHAPE_FILL : PDFAppEditContentOptions::NEXT_SHAPE_STROKE;
            context->getOptions()->setValue(QString::fromLatin1(name), !context->getOptions()->getBool(QString::fromLatin1(name)));
            if (!PDFDeferredDeletion::isRetired(this))
            {
                updateCard();
            }
            return;
        }

        QPointer<QCheckBox> check = paint->check;
        const Qt::CheckState shownState = paint->shownState;
        const bool isOn = shownState != Qt::Checked;
        check->setCheckState(isOn ? Qt::Checked : Qt::Unchecked);

        PDFContentPaintSwitches switches;
        (paint == &m_fill ? switches.fill : switches.stroke) = isOn;
        const bool isApplied = !nodes.empty() && context->execute(PDFContentCommandFactory::createSetAppearance(nodes, { }, switches));
        if (!isApplied && check && !PDFDeferredDeletion::isRetired(this))
        {
            check->setCheckState(shownState);
        }
    }

    void onSwatchClicked()
    {
        PDFAppEditContentPaintControls* paint = getPaintOf(sender());
        const int index = paint ? paint->swatchGroup->id(qobject_cast<QAbstractButton*>(sender())) : -1;
        const std::vector<PDFAppEditContentPaintColor>& colors = m_swatchColors;
        if (!paint || index < 0 || size_t(index) >= colors.size())
        {
            return;
        }

        // A color of the page in its space; a standard color in DeviceRGB - the paint takes the space of the swatch, as
        // a color of the page of another space does. A space of the document: SetColor with the space object (contract
        // 1 of pdfcontentcommands_color.h)
        const PDFAppEditContentPaintColor color = colors[size_t(index)];
        if (!color.isDevice())
        {
            const std::optional<PDFContentColorSpace> space = color.spaceObject.isNull() ? std::nullopt : resolveObject(color.spaceObject);
            PDFContentColor content;
            if (space)
            {
                content.space = *space;
                content.components = color.components;
            }
            if (space && content.isValid() && !PDFAppEditContentNextShapeHelper::isNextShape(getContext()))
            {
                setColor(paint, content);
            }
            return;
        }
        setProperties({ { getProperty(paint), PDFAppEditContentAppearanceHelper::createColorValue(color.space, color.components) } });
    }

    static bool isNotDevice(const PDFAppEditContentPaintColor& color) { return !color.isDevice(); }

    /// A new selection shows the note again (it was hidden by a conversion, frame 9); the stack updates the card itself
    void onSelectionChanged()
    {
        m_isNoteHiddenByConversion = false;
    }

    void onComponentEntered(double value)
    {
        PDFAppEditContentPaintControls* paint = getPaintOf(sender());
        if (!paint || paint->color.isMixed() || !paint->shownColor)
        {
            return;
        }

        const auto it = std::find(paint->fields.cbegin(), paint->fields.cend(), sender());
        const size_t index = size_t(it - paint->fields.cbegin());
        PDFContentColor color = *paint->shownColor;
        if (index >= color.components.size() || index >= paint->shownPercents.size())
        {
            return;
        }

        // A field of percent: the value typed is value / 100 exactly; the other components keep their stored values (not
        // the rounded ones of their fields). The value the field shows for the stored component (Enter without typing)
        // writes nothing: showing never changes the content.
        if (value == paint->shownPercents[index])
        {
            return;
        }
        color.components[index] = paint->isPercentField[index] ? value / PDFAppEditContentAppearanceHelper::PERCENT : value;

        // A device color by SetAppearance (as since stage E1; also the next shape), a space of the document by SetColor
        // (stage E4, contract 1 of pdfcontentcommands_color.h)
        if (color.space.isDevice())
        {
            setProperties({ { getProperty(paint), PDFAppEditContentAppearanceHelper::createColorValue(color.space.deviceSpace, color.components) } });
            return;
        }
        setColor(paint, color);
    }

    /// Stage E4: SetColor of one paint for the changeable selection (one command, one undo step)
    void setColor(const PDFAppEditContentPaintControls* paint, const PDFContentColor& color)
    {
        PDFAppEditContentContext* context = getContext();
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(context));
        if (!context || nodes.empty())
        {
            return;
        }

        const bool isFill = paint == &m_fill;
        context->execute(PDFContentColorCommands::createSetColor(nodes, isFill ? std::optional<PDFContentColor>(color) : std::nullopt,
                                                                 isFill ? std::nullopt : std::optional<PDFContentColor>(color)));
    }

    void onSpaceActivated(int index)
    {
        // Another device space (R7-2): each object of the core (a path, a text object as a whole) keeps its own color,
        // converted into the space (ISO 32000-2, 10.4.2, from its components); an object already in the space is left
        // as it is (choosing the space shown changes nothing); objects of the same converted color are one command, all
        // of them one undo step. A text of shows of different colors cannot be restyled part by part: it keeps its
        // colors (a notice says so); a pattern is not a color to convert (stage E4, SetPatternFill).
        PDFAppEditContentPaintControls* paint = getPaintOf(sender());
        PDFAppEditContentContext* context = getContext();
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        if (!paint || !container || index < 0)
        {
            return;
        }

        // Stage E4: the item - a space of the menu, the row "Pattern...", or an item, which is no choice
        const QVariant choiceData = paint->space->itemData(index, CHOICE_ROLE);
        const int choice = choiceData.isValid() ? choiceData.toInt() : CHOICE_NONE;
        if (choice == CHOICE_PATTERN)
        {
            // The combo shows the space of the objects again (R20-5, R21-4: a choice dismissed by Esc leaves no "Pattern..."
            // as the space of a plain fill); a chosen pattern updates the card by its command
            updateCard();
            openPatternMenu(paint);
            return;
        }
        if (choice < 0 || size_t(choice) >= paint->choices.size())
        {
            return;
        }

        const PDFContentColorSpace target = paint->choices[size_t(choice)];
        const QByteArray space = target.deviceSpace;
        const bool isFill = paint == &m_fill;
        if (!PDFAppEditContentNextShapeHelper::isNextShape(context))
        {
            // A refused or partial conversion leaves the combo showing the space of the objects (R20-5, R21-4): the card
            // is updated after the command - the last call
            const QPointer<PDFAppEditContentFillAndStrokeCard> guard(this);
            chooseSpace(paint, target);
            if (guard && !PDFDeferredDeletion::isRetired(this))
            {
                updateCard();
            }
            return;
        }

        // Stage E3: the color of the next shape converted into the space (10.4.2), as an object's
        if (!target.isDevice())
        {
            return;
        }
        const std::optional<PDFContentColorValue> color = PDFAppEditContentNextShapeHelper::getColor(context, isFill);
        if (color && color->deviceSpace != space)
        {
            PDFAppEditContentNextShapeHelper::setColor(context, isFill, space, PDFAppEditContentAppearanceHelper::convert(PDFAppEditContentNextShapeHelper::getPaintColor(context, *color), space));
        }
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    /// Stage E4: a space chosen for the paint of the selection (the frames -menus-color-space, -color-converted,
    /// -color-spot; contract 2 of pdfcontentcommands_color.h). A spot color sets its initial tint 1.00 (SetColor - no
    /// conversion); a device space or a profile converts the color of each object from its own space (one ConvertColor,
    /// one undo step) and shows the notice "convert-color" (an event notice: it leaves with the next change of the
    /// selection). A text of shows of different colors is converted show by show by the core; a text it cannot rewrite
    /// is kept (keptTextCount of the result) and the notice says so. Choosing the space shown changes nothing.
    void chooseSpace(PDFAppEditContentPaintControls* paint, const PDFContentColorSpace& target)
    {
        PDFAppEditContentContext* context = getContext();
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        if (!container)
        {
            return;
        }

        const bool isFill = paint == &m_fill;
        if (!paint->colorSpace.isMixed() && paint->shownColor && paint->shownColor->space.isEqual(target))
        {
            return;
        }

        if (target.family == PDFContentColorFamily::Separation || target.family == PDFContentColorFamily::DeviceN)
        {
            setColor(paint, PDFContentColor::createInitial(target));
            return;
        }

        // The objects of the selection (decision 2 of the last fixes of stage E4: the core converts a text of more colors
        // show by show, each color from its own space; it keeps only a text it cannot rewrite and counts it in
        // keptTextCount of the result - the card filters nothing itself, FX27a's request 1)
        std::vector<PDFContentNodeReference> nodes;
        for (const PDFAppEditContentCardTools::SelectedNode& object : PDFAppEditContentCardTools::getAppearanceObjects(*container, PDFAppEditContentCardTools::getCommandNodes(context)))
        {
            nodes.push_back(object.reference);
        }

        // The texts of the notice are read before the command (the card may be updated by it); a device space is named by
        // its colorants in the sentence of Undo (frame 9: "Undo restores the CMYK values.")
        const bool hasSource = !paint->colorSpace.isMixed() && paint->shownColor.has_value();
        const QString sourceLabel = hasSource ? paint->shownColor->space.label : QString();
        const QString sourceValues = hasSource ? getValuesName(paint->shownColor->space) : QString();
        const PDFCMS* cms = context->getSession()->getCms().data();
        const bool isCmsOff = !cms || typeid(*cms) == typeid(PDFCMSGeneric);

        QPointer<PDFAppEditContentContext> guard(context);
        bool isConverted = false;
        int keptTexts = 0;
        PDFContentColorConversionResult result;
        if (!nodes.empty())
        {
            // A refused command (a kept text alone) says its reason by the notice of the context
            const PDFContentCommandPointer command = PDFContentColorCommands::createConvertColor(nodes, target, isFill, !isFill);
            const bool isExecuted = context->execute(command);
            isConverted = isExecuted && PDFContentColorCommands::getConvertedCount(command) > 0;
            result = PDFContentColorCommands::getConversionResult(command);
            keptTexts = isExecuted ? int(std::min<size_t>(result.keptTextCount, size_t(std::numeric_limits<int>::max()))) : 0;
        }

        if (!guard || PDFDeferredDeletion::isRetired(guard) || (!isConverted && keptTexts == 0))
        {
            return;
        }

        PDFAppEditContentNoticeRequest notice;
        notice.id = QStringLiteral("convert-color");
        notice.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        notice.severity = keptTexts > 0 ? PDFAppEditContentNoticeRequest::Severity::Warning : PDFAppEditContentNoticeRequest::Severity::Information;
        QStringList texts;
        if (isConverted)
        {
            // Frame 9: the note of the card is not shown until the selection changes
            m_isNoteHiddenByConversion = true;

            // Who converted is told by the command (R20-14): the color management with its profiles and the intent
            // (frame 9), or the formulas of ISO 32000-2, 10.4.2
            notice.title = !sourceLabel.isEmpty() ? tr("Converted from %1").arg(sourceLabel) : tr("Converted to %1").arg(target.label);
            if (result.isColorManaged())
            {
                const QString intent = result.isIntentMixed ? tr("the intent of each object")
                                                            : tr("the %1 intent").arg(PDFAppEditContentColorCards::getIntentTitle(result.first.intent));
                const QString source = result.isSourceProfileMixed ? tr("the profiles of the objects") : PDFAppEditContentColorCards::getProfileTitle(result.first.sourceProfile);
                texts << tr("The color was converted from %1 to %2 by the color management with %3.")
                             .arg(source, PDFAppEditContentColorCards::getProfileTitle(result.first.targetProfile), intent);
                if (result.isByFormulas())
                {
                    texts << tr("The color management could not convert some of the colors; they were converted by the formulas of the PDF standard.");
                }
            }
            else if (isCmsOff)
            {
                texts << tr("The color management is off: the color was converted by the formulas of the PDF standard.");
            }
            else
            {
                texts << tr("The color management could not convert the color: it was converted by the formulas of the PDF standard.");
            }
            texts << (!sourceValues.isEmpty() ? tr("Undo restores the %1 values.").arg(sourceValues) : tr("Undo restores the previous values."));
        }
        if (keptTexts > 0)
        {
            texts << tr("%Ln text(s) kept their colors: they cannot be converted.", nullptr, keptTexts);
        }
        notice.text = texts.join(QLatin1Char(' '));

        // FX28 (the frame -color-converted): the status bar tells the conversion until the selection, the focus or the
        // next command changes it (PDFAppEditContentCardStack, EVENT_STATUS_PART)
        if (isConverted)
        {
            const QString status = hasSource ? tr("Color converted from %1 to %2 · Undo restores the %3 values").arg(sourceLabel, target.label, sourceValues)
                                             : tr("Color converted to %1 · Undo restores the previous values").arg(target.label);
            setEventStatusText(status);
        }
        if (guard)
        {
            guard->showNotice(notice);
        }
    }

    /// The values of a space in the sentence of Undo (frame 9: "Undo restores the CMYK values."): a device space by
    /// its colorants, another space by its label
    static QString getValuesName(const PDFContentColorSpace& space)
    {
        switch (space.family)
        {
            case PDFContentColorFamily::DeviceGray:
                return tr("Gray");
            case PDFContentColorFamily::DeviceRGB:
                return tr("RGB");
            case PDFContentColorFamily::DeviceCMYK:
                return tr("CMYK");
            default:
                return space.label;
        }
    }

    // ---- stage E4: the patterns of package P43 ----

    PDFAppEditContentPatternService* getPatternService() const
    {
        const PDFAppEditContentContext* context = getContext();
        return context ? qobject_cast<PDFAppEditContentPatternService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS))) : nullptr;
    }

    /// The label of a pattern paint: of the service (the kind and the name of the pattern), else "Pattern"
    QString getPatternLabel(const PDFAppEditContentPaintControls* paint) const
    {
        const PDFAppEditContentPatternService* service = getPatternService();
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(getContext()));
        const QString label = (service && !nodes.empty()) ? service->getPaintLabel(nodes.front(), paint == &m_stroke) : QString();
        return !label.isEmpty() ? label : tr("Pattern");
    }

    /// The row "Pattern...": the choices of the service in a menu by popup() (no nested event loop); the menu is owned
    /// by the card (PDFDeferredDeletion::setOwner) and closes itself
    void openPatternMenu(PDFAppEditContentPaintControls* paint)
    {
        PDFAppEditContentPatternService* service = getPatternService();
        if (!service || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }

        if (QMenu* oldMenu = m_patternMenu.data())
        {
            m_patternMenu = nullptr;
            oldMenu->close();
            PDFDeferredDeletion::retire(oldMenu);
        }

        const bool isStroking = paint == &m_stroke;
        QMenu* menu = new QMenu(window());
        menu->setObjectName(QStringLiteral("editContent%1PatternMenu").arg(paint->name));
        PDFDeferredDeletion::setOwner(menu, this);
        menu->setLayoutDirection(layoutDirection());
        for (const PDFAppEditContentPatternChoice& choice : service->getChoices(isStroking))
        {
            if (choice.isSeparated)
            {
                menu->addSeparator();
            }
            QAction* action = menu->addAction(choice.title);
            action->setObjectName(QStringLiteral("editContent%1Pattern-%2").arg(paint->name, choice.id));
            action->setData(choice.id);
            action->setProperty(PATTERN_STROKE_PROPERTY, isStroking);
            action->setCheckable(choice.isCurrent);
            action->setChecked(choice.isCurrent);
        }
        connect(menu, &QMenu::triggered, this, &PDFAppEditContentFillAndStrokeCard::onPatternTriggered);
        m_patternMenu = menu;
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(paint->space->mapToGlobal(QPoint(0, paint->space->height())));
    }

    /// The property of an action of the menu of the patterns: the stroke (else the fill)
    static constexpr const char* PATTERN_STROKE_PROPERTY = "editContentPatternStroke";

    void onPatternTriggered(QAction* action)
    {
        // Only the request: Qt reads the menu after triggered (CLAUDE.md), the choice runs from the event loop
        if (!action || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        m_pendingPatternChoice = action->data().toString();
        m_isPendingPatternStroke = action->property(PATTERN_STROKE_PROPERTY).toBool();
        QMetaObject::invokeMethod(this, &PDFAppEditContentFillAndStrokeCard::onPatternChosen, Qt::QueuedConnection);
    }

    void onPatternChosen()
    {
        const QString choice = std::exchange(m_pendingPatternChoice, QString());
        PDFAppEditContentPatternService* service = getPatternService();
        if (service && !choice.isEmpty() && !PDFDeferredDeletion::isRetired(this))
        {
            // The last call: the service executes the command of P43 (SetPatternFill)
            service->choose(choice, m_isPendingPatternStroke);
        }
    }

    // ---- stage E4: the spaces of the document ----

    /// The caches of the card follow the edited container (a new version or a reloaded session: the spaces are read
    /// again) and the number of the loaded containers (a form loaded adds its spaces to the menu)
    void refreshCaches()
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        const size_t containerCount = session ? session->getContainerKeys().size() : 0;
        if (m_cacheContainer.lock() == container && m_cacheContainerCount == containerCount && container)
        {
            return;
        }

        m_cacheContainer = container;
        m_cacheContainerCount = containerCount;
        m_spaceCache.clear();
        m_spaceList = PDFContentColorSpaces::list(session);
    }

    /// The family of a color of a space of the document (the object resolved once per version of the container)
    PDFAppEditContentPaintColor completeColor(PDFAppEditContentPaintColor color)
    {
        if (!color.spaceObject.isNull())
        {
            const std::optional<PDFContentColorSpace> space = resolveObject(color.spaceObject);
            color.space = (space && space->isValid()) ? QByteArray(getFamilyKey(space->family)) : QByteArray("Other");
        }
        return color;
    }

    static PDFAppEditContentPaintSpace getPaintSpace(const PDFAppEditContentPaintColor& color)
    {
        return PDFAppEditContentPaintSpace{ color.space, color.spaceObject, color.isInherited };
    }

    /// A family as the bytes of PDFAppEditContentPaintColor::space
    static const char* getFamilyKey(PDFContentColorFamily family)
    {
        switch (family)
        {
            case PDFContentColorFamily::DeviceGray: return "DeviceGray";
            case PDFContentColorFamily::DeviceRGB: return "DeviceRGB";
            case PDFContentColorFamily::DeviceCMYK: return "DeviceCMYK";
            case PDFContentColorFamily::CalGray: return "CalGray";
            case PDFContentColorFamily::CalRGB: return "CalRGB";
            case PDFContentColorFamily::Lab: return "Lab";
            case PDFContentColorFamily::ICCBased: return "ICCBased";
            case PDFContentColorFamily::Indexed: return "Indexed";
            case PDFContentColorFamily::Separation: return "Separation";
            case PDFContentColorFamily::DeviceN: return "DeviceN";
            case PDFContentColorFamily::Pattern: return "Pattern";
            case PDFContentColorFamily::Unknown: break;
        }
        return "Other";
    }

    /// A color space object resolved by the core (cached: at most MAXIMUM_CACHED_SPACES objects per version of the
    /// container; beyond it each one is resolved when asked)
    std::optional<PDFContentColorSpace> resolveObject(const PDFObject& object)
    {
        for (const auto& item : m_spaceCache)
        {
            if (item.first == object)
            {
                return item.second;
            }
        }

        const PDFAppEditContentContext* context = getContext();
        std::optional<PDFContentColorSpace> space = PDFContentColorSpaces::resolve(context ? context->getSession() : nullptr, object, nullptr);
        if (m_spaceCache.size() < MAXIMUM_CACHED_SPACES)
        {
            m_spaceCache.emplace_back(object, space);
        }
        return space;
    }

    static constexpr size_t MAXIMUM_CACHED_SPACES = 64;

    /// The space of the combo box of a paint: a device space, a space of the document, or - when it cannot be read - a
    /// space of no family, labeled by its family name (it is shown, nothing is offered for it)
    std::optional<PDFContentColorSpace> resolveSpace(const PDFAppEditContentPaintSpace& space)
    {
        if (space.spaceObject.isNull())
        {
            for (const PDFContentColorFamily family : { PDFContentColorFamily::DeviceGray, PDFContentColorFamily::DeviceRGB, PDFContentColorFamily::DeviceCMYK })
            {
                if (space.space == getFamilyKey(family))
                {
                    return PDFContentColorSpace::createDevice(family);
                }
            }
        }
        else if (std::optional<PDFContentColorSpace> resolved = resolveObject(space.spaceObject); resolved && resolved->isValid())
        {
            return resolved;
        }

        if (space.space.isEmpty())
        {
            return std::nullopt;
        }

        PDFContentColorSpace unknown;
        unknown.label = space.space == "Other" ? tr("Other") : QString::fromLatin1(space.space);
        return unknown;
    }

    /// Stage E4 (the frame -color-spot): the note of one Separation color - its alternate color, the tint transform
    /// applied to the tint (ISO 32000-2, 8.6.6.4), four numbers with two decimals; empty for any other color
    QString getSpotNote(const PDFAppEditContentPaintControls& paint) const
    {
        if (!paint.shownColor || paint.shownColor->space.family != PDFContentColorFamily::Separation || paint.shownColor->components.size() != 1)
        {
            return QString();
        }

        const PDFContentColorSpace& space = paint.shownColor->space;
        if (space.isNone)
        {
            return tr("Spot color (Separation) of the colorant None: it paints nothing.");
        }

        const PDFAppEditContentContext* context = getContext();
        const std::optional<std::vector<PDFReal>> alternate = PDFContentColorSpaces::getAlternateComponents(context ? context->getSession() : nullptr, *paint.shownColor);
        if (!alternate)
        {
            return QString();
        }

        // Two decimals as the frame shows them ("1.00 · 0.75 · 0.00 · 0.00"), in the locale of the user interface
        const QLocale locale = PDFAppLocale::getUiLocale();
        QStringList values;
        for (const PDFReal component : *alternate)
        {
            values << locale.toString(component, 'f', 2);
        }

        return tr("Spot color (Separation) with the alternate %1 %2. The editing view draws it by its alternate color; Preview shows the separation.")
            .arg(PDFContentColorSpaces::getFamilyName(space.baseFamily), values.join(QStringLiteral(" · ")));
    }

    /// Stage E4 (owner 2026-12-05): an arrow key on a focused swatch moves the focus inside of its row only - Left and
    /// Right to the neighbor (mirrored in the right-to-left layout), Up and Down to the line above or below, Home and End
    /// to the first and the last swatch shown; no color is taken (Space and Enter take it, as a click). The row stays
    /// one stop of Tab (its exclusive group). As PDFColorSwatchRow::moveFocus of the Fluent library.
    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::KeyPress)
        {
            const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
            const int key = keyEvent->key();
            const bool isNavigation = key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Home || key == Qt::Key_End;
            PDFColorSwatch* swatch = qobject_cast<PDFColorSwatch*>(watched);
            PDFAppEditContentPaintControls* paint = swatch ? getPaintOf(swatch) : nullptr;
            if (isNavigation && paint)
            {
                // With Shift or Ctrl too (R20-13): QAbstractButton would click the neighbor of the exclusive group for
                // any modifier - a modified arrow is a plain navigation here
                moveSwatchFocus(paint, swatch, key);
                return true;
            }

            // The closed combo box of the color space (R21-5): Up, Down, Home, End, Page Up, Page Down and a typed letter
            // would choose the neighbor item at once (QComboBox emits activated) - a conversion per key press. They open
            // the list instead; the space is taken by a choice in the list (or Enter there), as a click takes it
            PDFComboBox* combo = qobject_cast<PDFComboBox*>(watched);
            const bool isSpaceCombo = combo && (combo == m_fill.space || combo == m_stroke.space);
            const bool isListKey = key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Home || key == Qt::Key_End || key == Qt::Key_PageUp || key == Qt::Key_PageDown;
            const bool isTyped = !keyEvent->text().isEmpty() && keyEvent->text().front().isPrint() && !keyEvent->text().front().isSpace() &&
                                 !(keyEvent->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
            if (isSpaceCombo && combo->isEnabled() && (isListKey || isTyped) && !(keyEvent->modifiers() & Qt::AltModifier))
            {
                combo->showPopup();
                return true;
            }
        }
        return PDFAppEditContentCard::eventFilter(watched, event);
    }

    void moveSwatchFocus(PDFAppEditContentPaintControls* paint, PDFColorSwatch* swatch, int key)
    {
        std::vector<PDFColorSwatch*> shown;
        for (PDFColorSwatch* item : paint->swatches)
        {
            if (!item->isHidden())
            {
                shown.push_back(item);
            }
        }

        const auto it = std::find(shown.cbegin(), shown.cend(), swatch);
        if (it == shown.cend())
        {
            return;
        }

        const int index = int(it - shown.cbegin());
        const int count = int(shown.size());
        const int line = PDFAppEditContentAppearanceHelper::SWATCH_COUNT;
        const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
        int target = index;
        switch (key)
        {
            case Qt::Key_Left:
                target = isRightToLeft ? index + 1 : index - 1;
                break;
            case Qt::Key_Right:
                target = isRightToLeft ? index - 1 : index + 1;
                break;
            case Qt::Key_Up:
                target = index - line >= 0 ? index - line : index;
                break;
            case Qt::Key_Down:
                target = index + line < count ? index + line : index;
                break;
            case Qt::Key_Home:
                target = 0;
                break;
            case Qt::Key_End:
                target = count - 1;
                break;
            default:
                break;
        }

        target = qBound(0, target, count - 1);
        if (target != index)
        {
            shown[size_t(target)]->setFocus(target < index ? Qt::BacktabFocusReason : Qt::TabFocusReason);
        }
    }

    void onWidthEntered(double value)
    {
        // The width is typed in the units of the page (R7-6, QE.6): each object gets the width in its own space, the
        // typed width divided by the scale of its matrix to the page. Objects of one scale are one command - the whole
        // changeable selection, when all of them have it; all of them one undo step.
        PDFAppEditContentContext* context = getContext();
        if (PDFAppEditContentNextShapeHelper::isNextShape(context))
        {
            // Stage E3: the width of the next shape (points of the default space of the container, as AddPath takes it)
            setNextShapeProperties({ { PDFContentStateProperty::LineWidth, PDFAppEditContentAppearanceHelper::createRealValue(value * PDFAppEditContentCardTools::getUnitFactor(context)) } });
            return;
        }
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        const std::optional<QTransform> containerToPage = PDFAppEditContentCardTools::getContainerToDisplayed(context);
        if (!container || !containerToPage)
        {
            return;
        }

        const double width = value * PDFAppEditContentCardTools::getUnitFactor(context);
        const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getCommandNodes(context);
        const PDFContentDisplayContext displayContext = PDFAppEditContentCardTools::getDisplayContext(context);
        std::map<double, size_t> groupIndices;
        Groups groups;
        for (const PDFAppEditContentCardTools::SelectedNode& object : PDFAppEditContentCardTools::getAppearanceObjects(*container, nodes))
        {
            const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*container, object.node->getId(), displayContext);
            const double scale = state ? PDFAppEditContentAppearanceHelper::getLineScale(state->matrix * *containerToPage, nullptr) : 0.0;
            if (!(scale > 1e-12) || !std::isfinite(scale))
            {
                continue;
            }

            const double nodeWidth = width / scale;
            auto it = groupIndices.find(nodeWidth);
            if (it == groupIndices.end())
            {
                it = groupIndices.emplace(nodeWidth, groups.size()).first;
                groups.emplace_back(PDFAppEditContentAppearanceHelper::createRealValue(nodeWidth), std::vector<PDFContentNodeReference>());
            }
            groups[it->second].second.push_back(object.reference);
        }

        if (groups.size() == 1)
        {
            // One scale: the command over the selected nodes (as every other field; the steps of the arrows merge)
            setProperties({ { PDFContentStateProperty::LineWidth, groups.front().first } });
            return;
        }
        executeGroups(PDFContentStateProperty::LineWidth, groups);
    }

    void onMiterLimitEntered(double value)
    {
        setProperties({ { PDFContentStateProperty::MiterLimit, PDFAppEditContentAppearanceHelper::createRealValue(value) } });
    }

    void onDashActivated(int index)
    {
        if (index < 0)
        {
            return;
        }
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Dash;
        value.dash = PDFAppEditContentAppearanceHelper::getDashPattern(index);
        setProperties({ { PDFContentStateProperty::DashPattern, value } });
    }

    void onCapActivated(int index)
    {
        if (index >= 0)
        {
            setProperties({ { PDFContentStateProperty::LineCap, PDFAppEditContentAppearanceHelper::createIntegerValue(index) } });
        }
    }

    void onJoinActivated(int index)
    {
        if (index >= 0)
        {
            setProperties({ { PDFContentStateProperty::LineJoin, PDFAppEditContentAppearanceHelper::createIntegerValue(index) } });
        }
    }

    static void setComboValue(PDFComboBox* combo, const PDFAppEditContentMixedValue<int>& value)
    {
        combo->setMixed(false);
        combo->setCurrentIndex(std::max(value.getValue().value_or(0), 0));
        combo->setMixed(value.isMixed() || value.getValue().value_or(0) < 0);
    }

    PDFExpanderCard* m_section = nullptr;
    PDFAppEditContentPaintControls m_fill;
    PDFAppEditContentPaintControls m_stroke;
    QWidget* m_widthRow = nullptr;
    PDFDoubleSpinBox* m_width = nullptr;
    PDFComboBox* m_dash = nullptr;
    PDFLabel* m_note = nullptr;
    QWidget* m_content = nullptr;
    QPointer<QWidget> m_expanded;               ///< The expanded part of the section (created once)
    QPointer<PDFComboBox> m_cap;
    QPointer<PDFComboBox> m_join;
    QPointer<PDFDoubleSpinBox> m_miterLimit;
    std::vector<PDFAppEditContentPaintColor> m_colors;
    std::weak_ptr<const PDFContentContainer> m_colorsContainer;     ///< The container version of m_colors (a reloaded session has other objects)
    std::vector<PDFAppEditContentPaintColor> m_swatchColors;        ///< The colors of the swatches shown (m_colors, then the standard colors)

    // Stage E4
    PDFContentColorSpaceList m_spaceList = PDFContentColorSpaces::list(nullptr);   ///< The spaces of the menu (refreshCaches)
    std::vector<std::pair<PDFObject, std::optional<PDFContentColorSpace>>> m_spaceCache;   ///< The objects resolved for the version of the container
    std::weak_ptr<const PDFContentContainer> m_cacheContainer;      ///< The version of the container of the caches
    size_t m_cacheContainerCount = 0;                               ///< The number of the loaded containers of the caches
    QPointer<QMenu> m_patternMenu;                                  ///< The menu of "Pattern..." (owned by the card, PDFDeferredDeletion::setOwner)
    QString m_pendingPatternChoice;                                 ///< The choice of the menu, which runs from the event loop
    bool m_isPendingPatternStroke = false;
    bool m_isNoteHiddenByConversion = false;                        ///< A conversion hid the note until the selection changes (frame 9)
};

/// The card Transparency (-transparency): the opacity of the fill and of the stroke, the blend mode
class PDFAppEditContentTransparencyCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTransparencyCard)

public:
    explicit PDFAppEditContentTransparencyCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::TRANSPARENCY), parent)
    {
        m_section = addSection(tr("Transparency"));
        QVBoxLayout* layout = nullptr;
        QWidget* expanded = PDFAppEditContentCardTools::createColumn(m_section, &layout);
        m_fillOpacity = PDFAppEditContentAppearanceHelper::createRealField(expanded, 0.0, 100.0, 0, 1.0, tr("%"));
        m_fillOpacity->setObjectName(QStringLiteral("editContentFillOpacity"));
        m_strokeOpacity = PDFAppEditContentAppearanceHelper::createRealField(expanded, 0.0, 100.0, 0, 1.0, tr("%"));
        m_strokeOpacity->setObjectName(QStringLiteral("editContentStrokeOpacity"));
        m_blendMode = new PDFComboBox(expanded);
        m_blendMode->setObjectName(QStringLiteral("editContentBlendMode"));
        m_blendMode->setCompact(true);
        for (int i = 0; i < int(PDFAppEditContentAppearanceHelper::BLEND_MODE_NAMES.size()); ++i)
        {
            m_blendMode->addItem(PDFAppEditContentAppearanceHelper::getBlendModeTitle(i), QByteArray(PDFAppEditContentAppearanceHelper::BLEND_MODE_NAMES[size_t(i)]));
        }
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Fill opacity"), m_fillOpacity, expanded));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Stroke opacity"), m_strokeOpacity, expanded));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Blend mode"), m_blendMode, expanded, 150));

        // Stage E4: the rows other packages add to this card (the rows of a transparency group), under the rows of
        // the card and above its notes; each is shown while its entry says so (updateCardRows)
        const PDFAppEditContentRegistry* registry = context ? context->getRegistry() : nullptr;
        if (registry)
        {
            for (const PDFAppEditContentCardRowEntry* entry : registry->getCardRows(QLatin1String(PDFAppEditContentCardIds::TRANSPARENCY)))
            {
                if (QWidget* row = entry->createRow(context, expanded))
                {
                    row->setVisible(false);
                    layout->addWidget(row);
                    m_cardRows.emplace_back(entry, row);
                }
            }
        }

        m_objectNote = PDFAppEditContentCardTools::createNote(tr("Opacity and the common blend modes are drawn while editing. Hue, Saturation, Color and Luminosity are exact only in Preview."), expanded);
        m_objectNote->setObjectName(QStringLiteral("editContentTransparencyNote"));
        layout->addWidget(m_objectNote);
        m_softMask = PDFAppEditContentCardTools::createNote(tr("A soft mask is in effect; it is drawn exactly only in Preview."), expanded);
        m_softMask->setObjectName(QStringLiteral("editContentSoftMask"));
        layout->addWidget(m_softMask);
        m_section->setExpandedWidget(expanded);
        m_content = expanded;

        connect(m_fillOpacity, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTransparencyCard::onFillOpacityEntered);
        connect(m_strokeOpacity, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTransparencyCard::onStrokeOpacityEntered);
        connect(m_blendMode, &PDFComboBox::activated, this, &PDFAppEditContentTransparencyCard::onBlendModeActivated);
    }

    /// FX28 (the frame -transparency): any part of the card with the focus; nothing for the next shape (a creation tool
    /// says what it does)
    virtual QString getFocusStatusText(const QWidget* focused) const override
    {
        if (!focused || PDFAppEditContentNextShapeHelper::isNextShape(getContext()))
        {
            return QString();
        }
        return tr("Opacity and blend mode of the selection");
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        if (!container)
        {
            return;
        }

        // Stage E3: the next shape is opaque and Normal (AddPath resets the transparency of its place); no option sets it
        const bool isNextShape = PDFAppEditContentNextShapeHelper::isNextShape(context);
        updateCardRows(context, !isNextShape);
        if (isNextShape)
        {
            m_content->setEnabled(false);
            PDFAppEditContentMixedValue<double> opaque;
            opaque.add(1.0);
            PDFAppEditContentAppearanceHelper::setFieldValue(m_fillOpacity, opaque, 100.0);
            PDFAppEditContentAppearanceHelper::setFieldValue(m_strokeOpacity, opaque, 100.0);
            m_blendMode->setMixed(false);
            m_blendMode->setCurrentIndex(0);
            m_softMask->setVisible(false);
            m_section->setSummaryText(tr("Opacity %1 · blend mode %2").arg(tr("%1 %").arg(PDFAppEditContentCardTools::formatReal(100.0, 0)), PDFAppEditContentAppearanceHelper::getBlendModeTitle(0)));
            return;
        }

        // The values of the inspected nodes (bounded); the command takes the whole changeable selection (R7-1, R7-4)
        bool isTruncated = false;
        bool isChangeable = false;
        const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getInspectedNodes(context, &isTruncated, &isChangeable);
        m_content->setEnabled(isChangeable);
        bool isLeavesTruncated = false;
        const std::vector<PDFContentNodePointer> leaves = PDFAppEditContentCardTools::getLeaves(*container, nodes, &PDFAppEditContentCardTools::isDrawingLeaf, &isLeavesTruncated);
        const PDFContentDisplayContext displayContext = PDFAppEditContentCardTools::getDisplayContext(context);

        PDFAppEditContentMixedValue<double> fillOpacity;
        PDFAppEditContentMixedValue<double> strokeOpacity;
        PDFAppEditContentMixedValue<int> blendMode;
        bool hasSoftMask = false;
        for (const PDFContentNodePointer& leaf : leaves)
        {
            const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*container, leaf->getId(), displayContext);
            if (state)
            {
                fillOpacity.add(state->alphaFilling);
                strokeOpacity.add(state->alphaStroking);
                blendMode.add(PDFAppEditContentAppearanceHelper::getBlendModeIndex(state->blendMode));
                hasSoftMask = hasSoftMask || state->hasSoftMask;
            }
        }
        if (isTruncated || isLeavesTruncated)
        {
            fillOpacity.add(-1.0);
            strokeOpacity.add(-1.0);
            blendMode.add(-1);
        }

        PDFAppEditContentAppearanceHelper::setFieldValue(m_fillOpacity, fillOpacity, 100.0);
        PDFAppEditContentAppearanceHelper::setFieldValue(m_strokeOpacity, strokeOpacity, 100.0);
        m_blendMode->setMixed(false);
        m_blendMode->setCurrentIndex(std::max(blendMode.getValue().value_or(0), 0));
        m_blendMode->setMixed(blendMode.isMixed() || blendMode.getValue().value_or(0) < 0);
        m_softMask->setVisible(hasSoftMask);

        // The summary of the collapsed card (edit-content-v2 1647:21850: "Opacity 100 % · blend mode Normal")
        const QString mixed = tr("Mixed");
        const QString opacity = fillOpacity.isMixed() ? mixed : tr("%1 %").arg(PDFAppEditContentCardTools::formatReal(fillOpacity.getValue().value_or(1.0) * 100.0, 0));
        const QString blend = blendMode.isMixed() || blendMode.getValue().value_or(0) < 0 ? mixed : PDFAppEditContentAppearanceHelper::getBlendModeTitle(blendMode.getValue().value_or(0));
        m_section->setSummaryText(tr("Opacity %1 · blend mode %2").arg(opacity, blend));
    }

    virtual void commitPendingEdit() override
    {
        QPointer<PDFDoubleSpinBox> strokeOpacity = m_strokeOpacity;
        m_fillOpacity->commitEntry();
        if (strokeOpacity && !PDFDeferredDeletion::isRetired(this))
        {
            strokeOpacity->commitEntry();
        }
    }

    virtual void discardPendingEdit() override
    {
        m_fillOpacity->setValue(m_fillOpacity->value());
        m_strokeOpacity->setValue(m_strokeOpacity->value());
    }

private:
    void setTransparency(std::optional<PDFReal> alphaStroking, std::optional<PDFReal> alphaFilling, std::optional<QByteArray> blendMode)
    {
        PDFAppEditContentContext* context = getContext();
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(context));
        if (context && !nodes.empty())
        {
            context->execute(PDFContentCommandFactory::createSetTransparency(nodes, alphaStroking, alphaFilling, blendMode));
        }
    }

    void onFillOpacityEntered(double value)
    {
        setTransparency(std::nullopt, value / 100.0, std::nullopt);
    }

    void onStrokeOpacityEntered(double value)
    {
        setTransparency(value / 100.0, std::nullopt, std::nullopt);
    }

    void onBlendModeActivated(int index)
    {
        if (index >= 0)
        {
            setTransparency(std::nullopt, std::nullopt, m_blendMode->itemData(index).toByteArray());
        }
    }

    PDFExpanderCard* m_section = nullptr;
    PDFDoubleSpinBox* m_fillOpacity = nullptr;
    PDFDoubleSpinBox* m_strokeOpacity = nullptr;
    /// Stage E4: shows the rows of other packages (PDFAppEditContentCardRowEntry), whose entries say isShown for
    /// the state of now; none of them, when \p isAllowed is false
    void updateCardRows(const PDFAppEditContentContext* context, bool isAllowed)
    {
        // FX26's request 2: the rows of a transparency group carry the note of frame 4 - the note of a single object goes
        // while they are shown
        bool isGroupShown = false;
        for (const auto& [entry, row] : m_cardRows)
        {
            if (row)
            {
                const bool isShown = isAllowed && entry->isShown(context);
                row->setVisible(isShown);
                isGroupShown = isGroupShown || (isShown && entry->getId() == QLatin1String(TRANSPARENCY_GROUP_ROW));
            }
        }
        m_objectNote->setVisible(!isGroupShown);
    }

    /// The identifier of the row entry of a transparency group (pdfappeditcontentcards_groups.cpp)
    static constexpr const char* TRANSPARENCY_GROUP_ROW = "transparency-group";

    PDFComboBox* m_blendMode = nullptr;
    PDFLabel* m_objectNote = nullptr;   ///< The note of single objects (hidden for a transparency group)
    PDFLabel* m_softMask = nullptr;
    QWidget* m_content = nullptr;
    std::vector<std::pair<const PDFAppEditContentCardRowEntry*, QPointer<QWidget>>> m_cardRows;    ///< Stage E4: the rows of other packages in this card; the entries live as long as the registry
};

/// The entry of the card Fill and stroke: a selected object paints a fill or a stroke
class PDFAppEditContentFillAndStrokeCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::FILL_AND_STROKE); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        // Stage E3: a creation tool shows the next shape
        return PDFAppEditContentNextShapeHelper::isNextShape(context) ||
               (PDFAppEditContentCardTools::isSelectionStateShown(context) && !context->getSelection()->isEmpty() && PDFAppEditContentAppearanceHelper::hasPaintedLeaf(context));
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentFillAndStrokeCard(context, parent); }
};

/// The entry of the card Transparency: an object is selected
class PDFAppEditContentTransparencyCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::TRANSPARENCY); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        // Stage E3: a creation tool shows the transparency of the next shape (AddPath: 100 %, Normal)
        return PDFAppEditContentNextShapeHelper::isNextShape(context) || (PDFAppEditContentCardTools::isSelectionStateShown(context) && !context->getSelection()->isEmpty());
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentTransparencyCard(context, parent); }
};

void PDFAppEditContentAppearanceCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentFillAndStrokeCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentTransparencyCardEntry>());
}

}   // namespace pdf
