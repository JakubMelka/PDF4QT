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

#ifndef PDFPAGECONTENTPROCESSOR_H
#define PDFPAGECONTENTPROCESSOR_H

#include "pdfrenderer.h"
#include "pdfcolorspaces.h"
#include "pdfflatarray.h"
#include "pdfparser.h"
#include "pdffont.h"
#include "pdfutils.h"
#include "pdfmeshqualitysettings.h"
#include "pdfblendfunction.h"
#include "pdftextlayout.h"
#include "pdfoperationcontrol.h"

#include <QVector>
#include <QTransform>
#include <QPainterPath>
#include <QSharedPointer>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <stack>
#include <tuple>
#include <vector>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace pdf
{
class PDFCMS;
class PDFMesh;
class PDFImage;
class PDFTilingPattern;
class PDFPattern;
class PDFShadingPattern;
class PDFPatternColorSpace;
class PDFOptionalContentActivity;
class PDFDeviceGeometry;

static constexpr const char* PDF_RESOURCE_EXTGSTATE = "ExtGState";


class PDF4QTLIBCORESHARED_EXPORT PDFLineDashPattern
{
public:
    inline PDFLineDashPattern() = default;
    explicit PDFLineDashPattern(const std::vector<PDFReal>& dashArray, PDFReal dashOffset);

    inline const std::vector<PDFReal>& getDashArray() const { return m_dashArray; }
    inline void setDashArray(const std::vector<PDFReal>& dashArray) { m_dashArray = dashArray; }

    inline PDFReal getDashOffset() const { return m_dashOffset; }
    inline void setDashOffset(PDFReal dashOffset) { m_dashOffset = dashOffset; }

    inline bool operator==(const PDFLineDashPattern& other) const { return m_dashArray == other.m_dashArray && m_dashOffset == other.m_dashOffset; }
    inline bool operator!=(const PDFLineDashPattern& other) const { return !(*this == other); }

    /// Is line solid? Function returns true, if yes.
    bool isSolid() const { return m_dashArray.empty(); }

    /// Fix line dash pattern according to the specification
    void fix();

    /// Create dash pattern for QPen.
    /// \param penWidthF Width of the pen.
    /// \note Dash pattern in QPen is in pen width units. A pen of the width 0 (the thinnest line of the
    ///       device) has no such unit: its pattern stays in the units of the user space
    ///       (PDFDeviceGeometry::getStroke counts with it).
    QVector<qreal> createForQPen(qreal penWidthF) const;

    /// Create dash offset for QPen, it is in the same units as \p createForQPen
    /// \param penWidthF Width of the pen.
    qreal createOffsetForQPen(qreal penWidthF) const;

private:
    std::vector<PDFReal> m_dashArray;
    PDFReal m_dashOffset = 0.0;
};

struct PDFOverprintMode
{
    bool overprintStroking = false;
    bool overprintFilling = false;
    int overprintMode = 0;

    inline bool operator==(const PDFOverprintMode& other) const
    {
        return std::tie(overprintStroking, overprintFilling, overprintMode) == std::tie(other.overprintStroking, other.overprintFilling, other.overprintMode);
    }
    inline bool operator!=(const PDFOverprintMode& other) const
    {
        return !(*this == other);
    }
};

struct PDFPatternSource;
using PDFPatternSourcePointer = std::shared_ptr<const PDFPatternSource>;

/// Represents graphic state of the PDF (holding current graphic state parameters).
/// Please see PDF Reference 1.7, Chapter 4.3 "Graphic State"
class PDF4QTLIBCORESHARED_EXPORT PDFPageContentProcessorState
{
public:
    explicit PDFPageContentProcessorState();
    ~PDFPageContentProcessorState();

    PDFPageContentProcessorState(const PDFPageContentProcessorState&) = default;
    PDFPageContentProcessorState(PDFPageContentProcessorState&&) = default;

    PDFPageContentProcessorState& operator=(PDFPageContentProcessorState&&) = delete;
    PDFPageContentProcessorState& operator=(const PDFPageContentProcessorState& other);

    enum StateFlag : uint64_t
    {
        StateUnchanged                      = 0x0000000000000000,
        StateCurrentTransformationMatrix    = 0x0000000000000001,
        StateStrokeColorSpace               = 0x0000000000000002,
        StateFillColorSpace                 = 0x0000000000000004,
        StateStrokeColor                    = 0x0000000000000008,
        StateFillColor                      = 0x0000000000000010,
        StateLineWidth                      = 0x0000000000000020,
        StateLineCapStyle                   = 0x0000000000000040,
        StateLineJoinStyle                  = 0x0000000000000080,
        StateMitterLimit                    = 0x0000000000000100,
        StateLineDashPattern                = 0x0000000000000200,
        StateRenderingIntentName            = 0x0000000000000400,
        StateFlatness                       = 0x0000000000000800,
        StateSmoothness                     = 0x0000000000001000,
        StateTextMatrix                     = 0x0000000000002000,
        StateTextLineMatrix                 = 0x0000000000004000,
        StateTextCharacterSpacing           = 0x0000000000008000,
        StateTextWordSpacing                = 0x0000000000010000,
        StateTextHorizontalScaling          = 0x0000000000020000,
        StateTextLeading                    = 0x0000000000040000,
        StateTextFont                       = 0x0000000000080000,
        StateTextFontSize                   = 0x0000000000100000,
        StateTextRenderingMode              = 0x0000000000200000,
        StateTextRise                       = 0x0000000000400000,
        StateTextKnockout                   = 0x0000000000800000,
        StateAlphaStroking                  = 0x0000000001000000,
        StateAlphaFilling                   = 0x0000000002000000,
        StateBlendMode                      = 0x0000000004000000,
        StateRenderingIntent                = 0x0000000008000000,
        StateOverprint                      = 0x0000000010000000,
        StateAlphaIsShape                   = 0x0000000020000000,
        StateStrokeAdjustment               = 0x0000000040000000,
        StateSoftMask                       = 0x0000000080000000,
        StateBlackPointCompensation         = 0x0000000100000000,
        StateBlackGenerationFunction        = 0x0000000200000000,
        StateUndercolorRemovalFunction      = 0x0000000400000000,
        StateTransferFunction               = 0x0000000800000000,
        StateHalftone                       = 0x0000001000000000,
        StateHalftoneOrigin                 = 0x0000002000000000,
        StateAll                            = 0xFFFFFFFFFFFFFFFF
    };

    using StateFlags = PDFFlags<StateFlag>;

    void setState(const PDFPageContentProcessorState& state);

    const QTransform& getCurrentTransformationMatrix() const { return m_currentTransformationMatrix; }
    void setCurrentTransformationMatrix(const QTransform& currentTransformationMatrix);

    const PDFAbstractColorSpace* getStrokeColorSpace() const { return m_strokeColorSpace.data(); }
    const PDFColorSpacePointer& getStrokeColorSpacePointer() const { return m_strokeColorSpace; }
    void setStrokeColorSpace(const QSharedPointer<PDFAbstractColorSpace>& strokeColorSpace);

    const PDFAbstractColorSpace* getFillColorSpace() const { return m_fillColorSpace.data(); }
    const PDFColorSpacePointer& getFillColorSpacePointer() const { return m_fillColorSpace; }
    void setFillColorSpace(const QSharedPointer<PDFAbstractColorSpace>& fillColorSpace);

    const QColor& getStrokeColor() const { return m_strokeColor; }
    const PDFColor& getStrokeColorOriginal() const { return m_strokeColorOriginal; }
    void setStrokeColor(const QColor& strokeColor, const PDFColor& originalColor);

    const QColor& getFillColor() const { return m_fillColor; }
    const PDFColor& getFillColorOriginal() const { return m_fillColorOriginal; }
    void setFillColor(const QColor& fillColor, const PDFColor& originalColor);

    PDFReal getLineWidth() const { return m_lineWidth; }
    void setLineWidth(PDFReal lineWidth);

    Qt::PenCapStyle getLineCapStyle() const { return m_lineCapStyle; }
    void setLineCapStyle(Qt::PenCapStyle lineCapStyle);

    Qt::PenJoinStyle getLineJoinStyle() const { return m_lineJoinStyle; }
    void setLineJoinStyle(Qt::PenJoinStyle lineJoinStyle);

    PDFReal getMitterLimit() const { return m_mitterLimit; }
    void setMitterLimit(PDFReal mitterLimit);

    const PDFLineDashPattern& getLineDashPattern() const { return m_lineDashPattern; }
    void setLineDashPattern(PDFLineDashPattern pattern);

    const QByteArray& getRenderingIntentName() const { return m_renderingIntentName; }
    void setRenderingIntentName(const QByteArray& renderingIntentName);

    PDFReal getFlatness() const { return m_flatness; }
    void setFlatness(PDFReal flatness);

    PDFReal getSmoothness() const { return m_smoothness; }
    void setSmoothness(PDFReal smoothness);

    StateFlags getStateFlags() const { return m_stateFlags; }
    void setStateFlags(StateFlags stateFlags) { m_stateFlags = stateFlags; }

    PDFReal getTextCharacterSpacing() const { return m_textCharacterSpacing; }
    void setTextCharacterSpacing(PDFReal textCharacterSpacing);

    PDFReal getTextWordSpacing() const { return m_textWordSpacing; }
    void setTextWordSpacing(PDFReal textWordSpacing);

    PDFReal getTextHorizontalScaling() const { return m_textHorizontalScaling; }
    void setTextHorizontalScaling(PDFReal textHorizontalScaling);

    PDFReal getTextLeading() const { return m_textLeading; }
    void setTextLeading(PDFReal textLeading);

    const PDFFontPointer& getTextFont() const { return m_textFont; }
    void setTextFont(const PDFFontPointer& textFont);

    PDFReal getTextFontSize() const { return m_textFontSize; }
    void setTextFontSize(PDFReal textFontSize);

    TextRenderingMode getTextRenderingMode() const { return m_textRenderingMode; }
    void setTextRenderingMode(TextRenderingMode textRenderingMode);

    PDFReal getTextRise() const { return m_textRise; }
    void setTextRise(PDFReal textRise);

    bool getTextKnockout() const { return m_textKnockout; }
    void setTextKnockout(bool textKnockout);

    const QTransform& getTextMatrix() const { return m_textMatrix; }
    void setTextMatrix(const QTransform& textMatrix);

    const QTransform& getTextLineMatrix() const { return m_textLineMatrix; }
    void setTextLineMatrix(const QTransform& textLineMatrix);

    PDFReal getAlphaStroking() const { return m_alphaStroking; }
    void setAlphaStroking(PDFReal alpha);

    PDFReal getAlphaFilling() const { return m_alphaFilling; }
    void setAlphaFilling(PDFReal alpha);

    BlendMode getBlendMode() const { return m_blendMode; }
    void setBlendMode(BlendMode mode);

    RenderingIntent getRenderingIntent() const { return m_renderingIntent; }
    void setRenderingIntent(RenderingIntent renderingIntent);

    /// Returns stroke color with alpha channel
    QColor getStrokeColorWithAlpha() const;

    /// Returns fill color with alpha channel
    QColor getFillColorWithAlpha() const;

    PDFOverprintMode getOverprintMode() const { return m_overprintMode; }
    void setOverprintMode(PDFOverprintMode overprintMode);

    bool getAlphaIsShape() const { return m_alphaIsShape; }
    void setAlphaIsShape(bool alphaIsShape);

    bool getStrokeAdjustment() const;
    void setStrokeAdjustment(bool strokeAdjustment);

    const PDFDictionary* getSoftMask() const;
    void setSoftMask(const PDFDictionary* softMask);

    /// Sets the soft mask with the matrix of its coordinate system. Both belong together: they are saved
    /// and restored together, and StateSoftMask is set, when any of them changes.
    /// \param softMask Soft-mask dictionary (nullptr = no soft mask, the matrix is then the identity)
    /// \param softMaskMatrix Current transformation matrix at the time the mask is established (operator gs)
    void setSoftMask(const PDFDictionary* softMask, const QTransform& softMaskMatrix);

    /// Tells the descendants, that gs has established the soft mask (StateSoftMask is set also for the same mask with the same matrix): its
    /// content inherits the state of this moment (ISO 32000-2, 11.6.6), which can be another one than before
    void setSoftMaskEstablished() { m_stateFlags |= StateSoftMask; }

    /// Does the content of a soft mask inherit the same parameters from both states? The colors, which it can set by itself, are not compared,
    /// neither are the parameters, which begin with their initial values in the mask (the blend mode, the alpha, the soft mask), nor those
    /// without an effect on the drawing. The matrix is getSoftMaskMatrix.
    bool isSoftMaskContentStateEqual(const PDFPageContentProcessorState& other) const;

    /// Matrix of the coordinate system of the soft mask (ISO 32000-2, 11.6.5.1): the current transformation matrix
    /// in effect when gs has set the mask, not the current one. The space of the form /G of the mask is mapped by
    /// its /Matrix, then by this matrix, then by getPagePointToDevicePointMatrix of the processor.
    const QTransform& getSoftMaskMatrix() const { return m_softMaskMatrix; }

    /// The operator cm has set a matrix without an inverse (all points are on a line or at a point), so nothing
    /// can be painted until the state is restored. The matrix of the state is the last invertible one.
    bool isTransformationMatrixSingular() const { return m_isTransformationMatrixSingular; }
    void setTransformationMatrixSingular(bool isSingular) { m_isTransformationMatrixSingular = isSingular; }

    /// The bounding box of the clipping path in the space of the device (an empty rectangle: nothing is visible), std::nullopt
    /// for a content, which was not clipped yet. The clipping path itself belongs to the descendants of the processor.
    const std::optional<QRectF>& getClippingArea() const { return m_clippingArea; }
    void setClippingArea(const std::optional<QRectF>& clippingArea) { m_clippingArea = clippingArea; }

    /// Reference to the pattern of the stroking color space. It has a meaning only for a pattern color space; it is
    /// invalid, when the pattern is not an indirect object.
    PDFObjectReference getStrokePatternReference() const { return m_strokePatternReference; }
    void setStrokePatternReference(PDFObjectReference reference) { m_strokePatternReference = reference; }

    /// Reference to the pattern of the filling color space, see getStrokePatternReference
    PDFObjectReference getFillPatternReference() const { return m_fillPatternReference; }
    void setFillPatternReference(PDFObjectReference reference) { m_fillPatternReference = reference; }

    /// Place, where the pattern has become the stroking color. It has a meaning only for a pattern color space.
    const PDFPatternSourcePointer& getStrokePatternSource() const { return m_strokePatternSource; }
    void setStrokePatternSource(PDFPatternSourcePointer source) { m_strokePatternSource = std::move(source); }

    /// Place, where the pattern has become the filling color, see getStrokePatternSource
    const PDFPatternSourcePointer& getFillPatternSource() const { return m_fillPatternSource; }
    void setFillPatternSource(PDFPatternSourcePointer source) { m_fillPatternSource = std::move(source); }

    BlackPointCompensationMode getBlackPointCompensationMode() const;
    void setBlackPointCompensationMode(BlackPointCompensationMode blackPointCompensationMode);

    PDFObject getBlackGenerationFunction() const;
    void setBlackGenerationFunction(const PDFObject& blackGenerationFunction);

    PDFObject getUndercolorRemovalFunction() const;
    void setUndercolorRemovalFunction(const PDFObject& undercolorRemovalFunction);

    PDFObject getTransferFunction() const;
    void setTransferFunction(const PDFObject& transferFunction);

    PDFObject getHalftone() const;
    void setHalftone(const PDFObject& halftone);

    QPointF getHalftoneOrigin() const;
    void setHalftoneOrigin(const QPointF& halftoneOrigin);

private:
    QTransform m_currentTransformationMatrix;
    PDFColorSpacePointer m_strokeColorSpace;
    PDFColorSpacePointer m_fillColorSpace;
    QColor m_strokeColor;
    PDFColor m_strokeColorOriginal;
    QColor m_fillColor;
    PDFColor m_fillColorOriginal;
    PDFReal m_lineWidth;
    Qt::PenCapStyle m_lineCapStyle;
    Qt::PenJoinStyle m_lineJoinStyle;
    PDFReal m_mitterLimit;
    PDFLineDashPattern m_lineDashPattern;
    QByteArray m_renderingIntentName;
    PDFReal m_flatness;
    PDFReal m_smoothness;
    PDFReal m_textCharacterSpacing; // T_c
    PDFReal m_textWordSpacing;  // T_w
    PDFReal m_textHorizontalScaling; // T_h, percentage
    PDFReal m_textLeading; // T_l
    PDFFontPointer m_textFont; // Text font
    PDFReal m_textFontSize; // T_fs
    TextRenderingMode m_textRenderingMode; // Text rendering mode
    PDFReal m_textRise; // T_rise
    bool m_textKnockout;
    QTransform m_textMatrix;
    QTransform m_textLineMatrix;
    PDFReal m_alphaStroking;
    PDFReal m_alphaFilling;
    BlendMode m_blendMode;
    RenderingIntent m_renderingIntent;
    PDFOverprintMode m_overprintMode;
    bool m_alphaIsShape;
    bool m_strokeAdjustment;
    const PDFDictionary* m_softMask;
    QTransform m_softMaskMatrix;
    bool m_isTransformationMatrixSingular = false;
    std::optional<QRectF> m_clippingArea;
    PDFObjectReference m_strokePatternReference;
    PDFObjectReference m_fillPatternReference;
    PDFPatternSourcePointer m_strokePatternSource;
    PDFPatternSourcePointer m_fillPatternSource;
    BlackPointCompensationMode m_blackPointCompensationMode;
    PDFObject m_blackGenerationFunction;
    PDFObject m_undercolorRemovalFunction;
    PDFObject m_transferFunction;
    PDFObject m_halftone;
    QPointF m_halftoneOrigin;
    StateFlags m_stateFlags;
};

/// Information needed to draw a single text character using a "real text" drawing
/// method (e.g. QPainter::drawText), instead of filling its vector glyph outline.
struct PDFRealTextDrawInfo
{
    /// Character being drawn
    QChar character;

    /// Font used to draw the character
    PDFFontPointer font;

    /// Font size (text space units), sign matches the raw /Tf font size (adjustMatrix
    /// already carries the same sign, so implementations combining both must use the
    /// absolute value here to avoid applying the sign twice).
    PDFReal fontSize = 0.0;

    /// Transforms glyph/text space to user space (i.e. adjustMatrix * textMatrix),
    /// current transformation matrix (CTM) is not included.
    QTransform textRenderingMatrix;
};

/// Content stream, in which a pattern has become the current color. The space of the pattern and the graphic state of its cells belong to
/// it (ISO 32000-2, 8.7.2, 8.7.3.1), whatever content inherits the color.
struct PDFPatternSource
{
    QTransform baseMatrix;                      ///< Default space of the content to the device
    PDFPageContentProcessorState initialState;  ///< Graphic state of the beginning of the content
    const PDFDictionary* colorSpaceDictionary = nullptr;    ///< Color spaces of the resources, by which the pattern was created
};

/// Process the contents of the page.
class PDF4QTLIBCORESHARED_EXPORT PDFPageContentProcessor : public PDFRenderErrorReporter
{
public:
    explicit PDFPageContentProcessor(const PDFPage* page,
                                     const PDFDocument* document,
                                     const PDFFontCache* fontCache,
                                     const PDFICCProfileCache* iccProfileCache,
                                     const PDFCMS* CMS,
                                     const PDFOptionalContentActivity* optionalContentActivity,
                                     QTransform pagePointToDevicePointMatrix,
                                     const PDFMeshQualitySettings& meshQualitySettings);
    virtual ~PDFPageContentProcessor();

    enum class Operator
    {
        // General graphic state        w, J, j, M, d, ri, i, gs
        SetLineWidth,                       ///< w, sets the line width
        SetLineCap,                         ///< J, sets the line cap
        SetLineJoin,                        ///< j, sets the line join
        SetMitterLimit,                     ///< M, sets the mitter limit
        SetLineDashPattern,                 ///< d, sets the line dash pattern
        SetRenderingIntent,                 ///< ri, sets the rendering intent
        SetFlatness,                        ///< i, sets the flattness (number in range from 0 to 100)
        SetGraphicState,                    ///< gs, sets the whole graphic state (stored in resource dictionary)

        // Special graphic state:       q, Q, cm
        SaveGraphicState,                   ///< q, saves the graphic state
        RestoreGraphicState,                ///< Q, restores the graphic state
        AdjustCurrentTransformationMatrix,  ///< cm, modify the current transformation matrix by matrix multiplication

        // Path construction:           m, l, c, v, y, h, re
        MoveCurrentPoint,                   ///< m, begin a new subpath by moving to the desired point
        LineTo,                             ///< l, appends a straight line segment to the subpath
        Bezier123To,                        ///< c, appends a Bézier curve with control points 1, 2, 3
        Bezier23To,                         ///< v, appends a Bézier curve with control points 2, 3
        Bezier13To,                         ///< y, appends a Bézier curve with control points 1, 3
        EndSubpath,                         ///< h, ends current subpath by adding straight line segment from the last point to the beginning
        Rectangle,                          ///< re, adds rectangle

        // Path painting:               S, s, f, F, f*, B, B*, b, b*, n
        PathStroke,                         ///< S, Stroke
        PathCloseStroke,                    ///< s, Close, Stroke (equivalent of operators h S)
        PathFillWinding,                    ///< f, Fill, Winding
        PathFillWinding2,                   ///< F, same as previous, see PDF Reference 1.7, Table 4.10
        PathFillEvenOdd,                    ///< f*, Fill, Even-Odd
        PathFillStrokeWinding,              ///< B, Fill, Stroke, Winding
        PathFillStrokeEvenOdd,              ///< B*, Fill, Stroke, Even-Odd
        PathCloseFillStrokeWinding,         ///< b, Close, Fill, Stroke, Winding (equivalent of operators h B)
        PathCloseFillStrokeEvenOdd,         ///< b*, Close, Fill, Stroke, Even-Odd (equivalent of operators h B*)
        PathClear,                          ///< n, clear path (close current) path, "no-operation", used with clipping

        // Clipping paths:             W, W*
        ClipWinding,                        ///< W, modify current clipping path by intersecting it with current path using "Non zero winding number rule"
        ClipEvenOdd,                        ///< W*, modify current clipping path by intersecting it with current path using "Even-odd rule"

        // Text object:                BT, ET
        TextBegin,                          ///< BT, begin text object, initialize text matrices, cannot be nested
        TextEnd,                            ///< ET, end text object, cannot be nested

        // Text state:                 Tc, Tw, Tz, TL, Tf, Tr, Ts
        TextSetCharacterSpacing,            ///< Tc, set text character spacing
        TextSetWordSpacing,                 ///< Tw, set text word spacing
        TextSetHorizontalScale,             ///< Tz, set text horizontal scaling (in percents, 100% = normal scaling)
        TextSetLeading,                     ///< TL, set text leading
        TextSetFontAndFontSize,             ///< Tf, set text font (name from dictionary) and its size
        TextSetRenderMode,                  ///< Tr, set text render mode
        TextSetRise,                        ///< Ts, set text rise

        // Text positioning:           Td, TD, Tm, T*
        TextMoveByOffset,                   ///< Td, move by offset
        TextSetLeadingAndMoveByOffset,      ///< TD, sets text leading and moves by offset, x y TD is equivalent to sequence -y TL x y Td
        TextSetMatrix,                      ///< Tm, set text matrix
        TextMoveByLeading,                  ///< T*, moves text by leading, equivalent to 0 leading Td

        // Text showing:               Tj, TJ, ', "
        TextShowTextString,                 ///< Tj, show text string
        TextShowTextIndividualSpacing,      ///< TJ, show text, allow individual text spacing
        TextNextLineShowText,               ///< ', move to the next line and show text ("string '" is equivalent to "T* string Tj")
        TextSetSpacingAndShowText,          ///< ", move to the next line, set spacing and show text (equivalent to sequence "w1 Tw w2 Tc string '")

        // Type 3 font:                d0, d1
        Type3FontSetOffset,                 ///< d0, set width information, see PDF 1.7 Reference, Table 5.10
        Type3FontSetOffsetAndBB,            ///< d1, set offset and glyph bounding box

        // Color:                      CS, cs, SC, SCN, sc, scn, G, g, RG, rg, K, k
        ColorSetStrokingColorSpace,         ///< CS, set current color space for stroking operations
        ColorSetFillingColorSpace,          ///< cs, set current color space for filling operations
        ColorSetStrokingColor,              ///< SC, set current stroking color
        ColorSetStrokingColorN,             ///< SCN, same as SC, but also supports Pattern, Separation, DeviceN and ICCBased color spaces
        ColorSetFillingColor,               ///< sc, set current filling color
        ColorSetFillingColorN,              ///< scn, same as sc, but also supports Pattern, Separation, DeviceN and ICCBased color spaces
        ColorSetDeviceGrayStroking,         ///< G, set DeviceGray color space for stroking color and set color
        ColorSetDeviceGrayFilling,          ///< g, set DeviceGray color space for filling color and set color
        ColorSetDeviceRGBStroking,          ///< RG, set DeviceRGB color space for stroking color and set color
        ColorSetDeviceRGBFilling,           ///< rg, set DeviceRGB color space for filling color and set color
        ColorSetDeviceCMYKStroking,         ///< K, set DeviceCMYK color space for stroking color and set color
        ColorSetDeviceCMYKFilling,          ///< k, set DeviceCMYK color space for filling color and set color

        // Shading pattern:            sh
        ShadingPaintShape,                  ///< sh, paint shape

        // Inline images:              BI, ID, EI
        InlineImageBegin,                   ///< BI, begin inline image
        InlineImageData,                    ///< ID, inline image data
        InlineImageEnd,                     ///< EI, end of inline image

        // XObject:                    Do
        PaintXObject,                       ///< Do, paint the X Object (image, form, ...)

        // Marked content:             MP, DP, BMC, BDC, EMC
        MarkedContentPoint,                 ///< MP, marked content point
        MarkedContentPointWithProperties,   ///< DP, marked content point with properties
        MarkedContentBegin,                 ///< BMC, begin of sequence of marked content
        MarkedContentBeginWithProperties,   ///< BDC, begin of sequence of marked content with properties
        MarkedContentEnd,                   ///< EMC, end of marked content sequence

        // Compatibility:              BX, EX
        CompatibilityBegin,                 ///< BX, Compatibility mode begin (unrecognized operators are ignored)
        CompatibilityEnd,                   ///< EX, Compatibility mode end
        Invalid,                            ///< Invalid operator, use for error reporting

        // Inline image as one operation: BI ... ID ... EI. It is the last value, so the values of the
        // other operators are the same as before it was added. No operator of the table has it
        // (BI is not a command of processCommand): performInterceptInstruction and
        // performOperatorFailed get it for the whole inline image.
        InlineImage                         ///< BI ... ID ... EI, the whole inline image
    };

    enum ProcedureSet
    {
        EmptyProcSet    = 0x0000,
        NoProcSet       = 0x0001,
        PDF             = 0x0002,
        Text            = 0x0004,
        ImageB          = 0x0008,
        ImageC          = 0x0010,
        ImageI          = 0x0020
    };
    Q_DECLARE_FLAGS(ProcedureSets, ProcedureSet)

    /// Process the contents of the page
    QList<PDFRenderError> processContents();

    virtual void reportRenderError(RenderErrorType type, QString message) override;

    /// Reports render error, but only once - if same error was already reported,
    /// then no new error is reported.
    virtual void reportRenderErrorOnce(RenderErrorType type, QString message) override;

    /// Processes form (XObject of type form)
    /// \param Matrix Transformation matrix from form coordinate system to page coordinate system
    /// \param boundingBox Bounding box, to which is drawed content clipped (QRectF() = it is not clipped)
    /// \param resources Resources, assigned to the form
    /// \param transparencyGroup Transparency group object
    /// \param content Content stream of the form
    /// \param formStructuralParent Structural parent key for form
    void processForm(const QTransform& matrix,
                     const QRectF& boundingBox,
                     const PDFObject& resources,
                     const PDFObject& transparencyGroup,
                     const QByteArray& content,
                     PDFInteger formStructuralParent);

    /// Initialize stream processor for processing content streams. For example,
    /// graphic state is initialized to default, and default color spaces are initialized.
    void initializeProcessor();

    /// Computes visibility of OCG/OCMD - returns false, if it is not suppressed,
    /// or true, if it is suppressed.
    virtual bool isContentSuppressedByOC(PDFObjectReference ocgOrOcmd);

    /// Sets operation control object which can decide, if operation should
    /// be canceled. If this is the case, page content processor stops
    /// processing page contents.
    /// \param newOperationControl Operation control object
    void setOperationControl(const PDFOperationControl* newOperationControl);

    /// Returns true, if page content processing is being canceled
    bool isProcessingCanceled() const;

    /// Returns true, if we are in a text processing
    bool isTextProcessing() const;


    /// Converts PDF line cap to Qt's pen cap style. Function always succeeds,
    /// if invalid \p lineCap occurs, then some valid pen cap style is returned.
    /// \param lineCap PDF Line cap style (see PDF Reference 1.7, values can be 0, 1, and 2)
    static Qt::PenCapStyle convertLineCapToPenCapStyle(PDFInteger lineCap);

    /// Converts Qt's pen cap style to PDF's line cap style (defined in the PDF Reference)
    /// \param penCapStyle Qt's pen cap style to be converted
    static PDFInteger convertPenCapStyleToLineCap(Qt::PenCapStyle penCapStyle);

    /// Converts PDF line join to Qt's pen join style. Function always succeeds,
    /// if invalid \p lineJoin occurs, then some valid pen join style is returned.
    /// \param lineJoin PDF Line join style (see PDF Reference 1.7, values can be 0, 1, and 2)
    static Qt::PenJoinStyle convertLineJoinToPenJoinStyle(PDFInteger lineJoin);

    /// Converts Qt's pen join style to PDF's line join style (defined in the PDF Reference)
    /// \param penJoinStyle Qt's pen join style to be converted
    static PDFInteger convertPenJoinStyleToLineJoin(Qt::PenJoinStyle penJoinStyle);


protected:

    struct PDFTransparencyGroup
    {
        PDFColorSpacePointer colorSpacePointer;
        bool isolated = false;
        bool knockout = false;
    };

    /// Parses transparency group of the content being processed
    PDFTransparencyGroup parseTransparencyGroup(const PDFObject& object) { return parseTransparencyGroup(object, m_colorSpaceDictionary); }

    /// Parses transparency group
    /// \param object Group attributes dictionary
    /// \param colorSpaceDictionary Color spaces of the resources of the content, to which the group belongs (\sa getColorSpaceDictionary)
    PDFTransparencyGroup parseTransparencyGroup(const PDFObject& object, const PDFDictionary* colorSpaceDictionary);

    /// Is the entry /Group a transparency group? ISO 32000-2, 11.6.6: a group of another subtype than Transparency is no
    /// group for the transparency. A group without the subtype is tolerated.
    bool isTransparencyGroup(const PDFObject& object) const;

    /// Rendering intent of the name (ri, /RI), Unknown for another name
    static RenderingIntent getRenderingIntentByName(const QByteArray& renderingIntentName);

    /// Black point compensation of a graphic state dictionary with the entry /UseBlackPtComp
    static BlackPointCompensationMode readBlackPointCompensationMode(const PDFDocument* document, const PDFDictionary* graphicStateDictionary);

    /// Soft mask definition
    class PDFSoftMaskDefinition
    {
    public:

        enum class Type
        {
            Invalid,
            Alpha,
            Luminosity
        };

        Type getType() const { return m_type; }
        const PDFStream* getFormStream() const { return m_formStream; }
        const PDFDictionary* getFormDictionary() const { return m_formStream ? m_formStream->getDictionary() : nullptr; }
        const PDFTransparencyGroup& getTransparencyGroup() const { return m_transparencyGroup; }
        const PDFColor& getBackdropColor() const { return m_backdropColor; }
        const PDFFunction* getTransferFunction() const { return m_transferFunction.get(); }
        const PDFFunctionPtr& getTransferFunctionPointer() const { return m_transferFunction; }

        static PDFSoftMaskDefinition parse(const PDFDictionary* softMask, PDFPageContentProcessor* processor);

    private:
        Type m_type = Type::Invalid;
        const PDFStream* m_formStream = nullptr;
        PDFTransparencyGroup m_transparencyGroup;
        PDFColor m_backdropColor;
        PDFFunctionPtr m_transferFunction;

        friend class PDFPageContentProcessor;
    };

    enum class ProcessOrder
    {
        BeforeOperation,
        AfterOperation
    };

    /// This function is used, when we directly want to intercept content
    /// stream instructions and operands. An inline image is one instruction (Operator::InlineImage,
    /// the text "BI"): the call before the operation comes, when its end is known (getInlineImageRange
    /// is valid), or just before performOperatorFailed, when its dictionary or its end cannot be read
    /// (getInlineImageRange is not valid, the range of the operation ends after BI). The call
    /// after the operation comes always, also when the operator fails.
    /// \param currentOperator Current operator
    /// \param processOrder Mark before/after instruction is executed
    /// \param operatorAsText Operator converted to text
    virtual void performInterceptInstruction(Operator currentOperator,
                                             ProcessOrder processOrder,
                                             const QByteArray& operatorAsText);

    /// The operator was refused: its operands are wrong, its resource is missing, or its work
    /// failed (an exception of the operator; the error is added to the error list as before).
    /// It is called between the two calls of performInterceptInstruction of the operator, for
    /// the operators of every content (also of a form, a tiling pattern or a glyph of a Type 3
    /// font drawn by this processor, see getContentNestingLevel). An unknown operator is not a
    /// failure: it is reported by Operator::Invalid. The default does nothing.
    /// \param currentOperator The operator, Operator::InlineImage for an inline image
    /// \param error The error of the operator (the one added to the error list)
    virtual void performOperatorFailed(Operator currentOperator, const PDFRenderError& error);

    /// The procedure of a glyph of a Type 3 font is going to be processed (ISO 32000-2, 9.6.4): the
    /// instructions between this call and performType3GlyphEnd belong to the glyph, not to the
    /// content, which shows the text. The calls are paired (also when the procedure fails) and
    /// nested, when a glyph procedure shows a text of a Type 3 font. A glyph, which is not
    /// processed (the nesting limit, an invisible text, no procedure), has no calls. The default
    /// does nothing. The procedure is a content stream of its own: no text object is open at
    /// its start (isTextProcessing is false between the two calls, until the procedure begins
    /// one), and a text object, which it leaves open, is ended at its end with one error. Inside
    /// of the two calls themselves the state is the one of the content, which shows the glyph.
    /// \param font The Type 3 font
    /// \param code The character code of the glyph
    /// \param content The content stream of the glyph procedure
    virtual void performType3GlyphBegin(const PDFType3Font* font, unsigned int code, const QByteArray& content);

    /// The procedure of a glyph of a Type 3 font has ended, see performType3GlyphBegin
    virtual void performType3GlyphEnd();

    /// A processor, which reads the bytes of its operations (the content tree of the editor),
    /// returns true: the decoded data of all streams of the content are kept (getContentStreamData),
    /// for a page until the next processing. The default is false - only the stream being
    /// processed is available, so a renderer holds one stream of /Contents at a time as before.
    virtual bool isContentDataRetained() const { return false; }

    /// Bytes of one operation of the content being processed: from the end of the previous
    /// operation (the start of the content for the first one) to the end of its operator, so
    /// the white space, the comments and the operands before the operator belong to it, also
    /// the bytes, which cannot be read as an operand. The streams of /Contents of a page are
    /// numbered by their index in the array (a single stream, the content of a form, of a tiling
    /// pattern and of a glyph procedure is the stream 0); the offsets are in the decoded data of
    /// the stream. An operation can begin in one stream and end in a later one (7.8.2).
    /// The ranges of all operations of a content and the rest after the last one are the whole
    /// content, each byte once.
    struct ContentOperationRange
    {
        PDFInteger beginStream = -1;    ///< Stream, in which the operation begins, -1 = no operation
        PDFInteger beginOffset = 0;     ///< Offset of its first byte in the data of \p beginStream
        PDFInteger endStream = -1;      ///< Stream of its operator
        PDFInteger endOffset = 0;       ///< Offset after the last byte of its operator in the data of \p endStream

        bool isValid() const { return beginStream >= 0 && endStream >= beginStream; }
        bool operator==(const ContentOperationRange&) const = default;
    };

    /// Parts of an inline image inside of the stream of its operator (offsets in the decoded
    /// data of ContentOperationRange::endStream)
    struct InlineImageRange
    {
        PDFInteger dictionaryOffset = -1;   ///< Offset after BI: the entries of the image dictionary up to \p dataOperatorOffset
        PDFInteger dataOperatorOffset = -1; ///< Offset of ID
        PDFInteger dataOffset = -1;         ///< Offset of the first byte of the image data
        PDFInteger dataLength = -1;         ///< Length of the image data, as the processor used it
        PDFInteger endOperatorOffset = -1;  ///< Offset of EI (the operation ends two bytes after it)

        bool isValid() const { return dataOffset >= 0; }
        bool operator==(const InlineImageRange&) const = default;
    };

    /// Range of the current operation: valid inside of performInterceptInstruction and
    /// performOperatorFailed (of the content they belong to), and until the next operation of
    /// that content begins. After processContents it is the range of the last operation of the
    /// page (not valid for a page without an operation).
    const ContentOperationRange& getOperationRange() const { return getCurrentContentContext().range; }

    /// Parts of the current inline image: valid inside of the calls of Operator::InlineImage, when
    /// the end of the image was found
    const InlineImageRange& getInlineImageRange() const { return getCurrentContentContext().inlineImageRange; }

    /// Nesting of the content being processed: 0 for the streams of the page (processContents) and
    /// for a content given by the caller (the public processForm), one more for each form drawn by
    /// Do, each tile of a tiling pattern and each glyph procedure inside of it
    /// \sa getNestingCounts
    PDFInteger getContentNestingLevel() const { return m_contentStack.empty() ? 0 : PDFInteger(m_contentStack.size()) - 1; }

    /// Number of the streams of the content being processed, which were reached so far (a page:
    /// the items of the array /Contents, also those, which are not streams or cannot be decoded).
    /// After processContents the streams of the page.
    PDFInteger getContentStreamCount() const { return PDFInteger(getCurrentContentContext().streams.size()); }

    /// The stream of the content could be decoded (false also for an index out of range). A page
    /// with a stream, which could not, was processed without it.
    bool isContentStreamDecoded(PDFInteger streamIndex) const;

    /// Decoded data of a stream of the content being processed (after processContents: of the
    /// page). Null for an index out of range and for a stream, which is not available: one, which
    /// could not be decoded, and - unless isContentDataRetained - every stream except the one being
    /// processed.
    QByteArray getContentStreamData(PDFInteger streamIndex) const;

    /// This function has to be implemented in the client drawing implementation, it should
    /// draw the path according to the parameters.
    /// \param path Path, which should be drawn (can be emtpy - in that case nothing happens)
    /// \param stroke Stroke the path
    /// \param fill Fill the path using given rule
    /// \param text Is text being drawn?
    /// \param fillRule Fill rule used in the fill mode
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule);

    /// This function is used, when we want to implement custom fill using shading. If path is successfully
    /// filled by shading, then true should be returned.
    /// \param path Path to be filled
    /// \param stroke Is path actually stroked?
    /// \param fill Is path actually filled?
    /// \param shadingPattern Shading pattern
    virtual bool performPathPaintingUsingShading(const QPainterPath& path, bool stroke, bool fill, const PDFShadingPattern* shadingPattern);

    /// This function is called after path paintig is finished
    virtual void performFinishPathPainting();

    /// Does the descendant paint the patterns by itself (it only describes the content)? Then performPathPainting gets every path
    /// at once with both flags, also when a color of the graphic state is a pattern, and none of the calls for
    /// the patterns and for the combined fill and stroke comes. The content of a tiling pattern is processed only by
    /// processTilingPatternCell. The default is false: the processor divides the painting into the calls below.
    virtual bool isPatternPaintedByDescendant() const { return false; }

    /// A glyph with an outline is going to be shown, in any text rendering mode and also in a suppressed content
    /// (isContentSuppressed). A descendant, which processes the outline by itself, returns true: the glyph is then
    /// neither painted by performPathPainting nor added to the path of performTextClipping. The default returns false.
    /// \param outline Outline of the glyph
    /// \param matrix Matrix of the outline to the user space
    /// \param fill The glyph is filled
    /// \param stroke The glyph is stroked
    /// \param clip The glyph is added to the clip, which begins at the end of the text object
    virtual bool performGlyphPainting(const PDFGlyphOutline& outline, const QTransform& matrix, bool fill, bool stroke, bool clip);

    /// The operator sh paints the current clip by a shading in the current user space. A descendant, which processes it by
    /// itself, returns true. The default returns false: the page is painted as a path filled by a shading pattern.
    /// It is called also in a suppressed content (isContentSuppressed).
    /// \param pattern The shading (without its background)
    /// \param reference Reference of the shading in the resources, invalid for a direct object
    virtual bool performShadingPainting(const std::shared_ptr<PDFPattern>& pattern, PDFObjectReference reference);

    /// A path (or a glyph) is going to be both filled and stroked by one operator (B, B*, b, b*, text rendering modes 2
    /// and 6): the two parts are one object (ISO 32000-2, 11.7.4.4). Between this call and
    /// performEndFillAndStroke come first the parts of the fill, then those of the stroke: one
    /// performPathPainting with both flags, or - when any of the colors is a pattern - the calls of the
    /// pattern (performPathPaintingUsingShading, performMeshPainting, performBeginTilingPattern ...
    /// performEndTilingPattern) and performPathPainting for the rest, and performFinishPathPainting at the end. The
    /// two calls are paired, also when the painting fails. They are not called for a path, which is only filled
    /// or only stroked, or which is not painted at all. The default does nothing.
    /// \param text Is text being drawn?
    virtual void performBeginFillAndStroke(bool text);

    /// The object of performBeginFillAndStroke has ended. It must not throw.
    /// \param text Is text being drawn?
    virtual void performEndFillAndStroke(bool text);

    /// Painting of an area by a tiling pattern (performBeginTilingPattern)
    struct PDFTilingPatternPainting
    {
        const PDFTilingPattern* pattern = nullptr;      ///< The pattern
        QPainterPath path;                              ///< The painted area in the user space of the object, with its fill rule
        bool stroke = false;                            ///< The area is the outline of a stroke (the stroking alpha is used)
        PDFReal alpha = 1.0;                            ///< Constant alpha of the pattern as a whole (CA or ca of the object)
        BlendMode blendMode = BlendMode::Normal;        ///< Blend mode of the pattern as a whole
        const PDFDictionary* softMask = nullptr;        ///< Soft mask of the pattern as a whole
        QTransform softMaskMatrix;                      ///< PDFPageContentProcessorState::getSoftMaskMatrix of the soft mask
        bool alphaIsShape = false;                      ///< The alpha and the soft mask are shape
    };

    /// An area is going to be painted by a tiling pattern: all its cells together are one non-isolated, non-knockout
    /// group (ISO 32000-2, 11.6.7), which is painted with the parameters of \p painting; the cells themselves
    /// start with the alphas 1, the blend mode Normal and without a soft mask. The order of the calls:
    ///  1. performBeginTilingPattern in the graphic state of the painted object,
    ///  2. the state is saved (performSaveGraphicState), performClipping by the painted area,
    ///     performUpdateGraphicsState with the initial state of the cells,
    ///  3. for each cell: the state is saved, performUpdateGraphicsState with the matrix of the cell,
    ///     performClipping by /BBox of the pattern, the content of the cell, the state is restored,
    ///  4. the state is restored (performRestoreGraphicState),
    ///  5. performEndTilingPattern in the graphic state of the painted object.
    /// The two calls are paired, also when the painting fails or when no cell is painted. The default does nothing.
    virtual void performBeginTilingPattern(const PDFTilingPatternPainting& painting);

    /// The pattern of performBeginTilingPattern has ended. It must not throw.
    virtual void performEndTilingPattern(const PDFTilingPatternPainting& painting);

    /// Processes the content of a tiling pattern once, as one cell in the space of the pattern: the current transformation
    /// matrix is the identity at its beginning, the content is not clipped by /BBox and none of the calls of
    /// performBeginTilingPattern comes. It is for a descendant with isPatternPaintedByDescendant. The content is
    /// independent of the place, where the pattern is used: no text object, marked content or uncolored glyph is
    /// open at its start. The graphic state is the same after the call as before it.
    /// \param tilingPattern Tiling pattern
    /// \param reference Reference of the pattern (it can be invalid), against patterns painted by themselves
    /// \param initialState Graphic state of the beginning of the parent content of the pattern (ISO 32000-2, 8.7.3.1)
    /// \param uncoloredPatternColorSpace Color space of an uncolored pattern
    /// \param uncoloredPatternColor Color of an uncolored pattern
    /// \returns false, if the pattern is not processed, because it paints itself or it is nested too deeply (the error is reported)
    bool processTilingPatternCell(const PDFTilingPattern* tilingPattern,
                                  PDFObjectReference reference,
                                  const PDFPageContentProcessorState& initialState,
                                  const PDFColorSpacePointer& uncoloredPatternColorSpace,
                                  const PDFColor& uncoloredPatternColor);

    /// Processes the form of a soft mask in its coordinate system (getSoftMaskMatrix) without the calls of
    /// performBeginTransparencyGroup for the form itself. The content is independent of the place, as in processTilingPatternCell.
    /// It starts with the current graphic state, the parameters of the transparency have their initial values (11.6.6).
    /// \param form Form /G of the soft mask
    /// \param matrix Matrix of the moment of the operator gs
    void processSoftMaskForm(const PDFStream* form, const QTransform& matrix);

    /// Graphic state of the beginning of the content being processed
    const PDFPageContentProcessorState& getContentInitialState() const { return m_contentInitialState; }

    /// This function has to be implemented in the client drawing implementation, it should
    /// clip along the path (intersect with current clipping path). The path is in the user space, which
    /// getCurrentWorldMatrix maps to the device at the time of the call. The operators W and W* clip after the
    /// painting operator, which ends the path (ISO 32000-2, 8.5.4), so the path itself is not clipped by them.
    /// A path without an area is never given here, see performClipEverything (its default gives an empty path).
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule);

    /// The current clipping path has become empty: nothing is painted until the graphic state saved before is
    /// restored. It is called instead of performClipping for a path without any area - a point, a line, a form
    /// or a cell with a /BBox of zero size. (A clip by two areas, which do not overlap, is empty too, but only
    /// the descendant can find it out.) The default calls performClipping with an empty path; a descendant, for
    /// which an empty path would mean no clip, has to override it.
    virtual void performClipEverything();

    /// A stencil mask is painted by a pattern and its shape is too complex to be painted as a path (noise). A descendant,
    /// which can compose images, paints the pattern through the mask: it calls processStencilMaskPattern with its output
    /// redirected to an image, and applies the mask to this image.
    /// \param mask Mask (QImage::Format_Alpha8), it covers the unit square of the user space, its first row is at the top
    /// \returns true, if the mask has been painted. If false is returned (default), a reduced mask is painted as a path.
    virtual bool performPatternStencilMaskPainting(const QImage& mask);

    /// Paints the unit square of the user space (the whole area of an image) by the current filling pattern, for
    /// performPatternStencilMaskPainting
    void processStencilMaskPattern();

    /// The text object has ended and its glyphs of the text rendering modes 4 to 7 become a clip (ISO 32000-2, 9.3.6).
    /// The path has all the glyphs as its subpaths, collected during the text object. A descendant can
    /// treat it another way than a usual path, because it can have many thousands of elements. The default
    /// calls performClipping.
    /// \param path Glyphs in the user space
    /// \param fillRule Fill rule (always the nonzero one)
    virtual void performTextClipping(const QPainterPath& path, Qt::FillRule fillRule);

    /// Performs image processing on original image. If processor processes
    /// original image, it should return true, so no conversion to QImage occurs,
    /// which can be performance bottleneck.
    /// \param image Image
    /// \param stream Stream, from which image originated
    /// \returns true, if image is successfully processed
    virtual bool performOriginalImagePainting(const PDFImage& image, const PDFStream* stream, PDFObjectReference reference);

    /// Asks a processor before an image XObject is decoded. A processor, which needs
    /// only the placement of the image (the graphic state is valid here), returns
    /// false: the image is neither decoded nor painted. The default returns false only in
    /// a suppressed content (isContentSuppressed), whose images are not visible; a processor,
    /// which needs them too, returns true.
    /// \param stream Stream of the image
    /// \param reference Reference of the stream (invalid for a direct stream)
    virtual bool isOriginalImageRequired(const PDFStream* stream, PDFObjectReference reference);

    /// This function has to be implemented in the client drawing implementation, it should
    /// draw the image.
    /// \param image Image to be painted
    virtual void performImagePainting(const QImage& image);

    /// This function has to be implemented in the client drawing implementation, it should
    /// draw the mesh. Mesh is in device space coordinates (so world transformation matrix
    /// is identity matrix).
    /// \param mesh Mesh to be drawn
    virtual void performMeshPainting(const PDFMesh& mesh);

    /// This function has to be implemented in the client drawing implementation, it should
    /// update the device according to the graphic state change. The flags are set when
    /// the value differs from the previous graphic state. The flag StateSoftMask means, that the soft
    /// mask or its matrix has changed (PDFPageContentProcessorState::getSoftMaskMatrix) - by gs, by a
    /// group or a pattern, which starts without a mask, or by the return to a saved state. It is set also by each
    /// gs with a soft mask, because the content of the mask inherits the state of that moment (setSoftMaskEstablished).
    virtual void performUpdateGraphicsState(const PDFPageContentProcessorState& state);

    /// Implement to perform save of the graphic state. This function is called two times -
    /// before the operation and after the operation. Parameter \p order determines when
    /// this function is called.
    /// \param order If this function is called before the operation, or after the operation.
    virtual void performSaveGraphicState(ProcessOrder order);

    /// Implement to perform restore of the graphic state. This function is called two times -
    /// before the operation and after the operation. Parameter \p order determines when
    /// this function is called.
    /// \param order If this function is called before the operation, or after the operation.
    virtual void performRestoreGraphicState(ProcessOrder order);

    /// Implement to react on marked content point. Properties object can be null, in case
    /// that no properties are provided.
    /// \param tag Tag of the marked content point
    /// \param properties Properties of the marked content point.
    virtual void performMarkedContentPoint(const QByteArray& tag, const PDFObject& properties);

    /// Implement to react on marked content begin.
    /// \param tag Tag of the marked content point
    /// \param properties Properties of the marked content point.
    virtual void performMarkedContentBegin(const QByteArray& tag, const PDFObject& properties);

    /// Implement to react on marked content end
    virtual void performMarkedContentEnd();

    /// Implement to react on set char width request
    virtual void performSetCharWidth(PDFReal wx, PDFReal wy);

    /// Implement to react on set cache device request
    virtual void performSetCacheDevice(PDFReal wx, PDFReal wy, PDFReal llx, PDFReal lly, PDFReal urx, PDFReal ury);

    /// Implement to begin new transparency group
    /// \param Order, in which is function called (before/after setting new transparency group)
    /// \param transparencyGroup Transparency group
    virtual void performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup);

    /// Implement to end current transparency group
    /// \param Order, in which is function called (before/after setting new transparency group)
    /// \param transparencyGroup Transparency group
    virtual void performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup);

    /// Implement to react on character printing
    virtual void performOutputCharacter(const PDFTextCharacterInfo& info);

    /// Implement to draw a single text character using a "real text" drawing method
    /// (e.g. QPainter::drawText) instead of filling its vector glyph outline. This is
    /// only called for glyphs eligible for such treatment (simple fill, no stroke, no
    /// pattern/shading fill, horizontal writing). If the implementation is not able to
    /// draw the character this way (e.g. no usable substitute font), it must return false,
    /// so the caller falls back to the standard path-based glyph painting.
    /// \param info Character, font and text rendering matrix (glyph space to user space, before CTM)
    /// \returns true, if the character was drawn and no further path-based painting is needed
    virtual bool performTextCharacterDrawing(const PDFRealTextDrawInfo& info) { Q_UNUSED(info); return false; }

    /// Implement to respond to text begin operator
    virtual void performTextBegin(ProcessOrder order);

    /// Implement to respond to text end operator
    virtual void performTextEnd(ProcessOrder order);

    /// Implement to respond to text sequence processing
    virtual void performProcessTextSequence(const TextSequence& textSequence, ProcessOrder order);

    enum class ContentKind
    {
        Shapes,     ///< General shapes (they can be also shaded / tiled)
        Text,       ///< Text outlines (they can be also shaded / tiled)
        Images,     ///< Images
        Shading,    ///< Shading
        Tiling,     ///< Tiling
        Forms,      ///< Forms
    };

    /// Override this function to disable particular content type (for example
    /// shading, images, ...)
    virtual bool isContentKindSuppressed(ContentKind kind) const;

    /// The processor needs nothing of the text: no font is loaded or realized and no glyph
    /// is laid out (a walk over the images of a document: a text of a font of its own size for
    /// each word took more memory and time than the images). The default is false.
    virtual bool isTextIgnored() const { return false; }

    /// Override this function to limit the complexity of the processed tiling
    /// patterns. If this function returns false, then the tiling pattern is not
    /// painted at all. Default implementation processes all tiling patterns.
    /// \param tileCount Number of tiles, which must be painted
    virtual bool isTilingPatternProcessingAllowed(PDFInteger tileCount) const;

    /// Sets current graphic state and updates data
    /// \param state New graphic state
    void setGraphicsState(const PDFPageContentProcessorState& state);

    /// Returns current structural parent key
    PDFInteger getStructuralParentKey() const { return m_structuralParentKey; }

    /// Returns current graphic state
    const PDFPageContentProcessorState* getGraphicState() const { return &m_graphicState; }

    /// Adds error to the error list
    /// \param error Error message
    void addError(const QString& error) { m_errorList.append(PDFRenderError(RenderErrorType::Error, error)); }

    /// Returns the errors since the last initializeProcessor: those of reportRenderError and those,
    /// which the processing of a content stream adds itself (an unknown operator, a broken stream);
    /// processContents returns the same list at its end
    const QList<PDFRenderError>& getRenderErrors() const { return m_errorList; }

    /// Returns true, if graphic content is suppressed (by the optional content, or because the current
    /// transformation matrix has no inverse)
    bool isContentSuppressed() const;

    /// The color space is /None (a Separation /None, a DeviceN of /None colorants, an Indexed space
    /// of such a base): painting in it has no effect on the page (ISO 32000-2, 8.6.6.4, 8.6.6.5)
    static bool isNoneColorSpace(const PDFAbstractColorSpace* colorSpace);

    /// Size of a pixel in units of the device of the processor (getPagePointToDevicePointMatrix). It is used for the thin
    /// shapes painted by a pattern (PDFDeviceGeometry), the others are widened by the descendant, which draws them.
    virtual PDFReal getPixelSize() const { return 1.0; }

    /// Position of an inline image in the content (step 4 of phase 2, R4-8: the key of an inline
    /// image of PDFDocumentImageList): the content stream it is in - the page (its reference; the
    /// streams of /Contents count together) or the form XObject - and the index of its operator BI
    /// in that content from 0. A form drawn twice gives its inline images the same positions.
    class InlineImagePosition
    {
    public:
        PDFObjectReference contentStream;   ///< The page or the form XObject; invalid in a tiling pattern, a glyph of a Type 3 font or a content without a reference
        PDFInteger index = -1;              ///< Index of BI in the content, -1 = no inline image is being processed
    };

    /// The inline image being processed: valid only inside of isOriginalImageRequired and
    /// performOriginalImagePainting of an image without a reference (index -1 otherwise)
    const InlineImagePosition& getInlineImagePosition() const { return m_inlineImagePosition; }

    /// Returns page point to device point matrix
    const QTransform& getPagePointToDevicePointMatrix() const { return m_pagePointToDevicePointMatrix; }

    /// Returns base matrix for patterns of the content being processed: its default space to the device
    const QTransform& getPatternBaseMatrix() const { return m_patternBaseMatrix; }

    /// Returns base matrix for the pattern, which is the current color. A form inherits the color, but the pattern stays in the space
    /// of the content, in which it was set (8.7.2).
    /// \param stroke Pattern of the stroking color
    QTransform getCurrentPatternBaseMatrix(bool stroke) const;

    /// Returns current world matrix (translating actual point to the device point)
    QTransform getCurrentWorldMatrix() const { return getGraphicState()->getCurrentTransformationMatrix() * m_pagePointToDevicePointMatrix; }

    /// Returns page bounding rectangle in device space
    const QRectF& getPageBoundingRectDeviceSpace() const { return m_pageBoundingRectDeviceSpace; }

    /// Sets another area of the device than the media box of the page, for a processor, whose content is not the page. Nothing
    /// is visible outside of it: the operator sh fills it, and the cells of the tiling patterns are painted only in it.
    void setPageBoundingRectDeviceSpace(const QRectF& boundingRect) { m_pageBoundingRectDeviceSpace = boundingRect; }

    /// The area of the device, in which something can be visible: the page within the clipping area, with a
    /// margin of two pixels (a pixel, which the clip covers partly, is painted whole). Empty = nothing is visible.
    QRectF getVisibleArea() const;

    /// Returns current procedure sets. Procedure sets are deprecated in PDF 2.0 and are here
    /// only for compatibility purposes. See chapter 14.2 in PDF 2.0 specification.
    ProcedureSets getProcedureSets() const { return m_procedureSets; }

    /// Returns page
    const PDFPage* getPage() const { return m_page; }

    /// Returns document
    const PDFDocument* getDocument() const { return m_document; }

    /// Returns color management system
    const PDFCMS* getCMS() const { return m_CMS; }

    /// Returns font cache
    const PDFFontCache* getFontCache() const { return m_fontCache; }

    /// Returns the cache of the decoded ICC profiles of the document (can be nullptr)
    const PDFICCProfileCache* getIccProfileCache() const { return m_iccProfileCache; }

    /// Returns optional content activity
    const PDFOptionalContentActivity* getOptionalContentActivity() const { return m_optionalContentActivity; }

    /// Returns operand for current operator
    const PDFFlatArray<PDFLexicalAnalyzer::Token, 33>& getOperands() const { return m_operands; }

    class PDF4QTLIBCORESHARED_EXPORT PDFTransparencyGroupGuard
    {
    public:
        explicit PDFTransparencyGroupGuard(PDFPageContentProcessor* processor, PDFTransparencyGroup&& group);
        ~PDFTransparencyGroupGuard();

    private:
        PDFPageContentProcessor* m_processor;
    };

    /// Process form using form stream
    void processForm(const PDFStream* stream);

    /// The content processed during the life of the guard is the content of the cell of an
    /// uncolored tiling pattern (/PaintType 2; PDF Reference 1.7, 4.5.7 and 4.6.2, the
    /// corresponding section of ISO 32000-2 is 8.7.3.3): it specifies no color, so the
    /// operators CS, cs, SC, SCN, sc, scn, G, g, RG, rg, K and k do nothing there but a
    /// warning, and the colors and the color spaces of the graphic state stay those, which
    /// were set before. The processor creates the guard around the cells it paints; a
    /// descendant, which processes such a cell by itself (processForm), creates one around its
    /// call. The guards nest: a content processed inside of such a cell (a form, the cell of
    /// another pattern) specifies no color either. The destructor ends the guard, also when an
    /// exception leaves the content.
    class PDF4QTLIBCORESHARED_EXPORT PDFUncoloredTilingPatternGuard
    {
    public:
        /// \param processor Processor
        /// \param isUncolored false = the guard does nothing (the cell of a colored pattern)
        explicit PDFUncoloredTilingPatternGuard(PDFPageContentProcessor* processor, bool isUncolored = true);
        ~PDFUncoloredTilingPatternGuard();

        PDFUncoloredTilingPatternGuard(const PDFUncoloredTilingPatternGuard&) = delete;
        PDFUncoloredTilingPatternGuard& operator=(const PDFUncoloredTilingPatternGuard&) = delete;

    private:
        PDFPageContentProcessor* m_processor;
        bool m_isUncolored;
    };

    /// Returns true, if the color operators are ignored now: the content being processed is
    /// (or is inside of) the cell of an uncolored tiling pattern (PDFUncoloredTilingPatternGuard), or a
    /// glyph procedure of a Type 3 font, which has begun by d1 (ISO 32000-2, 8.6.8)
    bool isColorOperatorsIgnored() const;

    const PDFDictionary* getColorSpaceDictionary() const { return m_colorSpaceDictionary; }

    /// Color spaces, which are in effect in a content drawn by the content being processed. /Group is an entry of a form, so the device
    /// color spaces of its /CS are remapped by the resources of the form (ISO 32000-2, 7.8.3, 8.6.5.6, Table 145), as those of a page
    /// by the resources of the page.
    /// \param resources Resources of the content, null = it has none and inherits them
    const PDFDictionary* getColorSpaceDictionary(const PDFObject& resources);
    const PDFDictionary* getFontDictionary() const { return m_fontDictionary; }
    const PDFDictionary* getXObjectDictionary() const { return m_xobjectDictionary; }
    const PDFDictionary* getExtendedGraphicStateDictionary() const { return m_extendedGraphicStateDictionary; }
    const PDFDictionary* getPropertiesDictionary() const { return m_propertiesDictionary; }
    const PDFDictionary* getShadingDictionary() const { return m_shadingDictionary; }
    const PDFDictionary* getPatternDictionary() const { return m_patternDictionary; }

