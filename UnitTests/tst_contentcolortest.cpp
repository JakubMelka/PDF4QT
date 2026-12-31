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

// Edit Content, stage E4 (colors and print): the color in any color space (pdfcontentcolor.*), the commands SetColor,
// ConvertColor and SetProduction (pdfcontentcommands_color.*). The rows are the ones the heads of those two headers
// name, with the expected values worked out there by hand from ISO 32000-2 (8.6, 10.4.2, 8.4.5, 8.6.5.8, 9.3.8) and
// below; the written content is compared token by token.

#include "contenttestdocuments.h"

#include "pdfcms.h"
#include "pdfcontentcolor.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_color.h"
#include "pdfcontentcommands_paths.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentresources.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontenttext.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <tuple>
#include <vector>

using namespace pdf;

using Documents = pdftest::ContentTestDocuments;
using Family = PDFContentColorFamily;
using Key = PDFContentContainerKey;
using Kind = PDFContentNodeKind;
using Commands = PDFContentColorCommands;

/// A color management of the tests (derived from the generic one): its transformColorSpace records the intent and
/// writes the input reversed (or as it is) into the output - a result, which can be worked out by hand
class ContentColorTestCms : public PDFCMSGeneric
{
public:
    enum class Mode
    {
        Reverse,
        Identity
    };

    explicit ContentColorTestCms(Mode mode, std::shared_ptr<std::vector<RenderingIntent>> intents) :
        m_mode(mode),
        m_intents(std::move(intents))
    {

    }

    virtual bool transformColorSpace(const ColorSpaceTransformParams& params) const override
    {
        m_intents->push_back(params.intent);
        if (params.input.size() != params.output.size())
        {
            return false;
        }

        PDFColorBuffer output = params.output;
        const size_t count = params.input.size();
        for (size_t i = 0; i < count; ++i)
        {
            output[i] = m_mode == Mode::Reverse ? params.input[count - 1 - i] : params.input[i];
        }
        return true;
    }

private:
    Mode m_mode;
    std::shared_ptr<std::vector<RenderingIntent>> m_intents;
};

/// One call of the color management of a test
struct ContentColorCmsCall
{
    PDFCMS::ColorSpaceType sourceType = PDFCMS::ColorSpaceType::Invalid;
    PDFCMS::ColorSpaceType targetType = PDFCMS::ColorSpaceType::Invalid;
    std::vector<PDFColorComponent> input;
    RenderingIntent intent = RenderingIntent::Unknown;
};

/// A color management of the tests, which records what it is asked and answers 0.5 for every component of the output;
/// a source of the type \p refusedSource is refused (as a color management refuses a profile it cannot open)
class ContentColorRecordingCms : public PDFCMSGeneric
{
public:
    explicit ContentColorRecordingCms(std::shared_ptr<std::vector<ContentColorCmsCall>> calls, ColorSpaceType refusedSource = ColorSpaceType::Invalid) :
        m_calls(std::move(calls)),
        m_refusedSource(refusedSource)
    {

    }

    virtual bool transformColorSpace(const ColorSpaceTransformParams& params) const override
    {
        ContentColorCmsCall call;
        call.sourceType = params.sourceType;
        call.targetType = params.targetType;
        call.input.assign(params.input.cbegin(), params.input.cend());
        call.intent = params.intent;
        m_calls->push_back(std::move(call));

        if (params.sourceType == m_refusedSource)
        {
            return false;
        }

        PDFColorBuffer output = params.output;
        for (size_t i = 0; i < output.size(); ++i)
        {
            output[i] = 0.5f;
        }
        return true;
    }

    /// The names of its device profiles (PDFCMS::getDeviceProfileName): "Test CMYK" for DeviceCMYK, none else
    virtual QString getDeviceProfileName(ColorSpaceType type) const override
    {
        return type == ColorSpaceType::DeviceCMYK ? QStringLiteral("Test CMYK") : QString();
    }

private:
    std::shared_ptr<std::vector<ContentColorCmsCall>> m_calls;
    ColorSpaceType m_refusedSource;
};

/// A session over a document of the test
class ContentColorFixture : public pdftest::ContentSessionFixture
{
public:
    using ContentSessionFixture::ContentSessionFixture;

    Key page(PDFInteger pageIndex = 0) { return loadPage(pageIndex); }

    PDFContentNodeReference node(const Key& key, Kind kind, size_t index = 0) const
    {
        const std::vector<PDFContentNodeId> ids = getNodeIds(key, kind);
        return index < ids.size() ? PDFContentNodeReference{ key, ids[index] } : PDFContentNodeReference();
    }

    PDFContentNodePointer get(const PDFContentNodeReference& reference) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(reference.container);
        return container ? container->getNode(reference.node) : nullptr;
    }

    /// The written content of a container as its tokens; the errors of the writer instead
    QByteArray written(const Key& key) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        if (!container)
        {
            return QByteArray("<not loaded>");
        }

        const PDFContentStreamWriteResult result = PDFContentStreamWriter::write(*container);
        if (!result.isSuccess())
        {
            QByteArray text("<error>");
            for (const PDFContentWriteError& error : result.errors)
            {
                text += ' ' + error.text.toUtf8();
            }
            return text;
        }
        return Documents::tokens(result.content);
    }

    /// The resources written with the content of a container
    PDFContentResources resources(const Key& key) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        return container ? PDFContentStreamWriter::write(*container).resources : PDFContentResources();
    }

    /// The entries of a category the writer added (not original)
    std::vector<PDFContentResources::Entry> added(const Key& key, PDFContentResourceCategory category) const
    {
        std::vector<PDFContentResources::Entry> result;
        const PDFContentResources written = resources(key);
        for (const PDFContentResources::Entry& entry : written.getEntries(category))
        {
            if (!entry.isOriginal)
            {
                result.push_back(entry);
            }
        }
        return result;
    }

    /// The color space of a name of the resources of a container
    PDFContentColorSpace space(const Key& key, const QByteArray& name) const
    {
        return PDFContentColorSpaces::resolveResource(m_session.get(), key, name, nullptr).value_or(PDFContentColorSpace());
    }

    /// The written document (the preview of the first page) loaded again by a new session
    std::unique_ptr<ContentColorFixture> reloaded() const
    {
        PDFContentWriteResult result;
        const PDFDocumentPointer document = writePagePreview(&result);
        return document ? std::make_unique<ContentColorFixture>(*document) : nullptr;
    }
};

class ContentColorTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // Contract 1: the types and the spaces of the document
    void deviceSpaces();
    void colorToValue();
    void spaceEquality();
    void blendSpaces();
    void emptyListHasDeviceSpaces();
    void resolveLab();
    void resolveIccRange();
    void resolveIccLabel();
    void resolveIndexed();
    void resolveSeparation();
    void resolveDeviceN();
    void resolveColorantLimit_data();
    void resolveColorantLimit();
    void resolveRefusals();
    void checkClamps();
    void listOrder();
    void listBound();
    void listOnlyLoaded();
    void writtenByReference();

    // Contract 1: SetColor
    void setColorDevice();
    void setColorIcc();
    void setColorStroke();
    void setColorSeparation();
    void setColorLab();
    void setColorIndexed();
    void setColorText();
    void setColorSkips();
    void setColorRefusals();
    void setColorUnchanged();
    void setColorUndoRedoJson();
    void setColorJsonSpaceOf();

    // Contract 2: ConvertColor
    void convertDeviceByFormulas();
    void convertWritten();
    void convertUsesSessionCms();
    void convertIdentity();
    void convertPerObject();
    void convertSkips();
    void convertStrokeOnly();
    void convertRefusedTargets();
    void convertNonDeviceGeneric();
    void convertUndoRedoJson();
    void convertTextOfMoreColors();
    void convertType3ColoredGlyphs();
    void convertResultFormulas();
    void convertResultColorManagement();
    void deviceProfileName();
    void convertResultCopied();
    void convertResultMixed();
    void convertLabNormalized();
    void convertCalTargetsRefused();

    // Contract 3: SetProduction
    void productionFillOverprint();
    void productionStrokeOverprint();
    void productionMode();
    void productionBoth();
    void productionShared();
    void productionIntent();
    void productionTextKnockout();
    void productionFormUse();
    void productionNeighbors();
    void productionUnchanged();
    void productionUndoRedoJson();

