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

// Edit Content, stage E6, package P61c: the documentation of the assistant for the MCP tool "edit"
// (resources/mcp/docs/tools/edit.md), checked against the behavior - every example validates and runs (the contract
// 6 of pdfappmcpcontent.h; the rows of the package are named there and in GUI_overhaul/phase2_briefs/pe6_p61c.md).
// The section of the second action, page-numbers (Add Page Numbers), is checked against its own runs by
// UnitTestsAppMcpEditPageNumbers; the rows here keep its place in the file and its generated reference.
//
// The program runs with the tool Edit Content registered (as the application registers it, PDFAppBuiltinTools::
// registerAll) from initTestCase, BEFORE the first read of the static resources: they are made once in a process.
// UnitTestsAppMcpContent runs without the tool and proves the other half - no reference of "edit" is served then.
//
// THE FIXTURE DOCUMENT (createFixtureDocument; the examples of edit.md are written for it): three pages with the
// media box [0 0 200 200], no rotation.
//   Page 1  /H1 << /MCID 0 >> BDC  BT /T1 24 Tf 20 150 Td (Alpha) Tj ET  EMC
//           /P << /MCID 1 >> BDC   1 0 0 rg 10 10 50 50 re f             EMC     (a red square x 10 ... 60, y 10 ... 60)
//           q 40 0 0 40 120 20 cm /Im1 Do Q                                     (the image x 120 ... 160, y 20 ... 60)
//           /T1 is a Type 3 font of this test (createType3Font; no system font is asked for it): the codes A, a, h, l,
//           p, each glyph "500 0 d0 0 0 400 700 re f", /FontMatrix [0.001 0 0 0.001 0 0], a /ToUnicode of the five
//           codes - so "Alpha" at the size 24 is 5 * 12 = 60 points wide (x 20 ... 80) and 16.8 points high.
//           /Im1 is an image 2 x 2, DeviceRGB, 8 bits (red, green, blue, white).
//   Page 2  /OC /L1 BDC  0 0 1 rg 30 30 40 40 re f  EMC   (a blue square of the layer "Notes"; /L1 of /Properties)
//   Page 3  an empty content stream.
//   The catalog: /OCProperties with the one group "Notes" (on, in /Order); /MarkInfo << /Marked true >>, /Lang
//   (en-US) and the structure tree root -> Document -> [H1 (/Pg page 1, /K 0), P (/Pg page 1, /K 1)], the parent tree
//   /Nums [0 [H1 P]] (/StructParents 0 of page 1). The image is not tagged.
//
// The examples write identifiers ("p1:3", "layer:12", "tag:4"), which the listing of this document gives; the rows
// listExamplesRun and applyExamplesRun prove they are still true. A revision is written as a placeholder
// ("<revision of page 1 from list>", "<revision of the layers from list>", "<revision of the tags from list>"), which
// the test replaces by the revision a call of the mode list returns.

#include "appmcpfixture.h"
#include "contenttestdocuments.h"

#include "pdfappbuiltintools.h"
#include "pdfappmcpcatalogtools.h"
#include "pdfappmcpcontent.h"
#include "pdfappmcpcontenttool.h"
#include "pdfappmcppermissions.h"
#include "pdfappmcptoolset.h"
#include "pdfapptoolgui_content.h"

#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentjson.h"
#include "pdfcontentlayers.h"
#include "pdfcontentmcp.h"
#include "pdfcontentstructure.h"
#include "pdfcontenttext.h"
#include "pdfdocumenttool_content.h"
#include "pdfdocumenttool_pagenumbers.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolparameter.h"
#include "pdfmcpschema.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <map>
#include <set>
#include <vector>

class AppMcpEditDocsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();

    void categoryHasImplementedTool();
    void referenceIsServedWithTool();
    void generatedPartsMatch();
    void sectionsInOrder();
    void operationsTableMatchesRegistry();
    void operationKeysMatchCreators();
    void examplesValidate();
    void listExamplesRun();
    void applyExamplesRun();
    void errorTextsAreProduced();
    void numbersMatchConstants();
    void linksAndNames();

private:
    using Documents = pdftest::ContentTestDocuments;

    /// A row of a table of the operations of edit.md: | `type` | keys | what it does |
    struct OperationRow
    {
        QString type;
        std::vector<QStringList> required;  ///< Each item: the keys of which exactly one is given ("`id` or `ids`")
        QStringList optional;               ///< The keys in brackets
    };

    /// What a call of the tool gives (the core run of the "content" object of the call)
    struct CallRun
    {
        pdf::PDFDocumentToolResult result;
        QString parameterErrors;            ///< Errors of checkGivenParameters (the bridge asks it before the run)
    };

    // ---- the fixture ----

    /// The Type 3 font /T1 of the fixture (see the head of the file)
    static pdf::PDFObject createType3Font(pdf::PDFDocumentBuilder* builder);

    /// The document of the examples (see the head of the file)
    static pdf::PDFDocument createFixtureDocument();

    /// A PNG of 2 x 2 pixels (the image file of the examples with imagePaths)
    static QByteArray createPng();

    /// \p pageCount pages [0 0 200 200], each "/OC /L1 BDC 0 0 10 10 re f EMC" of the one layer "Notes"
    static pdf::PDFDocument createLayerPagesDocument(int pageCount, int layerCount);

    // ---- edit.md ----

    /// The served text of edit.md (LF); empty, when it is not served
    static QString getReference();

    /// The body of a heading "### <title>" (up to the next heading of the levels 1 - 3); empty, when there is none
    static QString getSubsection(const QString& markdown, const QString& title);

    /// The body of a heading "## <title>" (up to the next heading of the level 1 or 2)
    static QString getSection(const QString& markdown, const QString& title);

    /// The rows of the tables "| Type | Keys | What it does |" of the section Operations
    static std::vector<OperationRow> getOperationRows(const QString& markdown, QString* errorText);

    /// The calls of the tool "edit" of a text
    static std::vector<pdf::PDFAppMcpDocumentedCall> getCalls(const QString& markdown);

    /// The texts quoted in the first column of the table of a section ("…" stands for a variable part)
    static QStringList getQuotedTexts(const QString& markdown);

    /// The text is \p produced with the parts between "…" in their order
    static bool matchesQuoted(const QString& quoted, const QString& produced);

    // ---- runs ----

    /// The input schema of the tool edit with every permission allowed
    static pdf::PDFMcpSchema getInputSchema();

    /// The contract of the tool edit
    static pdf::PDFAppMcpToolSpec getSpec();

    /// Runs the "content" object of \p arguments with the core tool against \p document, with \p images as the files
    /// of the call (PDFDocumentToolContext::images, as the bridge reads the files of imagePaths)
    static CallRun runCall(const pdf::PDFDocument& document, const QJsonObject& arguments, const std::vector<QByteArray>& images);

    /// Runs a script of the mode apply
    static pdf::PDFDocumentToolResult runScript(const pdf::PDFDocument& document, const QString& script);

    /// The placeholders of the revisions of the examples -> the revisions of the fixture (by calls of the mode list)
    static QMap<QString, QString> getRevisions(const pdf::PDFDocument& document, QString* errorText);

    /// The texts of a result: its message and every string of its data
    static QString getResultTexts(const pdf::PDFDocumentToolResult& result);
    static void collectStrings(const QJsonValue& value, QStringList* strings);

    /// Every key of the objects of a JSON value, at every depth
    static void collectKeys(const QJsonValue& value, std::set<QString>* keys);

    /// The session of the fixture with its three pages, its layers and its tags loaded, and the PNG as its file 0
    static std::unique_ptr<pdf::PDFContentEditSession> createSession(const pdf::PDFDocument& document);

    /// The smallest operation of every type for the fixture (operationKeysMatchCreators)
    static std::map<QString, QJsonObject> getMinimalOperations(const pdf::PDFContentEditSession* session);

    std::shared_ptr<pdf::PDFDocument> m_document;
    QTemporaryDir m_temporaryDirectory;
};

// ---------------------------------------------------------------------------------------------------------------------
//  The fixture
// ---------------------------------------------------------------------------------------------------------------------

pdf::PDFObject AppMcpEditDocsTest::createType3Font(pdf::PDFDocumentBuilder* builder)
{
    // The codes 65 (A), 97 (a), 104 (h), 108 (l), 112 (p): /FirstChar 65, /LastChar 112, 48 widths
    const std::vector<std::pair<int, QByteArray>> glyphs = { { 65, "A" }, { 97, "a" }, { 104, "h" }, { 108, "l" }, { 112, "p" } };

    std::vector<pdf::PDFInteger> widths;
    for (int code = 65; code <= 112; ++code)
    {
        widths.push_back(std::any_of(glyphs.cbegin(), glyphs.cend(), [code](const auto& glyph) { return glyph.first == code; }) ? 500 : 0);
    }

    std::vector<pdf::PDFObject> differences;
    Documents::DictionaryEntries procedures;
    QByteArray toUnicode = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
                           "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
                           "/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<00> <FF>\nendcodespacerange\n"
                           "5 beginbfchar\n";
    for (const auto& glyph : glyphs)
    {
        differences.push_back(pdf::PDFObject::createInteger(glyph.first));
        differences.push_back(pdf::PDFObject::createName(glyph.second));
        procedures.emplace_back(glyph.second, Documents::addStreamObject(builder, Documents::DictionaryEntries(), QByteArray("500 0 d0 0 0 400 700 re f")));
        toUnicode += "<" + QByteArray::number(glyph.first, 16).toUpper() + "> <00" + QByteArray::number(glyph.first, 16).toUpper() + ">\n";
    }
    toUnicode += "endbfchar\nendcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";

    pdf::PDFObject font = Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("Font") },
                                                              { "Subtype", pdf::PDFObject::createName("Type3") },
                                                              { "FontBBox", Documents::createIntegerArrayObject({ 0, 0, 500, 700 }) },
                                                              { "FontMatrix", Documents::createNumberArrayObject({ 0.001, 0, 0, 0.001, 0, 0 }) },
                                                              { "FirstChar", pdf::PDFObject::createInteger(65) },
                                                              { "LastChar", pdf::PDFObject::createInteger(112) },
                                                              { "Widths", Documents::createIntegerArrayObject(std::move(widths)) },
                                                              { "Encoding", Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("Encoding") },
                                                                                                                { "Differences", Documents::createArrayObject(std::move(differences)) } }) },
                                                              { "CharProcs", Documents::createDictionaryObject(std::move(procedures)) },
                                                              { "Resources", Documents::createDictionaryObject({ { "ProcSet", Documents::createArrayObject({ pdf::PDFObject::createName("PDF") }) } }) },
                                                              { "ToUnicode", Documents::addStreamObject(builder, Documents::DictionaryEntries(), toUnicode) } });
    return Documents::addObject(builder, std::move(font));
}

