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

#include "pdfdocumentbuilder.h"
#include "pdfdocumentmerger.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttool_compare.h"
#include "pdfdocumenttool_compress.h"
#include "pdfdocumenttool_inkcoverage.h"
#include "pdfdocumenttool_measure.h"
#include "pdfdocumenttool_objectinspector.h"
#include "pdfdocumenttool_outputpreview.h"
#include "pdfdocumenttool_redact.h"
#include "pdfdocumenttool_report.h"
#include "pdfdocumenttool_softproof.h"
#include "pdfdocumenttool_statistics.h"
#include "pdfdocumenttool_signature.h"
#include "pdfdocumenttool_signbyhand.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolparameter.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumenttoolsuggestions.h"
#include "pdfexecutionpolicy.h"
#include "pdfdocumentwriter.h"
#include "pdfsecurityhandler.h"

#include "testdocumenttool.h"
#include "mergetestpdf.h"

#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTranslator>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <thread>

/// Helpers of the test
class DocumentToolTestHelper
{
public:
    DocumentToolTestHelper() = delete;

    static QString id(const char* text) { return QString::fromLatin1(text); }

    static QStringList ids(std::initializer_list<const char*> texts)
    {
        QStringList result;
        for (const char* text : texts)
        {
            result << QString::fromLatin1(text);
        }
        return result;
    }

    /// Document with the pages of the sizes (portrait / landscape)
    static pdf::PDFDocumentPointer createDocument(const std::vector<QSizeF>& sizes)
    {
        pdf::PDFDocumentBuilder builder;
        for (const QSizeF& size : sizes)
        {
            builder.appendPage(QRectF(QPointF(0, 0), size));
        }
        builder.setDocumentTitle(QStringLiteral("Original"));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// Five pages: 1 portrait, 2 landscape, 3 portrait, 4 landscape, 5 portrait
    static pdf::PDFDocumentPointer createMixedDocument()
    {
        const QSizeF portrait(595, 842);
        const QSizeF landscape(842, 595);
        return createDocument({ portrait, landscape, portrait, landscape, portrait });
    }

    static pdf::PDFDocumentToolContext createContext(pdf::PDFDocumentPointer document)
    {
        pdf::PDFDocumentToolContext context;
        pdf::PDFDocumentToolInputDocument input;
        input.document = std::move(document);
        input.fileName = QStringLiteral("input.pdf");
        context.documents.push_back(input);
        return context;
    }

    static pdf::PDFDocumentToolPair pair(const char* from, const char* to, qint64 count, qint64 lastUsed)
    {
        return { QString::fromLatin1(from), QString::fromLatin1(to), count, lastUsed };
    }

    static const pdf::PDFDocumentToolPair* findPair(const std::vector<pdf::PDFDocumentToolPair>& pairs, const char* to)
    {
        for (const pdf::PDFDocumentToolPair& pair : pairs)
        {
            if (pair.toTool == QLatin1String(to))
            {
                return &pair;
            }
        }
        return nullptr;
    }

    static QString normalizeError(const pdf::PDFDocumentToolParameterDefinition& definition, const QVariant& value)
    {
        QVariant normalized;
        return definition.normalize(value, &normalized);
    }

    static QVariant normalized(const pdf::PDFDocumentToolParameterDefinition& definition, const QVariant& value)
    {
        QVariant result;
        const QString error = definition.normalize(value, &result);
        return error.isEmpty() ? result : QVariant();
    }
};

/// Translator of the test: every text of the contexts of the tools gets the prefix "[T] "
/// Marks every text of every context: what follows the language has the mark
class DocumentToolMarkingTranslator : public QTranslator
{
public:
    QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(context);
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        return QStringLiteral("[T] ") + QString::fromUtf8(sourceText);
    }

    bool isEmpty() const override { return false; }
};

/// The texts of a definition accept only a constant source text (PDFDocumentToolText):
/// a tool written the old way - a translated QString - does not compile
template<typename Text>
concept DocumentToolDefinitionAccepts = requires(const QString& name, Text text)
{
    pdf::PDFDocumentToolParameterDefinition::createBool(pdftest::TestDocumentTool::tr, name, text, text, true);
};

template<typename Text>
concept DocumentToolDefinitionOfOldForm = requires(const QString& name, Text text)
{
    pdf::PDFDocumentToolParameterDefinition::createBool(name, text, text, true);
};

template<typename Text>
concept DocumentToolOptionAccepts = requires(const QString& id, Text text)
{
    pdf::PDFDocumentToolParameterOption(id, text);
};

static_assert(DocumentToolDefinitionAccepts<const char*>);
static_assert(!DocumentToolDefinitionAccepts<QString>);
static_assert(!DocumentToolDefinitionAccepts<QLatin1String>);
static_assert(!DocumentToolDefinitionOfOldForm<QString>);
static_assert(DocumentToolOptionAccepts<const char*>);
static_assert(!DocumentToolOptionAccepts<QString>);

class DocumentToolTestTranslator : public QTranslator
{
public:
    QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);

        const QByteArray contextName(context);
        if (contextName == "pdf::PDFDocumentToolParameterDefinition" || contextName == "pdf::PDFDocumentTool")
        {
            return QStringLiteral("[T] ") + QString::fromUtf8(sourceText);
        }
        return QString();
    }

    bool isEmpty() const override { return false; }
};

/// Tool with a hostile definition (a duplicate parameter name)
class InvalidParametersTool : public pdf::PDFDocumentTool
{
public:
    QString getId() const override { return QStringLiteral("review.measure"); }

    pdf::PDFDocumentToolParameterDefinitions getParameters() const override
    {
        return { pdf::PDFDocumentToolParameterDefinition::createBool(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, false),
                 pdf::PDFDocumentToolParameterDefinition::createBool(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, true) };
    }

    pdf::PDFDocumentToolResult execute(const pdf::PDFDocumentToolContext&, const QVariantMap&, const pdf::PDFOperationControl*, pdf::PDFProgressSink*) const override
    {
        return pdf::PDFDocumentToolResult();
    }
};

/// Tool, whose id is not in the catalog
class UnknownTool : public pdf::PDFDocumentTool
{
public:
    explicit UnknownTool(QString id) : m_id(std::move(id)) { }

    QString getId() const override { return m_id; }
    pdf::PDFDocumentToolParameterDefinitions getParameters() const override { return {}; }

    pdf::PDFDocumentToolResult execute(const pdf::PDFDocumentToolContext&, const QVariantMap&, const pdf::PDFOperationControl*, pdf::PDFProgressSink*) const override
    {
        return pdf::PDFDocumentToolResult();
    }

private:
    QString m_id;
};

/// Tool of the catalog without parameters, which returns a result inconsistent with its context
class InconsistentTool : public pdf::PDFDocumentTool
{
public:
    explicit InconsistentTool(bool isNullDocument = false) : m_isNullDocument(isNullDocument) { }

    QString getId() const override { return QStringLiteral("convert.blank"); }
    pdf::PDFDocumentToolParameterDefinitions getParameters() const override { return {}; }

    pdf::PDFDocumentToolResult execute(const pdf::PDFDocumentToolContext&, const QVariantMap&, const pdf::PDFOperationControl*, pdf::PDFProgressSink*) const override
    {
        pdf::PDFDocumentToolResult result;
        pdf::PDFDocumentToolOutputDocument output;
        output.kind = m_isNullDocument ? pdf::PDFDocumentToolOutputDocument::Kind::New : pdf::PDFDocumentToolOutputDocument::Kind::Changed;
        output.inputIndex = 3;
        if (!m_isNullDocument)
        {
            output.document = DocumentToolTestHelper::createDocument({ QSizeF(100, 100) });
        }
        result.documents.push_back(output);
        return result;
    }

private:
    bool m_isNullDocument = false;
};

/// The core of the tools of phase 2 prepared in step 6 (package D): the extended
/// data of the catalog, the suggestions of the next tools, the tool interface,
/// its parameters, results and registry, the test tool
class DocumentToolTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void cleanup();

    void catalogExtendedInterface();
    void catalogExtendedData();
    void catalogResultColumns();
    void catalogPermissions();
    void catalogResultKindsAndInputs();
    void catalogPermissionsOwnerPassword();
    void catalogStartTexts();
    void catalogHelpTopics();
    void catalogSignaturesAndRedaction();
    void catalogReviewTools();
    void catalogReviewCompareMeasure();
    void parameterSensitiveValue();
    void contextFromSnapshot();
    void progressPhases();
    void progressCounter();
    void progressFromThreads();
    void parameterStored();
    void parameterMcpExcluded();
    void resultOutputFiles();
    void finalPreview();
    void suggestionsInterface();
    void suggestionsO21();
    void suggestionsHostilePairs();
    void availability();
    void parameterDefinitionsEachType();
    void parameterDefinitionValidity();
    void pageSelection();
    void jsonSchemaExact();
    void schemaInEnglishUnderTranslator();
    void definitionTextsTranslated();
    void definitionOldFormRefused();
    void validationHostile();
    void validationTranslated();
    void storageValues();
    void resultModel();
    void registryRules();
    void registryThreads();
    void testToolExecute();
    void testToolCancellation();
    void testToolPreview();
};

void DocumentToolTest::cleanup()
{
    pdf::PDFDocumentToolRegistry::clearForTests();
}

void DocumentToolTest::catalogExtendedInterface()
{
    // Every tool has its kinds; the default successors are valid, at most three, never the tool itself
    for (const pdf::PDFDocumentToolCatalogEntry& tool : pdf::PDFDocumentToolCatalog::getTools())
    {
        const QStringList successors = tool.getDefaultSuccessors();
        QVERIFY(successors.size() <= pdf::PDFDocumentToolCatalog::MAXIMUM_DEFAULT_SUCCESSORS);
        QVERIFY(!successors.contains(tool.getId()));
        for (const QString& successor : successors)
        {
            QVERIFY(pdf::PDFDocumentToolCatalog::isValidToolId(successor));
        }
        Q_UNUSED(tool.getInputKind());
        Q_UNUSED(tool.getResultKind());
        Q_UNUSED(tool.getExternalDependency());
        Q_UNUSED(tool.getPdfToolCommand());
    }

    // At most one row of the extended data per tool, only tools of the catalog
    QStringList ids;
    for (const pdf::PDFDocumentToolExtendedData& data : pdf::PDFDocumentToolCatalog::getExtendedData())
    {
        QVERIFY(pdf::PDFDocumentToolCatalog::isValidToolId(data.getId()));
        QVERIFY(!ids.contains(data.getId()));
        ids << data.getId();
        QCOMPARE(pdf::PDFDocumentToolCatalog::findExtendedData(data.getId()), &data);
    }
    QVERIFY(!pdf::PDFDocumentToolCatalog::findExtendedData(u"unknown.tool"));
    QVERIFY(!pdf::PDFDocumentToolCatalog::findExtendedData(QString(1000, QLatin1Char('a'))));
}

void DocumentToolTest::catalogResultColumns()
{
    using Preselected = pdf::PDFDocumentToolPreselectedResult;
    using Signature = pdf::PDFDocumentToolSignatureImpact;
    using Result = pdf::PDFDocumentToolResultKind;

    // Choices different from the default of the kind: tools.md 9.3 point 11 (the
    // tools which cannot be taken back and the encryption have a copy, the tools which
    // write only a new file have a file), the frames of Figma 296:2761 (Compress
    // a copy), 438:14342 (Remove Hidden Data a copy), 339:9601 (Extract Text a file)
    const std::map<QString, Preselected> preselected =
    {
        { QStringLiteral("optimize.compress"), Preselected::Copy },
        { QStringLiteral("protect.sanitize"), Preselected::Copy },
        { QStringLiteral("optimize.bitonal"), Preselected::Copy },
        { QStringLiteral("protect.password"), Preselected::Copy },
        { QStringLiteral("protect.permissions"), Preselected::Copy },
        { QStringLiteral("protect.certificate-encrypt"), Preselected::Copy },
        { QStringLiteral("protect.unlock"), Preselected::Copy },
        { QStringLiteral("protect.redact"), Preselected::File },
        { QStringLiteral("protect.sign"), Preselected::File },
        { QStringLiteral("protect.timestamp"), Preselected::File },
    };

    // O31: these tools rewrite the whole file, only a copy is offered for a signed document;
    // owner answer Q4.14 of step 4: the images and the pages of Optimize Images, Grayscale and
    // Black & White would stay in the earlier revision of an incremental update; B80 of step 5:
    // an incremental update cannot change the encryption (the earlier revisions keep the old key)
    const QStringList lostCopyOnly = { QStringLiteral("optimize.compress"), QStringLiteral("optimize.structure"), QStringLiteral("protect.sanitize"),
                                       QStringLiteral("optimize.images"), QStringLiteral("optimize.grayscale"), QStringLiteral("optimize.bitonal"),
                                       QStringLiteral("protect.password"), QStringLiteral("protect.permissions"), QStringLiteral("protect.certificate-encrypt"),
                                       QStringLiteral("protect.unlock") };

    for (const pdf::PDFDocumentToolCatalogEntry& tool : pdf::PDFDocumentToolCatalog::getTools())
    {
        const auto iterator = preselected.find(tool.getId());
        if (iterator != preselected.end())
        {
            QCOMPARE(tool.getPreselectedResult(), iterator->second);
        }
        else
        {
            switch (tool.getResultKind())
            {
                case Result::ChangeDocument:
                    QCOMPARE(tool.getPreselectedResult(), Preselected::Keep);
                    break;
                case Result::NewDocument:
                    QCOMPARE(tool.getPreselectedResult(), Preselected::NewTab);
                    break;
                case Result::Files:
                    QCOMPARE(tool.getPreselectedResult(), Preselected::File);
                    break;
                case Result::Analysis:
                    QCOMPARE(tool.getPreselectedResult(), Preselected::None);
                    break;
            }
        }

        if (lostCopyOnly.contains(tool.getId()))
        {
            QCOMPARE(tool.getSignatureImpact(), Signature::LostCopyOnly);
        }
        else if (tool.getResultKind() == Result::ChangeDocument)
        {
            QCOMPARE(tool.getSignatureImpact(), Signature::IncrementalSave);
        }
        else
        {
            QCOMPARE(tool.getSignatureImpact(), Signature::None);
        }
    }

    // A tool of the batch by its name: the frames name these choices
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.structure")->getPreselectedResult(), Preselected::Keep);
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.rotate")->getPreselectedResult(), Preselected::Keep);
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.remove")->getPreselectedResult(), Preselected::Keep);
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"protect.remove-links")->getPreselectedResult(), Preselected::Keep);
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.extract-text")->getPreselectedResult(), Preselected::File);
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.merge")->getPreselectedResult(), Preselected::NewTab);
}

