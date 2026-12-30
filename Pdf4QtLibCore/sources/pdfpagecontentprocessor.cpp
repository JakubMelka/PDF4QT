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

#include "pdfpagecontentprocessor.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfimage.h"
#include "pdfpattern.h"
#include "pdfpathboolean.h"
#include "pdfpainterutils.h"
#include "pdfstreamfilters.h"

#include <QScopeGuard>
#include <QtMath>

#include <set>
#include <utility>

#include "pdfdbgheap.h"

namespace pdf
{

/// Helper of the operators of the page content processor
class PDFPageContentProcessorHelper
{
public:
    /// Reports, that an operator, which appends a segment from the current point (l, c, y, h),
    /// has no current point: the current path is empty (PDF Reference 1.7, 4.4.1: "if the current
    /// point is undefined, an error is generated"; the corresponding section of ISO 32000-2 is
    /// 8.5.2.1). The error is reported once for the whole content of the processor - a damaged
    /// page has thousands of such operators. Nothing else happens here: the operator builds its
    /// segment as before (from the origin; h does nothing), which is a deliberate deviation
    /// (NOTES.txt, 8.5.2.1). The operator v finds no current point by itself and fails
    /// (PDFPageContentProcessor::getCurrentPoint).
    /// \param reporter Error reporter (the processor)
    /// \param currentPath Current path of the processor
    static void reportMissingCurrentPoint(PDFRenderErrorReporter* reporter, const QPainterPath& currentPath);

    /// Names of PDFPageContentProcessor::DeviceColorSpace
    static constexpr const char* DEVICE_COLOR_SPACE_NAMES[] = { COLOR_SPACE_NAME_DEVICE_GRAY, COLOR_SPACE_NAME_DEVICE_RGB, COLOR_SPACE_NAME_DEVICE_CMYK };

    /// The largest number of the cells of a tiling pattern along one axis, which the lattice
    /// counts (PDFPageContentProcessor::getTilingCellRange): the product of two counts fits
    /// PDFInteger
    static constexpr PDFReal MAXIMUM_TILING_CELL_COUNT = 2147483647.0;

    /// The tolerance of the edges of the cells (a billionth of the step, getTilingCellBounds)
    static constexpr PDFReal TILING_CELL_TOLERANCE = 1e-9;

    /// The largest absolute value of the index of a cell, which is processed
    static constexpr PDFReal MAXIMUM_TILING_CELL_INDEX = 4.0e18;

    /// The indices of the first and of the last cell of the lattice of a tiling pattern along
    /// one axis, whose box reaches into the painted area (the parameters of
    /// PDFPageContentProcessor::getTilingCellRange). False: no cell, or an index, which is not
    /// finite or larger than MAXIMUM_TILING_CELL_INDEX.
    static bool getTilingCellBounds(PDFReal areaMin, PDFReal areaMax, PDFReal boxMin, PDFReal boxMax, PDFReal step, PDFReal* first, PDFReal* last);

    /// The number of the cells of getTilingCellBounds, not limited (0 = none): a number larger
    /// than MAXIMUM_TILING_CELL_COUNT cannot be counted
    static PDFReal getTilingCellCount(PDFReal areaMin, PDFReal areaMax, PDFReal boxMin, PDFReal boxMax, PDFReal step);

    /// The common part of two areas, of zero width or height, when they have none. An area with a number, which is
    /// not finite (the overflow of a matrix), limits nothing: its bounds are unknown.
    static QRectF getCommonArea(const QRectF& area, const QRectF& otherArea);

