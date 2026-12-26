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

#include "appasyncdialogs.h"
#include "appdocumentfixture.h"
#include "testsessions.h"

#include "pdfappannotationcontroller.h"
#include "pdfappannotationstylestorage.h"
#include "pdfappcommand.h"
#include "pdfappcommandline.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentcommands.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentloader.h"
#include "pdfappleaveflow.h"
#include "pdfappdocumentpage.h"
#include "pdfappdocumentregistry.h"
#include "pdfappdocumentstatusbar.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappfiledrop.h"
#include "pdfapphomebasepage.h"
#include "pdfappnavigator.h"
#include "pdfappsessionend.h"
#include "pdfapproutetable.h"
#include "pdfappfloatingbar.h"
#include "pdfappmcpcontroller.h"
#include "pdfappmcphost.h"
#include "pdfappmcppermissions.h"
#include "pdfappundostack.h"
#include "pdfappworkspace.h"
#include "pdfrecentrepository.h"
#include "pdfsettingdefinitions.h"
#include "pdfworkspacerepository.h"

#include "pdfmcpassistants.h"
#include "pdfmcpcall.h"

#include "pdfcomponentpanels.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdflockeddocumentpicture.h"
#include "pdfmessagebox.h"
#include "pdfstylepainter.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include "pdfannotationstyle.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfsecurityhandler.h"
#include "pdfutils.h"
#include "pdfwidgetannotation.h"
#include "pdfoptionalcontent.h"

#include <QClipboard>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileOpenEvent>
#include <QJsonArray>
#include <QJsonObject>
#include <QStackedWidget>
#include <QSemaphore>
#include <QThreadPool>
#include <QMimeData>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QtTest>

#include <functional>
#include <optional>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <set>

/// Helpers of the test of package A
class AppDocumentTestHelper
{
public:
    AppDocumentTestHelper() = delete;

    /// Waits until the document has left the state Loading
    static bool waitLoaded(pdf::PDFAppDocumentTab* tab, int timeout = 30000)
    {
        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        QElapsedTimer timer;
        timer.start();
        while (guard && guard->getDocument() && guard->getDocument()->getState() == pdf::PDFAppDocumentState::Loading && timer.elapsed() < timeout)
        {
            QTest::qWait(5);
        }
        pdftest::AppDocumentFixture::settle();
        return guard && guard->getDocument() && guard->getDocument()->getState() != pdf::PDFAppDocumentState::Loading;
    }

    /// The recent row of the file (an empty row, if there is none)
    static pdf::PDFRecentFile recent(pdftest::AppDocumentFixture& fixture, const QString& path)
    {
        return fixture.context->getRecent().getFile(path).value_or(pdf::PDFRecentFile());
    }

    /// A deliberate synchronous deletion by the test body (the order of the destructors, a deletion from a signal):
    /// the synchronous deletion detector of step A is quiet for it (lesson 2 of PA0)
    template<typename T>
    static void deleteNow(T* object)
    {
        pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
        delete object;
    }

    /// Allows the assistant everything (the settings of MCP) and waits until the host of the context has them
    static bool allowAssistant(pdftest::AppDocumentFixture& fixture)
    {
        pdf::PDFAppMcpController* controller = fixture.context->getMcpController();
        pdf::PDFAppMcpHost* host = controller ? controller->getHost() : nullptr;
        if (!host)
        {
            return false;
        }

        const QString allow = pdf::PDFAppMcpPermissions::getName(pdf::PDFAppMcpPermission::Allow);
        for (const QString& key : { pdf::PDFSettingKeys::mcpPermissionRead(), pdf::PDFSettingKeys::mcpPermissionEdit(), pdf::PDFSettingKeys::mcpPermissionFiles() })
        {
            if (fixture.context->getSettings().setValue(key, allow).isError())
            {
                return false;
            }
        }

        QElapsedTimer timer;
        timer.start();
        const pdf::PDFAppMcpPermissionKind kinds[] = { pdf::PDFAppMcpPermissionKind::Read, pdf::PDFAppMcpPermissionKind::Edit, pdf::PDFAppMcpPermissionKind::Files };
        for (pdf::PDFAppMcpPermissionKind kind : kinds)
        {
            while (host->getPermissions().get(kind) != pdf::PDFAppMcpPermission::Allow)
            {
                if (timer.elapsed() > 10000 * pdftest::AppDocumentFixture::getTimeoutFactor())
                {
                    return false;
                }
                QTest::qWait(10);
            }
        }
        return true;
    }

    /// A call of a tool of the assistant directly at the host of the context (no server); its result, std::nullopt
    /// without one in time. The events are processed while it waits, a deferred deletion of the test body is not
    /// delivered (the event loop level stays 0).
    static std::optional<pdf::PDFMcpCallResult> callTool(pdftest::AppDocumentFixture& fixture, const QString& tool, const QJsonObject& arguments)
    {
        pdf::PDFAppMcpController* controller = fixture.context->getMcpController();
        pdf::PDFAppMcpHost* host = controller ? controller->getHost() : nullptr;
        if (!host)
        {
            return std::nullopt;
        }

        pdf::PDFMcpCallRequest request;
        request.kind = pdf::PDFMcpCallKind::ToolCall;
        request.method = QStringLiteral("tools/call");
        request.name = tool;
        request.arguments = arguments;
        request.client.era = pdf::PDFMcpEra::Modern;
        request.client.protocolVersion = pdf::PDFMcpProtocol::getVersion(pdf::PDFMcpEra::Modern);
        request.client.clientName = QStringLiteral("PA1 test");
        request.client.remoteAddress = QStringLiteral("127.0.0.1");
        request.client.assistantKey = pdf::PDFMcpAssistantRegistry::createModernKey(QByteArray(), request.client.clientName, request.client.remoteAddress);
        request.id = pdf::PDFMcpRequestId::createInteger(1);
        request.receivedAt = QDateTime::currentMSecsSinceEpoch();
        std::shared_ptr<pdf::PDFMcpCall> call = pdf::PDFMcpCall::create(request);
        host->handleCall(call);

        QElapsedTimer timer;
        timer.start();
        while (!call->isFinished() && timer.elapsed() < 30000 * qint64(pdftest::AppDocumentFixture::getTimeoutFactor()))
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
        }
        return call->getResult();
    }

    /// The ids of the documents of application.get_state (empty for a failed call)
    static QStringList getStateDocumentIds(pdftest::AppDocumentFixture& fixture)
    {
        QStringList ids;
        const std::optional<pdf::PDFMcpCallResult> result = callTool(fixture, QStringLiteral("application"), QJsonObject({ { QStringLiteral("action"), QStringLiteral("get_state") } }));
        if (!result || result->isError)
        {
            return ids;
        }
        const QJsonObject state = result->toQJson().value(QStringLiteral("structuredContent")).toObject().value(QStringLiteral("get_state")).toObject();
        for (const QJsonValue& document : state.value(QStringLiteral("documents")).toArray())
        {
            ids << document.toObject().value(QStringLiteral("documentId")).toString();
        }
        return ids;
    }

    /// Changes the title of the document (one undo step)
    static bool change(pdf::PDFAppDocument* document, const QString& title)
    {
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        builder.setDocumentTitle(title);
        pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
        return document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::None), title, document->getVersion(), pdf::PDFAppChangeSource::User);
    }

    /// Runs \p action on the next modal dialog of the type (from the event loop of its exec)
    template<typename Dialog>
    static void onDialog(std::function<void(Dialog*)> action, int timeout = 10000)
    {
        auto check = std::make_shared<std::function<void(int)>>();
        *check = [action, check, timeout](int elapsed)
        {
            Dialog* dialog = qobject_cast<Dialog*>(QApplication::activeModalWidget());
            if (dialog && dialog->isVisible())
            {
                action(dialog);
                *check = nullptr;
                return;
            }
            if (elapsed < timeout)
            {
                QTimer::singleShot(10, [check, elapsed]() { if (*check) { (*check)(elapsed + 10); } });
            }
            else
            {
                *check = nullptr;
            }
        };
        QTimer::singleShot(0, [check]() { if (*check) { (*check)(0); } });
    }

    /// The open (visible) dialog of the type, nullptr = none (A0: a flow shows its question and returns)
    template<typename Dialog>
    static Dialog* findOpen()
    {
        for (QDialog* dialog : pdftest::AppAsyncDialogs::getOpenDialogs())
        {
            if (Dialog* typed = qobject_cast<Dialog*>(dialog))
            {
                return typed;
            }
        }
        return nullptr;
    }

    /// Answers the open choice dialog of the type as the user does (Cancel = Esc, else the button of the choice) and
    /// settles: the continuation of the flow runs. \returns false without the dialog or its button.
    template<typename Dialog>
    static bool answer(pdf::PDFAppDocumentChoice choice)
    {
        Dialog* dialog = findOpen<Dialog>();
        if (!dialog)
        {
            return false;
        }
        if (choice == pdf::PDFAppDocumentChoice::Cancel)
        {
            dialog->reject();
        }
        else if (QPushButton* button = dialog->getChoiceButton(choice))
        {
            button->click();
        }
        else
        {
            return false;
        }
        pdftest::AppAsyncDialogs::settle();
        return true;
    }

    /// Clicks the button of the choice of the next choice dialog
    template<typename Dialog>
    static void choose(pdf::PDFAppDocumentChoice choice)
    {
        onDialog<Dialog>([choice](Dialog* dialog)
        {
            if (choice == pdf::PDFAppDocumentChoice::Cancel)
            {
                dialog->reject();
            }
            else if (QPushButton* button = dialog->getChoiceButton(choice))
            {
                button->click();
            }
        });
    }

    /// Texts of the labels of a widget
    static QStringList texts(const QWidget* widget)
    {
        QStringList result;
        for (const QLabel* label : widget->findChildren<QLabel*>())
        {
            result << label->text();
        }
        return result;
    }

    static QImage render(QWidget* widget, qreal devicePixelRatio = 1.0)
    {
        QImage image(QSize(qCeil(widget->width() * devicePixelRatio), qCeil(widget->height() * devicePixelRatio)), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(devicePixelRatio);
        image.fill(pdf::PDFStylePainter::color(pdf::PDFThemeColors::BgCanvas));
        widget->render(&image, QPoint(), QRegion(), widget->isWindow() ? QWidget::RenderFlags(QWidget::DrawChildren | QWidget::DrawWindowBackground) : QWidget::RenderFlags(QWidget::DrawChildren));
        return image;
    }

    static int countLeakPixels(const QImage& image)
    {
        const QRgb leak = pdf::PDFThemeColors::getLeakColor().rgb() & 0xFFFFFF;
        int count = 0;
        const QImage converted = image.convertToFormat(QImage::Format_RGB32);
        for (int y = 0; y < converted.height(); ++y)
        {
            const QRgb* line = reinterpret_cast<const QRgb*>(converted.constScanLine(y));
            for (int x = 0; x < converted.width(); ++x)
            {
                count += (line[x] & 0xFFFFFF) == leak ? 1 : 0;
            }
        }
        return count;
    }

    /// Index of the tab in the tab bar
    static int tabIndex(pdf::PDFAppMainWindow* window, pdf::PDFAppTab* tab)
    {
        return window->getTabs().indexOf(tab);
    }

    /// Writes a damaged PDF (a header, nothing parsable)
    static QString damaged(const QString& folder)
    {
        const QString path = QDir(folder).filePath(QStringLiteral("damaged.pdf"));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
        {
            return QString();
        }
        file.write("%PDF-1.7\n1 0 obj << /Type /Catalog >> broken\n%%EOF");
        return path;
    }

    /// PDF4QT 1.6.0.0 wrote a string with a CR as a literal one with the raw byte, a reader of PDF Reference 1.7, 3.2.3
    /// takes it as a line feed. Writes bytes of the value of the key (an entry of the encryption dictionary) by such
    /// a marker, a file with the same offsets. The other bytes need no escape in the literal string.
    static bool writeRawMarker(const QString& path, const QByteArray& key, const QByteArray& marker)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
        {
            return false;
        }
        QByteArray data = file.readAll();
        file.close();

        qsizetype position = data.indexOf(key + "<");
        const bool isHexadecimal = position != -1;
        position = isHexadecimal ? position + key.size() : data.indexOf(key + "(");
        if (position == -1)
        {
            return false;
        }
        position = isHexadecimal ? position : position + key.size();

        const qsizetype end = data.indexOf(isHexadecimal ? '>' : ')', position);
        const QByteArray written = data.mid(position + 1, end - position - 1);
        const QByteArray original = isHexadecimal ? QByteArray::fromHex(written) : written;
        QByteArray value = original;
        // Also LF: a random LF right after the raw CR marker would make CR LF one end of line
        // (7.3.4.2), the string would be one byte shorter and the reader would report its length
        value.replace('(', 'x').replace(')', 'x').replace('\\', 'x').replace('\r', 'x').replace('\n', 'x');

        // The reader takes a one byte marker as an LF: over an LF of the value (1 of 256 random values) it would
        // change nothing, the file would stay right. It goes to the first byte, which is not an LF.
        qsizetype markerPosition = 0;
        while (marker.size() == 1 && markerPosition < original.size() && original.at(markerPosition) == '\n')
        {
            ++markerPosition;
        }
        value.replace(markerPosition, marker.size(), marker);

        QByteArray literal = "(" + value + ")";
        const qsizetype length = end - position + 1;
        literal.append(QByteArray(length - literal.size(), ' '));
        data.replace(position, length, literal);

        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
    }

    /// A page encrypted by AES-256 (the passwords and permissions of AppDocumentSamples) whose entry \p key of the
    /// encryption dictionary starts with an LF and has no other byte, which writeRawMarker changes (( ) \ CR LF):
    /// a raw CR over its first byte would read as the same value. The values are random, so new ones are made until
    /// one fits (about 1 of 650 for /U, 1 of 340 for /Perms).
    static QString leadingLineFeed(const QString& folder, const QString& userPassword, const char* key)
    {
        pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
        settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
        settings.userPassword = userPassword;
        settings.ownerPassword = pdftest::AppDocumentSamples::getOwnerPassword();
        settings.permissions = 0xFFFFFFFCu;

        pdf::PDFSecurityHandlerPointer handler;
        for (int attempt = 0; attempt < 100000 && !handler; ++attempt)
        {
            pdf::PDFSecurityHandlerPointer candidate = pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings);
            const pdf::PDFObject dictionary = candidate->createEncryptionDictionaryObject();
            const pdf::PDFObject& value = dictionary.getDictionary()->get(key);
            const QByteArray bytes = value.isString() ? value.getString() : QByteArray();
            const QByteArray rest = bytes.mid(1);
            if (bytes.startsWith('\n') && !rest.contains('(') && !rest.contains(')') && !rest.contains('\\') && !rest.contains('\r') && !rest.contains('\n'))
            {
                handler = candidate;
            }
        }
        if (!handler)
        {
            return QString();
        }

        pdf::PDFDocumentBuilder builder;
        builder.appendPage(QRectF(0, 0, 300, 400));
        builder.setSecurityHandler(handler);
        pdf::PDFDocument document = builder.build();
        const QString path = QDir(folder).absoluteFilePath(QStringLiteral("leading-line-feed-%1.pdf").arg(QString::fromLatin1(key)));
        return pdftest::AppDocumentSamples::write(document, path) ? path : QString();
    }
};

/// Package A of step 3 (model, lifecycle, window integration)
class AppDocumentTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void documentId();
    void commandTable();
    void openDocument();
    void openAsynchronous();
    void openAlreadyOpen();
    void openFailures();
    void openFailedDialog();
    void passwordFlow();
    void passwordClose();
    void ownerPassword();
    void oldFileRawCarriageReturn();
    void oldFileRawCarriageReturnOverLineFeed();
    void pagePrecedence();
    void routeWriteBack();
    void readingState();
    void commitAndUndo();
    void undoStack();
    void undoMemoryLimit();
    void retiredDocumentRefusesChanges();
    void operationOfRetiredDocument();
    void operations();
    void lockAndPopover();
    void lockStoredInRecent();
    void editCopy();
    void closeTab();
    void closeUnsaved();
    void closeUnsavedSave();
    void closeAndQuitUnsavedRestoredSigned();
    void closeRunning();
    void quitUnsaved();
    void quitSaveAll();
    void quitSaveAllTabDeleted();
    void closeSaveLetsOthersGo();
    void failedTabClosesAfterFlow();
    void failedTabClosesAfterLaterFlow();
    void tabCloseDuringQuitSaveAll();

    // Step A (PA1): the tab closed by PDFDeferredDeletion::retire
    void closeTabFromItsOwnSignal();
    void retiredTabNotCurrentNorListed();
    void mcpClosesTabDuringCloseQuestion();
    void sessionEndUnsaved();
    void fileOpenEvent();
    void lastSession();
    void workspacePages();
    void emptyNewTabReplaced();
    void modalDeferral();
    void forwardedRequest();
    void deletionDuringLoad();
    void deletionDuringDialogs();
    void deletionFromOwnSignals_data();
    void deletionFromOwnSignals();
    void retireFromOwnSignals_data();
    void retireFromOwnSignals();
    void hostileInput();
    void stateScreenGeometry();
    void loadingCardGeometry();
    void themesAndDirection();
    void homePageSurvivesOpening();
    void largeDocument();
    void registry();
    void loaderReload();
    void loaderReadingFailures();
    void screenshots();

    // Fixes of the step 3 review (RC-A)
    void oldDocumentKeptDuringChange();
    void progressKeepsCommandStates();
    void saveAgainAfterRunningSave();
    void openFailedTitleOfRequest();
    void registryPathComparison();
    void undoMemorySharedContent();
    void undoMergeKey();
    void undoMergeKeyClosedBySave();

    // Fixes of the review of wave 0 of step 4 (RW0-A)
    void reviewMergeSessionOnlyOwnChanges();
    void reviewStaleEngineChangeRefused();
    void reviewSelectionAfterResetChange();
    void reviewContextCloseKeepsOtherStorage();
    void reviewFloatingBarRightToLeft();
};

void AppDocumentTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppDocumentTest::documentId()
{
    // 128 random bits in base32: 26 characters accepted by the route table, unique
    std::set<QString> ids;
    for (int i = 0; i < 1000; ++i)
    {
        const QString id = pdf::PDFAppDocument::createId();
        QCOMPARE(id.size(), pdf::PDFAppRouteValues::DOCUMENT_ID_LENGTH);
        QVERIFY2(pdf::PDFAppRouteValues::documentId().accepts(id), qPrintable(id));
        ids.insert(id);
    }
    QCOMPARE(ids.size(), size_t(1000));
}

void AppDocumentTest::commandTable()
{
    pdftest::AppDocumentFixture fixture;
    const pdf::PDFAppCommandRegistry* registry = fixture.context->getCommandRegistry();

    // Every command of the documents belongs to exactly one package, every command
    // of the table is registered with the scope Document or Canvas
    const QStringList tableCommands = pdf::PDFAppDocumentCommandTable::getAllCommands();
    QCOMPARE(QSet<QString>(tableCommands.cbegin(), tableCommands.cend()).size(), tableCommands.size());
    for (const QString& id : tableCommands)
    {
        const pdf::PDFAppCommand* command = registry->findCommand(id);
        QVERIFY2(command, qPrintable(id));
        QVERIFY2(command->scope != pdf::PDFAppCommandScope::Window, qPrintable(id));
    }
    for (const pdf::PDFAppCommand* command : registry->getCommands())
    {
        if (command->scope != pdf::PDFAppCommandScope::Window)
        {
            QVERIFY2(tableCommands.contains(command->id), qPrintable(command->id));
        }
        QVERIFY2(fixture.window->getCommandAction(command->id), qPrintable(command->id));
    }

    // No two default shortcuts conflict
    QVERIFY(registry->findConflicts(pdf::PDFAppCommandRegistry::UserShortcuts()).empty());

    // Without a document the commands of the documents are disabled
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::zoomIn())->isEnabled());
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::undo())->isEnabled());
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::editCopy())->isEnabled());
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::newTab())->isEnabled());
}

void AppDocumentTest::openDocument()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Report.pdf"), 5);
    QVERIFY(!file.isEmpty());

    pdf::PDFAppDocumentTab* tab = fixture.open(file, 3);
    QVERIFY(tab);
    QCOMPARE(fixture.currentDocumentTab(), tab);
    QVERIFY(tab->isViewShown());
    QVERIFY(!tab->isStateScreenShown());
    QCOMPARE(tab->getTabTitle(), QStringLiteral("Report.pdf"));
    QCOMPARE(tab->getTabIconName(), QStringLiteral("file"));

    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(document->isReady());
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(5));
    QVERIFY(!document->isModified());
    QCOMPARE(document->getUnsavedChangeCount(), 0);
    QVERIFY(!document->isPasswordProtected());
    QVERIFY(!document->isCopy());
    QVERIFY(!document->getOriginalData().isEmpty());
    QCOMPARE(document->getFilePath(), QFileInfo(file).canonicalFilePath());
    QCOMPARE(fixture.context->getDocumentRegistry()->findDocument(document->getId()), document);
    QCOMPARE(fixture.context->getDocumentRegistry()->findByCanonicalPath(document->getFilePath()), document);

    // The page of the request (--page) is shown
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));

    // The route of the tab, the window title and the open documents of the window
    const pdf::PDFAppHistoryEntry* entry = tab->getHistory().getCurrentEntry();
    QVERIFY(entry);
    QCOMPARE(entry->route.getSegments(), QStringList({ QStringLiteral("document"), document->getId() }));
    QCOMPARE(fixture.window->findDocumentTab(document->getId()), tab);
    QVERIFY(fixture.window->windowTitle().startsWith(QStringLiteral("Report.pdf")));
    const std::vector<pdf::PDFAppOpenDocument> openDocuments = fixture.window->getOpenDocuments();
    QCOMPARE(openDocuments.size(), size_t(1));
    QCOMPARE(openDocuments.front().pageCount, 5);
    QCOMPARE(openDocuments.front().page, 3);
    QCOMPARE(openDocuments.front().path, document->getFilePath());

    // The tab bar: no lock, no dot, no password icon, no progress
    pdf::PDFDocumentTabBar* tabBar = fixture.window->getTabBar();
    const int index = AppDocumentTestHelper::tabIndex(fixture.window, tab);
    QVERIFY(!tabBar->isTabLocked(index));
    QVERIFY(!tabBar->isTabUnsaved(index));
    QVERIFY(!tabBar->isTabPasswordProtected(index));
    QVERIFY(tabBar->getTabProgress(index) < 0.0);

    // The commands of the view follow the current tab
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::zoomIn())->isEnabled());
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::lockDocument())->isEnabled());
    fixture.window->activateTab(fixture.window->getHomeTab());
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::zoomIn())->isEnabled());
    QCOMPARE(fixture.closeMessageBoxes(), 0);
}

void AppDocumentTest::openAsynchronous()
{
    // The tab is shown at once in the state Loading; the file is read by a worker
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Async.pdf"), 30);
    fixture.window->openDocuments(QStringList({ file }), 0);

    pdf::PDFAppDocumentTab* tab = fixture.currentDocumentTab();
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QCOMPARE(document->getFilePath(), QFileInfo(file).canonicalFilePath());
    QCOMPARE(tab->getTabTitle(), QStringLiteral("Async.pdf"));
    if (document->getState() == pdf::PDFAppDocumentState::Loading)
    {
        // The state screen (no toolbar) and the progress of the tab, the status
        // "Opening…" (1232:164049)
        QVERIFY(tab->isStateScreenShown());
        QCOMPARE(tab->getStateScreen()->getStatusBar()->getMessage(), QStringLiteral("Opening…"));
        QVERIFY(!tab->isViewShown());
        QVERIFY(tab->getTabProgress() >= 0.0);
        QVERIFY(tab->getLoader()->isRunning());
        QVERIFY(!tab->open(file));

        // A second request of the same file while it is read activates the tab
        fixture.window->activateTab(fixture.window->getHomeTab());
        fixture.window->openDocuments(QStringList({ file }), 0);
        QCOMPARE(fixture.currentDocumentTab(), tab);
        QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(1));
    }

    QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    QVERIFY(guard);
    QVERIFY(document->isReady());
    QVERIFY(tab->isViewShown());
    QVERIFY(!tab->getLoader()->isRunning());
    QVERIFY(tab->getTabProgress() < 0.0);
    QCOMPARE(document->getVersion(), quint64(1));
    QCOMPARE(document->getSavedVersion(), quint64(1));

    // The reading of a file, which is not a PDF, by the reading class directly
    pdf::PDFAppDocumentReading::Request request;
    request.filePath = fixture.path(QStringLiteral("none.pdf"));
    pdf::PDFAppDocumentReading::Result result = pdf::PDFAppDocumentReading::read(request);
    QCOMPARE(result.status, pdf::PDFAppDocumentReading::Status::Failed);
    QVERIFY(!result.errorMessage.isEmpty());

    request.filePath = file;
    request.progress = std::make_shared<pdf::PDFProgressCounter>();
    result = pdf::PDFAppDocumentReading::read(request);
    QCOMPARE(result.status, pdf::PDFAppDocumentReading::Status::Loaded);
    QVERIFY(result.document);
    // The reader has stepped the counter of the GUI (a step per object), the end is full
    const pdf::PDFProgressCounter::Snapshot progress = request.progress->snapshot();
    QVERIFY(progress.count > 0);
    QCOMPARE(progress.done, progress.count);
    QCOMPARE(progress.percentage, 100);
    QVERIFY(!result.isEncrypted);
}