void DocumentToolTest::catalogPermissions()
{
    using Permission = pdf::PDFSecurityHandler::Permission;
    using Permissions = std::vector<Permission>;

    // ISO 32000-2, 7.6.4.2, Table 22, every bit of the list is needed (owner 2026-11-06); a tool
    // of the catalog outside of the first batch and of steps 2 and 3 asks for nothing until it is
    // implemented. Bit 11 "Assemble the document (insert, rotate, or delete pages ...)": Rotate,
    // Remove; bit 4 "Modify the contents ... other than those controlled by bits 6, 9, and 11":
    // the tools, which rewrite the document; bit 6 "Add or modify text annotations ...": the
    // links; bit 5 "Copy or otherwise extract text and graphics": Extract Text. Merge inserts the
    // pages of a document into another one (bit 11; its validation needs also the owner password
    // of a document with another restriction, step 2 of phase 2, Q2). Blank PDF has no input.
    // Step 3 (plan Q4 with R4): Split, Extract Pages and Interleave Pages assemble new documents
    // of the pages (bit 11 and the rule of Merge), Insert Pages and Add Image as Page insert
    // pages (bit 11); Crop Pages, Resize Pages and Set Page Boxes change the boxes and the content
    // of the pages, which bit 11 does not name (bit 4); Images to PDF has no input document.
    // Step 3b (plan RB3 a): the row of Manage Pages is its output This document - bit 11; its new
    // documents follow the rule of Merge by its parameters (PDFDocumentTool::isNewDocumentOfInputs).
    // Step 4 (plan B79, owner answer Q4.5): Optimize Images, Grayscale and Black & White rewrite the
    // images or the pages (bit 4); Extract Images, PDF to Images and Create Audio Book take the
    // graphics or the text out of the document into files (bit 5).
    // Step 5 (plan 4.6, R5-4): only the owner changes the security of a document (7.6.4.1) - every
    // bit of Table 22, and the owner authorization in the application (isSecurityChange).
    // Step 6 (plan 5.1, R6-8): a new signature field needs bit 6 and bit 4 ("create or modify
    // interactive form fields (including signature fields)" - Sign, the field of Add Timestamp); Sign
    // by Hand writes into the content of the pages (bit 4); Redact Content follows the rule of Merge
    // (no bit of its row, isNewDocumentOfInputs); Manage Certificates has no input document.
    // Edit Content (GUI_overhaul/edit_tool/zadani.md, KE.6): it rewrites the content of the pages - bit 4
    // "Modify the contents of the document by operations other than those controlled by bits 6, 9, and 11".
    // Add Page Numbers (GUI_overhaul/page_numbers/plan.md, decision 5): as Edit Content - bit 4.
    const Permissions everyPermission({ Permission::PrintLowResolution, Permission::Modify, Permission::CopyContent, Permission::ModifyInteractiveItems,
                                        Permission::ModifyFormFields, Permission::Accessibility, Permission::Assemble, Permission::PrintHighResolution });
    const std::map<QString, Permissions> expected =
    {
        { QStringLiteral("protect.sign"), Permissions({ Permission::Modify, Permission::ModifyInteractiveItems }) },
        { QStringLiteral("protect.timestamp"), Permissions({ Permission::Modify, Permission::ModifyInteractiveItems }) },
        { QStringLiteral("protect.sign-by-hand"), Permissions({ Permission::Modify }) },
        { QStringLiteral("protect.password"), everyPermission },
        { QStringLiteral("protect.permissions"), everyPermission },
        { QStringLiteral("protect.certificate-encrypt"), everyPermission },
        { QStringLiteral("protect.unlock"), everyPermission },
        { QStringLiteral("optimize.images"), Permissions({ Permission::Modify }) },
        { QStringLiteral("optimize.grayscale"), Permissions({ Permission::Modify }) },
        { QStringLiteral("optimize.bitonal"), Permissions({ Permission::Modify }) },
        { QStringLiteral("convert.extract-images"), Permissions({ Permission::CopyContent }) },
        { QStringLiteral("convert.pdf-to-images"), Permissions({ Permission::CopyContent }) },
        { QStringLiteral("convert.audiobook"), Permissions({ Permission::CopyContent }) },
        { QStringLiteral("pages.manage"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.rotate"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.remove"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.merge"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.split"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.extract"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.interleave"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.insert"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.add-image"), Permissions({ Permission::Assemble }) },
        { QStringLiteral("pages.crop"), Permissions({ Permission::Modify }) },
        { QStringLiteral("pages.resize"), Permissions({ Permission::Modify }) },
        { QStringLiteral("pages.boxes"), Permissions({ Permission::Modify }) },
        // Prepare Scanned Pages (OCR stage O8): the boxes and the content of the pages, as Crop Pages; the split of a
        // page adds Assemble by the plan of a run (PDFDocumentToolPrepareScans::getRequiredPermissions)
        { QStringLiteral("pages.prepare-scans"), Permissions({ Permission::Modify }) },
        { QStringLiteral("optimize.compress"), Permissions({ Permission::Modify }) },
        { QStringLiteral("optimize.structure"), Permissions({ Permission::Modify }) },
        { QStringLiteral("protect.sanitize"), Permissions({ Permission::Modify }) },
        { QStringLiteral("protect.remove-links"), Permissions({ Permission::ModifyInteractiveItems }) },
        { QStringLiteral("convert.extract-text"), Permissions({ Permission::CopyContent }) },
        { QStringLiteral("edit.content"), Permissions({ Permission::Modify }) },
        { QStringLiteral("edit.page-numbers"), Permissions({ Permission::Modify }) },
    };

    // The tools, which change the security: the four tools of the subgroup Encryption, no other one
    const QStringList securityChanges = { QStringLiteral("protect.password"), QStringLiteral("protect.permissions"),
                                          QStringLiteral("protect.certificate-encrypt"), QStringLiteral("protect.unlock") };
    for (const pdf::PDFDocumentToolCatalogEntry& tool : pdf::PDFDocumentToolCatalog::getTools())
    {
        const auto iterator = expected.find(tool.getId());
        QVERIFY2(tool.getRequiredPermissions() == (iterator != expected.end() ? iterator->second : Permissions()), qPrintable(tool.getId()));
        QVERIFY2(tool.isSecurityChange() == securityChanges.contains(tool.getId()), qPrintable(tool.getId()));
        QVERIFY2(tool.isSecurityChange() == (tool.getSubgroupId() == QLatin1String("encryption")), qPrintable(tool.getId()));
    }

    // Documents: no handler grants everything, nullptr nothing
    const pdf::PDFDocumentToolCatalogEntry* rotate = pdf::PDFDocumentToolCatalog::findTool(u"pages.rotate");
    const pdf::PDFDocumentToolCatalogEntry* compress = pdf::PDFDocumentToolCatalog::findTool(u"optimize.compress");
    const pdf::PDFDocumentToolCatalogEntry* statistics = pdf::PDFDocumentToolCatalog::findTool(u"review.statistics");
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    const pdf::PDFDocument plain = builder.build();
    QVERIFY(compress->isPermitted(&plain));
    QVERIFY(!compress->isPermitted(nullptr));

    class PermissionHandler : public pdf::PDFNoneSecurityHandler
    {
    public:
        explicit PermissionHandler(uint32_t permissions) : m_permissions(permissions) { }
        virtual bool isAllowed(pdf::PDFSecurityHandler::Permission permission) const override { return m_permissions & uint32_t(permission); }
        virtual pdf::PDFSecurityHandler* clone() const override { return new PermissionHandler(m_permissions); }

    private:
        uint32_t m_permissions;
    };

    const auto createDocument = [&plain](uint32_t permissions)
    {
        pdf::PDFObjectStorage storage = plain.getStorage();
        storage.setSecurityHandler(pdf::PDFSecurityHandlerPointer(new PermissionHandler(permissions)));
        return pdf::PDFDocument(std::move(storage), pdf::PDFVersion(2, 0), QByteArray());
    };

    const pdf::PDFDocument assembleOnly = createDocument(uint32_t(Permission::Assemble));
    const pdf::PDFDocument modifyOnly = createDocument(uint32_t(Permission::Modify));
    const pdf::PDFDocument nothing = createDocument(0);
    QVERIFY(rotate->isPermitted(&assembleOnly));

    // Bit 4 covers the changes other than those of bit 11: it does not allow to turn a page
    QVERIFY(!rotate->isPermitted(&modifyOnly));
    QVERIFY(!rotate->isPermitted(&nothing));
    QVERIFY(!compress->isPermitted(&assembleOnly));
    QVERIFY(compress->isPermitted(&modifyOnly));
    QVERIFY(statistics->isPermitted(&nothing));

    // Edit Content rewrites the content of the pages: bit 4 allows it, bit 11 alone does not (KE.6)
    const pdf::PDFDocumentToolCatalogEntry* content = pdf::PDFDocumentToolCatalog::findTool(u"edit.content");
    QVERIFY(content);
    QVERIFY(content->isPermitted(&modifyOnly));
    QVERIFY(!content->isPermitted(&assembleOnly));
    QVERIFY(!content->isPermitted(&nothing));

    // The base class of the tools refuses a document without the permission, one tool for the GUI and MCP
    class CompressIdTool : public pdf::PDFDocumentTool
    {
    public:
        QString getId() const override { return QStringLiteral("optimize.compress"); }
        pdf::PDFDocumentToolParameterDefinitions getParameters() const override { return { }; }
        pdf::PDFDocumentToolResult execute(const pdf::PDFDocumentToolContext&, const QVariantMap&, const pdf::PDFOperationControl*, pdf::PDFProgressSink*) const override
        {
            ++m_executeCount;
            return pdf::PDFDocumentToolResult();
        }

        mutable int m_executeCount = 0;
    };

    CompressIdTool tool;
    pdf::PDFDocumentToolContext context = pdf::PDFDocumentToolContext::create(pdf::PDFDocumentToolInputDocument::create(pdf::PDFDocumentPointer(new pdf::PDFDocument(nothing)), QByteArray(), QString(), false));
    const pdf::PDFDocumentToolResult refused = tool.run(context, QVariantMap(), nullptr, nullptr);
    QCOMPARE(refused.status, pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(tool.m_executeCount, 0);

    context = pdf::PDFDocumentToolContext::create(pdf::PDFDocumentToolInputDocument::create(pdf::PDFDocumentPointer(new pdf::PDFDocument(modifyOnly)), QByteArray(), QString(), false));
    QCOMPARE(tool.run(context, QVariantMap(), nullptr, nullptr).status, pdf::PDFDocumentToolResultStatus::Success);
    QCOMPARE(tool.m_executeCount, 1);
}

void DocumentToolTest::catalogResultKindsAndInputs()
{
    using Kind = pdf::PDFDocumentToolResultKind;
    using Kinds = std::vector<Kind>;
    using Range = pdf::PDFDocumentToolInputCountRange;
    const auto tool = [](const char* id) { return pdf::PDFDocumentToolCatalog::findTool(QString::fromLatin1(id)); };

    // Plan of step 3 of phase 2, 4.2: Extract Pages makes one new document (one-file) or a file
    // per page (one-file-per-page, written by the tool); the kind of the catalog goes first
    QCOMPARE(tool("pages.extract")->getPossibleResultKinds(), Kinds({ Kind::NewDocument, Kind::Files }));
    QCOMPARE(tool("pages.split")->getPossibleResultKinds(), Kinds({ Kind::Files }));
    QCOMPARE(tool("pages.merge")->getPossibleResultKinds(), Kinds({ Kind::NewDocument }));
    QCOMPARE(tool("pages.rotate")->getPossibleResultKinds(), Kinds({ Kind::ChangeDocument }));
    for (const pdf::PDFDocumentToolCatalogEntry& entry : pdf::PDFDocumentToolCatalog::getTools())
    {
        QCOMPARE(entry.getPossibleResultKinds().front(), entry.getResultKind());
    }

    // K41: Merge 2 to 1000 inputs, Interleave exactly the front and the back sides, Images to PDF
    // 1 to 1000 images (it opens no document), a tool of the tab one document, Blank PDF none
    QCOMPARE(tool("pages.merge")->getInputCountRange(), (Range{ 2, 1000 }));
    QCOMPARE(tool("pages.interleave")->getInputCountRange(), (Range{ 2, 2 }));
    QCOMPARE(tool("convert.images-to-pdf")->getInputCountRange(), (Range{ 1, 1000 }));
    QCOMPARE(tool("pages.split")->getInputCountRange(), (Range{ 1, 1 }));
    QCOMPARE(tool("convert.blank")->getInputCountRange(), (Range{ 0, 0 }));
    QVERIFY(!tool("pages.interleave")->getInputCountRange().contains(3));
    QVERIFY(tool("pages.interleave")->getInputCountRange().contains(2));

    // Q4 (owner answer Q2 of step 2): the new documents of the pages of the inputs are not
    // encrypted - Merge, Extract Pages, Interleave Pages and the files of Split; a change of the
    // open document, a text export and a tool without an input document are not
    for (const char* id : { "pages.merge", "pages.extract", "pages.interleave", "pages.split" })
    {
        QVERIFY2(tool(id)->isNewDocumentOfInputs(), id);
    }
    for (const char* id : { "pages.rotate", "pages.insert", "pages.crop", "convert.extract-text", "convert.images-to-pdf", "convert.blank" })
    {
        QVERIFY2(!tool(id)->isNewDocumentOfInputs(), id);
    }

    // The defaults of a tool are the data of its catalog entry; a tool outside of the catalog
    // changes the open document of one input
    const pdftest::TestDocumentTool extract(QStringLiteral("pages.extract"));
    QCOMPARE(extract.getResultKind(QVariantMap()), Kind::NewDocument);
    QCOMPARE(extract.getPossibleResultKinds(), Kinds({ Kind::NewDocument, Kind::Files }));
    QCOMPARE(extract.getInputCountRange(), (Range{ 1, 1 }));
    const pdftest::TestDocumentTool unknown(QStringLiteral("unknown.tool"));
    QCOMPARE(unknown.getResultKind(QVariantMap()), Kind::ChangeDocument);
    QCOMPARE(unknown.getInputCountRange(), (Range{ 0, 0 }));

    // The values of the output of a run (plan of step 3b, RB3 a): a tool without its own rule gives
    // the row of its catalog entry for any parameters - the preselected choice, the signature impact
    // and the rule of new documents (Compress a copy and a whole rewrite, Merge a new document)
    const pdftest::TestDocumentTool compress(QStringLiteral("optimize.compress"));
    const pdf::PDFDocumentToolOutputTraits compressTraits = compress.getOutputTraits(QVariantMap({ { QStringLiteral("mode"), QStringLiteral("title") } }));
    QCOMPARE(compressTraits.entry, tool("optimize.compress"));
    QCOMPARE(compressTraits.resultKind, Kind::ChangeDocument);
    QCOMPARE(compressTraits.preselectedResult, pdf::PDFDocumentToolPreselectedResult::Copy);
    QCOMPARE(compressTraits.signatureImpact, pdf::PDFDocumentToolSignatureImpact::LostCopyOnly);
    QVERIFY(!compressTraits.isNewDocumentOfInputs);
    const pdftest::TestDocumentTool merge(QStringLiteral("pages.merge"));
    QVERIFY(merge.isNewDocumentOfInputs(QVariantMap()));
    QCOMPARE(merge.getPreselectedResult(QVariantMap()), pdf::PDFDocumentToolPreselectedResult::NewTab);
    QCOMPARE(merge.getSignatureImpact(QVariantMap()), pdf::PDFDocumentToolSignatureImpact::None);

    // The traits of an entry are the same row (the implicit conversion of the callers without a run)
    const pdf::PDFDocumentToolOutputTraits rotateRow(tool("pages.rotate"));
    QCOMPARE(rotateRow.preselectedResult, pdf::PDFDocumentToolPreselectedResult::Keep);
    QCOMPARE(rotateRow.signatureImpact, pdf::PDFDocumentToolSignatureImpact::IncrementalSave);
    const pdf::PDFDocumentToolOutputTraits none(nullptr);
    QCOMPARE(none.resultKind, Kind::ChangeDocument);
    QCOMPARE(none.preselectedResult, pdf::PDFDocumentToolPreselectedResult::None);
    QCOMPARE(none.signatureImpact, pdf::PDFDocumentToolSignatureImpact::None);
    QVERIFY(!unknown.getOutputTraits(QVariantMap()).entry);
}

void DocumentToolTest::catalogPermissionsOwnerPassword()
{
    // ISO 32000-2, 7.6.4.2: the owner password gives the full access; the user password only
    // what /P permits - here bit 4 (Modify) and bit 5 (CopyContent), no bit 6, no bit 11
    using Permission = pdf::PDFSecurityHandler::Permission;
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
    settings.userPassword = QStringLiteral("user");
    settings.ownerPassword = QStringLiteral("owner");
    settings.permissions = uint32_t(Permission::Modify) | uint32_t(Permission::CopyContent);
    builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
    pdf::PDFDocument document = builder.build();

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(bool(pdf::PDFDocumentWriter(nullptr).write(&buffer, &document)));
    buffer.close();

    const auto read = [&data](const QString& password)
    {
        int calls = 0;
        const auto getPassword = [&calls, password](bool* ok)
        {
            *ok = calls++ == 0;
            return password;
        };
        pdf::PDFDocumentReader reader(nullptr, getPassword, false, false);
        pdf::PDFDocument result = reader.readFromBuffer(data);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? result : pdf::PDFDocument();
    };

    const pdf::PDFDocument asUser = read(QStringLiteral("user"));
    const pdf::PDFDocument asOwner = read(QStringLiteral("owner"));
    QVERIFY(asUser.getStorage().getSecurityHandler() && asOwner.getStorage().getSecurityHandler());
    QCOMPARE(asUser.getStorage().getSecurityHandler()->getAuthorizationResult(), pdf::PDFSecurityHandler::AuthorizationResult::UserAuthorized);
    QCOMPARE(asOwner.getStorage().getSecurityHandler()->getAuthorizationResult(), pdf::PDFSecurityHandler::AuthorizationResult::OwnerAuthorized);

    // Table 22: the tools of bit 11 and bit 6 need what the user password does not give
    for (const char16_t* id : { u"pages.rotate", u"pages.remove", u"protect.remove-links" })
    {
        const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(id);
        QVERIFY2(!tool->isPermitted(&asUser), qPrintable(tool->getId()));
        QVERIFY2(tool->isPermitted(&asOwner), qPrintable(tool->getId()));
    }
    for (const char16_t* id : { u"optimize.compress", u"optimize.structure", u"protect.sanitize", u"convert.extract-text" })
    {
        const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(id);
        QVERIFY2(tool->isPermitted(&asUser), qPrintable(tool->getId()));
        QVERIFY2(tool->isPermitted(&asOwner), qPrintable(tool->getId()));
    }
}

void DocumentToolTest::catalogSignaturesAndRedaction()
{
    using Kind = pdf::PDFDocumentToolResultKind;
    const auto tool = [](const char* id) { return pdf::PDFDocumentToolCatalog::findTool(QString::fromLatin1(id)); };

    // Plan of step 6 of phase 2, R6-8: Sign with Certificate and Add Timestamp write an incremental
    // update of the exact bytes of their input - the encryption and the restrictions of the input stay,
    // so they are no new documents of their inputs (not the rule of Merge); Redact Content writes a new
    // document of the pages of its input, not encrypted (B139, the rule of Merge); Sign by Hand changes
    // the content of the pages (no level of a certification allows it, Table 257); Manage Certificates
    // writes nothing during a run (K6.11)
    for (const char* id : { "protect.sign", "protect.timestamp" })
    {
        QVERIFY2(tool(id)->isIncrementalUpdateOfInput(), id);
        QVERIFY2(!tool(id)->isNewDocumentOfInputs(), id);
        QVERIFY2(!pdf::PDFDocumentToolOutputTraits(tool(id)).isNewDocumentOfInputs, id);
    }
    QVERIFY(tool("protect.redact")->isNewDocumentOfInputs());
    QVERIFY(!tool("protect.redact")->isIncrementalUpdateOfInput());
    QVERIFY(tool("protect.sign-by-hand")->isPageChange());
    QCOMPARE(tool("protect.sign-by-hand")->getResultKind(), Kind::ChangeDocument);
    QCOMPARE(tool("protect.certificates")->getResultKind(), Kind::Analysis);

    // Edit Content (GUI_overhaul/edit_tool/zadani.md, KE.6, owner answer QE.3): as Sign by Hand - it rewrites
    // the content of the pages of the open document (Table 257: no level of a certification allows it, the
    // certification is removed with a warning), a signed document is saved by an incremental update, which
    // keeps its signatures; Keep in this tab is preselected (the default of a change of the document)
    QVERIFY(tool("edit.content")->isPageChange());
    QCOMPARE(tool("edit.content")->getResultKind(), Kind::ChangeDocument);
    QCOMPARE(tool("edit.content")->getSignatureImpact(), pdf::PDFDocumentToolSignatureImpact::IncrementalSave);
    QCOMPARE(tool("edit.content")->getPreselectedResult(), pdf::PDFDocumentToolPreselectedResult::Keep);
    QVERIFY(pdf::PDFDocumentToolOutputTraits(tool("edit.content")).isPageChange);

    // The tools, whose run changes the pages of the open document (ISO 32000-2, 12.8.2.2, Table 257; owner
    // decision of 13. 11. 2026, DocumentToolInsertTest::certificationRemovedByTools): the tools of the pages
    // with the output This document of Manage Pages, Sign by Hand, Edit Content and Add Page Numbers (a number in
    // the content of the pages, GUI_overhaul/page_numbers/plan.md, decision 5), no other row. A closed tool
    // (Recognize Text) gets its row, when it is implemented.
    const QStringList pageChanges = { QStringLiteral("pages.manage"), QStringLiteral("pages.insert"), QStringLiteral("pages.add-image"), QStringLiteral("pages.remove"),
                                      QStringLiteral("pages.rotate"), QStringLiteral("pages.crop"), QStringLiteral("pages.resize"), QStringLiteral("pages.boxes"),
                                      QStringLiteral("protect.sign-by-hand"), QStringLiteral("edit.content"), QStringLiteral("edit.page-numbers"),
                                      // OCR stage O8: the pages are cropped, split and their content is rotated (as Crop Pages)
                                      QStringLiteral("pages.prepare-scans") };

    // Tools.md 9.3 point 11: the tools, which do not change the open document and write only a new file; the
    // report PDF of Compare (plan of step 7, 4.9, R7-13: its file, Open the report in a new tab - 492:107143)
    const QStringList fileOnly = { QStringLiteral("protect.sign"), QStringLiteral("protect.timestamp"), QStringLiteral("protect.redact"), QStringLiteral("review.compare") };

    // R6-10: the gates of MCP and of the successors are properties of their own, not derived from the
    // change of the security - Sign is no change of the security, but it is always confirmed (a legal
    // act of the user) with the password typed in PDF4QT; Add Timestamp is always confirmed (a hash goes
    // to a third party), Sign by Hand too (R6-20: a drawn signature could be a forgery); no successor
    // after Sign and Timestamp (434:9276, 435:8356), Redact keeps them (437:13887, Q6.16). Edit Content
    // (GUI_overhaul/edit_tool/zadani.md, owner answer QE.4): the changes of the content of the pages by an
    // assistant are always confirmed by the user. Add Page Numbers (owner 2026-12-14): an assistant could write any text
    // of its format on every page, so the user always confirms it too.
    const QStringList security = { QStringLiteral("protect.password"), QStringLiteral("protect.permissions"), QStringLiteral("protect.certificate-encrypt"), QStringLiteral("protect.unlock") };
    const QStringList alwaysConfirmed = security + QStringList({ QStringLiteral("protect.sign"), QStringLiteral("protect.timestamp"), QStringLiteral("protect.sign-by-hand"),
                                                                 QStringLiteral("edit.content"), QStringLiteral("edit.page-numbers") });
    const QStringList secretsInApplication = security + QStringList({ QStringLiteral("protect.sign") });
    const QStringList withoutSuccessors = security + QStringList({ QStringLiteral("protect.sign"), QStringLiteral("protect.timestamp") });
    for (const pdf::PDFDocumentToolCatalogEntry& entry : pdf::PDFDocumentToolCatalog::getTools())
    {
        const QString id = entry.getId();
        QVERIFY2(entry.isFileOnlyResult() == fileOnly.contains(id), qPrintable(id));
        QVERIFY2(entry.isAlwaysConfirmedByMcp() == alwaysConfirmed.contains(id), qPrintable(id));
        QVERIFY2(entry.isSecretTypedInApplication() == secretsInApplication.contains(id), qPrintable(id));
        QVERIFY2(entry.isOfferingSuccessors() == !withoutSuccessors.contains(id), qPrintable(id));
        QVERIFY2(entry.isPageChange() == pageChanges.contains(id), qPrintable(id));
    }
    QVERIFY(!tool("protect.sign")->isSecurityChange());
    QVERIFY(tool("protect.redact")->getDefaultSuccessors().contains(QStringLiteral("protect.sanitize")));
}

void DocumentToolTest::catalogReviewTools()
{
    using Kind = pdf::PDFDocumentToolResultKind;
    using Kinds = std::vector<Kind>;
    using Permission = pdf::PDFSecurityHandler::Permission;
    using Permissions = std::vector<Permission>;
    const auto tool = [](const char* id) { return pdf::PDFDocumentToolCatalog::findTool(QString::fromLatin1(id)); };

    // Plan of step 7 of phase 2, 4.1, owner answer Q7.2 with R7-22 (6): the eight tools of Review & Inspect are
    // analyses - viewing the open document needs no permission of Table 22, nothing is preselected, no
    // signature is touched; no default successors (Q7.15); Compare keeps its own tab
    for (const char* id : { "review.compare", "review.measure", "review.output-preview", "review.ink-coverage", "review.soft-proof", "review.statistics",
                            "review.object-inspector", "review.report" })
    {
        QCOMPARE(tool(id)->getResultKind(), Kind::Analysis);
        QVERIFY2(tool(id)->getRequiredPermissions().empty(), id);
        QCOMPARE(tool(id)->getPreselectedResult(), pdf::PDFDocumentToolPreselectedResult::None);
        QCOMPARE(tool(id)->getSignatureImpact(), pdf::PDFDocumentToolSignatureImpact::None);
        QVERIFY2(tool(id)->getDefaultSuccessors().isEmpty(), id);
        QVERIFY2(!tool(id)->isNewDocumentOfInputs(), id);
        QVERIFY2(!tool(id)->isPageChange(), id);
        QCOMPARE(tool(id)->getLockedAccess(), pdf::PDFDocumentToolLockedAccess::Available);
    }
    QVERIFY(tool("review.compare")->hasOwnTab());

    // Measure adds its annotations (mode add, a change of the document, 4.8); Compare writes the report PDF
    // (output report, a new document of its inputs, 4.9) - the other kinds of their results
    QCOMPARE(tool("review.measure")->getPossibleResultKinds(), Kinds({ Kind::Analysis, Kind::ChangeDocument }));
    QCOMPARE(tool("review.compare")->getPossibleResultKinds(), Kinds({ Kind::Analysis, Kind::NewDocument }));
    QCOMPARE(tool("review.report")->getPossibleResultKinds(), Kinds({ Kind::Analysis }));

    // The core tools of 7a and 7b: ids of the catalog, valid parameters (a registry accepts them)
    const std::vector<std::shared_ptr<const pdf::PDFDocumentTool>> tools = { std::make_shared<pdf::PDFDocumentToolStatistics>(), std::make_shared<pdf::PDFDocumentToolObjectInspector>(),
                                                                            std::make_shared<pdf::PDFDocumentToolReport>(), std::make_shared<pdf::PDFDocumentToolInkCoverage>(),
                                                                            std::make_shared<pdf::PDFDocumentToolOutputPreview>(), std::make_shared<pdf::PDFDocumentToolSoftProof>() };
    for (const std::shared_ptr<const pdf::PDFDocumentTool>& reviewTool : tools)
    {
        QVERIFY2(reviewTool->getInfo(), qPrintable(reviewTool->getId()));
        QString error;
        QVERIFY2(pdf::PDFDocumentToolParameters::isValid(reviewTool->getParameters(), &error), qPrintable(reviewTool->getId() + QStringLiteral(": ") + error));
        QCOMPARE(reviewTool->getInfo()->getCategory(), pdf::PDFDocumentToolCategory::Review);
    }

    // Counts, coverage and gamut are no content: no permission with any parameters
    const QVariantMap none;
    for (const size_t index : { size_t(0), size_t(3), size_t(4), size_t(5) })
    {
        QVERIFY2(tools[index]->getRequiredPermissions(none).empty(), qPrintable(tools[index]->getId()));
    }

    // The content of a stream is an extraction (Q7.2, R7-22 (6)): bit 5; the objects themselves are read
    const pdf::PDFDocumentToolObjectInspector inspector;
    QCOMPARE(inspector.getRequiredPermissions(QVariantMap({ { QStringLiteral("decodeStream"), true } })), Permissions({ Permission::CopyContent }));
    QVERIFY(inspector.getRequiredPermissions(QVariantMap({ { QStringLiteral("decodeStream"), false } })).empty());

    // The report: the JavaScript and the XMP are content, the streams of the XML too; the other sections not
    const pdf::PDFDocumentToolReport report;
    QCOMPARE(report.getRequiredPermissions(QVariantMap({ { QStringLiteral("kind"), QStringLiteral("report") }, { QStringLiteral("javascript"), true } })), Permissions({ Permission::CopyContent }));
    QCOMPARE(report.getRequiredPermissions(QVariantMap({ { QStringLiteral("kind"), QStringLiteral("report") }, { QStringLiteral("metadata"), true } })), Permissions({ Permission::CopyContent }));
    QVERIFY(report.getRequiredPermissions(QVariantMap({ { QStringLiteral("kind"), QStringLiteral("report") }, { QStringLiteral("basicInformation"), true }, { QStringLiteral("fonts"), true },
                                                        { QStringLiteral("pageBoxes"), true } })).empty());
    QCOMPARE(report.getRequiredPermissions(QVariantMap({ { QStringLiteral("kind"), QStringLiteral("structure-xml") }, { QStringLiteral("exportStreams"), true } })), Permissions({ Permission::CopyContent }));
    QVERIFY(report.getRequiredPermissions(QVariantMap({ { QStringLiteral("kind"), QStringLiteral("structure-xml") }, { QStringLiteral("exportStreams"), false }, { QStringLiteral("javascript"), true } })).empty());

    // The default sections of 484:15472: 6 of 9 (no hashes, inks, fonts)
    QVariantMap defaults;
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(report.getParameters(), QVariantMap(), &defaults).empty());
    QCOMPARE(pdf::PDFDocumentToolReport::getSections(defaults).size(), size_t(6));
}

