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

#include "pdfpattern.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfutils.h"
#include "pdfcolorspaces.h"
#include "pdfexecutionpolicy.h"
#include "pdfconstants.h"
#include "pdfpainterutils.h"
#include "pdfmeshrasterizer.h"

#include <QMutex>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QPainter>

#include "pdfdbgheap.h"

#include <bit>
#include <execution>
#include <optional>

namespace pdf
{

PatternType PDFShadingPattern::getType() const
{
    return PatternType::Shading;
}

bool PDFShadingPattern::isOverLimit(PDFMeshLimit* limit, PDFReal triangleCount)
{
    // A count, which is not a number, is no count (the meshing goes on as without a limit)
    if (limit && triangleCount > PDFReal(limit->maximumTriangleCount))
    {
        limit->isExceeded = true;
        return true;
    }
    return false;
}

bool PDFShadingPattern::isNoneColorSpace() const
{
    switch (m_colorSpace->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::Separation:
            return static_cast<const PDFSeparationColorSpace*>(m_colorSpace.data())->isNone();

        case PDFAbstractColorSpace::ColorSpace::DeviceN:
            return static_cast<const PDFDeviceNColorSpace*>(m_colorSpace.data())->isNone();

        default:
            return false;
    }
}

PDFMesh PDFShadingPattern::createEmptyMesh(const PDFMeshQualitySettings& settings) const
{
    PDFMesh mesh;
    mesh.setArea(settings.deviceSpaceMeshingArea);

    if (m_backgroundColor.isValid())
    {
        // The background fills the whole painted area, and the
        // shading is painted over it (ISO 32000-2, Table 77).
        QPainterPath backgroundPath;
        backgroundPath.addRect(settings.deviceSpaceMeshingArea);
        mesh.setBackgroundPath(qMove(backgroundPath));
        mesh.setBackgroundColor(m_backgroundColor);
    }

    if (m_boundingBox.isValid())
    {
        QPainterPath boundingPath;
        boundingPath.addPolygon(getPatternSpaceToDeviceSpaceMatrix(settings).map(m_boundingBox));

        // The background is also outside of the bounds of the shading (ISO 32000-2, Table 77)
        if (m_backgroundColor.isValid())
        {
            mesh.setShadingPath(qMove(boundingPath));
        }
        else
        {
            mesh.setBoundingPath(boundingPath);
        }
    }

    return mesh;
}

/// Finds the places, where the color of a shading isn't smooth, although its parameter goes
/// also through its color space (static members only)
class PDFShadingSmoothnessHelper
{
public:
    PDFShadingSmoothnessHelper() = delete;

    using Smoothness = PDFShadingColors::Smoothness;
    using BreakPoint = PDFFunction::BreakPoint;

    /// Functions with more break points are considered as unknown ones
    static constexpr size_t MAXIMUM_BREAK_POINT_COUNT = 1024;

    /// Returns the smoothness of the conversion of the colors of the color space
    static Smoothness getSmoothness(const PDFAbstractColorSpace* colorSpace)
    {
        switch (colorSpace->getColorSpace())
        {
            case PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
                return Smoothness::Table;

            case PDFAbstractColorSpace::ColorSpace::ICCBased:
                return qMax(Smoothness::Table, getSmoothness(static_cast<const PDFICCBasedColorSpace*>(colorSpace)->getAlternateColorSpace()));

            case PDFAbstractColorSpace::ColorSpace::Separation:
                return static_cast<const PDFSeparationColorSpace*>(colorSpace)->isAll() ? Smoothness::Smooth : Smoothness::Unknown;

            case PDFAbstractColorSpace::ColorSpace::Indexed:
            case PDFAbstractColorSpace::ColorSpace::DeviceN:
                return Smoothness::Unknown;

            default:
                return Smoothness::Smooth;
        }
    }

    /// Tint transformation of one colorant
    struct Tint
    {
        const PDFFunction* function = nullptr;
        const PDFAbstractColorSpace* alternateColorSpace = nullptr;
    };

    /// Returns the tint transformation of the color space with one colorant (the function is nullptr, if
    /// the color space has none, or if it isn't used)
    static Tint getTint(const PDFAbstractColorSpace* colorSpace)
    {
        if (colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Separation)
        {
            const PDFSeparationColorSpace* separationColorSpace = static_cast<const PDFSeparationColorSpace*>(colorSpace);
            return separationColorSpace->isAll() ? Tint() : Tint{ separationColorSpace->getTintTransform().get(), separationColorSpace->getAlternateColorSpace().data() };
        }

        if (colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceN && colorSpace->getColorComponentCount() == 1)
        {
            const PDFDeviceNColorSpace* deviceNColorSpace = static_cast<const PDFDeviceNColorSpace*>(colorSpace);
            return { deviceNColorSpace->getTintTransform().get(), deviceNColorSpace->getAlternateColorSpace().data() };
        }

        return Tint();
    }

    /// Adds the parameters, where the tint is a break point of the tint transformation
    /// \param getTintValue Function, which computes the tint for the parameter from 0 to 1. The result is
    ///        not finite, if the tint is not known.
    /// \param tintTransform Tint transformation
    /// \param[in,out] breakPoints Break points of \p getTintValue, which is monotone between them. If the function
    ///          fails, some break points can be added.
    /// \returns False, if the break points are not known, or if there are too many of them
    template<typename TintFunction>
    static bool addTintBreakPoints(const TintFunction& getTintValue, const PDFFunction* tintTransform, std::vector<BreakPoint>& breakPoints)
    {
        // Part of the shading between two break points
        struct Part
        {
            PDFReal start = 0.0;
            PDFReal end = 0.0;
            PDFReal startTint = 0.0;    ///< The tint just after the start
            PDFReal endTint = 0.0;      ///< The tint just before the end
        };

        std::vector<PDFReal> bounds = { 0.0, 1.0 };
        for (const BreakPoint& breakPoint : breakPoints)
        {
            if (breakPoint.x > 0.0 && breakPoint.x < 1.0)
            {
                bounds.push_back(breakPoint.x);
            }
        }
        std::sort(bounds.begin(), bounds.end());

        constexpr PDFReal BOUND_DISTANCE = 1.0 / (1 << 30);
        std::vector<Part> parts;
        PDFReal minimum = std::numeric_limits<PDFReal>::infinity();
        PDFReal maximum = -minimum;
        for (size_t i = 1; i < bounds.size(); ++i)
        {
            const PDFReal distance = qMin(BOUND_DISTANCE, 0.25 * (bounds[i] - bounds[i - 1]));
            const PDFReal startTint = getTintValue(bounds[i - 1] + distance);
            const PDFReal endTint = getTintValue(bounds[i] - distance);
            if (!std::isfinite(startTint) || !std::isfinite(endTint))
            {
                return false;
            }
            if (startTint != endTint)
            {
                parts.push_back({ bounds[i - 1], bounds[i], startTint, endTint });
                minimum = qMin(minimum, qMin(startTint, endTint));
                maximum = qMax(maximum, qMax(startTint, endTint));
            }
        }
        if (parts.empty())
        {
            return true;
        }

        // Break points of the tint transformation. If the tint has such a value just at a bound of
        // a part, then it isn't here, and a jump of the color in the bound is searched as an unknown one.
        std::vector<BreakPoint> tintBreakPoints;
        if (!tintTransform->addBreakPoints(minimum, maximum, MAXIMUM_BREAK_POINT_COUNT, tintBreakPoints))
        {
            return false;
        }
        std::sort(tintBreakPoints.begin(), tintBreakPoints.end(), [](const BreakPoint& left, const BreakPoint& right) { return left.x < right.x; });

        for (const Part& part : parts)
        {
            const bool isIncreasing = part.startTint < part.endTint;
            const PDFReal lowTint = isIncreasing ? part.startTint : part.endTint;
            const PDFReal highTint = isIncreasing ? part.endTint : part.startTint;

            auto it = std::upper_bound(tintBreakPoints.cbegin(), tintBreakPoints.cend(), lowTint, [](PDFReal value, const BreakPoint& breakPoint) { return value < breakPoint.x; });
            for (; it != tintBreakPoints.cend() && it->x < highTint; ++it)
            {
                if (breakPoints.size() >= MAXIMUM_BREAK_POINT_COUNT)
                {
                    return false;
                }

                // Mostly the tint is linear, so the first estimate is exact
                PDFReal low = part.start;
                PDFReal high = part.end;
                PDFReal parameter = interpolate(it->x, part.startTint, part.endTint, low, high);
                constexpr int MAXIMUM_STEP_COUNT = 40;
                for (int step = 0; step < MAXIMUM_STEP_COUNT; ++step)
                {
                    const PDFReal difference = getTintValue(parameter) - it->x;
                    if (std::fabs(difference) <= 1e-12 * (highTint - lowTint))
                    {
                        break;
                    }
                    ((difference < 0.0) == isIncreasing ? low : high) = parameter;
                    parameter = 0.5 * (low + high);
                }
                breakPoints.push_back({ parameter, it->isJump });
            }
        }

        return true;
    }
};

PDFFunction::FunctionResult PDFShadingPattern::applyFunctions(const std::vector<PDFFunctionPtr>& functions, PDFReal t, PDFReal* colorBegin, PDFReal* colorEnd)
{
    if (functions.empty())
    {
        Q_ASSERT(std::distance(colorBegin, colorEnd) == 1);
        *colorBegin = t;
        return PDFFunction::FunctionResult(true);
    }

    if (functions.size() == 1)
    {
        return functions.front()->apply(&t, &t + 1, colorBegin, colorEnd);
    }

    Q_ASSERT(functions.size() == static_cast<size_t>(std::distance(colorBegin, colorEnd)));
    for (const PDFFunctionPtr& function : functions)
    {
        PDFFunction::FunctionResult result = function->apply(&t, &t + 1, colorBegin, colorBegin + 1);
        if (!result)
        {
            return result;
        }
        ++colorBegin;
    }

    return PDFFunction::FunctionResult(true);
}

PDFShadingColors PDFShadingPattern::createColors(const std::vector<PDFFunctionPtr>& functions,
                                                 PDFReal start,
                                                 PDFReal end,
                                                 bool isErrorIgnored,
                                                 const PDFCMS* cms,
                                                 RenderingIntent intent,
                                                 PDFRenderErrorReporter* reporter) const
{
    using Helper = PDFShadingSmoothnessHelper;

    // Inputs of the functions, where the color can jump, or where its change isn't smooth
    std::vector<PDFFunction::BreakPoint> breakPoints;
    bool isKnown = std::all_of(functions.cbegin(), functions.cend(), [start, end, &breakPoints](const PDFFunctionPtr& function)
    {
        return function->addBreakPoints(qMin(start, end), qMax(start, end), Helper::MAXIMUM_BREAK_POINT_COUNT, breakPoints);
    });
    for (PDFFunction::BreakPoint& breakPoint : breakPoints)
    {
        breakPoint.x = interpolate(breakPoint.x, start, end, 0.0, 1.0);
    }

    // The color space can have a tint transformation, which isn't smooth
    PDFShadingColors::Smoothness smoothness = Helper::getSmoothness(m_colorSpace.data());
    const Helper::Tint tint = Helper::getTint(m_colorSpace.data());
    if (isKnown && tint.function)
    {
        auto getTintValue = [&functions, start, end](PDFReal parameter)
        {
            PDFReal value = 0.0;
            return applyFunctions(functions, interpolate(parameter, 0.0, 1.0, start, end), &value, &value + 1) ? value : std::numeric_limits<PDFReal>::quiet_NaN();
        };
        isKnown = Helper::addTintBreakPoints(getTintValue, tint.function, breakPoints);
        smoothness = Helper::getSmoothness(tint.alternateColorSpace);
    }
    if (!isKnown)
    {
        smoothness = PDFShadingColors::Smoothness::Unknown;
    }

    std::vector<PDFReal> components(m_colorSpace->getColorComponentCount(), 0.0);
    auto getColor = [this, &functions, start, end, isErrorIgnored, &components, cms, intent, reporter](PDFReal parameter, float* color)
    {
        PDFFunction::FunctionResult result = applyFunctions(functions, interpolate(parameter, 0.0, 1.0, start, end), components.data(), components.data() + components.size());
        if (!result && !isErrorIgnored)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Error occured during mesh creation of shading: %1").arg(result.errorMessage));
        }

        const QColor rgbColor = m_colorSpace->getColor(PDFAbstractColorSpace::convertToColor(components), cms, intent, reporter);
        color[0] = rgbColor.redF();
        color[1] = rgbColor.greenF();
        color[2] = rgbColor.blueF();
    };

    // Half of a level of an 8-bit color
    return PDFShadingColors::create(3, getColor, std::move(breakPoints), smoothness, 0.5f / 255.0f);
}

const PDFAbstractColorSpace* PDFShadingPattern::getColorSpace() const
{
    return m_colorSpace.data();
}

QTransform PDFShadingPattern::getPatternSpaceToDeviceSpaceMatrix(const PDFMeshQualitySettings& settings) const
{
    return m_matrix * settings.userSpaceToDeviceSpaceMatrix;
}

QTransform PDFShadingPattern::getPatternSpaceToDeviceSpaceMatrix(const QTransform& userSpaceToDeviceSpaceMatrix) const
{
    return m_matrix * userSpaceToDeviceSpaceMatrix;
}

PDFShadingSampler* PDFShadingPattern::createSampler(QTransform userSpaceToDeviceSpaceMatrix) const
{
    Q_UNUSED(userSpaceToDeviceSpaceMatrix);

    return nullptr;
}

ShadingType PDFAxialShading::getShadingType() const
{
    return ShadingType::Axial;
}

PDFPatternPtr PDFPattern::createPattern(const PDFDictionary* colorSpaceDictionary,
                                        const PDFDocument* document,
                                        const PDFICCProfileCache* iccProfileCache,
                                        const PDFObject& object,
                                        const PDFCMS* cms,
                                        RenderingIntent intent,
                                        PDFRenderErrorReporter* reporter)
{
    const PDFObject& dereferencedObject = document->getObject(object);
    const PDFDictionary* patternDictionary = nullptr;
    QByteArray streamData;

    if (dereferencedObject.isDictionary())
    {
        patternDictionary = dereferencedObject.getDictionary();
    }
    else if (dereferencedObject.isStream())
    {
        const PDFStream* stream = dereferencedObject.getStream();
        patternDictionary = stream->getDictionary();
        streamData = document->getDecodedStream(stream);
    }

    if (patternDictionary)
    {
        PDFDocumentDataLoaderDecorator loader(document);

        const PatternType patternType = static_cast<PatternType>(loader.readIntegerFromDictionary(patternDictionary, "PatternType", static_cast<PDFInteger>(PatternType::Invalid)));
        switch (patternType)
        {
            case PatternType::Tiling:
            {
                const PDFTilingPattern::PaintType paintType = static_cast<PDFTilingPattern::PaintType>(loader.readIntegerFromDictionary(patternDictionary, "PaintType", static_cast<PDFInteger>(PDFTilingPattern::PaintType::Invalid)));
                const PDFTilingPattern::TilingType tilingType = static_cast<PDFTilingPattern::TilingType>(loader.readIntegerFromDictionary(patternDictionary, "TilingType", static_cast<PDFInteger>(PDFTilingPattern::TilingType::Invalid)));
                const QRectF boundingBox = loader.readRectangle(patternDictionary->get("BBox"), QRectF());
                const PDFReal xStep = loader.readNumberFromDictionary(patternDictionary, "XStep", 0.0);
                const PDFReal yStep = loader.readNumberFromDictionary(patternDictionary, "YStep", 0.0);
                PDFObject resources = document->getObject(patternDictionary->get("Resources"));
                QTransform matrix = loader.readMatrixFromDictionary(patternDictionary, "Matrix", QTransform());

                // Verify the data
                if (paintType != PDFTilingPattern::PaintType::Colored && paintType != PDFTilingPattern::PaintType::Uncolored)
                {
                    throw PDFException(PDFTranslationContext::tr("Invalid tiling pattern - wrong paint type %1.").arg(static_cast<PDFInteger>(paintType)));
                }
                if (tilingType != PDFTilingPattern::TilingType::ConstantSpacing && tilingType != PDFTilingPattern::TilingType::NoDistortion && tilingType != PDFTilingPattern::TilingType::ConstantSpacingAndFasterTiling)
                {
                    throw PDFException(PDFTranslationContext::tr("Invalid tiling pattern - wrong tiling type %1.").arg(static_cast<PDFInteger>(tilingType)));
                }
                if (!boundingBox.isValid())
                {
                    throw PDFException(PDFTranslationContext::tr("Invalid tiling pattern - bounding box is invalid."));
                }
                if (isZero(xStep) || isZero(yStep))
                {
                    throw PDFException(PDFTranslationContext::tr("Invalid tiling pattern - steps are invalid."));
                }

                PDFTilingPattern* pattern = new PDFTilingPattern();
                pattern->m_boundingBox = boundingBox;
                pattern->m_matrix = matrix;
                pattern->m_paintType = paintType;
                pattern->m_tilingType = tilingType;
                pattern->m_xStep = xStep;
                pattern->m_yStep = yStep;
                pattern->m_resources = resources;
                pattern->m_content = qMove(streamData);

                return PDFPatternPtr(pattern);
            }

            case PatternType::Shading:
            {
                PDFObject patternGraphicState = document->getObject(patternDictionary->get("ExtGState"));
                QTransform matrix = loader.readMatrixFromDictionary(patternDictionary, "Matrix", QTransform());
                return createShadingPattern(colorSpaceDictionary, document, iccProfileCache, patternDictionary->get("Shading"), matrix, patternGraphicState, cms, intent, reporter, false);
            }

            default:
                throw PDFException(PDFTranslationContext::tr("Invalid pattern."));
        }
    }

    throw PDFException(PDFTranslationContext::tr("Invalid pattern."));
}

