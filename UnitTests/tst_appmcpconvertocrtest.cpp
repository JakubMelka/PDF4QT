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

// Recognize Text for an assistant: the action ocr of the MCP tool "convert" (stage O7; the contract and its numbers:
// pdfappmcpocraction.h). The skeleton of K13: the schemas, the arguments, the values of "result", the answer "not
// built". The package MCP adds the rows of the gates (B), of the run (H), of the question (Q) and of the result (R) and
// replaces notBuiltAnswer and notOfferedUntilBuilt. No row downloads anything.

#include "appmcpfixture.h"

#include "pdfappbuiltintools.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappmcpcatalogtools.h"
#include "pdfappmcphost.h"
#include "pdfappmcpocraction.h"
#include "pdfappmcppermissions.h"
#include "pdfappmcptoolhandler.h"

#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfmcpcall.h"
#include "pdfmcpschema.h"
#include "pdfocrheadlessrun.h"

#include <QApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QtTest>

#include <memory>
#include <numeric>
#include <optional>
#include <vector>

using Action = pdf::PDFAppMcpOcrAction;
using Mode = pdf::PDFAppMcpToolResultMode;
using Mixed = pdf::PDFOCRRunPolicy::MixedPages;

/// Helpers of the rows
class AppMcpConvertOcrHelper
{
public:
    AppMcpConvertOcrHelper() = delete;

    /// The indices first, first + 1, ... of count pages
    static std::vector<pdf::PDFInteger> pages(pdf::PDFInteger first, int count)
    {
        std::vector<pdf::PDFInteger> indices(size_t(count), 0);
        std::iota(indices.begin(), indices.end(), first);
        return indices;
    }

    /// The error of the arguments, empty when they are valid
    static QString error(const QJsonObject& arguments, Mode mode, pdf::PDFInteger pageCount)
    {
        QString text;
        return Action::readArguments(arguments, mode, pageCount, &text) ? QString() : text;
    }

    /// A document of two empty pages, opened in a tab, ready; nullptr on a failure
    static pdf::PDFAppDocumentTab* open(pdftest::AppMcpFixture& fixture)
    {
        pdf::PDFDocumentBuilder builder;
        builder.appendPage(QRectF(0, 0, 200, 200));
        builder.appendPage(QRectF(0, 0, 200, 200));
        pdf::PDFDocument document = builder.build();
        const QString path = fixture.path(QStringLiteral("scan.pdf"));
        pdf::PDFAppDocumentTab* tab = pdftest::AppDocumentSamples::write(document, path) ? fixture.open(path) : nullptr;
        if (!tab || !QTest::qWaitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }, 15000 * pdftest::AppDocumentFixture::getTimeoutFactor()))
        {
            return nullptr;
        }
        pdftest::AppDocumentFixture::settle();
        return tab;
    }

    /// Calls the handler of the tools of the catalog directly: the host refuses the action, which is not offered yet
    static std::optional<pdf::PDFMcpCallResult> callHandler(pdftest::AppMcpFixture& fixture, const QString& result, const QJsonObject& actionArguments)
    {
        pdf::PDFAppMcpToolInvocation invocation;
        invocation.host = fixture.host();
        invocation.toolName = QStringLiteral("convert");
        invocation.actionName = QStringLiteral("ocr");
        invocation.actionArguments = actionArguments;
        invocation.arguments = QJsonObject{ { QStringLiteral("action"), QStringLiteral("ocr") }, { QStringLiteral("ocr"), actionArguments } };
        if (!result.isEmpty())
        {
            invocation.arguments.insert(QStringLiteral("result"), result);
        }
        if (result == QStringLiteral("save_copy"))
        {
            invocation.arguments.insert(QStringLiteral("path"), fixture.path(QStringLiteral("copy.pdf")));
        }
        invocation.call = pdf::PDFMcpCall::create(fixture.createRequest(QStringLiteral("convert"), invocation.arguments));

        const std::unique_ptr<pdf::PDFAppMcpToolHandler> handler = pdf::PDFAppMcpCatalogTools::createHandler();
        handler->handle(invocation);
        return pdftest::AppMcpFixture::waitResult(invocation.call);
    }
};

class AppMcpConvertOcrTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    // A: the schemas and the arguments
    void inputSchema();
    void outputSchema();
    void argumentsDefaults();
    void argumentsRead();
    void pagesOfTheResults();
    void argumentsRefused_data();
    void argumentsRefused();
    void resultValuesAndPermission();

    // The skeleton (replaced by the package MCP)
    void notBuiltAnswer_data();
    void notBuiltAnswer();
    void argumentsCheckedByTheCall();
    void notOfferedUntilBuilt();
    void preparedResultNotBuilt();
};

void AppMcpConvertOcrTest::initTestCase()
{
    pdf::PDFAppBuiltinTools::registerAll();
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(QStringLiteral("convert.ocr")));
}

void AppMcpConvertOcrTest::inputSchema()
{
    // A1 - A8: exactly these arguments, none required, closed; the values of the choices and the defaults
    const pdf::PDFAppMcpActionSpec action = Action::createActionSpec();
    QCOMPARE(action.name, QStringLiteral("ocr"));
    QVERIFY(action.usesDocument);
    QVERIFY(action.usesResult);

    QStringList names;
    for (const auto& property : action.input.getProperties())
    {
        names << property.first;
    }
    QCOMPARE(names, QStringList({ QStringLiteral("pages"), QStringLiteral("languages"), QStringLiteral("profile"), QStringLiteral("existingText"), QStringLiteral("reduceLargePages"),
                                  QStringLiteral("allowFailedPages"), QStringLiteral("compression"), QStringLiteral("maxCharacters") }));
    QVERIFY(action.input.getRequired().isEmpty());

    const QJsonObject properties = action.input.toQJson().value(QStringLiteral("properties")).toObject();
    QCOMPARE(action.input.findProperty(QStringLiteral("profile"))->getEnum(), QStringList({ QStringLiteral("fast"), QStringLiteral("standard"), QStringLiteral("best") }));
    QCOMPARE(action.input.findProperty(QStringLiteral("existingText"))->getEnum(), QStringList({ QStringLiteral("skip"), QStringLiteral("mask"), QStringLiteral("recognize") }));
    QCOMPARE(properties.value(QStringLiteral("existingText")).toObject().value(QStringLiteral("default")).toString(), QStringLiteral("skip"));
    QCOMPARE(properties.value(QStringLiteral("allowFailedPages")).toObject().value(QStringLiteral("default")), QJsonValue(false));
    QCOMPARE(properties.value(QStringLiteral("languages")).toObject().value(QStringLiteral("maxItems")).toInt(), 32);
    QCOMPARE(properties.value(QStringLiteral("maxCharacters")).toObject().value(QStringLiteral("minimum")).toInt(), 1000);
    QCOMPARE(properties.value(QStringLiteral("maxCharacters")).toObject().value(QStringLiteral("maximum")).toInt(), 1000000);
    QCOMPARE(properties.value(QStringLiteral("maxCharacters")).toObject().value(QStringLiteral("default")).toInt(), 100000);

    // A7: nothing lossy is offered (owner 2026-12-16: nothing lossy is written unseen)
    QCOMPARE(action.input.findProperty(QStringLiteral("compression"))->getEnum(), QStringList({ QStringLiteral("off"), QStringLiteral("lossless") }));
    QCOMPARE(properties.value(QStringLiteral("compression")).toObject().value(QStringLiteral("default")).toString(), QStringLiteral("off"));
    QVERIFY(pdf::PDFOCRHeadlessRun::isCompressionModeAllowed(pdf::PDFOCRCompressionMode::Off));
    QVERIFY(pdf::PDFOCRHeadlessRun::isCompressionModeAllowed(pdf::PDFOCRCompressionMode::Lossless));

    // The schema itself refuses an unknown argument and a value outside of its bounds
    QStringList errors;
    QVERIFY(action.input.validate(QJsonObject{ { QStringLiteral("languages"), QJsonArray{ QStringLiteral("ces") } } }, QString(), &errors));
    QVERIFY(!action.input.validate(QJsonObject{ { QStringLiteral("download"), true } }, QString(), &errors));
    QVERIFY(!action.input.validate(QJsonObject{ { QStringLiteral("maxCharacters"), 999 } }, QString(), &errors));
}