void DocumentToolTest::catalogReviewCompareMeasure()
{
    // Step 7c of phase 2 (plan 4.8, 4.9, owner answer Q7.2 with R7-22 (6), Table 22): the kinds, the outputs and
    // the permissions of Compare and Measure by their parameters
    using Kind = pdf::PDFDocumentToolResultKind;
    using Permission = pdf::PDFSecurityHandler::Permission;
    using Permissions = std::vector<Permission>;
    using Preselected = pdf::PDFDocumentToolPreselectedResult;
    using Signature = pdf::PDFDocumentToolSignatureImpact;
    using mergetest::MergeTestPdf;

    // Compare takes exactly the original and the revised document; its report is a file of its own
    const pdf::PDFDocumentToolCatalogEntry* compareEntry = pdf::PDFDocumentToolCatalog::findTool(QStringLiteral("review.compare"));
    QCOMPARE(compareEntry->getInputCountRange(), (pdf::PDFDocumentToolInputCountRange{ 2, 2 }));
    QVERIFY(compareEntry->isFileOnlyResult());

    const pdf::PDFDocumentToolCompare compare;
    const pdf::PDFDocumentToolMeasure measure;
    for (const pdf::PDFDocumentTool* reviewTool : { static_cast<const pdf::PDFDocumentTool*>(&compare), static_cast<const pdf::PDFDocumentTool*>(&measure) })
    {
        QVERIFY2(reviewTool->getInfo(), qPrintable(reviewTool->getId()));
        QString error;
        QVERIFY2(pdf::PDFDocumentToolParameters::isValid(reviewTool->getParameters(), &error), qPrintable(reviewTool->getId() + QStringLiteral(": ") + error));
        QCOMPARE(reviewTool->getInfo()->getCategory(), pdf::PDFDocumentToolCategory::Review);
    }
    QCOMPARE(compare.getInputCountRange(), (pdf::PDFDocumentToolInputCountRange{ 2, 2 }));

    // The defaults: the summary of every difference side by side; Measure lists
    QVariantMap compareDefaults;
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(compare.getParameters(), QVariantMap(), &compareDefaults).empty());
    QCOMPARE(compareDefaults.value(QStringLiteral("output")).toString(), QStringLiteral("summary"));
    QCOMPARE(compareDefaults.value(QStringLiteral("view")).toString(), QStringLiteral("side-by-side"));
    for (const char* filter : { "includeText", "includeVectorGraphics", "includeImages", "includeShading", "includePageMovement" })
    {
        QVERIFY2(compareDefaults.value(QString::fromLatin1(filter)).toBool(), filter);
    }
    QVariantMap measureDefaults;
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(measure.getParameters(), QVariantMap(), &measureDefaults).empty());
    QCOMPARE(measureDefaults.value(QStringLiteral("mode")).toString(), QStringLiteral("list"));

    // Compare: viewing the differences is reading (summary); the XML holds the texts of the documents - an
    // extraction, bit 5; the report PDF is a new document of the inputs (the rule of Merge), a file
    const QVariantMap summary = compareDefaults;
    QVariantMap xml = compareDefaults;
    xml.insert(QStringLiteral("output"), QStringLiteral("xml"));
    QVariantMap report = compareDefaults;
    report.insert(QStringLiteral("output"), QStringLiteral("report"));
    QCOMPARE(compare.getResultKind(summary), Kind::Analysis);
    QCOMPARE(compare.getResultKind(xml), Kind::Analysis);
    QCOMPARE(compare.getResultKind(report), Kind::NewDocument);
    QVERIFY(compare.getRequiredPermissions(summary).empty());
    QCOMPARE(compare.getRequiredPermissions(xml), Permissions({ Permission::CopyContent }));
    QVERIFY(compare.getRequiredPermissions(report).empty());
    QVERIFY(!compare.isNewDocumentOfInputs(summary));
    QVERIFY(!compare.isNewDocumentOfInputs(xml));
    QVERIFY(compare.isNewDocumentOfInputs(report));
    QCOMPARE(compare.getPreselectedResult(summary), Preselected::None);
    QCOMPARE(compare.getPreselectedResult(report), Preselected::File);
    QCOMPARE(compare.getSignatureImpact(report), Signature::None);
    QVERIFY(!compare.isPageChange(report));

    // Measure: listing and the CSV are reading; adding the annotations changes the document - bit 6, Keep, an
    // incremental update of a signed file
    QVariantMap csv = measureDefaults;
    csv.insert(QStringLiteral("mode"), QStringLiteral("csv"));
    QVariantMap add = measureDefaults;
    add.insert(QStringLiteral("mode"), QStringLiteral("add"));
    QCOMPARE(measure.getResultKind(measureDefaults), Kind::Analysis);
    QCOMPARE(measure.getResultKind(csv), Kind::Analysis);
    QCOMPARE(measure.getResultKind(add), Kind::ChangeDocument);
    QVERIFY(measure.getRequiredPermissions(measureDefaults).empty());
    QVERIFY(measure.getRequiredPermissions(csv).empty());
    QCOMPARE(measure.getRequiredPermissions(add), Permissions({ Permission::ModifyInteractiveItems }));
    QCOMPARE(measure.getPreselectedResult(measureDefaults), Preselected::None);
    QCOMPARE(measure.getPreselectedResult(add), Preselected::Keep);
    QCOMPARE(measure.getSignatureImpact(add), Signature::IncrementalSave);
    QVERIFY(!measure.isNewDocumentOfInputs(add));

    // The rule of Merge for the report (B161, B210): a revised document, which restricts printing, needs its owner
    // password - the verified one is accepted; viewing the differences of the same documents is allowed
    const pdf::PDFDocument plain = MergeTestPdf::createPages("", 2).read();
    const uint32_t noPrint = uint32_t(Permission::Assemble) | uint32_t(Permission::CopyContent) | uint32_t(Permission::Modify) |
                             uint32_t(Permission::ModifyInteractiveItems) | uint32_t(Permission::ModifyFormFields);
    const pdf::PDFDocument restricted = MergeTestPdf::readBytes(MergeTestPdf::encrypt(plain, QString(), QStringLiteral("owner"), noPrint));
    QCOMPARE(pdf::PDFDocumentMerger::getPermission(&restricted), pdf::PDFDocumentMerger::Permission::OwnerPasswordRequired);

    pdf::PDFDocumentToolContext context;
    context.documents.push_back(pdf::PDFDocumentToolInputDocument::create(pdf::PDFDocumentPointer(new pdf::PDFDocument(plain)), QByteArray(), QStringLiteral("C:/Documents/Original.pdf"), true));
    context.documents.push_back(pdf::PDFDocumentToolInputDocument::create(pdf::PDFDocumentPointer(new pdf::PDFDocument(restricted)), QByteArray(), QStringLiteral("C:/Documents/Revised.pdf"), true));
    QVERIFY(compare.validate(context, summary).empty());
    std::vector<pdf::PDFDocumentToolParameterError> errors = compare.validate(context, report);
    QCOMPARE(errors.size(), size_t(1));
    QCOMPARE(errors.front().message, pdf::PDFDocumentMerger::getPermissionText(pdf::PDFDocumentMerger::Permission::OwnerPasswordRequired, QStringLiteral("Revised.pdf")));
    context.documents.back().isOwnerPasswordVerified = true;
    QVERIFY(compare.validate(context, report).empty());

    // Not two documents: refused
    context.documents.pop_back();
    QVERIFY(!compare.validate(context, summary).empty());
}

void DocumentToolTest::parameterSensitiveValue()
{
    // R6-19 of step 6 of phase 2: a sensitive value (the search term of Redact - exactly what is removed)
    // is never remembered, whatever its stored flag; unlike a Secret it goes through MCP and its results
    using Definition = pdf::PDFDocumentToolParameterDefinition;
    Definition search = Definition::createString(pdftest::TestDocumentTool::tr, QStringLiteral("search"), QT_TR_NOOP("Search"), nullptr, QString());
    QVERIFY(search.isStored());
    QVERIFY(!search.isSensitive());
    search.setSensitive(true);
    QVERIFY(search.isSensitive());
    QVERIFY(!search.isStored());
    search.setStored(true);
    QVERIFY(!search.isStored());
    QVERIFY(!search.isMcpExcluded());

    const pdf::PDFDocumentToolParameterDefinitions definitions = { search };
    const QJsonObject schema = pdf::PDFDocumentToolParameters::toJsonSchema(definitions);
    QVERIFY(schema.value(QStringLiteral("properties")).toObject().contains(QStringLiteral("search")));
    const QJsonObject json = pdf::PDFDocumentToolParameters::toJson(definitions, { { QStringLiteral("search"), QStringLiteral("Confidential") } });
    QCOMPARE(json.value(QStringLiteral("search")).toString(), QStringLiteral("Confidential"));

    // The fixed parameters of step 6 (plan 10.3, R6-19): the search, the areas, the elements and the drawings
    const pdf::PDFDocumentToolRedact redact;
    const pdf::PDFDocumentToolSignByHand signByHand;
    const pdf::PDFDocumentToolSignature sign(pdf::PDFDocumentToolSignature::Mode::Sign);
    for (const auto& [definitionsOfTool, name] : { std::pair(redact.getParameters(), QStringLiteral("search")), std::pair(redact.getParameters(), QStringLiteral("areas")),
                                                   std::pair(signByHand.getParameters(), QStringLiteral("elements")), std::pair(signByHand.getParameters(), QStringLiteral("drawing")),
                                                   std::pair(sign.getParameters(), QStringLiteral("drawing")) })
    {
        const Definition* definition = pdf::PDFDocumentToolParameters::find(definitionsOfTool, name);
        QVERIFY2(definition && definition->isSensitive() && !definition->isStored(), qPrintable(name));
    }
    QVERIFY(!pdf::PDFDocumentToolParameters::find(redact.getParameters(), QStringLiteral("fillColor"))->isSensitive());
}

void DocumentToolTest::catalogStartTexts()
{
    // At a glance and the note of the start page: a text of the tool (276:1737) or a text
    // true for every tool of the kind - several files of Split or Extract Images are "Files"
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.compress")->getResultSummary(), QStringLiteral("A smaller PDF"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.rotate")->getResultSummary(), QStringLiteral("A changed PDF"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.merge")->getResultSummary(), QStringLiteral("A new PDF"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.split")->getResultSummary(), QStringLiteral("Files"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.extract-images")->getResultSummary(), QStringLiteral("Files"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"review.statistics")->getResultSummary(), QStringLiteral("A report"));

    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.compress")->getLockedNote(), QStringLiteral("a locked document cannot be compressed"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.rotate")->getLockedNote(), QStringLiteral("a locked document cannot be changed by this tool"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.extract-text")->getLockedNote(), QStringLiteral("a locked document can be used too"));
}

void DocumentToolTest::catalogHelpTopics()
{
    // The files of the topics of the tools of the first batch (plan chapter 5)
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.compress")->getHelpTopic(), QStringLiteral("tool-optimize-compress"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.rotate")->getHelpTopic(), QStringLiteral("tool-pages-rotate"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.remove")->getHelpTopic(), QStringLiteral("tool-pages-remove"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.structure")->getHelpTopic(), QStringLiteral("tool-optimize-structure"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"protect.remove-links")->getHelpTopic(), QStringLiteral("tool-protect-remove-links"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"protect.sanitize")->getHelpTopic(), QStringLiteral("tool-protect-sanitize"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.extract-text")->getHelpTopic(), QStringLiteral("tool-convert-extract-text"));

    // The files of the topics of step 4 of phase 2 (plan chapter 7, help.qrc)
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.images")->getHelpTopic(), QStringLiteral("tool-optimize-images"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.grayscale")->getHelpTopic(), QStringLiteral("tool-optimize-grayscale"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.bitonal")->getHelpTopic(), QStringLiteral("tool-optimize-bitonal"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.pdf-to-images")->getHelpTopic(), QStringLiteral("tool-convert-pdf-to-images"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.extract-images")->getHelpTopic(), QStringLiteral("tool-convert-extract-images"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.audiobook")->getHelpTopic(), QStringLiteral("tool-convert-audiobook"));
}

void DocumentToolTest::contextFromSnapshot()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    const pdf::PDFDocumentPointer document(new pdf::PDFDocument(builder.build()));

    pdf::PDFDocumentToolInputDocument input = pdf::PDFDocumentToolInputDocument::create(document, QByteArray("bytes"), QStringLiteral("C:/Folder/Sub folder/Report.final.pdf"), true);
    QCOMPARE(input.document, document);
    QCOMPARE(input.originalData, QByteArray("bytes"));
    QCOMPARE(input.fileName, QStringLiteral("Report.final.pdf"));
    QVERIFY(input.isModified);

    const pdf::PDFDocumentToolContext context = pdf::PDFDocumentToolContext::create(input);
    QCOMPARE(context.documents.size(), size_t(1));
    QCOMPARE(context.getDocument(), document.data());
    QVERIFY(context.selectedPages.empty());
    QCOMPARE(context.currentPage, pdf::PDFInteger(-1));
    QVERIFY(context.cms.isNull());
    QVERIFY(!context.certificateStore);

    // A copy without a file (Edit a Copy, an attachment from the memory)
    QVERIFY(pdf::PDFDocumentToolInputDocument::create(document, QByteArray(), QString(), false).fileName.isEmpty());
}

void DocumentToolTest::progressPhases()
{
    // One bar over the phases of a run (pdfprogress.h): the weights 1, 1, 2, 0 are 25 %,
    // 25 %, 50 % and 0 % of it; a phase begins at the start of its part, a phase, which
    // did not run, is passed, the end of the run fills the bar
    pdf::PDFProgressCounter counter;
    QCOMPARE(counter.snapshot().percentage, 0);
    QCOMPARE(counter.snapshot().phase, -1);

    pdf::PDFProgressPhases phases(&counter);
    const int first = phases.addPhase(1, QStringLiteral("First"), false);
    const int skipped = phases.addPhase(1, QStringLiteral("Skipped"), false);
    const int counted = phases.addPhase(2, QStringLiteral("Counted"), true);
    const int last = phases.addPhase(0, QStringLiteral("Last"), false);
    QCOMPARE(skipped, 1);

    QVERIFY(phases.getPhase(-1) == nullptr);
    QVERIFY(phases.getPhase(4) == nullptr);

    // The first part: 2 steps of 25 %
    pdf::PDFProgressSink* firstProgress = phases.getPhase(first);
    QVERIFY(firstProgress);
    QCOMPARE(counter.snapshot().phase, -1);
    firstProgress->start(2, pdf::ProgressStartupInfo());
    pdf::PDFProgressCounter::Snapshot snapshot = counter.snapshot();
    QCOMPARE(snapshot.phase, first);
    QCOMPARE(snapshot.text, QStringLiteral("First"));
    QVERIFY(!snapshot.showCount);
    QCOMPARE(snapshot.count, size_t(2));
    QCOMPARE(snapshot.done, size_t(0));
    QCOMPARE(snapshot.percentage, 0);
    firstProgress->step();
    QCOMPARE(counter.snapshot().percentage, 12);
    QCOMPARE(counter.snapshot().done, size_t(1));
    firstProgress->step();
    QCOMPARE(counter.snapshot().percentage, 25);
    firstProgress->finish();
    QCOMPARE(counter.snapshot().percentage, 25);

    // The phase, which did not run, is passed: the third phase starts at 50 %, with its count
    pdf::PDFProgressSink* countedProgress = phases.getPhase(counted);
    countedProgress->start(4, pdf::ProgressStartupInfo());
    snapshot = counter.snapshot();
    QCOMPARE(snapshot.phase, counted);
    QCOMPARE(snapshot.text, QStringLiteral("Counted"));
    QVERIFY(snapshot.showCount);
    QCOMPARE(snapshot.done, size_t(0));
    QCOMPARE(snapshot.count, size_t(4));
    QCOMPARE(snapshot.percentage, 50);
    countedProgress->step();
    QCOMPARE(counter.snapshot().percentage, 62);
    QCOMPARE(counter.snapshot().done, size_t(1));

    // A phase without its own steps (no count), and without a weight: the bar is at its end
    phases.beginPhase(last);
    snapshot = counter.snapshot();
    QCOMPARE(snapshot.phase, last);
    QCOMPARE(snapshot.text, QStringLiteral("Last"));
    QCOMPARE(snapshot.count, size_t(0));
    QCOMPARE(snapshot.percentage, 100);

    // The bar never goes back: a late step of an earlier part does not move it
    countedProgress->step();
    QCOMPARE(counter.snapshot().percentage, 100);
    phases.finish();
    QCOMPARE(counter.snapshot().percentage, 100);

    // Filled at the finish
    pdf::PDFProgressCounter shortCounter;
    pdf::PDFProgressPhases shortPhases(&shortCounter);
    shortPhases.addPhase(1, QStringLiteral("Only"), false);
    shortPhases.start();
    QCOMPARE(shortCounter.snapshot().percentage, 0);
    shortPhases.finish();
    QCOMPARE(shortCounter.snapshot().percentage, 100);

    // No target: nothing to report, a run works with the null progress
    pdf::PDFProgressPhases noTarget(nullptr);
    const int noTargetPhase = noTarget.addPhase(1, QStringLiteral("Phase"), true);
    noTarget.start();
    QVERIFY(noTarget.getPhase(noTargetPhase) == nullptr);
    noTarget.beginPhase(noTargetPhase);
    noTarget.finish();

    // Phases without a weight do not divide by zero
    pdf::PDFProgressCounter zeroCounter;
    pdf::PDFProgressPhases zeroPhases(&zeroCounter);
    const int zeroPhase = zeroPhases.addPhase(0, QStringLiteral("Zero"), false);
    zeroPhases.getPhase(zeroPhase)->start(2, pdf::ProgressStartupInfo());
    zeroPhases.getPhase(zeroPhase)->step();
    QCOMPARE(zeroCounter.snapshot().percentage, 0);
    QCOMPARE(zeroCounter.snapshot().text, QStringLiteral("Zero"));
    zeroPhases.finish();
    QCOMPARE(zeroCounter.snapshot().percentage, 100);
}

void DocumentToolTest::progressCounter()
{
    // Without phases the whole bar is one part (the reader of the document loader); a
    // part started again does not move the bar back, its count is new
    pdf::PDFProgressCounter counter;
    counter.step();
    QCOMPARE(counter.snapshot().percentage, 0);
    counter.start(4, pdf::ProgressStartupInfo());
    counter.step();
    pdf::PDFProgressCounter::Snapshot snapshot = counter.snapshot();
    QCOMPARE(snapshot.phase, -1);
    QVERIFY(snapshot.text.isEmpty());
    QCOMPARE(snapshot.done, size_t(1));
    QCOMPARE(snapshot.count, size_t(4));
    QCOMPARE(snapshot.percentage, 25);
    counter.step();
    counter.step();
    counter.step();
    QCOMPARE(counter.snapshot().percentage, 100);

    counter.start(10, pdf::ProgressStartupInfo());
    counter.step();
    snapshot = counter.snapshot();
    QCOMPARE(snapshot.done, size_t(1));
    QCOMPARE(snapshot.count, size_t(10));
    QCOMPARE(snapshot.percentage, 100);

    // More steps than the count: the done steps of a snapshot stay within the count
    pdf::PDFProgressCounter over;
    over.start(1, pdf::ProgressStartupInfo());
    over.step();
    over.step();
    QCOMPARE(over.snapshot().done, size_t(1));
    QCOMPARE(over.snapshot().percentage, 100);

    // finish fills the part without steps
    pdf::PDFProgressCounter finished;
    finished.start(3, pdf::ProgressStartupInfo());
    finished.finish();
    QCOMPARE(finished.snapshot().percentage, 100);

    // The table of the phases is checked: a phase out of the table begins nothing
    pdf::PDFProgressCounter table;
    table.setPhases({ { 1, QStringLiteral("A"), false }, { 3, QStringLiteral("B"), true } });
    table.beginPhase(2);
    table.beginPhase(-1);
    QCOMPARE(table.snapshot().phase, -1);
    QCOMPARE(table.snapshot().percentage, 0);
    table.beginPhase(1);
    QCOMPARE(table.snapshot().phase, 1);
    QCOMPARE(table.snapshot().text, QStringLiteral("B"));
    QCOMPARE(table.snapshot().percentage, 25);
    table.finish();
    QCOMPARE(table.snapshot().percentage, 100);

    // The old progress of the old applications is a progress of the run too (it ignores
    // the phases): its signals still tell the start, the percentage and the end
    pdf::PDFProgress progress(nullptr);
    QSignalSpy started(&progress, &pdf::PDFProgress::progressStarted);
    QSignalSpy steps(&progress, &pdf::PDFProgress::progressStep);
    QSignalSpy ended(&progress, &pdf::PDFProgress::progressFinished);
    pdf::PDFProgressPhases oldPhases(&progress);
    const int oldPhase = oldPhases.addPhase(1, QStringLiteral("Old"), true);
    pdf::PDFProgressSink* oldSink = oldPhases.getPhase(oldPhase);
    oldSink->start(2, pdf::ProgressStartupInfo());
    oldSink->step();
    oldSink->step();
    oldSink->finish();
    oldPhases.finish();
    QCOMPARE(started.count(), 1);
    QCOMPARE(steps.count(), 2);
    QCOMPARE(steps.last().first().toInt(), 100);
    QCOMPARE(ended.count(), 1);
}