    /// All four sides of the area are finite numbers
    static bool isFinite(const QRectF& area);
};

void PDFPageContentProcessorHelper::reportMissingCurrentPoint(PDFRenderErrorReporter* reporter, const QPainterPath& currentPath)
{
    if (currentPath.elementCount() == 0)
    {
        reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Current point of path is not set. Path is empty."));
    }
}

bool PDFPageContentProcessorHelper::getTilingCellBounds(PDFReal areaMin, PDFReal areaMax, PDFReal boxMin, PDFReal boxMax, PDFReal step, PDFReal* first, PDFReal* last)
{
    if (!(step > 0.0) || !(areaMax >= areaMin) || !(boxMax >= boxMin))
    {
        return false;
    }

    // The cell k covers [boxMin + k * step, boxMax + k * step]. It reaches into the area, when
    // boxMin + k * step < areaMax and boxMax + k * step > areaMin; a cell, which only touches the
    // area by its edge, paints nothing in it. The tolerance (a billionth of the step) keeps such
    // a cell out, when its edge is off by a rounding error of the matrices.
    *first = std::floor((areaMin - boxMax) / step + TILING_CELL_TOLERANCE) + 1.0;
    *last = std::ceil((areaMax - boxMin) / step - TILING_CELL_TOLERANCE) - 1.0;

    return std::isfinite(*first) && std::isfinite(*last) && *last >= *first &&
           std::abs(*first) <= MAXIMUM_TILING_CELL_INDEX && std::abs(*last) <= MAXIMUM_TILING_CELL_INDEX;
}

PDFReal PDFPageContentProcessorHelper::getTilingCellCount(PDFReal areaMin, PDFReal areaMax, PDFReal boxMin, PDFReal boxMax, PDFReal step)
{
    PDFReal first = 0.0;
    PDFReal last = 0.0;
    return getTilingCellBounds(areaMin, areaMax, boxMin, boxMax, step, &first, &last) ? last - first + 1.0 : 0.0;
}

QRectF PDFPageContentProcessorHelper::getCommonArea(const QRectF& area, const QRectF& otherArea)
{
    if (!isFinite(otherArea))
    {
        return area;
    }
    if (!isFinite(area))
    {
        return otherArea;
    }

    const QPointF topLeft(qMax(area.left(), otherArea.left()), qMax(area.top(), otherArea.top()));
    const QPointF bottomRight(qMin(area.right(), otherArea.right()), qMin(area.bottom(), otherArea.bottom()));
    return QRectF(topLeft, QPointF(qMax(topLeft.x(), bottomRight.x()), qMax(topLeft.y(), bottomRight.y())));
}

bool PDFPageContentProcessorHelper::isFinite(const QRectF& area)
{
    return std::isfinite(area.left()) && std::isfinite(area.top()) && std::isfinite(area.right()) && std::isfinite(area.bottom());
}

// Graphic state operators - mapping from PDF name to the enum, splitted into groups.
// Please see Table 4.1 in PDF Reference 1.7, chapter 4.1 - Graphic Objects.
//
//  General graphic state:      w, J, j, M, d, ri, i, gs
//  Special graphic state:      q, Q, cm
//  Path construction:          m, l, c, v, y, h, re
//  Path painting:              S, s, F, f, f*, B, B*, b, b*, n
//  Clipping paths:             W, W*
//  Text object:                BT, ET
//  Text state:                 Tc, Tw, Tz, TL, Tf, Tr, Ts
//  Text positioning:           Td, TD, Tm, T*
//  Text showing:               Tj, TJ, ', "
//  Type 3 font:                d0, d1
//  Color:                      CS, cs, SC, SCN, sc, scn, G, g, RG, rg, K, k
//  Shading pattern:            sh
//  Inline images:              BI, ID, EI
//  XObject:                    Do
//  Marked content:             MP, DP, BMC, BDC, EMC
//  Compatibility:              BX, EX

static constexpr const std::pair<const char*, PDFPageContentProcessor::Operator> operators[] =
{
    // General graphic state        w, J, j, M, d, ri, i, gs
    { "w", PDFPageContentProcessor::Operator::SetLineWidth },
    { "J", PDFPageContentProcessor::Operator::SetLineCap },
    { "j", PDFPageContentProcessor::Operator::SetLineJoin },
    { "M", PDFPageContentProcessor::Operator::SetMitterLimit },
    { "d", PDFPageContentProcessor::Operator::SetLineDashPattern },
    { "ri", PDFPageContentProcessor::Operator::SetRenderingIntent },
    { "i", PDFPageContentProcessor::Operator::SetFlatness },
    { "gs", PDFPageContentProcessor::Operator::SetGraphicState },

    // Special graphic state:       q, Q, cm
    { "q", PDFPageContentProcessor::Operator::SaveGraphicState },
    { "Q", PDFPageContentProcessor::Operator::RestoreGraphicState },
    { "cm", PDFPageContentProcessor::Operator::AdjustCurrentTransformationMatrix },

    // Path construction:           m, l, c, v, y, h, re
    { "m", PDFPageContentProcessor::Operator::MoveCurrentPoint },
    { "l", PDFPageContentProcessor::Operator::LineTo },
    { "c", PDFPageContentProcessor::Operator::Bezier123To },
    { "v", PDFPageContentProcessor::Operator::Bezier23To },
    { "y", PDFPageContentProcessor::Operator::Bezier13To },
    { "h", PDFPageContentProcessor::Operator::EndSubpath },
    { "re", PDFPageContentProcessor::Operator::Rectangle },

    // Path painting:               S, s, f, F, f*, B, B*, b, b*, n
    { "S", PDFPageContentProcessor::Operator::PathStroke },
    { "s", PDFPageContentProcessor::Operator::PathCloseStroke },
    { "f", PDFPageContentProcessor::Operator::PathFillWinding },
    { "F", PDFPageContentProcessor::Operator::PathFillWinding2 },
    { "f*", PDFPageContentProcessor::Operator::PathFillEvenOdd },
    { "B", PDFPageContentProcessor::Operator::PathFillStrokeWinding },
    { "B*", PDFPageContentProcessor::Operator::PathFillStrokeEvenOdd },
    { "b", PDFPageContentProcessor::Operator::PathCloseFillStrokeWinding },
    { "b*", PDFPageContentProcessor::Operator::PathCloseFillStrokeEvenOdd },
    { "n", PDFPageContentProcessor::Operator::PathClear },

    // Clipping paths:             W, W*
    { "W", PDFPageContentProcessor::Operator::ClipWinding },
    { "W*", PDFPageContentProcessor::Operator::ClipEvenOdd },

    // Text object:                BT, ET
    { "BT", PDFPageContentProcessor::Operator::TextBegin },
    { "ET", PDFPageContentProcessor::Operator::TextEnd },

    // Text state:                 Tc, Tw, Tz, TL, Tf, Tr, Ts
    { "Tc", PDFPageContentProcessor::Operator::TextSetCharacterSpacing },
    { "Tw", PDFPageContentProcessor::Operator::TextSetWordSpacing },
    { "Tz", PDFPageContentProcessor::Operator::TextSetHorizontalScale },
    { "TL", PDFPageContentProcessor::Operator::TextSetLeading },
    { "Tf", PDFPageContentProcessor::Operator::TextSetFontAndFontSize },
    { "Tr", PDFPageContentProcessor::Operator::TextSetRenderMode },
    { "Ts", PDFPageContentProcessor::Operator::TextSetRise },

    // Text positioning:           Td, TD, Tm, T*
    { "Td", PDFPageContentProcessor::Operator::TextMoveByOffset },
    { "TD", PDFPageContentProcessor::Operator::TextSetLeadingAndMoveByOffset },
    { "Tm", PDFPageContentProcessor::Operator::TextSetMatrix },
    { "T*", PDFPageContentProcessor::Operator::TextMoveByLeading },

    // Text showing:               Tj, TJ, ', "
    { "Tj", PDFPageContentProcessor::Operator::TextShowTextString },
    { "TJ", PDFPageContentProcessor::Operator::TextShowTextIndividualSpacing },
    { "'", PDFPageContentProcessor::Operator::TextNextLineShowText },
    { "\"", PDFPageContentProcessor::Operator::TextSetSpacingAndShowText },

    // Type 3 font:                d0, d1
    { "d0", PDFPageContentProcessor::Operator::Type3FontSetOffset },
    { "d1", PDFPageContentProcessor::Operator::Type3FontSetOffsetAndBB },

    // Color:                      CS, cs, SC, SCN, sc, scn, G, g, RG, rg, K, k
    { "CS", PDFPageContentProcessor::Operator::ColorSetStrokingColorSpace },
    { "cs", PDFPageContentProcessor::Operator::ColorSetFillingColorSpace },
    { "SC", PDFPageContentProcessor::Operator::ColorSetStrokingColor },
    { "SCN", PDFPageContentProcessor::Operator::ColorSetStrokingColorN },
    { "sc", PDFPageContentProcessor::Operator::ColorSetFillingColor },
    { "scn", PDFPageContentProcessor::Operator::ColorSetFillingColorN },
    { "G", PDFPageContentProcessor::Operator::ColorSetDeviceGrayStroking },
    { "g", PDFPageContentProcessor::Operator::ColorSetDeviceGrayFilling },
    { "RG", PDFPageContentProcessor::Operator::ColorSetDeviceRGBStroking },
    { "rg", PDFPageContentProcessor::Operator::ColorSetDeviceRGBFilling },
    { "K", PDFPageContentProcessor::Operator::ColorSetDeviceCMYKStroking },
    { "k", PDFPageContentProcessor::Operator::ColorSetDeviceCMYKFilling },

    // Shading pattern:            sh
    { "sh", PDFPageContentProcessor::Operator::ShadingPaintShape },

    // Inline images:              BI, ID, EI
    { "BI", PDFPageContentProcessor::Operator::InlineImageBegin },
    { "ID", PDFPageContentProcessor::Operator::InlineImageData },
    { "EI", PDFPageContentProcessor::Operator::InlineImageEnd },

    // XObject:                    Do
    { "Do", PDFPageContentProcessor::Operator::PaintXObject },

    // Marked content:             MP, DP, BMC, BDC, EMC
    { "MP", PDFPageContentProcessor::Operator::MarkedContentPoint },
    { "DP", PDFPageContentProcessor::Operator::MarkedContentPointWithProperties },
    { "BMC", PDFPageContentProcessor::Operator::MarkedContentBegin },
    { "BDC", PDFPageContentProcessor::Operator::MarkedContentBeginWithProperties },
    { "EMC", PDFPageContentProcessor::Operator::MarkedContentEnd },

    // Compatibility:              BX, EX
    { "BX", PDFPageContentProcessor::Operator::CompatibilityBegin },
    { "EX", PDFPageContentProcessor::Operator::CompatibilityEnd }
};

void PDFPageContentProcessor::initDictionaries(const PDFObject& resourcesObject)
{
    const PDFObject& resources = m_document->getObject(resourcesObject);
    auto getDictionary = [this, &resources](const char* resourceName) -> const pdf::PDFDictionary*
    {
        if (resources.isDictionary() && resources.getDictionary()->hasKey(resourceName))
        {
            const PDFObject& resourceDictionary = m_document->getObject(resources.getDictionary()->get(resourceName));
            if (resourceDictionary.isDictionary())
            {
                return resourceDictionary.getDictionary();
            }
        }

        return nullptr;
    };

    m_colorSpaceDictionary = getDictionary(COLOR_SPACE_DICTIONARY);
    if (m_colorSpaceDictionary && !m_colorSpaceCache.count(m_colorSpaceDictionary))
    {
        m_colorSpaceCache[m_colorSpaceDictionary].dictionaryObject = m_document->getObject(resources.getDictionary()->get(COLOR_SPACE_DICTIONARY));
    }

    m_fontDictionary = getDictionary("Font");
    m_xobjectDictionary = getDictionary("XObject");
    m_extendedGraphicStateDictionary = getDictionary(PDF_RESOURCE_EXTGSTATE);
    m_propertiesDictionary = getDictionary("Properties");
    m_shadingDictionary = getDictionary("Shading");
    m_patternDictionary = getDictionary("Pattern");
    m_procedureSets = NoProcSet;

    if (resources.isDictionary() && resources.getDictionary()->hasKey("ProcSet"))
    {
        PDFDocumentDataLoaderDecorator loader(m_document);
        std::vector<QByteArray> procedureSetNames = loader.readNameArrayFromDictionary(resources.getDictionary(), "ProcSet");

        ProcedureSets newProcSet = EmptyProcSet;
        for (const QByteArray& procedureSetName : procedureSetNames)
        {
           if (procedureSetName == "PDF")
           {
               newProcSet.setFlag(PDF);
           }
           else if (procedureSetName == "Text")
           {
               newProcSet.setFlag(Text);
           }
           else if (procedureSetName == "ImageB")
           {
               newProcSet.setFlag(ImageB);
           }
           else if (procedureSetName == "ImageC")
           {
               newProcSet.setFlag(ImageC);
           }
           else if (procedureSetName == "ImageI")
           {
               newProcSet.setFlag(ImageI);
           }
        }

        if (newProcSet)
        {
            m_procedureSets = newProcSet;
        }
    }
}

PDFColorSpacePointer PDFPageContentProcessor::getColorSpaceByName(const QByteArray& name)
{
    if (const std::optional<DeviceColorSpace> deviceColorSpace = findDeviceColorSpace(PDFObject::createName(name)))
    {
        return getDeviceColorSpace(*deviceColorSpace);
    }

    std::map<QByteArray, PDFColorSpacePointer>& colorSpaces = m_colorSpaceCache[m_colorSpaceDictionary].colorSpaces;

    auto it = colorSpaces.find(name);
    if (it != colorSpaces.end())
    {
        return it->second;
    }

    // The colors of an uncolored pattern are given in its underlying color space as in any other one (8.7.3.3). It is not stored, because
    // the device color spaces are created again by the next processing.
    if (const std::optional<DeviceColorSpace> deviceColorSpace = findUnderlyingDeviceColorSpace(PDFObject::createName(name)))
    {
        return PDFColorSpacePointer(new PDFPatternColorSpace(std::make_shared<PDFInvalidPattern>(), PDFColorSpacePointer(getDeviceColorSpace(*deviceColorSpace)), PDFColor()));
    }

    // Color spaces are immutable, so the same instance can be used repeatedly.
    // If the color space cannot be created, exception is thrown and nothing is cached.
    PDFColorSpacePointer colorSpace = PDFAbstractColorSpace::createColorSpace(m_colorSpaceDictionary, m_document, m_iccProfileCache, PDFObject::createName(name));
    if (colorSpace)
    {
        colorSpaces[name] = colorSpace;
    }

    return colorSpace;
}

const PDFColorSpacePointer& PDFPageContentProcessor::getDeviceColorSpace(DeviceColorSpace deviceColorSpace)
{
    // Forms and glyphs are entered many times, mostly with the same dictionary or with one without default color spaces, so the spaces are
    // looked up only when the content uses them
    if (!m_currentDeviceColorSpaces || m_currentDeviceColorSpaceDictionary != m_colorSpaceDictionary)
    {
        m_currentDeviceColorSpaces = &m_colorSpaceCache[m_colorSpaceDictionary].deviceColorSpaces;
        m_currentDeviceColorSpaceDictionary = m_colorSpaceDictionary;
    }

    PDFColorSpacePointer& colorSpace = (*m_currentDeviceColorSpaces)[size_t(deviceColorSpace)];
    if (!colorSpace)
    {
        colorSpace = createDeviceColorSpace(deviceColorSpace);
    }
    return colorSpace;
}

PDFColorSpacePointer PDFPageContentProcessor::createDeviceColorSpace(DeviceColorSpace deviceColorSpace)
{
    static constexpr const char* DEFAULT_COLOR_SPACE_NAMES[DEVICE_COLOR_SPACE_COUNT] = { COLOR_SPACE_NAME_DEFAULT_GRAY, COLOR_SPACE_NAME_DEFAULT_RGB, COLOR_SPACE_NAME_DEFAULT_CMYK };

    const size_t index = size_t(deviceColorSpace);
    const PDFColorSpacePointer& originalColorSpace = m_deviceColorSpaces[index];
    if (!m_colorSpaceDictionary || !m_colorSpaceDictionary->hasKey(DEFAULT_COLOR_SPACE_NAMES[index]))
    {
        // The same object for all contents, so the same colors of two contents are equal
        return originalColorSpace;
    }

    try
    {
        PDFColorSpacePointer colorSpace = PDFAbstractColorSpace::createDeviceColorSpaceByName(m_colorSpaceDictionary, m_document, m_iccProfileCache, PDFPageContentProcessorHelper::DEVICE_COLOR_SPACE_NAMES[index]);
        if (colorSpace->getColorComponentCount() == originalColorSpace->getColorComponentCount())
        {
            if (deviceColorSpace == DeviceColorSpace::CMYK)
            {
                m_defaultCmykColorSpaces.push_back(colorSpace.data());
            }
            return colorSpace;
        }
        reportRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color component count. Provided %1, required %2.").arg(colorSpace->getColorComponentCount()).arg(originalColorSpace->getColorComponentCount()));
    }
    catch (const PDFException& exception)
    {
        reportRenderError(RenderErrorType::Error, exception.getMessage());
    }
    return originalColorSpace;
}

bool PDFPageContentProcessor::isDefaultCmykColorSpace(const PDFAbstractColorSpace* colorSpace) const
{
    return std::find(m_defaultCmykColorSpaces.cbegin(), m_defaultCmykColorSpaces.cend(), colorSpace) != m_defaultCmykColorSpaces.cend();
}

std::optional<PDFPageContentProcessor::DeviceColorSpace> PDFPageContentProcessor::getDeviceColorSpaceByName(const QByteArray& name)
{
    for (const DeviceColorSpace deviceColorSpace : { DeviceColorSpace::Gray, DeviceColorSpace::RGB, DeviceColorSpace::CMYK })
    {
        if (name == PDFPageContentProcessorHelper::DEVICE_COLOR_SPACE_NAMES[size_t(deviceColorSpace)])
        {
            return deviceColorSpace;
        }
    }
    return std::nullopt;
}

PDFObject PDFPageContentProcessor::findColorSpaceObject(PDFObject object) const
{
    // The names in the resources can refer to each other, also in a cycle
    for (int i = 0; i < COLOR_SPACE_MAX_LEVEL_OF_RECURSION; ++i)
    {
        if (object.isArray() && object.getArray()->getCount() > 0)
        {
            // An array with parameters is a color space of its own, those of a device color space are ignored
            const PDFObject& family = m_document->getObject(object.getArray()->getItem(0));
            if (!family.isName() || (object.getArray()->getCount() > 1 && !getDeviceColorSpaceByName(family.getString())))
            {
                return object;
            }
            object = PDFObject(family);
        }
        if (!object.isName())
        {
            return object;
        }

        const QByteArray name = object.getString();
        if (name == COLOR_SPACE_NAME_PATTERN || getDeviceColorSpaceByName(name) || !m_colorSpaceDictionary || !m_colorSpaceDictionary->hasKey(name))
        {
            return object;
        }
        object = m_document->getObject(m_colorSpaceDictionary->get(name));
    }
    return PDFObject();
}

std::optional<PDFPageContentProcessor::DeviceColorSpace> PDFPageContentProcessor::findDeviceColorSpace(const PDFObject& object) const
{
    const PDFObject colorSpaceObject = findColorSpaceObject(object);
    return colorSpaceObject.isName() ? getDeviceColorSpaceByName(colorSpaceObject.getString()) : std::nullopt;
}

std::optional<PDFPageContentProcessor::DeviceColorSpace> PDFPageContentProcessor::findUnderlyingDeviceColorSpace(const PDFObject& object) const
{
    const PDFObject colorSpaceObject = findColorSpaceObject(object);
    if (!colorSpaceObject.isArray() || colorSpaceObject.getArray()->getCount() != 2)
    {
        return std::nullopt;
    }
    const PDFObject& family = m_document->getObject(colorSpaceObject.getArray()->getItem(0));
    const bool isPattern = family.isName() && family.getString() == COLOR_SPACE_NAME_PATTERN;
    return isPattern ? findDeviceColorSpace(m_document->getObject(colorSpaceObject.getArray()->getItem(1))) : std::nullopt;
}

std::pair<QColor, PDFColor> PDFPageContentProcessor::getInitialColor(const PDFAbstractColorSpace* colorSpace, const QByteArray& name)
{
    const RenderingIntent renderingIntent = m_graphicState.getRenderingIntent();
    if (const std::optional<DeviceColorSpace> deviceColorSpace = findDeviceColorSpace(PDFObject::createName(name)))
    {
        // ISO 32000-2, 8.6.4, 8.6.5.6: the initial color of a device color space (black) is passed unchanged to its default color space,
        // which can have another initial color
        const PDFColor color = m_deviceColorSpaces[size_t(*deviceColorSpace)]->getDefaultColorOriginal();
        return { colorSpace->getColor(color, m_CMS, renderingIntent, this), color };
    }
    return { colorSpace->getDefaultColor(m_CMS, renderingIntent, this), colorSpace->getDefaultColorOriginal() };
}

void PDFPageContentProcessor::setInitialColors()
{
    const PDFColorSpacePointer& colorSpace = getDeviceColorSpace(DeviceColorSpace::Gray);
    const auto [color, originalColor] = getInitialColor(colorSpace.data(), COLOR_SPACE_NAME_DEVICE_GRAY);
    m_graphicState.setStrokeColorSpace(colorSpace);
    m_graphicState.setStrokeColor(color, originalColor);
    m_graphicState.setFillColorSpace(colorSpace);
    m_graphicState.setFillColor(color, originalColor);
}

PDFPageContentProcessor::PDFPageContentProcessor(const PDFPage* page,
                                                 const PDFDocument* document,
                                                 const PDFFontCache* fontCache,
                                                 const PDFICCProfileCache* iccProfileCache,
                                                 const PDFCMS* CMS,
                                                 const PDFOptionalContentActivity* optionalContentActivity,
                                                 QTransform pagePointToDevicePointMatrix,
                                                 const PDFMeshQualitySettings& meshQualitySettings) :
    m_page(page),
    m_document(document),
    m_fontCache(fontCache),
    m_iccProfileCache(iccProfileCache),
    m_CMS(CMS),
    m_optionalContentActivity(optionalContentActivity),
    m_operationControl(nullptr),
    m_colorSpaceDictionary(nullptr),
    m_fontDictionary(nullptr),
    m_xobjectDictionary(nullptr),
    m_extendedGraphicStateDictionary(nullptr),
    m_propertiesDictionary(nullptr),
    m_shadingDictionary(nullptr),
    m_patternDictionary(nullptr),
    m_procedureSets(NoProcSet),
    m_textBeginEndState(0),
    m_compatibilityBeginEndState(0),
    m_drawingUncoloredTilingPatternState(0),
    m_isType3GlyphUncolored(false),
    m_patternBaseMatrix(pagePointToDevicePointMatrix),
    m_pagePointToDevicePointMatrix(pagePointToDevicePointMatrix),
    m_meshQualitySettings(meshQualitySettings),
    m_structuralParentKey(0)
{
    Q_ASSERT(page);
    Q_ASSERT(document);

    m_structuralParentKey = page->getStructureParentKey();
    m_deviceColorSpaces = { PDFColorSpacePointer(new PDFDeviceGrayColorSpace), PDFColorSpacePointer(new PDFDeviceRGBColorSpace), PDFColorSpacePointer(new PDFDeviceCMYKColorSpace) };

    QPainterPath pageRectPath;
    pageRectPath.addRect(m_page->getMediaBox());
    m_pageBoundingRectDeviceSpace = pagePointToDevicePointMatrix.map(pageRectPath).boundingRect();

    initDictionaries(m_page->getResources());

    // The fallback of the content without resources of its own (NOTES.txt 7.8.3)
    m_pageResourceDictionaries.colorSpaceDictionary = m_colorSpaceDictionary;
    m_pageResourceDictionaries.fontDictionary = m_fontDictionary;
    m_pageResourceDictionaries.xobjectDictionary = m_xobjectDictionary;
    m_pageResourceDictionaries.extendedGraphicStateDictionary = m_extendedGraphicStateDictionary;
    m_pageResourceDictionaries.propertiesDictionary = m_propertiesDictionary;
    m_pageResourceDictionaries.shadingDictionary = m_shadingDictionary;
    m_pageResourceDictionaries.patternDictionary = m_patternDictionary;
}

void PDFPageContentProcessor::initInheritedDictionaries()
{
    // ISO 32000-2, 7.8.3 says: "All resources that are referenced from those forms and fonts shall
    // be inherited from the resource dictionary of the page on which they are used" (also Table
    // 93, Table 110 and 9.6.4 d). This library, as PDFium, pdf.js and MuPDF, looks a name up in
    // the dictionaries in effect first - those of the content, which draws this one - and only a
    // name they do not define in the page (NOTES.txt 7.8.3, the owner's decision of 2026-11-27).
    // The two differ only for a content without resources nested in a content with resources of
    // its own, when both define a name. Drawn by the page, the dictionaries in effect are those
    // of the page: nothing changes. A pattern and an annotation appearance shall have /Resources;
    // one without them is read by the same rule. The procedure sets stay those in effect.
    m_colorSpaceDictionary = getInheritedDictionary(m_pageResourceDictionaries.colorSpaceDictionary, m_colorSpaceDictionary);
    m_fontDictionary = getInheritedDictionary(m_pageResourceDictionaries.fontDictionary, m_fontDictionary);
    m_xobjectDictionary = getInheritedDictionary(m_pageResourceDictionaries.xobjectDictionary, m_xobjectDictionary);
    m_extendedGraphicStateDictionary = getInheritedDictionary(m_pageResourceDictionaries.extendedGraphicStateDictionary, m_extendedGraphicStateDictionary);
    m_propertiesDictionary = getInheritedDictionary(m_pageResourceDictionaries.propertiesDictionary, m_propertiesDictionary);
    m_shadingDictionary = getInheritedDictionary(m_pageResourceDictionaries.shadingDictionary, m_shadingDictionary);
    m_patternDictionary = getInheritedDictionary(m_pageResourceDictionaries.patternDictionary, m_patternDictionary);
}

const PDFDictionary* PDFPageContentProcessor::getInheritedDictionary(const PDFDictionary* pageDictionary, const PDFDictionary* callerDictionary)
{
    if (!callerDictionary)
    {
        // The caller has no dictionary of the category: every name from the page
        return pageDictionary;
    }

    if (!pageDictionary || callerDictionary == pageDictionary)
    {
        return callerDictionary;
    }

    const auto key = std::make_pair(pageDictionary, callerDictionary);
    auto it = m_inheritedDictionaries.find(key);
    if (it != m_inheritedDictionaries.cend())
    {
        return it->second.getDictionary();
    }

    // A document of many forms without resources, each drawn by another dictionary of a large
    // page, would make a copy of the page for each of them: above the budget the names of the
    // page are no longer looked up (the caller alone, as before 2026-11-27)
    const size_t entryCount = pageDictionary->getCount() + callerDictionary->getCount();
    if (entryCount > MAXIMUM_INHERITED_DICTIONARY_ENTRIES - qMin(m_inheritedDictionaryEntryCount, MAXIMUM_INHERITED_DICTIONARY_ENTRIES))
    {
        return callerDictionary;
    }
    m_inheritedDictionaryEntryCount += entryCount;

    // The entries of the caller (PDFDictionary::get finds the first of a key written twice), then
    // those of the page under the names the caller does not define. An entry with the null value
    // defines nothing (ISO 32000-2, 7.3.7): it is not taken, so the page gives the name.
    std::set<QByteArray> callerNames;
    PDFDictionaryBuilder merged;
    for (size_t i = 0; i < callerDictionary->getCount(); ++i)
    {
        if (!callerDictionary->getValue(i).isNull())
        {
            callerNames.insert(callerDictionary->getKey(i).getString());
            merged.addEntry(callerDictionary->getKey(i), callerDictionary->getValue(i));
        }
    }
    for (size_t i = 0; i < pageDictionary->getCount(); ++i)
    {
        if (!callerNames.count(pageDictionary->getKey(i).getString()))
        {
            merged.addEntry(pageDictionary->getKey(i), pageDictionary->getValue(i));
        }
    }

    it = m_inheritedDictionaries.emplace(key, PDFObject::createDictionary(std::move(merged))).first;
    return it->second.getDictionary();
}

PDFPageContentProcessor::~PDFPageContentProcessor() = default;

void PDFPageContentProcessor::initializeProcessor()
{
    // Clear the old errors
    m_errorList.clear();

    // The device color spaces are created again, so their errors are reported also by the next processing. Those of the page are created
    // at once: the errors of its resources are reported, whether the content uses them or not.
    for (auto& item : m_colorSpaceCache)
    {
        item.second.deviceColorSpaces = DeviceColorSpaces();
    }
    m_defaultCmykColorSpaces.clear();
    for (const DeviceColorSpace deviceColorSpace : { DeviceColorSpace::Gray, DeviceColorSpace::RGB, DeviceColorSpace::CMYK })
    {
        getDeviceColorSpace(deviceColorSpace);
    }

    setInitialColors();
    m_graphicState.setStateFlags(PDFPageContentProcessorState::StateAll);
    updateGraphicState();
}

QList<PDFRenderError> PDFPageContentProcessor::processContents()
{
    const PDFObject& contents = m_page->getContents();

    // Initialize stream processor
    initializeProcessor();

    // The inline images of the page are counted over all streams of /Contents (R4-8)
    m_contentStreamOwner = m_page->getPageReference();
    m_inlineImageCounter = 0;

    // The streams of /Contents are one content: an operation can begin in one stream and end
    // in the next one (7.8.2), the streams are numbered by their index in the array
    m_contentStack.clear();
    m_contentStack.emplace_back();
    m_pageContentContext = ContentContext();
    m_currentPath = CurrentPath();
    m_contentInitialState = m_graphicState;

    if (contents.isArray())
    {
        const PDFArray* array = contents.getArray();
        const size_t count = array->getCount();

        for (size_t i = 0; i < count; ++i)
        {
            if (isProcessingCanceled())
            {
                // Break, if processing is being canceled
                break;
            }

            const PDFObject& streamObject = m_document->getObject(array->getItem(i));
            if (streamObject.isStream())
            {
                processContentStream(streamObject.getStream());
            }
            else
            {
                // The item keeps its index among the streams of the content
                addContentStream(QByteArray(), false);
                m_errorList.append(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid page contents.")));
            }
        }
    }
    else if (contents.isStream())
    {
        processContentStream(contents.getStream());
    }
    else if (!contents.isNull())
    {
        // A page without /Contents is an empty page (ISO 32000-2, 7.7.3.3, Table 31: "If this entry is absent,
        // the page shall be empty."); a null value is an absent entry (7.3.9), also the one a reference to an
        // undefined object stands for (7.3.10). Anything else is no content.
        m_errorList.append(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid page contents.")));
    }

    if (!m_stack.empty())
    {
        // Stack is not empty. There was more saves than restores. This is error.
        m_errorList.append(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Graphic state stack was saved more times, than was restored.")));

        while (!m_stack.empty())
        {
            operatorRestoreGraphicState();
        }
    }

    finishMarkedContent();

    // The streams of the page and the range of its last operation stay readable
    if (!m_contentStack.empty())
    {
        m_pageContentContext = std::move(m_contentStack.front());
        m_contentStack.clear();
    }

    return m_errorList;
}

void PDFPageContentProcessor::reportRenderError(RenderErrorType type, QString message)
{
    m_errorList.append(PDFRenderError(type, qMove(message)));
}

void PDFPageContentProcessor::performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule)
{
    Q_UNUSED(path);
    Q_UNUSED(stroke);
    Q_UNUSED(fill);
    Q_UNUSED(text);
    Q_UNUSED(fillRule);
}

bool PDFPageContentProcessor::performPathPaintingUsingShading(const QPainterPath& path, bool stroke, bool fill, const PDFShadingPattern* shadingPattern)
{
    Q_UNUSED(path);
    Q_UNUSED(stroke);
    Q_UNUSED(fill);
    Q_UNUSED(shadingPattern);

    return false;
}

void PDFPageContentProcessor::performFinishPathPainting()
{

}

bool PDFPageContentProcessor::performGlyphPainting(const PDFGlyphOutline& outline, const QTransform& matrix, bool fill, bool stroke, bool clip)
{
    Q_UNUSED(outline);
    Q_UNUSED(matrix);
    Q_UNUSED(fill);
    Q_UNUSED(stroke);
    Q_UNUSED(clip);

    return false;
}

bool PDFPageContentProcessor::performShadingPainting(const std::shared_ptr<PDFPattern>& pattern, PDFObjectReference reference)
{
    Q_UNUSED(pattern);
    Q_UNUSED(reference);

    return false;
}

void PDFPageContentProcessor::performBeginFillAndStroke(bool text)
{
    Q_UNUSED(text);
}

void PDFPageContentProcessor::performEndFillAndStroke(bool text)
{
    Q_UNUSED(text);
}

void PDFPageContentProcessor::performBeginTilingPattern(const PDFTilingPatternPainting& painting)
{
    Q_UNUSED(painting);
}

void PDFPageContentProcessor::performEndTilingPattern(const PDFTilingPatternPainting& painting)
{
    Q_UNUSED(painting);
}

void PDFPageContentProcessor::performClipping(const QPainterPath& path, Qt::FillRule fillRule)
{
    Q_UNUSED(path);
    Q_UNUSED(fillRule);
}

void PDFPageContentProcessor::performClipEverything()
{
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    performClipping(path, path.fillRule());
}

bool PDFPageContentProcessor::performPatternStencilMaskPainting(const QImage& mask)
{
    Q_UNUSED(mask);
    return false;
}

void PDFPageContentProcessor::performTextClipping(const QPainterPath& path, Qt::FillRule fillRule)
{
    performClipping(path, fillRule);
}

bool PDFPageContentProcessor::performOriginalImagePainting(const PDFImage& image, const PDFStream* stream, PDFObjectReference reference)
{
    Q_UNUSED(image);
    Q_UNUSED(stream);
    Q_UNUSED(reference);
    return false;
}

bool PDFPageContentProcessor::isOriginalImageRequired(const PDFStream* stream, PDFObjectReference reference)
{
    Q_UNUSED(stream);
    Q_UNUSED(reference);
    return !isContentSuppressed();
}

void PDFPageContentProcessor::performImagePainting(const QImage& image)
{
    Q_UNUSED(image);
}

void PDFPageContentProcessor::performMeshPainting(const PDFMesh& mesh)
{
    Q_UNUSED(mesh);
}

void PDFPageContentProcessor::performUpdateGraphicsState(const PDFPageContentProcessorState& state)
{
    if (state.getStateFlags().testFlag(PDFPageContentProcessorState::StateTextFont) ||
        state.getStateFlags().testFlag(PDFPageContentProcessorState::StateTextFontSize))
    {
        m_realizedFont.dirty();
    }
}

void PDFPageContentProcessor::performSaveGraphicState(ProcessOrder order)
{
    Q_UNUSED(order);
}

void PDFPageContentProcessor::performRestoreGraphicState(ProcessOrder order)
{
    Q_UNUSED(order);
}

void PDFPageContentProcessor::performMarkedContentPoint(const QByteArray& tag, const PDFObject& properties)
{
    Q_UNUSED(tag);
    Q_UNUSED(properties);
}

void PDFPageContentProcessor::performMarkedContentBegin(const QByteArray& tag, const PDFObject& properties)
{
    Q_UNUSED(tag);
    Q_UNUSED(properties);
}

void PDFPageContentProcessor::performMarkedContentEnd()
{

}

void PDFPageContentProcessor::performSetCharWidth(PDFReal wx, PDFReal wy)
{
    Q_UNUSED(wx);
    Q_UNUSED(wy);
}

void PDFPageContentProcessor::performSetCacheDevice(PDFReal wx, PDFReal wy, PDFReal llx, PDFReal lly, PDFReal urx, PDFReal ury)
{
    Q_UNUSED(wx);
    Q_UNUSED(wy);
    Q_UNUSED(llx);
    Q_UNUSED(lly);
    Q_UNUSED(urx);
    Q_UNUSED(ury);
}

void PDFPageContentProcessor::performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup)
{
    Q_UNUSED(order);
    Q_UNUSED(transparencyGroup);
}

void PDFPageContentProcessor::performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup)
{
    Q_UNUSED(order);
    Q_UNUSED(transparencyGroup);
}

void PDFPageContentProcessor::performOutputCharacter(const PDFTextCharacterInfo& info)
{
    Q_UNUSED(info);
}

void PDFPageContentProcessor::performTextBegin(ProcessOrder order)
{
    Q_UNUSED(order);
}

void PDFPageContentProcessor::performTextEnd(ProcessOrder order)
{
    Q_UNUSED(order);
}

void PDFPageContentProcessor::performProcessTextSequence(const TextSequence& textSequence, ProcessOrder order)
{
    Q_UNUSED(textSequence);
    Q_UNUSED(order);
}

bool PDFPageContentProcessor::isContentKindSuppressed(ContentKind kind) const
{
    Q_UNUSED(kind);
    return false;
}

bool PDFPageContentProcessor::isTilingPatternProcessingAllowed(PDFInteger tileCount) const
{
    Q_UNUSED(tileCount);
    return true;
}

void PDFPageContentProcessor::setGraphicsState(const PDFPageContentProcessorState& state)
{
    m_graphicState = state;
    updateGraphicState();
}

bool PDFPageContentProcessor::isNoneColorSpace(const PDFAbstractColorSpace* colorSpace)
{
    if (!colorSpace)
    {
        return false;
    }

    switch (colorSpace->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::Separation:
            return static_cast<const PDFSeparationColorSpace*>(colorSpace)->isNone();

        case PDFAbstractColorSpace::ColorSpace::DeviceN:
            return static_cast<const PDFDeviceNColorSpace*>(colorSpace)->isNone();

        case PDFAbstractColorSpace::ColorSpace::Indexed:
            return isNoneColorSpace(static_cast<const PDFIndexedColorSpace*>(colorSpace)->getBaseColorSpace().data());

        default:
            return false;
    }
}

bool PDFPageContentProcessor::isContentSuppressed() const
{
    return m_graphicState.isTransformationMatrixSingular() || std::any_of(m_markedContentStack.cbegin(), m_markedContentStack.cend(), [](const MarkedContentState& state) { return state.contentSuppressed; });
}

bool PDFPageContentProcessor::isTransparencyGroup(const PDFObject& object) const
{
    const PDFDictionary* transparencyDictionary = m_document->getDictionaryFromObject(object);
    if (!transparencyDictionary)
    {
        return false;
    }

    const PDFObject& subtypeObject = m_document->getObject(transparencyDictionary->get("S"));
    return subtypeObject.isNull() || (subtypeObject.isName() && subtypeObject.getString() == "Transparency");
}

const PDFDictionary* PDFPageContentProcessor::getColorSpaceDictionary(const PDFObject& resources)
{
    if (resources.isNull())
    {
        return getInheritedDictionary(m_pageResourceDictionaries.colorSpaceDictionary, m_colorSpaceDictionary);
    }

    const PDFDictionary* resourceDictionary = m_document->getDictionaryFromObject(resources);
    return resourceDictionary ? m_document->getDictionaryFromObject(resourceDictionary->get(COLOR_SPACE_DICTIONARY)) : nullptr;
}

PDFPageContentProcessor::PDFTransparencyGroup PDFPageContentProcessor::parseTransparencyGroup(const PDFObject& object, const PDFDictionary* colorSpaceDictionary)
{
    PDFTransparencyGroup group;

    if (const PDFDictionary* transparencyDictionary = m_document->getDictionaryFromObject(object))
    {
        const PDFObject& colorSpaceObject = m_document->getObject(transparencyDictionary->get("CS"));
        if (!colorSpaceObject.isNull())
        {
            try
            {
                group.colorSpacePointer = PDFAbstractColorSpace::createColorSpace(colorSpaceDictionary, m_document, m_iccProfileCache, colorSpaceObject);
            }
            catch (const PDFException& exception)
            {
                // The group is painted in the color space of its parent
                reportRenderError(RenderErrorType::Error, exception.getMessage());
            }

            if (group.colorSpacePointer && !group.colorSpacePointer->isBlendColorSpace())
            {
                reportRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Transparency group blending color space is invalid."));
                group.colorSpacePointer = nullptr;
            }
        }

        PDFDocumentDataLoaderDecorator loader(m_document);
        group.isolated = loader.readBooleanFromDictionary(transparencyDictionary, "I", false);
        group.knockout = loader.readBooleanFromDictionary(transparencyDictionary, "K", false);
    }

    return group;
}

void PDFPageContentProcessor::performInterceptInstruction(Operator currentOperator,
                                                          ProcessOrder processOrder,
                                                          const QByteArray& operatorAsText)
{
    Q_UNUSED(currentOperator);
    Q_UNUSED(processOrder);
    Q_UNUSED(operatorAsText);
}

void PDFPageContentProcessor::performOperatorFailed(Operator currentOperator, const PDFRenderError& error)
{
    Q_UNUSED(currentOperator);
    Q_UNUSED(error);
}

void PDFPageContentProcessor::performType3GlyphBegin(const PDFType3Font* font, unsigned int code, const QByteArray& content)
{
    Q_UNUSED(font);
    Q_UNUSED(code);
    Q_UNUSED(content);
}

void PDFPageContentProcessor::performType3GlyphEnd()
{

}

bool PDFPageContentProcessor::isContentStreamDecoded(PDFInteger streamIndex) const
{
    const ContentContext& context = getCurrentContentContext();
    return streamIndex >= 0 && streamIndex < PDFInteger(context.streams.size()) && context.streams[size_t(streamIndex)].decoded;
}

QByteArray PDFPageContentProcessor::getContentStreamData(PDFInteger streamIndex) const
{
    const ContentContext& context = getCurrentContentContext();
    if (streamIndex >= 0 && streamIndex < PDFInteger(context.streams.size()))
    {
        return context.streams[size_t(streamIndex)].data;
    }

    return QByteArray();
}

void PDFPageContentProcessor::addContentStream(const QByteArray& data, bool decoded)
{
    Q_ASSERT(!m_contentStack.empty());

    ContentStream stream;
    stream.data = decoded ? data : QByteArray();
    stream.decoded = decoded;
    m_contentStack.back().streams.push_back(std::move(stream));
}

void PDFPageContentProcessor::finishContentStream()
{
    Q_ASSERT(!m_contentStack.empty());

    ContentContext& context = m_contentStack.back();
    if (!context.streams.empty() && !isContentDataRetained())
    {
        context.streams.back().data = QByteArray();
    }
}

void PDFPageContentProcessor::setOperationRangeEnd(PDFInteger endOffset)
{
    Q_ASSERT(!m_contentStack.empty());

    ContentContext& context = m_contentStack.back();
    Q_ASSERT(!context.streams.empty());

    const PDFInteger currentStream = PDFInteger(context.streams.size()) - 1;
    context.range.beginStream = context.pendingStream;
    context.range.beginOffset = context.pendingOffset;
    context.range.endStream = currentStream;
    context.range.endOffset = endOffset;
    context.inlineImageRange = InlineImageRange();
    context.pendingStream = currentStream;
    context.pendingOffset = endOffset;
}

void PDFPageContentProcessor::reportInlineImageFailed(bool* isIntercepted, const QByteArray& command, const PDFRenderError& error)
{
    if (!*isIntercepted)
    {
        *isIntercepted = true;
        performInterceptInstruction(Operator::InlineImage, ProcessOrder::BeforeOperation, command);
    }

    performOperatorFailed(Operator::InlineImage, error);
}

void PDFPageContentProcessor::processInlineImage(PDFLexicalAnalyzer& parser, const QByteArray& content, const QByteArray& command, PDFInteger inlineImageIndex)
{
    // Strategy: We will try to find position of BI/ID/EI in the stream. If we can determine
    // length of the stream explicitly, then we use explicit length. We also create a PDFObject
    // from the inline image dictionary/image content stream and then process it like XObject.
    PDFInteger operatorBIPosition = parser.pos();

    // The operation ends after BI, until the end of the image is known. The inline image is one
    // instruction for the intercept: it is told before the image is painted (its end is known
    // then), or with its failure. The call after the operation comes also when an exception
    // leaves this function (the caller adds the error to the error list as before).
    setOperationRangeEnd(operatorBIPosition);
    const PDFInteger beginStream = getOperationRange().beginStream;
    const PDFInteger beginOffset = getOperationRange().beginOffset;
    bool isIntercepted = false;
    auto callInterceptInstAtEnd = qScopeGuard([&isIntercepted, &command, this]()
    {
        if (isIntercepted)
        {
            performInterceptInstruction(Operator::InlineImage, ProcessOrder::AfterOperation, command);
        }
    });

    try
    {
        PDFInteger operatorIDPosition = parser.findSubstring("ID", operatorBIPosition);
        PDFInteger operatorEIPosition = parser.findSubstring("EI", operatorIDPosition);

        // According the PDF 1.7 specification, single white space characters is after ID, then the byte
        // immediately after it is interpreted as first byte of image data.
        PDFInteger startDataPosition = operatorIDPosition + 3;

        if (operatorIDPosition == -1 || operatorEIPosition == -1)
        {
            throw PDFException(PDFTranslationContext::tr("Invalid inline image dictionary, ID operator is missing."));
        }

        Q_ASSERT(operatorBIPosition < content.size());
        Q_ASSERT(operatorIDPosition < content.size());
        Q_ASSERT(operatorBIPosition <= operatorIDPosition);

        PDFLexicalAnalyzer inlineImageLexicalAnalyzer(content.constBegin() + operatorBIPosition, content.constBegin() + operatorIDPosition);
        PDFParser inlineImageParser([&inlineImageLexicalAnalyzer]{ return inlineImageLexicalAnalyzer.fetch(); });

        constexpr std::pair<const char*, const char*> replacements[] =
        {
            { "BPC", "BitsPerComponent" },
            { "CS", "ColorSpace" },
            { "D", "Decode" },
            { "DP", "DecodeParms" },
            { "F", "Filter" },
            { "H", "Height" },
            { "IM", "ImageMask" },
            { "I", "Interpolate" },
            { "W", "Width" },
            { "L", "Length" },
            { "G", "DeviceGray" },
            { "RGB", "DeviceRGB" },
            { "CMYK", "DeviceCMYK" }
        };

        PDFDictionaryBuilder inlineImageDictionary;
        PDFDictionaryBuilder* dictionary = &inlineImageDictionary;

        while (inlineImageParser.lookahead().type != PDFLexicalAnalyzer::TokenType::EndOfFile)
        {
            PDFObject nameObject = inlineImageParser.getObject();
            PDFObject valueObject = inlineImageParser.getObject();

            if (!nameObject.isName())
            {
                throw PDFException(PDFTranslationContext::tr("Expected name in the inline image dictionary stream."));
            }

            // Replace the name, if neccessary
            QByteArray name = nameObject.getString();
            for (auto [string, replacement] : replacements)
            {
                if (name == string)
                {
                    name = replacement;
                    break;
                }
            }

            dictionary->addEntry(PDFInplaceOrMemoryString(qMove(name)), qMove(valueObject));
        }

        PDFDocumentDataLoaderDecorator loader(m_document);
        PDFInteger dataLength = 0;

        if (dictionary->hasKey("Length"))
        {
            dataLength = loader.readIntegerFromDictionary(dictionary->getDictionary(), "Length", 0);
        }
        else if (dictionary->hasKey("Filter"))
        {
            dataLength = -1;

            // We will try to use stream filter hint
            QByteArray filterName = loader.readNameFromDictionary(dictionary->getDictionary(), "Filter");
            if (!filterName.isEmpty())
            {
                dataLength = PDFStreamFilterStorage::getStreamDataLength(content, filterName, startDataPosition);
            }

            if (dataLength == -1)
            {
                // We will use EI operator position to determine stream length
                dataLength = operatorEIPosition - startDataPosition;
            }
        }
        else
        {
            // We will calculate stream size from the with/height and bit per component
            const bool isImageMask = loader.readBooleanFromDictionary(dictionary->getDictionary(), "ImageMask", false);
            const PDFInteger width = loader.readIntegerFromDictionary(dictionary->getDictionary(), "Width", 0);
            const PDFInteger height = loader.readIntegerFromDictionary(dictionary->getDictionary(), "Height", 0);
            const PDFInteger bpc = isImageMask ? 1 : loader.readIntegerFromDictionary(dictionary->getDictionary(), "BitsPerComponent", 8);

            if (width <= 0 || height <= 0 || bpc <= 0)
            {
                throw PDFException(PDFTranslationContext::tr("Expected name in the inline image dictionary stream."));
            }

            // Each sample consists of one value per color component, so the size
            // of the image data depends on the color space of the image. Stencil
            // masks have a single component.
            PDFInteger componentCount = 1;
            if (!isImageMask && dictionary->hasKey("ColorSpace"))
            {
                try
                {
                    PDFColorSpacePointer colorSpace = PDFAbstractColorSpace::createColorSpace(m_colorSpaceDictionary, m_document, m_iccProfileCache, m_document->getObject(dictionary->get("ColorSpace")));
                    if (colorSpace)
                    {
                        componentCount = qMax<PDFInteger>(1, PDFInteger(colorSpace->getColorComponentCount()));
                    }
                }
                catch (const std::exception&)
                {
                    // Color space is invalid, we will use a single component
                    // and the image itself will report the error later.
                }
            }

            const PDFInteger stride = (width * componentCount * bpc + 7) / 8;
            dataLength = stride * height;
        }

        // We will once more find the "EI" operator, due to recomputed dataLength.
        operatorEIPosition = parser.findSubstring("EI", startDataPosition + dataLength);
        if (operatorEIPosition == -1)
        {
            throw PDFException(PDFTranslationContext::tr("Invalid inline image stream."));
        }

        // We must seek after EI operator. Then we will paint the image. Because painting of image can throw exception,
        // then we will paint the image AFTER we seek the position.
        parser.seek(operatorEIPosition + 2);

        QByteArray buffer = content.mid(startDataPosition, dataLength);
        PDFStream imageStream(std::move(*dictionary), std::move(buffer));

        // The whole image is known: the operation ends after EI and begins, where it began
        setOperationRangeEnd(operatorEIPosition + 2);
        ContentContext& context = m_contentStack.back();
        context.range.beginStream = beginStream;
        context.range.beginOffset = beginOffset;
        context.inlineImageRange.dictionaryOffset = operatorBIPosition;
        context.inlineImageRange.dataOperatorOffset = operatorIDPosition;
        context.inlineImageRange.dataOffset = startDataPosition;
        context.inlineImageRange.dataLength = dataLength;
        context.inlineImageRange.endOperatorOffset = operatorEIPosition;

        isIntercepted = true;
        performInterceptInstruction(Operator::InlineImage, ProcessOrder::BeforeOperation, command);

        PDFTemporaryValueChange positionGuard(&m_inlineImagePosition, InlineImagePosition{ m_contentStreamOwner, inlineImageIndex });
        paintXObjectImage(&imageStream, PDFObjectReference());
    }
    catch (const PDFException& exception)
    {
        reportInlineImageFailed(&isIntercepted, command, PDFRenderError(RenderErrorType::Error, exception.getMessage()));
        throw;
    }
    catch (const PDFRendererException& exception)
    {
        reportInlineImageFailed(&isIntercepted, command, exception.getError());
        throw;
    }
}

void PDFPageContentProcessor::processContent(const QByteArray& content)
{
    PDFContentContextGuard contextGuard(this, content);
    processContentData(content);
}

void PDFPageContentProcessor::processContentData(const QByteArray& content)
{
    PDFLexicalAnalyzer parser(content.constBegin(), content.constEnd());

    while (!parser.isAtEnd() && !isProcessingCanceled())
    {
        bool tokenFetched = false;
        PDFInteger oldParserPosition = parser.pos();

        try
        {
            PDFLexicalAnalyzer::Token token = parser.fetch();
            tokenFetched = true;

            switch (token.type)
            {
                case PDFLexicalAnalyzer::TokenType::Command:
                {
                    QByteArray command = token.data.toByteArray();

                    if (command == "BI")
                    {
                        // Every BI counts, also one, which cannot be read: the positions of the
                        // other inline images of the content do not depend on it (R4-8)
                        const PDFInteger inlineImageIndex = m_inlineImageCounter++;

                        processInlineImage(parser, content, command, inlineImageIndex);
                    }
                    else
                    {
                        // Process the command, then clear the operand stack. The operation ends
                        // after its operator, the next one begins there.
                        setOperationRangeEnd(parser.pos());
                        processCommand(command);
                    }

                    m_operands.clear();
                    break;
                }

                case PDFLexicalAnalyzer::TokenType::EndOfFile:
                {
                    // Do nothing, just break, we are at the end
                    break;
                }

                default:
                {
                    // Push the operand onto the operand stack
                    m_operands.push_back(std::move(token));
                    break;
                }
            }
        }
        catch (const PDFException& exception)
        {
            if (!tokenFetched)
            {
                // The token can't be read. Operands read before this token are kept and the
                // token is replaced by an operand, which can't be read by any operator (command
                // is never an operand). An operator, which reads it, reports an error and is not
                // executed, other operators (for example 'Q') are executed as usual. The rest
                // of the invalid token is skipped, so it is not read as another operand.
                PDFInteger position = parser.pos();
                while (position < content.size() && PDFLexicalAnalyzer::isRegular(content.at(position)))
                {
                    ++position;
                }

                // If parser position is not advanced, then we must advance
                // it manually, otherwise we get infinite loop.
                if (position == oldParserPosition && position < content.size())
                {
                    ++position;
                }

                parser.seek(position);
                m_operands.push_back(PDFLexicalAnalyzer::Token(PDFLexicalAnalyzer::TokenType::Command, QByteArray()));
            }
            else
            {
                m_operands.clear();
            }

            m_errorList.append(PDFRenderError(RenderErrorType::Error, exception.getMessage()));
        }
        catch (const PDFRendererException &exception)
        {
            m_operands.clear();
            m_errorList.append(exception.getError());
        }
    }
}

void PDFPageContentProcessor::processContentStream(const PDFStream* stream)
{
    // The stream is the next one of the content of the page (processContents), also when it
    // cannot be decoded: the streams keep their indices of the array /Contents
    bool isStreamAdded = false;

    try
    {
        QByteArray content = m_document->getDecodedStream(stream);

        addContentStream(content, true);
        isStreamAdded = true;
        processContentData(content);
    }
    catch (const PDFException& exception)
    {
        if (!isStreamAdded)
        {
            addContentStream(QByteArray(), false);
        }

        m_operands.clear();
        m_errorList.append(PDFRenderError(RenderErrorType::Error, exception.getMessage()));
    }

    finishContentStream();
}

PDFPageContentProcessor::PDFContentContextGuard::PDFContentContextGuard(PDFPageContentProcessor* processor, const QByteArray& content) :
    m_processor(processor)
{
    m_processor->m_contentStack.emplace_back();
    m_processor->addContentStream(content, true);

    // The nested content starts with an empty operand stack and an empty path, those of the outer
    // content are put away
    std::swap(m_outerOperands, m_processor->m_operands);
    std::swap(m_outerCurrentPath, m_processor->m_currentPath);

    m_outerInitialState = m_processor->m_contentInitialState;
    m_processor->m_contentInitialState = m_processor->m_graphicState;
}

PDFPageContentProcessor::PDFContentContextGuard::~PDFContentContextGuard()
{
    m_processor->m_contentInitialState = m_outerInitialState;

    // The operands and the path of the outer content are back, those left by the nested one are dropped
    std::swap(m_outerCurrentPath, m_processor->m_currentPath);
    std::swap(m_outerOperands, m_processor->m_operands);

    Q_ASSERT(!m_processor->m_contentStack.empty());
    m_processor->m_contentStack.pop_back();
}

void PDFPageContentProcessor::CurrentPath::finishSubpath(bool isClosed)
{
    if (isZeroLengthSubpath)
    {
        PDFDeviceGeometry::addZeroLengthSegment(&path);
        isZeroLengthSubpath = false;
    }
    else if (const int lastIndex = path.elementCount() - 1; !isClosed && !isSubpathClosed && lastIndex > 1)
    {
        int firstIndex = lastIndex;
        while (firstIndex > 0 && !path.elementAt(firstIndex).isMoveTo())
        {
            --firstIndex;
        }

        const QPainterPath::Element first = path.elementAt(firstIndex);
        const QPainterPath::Element last = path.elementAt(lastIndex);
        if (firstIndex < lastIndex && first.x == last.x && first.y == last.y)
        {
            openEnds.push_back(lastIndex);
        }
    }
    isSubpathClosed = isClosed;
}

void PDFPageContentProcessor::CurrentPath::separateOpenEnds()
{
    for (const int index : openEnds)
    {
        const QPointF point = path.elementAt(index);
        const QPointF movedPoint = PDFDeviceGeometry::getNearPoint(point);
        path.setElementPositionAt(index, movedPoint.x(), movedPoint.y());
    }
    openEnds.clear();
}

void PDFPageContentProcessor::processForm(const QTransform& matrix,
                                          const QRectF& boundingBox,
                                          const PDFObject& resources,
                                          const PDFObject& transparencyGroup,
                                          const QByteArray& content,
                                          PDFInteger formStructuralParent)
{
    processBoundedForm(matrix, boundingBox == QRectF() ? std::nullopt : std::make_optional(boundingBox), resources, transparencyGroup, content, formStructuralParent);
}

void PDFPageContentProcessor::processBoundedForm(const QTransform& matrix,
                                                 const std::optional<QRectF>& boundingBox,
                                                 const PDFObject& resources,
                                                 const PDFObject& transparencyGroup,
                                                 const QByteArray& content,
                                                 PDFInteger formStructuralParent)
{
    if (isContentKindSuppressed(ContentKind::Forms))
    {
        // Process of forms is suppressed
        return;
    }

    PDFPageContentProcessorStateGuard guard(this);
    PDFTemporaryValueChange structuralParentChangeGuard(&m_structuralParentKey, formStructuralParent);

    std::unique_ptr<PDFTransparencyGroupGuard> guard2;
    if (isTransparencyGroup(transparencyGroup))
    {
        PDFTransparencyGroup group = parseTransparencyGroup(transparencyGroup, getColorSpaceDictionary(resources));
        if (!group.isolated)
        {
            // Table 145, 11.6.6: a non-isolated group inherits the color space of its parent
            group.colorSpacePointer = nullptr;
        }
        guard2.reset(new PDFTransparencyGroupGuard(this, qMove(group)));

        // If we are in transparency group, we must reset transparency settings in the graphic state.
        // Graphic state is then updated in the lines below.
        m_graphicState.setBlendMode(BlendMode::Normal);
        m_graphicState.setAlphaFilling(1.0);
        m_graphicState.setAlphaStroking(1.0);
        m_graphicState.setSoftMask(nullptr);
    }

    QTransform formMatrix = matrix * m_graphicState.getCurrentTransformationMatrix();
    m_graphicState.setCurrentTransformationMatrix(formMatrix);
    updateGraphicState();

    QTransform patternMatrix = formMatrix * m_pagePointToDevicePointMatrix;
    PDFTemporaryValueChange patternMatrixGuard(&m_patternBaseMatrix, patternMatrix);

    // Clipping box is in the form coordinate system. A box of zero size clips everything.
    if (boundingBox)
    {
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        path.addRect(*boundingBox);
        processClipping(path);
    }

    // Initialize the resources, if we have them; else those in effect with the page as the
    // fallback (NOTES.txt 7.8.3)
    if (!resources.isNull())
    {
        initDictionaries(resources);
    }
    else
    {
        initInheritedDictionaries();
    }

    processContent(content);
}

void PDFPageContentProcessor::processPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule)
{
    if (isContentSuppressed() || (text && isContentKindSuppressed(ContentKind::Text)) || (!text && isContentKindSuppressed(ContentKind::Shapes)))
    {
        // Content is suppressed, do not paint anything
        return;
    }

    if ((!stroke && !fill) || path.isEmpty())
    {
        // No operation requested - either path is empty, or neither stroking or filling
        return;
    }

    if (isPatternPaintedByDescendant())
    {
        performPathPainting(path, stroke, fill, text, fillRule);
        performFinishPathPainting();
        return;
    }

    // The coordinates have overflowed in the matrix, the place of the path is not known. No pattern is painted there, and
    // the hook of a plain color gets the path: a painter paints nothing, a collector of shapes has to know about it.
    auto isPathValid = [&, this]() { return PDFDeviceGeometry::getRange(path, getCurrentWorldMatrix()) != PDFDeviceGeometry::Range::Invalid; };

    // The fill and the stroke of one operator are one object (ISO 32000-2, 11.7.4.4)
    const bool isFillAndStroke = fill && stroke;
    if (isFillAndStroke)
    {
        performBeginFillAndStroke(text);
    }
    auto fillAndStrokeGuard = qScopeGuard([this, isFillAndStroke, text]()
    {
        if (isFillAndStroke)
        {
            performEndFillAndStroke(text);
        }
    });

    if (fill)
    {
        if (const PDFPatternColorSpace* patternColorSpace = getGraphicState()->getFillColorSpace()->asPatternColorSpace())
        {
            if (isPathValid())
            {
                processPatternPainting(patternColorSpace, path, false, !text);
            }
            fill = false;
        }
    }

    if (stroke)
    {
        // Jakub Melka: stroking uses the stroking color space, not the filling one
        if (const PDFPatternColorSpace* patternColorSpace = getGraphicState()->getStrokeColorSpace()->asPatternColorSpace())
        {
            // The fill by a plain color is under the stroke
            if (fill)
            {
                performPathPainting(path, false, true, text, fillRule);
                fill = false;
            }

            if (isPathValid())
            {
                processPatternPainting(patternColorSpace, path, true, !isFillAndStroke);
            }
            stroke = false;
        }
    }

    if (stroke || fill)
    {
        performPathPainting(path, stroke, fill, text, fillRule);
    }

    performFinishPathPainting();
}

