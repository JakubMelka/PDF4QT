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

// Edit Content, stage E2, package P23: the clipboard (the own format with the whole data, plain text, Paste and
// Paste in Place, hostile content of the clipboard) and Find and Replace of the tool (GUI_overhaul/edit_tool/
// zadani_gui.md 4.22, the frame -text-find-replace, zadani_overeni.md 6.2 and chapter 8: the clipboard between pages,
// after the source is closed, a damaged clipboard).
//
// The pages are [0 0 200 200] with the simple font /F1 of contenttestdocuments.h (no /Differences: a lowercase letter
// is 0.4 x the font size wide). The binary form of the own format is the one of pdfappeditcontentclipboard.h; the
// hostile contents are written by hand below, byte by byte.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfappcommand.h"
#include "pdfappdocumentpermissions.h"
#include "pdfappeditcontentclipboard.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentfind.h"
#include "pdfappeditcontentmenus.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"

#include "pdfcomponentbuttons.h"
#include "pdffluentwidgets.h"
#include "pdfwidgetstyleproperties.h"

#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfragment.h"
#include "pdfcontentsearch.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontenttext.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfsecurityhandler.h"

#include <QAccessible>
#include <QClipboard>
#include <QDir>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>
#include <QSignalSpy>
#include <QtEndian>
#include <QtTest>
#include <QUrl>

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>

using Context = pdf::PDFAppEditContentContext;
using Clipboard = pdf::PDFAppEditContentClipboard;
using ClipboardData = pdf::PDFAppEditContentClipboardData;
using Controller = pdf::PDFAppEditContentFindController;
using Ids = pdf::PDFAppEditContentActionIds;
using Registry = pdf::PDFAppEditContentRegistry;
using Documents = pdftest::ContentTestDocuments;

/// The bytes of the own format written by hand (big-endian), to build valid and hostile contents
class ClipboardTestBytes
{
public:
    ClipboardTestBytes() = delete;

    static QByteArray u8(quint8 value) { return QByteArray(1, char(value)); }

    static QByteArray u32(quint32 value)
    {
        char bytes[4];
        qToBigEndian(value, bytes);
        return QByteArray(bytes, 4);
    }

    static QByteArray u64(quint64 value)
    {
        char bytes[8];
        qToBigEndian(value, bytes);
        return QByteArray(bytes, 8);
    }

    static QByteArray i64(qint64 value) { return u64(quint64(value)); }

    static QByteArray real(double value)
    {
        quint64 bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        return u64(bits);
    }

    static QByteArray record(const char* tag, const QByteArray& payload)
    {
        return QByteArray(tag, 4) + u64(quint64(payload.size())) + payload;
    }

    static QByteArray header(quint32 version, quint32 recordCount) { return QByteArrayLiteral("PDF4QTCB") + u32(version) + u32(recordCount); }

    static QByteArray identity(const QByteArray& instance, const QByteArray& session) { return u32(quint32(instance.size())) + instance + u32(quint32(session.size())) + session; }

    static QByteArray page(qint64 pageIndex, double x, double y, double width, double height) { return i64(pageIndex) + real(x) + real(y) + real(width) + real(height); }

    /// One node: kind, page, object number, generation, identifier
    static QByteArray node(quint8 kind, qint64 pageIndex, qint64 number, qint64 generation, quint64 id) { return u8(kind) + i64(pageIndex) + i64(number) + i64(generation) + u64(id); }

    /// A valid content of one node of page 0 (object 3 0) with the text "AB"
    static QByteArray valid()
    {
        return header(1, 4) + record("IDNT", identity(QByteArray(16, 'i'), QByteArray(16, 's'))) + record("PAGE", page(0, 10, 20, 30, 40)) +
               record("NODE", u32(1) + node(0, 0, 3, 0, 7)) + record("TEXT", QByteArrayLiteral("AB"));
    }
};

/// Helpers of the test
class ClipboardTestHelper
{
public:
    ClipboardTestHelper() = delete;

    static int timeout(int milliseconds) { return milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor(); }

    /// The parts of this package and the actions of P12 (Delete, which Cut uses)
    static std::unique_ptr<Registry> createRegistry()
    {
        std::unique_ptr<Registry> registry = std::make_unique<Registry>();
        pdf::PDFAppEditContentMenus::registerParts(registry.get());
        Clipboard::registerParts(registry.get());
        pdf::PDFAppEditContentFind::registerParts(registry.get());
        return registry;
    }

    /// Pages with the font /F1 (one content stream each)
    static pdf::PDFDocumentPointer createDocument(const QList<QByteArray>& pages)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = Documents::addSimpleFontObjectWithDifferences(&builder, Documents::createArrayObject({ }));
        for (const QByteArray& content : pages)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = Documents::addStreamObject(&builder, Documents::DictionaryEntries(), content);
            const pdf::PDFObject resources = Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "F1", font } }) } });
            builder.mergeTo(page, Documents::createDictionaryObject({ { "Resources", resources }, { "Contents", contents } }));
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// FX9: one page [0 0 200 200] with the font /F1 and the form XObject /Fm1 (/BBox [0 0 200 100], the resources of the
    /// font; its content \p formContent), whose content is \p pageContent
    static pdf::PDFDocumentPointer createFormDocument(const QByteArray& pageContent, const QByteArray& formContent)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = Documents::addSimpleFontObjectWithDifferences(&builder, Documents::createArrayObject({ }));
        const pdf::PDFObject fontResources = Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "F1", font } }) } });
        const pdf::PDFObject form = Documents::addStreamObject(&builder, Documents::DictionaryEntries({ { "Type", pdf::PDFObject::createName("XObject") },
                                                                                                         { "Subtype", pdf::PDFObject::createName("Form") },
                                                                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 200, 100 }) },
                                                                                                         { "Resources", fontResources } }),
                                                               formContent);
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const pdf::PDFObject contents = Documents::addStreamObject(&builder, Documents::DictionaryEntries(), pageContent);
        const pdf::PDFObject resources = Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "F1", font } }) },
                                                                             { "XObject", Documents::createDictionaryObject({ { "Fm1", form } }) } });
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Resources", resources }, { "Contents", contents } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// FX9, R11-2: the pages of createFindDocument encrypted (AES-256, the owner password "owner", no user password) with
    /// the permissions \p permissions (ISO 32000-2, Table 22), read with \p password (empty: as the user opens it)
    static pdf::PDFDocumentPointer createEncryptedDocument(uint32_t permissions, const QString& folder, const QString& password)
    {
        pdf::PDFDocument document = *createFindDocument();
        pdf::PDFDocumentBuilder builder(&document);
        pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
        settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
        settings.ownerPassword = QStringLiteral("owner");
        settings.permissions = permissions;
        builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        pdf::PDFDocument encrypted = builder.build();
        const QString path = QDir(folder).absoluteFilePath(QStringLiteral("encrypted.pdf"));
        if (!pdftest::AppDocumentSamples::write(encrypted, path))
        {
            return pdf::PDFDocumentPointer();
        }
        // The owner password authorizes the owner only when the reader is asked to (the empty user password opens it otherwise)
        pdf::PDFDocumentReader reader(nullptr, [password](bool* ok) { *ok = !password.isEmpty(); return password; }, false, !password.isEmpty());
        pdf::PDFDocument read = reader.readFromFile(path);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? pdf::PDFDocumentPointer(new pdf::PDFDocument(std::move(read))) : pdf::PDFDocumentPointer();
    }

    /// The form use and the root of the form of the shown page as one level of the isolation path (the form is loaded)
    static bool enterForm(Context* context)
    {
        // The first form use of the page in the order of the content (a walk of the test over the tree)
        const pdf::PDFContentContainerPointer page = context->getSession()->getContainer(context->getPageKey());
        pdf::PDFContentNodePointer useNode;
        std::vector<pdf::PDFContentNodePointer> stack;
        if (page)
        {
            stack.push_back(page->getRoot());
        }
        while (!stack.empty() && !useNode)
        {
            const pdf::PDFContentNodePointer node = stack.back();
            stack.pop_back();
            if (node->getKind() == pdf::PDFContentNodeKind::FormUse)
            {
                useNode = node;
                continue;
            }
            for (auto it = node->getChildren().rbegin(); it != node->getChildren().rend(); ++it)
            {
                stack.push_back(*it);
            }
        }
        if (!useNode)
        {
            return false;
        }
        const pdf::PDFContentNodeReference use{ page->getKey(), useNode->getId() };
        const pdf::PDFContentContainerKey formKey = pdf::PDFContentContainerKey::createForm(useNode->getData().xobject);
        QElapsedTimer timer;
        timer.start();
        while (!context->getSession()->getContainer(formKey) && timer.elapsed() < timeout(30000))
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        const pdf::PDFContentContainerPointer form = context->getSession()->getContainer(formKey);
        if (!form)
        {
            return false;
        }
        pdf::PDFAppEditContentIsolationLevel level;
        level.root = pdf::PDFContentNodeReference{ formKey, form->getRoot()->getId() };
        level.entry = use;
        level.title = QStringLiteral("Fm1");
        context->setIsolationPath({ level });
        settle();
        return context->getContainerKey() == formKey;
    }

    /// The fill color of a node as the written content paints it (its effective override, else its state): the components
    static std::vector<pdf::PDFReal> getFillColor(const Context* context, const pdf::PDFContentNodeReference& node)
    {
        const pdf::PDFContentContainerPointer container = context->getSession()->getContainer(node.container);
        const std::optional<pdf::PDFContentStateOverride> override = container->getEffectiveOverride(node.node);
        if (override)
        {
            const auto it = override->properties.find(pdf::PDFContentStateProperty::FillColor);
            if (it != override->properties.cend())
            {
                return it->second.color.components;
            }
        }
        std::vector<pdf::PDFReal> components;
        const pdf::PDFColor& color = container->getNode(node.node)->getState()->getState().getFillColorOriginal();
        for (size_t i = 0; i < color.size(); ++i)
        {
            components.push_back(pdf::PDFReal(color[i]));
        }
        return components;
    }

    /// Two pages: a text "revenue one revenue" and a square 10 10 50 50; a text "two revenue" and a small square
    static pdf::PDFDocumentPointer createFindDocument()
    {
        return createDocument({ QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (revenue one revenue) Tj ET\n10 10 50 50 re f\n"),
                                QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (two revenue) Tj ET\n100 100 20 20 re f\n") });
    }

    static void settle()
    {
        for (int i = 0; i < 10; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    static bool showPage(Context* context, pdf::PDFInteger pageIndex)
    {
        QSignalSpy loaded(context, &Context::containerChanged);
        context->setPage(pageIndex);
        if (!context->getContainer() && !loaded.wait(timeout(30000)))
        {
            return false;
        }
        settle();
        return context->getContainer() != nullptr;
    }

    /// The children of the root of the shown page of a kind, in their order
    static std::vector<pdf::PDFContentNodeReference> nodes(const Context* context, pdf::PDFContentNodeKind kind)
    {
        std::vector<pdf::PDFContentNodeReference> result;
        const pdf::PDFContentContainerPointer container = context->getContainer();
        for (const pdf::PDFContentNodePointer& child : container ? container->getRoot()->getChildren() : std::vector<pdf::PDFContentNodePointer>())
        {
            if (child->getKind() == kind)
            {
                result.push_back(pdf::PDFContentNodeReference{ container->getKey(), child->getId() });
            }
        }
        return result;
    }

    /// Runs the action from the event loop (the context queues it)
    static bool runAction(Context* context, const char* actionId)
    {
        const bool isQueued = context->triggerAction(QString::fromLatin1(actionId));
        settle();
        return isQueued;
    }

    static Controller* controller(const Context* context) { return pdf::PDFAppEditContentFind::getController(context); }

    static pdf::PDFAppEditContentClipboardState* state(const Context* context)
    {
        return qobject_cast<pdf::PDFAppEditContentClipboardState*>(context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::CLIPBOARD)));
    }

    /// The text model of the n-th text object of the shown page
    static QString text(const Context* context, size_t index)
    {
        const pdf::PDFContentContainerPointer container = context->getContainer();
        const std::vector<pdf::PDFContentNodeId> texts = container ? pdf::PDFContentTextSearch::getTextObjects(*container) : std::vector<pdf::PDFContentNodeId>();
        return index < texts.size() ? pdf::PDFContentTextCommands::getModel(context->getSession(), pdf::PDFContentNodeReference{ container->getKey(), texts[index] }).getText() : QString();
    }

    /// Why a new text cannot be made here (nullptr = it can): the platform has no system font. A new text is written in a
    /// fallback font made from a system font (an embedded TrueType subset or a Type 3 font of its outlines, QE.1), so
    /// without any font no new text can be made -
    /// the rows of a pasted or dropped plain text need the fonts of the system (QT_QPA_PLATFORM=offscreen finds none
    /// without QT_QPA_FONTDIR: run them with QT_QPA_FONTDIR=C:/Windows/Fonts)
    static const char* getAddTextGap(const Context* context)
    {
        Q_UNUSED(context);
        if (!pdftest::ContentTestFonts::hasFontWithFile())
        {
            return "no system font: a new text is written in a fallback font made from a system font (QE.1) - run with QT_QPA_FONTDIR=C:/Windows/Fonts";
        }
        return nullptr;
    }

    /// The text model of P21 has its bodies (the text of the first text object is read)
    static bool hasTextModel(const Context* context) { return !text(context, 0).isEmpty(); }

    static void setClipboard(QMimeData* mimeData)
    {
        QGuiApplication::clipboard()->setMimeData(mimeData);
        settle();
    }

    /// The search of the controller has run (it is coalesced from the event loop)
    static void search(Context* context)
    {
        settle();
        if (Controller* find = controller(context))
        {
            find->searchNow();
        }
    }

    /// The count of the worker is there
    static bool waitForCount(Controller* find)
    {
        QElapsedTimer timer;
        timer.start();
        while ((find->isCounting() || !find->getDocumentCount()) && timer.elapsed() < timeout(30000))
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return find->getDocumentCount().has_value();
    }

    static void finish(QPointer<Context>& context)
    {
        if (context)
        {
            pdf::PDFDeferredDeletion::retire(context.data());
        }
        pdf::PDFDeferredDeletion::flush();
        QGuiApplication::clipboard()->clear();
        settle();
    }
};

class AppToolContentClipboardTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The own format
    void formatLayout();
    void formatRoundTrip();
    void formatRefusesHostileContent_data();
    void formatRefusesHostileContent();
    void formatLimits();
    void plainTextNormalized();
    void plainTextLimits();

    // The clipboard of the tool
    void stateFollowsTheClipboard();
    void actionsAnswerApplicationCommands();
    void copyPastePathBetweenPages();
    void cutCopiesTheChangeableAndDeletes();
    void damagedClipboardPastesNothing();
    void pasteAfterTheSourceIsClosed();
    void copyOfATextHasItsText();
    void pasteOfPlainTextMakesAText();
    void dropOfPlainText();

    // Find and Replace
    void findPanelOfTheFrame();
    void findActionShowsAndHidesThePanel();
    void findCountsInTheDocument();
    void findSkipsHiddenText();
    void findNextGoesToTheNextPage();
    void replaceKeepsLockedText();
    void replaceAllOverPagesIsOneStep();

    // FX9 (review R11, R10)
    void replaceAllCanceledByAChange_data();
    void replaceAllCanceledByAChange();
    void copyAsksForTheCopyPermission();
    void copyInsideOfAForm();
    void pasteOfANewerFragment();
    void findInFormsKeptByReplace();
    void replacementRefusedBeforeLoading();
    void replacementWithAFallbackFontNotice();
    void replaceAllOneCommandPerText();
    void replaceAcrossTwoObjects();
    void searchOnlyWhilePanelShown();
    void currentMatchAnnounced();

    // FX12 (review R13)
    void nextOverPagesCountsInSlices();
    void replaceAllOverPagesShowsTheNotice();
    void findCountsThroughTheReplacedObjects();
};