pdf::PDFDocument AppMcpEditDocsTest::createFixtureDocument()
{
    pdf::PDFDocumentBuilder builder;
    const QRectF mediaBox(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE);
    const pdf::PDFObjectReference page1 = builder.appendPage(mediaBox);
    const pdf::PDFObjectReference page2 = builder.appendPage(mediaBox);
    const pdf::PDFObjectReference page3 = builder.appendPage(mediaBox);

    // Page 1: the text, the square, the image
    const QByteArray imageData("\xFF\x00\x00" "\x00\xFF\x00" "\x00\x00\xFF" "\xFF\xFF\xFF", 12);
    pdf::PDFObject image = Documents::addStreamObject(&builder, { { "Type", pdf::PDFObject::createName("XObject") },
                                                                  { "Subtype", pdf::PDFObject::createName("Image") },
                                                                  { "Width", pdf::PDFObject::createInteger(2) },
                                                                  { "Height", pdf::PDFObject::createInteger(2) },
                                                                  { "ColorSpace", pdf::PDFObject::createName("DeviceRGB") },
                                                                  { "BitsPerComponent", pdf::PDFObject::createInteger(8) } },
                                                      imageData);
    pdf::PDFObject content1 = Documents::addStreamObject(&builder, Documents::DictionaryEntries(),
                                                         QByteArray("/H1 << /MCID 0 >> BDC\nBT /T1 24 Tf 20 150 Td (Alpha) Tj ET\nEMC\n"
                                                                    "/P << /MCID 1 >> BDC\n1 0 0 rg 10 10 50 50 re f\nEMC\n"
                                                                    "q 40 0 0 40 120 20 cm /Im1 Do Q\n"));
    pdf::PDFObject resources1 = Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "T1", createType3Font(&builder) } }) },
                                                                    { "XObject", Documents::createDictionaryObject({ { "Im1", image } }) } });
    builder.mergeTo(page1, Documents::createDictionaryObject({ { "Resources", std::move(resources1) }, { "Contents", std::move(content1) }, { "StructParents", pdf::PDFObject::createInteger(0) } }));

    // Page 2: the square of the layer "Notes"
    pdf::PDFObject layer = Documents::addObject(&builder, Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("OCG") }, { "Name", pdf::PDFObject::createString("Notes") } }));
    pdf::PDFObject content2 = Documents::addStreamObject(&builder, Documents::DictionaryEntries(), QByteArray("/OC /L1 BDC\n0 0 1 rg 30 30 40 40 re f\nEMC\n"));
    builder.mergeTo(page2, Documents::createDictionaryObject({ { "Resources", Documents::createDictionaryObject({ { "Properties", Documents::createDictionaryObject({ { "L1", layer } }) } }) },
                                                               { "Contents", std::move(content2) } }));

    // Page 3: empty
    builder.mergeTo(page3, Documents::createDictionaryObject({ { "Resources", Documents::createDictionaryObject({ }) },
                                                               { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), QByteArray()) } }));

    // The structure tree: the objects refer to each other, the references first
    const pdf::PDFObject page1Object = pdf::PDFObject::createReference(page1);
    const pdf::PDFObject root = pdf::PDFObject::createReference(builder.addObject(pdf::PDFObject()));
    const pdf::PDFObject documentElement = pdf::PDFObject::createReference(builder.addObject(pdf::PDFObject()));
    const pdf::PDFObject headingElement = pdf::PDFObject::createReference(builder.addObject(pdf::PDFObject()));
    const pdf::PDFObject paragraphElement = pdf::PDFObject::createReference(builder.addObject(pdf::PDFObject()));
    pdf::PDFObject parentTree = Documents::addObject(&builder, Documents::createDictionaryObject({ { "Nums", Documents::createArrayObject({ pdf::PDFObject::createInteger(0),
                                                                                                                                             Documents::createArrayObject({ headingElement, paragraphElement }) }) } }));
    builder.setObject(root.getReference(), Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructTreeRoot") },
                                                                               { "K", Documents::createArrayObject({ documentElement }) },
                                                                               { "ParentTree", std::move(parentTree) },
                                                                               { "ParentTreeNextKey", pdf::PDFObject::createInteger(1) } }));
    builder.setObject(documentElement.getReference(), Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") },
                                                                                          { "S", pdf::PDFObject::createName("Document") },
                                                                                          { "P", root },
                                                                                          { "K", Documents::createArrayObject({ headingElement, paragraphElement }) } }));
    builder.setObject(headingElement.getReference(), Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") },
                                                                                         { "S", pdf::PDFObject::createName("H1") },
                                                                                         { "P", documentElement },
                                                                                         { "Pg", page1Object },
                                                                                         { "K", pdf::PDFObject::createInteger(0) } }));
    builder.setObject(paragraphElement.getReference(), Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") },
                                                                                           { "S", pdf::PDFObject::createName("P") },
                                                                                           { "P", documentElement },
                                                                                           { "Pg", page1Object },
                                                                                           { "K", pdf::PDFObject::createInteger(1) } }));

    builder.mergeTo(builder.getCatalogReference(),
                    Documents::createDictionaryObject({ { "OCProperties", Documents::createDictionaryObject({ { "OCGs", Documents::createArrayObject({ layer }) },
                                                                                                             { "D", Documents::createDictionaryObject({ { "Order", Documents::createArrayObject({ layer }) },
                                                                                                                                                        { "ON", Documents::createArrayObject({ layer }) } }) } }) },
                                                        { "MarkInfo", Documents::createDictionaryObject({ { "Marked", pdf::PDFObject::createBool(true) } }) },
                                                        { "Lang", pdf::PDFObject::createString("en-US") },
                                                        { "StructTreeRoot", root } }));
    return builder.build();
}

pdf::PDFDocument AppMcpEditDocsTest::createLayerPagesDocument(int pageCount, int layerCount)
{
    // The layers "Notes", "Notes 2", ...; the page i draws a square in the layer i mod layerCount
    pdf::PDFDocumentBuilder builder;
    std::vector<pdf::PDFObject> layers;
    for (int i = 0; i < layerCount; ++i)
    {
        const QByteArray name = i == 0 ? QByteArray("Notes") : QByteArray("Notes ") + QByteArray::number(i + 1);
        layers.push_back(Documents::addObject(&builder, Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("OCG") }, { "Name", pdf::PDFObject::createString(name) } })));
    }
    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Resources", Documents::createDictionaryObject({ { "Properties", Documents::createDictionaryObject({ { "L1", layers[size_t(i % layerCount)] } }) } }) },
                                                                  { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), QByteArray("/OC /L1 BDC 0 0 10 10 re f EMC\n")) } }));
    }
    builder.mergeTo(builder.getCatalogReference(),
                    Documents::createDictionaryObject({ { "OCProperties", Documents::createDictionaryObject({ { "OCGs", Documents::createArrayObject(layers) },
                                                                                                             { "D", Documents::createDictionaryObject({ { "Order", Documents::createArrayObject(layers) } }) } }) } }));
    return builder.build();
}

