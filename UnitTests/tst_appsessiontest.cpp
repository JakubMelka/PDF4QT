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

// Sessions of the windows and what the pages do with them: the storage
// (PDFSessionRepository, migration 6), the recorder of the window
// (PDFAppSessionRecorder), a crash (a child process, which ends without closing), the
// restore, the last pages of workspaces and sessions, the band Continue on Home and the
// dialog Update workspace.

#include "appdocumentfixture.h"
#include "testscannerbackend.h"
#include "testsessions.h"

#include "pdfappcommandline.h"
#include "pdfappcontext.h"
#include "pdfappcontinueband.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappfolderinfo.h"
#include "pdfapphomedialogs.h"
#include "pdfapphomepage.h"
#include "pdfapphomewidgets.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfappopenpage.h"
#include "pdfapprecentpage.h"
#include "pdfapproute.h"
#include "pdfappsessionend.h"
#include "pdfappsessionrecorder.h"
#include "pdfappsysteminfo.h"
#include "pdfapptab.h"
#include "pdfappthumbnailer.h"
#include "pdfdatabaseschema.h"
#include "pdfdatabasestatement.h"
#include "pdfrecentrepository.h"
#include "pdfrepositoryhelper.h"
#include "pdfsettingdefinitions.h"
#include "pdfworkspacerepository.h"

#include "pdfcomponentpanels.h"
#include "pdfstylepainter.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QAccessible>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QtTest>

#include <cstdlib>
#include <thread>

/// Helpers of the test
class SessionTestHelper
{
public:
    SessionTestHelper() = delete;

    using Documents = std::vector<pdf::PDFWorkspaceDocument>;

    static pdf::PDFDatabaseOptions createOptions(const QString& filePath)
    {
        pdf::PDFDatabaseOptions options;
        options.filePath = filePath;
        return options;
    }

    /// \p count documents of the folder: /<folder>/1.pdf at the page 1, ...
    static Documents createDocuments(const QString& folder, int count)
    {
        Documents documents;
        for (int i = 1; i <= count; ++i)
        {
            documents.push_back({ QStringLiteral("/%1/%2.pdf").arg(folder).arg(i), i });
        }
        return documents;
    }

    /// Folders of the offered sessions, the newest first
    static QStringList getFolders(const pdf::PDFSessionRepository& repository)
    {
        QStringList folders;
        for (const pdf::PDFSession& session : repository.getSessions())
        {
            folders << session.documents.front().path.section(QLatin1Char('/'), 1, 1);
        }
        return folders;
    }

    static qint64 query(pdf::PDFDatabase* database, const char* sql)
    {
        return database->getConnection()->queryInteger(sql, -1);
    }

    /// Paths and pages of the session of the window as it is stored
    static Documents getStored(pdf::PDFAppContext* context, const pdf::PDFAppMainWindow* window)
    {
        Documents documents;
        pdf::PDFDatabaseStatement statement(context->getDatabase()->getConnection(),
                                            "SELECT path, page FROM session_document WHERE session_id = (SELECT id FROM session WHERE window_token = ?1) ORDER BY position");
        statement.bindText(1, window->getSessionRecorder()->getSessionWindow().token);
        while (statement.next())
        {
            documents.push_back({ statement.getText(0), int(statement.getInt64(1)) });
        }
        return documents;
    }

    static QString canonical(const QString& path)
    {
        return QFileInfo(path).canonicalFilePath();
    }

    static bool waitReady(pdf::PDFAppMainWindow* window, int count)
    {
        return QTest::qWaitFor([window, count]()
        {
            int ready = 0;
            for (pdf::PDFAppDocumentTab* tab : window->getDocumentTabs())
            {
                ready += tab->getDocument()->isReady() ? 1 : 0;
            }
            return ready == count;
        }, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    }

    /// Record of Recent: the last page and the page count
    static void record(pdf::PDFAppContext* context, const QString& path, qint64 time, int lastPage = 0, int pageCount = 0, bool isFinished = false)
    {
        pdf::PDFRecentRepository recent = context->getRecent();
        recent.setCurrentTime(time);
        recent.recordOpened(path);
        if (lastPage > 0)
        {
            recent.setReadingState(canonical(path), lastPage, pageCount, isFinished);
        }
    }

    /// Shows the page of the Home tab
    template<typename T>
    static T* showPage(pdftest::AppDocumentFixture& fixture, const pdf::PDFAppRoute& route)
    {
        fixture.window->activateTab(fixture.window->getHomeTab());
        fixture.window->getNavigator()->navigate(route);
        waitIdle(fixture);
        return qobject_cast<T*>(fixture.window->getHomeTab()->getPage());
    }

    /// The questions about the paths and the thumbnails are answered, the pages have read the database
    static void waitIdle(pdftest::AppDocumentFixture& fixture)
    {
        QElapsedTimer timer;
        timer.start();
        do
        {
            QTest::qWait(50);
        }
        while (timer.elapsed() < 30000 && (!fixture.context->getThumbnailer()->isIdle() || fixture.context->getFolderInfo()->getPendingCount() != 0));
        for (int i = 0; i < 2; ++i)
        {
            fixture.context->getNotifier()->poll();
            pdftest::AppDocumentFixture::settle();
        }
    }

    static QImage render(QWidget* widget, qreal ratio)
    {
        QImage image(QSize(qCeil(widget->width() * ratio), qCeil(widget->height() * ratio)), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(ratio);
        image.fill(pdf::PDFStylePainter::color(pdf::PDFThemeColors::BgCanvas));
        widget->render(&image, QPoint(), QRegion(), QWidget::RenderFlags(QWidget::DrawChildren));
        return image;
    }

    static int countLeakPixels(const QImage& image)
    {
        const QRgb leak = pdf::PDFThemeColors::getLeakColor().rgb() & 0xFFFFFF;
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                count += (image.pixel(x, y) & 0xFFFFFF) == leak ? 1 : 0;
            }
        }
        return count;
    }

    static QString accessibleName(QWidget* widget)
    {
        QAccessibleInterface* interface = QAccessible::queryAccessibleInterface(widget);
        return interface ? interface->text(QAccessible::Name) : QString();
    }

    /// Visible cards of the band in their order: "reading", "session", "workspace"
    static QStringList getCards(const pdf::PDFAppContinueBand* band)
    {
        QStringList cards;
        if (band->isVisible())
        {
            cards << (band->getReadingCard()->isVisible() ? QStringList(QStringLiteral("reading")) : QStringList());
            cards << (band->getSessionCard()->isVisible() ? QStringList(QStringLiteral("session")) : QStringList());
            for (const pdf::PDFAppWorkspaceCard* card : band->getWorkspaceCards())
            {
                cards << (card->isVisible() ? QStringList(card->text()) : QStringList());
            }
        }
        return cards;
    }
};

class AppSessionTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanup();
    void migration();
    void limits();
    void movedClock();
    void overlappingWindows();
    void runningWindow();
    void restoredDocuments();
    void twoConnections();
    void concurrentWindows();
    void processIdentity();
    void crash_data();
    void crash();
    void recorder();
    void recorderPages();
    void recorderFiles();
    void recorderDatabase();
    void windowDeleted();
    void restoreMissingFile();
    void restorePassword();
    void restoreClosedAtOnce();
    void lastPages();
    void lastPagesOverLimit();
    void bandCards();
    void bandReading();
    void bandReadingStays();
    void bandSessions();
    void bandWidths_data();
    void bandWidths();
    void bandKeyboard();
    void bandLook_data();
    void bandLook();
    void sessionsOfPages();
    void updateWorkspace();
    void updateWorkspaceErrors();
    void dialogFits_data();
    void dialogFits();
    void dialogReasons();
};

void AppSessionTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppSessionTest::cleanup()
{
    pdf::PDFAppHomeFormat::setCurrentTimeOverride(0);
    pdf::PDFAppDocumentActions::setOpenDocumentsProvider(pdf::PDFAppDocumentActions::OpenDocumentsProvider());
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    QGuiApplication::setLayoutDirection(Qt::LeftToRight);
}

void AppSessionTest::migration()
{
    // Schema 5 had one last session, a workspace with is_last_session = 1: the migration 6 moves it, the
    // saved workspaces stay as they are
    QTemporaryDir directory;
    const QString filePath = directory.filePath(QStringLiteral("migration.db"));
    {
        std::vector<pdf::PDFDatabaseMigration> migrations = pdf::PDFDatabaseSchema::getMigrations();
        migrations.resize(5);
        pdf::PDFDatabaseOptions options = SessionTestHelper::createOptions(filePath);
        options.migrations = migrations;
        pdf::PDFDatabase database;
        database.open(options);
        QCOMPARE(database.getState().mode, pdf::PDFDatabaseStorageMode::Disk);
        QVERIFY(!database.getConnection()->execute("INSERT INTO workspace(id, name, created, opened, saved, is_last_session) VALUES (3, 'Taxes', 100, 150, 120, 0), (4, '', 700, NULL, 710, 1);"
                                                   "INSERT INTO workspace_document(workspace_id, position, path, page) VALUES (3, 0, '/taxes/1.pdf', 5), (4, 0, '/old/1.pdf', 7), (4, 1, '/old/2.pdf', NULL);").isError());
    }

    pdf::PDFDatabase database;
    database.open(SessionTestHelper::createOptions(filePath));
    QCOMPARE(database.getState().mode, pdf::PDFDatabaseStorageMode::Disk);
    pdf::PDFSessionRepository sessions(&database);
    const std::vector<pdf::PDFSession> offered = sessions.getSessions();
    QCOMPARE(offered.size(), size_t(1));
    QCOMPARE(offered.front().saved, qint64(710));
    QCOMPARE(offered.front().documents, SessionTestHelper::Documents({ { QStringLiteral("/old/1.pdf"), 7 }, { QStringLiteral("/old/2.pdf"), 0 } }));

    pdf::PDFWorkspaceRepository workspaces(&database);
    QCOMPARE(workspaces.getWorkspaces().size(), size_t(1));
    const std::optional<pdf::PDFWorkspace> taxes = workspaces.getWorkspace(3);
    QVERIFY(taxes);
    QCOMPARE(taxes->opened, qint64(150));
    QCOMPARE(taxes->documents, SessionTestHelper::Documents({ { QStringLiteral("/taxes/1.pdf"), 5 } }));
    QCOMPARE(SessionTestHelper::query(&database, "SELECT COUNT(*) FROM workspace_document"), qint64(1));

    // The moved session is the newest one of the first window of the new version
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("new"), 1), 800).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("new"), QStringLiteral("old") }));
}

