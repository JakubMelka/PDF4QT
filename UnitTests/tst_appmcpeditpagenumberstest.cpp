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

// Add Page Numbers (edit.page-numbers) for an assistant: the action page-numbers of the MCP tool "edit", which the
// generic bridge of the tools of the catalog makes of the core tool (pdfappmcpcatalogtools.h; the contract of the core:
// pdfdocumenttool_pagenumbers.h, GUI_overhaul/phase2_briefs/ppn_k8_state.md), and its section of the reference
// resources/mcp/docs/tools/edit.md ("## `edit.page-numbers`"; the rest of the file: UnitTestsAppMcpEditDocs).
//
// The numbers are written in the test family "PDF4QT Test Sans" (contenttestfonts.h: the Liberation Sans of the
// resources of the library) - no row reads a font of the machine; a documented call, which names another family, is run
// with the test family instead. The written text is read back by an editing session of the written document (the text
// model of its one text object). The expected texts and pages are worked out by hand from the parameters: @ is the
// number in the style of ISO 32000-2, 12.4.2, Table 161, # the count of the pages of the document.

#include "appmcpfixture.h"
#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfappbuiltintools.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentpermissions.h"
#include "pdfappdocumenttab.h"
#include "pdfappmcpcatalogtools.h"
#include "pdfappmcpconfirmation.h"
#include "pdfappmcpconfirmdialog.h"
#include "pdfappmcpcontent.h"
#include "pdfappmcppermissions.h"
#include "pdfappmcptoolset.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcomponentpanels.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontenttext.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool_pagenumbers.h"
#include "pdfdocumenttool_signature.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolparameter.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfmcpcall.h"
#include "pdfmcpschema.h"
#include "pdfsecurityhandler.h"
#include "pdftoolparameterrepository.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QRegularExpression>
#include <QtTest>

#include <map>
#include <optional>
#include <set>
#include <vector>

/// Helpers of the rows
class AppMcpEditPageNumbersHelper
{
public:
    AppMcpEditPageNumbersHelper() = delete;

    using Documents = pdftest::ContentTestDocuments;
    using Fonts = pdftest::ContentTestFonts;

    /// The size of the pages of A4 in points (210 x 297 mm, a millimeter is 72 / 25.4 points)
    static constexpr double A4_WIDTH = 210.0 * 72.0 / 25.4;
    static constexpr double A4_HEIGHT = 297.0 * 72.0 / 25.4;

    /// The longest side of a page in millimeters: 14 400 units of 1/72 inch (ISO 32000-2, Annex C.2) = 200 inches
    static constexpr double MAXIMUM_SIDE_MM = 200.0 * 25.4;

    /// \p pageCount pages of the size, each with the content "0 0 1 rg 0 0 10 10 re f"; the page \p brokenPage (from 0,
    /// -1 = none) has a /FlateDecode content stream over bytes, which are no Flate data, so its content cannot be changed
    static pdf::PDFDocument createDocument(int pageCount, const QSizeF& size, int brokenPage = -1)
    {
        return Documents::createAppenderDocument(pageCount, Documents::appenderPageContent(), [size, brokenPage](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference reference, int index)
        {
            Documents::DictionaryEntries entries = { { "MediaBox", Documents::createNumberArrayObject({ 0.0, 0.0, size.width(), size.height() }) } };
            if (index == brokenPage)
            {
                entries.push_back({ "Contents", Documents::addStreamObject(builder, { { "Filter", pdf::PDFObject::createName("FlateDecode") } }, Documents::brokenContentsUndecodableData()) });
            }
            builder->mergeTo(reference, Documents::createDictionaryObject(std::move(entries)));
        }, Documents::AppenderDocumentFinisher());
    }

