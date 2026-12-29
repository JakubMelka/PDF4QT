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

// Edit Content, stage E2, fix package FX8 (review R9): the text commands over a text, which was moved or
// recolored as a whole (its own override), texts adding to the clipping path, the Unicode values of glyphs, the
// conversion to paths with the marked content inside of the text, and the fallback fonts. The expected values are
// computed by hand from ISO 32000-2 (9.3.6, 9.4.4, 9.9.2, 9.10.3) and from the widths and outlines of the fonts
// written below; positions and colors are read back from the written content by the tree builder of E0.

#include "pdfcontentcommandengine.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfonts.h"
#include "pdfcontentfragment.h"
#include "pdfcontentsearch.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontenttext.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttextindex.h"

#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QtTest>

#include <memory>
#include <set>

using namespace pdf;
using pdftest::ContentTestDocuments;

/// A session over a document of the test with its page loaded
/// A color management with one color for each DeviceCMYK color
class ContentTextCommandsTestCms : public PDFCMSGeneric
{
public:
    virtual QColor getColorFromDeviceCMYK(const PDFColor& color, RenderingIntent intent, PDFRenderErrorReporter* reporter) const override
    {
        Q_UNUSED(color);
        Q_UNUSED(intent);
        Q_UNUSED(reporter);
        return QColor(10, 200, 30);
    }
};

class ContentTextCommandsFixture : public pdftest::ContentSessionFixture
{
public:
    explicit ContentTextCommandsFixture(const PDFDocument& document, PDFCMSPointer cms = PDFCMSPointer()) :
        ContentSessionFixture(document, std::move(cms)),
        m_isLoaded(loadContainer(m_session->getPageKey(0)))
    {

    }

    bool isLoaded() const { return m_isLoaded; }
    PDFContentContainerKey page() const { return m_session->getPageKey(0); }
    PDFContentContainerPointer container() const { return m_session->getContainer(page()); }
    PDFContentNodeReference root() const { return PDFContentNodeReference{ page(), container()->getRoot()->getId() }; }

    /// The nodes of a kind in the order of the tree
    std::vector<PDFContentNodePointer> nodes(PDFContentNodeKind kind) const { return ContentTestDocuments::findNodes(*container(), kind); }

    PDFContentNodeReference text(size_t index = 0) const
    {
        const std::vector<PDFContentNodePointer> texts = nodes(PDFContentNodeKind::TextObject);
        return index < texts.size() ? PDFContentNodeReference{ page(), texts[index]->getId() } : PDFContentNodeReference();
    }

    PDFContentTextModel model(size_t index = 0) const { return PDFContentTextCommands::getModel(m_session.get(), text(index)); }

    /// The content stream the stream writer writes from the container now
    QByteArray content() const { return PDFContentStreamWriter::write(*container()).content; }

    /// The document written from the snapshot of the session, read again
    std::unique_ptr<ContentTextCommandsFixture> reread(PDFCMSPointer cms = PDFCMSPointer()) const
    {
        const PDFDocumentPointer written = writePagePreview(nullptr);
        return written ? std::make_unique<ContentTextCommandsFixture>(*written, std::move(cms)) : nullptr;
    }

    const PDFDocument* document() const { return m_document.data(); }

private:
    bool m_isLoaded = false;
};

/// The fonts and documents of the test (static functions only)
class ContentTextCommandsTestData
{
public:
    ContentTextCommandsTestData() = delete;

    /// The options of a new text in a Type 3 fallback font on every machine (stage E7): the regular request of the
    /// variable family of contenttestfonts.h - the embedding refuses a variable font, so its glyphs stay Type 3
    /// (pdfcontentfontembedding.h, contract 2); the rows about the Type 3 fonts keep their subject with it
    static PDFContentNewTextOptions type3Options()
    {
        PDFContentNewTextOptions options;
        options.font.family = pdftest::ContentTestFonts::getVariableFamily();
        return options;
    }

    static void appendU16(QByteArray* data, int value)
    {
        data->append(char((value >> 8) & 0xFF));
        data->append(char(value & 0xFF));
    }

    static void appendU32(QByteArray* data, quint32 value)
    {
        appendU16(data, int(value >> 16));
        appendU16(data, int(value & 0xFFFF));
    }

    /// A glyph of the TrueType program: one closed contour of four points on the curve
    static QByteArray createRectangleGlyph(int x0, int y0, int x1, int y1)
    {
        QByteArray glyph;
        appendU16(&glyph, 1);                   // numberOfContours
        appendU16(&glyph, x0);
        appendU16(&glyph, y0);
        appendU16(&glyph, x1);
        appendU16(&glyph, y1);
        appendU16(&glyph, 3);                   // endPtsOfContours[0]
        appendU16(&glyph, 0);                   // instructionLength
        glyph.append(QByteArray(4, char(0x01)));// flags: on the curve, x and y as int16 deltas
        // (x0, y0) (x0, y1) (x1, y1) (x1, y0): clockwise
        for (const int dx : { x0, 0, x1 - x0, 0 })
        {
            appendU16(&glyph, dx & 0xFFFF);
        }
        for (const int dy : { y0, y1 - y0, 0, y0 - y1 })
        {
            appendU16(&glyph, dy & 0xFFFF);
        }
        return glyph;
    }

    /// The smallest TrueType program written by hand (the OpenType specification, the tables head, hhea, maxp,
    /// hmtx, loca, glyf; no cmap - the PDF font maps CIDs to glyph indices by /CIDToGIDMap /Identity): 1000 units
    /// per em, the glyph 0 (.notdef) empty, the glyph 1 the rectangle [100 0 600 500], the glyph 2 the rectangle
    /// [0 0 300 700]. Three glyphs: the glyph 3 does not exist (a subset).
    static QByteArray createTrueTypeProgram()
    {
        const QByteArray glyph1 = createRectangleGlyph(100, 0, 600, 500);
        const QByteArray glyph2 = createRectangleGlyph(0, 0, 300, 700);

        QByteArray glyf = glyph1 + glyph2;
        QByteArray loca;
        for (const int offset : { 0, 0, int(glyph1.size()), int(glyph1.size() + glyph2.size()) })
        {
            appendU16(&loca, offset / 2);
        }

        QByteArray head;
        appendU32(&head, 0x00010000);
        appendU32(&head, 0x00010000);
        appendU32(&head, 0);                    // checkSumAdjustment
        appendU32(&head, 0x5F0F3CF5);
        appendU16(&head, 0x000B);
        appendU16(&head, 1000);                 // unitsPerEm
        head.append(QByteArray(16, '\0'));      // created, modified
        for (const int value : { 0, 0, 600, 700, 0, 8, 2, 0, 0 })
        {
            appendU16(&head, value);            // xMin yMin xMax yMax macStyle lowestRecPPEM fontDirectionHint indexToLocFormat glyphDataFormat
        }

        QByteArray hhea;
        appendU32(&hhea, 0x00010000);
        for (const int value : { 800, -200 & 0xFFFF, 0, 700, 0, 0, 600, 1, 0, 0, 0, 0, 0, 0, 0, 3 })
        {
            appendU16(&hhea, value);
        }

        QByteArray maxp;
        appendU32(&maxp, 0x00010000);
        for (const int value : { 3, 4, 1, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0 })
        {
            appendU16(&maxp, value);
        }

        QByteArray hmtx;
        for (const int value : { 500, 0, 700, 100, 400, 0 })
        {
            appendU16(&hmtx, value);
        }

        const std::vector<std::pair<QByteArray, QByteArray>> tables = { { "glyf", glyf }, { "head", head }, { "hhea", hhea },
                                                                        { "hmtx", hmtx }, { "loca", loca }, { "maxp", maxp } };
        QByteArray font;
        appendU32(&font, 0x00010000);
        appendU16(&font, int(tables.size()));
        appendU16(&font, 64);                   // searchRange: 4 x 16
        appendU16(&font, 2);                    // entrySelector
        appendU16(&font, int(tables.size()) * 16 - 64);

        quint32 offset = quint32(12 + 16 * tables.size());
        QByteArray body;
        for (const auto& table : tables)
        {
            QByteArray data = table.second;
            while (data.size() % 4 != 0)
            {
                data.append('\0');
            }
            quint32 checksum = 0;
            for (qsizetype i = 0; i < data.size(); i += 4)
            {
                checksum += (quint32(quint8(data[i])) << 24) | (quint32(quint8(data[i + 1])) << 16) | (quint32(quint8(data[i + 2])) << 8) | quint32(quint8(data[i + 3]));
            }
            font.append(table.first);
            appendU32(&font, checksum);
            appendU32(&font, offset);
            appendU32(&font, quint32(table.second.size()));
            offset += quint32(data.size());
            body.append(data);
        }
        return font + body;
    }

    static QByteArray createToUnicode(const QByteArray& codeSpace, const QByteArray& entries)
    {
        return "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CMapName /Test def\n/CMapType 2 def\n1 begincodespacerange\n" + codeSpace +
               "\nendcodespacerange\n" + entries + "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    }

    /// The Type 0 font /FT with the embedded program createTrueTypeProgram: /Identity-H, a CIDFontType2 with
    /// /CIDToGIDMap /Identity, /W [1 [700 400 500]] (the CID 1 -> 0.7, 2 -> 0.4, 3 -> 0.5 of the text space unit),
    /// /ToUnicode <0001> A, <0002> B, <0003> C. The CID 3 has a width and a character, but no glyph in the program.
    static PDFObject addTrueTypeFont(PDFDocumentBuilder* builder)
    {
        using D = ContentTestDocuments;
        const PDFObject program = D::addStreamObject(builder, {}, createTrueTypeProgram());
        const PDFObject descriptor = D::addObject(builder, D::createDictionaryObject({ { "Type", PDFObject::createName("FontDescriptor") },
                                                                                        { "FontName", PDFObject::createName("ABCDEF+TestRectangles") },
                                                                                        { "Flags", PDFObject::createInteger(4) },
                                                                                        { "FontBBox", D::createIntegerArrayObject({ 0, 0, 600, 700 }) },
                                                                                        { "ItalicAngle", PDFObject::createInteger(0) },
                                                                                        { "Ascent", PDFObject::createInteger(800) },
                                                                                        { "Descent", PDFObject::createInteger(-200) },
                                                                                        { "CapHeight", PDFObject::createInteger(700) },
                                                                                        { "StemV", PDFObject::createInteger(80) },
                                                                                        { "FontFile2", program } }));
        const PDFObject descendant = D::addObject(builder, D::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                                        { "Subtype", PDFObject::createName("CIDFontType2") },
                                                                                        { "BaseFont", PDFObject::createName("ABCDEF+TestRectangles") },
                                                                                        { "CIDSystemInfo", D::createDictionaryObject({ { "Registry", PDFObject::createString("Adobe") },
                                                                                                                                       { "Ordering", PDFObject::createString("Identity") },
                                                                                                                                       { "Supplement", PDFObject::createInteger(0) } }) },
                                                                                        { "FontDescriptor", descriptor },
                                                                                        { "W", D::createArrayObject({ PDFObject::createInteger(1), D::createIntegerArrayObject({ 700, 400, 500 }) }) },
                                                                                        { "DW", PDFObject::createInteger(1000) },
                                                                                        { "CIDToGIDMap", PDFObject::createName("Identity") } }));
        const QByteArray toUnicode = createToUnicode("<0000> <FFFF>", "3 beginbfchar\n<0001> <0041>\n<0002> <0042>\n<0003> <0043>\nendbfchar\n");
        return D::addObject(builder, D::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                 { "Subtype", PDFObject::createName("Type0") },
                                                                 { "BaseFont", PDFObject::createName("ABCDEF+TestRectangles") },
                                                                 { "Encoding", PDFObject::createName("Identity-H") },
                                                                 { "DescendantFonts", D::createArrayObject({ descendant }) },
                                                                 { "ToUnicode", D::addStreamObject(builder, {}, toUnicode) } }));
    }

    /// The Type 0 font /FR: the descendant of addType0FontObject (not embedded), /Identity-H, /ToUnicode of one
    /// range <0041> <0045> <0041> (the codes 0x41 ... 0x45 are the characters A ... E)
    static PDFObject addRangeFont(PDFDocumentBuilder* builder)
    {
        using D = ContentTestDocuments;
        const QByteArray toUnicode = createToUnicode("<0000> <FFFF>", "1 beginbfrange\n<0041> <0045> <0041>\nendbfrange\n");
        return D::addObject(builder, D::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                 { "Subtype", PDFObject::createName("Type0") },
                                                                 { "BaseFont", PDFObject::createName("Helvetica") },
                                                                 { "Encoding", PDFObject::createName("Identity-H") },
                                                                 { "DescendantFonts", D::createArrayObject({ D::addDescendantFontObject(builder) }) },
                                                                 { "ToUnicode", D::addStreamObject(builder, {}, toUnicode) } }));
    }

    /// The simple font /FU: Type 1 Helvetica, not embedded, /FirstChar 65 /LastChar 66 /Widths [700 650],
    /// WinAnsiEncoding, a /ToUnicode of the one entry <41> -> A (the code 66 has no entry)
    static PDFObject addOneEntryFont(PDFDocumentBuilder* builder)
    {
        using D = ContentTestDocuments;
        const QByteArray toUnicode = createToUnicode("<00> <FF>", "1 beginbfchar\n<41> <0041>\nendbfchar\n");
        return D::addObject(builder, D::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                 { "Subtype", PDFObject::createName("Type1") },
                                                                 { "BaseFont", PDFObject::createName("Helvetica") },
                                                                 { "FirstChar", PDFObject::createInteger(65) },
                                                                 { "LastChar", PDFObject::createInteger(66) },
                                                                 { "Widths", D::createIntegerArrayObject({ 700, 650 }) },
                                                                 { "Encoding", PDFObject::createName("WinAnsiEncoding") },
                                                                 { "ToUnicode", D::addStreamObject(builder, {}, toUnicode) } }));
    }

    /// A page with \p content: /Font << /F1 (addSimpleFontObject: A 700, B 650) /T3 (addType3FontObject) /F0
    /// (addType0FontObject) /FT (addTrueTypeFont) /FR (addRangeFont) /FU (addOneEntryFont) >>, /Properties << /L1
    /// an optional content group >>
    static PDFDocument createDocument(QByteArray content)
    {
        return ContentTestDocuments::createDocument(std::move(content), [](PDFDocumentBuilder* builder)
        {
            using D = ContentTestDocuments;
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "F1", D::addSimpleFontObject(builder) },
                                                                                             { "T3", D::addType3FontObject(builder) },
                                                                                             { "F0", D::addType0FontObject(builder) },
                                                                                             { "FT", addTrueTypeFont(builder) },
                                                                                             { "FR", addRangeFont(builder) },
                                                                                             { "FU", addOneEntryFont(builder) } }));
            const PDFObject layer = D::addObject(builder, D::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("L1") } }));
            resources.addEntry(PDFInplaceOrMemoryString("Properties"), D::createDictionaryObject({ { "L1", layer } }));
            return resources;
        });
    }

    static PDFContentColorValue rgb(PDFReal r, PDFReal g, PDFReal b)
    {
        PDFContentColorValue color;
        color.deviceSpace = "DeviceRGB";
        color.components = { r, g, b };
        return color;
    }

    static PDFContentColorValue cmyk(PDFReal c, PDFReal m, PDFReal y, PDFReal k)
    {
        PDFContentColorValue color;
        color.deviceSpace = "DeviceCMYK";
        color.components = { c, m, y, k };
        return color;
    }

    static std::map<PDFContentStateProperty, PDFContentStateValue> fill(const PDFContentColorValue& color)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Color;
        value.color = color;
        return { { PDFContentStateProperty::FillColor, value } };
    }

    /// The glyphs of the text shows of a container: the origin on the page (the text matrix of the tree builder
    /// mapped by the current transformation matrix of the show) and the fill color of the show
    static std::vector<std::pair<QPointF, QColor>> glyphs(const ContentTextCommandsFixture& fixture)
    {
        std::vector<std::pair<QPointF, QColor>> result;
        for (const PDFContentNodePointer& show : fixture.nodes(PDFContentNodeKind::TextShow))
        {
            const QTransform matrix = show->getState()->getCurrentTransformationMatrix();
            for (const PDFContentTextItem& item : show->getData().textItems)
            {
                if (item.kind == PDFContentTextItem::Kind::Glyph)
                {
                    result.emplace_back((item.textMatrix * matrix).map(QPointF(0.0, 0.0)), show->getState()->getState().getFillColor());
                }
            }
        }
        return result;
    }

    /// The paths of a container: the box of the geometry on the page and the fill color
    static std::vector<std::pair<QRectF, QColor>> paths(const ContentTextCommandsFixture& fixture)
    {
        std::vector<std::pair<QRectF, QColor>> result;
        for (const PDFContentNodePointer& path : fixture.nodes(PDFContentNodeKind::Path))
        {
            const QTransform matrix = path->getState()->getCurrentTransformationMatrix();
            result.emplace_back(matrix.mapRect(path->getData().path.getBoundingBox()), path->getState()->getState().getFillColor());
        }
        return result;
    }

    static bool isNear(PDFReal value, PDFReal expected) { return std::abs(value - expected) <= 0.001; }
    static bool isAt(const QPointF& point, PDFReal x, PDFReal y) { return isNear(point.x(), x) && isNear(point.y(), y); }
    static bool isBox(const QRectF& box, PDFReal x0, PDFReal y0, PDFReal x1, PDFReal y1)
    {
        return isNear(box.left(), x0) && isNear(box.top(), y0) && isNear(box.right(), x1) && isNear(box.bottom(), y1);
    }
    static bool isColor(const QColor& color, int r, int g, int b) { return color.red() == r && color.green() == g && color.blue() == b; }

    /// The data of the /ToUnicode of the font of a glyph of a model, as the session sees it (FX10: a replaced object)
    static QByteArray getToUnicode(const ContentTextCommandsFixture& fixture, const PDFContentTextModel& model, size_t item)
    {
        const PDFObject font = fixture.session()->getObject(model.getRuns()[model.getItems()[item].run].fontObject);
        if (!font.isDictionary())
        {
            return QByteArray();
        }
        const PDFObject toUnicode = fixture.session()->getObject(font.getDictionary()->get("ToUnicode"));
        return toUnicode.isStream() ? fixture.document()->getDecodedStream(toUnicode.getStream()) : QByteArray();
    }

    /// The glyph procedures (Type 3 streams with d0) among the new objects of the session
    static size_t getGlyphProcedureCount(const ContentTextCommandsFixture& fixture)
    {
        size_t count = 0;
        const PDFContentEditSnapshotPointer snapshot = fixture.session()->createSnapshot();
        for (const auto& item : snapshot->newObjects)
        {
            if (item.second.isStream() && item.second.getStream()->getContent()->contains(" 0 d0\n"))
            {
                ++count;
            }
        }
        return count;
    }
};