void DocumentToolTest::progressFromThreads()
{
    // The counter stepped by the threads of a parallel loop (the images of Compress, the pages
    // of Extract Text) while the GUI polls it in its own thread: the steps of a phase are
    // counted exactly, the percentage seen by the reader never goes back, the phases switched
    // by the thread of the run come in their order, and the run ends at 100 %. A step of a
    // plain counter (not atomic) loses steps and is a data race of TSan.
    constexpr size_t FIRST_STEPS = 20000;
    constexpr size_t SECOND_STEPS = 30000;

    pdf::PDFProgressCounter counter;
    pdf::PDFProgressPhases phases(&counter);
    const int firstPhase = phases.addPhase(1, QStringLiteral("First"), true);
    const int secondPhase = phases.addPhase(2, QStringLiteral("Second"), true);
    const int lastPhase = phases.addPhase(1, QStringLiteral("Last"), false);
    phases.start();

    // The reader: snapshots as fast as it can until the run ends
    std::atomic<bool> isRunning = true;
    std::atomic<int> snapshotCount = 0;
    std::atomic<int> backSteps = 0;
    std::atomic<int> backPhases = 0;
    std::thread reader([&]()
    {
        int lastPercentage = 0;
        int lastPhaseIndex = -1;
        while (isRunning.load())
        {
            const pdf::PDFProgressCounter::Snapshot snapshot = counter.snapshot();
            backSteps += snapshot.percentage < lastPercentage ? 1 : 0;
            backPhases += snapshot.phase < lastPhaseIndex ? 1 : 0;
            lastPercentage = snapshot.percentage;
            lastPhaseIndex = snapshot.phase;
            ++snapshotCount;
        }
    });

    std::vector<int> items(FIRST_STEPS);
    pdf::PDFProgressSink* first = phases.getPhase(firstPhase);
    first->start(FIRST_STEPS, pdf::ProgressStartupInfo());
    pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, items.begin(), items.end(), [first](int&) { first->step(); });
    first->finish();
    const pdf::PDFProgressCounter::Snapshot afterFirst = counter.snapshot();

    items.resize(SECOND_STEPS);
    pdf::PDFProgressSink* second = phases.getPhase(secondPhase);
    second->start(SECOND_STEPS, pdf::ProgressStartupInfo());
    pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, items.begin(), items.end(), [second](int&) { second->step(); });
    const pdf::PDFProgressCounter::Snapshot afterSecond = counter.snapshot();
    phases.beginPhase(lastPhase);
    phases.finish();

    isRunning = false;
    reader.join();

    // Exactly the steps of each phase; the first one ends at 25 %, the second one at 75 %
    QCOMPARE(afterFirst.phase, firstPhase);
    QCOMPARE(afterFirst.done, FIRST_STEPS);
    QCOMPARE(afterFirst.count, FIRST_STEPS);
    QCOMPARE(afterFirst.percentage, 25);
    QCOMPARE(afterSecond.phase, secondPhase);
    QCOMPARE(afterSecond.done, SECOND_STEPS);
    QCOMPARE(afterSecond.percentage, 75);
    QCOMPARE(counter.snapshot().percentage, 100);
    QCOMPARE(counter.snapshot().phase, lastPhase);

    QVERIFY(snapshotCount.load() > 0);
    QCOMPARE(backSteps.load(), 0);
    QCOMPARE(backPhases.load(), 0);
}

void DocumentToolTest::parameterStored()
{
    // A value of one document is not kept, also when the type is kept otherwise; a Secret never
    pdf::PDFDocumentToolParameterDefinition pages = pdf::PDFDocumentToolParameterDefinition::createPageSelection(pdftest::TestDocumentTool::tr, QStringLiteral("pages"), QT_TR_NOOP("Pages"), nullptr);
    QVERIFY(pages.isStored());
    pages.setStored(false);
    QVERIFY(!pages.isStored());
    pages.setStored(true);
    QVERIFY(pages.isStored());

    pdf::PDFDocumentToolParameterDefinition secret = pdf::PDFDocumentToolParameterDefinition::createSecret(pdftest::TestDocumentTool::tr, QStringLiteral("password"), QT_TR_NOOP("Password"), nullptr);
    secret.setStored(true);
    QVERIFY(!secret.isStored());
}

void DocumentToolTest::parameterMcpExcluded()
{
    using Definition = pdf::PDFDocumentToolParameterDefinition;

    // Plan of step 5 of phase 2, 6.3, S5.2 (owner answer Q5.6): a password never goes through MCP -
    // neither in the schema of an action (the strict schema refuses it as an additional property)
    // nor in a JSON of the values; a Secret is always excluded, another value by setMcpExcluded
    Definition secret = Definition::createSecret(pdftest::TestDocumentTool::tr, QStringLiteral("openPassword"), QT_TR_NOOP("Open password"), nullptr);
    QVERIFY(secret.isMcpExcluded());
    secret.setMcpExcluded(false);
    QVERIFY(secret.isMcpExcluded());

    Definition certificate = Definition::createString(pdftest::TestDocumentTool::tr, QStringLiteral("certificate"), QT_TR_NOOP("Certificate"), nullptr, QString(), 64);
    QVERIFY(!certificate.isMcpExcluded());
    certificate.setMcpExcluded(true);
    QVERIFY(certificate.isMcpExcluded());

    const Definition algorithm = Definition::createEnum(pdftest::TestDocumentTool::tr, QStringLiteral("algorithm"), QT_TR_NOOP("Algorithm"), nullptr,
                                                        { { QStringLiteral("aes-256"), QT_TR_NOOP("AES 256-bit") } }, QStringLiteral("aes-256"));
    QVERIFY(!algorithm.isMcpExcluded());

    const pdf::PDFDocumentToolParameterDefinitions definitions = { algorithm, secret, certificate };
    QVERIFY(pdf::PDFDocumentToolParameters::isValid(definitions));

    // The schema has only the algorithm; "required" never names an excluded parameter
    const QJsonObject schema = pdf::PDFDocumentToolParameters::toJsonSchema(definitions);
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QCOMPARE(properties.keys(), QStringList({ QStringLiteral("algorithm") }));
    QVERIFY(!schema.contains(QStringLiteral("required")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(true), false);

    // The JSON of the values (results, activity) has neither the password nor the certificate
    QVariantMap values;
    values.insert(QStringLiteral("algorithm"), QStringLiteral("aes-256"));
    values.insert(QStringLiteral("openPassword"), QStringLiteral("Canary-7f3a"));
    values.insert(QStringLiteral("certificate"), QStringLiteral("ab12"));
    const QJsonObject json = pdf::PDFDocumentToolParameters::toJson(definitions, values);
    QCOMPARE(json.keys(), QStringList({ QStringLiteral("algorithm") }));
    QVERIFY(!QJsonDocument(json).toJson().contains("Canary-7f3a"));

    // The values still go to the run (a panel or the confirmation of PDF4QT gives them)
    QVariantMap normalizedValues;
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(definitions, values, &normalizedValues).empty());
    QCOMPARE(normalizedValues.value(QStringLiteral("openPassword")).toString(), QStringLiteral("Canary-7f3a"));
    QCOMPARE(normalizedValues.value(QStringLiteral("certificate")).toString(), QStringLiteral("ab12"));
}

void DocumentToolTest::resultOutputFiles()
{
    pdf::PDFDocumentToolResult result;
    QVERIFY(!result.toJson().contains(QStringLiteral("outputs")));

    result.outputs.push_back({ QStringLiteral("report.txt"), QByteArray("the text of the document"), QStringLiteral("text/plain") });
    const QJsonObject json = result.toJson();
    const QJsonArray outputs = json.value(QStringLiteral("outputs")).toArray();
    QCOMPARE(outputs.size(), 1);
    const QJsonObject output = outputs.first().toObject();
    QCOMPARE(output.value(QStringLiteral("suggestedFileName")).toString(), QStringLiteral("report.txt"));
    QCOMPARE(output.value(QStringLiteral("mimeType")).toString(), QStringLiteral("text/plain"));
    QCOMPARE(output.value(QStringLiteral("size")).toInteger(), qint64(24));

    // The content is never in the structured data of a result
    QVERIFY(!QJsonDocument(json).toJson().contains("the text of the document"));
}

void DocumentToolTest::finalPreview()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    const pdf::PDFDocumentPointer document(new pdf::PDFDocument(builder.build()));

    class PreviewTool : public pdf::PDFDocumentTool
    {
    public:
        explicit PreviewTool(bool isFinal, pdf::PDFDocumentPointer document, int inputIndex = 0) : m_isFinal(isFinal), m_document(std::move(document)), m_inputIndex(inputIndex) { }

        QString getId() const override { return QStringLiteral("review.statistics"); }
        pdf::PDFDocumentToolParameterDefinitions getParameters() const override { return { }; }
        bool hasPreview() const override { return true; }
        bool isPreviewFinal() const override { return m_isFinal; }

        pdf::PDFDocumentToolResult execute(const pdf::PDFDocumentToolContext&, const QVariantMap&, const pdf::PDFOperationControl*, pdf::PDFProgressSink*) const override
        {
            return createResult();
        }

        pdf::PDFDocumentToolResult computePreview(const pdf::PDFDocumentToolContext&, const QVariantMap&, const pdf::PDFOperationControl*, pdf::PDFProgressSink* progress) const override
        {
            if (progress)
            {
                progress->start(1, pdf::ProgressStartupInfo());
                progress->step();
                progress->finish();
            }
            return createResult();
        }

    private:
        pdf::PDFDocumentToolResult createResult() const
        {
            pdf::PDFDocumentToolResult result;
            pdf::PDFDocumentToolOutputDocument output;
            output.document = m_document;
            output.inputIndex = m_inputIndex;
            result.documents.push_back(output);
            result.outputs.push_back({ QStringLiteral("a.txt"), QByteArray("a"), QStringLiteral("text/plain") });
            result.writtenFiles << QStringLiteral("a.txt");
            return result;
        }

        bool m_isFinal;
        pdf::PDFDocumentPointer m_document;
        int m_inputIndex;
    };

    const pdf::PDFDocumentToolContext context = pdf::PDFDocumentToolContext::create(pdf::PDFDocumentToolInputDocument::create(document, QByteArray(), QString(), false));

    // A final preview is the result, with its progress
    pdf::PDFProgress progress(nullptr);
    QSignalSpy steps(&progress, &pdf::PDFProgress::progressStep);
    const pdf::PDFDocumentToolResult final = PreviewTool(true, document).runPreview(context, QVariantMap(), nullptr, &progress);
    QCOMPARE(final.status, pdf::PDFDocumentToolResultStatus::Success);
    QCOMPARE(final.documents.size(), size_t(1));
    QCOMPARE(final.outputs.size(), size_t(1));
    QCOMPARE(steps.count(), 1);

    // An inconsistent final preview is refused as a run is
    QCOMPARE(PreviewTool(true, document, 5).runPreview(context, QVariantMap(), nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(PreviewTool(true, pdf::PDFDocumentPointer()).runPreview(context, QVariantMap(), nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);

    // Any other preview has facts only
    const pdf::PDFDocumentToolResult facts = PreviewTool(false, document).runPreview(context, QVariantMap(), nullptr);
    QCOMPARE(facts.status, pdf::PDFDocumentToolResultStatus::Success);
    QVERIFY(facts.documents.empty());
    QVERIFY(facts.outputs.empty());
    QVERIFY(facts.writtenFiles.isEmpty());
}

void DocumentToolTest::catalogExtendedData()
{
    using Helper = DocumentToolTestHelper;
    using Input = pdf::PDFDocumentToolInputKind;
    using Result = pdf::PDFDocumentToolResultKind;
    using Dependency = pdf::PDFDocumentToolExternalDependency;

    // Every tool has its row, in the order of the catalog
    const std::vector<pdf::PDFDocumentToolCatalogEntry>& tools = pdf::PDFDocumentToolCatalog::getTools();
    const std::vector<pdf::PDFDocumentToolExtendedData>& data = pdf::PDFDocumentToolCatalog::getExtendedData();
    QCOMPARE(data.size(), tools.size());
    for (size_t i = 0; i < tools.size(); ++i)
    {
        QCOMPARE(data[i].getId(), tools[i].getId());
    }

    // Default successors = Then continue with of the *-done frames of Figma (step6_figma_map.md 5), in their order
    const std::map<QString, QStringList> successors =
    {
        { Helper::id("pages.merge"), Helper::ids({ "edit.page-numbers", "optimize.compress", "protect.password" }) },
        { Helper::id("pages.extract"), Helper::ids({ "optimize.compress", "protect.password" }) },
        { Helper::id("pages.interleave"), Helper::ids({ "convert.ocr", "optimize.compress" }) },
        { Helper::id("pages.manage"), Helper::ids({ "edit.page-numbers", "optimize.compress", "protect.password" }) },
        { Helper::id("pages.insert"), Helper::ids({ "edit.page-numbers", "optimize.compress" }) },
        { Helper::id("pages.add-image"), Helper::ids({ "convert.ocr", "optimize.compress" }) },
        // The rows of the first batch: the proposal approved by the owner on 2026-11-04
        { Helper::id("pages.remove"), Helper::ids({ "optimize.compress", "edit.page-numbers", "protect.password" }) },
        { Helper::id("pages.rotate"), Helper::ids({ "convert.ocr", "optimize.compress", "pages.remove" }) },
        { Helper::id("pages.crop"), Helper::ids({ "pages.resize", "optimize.compress" }) },
        { Helper::id("pages.resize"), Helper::ids({ "optimize.compress", "edit.page-numbers" }) },
        { Helper::id("pages.boxes"), Helper::ids({ "review.output-preview" }) },
        // OCR stage O8, frame convert-prepare-scans-done: "Then continue with" Recognize Text (OCR), Compress
        { Helper::id("pages.prepare-scans"), Helper::ids({ "convert.ocr", "optimize.compress" }) },
        { Helper::id("convert.images-to-pdf"), Helper::ids({ "optimize.images" }) },
        // Owner answer QS.11 of the plan of Scan to PDF (2026-12-24)
        { Helper::id("convert.scan"), Helper::ids({ "convert.ocr", "pages.prepare-scans", "optimize.compress" }) },
        { Helper::id("convert.ocr"), Helper::ids({ "optimize.compress", "convert.extract-text" }) },
        { Helper::id("edit.content"), Helper::ids({ "edit.page-numbers", "optimize.compress" }) },
        { Helper::id("edit.page-numbers"), Helper::ids({ "optimize.compress", "protect.password" }) },
        { Helper::id("protect.sign-by-hand"), Helper::ids({ "protect.password", "optimize.compress" }) },
        { Helper::id("protect.redact"), Helper::ids({ "protect.sanitize", "protect.password", "optimize.compress" }) },
        { Helper::id("protect.sanitize"), Helper::ids({ "protect.password", "optimize.compress", "protect.sign" }) },
        { Helper::id("protect.remove-links"), Helper::ids({ "protect.sanitize", "protect.password", "optimize.compress" }) },
        // Often used next of 276:1737 by the word of the owner (2026-11-03), the frame 296:2761 draws one of them
        { Helper::id("optimize.compress"), Helper::ids({ "protect.password", "protect.sign", "pages.merge" }) },
        { Helper::id("optimize.structure"), Helper::ids({ "optimize.images", "optimize.compress", "protect.password" }) },
        // Owner answer Q4.12 of step 4: the first one is the one of the frame (301:4019, 308:7341, 307:6564)
        { Helper::id("optimize.images"), Helper::ids({ "optimize.structure", "protect.password", "protect.sign" }) },
        { Helper::id("optimize.grayscale"), Helper::ids({ "optimize.compress", "protect.password", "pages.merge" }) },
        { Helper::id("optimize.bitonal"), Helper::ids({ "convert.ocr", "optimize.compress", "protect.password" }) },
    };

    // Commands of PdfTool (PdfTool/pdftool*.cpp), which a tool may name
    const QStringList pdfToolCommands = Helper::ids({ "attachments", "audio-book", "audio-book-voices", "bitonal", "cert-store", "cert-store-install",
                                                      "color-profiles", "decrypt", "diff", "encrypt", "fetch-images", "fetch-text", "info", "info-fonts",
                                                      "info-inks", "info-javascript", "info-metadata", "info-dests", "info-page-boxes", "info-struct-tree",
                                                      "ink-coverage", "ocr", "ocr-models", "optimize", "redact", "remove-external-links", "render",
                                                      "separate", "statistics", "unite", "verify-signatures", "xml" });

    for (const pdf::PDFDocumentToolCatalogEntry& tool : tools)
    {
        const QString toolId = tool.getId();
        auto it = successors.find(toolId);
        QCOMPARE(tool.getDefaultSuccessors(), it != successors.cend() ? it->second : QStringList());

        // The kinds agree with the access of a locked document (tools.md 4.7)
        switch (tool.getLockedAccess())
        {
            case pdf::PDFDocumentToolLockedAccess::NoDocument:
                QCOMPARE(tool.getInputKind(), Input::None);
                break;
            case pdf::PDFDocumentToolLockedAccess::Available:
            {
                // A tool, which never changes the open document, or whose change of the document
                // is one of its outputs besides new documents (Manage Pages: This document is
                // Disabled for a locked document, plan of step 3b of phase 2, 4.5)
                const std::vector<Result> kinds = tool.getPossibleResultKinds();
                const bool hasOtherOutput = std::find_if(kinds.cbegin(), kinds.cend(), [](Result kind) { return kind != Result::ChangeDocument; }) != kinds.cend();
                QVERIFY2(tool.getResultKind() != Result::ChangeDocument || hasOtherOutput, qPrintable(toolId));
                break;
            }
            case pdf::PDFDocumentToolLockedAccess::Unavailable:
                QVERIFY2(tool.getResultKind() == Result::ChangeDocument || tool.getResultKind() == Result::NewDocument, qPrintable(toolId));
                QVERIFY2(tool.getInputKind() != Input::None, qPrintable(toolId));
                break;
        }

        // Review & Inspect only analyzes; Manage Certificates writes no file during a run either (K6.11
        // of step 6 of phase 2: its own tab manages the certificates, nothing is the result of a run)
        const bool isAnalysis = tool.getCategory() == pdf::PDFDocumentToolCategory::Review || toolId == QLatin1String("protect.certificates");
        QCOMPARE(tool.getResultKind() == Result::Analysis, isAnalysis);

        // The external dependencies
        // (the batch of Recognize Text, OCR stage O6, recognizes too)
        const Dependency expectedDependency = (toolId == QLatin1String("convert.ocr") || toolId == QLatin1String("convert.ocr-batch")) ? Dependency::Tesseract
                                            : toolId == QLatin1String("convert.scan") ? Dependency::Scanner : Dependency::None;
        QCOMPARE(tool.getExternalDependency(), expectedDependency);

        const QString command = tool.getPdfToolCommand();
        QVERIFY2(command.isEmpty() || pdfToolCommands.contains(command), qPrintable(command));
    }

    // The input kinds of tools.md 5 ("Vstup -> výstup")
    const std::map<QString, Input> inputs =
    {
        { Helper::id("pages.merge"), Input::Multiple },
        { Helper::id("pages.interleave"), Input::Multiple },
        { Helper::id("pages.manage"), Input::Multiple },
        { Helper::id("review.compare"), Input::Multiple },
        { Helper::id("convert.images-to-pdf"), Input::None },
        { Helper::id("convert.blank"), Input::None },
        { Helper::id("convert.scan"), Input::None },
        { Helper::id("convert.ocr-batch"), Input::None },   // OCR stage O6: the batch opens its files itself
        { Helper::id("protect.certificates"), Input::None },
    };
    for (const pdf::PDFDocumentToolCatalogEntry& tool : tools)
    {
        auto it = inputs.find(tool.getId());
        QCOMPARE(tool.getInputKind(), it != inputs.cend() ? it->second : Input::One);
    }

    // The result kinds of tools.md 5
    const std::map<QString, Result> results =
    {
        { Helper::id("pages.merge"), Result::NewDocument },
        { Helper::id("pages.split"), Result::Files },
        { Helper::id("pages.extract"), Result::NewDocument },
        { Helper::id("pages.interleave"), Result::NewDocument },
        { Helper::id("convert.images-to-pdf"), Result::NewDocument },
        { Helper::id("convert.blank"), Result::NewDocument },
        { Helper::id("convert.scan"), Result::NewDocument },
        { Helper::id("convert.ocr-batch"), Result::Files },  // OCR stage O6: a copy with the text layer and the exports per input file
        { Helper::id("convert.pdf-to-images"), Result::Files },
        { Helper::id("convert.extract-text"), Result::Files },
        { Helper::id("convert.extract-images"), Result::Files },
        { Helper::id("convert.audiobook"), Result::Files },
        // K6.11 of step 6 of phase 2: Manage Certificates writes nothing during a run (its own tab only
        // shows and manages the certificates), an analysis
        { Helper::id("protect.certificates"), Result::Analysis },
        { Helper::id("protect.redact"), Result::NewDocument },
        // The signing tools write a new signed file, the open document stays (tools.md 4.7, 9.3 point 11, 10.3 point 31)
        { Helper::id("protect.sign"), Result::NewDocument },
        { Helper::id("protect.timestamp"), Result::NewDocument },
    };
    for (const pdf::PDFDocumentToolCatalogEntry& tool : tools)
    {
        auto it = results.find(tool.getId());
        const Result expected = it != results.cend() ? it->second : (tool.getCategory() == pdf::PDFDocumentToolCategory::Review ? Result::Analysis : Result::ChangeDocument);
        QCOMPARE(tool.getResultKind(), expected);
    }

    // The commands of PdfTool of tools.md 5 ("Dnes: ... CLI")
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.merge")->getPdfToolCommand(), QStringLiteral("unite"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.split")->getPdfToolCommand(), QStringLiteral("separate"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"optimize.compress")->getPdfToolCommand(), QStringLiteral("optimize"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"convert.ocr")->getPdfToolCommand(), QStringLiteral("ocr"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"review.compare")->getPdfToolCommand(), QStringLiteral("diff"));
    QCOMPARE(pdf::PDFDocumentToolCatalog::findTool(u"pages.boxes")->getPdfToolCommand(), QString());
}