QByteArray AppMcpEditDocsTest::createPng()
{
    QImage image(2, 2, QImage::Format_RGB32);
    image.setPixel(0, 0, qRgb(255, 0, 0));
    image.setPixel(1, 0, qRgb(0, 255, 0));
    image.setPixel(0, 1, qRgb(0, 0, 255));
    image.setPixel(1, 1, qRgb(255, 255, 255));

    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

// ---------------------------------------------------------------------------------------------------------------------
//  edit.md
// ---------------------------------------------------------------------------------------------------------------------

QString AppMcpEditDocsTest::getReference()
{
    const pdf::PDFMcpResourceDefinition* resource = pdf::PDFAppMcpContent::findStaticResource(QStringLiteral("pdf4qt://docs/tools/edit.md"));
    return resource ? QString::fromUtf8(resource->content) : QString();
}

QString AppMcpEditDocsTest::getSubsection(const QString& markdown, const QString& title)
{
    const QString heading = QStringLiteral("\n### ") + title + QLatin1Char('\n');
    const qsizetype start = markdown.indexOf(heading);
    if (start < 0)
    {
        return QString();
    }

    const qsizetype bodyStart = start + heading.size();
    static const QRegularExpression nextHeading(QStringLiteral("\n#{1,3} "));
    const QRegularExpressionMatch match = nextHeading.match(markdown, bodyStart);
    const qsizetype end = match.hasMatch() ? match.capturedStart() : markdown.size();
    return markdown.mid(bodyStart, end - bodyStart);
}

QString AppMcpEditDocsTest::getSection(const QString& markdown, const QString& title)
{
    const QString heading = QStringLiteral("\n## ") + title + QLatin1Char('\n');
    const qsizetype start = markdown.indexOf(heading);
    if (start < 0)
    {
        return QString();
    }

    const qsizetype bodyStart = start + heading.size();
    static const QRegularExpression nextHeading(QStringLiteral("\n#{1,2} "));
    const QRegularExpressionMatch match = nextHeading.match(markdown, bodyStart);
    const qsizetype end = match.hasMatch() ? match.capturedStart() : markdown.size();
    return markdown.mid(bodyStart, end - bodyStart);
}

std::vector<AppMcpEditDocsTest::OperationRow> AppMcpEditDocsTest::getOperationRows(const QString& markdown, QString* errorText)
{
    // The section "### Operations" with its subsections "#### ..." (getSubsection ends at a heading of the levels
    // 1 - 3 only)
    const QString section = getSubsection(markdown, QStringLiteral("Operations"));
    static const QRegularExpression optionalKey(QStringLiteral("^\\[`([A-Za-z]+)`\\]$"));
    static const QRegularExpression requiredKeys(QStringLiteral("^`[A-Za-z]+`( or `[A-Za-z]+`)*$"));
    static const QRegularExpression keyInCode(QStringLiteral("`([A-Za-z]+)`"));

    std::vector<OperationRow> rows;
    bool isOperationTable = false;
    for (const QString& line : section.split(QLatin1Char('\n')))
    {
        if (line == QStringLiteral("| Type | Keys | What it does |"))
        {
            isOperationTable = true;
            continue;
        }
        if (!line.startsWith(QLatin1Char('|')))
        {
            isOperationTable = false;
            continue;
        }
        if (!isOperationTable || line.startsWith(QStringLiteral("| ---")))
        {
            continue;
        }

        const QStringList cells = line.mid(2, line.size() - 4).split(QStringLiteral(" | "));
        if (cells.size() != 3 || !cells[0].startsWith(QLatin1Char('`')) || !cells[0].endsWith(QLatin1Char('`')))
        {
            *errorText = QStringLiteral("A row of a table of the operations is not | `type` | keys | text |: ") + line;
            return { };
        }

        OperationRow row;
        row.type = cells[0].mid(1, cells[0].size() - 2);
        for (const QString& token : cells[1].split(QStringLiteral(", ")))
        {
            const QRegularExpressionMatch optional = optionalKey.match(token);
            if (optional.hasMatch())
            {
                row.optional << optional.captured(1);
                continue;
            }
            if (!requiredKeys.match(token).hasMatch())
            {
                *errorText = QStringLiteral("The key token \"%1\" of the operation %2 is neither `key`, [`key`] nor `a` or `b`.").arg(token, row.type);
                return { };
            }

            QStringList alternatives;
            QRegularExpressionMatchIterator iterator = keyInCode.globalMatch(token);
            while (iterator.hasNext())
            {
                alternatives << iterator.next().captured(1);
            }
            row.required.push_back(alternatives);
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<pdf::PDFAppMcpDocumentedCall> AppMcpEditDocsTest::getCalls(const QString& markdown)
{
    std::vector<pdf::PDFAppMcpDocumentedCall> calls;
    for (pdf::PDFAppMcpDocumentedCall& call : pdf::PDFAppMcpContent::extractCalls(markdown))
    {
        calls.push_back(std::move(call));
    }
    return calls;
}

QStringList AppMcpEditDocsTest::getQuotedTexts(const QString& markdown)
{
    // The first cell of a row: "| \"<text>\" | ..." (more texts of one row are separated by " / ")
    static const QRegularExpression quoted(QStringLiteral("\"([^\"]+)\""));
    QStringList texts;
    for (const QString& line : markdown.split(QLatin1Char('\n')))
    {
        if (!line.startsWith(QStringLiteral("| \"")))
        {
            continue;
        }

        const QString firstCell = line.mid(2).section(QStringLiteral(" | "), 0, 0);
        QRegularExpressionMatchIterator iterator = quoted.globalMatch(firstCell);
        while (iterator.hasNext())
        {
            texts << iterator.next().captured(1);
        }
    }
    return texts;
}

bool AppMcpEditDocsTest::matchesQuoted(const QString& quoted, const QString& produced)
{
    qsizetype position = 0;
    for (const QString& part : quoted.split(QChar(0x2026)))
    {
        const QString trimmed = part.trimmed();
        if (trimmed.isEmpty())
        {
            continue;
        }

        const qsizetype found = produced.indexOf(trimmed, position);
        if (found < 0)
        {
            return false;
        }
        position = found + trimmed.size();
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Runs
// ---------------------------------------------------------------------------------------------------------------------

pdf::PDFMcpSchema AppMcpEditDocsTest::getInputSchema()
{
    return pdf::PDFAppMcpCatalogTools::createInputSchema(pdf::PDFDocumentToolCategory::Edit, pdf::PDFAppMcpPermissions::createAll(pdf::PDFAppMcpPermission::Allow)).value_or(pdf::PDFMcpSchema());
}

pdf::PDFAppMcpToolSpec AppMcpEditDocsTest::getSpec()
{
    return pdf::PDFAppMcpCatalogTools::createToolSpec(pdf::PDFDocumentToolCategory::Edit).value_or(pdf::PDFAppMcpToolSpec());
}

AppMcpEditDocsTest::CallRun AppMcpEditDocsTest::runCall(const pdf::PDFDocument& document, const QJsonObject& arguments, const std::vector<QByteArray>& images)
{
    CallRun run;
    const pdf::PDFDocumentToolContent tool;
    const QVariantMap given = arguments.value(QStringLiteral("content")).toObject().toVariantMap();
    QStringList errors;
    for (const pdf::PDFDocumentToolParameterError& error : tool.checkGivenParameters(given))
    {
        errors << error.message;
    }
    run.parameterErrors = errors.join(QLatin1Char('\n'));

    pdf::PDFDocumentToolContext context = pdf::PDFDocumentToolContext::create(
        pdf::PDFDocumentToolInputDocument::create(pdf::PDFDocumentPointer(new pdf::PDFDocument(document)), QByteArray(), QString(), true));
    for (const QByteArray& image : images)
    {
        pdf::PDFDocumentToolInputImage input;
        input.data = image;
        input.format = "png";
        input.fileName = QStringLiteral("logo.png");
        context.images.push_back(std::move(input));
    }
    run.result = tool.run(context, given, nullptr, nullptr);
    return run;
}

pdf::PDFDocumentToolResult AppMcpEditDocsTest::runScript(const pdf::PDFDocument& document, const QString& script)
{
    const QJsonObject content({ { QStringLiteral("mode"), QStringLiteral("apply") }, { QStringLiteral("operations"), script } });
    return runCall(document, QJsonObject({ { QStringLiteral("action"), QStringLiteral("content") }, { QStringLiteral("content"), content } }), { }).result;
}

QMap<QString, QString> AppMcpEditDocsTest::getRevisions(const pdf::PDFDocument& document, QString* errorText)
{
    QMap<QString, QString> revisions;
    const auto list = [&document](QJsonObject content)
    {
        content.insert(QStringLiteral("mode"), QStringLiteral("list"));
        return runCall(document, QJsonObject({ { QStringLiteral("action"), QStringLiteral("content") }, { QStringLiteral("content"), content } }), { }).result;
    };

    const pdf::PDFDocumentToolResult pages = list(QJsonObject({ { QStringLiteral("pages"), QJsonObject({ { QStringLiteral("pages"), QStringLiteral("1-3") } }) } }));
    for (const QJsonValue& page : pages.data.value(QStringLiteral("pages")).toArray())
    {
        revisions.insert(QStringLiteral("<revision of page %1 from list>").arg(page.toObject().value(QStringLiteral("page")).toInt()), page.toObject().value(QStringLiteral("revision")).toString());
    }

    const pdf::PDFDocumentToolResult layers = list(QJsonObject({ { QStringLiteral("section"), QStringLiteral("layers") } }));
    revisions.insert(QStringLiteral("<revision of the layers from list>"), layers.data.value(QStringLiteral("layers")).toObject().value(QStringLiteral("revision")).toString());

    const pdf::PDFDocumentToolResult structure = list(QJsonObject({ { QStringLiteral("section"), QStringLiteral("structure") } }));
    revisions.insert(QStringLiteral("<revision of the tags from list>"), structure.data.value(QStringLiteral("structure")).toObject().value(QStringLiteral("revision")).toString());

    for (auto it = revisions.cbegin(); it != revisions.cend(); ++it)
    {
        if (it.value().isEmpty())
        {
            *errorText = QStringLiteral("The mode list gave no value for %1 (pages: %2; layers: %3; structure: %4)").arg(it.key(), pages.message, layers.message, structure.message);
        }
    }
    if (revisions.size() != 5)
    {
        *errorText = QStringLiteral("The mode list gave %1 revisions, 5 expected (pages: %2)").arg(revisions.size()).arg(pages.message);
    }
    return revisions;
}

void AppMcpEditDocsTest::collectStrings(const QJsonValue& value, QStringList* strings)
{
    if (value.isString())
    {
        *strings << value.toString();
    }
    else if (value.isArray())
    {
        for (const QJsonValue& item : value.toArray())
        {
            collectStrings(item, strings);
        }
    }
    else if (value.isObject())
    {
        const QJsonObject object = value.toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it)
        {
            collectStrings(it.value(), strings);
        }
    }
}

QString AppMcpEditDocsTest::getResultTexts(const pdf::PDFDocumentToolResult& result)
{
    QStringList strings = { result.message };
    collectStrings(result.data, &strings);
    return strings.join(QLatin1Char('\n'));
}

void AppMcpEditDocsTest::collectKeys(const QJsonValue& value, std::set<QString>* keys)
{
    if (value.isArray())
    {
        for (const QJsonValue& item : value.toArray())
        {
            collectKeys(item, keys);
        }
    }
    else if (value.isObject())
    {
        const QJsonObject object = value.toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it)
        {
            keys->insert(it.key());
            collectKeys(it.value(), keys);
        }
    }
}

std::unique_ptr<pdf::PDFContentEditSession> AppMcpEditDocsTest::createSession(const pdf::PDFDocument& document)
{
    std::unique_ptr<pdf::PDFContentEditSession> session = std::make_unique<pdf::PDFContentEditSession>(pdf::PDFDocumentPointer(new pdf::PDFDocument(document)), nullptr, nullptr);
    for (pdf::PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QString errorText;
        if (!session->loadContainer(session->getPageKey(pageIndex), nullptr, &errorText))
        {
            return nullptr;
        }
    }
    if (!session->loadLayers(nullptr) || !session->loadStructure(nullptr))
    {
        return nullptr;
    }
    session->setScriptFiles({ createPng() });
    return session;
}

std::map<QString, QJsonObject> AppMcpEditDocsTest::getMinimalOperations(const pdf::PDFContentEditSession* session)
{
    // The objects of the fixture by their kind (the first of each kind in the order of the pages and of the tree)
    QString text;
    QString square;
    QString image;
    QString group;
    QString layerSquare;
    for (pdf::PDFInteger pageIndex = 0; pageIndex < 2; ++pageIndex)
    {
        const pdf::PDFContentContainerPointer container = session->getContainer(session->getPageKey(pageIndex));
        std::vector<std::pair<pdf::PDFContentNodePointer, int>> stack = { { container->getRoot(), 0 } };
        while (!stack.empty())
        {
            const auto [node, depth] = stack.back();
            stack.pop_back();
            const QString id = QStringLiteral("p%1:%2").arg(pageIndex + 1).arg(node->getId().value);
            switch (node->getKind())
            {
                case pdf::PDFContentNodeKind::TextObject:
                    text = text.isEmpty() ? id : text;
                    break;
                case pdf::PDFContentNodeKind::Path:
                    (pageIndex == 0 ? square : layerSquare) = (pageIndex == 0 ? square : layerSquare).isEmpty() ? id : (pageIndex == 0 ? square : layerSquare);
                    break;
                case pdf::PDFContentNodeKind::Image:
                    image = image.isEmpty() ? id : image;
                    break;
                case pdf::PDFContentNodeKind::Group:
                    group = group.isEmpty() ? id : group;
                    break;
                default:
                    break;
            }
            if (depth < 16)
            {
                for (auto it = node->getChildren().crbegin(); it != node->getChildren().crend(); ++it)
                {
                    stack.emplace_back(*it, depth + 1);
                }
            }
        }
    }

    const QString layer = session->getLayers()->getLayerText(session->getLayers()->getLayers().front().reference);
    QString heading;
    QString paragraph;
    for (const pdf::PDFContentStructureElement& element : session->getStructure()->getElements())
    {
        if (element.type == "H1")
        {
            heading = session->getStructure()->getElementText(element.id);
        }
        if (element.type == "P")
        {
            paragraph = session->getStructure()->getElementText(element.id);
        }
    }

    const QJsonArray ids({ square });
    const QJsonArray identity({ 1, 0, 0, 1, 0, 0 });
    // An array of one array is built by append: QJsonArray({ array }) would copy the inner array
    QJsonArray rectangle;
    rectangle.append(QJsonArray({ QStringLiteral("re"), 100, 100, 20, 20 }));
    QJsonArray moveMatrices;
    moveMatrices.append(QJsonArray({ 1, 0, 0, 1, 5, 0 }));
    QJsonArray identityMatrices;
    identityMatrices.append(identity);
    const QJsonObject shading({ { QStringLiteral("type"), QStringLiteral("axial") },
                                { QStringLiteral("coords"), QJsonArray({ 10, 10, 60, 10 }) },
                                { QStringLiteral("stops"), QJsonArray({ QJsonObject({ { QStringLiteral("offset"), 0 }, { QStringLiteral("color"), QJsonArray({ 1, 0, 0 }) } }),
                                                                        QJsonObject({ { QStringLiteral("offset"), 1 }, { QStringLiteral("color"), QJsonArray({ 0, 0, 1 }) } }) }) } });

    return {
        { QStringLiteral("delete"), QJsonObject({ { QStringLiteral("ids"), ids } }) },
        { QStringLiteral("transform"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("matrix"), QJsonArray({ 1, 0, 0, 1, 5, 0 }) } }) },
        { QStringLiteral("transform_each"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("matrices"), moveMatrices } }) },
        { QStringLiteral("reorder"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("parent"), QStringLiteral("p1:1") } }) },
        { QStringLiteral("copy"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("parent"), QStringLiteral("p1:1") } }) },
        { QStringLiteral("set_appearance"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("fill"), QStringLiteral("#00ff00") } }) },
        { QStringLiteral("set_transparency"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("fillAlpha"), 0.5 } }) },
        { QStringLiteral("group"), QJsonObject({ { QStringLiteral("ids"), ids } }) },
        { QStringLiteral("ungroup"), QJsonObject({ { QStringLiteral("id"), group } }) },
        { QStringLiteral("clear_page"), QJsonObject({ { QStringLiteral("page"), 3 } }) },
        { QStringLiteral("align"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("operation"), QStringLiteral("left") }, { QStringLiteral("matrices"), identityMatrices } }) },
        { QStringLiteral("distribute"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("operation"), QStringLiteral("row") }, { QStringLiteral("matrices"), identityMatrices } }) },
        { QStringLiteral("match_size"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("operation"), QStringLiteral("width") }, { QStringLiteral("matrices"), identityMatrices } }) },
        { QStringLiteral("add_text"), QJsonObject({ { QStringLiteral("parent"), QStringLiteral("p1:1") }, { QStringLiteral("x"), 20 }, { QStringLiteral("y"), 100 }, { QStringLiteral("text"), QStringLiteral("Beta") } }) },
        { QStringLiteral("set_text"), QJsonObject({ { QStringLiteral("id"), text }, { QStringLiteral("text"), QStringLiteral("Aha") } }) },
        { QStringLiteral("replace_text"), QJsonObject({ { QStringLiteral("id"), text }, { QStringLiteral("first"), 0 }, { QStringLiteral("text"), QStringLiteral("A") } }) },
        { QStringLiteral("replace_text_parts"), QJsonObject({ { QStringLiteral("id"), text }, { QStringLiteral("parts"), QJsonArray({ QJsonObject({ { QStringLiteral("first"), 0 }, { QStringLiteral("count"), 1 }, { QStringLiteral("text"), QStringLiteral("a") } }) }) } }) },
        { QStringLiteral("join_lines"), QJsonObject({ { QStringLiteral("id"), text }, { QStringLiteral("position"), 0 } }) },
        { QStringLiteral("set_text_properties"), QJsonObject({ { QStringLiteral("id"), text }, { QStringLiteral("first"), 0 }, { QStringLiteral("count"), 5 } }) },
        { QStringLiteral("merge_texts"), QJsonObject({ { QStringLiteral("ids"), QJsonArray({ text }) } }) },
        { QStringLiteral("split_text"), QJsonObject({ { QStringLiteral("id"), text }, { QStringLiteral("position"), 2 } }) },
        { QStringLiteral("convert_text_to_paths"), QJsonObject({ { QStringLiteral("ids"), QJsonArray({ text }) } }) },
        { QStringLiteral("set_glyph_unicode"), QJsonObject({ { QStringLiteral("id"), text }, { QStringLiteral("item"), 0 }, { QStringLiteral("unicode"), QStringLiteral("A") } }) },
        { QStringLiteral("add_path"), QJsonObject({ { QStringLiteral("parent"), QStringLiteral("p1:1") }, { QStringLiteral("path"), rectangle } }) },
        { QStringLiteral("edit_path"), QJsonObject({ { QStringLiteral("id"), square }, { QStringLiteral("path"), rectangle } }) },
        { QStringLiteral("make_clipping_group"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("path"), rectangle } }) },
        { QStringLiteral("release_clipping_group"), QJsonObject({ { QStringLiteral("id"), group } }) },
        { QStringLiteral("path_operation"), QJsonObject({ { QStringLiteral("id"), square }, { QStringLiteral("ids"), QJsonArray({ layerSquare }) }, { QStringLiteral("operation"), QStringLiteral("unite") } }) },
        { QStringLiteral("add_image"), QJsonObject({ { QStringLiteral("parent"), QStringLiteral("p1:1") }, { QStringLiteral("image"), 0 }, { QStringLiteral("matrix"), QJsonArray({ 50, 0, 0, 50, 100, 100 }) } }) },
        { QStringLiteral("replace_image"), QJsonObject({ { QStringLiteral("id"), image }, { QStringLiteral("image"), 0 } }) },
        { QStringLiteral("crop_image"), QJsonObject({ { QStringLiteral("id"), image }, { QStringLiteral("rect"), QJsonObject({ { QStringLiteral("left"), 0 }, { QStringLiteral("bottom"), 0 }, { QStringLiteral("right"), 0.5 }, { QStringLiteral("top"), 0.5 } }) } }) },
        { QStringLiteral("set_image_properties"), QJsonObject({ { QStringLiteral("id"), image }, { QStringLiteral("interpolate"), true } }) },
        { QStringLiteral("set_color"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("fill"), QJsonObject({ { QStringLiteral("space"), QStringLiteral("DeviceRGB") }, { QStringLiteral("components"), QJsonArray({ 0, 0, 1 }) } }) } }) },
        { QStringLiteral("convert_color"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("space"), QStringLiteral("DeviceCMYK") } }) },
        { QStringLiteral("set_production"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("overprintFill"), true } }) },
        { QStringLiteral("set_pattern_fill"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("new"), QStringLiteral("axial") } }) },
        { QStringLiteral("edit_shading"), QJsonObject({ { QStringLiteral("id"), square }, { QStringLiteral("shading"), shading } }) },
        { QStringLiteral("make_form_unique"), QJsonObject({ { QStringLiteral("id"), square } }) },
        { QStringLiteral("set_transparency_group"), QJsonObject({ { QStringLiteral("id"), square } }) },
        { QStringLiteral("make_transparency_group"), QJsonObject({ { QStringLiteral("ids"), ids } }) },
        { QStringLiteral("add_layer"), QJsonObject({ { QStringLiteral("name"), QStringLiteral("Comments") } }) },
        { QStringLiteral("rename_layer"), QJsonObject({ { QStringLiteral("layer"), layer }, { QStringLiteral("name"), QStringLiteral("Remarks") } }) },
        { QStringLiteral("set_layer_properties"), QJsonObject({ { QStringLiteral("layer"), layer }, { QStringLiteral("on"), false } }) },
        { QStringLiteral("reorder_layer"), QJsonObject({ { QStringLiteral("layer"), layer }, { QStringLiteral("parent"), QStringLiteral("none") }, { QStringLiteral("index"), 0 } }) },
        { QStringLiteral("delete_layer"), QJsonObject({ { QStringLiteral("layer"), layer }, { QStringLiteral("content"), QStringLiteral("keep") } }) },
        { QStringLiteral("assign_layer"), QJsonObject({ { QStringLiteral("ids"), ids }, { QStringLiteral("layer"), layer } }) },
        { QStringLiteral("tag"), QJsonObject({ { QStringLiteral("ids"), QJsonArray({ image }) }, { QStringLiteral("tagType"), QStringLiteral("Figure") } }) },
        { QStringLiteral("untag"), QJsonObject({ { QStringLiteral("ids"), ids } }) },
        { QStringLiteral("mark_artifact"), QJsonObject({ { QStringLiteral("ids"), QJsonArray({ image }) } }) },
        { QStringLiteral("add_tag"), QJsonObject({ { QStringLiteral("parent"), heading }, { QStringLiteral("tagType"), QStringLiteral("Span") } }) },
        { QStringLiteral("delete_tag"), QJsonObject({ { QStringLiteral("tags"), QJsonArray({ paragraph }) } }) },
        { QStringLiteral("move_tag"), QJsonObject({ { QStringLiteral("tags"), QJsonArray({ paragraph }) }, { QStringLiteral("parent"), heading }, { QStringLiteral("index"), 0 } }) },
        { QStringLiteral("set_tag_properties"), QJsonObject({ { QStringLiteral("tags"), QJsonArray({ heading }) }, { QStringLiteral("title"), QStringLiteral("Title") } }) }
    };
}