void AppSessionTest::limits()
{
    pdf::PDFDatabase database;
    QTemporaryDir directory;
    database.open(SessionTestHelper::createOptions(directory.filePath(QStringLiteral("limits.db"))));
    pdf::PDFSessionRepository sessions(&database);
    QVERIFY(sessions.getSessions().empty());

    // Yesterday ten documents; today single files opened from Explorer, each in its own window: the ten are
    // offered until the three places are full
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("ten"), 10), 1000).isError());
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("a"), 1), 2000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("a"), QStringLiteral("ten") }));
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("b"), 1), 3000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("b"), QStringLiteral("a"), QStringLiteral("ten") }));
    QCOMPARE(sessions.getSessions()[2].documentCount, 10);
    QCOMPARE(sessions.getSessions()[2].saved, qint64(1000));
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("c"), 1), 4000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("a") }));
    QCOMPARE(SessionTestHelper::query(&database, "SELECT COUNT(*) FROM session"), qint64(3));
    QCOMPARE(SessionTestHelper::query(&database, "SELECT COUNT(*) FROM session_document"), qint64(3));

    // A window without documents leaves the sessions as they are
    QVERIFY(!pdftest::TestSessions::close(sessions, {}, 5000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("a") }));

    // 500 documents of a session, more are left out; a document with an invalid path is left out
    // alone, an invalid page is unknown
    SessionTestHelper::Documents many = SessionTestHelper::createDocuments(QStringLiteral("many"), 501);
    many.insert(many.begin(), { QStringLiteral("relative.pdf"), 1 });
    many[1].page = -4;
    QVERIFY(!pdftest::TestSessions::close(sessions, many, 6000).isError());
    const pdf::PDFSession session = sessions.getSessions().front();
    QCOMPARE(session.documentCount, 500);
    QCOMPARE(session.documents.front(), pdf::PDFWorkspaceDocument({ QStringLiteral("/many/1.pdf"), 0 }));
    QCOMPARE(session.documents.back(), pdf::PDFWorkspaceDocument({ QStringLiteral("/many/500.pdf"), 500 }));

    // No window, no database
    QVERIFY(sessions.storeWindow(pdf::PDFSessionUpdate()).isError());
    pdf::PDFSessionRepository none(nullptr);
    QVERIFY(none.getSessions().empty());
    QVERIFY(pdftest::TestSessions::close(none, many).isError());
}

void AppSessionTest::movedClock()
{
    // The clock was wrong (in the future) and it is right again: the sessions are ordered by their stores, the
    // new ones are not pushed out by those with a later time
    pdf::PDFDatabase database;
    QTemporaryDir directory;
    database.open(SessionTestHelper::createOptions(directory.filePath(QStringLiteral("clock.db"))));
    pdf::PDFSessionRepository sessions(&database);
    const pdf::PDFSessionWindow running = pdf::PDFSessionWindow::create();
    QVERIFY(!pdftest::TestSessions::store(sessions, running, SessionTestHelper::createDocuments(QStringLiteral("running"), 1), false, 900000).isError());
    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("future%1").arg(i), 1), 900000 + i).isError());
    }
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("first"), 1), 1000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("first"), QStringLiteral("future2"), QStringLiteral("future1") }));
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("second"), 1), 2000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("second"), QStringLiteral("first"), QStringLiteral("future2") }));

    // The place of a session is the one of its last store, not of its first document
    QVERIFY(!pdftest::TestSessions::store(sessions, running, SessionTestHelper::createDocuments(QStringLiteral("running"), 1), true, 3000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("running"), QStringLiteral("second"), QStringLiteral("first") }));
    QCOMPARE(sessions.getSessions().front().saved, qint64(3000));
}

void AppSessionTest::overlappingWindows()
{
    // Three windows started over the ten documents of yesterday and closed one after another: each of
    // them showed the ten as the last session, so the ten stay and the oldest of the other sessions goes
    pdf::PDFDatabase database;
    QTemporaryDir directory;
    database.open(SessionTestHelper::createOptions(directory.filePath(QStringLiteral("windows.db"))));
    pdf::PDFSessionRepository sessions(&database);
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("ten"), 10), 1000).isError());

    const QStringList names = { QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") };
    std::vector<pdf::PDFSessionWindow> windows;
    for (const QString& name : names)
    {
        windows.push_back(pdf::PDFSessionWindow::create());
        QVERIFY(!pdftest::TestSessions::store(sessions, windows.back(), SessionTestHelper::createDocuments(name, 1), false, 2000).isError());
    }
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("ten") }));
    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(!pdftest::TestSessions::store(sessions, windows[size_t(i)], SessionTestHelper::createDocuments(names[i], 1), true, 3000 + i).isError());
    }
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("ten") }));

    // A window started now has c as its last session: the ten have their turn after it
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("d"), 1), 4000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("d"), QStringLiteral("c"), QStringLiteral("b") }));
}

void AppSessionTest::runningWindow()
{
    // The session of a running window is not offered; the one of a process, which does not run any more, is
    pdf::PDFDatabase database;
    QTemporaryDir directory;
    database.open(SessionTestHelper::createOptions(directory.filePath(QStringLiteral("running.db"))));
    pdf::PDFSessionRepository sessions(&database);
    const pdf::PDFSessionWindow window = pdf::PDFSessionWindow::create();
    QCOMPARE(window.processId, qint64(QCoreApplication::applicationPid()));
    QVERIFY(window.token != pdf::PDFSessionWindow::create().token);
    QVERIFY(!pdftest::TestSessions::store(sessions, window, SessionTestHelper::createDocuments(QStringLiteral("mine"), 2), false, 1000).isError());
    QVERIFY(sessions.getSessions().empty());
    const qint64 id = SessionTestHelper::query(&database, "SELECT id FROM session");
    QVERIFY(!sessions.getSession(id));

    // The same id of a process, which started at another time: the process of the window is gone
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    pdf::PDFSessionWindow reused = pdf::PDFSessionWindow::create();
    reused.processIdentity += QLatin1Char('1');
    QVERIFY(!pdftest::TestSessions::store(sessions, reused, SessionTestHelper::createDocuments(QStringLiteral("reused"), 2), false, 1100).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("reused") }));
#endif

    // The documents of the running window follow its stores, its last one is offered
    QVERIFY(!pdftest::TestSessions::store(sessions, window, SessionTestHelper::createDocuments(QStringLiteral("mine"), 3), false, 1200).isError());
    QCOMPARE(SessionTestHelper::query(&database, "SELECT COUNT(*) FROM session_document WHERE path LIKE '/mine/%'"), qint64(3));
    QVERIFY(!pdftest::TestSessions::store(sessions, window, SessionTestHelper::createDocuments(QStringLiteral("mine"), 2), true, 1300).isError());
    QCOMPARE(sessions.getSessions().front().id, id);
    QCOMPARE(sessions.getSessions().front().saved, qint64(1300));
    QCOMPARE(sessions.getSessions().front().documentCount, 2);

    // Every document closed: the window has no session
    QVERIFY(!pdftest::TestSessions::store(sessions, window, {}, false, 1400).isError());
    QVERIFY(!sessions.getSession(id));
}

void AppSessionTest::restoredDocuments()
{
    // A restored document moves from its session to the window in one write
    pdf::PDFDatabase database;
    QTemporaryDir directory;
    database.open(SessionTestHelper::createOptions(directory.filePath(QStringLiteral("restored.db"))));
    pdf::PDFSessionRepository sessions(&database);
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("old"), 3), 1000).isError());
    const qint64 id = sessions.getSessions().front().id;

    pdf::PDFSessionUpdate update;
    update.window = pdf::PDFSessionWindow::create();
    update.documents = { { QStringLiteral("/old/1.pdf"), 1 }, { QStringLiteral("/old/3.pdf"), 3 } };
    update.restoredDocuments = { { id, QStringLiteral("/old/1.pdf") }, { id, QStringLiteral("/old/3.pdf") }, { id, QStringLiteral("/other.pdf") }, { id + 100, QStringLiteral("/old/2.pdf") } };
    QVERIFY(!sessions.storeWindow(update).isError());
    const std::optional<pdf::PDFSession> rest = sessions.getSession(id);
    QVERIFY(rest);
    QCOMPARE(rest->documents, SessionTestHelper::Documents({ { QStringLiteral("/old/2.pdf"), 2 } }));
    QCOMPARE(rest->saved, qint64(1000));

    // The last document: the session goes; its id is never given to another session
    update.restoredDocuments = { { id, QStringLiteral("/old/2.pdf") } };
    QVERIFY(!sessions.storeWindow(update).isError());
    QVERIFY(sessions.getSessions().empty());
    QCOMPARE(SessionTestHelper::query(&database, "SELECT COUNT(*) FROM session"), qint64(1));
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("next"), 1), 2000).isError());
    QVERIFY(sessions.getSessions().front().id != id);
}