PDFPatternPtr PDFPattern::createShadingPattern(const PDFDictionary* colorSpaceDictionary,
                                               const PDFDocument* document,
                                               const PDFICCProfileCache* iccProfileCache,
                                               const PDFObject& shadingObject,
                                               const QTransform& matrix,
                                               const PDFObject& patternGraphicState,
                                               const PDFCMS* cms,
                                               RenderingIntent intent,
                                               PDFRenderErrorReporter* reporter,
                                               bool ignoreBackgroundColor)
{
    const PDFObject& dereferencedShadingObject = document->getObject(shadingObject);
    if (!dereferencedShadingObject.isDictionary() && !dereferencedShadingObject.isStream())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid shading."));
    }

    PDFDocumentDataLoaderDecorator loader(document);
    const PDFDictionary* shadingDictionary = nullptr;
    const PDFStream* stream = nullptr;

    if (dereferencedShadingObject.isDictionary())
    {
        shadingDictionary = dereferencedShadingObject.getDictionary();
    }
    else if (dereferencedShadingObject.isStream())
    {
        stream = dereferencedShadingObject.getStream();
        shadingDictionary = stream->getDictionary();
    }

    // Parse common data for all shadings
    PDFColorSpacePointer colorSpace = PDFAbstractColorSpace::createColorSpace(colorSpaceDictionary, document, iccProfileCache, document->getObject(shadingDictionary->get("ColorSpace")));

    if (colorSpace->asPatternColorSpace())
    {
        throw PDFException(PDFTranslationContext::tr("Pattern color space is not valid for shading patterns."));
    }

    QColor backgroundColor;
    PDFColor originalBackgroundColor;
    if (!ignoreBackgroundColor)
    {
        std::vector<PDFReal> backgroundColorValues = loader.readNumberArrayFromDictionary(shadingDictionary, "Background");
        if (!backgroundColorValues.empty())
        {
            backgroundColor = colorSpace->getCheckedColor(PDFAbstractColorSpace::convertToColor(backgroundColorValues), cms, intent, reporter);
        }

        originalBackgroundColor.resize(backgroundColorValues.size());
        for (size_t i = 0; i < backgroundColorValues.size(); ++i)
        {
            originalBackgroundColor[i] = backgroundColorValues[i];
        }
    }
    QRectF boundingBox = loader.readRectangle(shadingDictionary->get("BBox"), QRectF());
    bool antialias = loader.readBooleanFromDictionary(shadingDictionary, "AntiAlias", false);
    const PDFObject& extendObject = document->getObject(shadingDictionary->get("Extend"));
    bool extendStart = false;
    bool extendEnd = false;
    if (extendObject.isArray())
    {
        const PDFArray* array = extendObject.getArray();
        if (array->getCount() != 2)
        {
            throw PDFException(PDFTranslationContext::tr("Invalid shading pattern extends. Expected 2, but %1 provided.").arg(array->getCount()));
        }

        extendStart = loader.readBoolean(array->getItem(0), false);
        extendEnd = loader.readBoolean(array->getItem(1), false);
    }
    std::vector<PDFFunctionPtr> functions;
    const PDFObject& functionsObject = document->getObject(shadingDictionary->get("Function"));
    if (functionsObject.isArray())
    {
        const PDFArray* functionsArray = functionsObject.getArray();
        functions.reserve(functionsArray->getCount());
        for (size_t i = 0, functionCount = functionsArray->getCount(); i < functionCount; ++i)
        {
            functions.push_back(PDFFunction::createFunction(document, functionsArray->getItem(i)));
        }
    }
    else if (!functionsObject.isNull())
    {
        functions.push_back(PDFFunction::createFunction(document, functionsObject));
    }

    const ShadingType shadingType = static_cast<ShadingType>(loader.readIntegerFromDictionary(shadingDictionary, "ShadingType", static_cast<PDFInteger>(ShadingType::Invalid)));
    switch (shadingType)
    {
        case ShadingType::Function:
        {
            PDFFunctionShading* functionShading = new PDFFunctionShading();
            PDFPatternPtr result(functionShading);

            std::vector<PDFReal> functionDomain = loader.readNumberArrayFromDictionary(shadingDictionary, "Domain", { 0.0, 1.0, 0.0, 1.0 });
            if (functionDomain.size() != 4)
            {
                throw PDFException(PDFTranslationContext::tr("Invalid function shading pattern domain. Expected 4 values, but %1 provided.").arg(functionDomain.size()));
            }
            if (functionDomain[1] < functionDomain[0] || functionDomain[3] < functionDomain[2])
            {
                throw PDFException(PDFTranslationContext::tr("Invalid function shading pattern domain. Invalid domain ranges."));
            }

            QTransform domainToTargetTransform = loader.readMatrixFromDictionary(shadingDictionary, "Matrix", QTransform());

            size_t colorComponentCount = colorSpace->getColorComponentCount();
            if (functions.size() != 1 && colorComponentCount != functions.size())
            {
                throw PDFException(PDFTranslationContext::tr("Invalid axial shading pattern color functions. Expected %1 functions, but %2 provided.").arg(int(colorComponentCount)).arg(int(functions.size())));
            }

            // Load items for function shading
            functionShading->m_antiAlias = antialias;
            functionShading->m_backgroundColor = backgroundColor;
            functionShading->m_originalBackgroundColor = qMove(originalBackgroundColor);
            functionShading->m_colorSpace = colorSpace;
            functionShading->m_boundingBox = boundingBox;
            functionShading->m_domain = QRectF(functionDomain[0], functionDomain[2], functionDomain[1] - functionDomain[0], functionDomain[3] - functionDomain[2]);
            functionShading->m_domainToTargetTransform = domainToTargetTransform;
            functionShading->m_functions = qMove(functions);
            functionShading->m_matrix = matrix;
            functionShading->m_patternGraphicState = patternGraphicState;

            return result;
        }

        case ShadingType::Axial:
        {
            PDFAxialShading* axialShading = new PDFAxialShading();
            PDFPatternPtr result(axialShading);

            std::vector<PDFReal> coordinates = loader.readNumberArrayFromDictionary(shadingDictionary, "Coords");
            if (coordinates.size() != 4)
            {
                throw PDFException(PDFTranslationContext::tr("Invalid axial shading pattern coordinates. Expected 4, but %1 provided.").arg(coordinates.size()));
            }

            std::vector<PDFReal> domain = loader.readNumberArrayFromDictionary(shadingDictionary, "Domain");
            if (domain.empty())
            {
                domain = { 0.0, 1.0 };
            }
            if (domain.size() != 2)
            {
                throw PDFException(PDFTranslationContext::tr("Invalid axial shading pattern domain. Expected 2, but %1 provided.").arg(domain.size()));
            }

            size_t colorComponentCount = colorSpace->getColorComponentCount();
            if (functions.size() != 1 && colorComponentCount != functions.size())
            {
                throw PDFException(PDFTranslationContext::tr("Invalid axial shading pattern color functions. Expected %1 functions, but %2 provided.").arg(int(colorComponentCount)).arg(int(functions.size())));
            }

            // Load items for axial shading
            axialShading->m_antiAlias = antialias;
            axialShading->m_backgroundColor = backgroundColor;
            axialShading->m_originalBackgroundColor = qMove(originalBackgroundColor);
            axialShading->m_colorSpace = colorSpace;
            axialShading->m_boundingBox = boundingBox;
            axialShading->m_domainStart = domain[0];
            axialShading->m_domainEnd = domain[1];
            axialShading->m_startPoint = QPointF(coordinates[0], coordinates[1]);
            axialShading->m_endPoint = QPointF(coordinates[2], coordinates[3]);
            axialShading->m_extendStart = extendStart;
            axialShading->m_extendEnd = extendEnd;
            axialShading->m_functions = qMove(functions);
            axialShading->m_matrix = matrix;
            axialShading->m_patternGraphicState = patternGraphicState;

            return result;
        }

        case ShadingType::Radial:
        {
            PDFRadialShading* radialShading = new PDFRadialShading();
            PDFPatternPtr result(radialShading);

            std::vector<PDFReal> coordinates = loader.readNumberArrayFromDictionary(shadingDictionary, "Coords");
            if (coordinates.size() != 6)
            {
                throw PDFException(PDFTranslationContext::tr("Invalid radial shading pattern coordinates. Expected 6, but %1 provided.").arg(coordinates.size()));
            }

            std::vector<PDFReal> domain = loader.readNumberArrayFromDictionary(shadingDictionary, "Domain");
            if (domain.empty())
            {
                domain = { 0.0, 1.0 };
            }
            if (domain.size() != 2)
            {
                throw PDFException(PDFTranslationContext::tr("Invalid radial shading pattern domain. Expected 2, but %1 provided.").arg(domain.size()));
            }

            size_t colorComponentCount = colorSpace->getColorComponentCount();
            if (functions.size() != 1 && colorComponentCount != functions.size())
            {
                throw PDFException(PDFTranslationContext::tr("Invalid radial shading pattern color functions. Expected %1 functions, but %2 provided.").arg(int(colorComponentCount)).arg(int(functions.size())));
            }

            if (coordinates[2] < 0.0 || coordinates[5] < 0.0)
            {
                throw PDFException(PDFTranslationContext::tr("Radial shading cannot have negative circle radius."));
            }

            // Load items for axial shading
            radialShading->m_antiAlias = antialias;
            radialShading->m_backgroundColor = backgroundColor;
            radialShading->m_originalBackgroundColor = qMove(originalBackgroundColor);
            radialShading->m_colorSpace = colorSpace;
            radialShading->m_boundingBox = boundingBox;
            radialShading->m_domainStart = domain[0];
            radialShading->m_domainEnd = domain[1];
            radialShading->m_startPoint = QPointF(coordinates[0], coordinates[1]);
            radialShading->m_r0 = coordinates[2];
            radialShading->m_endPoint = QPointF(coordinates[3], coordinates[4]);
            radialShading->m_r1 = coordinates[5];
            radialShading->m_extendStart = extendStart;
            radialShading->m_extendEnd = extendEnd;
            radialShading->m_functions = qMove(functions);
            radialShading->m_matrix = matrix;
            radialShading->m_patternGraphicState = patternGraphicState;

            return result;
        }

        case ShadingType::FreeFormGouradTriangle:
        case ShadingType::LatticeFormGouradTriangle:
        case ShadingType::CoonsPatchMesh:
        case ShadingType::TensorProductPatchMesh:
        {
            PDFLatticeFormGouradTriangleShading* latticeFormGouradTriangleShading = nullptr;
            PDFType4567Shading* type4567Shading = nullptr;

            switch (shadingType)
            {
                case ShadingType::FreeFormGouradTriangle:
                {
                    type4567Shading = new PDFFreeFormGouradTriangleShading();
                    break;
                }

                case ShadingType::LatticeFormGouradTriangle:
                {
                    latticeFormGouradTriangleShading = new PDFLatticeFormGouradTriangleShading();
                    type4567Shading = latticeFormGouradTriangleShading;
                    break;
                }

                case ShadingType::CoonsPatchMesh:
                {
                    type4567Shading = new PDFCoonsPatchShading;
                    break;
                }

                case ShadingType::TensorProductPatchMesh:
                {
                    type4567Shading = new PDFTensorProductPatchShading;
                    break;
                }

                default:
                {
                    Q_ASSERT(false);
                    break;
                }
            }

            PDFPatternPtr result(type4567Shading);

            PDFInteger bitsPerCoordinate = loader.readIntegerFromDictionary(shadingDictionary, "BitsPerCoordinate", -1);
            if (!contains(bitsPerCoordinate, std::initializer_list<PDFInteger>{ 1, 2, 4, 8, 12, 16, 24, 32 }))
            {
                throw PDFException(PDFTranslationContext::tr("Invalid bits per coordinate (%1) for shading.").arg(bitsPerCoordinate));
            }
            PDFInteger bitsPerComponent = loader.readIntegerFromDictionary(shadingDictionary, "BitsPerComponent", -1);
            if (!contains(bitsPerComponent, std::initializer_list<PDFInteger>{ 1, 2, 4, 8, 12, 16 }))
            {
                throw PDFException(PDFTranslationContext::tr("Invalid bits per component (%1) for shading.").arg(bitsPerComponent));
            }

            std::vector<PDFReal> decode = loader.readNumberArrayFromDictionary(shadingDictionary, "Decode");
            if (!functions.empty())
            {
                if (decode.size() != 6)
                {
                    throw PDFException(PDFTranslationContext::tr("Invalid domain for shading. Expected size is 6, actual size is %1.").arg(decode.size()));
                }
            }
            else
            {
                const size_t expectedSize = colorSpace->getColorComponentCount() * 2 + 4;
                if (decode.size() != expectedSize)
                {
                    throw PDFException(PDFTranslationContext::tr("Invalid domain for shading. Expected size is %1, actual size is %2.").arg(expectedSize).arg(decode.size()));
                }
            }

            type4567Shading->m_antiAlias = antialias;
            type4567Shading->m_backgroundColor = backgroundColor;
            type4567Shading->m_originalBackgroundColor = qMove(originalBackgroundColor);
            type4567Shading->m_colorSpace = colorSpace;
            type4567Shading->m_boundingBox = boundingBox;
            type4567Shading->m_matrix = matrix;
            type4567Shading->m_patternGraphicState = patternGraphicState;
            type4567Shading->m_bitsPerCoordinate = static_cast<uint8_t>(bitsPerCoordinate);
            type4567Shading->m_bitsPerComponent = static_cast<uint8_t>(bitsPerComponent);
            type4567Shading->m_xmin = decode[0];
            type4567Shading->m_xmax = decode[1];
            type4567Shading->m_ymin = decode[2];
            type4567Shading->m_ymax = decode[3];
            type4567Shading->m_limits = std::vector<PDFReal>(std::next(decode.cbegin(), 4), decode.cend());
            type4567Shading->m_colorComponentCount = !functions.empty() ? 1 : colorSpace->getColorComponentCount();
            type4567Shading->m_functions = qMove(functions);
            type4567Shading->m_data = document->getDecodedStream(stream);

            if (type4567Shading->m_functions.empty() && colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Indexed)
            {
                const PDFIndexedColorSpace* indexedColorSpace = static_cast<const PDFIndexedColorSpace*>(colorSpace.data());
                type4567Shading->m_indexedColorSpace = colorSpace;
                type4567Shading->m_colorSpace = indexedColorSpace->getBaseColorSpace();

                PDFColor& shadingBackgroundColor = type4567Shading->m_originalBackgroundColor;
                if (shadingBackgroundColor.size() == 1)
                {
                    shadingBackgroundColor = type4567Shading->getBaseColor(shadingBackgroundColor[0]);
                }
            }

            switch (shadingType)
            {
                case ShadingType::FreeFormGouradTriangle:
                case ShadingType::CoonsPatchMesh:
                case ShadingType::TensorProductPatchMesh:
                {
                    PDFInteger bitsPerFlag = loader.readIntegerFromDictionary(shadingDictionary, "BitsPerFlag", -1);
                    if (!contains(bitsPerFlag, std::initializer_list<PDFInteger>{ 2, 4, 8 }))
                    {
                        throw PDFException(PDFTranslationContext::tr("Invalid bits per flag (%1) for shading.").arg(bitsPerFlag));
                    }
                    type4567Shading->m_bitsPerFlag = bitsPerFlag;
                    break;
                }

                case ShadingType::LatticeFormGouradTriangle:
                {
                    latticeFormGouradTriangleShading->m_verticesPerRow = loader.readIntegerFromDictionary(shadingDictionary, "VerticesPerRow", -1);
                    if (latticeFormGouradTriangleShading->m_verticesPerRow < 2)
                    {
                        throw PDFException(PDFTranslationContext::tr("Invalid vertices per row (%1) for lattice-form gourad triangle meshing.").arg(latticeFormGouradTriangleShading->m_verticesPerRow));
                    }
                    break;
                }

                default:
                    break;
            }

            return result;
        }

        default:
        {
            throw PDFException(PDFTranslationContext::tr("Invalid shading pattern type (%1).").arg(static_cast<PDFInteger>(shadingType)));
        }
    }
}

class PDFFunctionShadingSampler : public PDFShadingSampler
{
public:
    PDFFunctionShadingSampler(const PDFFunctionShading* functionShadingPattern, QTransform userSpaceToDeviceSpaceMatrix) :
        PDFShadingSampler(functionShadingPattern),
        m_functionShadingPattern(functionShadingPattern),
        m_domain(functionShadingPattern->getDomain())
    {
        QTransform patternSpaceToDeviceSpaceMatrix = functionShadingPattern->getMatrix() * userSpaceToDeviceSpaceMatrix;
        QTransform domainToDeviceSpaceMatrix = functionShadingPattern->getDomainToTargetTransform() * patternSpaceToDeviceSpaceMatrix;

        if (domainToDeviceSpaceMatrix.isInvertible())
        {
            m_deviceSpaceToDomainMatrix = domainToDeviceSpaceMatrix.inverted();
        }
        else
        {
            m_deviceSpaceToDomainMatrix = QTransform();
        }
    }

    virtual bool sample(const QPointF& devicePoint, PDFColorBuffer outputBuffer, int limit) const override
    {
        Q_UNUSED(limit);

        if (!m_pattern->getColorSpace() || m_pattern->getColorSpace()->getColorComponentCount() != outputBuffer.size())
        {
            // Invalid color space, or invalid color buffer
            return false;
        }

        QPointF domainPoint = m_deviceSpaceToDomainMatrix.map(devicePoint);

        if (!m_domain.contains(domainPoint))
        {
            return fillBackgroundColor(outputBuffer);
        }

        const auto& functions = m_functionShadingPattern->getFunctions();
        std::array<PDFReal, PDF_MAX_COLOR_COMPONENTS> colorBuffer = { };

        if (colorBuffer.size() < outputBuffer.size())
        {
            // Jakub Melka: Too much colors - we cant process it
            return false;
        }

        std::array<PDFReal, 2> input = { domainPoint.x(), domainPoint.y() };

        if (functions.size() == 1)
        {
            Q_ASSERT(outputBuffer.size() <= colorBuffer.size());
            PDFFunction::FunctionResult result = functions.front()->apply(input.data(), input.data() + input.size(), colorBuffer.data(), colorBuffer.data() + outputBuffer.size());

            if (!result)
            {
                // Function call failed
                return false;
            }
        }
        else
        {
            if (functions.size() != outputBuffer.size())
            {
                // Invalid number of functions
                return false;
            }

            Q_ASSERT(outputBuffer.size() <= colorBuffer.size());
            for (size_t i = 0, count = outputBuffer.size(); i < count; ++i)
            {
                PDFFunction::FunctionResult result = functions[i]->apply(input.data(), input.data() + input.size(), colorBuffer.data() + i, colorBuffer.data() + i + 1);

                if (!result)
                {
                    // Function call failed
                    return false;
                }
            }
        }

        for (size_t i = 0, count = outputBuffer.size(); i < count; ++i)
        {
            outputBuffer[i] = colorBuffer[i];
        }

        return true;
    }

private:
    const PDFFunctionShading* m_functionShadingPattern;
    QRectF m_domain;
    QTransform m_deviceSpaceToDomainMatrix;
};