private:
    /// A 32 bit number, big endian (ICC.1)
    static QByteArray bigEndian32(quint32 value)
    {
        QByteArray result(4, '\0');
        result[0] = char((value >> 24) & 0xFF);
        result[1] = char((value >> 16) & 0xFF);
        result[2] = char((value >> 8) & 0xFF);
        result[3] = char(value & 0xFF);
        return result;
    }

    /// The bytes of an ICC profile with only the tag 'desc' (ICC.1, textDescriptionType of version 2): the header of
    /// 128 bytes, the tag count 1, the entry ('desc', offset 144, size), the tag ('desc', 4 reserved bytes, the ASCII
    /// count with its zero, the text). No description: no tag. \p dataSpace is the signature of the data color space
    /// of the profile, the bytes 16 - 19 of the header (ICC.1, 7.2.6: "GRAY", "RGB ", "CMYK", "Lab ", ...).
    static QByteArray iccProfile(const QByteArray& description, const QByteArray& dataSpace)
    {
        QByteArray data(128, '\0');
        data.replace(16, 4, dataSpace.leftJustified(4, ' ', true));
        if (description.isEmpty())
        {
            data += bigEndian32(0);
            return data;
        }

        const QByteArray text = description + '\0';
        data += bigEndian32(1);
        data += QByteArray("desc") + bigEndian32(144) + bigEndian32(quint32(12 + text.size()));
        data += QByteArray("desc") + bigEndian32(0) + bigEndian32(quint32(text.size())) + text;
        return data;
    }

    /// An ICCBased color space [/ICCBased stream] (ISO 32000-2, 8.6.5.5) as an indirect array; the profile stream has
    /// \p n components; \p range empty: no /Range. The data color space of the profile is \p dataSpace, and without
    /// one the space of /N (8.6.5.5: 1 gray, 3 RGB, 4 CMYK). Returns the reference to the array.
    static PDFObject addIcc(PDFDocumentBuilder* builder, PDFInteger n, const QByteArray& description, std::vector<PDFReal> range = {}, QByteArray dataSpace = QByteArray())
    {
        return addIccWithRange(builder, n, description, range.empty() ? PDFObject() : Documents::createNumberArrayObject(std::move(range)), std::move(dataSpace));
    }

    /// The same with \p range as an object, null: no /Range
    static PDFObject addIccWithRange(PDFDocumentBuilder* builder, PDFInteger n, const QByteArray& description, PDFObject range, QByteArray dataSpace)
    {
        Documents::DictionaryEntries entries = { { "N", PDFObject::createInteger(n) } };
        if (!range.isNull())
        {
            entries.emplace_back("Range", std::move(range));
        }
        if (dataSpace.isEmpty())
        {
            dataSpace = n == 1 ? QByteArray("GRAY") : (n == 4 ? QByteArray("CMYK") : QByteArray("RGB "));
        }
        const PDFObject stream = Documents::addStreamObject(builder, std::move(entries), iccProfile(description, dataSpace));
        return Documents::addObject(builder, Documents::createArrayObject({ PDFObject::createName("ICCBased"), stream }));
    }

    /// The tint transform x -> (0, x, x, 0) into DeviceCMYK (a function of type 2, ISO 32000-2, 7.10.3)
    static PDFObject tintFunction()
    {
        return Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) },
                                                   { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                   { "C0", Documents::createIntegerArrayObject({ 0, 0, 0, 0 }) },
                                                   { "C1", Documents::createIntegerArrayObject({ 0, 1, 1, 0 }) },
                                                   { "N", PDFObject::createInteger(1) } });
    }

    static PDFObject separation(const QByteArray& colorant)
    {
        return Documents::createArrayObject({ PDFObject::createName("Separation"), PDFObject::createName(colorant), PDFObject::createName("DeviceCMYK"), tintFunction() });
    }

    static PDFObject whitePoint() { return Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) } }); }

    /// The references of colorDocument
    struct References
    {
        PDFObjectReference icc;
        PDFObjectReference form;
        PDFObjectReference uncoloredPattern;
    };

    /// A page with \p content and the resources:
    ///   /ColorSpace << /CS0 ICCBased /N 3 "B profile" (an indirect stream), /CS1 [/Separation /Spot /DeviceCMYK
    ///                  tintFunction], /CS2 [/Lab << /WhitePoint >>] (the default /Range), /CS3 [/Indexed /DeviceRGB 3
    ///                  <000000 FF0000 00FF00 0000FF>], /CS4 [/DeviceN [/Cyan /Orange] /DeviceCMYK (type 4)], /CS5
    ///                  [/CalRGB << /WhitePoint >>] (gamma 1, the identity matrix), /CS6 [/Pattern /DeviceRGB] >>
    ///   /Font << /F1 Helvetica >>, /XObject << /Im1 (1 x 1 DeviceGray) /Fm1 (a form "0 0 10 10 re f", /Resources << >>) >>
    ///   /ExtGState << /G1 << /op true >> >>, /Pattern << /PU (uncolored, /PaintType 2, cell "0 0 6 6 re f") >>
    static PDFDocument colorDocument(const QByteArray& content, References* references = nullptr)
    {
        return Documents::createDocument(content, [references](PDFDocumentBuilder* builder)
        {
            const PDFObject icc = addIcc(builder, 3, "B profile");
            const PDFObject deviceNFunction = Documents::addStreamObject(builder, { { "FunctionType", PDFObject::createInteger(4) },
                                                                                   { "Domain", Documents::createIntegerArrayObject({ 0, 1, 0, 1 }) },
                                                                                   { "Range", Documents::createIntegerArrayObject({ 0, 1, 0, 1, 0, 1, 0, 1 }) } }, "{ 0 0 }");
            const PDFObject image = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                          { "Subtype", PDFObject::createName("Image") },
                                                                          { "Width", PDFObject::createInteger(1) },
                                                                          { "Height", PDFObject::createInteger(1) },
                                                                          { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                                          { "BitsPerComponent", PDFObject::createInteger(8) } }, QByteArray(1, '\x40'));
            const PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                         { "Subtype", PDFObject::createName("Form") },
                                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 100, 100 }) },
                                                                         { "Resources", Documents::createDictionaryObject({}) } }, "0 0 10 10 re f");
            const PDFObject uncolored = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                                              { "PatternType", PDFObject::createInteger(1) },
                                                                              { "PaintType", PDFObject::createInteger(2) },
                                                                              { "TilingType", PDFObject::createInteger(1) },
                                                                              { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                              { "XStep", PDFObject::createInteger(10) },
                                                                              { "YStep", PDFObject::createInteger(10) },
                                                                              { "Resources", Documents::createDictionaryObject({}) } }, "0 0 6 6 re f");
            if (references)
            {
                references->icc = icc.getReference();
                references->form = form.getReference();
                references->uncoloredPattern = uncolored.getReference();
            }

            const QByteArray table("\x00\x00\x00\xFF\x00\x00\x00\xFF\x00\x00\x00\xFF", 12);
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({
                { "CS0", icc },
                { "CS1", separation("Spot") },
                { "CS2", Documents::createArrayObject({ PDFObject::createName("Lab"), whitePoint() }) },
                { "CS3", Documents::createArrayObject({ PDFObject::createName("Indexed"), PDFObject::createName("DeviceRGB"), PDFObject::createInteger(3), PDFObject::createString(table) }) },
                { "CS4", Documents::createArrayObject({ PDFObject::createName("DeviceN"), Documents::createArrayObject({ PDFObject::createName("Cyan"), PDFObject::createName("Orange") }),
                                                        PDFObject::createName("DeviceCMYK"), deviceNFunction }) },
                { "CS5", Documents::createArrayObject({ PDFObject::createName("CalRGB"), whitePoint() }) },
                { "CS6", Documents::createArrayObject({ PDFObject::createName("Pattern"), PDFObject::createName("DeviceRGB") }) } }));
            resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", Documents::addStandardFontObject(builder, "Helvetica") } }));
            resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", image }, { "Fm1", form } }));
            resources.addEntry(PDFInplaceOrMemoryString("ExtGState"), Documents::createDictionaryObject({ { "G1", Documents::createDictionaryObject({ { "op", PDFObject::createBool(true) } }) } }));
            resources.addEntry(PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PU", uncolored } }));
            return resources;
        });
    }

    /// Two pages: page 1 with \p firstContent and /ColorSpace << /CS0 ICCBased /N 3 "A profile" >>, page 2 with
    /// \p secondContent and no resources
    static PDFDocument twoPageDocument(const QByteArray& firstContent, const QByteArray& secondContent, PDFObjectReference* iccReference)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference first = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
        const PDFObjectReference second = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));

        const PDFObject icc = addIcc(&builder, 3, "A profile");
        *iccReference = icc.getReference();

        PDFDictionaryBuilder firstPage;
        firstPage.addEntry(PDFInplaceOrMemoryString("Resources"), Documents::createDictionaryObject({ { "ColorSpace", Documents::createDictionaryObject({ { "CS0", icc } }) } }));
        firstPage.addEntry(PDFInplaceOrMemoryString("Contents"), Documents::addStreamObject(&builder, {}, firstContent));
        builder.mergeTo(first, PDFObject::createDictionary(std::move(firstPage)));

        PDFDictionaryBuilder secondPage;
        secondPage.addEntry(PDFInplaceOrMemoryString("Resources"), Documents::createDictionaryObject({}));
        secondPage.addEntry(PDFInplaceOrMemoryString("Contents"), Documents::addStreamObject(&builder, {}, secondContent));
        builder.mergeTo(second, PDFObject::createDictionary(std::move(secondPage)));
        return builder.build();
    }

    static PDFContentColor color(const PDFContentColorSpace& space, std::vector<PDFReal> components)
    {
        PDFContentColor result;
        result.space = space;
        result.components = std::move(components);
        return result;
    }

    static PDFContentColor deviceColor(Family family, std::vector<PDFReal> components) { return color(PDFContentColorSpace::createDevice(family), std::move(components)); }

    /// The keys of a dictionary of the ExtGState (without /Type) with their values as text ("true", "1")
    static std::map<QByteArray, QByteArray> keysOf(const PDFObject& object)
    {
        std::map<QByteArray, QByteArray> result;
        if (!object.isDictionary())
        {
            return result;
        }

        const PDFDictionary* dictionary = object.getDictionary();
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const QByteArray key = dictionary->getKey(i).getString();
            if (key == "Type")
            {
                continue;
            }

            const PDFObject& value = dictionary->getValue(i);
            result[key] = value.isBool() ? QByteArray(value.getBool() ? "true" : "false") : value.isInt() ? QByteArray::number(value.getInteger()) : QByteArray("?");
        }
        return result;
    }

    /// The components of a color compared within 10^-9 (they are rounded to 4 decimals by the converter)
    static bool isSame(const std::vector<PDFReal>& left, const std::vector<PDFReal>& right)
    {
        if (left.size() != right.size())
        {
            return false;
        }
        for (size_t i = 0; i < left.size(); ++i)
        {
            if (std::abs(left[i] - right[i]) > 1e-9)
            {
                return false;
            }
        }
        return true;
    }

    static QByteArray text(const std::vector<PDFReal>& components)
    {
        QByteArray result;
        for (const PDFReal component : components)
        {
            result += QByteArray::number(component) + ' ';
        }
        return result.trimmed();
    }

    /// Executes a command from its JSON on a fresh session over \p document (page 1 and the containers in
    /// \p containers loaded) and gives the written content of \p key
    static QByteArray replay(const PDFDocument& document, const QJsonObject& json, const Key& key, const std::vector<Key>& containers = {})
    {
        ContentColorFixture fresh(document);
        if (!fresh.page().isValid())
        {
            return QByteArray("<no page>");
        }
        for (const Key& container : containers)
        {
            if (!fresh.loadContainer(container))
            {
                return QByteArray("<not loaded>");
            }
        }

        std::vector<QString> errors;
        const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(json, fresh.session(), QStringLiteral("operation"), &errors);
        if (!command)
        {
            return QByteArray("<json> ") + QStringList(errors.cbegin(), errors.cend()).join(QStringLiteral("; ")).toUtf8();
        }

        QString errorText;
        if (!fresh.execute(command, &errorText))
        {
            return QByteArray("<refused> ") + errorText.toUtf8();
        }
        return fresh.written(key);
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 1: the types and the spaces of the document
// ---------------------------------------------------------------------------------------------------------------------

void ContentColorTest::deviceSpaces()
{
    // ISO 32000-2, 8.6.4.2 - 8.6.4.4: DeviceGray has 1 component, DeviceRGB 3, DeviceCMYK 4, each 0 ... 1; the initial
    // colors are black: 0, (0, 0, 0) and (0, 0, 0, 1)
    struct Expected
    {
        Family family;
        QByteArray name;
        std::vector<PDFReal> initial;
    };
    const std::vector<Expected> rows = { { Family::DeviceGray, "DeviceGray", { 0.0 } },
                                         { Family::DeviceRGB, "DeviceRGB", { 0.0, 0.0, 0.0 } },
                                         { Family::DeviceCMYK, "DeviceCMYK", { 0.0, 0.0, 0.0, 1.0 } } };
    for (const Expected& row : rows)
    {
        const PDFContentColorSpace space = PDFContentColorSpace::createDevice(row.family);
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
            const PDFContentColorComponentInfo& info = space.components[i];
            QVERIFY(!info.name.isEmpty());
            QCOMPARE(info.minimum, 0.0);
            QCOMPARE(info.maximum, 1.0);
            QCOMPARE(info.initial, row.initial[i]);
            QVERIFY(info.isPercent);
            QVERIFY(!info.isInteger);
        }

        const PDFContentColor initial = PDFContentColor::createInitial(space);
        QVERIFY(initial.isValid());
        QCOMPARE(initial.components, row.initial);
        QVERIFY(initial.space.isEqual(space));
    }

    // Every other family is no device space
    for (const Family family : { Family::Unknown, Family::CalGray, Family::CalRGB, Family::Lab, Family::ICCBased, Family::Indexed, Family::Separation,
                                 Family::DeviceN, Family::Pattern })
    {
        const PDFContentColorSpace space = PDFContentColorSpace::createDevice(family);
        QVERIFY(!space.isValid());
        QVERIFY(!space.isDevice());
        QCOMPARE(space.getComponentCount(), size_t(0));
        QVERIFY(!PDFContentColor::createInitial(space).isValid());
    }
}

void ContentColorTest::colorToValue()
{
    // The value a command and the stream writer take: a device space by its name and no object; a space of the
    // document by its object and no name; the components as they are; never a pattern
    PDFContentColor device;
    device.space = PDFContentColorSpace::createDevice(Family::DeviceRGB);
    device.components = { 0.2, 0.4, 0.6 };
    QVERIFY(device.isValid());
    const PDFContentColorValue deviceValue = device.toValue();
    QCOMPARE(deviceValue.deviceSpace, QByteArray("DeviceRGB"));
    QVERIFY(deviceValue.colorSpaceObject.isNull());
    QCOMPARE(deviceValue.components, std::vector<PDFReal>({ 0.2, 0.4, 0.6 }));
    QVERIFY(!deviceValue.isPattern());

    const PDFObject reference = PDFObject::createReference(PDFObjectReference(8, 0));
    PDFContentColor profile;
    profile.space.family = Family::ICCBased;
    profile.space.object = reference;
    profile.space.components.resize(3);
    profile.components = { 0.25, 0.5, 0.75 };
    QVERIFY(profile.isValid());
    const PDFContentColorValue profileValue = profile.toValue();
    QVERIFY(profileValue.deviceSpace.isEmpty());
    QCOMPARE(profileValue.colorSpaceObject, reference);
    QCOMPARE(profileValue.components, std::vector<PDFReal>({ 0.25, 0.5, 0.75 }));
    QVERIFY(!profileValue.isPattern());

    // A wrong number of components is not a valid color (the check of the package refuses it with a text)
    profile.components.pop_back();
    QVERIFY(!profile.isValid());
}

void ContentColorTest::spaceEquality()
{
    const PDFContentColorSpace gray = PDFContentColorSpace::createDevice(Family::DeviceGray);
    const PDFContentColorSpace rgb = PDFContentColorSpace::createDevice(Family::DeviceRGB);
    QVERIFY(gray.isEqual(PDFContentColorSpace::createDevice(Family::DeviceGray)));
    QVERIFY(!gray.isEqual(rgb));

    PDFContentColorSpace first;
    first.family = Family::ICCBased;
    first.object = PDFObject::createReference(PDFObjectReference(8, 0));
    PDFContentColorSpace same = first;
    same.label = QStringLiteral("another label of the same object");
    PDFContentColorSpace other = first;
    other.object = PDFObject::createReference(PDFObjectReference(9, 0));
    QVERIFY(first.isEqual(same));
    QVERIFY(!first.isEqual(other));

    // A device space never equals a space with an object - also not the name /DeviceRGB of a /ColorSpace entry
    PDFContentColorSpace named;
    named.family = Family::DeviceRGB;
    named.object = PDFObject::createName("DeviceRGB");
    QVERIFY(!rgb.isEqual(named));
    QVERIFY(!named.isEqual(rgb));
    QVERIFY(!first.isEqual(rgb));

    // Two spaces without anything are no space: not equal
    QVERIFY(!PDFContentColorSpace().isEqual(PDFContentColorSpace()));
}

void ContentColorTest::blendSpaces()
{
    // ISO 32000-2, 11.6.6 (the blending color space of a transparency group): a device space, CalGray, CalRGB or
    // ICCBased; not Lab and not a special space (Pattern, Indexed, Separation, DeviceN). The same families are the
    // targets of a conversion. An ICCBased space only with a profile of gray, RGB or CMYK data: 11.3.4 and 11.6.6
    // exclude the "lightness-chromaticity ICCBased colour spaces" (a profile of L*a*b* data and the like) - the
    // signature of the data color space of the profile (ICC.1, 7.2.6) decides, and a space, whose profile was not
    // read (no signature), is none.
    const std::vector<std::tuple<Family, QByteArray, bool>> rows = { { Family::Unknown, QByteArray(), false }, { Family::DeviceGray, QByteArray(), true }, { Family::DeviceRGB, QByteArray(), true },
                                                                     { Family::DeviceCMYK, QByteArray(), true }, { Family::CalGray, QByteArray(), true }, { Family::CalRGB, QByteArray(), true },
                                                                     { Family::Lab, QByteArray(), false }, { Family::Indexed, QByteArray(), false },
                                                                     { Family::Separation, QByteArray(), false }, { Family::DeviceN, QByteArray(), false }, { Family::Pattern, QByteArray(), false },
                                                                     { Family::ICCBased, QByteArray("GRAY"), true }, { Family::ICCBased, QByteArray("RGB "), true }, { Family::ICCBased, QByteArray("CMYK"), true },
                                                                     { Family::ICCBased, QByteArray("Lab "), false }, { Family::ICCBased, QByteArray("Luv "), false }, { Family::ICCBased, QByteArray("HSV "), false },
                                                                     { Family::ICCBased, QByteArray("XYZ "), false }, { Family::ICCBased, QByteArray(), false },
                                                                     { Family::Lab, QByteArray("RGB "), false } };
    for (const auto& [family, profileSpace, isBlendSpace] : rows)
    {
        PDFContentColorSpace space;
        space.family = family;
        space.profileSpace = profileSpace;
        QCOMPARE(space.isBlendSpace(), isBlendSpace);
        QCOMPARE(PDFContentColorConverter::isTarget(space), isBlendSpace);
    }

    // The resolver reads the signature from the profile of the document: /I1 has RGB data, /I2 L*a*b* data (both
    // /N 3 - ISO 32000-2, 8.6.5.5 allows both for three components)
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({
            { "I1", addIcc(builder, 3, "RGB data") },
            { "I2", addIcc(builder, 3, "Lab data", { }, "Lab ") } }));
        return resources;
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    const PDFContentColorSpace rgbData = fixture.space(key, "I1");
    const PDFContentColorSpace labData = fixture.space(key, "I2");
    QCOMPARE(rgbData.family, Family::ICCBased);
    QCOMPARE(labData.family, Family::ICCBased);
    QCOMPARE(rgbData.profileSpace, QByteArray("RGB "));
    QCOMPARE(labData.profileSpace, QByteArray("Lab "));
    QVERIFY(rgbData.isBlendSpace() && PDFContentColorConverter::isTarget(rgbData));
    QVERIFY(!labData.isBlendSpace() && !PDFContentColorConverter::isTarget(labData));

    // A color is still SET in the space of the L*a*b* profile (it is a color space of 8.6.5.5), but nothing is
    // converted into it
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path) }, color(labData, { 0.5, 0.5, 0.5 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q /I2 cs 0.5 0.5 0.5 scn 0 0 10 10 re f Q"));
    QVERIFY(!fixture.execute(Commands::createConvertColor({ fixture.node(key, Kind::Path) }, labData, true, false), &errorText));
    QCOMPARE(errorText, QStringLiteral("A color cannot be converted into this color space."));
}

void ContentColorTest::emptyListHasDeviceSpaces()
{
    // The menu of a paint row always begins with the three device spaces, in this order; a session, which has loaded
    // nothing, and a document without /ColorSpace resources offer nothing else
    const PDFContentColorSpaceList list = PDFContentColorSpaces::list(nullptr);
    QCOMPARE(list.device.size(), size_t(3));
    QCOMPARE(list.device[0].deviceSpace, QByteArray("DeviceGray"));
    QCOMPARE(list.device[1].deviceSpace, QByteArray("DeviceRGB"));
    QCOMPARE(list.device[2].deviceSpace, QByteArray("DeviceCMYK"));
    QVERIFY(list.profiles.empty());
    QVERIFY(list.spots.empty());
    QVERIFY(!list.isTruncated);

    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", &Documents::createNoResources));
    QVERIFY(fixture.page().isValid());
    const PDFContentColorSpaceList loaded = PDFContentColorSpaces::list(fixture.session());
    QCOMPARE(loaded.device.size(), size_t(3));
    QVERIFY(loaded.profiles.empty());
    QVERIFY(loaded.spots.empty());
}

void ContentColorTest::resolveLab()
{
    // ISO 32000-2, 8.6.5.4: L* 0 ... 100, a* and b* by /Range [amin amax bmin bmax] (default -100 100 -100 100); the
    // initial color (0, 0, 0) clamped into the ranges; Lab is never shown as percent
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        Q_UNUSED(builder);
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({
            { "LR", Documents::createArrayObject({ PDFObject::createName("Lab"), Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) },
                                                                                                                     { "Range", Documents::createIntegerArrayObject({ -128, 127, -128, 127 }) } }) }) },
            { "LD", Documents::createArrayObject({ PDFObject::createName("Lab"), whitePoint() }) },
            { "LW", Documents::createArrayObject({ PDFObject::createName("Lab"), Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) },
                                                                                                                     { "Range", Documents::createIntegerArrayObject({ -20, 20, 127, -128 }) } }) }) },
            { "LN", Documents::createArrayObject({ PDFObject::createName("Lab"), Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) }, { "Range", Documents::createArrayObject({ PDFObject::createName("X"), PDFObject::createInteger(50), PDFObject::createInteger(-50), PDFObject::createInteger(50) }) } }) }) },
            { "LL", Documents::createArrayObject({ PDFObject::createName("Lab"), Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) }, { "Range", Documents::createIntegerArrayObject({ -50, 50, -50, 50, 0, 1 }) } }) }) },
            { "LP", Documents::createArrayObject({ PDFObject::createName("Lab"), Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) },
                                                                                                                     { "Range", Documents::createIntegerArrayObject({ 10, 20, -30, -5 }) } }) }) } }));
        return resources;
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    const PDFContentColorSpace ranged = fixture.space(key, "LR");
    QCOMPARE(ranged.family, Family::Lab);
    QCOMPARE(ranged.getComponentCount(), size_t(3));
    const std::vector<std::pair<PDFReal, PDFReal>> rangedExpected = { { 0.0, 100.0 }, { -128.0, 127.0 }, { -128.0, 127.0 } };
    for (size_t i = 0; i < 3; ++i)
    {
        QCOMPARE(ranged.components[i].minimum, rangedExpected[i].first);
        QCOMPARE(ranged.components[i].maximum, rangedExpected[i].second);
        QVERIFY(!ranged.components[i].isPercent);
        QCOMPARE(ranged.components[i].initial, 0.0);
    }
    QCOMPARE(ranged.object.isArray(), true);

    // Without a range, and with one that is not valid: a maximum is before its minimum, an item is not a number, the array is longer
    for (const char* name : { "LD", "LW", "LN", "LL" })
    {
        const PDFContentColorSpace defaulted = fixture.space(key, name);
        QCOMPARE(defaulted.getComponentCount(), size_t(3));
        QCOMPARE(defaulted.components[1].minimum, -100.0);
        QCOMPARE(defaulted.components[1].maximum, 100.0);
        QCOMPARE(defaulted.components[2].minimum, -100.0);
        QCOMPARE(defaulted.components[2].maximum, 100.0);
    }

    // A range without 0: the initial a* is 10 (0 clamped into 10 ... 20), b* is -5 (0 clamped into -30 ... -5)
    const PDFContentColor initial = PDFContentColor::createInitial(fixture.space(key, "LP"));
    QCOMPARE(initial.components, std::vector<PDFReal>({ 0.0, 10.0, -5.0 }));
}