// ---------------------------------------------------------------- the own format

void AppToolContentClipboardTest::formatLayout()
{
    // The bytes of pdfappeditcontentclipboard.h: the magic, the version 1, four records IDNT, PAGE, NODE, TEXT
    using B = ClipboardTestBytes;
    ClipboardData data;
    data.instanceId = QByteArray(16, 'i');
    data.sessionId = QByteArray(16, 's');
    data.pageIndex = 0;
    data.selectionBox = QRectF(10, 20, 30, 40);
    data.nodes = { pdf::PDFContentNodeReference{ pdf::PDFContentContainerKey::createPage(0, pdf::PDFObjectReference(3, 0)), pdf::PDFContentNodeId{ 7 } } };
    data.plainText = QStringLiteral("AB");
    QCOMPARE(Clipboard::writeData(data), B::valid());

    const std::optional<ClipboardData> read = Clipboard::readData(B::valid(), nullptr);
    QVERIFY(read.has_value());
    QCOMPARE(*read, data);
}

void AppToolContentClipboardTest::formatRoundTrip()
{
    // A form container, more nodes, a text outside of the BMP, an empty session (never pasted as nodes)
    ClipboardData data;
    data.instanceId = Clipboard::getInstanceId();
    data.pageIndex = 4;
    data.selectionBox = QRectF(-5.5, 1e6, 0.25, 0);
    const pdf::PDFContentContainerKey form = pdf::PDFContentContainerKey::createForm(pdf::PDFObjectReference(12, 3));
    for (quint64 id = 1; id <= 5; ++id)
    {
        data.nodes.push_back(pdf::PDFContentNodeReference{ form, pdf::PDFContentNodeId{ id * 1000 } });
    }
    data.plainText = QStringLiteral("Revenue \U0001D400 2026\nsecond line");

    QString errorText = QStringLiteral("stale");
    const std::optional<ClipboardData> read = Clipboard::readData(Clipboard::writeData(data), &errorText);
    QVERIFY(read.has_value());
    QCOMPARE(*read, data);
    QVERIFY(errorText.isEmpty());

    // The instance identifier is one per process, a created one is new each time
    QCOMPARE(Clipboard::getInstanceId().size(), Clipboard::INSTANCE_ID_SIZE);
    QCOMPARE(Clipboard::getInstanceId(), Clipboard::getInstanceId());
    QVERIFY(Clipboard::createIdentifier() != Clipboard::createIdentifier());

    // A record of a later version is skipped
    using B = ClipboardTestBytes;
    const QByteArray withUnknown = B::header(1, 5) + B::record("LATR", QByteArray(100, '\0')) + B::valid().mid(16);
    QVERIFY(Clipboard::readData(withUnknown, nullptr).has_value());

    // The record CONT (FX5) is the copied content, kept as its bytes (PDFContentFragment::read checks them at the paste);
    // it is written only with a content, so the version stays 1: a reader of the version 1 skips it as an unknown record
    const QByteArray withContent = B::header(1, 5) + B::valid().mid(16) + B::record("CONT", QByteArrayLiteral("fragment bytes"));
    const std::optional<ClipboardData> content = Clipboard::readData(withContent, nullptr);
    QVERIFY(content.has_value());
    QCOMPARE(content->content, QByteArrayLiteral("fragment bytes"));
    ClipboardData expected = *Clipboard::readData(B::valid(), nullptr);
    expected.content = QByteArrayLiteral("fragment bytes");
    QCOMPARE(Clipboard::writeData(expected), withContent);
    QVERIFY(Clipboard::readData(Clipboard::writeData(data), nullptr)->content.isEmpty());

    // The MIME data: the own format and the text
    QMimeData mimeData;
    Clipboard::fillMimeData(&mimeData, data);
    QVERIFY(mimeData.hasFormat(QString::fromLatin1(Clipboard::MIME_TYPE)));
    QCOMPARE(mimeData.text(), data.plainText);
    QCOMPARE(Clipboard::readMimeData(&mimeData, &errorText).value(), data);
}

