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

// Edit Content: a new text, and a character the font of an edited text cannot write, in an embedded subset of a font
// with TrueType outlines - the font objects (contract 2 of pdfcontentfontembedding.h), the fonts of a session and undo
// (contract 3 of pdfcontentfonts.h), the write of the document (contract 4) and the clipboard and later sessions
// (contract 5). The rows are named in those headers with their expected values.
//
// The fonts of the rows never come from the machine: a face is built by truetypetestfonts.h ("the basic face"), or
// it is the family the test registers from the font of the repository (contenttestfonts.h: Liberation Sans Regular
// under the name "PDF4QT Test Sans", the only face of its family - a regular request of it is embeddable, a bold or
// an italic one has a synthesized style and stays a Type 3 font). The expected values are worked out by hand from
// ISO 32000-2, 9.6 - 9.10, and from the facts of that file named in the head of contenttestfonts.h.
//
// No row is skipped: initTestCase fails the program, when the subsetter refuses the basic font of the builder or a
// family of the rows does not resolve to its font.

#include "contenttestdocuments.h"
#include "contenttestfonts.h"
#include "truetypetestfonts.h"

#include "pdfcontentcommands.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontentdisplay.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfontembedding.h"
#include "pdfcontentfonts.h"
#include "pdfcontentfragment.h"
#include "pdfcontenttext.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttool_content.h"
#include "pdfdocumentwriter.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfparser.h"
#include "pdftruetypesubsetter.h"

#include <QBuffer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainterPath>
#include <QRawFont>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

using namespace pdf;
using Fonts = pdftest::TrueTypeTestFonts;
using Families = pdftest::ContentTestFonts;
using pdftest::ContentTestDocuments;

/// A font of a written document read back by the library (the objects of contract 2)
struct ContentFontEmbeddingWrittenFont
{
    PDFObjectReference reference;
    QByteArray baseFont;
    QByteArray fontName;
    QByteArray fontFamily;
    PDFObject widths;
    QByteArray toUnicode;
    QByteArray cidToGidMap;
    QByteArray program;
};

/// Helpers of the rows
class ContentFontEmbeddingTestHelper
{
public:
    /// The subsetter accepts the basic font of the builder (initTestCase)
    static bool isSubsetterReady()
    {
        PDFTrueTypeSubset subset;
        return PDFTrueTypeSubsetter::createSubset(Fonts::createTables(Fonts::createBasicDescription()), { 4 }, &subset) == PDFTrueTypeSubsetError::None;
    }

    /// The tables of the basic face of contract 2 ("OS/2" with the family class \p familyClass)
    static PDFTrueTypeTables basicTables(int familyClass = 0x0802)
    {
        Fonts::Tables tables = Fonts::createTables(Fonts::createBasicDescription());
        tables["OS/2"] = Fonts::createOs2Table(700, 8, 0x0020, familyClass, 660);
        tables["post"] = Fonts::createPostTable(quint32(-12 * 65536), true);
        tables["name"] = Fonts::createNameTable(QStringLiteral("Test Sans"), QStringLiteral("Bold"), QStringLiteral("Test Sans-Bold!"));
        return tables;
    }

    /// The font F of contract 2: the basic face with { U+0041, 2 }, { U+0020, 1 }, { U+00A0, 1 }, { U+1F600, 4 }
    static PDFContentEmbeddedFont createFontF(int familyClass = 0x0802)
    {
        PDFContentEmbeddedFont font;
        font.face = PDFContentFontEmbedding::createFace(basicTables(familyClass), QStringLiteral("Test Sans"), nullptr);
        font.glyphs = { { U'A', 2 }, { U' ', 1 }, { char32_t(0x00A0), 1 }, { char32_t(0x1F600), 4 } };
        return font;
    }

    /// The references R of the rows (the numbers 21 ... 26)
    static PDFContentEmbeddedFontReferences createReferences()
    {
        PDFContentEmbeddedFontReferences references;
        references.fontFile = PDFObjectReference(21, 0);
        references.cidToGidMap = PDFObjectReference(22, 0);
        references.toUnicode = PDFObjectReference(23, 0);
        references.descriptor = PDFObjectReference(24, 0);
        references.descendant = PDFObjectReference(25, 0);
        references.font = PDFObjectReference(26, 0);
        return references;
    }

    static PDFDocument createEmptyDocument()
    {
        PDFDocumentBuilder builder;
        builder.createDocument();
        return builder.build();
    }

    /// An empty document (the reader of the streams and of the fonts of the rows)
    static const PDFDocument* getEmptyDocument()
    {
        static const PDFDocument document = createEmptyDocument();
        return &document;
    }

    /// The decoded data of a stream object
    static QByteArray decode(const PDFObject& object)
    {
        return object.isStream() ? getEmptyDocument()->getDecodedStream(object.getStream()) : QByteArray();
    }

    /// An entry of a dictionary object (a null object for another object)
    static PDFObject entry(const PDFObject& object, const char* key)
    {
        return object.isDictionary() ? object.getDictionary()->get(key) : (object.isStream() ? object.getStream()->getDictionary()->get(key) : PDFObject());
    }

    /// An object as text: an integer "300", a real "722.16796875" (17 digits, shortest), an array "[ ... ]", a name
    /// "/N", a reference "n g R"
    static QByteArray describe(const PDFObject& object)
    {
        switch (object.getType())
        {
            case PDFObject::Type::Int:
                return QByteArray::number(qlonglong(object.getInteger()));
            case PDFObject::Type::Real:
                return QByteArray::number(object.getReal(), 'g', 17);
            case PDFObject::Type::Name:
                return "/" + object.getString();
            case PDFObject::Type::Reference:
                return QByteArray::number(qlonglong(object.getReference().objectNumber)) + " " + QByteArray::number(qlonglong(object.getReference().generation)) + " R";
            case PDFObject::Type::Array:
            {
                QByteArray text = "[";
                for (const PDFObject& item : *object.getArray())
                {
                    text += " " + describe(item);
                }
                return text + " ]";
            }
            default:
                return "?";
        }
    }

    /// numGlyphs of "maxp" of a font file (-1 when it cannot be read)
    static int getGlyphCount(const QByteArray& program)
    {
        Fonts::Tables tables;
        return Fonts::readFontFile(program, &tables) && tables.count("maxp") ? Fonts::readU16(tables["maxp"], 4) : -1;
    }

    /// The font object of the six objects read by the library; nullptr, when it refuses them
    static PDFFontPointer readFont(const PDFContentEmbeddedFontObjects& objects)
    {
        try
        {
            return PDFFont::createFont(PDFContentFontEmbedding::createDirectFontObject(objects), "F1", getEmptyDocument());
        }
        catch (const PDFException&)
        {
            return PDFFontPointer();
        }
    }

    /// The text of /ToUnicode of contract 2 with the given entries (each "<cid> <value>")
    static QByteArray createToUnicodeText(const QList<QByteArray>& entries)
    {
        QByteArray data("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
                        "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
                        "/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n"
                        "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n");
        data += QByteArray::number(entries.size()) + " beginbfchar\n";
        for (const QByteArray& item : entries)
        {
            data += item + "\n";
        }
        data += "endbfchar\nendcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
        return data;
    }

    /// A request of the embeddable family of the rows
    static PDFContentFontRequest getRequest(bool isBold = false, bool isItalic = false)
    {
        return PDFContentFontRequest{ Families::getEmbeddableFamily(), isBold, isItalic, PDFFontPointer() };
    }

    /// A regular request of a family
    static PDFContentFontRequest getRequestOf(const QString& family)
    {
        return PDFContentFontRequest{ family, false, false, PDFFontPointer() };
    }

    /// The 33 families of the rows of the face limit, "PDF4QT Test Face 01" ... "33": each a face of its own key (the
    /// "name" table differs, so does checkSumAdjustment of "head"); empty, when one does not resolve to its font
    static QStringList registerFaceFamilies()
    {
        QStringList families;
        for (int i = 1; i <= 33; ++i)
        {
            const QString family = QStringLiteral("PDF4QT Test Face %1").arg(i, 2, 10, QLatin1Char('0'));
            if (!Families::registerFamily(family, -1))
            {
                return QStringList();
            }
            families << family;
        }
        return families;
    }

    /// SetTextProperties of the font family \p family for the items first ... first + count - 1 of a text
    static PDFContentCommandPointer createSetFamily(PDFContentNodeReference text, size_t first, size_t count, const QString& family)
    {
        PDFContentTextProperties properties;
        properties.font = getRequestOf(family);
        return PDFContentTextCommands::createSetTextProperties(text, first, count, std::move(properties));
    }

    /// A font file of the resources of the library under another family name (the "name" table of createNameTable,
    /// the style "Regular", the PostScript name the family without its spaces and "-Regular"); empty, when the
    /// resource is missing
    static QByteArray createFamilyFileOf(const QString& resource, const QString& family)
    {
        QFile file(resource);
        if (!file.open(QIODevice::ReadOnly))
        {
            return QByteArray();
        }
        QString postScriptName = family;
        postScriptName.remove(QLatin1Char(' '));
        return Fonts::withTable(file.readAll(), "name", Fonts::createNameTable(family, QStringLiteral("Regular"), postScriptName + QStringLiteral("-Regular")));
    }

    /// The boxes of the outline of a glyph of a provider font (empty for no outline)
    static QRectF getGlyphBox(const PDFContentFontProvider* provider, PDFObjectReference font, unsigned int code)
    {
        return getBox(provider->getGlyphPath(font, code));
    }

    /// The fonts of a written document, which are Type 0 fonts with a /FontFile2
    static std::vector<ContentFontEmbeddingWrittenFont> getWrittenFonts(const PDFDocument& document)
    {
        std::vector<ContentFontEmbeddingWrittenFont> result;
        const PDFObjectStorage::PDFObjects& objects = document.getStorage().getObjects();
        for (size_t i = 0; i < objects.size(); ++i)
        {
            const PDFObject& object = objects[i].object;
            if (!object.isDictionary() || !(entry(object, "Subtype") == PDFObject::createName("Type0")))
            {
                continue;
            }

            ContentFontEmbeddingWrittenFont font;
            font.reference = PDFObjectReference(PDFInteger(i), objects[i].generation);
            font.baseFont = entry(object, "BaseFont").getString();
            font.toUnicode = document.getDecodedStream(document.getObject(entry(object, "ToUnicode")).getStream());
            // Copies: PDFDocument::getObject of a direct object (a temporary of entry) is a reference to that object
            const PDFObject descendants = document.getObject(entry(object, "DescendantFonts"));
            if (!descendants.isArray() || descendants.getArray()->getCount() != 1)
            {
                continue;
            }
            const PDFObject descendant = document.getObject(descendants.getArray()->getItem(0));
            font.widths = document.getObject(entry(descendant, "W"));
            const PDFObject cidToGidMap = document.getObject(entry(descendant, "CIDToGIDMap"));
            font.cidToGidMap = cidToGidMap.isStream() ? document.getDecodedStream(cidToGidMap.getStream()) : QByteArray();
            const PDFObject descriptor = document.getObject(entry(descendant, "FontDescriptor"));
            font.fontName = entry(descriptor, "FontName").getString();
            font.fontFamily = entry(descriptor, "FontFamily").getString();
            const PDFObject program = document.getObject(entry(descriptor, "FontFile2"));
            font.program = program.isStream() ? document.getDecodedStream(program.getStream()) : QByteArray();
            result.push_back(std::move(font));
        }
        return result;
    }

    /// The count of the Type 3 fonts of a document
    static int getType3FontCount(const PDFDocument& document)
    {
        int count = 0;
        for (const PDFObjectStorage::Entry& item : document.getStorage().getObjects())
        {
            if (item.object.isDictionary() && entry(item.object, "Subtype") == PDFObject::createName("Type3"))
            {
                ++count;
            }
        }
        return count;
    }

    /// The box of a path of a provider in the glyph space (control points included, as PDFContentPath::getBoundingBox)
    static QRectF getBox(const std::optional<PDFContentPath>& path)
    {
        return path ? path->getBoundingBox() : QRectF();
    }

    static bool isNear(const QRectF& left, const QRectF& right, qreal epsilon)
    {
        return std::abs(left.left() - right.left()) < epsilon && std::abs(left.top() - right.top()) < epsilon &&
               std::abs(left.right() - right.right()) < epsilon && std::abs(left.bottom() - right.bottom()) < epsilon;
    }

    static QByteArray describe(const QRectF& box)
    {
        return QStringLiteral("[%1 %2 %3 %4]").arg(box.left()).arg(box.top()).arg(box.right()).arg(box.bottom()).toLatin1();
    }

    /// The code points of the repository font, which have one glyph of their own (not 0), from U+0021 on
    static std::u32string getCodePointsWithGlyphs(size_t count)
    {
        const QRawFont rawFont(Families::getRepositoryFontFile(), 1000.0);
        std::u32string result;
        for (char32_t codePoint = 0x21; codePoint < 0x3000 && result.size() < count; ++codePoint)
        {
            if (codePoint >= 0x7F && codePoint <= 0xA0)
            {
                continue;
            }
            const QList<quint32> glyphs = rawFont.glyphIndexesForString(QString::fromUcs4(&codePoint, 1));
            if (glyphs.size() == 1 && glyphs.front() != 0)
            {
                result.push_back(codePoint);
            }
        }
        return result;
    }

    /// The glyph boxes and advances of two-byte codes shown in a direct Type 0 font object, realized in the size 100
    static bool showCodes(const PDFObject& fontObject, const QByteArray& codes, std::vector<QRectF>* boxes, std::vector<PDFReal>* advances)
    {
        try
        {
            PDFRenderErrorReporterDummy reporter;
            const PDFFontPointer font = PDFFont::createFont(fontObject, "F1", getEmptyDocument());
            const PDFRealizedFontPointer realizedFont = PDFRealizedFont::createRealizedFont(font, 100.0, &reporter);
            if (!realizedFont)
            {
                return false;
            }

            TextSequence sequence;
            realizedFont->fillTextSequence(codes, sequence, &reporter);
            for (const TextSequenceItem& item : sequence.items)
            {
                boxes->push_back((item.glyph && !item.glyph->isEmpty()) ? item.glyph->getBoundingRect() : QRectF());
                advances->push_back(item.advance);
            }
        }
        catch (const PDFException&)
        {
            return false;
        }
        return true;
    }

    /// A direct Type 0 font over a whole font file: /CIDToGIDMap /Identity (the code is the glyph index)
    static PDFObject createWholeFileFont(const QByteArray& file)
    {
        PDFDictionaryBuilder stream;
        stream.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(file.size()));
        stream.setEntry(PDFInplaceOrMemoryString("Length1"), PDFObject::createInteger(file.size()));
        QByteArray data = file;
        const PDFObject program = PDFObject::createStream(PDFStream(std::move(stream), std::move(data)));

        PDFDictionaryBuilder descriptor;
        descriptor.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("FontDescriptor"));
        descriptor.setEntry(PDFInplaceOrMemoryString("FontName"), PDFObject::createName("Whole"));
        descriptor.setEntry(PDFInplaceOrMemoryString("Flags"), PDFObject::createInteger(4));
        descriptor.setEntry(PDFInplaceOrMemoryString("FontFile2"), program);

        PDFDictionaryBuilder systemInfo;
        systemInfo.setEntry(PDFInplaceOrMemoryString("Registry"), PDFObject::createString("Adobe"));
        systemInfo.setEntry(PDFInplaceOrMemoryString("Ordering"), PDFObject::createString("Identity"));
        systemInfo.setEntry(PDFInplaceOrMemoryString("Supplement"), PDFObject::createInteger(0));

        PDFDictionaryBuilder descendant;
        descendant.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        descendant.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("CIDFontType2"));
        descendant.setEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName("Whole"));
        descendant.setEntry(PDFInplaceOrMemoryString("CIDSystemInfo"), PDFObject::createDictionary(std::move(systemInfo)));
        descendant.setEntry(PDFInplaceOrMemoryString("FontDescriptor"), PDFObject::createDictionary(std::move(descriptor)));
        descendant.setEntry(PDFInplaceOrMemoryString("CIDToGIDMap"), PDFObject::createName("Identity"));

        PDFArrayBuilder descendants;
        descendants.appendItem(PDFObject::createDictionary(std::move(descendant)));
        PDFDictionaryBuilder font;
        font.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        font.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Type0"));
        font.setEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName("Whole"));
        font.setEntry(PDFInplaceOrMemoryString("Encoding"), PDFObject::createName("Identity-H"));
        font.setEntry(PDFInplaceOrMemoryString("DescendantFonts"), PDFObject::createArray(std::move(descendants)));
        return PDFObject::createDictionary(std::move(font));
    }

    /// A document of one page with the content \p content and the six objects of a font as /F
    static PDFDocument createDocumentWithFont(const PDFContentEmbeddedFont& font, const std::vector<quint16>& cids, QByteArray content)
    {
        return ContentTestDocuments::createDocument(std::move(content), [&font, &cids](PDFDocumentBuilder* builder)
        {
            PDFContentEmbeddedFontReferences references;
            for (PDFObjectReference* reference : { &references.fontFile, &references.cidToGidMap, &references.toUnicode, &references.descriptor, &references.descendant, &references.font })
            {
                *reference = builder->addObject(PDFObject::createNull());
            }

            const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(font, cids, references);
            if (objects)
            {
                builder->setObject(references.fontFile, objects->fontFile);
                builder->setObject(references.cidToGidMap, objects->cidToGidMap);
                builder->setObject(references.toUnicode, objects->toUnicode);
                builder->setObject(references.descriptor, objects->descriptor);
                builder->setObject(references.descendant, objects->descendant);
                builder->setObject(references.font, objects->font);
            }

            PDFDictionaryBuilder fonts;
            fonts.setEntry(PDFInplaceOrMemoryString("F"), PDFObject::createReference(references.font));
            PDFDictionaryBuilder resources;
            resources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fonts)));
            return resources;
        });
    }

    /// A document read again from its written bytes
    static PDFDocument rewrite(const PDFDocument& document, QByteArray* bytes)
    {
        QBuffer buffer(bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!PDFDocumentWriter(nullptr).write(&buffer, &document))
        {
            return PDFDocument();
        }
        buffer.close();
        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        return reader.readFromBuffer(*bytes);
    }
};

using Helper = ContentFontEmbeddingTestHelper;

/// A session over the pages of a document, every page loaded
class ContentFontEmbeddingFixture : public pdftest::ContentSessionFixture
{
public:
    explicit ContentFontEmbeddingFixture(const PDFDocument& document) :
        ContentSessionFixture(document)
    {
        for (size_t i = 0; i < m_document->getCatalog()->getPageCount(); ++i)
        {
            loadPage(PDFInteger(i));
        }
    }

    explicit ContentFontEmbeddingFixture(int pageCount = 1) :
        ContentFontEmbeddingFixture(ContentTestDocuments::createAppenderDocument(pageCount))
    {

    }

