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

#include "pdfrastercolors.h"
#include "pdfexception.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace pdf
{

bool PDFRasterColorSpaceHelper::isDevice(const PDFAbstractColorSpace* space)
{
    switch (space->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::DeviceGray:
        case PDFAbstractColorSpace::ColorSpace::DeviceRGB:
        case PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
            return true;

        default:
            return false;
    }
}

PDFColorSpacePointer PDFRasterColorSpaceHelper::createDevice(size_t componentCount)
{
    if (componentCount == 1)
    {
        return PDFColorSpacePointer(new PDFDeviceGrayColorSpace());
    }
    return componentCount == 3 ? PDFColorSpacePointer(new PDFDeviceRGBColorSpace()) : PDFColorSpacePointer(new PDFDeviceCMYKColorSpace());
}

bool PDFRasterColorSpaceHelper::hasNextSpace(const PDFAbstractColorSpace* space)
{
    switch (space->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::Indexed:
        case PDFAbstractColorSpace::ColorSpace::DeviceN:
            return true;
        case PDFAbstractColorSpace::ColorSpace::Separation:
            return !static_cast<const PDFSeparationColorSpace*>(space)->isAll();
        default:
            return false;
    }
}

PDFColorSpacePointer PDFRasterColorSpaceHelper::getNextSpace(const PDFAbstractColorSpace* space)
{
    switch (space->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::Indexed:
            return static_cast<const PDFIndexedColorSpace*>(space)->getBaseColorSpace();
        case PDFAbstractColorSpace::ColorSpace::Separation:
            return static_cast<const PDFSeparationColorSpace*>(space)->getAlternateColorSpace();
        default:
            Q_ASSERT(space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceN);
            return static_cast<const PDFDeviceNColorSpace*>(space)->getAlternateColorSpace();
    }
}

std::vector<PDFColorComponent> PDFRasterColorSpaceHelper::convertToNextSpace(const PDFAbstractColorSpace* space, const PDFColorBuffer& colors)
{
    switch (space->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::Indexed:
            return static_cast<const PDFIndexedColorSpace*>(space)->transformColorsToBaseColorSpace(colors);
        case PDFAbstractColorSpace::ColorSpace::Separation:
            return static_cast<const PDFSeparationColorSpace*>(space)->transformColorsToBaseColorSpace(colors);
        default:
            Q_ASSERT(space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceN);
            return static_cast<const PDFDeviceNColorSpace*>(space)->transformColorsToBaseColorSpace(colors);
    }
}

/// Keeps the errors of a conversion, each of them once
class PDFRasterColorErrorCollector : public PDFRenderErrorReporter
{
public:
    virtual void reportRenderError(RenderErrorType type, QString message) override { reportRenderErrorOnce(type, message); }
    virtual void reportRenderErrorOnce(RenderErrorType type, QString message) override;

    const QStringList& getErrors() const { return m_errors; }

private:
    QStringList m_errors;
};

void PDFRasterColorErrorCollector::reportRenderErrorOnce(RenderErrorType type, QString message)
{
    Q_UNUSED(type);
    if (!m_errors.contains(message))
    {
        m_errors.push_back(message);
    }
}

/// The different colors of the pixels, so each one is converted once
class PDFRasterColorIndex
{
public:
    /// \param memory Memory of the lists, the caller releases it
    /// \param colorSize Components of a color
    /// \param pixelCount Most pixels
    explicit PDFRasterColorIndex(PDFGraphicsKernelMemory& memory, size_t colorSize, size_t pixelCount) :
        m_memory(memory),
        m_colorSize(colorSize),
        m_colors(memory.takeFloats((pixelCount + 16) * colorSize)),
        m_indices(memory.takeIntegers(pixelCount + 16)),
        m_table(memory.takeIntegers(TABLE_SIZE))
    {
        std::fill_n(m_table, size_t(TABLE_SIZE), 0);
    }

    /// Memory for the colors, their results one after another and as planes, and the lists. The pixels without a color have one more.
    static qint64 getMemorySize(qint64 pixelCount, int sourceCount, int targetCount)
    {
        const qint64 planeCount = sourceCount + 2 * targetCount + 1;
        return (planeCount * (pixelCount + 16) + TABLE_SIZE) * qint64(sizeof(float));
    }

    /// Index of the color for each pixel, filled by the caller
    int* getIndices() const { return m_indices; }

    /// Index of the color, it is not 0
    int getIndex(const float* color)
    {
        quint32 hash = 0;
        for (size_t i = 0; i < m_colorSize; ++i)
        {
            hash = (hash ^ std::bit_cast<quint32>(color[i])) * 0x9E3779B1u;
        }

        // The table remembers the last color of each hash, so most of the repeated colors are found
        int& entry = m_table[hash >> (32 - TABLE_BITS)];
        if (entry == 0 || std::memcmp(m_colors + size_t(entry) * m_colorSize, color, m_colorSize * sizeof(float)) != 0)
        {
            std::copy_n(color, m_colorSize, m_colors + m_colorCount * m_colorSize);
            entry = int(m_colorCount++);
        }
        return entry;
    }

    /// Takes memory for the results: \p size zeros for each color
    float* takeResult(size_t size)
    {
        const size_t count = size_t(getPaddedCount()) * size;
        float* result = m_memory.takeFloats(count);
        std::fill_n(result, count, 0.0f);
        return result;
    }

    /// Calls the function for the colors in blocks: with the index of the first one and with the colors one after another. The color management
    /// would start more threads for more colors, which must not be done in a tile.
    template<typename Function>
    void forEachBlock(const Function& function) const
    {
        for (size_t first = 1; first < m_colorCount; first += BLOCK_SIZE)
        {
            const size_t size = std::min(m_colorCount - first, size_t(BLOCK_SIZE));
            function(first, PDFColorBuffer(m_colors + first * m_colorSize, size * m_colorSize));
        }
    }

    /// Number of the colors with that of the pixels without a color (its index is 0), a multiple of 16
    int getPaddedCount() const { return PDFGraphicsKernelMemory::getRowLength(int(m_colorCount), sizeof(float)); }

private:
    static constexpr int BLOCK_SIZE = 4096;
    static constexpr int TABLE_BITS = 12;
    static constexpr int TABLE_SIZE = 1 << TABLE_BITS;

    PDFGraphicsKernelMemory& m_memory;
    size_t m_colorSize;
    size_t m_colorCount = 1;
    float* m_colors;
    int* m_indices;
    int* m_table;
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterColorConversion
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterColorConversion::PDFRasterColorConversion(PDFColorSpacePointer source, PDFColorSpacePointer target, PDFCMSPointer cms, PDFRasterConversionMode mode) :
    m_source(std::move(source)),
    m_target(std::move(target)),
    m_cms(std::move(cms)),
    m_mode(mode),
    m_sourceCount(int(m_source->getColorComponentCount())),
    m_targetCount(int(m_target->getColorComponentCount())),
    m_isIdentity(m_source->equals(m_target.data()))
{
    if (!m_isIdentity)
    {
        // A color management without profiles does not know a CIE-based space
        std::array<PDFColorComponent, PDFRasterComponents::MAXIMUM_PROCESS> input = { 0.5f, 0.5f, 0.5f, 0.5f };
        std::array<PDFColorComponent, PDFRasterComponents::MAXIMUM_PROCESS> output = { };
        if (!convertColors(m_source.data(), m_target.data(), m_cms.data(), m_mode, PDFColorBuffer(input.data(), size_t(m_sourceCount)), PDFColorBuffer(output.data(), size_t(m_targetCount))))
        {
            m_source = PDFRasterColorSpaceHelper::createDevice(size_t(m_sourceCount));
            m_target = PDFRasterColorSpaceHelper::createDevice(size_t(m_targetCount));
            m_isIdentity = m_source->equals(m_target.data());
        }
    }
}

bool PDFRasterColorConversion::convertColors(const PDFAbstractColorSpace* source, const PDFAbstractColorSpace* target, const PDFCMS* cms, PDFRasterConversionMode mode, PDFColorBuffer input, PDFColorBuffer output)
{
    if (source->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceGray && target->getColorComponentCount() == 4)
    {
        // Only the black ink, a profile would make four inks of it
        for (size_t i = 0; i < input.size(); ++i)
        {
            const PDFDeviceColorConversion::CMYK cmyk = PDFDeviceColorConversion::getCMYKFromGray(input[i]);
            std::copy(cmyk.cbegin(), cmyk.cend(), output.begin() + 4 * i);
        }
        return true;
    }

    return PDFAbstractColorSpace::transform(source, target, cms, mode.intent, input, output, nullptr, mode.blackPointCompensation);
}

qint64 PDFRasterColorConversion::getMemorySize(int count) const
{
    // With the row of the changes
    return PDFRasterColorIndex::getMemorySize(qint64(count) * count, m_sourceCount, m_targetCount) + count * qint64(sizeof(int));
}

void PDFRasterColorConversion::convert(const float* const* colors, const float* alpha, float* const* target, int rowLength, int count, int rowCount, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();

    PDFRasterColorIndex index(memory, size_t(m_sourceCount), size_t(count) * size_t(rowCount));
    int* changes = memory.takeIntegers(size_t(count));
    std::array<float, PDFRasterComponents::MAXIMUM_PROCESS> color = { };
    for (int row = 0; row < rowCount; ++row)
    {
        const qsizetype offset = qsizetype(row) * rowLength;
        findChanges(changes, colors, alpha, offset, count);

        const float* alphaRow = alpha + offset;
        int* indices = index.getIndices() + qsizetype(row) * count;
        int current = 0;
        for (int x = 0; x < count; ++x)
        {
            if (changes[x] != 0)
            {
                current = 0;
                if (alphaRow[x] > 0.0f)
                {
                    // The same as the kernel unpremultiply; the components of a gray and an RGB space are not tints
                    const float divisor = std::max(alphaRow[x], 0.000001f);
                    for (size_t i = 0; i < size_t(m_sourceCount); ++i)
                    {
                        const float tint = colors[i] ? PDFRasterColorSpaceHelper::clamp(colors[i][offset + x] / divisor) : 0.0f;
                        color[i] = m_sourceCount == PDFRasterComponents::MAXIMUM_PROCESS ? tint : 1.0f - tint;
                    }
                    current = index.getIndex(color.data());
                }
            }
            indices[x] = current;
        }
    }

    float* output = index.takeResult(size_t(m_targetCount));
    index.forEachBlock([this, output](size_t first, PDFColorBuffer block)
    {
        const size_t targetCount = size_t(m_targetCount);
        convertColors(m_source.data(), m_target.data(), m_cms.data(), m_mode, block, PDFColorBuffer(output + first * targetCount, block.size() / size_t(m_sourceCount) * targetCount));
    });

    const int colorCount = index.getPaddedCount();
    std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> planes = { };
    for (int i = 0; i < m_targetCount; ++i)
    {
        planes[size_t(i)] = memory.takeFloats(size_t(colorCount));
    }
    kernel.deinterleave(planes.data(), m_targetCount, output, 1.0f, colorCount);
    for (int i = 0; i < m_targetCount; ++i)
    {
        float* tints = output;
        kernel.clamp(tints, planes[size_t(i)], 0.0f, 1.0f, colorCount);
        if (m_targetCount != PDFRasterComponents::MAXIMUM_PROCESS)
        {
            kernel.complement(planes[size_t(i)], tints, colorCount);
            tints = planes[size_t(i)];
        }
        tints[0] = 0.0f;
        for (int row = 0; row < rowCount; ++row)
        {
            kernel.gather(target[i] + qsizetype(row) * rowLength, tints, index.getIndices() + qsizetype(row) * count, count);
        }
    }

    memory.release(mark);
}

void PDFRasterColorConversion::findChanges(int* changes, const float* const* colors, const float* alpha, qsizetype offset, int count) const
{
    std::fill_n(changes, count, 0);
    for (int i = -1; i < m_sourceCount; ++i)
    {
        const float* plane = i < 0 ? alpha : colors[i];
        if (!plane)
        {
            continue;
        }

        const float* row = plane + offset;
        for (int x = 1; x < count; ++x)
        {
            changes[x] |= std::bit_cast<int>(row[x]) ^ std::bit_cast<int>(row[x - 1]);
        }
    }
    changes[0] = 1;
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterGroupColors
// ---------------------------------------------------------------------------------------------------------------------

PDFColorSpacePointer PDFRasterGroupColors::getEffectiveSpace(const PDFColorSpacePointer& space) const
{
    if (PDFRasterColorSpaceHelper::isDevice(space.data()))
    {
        const auto isMeant = [&space](const PDFColorSpacePointer& groupSpace) { return !PDFRasterColorSpaceHelper::isDevice(groupSpace.data()) && groupSpace->getColorComponentCount() == space->getColorComponentCount(); };
        const auto it = std::find_if(spaces.crbegin(), spaces.crend(), isMeant);
        if (it != spaces.crend())
        {
            return *it;
        }
    }
    return space;
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterObjectColorConversion
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterObjectColorConversion::PDFRasterObjectColorConversion(PDFColorSpacePointer space, PDFRasterGroupColorsPointer group, PDFRasterConversionMode mode) :
    m_group(std::move(group)),
    m_mode(mode),
    m_sourceCount(int(space->getColorComponentCount())),
    m_isDirectCmyk(space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceCMYK && m_group->getProcessCount() == PDFRasterComponents::MAXIMUM_PROCESS)
{
    while (space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Indexed)
    {
        m_steps.push_back(space);
        space = PDFRasterColorSpaceHelper::getNextSpace(space.data());
    }

    switch (findColorants(space.data()))
    {
        case Colorants::None:
            break;

        case Colorants::Planes:
            for (int i = 0; i < PDFRasterComponents::MAXIMUM; ++i)
            {
                if (m_components & PDFRasterComponents::getMask(i))
                {
                    m_targets.push_back(i);
                }
            }
            break;

        case Colorants::Alternate:
            setConversion(std::move(space));
            break;
    }
}

PDFRasterObjectColorConversion::Colorants PDFRasterObjectColorConversion::findColorants(const PDFAbstractColorSpace* space)
{
    std::vector<QByteArray> names;
    if (space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Separation)
    {
        const PDFSeparationColorSpace* separationSpace = static_cast<const PDFSeparationColorSpace*>(space);
        if (separationSpace->isAll())
        {
            // The tint of every colorant of the output (8.6.6.4), in an additive space it is the complement
            m_components = m_group->getComponents();
            m_sources.assign(size_t(std::popcount(m_components)), 0);
            return Colorants::Planes;
        }
        names.push_back(separationSpace->getColorName());
    }
    else if (space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceN)
    {
        for (const PDFDeviceNColorSpace::ColorantInfo& colorant : static_cast<const PDFDeviceNColorSpace*>(space)->getColorants())
        {
            names.push_back(colorant.name);
        }
    }
    else
    {
        return Colorants::Alternate;
    }

    // The process colorants are those of a space of the CMYK kind (11.7.2). One missing colorant sends the whole color to the
    // alternate space (8.6.6.5).
    static constexpr std::array<const char*, PDFRasterComponents::MAXIMUM_PROCESS> PROCESS_NAMES = { "Cyan", "Magenta", "Yellow", "Black" };
    const bool isCmyk = m_group->getProcessCount() == PDFRasterComponents::MAXIMUM_PROCESS;
    std::array<int, PDFRasterComponents::MAXIMUM> sources = { };
    Mask components = 0;
    for (size_t i = 0; i < names.size(); ++i)
    {
        if (names[i] == "None")
        {
            continue;
        }

        const auto itProcess = std::find(PROCESS_NAMES.cbegin(), PROCESS_NAMES.cend(), names[i]);
        const auto itInk = std::find(m_group->inks.cbegin(), m_group->inks.cend(), names[i]);
        int plane = 0;
        if (itProcess != PROCESS_NAMES.cend() && isCmyk)
        {
            plane = int(std::distance(PROCESS_NAMES.cbegin(), itProcess));
        }
        else if (itInk != m_group->inks.cend())
        {
            plane = PDFRasterComponents::getInk(int(std::distance(m_group->inks.cbegin(), itInk)));
        }
        else
        {
            return Colorants::Alternate;
        }
        components |= PDFRasterComponents::getMask(plane);
        sources[size_t(plane)] = int(i);
    }

    m_components = components;
    for (size_t i = 0; i < sources.size(); ++i)
    {
        if (components & PDFRasterComponents::getMask(int(i)))
        {
            m_sources.push_back(sources[i]);
        }
    }
    return components != 0 ? Colorants::Planes : Colorants::None;
}

void PDFRasterObjectColorConversion::setConversion(PDFColorSpacePointer space)
{
    // The alternate space of a color is a space in the group too, so a device space can mean the space of the group
    while (PDFRasterColorSpaceHelper::hasNextSpace(space.data()))
    {
        m_steps.push_back(space);
        space = PDFRasterColorSpaceHelper::getNextSpace(space.data());
    }

    const int targetCount = m_group->getProcessCount();
    m_components = PDFRasterComponents::getAll(targetCount, 0);
    m_isComplement = targetCount != PDFRasterComponents::MAXIMUM_PROCESS;
    for (int i = 0; i < targetCount; ++i)
    {
        m_targets.push_back(i);
    }

    m_space = m_group->getEffectiveSpace(space);
    m_target = m_group->getSpace();
    for (size_t i = 0; i < m_space->getColorComponentCount(); ++i)
    {
        const std::pair<PDFColorComponent, PDFColorComponent> range = m_space->getColorComponentRange(i);
        m_ranges.push_back(range);
        m_isUnitRange = m_isUnitRange && range.first == 0.0f && range.second == 1.0f;
    }
    if (m_space->equals(m_target.data()))
    {
        m_sources = m_targets;
        m_isGroupSpace = m_steps.empty();
        return;
    }
    if (m_space->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceGray && targetCount == PDFRasterComponents::MAXIMUM_PROCESS)
    {
        // Only the black ink (10.4.2.3), as in PDFRasterColorConversion::convertColors
        m_sources = { -1, -1, -1, 0 };
        m_isComplement = true;
        return;
    }

    // A color management without profiles does not know a CIE-based space
    std::array<PDFColorComponent, PDFColor::MAXIMUM_SIZE> input;
    input.fill(0.5f);
    std::array<PDFColorComponent, PDFRasterComponents::MAXIMUM_PROCESS> output = { };
    m_isDisplayColor = !PDFRasterColorConversion::convertColors(m_space.data(), m_target.data(), m_group->cms.data(), m_mode, PDFColorBuffer(input.data(), m_space->getColorComponentCount()), PDFColorBuffer(output.data(), size_t(targetCount)));
    if (m_isDisplayColor)
    {
        PDFRasterColorErrorCollector collector;
        PDFColor color;
        for (size_t i = 0; i < m_space->getColorComponentCount(); ++i)
        {
            color.push_back(input[i]);
        }
        m_space->getColor(color, m_group->cms.data(), m_mode.intent, &collector);
        m_errors = collector.getErrors();
    }
}

void PDFRasterObjectColorConversion::limitColors(PDFColorBuffer colors) const
{
    // A range with a wrong order gives its first value, not a number too
    const size_t componentCount = m_ranges.size();
    float* color = colors.begin();
    for (size_t i = 0; i < colors.size(); ++i)
    {
        const auto& [minimum, maximum] = m_ranges[i % componentCount];
        color[i] = color[i] > minimum ? std::max(std::min(color[i], maximum), minimum) : minimum;
    }
}

PDFRasterComponents::Mask PDFRasterObjectColorConversion::getZeroComponents(const PDFColorComponent* color, bool isDefaultCmyk) const
{
    const bool isDirect = m_isDirectCmyk || (isDefaultCmyk && m_isGroupSpace);
    Mask components = 0;
    for (int i = 0; i < PDFRasterComponents::MAXIMUM_PROCESS && isDirect; ++i)
    {
        components |= PDFRasterColorSpaceHelper::clamp(color[i]) == 0.0f ? PDFRasterComponents::getMask(i) : Mask(0);
    }
    return components;
}

PDFRasterObjectColorConversion::Tints PDFRasterObjectColorConversion::getTints(const PDFColorComponent* color) const
{
    Tints result = { };
    if (!isPainted())
    {
        return result;
    }

    std::array<PDFColorComponent, PDFColor::MAXIMUM_SIZE> source = { };
    for (int i = 0; i < m_sourceCount; ++i)
    {
        source[size_t(i)] = std::isfinite(color[i]) ? color[i] : 0.0f;
    }

    Tints values = { };
    convertColors(PDFColorBuffer(source.data(), size_t(m_sourceCount)), values.data());
    for (size_t i = 0; i < m_targets.size(); ++i)
    {
        result[size_t(m_targets[i])] = values[i];
    }
    return result;
}

void PDFRasterObjectColorConversion::convertColors(PDFColorBuffer colors, float* tints) const
{
    const size_t count = colors.size() / size_t(m_sourceCount);
    std::vector<PDFColorComponent> buffer;
    for (const PDFColorSpacePointer& step : m_steps)
    {
        buffer = PDFRasterColorSpaceHelper::convertToNextSpace(step.data(), colors);
        colors = PDFColorBuffer(buffer.data(), buffer.size());
    }

    const size_t targetCount = m_targets.size();
    const size_t componentCount = colors.size() / count;
    if (m_space)
    {
        limitColors(colors);
    }
    if (!m_sources.empty())
    {
        for (size_t i = 0; i < count * targetCount; ++i)
        {
            const int source = m_sources[i % targetCount];
            const float value = source >= 0 ? PDFRasterColorSpaceHelper::clamp(colors.cbegin()[i / targetCount * componentCount + size_t(source)]) : 0.0f;
            tints[i] = m_isComplement && source >= 0 ? 1.0f - value : value;
        }
        return;
    }

    PDFColorBuffer output(tints, count * targetCount);
    if (!m_isDisplayColor)
    {
        PDFRasterColorConversion::convertColors(m_space.data(), m_target.data(), m_group->cms.data(), m_mode, colors, output);
    }
    else
    {
        // Through the RGB color of the normal view (black, if there is none)
        std::vector<PDFColorComponent> rgb;
        rgb.reserve(3 * count);
        PDFRenderErrorReporterDummy reporter;
        for (size_t i = 0; i < count; ++i)
        {
            PDFColor color;
            for (size_t j = 0; j < componentCount; ++j)
            {
                color.push_back(colors.cbegin()[i * componentCount + j]);
            }
            const QColor rgbColor = m_space->getColor(color, m_group->cms.data(), m_mode.intent, &reporter);
            rgb.insert(rgb.end(), { PDFColorComponent(rgbColor.redF()), PDFColorComponent(rgbColor.greenF()), PDFColorComponent(rgbColor.blueF()) });
        }
        const PDFColorSpacePointer source = PDFRasterColorSpaceHelper::createDevice(3);
        const PDFColorSpacePointer target = PDFRasterColorSpaceHelper::createDevice(targetCount);
        PDFRasterColorConversion::convertColors(source.data(), target.data(), m_group->cms.data(), m_mode, PDFColorBuffer(rgb.data(), rgb.size()), output);
    }

    for (float& tint : output)
    {
        const float value = PDFRasterColorSpaceHelper::clamp(tint);
        tint = m_isComplement ? 1.0f - value : value;
    }
}

void PDFRasterObjectColorConversion::convert(const float* colors, float* const* planes, int count, PDFGraphicsKernelMemory& memory) const
{
    if (!isPainted())
    {
        return;
    }

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    if (m_steps.empty() && !m_sources.empty() && m_isUnitRange)
    {
        // Each plane is a component of the color, or its complement
        std::array<float*, PDFColor::MAXIMUM_SIZE> components = { };
        for (int i = 0; i < m_sourceCount; ++i)
        {
            components[size_t(i)] = memory.takeFloats(size_t(count));
        }
        float* clamped = memory.takeFloats(size_t(count));
        kernel.deinterleave(components.data(), m_sourceCount, colors, 1.0f, count);
        for (size_t i = 0; i < m_targets.size(); ++i)
        {
            float* plane = planes[m_targets[i]];
            if (!plane)
            {
                continue;
            }
            if (m_sources[i] < 0)
            {
                kernel.fill(plane, 0.0f, count);
                continue;
            }
            kernel.clamp(m_isComplement ? clamped : plane, components[size_t(m_sources[i])], 0.0f, 1.0f, count);
            if (m_isComplement)
            {
                kernel.complement(plane, clamped, count);
            }
        }
        memory.release(mark);
        return;
    }

    PDFRasterColorIndex index(memory, size_t(m_sourceCount), size_t(count));
    int* indices = index.getIndices();
    for (int i = 0; i < count; ++i)
    {
        const float* color = colors + qsizetype(i) * m_sourceCount;
        const bool isSame = i > 0 && std::memcmp(color, color - m_sourceCount, size_t(m_sourceCount) * sizeof(float)) == 0;
        indices[i] = isSame ? indices[i - 1] : index.getIndex(color);
    }

    const size_t targetCount = m_targets.size();
    float* output = index.takeResult(targetCount);
    index.forEachBlock([this, output, targetCount](size_t first, PDFColorBuffer block) { convertColors(block, output + first * targetCount); });

    const int colorCount = index.getPaddedCount();
    std::array<float*, PDFRasterComponents::MAXIMUM> tints = { };
    for (size_t i = 0; i < targetCount; ++i)
    {
        tints[i] = memory.takeFloats(size_t(colorCount));
    }
    kernel.deinterleave(tints.data(), int(targetCount), output, 1.0f, colorCount);
    for (size_t i = 0; i < targetCount; ++i)
    {
        if (float* plane = planes[m_targets[i]])
        {
            kernel.gather(plane, tints[i], indices, count);
        }
    }
    memory.release(mark);
}

qint64 PDFRasterObjectColorConversion::getMemorySize(int count) const
{
    return PDFRasterColorIndex::getMemorySize(count, m_sourceCount, int(m_targets.size()));
}

}   // namespace pdf