QTransform PDFPageContentProcessor::getCurrentPatternBaseMatrix(bool stroke) const
{
    const PDFPatternSourcePointer& source = stroke ? m_graphicState.getStrokePatternSource() : m_graphicState.getFillPatternSource();
    return source ? source->baseMatrix : getPatternBaseMatrix();
}

void PDFPageContentProcessor::processPatternPainting(const PDFPatternColorSpace* patternColorSpace, const QPainterPath& path, bool stroke, bool isWidened)
{
    const PDFPattern* pattern = patternColorSpace->getPattern();
    auto createPaintedPath = [&, this]()
    {
        if (stroke)
        {
            return createStrokeOutline(path, isWidened);
        }
        return isWidened ? createPatternGeometry(true).getFillArea(path) : path;
    };

    switch (pattern->getType())
    {
        case PatternType::Tiling:
        {
            if (!isContentKindSuppressed(ContentKind::Tiling))
            {
                // Tiling is enabled
                processTillingPatternPainting(pattern->getTilingPattern(), createPaintedPath(), stroke, patternColorSpace->getUncoloredPatternColorSpace(), patternColorSpace->getUncoloredPatternColor());
            }
            break;
        }

        case PatternType::Shading:
        {
            if (!isContentKindSuppressed(ContentKind::Shading))
            {
                // Shading is enabled
                const QPainterPath paintedPath = createPaintedPath();

                PDFPageContentProcessorGraphicStateSaveRestoreGuard guard(this);
                const PDFShadingPattern* shadingPattern = pattern->getShadingPattern();

                // Apply pattern graphic state
                const PDFObject& patternGraphicState = m_document->getObject(shadingPattern->getPatternGraphicState());
                if (!patternGraphicState.isNull())
                {
                    if (patternGraphicState.isDictionary())
                    {
                        processApplyGraphicState(patternGraphicState.getDictionary());
                    }
                    else
                    {
                        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Shading pattern graphic state is invalid."));
                    }
                }

                // We must create a mesh and then draw pattern
                PDFMeshQualitySettings settings = m_meshQualitySettings;
                settings.deviceSpaceMeshingArea = getPageBoundingRectDeviceSpace();
                settings.userSpaceToDeviceSpaceMatrix = getCurrentPatternBaseMatrix(stroke);
                settings.initResolution();

                if (!performPathPaintingUsingShading(paintedPath, stroke, !stroke, shadingPattern) && !isNoneColorSpace(shadingPattern->getColorSpace()))
                {
                    // Only the part under the path is needed. The area is a bit larger, because the background fills it, and only
                    // the edge of the path is to be smoothed.
                    const PDFReal margin = settings.preferredMeshResolution;
                    const QRectF pathRect = getCurrentWorldMatrix().mapRect(paintedPath.controlPointRect()).adjusted(-margin, -margin, margin, margin);
                    settings.deviceSpaceMeshingArea = settings.deviceSpaceMeshingArea.intersected(pathRect);
                    if (settings.deviceSpaceMeshingArea.isEmpty())
                    {
                        return;
                    }

                    PDFMesh mesh = shadingPattern->createMesh(settings, m_CMS, m_graphicState.getRenderingIntent(), this, m_operationControl);

                    // Now, merge the current path to the mesh clipping path (/BBox of the shading), both are
                    // in the space of the device
                    QPainterPath boundingPath = getCurrentWorldMatrix().map(paintedPath);
                    if (!mesh.getBoundingPath().isEmpty())
                    {
                        boundingPath = PDFPathBoolean::intersect(boundingPath, mesh.getBoundingPath());
                    }

                    // An empty path would mean, that the mesh is not clipped at all
                    if (!boundingPath.isEmpty())
                    {
                        if (stroke)
                        {
                            // The mesh is painted with the opacity for filling, but a stroke has its own one (ISO 32000-2, 11.6.4.4)
                            m_graphicState.setAlphaFilling(m_graphicState.getAlphaStroking());
                        }

                        mesh.setBoundingPath(boundingPath);
                        performMeshPainting(mesh);
                    }
                }
            }
            break;
        }

        default:
        {
            throw PDFException(PDFTranslationContext::tr("Invalid pattern."));
        }
    }
}

PDFDeviceGeometry PDFPageContentProcessor::createPatternGeometry(bool isWidened) const
{
    return PDFDeviceGeometry(getCurrentWorldMatrix(), getPixelSize(), isWidened);
}

QPainterPath PDFPageContentProcessor::createStrokeOutline(const QPainterPath& path, bool isWidened) const
{
    const QPen pen = PDFPainterHelper::createPenFromState(QColor(Qt::black), getGraphicState(), 1.0);
    return createPatternGeometry(isWidened).getStrokeOutline(path, pen, PDFPainterHelper::getPenUnit(getGraphicState()->getLineWidth()));
}

void PDFPageContentProcessor::processClipping(const QPainterPath& path)
{
    const QRectF boundingBox = path.controlPointRect();
    if (m_graphicState.isTransformationMatrixSingular() || path.isEmpty() || PDFDeviceGeometry::getRange(path, getCurrentWorldMatrix()) == PDFDeviceGeometry::Range::Invalid || !(boundingBox.width() > 0.0) || !(boundingBox.height() > 0.0))
    {
        // The path has no area, so nothing is left of the clipping path (ISO 32000-2, 8.5.4). The area of a path with an
        // overflowed coordinate is not known, it hides everything too.
        m_graphicState.setClippingArea(QRectF());
        performClipEverything();
    }
    else
    {
        limitClippingArea(boundingBox);
        performClipping(path, path.fillRule());
    }
}

void PDFPageContentProcessor::limitClippingArea(const QRectF& boundingBox)
{
    const QRectF deviceBox = getCurrentWorldMatrix().mapRect(boundingBox);
    const std::optional<QRectF>& clippingArea = m_graphicState.getClippingArea();
    m_graphicState.setClippingArea(PDFPageContentProcessorHelper::getCommonArea(clippingArea ? *clippingArea : m_pageBoundingRectDeviceSpace, deviceBox));
}

QRectF PDFPageContentProcessor::getVisibleArea() const
{
    const std::optional<QRectF>& clippingArea = m_graphicState.getClippingArea();
    const QRectF area = clippingArea ? *clippingArea : m_pageBoundingRectDeviceSpace;
    if (!(area.width() > 0.0) || !(area.height() > 0.0))
    {
        return QRectF();
    }

    // A pixel at the edge of the clip has the color of its whole area, also of the part outside of the clip
    const PDFReal margin = 2.0 * getPixelSize();
    return area.adjusted(-margin, -margin, margin, margin);
}

void PDFPageContentProcessor::processCurrentPath(bool close, bool stroke, bool fill, Qt::FillRule fillRule)
{
    if (close && m_currentPath.path.elementCount() > 0)
    {
        operatorEndSubpath();
    }
    m_currentPath.finishSubpath(false);
    if (stroke)
    {
        m_currentPath.separateOpenEnds();
    }

    // The current path is gone after the operator, also when the operator fails
    CurrentPath currentPath = std::exchange(m_currentPath, CurrentPath());

    // ISO 32000-2, 8.5.4: W and W* modify the clipping path after the path has been painted. The clip does
    // not depend on the success of the painting.
    auto clip = [this, &currentPath]()
    {
        // The operator W without any path is an error, it does not clip
        if (currentPath.clippingFillRule && currentPath.path.elementCount() > 0)
        {
            currentPath.path.setFillRule(*currentPath.clippingFillRule);
            processClipping(currentPath.path);
        }
    };

    if (stroke || fill)
    {
        try
        {
            currentPath.path.setFillRule(fillRule);
            processPathPainting(currentPath.path, stroke, fill, false, fillRule);
        }
        catch (...)
        {
            clip();
            throw;
        }
    }

    clip();
}

void PDFPageContentProcessor::processTillingPatternPainting(const PDFTilingPattern* tilingPattern,
                                                            const QPainterPath& path,
                                                            bool stroke,
                                                            PDFColorSpacePointer uncoloredPatternColorSpace,
                                                            PDFColor uncoloredPatternColor)
{
    if (path.isEmpty())
    {
        return;
    }

    const PDFObjectReference reference = stroke ? m_graphicState.getStrokePatternReference() : m_graphicState.getFillPatternReference();
    if (!beginTilingPattern(reference))
    {
        return;
    }
    auto patternStackGuard = qScopeGuard([this]() { m_tilingPatternStack.pop_back(); });

    // ISO 32000-2, 11.6.7: all cells are one group, which is painted with the parameters of the object
    PDFTilingPatternPainting painting;
    painting.pattern = tilingPattern;
    painting.path = path;
    painting.stroke = stroke;
    painting.alpha = stroke ? m_graphicState.getAlphaStroking() : m_graphicState.getAlphaFilling();
    painting.blendMode = m_graphicState.getBlendMode();
    painting.softMask = m_graphicState.getSoftMask();
    painting.softMaskMatrix = m_graphicState.getSoftMaskMatrix();
    painting.alphaIsShape = m_graphicState.getAlphaIsShape();

    performBeginTilingPattern(painting);
    auto tilingPatternGuard = qScopeGuard([this, &painting]() { performEndTilingPattern(painting); });

    PDFPageContentProcessorStateGuard guard(this);

    processClipping(path);

    // Initialize resources
    const PDFObject& resources = tilingPattern->getResources();
    if (!resources.isNull())
    {
        initDictionaries(resources);
    }
    else
    {
        initInheritedDictionaries();
    }

    Q_ASSERT(m_pagePointToDevicePointMatrix.isInvertible());

    // Initialize rendering matrix
    const PDFPatternSourcePointer source = stroke ? m_graphicState.getStrokePatternSource() : m_graphicState.getFillPatternSource();
    QTransform patternMatrix = tilingPattern->getMatrix() * getCurrentPatternBaseMatrix(stroke);
    QTransform matrix = patternMatrix * m_pagePointToDevicePointMatrix.inverted();
    bool isPatternSpaceValid = false;
    const QTransform pagePointToPatternMatrix = matrix.inverted(&isPatternSpaceValid);
    if (!isPatternSpaceValid)
    {
        // The cells have no area
        return;
    }
    const QTransform pathTransformationMatrix = m_graphicState.getCurrentTransformationMatrix() * pagePointToPatternMatrix;

    // Only the cells in the visible area are painted: a path or a matrix of a document can be of any size (10^10 cells
    // of an area magnified 10^10 times), whatever is seen of it
    const QRectF visibleArea = getVisibleArea();
    const std::optional<QRectF> clippingArea = m_graphicState.getClippingArea();

    setTilingCellState(tilingPattern, source ? source->initialState : m_contentInitialState, matrix, clippingArea, uncoloredPatternColorSpace, uncoloredPatternColor);

    // The cell is not a part of the glyph of a Type 3 font, which is painted by the pattern, so it sets its own colors also for the operator d1
    PDFTemporaryValueChange<bool> uncoloredGlyphGuard(&m_isType3GlyphUncolored, false);

    // Mark uncolored flag, if we drawing uncolored color pattern
    PDFUncoloredTilingPatternGuard guard2(this, tilingPattern->getPaintingType() == PDFTilingPattern::PaintType::Uncolored);

    // Tiling parameters
    const QTransform deviceToPatternMatrix = m_pagePointToDevicePointMatrix.inverted() * pagePointToPatternMatrix;
    const QRectF visibleTilingArea = deviceToPatternMatrix.mapRect(visibleArea);
    const QRectF tilingArea = PDFPageContentProcessorHelper::getCommonArea(pathTransformationMatrix.map(path).boundingRect(), visibleTilingArea);
    const bool isVisible = visibleArea.isValid() && tilingArea.isValid() && PDFPageContentProcessorHelper::isFinite(visibleTilingArea);
    const QRectF boundingBox = tilingPattern->getBoundingBox();
    const PDFReal xStep = qAbs(tilingPattern->getXStep());
    const PDFReal yStep = qAbs(tilingPattern->getYStep());
    const QByteArray& content = tilingPattern->getContent();
    QPainterPath boundingPath;
    boundingPath.setFillRule(Qt::WindingFill);
    boundingPath.addRect(boundingBox);

    // The cells are on the lattice of the pattern space (ISO 32000-2, 8.7.3.1): the cell (i, j) is the
    // content of the pattern moved by (i * XStep, j * YStep) from the origin of the pattern
    // space, wherever the painted area is and whatever the current transformation matrix is.
    // The cells, which can touch the painted area, are those, whose moved /BBox intersects the
    // bounding box of the visible part of the area in the pattern space (the box can be larger than the step -
    // the cells overlap - or smaller - there are gaps). A negative step only reverses the
    // direction of the lattice, the cells are the same, so the absolute value is used; a zero
    // step is refused, when the pattern is loaded.
    //
    // A lattice, which is too fine to be counted (more than MAXIMUM_TILING_CELL_COUNT cells of one
    // direction - 10^20 cells of a hostile pattern), is not painted: no count, which a descendant
    // could refuse by isTilingPatternProcessingAllowed, describes it.
    const PDFReal columnCount = !isVisible ? 0.0 : PDFPageContentProcessorHelper::getTilingCellCount(tilingArea.left(), tilingArea.right(), boundingBox.left(), boundingBox.right(), xStep);
    const PDFReal rowCount = !isVisible ? 0.0 : PDFPageContentProcessorHelper::getTilingCellCount(tilingArea.top(), tilingArea.bottom(), boundingBox.top(), boundingBox.bottom(), yStep);
    if (columnCount > PDFPageContentProcessorHelper::MAXIMUM_TILING_CELL_COUNT || rowCount > PDFPageContentProcessorHelper::MAXIMUM_TILING_CELL_COUNT)
    {
        reportRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("Tiling pattern is too complex (%1 tiles) and it was not painted.").arg(columnCount * rowCount));
        return;
    }

    const PDFTilingCellRange columnRange = getTilingCellRange(tilingArea.left(), tilingArea.right(), boundingBox.left(), boundingBox.right(), xStep);
    const PDFTilingCellRange rowRange = getTilingCellRange(tilingArea.top(), tilingArea.bottom(), boundingBox.top(), boundingBox.bottom(), yStep);
    const PDFInteger columns = isVisible ? columnRange.count : 0;
    const PDFInteger rows = isVisible ? rowRange.count : 0;

    if (!isTilingPatternProcessingAllowed(columns * rows))
    {
        reportRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("Tiling pattern is too complex (%1 tiles) and it was not painted.").arg(columns * rows));
        return;
    }

    QTransform baseTransformationMatrix = m_graphicState.getCurrentTransformationMatrix();
    for (PDFInteger column = 0; column < columns; ++column)
    {
        for (PDFInteger row = 0; row < rows; ++row)
        {
            PDFPageContentProcessorGraphicStateSaveRestoreGuard guard3(this);

            QTransform transformationMatrix = baseTransformationMatrix;
            transformationMatrix.translate((columnRange.first + column) * xStep, (rowRange.first + row) * yStep);

            QTransform currentPatternMatrix = transformationMatrix * m_pagePointToDevicePointMatrix;
            PDFTemporaryValueChange patternMatrixGuard(&m_patternBaseMatrix, currentPatternMatrix);

            m_graphicState.setCurrentTransformationMatrix(transformationMatrix);
            updateGraphicState();

            processClipping(boundingPath);

            // The pattern has no reference here: an inline image of a tile has no stable position (R4-8)
            PDFTemporaryValueChange ownerGuard(&m_contentStreamOwner, PDFObjectReference());
            PDFTemporaryValueChange counterGuard(&m_inlineImageCounter, PDFInteger(0));

            // The text object, whose glyphs are painted by the pattern, is not a text object of the cell
            PDFTemporaryValueChange<int> textObjectGuard(&m_textBeginEndState, 0);
            PDFTemporaryValueChange<QPainterPath> textClippingPathGuard(&m_textClippingPath, QPainterPath());
            processContent(content);
            finishNestedTextObject(PDFTranslationContext::tr("Text object of a tiling pattern is not ended."));

            if (isProcessingCanceled())
            {
                break;
            }
        }

        if (isProcessingCanceled())
        {
            break;
        }
    }
}