void AppToolContentClipboardTest::formatRefusesHostileContent_data()
{
    using B = ClipboardTestBytes;
    QTest::addColumn<QByteArray>("bytes");

    const QByteArray identity = B::record("IDNT", B::identity(QByteArray(16, 'i'), QByteArray(16, 's')));
    const QByteArray page = B::record("PAGE", B::page(0, 10, 20, 30, 40));
    const QByteArray node = B::record("NODE", B::u32(1) + B::node(0, 0, 3, 0, 7));
    const QByteArray text = B::record("TEXT", QByteArrayLiteral("AB"));

    QTest::newRow("empty") << QByteArray();
    QTest::newRow("magic only") << QByteArrayLiteral("PDF4QTCB");
    QTest::newRow("wrong magic") << (QByteArrayLiteral("PDF4QTCX") + B::valid().mid(8));
    QTest::newRow("version 0") << (B::header(0, 4) + identity + page + node + text);
    QTest::newRow("version 2") << (B::header(2, 4) + identity + page + node + text);
    QTest::newRow("65 records") << (B::header(1, 65) + identity);
    QTest::newRow("more records than there are") << (B::header(1, 5) + identity + page + node + text);
    QTest::newRow("a record longer than the data") << (B::header(1, 1) + QByteArrayLiteral("TEXT") + B::u64(1000) + QByteArrayLiteral("AB"));
    QTest::newRow("a record length of 2^64 - 1") << (B::header(1, 1) + QByteArrayLiteral("TEXT") + B::u64(std::numeric_limits<quint64>::max()));
    QTest::newRow("bytes behind the records") << (B::valid() + QByteArrayLiteral("x"));
    QTest::newRow("a record twice") << (B::header(1, 5) + identity + page + node + text + text);
    QTest::newRow("an identifier of 15 bytes") << (B::header(1, 1) + B::record("IDNT", B::identity(QByteArray(15, 'i'), QByteArray())));
    QTest::newRow("an identifier length of 2^32 - 1") << (B::header(1, 1) + B::record("IDNT", B::u32(0xFFFFFFFFu)));
    QTest::newRow("a page -2") << (B::header(1, 1) + B::record("PAGE", B::page(-2, 0, 0, 1, 1)));
    QTest::newRow("a box with NaN") << (B::header(1, 1) + B::record("PAGE", B::page(0, std::nan(""), 0, 1, 1)));
    QTest::newRow("a box with infinity") << (B::header(1, 1) + B::record("PAGE", B::page(0, 0, std::numeric_limits<double>::infinity(), 1, 1)));
    QTest::newRow("a box of a negative width") << (B::header(1, 1) + B::record("PAGE", B::page(0, 0, 0, -1, 1)));
    // FX9, R11-12: the corners within 1e7 (PDFContentFragment::MAXIMUM_BOX_COORDINATE) - also the right edge as a sum
    QTest::newRow("a box at 1e308") << (B::header(1, 1) + B::record("PAGE", B::page(0, 1e308, 0, 1e308, 1)));
    QTest::newRow("a box right of 1e7") << (B::header(1, 1) + B::record("PAGE", B::page(0, 9999999.0, 0, 2, 1)));
    QTest::newRow("a box below -1e7") << (B::header(1, 1) + B::record("PAGE", B::page(0, 0, -10000001.0, 1, 1)));
    QTest::newRow("a page record too long") << (B::header(1, 1) + B::record("PAGE", B::page(0, 0, 0, 1, 1) + QByteArrayLiteral("x")));
    QTest::newRow("a node count beyond the data") << (B::header(1, 1) + B::record("NODE", B::u32(100000) + B::node(0, 0, 3, 0, 7)));
    QTest::newRow("a node count of 2^32 - 1") << (B::header(1, 1) + B::record("NODE", B::u32(0xFFFFFFFFu)));
    QTest::newRow("a node of the kind 3") << (B::header(1, 1) + B::record("NODE", B::u32(1) + B::node(3, 0, 3, 0, 7)));
    QTest::newRow("a page node without its page") << (B::header(1, 1) + B::record("NODE", B::u32(1) + B::node(0, -1, 3, 0, 7)));
    QTest::newRow("a form node with a page") << (B::header(1, 1) + B::record("NODE", B::u32(1) + B::node(1, 0, 3, 0, 7)));
    QTest::newRow("a node of the object 0") << (B::header(1, 1) + B::record("NODE", B::u32(1) + B::node(0, 0, 0, 0, 7)));
    QTest::newRow("a node of the generation 65536") << (B::header(1, 1) + B::record("NODE", B::u32(1) + B::node(0, 0, 3, 65536, 7)));
    QTest::newRow("a node without an identifier") << (B::header(1, 1) + B::record("NODE", B::u32(1) + B::node(0, 0, 3, 0, 0)));
    QTest::newRow("a node twice") << (B::header(1, 1) + B::record("NODE", B::u32(2) + B::node(0, 0, 3, 0, 7) + B::node(0, 0, 3, 0, 7)));
    QTest::newRow("nodes of two containers") << (B::header(1, 1) + B::record("NODE", B::u32(2) + B::node(0, 0, 3, 0, 7) + B::node(0, 1, 4, 0, 8)));
    QTest::newRow("a text of invalid UTF-8") << (B::header(1, 1) + B::record("TEXT", QByteArrayLiteral("A\xFF\xFE")));
    QTest::newRow("a text with an encoded surrogate") << (B::header(1, 1) + B::record("TEXT", QByteArrayLiteral("A\xED\xA0\x80")));
    QTest::newRow("a text with a carriage return") << (B::header(1, 1) + B::record("TEXT", QByteArrayLiteral("A\rB")));
    QTest::newRow("a text with a tab") << (B::header(1, 1) + B::record("TEXT", QByteArrayLiteral("A\tB")));
    QTest::newRow("a text longer than 3 x 65 536 bytes") << (B::header(1, 1) + B::record("TEXT", QByteArray(3 * 65536 + 1, 'a')));
    QTest::newRow("a text of 65 537 characters") << (B::header(1, 1) + B::record("TEXT", QByteArray(65537, 'a')));
}

void AppToolContentClipboardTest::formatRefusesHostileContent()
{
    QFETCH(QByteArray, bytes);
    QString errorText;
    QVERIFY(!Clipboard::readData(bytes, &errorText).has_value());
    QVERIFY(!errorText.isEmpty());

    // The same through the MIME data: nothing, with the reason
    QMimeData mimeData;
    mimeData.setData(QString::fromLatin1(Clipboard::MIME_TYPE), bytes);
    errorText.clear();
    QVERIFY(!Clipboard::readMimeData(&mimeData, &errorText).has_value());
    QVERIFY(!errorText.isEmpty());
}

void AppToolContentClipboardTest::formatLimits()
{
    using B = ClipboardTestBytes;

    // 100 000 nodes are read, 100 001 are refused (3.3 MB of data)
    QByteArray nodes;
    nodes.reserve(100001 * 33);
    for (quint64 id = 1; id <= 100001; ++id)
    {
        nodes += B::node(0, 0, 3, 0, id);
    }
    const std::optional<ClipboardData> atLimit = Clipboard::readData(B::header(1, 1) + B::record("NODE", B::u32(100000) + nodes.left(100000 * 33)), nullptr);
    QVERIFY(atLimit.has_value());
    QCOMPARE(atLimit->nodes.size(), size_t(100000));
    QVERIFY(!Clipboard::readData(B::header(1, 1) + B::record("NODE", B::u32(100001) + nodes), nullptr).has_value());

    // A text of 65 536 characters is read
    QVERIFY(Clipboard::readData(B::header(1, 1) + B::record("TEXT", QByteArray(65536, 'a')), nullptr).has_value());

    // 64 MiB of data are read (a record of a later version), one byte more is refused before it is parsed
    const qsizetype fill = Clipboard::MAXIMUM_DATA_SIZE - 16 - 12;
    QByteArray large = B::header(1, 1) + QByteArrayLiteral("CONT") + B::u64(quint64(fill));
    large.append(fill, '\0');
    QCOMPARE(large.size(), Clipboard::MAXIMUM_DATA_SIZE);
    QVERIFY(Clipboard::readData(large, nullptr).has_value());
    large = B::header(1, 1) + QByteArrayLiteral("CONT") + B::u64(quint64(fill + 1));
    large.append(fill + 1, '\0');
    QCOMPARE(large.size(), Clipboard::MAXIMUM_DATA_SIZE + 1);
    QString errorText;
    QVERIFY(!Clipboard::readData(large, &errorText).has_value());
    QVERIFY(!errorText.isEmpty());
}

void AppToolContentClipboardTest::plainTextNormalized()
{
    // CR LF, CR, U+2028 and U+2029 are one line break, a tab is a space
    bool isTooLong = true;
    QCOMPARE(Clipboard::normalizePlainText(QStringLiteral("a\r\nb\rc d e\tf"), &isTooLong), QStringLiteral("a\nb\nc\nd\ne f"));
    QVERIFY(!isTooLong);

    // A pair outside of the BMP stays, an unpaired surrogate goes
    QString unpaired = QStringLiteral("x");
    unpaired.append(QChar(0xD800));
    unpaired.append(QStringLiteral("y\U0001D400"));
    QCOMPARE(Clipboard::normalizePlainText(unpaired, nullptr), QStringLiteral("xy\U0001D400"));

    // A control and a bidirectional formatting character are not inserted (PDFContentTextModel::isRefusedCharacter)
    QVERIFY(pdf::PDFContentTextModel::isRefusedCharacter(0x0007));
    const QString refused = QStringLiteral("a") + QChar(0x0007) + QStringLiteral("b") + QChar(0x202E) + QStringLiteral("c") + QChar(0x200F) + QStringLiteral("d");
    QCOMPARE(Clipboard::normalizePlainText(refused, nullptr), QStringLiteral("abcd"));

    // The limit: 65 536 characters are kept, one more gives nothing (the line breaks after the normalization count)
    QCOMPARE(Clipboard::normalizePlainText(QString(65536, QLatin1Char('a')), &isTooLong).size(), qsizetype(65536));
    QVERIFY(!isTooLong);
    QVERIFY(Clipboard::normalizePlainText(QString(65537, QLatin1Char('a')), &isTooLong).isEmpty());
    QVERIFY(isTooLong);
    QCOMPARE(Clipboard::normalizePlainText(QString(65536, QLatin1Char('a')) + QStringLiteral("\r\n"), &isTooLong).size(), qsizetype(0));
    QVERIFY(isTooLong);
}

void AppToolContentClipboardTest::plainTextLimits()
{
    QString errorText;
    QMimeData none;
    QVERIFY(!Clipboard::readPlainText(&none, &errorText).has_value());
    QVERIFY(errorText.isEmpty());

    QMimeData spaces;
    spaces.setText(QStringLiteral(" \n\t "));
    QVERIFY(!Clipboard::readPlainText(&spaces, &errorText).has_value());
    QVERIFY(!errorText.isEmpty());

    QMimeData huge;
    huge.setText(QString(2 * 65536 + 1, QLatin1Char('a')));
    errorText.clear();
    QVERIFY(!Clipboard::readPlainText(&huge, &errorText).has_value());
    QVERIFY(!errorText.isEmpty());

    QMimeData plain;
    plain.setText(QStringLiteral("two\r\nlines"));
    QCOMPARE(Clipboard::readPlainText(&plain, &errorText).value(), QStringLiteral("two\nlines"));
}

// ---------------------------------------------------------------- the clipboard of the tool

void AppToolContentClipboardTest::stateFollowsTheClipboard()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    pdf::PDFAppEditContentClipboardState* state = H::state(context);
    QVERIFY(state);
    QCOMPARE(state->getSessionId().size(), Clipboard::INSTANCE_ID_SIZE);

    QGuiApplication::clipboard()->clear();
    H::settle();
    QVERIFY(!state->canPaste());

    QSignalSpy changed(state, &pdf::PDFAppEditContentClipboardState::changed);
    QMimeData* own = new QMimeData();
    own->setData(QString::fromLatin1(Clipboard::MIME_TYPE), ClipboardTestBytes::valid());
    H::setClipboard(own);
    QTRY_VERIFY(state->hasOwnFormat());
    QVERIFY(!state->hasText());
    QVERIFY(state->canPaste());
    QVERIFY(changed.count() >= 1);

    QMimeData* text = new QMimeData();
    text->setText(QStringLiteral("plain"));
    H::setClipboard(text);
    QTRY_VERIFY(!state->hasOwnFormat());
    QVERIFY(state->hasText());

    // A new session (a new version of the document) gets a new identifier: its old copies are foreign content
    const QByteArray sessionId = state->getSessionId();
    context->reloadDocument(H::createFindDocument());
    H::settle();
    QVERIFY(state->getSessionId() != sessionId);

    H::finish(context);
}

