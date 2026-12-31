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

#include "pdfrastersoftmask.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdftilerenderer.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <utility>

namespace pdf
{

/// Values of a function of the colors of the pixels, each color is computed mostly once
class PDFRasterSoftMaskTable
{
public:
    /// \param memory Memory of the table, the caller releases it
    /// \param componentCount Values of one color
    explicit PDFRasterSoftMaskTable(PDFGraphicsKernelMemory& memory, size_t componentCount) :
        m_componentCount(componentCount),
        m_colors(memory.takeFloats(TABLE_SIZE * componentCount)),
        m_values(memory.takeFloats(TABLE_SIZE))
    {
        // A value of the function is from 0 to 1
        std::fill_n(m_values, TABLE_SIZE, UNKNOWN);
    }

    static qint64 getMemorySize(size_t componentCount) { return qint64((componentCount + 1) * TABLE_SIZE * sizeof(float)); }

    template<typename Function>
    float getValue(const float* color, const Function& function)
    {
        quint32 hash = 0;
        for (size_t i = 0; i < m_componentCount; ++i)
        {
            hash = (hash ^ std::bit_cast<quint32>(color[i])) * 0x9E3779B1u;
        }

        const size_t entry = hash >> (32 - TABLE_BITS);
        float* entryColor = m_colors + entry * m_componentCount;
        if (m_values[entry] == UNKNOWN || !std::equal(color, color + m_componentCount, entryColor))
        {
            std::copy_n(color, m_componentCount, entryColor);
            m_values[entry] = function(color);
        }
        return m_values[entry];
    }

private:
    static constexpr int TABLE_BITS = 10;
    static constexpr size_t TABLE_SIZE = size_t(1) << TABLE_BITS;
    static constexpr float UNKNOWN = -1.0f;

    size_t m_componentCount;
    float* m_colors;
    float* m_values;
};

/// Luminosity of the colors of a blending space (11.5.3), from tints (PDFRasterComponents)
class PDFRasterSoftMaskLuminosity
{
public:
    explicit PDFRasterSoftMaskLuminosity(const PDFColorSpacePointer& space, const PDFCMSPointer& cms) :
        m_componentCount(int(space->getColorComponentCount()))
    {
        switch (space->getColorSpace())
        {
            case PDFAbstractColorSpace::ColorSpace::DeviceGray:
            case PDFAbstractColorSpace::ColorSpace::DeviceRGB:
            case PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
                break;

            case PDFAbstractColorSpace::ColorSpace::CalGray:
            case PDFAbstractColorSpace::ColorSpace::CalRGB:
                // The parameters of the space give Y directly
                m_space = space;
                break;

            default:
            {
                // Y of a profile is the only component of a linear gray space. Without a color management it is as a device space.
                const PDFColorSpacePointer linearSpace(new PDFCalGrayColorSpace(PDFCMS::getDefaultXYZWhitepoint(), PDFColor3{ }, 1.0f));
                m_conversion.emplace(space, linearSpace, cms, PDFRasterConversionMode{ RenderingIntent::RelativeColorimetric, BlackPointCompensationMode::OFF });
                break;
            }
        }
    }

    qint64 getMemorySize(int tileSize) const
    {
        return m_conversion ? m_conversion->getMemorySize(tileSize) : m_space ? PDFRasterSoftMaskTable::getMemorySize(size_t(m_componentCount)) : 0;
    }