bool PDFPageContentProcessor::beginTilingPattern(PDFObjectReference reference)
{
    if (reference.isValid() && std::find(m_tilingPatternStack.cbegin(), m_tilingPatternStack.cend(), reference) != m_tilingPatternStack.cend())
    {
        reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Tiling pattern draws itself, it was not painted again."));
        return false;
    }
    if (m_tilingPatternStack.size() >= MAXIMUM_TILING_PATTERN_NESTING)
    {
        reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Tiling patterns are nested too deeply, the innermost pattern was not painted."));
        return false;
    }
    m_tilingPatternStack.push_back(reference);
    return true;
}

void PDFPageContentProcessor::setTilingCellState(const PDFTilingPattern* tilingPattern,
                                                 const PDFPageContentProcessorState& initialState,
                                                 const QTransform& matrix,
                                                 const std::optional<QRectF>& clippingArea,
                                                 const PDFColorSpacePointer& uncoloredPatternColorSpace,
                                                 const PDFColor& uncoloredPatternColor)
{
    // ISO 32000-2, 8.7.3.1: a cell starts with the graphic state of the beginning of the parent content of the
    // pattern, only its matrix is another one. The parameters of the transparency have their initial
    // values (11.6.7), those of the painted object belong to the pattern as a whole.
    const RenderingIntent renderingIntent = m_graphicState.getRenderingIntent();
    m_graphicState.setState(initialState);
    m_graphicState.setClippingArea(clippingArea);
    m_graphicState.setTransformationMatrixSingular(false);
    m_graphicState.setCurrentTransformationMatrix(matrix);
    m_graphicState.setBlendMode(BlendMode::Normal);
    m_graphicState.setAlphaFilling(1.0);
    m_graphicState.setAlphaStroking(1.0);
    m_graphicState.setAlphaIsShape(false);
    m_graphicState.setSoftMask(nullptr);

    // Initialize colors for uncolored color space pattern
    if (tilingPattern->getPaintingType() == PDFTilingPattern::PaintType::Uncolored)
    {
        if (!uncoloredPatternColorSpace)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Uncolored tiling pattern has not underlying color space."));
        }

        m_graphicState.setStrokeColorSpace(uncoloredPatternColorSpace);
        m_graphicState.setFillColorSpace(uncoloredPatternColorSpace);

        // The color belongs to the painted object
        QColor color = uncoloredPatternColorSpace->getCheckedColor(uncoloredPatternColor, m_CMS, renderingIntent, this);
        m_graphicState.setStrokeColor(color, uncoloredPatternColor);
        m_graphicState.setFillColor(color, uncoloredPatternColor);
    }
    else
    {
        // Jakub Melka: According the specification, we set default color space and default color
        setInitialColors();
    }

    updateGraphicState();
}

bool PDFPageContentProcessor::processTilingPatternCell(const PDFTilingPattern* tilingPattern,
                                                       PDFObjectReference reference,
                                                       const PDFPageContentProcessorState& initialState,
                                                       const PDFColorSpacePointer& uncoloredPatternColorSpace,
                                                       const PDFColor& uncoloredPatternColor)
{
    if (!beginTilingPattern(reference))
    {
        return false;
    }
    auto patternStackGuard = qScopeGuard([this]() { m_tilingPatternStack.pop_back(); });

    PDFPageContentProcessorStateGuard guard(this);
    PDFIndependentContentGuard independentContentGuard(this);

    const PDFObject& resources = tilingPattern->getResources();
    if (!resources.isNull())
    {
        initDictionaries(resources);
    }
    else
    {
        initInheritedDictionaries();
    }

    // The patterns of the cell are relative to the space of this pattern (ISO 32000-2, 8.7.2)
    PDFTemporaryValueChange patternMatrixGuard(&m_patternBaseMatrix, m_pagePointToDevicePointMatrix);
    setTilingCellState(tilingPattern, initialState, QTransform(), std::nullopt, uncoloredPatternColorSpace, uncoloredPatternColor);

    PDFUncoloredTilingPatternGuard uncoloredGuard(this, tilingPattern->getPaintingType() == PDFTilingPattern::PaintType::Uncolored);
    processContent(tilingPattern->getContent());
    finishNestedTextObject(PDFTranslationContext::tr("Text object of a tiling pattern is not ended."));
    return true;
}

void PDFPageContentProcessor::processSoftMaskForm(const PDFStream* form, const QTransform& matrix)
{
    PDFPageContentProcessorStateGuard guard(this);
    PDFIndependentContentGuard independentContentGuard(this);

    m_graphicState.setTransformationMatrixSingular(false);
    m_graphicState.setClippingArea(std::nullopt);
    m_graphicState.setCurrentTransformationMatrix(matrix);
    m_graphicState.setBlendMode(BlendMode::Normal);
    m_graphicState.setAlphaFilling(1.0);
    m_graphicState.setAlphaStroking(1.0);
    m_graphicState.setSoftMask(nullptr);
    updateGraphicState();

    processFormStream(form, PDFObject());
    finishNestedTextObject(PDFTranslationContext::tr("Text object of a soft mask is not ended."));
}

PDFPageContentProcessor::PDFTilingCellRange PDFPageContentProcessor::getTilingCellRange(PDFReal areaMin, PDFReal areaMax, PDFReal boxMin, PDFReal boxMax, PDFReal step)
{
    PDFTilingCellRange range;

    PDFReal first = 0.0;
    PDFReal last = 0.0;
    if (!PDFPageContentProcessorHelper::getTilingCellBounds(areaMin, areaMax, boxMin, boxMax, step, &first, &last))
    {
        return range;
    }

    // The count is limited, so the product of the two counts cannot overflow. There is no limit
    // of the work here: processTillingPatternPainting does not paint a lattice of a larger count
    // (getTilingCellCount), a smaller count is painted unless a descendant refuses it
    // (isTilingPatternProcessingAllowed - the default allows every count) or the processing is
    // canceled.
    range.first = PDFInteger(first);
    range.count = PDFInteger(qMin(last - first + 1.0, PDFPageContentProcessorHelper::MAXIMUM_TILING_CELL_COUNT));
    return range;
}

void PDFPageContentProcessor::processCommand(const QByteArray& command)
{
    Operator op = Operator::Invalid;

    // Find the command in the command array
    for (const std::pair<const char*, PDFPageContentProcessor::Operator>& operatorDescriptor : operators)
    {
        if (command == operatorDescriptor.first)
        {
            op = operatorDescriptor.second;
            break;
        }
    }

    performInterceptInstruction(op, ProcessOrder::BeforeOperation, command);
    auto callInterceptInstAtEnd = qScopeGuard([&, this](){ performInterceptInstruction(op, ProcessOrder::AfterOperation, command); });

    // A refused operator is told to the processor (performOperatorFailed) between the two calls
    // of the intercept; the caller adds its error to the error list as before
    try
    {
        executeOperator(op, command);
    }
    catch (const PDFException& exception)
    {
        performOperatorFailed(op, PDFRenderError(RenderErrorType::Error, exception.getMessage()));
        throw;
    }
    catch (const PDFRendererException& exception)
    {
        performOperatorFailed(op, exception.getError());
        throw;
    }
}

void PDFPageContentProcessor::executeOperator(Operator op, const QByteArray& command)
{
    switch (op)
    {
        case Operator::SetLineWidth:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetLineWidth);
            break;
        }

        case Operator::SetLineCap:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetLineCap);
            break;
        }

        case Operator::SetLineJoin:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetLineJoin);
            break;
        }

        case Operator::SetMitterLimit:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetMitterLimit);
            break;
        }

        case Operator::SetLineDashPattern:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetLineDashPattern);
            break;
        }

        case Operator::SetRenderingIntent:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetRenderingIntent);
            break;
        }

        case Operator::SetFlatness:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetFlatness);
            break;
        }

        case Operator::SetGraphicState:
        {
            invokeOperator(&PDFPageContentProcessor::operatorSetGraphicState);
            break;
        }

        case Operator::SaveGraphicState:
        {
            operatorSaveGraphicState();
            break;
        }

        case Operator::RestoreGraphicState:
        {
            operatorRestoreGraphicState();
            break;
        }

        case Operator::AdjustCurrentTransformationMatrix:
        {
            invokeOperator(&PDFPageContentProcessor::operatorAdjustCurrentTransformationMatrix);
            break;
        }

        case Operator::MoveCurrentPoint:
        {
            invokeOperator(&PDFPageContentProcessor::operatorMoveCurrentPoint);
            break;
        }

        case Operator::LineTo:
        {
            invokeOperator(&PDFPageContentProcessor::operatorLineTo);
            break;
        }

        case Operator::Bezier123To:
        {
            invokeOperator(&PDFPageContentProcessor::operatorBezier123To);
            break;
        }

        case Operator::Bezier23To:
        {
            invokeOperator(&PDFPageContentProcessor::operatorBezier23To);
            break;
        }

        case Operator::Bezier13To:
        {
            invokeOperator(&PDFPageContentProcessor::operatorBezier13To);
            break;
        }
        case Operator::EndSubpath:
        {
            // Call directly, no parameters involved
            operatorEndSubpath();
            break;
        }

        case Operator::Rectangle:
        {
            invokeOperator(&PDFPageContentProcessor::operatorRectangle);
            break;
        }

        case Operator::PathStroke:
        {
            operatorPathStroke();
            break;
        }

        case Operator::PathCloseStroke:
        {
            operatorPathCloseStroke();
            break;
        }

        case Operator::PathFillWinding:
        case Operator::PathFillWinding2:
        {
            operatorPathFillWinding();
            break;
        }

        case Operator::PathFillEvenOdd:
        {
            operatorPathFillEvenOdd();
            break;
        }

        case Operator::PathFillStrokeWinding:
        {
            operatorPathFillStrokeWinding();
            break;
        }

        case Operator::PathFillStrokeEvenOdd:
        {
            operatorPathFillStrokeEvenOdd();
            break;
        }

        case Operator::PathCloseFillStrokeWinding:
        {
            operatorPathCloseFillStrokeWinding();
            break;
        }

        case Operator::PathCloseFillStrokeEvenOdd:
        {
            operatorPathCloseFillStrokeEvenOdd();
            break;
        }

        case Operator::PathClear:
        {
            operatorPathClear();
            break;
        }

        case Operator::ClipEvenOdd:
        {
            operatorClipEvenOdd();
            break;
        }

        case Operator::ClipWinding:
        {
            operatorClipWinding();
            break;
        }

        case Operator::Type3FontSetOffset:
        {
            // d0, set width information, see PDF 1.7 Reference, Table 5.10
            invokeOperator(&PDFPageContentProcessor::operatorType3FontSetOffset);
            break;
        }

        case Operator::Type3FontSetOffsetAndBB:
        {
            // d1, set offset and glyph bounding box
            invokeOperator(&PDFPageContentProcessor::operatorType3FontSetOffsetAndBB);
            break;
        }

        case Operator::ColorSetStrokingColorSpace:
        {
            // CS, set current color space for stroking operations
            invokeOperator(&PDFPageContentProcessor::operatorColorSetStrokingColorSpace);
            break;
        }

        case Operator::ColorSetFillingColorSpace:
        {
            // cs, set current color space for filling operations
            invokeOperator(&PDFPageContentProcessor::operatorColorSetFillingColorSpace);
            break;
        }

        case Operator::ColorSetStrokingColor:
        {
            // SC, set current stroking color
            operatorColorSetStrokingColor();
            break;
        }

        case Operator::ColorSetStrokingColorN:
        {
            // SCN, same as SC, but also supports Pattern, Separation, DeviceN and ICCBased color spaces
            operatorColorSetStrokingColorN();
            break;
        }

        case Operator::ColorSetFillingColor:
        {
            // sc, set current filling color
            operatorColorSetFillingColor();
            break;
        }

        case Operator::ColorSetFillingColorN:
        {
            // scn, same as sc, but also supports Pattern, Separation, DeviceN and ICCBased color spaces
            operatorColorSetFillingColorN();
            break;
        }

        case Operator::ColorSetDeviceGrayStroking:
        {
            // G, set DeviceGray color space for stroking color and set color
            invokeOperator(&PDFPageContentProcessor::operatorColorSetDeviceGrayStroking);
            break;
        }

        case Operator::ColorSetDeviceGrayFilling:
        {
            // g, set DeviceGray color space for filling color and set color
            invokeOperator(&PDFPageContentProcessor::operatorColorSetDeviceGrayFilling);
            break;
        }

        case Operator::ColorSetDeviceRGBStroking:
        {
            // RG, set DeviceRGB color space for stroking color and set color
            invokeOperator(&PDFPageContentProcessor::operatorColorSetDeviceRGBStroking);
            break;
        }

        case Operator::ColorSetDeviceRGBFilling:
        {
            // rg, set DeviceRGB color space for filling color and set color
            invokeOperator(&PDFPageContentProcessor::operatorColorSetDeviceRGBFilling);
            break;
        }

        case Operator::ColorSetDeviceCMYKStroking:
        {
            // K, set DeviceCMYK color space for stroking color and set color
            invokeOperator(&PDFPageContentProcessor::operatorColorSetDeviceCMYKStroking);
            break;
        }

        case Operator::ColorSetDeviceCMYKFilling:
        {
            // k, set DeviceCMYK color space for filling color and set color
            invokeOperator(&PDFPageContentProcessor::operatorColorSetDeviceCMYKFilling);
            break;
        }

        case Operator::TextBegin:
        {
            // BT, begin text object, initialize text matrices, cannot be nested
            operatorTextBegin();
            break;
        }

        case Operator::TextEnd:
        {
            // ET, end text object, cannot be nested
            operatorTextEnd();
            break;
        }

        case Operator::TextSetCharacterSpacing:
        {
            // Tc, set text character spacing
            invokeOperator(&PDFPageContentProcessor::operatorTextSetCharacterSpacing);
            break;
        }

        case Operator::TextSetWordSpacing:
        {
            // Tw, set text word spacing
            invokeOperator(&PDFPageContentProcessor::operatorTextSetWordSpacing);
            break;
        }

        case Operator::TextSetHorizontalScale:
        {
            // Tz, set text horizontal scaling (in percents, 100% = normal scaling)
            invokeOperator(&PDFPageContentProcessor::operatorTextSetHorizontalScale);
            break;
        }

        case Operator::TextSetLeading:
        {
            // TL, set text leading
            invokeOperator(&PDFPageContentProcessor::operatorTextSetLeading);
            break;
        }

        case Operator::TextSetFontAndFontSize:
        {
            // Tf, set text font (name from dictionary) and its size
            invokeOperator(&PDFPageContentProcessor::operatorTextSetFontAndFontSize);
            break;
        }

        case Operator::TextSetRenderMode:
        {
            // Tr, set text render mode
            invokeOperator(&PDFPageContentProcessor::operatorTextSetRenderMode);
            break;
        }

        case Operator::TextSetRise:
        {
            // Ts, set text rise
            invokeOperator(&PDFPageContentProcessor::operatorTextSetRise);
            break;
        }

        case Operator::TextMoveByOffset:
        {
            // Td, move by offset
            invokeOperator(&PDFPageContentProcessor::operatorTextMoveByOffset);
            break;
        }

        case Operator::TextSetLeadingAndMoveByOffset:
        {
            // TD, sets text leading and moves by offset, x y TD is equivalent to sequence -y TL x y Td
            invokeOperator(&PDFPageContentProcessor::operatorTextSetLeadingAndMoveByOffset);
            break;
        }

        case Operator::TextSetMatrix:
        {
            // Tm, set text matrix
            invokeOperator(&PDFPageContentProcessor::operatorTextSetMatrix);
            break;
        }

        case Operator::TextMoveByLeading:
        {
            // T*, moves text by leading, equivalent to 0 leading Td
            operatorTextMoveByLeading();
            break;
        }

        case Operator::TextShowTextString:
        {
            // Tj, show text string
            invokeOperator(&PDFPageContentProcessor::operatorTextShowTextString);
            break;
        }

        case Operator::TextShowTextIndividualSpacing:
        {
            // TJ, show text, allow individual text spacing
            invokeOperator(&PDFPageContentProcessor::operatorTextShowTextIndividualSpacing);
            break;
        }

        case Operator::TextNextLineShowText:
        {
            // ', move to the next line and show text ("string '" is equivalent to "T* string Tj")
            invokeOperator(&PDFPageContentProcessor::operatorTextNextLineShowText);
            break;
        }

        case Operator::TextSetSpacingAndShowText:
        {
            // ", move to the next line, set spacing and show text (equivalent to sequence "w1 Tw w2 Tc string '")
            invokeOperator(&PDFPageContentProcessor::operatorTextSetSpacingAndShowText);
            break;
        }

        case Operator::PaintXObject:
        {
            // Do, paint the X Object (image, form, ...)
            invokeOperator(&PDFPageContentProcessor::operatorPaintXObject);
            break;
        }

        case Operator::ShadingPaintShape:
        {
            // sh, paint shape
            invokeOperator(&PDFPageContentProcessor::operatorShadingPaintShape);
            break;
        }

        case Operator::MarkedContentPoint:
        {
            // MP, marked content point
            invokeOperator(&PDFPageContentProcessor::operatorMarkedContentPoint);
            break;
        }

        case Operator::MarkedContentPointWithProperties:
        {
            // DP, marked content point with properties
            operatorMarkedContentPointWithProperties(readOperand<PDFOperandName>(0), readObjectFromOperandStack(1));
            break;
        }

        case Operator::MarkedContentBegin:
        {
            // BMC, begin of sequence of marked content
            invokeOperator(&PDFPageContentProcessor::operatorMarkedContentBegin);
            break;
        }

        case Operator::MarkedContentBeginWithProperties:
        {
            // BDC, begin of sequence of marked content with properties
            operatorMarkedContentBeginWithProperties(readOperand<PDFOperandName>(0), readObjectFromOperandStack(1));
            break;
        }

        case Operator::MarkedContentEnd:
        {
            // EMC, end of marked content sequence
            operatorMarkedContentEnd();
            break;
        }

        case Operator::CompatibilityBegin:
        {
            operatorCompatibilityBegin();
            break;
        }

        case Operator::CompatibilityEnd:
        {
            operatorCompatibilityEnd();
            break;
        }

        case Operator::Invalid:
        {
            m_errorList.append(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Unknown operator '%1'.").arg(QString::fromLatin1(command))));
            break;
        }

        default:
        {
            m_errorList.append(PDFRenderError(RenderErrorType::NotImplemented, PDFTranslationContext::tr("Not implemented operator '%1'.").arg(QString::fromLatin1(command))));
            break;
        }
    }
}

QPointF PDFPageContentProcessor::getCurrentPoint() const
{
    const int elementCount = m_currentPath.path.elementCount();
    if (elementCount > 0)
    {
        QPainterPath::Element element = m_currentPath.path.elementAt(elementCount - 1);
        return QPointF(element.x, element.y);
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Current point of path is not set. Path is empty."));
    }
}

void PDFPageContentProcessor::updateGraphicState()
{
    if (m_graphicState.getStateFlags())
    {
        performUpdateGraphicsState(m_graphicState);
        m_graphicState.setStateFlags(PDFPageContentProcessorState::StateUnchanged);
    }
}

void PDFPageContentProcessor::operatorSetLineWidth(PDFReal lineWidth)
{
    lineWidth = qMax(0.0, lineWidth);
    m_graphicState.setLineWidth(lineWidth);
    updateGraphicState();
}

Qt::PenCapStyle PDFPageContentProcessor::convertLineCapToPenCapStyle(PDFInteger lineCap)
{
    lineCap = qBound<PDFInteger>(PDFInteger(0), lineCap, PDFInteger(2));

    Qt::PenCapStyle penCapStyle = Qt::FlatCap;
    switch (lineCap)
    {
        case 0:
        {
            penCapStyle = Qt::FlatCap;
            break;
        }

        case 1:
        {
            penCapStyle = Qt::RoundCap;
            break;
        }

        case 2:
        {
            penCapStyle = Qt::SquareCap;
            break;
        }

        default:
        {
            // This case can't occur, because we are correcting invalid values above.
            Q_ASSERT(false);
            break;
        }
    }

    return penCapStyle;
}

PDFInteger PDFPageContentProcessor::convertPenCapStyleToLineCap(Qt::PenCapStyle penCapStyle)
{
    switch (penCapStyle)
    {
        case Qt::FlatCap:
            return 0;
        case Qt::SquareCap:
            return 2;
        case Qt::RoundCap:
            return 1;

        default:
            break;
    }

    // Invalid pen cap style occured
    Q_ASSERT(false);
    return 0;
}

void PDFPageContentProcessor::operatorSetLineCap(PDFInteger lineCap)
{
    const Qt::PenCapStyle penCapStyle = convertLineCapToPenCapStyle(lineCap);
    m_graphicState.setLineCapStyle(penCapStyle);
    updateGraphicState();
}

Qt::PenJoinStyle PDFPageContentProcessor::convertLineJoinToPenJoinStyle(PDFInteger lineJoin)
{
    lineJoin = qBound<PDFInteger>(PDFInteger(0), lineJoin, PDFInteger(2));

    Qt::PenJoinStyle penJoinStyle = Qt::MiterJoin;
    switch (lineJoin)
    {
        case 0:
        {
            penJoinStyle = Qt::MiterJoin;
            break;
        }

        case 1:
        {
            penJoinStyle = Qt::RoundJoin;
            break;
        }

        case 2:
        {
            penJoinStyle = Qt::BevelJoin;
            break;
        }

        default:
        {
            // This case can't occur, because we are correcting invalid values above.
            Q_ASSERT(false);
            break;
        }
    }

    return penJoinStyle;
}

PDFInteger PDFPageContentProcessor::convertPenJoinStyleToLineJoin(Qt::PenJoinStyle penJoinStyle)
{
    switch (penJoinStyle)
    {
        case Qt::MiterJoin:
            return 0;
        case Qt::BevelJoin:
            return 2;
        case Qt::RoundJoin:
            return 1;

        default:
            break;
    }

    // Invalid pen join style occured
    Q_ASSERT(false);
    return 0;
}

void PDFPageContentProcessor::operatorSetLineJoin(PDFInteger lineJoin)
{
    const Qt::PenJoinStyle penJoinStyle = convertLineJoinToPenJoinStyle(lineJoin);
    m_graphicState.setLineJoinStyle(penJoinStyle);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorSetMitterLimit(PDFReal mitterLimit)
{
    mitterLimit = qMax(0.0, mitterLimit);
    m_graphicState.setMitterLimit(mitterLimit);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorSetLineDashPattern()
{
    // Operand stack must be of this form [ ... numbers ... ] offset. We check it.
    // Minimal number of operands is [] 0.

    if (m_operands.size() < 3)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid line dash pattern."));
    }

    // Now, we have at least 3 arguments. Check we have an array
    if (m_operands[0].type != PDFLexicalAnalyzer::TokenType::ArrayStart ||
        m_operands[m_operands.size() - 2].type != PDFLexicalAnalyzer::TokenType::ArrayEnd)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid line dash pattern."));
    }

    const size_t dashArrayStartIndex = 1;
    const size_t dashArrayEndIndex = m_operands.size() - 2;
    const size_t dashOffsetIndex = m_operands.size() - 1;

    std::vector<PDFReal> dashArray;
    dashArray.reserve(dashArrayEndIndex - dashArrayStartIndex);
    for (size_t i = dashArrayStartIndex; i < dashArrayEndIndex; ++i)
    {
        dashArray.push_back(readOperand<PDFReal>(i));
    }

    const PDFReal dashOffset = readOperand<PDFReal>(dashOffsetIndex);
    PDFLineDashPattern pattern(std::move(dashArray), dashOffset);
    pattern.fix();
    m_graphicState.setLineDashPattern(std::move(pattern));
    updateGraphicState();
}

void PDFPageContentProcessor::operatorSetRenderingIntent(PDFOperandName intent)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    setRenderingIntentByName(intent.name);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorSetFlatness(PDFReal flatness)
{
    flatness = qBound(0.0, flatness, 100.0);
    m_graphicState.setFlatness(flatness);
    updateGraphicState();
}

RenderingIntent PDFPageContentProcessor::getRenderingIntentByName(const QByteArray& renderingIntentName)
{
    RenderingIntent renderingIntent = RenderingIntent::Unknown;

    if (renderingIntentName == "Perceptual")
    {
        renderingIntent = RenderingIntent::Perceptual;
    }
    else if (renderingIntentName == "AbsoluteColorimetric")
    {
        renderingIntent = RenderingIntent::AbsoluteColorimetric;
    }
    else if (renderingIntentName == "RelativeColorimetric")
    {
        renderingIntent = RenderingIntent::RelativeColorimetric;
    }
    else if (renderingIntentName == "Saturation")
    {
        renderingIntent = RenderingIntent::Saturation;
    }
    return renderingIntent;
}

BlackPointCompensationMode PDFPageContentProcessor::readBlackPointCompensationMode(const PDFDocument* document, const PDFDictionary* graphicStateDictionary)
{
    constexpr std::array blackPointCompensationModes = {
        std::pair<const char*, BlackPointCompensationMode>{ "Default", BlackPointCompensationMode::Default },
        std::pair<const char*, BlackPointCompensationMode>{ "ON", BlackPointCompensationMode::ON },
        std::pair<const char*, BlackPointCompensationMode>{ "OFF", BlackPointCompensationMode::OFF },
    };

    PDFDocumentDataLoaderDecorator loader(document);
    return loader.readEnumByName(graphicStateDictionary->get("UseBlackPtComp"), blackPointCompensationModes.cbegin(), blackPointCompensationModes.cend(), BlackPointCompensationMode::Default);
}

void PDFPageContentProcessor::setRenderingIntentByName(QByteArray renderingIntentName)
{
    // An unknown name means RelativeColorimetric (ISO 32000-2, 8.6.5.8)
    const RenderingIntent renderingIntent = getRenderingIntentByName(renderingIntentName);
    m_graphicState.setRenderingIntent(renderingIntent != RenderingIntent::Unknown ? renderingIntent : RenderingIntent::RelativeColorimetric);
    m_graphicState.setRenderingIntentName(renderingIntentName);
}

