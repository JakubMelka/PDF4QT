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

// Edit Content, stage E6: the tool edit.content for an assistant - the sections of the mode list, the rules of a
// script of the mode apply, the files and the fonts of a script (the contracts 1 - 3 of pdfcontentmcp.h; the rows are
// named there and in GUI_overhaul/phase2_briefs/pe6_p61a.md). Every row writes its document as PDF text by hand; the
// expected values come from those bytes and from the contracts, never from a run.

#include "pdfcatalog.h"
#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentjson.h"
#include "pdfcontentmcp.h"
#include "pdfdocument.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttool_content.h"
#include "pdfpage.h"

#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <initializer_list>
#include <set>
#include <vector>

/// The documents and the runs of the rows
class ContentMcpTestHelper
{
public:
    using Tool = pdf::PDFDocumentToolContent;

    /// A stream object: the dictionary entries and the data (/Length is added)
    static QByteArray stream(const QByteArray& entries, const QByteArray& data)
    {
        return QByteArray("<< ") + entries + " /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream";
    }

    /// A document of the objects 1, 2, ... (the object 1 is the catalog) with a cross-reference table
    static pdf::PDFDocument createDocument(const QList<QByteArray>& objects)
    {
        QByteArray data("%PDF-1.7\n");
        std::vector<qsizetype> offsets;
        for (qsizetype i = 0; i < objects.size(); ++i)
        {
            offsets.push_back(data.size());
            data += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }

        const qsizetype xref = data.size();
        data += "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
        for (const qsizetype offset : offsets)
        {
            data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
        }
        data += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";

        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        return reader.readFromBuffer(data);
    }

    /// The objects of a document of pages: 1 catalog (with \p catalogEntries), 2 the page tree, then for every page its
    /// page object (3 + 2 i) and its content (4 + 2 i); the first object after them is 3 + 2 n. A page has the
    /// resources \p resources[i] (the last one for the pages after it).
    static QList<QByteArray> pagesObjects(const QList<QByteArray>& contents, const QList<QByteArray>& resources, const QByteArray& catalogEntries)
    {
        QByteArray kids;
        for (qsizetype i = 0; i < contents.size(); ++i)
        {
            kids += QByteArray::number(3 + 2 * i) + " 0 R ";
        }

        QList<QByteArray> objects;
        objects << "<< /Type /Catalog /Pages 2 0 R " + catalogEntries + " >>";
        objects << "<< /Type /Pages /Kids [" + kids + "] /Count " + QByteArray::number(contents.size()) + " >>";
        for (qsizetype i = 0; i < contents.size(); ++i)
        {
            const QByteArray& pageResources = resources.isEmpty() ? QByteArray("<< >>") : resources[qMin(i, resources.size() - 1)];
            objects << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Resources " + pageResources + " /Contents " + QByteArray::number(4 + 2 * i) + " 0 R >>";
            objects << stream(QByteArray(), contents[i]);
        }
        return objects;
    }

    static pdf::PDFDocumentToolContext contextOf(const pdf::PDFDocument& document)
    {
        return pdf::PDFDocumentToolContext::create(pdf::PDFDocumentToolInputDocument::create(pdf::PDFDocumentPointer(new pdf::PDFDocument(document)), QByteArray(), QStringLiteral("Report.pdf"), true));
    }

    static pdf::PDFDocumentToolResult run(const pdf::PDFDocumentToolContext& context, const QVariantMap& parameters)
    {
        const Tool tool;
        return tool.run(context, parameters, nullptr, nullptr);
    }

    static QVariantMap listParameters(const QString& section, const QVariantMap& more = QVariantMap())
    {
        QVariantMap parameters = more;
        parameters.insert(QString::fromLatin1(Tool::PARAMETER_MODE), QString::fromLatin1(Tool::MODE_LIST));
        if (!section.isEmpty())
        {
            parameters.insert(QString::fromLatin1(Tool::PARAMETER_SECTION), section);
        }
        return parameters;
    }

    static QVariantMap scriptParameters(const QString& script)
    {
        QVariantMap parameters;
        parameters.insert(QString::fromLatin1(Tool::PARAMETER_MODE), QString::fromLatin1(Tool::MODE_APPLY));
        parameters.insert(QString::fromLatin1(Tool::PARAMETER_OPERATIONS), script);
        return parameters;
    }

    /// The listing of one page (section pages); the files of the context are left out (the mode list takes none)
    static QJsonObject listPage(const pdf::PDFDocumentToolContext& context, int pageNumber, const QVariantMap& more = QVariantMap())
    {
        QVariantMap parameters = more;
        parameters.insert(QStringLiteral("pages"), QString::number(pageNumber));
        pdf::PDFDocumentToolContext listContext = context;
        listContext.images.clear();
        const pdf::PDFDocumentToolResult result = run(listContext, listParameters(QString(), parameters));
        return result.isSuccess() ? result.data.value(QStringLiteral("pages")).toArray().at(0).toObject() : QJsonObject();
    }

    static QString revisionOf(const pdf::PDFDocumentToolContext& context, int pageNumber)
    {
        return listPage(context, pageNumber).value(QStringLiteral("revision")).toString();
    }

    static QString sectionRevisionOf(const pdf::PDFDocumentToolContext& context, const QString& section)
    {
        const pdf::PDFDocumentToolResult result = run(context, listParameters(section));
        return result.data.value(section).toObject().value(QStringLiteral("revision")).toString();
    }

    /// The objects of a kind of a listing, an object before the objects inside of it ("children" only)
    static QJsonArray objectsOfKind(const QJsonArray& objects, const QString& kind)
    {
        QJsonArray result;
        for (const QJsonValueConstRef value : objects)
        {
            const QJsonObject object = value.toObject();
            if (object.value(QStringLiteral("kind")).toString() == kind)
            {
                result.append(object);
            }
            for (const QJsonValueConstRef child : objectsOfKind(object.value(QStringLiteral("children")).toArray(), kind))
            {
                result.append(child);
            }
        }
        return result;
    }

    /// The identifiers of the elements of a structure listing, which are listed whole, in their order
    static QStringList elementIds(const QJsonArray& items)
    {
        QStringList ids;
        for (const QJsonValueConstRef value : items)
        {
            const QJsonObject item = value.toObject();
            if (!item.value(QStringLiteral("partial")).toBool())
            {
                ids << item.value(QStringLiteral("id")).toString();
            }
            ids << elementIds(item.value(QStringLiteral("children")).toArray());
        }
        return ids;
    }

    /// The decoded content of a page
    static QByteArray pageContent(const pdf::PDFDocument& document, size_t pageIndex)
    {
        const pdf::PDFObject& contents = document.getObject(document.getCatalog()->getPage(pageIndex)->getContents());
        if (contents.isStream())
        {
            return document.getDecodedStream(contents.getStream());
        }

        QByteArray data;
        if (contents.isArray())
        {
            for (size_t i = 0; i < contents.getArray()->getCount(); ++i)
            {
                const pdf::PDFObject& item = document.getObject(contents.getArray()->getItem(i));
                if (item.isStream())
                {
                    data += document.getDecodedStream(item.getStream()) + "\n";
                }
            }
        }
        return data;
    }

    /// A PNG of 2 x 2 pixels as a file of a run
    static pdf::PDFDocumentToolInputImage createPng()
    {
        QImage image(2, 2, QImage::Format_RGB32);
        image.fill(Qt::red);
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");

        pdf::PDFDocumentToolInputImage input;
        input.data = data;
        input.format = "png";
        input.fileName = QStringLiteral("dot.png");
        return input;
    }

    /// A page of three filled squares (no resources)
    static QByteArray threeSquares() { return QByteArray("0 0 10 10 re f 20 20 10 10 re f 40 40 10 10 re f"); }

    /// The identifiers of the paths of page 1
    static QStringList pathIds(const pdf::PDFDocumentToolContext& context, int pageNumber = 1)
    {
        QStringList ids;
        for (const QJsonValueConstRef path : objectsOfKind(listPage(context, pageNumber).value(QStringLiteral("objects")).toArray(), QStringLiteral("path")))
        {
            ids << path.toObject().value(QStringLiteral("id")).toString();
        }
        return ids;
    }

    /// The document of the structure rows: Document > (H1, P, Table > TR > TD); objects 8 (the root) ... 14
    static pdf::PDFDocument createStructureDocument(const QByteArray& paragraphEntries = QByteArray())
    {
        QList<QByteArray> objects = pagesObjects({ threeSquares(), threeSquares() }, {}, "/StructTreeRoot 7 0 R");
        objects << "<< /Type /StructTreeRoot /K [8 0 R] >>";                                         // 7
        objects << "<< /Type /StructElem /S /Document /P 7 0 R /K [9 0 R 10 0 R 11 0 R] >>";        // 8
        objects << "<< /Type /StructElem /S /H1 /P 8 0 R /Pg 3 0 R >>";                             // 9
        objects << "<< /Type /StructElem /S /P /P 8 0 R " + paragraphEntries + " >>";               // 10
        objects << "<< /Type /StructElem /S /Table /P 8 0 R /K [12 0 R] >>";                        // 11
        objects << "<< /Type /StructElem /S /TR /P 11 0 R /K [13 0 R] >>";                          // 12
        objects << "<< /Type /StructElem /S /TD /P 12 0 R >>";                                      // 13
        return createDocument(objects);
    }

    /// The document of the layer rows: A (5, on), B (6, off, locked), C (7, a sublayer of A)
    static pdf::PDFDocument createLayersDocument(const QByteArray& nameOfB = QByteArray("B"), const QByteArray& content = threeSquares())
    {
        QList<QByteArray> objects = pagesObjects({ content }, {}, "/OCProperties << /OCGs [5 0 R 6 0 R 7 0 R] /D << /ON [5 0 R 7 0 R] /OFF [6 0 R] /Locked [6 0 R] /Order [5 0 R [7 0 R] 6 0 R] >> >>");
        objects << "<< /Type /OCG /Name (A) >>";
        objects << "<< /Type /OCG /Name (" + nameOfB + ") >>";
        objects << "<< /Type /OCG /Name (C) >>";
        return createDocument(objects);
    }

    /// A page with a path filled by the colored tiling pattern /P0 (object 5), whose cell has two paths
    static pdf::PDFDocument createPatternDocument()
    {
        QList<QByteArray> objects = pagesObjects({ "/Pattern cs /P0 scn 10 10 100 100 re f" }, { "<< /Pattern << /P0 5 0 R >> >>" }, QByteArray());
        objects << stream("/Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 20 20] /XStep 20 /YStep 20 /Resources << >>", "0 0 5 5 re f 10 10 5 5 re f");
        return createDocument(objects);
    }

    /// A document of one page with the content \p content and the Type 3 font /T3 of one glyph "A" (objects 5, 6;
    /// the glyph is a filled square, so the font needs no font of the system)
    static pdf::PDFDocument createType3Document(const QByteArray& content)
    {
        QList<QByteArray> objects = pagesObjects({ content }, { "<< /Font << /T3 5 0 R >> >>" }, QByteArray());
        objects << "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 100 100] /FontMatrix [0.01 0 0 0.01 0 0] /CharProcs << /A 6 0 R >> /Encoding << /Type /Encoding /Differences [65 /A] >> /FirstChar 65 /LastChar 65 /Widths [100] /Resources << >> >>";
        objects << stream(QByteArray(), "100 0 d0 0 0 100 100 re f");
        return createDocument(objects);
    }

    /// A document of \p pageCount pages; the pages of \p layerPages (numbers from 1) draw a square in the layer A
    /// (object 3 + 2 pageCount, on, /Properties /L), the others a square without a layer
    static pdf::PDFDocument createLayerUseDocument(int pageCount, const std::set<int>& layerPages, const QByteArray& layerEntries = QByteArray())
    {
        const QByteArray layer = QByteArray::number(3 + 2 * pageCount);
        QList<QByteArray> contents;
        QList<QByteArray> resources;
        for (int i = 1; i <= pageCount; ++i)
        {
            const bool isLayer = layerPages.count(i) > 0;
            contents << (isLayer ? QByteArray("/OC /L BDC 0 0 10 10 re f EMC") : QByteArray("0 0 10 10 re f"));
            resources << (isLayer ? "<< /Properties << /L " + layer + " 0 R >> >>" : QByteArray("<< >>"));
        }
        QList<QByteArray> objects = pagesObjects(contents, resources, "/OCProperties << /OCGs [" + layer + " 0 R] /D << /ON [" + layer + " 0 R] /Order [" + layer + " 0 R] >> >>");
        objects << "<< /Type /OCG /Name (A) " + layerEntries + " >>";
        return createDocument(objects);
    }

    /// A script of the items \p items with the revisions \p revisions (the text of the object of "revisions")
    static QString script(const QString& revisions, const QStringList& items)
    {
        return QStringLiteral("{\"revisions\":{%1},\"items\":[%2]}").arg(revisions, items.join(QLatin1Char(',')));
    }

    /// The text objects of page 1 of a listing (their identifiers)
    static QStringList textIds(const pdf::PDFDocumentToolContext& context)
    {
        QStringList ids;
        for (const QJsonValueConstRef text : objectsOfKind(listPage(context, 1).value(QStringLiteral("objects")).toArray(), QStringLiteral("text")))
        {
            ids << text.toObject().value(QStringLiteral("id")).toString();
        }
        return ids;
    }

    /// An item of "textsWritten" as the contract writes it
    static QJsonObject written(const char* kind, int page, const QString& text, bool isInvisible = false)
    {
        QJsonObject item({ { "kind", kind }, { "text", text }, { "length", text.size() } });
        if (page > 0)
        {
            item.insert(QStringLiteral("page"), page);
        }
        if (isInvisible)
        {
            item.insert(QStringLiteral("invisible"), true);
        }
        return item;
    }

    /// An item of "textsWritten" of a text, which a layer hides on screen (R35-2)
    static QJsonObject writtenInLayer(int page, const QString& text, const QString& layer)
    {
        QJsonObject item = written("text", page, text);
        item.insert(QStringLiteral("layer"), layer);
        return item;
    }

    /// One page of three squares and the layer A (object 5), on or off in /D, with \p layerEntries in its dictionary and
    /// \p configurationEntries in /D
    static pdf::PDFDocument createOneLayerDocument(bool isOn, const QByteArray& layerEntries, const QByteArray& configurationEntries)
    {
        const QByteArray state = isOn ? QByteArray("/ON [5 0 R]") : QByteArray("/OFF [5 0 R]");
        QList<QByteArray> objects = pagesObjects({ threeSquares() }, {}, "/OCProperties << /OCGs [5 0 R] /D << " + state + " /Order [5 0 R] " + configurationEntries + " >> >>");
        objects << "<< /Type /OCG /Name (A) " + layerEntries + " >>";
        return createDocument(objects);
    }

    /// \p pageCount pages without a layer in their content; the layer A (object 3 + 2 pageCount, on) is the /OC of an
    /// annotation of every page (ISO 32000-2, 8.11.3.3), whose appearance stream has no layer of its own
    static pdf::PDFDocument createAnnotationLayerDocument(int pageCount)
    {
        const int layer = 3 + 2 * pageCount;
        QList<QByteArray> contents;
        for (int i = 0; i < pageCount; ++i)
        {
            contents << QByteArray("0 0 10 10 re f");
        }
        QList<QByteArray> objects = pagesObjects(contents, {}, "/OCProperties << /OCGs [" + QByteArray::number(layer) + " 0 R] /D << /ON [" + QByteArray::number(layer) + " 0 R] >> >>");
        for (int i = 0; i < pageCount; ++i)
        {
            QByteArray& page = objects[2 + 2 * i];
            page.chop(2);
            page += "/Annots [" + QByteArray::number(layer + 1 + 2 * i) + " 0 R] >>";
        }
        objects << "<< /Type /OCG /Name (A) >>";
        for (int i = 0; i < pageCount; ++i)
        {
            objects << "<< /Type /Annot /Subtype /Square /Rect [20 20 60 60] /OC " + QByteArray::number(layer) + " 0 R /AP << /N " + QByteArray::number(layer + 2 + 2 * i) + " 0 R >> >>";
            objects << stream("/Type /XObject /Subtype /Form /BBox [0 0 40 40]", "0 0 40 40 re f");
        }
        return createDocument(objects);
    }