void AppMcpConvertOcrTest::outputSchema()
{
    // R1 and R3: the answer of a write and the answer of return_text conform to the schema; an unknown member does not
    const pdf::PDFMcpSchema schema = Action::createActionSpec().output;
    QStringList errors;
    const QJsonObject numbers{ { QStringLiteral("status"), QStringLiteral("success") }, { QStringLiteral("pageCount"), 4 }, { QStringLiteral("recognizedPages"), 2 },
                               { QStringLiteral("skippedPages"), 1 }, { QStringLiteral("failedPages"), 1 }, { QStringLiteral("words"), 812 }, { QStringLiteral("reviewWords"), 17 },
                               { QStringLiteral("issues"), QJsonArray{ QJsonObject{ { QStringLiteral("page"), 3 }, { QStringLiteral("status"), QStringLiteral("skipped") },
                                                                                    { QStringLiteral("message"), QStringLiteral("existing text") } } } } };
    QJsonObject write = numbers;
    write.insert(QStringLiteral("undoDescription"), QStringLiteral("Assistant ran Recognize Text"));
    write.insert(QStringLiteral("notes"), QJsonArray{ QStringLiteral("Signatures: not valid") });
    QVERIFY2(schema.validate(write, QString(), &errors), qPrintable(errors.join(QLatin1Char('\n'))));

    QJsonObject text = numbers;
    text.insert(QStringLiteral("textPages"), QJsonArray{ QJsonObject{ { QStringLiteral("page"), 1 }, { QStringLiteral("label"), QStringLiteral("i") }, { QStringLiteral("text"), QStringLiteral("Chapter") } } });
    text.insert(QStringLiteral("truncated"), false);
    text.insert(QStringLiteral("nextPage"), 51);
    text.insert(QStringLiteral("origin"), QStringLiteral("document"));
    QVERIFY2(schema.validate(text, QString(), &errors), qPrintable(errors.join(QLatin1Char('\n'))));

    QJsonObject unknown = numbers;
    unknown.insert(QStringLiteral("suspectWords"), QJsonArray{ QStringLiteral("deve1oped") });
    QVERIFY(!schema.validate(unknown, QString(), &errors));
}

void AppMcpConvertOcrTest::argumentsDefaults()
{
    // An empty object: every page, the languages, the models and the large pages of the settings (no value), nothing
    // over an existing text, no image touched, a failed page writes nothing
    QString error;
    const std::optional<pdf::PDFAppMcpOcrArguments> arguments = Action::readArguments(QJsonObject(), Mode::Keep, 3, &error);
    QVERIFY2(arguments, qPrintable(error));
    QCOMPARE(arguments->pages, AppMcpConvertOcrHelper::pages(0, 3));
    QVERIFY(arguments->languages.isEmpty());
    QVERIFY(!arguments->profile);
    QVERIFY(!arguments->reduceLargePages);
    QCOMPARE(arguments->existingText, Mixed::Skip);
    QCOMPARE(arguments->compression, pdf::PDFOCRCompressionMode::Off);
    QVERIFY(!arguments->allowFailedPages);

    // The text: the failed pages are in the answer, they never take the others away
    const std::optional<pdf::PDFAppMcpOcrArguments> text = Action::readArguments(QJsonObject(), Mode::ReturnText, 3, &error);
    QVERIFY2(text, qPrintable(error));
    QVERIFY(text->allowFailedPages);
    QCOMPARE(text->maximumCharacters, qint64(100000));
}