ShadingType PDFFunctionShading::getShadingType() const
{
    return ShadingType::Function;
}

PDFMesh PDFFunctionShading::createMesh(const PDFMeshQualitySettings& settings,
                                       const PDFCMS* cms,
                                       RenderingIntent intent,
                                       PDFRenderErrorReporter* reporter,
                                       const PDFOperationControl* operationControl,
                                       PDFMeshLimit* limit) const
{
    if (isNoneColorSpace())
    {
        return PDFMesh();
    }

    PDFMesh mesh = createEmptyMesh(settings);

    QTransform domainToDeviceSpaceMatrix = m_domainToTargetTransform * getPatternSpaceToDeviceSpaceMatrix(settings);
    if (!domainToDeviceSpaceMatrix.isInvertible())
    {
        // The domain has no area in the device space
        return mesh;
    }
    QTransform deviceSpaceToDomainMatrix = domainToDeviceSpaceMatrix.inverted();

    // Only the visible part of the domain is divided
    const QRectF domain = m_domain.intersected(deviceSpaceToDomainMatrix.mapRect(settings.deviceSpaceMeshingArea));
    if (!domain.isValid())
    {
        return mesh;
    }
    QLineF topLine(domain.topLeft(), domain.topRight());
    QLineF leftLine(domain.topLeft(), domain.bottomLeft());

    QLineF topLineDS = domainToDeviceSpaceMatrix.map(topLine);
    QLineF leftLineDS = domainToDeviceSpaceMatrix.map(leftLine);

    const size_t colorComponents = m_colorSpace->getColorComponentCount();
    auto resolutions = { settings.preferredMeshResolution,
                         interpolate(0.25, 0.0, 1.0, settings.preferredMeshResolution, settings.minimalMeshResolution),
                         interpolate(0.50, 0.0, 1.0, settings.preferredMeshResolution, settings.minimalMeshResolution),
                         interpolate(0.75, 0.0, 1.0, settings.preferredMeshResolution, settings.minimalMeshResolution),
                         settings.minimalMeshResolution
                       };

    for (PDFReal resolution : resolutions)
    {
        // The visible part can be much larger than the meshing area, if the matrix is skewed
        constexpr PDFReal MAXIMUM_CELL_COUNT = MAXIMUM_TRIANGLE_COUNT / 2;
        PDFReal xSteps = qBound(2.0, std::floor(topLineDS.length() / resolution), MAXIMUM_CELL_COUNT);
        PDFReal ySteps = qBound(2.0, std::floor(leftLineDS.length() / resolution), MAXIMUM_CELL_COUNT);
        const bool isReduced = !limit && xSteps * ySteps > MAXIMUM_CELL_COUNT;
        if (isReduced)
        {
            const PDFReal ratio = std::sqrt(MAXIMUM_CELL_COUNT / (xSteps * ySteps));
            xSteps = qBound(2.0, std::floor(xSteps * ratio), MAXIMUM_CELL_COUNT / 2.0);
            ySteps = qBound(2.0, std::floor(ySteps * ratio), std::floor(MAXIMUM_CELL_COUNT / xSteps));
        }
        const PDFReal xStep = 1.0 / xSteps;
        const PDFReal yStep = 1.0 / ySteps;

        if (limit && (isOverLimit(limit, 2.0 * (xSteps + 1.0) * (ySteps + 1.0)) || PDFOperationControl::isOperationCanceled(operationControl)))
        {
            // Two triangles per cell of the grid: refused before the grid is allocated
            return PDFMesh();
        }

        // Prepare x/y ordinates array for given resolution
        std::vector<PDFReal> xOrdinates;
        std::vector<PDFReal> yOrdinates;
        xOrdinates.reserve(xSteps + 1);
        yOrdinates.reserve(ySteps + 1);

        for (PDFReal x = 0.0; x <= 1.0; x += xStep)
        {
            xOrdinates.push_back(x);
        }
        if (xOrdinates.back() + PDF_EPSILON >= 1.0)
        {
            xOrdinates.pop_back();
        }
        xOrdinates.push_back(1.0);

        for (PDFReal y = 0.0; y <= 1.0; y += yStep)
        {
            yOrdinates.push_back(y);
        }
        if (yOrdinates.back() + PDF_EPSILON >= 1.0)
        {
            yOrdinates.pop_back();
        }
        yOrdinates.push_back(1.0);

        // We have determined x/y ordinates. Now we must create result array with colors,
        // which for each x/y ordinate tells us, what color in the given position is.
        const size_t rowCount = yOrdinates.size();
        const size_t columnCount = xOrdinates.size();
        const size_t nodesCount = rowCount * columnCount;
        const size_t stride = columnCount * colorComponents;

        std::vector<size_t> indices;
        indices.resize(nodesCount, 0);
        std::iota(indices.begin(), indices.end(), 0);

        auto indexToRowColumn = [columnCount](size_t index) -> std::pair<size_t, size_t>
        {
            return std::make_pair(index / columnCount, index % columnCount);
        };

        auto rowColumnToIndex = [columnCount](size_t row, size_t column) -> size_t
        {
            return row * columnCount + column;
        };

        auto rowColumnToFirstColorComponent = [stride, colorComponents](size_t row, size_t column) -> size_t
        {
            return row * stride + column * colorComponents;
        };

        const bool isSingleFunction = m_functions.size() == 1;
        std::vector<PDFReal> sourceColorBuffer;
        sourceColorBuffer.resize(indices.size() * colorComponents, 0.0);

        std::vector<QPointF> gridPoints;
        gridPoints.resize(nodesCount);

        QMutex functionErrorMutex;
        PDFFunction::FunctionResult functionError(true);

        // Computes the color in the point of the domain. The first error is stored.
        auto evaluateFunctions = [this, isSingleFunction, &functionErrorMutex, &functionError](const QPointF& point, PDFReal* colorBegin, PDFReal* colorEnd)
        {
            const std::array<PDFReal, 2> uv = { point.x(), point.y() };
            for (const PDFFunctionPtr& function : m_functions)
            {
                PDFReal* functionEnd = isSingleFunction ? colorEnd : colorBegin + 1;
                const PDFFunction::FunctionResult result = function->apply(uv.data(), uv.data() + uv.size(), colorBegin, functionEnd);
                if (!result)
                {
                    QMutexLocker lock(&functionErrorMutex);
                    if (functionError)
                    {
                        functionError = result;
                    }
                }
                colorBegin = functionEnd;
            }
        };

        auto setColor = [&](size_t index)
        {
            auto [row, column] = indexToRowColumn(index);
            QPointF nodeDS = topLineDS.pointAt(xOrdinates[column]) + leftLineDS.pointAt(yOrdinates[row]) - topLineDS.p1();
            QPointF node = deviceSpaceToDomainMatrix.map(nodeDS);
            const size_t colorComponentIndex = rowColumnToFirstColorComponent(row, column);
            Q_ASSERT(colorComponentIndex <= sourceColorBuffer.size());

            gridPoints[index] = nodeDS;

            PDFReal* sourceColorBegin = sourceColorBuffer.data() + colorComponentIndex;
            PDFReal* sourceColorEnd = sourceColorBegin + colorComponents;

            evaluateFunctions(node, sourceColorBegin, sourceColorEnd);
        };

        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, indices.cbegin(), indices.cend(), setColor);

        if (!functionError)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Error occured during mesh generation of shading: %1").arg(functionError.errorMessage));
        }

        // Check the colors, if mesh is bad, then refine it
        std::atomic_bool isMeshOK = true;
        auto validateMesh = [&](size_t index)
        {
            if (!isMeshOK.load(std::memory_order_relaxed))
            {
                return;
            }

            auto [row, column] = indexToRowColumn(index);
            const size_t colorComponentIndex = rowColumnToFirstColorComponent(row, column);

            // Check, if color left doesn't differ too much
            if (column > 0)
            {
                const size_t colorOtherComponentIndex = rowColumnToFirstColorComponent(row, column - 1);
                for (size_t i = 0; i < colorComponents; ++i)
                {
                    if (std::fabs(sourceColorBuffer[colorComponentIndex + i] - sourceColorBuffer[colorOtherComponentIndex + i]) > settings.tolerance)
                    {
                        isMeshOK.store(false, std::memory_order_relaxed);
                        return;
                    }
                }
            }

            if (row > 0)
            {
                const size_t colorOtherComponentIndex = rowColumnToFirstColorComponent(row - 1, column);
                for (size_t i = 0; i < colorComponents; ++i)
                {
                    if (std::fabs(sourceColorBuffer[colorComponentIndex + i] - sourceColorBuffer[colorOtherComponentIndex + i]) > settings.tolerance)
                    {
                        isMeshOK.store(false, std::memory_order_relaxed);
                        return;
                    }
                }
            }
        };
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, indices.cbegin(), indices.cend(), validateMesh);
        if (!isMeshOK && !isReduced && resolution != settings.minimalMeshResolution)
        {
            continue;
        }

        // Now, we are ready to generate the mesh
        std::vector<QRgb> colors;
        colors.resize(rowCount * columnCount, QRgb());

        mesh.setVertices(qMove(gridPoints));
        std::vector<PDFMesh::Triangle> triangles;
        triangles.resize((rowCount - 1) * (columnCount - 1) * 2);

        auto generateTriangle = [&](size_t index)
        {
            auto [row, column] = indexToRowColumn(index);
                    if (row == 0 || column == 0)
            {
                return;
            }

            Q_ASSERT(index == rowColumnToIndex(row, column));

            const size_t triangleIndex1 = ((row - 1) * (columnCount - 1) + column - 1) * 2;
            const size_t triangleIndex2 = triangleIndex1 + 1;
            const size_t v1 = rowColumnToIndex(row - 1, column - 1);
            const size_t v2 = rowColumnToIndex(row - 1, column);
            const size_t v3 = index;
            const size_t v4 = rowColumnToIndex(row, column - 1);
            std::vector<PDFReal> colorBuffer;
            colorBuffer.resize(colorComponents, 0.0);

            auto calculateColor = [&](const PDFMesh::Triangle& triangle)
            {
                QPointF centerDS = mesh.getTriangleCenter(triangle);
                QPointF center = deviceSpaceToDomainMatrix.map(centerDS);

                evaluateFunctions(center, colorBuffer.data(), colorBuffer.data() + colorBuffer.size());
                return m_colorSpace->getColor(PDFAbstractColorSpace::convertToColor(colorBuffer), cms, intent, reporter);
            };

            PDFMesh::Triangle triangle1;
            triangle1.v1 = static_cast<uint32_t>(v1);
            triangle1.v2 = static_cast<uint32_t>(v2);
            triangle1.v3 = static_cast<uint32_t>(v3);
            triangle1.color = calculateColor(triangle1).rgba64().toArgb32();

            PDFMesh::Triangle triangle2;
            triangle2.v1 = static_cast<uint32_t>(v3);
            triangle2.v2 = static_cast<uint32_t>(v4);
            triangle2.v3 = static_cast<uint32_t>(v1);
            triangle2.color = calculateColor(triangle2).rgba64().toArgb32();

            triangles[triangleIndex1] = triangle1;
            triangles[triangleIndex2] = triangle2;
        };
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, indices.cbegin(), indices.cend(), generateTriangle);
        mesh.setTriangles(qMove(triangles));

        if (!functionError)
        {
            throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Error occured during mesh generation of shading: %1").arg(functionError.errorMessage));
        }

        break;
    }

    return mesh;
}

PDFShadingSampler* PDFFunctionShading::createSampler(QTransform userSpaceToDeviceSpaceMatrix) const
{
    return new PDFFunctionShadingSampler(this, userSpaceToDeviceSpaceMatrix);
}

PDFFunction::FunctionResult PDFSingleDimensionShading::getShadingColor(PDFReal parameter, PDFReal* colorBegin, PDFReal* colorEnd) const
{
    return applyFunctions(m_functions, interpolate(parameter, 0.0, 1.0, m_domainStart, m_domainEnd), colorBegin, colorEnd);
}

PDFMesh PDFSingleDimensionShading::createMesh(const PDFMeshQualitySettings& settings,
                                              const PDFCMS* cms,
                                              RenderingIntent intent,
                                              PDFRenderErrorReporter* reporter,
                                              const PDFOperationControl* operationControl,
                                              PDFMeshLimit* limit) const
{
    Q_UNUSED(operationControl);
    Q_UNUSED(limit);

    if (isNoneColorSpace())
    {
        return PDFMesh();
    }

    PDFMesh mesh = createEmptyMesh(settings);

    const PDFShadingGeometry geometry = getGeometry();
    const QTransform matrix = getPatternSpaceToDeviceSpaceMatrix(settings);
    if (!geometry.isEmpty() && matrix.isInvertible())
    {
        mesh.setGradient(PDFShadingGradient(geometry, createColors(m_functions, m_domainStart, m_domainEnd, false, cms, intent, reporter), matrix, settings.deviceSpaceMeshingArea));
    }

    return mesh;
}

/// Sampler of the axial and radial shadings
class PDFSingleDimensionShadingSampler : public PDFShadingSampler
{
public:
    PDFSingleDimensionShadingSampler(const PDFSingleDimensionShading* shadingPattern, const QTransform& userSpaceToDeviceSpaceMatrix) :
        PDFShadingSampler(shadingPattern),
        m_shadingPattern(shadingPattern)
    {
        const QTransform patternSpaceToDeviceSpaceMatrix = shadingPattern->getPatternSpaceToDeviceSpaceMatrix(userSpaceToDeviceSpaceMatrix);
        if (patternSpaceToDeviceSpaceMatrix.isInvertible())
        {
            m_geometry = shadingPattern->getGeometry();
            m_deviceSpaceToPatternSpaceMatrix = patternSpaceToDeviceSpaceMatrix.inverted();
        }
    }

    virtual bool sample(const QPointF& devicePoint, PDFColorBuffer outputBuffer, int limit) const override
    {
        Q_UNUSED(limit);

        std::array<PDFReal, PDF_MAX_COLOR_COMPONENTS> colorBuffer = { };
        if (!m_pattern->getColorSpace() || m_pattern->getColorSpace()->getColorComponentCount() != outputBuffer.size() || colorBuffer.size() < outputBuffer.size())
        {
            // Invalid color space, invalid color buffer, or too much colors
            return false;
        }

        const PDFReal parameter = m_geometry.getParameter(m_deviceSpaceToPatternSpaceMatrix.map(devicePoint));
        if (!PDFShadingGeometry::isPainted(parameter))
        {
            return fillBackgroundColor(outputBuffer);
        }

        if (!m_shadingPattern->getShadingColor(parameter, colorBuffer.data(), colorBuffer.data() + outputBuffer.size()))
        {
            // Function call failed
            return false;
        }

        for (size_t i = 0, count = outputBuffer.size(); i < count; ++i)
        {
            outputBuffer[i] = static_cast<PDFColorComponent>(colorBuffer[i]);
        }

        return true;
    }

private:
    const PDFSingleDimensionShading* m_shadingPattern;
    PDFShadingGeometry m_geometry;
    QTransform m_deviceSpaceToPatternSpaceMatrix;
};

PDFShadingSampler* PDFSingleDimensionShading::createSampler(QTransform userSpaceToDeviceSpaceMatrix) const
{
    return new PDFSingleDimensionShadingSampler(this, userSpaceToDeviceSpaceMatrix);
}

PDFShadingGeometry PDFAxialShading::getGeometry() const
{
    return PDFShadingGeometry::createAxial(m_startPoint, m_endPoint, m_extendStart, m_extendEnd);
}

PDFShadingGeometry PDFRadialShading::getGeometry() const
{
    return PDFShadingGeometry::createRadial(m_startPoint, m_r0, m_endPoint, m_r1, m_extendStart, m_extendEnd);
}