void AppToolContentClipboardTest::actionsAnswerApplicationCommands()
{
    using H = ClipboardTestHelper;
    using C = pdf::PDFAppCommands;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QGuiApplication::clipboard()->clear();
    H::settle();

    // Nothing selected, nothing on the clipboard
    QCOMPARE(context->getApplicationCommandState(C::copy()), pdf::PDFAppToolCommandState::Disabled);
    QCOMPARE(context->getApplicationCommandState(C::cut()), pdf::PDFAppToolCommandState::Disabled);
    QCOMPARE(context->getApplicationCommandState(C::paste()), pdf::PDFAppToolCommandState::Disabled);
    QCOMPARE(context->getApplicationCommandState(C::pasteInPlace()), pdf::PDFAppToolCommandState::Disabled);
    QCOMPARE(context->getApplicationCommandState(C::find()), pdf::PDFAppToolCommandState::Enabled);

    context->getSelection()->setNode(H::nodes(context, pdf::PDFContentNodeKind::Path).front());
    QCOMPARE(context->getApplicationCommandState(C::copy()), pdf::PDFAppToolCommandState::Enabled);
    QCOMPARE(context->getApplicationCommandState(C::cut()), pdf::PDFAppToolCommandState::Enabled);

    QMimeData* text = new QMimeData();
    text->setText(QStringLiteral("plain"));
    H::setClipboard(text);
    QTRY_COMPARE(context->getApplicationCommandState(C::paste()), pdf::PDFAppToolCommandState::Enabled);
    QCOMPARE(context->getApplicationCommandState(C::pasteInPlace()), pdf::PDFAppToolCommandState::Enabled);

    // Preview pauses the editing: Copy stays, Cut and Paste go
    context->setPreviewActive(true);
    QCOMPARE(context->getApplicationCommandState(C::copy()), pdf::PDFAppToolCommandState::Enabled);
    QCOMPARE(context->getApplicationCommandState(C::cut()), pdf::PDFAppToolCommandState::Disabled);
    QCOMPARE(context->getApplicationCommandState(C::paste()), pdf::PDFAppToolCommandState::Disabled);
    context->setPreviewActive(false);

    // The rows of the context menu in the group of the clipboard
    const std::vector<const pdf::PDFAppEditContentActionEntry*> menu = registry->getMenuActions(QString::fromLatin1(pdf::PDFAppEditContentMenuIds::CONTEXT));
    QStringList clipboardRows;
    for (const pdf::PDFAppEditContentActionEntry* entry : menu)
    {
        const std::optional<pdf::PDFAppEditContentActionEntry::Placement> placement = Registry::findPlacement(entry->getPlacements(), QString::fromLatin1(pdf::PDFAppEditContentMenuIds::CONTEXT));
        if (placement && placement->group == pdf::PDFAppEditContentMenuIds::GROUP_CLIPBOARD && entry->getId() != QLatin1String(Ids::DELETE_SELECTION))
        {
            clipboardRows << entry->getTitle(context);
        }
    }
    QCOMPARE(clipboardRows, QStringList({ QStringLiteral("Cut"), QStringLiteral("Copy"), QStringLiteral("Paste"), QStringLiteral("Paste in Place") }));

    H::finish(context);
}

void AppToolContentClipboardTest::copyPastePathBetweenPages()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));

    // Copy the square 10 10 50 50 of page 0: the own format with the node, the page, its box, no text
    const pdf::PDFContentNodeReference square = H::nodes(context, pdf::PDFContentNodeKind::Path).front();
    context->getSelection()->setNode(square);
    QVERIFY(H::runAction(context, Ids::COPY));
    const std::optional<ClipboardData> data = Clipboard::readMimeData(QGuiApplication::clipboard()->mimeData(), nullptr);
    QVERIFY(data.has_value());
    QCOMPARE(data->nodes, std::vector<pdf::PDFContentNodeReference>({ square }));
    QCOMPARE(data->pageIndex, pdf::PDFInteger(0));
    QCOMPARE(data->selectionBox, QRectF(10, 10, 50, 50));
    QCOMPARE(data->instanceId, Clipboard::getInstanceId());
    QCOMPARE(data->sessionId, H::state(context)->getSessionId());
    QVERIFY(data->plainText.isEmpty());

    // The content itself (FX5): the square in the default state, one object of the content, no wrap
    const std::optional<pdf::PDFContentFragment> fragment = pdf::PDFContentFragment::read(data->content, nullptr);
    QVERIFY(fragment.has_value());
    QCOMPARE(fragment->getData().content.simplified(), QByteArrayLiteral("10 10 50 50 re f"));
    QCOMPARE(fragment->getData().wraps, std::vector<bool>({ false }));
    QCOMPARE(fragment->getData().box, QRectF(10, 10, 50, 50));

    // Paste in Place on page 1: a new path at the same coordinates
    QVERIFY(H::showPage(context, 1));
    QCOMPARE(H::nodes(context, pdf::PDFContentNodeKind::Path).size(), size_t(1));
    QVERIFY(H::runAction(context, Ids::PASTE_IN_PLACE));
    std::vector<pdf::PDFContentNodeReference> paths = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*context->getContainer(), paths.back().node), QRectF(10, 10, 50, 50));

    // Paste without a view: into the middle of the page [0 0 200 200] - the center (35, 35) of the box moves to (100, 100)
    QVERIFY(H::runAction(context, Ids::PASTE));
    paths = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(3));
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*context->getContainer(), paths.back().node), QRectF(75, 75, 50, 50));

    // Each paste is one undo step of the session
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(2));
    H::finish(context);
}

void AppToolContentClipboardTest::cutCopiesTheChangeableAndDeletes()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("10 10 5 5 re f 20 20 5 5 re f") }), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));

    // Two squares selected, the first one locked: Cut copies and deletes the second one only (R7-4)
    const std::vector<pdf::PDFContentNodeReference> squares = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(squares.size(), size_t(2));
    context->getSession()->setNodeLocked(squares[0], true);
    context->getSelection()->setNodes(squares);
    QVERIFY(H::runAction(context, Ids::CUT));
    H::settle();

    const std::optional<ClipboardData> data = Clipboard::readMimeData(QGuiApplication::clipboard()->mimeData(), nullptr);
    QVERIFY(data.has_value());
    QCOMPARE(data->nodes, std::vector<pdf::PDFContentNodeReference>({ squares[1] }));
    QCOMPARE(data->selectionBox, QRectF(20, 20, 5, 5));
    const std::vector<pdf::PDFContentNodeReference> left = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(left, std::vector<pdf::PDFContentNodeReference>({ squares[0] }));

    // The cut node is gone from the session, the clipboard has its content (FX5): Paste in Place brings it back at its
    // place, a new object of the page, without a notice
    QVERIFY(!data->content.isEmpty());
    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QVERIFY(H::runAction(context, Ids::PASTE_IN_PLACE));
    const std::vector<pdf::PDFContentNodeReference> pasted = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(pasted.size(), size_t(2));
    QCOMPARE(pasted.front(), squares[0]);
    QVERIFY(pasted.back() != squares[1]);
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*context->getContainer(), pasted.back().node), QRectF(20, 20, 5, 5));
    QCOMPARE(notices.count(), 0);
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(2));

    H::finish(context);
}

void AppToolContentClipboardTest::damagedClipboardPastesNothing()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));

    // The own format with a node count beyond its data, and a text beside it: nothing is pasted, a notice says why
    QMimeData* damaged = new QMimeData();
    damaged->setData(QString::fromLatin1(Clipboard::MIME_TYPE), ClipboardTestBytes::header(1, 1) + ClipboardTestBytes::record("NODE", ClipboardTestBytes::u32(5)));
    damaged->setText(QStringLiteral("text beside"));
    H::setClipboard(damaged);
    QTRY_VERIFY(H::state(context)->canPaste());

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    const quint64 version = context->getContainer()->getVersion();
    QVERIFY(H::runAction(context, Ids::PASTE));
    QVERIFY(H::runAction(context, Ids::PASTE_IN_PLACE));
    QCOMPARE(context->getContainer()->getVersion(), version);
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(0));
    QCOMPARE(notices.count(), 2);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.id, QStringLiteral("clipboard"));
    QCOMPARE(notice.severity, pdf::PDFAppEditContentNoticeRequest::Severity::Warning);
    QCOMPARE(notice.title, QStringLiteral("Nothing was pasted"));

    // Nodes named by the content of another session (the same instance, a foreign session identifier) are not copied
    ClipboardData foreign;
    foreign.instanceId = Clipboard::getInstanceId();
    foreign.sessionId = Clipboard::createIdentifier();
    foreign.nodes = { H::nodes(context, pdf::PDFContentNodeKind::Path).front() };
    foreign.selectionBox = QRectF(10, 10, 50, 50);
    QMimeData* other = new QMimeData();
    Clipboard::fillMimeData(other, foreign);
    H::setClipboard(other);
    QVERIFY(H::runAction(context, Ids::PASTE));
    QCOMPARE(context->getContainer()->getVersion(), version);
    QCOMPARE(notices.count(), 3);

    // A record CONT, which is no fragment (FX5, hostile input): nothing is pasted, not even the text beside it, and a notice
    // says why (FX9, R11-17: the version 1 with a record count beyond its limit - damaged; a newer version is no damage)
    ClipboardData damagedContent = foreign;
    damagedContent.content = QByteArrayLiteral("PDF4QTFR") + ClipboardTestBytes::u32(1) + QByteArray(4, '\xFF');
    damagedContent.plainText = QStringLiteral("text beside");
    QMimeData* withContent = new QMimeData();
    Clipboard::fillMimeData(withContent, damagedContent);
    H::setClipboard(withContent);
    QVERIFY(H::runAction(context, Ids::PASTE_IN_PLACE));
    QCOMPARE(context->getContainer()->getVersion(), version);
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(0));
    QCOMPARE(notices.count(), 4);
    QCOMPARE(notices.at(3).at(0).value<pdf::PDFAppEditContentNoticeRequest>().title, QStringLiteral("Nothing was pasted"));

    H::finish(context);
}