    PDFContentContainerKey page(int pageIndex = 0) const { return m_session->getPageKey(pageIndex); }
    PDFContentContainerPointer container(int pageIndex = 0) const { return m_session->getContainer(page(pageIndex)); }
    PDFContentNodeReference root(int pageIndex = 0) const { return PDFContentNodeReference{ page(pageIndex), container(pageIndex)->getRoot()->getId() }; }
    PDFContentFontProvider* provider() const { return m_session->getFontProvider(); }
    const PDFDocument* document() const { return m_document.data(); }

    PDFContentNodeReference text(size_t index = 0, int pageIndex = 0) const
    {
        const std::vector<PDFContentNodeId> texts = getNodeIds(page(pageIndex), PDFContentNodeKind::TextObject);
        return index < texts.size() ? PDFContentNodeReference{ page(pageIndex), texts[index] } : PDFContentNodeReference();
    }

    PDFContentTextModel model(size_t index = 0, int pageIndex = 0) const { return PDFContentTextCommands::getModel(m_session.get(), text(index, pageIndex)); }

    /// A new text of the size 10 at \p origin of a page
    bool addText(const QString& text, const PDFContentFontRequest& request, QPointF origin = QPointF(20, 30), int pageIndex = 0, QString* errorText = nullptr)
    {
        PDFContentNewTextOptions options;
        options.font = request;
        options.fontSize = 10.0;
        return execute(PDFContentTextCommands::createAddText(root(pageIndex), -1, origin, text, options), errorText);
    }

    /// Text typed into a text at a position
    bool type(size_t textIndex, size_t position, const QString& text, int pageIndex = 0)
    {
        return execute(PDFContentTextCommands::createReplaceText(this->text(textIndex, pageIndex), position, 0, text, std::nullopt));
    }

    /// The font object of the run of the item \p item of a text
    PDFObjectReference fontOf(size_t item, size_t textIndex = 0, int pageIndex = 0) const
    {
        const PDFContentTextModel textModel = model(textIndex, pageIndex);
        return item < textModel.getItemCount() ? textModel.getRuns()[textModel.getItems()[item].run].fontObject.getReference() : PDFObjectReference();
    }

    /// The document written by the writer of the tool (all pages), with \p options
    PDFDocumentPointer write(const PDFContentDocumentWriter::Options& options = PDFContentDocumentWriter::Options()) const
    {
        return writeSnapshot(*m_session->createSnapshot(), options);
    }

    /// The document written by the writer of the tool from a snapshot taken earlier
    PDFDocumentPointer writeSnapshot(const PDFContentEditSnapshot& snapshot, const PDFContentDocumentWriter::Options& options = PDFContentDocumentWriter::Options()) const
    {
        PDFDocumentBuilder builder(m_document.data());
        const PDFContentWriteResult result = PDFContentDocumentWriter::write(m_document.data(), snapshot, &builder, options, nullptr, nullptr);
        if (result.status != PDFContentWriteResult::Status::Success)
        {
            return PDFDocumentPointer();
        }
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }
};

using Fixture = ContentFontEmbeddingFixture;

/// A command, which encodes characters in the fallback fonts and is refused then (the objects it made are dropped by
/// the session)
class ContentFontEmbeddingRefusedCommand : public PDFContentCommand
{
public:
    explicit ContentFontEmbeddingRefusedCommand(std::u32string codePoints, PDFContentFontRequest request) :
        m_codePoints(std::move(codePoints)),
        m_request(std::move(request))
    {

    }

    virtual bool apply(PDFContentEditSession* session, QString* errorText) override
    {
        m_glyphs = session->getFontProvider()->encode(session, m_codePoints, m_request);
        *errorText = QStringLiteral("refused");
        return false;
    }

    virtual void revert(PDFContentEditSession* session) override { Q_UNUSED(session); }
    virtual QString getText() const override { return QStringLiteral("Refused"); }
    virtual PDFInteger getPageIndex() const override { return 0; }
    virtual QByteArray getType() const override { return "refused"; }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

    const std::vector<PDFContentFallbackGlyph>& getGlyphs() const { return m_glyphs; }

private:
    std::u32string m_codePoints;
    PDFContentFontRequest m_request;
    std::vector<PDFContentFallbackGlyph> m_glyphs;
};

class ContentFontEmbeddingTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // Contract 2
    void subsetTagKnownAnswers();
    void widthValues();
    void styleSynthesized();
    void faceRefusals_data();
    void faceRefusals();
    void objectsRefused_data();
    void objectsRefused();
    void objectsOfFont();
    void toUnicodeBytes();
    void toUnicodeSections();
    void descriptorOfBasicFace();
    void descriptorOfRealFont();
    void descriptorRounding();
    void nameWithoutPostScriptName();
    void reducedObjects();
    void directObjectReadsAsFont();
    void realFontReadsBack();

    // Contract 3
    void encodeGivesEmbeddedGlyphs();
    void codeIsStable();
    void oneVersionPerCall();
    void noVersionForKnownCharacters();
    void fontFullAfter256();
    void synthesizedStyleStaysType3();
    void regularRequestIsEmbeddable();
    void variableFontStaysType3();
    void faceSharedByRequests();
    void cascadeGlyphInItsOwnFont();
    void glyphPathOfEmbeddedFont();
    void refusedCommandDropsVersion();
    void undoRedoKeepsFonts();
    void undoThenTypeAnotherCharacter();
    void latestFontOfVersions();
    void requestOfEmbeddedFont();
    void typingIntoNewTextIsStep1();
    void displayDrawsEmbeddedGlyph();
    void convertToPathsOfEmbeddedText();
    void renderingModeOfNewText();
    void versionOfAnotherFont_data();
    void versionOfAnotherFont();
    void faceCacheReleasesTables();
    void deadVersionsErased();
    void sharedGlyphThroughProvider();
    void documentFontIsNoFontOfSession();
    void shapeDifference();
    void repositoryFontsAreEmbeddable();
    void damagedGlyphGoesToType3();
    void faceWithoutLetterH();
    void synthesizedOutlineIsCaught();
    void triedFamiliesReleaseFaces();
    void refusedVersionForgottenAtOnce();
    void embeddableAtFaceLimit();

    // Contract 4
    void writeOfSnapshotWithoutEmbeddedFonts();
    void writtenFontHasUsedGlyphsOnly();
    void deletedTextLeavesNoFont();
    void olderVersionEntriesNameNewest();
    void sharedByTwoPages();
    void skippedPageKeepsGlyphsOut();
    void pinnedFontIsNotReduced();
    void mergedStepVersionIsReduced();
    void previewHasTheFont();
    void incrementalSaveAppendsFont();
    void typedTextReadsBack();
    void sharedGlyphReadsBack();
    void textOutsideBasicPlane();
    void wordSpacingHasNoEffect();
    void invisibleNewTextIsFlagged();

    // Contract 5
    void pasteInSameSessionSharesFont();
    void pasteInOtherDocumentCopiesFont();
    void reopenedDocumentGetsSecondFont();
    void familyOfNonAsciiName();
    void type3TextIsNotConverted();
};

void ContentFontEmbeddingTest::initTestCase()
{
    // The families of the rows (contenttestfonts.h): each resolves to a font with a font file; the subsetter accepts
    // the basic font of the builder. A failure here fails the program - no row is skipped.
    QVERIFY2(Families::registerEmbeddableFamily(), "the family PDF4QT Test Sans does not resolve to its font");
    QVERIFY2(Families::registerRestrictedFamily(), "the family PDF4QT Test Restricted does not resolve to its font");
    QVERIFY2(Families::registerNoSubsettingFamily(), "the family PDF4QT Test No Subsetting does not resolve to its font");
    QVERIFY2(Families::registerVariableFamily(), "the family PDF4QT Test Variable does not resolve to its font");
    QVERIFY2(Families::registerDamagedFamily(), "the family PDF4QT Test Damaged does not resolve to its font");
    QVERIFY2(Helper::isSubsetterReady(), "PDFTrueTypeSubsetter::createSubset refuses the basic font of the builder");
}

// ---- contract 2 ----

void ContentFontEmbeddingTest::subsetTagKnownAnswers()
{
    // SHA-256("abc") = BA 78 16 BF 8F 01 ...: 186, 120, 22, 191, 143, 1 modulo 26 = 4, 16, 22, 9, 13, 1
    QCOMPARE(PDFContentFontEmbedding::getSubsetTag("abc"), QByteArray("EQWJNB"));
    // SHA-256("") = E3 B0 C4 42 98 FC: 19, 20, 14, 14, 22, 18
    QCOMPARE(PDFContentFontEmbedding::getSubsetTag(QByteArray()), QByteArray("TUOOWS"));
}

void ContentFontEmbeddingTest::widthValues()
{
    // 1000 x advance / unitsPerEm, not rounded (contract 2, "the widths")
    QCOMPARE(PDFContentFontEmbedding::getWidth(1479, 2048), 722.16796875);
    QCOMPARE(PDFContentFontEmbedding::getWidth(1366, 2048), 666.9921875);
    QCOMPARE(PDFContentFontEmbedding::getWidth(1024, 2048), 500.0);
    QCOMPARE(PDFContentFontEmbedding::getWidth(300, 1000), 300.0);
    QCOMPARE(PDFContentFontEmbedding::getWidth(0, 1000), 0.0);
    QCOMPARE(PDFContentFontEmbedding::getWidth(65535, 16), 4095937.5);
    QCOMPARE(PDFContentFontEmbedding::getWidth(1000, 0), 0.0);
}

void ContentFontEmbeddingTest::styleSynthesized()
{
    // The twelve cases of contract 2, "the synthesized style"
    PDFTrueTypeFaceInfo regular;
    regular.weightClass = 400;
    auto with = [](quint16 macStyle, quint16 weightClass, quint16 fsSelection)
    {
        PDFTrueTypeFaceInfo info;
        info.macStyle = macStyle;
        info.weightClass = weightClass;
        info.fsSelection = fsSelection;
        return info;
    };

    QVERIFY(PDFContentFontEmbedding::isStyleSynthesized(700, false, regular));
    QVERIFY(PDFContentFontEmbedding::isStyleSynthesized(400, true, regular));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(700, false, with(0, 700, 0)));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(700, false, with(1, 400, 0)));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(700, false, with(0, 400, 0x0020)));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(400, true, with(2, 400, 0)));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(400, true, with(0, 400, 0x0001)));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(400, true, with(0, 400, 0x0200)));
    QVERIFY(PDFContentFontEmbedding::isStyleSynthesized(700, true, with(2, 400, 0)));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(400, false, regular));
    QVERIFY(!PDFContentFontEmbedding::isStyleSynthesized(599, false, regular));
    QVERIFY(PDFContentFontEmbedding::isStyleSynthesized(600, false, regular));
}

void ContentFontEmbeddingTest::faceRefusals_data()
{
    QTest::addColumn<int>("damage");
    QTest::addColumn<int>("reason");
    QTest::newRow("NoGlyf") << int(Fonts::Damage::NoGlyf) << int(PDFTrueTypeSubsetError::NoGlyphOutlines);
    QTest::newRow("Variable") << int(Fonts::Damage::Variable) << int(PDFTrueTypeSubsetError::VariableFont);
    QTest::newRow("NoHead") << int(Fonts::Damage::NoHead) << int(PDFTrueTypeSubsetError::MissingTable);
    QTest::newRow("HeadMagic") << int(Fonts::Damage::HeadMagic) << int(PDFTrueTypeSubsetError::InvalidTable);
}

void ContentFontEmbeddingTest::faceRefusals()
{
    QFETCH(int, damage);
    QFETCH(int, reason);

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFContentEmbeddedFacePointer face = PDFContentFontEmbedding::createFace(Fonts::createDamagedTables(Fonts::Damage(damage)), QStringLiteral("Test Sans"), &error);
    QVERIFY(!face);
    QCOMPARE(int(error), reason);

    // The basic face is accepted
    QVERIFY(PDFContentFontEmbedding::createFace(Helper::basicTables(), QStringLiteral("Test Sans"), &error));
    QCOMPARE(int(error), int(PDFTrueTypeSubsetError::None));
}

void ContentFontEmbeddingTest::objectsRefused_data()
{
    QTest::addColumn<int>("variant");
    QTest::newRow("cidZero") << 0;
    QTest::newRow("cidAboveGlyphs") << 1;
    QTest::newRow("cidTwice") << 2;
    QTest::newRow("emptyList") << 3;
    QTest::newRow("faceRefusedBySubsetter") << 4;
}

void ContentFontEmbeddingTest::objectsRefused()
{
    QFETCH(int, variant);
    const PDFContentEmbeddedFontReferences references = Helper::createReferences();

    // Each refusal alone: the same call with a valid list is accepted (with the body of the subsetter)
    std::vector<quint16> refused;
    PDFContentEmbeddedFont font;
    font.glyphs = { { U'A', 2 }, { U' ', 1 }, { char32_t(0x00A0), 1 }, { char32_t(0x1F600), 4 } };
    font.face = std::make_shared<PDFContentEmbeddedFace>(PDFContentEmbeddedFace{ Helper::basicTables(), PDFTrueTypeFaceInfo(), QStringLiteral("Test Sans") });
    switch (variant)
    {
        case 0:
            refused = { 0, 1 };
            break;
        case 1:
            refused = { 1, 5 };
            break;
        case 2:
            refused = { 2, 1, 2 };
            break;
        case 3:
            break;
        case 4:
        {
            PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
            font.face = PDFContentFontEmbedding::createFace(Fonts::createDamagedTables(Fonts::Damage::ComponentIndex), QStringLiteral("Test Sans"), &error);
            QVERIFY(font.face);
            font.glyphs = { { U'A', 4 } };
            refused = { 1 };
            break;
        }
        default:
            QFAIL("unknown variant");
    }

    QVERIFY(!PDFContentFontEmbedding::createObjects(font, refused, references).has_value());
    if (variant != 4)
    {
        QVERIFY(PDFContentFontEmbedding::createObjects(Helper::createFontF(), { 1, 2 }, references).has_value());
    }
}

void ContentFontEmbeddingTest::objectsOfFont()
{
    const PDFContentEmbeddedFontReferences r = Helper::createReferences();
    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(Helper::createFontF(), { 1, 2, 3, 4 }, r);
    QVERIFY(objects);

    // The Type 0 font (Table 119)
    QCOMPARE(Helper::entry(objects->font, "Type"), PDFObject::createName("Font"));
    QCOMPARE(Helper::entry(objects->font, "Subtype"), PDFObject::createName("Type0"));
    QCOMPARE(Helper::entry(objects->font, "Encoding"), PDFObject::createName("Identity-H"));
    QCOMPARE(Helper::describe(Helper::entry(objects->font, "DescendantFonts")), QByteArray("[ 25 0 R ]"));
    QCOMPARE(Helper::entry(objects->font, "ToUnicode"), PDFObject::createReference(r.toUnicode));

    // The CIDFont (Table 115): /DW the advance of the glyph 0 (500 of 1000 units), the widths of "hmtx" (300, 250,
    // 250, 900)
    QCOMPARE(Helper::entry(objects->descendant, "Subtype"), PDFObject::createName("CIDFontType2"));
    const PDFObject systemInfo = Helper::entry(objects->descendant, "CIDSystemInfo");
    QCOMPARE(Helper::entry(systemInfo, "Registry"), PDFObject::createString("Adobe"));
    QCOMPARE(Helper::entry(systemInfo, "Ordering"), PDFObject::createString("Identity"));
    QCOMPARE(Helper::entry(systemInfo, "Supplement"), PDFObject::createInteger(0));
    QCOMPARE(Helper::entry(objects->descendant, "FontDescriptor"), PDFObject::createReference(r.descriptor));
    QCOMPARE(Helper::entry(objects->descendant, "CIDToGIDMap"), PDFObject::createReference(r.cidToGidMap));
    QCOMPARE(Helper::describe(Helper::entry(objects->descendant, "W")), QByteArray("[ 1 [ 300 250 250 900 ] ]"));
    QCOMPARE(Helper::entry(objects->descendant, "DW"), PDFObject::createInteger(500));
    QCOMPARE(Helper::entry(objects->descriptor, "FontFile2"), PDFObject::createReference(r.fontFile));

    // The program: the glyphs 0, 1, 2, 3, 4 (the glyph 4 needs 2 and 3); /Length1 is its length (decoded)
    const QByteArray program = Helper::decode(objects->fontFile);
    QCOMPARE(Helper::getGlyphCount(program), 5);
    QCOMPARE(Helper::entry(objects->fontFile, "Length1"), PDFObject::createInteger(program.size()));
    QCOMPARE(Helper::entry(objects->fontFile, "Filter"), PDFObject::createName("FlateDecode"));
    QCOMPARE(Helper::entry(objects->fontFile, "Length"), PDFObject::createInteger(objects->fontFile.getStream()->getContent()->size()));

    // /CIDToGIDMap: the CIDs 2 and 3 share the glyph 1
    QCOMPARE(Helper::decode(objects->cidToGidMap), QByteArray::fromHex("00000002000100010004"));

    // The three names are one: the tag of the program and the PostScript name without " " and "!"
    const QByteArray name = PDFContentFontEmbedding::getSubsetTag(program) + "+TestSans-Bold";
    QCOMPARE(Helper::entry(objects->font, "BaseFont"), PDFObject::createName(name));
    QCOMPARE(Helper::entry(objects->descendant, "BaseFont"), PDFObject::createName(name));
    QCOMPARE(Helper::entry(objects->descriptor, "FontName"), PDFObject::createName(name));
}

void ContentFontEmbeddingTest::toUnicodeBytes()
{
    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(Helper::createFontF(), { 1, 2, 3, 4 }, Helper::createReferences());
    QVERIFY(objects);
    QCOMPARE(Helper::decode(objects->toUnicode), Helper::createToUnicodeText({ "<0001> <0041>", "<0002> <0020>", "<0003> <00A0>", "<0004> <D83DDE00>" }));
}

void ContentFontEmbeddingTest::toUnicodeSections()
{
    // A font of 101 glyphs: 100 CIDs in the first section, one in the second
    PDFContentEmbeddedFont font = Helper::createFontF();
    font.glyphs.clear();
    std::vector<quint16> cids;
    for (int i = 0; i < 101; ++i)
    {
        font.glyphs.push_back({ char32_t(0x4E00 + i), 2 });
        cids.push_back(quint16(i + 1));
    }

    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(font, cids, Helper::createReferences());
    QVERIFY(objects);
    const QByteArray text = Helper::decode(objects->toUnicode);
    const qsizetype first = text.indexOf("100 beginbfchar\n<0001> <4E00>\n");
    const qsizetype last = text.indexOf("<0064> <4E63>\nendbfchar\n1 beginbfchar\n<0065> <4E64>\nendbfchar\nendcmap\n");
    QVERIFY2(first > 0 && last > first, text.constData());
    QCOMPARE(text.count("beginbfchar"), qsizetype(2));
}