void PDFPageContentProcessor::finishMarkedContent()
{
    if (!m_markedContentStack.empty())
    {
        m_errorList.append(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Marked content is not well formed (not enough EMC operators).")));
    }

    while (!m_markedContentStack.empty())
    {
        operatorMarkedContentEnd();
    }
}

void PDFPageContentProcessor::setOperationControl(const PDFOperationControl* newOperationControl)
{
    m_operationControl = newOperationControl;
}

bool PDFPageContentProcessor::isProcessingCanceled() const
{
    return m_operationControl && m_operationControl->isOperationCanceled();
}

bool PDFPageContentProcessor::isTextProcessing() const
{
    return m_textBeginEndState > 0;
}

void PDFPageContentProcessor::reportRenderErrorOnce(RenderErrorType type, QString message)
{
    if (!m_onceReportedErrors.count(message))
    {
        m_onceReportedErrors.insert(message);
        reportRenderError(type, message);
    }
}

void PDFPageContentProcessor::processApplyGraphicState(const PDFDictionary* graphicStateDictionary)
{
    PDFDocumentDataLoaderDecorator loader(m_document);

    // "Font" (PDF Reference 1.7, Table 4.8; the corresponding section of ISO 32000-2 is 8.4.5): an array
    // [font size], where font is an indirect reference to a font dictionary and size is a number - the
    // operands of Tf without a resource name. A name in place of the reference is accepted too and looked
    // up in the font resources as Tf does (a deliberate deviation, NOTES.txt). The font is resolved here,
    // before anything of the dictionary is applied. A wrong entry (not an array of two items, a font,
    // which is neither a reference nor a name or cannot be created, a size, which is not a finite number)
    // adds an error and is handled as an absent one: the font and its size stay, the other entries are
    // applied. A processor, which ignores the text, does not read the entry (as Tf).
    PDFFontPointer textFont;
    PDFReal textFontSize = 0.0;
    if (graphicStateDictionary->hasKey("Font") && !isTextIgnored())
    {
        QString fontError = PDFTranslationContext::tr("Font of the graphic state is invalid.");

        const PDFObject& fontArrayObject = m_document->getObject(graphicStateDictionary->get("Font"));
        const PDFArray* fontArray = (fontArrayObject.isArray() && fontArrayObject.getArray()->getCount() == 2) ? fontArrayObject.getArray() : nullptr;
        const PDFObject& fontSizeObject = fontArray ? m_document->getObject(fontArray->getItem(1)) : fontArrayObject;
        if (fontArray && (fontSizeObject.isInt() || fontSizeObject.isReal()) && std::isfinite(loader.readNumber(fontSizeObject, 0.0)))
        {
            const PDFObject& fontItem = fontArray->getItem(0);
            const PDFObject* fontObject = nullptr;
            QByteArray fontId;

            if (fontItem.isReference())
            {
                fontObject = &fontItem;

                // The identifier of the font is its name in the font resources, as Tf gives it, when the
                // resources have the font (the content editor of the versions 1.x wrote the font under its identifier)
                for (size_t i = 0, count = m_fontDictionary ? m_fontDictionary->getCount() : 0; i < count; ++i)
                {
                    const PDFObject& resourceFontObject = m_fontDictionary->getValue(i);
                    if (resourceFontObject.isReference() && resourceFontObject.getReference() == fontItem.getReference())
                    {
                        fontId = m_fontDictionary->getKey(i).getString();
                        break;
                    }
                }
            }
            else if (fontItem.isName())
            {
                fontId = fontItem.getString();
                if (!m_fontDictionary)
                {
                    fontError = PDFTranslationContext::tr("Invalid font dictionary.");
                }
                else if (!m_fontDictionary->hasKey(fontId))
                {
                    fontError = PDFTranslationContext::tr("Font '%1' not found in font dictionary.").arg(QString::fromLatin1(fontId));
                }
                else
                {
                    fontObject = &m_fontDictionary->get(fontId);
                }
            }

            if (fontObject)
            {
                try
                {
                    textFont = m_fontCache->getFont(*fontObject, fontId);
                    if (textFont)
                    {
                        textFontSize = loader.readNumber(fontSizeObject, 0.0);
                        if (textFont->getFontType() == FontType::Type3)
                        {
                            rememberType3FontBox(textFont, *fontObject);
                        }
                    }
                }
                catch (const PDFException& exception)
                {
                    textFont = PDFFontPointer();
                    fontError = exception.getMessage();
                }
            }
        }

        if (!textFont)
        {
            m_errorList.append(PDFRenderError(RenderErrorType::Error, fontError));
        }
    }

    const PDFReal lineWidth = loader.readNumberFromDictionary(graphicStateDictionary, "LW", m_graphicState.getLineWidth());
    const Qt::PenCapStyle penCapStyle = convertLineCapToPenCapStyle(loader.readNumberFromDictionary(graphicStateDictionary, "LC", convertPenCapStyleToLineCap(m_graphicState.getLineCapStyle())));
    const Qt::PenJoinStyle penJoinStyle = convertLineJoinToPenJoinStyle(loader.readNumberFromDictionary(graphicStateDictionary, "LJ", convertPenJoinStyleToLineJoin(m_graphicState.getLineJoinStyle())));
    const PDFReal mitterLimit = loader.readNumberFromDictionary(graphicStateDictionary, "ML", m_graphicState.getMitterLimit());

    const PDFObject& lineDashPatternObject = m_document->getObject(graphicStateDictionary->get("D"));
    if (lineDashPatternObject.isArray())
    {
        const PDFArray* lineDashPatternDefinitionArray = lineDashPatternObject.getArray();
        if (lineDashPatternDefinitionArray->getCount() == 2)
        {
            PDFLineDashPattern pattern(loader.readNumberArray(lineDashPatternDefinitionArray->getItem(0)), loader.readNumber(lineDashPatternDefinitionArray->getItem(1), 0.0));
            pattern.fix();
            m_graphicState.setLineDashPattern(pattern);
        }
    }

    const PDFReal flatness = loader.readNumberFromDictionary(graphicStateDictionary, "FL", m_graphicState.getFlatness());
    const PDFReal smoothness = loader.readNumberFromDictionary(graphicStateDictionary, "SM", m_graphicState.getSmoothness());
    const bool textKnockout = loader.readBooleanFromDictionary(graphicStateDictionary, "TK", m_graphicState.getTextKnockout());
    const PDFReal strokingAlpha = loader.readNumberFromDictionary(graphicStateDictionary, "CA", m_graphicState.getAlphaStroking());
    const PDFReal fillingAlpha = loader.readNumberFromDictionary(graphicStateDictionary, "ca", m_graphicState.getAlphaFilling());
    QByteArray blendModeName = loader.readNameFromDictionary(graphicStateDictionary, "BM");
    QByteArray renderingIntentName = loader.readNameFromDictionary(graphicStateDictionary, "RI");
    const bool alphaIsShape = loader.readBooleanFromDictionary(graphicStateDictionary, "AIS", m_graphicState.getAlphaIsShape());
    const bool strokeAdjustment = loader.readBooleanFromDictionary(graphicStateDictionary, "SA", m_graphicState.getStrokeAdjustment());

    // "SMask" (PDF Reference 1.7, Table 4.8: a dictionary or a name): a soft-mask dictionary is the new
    // soft mask, the name None removes the current one. Any other value (a number, an array, another
    // name, a stream) is handled as an absent entry, silently as the other entries of a wrong type here:
    // the current soft mask stays.
    const PDFDictionary* softMask = m_graphicState.getSoftMask();
    QTransform softMaskMatrix = m_graphicState.getSoftMaskMatrix();
    const PDFObject& softMaskObject = m_document->getObject(graphicStateDictionary->get("SMask"));
    if (softMaskObject.isDictionary())
    {
        // The mask stays in the coordinate system, which is current now (ISO 32000-2, 11.6.5.1)
        softMask = softMaskObject.getDictionary();
        softMaskMatrix = m_graphicState.getCurrentTransformationMatrix();
    }
    else if (softMaskObject.isName() && softMaskObject.getString() == "None")
    {
        softMask = nullptr;
    }

    // "BM" (PDF Reference 1.7, Table 4.8 and 7.5.2): a name, or an array of names - then the first blend
    // mode of the array, which is recognized, is used (the array is deprecated in PDF 2.0). An item,
    // which is not a name, is skipped. An array of names, none of which is recognized, behaves as a single
    // unknown name (below, with the first name of the array); an array without a name changes nothing.
    if (blendModeName.isEmpty())
    {
        const PDFObject& blendModeObject = m_document->getObject(graphicStateDictionary->get("BM"));
        if (blendModeObject.isArray())
        {
            const PDFArray* blendModeArray = blendModeObject.getArray();
            for (size_t i = 0, count = blendModeArray->getCount(); i < count; ++i)
            {
                const PDFObject& blendModeItem = m_document->getObject(blendModeArray->getItem(i));
                if (!blendModeItem.isName())
                {
                    continue;
                }

                const QByteArray blendModeItemName = blendModeItem.getString();
                if (PDFBlendModeInfo::getBlendMode(blendModeItemName) != BlendMode::Invalid)
                {
                    blendModeName = blendModeItemName;
                    break;
                }

                if (blendModeName.isEmpty())
                {
                    blendModeName = blendModeItemName;
                }
            }
        }
    }

    if (!blendModeName.isEmpty())
    {
        BlendMode blendMode = PDFBlendModeInfo::getBlendMode(blendModeName);

        if (blendMode == BlendMode::Invalid)
        {
            blendMode = BlendMode::Normal;
            m_errorList.append(PDFRenderError(RenderErrorType::NotImplemented, PDFTranslationContext::tr("Blend mode '%1' is invalid.").arg(QString::fromLatin1(blendModeName))));
        }
        m_graphicState.setBlendMode(blendMode);
    }

    if (!renderingIntentName.isEmpty())
    {
        setRenderingIntentByName(renderingIntentName);
    }

    PDFOverprintMode overprintMode = m_graphicState.getOverprintMode();
    overprintMode.overprintMode = loader.readIntegerFromDictionary(graphicStateDictionary, "OPM", overprintMode.overprintMode);

    // ISO 32000-2, 8.4.5 (entries of a graphics state parameter dictionary): "OP" sets the overprint
    // for stroking, and the overprint for the other painting operations too, unless the dictionary
    // also has "op"; "op" sets the overprint for the other painting operations. A dictionary with
    // neither of them changes neither parameter (the results of gs are cumulative). An entry, which
    // is not a boolean, is handled as an absent one.
    const PDFObject& overprintStrokingObject = m_document->getObject(graphicStateDictionary->get("OP"));
    const PDFObject& overprintFillingObject = m_document->getObject(graphicStateDictionary->get("op"));
    if (overprintStrokingObject.isBool())
    {
        overprintMode.overprintStroking = overprintStrokingObject.getBool();
        overprintMode.overprintFilling = overprintMode.overprintStroking;
    }
    if (overprintFillingObject.isBool())
    {
        overprintMode.overprintFilling = overprintFillingObject.getBool();
    }

    BlackPointCompensationMode blackPointCompensationMode = m_graphicState.getBlackPointCompensationMode();
    if (graphicStateDictionary->hasKey("UseBlackPtComp"))
    {
        blackPointCompensationMode = readBlackPointCompensationMode(m_document, graphicStateDictionary);
    }

    PDFObject blackGenerationFunctionObject = m_graphicState.getBlackGenerationFunction();
    if (graphicStateDictionary->hasKey("BG") || graphicStateDictionary->hasKey("BG2"))
    {
        blackGenerationFunctionObject = m_document->getObject(graphicStateDictionary->get("BG2"));
        if (blackGenerationFunctionObject.isNull())
        {
            blackGenerationFunctionObject = m_document->getObject(graphicStateDictionary->get("BG"));
        }
    }

    PDFObject undercolorRemovalFunctionObject = m_graphicState.getUndercolorRemovalFunction();
    if (graphicStateDictionary->hasKey("UCR") || graphicStateDictionary->hasKey("UCR2"))
    {
        undercolorRemovalFunctionObject = m_document->getObject(graphicStateDictionary->get("UCR2"));
        if (undercolorRemovalFunctionObject.isNull())
        {
            undercolorRemovalFunctionObject = m_document->getObject(graphicStateDictionary->get("UCR"));
        }
    }

    PDFObject transferFunctionObject = m_graphicState.getTransferFunction();
    if (graphicStateDictionary->hasKey("TR") || graphicStateDictionary->hasKey("TR2"))
    {
        transferFunctionObject = m_document->getObject(graphicStateDictionary->get("TR2"));
        if (transferFunctionObject.isNull())
        {
            transferFunctionObject = m_document->getObject(graphicStateDictionary->get("TR"));
        }
    }

    PDFObject halftoneObject = graphicStateDictionary->hasKey("HT") ? m_document->getObject(graphicStateDictionary->get("HT")) : m_graphicState.getHalftone();

    QPointF halftoneOrigin = m_graphicState.getHalftoneOrigin();
    if (graphicStateDictionary->hasKey("HTO"))
    {
        std::vector<PDFReal> halftoneOriginArray = loader.readNumberArrayFromDictionary(graphicStateDictionary, "HTO");
        if (halftoneOriginArray.size() >= 2)
        {
            halftoneOrigin = QPointF(halftoneOriginArray[0], halftoneOriginArray[1]);
        }
    }

    m_graphicState.setLineWidth(lineWidth);
    m_graphicState.setLineCapStyle(penCapStyle);
    m_graphicState.setLineJoinStyle(penJoinStyle);
    m_graphicState.setMitterLimit(mitterLimit);
    m_graphicState.setFlatness(flatness);
    m_graphicState.setSmoothness(smoothness);
    m_graphicState.setTextKnockout(textKnockout);
    m_graphicState.setAlphaStroking(strokingAlpha);
    m_graphicState.setAlphaFilling(fillingAlpha);
    m_graphicState.setOverprintMode(overprintMode);
    m_graphicState.setAlphaIsShape(alphaIsShape);
    m_graphicState.setStrokeAdjustment(strokeAdjustment);
    m_graphicState.setSoftMask(softMask, softMaskMatrix);
    if (softMaskObject.isDictionary())
    {
        m_graphicState.setSoftMaskEstablished();
    }
    m_graphicState.setBlackPointCompensationMode(blackPointCompensationMode);
    m_graphicState.setBlackGenerationFunction(qMove(blackGenerationFunctionObject));
    m_graphicState.setUndercolorRemovalFunction(qMove(undercolorRemovalFunctionObject));
    m_graphicState.setTransferFunction(qMove(transferFunctionObject));
    m_graphicState.setHalftone(qMove(halftoneObject));
    m_graphicState.setHalftoneOrigin(halftoneOrigin);
    if (textFont)
    {
        m_graphicState.setTextFont(textFont);
        m_graphicState.setTextFontSize(textFontSize);
    }
    updateGraphicState();
}

void PDFPageContentProcessor::operatorSetGraphicState(PDFOperandName dictionaryName)
{
    if (m_extendedGraphicStateDictionary)
    {
        if (m_extendedGraphicStateDictionary->hasKey(dictionaryName.name))
        {
            const PDFObject& graphicStateObject = m_document->getObject(m_extendedGraphicStateDictionary->get(dictionaryName.name));
            if (graphicStateObject.isDictionary())
            {
                const PDFDictionary* graphicStateDictionary = graphicStateObject.getDictionary();
                processApplyGraphicState(graphicStateDictionary);
            }
            else
            {
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Graphic state '%1' found, but invalid in resource dictionary.").arg(QString::fromLatin1(dictionaryName.name)));
            }
        }
        else
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Graphic state '%1' not found in resource dictionary.").arg(QString::fromLatin1(dictionaryName.name)));
        }
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid graphic state resource dictionary."));
    }
}

void PDFPageContentProcessor::operatorSaveGraphicState()
{
    performSaveGraphicState(ProcessOrder::BeforeOperation);
    m_stack.push(m_graphicState);
    m_stack.top().setStateFlags(PDFPageContentProcessorState::StateUnchanged);
    performSaveGraphicState(ProcessOrder::AfterOperation);
}

void PDFPageContentProcessor::operatorRestoreGraphicState()
{
    // A nested content is painted as if wrapped in q ... Q (ISO 32000-2, 8.10.1): its Q never
    // restores a state saved before it, the operator fails and changes nothing (as a Q of the
    // page without its q does)
    if (m_stack.size() <= m_graphicStateStackFloor)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Trying to restore graphic state more times than it was saved."));
    }

    performRestoreGraphicState(ProcessOrder::BeforeOperation);
    m_graphicState = m_stack.top();
    m_stack.pop();
    updateGraphicState();
    performRestoreGraphicState(ProcessOrder::AfterOperation);
}

void PDFPageContentProcessor::operatorAdjustCurrentTransformationMatrix(PDFReal a, PDFReal b, PDFReal c, PDFReal d, PDFReal e, PDFReal f)
{
    // We will comment following equation:
    //  Adobe PDF Reference 1.7 says, that we have this transformation using coefficient a, b, c, d, e and f:
    //                             [ a, b, 0 ]
    //  [x', y', 1] = [ x, y, 1] * [ c, d, 0 ]
    //                             [ e, f, 1 ]
    // If we transpose this equation (we want this, because Qt uses transposed matrices (QTransform).
    // So, we will get following result:
    //
    // [ x' ]   [ a, c, e]    [ x ]
    // [ y' ] = [ b, d, f] *  [ y ]
    // [ 1  ]   [ 0, 0, 1]    [ 1 ]
    //
    // So, it is obvious, than we will have following coefficients:
    //  m_11 = a, m_21 = c, dx = e
    //  m_12 = b, m_22 = d, dy = f
    //
    // We must also check, that matrix is invertible. If it is not, then we will throw exception
    // to avoid errors later (for some operations, we assume matrix is invertible). All points
    // of the space are then on a line or at a point: nothing is painted, until the state is restored.

    QTransform matrix(a, b, c, d, e, f);
    QTransform transformMatrix = matrix * m_graphicState.getCurrentTransformationMatrix();

    if (!transformMatrix.isInvertible())
    {
        m_graphicState.setTransformationMatrixSingular(true);
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Transformation matrix is not invertible."));
    }

    m_graphicState.setCurrentTransformationMatrix(transformMatrix);
    updateGraphicState();
}

template<>
PDFReal PDFPageContentProcessor::readOperand<PDFReal>(size_t index) const
{
    if (index < m_operands.size())
    {
        const PDFLexicalAnalyzer::Token& token = m_operands[index];

        switch (token.type)
        {
            case PDFLexicalAnalyzer::TokenType::Real:
            case PDFLexicalAnalyzer::TokenType::Integer:
                return token.data.value<PDFReal>();

            default:
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (real number) on index %1. Operand is of type '%2'.").arg(index + 1).arg(PDFLexicalAnalyzer::getStringFromOperandType(token.type)));
        }
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (real number) on index %1. Only %2 operands provided.").arg(index + 1).arg(m_operands.size()));
    }
}

template<>
PDFInteger PDFPageContentProcessor::readOperand<PDFInteger>(size_t index) const
{
    if (index < m_operands.size())
    {
        const PDFLexicalAnalyzer::Token& token = m_operands[index];

        switch (token.type)
        {
            case PDFLexicalAnalyzer::TokenType::Integer:
                return token.data.value<PDFInteger>();

            default:
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (integer) on index %1. Operand is of type '%2'.").arg(index + 1).arg(PDFLexicalAnalyzer::getStringFromOperandType(token.type)));
        }
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (integer) on index %1. Only %2 operands provided.").arg(index + 1).arg(m_operands.size()));
    }
}

template<>
PDFPageContentProcessor::PDFOperandName PDFPageContentProcessor::readOperand<PDFPageContentProcessor::PDFOperandName>(size_t index) const
{
    if (index < m_operands.size())
    {
        const PDFLexicalAnalyzer::Token& token = m_operands[index];

        switch (token.type)
        {
            case PDFLexicalAnalyzer::TokenType::Name:
                return PDFOperandName{ token.data.toByteArray() };

            default:
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (name) on index %1. Operand is of type '%2'.").arg(index + 1).arg(PDFLexicalAnalyzer::getStringFromOperandType(token.type)));
        }
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (name) on index %1. Only %2 operands provided.").arg(index + 1).arg(m_operands.size()));
    }
}


template<>
PDFPageContentProcessor::PDFOperandString PDFPageContentProcessor::readOperand<PDFPageContentProcessor::PDFOperandString>(size_t index) const
{
    if (index < m_operands.size())
    {
        const PDFLexicalAnalyzer::Token& token = m_operands[index];

        switch (token.type)
        {
            case PDFLexicalAnalyzer::TokenType::String:
                return PDFOperandString{ token.data.toByteArray() };

            default:
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (string) on index %1. Operand is of type '%2'.").arg(index + 1).arg(PDFLexicalAnalyzer::getStringFromOperandType(token.type)));
        }
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't read operand (string) on index %1. Only %2 operands provided.").arg(index + 1).arg(m_operands.size()));
    }
}

void PDFPageContentProcessor::operatorMoveCurrentPoint(PDFReal x, PDFReal y)
{
    m_currentPath.finishSubpath(false);
    m_currentPath.path.moveTo(x, y);
}

void PDFPageContentProcessor::operatorLineTo(PDFReal x, PDFReal y)
{
    PDFPageContentProcessorHelper::reportMissingCurrentPoint(this, m_currentPath.path);
    addSegment([&](QPainterPath& path) { path.lineTo(x, y); });
}

void PDFPageContentProcessor::operatorBezier123To(PDFReal x1, PDFReal y1, PDFReal x2, PDFReal y2, PDFReal x3, PDFReal y3)
{
    PDFPageContentProcessorHelper::reportMissingCurrentPoint(this, m_currentPath.path);
    addSegment([&](QPainterPath& path) { path.cubicTo(x1, y1, x2, y2, x3, y3); });
}

void PDFPageContentProcessor::operatorBezier23To(PDFReal x2, PDFReal y2, PDFReal x3, PDFReal y3)
{
    QPointF currentPoint = getCurrentPoint();
    addSegment([&](QPainterPath& path) { path.cubicTo(currentPoint.x(), currentPoint.y(), x2, y2, x3, y3); });
}

void PDFPageContentProcessor::operatorBezier13To(PDFReal x1, PDFReal y1, PDFReal x3, PDFReal y3)
{
    PDFPageContentProcessorHelper::reportMissingCurrentPoint(this, m_currentPath.path);
    addSegment([&](QPainterPath& path) { path.cubicTo(x1, y1, x3, y3, x3, y3); });
}

void PDFPageContentProcessor::operatorEndSubpath()
{
    PDFPageContentProcessorHelper::reportMissingCurrentPoint(this, m_currentPath.path);

    const int elementCount = m_currentPath.path.elementCount();
    if (elementCount > 0 && m_currentPath.path.elementAt(elementCount - 1).isMoveTo())
    {
        // A closed point is a subpath of zero length (ISO 32000-2, 8.5.3.2)
        m_currentPath.isZeroLengthSubpath = true;
    }
    m_currentPath.finishSubpath(true);
    m_currentPath.path.closeSubpath();
}

void PDFPageContentProcessor::operatorRectangle(PDFReal x, PDFReal y, PDFReal width, PDFReal height)
{
    // Trace the rectangle in the order defined by the PDF specification (8.5.2.1),
    // instead of normalizing it into a QRectF and using QPainterPath::addRect.
    // addRect always emits the same winding direction, which would destroy the
    // orientation encoded by the sign of width/height - orientation that PDF
    // producers rely on to carve holes out of overlapping rectangles using the
    // nonzero winding fill rule.
    m_currentPath.finishSubpath(false);
    m_currentPath.path.moveTo(x, y);
    m_currentPath.path.lineTo(x + width, y);
    m_currentPath.path.lineTo(x + width, y + height);
    m_currentPath.path.lineTo(x, y + height);
    operatorEndSubpath();
}

void PDFPageContentProcessor::operatorPathStroke()
{
    processCurrentPath(false, true, false, Qt::WindingFill);
}

void PDFPageContentProcessor::operatorPathCloseStroke()
{
    processCurrentPath(true, true, false, Qt::WindingFill);
}

void PDFPageContentProcessor::operatorPathFillWinding()
{
    processCurrentPath(false, false, true, Qt::WindingFill);
}

void PDFPageContentProcessor::operatorPathFillEvenOdd()
{
    processCurrentPath(false, false, true, Qt::OddEvenFill);
}

void PDFPageContentProcessor::operatorPathFillStrokeWinding()
{
    processCurrentPath(false, true, true, Qt::WindingFill);
}

void PDFPageContentProcessor::operatorPathFillStrokeEvenOdd()
{
    processCurrentPath(false, true, true, Qt::OddEvenFill);
}

void PDFPageContentProcessor::operatorPathCloseFillStrokeWinding()
{
    processCurrentPath(true, true, true, Qt::WindingFill);
}

void PDFPageContentProcessor::operatorPathCloseFillStrokeEvenOdd()
{
    processCurrentPath(true, true, true, Qt::OddEvenFill);
}

void PDFPageContentProcessor::operatorPathClear()
{
    processCurrentPath(false, false, false, Qt::WindingFill);
}

void PDFPageContentProcessor::operatorClipWinding()
{
    // The path clips after the operator, which paints it (ISO 32000-2, 8.5.4)
    m_currentPath.clippingFillRule = Qt::WindingFill;
}

void PDFPageContentProcessor::operatorClipEvenOdd()
{
    m_currentPath.clippingFillRule = Qt::OddEvenFill;
}

void PDFPageContentProcessor::operatorType3FontSetOffset(PDFReal wx, PDFReal wy)
{
    performSetCharWidth(wx, wy);
}

void PDFPageContentProcessor::operatorType3FontSetOffsetAndBB(PDFReal wx, PDFReal wy, PDFReal llx, PDFReal lly, PDFReal urx, PDFReal ury)
{
    // B147: the glyph bounding box of the glyph (9.6.5, Table 111: llx lly urx ury in the glyph space)
    m_type3GlyphBox = QRectF(QPointF(llx, lly), QPointF(urx, ury)).normalized();

    // 8.6.8: the glyph is only a shape, its color operators are ignored from now on
    if (!m_type3GlyphStack.empty())
    {
        m_isType3GlyphUncolored = true;
    }
    performSetCacheDevice(wx, wy, llx, lly, urx, ury);
}

void PDFPageContentProcessor::operatorColorSetStrokingColorSpace(PDFPageContentProcessor::PDFOperandName name)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    PDFColorSpacePointer colorSpace = getColorSpaceByName(name.name);
    if (colorSpace)
    {
        // We must also set default color (it can depend on the color space)
        m_graphicState.setStrokeColorSpace(colorSpace);
        const auto [color, originalColor] = getInitialColor(colorSpace.data(), name.name);
        m_graphicState.setStrokeColor(color, originalColor);
        updateGraphicState();
        checkStrokingColor();
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color space."));
    }
}

void PDFPageContentProcessor::operatorColorSetFillingColorSpace(PDFOperandName name)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    PDFColorSpacePointer colorSpace = getColorSpaceByName(name.name);
    if (colorSpace)
    {
        // We must also set default color (it can depend on the color space)
        m_graphicState.setFillColorSpace(colorSpace);
        const auto [color, originalColor] = getInitialColor(colorSpace.data(), name.name);
        m_graphicState.setFillColor(color, originalColor);
        updateGraphicState();
        checkFillingColor();
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color space."));
    }
}

void PDFPageContentProcessor::operatorColorSetStrokingColor()
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    const PDFAbstractColorSpace* colorSpace = m_graphicState.getStrokeColorSpace();
    const size_t colorSpaceComponentCount = colorSpace->getColorComponentCount();
    const size_t operandCount = m_operands.size();

    if (operandCount == colorSpaceComponentCount)
    {
        PDFColor color;
        for (size_t i = 0; i < operandCount; ++i)
        {
            color.push_back(readOperand<PDFReal>(i));
        }
        m_graphicState.setStrokeColor(colorSpace->getColor(color, m_CMS, m_graphicState.getRenderingIntent(), this), color);
        updateGraphicState();
        checkStrokingColor();
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color component count. Provided %1, required %2.").arg(operandCount).arg(colorSpaceComponentCount));
    }
}