void PDFMesh::paint(QPainter* painter, PDFReal alpha, const QRectF& deviceClip) const
{
    if ((m_triangles.empty() && m_gradient.isEmpty() && !hasBackground()) || !painter->isActive())
    {
        return;
    }

    const QPaintEngine::Type engineType = painter->paintEngine()->type();
    const bool isVectorFile = engineType == QPaintEngine::Pdf || engineType == QPaintEngine::SVG || engineType == QPaintEngine::Picture;
    if (isVectorFile && alpha >= 1.0)
    {
        paintVectorFile(painter);
        return;
    }

    PDFPainterStateGuard guard(painter);
    const QTransform worldTransform = painter->worldTransform();
    const QTransform deviceTransform = painter->deviceTransform();
    if (!worldTransform.isInvertible() || !deviceTransform.isInvertible())
    {
        // The mesh has no area on the device
        return;
    }

    const QRectF gradientArea = m_gradient.isEmpty() ? QRectF() : m_gradient.getArea();
    const std::array ranges = { PDFDeviceGeometry::getRange(deviceTransform.mapRect(gradientArea)), PDFDeviceGeometry::getRange(m_backgroundPath, deviceTransform),
                                PDFDeviceGeometry::getRange(m_boundingPath, deviceTransform), PDFDeviceGeometry::getRange(m_shadingPath, deviceTransform) };
    if (std::find(ranges.cbegin(), ranges.cend(), PDFDeviceGeometry::Range::Invalid) != ranges.cend())
    {
        return;
    }

    std::vector<QPointF> vertices = m_vertices;
    PDFReal left = std::numeric_limits<PDFReal>::infinity();
    PDFReal top = std::numeric_limits<PDFReal>::infinity();
    PDFReal right = -left;
    PDFReal bottom = -top;
    for (QPointF& vertex : vertices)
    {
        vertex = deviceTransform.map(vertex);
        if (!std::isfinite(vertex.x()) || !std::isfinite(vertex.y()))
        {
            return;
        }
        left = qMin(left, vertex.x());
        top = qMin(top, vertex.y());
        right = qMax(right, vertex.x());
        bottom = qMax(bottom, vertex.y());
    }

    auto addRect = [&](const QRectF& rect)
    {
        const QRectF deviceRect = deviceTransform.mapRect(rect);
        left = qMin(left, deviceRect.left());
        top = qMin(top, deviceRect.top());
        right = qMax(right, deviceRect.right());
        bottom = qMax(bottom, deviceRect.bottom());
    };
    if (!m_gradient.isEmpty())
    {
        addRect(m_gradient.getArea());
    }
    if (hasBackground())
    {
        addRect(m_backgroundPath.controlPointRect());
    }

    // Only the visible part of the mesh is painted: in the device, in the clip, in the area of the mesh and in the
    // bounding path. The size of a vector file doesn't have to be known (it has an empty window).
    std::vector<QRectF> limits;
    if (deviceClip.isValid())
    {
        limits.push_back(deviceClip);
    }
    if (painter->hasClipping())
    {
        limits.push_back(deviceTransform.mapRect(painter->clipBoundingRect()).adjusted(-1.0, -1.0, 1.0, 1.0));
    }

    // It is exactly a translation (mostly by zero), so the picture is copied without resampling
    painter->setWorldTransform(QTransform());
    const QTransform windowToDevice = painter->deviceTransform();
    if (!isVectorFile || !painter->window().isEmpty())
    {
        limits.push_back(windowToDevice.mapRect(QRectF(painter->window())));
    }
    if (m_area.isValid())
    {
        limits.push_back(deviceTransform.mapRect(m_area));
    }
    if (!m_boundingPath.isEmpty())
    {
        limits.push_back(deviceTransform.mapRect(m_boundingPath.controlPointRect()));
    }
    for (const QRectF& limit : limits)
    {
        left = qMax(left, limit.left());
        top = qMax(top, limit.top());
        right = qMin(right, limit.right());
        bottom = qMin(bottom, limit.bottom());
    }

    constexpr PDFReal MAXIMUM_COORDINATE = 1 << 28;
    if (!(left < right) || !(top < bottom) || qMax(qMax(-left, right), qMax(-top, bottom)) > MAXIMUM_COORDINATE)
    {
        return;
    }
    const QRect visibleRect = QRectF(QPointF(left, top), QPointF(right, bottom)).toAlignedRect();
    if (visibleRect.isEmpty())
    {
        // The size is less than the precision of the coordinates
        return;
    }

    // Printers and PDF files have such a resolution, that it is useless
    // for smooth colors, and the picture would be huge.
    constexpr int VECTOR_DEVICE_DPI = 300;
    constexpr PDFReal MAXIMUM_VECTOR_DEVICE_PIXELS = 1 << 26;
    const bool isRasterDevice = engineType == QPaintEngine::Raster || engineType == QPaintEngine::User;
    int pixelSize = 1;
    if (!isRasterDevice)
    {
        const PDFReal minimalPixelSize = std::sqrt(PDFReal(visibleRect.width()) * PDFReal(visibleRect.height()) / MAXIMUM_VECTOR_DEVICE_PIXELS);
        pixelSize = qMax(qMax(1, painter->device()->logicalDpiX() / VECTOR_DEVICE_DPI), int(std::ceil(minimalPixelSize)));
    }
    const int width = (visibleRect.width() + pixelSize - 1) / pixelSize;
    const int height = (visibleRect.height() + pixelSize - 1) / pixelSize;

    const PDFReal scale = 1.0 / pixelSize;
    const QTransform deviceToPicture = QTransform::fromTranslate(-visibleRect.left(), -visibleRect.top()) * QTransform::fromScale(scale, scale);
    const QTransform meshToPicture = deviceTransform * deviceToPicture;
    const QTransform pictureToWindow = deviceToPicture.inverted() * windowToDevice.inverted();
    for (QPointF& vertex : vertices)
    {
        vertex = deviceToPicture.map(vertex);
    }

    // Picture is painted by horizontal bands, so its size in memory is limited. A band
    // consists of slices, which are painted in more threads.
    const bool isParallel = PDFExecutionPolicy::isParallelizing(PDFExecutionPolicy::Scope::Content);
    const int bandPixels = isParallel ? 1 << 21 : (isRasterDevice ? 1 << 18 : 1 << 20);
    constexpr int SLICE_PIXELS = 1 << 15;
    const int sliceHeight = qMax(1, (isParallel ? SLICE_PIXELS : bandPixels) / width);
    const int bandHeight = sliceHeight * qMax(1, bandPixels / width / sliceHeight);
    const QColor opacityColor = QColor::fromRgbF(0.0f, 0.0f, 0.0f, float(qBound(0.0, alpha, 1.0)));

    // The mask of the picture: the bounding path within the thin clip, so an edge common to both is smoothed only once
    QPainterPath deviceClipPath;
    if (deviceClip.isValid())
    {
        deviceClipPath.addRect(deviceClip);
        if (!m_boundingPath.isEmpty())
        {
            deviceClipPath = PDFDeviceGeometry::cutArea(m_boundingPath, deviceTransform, deviceClip);
        }
    }
    if (deviceClip.isValid() && deviceClipPath.isEmpty())
    {
        return;
    }
    const QPainterPath maskPath = deviceClip.isValid() ? deviceTransform.inverted().map(deviceClipPath) : m_boundingPath;
    const bool isMasked = isClipped(maskPath, deviceTransform, visibleRect);
    const bool isShadingMasked = isClipped(m_shadingPath, deviceTransform, visibleRect);

    // Triangles of each slice
    std::vector<std::vector<uint32_t>> sliceTriangles(m_triangles.empty() ? 0 : (height + sliceHeight - 1) / sliceHeight);
    for (size_t i = 0; i < m_triangles.size(); ++i)
    {
        const Triangle& triangle = m_triangles[i];
        const auto [minimum, maximum] = std::minmax({ vertices[triangle.v1].y(), vertices[triangle.v2].y(), vertices[triangle.v3].y() });
        if (!(maximum > 0.0) || !(minimum < height))
        {
            continue;
        }

        const size_t firstSlice = size_t(qMax(minimum, 0.0)) / sliceHeight;
        const size_t lastSlice = qMin(size_t(qMin(maximum, PDFReal(height))) / sliceHeight, sliceTriangles.size() - 1);
        for (size_t slice = firstSlice; slice <= lastSlice; ++slice)
        {
            sliceTriangles[slice].push_back(static_cast<uint32_t>(i));
        }
    }

    std::optional<PDFShadingGradientPainter> gradientPainter;
    if (!m_gradient.isEmpty())
    {
        gradientPainter.emplace(m_gradient, meshToPicture, size_t(width) * size_t(height));
    }

    QImage picture;
    for (int bandTop = 0; bandTop < height; bandTop += bandHeight)
    {
        // The memory is used again for the next band, if the paint engine doesn't hold it
        const QSize pictureSize(width, qMin(bandHeight, height - bandTop));
        if (picture.size() != pictureSize || !picture.isDetached())
        {
            picture = QImage(pictureSize, QImage::Format_ARGB32_Premultiplied);
        }
        if (picture.isNull())
        {
            return;
        }
        picture.fill(Qt::transparent);

        const QTransform meshToBand = meshToPicture * QTransform::fromTranslate(0.0, -bandTop);
        auto paintBackground = [&](QPainter::CompositionMode compositionMode)
        {
            if (hasBackground())
            {
                QPainter backgroundPainter(&picture);
                backgroundPainter.setCompositionMode(compositionMode);
                backgroundPainter.setRenderHint(QPainter::Antialiasing, true);
                backgroundPainter.setWorldTransform(meshToBand);
                backgroundPainter.fillPath(m_backgroundPath, QColor(m_backgroundColor.rgb()));
            }
        };
        if (!isShadingMasked)
        {
            paintBackground(QPainter::CompositionMode_SourceOver);
        }

        uchar* pictureBits = picture.bits();
        auto paintSlice = [&](int slice)
        {
            const int sliceTop = slice * sliceHeight;
            QImage image(pictureBits + qsizetype(sliceTop - bandTop) * picture.bytesPerLine(), width, qMin(sliceHeight, height - sliceTop), picture.bytesPerLine(), picture.format());
            if (gradientPainter)
            {
                gradientPainter->paint(&image, sliceTop);
            }
            if (!sliceTriangles.empty() && !sliceTriangles[slice].empty())
            {
                PDFMeshRasterizer rasterizer(&image, sliceTop);
                for (const uint32_t index : sliceTriangles[slice])
                {
                    const Triangle& triangle = m_triangles[index];
                    rasterizer.addTriangle({ vertices[triangle.v1], vertices[triangle.v2], vertices[triangle.v3] }, triangle.color);
                }
                rasterizer.finish();
            }
        };

        const int firstSlice = bandTop / sliceHeight;
        const int lastSlice = (bandTop + picture.height() - 1) / sliceHeight;
        if (firstSlice < lastSlice)
        {
            PDFIntegerRange<int> slices(firstSlice, lastSlice + 1);
            PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, slices.begin(), slices.end(), paintSlice);
        }
        else
        {
            paintSlice(firstSlice);
        }

        if (isShadingMasked)
        {
            // Only the shading is clipped, the background is added under it
            if (!clipPicture(picture, m_shadingPath, meshToBand, Qt::black))
            {
                return;
            }
            paintBackground(QPainter::CompositionMode_DestinationOver);
        }

        if (isMasked)
        {
            if (!clipPicture(picture, maskPath, meshToBand, opacityColor))
            {
                return;
            }
        }
        else if (opacityColor.alpha() < 255)
        {
            QPainter picturePainter(&picture);
            picturePainter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            picturePainter.fillRect(picture.rect(), opacityColor);
        }

        painter->setWorldTransform(QTransform::fromTranslate(0.0, bandTop) * pictureToWindow);
        painter->drawImage(0, 0, picture);
    }
}

bool PDFMesh::isClipped(const QPainterPath& path, const QTransform& deviceTransform, const QRect& rect)
{
    // Coordinates are computed with a rounding error, which is not visible
    constexpr PDFReal TOLERANCE = 1e-5;
    constexpr int MAXIMUM_ELEMENT_COUNT = 5;
    if (path.isEmpty())
    {
        return false;
    }

    QRectF rectangle;
    const bool isInside = path.elementCount() <= MAXIMUM_ELEMENT_COUNT &&
                          PDFPainterHelper::isRectangle(deviceTransform.map(path), &rectangle, TOLERANCE) &&
                          rectangle.adjusted(-TOLERANCE, -TOLERANCE, TOLERANCE, TOLERANCE).contains(QRectF(rect));
    return !isInside;
}

bool PDFMesh::clipPicture(QImage& picture, const QPainterPath& path, const QTransform& meshToPicture, const QColor& opacity)
{
    QImage mask(picture.size(), QImage::Format_ARGB32_Premultiplied);
    if (mask.isNull())
    {
        return false;
    }
    mask.fill(Qt::transparent);

    QPainter maskPainter(&mask);
    maskPainter.setRenderHint(QPainter::Antialiasing, true);
    maskPainter.setWorldTransform(meshToPicture);
    maskPainter.fillPath(path, opacity);
    maskPainter.end();

    QPainter picturePainter(&picture);
    picturePainter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    picturePainter.drawImage(0, 0, mask);
    return true;
}

void PDFMesh::paintVectorFile(QPainter* painter) const
{
    PDFPainterStateGuard guard(painter);
    beginShapes(painter);

    for (const PDFShadingGradient::Shape& shape : m_gradient.createShapes())
    {
        painter->fillPath(shape.path, QColor(shape.color));
    }

    paintTriangles(painter, true);
}

void PDFMesh::paintTriangles(QPainter* painter) const
{
    PDFPainterStateGuard guard(painter);
    beginShapes(painter);

    if (!m_gradient.isEmpty())
    {
        PDFMesh gradientMesh;
        m_gradient.addTriangles(gradientMesh);
        gradientMesh.paintTriangles(painter, false);
    }

    paintTriangles(painter, false);
}

void PDFMesh::beginShapes(QPainter* painter) const
{
    painter->setPen(Qt::NoPen);
    painter->setRenderHint(QPainter::Antialiasing, true);

    // Set the clipping area, if we have it
    if (!m_boundingPath.isEmpty())
    {
        PDFPainterHelper::intersectClip(painter, m_boundingPath, true);
    }

    if (hasBackground())
    {
        painter->setBrush(QBrush(m_backgroundColor, Qt::SolidPattern));
        painter->drawPath(m_backgroundPath);
    }

    if (!m_shadingPath.isEmpty())
    {
        PDFPainterHelper::intersectClip(painter, m_shadingPath, true);
    }
}

void PDFMesh::paintTriangles(QPainter* painter, bool isOutlined) const
{
    for (const Triangle& triangle : m_triangles)
    {
        const QColor color(triangle.color);
        painter->setBrush(QBrush(color, Qt::SolidPattern));
        if (isOutlined)
        {
            painter->setPen(QPen(color, 0.0));
        }

        const std::array<QPointF, 3> triangleCorners = { m_vertices[triangle.v1], m_vertices[triangle.v2], m_vertices[triangle.v3] };
        painter->drawConvexPolygon(triangleCorners.data(), static_cast<int>(triangleCorners.size()));
    }
}

void PDFMesh::transform(const QTransform& matrix)
{
    for (QPointF& vertex : m_vertices)
    {
        vertex = matrix.map(vertex);
    }

    m_gradient.transform(matrix);
    m_area = m_area.isValid() ? matrix.mapRect(m_area) : m_area;
    m_boundingPath = matrix.map(m_boundingPath);
    m_shadingPath = matrix.map(m_shadingPath);
    m_backgroundPath = matrix.map(m_backgroundPath);
}

void PDFMesh::addMesh(std::vector<QPointF>&& vertices, std::vector<PDFMesh::Triangle>&& triangles)
{
    if (m_vertices.empty())
    {
        m_vertices = qMove(vertices);
        m_triangles = qMove(triangles);
    }
    else
    {
        size_t offset = m_vertices.size();
        m_vertices.insert(m_vertices.cend(), vertices.cbegin(), vertices.cend());

        for (Triangle& triangle : triangles)
        {
            triangle.v1 += static_cast<uint32_t>(offset);
            triangle.v2 += static_cast<uint32_t>(offset);
            triangle.v3 += static_cast<uint32_t>(offset);
        }

        m_triangles.insert(m_triangles.cend(), triangles.cbegin(), triangles.cend());
    }
}

QPointF PDFMesh::getTriangleCenter(const PDFMesh::Triangle& triangle) const
{
    return (m_vertices[triangle.v1] + m_vertices[triangle.v2] + m_vertices[triangle.v3]) / 3.0;
}

qint64 PDFMesh::getMemoryConsumptionEstimate() const
{
    qint64 memoryConsumption = sizeof(*this);
    memoryConsumption += sizeof(QPointF) * m_vertices.capacity();
    memoryConsumption += sizeof(Triangle) * m_triangles.capacity();
    memoryConsumption += m_gradient.getMemoryConsumptionEstimate();
    memoryConsumption += sizeof(QPainterPath::Element) * m_boundingPath.capacity();
    memoryConsumption += sizeof(QPainterPath::Element) * m_shadingPath.capacity();
    memoryConsumption += sizeof(QPainterPath::Element) * m_backgroundPath.capacity();
    return memoryConsumption;
}

void PDFMesh::convertColors(const PDFColorConvertor& colorConvertor)
{
    for (Triangle& triangle : m_triangles)
    {
        QColor color = QColor::fromRgb(triangle.color);
        QColor adjustedColor = colorConvertor.convert(color, false, false);
        triangle.color = adjustedColor.rgb();
    }

    m_gradient.convertColors(colorConvertor);
    m_backgroundColor = colorConvertor.convert(m_backgroundColor, true, false);
}

void PDFMeshQualitySettings::initResolution()
{
    Q_ASSERT(deviceSpaceMeshingArea.isValid());
    PDFReal size = qMax(deviceSpaceMeshingArea.width(), deviceSpaceMeshingArea.height());
    minimalMeshResolution = size * minimalMeshResolutionRatio;
    preferredMeshResolution = size * qMax(preferredMeshResolutionRatio, minimalMeshResolutionRatio);
}

ShadingType PDFRadialShading::getShadingType() const
{
    return ShadingType::Radial;
}

class PDFTriangleShadingSampler : public PDFShadingSampler
{
private:
    struct Triangle
    {
        std::array<uint32_t, 3> vertexIndices = { };
        std::array<PDFColor, 3> vertexColors;
        QTransform barycentricCoordinateMatrix;
    };

public:
    PDFTriangleShadingSampler(const PDFType4567Shading* shadingPattern, QTransform userSpaceToDeviceSpaceMatrix) :
        PDFShadingSampler(shadingPattern),
        m_type4567ShadingPattern(shadingPattern)
    {
        Q_UNUSED(userSpaceToDeviceSpaceMatrix);
    }