    /// The script, which switches the layer \p layer (its object number) off
    static QString switchOffScript(const pdf::PDFDocumentToolContext& context, int layer)
    {
        return script(QStringLiteral("\"layers\":\"%1\"").arg(sectionRevisionOf(context, QStringLiteral("layers"))),
                      { QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:%1\",\"on\":false}").arg(layer) });
    }

    /// The data of a result as compact JSON (the messages of the rows)
    static QByteArray dump(const pdf::PDFDocumentToolResult& result)
    {
        return result.message.toUtf8() + " " + QJsonDocument(result.data).toJson(QJsonDocument::Compact);
    }
};

class ContentMcpTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void scriptOperations();
    void scriptOperationError();

    // Contract 1
    void listSections();
    void listSectionParameters();
    void listLayerOfObject();
    void listFonts();
    void listColorSpaces();
    void listResourcesFirstWindowOnly();
    void listReadOnlyPage();
    void listPatternCellIdentifiers();
    void listPatternCellOperation();
    void listLayers();
    void listLayersPaging();
    void listLayersRevisionChanges();
    void listStructure();
    void listStructurePaging();
    void listStructureParent();
    void listStructureParentMissing();
    void listStructureTextBound();
    void listStructureCycleAndSharedElement();
    void listNoStructure();
    void listChangesNothing();

    // Contract 2
    void scriptPageBound();
    void scriptPasteRefused();
    void scriptUnknownTypeRefused();
    void scriptTextTooLong();
    void scriptTextControlCharacter();
    void scriptTextDirectionCharacter();
    void scriptTextLineBreaks();
    void scriptTextCheckSkipsIdentifiers();
    void scriptLayersRevisionMissing();
    void scriptLayersRevisionStale();
    void scriptNewLayerNeedsNoRevision();
    void scriptStructureRevisionMissing();
    void scriptStructureRevisionStale();
    void scriptFirstTaggingNeedsNoRevision();
    void scriptChangedPagesCountedAfterLayerRemoval();
    void scriptIncompletePagesRefused();
    void scriptFailureWritesNothing();
    void scriptOperationCounts();
    void scriptTextsWritten();
    void scriptTextsWrittenBound();
    void scriptInvisibleText();
    void scriptTemporaryNames();
    void operationTableMatchesRegistry();
    void operationOfEveryGroupRuns();

    // Contract 3
    void scriptImageByIndex();
    void scriptImagePathRefused();
    void scriptImageIndexMissing();
    void scriptImageMinusOne();
    void scriptImagesUnused();
    void listRefusesImages();
    void scriptFontFamilyNotInstalled();
    void scriptFontFamilyDefault();

    // Fix wave of stage E6 (FX35)
    void scriptKeyBoundedByWork();
    void scriptQuotedKeysSanitized();
    void listPatternCellInsideCellRevision();
    void listStructureVisitsOnlyWindow();
    void scriptRootPlaceNeedsRevision();
    void scriptReplacementWritten();
    void scriptTextsWrittenLayerNames();
    void scriptTextsWrittenTagTexts();
    void scriptTextsWrittenArtifactSubtype();
    void scriptTextsWrittenGlyphUnicode();
    void scriptInvisibleTextAfterTwenty();
    void scriptHiddenTextsBound();
    void scriptInvisibleAfterSplit();
    void scriptInvisibleAfterCopyAndDelete();
    void scriptInvisibleAfterMerge();
    void scriptLayerSwitchedOffChangesPages();
    void scriptLayerPrintStateChangesPages();
    void scriptLayerDeletedKeepChangesPages();
    void scriptLayerRenameChangesNoPage();
    void scriptLayerPagesBound();
    void scriptObjectInHiddenLayer();

    // The control review of stage E6 (FX38)
    void scriptHiddenTextWhole_data();
    void scriptHiddenTextWhole();
    void scriptHiddenTextTooLong_data();
    void scriptHiddenTextTooLong();
    void scriptTextInHiddenLayerAfterTwenty();
    void scriptHiddenByStatesOfTab();
    void scriptViewStateWithoutUsageApplication();
    void drawnLayerStatesRule();
    void scriptLayerPagesOfAnnotations();
    void scriptLayerPagesOfOtherOwners();
    void scriptLayerPagesCycleAndSharedNode();
    void scriptLayerPagesIncompleteRefused();
    void scriptColorSpaceQuoted();
};

using H = ContentMcpTestHelper;

void ContentMcpTest::scriptOperations()
{
    // Contract 2: "paste" (the fragment of the clipboard of the editor) is the only registered operation a script
    // may not use; the registry is the one the script reader creates the commands from
    const std::vector<QByteArray> types = pdf::PDFContentCommandFactory::getTypes();
    for (const char* expected : { "paste", "copy", "delete", "add_text", "set_tag_properties" })
    {
        QVERIFY2(std::find(types.cbegin(), types.cend(), QByteArray(expected)) != types.cend(), expected);
    }

    int refusedCount = 0;
    for (const QByteArray& type : types)
    {
        const bool isAllowed = pdf::PDFContentMcp::isScriptOperation(QString::fromLatin1(type));
        QVERIFY2(isAllowed == (type != QByteArray("paste")), type.constData());
        refusedCount += isAllowed ? 0 : 1;
    }
    QCOMPARE(refusedCount, 1);
}

void ContentMcpTest::scriptOperationError()
{
    // The refusal of "paste" says what to use instead; another type gets the plain text (no type other than
    // "paste" is refused today - the text is ready for one)
    QCOMPARE(pdf::PDFContentMcp::getScriptOperationError(QStringLiteral("paste")),
             QStringLiteral("The operation “paste” is not available in a script; use “copy” to duplicate objects."));
    QCOMPARE(pdf::PDFContentMcp::getScriptOperationError(QStringLiteral("lock")),
             QStringLiteral("The operation “lock” is not available in a script."));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 1 - the mode list
// ---------------------------------------------------------------------------------------------------------------------

void ContentMcpTest::listSections()
{
    // Two pages, the layer 7 (A), a structure tree root 8 with Document 9 > P 10: two elements
    QList<QByteArray> objects = H::pagesObjects({ "0 0 10 10 re f", "0 0 20 20 re f" }, {}, "/OCProperties << /OCGs [7 0 R] /D << /Order [7 0 R] >> >> /StructTreeRoot 8 0 R");
    objects << "<< /Type /OCG /Name (A) >>";
    objects << "<< /Type /StructTreeRoot /K [9 0 R] >>";
    objects << "<< /Type /StructElem /S /Document /P 8 0 R /K [10 0 R] >>";
    objects << "<< /Type /StructElem /S /P /P 9 0 R >>";
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    // No section: the pages, and only they
    pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QString()));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("pages")).toArray().size(), 2);
    QVERIFY(!result.data.contains(QStringLiteral("layers")));
    QVERIFY(!result.data.contains(QStringLiteral("structure")));

    result = H::run(context, H::listParameters(QStringLiteral("layers")));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.keys(), QStringList({ QStringLiteral("layers") }));
    QCOMPARE(result.data.value(QStringLiteral("layers")).toObject().value(QStringLiteral("count")).toInt(), 1);

    result = H::run(context, H::listParameters(QStringLiteral("structure")));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.keys(), QStringList({ QStringLiteral("structure") }));
    QCOMPARE(result.data.value(QStringLiteral("structure")).toObject().value(QStringLiteral("count")).toInt(), 2);
}

void ContentMcpTest::listSectionParameters()
{
    // A parameter of another section or of the other mode is an error, never ignored (contract 1)
    const H::Tool tool;
    const auto firstError = [&tool](const QVariantMap& given)
    {
        const std::vector<pdf::PDFDocumentToolParameterError> errors = tool.checkGivenParameters(given);
        return errors.empty() ? QString() : errors.front().message;
    };

    QCOMPARE(firstError({ { "mode", "list" }, { "section", "pages" }, { "parent", "root" } }), QStringLiteral("The parameter “parent” is used only by the section structure."));
    QCOMPARE(firstError({ { "mode", "list" }, { "parent", "root" } }), QStringLiteral("The parameter “parent” is used only by the section structure."));
    QCOMPARE(firstError({ { "mode", "list" }, { "section", "layers" }, { "parent", "root" } }), QStringLiteral("The parameter “parent” is used only by the section structure."));
    QCOMPARE(firstError({ { "mode", "list" }, { "section", "layers" }, { "depth", 2 } }), QStringLiteral("The parameter “depth” is used only by the section pages and structure."));
    QCOMPARE(firstError({ { "mode", "list" }, { "section", "layers" }, { "pages", "1" } }), QStringLiteral("The parameter “pages” is used only by the section pages."));
    QCOMPARE(firstError({ { "mode", "list" }, { "section", "structure" }, { "pages", "1" } }), QStringLiteral("The parameter “pages” is used only by the section pages."));
    QCOMPARE(firstError({ { "mode", "apply" }, { "operations", "{\"items\":[{\"type\":\"delete\",\"ids\":[\"p1:2\"]}]}" }, { "section", "layers" } }),
             QStringLiteral("The parameter “section” is used only by the mode list."));
    QCOMPARE(firstError({ { "mode", "apply" }, { "operations", "{\"items\":[{\"type\":\"delete\",\"ids\":[\"p1:2\"]}]}" }, { "parent", "root" } }),
             QStringLiteral("The parameter “parent” is used only by the mode list."));

    // The window is a parameter of every section; depth of the sections pages and structure
    QVERIFY(tool.checkGivenParameters({ { "mode", "list" }, { "section", "structure" }, { "parent", "root" }, { "depth", 2 }, { "offset", 1 }, { "maximumObjects", 5 } }).empty());
    QVERIFY(tool.checkGivenParameters({ { "mode", "list" }, { "section", "layers" }, { "offset", 1 }, { "maximumObjects", 5 } }).empty());
    QVERIFY(tool.checkGivenParameters({ { "mode", "list" }, { "pages", "1" }, { "depth", 2 } }).empty());
}

void ContentMcpTest::listLayerOfObject()
{
    // ISO 32000-2, 8.11.3.2: "/OC /L1 BDC" marks content of the group 7; /M1 is a membership dictionary (8.11.2.2)
    QList<QByteArray> objects = H::pagesObjects({ "/OC /L1 BDC 0 0 10 10 re f EMC /OC /M1 BDC 20 0 10 10 re f EMC 40 0 10 10 re f" },
                                                { "<< /Properties << /L1 5 0 R /M1 6 0 R >> >>" }, "/OCProperties << /OCGs [5 0 R] /D << >> >>");
    objects << "<< /Type /OCG /Name (L1) >>";
    objects << "<< /Type /OCMD /OCGs [5 0 R] >>";
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QJsonArray paths = H::objectsOfKind(H::listPage(context, 1).value(QStringLiteral("objects")).toArray(), QStringLiteral("path"));
    QCOMPARE(paths.size(), 3);
    QCOMPARE(paths[0].toObject().value(QStringLiteral("layer")).toString(), QStringLiteral("layer:5"));
    QCOMPARE(paths[1].toObject().value(QStringLiteral("layer")).toString(), QStringLiteral("membership"));
    QVERIFY(!paths[2].toObject().contains(QStringLiteral("layer")));
}

void ContentMcpTest::listFonts()
{
    // The font is a resource the content does not use (no font program is looked for): Type1 Helvetica without a
    // descriptor - not embedded
    QList<QByteArray> objects = H::pagesObjects({ "/CS0 cs 1 0 0 sc 0 0 5 5 re f" }, { "<< /Font << /F1 5 0 R >> /ColorSpace << /CS0 [/ICCBased 6 0 R] >> >>" }, QByteArray());
    objects << "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
    objects << H::stream("/N 3 /Alternate /DeviceRGB", "not a profile");
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QJsonObject page = H::listPage(context, 1);
    const QJsonObject font({ { "name", "/F1" }, { "baseFont", "Helvetica" }, { "type", "Type1" }, { "embedded", false }, { "origin", "document" } });
    QCOMPARE(page.value(QStringLiteral("fonts")).toArray(), QJsonArray({ font }));
    QVERIFY(!page.contains(QStringLiteral("fontsTruncated")));
}

void ContentMcpTest::listColorSpaces()
{
    // ISO 32000-2, 8.6.5.5: an ICCBased space has /N components (3 here)
    QList<QByteArray> objects = H::pagesObjects({ "/CS0 cs 1 0 0 sc 0 0 5 5 re f" }, { "<< /Font << /F1 5 0 R >> /ColorSpace << /CS0 [/ICCBased 6 0 R] >> >>" }, QByteArray());
    objects << "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
    objects << H::stream("/N 3 /Alternate /DeviceRGB", "not a profile");
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QJsonObject page = H::listPage(context, 1);
    const QJsonObject space({ { "name", "/CS0" }, { "family", "ICCBased" }, { "components", 3 }, { "origin", "document" } });
    QCOMPARE(page.value(QStringLiteral("colorSpaces")).toArray(), QJsonArray({ space }));
}

void ContentMcpTest::listResourcesFirstWindowOnly()
{
    // Five paths, two a window: the fonts come with the first window of the page only
    QList<QByteArray> objects = H::pagesObjects({ "0 0 1 1 re f 2 2 1 1 re f 4 4 1 1 re f 6 6 1 1 re f 8 8 1 1 re f" }, { "<< /Font << /F1 5 0 R >> >>" }, QByteArray());
    objects << "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QJsonObject first = H::listPage(context, 1, { { "maximumObjects", 2 } });
    QCOMPARE(first.value(QStringLiteral("nextOffset")).toInt(), 2);
    QCOMPARE(first.value(QStringLiteral("fonts")).toArray().size(), 1);
    QVERIFY(first.contains(QStringLiteral("colorSpaces")));

    const QJsonObject second = H::listPage(context, 1, { { "maximumObjects", 2 }, { "offset", 2 } });
    QCOMPARE(second.value(QStringLiteral("objects")).toArray().size(), 2);
    QVERIFY(!second.contains(QStringLiteral("fonts")));
    QVERIFY(!second.contains(QStringLiteral("colorSpaces")));
}

void ContentMcpTest::listReadOnlyPage()
{
    // A content stream, which cannot be decoded: the editor can only read the page
    QList<QByteArray> objects = H::pagesObjects({ "0 0 10 10 re f" }, {}, QByteArray());
    objects[3] = H::stream("/Filter /FlateDecode", "not a flate stream");
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QJsonObject page = H::listPage(context, 1);
    QVERIFY(page.value(QStringLiteral("readOnly")).toBool());

    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"clear_page\",\"page\":1}]}")
                                                                                .arg(page.value(QStringLiteral("revision")).toString())));
    QVERIFY(!result.isSuccess());
    QVERIFY(result.documents.empty());
}