    /// \p pageCount pages 200 x 200 with a signature field "sig", whose value is a signature dictionary (ISO 32000-2,
    /// 12.8.1); \p isCertified: the catalog names it by /Perms /DocMDP with the transform method DocMDP and /P 2
    /// (12.8.2.2, Table 257) - a certified document; else an approval signature only - a signed document
    static pdf::PDFDocument createSignedDocument(int pageCount, bool isCertified)
    {
        pdf::PDFDocument document = createDocument(pageCount, QSizeF(200, 200));
        pdf::PDFDocumentBuilder builder(&document);
        const pdf::PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
        Documents::DictionaryEntries signatureEntries = { { "Type", pdf::PDFObject::createName("Sig") },
                                                          { "Filter", pdf::PDFObject::createName("Adobe.PPKLite") },
                                                          { "SubFilter", pdf::PDFObject::createName("adbe.pkcs7.detached") },
                                                          { "ByteRange", Documents::createIntegerArrayObject({ 0, 0, 0, 0 }) },
                                                          { "Contents", pdf::PDFObject::createString(QByteArray(1, '\0')) } };
        if (isCertified)
        {
            const pdf::PDFObject parameters = Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("TransformParams") }, { "P", pdf::PDFObject::createInteger(2) },
                                                                                  { "V", pdf::PDFObject::createName("1.2") } });
            signatureEntries.push_back({ "Reference", Documents::createArrayObject({ Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("SigRef") },
                                                                                                                          { "TransformMethod", pdf::PDFObject::createName("DocMDP") },
                                                                                                                          { "TransformParams", parameters } }) }) });
        }
        const pdf::PDFObject signature = Documents::addObject(&builder, Documents::createDictionaryObject(std::move(signatureEntries)));
        const pdf::PDFObject field = Documents::addObject(&builder, Documents::createDictionaryObject({ { "Type", pdf::PDFObject::createName("Annot") },
                                                                                                       { "Subtype", pdf::PDFObject::createName("Widget") },
                                                                                                       { "FT", pdf::PDFObject::createName("Sig") },
                                                                                                       { "T", pdf::PDFObject::createString("sig") },
                                                                                                       { "Rect", Documents::createIntegerArrayObject({ 0, 0, 0, 0 }) },
                                                                                                       { "P", pdf::PDFObject::createReference(page) },
                                                                                                       { "V", signature } }));
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Annots", Documents::createArrayObject({ field }) } }));
        Documents::DictionaryEntries catalogEntries = { { "AcroForm", Documents::createDictionaryObject({ { "Fields", Documents::createArrayObject({ field }) },
                                                                                                         { "SigFlags", pdf::PDFObject::createInteger(3) } }) } };
        if (isCertified)
        {
            catalogEntries.push_back({ "Perms", Documents::createDictionaryObject({ { "DocMDP", signature } }) });
        }
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject(std::move(catalogEntries)));
        return builder.build();
    }

    /// The value of the row of a confirmation with the key (the facts of its body), empty without one
    static QString fact(const pdf::PDFAppMcpConfirmation& confirmation, const QString& key)
    {
        for (const QJsonValue& row : confirmation.details.value(QStringLiteral("facts")).toArray())
        {
            if (row.toObject().value(QStringLiteral("key")).toString() == key)
            {
                return row.toObject().value(QStringLiteral("value")).toString();
            }
        }
        return QString();
    }

    /// The bytes of a file (empty when it cannot be read)
    static QByteArray readFile(const QString& path)
    {
        QFile file(path);
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    }

    /// The document written to the folder of the fixture and opened in a tab, ready; nullptr on a failure
    static pdf::PDFAppDocumentTab* open(pdftest::AppMcpFixture& fixture, pdf::PDFDocument document, const QString& name)
    {
        const QString path = fixture.path(name);
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        pdf::PDFAppDocumentTab* tab = fixture.open(path);
        if (!tab || !QTest::qWaitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }, 15000 * pdftest::AppDocumentFixture::getTimeoutFactor()))
        {
            return nullptr;
        }
        pdftest::AppDocumentFixture::settle();
        return tab;
    }

    /// The arguments of the action page-numbers; the parameters get the test family
    static QJsonObject createArguments(QJsonObject parameters, const QString& result = QString(), const QString& path = QString())
    {
        parameters.insert(QStringLiteral("fontFamily"), Fonts::getEmbeddableFamily());
        QJsonObject arguments{ { QStringLiteral("action"), QStringLiteral("page-numbers") }, { QStringLiteral("page-numbers"), parameters } };
        if (!result.isEmpty())
        {
            arguments.insert(QStringLiteral("result"), result);
        }
        if (!path.isEmpty())
        {
            arguments.insert(QStringLiteral("path"), path);
        }
        return arguments;
    }

    static bool isError(const std::optional<pdf::PDFMcpCallResult>& result)
    {
        return !result || result->kind != pdf::PDFMcpCallResult::Kind::Complete || result->isError;
    }

    static QString text(const std::optional<pdf::PDFMcpCallResult>& result)
    {
        return result ? (result->kind == pdf::PDFMcpCallResult::Kind::Error ? result->errorMessage : result->getFirstText()) : QString();
    }

    /// The structured result of the action page-numbers
    static QJsonObject structured(const std::optional<pdf::PDFMcpCallResult>& result)
    {
        return result ? result->toQJson().value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("page-numbers")).toObject() : QJsonObject();
    }

    /// The text of the text objects of a page, as an editing session reads them again (one string per text object)
    static QStringList readTexts(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex)
    {
        QStringList texts;
        pdf::PDFContentEditSession session(pdf::PDFDocumentPointer(new pdf::PDFDocument(document)), pdf::PDFCMSPointer(), nullptr);
        const pdf::PDFContentContainerKey key = session.getPageKey(pageIndex);
        QString errorText;
        if (!session.loadContainer(key, nullptr, &errorText))
        {
            texts << QStringLiteral("<not loaded: %1>").arg(errorText);
            return texts;
        }
        for (const pdf::PDFContentNodeReference& reference : Documents::findNodeReferences(session.getContainer(key), pdf::PDFContentNodeKind::TextObject))
        {
            texts << pdf::PDFContentTextCommands::getModel(&session, reference).getText();
        }
        return texts;
    }

    /// The pages of a JSON array of page numbers
    static QList<int> toList(const QJsonValue& value)
    {
        QList<int> list;
        for (const QJsonValue& item : value.toArray())
        {
            list << item.toInt();
        }
        return list;
    }

    // ---- edit.md ----

    /// The served text of edit.md (LF)
    static QString getReference()
    {
        const pdf::PDFMcpResourceDefinition* resource = pdf::PDFAppMcpContent::findStaticResource(QStringLiteral("pdf4qt://docs/tools/edit.md"));
        return resource ? QString::fromUtf8(resource->content) : QString();
    }

    /// The section "## `edit.page-numbers`" of edit.md up to the next heading of the level 1 or 2
    static QString getSection(const QString& markdown)
    {
        const QString heading = QStringLiteral("\n## `edit.page-numbers`\n");
        const qsizetype start = markdown.indexOf(heading);
        if (start < 0)
        {
            return QString();
        }
        const qsizetype bodyStart = start + heading.size();
        static const QRegularExpression nextHeading(QStringLiteral("\n#{1,2} "));
        const QRegularExpressionMatch match = nextHeading.match(markdown, bodyStart);
        return markdown.mid(bodyStart, (match.hasMatch() ? match.capturedStart() : markdown.size()) - bodyStart);
    }

    /// The documented calls of the action page-numbers
    static std::vector<pdf::PDFAppMcpDocumentedCall> getCalls(const QString& markdown)
    {
        std::vector<pdf::PDFAppMcpDocumentedCall> calls;
        for (pdf::PDFAppMcpDocumentedCall& call : pdf::PDFAppMcpContent::extractCalls(markdown))
        {
            if (call.arguments.value(QStringLiteral("action")).toString() == QStringLiteral("page-numbers"))
            {
                calls.push_back(std::move(call));
            }
        }
        return calls;
    }

    /// What the core tool gives for the parameters of a documented call against \p document, as the bridge runs it:
    /// the errors of checkGivenParameters, then the run (normalization, validation, execution). The family of the call
    /// is replaced by the test family.
    static pdf::PDFDocumentToolResult runCall(const pdf::PDFDocument& document, const QJsonObject& arguments, QString* givenErrors)
    {
        QVariantMap parameters = arguments.value(QStringLiteral("page-numbers")).toObject().toVariantMap();
        parameters.insert(QStringLiteral("fontFamily"), Fonts::getEmbeddableFamily());

        const pdf::PDFDocumentToolPageNumbers tool;
        QStringList errors;
        for (const pdf::PDFDocumentToolParameterError& error : tool.checkGivenParameters(parameters))
        {
            errors << error.message;
        }
        *givenErrors = errors.join(QLatin1Char('\n'));

        const pdf::PDFDocumentToolContext context = pdf::PDFDocumentToolContext::create(
            pdf::PDFDocumentToolInputDocument::create(pdf::PDFDocumentPointer(new pdf::PDFDocument(document)), QByteArray(), QString(), false));
        return tool.run(context, parameters, nullptr, nullptr);
    }

    /// Every key of the objects of a JSON value, at every depth
    static void collectKeys(const QJsonValue& value, std::set<QString>* keys)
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

    /// Every property name and enumeration value of a schema, at every depth
    static void collectNames(const pdf::PDFMcpSchema& schema, std::set<QString>* names)
    {
        for (const QString& value : schema.getEnum())
        {
            names->insert(value);
        }
        for (const auto& property : schema.getProperties())
        {
            names->insert(property.first);
            collectNames(property.second, names);
        }
        if (schema.getItems())
        {
            collectNames(*schema.getItems(), names);
        }
    }
};

class AppMcpEditPageNumbersTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    void schemaHasEveryParameter();
    void schemaRefusesValuesOutsideBounds();
    void keepNumbersPagesInTab();
    void saveCopyWritesNumberedFile();
    void keepRefusedWithoutEditPermission();
    void refusedWithoutModifyPermission();
    void invalidParameterGivesReasonOfCore();
    void otherPositionKindRefused();
    void skippedPageConformsToOutputSchema();
    void alwaysConfirmedQuestion();
    void alwaysConfirmedReasonOfOtherTools();
    void keepQuestionShowsTextsAndPages();
    void saveQuestionKeepsPagesAndFormat();
    void timestampQuestionReasonOfTool();
    void overwriteWritesFile();
    void saveCopyRefusedWithoutFilesPermission();
    void certifiedDocumentOnlyCopied();
    void signedDocumentIncremental();
    void notWrittenFilesConformToOutputSchema();
    void documentExamplesRun();
    void documentNamesAreKnown();
};

void AppMcpEditPageNumbersTest::initTestCase()
{
    // The tools of the application, as the controller of MCP sees them; the family of the numbers
    pdf::PDFAppBuiltinTools::registerAll();
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(QString::fromLatin1(pdf::PDFDocumentToolPageNumbers::TOOL_ID)));
    QVERIFY(AppMcpEditPageNumbersHelper::Fonts::registerEmbeddableFamily());
}