void ContentColorTest::resolveIccRange()
{
    // ISO 32000-2, 8.6.5.5: /N components, each in its /Range (default 0 ... 1); percent only for 0 ... 1; the
    // initial color 0 clamped into each range
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({
            { "I1", addIcc(builder, 3, "ranged", { 0, 1, -1, 1, 0, 2 }) },
            { "I2", addIcc(builder, 3, "shifted", { 0.5, 1, 0, 1, 0, 1 }) },
            { "I3", addIcc(builder, 3, "Lab", { }, "Lab ") },
            { "I4", addIcc(builder, 3, "Lab with a part", { 0, 1, -20, 20, 5, 30 }, "Lab ") },
            { "I5", addIcc(builder, 3, "Lab with a wrong range", { 0, 1 }, "Lab ") },
            { "I6", addIcc(builder, 3, "Lab with a wrong order", { 100, 0, 127, -128, 127, -128 }, "Lab ") },
            { "I7", addIccWithRange(builder, 3, "Lab with a name", Documents::createArrayObject({ PDFObject::createInteger(0), PDFObject::createInteger(100), PDFObject::createName("X"), PDFObject::createInteger(50), PDFObject::createInteger(-50), PDFObject::createInteger(50) }), "Lab ") },
            { "I8", addIcc(builder, 3, "Lab with a longer range", { 0, 100, -50, 50, -50, 50, 0, 1 }, "Lab ") } }));
        return resources;
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    const PDFContentColorSpace first = fixture.space(key, "I1");
    QCOMPARE(first.family, Family::ICCBased);
    QCOMPARE(first.baseFamily, Family::DeviceRGB);
    QCOMPARE(first.getComponentCount(), size_t(3));
    QCOMPARE(first.components[0].minimum, 0.0);
    QCOMPARE(first.components[0].maximum, 1.0);
    QCOMPARE(first.components[1].minimum, -1.0);
    QCOMPARE(first.components[1].maximum, 1.0);
    QCOMPARE(first.components[2].minimum, 0.0);
    QCOMPARE(first.components[2].maximum, 2.0);
    QVERIFY(first.components[0].isPercent);
    QVERIFY(!first.components[1].isPercent);
    QVERIFY(!first.components[2].isPercent);
    QCOMPARE(PDFContentColor::createInitial(first).components, std::vector<PDFReal>({ 0.0, 0.0, 0.0 }));

    const PDFContentColorSpace second = fixture.space(key, "I2");
    QCOMPARE(PDFContentColor::createInitial(second).components, std::vector<PDFReal>({ 0.5, 0.0, 0.0 }));

    // The ranges of L*a*b* (Table 68) without a valid /Range; the components are never percents
    struct Case
    {
        QByteArray name;
        std::vector<PDFReal> ranges;
        std::vector<PDFReal> initial;
    };
    const std::vector<Case> cases = { { "I3", { 0, 100, -128, 127, -128, 127 }, { 0, 0, 0 } }, { "I4", { 0, 1, -20, 20, 5, 30 }, { 0, 0, 5 } }, { "I5", { 0, 100, -128, 127, -128, 127 }, { 0, 0, 0 } },
                                      { "I6", { 0, 100, -128, 127, -128, 127 }, { 0, 0, 0 } },
                                      { "I7", { 0, 100, -128, 127, -128, 127 }, { 0, 0, 0 } }, { "I8", { 0, 100, -128, 127, -128, 127 }, { 0, 0, 0 } } };
    const std::vector<QString> names = { "L*", "a*", "b*" };
    for (const Case& testCase : cases)
    {
        const PDFContentColorSpace space = fixture.space(key, testCase.name);
        QCOMPARE(space.getComponentCount(), size_t(3));
        QCOMPARE(PDFContentColor::createInitial(space).components, testCase.initial);
        for (size_t i = 0; i < names.size(); ++i)
        {
            QCOMPARE(space.components[i].name, names[i]);
            QCOMPARE(space.components[i].minimum, testCase.ranges[2 * i]);
            QCOMPARE(space.components[i].maximum, testCase.ranges[2 * i + 1]);
            QVERIFY(!space.components[i].isPercent);
        }
    }
}

void ContentColorTest::resolveIccLabel()
{
    // The row of the menu: the description of the profile (the tag 'desc' of ICC.1), else "ICC profile (N components)"
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({
            { "I1", addIcc(builder, 4, "Coated FOGRA39") },
            { "I2", addIcc(builder, 1, QByteArray()) } }));
        return resources;
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    const PDFContentColorSpace described = fixture.space(key, "I1");
    QCOMPARE(described.label, QStringLiteral("Coated FOGRA39"));
    QCOMPARE(described.baseFamily, Family::DeviceCMYK);
    QCOMPARE(described.getComponentCount(), size_t(4));

    const PDFContentColorSpace anonymous = fixture.space(key, "I2");
    // (The core has no translation loaded in the test: the plural form of the source text stays)
    QCOMPARE(anonymous.label, QStringLiteral("ICC profile (1 component(s))"));
    QCOMPARE(anonymous.baseFamily, Family::DeviceGray);
}

void ContentColorTest::resolveIndexed()
{
    // ISO 32000-2, 8.6.6.3: one integer component 0 ... hival; a component is rounded to the nearest integer, then
    // clamped (1.6 -> 2, 7 -> 3, -1 -> 0)
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    const PDFContentColorSpace space = fixture.space(key, "CS3");
    QCOMPARE(space.family, Family::Indexed);
    QCOMPARE(space.getComponentCount(), size_t(1));
    QCOMPARE(space.components[0].minimum, 0.0);
    QCOMPARE(space.components[0].maximum, 3.0);
    QVERIFY(space.components[0].isInteger);
    QVERIFY(!space.components[0].isPercent);
    QCOMPARE(space.maximumIndex, PDFInteger(3));
    QCOMPARE(space.baseFamily, Family::DeviceRGB);

    for (const auto& [input, output] : std::vector<std::pair<PDFReal, PDFReal>>{ { 1.6, 2.0 }, { 7.0, 3.0 }, { -1.0, 0.0 } })
    {
        PDFContentColor value = color(space, { input });
        QString errorText;
        QVERIFY2(PDFContentColorSpaces::check(&value, &errorText), qPrintable(errorText));
        QCOMPARE(value.components, std::vector<PDFReal>({ output }));
    }
}

void ContentColorTest::resolveSeparation()
{
    // ISO 32000-2, 8.6.6.4: one tint 0 ... 1, the initial tint 1.0; the colorant is the label; /None and /All are told
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        Q_UNUSED(builder);
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({
            { "SP", separation("PANTONE 286 C") }, { "SN", separation("None") }, { "SA", separation("All") } }));
        return resources;
    }));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    const PDFContentColorSpace space = fixture.space(key, "SP");
    QCOMPARE(space.family, Family::Separation);
    QCOMPARE(space.getComponentCount(), size_t(1));
    QCOMPARE(space.label, QStringLiteral("PANTONE 286 C"));
    QCOMPARE(space.colorant, QByteArray("PANTONE 286 C"));
    QCOMPARE(space.baseFamily, Family::DeviceCMYK);
    QCOMPARE(space.components[0].initial, 1.0);
    QVERIFY(space.components[0].isPercent);
    QVERIFY(!space.isNone);
    QVERIFY(!space.isAll);
    QCOMPARE(PDFContentColor::createInitial(space).components, std::vector<PDFReal>({ 1.0 }));

    QVERIFY(fixture.space(key, "SN").isNone);
    QVERIFY(fixture.space(key, "SA").isAll);
}

void ContentColorTest::resolveDeviceN()
{
    // ISO 32000-2, 8.6.6.5: one tint per colorant, named by the colorant, the initial tints 1.0
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    QVERIFY(key.isValid());

    const PDFContentColorSpace space = fixture.space(key, "CS4");
    QCOMPARE(space.family, Family::DeviceN);
    QCOMPARE(space.getComponentCount(), size_t(2));
    QCOMPARE(space.components[0].name, QStringLiteral("Cyan"));
    QCOMPARE(space.components[1].name, QStringLiteral("Orange"));
    QCOMPARE(space.label, QStringLiteral("Cyan, Orange"));
    QCOMPARE(space.baseFamily, Family::DeviceCMYK);
    QCOMPARE(PDFContentColor::createInitial(space).components, std::vector<PDFReal>({ 1.0, 1.0 }));
}

void ContentColorTest::resolveColorantLimit_data()
{
    QTest::addColumn<int>("count");
    QTest::newRow("31") << 31;
    QTest::newRow("32") << 32;
    QTest::newRow("33") << 33;
}

void ContentColorTest::resolveColorantLimit()
{
    // A color has at most 32 components (PDFColor): a space with more colorants cannot be read, also inside of another space
    QFETCH(int, count);

    std::vector<PDFObject> names;
    std::vector<PDFReal> domain;
    QByteArray program = "{";
    for (int i = 0; i < count; ++i)
    {
        names.push_back(PDFObject::createName("C" + QByteArray::number(i)));
        domain.push_back(0.0);
        domain.push_back(1.0);
        program += i > 0 ? " pop" : "";
    }

    PDFObject deviceN;
    const PDFDocument document = Documents::createDocument("0 0 10 10 re f", [&](PDFDocumentBuilder* builder)
    {
        const PDFObject function = Documents::addStreamObject(builder, { { "FunctionType", PDFObject::createInteger(4) },
                                                                        { "Domain", Documents::createNumberArrayObject(domain) },
                                                                        { "Range", Documents::createNumberArrayObject({ 0.0, 1.0 }) } }, program + " }");
        deviceN = Documents::createArrayObject({ PDFObject::createName("DeviceN"), Documents::createArrayObject(names), PDFObject::createName("DeviceGray"), function });
        return PDFDictionaryBuilder();
    });
    ContentColorFixture fixture(document);
    QVERIFY(fixture.page().isValid());

    const PDFObject indexed = Documents::createArrayObject({ PDFObject::createName("Indexed"), deviceN, PDFObject::createInteger(0), PDFObject::createString(QByteArray(count, '\x00')) });
    QString errorText;
    const std::optional<PDFContentColorSpace> space = PDFContentColorSpaces::resolve(fixture.session(), deviceN, &errorText);
    QCOMPARE(PDFContentColorSpaces::resolve(fixture.session(), indexed, nullptr).has_value(), count <= 32);
    QCOMPARE(space.has_value(), count <= 32);
    if (!space)
    {
        QCOMPARE(errorText, QStringLiteral("The color space cannot be read."));
        return;
    }

    // The gray is the first tint, all other ones are arbitrary
    PDFContentColor color = PDFContentColor::createInitial(*space);
    QCOMPARE(color.components, std::vector<PDFReal>(size_t(count), 1.0));
    color.components.front() = 0.0;
    const QColor displayColor = PDFContentColorSpaces::getDisplayColor(fixture.session(), color, RenderingIntent::RelativeColorimetric);
    QCOMPARE(displayColor.rgb(), qRgb(0, 0, 0));
    color.components.push_back(1.0);
    QVERIFY(!PDFContentColorSpaces::getDisplayColor(fixture.session(), color, RenderingIntent::RelativeColorimetric).isValid());
}