void PDFPageContentProcessor::operatorColorSetStrokingColorN()
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    // In our implementation, operator 'SC' can also set color using all color spaces
    // PDF reference 1.7 allows here Pattern, Separation, DeviceN and ICCBased color spaces here,
    // but default operator can use them (with exception of Pattern color space). For pattern color space,
    // we treat this differently.
    const PDFAbstractColorSpace* colorSpace = m_graphicState.getStrokeColorSpace();
    if (const PDFPatternColorSpace* patternColorSpace = colorSpace->asPatternColorSpace())
    {
        const size_t operandCount = m_operands.size();
        if (operandCount > 0)
        {
            PDFColorSpacePointer uncoloredColorSpace = patternColorSpace->getUncoloredPatternColorSpace();
            const size_t componentCount = operandCount - 1;
            if (componentCount > PDFColor::MAXIMUM_SIZE)
            {
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color component count. Provided %1, the maximum is %2.").arg(componentCount).arg(PDFColor::MAXIMUM_SIZE));
            }

            PDFColor uncoloredPatternColor;
            for (size_t i = 0; i < componentCount; ++i)
            {
                uncoloredPatternColor.push_back(readOperand<PDFReal>(i));
            }

            PDFOperandName name = readOperand<PDFOperandName>(operandCount - 1);
            if (m_patternDictionary && m_patternDictionary->hasKey(name.name))
            {
                // Create the pattern
                PDFPatternPtr pattern = PDFPattern::createPattern(m_colorSpaceDictionary, m_document, m_iccProfileCache, m_patternDictionary->get(name.name), m_CMS, m_graphicState.getRenderingIntent(), this);
                const PDFObject& patternObject = m_patternDictionary->get(name.name);
                m_graphicState.setStrokePatternReference(patternObject.isReference() ? patternObject.getReference() : PDFObjectReference());
                m_graphicState.setStrokePatternSource(std::make_shared<const PDFPatternSource>(PDFPatternSource{ getPatternBaseMatrix(), getContentInitialState(), m_colorSpaceDictionary }));
                m_graphicState.setStrokeColorSpace(PDFColorSpacePointer(new PDFPatternColorSpace(qMove(pattern), qMove(uncoloredColorSpace), qMove(uncoloredPatternColor))));
                updateGraphicState();
                return;
            }

            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid pattern for Pattern color space."));
        }
        else
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid pattern for Pattern color space."));
        }
    }
    else
    {
        operatorColorSetStrokingColor();
    }
}

void PDFPageContentProcessor::operatorColorSetFillingColor()
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    const PDFAbstractColorSpace* colorSpace = m_graphicState.getFillColorSpace();
    const size_t colorSpaceComponentCount = colorSpace->getColorComponentCount();
    const size_t operandCount = m_operands.size();

    if (operandCount == colorSpaceComponentCount)
    {
        PDFColor color;
        for (size_t i = 0; i < operandCount; ++i)
        {
            color.push_back(readOperand<PDFReal>(i));
        }
        m_graphicState.setFillColor(colorSpace->getColor(color, m_CMS, m_graphicState.getRenderingIntent(), this), color);
        updateGraphicState();
        checkFillingColor();
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color component count. Provided %1, required %2.").arg(operandCount).arg(colorSpaceComponentCount));
    }
}

void PDFPageContentProcessor::operatorColorSetFillingColorN()
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    // In our implementation, operator 'sc' can also set color using all color spaces
    // PDF reference 1.7 allows here Pattern, Separation, DeviceN and ICCBased color spaces here,
    // but default operator can use them (with exception of Pattern color space). For pattern color space,
    // we treat this differently.
    const PDFAbstractColorSpace* colorSpace = m_graphicState.getFillColorSpace();
    if (const PDFPatternColorSpace* patternColorSpace = colorSpace->asPatternColorSpace())
    {
        const size_t operandCount = m_operands.size();
        if (operandCount > 0)
        {
            PDFColorSpacePointer uncoloredColorSpace = patternColorSpace->getUncoloredPatternColorSpace();
            const size_t componentCount = operandCount - 1;
            if (componentCount > PDFColor::MAXIMUM_SIZE)
            {
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color component count. Provided %1, the maximum is %2.").arg(componentCount).arg(PDFColor::MAXIMUM_SIZE));
            }

            PDFColor uncoloredPatternColor;
            for (size_t i = 0; i < componentCount; ++i)
            {
                uncoloredPatternColor.push_back(readOperand<PDFReal>(i));
            }

            PDFOperandName name = readOperand<PDFOperandName>(operandCount - 1);
            if (m_patternDictionary && m_patternDictionary->hasKey(name.name))
            {
                // Create the pattern
                PDFPatternPtr pattern = PDFPattern::createPattern(m_colorSpaceDictionary, m_document, m_iccProfileCache, m_patternDictionary->get(name.name), m_CMS, m_graphicState.getRenderingIntent(), this);
                const PDFObject& patternObject = m_patternDictionary->get(name.name);
                m_graphicState.setFillPatternReference(patternObject.isReference() ? patternObject.getReference() : PDFObjectReference());
                m_graphicState.setFillPatternSource(std::make_shared<const PDFPatternSource>(PDFPatternSource{ getPatternBaseMatrix(), getContentInitialState(), m_colorSpaceDictionary }));
                m_graphicState.setFillColorSpace(QSharedPointer<PDFAbstractColorSpace>(new PDFPatternColorSpace(qMove(pattern), qMove(uncoloredColorSpace), qMove(uncoloredPatternColor))));
                updateGraphicState();
                return;
            }

            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid pattern for Pattern color space."));
        }
        else
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid pattern for Pattern color space."));
        }
    }
    else
    {
        operatorColorSetFillingColor();
    }
}

void PDFPageContentProcessor::operatorColorSetDeviceGrayStroking(PDFReal gray)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    m_graphicState.setStrokeColorSpace(getDeviceColorSpace(DeviceColorSpace::Gray));
    m_graphicState.setStrokeColor(getColorFromColorSpace(m_graphicState.getStrokeColorSpace(), gray), PDFColor(PDFColorComponent(gray)));
    updateGraphicState();
    checkStrokingColor();
}

void PDFPageContentProcessor::operatorColorSetDeviceGrayFilling(PDFReal gray)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    m_graphicState.setFillColorSpace(getDeviceColorSpace(DeviceColorSpace::Gray));
    m_graphicState.setFillColor(getColorFromColorSpace(m_graphicState.getFillColorSpace(), gray), PDFColor(PDFColorComponent(gray)));
    updateGraphicState();
    checkFillingColor();
}

void PDFPageContentProcessor::operatorColorSetDeviceRGBStroking(PDFReal r, PDFReal g, PDFReal b)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    m_graphicState.setStrokeColorSpace(getDeviceColorSpace(DeviceColorSpace::RGB));
    m_graphicState.setStrokeColor(getColorFromColorSpace(m_graphicState.getStrokeColorSpace(), r, g, b), PDFColor(PDFColorComponent(r), PDFColorComponent(g), PDFColorComponent(b)));
    updateGraphicState();
    checkStrokingColor();
}

void PDFPageContentProcessor::operatorColorSetDeviceRGBFilling(PDFReal r, PDFReal g, PDFReal b)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    m_graphicState.setFillColorSpace(getDeviceColorSpace(DeviceColorSpace::RGB));
    m_graphicState.setFillColor(getColorFromColorSpace(m_graphicState.getFillColorSpace(), r, g, b), PDFColor(PDFColorComponent(r), PDFColorComponent(g), PDFColorComponent(b)));
    updateGraphicState();
    checkFillingColor();
}

void PDFPageContentProcessor::operatorColorSetDeviceCMYKStroking(PDFReal c, PDFReal m, PDFReal y, PDFReal k)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    m_graphicState.setStrokeColorSpace(getDeviceColorSpace(DeviceColorSpace::CMYK));
    m_graphicState.setStrokeColor(getColorFromColorSpace(m_graphicState.getStrokeColorSpace(), c, m, y, k), PDFColor(PDFColorComponent(c), PDFColorComponent(m), PDFColorComponent(y), PDFColorComponent(k)));
    updateGraphicState();
    checkStrokingColor();
}

void PDFPageContentProcessor::operatorColorSetDeviceCMYKFilling(PDFReal c, PDFReal m, PDFReal y, PDFReal k)
{
    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    m_graphicState.setFillColorSpace(getDeviceColorSpace(DeviceColorSpace::CMYK));
    m_graphicState.setFillColor(getColorFromColorSpace(m_graphicState.getFillColorSpace(), c, m, y, k), PDFColor(PDFColorComponent(c), PDFColorComponent(m), PDFColorComponent(y), PDFColorComponent(k)));
    updateGraphicState();
    checkFillingColor();
}

void PDFPageContentProcessor::operatorTextBegin()
{
    performTextBegin(ProcessOrder::BeforeOperation);
    m_graphicState.setTextMatrix(QTransform());
    m_graphicState.setTextLineMatrix(QTransform());
    updateGraphicState();

    ++m_textBeginEndState;

    if (m_textBeginEndState > 1)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Text object already started."));
    }

    performTextBegin(ProcessOrder::AfterOperation);
}

void PDFPageContentProcessor::operatorTextEnd()
{
    // An ET without an open text object ends nothing: it fails and the counter stays, where it is,
    // so the text objects after it are whole (a counter below zero made every later ET of the same
    // content fail)
    if (m_textBeginEndState <= 0)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Text object ended more than once."));
    }
    --m_textBeginEndState;

    performTextEnd(ProcessOrder::BeforeOperation);
    if (!m_textClippingPath.isEmpty())
    {
        // ISO 32000-2, 9.3.6: the glyphs are subpaths of one path, which has the nonzero rule
        QPainterPath clippingPath = m_graphicState.getCurrentTransformationMatrix().inverted().map(std::exchange(m_textClippingPath, QPainterPath()));
        clippingPath.setFillRule(Qt::WindingFill);
        limitClippingArea(clippingPath.controlPointRect());
        performTextClipping(clippingPath, clippingPath.fillRule());
    }
    performTextEnd(ProcessOrder::AfterOperation);

    // The text matrix and the text line matrix exist only inside the text object,
    // so discard them. Otherwise the matrices of this text object would be visible
    // in the graphic state until the next BT operator. The reset is not a change
    // of the graphic state for the consumers, so the state flags are preserved.
    PDFPageContentProcessorState::StateFlags stateFlags = m_graphicState.getStateFlags();
    m_graphicState.setTextMatrix(QTransform());
    m_graphicState.setTextLineMatrix(QTransform());
    m_graphicState.setStateFlags(stateFlags);
}

void PDFPageContentProcessor::operatorTextSetCharacterSpacing(PDFReal charSpacing)
{
    m_graphicState.setTextCharacterSpacing(charSpacing);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextSetWordSpacing(PDFReal wordSpacing)
{
    m_graphicState.setTextWordSpacing(wordSpacing);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextSetHorizontalScale(PDFReal horizontalScaling)
{
    // We disable horizontal scaling to less than 1%
    if (horizontalScaling >= 0.0 && horizontalScaling < 1.0)
    {
        horizontalScaling = 1.0;
    }
    if (horizontalScaling < 0.0 && horizontalScaling > -1.0)
    {
        horizontalScaling = -1.0;
    }

    m_graphicState.setTextHorizontalScaling(horizontalScaling);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextSetLeading(PDFReal leading)
{
    m_graphicState.setTextLeading(leading);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextSetFontAndFontSize(PDFOperandName fontName, PDFReal fontSize)
{
    if (isTextIgnored())
    {
        return;
    }

    if (m_fontDictionary)
    {
        if (m_fontDictionary->hasKey(fontName.name))
        {
            try
            {
                PDFFontPointer font = m_fontCache->getFont(m_fontDictionary->get(fontName.name), fontName.name);
                if (font && font->getFontType() == FontType::Type3)
                {
                    rememberType3FontBox(font, m_fontDictionary->get(fontName.name));
                }

                m_graphicState.setTextFont(qMove(font));
                m_graphicState.setTextFontSize(fontSize);
                updateGraphicState();
            }
            catch (const PDFException&)
            {
                m_graphicState.setTextFont(nullptr);
                m_graphicState.setTextFontSize(fontSize);
                updateGraphicState();
                throw;
            }
        }
        else
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Font '%1' not found in font dictionary.").arg(QString::fromLatin1(fontName.name)));
        }
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid font dictionary."));
    }
}

void PDFPageContentProcessor::operatorTextSetRenderMode(PDFInteger mode)
{
    mode = qBound<PDFInteger>(PDFInteger(0), mode, PDFInteger(7));
    m_graphicState.setTextRenderingMode(static_cast<TextRenderingMode>(mode));
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextSetRise(PDFReal rise)
{
    m_graphicState.setTextRise(rise);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextMoveByOffset(PDFReal t_x, PDFReal t_y)
{
    const QTransform& textLineMatrix = m_graphicState.getTextLineMatrix();
    QTransform transformedMatrix = QTransform(1, 0, 0, 1, t_x, t_y) * textLineMatrix;

    m_graphicState.setTextMatrix(transformedMatrix);
    m_graphicState.setTextLineMatrix(transformedMatrix);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextSetLeadingAndMoveByOffset(PDFReal t_x, PDFReal t_y)
{
    // Update of graphic state is
    m_graphicState.setTextLeading(-t_y);
    operatorTextMoveByOffset(t_x, t_y);
}

void PDFPageContentProcessor::operatorTextSetMatrix(PDFReal a, PDFReal b, PDFReal c, PDFReal d, PDFReal e, PDFReal f)
{
    // We will comment following equation:
    //  Adobe PDF Reference 1.7 says, that we have this transformation using coefficient a, b, c, d, e and f:
    //                             [ a, b, 0 ]
    //  [x', y', 1] = [ x, y, 1] * [ c, d, 0 ]
    //                             [ e, f, 1 ]
    // If we transpose this equation (we want this, because Qt uses transposed matrices (QTransform).
    // So, we will get following result:
    //
    // [ x' ]   [ a, c, e]    [ x ]
    // [ y' ] = [ b, d, f] *  [ y ]
    // [ 1  ]   [ 0, 0, 1]    [ 1 ]
    //
    // So, it is obvious, than we will have following coefficients:
    //  m_11 = a, m_21 = c, dx = e
    //  m_12 = b, m_22 = d, dy = f
    //
    // We must also check, that matrix is invertible. If it is not, then we will throw exception
    // to avoid errors later (for some operations, we assume matrix is invertible).

    QTransform matrix(a, b, c, d, e, f);

    m_graphicState.setTextMatrix(matrix);
    m_graphicState.setTextLineMatrix(matrix);
    updateGraphicState();
}

void PDFPageContentProcessor::operatorTextMoveByLeading()
{
    operatorTextMoveByOffset(0.0, -m_graphicState.getTextLeading());
}

void PDFPageContentProcessor::operatorTextShowTextString(PDFOperandString text)
{
    if (isTextIgnored())
    {
        return;
    }

    if (m_graphicState.getTextFont())
    {
        // Get the realized font. Font is held, until the text is drawn: text sequence
        // refers to the outlines of its glyphs, and the font can be removed from the font
        // cache meanwhile (for example, by a pattern, which draws a text).
        const PDFRealizedFontPointer realizedFont = getRealizedFont();
        if (!realizedFont)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid font, text can't be printed."));
        }

        TextSequence textSequence;

        // We use simple heuristic to ensure reallocation doesn't occur too often
        textSequence.items.reserve(m_operands.size());
        realizedFont->fillTextSequence(text.string, textSequence, this);
        drawText(realizedFont, textSequence);
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid font, text can't be printed."));
    }
}

void PDFPageContentProcessor::operatorTextShowTextIndividualSpacing()
{
    if (isTextIgnored())
    {
        return;
    }

    // Operand stack must be of this form [ ... text, number, text, number, number, text ... ]. We check it.

    if (m_operands.size() < 2)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid parameters of text operator with individual character spacing."));
    }

    // Now, we have at least 2 arguments. Check we have an array
    if (m_operands[0].type != PDFLexicalAnalyzer::TokenType::ArrayStart ||
        m_operands[m_operands.size() - 1].type != PDFLexicalAnalyzer::TokenType::ArrayEnd)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid line dash pattern."));
    }

    if (m_graphicState.getTextFont())
    {
        TextSequence textSequence;

        // We use simple heuristic to ensure reallocation doesn't occur too often
        textSequence.items.reserve(m_operands.size() * 4);

        // Get the realized font. Font is held, until the text is drawn: text sequence
        // refers to the outlines of its glyphs, and the font can be removed from the font
        // cache meanwhile (for example, by a pattern, which draws a text).
        const PDFRealizedFontPointer realizedFont = getRealizedFont();
        if (!realizedFont)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid font, text can't be printed."));
        }

        for (size_t i = 1, lastIndex = m_operands.size() - 1; i < lastIndex; ++i)
        {
            switch (m_operands[i].type)
            {
                case PDFLexicalAnalyzer::TokenType::Integer:
                {
                    textSequence.items.push_back(TextSequenceItem(m_operands[i].data.value<PDFInteger>()));
                    break;
                }

                case PDFLexicalAnalyzer::TokenType::Real:
                {
                    textSequence.items.push_back(TextSequenceItem(m_operands[i].data.value<PDFReal>()));
                    break;
                }

                case PDFLexicalAnalyzer::TokenType::String:
                {
                    realizedFont->fillTextSequence(m_operands[i].data.toByteArray(), textSequence, this);
                    break;
                }

                default:
                {
                    // Error - we have operand of different type
                    throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid operand of text show operator."));
                }
            }
        }

        drawText(realizedFont, textSequence);
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid font, text can't be printed."));
    }
}

void PDFPageContentProcessor::operatorTextNextLineShowText(PDFOperandString text)
{
    operatorTextMoveByLeading();
    operatorTextShowTextString(qMove(text));
}

void PDFPageContentProcessor::operatorTextSetSpacingAndShowText(PDFReal t_w, PDFReal t_c, PDFOperandString text)
{
    m_graphicState.setTextWordSpacing(t_w);
    m_graphicState.setTextCharacterSpacing(t_c);
    updateGraphicState();

    operatorTextNextLineShowText(qMove(text));
}

void PDFPageContentProcessor::operatorShadingPaintShape(PDFPageContentProcessor::PDFOperandName name)
{
    if (isContentKindSuppressed(ContentKind::Shading))
    {
        // Shadings are suppressed
        return;
    }

    if (isColorOperatorsIgnored())
    {
        reportWarningAboutColorOperatorsInUTP();
        return;
    }

    QTransform matrix = getCurrentWorldMatrix();
    PDFPageContentProcessorStateGuard guard(this);
    PDFTemporaryValueChange guard2(&m_patternBaseMatrix, matrix);

    if (!m_shadingDictionary)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Shading '%1' not found.").arg(QString::fromLatin1(name.name)));
    }

    const PDFObject& shadingObject = m_shadingDictionary->get(name.name);
    PDFPatternPtr pattern = PDFPattern::createShadingPattern(m_colorSpaceDictionary, m_document, m_iccProfileCache, shadingObject, QTransform(), PDFObject(), m_CMS, m_graphicState.getRenderingIntent(), this, true);
    if (performShadingPainting(pattern, shadingObject.isReference() ? shadingObject.getReference() : PDFObjectReference()))
    {
        return;
    }

    // We will do a trick: we will set current fill color space, and then paint
    // bounding rectangle in the color pattern.
    m_graphicState.setFillColorSpace(PDFColorSpacePointer(new PDFPatternColorSpace(qMove(pattern), nullptr, PDFColor())));
    updateGraphicState();

    Q_ASSERT(matrix.isInvertible());
    QTransform inverted = matrix.inverted();

    QPainterPath deviceBoundingRectPath;
    deviceBoundingRectPath.addRect(m_pageBoundingRectDeviceSpace);
    QPainterPath boundingRectPath = inverted.map(deviceBoundingRectPath);

    processPathPainting(boundingRectPath, false, true, false, boundingRectPath.fillRule());
}

void PDFPageContentProcessor::paintXObjectImage(const PDFStream* stream, PDFObjectReference reference)
{
    if (isContentKindSuppressed(ContentKind::Images))
    {
        // Images are suppressed
        return;
    }

    if (!isOriginalImageRequired(stream, reference))
    {
        return;
    }

    PDFColorSpacePointer colorSpace;

    const PDFDictionary* streamDictionary = stream->getDictionary();
    if (streamDictionary->hasKey("ColorSpace"))
    {
        const PDFObject& colorSpaceObject = m_document->getObject(streamDictionary->get("ColorSpace"));
        if (colorSpaceObject.isName() || colorSpaceObject.isArray())
        {
            colorSpace = PDFAbstractColorSpace::createColorSpace(m_colorSpaceDictionary, m_document, m_iccProfileCache, colorSpaceObject);
        }
        else if (!colorSpaceObject.isNull())
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid color space of the image."));
        }
    }

    PDFImage pdfImage = PDFImage::createImage(m_document, stream, qMove(colorSpace), false, m_graphicState.getRenderingIntent(), this);

    if (!performOriginalImagePainting(pdfImage, stream, reference))
    {
        // ISO 32000-2, 8.6.6.4: an image in the color space /None (or a stencil mask painted by it) has no effect
        const bool isStencilMask = pdfImage.getImageData().getMaskingType() == PDFImageData::MaskingType::ImageMask;
        if (isNoneColorSpace(isStencilMask ? m_graphicState.getFillColorSpace() : pdfImage.getColorSpace().data()))
        {
            return;
        }

        QImage image = pdfImage.getImage(m_CMS, this, m_operationControl);

        if (!isProcessingCanceled())
        {
            if (image.format() == QImage::Format_Alpha8)
            {
                if (m_graphicState.getFillColorSpace()->asPatternColorSpace())
                {
                    // 8.9.6.2: the stencil mask is painted by the pattern as a path of its shape would be
                    if (!isContentSuppressed())
                    {
                        processStencilMaskPainting(qMove(image));
                    }
                    return;
                }

                QSize size = image.size();
                QImage unmaskedImage(size, QImage::Format_ARGB32_Premultiplied);
                unmaskedImage.fill(m_graphicState.getFillColor());
                unmaskedImage.setAlphaChannel(image);
                image = qMove(unmaskedImage);
            }

            if (!image.isNull())
            {
                if (PDFImage::canBeConvertedToMonochromatic(image))
                {
                    image.convertTo(QImage::Format_Mono);
                }

                performImagePainting(image);
            }
            else
            {
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't decode the image."));
            }
        }
    }
}

void PDFPageContentProcessor::processStencilMaskPainting(QImage mask)
{
    if (isContentKindSuppressed(ContentKind::Shapes))
    {
        return;
    }

    std::optional<QPainterPath> path = createStencilMaskPath(mask);
    if (!path && performPatternStencilMaskPainting(mask))
    {
        return;
    }

    while (!path)
    {
        // Noise, or a very large mask: the details are lost
        mask = mask.scaled(qMax(1, mask.width() / 2), qMax(1, mask.height() / 2), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Alpha8);
        path = createStencilMaskPath(mask);
    }

    const PDFPatternColorSpace* patternColorSpace = m_graphicState.getFillColorSpace()->asPatternColorSpace();
    if (patternColorSpace && !path->isEmpty())
    {
        // The mask is an image, its samples are not widened
        processPatternPainting(patternColorSpace, *path, false, false);
        performFinishPathPainting();
    }
}

void PDFPageContentProcessor::processStencilMaskPattern()
{
    // Only the visible part of the mask: the coordinates of a magnified mask can be larger than those of a painter
    const QRectF visibleArea = getCurrentWorldMatrix().inverted().mapRect(getVisibleArea());
    const QRectF area = PDFPageContentProcessorHelper::getCommonArea(QRectF(0.0, 0.0, 1.0, 1.0), visibleArea);
    const PDFPatternColorSpace* patternColorSpace = m_graphicState.getFillColorSpace()->asPatternColorSpace();
    if (!area.isValid() || !patternColorSpace)
    {
        return;
    }

    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    path.addRect(area);
    processPatternPainting(patternColorSpace, path, false, false);
}

std::optional<QPainterPath> PDFPageContentProcessor::createStencilMaskPath(const QImage& mask)
{
    // The rows of a mask are divided into runs of painted samples. A run of the same columns in the next rows
    // extends the first one. The rectangles do not overlap and have the same orientation, so there are no
    // edges between them, when they are filled as one path.
    struct Run
    {
        int left = 0;       ///< The first column
        int right = 0;      ///< After the last column
        int firstRow = 0;
    };

    QPainterPath path;
    path.setFillRule(Qt::WindingFill);

    const PDFReal width = mask.width();
    const PDFReal height = mask.height();
    size_t runCount = 0;

    // The mask is in the unit square, its first row is at the top (ISO 32000-2, 8.9.4)
    auto addRun = [&](const Run& run, int endRow)
    {
        path.addRect(QRectF(QPointF(run.left / width, 1.0 - endRow / height), QPointF(run.right / width, 1.0 - run.firstRow / height)));
        ++runCount;
    };

    std::vector<Run> previousRuns;
    std::vector<Run> currentRuns;
    for (int row = 0; row <= mask.height(); ++row)
    {
        currentRuns.clear();
        if (row < mask.height())
        {
            const uchar* line = mask.constScanLine(row);
            for (int column = 0; column < mask.width();)
            {
                const int left = column;
                while (column < mask.width() && line[column] >= 128)
                {
                    ++column;
                }
                if (column > left)
                {
                    currentRuns.push_back(Run{ left, column, row });
                }
                else
                {
                    ++column;
                }
            }
        }

        // Both lists are sorted by the columns
        auto it = currentRuns.begin();
        for (const Run& run : previousRuns)
        {
            while (it != currentRuns.end() && it->left < run.left)
            {
                ++it;
            }
            if (it != currentRuns.end() && it->left == run.left && it->right == run.right)
            {
                it->firstRow = run.firstRow;
            }
            else
            {
                addRun(run, row);
            }
        }
        std::swap(previousRuns, currentRuns);

        if (runCount > MAXIMUM_STENCIL_MASK_RUNS)
        {
            return std::nullopt;
        }
    }

    return path;
}

void PDFPageContentProcessor::reportWarningAboutColorOperatorsInUTP()
{
    if (m_drawingUncoloredTilingPatternState == 0)
    {
        reportRenderErrorOnce(RenderErrorType::Warning, PDFTranslationContext::tr("Color operators are not allowed in a glyph of a Type 3 font, which begins with d1."));
        return;
    }

    reportRenderErrorOnce(RenderErrorType::Warning, PDFTranslationContext::tr("Color operators are not allowed in uncolored tilling pattern."));
}

void PDFPageContentProcessor::processForm(const PDFStream* stream)
{
    processFormStream(stream, m_document->getObject(stream->getDictionary()->get("Group")));
}