void ContentFontEmbeddingTest::descriptorOfBasicFace()
{
    // /Flags 69 = 4 + 1 (fixed pitch) + 64 (the angle -12); the class 0x08 is sans serif
    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(Helper::createFontF(), { 1 }, Helper::createReferences());
    QVERIFY(objects);
    const PDFObject& descriptor = objects->descriptor;
    QCOMPARE(Helper::entry(descriptor, "Type"), PDFObject::createName("FontDescriptor"));
    QCOMPARE(Helper::entry(descriptor, "Flags"), PDFObject::createInteger(69));
    QCOMPARE(Helper::describe(Helper::entry(descriptor, "FontBBox")), QByteArray("[ 0 0 800 700 ]"));
    QCOMPARE(Helper::entry(descriptor, "ItalicAngle"), PDFObject::createReal(-12.0));
    QCOMPARE(Helper::entry(descriptor, "Ascent"), PDFObject::createInteger(800));
    QCOMPARE(Helper::entry(descriptor, "Descent"), PDFObject::createInteger(-200));
    QCOMPARE(Helper::entry(descriptor, "CapHeight"), PDFObject::createInteger(660));
    QCOMPARE(Helper::entry(descriptor, "StemV"), PDFObject::createInteger(169));
    QCOMPARE(Helper::entry(descriptor, "FontWeight"), PDFObject::createInteger(700));
    QCOMPARE(Helper::entry(descriptor, "FontFamily"), PDFObject::createString("Test Sans"));

    // The class 0x01 (serif): + 2 = 71; the class 0x0A (script): + 8 = 77
    const std::optional<PDFContentEmbeddedFontObjects> serif = PDFContentFontEmbedding::createObjects(Helper::createFontF(0x0102), { 1 }, Helper::createReferences());
    const std::optional<PDFContentEmbeddedFontObjects> script = PDFContentFontEmbedding::createObjects(Helper::createFontF(0x0A00), { 1 }, Helper::createReferences());
    QVERIFY(serif && script);
    QCOMPARE(Helper::entry(serif->descriptor, "Flags"), PDFObject::createInteger(71));
    QCOMPARE(Helper::entry(script->descriptor, "Flags"), PDFObject::createInteger(77));

    // Every class of the serifs (1, 2, 3, 4, 5, 7) and none other
    for (int familyClass = 0; familyClass <= 12; ++familyClass)
    {
        const std::optional<PDFContentEmbeddedFontObjects> other = PDFContentFontEmbedding::createObjects(Helper::createFontF(familyClass << 8), { 1 }, Helper::createReferences());
        QVERIFY(other);
        const bool isSerif = familyClass == 1 || familyClass == 2 || familyClass == 3 || familyClass == 4 || familyClass == 5 || familyClass == 7;
        const PDFInteger expected = 69 + (isSerif ? 2 : 0) + (familyClass == 10 ? 8 : 0);
        QCOMPARE(Helper::entry(other->descriptor, "Flags"), PDFObject::createInteger(expected));
    }

    // A weight above 1000: /FontWeight 900, /StemV of the weight 1000 (10 + 220 x 950 / 900 = 242.2)
    PDFContentEmbeddedFont heavy = Helper::createFontF();
    PDFTrueTypeTables heavyTables = Helper::basicTables();
    heavyTables["OS/2"] = Fonts::createOs2Table(1500, 8, 0x0020, 0x0802, 660);
    heavy.face = PDFContentFontEmbedding::createFace(heavyTables, QStringLiteral("Test Sans"), nullptr);
    const std::optional<PDFContentEmbeddedFontObjects> heavyObjects = PDFContentFontEmbedding::createObjects(heavy, { 1 }, Helper::createReferences());
    QVERIFY(heavyObjects);
    QCOMPARE(Helper::entry(heavyObjects->descriptor, "FontWeight"), PDFObject::createInteger(900));
    QCOMPARE(Helper::entry(heavyObjects->descriptor, "StemV"), PDFObject::createInteger(242));
}

void ContentFontEmbeddingTest::descriptorOfRealFont()
{
    // LiberationSans-Regular.ttf: 2048 units, the box -1114 -621 2666 2007 (-543.95 down, -303.22 down, 1301.76 up,
    // 979.98 up), 1854 / -434 (905.27, -211.91), sCapHeight 1409 (687.99), the weight 400 (StemV 95.56), class 0x08
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(Families::getRepositoryFontFile(), &tables));
    PDFContentEmbeddedFont font;
    font.face = PDFContentFontEmbedding::createFace(tables, QStringLiteral("Liberation Sans"), nullptr);
    QVERIFY(font.face);
    font.glyphs = { { U'A', 36 } };

    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(font, { 1 }, Helper::createReferences());
    QVERIFY(objects);
    const PDFObject& descriptor = objects->descriptor;
    QCOMPARE(Helper::describe(Helper::entry(descriptor, "FontBBox")), QByteArray("[ -544 -304 1302 980 ]"));
    QCOMPARE(Helper::entry(descriptor, "Ascent"), PDFObject::createInteger(905));
    QCOMPARE(Helper::entry(descriptor, "Descent"), PDFObject::createInteger(-212));
    QCOMPARE(Helper::entry(descriptor, "CapHeight"), PDFObject::createInteger(688));
    QCOMPARE(Helper::entry(descriptor, "StemV"), PDFObject::createInteger(96));
    QCOMPARE(Helper::entry(descriptor, "FontWeight"), PDFObject::createInteger(400));
    QCOMPARE(Helper::entry(descriptor, "Flags"), PDFObject::createInteger(4));
    QCOMPARE(Helper::entry(descriptor, "ItalicAngle"), PDFObject::createReal(0.0));
    QCOMPARE(Helper::entry(descriptor, "FontName").getString().mid(6), QByteArray("+LiberationSans"));
}

void ContentFontEmbeddingTest::descriptorRounding()
{
    // 2048 units, the box -11 -5 1001 1903 (-5.37, -2.44, 488.77, 929.2), the ascender 1854 (905.27), the descender
    // 434 above the base line (a descender, which is no depth: /Descent is the floor of the lowest point of "head",
    // -2.44 -> -3; Table 120: "a negative number"), no "OS/2" (no weight, no cap height)
    auto createObjects = [](int descender, int yMin) -> std::optional<PDFContentEmbeddedFontObjects>
    {
        Fonts::Description description = Fonts::createBasicDescription();
        description.unitsPerEm = 2048;
        description.ascender = 1854;
        description.descender = descender;
        Fonts::Tables tables = Fonts::createTables(description);
        tables["head"] = Fonts::withU16(tables["head"], 36, -11);
        tables["head"] = Fonts::withU16(tables["head"], 38, yMin);
        tables["head"] = Fonts::withU16(tables["head"], 40, 1001);
        tables["head"] = Fonts::withU16(tables["head"], 42, 1903);

        PDFContentEmbeddedFont font;
        font.face = PDFContentFontEmbedding::createFace(tables, QStringLiteral("Round"), nullptr);
        if (!font.face)
        {
            return std::nullopt;
        }
        font.glyphs = { { U'A', 2 } };
        return PDFContentFontEmbedding::createObjects(font, { 1 }, Helper::createReferences());
    };

    const std::optional<PDFContentEmbeddedFontObjects> objects = createObjects(434, -5);
    QVERIFY(objects);
    const PDFObject& descriptor = objects->descriptor;
    QCOMPARE(Helper::describe(Helper::entry(descriptor, "FontBBox")), QByteArray("[ -6 -3 489 930 ]"));
    QCOMPARE(Helper::entry(descriptor, "Ascent"), PDFObject::createInteger(905));
    QCOMPARE(Helper::entry(descriptor, "Descent"), PDFObject::createInteger(-3));
    QCOMPARE(Helper::entry(descriptor, "CapHeight"), PDFObject::createInteger(905));
    QCOMPARE(Helper::entry(descriptor, "StemV"), PDFObject::createInteger(0));
    QVERIFY(Helper::entry(descriptor, "FontWeight").isNull());
    QCOMPARE(Helper::entry(descriptor, "Flags"), PDFObject::createInteger(4));

    // /Descent of other descenders and boxes (2048 units): -434 -> -211.91 -> -212; -1 -> -0.49 -> 0, which is no
    // negative number -> the box: -5 -> -2.44 -> -3; 0 -> the box -3; 0 with the lowest point 0 or above the base line
    // -> -1
    const std::pair<std::pair<int, int>, PDFInteger> cases[] = { { { -434, -5 }, -212 }, { { -1, -5 }, -3 }, { { 0, -5 }, -3 }, { { 0, 0 }, -1 }, { { 0, 7 }, -1 } };
    for (const auto& item : cases)
    {
        const std::optional<PDFContentEmbeddedFontObjects> other = createObjects(item.first.first, item.first.second);
        QVERIFY(other);
        QCOMPARE(Helper::entry(other->descriptor, "Descent"), PDFObject::createInteger(item.second));
    }
}

void ContentFontEmbeddingTest::nameWithoutPostScriptName()
{
    // No "name" table: the family of the face ("Míša Sans 2" without í, š and the spaces), else "Font"
    PDFContentEmbeddedFont font;
    font.face = PDFContentFontEmbedding::createFace(Fonts::createTables(Fonts::createBasicDescription()), QString::fromUtf8("M\xC3\xAD\xC5\xA1" "a Sans 2"), nullptr);
    QVERIFY(font.face);
    font.glyphs = { { U'A', 2 } };
    std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(font, { 1 }, Helper::createReferences());
    QVERIFY(objects);
    QVERIFY2(Helper::entry(objects->font, "BaseFont").getString().endsWith("+MaSans2"), Helper::entry(objects->font, "BaseFont").getString().constData());

    QCOMPARE(Helper::entry(objects->descriptor, "FontFamily"), PDFObject::createString(QByteArray("M\xC3\xAD\xC5\xA1" "a Sans 2")));

    // No family either: "+Font", and the descriptor has no /FontFamily (contract 2: left out for an empty name)
    font.face = PDFContentFontEmbedding::createFace(Fonts::createTables(Fonts::createBasicDescription()), QString(), nullptr);
    objects = PDFContentFontEmbedding::createObjects(font, { 1 }, Helper::createReferences());
    QVERIFY(objects);
    QCOMPARE(Helper::entry(objects->font, "BaseFont").getString().mid(6), QByteArray("+Font"));
    QVERIFY(objects->descriptor.isDictionary() && !objects->descriptor.getDictionary()->hasKey("FontFamily"));
}

void ContentFontEmbeddingTest::reducedObjects()
{
    const PDFContentEmbeddedFont font = Helper::createFontF();
    const PDFContentEmbeddedFontReferences r = Helper::createReferences();

    // The CIDs 2 and 4: the glyphs 0, 1, 2, 3, 4 again (the glyph 4 needs 2 and 3), the CIDs 1 and 3 map to 0
    const std::optional<PDFContentEmbeddedFontObjects> reduced = PDFContentFontEmbedding::createObjects(font, { 4, 2 }, r);
    QVERIFY(reduced);
    QCOMPARE(Helper::describe(Helper::entry(reduced->descendant, "W")), QByteArray("[ 2 [ 250 ] 4 [ 900 ] ]"));
    QCOMPARE(Helper::entry(reduced->descendant, "DW"), PDFObject::createInteger(500));
    QCOMPARE(Helper::getGlyphCount(Helper::decode(reduced->fontFile)), 5);
    QCOMPARE(Helper::decode(reduced->cidToGidMap), QByteArray::fromHex("00000000000100000004"));
    QCOMPARE(Helper::decode(reduced->toUnicode), Helper::createToUnicodeText({ "<0002> <0020>", "<0004> <D83DDE00>" }));

    // The CID 1 alone: the glyphs 0 and 2 only, and another name than the font of all four
    const std::optional<PDFContentEmbeddedFontObjects> single = PDFContentFontEmbedding::createObjects(font, { 1 }, r);
    const std::optional<PDFContentEmbeddedFontObjects> all = PDFContentFontEmbedding::createObjects(font, { 1, 2, 3, 4 }, r);
    QVERIFY(single && all);
    QCOMPARE(Helper::getGlyphCount(Helper::decode(single->fontFile)), 2);
    QCOMPARE(Helper::decode(single->cidToGidMap), QByteArray::fromHex("00000001"));
    QCOMPARE(Helper::describe(Helper::entry(single->descendant, "W")), QByteArray("[ 1 [ 300 ] ]"));
    QVERIFY(Helper::entry(single->font, "BaseFont") != Helper::entry(all->font, "BaseFont"));
}

void ContentFontEmbeddingTest::directObjectReadsAsFont()
{
    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(Helper::createFontF(), { 1, 2, 3, 4 }, Helper::createReferences());
    QVERIFY(objects);
    const PDFFontPointer font = Helper::readFont(*objects);
    QVERIFY(font);
    QCOMPARE(font->getFontType(), FontType::Type0);
    QCOMPARE(font->getFontDescriptor()->fontFile2, Helper::decode(objects->fontFile));
    QVERIFY(PDFContentFontEmbedding::isEmbeddedFont(font.data()));

    // The widths read back: the numbers of /W (an integer object of a whole width)
    const PDFType0Font* type0Font = dynamic_cast<const PDFType0Font*>(font.data());
    QVERIFY(type0Font);
    QCOMPARE(type0Font->getGlyphAdvance(1), 300.0);
    QCOMPARE(type0Font->getGlyphAdvance(4), 900.0);
    QVERIFY(!type0Font->hasExplicitGlyphAdvance(5));

    // Another tag: not a font of this editor
    PDFContentEmbeddedFontObjects other = *objects;
    PDFDictionaryBuilder descriptor(*other.descriptor.getDictionary());
    descriptor.setEntry(PDFInplaceOrMemoryString("FontName"), PDFObject::createName("ABCDEF+TestSans-Bold"));
    other.descriptor = PDFObject::createDictionary(std::move(descriptor));
    const PDFFontPointer otherFont = Helper::readFont(other);
    QVERIFY(otherFont);
    QVERIFY(!PDFContentFontEmbedding::isEmbeddedFont(otherFont.data()));

    // A Type 3 font and no font (the parser reads the data it is given: they live as long as it)
    const QByteArray type3Data("<< /Type /Font /Subtype /Type3 /FontBBox [0 0 100 100] /FontMatrix [0.01 0 0 0.01 0 0] /CharProcs << >> "
                               "/Encoding << /Type /Encoding /Differences [65 /A] >> /FirstChar 65 /LastChar 65 /Widths [100] "
                               "/FontDescriptor << /Type /FontDescriptor /FontName /ABCDEF+X /Flags 4 >> >>");
    PDFParser parser(type3Data, nullptr, PDFParser::None);
    const PDFFontPointer type3 = PDFFont::createFont(parser.getObject(), "T3", Helper::getEmptyDocument());
    QVERIFY(type3);
    QVERIFY(!PDFContentFontEmbedding::isEmbeddedFont(type3.data()));
    QVERIFY(!PDFContentFontEmbedding::isEmbeddedFont(nullptr));
}

void ContentFontEmbeddingTest::realFontReadsBack()
{
    // The glyphs of "A", " ", U+00A0, "Á" of the font of the repository (36, 3, 98, 131) in an embedded font of four
    // CIDs, read back by the library (FreeType): each code gives the outline of its glyph of the whole file read the
    // same way, and the program and /W agree (1366 -> 666.9921875, 569 -> 277.83203125)
    const QByteArray file = Families::getRepositoryFontFile();
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(file, &tables));
    const QRawFont rawFont(file, 1000.0);
    std::vector<quint16> glyphs;
    for (const char32_t codePoint : { char32_t(U'A'), char32_t(U' '), char32_t(0x00A0), char32_t(0x00C1) })
    {
        const QList<quint32> indices = rawFont.glyphIndexesForString(QString::fromUcs4(&codePoint, 1));
        QCOMPARE(indices.size(), qsizetype(1));
        glyphs.push_back(quint16(indices.front()));
    }
    QCOMPARE(glyphs, (std::vector<quint16>{ 36, 3, 98, 131 }));

    PDFContentEmbeddedFont font;
    font.face = PDFContentFontEmbedding::createFace(tables, QStringLiteral("Liberation Sans"), nullptr);
    QVERIFY(font.face);
    font.glyphs = { { U'A', 36 }, { U' ', 3 }, { char32_t(0x00A0), 98 }, { char32_t(0x00C1), 131 } };
    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(font, { 1, 2, 3, 4 }, Helper::createReferences());
    QVERIFY(objects);

    std::vector<QRectF> boxes;
    std::vector<PDFReal> advances;
    QVERIFY(Helper::showCodes(PDFContentFontEmbedding::createDirectFontObject(*objects), QByteArray::fromHex("0001000200030004"), &boxes, &advances));
    std::vector<QRectF> expectedBoxes;
    std::vector<PDFReal> expectedAdvances;
    QVERIFY(Helper::showCodes(Helper::createWholeFileFont(file), QByteArray::fromHex("0024000300620083"), &expectedBoxes, &expectedAdvances));
    QCOMPARE(boxes.size(), size_t(4));
    QCOMPARE(expectedBoxes.size(), size_t(4));
    for (size_t i = 0; i < 4; ++i)
    {
        QVERIFY2(Helper::isNear(boxes[i], expectedBoxes[i], 0.01), Helper::describe(boxes[i]) + " " + Helper::describe(expectedBoxes[i]));
    }
    QVERIFY(!boxes[0].isNull() && !boxes[3].isNull());

    const PDFFontPointer readFont = Helper::readFont(*objects);
    const PDFType0Font* type0Font = dynamic_cast<const PDFType0Font*>(readFont.data());
    QVERIFY(type0Font);
    const PDFReal widths[] = { 666.9921875, 277.83203125, 277.83203125, 666.9921875 };
    for (size_t i = 0; i < 4; ++i)
    {
        QCOMPARE(type0Font->getGlyphAdvance(CID(i + 1)), widths[i]);
        QVERIFY2(std::abs(advances[i] - widths[i] * 0.1) < 0.01, QByteArray::number(advances[i]).constData());
    }

    // /DW: the advance of the glyph 0 (.notdef, "hmtx" 1536 of 2048 units = 750, read from the file by hand) - the
    // width of the CID 0 and of a CID the font has not; it is no width of a CID of /W
    QCOMPARE(Helper::entry(objects->descendant, "DW"), PDFObject::createInteger(750));
    QCOMPARE(type0Font->getDefaultGlyphAdvance(), 750.0);
    QVERIFY(!type0Font->hasExplicitGlyphAdvance(0));
    QVERIFY(!type0Font->hasExplicitGlyphAdvance(5));
}

// ---- contract 3 ----