    /// Computes the luminosity of opaque colors
    /// \param colors Planes of the tints, each one can be changed
    /// \param ones Plane with ones
    void compute(float* target, const std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS>& colors, const float* ones, int rowLength, int count, int rowCount, PDFGraphicsKernelMemory& memory) const
    {
        const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        if (m_conversion)
        {
            std::array<float*, 1> targets = { target };
            m_conversion->convert(colors.data(), ones, targets.data(), rowLength, count, rowCount, memory);
        }
        else if (m_space)
        {
            PDFRasterSoftMaskTable table(memory, size_t(m_componentCount));
            const auto getY = [this](const float* color) { return PDFRasterColorSpaceHelper::clamp(static_cast<const PDFXYZColorSpace*>(m_space.data())->getXYZ(color)[1]); };
            std::array<float, PDFRasterComponents::MAXIMUM_PROCESS> color = { };
            for (int y = 0; y < rowCount; ++y)
            {
                const qsizetype offset = qsizetype(y) * rowLength;
                for (int x = 0; x < count; ++x)
                {
                    for (int i = 0; i < m_componentCount; ++i)
                    {
                        color[size_t(i)] = 1.0f - colors[size_t(i)][offset + x];
                    }
                    target[offset + x] = table.getValue(color.data(), getY);
                }
            }
            memory.release(mark);
            return;
        }

        for (int y = 0; y < rowCount; ++y)
        {
            // The sum of the inks (10.4.2.2, 10.4.2.3); also a gray and an RGB color has tints here. The result of the conversion is a tint too.
            const qsizetype offset = qsizetype(y) * rowLength;
            float* sum = target + offset;
            if (!m_conversion)
            {
                static constexpr std::array<float, 5> COEFFICIENTS = { 0.30f, 0.59f, 0.11f, 1.0f, 0.0f };
                static constexpr std::array<float, 4> RGB_COEFFICIENTS = { 0.30f, 0.59f, 0.11f, 0.0f };
                switch (m_componentCount)
                {
                    case 1:
                        kernel.scale(sum, colors[0] + offset, 1.0f, count);
                        break;
                    case 3:
                        kernel.combine3(sum, colors[0] + offset, colors[1] + offset, colors[2] + offset, RGB_COEFFICIENTS.data(), count);
                        break;
                    default:
                        kernel.combine4(sum, colors[0] + offset, colors[1] + offset, colors[2] + offset, colors[3] + offset, COEFFICIENTS.data(), count);
                        break;
                }
            }
            float* row = colors[0] + offset;
            kernel.clamp(row, sum, 0.0f, 1.0f, count);
            kernel.complement(sum, row, count);
        }
        memory.release(mark);
    }

private:
    int m_componentCount;
    PDFColorSpacePointer m_space;                           ///< CalGray or CalRGB
    std::optional<PDFRasterColorConversion> m_conversion;   ///< To Y
};

/// Soft mask made from a transparency group (11.5, 11.6.5.1)
class PDFRasterGroupMask : public PDFRasterMask
{
public:
    /// \param drawList List of the group; nullptr or not valid = nothing is visible through the mask
    explicit PDFRasterGroupMask(const PDFRasterSoftMask& softMask, std::unique_ptr<PDFRasterDrawList> drawList, const PDFRasterSourceFactory::ErrorFunction& reportError);

    virtual bool isMovable() const override { return !m_drawList || m_drawList->isMovable(); }
    virtual qint64 getWork() const override;
    virtual qint64 getLimitedWork() const override { return m_drawList ? m_drawList->getLimitedWork() : 0; }
    virtual std::optional<float> getConstant(const QRect& area, const QPointF& offset) const override;
    virtual void addDrawing(const PDFRasterDrawing& drawing, PDFRasterPreparation& preparation) const override;
    virtual qint64 getMemorySize(int tileSize) const override;
    virtual PDFRasterFill getValues(const PDFRasterPlane& plane, const QPointF& offset, PDFTileRenderer& renderer) const override;

private:
    /// The value of the transfer function for one value of the group
    float getTransferred(float value) const;

    /// Fills the plane by one value
    static PDFRasterFill fill(const PDFRasterPlane& plane, float value);

    /// Computes the colors of the group over the backdrop and their luminosity
    void computeLuminosity(const PDFRasterPlane& plane, const PDFTileRenderer::GroupPlanes& planes, int count, PDFGraphicsKernelMemory& memory) const;