void ContentMcpTest::listPatternCellIdentifiers()
{
    const pdf::PDFDocument document = H::createPatternDocument();
    const pdf::PDFDocumentToolContext context = H::contextOf(document);

    // A window, which ends with the object painted by the pattern: the cell is listed with it, apart from the window
    const QJsonArray all = H::listPage(context, 1).value(QStringLiteral("objects")).toArray();
    int window = 0;
    while (window < all.size() && all[window].toObject().value(QStringLiteral("kind")).toString() != QLatin1String("path"))
    {
        ++window;
    }
    QVERIFY(window < all.size());
    const QJsonObject page = H::listPage(context, 1, { { "maximumObjects", window + 1 } });
    QCOMPARE(page.value(QStringLiteral("objects")).toArray().size(), window + 1);
    const QJsonArray paths = H::objectsOfKind(page.value(QStringLiteral("objects")).toArray(), QStringLiteral("path"));
    QCOMPARE(paths.size(), 1);
    const QJsonObject rectangle = paths[0].toObject();
    const QString id = rectangle.value(QStringLiteral("id")).toString();
    QVERIFY(!rectangle.contains(QStringLiteral("strokePattern")));

    // The cell: its root is the node 1 and its two paths the nodes 2 and 3 (the builder numbers the nodes in the
    // order of the content, the root first)
    const QJsonObject fill = rectangle.value(QStringLiteral("fillPattern")).toObject();
    QCOMPARE(fill.value(QStringLiteral("pattern")).toString(), QStringLiteral("/P0"));
    const QJsonArray children = fill.value(QStringLiteral("children")).toArray();
    QCOMPARE(children.size(), 2);
    QCOMPARE(children[0].toObject().value(QStringLiteral("id")).toString(), id + QStringLiteral("#fill/2"));
    QCOMPARE(children[1].toObject().value(QStringLiteral("id")).toString(), id + QStringLiteral("#fill/3"));
    QCOMPARE(children[0].toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("path"));

    // The revision of the page is the one of a session, which has loaded the page alone (no cell)
    pdf::PDFContentEditSession session(context.documents.front().document, pdf::PDFCMSPointer(), nullptr);
    QString errorText;
    QVERIFY2(session.loadContainer(session.getPageKey(0), nullptr, &errorText), qPrintable(errorText));
    QCOMPARE(page.value(QStringLiteral("revision")).toString(), QString::fromLatin1(pdf::PDFContentJson::getPageRevision(&session, 0).toHex()));
    QCOMPARE(H::revisionOf(context, 1), page.value(QStringLiteral("revision")).toString());
}

void ContentMcpTest::listPatternCellOperation()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createPatternDocument());
    const QJsonObject page = H::listPage(context, 1);
    const QJsonObject rectangle = H::objectsOfKind(page.value(QStringLiteral("objects")).toArray(), QStringLiteral("path"))[0].toObject();
    const QString cellPath = rectangle.value(QStringLiteral("fillPattern")).toObject().value(QStringLiteral("children")).toArray()[0].toObject().value(QStringLiteral("id")).toString();

    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"%2\"]}]}").arg(page.value(QStringLiteral("revision")).toString(), cellPath);
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    // The pattern of the page has one path left
    const pdf::PDFDocument& output = *result.documents.front().document;
    const pdf::PDFDictionary* resources = output.getDictionaryFromObject(output.getCatalog()->getPage(0)->getResources());
    const pdf::PDFDictionary* patterns = resources ? output.getDictionaryFromObject(resources->get("Pattern")) : nullptr;
    QVERIFY(patterns);
    const pdf::PDFObject& pattern = output.getObject(patterns->get("P0"));
    QVERIFY(pattern.isStream());
    const QByteArray cell = output.getDecodedStream(pattern.getStream());
    QCOMPARE(cell.count(" re"), 1);

    // A path of the cell, which does not exist
    const QString missing = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"%2#fill/9\"]}]}")
                                .arg(page.value(QStringLiteral("revision")).toString(), rectangle.value(QStringLiteral("id")).toString());
    QVERIFY(!H::run(context, H::scriptParameters(missing)).isSuccess());
}

void ContentMcpTest::listLayers()
{
    // /Order [A [C] B]: A with its sublayer C, then B (ISO 32000-2, 8.11.4.3); the items depth first
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayersDocument());
    const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("layers")));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const QJsonObject layers = result.data.value(QStringLiteral("layers")).toObject();
    QCOMPARE(layers.value(QStringLiteral("count")).toInt(), 3);
    QCOMPARE(layers.value(QStringLiteral("revision")).toString().size(), 64);
    QVERIFY(!layers.contains(QStringLiteral("nextOffset")));

    const auto name = [](const char* value) { return QJsonObject({ { "value", value }, { "origin", "document" } }); };
    const QJsonArray expected = {
        QJsonObject({ { "id", "layer:5" }, { "name", name("A") }, { "on", true }, { "print", "unset" }, { "export", "unset" }, { "locked", false }, { "parent", "none" }, { "index", 0 }, { "listed", true } }),
        QJsonObject({ { "id", "layer:7" }, { "name", name("C") }, { "on", true }, { "print", "unset" }, { "export", "unset" }, { "locked", false }, { "parent", "layer:5" }, { "index", 0 }, { "listed", true } }),
        QJsonObject({ { "id", "layer:6" }, { "name", name("B") }, { "on", false }, { "print", "unset" }, { "export", "unset" }, { "locked", true }, { "parent", "none" }, { "index", 1 }, { "listed", true } })
    };
    QCOMPARE(layers.value(QStringLiteral("items")).toArray(), expected);
}

void ContentMcpTest::listLayersPaging()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayersDocument());

    pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("layers"), { { "maximumObjects", 2 } }));
    QJsonObject layers = result.data.value(QStringLiteral("layers")).toObject();
    QCOMPARE(layers.value(QStringLiteral("items")).toArray().size(), 2);
    QCOMPARE(layers.value(QStringLiteral("nextOffset")).toInt(), 2);

    result = H::run(context, H::listParameters(QStringLiteral("layers"), { { "maximumObjects", 2 }, { "offset", 2 } }));
    layers = result.data.value(QStringLiteral("layers")).toObject();
    QCOMPARE(layers.value(QStringLiteral("items")).toArray().size(), 1);
    QCOMPARE(layers.value(QStringLiteral("items")).toArray()[0].toObject().value(QStringLiteral("id")).toString(), QStringLiteral("layer:6"));
    QVERIFY(!layers.contains(QStringLiteral("nextOffset")));
    QCOMPARE(layers.value(QStringLiteral("count")).toInt(), 3);
}

void ContentMcpTest::listLayersRevisionChanges()
{
    const QString revision = H::sectionRevisionOf(H::contextOf(H::createLayersDocument()), QStringLiteral("layers"));
    QCOMPARE(revision.size(), 64);

    // The name of B changed: another revision; the content of the page changed: the same revision
    QVERIFY(H::sectionRevisionOf(H::contextOf(H::createLayersDocument("B2")), QStringLiteral("layers")) != revision);
    QCOMPARE(H::sectionRevisionOf(H::contextOf(H::createLayersDocument("B", "0 0 1 1 re f")), QStringLiteral("layers")), revision);

    // A document without layers: an empty revision, no items
    const pdf::PDFDocumentToolResult none = H::run(H::contextOf(H::createDocument(H::pagesObjects({ "0 0 1 1 re f" }, {}, QByteArray()))), H::listParameters(QStringLiteral("layers")));
    QVERIFY2(none.isSuccess(), qPrintable(none.message));
    QCOMPARE(none.data.value(QStringLiteral("layers")).toObject(), QJsonObject({ { "revision", "" }, { "count", 0 }, { "items", QJsonArray() } }));
}

void ContentMcpTest::listStructure()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());

    // depth 1: Document only, with its three children counted
    pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("structure"), { { "depth", 1 } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QJsonObject structure = result.data.value(QStringLiteral("structure")).toObject();
    QCOMPARE(structure.value(QStringLiteral("count")).toInt(), 6);
    QCOMPARE(structure.value(QStringLiteral("parent")).toString(), QStringLiteral("root"));
    QJsonArray items = structure.value(QStringLiteral("items")).toArray();
    QCOMPARE(items.size(), 1);
    QCOMPARE(items[0].toObject().value(QStringLiteral("id")).toString(), QStringLiteral("tag:8"));
    QCOMPARE(items[0].toObject().value(QStringLiteral("type")).toString(), QStringLiteral("Document"));
    QCOMPARE(items[0].toObject().value(QStringLiteral("childCount")).toInt(), 3);
    QVERIFY(!items[0].toObject().contains(QStringLiteral("children")));
    QVERIFY(!structure.contains(QStringLiteral("nextOffset")));

    // depth 4: the whole tree in the order of the tree; H1 has /Pg of page 1
    result = H::run(context, H::listParameters(QStringLiteral("structure"), { { "depth", 4 } }));
    structure = result.data.value(QStringLiteral("structure")).toObject();
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()),
             QStringList({ "tag:8", "tag:9", "tag:10", "tag:11", "tag:12", "tag:13" }));
    const QJsonObject heading = structure.value(QStringLiteral("items")).toArray()[0].toObject().value(QStringLiteral("children")).toArray()[0].toObject();
    QCOMPARE(heading.value(QStringLiteral("type")).toString(), QStringLiteral("H1"));
    QCOMPARE(heading.value(QStringLiteral("page")).toInt(), 1);
    QCOMPARE(heading.value(QStringLiteral("origin")).toString(), QStringLiteral("document"));
    QCOMPARE(structure.value(QStringLiteral("revision")).toString().size() % 2, 0);
    QVERIFY(!structure.value(QStringLiteral("revision")).toString().isEmpty());

    // depth 3 leaves TD out
    result = H::run(context, H::listParameters(QStringLiteral("structure"), { { "depth", 3 } }));
    QCOMPARE(H::elementIds(result.data.value(QStringLiteral("structure")).toObject().value(QStringLiteral("items")).toArray()),
             QStringList({ "tag:8", "tag:9", "tag:10", "tag:11", "tag:12" }));
}

void ContentMcpTest::listStructurePaging()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const auto list = [&context](int offset)
    {
        return H::run(context, H::listParameters(QStringLiteral("structure"), { { "maximumObjects", 2 }, { "offset", offset } })).data.value(QStringLiteral("structure")).toObject();
    };

    QJsonObject structure = list(0);
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:8", "tag:9" }));
    QCOMPARE(structure.value(QStringLiteral("nextOffset")).toInt(), 2);

    // The next window: Document is only the place of its children ("partial")
    structure = list(2);
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:10", "tag:11" }));
    QVERIFY(structure.value(QStringLiteral("items")).toArray()[0].toObject().value(QStringLiteral("partial")).toBool());
    QCOMPARE(structure.value(QStringLiteral("nextOffset")).toInt(), 4);

    structure = list(4);
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:12", "tag:13" }));
    QVERIFY(!structure.contains(QStringLiteral("nextOffset")));
}

void ContentMcpTest::listStructureParent()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("structure"), { { "parent", "tag:11" } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    // The children of the table: TR with its TD, never the table itself
    const QJsonObject structure = result.data.value(QStringLiteral("structure")).toObject();
    QCOMPARE(structure.value(QStringLiteral("parent")).toString(), QStringLiteral("tag:11"));
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:12", "tag:13" }));
    QCOMPARE(structure.value(QStringLiteral("items")).toArray().size(), 1);
}

void ContentMcpTest::listStructureParentMissing()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("structure"), { { "parent", "tag:999999" } }));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("parent: The tag “tag:999999” does not exist."));
}

void ContentMcpTest::listStructureTextBound()
{
    const QByteArray alternate(5000, 'a');
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument("/Alt (" + alternate + ")"));
    const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("structure"), { { "parent", "tag:8" } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const QJsonObject paragraph = result.data.value(QStringLiteral("structure")).toObject().value(QStringLiteral("items")).toArray()[1].toObject();
    QCOMPARE(paragraph.value(QStringLiteral("id")).toString(), QStringLiteral("tag:10"));
    const QJsonObject alt = paragraph.value(QStringLiteral("alt")).toObject();
    QCOMPARE(alt.value(QStringLiteral("value")).toString(), QString(1024, QLatin1Char('a')));
    QVERIFY(alt.value(QStringLiteral("truncated")).toBool());
    QCOMPARE(alt.value(QStringLiteral("origin")).toString(), QStringLiteral("document"));
}

void ContentMcpTest::listStructureCycleAndSharedElement()
{
    // Root 7 > A 8 > (X 9, B 10 > (X 9, C 11 > A 8)): X is a kid of A and of B, C names A (a cycle)
    QList<QByteArray> objects = H::pagesObjects({ H::threeSquares(), H::threeSquares() }, {}, "/StructTreeRoot 7 0 R");
    objects << "<< /Type /StructTreeRoot /K [8 0 R] >>";
    objects << "<< /Type /StructElem /S /Sect /P 7 0 R /K [9 0 R 10 0 R] >>";
    objects << "<< /Type /StructElem /S /P /P 8 0 R >>";
    objects << "<< /Type /StructElem /S /Div /P 8 0 R /K [9 0 R 11 0 R] >>";
    objects << "<< /Type /StructElem /S /Div /P 10 0 R /K [8 0 R] >>";
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("structure"), { { "depth", 16 } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const QJsonObject structure = result.data.value(QStringLiteral("structure")).toObject();
    QCOMPARE(structure.value(QStringLiteral("count")).toInt(), 4);

    // Each element once; a second meeting would be { id, repeated: true } without children
    QStringList ids = H::elementIds(structure.value(QStringLiteral("items")).toArray());
    QStringList full;
    for (const QString& id : std::as_const(ids))
    {
        QVERIFY2(!full.contains(id), qPrintable(id));
        full << id;
    }
    std::sort(ids.begin(), ids.end());
    QCOMPARE(ids, QStringList({ "tag:10", "tag:11", "tag:8", "tag:9" }));
}

void ContentMcpTest::listNoStructure()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QStringLiteral("structure")));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("structure")).toObject(), QJsonObject({ { "revision", "" }, { "count", 0 }, { "parent", "root" }, { "items", QJsonArray() } }));
}

void ContentMcpTest::listChangesNothing()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const pdf::PDFDocument* document = context.documents.front().document.data();
    const size_t objectCount = document->getStorage().getObjects().size();
    const QString revision = H::revisionOf(context, 1);

    for (const char* section : { "pages", "layers", "structure" })
    {
        const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QString::fromLatin1(section)));
        QVERIFY2(result.isSuccess(), section);
        QVERIFY(result.documents.empty());
        QVERIFY(context.documents.front().document.data() == document);
        QCOMPARE(document->getStorage().getObjects().size(), objectCount);
    }
    QCOMPARE(H::revisionOf(context, 1), revision);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 2 - the script
// ---------------------------------------------------------------------------------------------------------------------

void ContentMcpTest::scriptPageBound()
{
    const auto scriptOfPages = [](int count)
    {
        QStringList revisions;
        for (int i = 1; i <= count; ++i)
        {
            revisions << QStringLiteral("\"%1\":\"ab\"").arg(i);
        }
        return QStringLiteral("{\"revisions\":{%1},\"items\":[{\"type\":\"delete\",\"ids\":[\"p1:2\"]}]}").arg(revisions.join(QLatin1Char(',')));
    };

    std::vector<QString> errors;
    QVERIFY(!pdf::PDFContentJson::readScript(scriptOfPages(21), &errors).has_value());
    QCOMPARE(errors, std::vector<QString>({ QStringLiteral("operations.revisions: A script names at most 20 pages.") }));

    errors.clear();
    QVERIFY(pdf::PDFContentJson::readScript(scriptOfPages(20), &errors).has_value());
    QVERIFY(errors.empty());

    // The revisions of the layers and of the structure are no pages
    QVERIFY(pdf::PDFContentJson::readScript(scriptOfPages(20).replace(QStringLiteral("{\"1\""), QStringLiteral("{\"layers\":\"\",\"structure\":\"cd\",\"1\"")), &errors).has_value());
}

void ContentMcpTest::scriptPasteRefused()
{
    std::vector<QString> errors;
    QVERIFY(!pdf::PDFContentJson::readScript(QStringLiteral("{\"items\":[{\"type\":\"paste\",\"parent\":\"p1:1\",\"data\":\"AAAA\"}]}"), &errors).has_value());
    QCOMPARE(errors, std::vector<QString>({ QStringLiteral("operations.items[0].type: The operation “paste” is not available in a script; use “copy” to duplicate objects.") }));

    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(QStringLiteral("{\"items\":[{\"type\":\"paste\",\"parent\":\"p1:1\",\"data\":\"AAAA\"}]}")));
    QVERIFY(!result.isSuccess());
    QVERIFY2(result.message.contains(QStringLiteral("operations.items[0].type: The operation “paste” is not available in a script")), qPrintable(result.message));
    QVERIFY(result.documents.empty());
}

void ContentMcpTest::scriptUnknownTypeRefused()
{
    // A state of the editor has no type: the error of the factory of the commands
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(QStringLiteral("{\"items\":[{\"type\":\"lock\",\"ids\":[\"p1:2\"]}]}")));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("operations.items[0].type: The operation “lock” is not known."));
}