    virtual bool sample(const QPointF& devicePoint, PDFColorBuffer outputBuffer, int limit) const override
    {
        Q_UNUSED(limit);

        for (const Triangle& triangle : m_triangles)
        {
            // Calculate barycentric coordinates
            QPointF b1b2 = triangle.barycentricCoordinateMatrix.map(devicePoint);

            const qreal b1 = b1b2.x();
            const qreal b2 = b1b2.y();
            const qreal b3 = 1.0 - b1 - b2;

            if (b1 >= 0.0 && b2 >= 0.0 && b3 >= 0.0 && qFuzzyCompare(b1 + b2 + b3, 1.0))
            {
                // Jakub Melka: we got hit, we are in the triangle. Using the barycentric
                // coordinates, we can calculate result color.

                const PDFColor& c1 = triangle.vertexColors[0];
                const PDFColor& c2 = triangle.vertexColors[1];
                const PDFColor& c3 = triangle.vertexColors[2];

                Q_ASSERT(c1.size() == c2.size());
                Q_ASSERT(c2.size() == c3.size());

                const size_t inputColorSize = c1.size();
                PDFColor interpolatedColor;
                interpolatedColor.resize(inputColorSize);
                for (size_t i = 0; i < inputColorSize; ++i)
                {
                    interpolatedColor[i] = c1[i] * b1 + c2[i] * b2 + c3[i] * b3;
                }

                interpolatedColor = m_type4567ShadingPattern->getColor(interpolatedColor);

                if (interpolatedColor.size() != outputBuffer.size())
                {
                    return false;
                }

                for (size_t i = 0; i < outputBuffer.size(); ++i)
                {
                    outputBuffer[i] = interpolatedColor[i];
                }

                return true;
            }
        }

        return false;
    }

    void addTriangle(std::array<uint32_t, 3> vertexIndices, std::array<PDFColor, 3> vertexColors)
    {
        Triangle triangle;
        triangle.vertexIndices = qMove(vertexIndices);
        triangle.vertexColors = qMove(vertexColors);

        // Compute barycentric coordinate matrix, which will tranform cartesian coordinates of given
        // point in the plane into the barycentric coordinates in the triangle. Barycentric coordinate system
        // is three point coordinates (b1, b2, b3), where b1,b2,b3 >= 0 and b1 + b2 + b3 = 1.0, such that
        //
        // (x, y) = b1 * p1 + b2 * p2 + b3 * p3, where
        // triangle consists of vertices p1, p2, p3 and (x, y) is point inside triangle. If requirements
        // of b1, b2, b3 are not met, then point doesn't lie in the triangle.
        //
        // We will use following transformation from caresian plane to barycentric coordinate system:
        // Usign equation b1 + b2 + b3 = 1.0 we get b3 = 1.0 - b1 - b2, so we will get following system
        // of equations:
        //
        // x = b1 * x1 + b2 * x2 + (1.0 - b1 - b2) * x3
        // y = b1 * y1 + b2 * y2 + (1.0 - b1 - b2) * y3
        //
        // b1 * (x1 - x3) + b2 * (x2 - x3) = x - x3
        // b1 * (y1 - y3) + b2 * (y2 - y3) = y - y3
        //
        // Now, we have system of two linear equation of two variables (b1, b2) and b3 can be computed
        // easily from equation b1 + b2 + b3 = 1.0. Now, we will introduce matrix B:
        //
        // B = ( x1 - x3, x2 - x3)
        //     ( y1 - y3, y2 - y3)
        //
        // And we will have final equation:
        //
        // (b1, b2) = B^-1 * (p - p3)
        //

        QPointF p1 = m_vertices[triangle.vertexIndices[0]];
        QPointF p2 = m_vertices[triangle.vertexIndices[1]];
        QPointF p3 = m_vertices[triangle.vertexIndices[2]];

        QPointF p1p3 = p1 - p3;
        QPointF p2p3 = p2 - p3;

        QTransform B(p1p3.x(), p1p3.y(), p2p3.x(), p2p3.y(), 0.0, 0.0);

        if (!B.isInvertible())
        {
            // Jakub Melka: B is is not invertible, triangle is degenerated
            return;
        }

        // We precalculate B^-1 * (-p3), so we do not have it to compute it
        // in each iteration.
        QTransform Binv = B.inverted();
        QPointF pt = Binv.map(-p3);
        Binv = QTransform(Binv.m11(), Binv.m12(), Binv.m21(), Binv.m22(), pt.x(), pt.y());

        triangle.barycentricCoordinateMatrix = Binv;
        m_triangles.emplace_back(qMove(triangle));
    }

    void setVertexArray(std::vector<QPointF>&& vertices) { m_vertices = qMove(vertices); }
    void reserveSpaceForTriangles(size_t triangleCount) { m_triangles.reserve(triangleCount); }

private:
    const PDFType4567Shading* m_type4567ShadingPattern;
    std::vector<QPointF> m_vertices;
    std::vector<Triangle> m_triangles;
};

ShadingType PDFFreeFormGouradTriangleShading::getShadingType() const
{
    return ShadingType::FreeFormGouradTriangle;
}

bool PDFFreeFormGouradTriangleShading::processTriangles(InitializeFunction initializeMeshFunction,
                                                        AddTriangleFunction addTriangle,
                                                        const QTransform& userSpaceToDeviceSpaceMatrix) const
{
    QTransform patternSpaceToDeviceSpaceMatrix = getPatternSpaceToDeviceSpaceMatrix(userSpaceToDeviceSpaceMatrix);
    size_t bitsPerVertex = m_bitsPerFlag + 2 * m_bitsPerCoordinate + m_colorComponentCount * m_bitsPerComponent;
    size_t remainder = (8 - (bitsPerVertex % 8)) % 8;
    bitsPerVertex += remainder;
    size_t bytesPerVertex = bitsPerVertex / 8;
    size_t vertexCount = m_data.size() / bytesPerVertex;

    if (vertexCount < 3)
    {
        // No mesh produced
        return true;
    }

    // We have 3 vertices for start triangle, then for each new vertex, we get
    // a new triangle, or, based on flags, no triangle (if new triangle is processed)
    size_t triangleCount = vertexCount - 2;

    const PDFReal vertexScaleRatio = 1.0 / double((static_cast<uint64_t>(1) << m_bitsPerCoordinate) - 1);
    const PDFReal xScaleRatio = (m_xmax - m_xmin) * vertexScaleRatio;
    const PDFReal yScaleRatio = (m_ymax - m_ymin) * vertexScaleRatio;

    std::vector<VertexData> vertices;
    vertices.resize(vertexCount);
    std::vector<QPointF> meshVertices;
    meshVertices.resize(vertexCount);

    auto readVertex = [this, &vertices, &patternSpaceToDeviceSpaceMatrix, &meshVertices, bytesPerVertex, xScaleRatio, yScaleRatio](size_t index)
    {
        PDFBitReader reader(&m_data, 8);
        reader.seek(index * bytesPerVertex);

        VertexData data;
        data.index = static_cast<uint32_t>(index);
        data.flags = readFlag(reader);
        const PDFReal x = m_xmin + (reader.read(m_bitsPerCoordinate)) * xScaleRatio;
        const PDFReal y = m_ymin + (reader.read(m_bitsPerCoordinate)) * yScaleRatio;
        data.position = patternSpaceToDeviceSpaceMatrix.map(QPointF(x, y));
        data.color = readColor(reader);
        meshVertices[index] = data.position;
        vertices[index] = qMove(data);
    };

    PDFIntegerRange indices(size_t(0), vertexCount);
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, indices.begin(), indices.end(), readVertex);
    initializeMeshFunction(qMove(meshVertices), triangleCount);

    vertices.front().flags = 0;

    const VertexData* va = nullptr;
    const VertexData* vb = nullptr;
    const VertexData* vc = nullptr;
    const VertexData* vd = nullptr;

    for (size_t i = 0; i < vertexCount;)
    {
        vd = &vertices[i];

        switch (vd->flags)
        {
            case 0:
            {
                if (i + 2 >= vertexCount)
                {
                    return false;
                }
                va = vd;
                vb = &vertices[i + 1];
                vc = &vertices[i + 2];
                i += 3;
                addTriangle(va, vb, vc);
                break;
            }

            case 1:
            {
                // Triangle vb, vc, vd
                va = vb;
                vb = vc;
                vc = vd;
                ++i;
                addTriangle(va, vb, vc);
                break;
            }

            case 2:
            {
                // Triangle va, vc, vd
                vb = vc;
                vc = vd;
                ++i;
                addTriangle(va, vb, vc);
                break;
            }

            default:
                return false;
        }
    }

    return true;
}

PDFMesh PDFFreeFormGouradTriangleShading::createMesh(const PDFMeshQualitySettings& settings,
                                                     const PDFCMS* cms,
                                                     RenderingIntent intent,
                                                     PDFRenderErrorReporter* reporter,
                                                     const PDFOperationControl* operationControl,
                                                     PDFMeshLimit* limit) const
{
    if (isNoneColorSpace())
    {
        return PDFMesh();
    }

    PDFMesh mesh = createEmptyMesh(settings);
    const PDFShadingColors colors = createParameterColors(cms, intent, reporter);

    if (limit)
    {
        // The triangles of the data (the vertices - 2, see processTriangles), counted before the
        // vertices are read
        size_t bitsPerVertex = m_bitsPerFlag + 2 * m_bitsPerCoordinate + m_colorComponentCount * m_bitsPerComponent;
        bitsPerVertex += (8 - (bitsPerVertex % 8)) % 8;
        const size_t vertexCount = bitsPerVertex > 0 ? m_data.size() / (bitsPerVertex / 8) : 0;
        if (isOverLimit(limit, PDFReal(vertexCount) - 2.0))
        {
            return PDFMesh();
        }
    }

    bool isCanceled = false;
    size_t addedCount = 0;
    size_t remainingCount = 0;
    auto addTriangle = [this, &settings, &mesh, &colors, cms, intent, reporter, limit, operationControl, &isCanceled, &addedCount, &remainingCount](const VertexData* va, const VertexData* vb, const VertexData* vc)
    {
        if (limit && (limit->isExceeded || isCanceled))
        {
            return;
        }

        if (limit && ++addedCount % MESH_LIMIT_CANCEL_BLOCK == 0 && PDFOperationControl::isOperationCanceled(operationControl))
        {
            isCanceled = true;
            return;
        }

        addSubdividedTriangles({ settings, mesh, colors, cms, intent, reporter, limit }, { va->index, vb->index, vc->index }, { va->color, vb->color, vc->color }, getMaximumDepth(mesh, remainingCount, limit));
        remainingCount -= qMin<size_t>(remainingCount, 1);
    };

    auto initializeMeshFunction = [&mesh, &remainingCount](std::vector<QPointF>&& vertices, size_t triangleCount)
    {
        remainingCount = triangleCount;
        mesh.reserve(0, triangleCount);
        mesh.setVertices(qMove(vertices));
    };

    if (!processTriangles(initializeMeshFunction, addTriangle, settings.userSpaceToDeviceSpaceMatrix))
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid free form gourad triangle data stream."));
    }

    if (limit && (limit->isExceeded || isCanceled))
    {
        return PDFMesh();
    }

    return mesh;
}

PDFShadingSampler* PDFFreeFormGouradTriangleShading::createSampler(QTransform userSpaceToDeviceSpaceMatrix) const
{
    PDFTriangleShadingSampler* sampler = new PDFTriangleShadingSampler(this, userSpaceToDeviceSpaceMatrix);

    auto addTriangle = [sampler](const VertexData* va, const VertexData* vb, const VertexData* vc)
    {
        const uint32_t via = va->index;
        const uint32_t vib = vb->index;
        const uint32_t vic = vc->index;

        sampler->addTriangle({ via, vib, vic }, { va->color, vb->color, vc->color });
    };

    auto initializeMeshFunction = [sampler](std::vector<QPointF>&& vertices, size_t triangleCount)
    {
        sampler->setVertexArray(qMove(vertices));
        sampler->reserveSpaceForTriangles(triangleCount);
    };

    if (!processTriangles(initializeMeshFunction, addTriangle, userSpaceToDeviceSpaceMatrix))
    {
        // Just delete the sampler, data are invalid
        delete sampler;
        sampler = nullptr;
    }

    return sampler;
}

ShadingType PDFLatticeFormGouradTriangleShading::getShadingType() const
{
    return ShadingType::LatticeFormGouradTriangle;
}

bool PDFLatticeFormGouradTriangleShading::processTriangles(InitializeFunction initializeMeshFunction,
                                                           AddTriangleFunction addTriangle,
                                                           const QTransform& userSpaceToDeviceSpaceMatrix) const
{
    QTransform patternSpaceToDeviceSpaceMatrix = getPatternSpaceToDeviceSpaceMatrix(userSpaceToDeviceSpaceMatrix);
    size_t bitsPerVertex = 2 * m_bitsPerCoordinate + m_colorComponentCount * m_bitsPerComponent;
    size_t remainder = (8 - (bitsPerVertex % 8)) % 8;
    bitsPerVertex += remainder;
    size_t bytesPerVertex = bitsPerVertex / 8;
    size_t vertexCount = m_data.size() / bytesPerVertex;
    size_t columnCount = static_cast<size_t>(m_verticesPerRow);
    size_t rowCount = vertexCount / columnCount;

    if (rowCount < 2)
    {
        // No mesh produced
        return false;
    }

    // We have 2 triangles for each quad. We have (columnCount - 1) quads
    // in single line and we have (rowCount - 1) lines.
    size_t triangleCount = (rowCount - 1) * (columnCount - 1) * 2;

    const PDFReal vertexScaleRatio = 1.0 / double((static_cast<uint64_t>(1) << m_bitsPerCoordinate) - 1);
    const PDFReal xScaleRatio = (m_xmax - m_xmin) * vertexScaleRatio;
    const PDFReal yScaleRatio = (m_ymax - m_ymin) * vertexScaleRatio;

    std::vector<VertexData> vertices;
    vertices.resize(vertexCount);
    std::vector<QPointF> meshVertices;
    meshVertices.resize(vertexCount);

    auto readVertex = [this, &vertices, &patternSpaceToDeviceSpaceMatrix, &meshVertices, bytesPerVertex, xScaleRatio, yScaleRatio](size_t index)
    {
        PDFBitReader reader(&m_data, 8);
        reader.seek(index * bytesPerVertex);

        VertexData data;
        data.index = static_cast<uint32_t>(index);
        const PDFReal x = m_xmin + (reader.read(m_bitsPerCoordinate)) * xScaleRatio;
        const PDFReal y = m_ymin + (reader.read(m_bitsPerCoordinate)) * yScaleRatio;
        data.position = patternSpaceToDeviceSpaceMatrix.map(QPointF(x, y));
        data.color = readColor(reader);
        meshVertices[index] = data.position;
        vertices[index] = qMove(data);
    };

    PDFIntegerRange indices(size_t(0), vertexCount);
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, indices.begin(), indices.end(), readVertex);
    initializeMeshFunction(qMove(meshVertices), triangleCount);

    auto getVertexIndex = [columnCount](size_t row, size_t column) -> size_t
    {
        return row * columnCount + column;
    };

    for (size_t row = 1; row < rowCount; ++row)
    {
        for (size_t column = 1; column < columnCount; ++column)
        {
            const size_t vTopLeft = getVertexIndex(row - 1, column - 1);
            const size_t vTopRight = getVertexIndex(row - 1, column);
            const size_t vBottomRight = getVertexIndex(row, column);
            const size_t vBottomLeft = getVertexIndex(row, column - 1);

            const VertexData& vertexTopLeft = vertices[vTopLeft];
            const VertexData& vertexTopRight = vertices[vTopRight];
            const VertexData& vertexBottomRight = vertices[vBottomRight];
            const VertexData& vertexBottomLeft = vertices[vBottomLeft];

            // ISO 32000-2, 8.7.4.5.6: the common edge goes between the second vertex of the
            // row and the first one of the next row
            addTriangle(&vertexTopLeft, &vertexTopRight, &vertexBottomLeft);
            addTriangle(&vertexTopRight, &vertexBottomLeft, &vertexBottomRight);
        }
    }

    return true;
}

PDFMesh PDFLatticeFormGouradTriangleShading::createMesh(const PDFMeshQualitySettings& settings,
                                                        const PDFCMS* cms,
                                                        RenderingIntent intent,
                                                        PDFRenderErrorReporter* reporter,
                                                        const PDFOperationControl* operationControl,
                                                        PDFMeshLimit* limit) const
{
    if (isNoneColorSpace())
    {
        return PDFMesh();
    }

    PDFMesh mesh = createEmptyMesh(settings);
    const PDFShadingColors colors = createParameterColors(cms, intent, reporter);

    if (limit && m_verticesPerRow > 0)
    {
        // Two triangles per cell of the lattice (see processTriangles), counted before the
        // vertices are read
        size_t bitsPerVertex = 2 * m_bitsPerCoordinate + m_colorComponentCount * m_bitsPerComponent;
        bitsPerVertex += (8 - (bitsPerVertex % 8)) % 8;
        const size_t vertexCount = bitsPerVertex > 0 ? m_data.size() / (bitsPerVertex / 8) : 0;
        const size_t columnCount = size_t(m_verticesPerRow);
        const size_t rowCount = vertexCount / columnCount;
        if (rowCount >= 2 && isOverLimit(limit, 2.0 * PDFReal(rowCount - 1) * PDFReal(columnCount - 1)))
        {
            return PDFMesh();
        }
    }

    bool isCanceled = false;
    size_t addedCount = 0;
    size_t remainingCount = 0;
    auto addTriangle = [this, &settings, &mesh, &colors, cms, intent, reporter, limit, operationControl, &isCanceled, &addedCount, &remainingCount](const VertexData* va, const VertexData* vb, const VertexData* vc)
    {
        if (limit && (limit->isExceeded || isCanceled))
        {
            return;
        }

        if (limit && ++addedCount % MESH_LIMIT_CANCEL_BLOCK == 0 && PDFOperationControl::isOperationCanceled(operationControl))
        {
            isCanceled = true;
            return;
        }

        addSubdividedTriangles({ settings, mesh, colors, cms, intent, reporter, limit }, { va->index, vb->index, vc->index }, { va->color, vb->color, vc->color }, getMaximumDepth(mesh, remainingCount, limit));
        remainingCount -= qMin<size_t>(remainingCount, 1);
    };

    auto initializeMeshFunction = [&mesh, &remainingCount](std::vector<QPointF>&& vertices, size_t triangleCount)
    {
        remainingCount = triangleCount;
        mesh.reserve(0, triangleCount);
        mesh.setVertices(qMove(vertices));
    };

    if (!processTriangles(initializeMeshFunction, addTriangle, settings.userSpaceToDeviceSpaceMatrix))
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Invalid lattice form gourad triangle data stream."));
    }

    if (limit && (limit->isExceeded || isCanceled))
    {
        return PDFMesh();
    }

    return mesh;
}