void AppDocumentTest::openAlreadyOpen()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Twice.pdf"), 3);
    pdf::PDFAppDocumentTab* first = fixture.open(file);
    QVERIFY(first);
    const int tabCount = fixture.window->getTabs().size();

    // The tab is activated and goes to the page of the request
    fixture.window->activateTab(fixture.window->getHomeTab());
    pdf::PDFAppDocumentTab* second = fixture.open(file, 2);
    QCOMPARE(second, first);
    QCOMPARE(fixture.window->getTabs().size(), tabCount);
    QCOMPARE(fixture.currentDocumentTab(), first);
    QTRY_COMPARE(first->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));

    // Without a page the tab keeps its page
    fixture.window->activateTab(fixture.window->getHomeTab());
    fixture.open(file, 0);
    QCOMPARE(fixture.currentDocumentTab(), first);
    QCOMPARE(first->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));
}

void AppDocumentTest::openFailures()
{
    // Missing, a folder, a file, which is not a PDF (by its extension and content),
    // a .pdf file with text, a damaged PDF: one dialog open-failed, no tab is left
    pdftest::AppDocumentFixture fixture;
    const QString notPdf = fixture.path(QStringLiteral("text.pdf"));
    QFile file(notPdf);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("This is not a PDF file.");
    file.close();
    const QString textFile = fixture.path(QStringLiteral("notes.txt"));
    QFile text(textFile);
    QVERIFY(text.open(QIODevice::WriteOnly));
    text.write("Some notes.");
    text.close();
    const QString damaged = AppDocumentTestHelper::damaged(fixture.folder());
    QVERIFY(!damaged.isEmpty());

    const int tabCount = fixture.window->getTabs().size();
    fixture.window->openDocuments({ fixture.path(QStringLiteral("missing.pdf")), fixture.folder(), textFile, notPdf, damaged }, 0);
    QTRY_COMPARE_WITH_TIMEOUT(fixture.window->getTabs().size(), tabCount, 20000);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());

    // The failures of the workers join the dialog of the failures found at once
    // (or follow it in a second dialog, when they come later)
    std::vector<pdf::PDFAppOpenFailure> failures;
    for (int i = 0; i < 2; ++i)
    {
        QTest::qWait(pdf::PDFAppMainWindow::OPEN_FAILURE_DELAY * 3);
        if (pdf::PDFAppOpenFailedDialog* dialog = fixture.window->getOpenFailedDialog())
        {
            failures.insert(failures.end(), dialog->getFailures().begin(), dialog->getFailures().end());
            fixture.closeMessageBoxes();
        }
    }
    QCOMPARE(failures.size(), size_t(5));
    QStringList reasons;
    for (const pdf::PDFAppOpenFailure& failure : failures)
    {
        QVERIFY(!failure.isOption);
        reasons << failure.reason;
    }
    QVERIFY(reasons.contains(QStringLiteral("File not found")));
    QVERIFY(reasons.contains(QStringLiteral("A folder, not a file")));
    QVERIFY(reasons.contains(QStringLiteral("Not a PDF document")));
    QVERIFY(fixture.context->getDocumentRegistry()->getDocuments().empty());

    // A password protected file is not a failure (the tab asks for the password)
    const QString password = pdftest::AppDocumentSamples::userPassword(fixture.folder());
    pdf::PDFAppDocumentTab* tab = fixture.open(password);
    QVERIFY(tab);
    QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
    QCOMPARE(fixture.closeMessageBoxes(), 0);
}

void AppDocumentTest::openFailedDialog()
{
    pdftest::AppDocumentFixture fixture;

    // Titles of the combinations of files and options
    pdf::PDFAppOpenFailure file;
    file.name = QStringLiteral("C:/Users/Jakub/Documents/Reprot.pdf");
    file.reason = QStringLiteral("File not found");
    pdf::PDFAppOpenFailure option;
    option.isOption = true;
    option.name = QStringLiteral("--pgae 5");
    option.reason = QStringLiteral("Unknown option");
    QCOMPARE(pdf::PDFAppOpenFailedDialog::getTitle({ file }), QStringLiteral("1 file could not be opened"));
    QCOMPARE(pdf::PDFAppOpenFailedDialog::getTitle({ file, file }), QStringLiteral("2 files could not be opened"));
    QCOMPARE(pdf::PDFAppOpenFailedDialog::getTitle({ option }), QStringLiteral("1 option of the command line could not be used"));
    QCOMPARE(pdf::PDFAppOpenFailedDialog::getTitle({ file, file, option }), QStringLiteral("2 files and 1 option could not be used"));

    // The dialog: the list (at most 8 rows and "… and N more"), Copy Details, Close
    std::vector<pdf::PDFAppOpenFailure> failures(12, file);
    failures.push_back(option);
    fixture.window->reportOpenFailures(failures);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    pdf::PDFAppOpenFailedDialog* dialog = fixture.window->getOpenFailedDialog();
    QCOMPARE(dialog->getFailures().size(), size_t(13));
    QCOMPARE(dialog->getList()->getItemCount(), pdf::PDFAppDocumentItemList::MAXIMUM_ROWS);
    QVERIFY(dialog->getList()->findChild<QWidget*>(QStringLiteral("moreRow")));

    // The folder of a file is elided by its folders (the root and the last folder stay)
    const QList<pdf::PDFAppElidedLabel*> fileDetails = dialog->getList()->findChildren<pdf::PDFAppElidedLabel*>(QStringLiteral("itemDetail"));
    QCOMPARE(fileDetails.size(), pdf::PDFAppDocumentItemList::MAXIMUM_ROWS);
    for (const pdf::PDFAppElidedLabel* detail : fileDetails)
    {
        QCOMPARE(detail->getTextKind(), pdf::PDFComponentPainter::TextKind::Path);
        QCOMPARE(detail->text(), QDir::toNativeSeparators(QFileInfo(file.name).absolutePath()));
    }
    for (QLabel* status : dialog->getList()->findChildren<QLabel*>(QStringLiteral("itemStatus")))
    {
        // The status lies inside of its row at the trailing side
        QVERIFY2(status->parentWidget()->rect().contains(status->geometry()), qPrintable(QStringLiteral("%1 %2 %3").arg(status->parentWidget()->width()).arg(status->x()).arg(status->parentWidget()->minimumSizeHint().width())));
    }
    QCOMPARE(dialog->width() > 0, true);

    dialog->getCopyButton()->click();
    const QString copied = QApplication::clipboard()->text();
    QVERIFY(copied.contains(QStringLiteral("--pgae 5")));
    QVERIFY(copied.contains(QStringLiteral("Unknown option")));
    QCOMPARE(copied.count(QLatin1Char('\n')), 12);

    // A failure reported while the dialog is open follows in the next dialog
    fixture.window->reportOpenFailures({ option });
    QTest::qWait(pdf::PDFAppMainWindow::OPEN_FAILURE_DELAY * 2);
    QCOMPARE(fixture.window->getOpenFailedDialog(), dialog);
    QPointer<pdf::PDFAppOpenFailedDialog> guard(dialog);
    dialog->getCloseButton()->click();
    QTRY_VERIFY(!guard);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    QCOMPARE(fixture.window->getOpenFailedDialog()->getFailures().size(), size_t(1));

    // The detail of an option is a text of the interface
    const QList<pdf::PDFAppElidedLabel*> optionDetails = fixture.window->getOpenFailedDialog()->getList()->findChildren<pdf::PDFAppElidedLabel*>(QStringLiteral("itemDetail"));
    QCOMPARE(optionDetails.size(), 1);
    QCOMPARE(optionDetails.front()->getTextKind(), pdf::PDFComponentPainter::TextKind::Interface);
    QCOMPARE(optionDetails.front()->text(), QStringLiteral("Option of the command line"));
    QCOMPARE(fixture.closeMessageBoxes(), 1);

    // Hostile names: bounded texts
    pdf::PDFAppOpenFailure hostile;
    hostile.isOption = true;
    hostile.name = QString(100000, QLatin1Char('x'));
    hostile.reason = QString(100000, QLatin1Char('y'));
    fixture.window->reportOpenFailures({ hostile });
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    QVERIFY(fixture.window->getOpenFailedDialog()->width() < 2000);
    QCOMPARE(fixture.closeMessageBoxes(), 1);
}

void AppDocumentTest::passwordFlow()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::userPassword(fixture.folder());
    pdf::PDFAppDocumentTab* tab = fixture.open(file, 2);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QCOMPARE(document->getState(), pdf::PDFAppDocumentState::PasswordRequired);
    QVERIFY(!document->isPasswordWrong());
    QVERIFY(document->isPasswordProtected());

    // The password screen 228:8709 instead of the view; the tab has the password icon
    QVERIFY(tab->isStateScreenShown());
    pdf::PDFAppDocumentStateScreen* screen = tab->getStateScreen();
    QVERIFY(screen->getPasswordCard()->isVisible());
    QVERIFY(!screen->getLoadingPanel()->isVisible());
    QVERIFY(!screen->getErrorRow()->isVisible());
    QCOMPARE(screen->getPicture()->getState(), pdf::PDFLockedDocumentPicture::State::Locked);
    QCOMPARE(screen->getTitleLabel()->text(), QStringLiteral("This document is protected"));
    QCOMPARE(screen->getStatusBar()->getMessage(), QStringLiteral("Password required"));
    QVERIFY(screen->getPasswordField()->isPasswordField());
    QVERIFY(!screen->getOpenButton()->isEnabled());
    QVERIFY(screen->getCloseButton()->isEnabled());
    const int index = AppDocumentTestHelper::tabIndex(fixture.window, tab);
    QVERIFY(fixture.window->getTabBar()->isTabPasswordProtected(index));
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::zoomIn())->isEnabled());
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::lockDocument())->isEnabled());

    // A wrong password (Enter in the field): 228:8965
    QTest::keyClicks(screen->getPasswordField(), QStringLiteral("wrong"));
    QVERIFY(screen->getOpenButton()->isEnabled());
    QTest::keyClick(screen->getPasswordField(), Qt::Key_Return);
    QVERIFY(screen->getPasswordField()->text().isEmpty());
    QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    QCOMPARE(document->getState(), pdf::PDFAppDocumentState::PasswordRequired);
    QVERIFY(document->isPasswordWrong());
    QVERIFY(screen->getErrorRow()->isVisible());
    QVERIFY(screen->getPasswordField()->isInvalid());
    QCOMPARE(screen->getPicture()->getState(), pdf::PDFLockedDocumentPicture::State::Wrong);
    QCOMPARE(screen->getStatusBar()->getMessage(), QStringLiteral("Incorrect password"));
    QVERIFY(!screen->getOpenButton()->isEnabled());

    // A new password hides the error
    QTest::keyClicks(screen->getPasswordField(), pdftest::AppDocumentSamples::getUserPassword());
    QVERIFY(!screen->getErrorRow()->isVisible());
    QVERIFY(!screen->getPasswordField()->isInvalid());

    // The right password: the document is shown at the page of the request
    screen->getOpenButton()->click();
    QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    QVERIFY(document->isReady());
    QVERIFY(tab->isViewShown());
    QVERIFY(document->isPasswordProtected());
    QVERIFY(!document->isPasswordWrong());
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(2));
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));
    QVERIFY(fixture.window->getTabBar()->isTabPasswordProtected(index));
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::zoomIn())->isEnabled());

    // A password is accepted only in the password state
    QVERIFY(!tab->getLoader()->setPassword(QStringLiteral("x")));
}

void AppDocumentTest::passwordClose()
{
    // Close tab of the password screen closes the tab (nothing is asked)
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    tab->getStateScreen()->getCloseButton()->click();
    fixture.settle();
    QVERIFY(!guard);
    QVERIFY(fixture.context->getDocumentRegistry()->getDocuments().empty());

    // The tab closed while the password is being checked: the result is dropped
    tab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(tab);
    guard = tab;
    tab->getStateScreen()->getPasswordField()->setText(pdftest::AppDocumentSamples::getUserPassword());
    tab->getStateScreen()->getOpenButton()->click();
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();
    QVERIFY(!guard);
    QTest::qWait(200);
    fixture.settle();
    QCOMPARE(fixture.closeMessageBoxes(), 0);
}

void AppDocumentTest::ownerPassword()
{
    // A file encrypted by the owner password only opens without a question; the
    // tab shows the password icon (the file is encrypted)
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::ownerPassword(fixture.folder()));
    QVERIFY(tab);
    QVERIFY(tab->getDocument()->isReady());
    QVERIFY(tab->getDocument()->isPasswordProtected());
    QVERIFY(tab->isTabPasswordProtected());
}

void AppDocumentTest::oldFileRawCarriageReturn()
{
    // Encrypted files of the old writer with a raw CR in an entry of the encryption dictionary (NOTES.txt, 7.3.4.2): the
    // reader follows the specification, the application shows what it can do with them - never an endless question
    pdftest::AppDocumentFixture fixture;
    const QString rightPassword = pdftest::AppDocumentSamples::getUserPassword();

    QString reason;
    const auto getReason = [&fixture, &reason]()
    {
        QTRY_VERIFY_WITH_TIMEOUT(fixture.window->getOpenFailedDialog(), 30000);
        const std::vector<pdf::PDFAppOpenFailure> failures = fixture.window->getOpenFailedDialog()->getFailures();
        QCOMPARE(failures.size(), size_t(1));
        reason = failures.front().reason;
    };

    // /U: no password fits it any more. The screen says so and the tab can be closed.
    {
        const QString file = pdftest::AppDocumentSamples::userPassword(fixture.folder());
        QVERIFY(AppDocumentTestHelper::writeRawMarker(file, "/U ", "\r"));
        pdf::PDFAppDocumentTab* tab = fixture.open(file);
        QVERIFY(tab);
        QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
        QVERIFY(!tab->getDocument()->isPasswordWrong());

        pdf::PDFAppDocumentStateScreen* screen = tab->getStateScreen();
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            QTest::keyClicks(screen->getPasswordField(), rightPassword);
            screen->getOpenButton()->click();
            QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
            QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
            QVERIFY(tab->getDocument()->isPasswordWrong());
            QCOMPARE(screen->getStatusBar()->getMessage(), QStringLiteral("Incorrect password"));
        }

        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        screen->getCloseButton()->click();
        fixture.settle();
        QVERIFY(!guard);
        QCOMPARE(fixture.closeMessageBoxes(), 0);
    }

    // A file, which opened without a question (the owner password only), asks now
    {
        const QString file = pdftest::AppDocumentSamples::ownerPassword(fixture.folder());
        QVERIFY(AppDocumentTestHelper::writeRawMarker(file, "/U ", "\r"));
        pdf::PDFAppDocumentTab* tab = fixture.open(file);
        QVERIFY(tab);
        QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
        QVERIFY(!tab->getDocument()->isPasswordWrong());
        QCOMPARE(fixture.closeMessageBoxes(), 0);

        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        tab->getStateScreen()->getCloseButton()->click();
        fixture.settle();
        QVERIFY(!guard);
    }

    // /Perms: the password is right, the file cannot be opened. The user is not told, that the password is wrong:
    // open-failed with the reason of the reader, the tab is gone.
    {
        const QString file = pdftest::AppDocumentSamples::userPassword(fixture.folder());
        QVERIFY(AppDocumentTestHelper::writeRawMarker(file, "/Perms ", "\r"));
        pdf::PDFAppDocumentTab* tab = fixture.open(file);
        QVERIFY(tab);
        QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);

        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        QTest::keyClicks(tab->getStateScreen()->getPasswordField(), rightPassword);
        tab->getStateScreen()->getOpenButton()->click();

        getReason();
        QVERIFY2(reason.contains(QStringLiteral("ermissions")), qPrintable(reason));
        QVERIFY(!guard);
        QCOMPARE(fixture.closeMessageBoxes(), 1);
    }

    // /Perms of a file without a user password: open-failed at once, nothing is asked
    {
        const QString file = pdftest::AppDocumentSamples::ownerPassword(fixture.folder());
        QVERIFY(AppDocumentTestHelper::writeRawMarker(file, "/Perms ", "\r"));
        fixture.window->openDocuments(QStringList({ file }), 0);
        getReason();
        QVERIFY2(reason.contains(QStringLiteral("ermissions")), qPrintable(reason));
        QCOMPARE(fixture.closeMessageBoxes(), 1);
    }

    // A CR LF is one line feed: /U is too short, a file open-failed with the entry named (Table 3.19)
    {
        const QString file = pdftest::AppDocumentSamples::userPassword(fixture.folder());
        QVERIFY(AppDocumentTestHelper::writeRawMarker(file, "/U ", "\r\n"));
        fixture.window->openDocuments(QStringList({ file }), 0);
        getReason();
        QVERIFY2(reason.contains(QStringLiteral("entry 'U'")), qPrintable(reason));
        QCOMPARE(fixture.closeMessageBoxes(), 1);
    }

    QTRY_VERIFY(fixture.context->getDocumentRegistry()->getDocuments().empty());
}

void AppDocumentTest::oldFileRawCarriageReturnOverLineFeed()
{
    // The raw CR of the old writer is read as an LF (7.3.4.2). A value, which starts with an LF (1 of 256 random
    // values of the encryption), is damaged too - the application answers as for any other one
    pdftest::AppDocumentFixture fixture;
    const QString rightPassword = pdftest::AppDocumentSamples::getUserPassword();

    // /U: the right password does not fit any more
    {
        const QString file = AppDocumentTestHelper::leadingLineFeed(fixture.folder(), rightPassword, "U");
        QVERIFY(!file.isEmpty());
        QVERIFY(AppDocumentTestHelper::writeRawMarker(file, "/U ", "\r"));
        pdf::PDFAppDocumentTab* tab = fixture.open(file);
        QVERIFY(tab);
        QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);

        pdf::PDFAppDocumentStateScreen* screen = tab->getStateScreen();
        QTest::keyClicks(screen->getPasswordField(), rightPassword);
        screen->getOpenButton()->click();
        QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
        QCOMPARE(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
        QVERIFY(tab->getDocument()->isPasswordWrong());

        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        screen->getCloseButton()->click();
        fixture.settle();
        QVERIFY(!guard);
    }

    // /Perms of a file without a user password: open-failed at once with the reason of the reader
    {
        const QString file = AppDocumentTestHelper::leadingLineFeed(fixture.folder(), QString(), "Perms");
        QVERIFY(!file.isEmpty());
        QVERIFY(AppDocumentTestHelper::writeRawMarker(file, "/Perms ", "\r"));
        fixture.window->openDocuments(QStringList({ file }), 0);
        QTRY_VERIFY_WITH_TIMEOUT(fixture.window->getOpenFailedDialog(), 30000);
        const std::vector<pdf::PDFAppOpenFailure> failures = fixture.window->getOpenFailedDialog()->getFailures();
        QCOMPARE(failures.size(), size_t(1));
        QVERIFY2(failures.front().reason.contains(QStringLiteral("ermissions")), qPrintable(failures.front().reason));
        QCOMPARE(fixture.closeMessageBoxes(), 1);
    }

    QTRY_VERIFY(fixture.context->getDocumentRegistry()->getDocuments().empty());
}

void AppDocumentTest::pagePrecedence()
{
    // --page > ?page= > the last page of Recent; a page out of range is ignored
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Pages.pdf"), 6);
    pdf::PDFAppDocumentTab* tab = fixture.open(file, 4);
    QVERIFY(tab);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(3));
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();

    // The page was written into Recent at the closing: the next opening goes there
    QCOMPARE(AppDocumentTestHelper::recent(fixture, QFileInfo(file).canonicalFilePath()).lastPage, 4);
    tab = fixture.open(file, 0);
    QVERIFY(tab);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(3));
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();

    // --page wins over Recent
    tab = fixture.open(file, 2);
    QVERIFY(tab);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));

    // ?page= of a route navigates the open document; out of range is ignored
    const QString id = tab->getDocumentId();
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(id, 5), pdf::PDFAppNavigationMode::Push, tab);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(4));
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(id, 600), pdf::PDFAppNavigationMode::Push, tab);
    fixture.settle();
    QCOMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(4));
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();

    // A page of the request out of range: the document opens at its first page
    tab = fixture.open(file, 1000);
    QVERIFY(tab);
    QVERIFY(tab->getDocument()->isReady());
    QCOMPARE(fixture.closeMessageBoxes(), 0);
}

void AppDocumentTest::routeWriteBack()
{
    // The page of the view is written back into the route (debounced), so Back /
    // Forward and a copied link return to it
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Route.pdf"), 5));
    QVERIFY(tab);
    pdf::PDFAppDocumentPage* page = qobject_cast<pdf::PDFAppDocumentPage*>(tab->getPage());
    QVERIFY(page);

    tab->getView()->goToPage(3);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(3));
    QTRY_COMPARE_WITH_TIMEOUT(tab->getHistory().getCurrentEntry()->route.getQueryValue(QStringLiteral("page")), QStringLiteral("4"), 3000);
    QCOMPARE(page->getRoute().getQueryValue(QStringLiteral("page")), QStringLiteral("4"));
    QCOMPARE(page->getCurrentRoute().getQueryValue(QStringLiteral("page")), QStringLiteral("4"));

    // A route of another document is refused by the page
    QVERIFY(!page->setRoute(pdf::PDFAppRoutes::document(pdf::PDFAppDocument::createId(), 1)));
    page->updateRoute();
    QCOMPARE(page->getTitle(), QStringLiteral("Route.pdf"));
    QVERIFY(!page->hasSearchHeader());
    QCOMPARE(page->getDocumentTab(), tab);
}

void AppDocumentTest::readingState()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Reading.pdf"), 4);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    const QString path = tab->getDocument()->getFilePath();

    // The last page is Finished
    tab->getView()->goToPage(3);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(3));
    QTRY_VERIFY_WITH_TIMEOUT(AppDocumentTestHelper::recent(fixture, path).lastPage == 4, pdf::PDFAppDocumentTab::READING_STATE_DELAY * 4);
    const pdf::PDFRecentFile recent = AppDocumentTestHelper::recent(fixture, path);
    QVERIFY(recent.reachedEnd);
    QCOMPARE(recent.pageCount, 4);
    QVERIFY(!recent.viewState.isEmpty());

    // At the closing at once
    tab->getView()->goToPage(1);
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));
    QVERIFY(fixture.window->closeTab(tab));
    QCOMPARE(AppDocumentTestHelper::recent(fixture, path).lastPage, 2);
}