void AppMcpConvertOcrTest::argumentsRead()
{
    // Every argument with a value of its own; a page named twice is recognized once, the languages keep their order
    QString error;
    const std::optional<pdf::PDFAppMcpOcrArguments> write = Action::readArguments(
        QJsonObject{ { QStringLiteral("pages"), QStringLiteral("5,1-2,2") }, { QStringLiteral("languages"), QJsonArray{ QStringLiteral("eng"), QStringLiteral("ces") } },
                     { QStringLiteral("profile"), QStringLiteral("best") }, { QStringLiteral("existingText"), QStringLiteral("mask") }, { QStringLiteral("reduceLargePages"), false },
                     { QStringLiteral("allowFailedPages"), true }, { QStringLiteral("compression"), QStringLiteral("lossless") } }, Mode::SaveCopy, 9, &error);
    QVERIFY2(write, qPrintable(error));
    QCOMPARE(write->pages, std::vector<pdf::PDFInteger>({ 0, 1, 4 }));
    QCOMPARE(write->languages, QStringList({ QStringLiteral("eng"), QStringLiteral("ces") }));
    QCOMPARE(write->profile, std::optional<pdf::PDFOCRModelProfile>(pdf::PDFOCRModelProfile::Best));
    QCOMPARE(write->existingText, Mixed::MaskExistingText);
    QCOMPARE(write->reduceLargePages, std::optional<bool>(false));
    QVERIFY(write->allowFailedPages);
    QCOMPARE(write->compression, pdf::PDFOCRCompressionMode::Lossless);

    const std::optional<pdf::PDFAppMcpOcrArguments> text = Action::readArguments(
        QJsonObject{ { QStringLiteral("existingText"), QStringLiteral("recognize") }, { QStringLiteral("profile"), QStringLiteral("standard") }, { QStringLiteral("maxCharacters"), 1000 } }, Mode::ReturnText, 1, &error);
    QVERIFY2(text, qPrintable(error));
    QCOMPARE(text->existingText, Mixed::ReviewOnly);
    QCOMPARE(text->profile, std::optional<pdf::PDFOCRModelProfile>(pdf::PDFOCRModelProfile::Standard));
    QCOMPARE(text->maximumCharacters, qint64(1000));
}

void AppMcpConvertOcrTest::pagesOfTheResults()
{
    // A1: a write takes every page of a document of 120 pages; return_text the first 50 without a range, a range of
    // 50 pages anywhere, and refuses 51 named pages
    using H = AppMcpConvertOcrHelper;
    QString error;
    for (const Mode mode : { Mode::Keep, Mode::SaveCopy, Mode::Overwrite })
    {
        const std::optional<pdf::PDFAppMcpOcrArguments> write = Action::readArguments(QJsonObject(), mode, 120, &error);
        QVERIFY2(write, qPrintable(error));
        QCOMPARE(write->pages, H::pages(0, 120));
    }

    const std::optional<pdf::PDFAppMcpOcrArguments> first = Action::readArguments(QJsonObject(), Mode::ReturnText, 120, &error);
    QVERIFY2(first, qPrintable(error));
    QCOMPARE(first->pages, H::pages(0, 50));
    const std::optional<pdf::PDFAppMcpOcrArguments> next = Action::readArguments(QJsonObject{ { QStringLiteral("pages"), QStringLiteral("51-100") } }, Mode::ReturnText, 120, &error);
    QVERIFY2(next, qPrintable(error));
    QCOMPARE(next->pages, H::pages(50, 50));
    QVERIFY(H::error(QJsonObject{ { QStringLiteral("pages"), QStringLiteral("1-51") } }, Mode::ReturnText, 120).contains(QStringLiteral("at most 50 pages")));
}