void AppSessionTest::twoConnections()
{
    // Two instances over one file: each writes only its own window
    QTemporaryDir directory;
    const QString filePath = directory.filePath(QStringLiteral("two.db"));
    pdf::PDFDatabase first;
    first.open(SessionTestHelper::createOptions(filePath));
    pdf::PDFDatabase second;
    second.open(SessionTestHelper::createOptions(filePath));
    QCOMPARE(second.getState().mode, pdf::PDFDatabaseStorageMode::Disk);
    const pdf::PDFSessionWindow firstWindow = pdf::PDFSessionWindow::create();
    const pdf::PDFSessionWindow secondWindow = pdf::PDFSessionWindow::create();
    pdf::PDFSessionRepository firstSessions(&first);
    pdf::PDFSessionRepository secondSessions(&second);
    QVERIFY(!pdftest::TestSessions::store(firstSessions, firstWindow, SessionTestHelper::createDocuments(QStringLiteral("a"), 2), false, 1000).isError());
    QVERIFY(!pdftest::TestSessions::store(secondSessions, secondWindow, SessionTestHelper::createDocuments(QStringLiteral("b"), 3), true, 2000).isError());
    QCOMPARE(SessionTestHelper::getFolders(firstSessions), QStringList({ QStringLiteral("b") }));
    QVERIFY(!pdftest::TestSessions::store(firstSessions, firstWindow, SessionTestHelper::createDocuments(QStringLiteral("a"), 4), true, 3000).isError());
    QCOMPARE(SessionTestHelper::getFolders(secondSessions), QStringList({ QStringLiteral("a"), QStringLiteral("b") }));
    QCOMPARE(secondSessions.getSessions()[0].documentCount, 4);
    QCOMPARE(secondSessions.getSessions()[1].documentCount, 3);

    // The other instance is writing: the store of a running window says busy at once (the user
    // interface does not wait), the timeout of the connection is as before
    pdf::PDFSessionUpdate update;
    update.window = pdf::PDFSessionWindow::create();
    update.documents = SessionTestHelper::createDocuments(QStringLiteral("c"), 1);
    update.isWaiting = false;
    {
        pdf::PDFDatabaseTransaction transaction(second.getConnection());
        QVERIFY(transaction.isActive());
        QElapsedTimer timer;
        timer.start();
        const pdf::PDFDatabaseError error = firstSessions.storeWindow(update);
        QVERIFY(error.isBusy());
        QVERIFY(timer.elapsed() < 1000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        QCOMPARE(first.getConnection()->getBusyTimeout(), 5000);
    }
    QVERIFY(!firstSessions.storeWindow(update).isError());
    QCOMPARE(SessionTestHelper::query(&second, "SELECT COUNT(*) FROM session"), qint64(3));
}

void AppSessionTest::concurrentWindows()
{
    // Four windows of four connections write at once: no store and no window is lost
    QTemporaryDir directory;
    const QString filePath = directory.filePath(QStringLiteral("concurrent.db"));
    pdf::PDFDatabase database;
    database.open(SessionTestHelper::createOptions(filePath));

    std::atomic_int errors = 0;
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
    {
        threads.emplace_back([&errors, &filePath, i]()
        {
            pdf::PDFDatabase other;
            other.open(SessionTestHelper::createOptions(filePath));
            const pdf::PDFSessionRepository sessions(&other);
            const pdf::PDFSessionWindow window = pdf::PDFSessionWindow::create();
            for (int count = 1; count <= 25; ++count)
            {
                errors += pdftest::TestSessions::store(sessions, window, SessionTestHelper::createDocuments(QStringLiteral("w%1").arg(i), count), false).isError() ? 1 : 0;
            }
            other.close();
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    QCOMPARE(errors.load(), 0);
    QCOMPARE(SessionTestHelper::query(&database, "SELECT COUNT(*) FROM session"), qint64(4));
    QCOMPARE(SessionTestHelper::query(&database, "SELECT COUNT(*) FROM session_document"), qint64(100));
}

void AppSessionTest::processIdentity()
{
    const qint64 processId = QCoreApplication::applicationPid();
    const QString identity = pdf::PDFAppProcessInfo::getProcessIdentity(processId);
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    QVERIFY(!identity.isEmpty());
#endif
    QCOMPARE(pdf::PDFAppProcessInfo::getProcessIdentity(processId), identity);
    QVERIFY(pdf::PDFAppProcessInfo::isSameProcessRunning(processId, identity));
    QVERIFY(pdf::PDFAppProcessInfo::isSameProcessRunning(processId, QString()));
    QVERIFY(!pdf::PDFAppProcessInfo::isSameProcessRunning(0, identity));

    // A child runs and ends
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(), { QStringLiteral("--session-sleep") });
    QVERIFY(child.waitForStarted(20000));
    const qint64 childId = child.processId();
    const QString childIdentity = pdf::PDFAppProcessInfo::getProcessIdentity(childId);
    QVERIFY(pdf::PDFAppProcessInfo::isSameProcessRunning(childId, childIdentity));
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    QVERIFY(childIdentity != identity);
    QVERIFY(!pdf::PDFAppProcessInfo::isSameProcessRunning(childId, identity));
#endif
    child.kill();
    QVERIFY(child.waitForFinished(20000));
    QVERIFY(!pdf::PDFAppProcessInfo::isSameProcessRunning(childId, childIdentity));

    // The id was given to a process of the system after a restart (Windows does not let it be opened): the window
    // is gone and its session is offered
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
#if defined(Q_OS_WIN)
    constexpr qint64 SYSTEM_PROCESS = 4;
#else
    constexpr qint64 SYSTEM_PROCESS = 1;
#endif
    QVERIFY(pdf::PDFAppProcessInfo::isProcessRunning(SYSTEM_PROCESS));
    QVERIFY(!pdf::PDFAppProcessInfo::isSameProcessRunning(SYSTEM_PROCESS, identity));

    pdf::PDFDatabase database;
    QTemporaryDir directory;
    database.open(SessionTestHelper::createOptions(directory.filePath(QStringLiteral("system.db"))));
    const pdf::PDFSessionRepository sessions(&database);
    pdf::PDFSessionWindow window = pdf::PDFSessionWindow::create();
    window.processId = SYSTEM_PROCESS;
    QVERIFY(!pdftest::TestSessions::store(sessions, window, SessionTestHelper::createDocuments(QStringLiteral("crashed"), 2), false, 1000).isError());
    QCOMPARE(SessionTestHelper::getFolders(sessions), QStringList({ QStringLiteral("crashed") }));
#endif
}

void AppSessionTest::crash_data()
{
    QTest::addColumn<QString>("end");
    QTest::newRow("exit") << QStringLiteral("exit");    // The process ends without closing its window
    QTest::newRow("kill") << QStringLiteral("kill");    // The process is killed from outside
    QTest::newRow("close") << QStringLiteral("close");  // The window is closed as usual
}

void AppSessionTest::crash()
{
    // The application in its own process over a database on the disk opens two documents and ends
    QFETCH(QString, end);
    QTemporaryDir directory;
    const QString first = pdftest::AppDocumentSamples::simple(directory.path(), QStringLiteral("first.pdf"), 4);
    const QString second = pdftest::AppDocumentSamples::simple(directory.path(), QStringLiteral("second.pdf"), 6);
    const QString database = directory.filePath(QStringLiteral("crash.db"));
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    child.start(QCoreApplication::applicationFilePath(), { QStringLiteral("--session-window"), database, end, first, second });
    const int timeout = 60000 * pdftest::AppDocumentFixture::getTimeoutFactor();
    QVERIFY(child.waitForReadyRead(timeout));
    QCOMPARE(child.readLine().trimmed(), QByteArray("stored"));

    pdf::PDFDatabase reader;
    reader.open(SessionTestHelper::createOptions(database));
    QCOMPARE(reader.getState().mode, pdf::PDFDatabaseStorageMode::Disk);
    const pdf::PDFSessionRepository sessions(&reader);
    if (end == QLatin1String("kill"))
    {
        // The window runs: its session is stored, but not offered to this instance
        QCOMPARE(SessionTestHelper::query(&reader, "SELECT COUNT(*) FROM session_document"), qint64(2));
        QVERIFY(sessions.getSessions().empty());
        child.kill();
    }
    else
    {
        child.write("end\n");
    }
    QVERIFY(child.waitForFinished(timeout));

    const std::vector<pdf::PDFSession> offered = sessions.getSessions();
    QCOMPARE(offered.size(), size_t(1));
    QCOMPARE(offered.front().documents, SessionTestHelper::Documents({ { SessionTestHelper::canonical(first), 3 }, { SessionTestHelper::canonical(second), 1 } }));
}

void AppSessionTest::recorder()
{
    // Opened, moved and closed documents, a delay after the first change
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppSessionRecorder* recorder = fixture.window->getSessionRecorder();
    QVERIFY(recorder);
    const QString a = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 3);
    const QString b = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("b.pdf"), 3);
    QVERIFY(fixture.open(a, 2));
    QVERIFY(fixture.open(b));
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 2));
    const pdf::PDFWorkspaceDocument first{ SessionTestHelper::canonical(a), 2 };
    const pdf::PDFWorkspaceDocument second{ SessionTestHelper::canonical(b), 1 };
    QTRY_COMPARE(SessionTestHelper::getStored(fixture.context.get(), fixture.window), SessionTestHelper::Documents({ first, second }));
    QVERIFY(pdftest::TestSessions::getLast(fixture.context->getSessions()) == std::nullopt);
    QTRY_VERIFY(!recorder->isScheduled());

    // A moved tab
    QTabBar* tabBar = fixture.window->getTabBar();
    tabBar->moveTab(tabBar->count() - 1, tabBar->count() - 2);
    QVERIFY(recorder->isScheduled());
    QTRY_COMPARE(SessionTestHelper::getStored(fixture.context.get(), fixture.window), SessionTestHelper::Documents({ second, first }));

    // A closed document
    QVERIFY(fixture.window->closeTab(fixture.window->getDocumentTabs().front()));
    QTRY_COMPARE(SessionTestHelper::getStored(fixture.context.get(), fixture.window), SessionTestHelper::Documents({ first }));
    QVERIFY(fixture.window->closeTab(fixture.window->getDocumentTabs().front()));
    QTRY_COMPARE(SessionTestHelper::query(fixture.context->getDatabase(), "SELECT COUNT(*) FROM session"), qint64(0));

    // The accepted close of the window ends its session; the tabs, which close after it, change nothing
    QVERIFY(fixture.open(a, 3));
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    QVERIFY(fixture.window->close());
    QVERIFY(recorder->isClosed());
    std::optional<pdf::PDFSession> session = pdftest::TestSessions::getLast(fixture.context->getSessions());
    QVERIFY(session);
    QCOMPARE(session->documents, SessionTestHelper::Documents({ { first.path, 3 } }));
    QVERIFY(fixture.window->closeTab(fixture.window->getDocumentTabs().front()));
    QTest::qWait(pdf::PDFAppSessionRecorder::STORE_DELAY + 300);
    QCOMPARE(pdftest::TestSessions::getLast(fixture.context->getSessions())->documents, session->documents);
}