void AppDocumentTest::commitAndUndo()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Edit.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    const quint64 version = document->getVersion();
    const pdf::PDFDocumentPointer original = document->getDocument();
    QSignalSpy modifiedSpy(document, &pdf::PDFAppDocument::modifiedChanged);
    QVERIFY(!document->getSnapshot().isModified);

    // A change of the current version is accepted, a change of an old one refused
    pdf::PDFDocumentBuilder builder(original.data());
    builder.setDocumentTitle(QStringLiteral("Changed"));
    pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
    QVERIFY(document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::Reset), QStringLiteral("Title"), version, pdf::PDFAppChangeSource::User));
    QCOMPARE(document->getVersion(), version + 1);
    QVERIFY(document->isModified());
    QCOMPARE(document->getUnsavedChangeCount(), 1);
    QVERIFY(modifiedSpy.count() >= 1);
    QVERIFY(document->getSnapshot().isModified); // The tools do not take the bytes of the file for the size of the changed document
    QVERIFY(!document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::Reset), QStringLiteral("Stale"), version, pdf::PDFAppChangeSource::User));
    QVERIFY(!document->commit(pdf::PDFModifiedDocument(pdf::PDFDocumentPointer(), nullptr, pdf::PDFModifiedDocument::Reset), QStringLiteral("Null"), document->getVersion(), pdf::PDFAppChangeSource::User));
    QCOMPARE(document->getUndoStack()->getUndoDescription(), QStringLiteral("Title"));
    QVERIFY(fixture.window->getTabBar()->isTabUnsaved(AppDocumentTestHelper::tabIndex(fixture.window, tab)));

    // Undo / redo by the commands of the window; back at the saved version the
    // document is not modified
    QAction* undo = fixture.window->getCommandAction(pdf::PDFAppCommands::undo());
    QAction* redo = fixture.window->getCommandAction(pdf::PDFAppCommands::redo());
    QVERIFY(undo->isEnabled());
    QVERIFY(!redo->isEnabled());
    undo->trigger();
    QCOMPARE(document->getDocument(), original);
    QCOMPARE(document->getVersion(), version + 2);
    QVERIFY(!document->isModified());
    QCOMPARE(document->getUndoStack()->getRedoDescription(), QStringLiteral("Title"));
    QVERIFY(!fixture.window->getTabBar()->isTabUnsaved(AppDocumentTestHelper::tabIndex(fixture.window, tab)));
    QVERIFY(redo->isEnabled());
    redo->trigger();
    QCOMPARE(document->getDocument(), changed);
    QVERIFY(document->isModified());

    // Saved (package E calls setSavedAs / setSaved): the changes are 0, one undo makes one
    document->setSaved();
    QVERIFY(!document->isModified());
    undo->trigger();
    QVERIFY(document->isModified());
    QCOMPARE(document->getUnsavedChangeCount(), 1);
    redo->trigger();
    QVERIFY(!document->isModified());

    // An older version saved (a snapshot written by a worker): the stack cannot tell
    QVERIFY(AppDocumentTestHelper::change(document, QStringLiteral("Second")));
    document->setSavedAs(document->getVersion() - 1, document->getFilePath(), document->getOriginalData());
    QVERIFY(document->isModified());
    QCOMPARE(document->getUnsavedChangeCount(), -1);
    document->setSavedAs(document->getVersion() + 1, document->getFilePath(), document->getOriginalData());
    QVERIFY(document->isModified());

    // A locked document refuses changes, undo and redo
    document->setLocked(true);
    QVERIFY(!document->commit(pdf::PDFModifiedDocument(original, nullptr, pdf::PDFModifiedDocument::Reset), QStringLiteral("Locked"), document->getVersion(), pdf::PDFAppChangeSource::User));
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::undo())->isEnabled());
    QVERIFY(!document->getUndoStack()->undo());
    document->setLocked(false);

    // The limit of the setting editing.undoLimit is read at each commit
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::editingUndoLimit(), 2).isError());
    for (int i = 0; i < 5; ++i)
    {
        QVERIFY(AppDocumentTestHelper::change(document, QStringLiteral("Step %1").arg(i)));
    }
    QCOMPARE(document->getUndoStack()->getUndoCount(), size_t(2));
    QCOMPARE(document->getUndoStack()->getLimit(), 2);

    // Undo limit 0: no undo at all
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::editingUndoLimit(), 0).isError());
    QVERIFY(AppDocumentTestHelper::change(document, QStringLiteral("No undo")));
    QCOMPARE(document->getUndoStack()->getUndoCount(), size_t(0));
    QVERIFY(!undo->isEnabled());
}

void AppDocumentTest::undoStack()
{
    // The undo stack without a window: limits, saved position, refusals
    pdf::PDFAppDocument document(nullptr, nullptr);
    pdf::PDFAppUndoStack* stack = document.getUndoStack();
    QVERIFY(!stack->undo());
    QVERIFY(!stack->redo());
    QVERIFY(stack->getUndoDescription().isEmpty());
    QVERIFY(stack->getRedoDescription().isEmpty());

    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    pdf::PDFDocumentPointer first(new pdf::PDFDocument(builder.build()));
    QVERIFY(!document.commit(pdf::PDFModifiedDocument(first, nullptr), QString(), 0, pdf::PDFAppChangeSource::User));
    document.setLoaded(first, QByteArray("%PDF"), QStringLiteral("C:/missing/first.pdf"), false);
    QVERIFY(document.isReady());
    QCOMPARE(document.getTitle(), QStringLiteral("first.pdf"));

    // A not ready document (setLoaded with null) fails
    pdf::PDFAppDocument failed(nullptr, nullptr);
    failed.setLoaded(pdf::PDFDocumentPointer(), QByteArray(), QStringLiteral("x.pdf"), false);
    QCOMPARE(failed.getState(), pdf::PDFAppDocumentState::Failed);
    QVERIFY(!failed.getErrorMessage().isEmpty());
    QCOMPARE(failed.getUnsavedChangeCount(), 0);

    for (int i = 0; i < 4; ++i)
    {
        QVERIFY(AppDocumentTestHelper::change(&document, QStringLiteral("Change %1").arg(i)));
    }
    QCOMPARE(stack->getUndoCount(), size_t(4));
    QCOMPARE(document.getUnsavedChangeCount(), 4);
    QVERIFY(stack->getMemoryUsage() > 0);

    // Saved in the middle, a new change after an undo makes the saved version unreachable
    stack->undo();
    stack->undo();
    document.setSaved();
    QCOMPARE(document.getUnsavedChangeCount(), 0);
    stack->undo();
    QCOMPARE(document.getUnsavedChangeCount(), 1);
    stack->redo();
    stack->redo();
    QCOMPARE(document.getUnsavedChangeCount(), 1);
    stack->undo();
    stack->undo();
    QVERIFY(AppDocumentTestHelper::change(&document, QStringLiteral("Branch")));
    QCOMPARE(document.getUnsavedChangeCount(), -1);
    QVERIFY(!stack->canRedo());

    // The limit drops the oldest steps; the saved position moves with them
    document.setSaved();
    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(AppDocumentTestHelper::change(&document, QStringLiteral("More %1").arg(i)));
    }
    stack->setLimit(2);
    QCOMPARE(stack->getUndoCount(), size_t(2));
    QCOMPARE(document.getUnsavedChangeCount(), -1);
    stack->setLimit(-5);
    QCOMPARE(stack->getLimit(), 0);
    QCOMPARE(stack->getUndoCount(), size_t(0));

    // Clear (a reload): the current version is the saved one
    stack->setLimit(pdf::PDFAppUndoStack::DEFAULT_LIMIT);
    stack->clear();
    QVERIFY(stack->isAtSavedPosition());
    QCOMPARE(stack->getMemoryUsage(), qint64(0));

    // A blocking operation refuses undo, commit and redo
    QVERIFY(AppDocumentTestHelper::change(&document, QStringLiteral("Before")));
    pdf::PDFAppDocumentOperation* operation = document.beginOperation(pdf::PDFAppDocumentOperationKind::Save, QStringLiteral("Save"), true);
    QVERIFY(!stack->undo());
    QVERIFY(!AppDocumentTestHelper::change(&document, QStringLiteral("Blocked")));
    operation->finish();
    QVERIFY(stack->undo());
    QVERIFY(stack->redo());

    // Memory estimate: a document shares nothing with null, everything with itself
    QVERIFY(pdf::PDFAppUndoStack::estimateMemory(document.getDocument().data(), nullptr) > 0);
    QCOMPARE(pdf::PDFAppUndoStack::estimateMemory(document.getDocument().data(), document.getDocument().data()), qint64(0));
    QCOMPARE(pdf::PDFAppUndoStack::estimateMemory(nullptr, document.getDocument().data()), qint64(0));
}

void AppDocumentTest::undoMemoryLimit()
{
    // Large changes are dropped by the memory limit (the last undo step stays)
    pdf::PDFAppDocument document(nullptr, nullptr);
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    document.setLoaded(pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build())), QByteArray(), QStringLiteral("memory.pdf"), false);

    pdf::PDFAppUndoStack* stack = document.getUndoStack();
    stack->setMemoryLimit(64 * 1024);
    for (int i = 0; i < 6; ++i)
    {
        // Each change adds a stream of 40 kB (a replaced object of the next change)
        pdf::PDFDocumentBuilder changeBuilder(document.getDocument().data());
        changeBuilder.setDocumentTitle(QString(20000, QChar(QLatin1Char('a' + i))));
        pdf::PDFDocumentPointer changed(new pdf::PDFDocument(changeBuilder.build()));
        QVERIFY(document.commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::None), QStringLiteral("Big %1").arg(i), document.getVersion(), pdf::PDFAppChangeSource::User));
    }
    QVERIFY(stack->getUndoCount() >= 1);
    QVERIFY(stack->getUndoCount() < 6);
    QVERIFY(stack->getMemoryUsage() <= stack->getMemoryLimit() || stack->getUndoCount() == 1);

    // Redo steps are dropped first
    stack->setMemoryLimit(pdf::PDFAppUndoStack::DEFAULT_MEMORY_LIMIT);
    while (stack->canUndo())
    {
        QVERIFY(stack->undo());
    }
    QVERIFY(stack->canRedo());
    stack->setMemoryLimit(0);
    QVERIFY(!stack->canRedo());
    stack->setMemoryLimit(-1);
    QCOMPARE(stack->getMemoryLimit(), qint64(0));
}

void AppDocumentTest::retiredDocumentRefusesChanges()
{
    // A retired document (its tab closed, deleted later) changes no more: every entry point refuses the change as a
    // closed document, counts it (check 6 of the lifetime sweeps) and names the entry point in the test mode
    QPointer<QObject> tab = new QObject();
    QPointer<pdf::PDFAppDocument> document = new pdf::PDFAppDocument(nullptr, tab);
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    document->setLoaded(pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build())), QByteArray(), QStringLiteral("memory.pdf"), false);
    QVERIFY(document->isReady());
    const pdf::PDFDocumentPointer loaded = document->getDocument();
    pdf::PDFDocumentBuilder changeBuilder(loaded.data());
    changeBuilder.setDocumentTitle(QStringLiteral("Changed"));
    const pdf::PDFDocumentPointer changed(new pdf::PDFDocument(changeBuilder.build()));

    // Open: a change is taken
    QVERIFY(document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::None), QStringLiteral("Open"), document->getVersion(), pdf::PDFAppChangeSource::User));
    QCOMPARE(document->getRetiredChangeRefusalCount(), 0);
    QVERIFY(document->getLastRetiredChangeRefusal() == nullptr);
    const quint64 version = document->getVersion();

    // Retired with its tab: nothing changes the document or its version
    pdf::PDFDeferredDeletion::retire(tab.data());
    QVERIFY(pdf::PDFDeferredDeletion::isRetired(document));
    const bool wasTestMode = pdf::PDFDeferredDeletion::isTestMode();
    pdf::PDFDeferredDeletion::setTestMode(false);
    QVERIFY(!document->commit(pdf::PDFModifiedDocument(loaded, nullptr, pdf::PDFModifiedDocument::None), QStringLiteral("Closed"), version, pdf::PDFAppChangeSource::User));
    QVERIFY(!document->commitToolResult(pdf::PDFModifiedDocument(loaded, nullptr, pdf::PDFModifiedDocument::None), QStringLiteral("Tool"), version, pdf::PDFAppChangeSource::Tool, false));
    document->restore(loaded, pdf::PDFModifiedDocument::None);
    document->reload(loaded, QByteArray(), false);
    QCOMPARE(document->getVersion(), version);
    QVERIFY(document->getDocument() == changed);
    QCOMPARE(document->getRetiredChangeRefusalCount(), 4);
    QCOMPARE(QByteArray(document->getLastRetiredChangeRefusal()), QByteArrayLiteral("reload"));

    // The test mode names the entry point
    pdf::PDFDeferredDeletion::setTestMode(true);
    QTest::ignoreMessage(QtWarningMsg, qPrintable(QStringLiteral("%1: restore").arg(QLatin1String(pdf::PDFAppDocument::RETIRED_CHANGE_MESSAGE))));
    document->restore(loaded, pdf::PDFModifiedDocument::None);
    pdf::PDFDeferredDeletion::setTestMode(wasTestMode);
    QCOMPARE(document->getRetiredChangeRefusalCount(), 5);
    QCOMPARE(document->getVersion(), version);
    QVERIFY(document->getDocument() == changed);

    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(document.isNull());
    QVERIFY(tab.isNull());
}

void AppDocumentTest::operationOfRetiredDocument()
{
    // A slot of operationsChanged closes the tab (PA6: retire, the document stays whole until the event loop):
    // the caller gets no operation, so it starts no work for the closed document
    QPointer<QObject> tab = new QObject();
    QPointer<pdf::PDFAppDocument> document = new pdf::PDFAppDocument(nullptr, tab);
    QObject receiver;
    QObject::connect(document.data(), &pdf::PDFAppDocument::operationsChanged, &receiver, [&tab]() { pdf::PDFDeferredDeletion::retire(tab.data()); });
    QVERIFY(document->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false) == nullptr);
    QVERIFY(document);
    QVERIFY(pdf::PDFDeferredDeletion::isRetired(document.data()));

    // The document of an open tab gives its operation
    QPointer<QObject> openTab = new QObject();
    QPointer<pdf::PDFAppDocument> openDocument = new pdf::PDFAppDocument(nullptr, openTab);
    QPointer<pdf::PDFAppDocumentOperation> operation = openDocument->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);
    QVERIFY(operation);
    QCOMPARE(openDocument->getOperations().size(), size_t(1));
    operation->finish();
    pdf::PDFDeferredDeletion::retire(openTab.data());

    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(tab.isNull());
    QVERIFY(openTab.isNull());
}

void AppDocumentTest::operations()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Operations.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QSignalSpy spy(document, &pdf::PDFAppDocument::operationsChanged);

    pdf::PDFAppDocumentOperation* print = document->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Print"), false);
    pdf::PDFAppDocumentOperation* index = document->beginOperation(pdf::PDFAppDocumentOperationKind::Index, QStringLiteral("Index"), false);
    QCOMPARE(document->getOperations().size(), size_t(2));
    QVERIFY(print->isAskedBeforeClose());
    QVERIFY(!index->isAskedBeforeClose());
    QVERIFY(!document->isBlockedByOperation());

    // The progress of an operation, which is asked about, is the progress of the tab
    print->setProgress(40);
    QCOMPARE(print->getProgress(), 40);
    QCOMPARE(tab->getTabProgress(), 0.4);
    QTRY_COMPARE(fixture.window->getTabBar()->getTabProgress(AppDocumentTestHelper::tabIndex(fixture.window, tab)), 0.4);
    print->setProgress(1000);
    QCOMPARE(print->getProgress(), 100);

    QSignalSpy cancelSpy(index, &pdf::PDFAppDocumentOperation::cancelRequested);
    index->requestCancel();
    index->requestCancel();
    QCOMPARE(cancelSpy.count(), 1);
    QVERIFY(index->isCancelRequested());
    index->finish();
    index->finish();
    print->finish();
    QVERIFY(document->getOperations().empty());
    QVERIFY(spy.count() >= 4);
    fixture.settle();
    QVERIFY(tab->getTabProgress() < 0.0);
}

void AppDocumentTest::lockAndPopover()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Lock.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFDocumentTabBar* tabBar = fixture.window->getTabBar();
    const int index = AppDocumentTestHelper::tabIndex(fixture.window, tab);

    // Lock document (File panel): the amber lock in the tab, the editing commands off
    QAction* lock = fixture.window->getCommandAction(pdf::PDFAppCommands::lockDocument());
    QVERIFY(lock->isEnabled());
    QVERIFY(!lock->isChecked());
    QVERIFY(AppDocumentTestHelper::change(document, QStringLiteral("Before lock")));
    lock->trigger();
    QVERIFY(document->isLocked());
    QVERIFY(lock->isChecked());
    QVERIFY(tabBar->isTabLocked(index));
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::undo())->isEnabled());

    // A click on the lock of the tab opens the popover 266:12435
    const QRect lockRect = tabBar->getTabLockRect(index);
    QVERIFY(!lockRect.isEmpty());
    QCOMPARE(tabBar->getLockAt(lockRect.center()), index);
    QSignalSpy lockSpy(tabBar, &pdf::PDFDocumentTabBar::lockClicked);
    QTest::mouseClick(tabBar, Qt::LeftButton, Qt::NoModifier, lockRect.center());
    QCOMPARE(lockSpy.count(), 1);
    QTRY_VERIFY(tab->getLockPopover() && tab->getLockPopover()->isVisible());
    pdf::PDFAppLockPopover* popover = tab->getLockPopover();
    QVERIFY(AppDocumentTestHelper::texts(popover).contains(QStringLiteral("Document is locked")));

    // The panel lies below the tab at the lock
    const QPoint lockGlobal = tabBar->mapToGlobal(lockRect.center());
    QVERIFY(popover->geometry().contains(QPoint(lockGlobal.x(), popover->geometry().center().y())));
    QVERIFY(popover->mapToGlobal(QPoint(0, popover->height())).y() > lockGlobal.y());

    // Unlock
    QPointer<pdf::PDFAppLockPopover> popoverGuard(popover);
    popover->getUnlockButton()->click();
    fixture.settle();
    QVERIFY(!popoverGuard);
    QVERIFY(!document->isLocked());
    QVERIFY(!tabBar->isTabLocked(index));
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::undo())->isEnabled());

    // An unlocked tab has no popover, a press beside the lock is no click on it
    tab->showLockPopover(QRect(0, 0, 10, 10));
    QVERIFY(!tab->getLockPopover());
    document->setLocked(true);
    QTest::mousePress(tabBar, Qt::LeftButton, Qt::NoModifier, lockRect.center());
    QTest::mouseRelease(tabBar, Qt::LeftButton, Qt::NoModifier, lockRect.center() + QPoint(60, 0));
    QCOMPARE(lockSpy.count(), 1);
    QCOMPARE(tabBar->getLockAt(QPoint(-10, -10)), -1);
    QVERIFY(tabBar->getTabLockRect(-1).isEmpty());

    // Esc closes the popover (it is deleted)
    QTest::mouseClick(tabBar, Qt::LeftButton, Qt::NoModifier, tabBar->getTabLockRect(index).center());
    QTRY_VERIFY(tab->getLockPopover() && tab->getLockPopover()->isVisible());
    popoverGuard = tab->getLockPopover();
    QTest::keyClick(popoverGuard.data(), Qt::Key_Escape);
    fixture.settle();
    QVERIFY(!popoverGuard);

    // The popover is closed, when the document is unlocked by the command
    QTest::mouseClick(tabBar, Qt::LeftButton, Qt::NoModifier, tabBar->getTabLockRect(index).center());
    QTRY_VERIFY(tab->getLockPopover());
    popoverGuard = tab->getLockPopover();
    lock->trigger();
    fixture.settle();
    QVERIFY(!popoverGuard);
    QVERIFY(!document->isLocked());
}

void AppDocumentTest::lockStoredInRecent()
{
    // The lock applies also at the next opening (recent_file.locked)
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Stored.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    tab->getDocument()->setLocked(true);
    QVERIFY(AppDocumentTestHelper::recent(fixture, tab->getDocument()->getFilePath()).locked);
    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();

    tab = fixture.open(file);
    QVERIFY(tab);
    QVERIFY(tab->getDocument()->isLocked());
    QVERIFY(tab->isTabLocked());
    tab->getDocument()->setLocked(false);
    QVERIFY(!AppDocumentTestHelper::recent(fixture, tab->getDocument()->getFilePath()).locked);
}

void AppDocumentTest::editCopy()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Original.pdf"), 3));
    QVERIFY(tab);
    pdf::PDFAppDocument* original = tab->getDocument();
    original->setLocked(true);

    // Edit a Copy of the popover: a new tab after the original, no file, modified
    QTest::mouseClick(fixture.window->getTabBar(), Qt::LeftButton, Qt::NoModifier, fixture.window->getTabBar()->getTabLockRect(AppDocumentTestHelper::tabIndex(fixture.window, tab)).center());
    QTRY_VERIFY(tab->getLockPopover());
    const int tabCount = fixture.window->getTabs().size();
    tab->getLockPopover()->getEditCopyButton()->click();
    fixture.settle();
    QCOMPARE(fixture.window->getTabs().size(), tabCount + 1);
    pdf::PDFAppDocumentTab* copyTab = fixture.currentDocumentTab();
    QVERIFY(copyTab);
    QVERIFY(copyTab != tab);
    QCOMPARE(AppDocumentTestHelper::tabIndex(fixture.window, copyTab), AppDocumentTestHelper::tabIndex(fixture.window, tab) + 1);
    pdf::PDFAppDocument* copy = copyTab->getDocument();
    QVERIFY(copy->isReady());
    QVERIFY(copy->isCopy());
    QVERIFY(copy->getFilePath().isEmpty());
    QCOMPARE(copy->getTitle(), QStringLiteral("Copy of Original.pdf"));
    QCOMPARE(copyTab->getTabTitle(), QStringLiteral("Copy of Original.pdf"));
    QVERIFY(copy->isModified());
    QCOMPARE(copy->getUnsavedChangeCount(), -1);
    QVERIFY(!copy->isLocked());
    QCOMPARE(copy->getDocument(), original->getDocument());
    QCOMPARE(copy->getOriginalData(), original->getOriginalData());
    QVERIFY(copyTab->isViewShown());
    QVERIFY(original->isLocked());

    // The copy can be changed; undo back to its start keeps it modified (no file)
    QVERIFY(AppDocumentTestHelper::change(copy, QStringLiteral("Copy change")));
    QVERIFY(copy->getUndoStack()->undo());
    QVERIFY(copy->isModified());

    // The command Edit a Copy of the window, a copy of a copy
    fixture.window->getCommandAction(pdf::PDFAppCommands::editCopy())->trigger();
    fixture.settle();
    QCOMPARE(fixture.currentDocumentTab()->getDocument()->getTitle(), QStringLiteral("Copy of Copy of Original.pdf"));
    QCOMPARE(fixture.window->getOpenDocuments().back().path, QString());

    // A saved copy (package E: setSavedAs) gets its file and title
    pdf::PDFAppDocument* second = fixture.currentDocumentTab()->getDocument();
    const QString target = fixture.path(QStringLiteral("Saved copy.pdf"));
    QFile targetFile(target);
    QVERIFY(targetFile.open(QIODevice::WriteOnly));
    targetFile.write(second->getOriginalData());
    targetFile.close();
    QSignalSpy fileSpy(second, &pdf::PDFAppDocument::fileChanged);
    second->setSavedAs(second->getVersion(), target, second->getOriginalData());
    QCOMPARE(fileSpy.count(), 1);
    QVERIFY(!second->isCopy());
    QVERIFY(!second->isModified());
    QCOMPARE(second->getTitle(), QStringLiteral("Saved copy.pdf"));
    QTRY_COMPARE(fixture.window->getTabBar()->tabText(fixture.window->getTabBar()->currentIndex()), QStringLiteral("Saved copy.pdf"));

    // Refusals: a copy of a document, which is not shown, or into a shown document
    QVERIFY(!fixture.window->openDocumentCopy(nullptr));
    QVERIFY(!copyTab->openCopyOf(original));
    pdf::PDFAppDocument loading(nullptr, nullptr);
    QVERIFY(!fixture.window->openDocumentCopy(&loading));
    QVERIFY(!loading.setCopyOf(&loading));
}

void AppDocumentTest::closeTab()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Close.pdf"), 1));
    QVERIFY(tab);
    const QString id = tab->getDocumentId();
    QPointer<pdf::PDFAppDocumentTab> guard(tab);

    QVERIFY(fixture.window->closeTab(tab));
    fixture.settle();
    QVERIFY(!guard);
    QVERIFY(!fixture.context->getDocumentRegistry()->findDocument(id));
    QVERIFY(!fixture.window->findDocumentTab(id));

    // The route of a closed document is Page Not Found
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(id));
    fixture.settle();
    QVERIFY(!qobject_cast<pdf::PDFAppDocumentTab*>(fixture.window->getCurrentTab()));
}

void AppDocumentTest::closeUnsaved()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Unsaved.pdf"), 1));
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("A")));
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("B")));

    // Cancel (Esc) keeps the tab; the texts of 955:144943. A0: the question is shown and the close returns; the
    // answer continues the flow of the tab
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    pdf::PDFAppCloseUnsavedDialog* dialog = AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>();
    QVERIFY(dialog);
    const QStringList texts = AppDocumentTestHelper::texts(dialog);
    QCOMPARE(dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Discard)->text(), QString::fromUtf8("Don\u2019t Save"));
    QVERIFY(dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Save));
    QVERIFY(!dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Stop));

    // A second close while the question is open is refused (one flow of the tab), the question stays
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Refused);
    QCOMPARE(AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>(), dialog);

    // The quit of the window while the flow of the tab asks: refused, no second question
    QVERIFY(!fixture.window->close());
    fixture.settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>());
    QCOMPARE(AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>(), dialog);

    QTest::keyClick(dialog, Qt::Key_Escape);
    fixture.settle();
    QVERIFY(guard);
    QVERIFY(!tab->isLeaving());
    QVERIFY(texts.contains(QStringLiteral("Save the changes to Unsaved.pdf?")));
    QVERIFY(texts.contains(QStringLiteral("The document has 2 unsaved changes. If you close the tab without saving, the changes are lost.")));

    // Cancel by its button
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
    QVERIFY(guard);

    // The question deleted without an answer (with its parent: no finished): the flow ends as Cancel, the tab can
    // be closed again
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    delete AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>();
    fixture.settle();
    QVERIFY(guard);
    QVERIFY(!tab->isLeaving());

    // Don't Save closes the tab
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Discard));
    fixture.settle();
    QVERIFY(!guard);
    QVERIFY(pdftest::AppAsyncDialogs::isNothingOpen());

    // The texts of a copy and of a document with an unknown count
    pdf::PDFAppDocument document(nullptr, nullptr);
    QCOMPARE(pdf::PDFAppCloseUnsavedDialog::getChangesText(nullptr), QString());
    QCOMPARE(pdf::PDFAppCloseUnsavedDialog::getChangesText(&document), QStringLiteral("Unsaved changes"));
    QVERIFY(!pdf::PDFAppCloseUnsavedDialog::getText(nullptr).isEmpty());
}

