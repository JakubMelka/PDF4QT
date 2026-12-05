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

// Edit Content, stage E4, package P41 (colors and print): the color in any color space (pdfcontentcolor.*), the
// commands SetColor, ConvertColor and SetProduction (pdfcontentcommands_color.*). The rows are the ones the heads of
// those two headers name; the package writes them. The rows here are the plain parts of the types, complete since the
// skeleton of the stage.

#include "pdfcontentcolor.h"

#include <QtTest>

#include <vector>

class ContentColorTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void deviceSpaces();
    void colorToValue();
    void spaceEquality();
    void blendSpaces();
    void emptyListHasDeviceSpaces();
};

void ContentColorTest::deviceSpaces()
{
    // ISO 32000-2, 8.6.4.2 - 8.6.4.4: DeviceGray has 1 component, DeviceRGB 3, DeviceCMYK 4, each 0 ... 1; the initial
    // colors are black: 0, (0, 0, 0) and (0, 0, 0, 1)
    using Family = pdf::PDFContentColorFamily;
    struct Expected
    {
        Family family;
        QByteArray name;
        std::vector<pdf::PDFReal> initial;
    };
    const std::vector<Expected> rows = { { Family::DeviceGray, "DeviceGray", { 0.0 } },
                                         { Family::DeviceRGB, "DeviceRGB", { 0.0, 0.0, 0.0 } },
                                         { Family::DeviceCMYK, "DeviceCMYK", { 0.0, 0.0, 0.0, 1.0 } } };
    for (const Expected& row : rows)
    {
        const pdf::PDFContentColorSpace space = pdf::PDFContentColorSpace::createDevice(row.family);
        QVERIFY2(space.isValid(), row.name.constData());
        QVERIFY(space.isDevice());
        QCOMPARE(space.family, row.family);
        QCOMPARE(space.baseFamily, row.family);
        QCOMPARE(space.deviceSpace, row.name);
        QCOMPARE(space.label, QString::fromLatin1(row.name));
        QVERIFY(space.object.isNull());
        QCOMPARE(space.getComponentCount(), row.initial.size());
        for (size_t i = 0; i < space.components.size(); ++i)
        {
            const pdf::PDFContentColorComponentInfo& info = space.components[i];
            QVERIFY(!info.name.isEmpty());
            QCOMPARE(info.minimum, 0.0);
            QCOMPARE(info.maximum, 1.0);
            QCOMPARE(info.initial, row.initial[i]);
            QVERIFY(info.isPercent);
            QVERIFY(!info.isInteger);
        }

        const pdf::PDFContentColor initial = pdf::PDFContentColor::createInitial(space);
        QVERIFY(initial.isValid());
        QCOMPARE(initial.components, row.initial);
        QVERIFY(initial.space.isEqual(space));
    }

    // Every other family is no device space
    for (const Family family : { Family::Unknown, Family::CalGray, Family::CalRGB, Family::Lab, Family::ICCBased, Family::Indexed, Family::Separation,
                                 Family::DeviceN, Family::Pattern })
    {
        const pdf::PDFContentColorSpace space = pdf::PDFContentColorSpace::createDevice(family);
        QVERIFY(!space.isValid());
        QVERIFY(!space.isDevice());
        QCOMPARE(space.getComponentCount(), size_t(0));
        QVERIFY(!pdf::PDFContentColor::createInitial(space).isValid());
    }
}

void ContentColorTest::colorToValue()
{
    // The value a command and the stream writer take: a device space by its name and no object; a space of the
    // document by its object and no name; the components as they are; never a pattern
    pdf::PDFContentColor device;
    device.space = pdf::PDFContentColorSpace::createDevice(pdf::PDFContentColorFamily::DeviceRGB);
    device.components = { 0.2, 0.4, 0.6 };
    QVERIFY(device.isValid());
    const pdf::PDFContentColorValue deviceValue = device.toValue();
    QCOMPARE(deviceValue.deviceSpace, QByteArray("DeviceRGB"));
    QVERIFY(deviceValue.colorSpaceObject.isNull());
    QCOMPARE(deviceValue.components, std::vector<pdf::PDFReal>({ 0.2, 0.4, 0.6 }));
    QVERIFY(!deviceValue.isPattern());

    const pdf::PDFObject reference = pdf::PDFObject::createReference(pdf::PDFObjectReference(8, 0));
    pdf::PDFContentColor profile;
    profile.space.family = pdf::PDFContentColorFamily::ICCBased;
    profile.space.object = reference;
    profile.space.components.resize(3);
    profile.components = { 0.25, 0.5, 0.75 };
    QVERIFY(profile.isValid());
    const pdf::PDFContentColorValue profileValue = profile.toValue();
    QVERIFY(profileValue.deviceSpace.isEmpty());
    QCOMPARE(profileValue.colorSpaceObject, reference);
    QCOMPARE(profileValue.components, std::vector<pdf::PDFReal>({ 0.25, 0.5, 0.75 }));
    QVERIFY(!profileValue.isPattern());

    // A wrong number of components is not a valid color (the check of the package refuses it with a text)
    profile.components.pop_back();
    QVERIFY(!profile.isValid());
}