/// FX10: a document of several pages, whose resources name the same font objects, and a session over it
class ContentTextCommandsPagesFixture
{
public:
    using D = ContentTestDocuments;

    /// The references of the fonts of createDocument
    struct Fonts
    {
        PDFObjectReference simple;      ///< /F1: addSimpleFontObject (no /ToUnicode; A, B, C = Euro, D = space)
        PDFObjectReference oneEntry;    ///< /FU: ContentTextCommandsTestData::addOneEntryFont
        PDFObjectReference sharedA;     ///< /FA: Type 1 Helvetica, /FirstChar 65 /LastChar 66 /Widths [700 650], WinAnsi, /ToUnicode = sharedMap
        PDFObjectReference sharedB;     ///< /FB: the same with the same /ToUnicode
        PDFObjectReference sharedMap;   ///< The map <41> A, <42> B of /FA and /FB
        PDFObjectReference type0;       ///< /FN: Type 0, Identity-H, the descendant of addDescendantFontObject, no /ToUnicode
    };

    /// Pages [0 0 200 200] with the contents \p pages; each page has its own /Resources << /Font << /F1 /FU /FA /FB /FN >> >>
    static PDFDocument createDocument(const QList<QByteArray>& pages, Fonts* fonts)
    {
        PDFDocumentBuilder builder;
        Fonts result;
        result.simple = D::addSimpleFontObject(&builder).getReference();
        result.oneEntry = ContentTextCommandsTestData::addOneEntryFont(&builder).getReference();
        result.sharedMap = D::addStreamObject(&builder, {}, ContentTextCommandsTestData::createToUnicode("<00> <FF>", "2 beginbfchar\n<41> <0041>\n<42> <0042>\nendbfchar\n")).getReference();
        for (PDFObjectReference* shared : { &result.sharedA, &result.sharedB })
        {
            *shared = D::addObject(&builder, D::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                         { "Subtype", PDFObject::createName("Type1") },
                                                                         { "BaseFont", PDFObject::createName("Helvetica") },
                                                                         { "FirstChar", PDFObject::createInteger(65) },
                                                                         { "LastChar", PDFObject::createInteger(66) },
                                                                         { "Widths", D::createIntegerArrayObject({ 700, 650 }) },
                                                                         { "Encoding", PDFObject::createName("WinAnsiEncoding") },
                                                                         { "ToUnicode", PDFObject::createReference(result.sharedMap) } })).getReference();
        }
        result.type0 = D::addObject(&builder, D::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                          { "Subtype", PDFObject::createName("Type0") },
                                                                          { "BaseFont", PDFObject::createName("Helvetica") },
                                                                          { "Encoding", PDFObject::createName("Identity-H") },
                                                                          { "DescendantFonts", D::createArrayObject({ D::addDescendantFontObject(&builder) }) } })).getReference();

        for (const QByteArray& content : pages)
        {
            const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            PDFDictionaryBuilder fontDictionary;
            fontDictionary.addEntry(PDFInplaceOrMemoryString("F1"), PDFObject::createReference(result.simple));
            fontDictionary.addEntry(PDFInplaceOrMemoryString("FU"), PDFObject::createReference(result.oneEntry));
            fontDictionary.addEntry(PDFInplaceOrMemoryString("FA"), PDFObject::createReference(result.sharedA));
            fontDictionary.addEntry(PDFInplaceOrMemoryString("FB"), PDFObject::createReference(result.sharedB));
            fontDictionary.addEntry(PDFInplaceOrMemoryString("FN"), PDFObject::createReference(result.type0));
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fontDictionary)));
            PDFDictionaryBuilder update;
            update.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
            update.addEntry(PDFInplaceOrMemoryString("Contents"), D::addStreamObject(&builder, {}, content));
            builder.mergeTo(page, PDFObject::createDictionary(std::move(update)));
        }

        if (fonts)
        {
            *fonts = result;
        }
        return builder.build();
    }

    explicit ContentTextCommandsPagesFixture(const PDFDocument& document) :
        m_document(new PDFDocument(document)),
        m_session(new PDFContentEditSession(m_document, PDFCMSPointer(), nullptr))
    {

    }

    PDFContentEditSession* session() const { return m_session.get(); }
    const PDFDocument* document() const { return m_document.data(); }
    PDFContentContainerKey page(PDFInteger index) const { return m_session->getPageKey(index); }

    bool load(PDFInteger index) const
    {
        QString errorText;
        return m_session->loadContainer(page(index), nullptr, &errorText);
    }

    /// The text object \p index of a page (the order of the content)
    PDFContentNodeReference text(PDFInteger pageIndex, size_t index) const
    {
        const PDFContentContainerPointer container = m_session->getContainer(page(pageIndex));
        const std::vector<PDFContentNodeId> texts = container ? PDFContentTextSearch::getTextObjects(*container) : std::vector<PDFContentNodeId>();
        return index < texts.size() ? PDFContentNodeReference{ page(pageIndex), texts[index] } : PDFContentNodeReference();
    }

    /// The texts of the text objects of a loaded page
    std::vector<QString> texts(PDFInteger pageIndex) const
    {
        std::vector<QString> result;
        const PDFContentContainerPointer container = m_session->getContainer(page(pageIndex));
        if (container)
        {
            for (const PDFContentNodeId id : PDFContentTextSearch::getTextObjects(*container))
            {
                result.push_back(PDFContentTextModel::create(*container, id).getText());
            }
        }
        return result;
    }

    bool execute(const PDFContentCommandPointer& command, QString* errorText = nullptr) const
    {
        QString text;
        const bool result = m_session->execute(command, &text);
        if (errorText)
        {
            *errorText = text;
        }
        return result;
    }

    /// The whole document written from the snapshot (PDFContentDocumentWriter::write) and built
    PDFDocument write(PDFContentWriteResult* result = nullptr) const
    {
        PDFDocumentBuilder builder(m_document.data());
        const PDFContentWriteResult writeResult = PDFContentDocumentWriter::write(m_document.data(), *m_session->createSnapshot(), &builder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
        if (result)
        {
            *result = writeResult;
        }
        return builder.build();
    }

    /// The decoded data of the /ToUnicode of a font of a document
    static QByteArray getToUnicode(const PDFDocument& document, PDFObjectReference font)
    {
        const PDFObject fontObject = document.getObjectByReference(font);
        const PDFObject toUnicode = fontObject.isDictionary() ? document.getObject(fontObject.getDictionary()->get("ToUnicode")) : PDFObject();
        return toUnicode.isStream() ? document.getDecodedStream(toUnicode.getStream()) : QByteArray();
    }

private:
    PDFDocumentPointer m_document;
    std::unique_ptr<PDFContentEditSession> m_session;
};

/// FX10: a command of the test, which replaces one object (the checks of PDFContentCommandWork::replaceObject)
class ContentTextCommandsReplaceCommand : public PDFContentModelCommand
{
public:
    explicit ContentTextCommandsReplaceCommand(PDFObjectReference reference, PDFObject object) :
        m_reference(reference),
        m_object(std::move(object))
    {

    }

    virtual QString getText() const override { return QStringLiteral("Replace"); }
    virtual QByteArray getType() const override { return QByteArray("test_replace"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

protected:
    virtual bool compute(Work& work, QString* errorText) override { return work.replaceObject(m_reference, m_object, errorText); }

private:
    PDFObjectReference m_reference;
    PDFObject m_object;
};

class ContentTextCommandsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void splitKeepsMoveAndColor();
    void mergeKeepsMovesAndColors();
    void convertKeepsMoveAndColor();
    void partChangedAfterWhole();
    void cmykColorAsOnPage();
    void refusalsWithTheirTexts();
    void clipFlagsFollowRenderingMode();
    void clippingTextMovedInPlace();
    void clippingTextRestyledInPlace();
    void glyphUnicodeTwiceInOneFont();
    void toUnicodeWithoutDuplicate();
    void convertKeepsMarkedContentAndGeometry();
    void mergeKeepsTheOrder();
    void fallbackGlyphsShared();
    void sharedGlyphsSurviveUndo();
    void versionMapOfFallbackFonts();
    void oneFallbackFontAfterWrite();
    void fallbackFontNameAndSubsetting();
    void embeddedSubsetGlyphCheck();
    void applyRevertApply();
    void jsonRefusals();

    // FX10
    void glyphUnicodeForTheWholeFont();
    void glyphUnicodeAfterWriteAndRead();
    void glyphUnicodeOfSharedMap();
    void glyphUnicodeOfFontsWithoutMap();
    void glyphUnicodeTwiceAndUndoneTwice();
    void glyphUnicodeJsonRoundTrip();
    void replacedObjectRefusals();
    void replacedObjectWriteChecks();
    void glyphUnicodeCostIsOnePass();
    void manyLineBreaksInOnePass();
    void lineBreaksOfAPastedText();
    void typingAtTheStartOfALine();

    // FX12a
    void replaceAtTheStartOfALine_data();
    void replaceAtTheStartOfALine();
    void replaceAWholeLine_data();
    void replaceAWholeLine();
    void replaceAtALineStartTakesItsLine();
    void replaceManyRangesInOnePass();
    void copyOfAFontWithANewGlyphValue();
    void clipOfMarkedContentAroundAText();
    void dirtyPagesOfAReplacedFontOncePerVersion();
    void mergeCoverUsesTheDrawnBoxes();
    void mergeOfManyTextsInOnePass();
    void documentWithReplacedObjectsForTheIndex();

private:
    using Data = ContentTextCommandsTestData;

    /// The texts of the lines of a model (each without white space at its ends)
    static QStringList getLineTexts(const PDFContentTextModel& model)
    {
        QStringList result;
        for (const PDFContentTextLine& line : model.getLines())
        {
            result.push_back(model.getText(line.firstItem, line.itemCount).trimmed());
        }
        return result;
    }

    /// The origins of the glyphs of the page written from the session and read again by the tree builder
    static QList<QPointF> getWrittenOrigins(const ContentTextCommandsFixture& fixture)
    {
        QList<QPointF> result;
        const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
        if (reread)
        {
            for (const std::pair<QPointF, QColor>& glyph : Data::glyphs(*reread))
            {
                result.push_back(glyph.first);
            }
        }
        return result;
    }

    static bool isSameOrigins(const QList<QPointF>& origins, const QList<QPointF>& expected)
    {
        if (origins.size() != expected.size())
        {
            return false;
        }
        for (qsizetype i = 0; i < origins.size(); ++i)
        {
            if (!Data::isAt(origins[i], expected[i].x(), expected[i].y()))
            {
                return false;
            }
        }
        return true;
    }

    static QString toString(const QList<QPointF>& points)
    {
        QStringList texts;
        for (const QPointF& point : points)
        {
            texts.push_back(QStringLiteral("(%1 %2)").arg(point.x()).arg(point.y()));
        }
        return texts.join(QLatin1Char(' '));
    }
};

void ContentTextCommandsTest::initTestCase()
{
    // The embedded TrueType program of the test is read (a font without it would be a substitute)
    ContentTextCommandsFixture fixture(Data::createDocument("BT /FT 10 Tf 20 30 Td <00010002> Tj ET"));
    QVERIFY(fixture.isLoaded());
    const PDFContentTextModel model = fixture.model();
    QVERIFY(model.isEditable());
    QCOMPARE(model.getGlyphCount(), size_t(2));
    QVERIFY(model.getItems()[0].outline != nullptr);

    // Stage E7: the family of the rows about the Type 3 fallback fonts (Data::type3Options)
    QVERIFY(pdftest::ContentTestFonts::registerVariableFamily());
}

void ContentTextCommandsTest::splitKeepsMoveAndColor()
{
    // R9-1: "AB" at (20, 30), /F1 10 (A 0.7 x 10 = 7), moved by (5, 7) and filled blue, split behind A: A at (25, 37),
    // B at (20 + 7 + 5, 37) = (32, 37), both blue - in the written content, without a wrap around either part
    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (AB) Tj ET"));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createTransform({ fixture.text() }, QTransform::fromTranslate(5, 7))));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text() }, Data::fill(Data::rgb(0, 0, 1)))));
    QVERIFY(fixture.execute(PDFContentTextCommands::createSplitText(fixture.text(), 1)));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(2));
    for (const PDFContentNodePointer& text : fixture.nodes(PDFContentNodeKind::TextObject))
    {
        QVERIFY(!text->getOverride());
    }