void DocumentToolTest::suggestionsInterface()
{
    // Nothing for nothing, at most three, never the tools of fromTools / excluded / unavailable
    pdf::PDFDocumentToolSuggestionInput input;
    QVERIFY(pdf::PDFDocumentToolSuggestions::suggest(input).isEmpty());

    input.fromTools = { QStringLiteral("pages.merge") };
    input.defaultSuccessors = QStringList({ QStringLiteral("edit.page-numbers"), QStringLiteral("optimize.compress"), QStringLiteral("protect.password") });
    // The default successors have equal counters: the order of the catalog (O21)
    QCOMPARE(pdf::PDFDocumentToolSuggestions::suggest(input), QStringList({ QStringLiteral("edit.page-numbers"), QStringLiteral("protect.password"), QStringLiteral("optimize.compress") }));

    input.unavailableTools = { QStringLiteral("optimize.compress") };
    QCOMPARE(pdf::PDFDocumentToolSuggestions::suggest(input), QStringList({ QStringLiteral("edit.page-numbers"), QStringLiteral("protect.password") }));
    input.unavailableTools.clear();

    input.maximumCount = 100;
    QVERIFY(pdf::PDFDocumentToolSuggestions::suggest(input).size() <= pdf::PDFDocumentToolSuggestions::MAXIMUM_SUGGESTIONS);
    input.maximumCount = 0;
    QVERIFY(pdf::PDFDocumentToolSuggestions::suggest(input).isEmpty());
    input.maximumCount = -5;
    QVERIFY(pdf::PDFDocumentToolSuggestions::suggest(input).isEmpty());
    input.maximumCount = 3;

    // The collections editor: the tools of the same category fill the suggestions up
    pdf::PDFDocumentToolSuggestionInput collection;
    collection.fromTools = { QStringLiteral("pages.rotate"), QStringLiteral("pages.crop") };
    collection.defaultSuccessors = QStringList();
    collection.excludedTools = { QStringLiteral("pages.merge") };
    collection.isSameCategoryFilled = true;
    const QStringList filled = pdf::PDFDocumentToolSuggestions::suggest(collection);
    QCOMPARE(filled, QStringList({ QStringLiteral("pages.split"), QStringLiteral("pages.extract"), QStringLiteral("pages.interleave") }));

    // recordPair: the pair of the run, invalid input unchanged
    const std::vector<pdf::PDFDocumentToolPair> recorded = pdf::PDFDocumentToolSuggestions::recordPair({}, QStringLiteral("pages.merge"), QStringLiteral("optimize.compress"), 10);
    QVERIFY(std::any_of(recorded.cbegin(), recorded.cend(), [](const pdf::PDFDocumentToolPair& pair)
                        { return pair.toTool == QLatin1String("optimize.compress") && pair.count >= 1 && pair.lastUsed == 10; }));
    QVERIFY(pdf::PDFDocumentToolSuggestions::recordPair({}, QStringLiteral("pages.merge"), QStringLiteral("pages.merge"), 10).empty());
    QVERIFY(pdf::PDFDocumentToolSuggestions::recordPair({}, QStringLiteral("unknown"), QStringLiteral("pages.merge"), 10).empty());

    // Aging over the limit halves the counters and removes the zeros
    std::vector<pdf::PDFDocumentToolPair> pairs;
    pairs.push_back({ QStringLiteral("pages.merge"), QStringLiteral("optimize.compress"), 50, 1 });
    pairs.push_back({ QStringLiteral("pages.merge"), QStringLiteral("protect.password"), 1, 1 });
    const std::vector<pdf::PDFDocumentToolPair> aged = pdf::PDFDocumentToolSuggestions::age(pairs);
    QCOMPARE(aged.size(), size_t(1));
    QCOMPARE(aged.front().count, qint64(25));
    pairs.pop_back();
    QCOMPARE(pdf::PDFDocumentToolSuggestions::age(pairs), pairs);
}

void DocumentToolTest::suggestionsO21()
{
    using Helper = DocumentToolTestHelper;
    using Suggestions = pdf::PDFDocumentToolSuggestions;

    // Defaults of the catalog until the first pair: equal counters, the order of the catalog
    pdf::PDFDocumentToolSuggestionInput input;
    input.fromTools = Helper::ids({ "pages.merge" });
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "edit.page-numbers", "protect.password", "optimize.compress" }));

    // First write of a pair: the defaults are inserted with 2, the pair of the user has 1
    std::vector<pdf::PDFDocumentToolPair> pairs = Suggestions::recordPair({}, Helper::id("pages.merge"), Helper::id("review.compare"), 100);
    QCOMPARE(pairs.size(), size_t(4));
    QCOMPARE(Helper::findPair(pairs, "edit.page-numbers")->count, Suggestions::DEFAULT_SUCCESSOR_COUNT);
    QCOMPARE(Helper::findPair(pairs, "optimize.compress")->count, Suggestions::DEFAULT_SUCCESSOR_COUNT);
    QCOMPARE(Helper::findPair(pairs, "protect.password")->count, Suggestions::DEFAULT_SUCCESSOR_COUNT);
    QCOMPARE(Helper::findPair(pairs, "review.compare")->count, qint64(1));
    QCOMPARE(Helper::findPair(pairs, "review.compare")->lastUsed, qint64(100));

    // A single attempt is not suggested
    input.pairs = pairs;
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "edit.page-numbers", "protect.password", "optimize.compress" }));

    // Second use: the counter 2 ties with the defaults, the defaults win the tie (O25) -
    // also against the newer last use of the pair of the user
    pairs = Suggestions::recordPair(pairs, Helper::id("pages.merge"), Helper::id("review.compare"), 200);
    input.pairs = pairs;
    QCOMPARE(Helper::findPair(pairs, "review.compare")->count, qint64(2));
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "edit.page-numbers", "protect.password", "optimize.compress" }));

    // Third use: ahead of every default, the last default (in the order of the catalog) is replaced
    pairs = Suggestions::recordPair(pairs, Helper::id("pages.merge"), Helper::id("review.compare"), 300);
    input.pairs = pairs;
    QCOMPARE(Helper::findPair(pairs, "review.compare")->count, qint64(3));
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "review.compare", "edit.page-numbers", "protect.password" }));

    // A default run again is a pair too (its counter grows from 2)
    pairs = Suggestions::recordPair(pairs, Helper::id("pages.merge"), Helper::id("optimize.compress"), 400);
    pairs = Suggestions::recordPair(pairs, Helper::id("pages.merge"), Helper::id("optimize.compress"), 500);
    input.pairs = pairs;
    QCOMPARE(Helper::findPair(pairs, "optimize.compress")->count, qint64(4));
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "optimize.compress", "review.compare", "edit.page-numbers" }));

    // Ties: the newer last use, then the order of the catalog
    pdf::PDFDocumentToolSuggestionInput ties;
    ties.fromTools = Helper::ids({ "review.compare" });
    ties.pairs = { Helper::pair("review.compare", "review.report", 3, 10), Helper::pair("review.compare", "pages.split", 3, 10),
                   Helper::pair("review.compare", "review.measure", 3, 20), Helper::pair("review.compare", "pages.merge", 3, 10) };
    QCOMPARE(Suggestions::suggest(ties), Helper::ids({ "review.measure", "pages.merge", "pages.split" }));

    // A tool without defaults: a single attempt suggests nothing, the second use does
    std::vector<pdf::PDFDocumentToolPair> compare = Suggestions::recordPair({}, Helper::id("review.compare"), Helper::id("review.report"), 1);
    QCOMPARE(compare.size(), size_t(1));
    pdf::PDFDocumentToolSuggestionInput once;
    once.fromTools = Helper::ids({ "review.compare" });
    once.pairs = compare;
    QVERIFY(Suggestions::suggest(once).isEmpty());
    once.pairs = Suggestions::recordPair(compare, Helper::id("review.compare"), Helper::id("review.report"), 2);
    QCOMPARE(Suggestions::suggest(once), Helper::ids({ "review.report" }));

    // Aging: a sum of 50 is kept, 51 halves every counter of the tool (rounded down), zeros are removed
    std::vector<pdf::PDFDocumentToolPair> heavy = { Helper::pair("review.compare", "review.report", 48, 1), Helper::pair("review.compare", "review.measure", 1, 1) };
    heavy = Suggestions::recordPair(heavy, Helper::id("review.compare"), Helper::id("review.report"), 2);
    QCOMPARE(heavy.size(), size_t(2));
    QCOMPARE(Helper::findPair(heavy, "review.report")->count, qint64(49));
    heavy = Suggestions::recordPair(heavy, Helper::id("review.compare"), Helper::id("review.report"), 3);
    QCOMPARE(heavy.size(), size_t(1));
    QCOMPARE(Helper::findPair(heavy, "review.report")->count, qint64(25));
    QCOMPARE(Helper::findPair(heavy, "review.report")->lastUsed, qint64(3));
    QVERIFY(!Helper::findPair(heavy, "review.measure"));

    // The run, which ages the counters, is never lost: a new successor of a tool at the
    // limit keeps 1 (halved from 1 it would be 0 and dropped)
    std::vector<pdf::PDFDocumentToolPair> full = { Helper::pair("review.compare", "review.report", 50, 1) };
    full = Suggestions::recordPair(full, Helper::id("review.compare"), Helper::id("review.measure"), 9);
    QCOMPARE(full.size(), size_t(2));
    QCOMPARE(Helper::findPair(full, "review.report")->count, qint64(25));
    QCOMPARE(Helper::findPair(full, "review.measure")->count, qint64(1));
    QCOMPARE(Helper::findPair(full, "review.measure")->lastUsed, qint64(9));
    full = Suggestions::recordPair(full, Helper::id("review.compare"), Helper::id("review.measure"), 10);
    QCOMPARE(Helper::findPair(full, "review.measure")->count, qint64(2));

    // An existing pair of 1 increased by its run and halved keeps 1
    const std::vector<pdf::PDFDocumentToolPair> edge = Suggestions::recordPair({ Helper::pair("review.compare", "review.report", 49, 1), Helper::pair("review.compare", "review.measure", 1, 1) },
                                   Helper::id("review.compare"), Helper::id("review.measure"), 11);
    QCOMPARE(Helper::findPair(edge, "review.measure")->count, qint64(1));
    QCOMPARE(Helper::findPair(edge, "review.report")->count, qint64(24));

    // An unavailable tool is skipped, the next one takes its place
    input.unavailableTools = Helper::ids({ "optimize.compress" });
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "review.compare", "edit.page-numbers", "protect.password" }));
    input.unavailableTools.clear();

    // Excluded tools and the tool itself are never suggested
    input.excludedTools = Helper::ids({ "review.compare" });
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "optimize.compress", "edit.page-numbers", "protect.password" }));
    input.excludedTools.clear();

    // Setting off: only the defaults, the counters of the user are not used
    input.isSuggestNextEnabled = false;
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "edit.page-numbers", "protect.password", "optimize.compress" }));
    input.isSuggestNextEnabled = true;

    // A collection: the counters of its tools are summed
    pdf::PDFDocumentToolSuggestionInput collection;
    collection.fromTools = Helper::ids({ "pages.rotate", "pages.crop", "pages.interleave", "pages.remove" });
    QCOMPARE(Suggestions::suggest(collection), Helper::ids({ "optimize.compress", "convert.ocr", "pages.resize" }));
    collection.excludedTools = Helper::ids({ "optimize.compress", "convert.ocr", "pages.resize", "edit.page-numbers" });
    collection.isSameCategoryFilled = true;

    // Protect with Password is a default of Remove Pages (owner 2026-11-04), the rest comes from the category
    QCOMPARE(Suggestions::suggest(collection), Helper::ids({ "protect.password", "pages.merge", "pages.split" }));
}

void DocumentToolTest::suggestionsHostilePairs()
{
    using Helper = DocumentToolTestHelper;
    using Suggestions = pdf::PDFDocumentToolSuggestions;

    // Invalid ids, a tool with itself, counters 0 / negative / huge, duplicates: the first valid row of a pair wins
    pdf::PDFDocumentToolSuggestionInput input;
    input.fromTools = Helper::ids({ "review.compare", "unknown.tool", "review.compare", "" });
    input.pairs = { Helper::pair("review.compare", "unknown.tool", 100, 1), Helper::pair("review.compare", "review.compare", 100, 1),
                    Helper::pair("review.compare", "review.report", 0, 1), Helper::pair("review.compare", "review.measure", -5, 1),
                    Helper::pair("review.compare", "pages.split", std::numeric_limits<qint64>::max(), 1),
                    Helper::pair("review.compare", "pages.split", 3, 1),
                    Helper::pair("review.compare", "pages.merge", 5, std::numeric_limits<qint64>::max()),
                    Helper::pair("unknown.tool", "pages.extract", 1000, 1), Helper::pair("pages.merge", "pages.extract", 1000, 1) };
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "pages.split", "pages.merge" }));

    // Saturated sums of a collection never overflow
    pdf::PDFDocumentToolSuggestionInput saturated;
    saturated.fromTools = Helper::ids({ "review.compare", "review.measure" });
    saturated.pairs = { Helper::pair("review.compare", "pages.split", std::numeric_limits<qint64>::max(), 1),
                        Helper::pair("review.measure", "pages.split", std::numeric_limits<qint64>::max(), 1),
                        Helper::pair("review.measure", "pages.merge", 2, 1) };
    QCOMPARE(Suggestions::suggest(saturated), Helper::ids({ "pages.split", "pages.merge" }));

    // Hostile default successors given by the caller: the tool itself, unknown ids, duplicates
    pdf::PDFDocumentToolSuggestionInput defaults;
    defaults.fromTools = Helper::ids({ "pages.merge" });
    defaults.defaultSuccessors = Helper::ids({ "pages.merge", "unknown", "review.report", "review.report", "pages.split", "pages.extract", "pages.manage" });
    QCOMPARE(Suggestions::suggest(defaults), Helper::ids({ "pages.split", "pages.extract", "review.report" }));

    // recordPair keeps only the valid rows of the tool and saturates a huge counter
    std::vector<pdf::PDFDocumentToolPair> recorded = Suggestions::recordPair(input.pairs, Helper::id("review.compare"), Helper::id("pages.split"), -7);
    for (const pdf::PDFDocumentToolPair& pair : recorded)
    {
        QCOMPARE(pair.fromTool, Helper::id("review.compare"));
        QVERIFY(pair.count > 0);
        QVERIFY(pdf::PDFDocumentToolCatalog::isValidToolId(pair.toTool));
    }
    QCOMPARE(Helper::findPair(recorded, "pages.split")->lastUsed, qint64(0));

    // A list of 10 000 rows (the read limit of the repository) is fast
    std::vector<pdf::PDFDocumentToolPair> many;
    const std::vector<pdf::PDFDocumentToolCatalogEntry>& tools = pdf::PDFDocumentToolCatalog::getTools();
    for (int i = 0; i < 10000; ++i)
    {
        many.push_back({ tools[size_t(i) % tools.size()].getId(), tools[size_t(i * 7 + 3) % tools.size()].getId(), i % 9, i });
    }
    pdf::PDFDocumentToolSuggestionInput large;
    for (const pdf::PDFDocumentToolCatalogEntry& tool : tools)
    {
        large.fromTools << tool.getId();
    }
    large.pairs = many;
    QElapsedTimer timer;
    timer.start();
    const QStringList result = Suggestions::suggest(large);
    QVERIFY(result.isEmpty());   // every tool is a tool of the collection
    qInfo("suggestions of 46 tools over 10000 pairs: %lld ms", qint64(timer.elapsed()));
}

void DocumentToolTest::availability()
{
    using Helper = DocumentToolTestHelper;
    using Suggestions = pdf::PDFDocumentToolSuggestions;

    pdf::PDFDocumentToolAvailability all;
    QVERIFY(Suggestions::getUnavailableTools(all).isEmpty());
    QVERIFY(!Suggestions::isAvailable(Helper::id("unknown.tool"), all));

    pdf::PDFDocumentToolAvailability locked;
    locked.isDocumentLocked = true;
    const QStringList lockedTools = Suggestions::getUnavailableTools(locked);
    for (const pdf::PDFDocumentToolCatalogEntry& tool : pdf::PDFDocumentToolCatalog::getTools())
    {
        QCOMPARE(lockedTools.contains(tool.getId()), tool.getLockedAccess() == pdf::PDFDocumentToolLockedAccess::Unavailable);
    }

    pdf::PDFDocumentToolAvailability noTesseract;
    noTesseract.isTesseractAvailable = false;
    QCOMPARE(Suggestions::getUnavailableTools(noTesseract), Helper::ids({ "convert.ocr", "convert.ocr-batch" }));

    pdf::PDFDocumentToolAvailability noScanner;
    noScanner.isScannerAvailable = false;
    QCOMPARE(Suggestions::getUnavailableTools(noScanner), Helper::ids({ "convert.scan" }));

    // Without a document only the tools without an input document can run
    pdf::PDFDocumentToolAvailability noDocument;
    noDocument.hasDocument = false;
    const QStringList noDocumentTools = Suggestions::getUnavailableTools(noDocument);
    for (const pdf::PDFDocumentToolCatalogEntry& tool : pdf::PDFDocumentToolCatalog::getTools())
    {
        QCOMPARE(noDocumentTools.contains(tool.getId()), tool.getInputKind() != pdf::PDFDocumentToolInputKind::None);
    }

    // Then continue with after OCR of a locked document without Tesseract
    pdf::PDFDocumentToolSuggestionInput input;
    input.fromTools = Helper::ids({ "pages.rotate" });
    input.unavailableTools = Suggestions::getUnavailableTools(noTesseract);
    QCOMPARE(Suggestions::suggest(input), Helper::ids({ "pages.remove", "optimize.compress" }));
}