void ContentMcpTest::scriptTextTooLong()
{
    const auto addText = [](const QString& text) { return QStringLiteral("{\"items\":[{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":10,\"text\":\"%1\"}]}").arg(text); };

    std::vector<QString> errors;
    QVERIFY(!pdf::PDFContentJson::readScript(addText(QString(65537, QLatin1Char('a'))), &errors).has_value());
    QCOMPARE(errors, std::vector<QString>({ QStringLiteral("operations.items[0].text: The text is longer than 65536 characters.") }));

    errors.clear();
    QVERIFY(pdf::PDFContentJson::readScript(addText(QString(65536, QLatin1Char('a'))), &errors).has_value());
}

void ContentMcpTest::scriptTextControlCharacter()
{
    std::vector<QString> errors;
    QVERIFY(!pdf::PDFContentJson::readScript(QStringLiteral("{\"items\":[{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":10,\"text\":\"a\\u0007b\"}]}"), &errors).has_value());
    QCOMPARE(errors, std::vector<QString>({ QStringLiteral("operations.items[0].text: The text contains the character U+0007, which is not allowed.") }));

    // Every string at any depth: a part of replace_text_parts; a surrogate without its pair (built in C++ - the parser
    // of JSON may replace it); a code point above U+FFFF, which is allowed
    const QJsonObject parts({ { "type", "replace_text_parts" }, { "id", "p1:2" }, { "parts", QJsonArray({ QJsonObject({ { "first", 0 }, { "count", 1 }, { "text", "x\x7fy" } }) }) } });
    QCOMPARE(pdf::PDFContentMcp::checkItemTexts(parts, QStringLiteral("operations.items[3]")),
             QStringList({ QStringLiteral("operations.items[3].parts[0].text: The text contains the character U+007F, which is not allowed.") }));

    const QJsonObject surrogate({ { "type", "add_text" }, { "text", QString(QChar(0xD800)) + QStringLiteral("a") } });
    QCOMPARE(pdf::PDFContentMcp::checkItemTexts(surrogate, QStringLiteral("operations.items[0]")),
             QStringList({ QStringLiteral("operations.items[0].text: The text contains the character U+D800, which is not allowed.") }));

    const QJsonObject emoji({ { "type", "add_text" }, { "text", QString::fromUcs4(U"\U0001F600") } });
    QVERIFY(pdf::PDFContentMcp::checkItemTexts(emoji, QStringLiteral("operations.items[0]")).isEmpty());
}

void ContentMcpTest::scriptTextDirectionCharacter()
{
    std::vector<QString> errors;
    QVERIFY(!pdf::PDFContentJson::readScript(QStringLiteral("{\"items\":[{\"type\":\"add_layer\",\"name\":\"Notes\\u202e\"}]}"), &errors).has_value());
    QCOMPARE(errors, std::vector<QString>({ QStringLiteral("operations.items[0].name: The text contains the character U+202E, which is not allowed.") }));
}

void ContentMcpTest::scriptTextLineBreaks()
{
    // A typed text takes the line breaks as Enter; no other string has a line
    std::vector<QString> errors;
    QVERIFY(pdf::PDFContentJson::readScript(QStringLiteral("{\"items\":[{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":10,\"text\":\"a\\nb\\rc\\u2028d\"}]}"), &errors).has_value());
    QVERIFY(errors.empty());

    QVERIFY(!pdf::PDFContentJson::readScript(QStringLiteral("{\"items\":[{\"type\":\"add_layer\",\"name\":\"a\\nb\"}]}"), &errors).has_value());
    QCOMPARE(errors, std::vector<QString>({ QStringLiteral("operations.items[0].name: The text contains the character U+000A, which is not allowed.") }));
}

void ContentMcpTest::scriptTextCheckSkipsIdentifiers()
{
    // An identifier is read by its own reader: checkItemTexts leaves "ids" alone
    const QJsonObject item({ { "type", "delete" }, { "ids", QJsonArray({ QStringLiteral("p1:\u202e2") }) } });
    QVERIFY(pdf::PDFContentMcp::checkItemTexts(item, QStringLiteral("operations.items[0]")).isEmpty());

    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"p1:\\u202e2\"]}]}").arg(H::revisionOf(context, 1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(!result.isSuccess());
    QVERIFY2(result.message.startsWith(QStringLiteral("operations.items[0]")), qPrintable(result.message));
    QVERIFY2(result.message.contains(QStringLiteral("is not an identifier of an object")), qPrintable(result.message));
    QVERIFY2(!result.message.contains(QStringLiteral("U+202E")), qPrintable(result.message));
}

void ContentMcpTest::scriptLayersRevisionMissing()
{
    QList<QByteArray> objects = H::pagesObjects({ H::threeSquares() }, {}, "/OCProperties << /OCGs [5 0 R] /D << /Order [5 0 R] >> >>");
    objects << "<< /Type /OCG /Name (L) >>";
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));
    const QString path = H::pathIds(context).value(0);

    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"assign_layer\",\"ids\":[\"%2\"],\"layer\":\"layer:5\"}]}").arg(H::revisionOf(context, 1), path);
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("operations.items[0].layer: The script has to give the revision of the layers (the section layers of the mode list)."));
    QVERIFY(result.documents.empty());

    // With the revision of the listing it runs
    const QString withRevision = QStringLiteral("{\"revisions\":{\"1\":\"%1\",\"layers\":\"%3\"},\"items\":[{\"type\":\"assign_layer\",\"ids\":[\"%2\"],\"layer\":\"layer:5\"}]}")
                                     .arg(H::revisionOf(context, 1), path, H::sectionRevisionOf(context, QStringLiteral("layers")));
    const pdf::PDFDocumentToolResult assigned = H::run(context, H::scriptParameters(withRevision));
    QVERIFY2(assigned.isSuccess(), qPrintable(assigned.message));
}

void ContentMcpTest::scriptLayersRevisionStale()
{
    QList<QByteArray> objects = H::pagesObjects({ H::threeSquares() }, {}, "/OCProperties << /OCGs [5 0 R] /D << /Order [5 0 R] >> >>");
    objects << "<< /Type /OCG /Name (L) >>";
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));
    const QString path = H::pathIds(context).value(0);

    const QString stale = QString(64, QLatin1Char('0'));
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\",\"layers\":\"%3\"},\"items\":[{\"type\":\"assign_layer\",\"ids\":[\"%2\"],\"layer\":\"layer:5\"}]}").arg(H::revisionOf(context, 1), path, stale);
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("The layers of the document changed in the meantime."));
    QCOMPARE(result.data.value(QStringLiteral("changedSection")).toString(), QStringLiteral("layers"));
    QVERIFY(result.documents.empty());
}

void ContentMcpTest::scriptNewLayerNeedsNoRevision()
{
    QList<QByteArray> objects = H::pagesObjects({ H::threeSquares() }, {}, "/OCProperties << /OCGs [5 0 R] /D << /Order [5 0 R] >> >>");
    objects << "<< /Type /OCG /Name (L) >>";
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_layer\",\"name\":\"New\"},{\"type\":\"assign_layer\",\"ids\":[\"%2\"],\"layer\":\"layer:new1\"}]}")
                               .arg(H::revisionOf(context, 1), H::pathIds(context).value(0));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
}

void ContentMcpTest::scriptStructureRevisionMissing()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"tag\",\"ids\":[\"%2\"],\"tag\":\"tag:10\"}]}").arg(H::revisionOf(context, 1), H::pathIds(context).value(0));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("operations.items[0].tag: The script has to give the revision of the tags (the section structure of the mode list)."));
    QVERIFY(result.documents.empty());
}

void ContentMcpTest::scriptStructureRevisionStale()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const QString stale = QString(64, QLatin1Char('0'));
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\",\"structure\":\"%3\"},\"items\":[{\"type\":\"tag\",\"ids\":[\"%2\"],\"tag\":\"tag:10\"}]}")
                               .arg(H::revisionOf(context, 1), H::pathIds(context).value(0), stale);
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("The tags of the document changed in the meantime."));
    QCOMPARE(result.data.value(QStringLiteral("changedSection")).toString(), QStringLiteral("structure"));

    // The revision of the listing passes the check (the operation itself decides then)
    const QString current = QStringLiteral("{\"revisions\":{\"1\":\"%1\",\"structure\":\"%3\"},\"items\":[{\"type\":\"tag\",\"ids\":[\"%2\"],\"tag\":\"tag:10\"}]}")
                                .arg(H::revisionOf(context, 1), H::pathIds(context).value(0), H::sectionRevisionOf(context, QStringLiteral("structure")));
    const pdf::PDFDocumentToolResult tagged = H::run(context, H::scriptParameters(current));
    QVERIFY2(tagged.message != QStringLiteral("The tags of the document changed in the meantime."), qPrintable(tagged.message));
}

void ContentMcpTest::scriptFirstTaggingNeedsNoRevision()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"tag\",\"ids\":[\"%2\"],\"tagType\":\"P\"}]}").arg(H::revisionOf(context, 1), H::pathIds(context).value(0));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const pdf::PDFDocument& output = *result.documents.front().document;
    const pdf::PDFDictionary* catalog = output.getDictionaryFromObject(output.getTrailerDictionary()->get("Root"));
    QVERIFY(catalog && output.getDictionaryFromObject(catalog->get("StructTreeRoot")));
}

void ContentMcpTest::scriptChangedPagesCountedAfterLayerRemoval()
{
    // N pages, each with content of the layer L; the script names page 1 and deletes L with its content: the pages the
    // script did not load are changed by the removal of the content after the main write
    const auto runScript = [](int pageCount)
    {
        const QByteArray layer = QByteArray::number(3 + 2 * pageCount);
        QList<QByteArray> contents;
        for (int i = 0; i < pageCount; ++i)
        {
            contents << "/OC /L BDC 0 0 10 10 re f EMC";
        }
        QList<QByteArray> objects = H::pagesObjects(contents, { "<< /Properties << /L " + layer + " 0 R >> >>" }, "/OCProperties << /OCGs [" + layer + " 0 R] /D << /Order [" + layer + " 0 R] >> >>");
        objects << "<< /Type /OCG /Name (L) >>";
        const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));
        const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\",\"layers\":\"%2\"},\"items\":[{\"type\":\"delete_layer\",\"layer\":\"layer:%3\",\"content\":\"delete\"}]}")
                                   .arg(H::revisionOf(context, 1), H::sectionRevisionOf(context, QStringLiteral("layers")), QString::fromLatin1(layer));
        return H::run(context, H::scriptParameters(script));
    };

    // Fix wave (contract 2, "pagesChanged"): the pages of the deleted layer are counted by the layer, and the error
    // names it
    const pdf::PDFDocumentToolResult refused = runScript(21);
    QVERIFY(refused.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(refused.message, QStringLiteral("The change of the layer “L” changes 21 page(s); one call changes at most 20."));
    QVERIFY(refused.documents.empty());

    const pdf::PDFDocumentToolResult written = runScript(20);
    QVERIFY2(written.isSuccess(), qPrintable(written.message));
    QJsonArray expected;
    for (int i = 1; i <= 20; ++i)
    {
        expected.append(i);
    }
    QCOMPARE(written.data.value(QStringLiteral("pagesChanged")).toArray(), expected);
}

void ContentMcpTest::scriptIncompletePagesRefused()
{
    // The form 5 is drawn by page 1; page 2 reaches it only through a chain of 260 forms (6 ... 265), deeper than
    // the walk over the resources goes (the row writerFormBehindWalkLimit of UnitTestsDocumentToolContent)
    QList<QByteArray> objects = H::pagesObjects({ "/Fm1 Do", "/Fc Do" }, { "<< /XObject << /Fm1 7 0 R >> >>", "<< /XObject << /Fc 266 0 R >> >>" }, QByteArray());
    objects << H::stream("/Type /XObject /Subtype /Form /BBox [0 0 100 100] /Resources << >>", "0 1 0 rg 5 5 20 10 re f");     // 7
    for (int i = 0; i < 259; ++i)
    {
        const int next = (i == 0) ? 7 : 7 + i;
        objects << H::stream("/Type /XObject /Subtype /Form /BBox [0 0 10 10] /Resources << /XObject << /Fn " + QByteArray::number(next) + " 0 R >> >>", "/Fn Do");   // 8 ... 266
    }
    QCOMPARE(objects.size(), 266);
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QJsonObject page = H::listPage(context, 1);
    QString formPath;
    for (const QJsonValueConstRef path : H::objectsOfKind(page.value(QStringLiteral("objects")).toArray(), QStringLiteral("path")))
    {
        formPath = path.toObject().value(QStringLiteral("id")).toString();
    }
    QVERIFY2(formPath.contains(QLatin1Char('/')), qPrintable(formPath));

    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"%2\"]}]}").arg(page.value(QStringLiteral("revision")).toString(), formPath);
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY2(result.message == QStringLiteral("The operations change a form or a pattern, whose pages cannot all be found; one call must name every page it changes."),
             qPrintable(result.message + QString::fromUtf8(QJsonDocument(result.data).toJson(QJsonDocument::Compact))));
    QVERIFY(result.documents.empty());
}

void ContentMcpTest::scriptFailureWritesNothing()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const pdf::PDFDocument* document = context.documents.front().document.data();
    const size_t objectCount = document->getStorage().getObjects().size();
    const QString revision = H::revisionOf(context, 1);
    const QStringList paths = H::pathIds(context);

    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"%2\"]},{\"type\":\"delete\",\"ids\":[\"%3\"]},{\"type\":\"delete\",\"ids\":[\"p1:999\"]}]}")
                               .arg(revision, paths.value(0), paths.value(1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY2(result.message.startsWith(QStringLiteral("operations.items[2]")), qPrintable(result.message));
    QVERIFY(result.documents.empty());
    QCOMPARE(document->getStorage().getObjects().size(), objectCount);
    QCOMPARE(H::revisionOf(context, 1), revision);
}

void ContentMcpTest::scriptOperationCounts()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QStringList paths = H::pathIds(context);
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"%2\"]},{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":100,\"text\":\"Hi\"},{\"type\":\"delete\",\"ids\":[\"%3\"]}]}")
                               .arg(H::revisionOf(context, 1), paths.value(0), paths.value(1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("operationCounts")).toObject(), QJsonObject({ { "add_text", 1 }, { "delete", 2 } }));
}

void ContentMcpTest::scriptTextsWritten()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares(), H::threeSquares() }, {}, QByteArray())));
    const QString script = QStringLiteral("{\"revisions\":{\"2\":\"%1\"},\"items\":[{\"type\":\"add_text\",\"parent\":\"p2:1\",\"x\":10,\"y\":100,\"text\":\"Hello\"}]}").arg(H::revisionOf(context, 2));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ QJsonObject({ { "kind", "text" }, { "page", 2 }, { "text", "Hello" }, { "length", 5 } }) }));
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 1);
    QCOMPARE(result.data.value(QStringLiteral("textsInvisibleCount")).toInt(), 0);
}

void ContentMcpTest::scriptTextsWrittenBound()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    QStringList items;
    items << QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":150,\"text\":\"%1\"}").arg(QString(300, QLatin1Char('w')));
    for (int i = 1; i < 25; ++i)
    {
        items << QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":%1,\"text\":\"T%2\"}").arg(5 * i).arg(i);
    }
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[%2]}").arg(H::revisionOf(context, 1), items.join(QLatin1Char(',')));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const QJsonArray texts = result.data.value(QStringLiteral("textsWritten")).toArray();
    QCOMPARE(texts.size(), 20);
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 25);
    QCOMPARE(texts[0].toObject().value(QStringLiteral("text")).toString(), QString(256, QLatin1Char('w')));
    QCOMPARE(texts[0].toObject().value(QStringLiteral("length")).toInt(), 300);
    QCOMPARE(texts[19].toObject().value(QStringLiteral("text")).toString(), QStringLiteral("T19"));
}