void AppDocumentTest::closeUnsavedSave()
{
    // Save of the dialog: package E writes the file, the tab closes afterwards
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("SaveAndClose.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Saved title")));
    QSignalSpy saveSpy(tab, &pdf::PDFAppDocumentTab::saveFinished);

    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    QTRY_VERIFY_WITH_TIMEOUT(!guard, 20000);
    QCOMPARE(saveSpy.count(), 1);
    QCOMPARE(saveSpy.front().front().toBool(), true);

    // The file has the change
    pdf::PDFAppDocumentTab* reopened = fixture.open(file);
    QVERIFY(reopened);
    QCOMPARE(reopened->getDocument()->getDocument()->getInfo()->title, QStringLiteral("Saved title"));
    QCOMPARE(fixture.closeMessageBoxes(), 0);

    // A copy without a file: Save opens Save As; a canceled file dialog keeps the tab
    fixture.window->openDocumentCopy(reopened->getDocument());
    pdf::PDFAppDocumentTab* copyTab = fixture.currentDocumentTab();
    QVERIFY(copyTab && copyTab->getDocument()->isCopy());
    QPointer<pdf::PDFAppDocumentTab> copyGuard(copyTab);
    pdf::PDFAppFileDialogs::setSaveFileHandler([](QWidget*, const QString&) { return QString(); });
    QCOMPARE(fixture.window->requestCloseTab(copyTab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    fixture.settle();
    QTest::qWait(100);
    QVERIFY(copyGuard);
    QVERIFY(!copyTab->isClosingAfterSave());
    QVERIFY(!copyTab->isLeaving());
}

void AppDocumentTest::closeAndQuitUnsavedRestoredSigned()
{
    // Save of close-unsaved and Save All of quit-unsaved of a damaged signed file: never over the file, the question
    // of the copy (PDFAppDocumentSaver, save-restored); its Cancel keeps the tab and the window, the copy closes them
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::restoredSignedDocument(fixture.folder());
    QVERIFY(!file.isEmpty());
    const QByteArray original = [&file]() { QFile f(file); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }();
    auto findRestoredDialog = [&fixture]() -> pdf::PDFMessageBox*
    {
        for (pdf::PDFMessageBox* box : fixture.window->findChildren<pdf::PDFMessageBox*>(QStringLiteral("saveRestoredDialog")))
        {
            if (box->isVisible())
            {
                return box;
            }
        }
        return nullptr;
    };
    auto readFile = [](const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };

    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->isReady(), 20000);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Changed")));
    const QString target = fixture.path(QStringLiteral("Closed copy.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });

    // close-unsaved, Save: the question of the copy, Cancel keeps the tab with its changes
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    pdf::PDFMessageBox* dialog = nullptr;
    QTRY_VERIFY((dialog = findRestoredDialog()) != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("cancelButton"))->click();
    fixture.settle();
    QVERIFY(guard);
    QVERIFY(tab->getDocument()->isModified());
    QCOMPARE(readFile(file), original);

    // Save as Copy…: the copy is written, the tab closes, the file stays
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    QTRY_VERIFY((dialog = findRestoredDialog()) != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("saveCopyButton"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(!guard, 20000);
    QCOMPARE(readFile(file), original);
    QVERIFY(!readFile(target).startsWith(original));
    QVERIFY(readFile(target).startsWith("%PDF-"));

    // quit-unsaved, Save All: the same question; Cancel keeps the window, the copy lets it close
    tab = fixture.open(file);
    QVERIFY(tab);
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->isReady(), 20000);
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Quit")));
    const QString quitTarget = fixture.path(QStringLiteral("Quit copy.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([quitTarget](QWidget*, const QString&) { return quitTarget; });
    QVERIFY(!fixture.window->close());
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    QTRY_VERIFY((dialog = findRestoredDialog()) != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("cancelButton"))->click();
    fixture.settle();
    QTest::qWait(100);
    QVERIFY(fixture.window->isVisible());
    QVERIFY(tab->getDocument()->isModified());

    QVERIFY(!fixture.window->close());
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    QTRY_VERIFY((dialog = findRestoredDialog()) != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("saveCopyButton"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.window->isVisible(), 20000);
    QCOMPARE(readFile(file), original);
    QVERIFY(readFile(quitTarget).startsWith("%PDF-"));
}

void AppDocumentTest::closeRunning()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Running.pdf"), 1));
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QPointer<pdf::PDFAppDocumentOperation> print = document->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);
    QPointer<pdf::PDFAppDocumentOperation> index = document->beginOperation(pdf::PDFAppDocumentOperationKind::Index, QStringLiteral("Index"), false);
    print->setProgress(25);

    // The title and the text name the operation (955:145813)
    QCOMPARE(pdf::PDFAppCloseRunningDialog::getTitle(document), QStringLiteral("Stop Printing and close the tab?"));
    QVERIFY(pdf::PDFAppCloseRunningDialog::getText(document).contains(QStringLiteral("25 %")));
    QCOMPARE(pdf::PDFAppCloseRunningDialog::getTitle(nullptr), QStringLiteral("Stop the operation and close the tab?"));

    // Keep Running keeps the tab and the operations
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseRunningDialog>(pdf::PDFAppDocumentChoice::Keep));
    QVERIFY(guard);
    QVERIFY(!print->isCancelRequested());

    // Stop and Close requests the stop of every operation and closes the tab
    QVERIFY(print->isCancelRequested() == false);
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseRunningDialog>(pdf::PDFAppDocumentChoice::Stop));
    fixture.settle();
    QVERIFY(!guard);

    // A tab with background operations only closes without a question
    tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Background.pdf"), 1));
    QVERIFY(tab);
    guard = tab;
    QPointer<pdf::PDFAppDocumentOperation> background = tab->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Signatures, QStringLiteral("Signatures"), false);
    QPointer<pdf::PDFAppDocumentOperation> textIndex = tab->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Index, QStringLiteral("Index"), false);
    textIndex->setProgress(50);
    QCOMPARE(tab->getTabProgress(), 0.5);
    QSignalSpy cancelSpy(background.data(), &pdf::PDFAppDocumentOperation::cancelRequested);
    QSignalSpy indexCancelSpy(textIndex.data(), &pdf::PDFAppDocumentOperation::cancelRequested);
    QVERIFY(fixture.window->closeTab(tab));
    QCOMPARE(cancelSpy.count(), 1);
    QCOMPARE(indexCancelSpy.count(), 1);
    fixture.settle();
    QVERIFY(!guard);
    Q_UNUSED(index);
}

void AppDocumentTest::quitUnsaved()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Project_Report.pdf"), 2));
    pdf::PDFAppDocumentTab* second = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Invoice.pdf"), 2));
    pdf::PDFAppDocumentTab* clean = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Clean.pdf"), 2));
    QVERIFY(first && second && clean);
    QVERIFY(AppDocumentTestHelper::change(first->getDocument(), QStringLiteral("X")));
    QVERIFY(AppDocumentTestHelper::change(second->getDocument(), QStringLiteral("Y")));

    // Cancel keeps the window; the list names the two documents. A0: the close is ignored while the question is
    // open; its answer continues the flow of the window
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    pdf::PDFAppQuitUnsavedDialog* dialog = AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>();
    QVERIFY(dialog);
    const int rows = dialog->getList()->getItemCount();
    const QStringList texts = AppDocumentTestHelper::texts(dialog);
    QList<int> rowHeights;
    for (const QWidget* row : dialog->getList()->findChildren<QWidget*>(QStringLiteral("itemRow")))
    {
        rowHeights << row->height();
    }

    // A second close while the question is open is refused, the question stays (one flow of the window)
    QVERIFY(!fixture.window->close());
    QCOMPARE(AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>(), dialog);
    dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Cancel)->click();
    fixture.settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
    QCOMPARE(rows, 2);

    // document-row 955:150708: 49 px (the name in a line of 16 px, the folder in a line of 15 px)
    QCOMPARE(rowHeights, QList<int>({ 49, 49 }));
    QVERIFY(texts.contains(QStringLiteral("Save the changes before quitting?")));
    QVERIFY(texts.contains(QStringLiteral("2 documents have unsaved changes. If you quit without saving, the changes are lost.")));
    QVERIFY(texts.contains(QStringLiteral("1 unsaved change")));

    // Quit Without Saving closes the window; the window announces its close once per quit (L3 of the review of A0: the
    // close after the answer is the same quit)
    QSignalSpy closingSpy(fixture.window.data(), &pdf::PDFAppMainWindow::closing);
    QVERIFY(!fixture.window->close());
    QCOMPARE(closingSpy.count(), 1);
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Discard));
    QVERIFY(!fixture.window->isVisible());
    QCOMPARE(closingSpy.count(), 1);
}

void AppDocumentTest::quitSaveAll()
{
    pdftest::AppDocumentFixture fixture;
    const QString firstFile = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("First.pdf"), 1);
    const QString secondFile = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second.pdf"), 1);
    pdf::PDFAppDocumentTab* first = fixture.open(firstFile);
    pdf::PDFAppDocumentTab* second = fixture.open(secondFile);
    QVERIFY(first && second);
    QVERIFY(AppDocumentTestHelper::change(first->getDocument(), QStringLiteral("First saved")));
    QVERIFY(AppDocumentTestHelper::change(second->getDocument(), QStringLiteral("Second saved")));

    // Save All saves both and closes the window
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.window->isVisible(), 20000);
    QVERIFY(!first->getDocument()->isModified());
    QVERIFY(!second->getDocument()->isModified());

    // A failed save keeps the window: a copy, whose Save As is canceled
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.data()));
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(first->getDocument());
    QVERIFY(copy);
    pdf::PDFAppFileDialogs::setSaveFileHandler([](QWidget*, const QString&) { return QString(); });
    QVERIFY(!fixture.window->close());
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
    QTest::qWait(200);
    fixture.settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(copy->getDocument()->isModified());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
}

/// The session manager of the system replaced by a recorder (QSessionManager has
/// no public constructor)
class AppDocumentSessionManager : public pdf::PDFAppSessionManager
{
public:
    virtual bool allowsInteraction() override { ++interactionRequests; return isInteractionAllowed; }
    virtual void release() override { ++releaseCount; }
    virtual void cancel() override { ++cancelCount; }

    bool isInteractionAllowed = true;
    int interactionRequests = 0;
    int releaseCount = 0;
    int cancelCount = 0;
};

void AppDocumentTest::sessionEndUnsaved()
{
    // Step 9, N7: the end of the session of the system (logoff, shutdown) asks about
    // the unsaved changes by quit-unsaved 955:145378 - Qt itself neither asks nor
    // closes the windows
    pdftest::AppDocumentFixture fixture;
    QVERIFY(pdf::PDFAppSessionEnd::isInstalled());
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Session.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    QCOMPARE(fixture.context->getSettings().getString(pdf::PDFSettingKeys::windowGeometry()), QString());

    // No unsaved changes: no question, the session may end; the last session and the
    // geometry are stored as at a quit (O29)
    pdftest::NestedEventLoopGuard loopGuard;
    {
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::NoChanges);
        fixture.settle();
        QVERIFY(pdftest::AppAsyncDialogs::isNothingOpen());
        QVERIFY(!pdf::PDFAppSessionEndQuestion::getCurrent());
        QCOMPARE(manager.cancelCount, 0);
        QVERIFY(!fixture.context->getSettings().getString(pdf::PDFSettingKeys::windowGeometry()).isEmpty());
        // The session is stored, but not ended: the system may cancel its end
        QCOMPARE(fixture.context->getDatabase()->getConnection()->queryInteger("SELECT COUNT(*) FROM session_document WHERE path LIKE '%Session.pdf'", -1), qint64(1));
        QVERIFY(!pdftest::TestSessions::getLast(fixture.context->getSessions()));
    }

    // Unsaved changes (A0, owner 2026-11-21): the end of the session is canceled at once, no question inside the
    // handler; the question follows from the event loop. Cancel keeps everything, nothing is remembered.
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Changed before the logoff")));
    {
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        QCOMPARE(manager.cancelCount, 1);
        QCOMPARE(manager.releaseCount, 0);
        QVERIFY(!AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>());
        fixture.settle();
        pdf::PDFAppQuitUnsavedDialog* dialog = AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>();
        QVERIFY(dialog);
        QCOMPARE(dialog->getList()->getItemCount(), 1);
        QVERIFY(pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));

        // A second end of the session while the question is open: canceled again, no second question
        AppDocumentSessionManager second;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&second), pdf::PDFAppSessionEnd::Outcome::Canceled);
        QCOMPARE(second.cancelCount, 1);
        fixture.settle();
        QCOMPARE(fixture.window->findChildren<pdf::PDFAppQuitUnsavedDialog*>().size(), qsizetype(1));
        QCOMPARE(AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>(), dialog);

        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
        QVERIFY(tab->getDocument()->isModified());
        QVERIFY(fixture.window->isVisible());
        QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
        QVERIFY(!pdf::PDFAppSessionEnd::isDiscarded(tab->getDocument()));

        // Nothing is remembered: the next end of the session is canceled again
        AppDocumentSessionManager third;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&third), pdf::PDFAppSessionEnd::Outcome::Canceled);
        QCOMPARE(third.cancelCount, 1);
        fixture.settle();
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
    }

    // The question deleted without an answer: as Cancel - the flow of the window ends, nothing is remembered
    {
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        fixture.settle();
        delete AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>();
        fixture.settle();
        QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
        QVERIFY(!pdf::PDFAppSessionEndQuestion::getCurrent());
        QVERIFY(!pdf::PDFAppSessionEnd::isDiscarded(tab->getDocument()));
    }

    // Quit Without Saving: the file is not written, the application does not quit; the decision is remembered - the
    // next end of the session goes on without a question
    auto readFile = [](const QString& path)
    {
        QFile fileData(path);
        return fileData.open(QIODevice::ReadOnly) ? fileData.readAll() : QByteArray();
    };
    const QByteArray original = readFile(file);
    {
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        fixture.settle();
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Discard));
        QVERIFY(fixture.window->isVisible());
        QCOMPARE(readFile(file), original);
        QVERIFY(pdf::PDFAppSessionEnd::isDiscarded(tab->getDocument()));
        QVERIFY(!pdf::PDFAppSessionEnd::isSessionEnding());

        // H1 of the review of A0: the decision belongs to the end of the session only - a quit of the user asks about
        // the changes as before A0 (the end of the session has been canceled)
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
        QVERIFY(fixture.window->isVisible());

        AppDocumentSessionManager next;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&next), pdf::PDFAppSessionEnd::Outcome::NoChanges);
        QCOMPARE(next.cancelCount, 0);
        QVERIFY(pdf::PDFAppSessionEnd::isSessionEnding());
        fixture.settle();
        QVERIFY(pdftest::AppAsyncDialogs::isNothingOpen());

        // The end of the session allowed and then canceled by another application: the user works with PDF4QT again,
        // a quit asks as before A0
        Q_EMIT qGuiApp->applicationStateChanged(Qt::ApplicationActive);
        QVERIFY(!pdf::PDFAppSessionEnd::isSessionEnding());
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
        QVERIFY(fixture.window->isVisible());
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&next), pdf::PDFAppSessionEnd::Outcome::NoChanges);
        QCOMPARE(next.cancelCount, 0);

        // Qt closes the windows, when the session ends (Windows: quit() at
        // WM_ENDSESSION, X11: Die of the session manager): the discarded changes are
        // not asked about a second time (review RFIX2), a running operation is not asked about either
        QPointer<pdf::PDFAppDocumentOperation> print = tab->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);
        QVERIFY(fixture.window->close());
        QVERIFY(print);
        print->finish();
        fixture.settle();
        QVERIFY(pdftest::AppAsyncDialogs::isNothingOpen());
        QVERIFY(tab->getDocument()->isModified());
        QCOMPARE(readFile(file), original);
        fixture.window->show();
        QVERIFY(QTest::qWaitForWindowExposed(fixture.window.data()));

        // A change after the decision is a new change: the window asks again
        QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Changed after the discard")));
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
        QVERIFY(fixture.window->isVisible());
    }

    // Save All: the file is written after the answer; the application does not quit, the next end of the session goes
    // on (nothing unsaved)
    {
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        QCOMPARE(manager.cancelCount, 1);
        fixture.settle();
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
        QTRY_VERIFY_WITH_TIMEOUT(!tab->getDocument()->isModified(), 20000);
        QTRY_VERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
        QVERIFY(fixture.window->isVisible());
        const QByteArray saved = readFile(file);
        QVERIFY(saved != original);

        AppDocumentSessionManager next;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&next), pdf::PDFAppSessionEnd::Outcome::NoChanges);
        QCOMPARE(next.cancelCount, 0);
    }

    // A save, which fails (Save As of a copy canceled): the copy stays unsaved, nothing is remembered
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(tab->getDocument());
    QVERIFY(copy);
    QVERIFY(copy->getDocument()->isModified());
    pdf::PDFAppFileDialogs::setSaveFileHandler([](QWidget*, const QString&) { return QString(); });
    {
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        QCOMPARE(manager.cancelCount, 1);
        fixture.settle();
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
        QTest::qWait(100);
        fixture.settle();
        QVERIFY(copy->getDocument()->isModified());
        QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
        QVERIFY(!pdf::PDFAppSessionEnd::isDiscarded(copy->getDocument()));
    }

    // Unsaved changes without the permission of the session manager to ask: never lost silently - the end of the
    // session is canceled without a question inside the handler; the question follows as above
    {
        AppDocumentSessionManager manager;
        manager.isInteractionAllowed = false;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::CanceledWithoutInteraction);
        QCOMPARE(manager.cancelCount, 1);
        QVERIFY(!AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>());
        fixture.settle();
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
        QVERIFY(copy->getDocument()->isModified());
    }

    // The end of the session while the quit of the window asks (its flow runs): canceled, no second question
    {
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>());
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        QCOMPARE(manager.cancelCount, 1);
        fixture.settle();
        int visibleQuestions = 0;
        for (const pdf::PDFAppQuitUnsavedDialog* question : fixture.window->findChildren<pdf::PDFAppQuitUnsavedDialog*>())
        {
            visibleQuestions += question->isVisible() ? 1 : 0;
        }
        QCOMPARE(visibleQuestions, 1);
        QVERIFY(!pdf::PDFAppSessionEndQuestion::getCurrent());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
        QVERIFY(fixture.window->isVisible());
        QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
    }

    // The window deleted while the question is open: nothing used after it
    {
        QPointer<pdf::PDFAppMainWindow> window = fixture.window;
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        QCOMPARE(manager.cancelCount, 1);
        fixture.settle();
        QVERIFY(AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>());
        AppDocumentTestHelper::deleteNow(window.data());
        fixture.settle();
        QVERIFY(!window);
        QVERIFY(!pdf::PDFAppSessionEndQuestion::getCurrent());
    }
}

void AppDocumentTest::fileOpenEvent()
{
    // Step 9, N2: a document opened in the Finder of macOS (QFileOpenEvent of the
    // application) opens as a forwarded file
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Finder.pdf"), 2);
    QFileOpenEvent event(QUrl::fromLocalFile(file));
    QVERIFY(QCoreApplication::sendEvent(qApp, &event));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.window->getDocumentTabs().size(), qsizetype(1), 20000);
    QCOMPARE(QFileInfo(fixture.window->getDocumentTabs().front()->getDocument()->getFilePath()), QFileInfo(file));

    // An address, which is not a local file, is refused as an invalid argument
    QFileOpenEvent remote(QUrl(QStringLiteral("https://example.com/remote.pdf")));
    QVERIFY(QCoreApplication::sendEvent(qApp, &remote));
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    const std::vector<pdf::PDFAppOpenFailure>& failures = fixture.window->getOpenFailedDialog()->getFailures();
    QCOMPARE(failures.size(), size_t(1));
    QCOMPARE(failures[0].name, QStringLiteral("Invalid argument https://example.com/remote.pdf."));
    QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(1));
    fixture.closeMessageBoxes();

    // The request of the system before a window exists (macOS sends it at the start)
    // waits for the first window
    const QString early = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Early.pdf"), 1);
    {
        pdf::PDFAppContext context(pdf::PDFAppCommandLine::parse({ QStringLiteral("PDF4QT"), QStringLiteral("--portable") }, QDir::currentPath()));
        pdf::PDFDatabaseOptions options;
        options.memoryName = QStringLiteral("/pdf4qt-fileopen-%1").arg(QCoreApplication::applicationPid());
        context.open(options);
        QFileOpenEvent earlyEvent(QUrl::fromLocalFile(early));
        QVERIFY(QCoreApplication::sendEvent(qApp, &earlyEvent));
        fixture.settle();

        QPointer<pdf::PDFAppMainWindow> window = new pdf::PDFAppMainWindow(&context);
        window->show();
        QTRY_COMPARE_WITH_TIMEOUT(window->getDocumentTabs().size(), qsizetype(1), 20000);
        QCOMPARE(QFileInfo(window->getDocumentTabs().front()->getDocument()->getFilePath()), QFileInfo(early));
        AppDocumentTestHelper::deleteNow(window.data());
        fixture.settle();
    }
    QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(1));

    // The forwarded request of the command line: a missing file and a refused address
    pdf::PDFAppInstanceRequest request = pdf::PDFAppContext::createFileOpenRequest(QUrl::fromLocalFile(fixture.path(QStringLiteral("missing.pdf"))));
    QCOMPARE(request.files, QStringList({ QDir::cleanPath(fixture.path(QStringLiteral("missing.pdf"))) }));
    QVERIFY(request.errors.isEmpty());
    request = pdf::PDFAppContext::createFileOpenRequest(QUrl(QStringLiteral("ftp://host/x.pdf")));
    QVERIFY(request.files.isEmpty());
    QCOMPARE(request.errors, QStringList({ QStringLiteral("Invalid argument ftp://host/x.pdf.") }));
}

void AppDocumentTest::lastSession()
{
    // The documents of a closed window are the last session (with their pages)
    pdftest::AppDocumentFixture fixture;
    const QString firstFile = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("SessionA.pdf"), 4);
    const QString secondFile = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("SessionB.pdf"), 4);
    QVERIFY(fixture.open(firstFile, 3));
    QVERIFY(fixture.open(secondFile, 2));
    QTRY_COMPARE(fixture.currentDocumentTab()->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));
    QVERIFY(fixture.window->close());

    std::optional<pdf::PDFSession> session = pdftest::TestSessions::getLast(fixture.context->getSessions());
    QVERIFY(session);
    QCOMPARE(session->documents.size(), size_t(2));
    QCOMPARE(session->documents[0].page, 3);
    QCOMPARE(session->documents[1].page, 2);

    // Restore last session of the Home page opens them at their pages
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.data()));
    for (pdf::PDFAppDocumentTab* tab : fixture.window->getDocumentTabs())
    {
        QVERIFY(fixture.window->closeTab(tab));
    }
    fixture.settle();

    // D1-4 of the review of the manual: a window closed without documents (a start only to look into the settings)
    // keeps the last session, at a quit and at the end of the session of the system
    QVERIFY(fixture.window->close());
    session = pdftest::TestSessions::getLast(fixture.context->getSessions());
    QVERIFY(session);
    QCOMPARE(session->documents.size(), size_t(2));
    QCOMPARE(QFileInfo(session->documents[0].path), QFileInfo(firstFile));
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.data()));
    {
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::NoChanges);
        fixture.settle();
    }
    session = pdftest::TestSessions::getLast(fixture.context->getSessions());
    QVERIFY(session);
    QCOMPARE(session->documents.size(), size_t(2));

    fixture.window->activateTab(fixture.window->getHomeTab());
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::open());
    fixture.settle();
    pdf::PDFAppHomeBasePage* page = qobject_cast<pdf::PDFAppHomeBasePage*>(fixture.window->getHomeTab()->getPage());
    QVERIFY(page);
    page->restoreLastSession();
    QTRY_COMPARE(fixture.window->getDocumentTabs().size(), qsizetype(2));
    for (pdf::PDFAppDocumentTab* tab : fixture.window->getDocumentTabs())
    {
        QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    }
    QTRY_COMPARE(fixture.window->getDocumentTabs()[0]->getView()->getCurrentPageIndex(), pdf::PDFInteger(2));
    QTRY_COMPARE(fixture.window->getDocumentTabs()[1]->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));
}