// ---------------------------------------------------------------------------------------------------------------------
//  The rows
// ---------------------------------------------------------------------------------------------------------------------

void AppMcpEditDocsTest::initTestCase()
{
    pdf::PDFAppBuiltinTools::registerAll();
    pdf::PDFAppToolGUIContent::registerContentTools(true);
    QVERIFY(pdf::PDFAppToolGUIContent::isContentToolRegistered());
    QVERIFY(m_temporaryDirectory.isValid());

    m_document = std::make_shared<pdf::PDFDocument>(createFixtureDocument());
    QCOMPARE(m_document->getCatalog()->getPageCount(), size_t(3));

    // The generated parts of edit.md and the listings of the fixture, for the maintainers of the reference (the
    // generated tables are copied from here, the identifiers of the examples from the listings)
    const QString dumpDirectory = qEnvironmentVariable("PDF4QT_MCP_DOCS_DUMP");
    if (!dumpDirectory.isEmpty())
    {
        QDir().mkpath(dumpDirectory);
        const pdf::PDFAppMcpToolSpec spec = getSpec();
        QString text = pdf::PDFAppMcpContent::createToolSummary(spec);
        for (const pdf::PDFAppMcpActionSpec& action : spec.actions)
        {
            text += QStringLiteral("\n@@ACTION %1@@\n").arg(action.name);
            text += pdf::PDFAppMcpContent::createActionReference(spec, action);
        }

        QFile file(QDir(dumpDirectory).filePath(QStringLiteral("edit.md")));
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        file.write(text.toUtf8());
        file.close();

        const std::vector<std::pair<QString, QJsonObject>> listings = {
            { QStringLiteral("fixture-pages.json"), QJsonObject({ { QStringLiteral("mode"), QStringLiteral("list") }, { QStringLiteral("pages"), QJsonObject({ { QStringLiteral("pages"), QStringLiteral("1-3") } }) } }) },
            { QStringLiteral("fixture-layers.json"), QJsonObject({ { QStringLiteral("mode"), QStringLiteral("list") }, { QStringLiteral("section"), QStringLiteral("layers") } }) },
            { QStringLiteral("fixture-structure.json"), QJsonObject({ { QStringLiteral("mode"), QStringLiteral("list") }, { QStringLiteral("section"), QStringLiteral("structure") } }) }
        };
        for (const auto& listing : listings)
        {
            const CallRun run = runCall(*m_document, QJsonObject({ { QStringLiteral("action"), QStringLiteral("content") }, { QStringLiteral("content"), listing.second } }), { });
            QFile listingFile(QDir(dumpDirectory).filePath(listing.first));
            QVERIFY(listingFile.open(QFile::WriteOnly | QFile::Truncate));
            listingFile.write(QJsonDocument(run.result.toJson()).toJson(QJsonDocument::Indented));
        }
    }
}

void AppMcpEditDocsTest::cleanupTestCase()
{
    pdf::PDFAppToolGUIContent::registerContentTools(false);
}

void AppMcpEditDocsTest::categoryHasImplementedTool()
{
    // The premise of the reference of "edit" (contract 6): with the tools registered the category has exactly the
    // tools Edit Content and Add Page Numbers as its implemented tools, in the order of the catalog (the action
    // page-numbers is checked against its section by UnitTestsAppMcpEditPageNumbers)
    const std::vector<const pdf::PDFDocumentToolCatalogEntry*> tools = pdf::PDFAppMcpCatalogTools::getImplementedTools(pdf::PDFDocumentToolCategory::Edit);
    QCOMPARE(tools.size(), size_t(2));
    QCOMPARE(tools[0]->getId(), QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID));
    QCOMPARE(tools[1]->getId(), QString::fromLatin1(pdf::PDFDocumentToolPageNumbers::TOOL_ID));
}