void PDFPageContentProcessor::processFormStream(const PDFStream* stream, const PDFObject& transparencyGroup)
{
    if (isContentKindSuppressed(ContentKind::Forms))
    {
        // Process of forms is suppressed
        return;
    }

    PDFDocumentDataLoaderDecorator loader(getDocument());
    const PDFDictionary* streamDictionary = stream->getDictionary();

    // Read the bounding rectangle, if it is present. A rectangle, which cannot be read, is replaced by the
    // default one, which has a negative size - the size of a rectangle, which is read, is never negative.
    std::optional<QRectF> boundingBox = loader.readRectangle(streamDictionary->get("BBox"), QRectF(0.0, 0.0, -1.0, -1.0));
    if (boundingBox->width() < 0.0)
    {
        boundingBox = std::nullopt;
    }

    // Read the transformation matrix, if it is present
    QTransform transformationMatrix = loader.readMatrixFromDictionary(streamDictionary, "Matrix", QTransform());

    // Read the dictionary content
    QByteArray content = m_document->getDecodedStream(stream);

    // Read resources
    PDFObject resources = m_document->getObject(streamDictionary->get("Resources"));

    // Form structural parent key
    const PDFInteger formStructuralParentKey = loader.readIntegerFromDictionary(streamDictionary, "StructParent", m_structuralParentKey);

    processBoundedForm(transformationMatrix, boundingBox, resources, transparencyGroup, content, formStructuralParentKey);
}

void PDFPageContentProcessor::operatorPaintXObject(PDFOperandName name)
{
    // We want to have empty operands, when we are invoking forms
    m_operands.clear();

    if (m_xobjectDictionary)
    {
        const PDFObject& entry = m_xobjectDictionary->get(name.name);
        PDFObjectReference reference;
        if (entry.isReference())
        {
            reference = entry.getReference();
        }

        const PDFObject& object = m_document->getObject(entry);
        if (object.isStream())
        {
            const PDFStream* stream = object.getStream();
            const PDFDictionary* streamDictionary = stream->getDictionary();

            // According to the specification, XObjects are skipped entirely, as no operator was invoked.
            if (streamDictionary->hasKey("OC"))
            {
                const PDFObject& optionalContentObject = streamDictionary->get("OC");
                if (optionalContentObject.isReference())
                {
                    if (isContentSuppressedByOC(optionalContentObject.getReference()))
                    {
                        return;
                    }
                }
                else
                {
                    throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Reference to optional content expected."));
                }
            }

            PDFDocumentDataLoaderDecorator loader(m_document);
            QByteArray subtype = loader.readNameFromDictionary(streamDictionary, "Subtype");
            if (subtype == "Image")
            {
                paintXObjectImage(stream, reference);
            }
            else if (subtype == "Form")
            {
                PDFInteger formType = loader.readIntegerFromDictionary(streamDictionary, "FormType", 1);
                if (formType != 1)
                {
                    throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Form of type %1 not supported.").arg(formType));
                }

                // Only the refused form is skipped, nothing of the graphic state has changed
                // yet. A hostile document repeats it many times: it is reported once.
                if (reference.isValid() && std::find(m_formStack.cbegin(), m_formStack.cend(), reference) != m_formStack.cend())
                {
                    reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Form XObject draws itself, it was not painted again."));
                    return;
                }
                if (m_formStack.size() >= MAXIMUM_FORM_NESTING)
                {
                    reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Form XObjects are nested too deeply, the innermost form was not painted."));
                    return;
                }

                // The stack is restored also by an exception of the form
                class FormStackGuard
                {
                public:
                    FormStackGuard(std::vector<PDFObjectReference>* stack, PDFObjectReference reference) : m_stack(stack) { m_stack->push_back(reference); }
                    ~FormStackGuard() { m_stack->pop_back(); }

                private:
                    std::vector<PDFObjectReference>* m_stack;
                };
                FormStackGuard formStackGuard(&m_formStack, reference);

                // The inline images of the form are counted in the content of the form (R4-8)
                PDFTemporaryValueChange ownerGuard(&m_contentStreamOwner, reference);
                PDFTemporaryValueChange counterGuard(&m_inlineImageCounter, PDFInteger(0));
                processForm(stream);
            }
            else
            {
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Unknown XObject type '%1'.").arg(QString::fromLatin1(subtype)));
            }
        }
        else
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid format of XObject. Dictionary expected."));
        }
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("XObject resource dictionary not found."));
    }
}

void PDFPageContentProcessor::operatorMarkedContentPoint(PDFOperandName name)
{
    performMarkedContentPoint(name.name, PDFObject());
}

void PDFPageContentProcessor::operatorMarkedContentPointWithProperties(PDFOperandName name, PDFObject properties)
{
    performMarkedContentPoint(name.name, properties);
}

void PDFPageContentProcessor::operatorMarkedContentBegin(PDFOperandName name)
{
    operatorMarkedContentBeginWithProperties(qMove(name), PDFObject());
}

void PDFPageContentProcessor::operatorMarkedContentBeginWithProperties(PDFOperandName name, PDFObject properties)
{
    // Handle the optional content
    if (name.name == "OC")
    {
        PDFObjectReference ocg;
        if (m_propertiesDictionary && properties.isName())
        {
            const PDFObject& ocgObject = m_propertiesDictionary->get(properties.getString());
            if (ocgObject.isReference())
            {
                ocg = ocgObject.getReference();
            }
        }

        m_markedContentStack.emplace_back(name.name, MarkedContentKind::OptionalContent, isContentSuppressedByOC(ocg));
    }
    else
    {
        m_markedContentStack.emplace_back(name.name, MarkedContentKind::Other, false);
    }

    performMarkedContentBegin(name.name, properties);
}

void PDFPageContentProcessor::operatorMarkedContentEnd()
{
    if (m_markedContentStack.empty())
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Mismatched begin/end of marked content."));
    }

    m_markedContentStack.pop_back();
    performMarkedContentEnd();
}

void PDFPageContentProcessor::operatorCompatibilityBegin()
{
    ++m_compatibilityBeginEndState;
}

void PDFPageContentProcessor::operatorCompatibilityEnd()
{
    if (--m_compatibilityBeginEndState < 0)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Compatibility operator begin/end mismatch."));
    }
}

void PDFPageContentProcessor::drawText(const PDFRealizedFontPointer& font, const TextSequence& textSequence)
{
    if (textSequence.items.empty())
    {
        // Do not display empty text
        return;
    }

    performProcessTextSequence(textSequence, ProcessOrder::BeforeOperation);

    if (font)
    {
        const bool isType3Font = m_graphicState.getTextFont()->getFontType() == FontType::Type3;
        const PDFReal fontSize = m_graphicState.getTextFontSize();
        const PDFReal horizontalScaling = m_graphicState.getTextHorizontalScaling() * 0.01; // Horizontal scaling is in percents
        const PDFReal characterSpacing = m_graphicState.getTextCharacterSpacing();
        const PDFReal wordSpacing = m_graphicState.getTextWordSpacing();
        const PDFReal textRise = m_graphicState.getTextRise();
        const TextRenderingMode textRenderingMode = m_graphicState.getTextRenderingMode();
        const bool fill = isTextRenderingModeFilled(textRenderingMode);
        const bool stroke = isTextRenderingModeStroked(textRenderingMode);
        const bool clipped = isTextRenderingModeClipped(textRenderingMode);

        // Detect horizontal writing system
        const bool isHorizontalWritingSystem = font->isHorizontalWritingSystem();

        // Calculate text rendering matrix
        const PDFReal fontFactor = (fontSize < 0.0) ? -1.0 : 1.0;
        QTransform adjustMatrix(horizontalScaling * fontFactor, 0.0, 0.0, fontFactor, 0.0, textRise);
        QTransform textMatrix = m_graphicState.getTextMatrix();

        if (!isType3Font)
        {
            const bool isType0Font = m_graphicState.getTextFont()->getFontType() == FontType::Type0;

            for (const TextSequenceItem& item : textSequence.items)
            {
                PDFReal displacementX = 0.0;
                PDFReal displacementY = 0.0;

                // The character and the word spacing of a character code. The word spacing
                // belongs to the single-byte character code 32 only (ISO 32000-2, 9.3.3): not to a
                // character, whose Unicode value is a space under another code, and never to a
                // code of more bytes of a Type 0 font.
                const PDFReal additionalAdvance = item.isWordSpace() ? wordSpacing + characterSpacing : characterSpacing;

                // A character code, which has a width, but no glyph in the font program, shows
                // nothing and moves the text as any other code: tx = (w0 * Tfs + Tc + Tw) * Th
                // (9.4.4). The item of a simple font has the advance of a glyph (w0 * Tfs), so it
                // goes the way of the glyphs; the item of a Type 0 font has the form of a number
                // of TJ (the negative width in thousandths) and gets its spacing there. A number
                // of TJ comes from no character code (codeLength 0) and gets no spacing.
                const bool isCodeWithoutGlyph = !item.isCharacter() && item.codeLength > 0;

                if (item.isCharacter() || (isCodeWithoutGlyph && !isType0Font))
                {
                    // First, compute the advance: tx = (w0 * Tfs + Tc + Tw) * Th in the horizontal and
                    // ty = w1 * Tfs + Tc + Tw in the vertical writing mode (ISO 32000-2, 9.4.4). The
                    // advance of the item is of the absolute font size, so it gets the sign of
                    // the size; the character and the word spacing are added as they are - a
                    // negative font size does not turn them (9.3.2, 9.3.3).
                    const PDFReal signedAdvance = item.advance * fontFactor;
                    QPointF advance = isHorizontalWritingSystem ? QPointF((signedAdvance + additionalAdvance) * horizontalScaling, 0)
                                                                : QPointF(0, signedAdvance + additionalAdvance);

                    // Then get the glyph outline and paint it. Outline is shared by the threads,
                    // which use the font, painter paths of the glyphs belong to this processor.
                    if (item.glyph)
                    {
                        const PDFGlyphOutline& glyphOutline = *item.glyph;

                        QTransform textRenderingMatrix = adjustMatrix * textMatrix;
                        QTransform toDeviceSpaceTransform = textRenderingMatrix * m_graphicState.getCurrentTransformationMatrix();

                        if (!glyphOutline.isEmpty() && !performGlyphPainting(glyphOutline, textRenderingMatrix, fill, stroke, clipped))
                        {
                            bool handledAsRealText = false;
                            if (fill && !stroke && isHorizontalWritingSystem && !item.character.isNull() &&
                                !getGraphicState()->getFillColorSpace()->asPatternColorSpace())
                            {
                                PDFRealTextDrawInfo realTextDrawInfo{ item.character, m_graphicState.getTextFont(), fontSize, textRenderingMatrix };
                                handledAsRealText = performTextCharacterDrawing(realTextDrawInfo);
                            }

                            // Transformation of the path of the glyph allocates memory, so the path is
                            // transformed only if it is going to be painted (it is not, for example, when only
                            // the text layout is created, or if the text is invisible). Conditions are the same
                            // as the conditions, for which the path painting does nothing.
                            if (!handledAsRealText && (stroke || fill) && !isContentSuppressed() && !isContentKindSuppressed(ContentKind::Text))
                            {
                                QPainterPath transformedGlyph = textRenderingMatrix.map(getGlyphPath(glyphOutline));
                                processPathPainting(transformedGlyph, stroke, fill, true, transformedGlyph.fillRule());
                            }

                            if (clipped)
                            {
                                // Clipping is enabled, we must transform to the device coordinates. The glyphs are only
                                // collected: they are subpaths of one path with the nonzero rule, see operatorTextEnd.
                                m_textClippingPath.addPath(toDeviceSpaceTransform.map(getGlyphPath(glyphOutline)));
                            }
                        }

                        if (!item.textCharacter.isNull())
                        {
                            // Output character: the character of the code for the text (the item
                            // has another one as the key of the glyph for the real text drawing above)
                            PDFTextCharacterInfo info;
                            info.character = item.textCharacter;
                            info.isVerticalWritingSystem = !isHorizontalWritingSystem;
                            info.advance = item.advance;
                            info.fontSize = fontSize;
                            info.outline = &glyphOutline;
                            info.matrix = toDeviceSpaceTransform;
                            performOutputCharacter(info);
                        }
                    }

                    displacementX = advance.x();
                    displacementY = advance.y();
                }
                else if (item.isAdvance())
                {
                    if (isHorizontalWritingSystem)
                    {
                        displacementX = -item.advance * 0.001 * fontSize * horizontalScaling;
                    }
                    else
                    {
                        displacementY = -item.advance * 0.001 * fontSize;
                    }

                    if (isCodeWithoutGlyph)
                    {
                        // A code of a Type 0 font without a glyph: the spacing as the spacing of
                        // a glyph above, never with the sign of the font size
                        if (isHorizontalWritingSystem)
                        {
                            displacementX += additionalAdvance * horizontalScaling;
                        }
                        else
                        {
                            displacementY += additionalAdvance;
                        }
                    }
                }

                textMatrix.translate(displacementX, displacementY);
            }
        }
        else
        {
            // Type 3 Font

            Q_ASSERT(dynamic_cast<const PDFType3Font*>(m_graphicState.getTextFont().get()));
            const PDFType3Font* parentFont = static_cast<const PDFType3Font*>(m_graphicState.getTextFont().get());

            QTransform fontMatrix = parentFont->getFontMatrix();
            if (!fontMatrix.isInvertible())
            {
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Type 3 font matrix is not invertible."));
            }

            PDFPageContentProcessorStateGuard guard(this);

            PDFObject resources = parentFont->getResources();
            if (!resources.isNull())
            {
                initDictionaries(resources);
            }
            else
            {
                // Table 110 names the page; the content showing the text first, the page as
                // the fallback (NOTES.txt 7.8.3)
                initInheritedDictionaries();
            }

            // The text rendering matrix of 9.4.4 scales the text space by the font size for every
            // font type: [Tfs * Th 0 0 Tfs 0 Trise]. A negative size mirrors the glyphs of a Type 3
            // font in both axes and they advance to the left, as the glyphs of the other fonts.
            // (The matrix of the other fonts has only the sign of the size: their outlines and
            // advances are made for its absolute value. That sign must not be applied here once
            // more, or it is lost.)
            adjustMatrix = QTransform(fontSize * horizontalScaling, 0.0, 0.0, fontSize, 0.0, textRise);
            QTransform fontAdjustedMatrix = fontMatrix * adjustMatrix;

            for (const TextSequenceItem& item : textSequence.items)
            {
                // First, compute horizontal advance

                // A character code (codeLength 1) has its width of /Widths in the glyph space,
                // whether it has a glyph procedure or not (a code without a procedure shows
                // nothing and moves the text as any other code); a number of TJ (codeLength 0) is
                // in thousandths of the text space unit
                const bool isCharacterCode = item.codeLength > 0;

                qreal displacementX = 0.0;
                if (!isCharacterCode)
                {
                    displacementX = -item.advance * 0.001 * fontSize * horizontalScaling;
                }
                else if (item.advance != 0.0)
                {
                    qreal ry = 0.0;
                    fontAdjustedMatrix.map(item.advance, 0.0, &displacementX, &ry);
                }

                if (isCharacterCode)
                {
                    // The character and the word spacing apply to a Type 3 font as to any simple
                    // font (ISO 32000-2, 9.3.2, 9.3.3, 9.4.4): tx = (w0 * Tfs + Tc + Tw) * Th, the
                    // word spacing for the single-byte character code 32 only
                    displacementX += (characterSpacing + (item.isWordSpace() ? wordSpacing : 0.0)) * horizontalScaling;
                }

                // A glyph procedure, which shows a glyph of a Type 3 font (its own font too, also
                // through other glyphs), would never end: a procedure being processed is not
                // processed again and the procedures are nested at most MAXIMUM_TYPE3_GLYPH_NESTING
                // times. The refused glyph is not painted, its advance is kept.
                bool isGlyphProcessed = item.characterContentStream && (fill || stroke);
                if (isGlyphProcessed)
                {
                    if (std::find(m_type3GlyphStack.cbegin(), m_type3GlyphStack.cend(), item.characterContentStream) != m_type3GlyphStack.cend())
                    {
                        reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Glyph of a Type 3 font draws itself, it was not painted again."));
                        isGlyphProcessed = false;
                    }
                    else if (m_type3GlyphStack.size() >= MAXIMUM_TYPE3_GLYPH_NESTING)
                    {
                        reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Glyphs of Type 3 fonts are nested too deeply, the innermost glyph was not painted."));
                        isGlyphProcessed = false;
                    }
                }

                if (isGlyphProcessed)
                {
                    PDFPageContentProcessorStateGuard guard2(this);

                    // We must clear operands, because we are processing a new content stream
                    m_operands.clear();

                    QTransform worldMatrix = fontAdjustedMatrix * textMatrix * m_graphicState.getCurrentTransformationMatrix();
                    m_graphicState.setCurrentTransformationMatrix(worldMatrix);
                    updateGraphicState();

                    // A pattern of the resources of the font is in the glyph space: the glyph procedure is its parent content (8.7.2). A font without
                    // resources uses the patterns of the content, which shows it, and they stay in its space.
                    const QTransform patternMatrix = resources.isNull() ? m_patternBaseMatrix : worldMatrix * m_pagePointToDevicePointMatrix;
                    PDFTemporaryValueChange patternMatrixGuard(&m_patternBaseMatrix, patternMatrix);

                    // An inline image of a glyph has no stable position (R4-8). The box of d1 belongs to
                    // this glyph only (a glyph of another Type 3 font inside keeps its own)
                    PDFTemporaryValueChange ownerGuard(&m_contentStreamOwner, PDFObjectReference());
                    PDFTemporaryValueChange counterGuard(&m_inlineImageCounter, PDFInteger(0));
                    PDFTemporaryValueChange glyphBoxGuard(&m_type3GlyphBox, std::optional<QRectF>());

                    // d1 holds for this glyph and for the contents inside of it only
                    PDFTemporaryValueChange<bool> uncoloredGlyphGuard(&m_isType3GlyphUncolored, m_isType3GlyphUncolored);

                    {
                        // The stack is restored and the end of the glyph is told also by an
                        // exception of the procedure
                        m_type3GlyphStack.push_back(item.characterContentStream);
                        auto glyphStackGuard = qScopeGuard([this]() { m_type3GlyphStack.pop_back(); });

                        performType3GlyphBegin(parentFont, item.code, *item.characterContentStream);
                        auto glyphEndGuard = qScopeGuard([this]() { performType3GlyphEnd(); });

                        // A glyph procedure is a content stream of its own (ISO 32000-2, 9.6.4): no
                        // text object is open at its start, though the text object of the content,
                        // which shows the glyph, is. What belongs to that text object - that it is
                        // open, and the clipping path it has collected (a text object of the
                        // procedure would apply and clear it at its ET) - is put away for the
                        // procedure and it is back after it, also when the procedure throws. The
                        // text matrices are in the graphic state, which the guard above restores.
                        // The begin and the end of the glyph are told in the state of the content,
                        // which shows it.
                        PDFTemporaryValueChange<int> textObjectGuard(&m_textBeginEndState, 0);
                        PDFTemporaryValueChange<QPainterPath> textClippingPathGuard(&m_textClippingPath, QPainterPath());

                        processContent(*item.characterContentStream);
                        finishNestedTextObject(PDFTranslationContext::tr("Text object of a glyph of a Type 3 font is not ended."));
                    }

                    if (!item.textCharacter.isNull())
                    {
                        // Output character (the character of the code for the text). The matrix maps
                        // the glyph space (9.6.4: the font matrix, the
                        // font size, the text and the current transformation matrix), so the box and the
                        // font size are of the glyph space: one unit of the text space is the font
                        // matrix inverted (B147)
                        const QLineF unitLine = fontMatrix.map(QLineF(0.0, 0.0, 0.0, 1.0));
                        PDFTextCharacterInfo info;
                        info.character = item.textCharacter;
                        info.isVerticalWritingSystem = !isHorizontalWritingSystem;
                        info.advance = item.advance;
                        info.fontSize = unitLine.length() > 0.0 ? 1.0 / unitLine.length() : fontSize;
                        info.glyphBox = getType3GlyphBox(parentFont, m_type3GlyphBox, item.advance);
                        info.matrix = worldMatrix;
                        performOutputCharacter(info);
                    }
                }

                textMatrix.translate(displacementX, 0.0);
            }
        }

        m_graphicState.setTextMatrix(textMatrix);
        updateGraphicState();
    }
    else
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid font, text can't be printed."));
    }

    performProcessTextSequence(textSequence, ProcessOrder::AfterOperation);
}

void PDFPageContentProcessor::finishNestedTextObject(QString message)
{
    if (m_textBeginEndState <= 0)
    {
        return;
    }

    // A hostile document repeats the glyph many times: it is reported once
    reportRenderErrorOnce(RenderErrorType::Error, qMove(message));

    // The text object ends the way the operator ET ends it, so the begin and the end of a text
    // object stay paired for the descendants (a second BT inside of a text object has counted too)
    while (m_textBeginEndState > 0)
    {
        operatorTextEnd();
    }
}

QRectF PDFPageContentProcessor::getType3GlyphBox(const PDFFont* font, const std::optional<QRectF>& glyphBox, PDFReal advance) const
{
    auto isUsable = [](const QRectF& box)
    {
        return std::isfinite(box.left()) && std::isfinite(box.top()) && std::isfinite(box.width()) && std::isfinite(box.height()) && !box.isEmpty();
    };

    // 9.6.5: the box of d1 is the box of this glyph
    if (glyphBox && isUsable(*glyphBox))
    {
        return *glyphBox;
    }

    // Table 112: /FontBBox encloses every glyph of the font placed at one origin; all zeros = no assumption
    for (const auto& [typeFont, fontBox] : m_type3FontBoxes)
    {
        if (typeFont.data() == font && isUsable(fontBox))
        {
            return fontBox;
        }
    }

    // Nothing is known: an estimate of the advance (a glyph of d0 in a font without /FontBBox)
    if (advance != 0.0 && std::isfinite(advance))
    {
        const PDFReal side = std::abs(advance);
        return QRectF(qMin(0.0, advance), -0.2 * side, side, 1.2 * side);
    }
    return QRectF();
}

void PDFPageContentProcessor::rememberType3FontBox(const PDFFontPointer& font, const PDFObject& fontObject)
{
    for (const auto& item : m_type3FontBoxes)
    {
        if (item.first == font)
        {
            return;
        }
    }

    if (m_type3FontBoxes.size() >= MAXIMUM_TYPE3_FONT_BOXES)
    {
        m_type3FontBoxes.clear();
    }

    QRectF fontBox;
    if (m_document)
    {
        const PDFDictionary* fontDictionary = m_document->getDictionaryFromObject(fontObject);
        if (fontDictionary)
        {
            PDFDocumentDataLoaderDecorator loader(m_document);
            fontBox = loader.readRectangle(fontDictionary->get("FontBBox"), QRectF()).normalized();
        }
    }
    m_type3FontBoxes.emplace_back(font, fontBox);
}

const QPainterPath& PDFPageContentProcessor::getGlyphPath(const PDFGlyphOutline& outline)
{
    auto it = m_glyphPaths.find(outline.getId());
    if (it == m_glyphPaths.end())
    {
        if (m_glyphPaths.size() >= GLYPH_PATH_LIMIT)
        {
            m_glyphPaths.clear();
        }

        it = m_glyphPaths.emplace(outline.getId(), outline.createPath(QTransform())).first;
    }

    return it->second;
}

PDFRealizedFontPointer PDFPageContentProcessor::getRealizedFontImpl()
{
    if (m_graphicState.getTextFont())
    {
        return m_fontCache->getRealizedFont(m_graphicState.getTextFont(), m_graphicState.getTextFontSize(), this);
    }

    return PDFRealizedFontPointer();
}

void PDFPageContentProcessor::checkStrokingColor()
{
    if (!m_graphicState.getStrokeColor().isValid())
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid stroking color."));
    }
}

void PDFPageContentProcessor::checkFillingColor()
{
    if (!m_graphicState.getFillColor().isValid())
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid filling color."));
    }
}

PDFObject PDFPageContentProcessor::readObjectFromOperandStack(size_t startPosition) const
{
    auto tokenFetcher = [this, &startPosition]()
    {
        if (startPosition < m_operands.size())
        {
            return m_operands[startPosition++];
        }
        return PDFLexicalAnalyzer::Token();
    };

    PDFParser parser(tokenFetcher);
    return parser.getObject();
}

bool PDFPageContentProcessor::isContentSuppressedByOC(PDFObjectReference ocgOrOcmd)
{
    if (!m_optionalContentActivity)
    {
        // Optional content activity control is suppressed, treat all content as not suppressed
        return false;
    }

    if (m_optionalContentActivity->getProperties()->hasOptionalContentGroup(ocgOrOcmd))
    {
        // Simplest case - we have single optional content group
        return m_optionalContentActivity->getState(ocgOrOcmd) == OCState::OFF;
    }

    PDFOptionalContentMembershipObject ocmd;
    try
    {
        ocmd = PDFOptionalContentMembershipObject::create(m_document, PDFObject::createReference(ocgOrOcmd));
    }
    catch (const PDFException &e)
    {
        m_errorList.push_back(PDFRenderError(RenderErrorType::Error, e.getMessage()));
    }

    if (ocmd.isValid())
    {
        return ocmd.evaluate(m_optionalContentActivity) == OCState::OFF;
    }

    return false;
}

PDFPageContentProcessorState::PDFPageContentProcessorState() :
    m_currentTransformationMatrix(),
    m_strokeColorSpace(),
    m_fillColorSpace(),
    m_strokeColor(Qt::black),
    m_strokeColorOriginal(),
    m_fillColor(Qt::black),
    m_fillColorOriginal(),
    m_lineWidth(1.0),
    m_lineCapStyle(Qt::FlatCap),
    m_lineJoinStyle(Qt::MiterJoin),
    m_mitterLimit(10.0),
    m_renderingIntentName(),
    m_flatness(1.0),
    m_smoothness(0.01),
    m_textCharacterSpacing(0.0),
    m_textWordSpacing(0.0),
    m_textHorizontalScaling(100.0),
    m_textLeading(0.0),
    m_textFontSize(0.0),
    m_textRenderingMode(TextRenderingMode::Fill),
    m_textRise(0.0),
    m_textKnockout(true),
    m_alphaStroking(1.0),
    m_alphaFilling(1.0),
    m_blendMode(BlendMode::Normal),
    m_renderingIntent(RenderingIntent::RelativeColorimetric),
    m_overprintMode(),
    m_alphaIsShape(false),
    m_strokeAdjustment(false),
    m_softMask(nullptr),
    m_blackPointCompensationMode(BlackPointCompensationMode::Default),
    m_stateFlags(StateUnchanged)
{
    m_fillColorSpace.reset(new PDFDeviceGrayColorSpace);
    m_strokeColorSpace = m_fillColorSpace;

    m_fillColorOriginal = m_fillColorSpace->getDefaultColorOriginal();
    m_strokeColorOriginal = m_fillColorOriginal;
}

PDFPageContentProcessorState::~PDFPageContentProcessorState()
{

}

PDFPageContentProcessorState& PDFPageContentProcessorState::operator=(const PDFPageContentProcessorState& other)
{
    setState(other);
    return *this;
}