void AppMcpEditPageNumbersTest::schemaHasEveryParameter()
{
    // The action page-numbers of the tool edit has exactly the parameters of the contract (ppn_k8_state.md, the table
    // "Parameters"; referencePage is a parameter of the panel only), with their types, ranges and defaults; the box of
    // 200 x 24 points is 200 * 25.4 / 72 x 24 * 25.4 / 72 millimeters. The results are those of a tool, which changes
    // the open document (keep by default), its permission Read documents then by the result.
    using H = AppMcpEditPageNumbersHelper;
    const std::optional<pdf::PDFAppMcpToolSpec> spec = pdf::PDFAppMcpCatalogTools::createToolSpec(pdf::PDFDocumentToolCategory::Edit);
    QVERIFY(spec);
    const pdf::PDFAppMcpActionSpec* action = spec->findAction(u"page-numbers");
    QVERIFY(action);
    // The permission, whose Deny takes the action out of the offer: a change of the document needs Edit documents
    // (getBasePermission, every permission allowed), as pages.crop
    QCOMPARE(action->permission, pdf::PDFAppMcpPermissionKind::Edit);
    const std::optional<pdf::PDFAppMcpToolSpec> pagesSpec = pdf::PDFAppMcpCatalogTools::createToolSpec(pdf::PDFDocumentToolCategory::Pages);
    QVERIFY(pagesSpec);
    const pdf::PDFAppMcpActionSpec* crop = pagesSpec->findAction(u"crop");
    QVERIFY(crop);
    QCOMPARE(action->permission, crop->permission);
    QCOMPARE(action->permissionText, QStringLiteral("Read documents, then by `result`: Edit documents, Open and save files or both"));

    QStringList names;
    for (const auto& property : action->input.getProperties())
    {
        names << property.first;
    }
    names.sort();
    QStringList expected = { QStringLiteral("pages"), QStringLiteral("style"), QStringLiteral("format"), QStringLiteral("firstNumber"), QStringLiteral("position"),
                             QStringLiteral("distance"), QStringLiteral("left"), QStringLiteral("top"), QStringLiteral("width"), QStringLiteral("height"),
                             QStringLiteral("mirror"), QStringLiteral("alignment"), QStringLiteral("fontFamily"), QStringLiteral("fontSize"), QStringLiteral("color") };
    expected.sort();
    QCOMPARE(names, expected);

    const auto property = [action](const char* name) { const pdf::PDFMcpSchema* schema = action->input.findProperty(QString::fromLatin1(name)); return schema ? schema->toQJson() : QJsonObject(); };
    const auto isNear = [](const QJsonValue& value, double expectedValue) { return value.isDouble() && std::abs(value.toDouble() - expectedValue) < 1e-6; };

    QCOMPARE(property("style").value(QStringLiteral("enum")).toArray(), QJsonArray({ QStringLiteral("arabic"), QStringLiteral("roman-upper"), QStringLiteral("roman-lower"),
                                                                                    QStringLiteral("letters-upper"), QStringLiteral("letters-lower") }));
    QCOMPARE(property("style").value(QStringLiteral("default")).toString(), QStringLiteral("arabic"));
    QCOMPARE(property("format").value(QStringLiteral("type")).toString(), QStringLiteral("string"));
    QCOMPARE(property("format").value(QStringLiteral("maxLength")).toInt(), 256);
    QCOMPARE(property("format").value(QStringLiteral("default")).toString(), QStringLiteral("Page @ of #"));
    QCOMPARE(property("firstNumber").value(QStringLiteral("type")).toString(), QStringLiteral("integer"));
    QVERIFY(isNear(property("firstNumber").value(QStringLiteral("minimum")), 1.0));
    QVERIFY(isNear(property("firstNumber").value(QStringLiteral("maximum")), 3999.0));
    QVERIFY(isNear(property("firstNumber").value(QStringLiteral("default")), 1.0));
    QCOMPARE(property("position").value(QStringLiteral("enum")).toArray(), QJsonArray({ QStringLiteral("top-left"), QStringLiteral("top-center"), QStringLiteral("top-right"),
                                                                                       QStringLiteral("bottom-left"), QStringLiteral("bottom-center"), QStringLiteral("bottom-right"),
                                                                                       QStringLiteral("custom") }));
    QCOMPARE(property("position").value(QStringLiteral("default")).toString(), QStringLiteral("bottom-center"));
    for (const char* name : { "distance", "left", "top" })
    {
        QVERIFY2(isNear(property(name).value(QStringLiteral("minimum")), 0.0), name);
        QVERIFY2(isNear(property(name).value(QStringLiteral("maximum")), H::MAXIMUM_SIDE_MM), name);
    }
    QVERIFY(isNear(property("distance").value(QStringLiteral("default")), 12.0));
    QVERIFY(isNear(property("left").value(QStringLiteral("default")), 20.0));
    QVERIFY(isNear(property("top").value(QStringLiteral("default")), 20.0));
    for (const char* name : { "width", "height" })
    {
        QVERIFY2(isNear(property(name).value(QStringLiteral("minimum")), 1.0), name);
        QVERIFY2(isNear(property(name).value(QStringLiteral("maximum")), H::MAXIMUM_SIDE_MM), name);
    }
    QVERIFY(isNear(property("width").value(QStringLiteral("default")), 200.0 * 25.4 / 72.0));
    QVERIFY(isNear(property("height").value(QStringLiteral("default")), 24.0 * 25.4 / 72.0));
    QCOMPARE(property("mirror").value(QStringLiteral("type")).toString(), QStringLiteral("boolean"));
    QCOMPARE(property("mirror").value(QStringLiteral("default")).toBool(true), false);
    QCOMPARE(property("alignment").value(QStringLiteral("enum")).toArray(), QJsonArray({ QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right") }));
    QCOMPARE(property("alignment").value(QStringLiteral("default")).toString(), QStringLiteral("center"));
    QCOMPARE(property("fontFamily").value(QStringLiteral("maxLength")).toInt(), 64);
    QCOMPARE(property("fontFamily").value(QStringLiteral("default")).toString(QStringLiteral("x")), QString());
    QVERIFY(isNear(property("fontSize").value(QStringLiteral("minimum")), 1.0));
    QVERIFY(isNear(property("fontSize").value(QStringLiteral("maximum")), 512.0));
    QVERIFY(isNear(property("fontSize").value(QStringLiteral("default")), 12.0));
    QCOMPARE(property("color").value(QStringLiteral("default")).toString(), QStringLiteral("#000000"));

    // The results of the action: those of a change of the open document, keep by default
    const pdf::PDFDocumentToolCatalogEntry* entry = pdf::PDFDocumentToolCatalog::findTool(u"edit.page-numbers");
    QVERIFY(entry);
    const std::shared_ptr<const pdf::PDFDocumentTool> tool = pdf::PDFDocumentToolRegistry::getTool(u"edit.page-numbers");
    QVERIFY(tool);
    QCOMPARE(pdf::PDFAppMcpCatalogTools::getToolResultValues(*entry, tool.get()), QStringList({ QStringLiteral("keep"), QStringLiteral("save_copy"), QStringLiteral("overwrite") }));
    QCOMPARE(pdf::PDFAppMcpCatalogTools::getDefaultResult(*entry), QStringLiteral("keep"));
}

void AppMcpEditPageNumbersTest::schemaRefusesValuesOutsideBounds()
{
    // The input schema of the tool edit refuses a value outside of the contract before anything runs (the validator of
    // the server): the bounds themselves are accepted
    const std::optional<pdf::PDFMcpSchema> schema = pdf::PDFAppMcpCatalogTools::createInputSchema(pdf::PDFDocumentToolCategory::Edit, pdf::PDFAppMcpPermissions::createAll(pdf::PDFAppMcpPermission::Allow));
    QVERIFY(schema);
    const auto isValid = [&schema](const QJsonObject& parameters)
    {
        QStringList errors;
        return schema->validate(QJsonObject({ { QStringLiteral("action"), QStringLiteral("page-numbers") }, { QStringLiteral("page-numbers"), parameters } }), QString(), &errors);
    };

    QVERIFY(isValid(QJsonObject({ { QStringLiteral("firstNumber"), 1 } })));
    QVERIFY(isValid(QJsonObject({ { QStringLiteral("firstNumber"), 3999 } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("firstNumber"), 0 } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("firstNumber"), 4000 } })));
    QVERIFY(isValid(QJsonObject({ { QStringLiteral("fontSize"), 512 } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("fontSize"), 512.5 } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("fontSize"), 0.5 } })));
    QVERIFY(isValid(QJsonObject({ { QStringLiteral("format"), QString(256, QLatin1Char('@')) } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("format"), QString(257, QLatin1Char('@')) } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("fontFamily"), QString(65, QLatin1Char('a')) } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("style"), QStringLiteral("greek") } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("position"), QStringLiteral("middle-center") } })));
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("width"), 0.5 } })));

    // The reference page is a parameter of the panel only: the object of the action is closed
    QVERIFY(!isValid(QJsonObject({ { QStringLiteral("referencePage"), 1 } })));
}