void ContentFontEmbeddingTest::encodeGivesEmbeddedGlyphs()
{
    Fixture fixture;
    PDFContentEditSession* session = fixture.session();
    const PDFInteger before = session->getNextNewObjectNumber();
    const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(session, U"AB", Helper::getRequest());
    QCOMPARE(glyphs.size(), size_t(2));
    for (const PDFContentFallbackGlyph& glyph : glyphs)
    {
        QVERIFY(glyph.isEncoded && glyph.isEmbedded);
        QCOMPARE(glyph.width, 0.6669921875);
        QCOMPARE(glyph.font, glyphs.front().font);
        QVERIFY(glyph.fontPointer && glyph.fontPointer->getFontType() == FontType::Type0);
    }
    QCOMPARE(glyphs[0].code, QByteArray::fromHex("0001"));
    QCOMPARE(glyphs[1].code, QByteArray::fromHex("0002"));
    QVERIFY(fixture.provider()->isFallbackFont(glyphs[0].font));
    QVERIFY(fixture.provider()->isEmbeddedFont(glyphs[0].font));
    QCOMPARE(session->getNextNewObjectNumber() - before, PDFInteger(6));
    QCOMPARE(glyphs[0].font.objectNumber, before + 5);
    QCOMPARE(Helper::entry(session->getNewObject(glyphs[0].font), "Subtype"), PDFObject::createName("Type0"));
}

void ContentFontEmbeddingTest::codeIsStable()
{
    Fixture fixture;
    PDFContentEditSession* session = fixture.session();
    const std::vector<PDFContentFallbackGlyph> first = fixture.provider()->encode(session, U"B", Helper::getRequest());
    QCOMPARE(first[0].code, QByteArray::fromHex("0001"));

    const std::vector<PDFContentFallbackGlyph> second = fixture.provider()->encode(session, U"AB", Helper::getRequest());
    QCOMPARE(second[0].code, QByteArray::fromHex("0002"));
    QCOMPARE(second[1].code, QByteArray::fromHex("0001"));
    QVERIFY(second[0].font != first[0].font);
    QCOMPARE(second[0].font, second[1].font);

    // The old version still decodes 0001 as B and has no A
    QCOMPARE(first[0].fontPointer->encodeCharacter(U'B'), QByteArray::fromHex("0001"));
    QVERIFY(first[0].fontPointer->encodeCharacter(U'A').isEmpty());
    QCOMPARE(second[0].fontPointer->encodeCharacter(U'B'), QByteArray::fromHex("0001"));
}

void ContentFontEmbeddingTest::oneVersionPerCall()
{
    Fixture fixture;
    PDFContentEditSession* session = fixture.session();
    const PDFInteger before = session->getNextNewObjectNumber();
    const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(session, U"ABCA", Helper::getRequest());
    QCOMPARE(session->getNextNewObjectNumber() - before, PDFInteger(6));
    QCOMPARE(glyphs[0].code, QByteArray::fromHex("0001"));
    QCOMPARE(glyphs[1].code, QByteArray::fromHex("0002"));
    QCOMPARE(glyphs[2].code, QByteArray::fromHex("0003"));
    QCOMPARE(glyphs[3].code, QByteArray::fromHex("0001"));
    QCOMPARE(fixture.provider()->getEmbeddedFonts(session).at(glyphs[0].font)->glyphCount, size_t(3));
}

void ContentFontEmbeddingTest::noVersionForKnownCharacters()
{
    Fixture fixture;
    PDFContentEditSession* session = fixture.session();
    const std::vector<PDFContentFallbackGlyph> first = fixture.provider()->encode(session, U"AB", Helper::getRequest());
    const PDFInteger before = session->getNextNewObjectNumber();
    const std::vector<PDFContentFallbackGlyph> second = fixture.provider()->encode(session, U"BA", Helper::getRequest());
    QCOMPARE(session->getNextNewObjectNumber(), before);
    QCOMPARE(second[0].font, first[0].font);
    QCOMPARE(second[0].code, QByteArray::fromHex("0002"));
    QCOMPARE(second[1].code, QByteArray::fromHex("0001"));
}

void ContentFontEmbeddingTest::fontFullAfter256()
{
    // 257 different characters the font has: the CIDs 1 ... 256 of one font, the 257th the CID 1 of a second font
    // of the same face
    const std::u32string codePoints = Helper::getCodePointsWithGlyphs(257);
    QCOMPARE(codePoints.size(), size_t(257));

    Fixture fixture;
    const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), codePoints, Helper::getRequest());
    QCOMPARE(glyphs.size(), size_t(257));
    for (const PDFContentFallbackGlyph& glyph : glyphs)
    {
        QVERIFY(glyph.isEncoded && glyph.isEmbedded);
    }
    QCOMPARE(glyphs[0].code, QByteArray::fromHex("0001"));
    QCOMPARE(glyphs[254].code, QByteArray::fromHex("00FF"));
    QCOMPARE(glyphs[255].code, QByteArray::fromHex("0100"));
    QCOMPARE(glyphs[255].font, glyphs[0].font);
    QCOMPARE(glyphs[256].code, QByteArray::fromHex("0001"));
    QVERIFY(glyphs[256].font != glyphs[0].font);

    const QByteArray firstName = Helper::entry(fixture.session()->getNewObject(glyphs[0].font), "BaseFont").getString();
    const QByteArray secondName = Helper::entry(fixture.session()->getNewObject(glyphs[256].font), "BaseFont").getString();
    QCOMPARE(firstName.mid(6), QByteArray("+PDF4QTTestSans-Regular"));
    QCOMPARE(secondName.mid(6), firstName.mid(6));
    QVERIFY(secondName != firstName);

    // A new text of the same characters: the items have the whole codes (0x0100, not 0x00) - the model of typing
    Fixture texts;
    QVERIFY(texts.addText(QString::fromStdU32String(codePoints), Helper::getRequest()));
    const PDFContentTextModel model = texts.model();
    QCOMPARE(model.getGlyphCount(), size_t(257));
    QCOMPARE(model.getItems()[255].code, 0x0100u);
    QCOMPARE(model.getItems()[255].cid, CID(0x0100));
    QCOMPARE(model.getItems()[255].codeBytes, QByteArray::fromHex("0100"));
    QCOMPARE(model.getItems()[256].code, 0x0001u);
    QVERIFY(texts.fontOf(256) != texts.fontOf(255));
}

void ContentFontEmbeddingTest::synthesizedStyleStaysType3()
{
    // A bold and an italic request of the family (the system synthesizes the style): Type 3, the code 33
    Fixture fixture;
    for (const PDFContentFontRequest& request : { Helper::getRequest(true, false), Helper::getRequest(false, true) })
    {
        const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), U"A", request);
        QVERIFY(glyphs[0].isEncoded);
        QVERIFY(!glyphs[0].isEmbedded);
        QCOMPARE(glyphs[0].fontPointer->getFontType(), FontType::Type3);
        QCOMPARE(glyphs[0].code, QByteArray("!"));
        QVERIFY(!fixture.provider()->isEmbeddable(request));
    }

    // The regular request of the same family IS embedded: the rule, not a refused face, keeps the styles Type 3
    QVERIFY(fixture.provider()->isEmbeddable(Helper::getRequest()));
    const std::vector<PDFContentFallbackGlyph> regular = fixture.provider()->encode(fixture.session(), U"A", Helper::getRequest());
    QVERIFY(regular[0].isEmbedded);
}

void ContentFontEmbeddingTest::regularRequestIsEmbeddable()
{
    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    QVERIFY(provider->isEmbeddable(Helper::getRequest()));
    QVERIFY(provider->isEmbeddable(Helper::getRequest()));

    // The same face with fsType 0x0002 (no embedding) and 0x0100 (no subsetting): not embeddable, and no glyph of a text
    // in them comes from their face
    for (const QString& family : { Families::getRestrictedFamily(), Families::getNoSubsettingFamily() })
    {
        const PDFContentFontRequest request{ family, false, false, PDFFontPointer() };
        QVERIFY(!provider->isEmbeddable(request));
        const std::vector<PDFContentFallbackGlyph> glyphs = provider->encode(fixture.session(), U"A", request);
        if (glyphs[0].isEmbedded)
        {
            const auto fonts = provider->getEmbeddedFonts(fixture.session());
            QVERIFY(fonts.count(glyphs[0].font));
            QVERIFY(fonts.at(glyphs[0].font)->font->face->familyName != family);
        }
    }
}

void ContentFontEmbeddingTest::variableFontStaysType3()
{
    // The face has the glyph, so no other font is asked: "A" in a Type 3 font, the code 33
    Fixture fixture;
    const PDFContentFontRequest request{ Families::getVariableFamily(), false, false, PDFFontPointer() };
    QVERIFY(!fixture.provider()->isEmbeddable(request));
    const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), U"A", request);
    QVERIFY(glyphs[0].isEncoded && !glyphs[0].isEmbedded);
    QCOMPARE(glyphs[0].code, QByteArray("!"));
    QCOMPARE(glyphs[0].fontPointer->getFontType(), FontType::Type3);
}

void ContentFontEmbeddingTest::faceSharedByRequests()
{
    // The family, and a request similarToFont of a font written by it (its descriptor names the family): one face
    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    const std::vector<PDFContentFallbackGlyph> first = provider->encode(fixture.session(), U"A", Helper::getRequest());
    PDFContentFontRequest similar;
    similar.similarToFont = first[0].fontPointer;
    const std::vector<PDFContentFallbackGlyph> second = provider->encode(fixture.session(), U"B", similar);
    QVERIFY(first[0].isEmbedded && second[0].isEmbedded);
    QVERIFY(first[0].font != second[0].font);

    const auto fonts = provider->getEmbeddedFonts(fixture.session());
    QCOMPARE(fonts.size(), size_t(2));
    QVERIFY(fonts.at(first[0].font)->font != fonts.at(second[0].font)->font);
    QCOMPARE(fonts.at(first[0].font)->font->face, fonts.at(second[0].font)->font->face);
}

void ContentFontEmbeddingTest::cascadeGlyphInItsOwnFont()
{
    // A request of a family made of LiberationMono-Regular.ttf of the resources ("PDF4QT Test Mono"), which lacks
    // U+2641 (EARTH); LiberationSans-Regular.ttf has it (both "cmap" tables read by hand, checked below). The cascade
    // of the provider ends with the family "Liberation Sans", which the row registers from the resources (a font of
    // the machine of that name is the same font). So the second source of the request has the character without a
    // font of the machine: it is written in a font object of its own source, never in the font of the family.
    const QString mono = QStringLiteral("PDF4QT Test Mono");
    QVERIFY(Families::registerFile(mono, QFontDatabase::families().contains(mono) ? QByteArray() : Helper::createFamilyFileOf(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationMono-Regular.ttf"), mono)));
    QVERIFY(Families::registerFile(QStringLiteral("Liberation Sans"), QFontDatabase::families().contains(QStringLiteral("Liberation Sans")) ? QByteArray() : Families::getRepositoryFontFile()));
    const char32_t earth = 0x2641;
    const QString earthText = QString::fromUcs4(&earth, 1);
    QCOMPARE(Families::getRawFont(mono, false, false).glyphIndexesForString(earthText).value(0), quint32(0));
    QVERIFY(Families::getRawFont(QStringLiteral("Liberation Sans"), false, false).glyphIndexesForString(earthText).value(0) != 0);

    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    const std::vector<PDFContentFallbackGlyph> glyphs = provider->encode(fixture.session(), std::u32string(U"A") + earth, Helper::getRequestOf(mono));
    QVERIFY(glyphs[0].isEncoded && glyphs[0].isEmbedded);
    QVERIFY(glyphs[1].isEncoded);
    QVERIFY(glyphs[1].font != glyphs[0].font);
    QVERIFY(glyphs[0].fontPointer->encodeCharacter(earth).isEmpty());
    QVERIFY(glyphs[1].fontPointer->encodeCharacter(U'A').isEmpty());
    if (glyphs[1].isEmbedded)
    {
        // An embedded font of another face than the font of the family
        const auto fonts = provider->getEmbeddedFonts(fixture.session());
        QVERIFY(fonts.at(glyphs[1].font)->font->face != fonts.at(glyphs[0].font)->font->face);
    }
}

void ContentFontEmbeddingTest::glyphPathOfEmbeddedFont()
{
    // The outline of "A" (the glyph 36) in the glyph space of 1000 units per em: the box of the glyph in "glyf"
    // scaled by 1000 / 2048
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(Families::getRepositoryFontFile(), &tables));
    const qsizetype offset = qsizetype(Fonts::readU32(tables["loca"], 4 * 36));
    const QRectF expected(QPointF(Fonts::readI16(tables["glyf"], offset + 2) * 1000.0 / 2048.0, Fonts::readI16(tables["glyf"], offset + 4) * 1000.0 / 2048.0),
                          QPointF(Fonts::readI16(tables["glyf"], offset + 6) * 1000.0 / 2048.0, Fonts::readI16(tables["glyf"], offset + 8) * 1000.0 / 2048.0));

    Fixture fixture;
    const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), U"AB", Helper::getRequest());
    const std::optional<PDFContentPath> path = fixture.provider()->getGlyphPath(glyphs[0].font, 1);
    QVERIFY(path && !path->isEmpty());
    QCOMPARE(path->getSegments().back().type, PDFContentPath::SegmentType::Close);
    QVERIFY2(Helper::isNear(Helper::getBox(path), expected, 1.0), Helper::describe(Helper::getBox(path)) + " " + Helper::describe(expected));
    QVERIFY(!fixture.provider()->getGlyphPath(glyphs[0].font, 0));
    QVERIFY(!fixture.provider()->getGlyphPath(glyphs[0].font, 3));
}

void ContentFontEmbeddingTest::refusedCommandDropsVersion()
{
    // A command, which typed "A" and was refused: the session dropped the six objects; the next encode of "A" makes a
    // new version (the objects of the session are new, the numbers may be the same) with the SAME CID
    Fixture fixture;
    PDFContentEditSession* session = fixture.session();
    auto command = std::make_shared<ContentFontEmbeddingRefusedCommand>(U"A", Helper::getRequest());
    QVERIFY(!fixture.execute(command));
    QCOMPARE(command->getGlyphs().size(), size_t(1));
    const PDFContentFallbackGlyph refused = command->getGlyphs().front();
    QVERIFY(refused.isEmbedded);
    QVERIFY(session->getNewObject(refused.font).isNull());
    QVERIFY(fixture.provider()->getEmbeddedFonts(session).empty());

    const std::vector<PDFContentFallbackGlyph> again = fixture.provider()->encode(session, U"A", Helper::getRequest());
    QVERIFY(again[0].isEmbedded);
    QCOMPARE(again[0].code, QByteArray::fromHex("0001"));
    QVERIFY(!session->getNewObject(again[0].font).isNull());
    QCOMPARE(fixture.provider()->getEmbeddedFonts(session).size(), size_t(1));
    QVERIFY(fixture.provider()->getEmbeddedFonts(session).count(again[0].font));
}

void ContentFontEmbeddingTest::undoRedoKeepsFonts()
{
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    QVERIFY(fixture.type(0, 1, QStringLiteral("B")));
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.session()->redo().has_value());
    QVERIFY(fixture.session()->redo().has_value());

    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), QStringLiteral("AB"));
    QCOMPARE(model.getItems()[0].run, model.getItems()[1].run);
    const PDFObjectReference font = fixture.fontOf(0);
    QCOMPARE(fixture.provider()->getLatestFont(fixture.session(), font), font);

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(Helper::describe(fonts[0].widths), QByteArray("[ 1 [ 666.9921875 666.9921875 ] ]"));
}

void ContentFontEmbeddingTest::undoThenTypeAnotherCharacter()
{
    // "A", "B", undo, "C": C has the CID 3 (B keeps 2), the written font has A and C only
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    QVERIFY(fixture.type(0, 1, QStringLiteral("B")));
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.type(0, 1, QStringLiteral("C")));

    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), QStringLiteral("AC"));
    QCOMPARE(model.getItems()[1].codeBytes, QByteArray::fromHex("0003"));

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(Helper::describe(fonts[0].widths), QByteArray("[ 1 [ 666.9921875 ] 3 [ 722.16796875 ] ]"));
    QCOMPARE(Helper::getGlyphCount(fonts[0].program), 3);

    // A new text "D" and its undo, then a new text "D" again: the version of the undone step is pending (the push of
    // the second text drops it), so the second text gets a new version with the same CID 4, which the session keeps
    QVERIFY(fixture.addText(QStringLiteral("D"), Helper::getRequest(), QPointF(20, 80)));
    const PDFObjectReference undone = fixture.fontOf(0, 1);
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.addText(QStringLiteral("D"), Helper::getRequest(), QPointF(20, 120)));
    const PDFObjectReference font = fixture.fontOf(0, 1);
    QVERIFY(!fixture.session()->getNewObject(font).isNull());
    QCOMPARE(fixture.model(1).getItems()[0].codeBytes, QByteArray::fromHex("0004"));
    QVERIFY(fixture.session()->getNewObject(undone).isNull() || font != undone);
    const PDFDocumentPointer again = fixture.writePagePreview(nullptr);
    QVERIFY(again);
    Fixture reread(*again);
    QCOMPARE(reread.model(0).getText(), QStringLiteral("AC"));
    QCOMPARE(reread.model(1).getText(), QStringLiteral("D"));
}

void ContentFontEmbeddingTest::latestFontOfVersions()
{
    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    const std::vector<PDFContentFallbackGlyph> first = provider->encode(fixture.session(), U"A", Helper::getRequest());
    const std::vector<PDFContentFallbackGlyph> second = provider->encode(fixture.session(), U"B", Helper::getRequest());
    QVERIFY(first[0].font != second[0].font);
    QCOMPARE(provider->getLatestFont(fixture.session(), first[0].font), second[0].font);
    QVERIFY(provider->getVersionMap(fixture.session()).empty());

    const auto fonts = provider->getEmbeddedFonts(fixture.session());
    QCOMPARE(fonts.size(), size_t(2));
    QCOMPARE(fonts.at(first[0].font)->font, fonts.at(second[0].font)->font);
    QCOMPARE(fonts.at(first[0].font)->glyphCount, size_t(1));
    QCOMPARE(fonts.at(second[0].font)->glyphCount, size_t(2));
    QCOMPARE(fonts.at(second[0].font)->references.font, second[0].font);
    QCOMPARE(fonts.at(second[0].font)->references.descendant.objectNumber, second[0].font.objectNumber - 1);
}

void ContentFontEmbeddingTest::requestOfEmbeddedFont()
{
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    const std::optional<PDFContentFontRequest> request = fixture.provider()->getRequest(fixture.fontOf(0));
    QVERIFY(request);
    QCOMPARE(request->getKey(), Helper::getRequest().getKey());

    // The card names the font by the /FontFamily of its descriptor
    QCOMPARE(fixture.model().getRangeState(0, 1).fontName.value_or(QString()), Families::getEmbeddableFamily());

    // Typing behind a glyph of the font extends the font (one font: every version has one font pointer)
    QVERIFY(fixture.type(0, 1, QStringLiteral("Z")));
    const auto fonts = fixture.provider()->getEmbeddedFonts(fixture.session());
    QVERIFY(!fonts.empty());
    for (const auto& item : fonts)
    {
        QCOMPARE(item.second->font, fonts.begin()->second->font);
    }
    QCOMPARE(fixture.fontOf(1), fixture.fontOf(0));
}