void AppSessionTest::recorderPages()
{
    // Reading does not write at every page, the page after the delay is stored
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("long.pdf"), 40);
    pdf::PDFAppDocumentTab* tab = fixture.open(file, 1);
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    const QString path = SessionTestHelper::canonical(file);
    QTRY_COMPARE(SessionTestHelper::getStored(fixture.context.get(), fixture.window), SessionTestHelper::Documents({ { path, 1 } }));
    QTRY_VERIFY(!fixture.window->getSessionRecorder()->isScheduled());

    const qint64 saved = SessionTestHelper::query(fixture.context->getDatabase(), "SELECT saved FROM session");
    const qint64 changes = SessionTestHelper::query(fixture.context->getDatabase(), "SELECT COALESCE(MAX(seq), 0) FROM change_log WHERE topic LIKE 'session%'");
    QElapsedTimer timer;
    timer.start();
    for (int page = 2; page <= 20; ++page)
    {
        tab->getView()->goToPage(page - 1);
        pdftest::AppDocumentFixture::settle();
    }
    if (timer.elapsed() < pdf::PDFAppSessionRecorder::STORE_DELAY)
    {
        QCOMPARE(SessionTestHelper::query(fixture.context->getDatabase(), "SELECT saved FROM session"), saved);
    }
    QTRY_COMPARE(SessionTestHelper::getStored(fixture.context.get(), fixture.window), SessionTestHelper::Documents({ { path, 20 } }));

    // A page of a running window is no notification: the pages of other instances do not refresh
    QCOMPARE(SessionTestHelper::query(fixture.context->getDatabase(), "SELECT COALESCE(MAX(seq), 0) FROM change_log WHERE topic LIKE 'session%'"), changes);

    // Nothing has changed: nothing is written
    QTRY_VERIFY(!fixture.window->getSessionRecorder()->isScheduled());
    QTest::qWait(1500);     // The reading position of Recent has been written too
    const qint64 total = SessionTestHelper::query(fixture.context->getDatabase(), "SELECT total_changes()");
    fixture.window->getSessionRecorder()->schedule();
    QTRY_VERIFY(!fixture.window->getSessionRecorder()->isScheduled());
    QCOMPARE(SessionTestHelper::query(fixture.context->getDatabase(), "SELECT total_changes()"), total);
}

void AppSessionTest::recorderFiles()
{
    // A private copy has no file and is not a part of the session; the end of the session of
    // the system stores the documents of the window, which goes on
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("source.pdf"), 3);
    pdf::PDFAppDocumentTab* tab = fixture.open(file, 2);
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    QVERIFY(fixture.window->openDocumentCopy(tab->getDocument()));
    QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(2));
    fixture.window->getSessionRecorder()->store();
    const SessionTestHelper::Documents expected = { { SessionTestHelper::canonical(file), 2 } };
    QCOMPARE(SessionTestHelper::getStored(fixture.context.get(), fixture.window), expected);

    tab->getView()->goToPage(2);
    QTRY_COMPARE(tab->getView()->getDisplayedPageIndex(), pdf::PDFInteger(2));
    pdf::PDFAppSessionEnd::storeSessionState();
    QCOMPARE(SessionTestHelper::getStored(fixture.context.get(), fixture.window), SessionTestHelper::Documents({ { expected.front().path, 3 } }));
    QVERIFY(!fixture.window->getSessionRecorder()->isClosed());
    QVERIFY(fixture.context->getSessions().getSessions().empty());
}

void AppSessionTest::recorderDatabase()
{
    // The settings cannot be opened (the database is in the memory); Try Again opens the file: the documents of
    // the window are stored into it, although nothing has changed in the window
    QTemporaryDir directory;
    const QString folder = directory.filePath(QStringLiteral("settings"));
    QFile blocker(folder);
    QVERIFY(blocker.open(QIODevice::WriteOnly) && blocker.write("x") == 1);
    blocker.close();
    const QString database = folder + QStringLiteral("/sessions.db");
    const QString file = pdftest::AppDocumentSamples::simple(directory.path(), QStringLiteral("a.pdf"), 3);

    pdf::PDFAppContext context(pdf::PDFAppCommandLine::parse({ QStringLiteral("PDF4QT") }, QDir::currentPath()));
    context.setScannerBackend(TestScannerBackend::createEmpty());
    context.open(SessionTestHelper::createOptions(database));
    QCOMPARE(context.getDatabase()->getState().mode, pdf::PDFDatabaseStorageMode::MemoryFallback);
    {
        auto window = std::make_unique<pdf::PDFAppMainWindow>(&context);
        window->show();
        window->openDocuments(QStringList({ file }), 2);
        QVERIFY(SessionTestHelper::waitReady(window.get(), 1));
        const SessionTestHelper::Documents expected = { { SessionTestHelper::canonical(file), 2 } };
        QTRY_COMPARE(SessionTestHelper::getStored(&context, window.get()), expected);
        QTRY_VERIFY(!window->getSessionRecorder()->isScheduled());

        QVERIFY(QFile::remove(folder) && QDir().mkpath(folder));
        QVERIFY(context.getDatabase()->retryOpen());
        QCOMPARE(SessionTestHelper::getStored(&context, window.get()), SessionTestHelper::Documents());
        QTRY_COMPARE(SessionTestHelper::getStored(&context, window.get()), expected);
    }
    pdf::PDFDeferredDeletion::flush();
}

void AppSessionTest::windowDeleted()
{
    // Two windows of one process; a window deleted without a close (the application quits) has its session too
    pdftest::AppDocumentFixture fixture;
    const QString a = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 3);
    const QString b = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("b.pdf"), 3);
    QVERIFY(fixture.open(a, 2));
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));

    QPointer<pdf::PDFAppMainWindow> other = new pdf::PDFAppMainWindow(fixture.context.get());
    other->show();
    other->openDocuments(QStringList({ b }), 3);
    QVERIFY(SessionTestHelper::waitReady(other, 1));
    pdftest::AppDocumentFixture::deleteNow(other.data());
    pdf::PDFDeferredDeletion::flush();
    const std::vector<pdf::PDFSession> sessions = fixture.context->getSessions().getSessions();
    QCOMPARE(sessions.size(), size_t(1));
    QCOMPARE(sessions.front().documents, SessionTestHelper::Documents({ { SessionTestHelper::canonical(b), 3 } }));

    QVERIFY(fixture.window->close());
    QCOMPARE(fixture.context->getSessions().getSessions().size(), size_t(2));
    QCOMPARE(fixture.context->getSessions().getSessions().front().documents, SessionTestHelper::Documents({ { SessionTestHelper::canonical(a), 2 } }));
}

void AppSessionTest::restoreMissingFile()
{
    // A disconnected disk: the session keeps the documents, which could not be opened, and offers them again
    pdftest::AppDocumentFixture fixture;
    const QString disk = fixture.path(QStringLiteral("disk"));
    QVERIFY(QDir().mkpath(disk));
    const QString local = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("local.pdf"), 2);
    const QString away = pdftest::AppDocumentSamples::simple(disk, QStringLiteral("away.pdf"), 2);
    const QString damaged = fixture.path(QStringLiteral("damaged.pdf"));
    QFile file(damaged);
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write("%PDF-1.7\nnothing") > 0);
    file.close();
    const QString awayPath = SessionTestHelper::canonical(away);
    const QString damagedPath = SessionTestHelper::canonical(damaged);
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), { { SessionTestHelper::canonical(local), 1 }, { awayPath, 2 }, { damagedPath, 1 } }).isError());
    const qint64 id = pdftest::TestSessions::getLast(fixture.context->getSessions())->id;
    QVERIFY(QDir().rename(disk, disk + QStringLiteral("-off")));

    pdf::PDFAppOpenPage* page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    QVERIFY(page);
    page->getSessionRow()->getRestoreButton()->click();
    // Nothing is lost before the documents are shown
    QCOMPARE(fixture.context->getSessions().getSession(id)->documentCount, 3);
    QTRY_COMPARE(fixture.context->getSessions().getSession(id)->documentCount, 2);
    const SessionTestHelper::Documents rest = { { awayPath, 2 }, { damagedPath, 1 } };
    QCOMPARE(fixture.context->getSessions().getSession(id)->documents, rest);
    QTest::qWait(pdf::PDFAppSessionRecorder::STORE_DELAY + 300);
    QCOMPARE(fixture.context->getSessions().getSession(id)->documents, rest);
    fixture.closeMessageBoxes();

    // The disk is back
    QVERIFY(QDir().rename(disk + QStringLiteral("-off"), disk));
    page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    QCOMPARE(page->getSessionList()->getSessionCount(), 1);
    page->restoreSession(id);
    QTRY_COMPARE(fixture.context->getSessions().getSession(id)->documents, SessionTestHelper::Documents({ { damagedPath, 1 } }));
    fixture.closeMessageBoxes();
}

void AppSessionTest::restorePassword()
{
    // A document, whose password was not entered, is not open: it stays in the session (and it is a
    // document of the window meanwhile)
    pdftest::AppDocumentFixture fixture;
    const QString protectedFile = pdftest::AppDocumentSamples::userPassword(fixture.folder());
    QVERIFY(!protectedFile.isEmpty());
    const QString path = SessionTestHelper::canonical(protectedFile);
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), { { path, 4 } }).isError());
    pdf::PDFAppOpenPage* page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    page->restoreSession(pdftest::TestSessions::getLast(fixture.context->getSessions())->id);
    QTRY_COMPARE(fixture.window->getDocumentTabs().size(), qsizetype(1));
    QTRY_COMPARE(fixture.window->getDocumentTabs().front()->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired);
    fixture.window->getSessionRecorder()->store();
    QCOMPARE(fixture.context->getSessions().getSessions().size(), size_t(1));

    // The page, at which it would open, is not lost
    const SessionTestHelper::Documents stored = SessionTestHelper::getStored(fixture.context.get(), fixture.window);
    QCOMPARE(stored.size(), size_t(1));
    QCOMPARE(stored.front().path, path);
    QCOMPARE(stored.front().page, 4);
    QVERIFY(fixture.window->closeTab(fixture.window->getDocumentTabs().front()));
    fixture.window->getSessionRecorder()->store();
    QCOMPARE(fixture.context->getSessions().getSessions().size(), size_t(1));
    QVERIFY(SessionTestHelper::getStored(fixture.context.get(), fixture.window).empty());
}

void AppSessionTest::restoreClosedAtOnce()
{
    // A document shown and closed before the next store was opened: it leaves the session. A document,
    // which is open already, does so as well.
    pdftest::AppDocumentFixture fixture;
    const QString a = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 2);
    const QString b = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("b.pdf"), 2);
    QVERIFY(fixture.open(b));
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    fixture.window->getSessionRecorder()->store();
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), { { SessionTestHelper::canonical(a), 1 }, { SessionTestHelper::canonical(b), 1 } }).isError());
    pdf::PDFAppOpenPage* page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    page->restoreSession(pdftest::TestSessions::getLast(fixture.context->getSessions())->id);
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 2));
    for (pdf::PDFAppDocumentTab* tab : fixture.window->getDocumentTabs())
    {
        QVERIFY(fixture.window->closeTab(tab));
    }
    fixture.window->getSessionRecorder()->store();
    QVERIFY(fixture.context->getSessions().getSessions().empty());
}