void ContentMcpTest::scriptInvisibleText()
{
    // ISO 32000-2, 9.3.6, Table 104: the mode 3 neither fills nor strokes; a Type 3 font of one glyph "A"
    QList<QByteArray> objects = H::pagesObjects({ "BT /T3 10 Tf 3 Tr 10 10 Td (A) Tj ET 0 0 5 5 re f" }, { "<< /Font << /T3 5 0 R >> >>" }, QByteArray());
    objects << "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 100 100] /FontMatrix [0.01 0 0 0.01 0 0] /CharProcs << /A 6 0 R >> /Encoding << /Type /Encoding /Differences [65 /A] >> /FirstChar 65 /LastChar 65 /Widths [100] /Resources << >> >>";
    objects << H::stream(QByteArray(), "100 0 d0 0 0 100 100 re f");
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const QJsonArray texts = H::objectsOfKind(H::listPage(context, 1).value(QStringLiteral("objects")).toArray(), QStringLiteral("text"));
    QVERIFY(!texts.isEmpty());
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"set_text\",\"id\":\"%2\",\"text\":\"AA\"}]}")
                               .arg(H::revisionOf(context, 1), texts[0].toObject().value(QStringLiteral("id")).toString());
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message + QString::fromUtf8(QJsonDocument(result.data).toJson(QJsonDocument::Compact))));
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ QJsonObject({ { "kind", "text" }, { "page", 1 }, { "text", "AA" }, { "length", 2 }, { "invisible", true } }) }));
    QCOMPARE(result.data.value(QStringLiteral("textsInvisibleCount")).toInt(), 1);

    // A visible text has no "invisible"
    const QString visible = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":100,\"text\":\"B\"}]}").arg(H::revisionOf(context, 1));
    const pdf::PDFDocumentToolResult added = H::run(context, H::scriptParameters(visible));
    QVERIFY2(added.isSuccess(), qPrintable(added.message));
    QVERIFY(!added.data.value(QStringLiteral("textsWritten")).toArray()[0].toObject().contains(QStringLiteral("invisible")));
}

void ContentMcpTest::scriptTemporaryNames()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QString revision = H::revisionOf(context, 1);

    // "as" names the added object for the later operations of the same script
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_path\",\"parent\":\"p1:1\",\"path\":[[\"re\",100,100,20,20]],\"fillColor\":\"#000000\",\"as\":\"t1\"},"
                                          "{\"type\":\"transform\",\"ids\":[\"t1\"],\"matrix\":[1,0,0,1,10,0]}]}").arg(revision);
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("operationCounts")).toObject(), QJsonObject({ { "add_path", 1 }, { "transform", 1 } }));

    // The names die with the run
    const pdf::PDFDocumentToolResult next = H::run(context, H::scriptParameters(QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"t1\"]}]}").arg(revision)));
    QVERIFY(next.status == pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY2(next.message.contains(QStringLiteral("“t1” is neither an identifier of an object")), qPrintable(next.message));
}

void ContentMcpTest::operationTableMatchesRegistry()
{
    // The table of contract 2 (pdfcontentmcp.h): every type a script may use
    QStringList table = { "delete", "transform", "transform_each", "reorder", "copy", "set_appearance", "set_transparency", "group", "ungroup", "clear_page",
                          "align", "distribute", "match_size", "add_text", "set_text", "replace_text", "replace_text_parts", "join_lines", "set_text_properties",
                          "merge_texts", "split_text", "convert_text_to_paths", "set_glyph_unicode", "add_path", "edit_path", "make_clipping_group",
                          "release_clipping_group", "path_operation", "add_image", "replace_image", "crop_image", "set_image_properties", "set_color",
                          "convert_color", "set_production", "set_pattern_fill", "edit_shading", "make_form_unique", "set_transparency_group",
                          "make_transparency_group", "add_layer", "rename_layer", "set_layer_properties", "reorder_layer", "delete_layer", "assign_layer",
                          "tag", "untag", "mark_artifact", "add_tag", "delete_tag", "move_tag", "set_tag_properties" };

    QStringList registry;
    for (const QByteArray& type : pdf::PDFContentCommandFactory::getTypes())
    {
        if (pdf::PDFContentMcp::isScriptOperation(QString::fromLatin1(type)))
        {
            registry << QString::fromLatin1(type);
        }
    }

    std::sort(table.begin(), table.end());
    std::sort(registry.begin(), registry.end());
    QCOMPARE(registry, table);
}

void ContentMcpTest::operationOfEveryGroupRuns()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    pdf::PDFDocumentToolContext imageContext = context;
    imageContext.images.push_back(H::createPng());
    const QString revision = H::revisionOf(context, 1);
    const QStringList paths = H::pathIds(context);

    const QStringList items = {
        QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":100,\"text\":\"Text\"}"),
        QStringLiteral("{\"type\":\"add_path\",\"parent\":\"p1:1\",\"path\":[[\"re\",100,100,20,20]],\"fillColor\":\"#000000\"}"),
        QStringLiteral("{\"type\":\"add_image\",\"parent\":\"p1:1\",\"image\":0,\"matrix\":[20,0,0,20,100,100]}"),
        QStringLiteral("{\"type\":\"set_color\",\"ids\":[\"%1\"],\"fill\":{\"space\":\"DeviceRGB\",\"components\":[0,0,1]}}").arg(paths.value(0)),
        QStringLiteral("{\"type\":\"add_layer\",\"name\":\"Notes\"}"),
        QStringLiteral("{\"type\":\"tag\",\"ids\":[\"%1\"],\"tagType\":\"P\"}").arg(paths.value(0)),
        QStringLiteral("{\"type\":\"group\",\"ids\":[\"%1\",\"%2\"]}").arg(paths.value(0), paths.value(1))
    };

    for (const QString& item : items)
    {
        const pdf::PDFDocumentToolResult result = H::run(imageContext, H::scriptParameters(QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[%2]}").arg(revision, item)));
        QVERIFY2(result.isSuccess(), qPrintable(item + QStringLiteral(" -> ") + result.message));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 3 - the files and the fonts
// ---------------------------------------------------------------------------------------------------------------------

void ContentMcpTest::scriptImageByIndex()
{
    pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    context.images.push_back(H::createPng());
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_image\",\"parent\":\"p1:1\",\"image\":0,\"matrix\":[20,0,0,20,100,100]}]}").arg(H::revisionOf(context, 1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    // The page has an image XObject of 2 x 2 pixels
    const pdf::PDFDocument& output = *result.documents.front().document;
    const pdf::PDFDictionary* resources = output.getDictionaryFromObject(output.getCatalog()->getPage(0)->getResources());
    const pdf::PDFDictionary* xobjects = resources ? output.getDictionaryFromObject(resources->get("XObject")) : nullptr;
    QVERIFY(xobjects);
    bool isFound = false;
    for (size_t i = 0; i < xobjects->getCount(); ++i)
    {
        const pdf::PDFObject& object = output.getObject(xobjects->getValue(i));
        const pdf::PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : nullptr;
        if (dictionary && output.getObject(dictionary->get("Subtype")).getString() == "Image")
        {
            isFound = output.getObject(dictionary->get("Width")).getInteger() == 2 && output.getObject(dictionary->get("Height")).getInteger() == 2;
        }
    }
    QVERIFY(isFound);
}

void ContentMcpTest::scriptImagePathRefused()
{
    // A path in a script would go around the file permissions: refused, and no file is read - the file the row writes
    // is never added (no document is returned)
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fileName = directory.filePath(QStringLiteral("x.png"));
    {
        QFile file(fileName);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(H::createPng().data);
    }

    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    for (const QString& image : { QStringLiteral("C:/x.png"), fileName, QUrl::fromLocalFile(fileName).toString() })
    {
        const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_image\",\"parent\":\"p1:1\",\"image\":\"%2\",\"matrix\":[20,0,0,20,100,100]}]}").arg(H::revisionOf(context, 1), image);
        const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
        QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
        QCOMPARE(result.message, QStringLiteral("operations.items[0].image: The index of a file of the script is expected."));
        QVERIFY(result.documents.empty());
    }
}

void ContentMcpTest::scriptImageIndexMissing()
{
    pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    context.images.push_back(H::createPng());
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_image\",\"parent\":\"p1:1\",\"image\":1,\"matrix\":[20,0,0,20,100,100]}]}").arg(H::revisionOf(context, 1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("operations.items[0].image: No file of the script has the index 1."));
}

void ContentMcpTest::scriptImageMinusOne()
{
    // -1 is what a command of the editor writes into its JSON (its file is not there)
    pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    context.images.push_back(H::createPng());
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_image\",\"parent\":\"p1:1\",\"image\":-1,\"matrix\":[20,0,0,20,100,100]}]}").arg(H::revisionOf(context, 1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("operations.items[0].image: No file of the script has the index -1."));
}

void ContentMcpTest::scriptImagesUnused()
{
    pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    context.images.push_back(H::createPng());
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"delete\",\"ids\":[\"%2\"]}]}").arg(H::revisionOf(context, 1), H::pathIds(context).value(0));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
}

void ContentMcpTest::listRefusesImages()
{
    pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    context.images.push_back(H::createPng());
    for (const char* section : { "pages", "layers", "structure" })
    {
        const pdf::PDFDocumentToolResult result = H::run(context, H::listParameters(QString::fromLatin1(section)));
        QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
        QCOMPARE(result.message, QStringLiteral("The mode list takes no image files."));
    }
}

void ContentMcpTest::scriptFontFamilyNotInstalled()
{
    // A family the system does not have is substituted, and the result names it
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":100,\"text\":\"Hi\",\"fontFamily\":\"No Such Family 7f3a\"}]}").arg(H::revisionOf(context, 1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("fontsNotInstalled")).toArray(), QJsonArray({ QJsonObject({ { "index", 0 }, { "family", "No Such Family 7f3a" } }) }));
}

void ContentMcpTest::scriptFontFamilyDefault()
{
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QString script = QStringLiteral("{\"revisions\":{\"1\":\"%1\"},\"items\":[{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":100,\"text\":\"Hi\"}]}").arg(H::revisionOf(context, 1));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QVERIFY(!result.data.contains(QStringLiteral("fontsNotInstalled")));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Fix wave of stage E6 (FX35): the bounds of the script check, the revisions, the listing of the structure, and what
//  the image of a page cannot show (pdfcontentmcp.h, contract 2, "What the image of a page cannot show")
// ---------------------------------------------------------------------------------------------------------------------

void ContentMcpTest::scriptKeyBoundedByWork()
{
    // R33-1: the walk composes a path only for an error. A valid item of 100 000 values composes none.
    const QString path = QStringLiteral("operations.items[0]");
    QJsonArray numbers;
    QJsonArray refused;
    for (int i = 0; i < 100000; ++i)
    {
        numbers.append(0);
        refused.append(QStringLiteral("a\u0007"));
    }

    quint64 before = pdf::PDFContentMcp::getComposedPathCount();
    QVERIFY(pdf::PDFContentMcp::checkItemTexts(QJsonObject({ { "type", "delete" }, { "matrices", numbers } }), path).isEmpty());
    QCOMPARE(pdf::PDFContentMcp::getComposedPathCount() - before, quint64(0));

    // A key of 65 characters (MAXIMUM_KEY_LENGTH 64) is refused before its value is walked: one error, one path, the key
    // quoted by its first 31 characters and "…" (32 characters); its 100 000 refused strings are never looked at
    const QString longKey(65, QLatin1Char('k'));
    before = pdf::PDFContentMcp::getComposedPathCount();
    QCOMPARE(pdf::PDFContentMcp::checkItemTexts(QJsonObject({ { "type", "delete" }, { longKey, refused } }), path),
             QStringList({ path + QStringLiteral(": The key “") + QString(31, QLatin1Char('k')) + QStringLiteral("…” is longer than 64 characters.") }));
    QCOMPARE(pdf::PDFContentMcp::getComposedPathCount() - before, quint64(1));

    // 64 characters is the bound itself: the value is walked and its path names the key whole
    const QString boundKey(64, QLatin1Char('k'));
    QCOMPARE(pdf::PDFContentMcp::checkItemTexts(QJsonObject({ { "type", "delete" }, { boundKey, QJsonArray({ QStringLiteral("a\u0007") }) } }), path),
             QStringList({ path + QStringLiteral(".") + boundKey + QStringLiteral("[0]: The text contains the character U+0007, which is not allowed.") }));

    // The reader of a script gives the same error
    std::vector<QString> errors;
    QVERIFY(!pdf::PDFContentJson::readScript(QStringLiteral("{\"items\":[{\"type\":\"delete\",\"%1\":1}]}").arg(longKey), &errors).has_value());
    QCOMPARE(errors, std::vector<QString>({ path + QStringLiteral(": The key “") + QString(31, QLatin1Char('k')) + QStringLiteral("…” is longer than 64 characters.") }));
}

void ContentMcpTest::scriptQuotedKeysSanitized()
{
    // R33-10: every error text of the script path quotes a key or a value without control and format characters, at
    // most 32 characters (PDFDocumentToolParameterDefinition::sanitizeForMessage)
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));

    // An unknown key of a creator (PDFContentCommandJson::checkKeys): U+202E removed
    pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(QStringLiteral("{\"items\":[{\"type\":\"add_layer\",\"name\":\"N\",\"x\\u202ey\":1}]}")));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("operations.items[0]: The operation has an unknown key “xy”."));

    // An unknown type (PDFContentCommandFactory::fromJson): cut to 31 characters and "…"
    result = H::run(context, H::scriptParameters(QStringLiteral("{\"items\":[{\"type\":\"%1\"}]}").arg(QString(40, QLatin1Char('x')))));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("operations.items[0].type: The operation “%1…” is not known.").arg(QString(31, QLatin1Char('x'))));

    // A key in the path of check 5: U+202E removed from the path
    const QString key = QStringLiteral("wr") + QChar(0x202E) + QStringLiteral("ap");
    const QJsonObject item({ { "type", "add_text" }, { key, QJsonObject({ { "text", QStringLiteral("a\u0007") } }) } });
    QCOMPARE(pdf::PDFContentMcp::checkItemTexts(item, QStringLiteral("operations.items[0]")),
             QStringList({ QStringLiteral("operations.items[0].wrap.text: The text contains the character U+0007, which is not allowed.") }));
}

void ContentMcpTest::listPatternCellInsideCellRevision()
{
    // R33-11: the page paints with /P0 (5); the cell of P0 paints with /P1 (6) and /P2 (7); the cell of P1 paints with
    // /P2 (a cell reached by two paths) and names /P0 in its resources (a cycle). P2 is reached only through cells: a
    // change of its stream changes the revision of the page.
    const auto create = [](const QByteArray& cellOfP2)
    {
        QList<QByteArray> objects = H::pagesObjects({ "/Pattern cs /P0 scn 10 10 100 100 re f" }, { "<< /Pattern << /P0 5 0 R >> >>" }, QByteArray());
        const QByteArray tiling("/Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 20 20] /XStep 20 /YStep 20 ");
        objects << H::stream(tiling + "/Resources << /Pattern << /P1 6 0 R /P2 7 0 R >> >>", "/Pattern cs /P1 scn 0 0 10 10 re f /P2 scn 10 10 10 10 re f");   // 5
        objects << H::stream(tiling + "/Resources << /Pattern << /P2 7 0 R /P0 5 0 R >> >>", "/Pattern cs /P2 scn 0 0 5 5 re f");                              // 6
        objects << H::stream(tiling + "/Resources << >>", cellOfP2);                                                                                         // 7
        return H::contextOf(H::createDocument(objects));
    };

    const pdf::PDFDocumentToolContext first = create("0 0 2 2 re f");
    const pdf::PDFDocumentToolContext changed = create("0 0 3 3 re f");
    const QString revision = H::revisionOf(first, 1);
    QCOMPARE(revision.size(), 64);
    QCOMPARE(H::revisionOf(first, 1), revision);
    QVERIFY(H::revisionOf(changed, 1) != revision);

    // The listed revision is the revision of apply; on the changed document it is stale
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(revision), { QStringLiteral("{\"type\":\"delete\",\"ids\":[\"%1\"]}").arg(H::pathIds(first).value(0)) });
    const pdf::PDFDocumentToolResult applied = H::run(first, H::scriptParameters(script));
    QVERIFY2(applied.isSuccess(), H::dump(applied).constData());
    const pdf::PDFDocumentToolResult stale = H::run(changed, H::scriptParameters(script));
    QVERIFY(stale.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(stale.message, QStringLiteral("The document changed in the meantime."));
}