    std::unique_ptr<PDFRasterDrawList> m_drawList;
    std::optional<PDFRasterSoftMaskLuminosity> m_luminosity;                    ///< Not in a mask by the alpha
    std::array<float, PDFRasterComponents::MAXIMUM_PROCESS> m_backdrop = { };   ///< /BC, tints
    PDFFunctionPtr m_transferFunction;
    float m_outerValue = 0.0f;                                                  ///< Where the group paints nothing
};

PDFRasterGroupMask::PDFRasterGroupMask(const PDFRasterSoftMask& softMask, std::unique_ptr<PDFRasterDrawList> drawList, const PDFRasterSourceFactory::ErrorFunction& reportError)
{
    if (!drawList || !drawList->isValid())
    {
        return;
    }

    m_drawList = std::move(drawList);
    m_transferFunction = softMask.transferFunction;
    float outerValue = 0.0f;
    if (softMask.type == PDFRasterSoftMask::Type::Luminosity)
    {
        const PDFColorSpacePointer& space = m_drawList->getPageColorSpace();
        const size_t componentCount = space->getColorComponentCount();
        const bool isCmyk = componentCount == PDFRasterComponents::MAXIMUM_PROCESS;
        for (size_t i = 0; i < componentCount; ++i)
        {
            // The default is black (Table 142)
            const float black = isCmyk && i + 1 == componentCount ? 1.0f : 0.0f;
            const float value = softMask.backdrop.size() == componentCount ? PDFRasterColorSpaceHelper::clamp(softMask.backdrop[i]) : black;
            m_backdrop[i] = isCmyk ? value : 1.0f - value;
        }
        m_luminosity.emplace(space, m_drawList->getCms());

        // One pixel of the backdrop by the same way as the others
        constexpr int COUNT = 16;
        PDFGraphicsKernelMemory memory;
        memory.allocate(PDFGraphicsKernelMemory::Mark(m_luminosity->getMemorySize(COUNT)) + (PDFRasterComponents::MAXIMUM_PROCESS + 2) * COUNT * sizeof(float));
        std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> colors = { };
        for (size_t i = 0; i < colors.size(); ++i)
        {
            colors[i] = memory.takeFloats(COUNT);
            std::fill_n(colors[i], COUNT, m_backdrop[i]);
        }
        float* ones = memory.takeFloats(COUNT);
        std::fill_n(ones, COUNT, 1.0f);
        float* values = memory.takeFloats(COUNT);
        m_luminosity->compute(values, colors, ones, COUNT, COUNT, 1, memory);
        outerValue = values[0];
    }

    if (m_transferFunction)
    {
        const double input = double(outerValue);
        double output = 0.0;
        const PDFFunction::FunctionResult result = m_transferFunction->apply(&input, &input + 1, &output, &output + 1);
        if (!result)
        {
            reportError(RenderErrorType::Error, PDFTranslationContext::tr("The transfer function of a soft mask cannot be computed, it is not used. %1").arg(result.errorMessage));
            m_transferFunction.reset();
        }
    }
    m_outerValue = getTransferred(outerValue);
}

float PDFRasterGroupMask::getTransferred(float value) const
{
    if (!m_transferFunction)
    {
        return value;
    }

    // The result is forced to the range (Table 142). A value for which the function has no result stays as it is.
    const double input = double(value);
    double output = 0.0;
    return m_transferFunction->apply(&input, &input + 1, &output, &output + 1) ? PDFRasterColorSpaceHelper::clamp(float(output)) : value;
}

std::optional<float> PDFRasterGroupMask::getConstant(const QRect& area, const QPointF& offset) const
{
    if (m_drawList && m_drawList->hasElements(0, area, offset))
    {
        return std::nullopt;
    }
    return m_outerValue;
}

void PDFRasterGroupMask::addDrawing(const PDFRasterDrawing& drawing, PDFRasterPreparation& preparation) const
{
    if (m_drawList)
    {
        m_drawList->addDrawing(drawing, preparation);
    }
}

qint64 PDFRasterGroupMask::getWork() const
{
    if (!m_drawList)
    {
        return 0;
    }

    // The group and the computation of the values from its planes, which is as painting of two objects over it
    const QSize size = m_drawList->getSize();
    return std::min(m_drawList->getWork() + 2 * qint64(size.width()) * size.height(), PDFRasterPreparation::UNLIMITED_WORK);
}

qint64 PDFRasterGroupMask::getMemorySize(int tileSize) const
{
    if (!m_drawList)
    {
        return 0;
    }

    // The initial backdrop, or the colors over the backdrop with the plane of ones; the table of the transfer function
    const qint64 planeSize = qint64(tileSize) * tileSize * qint64(sizeof(float));
    const qint64 luminositySize = m_luminosity ? (PDFRasterComponents::MAXIMUM_PROCESS + 1) * planeSize + m_luminosity->getMemorySize(tileSize) : 0;
    return m_drawList->getNestedMemorySize() + 2 * luminositySize + PDFRasterSoftMaskTable::getMemorySize(1);
}

PDFRasterFill PDFRasterGroupMask::fill(const PDFRasterPlane& plane, float value)
{
    if (value == 0.0f || value == 1.0f)
    {
        return value == 0.0f ? PDFRasterFill::Empty : PDFRasterFill::Full;
    }
    for (int y = plane.area.top(); y < plane.area.top() + plane.area.height(); ++y)
    {
        std::fill_n(plane.getRow(y), plane.area.width(), value);
    }
    return PDFRasterFill::Partial;
}

void PDFRasterGroupMask::computeLuminosity(const PDFRasterPlane& plane, const PDFTileRenderer::GroupPlanes& planes, int count, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const size_t planeSize = size_t(plane.rowLength) * size_t(plane.area.height());
    float* ones = memory.takeFloats(planeSize);
    std::fill_n(ones, planeSize, 1.0f);

    // C = G + (1 - a) * C0
    std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> colors = { };
    for (size_t i = 0; i < m_drawList->getPageColorSpace()->getColorComponentCount(); ++i)
    {
        colors[i] = memory.takeFloats(planeSize);
        const bool isPainted = planes.painted & PDFRasterComponents::getMask(int(i));
        for (int y = 0; y < plane.area.height(); ++y)
        {
            const qsizetype offset = qsizetype(y) * plane.rowLength;
            if (isPainted)
            {
                kernel.overConstant(colors[i] + offset, planes.colors[i] + offset, planes.alpha + offset, m_backdrop[i], count);
            }
            else
            {
                kernel.subtract(colors[i] + offset, ones + offset, planes.alpha + offset, count);
                float* row = plane.data + offset;
                kernel.scale(row, colors[i] + offset, m_backdrop[i], count);
                kernel.scale(colors[i] + offset, row, 1.0f, count);
            }
        }
    }
    m_luminosity->compute(plane.data, colors, ones, plane.rowLength, count, plane.area.height(), memory);
}

PDFRasterFill PDFRasterGroupMask::getValues(const PDFRasterPlane& plane, const QPointF& offset, PDFTileRenderer& renderer) const
{
    if (const std::optional<float> value = getConstant(plane.area, offset))
    {
        return fill(plane, *value);
    }

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    PDFTileRenderer nestedRenderer(*m_drawList, renderer);
    PDFTileRenderer::GroupPlanes planes = nestedRenderer.takePlanes(plane.area, m_drawList->getGroup(0).components, false);
    if (!nestedRenderer.isInside(plane.area, offset))
    {
        // The group changes only its own pixels, the others have to be empty
        nestedRenderer.clearPlanes(planes);
    }
    if (m_drawList->getGroup(0).isBackdropUsed)
    {
        // The group is composited with the opaque color /BC (11.5.3)
        const size_t planeSize = size_t(plane.rowLength) * size_t(plane.area.height());
        const auto takeConstant = [&memory, planeSize](float value)
        {
            float* data = memory.takeFloats(planeSize);
            std::fill_n(data, planeSize, value);
            return data;
        };
        for (size_t i = 0; i < m_backdrop.size(); ++i)
        {
            planes.backdropColors[i] = m_backdrop[i] != 0.0f ? takeConstant(m_backdrop[i]) : nullptr;
        }
        planes.backdropAlpha = takeConstant(1.0f);
    }
    nestedRenderer.drawNested(planes, plane.area, offset);
    if (planes.isEmpty)
    {
        return fill(plane, m_outerValue);
    }

    const int count = PDFGraphicsKernelMemory::getRowLength(plane.area.width(), sizeof(float));
    const int rowCount = plane.area.height();
    if (m_luminosity)
    {
        computeLuminosity(plane, planes, count, memory);
    }
    else
    {
        for (int y = 0; y < rowCount; ++y)
        {
            kernel.clamp(plane.data + qsizetype(y) * plane.rowLength, planes.alpha + qsizetype(y) * plane.rowLength, 0.0f, 1.0f, count);
        }
    }

    if (m_transferFunction)
    {
        PDFRasterSoftMaskTable table(memory, 1);
        const auto getValue = [this](const float* value) { return getTransferred(*value); };
        for (int y = 0; y < rowCount; ++y)
        {
            float* row = plane.data + qsizetype(y) * plane.rowLength;
            for (int x = 0; x < count; ++x)
            {
                row[x] = table.getValue(row + x, getValue);
            }
        }
    }

    // The values are from 0 to 1, so the sums 0 and 1 for each pixel say that all of them are 0 or 1
    double sum = 0.0;
    for (int y = 0; y < rowCount; ++y)
    {
        sum += double(kernel.sum(plane.data + qsizetype(y) * plane.rowLength, count));
    }
    return sum == 0.0 ? PDFRasterFill::Empty : sum == double(count) * rowCount ? PDFRasterFill::Full : PDFRasterFill::Partial;
}

std::shared_ptr<const PDFRasterMask> PDFRasterSoftMaskFactory::createMask(const PDFRasterSourceFactory::MaskRequest& request)
{
    const PDFRasterSoftMask& softMask = request.scene->softMasks[size_t(request.softMask)];
    std::unique_ptr<PDFRasterDrawList> drawList;
    if (request.nesting.depth > request.settings->maximumDepth)
    {
        request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The soft masks and patterns are nested too deeply."));
    }
    else if (softMask.group < 0 || size_t(softMask.group) >= request.scene->groups.size())
    {
        request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The soft mask of an object is not valid."));
    }
    else
    {
        // The parameters of the graphic state at the moment of gs have no influence on the group, and it has no parent
        const bool isLuminosity = softMask.type == PDFRasterSoftMask::Type::Luminosity;
        PDFRasterDrawListRoot root;
        root.kind = PDFRasterDrawListRoot::Kind::SoftMask;
        root.group = softMask.group;
        root.isBackdrop = isLuminosity && !request.scene->groups[size_t(softMask.group)].isolated;
        root.isAlphaOnly = !isLuminosity;
        root.clips = request.clips;
        root.nesting = request.nesting;
        drawList = std::make_unique<PDFRasterDrawList>(*request.scene, *request.settings, root);
    }
    return std::make_shared<PDFRasterGroupMask>(softMask, std::move(drawList), request.reportError);
}

}   // namespace pdf