void DocumentToolTest::parameterDefinitionsEachType()
{
    using Helper = DocumentToolTestHelper;
    using Type = pdf::PDFDocumentToolParameterType;

    pdftest::TestDocumentTool tool;
    const pdf::PDFDocumentToolParameterDefinitions definitions = tool.getParameters();
    QString error;
    QVERIFY2(pdf::PDFDocumentToolParameters::isValid(definitions, &error), qPrintable(error));

    // One parameter of each type
    QList<Type> types;
    for (const pdf::PDFDocumentToolParameterDefinition& definition : definitions)
    {
        QVERIFY(!types.contains(definition.getType()));
        types << definition.getType();
    }
    QCOMPARE(types.size(), 11);

    auto find = [&definitions](const char* name) -> const pdf::PDFDocumentToolParameterDefinition&
    {
        return *pdf::PDFDocumentToolParameters::find(definitions, QString::fromLatin1(name));
    };

    // Defaults: canonical types
    const QVariantMap defaults = pdf::PDFDocumentToolParameters::getDefaultValues(definitions);
    QCOMPARE(defaults.size(), 11);
    QCOMPARE(defaults.value(QStringLiteral("detailed")).typeId(), int(QMetaType::Bool));
    QCOMPARE(defaults.value(QStringLiteral("repeat")).typeId(), int(QMetaType::LongLong));
    QCOMPARE(defaults.value(QStringLiteral("scale")).typeId(), int(QMetaType::Double));
    QCOMPARE(defaults.value(QStringLiteral("color")).typeId(), int(QMetaType::QColor));
    QCOMPARE(defaults.value(QStringLiteral("pages")).typeId(), int(QMetaType::QVariantMap));
    QCOMPARE(defaults.value(QStringLiteral("password")).toString(), QString());

    // Bool
    QCOMPARE(Helper::normalized(find("detailed"), true), QVariant(true));
    QVERIFY(!Helper::normalizeError(find("detailed"), 1).isEmpty());
    QVERIFY(!Helper::normalizeError(find("detailed"), QStringLiteral("true")).isEmpty());

    // Integer from integer types and integral doubles of JSON
    QCOMPARE(Helper::normalized(find("repeat"), 5), QVariant(qint64(5)));
    QCOMPARE(Helper::normalized(find("repeat"), 7.0), QVariant(qint64(7)));
    QCOMPARE(Helper::normalized(find("repeat"), QVariant::fromValue(quint16(100))), QVariant(qint64(100)));
    QCOMPARE(Helper::normalized(find("repeat"), QVariant::fromValue(short(3))), QVariant(qint64(3)));
    QCOMPARE(Helper::normalized(find("repeat"), QVariant::fromValue(long(4))), QVariant(qint64(4)));
    QCOMPARE(Helper::normalized(find("repeat"), QVariant::fromValue(uint(5))), QVariant(qint64(5)));
    QCOMPARE(Helper::normalized(find("repeat"), QVariant::fromValue(ulong(6))), QVariant(qint64(6)));
    QCOMPARE(Helper::normalized(find("repeat"), QVariant::fromValue(qulonglong(7))), QVariant(qint64(7)));
    QCOMPARE(Helper::normalized(find("repeat"), QVariant::fromValue(float(8.0f))), QVariant(qint64(8)));
    QVERIFY(!Helper::normalizeError(find("repeat"), 7.5).isEmpty());
    QVERIFY(!Helper::normalizeError(find("repeat"), 0).isEmpty());
    QVERIFY(!Helper::normalizeError(find("repeat"), 101).isEmpty());
    QVERIFY(!Helper::normalizeError(find("repeat"), true).isEmpty());

    // Real
    QCOMPARE(Helper::normalized(find("scale"), 2), QVariant(2.0));
    QCOMPARE(Helper::normalized(find("scale"), 0.25), QVariant(0.25));
    QCOMPARE(Helper::normalized(find("scale"), QVariant::fromValue(float(1.5f))), QVariant(1.5));
    QCOMPARE(Helper::normalized(find("scale"), QVariant::fromValue(qulonglong(3))), QVariant(3.0));
    QVERIFY(!Helper::normalizeError(find("scale"), 0.2).isEmpty());

    // Enum
    QCOMPARE(Helper::normalized(find("mode"), QStringLiteral("title")), QVariant(QStringLiteral("title")));
    QVERIFY(!Helper::normalizeError(find("mode"), QStringLiteral("Title")).isEmpty());
    QCOMPARE(find("mode").getOptions().size(), size_t(6));
    QCOMPARE(find("mode").getOptions().front().iconName, QStringLiteral("hash"));

    // PageSelection from a text and from an object
    const QVariant selection = Helper::normalized(find("pages"), QStringLiteral(" 1-3, 5 "));
    QCOMPARE(selection.toMap().value(QStringLiteral("pages")).toString(), QStringLiteral("1-3, 5"));
    QVariantMap object;
    object.insert(QStringLiteral("pages"), QStringLiteral("2-"));
    object.insert(QStringLiteral("filters"), QVariantList({ QStringLiteral("odd"), QStringLiteral("landscape") }));
    const QVariantMap canonical = Helper::normalized(find("pages"), object).toMap();
    QCOMPARE(canonical.value(QStringLiteral("filters")).toStringList(), Helper::ids({ "odd", "landscape" }));

    // Color
    QCOMPARE(Helper::normalized(find("color"), QStringLiteral("#FF8000")), QVariant(QColor(255, 128, 0)));
    QCOMPARE(Helper::normalized(find("color"), QColor(10, 20, 30, 40)), QVariant(QColor(10, 20, 30)));
    QVERIFY(!Helper::normalizeError(find("color"), QStringLiteral("red")).isEmpty());
    QVERIFY(!Helper::normalizeError(find("color"), QStringLiteral("#ff8000ff")).isEmpty());
    QVERIFY(!Helper::normalizeError(find("color"), QColor()).isEmpty());

    // Texts, paths, a file name template and a secret
    QCOMPARE(Helper::normalized(find("title"), QStringLiteral("Report\nwith lines")), QVariant(QStringLiteral("Report\nwith lines")));
    QCOMPARE(Helper::normalized(find("reportFile"), QStringLiteral("C:/Reports/a.txt")), QVariant(QStringLiteral("C:/Reports/a.txt")));
    QVERIFY(!Helper::normalizeError(find("reportFile"), QStringLiteral("C:/Reports/a\n.txt")).isEmpty());
    QCOMPARE(Helper::normalized(find("outputFolder"), QStringLiteral("/home/user/out")), QVariant(QStringLiteral("/home/user/out")));
    QCOMPARE(Helper::normalized(find("fileName"), QStringLiteral("{name}-{page}.png")), QVariant(QStringLiteral("{name}-{page}.png")));
    QVERIFY(!Helper::normalizeError(find("fileName"), QStringLiteral("../{name}.png")).isEmpty());
    QVERIFY(!Helper::normalizeError(find("fileName"), QStringLiteral("a\\b.png")).isEmpty());

    // Review RS6: a share of the network, marks of right-to-left texts and dots inside
    // of a name stay valid (the run decides about a network path); a device path, a
    // drive or a stream of a template does not - QDir::filePath keeps "C:name" itself
    QCOMPARE(Helper::normalized(find("outputFolder"), QStringLiteral("\\\\server\\share\\out")), QVariant(QStringLiteral("\\\\server\\share\\out")));
    QCOMPARE(Helper::normalized(find("fileName"), QStringLiteral("\u05D0\u200F{name}..v2.pdf")), QVariant(QStringLiteral("\u05D0\u200F{name}..v2.pdf")));
    QVERIFY(Helper::normalizeError(find("reportFile"), QStringLiteral("\\\\.\\pipe\\x")).contains(QStringLiteral("device")));
    QVERIFY(!Helper::normalizeError(find("fileName"), QStringLiteral("C:{name}.pdf")).isEmpty());
#ifdef Q_OS_WIN
    QCOMPARE(QDir(QStringLiteral("D:/out")).filePath(QStringLiteral("C:name.pdf")), QStringLiteral("C:name.pdf"));
#endif
    QCOMPARE(Helper::normalized(find("password"), QStringLiteral("s3cr3t")), QVariant(QStringLiteral("s3cr3t")));
    QVERIFY(!find("password").isStored());
    QVERIFY(find("password").toJsonValue(QStringLiteral("s3cr3t")).isNull());
    QVERIFY(find("title").isStored());

    // The whole set: the defaults of the missing values
    QVariantMap values;
    values.insert(QStringLiteral("repeat"), 3);
    QVariantMap normalizedValues;
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(definitions, values, &normalizedValues).empty());
    QCOMPARE(normalizedValues.size(), 11);
    QCOMPARE(normalizedValues.value(QStringLiteral("repeat")), QVariant(qint64(3)));
    QCOMPARE(normalizedValues.value(QStringLiteral("mode")), QVariant(QStringLiteral("count")));

    // JSON of canonical values: no secret, a color as text, a page selection as an object
    normalizedValues.insert(QStringLiteral("password"), QStringLiteral("s3cr3t"));
    const QJsonObject json = pdf::PDFDocumentToolParameters::toJson(definitions, normalizedValues);
    QVERIFY(!json.contains(QStringLiteral("password")));
    QCOMPARE(json.value(QStringLiteral("color")).toString(), QStringLiteral("#2563eb"));
    QVERIFY(json.value(QStringLiteral("pages")).isObject());
    QCOMPARE(json.value(QStringLiteral("repeat")).toInteger(), qint64(3));

    // A JSON round trip gives the same canonical values (MCP)
    QVariantMap roundTrip;
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(definitions, json, &roundTrip).empty());
    normalizedValues.insert(QStringLiteral("password"), QString());
    QCOMPARE(roundTrip, normalizedValues);
}

void DocumentToolTest::parameterDefinitionValidity()
{
    using Definition = pdf::PDFDocumentToolParameterDefinition;

    // Names and option ids
    QVERIFY(Definition::isValidName(QStringLiteral("pageRange_2")));
    for (const char* name : { "", "2pages", "_a", "a-b", "a b", "á", "a.b" })
    {
        QVERIFY2(!Definition::isValidName(QString::fromUtf8(name)), name);
    }
    QVERIFY(!Definition::isValidName(QString(65, QLatin1Char('a'))));
    QVERIFY(Definition::isValidOptionId(QStringLiteral("jpeg-2000_x")));
    for (const char* id : { "", "-a", "a-", "A", "a b", "a.b" })
    {
        QVERIFY2(!Definition::isValidOptionId(QString::fromLatin1(id)), id);
    }

    // Invalid definitions
    QString error;
    QVERIFY(!Definition::createBool(pdftest::TestDocumentTool::tr, QStringLiteral("1a"), nullptr, nullptr, false).isValid(&error));
    QVERIFY(!Definition::createInteger(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, 5, 10, 1).isValid(&error));
    QVERIFY(!Definition::createInteger(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, 50, 1, 10).isValid(&error));
    QVERIFY(!Definition::createReal(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, 1.0, std::nan(""), 10.0).isValid(&error));
    QVERIFY(!Definition::createReal(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, 1.0, 0.0, std::numeric_limits<double>::infinity()).isValid(&error));
    QVERIFY(!Definition::createEnum(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, {}, QString()).isValid(&error));
    QVERIFY(!Definition::createEnum(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, { { QStringLiteral("x"), nullptr }, { QStringLiteral("x"), nullptr } }, QStringLiteral("x")).isValid(&error));
    QVERIFY(!Definition::createEnum(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, { { QStringLiteral("x"), nullptr } }, QStringLiteral("y")).isValid(&error));
    QVERIFY(!Definition::createColor(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, QColor()).isValid(&error));
    QVERIFY(!Definition::createString(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, QString(20, QLatin1Char('x')), 10).isValid(&error));
    QVERIFY(!Definition::createFileNameTemplate(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, QStringLiteral("a/b")).isValid(&error));
    QVERIFY(!Definition::createPageSelection(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, { QStringLiteral("0-3"), {} }).isValid(&error));
    QVERIFY(!Definition::createPageSelection(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, { QStringLiteral(" 1"), {} }).isValid(&error));

    // A required parameter needs no valid default; its missing value is an error
    const Definition required = Definition::createFilePath(pdftest::TestDocumentTool::tr, QStringLiteral("input"), QT_TR_NOOP("Input"), nullptr).setRequired(true);
    QVERIFY(required.isValid(&error));
    QVariant value;
    QVERIFY(!required.normalize(QVariant(), &value).isEmpty());
    QVERIFY(!required.normalize(QString(), &value).isEmpty());
    QVERIFY(required.normalize(QStringLiteral("/a.pdf"), &value).isEmpty());

    // Maximum lengths are bounded by the type
    QCOMPARE(Definition::createString(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, QString(), 1000000).getMaximumLength(), Definition::MAXIMUM_TEXT_LENGTH);
    QCOMPARE(Definition::createString(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, QString(), -3).getMaximumLength(), 1);
    QCOMPARE(Definition::createSecret(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr).setMaximumLength(5000).getMaximumLength(), Definition::MAXIMUM_SECRET_LENGTH);
    QCOMPARE(Definition::createBool(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, true).setMaximumLength(5).getMaximumLength(), 0);

    // Sets: duplicates, an invalid definition and too many
    QVERIFY(!pdf::PDFDocumentToolParameters::isValid(InvalidParametersTool().getParameters(), &error));
    QVERIFY(!pdf::PDFDocumentToolParameters::isValid({ Definition::createBool(pdftest::TestDocumentTool::tr, QStringLiteral("a"), nullptr, nullptr, false), Definition() }, &error));
    pdf::PDFDocumentToolParameterDefinitions many;
    for (int i = 0; i <= pdf::PDFDocumentToolParameters::MAXIMUM_VALUE_COUNT; ++i)
    {
        many.push_back(Definition::createBool(pdftest::TestDocumentTool::tr, QStringLiteral("p%1").arg(i), nullptr, nullptr, false));
    }
    QVERIFY(!pdf::PDFDocumentToolParameters::isValid(many, &error));

    // A default-constructed definition is not valid
    QVERIFY(!Definition().isValid(&error));
}

void DocumentToolTest::pageSelection()
{
    using Selection = pdf::PDFDocumentToolPageSelection;
    using Filter = Selection::Filter;

    const QSizeF portrait(100, 200);
    const QSizeF landscape(200, 100);
    const std::vector<QSizeF> sizes = { portrait, landscape, portrait, landscape, portrait, portrait };
    QString error;

    auto indices = [&sizes, &error](const QString& pages, Selection::Filters filters)
    {
        Selection selection;
        selection.pages = pages;
        selection.filters = filters;
        return selection.getPageIndices(sizes, &error);
    };

    using Indices = std::vector<pdf::PDFInteger>;
    QCOMPARE(indices(QString(), Filter::None), Indices({ 0, 1, 2, 3, 4, 5 }));
    QCOMPARE(indices(QStringLiteral("2-4, 6"), Filter::None), Indices({ 1, 2, 3, 5 }));
    QCOMPARE(indices(QStringLiteral("-2,5-"), Filter::None), Indices({ 0, 1, 4, 5 }));
    QCOMPARE(indices(QString(), Filter::Even), Indices({ 1, 3, 5 }));
    QCOMPARE(indices(QString(), Filter::Odd), Indices({ 0, 2, 4 }));
    QCOMPARE(indices(QString(), Filter::Even | Filter::Odd), Indices({ 0, 1, 2, 3, 4, 5 }));
    QCOMPARE(indices(QString(), Filter::Landscape), Indices({ 1, 3 }));
    QCOMPARE(indices(QString(), Filter::Portrait), Indices({ 0, 2, 4, 5 }));
    QCOMPARE(indices(QString(), Filter::Portrait | Filter::Landscape), Indices({ 0, 1, 2, 3, 4, 5 }));
    QCOMPARE(indices(QString(), Filter::Odd | Filter::Portrait), Indices({ 0, 2, 4 }));
    QCOMPARE(indices(QStringLiteral("1-4"), Filter::Even | Filter::Landscape), Indices({ 1, 3 }));
    QVERIFY(error.isEmpty());

    // Outside of the document, no page, invalid ranges
    QVERIFY(indices(QStringLiteral("7"), Filter::None).empty());
    QVERIFY(!error.isEmpty());
    QVERIFY(indices(QStringLiteral("0"), Filter::None).empty());
    QVERIFY(indices(QStringLiteral("5-9"), Filter::None).empty());
    QVERIFY(indices(QStringLiteral("1"), Filter::Even).empty());
    QVERIFY(!error.isEmpty());
    QVERIFY(indices(QStringLiteral("x"), Filter::None).empty());
    QVERIFY(indices(QString(5000, QLatin1Char('1')), Filter::None).empty());
    Selection empty;
    QVERIFY(empty.getPageIndices(std::vector<QSizeF>(), &error).empty());
    QVERIFY(!error.isEmpty());
    QVERIFY(empty.getPageIndices(static_cast<const pdf::PDFDocument*>(nullptr), nullptr).empty());

    // A document of the builder
    const pdf::PDFDocumentPointer document = DocumentToolTestHelper::createMixedDocument();
    Selection landscapes;
    landscapes.filters = Filter::Landscape;
    QCOMPARE(landscapes.getPageIndices(document.data(), &error), Indices({ 1, 3 }));

    // Hostile variants
    for (const QVariant& value : { QVariant(), QVariant(5), QVariant(QStringList({ QStringLiteral("1") })), QVariant(QStringLiteral("1--2")),
                                   QVariant(QStringLiteral("3-1")), QVariant(QStringLiteral("99999999999")), QVariant(QStringLiteral("1000000001")),
                                   QVariant(QStringLiteral("-0")), QVariant(QStringLiteral("1;2")), QVariant(QStringLiteral("１")) })
    {
        QVERIFY2(!Selection::fromVariant(value, &error), qPrintable(value.toString()));
        QVERIFY(!error.isEmpty());
    }

    QVariantMap unknownKey;
    unknownKey.insert(QStringLiteral("pagez"), QStringLiteral("1"));
    QVERIFY(!Selection::fromVariant(unknownKey, &error));
    QVariantMap badFilters;
    badFilters.insert(QStringLiteral("filters"), QVariantList({ QStringLiteral("odd"), QStringLiteral("square") }));
    QVERIFY(!Selection::fromVariant(badFilters, &error));
    badFilters.insert(QStringLiteral("filters"), QStringLiteral("odd"));
    QVERIFY(!Selection::fromVariant(badFilters, &error));
    badFilters.insert(QStringLiteral("filters"), QVariantList({ 1 }));
    QVERIFY(!Selection::fromVariant(badFilters, &error));
    QVariantList tooMany;
    for (int i = 0; i < 5; ++i)
    {
        tooMany << QStringLiteral("odd");
    }
    badFilters.insert(QStringLiteral("filters"), tooMany);
    QVERIFY(!Selection::fromVariant(badFilters, &error));
    QVariantMap badPages;
    badPages.insert(QStringLiteral("pages"), 3);
    QVERIFY(!Selection::fromVariant(badPages, &error));

    // Review RS6: a range longer than the pages by a multiple of 2^32 (the length of
    // PDFClosedIntervalSet is summed in an int, SECURITY_TODO 12) is refused, never
    // unfolded - unfold wrote billions of values behind its vector
    QVERIFY(!Selection::fromVariant(QStringLiteral("1-5294967296"), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!Selection::fromVariant(QStringLiteral("1-3, 2000000000-6294967295"), &error));
    QVERIFY(indices(QStringLiteral("1-4294967302"), Filter::None).empty());
    QVERIFY(!error.isEmpty());
    QVERIFY(indices(QStringLiteral("1-3, 2000000000-6294967295"), Filter::None).empty());
    QVERIFY(indices(QStringLiteral("4294967297"), Filter::None).empty());

    // Valid special forms and a round trip
    QVERIFY(Selection::fromVariant(QStringLiteral("-"), &error));
    QVERIFY(Selection::fromVariant(QStringLiteral("1000000000"), &error));
    QVariantMap nullPages;
    nullPages.insert(QStringLiteral("pages"), QVariant::fromValue(nullptr));
    QCOMPARE(Selection::fromVariant(nullPages, nullptr)->pages, QString());
    Selection original;
    original.pages = QStringLiteral("1,3");
    original.filters = Filter::Even | Filter::Portrait;
    QCOMPARE(Selection::fromVariant(original.toVariant(), &error), std::optional<Selection>(original));

    // Review RC6-2: a placeholder in an untrusted range (a selection built without
    // fromVariant) never takes the number of the pages of the message
    Selection placeholder;
    placeholder.pages = QStringLiteral("%1");
    QVERIFY(placeholder.getPageIndices(std::vector<QSizeF>(3, QSizeF(100, 200)), &error).empty());
    QVERIFY2(error.contains(QStringLiteral("“%1”")) && error.contains(QStringLiteral("1 to 3")) && !error.contains(QStringLiteral("%2")), qPrintable(error));
}

void DocumentToolTest::jsonSchemaExact()
{
    pdftest::TestDocumentTool tool;
    const QJsonObject schema = pdf::PDFDocumentToolParameters::toJsonSchema(tool.getParameters());

    const char* expectedText = R"({
        "type": "object",
        "additionalProperties": false,
        "properties": {
            "pages": {
                "type": "object", "title": "Pages", "description": "Pages to count",
                "properties": {
                    "pages": { "type": "string", "maxLength": 4096, "description": "Pages numbered from 1, such as \"1-3, 5, 8-\"; empty = all pages" },
                    "filters": { "type": "array", "items": { "type": "string", "enum": [ "even", "odd", "portrait", "landscape" ] }, "uniqueItems": true,
                                 "description": "Even / odd pages and portrait / landscape pages; filters of one kind are joined, the two kinds narrow each other" }
                },
                "additionalProperties": false,
                "default": { "pages": "", "filters": [] }
            },
            "mode": {
                "type": "string", "title": "Mode", "enum": [ "count", "title", "nothing", "fail", "throw", "throw-std" ],
                "description": "What the tool does\n- count: Count pages (Counts the selected pages)\n- title: Set title\n- nothing: Nothing to do\n- fail: Fail\n- throw: Throw\n- throw-std: Throw std::exception",
                "default": "count"
            },
            "detailed": { "type": "boolean", "title": "Detailed", "description": "List the page numbers", "default": false },
            "repeat": { "type": "integer", "title": "Repeat", "description": "Number of passes", "minimum": 1, "maximum": 100, "default": 1 },
            "scale": { "type": "number", "title": "Scale", "minimum": 0.25, "maximum": 4, "default": 1 },
            "title": { "type": "string", "title": "Title", "description": "Title of the document", "maxLength": 200, "default": "Statistics" },
            "color": { "type": "string", "title": "Color", "pattern": "^#[0-9a-fA-F]{6}$", "default": "#2563eb" },
            "reportFile": { "type": "string", "title": "Report file", "maxLength": 4096, "default": "" },
            "outputFolder": { "type": "string", "title": "Output folder", "maxLength": 4096, "default": "" },
            "fileName": { "type": "string", "title": "File name", "maxLength": 65536, "default": "{name}-statistics.txt" }
        }
    })";

    // The Secret "password" of the test tool is not in the schema (plan of step 5 of phase 2, 6.3:
    // a password never goes through MCP; the schema above has no "password")

    QJsonParseError parseError;
    const QJsonDocument expected = QJsonDocument::fromJson(QByteArray(expectedText), &parseError);
    QCOMPARE(parseError.error, QJsonParseError::NoError);
    QVERIFY2(schema == expected.object(), QJsonDocument(schema).toJson(QJsonDocument::Indented).constData());

    // Never a combination of schemas at the top level (some clients refuse it)
    for (const char* key : { "oneOf", "anyOf", "allOf", "not", "if" })
    {
        QVERIFY(!schema.contains(QString::fromLatin1(key)));
    }

    // A required parameter is listed and has no default
    const pdf::PDFDocumentToolParameterDefinitions required = { pdf::PDFDocumentToolParameterDefinition::createFilePath(pdftest::TestDocumentTool::tr, QStringLiteral("input"), nullptr, nullptr).setRequired(true) };
    const QJsonObject requiredSchema = pdf::PDFDocumentToolParameters::toJsonSchema(required);
    QCOMPARE(requiredSchema.value(QStringLiteral("required")).toArray(), QJsonArray({ QStringLiteral("input") }));
    QVERIFY(!requiredSchema.value(QStringLiteral("properties")).toObject().value(QStringLiteral("input")).toObject().contains(QStringLiteral("default")));
    QVERIFY(!requiredSchema.value(QStringLiteral("properties")).toObject().value(QStringLiteral("input")).toObject().contains(QStringLiteral("title")));
    QVERIFY(!pdf::PDFDocumentToolParameters::toJsonSchema({}).contains(QStringLiteral("required")));
}