void ContentColorTest::spaceEquality()
{
    using Family = pdf::PDFContentColorFamily;
    const pdf::PDFContentColorSpace gray = pdf::PDFContentColorSpace::createDevice(Family::DeviceGray);
    const pdf::PDFContentColorSpace rgb = pdf::PDFContentColorSpace::createDevice(Family::DeviceRGB);
    QVERIFY(gray.isEqual(pdf::PDFContentColorSpace::createDevice(Family::DeviceGray)));
    QVERIFY(!gray.isEqual(rgb));

    pdf::PDFContentColorSpace first;
    first.family = Family::ICCBased;
    first.object = pdf::PDFObject::createReference(pdf::PDFObjectReference(8, 0));
    pdf::PDFContentColorSpace same = first;
    same.label = QStringLiteral("another label of the same object");
    pdf::PDFContentColorSpace other = first;
    other.object = pdf::PDFObject::createReference(pdf::PDFObjectReference(9, 0));
    QVERIFY(first.isEqual(same));
    QVERIFY(!first.isEqual(other));

    // A device space never equals a space with an object - also not the name /DeviceRGB of a /ColorSpace entry
    pdf::PDFContentColorSpace named;
    named.family = Family::DeviceRGB;
    named.object = pdf::PDFObject::createName("DeviceRGB");
    QVERIFY(!rgb.isEqual(named));
    QVERIFY(!named.isEqual(rgb));
    QVERIFY(!first.isEqual(rgb));

    // Two spaces without anything are no space: not equal
    QVERIFY(!pdf::PDFContentColorSpace().isEqual(pdf::PDFContentColorSpace()));
}

void ContentColorTest::blendSpaces()
{
    // ISO 32000-2, 11.6.6 (the blending color space of a transparency group): a device space, CalGray, CalRGB or
    // ICCBased; not Lab and not a special space (Pattern, Indexed, Separation, DeviceN). The same families are the
    // targets of a conversion.
    using Family = pdf::PDFContentColorFamily;
    const std::vector<std::pair<Family, bool>> rows = { { Family::Unknown, false }, { Family::DeviceGray, true }, { Family::DeviceRGB, true },
                                                        { Family::DeviceCMYK, true }, { Family::CalGray, true }, { Family::CalRGB, true },
                                                        { Family::Lab, false }, { Family::ICCBased, true }, { Family::Indexed, false },
                                                        { Family::Separation, false }, { Family::DeviceN, false }, { Family::Pattern, false } };
    for (const auto& [family, isBlendSpace] : rows)
    {
        pdf::PDFContentColorSpace space;
        space.family = family;
        QCOMPARE(space.isBlendSpace(), isBlendSpace);
        QCOMPARE(pdf::PDFContentColorConverter::isTarget(space), isBlendSpace);
    }
}

void ContentColorTest::emptyListHasDeviceSpaces()
{
    // The menu of a paint row always begins with the three device spaces, in this order (the head of
    // pdfcontentcolor.h); a session, which has loaded nothing, offers nothing else
    const pdf::PDFContentColorSpaceList list = pdf::PDFContentColorSpaces::list(nullptr);
    QCOMPARE(list.device.size(), size_t(3));
    QCOMPARE(list.device[0].deviceSpace, QByteArray("DeviceGray"));
    QCOMPARE(list.device[1].deviceSpace, QByteArray("DeviceRGB"));
    QCOMPARE(list.device[2].deviceSpace, QByteArray("DeviceCMYK"));
    QVERIFY(list.profiles.empty());
    QVERIFY(list.spots.empty());
    QVERIFY(!list.isTruncated);
}

QTEST_MAIN(ContentColorTest)

#include "tst_contentcolortest.moc"