void AppDocumentTest::workspacePages()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Workspace.pdf"), 5);
    const QString canonical = QFileInfo(file).canonicalFilePath();
    const std::vector<pdf::PDFAppOpenRequest> requests = pdf::PDFAppDocumentActions::getRequests({ { canonical, 4 }, { canonical, 2 }, { QStringLiteral("relative.pdf"), 1 } });
    QCOMPARE(requests.size(), size_t(1));
    QCOMPARE(requests.front().page, 0);
    QCOMPARE(requests.front().fallbackPage, 4);
    QVERIFY(!pdf::PDFAppDocumentActions::openRequests(nullptr, requests));
    QVERIFY(!pdf::PDFAppDocumentActions::openRequests(fixture.window->getHomeTab(), {}));
    QVERIFY(pdf::PDFAppDocumentActions::openRequests(fixture.window->getHomeTab(), requests));
    QTRY_VERIFY(fixture.currentDocumentTab());
    QVERIFY(AppDocumentTestHelper::waitLoaded(fixture.currentDocumentTab()));
    QTRY_COMPARE(fixture.currentDocumentTab()->getView()->getCurrentPageIndex(), pdf::PDFInteger(3));
}

void AppDocumentTest::emptyNewTabReplaced()
{
    // A document opened from an empty New tab takes its place
    pdftest::AppDocumentFixture fixture;
    QPointer<pdf::PDFAppTab> newTab = fixture.window->openNewTab();
    QVERIFY(newTab);
    const int index = AppDocumentTestHelper::tabIndex(fixture.window, newTab);
    const int tabCount = fixture.window->getTabs().size();

    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Replace.pdf"), 1));
    QVERIFY(tab);
    fixture.settle();
    QVERIFY(!newTab);
    QCOMPARE(fixture.window->getTabs().size(), tabCount);
    QCOMPARE(AppDocumentTestHelper::tabIndex(fixture.window, tab), index);

    // From any other tab the document gets a new tab after the current one
    fixture.window->activateTab(fixture.window->getHomeTab());
    QVERIFY(fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second.pdf"), 1)));
    QCOMPARE(fixture.window->getTabs().size(), tabCount + 1);
}

void AppDocumentTest::modalDeferral()
{
    // While a modal dialog is open, the files wait and open, when it closes
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Deferred.pdf"), 1);
    QPointer<pdf::PDFMessageBox> box = new pdf::PDFMessageBox(pdf::PDFThemeIcons::Badge::Information, QStringLiteral("Modal"), QString(), QDialogButtonBox::Ok, fixture.window);
    box->setWindowModality(Qt::ApplicationModal);
    box->show();
    QTRY_VERIFY(QApplication::activeModalWidget());

    fixture.window->openDocuments(QStringList({ file }), 0);
    QCOMPARE(fixture.window->getPendingRequestCount(), size_t(1));
    QVERIFY(fixture.window->getDocumentTabs().isEmpty());

    box->close();
    QTRY_COMPARE(fixture.window->getDocumentTabs().size(), qsizetype(1));
    QCOMPARE(fixture.window->getPendingRequestCount(), size_t(0));
    delete box.data();

    // A modal dialog deleted while the requests wait
    box = new pdf::PDFMessageBox(pdf::PDFThemeIcons::Badge::Information, QStringLiteral("Modal"), QString(), QDialogButtonBox::Ok, fixture.window);
    box->setWindowModality(Qt::ApplicationModal);
    box->show();
    QTRY_VERIFY(QApplication::activeModalWidget());
    fixture.window->openDocuments(QStringList({ pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Deferred2.pdf"), 1) }), 0);
    QCOMPARE(fixture.window->getPendingRequestCount(), size_t(1));
    delete box.data();
    QTRY_COMPARE(fixture.window->getDocumentTabs().size(), qsizetype(2));
}

void AppDocumentTest::forwardedRequest()
{
    // A request of another process: the errors join the dialog open-failed, the
    // files open at the page of the request
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Forwarded.pdf"), 6);
    pdf::PDFAppInstanceRequest request;
    request.files = QStringList({ file, fixture.path(QStringLiteral("gone.pdf")) });
    request.page = 5;
    request.errors = QStringList({ QStringLiteral("Unknown argument --pgae.") });
    fixture.window->handleOpenRequest(request);

    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    const std::vector<pdf::PDFAppOpenFailure> failures = fixture.window->getOpenFailedDialog()->getFailures();
    QCOMPARE(failures.size(), size_t(2));
    QCOMPARE(failures[0].isOption, true);
    QCOMPARE(failures[0].name, QStringLiteral("Unknown argument --pgae."));
    QCOMPARE(failures[1].isOption, false);
    QCOMPARE(fixture.window->getForwardedErrors(), request.errors);
    QVERIFY(AppDocumentTestHelper::texts(fixture.window->getOpenFailedDialog()).contains(QStringLiteral("Forwarded.pdf is open; these items were skipped:")));
    QCOMPARE(fixture.closeMessageBoxes(), 1);

    pdf::PDFAppDocumentTab* tab = fixture.currentDocumentTab();
    QVERIFY(tab);
    QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(4));
}

void AppDocumentTest::deletionDuringLoad()
{
    const QString sampleFolder = QDir::temp().filePath(QStringLiteral("pdf4qt-appdocument-%1").arg(QCoreApplication::applicationPid()));
    QDir().mkpath(sampleFolder);
    const QString file = pdftest::AppDocumentSamples::simple(sampleFolder, QStringLiteral("Deleted.pdf"), 200);

    // The tab closed while the file is read: the worker finishes alone
    {
        pdftest::AppDocumentFixture fixture;
        fixture.window->openDocuments(QStringList({ file }), 0);
        QPointer<pdf::PDFAppDocumentTab> tab = fixture.currentDocumentTab();
        QVERIFY(tab);
        QVERIFY(fixture.window->closeTab(tab));
        fixture.settle();
        QVERIFY(!tab);
        QTest::qWait(300);
        fixture.settle();
        QCOMPARE(fixture.closeMessageBoxes(), 0);
    }

    // The window deleted while the file is read
    {
        pdftest::AppDocumentFixture fixture;
        fixture.window->openDocuments(QStringList({ file }), 0);
        AppDocumentTestHelper::deleteNow(fixture.window.data());
        fixture.settle();
        QTest::qWait(300);
        fixture.settle();
    }

    // The document deleted by the application while it is read (its tab stays empty)
    {
        pdftest::AppDocumentFixture fixture;
        fixture.window->openDocuments(QStringList({ file }), 0);
        QPointer<pdf::PDFAppDocumentTab> tab = fixture.currentDocumentTab();
        QVERIFY(tab);
        AppDocumentTestHelper::deleteNow(tab->getDocument());
        QTest::qWait(300);
        fixture.settle();
        QVERIFY(tab);
        QVERIFY(!tab->getDocument());
        QVERIFY(fixture.window->closeTab(tab));
        fixture.settle();
    }

    // The tab deleted from its own signal loadFailed (the window closes it)
    {
        pdftest::AppDocumentFixture fixture;
        const QString damaged = AppDocumentTestHelper::damaged(fixture.folder());
        fixture.window->openDocuments(QStringList({ damaged }), 0);
        QPointer<pdf::PDFAppDocumentTab> tab = fixture.currentDocumentTab();
        QVERIFY(tab);
        QTRY_VERIFY(!tab);
        QTRY_VERIFY(fixture.window->getOpenFailedDialog());
        fixture.closeMessageBoxes();
    }

    // The window deleted while the password is checked (the second read), the tab
    // deleted while the file is read again (a reload)
    for (int scenario = 0; scenario < 2; ++scenario)
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(scenario == 0 ? pdftest::AppDocumentSamples::userPassword(fixture.folder()) : file);
        QVERIFY(tab);
        if (scenario == 0)
        {
            QVERIFY(tab->getLoader()->setPassword(pdftest::AppDocumentSamples::getUserPassword()));
            QVERIFY(tab->getLoader()->isRunning());
            AppDocumentTestHelper::deleteNow(fixture.window.data());
        }
        else
        {
            QVERIFY(tab->getDocument()->isReady());
            QVERIFY(tab->getLoader()->reload());
            QVERIFY(tab->getLoader()->isRunning());
            AppDocumentTestHelper::deleteNow(tab);
        }
        fixture.settle();
        QThreadPool::globalInstance()->waitForDone(60000);
        fixture.settle();
    }
    QDir(sampleFolder).removeRecursively();
}

void AppDocumentTest::deletionDuringDialogs()
{
    // The tab deleted while its question is open: the question returns Cancel
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Dialog.pdf"), 1));
        QVERIFY(tab);
        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Z")));
        pdftest::NestedEventLoopGuard loopGuard;
        QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
        QVERIFY(AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>());
        AppDocumentTestHelper::deleteNow(guard.data());
        fixture.settle();
        QVERIFY(!guard);
        QVERIFY(pdftest::AppAsyncDialogs::isNothingOpen());
    }

    // The window deleted while the quit question is open
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Quit.pdf"), 1));
        QVERIFY(tab);
        QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Q")));
        QPointer<pdf::PDFAppMainWindow> window = fixture.window;
        pdftest::NestedEventLoopGuard loopGuard;
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::findOpen<pdf::PDFAppQuitUnsavedDialog>());
        AppDocumentTestHelper::deleteNow(window.data());
        fixture.settle();
        QVERIFY(!window);
    }

    // The tab deleted while the close-running question is open
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Running.pdf"), 1));
        QVERIFY(tab);
        tab->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Mcp, QStringLiteral("Change"), true);
        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        pdftest::NestedEventLoopGuard loopGuard;
        QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
        QVERIFY(AppDocumentTestHelper::findOpen<pdf::PDFAppCloseRunningDialog>());
        AppDocumentTestHelper::deleteNow(guard.data());
        fixture.settle();
        QVERIFY(!guard);
    }

    // The window deleted while the dialog open-failed and the lock popover are shown
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Popover.pdf"), 1));
        QVERIFY(tab);
        tab->getDocument()->setLocked(true);
        fixture.window->reportOpenFailures({ pdf::PDFAppOpenFailure() });
        QTRY_VERIFY(fixture.window->getOpenFailedDialog());
        tab->showLockPopover(QRect(fixture.window->mapToGlobal(QPoint(100, 10)), QSize(12, 28)));
        QVERIFY(tab->getLockPopover());
        AppDocumentTestHelper::deleteNow(fixture.window.data());
        fixture.settle();
    }

    // The tab closed from the slot of a button of its lock popover by the real close of the window (RB-M6): it leaves
    // the window at once (the close needs no question), it is deleted from the event loop
    {
        pdftest::AppDocumentFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Unlock.pdf"), 1));
        QVERIFY(tab);
        const QString id = tab->getDocumentId();
        tab->getDocument()->setLocked(true);
        tab->showLockPopover(QRect(fixture.window->mapToGlobal(QPoint(100, 10)), QSize(12, 28)));
        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        pdftest::AppDocumentFixture* fixturePointer = &fixture;
        bool isClosed = false;
        QObject::connect(tab->getLockPopover(), &pdf::PDFAppLockPopover::unlockRequested, tab, [fixturePointer, guard, &isClosed]() { isClosed = guard && fixturePointer->retire(guard.data()); });
        tab->getLockPopover()->getUnlockButton()->click();
        QVERIFY(isClosed);
        QVERIFY(!fixture.window->findDocumentTab(id));
        QVERIFY(!fixture.window->getDocumentTabs().contains(guard.data()));
        fixture.settle();
        QVERIFY(!guard);
    }
}

void AppDocumentTest::deletionFromOwnSignals_data()
{
    QTest::addColumn<QString>("signal");
    QTest::addColumn<bool>("deleteWindow");
    for (const char* name : { "loaded", "passwordRequired", "passwordLoading", "passwordAccepted", "passwordWrong", "loaderFinished", "commit", "modified",
                              "undo", "redo", "lock", "unlockPopover", "reload", "signatures", "commandStates", "pageTitle", "editCopy",
                              "registryAdded", "registryChanged", "registryRemoved" })
    {
        QTest::newRow(QStringLiteral("%1-tab").arg(QLatin1String(name)).toLatin1().constData()) << QString::fromLatin1(name) << false;
        QTest::newRow(QStringLiteral("%1-window").arg(QLatin1String(name)).toLatin1().constData()) << QString::fromLatin1(name) << true;
    }
}

void AppDocumentTest::deletionFromOwnSignals()
{
    // The application deletes the tab (or the whole window) synchronously from a
    // signal of the document, of its loader, of the tab or of the registry, also
    // while the command dispatch of the window or the loader is on the stack: the
    // emitters must not use anything of the deleted objects after the signal (the
    // invalid reads are found by valgrind)
    QFETCH(QString, signal);
    QFETCH(bool, deleteWindow);

    pdftest::AppDocumentFixture fixture;
    QPointer<pdf::PDFAppMainWindow> window = fixture.window;
    QPointer<pdf::PDFAppDocumentTab> tab;
    QObject receiver;
    bool isDeleted = false;
    auto deleteNow = [&isDeleted, &tab, &window, deleteWindow]()
    {
        if (isDeleted)
        {
            return;
        }
        isDeleted = true;
        if (deleteWindow)
        {
            AppDocumentTestHelper::deleteNow(window.data());
        }
        else
        {
            AppDocumentTestHelper::deleteNow(tab.data());
        }
    };
    auto trigger = [&window](const QString& commandId)
    {
        QAction* action = window ? window->getCommandAction(commandId) : nullptr;
        if (!action || !action->isEnabled())
        {
            return false;
        }
        action->trigger();
        return true;
    };

    const bool isPassword = signal.startsWith(QStringLiteral("password"));
    QString file;
    if (isPassword)
    {
        file = pdftest::AppDocumentSamples::userPassword(fixture.folder());
    }
    else if (signal == QStringLiteral("signatures"))
    {
        file = pdftest::AppDocumentSamples::signedDocument(fixture.folder());
    }
    else
    {
        file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Own signals.pdf"), 3);
    }
    QVERIFY(!file.isEmpty());

    if (signal == QStringLiteral("loaded") || signal == QStringLiteral("passwordRequired") || signal == QStringLiteral("loaderFinished"))
    {
        // Connected before the worker has read the file
        fixture.window->openDocuments(QStringList({ file }), 0);
        tab = fixture.currentDocumentTab();
        QVERIFY(tab);
        pdf::PDFAppDocument* document = tab->getDocument();
        QVERIFY(document);
        if (signal == QStringLiteral("loaderFinished"))
        {
            connect(tab->getLoader(), &pdf::PDFAppDocumentLoader::finished, &receiver, deleteNow);
        }
        else
        {
            const pdf::PDFAppDocumentState expected = signal == QStringLiteral("loaded") ? pdf::PDFAppDocumentState::Ready : pdf::PDFAppDocumentState::PasswordRequired;
            connect(document, &pdf::PDFAppDocument::stateChanged, &receiver, [document, expected, deleteNow]()
            {
                if (document->getState() == expected)
                {
                    deleteNow();
                }
            });
        }
    }
    else if (isPassword)
    {
        tab = fixture.open(file);
        QVERIFY(tab);
        pdf::PDFAppDocument* document = tab->getDocument();
        QVERIFY(document);
        QCOMPARE(document->getState(), pdf::PDFAppDocumentState::PasswordRequired);

        // Loading = from setPassword itself, the others = from the result of the worker
        pdf::PDFAppDocumentState expected = pdf::PDFAppDocumentState::Loading;
        if (signal == QStringLiteral("passwordAccepted"))
        {
            expected = pdf::PDFAppDocumentState::Ready;
        }
        else if (signal == QStringLiteral("passwordWrong"))
        {
            expected = pdf::PDFAppDocumentState::PasswordRequired;
        }
        connect(document, &pdf::PDFAppDocument::stateChanged, &receiver, [document, expected, deleteNow]()
        {
            if (document->getState() == expected)
            {
                deleteNow();
            }
        });
        QVERIFY(tab->getLoader()->setPassword(signal == QStringLiteral("passwordAccepted") ? pdftest::AppDocumentSamples::getUserPassword() : QStringLiteral("wrong")));
    }
    else
    {
        tab = fixture.open(file);
        QVERIFY(tab);
        pdf::PDFAppDocument* document = tab->getDocument();
        QVERIFY(document);
        QVERIFY(document->isReady());
        fixture.settle();

        if (signal == QStringLiteral("commit"))
        {
            connect(document, &pdf::PDFAppDocument::documentChanged, &receiver, deleteNow);
            QVERIFY(trigger(pdf::PDFAppCommands::rotatePagesRight()));
        }
        else if (signal == QStringLiteral("modified"))
        {
            connect(document, &pdf::PDFAppDocument::modifiedChanged, &receiver, deleteNow);
            QVERIFY(trigger(pdf::PDFAppCommands::rotatePagesRight()));
        }
        else if (signal == QStringLiteral("undo") || signal == QStringLiteral("redo"))
        {
            QVERIFY(trigger(pdf::PDFAppCommands::rotatePagesRight()));
            fixture.settle();
            if (signal == QStringLiteral("redo"))
            {
                QVERIFY(trigger(pdf::PDFAppCommands::undo()));
                fixture.settle();
            }
            connect(document, &pdf::PDFAppDocument::documentChanged, &receiver, deleteNow);
            QVERIFY(trigger(signal == QStringLiteral("undo") ? pdf::PDFAppCommands::undo() : pdf::PDFAppCommands::redo()));
        }
        else if (signal == QStringLiteral("lock"))
        {
            connect(document, &pdf::PDFAppDocument::lockChanged, &receiver, deleteNow);
            QVERIFY(trigger(pdf::PDFAppCommands::lockDocument()));
        }
        else if (signal == QStringLiteral("unlockPopover"))
        {
            document->setLocked(true);
            tab->showLockPopover(QRect(fixture.window->mapToGlobal(QPoint(100, 10)), QSize(12, 28)));
            QVERIFY(tab->getLockPopover());
            connect(document, &pdf::PDFAppDocument::lockChanged, &receiver, deleteNow);
            tab->getLockPopover()->getUnlockButton()->click();
        }
        else if (signal == QStringLiteral("reload"))
        {
            connect(document, &pdf::PDFAppDocument::documentChanged, &receiver, deleteNow);
            QVERIFY(tab->getLoader()->reload());
        }
        else if (signal == QStringLiteral("signatures"))
        {
            // The results of the verification are cleared by the change
            QTRY_VERIFY_WITH_TIMEOUT(!document->getSignatureResults().empty(), 120000);
            connect(document, &pdf::PDFAppDocument::signatureResultsChanged, &receiver, deleteNow);
            QVERIFY(trigger(pdf::PDFAppCommands::rotatePagesRight()));
        }
        else if (signal == QStringLiteral("commandStates"))
        {
            connect(tab.data(), &pdf::PDFAppTab::commandStatesChanged, &receiver, deleteNow);
            QVERIFY(trigger(pdf::PDFAppCommands::rotatePagesRight()));
        }
        else if (signal == QStringLiteral("pageTitle"))
        {
            connect(tab.data(), &pdf::PDFAppTab::pageTitleChanged, &receiver, deleteNow);
            QVERIFY(trigger(pdf::PDFAppCommands::lockDocument()));
        }
        else if (signal == QStringLiteral("editCopy"))
        {
            connect(tab.data(), &pdf::PDFAppDocumentTab::editCopyRequested, &receiver, deleteNow);
            QVERIFY(trigger(pdf::PDFAppCommands::editCopy()));
        }
        else if (signal == QStringLiteral("registryAdded"))
        {
            // Another file is being opened by the window
            connect(fixture.context->getDocumentRegistry(), &pdf::PDFAppDocumentRegistry::documentAdded, &receiver, deleteNow);
            fixture.window->openDocuments(QStringList({ pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second.pdf"), 1) }), 0);
        }
        else if (signal == QStringLiteral("registryRemoved"))
        {
            // Another tab is closed (its document is destroyed with it)
            pdf::PDFAppDocumentTab* second = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second.pdf"), 1));
            QVERIFY(second);
            QVERIFY(second != tab);
            connect(fixture.context->getDocumentRegistry(), &pdf::PDFAppDocumentRegistry::documentRemoved, &receiver, deleteNow);
            QVERIFY(fixture.window->closeTab(second));
        }
        else if (signal == QStringLiteral("registryChanged"))
        {
            connect(fixture.context->getDocumentRegistry(), &pdf::PDFAppDocumentRegistry::documentChanged, &receiver, [document, deleteNow](pdf::PDFAppDocument* changed)
            {
                if (changed == document)
                {
                    deleteNow();
                }
            });
            QVERIFY(trigger(pdf::PDFAppCommands::lockDocument()));
        }
        else
        {
            QFAIL(qPrintable(signal));
        }
    }

    QTRY_VERIFY_WITH_TIMEOUT(isDeleted, 120000);
    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(120000);
    QTest::qWait(50);
    fixture.settle();
    QVERIFY(deleteWindow ? !window : !tab);

    // The window, which has lost its tab, stays usable
    if (!deleteWindow)
    {
        QVERIFY(window);
        QVERIFY(fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("After.pdf"), 1)));
        fixture.closeMessageBoxes();
    }
}

void AppDocumentTest::retireFromOwnSignals_data()
{
    QTest::addColumn<QString>("signal");
    QTest::newRow("lockFlowFinished") << QStringLiteral("lockFlowFinished");
    QTest::newRow("passwordLoading") << QStringLiteral("passwordLoading");
}

void AppDocumentTest::retireFromOwnSignals()
{
    // The retire variant of deletionFromOwnSignals (RD6-H1): a slot closes the tab by retire (inert, deleted later)
    // inside the flow, and the work after the signal leaves the closed tab alone.
    // - lockFlowFinished: the end of the flow of the lock (its finished) closes the tab: the document of the closed
    //   tab is not locked;
    // - passwordLoading: the document announces the reading of the password (Loading) and the window closes the tab:
    //   no reading starts.
    QFETCH(QString, signal);
    pdftest::AppDocumentFixture fixture;
    const bool isPassword = signal == QStringLiteral("passwordLoading");
    const QString file = isPassword ? pdftest::AppDocumentSamples::userPassword(fixture.folder())
                                    : pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Retired by own signal.pdf"), 2);
    QPointer<pdf::PDFAppDocumentTab> tab = fixture.open(file);
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocument> document = tab->getDocument();
    QVERIFY(document);
    fixture.settle();
    QObject receiver;
    bool isRetiredInSlot = false;

    if (isPassword)
    {
        QCOMPARE(document->getState(), pdf::PDFAppDocumentState::PasswordRequired);
        connect(document, &pdf::PDFAppDocument::stateChanged, &receiver, [&]()
        {
            if (tab && !isRetiredInSlot && document->getState() == pdf::PDFAppDocumentState::Loading)
            {
                isRetiredInSlot = fixture.retire(tab.data()) && pdf::PDFDeferredDeletion::isRetired(tab.data());
            }
        });
        QVERIFY(tab->getLoader()->setPassword(pdftest::AppDocumentSamples::getUserPassword()));
        QVERIFY(isRetiredInSlot);
        QVERIFY(!tab->getLoader()->isRunning());
    }
    else
    {
        // A direct retire: the window refuses a close while the flow of the lock runs
        QVERIFY(document->isReady() && !document->isLocked());
        connect(tab->getLeaveFlow(), &pdf::PDFAppLeaveFlow::finished, &receiver, [&]()
        {
            if (tab && !isRetiredInSlot)
            {
                pdf::PDFDeferredDeletion::retire(tab.data());
                isRetiredInSlot = pdf::PDFDeferredDeletion::isRetired(tab.data());
            }
        });
        QAction* lock = fixture.window->getCommandAction(pdf::PDFAppCommands::lockDocument());
        QVERIFY(lock && lock->isEnabled());
        lock->trigger();
        QVERIFY(isRetiredInSlot);
        QVERIFY(document);
        QVERIFY(!document->isLocked());
    }

    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(30000);
    fixture.settle();
    QVERIFY(!tab);
    QVERIFY(!AppDocumentTestHelper::recent(fixture, QFileInfo(file).canonicalFilePath()).locked);
}

void AppDocumentTest::hostileInput()
{
    pdftest::AppDocumentFixture fixture;

    // A password longer than the limit is wrong (never a crash)
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(tab);
    QVERIFY(tab->getLoader()->setPassword(QString(100000, QLatin1Char('p'))));
    QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    QVERIFY(tab->getDocument()->isPasswordWrong());

    // An empty file, a file of garbage with the PDF signature
    const QString empty = fixture.path(QStringLiteral("empty.pdf"));
    QFile emptyFile(empty);
    QVERIFY(emptyFile.open(QIODevice::WriteOnly));
    emptyFile.close();
    const QString garbage = fixture.path(QStringLiteral("garbage.pdf"));
    QFile garbageFile(garbage);
    QVERIFY(garbageFile.open(QIODevice::WriteOnly));
    QByteArray bytes("%PDF-1.7\n");
    QRandomGenerator generator(42);
    for (int i = 0; i < 100000; ++i)
    {
        bytes.append(char(generator.bounded(256)));
    }
    garbageFile.write(bytes);
    garbageFile.close();
    const int tabCount = fixture.window->getTabs().size();
    fixture.window->openDocuments(QStringList({ empty, garbage }), -5);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.window->getOpenFailedDialog(), 20000);
    QTRY_COMPARE(fixture.window->getTabs().size(), tabCount);
    fixture.closeMessageBoxes();

    // A view state of a hostile database row is parsed safely
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Hostile.pdf"), 2);
    QVERIFY(!fixture.context->getRecent().recordOpened(file).isError());
    QVERIFY(!fixture.context->getRecent().setViewState(QFileInfo(file).canonicalFilePath(), QStringLiteral("{\"zoom\": 1e308, \"rotation\": \"x\", \"panelId\": \"../../\"}")).isError());
    fixture.context->getRecent().setReadingState(QFileInfo(file).canonicalFilePath(), 99999, 2, false);
    pdf::PDFAppDocumentTab* hostile = fixture.open(file);
    QVERIFY(hostile);
    QVERIFY(hostile->getDocument()->isReady());

    // Too many requests are bounded
    std::vector<pdf::PDFAppOpenRequest> requests(500);
    for (pdf::PDFAppOpenRequest& request : requests)
    {
        request.filePath = fixture.path(QStringLiteral("x.pdf"));
    }
    fixture.window->openDocuments(requests);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    QVERIFY(fixture.window->getOpenFailedDialog()->getFailures().size() <= size_t(pdf::PDFAppInstanceProtocol::MAXIMUM_FILES));
    fixture.closeMessageBoxes();
}