void AppToolContentClipboardTest::pasteAfterTheSourceIsClosed()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();

    // The copy of a square in one tool session, which then closes
    QPointer<Context> source = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(source, 0));
    source->getSelection()->setNode(H::nodes(source, pdf::PDFContentNodeKind::Path).front());
    QVERIFY(H::runAction(source, Ids::COPY));
    pdf::PDFDeferredDeletion::retire(source.data());
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!source);

    // The clipboard keeps the whole data (no delayed rendering): it is read after the source is gone
    const std::optional<ClipboardData> data = Clipboard::readMimeData(QGuiApplication::clipboard()->mimeData(), nullptr);
    QVERIFY(data.has_value());
    QCOMPARE(data->selectionBox, QRectF(10, 10, 50, 50));

    // Another document, opened after the source was closed: the content of the clipboard is pasted (FX5); without a view
    // into the middle of the page [0 0 200 200] - the center (35, 35) of the box moves to (100, 100)
    QVERIFY(!data->content.isEmpty());
    QPointer<Context> target = new Context(H::createDocument({ QByteArrayLiteral("150 150 10 10 re f") }), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(target, 0));
    QSignalSpy notices(target.data(), &Context::noticeRequested);
    QVERIFY(H::runAction(target, Ids::PASTE));
    std::vector<pdf::PDFContentNodeReference> paths = H::nodes(target, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*target->getContainer(), paths.back().node), QRectF(75, 75, 50, 50));
    QCOMPARE(notices.count(), 0);
    QCOMPARE(target->getSession()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(target->getSession()->getUndoStack()->getUndoText(), QStringLiteral("Paste 1 Object(s)"));

    // Another instance: the clipboard as bytes only (what the platform clipboard gives a second process), read by a fresh
    // context of a third document - Paste in Place at the coordinates of the copy
    const QByteArray bytes = QGuiApplication::clipboard()->mimeData()->data(QString::fromLatin1(Clipboard::MIME_TYPE));
    H::finish(target);
    QMimeData* foreign = new QMimeData();
    foreign->setData(QString::fromLatin1(Clipboard::MIME_TYPE), bytes);
    H::setClipboard(foreign);

    QPointer<Context> instance = new Context(H::createDocument({ QByteArrayLiteral("1 1 1 1 re f") }), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(instance, 0));
    QTRY_VERIFY(H::state(instance)->canPaste());
    QVERIFY(H::runAction(instance, Ids::PASTE_IN_PLACE));
    paths = H::nodes(instance, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*instance->getContainer(), paths.back().node), QRectF(10, 10, 50, 50));

    H::finish(instance);
}

void AppToolContentClipboardTest::copyOfATextHasItsText()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (first) Tj 0 -14 Td (line) Tj ET\n"
                                                                                  "q BT /F1 10 Tf 10 100 Td (inner) Tj ET Q\n") }),
                                            pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));

    // A text of two lines and a group with a text inside, selected in the reverse order: the text in the order of the
    // content, one line feed between the objects
    std::vector<pdf::PDFContentNodeReference> selection = H::nodes(context, pdf::PDFContentNodeKind::Group);
    selection.push_back(H::nodes(context, pdf::PDFContentNodeKind::TextObject).front());
    context->getSelection()->setNodes(selection);
    QVERIFY(H::runAction(context, Ids::COPY));

    QCOMPARE(QGuiApplication::clipboard()->mimeData()->text(), QStringLiteral("first\nline\ninner"));
    const std::optional<ClipboardData> data = Clipboard::readMimeData(QGuiApplication::clipboard()->mimeData(), nullptr);
    QVERIFY(data.has_value());
    QCOMPARE(data->plainText, QStringLiteral("first\nline\ninner"));
    QCOMPARE(data->nodes.size(), size_t(2));
    QCOMPARE(data->nodes.front(), H::nodes(context, pdf::PDFContentNodeKind::TextObject).front());
    H::finish(context);
}

void AppToolContentClipboardTest::pasteOfPlainTextMakesAText()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("10 10 5 5 re f") }), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    if (const char* reason = H::getAddTextGap(context))
    {
        H::finish(context);
        QSKIP(reason);
    }

    // A plain text of another application with CR LF and a tab: one new text object of two lines
    QMimeData* text = new QMimeData();
    text->setText(QStringLiteral("pasted\tword\r\nsecond"));
    H::setClipboard(text);
    QVERIFY(H::runAction(context, Ids::PASTE));
    const std::vector<pdf::PDFContentNodeReference> texts = H::nodes(context, pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(1));
    QCOMPARE(pdf::PDFContentTextCommands::getModel(context->getSession(), texts.front()).getText(), QStringLiteral("pasted word\nsecond"));
    H::finish(context);
}

void AppToolContentClipboardTest::dropOfPlainText()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    const std::vector<const pdf::PDFAppEditContentDropEntry*> drops = registry->getDrops();
    QCOMPARE(drops.size(), size_t(1));
    const pdf::PDFAppEditContentDropEntry* drop = drops.front();

    // A text without files and images; a file and an image are the drops of stage E3
    QMimeData text;
    text.setText(QStringLiteral("dropped"));
    QVERIFY(drop->canDrop(&text));
    QMimeData file;
    file.setText(QStringLiteral("file:///a.png"));
    file.setUrls({ QUrl(QStringLiteral("file:///a.png")) });
    QVERIFY(!drop->canDrop(&file));
    QMimeData image;
    image.setImageData(QImage(2, 2, QImage::Format_RGB32));
    image.setText(QStringLiteral("x"));
    QVERIFY(!drop->canDrop(&image));
    QVERIFY(!drop->canDrop(nullptr));

    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("10 10 5 5 re f") }), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));

    // A text of nothing but white space is taken (the drop is the tool's) and pastes nothing, with a notice
    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QMimeData blank;
    blank.setText(QStringLiteral("  "));
    QVERIFY(drop->drop(context, &blank, QPointF(50, 50)));
    QCOMPARE(notices.count(), 1);

    if (const char* reason = H::getAddTextGap(context))
    {
        H::finish(context);
        QSKIP(reason);
    }

    // The command runs from the event loop (inside of the drop event nothing changes); the first base line starts at the
    // point of the drop
    QVERIFY(drop->drop(context, &text, QPointF(50, 60)));
    QCOMPARE(H::nodes(context, pdf::PDFContentNodeKind::TextObject).size(), size_t(0));
    H::settle();
    const std::vector<pdf::PDFContentNodeReference> texts = H::nodes(context, pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(1));
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(context->getSession(), texts.front());
    QCOMPARE(model.getText(), QStringLiteral("dropped"));
    const QPointF origin = model.getMatrix().map(model.getItems().front().textMatrix.map(QPointF(0, 0)));
    QVERIFY(qAbs(origin.x() - 50.0) < 0.001);
    QVERIFY(qAbs(origin.y() - 60.0) < 0.001);
    H::finish(context);
}

// ---------------------------------------------------------------- Find and Replace

void AppToolContentClipboardTest::findPanelOfTheFrame()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));

    // The texts of panel-find (pe2_figma_texts.md 10) word by word
    QWidget host;
    host.resize(800, 600);
    pdf::PDFAppEditContentFindPanel* panel = new pdf::PDFAppEditContentFindPanel(context, &host);
    host.show();
    QVERIFY(!panel->isVisible());
    QCOMPARE(panel->width(), 404);
    QCOMPARE(panel->getFindField()->parentWidget(), panel);
    QCOMPARE(panel->getMatchCaseChip()->text(), QStringLiteral("Match case"));
    QCOMPARE(panel->getWholeWordsChip()->text(), QStringLiteral("Whole words"));
    QCOMPARE(panel->getScopeControl()->getCount(), 2);
    QCOMPARE(panel->getPreviousButton()->text(), QStringLiteral("Previous"));
    QCOMPARE(panel->getNextButton()->text(), QStringLiteral("Next"));
    QCOMPARE(panel->getReplaceButton()->text(), QStringLiteral("Replace"));
    QCOMPARE(panel->getReplaceAllButton()->text(), QStringLiteral("Replace All"));
    QCOMPARE(panel->getCloseButton()->accessibleName(), QStringLiteral("Close"));
    QVERIFY(panel->getReplaceButton()->property(pdf::PDFWidgetStyleProperties::PRIMARY).toBool());
    QVERIFY(!panel->getNextButton()->property(pdf::PDFWidgetStyleProperties::PRIMARY).toBool());
    QVERIFY(panel->getMatchCaseChip()->property(pdf::PDFWidgetStyleProperties::OPTION).toBool());
    QStringList labels;
    for (const pdf::PDFLabel* label : panel->findChildren<pdf::PDFLabel*>())
    {
        labels << label->text();
    }
    QVERIFY(labels.contains(QStringLiteral("Find and Replace")));
    QVERIFY(labels.contains(QStringLiteral("Find")));
    QVERIFY(labels.contains(QStringLiteral("Replace with")));
    QCOMPARE(panel->getCounterLabel()->text(), QStringLiteral("A replacement keeps the font and the position of its line; the rest of the line moves."));

    // Ctrl+F shows it with the focus in the field; Esc closes it
    H::controller(context)->showAndFocus();
    H::settle();
    QVERIFY(panel->isVisible());
    QTRY_VERIFY(panel->getFindField()->hasFocus());
    QTest::keyClicks(panel->getFindField(), QStringLiteral("revenue"));
    QCOMPARE(H::controller(context)->getQuery(), QStringLiteral("revenue"));
    QTest::keyClick(panel->getFindField(), Qt::Key_Escape);
    H::settle();
    QVERIFY(!panel->isVisible());
    QVERIFY(!H::controller(context)->isPanelVisible());

    H::finish(context);
}

void AppToolContentClipboardTest::findActionShowsAndHidesThePanel()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    const pdf::PDFAppEditContentActionEntry* find = registry->findAction(QString::fromLatin1(Ids::FIND));
    QVERIFY(find);
    QVERIFY(find->isCheckable());
    QVERIFY(!find->isChecked(context));
    const std::optional<pdf::PDFAppEditContentActionEntry::Placement> placement = Registry::findPlacement(find->getPlacements(), QString::fromLatin1(pdf::PDFAppEditContentMenuIds::TOOLBAR));
    QVERIFY(placement.has_value());
    QCOMPARE(placement->group, pdf::PDFAppEditContentMenuIds::GROUP_TOOLBAR_MODES);
    QCOMPARE(placement->order, 200);

    // search.find of the application is the same toggle; the option is the state (the toolbar follows its change)
    QVERIFY(context->handleApplicationCommand(pdf::PDFAppCommands::find()));
    H::settle();
    QVERIFY(find->isChecked(context));
    QVERIFY(context->getOptions()->getBool(QString::fromLatin1(Controller::OPTION_PANEL_SHOWN)));
    QVERIFY(H::runAction(context, Ids::FIND));
    QVERIFY(!find->isChecked(context));
    H::finish(context);
}