void AppMcpEditDocsTest::referenceIsServedWithTool()
{
    // With the tool registered the category edit has its reference, and the index of the docs its row with the
    // summary of the first heading (the other direction - no reference without the tool - is docsLinksAndNames of
    // UnitTestsAppMcpContent)
    QVERIFY(pdf::PDFAppMcpContent::getCatalogToolNames().contains(QStringLiteral("edit")));
    const pdf::PDFMcpResourceDefinition* resource = pdf::PDFAppMcpContent::findStaticResource(QStringLiteral("pdf4qt://docs/tools/edit.md"));
    QVERIFY(resource);
    QCOMPARE(resource->mimeType, QStringLiteral("text/markdown"));

    const QString text = QString::fromUtf8(resource->content);
    QVERIFY(text.startsWith(QStringLiteral("# Tool `edit` – ")));
    const QString heading = text.section(QLatin1Char('\n'), 0, 0).mid(2);
    QCOMPARE(resource->title, heading);
    const QString summary = heading.section(QStringLiteral(" – "), 1);
    QVERIFY(!summary.isEmpty());

    const pdf::PDFMcpResourceDefinition* index = pdf::PDFAppMcpContent::findStaticResource(QStringLiteral("pdf4qt://docs/index.md"));
    QVERIFY(index);
    QVERIFY2(QString::fromUtf8(index->content).contains(QStringLiteral("| `edit` | %1 | pdf4qt://docs/tools/edit.md |\n").arg(summary)), qPrintable(summary));

    // The rows of the categories keep the order of the catalog: edit is between convert and protect
    const QString indexText = QString::fromUtf8(index->content);
    const qsizetype convert = indexText.indexOf(QStringLiteral("| `convert` |"));
    const qsizetype edit = indexText.indexOf(QStringLiteral("| `edit` |"));
    const qsizetype protect = indexText.indexOf(QStringLiteral("| `protect` |"));
    QVERIFY(convert >= 0 && convert < edit && edit < protect);
}

void AppMcpEditDocsTest::generatedPartsMatch()
{
    // The generated summary and the generated reference of the action are in the file byte for byte (served with LF;
    // PDF4QT_MCP_DOCS_DUMP writes them)
    const QString text = getReference();
    QVERIFY(!text.isEmpty());
    const pdf::PDFAppMcpToolSpec spec = getSpec();
    QCOMPARE(spec.name, QStringLiteral("edit"));
    QCOMPARE(spec.actions.size(), size_t(2));
    QCOMPARE(spec.actions[0].name, QStringLiteral("content"));
    QCOMPARE(spec.actions[1].name, QStringLiteral("page-numbers"));
    QVERIFY2(text.contains(pdf::PDFAppMcpContent::createToolSummary(spec)), "docs/tools/edit.md: the generated summary differs, update it (PDF4QT_MCP_DOCS_DUMP)");
    for (const pdf::PDFAppMcpActionSpec& action : spec.actions)
    {
        QVERIFY2(text.contains(pdf::PDFAppMcpContent::createActionReference(spec, action)), qPrintable(QStringLiteral("docs/tools/edit.md: the generated reference of %1 differs, update it (PDF4QT_MCP_DOCS_DUMP)").arg(action.name)));
    }
}

void AppMcpEditDocsTest::sectionsInOrder()
{
    // Contract 6, item 3: the generated reference of the action, then the hand-written sections in this order, then
    // the errors
    const QString text = getReference();
    const QStringList headings = { QStringLiteral("\n## `edit.content`\n"),
                                   QStringLiteral("\n### Parameters of `content`\n"),
                                   QStringLiteral("\n### Result of `content`\n"),
                                   QStringLiteral("\n### How to change a page\n"),
                                   QStringLiteral("\n### The listing\n"),
                                   QStringLiteral("\n### The script\n"),
                                   QStringLiteral("\n### Operations\n"),
                                   QStringLiteral("\n### Images and fonts\n"),
                                   QStringLiteral("\n### What the user sees\n"),
                                   QStringLiteral("\n### Examples\n"),
                                   QStringLiteral("\n## `edit.page-numbers`\n"),
                                   QStringLiteral("\n### Parameters of `page-numbers`\n"),
                                   QStringLiteral("\n### Result of `page-numbers`\n"),
                                   QStringLiteral("\n### Rules of `page-numbers`\n"),
                                   QStringLiteral("\n### Examples of `page-numbers`\n"),
                                   QStringLiteral("\n## Errors\n") };
    qsizetype position = 0;
    for (const QString& heading : headings)
    {
        const qsizetype found = text.indexOf(heading);
        QVERIFY2(found >= 0, qPrintable(QStringLiteral("missing: ") + heading.trimmed()));
        QVERIFY2(text.indexOf(heading, found + 1) < 0, qPrintable(QStringLiteral("twice: ") + heading.trimmed()));
        QVERIFY2(found >= position, qPrintable(QStringLiteral("out of order: ") + heading.trimmed()));
        position = found;
    }

    // The first heading of the file is the one of the index; "## Errors" is the last section
    QVERIFY(text.startsWith(QStringLiteral("# Tool `edit` – ")));
    QVERIFY(text.indexOf(QStringLiteral("\n## "), text.indexOf(QStringLiteral("\n## Errors\n")) + 1) < 0);
}

void AppMcpEditDocsTest::operationsTableMatchesRegistry()
{
    // One row per type a script may have (contract 2: every registered type but paste), each once; paste is named only
    // in the sentence, which says that it is not available
    QString errorText;
    const std::vector<OperationRow> rows = getOperationRows(getReference(), &errorText);
    QVERIFY2(errorText.isEmpty(), qPrintable(errorText));

    std::set<QString> expected;
    for (const QByteArray& type : pdf::PDFContentCommandFactory::getTypes())
    {
        const QString name = QString::fromLatin1(type);
        if (pdf::PDFContentMcp::isScriptOperation(name))
        {
            expected.insert(name);
        }
    }
    QVERIFY(!expected.count(QStringLiteral("paste")));
    QVERIFY(expected.size() > 40);

    std::set<QString> listed;
    for (const OperationRow& row : rows)
    {
        QVERIFY2(listed.insert(row.type).second, qPrintable(QStringLiteral("twice: ") + row.type));
    }
    for (const QString& type : expected)
    {
        QVERIFY2(listed.count(type), qPrintable(QStringLiteral("missing in the table: ") + type));
    }
    for (const QString& type : listed)
    {
        QVERIFY2(expected.count(type), qPrintable(QStringLiteral("not an operation of a script: ") + type));
    }

    // "paste" occurs once in the file: the sentence of the operations, which says, that a script cannot have it
    const QString text = getReference();
    QCOMPARE(text.count(QStringLiteral("`paste`")), 1);
    const QString operations = getSubsection(text, QStringLiteral("Operations"));
    QVERIFY(operations.contains(QStringLiteral("`paste`")));
    const QString sentence = operations.mid(operations.lastIndexOf(QLatin1Char('.'), operations.indexOf(QStringLiteral("`paste`"))) + 1).section(QLatin1Char('.'), 0, 0);
    QVERIFY2(sentence.contains(QStringLiteral("not available")), qPrintable(sentence));
}

void AppMcpEditDocsTest::operationKeysMatchCreators()
{
    // Every row of the table against the creator of its type (PDFContentCommandFactory::fromJson over the fixture):
    // the smallest operation with the required keys of the row is read without an error, one more key "zz" is the
    // error of an unknown key (checkKeys is in force), every other key of the row is known to the creator, and an
    // operation without one of its required keys is refused
    QString errorText;
    const std::vector<OperationRow> rows = getOperationRows(getReference(), &errorText);
    QVERIFY2(errorText.isEmpty(), qPrintable(errorText));
    QVERIFY(rows.size() > 40);

    const std::unique_ptr<pdf::PDFContentEditSession> session = createSession(*m_document);
    QVERIFY(session);
    const std::map<QString, QJsonObject> minimal = getMinimalOperations(session.get());

    const auto read = [&session](const QString& type, QJsonObject object, std::vector<QString>* errors)
    {
        object.insert(QStringLiteral("type"), type);
        return pdf::PDFContentCommandFactory::fromJson(object, session.get(), QStringLiteral("operations.items[0]"), errors);
    };
    const auto unknownKeyText = [](const QString& key) { return QStringLiteral("The operation has an unknown key “%1”.").arg(key); };
    const auto join = [](const std::vector<QString>& errors) { return QStringList(errors.cbegin(), errors.cend()).join(QStringLiteral("; ")); };

    for (const OperationRow& row : rows)
    {
        const auto it = minimal.find(row.type);
        QVERIFY2(it != minimal.cend(), qPrintable(QStringLiteral("The test has no operation of the type ") + row.type));
        const QJsonObject& operation = it->second;

        // The keys of the smallest operation are keys of the row: one of each required token, the rest optional
        QStringList rowKeys = row.optional;
        for (const QStringList& alternatives : row.required)
        {
            int given = 0;
            for (const QString& key : alternatives)
            {
                given += operation.contains(key) ? 1 : 0;
            }
            QVERIFY2(given == 1, qPrintable(QStringLiteral("%1: one of %2").arg(row.type, alternatives.join(QStringLiteral(", ")))));
            rowKeys << alternatives;
        }
        for (auto key = operation.constBegin(); key != operation.constEnd(); ++key)
        {
            QVERIFY2(rowKeys.contains(key.key()), qPrintable(QStringLiteral("%1: the key %2 of the test is not in the row").arg(row.type, key.key())));
        }

        // Read without an error
        std::vector<QString> errors;
        QVERIFY2(read(row.type, operation, &errors) && errors.empty(), qPrintable(row.type + QStringLiteral(": ") + join(errors)));

        // An extra key is refused by its name
        errors.clear();
        QJsonObject extra = operation;
        extra.insert(QStringLiteral("zz"), 1);
        QVERIFY2(!read(row.type, extra, &errors), qPrintable(row.type));
        QVERIFY2(join(errors).contains(unknownKeyText(QStringLiteral("zz"))), qPrintable(row.type + QStringLiteral(": ") + join(errors)));

        // Every key of the row is a key of the creator: added with null it is never the unknown key
        for (const QString& key : rowKeys)
        {
            if (operation.contains(key))
            {
                continue;
            }
            errors.clear();
            QJsonObject withKey = operation;
            withKey.insert(key, QJsonValue());
            read(row.type, withKey, &errors);
            QVERIFY2(!join(errors).contains(unknownKeyText(key)), qPrintable(QStringLiteral("%1: the creator does not take %2").arg(row.type, key)));
        }

        // Without a required key the operation is refused
        for (const QStringList& alternatives : row.required)
        {
            for (const QString& key : alternatives)
            {
                if (!operation.contains(key))
                {
                    continue;
                }
                errors.clear();
                QJsonObject without = operation;
                without.remove(key);
                QVERIFY2(!read(row.type, without, &errors), qPrintable(QStringLiteral("%1: accepted without %2").arg(row.type, key)));
            }
        }
    }
}