void ContentMcpTest::listStructureVisitsOnlyWindow()
{
    // R33-12: Root 7 > Document 8 > (S1 9, S2 10, S3 11), each section with 300 paragraphs (12 ... 911; S1 has 12 ...
    // 311, S2 312 ... 611). The listing visits the elements before the window and in it, never the ones after it.
    QList<QByteArray> objects = H::pagesObjects({ H::threeSquares(), H::threeSquares() }, {}, "/StructTreeRoot 7 0 R");
    objects << "<< /Type /StructTreeRoot /K [8 0 R] >>";                                 // 7
    objects << "<< /Type /StructElem /S /Document /P 7 0 R /K [9 0 R 10 0 R 11 0 R] >>"; // 8
    for (int section = 0; section < 3; ++section)
    {
        QByteArray kids;
        for (int i = 0; i < 300; ++i)
        {
            kids += QByteArray::number(12 + 300 * section + i) + " 0 R ";
        }
        objects << "<< /Type /StructElem /S /Sect /P 8 0 R /K [" + kids + "] >>";      // 9, 10, 11
    }
    for (int section = 0; section < 3; ++section)
    {
        for (int i = 0; i < 300; ++i)
        {
            objects << "<< /Type /StructElem /S /P /P " + QByteArray::number(9 + section) + " 0 R >>";
        }
    }
    QCOMPARE(objects.size(), 911);
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const auto list = [&context](int offset, int maximum)
    {
        return H::run(context, H::listParameters(QStringLiteral("structure"), { { "depth", 16 }, { "offset", offset }, { "maximumObjects", maximum } })).data.value(QStringLiteral("structure")).toObject();
    };

    // The first window of 5: Document, S1 and its first three paragraphs - exactly these 5 elements are visited
    quint64 before = pdf::PDFContentMcp::getStructureVisitedCount();
    QJsonObject structure = list(0, 5);
    QCOMPARE(pdf::PDFContentMcp::getStructureVisitedCount() - before, quint64(5));
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:8", "tag:9", "tag:12", "tag:13", "tag:14" }));
    QCOMPARE(structure.value(QStringLiteral("nextOffset")).toInt(), 5);
    QCOMPARE(structure.value(QStringLiteral("count")).toInt(), 904);

    // Offset 10: the elements 10 ... 14 of the order are the paragraphs 20 ... 24 (8 and 9 are partial); the count of a
    // subtree stops as soon as it exceeds the offset left - far fewer visits than the 903 elements below Document
    before = pdf::PDFContentMcp::getStructureVisitedCount();
    structure = list(10, 5);
    QVERIFY2(pdf::PDFContentMcp::getStructureVisitedCount() - before < 100, qPrintable(QString::number(pdf::PDFContentMcp::getStructureVisitedCount() - before)));
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:20", "tag:21", "tag:22", "tag:23", "tag:24" }));
    QCOMPARE(structure.value(QStringLiteral("nextOffset")).toInt(), 15);

    // Offset 302 skips S1 whole (Document 1 + S1 1 + 300 paragraphs): S2 and its first paragraph
    structure = list(302, 2);
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:10", "tag:312" }));
    QCOMPARE(structure.value(QStringLiteral("nextOffset")).toInt(), 304);

    // The last window: nothing after it, no nextOffset
    structure = list(900, 10);
    QCOMPARE(H::elementIds(structure.value(QStringLiteral("items")).toArray()), QStringList({ "tag:908", "tag:909", "tag:910", "tag:911" }));
    QVERIFY(!structure.contains(QStringLiteral("nextOffset")));
}

void ContentMcpTest::scriptRootPlaceNeedsRevision()
{
    // R33-15: "root" with an index is a place in the reading order of a document with a structure tree - it needs the
    // revision of the tags; appending (no index, or -1) needs none
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const auto addTag = [&context](const QString& index, const QString& revisions)
    {
        return H::run(context, H::scriptParameters(H::script(revisions, { QStringLiteral("{\"type\":\"add_tag\",\"parent\":\"root\",\"tagType\":\"Sect\"%1}").arg(index) })));
    };

    const pdf::PDFDocumentToolResult refused = addTag(QStringLiteral(",\"index\":0"), QString());
    QVERIFY(refused.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(refused.message, QStringLiteral("operations.items[0].parent: The script has to give the revision of the tags (the section structure of the mode list)."));
    QVERIFY(refused.documents.empty());

    const pdf::PDFDocumentToolResult appended = addTag(QString(), QString());
    QVERIFY2(appended.isSuccess(), H::dump(appended).constData());
    const pdf::PDFDocumentToolResult appendedByIndex = addTag(QStringLiteral(",\"index\":-1"), QString());
    QVERIFY2(appendedByIndex.isSuccess(), H::dump(appendedByIndex).constData());
    const pdf::PDFDocumentToolResult placed = addTag(QStringLiteral(",\"index\":0"), QStringLiteral("\"structure\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("structure"))));
    QVERIFY2(placed.isSuccess(), H::dump(placed).constData());
}

void ContentMcpTest::scriptReplacementWritten()
{
    // R34-12: a replacement lists the whole text of its text object after the operation, once; an operation, which only
    // removes text, writes no item
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                     { QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":100,\"text\":\"Hello\",\"as\":\"t1\"}"),
                                       QStringLiteral("{\"type\":\"replace_text\",\"id\":\"t1\",\"first\":0,\"count\":0,\"text\":\"Oh\"}"),
                                       QStringLiteral("{\"type\":\"replace_text\",\"id\":\"t1\",\"first\":0,\"count\":2,\"text\":\"\"}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("text", 1, QStringLiteral("Hello")), H::written("text", 1, QStringLiteral("OhHello")) }));
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 2);
    QCOMPARE(result.data.value(QStringLiteral("operationCounts")).toObject(), QJsonObject({ { "add_text", 1 }, { "replace_text", 2 } }));
}

void ContentMcpTest::scriptTextsWrittenLayerNames()
{
    // The kind layer_name: "name" of add_layer, rename_layer, set_layer_properties - hidden items, no page
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayersDocument());
    const QString script = H::script(QStringLiteral("\"layers\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                     { QStringLiteral("{\"type\":\"add_layer\",\"name\":\"Draft marks\"}"),
                                       QStringLiteral("{\"type\":\"rename_layer\",\"layer\":\"layer:6\",\"name\":\"Bee\"}"),
                                       QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:7\",\"name\":\"Sea\",\"on\":false}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(),
             QJsonArray({ H::written("layer_name", 0, QStringLiteral("Draft marks")), H::written("layer_name", 0, QStringLiteral("Bee")), H::written("layer_name", 0, QStringLiteral("Sea")) }));
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 3);

    // "layersChanged" in the order of the script: the new layer with its states after (no "from"), the rename without
    // a state, C switched off; no page draws a layer of this document
    const QJsonArray expected = {
        QJsonObject({ { "name", "Draft marks" }, { "change", "added" }, { "on", QJsonObject({ { "to", true } }) }, { "print", QJsonObject({ { "to", "unset" } }) },
                      { "export", QJsonObject({ { "to", "unset" } }) }, { "pages", 0 } }),
        QJsonObject({ { "name", "Bee" }, { "change", "changed" }, { "pages", 0 } }),
        QJsonObject({ { "name", "Sea" }, { "change", "changed" }, { "on", QJsonObject({ { "from", true }, { "to", false } }) }, { "pages", 0 } })
    };
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray(), expected);
    QCOMPARE(result.data.value(QStringLiteral("pagesChangedByLayers")).toArray(), QJsonArray());
}

void ContentMcpTest::scriptTextsWrittenTagTexts()
{
    // The kinds tag_title, tag_alt, tag_actual_text, tag_expanded, tag_lang (set_tag_properties, one item per key) and
    // tag_type (a type, which is no standard structure type of ISO 32000-2, 14.8.4); a standard type writes no item
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createStructureDocument());
    const QString script = H::script(QStringLiteral("\"structure\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("structure"))),
                                     { QStringLiteral("{\"type\":\"set_tag_properties\",\"tags\":[\"tag:10\",\"tag:9\"],\"title\":\"T\",\"alt\":\"A\",\"actualText\":\"X\",\"expanded\":\"E\",\"lang\":\"cs\"}"),
                                       QStringLiteral("{\"type\":\"add_tag\",\"parent\":\"root\",\"tagType\":\"Custom\"}"),
                                       QStringLiteral("{\"type\":\"add_tag\",\"parent\":\"root\",\"tagType\":\"Sect\"}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(),
             QJsonArray({ H::written("tag_title", 0, QStringLiteral("T")), H::written("tag_alt", 0, QStringLiteral("A")), H::written("tag_actual_text", 0, QStringLiteral("X")),
                          H::written("tag_expanded", 0, QStringLiteral("E")), H::written("tag_lang", 0, QStringLiteral("cs")), H::written("tag_type", 0, QStringLiteral("Custom")) }));
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 6);
}

void ContentMcpTest::scriptTextsWrittenArtifactSubtype()
{
    // The kind artifact_subtype: a subtype of mark_artifact, which Table 363 does not name; Footer writes no item
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QStringList paths = H::pathIds(context);
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                     { QStringLiteral("{\"type\":\"mark_artifact\",\"ids\":[\"%1\"],\"artifact\":\"Pagination\",\"subtype\":\"Stamp\"}").arg(paths.value(0)),
                                       QStringLiteral("{\"type\":\"mark_artifact\",\"ids\":[\"%1\"],\"artifact\":\"Pagination\",\"subtype\":\"Footer\"}").arg(paths.value(1)) });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("artifact_subtype", 0, QStringLiteral("Stamp")) }));
}

void ContentMcpTest::scriptTextsWrittenGlyphUnicode()
{
    // The kind glyph_unicode: the new Unicode value of a glyph, with the page of its text
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createType3Document("BT /T3 10 Tf 10 10 Td (A) Tj ET"));
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                     { QStringLiteral("{\"type\":\"set_glyph_unicode\",\"id\":\"%1\",\"item\":0,\"unicode\":\"Z\"}").arg(H::textIds(context).value(0)) });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("glyph_unicode", 1, QStringLiteral("Z")) }));
}

void ContentMcpTest::scriptInvisibleTextAfterTwenty()
{
    // R34-2: 20 visible texts, then a text written into a text object in the mode 3: the invisible item is decided for
    // every text and listed first; the 20 visible ones follow (the cap of the visible texts)
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createType3Document("BT /T3 10 Tf 3 Tr 10 10 Td (A) Tj ET 0 0 5 5 re f"));
    QStringList items;
    for (int i = 1; i <= 20; ++i)
    {
        items << QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":%1,\"text\":\"T%2\"}").arg(5 * i + 20).arg(i);
    }
    items << QStringLiteral("{\"type\":\"set_text\",\"id\":\"%1\",\"text\":\"AA\"}").arg(H::textIds(context).value(0));
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)), items)));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());

    const QJsonArray texts = result.data.value(QStringLiteral("textsWritten")).toArray();
    QCOMPARE(texts.size(), 21);
    QCOMPARE(texts[0].toObject(), H::written("text", 1, QStringLiteral("AA"), true));
    QCOMPARE(texts[1].toObject(), H::written("text", 1, QStringLiteral("T1")));
    QCOMPARE(texts[20].toObject(), H::written("text", 1, QStringLiteral("T20")));
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 21);
    QCOMPARE(result.data.value(QStringLiteral("textsInvisibleCount")).toInt(), 1);
}

void ContentMcpTest::scriptHiddenTextsBound()
{
    // Hidden items are never cut: 21 of them refuse the script as a whole; 20 are listed
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayersDocument());
    const auto addLayers = [&context](int count)
    {
        QStringList items;
        for (int i = 1; i <= count; ++i)
        {
            items << QStringLiteral("{\"type\":\"add_layer\",\"name\":\"L%1\"}").arg(i);
        }
        return H::run(context, H::scriptParameters(H::script(QString(), items)));
    };

    const pdf::PDFDocumentToolResult refused = addLayers(21);
    QVERIFY(refused.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(refused.message, QStringLiteral("The operations write 21 text(s), which the pages do not show; one call writes at most 20 of them – split the script."));
    QVERIFY(refused.documents.empty());

    const pdf::PDFDocumentToolResult written = addLayers(20);
    QVERIFY2(written.isSuccess(), H::dump(written).constData());
    QCOMPARE(written.data.value(QStringLiteral("textsWritten")).toArray().size(), 20);
    QCOMPARE(written.data.value(QStringLiteral("textsWrittenCount")).toInt(), 20);
}

void ContentMcpTest::scriptInvisibleAfterSplit()
{
    // R33-6: a text object with a visible run "AA" and a run "AA" in the mode 3. "A" is typed at its start (the item:
    // its whole text "AAAAA" after the operation), then split_text moves the text behind the position 3 - the
    // invisible run - into a new text object. The written object is visible after the run; the new one is invisible
    // and listed as its own item, first.
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createType3Document("BT /T3 10 Tf 10 10 Td (AA) Tj 3 Tr (AA) Tj ET"));
    const QString text = H::textIds(context).value(0);
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                     { QStringLiteral("{\"type\":\"replace_text\",\"id\":\"%1\",\"first\":0,\"count\":0,\"text\":\"A\"}").arg(text),
                                       QStringLiteral("{\"type\":\"split_text\",\"id\":\"%1\",\"position\":3}").arg(text) });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("text", 1, QStringLiteral("AA"), true), H::written("text", 1, QStringLiteral("AAAAA")) }));
    QCOMPARE(result.data.value(QStringLiteral("textsInvisibleCount")).toInt(), 1);
}

void ContentMcpTest::scriptInvisibleAfterCopyAndDelete()
{
    // R33-6: a copy of a text object in the mode 3, then the original deleted: the copy the script added is invisible
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createType3Document("BT /T3 10 Tf 3 Tr 10 10 Td (AA) Tj ET 0 0 5 5 re f"));
    const QString text = H::textIds(context).value(0);
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                     { QStringLiteral("{\"type\":\"copy\",\"ids\":[\"%1\"],\"parent\":\"p1:1\",\"index\":0}").arg(text),
                                       QStringLiteral("{\"type\":\"delete\",\"ids\":[\"%1\"]}").arg(text) });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("text", 1, QStringLiteral("AA"), true) }));
    QCOMPARE(result.data.value(QStringLiteral("textsInvisibleCount")).toInt(), 1);
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 1);
}

void ContentMcpTest::scriptInvisibleAfterMerge()
{
    // R33-6: a visible text object and one in the mode 3 merged: the merged object has the invisible run
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createType3Document("BT /T3 10 Tf 10 10 Td (AA) Tj ET BT /T3 10 Tf 3 Tr 10 50 Td (AA) Tj ET"));
    const QStringList texts = H::textIds(context);
    QCOMPARE(texts.size(), 2);
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)), { QStringLiteral("{\"type\":\"merge_texts\",\"ids\":[\"%1\",\"%2\"]}").arg(texts[0], texts[1]) });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("text", 1, QStringLiteral("AAAA"), true) }));
    QCOMPARE(result.data.value(QStringLiteral("textsInvisibleCount")).toInt(), 1);
}

void ContentMcpTest::scriptLayerSwitchedOffChangesPages()
{
    // The layer A (object 9) is drawn by the pages 1 and 3 of 3: switched off, their image changes without a written
    // content stream - both are changed pages, by the layer
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayerUseDocument(3, { 1, 3 }));
    const QString script = H::script(QStringLiteral("\"layers\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                     { QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:9\",\"on\":false}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 1, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("pagesChangedByLayers")).toArray(), QJsonArray({ 1, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray(),
             QJsonArray({ QJsonObject({ { "name", "A" }, { "change", "changed" }, { "on", QJsonObject({ { "from", true }, { "to", false } }) }, { "pages", 2 } }) }));
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray());
}