void AppToolContentClipboardTest::findCountsInTheDocument()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));

    // Page 0 has two matches, page 1 one: "Match 1 of 2 on this page · 3 in the document." (owner 2026-11-28: also with
    // This page)
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("revenue"));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(2));
    QCOMPARE(find->getCurrentIndex(), 0);
    QVERIFY(H::waitForCount(find));
    QCOMPARE(*find->getDocumentCount(), qint64(3));
    QCOMPARE(find->getCounterText(), QStringLiteral("Match 1 of 2 on this page · 3 in the document. A replacement keeps the font and the position of its line; the rest of the line moves."));

    // Next, next (This page: back to the first one)
    find->findNext();
    QCOMPARE(find->getCurrentIndex(), 1);
    QCOMPARE(context->getSelection()->getNodes(), std::vector<pdf::PDFContentNodeReference>({ H::nodes(context, pdf::PDFContentNodeKind::TextObject).front() }));
    find->findNext();
    QCOMPARE(find->getCurrentIndex(), 0);

    // Replace All of the page (one undo step): the edited page counts from its edited text, the other one from the
    // document
    find->setReplacement(QStringLiteral("sales"));
    find->replaceAll();
    H::settle();
    QCOMPARE(H::text(context, 0), QStringLiteral("sales one sales"));
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(find->getCounterText(), QStringLiteral("2 matches replaced."));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(0));
    QCOMPARE(*find->getDocumentCount(), qint64(1));

    // A new query drops the old count
    find->setQuery(QStringLiteral("sales"));
    QVERIFY(!find->getDocumentCount().has_value());
    QVERIFY(H::waitForCount(find));
    QCOMPARE(*find->getDocumentCount(), qint64(2));
    H::finish(context);
}

void AppToolContentClipboardTest::findSkipsHiddenText()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (revenue) Tj ET\n"
                                                                                  "BT /F1 10 Tf 10 100 Td (revenue) Tj ET\n"
                                                                                  "BT /F1 10 Tf 10 50 Td (revenue) Tj ET\n") }),
                                            pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));

    // FX9, R11-14: the search follows the changes while the panel is shown
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("revenue"));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(3));

    // One text hidden in the editor: not found (editorStateChanged of its node)
    const std::vector<pdf::PDFContentNodeReference> texts = H::nodes(context, pdf::PDFContentNodeKind::TextObject);
    context->getSession()->setNodeHidden(texts[0], true);
    H::settle();
    QCOMPARE(find->getMatches().size(), size_t(2));

    // Two hidden at once (one signal with a reference without a node: any node of the container)
    context->getSession()->setNodesHidden({ texts[1], texts[2] }, true);
    H::settle();
    QCOMPARE(find->getMatches().size(), size_t(0));
    H::finish(context);
}

void AppToolContentClipboardTest::findNextGoesToTheNextPage()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));

    // The GUI of the tool applies a page request (P14); here the test does
    QObject::connect(context.data(), &Context::pageRequested, context.data(), &Context::setPage);

    Controller* find = H::controller(context);
    find->setAllPages(true);
    find->setQuery(QStringLiteral("revenue"));
    H::search(context);
    QVERIFY(H::waitForCount(find));
    find->findNext();
    QCOMPARE(find->getCurrentIndex(), 1);

    // Behind the last match of page 0: the first match of page 1 - FX9, R11-5: its text object is selected (from the
    // event loop), as Next selects on one page
    find->findNext();
    QTRY_COMPARE(context->getPageIndex(), pdf::PDFInteger(1));
    QTRY_VERIFY(context->getContainer());
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(1));
    QCOMPARE(find->getCurrentIndex(), 0);
    H::settle();
    QCOMPARE(context->getSelection()->getNodes(), std::vector<pdf::PDFContentNodeReference>({ H::nodes(context, pdf::PDFContentNodeKind::TextObject).front() }));

    // Previous goes back to the last match of page 0, selected too
    find->findPrevious();
    QTRY_COMPARE(context->getPageIndex(), pdf::PDFInteger(0));
    QTRY_VERIFY(context->getContainer());
    H::search(context);
    QCOMPARE(find->getCurrentIndex(), 1);
    H::settle();
    QCOMPARE(context->getSelection()->getNodes(), std::vector<pdf::PDFContentNodeReference>({ H::nodes(context, pdf::PDFContentNodeKind::TextObject).front() }));
    H::finish(context);
}

void AppToolContentClipboardTest::replaceKeepsLockedText()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (revenue) Tj ET\n"
                                                                                  "BT /F1 10 Tf 10 100 Td (revenue) Tj ET\n") }),
                                            pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));

    // The first text is locked: its match is found, not replaced (R7-4)
    context->getSession()->setNodeLocked(H::nodes(context, pdf::PDFContentNodeKind::TextObject).front(), true);
    Controller* find = H::controller(context);
    find->setQuery(QStringLiteral("revenue"));
    find->setReplacement(QStringLiteral("x"));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(2));

    find->replaceCurrent();
    H::settle();
    QCOMPARE(H::text(context, 0), QStringLiteral("revenue"));
    QCOMPARE(H::text(context, 1), QStringLiteral("revenue"));
    QCOMPARE(find->getCounterText(), QStringLiteral("The match is in a locked text or in a text, which cannot be edited, and was kept."));

    find->replaceAll();
    H::settle();
    QCOMPARE(H::text(context, 0), QStringLiteral("revenue"));
    QCOMPARE(H::text(context, 1), QStringLiteral("x"));
    QCOMPARE(find->getCounterText(), QStringLiteral("1 match replaced. 1 match in locked or uneditable text kept."));
    H::finish(context);
}

void AppToolContentClipboardTest::replaceAllOverPagesIsOneStep()
{
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));

    // All pages: page 1 is not loaded - Replace All loads it (the counter shows the progress), then one macro
    Controller* find = H::controller(context);
    find->setAllPages(true);
    find->setQuery(QStringLiteral("revenue"));
    find->setReplacement(QStringLiteral("sales"));
    H::search(context);
    QVERIFY(!context->getSession()->getContainer(context->getSession()->getPageKey(1)));
    find->replaceAll();
    QElapsedTimer timer;
    timer.start();
    while ((find->isReplacing() || find->isCounting() || !context->getSession()->getUndoStack()->canUndo()) && timer.elapsed() < H::timeout(30000))
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    H::settle();

    const pdf::PDFContentContainerKey page1 = context->getSession()->getPageKey(1);
    QCOMPARE(H::text(context, 0), QStringLiteral("sales one sales"));
    QCOMPARE(pdf::PDFContentTextCommands::getModel(context->getSession(),
                                                   pdf::PDFContentNodeReference{ page1, pdf::PDFContentTextSearch::getTextObjects(*context->getSession()->getContainer(page1)).front() }).getText(),
             QStringLiteral("two sales"));
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(find->getCounterText(), QStringLiteral("3 matches replaced."));
    QCOMPARE(context->getSession()->getDirtyPages(), std::vector<pdf::PDFInteger>({ 0, 1 }));

    // One undo gives back both pages
    QVERIFY(context->getSession()->undo().has_value());
    QCOMPARE(H::text(context, 0), QStringLiteral("revenue one revenue"));
    QVERIFY(context->getSession()->getDirtyPages().empty());
    H::finish(context);
}

// ---------------------------------------------------------------- FX9 (review R11, R10)

void AppToolContentClipboardTest::replaceAllCanceledByAChange_data()
{
    QTest::addColumn<int>("change");
    QTest::newRow("query during the load") << 0;
    QTest::newRow("replacement") << 1;
    QTest::newRow("match case") << 2;
    QTest::newRow("scope") << 3;
    QTest::newRow("panel closed") << 4;
    QTest::newRow("query during the count") << 5;
}

void AppToolContentClipboardTest::replaceAllCanceledByAChange()
{
    // R11-1: Replace All over the pages takes the query, the replacement, the options and the scope of the press; a change of
    // any of them (and the close of the panel) before the pages are loaded or the count is there cancels it - nothing is
    // replaced, the counter says so
    using H = ClipboardTestHelper;
    QFETCH(int, change);
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));

    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setAllPages(true);
    find->setReplacement(QStringLiteral("sales"));
    find->setQuery(QStringLiteral("revenue"));
    const pdf::PDFContentContainerKey page1 = context->getSession()->getPageKey(1);
    if (change == 5)
    {
        // Nothing of the event loop ran: the count is not there, Replace All waits for it
        find->replaceAll();
        QCOMPARE(find->getCounterText(), QStringLiteral("Counting the matches in the document…"));
    }
    else
    {
        H::search(context);
        QVERIFY(H::waitForCount(find));
        QVERIFY(!context->getSession()->getContainer(page1));
        find->replaceAll();
        QVERIFY(find->isReplacing());
    }

    switch (change)
    {
        case 0:
        case 5:
            find->setQuery(QStringLiteral("rev"));
            break;
        case 1:
            find->setReplacement(QString());
            break;
        case 2:
            find->setMatchCase(true);
            break;
        case 3:
            find->setAllPages(false);
            break;
        default:
            find->setPanelVisible(false);
            break;
    }
    QVERIFY(!find->isReplacing());
    QCOMPARE(find->getCounterText(), QStringLiteral("Replace All was stopped, because the search was changed. Press Replace All again to replace the matches of the new search."));

    // The requested page loads on and the count ends: nothing is replaced
    QElapsedTimer timer;
    timer.start();
    while ((find->isCounting() || (change != 5 && !context->getSession()->getContainer(page1))) && timer.elapsed() < H::timeout(30000))
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    H::settle();
    QCOMPARE(H::text(context, 0), QStringLiteral("revenue one revenue"));
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(0));
    QVERIFY(context->getSession()->getDirtyPages().empty());
    H::finish(context);
}

void AppToolContentClipboardTest::copyAsksForTheCopyPermission()
{
    // R11-2 (ISO 32000-2, 7.6.4.2, Table 22): a document, which allows Modify (bit 4) and not the copy of text and graphics
    // (bit 5) - Copy and Cut write nothing to the clipboard, Cut deletes nothing; opened by the owner password, the copy is
    // there (the context alone has no document of the application: the permissions decide without the dialog)
    using H = ClipboardTestHelper;
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const uint32_t permissions = 0xFFFFFFFCu & ~uint32_t(pdf::PDFSecurityHandler::Permission::CopyContent);
    const std::unique_ptr<Registry> registry = H::createRegistry();
    for (const QString& password : { QString(), QStringLiteral("owner") })
    {
        const pdf::PDFDocumentPointer document = H::createEncryptedDocument(permissions, folder.path(), password);
        QVERIFY(document);
        QVERIFY(pdf::PDFAppDocumentPermissions::isAllowed(document.data(), pdf::PDFSecurityHandler::Permission::Modify));
        QCOMPARE(pdf::PDFAppDocumentPermissions::isAllowed(document.data(), pdf::PDFSecurityHandler::Permission::CopyContent), !password.isEmpty());

        QPointer<Context> context = new Context(document, pdf::PDFCMSPointer(), registry.get(), nullptr);
        QVERIFY(H::showPage(context, 0));
        const pdf::PDFContentNodeReference square = H::nodes(context, pdf::PDFContentNodeKind::Path).front();
        context->getSelection()->setNode(square);
        QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
        H::settle();

        QVERIFY(H::runAction(context, Ids::COPY));
        const QMimeData* mimeData = QGuiApplication::clipboard()->mimeData();
        QCOMPARE(mimeData->hasFormat(QString::fromLatin1(Clipboard::MIME_TYPE)), !password.isEmpty());
        if (password.isEmpty())
        {
            QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));

            // Cut: nothing on the clipboard, nothing deleted
            context->getSelection()->setNode(square);
            QVERIFY(H::runAction(context, Ids::CUT));
            H::settle();
            QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));
            QCOMPARE(H::nodes(context, pdf::PDFContentNodeKind::Path), std::vector<pdf::PDFContentNodeReference>({ square }));
            QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(0));
        }
        H::finish(context);
    }
}