private:
    /// Implementation of processForm
    /// \param boundingBox Box of the form, to which is the content clipped; no value = it is not clipped
    void processBoundedForm(const QTransform& matrix,
                            const std::optional<QRectF>& boundingBox,
                            const PDFObject& resources,
                            const PDFObject& transparencyGroup,
                            const QByteArray& content,
                            PDFInteger formStructuralParent);

    /// Initializes the resources dictionaries
    void initDictionaries(const PDFObject& resourcesObject);

    /// Initializes the resources dictionaries of a content without /Resources of its own (a
    /// form, the cell of a tiling pattern, a glyph procedure of a Type 3 font, an annotation
    /// appearance): a name is looked up in the dictionaries in effect - those of the content,
    /// which draws it - and a name they do not define in the resource dictionary of the page
    /// (NOTES.txt 7.8.3: a deliberate deviation from ISO 32000-2, 7.8.3 and Table 110, which name
    /// the page only; PDFium, pdf.js and MuPDF look in the drawing content first)
    void initInheritedDictionaries();

    /// The dictionary of one category of initInheritedDictionaries: \p callerDictionary (the one
    /// in effect), and the entries of \p pageDictionary under the names \p callerDictionary does
    /// not define (an entry with the null value defines nothing); \p pageDictionary, when the
    /// caller has none. Merged dictionaries are kept until the processor ends (their address is a
    /// key of the cache of the color spaces); above MAXIMUM_INHERITED_DICTIONARY_ENTRIES entries
    /// of all of them the caller dictionary alone is given.
    const PDFDictionary* getInheritedDictionary(const PDFDictionary* pageDictionary, const PDFDictionary* callerDictionary);

    /// Most entries of all merged dictionaries of getInheritedDictionary of one processor
    static constexpr size_t MAXIMUM_INHERITED_DICTIONARY_ENTRIES = 1048576;

    /// Returns the color space of the given name from the current color space
    /// dictionary. Color spaces are cached, because content streams usually
    /// select the same color space many times, and its creation can be expensive
    /// (for example, ICC profile must be decoded).
    /// \param name Name of the color space
    PDFColorSpacePointer getColorSpaceByName(const QByteArray& name);

    /// Process the content stream
    void processContentStream(const PDFStream* stream);

    /// Process the content: a content of its own (one stream; the content of a form, of a tile of
    /// a tiling pattern, of a glyph procedure), one level deeper than the content, whose operator
    /// started it
    void processContent(const QByteArray& content);

    /// Processes the operators of \p content, which is the next stream of the content at the top
    /// of the content stack (the caller has added it there)
    void processContentData(const QByteArray& content);

    /// One stream of a content (ContentContext)
    struct ContentStream
    {
        QByteArray data;        ///< Decoded data; null, when not decoded or not kept (isContentDataRetained)
        bool decoded = false;   ///< The stream could be decoded
    };

    /// A content being processed: the streams of a page, or the single stream of a form, a tile
    /// or a glyph procedure
    struct ContentContext
    {
        std::vector<ContentStream> streams;     ///< The streams reached so far, the last one is being processed
        ContentOperationRange range;            ///< Range of the current (last) operation
        InlineImageRange inlineImageRange;      ///< Parts of the current inline image
        PDFInteger pendingStream = 0;           ///< End of the last operation = begin of the next one
        PDFInteger pendingOffset = 0;
    };

    /// Adds the next stream to the content at the top of the content stack
    /// \param data Decoded data of the stream
    /// \param decoded The stream could be decoded
    void addContentStream(const QByteArray& data, bool decoded);

    /// Releases the data of the stream, which was processed (unless isContentDataRetained)
    void finishContentStream();

    /// Sets the range of the current operation of the content at the top of the content stack:
    /// it ends at \p endOffset of the stream being processed, the next operation begins there
    void setOperationRangeEnd(PDFInteger endOffset);

    /// The content being processed; after processContents the content of the page
    const ContentContext& getCurrentContentContext() const { return m_contentStack.empty() ? m_pageContentContext : m_contentStack.back(); }

    /// The current path of a content
    struct CurrentPath
    {
        QPainterPath path;
        bool isZeroLengthSubpath = false;               ///< The last subpath has more points at one place (QPainterPath drops them)
        std::optional<Qt::FillRule> clippingFillRule;   ///< Fill rule of W, W*: the path clips after its painting operator
        bool isSubpathClosed = false;                   ///< The last subpath has been closed by an operator
        std::vector<int> openEnds;                      ///< Last points of the open subpaths, which return to their beginning

        /// Ends the last subpath: its zero length is kept in the path (PDFDeviceGeometry::addZeroLengthSegment)
        /// \param isClosed The subpath is closed by an operator
        void finishSubpath(bool isClosed);

        /// QPainterPath closes a subpath by a segment to its beginning, so an open subpath, whose last point is there,
        /// is the same for it. The ends of these subpaths are moved by a negligible length, so they have caps and not
        /// a join, when the path is stroked (ISO 32000-2, 8.5.3.2).
        void separateOpenEnds();
    };

    /// Pushes a content of one stream onto the content stack and pops it in its destructor.
    /// A nested content (a form, a cell of a tiling pattern, a glyph procedure, a content given
    /// by the caller) is a content stream of its own, also for the operand stack: it starts with
    /// an empty one - the operands of the operator, which is being executed outside, are not
    /// visible inside -, and what it leaves there does not reach the outer content, whose
    /// operands are back, when the nested content ends (also by an exception). The same holds for the
    /// current path. The streams of /Contents of a page are one content and share the operand stack
    /// (they have no guard). The guard also remembers the graphic state at the beginning of the content.
    class PDFContentContextGuard
    {
    public:
        explicit PDFContentContextGuard(PDFPageContentProcessor* processor, const QByteArray& content);
        ~PDFContentContextGuard();

    private:
        PDFPageContentProcessor* m_processor;
        PDFFlatArray<PDFLexicalAnalyzer::Token, 33> m_outerOperands;
        CurrentPath m_outerCurrentPath;
        PDFPageContentProcessorState m_outerInitialState;
    };

    /// Cells of a tiling pattern along one axis, which can touch the painted area (getTilingCellRange)
    struct PDFTilingCellRange
    {
        PDFInteger first = 0;   ///< Index of the first cell: it is moved by first * step
        PDFInteger count = 0;   ///< Number of the cells, 0 = no cell reaches into the area
    };

    /// Returns the cells of the lattice of a tiling pattern along one axis of the pattern space
    /// (ISO 32000-2, 8.7.3.1), whose box reaches into the painted area: the cell k covers
    /// [boxMin + k * step, boxMax + k * step].
    /// \param areaMin Lower bound of the painted area in the pattern space
    /// \param areaMax Upper bound of the painted area
    /// \param boxMin Lower bound of /BBox of the pattern
    /// \param boxMax Upper bound of /BBox
    /// \param step Absolute value of /XStep or /YStep (no cell for a step, which is not positive)
    static PDFTilingCellRange getTilingCellRange(PDFReal areaMin, PDFReal areaMax, PDFReal boxMin, PDFReal boxMax, PDFReal step);

    /// Reports the failure of an inline image, whose dictionary or end could not be read or
    /// whose painting failed: the call before the operation, if it was not done yet, and
    /// performOperatorFailed
    void reportInlineImageFailed(bool* isIntercepted, const QByteArray& command, const PDFRenderError& error);

    /// Processes single command
    void processCommand(const QByteArray& command);

    /// Executes the operator of a command (processCommand, between the calls of the intercept)
    void executeOperator(Operator op, const QByteArray& command);

    /// Processes an inline image: the parser is after its BI, it is moved after its EI
    /// \param parser Lexical analyzer of \p content
    /// \param content The stream being processed
    /// \param command The command BI
    /// \param inlineImageIndex Index of the image in its content (InlineImagePosition)
    void processInlineImage(PDFLexicalAnalyzer& parser, const QByteArray& content, const QByteArray& command, PDFInteger inlineImageIndex);

    /// Performs path painting
    /// \param path Path, which should be drawn (can be emtpy - in that case nothing happens)
    /// \param stroke Stroke the path
    /// \param fill Fill the path using given rule
    /// \param text Is text being drawn?
    /// \param fillRule Fill rule used in the fill mode
    void processPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule);

    /// Paints the area of the path by the pattern (a part of processPathPainting)
    /// \param patternColorSpace Color space with the pattern
    /// \param path Path to be filled or stroked
    /// \param stroke Stroke the path (otherwise it is filled)
    /// \param isWidened Has a thin path the minimal width (PDFDeviceGeometry)?
    void processPatternPainting(const PDFPatternColorSpace* patternColorSpace, const QPainterPath& path, bool stroke, bool isWidened);

    /// Paints the stencil mask by the current filling pattern (ISO 32000-2, 8.9.6.2)
    /// \param mask Mask (QImage::Format_Alpha8)
    void processStencilMaskPainting(QImage mask);

    /// Device geometry of the current matrix for the shapes painted by a pattern
    /// \param isWidened Have the thin shapes the minimal width?
    PDFDeviceGeometry createPatternGeometry(bool isWidened) const;

    /// Ends the current path: paints it by the operator, and then clips by it, when W or W* has marked it. The current
    /// path is empty afterwards, also when the painting fails (ISO 32000-2, 8.5.3.1).
    /// \param close Close the last subpath first
    /// \param stroke Stroke the path
    /// \param fill Fill the path
    /// \param fillRule Fill rule of the fill
    void processCurrentPath(bool close, bool stroke, bool fill, Qt::FillRule fillRule);

    /// Clips by the path (performClipping, or performClipEverything for a path without an area)
    void processClipping(const QPainterPath& path);

    /// Limits the clipping area of the graphic state by the box in the current user space
    void limitClippingArea(const QRectF& boundingBox);

    /// Returns the area of the stroke of the path by the current graphic state, in the user space
    /// \param isWidened Has a thin line the minimal width?
    QPainterPath createStrokeOutline(const QPainterPath& path, bool isWidened) const;

    /// Returns the shape of a stencil mask in the unit square of an image as a path (nonzero rule), or std::nullopt,
    /// when it has more than MAXIMUM_STENCIL_MASK_RUNS runs of samples.
    /// \param mask Mask (QImage::Format_Alpha8)
    static std::optional<QPainterPath> createStencilMaskPath(const QImage& mask);

    /// Performs tiling pattern painting. The content of each cell is a content stream of its
    /// own (ISO 32000-2, 8.7.3.1): it starts with the graphic state of the beginning of its parent content
    /// and with the initial parameters of the transparency (11.6.7).
    /// \param tilingPattern Tiling pattern to be painted
    /// \param path Clipping path
    /// \param stroke The path is the outline of a stroke
    /// \param uncoloredPatternColorSpace Color space for uncolored color patterns
    /// \param uncoloredPatternColor Uncolored color pattern color
    void processTillingPatternPainting(const PDFTilingPattern* tilingPattern,
                                       const QPainterPath& path,
                                       bool stroke,
                                       PDFColorSpacePointer uncoloredPatternColorSpace,
                                       PDFColor uncoloredPatternColor);

    /// Puts the tiling pattern to the stack of the painted ones
    /// \returns false (and an error is reported), if it is painted already or the patterns are nested too deeply
    bool beginTilingPattern(PDFObjectReference reference);

    /// Sets the graphic state of the beginning of a cell of a tiling pattern (ISO 32000-2, 8.7.3.1, 11.6.7)
    /// \param tilingPattern Tiling pattern
    /// \param initialState Graphic state of the beginning of the parent content of the pattern
    /// \param matrix Matrix of the pattern space to the page
    /// \param clippingArea Clipping area
    /// \param uncoloredPatternColorSpace Color space of an uncolored pattern
    /// \param uncoloredPatternColor Color of an uncolored pattern
    void setTilingCellState(const PDFTilingPattern* tilingPattern,
                            const PDFPageContentProcessorState& initialState,
                            const QTransform& matrix,
                            const std::optional<QRectF>& clippingArea,
                            const PDFColorSpacePointer& uncoloredPatternColorSpace,
                            const PDFColor& uncoloredPatternColor);

    /// Processes the form stream
    /// \param stream Stream of the form
    /// \param transparencyGroup Transparency group, null = the form is processed as if it had none
    void processFormStream(const PDFStream* stream, const PDFObject& transparencyGroup);

    /// Applies graphic state dictionary
    /// \param graphicStateDictionary Dictionary to be applied to the current graphic state
    void processApplyGraphicState(const PDFDictionary* graphicStateDictionary);

    enum class MarkedContentKind
    {
        OptionalContent,
        Other
    };

    struct MarkedContentState
    {
        inline explicit MarkedContentState() = default;
        inline explicit MarkedContentState(const QByteArray& tag, MarkedContentKind kind, bool contentSuppressed) :
            tag(tag),
            kind(kind),
            contentSuppressed(contentSuppressed)
        {

        }

        QByteArray tag;
        MarkedContentKind kind = MarkedContentKind::Other;
        bool contentSuppressed = false;
    };

    /// Puts away what belongs to the place of the content being processed and not to its graphic state (open text objects, marked
    /// content, uncolored glyphs and patterns), until the guard ends
    class PDFIndependentContentGuard
    {
    public:
        explicit PDFIndependentContentGuard(PDFPageContentProcessor* processor);
        ~PDFIndependentContentGuard();

    private:
        void swap();

        PDFPageContentProcessor* m_processor;
        PDFObjectReference m_contentStreamOwner;
        PDFInteger m_inlineImageCounter = 0;
        int m_textBeginEndState = 0;
        int m_compatibilityBeginEndState = 0;
        int m_drawingUncoloredTilingPatternState = 0;
        bool m_isType3GlyphUncolored = false;
        QPainterPath m_textClippingPath;
        std::vector<MarkedContentState> m_markedContentStack;
    };

    /// Saves the graphic state for a nested content (a form, a glyph procedure, a pattern cell)
    /// and restores it at its end. The nested content is painted as if wrapped in q ... Q (ISO
    /// 32000-2, 8.10.1): a Q of the content never restores a state saved before it (the operator
    /// fails, operatorRestoreGraphicState), and the end restores the states the content left
    /// saved too. The destructor never throws.
    class PDFPageContentProcessorStateGuard
    {
    public:
        explicit PDFPageContentProcessorStateGuard(PDFPageContentProcessor* processor);
        ~PDFPageContentProcessorStateGuard();

    private:
        PDFPageContentProcessor* m_processor;

        /// The depth of the stack of the graphic states before the guard saved the state
        std::size_t m_stackDepth;

        /// The depth, below which a Q did not restore, before the guard
        std::size_t m_previousStackFloor;

        // Stored resources
        const PDFDictionary* m_colorSpaceDictionary;
        const PDFDictionary* m_fontDictionary;
        const PDFDictionary* m_xobjectDictionary;
        const PDFDictionary* m_extendedGraphicStateDictionary;
        const PDFDictionary* m_propertiesDictionary;
        const PDFDictionary* m_shadingDictionary;
        const PDFDictionary* m_patternDictionary;
        ProcedureSets m_procedureSets;
    };

    /// Saves the graphic state and restores it at its end (q ... Q around a part of the work of
    /// the processor, a cell of a tiling pattern among them), as PDFPageContentProcessorStateGuard
    /// without the resources: a Q inside never restores a state saved before the guard, and the
    /// destructor never throws.
    class PDFPageContentProcessorGraphicStateSaveRestoreGuard
    {
    public:
        explicit PDFPageContentProcessorGraphicStateSaveRestoreGuard(PDFPageContentProcessor* processor);
        ~PDFPageContentProcessorGraphicStateSaveRestoreGuard();

    private:
        PDFPageContentProcessor* m_processor;
        std::size_t m_stackDepth;           ///< Depth of the stack before the save of the guard
        std::size_t m_previousStackFloor;   ///< The floor of the stack before the guard
    };

    /// Saves the graphic state for a guard: the depth of the stack before the save is returned,
    /// the floor of the stack before the guard is stored to \p previousStackFloor, and a Q does
    /// not restore the saved state, until endGuardedGraphicState
    std::size_t beginGuardedGraphicState(std::size_t* previousStackFloor);

    /// The end of a guard of beginGuardedGraphicState: the states saved since \p stackDepth are
    /// restored (also those the guarded content left saved, which is an error of the content) and
    /// the floor of the stack is \p previousStackFloor again. It never throws.
    void endGuardedGraphicState(std::size_t stackDepth, std::size_t previousStackFloor);

    /// Restores the saved graphic states until the stack has \p stackDepth states (or fewer). Each
    /// restore is told to the descendant before and after it, as by Q; an error of a descendant is
    /// added to the error list, it never leaves this function.
    void restoreGraphicStateToDepth(std::size_t stackDepth);

    /// Wrapper for PDF Name
    struct PDFOperandName
    {
        QByteArray name;
    };

    /// Wrapper for PDF String
    struct PDFOperandString
    {
        QByteArray string;
    };

    template<typename T>
    T readOperand(size_t index) const;

    template<size_t index, typename T>
    inline T readOperand() const { return readOperand<T>(index); }

    template<typename Tuple, class F, std::size_t... I>
    inline void invokeOperatorImpl(F function, std::index_sequence<I...>)
    {
        (this->*function)(readOperand<I, typename std::tuple_element<I, Tuple>::type>()...);
    }

    /// Function invokes operator (function) with given arguments. For that reason, variadic
    /// templates are used. Basically, for each argument of the function, we need type of the argument,
    /// and its index. To retrieve it, we use std::tuple, variadic template and functionality
    /// analogic to std::apply implementation.
    template<typename... Operands>
    inline void invokeOperator(void(PDFPageContentProcessor::* function)(Operands...))
    {
        invokeOperatorImpl<std::tuple<Operands...>>(function, std::make_index_sequence<std::tuple_size_v<std::remove_reference_t<std::tuple<Operands...>>>>{});
    }

    /// Adds a segment to the current path. QPainterPath drops a segment of zero length, so it is remembered
    /// (CurrentPath::isZeroLengthSubpath).
    /// \param addToPath Function, which adds the segment to the path
    template<typename Function>
    inline void addSegment(Function addToPath)
    {
        const int elementCount = m_currentPath.path.elementCount();
        const bool isFirstSegment = elementCount > 0 && m_currentPath.path.elementAt(elementCount - 1).isMoveTo();
        addToPath(m_currentPath.path);
        m_currentPath.isSubpathClosed = false;
        m_currentPath.isZeroLengthSubpath = isFirstSegment && m_currentPath.path.elementCount() == elementCount;
    }

    /// Returns the current poin in the path. If path doesn't exist, then
    /// exception is thrown.
    QPointF getCurrentPoint() const;

    /// Notifies the updated graphic state. If nothing changed in graphic state, then nothing happens.
    void updateGraphicState();

    template<typename... Operands>
    inline QColor getColorFromColorSpace(const PDFAbstractColorSpace* colorSpace, Operands... operands)
    {
        constexpr const size_t operandCount = sizeof...(Operands);
        const size_t colorSpaceComponentCount = colorSpace->getColorComponentCount();
        if (operandCount == colorSpaceComponentCount)
        {
            return colorSpace->getColor(PDFColor(static_cast<PDFColorComponent>(operands)...), m_CMS, m_graphicState.getRenderingIntent(), this);
        }
        else
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color component count. Provided %1, required %2.").arg(operandCount).arg(colorSpaceComponentCount));
        }
    }

    // General graphic state        w, J, j, M, d, ri, i, gs
    void operatorSetLineWidth(PDFReal lineWidth);           ///< w, sets the line width
    void operatorSetLineCap(PDFInteger lineCap);            ///< J, sets the line cap
    void operatorSetLineJoin(PDFInteger lineJoin);          ///< j, sets the line join
    void operatorSetMitterLimit(PDFReal mitterLimit);       ///< M, sets the mitter limit
    void operatorSetLineDashPattern();                      ///< d, sets the line dash pattern
    void operatorSetRenderingIntent(PDFOperandName intent);        ///< ri, sets the rendering intent
    void operatorSetFlatness(PDFReal flatness);             ///< i, sets the flattness (number in range from 0 to 100)
    void operatorSetGraphicState(PDFOperandName dictionaryName);   ///< gs, sets the whole graphic state (stored in resource dictionary)

    // Special graphic state:       q, Q, cm
    void operatorSaveGraphicState();                   ///< q, saves the graphic state
    void operatorRestoreGraphicState();                ///< Q, restores the graphic state
    void operatorAdjustCurrentTransformationMatrix(PDFReal a, PDFReal b, PDFReal c, PDFReal d, PDFReal e, PDFReal f);  ///< cm, modify the current transformation matrix by matrix multiplication

    // Path construction operators
    void operatorMoveCurrentPoint(PDFReal x, PDFReal y);
    void operatorLineTo(PDFReal x, PDFReal y);
    void operatorBezier123To(PDFReal x1, PDFReal y1, PDFReal x2, PDFReal y2, PDFReal x3, PDFReal y3);
    void operatorBezier23To(PDFReal x2, PDFReal y2, PDFReal x3, PDFReal y3);
    void operatorBezier13To(PDFReal x1, PDFReal y1, PDFReal x3, PDFReal y3);
    void operatorEndSubpath();
    void operatorRectangle(PDFReal x, PDFReal y, PDFReal width, PDFReal height);

    // Path painting operators
    void operatorPathStroke();
    void operatorPathCloseStroke();
    void operatorPathFillWinding();
    void operatorPathFillEvenOdd();
    void operatorPathFillStrokeWinding();
    void operatorPathFillStrokeEvenOdd();
    void operatorPathCloseFillStrokeWinding();
    void operatorPathCloseFillStrokeEvenOdd();
    void operatorPathClear();

    // Clipping paths:             W, W*
    void operatorClipWinding(); ///< W, modify current clipping path by intersecting it with current path using "Non zero winding number rule"
    void operatorClipEvenOdd(); ///< W*, modify current clipping path by intersecting it with current path using "Even-odd rule"

    // Type 3 font:                d0, d1
    void operatorType3FontSetOffset(PDFReal wx, PDFReal wy);        ///< d0, set width information, see PDF 1.7 Reference, Table 5.10
    void operatorType3FontSetOffsetAndBB(PDFReal wx, PDFReal wy, PDFReal llx, PDFReal lly, PDFReal urx, PDFReal ury);   ///< d1, set offset and glyph bounding box

    // Color:                      CS, cs, SC, SCN, sc, scn, G, g, RG, rg, K, k
    void operatorColorSetStrokingColorSpace(PDFOperandName name);                           ///< CS, set current color space for stroking operations
    void operatorColorSetFillingColorSpace(PDFOperandName name);                            ///< cs, set current color space for filling operations
    void operatorColorSetStrokingColor();                                                   ///< SC, set current stroking color
    void operatorColorSetStrokingColorN();                                                  ///< SCN, same as SC, but also supports Pattern, Separation, DeviceN and ICCBased color spaces
    void operatorColorSetFillingColor();                                                    ///< sc, set current filling color
    void operatorColorSetFillingColorN();                                                   ///< scn, same as sc, but also supports Pattern, Separation, DeviceN and ICCBased color spaces
    void operatorColorSetDeviceGrayStroking(PDFReal gray);                                  ///< G, set DeviceGray color space for stroking color and set color
    void operatorColorSetDeviceGrayFilling(PDFReal gray);                                   ///< g, set DeviceGray color space for filling color and set color
    void operatorColorSetDeviceRGBStroking(PDFReal r, PDFReal g, PDFReal b);                ///< RG, set DeviceRGB color space for stroking color and set color
    void operatorColorSetDeviceRGBFilling(PDFReal r, PDFReal g, PDFReal b);                 ///< rg, set DeviceRGB color space for filling color and set color
    void operatorColorSetDeviceCMYKStroking(PDFReal c, PDFReal m, PDFReal y, PDFReal k);    ///< K, set DeviceCMYK color space for stroking color and set color
    void operatorColorSetDeviceCMYKFilling(PDFReal c, PDFReal m, PDFReal y, PDFReal k);     ///< k, set DeviceCMYK color space for filling color and set color

    // Text object:                BT, ET
    void operatorTextBegin();                          ///< BT, begin text object, initialize text matrices, cannot be nested
    void operatorTextEnd();                            ///< ET, end text object, cannot be nested

    // Text state:                 Tc, Tw, Tz, TL, Tf, Tr, Ts
    void operatorTextSetCharacterSpacing(PDFReal charSpacing);                  ///< Tc, set text character spacing
    void operatorTextSetWordSpacing(PDFReal wordSpacing);                       ///< Tw, set text word spacing
    void operatorTextSetHorizontalScale(PDFReal horizontalScaling);             ///< Tz, set text horizontal scaling (in percents, 100% = normal scaling)
    void operatorTextSetLeading(PDFReal leading);                               ///< TL, set text leading
    void operatorTextSetFontAndFontSize(PDFOperandName fontName, PDFReal fontSize);    ///< Tf, set text font (name from dictionary) and its size
    void operatorTextSetRenderMode(PDFInteger mode);                            ///< Tr, set text render mode
    void operatorTextSetRise(PDFReal rise);                                     ///< Ts, set text rise

    // Text positioning:           Td, TD, Tm, T*
    void operatorTextMoveByOffset(PDFReal t_x, PDFReal t_y);                                        ///< Td, move by offset
    void operatorTextSetLeadingAndMoveByOffset(PDFReal t_x, PDFReal t_y);                           ///< TD, sets text leading and moves by offset, x y TD is equivalent to sequence -y TL x y Td
    void operatorTextSetMatrix(PDFReal a, PDFReal b, PDFReal c, PDFReal d, PDFReal e, PDFReal f);   ///< Tm, set text matrix
    void operatorTextMoveByLeading();                                                               ///< T*, moves text by leading, equivalent to 0 leading Td

    // Text showing:               Tj, TJ, ', "
    void operatorTextShowTextString(PDFOperandString text);                                     ///< Tj, show text string
    void operatorTextShowTextIndividualSpacing();                                               ///< TJ, show text, allow individual text spacing
    void operatorTextNextLineShowText(PDFOperandString text);                                   ///< ', move to the next line and show text ("string '" is equivalent to "T* string Tj")
    void operatorTextSetSpacingAndShowText(PDFReal t_w, PDFReal t_c, PDFOperandString text);    ///< ", move to the next line, set spacing and show text (equivalent to sequence "w1 Tw w2 Tc string '")

    // Shading pattern:            sh
    void operatorShadingPaintShape(PDFOperandName name);                  ///< sh, paint shape

    // XObject:                    Do
    void operatorPaintXObject(PDFOperandName name); ///< Do, paint the X Object (image, form, ...)

    // Marked content:             MP, DP, BMC, BDC, EMC
    void operatorMarkedContentPoint(PDFOperandName name);                                       ///< MP, marked content point
    void operatorMarkedContentPointWithProperties(PDFOperandName name, PDFObject properties);   ///< DP, marked content point with properties
    void operatorMarkedContentBegin(PDFOperandName name);                                       ///< BMC, begin of sequence of marked content
    void operatorMarkedContentBeginWithProperties(PDFOperandName name, PDFObject properties);   ///< BDC, begin of sequence of marked content with properties
    void operatorMarkedContentEnd();                                                            ///< EMC, end of marked content sequence

    // Compatibility:              BX, EX
    void operatorCompatibilityBegin();   ///< BX, Compatibility mode begin (unrecognized operators are ignored)
    void operatorCompatibilityEnd();     ///< EX, Compatibility mode end

    /// Draws the text using the text sequence
    /// \param font Realized font, which created the text sequence. It owns the outlines
    ///        of the glyphs of the sequence, so the caller must hold the font (not only
    ///        a reference to a pointer, which can be changed by a nested content stream),
    ///        until the function returns.
    /// \param textSequence Text sequence
    void drawText(const PDFRealizedFontPointer& font, const TextSequence& textSequence);

    /// Returns realized font
    const PDFRealizedFontPointer& getRealizedFont() { return m_realizedFont.get(this, &PDFPageContentProcessor::getRealizedFontImpl); }

    /// Returns realized font (or empty font, if font can't be realized)
    PDFRealizedFontPointer getRealizedFontImpl();

    /// Returns the painter path of the glyph (in the coordinate system of the glyph).
    /// Outline of the glyph is shared by the threads, which use the font, but a painter
    /// path must not be (its functions marked as const write into its data, and the data
    /// can be shared by the copies of the path). So the processor creates its own path
    /// from the outline, when the glyph is painted for the first time, and the path and
    /// its copies are used only by the thread of the processor. Returned reference is
    /// valid, until the function is called again.
    /// \param outline Outline of the glyph
    const QPainterPath& getGlyphPath(const PDFGlyphOutline& outline);

    /// The box of a glyph of a Type 3 font in its glyph space (B147 of the plan of step 6 of phase 2;
    /// ISO 32000-2, 9.6.4, 9.6.5, Table 112): the glyph is a content stream without an outline, so its
    /// box is the box of its d1 operator (\p glyphBox), else /FontBBox of the font (all zeros: no
    /// assumption), else estimated from its advance - the advance wide and 1.2 advance high from 0.2
    /// advance below the baseline. Empty for a glyph of no advance and no box.
    /// \param font The Type 3 font
    /// \param glyphBox The box of d1 of the glyph (std::nullopt: d0 or none)
    /// \param advance The advance of the glyph in its glyph space
    QRectF getType3GlyphBox(const PDFFont* font, const std::optional<QRectF>& glyphBox, PDFReal advance) const;

    /// Ends the text object, which a glyph procedure of a Type 3 font has left open (a glyph
    /// procedure is a content stream of its own, ISO 32000-2, 9.6.4: its text object never
    /// reaches the content, which shows the glyph). The text object is ended as by the
    /// operator ET and one error of the procedure is reported; nothing happens, when no text
    /// object of the procedure is open. The cell of a tiling pattern is the same case.
    /// \param message Error
    void finishNestedTextObject(QString message);

    /// Remembers /FontBBox of a Type 3 font set by Tf (the box in its glyph space, Table 112)
    /// \param font The font
    /// \param fontObject The font dictionary (or its reference) of the resources
    void rememberType3FontBox(const PDFFontPointer& font, const PDFObject& fontObject);

    /// Checks, if stroking color is valid
    void checkStrokingColor();

    /// Checks, if filling color is valid
    void checkFillingColor();

    /// Read object from operand stack
    PDFObject readObjectFromOperandStack(size_t startPosition) const;

    /// Implementation of painting of XObject image
    void paintXObjectImage(const PDFStream* stream, PDFObjectReference reference);

    /// Report warning about color operators in uncolored tiling pattern (or in a glyph of d1)
    void reportWarningAboutColorOperatorsInUTP();

    /// Set rendering intent by name
    void setRenderingIntentByName(QByteArray renderingIntentName);

    /// Finishes marked content (if end of marked content is missing)
    void finishMarkedContent();

    const PDFPage* m_page;
    const PDFDocument* m_document;
    const PDFFontCache* m_fontCache;
    const PDFICCProfileCache* m_iccProfileCache;
    const PDFCMS* m_CMS;
    const PDFOptionalContentActivity* m_optionalContentActivity;
    const PDFOperationControl* m_operationControl;
    const PDFDictionary* m_colorSpaceDictionary;
    const PDFDictionary* m_fontDictionary;
    const PDFDictionary* m_xobjectDictionary;
    const PDFDictionary* m_extendedGraphicStateDictionary;
    const PDFDictionary* m_propertiesDictionary;
    const PDFDictionary* m_shadingDictionary;
    const PDFDictionary* m_patternDictionary;
    ProcedureSets m_procedureSets;

    /// The dictionaries of the resources of the page (initDictionaries of the page): the
    /// fallback of initInheritedDictionaries
    struct PageResourceDictionaries
    {
        const PDFDictionary* colorSpaceDictionary = nullptr;
        const PDFDictionary* fontDictionary = nullptr;
        const PDFDictionary* xobjectDictionary = nullptr;
        const PDFDictionary* extendedGraphicStateDictionary = nullptr;
        const PDFDictionary* propertiesDictionary = nullptr;
        const PDFDictionary* shadingDictionary = nullptr;
        const PDFDictionary* patternDictionary = nullptr;
    };
    PageResourceDictionaries m_pageResourceDictionaries;

    /// getInheritedDictionary: (page dictionary, caller dictionary) -> the merged dictionary
    std::map<std::pair<const PDFDictionary*, const PDFDictionary*>, PDFObject> m_inheritedDictionaries;
    size_t m_inheritedDictionaryEntryCount = 0;

    /// A device color space, which can be replaced by a default color space (ISO 32000-2, 8.6.5.6)
    enum class DeviceColorSpace
    {
        Gray,
        RGB,
        CMYK
    };
    static constexpr size_t DEVICE_COLOR_SPACE_COUNT = 3;
    using DeviceColorSpaces = std::array<PDFColorSpacePointer, DEVICE_COLOR_SPACE_COUNT>;

    /// The device color space for the content being processed: /DefaultGray, /DefaultRGB or /DefaultCMYK of its resources, or the device
    /// space itself. A default color space, which cannot be used, is reported once and the device space is used.
    const PDFColorSpacePointer& getDeviceColorSpace(DeviceColorSpace deviceColorSpace);
    PDFColorSpacePointer createDeviceColorSpace(DeviceColorSpace deviceColorSpace);

    /// The device color space of the name
    static std::optional<DeviceColorSpace> getDeviceColorSpaceByName(const QByteArray& name);

    /// The color space given by a name or by an array: names in the resources of the content being processed are replaced by what they stand
    /// for, and an array with a name only by the name (ISO 32000-2, 8.6.3)
    PDFObject findColorSpaceObject(PDFObject object) const;

    /// The device color space given by the object, also through the resources. It is the same as its name in the content, so the default color
    /// spaces, the initial color and the nonzero overprint mode apply to it too.
    std::optional<DeviceColorSpace> findDeviceColorSpace(const PDFObject& object) const;

    /// The device color space under the space [/Pattern space] of the uncolored patterns
    std::optional<DeviceColorSpace> findUnderlyingDeviceColorSpace(const PDFObject& object) const;

    /// The initial color of the color space selected by the name, converted and original
    std::pair<QColor, PDFColor> getInitialColor(const PDFAbstractColorSpace* colorSpace, const QByteArray& name);

    /// Sets the initial colors (ISO 32000-2, Table 51) for the content being processed
    void setInitialColors();

    /// The device color spaces themselves
    DeviceColorSpaces m_deviceColorSpaces;

    /// The spaces of getDeviceColorSpace for the dictionary m_currentDeviceColorSpaceDictionary (they are in m_colorSpaceCache)
    DeviceColorSpaces* m_currentDeviceColorSpaces = nullptr;
    const PDFDictionary* m_currentDeviceColorSpaceDictionary = nullptr;

    /// Color spaces created by name from a single color space dictionary
    struct PDFColorSpaceCacheItem
    {
        /// Holds the dictionary, so its address (which is the key of the cache)
        /// cannot be reused by another dictionary during processing.
        PDFObject dictionaryObject;
        std::map<QByteArray, PDFColorSpacePointer> colorSpaces;

        /// The spaces of getDeviceColorSpace, which have been used
        DeviceColorSpaces deviceColorSpaces;
    };

    /// Cache of the named color spaces, for each color space dictionary used
    std::map<const PDFDictionary*, PDFColorSpaceCacheItem> m_colorSpaceCache;

    /// The spaces of /DefaultCMYK in m_colorSpaceCache, which replace DeviceCMYK
    std::vector<const PDFAbstractColorSpace*> m_defaultCmykColorSpaces;

    /// Array with current operand arguments
    PDFFlatArray<PDFLexicalAnalyzer::Token, 33> m_operands;

    /// Stack with saved graphic states
    std::stack<PDFPageContentProcessorState> m_stack;

    /// The number of the saved graphic states, which belong to the guards of the nested contents
    /// being processed (PDFPageContentProcessorStateGuard): Q does not restore them
    std::size_t m_graphicStateStackFloor = 0;

    /// Stack with transparency groups
    std::stack<PDFTransparencyGroup> m_transparencyGroupStack;

    /// Stack with marked content
    std::vector<MarkedContentState> m_markedContentStack;

    /// Current graphic state
    PDFPageContentProcessorState m_graphicState;

    /// List of errors
    QList<PDFRenderError> m_errorList;

    /// Current painter path
    CurrentPath m_currentPath;

    /// Graphic state at the beginning of the content being processed: the cells of its tiling patterns start with it
    PDFPageContentProcessorState m_contentInitialState;

    /// Nesting level of the begin/end of text object
    int m_textBeginEndState;

    /// Compatibility level (if positive, then unrecognized operators are ignored)
    int m_compatibilityBeginEndState;

    /// Is drawing uncolored tiling pattern?
    int m_drawingUncoloredTilingPatternState;

    /// The glyph procedure of a Type 3 font being processed (or a content inside of it) has begun by d1, so
    /// its color operators are ignored
    bool m_isType3GlyphUncolored;

    /// Actually realized physical font
    PDFCachedItem<PDFRealizedFontPointer> m_realizedFont;

    /// Maximal number of stored painter paths of the glyphs. If it is reached (by a page
    /// content, which switches between a large number of fonts), all the paths are removed.
    static constexpr size_t GLYPH_PATH_LIMIT = 4096;

    /// Painter paths of the glyphs painted by this processor, see \p getGlyphPath. The key
    /// is the identifier of the outline, not its address: the processor does not own the fonts
    /// (a font removed from the font cache must be released), and the address of an outline
    /// of a released font can be used by another outline, while the identifier cannot.
    std::unordered_map<quint64, QPainterPath> m_glyphPaths;

    /// The box of d1 of the glyph of a Type 3 font being processed (getType3GlyphBox), std::nullopt = none
    std::optional<QRectF> m_type3GlyphBox;

    /// /FontBBox of the Type 3 fonts set by Tf (rememberType3FontBox): the font is held, so its address
    /// is never another font's; at most MAXIMUM_TYPE3_FONT_BOXES fonts (a hostile page of many fonts
    /// starts again)
    std::vector<std::pair<PDFFontPointer, QRectF>> m_type3FontBoxes;
    static constexpr size_t MAXIMUM_TYPE3_FONT_BOXES = 64;

    /// Glyphs of the current text object, which will become a clip at its end (nonzero rule). The path
    /// is in the space of the page (the current transformation matrix is applied).
    QPainterPath m_textClippingPath;

    /// Base matrix to be used when drawing patterns. Concatenate this matrix
    /// with pattern matrix to get transformation from pattern space to device space.
    QTransform m_patternBaseMatrix;

    /// Matrix mapping page points to the device points
    QTransform m_pagePointToDevicePointMatrix;

    /// Bounding rectangle of pages media box in device space coordinates. If drawing rotation
    /// is zero, then it corresponds to the scaled media box of the page.
    QRectF m_pageBoundingRectDeviceSpace;

    /// Mesh quality settings
    PDFMeshQualitySettings m_meshQualitySettings;

    /// Set with rendering errors, which were reported (and should be reported once)
    std::set<QString> m_onceReportedErrors;

    /// Active structural parent key
    PDFInteger m_structuralParentKey;

    /// Form XObjects being drawn (operator Do): a form drawing itself, also through
    /// other forms, would overflow the stack
    std::vector<PDFObjectReference> m_formStack;

    /// The content, whose inline images are counted (the page, a form XObject), and the count of
    /// its operators BI so far (InlineImagePosition)
    PDFObjectReference m_contentStreamOwner;
    PDFInteger m_inlineImageCounter = 0;
    InlineImagePosition m_inlineImagePosition;

    /// Most form XObjects drawn inside of each other
    static constexpr size_t MAXIMUM_FORM_NESTING = 32;

    /// The contents being processed, the innermost one last (getCurrentContentContext). The
    /// content of a page is its first item during processContents.
    std::vector<ContentContext> m_contentStack;

    /// The content of the page after processContents has ended (its streams and the range of
    /// its last operation stay readable until the next processing)
    ContentContext m_pageContentContext;

    /// The glyph procedures of Type 3 fonts being processed, the innermost one last: a procedure
    /// showing a glyph of a Type 3 font (also its own, also through other glyphs) would overflow
    /// the stack. The procedures are owned by their fonts, which the callers of drawText hold.
    std::vector<const QByteArray*> m_type3GlyphStack;

    /// The tiling patterns being painted, the innermost one last: a pattern, whose cell paints by the same pattern (also
    /// through other patterns, forms and glyphs), would overflow the stack. The reference is invalid for a
    /// pattern, which is not an indirect object.
    std::vector<PDFObjectReference> m_tilingPatternStack;

    /// Most tiling patterns painted inside of each other. A pattern over the limit and a pattern, which is being painted
    /// already, are not painted, the error is reported once.
    static constexpr size_t MAXIMUM_TILING_PATTERN_NESTING = 8;

    /// Most runs of samples of a stencil mask, which is painted by a pattern as a path. The clip of
    /// QPainter by a path of more rectangles is very slow (its time grows with the square of their count).
    static constexpr size_t MAXIMUM_STENCIL_MASK_RUNS = 2000;