void AppMcpEditDocsTest::examplesValidate()
{
    // Every call of the file validates against the input schema of edit (the rule of examplesValidate of
    // UnitTestsAppMcpContent); at least two calls of the mode list and eight of the mode apply. A call of the action
    // page-numbers is one of its section (its calls run in UnitTestsAppMcpEditPageNumbers, documentExamplesRun)
    const std::vector<pdf::PDFAppMcpDocumentedCall> calls = getCalls(getReference());
    const pdf::PDFMcpSchema schema = getInputSchema();
    const QString reference = getReference();
    const int pageNumbersLine = int(reference.left(reference.indexOf(QStringLiteral("\n## `edit.page-numbers`\n")) + 1).count(QLatin1Char('\n'))) + 1;
    const int errorsLine = int(reference.left(reference.indexOf(QStringLiteral("\n## Errors\n")) + 1).count(QLatin1Char('\n'))) + 1;
    QVERIFY(pageNumbersLine > 1 && pageNumbersLine < errorsLine);
    int listCalls = 0;
    int applyCalls = 0;
    for (const pdf::PDFAppMcpDocumentedCall& call : calls)
    {
        const QString context = QStringLiteral("edit.md:%1").arg(call.line);
        QVERIFY2(call.error.isEmpty(), qPrintable(context + QStringLiteral(": ") + call.error));
        QCOMPARE(call.toolName, QStringLiteral("edit"));

        QStringList errors;
        QVERIFY2(schema.validate(call.arguments, QString(), &errors), qPrintable(context + QStringLiteral(": ") + errors.join(QStringLiteral("; "))));
        if (call.arguments.value(QStringLiteral("action")).toString() == QStringLiteral("page-numbers"))
        {
            // In the section of the action, before the errors
            QVERIFY2(call.line > pageNumbersLine && call.line < errorsLine, qPrintable(context));
            continue;
        }
        QCOMPARE(call.arguments.value(QStringLiteral("action")).toString(), QStringLiteral("content"));
        for (auto it = call.arguments.begin(); it != call.arguments.end(); ++it)
        {
            const QStringList common = { QStringLiteral("action"), QStringLiteral("documentId"), QStringLiteral("result"), QStringLiteral("path"), QStringLiteral("imagePaths"), QStringLiteral("content") };
            QVERIFY2(common.contains(it.key()), qPrintable(context + QStringLiteral(": ") + it.key()));
        }
        if (call.arguments.contains(QStringLiteral("documentId")))
        {
            QVERIFY2(QRegularExpression(QStringLiteral("^[A-Z2-7]{26}$")).match(call.arguments.value(QStringLiteral("documentId")).toString()).hasMatch(), qPrintable(context));
        }

        const QString mode = call.arguments.value(QStringLiteral("content")).toObject().value(QStringLiteral("mode")).toString(QStringLiteral("apply"));
        listCalls += mode == QStringLiteral("list") ? 1 : 0;
        applyCalls += mode == QStringLiteral("apply") ? 1 : 0;
    }
    QVERIFY2(listCalls >= 2, qPrintable(QString::number(listCalls)));
    QVERIFY2(applyCalls >= 8, qPrintable(QString::number(applyCalls)));
}

void AppMcpEditDocsTest::listExamplesRun()
{
    // Every call of the mode list runs against the fixture and its answer has the members of its section: pages with
    // their revision and objects, the layers or the tags with their revision and items
    int runs = 0;
    for (const pdf::PDFAppMcpDocumentedCall& call : getCalls(getReference()))
    {
        const QJsonObject content = call.arguments.value(QStringLiteral("content")).toObject();
        if (call.arguments.value(QStringLiteral("action")).toString() != QStringLiteral("content") || content.value(QStringLiteral("mode")).toString() != QStringLiteral("list"))
        {
            continue;
        }

        const QString context = QStringLiteral("edit.md:%1").arg(call.line);
        const CallRun run = runCall(*m_document, call.arguments, { });
        QVERIFY2(run.parameterErrors.isEmpty(), qPrintable(context + QStringLiteral(": ") + run.parameterErrors));
        QVERIFY2(run.result.isSuccess(), qPrintable(context + QStringLiteral(": ") + run.result.message));

        const QString section = content.value(QStringLiteral("section")).toString(QStringLiteral("pages"));
        if (section == QStringLiteral("pages"))
        {
            const QJsonArray pages = run.result.data.value(QStringLiteral("pages")).toArray();
            QVERIFY2(!pages.isEmpty(), qPrintable(context));
            for (const QJsonValue& page : pages)
            {
                QVERIFY2(QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(page.toObject().value(QStringLiteral("revision")).toString()).hasMatch(), qPrintable(context));
                QVERIFY2(page.toObject().value(QStringLiteral("objects")).isArray(), qPrintable(context));

                // The first window of a page has the fonts and the color spaces of its resources
                QVERIFY2(page.toObject().value(QStringLiteral("fonts")).isArray() && page.toObject().value(QStringLiteral("colorSpaces")).isArray(), qPrintable(context));
            }
        }
        else
        {
            const QJsonObject listed = run.result.data.value(section).toObject();
            QVERIFY2(!listed.value(QStringLiteral("revision")).toString().isEmpty(), qPrintable(context + QStringLiteral(": no revision of ") + section));
            QVERIFY2(listed.value(QStringLiteral("items")).isArray() && !listed.value(QStringLiteral("items")).toArray().isEmpty(), qPrintable(context + QStringLiteral(": no items of ") + section));
        }
        ++runs;
    }
    QVERIFY(runs >= 2);
}

void AppMcpEditDocsTest::applyExamplesRun()
{
    // Every call of the mode apply runs against the fixture with its placeholders replaced by the revisions of the
    // mode list: success, a changed document, and the changed pages the example has by its operations (worked out
    // from the fixture, in the order of the calls of the file)
    static const std::vector<std::vector<int>> expectedPages = {
        { 1 },          // move the red square up
        { 1, 3 },       // a title on page 3 and the text "Alpha" changed
        { 2 },          // a framed note on page 2 (temporary name)
        { 3 },          // the image of imagePaths on page 3
        { 1 },          // the red square in CMYK, a blue outline
        { 1, 2 },       // a new layer for the red square (page 1 written), the layer Notes hidden (page 2 draws it: its
                        // image changes without a written stream - contract 2 of pdfcontentmcp.h, pagesChangedByLayers)
        { 1 },          // the image tagged as a figure with its alternate text, the heading titled
        { 1 },          // the red square into a clipping group
    };

    QString errorText;
    const QMap<QString, QString> revisions = getRevisions(*m_document, &errorText);
    QVERIFY2(errorText.isEmpty(), qPrintable(errorText));

    QFile png(QDir(m_temporaryDirectory.path()).filePath(QStringLiteral("logo.png")));
    QVERIFY(png.open(QFile::WriteOnly));
    png.write(createPng());
    png.close();
    QVERIFY(png.open(QFile::ReadOnly));
    const QByteArray image = png.readAll();

    size_t index = 0;
    for (const pdf::PDFAppMcpDocumentedCall& call : getCalls(getReference()))
    {
        // The calls of the action page-numbers run in UnitTestsAppMcpEditPageNumbers (documentExamplesRun)
        QJsonObject content = call.arguments.value(QStringLiteral("content")).toObject();
        if (call.arguments.value(QStringLiteral("action")).toString() != QStringLiteral("content") || content.value(QStringLiteral("mode")).toString(QStringLiteral("apply")) != QStringLiteral("apply"))
        {
            continue;
        }

        const QString context = QStringLiteral("edit.md:%1").arg(call.line);
        QVERIFY2(index < expectedPages.size(), qPrintable(context + QStringLiteral(": an example without its expected pages")));

        QString script = content.value(QStringLiteral("operations")).toString();
        for (auto it = revisions.cbegin(); it != revisions.cend(); ++it)
        {
            script.replace(it.key(), it.value());
        }
        QVERIFY2(!script.contains(QStringLiteral("<revision")), qPrintable(context + QStringLiteral(": an unknown placeholder")));
        content.insert(QStringLiteral("operations"), script);

        QJsonObject arguments = call.arguments;
        arguments.insert(QStringLiteral("content"), content);
        const std::vector<QByteArray> images(size_t(call.arguments.value(QStringLiteral("imagePaths")).toArray().size()), image);
        const CallRun run = runCall(*m_document, arguments, images);
        QVERIFY2(run.parameterErrors.isEmpty(), qPrintable(context + QStringLiteral(": ") + run.parameterErrors));
        QVERIFY2(run.result.isSuccess(), qPrintable(context + QStringLiteral(": ") + getResultTexts(run.result)));
        QVERIFY2(!run.result.documents.empty(), qPrintable(context));

        QList<int> pages;
        for (const QJsonValue& page : run.result.data.value(QStringLiteral("pagesChanged")).toArray())
        {
            pages << page.toInt();
        }
        const QList<int> expected(expectedPages[index].cbegin(), expectedPages[index].cend());
        QVERIFY2(pages == expected, qPrintable(context + QStringLiteral(": pagesChanged ") + QString::fromUtf8(QJsonDocument(run.result.data.value(QStringLiteral("pagesChanged")).toArray()).toJson(QJsonDocument::Compact))));
        ++index;
    }
    QCOMPARE(index, expectedPages.size());
}