PDFShadingSampler* PDFLatticeFormGouradTriangleShading::createSampler(QTransform userSpaceToDeviceSpaceMatrix) const
{
    PDFTriangleShadingSampler* sampler = new PDFTriangleShadingSampler(this, userSpaceToDeviceSpaceMatrix);

    auto addTriangle = [sampler](const VertexData* va, const VertexData* vb, const VertexData* vc)
    {
        const uint32_t via = va->index;
        const uint32_t vib = vb->index;
        const uint32_t vic = vc->index;

        sampler->addTriangle({ via, vib, vic }, { va->color, vb->color, vc->color });
    };

    auto initializeMeshFunction = [sampler](std::vector<QPointF>&& vertices, size_t triangleCount)
    {
        sampler->setVertexArray(qMove(vertices));
        sampler->reserveSpaceForTriangles(triangleCount);
    };

    if (!processTriangles(initializeMeshFunction, addTriangle, userSpaceToDeviceSpaceMatrix))
    {
        // Just delete the sampler, data are invalid
        delete sampler;
        sampler = nullptr;
    }

    return sampler;
}

uint8_t PDFType4567Shading::readFlag(PDFBitReader& reader) const
{
    return uint8_t(reader.read(m_bitsPerFlag) & 0x03);
}

PDFColor PDFType4567Shading::readColor(PDFBitReader& reader) const
{
    const PDFReal scale = 1.0 / PDFReal((static_cast<uint64_t>(1) << m_bitsPerComponent) - 1);

    PDFColor color;
    color.resize(m_colorComponentCount);
    for (size_t i = 0; i < m_colorComponentCount; ++i)
    {
        const PDFReal minimum = m_limits[2 * i + 0];
        const PDFReal maximum = m_limits[2 * i + 1];
        color[i] = PDFColorComponent(minimum + reader.read(m_bitsPerComponent) * (maximum - minimum) * scale);
    }

    return m_indexedColorSpace ? getBaseColor(color[0]) : color;
}

PDFColor PDFType4567Shading::getBaseColor(PDFColorComponent index) const
{
    const PDFIndexedColorSpace* indexedColorSpace = static_cast<const PDFIndexedColorSpace*>(m_indexedColorSpace.data());
    const std::vector<PDFColorComponent> components = indexedColorSpace->transformColorsToBaseColorSpace(PDFColorBuffer(&index, 1));

    PDFColor color;
    color.resize(components.size());
    for (size_t i = 0; i < components.size(); ++i)
    {
        color[i] = components[i];
    }
    return color;
}

PDFColor PDFType4567Shading::getColor(PDFColor colorOrFunctionParameter) const
{
    if (m_functions.empty())
    {
        return colorOrFunctionParameter;
    }

    Q_ASSERT(m_colorComponentCount == 1);
    std::vector<PDFReal> colorBuffer(m_colorSpace->getColorComponentCount(), 0.0);
    const PDFFunction::FunctionResult result = applyFunctions(m_functions, colorOrFunctionParameter[0], colorBuffer.data(), colorBuffer.data() + colorBuffer.size());
    if (!result)
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Error occured during mesh creation of shading: %1").arg(result.errorMessage));
    }

    return PDFAbstractColorSpace::convertToColor(colorBuffer);
}

bool PDFType4567Shading::isSimilarColor(const PDFColor& color1, const PDFColor& color2, const PDFShadingColors& colors, PDFReal tolerance) const
{
    if (colors.isEmpty())
    {
        return PDFAbstractColorSpace::isColorEqual(color1, color2, tolerance);
    }

    // The same color can be in two distant points, and another one between them
    const auto [start, end] = getParameterRange();
    const PDFReal variation1 = colors.getVariation(interpolate(color1[0], start, end, 0.0, 1.0));
    const PDFReal variation2 = colors.getVariation(interpolate(color2[0], start, end, 0.0, 1.0));
    return std::fabs(variation1 - variation2) <= tolerance;
}

std::pair<PDFReal, PDFReal> PDFType4567Shading::getParameterRange() const
{
    // Colors of the indexed color space are already converted to its base color space
    return m_indexedColorSpace ? std::pair<PDFReal, PDFReal>(m_colorSpace->getColorComponentRange(0)) : std::pair(m_limits[0], m_limits[1]);
}

PDFShadingColors PDFType4567Shading::createParameterColors(const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    if (m_functions.empty() && m_colorSpace->getColorComponentCount() != 1)
    {
        return PDFShadingColors();
    }

    // An error is reported, when the wrong color is used by a triangle
    const auto [start, end] = getParameterRange();
    return createColors(m_functions, start, end, true, cms, intent, reporter);
}

int PDFType4567Shading::getMaximumDepth(const PDFMesh& mesh, size_t remainingCount, const PDFMeshLimit* limit)
{
    if (limit)
    {
        return MAXIMUM_DIVISION_DEPTH;
    }

    // The number of triangles is at most doubled by each division
    const size_t triangleCount = mesh.getTriangles().size();
    const size_t maximumCount = triangleCount < MAXIMUM_TRIANGLE_COUNT ? (MAXIMUM_TRIANGLE_COUNT - triangleCount) / qMax<size_t>(remainingCount, 1) : 0;
    return maximumCount > 0 ? int(std::bit_width(maximumCount)) - 1 : 0;
}

void PDFType4567Shading::addSubdividedTriangles(const MeshContext& context, const std::array<uint32_t, 3>& vertices, const std::array<PDFColor, 3>& colors, int maximumDepth) const
{
    const PDFMeshQualitySettings& settings = context.settings;
    PDFMesh& mesh = context.mesh;

    // A meshing over its limit stops (a triangle of the mesh more than the limit: no further
    // vertex either, so the subdivision stops too)
    if (context.limit && (context.limit->isExceeded || isOverLimit(context.limit, PDFReal(mesh.getTriangles().size()) + 1.0)))
    {
        return;
    }

    const std::array<QPointF, 3> points = { mesh.getVertex(vertices[0]), mesh.getVertex(vertices[1]), mesh.getVertex(vertices[2]) };
    const auto [left, right] = std::minmax({ points[0].x(), points[1].x(), points[2].x() });
    const auto [top, bottom] = std::minmax({ points[0].y(), points[1].y(), points[2].y() });
    const QRectF& area = settings.deviceSpaceMeshingArea;
    if (!(left <= area.right() && right >= area.left() && top <= area.bottom() && bottom >= area.top()))
    {
        // The triangle isn't visible
        return;
    }

    // Edge i is opposite to the vertex i, find the longest one
    size_t longestEdge = 0;
    PDFReal maximumLength = 0.0;
    bool isColorEqual = true;
    for (size_t i = 0; i < 3; ++i)
    {
        const size_t i1 = (i + 1) % 3;
        const size_t i2 = (i + 2) % 3;
        const PDFReal length = QLineF(points[i1], points[i2]).length();
        if (length > maximumLength)
        {
            longestEdge = i;
            maximumLength = length;
        }
        isColorEqual = isColorEqual && isSimilarColor(colors[i1], colors[i2], context.colors, settings.tolerance);
    }

    // First, verify, if we can subdivide the triangle. If we do it, then
    // its parts will have length at least settings.minimalMeshResolution.
    const bool canSubdivide = maximumLength >= settings.minimalMeshResolution * 2.0 && maximumDepth > 0;

    if (!isColorEqual && canSubdivide)
    {
        // Divide the longest edge in its middle, the color is interpolated
        const size_t i1 = (longestEdge + 1) % 3;
        const size_t i2 = (longestEdge + 2) % 3;
        const uint32_t middleVertex = mesh.addVertex(0.5 * (points[i1] + points[i2]));
        const PDFColor middleColor = PDFAbstractColorSpace::mixColors(colors[i1], colors[i2], 0.5);

        addSubdividedTriangles(context, { vertices[longestEdge], vertices[i1], middleVertex }, { colors[longestEdge], colors[i1], middleColor }, maximumDepth - 1);
        addSubdividedTriangles(context, { vertices[longestEdge], vertices[i2], middleVertex }, { colors[longestEdge], colors[i2], middleColor }, maximumDepth - 1);
        return;
    }

    // Calculate color - interpolate 3 vertex colors
    PDFColor color;
    color.resize(colors[0].size());
    for (size_t i = 0; i < color.size(); ++i)
    {
        constexpr PDFReal coefficient = 1.0 / 3.0;
        color[i] = (colors[0][i] + colors[1][i] + colors[2][i]) * coefficient;
    }

    // Color function is applied to the interpolated parameter (ISO 32000-2, 8.7.4.5.5)
    PDFMesh::Triangle triangle;
    triangle.v1 = vertices[0];
    triangle.v2 = vertices[1];
    triangle.v3 = vertices[2];
    triangle.color = m_colorSpace->getColor(getColor(color), context.cms, context.intent, context.reporter).rgba64().toArgb32();
    mesh.addTriangle(triangle);
}

QPointF PDFTensorPatch::getValue(PDFReal u, PDFReal v) const
{
    return getValue(u, v, 0, 0);
}

QPointF PDFTensorPatch::getValue(PDFReal u, PDFReal v, int derivativeOrderU, int derivativeOrderV) const
{
    QPointF result(0.0, 0.0);

    for (int i = 0; i < 4; ++i)
    {
        for (int j = 0; j < 4; ++j)
        {
            result += m_P[i][j] * B(i, u, derivativeOrderU) * B(j, v, derivativeOrderV);
        }
    }

    return result;
}

bool PDFTensorPatch::getUV(PDFReal& u, PDFReal& v, PDFReal x, PDFReal y, PDFReal epsilon, int maximalNumberOfSteps) const
{
    // First we will text, if point (x, y) is in bounding rectangle of the patch.
    // If it isn't, then return false immediately, because point is not in tensor patch.
    if (!m_boundingBox.contains(x, y))
    {
        return false;
    }

    int i = 0;

    // Jakub Melka: We are finding root of function F(u, v) defined as:
    //
    //            F(u, v) = getValue(u, v) - (x, y)
    //
    // And using Newton-Raphson method to find the root
    //   v_n+1 = v_n - J^-1(v_n) * F(v_n)
    //
    // Where J^-1 is inverse of Jacobi matrix of the function F(u, v), defined as:
    //   dF1/du   dF1/dv
    //   dF2/du   dF2/dv

    QPointF v_n(u, v);
    QPointF p_xy(x, y);

    while (i++ < maximalNumberOfSteps)
    {
        // Evaluate function at pivot
        QPointF value_F_v_n = getValue(v_n.x(), v_n.y(), 0, 0) - p_xy;

        // Do we actually converge?
        if (qAbs(value_F_v_n.x()) < epsilon && qAbs(value_F_v_n.y()) < epsilon)
        {
            u = v_n.x();
            v = v_n.y();

            const bool uValid = u >= 0.0 && u <= 1.0;
            const bool vValid = v >= 0.0 && v <= 1.0;

            return uValid && vValid;
        }

        // Evaluate Jacobi matrix
        QPointF dfdu = getValue(v_n.x(), v_n.y(), 1, 0);
        QPointF dfdv = getValue(v_n.x(), v_n.y(), 0, 1);

        const PDFReal m11 = dfdu.x();
        const PDFReal m12 = dfdv.x();
        const PDFReal m21 = dfdu.y();
        const PDFReal m22 = dfdv.y();

        // Create inverse of Jacobi matrix
        const PDFReal determinant = m11 * m22 - m12 * m21;

        if (qFuzzyIsNull(determinant))
        {
            // We did not converge, unfortunately, we are probably,
            // in a stationary point.
            return false;
        }

        const PDFReal inverseDeterminant = 1.0 / determinant;
        const PDFReal im11 = m22 * inverseDeterminant;
        const PDFReal im12 = -m12 * inverseDeterminant;
        const PDFReal im21 = -m21 * inverseDeterminant;
        const PDFReal im22 = m11 * inverseDeterminant;

        QPointF imFirstRow(im11, im12);
        QPointF imSecondRow(im21, im22);
        QPointF delta(QPointF::dotProduct(imFirstRow, value_F_v_n), QPointF::dotProduct(imSecondRow, value_F_v_n));

        v_n = v_n - delta;
    }

    return false;
}

constexpr PDFReal PDFTensorPatch::B(int index, PDFReal t, int derivativeOrder)
{
    switch (index)
    {
        case 0:
            return B0(t, derivativeOrder);

        case 1:
            return B1(t, derivativeOrder);

        case 2:
            return B2(t, derivativeOrder);

        case 3:
            return B3(t, derivativeOrder);

        default:
            break;
    }

    return std::numeric_limits<PDFReal>::signaling_NaN();
}

constexpr PDFReal PDFTensorPatch::B0(PDFReal t, int derivative)
{
    switch (derivative)
    {
        case 0:
            return pow3(1.0 - t);

        case 1:
            return -3.0 * pow2(1.0 - t);

        case 2:
            return 6.0 * (1.0 - t);

        case 3:
            return -6.0;

        default:
            break;
    }

    return std::numeric_limits<PDFReal>::signaling_NaN();
}

constexpr PDFReal PDFTensorPatch::B1(PDFReal t, int derivative)
{
    switch (derivative)
    {
        case 0:
            return 3.0 * t * pow2(1.0 - t);

        case 1:
            return 9.0 * pow2(t) - 12.0 * t + 3.0;

        case 2:
            return 18.0 * t - 12.0;

        case 3:
            return 18.0;
    }

    return std::numeric_limits<PDFReal>::signaling_NaN();
}

constexpr PDFReal PDFTensorPatch::B2(PDFReal t, int derivative)
{
    switch (derivative)
    {
        case 0:
            return 3.0 * pow2(t) * (1.0 - t);

        case 1:
            return -9.0 * pow2(t) + 6.0 * t;

        case 2:
            return -18.0 * t + 6.0;

        case 3:
            return -18.0;
    }

    return std::numeric_limits<PDFReal>::signaling_NaN();
}

constexpr PDFReal PDFTensorPatch::B3(PDFReal t, int derivative)
{
    switch (derivative)
    {
        case 0:
            return pow3(t);

        case 1:
            return 3.0 * pow2(t);

        case 2:
            return 6.0 * t;

        case 3:
            return 6.0;
    }

    return std::numeric_limits<PDFReal>::signaling_NaN();
}

void PDFTensorPatch::computeBoundingRectangle()
{
    PDFReal xMin = std::numeric_limits<PDFReal>::infinity();
    PDFReal xMax = -xMin;
    PDFReal yMin = xMin;
    PDFReal yMax = xMax;

    for (const auto& row : m_P)
    {
        for (const auto& point : row)
        {
            xMin = qMin(xMin, point.x());
            xMax = qMax(xMax, point.x());
            yMin = qMin(yMin, point.y());
            yMax = qMax(yMax, point.y());
        }
    }

    m_boundingBox = QRectF(xMin, yMin, xMax - xMin, yMax - yMin);
}

QRectF PDFTensorPatch::getBoundingBox(const QRectF& uv) const
{
    // Weights of the control points of a cubic curve for the control points of its part. They are
    // the values of its polar form in the points (t0, t0, t0), (t0, t0, t1), (t0, t1, t1) and (t1, t1, t1).
    using Weights = std::array<std::array<PDFReal, 4>, 4>;
    auto getWeights = [](PDFReal t0, PDFReal t1)
    {
        Weights weights = { };
        for (size_t i = 0; i < weights.size(); ++i)
        {
            const PDFReal a = i > 0 ? t1 : t0;
            const PDFReal b = i > 1 ? t1 : t0;
            const PDFReal c = i > 2 ? t1 : t0;
            weights[i][0] = (1.0 - a) * (1.0 - b) * (1.0 - c);
            weights[i][1] = a * (1.0 - b) * (1.0 - c) + (1.0 - a) * b * (1.0 - c) + (1.0 - a) * (1.0 - b) * c;
            weights[i][2] = a * b * (1.0 - c) + a * (1.0 - b) * c + (1.0 - a) * b * c;
            weights[i][3] = a * b * c;
        }
        return weights;
    };
    const Weights weightsU = getWeights(uv.left(), uv.right());
    const Weights weightsV = getWeights(uv.top(), uv.bottom());

    PDFReal left = std::numeric_limits<PDFReal>::infinity();
    PDFReal top = left;
    PDFReal right = -left;
    PDFReal bottom = -left;
    for (const std::array<PDFReal, 4>& weightU : weightsU)
    {
        // Control points of a curve in the direction v
        std::array<QPointF, 4> curve = { };
        for (size_t row = 0; row < m_P.size(); ++row)
        {
            for (size_t column = 0; column < curve.size(); ++column)
            {
                curve[column] += m_P[row][column] * weightU[row];
            }
        }

        for (const std::array<PDFReal, 4>& weightV : weightsV)
        {
            const QPointF point = curve[0] * weightV[0] + curve[1] * weightV[1] + curve[2] * weightV[2] + curve[3] * weightV[3];
            left = qMin(left, point.x());
            top = qMin(top, point.y());
            right = qMax(right, point.x());
            bottom = qMax(bottom, point.y());
        }
    }

    return QRectF(QPointF(left, top), QPointF(right, bottom));
}