void PDFPageContentProcessorState::setState(const PDFPageContentProcessorState& state)
{
    setCurrentTransformationMatrix(state.getCurrentTransformationMatrix());
    setStrokeColorSpace(state.m_strokeColorSpace);
    setFillColorSpace(state.m_fillColorSpace);
    setStrokeColor(state.getStrokeColor(), state.getStrokeColorOriginal());
    setFillColor(state.getFillColor(), state.getFillColorOriginal());
    setLineWidth(state.getLineWidth());
    setLineCapStyle(state.getLineCapStyle());
    setLineJoinStyle(state.getLineJoinStyle());
    setMitterLimit(state.getMitterLimit());
    setLineDashPattern(state.getLineDashPattern());
    setRenderingIntentName(state.getRenderingIntentName());
    setFlatness(state.getFlatness());
    setSmoothness(state.getSmoothness());
    setTextCharacterSpacing(state.getTextCharacterSpacing());
    setTextWordSpacing(state.getTextWordSpacing());
    setTextHorizontalScaling(state.getTextHorizontalScaling());
    setTextLeading(state.getTextLeading());
    setTextFont(state.getTextFont());
    setTextFontSize(state.getTextFontSize());
    setTextRenderingMode(state.getTextRenderingMode());
    setTextRise(state.getTextRise());
    setTextKnockout(state.getTextKnockout());
    setTextMatrix(state.getTextMatrix());
    setTextLineMatrix(state.getTextLineMatrix());
    setAlphaStroking(state.getAlphaStroking());
    setAlphaFilling(state.getAlphaFilling());
    setBlendMode(state.getBlendMode());
    setRenderingIntent(state.getRenderingIntent());
    setOverprintMode(state.getOverprintMode());
    setAlphaIsShape(state.getAlphaIsShape());
    setStrokeAdjustment(state.getStrokeAdjustment());
    setSoftMask(state.getSoftMask(), state.getSoftMaskMatrix());
    setTransformationMatrixSingular(state.isTransformationMatrixSingular());
    setClippingArea(state.getClippingArea());
    setStrokePatternReference(state.getStrokePatternReference());
    setFillPatternReference(state.getFillPatternReference());
    setStrokePatternSource(state.getStrokePatternSource());
    setFillPatternSource(state.getFillPatternSource());
    setBlackPointCompensationMode(state.getBlackPointCompensationMode());
    setBlackGenerationFunction(state.getBlackGenerationFunction());
    setUndercolorRemovalFunction(state.getUndercolorRemovalFunction());
    setTransferFunction(state.getTransferFunction());
    setHalftone(state.getHalftone());
    setHalftoneOrigin(state.getHalftoneOrigin());
}

void PDFPageContentProcessorState::setCurrentTransformationMatrix(const QTransform& currentTransformationMatrix)
{
    if (m_currentTransformationMatrix != currentTransformationMatrix)
    {
        m_currentTransformationMatrix = currentTransformationMatrix;
        m_stateFlags |= StateCurrentTransformationMatrix;
    }
}

void PDFPageContentProcessorState::setStrokeColorSpace(const QSharedPointer<PDFAbstractColorSpace>& strokeColorSpace)
{
    if (m_strokeColorSpace != strokeColorSpace)
    {
        m_strokeColorSpace = strokeColorSpace;
        m_stateFlags |= StateStrokeColorSpace;
    }
}

void PDFPageContentProcessorState::setFillColorSpace(const QSharedPointer<PDFAbstractColorSpace>& fillColorSpace)
{
    if (m_fillColorSpace != fillColorSpace)
    {
        m_fillColorSpace = fillColorSpace;
        m_stateFlags |= StateFillColorSpace;
    }
}

void PDFPageContentProcessorState::setStrokeColor(const QColor& strokeColor, const PDFColor& originalColor)
{
    if (m_strokeColor != strokeColor || m_strokeColorOriginal != originalColor)
    {
        m_strokeColor = strokeColor;
        m_strokeColorOriginal = originalColor;
        m_stateFlags |= StateStrokeColor;
    }
}

void PDFPageContentProcessorState::setFillColor(const QColor& fillColor, const PDFColor& originalColor)
{
    if (m_fillColor != fillColor || m_fillColorOriginal != originalColor)
    {
        m_fillColor = fillColor;
        m_fillColorOriginal = originalColor;
        m_stateFlags |= StateFillColor;
    }
}

void PDFPageContentProcessorState::setLineWidth(PDFReal lineWidth)
{
    if (m_lineWidth != lineWidth)
    {
        m_lineWidth = lineWidth;
        m_stateFlags |= StateLineWidth;
    }
}

void PDFPageContentProcessorState::setLineCapStyle(Qt::PenCapStyle lineCapStyle)
{
    if (m_lineCapStyle != lineCapStyle)
    {
        m_lineCapStyle = lineCapStyle;
        m_stateFlags |= StateLineCapStyle;
    }
}

void PDFPageContentProcessorState::setLineJoinStyle(Qt::PenJoinStyle lineJoinStyle)
{
    if (m_lineJoinStyle != lineJoinStyle)
    {
        m_lineJoinStyle = lineJoinStyle;
        m_stateFlags |= StateLineJoinStyle;
    }
}

void PDFPageContentProcessorState::setMitterLimit(PDFReal mitterLimit)
{
    if (m_mitterLimit != mitterLimit)
    {
        m_mitterLimit = mitterLimit;
        m_stateFlags |= StateMitterLimit;
    }
}

void PDFPageContentProcessorState::setLineDashPattern(PDFLineDashPattern pattern)
{
    if (m_lineDashPattern != pattern)
    {
        m_lineDashPattern = std::move(pattern);
        m_stateFlags |= StateLineDashPattern;
    }
}

void PDFPageContentProcessorState::setRenderingIntentName(const QByteArray& renderingIntentName)
{
    if (m_renderingIntentName != renderingIntentName)
    {
        m_renderingIntentName = renderingIntentName;
        m_stateFlags |= StateRenderingIntentName;
    }
}

void PDFPageContentProcessorState::setFlatness(PDFReal flatness)
{
    if (m_flatness != flatness)
    {
        m_flatness = flatness;
        m_stateFlags |= StateFlatness;
    }
}

void PDFPageContentProcessorState::setSmoothness(PDFReal smoothness)
{
    if (m_smoothness != smoothness)
    {
        m_smoothness = smoothness;
        m_stateFlags |= StateSmoothness;
    }
}

void PDFPageContentProcessorState::setTextLeading(PDFReal textLeading)
{
    if (m_textLeading != textLeading)
    {
        m_textLeading = textLeading;
        m_stateFlags |= StateTextLeading;
    }
}

void PDFPageContentProcessorState::setTextFontSize(PDFReal textFontSize)
{
    if (m_textFontSize != textFontSize)
    {
        m_textFontSize = textFontSize;
        m_stateFlags |= StateTextFontSize;
    }
}

void PDFPageContentProcessorState::setTextKnockout(bool textKnockout)
{
    if (m_textKnockout != textKnockout)
    {
        m_textKnockout = textKnockout;
        m_stateFlags |= StateTextKnockout;
    }
}

void PDFPageContentProcessorState::setTextLineMatrix(const QTransform& textLineMatrix)
{
    if (m_textLineMatrix != textLineMatrix)
    {
        m_textLineMatrix = textLineMatrix;
        m_stateFlags |= StateTextLineMatrix;
    }
}

void PDFPageContentProcessorState::setAlphaStroking(PDFReal alpha)
{
    if (m_alphaStroking != alpha)
    {
        m_alphaStroking = alpha;
        m_stateFlags |= StateAlphaStroking;
    }
}

void PDFPageContentProcessorState::setAlphaFilling(PDFReal alpha)
{
    if (m_alphaFilling != alpha)
    {
        m_alphaFilling = alpha;
        m_stateFlags |= StateAlphaFilling;
    }
}

void PDFPageContentProcessorState::setBlendMode(BlendMode mode)
{
    if (m_blendMode != mode)
    {
        m_blendMode = mode;
        m_stateFlags |= StateBlendMode;
    }
}

void PDFPageContentProcessorState::setRenderingIntent(RenderingIntent renderingIntent)
{
    if (m_renderingIntent != renderingIntent)
    {
        m_renderingIntent = renderingIntent;
        m_stateFlags |= StateRenderingIntent;
    }
}

QColor PDFPageContentProcessorState::getStrokeColorWithAlpha() const
{
    QColor color = getStrokeColor();
    color.setAlphaF(m_alphaStroking);
    return color;
}

QColor PDFPageContentProcessorState::getFillColorWithAlpha() const
{
    QColor color = getFillColor();
    color.setAlphaF(m_alphaFilling);
    return color;
}

void PDFPageContentProcessorState::setOverprintMode(PDFOverprintMode overprintMode)
{
    if (m_overprintMode != overprintMode)
    {
        m_overprintMode = overprintMode;
        m_stateFlags |= StateOverprint;
    }
}

void PDFPageContentProcessorState::setAlphaIsShape(bool alphaIsShape)
{
    if (m_alphaIsShape != alphaIsShape)
    {
        m_alphaIsShape = alphaIsShape;
        m_stateFlags |= StateAlphaIsShape;
    }
}

bool PDFPageContentProcessorState::getStrokeAdjustment() const
{
    return m_strokeAdjustment;
}

void PDFPageContentProcessorState::setStrokeAdjustment(bool strokeAdjustment)
{
    if (m_strokeAdjustment != strokeAdjustment)
    {
        m_strokeAdjustment = strokeAdjustment;
        m_stateFlags |= StateStrokeAdjustment;
    }
}

const PDFDictionary* PDFPageContentProcessorState::getSoftMask() const
{
    return m_softMask;
}

bool PDFPageContentProcessorState::isSoftMaskContentStateEqual(const PDFPageContentProcessorState& other) const
{
    // PDFRasterSceneRecorderHelper::appendState has the same parameters
    return m_lineWidth == other.m_lineWidth && m_lineCapStyle == other.m_lineCapStyle && m_lineJoinStyle == other.m_lineJoinStyle && m_mitterLimit == other.m_mitterLimit &&
           m_lineDashPattern == other.m_lineDashPattern && m_renderingIntent == other.m_renderingIntent && m_blackPointCompensationMode == other.m_blackPointCompensationMode &&
           m_alphaIsShape == other.m_alphaIsShape && m_overprintMode == other.m_overprintMode && m_textCharacterSpacing == other.m_textCharacterSpacing &&
           m_textWordSpacing == other.m_textWordSpacing && m_textHorizontalScaling == other.m_textHorizontalScaling && m_textLeading == other.m_textLeading &&
           m_textFont == other.m_textFont && m_textFontSize == other.m_textFontSize && m_textRenderingMode == other.m_textRenderingMode && m_textRise == other.m_textRise &&
           m_textKnockout == other.m_textKnockout;
}

void PDFPageContentProcessorState::setSoftMask(const PDFDictionary* softMask)
{
    setSoftMask(softMask, m_softMaskMatrix);
}

void PDFPageContentProcessorState::setSoftMask(const PDFDictionary* softMask, const QTransform& softMaskMatrix)
{
    const QTransform matrix = softMask ? softMaskMatrix : QTransform();
    if (m_softMask != softMask || m_softMaskMatrix != matrix)
    {
        m_softMask = softMask;
        m_softMaskMatrix = matrix;
        m_stateFlags |= StateSoftMask;
    }
}

BlackPointCompensationMode PDFPageContentProcessorState::getBlackPointCompensationMode() const
{
    return m_blackPointCompensationMode;
}

void PDFPageContentProcessorState::setBlackPointCompensationMode(BlackPointCompensationMode blackPointCompensationMode)
{
    if (m_blackPointCompensationMode != blackPointCompensationMode)
    {
        m_blackPointCompensationMode = blackPointCompensationMode;
        m_stateFlags |= StateBlackPointCompensation;
    }
}

PDFObject PDFPageContentProcessorState::getHalftone() const
{
    return m_halftone;
}

void PDFPageContentProcessorState::setHalftone(const PDFObject& halftone)
{
    if (m_halftone != halftone)
    {
        m_halftone = halftone;
        m_stateFlags |= StateHalftone;
    }
}

QPointF PDFPageContentProcessorState::getHalftoneOrigin() const
{
    return m_halftoneOrigin;
}

void PDFPageContentProcessorState::setHalftoneOrigin(const QPointF& halftoneOrigin)
{
    if (m_halftoneOrigin != halftoneOrigin)
    {
        m_halftoneOrigin = halftoneOrigin;
        m_stateFlags |= StateHalftoneOrigin;
    }
}

PDFObject PDFPageContentProcessorState::getTransferFunction() const
{
    return m_transferFunction;
}

void PDFPageContentProcessorState::setTransferFunction(const PDFObject& transferFunction)
{
    if (m_transferFunction != transferFunction)
    {
        m_transferFunction = transferFunction;
        m_stateFlags |= StateTransferFunction;
    }
}

PDFObject PDFPageContentProcessorState::getUndercolorRemovalFunction() const
{
    return m_undercolorRemovalFunction;
}

void PDFPageContentProcessorState::setUndercolorRemovalFunction(const PDFObject& undercolorRemovalFunction)
{
    if (m_undercolorRemovalFunction != undercolorRemovalFunction)
    {
        m_undercolorRemovalFunction = undercolorRemovalFunction;
        m_stateFlags |= StateUndercolorRemovalFunction;
    }
}

PDFObject PDFPageContentProcessorState::getBlackGenerationFunction() const
{
    return m_blackGenerationFunction;
}

void PDFPageContentProcessorState::setBlackGenerationFunction(const PDFObject& blackGenerationFunction)
{
    if (m_blackGenerationFunction != blackGenerationFunction)
    {
        m_blackGenerationFunction = blackGenerationFunction;
        m_stateFlags |= StateBlackGenerationFunction;
    }
}

void PDFPageContentProcessorState::setTextMatrix(const QTransform& textMatrix)
{
    if (m_textMatrix != textMatrix)
    {
        m_textMatrix = textMatrix;
        m_stateFlags |= StateTextMatrix;
    }
}

void PDFPageContentProcessorState::setTextRise(PDFReal textRise)
{
    if (m_textRise != textRise)
    {
        m_textRise = textRise;
        m_stateFlags |= StateTextRise;
    }
}

void PDFPageContentProcessorState::setTextRenderingMode(TextRenderingMode textRenderingMode)
{
    if (m_textRenderingMode != textRenderingMode)
    {
        m_textRenderingMode = textRenderingMode;
        m_stateFlags |= StateTextRenderingMode;
    }
}

void PDFPageContentProcessorState::setTextFont(const PDFFontPointer& textFont)
{
    if (m_textFont != textFont)
    {
        m_textFont = textFont;
        m_stateFlags |= StateTextFont;
    }
}

void PDFPageContentProcessorState::setTextHorizontalScaling(PDFReal textHorizontalScaling)
{
    if (m_textHorizontalScaling != textHorizontalScaling)
    {
        m_textHorizontalScaling = textHorizontalScaling;
        m_stateFlags |= StateTextHorizontalScaling;
    }
}

void PDFPageContentProcessorState::setTextWordSpacing(PDFReal textWordSpacing)
{
    if (m_textWordSpacing != textWordSpacing)
    {
        m_textWordSpacing = textWordSpacing;
        m_stateFlags |= StateTextWordSpacing;
    }
}

void PDFPageContentProcessorState::setTextCharacterSpacing(PDFReal textCharacterSpacing)
{
    if (m_textCharacterSpacing != textCharacterSpacing)
    {
        m_textCharacterSpacing = textCharacterSpacing;
        m_stateFlags |= StateTextCharacterSpacing;
    }
}

PDFPageContentProcessor::PDFIndependentContentGuard::PDFIndependentContentGuard(PDFPageContentProcessor* processor) :
    m_processor(processor)
{
    swap();
}

PDFPageContentProcessor::PDFIndependentContentGuard::~PDFIndependentContentGuard()
{
    swap();
}

void PDFPageContentProcessor::PDFIndependentContentGuard::swap()
{
    std::swap(m_contentStreamOwner, m_processor->m_contentStreamOwner);
    std::swap(m_inlineImageCounter, m_processor->m_inlineImageCounter);
    std::swap(m_textBeginEndState, m_processor->m_textBeginEndState);
    std::swap(m_compatibilityBeginEndState, m_processor->m_compatibilityBeginEndState);
    std::swap(m_drawingUncoloredTilingPatternState, m_processor->m_drawingUncoloredTilingPatternState);
    std::swap(m_isType3GlyphUncolored, m_processor->m_isType3GlyphUncolored);
    std::swap(m_textClippingPath, m_processor->m_textClippingPath);
    std::swap(m_markedContentStack, m_processor->m_markedContentStack);
}

PDFPageContentProcessor::PDFPageContentProcessorStateGuard::PDFPageContentProcessorStateGuard(PDFPageContentProcessor* processor) :
    m_processor(processor),
    m_stackDepth(0),
    m_previousStackFloor(0),
    m_colorSpaceDictionary(processor->m_colorSpaceDictionary),
    m_fontDictionary(processor->m_fontDictionary),
    m_xobjectDictionary(processor->m_xobjectDictionary),
    m_extendedGraphicStateDictionary(processor->m_extendedGraphicStateDictionary),
    m_propertiesDictionary(processor->m_propertiesDictionary),
    m_shadingDictionary(processor->m_shadingDictionary),
    m_patternDictionary(processor->m_patternDictionary),
    m_procedureSets(processor->m_procedureSets)
{
    m_stackDepth = m_processor->beginGuardedGraphicState(&m_previousStackFloor);
}

PDFPageContentProcessor::PDFPageContentProcessorStateGuard::~PDFPageContentProcessorStateGuard()
{
    // Restore dictionaries
    m_processor->m_colorSpaceDictionary = m_colorSpaceDictionary;
    m_processor->m_fontDictionary = m_fontDictionary;
    m_processor->m_xobjectDictionary = m_xobjectDictionary;
    m_processor->m_extendedGraphicStateDictionary = m_extendedGraphicStateDictionary;
    m_processor->m_propertiesDictionary = m_propertiesDictionary;
    m_processor->m_shadingDictionary = m_shadingDictionary;
    m_processor->m_patternDictionary = m_patternDictionary;
    m_processor->m_procedureSets = m_procedureSets;

    m_processor->endGuardedGraphicState(m_stackDepth, m_previousStackFloor);
}

PDFPageContentProcessor::PDFPageContentProcessorGraphicStateSaveRestoreGuard::PDFPageContentProcessorGraphicStateSaveRestoreGuard(PDFPageContentProcessor* processor) :
    m_processor(processor),
    m_stackDepth(0),
    m_previousStackFloor(0)
{
    m_stackDepth = m_processor->beginGuardedGraphicState(&m_previousStackFloor);
}

PDFPageContentProcessor::PDFPageContentProcessorGraphicStateSaveRestoreGuard::~PDFPageContentProcessorGraphicStateSaveRestoreGuard()
{
    m_processor->endGuardedGraphicState(m_stackDepth, m_previousStackFloor);
}

std::size_t PDFPageContentProcessor::beginGuardedGraphicState(std::size_t* previousStackFloor)
{
    const std::size_t stackDepth = m_stack.size();
    operatorSaveGraphicState();

    // The state saved by the guard and those below it are not restored by a Q of the content
    *previousStackFloor = m_graphicStateStackFloor;
    m_graphicStateStackFloor = m_stack.size();
    return stackDepth;
}

void PDFPageContentProcessor::endGuardedGraphicState(std::size_t stackDepth, std::size_t previousStackFloor)
{
    m_graphicStateStackFloor = previousStackFloor;

    if (m_stack.size() > stackDepth + 1)
    {
        // The guarded content saved more states than it restored: they are restored here, the
        // state of the content does not leak into what follows it (ISO 32000-2, 8.10.1)
        m_errorList.append(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Graphic state stack was saved more times, than was restored.")));
    }

    restoreGraphicStateToDepth(stackDepth);
}

void PDFPageContentProcessor::restoreGraphicStateToDepth(std::size_t stackDepth)
{
    // The work of Q (operatorRestoreGraphicState) without its check, for the end of a guard: a
    // destructor must not throw, so an error of a descendant is only added to the error list, and
    // each restore is told before and after it, also when one of the calls has failed
    while (m_stack.size() > stackDepth)
    {
        try
        {
            performRestoreGraphicState(ProcessOrder::BeforeOperation);
        }
        catch (const PDFException& exception)
        {
            m_errorList.append(PDFRenderError(RenderErrorType::Error, exception.getMessage()));
        }
        catch (const PDFRendererException& exception)
        {
            m_errorList.append(exception.getError());
        }

        m_graphicState = m_stack.top();
        m_stack.pop();

        try
        {
            updateGraphicState();
        }
        catch (const PDFException& exception)
        {
            m_errorList.append(PDFRenderError(RenderErrorType::Error, exception.getMessage()));
        }
        catch (const PDFRendererException& exception)
        {
            m_errorList.append(exception.getError());
        }

        try
        {
            performRestoreGraphicState(ProcessOrder::AfterOperation);
        }
        catch (const PDFException& exception)
        {
            m_errorList.append(PDFRenderError(RenderErrorType::Error, exception.getMessage()));
        }
        catch (const PDFRendererException& exception)
        {
            m_errorList.append(exception.getError());
        }
    }
}

PDFPageContentProcessor::PDFTransparencyGroupGuard::PDFTransparencyGroupGuard(PDFPageContentProcessor* processor, PDFTransparencyGroup&& group) :
    m_processor(processor)
{
    m_processor->performBeginTransparencyGroup(ProcessOrder::BeforeOperation, group);
    m_processor->m_transparencyGroupStack.push(qMove(group));
    m_processor->performBeginTransparencyGroup(ProcessOrder::AfterOperation, m_processor->m_transparencyGroupStack.top());
}

PDFPageContentProcessor::PDFTransparencyGroupGuard::~PDFTransparencyGroupGuard()
{
    m_processor->performEndTransparencyGroup(ProcessOrder::BeforeOperation, m_processor->m_transparencyGroupStack.top());
    PDFTransparencyGroup group = qMove(m_processor->m_transparencyGroupStack.top());
    m_processor->m_transparencyGroupStack.pop();
    m_processor->performEndTransparencyGroup(ProcessOrder::AfterOperation, group);
}

PDFPageContentProcessor::PDFUncoloredTilingPatternGuard::PDFUncoloredTilingPatternGuard(PDFPageContentProcessor* processor, bool isUncolored) :
    m_processor(processor),
    m_isUncolored(isUncolored)
{
    if (m_isUncolored)
    {
        ++m_processor->m_drawingUncoloredTilingPatternState;
    }
}

PDFPageContentProcessor::PDFUncoloredTilingPatternGuard::~PDFUncoloredTilingPatternGuard()
{
    if (m_isUncolored)
    {
        --m_processor->m_drawingUncoloredTilingPatternState;
    }
}

bool PDFPageContentProcessor::isColorOperatorsIgnored() const
{
    return m_drawingUncoloredTilingPatternState > 0 || m_isType3GlyphUncolored;
}

PDFLineDashPattern::PDFLineDashPattern(const std::vector<PDFReal>& dashArray, PDFReal dashOffset) :
    m_dashArray(dashArray),
    m_dashOffset(dashOffset)
{
    if (m_dashArray.size() % 2 == 1)
    {
        // An odd array is used cyclically, so its dashes and gaps change their places in each second turn (ISO
        // 32000-2, 8.4.3.6, Table 55): the array of two turns has an even number of items
        const std::vector<PDFReal> copy = m_dashArray;
        m_dashArray.insert(m_dashArray.end(), copy.cbegin(), copy.cend());
    }
}

void PDFLineDashPattern::fix()
{
    if (m_dashOffset < 0.0)
    {
        // According to the PDF 2.0 specification, if dash offset is negative,
        // then twice of sum of lengths in the dash array should be added
        // so dash offset will become positive.

        const PDFReal totalLength = 2 * std::accumulate(m_dashArray.cbegin(), m_dashArray.cend(), 0.0);
        if (totalLength > 0.0)
        {
            m_dashOffset += (std::floor(std::abs(m_dashOffset / totalLength)) + 1.0) * totalLength;
        }
        else
        {
            // Reset to default solid line, dash pattern is invalid
            *this = PDFLineDashPattern();
        }
    }
}

QVector<qreal> PDFLineDashPattern::createForQPen(qreal penWidthF) const
{
    QVector<qreal> lineDashPattern(m_dashArray.begin(), m_dashArray.end());

    if (penWidthF > 0.0)
    {
        for (qreal& value : lineDashPattern)
        {
            value /= penWidthF;
        }
    }

    return lineDashPattern;
}

qreal PDFLineDashPattern::createOffsetForQPen(qreal penWidthF) const
{
    return penWidthF > 0.0 ? m_dashOffset / penWidthF : m_dashOffset;
}

PDFPageContentProcessor::PDFSoftMaskDefinition PDFPageContentProcessor::PDFSoftMaskDefinition::parse(const PDFDictionary* softMask, PDFPageContentProcessor* processor)
{
    PDFSoftMaskDefinition result;

    PDFDocumentDataLoaderDecorator loader(processor->getDocument());

    constexpr const std::array type = {
        std::pair<const char*, Type>{ "Alpha", Type::Alpha },
        std::pair<const char*, Type>{ "Luminosity", Type::Luminosity }
    };

    result.m_type = loader.readEnumByName(softMask->get("S"), type.begin(), type.end(), Type::Invalid);
    PDFObject streamObject = processor->getDocument()->getObject(softMask->get("G"));
    result.m_formStream = streamObject.isStream() ? streamObject.getStream() : nullptr;

    if (result.m_formStream)
    {
        const PDFDictionary* formDictionary = result.m_formStream->getDictionary();
        const PDFObject& resources = processor->getDocument()->getObject(formDictionary->get("Resources"));
        result.m_transparencyGroup = processor->parseTransparencyGroup(formDictionary->get("Group"), processor->getColorSpaceDictionary(resources));
    }

    std::vector<PDFReal> backdropColor = loader.readNumberArrayFromDictionary(softMask, "BC");
    if (backdropColor.size() > PDFColor::MAXIMUM_SIZE)
    {
        // As a color with a wrong number of components, the mask is used with the default one
        processor->reportRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid backdrop color of soft mask - it has %1 components, the maximum is %2.").arg(backdropColor.size()).arg(PDFColor::MAXIMUM_SIZE));
        backdropColor.clear();
    }
    result.m_backdropColor = PDFAbstractColorSpace::convertToColor(backdropColor);
    if (result.m_backdropColor.empty() && result.m_transparencyGroup.colorSpacePointer)
    {
        // ISO 32000-2, Table 142: BC absent - "the colour space's initial value, representing black" (/CS of the group)
        result.m_backdropColor = result.m_transparencyGroup.colorSpacePointer->getDefaultColorOriginal();
    }

    if (softMask->hasKey("TR"))
    {
        try
        {
            result.m_transferFunction = PDFFunction::createFunction(processor->getDocument(), softMask->get("TR"));
        }
        catch (const PDFException&)
        {
            processor->reportRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid soft mask transfer function."));
        }
    }

    return result;
}

}   // namespace pdf