void ContentFontEmbeddingTest::typingIntoNewTextIsStep1()
{
    // A character the newest version has: step 1 (Font); a character it lacks: Fallback (as for a Type 3 new text)
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("AB"), Helper::getRequest()));
    QCOMPARE(PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 2, QStringLiteral("A")), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::Font }));
    QCOMPARE(PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 2, QStringLiteral("Z")), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::Fallback }));
}

void ContentFontEmbeddingTest::displayDrawsEmbeddedGlyph()
{
    // "A" at (20, 30) in 10 pt: the outline of getGlyphPath through 0.001 x 10, moved to (20, 30)
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    const std::optional<PDFContentPath> path = fixture.provider()->getGlyphPath(fixture.fontOf(0), 1);
    QVERIFY(path);
    const QRectF glyphBox = path->getBoundingBox();
    const QRectF expected(20.0 + 0.01 * glyphBox.left(), 30.0 + 0.01 * glyphBox.top(), 0.01 * glyphBox.width(), 0.01 * glyphBox.height());

    PDFContentDisplayContext context;
    context.document = fixture.document();
    context.fontProvider = fixture.provider();
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*fixture.container(), fixture.text().node, context);
    QVERIFY(text);
    QCOMPARE(text->glyphs.size(), size_t(1));
    const PDFContentDisplayGlyph& glyph = text->glyphs[0];
    QVERIFY(glyph.outline && !glyph.outline->isEmpty());
    const QRectF box = glyph.matrix.mapRect(glyph.outline->getBoundingRect());
    QVERIFY2(Helper::isNear(box, expected, 1e-6), Helper::describe(box) + " " + Helper::describe(expected));
    QVERIFY(!text->runs[0].isType3);
    QVERIFY(!text->runs[0].isInvisible);

    // The rendering mode 3 hides the run, 7 makes it clip
    for (const TextRenderingMode mode : { TextRenderingMode::Invisible, TextRenderingMode::Clip })
    {
        PDFContentTextProperties properties;
        properties.renderingMode = mode;
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 1, properties), &errorText), qPrintable(errorText));
        const PDFContentDisplayTextPointer changed = PDFContentDisplay::getText(*fixture.container(), fixture.text().node, context);
        QVERIFY(changed && !changed->runs.empty());
        QCOMPARE(changed->runs[0].isInvisible, mode == TextRenderingMode::Invisible);
        QCOMPARE(changed->runs[0].isClipping, mode == TextRenderingMode::Clip);
    }
}

void ContentFontEmbeddingTest::convertToPathsOfEmbeddedText()
{
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    const std::optional<PDFContentPath> path = fixture.provider()->getGlyphPath(fixture.fontOf(0), 1);
    QVERIFY(path);
    const QRectF glyphBox = path->getBoundingBox();
    const QRectF expected(20.0 + 0.01 * glyphBox.left(), 30.0 + 0.01 * glyphBox.top(), 0.01 * glyphBox.width(), 0.01 * glyphBox.height());

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentTextCommands::createConvertTextToPaths({ fixture.text() }), &errorText), qPrintable(errorText));
    // The paths of the glyph (the page has the square [0 0 10 10] of createAppenderDocument in front of them)
    const std::vector<PDFContentNodePointer> paths = ContentTestDocuments::findNodes(*fixture.container(), PDFContentNodeKind::Path);
    QVERIFY(paths.size() >= 2);
    QCOMPARE(paths.front()->getData().path.getBoundingBox(), QRectF(0, 0, 10, 10));
    QRectF box;
    for (size_t i = 1; i < paths.size(); ++i)
    {
        const QRectF pathBox = paths[i]->getData().path.getBoundingBox();
        box = box.isNull() ? pathBox : box.united(pathBox);
    }
    QVERIFY2(Helper::isNear(box, expected, 1e-6), Helper::describe(box) + " " + Helper::describe(expected));
}

void ContentFontEmbeddingTest::renderingModeOfNewText()
{
    // Accepted on a new text of the family; refused for the bold request (Type 3)
    PDFContentTextProperties properties;
    properties.renderingMode = TextRenderingMode::Stroke;
    QString errorText;

    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 1, properties), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model().getRuns()[fixture.model().getItems()[0].run].textState.renderingMode, TextRenderingMode::Stroke);

    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest(true, false), QPointF(20, 80)));
    QVERIFY(!fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(1), 0, 1, properties), &errorText));
    QCOMPARE(errorText, PDFContentTextCommands::tr("The rendering mode has no effect on a text in a Type 3 font."));
}

void ContentFontEmbeddingTest::versionOfAnotherFont_data()
{
    // The font F1 of the first text and the font F2 of the second one: 0 an embedded font (the family PDF4QT Test Sans
    // for F1, a second registered family for F2), 1 a Type 3 font (the variable family). The characters are chosen so
    // that the font object of the version F2 gets is the number of the version of F1 the refused command made, and both
    // have one glyph count: an embedded version is six objects, the font object last; a Type 3 version of k new glyphs
    // is k glyph procedures, /ToUnicode, the font object.
    QTest::addColumn<int>("firstKind");
    QTest::addColumn<int>("secondKind");
    QTest::addColumn<QString>("refused");
    QTest::addColumn<QString>("second");
    // F1 "Hi" + "e": three glyphs, the version of "e" at n ... n + 5; F2 "Wor": six objects, three glyphs
    QTest::newRow("embedded-embedded") << 0 << 0 << QStringLiteral("e") << QStringLiteral("Wor");
    // F1 Type 3 "Hi" + "abcd": four procedures n ... n + 3, /ToUnicode n + 4, the font n + 5, six glyphs; F2 "Wordly"
    QTest::newRow("type3-embedded") << 1 << 0 << QStringLiteral("abcd") << QStringLiteral("Wordly");
    // F1 "Hi" + "ab": four glyphs, the font n + 5; F2 Type 3 "Word": four procedures, /ToUnicode, the font n + 5
    QTest::newRow("embedded-type3") << 0 << 1 << QStringLiteral("ab") << QStringLiteral("Word");
}

void ContentFontEmbeddingTest::versionOfAnotherFont()
{
    // R71-1: a refused command drops the version it made of F1 and the session gives its numbers again; the next call
    // of the provider makes a version of F2 at the same reference. The provider must never take it for a version of
    // F1: a text in F1 typed again names a version of F1, its codes draw the glyphs of F1, the file reads back as typed.
    QFETCH(int, firstKind);
    QFETCH(int, secondKind);
    QFETCH(QString, refused);
    QFETCH(QString, second);

    const QString secondFamily = QStringLiteral("PDF4QT Test Second");
    QVERIFY(Families::registerFamily(secondFamily, -1));
    const PDFContentFontRequest first = firstKind == 0 ? Helper::getRequest() : Helper::getRequestOf(Families::getVariableFamily());
    const PDFContentFontRequest other = secondKind == 0 ? Helper::getRequestOf(secondFamily) : Helper::getRequestOf(Families::getVariableFamily());

    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();

    // 1) "Hi" in F1
    QVERIFY(fixture.addText(QStringLiteral("Hi"), first));
    const PDFObjectReference firstVersion = fixture.fontOf(0, 0);
    QCOMPARE(provider->isEmbeddedFont(firstVersion), firstKind == 0);
    const unsigned int codeOfH = fixture.model(0).getItems()[0].code;
    const QRectF boxOfH = Helper::getGlyphBox(provider, firstVersion, codeOfH);
    QVERIFY(!boxOfH.isNull());

    // 2) a command, which encodes new characters of F1, refused: its version is dropped
    auto command = std::make_shared<ContentFontEmbeddingRefusedCommand>(refused.toStdU32String(), first);
    QVERIFY(!fixture.execute(command));
    const PDFObjectReference refusedVersion = command->getGlyphs().front().font;
    QVERIFY(refusedVersion.isValid());
    QVERIFY(fixture.session()->getNewObject(refusedVersion).isNull());

    // 3) the characters of F2 encoded in one call (AddText would encode its first character alone first): the version
    // of F2 has the number of the dropped one and the glyph count of F1 (the precondition of the row)
    const std::vector<PDFContentFallbackGlyph> otherGlyphs = provider->encode(fixture.session(), second.toStdU32String(), other);
    const PDFObjectReference otherVersion = otherGlyphs.front().font;
    QVERIFY2(otherVersion == refusedVersion, qPrintable(QStringLiteral("the version of F2 %1, the dropped version of F1 %2").arg(otherVersion.objectNumber).arg(refusedVersion.objectNumber)));
    QCOMPARE(provider->isEmbeddedFont(otherVersion), secondKind == 0);
    QVERIFY(Helper::getGlyphBox(provider, otherVersion, codeOfH) != boxOfH);

    // 4) "Hi" in F1 again: a version of F1 (its request, its kind), whose codes draw the glyphs of F1
    QVERIFY(fixture.addText(QStringLiteral("Hi"), first, QPointF(20, 130)));
    const PDFObjectReference again = fixture.fontOf(0, 1);
    QVERIFY(again != otherVersion);
    QCOMPARE(provider->getRequest(again).value_or(PDFContentFontRequest()).getKey(), first.getKey());
    QCOMPARE(provider->isEmbeddedFont(again), firstKind == 0);
    QCOMPARE(fixture.model(1).getItems()[0].codeBytes, fixture.model(0).getItems()[0].codeBytes);
    QCOMPARE(fixture.model(1).getItems()[0].code, codeOfH);
    QCOMPARE(Helper::getGlyphBox(provider, again, codeOfH), boxOfH);

    // getLatestFont of the first version is a version of F1
    const PDFObjectReference latest = provider->getLatestFont(fixture.session(), firstVersion);
    QVERIFY(latest.isValid() && latest != otherVersion);
    QCOMPARE(provider->getRequest(latest).value_or(PDFContentFontRequest()).getKey(), first.getKey());

    // The written file reads back as typed, both texts in one font object
    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    Fixture reread(*written);
    QCOMPARE(reread.model(0).getText(), QStringLiteral("Hi"));
    QCOMPARE(reread.model(1).getText(), QStringLiteral("Hi"));
    QCOMPARE(reread.fontOf(0, 0), reread.fontOf(0, 1));
}

void ContentFontEmbeddingTest::faceCacheReleasesTables()
{
    // R71-2: 33 families, each a face of its own key (the "name" table differs, so does checkSumAdjustment of "head").
    // isEmbeddable of each is true and keeps no tables; a text in the 33rd is embedded then.
    QStringList families;
    for (int i = 1; i <= 33; ++i)
    {
        const QString family = QStringLiteral("PDF4QT Test Face %1").arg(i, 2, 10, QLatin1Char('0'));
        QVERIFY2(Families::registerFamily(family, -1), qPrintable(family));
        families << family;
    }

    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    for (const QString& family : families)
    {
        QVERIFY2(provider->isEmbeddable(Helper::getRequestOf(family)), qPrintable(family));
    }
    QCOMPARE(provider->getFaceWithTablesCount(), size_t(0));

    const std::vector<PDFContentFallbackGlyph> glyphs = provider->encode(fixture.session(), U"A", Helper::getRequestOf(families.back()));
    QVERIFY(glyphs[0].isEncoded && glyphs[0].isEmbedded);
    QCOMPARE(provider->getFaceWithTablesCount(), size_t(1));

    // The limit counts the faces in use by fonts of the session: 32 fonts of 32 faces, then the 33rd stays Type 3
    // and is not embeddable any more (its face would be one more)
    Fixture full;
    PDFContentFontProvider* fullProvider = full.provider();
    for (int i = 0; i < 32; ++i)
    {
        const std::vector<PDFContentFallbackGlyph> embedded = fullProvider->encode(full.session(), U"A", Helper::getRequestOf(families[i]));
        QVERIFY2(embedded[0].isEncoded && embedded[0].isEmbedded, qPrintable(families[i]));
    }
    QCOMPARE(fullProvider->getFaceWithTablesCount(), size_t(32));
    const std::vector<PDFContentFallbackGlyph> last = fullProvider->encode(full.session(), U"A", Helper::getRequestOf(families.back()));
    QVERIFY(last[0].isEncoded && !last[0].isEmbedded);
    QCOMPARE(last[0].code, QByteArray("!"));
    QVERIFY(!fullProvider->isEmbeddable(Helper::getRequestOf(families.back())));
    QCOMPARE(fullProvider->getFaceWithTablesCount(), size_t(32));
}

void ContentFontEmbeddingTest::deadVersionsErased()
{
    // R71-3 b: a version, whose objects a refused command took with it, is erased - at the refusal (R73-3: the session
    // calls forgetDroppedVersions); a version of an undone step is only pending and stays - Redo finds it
    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    QCOMPARE(provider->getVersionCount(), size_t(0));

    auto command = std::make_shared<ContentFontEmbeddingRefusedCommand>(U"A", Helper::getRequest());
    QVERIFY(!fixture.execute(command));
    const PDFObjectReference refused = command->getGlyphs().front().font;
    QCOMPARE(provider->getVersionCount(), size_t(0));

    // A text in the bold request (Type 3: a procedure, /ToUnicode, the font object - other numbers than the dropped
    // font object): its version is the only one, the dropped version stays gone
    QVERIFY(fixture.addText(QStringLiteral("B"), Helper::getRequest(true, false)));
    QCOMPARE(provider->getVersionCount(), size_t(1));
    QVERIFY(!provider->isFallbackFont(refused));

    // A text in the family, Undo, a refused command (a call of the provider), Redo: the version of the text is there
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest(), QPointF(20, 80)));
    const PDFObjectReference font = fixture.fontOf(0, 1);
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(!fixture.execute(std::make_shared<ContentFontEmbeddingRefusedCommand>(U"Z", Helper::getRequest(true, false))));
    QVERIFY(provider->isFallbackFont(font));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.fontOf(0, 1), font);
    QVERIFY(provider->isFallbackFont(font));
    QVERIFY(provider->getEmbeddedFonts(fixture.session()).count(font));
    QCOMPARE(provider->getLatestFont(fixture.session(), font), font);

    // A character the font has, whose newest version was dropped: the older version lacks it, so it gets a new
    // complete version with its old CID - never the older version (it does not have the CID)
    Fixture known;
    QVERIFY(known.addText(QStringLiteral("AB"), Helper::getRequest()));
    auto withC = std::make_shared<ContentFontEmbeddingRefusedCommand>(U"C", Helper::getRequest());
    QVERIFY(!known.execute(withC));
    QCOMPARE(withC->getGlyphs().front().code, QByteArray::fromHex("0003"));
    QVERIFY(known.addText(QStringLiteral("C"), Helper::getRequest(), QPointF(20, 80)));
    QCOMPARE(known.model(1).getText(), QStringLiteral("C"));
    QCOMPARE(known.model(1).getItems()[0].codeBytes, QByteArray::fromHex("0003"));
    QVERIFY(known.fontOf(0, 1) != known.fontOf(0, 0));
}

void ContentFontEmbeddingTest::sharedGlyphThroughProvider()
{
    // Two code points of ONE glyph through the provider: U+FB01 and U+F001 have the glyph 2270 in LiberationSerif-
    // Italic.ttf of the resources (its "cmap", read by hand); each gets its own CID, both CIDs map to one glyph of the
    // program, and the text reads back as typed. The face is italic - a regular request of a family of this face
    // alone is answered by it, nothing is synthesized.
    const QString family = QStringLiteral("PDF4QT Test Serif Italic");
    QVERIFY(Families::registerFile(family, QFontDatabase::families().contains(family) ? QByteArray() : Helper::createFamilyFileOf(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSerif-Italic.ttf"), family)));
    const QRawFont rawFont = Families::getRawFont(family, false, false);
    const char32_t pair[] = { 0xFB01, 0xF001 };
    QCOMPARE(rawFont.glyphIndexesForString(QString::fromUcs4(&pair[0], 1)), QList<quint32>({ 2270 }));
    QCOMPARE(rawFont.glyphIndexesForString(QString::fromUcs4(&pair[1], 1)), QList<quint32>({ 2270 }));

    Fixture fixture;
    const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), std::u32string(pair, 2), Helper::getRequestOf(family));
    QVERIFY(glyphs[0].isEmbedded && glyphs[1].isEmbedded);
    QCOMPARE(glyphs[0].code, QByteArray::fromHex("0001"));
    QCOMPARE(glyphs[1].code, QByteArray::fromHex("0002"));
    QCOMPARE(glyphs[0].font, glyphs[1].font);

    QVERIFY(fixture.addText(QString::fromUcs4(pair, 2), Helper::getRequestOf(family)));
    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    // The glyph 0 and the glyph 2270 (a simple glyph or a composite: at least two glyphs); the CIDs 1 and 2 share
    // the subset index of 2270
    QCOMPARE(fonts[0].cidToGidMap.size(), qsizetype(6));
    QCOMPARE(fonts[0].cidToGidMap.mid(2, 2), fonts[0].cidToGidMap.mid(4, 2));
    QVERIFY(fonts[0].cidToGidMap.mid(2, 2) != QByteArray::fromHex("0000"));
    QVERIFY(fonts[0].toUnicode.contains("<0001> <FB01>\n"));
    QVERIFY(fonts[0].toUnicode.contains("<0002> <F001>\n"));
    QCOMPARE(Fixture(*written).model().getText(), QString::fromUcs4(pair, 2));
}

void ContentFontEmbeddingTest::documentFontIsNoFontOfSession()
{
    // R71-8: PDFContentTextModel::encodeInRun asks isEmbeddedFont (a SHA-256 of the program) only for a run of a font of
    // the session (isFallback) without a realized font. The font F of contract 2 as the font of a page of the DOCUMENT,
    // in two variants: (a) its /FontName with the tag of another writer - the run has its realized font, it is no
    // fallback run, and "A" (its CID 1) is written in it (step 1, as before the stage); (b) a program the library cannot
    // read under a name with the tag of that program, as this editor names its fonts - the show has no glyph, the run
    // has no realized font: "A" is not written in it (as before the stage), although its /W has the CID 1.
    const PDFContentEmbeddedFont fontF = Helper::createFontF();
    for (const bool isDamaged : { false, true })
    {
        const PDFDocument document = ContentTestDocuments::createDocument("BT /F 10 Tf 20 30 Td <0001> Tj ET", [&fontF, isDamaged](PDFDocumentBuilder* builder)
        {
            PDFContentEmbeddedFontReferences references;
            for (PDFObjectReference* reference : { &references.fontFile, &references.cidToGidMap, &references.toUnicode, &references.descriptor, &references.descendant, &references.font })
            {
                *reference = builder->addObject(PDFObject::createNull());
            }

            std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(fontF, { 1, 2, 3, 4 }, references);
            if (objects)
            {
                PDFDictionaryBuilder descriptor(*objects->descriptor.getDictionary());
                if (isDamaged)
                {
                    const QByteArray program("not a font program");
                    PDFDictionaryBuilder stream;
                    stream.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(program.size()));
                    stream.setEntry(PDFInplaceOrMemoryString("Length1"), PDFObject::createInteger(program.size()));
                    objects->fontFile = PDFObject::createStream(PDFStream(std::move(stream), QByteArray(program)));
                    descriptor.setEntry(PDFInplaceOrMemoryString("FontName"), PDFObject::createName(PDFContentFontEmbedding::getSubsetTag(program) + "+TestSans-Bold"));
                }
                else
                {
                    descriptor.setEntry(PDFInplaceOrMemoryString("FontName"), PDFObject::createName("ABCDEF+TestSans-Bold"));
                }
                objects->descriptor = PDFObject::createDictionary(std::move(descriptor));
                builder->setObject(references.fontFile, objects->fontFile);
                builder->setObject(references.cidToGidMap, objects->cidToGidMap);
                builder->setObject(references.toUnicode, objects->toUnicode);
                builder->setObject(references.descriptor, objects->descriptor);
                builder->setObject(references.descendant, objects->descendant);
                builder->setObject(references.font, objects->font);
            }

            PDFDictionaryBuilder fonts;
            fonts.setEntry(PDFInplaceOrMemoryString("F"), PDFObject::createReference(references.font));
            PDFDictionaryBuilder resources;
            resources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fonts)));
            return resources;
        });

        Fixture fixture(document);
        const PDFContentTextModel model = fixture.model();
        if (isDamaged)
        {
            QCOMPARE(model.getItemCount(), size_t(0));
            QCOMPARE(model.getRuns().size(), size_t(1));
            const PDFContentTextRun& run = model.getRuns().front();
            QVERIFY(!run.isFallback);
            QVERIFY(!run.textState.realizedFont);
            QVERIFY(PDFContentFontEmbedding::isEmbeddedFont(run.textState.font.data()));
            QVERIFY(model.encodeInRun(0, U'A').isEmpty());
            const std::vector<PDFContentTextEncoding> encodings = PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 0, QStringLiteral("A"));
            QCOMPARE(encodings.size(), size_t(1));
            QVERIFY(encodings[0] != PDFContentTextEncoding::Font);
            continue;
        }

        QCOMPARE(model.getText(), QStringLiteral("A"));
        const PDFContentTextRun& run = model.getRuns()[model.getItems()[0].run];
        QVERIFY(!run.isFallback);
        QVERIFY(!PDFContentFontEmbedding::isEmbeddedFont(run.textState.font.data()));
        QVERIFY(run.textState.realizedFont);
        QCOMPARE(model.encodeInRun(0, U'A'), QByteArray::fromHex("0001"));
        const std::vector<PDFContentTextEncoding> encodings = PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 1, QStringLiteral("A"));
        QCOMPARE(encodings, (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::Font }));
    }
}

