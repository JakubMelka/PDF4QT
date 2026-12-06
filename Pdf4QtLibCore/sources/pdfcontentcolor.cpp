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

#include "pdfcontentcolor.h"

#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentresources.h"
#include "pdfdocument.h"
#include "pdfexception.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace pdf
{

// The contract is the head of pdfcontentcolor.h.

/// The color management, through which PDFContentColorConverter calls PDFAbstractColorSpace::transform: it gives
/// every call to the color management of the session and remembers, whether its transformColorSpace converted. The
/// old core falls back to formulas of its own, when the color management answers false (pdfcolorspaces.cpp,
/// transformViaDeviceRGBFallback); contract 2 asks for the formulas of ISO 32000-2, 10.4.2 instead, so the converter
/// must know the answer of the color management itself. Lives on the stack of one conversion, thread of the session.
class PDFContentColorProbeCms : public PDFCMS
{
public:
    explicit PDFContentColorProbeCms(const PDFCMS* cms) :
        m_cms(cms)
    {

    }

    /// The color management converted every time it was asked (transform copies the color of two equal spaces
    /// without asking it: that is a conversion too)
    bool isConverted() const { return !m_isRefused; }

    virtual bool isCompatible(const PDFCMSSettings& settings) const override { return m_cms->isCompatible(settings); }
    virtual QColor getPaperColor() const override { return m_cms->getPaperColor(); }
    virtual QString getDeviceProfileName(ColorSpaceType type) const override { return m_cms->getDeviceProfileName(type); }
    virtual QColor getColorFromDeviceGray(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override { return m_cms->getColorFromDeviceGray(color, intent, reporter); }
    virtual QColor getColorFromDeviceRGB(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override { return m_cms->getColorFromDeviceRGB(color, intent, reporter); }
    virtual QColor getColorFromDeviceCMYK(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override { return m_cms->getColorFromDeviceCMYK(color, intent, reporter); }
    virtual QColor getColorFromXYZ(const PDFColor3& whitePoint, const PDFColor3& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override { return m_cms->getColorFromXYZ(whitePoint, color, intent, reporter); }
    virtual QColor getColorFromICC(const PDFColor& color, RenderingIntent renderingIntent, const QByteArray& iccID, const QByteArray& iccData, PDFRenderErrorReporter* reporter) const override
    {
        return m_cms->getColorFromICC(color, renderingIntent, iccID, iccData, reporter);
    }
    virtual bool fillRGBBufferFromDeviceGray(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override
    {
        return m_cms->fillRGBBufferFromDeviceGray(colors, intent, outputBuffer, reporter);
    }
    virtual bool fillRGBBufferFromDeviceRGB(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override
    {
        return m_cms->fillRGBBufferFromDeviceRGB(colors, intent, outputBuffer, reporter);
    }
    virtual bool fillRGBBufferFromDeviceCMYK(const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override
    {
        return m_cms->fillRGBBufferFromDeviceCMYK(colors, intent, outputBuffer, reporter);
    }
    virtual bool fillRGBBufferFromXYZ(const PDFColor3& whitePoint, const std::vector<float>& colors, RenderingIntent intent, unsigned char* outputBuffer, PDFRenderErrorReporter* reporter) const override
    {
        return m_cms->fillRGBBufferFromXYZ(whitePoint, colors, intent, outputBuffer, reporter);
    }
    virtual bool fillRGBBufferFromICC(const std::vector<float>& colors, RenderingIntent renderingIntent, unsigned char* outputBuffer, const QByteArray& iccID, const QByteArray& iccData, PDFRenderErrorReporter* reporter) const override
    {
        return m_cms->fillRGBBufferFromICC(colors, renderingIntent, outputBuffer, iccID, iccData, reporter);
    }
    virtual PDFColorConvertor getColorConvertor() const override { return m_cms->getColorConvertor(); }

    virtual bool transformColorSpace(const ColorSpaceTransformParams& params) const override
    {
        const bool result = m_cms->transformColorSpace(params);
        m_isRefused = m_isRefused || !result;
        m_isAsked = true;
        m_sourceType = params.sourceType;
        m_targetType = params.targetType;
        m_sourceIccData = params.sourceIccData;
        m_targetIccData = params.targetIccData;
        return result;
    }

    /// The color management was asked at all (it is not asked for two equal spaces)
    bool isAsked() const { return m_isAsked; }

    /// The profiles of the last call: what the color management converted between (an Indexed, Separation or DeviceN
    /// source reaches it as its base / alternate space)
    ColorSpaceType getSourceType() const { return m_sourceType; }
    ColorSpaceType getTargetType() const { return m_targetType; }
    const QByteArray& getSourceIccData() const { return m_sourceIccData; }
    const QByteArray& getTargetIccData() const { return m_targetIccData; }

private:
    const PDFCMS* m_cms;
    mutable bool m_isRefused = false;
    mutable bool m_isAsked = false;
    mutable ColorSpaceType m_sourceType = ColorSpaceType::Invalid;
    mutable ColorSpaceType m_targetType = ColorSpaceType::Invalid;
    mutable QByteArray m_sourceIccData;
    mutable QByteArray m_targetIccData;
};

/// The texts, the component tables and the readers of the color spaces
class PDFContentColorHelper
{
public:
    PDFContentColorHelper() = delete;

    using Family = PDFContentColorFamily;
    using OldSpace = PDFAbstractColorSpace::ColorSpace;

    /// The entries of the /ColorSpace resources, which PDFContentColorSpaces::list examines at most (the spaces it
    /// lists are bounded by MAXIMUM_LISTED_SPACES; entries, which are no listed space - Indexed, Pattern, a name, a
    /// space, which cannot be read - are bounded by this number, so the cost of the menu never depends on the number
    /// of the resources a document chooses)
    static constexpr size_t MAXIMUM_EXAMINED_ENTRIES = 4096;

    /// The longest description of an ICC profile, which is read (in characters)
    static constexpr qsizetype MAXIMUM_DESCRIPTION_LENGTH = 256;

    /// The most tags of an ICC profile, which are examined
    static constexpr quint32 MAXIMUM_ICC_TAGS = 1024;

    /// A component of the space: \p minimum ... \p maximum; percent for 0 ... 1
    static PDFContentColorComponentInfo createComponent(const QString& name, PDFReal initial, PDFReal minimum = 0.0, PDFReal maximum = 1.0)
    {
        PDFContentColorComponentInfo info;
        info.name = name;
        info.minimum = minimum;
        info.maximum = maximum;
        info.initial = qBound(minimum, initial, maximum);
        info.isPercent = minimum == 0.0 && maximum == 1.0;
        return info;
    }

    static QString getUnreadableText() { return PDFContentColorSpaces::tr("The color space cannot be read."); }

    static Family getFamily(OldSpace space)
    {
        switch (space)
        {
            case OldSpace::DeviceGray:
                return Family::DeviceGray;
            case OldSpace::DeviceRGB:
                return Family::DeviceRGB;
            case OldSpace::DeviceCMYK:
                return Family::DeviceCMYK;
            case OldSpace::CalGray:
                return Family::CalGray;
            case OldSpace::CalRGB:
                return Family::CalRGB;
            case OldSpace::Lab:
                return Family::Lab;
            case OldSpace::ICCBased:
                return Family::ICCBased;
            case OldSpace::Indexed:
                return Family::Indexed;
            case OldSpace::Separation:
                return Family::Separation;
            case OldSpace::DeviceN:
                return Family::DeviceN;
            case OldSpace::Pattern:
                return Family::Pattern;
            case OldSpace::Invalid:
                break;
        }
        return Family::Unknown;
    }

    static Family getFamily(const PDFAbstractColorSpace* space)
    {
        return space ? getFamily(space->getColorSpace()) : Family::Unknown;
    }

    /// The device family of a name ("DeviceGray", "DeviceRGB", "DeviceCMYK"); Unknown for any other name
    static Family getDeviceFamily(const QByteArray& name)
    {
        if (name == COLOR_SPACE_NAME_DEVICE_GRAY)
        {
            return Family::DeviceGray;
        }
        if (name == COLOR_SPACE_NAME_DEVICE_RGB)
        {
            return Family::DeviceRGB;
        }
        if (name == COLOR_SPACE_NAME_DEVICE_CMYK)
        {
            return Family::DeviceCMYK;
        }
        return Family::Unknown;
    }

    static bool isDeviceFamily(Family family) { return family == Family::DeviceGray || family == Family::DeviceRGB || family == Family::DeviceCMYK; }

    /// The components of a device family (the names of the colorants of the process colors)
    static std::vector<PDFContentColorComponentInfo> getDeviceComponents(Family family)
    {
        return PDFContentColorSpace::createDevice(family).components;
    }

    /// A number of a PDF object (an integer or a real)
    static std::optional<PDFReal> getNumber(const PDFObject& object)
    {
        if (object.isInt())
        {
            return PDFReal(object.getInteger());
        }
        if (object.isReal())
        {
            return object.getReal();
        }
        return std::nullopt;
    }

    /// The numbers of the /Range array of a dictionary, as many as \p count (no value, when the array is not there
    /// or not of numbers)
    static std::optional<std::vector<PDFReal>> getRange(const PDFDocument* document, const PDFDictionary* dictionary, size_t count)
    {
        if (!dictionary || !dictionary->hasKey("Range"))
        {
            return std::nullopt;
        }

        const PDFObject rangeObject = document->getObject(dictionary->get("Range"));
        if (!rangeObject.isArray() || rangeObject.getArray()->getCount() < count)
        {
            return std::nullopt;
        }

        std::vector<PDFReal> result;
        for (size_t i = 0; i < count; ++i)
        {
            const std::optional<PDFReal> number = getNumber(document->getObject(rangeObject.getArray()->getItem(i)));
            if (!number || !std::isfinite(*number))
            {
                return std::nullopt;
            }
            result.push_back(*number);
        }
        return result;
    }

    /// The dictionary of the second item of a color space array ([/Lab << ... >>], [/ICCBased stream])
    static const PDFDictionary* getParameters(const PDFDocument* document, const PDFObject& colorSpaceObject, PDFObject* holder)
    {
        if (!colorSpaceObject.isArray() || colorSpaceObject.getArray()->getCount() < 2)
        {
            return nullptr;
        }

        *holder = document->getObject(colorSpaceObject.getArray()->getItem(1));
        if (holder->isDictionary())
        {
            return holder->getDictionary();
        }
        if (holder->isStream())
        {
            return holder->getStream()->getDictionary();
        }
        return nullptr;
    }

    static quint32 readBigEndian32(const QByteArray& data, qsizetype offset)
    {
        return (quint32(uchar(data[offset])) << 24) | (quint32(uchar(data[offset + 1])) << 16) | (quint32(uchar(data[offset + 2])) << 8) | quint32(uchar(data[offset + 3]));
    }

    /// The description of an ICC profile (ICC.1, the tag 'desc': the type 'desc' of version 2, the ASCII text, or
    /// 'mluc' of version 4, the first record); empty, when the profile has none. Every offset is checked against the
    /// data, the tags are bounded by MAXIMUM_ICC_TAGS, the text by MAXIMUM_DESCRIPTION_LENGTH.
    static QString getIccDescription(const QByteArray& data)
    {
        // The header has 128 bytes, the tag count 4 bytes, each tag entry 12 bytes (signature, offset, size)
        constexpr qsizetype HEADER_SIZE = 128;
        if (data.size() < HEADER_SIZE + 4)
        {
            return QString();
        }

        const quint32 tagCount = qMin(readBigEndian32(data, HEADER_SIZE), MAXIMUM_ICC_TAGS);
        for (quint32 i = 0; i < tagCount; ++i)
        {
            const qsizetype entry = HEADER_SIZE + 4 + qsizetype(i) * 12;
            if (entry + 12 > data.size())
            {
                break;
            }

            if (data.mid(entry, 4) != QByteArray("desc"))
            {
                continue;
            }

            const qsizetype offset = qsizetype(readBigEndian32(data, entry + 4));
            const qsizetype size = qsizetype(readBigEndian32(data, entry + 8));
            if (offset < 0 || size < 12 || offset > data.size() || size > data.size() - offset)
            {
                return QString();
            }

            const QByteArray type = data.mid(offset, 4);
            if (type == QByteArray("desc"))
            {
                // textDescriptionType: 'desc', 4 reserved bytes, the ASCII count (with its terminating zero), the text
                const qsizetype count = qMin(qsizetype(readBigEndian32(data, offset + 8)), qMin(size - 12, MAXIMUM_DESCRIPTION_LENGTH));
                QByteArray text = data.mid(offset + 12, count);
                const qsizetype zero = text.indexOf('\0');
                if (zero >= 0)
                {
                    text.truncate(zero);
                }
                return QString::fromLatin1(text).trimmed();
            }

            if (type == QByteArray("mluc") && size >= 28)
            {
                // multiLocalizedUnicodeType: 'mluc', 4 reserved bytes, the record count, the record size (12), the
                // records (language, country, length, offset from the beginning of the tag), the UTF-16BE texts
                const quint32 recordCount = readBigEndian32(data, offset + 8);
                if (recordCount == 0)
                {
                    return QString();
                }

                const qsizetype length = qsizetype(readBigEndian32(data, offset + 20));
                const qsizetype textOffset = qsizetype(readBigEndian32(data, offset + 24));
                if (length < 0 || textOffset < 0 || textOffset > size || length > size - textOffset)
                {
                    return QString();
                }

                QString text;
                const qsizetype characters = qMin(length / 2, MAXIMUM_DESCRIPTION_LENGTH);
                for (qsizetype c = 0; c < characters; ++c)
                {
                    const qsizetype position = offset + textOffset + 2 * c;
                    const char16_t character = char16_t((uchar(data[position]) << 8) | uchar(data[position + 1]));
                    if (character == 0)
                    {
                        break;
                    }
                    text.append(QChar(character));
                }
                return text.trimmed();
            }

            return QString();
        }

        return QString();
    }

    /// The component names of a space with the colorants of a device family (an ICC profile, whose alternate space is
    /// a device space): the names of that family; else "1", "2", ...
    static std::vector<QString> getComponentNames(Family baseFamily, size_t count)
    {
        std::vector<QString> names;
        const std::vector<PDFContentColorComponentInfo> device = isDeviceFamily(baseFamily) ? getDeviceComponents(baseFamily) : std::vector<PDFContentColorComponentInfo>();
        for (size_t i = 0; i < count; ++i)
        {
            names.push_back(device.size() == count ? device[i].name : QString::number(i + 1));
        }
        return names;
    }

    /// Fills the description of a space of the document from the space of the old core
    /// \param document The document
    /// \param colorSpaceObject The object of the space, as the resources have it, dereferenced
    /// \param oldSpace The space of the old core
    static bool describe(const PDFDocument* document, const PDFObject& colorSpaceObject, const PDFAbstractColorSpace* oldSpace, PDFContentColorSpace* space)
    {
        space->family = getFamily(oldSpace);
        space->baseFamily = space->family;
        space->components.clear();

        PDFObject parametersHolder;
        const PDFDictionary* parameters = getParameters(document, colorSpaceObject, &parametersHolder);

        switch (space->family)
        {
            case Family::DeviceGray:
            case Family::DeviceRGB:
            case Family::DeviceCMYK:
                // A device space written as an array ([/DeviceRGB]): the space of the object, by its object
                space->components = getDeviceComponents(space->family);
                space->label = PDFContentColorSpaces::getFamilyName(space->family);
                break;

            case Family::CalGray:
                space->components = { createComponent(PDFContentColorSpaces::tr("Gray"), 0.0) };
                space->label = PDFContentColorSpaces::getFamilyName(space->family);
                break;

            case Family::CalRGB:
                space->components = { createComponent(PDFContentColorSpaces::tr("Red"), 0.0),
                                      createComponent(PDFContentColorSpaces::tr("Green"), 0.0),
                                      createComponent(PDFContentColorSpaces::tr("Blue"), 0.0) };
                space->label = PDFContentColorSpaces::getFamilyName(space->family);
                break;

            case Family::Lab:
            {
                // ISO 32000-2, 8.6.5.4: L* 0 ... 100; a*, b* by /Range [amin amax bmin bmax], default -100 ... 100
                const std::vector<PDFReal> range = getRange(document, parameters, 4).value_or(std::vector<PDFReal>{ -100.0, 100.0, -100.0, 100.0 });
                if (range[0] > range[1] || range[2] > range[3])
                {
                    return false;
                }
                space->components = { createComponent(PDFContentColorSpaces::tr("L*"), 0.0, 0.0, 100.0),
                                      createComponent(PDFContentColorSpaces::tr("a*"), 0.0, range[0], range[1]),
                                      createComponent(PDFContentColorSpaces::tr("b*"), 0.0, range[2], range[3]) };
                for (PDFContentColorComponentInfo& info : space->components)
                {
                    info.isPercent = false;
                }
                space->label = PDFContentColorSpaces::getFamilyName(space->family);
                break;
            }

            case Family::ICCBased:
            {
                // ISO 32000-2, 8.6.5.5: /N components, each by /Range (default 0 ... 1); the alternate space, else by /N
                const PDFICCBasedColorSpace* icc = dynamic_cast<const PDFICCBasedColorSpace*>(oldSpace);
                if (!icc)
                {
                    return false;
                }

                const size_t count = icc->getColorComponentCount();
                space->baseFamily = getFamily(icc->getAlternateColorSpace());
                std::vector<PDFReal> range;
                const std::optional<std::vector<PDFReal>> readRange = getRange(document, parameters, 2 * count);
                for (size_t i = 0; i < count; ++i)
                {
                    range.push_back(readRange ? (*readRange)[2 * i] : 0.0);
                    range.push_back(readRange ? (*readRange)[2 * i + 1] : 1.0);
                }

                const std::vector<QString> names = getComponentNames(space->baseFamily, count);
                for (size_t i = 0; i < count; ++i)
                {
                    if (range[2 * i] > range[2 * i + 1])
                    {
                        return false;
                    }
                    space->components.push_back(createComponent(names[i], 0.0, range[2 * i], range[2 * i + 1]));
                }

                // The data color space of the profile: the bytes 16 - 19 of its header (isBlendSpace)
                const QByteArray& profileData = icc->getIccProfileData();
                space->profileSpace = profileData.size() >= 20 ? profileData.mid(16, 4) : QByteArray();

                space->label = getIccDescription(profileData);
                if (space->label.isEmpty())
                {
                    space->label = PDFContentColorSpaces::tr("ICC profile (%Ln component(s))", nullptr, int(count));
                }
                break;
            }

            case Family::Indexed:
            {
                // ISO 32000-2, 8.6.6.3: one integer component 0 ... hival
                const PDFIndexedColorSpace* indexed = dynamic_cast<const PDFIndexedColorSpace*>(oldSpace);
                if (!indexed)
                {
                    return false;
                }

                space->maximumIndex = indexed->getMaxValue();
                space->baseFamily = getFamily(indexed->getBaseColorSpace().data());
                PDFContentColorComponentInfo info = createComponent(PDFContentColorSpaces::tr("Index"), 0.0, 0.0, PDFReal(space->maximumIndex));
                info.isPercent = false;
                info.isInteger = true;
                space->components = { info };
                space->label = PDFContentColorSpaces::tr("Indexed (%Ln color(s))", nullptr, int(space->maximumIndex + 1));
                break;
            }

            case Family::Separation:
            {
                // ISO 32000-2, 8.6.6.4: one tint 0 ... 1, the initial tint 1.0
                const PDFSeparationColorSpace* separation = dynamic_cast<const PDFSeparationColorSpace*>(oldSpace);
                if (!separation)
                {
                    return false;
                }

                space->colorant = separation->getColorName();
                space->baseFamily = getFamily(separation->getAlternateColorSpace().data());
                space->isNone = separation->isNone();
                space->isAll = separation->isAll();
                space->components = { createComponent(PDFContentColorSpaces::tr("Tint"), 1.0) };
                space->label = QString::fromUtf8(space->colorant);
                break;
            }

            case Family::DeviceN:
            {
                // ISO 32000-2, 8.6.6.5: one tint per colorant, 0 ... 1, the initial tints 1.0
                const PDFDeviceNColorSpace* deviceN = dynamic_cast<const PDFDeviceNColorSpace*>(oldSpace);
                if (!deviceN || deviceN->getColorants().size() > PDFContentColorSpace::MAXIMUM_COMPONENTS || deviceN->getColorants().empty())
                {
                    return false;
                }

                space->baseFamily = getFamily(deviceN->getAlternateColorSpace().data());
                space->isNone = deviceN->isNone();
                QStringList names;
                for (const PDFDeviceNColorSpace::ColorantInfo& colorant : deviceN->getColorants())
                {
                    names << QString::fromUtf8(colorant.name);
                    space->components.push_back(createComponent(names.back(), 1.0));
                }
                space->label = names.join(QStringLiteral(", "));
                break;
            }

            case Family::Pattern:
            case Family::Unknown:
                return false;
        }

        return true;
    }

    /// The space of the old core of a color space of the editor (a device space by its family); nullptr, when it cannot
    /// be read
    static PDFColorSpacePointer createOldSpace(const PDFContentEditSession* session, const PDFContentColorSpace& space)
    {
        try
        {
            switch (space.isDevice() ? space.family : Family::Unknown)
            {
                case Family::DeviceGray:
                    return PDFColorSpacePointer(new PDFDeviceGrayColorSpace());
                case Family::DeviceRGB:
                    return PDFColorSpacePointer(new PDFDeviceRGBColorSpace());
                case Family::DeviceCMYK:
                    return PDFColorSpacePointer(new PDFDeviceCMYKColorSpace());
                default:
                    break;
            }

            if (!session || !session->getDocument() || space.object.isNull())
            {
                return PDFColorSpacePointer();
            }

            // No /ColorSpace dictionary: a device name inside of the space is the device space itself, the default
            // spaces are not applied (NOTES.txt)
            const PDFObject object = session->getObject(space.object);
            return PDFAbstractColorSpace::createColorSpace(nullptr, session->getDocument(), nullptr, object);
        }
        catch (const PDFException&)
        {
            return PDFColorSpacePointer();
        }
        catch (const PDFRendererException&)
        {
            return PDFColorSpacePointer();
        }
    }

    /// A component rounded to CONVERTED_DECIMALS decimals, half away from zero
    static PDFReal round(PDFReal value)
    {
        constexpr PDFReal scale = 10000.0;
        static_assert(PDFContentColorConverter::CONVERTED_DECIMALS == 4, "The scale is 10^CONVERTED_DECIMALS");
        return std::round(value * scale) / scale;
    }

    /// The device color by the formulas of ISO 32000-2, 10.4.2 (BG(k) = UCR(k) = k) from a device color
    static std::optional<std::vector<PDFReal>> convertDevice(Family source, const std::vector<PDFReal>& input, Family target)
    {
        // First to a gray or an RGB, which is exact for gray and RGB sources; CMYK goes its own ways (10.4.2.2, 10.4.2.4)
        auto clamp = [](PDFReal value) { return qBound(0.0, value, 1.0); };

        if (source == target)
        {
            return input;
        }

        switch (source)
        {
            case Family::DeviceGray:
            {
                const PDFReal gray = clamp(input[0]);
                if (target == Family::DeviceRGB)
                {
                    return std::vector<PDFReal>{ gray, gray, gray };
                }
                return std::vector<PDFReal>{ 0.0, 0.0, 0.0, 1.0 - gray };
            }

            case Family::DeviceRGB:
            {
                const PDFReal r = clamp(input[0]);
                const PDFReal g = clamp(input[1]);
                const PDFReal b = clamp(input[2]);
                if (target == Family::DeviceGray)
                {
                    return std::vector<PDFReal>{ 0.3 * r + 0.59 * g + 0.11 * b };
                }

                const PDFReal c = 1.0 - r;
                const PDFReal m = 1.0 - g;
                const PDFReal y = 1.0 - b;
                const PDFReal k = std::min({ c, m, y });
                return std::vector<PDFReal>{ c - k, m - k, y - k, k };
            }

            case Family::DeviceCMYK:
            {
                const PDFReal c = clamp(input[0]);
                const PDFReal m = clamp(input[1]);
                const PDFReal y = clamp(input[2]);
                const PDFReal k = clamp(input[3]);
                if (target == Family::DeviceGray)
                {
                    return std::vector<PDFReal>{ 1.0 - std::min(1.0, 0.3 * c + 0.59 * m + 0.11 * y + k) };
                }
                return std::vector<PDFReal>{ 1.0 - std::min(1.0, c + k), 1.0 - std::min(1.0, m + k), 1.0 - std::min(1.0, y + k) };
            }

            default:
                break;
        }

        return std::nullopt;
    }

    /// The profile of one side of a call of the color management (PDFContentColorProfile: a device profile by the name
    /// the color management gives it - PDFCMS::getDeviceProfileName, empty for none -, an ICC profile of the document
    /// by its description)
    static PDFContentColorProfile getProfile(const PDFCMS* cms, PDFCMS::ColorSpaceType type, const QByteArray& iccData)
    {
        PDFContentColorProfile profile;
        switch (type)
        {
            case PDFCMS::ColorSpaceType::DeviceGray:
                profile.kind = PDFContentColorProfile::Kind::DeviceGray;
                profile.name = cms->getDeviceProfileName(type);
                break;
            case PDFCMS::ColorSpaceType::DeviceRGB:
                profile.kind = PDFContentColorProfile::Kind::DeviceRGB;
                profile.name = cms->getDeviceProfileName(type);
                break;
            case PDFCMS::ColorSpaceType::DeviceCMYK:
                profile.kind = PDFContentColorProfile::Kind::DeviceCMYK;
                profile.name = cms->getDeviceProfileName(type);
                break;
            case PDFCMS::ColorSpaceType::XYZ:
                profile.kind = PDFContentColorProfile::Kind::Xyz;
                break;
            case PDFCMS::ColorSpaceType::ICC:
                profile.kind = PDFContentColorProfile::Kind::Icc;
                profile.name = getIccDescription(iccData);
                break;
            case PDFCMS::ColorSpaceType::Invalid:
                break;
        }
        return profile;
    }

    /// The input of PDFAbstractColorSpace::transform: the components of the content, a Lab color normalized to 0 ... 1
    /// (the convention of transform and of getColor with isRange01, pdfcolorspaces.cpp)
    static std::vector<PDFColorComponent> getTransformInput(const PDFContentColor& color)
    {
        std::vector<PDFColorComponent> input;
        for (size_t i = 0; i < color.components.size(); ++i)
        {
            PDFReal value = color.components[i];
            if (color.space.family == Family::Lab && i < color.space.components.size())
            {
                const PDFContentColorComponentInfo& info = color.space.components[i];
                value = info.maximum > info.minimum ? (value - info.minimum) / (info.maximum - info.minimum) : 0.0;
            }
            input.push_back(PDFColorComponent(value));
        }
        return input;
    }
};

bool PDFContentColorSpace::isBlendSpace() const
{
    switch (family)
    {
        case PDFContentColorFamily::DeviceGray:
        case PDFContentColorFamily::DeviceRGB:
        case PDFContentColorFamily::DeviceCMYK:
        case PDFContentColorFamily::CalGray:
        case PDFContentColorFamily::CalRGB:
            return true;

        case PDFContentColorFamily::ICCBased:
            // ISO 32000-2, 11.3.4, 11.6.6: no lightness-chromaticity ICCBased space - only a profile of gray, RGB or
            // CMYK data (the signature of the data color space the resolver read from the header of the profile)
            return profileSpace == "GRAY" || profileSpace == "RGB " || profileSpace == "CMYK";

        default:
            break;
    }

    return false;
}

bool PDFContentColorSpace::isEqual(const PDFContentColorSpace& other) const
{
    if (isDevice() || other.isDevice())
    {
        return deviceSpace == other.deviceSpace;
    }

    return !object.isNull() && object == other.object;
}

PDFContentColorSpace PDFContentColorSpace::createDevice(PDFContentColorFamily family)
{
    PDFContentColorSpace space;

    switch (family)
    {
        case PDFContentColorFamily::DeviceGray:
            space.deviceSpace = COLOR_SPACE_NAME_DEVICE_GRAY;
            space.components = { PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Gray"), 0.0) };
            break;

        case PDFContentColorFamily::DeviceRGB:
            space.deviceSpace = COLOR_SPACE_NAME_DEVICE_RGB;
            space.components = { PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Red"), 0.0),
                                 PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Green"), 0.0),
                                 PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Blue"), 0.0) };
            break;

        case PDFContentColorFamily::DeviceCMYK:
            space.deviceSpace = COLOR_SPACE_NAME_DEVICE_CMYK;
            space.components = { PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Cyan"), 0.0),
                                 PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Magenta"), 0.0),
                                 PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Yellow"), 0.0),
                                 PDFContentColorHelper::createComponent(PDFContentColorSpaces::tr("Black"), 1.0) };
            break;

        default:
            return space;
    }

    space.family = family;
    space.baseFamily = family;
    space.label = QString::fromLatin1(space.deviceSpace);
    return space;
}

PDFContentColorValue PDFContentColor::toValue() const
{
    PDFContentColorValue value;
    value.deviceSpace = space.deviceSpace;
    value.colorSpaceObject = space.isDevice() ? PDFObject() : space.object;
    value.components = components;
    return value;
}

PDFContentColor PDFContentColor::createInitial(const PDFContentColorSpace& space)
{
    PDFContentColor color;
    color.space = space;
    color.components.reserve(space.components.size());
    for (const PDFContentColorComponentInfo& info : space.components)
    {
        color.components.push_back(info.initial);
    }
    return color;
}

std::optional<PDFContentColorSpace> PDFContentColorSpaces::resolve(const PDFContentEditSession* session, const PDFObject& colorSpaceObject, QString* errorText)
{
    using Helper = PDFContentColorHelper;
    using Family = PDFContentColorFamily;

    auto refuse = [errorText]() -> std::optional<PDFContentColorSpace>
    {
        if (errorText)
        {
            *errorText = Helper::getUnreadableText();
        }
        return std::nullopt;
    };

    // A name: a device space, or the Pattern space without a base (8.6.6.2); no other name is a space
    PDFObject object = colorSpaceObject;
    if (object.isReference())
    {
        object = session ? session->getObject(object) : PDFObject();
    }

    if (object.isName())
    {
        const Family family = Helper::getDeviceFamily(object.getString());
        if (family != Family::Unknown)
        {
            return PDFContentColorSpace::createDevice(family);
        }
        if (object.getString() == COLOR_SPACE_NAME_PATTERN)
        {
            PDFContentColorSpace space;
            space.family = Family::Pattern;
            space.object = colorSpaceObject;
            space.label = getFamilyName(Family::Pattern);
            return space;
        }
        return refuse();
    }

    if (!session || !session->getDocument() || !object.isArray() || object.getArray()->getCount() == 0)
    {
        return refuse();
    }

    const PDFDocument* document = session->getDocument();
    const PDFObject first = document->getObject(object.getArray()->getItem(0));
    if (first.isName() && first.getString() == COLOR_SPACE_NAME_PATTERN)
    {
        // [/Pattern base]: the components of an uncolored pattern are those of the base (8.7.3.3); the base is no
        // pattern (a second level is refused by resolve itself)
        PDFContentColorSpace space;
        space.family = Family::Pattern;
        space.object = colorSpaceObject;
        space.label = getFamilyName(Family::Pattern);
        if (object.getArray()->getCount() >= 2)
        {
            const PDFObject baseObject = object.getArray()->getItem(1);
            const PDFObject base = document->getObject(baseObject);
            if (base.isArray() && base.getArray()->getCount() > 0 && document->getObject(base.getArray()->getItem(0)).isName() &&
                document->getObject(base.getArray()->getItem(0)).getString() == COLOR_SPACE_NAME_PATTERN)
            {
                return refuse();
            }

            std::optional<PDFContentColorSpace> baseSpace = (base.isName() && base.getString() == COLOR_SPACE_NAME_PATTERN) ? std::nullopt : resolve(session, baseObject, errorText);
            if (!baseSpace || baseSpace->family == Family::Pattern)
            {
                return refuse();
            }
            space.baseFamily = baseSpace->family;
            space.components = baseSpace->components;
        }
        return space;
    }

    PDFColorSpacePointer oldSpace;
    try
    {
        // No /ColorSpace dictionary is given: a device name inside of the space is the device space itself (the
        // default spaces are kept and never applied, NOTES.txt); the depth is COLOR_SPACE_MAX_LEVEL_OF_RECURSION
        oldSpace = PDFAbstractColorSpace::createColorSpace(nullptr, document, nullptr, object);
    }
    catch (const PDFException&)
    {
        return refuse();
    }
    catch (const PDFRendererException&)
    {
        return refuse();
    }

    PDFContentColorSpace space;
    space.object = colorSpaceObject;
    if (!oldSpace || !Helper::describe(document, object, oldSpace.data(), &space) || space.components.empty() ||
        space.components.size() > PDFContentColorSpace::MAXIMUM_COMPONENTS)
    {
        return refuse();
    }
    return space;
}

std::optional<PDFContentColorSpace> PDFContentColorSpaces::resolveResource(const PDFContentEditSession* session, const PDFContentContainerKey& container, const QByteArray& resourceName, QString* errorText)
{
    const PDFContentContainerPointer containerPointer = session ? session->getContainer(container) : PDFContentContainerPointer();
    const PDFObject object = containerPointer ? containerPointer->getResources().getObject(PDFContentResourceCategory::ColorSpace, resourceName) : PDFObject();
    if (object.isNull())
    {
        const PDFContentColorFamily family = PDFContentColorHelper::getDeviceFamily(resourceName);
        if (family != PDFContentColorFamily::Unknown)
        {
            return PDFContentColorSpace::createDevice(family);
        }

        if (errorText)
        {
            *errorText = PDFContentColorHelper::getUnreadableText();
        }
        return std::nullopt;
    }

    return resolve(session, object, errorText);
}

PDFContentColorSpaceList PDFContentColorSpaces::list(const PDFContentEditSession* session)
{
    using Family = PDFContentColorFamily;
    using Helper = PDFContentColorHelper;

    PDFContentColorSpaceList result;
    result.device = { PDFContentColorSpace::createDevice(Family::DeviceGray),
                      PDFContentColorSpace::createDevice(Family::DeviceRGB),
                      PDFContentColorSpace::createDevice(Family::DeviceCMYK) };

    if (!session)
    {
        return result;
    }

    // The /ColorSpace entries of the loaded containers in the order of their keys: each object once (a reference is
    // resolved once, a direct object is compared by value with the listed ones)
    std::set<PDFObjectReference> examinedReferences;
    std::vector<PDFContentColorSpace> listed;
    size_t examined = 0;

    for (const PDFContentContainerKey& key : session->getContainerKeys())
    {
        const PDFContentContainerPointer container = session->getContainer(key);
        if (!container || result.isTruncated)
        {
            continue;
        }

        for (const PDFContentResources::Entry& entry : container->getResources().getEntries(PDFContentResourceCategory::ColorSpace))
        {
            if (entry.object.isReference() && !examinedReferences.insert(entry.object.getReference()).second)
            {
                continue;
            }

            if (!entry.object.isReference() &&
                std::any_of(listed.cbegin(), listed.cend(), [&entry](const PDFContentColorSpace& space) { return space.object == entry.object; }))
            {
                continue;
            }

            if (examined >= Helper::MAXIMUM_EXAMINED_ENTRIES)
            {
                result.isTruncated = true;
                break;
            }
            ++examined;

            const std::optional<PDFContentColorSpace> space = resolve(session, entry.object, nullptr);
            if (!space || space->isDevice())
            {
                continue;
            }

            const bool isProfile = space->family == Family::CalGray || space->family == Family::CalRGB || space->family == Family::Lab || space->family == Family::ICCBased;
            const bool isSpot = (space->family == Family::Separation && !space->isNone) || (space->family == Family::DeviceN && !space->isNone);
            if (!isProfile && !isSpot)
            {
                // Indexed, Pattern, a device space written as an array, a Separation of /None
                continue;
            }

            if (listed.size() >= MAXIMUM_LISTED_SPACES)
            {
                result.isTruncated = true;
                break;
            }
            listed.push_back(*space);
        }
    }

    // The order of a group: the label by its code points, the family, the reference, a direct object last
    auto isBefore = [](const PDFContentColorSpace& left, const PDFContentColorSpace& right)
    {
        const int labelOrder = QString::compare(left.label, right.label, Qt::CaseSensitive);
        if (labelOrder != 0)
        {
            return labelOrder < 0;
        }
        if (left.family != right.family)
        {
            return left.family < right.family;
        }
        if (left.object.isReference() != right.object.isReference())
        {
            return left.object.isReference();
        }
        if (left.object.isReference())
        {
            return left.object.getReference() < right.object.getReference();
        }
        return false;
    };

    for (const PDFContentColorSpace& space : listed)
    {
        const bool isSpot = space.family == Family::Separation || space.family == Family::DeviceN;
        (isSpot ? result.spots : result.profiles).push_back(space);
    }
    std::stable_sort(result.profiles.begin(), result.profiles.end(), isBefore);
    std::stable_sort(result.spots.begin(), result.spots.end(), isBefore);
    return result;
}

std::optional<PDFContentColor> PDFContentColorSpaces::fromValue(const PDFContentEditSession* session, const PDFContentColorValue& value, QString* errorText)
{
    std::optional<PDFContentColorSpace> space;
    if (!value.deviceSpace.isEmpty())
    {
        const PDFContentColorFamily family = PDFContentColorHelper::getDeviceFamily(value.deviceSpace);
        if (family != PDFContentColorFamily::Unknown)
        {
            space = PDFContentColorSpace::createDevice(family);
        }
        else if (errorText)
        {
            *errorText = PDFContentColorHelper::getUnreadableText();
        }
    }
    else if (value.isPattern() && value.colorSpaceObject.isNull())
    {
        // A colored pattern: the Pattern space without a base
        PDFContentColorSpace pattern;
        pattern.family = PDFContentColorFamily::Pattern;
        pattern.object = PDFObject::createName(COLOR_SPACE_NAME_PATTERN);
        pattern.label = getFamilyName(PDFContentColorFamily::Pattern);
        space = pattern;
    }
    else
    {
        space = resolve(session, value.colorSpaceObject, errorText);
    }

    if (!space)
    {
        return std::nullopt;
    }

    if (value.isPattern() && space->family != PDFContentColorFamily::Pattern)
    {
        // A pattern in a space, which is no Pattern space, is no color the content can set (8.6.8)
        if (errorText)
        {
            *errorText = PDFContentColorHelper::getUnreadableText();
        }
        return std::nullopt;
    }

    PDFContentColor color;
    color.space = std::move(*space);
    color.components = value.components;
    return color;
}

bool PDFContentColorSpaces::check(PDFContentColor* color, QString* errorText)
{
    auto refuse = [errorText](QString text)
    {
        if (errorText)
        {
            *errorText = std::move(text);
        }
        return false;
    };

    if (color->space.family == PDFContentColorFamily::Pattern)
    {
        return refuse(tr("A pattern is not a color of this command."));
    }

    if (!color->space.isValid() || color->space.components.empty())
    {
        return refuse(PDFContentColorHelper::getUnreadableText());
    }

    if (color->components.size() != color->space.components.size())
    {
        const QString spaceName = !color->space.label.isEmpty() ? color->space.label : getFamilyName(color->space.family);
        // The counts differ, so at most one of them is 1 (the English text is what the user sees until translations exist)
        const int expected = int(color->space.components.size());
        const int given = int(color->components.size());
        if (expected == 1)
        {
            return refuse(tr("A color of the space %1 has 1 component, %Ln were given.", "", given).arg(spaceName));
        }
        if (given == 1)
        {
            return refuse(tr("A color of the space %1 has %Ln components, 1 was given.", "", expected).arg(spaceName));
        }
        return refuse(tr("A color of the space %1 has %2 components, %3 were given.").arg(spaceName).arg(expected).arg(given));
    }

    for (const PDFReal component : color->components)
    {
        if (!std::isfinite(component))
        {
            return refuse(tr("A color component is not a number."));
        }
    }

    // ISO 32000-2, 8.6.4 - 8.6.6: a component out of its range is taken as the nearest value of the range; the index
    // of Indexed is rounded to the nearest integer first (8.6.6.3)
    for (size_t i = 0; i < color->components.size(); ++i)
    {
        const PDFContentColorComponentInfo& info = color->space.components[i];
        PDFReal value = color->components[i];
        if (info.isInteger)
        {
            value = std::round(value);
        }
        color->components[i] = qBound(info.minimum, value, info.maximum);
    }
    return true;
}

PDFColorSpacePointer PDFContentColorSpaces::createProcessorSpace(const PDFContentEditSession* session, const PDFContentColorSpace& space)
{
    if (!space.isValid() || space.family == PDFContentColorFamily::Pattern)
    {
        return PDFColorSpacePointer();
    }
    return PDFContentColorHelper::createOldSpace(session, space);
}

QColor PDFContentColorSpaces::getDisplayColor(const PDFContentEditSession* session, const PDFContentColor& color, RenderingIntent intent)
{
    if (!color.isValid() || color.space.family == PDFContentColorFamily::Pattern)
    {
        return QColor();
    }

    const PDFColorSpacePointer oldSpace = PDFContentColorHelper::createOldSpace(session, color.space);
    if (!oldSpace || oldSpace->getColorComponentCount() != color.components.size())
    {
        return QColor();
    }

    PDFColor input;
    for (const PDFReal component : color.components)
    {
        input.push_back(PDFColorComponent(component));
    }

    PDFCMSGeneric genericCms;
    const PDFCMS* cms = (session && session->getCms()) ? session->getCms().data() : &genericCms;
    PDFRenderErrorReporterDummy reporter;
    try
    {
        // The components as the content has them: Lab in its own ranges
        return oldSpace->getColor(input, cms, intent, &reporter, false);
    }
    catch (const PDFException&)
    {
        return QColor();
    }
    catch (const PDFRendererException&)
    {
        return QColor();
    }
}

QString PDFContentColorSpaces::getFamilyName(PDFContentColorFamily family)
{
    switch (family)
    {
        case PDFContentColorFamily::DeviceGray:
            return QStringLiteral("DeviceGray");
        case PDFContentColorFamily::DeviceRGB:
            return QStringLiteral("DeviceRGB");
        case PDFContentColorFamily::DeviceCMYK:
            return QStringLiteral("DeviceCMYK");
        case PDFContentColorFamily::CalGray:
            return QStringLiteral("CalGray");
        case PDFContentColorFamily::CalRGB:
            return QStringLiteral("CalRGB");
        case PDFContentColorFamily::Lab:
            return QStringLiteral("Lab");
        case PDFContentColorFamily::ICCBased:
            return tr("ICC profile");
        case PDFContentColorFamily::Indexed:
            return tr("Indexed");
        case PDFContentColorFamily::Separation:
            return tr("Spot color");
        case PDFContentColorFamily::DeviceN:
            return tr("Spot colors");
        case PDFContentColorFamily::Pattern:
            return tr("Pattern");
        case PDFContentColorFamily::Unknown:
            break;
    }
    return tr("Unknown");
}

std::optional<std::vector<PDFReal>> PDFContentColorSpaces::getAlternateComponents(const PDFContentEditSession* session, const PDFContentColor& color)
{
    const PDFContentColorFamily family = color.space.family;
    if ((family != PDFContentColorFamily::Separation && family != PDFContentColorFamily::DeviceN && family != PDFContentColorFamily::Indexed) || !color.isValid())
    {
        return std::nullopt;
    }

    const PDFColorSpacePointer oldSpace = PDFContentColorHelper::createOldSpace(session, color.space);
    if (!oldSpace || oldSpace->getColorComponentCount() != color.components.size())
    {
        return std::nullopt;
    }

    std::vector<PDFColorComponent> input;
    for (const PDFReal component : color.components)
    {
        input.push_back(PDFColorComponent(component));
    }

    try
    {
        std::vector<PDFColorComponent> output;
        const PDFColorBuffer buffer(input.data(), input.size());
        if (const PDFSeparationColorSpace* separation = dynamic_cast<const PDFSeparationColorSpace*>(oldSpace.data()))
        {
            output = separation->transformColorsToBaseColorSpace(buffer);
        }
        else if (const PDFDeviceNColorSpace* deviceN = dynamic_cast<const PDFDeviceNColorSpace*>(oldSpace.data()))
        {
            output = deviceN->transformColorsToBaseColorSpace(buffer);
        }
        else if (const PDFIndexedColorSpace* indexed = dynamic_cast<const PDFIndexedColorSpace*>(oldSpace.data()))
        {
            output = indexed->transformColorsToBaseColorSpace(buffer);
        }

        if (output.empty())
        {
            return std::nullopt;
        }

        std::vector<PDFReal> result;
        for (const PDFColorComponent component : output)
        {
            if (!std::isfinite(component))
            {
                return std::nullopt;
            }
            result.push_back(PDFReal(component));
        }
        return result;
    }
    catch (const PDFException&)
    {
        return std::nullopt;
    }
    catch (const PDFRendererException&)
    {
        return std::nullopt;
    }
}

bool PDFContentColorConverter::isTarget(const PDFContentColorSpace& space)
{
    return space.isBlendSpace();
}

std::optional<PDFContentColor> PDFContentColorConverter::convert(const PDFContentEditSession* session, const PDFContentColor& source, const PDFContentColorSpace& target, RenderingIntent intent, QString* errorText)
{
    return convert(session, source, target, intent, nullptr, errorText);
}

std::optional<PDFContentColor> PDFContentColorConverter::convert(const PDFContentEditSession* session, const PDFContentColor& source, const PDFContentColorSpace& target, RenderingIntent intent, PDFContentColorConversion* conversion, QString* errorText)
{
    using Family = PDFContentColorFamily;
    using Helper = PDFContentColorHelper;

    if (conversion)
    {
        *conversion = PDFContentColorConversion();
    }

    auto refuse = [errorText](QString text) -> std::optional<PDFContentColor>
    {
        if (errorText)
        {
            *errorText = std::move(text);
        }
        return std::nullopt;
    };

    // 1. A pattern, or a target, which is no target
    if (source.space.family == Family::Pattern)
    {
        return refuse(PDFContentColorSpaces::tr("A pattern is not a color of this command."));
    }
    if (target.family == Family::Indexed)
    {
        return refuse(tr("A color cannot be converted into an indexed color space."));
    }
    if (!isTarget(target) || target.components.empty())
    {
        return refuse(tr("A color cannot be converted into this color space."));
    }
    if (target.family == Family::CalGray || target.family == Family::CalRGB)
    {
        // The old core cannot be given a CalGray or CalRGB target: PDFAbstractColorSpace::transform reads the gamma
        // and the matrix of the target from its source (pdfcolorspaces.cpp, the end of transform) - a CalRGB target
        // of a DeviceRGB source reads members, which the object does not have. Refused until the old core is fixed.
        return refuse(tr("A color cannot be converted into a CalGray or CalRGB color space."));
    }
    if (!source.isValid())
    {
        return refuse(Helper::getUnreadableText());
    }

    const PDFColorSpacePointer sourceSpace = Helper::createOldSpace(session, source.space);
    const PDFColorSpacePointer targetSpace = Helper::createOldSpace(session, target);
    if (!sourceSpace || !targetSpace || sourceSpace->getColorComponentCount() != source.components.size() ||
        targetSpace->getColorComponentCount() != target.components.size() || !targetSpace->isBlendColorSpace())
    {
        return refuse(Helper::getUnreadableText());
    }

    // 2. The color management of the session (the generic one without a session)
    PDFCMSGeneric genericCms;
    const PDFCMS* cms = (session && session->getCms()) ? session->getCms().data() : &genericCms;
    PDFContentColorProbeCms probe(cms);
    PDFRenderErrorReporterDummy reporter;

    // 3. The old core: one color, a buffer of the size of the spaces
    std::vector<PDFColorComponent> input = Helper::getTransformInput(source);
    std::vector<PDFColorComponent> output(target.components.size(), 0.0f);
    bool isConverted = false;
    try
    {
        isConverted = PDFAbstractColorSpace::transform(sourceSpace.data(), targetSpace.data(), &probe, intent,
                                                       PDFColorBuffer(input.data(), input.size()), PDFColorBuffer(output.data(), output.size()), &reporter) &&
                      probe.isConverted();
    }
    catch (const PDFException&)
    {
        isConverted = false;
    }
    catch (const PDFRendererException&)
    {
        isConverted = false;
    }

    std::vector<PDFReal> result;
    if (isConverted)
    {
        for (const PDFColorComponent component : output)
        {
            result.push_back(PDFReal(component));
        }
    }
    else
    {
        // 4. The color management converted nothing: the formulas of ISO 32000-2, 10.4.2 between device spaces
        if (!target.isDevice())
        {
            return refuse(target.family == Family::ICCBased ? tr("The color management is off: a color cannot be converted into an ICC profile.")
                                                            : tr("The color management is off: a color cannot be converted into this color space."));
        }

        std::vector<PDFReal> deviceInput = source.components;
        Family deviceFamily = source.space.isDevice() ? source.space.family : Family::Unknown;
        if (deviceFamily == Family::Unknown)
        {
            // A space, which is no device space: its color of the display (the generic color management) as an RGB
            PDFCMSGeneric displayCms;
            QColor display;
            try
            {
                PDFColor displayInput;
                for (const PDFReal component : source.components)
                {
                    displayInput.push_back(PDFColorComponent(component));
                }
                display = sourceSpace->getColor(displayInput, &displayCms, intent, &reporter, false);
            }
            catch (const PDFException&)
            {
                display = QColor();
            }
            catch (const PDFRendererException&)
            {
                display = QColor();
            }

            if (!display.isValid())
            {
                return refuse(Helper::getUnreadableText());
            }

            deviceInput = { display.redF(), display.greenF(), display.blueF() };
            deviceFamily = Family::DeviceRGB;
        }

        const std::optional<std::vector<PDFReal>> device = Helper::convertDevice(deviceFamily, deviceInput, target.family);
        if (!device)
        {
            return refuse(Helper::getUnreadableText());
        }
        result = *device;
    }

    // 5. Rounded and clamped into the ranges of the target
    if (result.size() != target.components.size())
    {
        return refuse(Helper::getUnreadableText());
    }

    PDFContentColor color;
    color.space = target;
    for (size_t i = 0; i < result.size(); ++i)
    {
        if (!std::isfinite(result[i]))
        {
            return refuse(Helper::getUnreadableText());
        }

        const PDFContentColorComponentInfo& info = target.components[i];
        color.components.push_back(qBound(info.minimum, Helper::round(result[i]), info.maximum));
    }

    if (conversion)
    {
        // Who converted: the color management (with the profiles of its call), the formulas, or nobody (two equal
        // spaces, which the old core copies without asking)
        conversion->intent = intent;
        if (!isConverted)
        {
            conversion->method = PDFContentColorConversion::Method::Formulas;
        }
        else if (!probe.isAsked())
        {
            conversion->method = PDFContentColorConversion::Method::Copied;
        }
        else
        {
            conversion->method = PDFContentColorConversion::Method::ColorManagement;
            conversion->sourceProfile = Helper::getProfile(&probe, probe.getSourceType(), probe.getSourceIccData());
            conversion->targetProfile = Helper::getProfile(&probe, probe.getTargetType(), probe.getTargetIccData());
        }
    }
    return color;
}

}   // namespace pdf