void AppSessionTest::lastPages()
{
    // A workspace opens a document at its last read page of the history; the stored page is for a
    // document, which the history does not know; an open document does not move
    pdftest::AppDocumentFixture fixture;
    const QString read = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("read.pdf"), 9);
    const QString unknown = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("unknown.pdf"), 9);
    const QString opened = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("opened.pdf"), 9);
    const QString begun = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("begun.pdf"), 9);
    QVERIFY(fixture.open(opened, 7));
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    QTRY_COMPARE(fixture.currentDocumentTab()->getView()->getDisplayedPageIndex(), pdf::PDFInteger(6));
    SessionTestHelper::record(fixture.context.get(), read, 1000, 5, 9);
    SessionTestHelper::record(fixture.context.get(), begun, 1000, 1, 9);

    qint64 id = 0;
    QVERIFY(!fixture.context->getWorkspaces().saveWorkspace(QStringLiteral("Pages"), { { SessionTestHelper::canonical(read), 2 }, { SessionTestHelper::canonical(unknown), 3 },
                                                                                          { SessionTestHelper::canonical(opened), 4 }, { SessionTestHelper::canonical(begun), 6 } }, false, &id).isError());
    pdf::PDFAppOpenPage* page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    page->openWorkspace(id);
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 4));
    const std::pair<QString, int> expected[] = { { read, 5 }, { unknown, 3 }, { opened, 7 }, { begun, 1 } };
    for (const auto& [file, pageNumber] : expected)
    {
        for (pdf::PDFAppDocumentTab* tab : fixture.window->getDocumentTabs())
        {
            if (QFileInfo(tab->getDocument()->getFilePath()) == QFileInfo(file))
            {
                QTRY_COMPARE(tab->getView()->getDisplayedPageIndex(), pdf::PDFInteger(pageNumber - 1));
            }
        }
    }
}

void AppSessionTest::lastPagesOverLimit()
{
    // Recent is full with four files: each restored document pushes the next one out before it is
    // opened. The last pages are still those of the history before the restore.
    pdftest::AppDocumentFixture fixture;
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::recentMaxFiles(), 4).isError());
    const QString unknown = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("unknown.pdf"), 9);
    SessionTestHelper::Documents documents = { { SessionTestHelper::canonical(unknown), 2 } };
    for (int i = 0; i < 4; ++i)
    {
        const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("doc%1.pdf").arg(i), 9);
        documents.push_back({ SessionTestHelper::canonical(file), 2 });
        SessionTestHelper::record(fixture.context.get(), file, 1000 + i, 5 + i, 9);
    }
    QCOMPARE(fixture.context->getRecent().getFileCount(), 4);
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), documents).isError());

    pdf::PDFAppOpenPage* page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    QVERIFY(page);
    page->restoreSession(pdftest::TestSessions::getLast(fixture.context->getSessions())->id);
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 5));
    QTRY_COMPARE(fixture.window->getDocumentTabs()[0]->getView()->getDisplayedPageIndex(), pdf::PDFInteger(1));
    for (int i = 0; i < 4; ++i)
    {
        QTRY_COMPARE(fixture.window->getDocumentTabs()[i + 1]->getView()->getDisplayedPageIndex(), pdf::PDFInteger(4 + i));
    }
}

void AppSessionTest::bandCards()
{
    // The cards follow the data: nothing, a document in progress, a session, workspaces
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    QVERIFY(home);
    pdf::PDFAppContinueBand* band = home->getContinueBand();
    QVERIFY(!band->isVisible());
    QCOMPARE(home->findChild<QWidget*>(QStringLiteral("quickActions"))->y(), 0);

    // A finished document and one without a page are not continued
    const QString finished = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("finished.pdf"), 3);
    const QString fresh = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("fresh.pdf"), 3);
    SessionTestHelper::record(fixture.context.get(), finished, 1000, 3, 3, true);
    SessionTestHelper::record(fixture.context.get(), fresh, 1100);
    SessionTestHelper::waitIdle(fixture);
    QVERIFY(!band->isVisible());

    // Only the last read document: the card has two columns, no link
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Report.pdf"), 24);
    pdf::PDFAppHomeFormat::setCurrentTimeOverride(QDateTime(QDate(2026, 9, 20), QTime(12, 0)).toMSecsSinceEpoch());
    SessionTestHelper::record(fixture.context.get(), file, QDateTime(QDate(2026, 9, 20), QTime(10, 24)).toMSecsSinceEpoch(), 12, 24);
    SessionTestHelper::waitIdle(fixture);
    QCOMPARE(SessionTestHelper::getCards(band), QStringList({ QStringLiteral("reading") }));
    QVERIFY(band->getReadingCard()->width() < band->width() / 2);
    QCOMPARE(band->height(), 19 + 8 + 102);
    QVERIFY(!band->getWorkspacesLink()->isVisible());
    const pdf::PDFAppContinueReadingCard* reading = band->getReadingCard();
    QCOMPARE(reading->getName(), QStringLiteral("Report.pdf"));
    QCOMPARE(reading->getMeta(), QDir::toNativeSeparators(SessionTestHelper::canonical(fixture.folder())) + QStringLiteral(" · Today 10:24"));
    QCOMPARE(reading->getProgressText(), QStringLiteral("Page 12 of 24"));
    QCOMPARE(reading->getPercentText(), QStringLiteral("50 %"));
    QTRY_VERIFY(!reading->getPixmap().isNull());
    QCOMPARE(SessionTestHelper::accessibleName(reading->getContinueButton()), QStringLiteral("Continue reading Report.pdf, Page 12 of 24"));

    // A session of one document is no card; of ten documents it is
    pdf::PDFSessionRepository sessions = fixture.context->getSessions();
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("one"), 1), QDateTime(QDate(2026, 9, 19), QTime(20, 0)).toMSecsSinceEpoch()).isError());
    SessionTestHelper::waitIdle(fixture);
    QCOMPARE(SessionTestHelper::getCards(band), QStringList({ QStringLiteral("reading") }));
    QVERIFY(!pdftest::TestSessions::close(sessions, SessionTestHelper::createDocuments(QStringLiteral("ten"), 10), QDateTime(QDate(2026, 9, 19), QTime(21, 9)).toMSecsSinceEpoch()).isError());
    SessionTestHelper::waitIdle(fixture);
    QCOMPARE(SessionTestHelper::getCards(band), QStringList({ QStringLiteral("reading"), QStringLiteral("session") }));
    QCOMPARE(band->getSessionCard()->getDocumentsText(), QStringLiteral("10 documents"));
    QCOMPARE(band->getSessionCard()->getTimeText(), QStringLiteral("Yesterday 21:09"));
    QCOMPARE(SessionTestHelper::accessibleName(band->getSessionCard()->getRestoreButton()), QStringLiteral("Restore last session, 10 documents, Yesterday 21:09"));

    // The two last used workspaces of three; the link has all of them
    pdf::PDFWorkspaceRepository workspaces = fixture.context->getWorkspaces();
    const char* names[] = { "Contracts", "Invoices", "Thesis" };
    for (int i = 0; i < 3; ++i)
    {
        workspaces.setCurrentTime(QDateTime(QDate(2026, 9, 16 + i), QTime(16, 15)).toMSecsSinceEpoch());
        QVERIFY(!workspaces.saveWorkspace(QString::fromLatin1(names[i]), SessionTestHelper::createDocuments(QStringLiteral("w"), 2 + i), false).isError());
    }
    workspaces.setCurrentTime(QDateTime(QDate(2026, 9, 19), QTime(16, 15)).toMSecsSinceEpoch());
    QVERIFY(!workspaces.markOpened(workspaces.findWorkspace(QStringLiteral("Contracts"))->id).isError());
    SessionTestHelper::waitIdle(fixture);
    QCOMPARE(SessionTestHelper::getCards(band), QStringList({ QStringLiteral("reading"), QStringLiteral("session"), QStringLiteral("Contracts"), QStringLiteral("Thesis") }));
    QCOMPARE(band->getWorkspaceCards()[0]->getDocumentsText(), QStringLiteral("2 documents"));
    QCOMPARE(band->getWorkspaceCards()[0]->getTimeText(), QStringLiteral("Yesterday 16:15"));
    QCOMPARE(band->getWorkspaceCards()[1]->getTimeText(), QStringLiteral("Sep 18, 2026"));
    QCOMPARE(SessionTestHelper::accessibleName(band->getWorkspaceCards()[0]), QStringLiteral("Open workspace Contracts, 2 documents, Yesterday 16:15"));
    QVERIFY(band->getWorkspacesLink()->isVisible());

    // The times follow the clock without a read of the database
    const int refreshCount = home->getRefreshCount();
    pdf::PDFAppHomeFormat::setCurrentTimeOverride(QDateTime(QDate(2026, 9, 21), QTime(12, 0)).toMSecsSinceEpoch());
    Q_EMIT home->getMinuteSubscription()->minuteChanged(pdf::PDFAppHomeFormat::getCurrentTime());
    QCOMPARE(band->getSessionCard()->getTimeText(), QStringLiteral("Sep 19, 2026"));
    QCOMPARE(band->getWorkspaceCards()[0]->getTimeText(), QStringLiteral("Sep 19, 2026"));
    QVERIFY(reading->getMeta().endsWith(QStringLiteral(" · Yesterday 10:24")));
    QCOMPARE(home->getRefreshCount(), refreshCount);

    // The workspaces go: the link too
    for (const pdf::PDFWorkspace& workspace : workspaces.getWorkspaces())
    {
        QVERIFY(!workspaces.deleteWorkspace(workspace.id).isError());
    }
    SessionTestHelper::waitIdle(fixture);
    QCOMPARE(SessionTestHelper::getCards(band), QStringList({ QStringLiteral("reading"), QStringLiteral("session") }));
    QVERIFY(!band->getWorkspacesLink()->isVisible());
}