    const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
    QVERIFY(reread);
    const std::vector<std::pair<QPointF, QColor>> glyphs = Data::glyphs(*reread);
    QCOMPARE(glyphs.size(), size_t(2));
    QVERIFY(Data::isAt(glyphs[0].first, 25, 37));
    QVERIFY(Data::isAt(glyphs[1].first, 32, 37));
    QVERIFY(Data::isColor(glyphs[0].second, 0, 0, 255));
    QVERIFY(Data::isColor(glyphs[1].second, 0, 0, 255));
}

void ContentTextCommandsTest::mergeKeepsMovesAndColors()
{
    // R9-1: A at (20, 30) filled blue, B at (60, 30) moved by (0, 10) and filled red; merged: one text object, A at
    // (20, 30) blue, B at (60, 40) red
    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET BT /F1 10 Tf 60 30 Td (B) Tj ET"));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text(0) }, Data::fill(Data::rgb(0, 0, 1)))));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createTransform({ fixture.text(1) }, QTransform::fromTranslate(0, 10))));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text(1) }, Data::fill(Data::rgb(1, 0, 0)))));
    QVERIFY(fixture.execute(PDFContentTextCommands::createMergeTexts({ fixture.text(0), fixture.text(1) })));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(1));
    QVERIFY(!fixture.nodes(PDFContentNodeKind::TextObject).front()->getOverride());

    const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
    QCOMPARE(reread->nodes(PDFContentNodeKind::TextObject).size(), size_t(1));
    const std::vector<std::pair<QPointF, QColor>> glyphs = Data::glyphs(*reread);
    QCOMPARE(glyphs.size(), size_t(2));
    QVERIFY(Data::isAt(glyphs[0].first, 20, 30));
    QVERIFY(Data::isAt(glyphs[1].first, 60, 40));
    QVERIFY(Data::isColor(glyphs[0].second, 0, 0, 255));
    QVERIFY(Data::isColor(glyphs[1].second, 255, 0, 0));
}

void ContentTextCommandsTest::convertKeepsMoveAndColor()
{
    // R9-1: /FT 10 at (20, 30): the glyph 1 [100 0 600 500] x 0.01 at x 20 is [21 30 26 35], the glyph 2 [0 0 300 700]
    // at x 20 + 7 = 27 is [27 30 30 37]; moved by (5, 7) and filled blue, the paths are [26 37 31 42] and
    // [32 37 35 44], blue
    ContentTextCommandsFixture fixture(Data::createDocument("BT /FT 10 Tf 20 30 Td <00010002> Tj ET"));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createTransform({ fixture.text() }, QTransform::fromTranslate(5, 7))));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text() }, Data::fill(Data::rgb(0, 0, 1)))));
    QVERIFY(fixture.execute(PDFContentTextCommands::createConvertTextToPaths({ fixture.text() })));
    QVERIFY(fixture.nodes(PDFContentNodeKind::TextObject).empty());

    const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
    const std::vector<std::pair<QRectF, QColor>> paths = Data::paths(*reread);
    QCOMPARE(paths.size(), size_t(2));
    QVERIFY2(Data::isBox(paths[0].first, 26, 37, 31, 42), qPrintable(QStringLiteral("%1 %2 %3 %4").arg(paths[0].first.left()).arg(paths[0].first.top()).arg(paths[0].first.right()).arg(paths[0].first.bottom())));
    QVERIFY(Data::isBox(paths[1].first, 32, 37, 35, 44));
    QVERIFY(Data::isColor(paths[0].second, 0, 0, 255));
    QVERIFY(Data::isColor(paths[1].second, 0, 0, 255));
}

void ContentTextCommandsTest::partChangedAfterWhole()
{
    // R9-2: "AB" filled blue as a whole (the override of the text), then B red by the card Text: A blue, B red; the
    // override does not hold the fill color any more. The rendering mode the same way: the whole text stroked too
    // (mode 2, fill and stroke), then B filled only (mode 0).
    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (AB) Tj ET"));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text() }, Data::fill(Data::rgb(0, 0, 1)), PDFContentPaintSwitches{ std::nullopt, true })));
    PDFContentTextProperties properties;
    properties.fillColor = Data::rgb(1, 0, 0);
    properties.renderingMode = TextRenderingMode::Fill;
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 1, 1, properties)));
    const PDFContentStateOverride* override = fixture.nodes(PDFContentNodeKind::TextObject).front()->getOverride();
    QVERIFY(!override || (!override->properties.count(PDFContentStateProperty::FillColor) && !override->properties.count(PDFContentStateProperty::TextRenderingMode)));

    const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
    const std::vector<std::pair<QPointF, QColor>> glyphs = Data::glyphs(*reread);
    QCOMPARE(glyphs.size(), size_t(2));
    QVERIFY(Data::isColor(glyphs[0].second, 0, 0, 255));
    QVERIFY(Data::isColor(glyphs[1].second, 255, 0, 0));
    const PDFContentTextModel model = reread->model();
    QCOMPARE(model.getRangeState(0, 1).renderingMode, std::optional<TextRenderingMode>(TextRenderingMode::FillStroke));
    QCOMPARE(model.getRangeState(1, 1).renderingMode, std::optional<TextRenderingMode>(TextRenderingMode::Fill));
}

void ContentTextCommandsTest::cmykColorAsOnPage()
{
    // The fill (0.5, 0.2, 0, 0.4) of the part A set by the card Text and the one of the whole text baked by it: without a
    // color management the canvas shows (0.1, 0.4, 0.6) = (25.5, 102, 153) by ISO 32000-2, 10.4.2.5, with one its color,
    // as the page has it when the written document is read again
    for (const bool isManaged : { false, true })
    {
        const PDFCMSPointer cms(isManaged ? new ContentTextCommandsTestCms() : new PDFCMSGeneric());
        ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (AB) Tj ET"), cms);
        QVERIFY(fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text() }, Data::fill(Data::cmyk(0.5, 0.2, 0.0, 0.4)))));
        QVERIFY(fixture.execute(PDFContentTextCommands::createSplitText(fixture.text(), 1)));
        PDFContentTextProperties properties;
        properties.fillColor = Data::cmyk(0.5, 0.2, 0.0, 0.4);
        QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(0), 0, 1, properties)));

        const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread(cms);
        for (const ContentTextCommandsFixture* shown : { static_cast<const ContentTextCommandsFixture*>(&fixture), static_cast<const ContentTextCommandsFixture*>(reread.get()) })
        {
            const std::vector<std::pair<QPointF, QColor>> glyphs = Data::glyphs(*shown);
            QCOMPARE(glyphs.size(), size_t(2));
            for (const std::pair<QPointF, QColor>& glyph : glyphs)
            {
                const QColor color = glyph.second.toRgb();
                QVERIFY2(isManaged ? color == QColor(10, 200, 30) : std::abs(color.redF() - 0.1) < 1e-3 && std::abs(color.greenF() - 0.4) < 1e-3 && std::abs(color.blueF() - 0.6) < 1e-3, qPrintable(color.name()));
            }
        }
    }
}

void ContentTextCommandsTest::refusalsWithTheirTexts()
{
    // R9-6: the clip of a text is the union of its glyphs (ISO 32000-2, 9.3.6) - split and merge would change it
    ContentTextCommandsFixture clipping(Data::createDocument("BT 7 Tr /F1 10 Tf 20 30 Td (AB) Tj ET BT 7 Tr /F1 10 Tf 60 30 Td (A) Tj ET 0 0 100 100 re f"));
    QString errorText;
    QVERIFY(!clipping.execute(PDFContentTextCommands::createSplitText(clipping.text(), 1), &errorText));
    QCOMPARE(errorText, QStringLiteral("A text, which adds to the clipping path, cannot be split."));
    QVERIFY(!clipping.execute(PDFContentTextCommands::createMergeTexts({ clipping.text(0), clipping.text(1) }), &errorText));
    QCOMPARE(errorText, QStringLiteral("A text, which adds to the clipping path, cannot be merged."));

    // R9-15: a filled rectangle between the texts over B
    ContentTextCommandsFixture covered(Data::createDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET 0 0 1 rg 50 25 30 20 re f BT /F1 10 Tf 60 30 Td (B) Tj ET"));
    QVERIFY(!covered.execute(PDFContentTextCommands::createMergeTexts({ covered.text(0), covered.text(1) }), &errorText));
    QCOMPARE(errorText, QStringLiteral("The texts cannot be merged, because an object between them would cover the merged text."));
}

void ContentTextCommandsTest::clipFlagsFollowRenderingMode()
{
    // R9-7: the mode 4 (fill, add to the clipping path) for the whole text: the text object and its shows clip
    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (AB) Tj ET 0 0 100 100 re f"));
    PDFContentTextProperties properties;
    properties.renderingMode = TextRenderingMode::FillClip;
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 2, properties)));
    const PDFContentNodePointer text = fixture.nodes(PDFContentNodeKind::TextObject).front();
    QVERIFY(text->hasClipEffect());
    QVERIFY(text->getData().clipsByText);
    QVERIFY(text->getLeak().isClipChanged);
    for (const PDFContentNodePointer& show : fixture.nodes(PDFContentNodeKind::TextShow))
    {
        QVERIFY(show->hasClipEffect());
    }
    QVERIFY(fixture.reread()->nodes(PDFContentNodeKind::TextObject).front()->hasClipEffect());

    // Back to the mode 0: nothing clips
    properties.renderingMode = TextRenderingMode::Fill;
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 2, properties)));
    QVERIFY(!fixture.nodes(PDFContentNodeKind::TextObject).front()->hasClipEffect());
    QVERIFY(!fixture.nodes(PDFContentNodeKind::TextObject).front()->getLeak().isClipChanged);
    for (const PDFContentNodePointer& show : fixture.nodes(PDFContentNodeKind::TextShow))
    {
        QVERIFY(!show->hasClipEffect());
    }

    // A moved text set to clip: the move goes into the glyphs (R-1: a clipping text has no wrap) - A at (25, 37)
    ContentTextCommandsFixture moved(Data::createDocument("BT /F1 10 Tf 20 30 Td (AB) Tj ET"));
    QVERIFY(moved.execute(PDFContentCommandFactory::createTransform({ moved.text() }, QTransform::fromTranslate(5, 7))));
    properties.renderingMode = TextRenderingMode::FillClip;
    QVERIFY(moved.execute(PDFContentTextCommands::createSetTextProperties(moved.text(), 0, 2, properties)));
    QVERIFY(!moved.nodes(PDFContentNodeKind::TextObject).front()->getOverride());
    QVERIFY(moved.nodes(PDFContentNodeKind::TextObject).front()->hasClipEffect());
    const std::vector<std::pair<QPointF, QColor>> glyphs = Data::glyphs(*moved.reread());
    QVERIFY(Data::isAt(glyphs[0].first, 25, 37));
    QVERIFY(Data::isAt(glyphs[1].first, 32, 37));
}

void ContentTextCommandsTest::clippingTextMovedInPlace()
{
    // R9-8: a text of the mode 7 (clip only) at (20, 30) and a rectangle behind it, which it clips. Moved by
    // (10, 20): A at (30, 50), B at (37, 50); the text still clips, has no wrap, the rectangle stays [0 0 100 100]
    ContentTextCommandsFixture fixture(Data::createDocument("BT 7 Tr /F1 10 Tf 20 30 Td (AB) Tj ET 0 0 1 rg 0 0 100 100 re f"));
    const QByteArray original = fixture.content();
    QVERIFY(fixture.nodes(PDFContentNodeKind::TextObject).front()->hasClipEffect());

    const PDFContentCommandPointer command = PDFContentCommandFactory::createTransform({ fixture.text() }, QTransform::fromTranslate(10, 20));
    QVERIFY(fixture.execute(command));
    QVERIFY(!fixture.nodes(PDFContentNodeKind::TextObject).front()->getOverride());
    QVERIFY(fixture.nodes(PDFContentNodeKind::TextObject).front()->hasClipEffect());
    const QByteArray moved = fixture.content();
    QVERIFY(!moved.contains(" cm"));

    {
        const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
        const std::vector<std::pair<QPointF, QColor>> glyphs = Data::glyphs(*reread);
        QCOMPARE(glyphs.size(), size_t(2));
        QVERIFY(Data::isAt(glyphs[0].first, 30, 50));
        QVERIFY(Data::isAt(glyphs[1].first, 37, 50));
        QVERIFY(reread->nodes(PDFContentNodeKind::TextObject).front()->hasClipEffect());
        const std::vector<std::pair<QRectF, QColor>> paths = Data::paths(*reread);
        QCOMPARE(paths.size(), size_t(1));
        QVERIFY(Data::isBox(paths[0].first, 0, 0, 100, 100));
        QVERIFY(Data::isColor(paths[0].second, 0, 0, 255));
    }

    // Undo gives the bytes before, redo the moved ones
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.content(), original);
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.content(), moved);

    // The JSON of the move reads back and moves again (by (10, 20) more: A at (40, 70))
    std::vector<QString> errors;
    const PDFContentCommandPointer read = PDFContentCommandFactory::fromJson(command->toJson(), fixture.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY(read);
    QVERIFY(fixture.execute(read));
    QVERIFY(Data::isAt(Data::glyphs(*fixture.reread())[0].first, 40, 70));

    // Two moves of a drag merge into one step: one undo gives the bytes before the drag
    ContentTextCommandsFixture dragged(Data::createDocument("BT 7 Tr /F1 10 Tf 20 30 Td (AB) Tj ET 0 0 1 rg 0 0 100 100 re f"));
    QVERIFY(dragged.execute(PDFContentCommandFactory::createTransform({ dragged.text() }, QTransform::fromTranslate(1, 0))));
    QVERIFY(dragged.execute(PDFContentCommandFactory::createTransform({ dragged.text() }, QTransform::fromTranslate(1, 0))));
    QVERIFY(Data::isAt(Data::glyphs(*dragged.reread())[0].first, 22, 30));
    QVERIFY(dragged.session()->undo().has_value());
    QCOMPARE(dragged.content(), original);

    // A group with such a text moves it as its leaf: A at (25, 35)
    ContentTextCommandsFixture group(Data::createDocument("q BT 7 Tr /F1 10 Tf 20 30 Td (AB) Tj ET Q 0 0 100 100 re f"));
    const std::vector<PDFContentNodePointer> groups = group.nodes(PDFContentNodeKind::Group);
    QCOMPARE(groups.size(), size_t(1));
    QVERIFY(group.execute(PDFContentCommandFactory::createTransform({ PDFContentNodeReference{ group.page(), groups.front()->getId() } }, QTransform::fromTranslate(5, 5))));
    QVERIFY(Data::isAt(Data::glyphs(*group.reread())[0].first, 25, 35));
}