protected:
    /// Most glyph procedures of Type 3 fonts processed inside of each other (a glyph, whose
    /// procedure shows a glyph of a Type 3 font: two in a sensible document). A glyph over the
    /// limit and a procedure, which is being processed already, are not processed: the glyph is
    /// not painted, its advance is kept, the error is reported once.
    static constexpr size_t MAXIMUM_TYPE3_GLYPH_NESTING = 8;

    /// Has the content selected DeviceCMYK (k, K, cs, CS, also by a name in the resources, or under an uncolored pattern), which /DefaultCMYK
    /// of its resources has replaced by the color space of the graphic state? The space of /DefaultCMYK selected by its own name is another object.
    bool isDefaultCmykColorSpace(const PDFAbstractColorSpace* colorSpace) const;

    /// Numbers of the form XObjects, tiling patterns and glyphs of Type 3 fonts, which are being drawn inside of each other. Each of them
    /// has its own limit: a content drawn, where none of them is larger, has everything, what fits here.
    std::array<size_t, 3> getNestingCounts() const { return { m_formStack.size(), m_tilingPatternStack.size(), m_type3GlyphStack.size() }; }
};

template<>
PDFReal PDFPageContentProcessor::readOperand<PDFReal>(size_t index) const;

template<>
PDFInteger PDFPageContentProcessor::readOperand<PDFInteger>(size_t index) const;

template<>
PDFPageContentProcessor::PDFOperandName PDFPageContentProcessor::readOperand<PDFPageContentProcessor::PDFOperandName>(size_t index) const;

template<>
PDFPageContentProcessor::PDFOperandString PDFPageContentProcessor::readOperand<PDFPageContentProcessor::PDFOperandString>(size_t index) const;

}   // namespace pdf

#endif // PDFPAGECONTENTPROCESSOR_H