void ContentColorTest::resolveRefusals()
{
    // Not a color space: a number, a dictionary, [/Foo], an Indexed array, which names itself as its base (its depth
    // goes beyond COLOR_SPACE_MAX_LEVEL_OF_RECURSION)
    PDFObjectReference selfReference;
    const PDFDocument document = Documents::createDocument("0 0 10 10 re f", [&selfReference](PDFDocumentBuilder* builder)
    {
        selfReference = builder->addObject(PDFObject());
        builder->setObject(selfReference, Documents::createArrayObject({ PDFObject::createName("Indexed"), PDFObject::createReference(selfReference),
                                                                         PDFObject::createInteger(1), PDFObject::createString(QByteArray("\x00\xFF", 2)) }));
        return PDFDictionaryBuilder();
    });
    ContentColorFixture fixture(document);
    QVERIFY(fixture.page().isValid());

    const std::vector<PDFObject> refused = { PDFObject::createInteger(5),
                                             Documents::createDictionaryObject({ { "N", PDFObject::createInteger(3) } }),
                                             Documents::createArrayObject({ PDFObject::createName("Foo") }),
                                             PDFObject::createName("Foo"),
                                             PDFObject::createReference(selfReference) };
    for (const PDFObject& object : refused)
    {
        QString errorText;
        QVERIFY(!PDFContentColorSpaces::resolve(fixture.session(), object, &errorText).has_value());
        QCOMPARE(errorText, QStringLiteral("The color space cannot be read."));
    }
}

void ContentColorTest::checkClamps()
{
    // ISO 32000-2, 8.6.4 - 8.6.5: a component out of its range is the nearest value of the range
    PDFContentColor rgb = deviceColor(Family::DeviceRGB, { 1.5, -0.2, 0.5 });
    QString errorText;
    QVERIFY(PDFContentColorSpaces::check(&rgb, &errorText));
    QCOMPARE(rgb.components, std::vector<PDFReal>({ 1.0, 0.0, 0.5 }));

    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    QVERIFY(key.isValid());
    PDFContentColor lab = color(fixture.space(key, "CS2"), { 120.0, -200.0, 50.0 });
    QVERIFY(PDFContentColorSpaces::check(&lab, &errorText));
    QCOMPARE(lab.components, std::vector<PDFReal>({ 100.0, -100.0, 50.0 }));

    PDFContentColor shortColor = deviceColor(Family::DeviceRGB, { 0.5, 0.5 });
    QVERIFY(!PDFContentColorSpaces::check(&shortColor, &errorText));
    QCOMPARE(errorText, QStringLiteral("A color of the space DeviceRGB has 3 components, 2 were given."));

    // FX28 (L4): the singular forms - DeviceGray has one component; one value given to DeviceRGB
    PDFContentColor longGray = deviceColor(Family::DeviceGray, { 0.5, 0.5, 0.5 });
    QVERIFY(!PDFContentColorSpaces::check(&longGray, &errorText));
    QCOMPARE(errorText, QStringLiteral("A color of the space DeviceGray has 1 component, 3 were given."));
    PDFContentColor oneValue = deviceColor(Family::DeviceRGB, { 0.5 });
    QVERIFY(!PDFContentColorSpaces::check(&oneValue, &errorText));
    QCOMPARE(errorText, QStringLiteral("A color of the space DeviceRGB has 3 components, 1 was given."));

    PDFContentColor notANumber = deviceColor(Family::DeviceGray, { std::nan("") });
    QVERIFY(!PDFContentColorSpaces::check(&notANumber, &errorText));
    QCOMPARE(errorText, QStringLiteral("A color component is not a number."));
}

void ContentColorTest::listOrder()
{
    // /CS0 9 0 R ("B profile"), /CS1 8 0 R ("A profile"), /CS2 [/Separation /Spot], /CS3 [/Indexed], /CS4 8 0 R again,
    // /DefaultRGB 9 0 R again: the list is the device spaces, "A profile" (once), "B profile" (once), "Spot"; no Indexed
    PDFObjectReference first;
    PDFObjectReference second;
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", [&first, &second](PDFDocumentBuilder* builder)
    {
        const PDFObject a = addIcc(builder, 3, "A profile");
        const PDFObject b = addIcc(builder, 3, "B profile");
        first = a.getReference();
        second = b.getReference();
        const QByteArray table("\x00\x00\x00\xFF\xFF\xFF", 6);
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({
            { "CS0", b }, { "CS1", a }, { "CS2", separation("Spot") },
            { "CS3", Documents::createArrayObject({ PDFObject::createName("Indexed"), PDFObject::createName("DeviceRGB"), PDFObject::createInteger(1), PDFObject::createString(table) }) },
            { "CS4", a }, { "DefaultRGB", b } }));
        return resources;
    }));
    QVERIFY(fixture.page().isValid());

    const PDFContentColorSpaceList list = PDFContentColorSpaces::list(fixture.session());
    QCOMPARE(list.device.size(), size_t(3));
    QCOMPARE(list.profiles.size(), size_t(2));
    QCOMPARE(list.profiles[0].label, QStringLiteral("A profile"));
    QCOMPARE(list.profiles[0].object, PDFObject::createReference(first));
    QCOMPARE(list.profiles[1].label, QStringLiteral("B profile"));
    QCOMPARE(list.profiles[1].object, PDFObject::createReference(second));
    QCOMPARE(list.spots.size(), size_t(1));
    QCOMPARE(list.spots[0].label, QStringLiteral("Spot"));
    QVERIFY(!list.isTruncated);
}

void ContentColorTest::listBound()
{
    // MAXIMUM_LISTED_SPACES + 5 Separation spaces: MAXIMUM_LISTED_SPACES listed, the list says it is truncated
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        Q_UNUSED(builder);
        Documents::DictionaryEntries entries;
        for (size_t i = 0; i < PDFContentColorSpaces::MAXIMUM_LISTED_SPACES + 5; ++i)
        {
            const QByteArray name = QByteArray("S") + QByteArray::number(qulonglong(i)).rightJustified(4, '0');
            entries.emplace_back(name, separation(name));
        }
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject(std::move(entries)));
        return resources;
    }));
    QVERIFY(fixture.page().isValid());

    const PDFContentColorSpaceList list = PDFContentColorSpaces::list(fixture.session());
    QCOMPARE(list.spots.size(), PDFContentColorSpaces::MAXIMUM_LISTED_SPACES);
    QVERIFY(list.isTruncated);
}

void ContentColorTest::listOnlyLoaded()
{
    // The spaces of the loaded containers only (QE.9): page 1 has the profile, page 2 none
    PDFObjectReference icc;
    ContentColorFixture fixture(twoPageDocument("0 0 10 10 re f", "0 0 10 10 re f", &icc));
    QVERIFY(fixture.page(1).isValid());
    QVERIFY(PDFContentColorSpaces::list(fixture.session()).profiles.empty());

    QVERIFY(fixture.page(0).isValid());
    const PDFContentColorSpaceList list = PDFContentColorSpaces::list(fixture.session());
    QCOMPARE(list.profiles.size(), size_t(1));
    QCOMPARE(list.profiles[0].object, PDFObject::createReference(icc));
}

void ContentColorTest::writtenByReference()
{
    // A space listed from page 1 for a path of page 2: the resources of page 2 get one new entry, whose value is the
    // same reference; the document gets no new object; the content names it by cs ... scn (ISO 32000-2, 8.6.8)
    PDFObjectReference icc;
    ContentColorFixture fixture(twoPageDocument("0 0 10 10 re f", "0 0 10 10 re f", &icc));
    QVERIFY(fixture.page(0).isValid());
    const Key second = fixture.page(1);
    QVERIFY(second.isValid());

    const PDFContentColorSpaceList list = PDFContentColorSpaces::list(fixture.session());
    QCOMPARE(list.profiles.size(), size_t(1));
    const PDFContentCommandPointer command = Commands::createSetColor({ fixture.node(second, Kind::Path) }, color(list.profiles[0], { 0.25, 0.5, 0.75 }), std::nullopt);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QVERIFY(command->getNewObjects().empty());

    const std::vector<PDFContentResources::Entry> added = fixture.added(second, PDFContentResourceCategory::ColorSpace);
    QCOMPARE(added.size(), size_t(1));
    QCOMPARE(added[0].object, PDFObject::createReference(icc));
    QCOMPARE(fixture.written(second), Documents::tokens("q /" + added[0].name + " cs 0.25 0.5 0.75 scn 0 0 10 10 re f Q"));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 1: SetColor
// ---------------------------------------------------------------------------------------------------------------------

void ContentColorTest::setColorDevice()
{
    // A device color is written by its operator (8.6.8: k), the resources stay as they were
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path) }, deviceColor(Family::DeviceCMYK, { 0.1, 0.2, 0.3, 0.4 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("q 0.1 0.2 0.3 0.4 k 0 0 10 10 re f Q"));
    QVERIFY(fixture.added(key, PDFContentResourceCategory::ColorSpace).empty());
}

void ContentColorTest::setColorIcc()
{
    // A space of the document by its name of the resources: "/CS0 cs ... scn", no entry added
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path) }, color(fixture.space(key, "CS0"), { 0.25, 0.5, 0.75 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q /CS0 cs 0.25 0.5 0.75 scn 0 0 10 10 re f Q"));
    QVERIFY(fixture.added(key, PDFContentResourceCategory::ColorSpace).empty());
}

void ContentColorTest::setColorStroke()
{
    ContentColorFixture fixture(colorDocument("0 0 10 10 re S"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path) }, std::nullopt, color(fixture.space(key, "CS0"), { 0.25, 0.5, 0.75 })), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q /CS0 CS 0.25 0.5 0.75 SCN 0 0 10 10 re S Q"));
}