void ContentMcpTest::scriptLayerPrintStateChangesPages()
{
    // The print state of A: the print of the pages 1 and 3 changes (ISO 32000-2, 8.11.4.4, the usage Print)
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayerUseDocument(3, { 1, 3 }));
    const QString script = H::script(QStringLiteral("\"layers\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                     { QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:9\",\"print\":\"off\"}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 1, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray(),
             QJsonArray({ QJsonObject({ { "name", "A" }, { "change", "changed" }, { "print", QJsonObject({ { "from", "unset" }, { "to", "off" } }) }, { "pages", 2 } }) }));
}

void ContentMcpTest::scriptLayerDeletedKeepChangesPages()
{
    // delete_layer with "content": "keep": the content of A is always visible then (contract 6 of the layer commands) -
    // the pages 1 and 3 change though no content stream is written
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayerUseDocument(3, { 1, 3 }));
    const QString script = H::script(QStringLiteral("\"layers\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                     { QStringLiteral("{\"type\":\"delete_layer\",\"layer\":\"layer:9\",\"content\":\"keep\"}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 1, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("pagesChangedByLayers")).toArray(), QJsonArray({ 1, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray(), QJsonArray({ QJsonObject({ { "name", "A" }, { "change", "deleted" }, { "pages", 2 } }) }));
}

void ContentMcpTest::scriptLayerRenameChangesNoPage()
{
    // A rename changes no image: no changed page; the name is a written text
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayerUseDocument(3, { 1, 3 }));
    const QString script = H::script(QStringLiteral("\"layers\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                     { QStringLiteral("{\"type\":\"rename_layer\",\"layer\":\"layer:9\",\"name\":\"A2\"}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray());
    QCOMPARE(result.data.value(QStringLiteral("pagesChangedByLayers")).toArray(), QJsonArray());
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray(), QJsonArray({ QJsonObject({ { "name", "A2" }, { "change", "changed" }, { "pages", 2 } }) }));
    QCOMPARE(result.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("layer_name", 0, QStringLiteral("A2")) }));
}

void ContentMcpTest::scriptLayerPagesBound()
{
    // The layer A drawn by 21 pages: switching it off changes 21 pages - refused, the error names the layer; 20 pass
    const auto switchOff = [](int pageCount)
    {
        std::set<int> pages;
        for (int i = 1; i <= pageCount; ++i)
        {
            pages.insert(i);
        }
        const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayerUseDocument(pageCount, pages));
        const QString script = H::script(QStringLiteral("\"layers\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                         { QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:%1\",\"on\":false}").arg(3 + 2 * pageCount) });
        return H::run(context, H::scriptParameters(script));
    };

    const pdf::PDFDocumentToolResult refused = switchOff(21);
    QVERIFY(refused.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(refused.message, QStringLiteral("The change of the layer “A” changes 21 page(s); one call changes at most 20."));
    QVERIFY(refused.documents.empty());

    const pdf::PDFDocumentToolResult written = switchOff(20);
    QVERIFY2(written.isSuccess(), H::dump(written).constData());
    QCOMPARE(written.data.value(QStringLiteral("pagesChanged")).toArray().size(), 20);
}

void ContentMcpTest::scriptObjectInHiddenLayer()
{
    // A new layer off for the screen and on for the print (ISO 32000-2, 8.11.4.4): the path put into it is not in the
    // image of the page and prints - "objectsInHiddenLayers" names it
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayersDocument());
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                     { QStringLiteral("{\"type\":\"add_layer\",\"name\":\"Hidden\"}"),
                                       QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:new1\",\"on\":false,\"print\":\"on\"}"),
                                       QStringLiteral("{\"type\":\"add_path\",\"parent\":\"p1:1\",\"path\":[[\"re\",100,100,20,20]],\"fillColor\":\"#000000\",\"as\":\"t1\"}"),
                                       QStringLiteral("{\"type\":\"assign_layer\",\"ids\":[\"t1\"],\"layer\":\"layer:new1\"}") });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("objectsInHiddenLayers")).toArray(), QJsonArray({ QJsonObject({ { "layer", "Hidden" }, { "count", 1 } }) }));
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray(),
             QJsonArray({ QJsonObject({ { "name", "Hidden" }, { "change", "added" }, { "on", QJsonObject({ { "to", false } }) }, { "print", QJsonObject({ { "to", "on" } }) },
                                        { "export", QJsonObject({ { "to", "unset" } }) }, { "pages", 1 } }) }));

    // The same path without the layer: nothing hidden
    const QString visible = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                      { QStringLiteral("{\"type\":\"add_path\",\"parent\":\"p1:1\",\"path\":[[\"re\",100,100,20,20]],\"fillColor\":\"#000000\"}") });
    const pdf::PDFDocumentToolResult plain = H::run(context, H::scriptParameters(visible));
    QVERIFY2(plain.isSuccess(), H::dump(plain).constData());
    QVERIFY(!plain.data.contains(QStringLiteral("objectsInHiddenLayers")));
}

void ContentMcpTest::scriptHiddenTextWhole_data()
{
    QTest::addColumn<QString>("document");
    QTest::addColumn<QString>("item");
    QTest::addColumn<int>("length");
    QTest::addColumn<QString>("kind");
    QTest::addColumn<int>("page");

    // R35-1: every hidden kind once, its value whole - 1 024 characters (PDFContentMcp::MAXIMUM_HIDDEN_TEXT_LENGTH, far
    // above the cut of a visible text, 256), or, for a kind whose command has a lower bound of its own (a structure
    // type and a subtype are names, a glyph has at most 256 characters of Unicode), a value at that bound
    QTest::newRow("layer_name") << "layers" << "{\"type\":\"add_layer\",\"name\":\"%1\"}" << 1024 << "layer_name" << 0;
    QTest::newRow("tag_title") << "structure" << "{\"type\":\"set_tag_properties\",\"tags\":[\"tag:10\"],\"title\":\"%1\"}" << 1024 << "tag_title" << 0;
    QTest::newRow("tag_alt") << "structure" << "{\"type\":\"set_tag_properties\",\"tags\":[\"tag:10\"],\"alt\":\"%1\"}" << 1024 << "tag_alt" << 0;
    QTest::newRow("tag_actual_text") << "structure" << "{\"type\":\"set_tag_properties\",\"tags\":[\"tag:10\"],\"actualText\":\"%1\"}" << 1024 << "tag_actual_text" << 0;
    QTest::newRow("tag_expanded") << "structure" << "{\"type\":\"set_tag_properties\",\"tags\":[\"tag:10\"],\"expanded\":\"%1\"}" << 1024 << "tag_expanded" << 0;
    QTest::newRow("tag_lang") << "structure" << "{\"type\":\"set_tag_properties\",\"tags\":[\"tag:10\"],\"lang\":\"%1\"}" << 1024 << "tag_lang" << 0;
    QTest::newRow("tag_type") << "structure" << "{\"type\":\"add_tag\",\"parent\":\"root\",\"tagType\":\"%1\"}" << 100 << "tag_type" << 0;
    QTest::newRow("artifact_subtype") << "page" << "{\"type\":\"mark_artifact\",\"ids\":[\"%2\"],\"artifact\":\"Pagination\",\"subtype\":\"%1\"}" << 100 << "artifact_subtype" << 0;
    QTest::newRow("glyph_unicode") << "type3" << "{\"type\":\"set_glyph_unicode\",\"id\":\"%2\",\"item\":0,\"unicode\":\"%1\"}" << 256 << "glyph_unicode" << 1;
    QTest::newRow("invisible_text") << "invisible" << "{\"type\":\"set_text\",\"id\":\"%2\",\"text\":\"%1\"}" << 1024 << "text" << 1;
}

void ContentMcpTest::scriptHiddenTextWhole()
{
    QFETCH(QString, document);
    QFETCH(QString, item);
    QFETCH(int, length);
    QFETCH(QString, kind);
    QFETCH(int, page);

    // The document of the kind, the revisions its operation needs, and the object it names (%2)
    pdf::PDFDocument pdf;
    if (document == QLatin1String("layers"))
    {
        pdf = H::createLayersDocument();
    }
    else if (document == QLatin1String("structure"))
    {
        pdf = H::createStructureDocument();
    }
    else if (document == QLatin1String("page"))
    {
        pdf = H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray()));
    }
    else if (document == QLatin1String("type3"))
    {
        pdf = H::createType3Document("BT /T3 10 Tf 10 10 Td (A) Tj ET");
    }
    else
    {
        pdf = H::createType3Document("BT /T3 10 Tf 3 Tr 10 10 Td (A) Tj ET 0 0 5 5 re f");
    }
    const pdf::PDFDocumentToolContext context = H::contextOf(pdf);

    QString revisions;
    QString target;
    if (document == QLatin1String("structure"))
    {
        revisions = QStringLiteral("\"structure\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("structure")));
    }
    else if (document != QLatin1String("layers"))
    {
        revisions = QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1));
        target = (document == QLatin1String("page")) ? H::pathIds(context).value(0) : H::textIds(context).value(0);
    }

    // A value without a space, so that the text check of a name passes ("A" for the Type 3 font, which has only it)
    const QString value(length, document == QLatin1String("type3") || document == QLatin1String("invisible") ? QLatin1Char('A') : QLatin1Char('x'));
    const QString operation = item.contains(QStringLiteral("%2")) ? item.arg(value, target) : item.arg(value);
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(H::script(revisions, { operation })));
    QVERIFY2(result.isSuccess(), H::dump(result).left(2000).constData());

    // Listed whole: its whole text and its length
    const QJsonArray texts = result.data.value(QStringLiteral("textsWritten")).toArray();
    QCOMPARE(texts.size(), 1);
    QCOMPARE(texts[0].toObject(), H::written(kind.toLatin1().constData(), page, value, document == QLatin1String("invisible")));
}

void ContentMcpTest::scriptHiddenTextTooLong_data()
{
    QTest::addColumn<QString>("document");
    QTest::addColumn<QString>("kind");

    // R35-1: a hidden item of 1 025 characters - a text of a tag and an invisible text of the page
    QTest::newRow("tag_actual_text") << "structure" << "tag_actual_text";
    QTest::newRow("invisible_text") << "invisible" << "text";
}

void ContentMcpTest::scriptHiddenTextTooLong()
{
    QFETCH(QString, document);
    QFETCH(QString, kind);

    const bool isStructure = document == QLatin1String("structure");
    const pdf::PDFDocumentToolContext context = H::contextOf(isStructure ? H::createStructureDocument() : H::createType3Document("BT /T3 10 Tf 3 Tr 10 10 Td (A) Tj ET 0 0 5 5 re f"));
    const QString value(1025, QLatin1Char('A'));
    const QString script = isStructure ? H::script(QStringLiteral("\"structure\":\"%1\"").arg(H::sectionRevisionOf(context, QStringLiteral("structure"))),
                                                   { QStringLiteral("{\"type\":\"set_tag_properties\",\"tags\":[\"tag:10\"],\"actualText\":\"%1\"}").arg(value) })
                                       : H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                                   { QStringLiteral("{\"type\":\"set_text\",\"id\":\"%1\",\"text\":\"%2\"}").arg(H::textIds(context).value(0), value) });

    // The script fails as a whole: nothing written, the error names the kind, the length and the bound
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY(result.documents.empty());
    // (%Ln: the count in the default locale, as tr writes it)
    QCOMPARE(result.message, QStringLiteral("The operations write a text of the kind %1 with %2 character(s), which the pages do not show; such a text has at most 1024 characters – shorten the text.")
                                 .arg(kind, QLocale().toString(1025)));
}

void ContentMcpTest::scriptTextInHiddenLayerAfterTwenty()
{
    // R35-2 (the example of the review): a new layer "Print" off on screen and on for the print; 20 visible texts; a
    // 21st text moved into "Print". The image of the page does not draw it: it is a hidden item, listed right after the
    // name of the layer (the hidden items in the order of the operations), never behind "and N more"
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createLayersDocument());
    QStringList items;
    items << QStringLiteral("{\"type\":\"add_layer\",\"name\":\"Print\"}");
    items << QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:new1\",\"on\":false,\"print\":\"on\"}");
    for (int i = 1; i <= 20; ++i)
    {
        items << QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":10,\"y\":%1,\"text\":\"T%2\"}").arg(5 * i + 20).arg(i);
    }
    items << QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":100,\"y\":20,\"text\":\"Approved for payment\",\"as\":\"t21\"}");
    items << QStringLiteral("{\"type\":\"assign_layer\",\"ids\":[\"t21\"],\"layer\":\"layer:new1\"}");
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)), items)));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());

    const QJsonArray texts = result.data.value(QStringLiteral("textsWritten")).toArray();
    QCOMPARE(texts.size(), 22);
    QCOMPARE(texts[0].toObject(), H::written("layer_name", 0, QStringLiteral("Print")));
    QCOMPARE(texts[1].toObject(), H::writtenInLayer(1, QStringLiteral("Approved for payment"), QStringLiteral("Print")));
    QCOMPARE(texts[2].toObject(), H::written("text", 1, QStringLiteral("T1")));
    QCOMPARE(texts[21].toObject(), H::written("text", 1, QStringLiteral("T20")));
    QCOMPARE(result.data.value(QStringLiteral("textsWrittenCount")).toInt(), 22);
    QCOMPARE(result.data.value(QStringLiteral("objectsInHiddenLayers")).toArray(), QJsonArray({ QJsonObject({ { "layer", "Print" }, { "count", 1 } }) }));
}

void ContentMcpTest::scriptHiddenByStatesOfTab()
{
    // R35-3: "hidden on screen" by the states the preview draws - the state of the tab for a layer the script does not
    // change (PDFDocumentToolRenderContext::layerStates, plain values of the bridge), else the default configuration
    const auto runWith = [](bool isOnInDocument, std::optional<pdf::OCState> tabState)
    {
        pdf::PDFDocumentToolContext context = H::contextOf(H::createOneLayerDocument(isOnInDocument, QByteArray(), QByteArray()));
        if (tabState)
        {
            context.rendering.layerStates = std::map<pdf::PDFObjectReference, pdf::OCState>{ { pdf::PDFObjectReference(5, 0), *tabState } };
        }
        const QString script = H::script(QStringLiteral("\"1\":\"%1\",\"layers\":\"%2\"").arg(H::revisionOf(context, 1), H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                         { QStringLiteral("{\"type\":\"add_text\",\"parent\":\"p1:1\",\"x\":100,\"y\":20,\"text\":\"Note\",\"as\":\"t1\"}"),
                                           QStringLiteral("{\"type\":\"add_path\",\"parent\":\"p1:1\",\"path\":[[\"re\",100,100,20,20]],\"fillColor\":\"#000000\",\"as\":\"q1\"}"),
                                           QStringLiteral("{\"type\":\"assign_layer\",\"ids\":[\"t1\",\"q1\"],\"layer\":\"layer:5\"}") });
        return H::run(context, H::scriptParameters(script));
    };

    // Default ON, the tab OFF: the text and the path are not in the image - the text is a hidden item, both objects
    // are named
    const pdf::PDFDocumentToolResult tabOff = runWith(true, pdf::OCState::OFF);
    QVERIFY2(tabOff.isSuccess(), H::dump(tabOff).constData());
    QCOMPARE(tabOff.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::writtenInLayer(1, QStringLiteral("Note"), QStringLiteral("A")) }));
    QCOMPARE(tabOff.data.value(QStringLiteral("objectsInHiddenLayers")).toArray(), QJsonArray({ QJsonObject({ { "layer", "A" }, { "count", 2 } }) }));

    // Default ON without a tab: in the image
    const pdf::PDFDocumentToolResult noTab = runWith(true, std::nullopt);
    QVERIFY2(noTab.isSuccess(), H::dump(noTab).constData());
    QCOMPARE(noTab.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("text", 1, QStringLiteral("Note")) }));
    QVERIFY(!noTab.data.contains(QStringLiteral("objectsInHiddenLayers")));

    // Default OFF, the tab ON: the preview draws the objects - nothing is named
    const pdf::PDFDocumentToolResult tabOn = runWith(false, pdf::OCState::ON);
    QVERIFY2(tabOn.isSuccess(), H::dump(tabOn).constData());
    QCOMPARE(tabOn.data.value(QStringLiteral("textsWritten")).toArray(), QJsonArray({ H::written("text", 1, QStringLiteral("Note")) }));
    QVERIFY(!tabOn.data.contains(QStringLiteral("objectsInHiddenLayers")));

    // Default OFF without a tab: hidden
    const pdf::PDFDocumentToolResult offNoTab = runWith(false, std::nullopt);
    QVERIFY2(offNoTab.isSuccess(), H::dump(offNoTab).constData());
    QCOMPARE(offNoTab.data.value(QStringLiteral("objectsInHiddenLayers")).toArray(), QJsonArray({ QJsonObject({ { "layer", "A" }, { "count", 2 } }) }));
}