void ContentFontEmbeddingTest::shapeDifference()
{
    // R72-5: isShapeDifferent by numbers worked out by hand - the glyph "H" of a face of 2048 units (the advance 1479,
    // the box 168 0 1312 1409), a raw font of 1000 pixels: 722.16796875, the box 82.03125 0 640.625 687.98828125 (the
    // y axis of the raw font down: the top -687.98828125); the tolerance 5 thousandths of the em
    PDFTrueTypeGlyphMetrics metrics;
    metrics.advance = 1479;
    metrics.xMin = 168;
    metrics.yMin = 0;
    metrics.xMax = 1312;
    metrics.yMax = 1409;
    metrics.hasOutline = true;
    const QRectF box(QPointF(82.03125, -687.98828125), QPointF(640.625, 0.0));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box));

    // An emboldened glyph: the advance 20 more; the right side 20 more
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 742.16796875, box));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, 0.0, 20.0, 0.0)));
    // Each other side 20 off; the top higher by 20 is the y of the raw font 20 lower
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(-20.0, 0.0, 0.0, 0.0)));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, -20.0, 0.0, 0.0)));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, 0.0, 0.0, 20.0)));

    // Within the tolerance (4.9 and exactly 5 of 1000) - the same shape; 5.1 - another one
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875 + 4.9, box.adjusted(-4.9, -4.9, 4.9, 4.9)));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 727.16796875, box.adjusted(0.0, 0.0, 5.0, 0.0)));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875 + 5.1, box));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, 0.0, 5.1, 0.0)));

    // R73-2, the box is one-sided: a side INSIDE of the header box by any amount is the same shape (the tight box of a
    // curve lies inside the box of its points: 20, 300 and the whole half of the glyph in); OUTSIDE by 5.1 is another
    // shape, each side (left, top, right, bottom); the advance stays two-sided (20 less, 5.1 less: another shape)
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(20.0, 20.0, -20.0, -20.0)));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, 300.0, 0.0, 0.0)));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(279.296875, 0.0, 0.0, 0.0)));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, 0.0, -279.296875, -343.994140625)));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(-5.1, 0.0, 0.0, 0.0)));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, -5.1, 0.0, 0.0)));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(0.0, 0.0, 0.0, 5.1)));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875, box.adjusted(-4.9, 0.0, 0.0, 4.9)));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 702.16796875, box));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875 - 5.1, box));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 1000.0, 722.16796875 - 4.9, box));

    // Another pixel size: 500 pixels give the half of every number - the same shape; 20 of 1000 are 10 pixels there
    const QRectF half(QPointF(41.015625, -343.994140625), QPointF(320.3125, 0.0));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 500.0, 361.083984375, half));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 500.0, 361.083984375, half.adjusted(0.0, 0.0, 10.0, 0.0)));

    // No answer without units per em or a pixel size; a glyph without an outline is the same shape only without one
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 0, 1000.0, 0.0, QRectF()));
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, 0.0, 0.0, QRectF()));
    PDFTrueTypeGlyphMetrics space;
    space.advance = 569;
    QVERIFY(!PDFContentFontEmbedding::isShapeDifferent(space, 2048, 1000.0, 277.83203125, QRectF()));
    QVERIFY(PDFContentFontEmbedding::isShapeDifferent(space, 2048, 1000.0, 277.83203125, QRectF(0.0, -100.0, 50.0, 100.0)));
}

void ContentFontEmbeddingTest::repositoryFontsAreEmbeddable()
{
    // R72-5: the regular request of every font of the repository (each the only face of a family the row registers)
    // is embeddable on the platform of the test - the geometry rule finds the shapes the system draws equal to the
    // faces (measured on the offscreen and the windows platform: the advance of "H" within 0.4, its box within 0.01
    // thousandths of the em)
    struct Item
    {
        QString file;
        QString family;
    };
    const QString fluentFonts = QFINDTESTDATA("../Pdf4QtLibFluent/resources/fonts/Inter-Regular.ttf").section(QLatin1Char('/'), 0, -2);
    QVERIFY2(!fluentFonts.isEmpty(), "the fonts of Pdf4QtLibFluent/resources/fonts are not found");
    const std::vector<Item> items = { { QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"), QStringLiteral("PDF4QT Test Repository Liberation") },
                                      { fluentFonts + QStringLiteral("/Inter-Regular.ttf"), QStringLiteral("PDF4QT Test Repository Inter Regular") },
                                      { fluentFonts + QStringLiteral("/Inter-Medium.ttf"), QStringLiteral("PDF4QT Test Repository Inter Medium") },
                                      { fluentFonts + QStringLiteral("/Inter-SemiBold.ttf"), QStringLiteral("PDF4QT Test Repository Inter SemiBold") },
                                      { fluentFonts + QStringLiteral("/Inter-Bold.ttf"), QStringLiteral("PDF4QT Test Repository Inter Bold") },
                                      { fluentFonts + QStringLiteral("/JetBrainsMono-Regular.ttf"), QStringLiteral("PDF4QT Test Repository JetBrains Mono") } };
    for (const Item& item : items)
    {
        QVERIFY2(Families::registerFile(item.family, QFontDatabase::families().contains(item.family) ? QByteArray() : Helper::createFamilyFileOf(item.file, item.family)), qPrintable(item.file));
        Fixture fixture;
        QVERIFY2(fixture.provider()->isEmbeddable(Helper::getRequestOf(item.family)), qPrintable(item.family));
        const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), U"H", Helper::getRequestOf(item.family));
        QVERIFY2(glyphs[0].isEncoded && glyphs[0].isEmbedded, qPrintable(item.family));
    }

    // The bold and the italic request of the test family: Type 3 as before (synthesizedStyleStaysType3); a family,
    // whose only face says it is bold (macStyle bit 0) with the weight class 500: the platform of the row draws its
    // shape for a bold request as the face has it or not - the request is embeddable exactly when it draws it so
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(Families::createFamilyFile(QStringLiteral("PDF4QT Test Bold Medium"), -1), &tables));
    tables["OS/2"] = Fonts::withU16(tables["OS/2"], 4, 500);
    tables["head"] = Fonts::withU16(tables["head"], 44, 1);
    QVERIFY(Families::registerFile(QStringLiteral("PDF4QT Test Bold Medium"), QFontDatabase::families().contains(QStringLiteral("PDF4QT Test Bold Medium")) ? QByteArray() : Fonts::createFontFile(tables)));
    const QRawFont rawFont = Families::getRawFont(QStringLiteral("PDF4QT Test Bold Medium"), true, false);
    const quint32 glyphOfH = rawFont.glyphIndexesForString(QStringLiteral("H")).value(0);
    QCOMPARE(glyphOfH, quint32(43));
    // "H" of the file (read by hand): the advance 1479, the box 168 0 1312 1409 of 2048 units - at 1000 pixels the
    // advance 722.17 and the right side 640.63
    const QRectF box = rawFont.pathForGlyph(glyphOfH).controlPointRect();
    const bool isDrawnAsFace = std::abs(rawFont.advancesForGlyphIndexes({ glyphOfH }).value(0).x() - 722.16796875) <= 1.0 && std::abs(box.right() - 640.625) <= 1.0;
    Fixture fixture;
    QCOMPARE(fixture.provider()->isEmbeddable(PDFContentFontRequest{ QStringLiteral("PDF4QT Test Bold Medium"), true, false, PDFFontPointer() }), isDrawnAsFace);
}

void ContentFontEmbeddingTest::damagedGlyphGoesToType3()
{
    // R72-6 row A: the family "PDF4QT Test Damaged" (contenttestfonts.h) - the face is accepted, the subsetter refuses
    // its glyph 131 ("Á"). "A" is embedded (CID 1); "BÁ" cannot make a new version, so "B" and "Á" are Type 3 (the
    // codes 33 and 34) and the source is not embeddable any more - "B" keeps no CID; "A" keeps its CID 1 and its
    // version; a later "C" is Type 3 too, "A" still the CID 1 of the same version
    const PDFContentFontRequest request = Helper::getRequestOf(Families::getDamagedFamily());
    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    PDFContentEditSession* session = fixture.session();
    QVERIFY(provider->isEmbeddable(request));

    const std::vector<PDFContentFallbackGlyph> first = provider->encode(session, U"A", request);
    QVERIFY(first[0].isEncoded && first[0].isEmbedded);
    QCOMPARE(first[0].code, QByteArray::fromHex("0001"));

    const std::vector<PDFContentFallbackGlyph> refused = provider->encode(session, U"BÁ", request);
    for (const PDFContentFallbackGlyph& glyph : refused)
    {
        QVERIFY(glyph.isEncoded && !glyph.isEmbedded);
        QCOMPARE(glyph.fontPointer->getFontType(), FontType::Type3);
    }
    QCOMPARE(refused[0].code, QByteArray("!"));
    QCOMPARE(refused[1].code, QByteArray("\""));
    QCOMPARE(refused[0].font, refused[1].font);
    QVERIFY(!provider->isEmbeddable(request));

    // The version of "A" has the CID 1 only: "B" got no CID in it
    const auto fonts = provider->getEmbeddedFonts(session);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(fonts.at(first[0].font)->glyphCount, size_t(1));
    QCOMPARE(fonts.at(first[0].font)->font->glyphs.size(), size_t(1));

    const std::vector<PDFContentFallbackGlyph> later = provider->encode(session, U"CA", request);
    QVERIFY(later[0].isEncoded && !later[0].isEmbedded);
    QCOMPARE(later[0].code, QByteArray("#"));
    QVERIFY(later[1].isEncoded && later[1].isEmbedded);
    QCOMPARE(later[1].code, QByteArray::fromHex("0001"));
    QCOMPARE(later[1].font, first[0].font);

    // "B" typed again: the Type 3 code it got
    QCOMPARE(provider->encode(session, U"B", request)[0].code, QByteArray("!"));
}

void ContentFontEmbeddingTest::faceWithoutLetterH()
{
    // R73-2: a face without "H" is probed by its first glyph with an outline - here an arch, whose highest point is
    // reached by the curve (450) far below its off-curve point (900; contenttestfonts.h, getNoLetterHFamily). The
    // regular request of such a face is embeddable, whatever convention its header box follows: the box of the points
    // (900) or the box of the curve (450). The mechanism is asserted first, in thousandths of the em (1000 units per em,
    // 1000 pixels): the platform draws the quadratic segment as a cubic one, whose control points reach 600 (two thirds
    // of the way from 0 to 900), while the curve reaches 450.
    for (const bool isTightHeader : { false, true })
    {
        const QString family = Families::getNoLetterHFamily(isTightHeader);
        QVERIFY2(Families::registerNoLetterHFamily(isTightHeader), qPrintable(family));
        const QRawFont rawFont = Families::getRawFont(family, false, false);
        QCOMPARE(rawFont.glyphIndexesForString(QStringLiteral("H")), QList<quint32>({ 0 }));
        QCOMPARE(rawFont.glyphIndexesForString(QStringLiteral("A")), QList<quint32>({ 1 }));

        const QPainterPath path = rawFont.pathForGlyph(1);
        const qreal scale = 1000.0 / rawFont.pixelSize();
        const QRectF points = path.controlPointRect();
        const QRectF curve = path.boundingRect();
        qInfo("%s: the drawn arch, control points [%.3f %.3f %.3f %.3f], curve [%.3f %.3f %.3f %.3f]", qPrintable(family), points.left() * scale, -points.bottom() * scale,
              points.right() * scale, -points.top() * scale, curve.left() * scale, -curve.bottom() * scale, curve.right() * scale, -curve.top() * scale);
        QVERIFY(std::abs(-points.top() * scale - 600.0) <= 1.0);
        QVERIFY(std::abs(-curve.top() * scale - 450.0) <= 1.0);
        QVERIFY(std::abs(curve.left() * scale - 100.0) <= 1.0 && std::abs(curve.right() * scale - 500.0) <= 1.0 && std::abs(curve.bottom() * scale) <= 1.0);

        Fixture fixture;
        QVERIFY2(fixture.provider()->isEmbeddable(Helper::getRequestOf(family)), qPrintable(family));
        const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), U"A", Helper::getRequestOf(family));
        QVERIFY2(glyphs[0].isEncoded && glyphs[0].isEmbedded, qPrintable(family));
    }
}

void ContentFontEmbeddingTest::synthesizedOutlineIsCaught()
{
    // R73-2: the one-sided rule of isShapeDifferent still catches what the platform of the row draws of a synthesized
    // style. The "H" (the glyph 43) of the face of the test family by hand: the advance 1479, the box 168 0 1312 1409 of
    // 2048 units. For the bold and the italic request: when the platform draws "H" otherwise than the face (the advance
    // off, or a side outside the box, by 1 thousandth of the em or more), isShapeDifferent says so; the distances are
    // printed (an emboldened "H" of DirectWrite: the advance and the right side about 20 out; a slanted one: the right
    // side 100 and more out). The row needs one request drawn otherwise: the italic one is slanted by both platforms.
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(Families::getRepositoryFontFile(), &tables));
    PDFTrueTypeGlyphMetrics metrics;
    QCOMPARE(PDFTrueTypeSubsetter::readGlyphMetrics(tables, 43, &metrics), PDFTrueTypeSubsetError::None);
    QCOMPARE(int(metrics.advance), 1479);
    QCOMPARE(QRect(metrics.xMin, metrics.yMin, metrics.xMax - metrics.xMin, metrics.yMax - metrics.yMin), QRect(168, 0, 1312 - 168, 1409));

    const qreal face = 1000.0 / 2048.0;
    int drawnOtherwise = 0;
    for (const auto& style : { std::make_pair(true, false), std::make_pair(false, true) })
    {
        const QRawFont rawFont = Families::getRawFont(Families::getEmbeddableFamily(), style.first, style.second);
        QCOMPARE(rawFont.glyphIndexesForString(QStringLiteral("H")), QList<quint32>({ 43 }));
        const qreal scale = 1000.0 / rawFont.pixelSize();
        const qreal advance = rawFont.advancesForGlyphIndexes({ 43 }).value(0).x();
        const QRectF box = rawFont.pathForGlyph(43).boundingRect();

        const qreal advanceOff = advance * scale - 1479 * face;
        const qreal leftOut = 168 * face - box.left() * scale;
        const qreal rightOut = box.right() * scale - 1312 * face;
        const qreal bottomOut = box.bottom() * scale - 0.0;
        const qreal topOut = -box.top() * scale - 1409 * face;
        const bool isDifferent = PDFContentFontEmbedding::isShapeDifferent(metrics, 2048, rawFont.pixelSize(), advance, box);
        qInfo("%s: the advance %+.3f, outside the box: left %+.3f right %+.3f bottom %+.3f top %+.3f (thousandths of the em) - isShapeDifferent %d",
              style.first ? "bold" : "italic", advanceOff, leftOut, rightOut, bottomOut, topOut, int(isDifferent));
        if (std::abs(advanceOff) >= 1.0 || std::max({ leftOut, rightOut, bottomOut, topOut }) >= 1.0)
        {
            ++drawnOtherwise;
            QVERIFY(isDifferent);
        }
    }
    QVERIFY(drawnOtherwise > 0);
}