void ContentColorTest::setColorSeparation()
{
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path) }, color(fixture.space(key, "CS1"), { 0.5 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q /CS1 cs 0.5 scn 0 0 10 10 re f Q"));
}

void ContentColorTest::setColorLab()
{
    // Lab components in their own ranges (never 0 ... 1): (50, -20, 30) as it is, (150, 0, 0) clamped to (100, 0, 0)
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f 20 0 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentColorSpace lab = fixture.space(key, "CS2");
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path, 0) }, color(lab, { 50.0, -20.0, 30.0 }), std::nullopt), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path, 1) }, color(lab, { 150.0, 0.0, 0.0 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q /CS2 cs 50 -20 30 scn 0 0 10 10 re f Q q /CS2 cs 100 0 0 scn 20 0 10 10 re f Q"));
}

void ContentColorTest::setColorIndexed()
{
    // An object in an Indexed space gets another index: 2.4 is written as 2 (8.6.6.3)
    ContentColorFixture fixture(colorDocument("/CS3 cs 1 scn 0 0 10 10 re f"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::Path) }, color(fixture.space(key, "CS3"), { 2.4 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("/CS3 cs 1 scn q /CS3 cs 2 scn 0 0 10 10 re f Q"));
}

void ContentColorTest::setColorText()
{
    // A text object: the wrap stands around BT ... ET; the font set inside of the text reaches the content after it
    // (the text state is a part of the graphics state, ISO 32000-2, 9.3.1), so R-3 sets it again behind the wrap
    ContentColorFixture fixture(colorDocument("BT /F1 12 Tf (A) Tj ET"));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ fixture.node(key, Kind::TextObject) }, deviceColor(Family::DeviceRGB, { 1.0, 0.0, 0.0 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q 1 0 0 rg BT /F1 12 Tf (A) Tj ET Q /F1 12 Tf"));
}

void ContentColorTest::setColorSkips()
{
    // An image of the selection is skipped (8.9.6.2: also a stencil mask keeps its color), the path is colored; an
    // image alone is refused
    const QByteArray content("0 0 10 10 re f q 10 0 0 10 0 0 cm /Im1 Do Q");
    ContentColorFixture fixture(colorDocument(content));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    const PDFContentNodeReference image = fixture.node(key, Kind::Image);
    QVERIFY(image.isValid());

    QString errorText;
    QVERIFY(!fixture.execute(Commands::createSetColor({ image }, deviceColor(Family::DeviceGray, { 0.5 }), std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("None of the selected objects has a fill or a stroke color."));
    QCOMPARE(fixture.written(key), Documents::tokens(content));

    QVERIFY2(fixture.execute(Commands::createSetColor({ path, image }, deviceColor(Family::DeviceGray, { 0.5 }), std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q 0.5 g 0 0 10 10 re f Q q 10 0 0 10 0 0 cm /Im1 Do Q"));
}

void ContentColorTest::setColorRefusals()
{
    // A pattern value; a node of an uncolored pattern cell (8.7.3.3); two components for a profile of /N 3: refused
    // with the texts of the contract, the model unchanged
    References references;
    const QByteArray content("0 0 10 10 re f /CS6 cs 0 0 1 /PU scn 20 0 10 10 re f");
    ContentColorFixture fixture(colorDocument(content, &references));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    QString errorText;

    PDFContentColor pattern;
    pattern.space = fixture.space(key, "CS6");
    QCOMPARE(pattern.space.family, Family::Pattern);
    pattern.components = { 0.0, 0.0, 0.0 };
    QVERIFY(!fixture.execute(Commands::createSetColor({ path }, pattern, std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("A pattern is set by the command Set Pattern Fill."));

    QVERIFY(!fixture.execute(Commands::createSetColor({ path }, color(fixture.space(key, "CS0"), { 0.25, 0.5 }), std::nullopt), &errorText));
    QCOMPARE(errorText, QStringLiteral("A color of the space B profile has 3 components, 2 were given."));
    QCOMPARE(fixture.written(key), Documents::tokens(content));

    const Key cell = Key::createPatternCell(references.uncoloredPattern);
    QVERIFY(fixture.loadContainer(cell));
    QVERIFY(fixture.session()->getContainer(cell)->isColorIgnored());
    QVERIFY(!fixture.execute(Commands::createSetColor({ fixture.node(cell, Kind::Path) }, deviceColor(Family::DeviceGray, { 0.5 }), std::nullopt), &errorText));
    // The ONE text of the one check of the engine (PDFContentCommandWork::checkUncoloredCells) - the commands of the
    // colors have no check and no text of their own
    const QString cellText = QStringLiteral("The cell of an uncolored pattern takes its color from the object that uses it; a color cannot be set inside of it.");
    QCOMPARE(errorText, cellText);
    QCOMPARE(fixture.written(cell), Documents::tokens("0 0 6 6 re f"));

    // ConvertColor of the node of the cell: the same check, the same text
    QVERIFY(!fixture.execute(Commands::createConvertColor({ fixture.node(cell, Kind::Path) }, PDFContentColorSpace::createDevice(Family::DeviceCMYK), true, false), &errorText));
    QCOMPARE(errorText, cellText);
    QCOMPARE(fixture.written(cell), Documents::tokens("0 0 6 6 re f"));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));
}

void ContentColorTest::setColorUnchanged()
{
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetColor({ path }, color(fixture.space(key, "CS0"), { 0.25, 0.5, 0.75 }), std::nullopt), &errorText), qPrintable(errorText));

    const PDFContentCommandPointer again = Commands::createSetColor({ path }, color(fixture.space(key, "CS0"), { 0.25, 0.5, 0.75 }), std::nullopt);
    QVERIFY(!fixture.execute(again, &errorText));
    QVERIFY(again->isRefusedAsUnchanged());
}

void ContentColorTest::setColorUndoRedoJson()
{
    const QByteArray content("0 0 10 10 re f");
    const PDFDocument document = colorDocument(content);
    ContentColorFixture fixture(document);
    const Key key = fixture.page();
    const PDFContentCommandPointer command = Commands::createSetColor({ fixture.node(key, Kind::Path) }, color(fixture.space(key, "CS1"), { 0.5 }), deviceColor(Family::DeviceGray, { 0.25 }));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const QByteArray expected = Documents::tokens("q 0.25 G /CS1 cs 0.5 scn 0 0 10 10 re f Q");
    QCOMPARE(fixture.written(key), expected);

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), Documents::tokens(content));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), expected);

    // The JSON names the space by the name of the resources of the document
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value(QStringLiteral("type")).toString(), QStringLiteral("set_color"));
    QCOMPARE(json.value(QStringLiteral("fill")).toObject().value(QStringLiteral("space")).toString(), QStringLiteral("/CS1"));
    QVERIFY(!json.value(QStringLiteral("fill")).toObject().contains(QStringLiteral("spaceOf")));
    QCOMPARE(json.value(QStringLiteral("stroke")).toObject().value(QStringLiteral("space")).toString(), QStringLiteral("DeviceGray"));
    QCOMPARE(replay(document, json, key), expected);
}

void ContentColorTest::setColorJsonSpaceOf()
{
    // A path of the form /Fm1 (its own /Resources without /ColorSpace) colored with the profile of the page: the
    // JSON names the space by the page ("spaceOf": a node of the page); a fresh session writes the same content
    References references;
    const PDFDocument document = colorDocument("/Fm1 Do", &references);
    ContentColorFixture fixture(document);
    const Key page = fixture.page();
    const Key form = Key::createForm(references.form);
    QVERIFY(fixture.loadContainer(form));

    const PDFContentCommandPointer command = Commands::createSetColor({ fixture.node(form, Kind::Path) }, color(fixture.space(page, "CS0"), { 0.25, 0.5, 0.75 }), std::nullopt);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const QByteArray expected = fixture.written(form);
    const std::vector<PDFContentResources::Entry> added = fixture.added(form, PDFContentResourceCategory::ColorSpace);
    QCOMPARE(added.size(), size_t(1));
    QCOMPARE(added[0].object, PDFObject::createReference(references.icc));
    QCOMPARE(expected, Documents::tokens("q /" + added[0].name + " cs 0.25 0.5 0.75 scn 0 0 10 10 re f Q"));

    const QJsonObject fill = command->toJson().value(QStringLiteral("fill")).toObject();
    QCOMPARE(fill.value(QStringLiteral("space")).toString(), QStringLiteral("/CS0"));
    QVERIFY(fill.value(QStringLiteral("spaceOf")).toString().startsWith(QStringLiteral("p1:")));
    QCOMPARE(replay(document, command->toJson(), form, { form }), expected);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 2: ConvertColor
// ---------------------------------------------------------------------------------------------------------------------

void ContentColorTest::convertDeviceByFormulas()
{
    // ISO 32000-2, 10.4.2 with BG(k) = UCR(k) = k, by hand (the generic color management converts nothing):
    //   gray 0.25 -> RGB (0.25, 0.25, 0.25), CMYK (0, 0, 0, 0.75)
    //   RGB (0.2, 0.4, 0.6) -> gray 0.3 x 0.2 + 0.59 x 0.4 + 0.11 x 0.6 = 0.362; CMYK: c' m' y' = 0.8 0.6 0.4, k = 0.4,
    //   (0.4, 0.2, 0, 0.4)
    //   CMYK (0.1, 0.2, 0.3, 0.4) -> RGB (1 - 0.5, 1 - 0.6, 1 - 0.7) = (0.5, 0.4, 0.3); gray 1 - (0.03 + 0.118 + 0.033
    //   + 0.4) = 0.419
    //   CMYK (0.5, 0.5, 0.5, 0.8) -> RGB (0, 0, 0): the minimum with 1
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", &Documents::createNoResources));
    QVERIFY(fixture.page().isValid());

    struct Row
    {
        Family source;
        std::vector<PDFReal> input;
        Family target;
        std::vector<PDFReal> output;
    };
    const std::vector<Row> rows = { { Family::DeviceGray, { 0.25 }, Family::DeviceRGB, { 0.25, 0.25, 0.25 } },
                                    { Family::DeviceGray, { 0.25 }, Family::DeviceCMYK, { 0.0, 0.0, 0.0, 0.75 } },
                                    { Family::DeviceRGB, { 0.2, 0.4, 0.6 }, Family::DeviceGray, { 0.362 } },
                                    { Family::DeviceRGB, { 0.2, 0.4, 0.6 }, Family::DeviceCMYK, { 0.4, 0.2, 0.0, 0.4 } },
                                    { Family::DeviceCMYK, { 0.1, 0.2, 0.3, 0.4 }, Family::DeviceRGB, { 0.5, 0.4, 0.3 } },
                                    { Family::DeviceCMYK, { 0.1, 0.2, 0.3, 0.4 }, Family::DeviceGray, { 0.419 } },
                                    { Family::DeviceCMYK, { 0.5, 0.5, 0.5, 0.8 }, Family::DeviceRGB, { 0.0, 0.0, 0.0 } },
                                    // Rounded to CONVERTED_DECIMALS = 4 decimals, half away from zero: 0.123456 -> 0.1235
                                    { Family::DeviceGray, { 0.123456 }, Family::DeviceRGB, { 0.1235, 0.1235, 0.1235 } } };
    for (const Row& row : rows)
    {
        QString errorText;
        const std::optional<PDFContentColor> result = PDFContentColorConverter::convert(fixture.session(), deviceColor(row.source, row.input),
                                                                                        PDFContentColorSpace::createDevice(row.target), RenderingIntent::RelativeColorimetric, &errorText);
        QVERIFY2(result.has_value(), qPrintable(errorText));
        QVERIFY(result->space.isEqual(PDFContentColorSpace::createDevice(row.target)));
        QVERIFY2(isSame(result->components, row.output), text(result->components).constData());
    }
}

void ContentColorTest::convertWritten()
{
    // The fill of "0.2 0.4 0.6 rg" to DeviceCMYK (0.4, 0.2, 0, 0.4): the path wrapped, the state run in front kept
    ContentColorFixture fixture(Documents::createDocument("0.2 0.4 0.6 rg 0 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    const PDFContentCommandPointer command = Commands::createConvertColor({ fixture.node(key, Kind::Path) }, PDFContentColorSpace::createDevice(Family::DeviceCMYK), true, false);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0.2 0.4 0.6 rg q 0.4 0.2 0 0.4 k 0 0 10 10 re f Q"));
    QCOMPARE(Commands::getConvertedCount(command), size_t(1));
    QCOMPARE(command->getText(), QStringLiteral("Convert Color of 1 Object(s)"));
}

void ContentColorTest::convertUsesSessionCms()
{
    // The color management of the session converts (the test one writes the input reversed and records the intent):
    // the CalRGB colors (0.1, 0.2, 0.3) - gamma 1 and the identity matrix, so XYZ = the components - become DeviceRGB
    // (0.3, 0.2, 0.1); the intent is the one of each object: none (the default RelativeColorimetric, ISO 32000-2,
    // 8.6.5.8), then Perceptual after "/Perceptual ri"
    std::shared_ptr<std::vector<RenderingIntent>> intents = std::make_shared<std::vector<RenderingIntent>>();
    ContentColorFixture fixture(colorDocument("/CS5 cs 0.1 0.2 0.3 scn 0 0 10 10 re f /Perceptual ri 20 0 10 10 re f"),
                                PDFCMSPointer(new ContentColorTestCms(ContentColorTestCms::Mode::Reverse, intents)));
    const Key key = fixture.page();
    const PDFContentCommandPointer command = Commands::createConvertColor({ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) },
                                                                          PDFContentColorSpace::createDevice(Family::DeviceRGB), true, false);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(*intents, std::vector<RenderingIntent>({ RenderingIntent::RelativeColorimetric, RenderingIntent::Perceptual }));
    QCOMPARE(fixture.written(key), QByteArray("/CS5 cs 0.1 0.2 0.3 scn q 0.3 0.2 0.1 rg 0 0 10 10 re f Q /Perceptual ri q 0.3 0.2 0.1 rg 20 0 10 10 re f Q"));
}

void ContentColorTest::convertIdentity()
{
    // A profile into a second profile object of the same bytes: the components stay (within 10^-4), the written space
    // is the second object
    PDFObjectReference second;
    ContentColorFixture fixture(Documents::createDocument("/I1 cs 0.25 0.5 0.75 scn 0 0 10 10 re f", [&second](PDFDocumentBuilder* builder)
    {
        const PDFObject secondProfile = addIcc(builder, 3, "same");
        second = secondProfile.getReference();
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "I1", addIcc(builder, 3, "same") }, { "I2", secondProfile } }));
        return resources;
    }), PDFCMSPointer(new ContentColorTestCms(ContentColorTestCms::Mode::Identity, std::make_shared<std::vector<RenderingIntent>>())));
    const Key key = fixture.page();
    const PDFContentColorSpace target = fixture.space(key, "I2");
    QCOMPARE(target.object, PDFObject::createReference(second));

    QString errorText;
    QVERIFY2(fixture.execute(Commands::createConvertColor({ fixture.node(key, Kind::Path) }, target, true, false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("/I1 cs 0.25 0.5 0.75 scn q /I2 cs 0.25 0.5 0.75 scn 0 0 10 10 re f Q"));
}

void ContentColorTest::convertPerObject()
{
    // Each object from its own space: gray 0.25 -> (0.25, 0.25, 0.25), CMYK (0.1, 0.2, 0.3, 0.4) -> (0.5, 0.4, 0.3)
    ContentColorFixture fixture(Documents::createDocument("0.25 g 0 0 10 10 re f 0.1 0.2 0.3 0.4 k 20 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createConvertColor({ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) },
                                                          PDFContentColorSpace::createDevice(Family::DeviceRGB), true, false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("0.25 g q 0.25 0.25 0.25 rg 0 0 10 10 re f Q 0.1 0.2 0.3 0.4 k q 0.5 0.4 0.3 rg 20 0 10 10 re f Q"));
}

void ContentColorTest::convertSkips()
{
    // A path in the target already, a path filled with a pattern and a gray path: only the gray path changes; the
    // first two alone are refused (nothing to convert), the first alone is refused as unchanged
    const QByteArray content("0 0 1 rg 0 0 10 10 re f /Pattern cs /P1 scn 20 0 10 10 re f 0.5 g 40 0 10 10 re f");
    ContentColorFixture fixture(Documents::createTilingPatternDocument(content));
    const Key key = fixture.page();
    const PDFContentNodeReference blue = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeReference pattern = fixture.node(key, Kind::Path, 1);
    const PDFContentNodeReference gray = fixture.node(key, Kind::Path, 2);
    const PDFContentColorSpace rgb = PDFContentColorSpace::createDevice(Family::DeviceRGB);
    QString errorText;

    const PDFContentCommandPointer both = Commands::createConvertColor({ blue, pattern }, rgb, true, false);
    QVERIFY(!fixture.execute(both, &errorText));
    QCOMPARE(errorText, QStringLiteral("None of the selected objects has a color, which can be converted."));
    QVERIFY(!both->isRefusedAsUnchanged());

    const PDFContentCommandPointer alone = Commands::createConvertColor({ blue }, rgb, true, false);
    QVERIFY(!fixture.execute(alone, &errorText));
    QVERIFY(alone->isRefusedAsUnchanged());
    QCOMPARE(fixture.written(key), Documents::tokens(content));

    const PDFContentCommandPointer all = Commands::createConvertColor({ blue, pattern, gray }, rgb, true, false);
    QVERIFY2(fixture.execute(all, &errorText), qPrintable(errorText));
    QCOMPARE(Commands::getConvertedCount(all), size_t(1));
    QCOMPARE(fixture.written(key), Documents::tokens("0 0 1 rg 0 0 10 10 re f /Pattern cs /P1 scn 20 0 10 10 re f 0.5 g q 0.5 0.5 0.5 rg 40 0 10 10 re f Q"));
}

void ContentColorTest::convertStrokeOnly()
{
    // The stroke only: (0, 0, 1) -> CMYK c' m' y' = 1 1 0, k = 0: (1, 1, 0, 0); the fill keeps its color
    ContentColorFixture fixture(Documents::createDocument("1 0 0 rg 0 0 1 RG 0 0 10 10 re B", &Documents::createNoResources));
    const Key key = fixture.page();
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createConvertColor({ fixture.node(key, Kind::Path) }, PDFContentColorSpace::createDevice(Family::DeviceCMYK), false, true), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), QByteArray("1 0 0 rg 0 0 1 RG q 1 1 0 0 K 0 0 10 10 re B Q"));
}

void ContentColorTest::convertRefusedTargets()
{
    // No target: Indexed, Lab, Separation, DeviceN, Pattern; a profile with the generic color management; CalRGB (the
    // old core cannot be given a Cal target - the state file of the package says why); the model unchanged
    const QByteArray content("0.5 g 0 0 10 10 re f");
    ContentColorFixture fixture(colorDocument(content));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);

    const std::vector<std::pair<QByteArray, QString>> rows = { { "CS3", QStringLiteral("A color cannot be converted into an indexed color space.") },
                                                               { "CS2", QStringLiteral("A color cannot be converted into this color space.") },
                                                               { "CS1", QStringLiteral("A color cannot be converted into this color space.") },
                                                               { "CS4", QStringLiteral("A color cannot be converted into this color space.") },
                                                               { "CS6", QStringLiteral("A color cannot be converted into this color space.") },
                                                               { "CS0", QStringLiteral("The color management is off: a color cannot be converted into an ICC profile.") },
                                                               { "CS5", QStringLiteral("A color cannot be converted into a CalGray or CalRGB color space.") } };
    for (const auto& [name, expected] : rows)
    {
        const PDFContentColorSpace target = fixture.space(key, name);
        QVERIFY2(target.isValid(), name.constData());
        QString errorText;
        QVERIFY2(!fixture.execute(Commands::createConvertColor({ path }, target, true, false), &errorText), name.constData());
        QCOMPARE(errorText, expected);
        QCOMPARE(fixture.written(key), Documents::tokens(content));
    }
}