void AppMcpEditPageNumbersTest::keepNumbersPagesInTab()
{
    // keep: one step of Undo in the tab, every page of three pages numbered "Page n of 3" (the default format), the
    // data of the contract; the user allows the question, which every call of the tool asks (owner 2026-12-14)
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    fixture.confirmations()->setAutoAnswer(pdf::PDFAppMcpDecision::Allowed);
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(3, QSizeF(200, 200)), QStringLiteral("keep.pdf"));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    const quint64 version = document->getVersion();

    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("keep")));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    QCOMPARE(fixture.confirmations()->shown.size(), size_t(1));
    QVERIFY(fixture.confirmations()->shown.front()->isAlwaysConfirmed);
    QCOMPARE(document->getVersion(), version + 1);

    const QJsonObject structured = H::structured(result);
    QCOMPARE(structured.value(QStringLiteral("status")).toString(), QStringLiteral("success"));
    QVERIFY2(structured.value(QStringLiteral("undoDescription")).toString().endsWith(QStringLiteral(" ran Add Page Numbers")), qPrintable(structured.value(QStringLiteral("undoDescription")).toString()));
    const QJsonObject data = structured.value(QStringLiteral("data")).toObject();
    QCOMPARE(data.value(QStringLiteral("numberedCount")).toInt(), 3);
    QCOMPARE(H::toList(data.value(QStringLiteral("numberedPages"))), QList<int>({ 1, 2, 3 }));
    QCOMPARE(data.value(QStringLiteral("firstText")).toString(), QStringLiteral("Page 1 of 3"));
    QCOMPARE(data.value(QStringLiteral("lastText")).toString(), QStringLiteral("Page 3 of 3"));
    QVERIFY(data.value(QStringLiteral("skippedPages")).toArray().isEmpty());
    QCOMPARE(data.value(QStringLiteral("movedCount")).toInt(), 0);
    QCOMPARE(data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("incremental-save"));
    QCOMPARE(data.value(QStringLiteral("certified")).toBool(true), false);
    QVERIFY(!data.contains(QStringLiteral("fontNotInstalled")));

    // The pages of the tab: the square of the fixture and one text, the number
    const pdf::PDFDocument* written = document->getDocument().data();
    QVERIFY(written);
    for (int page = 0; page < 3; ++page)
    {
        QCOMPARE(H::readTexts(*written, page), QStringList({ QStringLiteral("Page %1 of 3").arg(page + 1) }));
    }
}

void AppMcpEditPageNumbersTest::saveCopyWritesNumberedFile()
{
    // save_copy: the file at path has the numbers, the tab and its document stay as they were. Pages 2 and 3 from the
    // number 2 in lowercase roman numerals: "- ii -" and "- iii -", page 1 has no number (the question is allowed)
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    fixture.confirmations()->setAutoAnswer(pdf::PDFAppMcpDecision::Allowed);
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(3, QSizeF(200, 200)), QStringLiteral("copy.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();
    const QString copyPath = fixture.path(QStringLiteral("copy_numbered.pdf"));

    const QJsonObject parameters({ { QStringLiteral("pages"), QJsonObject({ { QStringLiteral("pages"), QStringLiteral("2-3") } }) },
                                   { QStringLiteral("style"), QStringLiteral("roman-lower") },
                                   { QStringLiteral("format"), QStringLiteral("- @ -") },
                                   { QStringLiteral("firstNumber"), 2 } });
    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(parameters, QStringLiteral("save_copy"), copyPath));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    QCOMPARE(tab->getDocument()->getVersion(), version);
    QCOMPARE(H::structured(result).value(QStringLiteral("path")).toString(), copyPath);
    QVERIFY(H::readTexts(*tab->getDocument()->getDocument(), 1).isEmpty());

    QVERIFY(QFileInfo::exists(copyPath));
    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    const pdf::PDFDocument copy = reader.readFromFile(copyPath);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QCOMPARE(copy.getCatalog()->getPageCount(), size_t(3));
    QVERIFY(H::readTexts(copy, 0).isEmpty());
    QCOMPARE(H::readTexts(copy, 1), QStringList({ QStringLiteral("- ii -") }));
    QCOMPARE(H::readTexts(copy, 2), QStringList({ QStringLiteral("- iii -") }));
}

void AppMcpEditPageNumbersTest::keepRefusedWithoutEditPermission()
{
    // keep needs Edit documents: with Edit set to Deny the call is refused before the run and the document stays
    // (save_copy stays possible, so the tool is still offered)
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermission(pdf::PDFAppMcpPermissionKind::Read, pdf::PDFAppMcpPermission::Allow));
    QVERIFY(fixture.setPermission(pdf::PDFAppMcpPermissionKind::Edit, pdf::PDFAppMcpPermission::Deny));
    QVERIFY(fixture.setPermission(pdf::PDFAppMcpPermissionKind::Files, pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(2, QSizeF(200, 200)), QStringLiteral("denied.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();

    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("keep")));
    QVERIFY(H::isError(result));
    QVERIFY2(H::text(result).contains(QStringLiteral("Edit documents")), qPrintable(H::text(result)));
    QCOMPARE(tab->getDocument()->getVersion(), version);
    QVERIFY(H::readTexts(*tab->getDocument()->getDocument(), 0).isEmpty());
}

void AppMcpEditPageNumbersTest::refusedWithoutModifyPermission()
{
    // An encrypted document, which does not allow changes of its content (ISO 32000-2, Table 22, bit 4), is refused
    // with the refusal of every tool, which needs that permission; nothing is written
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));

    pdf::PDFDocument plain = H::createDocument(2, QSizeF(200, 200));
    pdf::PDFDocumentBuilder builder(&plain);
    pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
    settings.ownerPassword = pdftest::AppDocumentSamples::getOwnerPassword();
    settings.permissions = 0xFFFFFFFCu & ~0x0008u;
    builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, builder.build(), QStringLiteral("nomodify.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();
    const pdf::PDFDocument* document = tab->getDocument()->getDocument().data();
    QVERIFY(document);

    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("keep")));
    QVERIFY(H::isError(result));
    const pdf::PDFAppPermissionRequest request = pdf::PDFAppPermissionRequest::createTool(QString::fromLatin1(pdf::PDFDocumentToolPageNumbers::TOOL_ID), { pdf::PDFSecurityHandler::Permission::Modify });
    QVERIFY(!pdf::PDFAppDocumentPermissions::isAllowed(document, request));
    QVERIFY2(H::text(result).contains(pdf::PDFAppDocumentPermissions::getMcpRefusalText(document, request)), qPrintable(H::text(result)));
    QCOMPARE(tab->getDocument()->getVersion(), version);
}

void AppMcpEditPageNumbersTest::invalidParameterGivesReasonOfCore()
{
    // Roman numerals from 3998 on three pages would end at 4000, one above MMMCMXCIX: the validation of the core refuses
    // it with its reason, which the bridge gives to the assistant as the text of the error; nothing is written
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(3, QSizeF(200, 200)), QStringLiteral("invalid.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();

    const QJsonObject parameters({ { QStringLiteral("style"), QStringLiteral("roman-upper") }, { QStringLiteral("firstNumber"), 3998 } });
    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(parameters, QStringLiteral("keep")));
    QVERIFY(H::isError(result));
    QCOMPARE(H::text(result), QStringLiteral("Roman numerals go up to 3999 (MMMCMXCIX); the last page would get the number 4000. Choose the arabic style or fewer pages."));
    QCOMPARE(tab->getDocument()->getVersion(), version);
}