void AppMcpEditDocsTest::errorTextsAreProduced()
{
    // Every text quoted in "## Errors" of edit.md and in the rows of edit.content of errors.md is a text the code
    // gives: the core by a script, which provokes it, the bridge by the getters of PDFAppMcpContentTool
    QString errorText;
    const QMap<QString, QString> revisions = getRevisions(*m_document, &errorText);
    QVERIFY2(errorText.isEmpty(), qPrintable(errorText));
    const QString page1 = revisions.value(QStringLiteral("<revision of page 1 from list>"));
    const QString layersRevision = revisions.value(QStringLiteral("<revision of the layers from list>"));
    const QString tagsRevision = revisions.value(QStringLiteral("<revision of the tags from list>"));

    const std::unique_ptr<pdf::PDFContentEditSession> session = createSession(*m_document);
    QVERIFY(session);
    const std::map<QString, QJsonObject> minimal = getMinimalOperations(session.get());
    const QString layer = minimal.at(QStringLiteral("rename_layer")).value(QStringLiteral("layer")).toString();
    const QString heading = minimal.at(QStringLiteral("set_tag_properties")).value(QStringLiteral("tags")).toArray().first().toString();
    const QString square = minimal.at(QStringLiteral("delete")).value(QStringLiteral("ids")).toArray().first().toString();
    const QString stale = QString(64, QLatin1Char('0'));

    QStringList produced;
    const auto provoke = [this, &produced](const QString& script)
    {
        // The errors of checkGivenParameters (the bridge asks it before the run) and of the run
        const QJsonObject content({ { QStringLiteral("mode"), QStringLiteral("apply") }, { QStringLiteral("operations"), script } });
        const CallRun run = runCall(*m_document, QJsonObject({ { QStringLiteral("action"), QStringLiteral("content") }, { QStringLiteral("content"), content } }), { });
        if (!run.result.isSuccess())
        {
            produced << run.parameterErrors + QLatin1Char('\n') + getResultTexts(run.result);
        }
        return !run.result.isSuccess();
    };

    QStringList pageKeys;
    for (int page = 1; page <= pdf::PDFContentMcp::MAXIMUM_SCRIPT_PAGE_COUNT + 1; ++page)
    {
        pageKeys << QStringLiteral("\"%1\": \"%2\"").arg(page).arg(stale);
    }

    // A stale page; a stale and a missing revision of the layers and of the tags; too many pages; a page without its
    // revision; paste; a direction character in a name; an unknown key; a text too long
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {\"1\": \"%1\"}, \"items\": [{\"type\": \"delete\", \"ids\": [\"%2\"]}]}").arg(stale, square)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {\"1\": \"<revision of page 1 from list>\"}, \"items\": [{\"type\": \"delete\", \"ids\": [\"%1\"]}]}").arg(square)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {\"layers\": \"%1\"}, \"items\": [{\"type\": \"rename_layer\", \"layer\": \"%2\", \"name\": \"Remarks\"}]}").arg(stale, layer)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {}, \"items\": [{\"type\": \"rename_layer\", \"layer\": \"%1\", \"name\": \"Remarks\"}]}").arg(layer)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {\"structure\": \"%1\"}, \"items\": [{\"type\": \"set_tag_properties\", \"tags\": [\"%2\"], \"title\": \"Title\"}]}").arg(stale, heading)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {}, \"items\": [{\"type\": \"set_tag_properties\", \"tags\": [\"%1\"], \"title\": \"Title\"}]}").arg(heading)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {%1}, \"items\": [{\"type\": \"clear_page\", \"page\": 3}]}").arg(pageKeys.join(QStringLiteral(", ")))));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {}, \"items\": [{\"type\": \"delete\", \"ids\": [\"%1\"]}]}").arg(square)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {\"1\": \"%1\"}, \"items\": [{\"type\": \"paste\", \"parent\": \"p1:1\"}]}").arg(page1)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {}, \"items\": [{\"type\": \"add_layer\", \"name\": \"Notes\\u202e\"}]}")));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {\"1\": \"%1\"}, \"items\": [{\"type\": \"delete\", \"ids\": [\"%2\"], \"zz\": 1}]}").arg(page1, square)));
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {}, \"items\": [{\"type\": \"add_layer\", \"name\": \"%1\"}]}").arg(QString(pdf::PDFContentJson::MAXIMUM_TEXT_LENGTH + 1, QLatin1Char('a')))));

    // A key longer than PDFContentMcp::MAXIMUM_KEY_LENGTH; more hidden texts than one call writes (21 new layers: each
    // name is a text the pages do not show)
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {}, \"items\": [{\"type\": \"add_layer\", \"name\": \"Notes\", \"%1\": 1}]}").arg(QString(pdf::PDFContentMcp::MAXIMUM_KEY_LENGTH + 1, QLatin1Char('k')))));
    QStringList newLayers;
    for (int i = 0; i <= pdf::PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT; ++i)
    {
        newLayers << QStringLiteral("{\"type\": \"add_layer\", \"name\": \"Layer %1\"}").arg(i + 1);
    }
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {}, \"items\": [%1]}").arg(newLayers.join(QStringLiteral(", ")))));

    // A hidden text longer than the question shows whole (R35-1): a title of a tag of 1 025 characters
    QVERIFY(provoke(QStringLiteral("{\"revisions\": {\"structure\": \"%1\"}, \"items\": [{\"type\": \"set_tag_properties\", \"tags\": [\"%2\"], \"title\": \"%3\"}]}")
                        .arg(tagsRevision, heading, QString(pdf::PDFContentMcp::MAXIMUM_HIDDEN_TEXT_LENGTH + 1, QLatin1Char('t')))));
    Q_UNUSED(layersRevision);

    // More pages changed than one call may (the pages are not named by the script, the bound counts the final list of
    // the changed pages, contract 2 check 10): (a) one layer with content on 21 pages deleted with its content - the
    // text of the layer; (b) two layers with content on 11 pages each (22 pages, no layer over 20) deleted with their
    // content - the text of all pages
    for (const int layerCount : { 1, 2 })
    {
        const int pageCount = layerCount == 1 ? pdf::PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT + 1 : pdf::PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT + 2;
        const pdf::PDFDocument manyPages = createLayerPagesDocument(pageCount, layerCount);
        const pdf::PDFDocumentToolResult layers = runCall(manyPages, QJsonObject({ { QStringLiteral("action"), QStringLiteral("content") },
                                                                                   { QStringLiteral("content"), QJsonObject({ { QStringLiteral("mode"), QStringLiteral("list") },
                                                                                                                              { QStringLiteral("section"), QStringLiteral("layers") } }) } }), { }).result;
        const QJsonArray listedLayers = layers.data.value(QStringLiteral("layers")).toObject().value(QStringLiteral("items")).toArray();
        QCOMPARE(listedLayers.size(), qsizetype(layerCount));
        QStringList items;
        for (const QJsonValue& listedLayer : listedLayers)
        {
            items << QStringLiteral("{\"type\": \"delete_layer\", \"layer\": \"%1\", \"content\": \"delete\"}").arg(listedLayer.toObject().value(QStringLiteral("id")).toString());
        }
        const pdf::PDFDocumentToolResult result = runScript(manyPages, QStringLiteral("{\"revisions\": {\"layers\": \"%1\"}, \"items\": [%2]}")
                                                                           .arg(layers.data.value(QStringLiteral("layers")).toObject().value(QStringLiteral("revision")).toString(), items.join(QStringLiteral(", "))));
        QVERIFY2(!result.isSuccess(), qPrintable(getResultTexts(result)));
        const QString texts = getResultTexts(result);
        QVERIFY2(layerCount == 1 ? texts.contains(QStringLiteral("The change of the layer “Notes” changes 21 page(s)")) : texts.contains(QStringLiteral("The operations change 22 page(s)")), qPrintable(texts));
        produced << texts;
    }

    // A parameter of another section, given to the mode list (checkGivenParameters, as the bridge asks it)
    {
        const CallRun run = runCall(*m_document, QJsonObject({ { QStringLiteral("action"), QStringLiteral("content") },
                                                               { QStringLiteral("content"), QJsonObject({ { QStringLiteral("mode"), QStringLiteral("list") }, { QStringLiteral("parent"), QStringLiteral("root") } }) } }), { });
        QVERIFY(!run.parameterErrors.isEmpty());
        produced << run.parameterErrors;
    }

    // The texts of the bridge
    const pdf::PDFDocumentToolContent tool;
    const QVariantMap listParameters({ { QStringLiteral("mode"), QStringLiteral("list") } });
    produced << pdf::PDFAppMcpContentTool::checkArguments(&tool, listParameters, true, false) << pdf::PDFAppMcpContentTool::checkArguments(&tool, listParameters, false, true);
    produced << pdf::PDFAppMcpContentTool::getDocumentChangedText() << pdf::PDFAppMcpContentTool::getUnsavedWorkText() << pdf::PDFAppMcpContentTool::getWaitingRequestText()
             << pdf::PDFAppMcpContentTool::getPreviewFailedText(1) << pdf::PDFAppMcpContentTool::getToolOpenText() << pdf::PDFAppMcpContentTool::getPreviewBudgetText()
             << pdf::PDFAppMcpContentTool::getFailureText(&tool, QStringLiteral("operations.items[0].ids: …"));

    // An invalid value of the call, refused by the bridge before its files with the text of the run (R33-4)
    {
        QVariantMap normalized;
        const QVariantMap pages({ { QStringLiteral("pages"), QStringLiteral("abc") } });
        const std::vector<pdf::PDFDocumentToolParameterError> errors = pdf::PDFDocumentToolParameters::normalize(tool.getParameters(), QVariantMap({ { QStringLiteral("mode"), QStringLiteral("list") },
                                                                                                                                                     { QStringLiteral("pages"), pages } }), &normalized);
        QVERIFY(!errors.empty());
        produced << pdf::PDFAppMcpContentTool::checkParameters(&tool, errors);
    }

    const QString producedText = produced.join(QStringLiteral("\n\n"));
    const pdf::PDFMcpResourceDefinition* errors = pdf::PDFAppMcpContent::findStaticResource(QStringLiteral("pdf4qt://docs/errors.md"));
    QVERIFY(errors);

    QStringList quoted = getQuotedTexts(getSection(getReference(), QStringLiteral("Errors")));
    QVERIFY2(quoted.size() >= 12, qPrintable(QString::number(quoted.size())));
    QStringList errorsRows;
    for (const QString& line : QString::fromUtf8(errors->content).split(QLatin1Char('\n')))
    {
        if (line.contains(QStringLiteral("`edit.content`")))
        {
            errorsRows << line;
        }
    }
    const QStringList quotedOfErrors = getQuotedTexts(errorsRows.join(QLatin1Char('\n')));
    QVERIFY2(quotedOfErrors.size() >= 8, qPrintable(QString::number(quotedOfErrors.size())));
    quoted << quotedOfErrors;

    for (const QString& text : quoted)
    {
        bool isProduced = false;
        for (const QString& item : produced)
        {
            isProduced = isProduced || matchesQuoted(text, item);
        }
        QVERIFY2(isProduced, qPrintable(QStringLiteral("Not produced: \"%1\"\nProduced:\n%2").arg(text, producedText)));
    }
}

void AppMcpEditDocsTest::numbersMatchConstants()
{
    // The table of the limits of "### The script": each value is the constant of the code, a range is the range of the
    // parameter definition
    const QString script = getSubsection(getReference(), QStringLiteral("The script"));
    std::map<QString, QString> values;
    bool isLimitTable = false;
    for (const QString& line : script.split(QLatin1Char('\n')))
    {
        if (line == QStringLiteral("| Limit | Value |"))
        {
            isLimitTable = true;
            continue;
        }
        if (!line.startsWith(QLatin1Char('|')))
        {
            isLimitTable = false;
        }
        if (isLimitTable && !line.startsWith(QStringLiteral("| ---")))
        {
            const QStringList cells = line.mid(2, line.size() - 4).split(QStringLiteral(" | "));
            QVERIFY2(cells.size() == 2, qPrintable(line));
            values[cells[0]] = cells[1];
        }
    }

    const pdf::PDFDocumentToolContent tool;
    const pdf::PDFDocumentToolParameterDefinitions definitions = tool.getParameters();
    const auto range = [&definitions](const char* name)
    {
        const pdf::PDFDocumentToolParameterDefinition* definition = pdf::PDFDocumentToolParameters::find(definitions, QString::fromLatin1(name));
        return definition ? QStringLiteral("%1–%2, default %3").arg(definition->getIntegerMinimum()).arg(definition->getIntegerMaximum()).arg(definition->getDefaultValue().toLongLong()) : QString();
    };

    const std::map<QString, QString> expected = {
        { QStringLiteral("Pages a call of the mode list lists"), QString::number(pdf::PDFContentJson::MAXIMUM_LIST_PAGE_COUNT) },
        { QStringLiteral("Pages a script names in `revisions`"), QString::number(pdf::PDFContentMcp::MAXIMUM_SCRIPT_PAGE_COUNT) },
        { QStringLiteral("Pages a script changes"), QString::number(pdf::PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT) },
        { QStringLiteral("Operations of a script"), QString::number(pdf::PDFContentJson::MAXIMUM_OPERATION_COUNT) },
        { QStringLiteral("Characters of `operations`"), QString::number(pdf::PDFDocumentToolContent::MAXIMUM_OPERATIONS_LENGTH) },
        { QStringLiteral("Characters of one text of an operation"), QString::number(pdf::PDFContentTextModel::MAXIMUM_TEXT_LENGTH) },
        { QStringLiteral("Characters of a key of an operation"), QString::number(pdf::PDFContentMcp::MAXIMUM_KEY_LENGTH) },
        { QStringLiteral("Texts a script writes, which the pages do not show"), QString::number(pdf::PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT) },
        { QStringLiteral("Objects named by one operation"), QString::number(pdf::PDFContentCommand::MAXIMUM_NODES_OF_COMMAND) },
        { QStringLiteral("`depth`"), range(pdf::PDFDocumentToolContent::PARAMETER_DEPTH) },
        { QStringLiteral("`maximumObjects`"), range(pdf::PDFDocumentToolContent::PARAMETER_MAXIMUM_OBJECTS) },
        { QStringLiteral("Characters of the texts of the document in one listing"), QString::number(pdf::PDFContentJson::MAXIMUM_LIST_TEXT_LENGTH) },
        { QStringLiteral("Visible texts of `textsWritten`"), QStringLiteral("%1, each cut to %2 characters").arg(pdf::PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT).arg(pdf::PDFContentMcp::WRITTEN_TEXT_LENGTH) },
        { QStringLiteral("Characters of a text a script writes, which the pages do not show"), QString::number(pdf::PDFContentMcp::MAXIMUM_HIDDEN_TEXT_LENGTH) }
    };

    // The constants of the plan: the values the documentation was written with
    QCOMPARE(pdf::PDFContentMcp::MAXIMUM_SCRIPT_PAGE_COUNT, 20);
    QCOMPARE(pdf::PDFContentJson::MAXIMUM_OPERATION_COUNT, 500);
    QCOMPARE(pdf::PDFContentTextModel::MAXIMUM_TEXT_LENGTH, qsizetype(pdf::PDFContentJson::MAXIMUM_TEXT_LENGTH));
    QCOMPARE(range(pdf::PDFDocumentToolContent::PARAMETER_DEPTH), QStringLiteral("1–16, default 4"));
    QCOMPARE(range(pdf::PDFDocumentToolContent::PARAMETER_MAXIMUM_OBJECTS), QStringLiteral("1–2000, default 500"));

    QCOMPARE(values.size(), expected.size());
    for (const auto& item : expected)
    {
        const auto it = values.find(item.first);
        QVERIFY2(it != values.cend(), qPrintable(QStringLiteral("missing: ") + item.first));
        QVERIFY2(it->second == item.second, qPrintable(QStringLiteral("%1: %2 written, %3 in the code").arg(item.first, it->second, item.second)));
    }

    // A temporary name has at most 64 characters (a private constant of the reader of a script: the behavior is the
    // proof)
    QVERIFY(script.contains(QStringLiteral("1 to 64 characters")));
    QString errorText;
    const QMap<QString, QString> revisions = getRevisions(*m_document, &errorText);
    QVERIFY2(errorText.isEmpty(), qPrintable(errorText));
    const QString scriptText = QStringLiteral("{\"revisions\": {\"3\": \"%1\"}, \"items\": [{\"type\": \"add_path\", \"parent\": \"p3:1\", \"path\": [[\"re\", 10, 10, 20, 20]], \"fillColor\": \"#000000\", \"as\": \"%2\"}]}");
    const QString page3 = revisions.value(QStringLiteral("<revision of page 3 from list>"));
    const pdf::PDFDocumentToolResult longest = runScript(*m_document, scriptText.arg(page3, QString(64, QLatin1Char('n'))));
    QVERIFY2(longest.isSuccess(), qPrintable(getResultTexts(longest)));
    const pdf::PDFDocumentToolResult tooLong = runScript(*m_document, scriptText.arg(page3, QString(65, QLatin1Char('n'))));
    QVERIFY(!tooLong.isSuccess());
}