void ContentColorTest::convertNonDeviceGeneric()
{
    // The generic color management: a Separation color (tint 1, alternate DeviceCMYK, x -> (0, x, x, 0)) is taken by
    // its color of the display, CMYK (0, 1, 1, 0) = the device red (1, 0, 0), then by 10.4.2: gray = 0.3
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f"));
    const Key key = fixture.page();
    QString errorText;
    const std::optional<PDFContentColor> result = PDFContentColorConverter::convert(fixture.session(), color(fixture.space(key, "CS1"), { 1.0 }),
                                                                                    PDFContentColorSpace::createDevice(Family::DeviceGray), RenderingIntent::RelativeColorimetric, &errorText);
    QVERIFY2(result.has_value(), qPrintable(errorText));
    QVERIFY2(isSame(result->components, { 0.3 }), text(result->components).constData());
}

void ContentColorTest::convertUndoRedoJson()
{
    const QByteArray content("0.25 g 0 0 10 10 re f");
    const PDFDocument document = colorDocument(content);
    ContentColorFixture fixture(document);
    const Key key = fixture.page();
    const PDFContentCommandPointer command = Commands::createConvertColor({ fixture.node(key, Kind::Path) }, PDFContentColorSpace::createDevice(Family::DeviceCMYK), true, true);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    // The path is only filled: its stroke color is no color of the content, so only the fill is converted
    const QByteArray expected("0.25 g q 0 0 0 0.75 k 0 0 10 10 re f Q");
    QCOMPARE(fixture.written(key), expected);
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), Documents::tokens(content));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), expected);

    const QJsonObject json = command->toJson();
    QCOMPARE(json.value(QStringLiteral("type")).toString(), QStringLiteral("convert_color"));
    QCOMPARE(json.value(QStringLiteral("space")).toString(), QStringLiteral("DeviceCMYK"));
    QCOMPARE(json.value(QStringLiteral("fill")).toBool(), true);
    QCOMPARE(json.value(QStringLiteral("stroke")).toBool(), true);
    QCOMPARE(replay(document, json, key), expected);
}

void ContentColorTest::convertTextOfMoreColors()
{
    // ISO 32000-2, 8.6.8: a color operator inside of a text object sets the color of the shows behind it. A text of
    // two fill colors is converted SHOW BY SHOW (fix wave E4, decision 2; contract 2): the text object is rewritten
    // canonically, each show gets the conversion of its own color - by 10.4.2.3 (c = 1 - r, m = 1 - g, y = 1 - b,
    // k = 0 without black generation): red (1, 0, 0) -> (0, 1, 1, 0), blue (0, 0, 1) -> (1, 1, 0, 0). The color set
    // inside of BT ... ET stays in effect after ET (9.3.8): behind the last show the rewrite sets the color the text
    // left behind again (R-3), so the path behind the text stays DeviceRGB blue. The positions stay: "Blue" begins
    // behind "Red" - Helvetica (AFM) R 722, e 556, d 556 = 1.834 x 12 = 22.008 (9.4.4).
    const QByteArray textContent("BT /F1 12 Tf 1 0 0 rg (Red) Tj 0 0 1 rg (Blue) Tj ET");
    ContentColorFixture fixture(colorDocument(textContent + " 0 0 10 10 re f"));
    const Key key = fixture.page();
    const PDFContentNodeReference text = fixture.node(key, Kind::TextObject);
    QVERIFY(text.isValid());
    const PDFContentColorSpace cmyk = PDFContentColorSpace::createDevice(Family::DeviceCMYK);
    const QByteArray original = fixture.written(key);
    QCOMPARE(original, Documents::tokens(textContent + " 0 0 10 10 re f"));

    QString errorText;
    const PDFContentCommandPointer alone = Commands::createConvertColor({ text }, cmyk, true, false);
    QVERIFY2(fixture.execute(alone, &errorText), qPrintable(errorText));
    const PDFContentColorConversionResult result = Commands::getConversionResult(alone);
    QCOMPARE(result.getConvertedCount(), size_t(1));
    QCOMPARE(result.keptTextCount, size_t(0));

    // The order of the operators of the rewritten text, and nothing of the RGB colors inside but the one set back
    const QByteArray written = fixture.written(key);
    qsizetype position = 0;
    for (const char* part : { "BT", "0 1 1 0 k", "(R)", "TJ", "1 1 0 0 k", "(B)", "TJ", "0 0 1 rg", "ET", "0 0 10 10 re f" })
    {
        const qsizetype found = written.indexOf(part, position);
        QVERIFY2(found >= 0, qPrintable(QStringLiteral("'%1' is missing in order: %2").arg(QString::fromLatin1(part), QString::fromLatin1(written))));
        position = found + qsizetype(qstrlen(part));
    }
    QVERIFY2(!written.contains("1 0 0 rg"), written.constData());

    // The written page read again: the colors of the shows and of the path, the start of "Blue"
    PDFContentWriteResult writeResult;
    const PDFDocumentPointer writtenDocument = fixture.writePagePreview(&writeResult);
    QVERIFY(writtenDocument);
    ContentColorFixture reread(*writtenDocument);
    const Key rereadKey = reread.page();
    const PDFContentContainerPointer container = reread.session()->getContainer(rereadKey);
    QVERIFY(container);
    std::vector<PDFContentNodeId> shows;
    for (const PDFContentNodePointer& show : Documents::findNodes(*container, Kind::TextShow))
    {
        shows.push_back(show->getId());
    }
    QCOMPARE(shows.size(), size_t(2));
    const std::vector<std::pair<PDFContentNodeId, std::vector<PDFReal>>> expected = { { shows[0], { 0, 1, 1, 0 } }, { shows[1], { 1, 1, 0, 0 } }, { reread.node(rereadKey, Kind::Path).node, { 0, 0, 1 } } };
    for (const auto& item : expected)
    {
        QString pickText;
        const std::optional<PDFContentEyedropper::PickedColor> picked = PDFContentEyedropper::getPaintColor(*container, item.first, false, &pickText);
        QVERIFY2(picked && picked->value.kind == PDFContentStateValue::Kind::Color, qPrintable(pickText));
        QCOMPARE(picked->value.color.deviceSpace, item.second.size() == 4 ? QByteArray("DeviceCMYK") : QByteArray("DeviceRGB"));
        QCOMPARE(picked->value.color.components, item.second);
    }
    const PDFContentNodePointer blue = container->getNode(shows[1]);
    QVERIFY(blue && !blue->getData().textItems.empty());
    QVERIFY2(qAbs(blue->getData().textItems.front().textMatrix.dx() - 22.008) < 0.01, qPrintable(QString::number(blue->getData().textItems.front().textMatrix.dx())));

    // Undo gives the text back as it was
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), original);

    // A text of more colors, which cannot be rewritten (its first show has no font: the model does not edit it), is
    // what truly cannot be converted show by show: left alone, counted, and alone it refuses the command with the
    // reason of the model
    ContentColorFixture unknown(colorDocument("BT 1 0 0 rg (Red) Tj /F1 12 Tf 0 0 1 rg (Blue) Tj ET 0.5 g 0 0 10 10 re f"));
    const Key unknownKey = unknown.page();
    const PDFContentCommandPointer kept = Commands::createConvertColor({ unknown.node(unknownKey, Kind::TextObject) }, cmyk, true, false);
    QVERIFY(!unknown.execute(kept, &errorText));
    // FX28 (L4): the refusal ends with a full stop and the reason follows as a sentence of its own
    QCOMPARE(errorText, QStringLiteral("A text of several colors cannot be converted, because it cannot be edited. The text contains content the editor cannot rewrite, so its characters cannot be edited. It can still be moved, colored or deleted."));
    const PDFContentCommandPointer withPath = Commands::createConvertColor({ unknown.node(unknownKey, Kind::TextObject), unknown.node(unknownKey, Kind::Path) }, cmyk, true, false);
    QVERIFY2(unknown.execute(withPath, &errorText), qPrintable(errorText));
    QCOMPARE(Commands::getConversionResult(withPath).keptTextCount, size_t(1));
    QCOMPARE(Commands::getConversionResult(withPath).getConvertedCount(), size_t(1));
    QCOMPARE(unknown.written(unknownKey), Documents::tokens("BT 1 0 0 rg (Red) Tj /F1 12 Tf 0 0 1 rg (Blue) Tj ET 0.5 g q 0 0 0 0.5 k 0 0 10 10 re f Q"));

    // A text, whose shows have ONE fill color - also when the content sets it again inside -, is still converted as
    // a whole: (1, 0, 0) -> c' m' y' = 0 1 1, k = 0: (0, 1, 1, 0); the operator inside is suppressed by the wrap (R-1).
    // The font and the color are set in front of BT, so the text leaves no other state behind than it found.
    ContentColorFixture single(colorDocument("/F1 12 Tf 1 0 0 rg BT (A) Tj 1 0 0 rg (B) Tj ET"));
    const Key singleKey = single.page();
    const PDFContentCommandPointer whole = Commands::createConvertColor({ single.node(singleKey, Kind::TextObject) }, cmyk, true, false);
    QVERIFY2(single.execute(whole, &errorText), qPrintable(errorText));
    QCOMPARE(single.written(singleKey), Documents::tokens("/F1 12 Tf 1 0 0 rg q 0 1 1 0 k BT (A) Tj (B) Tj ET Q"));
    QCOMPARE(Commands::getConversionResult(whole).keptTextCount, size_t(0));
    QCOMPARE(Commands::getConversionResult(whole).getConvertedCount(), size_t(1));
}

void ContentColorTest::convertType3ColoredGlyphs()
{
    // R25-7: ISO 32000-2, Table 111 - a glyph of a Type 3 font described with d0 "specifies both its shape and its
    // colour", one with d1 "only shape" (8.6.8: its color operators are ignored, the glyph is painted with the current
    // color). The font /T3 (/FontMatrix [0.01 0 0 0.01 0 0]): A = d0 that sets its own fill color "0 1 0 rg", B = d1,
    // C = d0 without a color operator (it paints with the current color, which it inherits - 9.6.4). The red text of
    // A keeps its look whatever its color is: it is NOT converted - left alone and counted as kept (keptTextCount),
    // alone refused with the reason. The texts of B and C and the path are converted by 10.4.2.3: red (1, 0, 0) ->
    // CMYK (0, 1, 1, 0).
    const QByteArray content("BT /T3 10 Tf 1 0 0 rg (A) Tj ET BT /T3 10 Tf 1 0 0 rg (B) Tj ET BT /T3 10 Tf 1 0 0 rg (C) Tj ET 1 0 0 rg 0 0 10 10 re f");
    const PDFDocument document = Documents::createDocument(content, [](PDFDocumentBuilder* builder)
    {
        const PDFObject own = Documents::addStreamObject(builder, Documents::DictionaryEntries(), "60 0 d0 0 1 0 rg 0 0 50 50 re f");
        const PDFObject bar = Documents::addStreamObject(builder, Documents::DictionaryEntries(), "80 0 0 0 20 100 d1 0 0 20 100 re f");
        const PDFObject plain = Documents::addStreamObject(builder, Documents::DictionaryEntries(), "70 0 d0 0 0 50 50 re f");
        const PDFObject font = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                                                 { "Subtype", PDFObject::createName("Type3") },
                                                                                                 { "FontBBox", Documents::createIntegerArrayObject({ 0, 0, 100, 100 }) },
                                                                                                 { "FontMatrix", Documents::createNumberArrayObject({ 0.01, 0, 0, 0.01, 0, 0 }) },
                                                                                                 { "FirstChar", PDFObject::createInteger(65) },
                                                                                                 { "LastChar", PDFObject::createInteger(67) },
                                                                                                 { "Widths", Documents::createIntegerArrayObject({ 60, 80, 70 }) },
                                                                                                 { "Encoding", Documents::createDictionaryObject({ { "Type", PDFObject::createName("Encoding") },
                                                                                                                                                   { "Differences", Documents::createArrayObject({ PDFObject::createInteger(65), PDFObject::createName("own"),
                                                                                                                                                                                                   PDFObject::createName("bar"), PDFObject::createName("plain") }) } }) },
                                                                                                 { "CharProcs", Documents::createDictionaryObject({ { "own", own }, { "bar", bar }, { "plain", plain } }) },
                                                                                                 { "Resources", Documents::createDictionaryObject({ }) } }));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "T3", font } }));
        return resources;
    });

    const PDFContentColorSpace cmyk = PDFContentColorSpace::createDevice(Family::DeviceCMYK);

    // The text of A alone: refused with the reason, nothing changed
    {
        ContentColorFixture fixture(document);
        const Key key = fixture.page();
        const QByteArray original = fixture.written(key);
        QString errorText;
        const PDFContentCommandPointer alone = Commands::createConvertColor({ fixture.node(key, Kind::TextObject, 0) }, cmyk, true, false);
        QVERIFY(!fixture.execute(alone, &errorText));
        QCOMPARE(errorText, QStringLiteral("A text of a Type 3 font, whose glyphs set their own colors, cannot be converted."));
        QCOMPARE(fixture.written(key), original);
    }

    // All of them: B, C and the path converted (3), A kept (1) and unchanged
    ContentColorFixture fixture(document);
    const Key key = fixture.page();
    QString errorText;
    const PDFContentCommandPointer all = Commands::createConvertColor({ fixture.node(key, Kind::TextObject, 0), fixture.node(key, Kind::TextObject, 1),
                                                                        fixture.node(key, Kind::TextObject, 2), fixture.node(key, Kind::Path) }, cmyk, true, false);
    QVERIFY2(fixture.execute(all, &errorText), qPrintable(errorText));
    const PDFContentColorConversionResult result = Commands::getConversionResult(all);
    QCOMPARE(result.getConvertedCount(), size_t(3));
    QCOMPARE(result.keptTextCount, size_t(1));
    QVERIFY2(fixture.written(key).startsWith(Documents::tokens("BT /T3 10 Tf 1 0 0 rg (A) Tj ET")), fixture.written(key).constData());

    // The written page read again: the fill color of each show and of the path
    PDFContentWriteResult writeResult;
    const PDFDocumentPointer writtenDocument = fixture.writePagePreview(&writeResult);
    QVERIFY(writtenDocument);
    ContentColorFixture reread(*writtenDocument);
    const Key rereadKey = reread.page();
    const PDFContentContainerPointer container = reread.session()->getContainer(rereadKey);
    QVERIFY(container);
    std::vector<PDFContentNodeId> nodes;
    for (const PDFContentNodePointer& show : Documents::findNodes(*container, Kind::TextShow))
    {
        nodes.push_back(show->getId());
    }
    QCOMPARE(nodes.size(), size_t(3));
    nodes.push_back(reread.node(rereadKey, Kind::Path).node);
    const std::vector<std::vector<PDFReal>> expected = { { 1, 0, 0 }, { 0, 1, 1, 0 }, { 0, 1, 1, 0 }, { 0, 1, 1, 0 } };
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        QString pickText;
        const std::optional<PDFContentEyedropper::PickedColor> picked = PDFContentEyedropper::getPaintColor(*container, nodes[i], false, &pickText);
        QVERIFY2(picked && picked->value.kind == PDFContentStateValue::Kind::Color, qPrintable(pickText));
        QCOMPARE(picked->value.color.deviceSpace, expected[i].size() == 4 ? QByteArray("DeviceCMYK") : QByteArray("DeviceRGB"));
        QCOMPARE(picked->value.color.components, expected[i]);
    }
}