void AppMcpEditPageNumbersTest::otherPositionKindRefused()
{
    // left and top belong to the position custom, distance to a preset: a value of the other kind would be ignored,
    // so the call is refused with what to do (checkGivenParameters of the core, asked by the bridge)
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(2, QSizeF(200, 200)), QStringLiteral("kind.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();

    std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject({ { QStringLiteral("left"), 10 } }), QStringLiteral("keep")));
    QVERIFY(H::isError(result));
    QVERIFY2(H::text(result).contains(QStringLiteral("left is used only with the position custom. Leave it out, or set position to custom.")), qPrintable(H::text(result)));

    result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject({ { QStringLiteral("position"), QStringLiteral("custom") }, { QStringLiteral("distance"), 5 } }), QStringLiteral("keep")));
    QVERIFY(H::isError(result));
    QVERIFY2(H::text(result).contains(QStringLiteral("distance is used only with a position other than custom.")), qPrintable(H::text(result)));
    QCOMPARE(tab->getDocument()->getVersion(), version);
}

void AppMcpEditPageNumbersTest::skippedPageConformsToOutputSchema()
{
    // The page 2 of three cannot be changed (its content cannot be decoded): the pages 1 and 3 are numbered 1 and 3
    // (the skipped page keeps its number), the page 2 is in renderingIssues with its reason - and the result conforms
    // to the closed outputSchema of the tool edit (callTool of the fixture fails the row otherwise)
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    fixture.confirmations()->setAutoAnswer(pdf::PDFAppMcpDecision::Allowed);
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(3, QSizeF(200, 200), 1), QStringLiteral("skipped.pdf"));
    QVERIFY(tab);

    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject({ { QStringLiteral("format"), QStringLiteral("@") } }), QStringLiteral("keep")));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    QVERIFY(fixture.checkOutputSchema(QStringLiteral("edit"), *result).isEmpty());

    const QJsonObject structured = H::structured(result);
    const QJsonArray issues = structured.value(QStringLiteral("renderingIssues")).toArray();
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues.first().toObject().value(QStringLiteral("page")).toInt(), 2);
    QVERIFY(!issues.first().toObject().value(QStringLiteral("message")).toString().isEmpty());
    const QJsonObject data = structured.value(QStringLiteral("data")).toObject();
    QCOMPARE(H::toList(data.value(QStringLiteral("numberedPages"))), QList<int>({ 1, 3 }));
    QCOMPARE(H::toList(data.value(QStringLiteral("skippedPages"))), QList<int>({ 2 }));
    QCOMPARE(data.value(QStringLiteral("lastText")).toString(), QStringLiteral("3"));

    const pdf::PDFDocument* written = tab->getDocument()->getDocument().data();
    QCOMPARE(H::readTexts(*written, 0), QStringList({ QStringLiteral("1") }));
    QCOMPARE(H::readTexts(*written, 2), QStringList({ QStringLiteral("3") }));
}