void AppSessionTest::bandReading()
{
    // Home and Recent offer the same document: the last one in progress, which exists and is not open
    pdftest::AppDocumentFixture fixture;
    QStringList files;
    for (int i = 0; i < 4; ++i)
    {
        files << pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("r%1.pdf").arg(i), 9);
        SessionTestHelper::record(fixture.context.get(), files.back(), 1000 - i, 3 + i, 9);
    }
    const auto getOffered = [&fixture]()
    {
        QStringList names;
        pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
        names << (home->getContinueBand()->getReadingCard()->isVisible() ? home->getContinueBand()->getReadingCard()->getName() : QString());
        pdf::PDFAppRecentPage* recent = SessionTestHelper::showPage<pdf::PDFAppRecentPage>(fixture, pdf::PDFAppRoutes::recent());
        names << (recent->getContinueSection()->isVisible() ? recent->getContinueCard()->getName() : QString());
        return names;
    };
    QCOMPARE(getOffered(), QStringList({ QStringLiteral("r0.pdf"), QStringLiteral("r0.pdf") }));

    // A missing file is skipped
    QVERIFY(QFile::remove(files[0]));
    QCOMPARE(getOffered(), QStringList({ QStringLiteral("r1.pdf"), QStringLiteral("r1.pdf") }));

    // Continue reading opens the document at its page; the next one in progress is offered then
    pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    home->getContinueBand()->getReadingCard()->getContinueButton()->click();
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    QTRY_COMPARE(fixture.window->getDocumentTabs().front()->getView()->getDisplayedPageIndex(), pdf::PDFInteger(3));
    QCOMPARE(getOffered(), QStringList({ QStringLiteral("r2.pdf"), QStringLiteral("r2.pdf") }));

    // The document closed: it is the last read one again
    QVERIFY(fixture.window->closeTab(fixture.window->getDocumentTabs().front()));
    QCOMPARE(getOffered(), QStringList({ QStringLiteral("r1.pdf"), QStringLiteral("r1.pdf") }));

    // A file on the network is offered without a question to its server
    const QString network = QStringLiteral("//198.51.100.7/share/n.pdf");
    QVERIFY(!fixture.context->getDatabase()->getConnection()->execute(QStringLiteral("INSERT INTO recent_file(path, name, folder, last_opened, page_count, last_page) VALUES ('%1', 'n.pdf', '//198.51.100.7/share', 9999999999999, 9, 4)").arg(network).toUtf8().constData()).isError());
    QCOMPARE(getOffered(), QStringList({ QStringLiteral("n.pdf"), QStringLiteral("n.pdf") }));
    home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    QVERIFY(home->isNetworkPath(network));
    QVERIFY(home->getContinueBand()->getReadingCard()->getPixmap().isNull());
}

void AppSessionTest::bandReadingStays()
{
    // The last read file is gone, the one before it is offered. When Home is shown again, the files are asked
    // again: the card stays meanwhile, Quick Actions do not jump.
    pdftest::AppDocumentFixture fixture;
    for (int i = 0; i < 2; ++i)
    {
        SessionTestHelper::record(fixture.context.get(), pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("r%1.pdf").arg(i), 9), 1000 - i, 3 + i, 9);
    }
    QVERIFY(QFile::remove(fixture.path(QStringLiteral("r0.pdf"))));
    pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    const pdf::PDFAppContinueReadingCard* card = home->getContinueBand()->getReadingCard();
    QVERIFY(card->isVisible());
    QCOMPARE(card->getName(), QStringLiteral("r1.pdf"));

    QVERIFY(fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("other.pdf"), 1)));
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    QVERIFY(!home->isVisible());
    const int refreshCount = home->getRefreshCount();
    fixture.window->activateTab(fixture.window->getHomeTab());
    QVERIFY(home->isVisible());
    QCOMPARE(home->getRefreshCount(), refreshCount + 1);
    QVERIFY(card->isVisible());
    QCOMPARE(card->getName(), QStringLiteral("r1.pdf"));

    // It is gone too meanwhile: the card stays only until the answer
    SessionTestHelper::waitIdle(fixture);
    QVERIFY(card->isVisible());
    QVERIFY(QFile::remove(fixture.path(QStringLiteral("r1.pdf"))));
    fixture.window->activateTab(fixture.window->getDocumentTabs().front());
    fixture.window->activateTab(fixture.window->getHomeTab());
    SessionTestHelper::waitIdle(fixture);
    QVERIFY(!card->isVisible());
}

void AppSessionTest::bandSessions()
{
    // Restore of the card and of the menu of the older sessions
    pdftest::AppDocumentFixture fixture;
    QStringList files;
    for (int i = 0; i < 6; ++i)
    {
        files << pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("s%1.pdf").arg(i), 2);
    }
    const auto path = [&files](int index) { return pdf::PDFWorkspaceDocument{ SessionTestHelper::canonical(files[index]), 1 }; };
    const qint64 now = QDateTime(QDate(2026, 9, 20), QTime(12, 0)).toMSecsSinceEpoch();
    pdf::PDFAppHomeFormat::setCurrentTimeOverride(now);
    pdf::PDFSessionRepository sessions = fixture.context->getSessions();
    QVERIFY(!pdftest::TestSessions::close(sessions, { path(0), path(1) }, QDateTime(QDate(2026, 9, 16), QTime(9, 0)).toMSecsSinceEpoch()).isError());
    QVERIFY(!pdftest::TestSessions::close(sessions, { path(2) }, QDateTime(QDate(2026, 9, 18), QTime(9, 0)).toMSecsSinceEpoch()).isError());
    pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    pdf::PDFAppLastSessionCard* card = home->getContinueBand()->getSessionCard();

    // The newest session has one document: the last one of more documents is the card; nothing older
    QVERIFY(card->isVisible());
    QCOMPARE(card->getDocumentsText(), QStringLiteral("2 documents"));
    QVERIFY(!card->getMenuButton()->isVisible());

    QVERIFY(!pdftest::TestSessions::close(sessions, { path(3), path(4), path(5) }, QDateTime(QDate(2026, 9, 19), QTime(21, 9)).toMSecsSinceEpoch()).isError());
    SessionTestHelper::waitIdle(fixture);
    QCOMPARE(card->getDocumentsText(), QStringLiteral("3 documents"));
    QVERIFY(card->getMenuButton()->isVisible());
    QCOMPARE(SessionTestHelper::accessibleName(card->getMenuButton()), QStringLiteral("Older sessions"));
    QCOMPARE(card->getMenu()->actions().size(), qsizetype(2));
    QCOMPARE(card->getMenu()->actions()[0]->text(), QStringLiteral("Restore 1 document, Sep 18, 2026"));
    QCOMPARE(card->getMenu()->actions()[1]->text(), QStringLiteral("Restore 2 documents, Sep 16, 2026"));

    // An older session from the menu
    card->getMenu()->actions()[1]->trigger();
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 2));
    QTRY_COMPARE(sessions.getSessions().size(), size_t(2));
    QCOMPARE(sessions.getSessions()[0].documentCount, 3);

    // The last one by the button of the card
    home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    card = home->getContinueBand()->getSessionCard();
    QCOMPARE(card->getMenu()->actions().size(), qsizetype(1));
    card->getRestoreButton()->click();
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 5));
    QTRY_COMPARE(sessions.getSessions().size(), size_t(1));

    // The rest is a session of one document: no card. Restored by another instance meanwhile: nothing
    home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    QVERIFY(!home->getContinueBand()->getSessionCard()->isVisible());
    home->restoreSession(987654);
    pdftest::AppDocumentFixture::settle();
    QCOMPARE(fixture.window->getDocumentTabs().size(), qsizetype(5));
}

void AppSessionTest::bandWidths_data()
{
    // The cards of the band on the columns of the tiles (at least 200 px and the gap 10): the reading card
    // has two columns and stays always, the others leave from the end
    QTest::addColumn<int>("windowWidth");
    QTest::addColumn<bool>("hasReading");
    QTest::addColumn<QStringList>("cards");
    QTest::addColumn<QList<int>>("columns");    // The first column and the number of the columns of each card
    QTest::addColumn<int>("columnCount");
    const QString reading = QStringLiteral("reading");
    const QString session = QStringLiteral("session");
    const QString first = QStringLiteral("Thesis");
    const QString second = QStringLiteral("Invoices");
    QTest::newRow("1440") << 1440 << true << QStringList({ reading, session, first, second }) << QList<int>({ 0, 2, 2, 1, 3, 1, 4, 1 }) << 5;
    QTest::newRow("1150: four columns") << 1150 << true << QStringList({ reading, session, first }) << QList<int>({ 0, 2, 2, 1, 3, 1 }) << 4;
    QTest::newRow("960: three columns") << 960 << true << QStringList({ reading, session }) << QList<int>({ 0, 2, 2, 1 }) << 3;
    QTest::newRow("720: two columns") << 720 << true << QStringList({ reading }) << QList<int>({ 0, 2 }) << 2;
    QTest::newRow("1440 without reading") << 1440 << false << QStringList({ session, first, second }) << QList<int>({ 0, 1, 1, 1, 2, 1 }) << 5;
    QTest::newRow("720 without reading") << 720 << false << QStringList({ session, first }) << QList<int>({ 0, 1, 1, 1 }) << 2;
}

void AppSessionTest::bandWidths()
{
    QFETCH(int, windowWidth);
    QFETCH(bool, hasReading);
    QFETCH(QStringList, cards);
    QFETCH(QList<int>, columns);
    QFETCH(int, columnCount);

    pdftest::AppDocumentFixture fixture(QSize(windowWidth, 960));
    if (hasReading)
    {
        SessionTestHelper::record(fixture.context.get(), pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 9), 1000, 3, 9);
    }
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), SessionTestHelper::createDocuments(QStringLiteral("s"), 3)).isError());
    pdf::PDFWorkspaceRepository workspaces = fixture.context->getWorkspaces();
    workspaces.setCurrentTime(1000);
    QVERIFY(!workspaces.saveWorkspace(QStringLiteral("Invoices"), SessionTestHelper::createDocuments(QStringLiteral("i"), 3), false).isError());
    workspaces.setCurrentTime(2000);
    QVERIFY(!workspaces.saveWorkspace(QStringLiteral("Thesis"), SessionTestHelper::createDocuments(QStringLiteral("t"), 3), false).isError());

    for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
    {
        QGuiApplication::setLayoutDirection(direction);
        pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
        pdf::PDFAppContinueBand* band = home->getContinueBand();
        QCOMPARE(SessionTestHelper::getCards(band), cards);

        // The same left and right edges as the tiles of the columns
        const QList<pdf::PDFQuickActionTile*> tiles = home->getQuickActionTiles();
        QCOMPARE(tiles[columnCount]->x(), tiles[0]->x());
        QList<QWidget*> widgets = { band->getReadingCard(), band->getSessionCard(), band->getWorkspaceCards()[0], band->getWorkspaceCards()[1] };
        widgets.removeIf([](const QWidget* widget) { return !widget->isVisible(); });
        const auto edges = [home](const QWidget* widget) { const int left = widget->mapTo(home, QPoint()).x(); return std::pair<int, int>(left, left + widget->width()); };
        for (int i = 0; i < widgets.size(); ++i)
        {
            const auto first = edges(tiles[columns[2 * i]]);
            const auto last = edges(tiles[columns[2 * i] + columns[2 * i + 1] - 1]);
            QCOMPARE(edges(widgets[i]), (std::pair<int, int>(qMin(first.first, last.first), qMax(first.second, last.second))));
            QCOMPARE(widgets[i]->height(), 102);
        }
        QCOMPARE(band->height(), 19 + 8 + 102);

        // The link to all workspaces stays, when their cards have left
        QVERIFY(band->getWorkspacesLink()->isVisible());
        SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    }
}