void AppDocumentTest::stateScreenGeometry()
{
    // locked-body of 228:8709: the card 440 x 426 centered, the field 358 x 40, the
    // buttons of the same width 36 high; 228:8965 (wrong) is 449 high
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocumentStateScreen* screen = tab->getStateScreen();
    fixture.settle();

    QWidget* card = screen->getPasswordCard();
    QVERIFY(screen->getSubtitleLabel()->text().contains(QStringLiteral(">user-password.pdf</span>.")));
    QCOMPARE(screen->getSubtitleLabel()->height(), 16);
    QCOMPARE(card->width(), 440);
    QCOMPARE(card->height(), 426);
    QCOMPARE(screen->getPasswordField()->width(), 358);
    QCOMPARE(screen->getPasswordField()->height(), 40);
    QCOMPARE(screen->getPicture()->size(), QSize(160, 160));
    QCOMPARE(screen->getOpenButton()->width(), screen->getCloseButton()->width());
    QCOMPARE(screen->getOpenButton()->height(), 36);
    QCOMPARE(screen->getStatusBar()->height(), 28);
    const QRect cardRect(card->mapTo(screen, QPoint(0, 0)), card->size());
    QVERIFY(qAbs(cardRect.center().x() - screen->width() / 2) <= 1);

    tab->getLoader()->setPassword(QStringLiteral("wrong"));
    QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    QCOMPARE(card->height(), 449);

    // The minimal window: the card scrolls, nothing overlaps the status bar
    fixture.window->resize(720, 480);
    fixture.settle();
    QVERIFY(screen->getStatusBar()->isVisible());
    QCOMPARE(screen->getStatusBar()->mapTo(screen, QPoint(0, 0)).y(), screen->height() - 28);
}

void AppDocumentTest::loadingCardGeometry()
{
    // loading-card 1232:164057 of pdf4qt-document-loading 1232:164049: the card of the
    // password screen - 440 wide, paddings 36 / 40 / 32 inside of the border, gap 24 -
    // with the title Semi Bold 20 and the progress bar of the full width (4 px)
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocumentStateScreen* screen = tab->getStateScreen();
    fixture.settle();

    QWidget* card = screen->getLoadingPanel();
    QVERIFY(card);
    QLabel* title = card->findChild<QLabel*>(QStringLiteral("loadingTitle"));
    QProgressBar* progress = card->findChild<QProgressBar*>(QStringLiteral("loadingProgress"));
    QVERIFY(title && progress);
    QCOMPARE(title->text(), QStringLiteral("Opening user-password.pdf…"));
    QCOMPARE(title->font().pixelSize(), 20);
    QCOMPARE(title->font().weight(), QFont::DemiBold);
    QVERIFY(title->wordWrap());

    screen->getPasswordCard()->hide();
    card->show();
    fixture.settle();
    QCOMPARE(card->width(), 440);
    QCOMPARE(card->layout()->spacing(), 24);
    const int border = card->width() - card->contentsRect().width() > 0 ? (card->width() - card->contentsRect().width()) / 2 : 0;
    QCOMPARE(title->geometry().top(), border + 36);
    QCOMPARE(progress->geometry().top(), title->geometry().bottom() + 1 + 24);
    QCOMPARE(card->height() - progress->geometry().bottom() - 1, border + 32);
    QCOMPARE(progress->geometry().left(), border + 40);
    QCOMPARE(progress->width(), card->width() - 2 * border - 80);
    QCOMPARE(progress->height(), 4);
    QCOMPARE(progress->width(), screen->getPasswordField()->width());
}

void AppDocumentTest::themesAndDirection()
{
    // Both themes and right-to-left: no leak color on the password screen
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(tab);
    for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
    {
        QApplication::setLayoutDirection(direction);
        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            fixture.settle();
            const QImage image = AppDocumentTestHelper::render(fixture.window);
            QCOMPARE(AppDocumentTestHelper::countLeakPixels(image), 0);
        }
    }

    // The card is centered in both directions, the texts are mirrored
    pdf::PDFAppDocumentStateScreen* screen = tab->getStateScreen();
    QCOMPARE(screen->layoutDirection(), Qt::RightToLeft);
    QApplication::setLayoutDirection(Qt::LeftToRight);
    QEvent languageChange(QEvent::LanguageChange);
    QApplication::sendEvent(screen, &languageChange);
    QCOMPARE(screen->getTitleLabel()->text(), QStringLiteral("This document is protected"));
}

void AppDocumentTest::homePageSurvivesOpening()
{
    // A document opens in its own tab: the page of the Home tab, from which it was
    // opened (Home, Open, Recent, a drop, a workspace), stays the same instance
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppWorkspaceTab* homeTab = fixture.window->getHomeTab();
    int fileIndex = 0;
    auto nextFile = [&fixture, &fileIndex]()
    {
        return pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Survive%1.pdf").arg(++fileIndex), 2);
    };

    for (const pdf::PDFAppRoute& route : { pdf::PDFAppRoutes::home(), pdf::PDFAppRoutes::open(), pdf::PDFAppRoutes::recent() })
    {
        fixture.window->activateTab(homeTab);
        fixture.window->getNavigator()->navigate(route);
        fixture.settle();
        QPointer<pdf::PDFAppPage> page = homeTab->getPage();
        QVERIFY(page);

        QVERIFY(pdf::PDFAppDocumentActions::openFiles(page, { nextFile() }));
        fixture.settle();
        QVERIFY2(page, qPrintable(route.toString()));
        QCOMPARE(homeTab->getPage(), page.data());
        QVERIFY(fixture.currentDocumentTab());
    }

    // A drop onto the window
    fixture.window->activateTab(homeTab);
    QPointer<pdf::PDFAppPage> page = homeTab->getPage();
    QMimeData data;
    data.setUrls({ QUrl::fromLocalFile(nextFile()) });
    const QPoint position(fixture.window->width() / 2, fixture.window->height() / 2);
    QDragEnterEvent enter(position, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(fixture.window, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(QPointF(position), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(fixture.window, &drop);
    fixture.settle();
    QVERIFY(page);
    QCOMPARE(homeTab->getPage(), page.data());

    // A workspace opened by the action of the page
    qint64 workspaceId = 0;
    QVERIFY(!fixture.context->getWorkspaces().saveWorkspace(QStringLiteral("Survive"), { { nextFile(), 2 }, { nextFile(), 1 } }, false, &workspaceId).isError());
    fixture.window->activateTab(homeTab);
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::recent());
    fixture.settle();
    QPointer<pdf::PDFAppHomeBasePage> homePage = qobject_cast<pdf::PDFAppHomeBasePage*>(homeTab->getPage());
    QVERIFY(homePage);
    pdf::PDFAppHomeItem item;
    item.kind = pdf::PDFAppHomeItemKind::Workspace;
    item.id = workspaceId;
    QVERIFY(homePage->performAction(item, pdf::PDFAppHomeAction::Open));
    fixture.settle();
    QVERIFY(homePage);
    QCOMPARE(homeTab->getPage(), homePage.data());
    QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(fileIndex));
    for (pdf::PDFAppDocumentTab* tab : fixture.window->getDocumentTabs())
    {
        QVERIFY(AppDocumentTestHelper::waitLoaded(tab));
    }
    QCOMPARE(fixture.closeMessageBoxes(), 0);
}

void AppDocumentTest::largeDocument()
{
    // 2000 pages (D11): the opening is fast enough and reports its progress
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::large(fixture.folder(), 2000);
    QVERIFY(!file.isEmpty());
    QElapsedTimer timer;
    timer.start();
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    QVERIFY(tab->getDocument()->isReady());
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(2000));
    qInfo("Opening of 2000 pages: %lld ms", qlonglong(timer.elapsed()));
    QVERIFY(timer.elapsed() < 60000);
}

void AppDocumentTest::registry()
{
    // The registry of the context: ids, canonical paths, signals, destroyed documents
    pdf::PDFAppDocumentRegistry registry;
    QSignalSpy addedSpy(&registry, &pdf::PDFAppDocumentRegistry::documentAdded);
    QSignalSpy removedSpy(&registry, &pdf::PDFAppDocumentRegistry::documentRemoved);
    QSignalSpy changedSpy(&registry, &pdf::PDFAppDocumentRegistry::documentChanged);
    QVERIFY(!registry.findDocument(QString()));
    QVERIFY(!registry.findByCanonicalPath(QString()));
    registry.addDocument(nullptr);
    registry.removeDocument(nullptr);
    QCOMPARE(addedSpy.count(), 0);

    pdf::PDFAppDocument* first = new pdf::PDFAppDocument(nullptr, nullptr);
    pdf::PDFAppDocument* second = new pdf::PDFAppDocument(nullptr, nullptr);
    registry.addDocument(first);
    registry.addDocument(first);
    registry.addDocument(second);

    // The signal comes from the event loop (the tab of the document is being
    // constructed), the registry knows the document at once
    QCOMPARE(addedSpy.count(), 0);
    QCOMPARE(registry.findDocument(first->getId()), first);
    QTRY_COMPARE(addedSpy.count(), 2);
    QCOMPARE(registry.getDocuments().size(), size_t(2));
    QCOMPARE(registry.findDocument(second->getId()), second);
    QVERIFY(!registry.findDocument(QStringLiteral("unknown")));

    first->setLoading(QStringLiteral("C:/Files/Report.pdf"));
    QCOMPARE(registry.findByCanonicalPath(QStringLiteral("C:/Files/Report.pdf")), first);
    QVERIFY(!registry.findByCanonicalPath(QStringLiteral("C:/Files/Other.pdf")));
    first->setLocked(true);
    QCOMPARE(changedSpy.count(), 1);

    // A removed document is not announced any more, a destroyed one leaves the registry
    registry.removeDocument(first);
    QVERIFY(!registry.findDocument(first->getId()));
    QTRY_COMPARE(removedSpy.count(), 1);
    first->setLocked(false);
    QCOMPARE(changedSpy.count(), 1);
    delete first;
    const QString secondId = second->getId();
    delete second;
    QVERIFY(registry.getDocuments().empty());
    QTRY_COMPARE(removedSpy.count(), 2);
    QCOMPARE(removedSpy.back().front().toString(), secondId);

    // A document added and destroyed before the event loop is never announced
    pdf::PDFAppDocument* transient = new pdf::PDFAppDocument(nullptr, nullptr);
    registry.addDocument(transient);
    delete transient;
    QTest::qWait(20);
    QCOMPARE(addedSpy.count(), 2);
    QCOMPARE(removedSpy.count(), 2);

    // A slot deleting the registry stops the queued signals
    pdf::PDFAppDocument fourth(nullptr, nullptr);
    pdf::PDFAppDocument fifth(nullptr, nullptr);
    QPointer<pdf::PDFAppDocumentRegistry> deleted = new pdf::PDFAppDocumentRegistry();
    int deletedAdded = 0;
    connect(deleted.data(), &pdf::PDFAppDocumentRegistry::documentAdded, this, [&deleted, &deletedAdded]()
    {
        ++deletedAdded;
        delete deleted.data();
    });
    deleted->addDocument(&fourth);
    deleted->addDocument(&fifth);
    QTRY_VERIFY(!deleted);
    QTest::qWait(20);
    QCOMPARE(deletedAdded, 1);

    // The registry destroyed before its documents
    pdf::PDFAppDocument third(nullptr, nullptr);
    {
        pdf::PDFAppDocumentRegistry shortLived;
        shortLived.addDocument(&third);
    }
    third.setLocked(true);
    QTest::qWait(20);
}

void AppDocumentTest::loaderReadingFailures()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Locked.pdf"), 1);

    // A file, which cannot be opened (another program holds it exclusively, or no
    // permission to read it)
    {
#ifdef Q_OS_WIN
        const std::wstring path = QDir::toNativeSeparators(file).toStdWString();
        HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(handle != INVALID_HANDLE_VALUE);
#else
        QVERIFY(QFile::setPermissions(file, QFile::Permissions()));
#endif
        pdf::PDFAppDocumentReading::Request request;
        request.filePath = file;
        const pdf::PDFAppDocumentReading::Result result = pdf::PDFAppDocumentReading::read(request);
#ifdef Q_OS_WIN
        ::CloseHandle(handle);
#else
        QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner);
#endif
        // root reads any file (a container): then the file is simply read
        if (result.status != pdf::PDFAppDocumentReading::Status::Loaded)
        {
            QCOMPARE(result.status, pdf::PDFAppDocumentReading::Status::Failed);
            QVERIFY2(result.errorMessage.startsWith(QStringLiteral("The file cannot be read")), qPrintable(result.errorMessage));
        }
    }

    // The loader refuses requests, which do not fit its state
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    pdf::PDFAppDocumentLoader* loader = tab->getLoader();
    QVERIFY(tab->getDocument()->isReady());
    QVERIFY(!loader->setPassword(QStringLiteral("x")));
    QVERIFY(loader->reload());
    QVERIFY(loader->isRunning());
    QVERIFY(!loader->reload());
    loader->start(file);
    QVERIFY(loader->isRunning());
    QTRY_VERIFY_WITH_TIMEOUT(!loader->isRunning(), 30000);
    QVERIFY(tab->getDocument()->isReady());

    // A document, which is not shown, is not read again
    pdf::PDFAppDocument document(fixture.context.get(), nullptr);
    pdf::PDFAppDocumentLoader standalone(&document);
    QVERIFY(!standalone.reload());
    QVERIFY(!standalone.setPassword(QStringLiteral("x")));
}

void AppDocumentTest::loaderReload()
{
    // A reload (automatic refresh) replaces the document, keeps the view, clears the undo
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Reload.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(AppDocumentTestHelper::change(document, QStringLiteral("Changed")));
    int changes = 0;
    bool isPreserveView = false;
    QObject receiver;
    QObject::connect(document, &pdf::PDFAppDocument::documentChanged, &receiver, [&changes, &isPreserveView](const pdf::PDFModifiedDocument& modified)
    {
        ++changes;
        isPreserveView = modified.hasPreserveView();
    });

    QVERIFY(QFile::remove(file));
    QVERIFY(!pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Reload.pdf"), 4).isEmpty());
    QVERIFY(tab->getLoader()->reload());
    QVERIFY(!tab->getLoader()->reload());
    QTRY_VERIFY(!tab->getLoader()->isRunning());
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(4));
    QVERIFY(!document->isModified());
    QVERIFY(!document->getUndoStack()->canUndo());
    QVERIFY(document->isReady());
    QVERIFY(changes >= 1);
    QVERIFY(isPreserveView);

    // A damaged file keeps the shown document
    QFile damaged(file);
    QVERIFY(damaged.open(QIODevice::WriteOnly));
    damaged.write("%PDF-1.7 damaged");
    damaged.close();
    QVERIFY(tab->getLoader()->reload());
    QTRY_VERIFY(!tab->getLoader()->isRunning());
    QVERIFY(document->isReady());
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(4));

    // A password protected file is read again with the accepted password
    pdf::PDFAppDocumentTab* protectedTab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(protectedTab);
    QVERIFY(protectedTab->getLoader()->setPassword(pdftest::AppDocumentSamples::getUserPassword()));
    QVERIFY(AppDocumentTestHelper::waitLoaded(protectedTab));
    QVERIFY(protectedTab->getDocument()->isReady());
    QVERIFY(protectedTab->getLoader()->reload());
    QTRY_VERIFY(!protectedTab->getLoader()->isRunning());
    QVERIFY(protectedTab->getDocument()->isReady());

    // A cancel drops a running reading
    QVERIFY(protectedTab->getLoader()->reload());
    protectedTab->getLoader()->cancel();
    QVERIFY(!protectedTab->getLoader()->isRunning());
    QTest::qWait(100);
    QVERIFY(protectedTab->getDocument()->isReady());

    // A document without a file cannot be reloaded
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(document);
    QVERIFY(copy);
    QVERIFY(!copy->getLoader()->reload());
    QVERIFY(!copy->getLoader()->setPassword(QStringLiteral("x")));
}

void AppDocumentTest::screenshots()
{
    // PDF4QT_APP_SCREENSHOTS=<folder>: the password screens (228:8709, 228:8965),
    // the lock popover (266:12010), the dialogs close-unsaved (955:144943),
    // quit-unsaved (955:145378), close-running (955:145813), open-failed (1028:24297)
    // in both themes at 1x and 2x, also 720 x 480 and right-to-left
    const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* passwordTab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(passwordTab);

    auto shoot = [&fixture, &folder](const QString& name)
    {
        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            pdftest::AppDocumentFixture::settle();
            for (const qreal ratio : { 1.0, 2.0 })
            {
                QImage image = AppDocumentTestHelper::render(fixture.window, ratio);
                QPainter painter(&image);
                for (QWidget* widget : QApplication::topLevelWidgets())
                {
                    if (widget != fixture.window && widget->isVisible() && (qobject_cast<QMenu*>(widget) || qobject_cast<QDialog*>(widget)))
                    {
                        const QPoint position = fixture.window->mapFromGlobal(widget->mapToGlobal(QPoint(0, 0)));
                        widget->render(&painter, position, QRegion(), QWidget::DrawChildren);
                    }
                }
                painter.end();
                if (!folder.isEmpty())
                {
                    QDir().mkpath(folder);
                    const QString file = QStringLiteral("%1-%2-%3x.png").arg(name, scheme == pdf::PDFThemeColors::Scheme::Light ? QStringLiteral("light") : QStringLiteral("dark")).arg(int(ratio));
                    QVERIFY(image.save(QDir(folder).filePath(file)));
                }
                QCOMPARE(AppDocumentTestHelper::countLeakPixels(image), 0);
            }
        }
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    };

    // The offscreen screen is smaller than the window: the card is centered over the body as on a real screen
    auto center = [&fixture](pdf::PDFMessageBox* box)
    {
        QWidget* host = fixture.window->getDialogHost();
        const QRect card = box->rect().marginsRemoved(box->getShadowMargins());
        QRect target(QPoint(0, 0), card.size());
        target.moveCenter(QRect(host->mapToGlobal(QPoint(0, 0)), host->size()).center());
        box->move(target.topLeft() - card.topLeft());
    };

    fixture.window->resize(1440, 960);
    shoot(QStringLiteral("document-password"));
    passwordTab->getStateScreen()->getPasswordField()->setText(QStringLiteral("Report-2025!"));
    shoot(QStringLiteral("document-password-entered"));
    passwordTab->getLoader()->setPassword(QStringLiteral("wrong"));
    QVERIFY(AppDocumentTestHelper::waitLoaded(passwordTab));
    shoot(QStringLiteral("document-password-wrong"));
    fixture.window->resize(720, 480);
    shoot(QStringLiteral("document-password-minimal"));
    QApplication::setLayoutDirection(Qt::RightToLeft);
    fixture.window->resize(1440, 960);
    shoot(QStringLiteral("document-password-rtl"));
    QApplication::setLayoutDirection(Qt::LeftToRight);

    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Project_Report.pdf"), 3));
    QVERIFY(tab);
    tab->getDocument()->setLocked(true);
    fixture.settle();
    pdf::PDFDocumentTabBar* tabBar = fixture.window->getTabBar();
    QTest::mouseClick(tabBar, Qt::LeftButton, Qt::NoModifier, tabBar->getTabLockRect(AppDocumentTestHelper::tabIndex(fixture.window, tab)).center());
    QTRY_VERIFY(tab->getLockPopover());
    shoot(QStringLiteral("document-locked"));
    tab->getLockPopover()->close();
    fixture.settle();
    tab->getDocument()->setLocked(false);

    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Changed")));
    QPointer<pdf::PDFAppCloseUnsavedDialog> unsaved = new pdf::PDFAppCloseUnsavedDialog(tab->getDocument(), tab);
    unsaved->open();
    fixture.settle();
    center(unsaved);
    shoot(QStringLiteral("document-close-unsaved"));
    AppDocumentTestHelper::deleteNow(unsaved.data());

    QPointer<pdf::PDFAppDocumentOperation> operation = tab->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);
    operation->setProgress(26);
    QPointer<pdf::PDFAppCloseRunningDialog> running = new pdf::PDFAppCloseRunningDialog(tab->getDocument(), tab);
    running->open();
    fixture.settle();
    center(running);
    shoot(QStringLiteral("document-close-running"));
    AppDocumentTestHelper::deleteNow(running.data());
    operation->finish();

    pdf::PDFAppDocumentTab* invoice = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Invoice.pdf"), 2));
    QVERIFY(AppDocumentTestHelper::change(invoice->getDocument(), QStringLiteral("Changed")));
    QPointer<pdf::PDFAppQuitUnsavedDialog> quit = new pdf::PDFAppQuitUnsavedDialog({ tab->getDocument(), invoice->getDocument() }, fixture.window);
    quit->open();
    fixture.settle();
    center(quit);
    shoot(QStringLiteral("quit-unsaved"));
    AppDocumentTestHelper::deleteNow(quit.data());

    pdf::PDFAppOpenFailure missing;
    missing.name = QStringLiteral("C:/Users/Jakub/Documents/Reprot.pdf");
    missing.reason = QStringLiteral("File not found");
    pdf::PDFAppOpenFailure text;
    text.name = QStringLiteral("C:/Users/Jakub/Documents/notes.txt");
    text.reason = QStringLiteral("Not a PDF document");
    pdf::PDFAppOpenFailure option;
    option.isOption = true;
    option.name = QStringLiteral("--pgae 5");
    option.reason = QString::fromUtf8("Unknown option \u2013 did you mean --page?");
    QPointer<pdf::PDFAppOpenFailedDialog> failed = new pdf::PDFAppOpenFailedDialog({ missing, text, option }, QStringLiteral("Project_Report.pdf"), fixture.window);
    failed->open();
    fixture.settle();
    center(failed);
    shoot(QStringLiteral("document-open-failed"));
    AppDocumentTestHelper::deleteNow(failed.data());
}

/// Occupies every thread of the global thread pool, so a task started meanwhile
/// (the writer of a save) waits in its queue until release()
class AppDocumentPoolBlocker
{
public:
    AppDocumentPoolBlocker()
    {
        QThreadPool* pool = QThreadPool::globalInstance();
        m_count = pool->maxThreadCount();
        for (int i = 0; i < m_count; ++i)
        {
            pool->start([this]() { m_started.release(); m_release.acquire(); });
        }
        m_started.acquire(m_count);
    }