void AppMcpEditPageNumbersTest::alwaysConfirmedQuestion()
{
    // The owner's decision of 2026-12-14: the user always confirms a call of the tool, also with every permission Allow.
    // Exactly one question per call: keep - a change of the document, save_copy - a save of a copy, overwrite - a save;
    // each always confirmed. Its reason is the rule of the tool for keep and save_copy (nothing is overwritten), the
    // rule of the overwrite for overwrite; its rows name the pages ("3 pages: 1–3", formatPageNumbers) and the first and
    // the last text ("Page 1 of 3 ... Page 3 of 3"). Deny leaves the version of the tab, the file and the target path.
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(3, QSizeF(200, 200)), QStringLiteral("confirm.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();
    const QString filePath = fixture.path(QStringLiteral("confirm.pdf"));
    const QByteArray bytes = H::readFile(filePath);
    QVERIFY(!bytes.isEmpty());
    const QString copyPath = fixture.path(QStringLiteral("confirm_numbered.pdf"));

    struct Case
    {
        QString result;
        QString path;
        pdf::PDFAppMcpConfirmationKind kind;
        QString reason;
    };
    const Case cases[] = {
        { QStringLiteral("keep"), QString(), pdf::PDFAppMcpConfirmationKind::Change, QStringLiteral("Add Page Numbers is always confirmed") },
        { QStringLiteral("save_copy"), copyPath, pdf::PDFAppMcpConfirmationKind::SaveCopy, QStringLiteral("Add Page Numbers is always confirmed") },
        { QStringLiteral("overwrite"), QString(), pdf::PDFAppMcpConfirmationKind::Save, QStringLiteral("Overwriting the original file is always confirmed") },
    };
    size_t shown = 0;
    for (const Case& item : cases)
    {
        const std::shared_ptr<pdf::PDFMcpCall> call = fixture.startCall(QStringLiteral("edit"), H::createArguments(QJsonObject(), item.result, item.path));
        const std::shared_ptr<pdf::PDFAppMcpConfirmation> confirmation = fixture.confirmDialog();
        QVERIFY2(confirmation, qPrintable(item.result));
        ++shown;
        QCOMPARE(fixture.confirmations()->shown.size(), shown);
        QCOMPARE(confirmation->kind, item.kind);
        QVERIFY(confirmation->isAlwaysConfirmed);
        QCOMPARE(pdf::PDFAppMcpConfirmDialog::createReason(*confirmation), item.reason);
        QCOMPARE(H::fact(*confirmation, QStringLiteral("Pages")), QStringLiteral("3 pages: 1–3"));
        QCOMPARE(H::fact(*confirmation, QStringLiteral("Format")), QStringLiteral("Page 1 of 3 ... Page 3 of 3"));

        QVERIFY(fixture.answer(pdf::PDFAppMcpDecision::DeniedUser));
        QVERIFY(H::isError(fixture.waitResult(call)));
        QCOMPARE(tab->getDocument()->getVersion(), version);
        QCOMPARE(H::readFile(filePath), bytes);
        QVERIFY(!QFileInfo::exists(copyPath));
    }
}

void AppMcpEditPageNumbersTest::alwaysConfirmedReasonOfOtherTools()
{
    // The reason of the question of every tool, which the user always confirms, asked without an overwrite (keep,
    // save_copy - the mark of the bridge "toolAlwaysConfirmed"): the rule of the tool, never "Overwriting the original
    // file is always confirmed" (Remove Password asks by this question too, owner 2026-11-15); a save keeps its rule
    pdf::PDFAppMcpConfirmation confirmation;
    confirmation.isAlwaysConfirmed = true;
    confirmation.details.insert(QStringLiteral("tool"), QStringLiteral("Remove Password"));
    confirmation.details.insert(QStringLiteral("toolAlwaysConfirmed"), true);
    for (const pdf::PDFAppMcpConfirmationKind kind : { pdf::PDFAppMcpConfirmationKind::Change, pdf::PDFAppMcpConfirmationKind::SaveCopy })
    {
        confirmation.kind = kind;
        QCOMPARE(pdf::PDFAppMcpConfirmDialog::createReason(confirmation), QStringLiteral("Remove Password is always confirmed"));
    }
    confirmation.kind = pdf::PDFAppMcpConfirmationKind::Save;
    QCOMPARE(pdf::PDFAppMcpConfirmDialog::createReason(confirmation), QStringLiteral("Overwriting the original file is always confirmed"));

    // Without the mark (an overwrite of files of save_files, a save of the tool files) the rule of the overwrite
    confirmation.kind = pdf::PDFAppMcpConfirmationKind::SaveCopy;
    confirmation.details.remove(QStringLiteral("toolAlwaysConfirmed"));
    QCOMPARE(pdf::PDFAppMcpConfirmDialog::createReason(confirmation), QStringLiteral("Overwriting the original file is always confirmed"));
}

void AppMcpEditPageNumbersTest::keepQuestionShowsTextsAndPages()
{
    // keep (the default result): the question SHOWS what is written and where (owner 2026-12-14) - its body has the row
    // Format with the texts of the first and the last number and the row Pages with the numbered pages (as the rows of
    // Sign by Hand), read from the labels of the dialog built for the confirmation. A format of the assistant ("APPROVED
    // - J. Smith @") is shown as written: "APPROVED - J. Smith 1 ... APPROVED - J. Smith 3" (the arabic style, pages 1 - 3)
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(3, QSizeF(200, 200)), QStringLiteral("keep_question.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();

    const std::shared_ptr<pdf::PDFMcpCall> call = fixture.startCall(QStringLiteral("edit"), H::createArguments(QJsonObject({ { QStringLiteral("format"), QStringLiteral("APPROVED - J. Smith @") } }), QStringLiteral("keep")));
    const std::shared_ptr<pdf::PDFAppMcpConfirmation> confirmation = fixture.confirmDialog();
    QVERIFY(confirmation);
    QCOMPARE(confirmation->kind, pdf::PDFAppMcpConfirmationKind::Change);
    {
        pdf::PDFAppMcpConfirmDialog dialog(confirmation, &fixture.host()->getResolver(), nullptr);
        QCOMPARE(dialog.getRowTexts(), QStringList({ QStringLiteral("Format"), QStringLiteral("Pages") }));
        QStringList texts;
        for (const QLabel* label : dialog.findChildren<QLabel*>())
        {
            if (label->isVisibleTo(&dialog))
            {
                texts << label->text();
            }
        }
        QVERIFY2(texts.contains(QStringLiteral("APPROVED - J. Smith 1 ... APPROVED - J. Smith 3")), qPrintable(texts.join(QLatin1Char('|'))));
        QVERIFY2(texts.contains(QStringLiteral("3 pages: 1–3")), qPrintable(texts.join(QLatin1Char('|'))));
    }
    QVERIFY(fixture.answer(pdf::PDFAppMcpDecision::DeniedUser));
    QVERIFY(H::isError(fixture.waitResult(call)));
    QCOMPARE(tab->getDocument()->getVersion(), version);
}

void AppMcpEditPageNumbersTest::saveQuestionKeepsPagesAndFormat()
{
    // save_copy of three pages 150 x 150 points, whose 2nd page cannot be changed: the box of 200 points (the default
    // width) is cut to the width of the pages 1 and 3 - the result has the facts Format, Position, Font, Skipped and
    // Moved. The save question shows at most 8 rows and has 3 own rows (Save, File, Content): the facts Pages ("2 pages:
    // 1, 3") and Format ("1 ... 3") come first, so its list has both
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(3, QSizeF(150, 150), 1), QStringLiteral("save_question.pdf"));
    QVERIFY(tab);
    const QString copyPath = fixture.path(QStringLiteral("save_question_numbered.pdf"));

    const std::shared_ptr<pdf::PDFMcpCall> call = fixture.startCall(QStringLiteral("edit"), H::createArguments(QJsonObject({ { QStringLiteral("format"), QStringLiteral("@") } }), QStringLiteral("save_copy"), copyPath));
    const std::shared_ptr<pdf::PDFAppMcpConfirmation> confirmation = fixture.confirmDialog();
    QVERIFY(confirmation);
    QCOMPARE(confirmation->kind, pdf::PDFAppMcpConfirmationKind::SaveCopy);
    QVERIFY(!H::fact(*confirmation, QStringLiteral("Skipped")).isEmpty());
    QVERIFY(!H::fact(*confirmation, QStringLiteral("Moved inside the page")).isEmpty());
    QVERIFY(3 + confirmation->details.value(QStringLiteral("facts")).toArray().size() > 8);
    {
        pdf::PDFAppMcpConfirmDialog dialog(confirmation, &fixture.host()->getResolver(), nullptr);
        const pdf::PDFKeyValueList* list = dialog.findChild<pdf::PDFKeyValueList*>(QStringLiteral("factsList"));
        QVERIFY(list);
        QCOMPARE(list->getRowCount(), 8);
        std::map<QString, QString> rows;
        for (int i = 0; i < list->getRowCount(); ++i)
        {
            rows[list->getKey(i)] = list->getValue(i);
        }
        QCOMPARE(rows[QStringLiteral("Pages")], QStringLiteral("2 pages: 1, 3"));
        QCOMPARE(rows[QStringLiteral("Format")], QStringLiteral("1 ... 3"));
    }
    QVERIFY(fixture.answer(pdf::PDFAppMcpDecision::DeniedUser));
    QVERIFY(H::isError(fixture.waitResult(call)));
    QVERIFY(!QFileInfo::exists(copyPath));
}

void AppMcpEditPageNumbersTest::timestampQuestionReasonOfTool()
{
    // The other path of a tool, which is always confirmed: Add Timestamp asks before it contacts the authority
    // (PDFAppMcpCatalogToolAuthorityConfirmation). Its question writes a copy - nothing is overwritten -, so its reason
    // is the rule of the tool, "Add Timestamp is always confirmed". The authority of the list is an address of the
    // loopback, which is never contacted: the question is denied, nothing is sent and nothing is written
    using H = AppMcpEditPageNumbersHelper;
    using Signature = pdf::PDFDocumentToolSignature;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    const QString authorityUrl = QStringLiteral("http://127.0.0.1:9/tsr");
    const Signature timestampTool(Signature::Mode::Timestamp);
    const pdf::PDFDocumentToolParameterDefinitions definitions = timestampTool.getParameters();
    const pdf::PDFDocumentToolParameterDefinition* definition = pdf::PDFDocumentToolParameters::find(definitions, QString::fromLatin1(Signature::PARAMETER_TSA_URL));
    QVERIFY(definition && fixture.context && fixture.context->getDatabase());
    QVERIFY(!pdf::PDFToolParameterRepository(fixture.context->getDatabase()).setValue(timestampTool.getId(), *definition, authorityUrl).isError());
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(1, QSizeF(200, 200)), QStringLiteral("timestamp.pdf"));
    QVERIFY(tab);
    const QString copyPath = fixture.path(QStringLiteral("timestamp_copy.pdf"));

    const QJsonObject arguments({ { QStringLiteral("action"), QStringLiteral("timestamp") },
                                  { QStringLiteral("timestamp"), QJsonObject({ { QStringLiteral("tsaUrl"), authorityUrl } }) },
                                  { QStringLiteral("documentId"), tab->getDocument()->getId() },
                                  { QStringLiteral("path"), copyPath } });
    const std::shared_ptr<pdf::PDFMcpCall> call = fixture.startCall(QStringLiteral("protect"), arguments);
    const std::shared_ptr<pdf::PDFAppMcpConfirmation> confirmation = fixture.confirmDialog();
    QVERIFY(confirmation);
    QCOMPARE(confirmation->kind, pdf::PDFAppMcpConfirmationKind::SaveCopy);
    QVERIFY(confirmation->isAlwaysConfirmed);
    QCOMPARE(pdf::PDFAppMcpConfirmDialog::createReason(*confirmation), QStringLiteral("Add Timestamp is always confirmed"));
    QVERIFY(fixture.answer(pdf::PDFAppMcpDecision::DeniedUser));
    QVERIFY(H::isError(fixture.waitResult(call)));
    QVERIFY(!QFileInfo::exists(copyPath));
}