void AppSessionTest::bandKeyboard()
{
    // Tab goes through the band in its order, Space activates a card
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 9);
    SessionTestHelper::record(fixture.context.get(), file, 1000, 3, 9);
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), SessionTestHelper::createDocuments(QStringLiteral("old"), 2), 500).isError());
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), SessionTestHelper::createDocuments(QStringLiteral("s"), 3), 1000).isError());
    qint64 id = 0;
    QVERIFY(!fixture.context->getWorkspaces().saveWorkspace(QStringLiteral("Taxes"), { { SessionTestHelper::canonical(file), 3 } }, false, &id).isError());
    pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    pdf::PDFAppContinueBand* band = home->getContinueBand();
    fixture.window->activateWindow();
    band->getWorkspacesLink()->setFocus(Qt::TabFocusReason);
    QTRY_COMPARE(QApplication::focusWidget(), band->getWorkspacesLink());
    const QList<QWidget*> order = { band->getReadingCard()->getContinueButton(), band->getSessionCard()->getMenuButton(), band->getSessionCard()->getRestoreButton(), band->getWorkspaceCards()[0],
                                    home->getQuickActionTiles()[0] };
    for (QWidget* widget : order)
    {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), widget);
    }

    band->getWorkspaceCards()[0]->setFocus(Qt::TabFocusReason);
    QTest::keyClick(band->getWorkspaceCards()[0], Qt::Key_Space);
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 1));
    QVERIFY(fixture.context->getWorkspaces().getWorkspace(id)->opened > 0);
}

void AppSessionTest::bandLook_data()
{
    QTest::addColumn<bool>("isDark");
    QTest::addColumn<bool>("isRightToLeft");
    QTest::addColumn<qreal>("ratio");
    QTest::newRow("light") << false << false << 1.0;
    QTest::newRow("dark") << true << false << 1.0;
    QTest::newRow("dark rtl 200 %") << true << true << 2.0;
    QTest::newRow("light 200 %") << false << false << 2.0;
}

void AppSessionTest::bandLook()
{
    // Colors only of the theme: no pixel of the leak color, the surfaces of the cards of the design
    QFETCH(bool, isDark);
    QFETCH(bool, isRightToLeft);
    QFETCH(qreal, ratio);
    QGuiApplication::setLayoutDirection(isRightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
    pdftest::AppDocumentFixture fixture;
    pdf::PDFThemeManager::getInstance()->setScheme(isDark ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
    SessionTestHelper::record(fixture.context.get(), pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 9), 1000, 3, 9);
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), SessionTestHelper::createDocuments(QStringLiteral("old"), 2), 500).isError());
    QVERIFY(!pdftest::TestSessions::close(fixture.context->getSessions(), SessionTestHelper::createDocuments(QStringLiteral("s"), 3), 1000).isError());
    QVERIFY(!fixture.context->getWorkspaces().saveWorkspace(QStringLiteral("Taxes"), SessionTestHelper::createDocuments(QStringLiteral("t"), 3), false).isError());
    pdf::PDFAppHomePage* home = SessionTestHelper::showPage<pdf::PDFAppHomePage>(fixture, pdf::PDFAppRoutes::home());
    pdf::PDFAppContinueBand* band = home->getContinueBand();

    const QImage image = SessionTestHelper::render(band, ratio);
    QCOMPARE(SessionTestHelper::countLeakPixels(image), 0);
    const std::pair<QWidget*, pdf::PDFThemeColors::Color> cards[] = { { band->getReadingCard(), pdf::PDFThemeColors::AccentBlueBg }, { band->getSessionCard(), pdf::PDFThemeColors::BgSurface },
                                                                      { band->getWorkspaceCards()[0], pdf::PDFThemeColors::BgSurface } };
    for (const auto& [card, color] : cards)
    {
        const QPoint point = card->mapTo(band, QPoint(card->width() / 2, 6));
        QCOMPARE(image.pixelColor(point * ratio).name(), pdf::PDFStylePainter::color(color).name());
    }

    // The badge is at the leading side, the chevron at the trailing one
    QWidget* card = band->getWorkspaceCards()[0];
    const QColor badge = pdf::PDFStylePainter::color(pdf::PDFThemeColors::AccentVioletBg);
    const int leading = isRightToLeft ? card->width() - 15 - 3 : 15 + 3;
    QCOMPARE(image.pixelColor(card->mapTo(band, QPoint(leading, 14 + 16)) * ratio).name(), badge.name());
}

void AppSessionTest::sessionsOfPages()
{
    // Open and Recent show the three sessions in the same way, each with its Restore
    pdftest::AppDocumentFixture fixture;
    const qint64 now = QDateTime(QDate(2026, 9, 20), QTime(12, 0)).toMSecsSinceEpoch();
    pdf::PDFAppHomeFormat::setCurrentTimeOverride(now);
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 9);
    pdf::PDFSessionRepository sessions = fixture.context->getSessions();
    for (int i = 0; i < 3; ++i)
    {
        SessionTestHelper::Documents documents = SessionTestHelper::createDocuments(QStringLiteral("s%1").arg(i), i);
        documents.push_back({ SessionTestHelper::canonical(file), 1 });
        QVERIFY(!pdftest::TestSessions::close(sessions, documents, QDateTime(QDate(2026, 9, 17 + i), QTime(21, 9)).toMSecsSinceEpoch()).isError());
    }

    pdf::PDFAppOpenPage* open = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    const QStringList metas = { QStringLiteral("3 documents · Yesterday 21:09"), QStringLiteral("2 documents · Sep 18, 2026"), QStringLiteral("1 document · Sep 17, 2026") };
    const auto check = [&metas](const pdf::PDFAppSessionList* list)
    {
        QCOMPARE(list->getSessionCount(), 3);
        for (int i = 0; i < 3; ++i)
        {
            QVERIFY(list->getRow(i)->isVisible());
            QCOMPARE(list->getRow(i)->getMeta(), metas[i]);
            QCOMPARE(SessionTestHelper::accessibleName(list->getRow(i)->getRestoreButton()), (i == 0 ? QStringLiteral("Restore last session, ") : QStringLiteral("Restore older session, ")) + metas[i]);
        }
    };
    check(open->getSessionList());
    pdf::PDFAppRecentPage* recent = SessionTestHelper::showPage<pdf::PDFAppRecentPage>(fixture, pdf::PDFAppRoutes::recent());
    check(recent->getSessionList());

    // Restore of the last row restores this session, not the last one
    const qint64 newest = sessions.getSessions()[0].id;
    recent->getSessionList()->getRow(2)->getRestoreButton()->click();
    QTRY_COMPARE(sessions.getSessions().size(), size_t(2));
    QCOMPARE(sessions.getSessions()[0].id, newest);
    QCOMPARE(sessions.getSessions()[0].documentCount, 3);
}

void AppSessionTest::updateWorkspace()
{
    // Update...: the documents of the workspace are checked, also the missing ones, the others not;
    // an open document has its present page. No question about replacing.
    pdftest::AppDocumentFixture fixture;
    const QString member = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("member.pdf"), 9);
    const QString other = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("other.pdf"), 9);
    const QString closed = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("closed.pdf"), 9);
    const pdf::PDFWorkspaceDocument missing{ SessionTestHelper::canonical(fixture.folder()) + QStringLiteral("/away/missing.pdf"), 8 };
    qint64 id = 0;
    QVERIFY(!fixture.context->getWorkspaces().saveWorkspace(QStringLiteral("Project"), { missing, { SessionTestHelper::canonical(member), 2 }, { SessionTestHelper::canonical(closed), 4 } }, false, &id).isError());
    QVERIFY(fixture.open(other, 3));
    QVERIFY(fixture.open(member, 6));
    QVERIFY(SessionTestHelper::waitReady(fixture.window, 2));
    QTRY_COMPARE(fixture.currentDocumentTab()->getView()->getDisplayedPageIndex(), pdf::PDFInteger(5));

    pdf::PDFAppOpenPage* page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    QAction* action = nullptr;
    for (QAction* menuAction : page->getWorkspaceRows()[0]->getMenu()->actions())
    {
        action = menuAction->text() == QStringLiteral("Update…") ? menuAction : action;
    }
    QVERIFY(action);
    action->trigger();
    pdftest::AppDocumentFixture::settle();
    QPointer<pdf::PDFAppSaveWorkspaceDialog> dialog = qobject_cast<pdf::PDFAppSaveWorkspaceDialog*>(page->getDialog());
    QVERIFY(dialog);
    QVERIFY(dialog->isUpdate());
    QCOMPARE(SessionTestHelper::accessibleName(dialog), QStringLiteral("Update workspace"));
    QCOMPARE(dialog->getNameField()->text(), QStringLiteral("Project"));
    QCOMPARE(dialog->getSaveButton()->text(), QStringLiteral("Update"));
    QVERIFY(dialog->getSaveButton()->isEnabled());
    QCOMPARE(dialog->getSelectionText(), QStringLiteral("3 of 4 selected"));
    const pdf::PDFWorkspaceDocument expectedMember{ SessionTestHelper::canonical(member), 6 };
    const pdf::PDFWorkspaceDocument expectedClosed{ SessionTestHelper::canonical(closed), 4 };
    QCOMPARE(dialog->getSelectedDocuments(), SessionTestHelper::Documents({ missing, expectedMember, expectedClosed }));

    // The other open document joins, the closed one leaves, a new name
    dialog->getDocumentCheckBoxes()[3]->click();
    dialog->getDocumentCheckBoxes()[2]->click();
    dialog->getNameField()->setText(QStringLiteral("Project 2"));
    QTest::keyClick(dialog->getNameField(), Qt::Key_Return);
    pdftest::AppDocumentFixture::settle();
    QVERIFY(!dialog);
    const pdf::PDFWorkspace workspace = *fixture.context->getWorkspaces().getWorkspace(id);
    QCOMPARE(workspace.name, QStringLiteral("Project 2"));
    QCOMPARE(workspace.documents, SessionTestHelper::Documents({ missing, expectedMember, { SessionTestHelper::canonical(other), 3 } }));
    QCOMPARE(fixture.context->getWorkspaces().getWorkspaces().size(), size_t(1));
}