void ContentTextCommandsTest::clippingTextRestyledInPlace()
{
    // R9-8: a text of the mode 4 (fill, clip) filled red and stroked too: the mode 6 (fill, stroke, clip), red,
    // rewritten in place (no wrap); it still clips
    ContentTextCommandsFixture fixture(Data::createDocument("BT 4 Tr /F1 10 Tf 20 30 Td (AB) Tj ET 0 0 100 100 re f"));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text() }, Data::fill(Data::rgb(1, 0, 0)), PDFContentPaintSwitches{ std::nullopt, true })));
    QVERIFY(!fixture.nodes(PDFContentNodeKind::TextObject).front()->getOverride());

    const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
    const PDFContentTextModel model = reread->model();
    QCOMPARE(model.getRangeState(0, 2).renderingMode, std::optional<TextRenderingMode>(TextRenderingMode::FillStrokeClip));
    for (const std::pair<QPointF, QColor>& glyph : Data::glyphs(*reread))
    {
        QVERIFY(Data::isColor(glyph.second, 255, 0, 0));
    }
    QVERIFY(reread->nodes(PDFContentNodeKind::TextObject).front()->hasClipEffect());

    // The same values again change nothing
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentCommandFactory::createSetAppearance({ fixture.text() }, Data::fill(Data::rgb(1, 0, 0)), PDFContentPaintSwitches{ std::nullopt, true }), &errorText));
}

void ContentTextCommandsTest::glyphUnicodeTwiceInOneFont()
{
    // R9-9: two glyphs of one font get Unicode values one after the other (the second change reads the font made by
    // the first one through the session)
    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf (AB) Tj ET"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 0, QStringLiteral("X"))));
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 1, QStringLiteral("Y"))));
    QCOMPARE(fixture.model().getText(), QStringLiteral("XY"));
    QCOMPARE(fixture.reread()->model().getText(), QStringLiteral("XY"));

    // A Type 3 font of the document stays a font of the document: its second glyph is changed too, its font is no
    // fallback font of the provider
    ContentTextCommandsFixture type3(Data::createDocument("BT /T3 10 Tf (AB) Tj ET"));
    QVERIFY(type3.execute(PDFContentTextCommands::createSetGlyphUnicode(type3.text(), 0, QStringLiteral("X"))));
    QString errorText;
    QVERIFY2(type3.execute(PDFContentTextCommands::createSetGlyphUnicode(type3.text(), 1, QStringLiteral("Y")), &errorText), qPrintable(errorText));
    const PDFContentTextModel model = type3.model();
    QCOMPARE(model.getText(), QStringLiteral("XY"));
    QVERIFY(!type3.session()->getFontProvider()->isFallbackFont(model.getRuns()[model.getItems()[1].run].fontObject.getReference()));
}

void ContentTextCommandsTest::toUnicodeWithoutDuplicate()
{
    // R9-10: /FR maps <0041> ... <0045> by one range to A ... E; C (<0043>) gets Z: the range is split around it
    // (<0041> <0042> from A, <0044> <0045> from D), one bfchar entry <0043> -> Z, no other mapping of <0043>
    ContentTextCommandsFixture range(Data::createDocument("BT /FR 10 Tf <00410042004300440045> Tj ET"));
    QCOMPARE(range.model().getText(), QStringLiteral("ABCDE"));
    QVERIFY(range.execute(PDFContentTextCommands::createSetGlyphUnicode(range.text(), 2, QStringLiteral("Z"))));
    const QByteArray map = Data::getToUnicode(range, range.model(), 2);
    QVERIFY2(map.contains("<0041> <0042> <0041>\n"), map.constData());
    QVERIFY(map.contains("<0044> <0045> <0044>\n"));
    QVERIFY(map.contains("<0043> <005A>\n"));
    QCOMPARE(map.count("<0043>"), qsizetype(1));
    QVERIFY(!map.contains("<0041> <0045>"));
    QCOMPARE(range.reread()->model().getText(), QStringLiteral("ABZDE"));

    // /F0 has bfchar entries: the entry of <0042> is replaced, not added in front of the old one
    ContentTextCommandsFixture type0(Data::createDocument("BT /F0 10 Tf <00410042> Tj ET"));
    QVERIFY(type0.execute(PDFContentTextCommands::createSetGlyphUnicode(type0.text(), 1, QStringLiteral("Z"))));
    const QByteArray type0Map = Data::getToUnicode(type0, type0.model(), 1);
    QCOMPARE(type0Map.count("<0042>"), qsizetype(1));
    QVERIFY(type0Map.contains("<0042> <005A>\n"));
    QVERIFY(type0Map.contains("<0041> <0041>\n"));

    // A simple font with a map of one entry: A gets "fi" (two code points, 9.10.3: a destination of more code
    // units); the code 66, which the map does not have, stays without an entry (no complete map from the encoding)
    ContentTextCommandsFixture simple(Data::createDocument("BT /FU 10 Tf (AB) Tj ET"));
    QVERIFY(simple.execute(PDFContentTextCommands::createSetGlyphUnicode(simple.text(), 0, QStringLiteral("fi"))));
    const QByteArray simpleMap = Data::getToUnicode(simple, simple.model(), 0);
    QVERIFY2(simpleMap.contains("<41> <00660069>\n"), simpleMap.constData());
    QVERIFY(!simpleMap.contains("<42>"));
    QCOMPARE(simpleMap.count("<41>"), qsizetype(1));
    QVERIFY(simple.reread()->model().getText().startsWith(QStringLiteral("fi")));
}

void ContentTextCommandsTest::convertKeepsMarkedContentAndGeometry()
{
    // R9-12: A in /P << /MCID 3 >>, B in the layer /OC /L1, both inside of BT. The paths: A [21 30 26 35] inside of
    // /P (MCID 3) > /Span << /ActualText (A) >>, B [27 30 30 37] inside of /OC /L1 - the nesting of the text
    ContentTextCommandsFixture fixture(Data::createDocument("BT /FT 10 Tf 20 30 Td /P <</MCID 3>> BDC <0001> Tj EMC /OC /L1 BDC <0002> Tj EMC ET"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createConvertTextToPaths({ fixture.text() })));

    const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
    QVERIFY(reread);
    const std::vector<PDFContentNodePointer> marked = reread->nodes(PDFContentNodeKind::MarkedContent);
    QCOMPARE(marked.size(), size_t(3));
    QCOMPARE(marked[0]->getData().mcid, std::optional<PDFInteger>(3));
    QCOMPARE(marked[1]->getData().tag, QByteArray("Span"));
    QCOMPARE(marked[1]->getData().actualText, std::optional<QString>(QStringLiteral("A")));
    QCOMPARE(marked[1]->getParentId(), marked[0]->getId());
    QCOMPARE(marked[2]->getData().tag, QByteArray("OC"));
    QVERIFY(marked[2]->getData().optionalContent.isValid());

    const std::vector<PDFContentNodePointer> paths = reread->nodes(PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QCOMPARE(paths[0]->getParentId(), marked[1]->getId());
    QCOMPARE(paths[1]->getParentId(), marked[2]->getId());
    const std::vector<std::pair<QRectF, QColor>> boxes = Data::paths(*reread);
    QVERIFY(Data::isBox(boxes[0].first, 21, 30, 26, 35));
    QVERIFY(Data::isBox(boxes[1].first, 27, 30, 30, 37));
}

void ContentTextCommandsTest::mergeKeepsTheOrder()
{
    // R9-15: a rectangle between the texts, which does not touch B ([0 0 5 5]): merged at the place of the first text,
    // the rectangle behind it
    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET 0 0 5 5 re f BT /F1 10 Tf 60 30 Td (B) Tj ET"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createMergeTexts({ fixture.text(0), fixture.text(1) })));
    const std::vector<PDFContentNodePointer>& children = fixture.container()->getRoot()->getChildren();
    QCOMPARE(children.front()->getKind(), PDFContentNodeKind::TextObject);
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(1));
    // The gap of 60 - 27 = 33 between A and B is a spacer wider than a space (0.25 x 10): the text says one space
    QCOMPARE(fixture.model().getText(), QStringLiteral("A B"));
}

void ContentTextCommandsTest::fallbackGlyphsShared()
{
    // R9-16: 50 distinct characters typed one by one (each at the start of the text, so no step merges) into a new
    // text: 50 glyph procedures among the new objects (each version shares the ones of the version before), not
    // 1 + 2 + ... + 50 = 1275
    ContentTextCommandsFixture fixture(Data::createDocument("0 0 1 1 re f"));
    const QString characters = QStringLiteral("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWX");
    QCOMPARE(characters.size(), qsizetype(50));
    const PDFContentNewTextOptions options = Data::type3Options();
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 10), characters.left(1), options)));
    for (qsizetype i = 1; i < characters.size(); ++i)
    {
        QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 0, 0, characters.mid(i, 1), std::nullopt)));
    }
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(50));
    QCOMPARE(Data::getGlyphProcedureCount(fixture), size_t(50));
    QCOMPARE(fixture.reread()->model().getText().size(), qsizetype(50));
}

void ContentTextCommandsTest::sharedGlyphsSurviveUndo()
{
    // R9-16: "a" typed and undone, then "b" typed: the push drops the objects of the undone step - the font named by
    // the text must not share a glyph procedure of it; every /CharProcs entry of the font is an object of the session
    ContentTextCommandsFixture fixture(Data::createDocument("0 0 1 1 re f"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 10), QStringLiteral("x"), Data::type3Options())));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QStringLiteral("a"), std::nullopt)));
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 0, 0, QStringLiteral("b"), std::nullopt)));

    const PDFContentTextModel model = fixture.model();
    std::set<PDFObjectReference> fonts;
    for (const PDFContentTextRun& run : model.getRuns())
    {
        if (run.fontObject.isReference())
        {
            fonts.insert(run.fontObject.getReference());
        }
    }
    QVERIFY(!fonts.empty());
    for (const PDFObjectReference& reference : fonts)
    {
        const PDFObject font = fixture.session()->getNewObject(reference);
        QVERIFY(font.isDictionary());
        const PDFDictionary* charProcs = font.getDictionary()->get("CharProcs").getDictionary();
        QVERIFY(charProcs);
        for (size_t i = 0; i < charProcs->getCount(); ++i)
        {
            QVERIFY(fixture.session()->getNewObject(charProcs->getValue(i).getReference()).isStream());
        }
    }
    // The font of b is the version made by the last step: x, a and b (the codes of a font never change their glyph)
    const PDFObject fontOfB = fixture.session()->getNewObject(model.getRuns()[model.getItems()[0].run].fontObject.getReference());
    QCOMPARE(fontOfB.getDictionary()->get("CharProcs").getDictionary()->getCount(), size_t(3));
    QCOMPARE(fixture.reread()->model().getText(), QStringLiteral("bx"));
}

void ContentTextCommandsTest::versionMapOfFallbackFonts()
{
    // R9-16: two texts typed at different times name two versions of one fallback font; the map of the provider
    // gives the newest version (it has every code of the older one) for the older one. After the undo of the second
    // text its version belongs to an undone step (the next push drops it): the older version is written as itself.
    ContentTextCommandsFixture fixture(Data::createDocument("0 0 1 1 re f"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 10), QStringLiteral("a"), Data::type3Options())));
    const PDFObjectReference first = fixture.model(0).getRuns().front().fontObject.getReference();
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 40), QStringLiteral("b"), Data::type3Options())));
    const PDFObjectReference second = fixture.model(1).getRuns().front().fontObject.getReference();
    QVERIFY(first != second);

    PDFContentFontProvider* provider = fixture.session()->getFontProvider();
    std::map<PDFObjectReference, PDFObjectReference> map = provider->getVersionMap(fixture.session());
    QCOMPARE(map.size(), size_t(1));
    QCOMPARE(map[first], second);

    QVERIFY(fixture.session()->undo().has_value());
    map = provider->getVersionMap(fixture.session());
    QVERIFY(map.empty());

    // A third text after the undo (the push drops the second version): a new version, the first one maps to it
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 70), QStringLiteral("c"), Data::type3Options())));
    const PDFObjectReference third = fixture.model(1).getRuns().front().fontObject.getReference();
    QVERIFY(fixture.session()->getNewObject(second).isNull());
    QVERIFY(!fixture.session()->getNewObject(third).isNull());
    map = provider->getVersionMap(fixture.session());
    QCOMPARE(map.size(), size_t(1));
    QCOMPARE(map[first], third);
}

void ContentTextCommandsTest::oneFallbackFontAfterWrite()
{
    // R9-16, depth of the tests (14): two texts typed at different times name one font object after the write
    // (FX10: the document writer writes the newest version of a fallback font for its older versions)
    ContentTextCommandsFixture fixture(Data::createDocument("0 0 1 1 re f"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 10), QStringLiteral("a"), Data::type3Options())));
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 40), QStringLiteral("b"), Data::type3Options())));
    std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
    QVERIFY(reread);
    QCOMPARE(reread->model(0).getRuns().front().fontObject, reread->model(1).getRuns().front().fontObject);
    QCOMPARE(reread->model(0).getText(), QStringLiteral("a"));
    QCOMPARE(reread->model(1).getText(), QStringLiteral("b"));

    // "c" appended to the first text: its font is a third version (a, b, c). Each of the three names one object.
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(0), 1, 0, QStringLiteral("c"), std::nullopt)));
    const PDFObjectReference newest = fixture.model(0).getRuns().back().fontObject.getReference();
    const PDFObjectReference second = fixture.model(1).getRuns().front().fontObject.getReference();
    QVERIFY(newest != second);
    reread = fixture.reread();
    QVERIFY(reread);
    QCOMPARE(reread->model(0).getText(), QStringLiteral("ac"));
    QCOMPARE(reread->model(1).getText(), QStringLiteral("b"));
    QCOMPARE(reread->model(0).getRuns().front().fontObject, reread->model(1).getRuns().front().fontObject);
    QCOMPARE(reread->model(0).getRuns().size(), size_t(1));

    // Undo of "c": its version belongs to an undone step; the first text names the first version again, which is
    // written as the second one (it has a and b) - still one valid font, both texts read back
    QVERIFY(fixture.session()->undo().has_value());
    reread = fixture.reread();
    QVERIFY(reread);
    QCOMPARE(reread->model(0).getText(), QStringLiteral("a"));
    QCOMPARE(reread->model(1).getText(), QStringLiteral("b"));
    QCOMPARE(reread->model(0).getRuns().front().fontObject, reread->model(1).getRuns().front().fontObject);

    // The writer maps a version only to a version with every glyph of it: the map turned around (the second version
    // to the first one, which lacks b) is not taken - the second text keeps its own font and reads back b
    const PDFContentEditSnapshotPointer snapshot = fixture.session()->createSnapshot();
    PDFContentEditSnapshot reversed = *snapshot;
    QCOMPARE(reversed.fontVersions.size(), size_t(1));
    const PDFObjectReference first = reversed.fontVersions.begin()->first;
    QCOMPARE(reversed.fontVersions.begin()->second, second);
    reversed.fontVersions.clear();
    reversed.fontVersions[second] = first;
    PDFContentWriteResult result;
    const PDFDocumentPointer written = PDFContentDocumentWriter::writePagePreview(fixture.document(), reversed, 0, nullptr, &result);
    QVERIFY(written);
    ContentTextCommandsFixture reversedFixture(*written);
    QCOMPARE(reversedFixture.model(1).getText(), QStringLiteral("b"));
    QVERIFY(reversedFixture.model(0).getRuns().front().fontObject != reversedFixture.model(1).getRuns().front().fontObject);
}