void AppMcpConvertOcrTest::argumentsRefused_data()
{
    QTest::addColumn<QJsonObject>("arguments");
    QTest::addColumn<int>("mode");
    QTest::addColumn<QString>("name");

    const int keep = int(Mode::Keep);
    const int text = int(Mode::ReturnText);
    QJsonArray manyLanguages;
    for (int i = 0; i < 33; ++i)
    {
        manyLanguages << QStringLiteral("l%1").arg(i);
    }

    // A value outside of its bounds
    QTest::newRow("page beyond the last") << QJsonObject{ { QStringLiteral("pages"), QStringLiteral("4") } } << keep << QStringLiteral("ocr.pages");
    QTest::newRow("no language") << QJsonObject{ { QStringLiteral("languages"), QJsonArray() } } << keep << QStringLiteral("ocr.languages");
    QTest::newRow("33 languages") << QJsonObject{ { QStringLiteral("languages"), manyLanguages } } << keep << QStringLiteral("ocr.languages");
    QTest::newRow("language twice") << QJsonObject{ { QStringLiteral("languages"), QJsonArray{ QStringLiteral("eng"), QStringLiteral("eng") } } } << keep << QStringLiteral("ocr.languages");
    QTest::newRow("language no text") << QJsonObject{ { QStringLiteral("languages"), QJsonArray{ 7 } } } << keep << QStringLiteral("ocr.languages");
    QTest::newRow("language too long") << QJsonObject{ { QStringLiteral("languages"), QJsonArray{ QString(65, QLatin1Char('a')) } } } << keep << QStringLiteral("ocr.languages");
    QTest::newRow("profile") << QJsonObject{ { QStringLiteral("profile"), QStringLiteral("Best") } } << keep << QStringLiteral("ocr.profile");
    QTest::newRow("lossy compression") << QJsonObject{ { QStringLiteral("compression"), QStringLiteral("bitonal") } } << keep << QStringLiteral("ocr.compression");
    QTest::newRow("characters") << QJsonObject{ { QStringLiteral("maxCharacters"), 1000001 } } << text << QStringLiteral("ocr.maxCharacters");
    QTest::newRow("unknown") << QJsonObject{ { QStringLiteral("download"), true } } << keep << QStringLiteral("ocr.download");

    // A9: a value the result would ignore
    QTest::newRow("recognize in a write") << QJsonObject{ { QStringLiteral("existingText"), QStringLiteral("recognize") } } << keep << QStringLiteral("ocr.existingText");
    QTest::newRow("compression of a text") << QJsonObject{ { QStringLiteral("compression"), QStringLiteral("off") } } << text << QStringLiteral("ocr.compression");
    QTest::newRow("failed pages of a text") << QJsonObject{ { QStringLiteral("allowFailedPages"), false } } << text << QStringLiteral("ocr.allowFailedPages");
    QTest::newRow("characters of a write") << QJsonObject{ { QStringLiteral("maxCharacters"), 5000 } } << keep << QStringLiteral("ocr.maxCharacters");
}

void AppMcpConvertOcrTest::argumentsRefused()
{
    // The error names the argument
    QFETCH(QJsonObject, arguments);
    QFETCH(int, mode);
    QFETCH(QString, name);
    const QString error = AppMcpConvertOcrHelper::error(arguments, Mode(mode), 3);
    QVERIFY2(error.contains(name), qPrintable(error));
}

void AppMcpConvertOcrTest::resultValuesAndPermission()
{
    // The results of the action are the ones of a tool that changes the document and return_text; the default is
    // keep. The offer needs only Read documents - an assistant that may not edit can still ask for the text -, the
    // text needs Read alone
    const pdf::PDFDocumentToolCatalogEntry* entry = pdf::PDFDocumentToolCatalog::findTool(QStringLiteral("convert.ocr"));
    QVERIFY(entry);
    const std::shared_ptr<const pdf::PDFDocumentTool> tool = pdf::PDFDocumentToolRegistry::getTool(entry->getId());
    QVERIFY(tool);
    QCOMPARE(pdf::PDFAppMcpCatalogTools::getToolResultValues(*entry, tool.get()),
             QStringList({ QStringLiteral("keep"), QStringLiteral("save_copy"), QStringLiteral("overwrite"), QStringLiteral("return_text") }));
    QCOMPARE(pdf::PDFAppMcpCatalogTools::getDefaultResult(*entry), QStringLiteral("keep"));

    pdf::PDFAppMcpPermissions permissions;
    permissions.set(pdf::PDFAppMcpPermissionKind::Read, pdf::PDFAppMcpPermission::Allow);
    permissions.set(pdf::PDFAppMcpPermissionKind::Edit, pdf::PDFAppMcpPermission::Deny);
    permissions.set(pdf::PDFAppMcpPermissionKind::Files, pdf::PDFAppMcpPermission::Deny);
    QCOMPARE(pdf::PDFAppMcpCatalogTools::getBasePermission(*entry, permissions), pdf::PDFAppMcpPermissionKind::Read);
    QCOMPARE(Action::createActionSpec().permission, pdf::PDFAppMcpPermissionKind::Read);

    // The other tools of the stage and another tool of the category are not this action
    QVERIFY(Action::isOcrAction(QStringLiteral("convert.ocr")));
    QVERIFY(!Action::isOcrAction(QStringLiteral("convert.ocr-batch")));
    QVERIFY(!Action::isOcrAction(QStringLiteral("convert.extract-text")));
}