    ~AppDocumentPoolBlocker()
    {
        release();
    }

    void release()
    {
        if (m_count > 0)
        {
            m_release.release(m_count);
            m_count = 0;
        }
    }

private:
    int m_count = 0;
    QSemaphore m_started;
    QSemaphore m_release;
};

void AppDocumentTest::quitSaveAllTabDeleted()
{
    // A0: Save All of quit-unsaved waits for each save by its request of package E - a tab deleted while its save is
    // pending is not saved: the quit ends as after a failed save (the window stays, nothing waits for ever)
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Deleted.pdf"), 1));
    pdf::PDFAppDocumentTab* second = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Kept.pdf"), 1));
    QVERIFY(first && second);
    QVERIFY(AppDocumentTestHelper::change(first->getDocument(), QStringLiteral("First")));
    QVERIFY(AppDocumentTestHelper::change(second->getDocument(), QStringLiteral("Second")));
    QPointer<pdf::PDFAppDocumentTab> firstGuard(first);

    pdftest::NestedEventLoopGuard loopGuard;
    {
        // The save of the first document waits for the pool of threads
        AppDocumentPoolBlocker blocker;
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
        QVERIFY(pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
        QVERIFY(first->getDocument()->isModified());

        // The tab goes before its save has reported
        blocker.release();
        AppDocumentTestHelper::deleteNow(first);
    }
    fixture.settle();
    QTest::qWait(100);
    fixture.settle();
    QVERIFY(!firstGuard);
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
    QVERIFY(second->getDocument()->isModified());

    // Nothing is stuck: the quit asks again
    QVERIFY(!fixture.window->close());
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
    QVERIFY(fixture.window->isVisible());
    fixture.closeMessageBoxes();
}

void AppDocumentTest::closeSaveLetsOthersGo()
{
    // M3 of the review of A0: the save of Save of close-unsaved is no step of the flow of the tab - while it runs, a
    // navigation, the lock, the quit of the window and the end of the session go on as before A0; a second close of
    // the tab is refused, the tab closes after the save
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Saving.pdf"), 3));
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Saved on close")));

    pdftest::NestedEventLoopGuard loopGuard;
    {
        AppDocumentPoolBlocker blocker;
        QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
        QVERIFY(guard);
        QVERIFY(tab->isClosingAfterSave());
        QVERIFY(!tab->isLeaving());
        QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Refused);

        // A navigation in the tab
        fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(tab->getDocumentId(), 2), pdf::PDFAppNavigationMode::Push, tab);
        QTRY_COMPARE(tab->getView()->getCurrentPageIndex(), pdf::PDFInteger(1));

        // The quit of the window asks about the unsaved changes
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
        QVERIFY(fixture.window->isVisible());

        // The end of the session asks too
        AppDocumentSessionManager manager;
        QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), pdf::PDFAppSessionEnd::Outcome::Canceled);
        fixture.settle();
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));

        // The lock
        QVERIFY(tab->executeCommand(pdf::PDFAppCommands::lockDocument()));
        QVERIFY(tab->getDocument()->isLocked());
        QVERIFY(guard);
    }

    // The save ends: the tab closes
    QTRY_VERIFY_WITH_TIMEOUT(!guard, 20000);
}

void AppDocumentTest::failedTabClosesAfterFlow()
{
    // M2 of the review of A0: the document of a tab fails, while a question of the flow of the tab is open - the
    // window does not close the tab under the question; the tab closes after its answer
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Failing.pdf"), 1));
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    QVERIFY(AppDocumentTestHelper::change(tab->getDocument(), QStringLiteral("Changed")));

    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    tab->getDocument()->setFailed(QStringLiteral("Failing.pdf"), QStringLiteral("Damaged"));
    fixture.settle();
    QVERIFY(guard);
    QVERIFY(tab->isLeaving());
    QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Cancel));
    fixture.settle();
    QVERIFY(!guard);
    fixture.closeMessageBoxes();
}

void AppDocumentTest::failedTabClosesAfterLaterFlow()
{
    // RA-L2 of the review of step A: the window closes the tab of a failed document from the event loop; a flow of
    // the tab, which starts after the failure and before that close (a later receiver of the same failure, an
    // assistant), postpones the close to the end of that flow - the tab closes then, it never stays with its error
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Failing later.pdf"), 1));
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    const QString id = tab->getDocumentId();

    tab->getDocument()->setFailed(QStringLiteral("Failing later.pdf"), QStringLiteral("Damaged"));
    QVERIFY(guard);
    QVERIFY(!tab->isLeaving());
    pdf::PDFAppLeaveFlow* flow = tab->getLeaveFlow();
    QVERIFY(flow->start(pdf::PDFAppLeaveFlow::Goal::Navigate));
    fixture.settle();
    QVERIFY(guard);
    QCOMPARE(fixture.window->findDocumentTab(id), tab);

    // The end of the flow closes the tab (from the event loop)
    flow->finish(false);
    fixture.settle();
    QVERIFY(!guard);
    QVERIFY(!fixture.window->findDocumentTab(id));
    fixture.closeMessageBoxes();
}

void AppDocumentTest::closeTabFromItsOwnSignal()
{
    // Step A (lesson 1 of PA0): a tab is closed by PDFDeferredDeletion::retire, which cuts the
    // outgoing signals of its whole subtree at once.
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Failing.pdf"), 1));
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    QPointer<pdf::PDFAppDocument> document = tab->getDocument();
    const QString id = document->getId();

    // (1) The document of the tab fails: the window closes the tab from the event loop, not inside the emission of
    // stateChanged - every receiver of the emission (the view, the tools, the waiters of the assistant, here one
    // connected after the window's tab) sees the failure; the tab is closed only after the emission
    QObject context;
    int failedCount = 0;
    QObject::connect(document.data(), &pdf::PDFAppDocument::stateChanged, &context, [&failedCount, document]()
    {
        if (document && document->getState() == pdf::PDFAppDocumentState::Failed)
        {
            ++failedCount;
        }
    });
    document->setFailed(QStringLiteral("Failing.pdf"), QStringLiteral("Damaged"));
    QCOMPARE(failedCount, 1);
    QVERIFY(guard);
    QVERIFY(!pdf::PDFDeferredDeletion::isRetired(tab));
    QCOMPARE(fixture.window->findDocumentTab(id), tab);
    fixture.settle();
    QVERIFY(!guard);
    QVERIFY(!fixture.window->findDocumentTab(id));
    QVERIFY(!fixture.context->getDocumentRegistry()->findDocument(id));
    fixture.closeMessageBoxes();

    // (2) Close tab of its password screen (a signal of the tab's own subtree): the tab is retired at once - out of
    // the tab bar, the lists of the window and the registry, hidden, inert - and deleted after the slot has returned
    tab = fixture.open(pdftest::AppDocumentSamples::userPassword(fixture.folder()));
    QVERIFY(tab);
    guard = tab;
    const QString passwordId = tab->getDocumentId();
    QPointer<QPushButton> closeButton = tab->getStateScreen()->getCloseButton();
    const int tabCount = fixture.window->getTabBar()->count();
    closeButton->click();
    QVERIFY(guard);
    QVERIFY(closeButton);
    QVERIFY(pdf::PDFDeferredDeletion::isRetired(tab));
    QVERIFY(!tab->isVisible());
    QCOMPARE(fixture.window->getTabBar()->count(), tabCount - 1);
    QVERIFY(!fixture.window->getTabs().contains(tab));
    QVERIFY(fixture.window->getCurrentTab() != tab);
    QVERIFY(!fixture.window->findDocumentTab(passwordId));
    QVERIFY(!fixture.context->getDocumentRegistry()->findDocument(passwordId));
    fixture.settle();
    QVERIFY(!guard);
    QVERIFY(!closeButton);
}

void AppDocumentTest::retiredTabNotCurrentNorListed()
{
    // Step A: a tab retired by somebody else than the close of the window (a harness, a package, which closes a tab
    // by PDFDeferredDeletion::retire) leaves the window at once - never current again, nowhere listed, its document
    // nowhere found - although it lives until the event loop deletes it; the window and the navigator refuse it
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("First.pdf"), 1));
    pdf::PDFAppDocumentTab* second = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second.pdf"), 1));
    QVERIFY(first && second);
    QCOMPARE(fixture.window->getCurrentTab(), second);
    const QString secondId = second->getDocumentId();
    const int tabCount = fixture.window->getTabBar()->count();
    const int secondHistory = second->getHistory().getCurrentIndex();
    QStackedWidget* stack = fixture.window->findChild<QStackedWidget*>(QStringLiteral("tabContent"));
    QVERIFY(stack);
    QPointer<pdf::PDFAppDocumentTab> guard(second);

    pdf::PDFDeferredDeletion::retire(second);
    QVERIFY(guard);
    QVERIFY(fixture.window->getCurrentTab());
    QVERIFY(fixture.window->getCurrentTab() != second);
    QCOMPARE(stack->currentWidget(), fixture.window->getCurrentTab());
    QCOMPARE(fixture.window->getTabBar()->count(), tabCount - 1);
    QVERIFY(!fixture.window->getTabs().contains(second));
    QVERIFY(!fixture.window->getDocumentTabs().contains(second));
    QVERIFY(!fixture.window->findDocumentTab(secondId));
    QVERIFY(!fixture.context->getDocumentRegistry()->findDocument(secondId));
    QCOMPARE(fixture.context->getDocumentRegistry()->getDocuments().size(), size_t(1));

    // The window does not close it again nor make it current; a navigation from it is ignored (the current tab and
    // its history stay)
    pdf::PDFAppTab* current = fixture.window->getCurrentTab();
    const int currentHistory = current->getHistory().getCurrentIndex();
    QCOMPARE(fixture.window->requestCloseTab(second), pdf::PDFAppLeaveResult::Refused);
    fixture.window->activateTab(second);
    QCOMPARE(fixture.window->getCurrentTab(), current);
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::home(), pdf::PDFAppNavigationMode::Push, second);
    QCOMPARE(fixture.window->getCurrentTab(), current);
    QCOMPARE(current->getHistory().getCurrentIndex(), currentHistory);
    QCOMPARE(second->getHistory().getCurrentIndex(), secondHistory);

    fixture.settle();
    QVERIFY(!guard);
    QCOMPARE(fixture.window->getTabBar()->count(), tabCount - 1);
    QCOMPARE(fixture.window->getCurrentTab(), current);
    QCOMPARE(fixture.window->findDocumentTab(first->getDocumentId()), first);
}

void AppDocumentTest::mcpClosesTabDuringCloseQuestion()
{
    // RR-L7 of the review of the plan: the assistant closes tabs while the question of the close of an unsaved
    // document is open. Its close of that tab and of another one is refused (the user decides; no second flow); the
    // answer Don't Save retires the tab at once - the assistant does not find its document any more, before the event
    // loop deletes the tab - and the assistant closes the other tab afterwards
    pdftest::AppDocumentFixture fixture;
    QVERIFY(AppDocumentTestHelper::allowAssistant(fixture));
    pdf::PDFAppDocumentTab* changed = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Changed.pdf"), 1));
    pdf::PDFAppDocumentTab* clean = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Clean.pdf"), 1));
    QVERIFY(changed && clean);
    QVERIFY(AppDocumentTestHelper::change(changed->getDocument(), QStringLiteral("Changed")));
    const QString changedId = changed->getDocumentId();
    const QString cleanId = clean->getDocumentId();
    QPointer<pdf::PDFAppDocumentTab> changedGuard(changed);
    QPointer<pdf::PDFAppDocumentTab> cleanGuard(clean);
    QCOMPARE(AppDocumentTestHelper::getStateDocumentIds(fixture).size(), 2);

    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(changed), pdf::PDFAppLeaveResult::Pending);
    pdf::PDFAppCloseUnsavedDialog* dialog = AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>();
    QVERIFY(dialog);

    auto close = [&fixture](const QString& documentId)
    {
        return AppDocumentTestHelper::callTool(fixture, QStringLiteral("view"), QJsonObject({ { QStringLiteral("action"), QStringLiteral("close") }, { QStringLiteral("documentId"), documentId } }));
    };
    for (const QString& documentId : { changedId, cleanId })
    {
        const std::optional<pdf::PDFMcpCallResult> result = close(documentId);
        QVERIFY(result);
        QVERIFY2(result->isError, qPrintable(result->getFirstText()));
        QVERIFY(changedGuard && cleanGuard);
        QVERIFY(!pdf::PDFDeferredDeletion::isRetired(changed));
        QVERIFY(!pdf::PDFDeferredDeletion::isRetired(clean));
        QCOMPARE(AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>(), dialog);
    }

    // Don't Save: the tab is retired in the answer; the assistant lists only the other document (the retired tab is
    // still alive - the calls above and below process the events, a deletion of the test body waits for settle)
    dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Discard)->click();
    QVERIFY(changedGuard);
    QVERIFY(pdf::PDFDeferredDeletion::isRetired(changed));
    QCOMPARE(AppDocumentTestHelper::getStateDocumentIds(fixture), QStringList({ cleanId }));
    QVERIFY(changedGuard);
    const std::optional<pdf::PDFMcpCallResult> closedAgain = close(changedId);
    QVERIFY(closedAgain && closedAgain->isError);

    // The flow has ended: the assistant closes the other tab (retired at once, deleted later)
    const std::optional<pdf::PDFMcpCallResult> result = close(cleanId);
    QVERIFY(result);
    QVERIFY2(!result->isError, qPrintable(result->getFirstText()));
    QVERIFY(AppDocumentTestHelper::getStateDocumentIds(fixture).isEmpty());
    fixture.settle();
    QVERIFY(!changedGuard);
    QVERIFY(!cleanGuard);
}

void AppDocumentTest::tabCloseDuringQuitSaveAll()
{
    // A0: the user closes a tab while Save All of the quit runs - refused (the question of
    // the tab would stay open over the closed window); the quit goes on and closes the window after the saves
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("First.pdf"), 1));
    pdf::PDFAppDocumentTab* second = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second.pdf"), 1));
    QVERIFY(first && second);
    QVERIFY(AppDocumentTestHelper::change(first->getDocument(), QStringLiteral("First")));
    QVERIFY(AppDocumentTestHelper::change(second->getDocument(), QStringLiteral("Second")));

    pdftest::NestedEventLoopGuard loopGuard;
    {
        AppDocumentPoolBlocker blocker;
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
        QVERIFY(pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));

        fixture.window->activateTab(second);
        fixture.window->getCommandAction(pdf::PDFAppCommands::closeTab())->trigger();
        fixture.settle();
        QVERIFY(!second->isLeaving());
        QVERIFY(!AppDocumentTestHelper::findOpen<pdf::PDFAppCloseUnsavedDialog>());
        QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(2));
    }
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.window->isVisible(), 20000);
    QVERIFY(!first->getDocument()->isModified());
    QVERIFY(!second->getDocument()->isModified());
}

void AppDocumentTest::oldDocumentKeptDuringChange()
{
    // The old document and its optional content activity live until the listeners
    // of documentChanged have the new ones (the compilers of the view read them in
    // their threads): a reload, which clears the undo stack, and a change without undo
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Kept.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();

    QWeakPointer<pdf::PDFDocument> oldDocument;
    QPointer<pdf::PDFOptionalContentActivity> oldActivity;
    int checks = 0;
    bool isAlive = true;
    QObject receiver;
    QObject::connect(document, &pdf::PDFAppDocument::documentChanged, &receiver, [&](const pdf::PDFModifiedDocument& modified)
    {
        ++checks;
        isAlive = isAlive && !oldDocument.isNull() && !oldActivity.isNull() && modified.getDocument() != oldDocument.toStrongRef().data();
    });

    // A reload (Reset): the document has no other reference, the activity is new
    oldDocument = document->getDocument().toWeakRef();
    oldActivity = document->getOptionalContentActivity();
    pdf::PDFDocumentBuilder builder(document->getDocument().data());
    document->reload(pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build())), document->getOriginalData(), false);
    QCOMPARE(checks, 1);
    QVERIFY(isAlive);
    QVERIFY(document->getOptionalContentActivity() != oldActivity.data());
    QTRY_VERIFY(oldDocument.isNull());
    QTRY_VERIFY(oldActivity.isNull());

    // A change without undo (limit 0) does not keep the old document either
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::editingUndoLimit(), 0).isError());
    oldDocument = document->getDocument().toWeakRef();
    oldActivity = document->getOptionalContentActivity();
    pdf::PDFDocumentBuilder changeBuilder(document->getDocument().data());
    changeBuilder.setDocumentTitle(QStringLiteral("Without undo"));
    QVERIFY(document->commit(pdf::PDFModifiedDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(changeBuilder.build())), nullptr, pdf::PDFModifiedDocument::Reset),
                             QStringLiteral("Change"), document->getVersion(), pdf::PDFAppChangeSource::User));
    QCOMPARE(checks, 2);
    QVERIFY(isAlive);
    QVERIFY(!document->getUndoStack()->canUndo());
    QTRY_VERIFY(oldDocument.isNull());
    QTRY_VERIFY(oldActivity.isNull());
}

void AppDocumentTest::progressKeepsCommandStates()
{
    // The progress of an operation updates the tab (its progress), not the commands
    // of the window (each step would update all the actions)
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Progress.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QPointer<pdf::PDFAppDocumentOperation> operation = document->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Print"), false);

    QSignalSpy commandSpy(tab, &pdf::PDFAppDocumentTab::commandStatesChanged);
    QSignalSpy titleSpy(tab, &pdf::PDFAppDocumentTab::pageTitleChanged);
    QSignalSpy operationsSpy(document, &pdf::PDFAppDocument::operationsChanged);
    QSignalSpy progressSpy(document, &pdf::PDFAppDocument::operationProgressChanged);
    for (int progress = 1; progress <= 50; ++progress)
    {
        operation->setProgress(progress);
    }
    QCOMPARE(progressSpy.count(), 50);
    QCOMPARE(titleSpy.count(), 50);
    QCOMPARE(commandSpy.count(), 0);
    QCOMPARE(operationsSpy.count(), 0);
    QTRY_COMPARE(fixture.window->getTabBar()->getTabProgress(AppDocumentTestHelper::tabIndex(fixture.window, tab)), 0.5);

    // The end of the operation changes the commands
    operation->finish();
    QVERIFY(commandSpy.count() >= 1);
    QCOMPARE(operationsSpy.count(), 1);

    // The table of the commands answers by its sets as by its lists
    for (pdf::PDFAppDocumentPackage package : { pdf::PDFAppDocumentPackage::Model, pdf::PDFAppDocumentPackage::View, pdf::PDFAppDocumentPackage::Panels,
                                                pdf::PDFAppDocumentPackage::Search, pdf::PDFAppDocumentPackage::File, pdf::PDFAppDocumentPackage::Properties })
    {
        for (const QString& command : pdf::PDFAppDocumentCommandTable::getAllCommands())
        {
            QCOMPARE(pdf::PDFAppDocumentCommandTable::isCommandOf(package, command), pdf::PDFAppDocumentCommandTable::getCommands(package).contains(command));
        }
        QVERIFY(!pdf::PDFAppDocumentCommandTable::isCommandOf(package, QStringLiteral("unknown.command")));
    }
    QVERIFY(!pdf::PDFAppDocumentCommandTable::isCommandOf(pdf::PDFAppDocumentPackage(100), pdf::PDFAppCommands::undo()));
}

void AppDocumentTest::saveAgainAfterRunningSave()
{
    // Save of close-unsaved, while a save started before is still writing an older
    // version: the tab saves the current version and closes only then
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("SaveRunning.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = fixture.open(file);
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> guard(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(AppDocumentTestHelper::change(document, QStringLiteral("First title")));

    {
        AppDocumentPoolBlocker blocker;
        QVERIFY(tab->executeCommand(pdf::PDFAppCommands::save()));
        QVERIFY(!tab->isCommandEnabled(pdf::PDFAppCommands::save()));
        QVERIFY(AppDocumentTestHelper::change(document, QStringLiteral("Second title")));

        QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseRunningDialog>(pdf::PDFAppDocumentChoice::Stop));
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppCloseUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
        QVERIFY(guard);
        QVERIFY(tab->isClosingAfterSave());
    }
    QTRY_VERIFY_WITH_TIMEOUT(!guard, 20000);

    pdf::PDFAppDocumentTab* reopened = fixture.open(file);
    QVERIFY(reopened);
    QCOMPARE(reopened->getDocument()->getDocument()->getInfo()->title, QStringLiteral("Second title"));

    // Save All of quit-unsaved, while a save of the document runs: the window
    // saves the current version and closes
    QVERIFY(AppDocumentTestHelper::change(reopened->getDocument(), QStringLiteral("Third title")));
    {
        AppDocumentPoolBlocker blocker;
        QVERIFY(reopened->executeCommand(pdf::PDFAppCommands::save()));
        QVERIFY(AppDocumentTestHelper::change(reopened->getDocument(), QStringLiteral("Fourth title")));
        QVERIFY(!fixture.window->close());
        QVERIFY(AppDocumentTestHelper::answer<pdf::PDFAppQuitUnsavedDialog>(pdf::PDFAppDocumentChoice::Save));
        QVERIFY(fixture.window->isVisible());
    }
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.window->isVisible(), 20000);
    QVERIFY(!reopened->getDocument()->isModified());
    QCOMPARE(fixture.closeMessageBoxes(), 0);

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const pdf::PDFDocument saved = reader.readFromFile(file);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QCOMPARE(saved.getInfo()->title, QStringLiteral("Fourth title"));
}

void AppDocumentTest::openFailedTitleOfRequest()
{
    // The dialog open-failed names a document of the same request, never one
    // opened by an earlier request
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Earlier.pdf"), 1);
    QVERIFY(fixture.open(file));
    fixture.settle();
    QTest::qWait(pdf::PDFAppMainWindow::OPEN_FAILURE_DELAY * 2);
    QVERIFY(!fixture.window->getOpenFailedDialog());

    const QString missing = QDir(fixture.folder()).filePath(QStringLiteral("Missing.pdf"));
    fixture.window->openDocuments(QStringList({ missing }), 0);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    QStringList texts = AppDocumentTestHelper::texts(fixture.window->getOpenFailedDialog());
    QVERIFY(texts.contains(QStringLiteral("These items were skipped:")));
    QVERIFY(!texts.contains(QStringLiteral("Earlier.pdf is open; these items were skipped:")));
    fixture.window->getOpenFailedDialog()->close();
    fixture.settle();

    // An open document of the same request is named (its tab is activated)
    fixture.window->openDocuments(QStringList({ file, missing }), 0);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    texts = AppDocumentTestHelper::texts(fixture.window->getOpenFailedDialog());
    QVERIFY(texts.contains(QStringLiteral("Earlier.pdf is open; these items were skipped:")));
    fixture.window->getOpenFailedDialog()->close();
    fixture.settle();

    // Errors of the command line of another process only
    pdf::PDFAppInstanceRequest request;
    request.errors << QStringLiteral("--unknown");
    fixture.window->handleOpenRequest(request);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    texts = AppDocumentTestHelper::texts(fixture.window->getOpenFailedDialog());
    QVERIFY(!texts.contains(QStringLiteral("Earlier.pdf is open; these items were skipped:")));
    fixture.closeMessageBoxes();
}

void AppDocumentTest::registryPathComparison()
{
    // The paths are compared as the paths of Recent (PDFRepositoryHelper::isSamePath)
    pdf::PDFAppDocumentRegistry registry;
    pdf::PDFAppDocument* document = new pdf::PDFAppDocument(nullptr, nullptr);
    registry.addDocument(document);
    document->setLoading(QStringLiteral("C:/Files/Folder/Report.pdf"));
    QCOMPARE(registry.findByCanonicalPath(QStringLiteral("C:/Files/Folder/Report.pdf")), document);
    QCOMPARE(registry.findByCanonicalPath(QStringLiteral("C:/Files/Folder/../Folder/Report.pdf")), document);
    QVERIFY(!registry.findByCanonicalPath(QStringLiteral("C:/Files/Folder/Other.pdf")));
#if defined(Q_OS_WIN)
    QCOMPARE(registry.findByCanonicalPath(QStringLiteral("C:\\Files\\Folder\\Report.pdf")), document);
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    QCOMPARE(registry.findByCanonicalPath(QStringLiteral("c:/files/folder/REPORT.PDF")), document);
#else
    QVERIFY(!registry.findByCanonicalPath(QStringLiteral("c:/files/folder/REPORT.PDF")));
#endif
    delete document;
    QVERIFY(!registry.findByCanonicalPath(QStringLiteral("C:/Files/Folder/Report.pdf")));
}