void ContentTextCommandsTest::fallbackFontNameAndSubsetting()
{
    // R9-18: the fallback font is a subset: its /FontName has a tag of six uppercase letters and a plus sign
    // (ISO 32000-2, 9.9.2)
    ContentTextCommandsFixture fixture(Data::createDocument("0 0 1 1 re f"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(10, 10), QStringLiteral("a"), Data::type3Options())));
    const PDFObject font = fixture.session()->getNewObject(fixture.model().getRuns().front().fontObject.getReference());
    QVERIFY(font.isDictionary());
    const PDFObject descriptor = font.getDictionary()->get("FontDescriptor");
    QVERIFY(descriptor.isDictionary());
    const QByteArray fontName = descriptor.getDictionary()->get("FontName").getString();
    QVERIFY2(fontName.size() > 7 && fontName[6] == '+', fontName.constData());
    for (int i = 0; i < 6; ++i)
    {
        QVERIFY(fontName[i] >= 'A' && fontName[i] <= 'Z');
    }

    // fsType (the OpenType specification, OS/2 at the offset 8): the bit 0x0100 forbids a subset, so the font is
    // skipped for a fallback font; embedding itself is not forbidden by it
    QByteArray table(10, '\0');
    QVERIFY(PDFContentFontProvider::isSubsettingPermitted(table));
    table[8] = char(0x01);
    QVERIFY(!PDFContentFontProvider::isSubsettingPermitted(table));
    QVERIFY(PDFContentFontProvider::isEmbeddingPermitted(table));
    table[8] = char(0x00);
    table[9] = char(0x08);
    QVERIFY(PDFContentFontProvider::isSubsettingPermitted(table));
    table[8] = char(0x02);
    QVERIFY(PDFContentFontProvider::isSubsettingPermitted(table));
    QVERIFY(PDFContentFontProvider::isSubsettingPermitted(QByteArray(9, '\xFF')));
}

void ContentTextCommandsTest::embeddedSubsetGlyphCheck()
{
    // Depth of the tests (7), step 1 of typing, condition 2: the embedded program has the
    // glyphs 1 and 2 only; A (<0001>) is written in the font, C (<0003>: a width and a character, no glyph) goes to
    // a fallback font
    ContentTextCommandsFixture fixture(Data::createDocument("BT /FT 10 Tf 20 30 Td <00010002> Tj ET"));
    const std::vector<PDFContentTextEncoding> encodings = PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 2, QStringLiteral("AC"));
    QCOMPARE(encodings.size(), size_t(2));
    QCOMPARE(encodings[0], PDFContentTextEncoding::Font);
    QVERIFY(encodings[1] != PDFContentTextEncoding::Font);

    // Typed: A behind B at 20 + 7 + 4 = 31 in the font (its code <0001>)
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 0, QStringLiteral("A"), std::nullopt)));
    const PDFContentTextModel model = fixture.reread()->model();
    QCOMPARE(model.getText(), QStringLiteral("ABA"));
    QCOMPARE(model.getItems()[2].codeBytes, QByteArray("\x00\x01", 2));
    QVERIFY(Data::isNear(model.getItems()[2].textMatrix.dx(), 31));
}

void ContentTextCommandsTest::applyRevertApply()
{
    // Depth of the tests (4): a command applied, reverted (the bytes before) and applied again
    // as a new command gives the same content and the same nodes (the identifier counter is a part of undo)
    struct Step
    {
        QByteArray content;
        std::function<PDFContentCommandPointer(const ContentTextCommandsFixture&)> create;
    };

    PDFContentTextProperties properties;
    properties.fontSize = 20.0;
    properties.fillColor = Data::rgb(1, 0, 0);

    const std::vector<Step> steps = {
        { "BT /F1 10 Tf 20 30 Td (AB) Tj ET", [properties](const ContentTextCommandsFixture& f) { return PDFContentTextCommands::createSetTextProperties(f.text(), 1, 1, properties); } },
        { "0 0 1 1 re f", [](const ContentTextCommandsFixture& f) { return PDFContentTextCommands::createAddText(f.root(), -1, QPointF(10, 10), QStringLiteral("ab"), PDFContentNewTextOptions()); } },
        { "BT /F1 10 Tf 20 30 Td (A) Tj ET BT /F1 10 Tf 60 30 Td (B) Tj ET", [](const ContentTextCommandsFixture& f) { return PDFContentTextCommands::createMergeTexts({ f.text(0), f.text(1) }); } },
        { "BT /F1 10 Tf 20 30 Td (AB) Tj ET", [](const ContentTextCommandsFixture& f) { return PDFContentTextCommands::createSplitText(f.text(), 1); } },
        { "BT /F1 10 Tf 20 30 Td (AB) Tj ET", [](const ContentTextCommandsFixture& f) { return PDFContentTextCommands::createSetGlyphUnicode(f.text(), 0, QStringLiteral("X")); } },
    };

    // FX10: SetGlyphUnicode changes the font, not the content stream - the state compared is the content and the text
    auto state = [](const ContentTextCommandsFixture& fixture) { return fixture.content() + fixture.model().getText().toUtf8(); };
    for (const Step& step : steps)
    {
        ContentTextCommandsFixture fixture(Data::createDocument(step.content));
        const QByteArray before = state(fixture);
        QVERIFY2(fixture.execute(step.create(fixture)), step.content.constData());
        const QByteArray applied = state(fixture);
        std::vector<PDFContentNodeId> ids;
        for (const PDFContentNodePointer& node : fixture.nodes(PDFContentNodeKind::TextShow))
        {
            ids.push_back(node->getId());
        }
        QVERIFY(applied != before);

        QVERIFY(fixture.session()->undo().has_value());
        QCOMPARE(state(fixture), before);

        QVERIFY(fixture.execute(step.create(fixture)));
        QCOMPARE(state(fixture), applied);
        std::vector<PDFContentNodeId> againIds;
        for (const PDFContentNodePointer& node : fixture.nodes(PDFContentNodeKind::TextShow))
        {
            againIds.push_back(node->getId());
        }
        QVERIFY(ids == againIds);
    }
}

void ContentTextCommandsTest::jsonRefusals()
{
    // Depth of the tests (11): the JSON of every type of the text commands with a wrong value is refused with an error
    // at its path (the readers of pdfcontentcommands_text.cpp)
    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (AB) Tj ET BT /F1 10 Tf 60 30 Td (C) Tj ET"));
    PDFContentTextProperties properties;
    properties.fontSize = 12.0;

    const std::vector<std::pair<PDFContentCommandPointer, std::pair<const char*, QJsonValue>>> commands = {
        { PDFContentTextCommands::createSetText(fixture.text(), QStringLiteral("X"), std::nullopt), { "text", QJsonValue(5) } },
        { PDFContentTextCommands::createJoinLines(fixture.text(), 1, std::nullopt), { "position", QJsonValue(-1) } },
        { PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 1, properties), { "renderingMode", QJsonValue(8) } },
        { PDFContentTextCommands::createAddText(fixture.root(), -1, QPointF(1, 2), QStringLiteral("X"), PDFContentNewTextOptions()), { "x", QJsonValue(QStringLiteral("left")) } },
        { PDFContentTextCommands::createMergeTexts({ fixture.text(0), fixture.text(1) }), { "ids", QJsonValue(3) } },
        { PDFContentTextCommands::createSplitText(fixture.text(), 1), { "position", QJsonValue(QStringLiteral("one")) } },
        { PDFContentTextCommands::createConvertTextToPaths({ fixture.text() }), { "ids", QJsonValue(QJsonArray({ QStringLiteral("no node") })) } },
        { PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 0, QStringLiteral("X")), { "item", QJsonValue(1.5) } },
    };

    for (const auto& item : commands)
    {
        QJsonObject json = item.first->toJson();
        std::vector<QString> errors;
        QVERIFY2(PDFContentCommandFactory::fromJson(json, fixture.session(), QStringLiteral("operations.items[0]"), &errors), qPrintable(json.value("type").toString()));
        QVERIFY(errors.empty());

        json.insert(QLatin1String(item.second.first), item.second.second);
        QVERIFY2(!PDFContentCommandFactory::fromJson(json, fixture.session(), QStringLiteral("operations.items[0]"), &errors), qPrintable(json.value("type").toString()));
        QVERIFY2(!errors.empty(), qPrintable(json.value("type").toString()));
        QVERIFY(errors.front().contains(QStringLiteral("operations.items[0]")));
    }
}

void ContentTextCommandsTest::glyphUnicodeForTheWholeFont()
{
    // FX10 (the Unicode value is a property of the font): A of /F1 gets X - every A of /F1 on
    // every page reads X, also on a page loaded after the change and on one loaded while it is undone; undo / redo
    // follow, a later command on such a page is undone and redone over it
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET BT /F1 10 Tf 20 60 Td (BA) Tj ET",
                                              "BT /F1 10 Tf 20 30 Td (AAB) Tj ET",
                                              "BT /F1 10 Tf 20 30 Td (A) Tj ET",
                                              "BT /F1 10 Tf 20 30 Td (BA) Tj ET BT /FU 10 Tf 20 60 Td (A) Tj ET" }, &fonts));
    QVERIFY(fixture.load(0));
    QVERIFY(fixture.load(1));
    const QByteArray contentBefore = PDFContentStreamWriter::write(*fixture.session()->getContainer(fixture.page(0))).content;

    const PDFContentCommandPointer command = PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 0, QStringLiteral("X"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.texts(0), std::vector<QString>({ QStringLiteral("XB"), QStringLiteral("BX") }));
    QCOMPARE(fixture.texts(1), std::vector<QString>({ QStringLiteral("XXB") }));

    // The content stream is not rewritten; the font keeps its reference, the session replaces the object at it
    QCOMPARE(PDFContentStreamWriter::write(*fixture.session()->getContainer(fixture.page(0))).content, contentBefore);
    QVERIFY(fixture.session()->getContainer(fixture.page(0))->isUnchanged());
    const PDFObject replacedFont = fixture.session()->getReplacedObject(fonts.simple);
    QVERIFY(replacedFont.isDictionary());
    QVERIFY(replacedFont.getDictionary()->get("ToUnicode").isReference());
    QCOMPARE(fixture.session()->getDirtyPages(), std::vector<PDFInteger>({ 0, 1 }));
    QVERIFY(!fixture.session()->createSnapshot()->isEmpty());

    // The change names both pages and the three text objects; the search finds the new text
    const PDFContentChange change = command->getChange();
    QCOMPARE(change.containers.size(), size_t(2));
    QCOMPARE(change.changedNodes.size(), size_t(3));
    QCOMPARE(PDFContentTextSearch::find(*fixture.session()->getContainer(fixture.page(1)), QStringLiteral("XXB"), PDFContentTextSearchOptions()).size(), size_t(1));
    QVERIFY(PDFContentTextSearch::find(*fixture.session()->getContainer(fixture.page(1)), QStringLiteral("AAB"), PDFContentTextSearchOptions()).empty());

    // A page loaded after the change shows it
    QVERIFY(fixture.load(2));
    QCOMPARE(fixture.texts(2), std::vector<QString>({ QStringLiteral("X") }));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.texts(0), std::vector<QString>({ QStringLiteral("AB"), QStringLiteral("BA") }));
    QCOMPARE(fixture.texts(1), std::vector<QString>({ QStringLiteral("AAB") }));
    QCOMPARE(fixture.texts(2), std::vector<QString>({ QStringLiteral("A") }));
    QVERIFY(fixture.session()->createSnapshot()->isEmpty());
    QVERIFY(fixture.session()->getDirtyPages().empty());

    // A page loaded while the change is undone; /FU is another font (its A stays)
    QVERIFY(fixture.load(3));
    QCOMPARE(fixture.texts(3), std::vector<QString>({ QStringLiteral("BA"), QStringLiteral("A") }));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.texts(0), std::vector<QString>({ QStringLiteral("XB"), QStringLiteral("BX") }));
    QCOMPARE(fixture.texts(1), std::vector<QString>({ QStringLiteral("XXB") }));
    QCOMPARE(fixture.texts(2), std::vector<QString>({ QStringLiteral("X") }));
    QCOMPARE(fixture.texts(3), std::vector<QString>({ QStringLiteral("BX"), QStringLiteral("A") }));

    // A later command on the page loaded after the change: its undo and redo over the refreshed versions
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(2, 0), 1, 0, QStringLiteral("B"), std::nullopt)));
    QCOMPARE(fixture.texts(2), std::vector<QString>({ QStringLiteral("XB") }));
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.texts(2), std::vector<QString>({ QStringLiteral("A") }));
    QCOMPARE(fixture.texts(3), std::vector<QString>({ QStringLiteral("BA"), QStringLiteral("A") }));
    QVERIFY(fixture.session()->redo().has_value());
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.texts(2), std::vector<QString>({ QStringLiteral("XB") }));
    QCOMPARE(fixture.session()->getUndoStack()->getPosition(), size_t(2));
}

void ContentTextCommandsTest::glyphUnicodeAfterWriteAndRead()
{
    // FX10: the written document has the font with the map at its original reference: every page reads the new value
    // (also the page the session never loaded); after undo the write gives the document as it was
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET", "BT /F1 10 Tf 20 30 Td (BA) Tj ET" }, &fonts));
    QVERIFY(fixture.load(0));
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 0, QStringLiteral("X"))));

    PDFContentWriteResult result;
    const PDFDocument written = fixture.write(&result);
    QVERIFY(result.isSuccess());
    // The font at its reference names a map, which maps <41> to X (ISO 32000-2, 9.10.3: a bfchar entry <41> <0058>)
    const QByteArray map = Fixture::getToUnicode(written, fonts.simple);
    QVERIFY2(map.contains("<41> <0058>"), map.constData());
    QVERIFY(map.contains("<42> <0042>"));
    QCOMPARE(written.getCatalog()->getPage(1)->getResources(), written.getCatalog()->getPage(1)->getResources());
    Fixture reread(written);
    QVERIFY(reread.load(0));
    QVERIFY(reread.load(1));
    QCOMPARE(reread.texts(0), std::vector<QString>({ QStringLiteral("XB") }));
    QCOMPARE(reread.texts(1), std::vector<QString>({ QStringLiteral("BX") }));

    QVERIFY(fixture.session()->undo().has_value());
    const PDFDocument writtenAfterUndo = fixture.write(&result);
    QVERIFY(result.isSuccess());
    QVERIFY(Fixture::getToUnicode(writtenAfterUndo, fonts.simple).isEmpty());
    QCOMPARE(writtenAfterUndo.getObjectByReference(fonts.simple), fixture.document()->getObjectByReference(fonts.simple));
    Fixture rereadAfterUndo(writtenAfterUndo);
    QVERIFY(rereadAfterUndo.load(1));
    QCOMPARE(rereadAfterUndo.texts(1), std::vector<QString>({ QStringLiteral("BA") }));
}

void ContentTextCommandsTest::glyphUnicodeOfSharedMap()
{
    // FX10: /FA and /FB share one /ToUnicode: B of /FA gets Y - the map is replaced, so /FB says Y too (intended:
    // the value belongs to the map); the font dictionaries are not replaced
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    Fixture fixture(Fixture::createDocument({ "BT /FA 10 Tf 20 30 Td (AB) Tj ET BT /FB 10 Tf 20 60 Td (AB) Tj ET" }, &fonts));
    QVERIFY(fixture.load(0));
    QCOMPARE(fixture.texts(0), std::vector<QString>({ QStringLiteral("AB"), QStringLiteral("AB") }));
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 1, QStringLiteral("Y"))));
    QCOMPARE(fixture.texts(0), std::vector<QString>({ QStringLiteral("AY"), QStringLiteral("AY") }));
    QVERIFY(fixture.session()->getReplacedObject(fonts.sharedMap).isStream());
    QVERIFY(fixture.session()->getReplacedObject(fonts.sharedA).isNull());
    QVERIFY(fixture.session()->getReplacedObject(fonts.sharedB).isNull());

    const PDFDocument written = fixture.write();
    const QByteArray map = written.getDecodedStream(written.getObjectByReference(fonts.sharedMap).getStream());
    QVERIFY2(map.contains("<42> <0059>"), map.constData());
    QCOMPARE(map.count("<42>"), qsizetype(1));
    QVERIFY(map.contains("<41> <0041>"));
    Fixture reread(written);
    QVERIFY(reread.load(0));
    QCOMPARE(reread.texts(0), std::vector<QString>({ QStringLiteral("AY"), QStringLiteral("AY") }));
}

