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

#include "pdfcolorspaces.h"
#include "pdfcontenteditsession.h"

namespace pdf
{

// Edit Content, stage E4, package P41. The contract is the head of pdfcontentcolor.h. The plain parts of the types
// (createDevice, isEqual, isBlendSpace, toValue, createInitial) are complete; the reading of the color spaces of the
// document and the conversion are the work of the package: until then they answer "no value" with the text below, an
// empty list and an invalid color.

/// The texts and the component tables of the device spaces
class PDFContentColorHelper
{
public:
    PDFContentColorHelper() = delete;

    /// A component of a device space: 0 ... 1, shown as percent
    static PDFContentColorComponentInfo createComponent(const QString& name, PDFReal initial)
    {
        PDFContentColorComponentInfo info;
        info.name = name;
        info.initial = initial;
        return info;
    }

    /// The text of a function, which the package has not written yet
    static QString getNotAvailableText()
    {
        return PDFContentColorSpaces::tr("The color spaces of the document are not available yet.");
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
        case PDFContentColorFamily::ICCBased:
            return true;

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
    Q_UNUSED(session);
    Q_UNUSED(colorSpaceObject);

    if (errorText)
    {
        *errorText = PDFContentColorHelper::getNotAvailableText();
    }
    return std::nullopt;
}

std::optional<PDFContentColorSpace> PDFContentColorSpaces::resolveResource(const PDFContentEditSession* session, const PDFContentContainerKey& container, const QByteArray& resourceName, QString* errorText)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(resourceName);

    if (errorText)
    {
        *errorText = PDFContentColorHelper::getNotAvailableText();
    }
    return std::nullopt;
}

PDFContentColorSpaceList PDFContentColorSpaces::list(const PDFContentEditSession* session)
{
    Q_UNUSED(session);

    PDFContentColorSpaceList result;
    result.device = { PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceGray),
                      PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB),
                      PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceCMYK) };
    return result;
}

std::optional<PDFContentColor> PDFContentColorSpaces::fromValue(const PDFContentEditSession* session, const PDFContentColorValue& value, QString* errorText)
{
    Q_UNUSED(session);
    Q_UNUSED(value);

    if (errorText)
    {
        *errorText = PDFContentColorHelper::getNotAvailableText();
    }
    return std::nullopt;
}

bool PDFContentColorSpaces::check(PDFContentColor* color, QString* errorText)
{
    Q_UNUSED(color);

    if (errorText)
    {
        *errorText = PDFContentColorHelper::getNotAvailableText();
    }
    return false;
}

QColor PDFContentColorSpaces::getDisplayColor(const PDFContentEditSession* session, const PDFContentColor& color, RenderingIntent intent)
{
    Q_UNUSED(session);
    Q_UNUSED(color);
    Q_UNUSED(intent);
    return QColor();
}

QString PDFContentColorSpaces::getFamilyName(PDFContentColorFamily family)
{
    Q_UNUSED(family);
    return QString();
}

bool PDFContentColorConverter::isTarget(const PDFContentColorSpace& space)
{
    return space.isBlendSpace();
}

std::optional<PDFContentColor> PDFContentColorConverter::convert(const PDFContentEditSession* session, const PDFContentColor& source, const PDFContentColorSpace& target, RenderingIntent intent, QString* errorText)
{
    Q_UNUSED(session);
    Q_UNUSED(source);
    Q_UNUSED(target);
    Q_UNUSED(intent);

    if (errorText)
    {
        *errorText = PDFContentColorHelper::getNotAvailableText();
    }
    return std::nullopt;
}

}   // namespace pdf