void AppToolContentClipboardTest::copyInsideOfAForm()
{
    // R11-3: inside of a form drawn by "1 0 0 1 0 100 cm" the copied path lies in the default space of the page as its box
    // does (form 10 10 30 20 -> page 10 110 30 20), and the fill color it takes from the use of the form (1 0 0 rg in front
    // of Do) is copied with it - a Paste in Place on the page puts a red path at the place of the original, a Paste in
    // Place back into the form at its place there
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFormDocument(QByteArrayLiteral("q 1 0 0 rg 1 0 0 1 0 100 cm /Fm1 Do Q\n"), QByteArrayLiteral("10 10 30 20 re f\n")),
                                            pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::enterForm(context));

    const std::vector<pdf::PDFContentNodeReference> formPaths = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(formPaths.size(), size_t(1));
    context->getSelection()->setNode(formPaths.front());
    QVERIFY(H::runAction(context, Ids::COPY));
    const std::optional<ClipboardData> data = Clipboard::readMimeData(QGuiApplication::clipboard()->mimeData(), nullptr);
    QVERIFY(data.has_value());
    QCOMPARE(data->selectionBox, QRectF(10, 110, 30, 20));
    QVERIFY(!data->content.isEmpty());
    const std::optional<pdf::PDFContentFragment> fragment = pdf::PDFContentFragment::read(data->content, nullptr);
    QVERIFY(fragment.has_value());
    QCOMPARE(fragment->getData().box, QRectF(10, 110, 30, 20));
    QCOMPARE(fragment->getData().content.simplified(), QByteArrayLiteral("q 1 0 0 1 0 100 cm 1 0 0 rg 10 10 30 20 re f Q"));

    // On the page: at the place of the original, red
    context->setIsolationPath({ });
    H::settle();
    QVERIFY(H::runAction(context, Ids::PASTE_IN_PLACE));
    const std::vector<pdf::PDFContentNodeReference> pagePaths = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(pagePaths.size(), size_t(1));
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*context->getContainer(), pagePaths.back().node), QRectF(10, 110, 30, 20));
    QCOMPARE(H::getFillColor(context, pagePaths.back()), std::vector<pdf::PDFReal>({ 1.0, 0.0, 0.0 }));

    // Back into the form: at the place of the original there
    QVERIFY(H::enterForm(context));
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), context->getContainerKey(), context->getIsolationPath()).value_or(QTransform(2, 0, 0, 2, 0, 0)), QTransform(1, 0, 0, 1, 0, 100));
    QVERIFY(H::runAction(context, Ids::PASTE_IN_PLACE));
    const std::vector<pdf::PDFContentNodeReference> pasted = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(pasted.size(), size_t(2));
    // R12-2: the box of the pasted path is its box in the form (not the one of the fragment page 10 110 30 20)
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*context->getContainer(), pasted.back().node), QRectF(10, 10, 30, 20));

    // The written form: the original and the copy at 10 10 30 20 without a move (the page matrix of the fragment and the
    // matrix page -> form cancel), the copy red (the inherited fill of the form is unknown there: it sets its own)
    const QByteArray written = pdf::PDFContentStreamWriter::write(*context->getContainer()).content.simplified();
    QVERIFY2(written.count("10 10 30 20 re f") == 2 && !written.contains(" cm") && written.contains("1 0 0 rg"), written.constData());
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(2));
    H::finish(context);
}

void AppToolContentClipboardTest::pasteOfANewerFragment()
{
    // R11-17: a fragment of a newer version of the format is no damage - the reader says so, and the paste takes what the
    // clipboard has beside it (the nodes of this session here); damaged bytes still paste nothing
    using H = ClipboardTestHelper;
    using B = ClipboardTestBytes;
    bool isNewerVersion = false;
    QString errorText;
    const QByteArray newer = QByteArrayLiteral("PDF4QTFR") + B::u32(2) + B::u32(0);
    QVERIFY(!pdf::PDFContentFragment::read(newer, &errorText, &isNewerVersion).has_value());
    QVERIFY(isNewerVersion);
    QCOMPARE(errorText, QStringLiteral("The copied content was written by a newer version of PDF4QT."));
    QVERIFY(!pdf::PDFContentFragment::read(QByteArrayLiteral("PDF4QTFR") + B::u32(1) + QByteArray(4, '\xFF'), &errorText, &isNewerVersion).has_value());
    QVERIFY(!isNewerVersion);

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    ClipboardData data;
    data.instanceId = Clipboard::getInstanceId();
    data.sessionId = H::state(context)->getSessionId();
    data.pageIndex = 0;
    data.selectionBox = QRectF(10, 10, 50, 50);
    data.nodes = { H::nodes(context, pdf::PDFContentNodeKind::Path).front() };
    data.content = newer;
    QMimeData* mimeData = new QMimeData();
    Clipboard::fillMimeData(mimeData, data);
    H::setClipboard(mimeData);
    QTRY_VERIFY(H::state(context)->canPaste());

    QVERIFY(H::runAction(context, Ids::PASTE_IN_PLACE));
    const std::vector<pdf::PDFContentNodeReference> paths = H::nodes(context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QCOMPARE(pdf::PDFAppEditContentGeometryHelper::getNodeBoundingBox(*context->getContainer(), paths.back().node), QRectF(10, 10, 50, 50));
    H::finish(context);
}

void AppToolContentClipboardTest::findInFormsKeptByReplace()
{
    // R11-4: the page search finds the text of the form the page uses, at each use (two uses: two matches), at the place
    // of each use (the uses move by 0 100 and 100 0: the second is 100 right of and 100 below the first); Next selects the
    // use; Replace keeps them (a replacement in a form changes every page using it) and says so
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFormDocument(QByteArrayLiteral("BT /F1 10 Tf 10 180 Td (revenue) Tj ET\n"
                                                                                    "q 1 0 0 1 0 100 cm /Fm1 Do Q\n"
                                                                                    "q 1 0 0 1 100 0 cm /Fm1 Do Q\n"),
                                                                  QByteArrayLiteral("BT /F1 10 Tf 10 20 Td (revenue) Tj ET\n")),
                                            pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("revenue"));
    QElapsedTimer timer;
    timer.start();
    do
    {
        H::search(context);
    }
    while (find->getMatches().size() < 3 && timer.elapsed() < H::timeout(30000));

    const std::vector<pdf::PDFContentTextSearchMatch> matches = find->getMatches();
    QCOMPARE(matches.size(), size_t(3));
    QCOMPARE(find->getFormMatchCount(), 2);
    QVERIFY(!matches[0].isInForm());
    QVERIFY(matches[1].isInForm() && matches[2].isInForm());
    QCOMPARE(matches[1].container.kind, pdf::PDFContentContainerKey::Kind::Form);
    QVERIFY(qAbs(matches[1].boundingRect.left() - matches[0].boundingRect.left()) < 0.001);
    QVERIFY(qAbs(matches[2].boundingRect.left() - matches[1].boundingRect.left() - 100.0) < 0.001);
    QVERIFY(qAbs(matches[2].boundingRect.top() - matches[1].boundingRect.top() + 100.0) < 0.001);
    QVERIFY(qAbs(matches[1].boundingRect.width() - matches[0].boundingRect.width()) < 0.001);

    // Next selects the use of the form of the match
    find->findNext();
    QCOMPARE(find->getCurrentIndex(), 1);
    QCOMPARE(context->getSelection()->getNodes(), std::vector<pdf::PDFContentNodeReference>({ pdf::PDFContentNodeReference{ context->getContainerKey(), matches[1].formUse } }));
    QVERIFY(matches[1].formUse != matches[2].formUse);

    // Replace All of the page: the text of the page, the matches of the form kept
    find->setReplacement(QStringLiteral("sales"));
    find->replaceAll();
    H::settle();
    QCOMPARE(H::text(context, 0), QStringLiteral("sales"));
    QCOMPARE(find->getCounterText(), QStringLiteral("1 match replaced. 2 matches in forms were kept. Enter the form to change them."));
    const pdf::PDFContentContainerPointer form = context->getSession()->getContainer(matches[1].container);
    QCOMPARE(pdf::PDFContentTextCommands::getModel(context->getSession(), pdf::PDFContentNodeReference{ form->getKey(), pdf::PDFContentTextSearch::getTextObjects(*form).front() }).getText(),
             QStringLiteral("revenue"));
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(1));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(2));
    H::finish(context);
}

void AppToolContentClipboardTest::replacementRefusedBeforeLoading()
{
    // R11-6, zadani_overeni.md 6.2: a replacement with a bidirectional formatting character (U+202E) is never written - Replace
    // All stops at the press, before any page is loaded, and says why
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setAllPages(true);
    find->setQuery(QStringLiteral("revenue"));
    find->setReplacement(QStringLiteral("x") + QChar(0x202E) + QStringLiteral("y"));
    H::search(context);
    QVERIFY(H::waitForCount(find));

    find->replaceAll();
    QVERIFY(!find->isReplacing());
    QCOMPARE(find->getCounterText(), QStringLiteral("The replacement has a control or a direction character, which cannot be written into the page. Remove it from Replace with and press Replace again."));
    H::settle();
    QVERIFY(!context->getSession()->getContainer(context->getSession()->getPageKey(1)));
    QCOMPARE(H::text(context, 0), QStringLiteral("revenue one revenue"));
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(0));
    H::finish(context);
}