void DocumentToolTest::schemaInEnglishUnderTranslator()
{
    // The owner, 2026-11-02: what only the assistant reads is English in every language. The
    // bytes of the schema of the test tool and of the real Compress do not follow the language.
    const pdftest::TestDocumentTool testTool;
    const pdf::PDFDocumentToolCompress compress;
    const auto getBytes = [](const pdf::PDFDocumentTool& tool)
    {
        return QJsonDocument(pdf::PDFDocumentToolParameters::toJsonSchema(tool.getParameters())).toJson(QJsonDocument::Compact);
    };

    const QByteArray testBytes = getBytes(testTool);
    const QByteArray compressBytes = getBytes(compress);

    DocumentToolMarkingTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const QByteArray translatedTestBytes = getBytes(testTool);
    const QByteArray translatedCompressBytes = getBytes(compress);
    const QString marked = pdf::PDFDocumentToolCompress::tr("Preset");
    QCoreApplication::removeTranslator(&translator);

    QCOMPARE(marked, QStringLiteral("[T] Preset"));
    QCOMPARE(translatedTestBytes, testBytes);
    QCOMPARE(translatedCompressBytes, compressBytes);
    QVERIFY(!translatedTestBytes.contains("[T]"));
    QVERIFY(!translatedCompressBytes.contains("[T]"));

    // The English of the test tool and of Compress (the frames of 291:994 and 294:1340)
    QVERIFY(translatedTestBytes.contains("Count pages"));
    QVERIFY(translatedTestBytes.contains("Pages to count"));
    QVERIFY(translatedCompressBytes.contains("\"title\":\"Preset\""));
    QVERIFY(translatedCompressBytes.contains("\"title\":\"Downsample to\""));
    QVERIFY(translatedCompressBytes.contains("\"title\":\"Preserve transparency\""));

    // The lines of the options: the id, the English title and the description
    const QJsonObject properties = QJsonDocument::fromJson(translatedCompressBytes).object().value(QStringLiteral("properties")).toObject();
    const QString presetDescription = properties.value(QStringLiteral("preset")).toObject().value(QStringLiteral("description")).toString();
    QVERIFY2(presetDescription.startsWith(QStringLiteral("What the tool does with the images and the structure of the file\n- smaller-file: Smaller file (Smaller file: images are reduced to screen resolution")), qPrintable(presetDescription));
    QVERIFY2(presetDescription.contains(QStringLiteral("\n- balanced: Balanced (Balanced: images are reduced to 200 dpi")), qPrintable(presetDescription));
    QVERIFY2(presetDescription.contains(QString::fromUtf8("\n- custom: Custom\xE2\x80\xA6 (The values of the other parameters)")), qPrintable(presetDescription));
    const QString goalDescription = properties.value(QStringLiteral("goal")).toObject().value(QStringLiteral("description")).toString();
    QVERIFY2(goalDescription.endsWith(QStringLiteral("\n- prefer-quality: Prefer quality\n- minimum-size: Minimum size")), qPrintable(goalDescription));
}

void DocumentToolTest::definitionTextsTranslated()
{
    // The panels and the messages have the translated texts of the same definitions, the
    // translation asked when they are read: a definition kept over a change of the language follows it
    const pdftest::TestDocumentTool testTool;
    const pdf::PDFDocumentToolCompress compress;
    const pdf::PDFDocumentToolParameterDefinitions testDefinitions = testTool.getParameters();
    const pdf::PDFDocumentToolParameterDefinitions compressDefinitions = compress.getParameters();
    const pdf::PDFDocumentToolParameterDefinition* mode = pdf::PDFDocumentToolParameters::find(testDefinitions, QStringLiteral("mode"));
    const pdf::PDFDocumentToolParameterDefinition* repeat = pdf::PDFDocumentToolParameters::find(testDefinitions, QStringLiteral("repeat"));
    const pdf::PDFDocumentToolParameterDefinition* preset = pdf::PDFDocumentToolParameters::find(compressDefinitions, QStringLiteral("preset"));
    const pdf::PDFDocumentToolParameterDefinition* targetDpi = pdf::PDFDocumentToolParameters::find(compressDefinitions, QStringLiteral("targetDpi"));
    QVERIFY(mode && repeat && preset && targetDpi);

    // Without a translation: the source
    QCOMPARE(mode->getTitle(), QStringLiteral("Mode"));
    QCOMPARE(mode->getOptions().front().getTitle(), QStringLiteral("Count pages"));
    QCOMPARE(mode->getOptions()[1].getDescription(), QString());
    QCOMPARE(preset->getTitle(), QStringLiteral("Preset"));

    DocumentToolMarkingTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));

    QCOMPARE(mode->getTitle(), QStringLiteral("[T] Mode"));
    QCOMPARE(mode->getDescription(), QStringLiteral("[T] What the tool does"));
    QCOMPARE(mode->getOptions().front().getTitle(), QStringLiteral("[T] Count pages"));
    QCOMPARE(mode->getOptions().front().getDescription(), QStringLiteral("[T] Counts the selected pages"));
    QCOMPARE(mode->getOptions().front().iconName, QStringLiteral("hash"));

    // No text stays empty, not a mark alone
    QCOMPARE(mode->getOptions()[1].getDescription(), QString());
    QCOMPARE(pdf::PDFDocumentToolParameters::find(testDefinitions, QStringLiteral("scale"))->getDescription(), QString());

    // The source stays next to the translation
    QCOMPARE(mode->getSourceTitle(), QStringLiteral("Mode"));
    QCOMPARE(mode->getSourceDescription(), QStringLiteral("What the tool does"));
    QCOMPARE(mode->getOptions().front().getSourceTitle(), QStringLiteral("Count pages"));
    QCOMPARE(mode->getOptions().front().getSourceDescription(), QStringLiteral("Counts the selected pages"));

    // Compress: the title of the panel, the rows of the presets and the note below What changes
    QCOMPARE(preset->getTitle(), QStringLiteral("[T] Preset"));
    QCOMPARE(targetDpi->getTitle(), QStringLiteral("[T] Downsample to"));
    QCOMPARE(preset->getOptions().front().getTitle(), QStringLiteral("[T] Smaller file"));
    QVERIFY(preset->getOptions().front().getDescription().startsWith(QStringLiteral("[T] Smaller file: images are reduced")));

    QVariantMap presetValues;
    presetValues.insert(QStringLiteral("preset"), QStringLiteral("balanced"));
    QVERIFY(pdf::PDFDocumentToolCompress::getPresetDescription(presetValues).startsWith(QStringLiteral("[T] Balanced: images are reduced to 200 dpi")));
    QCOMPARE(pdf::PDFDocumentToolCompress::getPresetDescription(presetValues), preset->getOptions()[1].getDescription());

    // The messages of the validation name the translated title
    QVariant normalized;
    const QString error = repeat->normalize(QStringLiteral("text"), &normalized);
    QCoreApplication::removeTranslator(&translator);
    QCOMPARE(error, QStringLiteral("[T] %1: the value must be a whole number.").arg(QStringLiteral("[T] Repeat")));

    // The translator is gone: the same objects give the source again
    QCOMPARE(mode->getTitle(), QStringLiteral("Mode"));
    QCOMPARE(mode->getOptions().front().getTitle(), QStringLiteral("Count pages"));
}

void DocumentToolTest::definitionOldFormRefused()
{
    // The compile-time half is above the class of the test (DocumentToolDefinitionAccepts, static_assert):
    // a translated QString never reaches a definition. A definition without the function tr of its
    // tool could not be translated: the registry refuses it as an invalid set.
    using Definition = pdf::PDFDocumentToolParameterDefinition;

    class NoTranslationTool : public pdf::PDFDocumentTool
    {
    public:
        QString getId() const override { return QStringLiteral("review.statistics"); }
        pdf::PDFDocumentToolParameterDefinitions getParameters() const override
        {
            return { Definition::createBool(nullptr, QStringLiteral("a"), "A", nullptr, false) };
        }
        pdf::PDFDocumentToolResult execute(const pdf::PDFDocumentToolContext&, const QVariantMap&, const pdf::PDFOperationControl*, pdf::PDFProgressSink*) const override
        {
            return pdf::PDFDocumentToolResult::createNothingToDo(QString());
        }
    };

    QString error;
    QVERIFY(Definition::createBool(pdftest::TestDocumentTool::tr, QStringLiteral("a"), "A", nullptr, false).isValid(&error));
    const NoTranslationTool tool;
    QVERIFY(!pdf::PDFDocumentToolParameters::isValid(tool.getParameters(), &error));
    QVERIFY2(error.contains(QStringLiteral("translating")), qPrintable(error));

    QCOMPARE(pdf::PDFDocumentToolRegistry::registerTool(std::make_shared<NoTranslationTool>()), pdf::PDFDocumentToolRegistration::InvalidParameters);
    QVERIFY(!pdf::PDFDocumentToolRegistry::getTool(tool.getId()));
}

void DocumentToolTest::validationHostile()
{
    pdftest::TestDocumentTool tool;
    const pdf::PDFDocumentToolParameterDefinitions definitions = tool.getParameters();
    auto errorsOf = [&definitions](const char* name, const QVariant& value)
    {
        QVariantMap values;
        values.insert(QString::fromLatin1(name), value);
        QVariantMap normalized;
        normalized.insert(QStringLiteral("stale"), 1);
        const std::vector<pdf::PDFDocumentToolParameterError> errors = pdf::PDFDocumentToolParameters::normalize(definitions, values, &normalized);
        if (!errors.empty() && !normalized.isEmpty())
        {
            return std::vector<pdf::PDFDocumentToolParameterError>({ { QStringLiteral("internal"), QStringLiteral("values kept after an error") } });
        }
        return errors;
    };

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    const QString megabyte(1024 * 1024, QLatin1Char('x'));
    const std::vector<std::pair<const char*, QVariant>> hostile =
    {
        { "repeat", nan }, { "repeat", infinity }, { "repeat", 1e300 }, { "repeat", -1e300 }, { "repeat", 9007199254740993.0 },
        { "repeat", QVariant(std::numeric_limits<quint64>::max()) }, { "repeat", QStringLiteral("5") }, { "repeat", QVariantList({ 5 }) },
        { "scale", nan }, { "scale", infinity }, { "scale", -infinity }, { "scale", 1e300 }, { "scale", QStringLiteral("1.0") }, { "scale", false },
        { "detailed", 0 }, { "detailed", QStringLiteral("false") }, { "detailed", QVariantMap() },
        { "title", megabyte }, { "title", 5 }, { "title", QByteArray("bytes") }, { "title", QString(QChar(0)) },
        { "title", QString(QChar(0xD800)) + QStringLiteral("x") }, { "title", QString(QChar(0xDC00)) },
        { "reportFile", megabyte }, { "reportFile", QStringLiteral("a\u0001b") }, { "reportFile", QStringLiteral("a\u0085b") },
        { "outputFolder", QStringLiteral("a\tb") }, { "fileName", QStringLiteral("a/b") }, { "fileName", megabyte },
        // Review RS6: device namespaces of Windows, bidirectional controls of a spoofed
        // name, a template leaving its folder by a drive, a stream or a name of dots
        { "reportFile", QStringLiteral("\\\\.\\PhysicalDrive0") }, { "reportFile", QStringLiteral("//?/C:/a.txt") }, { "outputFolder", QStringLiteral("\\??\\C:\\out") },
        { "outputFolder", QStringLiteral("\\\\?\\GLOBALROOT\\Device") }, { "reportFile", QStringLiteral("C:/report\u202Etxt.exe") }, { "outputFolder", QStringLiteral("C:/a\u2067b") },
        { "fileName", QStringLiteral("C:{name}.pdf") }, { "fileName", QStringLiteral("{name}.pdf:stream") }, { "fileName", QStringLiteral("..") },
        { "fileName", QStringLiteral(". .") }, { "fileName", QStringLiteral("{name}\u202E.pdf") },
        { "password", QString(2000, QLatin1Char('p')) }, { "password", 1234 },
        { "mode", QString(10000, QLatin1Char('m')) }, { "mode", QStringLiteral("count ") }, { "mode", 1 },
        { "color", QStringLiteral("#12345") }, { "color", QStringLiteral("#1234567") }, { "color", QStringLiteral("#12345g") }, { "color", 0xFF0000 },
        { "pages", QStringLiteral("0") }, { "pages", QStringLiteral("-5-") }, { "pages", QStringLiteral("1-2-3") }, { "pages", QStringLiteral("99999999999") },
        { "pages", QString(5000, QLatin1Char('1')) }, { "pages", QStringLiteral("a") }, { "pages", 3 }, { "pages", QVariantList() },
    };

    for (const auto& item : hostile)
    {
        const std::vector<pdf::PDFDocumentToolParameterError> errors = errorsOf(item.first, item.second);
        QVERIFY2(errors.size() == 1, item.first);
        QCOMPARE(errors.front().parameter, QString::fromLatin1(item.first));
        QVERIFY(!errors.front().message.isEmpty());

        // The message never repeats a long untrusted value
        QVERIFY2(errors.front().message.size() < 200, qPrintable(errors.front().message.left(300)));
    }

    // Untrusted text in a message is sanitized and bounded
    const std::vector<pdf::PDFDocumentToolParameterError> modeErrors = errorsOf("mode", QStringLiteral("\u202Eevil\u0007\u2028text that is long enough to be elided in the message"));
    QCOMPARE(modeErrors.size(), size_t(1));
    QVERIFY(!modeErrors.front().message.contains(QChar(0x202E)));
    QVERIFY(!modeErrors.front().message.contains(QChar(0x0007)));
    QVERIFY(!modeErrors.front().message.contains(QChar(0x2028)));
    QVERIFY(modeErrors.front().message.contains(QChar(0x2026)));
    QCOMPARE(pdf::PDFDocumentToolParameterDefinition::sanitizeForMessage(QStringLiteral("abc"), 0), QString(QChar(0x2026)));
    QCOMPARE(pdf::PDFDocumentToolParameterDefinition::sanitizeForMessage(QStringLiteral("abc"), 3), QStringLiteral("abc"));
    QCOMPARE(pdf::PDFDocumentToolParameterDefinition::sanitizeForMessage(QStringLiteral("abcdef"), 3), QStringLiteral("ab\u2026"));

    // Unknown keys (bounded number of errors), too many keys, null of JSON = missing
    QVariantMap unknown;
    for (int i = 0; i < 100; ++i)
    {
        unknown.insert(QStringLiteral("unknown%1").arg(i), i);
    }
    QVariantMap normalized;
    const std::vector<pdf::PDFDocumentToolParameterError> unknownErrors = pdf::PDFDocumentToolParameters::normalize(definitions, unknown, &normalized);
    QCOMPARE(unknownErrors.size(), size_t(16));
    QVERIFY(normalized.isEmpty());

    QVariantMap tooMany;
    for (int i = 0; i < 300; ++i)
    {
        tooMany.insert(QStringLiteral("k%1").arg(i), i);
    }
    QCOMPARE(pdf::PDFDocumentToolParameters::normalize(definitions, tooMany, &normalized).size(), size_t(1));

    QJsonObject jsonTooMany;
    for (int i = 0; i < 300; ++i)
    {
        jsonTooMany.insert(QStringLiteral("k%1").arg(i), i);
    }
    normalized.insert(QStringLiteral("stale"), 1);
    QCOMPARE(pdf::PDFDocumentToolParameters::normalize(definitions, jsonTooMany, &normalized).size(), size_t(1));
    QVERIFY(normalized.isEmpty());

    // JSON from a client: integers, doubles, null and nested objects
    const QByteArray json = R"({ "repeat": 4, "scale": 2.5, "detailed": null, "pages": { "pages": "1-2", "filters": [ "odd" ] }, "color": "#00ff00" })";
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(definitions, QJsonDocument::fromJson(json).object(), &normalized).empty());
    QCOMPARE(normalized.value(QStringLiteral("repeat")), QVariant(qint64(4)));
    QCOMPARE(normalized.value(QStringLiteral("detailed")), QVariant(false));
    QCOMPARE(normalized.value(QStringLiteral("color")), QVariant(QColor(0, 255, 0)));

    const QByteArray hostileJson = R"({ "repeat": 1e300, "pages": { "pages": { "nested": [ [ [ ] ] ] } }, "mode": [ "count" ] })";
    QCOMPARE(pdf::PDFDocumentToolParameters::normalize(definitions, QJsonDocument::fromJson(hostileJson).object(), &normalized).size(), size_t(3));

    // Random values of random types never crash and never pass a wrong type
    QRandomGenerator random(20261026);
    for (int i = 0; i < 2000; ++i)
    {
        const pdf::PDFDocumentToolParameterDefinition& definition = definitions[random.bounded(int(definitions.size()))];
        QVariant value;
        switch (random.bounded(6))
        {
            case 0: value = random.generateDouble() * std::pow(10.0, random.bounded(-5, 30)); break;
            case 1: value = qint64(random.generate64()); break;
            case 2: value = bool(random.bounded(2)); break;
            case 3:
            {
                QString text;
                const int length = random.bounded(64);
                for (int j = 0; j < length; ++j)
                {
                    text += QChar(char16_t(random.bounded(0x10000)));
                }
                value = text;
                break;
            }
            case 4: value = QVariantList({ random.bounded(10) }); break;
            default: value = QVariant(); break;
        }

        QVariant result;
        if (definition.normalize(value, &result).isEmpty())
        {
            QVariant again;
            QVERIFY(definition.normalize(result, &again).isEmpty());
            QCOMPARE(again, result);
        }
    }

}

void DocumentToolTest::validationTranslated()
{
    DocumentToolTestTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));

    pdftest::TestDocumentTool tool;
    const pdf::PDFDocumentToolParameterDefinitions definitions = tool.getParameters();
    QVariantMap values;
    values.insert(QStringLiteral("repeat"), QStringLiteral("x"));
    values.insert(QStringLiteral("pages"), QStringLiteral("0"));
    values.insert(QStringLiteral("whatever"), 1);
    QVariantMap normalized;
    const std::vector<pdf::PDFDocumentToolParameterError> errors = pdf::PDFDocumentToolParameters::normalize(definitions, values, &normalized);
    QCOMPARE(errors.size(), size_t(3));
    for (const pdf::PDFDocumentToolParameterError& error : errors)
    {
        QVERIFY2(error.message.startsWith(QStringLiteral("[T] ")), qPrintable(error.message));
    }

    // The checked run translates its own messages too
    const pdf::PDFDocumentToolResult result = tool.run(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY2(result.message.startsWith(QStringLiteral("[T] ")), qPrintable(result.message));

    QVERIFY(QCoreApplication::removeTranslator(&translator));
}

void DocumentToolTest::storageValues()
{
    pdftest::TestDocumentTool tool;
    const pdf::PDFDocumentToolParameterDefinitions definitions = tool.getParameters();

    // Every stored type survives the round trip through the storage values
    QVariantMap values;
    values.insert(QStringLiteral("pages"), QStringLiteral("2-3"));
    values.insert(QStringLiteral("mode"), QStringLiteral("title"));
    values.insert(QStringLiteral("detailed"), true);
    values.insert(QStringLiteral("repeat"), 9);
    values.insert(QStringLiteral("scale"), 0.5);
    values.insert(QStringLiteral("title"), QStringLiteral("Title é中"));
    values.insert(QStringLiteral("color"), QStringLiteral("#102030"));
    values.insert(QStringLiteral("reportFile"), QStringLiteral("C:/a.txt"));
    values.insert(QStringLiteral("outputFolder"), QStringLiteral("C:/out"));
    values.insert(QStringLiteral("fileName"), QStringLiteral("{name}.txt"));
    values.insert(QStringLiteral("password"), QStringLiteral("secret"));
    QVariantMap normalized;
    QVERIFY(pdf::PDFDocumentToolParameters::normalize(definitions, values, &normalized).empty());

    for (const pdf::PDFDocumentToolParameterDefinition& definition : definitions)
    {
        const QVariant stored = definition.toStorageValue(normalized.value(definition.getName()));
        if (!definition.isStored())
        {
            QVERIFY(!stored.isValid());
            QVERIFY(!definition.fromStorageValue(QStringLiteral("secret")));
            continue;
        }

        // The database gives integers as qint64
        const QVariant fromDatabase = stored.typeId() == QMetaType::LongLong ? QVariant(stored.toLongLong()) : stored;
        const std::optional<QVariant> restored = definition.fromStorageValue(fromDatabase);
        QVERIFY2(restored.has_value(), qPrintable(definition.getName()));
        QCOMPARE(*restored, normalized.value(definition.getName()));
    }

    // Hostile stored values are refused (the repository uses the default)
    auto find = [&definitions](const char* name) -> const pdf::PDFDocumentToolParameterDefinition&
    {
        return *pdf::PDFDocumentToolParameters::find(definitions, QString::fromLatin1(name));
    };
    QVERIFY(!find("detailed").fromStorageValue(qint64(2)));
    QVERIFY(!find("detailed").fromStorageValue(QStringLiteral("1")));
    QVERIFY(!find("repeat").fromStorageValue(qint64(1000)));
    QVERIFY(!find("repeat").fromStorageValue(1.0));
    QVERIFY(!find("scale").fromStorageValue(QStringLiteral("1")));
    QVERIFY(!find("scale").fromStorageValue(1e10));
    QCOMPARE(*find("scale").fromStorageValue(qint64(2)), QVariant(2.0));
    QVERIFY(!find("mode").fromStorageValue(QStringLiteral("unknown")));
    QVERIFY(!find("title").fromStorageValue(qint64(1)));
    QVERIFY(!find("color").fromStorageValue(QStringLiteral("blue")));
    QVERIFY(!find("pages").fromStorageValue(QStringLiteral("{")));
    QVERIFY(!find("pages").fromStorageValue(QStringLiteral("[1]")));
    QVERIFY(!find("pages").fromStorageValue(QStringLiteral("{\"pages\":\"0\"}")));
    QVERIFY(!find("pages").fromStorageValue(QString(20000, QLatin1Char(' '))));
    QVERIFY(!find("pages").fromStorageValue(qint64(1)));
    QVERIFY(!find("title").fromStorageValue(QVariant()));
    QVERIFY(!find("title").fromStorageValue(QVariant::fromValue(nullptr)));

}