void AppDocumentTest::undoMemorySharedContent()
{
    // A stream with a changed dictionary shares its content with the old one: the
    // undo step is charged the dictionary, not the content
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    const QByteArray content(1024 * 1024, 'x');
    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(content.size()));
    const pdf::PDFObjectReference reference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(dictionary), QByteArray(content))));
    const pdf::PDFDocument first = builder.build();

    pdf::PDFDocumentBuilder changeBuilder(&first);
    pdf::PDFDictionaryBuilder changedDictionary;
    changedDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(content.size()));
    changedDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Changed"), pdf::PDFObject::createBool(true));
    changeBuilder.setObject(reference, pdf::PDFObject::createStream(pdf::PDFStream(std::move(changedDictionary), QByteArray(content))));
    const pdf::PDFDocument second = changeBuilder.build();

    QCOMPARE(pdf::PDFAppUndoStack::estimateMemory(&first, &first), qint64(0));
    const qint64 sharedMemory = pdf::PDFAppUndoStack::estimateMemory(&first, &second);
    QVERIFY2(sharedMemory > 0 && sharedMemory < 64 * 1024, qPrintable(QString::number(sharedMemory)));

    // A new content is counted
    pdf::PDFDocumentBuilder contentBuilder(&first);
    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(content.size()));
    contentBuilder.setObject(reference, pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), QByteArray(content.size(), 'y'))));
    const pdf::PDFDocument third = contentBuilder.build();
    QVERIFY(pdf::PDFAppUndoStack::estimateMemory(&first, &third) >= content.size());
    QVERIFY(pdf::PDFAppUndoStack::estimateMemory(&first, nullptr) >= content.size());
}

void AppDocumentTest::undoMergeKey()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Merge.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppUndoStack* stack = document->getUndoStack();
    const pdf::PDFDocumentPointer original = document->getDocument();

    auto commitTitle = [document](const QString& title, const QString& key, pdf::PDFModifiedDocument::ModificationFlags flags)
    {
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        builder.setDocumentTitle(title);
        pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
        return document->commit(pdf::PDFModifiedDocument(changed, nullptr, flags), title, document->getVersion(), pdf::PDFAppChangeSource::User, key);
    };
    auto title = [document]() { return document->getDocument()->getInfo()->title; };

    // Three changes of one session are one undo step, each one a new version
    const quint64 version = document->getVersion();
    QVERIFY(commitTitle(QStringLiteral("A"), QStringLiteral("color:1"), pdf::PDFModifiedDocument::Annotation));
    QVERIFY(stack->isMergeOpen());
    QVERIFY(commitTitle(QStringLiteral("B"), QStringLiteral("color:1"), pdf::PDFModifiedDocument::Annotation));
    QVERIFY(commitTitle(QStringLiteral("C"), QStringLiteral("color:1"), pdf::PDFModifiedDocument::FormField));
    QCOMPARE(document->getVersion(), version + 3);
    QCOMPARE(stack->getUndoCount(), size_t(1));
    QCOMPARE(stack->getUndoDescription(), QStringLiteral("A"));
    QCOMPARE(title(), QStringLiteral("C"));
    QVERIFY(stack->getMemoryUsage() > 0);

    // Another key is a new step; an empty key is never merged
    QVERIFY(commitTitle(QStringLiteral("D"), QStringLiteral("width:1"), pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(stack->getUndoCount(), size_t(2));
    QVERIFY(commitTitle(QStringLiteral("E"), QString(), pdf::PDFModifiedDocument::Annotation));
    QVERIFY(!stack->isMergeOpen());
    QVERIFY(commitTitle(QStringLiteral("F"), QString(), pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(stack->getUndoCount(), size_t(4));

    // A commit without a key between two of the same key closes the session
    QVERIFY(commitTitle(QStringLiteral("G"), QStringLiteral("color:2"), pdf::PDFModifiedDocument::Annotation));
    QVERIFY(commitTitle(QStringLiteral("H"), QString(), pdf::PDFModifiedDocument::Annotation));
    QVERIFY(commitTitle(QStringLiteral("I"), QStringLiteral("color:2"), pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(stack->getUndoCount(), size_t(7));

    // closeUndoMerge ends the session
    document->closeUndoMerge();
    QVERIFY(commitTitle(QStringLiteral("J"), QStringLiteral("color:2"), pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(stack->getUndoCount(), size_t(8));

    // Undo and redo end the session too
    QVERIFY(stack->undo());
    QCOMPARE(title(), QStringLiteral("I"));
    QVERIFY(stack->redo());
    QCOMPARE(title(), QStringLiteral("J"));
    QVERIFY(!stack->isMergeOpen());
    QVERIFY(commitTitle(QStringLiteral("K"), QStringLiteral("color:2"), pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(stack->getUndoCount(), size_t(9));

    // An undo of the merged step goes back before the whole session (flags joined)
    while (stack->getUndoCount() > 1)
    {
        QVERIFY(stack->undo());
    }
    QCOMPARE(title(), QStringLiteral("C"));
    QSignalSpy changedSpy(document, &pdf::PDFAppDocument::documentChanged);
    QVERIFY(stack->undo());
    QCOMPARE(document->getDocument(), original);
    QCOMPARE(changedSpy.count(), 1);
    const pdf::PDFModifiedDocument modified = changedSpy.at(0).at(0).value<pdf::PDFModifiedDocument>();
    QVERIFY(modified.hasFlag(pdf::PDFModifiedDocument::Annotation));
    QVERIFY(modified.hasFlag(pdf::PDFModifiedDocument::FormField));
    QVERIFY(!document->isModified());

    // A stale version and a locked document are refused; the limit 0 keeps no step
    QVERIFY(commitTitle(QStringLiteral("L"), QStringLiteral("color:3"), pdf::PDFModifiedDocument::Annotation));
    pdf::PDFDocumentBuilder builder(document->getDocument().data());
    builder.setDocumentTitle(QStringLiteral("Stale"));
    pdf::PDFDocumentPointer stale(new pdf::PDFDocument(builder.build()));
    QVERIFY(!document->commit(pdf::PDFModifiedDocument(stale, nullptr, pdf::PDFModifiedDocument::Annotation), QStringLiteral("Stale"), document->getVersion() - 1, pdf::PDFAppChangeSource::User, QStringLiteral("color:3")));
    document->setLocked(true);
    QVERIFY(!commitTitle(QStringLiteral("M"), QStringLiteral("color:3"), pdf::PDFModifiedDocument::Annotation));
    document->setLocked(false);
    QCOMPARE(title(), QStringLiteral("L"));
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::editingUndoLimit(), 0).isError());
    QVERIFY(commitTitle(QStringLiteral("N"), QStringLiteral("color:4"), pdf::PDFModifiedDocument::Annotation));
    QVERIFY(!stack->isMergeOpen());
    QVERIFY(commitTitle(QStringLiteral("O"), QStringLiteral("color:4"), pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(title(), QStringLiteral("O"));
    QCOMPARE(stack->getUndoCount(), size_t(0));

    // A hostile (huge) key is bounded and still merges
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::editingUndoLimit(), 100).isError());
    const QString longKey(100000, QLatin1Char('k'));
    QVERIFY(commitTitle(QStringLiteral("P"), longKey, pdf::PDFModifiedDocument::Annotation));
    QVERIFY(commitTitle(QStringLiteral("Q"), longKey, pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(stack->getUndoCount(), size_t(1));
}

void AppDocumentTest::undoMergeKeyClosedBySave()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("MergeSave.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppUndoStack* stack = document->getUndoStack();

    auto commitTitle = [document](const QString& title, const QString& key)
    {
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        builder.setDocumentTitle(title);
        pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
        return document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::Annotation), title, document->getVersion(), pdf::PDFAppChangeSource::User, key);
    };

    // Saved in the middle of a session: the change after the save is a new step,
    // so undo returns to the saved version (unmodified)
    QVERIFY(commitTitle(QStringLiteral("A"), QStringLiteral("width:1")));
    QVERIFY(commitTitle(QStringLiteral("B"), QStringLiteral("width:1")));
    QCOMPARE(stack->getUndoCount(), size_t(1));
    document->setSaved();
    QVERIFY(!document->isModified());
    QVERIFY(!stack->isMergeOpen());
    QVERIFY(commitTitle(QStringLiteral("C"), QStringLiteral("width:1")));
    QCOMPARE(stack->getUndoCount(), size_t(2));
    QVERIFY(document->isModified());
    QCOMPARE(document->getUnsavedChangeCount(), 1);
    QVERIFY(commitTitle(QStringLiteral("D"), QStringLiteral("width:1")));
    QCOMPARE(document->getUnsavedChangeCount(), 1);
    QVERIFY(stack->undo());
    QVERIFY(!document->isModified());
    QCOMPARE(document->getDocument()->getInfo()->title, QStringLiteral("B"));

    // An older version saved by a worker (setSavedAs) ends the session too
    QVERIFY(stack->redo());
    QVERIFY(commitTitle(QStringLiteral("E"), QStringLiteral("width:2")));
    document->setSavedAs(document->getVersion() - 1, document->getFilePath(), document->getOriginalData());
    QVERIFY(!stack->isMergeOpen());
    const size_t count = stack->getUndoCount();
    QVERIFY(commitTitle(QStringLiteral("F"), QStringLiteral("width:2")));
    QCOMPARE(stack->getUndoCount(), count + 1);

    // A reload (clear) ends it as well
    QVERIFY(stack->isMergeOpen());
    stack->clear();
    QVERIFY(!stack->isMergeOpen());
    QVERIFY(commitTitle(QStringLiteral("G"), QStringLiteral("width:2")));
    QCOMPARE(stack->getUndoCount(), size_t(1));
}

/// Helpers of the tests of the review of wave 0 of step 4
class AppDocumentReviewHelper
{
public:
    AppDocumentReviewHelper() = delete;

    /// Annotation of the page 0 of AppDocumentSamples::annotations with the subject
    static pdf::PDFObjectReference findAnnotation(const pdf::PDFAppDocument* document, const QString& subject);
};

pdf::PDFObjectReference AppDocumentReviewHelper::findAnnotation(const pdf::PDFAppDocument* document, const QString& subject)
{
    const pdf::PDFDocumentPointer pdfDocument = document ? document->getDocument() : pdf::PDFDocumentPointer();
    const pdf::PDFPage* page = pdfDocument ? pdfDocument->getCatalog()->getPage(0) : nullptr;
    if (!page)
    {
        return pdf::PDFObjectReference();
    }

    pdf::PDFDocumentDataLoaderDecorator loader(pdfDocument.data());
    for (const pdf::PDFObjectReference& reference : page->getAnnotations())
    {
        const pdf::PDFObject& object = pdfDocument->getObjectByReference(reference);
        if (object.isDictionary() && loader.readTextStringFromDictionary(object.getDictionary(), "Subj", QString()) == subject)
        {
            return reference;
        }
    }
    return pdf::PDFObjectReference();
}

void AppDocumentTest::reviewMergeSessionOnlyOwnChanges()
{
    // A merge session of the bar (live color / width, O20) takes only the changes
    // of the bar: a press or a key on the canvas (a drag, a nudge), a delete, a
    // form field or a new annotation are new undo steps
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentView* view = tab->getView();
    pdf::PDFAppAnnotationController* controller = view->getAnnotationController();
    QVERIFY(controller);
    pdf::PDFWidgetAnnotationManager* manager = controller->getAnnotationManager();
    QWidget* canvas = pdftest::AppDocumentFixture::canvasWidget(view);
    QVERIFY(canvas);

    const pdf::PDFObjectReference square = AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("square"));
    const pdf::PDFObjectReference circle = AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("circle"));
    QVERIFY(square.isValid());
    QVERIFY(circle.isValid());
    controller->selectAnnotations({ square });

    // Two live changes are one step
    controller->beginMergeSession(pdf::PDFAppAnnotationController::createMergeKey(QStringLiteral("color"), { square }, 1));
    manager->setSelectedAnnotationsColor(QColor(Qt::green));
    manager->setSelectedAnnotationsColor(QColor(Qt::yellow));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 1);

    // A key on the canvas ends the session (a nudge by the arrows would be a new step)
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Shift, Qt::ShiftModifier);
    QCoreApplication::sendEvent(canvas, &press);
    QVERIFY(!controller->isMergeSessionOpen());
    manager->setSelectedAnnotationsColor(QColor(Qt::red));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 2);

    // A press of the mouse on the canvas ends it too (the start of a drag)
    controller->beginMergeSession(pdf::PDFAppAnnotationController::createMergeKey(QStringLiteral("width"), { square }, 2));
    manager->setSelectedAnnotationsBorderWidth(3.0);
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 3);
    QMouseEvent mousePress(QEvent::MouseButtonPress, QPointF(2, 2), canvas->mapToGlobal(QPointF(2, 2)), Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
    QCoreApplication::sendEvent(canvas, &mousePress);
    QMouseEvent mouseRelease(QEvent::MouseButtonRelease, QPointF(2, 2), canvas->mapToGlobal(QPointF(2, 2)), Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(canvas, &mouseRelease);
    QVERIFY(!controller->isMergeSessionOpen());
    controller->selectAnnotations({ square });
    manager->setSelectedAnnotationsBorderWidth(4.0);
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 4);

    // A change of a form field and a new annotation are never a part of the session
    controller->beginMergeSession(pdf::PDFAppAnnotationController::createMergeKey(QStringLiteral("color"), { square }, 3));
    manager->setSelectedAnnotationsColor(QColor(Qt::blue));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 5);
    pdf::PDFDocumentBuilder formBuilder(document->getDocument().data());
    formBuilder.setDocumentTitle(QStringLiteral("Form"));
    pdf::PDFDocumentPointer formChange(new pdf::PDFDocument(formBuilder.build()));
    QVERIFY(controller->commit(pdf::PDFModifiedDocument(formChange, nullptr, pdf::PDFModifiedDocument::None), pdf::PDFAppAnnotationChangeKind::Form));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 6);
    pdf::PDFDocumentBuilder toolBuilder(document->getDocument().data());
    toolBuilder.setDocumentTitle(QStringLiteral("Tool"));
    pdf::PDFDocumentPointer toolChange(new pdf::PDFDocument(toolBuilder.build()));
    QVERIFY(controller->commit(pdf::PDFModifiedDocument(toolChange, nullptr, pdf::PDFModifiedDocument::None), pdf::PDFAppAnnotationChangeKind::Tool));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 7);

    // A delete of the selection during a session is its own step (undo brings the
    // annotation back with its last color)
    controller->beginMergeSession(pdf::PDFAppAnnotationController::createMergeKey(QStringLiteral("color"), { square }, 4));
    manager->setSelectedAnnotationsColor(QColor(Qt::cyan));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 8);
    controller->deleteSelection();
    QVERIFY(!controller->isMergeSessionOpen());
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 9);
    QVERIFY(!AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("square")).isValid());
    QVERIFY(document->getUndoStack()->undo());
    QVERIFY(AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("square")).isValid());
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 8);

    // A change of the annotations, which does not come from the engine (a reply,
    // a command, a panel), made while the session is open is a new step, which
    // ends the session - the next live change is a new step too
    const pdf::PDFObjectReference squareAgain = AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("square"));
    controller->selectAnnotations({ squareAgain });
    controller->beginMergeSession(pdf::PDFAppAnnotationController::createMergeKey(QStringLiteral("color"), { squareAgain }, 5));
    manager->setSelectedAnnotationsColor(QColor(Qt::magenta));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 9);
    QVERIFY(controller->isMergeSessionOpen());
    pdf::PDFDocumentBuilder panelBuilder(document->getDocument().data());
    panelBuilder.setDocumentTitle(QStringLiteral("Panel"));
    pdf::PDFDocumentPointer panelChange(new pdf::PDFDocument(panelBuilder.build()));
    QVERIFY(controller->commit(pdf::PDFModifiedDocument(panelChange, nullptr, pdf::PDFModifiedDocument::None), pdf::PDFAppAnnotationChangeKind::Annotation, QStringLiteral("Panel change")));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 10);
    QCOMPARE(document->getUndoStack()->getUndoDescription(), QStringLiteral("Panel change"));
    QVERIFY(!controller->isMergeSessionOpen());
    manager->setSelectedAnnotationsColor(QColor(Qt::darkGreen));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 11);
}

void AppDocumentTest::reviewStaleEngineChangeRefused()
{
    // A change of the engine is made from the version, which the view shows; when
    // the model has a newer version (the view has not got it yet), the change is
    // refused instead of discarding the newer version
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentView* view = tab->getView();
    pdf::PDFAppAnnotationController* controller = view->getAnnotationController();
    pdf::PDFWidgetAnnotationManager* manager = controller->getAnnotationManager();

    const pdf::PDFObjectReference square = AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("square"));
    controller->selectAnnotations({ square });

    // The current version is accepted
    manager->setSelectedAnnotationsColor(QColor(Qt::green));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 1);

    // The view does not get the next version: the engine still shows the old one
    QObject::disconnect(document, nullptr, view, nullptr);
    pdf::PDFDocumentBuilder builder(document->getDocument().data());
    builder.setDocumentTitle(QStringLiteral("Newer"));
    pdf::PDFDocumentPointer newer(new pdf::PDFDocument(builder.build()));
    QVERIFY(document->commit(pdf::PDFModifiedDocument(newer, nullptr, pdf::PDFModifiedDocument::None), QStringLiteral("Newer"), document->getVersion(), pdf::PDFAppChangeSource::User));
    const quint64 version = document->getVersion();

    QSignalSpy refusedSpy(controller, &pdf::PDFAppAnnotationController::changeRefused);
    manager->setSelectedAnnotationsColor(QColor(Qt::red));
    QCOMPARE(refusedSpy.count(), 1);
    QCOMPARE(document->getVersion(), version);
    QCOMPARE(document->getDocument()->getInfo()->title, QStringLiteral("Newer"));
    QCOMPARE(pdftest::AppDocumentFixture::undoCount(document), 2);

    // A change of the application (built from the current version) is accepted
    pdf::PDFDocumentBuilder appBuilder(document->getDocument().data());
    appBuilder.setDocumentTitle(QStringLiteral("Application"));
    pdf::PDFDocumentPointer applicationChange(new pdf::PDFDocument(appBuilder.build()));
    QVERIFY(controller->commit(pdf::PDFModifiedDocument(applicationChange, nullptr, pdf::PDFModifiedDocument::None), pdf::PDFAppAnnotationChangeKind::Annotation));
    QCOMPARE(document->getVersion(), version + 1);
}

void AppDocumentTest::reviewSelectionAfterResetChange()
{
    // A Reset change (another source, undo / redo of a Reset step) clears the
    // selection of the engine before the controller sees the new version: the
    // selection of the annotations, which still exist, is given back; a reload
    // (cleared undo stack) gives nothing back
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppAnnotationController* controller = tab->getView()->getAnnotationController();

    const pdf::PDFObjectReference square = AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("square"));
    const pdf::PDFObjectReference circle = AppDocumentReviewHelper::findAnnotation(document, QStringLiteral("circle"));
    const std::vector<pdf::PDFObjectReference> selection = { square, circle };
    controller->selectAnnotations(selection);
    QCOMPARE(controller->getSelectedAnnotations(), selection);

    pdf::PDFDocumentBuilder builder(document->getDocument().data());
    builder.setDocumentTitle(QStringLiteral("Reset"));
    pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
    QVERIFY(document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::Reset), QStringLiteral("Reset"), document->getVersion(), pdf::PDFAppChangeSource::User));
    fixture.settle();
    QCOMPARE(controller->getSelectedAnnotations(), selection);

    QVERIFY(document->getUndoStack()->undo());
    fixture.settle();
    QCOMPARE(controller->getSelectedAnnotations(), selection);
    QVERIFY(document->getUndoStack()->redo());
    fixture.settle();
    QCOMPARE(controller->getSelectedAnnotations(), selection);

    // A selection of the user changed in between is the one given back
    controller->selectAnnotations({ circle });
    QVERIFY(document->getUndoStack()->undo());
    fixture.settle();
    QCOMPARE(controller->getSelectedAnnotations(), std::vector<pdf::PDFObjectReference>({ circle }));

    // A reloaded file: no selection (the references may be other objects)
    document->reload(document->getDocument(), document->getOriginalData(), false);
    fixture.settle();
    QVERIFY(controller->getSelectedAnnotations().empty());
}

void AppDocumentTest::reviewContextCloseKeepsOtherStorage()
{
    // Two contexts in one process: closing the one, whose storage of the styles is
    // not installed, does not give the engine its QSettings storage and style
    // window back; closing the installed one does, and the author of its database
    // is not used any more
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--portable" }, QString());
    pdf::PDFAppContext first(commandLine);
    pdf::PDFDatabaseOptions firstOptions;
    firstOptions.memoryName = QStringLiteral("/pdf4qt-review-first-%1").arg(QCoreApplication::applicationPid());
    first.open(firstOptions);
    QVERIFY(first.getAnnotationStyleStorage());

    pdf::PDFAppContext second(commandLine);
    pdf::PDFDatabaseOptions secondOptions;
    secondOptions.memoryName = QStringLiteral("/pdf4qt-review-second-%1").arg(QCoreApplication::applicationPid());
    second.open(secondOptions);
    QCOMPARE(pdf::PDFAnnotationStyleSettings::getStorage(), second.getAnnotationStyleStorage());
    QVERIFY(!pdf::PDFAnnotationStyleManager::isStyleWindowEnabled());

    QVERIFY(!second.getSettings().setValue(pdf::PDFSettingKeys::annotationsCustomAuthorName(), QStringLiteral("Second")).isError());
    QVERIFY(!second.getSettings().setValue(pdf::PDFSettingKeys::annotationsAuthorMode(), pdf::PDFSettingValues::authorModeCustomName()).isError());
    second.applyAuthorSettings();
    QCOMPARE(pdf::PDFAuthorSettings::getAuthorName(), QStringLiteral("Second"));

    first.close();
    QCOMPARE(pdf::PDFAnnotationStyleSettings::getStorage(), second.getAnnotationStyleStorage());
    QVERIFY(!pdf::PDFAnnotationStyleManager::isStyleWindowEnabled());
    QCOMPARE(pdf::PDFAuthorSettings::getAuthorName(), QStringLiteral("Second"));

    second.close();
    QVERIFY(pdf::PDFAnnotationStyleSettings::isDefaultStorage());
    QVERIFY(pdf::PDFAnnotationStyleManager::isStyleWindowEnabled());
    QCOMPARE(pdf::PDFAuthorSettings::getAuthorNameMode(), pdf::PDFAuthorSettings::AuthorNameMode::Anonymous);
    QCOMPARE(pdf::PDFAuthorSettings::getAuthorName(), pdf::PDFAuthorSettings::getAnonymousAuthorName());
}

void AppDocumentTest::reviewFloatingBarRightToLeft()
{
    // The padding of the card is 14 at the leading side (the icon) and 8 at the
    // trailing side (the close button) - mirrored for right-to-left
    for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
    {
        QWidget parent;
        parent.setLayoutDirection(direction);
        parent.resize(800, 600);
        pdf::PDFAppFloatingBar* bar = new pdf::PDFAppFloatingBar(pdf::PDFAppFloatingBar::Size::Normal, &parent);
        QWidget* leading = new QWidget(bar);
        leading->setFixedSize(20, 20);
        QWidget* trailing = new QWidget(bar);
        trailing->setFixedSize(20, 20);
        bar->addWidget(leading);
        bar->addWidget(trailing);
        bar->placeAtTop();
        parent.show();
        pdftest::AppDocumentFixture::settle();

        const QRect card = bar->getCardRect();
        const QMargins padding = pdf::PDFAppFloatingBar::getContentPadding(pdf::PDFAppFloatingBar::Size::Normal);
        if (direction == Qt::LeftToRight)
        {
            QCOMPARE(leading->geometry().left(), card.left() + padding.left());
            QCOMPARE(trailing->geometry().right(), card.right() - padding.right());
        }
        else
        {
            QCOMPARE(leading->geometry().right(), card.right() - padding.left());
            QCOMPARE(trailing->geometry().left(), card.left() + padding.right());
        }

        // A change of the direction mirrors the padding again
        parent.setLayoutDirection(direction == Qt::LeftToRight ? Qt::RightToLeft : Qt::LeftToRight);
        pdftest::AppDocumentFixture::settle();
        const QRect changedCard = bar->getCardRect();
        if (direction == Qt::LeftToRight)
        {
            QCOMPARE(leading->geometry().right(), changedCard.right() - padding.left());
        }
        else
        {
            QCOMPARE(leading->geometry().left(), changedCard.left() + padding.left());
        }
    }
}

QTEST_MAIN(AppDocumentTest)
#include "tst_appdocumenttest.moc"