void AppToolContentClipboardTest::replacementWithAFallbackFontNotice()
{
    // R11-6 ("Frames against the plan" 20: the behavior of the plan, a fallback font with its notice): the Cyrillic Ж is not
    // in the simple font /F1 (no /Differences) - the replacement shows the notice of the typing (a fallback font made from a
    // system font; without any system font: no font has it)
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("revenue"));
    find->setReplacement(QString(QChar(0x0416)));
    H::search(context);

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    find->replaceCurrent();
    H::settle();
    QVERIFY(notices.count() >= 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    if (!pdftest::ContentTestFonts::hasFontWithFile())
    {
        QCOMPARE(notice.id, QStringLiteral("text-no-font"));
        QCOMPARE(notice.title, QStringLiteral("No font has the character “Ж”"));
    }
    else
    {
        QCOMPARE(notice.id, QStringLiteral("text-fallback-font"));
        QCOMPARE(notice.title, QStringLiteral("Fallback font used"));
    }
    H::finish(context);
}

void AppToolContentClipboardTest::replaceAllOneCommandPerText()
{
    // R11-9: Replace All of 1 000 matches in one text object of 51 000 glyphs is one command for the object - the session
    // applies one change (one model of the object built by the command), not one per match
    using H = ClipboardTestHelper;
    const QByteArray piece = QByteArrayLiteral("revenue") + QByteArray(43, 'a') + QByteArrayLiteral(" ");
    const QByteArray text = piece.repeated(1000);
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("BT /F1 1 Tf 0 100 Td (") + text + QByteArrayLiteral(") Tj ET\n") }), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("revenue"));
    find->setReplacement(QStringLiteral("sales"));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(1000));

    QSignalSpy changes(context->getSession(), &pdf::PDFContentEditSession::modelChanged);
    find->replaceAll();
    QCOMPARE(changes.count(), 1);
    H::settle();
    const QString expected = (QStringLiteral("sales") + QString(43, QLatin1Char('a')) + QStringLiteral(" ")).repeated(1000);
    QCOMPARE(H::text(context, 0), expected);
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(1));
    H::finish(context);
}

void AppToolContentClipboardTest::replaceAcrossTwoObjects()
{
    // R11-10: a match over two text objects (the second one starts where the first one ends: 10 + 4 letters x 4 = 26) - the
    // first part gets the replacement, the second part is deleted, one undo step
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (reve) Tj ET\nBT /F1 10 Tf 26 150 Td (nue x) Tj ET\n") }),
                                            pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("revenue"));
    find->setReplacement(QStringLiteral("sales"));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(1));
    QCOMPARE(find->getMatches().front().parts.size(), size_t(2));

    find->replaceAll();
    H::settle();
    QCOMPARE(H::text(context, 0), QStringLiteral("sales"));
    QCOMPARE(H::text(context, 1), QStringLiteral(" x"));
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(find->getCounterText(), QStringLiteral("1 match replaced."));
    H::finish(context);
}

void AppToolContentClipboardTest::searchOnlyWhilePanelShown()
{
    // R11-14: with the panel closed a change of the page is not searched; the panel opened searches again
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("revenue"));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(2));

    find->setPanelVisible(false);
    H::settle();
    context->getSession()->setNodeHidden(H::nodes(context, pdf::PDFContentNodeKind::TextObject).front(), true);
    H::settle();
    QCOMPARE(find->getMatches().size(), size_t(2));

    find->setPanelVisible(true);
    H::settle();
    QCOMPARE(find->getMatches().size(), size_t(0));
    H::finish(context);
}

void AppToolContentClipboardTest::currentMatchAnnounced()
{
    // R11-18 (zadani_gui.md 4.23): a new current match is announced, also when the selection stays the same text object;
    // R13-5: through the one announcement per turn of the canvas, the match part of the counter line only (no note, no
    // count of the document) - one announcement per Next; the status text of the frame -text-find-replace while the panel
    // is shown (item 15)
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createFindDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QWidget host;
    host.resize(800, 600);
    pdf::PDFAppEditContentCanvas* canvas = new pdf::PDFAppEditContentCanvas(context, &host);
    canvas->resize(800, 600);
    host.show();
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    pdf::PDFAppEditContentView* view = canvas->getView();
    QVERIFY(view);

    Controller* find = H::controller(context);
    find->showAndFocus();
    find->setQuery(QStringLiteral("revenue"));
    H::search(context);
    QCOMPARE(find->getStatusText(), QStringLiteral("Find and Replace · match 1 of 2 on this page · Enter goes to the next match"));
    H::settle();
    const int before = view->getAnnouncementCount();
    find->findNext();
    H::settle();

    QCOMPARE(find->getCurrentIndex(), 1);
    QCOMPARE(view->getAnnouncementCount(), before + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Match 2 of 2 on this page"));
    QCOMPARE(find->getStatusText(), QStringLiteral("Find and Replace · match 2 of 2 on this page · Enter goes to the next match"));
    find->setPanelVisible(false);
    QVERIFY(find->getStatusText().isEmpty());
    H::finish(context);
}

void AppToolContentClipboardTest::nextOverPagesCountsInSlices()
{
    // R13-8: 24 pages with "two revenue" and a square; the pages 1 - 23 are changed in the session, so their counts are not
    // known for their new versions. Next behind the one match of page 0 searches at most one slice of the session pages
    // (8) in its turn - not all 23 - and the move to page 1 follows, when the slices of the count have run
    using H = ClipboardTestHelper;
    constexpr int PAGE_COUNT = 24;
    constexpr int SLICE = 8;    // PDFAppEditContentFindController::SESSION_COUNT_SLICE
    QList<QByteArray> pages;
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        pages << QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (two revenue) Tj ET\n100 100 20 20 re f\n");
    }
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(pages), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    QObject::connect(context.data(), &Context::pageRequested, context.data(), &Context::setPage);

    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setAllPages(true);
    find->setQuery(QStringLiteral("revenue"));
    H::search(context);
    QVERIFY(H::waitForCount(find));
    QCOMPARE(find->getDocumentCount().value_or(-1), qint64(PAGE_COUNT));
    QCOMPARE(find->getMatches().size(), size_t(1));

    pdf::PDFContentEditSession* session = context->getSession();
    for (int page = 1; page < PAGE_COUNT; ++page)
    {
        const pdf::PDFContentContainerKey key = session->getPageKey(page);
        QString errorText;
        QVERIFY2(session->loadContainer(key, nullptr, &errorText), qPrintable(errorText));
        pdf::PDFContentNodeReference path;
        for (const pdf::PDFContentNodePointer& child : session->getContainer(key)->getRoot()->getChildren())
        {
            if (child->getKind() == pdf::PDFContentNodeKind::Path)
            {
                path = pdf::PDFContentNodeReference{ key, child->getId() };
            }
        }
        QVERIFY(path.isValid());
        QVERIFY(context->execute(pdf::PDFContentCommandFactory::createDelete({ path })));
    }
    QCOMPARE(session->getDirtyPages().size(), size_t(PAGE_COUNT - 1));

    const int before = find->getContainerSearchCount();
    find->findNext();
    const int searched = find->getContainerSearchCount() - before;
    QVERIFY2(searched <= SLICE, qPrintable(QStringLiteral("%1 pages searched in one turn").arg(searched)));
    QTRY_COMPARE(context->getPageIndex(), pdf::PDFInteger(1));
    H::finish(context);
}

void AppToolContentClipboardTest::replaceAllOverPagesShowsTheNotice()
{
    // R11-6 ("Frames against the plan" 20: a fallback font with its notice): the shown page 0 has no match, page 1 has
    // "two revenue" in the simple font /F1 - Replace All of All pages with the Cyrillic Ж writes it on page 1 in a fallback
    // font (without any system font: without a font) and shows that notice, though the shown page has no match
    using H = ClipboardTestHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (no match here) Tj ET\n"),
                                                                QByteArrayLiteral("BT /F1 10 Tf 10 150 Td (two revenue) Tj ET\n") }),
                                            pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setAllPages(true);
    find->setQuery(QStringLiteral("revenue"));
    find->setReplacement(QString(QChar(0x0416)));
    H::search(context);
    QCOMPARE(find->getMatches().size(), size_t(0));

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    find->replaceAll();
    QElapsedTimer timer;
    timer.start();
    while ((find->isReplacing() || find->isCounting() || !context->getSession()->getUndoStack()->canUndo()) && timer.elapsed() < H::timeout(30000))
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    H::settle();
    QCOMPARE(context->getSession()->getDirtyPages(), std::vector<pdf::PDFInteger>({ 1 }));

    const bool hasFonts = pdftest::ContentTestFonts::hasFontWithFile();
    const QString expectedId = hasFonts ? QStringLiteral("text-fallback-font") : QStringLiteral("text-no-font");
    const QString expectedTitle = hasFonts ? QStringLiteral("Fallback font used") : QStringLiteral("No font has the character “Ж”");
    bool isShown = false;
    for (const QList<QVariant>& arguments : notices)
    {
        const pdf::PDFAppEditContentNoticeRequest notice = arguments.at(0).value<pdf::PDFAppEditContentNoticeRequest>();
        isShown = isShown || (notice.id == expectedId && notice.title == expectedTitle);
    }
    QVERIFY(isShown);
    H::finish(context);
}

void AppToolContentClipboardTest::findCountsThroughTheReplacedObjects()
{
    // R12-6: three pages of "AB" in /F1 (no /ToUnicode: A and B by WinAnsiEncoding), only page 0 shown. A of /F1 gets the
    // Unicode value X for the whole font (SetGlyphUnicode): "XB" is in the document three times - on the shown page (its
    // edited text) and on the two pages never loaded (the index of the document with the replaced font) - and "AB" no
    // more; the undo gives the old counts back
    using H = ClipboardTestHelper;
    const QByteArray page = QByteArrayLiteral("BT /F1 10 Tf 20 30 Td (AB) Tj ET\n");
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument({ page, page, page }), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context, 0));
    QVERIFY(H::hasTextModel(context));
    Controller* find = H::controller(context);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("AB"));
    H::search(context);
    QVERIFY(H::waitForCount(find));
    QCOMPARE(find->getDocumentCount().value_or(-1), qint64(3));

    const pdf::PDFContentNodeReference text = H::nodes(context, pdf::PDFContentNodeKind::TextObject).front();
    QVERIFY(context->execute(pdf::PDFContentTextCommands::createSetGlyphUnicode(text, 0, QStringLiteral("X"))));
    QCOMPARE(H::text(context, 0), QStringLiteral("XB"));
    find->setQuery(QStringLiteral("XB"));
    H::search(context);
    QVERIFY(H::waitForCount(find));
    QCOMPARE(find->getDocumentCount().value_or(-1), qint64(3));
    find->setQuery(QStringLiteral("AB"));
    H::search(context);
    QVERIFY(H::waitForCount(find));
    QCOMPARE(find->getDocumentCount().value_or(-1), qint64(0));

    QVERIFY(context->getSession()->undo().has_value());
    H::search(context);
    QVERIFY(H::waitForCount(find));
    QCOMPARE(find->getDocumentCount().value_or(-1), qint64(3));
    H::finish(context);
}

QTEST_MAIN(AppToolContentClipboardTest)

#include "tst_apptoolcontentclipboardtest.moc"