bool PDFTensorPatch::isFolded() const
{
    // The orientation of the vectors of the derivatives in both directions changes in a fold. The derivatives are combinations
    // of the differences of the control points with positive weights, so if all of the
    // differences have the same orientation, then the patch isn't folded. An edge can be a single
    // point, so a value close to zero is only an error of the rounding.
    const PDFReal tolerance = 1e-9 * (m_boundingBox.width() * m_boundingBox.width() + m_boundingBox.height() * m_boundingBox.height());
    auto isSameOrientation = [tolerance](const auto& vectorsU, const auto& vectorsV)
    {
        bool hasPositive = false;
        bool hasNegative = false;
        for (const QPointF& vectorU : vectorsU)
        {
            for (const QPointF& vectorV : vectorsV)
            {
                const PDFReal orientation = vectorU.x() * vectorV.y() - vectorU.y() * vectorV.x();
                hasPositive = hasPositive || orientation > tolerance;
                hasNegative = hasNegative || orientation < -tolerance;
            }
        }
        return !hasPositive || !hasNegative;
    };

    std::array<QPointF, 12> differencesU;
    std::array<QPointF, 12> differencesV;
    for (size_t i = 0; i < differencesU.size(); ++i)
    {
        differencesU[i] = m_P[i / 4 + 1][i % 4] - m_P[i / 4][i % 4];
        differencesV[i] = m_P[i % 4][i / 4 + 1] - m_P[i % 4][i / 4];
    }
    if (isSameOrientation(differencesU, differencesV))
    {
        return false;
    }

    // The condition isn't necessary, so look at the patch itself
    constexpr int STEPS = 8;
    bool hasPositive = false;
    bool hasNegative = false;
    for (int i = 0; i <= STEPS; ++i)
    {
        for (int j = 0; j <= STEPS; ++j)
        {
            const PDFReal u = PDFReal(i) / STEPS;
            const PDFReal v = PDFReal(j) / STEPS;
            const QPointF vectorU = getValue(u, v, 1, 0);
            const QPointF vectorV = getValue(u, v, 0, 1);
            const PDFReal orientation = vectorU.x() * vectorV.y() - vectorU.y() * vectorV.x();
            hasPositive = hasPositive || orientation > tolerance;
            hasNegative = hasNegative || orientation < -tolerance;
        }
    }
    return hasPositive && hasNegative;
}

ShadingType PDFTensorProductPatchShading::getShadingType() const
{
    return ShadingType::TensorProductPatchMesh;
}

PDFTensorPatches PDFTensorProductPatchShading::createPatches(QTransform userSpaceToDeviceSpaceMatrix) const
{
    QTransform patternSpaceToDeviceSpaceMatrix = getPatternSpaceToDeviceSpaceMatrix(userSpaceToDeviceSpaceMatrix);

    size_t bitsPerPatch = m_bitsPerFlag + 16 * 2 * m_bitsPerCoordinate + 4 * m_colorComponentCount * m_bitsPerComponent;
    size_t remainder = (8 - (bitsPerPatch % 8)) % 8;
    bitsPerPatch += remainder;
    size_t bytesPerPatch = bitsPerPatch / 8;
    size_t patchCountEstimate = m_data.size() / bytesPerPatch;

    const PDFReal vertexScaleRatio = 1.0 / double((static_cast<uint64_t>(1) << m_bitsPerCoordinate) - 1);
    const PDFReal xScaleRatio = (m_xmax - m_xmin) * vertexScaleRatio;
    const PDFReal yScaleRatio = (m_ymax - m_ymin) * vertexScaleRatio;

    PDFTensorPatches patches;
    patches.reserve(patchCountEstimate);

    PDFBitReader reader(&m_data, 8);

    auto readPoint = [this, &reader, &patternSpaceToDeviceSpaceMatrix, xScaleRatio, yScaleRatio]() -> QPointF
    {
        const PDFReal x = m_xmin + (reader.read(m_bitsPerCoordinate)) * xScaleRatio;
        const PDFReal y = m_ymin + (reader.read(m_bitsPerCoordinate)) * yScaleRatio;
        return patternSpaceToDeviceSpaceMatrix.map(QPointF(x, y));
    };

    while (!reader.isAtEnd())
    {
        const uint8_t flags = readFlag(reader);
        if (flags != 0 && patches.empty())
        {
            throw PDFException(PDFTranslationContext::tr("Nonzero flag for first patch (flags = %1).").arg(flags));
        }

        switch (flags)
        {
            case 0:
            {
                PDFTensorPatch::PointMatrix P = { };
                PDFTensorPatch::Colors colors = { };

                P[0][0] = readPoint();
                P[0][1] = readPoint();
                P[0][2] = readPoint();
                P[0][3] = readPoint();
                P[1][3] = readPoint();
                P[2][3] = readPoint();
                P[3][3] = readPoint();
                P[3][2] = readPoint();
                P[3][1] = readPoint();
                P[3][0] = readPoint();
                P[2][0] = readPoint();
                P[1][0] = readPoint();
                P[1][1] = readPoint();
                P[1][2] = readPoint();
                P[2][2] = readPoint();
                P[2][1] = readPoint();

                colors[PDFTensorPatch::C_00] = readColor(reader);
                colors[PDFTensorPatch::C_03] = readColor(reader);
                colors[PDFTensorPatch::C_33] = readColor(reader);
                colors[PDFTensorPatch::C_30] = readColor(reader);

                patches.emplace_back(P, colors);
                break;
            }

            case 1:
            {
                const PDFTensorPatch& previousPatch = patches.back();
                const PDFTensorPatch::PointMatrix& PPrevious = previousPatch.getP();
                const PDFTensorPatch::Colors& colorsPrevious = previousPatch.getColors();

                PDFTensorPatch::PointMatrix P = { };
                PDFTensorPatch::Colors colors = { };

                P[1][3] = readPoint();
                P[2][3] = readPoint();
                P[3][3] = readPoint();
                P[3][2] = readPoint();
                P[3][1] = readPoint();
                P[3][0] = readPoint();
                P[2][0] = readPoint();
                P[1][0] = readPoint();
                P[1][1] = readPoint();
                P[1][2] = readPoint();
                P[2][2] = readPoint();
                P[2][1] = readPoint();

                colors[PDFTensorPatch::C_33] = readColor(reader);
                colors[PDFTensorPatch::C_30] = readColor(reader);

                // Copy data from previous patch according the PDF specification:
                P[0][0] = PPrevious[0][3];
                P[0][1] = PPrevious[1][3];
                P[0][2] = PPrevious[2][3];
                P[0][3] = PPrevious[3][3];

                colors[PDFTensorPatch::C_00] = colorsPrevious[PDFTensorPatch::C_03];
                colors[PDFTensorPatch::C_03] = colorsPrevious[PDFTensorPatch::C_33];

                patches.emplace_back(P, colors);
                break;
            }

            case 2:
            {
                const PDFTensorPatch& previousPatch = patches.back();
                const PDFTensorPatch::PointMatrix& PPrevious = previousPatch.getP();
                const PDFTensorPatch::Colors& colorsPrevious = previousPatch.getColors();

                PDFTensorPatch::PointMatrix P = { };
                PDFTensorPatch::Colors colors = { };

                P[1][3] = readPoint();
                P[2][3] = readPoint();
                P[3][3] = readPoint();
                P[3][2] = readPoint();
                P[3][1] = readPoint();
                P[3][0] = readPoint();
                P[2][0] = readPoint();
                P[1][0] = readPoint();
                P[1][1] = readPoint();
                P[1][2] = readPoint();
                P[2][2] = readPoint();
                P[2][1] = readPoint();

                colors[PDFTensorPatch::C_33] = readColor(reader);
                colors[PDFTensorPatch::C_30] = readColor(reader);

                // Copy data from previous patch according the PDF specification:
                P[0][0] = PPrevious[3][3];
                P[0][1] = PPrevious[3][2];
                P[0][2] = PPrevious[3][1];
                P[0][3] = PPrevious[3][0];

                colors[PDFTensorPatch::C_00] = colorsPrevious[PDFTensorPatch::C_33];
                colors[PDFTensorPatch::C_03] = colorsPrevious[PDFTensorPatch::C_30];

                patches.emplace_back(P, colors);
                break;
            }

            case 3:
            {
                const PDFTensorPatch& previousPatch = patches.back();
                const PDFTensorPatch::PointMatrix& PPrevious = previousPatch.getP();
                const PDFTensorPatch::Colors& colorsPrevious = previousPatch.getColors();

                PDFTensorPatch::PointMatrix P = { };
                PDFTensorPatch::Colors colors = { };

                P[1][3] = readPoint();
                P[2][3] = readPoint();
                P[3][3] = readPoint();
                P[3][2] = readPoint();
                P[3][1] = readPoint();
                P[3][0] = readPoint();
                P[2][0] = readPoint();
                P[1][0] = readPoint();
                P[1][1] = readPoint();
                P[1][2] = readPoint();
                P[2][2] = readPoint();
                P[2][1] = readPoint();

                colors[PDFTensorPatch::C_33] = readColor(reader);
                colors[PDFTensorPatch::C_30] = readColor(reader);

                // Copy data from previous patch according the PDF specification:
                P[0][0] = PPrevious[3][0];
                P[0][1] = PPrevious[2][0];
                P[0][2] = PPrevious[1][0];
                P[0][3] = PPrevious[0][0];

                colors[PDFTensorPatch::C_00] = colorsPrevious[PDFTensorPatch::C_30];
                colors[PDFTensorPatch::C_03] = colorsPrevious[PDFTensorPatch::C_00];

                patches.emplace_back(P, colors);
                break;
            }

            default:
                patches.clear();
                return patches;
        }
    }

    return patches;
}

PDFMesh PDFTensorProductPatchShading::createMesh(const PDFMeshQualitySettings& settings,
                                                 const PDFCMS* cms,
                                                 RenderingIntent intent,
                                                 PDFRenderErrorReporter* reporter,
                                                 const PDFOperationControl* operationControl,
                                                 PDFMeshLimit* limit) const
{
    if (isNoneColorSpace())
    {
        return PDFMesh();
    }

    PDFMesh mesh = createEmptyMesh(settings);

    // Two triangles per patch at least (fillMesh), the patches counted before they are made: a
    // patch of the least size has 12 points (ISO 32000-2, 8.7.4.5.8)
    if (isOverLimit(limit, 2.0 * PDFReal(getMaximumPatchCount(12))))
    {
        return PDFMesh();
    }

    PDFTensorPatches patches = createPatches(settings.userSpaceToDeviceSpaceMatrix);

    if (patches.empty())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid data in tensor product patch shading."));
    }

    fillMesh(mesh, settings, patches, cms, intent, reporter, operationControl, limit);
    return mesh;
}

size_t PDFTensorProductPatchShadingBase::getMaximumPatchCount(size_t pointCount) const
{
    // A patch, which shares an edge with the previous one (the flag 1, 2 or 3), has the flag, its
    // own points and two colors
    const size_t bitsPerPatch = m_bitsPerFlag + pointCount * 2 * m_bitsPerCoordinate + 2 * m_colorComponentCount * m_bitsPerComponent;
    return bitsPerPatch > 0 ? (size_t(m_data.size()) * 8) / bitsPerPatch : 0;
}

struct PDFTensorProductPatchShadingBase::Triangle
{
    std::array<QPointF, 3> uvCoordinates;
    std::array<QPointF, 3> devicePoints;

    QPointF getCenter() const
    {
        constexpr PDFReal coefficient = 1.0 / 3.0;
        return (uvCoordinates[0] + uvCoordinates[1] + uvCoordinates[2]) * coefficient;
    }

    void fillTriangleDevicePoints(const PDFTensorPatch& patch)
    {
        Q_ASSERT(uvCoordinates.size() == devicePoints.size());
        for (size_t i = 0; i < uvCoordinates.size(); ++i)
        {
            devicePoints[i] = patch.getValue(uvCoordinates[i].x(), uvCoordinates[i].y());
        }
    }

    PDFReal getArea() const
    {
        const PDFReal x1 = devicePoints[0].x();
        const PDFReal y1 = devicePoints[0].y();
        const PDFReal x2 = devicePoints[1].x();
        const PDFReal y2 = devicePoints[1].y();
        const PDFReal x3 = devicePoints[2].x();
        const PDFReal y3 = devicePoints[2].y();

        // Use shoelace formula to determine the triangle area, see
        // https://en.wikipedia.org/wiki/Shoelace_formula
        return std::fabs(0.5 * (x1 * y2 + x2 * y3 + x3 * y1 - x2 * y1 - x3 * y2 - x1 * y3));
    }
};

class PDFTensorPatchesSample : public PDFShadingSampler
{
public:
    PDFTensorPatchesSample(const PDFTensorProductPatchShadingBase* shadingPattern, QTransform userSpaceToDeviceSpaceMatrix) :
        PDFShadingSampler(shadingPattern),
        m_tensorProductShadingPattern(shadingPattern)
    {
        m_patches = shadingPattern->createPatches(userSpaceToDeviceSpaceMatrix);
        std::reverse(m_patches.begin(), m_patches.end());
    }

    virtual bool sample(const QPointF& devicePoint, PDFColorBuffer outputBuffer, int limit) const override
    {
        constexpr PDFReal epsilon = 0.001;
        std::array initialSamples = { QPointF(0.5, 0.5), // Middle of the patch
                                      QPointF(0.0, 0.0), QPointF(1.0, 0.0), QPointF(0.0, 1.0), QPointF(1.0, 1.0), // Four corners
                                      QPointF(0.5, 0.0), QPointF(0.5, 1.0), QPointF(0.0, 0.5), QPointF(1.0, 0.5) }; // Middle point of edges

        for (const PDFTensorPatch& patch : m_patches)
        {
            PDFReal u = -1.0;
            PDFReal v = -1.0;

            for (const QPointF& initialSample : initialSamples)
            {
                PDFReal uSample = initialSample.x();
                PDFReal vSample = initialSample.y();

                if (patch.getUV(uSample, vSample, devicePoint.x(), devicePoint.y(), epsilon, limit))
                {
                    // We have successfully retrieved u,v source for the target x,y point. But is it actually
                    // better than previous sample?
                    if (vSample > v || (qAbs(vSample - v) < epsilon && uSample > u))
                    {
                        u = uSample;
                        v = vSample;
                    }
                }
            }

            if (u >= 0.0 && v >= 0.0)
            {
                const PDFTensorPatch::Colors& colors = patch.getColors();
                const PDFColor& topLeft = colors[PDFTensorPatch::C_00];
                const PDFColor& topRight = colors[PDFTensorPatch::C_30];
                const PDFColor& bottomLeft = colors[PDFTensorPatch::C_03];
                const PDFColor& bottomRight = colors[PDFTensorPatch::C_33];

                PDFColor color;
                color.resize(topLeft.size());

                const size_t colorComponentCount = color.size();
                for (size_t i = 0; i < colorComponentCount; ++i)
                {
                    color[i] = topLeft[i] * (1.0 - u) * (1.0 - v) +
                               topRight[i] * u * (1.0 - v) +
                               bottomLeft[i] * (1.0 - u) * v +
                               bottomRight[i] * u * v;
                }

                PDFColor finalColor = m_tensorProductShadingPattern->getColor(color);
                if (finalColor.size() != outputBuffer.size())
                {
                    return false;
                }

                for (size_t i = 0; i < finalColor.size(); ++i)
                {
                    outputBuffer[i] = finalColor[i];
                }

                return true;
            }
        }

        return false;
    }

private:
    const PDFTensorProductPatchShadingBase* m_tensorProductShadingPattern;
    PDFTensorPatches m_patches;
};

PDFShadingSampler* PDFTensorProductPatchShadingBase::createSampler(QTransform userSpaceToDeviceSpaceMatrix) const
{
    PDFTensorPatches patches = createPatches(userSpaceToDeviceSpaceMatrix);

    if (patches.empty())
    {
        return nullptr;
    }

    return new PDFTensorPatchesSample(this, userSpaceToDeviceSpaceMatrix);
}

bool PDFTensorProductPatchShadingBase::isEdgeDivided(const PDFTensorPatch& patch, const PDFShadingColors& colors, QPointF uv1, QPointF uv2, const PDFMeshQualitySettings& settings) const
{
    if (qMax(qAbs(uv1.x() - uv2.x()), qAbs(uv1.y() - uv2.y())) <= MINIMAL_PATCH_TRIANGLE_SIZE)
    {
        return false;
    }

    // The result must not depend on the direction of the edge
    if (std::pair(uv1.x(), uv1.y()) > std::pair(uv2.x(), uv2.y()))
    {
        std::swap(uv1, uv2);
    }

    // Edge is a curve in the device space
    std::array<QPointF, 5> points;
    PDFReal length = 0.0;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const PDFReal ratio = PDFReal(i) / PDFReal(points.size() - 1);
        const QPointF uv = uv1 * (1.0 - ratio) + uv2 * ratio;
        points[i] = patch.getValue(uv.x(), uv.y());
        length += i > 0 ? QLineF(points[i - 1], points[i]).length() : 0.0;
    }

    // If we divide the edge, then its parts will have the length at least about settings.minimalMeshResolution
    if (!(length >= settings.minimalMeshResolution * 2.0))
    {
        return false;
    }

    if (length >= settings.preferredMeshResolution || !isSimilarColor(getPatchColor(patch, uv1), getPatchColor(patch, uv2), colors, settings.tolerance))
    {
        return true;
    }

    // The curve is replaced by a line, if it is almost straight
    const PDFReal tolerance = settings.minimalMeshResolution * 0.02;
    const QPointF chord = points.back() - points.front();
    const PDFReal chordLength = std::hypot(chord.x(), chord.y());
    for (size_t i = 1; i + 1 < points.size(); ++i)
    {
        const QPointF vector = points[i] - points.front();
        const PDFReal distance = chordLength > tolerance ? qAbs(vector.x() * chord.y() - vector.y() * chord.x()) / chordLength
                                                         : std::hypot(vector.x(), vector.y());
        if (distance > tolerance)
        {
            return true;
        }
    }

    return false;
}

int PDFTensorProductPatchShadingBase::getRowCount(const PDFTensorPatch& patch, const PDFMeshQualitySettings& settings, size_t maximumTriangleCount)
{
    constexpr size_t MAXIMUM_ROW_COUNT = 64;
    const size_t maximumRowCount = std::bit_floor(qMin(maximumTriangleCount / 2, MAXIMUM_ROW_COUNT));
    if (maximumRowCount <= 1 || !patch.isFolded())
    {
        return 1;
    }

    // The rows have about the same height as the smallest triangles. Their number is a power of two, so the
    // edges are divided in the same points as those of the neighboring patches.
    const QRectF& box = patch.getBoundingBox();
    const PDFReal rowCount = qBound(1.0, qMax(box.width(), box.height()) / settings.minimalMeshResolution, PDFReal(maximumRowCount));
    return int(std::bit_ceil(static_cast<unsigned int>(rowCount)));
}