void ContentFontEmbeddingTest::triedFamiliesReleaseFaces()
{
    // R73-1: a family chosen in the card for a selected text is a SetTextProperties command, which encodes the selected
    // characters in it. The 33 families applied one after another to ONE text ("AB" of the bold request: Type 3, no
    // face) with an Undo between them: the push of each command drops the objects of the step undone before it, the
    // next call of the provider forgets their version and lets the face go. So each command finds at most two faces in
    // use (the step undone just before, still pending, and its own) and the 33rd family is embedded; at the end the face
    // of the 32nd is let go by the next call, and one face keeps its tables.
    const QStringList families = Helper::registerFaceFamilies();
    QVERIFY2(families.size() == 33, "the families PDF4QT Test Face 01 ... 33 do not resolve to their fonts");

    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    PDFContentEditSession* session = fixture.session();
    QVERIFY(fixture.addText(QStringLiteral("AB"), Helper::getRequest(true, false)));
    QVERIFY(!provider->isEmbeddedFont(fixture.fontOf(0)));
    const PDFContentNodeReference text = fixture.text();
    for (int i = 0; i < 33; ++i)
    {
        if (i > 0)
        {
            QVERIFY(session->undo().has_value());
        }
        QVERIFY2(fixture.execute(Helper::createSetFamily(text, 0, 2, families[i])), qPrintable(families[i]));
        QVERIFY2(provider->isEmbeddedFont(fixture.fontOf(0)), qPrintable(families[i]));
        QCOMPARE(provider->getFaceWithTablesCount(), size_t(i == 0 ? 1 : 2));
    }
    provider->forgetDroppedVersions(session);
    QCOMPARE(provider->getFaceWithTablesCount(), size_t(1));

    // The font of the first family keeps its CIDs (A 1, B 2) without a version or a face: applied again, it takes its
    // face again (the same key) and gets a new version with the same CIDs
    QVERIFY(session->undo().has_value());
    QVERIFY(fixture.execute(Helper::createSetFamily(text, 0, 2, families[0])));
    QVERIFY(provider->isEmbeddedFont(fixture.fontOf(0)));
    QCOMPARE(provider->getRequest(fixture.fontOf(0)).value_or(PDFContentFontRequest()).getKey(), Helper::getRequestOf(families[0]).getKey());
    QCOMPARE(fixture.model().getItems()[0].codeBytes, QByteArray::fromHex("0001"));
    QCOMPARE(fixture.model().getItems()[1].codeBytes, QByteArray::fromHex("0002"));

    // The same for the fonts made by refused commands: each version is forgotten at the refusal and the face let go at
    // once; the 33rd family is embedded
    Fixture refused;
    PDFContentFontProvider* refusedProvider = refused.provider();
    for (int i = 0; i < 32; ++i)
    {
        auto command = std::make_shared<ContentFontEmbeddingRefusedCommand>(U"AB", Helper::getRequestOf(families[i]));
        QVERIFY(!refused.execute(command));
        QVERIFY2(command->getGlyphs().front().isEmbedded, qPrintable(families[i]));
        QCOMPARE(refusedProvider->getFaceWithTablesCount(), size_t(0));
    }
    QVERIFY(refusedProvider->isEmbeddable(Helper::getRequestOf(families[32])));
    const std::vector<PDFContentFallbackGlyph> last = refusedProvider->encode(refused.session(), U"A", Helper::getRequestOf(families[32]));
    QVERIFY(last[0].isEncoded && last[0].isEmbedded);
    QCOMPARE(refusedProvider->getFaceWithTablesCount(), size_t(1));

    // A snapshot taken while a family is applied keeps that font value - with its face - after the provider has let the
    // face go (the value is immutable: the font got a new value without the face); the write of the snapshot reduces the
    // font with it: the glyph 0, "A" and "B"
    Fixture snapshotFixture;
    PDFContentEditSession* snapshotSession = snapshotFixture.session();
    QVERIFY(snapshotFixture.addText(QStringLiteral("AB"), Helper::getRequest(true, false)));
    QVERIFY(snapshotFixture.execute(Helper::createSetFamily(snapshotFixture.text(), 0, 2, families[0])));
    const PDFContentEditSnapshotPointer snapshot = snapshotSession->createSnapshot();
    QVERIFY(snapshotSession->undo().has_value());
    QVERIFY(snapshotFixture.execute(Helper::createSetFamily(snapshotFixture.text(), 0, 2, families[1])));
    snapshotFixture.provider()->forgetDroppedVersions(snapshotSession);
    QCOMPARE(snapshot->embeddedFonts.size(), size_t(1));
    const PDFContentEmbeddedFontPointer heldFont = snapshot->embeddedFonts.begin()->second->font;
    QVERIFY(heldFont && heldFont->face);
    QVERIFY(heldFont->face->tables.count("glyf"));
    QCOMPARE(heldFont->glyphs.size(), size_t(2));
    QCOMPARE(snapshotFixture.provider()->getFaceWithTablesCount(), size_t(2));

    const PDFDocumentPointer written = snapshotFixture.writeSnapshot(*snapshot);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(Helper::getGlyphCount(fonts[0].program), 3);
    QCOMPARE(Fixture(*written).model().getText(), QStringLiteral("AB"));
}

void ContentFontEmbeddingTest::refusedVersionForgottenAtOnce()
{
    // R73-3: a command, which encodes new characters, refused - the session gives the numbers of its objects back and
    // the provider forgets the version at once (PDFContentEditSession::execute calls forgetDroppedVersions): without any
    // encode in between, every reader of the dropped reference answers "not a font of this provider". Both kinds: the
    // family (embedded, the CID 1) and its bold request (Type 3, the code 33).
    for (const bool isEmbedded : { true, false })
    {
        Fixture fixture;
        PDFContentFontProvider* provider = fixture.provider();
        auto command = std::make_shared<ContentFontEmbeddingRefusedCommand>(U"AB", Helper::getRequest(!isEmbedded, false));
        QVERIFY(!fixture.execute(command));
        const PDFContentFallbackGlyph glyph = command->getGlyphs().front();
        QVERIFY(glyph.isEncoded);
        QCOMPARE(glyph.isEmbedded, isEmbedded);
        QVERIFY(fixture.session()->getNewObject(glyph.font).isNull());

        QVERIFY(!provider->isFallbackFont(glyph.font));
        QVERIFY(!provider->getFont(glyph.font));
        QVERIFY(!provider->getRequest(glyph.font).has_value());
        QVERIFY(!provider->getGlyphPath(glyph.font, isEmbedded ? 1 : 33).has_value());
        QVERIFY(!provider->isEmbeddedFont(glyph.font));
        QCOMPARE(provider->getLatestFont(fixture.session(), glyph.font), glyph.font);
        QCOMPARE(provider->getVersionCount(), size_t(0));
    }
}

void ContentFontEmbeddingTest::embeddableAtFaceLimit()
{
    // R73-4: with MAXIMUM_EMBEDDED_FACES (32) faces in use, a 33rd family is not embeddable BEFORE its first character
    // (its first character would be Type 3), and its tables are not read for the answer; the answer is not kept: after
    // one of the 32 fonts lost its version, the family is embeddable, and its first character is embedded.
    const QStringList families = Helper::registerFaceFamilies();
    QVERIFY2(families.size() == 33, "the families PDF4QT Test Face 01 ... 33 do not resolve to their fonts");
    QCOMPARE(PDFContentFontProvider::MAXIMUM_EMBEDDED_FACES, size_t(32));

    Fixture fixture;
    PDFContentFontProvider* provider = fixture.provider();
    PDFContentEditSession* session = fixture.session();

    // The first family by a command, which is undone: its version is only pending - its face stays in use
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequestOf(families[0])));
    QVERIFY(provider->isEmbeddedFont(fixture.fontOf(0)));
    QVERIFY(session->undo().has_value());
    for (int i = 1; i < 32; ++i)
    {
        const std::vector<PDFContentFallbackGlyph> glyphs = provider->encode(session, U"A", Helper::getRequestOf(families[i]));
        QVERIFY2(glyphs[0].isEncoded && glyphs[0].isEmbedded, qPrintable(families[i]));
    }
    QCOMPARE(provider->getFaceWithTablesCount(), size_t(32));
    QVERIFY(!provider->isEmbeddable(Helper::getRequestOf(families[32])));
    QCOMPARE(provider->getFaceWithTablesCount(), size_t(32));

    // A command pushed over the undone step drops its objects; the next call of the provider (a Type 3 character of
    // the bold request) forgets its version and lets its face go
    QVERIFY(fixture.addText(QStringLiteral("B"), Helper::getRequest(true, false), QPointF(20, 80)));
    QVERIFY(!provider->encode(session, U"C", Helper::getRequest(true, false))[0].isEmbedded);
    QCOMPARE(provider->getFaceWithTablesCount(), size_t(31));
    QVERIFY(provider->isEmbeddable(Helper::getRequestOf(families[32])));
    const std::vector<PDFContentFallbackGlyph> glyphs = provider->encode(session, U"A", Helper::getRequestOf(families[32]));
    QVERIFY(glyphs[0].isEncoded && glyphs[0].isEmbedded);
    QCOMPARE(provider->getFaceWithTablesCount(), size_t(32));
}

// ---- contract 4 ----

void ContentFontEmbeddingTest::writeOfSnapshotWithoutEmbeddedFonts()
{
    // Contract 4: a snapshot without embedded fonts changes nothing - the document writer takes the new objects of
    // the snapshot as they are. (Every snapshot of a session without a text in an embedded font is such a snapshot:
    // PDFContentEditSnapshot::embeddedFonts is empty.)
    PDFContentEditSnapshot snapshot;
    QVERIFY(snapshot.embeddedFonts.empty());
    snapshot.newObjects[PDFObjectReference(5, PDFContentEditSession::NEW_OBJECT_GENERATION)] = PDFObject::createInteger(7);

    const PDFContentEmbeddedFontWrite write = PDFContentFontEmbedding::prepareWrite(snapshot, { });
    QVERIFY(!write.isChanged);
    QVERIFY(write.newObjects.empty());
    QVERIFY(write.versions.empty());
}

void ContentFontEmbeddingTest::writtenFontHasUsedGlyphsOnly()
{
    // "ABC", "B" deleted: /W [ 1 [ 666.9921875 ] 3 [ 722.16796875 ] ] (A 1366, C 1479 of 2048), no "B" in /ToUnicode,
    // /CIDToGIDMap of eight bytes with 00 00 at the CID 2, three glyphs (0, A, C), the content shows 0001 and 0003
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("ABC"), Helper::getRequest()));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QString(), std::nullopt)));

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    const ContentFontEmbeddingWrittenFont& font = fonts[0];
    QCOMPARE(Helper::describe(font.widths), QByteArray("[ 1 [ 666.9921875 ] 3 [ 722.16796875 ] ]"));
    QVERIFY(font.toUnicode.contains("<0001> <0041>\n"));
    QVERIFY(font.toUnicode.contains("<0003> <0043>\n"));
    QVERIFY(!font.toUnicode.contains("<0042>"));
    QVERIFY(!font.toUnicode.contains("<0002>"));
    QCOMPARE(font.cidToGidMap.size(), qsizetype(8));
    QCOMPARE(font.cidToGidMap.mid(4, 2), QByteArray::fromHex("0000"));
    QVERIFY(font.cidToGidMap.mid(2, 2) != QByteArray::fromHex("0000"));
    QCOMPARE(Helper::getGlyphCount(font.program), 3);
    QCOMPARE(font.baseFont.left(6), PDFContentFontEmbedding::getSubsetTag(font.program));

    Fixture reread(*written);
    const PDFContentTextModel model = reread.model();
    QCOMPARE(model.getText(), QStringLiteral("AC"));
    QCOMPARE(model.getItems()[0].codeBytes, QByteArray::fromHex("0001"));
    QCOMPARE(model.getItems()[1].codeBytes, QByteArray::fromHex("0003"));
}

void ContentFontEmbeddingTest::deletedTextLeavesNoFont()
{
    // A new text typed and deleted, the page written with another change (a text in the variable family, Type 3):
    // no embedded font object in the document - the writer adds the new objects the written content reaches only
    // (PDFContentDocumentWriter, writeNewObjects: collectNewReferences from the added resource entries)
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    QVERIFY(fixture.execute(PDFContentCommandFactory::createDelete({ fixture.text() })));
    QVERIFY(fixture.addText(QStringLiteral("B"), PDFContentFontRequest{ Families::getVariableFamily(), false, false, PDFFontPointer() }));
    QVERIFY(!fixture.provider()->getEmbeddedFonts(fixture.session()).empty());

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    QVERIFY(Helper::getWrittenFonts(*written).empty());
    QCOMPARE(Helper::getType3FontCount(*written), 1);
}

void ContentFontEmbeddingTest::olderVersionEntriesNameNewest()
{
    // Two texts: the second one made a new version; both Font entries of the written page name ONE font object
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    QVERIFY(fixture.addText(QStringLiteral("B"), Helper::getRequest(), QPointF(20, 80)));
    QVERIFY(fixture.fontOf(0, 0) != fixture.fontOf(0, 1));

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    QCOMPARE(Helper::getWrittenFonts(*written).size(), size_t(1));
    Fixture reread(*written);
    QCOMPARE(reread.model(0).getText(), QStringLiteral("A"));
    QCOMPARE(reread.model(1).getText(), QStringLiteral("B"));
    QCOMPARE(reread.fontOf(0, 0), reread.fontOf(0, 1));
}

void ContentFontEmbeddingTest::sharedByTwoPages()
{
    // "A" on the page 1, "B" on the page 2: one font object with the union of the glyphs
    Fixture fixture(2);
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest(), QPointF(20, 30), 0));
    QVERIFY(fixture.addText(QStringLiteral("B"), Helper::getRequest(), QPointF(20, 30), 1));

    const PDFDocumentPointer written = fixture.write();
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(Helper::describe(fonts[0].widths), QByteArray("[ 1 [ 666.9921875 666.9921875 ] ]"));
    QCOMPARE(Helper::getGlyphCount(fonts[0].program), 3);
}

void ContentFontEmbeddingTest::skippedPageKeepsGlyphsOut()
{
    // The two pages, the second one skipped: the font has the glyph of the written page only
    Fixture fixture(2);
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest(), QPointF(20, 30), 0));
    QVERIFY(fixture.addText(QStringLiteral("B"), Helper::getRequest(), QPointF(20, 30), 1));

    PDFContentDocumentWriter::Options options;
    options.skippedPages.insert(1);
    const PDFDocumentPointer written = fixture.write(options);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(Helper::describe(fonts[0].widths), QByteArray("[ 1 [ 666.9921875 ] ]"));
    QCOMPARE(Helper::getGlyphCount(fonts[0].program), 2);
}

void ContentFontEmbeddingTest::pinnedFontIsNotReduced()
{
    // "AB" and "C" (one font of three CIDs), "B" deleted, the text "C" made a form: the form names the font by
    // reference and its content is no container of the write - the written font has every CID of the session. The
    // row pins a KNOWN LIMIT of the stage (contract 4, "a font written as the session has it"; item 93 of
    // SECURITY_TODO.md): the deleted "B" is in the written file.
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("AB"), Helper::getRequest()));
    QVERIFY(fixture.addText(QStringLiteral("C"), Helper::getRequest(), QPointF(20, 80)));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(0), 1, 1, QString(), std::nullopt)));
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentGroupCommands::createMakeTransparencyGroup({ fixture.text(1) }), &errorText), qPrintable(errorText));

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QVERIFY(!fonts.empty());
    bool hasAll = false;
    for (const ContentFontEmbeddingWrittenFont& font : fonts)
    {
        hasAll = hasAll || Helper::describe(font.widths) == QByteArray("[ 1 [ 666.9921875 666.9921875 722.16796875 ] ]");
    }
    QVERIFY(hasAll);
}

void ContentFontEmbeddingTest::mergedStepVersionIsReduced()
{
    // R71-4 a: "AB" typed, "B" deleted, "X" typed and "Y" typed behind it (the two typings merge into one step: the
    // version of "Y" is made at the position after the step of "X"), then another step, which is undone. By the undo
    // position the version of "Y" counts as pending (isPending) - but the text names it: the write reduces it all the
    // same, the deleted "B" is not written (A 1366, X 1366, Y 1366 of 2048: the CIDs 1, 3, 4).
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("AB"), Helper::getRequest()));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QString(), std::nullopt)));
    QVERIFY(fixture.type(0, 1, QStringLiteral("X")));
    const size_t steps = fixture.session()->getUndoStack()->getCount();
    QVERIFY(fixture.type(0, 2, QStringLiteral("Y")));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), steps);
    QCOMPARE(fixture.model().getText(), QStringLiteral("AXY"));
    const PDFObjectReference font = fixture.fontOf(0);

    // Another step (a text of the bold request, a Type 3 font), undone
    QVERIFY(fixture.addText(QStringLiteral("C"), Helper::getRequest(true, false), QPointF(20, 80)));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), steps + 1);
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.fontOf(0), font);
    QVERIFY(fixture.provider()->getEmbeddedFonts(fixture.session()).count(font));

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*written);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(Helper::describe(fonts[0].widths), QByteArray("[ 1 [ 666.9921875 ] 3 [ 666.9921875 666.9921875 ] ]"));
    QVERIFY(!fonts[0].toUnicode.contains("<0042>"));
    QCOMPARE(Helper::getGlyphCount(fonts[0].program), 4);
    QCOMPARE(Fixture(*written).model().getText(), QStringLiteral("AXY"));
}

void ContentFontEmbeddingTest::previewHasTheFont()
{
    // The preview of the page: a Type 0 font with /FontFile2, reduced as the written document ("AB", "B" deleted:
    // the CID 1 only), which the library realizes and draws (the code 0001 has the outline of "A"); the text of the
    // preview page, read back, shows in that font. The text names an older version: a second text "C" made a newer
    // one and was deleted - the page entry is renamed to the newest version, which is written reduced.
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("AB"), Helper::getRequest()));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QString(), std::nullopt)));
    const PDFObjectReference olderVersion = fixture.fontOf(0);
    QVERIFY(fixture.addText(QStringLiteral("C"), Helper::getRequest(), QPointF(20, 80)));
    QVERIFY(fixture.fontOf(0, 1) != olderVersion);
    QVERIFY(fixture.execute(PDFContentCommandFactory::createDelete({ fixture.text(1) })));
    QCOMPARE(fixture.fontOf(0), olderVersion);
    const PDFDocumentPointer preview = fixture.writePagePreview(nullptr);
    QVERIFY(preview);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(*preview);
    QCOMPARE(fonts.size(), size_t(1));
    QCOMPARE(Helper::describe(fonts[0].widths), QByteArray("[ 1 [ 666.9921875 ] ]"));

    Fixture reread(*preview);
    QCOMPARE(reread.model().getText(), QStringLiteral("A"));
    QCOMPARE(reread.fontOf(0), fonts[0].reference);

    const PDFFontPointer font = PDFFont::createFont(preview->getObjectByReference(fonts[0].reference), "F1", preview.data());
    PDFRenderErrorReporterDummy reporter;
    const PDFRealizedFontPointer realizedFont = PDFRealizedFont::createRealizedFont(font, 100.0, &reporter);
    QVERIFY(realizedFont);
    TextSequence sequence;
    realizedFont->fillTextSequence(QByteArray::fromHex("0001"), sequence, &reporter);
    QCOMPARE(sequence.items.size(), size_t(1));
    QVERIFY(sequence.items[0].glyph && !sequence.items[0].glyph->isEmpty());
}