void ContentColorTest::convertResultFormulas()
{
    // The generic color management converts nothing: the formulas of ISO 32000-2, 10.4.2 did it, no profile is named
    ContentColorFixture fixture(Documents::createDocument("0.2 0.4 0.6 rg 0 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    const PDFContentCommandPointer command = Commands::createConvertColor({ fixture.node(key, Kind::Path) }, PDFContentColorSpace::createDevice(Family::DeviceCMYK), true, false);
    QVERIFY(Commands::getConversionResult(command) == PDFContentColorConversionResult());
    QVERIFY(Commands::getConversionResult(nullptr) == PDFContentColorConversionResult());

    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const PDFContentColorConversionResult result = Commands::getConversionResult(command);
    QCOMPARE(result.formulaCount, size_t(1));
    QCOMPARE(result.managedCount, size_t(0));
    QCOMPARE(result.copiedCount, size_t(0));
    QCOMPARE(result.getConvertedCount(), Commands::getConvertedCount(command));
    QVERIFY(result.isByFormulas());
    QVERIFY(!result.isColorManaged());
    QCOMPARE(result.first.method, PDFContentColorConversion::Method::Formulas);
    QCOMPARE(result.first.sourceProfile.kind, PDFContentColorProfile::Kind::None);
    QCOMPARE(result.first.targetProfile.kind, PDFContentColorProfile::Kind::None);
    QCOMPARE(result.first.intent, RenderingIntent::RelativeColorimetric);
    QVERIFY(!result.isSourceProfileMixed);
    QVERIFY(!result.isIntentMixed);

    // A command of another kind has no result
    QVERIFY(Commands::getConversionResult(Commands::createSetColor({ fixture.node(key, Kind::Path) }, deviceColor(Family::DeviceGray, { 0.5 }), std::nullopt)) == PDFContentColorConversionResult());
}

void ContentColorTest::deviceProfileName()
{
    // FX24a's request 1 (fix wave E4, FX27a): PDFCMS::getDeviceProfileName names the profile the color management of
    // Little CMS chose for a device space - the identifier of the settings (PDFCMSSettings::deviceGray, deviceRGB,
    // deviceCMYK) by its name -, nothing for another type; the generic color management uses no profile
    PDFCMSManager manager(nullptr);
    PDFCMSSettings settings = manager.getDefaultSettings();
    settings.system = PDFCMSSettings::System::LittleCMS2;
    settings.isConsiderOutputIntent = false;
    manager.setSettings(settings);
    const PDFCMSPointer cms = manager.getCurrentCMS();
    QVERIFY(cms);

    const std::vector<std::tuple<PDFCMS::ColorSpaceType, QString, const PDFColorProfileIdentifiers*>> devices = {
        { PDFCMS::ColorSpaceType::DeviceGray, settings.deviceGray, &manager.getGrayProfiles() },
        { PDFCMS::ColorSpaceType::DeviceRGB, settings.deviceRGB, &manager.getRGBProfiles() },
        { PDFCMS::ColorSpaceType::DeviceCMYK, settings.deviceCMYK, &manager.getCMYKProfiles() } };
    for (const auto& device : devices)
    {
        const PDFColorProfileIdentifiers& identifiers = *std::get<2>(device);
        auto it = std::find_if(identifiers.cbegin(), identifiers.cend(), [&device](const PDFColorProfileIdentifier& identifier) { return identifier.id == std::get<1>(device); });
        QVERIFY2(it != identifiers.cend(), qPrintable(std::get<1>(device)));
        QVERIFY(!it->name.isEmpty());
        QCOMPARE(cms->getDeviceProfileName(std::get<0>(device)), it->name);
    }
    QCOMPARE(cms->getDeviceProfileName(PDFCMS::ColorSpaceType::ICC), QString());
    QCOMPARE(cms->getDeviceProfileName(PDFCMS::ColorSpaceType::XYZ), QString());
    QCOMPARE(PDFCMSGeneric().getDeviceProfileName(PDFCMS::ColorSpaceType::DeviceRGB), QString());
}

void ContentColorTest::convertResultColorManagement()
{
    // The color management of the session converts (the test one answers 0.5 for every component): the result names
    // the profiles of its call - the ICC profile of the document by its description, a device space by its kind (the
    // profile the color management has for it; no name) - and the intent of the object
    std::shared_ptr<std::vector<ContentColorCmsCall>> calls = std::make_shared<std::vector<ContentColorCmsCall>>();
    ContentColorFixture fixture(colorDocument("/CS0 cs 0.1 0.2 0.3 scn 0 0 10 10 re f /Saturation ri 0.5 g 20 0 10 10 re f"), PDFCMSPointer(new ContentColorRecordingCms(calls)));
    const Key key = fixture.page();
    QString errorText;

    // From the profile "B profile" into DeviceCMYK
    const PDFContentCommandPointer fromProfile = Commands::createConvertColor({ fixture.node(key, Kind::Path, 0) }, PDFContentColorSpace::createDevice(Family::DeviceCMYK), true, false);
    QVERIFY2(fixture.execute(fromProfile, &errorText), qPrintable(errorText));
    QCOMPARE(calls->size(), size_t(1));
    QCOMPARE(calls->at(0).sourceType, PDFCMS::ColorSpaceType::ICC);
    QCOMPARE(calls->at(0).targetType, PDFCMS::ColorSpaceType::DeviceCMYK);
    PDFContentColorConversionResult result = Commands::getConversionResult(fromProfile);
    QCOMPARE(result.managedCount, size_t(1));
    QCOMPARE(result.formulaCount, size_t(0));
    QVERIFY(result.isColorManaged());
    QVERIFY(!result.isByFormulas());
    QCOMPARE(result.first.method, PDFContentColorConversion::Method::ColorManagement);
    QCOMPARE(result.first.sourceProfile.kind, PDFContentColorProfile::Kind::Icc);
    QCOMPARE(result.first.sourceProfile.name, QStringLiteral("B profile"));
    QCOMPARE(result.first.targetProfile.kind, PDFContentColorProfile::Kind::DeviceCMYK);
    QCOMPARE(result.first.targetProfile.name, QStringLiteral("Test CMYK"));     // PDFCMS::getDeviceProfileName (FX24a's request 1)
    QCOMPARE(result.first.intent, RenderingIntent::RelativeColorimetric);

    // From DeviceGray under "/Saturation ri" into the profile
    const PDFContentCommandPointer intoProfile = Commands::createConvertColor({ fixture.node(key, Kind::Path, 1) }, fixture.space(key, "CS0"), true, false);
    QVERIFY2(fixture.execute(intoProfile, &errorText), qPrintable(errorText));
    result = Commands::getConversionResult(intoProfile);
    QCOMPARE(result.managedCount, size_t(1));
    QCOMPARE(result.first.sourceProfile.kind, PDFContentColorProfile::Kind::DeviceGray);
    QCOMPARE(result.first.sourceProfile.name, QString());
    QCOMPARE(result.first.targetProfile.kind, PDFContentColorProfile::Kind::Icc);
    QCOMPARE(result.first.targetProfile.name, QStringLiteral("B profile"));
    QCOMPARE(result.first.intent, RenderingIntent::Saturation);
    QCOMPARE(fixture.written(key), Documents::tokens("/CS0 cs 0.1 0.2 0.3 scn q 0.5 0.5 0.5 0.5 k 0 0 10 10 re f Q /Saturation ri 0.5 g q /CS0 cs 0.5 0.5 0.5 scn 20 0 10 10 re f Q"));

    // A spot color reaches the color management in its alternate space (ISO 32000-2, 8.6.6.4): the tint 0.5 of
    // x -> (0, x, x, 0) is the DeviceCMYK color (0, 0.5, 0.5, 0), converted from the DeviceCMYK profile
    calls->clear();
    PDFContentColorConversion conversion;
    const std::optional<PDFContentColor> spot = PDFContentColorConverter::convert(fixture.session(), color(fixture.space(key, "CS1"), { 0.5 }), PDFContentColorSpace::createDevice(Family::DeviceRGB),
                                                                                  RenderingIntent::Perceptual, &conversion, &errorText);
    QVERIFY2(spot.has_value(), qPrintable(errorText));
    QVERIFY2(isSame(spot->components, { 0.5, 0.5, 0.5 }), text(spot->components).constData());
    QCOMPARE(conversion.method, PDFContentColorConversion::Method::ColorManagement);
    QCOMPARE(conversion.sourceProfile.kind, PDFContentColorProfile::Kind::DeviceCMYK);
    QCOMPARE(conversion.targetProfile.kind, PDFContentColorProfile::Kind::DeviceRGB);
    QCOMPARE(conversion.intent, RenderingIntent::Perceptual);
    QCOMPARE(calls->size(), size_t(1));
    QCOMPARE(calls->at(0).input, std::vector<PDFColorComponent>({ 0.0f, 0.5f, 0.5f, 0.0f }));

    // A refused conversion says so: no method, no profile
    conversion.method = PDFContentColorConversion::Method::ColorManagement;
    QVERIFY(!PDFContentColorConverter::convert(fixture.session(), deviceColor(Family::DeviceGray, { 0.5 }), fixture.space(key, "CS3"), RenderingIntent::Perceptual, &conversion, &errorText).has_value());
    QVERIFY(conversion == PDFContentColorConversion());
}

void ContentColorTest::convertResultCopied()
{
    // Two ICCBased objects of the same profile bytes are one space for the old core: the components are copied and
    // the color management is not asked - the result says "copied", not "converted by the color management"
    std::shared_ptr<std::vector<ContentColorCmsCall>> calls = std::make_shared<std::vector<ContentColorCmsCall>>();
    ContentColorFixture fixture(Documents::createDocument("/I1 cs 0.25 0.5 0.75 scn 0 0 10 10 re f", [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "I1", addIcc(builder, 3, "same") }, { "I2", addIcc(builder, 3, "same") } }));
        return resources;
    }), PDFCMSPointer(new ContentColorRecordingCms(calls)));
    const Key key = fixture.page();

    QString errorText;
    const PDFContentCommandPointer command = Commands::createConvertColor({ fixture.node(key, Kind::Path) }, fixture.space(key, "I2"), true, false);
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("/I1 cs 0.25 0.5 0.75 scn q /I2 cs 0.25 0.5 0.75 scn 0 0 10 10 re f Q"));
    QVERIFY(calls->empty());

    const PDFContentColorConversionResult result = Commands::getConversionResult(command);
    QCOMPARE(result.copiedCount, size_t(1));
    QCOMPARE(result.managedCount, size_t(0));
    QCOMPARE(result.formulaCount, size_t(0));
    QCOMPARE(result.first.method, PDFContentColorConversion::Method::Copied);
    QCOMPARE(result.first.sourceProfile.kind, PDFContentColorProfile::Kind::None);
    QVERIFY(!result.isColorManaged());
    QVERIFY(!result.isByFormulas());
}

void ContentColorTest::convertResultMixed()
{
    // A color management, which refuses DeviceGray sources: the gray path goes by the formulas of 10.4.2 (gray 0.5 ->
    // CMYK (0, 0, 0, 0.5)), the two others by the color management (0.5 each). "first" is the first paint the color
    // management converted - the second path, from the profile -; the third path comes from another profile
    // (DeviceRGB) with another intent (Perceptual), so both are mixed.
    std::shared_ptr<std::vector<ContentColorCmsCall>> calls = std::make_shared<std::vector<ContentColorCmsCall>>();
    ContentColorFixture fixture(colorDocument("0.5 g 0 0 10 10 re f /CS0 cs 0.1 0.2 0.3 scn 20 0 10 10 re f /Perceptual ri 1 0 0 rg 40 0 10 10 re f"),
                                PDFCMSPointer(new ContentColorRecordingCms(calls, PDFCMS::ColorSpaceType::DeviceGray)));
    const Key key = fixture.page();
    const PDFContentCommandPointer command = Commands::createConvertColor({ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1), fixture.node(key, Kind::Path, 2) },
                                                                          PDFContentColorSpace::createDevice(Family::DeviceCMYK), true, false);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("0.5 g q 0 0 0 0.5 k 0 0 10 10 re f Q /CS0 cs 0.1 0.2 0.3 scn q 0.5 0.5 0.5 0.5 k 20 0 10 10 re f Q "
                                                     "/Perceptual ri 1 0 0 rg q 0.5 0.5 0.5 0.5 k 40 0 10 10 re f Q"));

    const PDFContentColorConversionResult result = Commands::getConversionResult(command);
    QCOMPARE(result.formulaCount, size_t(1));
    QCOMPARE(result.managedCount, size_t(2));
    QCOMPARE(result.getConvertedCount(), size_t(3));
    QVERIFY(result.isColorManaged());
    QVERIFY(result.isByFormulas());
    QCOMPARE(result.first.method, PDFContentColorConversion::Method::ColorManagement);
    QCOMPARE(result.first.sourceProfile.kind, PDFContentColorProfile::Kind::Icc);
    QCOMPARE(result.first.sourceProfile.name, QStringLiteral("B profile"));
    QCOMPARE(result.first.targetProfile.kind, PDFContentColorProfile::Kind::DeviceCMYK);
    QCOMPARE(result.first.intent, RenderingIntent::RelativeColorimetric);
    QVERIFY(result.isSourceProfileMixed);
    QVERIFY(result.isIntentMixed);

    // The same without the third path: one source profile, one intent
    QVERIFY(fixture.session()->undo().has_value());
    const PDFContentCommandPointer two = Commands::createConvertColor({ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) }, PDFContentColorSpace::createDevice(Family::DeviceCMYK), true, false);
    QVERIFY2(fixture.execute(two, &errorText), qPrintable(errorText));
    const PDFContentColorConversionResult twoResult = Commands::getConversionResult(two);
    QCOMPARE(twoResult.managedCount, size_t(1));
    QCOMPARE(twoResult.formulaCount, size_t(1));
    QVERIFY(!twoResult.isSourceProfileMixed);
    QVERIFY(!twoResult.isIntentMixed);
}