void AppMcpEditPageNumbersTest::overwriteWritesFile()
{
    // overwrite, allowed: the file of the document gets the numbers (read back from the file), the tab has them as one
    // step of Undo
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    fixture.confirmations()->setAutoAnswer(pdf::PDFAppMcpDecision::Allowed);
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(2, QSizeF(200, 200)), QStringLiteral("overwrite.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();

    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject({ { QStringLiteral("format"), QStringLiteral("@ / #") } }), QStringLiteral("overwrite")));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    QCOMPARE(fixture.confirmations()->shown.size(), size_t(1));
    QCOMPARE(fixture.confirmations()->shown.front()->kind, pdf::PDFAppMcpConfirmationKind::Save);
    QCOMPARE(tab->getDocument()->getVersion(), version + 1);

    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    const pdf::PDFDocument written = reader.readFromFile(fixture.path(QStringLiteral("overwrite.pdf")));
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QCOMPARE(H::readTexts(written, 0), QStringList({ QStringLiteral("1 / 2") }));
    QCOMPARE(H::readTexts(written, 1), QStringList({ QStringLiteral("2 / 2") }));
}

void AppMcpEditPageNumbersTest::saveCopyRefusedWithoutFilesPermission()
{
    // save_copy needs Open and save files: with Files set to Deny the call is refused before anything is asked or
    // written; the tab stays
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermission(pdf::PDFAppMcpPermissionKind::Read, pdf::PDFAppMcpPermission::Allow));
    QVERIFY(fixture.setPermission(pdf::PDFAppMcpPermissionKind::Edit, pdf::PDFAppMcpPermission::Allow));
    QVERIFY(fixture.setPermission(pdf::PDFAppMcpPermissionKind::Files, pdf::PDFAppMcpPermission::Deny));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(2, QSizeF(200, 200)), QStringLiteral("files.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();
    const QString copyPath = fixture.path(QStringLiteral("files_numbered.pdf"));

    const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("save_copy"), copyPath));
    QVERIFY(H::isError(result));
    QVERIFY2(H::text(result).contains(QStringLiteral("Open and save files")), qPrintable(H::text(result)));
    QCOMPARE(fixture.confirmations()->shown.size(), size_t(0));
    QVERIFY(!QFileInfo::exists(copyPath));
    QCOMPARE(tab->getDocument()->getVersion(), version);
}

void AppMcpEditPageNumbersTest::certifiedDocumentOnlyCopied()
{
    // A certified document (ISO 32000-2, 12.8.2.2, Table 257: no level allows a change of the content of a page): keep is
    // refused with the reason of the page tools and changes nothing; save_copy (allowed) writes a copy without the
    // certification - the data certified and certificationRemoved, the copy without /Perms /DocMDP, with the numbers
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    fixture.confirmations()->setAutoAnswer(pdf::PDFAppMcpDecision::Allowed);
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createSignedDocument(2, true), QStringLiteral("certified.pdf"));
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();

    std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("keep")));
    QVERIFY(H::isError(result));
    QVERIFY2(H::text(result).contains(QStringLiteral("The document is certified")), qPrintable(H::text(result)));
    QCOMPARE(tab->getDocument()->getVersion(), version);

    const QString copyPath = fixture.path(QStringLiteral("certified_numbered.pdf"));
    result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("save_copy"), copyPath));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    const QJsonObject data = H::structured(result).value(QStringLiteral("data")).toObject();
    QCOMPARE(data.value(QStringLiteral("certified")).toBool(), true);
    QCOMPARE(data.value(QStringLiteral("certificationRemoved")).toBool(), true);
    QCOMPARE(tab->getDocument()->getVersion(), version);

    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    const pdf::PDFDocument copy = reader.readFromFile(copyPath);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QCOMPARE(H::readTexts(copy, 0), QStringList({ QStringLiteral("Page 1 of 2") }));
    const pdf::PDFDictionary* catalog = copy.getDictionaryFromObject(copy.getTrailerDictionary()->get("Root"));
    QVERIFY(catalog);
    const pdf::PDFDictionary* permissions = copy.getDictionaryFromObject(catalog->get("Perms"));
    QVERIFY(!permissions || !permissions->hasKey("DocMDP"));
}

void AppMcpEditPageNumbersTest::signedDocumentIncremental()
{
    // A signed document (an approval signature, no certification): keep changes it (one step of Undo) and the result says
    // the incremental save (signatureImpact, signatureCount 1); the question of keep says the signature (its detail
    // signatureCount); save_copy writes the copy by an incremental update - the copy begins with the bytes of the file
    // (ISO 32000-2, 7.5.6) and has the numbers
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    fixture.confirmations()->setAutoAnswer(pdf::PDFAppMcpDecision::Allowed);
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createSignedDocument(2, false), QStringLiteral("signed.pdf"));
    QVERIFY(tab);
    const QByteArray original = H::readFile(fixture.path(QStringLiteral("signed.pdf")));
    QVERIFY(!original.isEmpty());

    const QString copyPath = fixture.path(QStringLiteral("signed_numbered.pdf"));
    std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("save_copy"), copyPath));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    QJsonObject data = H::structured(result).value(QStringLiteral("data")).toObject();
    QCOMPARE(data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("incremental-save"));
    QCOMPARE(data.value(QStringLiteral("signatureCount")).toInt(), 1);
    const QByteArray copy = H::readFile(copyPath);
    QVERIFY(copy.size() > original.size());
    QVERIFY(copy.startsWith(original));
    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    QCOMPARE(H::readTexts(reader.readFromFile(copyPath), 1), QStringList({ QStringLiteral("Page 2 of 2") }));

    const quint64 version = tab->getDocument()->getVersion();
    result = fixture.callTool(QStringLiteral("edit"), H::createArguments(QJsonObject(), QStringLiteral("keep")));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    QCOMPARE(tab->getDocument()->getVersion(), version + 1);
    QCOMPARE(fixture.confirmations()->shown.back()->kind, pdf::PDFAppMcpConfirmationKind::Change);
    QCOMPARE(fixture.confirmations()->shown.back()->details.value(QStringLiteral("signatureCount")).toInt(), 1);
    data = H::structured(result).value(QStringLiteral("data")).toObject();
    QCOMPARE(data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("incremental-save"));
}

void AppMcpEditPageNumbersTest::notWrittenFilesConformToOutputSchema()
{
    // The generic result of the tools of the catalog (PDFDocumentToolResult::toJson) writes notWrittenFiles and
    // failedFiles; the closed outputSchema of the tools must declare them (the gap of renderingIssues). pages.split of
    // 4 pages, 2 per file, into a folder twice: the second call with existingFiles skip writes nothing - both names are
    // in notWrittenFiles, and the result conforms to the outputSchema of the tool pages
    using H = AppMcpEditPageNumbersHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = H::open(fixture, H::createDocument(4, QSizeF(200, 200)), QStringLiteral("split.pdf"));
    QVERIFY(tab);
    const QString folder = fixture.path(QStringLiteral("split"));
    QVERIFY(QDir().mkpath(folder));

    QJsonObject split{ { QStringLiteral("rule"), QStringLiteral("every-n-pages") }, { QStringLiteral("pagesPerFile"), 2 }, { QStringLiteral("folder"), folder } };
    QJsonObject arguments{ { QStringLiteral("action"), QStringLiteral("split") }, { QStringLiteral("documentId"), tab->getDocument()->getId() }, { QStringLiteral("split"), split } };
    std::optional<pdf::PDFMcpCallResult> result = fixture.waitResult(fixture.startCall(QStringLiteral("pages"), arguments));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 2);

    split.insert(QStringLiteral("existingFiles"), QStringLiteral("skip"));
    arguments.insert(QStringLiteral("split"), split);
    result = fixture.waitResult(fixture.startCall(QStringLiteral("pages"), arguments));
    QVERIFY2(!H::isError(result), qPrintable(H::text(result)));
    const QJsonObject structured = result->toQJson().value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("split")).toObject();
    QCOMPARE(structured.value(QStringLiteral("notWrittenFiles")).toArray().size(), 2);
    QVERIFY(structured.value(QStringLiteral("files")).toArray().isEmpty());
    const QStringList violations = fixture.checkOutputSchema(QStringLiteral("pages"), *result);
    QVERIFY2(violations.isEmpty(), qPrintable(violations.join(QStringLiteral("; "))));
}