void AppMcpConvertOcrTest::notBuiltAnswer_data()
{
    QTest::addColumn<QString>("result");
    QTest::newRow("omitted") << QString();
    QTest::newRow("keep") << QStringLiteral("keep");
    QTest::newRow("save_copy") << QStringLiteral("save_copy");
    QTest::newRow("overwrite") << QStringLiteral("overwrite");
    QTest::newRow("return_text") << QStringLiteral("return_text");
}

void AppMcpConvertOcrTest::notBuiltAnswer()
{
    // The skeleton: a valid call of every result ends with "not built"; the document and the disk are as they were
    QFETCH(QString, result);
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = AppMcpConvertOcrHelper::open(fixture);
    QVERIFY(tab);
    const quint64 version = tab->getDocument()->getVersion();

    const std::optional<pdf::PDFMcpCallResult> answer = AppMcpConvertOcrHelper::callHandler(fixture, result, QJsonObject());
    QVERIFY(answer);
    QVERIFY(answer->isError);
    QCOMPARE(answer->getFirstText(), Action::getNotBuiltText());
    QCOMPARE(tab->getDocument()->getVersion(), version);
    QVERIFY(!QFileInfo::exists(fixture.path(QStringLiteral("copy.pdf"))));
}

void AppMcpConvertOcrTest::argumentsCheckedByTheCall()
{
    // The call checks its arguments against the open document (2 pages) and the value of "result"
    using H = AppMcpConvertOcrHelper;
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    QVERIFY(H::open(fixture));

    std::optional<pdf::PDFMcpCallResult> answer = H::callHandler(fixture, QStringLiteral("keep"), QJsonObject{ { QStringLiteral("pages"), QStringLiteral("3") } });
    QVERIFY(answer && answer->isError);
    QVERIFY2(answer->getFirstText().startsWith(QStringLiteral("Invalid arguments: ocr.pages")), qPrintable(answer->getFirstText()));

    answer = H::callHandler(fixture, QStringLiteral("open_new_tab"), QJsonObject());
    QVERIFY(answer && answer->isError);
    QVERIFY2(answer->getFirstText().startsWith(QStringLiteral("Invalid arguments: arguments.result")), qPrintable(answer->getFirstText()));

    answer = H::callHandler(fixture, QStringLiteral("return_text"), QJsonObject{ { QStringLiteral("compression"), QStringLiteral("off") } });
    QVERIFY(answer && answer->isError);
    QVERIFY2(answer->getFirstText().contains(QStringLiteral("ocr.compression")), qPrintable(answer->getFirstText()));
}

void AppMcpConvertOcrTest::notOfferedUntilBuilt()
{
    // Until the package MCP takes convert.ocr out of the one list, a real call does not even reach the action
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    QVERIFY(AppMcpConvertOcrHelper::open(fixture));
    QVERIFY(pdf::PDFAppMcpCatalogTools::isExcluded(QStringLiteral("convert.ocr")));
    const std::optional<pdf::PDFMcpCallResult> answer = fixture.callTool(QStringLiteral("convert"), QJsonObject{ { QStringLiteral("action"), QStringLiteral("ocr") }, { QStringLiteral("ocr"), QJsonObject() } });
    QVERIFY(answer);
    QVERIFY(answer->isError || answer->kind == pdf::PDFMcpCallResult::Kind::Error);
    QVERIFY(answer->getFirstText() != Action::getNotBuiltText());
}

void AppMcpConvertOcrTest::preparedResultNotBuilt()
{
    // The way back to the bridge (PDFAppMcpCatalogTools::commitPreparedResult): the call ends, nothing is committed
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    pdf::PDFAppDocumentTab* tab = AppMcpConvertOcrHelper::open(fixture);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    const quint64 version = document->getVersion();

    const std::shared_ptr<pdf::PDFMcpCall> call = pdf::PDFMcpCall::create(fixture.createRequest(QStringLiteral("convert"), QJsonObject()));
    pdf::PDFAppMcpCatalogTools::commitPreparedResult(fixture.host(), call, document, document->getSnapshot(), QStringLiteral("convert.ocr"), Mode::Keep, QString(), pdf::PDFDocumentToolResult(), QJsonObject());
    QVERIFY(call->isFinished());
    QCOMPARE(call->getResult()->getFirstText(), Action::getNotBuiltText());
    QCOMPARE(document->getVersion(), version);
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
    AppMcpConvertOcrTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_appmcpconvertocrtest.moc"