void ContentTextCommandsTest::glyphUnicodeOfFontsWithoutMap()
{
    // FX10: a simple font without /ToUnicode: the font dictionary is replaced, its new /ToUnicode is the complete map
    // (A, B, the Euro of the code 67 - Z now) - a new object of the session. A Type 0 font without a map gets a map
    // of the one code (<0041> -> Q); the other glyph keeps its value
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (ABC) Tj ET BT /FN 10 Tf 20 60 Td <00410042> Tj ET" }, &fonts));
    QVERIFY(fixture.load(0));
    const QString type0Before = fixture.texts(0)[1];

    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 2, QStringLiteral("Z"))));
    QCOMPARE(fixture.texts(0)[0], QStringLiteral("ABZ"));
    const PDFObject font = fixture.session()->getReplacedObject(fonts.simple);
    QVERIFY(font.isDictionary());
    const PDFObject map = fixture.session()->getObject(font.getDictionary()->get("ToUnicode"));
    QVERIFY(map.isStream());
    QVERIFY(!fixture.session()->getNewObject(font.getDictionary()->get("ToUnicode").getReference()).isNull());
    const QByteArray data = *map.getStream()->getContent();
    QVERIFY(data.contains("<41> <0041>"));
    QVERIFY(data.contains("<43> <005A>"));

    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 1), 0, QStringLiteral("Q"))));
    const PDFContentTextModel type0 = PDFContentTextCommands::getModel(fixture.session(), fixture.text(0, 1));
    QCOMPARE(type0.getItems()[0].text, QStringLiteral("Q"));
    QCOMPARE(type0.getText(), QStringLiteral("Q") + type0Before.mid(1));
    const QByteArray type0Map = Fixture::getToUnicode(fixture.write(), fonts.type0);
    QVERIFY2(type0Map.contains("<0041> <0051>"), type0Map.constData());
}

void ContentTextCommandsTest::glyphUnicodeTwiceAndUndoneTwice()
{
    // FX10: A gets X (the font is replaced, its map a new object), then B gets Y (the map, a new object, is replaced
    // in its turn); two pages follow. Two undo steps give the document's text and an empty table; redo gives XY again.
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET", "BT /F1 10 Tf 20 30 Td (BA) Tj ET" }, &fonts));
    QVERIFY(fixture.load(0));
    QVERIFY(fixture.load(1));
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 0, QStringLiteral("X"))));
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 1, QStringLiteral("Y")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.texts(0), std::vector<QString>({ QStringLiteral("XY") }));
    QCOMPARE(fixture.texts(1), std::vector<QString>({ QStringLiteral("YX") }));
    QCOMPARE(fixture.session()->getReplacedObjectCount(), size_t(2));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.texts(1), std::vector<QString>({ QStringLiteral("BX") }));
    QCOMPARE(fixture.session()->getReplacedObjectCount(), size_t(1));
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.texts(0), std::vector<QString>({ QStringLiteral("AB") }));
    QCOMPARE(fixture.texts(1), std::vector<QString>({ QStringLiteral("BA") }));
    QCOMPARE(fixture.session()->getReplacedObjectCount(), size_t(0));

    QVERIFY(fixture.session()->redo().has_value());
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.texts(1), std::vector<QString>({ QStringLiteral("YX") }));
    Fixture reread(fixture.write());
    QVERIFY(reread.load(1));
    QCOMPARE(reread.texts(1), std::vector<QString>({ QStringLiteral("YX") }));
}

void ContentTextCommandsTest::glyphUnicodeJsonRoundTrip()
{
    // FX10: the JSON of the command replayed in another session gives the same table and the same written map
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    const PDFDocument document = Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET" }, &fonts);
    Fixture first(document);
    QVERIFY(first.load(0));
    const PDFContentCommandPointer command = PDFContentTextCommands::createSetGlyphUnicode(first.text(0, 0), 1, QStringLiteral("Y"));
    QVERIFY(first.execute(command));

    Fixture second(document);
    QVERIFY(second.load(0));
    std::vector<QString> errors;
    const PDFContentCommandPointer replayed = PDFContentCommandFactory::fromJson(command->toJson(), second.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY(replayed && errors.empty());
    QVERIFY(second.execute(replayed));
    QCOMPARE(second.texts(0), std::vector<QString>({ QStringLiteral("AY") }));

    const PDFContentEditSnapshotPointer a = first.session()->createSnapshot();
    const PDFContentEditSnapshotPointer b = second.session()->createSnapshot();
    QCOMPARE(a->replacedObjects.size(), size_t(1));
    QCOMPARE(b->replacedObjects.size(), size_t(1));
    QCOMPARE(a->replacedObjects.begin()->first, b->replacedObjects.begin()->first);
    QCOMPARE(a->replacedObjects.begin()->second.object, b->replacedObjects.begin()->second.object);
    QCOMPARE(Fixture::getToUnicode(first.write(), fonts.simple), Fixture::getToUnicode(second.write(), fonts.simple));
}

void ContentTextCommandsTest::replacedObjectRefusals()
{
    // FX10, PDFContentCommandWork::replaceObject: a reference, which names nothing (of the document, or a provisional
    // one without a new object), and an object of another kind are refused with the model unchanged; a new object of
    // the session is replaced (and undone) as an object of the document
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET" }, &fonts));
    QVERIFY(fixture.load(0));
    const PDFObject dictionary = ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("Font") } });

    QString errorText;
    QVERIFY(!fixture.execute(std::make_shared<ContentTextCommandsReplaceCommand>(PDFObjectReference(9999, 0), dictionary), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object to change does not exist in the document."));
    QVERIFY(!fixture.execute(std::make_shared<ContentTextCommandsReplaceCommand>(PDFObjectReference(1, PDFContentEditSession::NEW_OBJECT_GENERATION), dictionary), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object to change does not exist in the document."));
    QVERIFY(!fixture.execute(std::make_shared<ContentTextCommandsReplaceCommand>(fonts.simple, PDFObject::createStream(PDFStream(PDFDictionaryBuilder(), QByteArray("x")))), &errorText));
    QCOMPARE(errorText, QStringLiteral("The object of the document cannot be replaced by an object of another kind."));
    QVERIFY(!fixture.execute(std::make_shared<ContentTextCommandsReplaceCommand>(fonts.sharedMap, PDFObject::createStream(PDFStream(PDFDictionaryBuilder(), QByteArray(PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE + 1, 'x')))), &errorText));
    QCOMPARE(errorText, QStringLiteral("The changed object is too large."));
    QCOMPARE(fixture.session()->getReplacedObjectCount(), size_t(0));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(0));

    // A new object of the session: replaced, read through the session, written as the new object it is now
    const PDFObjectReference newObject = fixture.session()->addNewObject(dictionary);
    const PDFObject replacement = ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("XObject") } });
    QVERIFY2(fixture.execute(std::make_shared<ContentTextCommandsReplaceCommand>(newObject, replacement), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getObjectByReference(newObject), replacement);
    QCOMPARE(fixture.session()->getNewObject(newObject), dictionary);
    QCOMPARE(fixture.session()->createSnapshot()->newObjects.at(newObject), replacement);
    QVERIFY(fixture.session()->createSnapshot()->replacedObjects.empty());
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.session()->getObjectByReference(newObject), dictionary);
}

void ContentTextCommandsTest::replacedObjectWriteChecks()
{
    // FX10, the document writer, step 0: a replaced object is written only over the object the session replaced -
    // a document with another object at the reference is DocumentChanged (the reference is named), a builder, into
    // which the replacement was written already, refuses a second snapshot
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture::Fonts fonts;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET" }, &fonts));
    QVERIFY(fixture.load(0));
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 0, QStringLiteral("X"))));
    const PDFContentEditSnapshotPointer snapshot = fixture.session()->createSnapshot();
    QCOMPARE(snapshot->replacedObjects.size(), size_t(1));
    QCOMPARE(snapshot->replacedObjects.begin()->first, fonts.simple);
    QCOMPARE(snapshot->replacedObjects.begin()->second.original, fixture.document()->getObjectByReference(fonts.simple));

    PDFDocumentBuilder changedBuilder(fixture.document());
    changedBuilder.setObject(fonts.simple, ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("Font") } }));
    const PDFDocument changed = changedBuilder.build();
    PDFDocumentBuilder builder(&changed);
    PDFContentWriteResult result = PDFContentDocumentWriter::write(&changed, *snapshot, &builder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
    QCOMPARE(result.status, PDFContentWriteResult::Status::DocumentChanged);
    QCOMPARE(result.changedObjects, std::vector<PDFObjectReference>({ fonts.simple }));

    PDFDocumentBuilder sameBuilder(fixture.document());
    result = PDFContentDocumentWriter::write(fixture.document(), *snapshot, &sameBuilder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
    QVERIFY(result.isSuccess());
    result = PDFContentDocumentWriter::write(fixture.document(), *snapshot, &sameBuilder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
    QCOMPARE(result.status, PDFContentWriteResult::Status::PageErrors);
    QCOMPARE(result.errors.count(-1), size_t(1));
}

void ContentTextCommandsTest::glyphUnicodeCostIsOnePass()
{
    // FX10: the refresh of a loaded container is one pass over its nodes: 10 000 shows of /F1 cost about ten times
    // 1 000 shows (a new version per show would be a hundred times)
    using Fixture = ContentTextCommandsPagesFixture;
    auto measure = [](int count, qint64* elapsed)
    {
        QByteArray content;
        for (int i = 0; i < count; ++i)
        {
            content.append("BT /F1 10 Tf 20 30 Td (A) Tj ET\n");
        }
        Fixture fixture(Fixture::createDocument({ content }, nullptr));
        if (!fixture.load(0))
        {
            return false;
        }
        const PDFContentNodeReference first = fixture.text(0, 0);
        QElapsedTimer timer;
        timer.start();
        const bool result = fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(first, 0, QStringLiteral("X")));
        *elapsed = timer.nsecsElapsed();
        const std::vector<QString> texts = fixture.texts(0);
        return result && texts.size() == size_t(count) && texts.front() == QStringLiteral("X") && texts.back() == QStringLiteral("X");
    };

    qint64 small = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 3; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(1000, &elapsed));
        small = std::min(small, elapsed);
    }
    qint64 large = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 2; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(10000, &elapsed));
        large = std::min(large, elapsed);
    }
    const qint64 factor = std::max<qint64>(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    // A floor of 2 ms for the small run (the timer and the allocator of a short run)
    const qint64 bound = 40 * factor * std::max<qint64>(small, 2000000);
    QVERIFY2(large < bound, qPrintable(QStringLiteral("1 000 shows %1 ms, 10 000 shows %2 ms").arg(small / 1e6).arg(large / 1e6)));
}

void ContentTextCommandsTest::manyLineBreaksInOnePass()
{
    // FX10 (R9-13): a text with line breaks typed into a long text in one pass: 3 000 breaks into 10 000 items and
    // 30 000 breaks into 100 000 items cost about ten times the smaller one (a copy of the model per break: a hundred)
    using Fixture = ContentTextCommandsPagesFixture;
    auto measure = [](int itemCount, int breakCount, qint64* elapsed)
    {
        const QByteArray content = "BT /F1 10 Tf 12 TL 20 30 Td (" + QByteArray(itemCount, 'A') + ") Tj ET";
        Fixture fixture(Fixture::createDocument({ content }, nullptr));
        if (!fixture.load(0))
        {
            return false;
        }
        QString text;
        for (int i = 0; i < breakCount; ++i)
        {
            text.append(QStringLiteral("A\n"));
        }
        QElapsedTimer timer;
        timer.start();
        const bool result = fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(0, 0), size_t(itemCount), 0, text, std::nullopt));
        *elapsed = timer.nsecsElapsed();
        // The line of the text continues by A, each break begins a line, the last one stays empty: breaks + 1 lines
        const PDFContentTextModel model = PDFContentTextCommands::getModel(fixture.session(), fixture.text(0, 0));
        return result && model.getLines().size() == size_t(breakCount + 1) && model.getGlyphCount() == size_t(itemCount + breakCount);
    };

    // The fastest of a few runs of each size (a machine under load); alone the ratio is about 12 (47 ms, 547 ms)
    qint64 small = std::numeric_limits<qint64>::max();
    qint64 large = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 3; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(10000, 3000, &elapsed));
        small = std::min(small, elapsed);
    }
    for (int i = 0; i < 2; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(100000, 30000, &elapsed));
        large = std::min(large, elapsed);
    }
    const qint64 factor = std::max<qint64>(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    QVERIFY2(large < 40 * factor * std::max<qint64>(small, 2000000), qPrintable(QStringLiteral("small %1 ms, large %2 ms").arg(small / 1e6).arg(large / 1e6)));
}

void ContentTextCommandsTest::lineBreaksOfAPastedText()
{
    // FX10, FX7's request 2: "A\n\nB" pasted at the end of the one-line text "A": A continues the line, an empty line,
    // then B - the lines A A / (empty) / B, not A A / B / (empty)
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 12 TL 20 30 Td (A) Tj ET" }, nullptr));
    QVERIFY(fixture.load(0));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(0, 0), 1, 0, QStringLiteral("A\n\nB"), std::nullopt)));
    const PDFContentTextModel model = PDFContentTextCommands::getModel(fixture.session(), fixture.text(0, 0));
    QCOMPARE(model.getLines().size(), size_t(3));
    std::vector<QString> lines;
    for (const PDFContentTextLine& line : model.getLines())
    {
        lines.push_back(model.getText(line.firstItem, line.itemCount).trimmed());
    }
    QCOMPARE(lines, std::vector<QString>({ QStringLiteral("AA"), QString(), QStringLiteral("B") }));
    // The base lines 12 apart (TL): B two leadings below the first line
    QVERIFY(Data::isNear(model.getLines()[2].matrix.dy(), 30 - 24));
}