void ContentFontEmbeddingTest::incrementalSaveAppendsFont()
{
    // The document written incrementally: the original bytes stay, the font is in the appended part
    QByteArray originalBytes;
    const PDFDocument original = Helper::rewrite(ContentTestDocuments::createAppenderDocument(1), &originalBytes);
    QVERIFY(!originalBytes.isEmpty());
    const size_t originalObjectCount = original.getStorage().getObjects().size();

    Fixture fixture(original);
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    const PDFDocumentPointer written = fixture.write();
    QVERIFY(written);

    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QVERIFY(bool(PDFDocumentWriter(nullptr).writeIncrementalUpdate(&buffer, originalBytes, written.data())));
    buffer.close();
    QCOMPARE(bytes.left(originalBytes.size()), originalBytes);

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const PDFDocument reread = reader.readFromBuffer(bytes);
    const std::vector<ContentFontEmbeddingWrittenFont> fonts = Helper::getWrittenFonts(reread);
    QCOMPARE(fonts.size(), size_t(1));
    QVERIFY(size_t(fonts[0].reference.objectNumber) >= originalObjectCount);
    QCOMPARE(Helper::describe(fonts[0].widths), QByteArray("[ 1 [ 666.9921875 ] ]"));
}

void ContentFontEmbeddingTest::typedTextReadsBack()
{
    // U+0061 U+0020 U+0062 U+00A0 U+002D U+00AD: six items with six codes, read back code point by code point
    const QString text = QString::fromStdU32String(U"a b -­");
    Fixture fixture;
    QVERIFY(fixture.addText(text, Helper::getRequest()));
    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    Fixture reread(*written);
    const PDFContentTextModel model = reread.model();
    QCOMPARE(model.getText(), text);
    QCOMPARE(model.getGlyphCount(), size_t(6));
    std::set<QByteArray> codes;
    for (const PDFContentTextModelItem& item : model.getItems())
    {
        codes.insert(item.codeBytes);
        QVERIFY(!item.isWordSpace);
    }
    QCOMPARE(codes.size(), size_t(6));
}

void ContentFontEmbeddingTest::sharedGlyphReadsBack()
{
    // The font F as the font of a page: <0002> and <0003> share the glyph 1 and read back as U+0020 and U+00A0
    Fixture fixture(Helper::createDocumentWithFont(Helper::createFontF(), { 1, 2, 3, 4 }, "BT /F 10 Tf 20 30 Td <0002> Tj <0003> Tj ET"));
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), QString::fromStdU32String(U"  "));
}

void ContentFontEmbeddingTest::textOutsideBasicPlane()
{
    // The font of the repository has no character above U+FFFF: the basic face, whose CID 4 is U+1F600 (UTF-16BE
    // D83D DE00 in /ToUnicode), read back as that code point
    const QRawFont rawFont(Families::getRepositoryFontFile(), 1000.0);
    const char32_t codePoint = 0x1F600;
    QVERIFY(rawFont.glyphIndexesForString(QString::fromUcs4(&codePoint, 1)).value(0) == 0);

    Fixture fixture(Helper::createDocumentWithFont(Helper::createFontF(), { 1, 2, 3, 4 }, "BT /F 10 Tf 20 30 Td <0004> Tj ET"));
    QCOMPARE(fixture.model().getText(), QString::fromUcs4(&codePoint, 1));
}

void ContentFontEmbeddingTest::wordSpacingHasNoEffect()
{
    // "a b" with the word spacing 5: no item is a word space (a code of two bytes, 9.3.3), "b" stays where it was
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("a b"), Helper::getRequest()));
    const qreal before = fixture.model().getItems()[2].textMatrix.dx();

    PDFContentTextProperties properties;
    properties.wordSpacing = 5.0;
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 3, properties), &errorText), qPrintable(errorText));
    const PDFContentTextModel model = fixture.model();
    for (const PDFContentTextModelItem& item : model.getItems())
    {
        QVERIFY(!item.isWordSpace);
    }
    QCOMPARE(model.getItems()[2].textMatrix.dx(), before);

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    Fixture reread(*written);
    QVERIFY(std::abs(reread.model().getItems()[2].textMatrix.dx() - before) < 1e-6);
}

void ContentFontEmbeddingTest::invisibleNewTextIsFlagged()
{
    // A script of an assistant: add_text in the family, then the rendering mode 3 on it - accepted now (it was refused
    // for a Type 3 text); the data name it an invisible text (the count of PDFDocumentToolContent, whatever the font)
    const PDFDocumentToolContext context = PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(PDFDocumentPointer(new PDFDocument(ContentTestDocuments::createAppenderDocument(1))),
                                                                                                                QByteArray(), QStringLiteral("Report.pdf"), true));
    const PDFDocumentToolContent tool;
    QVariantMap list;
    list.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_LIST));
    list.insert(QStringLiteral("pages"), QStringLiteral("1"));
    const PDFDocumentToolResult listing = tool.run(context, list, nullptr, nullptr);
    const QString revision = listing.data.value(QStringLiteral("pages")).toArray().first().toObject().value(QStringLiteral("revision")).toString();
    QVERIFY2(!revision.isEmpty(), QJsonDocument(listing.data).toJson(QJsonDocument::Compact).constData());

    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":100,\"text\":\"Hi\",\"fontFamily\":\"%2\",\"as\":\"t1\"},"
                                          "{\"type\":\"set_text_properties\",\"id\":\"t1\",\"first\":0,\"count\":2,\"renderingMode\":3}]}")
                               .arg(revision, Families::getEmbeddableFamily());
    QVariantMap apply;
    apply.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_APPLY));
    apply.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_OPERATIONS), script);
    const PDFDocumentToolResult result = tool.run(context, apply, nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message + QString::fromUtf8(QJsonDocument(result.data).toJson(QJsonDocument::Compact))));
    QCOMPARE(result.data.value(QStringLiteral("textsInvisibleCount")).toInt(), 1);
    const QJsonArray texts = result.data.value(QStringLiteral("textsWritten")).toArray();
    QCOMPARE(texts.size(), qsizetype(1));
    QCOMPARE(texts[0].toObject().value(QStringLiteral("invisible")).toBool(), true);
}

// ---- contract 5 ----

void ContentFontEmbeddingTest::pasteInSameSessionSharesFont()
{
    // A new text copied and pasted on another page of the session: both runs name fonts of the provider; the written
    // document has one font object for both pages
    Fixture fixture(2);
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    QString errorText;
    const std::optional<PDFContentFragment> fragment = PDFContentFragment::create(fixture.session(), { fixture.text() }, QRectF(), &errorText);
    QVERIFY2(fragment, qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentCommandFactory::createPaste(*fragment, fixture.root(1), -1, QTransform()), &errorText), qPrintable(errorText));

    QVERIFY(fixture.provider()->isFallbackFont(fixture.fontOf(0, 0, 0)));
    QVERIFY(fixture.provider()->isFallbackFont(fixture.fontOf(0, 0, 1)));
    const PDFDocumentPointer written = fixture.write();
    QVERIFY(written);
    QCOMPARE(Helper::getWrittenFonts(*written).size(), size_t(1));
}

void ContentFontEmbeddingTest::pasteInOtherDocumentCopiesFont()
{
    Fixture source;
    QVERIFY(source.addText(QStringLiteral("A"), Helper::getRequest()));
    QString errorText;
    const std::optional<PDFContentFragment> fragment = PDFContentFragment::create(source.session(), { source.text() }, QRectF(), &errorText);
    QVERIFY2(fragment, qPrintable(errorText));
    const std::optional<PDFContentFragment> read = PDFContentFragment::read(fragment->write(), &errorText);
    QVERIFY2(read, qPrintable(errorText));

    // Placed into a session of another document: a Type 0 font with a program, a font of this editor, which the
    // provider of that session does not know
    Fixture target;
    QVERIFY2(target.execute(PDFContentCommandFactory::createPaste(*read, target.root(), -1, QTransform()), &errorText), qPrintable(errorText));
    const PDFContentTextModel model = target.model();
    QCOMPARE(model.getText(), QStringLiteral("A"));
    const PDFContentTextRun& run = model.getRuns()[model.getItems()[0].run];
    QVERIFY(run.textState.font && run.textState.font->getFontType() == FontType::Type0);
    QVERIFY(!run.textState.font->getFontDescriptor()->fontFile2.isEmpty());
    QVERIFY(PDFContentFontEmbedding::isEmbeddedFont(run.textState.font.data()));
    QVERIFY(!target.provider()->isFallbackFont(run.fontObject.getReference()));

    // A character the pasted font lacks goes to a font of that provider
    QVERIFY(target.type(0, 1, QStringLiteral("Z")));
    QCOMPARE(target.model().getText(), QStringLiteral("AZ"));
    QVERIFY(target.provider()->isEmbeddedFont(target.fontOf(1)));
    QVERIFY(target.fontOf(1) != target.fontOf(0));
}

void ContentFontEmbeddingTest::reopenedDocumentGetsSecondFont()
{
    // A text written, the document read again, "Z" typed into the text: two fonts with different tags and the same
    // PostScript name behind them; the first one unchanged
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest()));
    const PDFDocumentPointer first = fixture.writePagePreview(nullptr);
    QVERIFY(first);
    const std::vector<ContentFontEmbeddingWrittenFont> firstFonts = Helper::getWrittenFonts(*first);
    QCOMPARE(firstFonts.size(), size_t(1));

    Fixture reopened(*first);
    QVERIFY(reopened.type(0, 1, QStringLiteral("Z")));
    const PDFDocumentPointer second = reopened.writePagePreview(nullptr);
    QVERIFY(second);
    const std::vector<ContentFontEmbeddingWrittenFont> secondFonts = Helper::getWrittenFonts(*second);
    QCOMPARE(secondFonts.size(), size_t(2));
    QCOMPARE(secondFonts[0].baseFont.mid(6), secondFonts[1].baseFont.mid(6));
    QVERIFY(secondFonts[0].baseFont.left(6) != secondFonts[1].baseFont.left(6));

    bool isFirstKept = false;
    for (const ContentFontEmbeddingWrittenFont& font : secondFonts)
    {
        isFirstKept = isFirstKept || (font.baseFont == firstFonts[0].baseFont && font.program == firstFonts[0].program &&
                                      font.toUnicode == firstFonts[0].toUnicode && Helper::describe(font.widths) == Helper::describe(firstFonts[0].widths));
    }
    QVERIFY(isFirstKept);
    QCOMPARE(Fixture(*second).model().getText(), QStringLiteral("AZ"));
}

void ContentFontEmbeddingTest::familyOfNonAsciiName()
{
    // Step 12 of the package (contract 5): /FontFamily is written as UTF-8 and read as UTF-8, when it is valid UTF-8,
    // else as Latin-1. The family a request similarToFont takes from the descriptor of a font is the family its
    // fallback fonts write again (a Type 3 fallback font names the family of its request in its descriptor): read
    // as Latin-1, "Tešt" would come back as "TeÅ¡t". The flag Italic (64) makes the request italic - a style the
    // system synthesizes or a face of the cascade; the row looks at the Type 3 font of the request.
    // Both names are substitutes of the registered family (QFont::insertSubstitution of this process, removed at the
    // end of each part): a name read otherwise resolves to no font of the test. The bytes and the family written
    // again: valid UTF-8 stays as it is; "Caf" E9 is no UTF-8, read as Latin-1 it is "Café", written as UTF-8 C3 A9.
    const std::pair<QByteArray, QByteArray> names[] = { { QByteArray("PDF4QT Te\xC5\xA1t Sans"), QByteArray("PDF4QT Te\xC5\xA1t Sans") },
                                                        { QByteArray("PDF4QT Caf\xE9 Sans"), QByteArray("PDF4QT Caf\xC3\xA9 Sans") } };
    for (const auto& [bytes, expected] : names)
    {
        QFont::insertSubstitution(QString::fromUtf8(expected), Families::getEmbeddableFamily());
        const QByteArray fontData = "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 100 100] /FontMatrix [0.01 0 0 0.01 0 0] /CharProcs << >> "
                                    "/Encoding << /Type /Encoding /Differences [65 /A] >> /FirstChar 65 /LastChar 65 /Widths [100] "
                                    "/FontDescriptor << /Type /FontDescriptor /FontName /X /FontFamily <" + bytes.toHex() + "> /Flags 64 /ItalicAngle -12 >> >>";
        PDFParser parser(fontData, nullptr, PDFParser::None);
        PDFContentFontRequest request;
        request.similarToFont = PDFFont::createFont(parser.getObject(), "T3", Helper::getEmptyDocument());
        QVERIFY(request.similarToFont);

        Fixture fixture;
        const std::vector<PDFContentFallbackGlyph> glyphs = fixture.provider()->encode(fixture.session(), U"A", request);
        QVERIFY2(glyphs[0].isEncoded, "no font of the platform has A");
        QVERIFY2(!glyphs[0].isEmbedded, glyphs[0].fontPointer->getFontDescriptor()->fontName.constData());
        QCOMPARE(glyphs[0].fontPointer->getFontDescriptor()->fontFamily, expected);
        QFont::removeSubstitutions(QString::fromUtf8(expected));
    }

    // The family of the repository font registered under the name "PDF4QT Tešt Sans", a text in it written, the
    // document read again and typed into: the second font is of the same face (the same PostScript name behind its
    // tag) - the provider read the /FontFamily of the first one as UTF-8. On a platform, whose font database keeps the
    // name, both fonts write it byte for byte. On a platform, which does not (FreeType of the offscreen platform
    // registers "PDF4QT Te?t Sans"), the family is registered under an ASCII name, the /FontFamily of the written
    // descriptor gets the UTF-8 bytes of the name by hand, and the name is a substitute of the ASCII family - the read
    // side is the subject; the second font names the family the system gives its face.
    const QByteArray nameBytes("PDF4QT Te\xC5\xA1t Sans");
    const QString family = QString::fromUtf8(nameBytes);
    const bool isNameKept = Families::registerFamily(family, -1);
    const QString registered = isNameKept ? family : QStringLiteral("PDF4QT Tesht Sans");
    if (!isNameKept)
    {
        QVERIFY(Families::registerFamily(registered, -1));
        QFont::insertSubstitution(family, registered);
    }

    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequestOf(registered)));
    PDFDocumentPointer first = fixture.writePagePreview(nullptr);
    QVERIFY(first);
    std::vector<ContentFontEmbeddingWrittenFont> firstFonts = Helper::getWrittenFonts(*first);
    QCOMPARE(firstFonts.size(), size_t(1));
    QCOMPARE(firstFonts[0].fontFamily, registered.toUtf8());

    if (!isNameKept)
    {
        // The descriptor of the written font with /FontFamily <the UTF-8 bytes of the name>
        const PDFObject fontObject = first->getObjectByReference(firstFonts[0].reference);
        const PDFObject descendants = first->getObject(Helper::entry(fontObject, "DescendantFonts"));
        QVERIFY(descendants.isArray() && descendants.getArray()->getCount() == 1 && descendants.getArray()->getItem(0).isReference());
        const PDFObject descendant = first->getObjectByReference(descendants.getArray()->getItem(0).getReference());
        const PDFObject descriptorReference = Helper::entry(descendant, "FontDescriptor");
        QVERIFY(descriptorReference.isReference());
        const PDFObject descriptor = first->getObjectByReference(descriptorReference.getReference());
        QVERIFY(descriptor.isDictionary());
        PDFDictionaryBuilder changed(*descriptor.getDictionary());
        changed.setEntry(PDFInplaceOrMemoryString("FontFamily"), PDFObject::createString(nameBytes));
        PDFDocumentBuilder builder(first.data());
        builder.setObject(descriptorReference.getReference(), PDFObject::createDictionary(std::move(changed)));
        first = PDFDocumentPointer(new PDFDocument(builder.build()));
        firstFonts = Helper::getWrittenFonts(*first);
        QCOMPARE(firstFonts[0].fontFamily, nameBytes);
    }

    Fixture reopened(*first);
    QVERIFY(reopened.type(0, 1, QStringLiteral("Z")));
    const PDFDocumentPointer second = reopened.writePagePreview(nullptr);
    QVERIFY(second);
    const std::vector<ContentFontEmbeddingWrittenFont> secondFonts = Helper::getWrittenFonts(*second);
    QCOMPARE(secondFonts.size(), size_t(2));
    QCOMPARE(secondFonts[0].baseFont.mid(6), firstFonts[0].baseFont.mid(6));
    QCOMPARE(secondFonts[1].baseFont.mid(6), firstFonts[0].baseFont.mid(6));
    QVERIFY(secondFonts[0].baseFont.left(6) != secondFonts[1].baseFont.left(6));
    for (const ContentFontEmbeddingWrittenFont& font : secondFonts)
    {
        // The name, or the family the system gives the face of the substitute (QRawFont::familyName: the font
        // database of Qt keeps the key of a substitution in lowercase)
        const bool isFamily = font.fontFamily == nameBytes || QString::fromUtf8(font.fontFamily).compare(registered, Qt::CaseInsensitive) == 0;
        QVERIFY2(isFamily, font.fontFamily.constData());
    }
    QCOMPARE(Fixture(*second).model().getText(), QStringLiteral("AZ"));

    if (!isNameKept)
    {
        QFont::removeSubstitutions(family);
    }
}

void ContentFontEmbeddingTest::type3TextIsNotConverted()
{
    // A text of a Type 3 fallback font (the bold request: the style is synthesized), a regular character of the family
    // written into it: the old glyph keeps its Type 3 font and code, the new one is embedded, the write keeps both
    Fixture fixture;
    QVERIFY(fixture.addText(QStringLiteral("A"), Helper::getRequest(true, false)));
    const PDFObjectReference type3Font = fixture.fontOf(0);
    QCOMPARE(fixture.model().getItems()[0].codeBytes, QByteArray("!"));
    QVERIFY(fixture.type(0, 1, QStringLiteral("B")));

    PDFContentTextProperties properties;
    properties.font = Helper::getRequest();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 1, 1, properties), &errorText), qPrintable(errorText));

    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), QStringLiteral("AB"));
    QCOMPARE(model.getItems()[0].codeBytes, QByteArray("!"));
    QCOMPARE(fixture.provider()->getLatestFont(fixture.session(), fixture.fontOf(0)), fixture.provider()->getLatestFont(fixture.session(), type3Font));
    QVERIFY(!fixture.provider()->isEmbeddedFont(fixture.fontOf(0)));
    QVERIFY(fixture.provider()->isEmbeddedFont(fixture.fontOf(1)));
    QCOMPARE(model.getItems()[1].codeBytes, QByteArray::fromHex("0001"));

    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    QCOMPARE(Helper::getType3FontCount(*written), 1);
    QCOMPARE(Helper::getWrittenFonts(*written).size(), size_t(1));
    QCOMPARE(Fixture(*written).model().getText(), QStringLiteral("AB"));
}

int main(int argc, char** argv)
{
    // No font folder of the machine is given to the offscreen platform: the rows register their own families
    QGuiApplication application(argc, argv);
    ContentFontEmbeddingTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_contentfontembeddingtest.moc"
