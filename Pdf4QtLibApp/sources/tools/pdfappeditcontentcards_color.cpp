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

#include "pdfappeditcontentcards_color.h"

#include "pdfappeditcontentregistry.h"
#include "pdfcontentnode.h"
#include "pdfcontentstate.h"

#include <algorithm>

namespace pdf
{

// The head of pdfappeditcontentcards_color.h says why nothing is registered here: the card Fill and stroke of every
// color space is the card of pdfappeditcontentcards_appearance.cpp, rewritten in place.

void PDFAppEditContentColorCards::registerParts(PDFAppEditContentRegistry* registry)
{
    Q_UNUSED(registry);
}

std::vector<QByteArray> PDFAppEditContentColorCards::getIntentNames()
{
    return { QByteArrayLiteral("AbsoluteColorimetric"), QByteArrayLiteral("RelativeColorimetric"), QByteArrayLiteral("Saturation"), QByteArrayLiteral("Perceptual") };
}

QString PDFAppEditContentColorCards::getIntentTitle(const QByteArray& name)
{
    if (name == "AbsoluteColorimetric")
    {
        return tr("Absolute colorimetric");
    }
    if (name == "Saturation")
    {
        return tr("Saturation");
    }
    if (name == "Perceptual")
    {
        return tr("Perceptual");
    }
    return tr("Relative colorimetric");
}

QByteArray PDFAppEditContentColorCards::getNodeIntent(const PDFContentNode& node)
{
    const std::vector<QByteArray> names = getIntentNames();
    if (const PDFContentStateOverride* override = node.getOverride())
    {
        auto it = override->properties.find(PDFContentStateProperty::RenderingIntent);
        if (it != override->properties.cend() && it->second.kind == PDFContentStateValue::Kind::Name &&
            std::find(names.cbegin(), names.cend(), it->second.name) != names.cend())
        {
            return it->second.name;
        }
    }

    if (node.getState())
    {
        const QByteArray name = node.getState()->getState().getRenderingIntentName();
        if (std::find(names.cbegin(), names.cend(), name) != names.cend())
        {
            return name;
        }
    }
    return QByteArrayLiteral("RelativeColorimetric");
}

QString PDFAppEditContentColorCards::getIntentTitle(RenderingIntent intent)
{
    switch (intent)
    {
        case RenderingIntent::AbsoluteColorimetric:
            return getIntentTitle(QByteArrayLiteral("AbsoluteColorimetric"));
        case RenderingIntent::Saturation:
            return getIntentTitle(QByteArrayLiteral("Saturation"));
        case RenderingIntent::Perceptual:
            return getIntentTitle(QByteArrayLiteral("Perceptual"));
        case RenderingIntent::Auto:
        case RenderingIntent::RelativeColorimetric:
        case RenderingIntent::Unknown:
            break;
    }
    return getIntentTitle(QByteArrayLiteral("RelativeColorimetric"));
}

QString PDFAppEditContentColorCards::getProfileTitle(const PDFContentColorProfile& profile)
{
    using Kind = PDFContentColorProfile::Kind;

    // A profile with its name (an ICC profile of the document; a device profile of the color management, whose name the
    // color management gives - frame 8: "the output profile Coated FOGRA39")
    const bool isDevice = profile.kind == Kind::DeviceGray || profile.kind == Kind::DeviceRGB || profile.kind == Kind::DeviceCMYK;
    if ((profile.kind == Kind::Icc || isDevice) && !profile.name.isEmpty())
    {
        return tr("the profile %1").arg(profile.name);
    }

    switch (profile.kind)
    {
        case Kind::Icc:
            return tr("the ICC profile of the document");
        case Kind::DeviceGray:
            return tr("the DeviceGray profile of the color management");
        case Kind::DeviceRGB:
            return tr("the DeviceRGB profile of the color management");
        case Kind::DeviceCMYK:
            return tr("the DeviceCMYK profile of the color management");
        case Kind::Xyz:
            return tr("the CIE XYZ values of the color space");
        case Kind::None:
            break;
    }
    return tr("the color space of the object");
}

}   // namespace pdf