void ContentTextCommandsTest::typingAtTheStartOfALine()
{
    // FX10, FX7's request 2: the text A / B (T*), the position 1 is the end of the line A and the start of the line B.
    // With "lineStart" the typed text goes in front of B; without it, behind A (the old meaning, kept for scripts)
    using Fixture = ContentTextCommandsPagesFixture;
    auto lines = [](const Fixture& fixture)
    {
        const PDFContentTextModel model = PDFContentTextCommands::getModel(fixture.session(), fixture.text(0, 0));
        std::vector<QString> result;
        for (const PDFContentTextLine& line : model.getLines())
        {
            result.push_back(model.getText(line.firstItem, line.itemCount).trimmed());
        }
        return result;
    };
    const QByteArray content = "BT /F1 10 Tf 12 TL 20 30 Td (A) Tj T* (B) Tj ET";

    Fixture atStart(Fixture::createDocument({ content }, nullptr));
    QVERIFY(atStart.load(0));
    const PDFContentCommandPointer command = PDFContentTextCommands::createReplaceText(atStart.text(0, 0), 1, 0, QStringLiteral("A\nA"), std::nullopt, true);
    QVERIFY(atStart.execute(command));
    QCOMPARE(lines(atStart), std::vector<QString>({ QStringLiteral("A"), QStringLiteral("A"), QStringLiteral("AB") }));

    Fixture atEnd(Fixture::createDocument({ content }, nullptr));
    QVERIFY(atEnd.load(0));
    QVERIFY(atEnd.execute(PDFContentTextCommands::createReplaceText(atEnd.text(0, 0), 1, 0, QStringLiteral("A\nA"), std::nullopt)));
    QCOMPARE(lines(atEnd), std::vector<QString>({ QStringLiteral("AA"), QStringLiteral("A"), QStringLiteral("B") }));

    // JSON: "lineStart": true is written and read back; a script without it keeps the old meaning
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value(QLatin1String(PDFContentTextCommands::KEY_LINE_START)), QJsonValue(true));
    Fixture replayed(Fixture::createDocument({ content }, nullptr));
    QVERIFY(replayed.load(0));
    std::vector<QString> errors;
    QVERIFY(replayed.execute(PDFContentCommandFactory::fromJson(json, replayed.session(), QStringLiteral("operations.items[0]"), &errors)));
    QCOMPARE(lines(replayed), lines(atStart));
    QJsonObject wrong = json;
    wrong.insert(QLatin1String(PDFContentTextCommands::KEY_LINE_START), QJsonValue(1));
    QVERIFY(!PDFContentCommandFactory::fromJson(wrong, replayed.session(), QStringLiteral("operations.items[0]"), &errors));
    QVERIFY(!PDFContentTextCommands::createReplaceText(atEnd.text(0, 0), 1, 0, QStringLiteral("A"), std::nullopt)->toJson().contains(QLatin1String(PDFContentTextCommands::KEY_LINE_START)));
}

void ContentTextCommandsTest::replaceAtTheStartOfALine_data()
{
    // R12-1: the text "A1" at (20, 30) and "BB2" at (20, 18) (/F1 10: A 7, B 6.5, the digits 5 wide; the second line by
    // T*, Td or Tm). A range, which begins the second line, is replaced at the start of that line - never behind "1".
    QTest::addColumn<QByteArray>("separator");
    QTest::addColumn<int>("route");
    QTest::addColumn<QStringList>("lines");
    QTest::addColumn<QList<QPointF>>("origins");

    const QList<QPointF> replaced = { QPointF(20, 30), QPointF(27, 30), QPointF(20, 18), QPointF(27, 18) };
    for (const QByteArray& separator : { QByteArray("T*"), QByteArray("0 -12 Td"), QByteArray("1 0 0 1 20 18 Tm") })
    {
        // Replace of BB by A (replace_text 2, 2; the same as a selection typed over)
        QTest::newRow(QByteArray(separator + " replace_text").constData()) << separator << 0 << QStringList({ "A1", "A2" }) << replaced;
        // replace_text_parts: A by B on the first line (1 at 20 + 6.5), BB by A on the second one
        QTest::newRow(QByteArray(separator + " replace_text_parts").constData()) << separator << 1 << QStringList({ "B1", "A2" })
                                                                                  << QList<QPointF>({ QPointF(20, 30), QPointF(26.5, 30), QPointF(20, 18), QPointF(27, 18) });
        // Find "BB", Replace with A
        QTest::newRow(QByteArray(separator + " Replace").constData()) << separator << 2 << QStringList({ "A1", "A2" }) << replaced;
        // Find "B", Replace All with A: AA2 at 20, 27, 34
        QTest::newRow(QByteArray(separator + " Replace All").constData()) << separator << 3 << QStringList({ "A1", "AA2" })
                                                                           << QList<QPointF>({ QPointF(20, 30), QPointF(27, 30), QPointF(20, 18), QPointF(27, 18), QPointF(34, 18) });
    }
}

void ContentTextCommandsTest::replaceAtTheStartOfALine()
{
    QFETCH(QByteArray, separator);
    QFETCH(int, route);
    QFETCH(QStringList, lines);
    QFETCH(QList<QPointF>, origins);

    ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 12 TL 20 30 Td (A1) Tj " + separator + " (BB2) Tj ET"));
    QVERIFY(fixture.isLoaded());
    QCOMPARE(getLineTexts(fixture.model()), QStringList({ "A1", "BB2" }));

    PDFContentCommandPointer command;
    if (route == 0)
    {
        command = PDFContentTextCommands::createReplaceText(fixture.text(), 2, 2, QStringLiteral("A"), std::nullopt);
    }
    else if (route == 1)
    {
        command = PDFContentTextCommands::createReplaceTextParts(fixture.text(), { { size_t(0), size_t(1), QStringLiteral("B") }, { size_t(2), size_t(2), QStringLiteral("A") } });
    }
    else
    {
        const std::vector<PDFContentTextSearchMatch> matches = PDFContentTextSearch::find(*fixture.container(), route == 2 ? QStringLiteral("BB") : QStringLiteral("B"), PDFContentTextSearchOptions());
        QCOMPARE(matches.size(), size_t(route == 2 ? 1 : 2));
        command = route == 2 ? PDFContentTextSearch::createReplaceCommand(fixture.session(), fixture.page(), { { matches.front().parts.front(), QStringLiteral("A") } }, nullptr, nullptr)
                             : PDFContentTextSearch::createReplaceCommand(fixture.session(), fixture.page(), PDFContentTextSearch::getReplacementOrder(matches, QStringLiteral("A")), nullptr, nullptr);
    }
    QVERIFY(command);
    QVERIFY(fixture.execute(command));

    QCOMPARE(getLineTexts(fixture.model()), lines);
    const QList<QPointF> written = getWrittenOrigins(fixture);
    QVERIFY2(isSameOrigins(written, origins), qPrintable(toString(written)));
}

void ContentTextCommandsTest::replaceAWholeLine_data()
{
    // R12-1: a match, which is a whole line ("BB" at (20, 18)), keeps its line: A at (20, 18); a line behind it stays
    // at (20, 6)
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<bool>("isReplaceAll");
    QTest::addColumn<QStringList>("lines");
    QTest::addColumn<QList<QPointF>>("origins");

    const QByteArray middle = "BT /F1 10 Tf 12 TL 20 30 Td (A1) Tj T* (BB) Tj T* (12) Tj ET";
    const QByteArray last = "BT /F1 10 Tf 12 TL 20 30 Td (A1) Tj T* (BB) Tj ET";
    const QList<QPointF> middleOrigins = { QPointF(20, 30), QPointF(27, 30), QPointF(20, 18), QPointF(20, 6), QPointF(25, 6) };
    const QList<QPointF> lastOrigins = { QPointF(20, 30), QPointF(27, 30), QPointF(20, 18) };
    // CLF (RC1-1): replace_text over the items of the match (a selection typed over) beside Replace All of Find
    // (replace_text_parts, the command of Find's Replace too)
    QTest::newRow("middle line, replace_text") << middle << false << QStringList({ "A1", "A", "12" }) << middleOrigins;
    QTest::newRow("middle line, Replace All") << middle << true << QStringList({ "A1", "A", "12" }) << middleOrigins;
    QTest::newRow("last line, replace_text") << last << false << QStringList({ "A1", "A" }) << lastOrigins;
    QTest::newRow("last line, Replace All") << last << true << QStringList({ "A1", "A" }) << lastOrigins;
}

void ContentTextCommandsTest::replaceAWholeLine()
{
    QFETCH(QByteArray, content);
    QFETCH(bool, isReplaceAll);
    QFETCH(QStringList, lines);
    QFETCH(QList<QPointF>, origins);

    ContentTextCommandsFixture fixture(Data::createDocument(content));
    QVERIFY(fixture.isLoaded());
    const std::vector<PDFContentTextSearchMatch> matches = PDFContentTextSearch::find(*fixture.container(), QStringLiteral("BB"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(1));
    const PDFContentTextSearchPart& part = matches.front().parts.front();
    const PDFContentCommandPointer command = isReplaceAll ? PDFContentTextSearch::createReplaceCommand(fixture.session(), fixture.page(), PDFContentTextSearch::getReplacementOrder(matches, QStringLiteral("A")), nullptr, nullptr)
                                                          : PDFContentTextCommands::createReplaceText(PDFContentNodeReference{ fixture.page(), part.textObject }, part.firstItem, part.itemCount,
                                                                                                      QStringLiteral("A"), std::nullopt);
    QVERIFY(command);
    QCOMPARE(command->getType() == QByteArray(PDFContentCommandFactory::TYPE_REPLACE_TEXT), !isReplaceAll);
    QVERIFY(fixture.execute(command));

    QCOMPARE(getLineTexts(fixture.model()), lines);
    const QList<QPointF> written = getWrittenOrigins(fixture);
    QVERIFY2(isSameOrigins(written, origins), qPrintable(toString(written)));
}

void ContentTextCommandsTest::replaceAtALineStartTakesItsLine()
{
    // R12-1: the new text at the start of a line takes the state and the marked content of that line, not of the
    // line before.
    {
        // The second line in /F1 20: A replacing BB is 0.7 x 20 = 14 wide, so 2 is at 20 + 14 = 34
        ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 12 TL 20 30 Td (A1) Tj T* /F1 20 Tf (BB2) Tj ET"));
        QVERIFY(fixture.isLoaded());
        QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 2, QStringLiteral("A"), std::nullopt)));
        const PDFContentTextModel model = fixture.model();
        QCOMPARE(model.getRuns()[model.getItems()[2].run].textState.fontSize, 20.0);
        const QList<QPointF> written = getWrittenOrigins(fixture);
        QVERIFY2(isSameOrigins(written, { QPointF(20, 30), QPointF(27, 30), QPointF(20, 18), QPointF(34, 18) }), qPrintable(toString(written)));
    }

    // Each line in its own marked content (MCID 0: A1, MCID 1: BB2)
    const QByteArray content = "BT /F1 10 Tf 12 TL 20 30 Td /Span <</MCID 0>> BDC (A1) Tj EMC T* /Span <</MCID 1>> BDC (BB2) Tj EMC ET";
    auto wraps = [](const PDFContentTextModel& model)
    {
        QList<QPointF> result;  // (first item, item count) of each wrap, in the order of the wraps
        for (const PDFContentTextWrap& wrap : model.getWraps())
        {
            result.push_back(QPointF(qreal(wrap.firstItem), qreal(wrap.itemCount)));
        }
        return result;
    };
    {
        // BB replaced by A: A2 in MCID 1 ([2, 4)), A1 alone in MCID 0 ([0, 2)) - also in the written content
        ContentTextCommandsFixture fixture(Data::createDocument(content));
        QVERIFY(fixture.isLoaded());
        QCOMPARE(wraps(fixture.model()), QList<QPointF>({ QPointF(0, 2), QPointF(2, 3) }));
        QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 2, QStringLiteral("A"), std::nullopt)));
        QCOMPARE(wraps(fixture.model()), QList<QPointF>({ QPointF(0, 2), QPointF(2, 2) }));
        const std::unique_ptr<ContentTextCommandsFixture> reread = fixture.reread();
        QVERIFY(reread);
        const PDFContentTextModel written = reread->model();
        QCOMPARE(wraps(written), QList<QPointF>({ QPointF(0, 2), QPointF(2, 2) }));
        QVERIFY(written.getWraps()[1].mcid == std::optional<PDFInteger>(1));
        QCOMPARE(written.getText(2, 2), QStringLiteral("A2"));
    }
    {
        // "1" typed at the start of the second line goes into MCID 1 ([2, 6)); at the end of the first line into
        // MCID 0 ([0, 3))
        ContentTextCommandsFixture atStart(Data::createDocument(content));
        QVERIFY(atStart.execute(PDFContentTextCommands::createReplaceText(atStart.text(), 2, 0, QStringLiteral("1"), std::nullopt, true)));
        QCOMPARE(getLineTexts(atStart.model()), QStringList({ "A1", "1BB2" }));
        QCOMPARE(wraps(atStart.model()), QList<QPointF>({ QPointF(0, 2), QPointF(2, 4) }));

        ContentTextCommandsFixture atEnd(Data::createDocument(content));
        QVERIFY(atEnd.execute(PDFContentTextCommands::createReplaceText(atEnd.text(), 2, 0, QStringLiteral("1"), std::nullopt)));
        QCOMPARE(getLineTexts(atEnd.model()), QStringList({ "A11", "BB2" }));
        QCOMPARE(wraps(atEnd.model()), QList<QPointF>({ QPointF(0, 3), QPointF(3, 3) }));
    }
}

void ContentTextCommandsTest::replaceManyRangesInOnePass()
{
    // R11-9 / A.9: Replace All in one text object costs one pass of its model. Lines of "AB" x 50 (T* between them);
    // every fifth B (the items 1, 11, 21, ... of a line) is replaced by A. 20 lines (2 000 items, 200 ranges) and 200
    // lines (20 000 items, 2 000 ranges) cost about ten times the smaller one (a copy of the model per range: a
    // hundred).
    auto createContent = [](int lineCount)
    {
        QByteArray content = "BT /F1 10 Tf 12 TL 20 3000 Td";
        for (int i = 0; i < lineCount; ++i)
        {
            content += " (" + QByteArray("AB").repeated(50) + ") Tj T*";
        }
        return content + " ET";
    };
    auto measure = [&createContent](int lineCount, qint64* elapsed)
    {
        ContentTextCommandsFixture fixture(Data::createDocument(createContent(lineCount)));
        if (!fixture.isLoaded() || fixture.model().getItemCount() != size_t(lineCount * 100))
        {
            return false;
        }
        std::vector<std::tuple<size_t, size_t, QString>> parts;
        for (int i = 0; i < lineCount * 100; i += 10)
        {
            parts.emplace_back(size_t(i + 1), size_t(1), QStringLiteral("A"));
        }

        QElapsedTimer timer;
        timer.start();
        const bool result = fixture.execute(PDFContentTextCommands::createReplaceTextParts(fixture.text(), std::move(parts)));
        *elapsed = timer.nsecsElapsed();

        // Each line: A A A B A B A B A B, ten times; the third glyph (A) at 20 + 7 + 7 = 34
        const QString line = QStringLiteral("AAABABABAB").repeated(10);
        const PDFContentTextModel model = fixture.model();
        bool isRight = result && model.getLines().size() == size_t(lineCount) && Data::isNear(model.getItems()[2].textMatrix.dx(), 34.0);
        for (const QString& text : getLineTexts(model))
        {
            isRight = isRight && text == line;
        }
        return isRight;
    };

    qint64 small = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 3; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(20, &elapsed));
        small = std::min(small, elapsed);
    }
    qint64 large = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 2; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(200, &elapsed));
        large = std::min(large, elapsed);
    }
    const qint64 factor = std::max<qint64>(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    const qint64 bound = 40 * factor * std::max<qint64>(small, 2000000);
    QVERIFY2(large < bound, qPrintable(QStringLiteral("200 ranges %1 ms, 2 000 ranges %2 ms").arg(small / 1e6).arg(large / 1e6)));
}