void AppSessionTest::updateWorkspaceErrors()
{
    pdftest::AppDocumentFixture fixture;
    qint64 first = 0;
    qint64 second = 0;
    const SessionTestHelper::Documents documents = SessionTestHelper::createDocuments(QStringLiteral("w"), 2);
    QVERIFY(!fixture.context->getWorkspaces().saveWorkspace(QStringLiteral("First"), documents, false, &first).isError());
    QVERIFY(!fixture.context->getWorkspaces().saveWorkspace(QStringLiteral("Second"), { documents[1] }, false, &second).isError());
    pdf::PDFAppRecentPage* page = SessionTestHelper::showPage<pdf::PDFAppRecentPage>(fixture, pdf::PDFAppRoutes::recent());
    page->showUpdateWorkspaceDialog(first);
    QPointer<pdf::PDFAppSaveWorkspaceDialog> dialog = qobject_cast<pdf::PDFAppSaveWorkspaceDialog*>(page->getDialog());
    QVERIFY(dialog);

    // The name of another workspace is refused, it is never replaced
    dialog->getNameField()->setText(QStringLiteral("second"));
    dialog->getSaveButton()->click();
    pdftest::AppDocumentFixture::settle();
    QVERIFY(dialog);
    QCOMPARE(dialog->getErrorText(), QStringLiteral("A workspace named “second” already exists. Choose another name."));
    QVERIFY(!dialog->getReplaceButton()->isVisible());
    QVERIFY(dialog->getSaveButton()->isVisible());
    QCOMPARE(fixture.context->getWorkspaces().getWorkspace(second)->documentCount, 1);

    // Deleted in another window meanwhile
    dialog->getNameField()->setText(QStringLiteral("Third"));
    QVERIFY(!fixture.context->getWorkspaces().deleteWorkspace(first).isError());
    dialog->getSaveButton()->click();
    pdftest::AppDocumentFixture::settle();
    QVERIFY(dialog);
    QCOMPARE(dialog->getErrorText(), QStringLiteral("The workspace no longer exists. It may have been deleted in another PDF4QT window."));
    QVERIFY(!fixture.context->getWorkspaces().findWorkspace(QStringLiteral("Third")));
    dialog->reject();
}

void AppSessionTest::dialogFits_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("count");
    QTest::addColumn<bool>("isScrolled");
    QTest::newRow("smallest window, 40 documents") << QSize(720, 480) << 40 << true;
    QTest::newRow("1440 x 960, 40 documents") << QSize(1440, 960) << 40 << true;
    QTest::newRow("1440 x 960, 5 documents") << QSize(1440, 960) << 5 << false;

    // Higher than two thirds of the screen (800 px of the platform offscreen), lower than the window
    QTest::newRow("1440 x 960, 8 documents") << QSize(1440, 960) << 8 << false;
}

void AppSessionTest::dialogFits()
{
    // The card fits into the window (also at 200 %: the sizes are logical), its buttons are seen; the
    // list scrolls to its last document, the keyboard reaches it
    QFETCH(QSize, size);
    QFETCH(int, count);
    QFETCH(bool, isScrolled);
    pdf::PDFAppDocumentActions::setOpenDocumentsProvider([count](const QWidget*)
    {
        std::vector<pdf::PDFAppOpenDocument> documents;
        for (const pdf::PDFWorkspaceDocument& document : SessionTestHelper::createDocuments(QStringLiteral("many"), count))
        {
            pdf::PDFAppOpenDocument openDocument;
            openDocument.path = document.path;
            openDocument.page = document.page;
            documents.push_back(openDocument);
        }
        return documents;
    });
    pdftest::AppDocumentFixture fixture(size);
    pdf::PDFAppOpenPage* page = SessionTestHelper::showPage<pdf::PDFAppOpenPage>(fixture, pdf::PDFAppRoutes::open());
    page->showSaveWorkspaceDialog();
    pdftest::AppDocumentFixture::settle();
    pdf::PDFAppSaveWorkspaceDialog* dialog = qobject_cast<pdf::PDFAppSaveWorkspaceDialog*>(page->getDialog());
    QVERIFY(dialog && dialog->isVisible());

    const QRect window(fixture.window->mapToGlobal(QPoint()), fixture.window->size());
    const auto isSeen = [&window](const QWidget* widget) { return window.contains(QRect(widget->mapToGlobal(QPoint()), widget->size())); };
    for (const QString& name : { QString(), QStringLiteral("Name") })
    {
        dialog->getNameField()->setText(name);
        pdftest::AppDocumentFixture::settle();
        QVERIFY(isSeen(dialog->getSaveButton()));
        QVERIFY(isSeen(dialog->getNameField()));
        QVERIFY(isSeen(dialog->getDocumentScrollArea()));
        QVERIFY(dialog->getDocumentScrollArea()->height() >= 80);

        // Nothing is squeezed: the note starts below the list, the list is in its frame
        const QScrollArea* area = dialog->getDocumentScrollArea();
        const QWidget* note = dialog->findChild<QWidget*>(QStringLiteral("note"));
        QVERIFY(note && note->isVisible());
        QVERIFY(area->mapToGlobal(QPoint(0, area->height())).y() <= note->mapToGlobal(QPoint()).y());
        QVERIFY(area->parentWidget()->rect().contains(area->geometry()));
    }
    QScrollBar* scrollBar = dialog->getDocumentScrollArea()->verticalScrollBar();
    QCOMPARE(scrollBar->maximum() > 0, isScrolled);

    // Two pictures of the dialog without a pixel of the leak color
    for (const qreal ratio : { 1.0, 2.0 })
    {
        QCOMPARE(SessionTestHelper::countLeakPixels(SessionTestHelper::render(dialog->getDocumentScrollArea(), ratio)), 0);
    }

    // The keyboard scrolls to the focused check box
    QCheckBox* last = dialog->getDocumentCheckBoxes().last();
    last->setFocus(Qt::TabFocusReason);
    pdftest::AppDocumentFixture::settle();
    QVERIFY(isSeen(last));
    QVERIFY(QRect(QPoint(), dialog->getDocumentScrollArea()->viewport()->size()).contains(last->mapTo(dialog->getDocumentScrollArea()->viewport(), last->rect().center())));
}

void AppSessionTest::dialogReasons()
{
    // A disabled Save says why; the note tells what is stored and how long
    pdftest::AppDocumentFixture fixture;
    std::vector<pdf::PDFAppOpenDocument> documents(2);
    documents[0].title = QStringLiteral("Untitled 1");
    documents[1].title = QStringLiteral("Untitled 2");
    {
        pdf::PDFAppSaveWorkspaceDialog dialog(fixture.context.get(), documents, fixture.window);
        dialog.getNameField()->setText(QStringLiteral("Name"));
        QVERIFY(!dialog.getSaveButton()->isEnabled());
        QCOMPARE(dialog.getDisabledReason(), QStringLiteral("None of the open documents is saved to a file. Save one of them first."));
        QCOMPARE(dialog.getSaveButton()->accessibleDescription(), dialog.getDisabledReason());

        // The database of the portable mode is in the memory
        bool isNoteFound = false;
        for (const pdf::PDFLabel* label : dialog.findChild<QWidget*>(QStringLiteral("note"))->findChildren<pdf::PDFLabel*>())
        {
            isNoteFound = isNoteFound || label->text() == QStringLiteral("Only the list of files and their pages is saved, not unsaved changes or open tools. It is kept until PDF4QT closes.");
        }
        QVERIFY(isNoteFound);
    }

    documents[1].path = QStringLiteral("/a/b.pdf");
    pdf::PDFAppSaveWorkspaceDialog dialog(fixture.context.get(), documents, fixture.window);
    QCOMPARE(dialog.getDisabledReason(), QStringLiteral("Enter the name of the workspace."));
    dialog.getNameField()->setText(QStringLiteral("Name"));
    QCOMPARE(dialog.getDisabledReason(), QString());
    QVERIFY(dialog.getSaveButton()->isEnabled());
    dialog.getDocumentCheckBoxes()[1]->click();
    QCOMPARE(dialog.getDisabledReason(), QStringLiteral("Check at least one document."));
    QVERIFY(!dialog.getSaveButton()->isEnabled());
}

/// The application in a child process: --session-window <database> <end> <files>
class SessionChild
{
public:
    SessionChild() = delete;

    static int run(const QStringList& arguments)
    {
        if (arguments.value(1) == QStringLiteral("--session-sleep"))
        {
            QThread::sleep(60);
            return 0;
        }

        const QString end = arguments[3];
        pdf::PDFAppContext context(pdf::PDFAppCommandLine::parse({ QStringLiteral("PDF4QT") }, QDir::currentPath()));
        context.setScannerBackend(TestScannerBackend::createEmpty());
        context.open(SessionTestHelper::createOptions(arguments[2]));
        if (context.getDatabase()->getState().mode != pdf::PDFDatabaseStorageMode::Disk)
        {
            return 3;
        }
        auto window = std::make_unique<pdf::PDFAppMainWindow>(&context);
        window->show();
        window->openDocuments({ arguments[4] }, 3);
        window->openDocuments({ arguments[5] }, 1);
        const SessionTestHelper::Documents expected = { { SessionTestHelper::canonical(arguments[4]), 3 }, { SessionTestHelper::canonical(arguments[5]), 1 } };
        if (!SessionTestHelper::waitReady(window.get(), 2) || !QTest::qWaitFor([&]() { return SessionTestHelper::getStored(&context, window.get()) == expected; }, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor()))
        {
            return 4;
        }

        QFile output;
        QFile input;
        if (!output.open(stdout, QIODevice::WriteOnly) || !input.open(stdin, QIODevice::ReadOnly))
        {
            return 5;
        }
        output.write("stored\n");
        output.flush();
        input.readLine();
        if (end != QLatin1String("close"))
        {
            // No destructor of the application runs, as in a crash
            std::_Exit(7);
        }
        window->close();
        window.reset();
        return 0;
    }
};

int main(int argc, char* argv[])
{
    QApplication application(argc, argv);
    application.setAttribute(Qt::AA_Use96Dpi, true);
    if (argc > 1 && QByteArray(argv[1]).startsWith("--session-"))
    {
        return SessionChild::run(application.arguments());
    }

    AppSessionTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_appsessiontest.moc"