void AppMcpEditPageNumbersTest::documentExamplesRun()
{
    // Every call of the section of page-numbers in edit.md validates against the input schema of the tool edit and
    // runs (the core tool, as the bridge runs it) against 12 pages of A4: success, the numbered pages and the texts of
    // the first and the last number the example says (worked out by hand, in the order of the calls of the file), and
    // the first number read back from the written document
    using H = AppMcpEditPageNumbersHelper;
    struct Expected
    {
        QList<int> pages;
        QString firstText;
        QString lastText;
    };
    static const std::vector<Expected> expected = {
        { { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }, QStringLiteral("1"), QStringLiteral("12") },                   // "@" at the bottom center
        { { 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }, QStringLiteral("- i -"), QStringLiteral("- x -") },                  // pages 3-12, "- @ -" in lowercase roman numerals from 1
        { { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }, QStringLiteral("Page 1 of 12"), QStringLiteral("Page 12 of 12") }, // a custom box 150, 10, 50 x 10 mm (inside of A4)
        { { 5, 7, 9, 11 }, QStringLiteral("1"), QStringLiteral("4") },                                              // the odd pages from 5, from the number 1
    };

    const QString reference = H::getReference();
    const QString section = H::getSection(reference);
    QVERIFY(!section.isEmpty());
    const std::vector<pdf::PDFAppMcpDocumentedCall> calls = H::getCalls(section);
    QCOMPARE(calls.size(), expected.size());
    QCOMPARE(H::getCalls(reference).size(), calls.size());

    const std::optional<pdf::PDFMcpSchema> schema = pdf::PDFAppMcpCatalogTools::createInputSchema(pdf::PDFDocumentToolCategory::Edit, pdf::PDFAppMcpPermissions::createAll(pdf::PDFAppMcpPermission::Allow));
    QVERIFY(schema);
    const pdf::PDFDocument document = H::createDocument(12, QSizeF(H::A4_WIDTH, H::A4_HEIGHT));

    for (size_t i = 0; i < calls.size(); ++i)
    {
        const pdf::PDFAppMcpDocumentedCall& call = calls[i];
        const QString context = QStringLiteral("edit.md, example %1").arg(i + 1);
        QVERIFY2(call.error.isEmpty(), qPrintable(context + QStringLiteral(": ") + call.error));
        QCOMPARE(call.toolName, QStringLiteral("edit"));
        QStringList errors;
        QVERIFY2(schema->validate(call.arguments, QString(), &errors), qPrintable(context + QStringLiteral(": ") + errors.join(QStringLiteral("; "))));

        QString givenErrors;
        const pdf::PDFDocumentToolResult result = H::runCall(document, call.arguments, &givenErrors);
        QVERIFY2(givenErrors.isEmpty(), qPrintable(context + QStringLiteral(": ") + givenErrors));
        QVERIFY2(result.isSuccess(), qPrintable(context + QStringLiteral(": ") + result.message));
        QVERIFY2(H::toList(result.data.value(QStringLiteral("numberedPages"))) == expected[i].pages,
                 qPrintable(context + QStringLiteral(": ") + QString::fromUtf8(QJsonDocument(result.data.value(QStringLiteral("numberedPages")).toArray()).toJson(QJsonDocument::Compact))));
        QCOMPARE(result.data.value(QStringLiteral("firstText")).toString(), expected[i].firstText);
        QCOMPARE(result.data.value(QStringLiteral("lastText")).toString(), expected[i].lastText);
        QCOMPARE(result.data.value(QStringLiteral("movedCount")).toInt(), 0);
        QVERIFY(!result.documents.empty() && result.documents.front().document);
        QCOMPARE(H::readTexts(*result.documents.front().document, expected[i].pages.front() - 1), QStringList({ expected[i].firstText }));
    }
}

void AppMcpEditPageNumbersTest::documentNamesAreKnown()
{
    // Every name of a parameter or of a key in a code span of the section of page-numbers (camelCase, snake_case) is a name of the
    // contract of the tool edit or a key of the data of a run of the documented calls - and every key of those data is
    // named in the section (the document says what the code gives)
    using H = AppMcpEditPageNumbersHelper;
    const QString section = H::getSection(H::getReference());
    QVERIFY(!section.isEmpty());

    std::set<QString> names;
    const std::optional<pdf::PDFAppMcpToolSpec> spec = pdf::PDFAppMcpCatalogTools::createToolSpec(pdf::PDFDocumentToolCategory::Edit);
    QVERIFY(spec);
    for (const auto& property : spec->commonProperties)
    {
        names.insert(property.first);
        H::collectNames(property.second, &names);
    }
    const pdf::PDFAppMcpActionSpec* action = spec->findAction(u"page-numbers");
    QVERIFY(action);
    H::collectNames(action->input, &names);
    H::collectNames(action->output, &names);
    names.insert(QStringLiteral("structuredContent"));

    // The keys of the data of the runs of the documented calls
    const pdf::PDFDocument document = H::createDocument(12, QSizeF(H::A4_WIDTH, H::A4_HEIGHT));
    std::set<QString> dataKeys;
    for (const pdf::PDFAppMcpDocumentedCall& call : H::getCalls(section))
    {
        QString givenErrors;
        const pdf::PDFDocumentToolResult result = H::runCall(document, call.arguments, &givenErrors);
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        for (auto it = result.data.constBegin(); it != result.data.constEnd(); ++it)
        {
            dataKeys.insert(it.key());
        }
        H::collectKeys(result.data, &names);
    }
    QVERIFY(dataKeys.size() >= 9);

    // A key a documented call cannot give: the family, which is not installed (PDFDocumentToolPageNumbers::execute,
    // QFontDatabase::hasFamily false - every run here has the test family)
    names.insert(QStringLiteral("fontNotInstalled"));

    // A name is camelCase or snake_case (the expression of linksAndNames of UnitTestsAppMcpEditDocs): a misspelled
    // save_copies or return_text is found as well
    static const QRegularExpression code(QStringLiteral("`([^`\\n]+)`"));
    static const QRegularExpression camelOrSnake(QStringLiteral("^[a-z][a-z0-9]*([A-Z][a-zA-Z0-9]*|(_[a-z0-9]+)+)$"));
    std::set<QString> spans;
    QRegularExpressionMatchIterator iterator = code.globalMatch(section);
    int checked = 0;
    while (iterator.hasNext())
    {
        const QString span = iterator.next().captured(1).trimmed();
        spans.insert(span);
        if (camelOrSnake.match(span).hasMatch())
        {
            QVERIFY2(names.count(span), qPrintable(QStringLiteral("edit.md, the section of page-numbers: unknown name ") + span));
            ++checked;
        }
    }
    QVERIFY(checked > 20);

    for (const QString& key : dataKeys)
    {
        QVERIFY2(spans.count(key), qPrintable(QStringLiteral("edit.md, the section of page-numbers does not name the key %1 of the data").arg(key)));
    }
}

int main(int argc, char* argv[])
{
    // Child processes of the tests of two instances (AppMcpFixture::secondInstance)
    const int childResult = pdftest::AppMcpFixture::runChild(argc, argv);
    if (childResult >= 0)
    {
        return childResult;
    }

    QApplication application(argc, argv);
    application.setAttribute(Qt::AA_Use96Dpi, true);
    AppMcpEditPageNumbersTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_appmcpeditpagenumberstest.moc"