void ContentMcpTest::scriptViewStateWithoutUsageApplication()
{
    // R35 "untested 6": /ViewState /OFF of a layer, which is on in /D. The renderer of PDF4QT applies a /ViewState only
    // through /AS of the event View (PDFOptionalContentActivity::applyConfiguration; ISO 32000-2, 8.11.4.4: the usage
    // application dictionary says which groups the usage of an event sets) - without /AS the object is drawn
    const auto runWith = [](const QByteArray& configurationEntries)
    {
        const pdf::PDFDocumentToolContext context = H::contextOf(H::createOneLayerDocument(true, "/Usage << /View << /ViewState /OFF >> >>", configurationEntries));
        const QString script = H::script(QStringLiteral("\"1\":\"%1\",\"layers\":\"%2\"").arg(H::revisionOf(context, 1), H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                         { QStringLiteral("{\"type\":\"add_path\",\"parent\":\"p1:1\",\"path\":[[\"re\",100,100,20,20]],\"fillColor\":\"#000000\",\"as\":\"q1\"}"),
                                           QStringLiteral("{\"type\":\"assign_layer\",\"ids\":[\"q1\"],\"layer\":\"layer:5\"}") });
        return H::run(context, H::scriptParameters(script));
    };

    const pdf::PDFDocumentToolResult withoutApplication = runWith(QByteArray());
    QVERIFY2(withoutApplication.isSuccess(), H::dump(withoutApplication).constData());
    QVERIFY(!withoutApplication.data.contains(QStringLiteral("objectsInHiddenLayers")));

    const pdf::PDFDocumentToolResult withApplication = runWith("/AS [<< /Event /View /OCGs [5 0 R] /Category [/View] >>]");
    QVERIFY2(withApplication.isSuccess(), H::dump(withApplication).constData());
    QCOMPARE(withApplication.data.value(QStringLiteral("objectsInHiddenLayers")).toArray(), QJsonArray({ QJsonObject({ { "layer", "A" }, { "count", 1 } }) }));

    // A layer off in /D switched on by the script: /AS of the event View still sets it by its /ViewState /OFF (the
    // renderer applies /AS after /ON and /OFF) - hidden; without /AS it is on - drawn
    const auto switchOnWith = [](const QByteArray& configurationEntries)
    {
        const pdf::PDFDocumentToolContext context = H::contextOf(H::createOneLayerDocument(false, "/Usage << /View << /ViewState /OFF >> >>", configurationEntries));
        const QString script = H::script(QStringLiteral("\"1\":\"%1\",\"layers\":\"%2\"").arg(H::revisionOf(context, 1), H::sectionRevisionOf(context, QStringLiteral("layers"))),
                                         { QStringLiteral("{\"type\":\"set_layer_properties\",\"layer\":\"layer:5\",\"on\":true}"),
                                           QStringLiteral("{\"type\":\"add_path\",\"parent\":\"p1:1\",\"path\":[[\"re\",100,100,20,20]],\"fillColor\":\"#000000\",\"as\":\"q1\"}"),
                                           QStringLiteral("{\"type\":\"assign_layer\",\"ids\":[\"q1\"],\"layer\":\"layer:5\"}") });
        return H::run(context, H::scriptParameters(script));
    };
    const pdf::PDFDocumentToolResult onWithApplication = switchOnWith("/AS [<< /Event /View /OCGs [5 0 R] /Category [/View] >>]");
    QVERIFY2(onWithApplication.isSuccess(), H::dump(onWithApplication).constData());
    QCOMPARE(onWithApplication.data.value(QStringLiteral("objectsInHiddenLayers")).toArray(), QJsonArray({ QJsonObject({ { "layer", "A" }, { "count", 1 } }) }));
    const pdf::PDFDocumentToolResult onWithoutApplication = switchOnWith(QByteArray());
    QVERIFY2(onWithoutApplication.isSuccess(), H::dump(onWithoutApplication).constData());
    QVERIFY(!onWithoutApplication.data.contains(QStringLiteral("objectsInHiddenLayers")));
}

void ContentMcpTest::drawnLayerStatesRule()
{
    // R35-3: the one rule of the preview and of the core. A kept its state (ON -> ON): the tab draws it OFF. B was
    // switched off by the script: its state after, whatever the tab says. C was deleted: not in the result. D is new:
    // its state after. E kept its state and the tab does not name it: its state.
    const pdf::PDFObjectReference a(1, 0);
    const pdf::PDFObjectReference b(2, 0);
    const pdf::PDFObjectReference c(3, 0);
    const pdf::PDFObjectReference d(4, 0);
    const pdf::PDFObjectReference e(5, 0);
    const std::map<pdf::PDFObjectReference, pdf::OCState> before = { { a, pdf::OCState::ON }, { b, pdf::OCState::ON }, { c, pdf::OCState::OFF }, { e, pdf::OCState::OFF } };
    const std::map<pdf::PDFObjectReference, pdf::OCState> after = { { a, pdf::OCState::ON }, { b, pdf::OCState::OFF }, { d, pdf::OCState::ON }, { e, pdf::OCState::OFF } };
    const std::map<pdf::PDFObjectReference, pdf::OCState> tab = { { a, pdf::OCState::OFF }, { b, pdf::OCState::ON }, { c, pdf::OCState::ON } };
    const std::map<pdf::PDFObjectReference, pdf::OCState> expected = { { a, pdf::OCState::OFF }, { b, pdf::OCState::OFF }, { d, pdf::OCState::ON }, { e, pdf::OCState::OFF } };
    QVERIFY(pdf::PDFDocumentToolContent::getDrawnLayerStates(before, after, tab) == expected);
    QVERIFY(pdf::PDFDocumentToolContent::getDrawnLayerStates(before, after, {}) == after);
}

void ContentMcpTest::scriptLayerPagesOfAnnotations()
{
    // R35-4: a layer used only by the /OC of annotations (ISO 32000-2, 8.11.3.3, 12.5.2): on 3 pages, the three pages
    // change by the layer and the layer is used on 3 pages; on 21 pages, the bound of the changed pages refuses it
    const pdf::PDFDocumentToolContext three = H::contextOf(H::createAnnotationLayerDocument(3));
    const pdf::PDFDocumentToolResult result = H::run(three, H::scriptParameters(H::switchOffScript(three, 9)));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 1, 2, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("pagesChangedByLayers")).toArray(), QJsonArray({ 1, 2, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray(),
             QJsonArray({ QJsonObject({ { "name", "A" }, { "change", "changed" }, { "on", QJsonObject({ { "from", true }, { "to", false } }) }, { "pages", 3 } }) }));

    const pdf::PDFDocumentToolContext many = H::contextOf(H::createAnnotationLayerDocument(21));
    const pdf::PDFDocumentToolResult refused = H::run(many, H::scriptParameters(H::switchOffScript(many, 45)));
    QVERIFY(refused.status == pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(refused.message, QStringLiteral("The change of the layer “A” changes 21 page(s); one call changes at most 20."));
    QVERIFY(refused.documents.empty());
}

void ContentMcpTest::scriptLayerPagesOfOtherOwners()
{
    // R35-4: the layer A (object 11) is used inside of the appearance stream of an annotation without /OC (page 1),
    // by the glyph procedures of a Type 3 font (page 2: /Resources of the font, ISO 32000-2, 9.6.4) and by the group
    // of a soft mask (page 3: 11.6.5.2); page 4 does not use it
    QList<QByteArray> objects = H::pagesObjects({ "0 0 10 10 re f", "BT /T3 10 Tf 10 10 Td (A) Tj ET", "/G0 gs 0 0 10 10 re f", "0 0 10 10 re f" },
                                                { "<< >>", "<< /Font << /T3 14 0 R >> >>", "<< /ExtGState << /G0 16 0 R >> >>", "<< >>" },
                                                "/OCProperties << /OCGs [11 0 R] /D << /ON [11 0 R] >> >>");
    objects[2].chop(2);
    objects[2] += "/Annots [12 0 R] >>";
    objects << "<< /Type /OCG /Name (A) >>";                                                                                   // 11
    objects << "<< /Type /Annot /Subtype /Square /Rect [20 20 60 60] /AP << /N 13 0 R >> >>";                                  // 12
    objects << H::stream("/Type /XObject /Subtype /Form /BBox [0 0 40 40] /Resources << /Properties << /M 11 0 R >> >>", "/OC /M BDC 0 0 40 40 re f EMC");   // 13
    objects << "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 100 100] /FontMatrix [0.01 0 0 0.01 0 0] /CharProcs << /A 15 0 R >> /Encoding << /Type /Encoding /Differences [65 /A] >> "
               "/FirstChar 65 /LastChar 65 /Widths [100] /Resources << /Properties << /M 11 0 R >> >> >>";                      // 14
    objects << H::stream(QByteArray(), "100 0 d0 /OC /M BDC 0 0 100 100 re f EMC");                                            // 15
    objects << "<< /Type /ExtGState /SMask << /Type /Mask /S /Luminosity /G 17 0 R >> >>";                                    // 16
    objects << H::stream("/Type /XObject /Subtype /Form /BBox [0 0 200 200] /Group << /S /Transparency /CS /DeviceGray >> /Resources << /Properties << /M 11 0 R >> >>",
                         "/OC /M BDC 1 g 0 0 200 200 re f EMC");                                                              // 17
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(H::switchOffScript(context, 11)));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 1, 2, 3 }));
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray().at(0).toObject().value(QStringLiteral("pages")).toInt(), 3);
}

void ContentMcpTest::scriptLayerPagesCycleAndSharedNode()
{
    // R35-4 with CLAUDE.md (a walk over the object graph): the annotations of the pages 1 and 2 share one appearance
    // stream (a node of two paths), which draws itself through its /XObject (a cycle) and uses the layer A (object 7):
    // the walk ends, both pages are counted once
    QList<QByteArray> objects = H::pagesObjects({ "0 0 10 10 re f", "0 0 10 10 re f" }, {}, "/OCProperties << /OCGs [7 0 R] /D << /ON [7 0 R] >> >>");
    objects[2].chop(2);
    objects[2] += "/Annots [8 0 R] >>";
    objects[4].chop(2);
    objects[4] += "/Annots [9 0 R] >>";
    objects << "<< /Type /OCG /Name (A) >>";                                                                                   // 7
    objects << "<< /Type /Annot /Subtype /Square /Rect [20 20 60 60] /AP << /N 10 0 R >> >>";                                  // 8
    objects << "<< /Type /Annot /Subtype /Square /Rect [20 20 60 60] /AP << /N 10 0 R >> >>";                                  // 9
    objects << H::stream("/Type /XObject /Subtype /Form /BBox [0 0 40 40] /Resources << /XObject << /X 10 0 R >> /Properties << /M 7 0 R >> >>", "/OC /M BDC 0 0 40 40 re f EMC");   // 10
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(H::switchOffScript(context, 7)));
    QVERIFY2(result.isSuccess(), H::dump(result).constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 1, 2 }));
    QCOMPARE(result.data.value(QStringLiteral("layersChanged")).toArray().at(0).toObject().value(QStringLiteral("pages")).toInt(), 2);
}

void ContentMcpTest::scriptLayerPagesIncompleteRefused()
{
    // T3: page 1 uses the layer A (object 7) in its content; page 2 draws a chain of 260 forms (9 ... 268 -> 8), deeper
    // than the walk over the resources goes (PDFObjectWalk::DEFAULT_MAXIMUM_DEPTH 256). A script, which only switches
    // A off, writes no form or pattern: it is refused with the text of the layer, not with the one of a form
    QList<QByteArray> objects = H::pagesObjects({ "/OC /M BDC 0 0 10 10 re f EMC", "/Fc Do" },
                                                { "<< /Properties << /M 7 0 R >> >>", "<< /XObject << /Fc 268 0 R >> >>" },
                                                "/OCProperties << /OCGs [7 0 R] /D << /ON [7 0 R] >> >>");
    objects << "<< /Type /OCG /Name (A) >>";                                                                                       // 7
    objects << H::stream("/Type /XObject /Subtype /Form /BBox [0 0 100 100] /Resources << >>", "0 1 0 rg 5 5 20 10 re f");        // 8
    for (int i = 0; i < 260; ++i)
    {
        objects << H::stream("/Type /XObject /Subtype /Form /BBox [0 0 10 10] /Resources << /XObject << /Fn " + QByteArray::number(8 + i) + " 0 R >> >>", "/Fn Do");   // 9 ... 268
    }
    QCOMPARE(objects.size(), 268);
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(objects));

    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(H::switchOffScript(context, 7)));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY2(result.message == QStringLiteral("The operations change a layer, whose pages cannot all be found; the user must be shown every page a call changes."), H::dump(result).constData());
    QVERIFY(result.documents.empty());

    // The same document without the chain: the layer has its one page, the script is written
    QList<QByteArray> shallow = objects.mid(0, 8);
    shallow[4] = H::pagesObjects({ "/OC /M BDC 0 0 10 10 re f EMC", "/Fc Do" }, { "<< /Properties << /M 7 0 R >> >>", "<< /XObject << /Fc 8 0 R >> >>" }, QByteArray()).at(4);
    const pdf::PDFDocumentToolContext shallowContext = H::contextOf(H::createDocument(shallow));
    const pdf::PDFDocumentToolResult written = H::run(shallowContext, H::scriptParameters(H::switchOffScript(shallowContext, 7)));
    QVERIFY2(written.isSuccess(), H::dump(written).constData());
    QCOMPARE(written.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 1 }));
}

void ContentMcpTest::scriptColorSpaceQuoted()
{
    // R35-8: the name of a color space of a script, which the resources do not have, is quoted sanitized and cut
    // (PDFContentJson::quoteForMessage: at most 32 characters) - never echoed whole
    const pdf::PDFDocumentToolContext context = H::contextOf(H::createDocument(H::pagesObjects({ H::threeSquares() }, {}, QByteArray())));
    const QString space = QStringLiteral("/") + QString(2000, QLatin1Char('x'));
    const QString script = H::script(QStringLiteral("\"1\":\"%1\"").arg(H::revisionOf(context, 1)),
                                     { QStringLiteral("{\"type\":\"set_color\",\"ids\":[\"%1\"],\"fill\":{\"space\":\"%2\",\"components\":[0.5]}}").arg(H::pathIds(context).value(0), space) });
    const pdf::PDFDocumentToolResult result = H::run(context, H::scriptParameters(script));
    QVERIFY(result.status == pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY2(!result.message.contains(QString(100, QLatin1Char('x'))), result.message.left(300).toUtf8().constData());
    const QString quoted = QStringLiteral("/") + QString(30, QLatin1Char('x')) + QChar(0x2026);
    QVERIFY2(result.message.contains(QStringLiteral("The color space “%1” is not a color space of the resources of the content.").arg(quoted)), result.message.left(300).toUtf8().constData());
}

int main(int argc, char** argv)
{
    // The offscreen platform of Qt finds no font of the system on Windows without a font folder (a new text is
    // written in a fallback font made from a font of the system) - as the main of tst_contentgroupstest.cpp
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
    {
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR").isEmpty() ? QByteArray("C:/Windows/Fonts") : qgetenv("WINDIR") + "/Fonts");
    }
#endif

    QGuiApplication application(argc, argv);
    ContentMcpTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_contentmcptest.moc"