PDFColor PDFTensorProductPatchShadingBase::getPatchColor(const PDFTensorPatch& patch, const QPointF& uv)
{
    // Perform bilinear interpolation of colors, u is column, v is row
    const PDFTensorPatch::Colors& colors = patch.getColors();

    const PDFColor& topLeft = colors[PDFTensorPatch::C_00];
    const PDFColor& topRight = colors[PDFTensorPatch::C_30];
    const PDFColor& bottomLeft = colors[PDFTensorPatch::C_03];
    const PDFColor& bottomRight = colors[PDFTensorPatch::C_33];

    const PDFColor top = PDFAbstractColorSpace::mixColors(topLeft, topRight, uv.x());
    const PDFColor bottom = PDFAbstractColorSpace::mixColors(bottomLeft, bottomRight, uv.x());
    return PDFAbstractColorSpace::mixColors(top, bottom, uv.y());
}

void PDFTensorProductPatchShadingBase::fillMesh(PDFMesh& mesh,
                                                const PDFMeshQualitySettings& settings,
                                                const PDFTensorPatch& patch,
                                                const PDFShadingColors& colors,
                                                const PDFCMS* cms,
                                                RenderingIntent intent,
                                                PDFRenderErrorReporter* reporter,
                                                const PDFOperationControl* operationControl,
                                                PDFMeshLimit* limit,
                                                size_t maximumTriangleCount) const
{
    const QRectF& area = settings.deviceSpaceMeshingArea;
    auto isVisible = [&area](const QRectF& box)
    {
        return box.left() <= area.right() && box.right() >= area.left() && box.top() <= area.bottom() && box.bottom() >= area.top();
    };
    if (!isVisible(patch.getBoundingBox()))
    {
        return;
    }
    const bool isWholeVisible = area.contains(patch.getBoundingBox());

    // The patch is divided into triangles in the space of its parameters (u, v), until the triangles are small enough (to
    // satisfy at least preferred mesh resolution), their edges are almost straight and the color is almost
    // constant in them. Only the edges are tested, see isEdgeDivided, and a triangle
    // is divided by the middles of its edges, which are to be divided. All triangles of the same size
    // are processed before the smaller ones, so the patch is divided evenly, if it has too many triangles.

    const int rowCount = getRowCount(patch, settings, maximumTriangleCount);
    std::vector<Triangle> triangles;
    for (int row = 0; row < rowCount; ++row)
    {
        const PDFReal top = PDFReal(row) / rowCount;
        const PDFReal bottom = PDFReal(row + 1) / rowCount;
        addTriangle(triangles, patch, { QPointF(0.0, top), QPointF(1.0, top), QPointF(0.0, bottom) });
        addTriangle(triangles, patch, { QPointF(1.0, top), QPointF(1.0, bottom), QPointF(0.0, bottom) });
    }
    std::vector<Triangle> unfinishedTriangles;
    std::vector<Triangle> finishedTriangles;

    for (size_t index = 0; index < triangles.size() || !unfinishedTriangles.empty(); ++index)
    {
        if (index == triangles.size())
        {
            triangles.swap(unfinishedTriangles);
            unfinishedTriangles.clear();
            index = 0;
        }

        // Mesh generation is canceled
        if (PDFOperationControl::isOperationCanceled(operationControl))
        {
            mesh = PDFMesh();
            return;
        }

        const Triangle& triangle = triangles[index];
        const std::array<QPointF, 3>& uv = triangle.uvCoordinates;

        if (!isWholeVisible)
        {
            const auto [left, right] = std::minmax({ uv[0].x(), uv[1].x(), uv[2].x() });
            const auto [top, bottom] = std::minmax({ uv[0].y(), uv[1].y(), uv[2].y() });
            if (!isVisible(patch.getBoundingBox(QRectF(QPointF(left, top), QPointF(right, bottom)))))
            {
                continue;
            }
        }

        const size_t remainingCount = finishedTriangles.size() + unfinishedTriangles.size() + triangles.size() - index;
        const bool canDivide = limit || remainingCount < maximumTriangleCount;
        std::array<bool, 3> isDivided = { };
        std::array<QPointF, 3> middles;
        int dividedCount = 0;
        for (size_t i = 0; i < uv.size(); ++i)
        {
            // Edge i is opposite to the vertex i
            const QPointF& uv1 = uv[(i + 1) % 3];
            const QPointF& uv2 = uv[(i + 2) % 3];
            isDivided[i] = canDivide && isEdgeDivided(patch, colors, uv1, uv2, settings);
            middles[i] = (uv1 + uv2) * 0.5;
            dividedCount += isDivided[i] ? 1 : 0;
        }

        switch (dividedCount)
        {
            case 0:
            {
                finishedTriangles.push_back(triangle);
                break;
            }

            case 1:
            {
                const size_t i = isDivided[0] ? 0 : (isDivided[1] ? 1 : 2);
                addTriangle(unfinishedTriangles, patch, { uv[i], uv[(i + 1) % 3], middles[i] });
                addTriangle(unfinishedTriangles, patch, { uv[i], middles[i], uv[(i + 2) % 3] });
                break;
            }

            case 2:
            {
                // Edges of the vertex i are divided, the opposite one is not
                const size_t i = !isDivided[0] ? 0 : (!isDivided[1] ? 1 : 2);
                const size_t i1 = (i + 1) % 3;
                const size_t i2 = (i + 2) % 3;
                addTriangle(unfinishedTriangles, patch, { uv[i], middles[i2], middles[i1] });
                addTriangle(unfinishedTriangles, patch, { middles[i2], uv[i1], middles[i1] });
                addTriangle(unfinishedTriangles, patch, { uv[i1], uv[i2], middles[i1] });
                break;
            }

            default:
            {
                addTriangle(unfinishedTriangles, patch, { uv[0], middles[2], middles[1] });
                addTriangle(unfinishedTriangles, patch, { uv[1], middles[2], middles[0] });
                addTriangle(unfinishedTriangles, patch, { uv[2], middles[1], middles[0] });
                addTriangle(unfinishedTriangles, patch, { middles[2], middles[1], middles[0] });
                break;
            }
        }

        // Every triangle, which is not finished, ends as one triangle of the mesh at least: a
        // mesh over the limit is known now
        if (limit && isOverLimit(limit, PDFReal(mesh.getTriangles().size()) + PDFReal(finishedTriangles.size()) + PDFReal(unfinishedTriangles.size()) + PDFReal(triangles.size() - index - 1)))
        {
            mesh = PDFMesh();
            return;
        }
    }

    // Sort the triangles according the standard, see getRowCount
    auto comparator = [rowCount](const Triangle& left, const Triangle& right)
    {
        const QPointF leftCenter = left.getCenter();
        const QPointF rightCenter = right.getCenter();
        return std::pair(std::floor(leftCenter.y() * rowCount), leftCenter.x()) < std::pair(std::floor(rightCenter.y() * rowCount), rightCenter.x());
    };
    PDFExecutionPolicy::sort(PDFExecutionPolicy::Scope::Content, finishedTriangles.begin(), finishedTriangles.end(), comparator);

    std::vector<QPointF> vertices;
    std::vector<PDFMesh::Triangle> meshTriangles;

    vertices.reserve(finishedTriangles.size() * 3);
    meshTriangles.reserve(finishedTriangles.size());

    size_t vertexIndex = 0;
    for (const Triangle& triangle : finishedTriangles)
    {
        vertices.push_back(triangle.devicePoints[0]);
        vertices.push_back(triangle.devicePoints[1]);
        vertices.push_back(triangle.devicePoints[2]);

        // Color function is applied to the interpolated parameter (ISO 32000-2, 8.7.4.5.7)
        PDFColor color = getColor(getPatchColor(patch, triangle.getCenter()));
        const QRgb rgbColor = m_colorSpace->getColor(color, cms, intent, reporter).rgba64().toArgb32();

        PDFMesh::Triangle meshTriangle;
        meshTriangle.v1 = static_cast<uint32_t>(vertexIndex++);
        meshTriangle.v2 = static_cast<uint32_t>(vertexIndex++);
        meshTriangle.v3 = static_cast<uint32_t>(vertexIndex++);
        meshTriangle.color = rgbColor;
        meshTriangles.push_back(meshTriangle);
    }

    mesh.addMesh(qMove(vertices), qMove(meshTriangles));
}

void PDFTensorProductPatchShadingBase::fillMesh(PDFMesh& mesh,
                                                const PDFMeshQualitySettings& settings,
                                                const PDFTensorPatches& patches,
                                                const PDFCMS* cms,
                                                RenderingIntent intent,
                                                PDFRenderErrorReporter* reporter,
                                                const PDFOperationControl* operationControl,
                                                PDFMeshLimit* limit) const
{
    const PDFShadingColors colors = createParameterColors(cms, intent, reporter);
    for (size_t i = 0; i < patches.size(); ++i)
    {
        // Triangles, which are left, are divided evenly between the patches. Each patch has two triangles at least.
        const size_t triangleCount = qMin(mesh.getTriangles().size(), MAXIMUM_TRIANGLE_COUNT);
        const size_t maximumTriangleCount = (MAXIMUM_TRIANGLE_COUNT - triangleCount) / (patches.size() - i);
        fillMesh(mesh, settings, patches[i], colors, cms, intent, reporter, operationControl, limit, maximumTriangleCount);

        if (limit && (limit->isExceeded || PDFOperationControl::isOperationCanceled(operationControl)))
        {
            // Over the limit, or canceled (the mesh of a patch is empty then): no mesh
            mesh = PDFMesh();
            return;
        }
    }
}

void PDFTensorProductPatchShadingBase::addTriangle(std::vector<Triangle>& triangles, const PDFTensorPatch& patch, std::array<QPointF, 3> uvCoordinates)
{
    Q_ASSERT(uvCoordinates[0] != uvCoordinates[1] && uvCoordinates[1] != uvCoordinates[2]);

    Triangle triangle;
    triangle.uvCoordinates = uvCoordinates;
    triangle.fillTriangleDevicePoints(patch);

    triangles.push_back(triangle);
}

ShadingType PDFCoonsPatchShading::getShadingType() const
{
    return ShadingType::CoonsPatchMesh;
}

PDFTensorPatches PDFCoonsPatchShading::createPatches(QTransform userSpaceToDeviceSpaceMatrix) const
{
    QTransform patternSpaceToDeviceSpaceMatrix = getPatternSpaceToDeviceSpaceMatrix(userSpaceToDeviceSpaceMatrix);

    size_t bitsPerPatch = m_bitsPerFlag + 16 * 2 * m_bitsPerCoordinate + 4 * m_colorComponentCount * m_bitsPerComponent;
    size_t remainder = (8 - (bitsPerPatch % 8)) % 8;
    bitsPerPatch += remainder;
    size_t bytesPerPatch = bitsPerPatch / 8;
    size_t patchCountEstimate = m_data.size() / bytesPerPatch;

    const PDFReal vertexScaleRatio = 1.0 / double((static_cast<uint64_t>(1) << m_bitsPerCoordinate) - 1);
    const PDFReal xScaleRatio = (m_xmax - m_xmin) * vertexScaleRatio;
    const PDFReal yScaleRatio = (m_ymax - m_ymin) * vertexScaleRatio;

    PDFTensorPatches patches;
    patches.reserve(patchCountEstimate);

    PDFBitReader reader(&m_data, 8);

    auto readPoint = [this, &reader, &patternSpaceToDeviceSpaceMatrix, xScaleRatio, yScaleRatio]() -> QPointF
    {
        const PDFReal x = m_xmin + (reader.read(m_bitsPerCoordinate)) * xScaleRatio;
        const PDFReal y = m_ymin + (reader.read(m_bitsPerCoordinate)) * yScaleRatio;
        return patternSpaceToDeviceSpaceMatrix.map(QPointF(x, y));
    };

    std::array<QPointF, 12> vertices;
    std::array<PDFColor, 4> colors;

    auto createTensorPatch = [&]
    {
        /*
         * Jakub Melka: please see following pictures, in PDF 1.7 specification, figures 4.22 and 4.24.
         * We copy the control points to the tensor patch in the appropriate order.
         *
         *              P_13               P_23                               V_5                 V_6
         *             /                       \                             /                       \
         *        P_03/                         \ P_33                   V_4/                         \ V_7
         *          |-----------------------------|                       |-----------------------------|
         *        / |                             |\                    / | C_2                    C_3  |\
         *       /  |                             | \                  /  |                             | \
         *    P_02  |                             |  P_32            V_3  |                             |  V_8
         *          |        P_12     P_22        |                       |                             |
         *          |                             |                       |                             |
         *          |                             |                       |                             |
         *          |                             |                       |                             |
         *          |        P_11     P_21        |                       |                             |
         *          |                             |                       |                             |
         *    P_01  |                             |  P_31           V_2   |                             |  V_9
         *       \  |                             | /                  \  |                             | /
         *        \ |                             |/                    \ | C_1                    C_4  |/
         *          |-----------------------------|                       |-----------------------------|
         *      P_00  \                         / P_30                V_1   \                         / V_10
         *             \                       /                             \                       /
         *             P_10                 P_20                             V_12                 V_11
         */

        PDFTensorPatch::PointMatrix P;
        PDFTensorPatch::Colors tensorColors;

        P[0][0] = vertices[0];
        P[0][1] = vertices[1];
        P[0][2] = vertices[2];
        P[0][3] = vertices[3];
        P[1][3] = vertices[4];
        P[2][3] = vertices[5];
        P[3][3] = vertices[6];
        P[3][2] = vertices[7];
        P[3][1] = vertices[8];
        P[3][0] = vertices[9];
        P[2][0] = vertices[10];
        P[1][0] = vertices[11];

        auto computeTensorInterior = [](QPointF p1, QPointF p2, QPointF p3, QPointF p4, QPointF p5, QPointF p6, QPointF p7, QPointF p8)
        {
            return (-4.0 * p1 + 6.0 * (p2 + p3) - 2.0 * (p4 + p5) + 3.0 * (p6 + p7) - p8) / 9.0;
        };

        P[1][1] = computeTensorInterior(P[0][0], P[0][1], P[1][0], P[0][3], P[3][0], P[3][1], P[1][3], P[3][3]);
        P[1][2] = computeTensorInterior(P[0][3], P[0][2], P[1][3], P[0][0], P[3][3], P[3][2], P[1][0], P[3][0]);
        P[2][1] = computeTensorInterior(P[3][0], P[3][1], P[2][0], P[3][3], P[0][0], P[0][1], P[2][3], P[0][3]);
        P[2][2] = computeTensorInterior(P[3][3], P[3][2], P[2][3], P[3][0], P[0][3], P[0][2], P[2][0], P[0][0]);

        tensorColors[PDFTensorPatch::C_00] = colors[0];
        tensorColors[PDFTensorPatch::C_03] = colors[1];
        tensorColors[PDFTensorPatch::C_33] = colors[2];
        tensorColors[PDFTensorPatch::C_30] = colors[3];

        patches.emplace_back(P, tensorColors);
    };

    auto readPatchesFlag123 = [&]
    {
        for (size_t i = 4; i < vertices.size(); ++i)
        {
            vertices[i] = readPoint();
        }

        colors[2] = readColor(reader);
        colors[3] = readColor(reader);
    };

    while (!reader.isAtEnd())
    {
        const uint8_t flags = readFlag(reader);
        if (flags != 0 && patches.empty())
        {
            throw PDFException(PDFTranslationContext::tr("Nonzero flag for first patch (flags = %1).").arg(flags));
        }

        switch (flags)
        {
            case 0:
            {
                // New Coons patch
                for (size_t i = 0; i < vertices.size(); ++i)
                {
                    vertices[i] = readPoint();
                }
                for (size_t i = 0; i < colors.size(); ++i)
                {
                    colors[i] = readColor(reader);
                }

                createTensorPatch();
                break;
            }

            case 1:
            {
                vertices[0] = vertices[3];
                vertices[1] = vertices[4];
                vertices[2] = vertices[5];
                vertices[3] = vertices[6];

                colors[0] = colors[1];
                colors[1] = colors[2];

                readPatchesFlag123();
                createTensorPatch();
                break;
            }

            case 2:
            {
                vertices[0] = vertices[6];
                vertices[1] = vertices[7];
                vertices[2] = vertices[8];
                vertices[3] = vertices[9];

                colors[0] = colors[2];
                colors[1] = colors[3];

                readPatchesFlag123();
                createTensorPatch();
                break;
            }

            case 3:
            {
                vertices[3] = vertices[0];
                vertices[0] = vertices[9];
                vertices[1] = vertices[10];
                vertices[2] = vertices[11];

                colors[1] = colors[0];
                colors[0] = colors[3];

                readPatchesFlag123();
                createTensorPatch();
                break;
            }

            default:
                // This is error, clear patches and return
                patches.clear();
                return patches;
        }
    }

    return patches;
}

PDFMesh PDFCoonsPatchShading::createMesh(const PDFMeshQualitySettings& settings,
                                         const PDFCMS* cms,
                                         RenderingIntent intent,
                                         PDFRenderErrorReporter* reporter,
                                         const PDFOperationControl* operationControl,
                                         PDFMeshLimit* limit) const
{
    if (isNoneColorSpace())
    {
        return PDFMesh();
    }

    PDFMesh mesh = createEmptyMesh(settings);

    // Two triangles per patch at least (fillMesh), the patches counted before they are made: a
    // patch of the least size has 8 points (ISO 32000-2, 8.7.4.5.7)
    if (isOverLimit(limit, 2.0 * PDFReal(getMaximumPatchCount(8))))
    {
        return PDFMesh();
    }

    PDFTensorPatches patches = createPatches(settings.userSpaceToDeviceSpaceMatrix);

    if (patches.empty())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid data in coons patch shading."));
    }

    fillMesh(mesh, settings, patches, cms, intent, reporter, operationControl, limit);
    return mesh;
}

bool PDFShadingSampler::fillBackgroundColor(PDFColorBuffer outputBuffer) const
{
    const auto& originalBackgroundColor = m_pattern->getOriginalBackgroundColor();

    if (originalBackgroundColor.size() == outputBuffer.size())
    {
        for (size_t i = 0; i < outputBuffer.size(); ++i)
        {
            outputBuffer[i] = originalBackgroundColor[i];
        }

        return true;
    }

    return false;
}

}   // namespace pdf