void ContentTextCommandsTest::copyOfAFontWithANewGlyphValue()
{
    // FX12 A.1: A of /F1 (a simple font without /ToUnicode) gets the value X for the whole font; the session replaces
    // the font object. A copy of the text "AB" carries the font as the session has it: pasted into another document,
    // the text reads XB (the font of that document is the copy), also after the bytes of the clipboard are read back.
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture source(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET" }, nullptr));
    QVERIFY(source.load(0));
    QString errorText;
    QVERIFY2(source.execute(PDFContentTextCommands::createSetGlyphUnicode(source.text(0, 0), 0, QStringLiteral("X")), &errorText), qPrintable(errorText));
    QCOMPARE(source.texts(0), std::vector<QString>({ QStringLiteral("XB") }));

    const std::optional<PDFContentFragment> fragment = PDFContentFragment::create(source.session(), { source.text(0, 0) }, QRectF(), &errorText);
    QVERIFY2(fragment, qPrintable(errorText));
    const std::optional<PDFContentFragment> read = PDFContentFragment::read(fragment->write(), &errorText);
    QVERIFY2(read, qPrintable(errorText));

    Fixture target(Fixture::createDocument({ "0 0 5 5 re f" }, nullptr));
    QVERIFY(target.load(0));
    const PDFContentContainerPointer page = target.session()->getContainer(target.page(0));
    QVERIFY2(target.execute(PDFContentCommandFactory::createPaste(*read, PDFContentNodeReference{ target.page(0), page->getRoot()->getId() }, -1, QTransform()), &errorText), qPrintable(errorText));
    QCOMPARE(target.texts(0), std::vector<QString>({ QStringLiteral("XB") }));

    // The source session itself still reads its own table
    QCOMPARE(source.texts(0), std::vector<QString>({ QStringLiteral("XB") }));
}

void ContentTextCommandsTest::clipOfMarkedContentAroundAText()
{
    // R12-3: tagged content, the text inside of /P. Tr 7 adds the text to the clipping path (ISO 32000-2, 9.3.6), so
    // the marked content around it changes the clipping path too: a group of /P alone is refused (its Q would end the
    // clip, R-1). Back to Tr 0 nothing clips: the marked content says so, a group of it is made.
    {
        ContentTextCommandsFixture fixture(Data::createDocument("/P <</MCID 0>> BDC BT /F1 40 Tf 10 10 Td (AB) Tj ET EMC 0 0 200 200 re f"));
        QVERIFY(fixture.isLoaded());
        const PDFContentNodeReference markedContent{ fixture.page(), fixture.nodes(PDFContentNodeKind::MarkedContent).front()->getId() };
        QVERIFY(!fixture.container()->getNode(markedContent.node)->getLeak().isClipChanged);

        PDFContentTextProperties clip;
        clip.renderingMode = TextRenderingMode::Clip;
        QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 2, clip)));
        QVERIFY(fixture.container()->getNode(markedContent.node)->getLeak().isClipChanged);
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentCommandFactory::createGroup({ markedContent }), &errorText));
        QVERIFY(!errorText.isEmpty());

        PDFContentTextProperties fill;
        fill.renderingMode = TextRenderingMode::Fill;
        QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 2, fill)));
        QVERIFY(!fixture.container()->getNode(markedContent.node)->getLeak().isClipChanged);
        QVERIFY2(fixture.execute(PDFContentCommandFactory::createGroup({ markedContent }), &errorText), qPrintable(errorText));
    }

    // The reverse: a clipping text inside of /P inside of q ... Q; the ungroup is refused while the text clips and
    // allowed after Tr 0
    {
        ContentTextCommandsFixture fixture(Data::createDocument("q /P <</MCID 0>> BDC BT /F1 40 Tf 7 Tr 10 10 Td (AB) Tj ET EMC Q 0 0 200 200 re f"));
        QVERIFY(fixture.isLoaded());
        const PDFContentNodeReference group{ fixture.page(), fixture.nodes(PDFContentNodeKind::Group).front()->getId() };
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentCommandFactory::createUngroup(group), &errorText));

        PDFContentTextProperties fill;
        fill.renderingMode = TextRenderingMode::Fill;
        QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 2, fill)));
        QVERIFY2(fixture.execute(PDFContentCommandFactory::createUngroup(group), &errorText), qPrintable(errorText));
    }
}

void ContentTextCommandsTest::dirtyPagesOfAReplacedFontOncePerVersion()
{
    // R12-8: a page shows /F1 and uses the form /Fm1 without resources of its own (it takes the names of the page, so
    // whether it shows a changed font is known only by a walk of its 20 000 nodes - it shows none). After A of /F1 gets
    // X, the dirty pages are the page 0; the walk is done once for the version of the form and of the table: 200 more
    // calls cost less than 20 times the first one (a walk per call: 200 times).
    using D = ContentTestDocuments;
    PDFObjectReference formReference;
    const QByteArray formContent = QByteArray("0 0 1 1 re f\n").repeated(20000);
    const PDFDocument document = D::createDocument("BT /F1 10 Tf 20 30 Td (AB) Tj ET /Fm1 Do", [&formReference, &formContent](PDFDocumentBuilder* builder)
    {
        const PDFObject form = D::addStreamObject(builder, D::DictionaryEntries({ { "Type", PDFObject::createName("XObject") },
                                                                                  { "Subtype", PDFObject::createName("Form") },
                                                                                  { "BBox", D::createIntegerArrayObject({ 0, 0, 10, 10 }) } }),
                                                  formContent);
        formReference = form.getReference();
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "F1", D::addSimpleFontObject(builder) } }));
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), D::createDictionaryObject({ { "Fm1", form } }));
        return resources;
    });
    ContentTextCommandsFixture fixture(document);
    QVERIFY(fixture.isLoaded());
    QString errorText;
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(formReference);
    QVERIFY2(fixture.session()->loadContainer(formKey, nullptr, &errorText), qPrintable(errorText));
    QVERIFY(fixture.session()->getContainer(formKey)->getInheritedResourcesPageIndex() >= 0 || !fixture.session()->getContainer(formKey)->getInheritedResources().isNull());
    QVERIFY(fixture.session()->getDirtyPages().empty());

    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 0, QStringLiteral("X")), &errorText), qPrintable(errorText));
    QElapsedTimer timer;
    timer.start();
    QCOMPARE(fixture.session()->getDirtyPages(), std::vector<PDFInteger>({ 0 }));
    const qint64 first = timer.nsecsElapsed();
    timer.restart();
    bool isRight = true;
    for (int i = 0; i < 200; ++i)
    {
        isRight = isRight && fixture.session()->getDirtyPages() == std::vector<PDFInteger>({ 0 });
    }
    const qint64 more = timer.nsecsElapsed();
    QVERIFY(isRight);
    const qint64 factor = std::max<qint64>(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    QVERIFY2(more < 20 * factor * std::max<qint64>(first, 200000), qPrintable(QStringLiteral("first %1 ms, 200 more %2 ms").arg(first / 1e6).arg(more / 1e6)));

    // A new version of the form (a command in it) and a change of the table are seen
    const PDFContentContainerPointer form = fixture.session()->getContainer(formKey);
    const PDFContentNodeReference firstPath{ formKey, form->getRoot()->getChildren().front()->getId() };
    QVERIFY2(fixture.execute(PDFContentCommandFactory::createTransform({ firstPath }, QTransform::fromTranslate(1, 0)), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getDirtyPages(), std::vector<PDFInteger>({ 0 }));
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.session()->getDirtyPages().empty());
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.session()->getDirtyPages(), std::vector<PDFInteger>({ 0 }));
}

void ContentTextCommandsTest::mergeCoverUsesTheDrawnBoxes()
{
    // R12-4: A at (20, 30), the rectangle R [50 25 20 20] between, B at (x, 30) behind (/F1 10: B 6.5 wide, from the
    // descent -2.07 to the ascent 7.18 of the descriptor). The covering check compares the boxes the user sees.
    {
        // B at 55 lies under R: refused; B dragged by 100 away from R: merged
        ContentTextCommandsFixture fixture(Data::createDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET 50 25 20 20 re f BT /F1 10 Tf 55 30 Td (B) Tj ET"));
        QVERIFY(fixture.isLoaded());
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentTextCommands::createMergeTexts({ fixture.text(0), fixture.text(1) }), &errorText));
        QCOMPARE(errorText, QStringLiteral("The texts cannot be merged, because an object between them would cover the merged text."));
        QVERIFY(fixture.execute(PDFContentCommandFactory::createTransform({ fixture.text(1) }, QTransform::fromTranslate(100, 0))));
        QVERIFY2(fixture.execute(PDFContentTextCommands::createMergeTexts({ fixture.text(0), fixture.text(1) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(1));
    }
    {
        // B at 55, R read at 150 (merged without a move); R dragged by -100 over B: refused
        const QByteArray content = "BT /F1 10 Tf 20 30 Td (A) Tj ET 150 25 20 20 re f BT /F1 10 Tf 55 30 Td (B) Tj ET";
        ContentTextCommandsFixture apart(Data::createDocument(content));
        QVERIFY(apart.execute(PDFContentTextCommands::createMergeTexts({ apart.text(0), apart.text(1) })));

        ContentTextCommandsFixture fixture(Data::createDocument(content));
        const PDFContentNodeReference rectangle{ fixture.page(), fixture.nodes(PDFContentNodeKind::Path).front()->getId() };
        QVERIFY(fixture.execute(PDFContentCommandFactory::createTransform({ rectangle }, QTransform::fromTranslate(-100, 0))));
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentTextCommands::createMergeTexts({ fixture.text(0), fixture.text(1) }), &errorText));
        QCOMPARE(errorText, QStringLiteral("The texts cannot be merged, because an object between them would cover the merged text."));
    }
    {
        // R12-5: 300 later texts B in a grid (20 apart) and one rectangle over all of them behind the first text A - a
        // box over many cells of the grid of the check; refused (it covers every later text)
        QByteArray content = "BT /F1 10 Tf 0 0 Td (A) Tj ET 10 10 500 400 re f\n";
        for (int i = 0; i < 300; ++i)
        {
            content += "BT /F1 10 Tf " + QByteArray::number(20 + (i % 20) * 20) + " " + QByteArray::number(20 + (i / 20) * 20) + " Td (B) Tj ET\n";
        }
        ContentTextCommandsFixture fixture(Data::createDocument(content));
        std::vector<PDFContentNodeReference> texts;
        for (const PDFContentNodePointer& text : fixture.nodes(PDFContentNodeKind::TextObject))
        {
            texts.push_back(PDFContentNodeReference{ fixture.page(), text->getId() });
        }
        QCOMPARE(texts.size(), size_t(301));
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentTextCommands::createMergeTexts(texts), &errorText));
        QCOMPARE(errorText, QStringLiteral("The texts cannot be merged, because an object between them would cover the merged text."));
    }
}

void ContentTextCommandsTest::mergeOfManyTextsInOnePass()
{
    // R12-5: Merge Texts of n texts "AB" (100 in a row, 20 apart), each followed by a rectangle [x y+10 1 1], which covers
    // no text (a text reaches from y - 2.07 to y + 7.18, the next row begins at y + 17.93). 500 and 5 000 texts cost
    // about ten times the smaller one (a copy of the merged model per text and a test of each rectangle against every
    // later text: a hundred).
    auto measure = [](int textCount, qint64* elapsed)
    {
        QByteArray content;
        for (int i = 0; i < textCount; ++i)
        {
            const int x = 20 + (i % 100) * 20;
            const int y = 20 + (i / 100) * 20;
            content += "BT /F1 10 Tf " + QByteArray::number(x) + " " + QByteArray::number(y) + " Td (AB) Tj ET " + QByteArray::number(x) + " " + QByteArray::number(y + 10) + " 1 1 re f\n";
        }
        ContentTextCommandsFixture fixture(Data::createDocument(content));
        if (!fixture.isLoaded())
        {
            return false;
        }
        std::vector<PDFContentNodeReference> texts;
        for (const PDFContentNodePointer& text : fixture.nodes(PDFContentNodeKind::TextObject))
        {
            texts.push_back(PDFContentNodeReference{ fixture.page(), text->getId() });
        }

        QElapsedTimer timer;
        timer.start();
        const bool result = fixture.execute(PDFContentTextCommands::createMergeTexts(std::move(texts)));
        *elapsed = timer.nsecsElapsed();
        return result && fixture.nodes(PDFContentNodeKind::TextObject).size() == 1 && fixture.model().getGlyphCount() == size_t(2 * textCount);
    };

    qint64 small = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 3; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(500, &elapsed));
        small = std::min(small, elapsed);
    }
    qint64 large = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 2; ++i)
    {
        qint64 elapsed = 0;
        QVERIFY(measure(5000, &elapsed));
        large = std::min(large, elapsed);
    }
    const qint64 factor = std::max<qint64>(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    const qint64 bound = 40 * factor * std::max<qint64>(small, 2000000);
    QVERIFY2(large < bound, qPrintable(QStringLiteral("500 texts %1 ms, 5 000 texts %2 ms").arg(small / 1e6).arg(large / 1e6)));
}

void ContentTextCommandsTest::documentWithReplacedObjectsForTheIndex()
{
    // R12-6: three pages of "AB" in /F1 (no /ToUnicode: A and B by WinAnsiEncoding), only the page 0 loaded. A of /F1
    // gets X for the whole font: the text index built from getDocumentWithReplacedObjects finds XB on all three pages
    // (also on the two pages never loaded) and AB on none - as the session reads the pages; undone, the document of the
    // session again (AB three times). The revision changes with each change of the table.
    using Fixture = ContentTextCommandsPagesFixture;
    Fixture fixture(Fixture::createDocument({ "BT /F1 10 Tf 20 30 Td (AB) Tj ET", "BT /F1 10 Tf 20 30 Td (AB) Tj ET", "BT /F1 10 Tf 20 30 Td (AB) Tj ET" }, nullptr));
    QVERIFY(fixture.load(0));
    auto count = [&fixture](const QString& query)
    {
        const PDFDocumentPointer document = fixture.session()->getDocumentWithReplacedObjects();
        const std::shared_ptr<const PDFDocumentTextIndex> index = PDFDocumentTextIndex::build(document.get(), nullptr, nullptr, nullptr, nullptr);
        return index ? PDFDocumentTextSearch::find(*index, query, PDFDocumentTextSearchOptions(), 1000, nullptr).results.size() : size_t(1000000);
    };

    QCOMPARE(fixture.session()->getReplacedObjectsRevision(), quint64(0));
    QCOMPARE(fixture.session()->getDocumentWithReplacedObjects().data(), fixture.document());
    QCOMPARE(count(QStringLiteral("AB")), size_t(3));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0, 0), 0, QStringLiteral("X")), &errorText), qPrintable(errorText));
    const quint64 revision = fixture.session()->getReplacedObjectsRevision();
    QVERIFY(revision > 0);
    QVERIFY(fixture.session()->getDocumentWithReplacedObjects().data() != fixture.document());
    QCOMPARE(count(QStringLiteral("XB")), size_t(3));
    QCOMPARE(count(QStringLiteral("AB")), size_t(0));

    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.session()->getReplacedObjectsRevision() != revision);
    QCOMPARE(fixture.session()->getDocumentWithReplacedObjects().data(), fixture.document());
    QCOMPARE(count(QStringLiteral("AB")), size_t(3));
    QCOMPARE(count(QStringLiteral("XB")), size_t(0));
}

int main(int argc, char** argv)
{
    // The offscreen platform of Qt finds no font of the system on Windows without a font folder (the fallback fonts
    // of the rows are made from the fonts of the system)
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
    {
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR").isEmpty() ? QByteArray("C:/Windows/Fonts") : qgetenv("WINDIR") + "/Fonts");
    }
#endif

    QGuiApplication application(argc, argv);
    ContentTextCommandsTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_contenttextcommandstest.moc"