void ContentColorTest::convertLabNormalized()
{
    // A Lab color is given to the old core normalized to 0 ... 1 (its convention), which makes L*, a*, b* of it again
    // and gives the color management CIE XYZ (ISO 32000-2, 8.6.5.4, with the white point (1, 1, 1)):
    //   L* a* b* = 50 20 -30, /Range [-128 127 -128 127]
    //   M = (50 + 16) / 116 = 0.568966, L = M + 20 / 500 = 0.608966, N = M - (-30) / 200 = 0.718966 (all >= 6 / 29)
    //   X = L^3 = 0.225830, Y = M^3 = 0.184187, Z = N^3 = 0.371642
    std::shared_ptr<std::vector<ContentColorCmsCall>> calls = std::make_shared<std::vector<ContentColorCmsCall>>();
    ContentColorFixture fixture(Documents::createDocument("/L1 cs 50 20 -30 scn 0 0 10 10 re f", [](PDFDocumentBuilder*)
    {
        const PDFObject parameters = Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 1.0, 1.0, 1.0 }) },
                                                                         { "Range", Documents::createIntegerArrayObject({ -128, 127, -128, 127 }) } });
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "L1", Documents::createArrayObject({ PDFObject::createName("Lab"), parameters }) } }));
        return resources;
    }), PDFCMSPointer(new ContentColorRecordingCms(calls)));
    const Key key = fixture.page();

    QString errorText;
    const PDFContentCommandPointer command = Commands::createConvertColor({ fixture.node(key, Kind::Path) }, PDFContentColorSpace::createDevice(Family::DeviceRGB), true, false);
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(calls->size(), size_t(1));
    const ContentColorCmsCall& call = calls->at(0);
    QCOMPARE(call.sourceType, PDFCMS::ColorSpaceType::XYZ);
    QCOMPARE(call.input.size(), size_t(3));
    QVERIFY2(std::abs(call.input[0] - 0.225830) < 1e-4, QByteArray::number(call.input[0]).constData());
    QVERIFY2(std::abs(call.input[1] - 0.184187) < 1e-4, QByteArray::number(call.input[1]).constData());
    QVERIFY2(std::abs(call.input[2] - 0.371642) < 1e-4, QByteArray::number(call.input[2]).constData());
    QCOMPARE(Commands::getConversionResult(command).first.sourceProfile.kind, PDFContentColorProfile::Kind::Xyz);
}

void ContentColorTest::convertCalTargetsRefused()
{
    // A CalGray or CalRGB target stays refused also with a color management, which converts (the old core reads the
    // gamma and the matrix of such a target from the SOURCE space): the color management is never asked. The sources
    // are of the family of their targets, with another gamma (two different spaces).
    std::shared_ptr<std::vector<ContentColorCmsCall>> calls = std::make_shared<std::vector<ContentColorCmsCall>>();
    const QByteArray content("/G1 cs 0.5 scn 0 0 10 10 re f /R1 cs 0.1 0.2 0.3 scn 20 0 10 10 re f");
    ContentColorFixture fixture(Documents::createDocument(content, [](PDFDocumentBuilder*)
    {
        auto calGray = [](PDFReal gamma)
        {
            return Documents::createArrayObject({ PDFObject::createName("CalGray"), Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) },
                                                                                                                     { "Gamma", PDFObject::createReal(gamma) } }) });
        };
        auto calRgb = [](PDFReal gamma)
        {
            return Documents::createArrayObject({ PDFObject::createName("CalRGB"), Documents::createDictionaryObject({ { "WhitePoint", Documents::createNumberArrayObject({ 0.9505, 1.0, 1.089 }) },
                                                                                                                    { "Gamma", Documents::createNumberArrayObject({ gamma, gamma, gamma }) } }) });
        };
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("ColorSpace"), Documents::createDictionaryObject({ { "G1", calGray(1.0) }, { "G2", calGray(2.2) }, { "R1", calRgb(1.0) }, { "R2", calRgb(2.2) } }));
        return resources;
    }), PDFCMSPointer(new ContentColorRecordingCms(calls)));
    const Key key = fixture.page();

    const std::vector<std::tuple<size_t, QByteArray, Family>> rows = { { size_t(0), "G2", Family::CalGray }, { size_t(1), "R2", Family::CalRGB } };
    for (const auto& [pathIndex, name, family] : rows)
    {
        const PDFContentColorSpace target = fixture.space(key, name);
        QCOMPARE(target.family, family);
        QString errorText;
        QVERIFY2(!fixture.execute(Commands::createConvertColor({ fixture.node(key, Kind::Path, pathIndex) }, target, true, false), &errorText), name.constData());
        QCOMPARE(errorText, QStringLiteral("A color cannot be converted into a CalGray or CalRGB color space."));
        QCOMPARE(fixture.written(key), Documents::tokens(content));
    }
    QVERIFY(calls->empty());
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 3: SetProduction
// ---------------------------------------------------------------------------------------------------------------------

void ContentColorTest::productionFillOverprint()
{
    // ISO 32000-2, 8.6.7 and Table 57: /op alone; the second path byte for byte as it was
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f 20 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    PDFContentProduction production;
    production.overprintFilling = true;
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetProduction({ fixture.node(key, Kind::Path, 0) }, production), &errorText), qPrintable(errorText));

    const std::vector<PDFContentResources::Entry> added = fixture.added(key, PDFContentResourceCategory::ExtGState);
    QCOMPARE(added.size(), size_t(1));
    QCOMPARE(keysOf(added[0].object), (std::map<QByteArray, QByteArray>{ { "op", "true" } }));
    QCOMPARE(fixture.written(key), Documents::tokens("q /" + added[0].name + " gs 0 0 10 10 re f Q 20 0 10 10 re f"));
}

void ContentColorTest::productionStrokeOverprint()
{
    // /OP alone also sets /op in a reader (Table 57): the writer completes /op with the current value of the object -
    // false on a plain page, true after "/G1 gs" with /G1 << /op true >>
    for (const auto& [content, opValue] : std::vector<std::pair<QByteArray, QByteArray>>{ { "0 0 10 10 re f", "false" }, { "/G1 gs 0 0 10 10 re f", "true" } })
    {
        ContentColorFixture fixture(colorDocument(content));
        const Key key = fixture.page();
        PDFContentProduction production;
        production.overprintStroking = true;
        QString errorText;
        QVERIFY2(fixture.execute(Commands::createSetProduction({ fixture.node(key, Kind::Path) }, production), &errorText), qPrintable(errorText));

        const std::vector<PDFContentResources::Entry> added = fixture.added(key, PDFContentResourceCategory::ExtGState);
        QCOMPARE(added.size(), size_t(1));
        QCOMPARE(keysOf(added[0].object), (std::map<QByteArray, QByteArray>{ { "OP", "true" }, { "op", opValue } }));
    }
}

void ContentColorTest::productionMode()
{
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    PDFContentProduction production;
    production.overprintMode = 2;
    QString errorText;
    QVERIFY(!fixture.execute(Commands::createSetProduction({ path }, production), &errorText));
    QCOMPARE(errorText, QStringLiteral("The overprint mode is 0 or 1."));

    production.overprintMode = 1;
    QVERIFY2(fixture.execute(Commands::createSetProduction({ path }, production), &errorText), qPrintable(errorText));
    const std::vector<PDFContentResources::Entry> added = fixture.added(key, PDFContentResourceCategory::ExtGState);
    QCOMPARE(added.size(), size_t(1));
    QCOMPARE(keysOf(added[0].object), (std::map<QByteArray, QByteArray>{ { "OPM", "1" } }));
}

void ContentColorTest::productionBoth()
{
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    PDFContentProduction production;
    production.overprintFilling = true;
    production.overprintStroking = true;
    production.overprintMode = 1;
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetProduction({ fixture.node(key, Kind::Path) }, production), &errorText), qPrintable(errorText));

    const std::vector<PDFContentResources::Entry> added = fixture.added(key, PDFContentResourceCategory::ExtGState);
    QCOMPARE(added.size(), size_t(1));
    QCOMPARE(keysOf(added[0].object), (std::map<QByteArray, QByteArray>{ { "OP", "true" }, { "op", "true" }, { "OPM", "1" } }));
    QCOMPARE(fixture.written(key), Documents::tokens("q /" + added[0].name + " gs 0 0 10 10 re f Q"));
}

void ContentColorTest::productionShared()
{
    // The same values for two paths: one dictionary in the resources, two gs
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f 20 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    PDFContentProduction production;
    production.overprintFilling = true;
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetProduction({ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) }, production), &errorText), qPrintable(errorText));

    const std::vector<PDFContentResources::Entry> added = fixture.added(key, PDFContentResourceCategory::ExtGState);
    QCOMPARE(added.size(), size_t(1));
    QCOMPARE(fixture.written(key), Documents::tokens("q /" + added[0].name + " gs 0 0 10 10 re f Q q /" + added[0].name + " gs 20 0 10 10 re f Q"));
}

void ContentColorTest::productionIntent()
{
    // The intent is the operator ri inside of the wrap (8.6.5.8), no ExtGState; a name, which is no intent, is refused
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    PDFContentProduction production;
    production.renderingIntent = QByteArray("Foo");
    QString errorText;
    QVERIFY(!fixture.execute(Commands::createSetProduction({ path }, production), &errorText));
    QCOMPARE(errorText, QStringLiteral("The rendering intent is not one of the four intents of PDF."));

    production.renderingIntent = QByteArray("Saturation");
    QVERIFY2(fixture.execute(Commands::createSetProduction({ path }, production), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("q /Saturation ri 0 0 10 10 re f Q"));
    QVERIFY(fixture.added(key, PDFContentResourceCategory::ExtGState).empty());
}

void ContentColorTest::productionTextKnockout()
{
    // ISO 32000-2, 9.3.8: the text knockout of text objects only, set outside of BT ... ET
    ContentColorFixture fixture(colorDocument("0 0 10 10 re f BT /F1 12 Tf (A) Tj ET"));
    const Key key = fixture.page();
    const PDFContentNodeReference path = fixture.node(key, Kind::Path);
    PDFContentProduction production;
    production.textKnockout = false;
    QString errorText;
    QVERIFY(!fixture.execute(Commands::createSetProduction({ path }, production), &errorText));
    QCOMPARE(errorText, QStringLiteral("Text knockout applies to text only."));

    QVERIFY2(fixture.execute(Commands::createSetProduction({ path, fixture.node(key, Kind::TextObject) }, production), &errorText), qPrintable(errorText));
    const std::vector<PDFContentResources::Entry> added = fixture.added(key, PDFContentResourceCategory::ExtGState);
    QCOMPARE(added.size(), size_t(1));
    QCOMPARE(keysOf(added[0].object), (std::map<QByteArray, QByteArray>{ { "TK", "false" } }));
    QCOMPARE(fixture.written(key), Documents::tokens("0 0 10 10 re f q /" + added[0].name + " gs BT /F1 12 Tf (A) Tj ET Q /F1 12 Tf"));
}

void ContentColorTest::productionFormUse()
{
    // A use of a form (8.10.1: the state at Do is the one its content starts with). The dictionary << /op true >> is
    // equal to the original /G1 of the page, so the writer names that one (shared by equal content)
    ContentColorFixture fixture(colorDocument("/Fm1 Do"));
    const Key key = fixture.page();
    PDFContentProduction production;
    production.overprintFilling = true;
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetProduction({ fixture.node(key, Kind::FormUse) }, production), &errorText), qPrintable(errorText));
    QVERIFY(fixture.added(key, PDFContentResourceCategory::ExtGState).empty());
    QCOMPARE(fixture.written(key), Documents::tokens("q /G1 gs /Fm1 Do Q"));
}

void ContentColorTest::productionNeighbors()
{
    // R-1: the second path is still drawn under Perceptual (read back from the written page)
    ContentColorFixture fixture(Documents::createDocument("/Perceptual ri 0 0 10 10 re f 20 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    PDFContentProduction production;
    production.renderingIntent = QByteArray("Saturation");
    QString errorText;
    QVERIFY2(fixture.execute(Commands::createSetProduction({ fixture.node(key, Kind::Path, 0) }, production), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), Documents::tokens("/Perceptual ri q /Saturation ri 0 0 10 10 re f Q 20 0 10 10 re f"));

    const std::unique_ptr<ContentColorFixture> reloaded = fixture.reloaded();
    QVERIFY(reloaded);
    const Key reloadedKey = reloaded->page();
    QCOMPARE(reloaded->get(reloaded->node(reloadedKey, Kind::Path, 0))->getState()->getState().getRenderingIntentName(), QByteArray("Saturation"));
    QCOMPARE(reloaded->get(reloaded->node(reloadedKey, Kind::Path, 1))->getState()->getState().getRenderingIntentName(), QByteArray("Perceptual"));
}

void ContentColorTest::productionUnchanged()
{
    ContentColorFixture fixture(Documents::createDocument("0 0 10 10 re f", &Documents::createNoResources));
    const Key key = fixture.page();
    PDFContentProduction production;
    production.overprintFilling = false;
    const PDFContentCommandPointer command = Commands::createSetProduction({ fixture.node(key, Kind::Path) }, production);
    QString errorText;
    QVERIFY(!fixture.execute(command, &errorText));
    QVERIFY(command->isRefusedAsUnchanged());
    QCOMPARE(fixture.written(key), QByteArray("0 0 10 10 re f"));
}

void ContentColorTest::productionUndoRedoJson()
{
    const QByteArray content("0 0 10 10 re f");
    const PDFDocument document = Documents::createDocument(content, &Documents::createNoResources);
    ContentColorFixture fixture(document);
    const Key key = fixture.page();
    PDFContentProduction production;
    production.overprintFilling = true;
    production.renderingIntent = QByteArray("Perceptual");
    const PDFContentCommandPointer command = Commands::createSetProduction({ fixture.node(key, Kind::Path) }, production);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const QByteArray expected = fixture.written(key);
    QVERIFY(expected.contains("/Perceptual ri"));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), QByteArray("0 0 10 10 re f"));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), expected);

    const QJsonObject json = command->toJson();
    QCOMPARE(json.value(QStringLiteral("type")).toString(), QStringLiteral("set_production"));
    QCOMPARE(json.value(QStringLiteral("overprintFill")).toBool(), true);
    QCOMPARE(json.value(QStringLiteral("intent")).toString(), QStringLiteral("Perceptual"));
    QVERIFY(!json.contains(QStringLiteral("overprintStroke")));
    QCOMPARE(replay(document, json, key), expected);
}

QTEST_MAIN(ContentColorTest)

#include "tst_contentcolortest.moc"