void AppMcpEditDocsTest::linksAndNames()
{
    // Every pdf4qt:// address of edit.md is a static resource or a template; every name in a code span, which looks
    // like a name of a parameter or of a key (camelCase, snake_case), is a name of the contract, of the protocol, a
    // type or a key of a script (the table of the operations, checked by operationKeysMatchCreators), or a key of an
    // answer of the tool to the calls of the examples
    const QString text = getReference();
    const std::vector<pdf::PDFMcpResourceTemplateDefinition> templates = pdf::PDFAppMcpContent::createStaticTemplates();
    int links = 0;
    for (const QString& link : pdf::PDFAppMcpContent::extractUris(text))
    {
        bool isKnown = pdf::PDFAppMcpContent::findStaticResource(link) != nullptr;
        for (const pdf::PDFMcpResourceTemplateDefinition& resourceTemplate : templates)
        {
            isKnown = isKnown || resourceTemplate.uriTemplate.match(link).has_value();
        }
        QVERIFY2(isKnown, qPrintable(link));
        ++links;
    }
    QVERIFY(links >= 3);

    // The names of the contracts of every tool and of the protocol
    std::set<QString> names;
    const auto collectNames = [&names](const pdf::PDFMcpSchema& schema, const auto& self) -> void
    {
        for (const QString& value : schema.getEnum())
        {
            names.insert(value);
        }
        for (const auto& property : schema.getProperties())
        {
            names.insert(property.first);
            self(property.second, self);
        }
        if (schema.getItems())
        {
            self(*schema.getItems(), self);
        }
    };
    std::vector<pdf::PDFAppMcpToolSpec> specs = pdf::PDFAppMcpToolSet::getTools();
    specs.push_back(getSpec());
    for (const pdf::PDFAppMcpToolSpec& spec : specs)
    {
        names.insert(spec.name);
        for (const auto& property : spec.commonProperties)
        {
            names.insert(property.first);
            collectNames(property.second, collectNames);
        }
        for (const pdf::PDFAppMcpActionSpec& action : spec.actions)
        {
            names.insert(action.name);
            collectNames(action.input, collectNames);
            collectNames(action.output, collectNames);
        }
    }
    for (const char* word : { "structuredContent", "isError", "progressToken", "save_copy", "denied_busy", "denied_locked", "denied_dialog", "denied_user", "denied_timeout" })
    {
        names.insert(QString::fromLatin1(word));
    }

    // The types and the keys of a script
    for (const QByteArray& type : pdf::PDFContentCommandFactory::getTypes())
    {
        names.insert(QString::fromLatin1(type));
    }
    QString errorText;
    for (const OperationRow& row : getOperationRows(text, &errorText))
    {
        for (const QStringList& alternatives : row.required)
        {
            names.insert(alternatives.cbegin(), alternatives.cend());
        }
        names.insert(row.optional.cbegin(), row.optional.cend());
    }
    QVERIFY2(errorText.isEmpty(), qPrintable(errorText));

    // The keys of the answers to the examples (a listing of every section, the data of every apply)
    QMap<QString, QString> revisions = getRevisions(*m_document, &errorText);
    QVERIFY2(errorText.isEmpty(), qPrintable(errorText));
    for (const pdf::PDFAppMcpDocumentedCall& call : getCalls(text))
    {
        if (call.arguments.value(QStringLiteral("action")).toString() != QStringLiteral("content"))
        {
            continue;
        }
        QJsonObject content = call.arguments.value(QStringLiteral("content")).toObject();
        QString script = content.value(QStringLiteral("operations")).toString();
        for (auto it = revisions.cbegin(); it != revisions.cend(); ++it)
        {
            script.replace(it.key(), it.value());
        }
        if (!script.isEmpty())
        {
            content.insert(QStringLiteral("operations"), script);
            collectKeys(QJsonDocument::fromJson(script.toUtf8()).object(), &names);
        }
        QJsonObject arguments = call.arguments;
        arguments.insert(QStringLiteral("content"), content);
        const std::vector<QByteArray> images(size_t(call.arguments.value(QStringLiteral("imagePaths")).toArray().size()), createPng());
        collectKeys(runCall(*m_document, arguments, images).result.data, &names);
    }

    // Keys of an answer, which the fixture cannot give (a read-only page, a cut list, a failed run), and the values of
    // the keys of a script, which are snake_case: each named here with the place of the code, which writes or reads it
    const std::set<QString> otherKeys = {
        QStringLiteral("pagesNotListed"),           // PDFDocumentToolContent::DATA_PAGES_NOT_LISTED
        QStringLiteral("readOnly"),                 // PDFContentJson::writePage
        QStringLiteral("nextOffset"),               // PDFContentJson::writePage, PDFContentMcp::writeLayers / writeStructure
        QStringLiteral("childCount"),               // PDFContentJson::writePage, PDFContentMcp::writeStructure
        QStringLiteral("fontsTruncated"),           // PDFContentMcp::writeFonts
        QStringLiteral("colorSpacesTruncated"),     // PDFContentMcp::writeColorSpaces
        QStringLiteral("fillPattern"),              // contract 1 of pdfcontentmcp.h, the cells of a tiling pattern
        QStringLiteral("strokePattern"),
        QStringLiteral("changedPage"),              // a failed run (contract 2, check 7)
        QStringLiteral("changedSection"),           // PDFDocumentToolContent::DATA_CHANGED_SECTION
        QStringLiteral("pageErrors"),               // PDFDocumentToolContent::DATA_PAGE_ERRORS
        QStringLiteral("operationsWithoutEffect"),  // PDFDocumentToolContent::DATA_OPERATIONS_WITHOUT_EFFECT
        QStringLiteral("formsNotWritten"),          // PDFDocumentToolContent::DATA_FORMS_NOT_WRITTEN
        QStringLiteral("fontsNotInstalled"),        // PDFDocumentToolContent::DATA_FONTS_NOT_INSTALLED
        QStringLiteral("textsWrittenCount"),        // PDFDocumentToolContent::DATA_TEXTS_WRITTEN_COUNT
        QStringLiteral("dataOmitted"),              // the bridge, PDFAppMcpContentTool::getDataOmittedNote
        QString::fromLatin1(pdf::PDFDocumentToolContent::DATA_OBJECTS_IN_HIDDEN_LAYERS),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_LAYER_NAME),     // the kinds of an item of textsWritten
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_TAG_TITLE),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_TAG_ALT),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_TAG_ACTUAL_TEXT),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_TAG_EXPANDED),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_TAG_LANG),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_TAG_TYPE),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_ARTIFACT_SUBTYPE),
        QString::fromLatin1(pdf::PDFDocumentToolContent::TEXT_KIND_GLYPH_UNICODE),
        QStringLiteral("follow_parent"),            // "mode" of reorder (PDFContentCommandJson::MODE_FOLLOW_PARENT)
        QStringLiteral("keep_layer_and_tag"),       // PDFContentCommandJson::MODE_KEEP_LAYER_AND_TAG
        QStringLiteral("marked_content"),           // the kinds of PDFContentJson::writeNodeKind
        QStringLiteral("marked_point"),
        QStringLiteral("text_run")
    };
    names.insert(otherKeys.cbegin(), otherKeys.cend());

    // The names of the section of the action page-numbers (its parameters and the keys of its data) are checked
    // against its own runs by UnitTestsAppMcpEditPageNumbers (documentNamesAreKnown)
    const QString pageNumbersSection = QStringLiteral("\n## `edit.page-numbers`\n") + getSection(text, QStringLiteral("`edit.page-numbers`"));
    QVERIFY(pageNumbersSection.size() > 1000 && text.contains(pageNumbersSection));
    const QString checkedText = QString(text).remove(pageNumbersSection);

    static const QRegularExpression code(QStringLiteral("`([^`\\n]+)`"));
    static const QRegularExpression camelOrSnake(QStringLiteral("^[a-z][a-z0-9]*([A-Z][a-zA-Z0-9]*|(_[a-z0-9]+)+)$"));
    int checked = 0;
    QRegularExpressionMatchIterator iterator = code.globalMatch(checkedText);
    while (iterator.hasNext())
    {
        const QString span = iterator.next().captured(1).trimmed();
        if (camelOrSnake.match(span).hasMatch())
        {
            QVERIFY2(names.count(span), qPrintable(QStringLiteral("edit.md: unknown name ") + span));
            ++checked;
        }
    }
    QVERIFY(checked > 50);
}

int main(int argc, char* argv[])
{
    // Child processes of the tests of two instances (AppMcpFixture::secondInstance)
    const int childResult = pdftest::AppMcpFixture::runChild(argc, argv);
    if (childResult >= 0)
    {
        return childResult;
    }

    // A new text of a script is written in a font of the system (pdfcontentmcp.h, contract 3), and the offscreen
    // platform of Qt finds no font of the system on Windows without a font folder (as tst_contenttextcommandstest)
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
    {
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR").isEmpty() ? QByteArray("C:/Windows/Fonts") : qgetenv("WINDIR") + "/Fonts");
    }
#endif

    QApplication application(argc, argv);
    application.setAttribute(Qt::AA_Use96Dpi, true);
    AppMcpEditDocsTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_appmcpeditdocstest.moc"