void DocumentToolTest::resultModel()
{
    using Result = pdf::PDFDocumentToolResult;
    using Status = pdf::PDFDocumentToolResultStatus;

    QCOMPARE(Result().status, Status::Success);
    QVERIFY(Result().isSuccess());
    QVERIFY(Result().isUse());

    const Result failed = Result::createFailed(QStringLiteral("Broken"));
    QCOMPARE(failed.status, Status::Failed);
    QCOMPARE(failed.message, QStringLiteral("Broken"));
    QVERIFY(!failed.isUse());

    const Result stopped = Result::createStopped();
    QCOMPARE(stopped.status, Status::Stopped);
    QVERIFY(!stopped.isUse());
    QVERIFY(!stopped.message.isEmpty());

    const Result nothing = Result::createNothingToDo(QStringLiteral("File cannot be reduced"));
    QCOMPARE(nothing.status, Status::NothingToDo);
    QVERIFY(nothing.isUse());
    QVERIFY(!nothing.isSuccess());

    QCOMPARE(Result::getStatusName(Status::Success), QStringLiteral("success"));
    QCOMPARE(Result::getStatusName(Status::Stopped), QStringLiteral("stopped"));
    QCOMPARE(Result::getStatusName(Status::Failed), QStringLiteral("failed"));
    QCOMPARE(Result::getStatusName(Status::NothingToDo), QStringLiteral("nothing-to-do"));
    QCOMPARE(Result::getStatusName(Status(99)), QString());

    // Structured content of MCP
    Result result;
    result.message = QStringLiteral("Done");
    pdf::PDFDocumentToolOutputDocument changed;
    changed.document = DocumentToolTestHelper::createDocument({ QSizeF(100, 100), QSizeF(100, 100) });
    changed.flags = pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::PageContents) | pdf::PDFModifiedDocument::Annotation;
    changed.suggestedFileName = QStringLiteral("out.pdf");
    result.documents.push_back(changed);
    pdf::PDFDocumentToolOutputDocument created;
    created.kind = pdf::PDFDocumentToolOutputDocument::Kind::New;
    created.flags = pdf::PDFModifiedDocument::ModificationFlags(0x1FF);
    result.documents.push_back(created);
    result.writtenFiles << QStringLiteral("/tmp/a.png");
    result.facts.push_back({ QStringLiteral("fileSize"), QStringLiteral("File size"), QStringLiteral("24.8 MB → 6.1 MB") });
    for (int state = 0; state < 5; ++state)
    {
        result.steps.push_back({ QStringLiteral("check"), QStringLiteral("Step %1").arg(state), pdf::PDFDocumentToolStep::State(state) });
    }
    result.data.insert(QStringLiteral("ratio"), 0.25);

    const QJsonObject json = result.toJson();
    QCOMPARE(json.value(QStringLiteral("status")).toString(), QStringLiteral("success"));
    QCOMPARE(json.value(QStringLiteral("message")).toString(), QStringLiteral("Done"));
    const QJsonArray documents = json.value(QStringLiteral("documents")).toArray();
    QCOMPARE(documents.size(), 2);
    QCOMPARE(documents[0].toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("changed"));
    QCOMPARE(documents[0].toObject().value(QStringLiteral("inputIndex")).toInt(), 0);
    QCOMPARE(documents[0].toObject().value(QStringLiteral("pageCount")).toInt(), 2);
    QCOMPARE(documents[0].toObject().value(QStringLiteral("flags")).toArray(), QJsonArray({ QStringLiteral("pageContents"), QStringLiteral("annotation") }));
    QCOMPARE(documents[0].toObject().value(QStringLiteral("suggestedFileName")).toString(), QStringLiteral("out.pdf"));
    QCOMPARE(documents[1].toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("new"));
    QVERIFY(!documents[1].toObject().contains(QStringLiteral("inputIndex")));
    QCOMPARE(documents[1].toObject().value(QStringLiteral("pageCount")).toInt(), 0);
    QCOMPARE(documents[1].toObject().value(QStringLiteral("flags")).toArray().size(), 9);
    QCOMPARE(json.value(QStringLiteral("files")).toArray(), QJsonArray({ QStringLiteral("/tmp/a.png") }));
    QCOMPARE(json.value(QStringLiteral("facts")).toArray().first().toObject().value(QStringLiteral("value")).toString(), QStringLiteral("24.8 MB → 6.1 MB"));
    const QJsonArray steps = json.value(QStringLiteral("steps")).toArray();
    QCOMPARE(steps.size(), 5);
    QCOMPARE(steps[0].toObject().value(QStringLiteral("state")).toString(), QStringLiteral("done"));
    QCOMPARE(steps[1].toObject().value(QStringLiteral("state")).toString(), QStringLiteral("warning"));
    QCOMPARE(steps[2].toObject().value(QStringLiteral("state")).toString(), QStringLiteral("failed"));
    QCOMPARE(steps[3].toObject().value(QStringLiteral("state")).toString(), QStringLiteral("skipped"));
    QCOMPARE(steps[4].toObject().value(QStringLiteral("state")).toString(), QString());
    QCOMPARE(json.value(QStringLiteral("data")).toObject().value(QStringLiteral("ratio")).toDouble(), 0.25);
    QVERIFY(!Result::createFailed(QString()).toJson().contains(QStringLiteral("message")));
}

void DocumentToolTest::registryRules()
{
    using Registry = pdf::PDFDocumentToolRegistry;
    using Registration = pdf::PDFDocumentToolRegistration;

    QVERIFY(Registry::getImplementedTools().isEmpty());
    QCOMPARE(Registry::registerTool(nullptr), Registration::NullTool);
    QCOMPARE(Registry::registerTool(std::make_shared<UnknownTool>(QStringLiteral("review.unknown"))), Registration::UnknownTool);
    QCOMPARE(Registry::registerTool(std::make_shared<UnknownTool>(QString(100000, QLatin1Char('a')))), Registration::UnknownTool);
    QCOMPARE(Registry::registerTool(std::make_shared<UnknownTool>(QStringLiteral("Review.Statistics"))), Registration::UnknownTool);
    QCOMPARE(Registry::registerTool(std::make_shared<InvalidParametersTool>()), Registration::InvalidParameters);

    std::shared_ptr<pdftest::TestDocumentTool> tool = std::make_shared<pdftest::TestDocumentTool>();
    QCOMPARE(Registry::registerTool(tool), Registration::Registered);
    QCOMPARE(Registry::registerTool(std::make_shared<pdftest::TestDocumentTool>()), Registration::Duplicate);
    QCOMPARE(Registry::registerTool(std::make_shared<InconsistentTool>()), Registration::Registered);

    // Catalog order, lookups, hostile ids
    QCOMPARE(Registry::getImplementedTools(), QStringList({ QStringLiteral("convert.blank"), QStringLiteral("review.statistics") }));
    QCOMPARE(Registry::getTool(u"review.statistics").get(), tool.get());
    QVERIFY(Registry::isImplemented(u"review.statistics"));
    QVERIFY(!Registry::isImplemented(u"optimize.compress"));
    QVERIFY(!Registry::getTool(u""));
    QVERIFY(!Registry::getTool(QString(1000000, QLatin1Char('x'))));
    QVERIFY(!Registry::isImplemented(QString(QStringLiteral("review.statistics") + QChar(0))));

    // A tool held by a caller survives its removal
    std::weak_ptr<const pdf::PDFDocumentTool> weak = Registry::getTool(u"convert.blank");
    std::shared_ptr<const pdf::PDFDocumentTool> held = weak.lock();
    QVERIFY(Registry::unregisterTool(u"convert.blank"));
    QVERIFY(!Registry::unregisterTool(u"convert.blank"));
    QVERIFY(!Registry::unregisterTool(u"unknown.tool"));
    QVERIFY(!weak.expired());
    QCOMPARE(held->getId(), QStringLiteral("convert.blank"));
    held.reset();
    QVERIFY(weak.expired());

    // The checked run of a tool, whose result does not fit its context
    const pdf::PDFDocumentToolResult inconsistent = InconsistentTool().run(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr, nullptr);
    QCOMPARE(inconsistent.status, pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(InconsistentTool(true).run(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr, nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);

    // A tool of an unknown id cannot run
    QCOMPARE(UnknownTool(QStringLiteral("x.y")).run(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr, nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(InvalidParametersTool().run(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr, nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(InvalidParametersTool().runPreview(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);

    Registry::clearForTests();
    QVERIFY(Registry::getImplementedTools().isEmpty());
    QVERIFY(!Registry::getTool(u"review.statistics"));
}

void DocumentToolTest::registryThreads()
{
    using Registry = pdf::PDFDocumentToolRegistry;

    // 8 threads read while the main thread registers and removes the tools
    std::atomic<bool> stop = false;
    std::atomic<int> found = 0;
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
    {
        threads.emplace_back([&stop, &found]()
        {
            while (!stop.load())
            {
                std::shared_ptr<const pdf::PDFDocumentTool> tool = Registry::getTool(u"review.statistics");
                if (tool)
                {
                    // The tool is usable while held
                    if (tool->getId() == QLatin1String("review.statistics") && tool->getParameters().size() == 11)
                    {
                        ++found;
                    }
                }
                const QStringList implemented = Registry::getImplementedTools();
                if (implemented.size() > 2)
                {
                    found = -1000000;
                }
                Q_UNUSED(Registry::isImplemented(u"convert.blank"));
            }
        });
    }

    for (int i = 0; i < 2000; ++i)
    {
        Registry::registerTool(std::make_shared<pdftest::TestDocumentTool>());
        Registry::registerTool(std::make_shared<InconsistentTool>());
        Registry::unregisterTool(u"review.statistics");
        if (i % 3 == 0)
        {
            Registry::clearForTests();
        }
    }
    Registry::clearForTests();
    Registry::registerTool(std::make_shared<pdftest::TestDocumentTool>());

    // Let the readers see the final state (valgrind runs the threads one after another:
    // the limit honors PDF4QT_TEST_TIMEOUT_FACTOR)
    const qint64 timeLimit = qint64(30000) * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    QElapsedTimer timer;
    timer.start();
    while (found.load() <= 0 && timer.elapsed() < timeLimit)
    {
        QThread::yieldCurrentThread();
    }

    stop = true;
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    QVERIFY(found.load() > 0);
    QCOMPARE(Registry::getImplementedTools(), QStringList({ QStringLiteral("review.statistics") }));
}

void DocumentToolTest::testToolExecute()
{
    using Status = pdf::PDFDocumentToolResultStatus;

    pdftest::TestDocumentTool tool;
    QVERIFY(tool.getInfo());
    QCOMPARE(tool.getInfo()->getId(), QStringLiteral("review.statistics"));
    QCOMPARE(tool.getInfo()->getResultKind(), pdf::PDFDocumentToolResultKind::Analysis);

    const pdf::PDFDocumentPointer document = DocumentToolTestHelper::createMixedDocument();
    const pdf::PDFDocumentToolContext context = DocumentToolTestHelper::createContext(document);

    // Count all pages with the defaults
    pdf::PDFDocumentToolResult result = tool.run(context, QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, Status::Success);
    QCOMPARE(result.data.value(QStringLiteral("selectedPages")).toInt(), 5);
    QCOMPARE(result.data.value(QStringLiteral("pageCount")).toInt(), 5);
    QCOMPARE(result.facts.size(), size_t(1));
    QCOMPARE(result.facts.front().value, QStringLiteral("5"));
    QVERIFY(result.documents.empty());

    // A page selection with filters, repeated passes, the page numbers
    QVariantMap pages;
    pages.insert(QStringLiteral("pages"), QStringLiteral("2-5"));
    pages.insert(QStringLiteral("filters"), QVariantList({ QStringLiteral("even") }));
    QVariantMap parameters;
    parameters.insert(QStringLiteral("pages"), pages);
    parameters.insert(QStringLiteral("repeat"), 3);
    parameters.insert(QStringLiteral("detailed"), true);

    pdf::PDFProgress progress(nullptr);
    QSignalSpy started(&progress, &pdf::PDFProgress::progressStarted);
    QSignalSpy steps(&progress, &pdf::PDFProgress::progressStep);
    QSignalSpy finished(&progress, &pdf::PDFProgress::progressFinished);
    result = tool.run(context, parameters, nullptr, &progress);
    QCOMPARE(result.status, Status::Success);
    QCOMPARE(result.data.value(QStringLiteral("counted")).toInt(), 6);
    QCOMPARE(result.data.value(QStringLiteral("pages")).toArray(), QJsonArray({ 2, 4 }));
    QCOMPARE(started.size(), 1);
    QCOMPARE(finished.size(), 1);
    QVERIFY(!steps.isEmpty());
    QCOMPARE(steps.last().value(0).toInt(), 100);

    // Copy only: the new version is a separate document, the input is unchanged
    parameters.clear();
    parameters.insert(QStringLiteral("mode"), QStringLiteral("title"));
    parameters.insert(QStringLiteral("title"), QStringLiteral("Changed"));
    result = tool.run(context, parameters, nullptr, nullptr);
    QCOMPARE(result.status, Status::Success);
    QCOMPARE(result.documents.size(), size_t(1));
    QVERIFY(result.documents.front().document != document);
    QCOMPARE(result.documents.front().document->getInfo()->title, QStringLiteral("Changed"));
    QCOMPARE(document->getInfo()->title, QStringLiteral("Original"));
    QCOMPARE(context.getDocument(), document.data());
    QCOMPARE(result.toJson().value(QStringLiteral("documents")).toArray().first().toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("changed"));

    // NothingToDo, Failed, an exception
    parameters.insert(QStringLiteral("mode"), QStringLiteral("nothing"));
    QCOMPARE(tool.run(context, parameters, nullptr, nullptr).status, Status::NothingToDo);
    parameters.insert(QStringLiteral("mode"), QStringLiteral("fail"));
    QCOMPARE(tool.run(context, parameters, nullptr, nullptr).message, QStringLiteral("Failed on purpose"));
    parameters.insert(QStringLiteral("mode"), QStringLiteral("throw"));
    result = tool.run(context, parameters, nullptr, nullptr);
    QCOMPARE(result.status, Status::Failed);
    QCOMPARE(result.message, QStringLiteral("Thrown on purpose"));
    parameters.insert(QStringLiteral("mode"), QStringLiteral("throw-std"));
    result = tool.run(context, parameters, nullptr, nullptr);
    QCOMPARE(result.status, Status::Failed);
    QVERIFY(result.message.contains(QStringLiteral("unexpected")));

    // A selection outside of the document fails in the tool
    parameters.clear();
    parameters.insert(QStringLiteral("pages"), QStringLiteral("7-9"));
    result = tool.run(context, parameters, nullptr, nullptr);
    QCOMPARE(result.status, Status::Failed);
    QVERIFY(!result.message.isEmpty());

    // Invalid parameters and contexts never reach execute
    const int executeCount = tool.getExecuteCount();
    parameters.clear();
    parameters.insert(QStringLiteral("repeat"), 1000);
    parameters.insert(QStringLiteral("bogus"), true);
    result = tool.run(context, parameters, nullptr, nullptr);
    QCOMPARE(result.status, Status::Failed);
    QCOMPARE(result.data.value(QStringLiteral("errors")).toArray().size(), 2);
    QCOMPARE(result.message.count(QLatin1Char('\n')), 1);

    pdf::PDFDocumentToolContext twoDocuments = context;
    twoDocuments.documents.push_back(twoDocuments.documents.front());
    QCOMPARE(tool.run(twoDocuments, QVariantMap(), nullptr, nullptr).status, Status::Failed);
    QCOMPARE(tool.run(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr, nullptr).status, Status::Failed);
    pdf::PDFDocumentToolContext nullDocument;
    nullDocument.documents.push_back(pdf::PDFDocumentToolInputDocument());
    const std::vector<pdf::PDFDocumentToolParameterError> errors = tool.validate(nullDocument, QVariantMap());
    QCOMPARE(errors.size(), size_t(1));
    QCOMPARE(tool.getExecuteCount(), executeCount);

    // Input kinds of other tools: none needs nothing, multiple needs at least one
    InconsistentTool blank;
    QVERIFY(blank.validate(pdf::PDFDocumentToolContext(), QVariantMap()).empty());
    QVERIFY(blank.validate(twoDocuments, QVariantMap()).empty());
    UnknownTool merge(QStringLiteral("pages.merge"));
    QCOMPARE(merge.validate(pdf::PDFDocumentToolContext(), QVariantMap()).size(), size_t(1));
    QVERIFY(merge.validate(twoDocuments, QVariantMap()).empty());

    // execute is reentrant: 8 threads run the same instance at once
    std::vector<std::thread> threads;
    std::atomic<int> successes = 0;
    for (int i = 0; i < 8; ++i)
    {
        threads.emplace_back([&tool, &context, &successes]()
        {
            for (int j = 0; j < 20; ++j)
            {
                QVariantMap threadParameters;
                threadParameters.insert(QStringLiteral("repeat"), 5);
                if (tool.run(context, threadParameters, nullptr, nullptr).data.value(QStringLiteral("counted")).toInt() == 25)
                {
                    ++successes;
                }
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    QCOMPARE(successes.load(), 160);
}

void DocumentToolTest::testToolCancellation()
{
    using Status = pdf::PDFDocumentToolResultStatus;

    pdftest::TestDocumentTool tool;
    const pdf::PDFDocumentToolContext context = DocumentToolTestHelper::createContext(DocumentToolTestHelper::createMixedDocument());

    // Canceled before the run: execute is not called
    pdftest::TestOperationControl canceled(0);
    const int executeCount = tool.getExecuteCount();
    QCOMPARE(tool.run(context, QVariantMap(), &canceled, nullptr).status, Status::Stopped);
    QCOMPARE(tool.getExecuteCount(), executeCount);
    QCOMPARE(tool.runPreview(context, QVariantMap(), &canceled).status, Status::Stopped);

    // Canceled during the run (at the third page of the first pass): Stopped, no facts
    pdftest::TestOperationControl during(3);
    QVariantMap parameters;
    parameters.insert(QStringLiteral("repeat"), 100);
    const pdf::PDFDocumentToolResult result = tool.run(context, parameters, &during, nullptr);
    QCOMPARE(result.status, Status::Stopped);
    QVERIFY(result.facts.empty());
    QCOMPARE(tool.getExecuteCount(), executeCount + 1);
    QVERIFY(during.getQuestionCount() < 10);

    // A result of a run canceled after its last page is not used either
    pdftest::TestOperationControl late(6);
    QCOMPARE(tool.run(context, QVariantMap(), &late, nullptr).status, Status::Stopped);

    // A failure stays a failure
    pdftest::TestOperationControl lateFail(1);
    parameters.clear();
    parameters.insert(QStringLiteral("mode"), QStringLiteral("fail"));
    QCOMPARE(tool.run(context, parameters, &lateFail, nullptr).status, Status::Failed);

    // A control, which never cancels
    pdftest::TestOperationControl never(-1);
    QCOMPARE(tool.run(context, QVariantMap(), &never, nullptr).status, Status::Success);
}

void DocumentToolTest::testToolPreview()
{
    pdftest::TestDocumentTool tool;
    QVERIFY(tool.hasPreview());
    const pdf::PDFDocumentToolContext context = DocumentToolTestHelper::createContext(DocumentToolTestHelper::createMixedDocument());
    const pdf::PDFDocumentToolResult preview = tool.runPreview(context, QVariantMap(), nullptr);
    QCOMPARE(preview.status, pdf::PDFDocumentToolResultStatus::Success);
    QCOMPARE(preview.facts.size(), size_t(1));
    QCOMPARE(preview.facts.front().value, QStringLiteral("5"));

    // Invalid parameters fail the preview too; the base class has no preview
    QVariantMap parameters;
    parameters.insert(QStringLiteral("color"), QStringLiteral("blue"));
    QCOMPARE(tool.runPreview(context, parameters, nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);

    // Exceptions of the preview are failures
    for (const char* mode : { "throw", "throw-std" })
    {
        QVariantMap throwing;
        throwing.insert(QStringLiteral("mode"), QString::fromLatin1(mode));
        const pdf::PDFDocumentToolResult failed = tool.runPreview(context, throwing, nullptr);
        QCOMPARE(failed.status, pdf::PDFDocumentToolResultStatus::Failed);
        QVERIFY(!failed.message.isEmpty());
    }

    // A preview canceled while it was computed is not used
    pdftest::TestOperationControl late(1);
    QCOMPARE(tool.runPreview(context, QVariantMap(), &late).status, pdf::PDFDocumentToolResultStatus::Stopped);
    InconsistentTool blank;
    QVERIFY(!blank.hasPreview());
    const pdf::PDFDocumentToolResult empty = blank.runPreview(pdf::PDFDocumentToolContext(), QVariantMap(), nullptr);
    QCOMPARE(empty.status, pdf::PDFDocumentToolResultStatus::Success);
    QVERIFY(empty.facts.empty());
    QVERIFY(empty.documents.empty());
}

QTEST_GUILESS_MAIN(DocumentToolTest)

#include "tst_documenttooltest.moc"
