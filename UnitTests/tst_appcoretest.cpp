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

#include "applocaleguard.h"
#include "commandconflicts.h"
#include "pdfappcommand.h"
#include "pdfappcommandline.h"
#include "pdfappcontext.h"
#include "pdfutils.h"
#include "pdfappdocumentcommands.h"
#include "pdfappinstance.h"
#include "pdfapplocale.h"
#include "pdfapplog.h"
#include "pdfapphomewidgets.h"
#include "pdfappminuteticker.h"
#include "pdfapppaths.h"
#include "pdfappstartupmessage.h"
#include "pdfappmainwindow.h"
#include "pdfcertificatemanager.h"
#include "pdfexecutionpolicy.h"
#include "pdfsettingdefinition.h"
#include "pdfsettingdefinitions.h"

#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QProcess>
#include <QProxyStyle>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTimeZone>
#include <QTranslator>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QtTest>

#include <atomic>
#include <memory>
#include <optional>
#include <thread>

#if defined(Q_OS_WIN)
#include <qt_windows.h>
#else
#include <unistd.h>
#endif

/// Helper functions of the test
class AppCoreTestHelper
{
public:
    AppCoreTestHelper() = delete;

    /// Multiplier of the time limits: PDF4QT_TEST_TIMEOUT_FACTOR, or 20 under valgrind
    static int getTimeoutFactor()
    {
        bool ok = false;
        const int factor = qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR", &ok);
        if (ok && factor > 0)
        {
            return factor;
        }
        if (qEnvironmentVariable("LD_PRELOAD").contains(QLatin1String("vgpreload")))
        {
            return 20;
        }
        return 1;
    }

    /// Endpoint name unique for the test run
    static QString createServerName(const QString& suffix)
    {
        return QStringLiteral("pdf4qt-test-%1-%2-%3").arg(QCoreApplication::applicationPid()).arg(++s_counter).arg(suffix);
    }

    /// Runs the event loop until the thread has finished (std::thread or std::jthread;
    /// a std::jthread is joined also by a failed check, which returns early)
    template<typename Thread>
    static bool waitForThread(Thread& thread, std::atomic<bool>& isFinished, int timeout)
    {
        QDeadlineTimer deadline(timeout);
        while (!isFinished && !deadline.hasExpired())
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        const bool result = isFinished;
        thread.join();
        return result;
    }

    /// Reads the reply of the server of this thread on \p socket (the event loop runs).
    /// \returns false, if no complete reply has come in time.
    static bool readReply(QLocalSocket& socket, int timeout, bool* ok, QString* error)
    {
        QByteArray buffer;
        QByteArray payload;
        QDeadlineTimer deadline(timeout);
        while (!deadline.hasExpired())
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            buffer += socket.readAll();
            if (pdf::PDFAppInstanceProtocol::readFrame(buffer, pdf::PDFAppInstanceProtocol::MAXIMUM_REPLY_SIZE, &payload) == pdf::PDFAppInstanceProtocol::FrameResult::Complete)
            {
                return pdf::PDFAppInstanceProtocol::decodeReply(payload, ok, error);
            }
        }
        return false;
    }

    /// Confirms the acknowledgment as PDFAppInstanceClient does it: the confirmation, then the end of the connection
    static void confirm(QLocalSocket& socket)
    {
        socket.write(pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeConfirmation()));
        socket.disconnectFromServer();
    }

    /// Sends raw bytes and returns the reply (blocking, in a thread)
    static QByteArray sendRaw(const QString& serverName, const QByteArray& data, int timeout)
    {
        QLocalSocket socket;
        socket.connectToServer(serverName);
        if (!socket.waitForConnected(timeout))
        {
            return "no connection";
        }
        socket.write(data);
        socket.waitForBytesWritten(timeout);

        QByteArray reply;
        QDeadlineTimer deadline(timeout);
        while (!deadline.hasExpired() && socket.state() == QLocalSocket::ConnectedState)
        {
            if (socket.waitForReadyRead(50))
            {
                reply += socket.readAll();
            }
        }
        reply += socket.readAll();
        return reply;
    }

    /// Environment of the executable PDF4QT: the folder of the data by the variable, the name of the
    /// instance is the one of the folder, the application quits after the time
    static QProcessEnvironment createEnvironment(const QString& dataDirectory, int quitAfter)
    {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PDF4QT_APP_DATA_DIRECTORY"), dataDirectory);
        environment.remove(QStringLiteral("PDF4QT_APP_INSTANCE_NAME"));
        environment.insert(QStringLiteral("PDF4QT_APP_QUIT_AFTER_MS"), QString::number(quitAfter));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        return environment;
    }

    /// Sets the variable of the folder of the data for the lifetime of the object
    class DataDirectoryGuard
    {
    public:
        DataDirectoryGuard() : m_previous(qEnvironmentVariable("PDF4QT_APP_DATA_DIRECTORY")), m_isSet(qEnvironmentVariableIsSet("PDF4QT_APP_DATA_DIRECTORY")) { }
        ~DataDirectoryGuard()
        {
            qunsetenv("PDF4QT_APP_DATA_DIRECTORY");
            if (m_isSet)
            {
                qputenv("PDF4QT_APP_DATA_DIRECTORY", m_previous.toLocal8Bit());
            }
        }
        DataDirectoryGuard(const DataDirectoryGuard&) = delete;
        DataDirectoryGuard& operator=(const DataDirectoryGuard&) = delete;

    private:
        QString m_previous;
        bool m_isSet = false;
    };

    /// Waits until a server listens at the name
    static bool waitForServer(const QString& serverName, int timeout)
    {
        QDeadlineTimer deadline(timeout);
        while (!deadline.hasExpired())
        {
            QLocalSocket socket;
            socket.connectToServer(serverName);
            const bool isConnected = socket.waitForConnected(100);
            socket.abort();
            if (isConnected)
            {
                return true;
            }
            QThread::msleep(50);
        }
        return false;
    }

    /// All logs of a folder of the data
    static QByteArray readLogs(const QString& dataDirectory)
    {
        QByteArray content;
        const QDir directory(QDir(dataDirectory).filePath(QStringLiteral("logs")));
        for (const QString& log : directory.entryList({ QStringLiteral("pdf4qt-*.log") }, QDir::Files))
        {
            QFile file(directory.filePath(log));
            if (file.open(QIODevice::ReadOnly))
            {
                content += file.readAll();
            }
        }
        return content;
    }

    static QString getExecutablePath()
    {
#if defined(Q_OS_WIN)
        return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("PDF4QT.exe"));
#else
        return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("PDF4QT"));
#endif
    }

    static int s_counter;
};

int AppCoreTestHelper::s_counter = 0;

/// Modes of the test executable started as a child process
class AppCoreChild
{
public:
    AppCoreChild() = delete;

    static int run(QCoreApplication& application)
    {
        const QStringList arguments = application.arguments();
        const QString mode = arguments.value(1);
        const QString serverName = arguments.value(2);
        const int runTime = arguments.value(3).toInt();

        if (mode == QLatin1String("--core-lock"))
        {
            return runLocker(serverName);
        }

        pdf::PDFAppInstanceServer server;
        int received = 0;
        QObject::connect(&server, &pdf::PDFAppInstanceServer::openRequested, &application, [&received](const pdf::PDFAppInstanceRequest& request)
        {
            ++received;
            fprintf(stdout, "request %s page %d\n", qPrintable(request.files.join(QLatin1Char('|'))), request.page);
            fflush(stdout);
        });

        pdf::PDFAppInstanceRequest request;
#if defined(Q_OS_WIN)
        request.files << QStringLiteral("C:/child/%1.pdf").arg(arguments.value(4));
#else
        request.files << QStringLiteral("/child/%1.pdf").arg(arguments.value(4));
#endif
        request.page = 3;

        QString error;
        const pdf::PDFAppInstanceGuard::Result result = pdf::PDFAppInstanceGuard::start(serverName, request, &server, 10000, &error);
        switch (result)
        {
            case pdf::PDFAppInstanceGuard::Result::Forwarded:
                fputs("forwarded\n", stdout);
                fflush(stdout);
                return 10;

            case pdf::PDFAppInstanceGuard::Result::Standalone:
                fprintf(stdout, "standalone %s\n", qPrintable(error));
                fflush(stdout);
                return 30;

            case pdf::PDFAppInstanceGuard::Result::Listening:
                break;
        }

        fputs("listening\n", stdout);
        fflush(stdout);

        if (mode == QLatin1String("--core-server"))
        {
            // Runs until it is killed
            return application.exec();
        }

        QTimer::singleShot(runTime, &application, &QCoreApplication::quit);
        application.exec();
        fprintf(stdout, "received=%d\n", received);
        fflush(stdout);
        return 20;
    }

    /// Another process deciding under the lock of the instances: the commands of the
    /// standard input "lock" and "unlock" take and release the lock, the end of the
    /// input quits
    static int runLocker(const QString& serverName)
    {
        QLockFile lockFile(pdf::PDFAppInstanceGuard::getLockFilePath(serverName));
        lockFile.setStaleLockTime(pdf::PDFAppInstanceGuard::STALE_LOCK_TIME);
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly))
        {
            return 40;
        }

        while (true)
        {
            const QByteArray line = input.readLine();
            const QByteArray command = line.trimmed();
            if (command == "lock")
            {
                fputs(lockFile.tryLock(10000 * AppCoreTestHelper::getTimeoutFactor()) ? "lock-acquired\n" : "lock-failed\n", stdout);
            }
            else if (command == "unlock")
            {
                lockFile.unlock();
                fputs("lock-released\n", stdout);
            }
            else if (line.isEmpty())
            {
                // The end of the input
                return 0;
            }
            fflush(stdout);
        }
    }
};

/// The style of the child --app-end-job: its destructor tells the job, that the destructor of QApplication
/// has gone past its post routines (it deletes the style right after them, qapplication.cpp, before the
/// destructor of QGuiApplication deletes the thread pool of Qt GUI)
class AppCoreEndStyle : public QProxyStyle
{
public:
    explicit AppCoreEndStyle(QSemaphore* destroyed) :
        m_destroyed(destroyed)
    {
    }

    virtual ~AppCoreEndStyle() override
    {
        m_destroyed->release();
    }

private:
    QSemaphore* m_destroyed;
};

/// The child --app-end-job: the application ends while a job of the global thread pool, which nobody waits
/// for (a job of a tool, of the runner, of QtConcurrent::run), still runs. The job waits for the start of the
/// end of the application (a post routine registered after PDFExecutionPolicy::finalize, so called before it),
/// then for the destruction of the style. \returns 0, when the job ended before the destructor of QApplication
/// went on (the style was alive at the end of the job), 1 when the style was destroyed while the job ran, 2 when
/// the job did not run.
class AppCoreEndChild
{
public:
    AppCoreEndChild() = delete;

    static int run(int& argc, char** argv)
    {
        QSemaphore styleDestroyed;
        std::atomic<int> result = 2;
        {
            QApplication application(argc, argv);
            QApplication::setStyle(new AppCoreEndStyle(&styleDestroyed));
            qAddPostRoutine(&AppCoreEndChild::onApplicationEnd);
            const int waitTime = 2000 * AppCoreTestHelper::getTimeoutFactor();
            pdf::PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), [&styleDestroyed, &result, waitTime]()
            {
                s_applicationEnds.acquire();
                result.store(styleDestroyed.tryAcquire(1, waitTime) ? 1 : 0);
            });
        }
        return result.load();
    }

private:
    static void onApplicationEnd()
    {
        s_applicationEnds.release();
    }

    // The count is written out: GCC 15 finds no default constructor for an inline static member here
    static inline QSemaphore s_applicationEnds{ 0 };
};

class AppCoreTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void commandLine_data();
    void commandLine();
    void commandLineSpecialCases();
    void commandLineCompare();
    void commandLineRandom();
    void commandLineInformation_data();
    void commandLineInformation();
    void commandLineTexts();
    void commandLineDataDirectory_data();
    void commandLineDataDirectory();
    void dataDirectory();
    void dataDirectoryErrors();
    void dataDirectoryIdentity();
    void startupMessage();
    void commandRegistry();
    void shortcutConflicts();
    void protocol();
    void protocolRandom();
    void instanceInProcess();
    void instanceMalformedMessages_data();
    void instanceMalformedMessages();
    void instanceStalledMessage();
    void instanceTooManyConnections();
    void instanceClientTimeout();
    void instanceNoServer();
    void instanceDeletedFromSlot();
    void instanceRequestGivenUp();
    void instanceConfirmation();
    void guardCrossProcess();
    void guardStaleEndpoint();
    void guardConcurrentStart();
    void guardWithoutFiles();
    void suspendAndResume();
    void quitRefusesRequests();
    void suspendResumeDetails();
    void instanceBusyPipe();
    void resumeWhileLocked();
    void logs();
    void logRotationAndRetention();
    void logSizeLimit();
    void logPortable();
    void logMessageLimit();
    void certificateDirectories();
    void contextColorScheme();
    void authorSettingApplied();
    void reviewAuthorNameSanitizing();
    void reviewShortcutScopes();
    void uiLocale();
    void recentTimeFormat();
    void recentTimeCzech();
    void recentTimeDaylightSaving();
    void minuteTicker();
    void minuteTickerLifetime();
    void settingHints();
    void languageDefinition();
    void executableSmoke();
    void executablePortable();
    void executableInformation_data();
    void executableInformation();
    void executableDataDirectory();
    void executableDataDirectoryErrors_data();
    void executableDataDirectoryErrors();
    void executableProfiles();
    void startupNotificationMessages();
    void activationPlatforms();
    void applicationEndWaitsForJobs();

private:
    QProcess* startChild(const QStringList& arguments);
    static QByteArray waitForOutput(QProcess* process, const QByteArray& text, int timeout);

    /// Sends a command to a child process of the mode --core-lock and waits for its answer
    static bool sendLockerCommand(QProcess* process, const QByteArray& command, const QByteArray& answer, int timeout);

    QTemporaryDir m_directory;
    QString m_existingFile;
};

QProcess* AppCoreTest::startChild(const QStringList& arguments)
{
    QProcess* process = new QProcess(this);
    process->start(QCoreApplication::applicationFilePath(), arguments);
    return process;
}

QByteArray AppCoreTest::waitForOutput(QProcess* process, const QByteArray& text, int timeout)
{
    QByteArray output;
    QDeadlineTimer deadline(timeout);
    while (!output.contains(text) && !deadline.hasExpired())
    {
        process->waitForReadyRead(50);
        output += process->readAllStandardOutput();
        if (process->state() == QProcess::NotRunning)
        {
            output += process->readAllStandardOutput();
            break;
        }
    }
    return output;
}

bool AppCoreTest::sendLockerCommand(QProcess* process, const QByteArray& command, const QByteArray& answer, int timeout)
{
    process->write(command + "\n");
    if (!process->waitForBytesWritten(timeout))
    {
        return false;
    }
    return waitForOutput(process, answer, timeout).contains(answer);
}

void AppCoreTest::initTestCase()
{
    QVERIFY(m_directory.isValid());
    m_existingFile = m_directory.filePath(QStringLiteral("existing.pdf"));
    QFile file(m_existingFile);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("%PDF-1.7\n");
    QDir(m_directory.path()).mkpath(QStringLiteral("folder"));
    m_existingFile = QFileInfo(m_existingFile).canonicalFilePath();
}

void AppCoreTest::commandLine_data()
{
    QTest::addColumn<QStringList>("arguments");
    QTest::addColumn<int>("fileCount");
    QTest::addColumn<int>("page");
    QTest::addColumn<bool>("portable");
    QTest::addColumn<bool>("newWindow");
    QTest::addColumn<QList<int>>("errors");

    using Kind = pdf::PDFAppCommandLineError::Kind;
    QTest::newRow("empty") << QStringList() << 0 << 0 << false << false << QList<int>();
    QTest::newRow("file") << QStringList({ "existing.pdf" }) << 1 << 0 << false << false << QList<int>();
    QTest::newRow("duplicate") << QStringList({ "existing.pdf", "./existing.pdf" }) << 1 << 0 << false << false << QList<int>();
    QTest::newRow("page") << QStringList({ "existing.pdf", "--page", "12" }) << 1 << 12 << false << false << QList<int>();
    QTest::newRow("page=") << QStringList({ "--page=7", "existing.pdf" }) << 1 << 7 << false << false << QList<int>();
    QTest::newRow("page zero") << QStringList({ "--page", "0" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidPage) });
    QTest::newRow("page negative") << QStringList({ "--page", "-3" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidPage) });
    QTest::newRow("page text") << QStringList({ "--page=abc" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidPage) });
    QTest::newRow("page huge") << QStringList({ "--page", "99999999999999999999" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidPage) });
    QTest::newRow("page missing") << QStringList({ "--page" }) << 0 << 0 << false << false << QList<int>({ int(Kind::MissingValue) });
    QTest::newRow("portable") << QStringList({ "--portable" }) << 0 << 0 << true << false << QList<int>();
    QTest::newRow("new window") << QStringList({ "--new-window", "existing.pdf" }) << 1 << 0 << false << true << QList<int>();
    QTest::newRow("unknown") << QStringList({ "--unknown", "-x" }) << 0 << 0 << false << false << QList<int>({ int(Kind::UnknownArgument), int(Kind::UnknownArgument) });
    QTest::newRow("missing file") << QStringList({ "missing.pdf" }) << 1 << 0 << false << false << QList<int>({ int(Kind::FileNotFound) });
    QTest::newRow("folder") << QStringList({ "folder" }) << 0 << 0 << false << false << QList<int>({ int(Kind::NotAFile) });
    QTest::newRow("options end") << QStringList({ "--", "--portable" }) << 1 << 0 << false << false << QList<int>({ int(Kind::FileNotFound) });
    QTest::newRow("empty argument") << QStringList({ "" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidArgument) });
    QTest::newRow("bad url") << QStringList({ "file:" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidArgument) });
#if defined(Q_OS_WIN)
    QTest::newRow("device path") << QStringList({ "//./PhysicalDrive0" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidArgument) });
    QTest::newRow("device namespace") << QStringList({ "\\\\?\\GLOBALROOT\\Device\\HarddiskVolume1\\a.pdf" }) << 0 << 0 << false << false << QList<int>({ int(Kind::InvalidArgument) });
#endif
}

void AppCoreTest::commandLine()
{
    QFETCH(QStringList, arguments);
    QFETCH(int, fileCount);
    QFETCH(int, page);
    QFETCH(bool, portable);
    QFETCH(bool, newWindow);
    QFETCH(QList<int>, errors);

    arguments.prepend(QStringLiteral("PDF4QT"));
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse(arguments, m_directory.path());
    QCOMPARE(commandLine.getFiles().size(), fileCount);
    QCOMPARE(commandLine.getPage(), page);
    QCOMPARE(commandLine.isPortable(), portable);
    QCOMPARE(commandLine.isNewWindow(), newWindow);
    QCOMPARE(commandLine.isForwardingAllowed(), !portable && !newWindow && fileCount > 0);
    QCOMPARE(commandLine.isListeningAllowed(), !portable);

    QList<int> kinds;
    for (const pdf::PDFAppCommandLineError& error : commandLine.getErrors())
    {
        kinds << int(error.kind);
        QVERIFY(!error.getMessage().isEmpty());
    }
    QCOMPARE(kinds, errors);
    QCOMPARE(commandLine.getErrorMessages().size(), errors.size());
    QCOMPARE(commandLine.hasErrors(), !errors.isEmpty());

    for (const QString& file : commandLine.getFiles())
    {
        QVERIFY(QDir::isAbsolutePath(file));
    }
}

void AppCoreTest::commandLineSpecialCases()
{
    // Existing files are canonical, URLs are local files
    const QString url = QUrl::fromLocalFile(m_existingFile).toString();
    pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", url, m_existingFile }, QStringLiteral("/"));
    QCOMPARE(commandLine.getFiles(), QStringList({ m_existingFile }));
    QVERIFY(!commandLine.hasErrors());

    // Too many files: one error, at most MAXIMUM_FILES files
    QStringList arguments = { "PDF4QT" };
    for (int i = 0; i < pdf::PDFAppCommandLine::MAXIMUM_FILES + 20; ++i)
    {
        arguments << QStringLiteral("missing%1.pdf").arg(i);
    }
    commandLine = pdf::PDFAppCommandLine::parse(arguments, m_directory.path());
    QCOMPARE(commandLine.getFiles().size(), pdf::PDFAppCommandLine::MAXIMUM_FILES);
    int tooMany = 0;
    for (const pdf::PDFAppCommandLineError& error : commandLine.getErrors())
    {
        tooMany += error.kind == pdf::PDFAppCommandLineError::Kind::TooManyFiles ? 1 : 0;
    }
    QCOMPARE(tooMany, 1);
    QVERIFY(commandLine.getErrors().size() <= size_t(pdf::PDFAppCommandLine::MAXIMUM_FILES) + 1);

    // Huge argument
    commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", QString(100000, QLatin1Char('a')) }, m_directory.path());
    QCOMPARE(commandLine.getFiles().size(), 0);
    QCOMPARE(commandLine.getErrors().size(), size_t(1));
    QVERIFY(commandLine.getErrors().front().getMessage().size() < 1000);

    // Only the program
    commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT" }, QString());
    QVERIFY(!commandLine.hasErrors());
    commandLine = pdf::PDFAppCommandLine::parse({}, QString());
    QVERIFY(!commandLine.hasErrors());
    QVERIFY(!pdf::PDFAppCommandLine::getUsage().isEmpty());
}

void AppCoreTest::commandLineCompare()
{
    // Q7.13 of the plan of step 7 of phase 2: --compare <original> <revised> takes the two next arguments as the files
    // of a comparison (absolute, canonical; never document tabs), a missing one is kept with FileNotFound
    const QString missing = QDir::cleanPath(m_directory.filePath(QStringLiteral("missing.pdf")));
    pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--compare", m_existingFile, QStringLiteral("missing.pdf") }, m_directory.path());
    QCOMPARE(commandLine.getCompareFiles(), QStringList({ m_existingFile, missing }));
    QVERIFY(commandLine.getFiles().isEmpty());
    QCOMPARE(commandLine.getErrors().size(), size_t(1));
    QCOMPARE(commandLine.getErrors().front().kind, pdf::PDFAppCommandLineError::Kind::FileNotFound);
    QVERIFY(commandLine.isForwardingAllowed());

    // An option after --compare is a file of the comparison, not an option; the files and the page stay
    commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", m_existingFile, "--compare", "--portable", m_existingFile, "--page", "3" }, m_directory.path());
    QCOMPARE(commandLine.getFiles(), QStringList({ m_existingFile }));
    QCOMPARE(commandLine.getCompareFiles().size(), 2);
    QCOMPARE(commandLine.getCompareFiles().back(), m_existingFile);
    QVERIFY(!commandLine.isPortable());
    QCOMPARE(commandLine.getPage(), 3);

    // Fewer than two files: MissingValue, no comparison
    commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--compare", m_existingFile }, m_directory.path());
    QVERIFY(commandLine.getCompareFiles().isEmpty());
    QCOMPARE(commandLine.getErrors().size(), size_t(1));
    QCOMPARE(commandLine.getErrors().front().kind, pdf::PDFAppCommandLineError::Kind::MissingValue);
    QVERIFY(!commandLine.isForwardingAllowed());

    // A folder is not a file: the pair is incomplete
    commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--compare", m_existingFile, QStringLiteral("folder") }, m_directory.path());
    QVERIFY(commandLine.getCompareFiles().isEmpty());
    QCOMPARE(commandLine.getErrors().front().kind, pdf::PDFAppCommandLineError::Kind::NotAFile);

    // Portable and --new-window never forward the comparison
    commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--portable", "--compare", m_existingFile, m_existingFile }, m_directory.path());
    QCOMPARE(commandLine.getCompareFiles().size(), 2);
    QVERIFY(!commandLine.isForwardingAllowed());

    // The request of the running instance carries the pair; the message is checked as the files
    commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--compare", m_existingFile, QStringLiteral("missing.pdf") }, m_directory.path());
    const pdf::PDFAppInstanceRequest request = pdf::PDFAppInstanceProtocol::createRequest(commandLine, QString());
    QCOMPARE(request.compareFiles, QStringList({ m_existingFile, missing }));
    QVERIFY(request.files.isEmpty());
    QVERIFY(request.errors.isEmpty());
    pdf::PDFAppInstanceRequest decoded;
    QString error;
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeRequest(pdf::PDFAppInstanceProtocol::encodeRequest(request), &decoded, &error));
    QCOMPARE(decoded, request);

    const QList<QByteArray> invalidRequests = { QByteArrayLiteral("{\"version\": 2,\"files\":[],\"compareFiles\":[\"relative.pdf\",\"other.pdf\"]}"),
                                                QByteArrayLiteral("{\"version\": 2,\"files\":[],\"compareFiles\":[\"/a.pdf\"]}"),
                                                QByteArrayLiteral("{\"version\": 2,\"files\":[],\"compareFiles\":\"/a.pdf\"}"),
                                                QByteArrayLiteral("{\"version\": 2,\"files\":[],\"compareFiles\":[\"/a.pdf\",7]}") };
    for (const QByteArray& invalidRequest : invalidRequests)
    {
        QVERIFY2(!pdf::PDFAppInstanceProtocol::decodeRequest(invalidRequest, &decoded, &error), invalidRequest.constData());
    }
}

void AppCoreTest::commandLineRandom()
{
    // Random command lines never crash and every file is absolute
    QRandomGenerator random(20261019);
    const QStringList pieces = { "--config", "--config=", "-c", "--help", "--page", "--page=", "--portable", "--new-window", "--", "-", "file:", "file:///", "x.pdf", "..", "/", "\\", "C:",
                                 "%00", "existing.pdf", "folder", "-1", "0", "1", "2147483648", "\u0161", "\n", " ", "*", "?" };
    for (int i = 0; i < 3000; ++i)
    {
        QStringList arguments = { "PDF4QT" };
        const int count = random.bounded(8);
        for (int j = 0; j < count; ++j)
        {
            QString argument;
            const int pieceCount = 1 + random.bounded(3);
            for (int k = 0; k < pieceCount; ++k)
            {
                argument += pieces[random.bounded(int(pieces.size()))];
            }
            if (random.bounded(10) == 0)
            {
                argument += QChar(char16_t(random.bounded(0xD800)));
            }
            arguments << argument;
        }

        const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse(arguments, m_directory.path());
        QVERIFY(commandLine.getPage() >= 0 && commandLine.getPage() <= pdf::PDFAppCommandLine::MAXIMUM_PAGE);
        for (const QString& file : commandLine.getFiles())
        {
            QVERIFY2(QDir::isAbsolutePath(file), qPrintable(file));
        }
        QVERIFY(commandLine.getDataDirectory().isEmpty() || QDir::isAbsolutePath(commandLine.getDataDirectory()));
        for (const pdf::PDFAppCommandLineError& error : commandLine.getErrors())
        {
            QVERIFY(!error.getMessage().isEmpty());
        }
    }
}

void AppCoreTest::commandLineInformation_data()
{
    QTest::addColumn<QStringList>("arguments");
    QTest::addColumn<bool>("help");
    QTest::addColumn<bool>("version");

    QTest::newRow("none") << QStringList({ "existing.pdf" }) << false << false;
    QTest::newRow("-h") << QStringList({ "-h" }) << true << false;
    QTest::newRow("-?") << QStringList({ "-?" }) << true << false;
    QTest::newRow("--help") << QStringList({ "existing.pdf", "--help", "--unknown" }) << true << false;
    QTest::newRow("-v") << QStringList({ "-v" }) << false << true;
    QTest::newRow("--version") << QStringList({ "--portable", "--version" }) << false << true;
    QTest::newRow("both") << QStringList({ "--help", "--version" }) << true << true;
    QTest::newRow("after the end of the options") << QStringList({ "--", "--help", "-v" }) << false << false;
    QTest::newRow("value of --page") << QStringList({ "--page", "-h" }) << false << false;
    QTest::newRow("files of --compare") << QStringList({ "--compare", "-h", "-v" }) << false << false;
    QTest::newRow("instead of the folder") << QStringList({ "--config", "--help" }) << true << false;
    QTest::newRow("case") << QStringList({ "-H", "--Help", "-V" }) << false << false;
}

void AppCoreTest::commandLineInformation()
{
    QFETCH(QStringList, arguments);
    QFETCH(bool, help);
    QFETCH(bool, version);

    arguments.prepend(QStringLiteral("PDF4QT"));
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse(arguments, m_directory.path());
    QCOMPARE(commandLine.isHelpRequested(), help);
    QCOMPARE(commandLine.isVersionRequested(), version);
    QCOMPARE(commandLine.isInformationRequested(), help || version);

    const QString expected = version ? QStringLiteral("PDF4QT 1.2.3.4") : help ? pdf::PDFAppCommandLine::getHelpText() : QString();
    QCOMPARE(commandLine.getInformationText(QStringLiteral("1.2.3.4")), expected);

    // The arguments of the process, before the application object exists: never fewer than the parser finds
    QList<QByteArray> data;
    std::vector<const char*> argv;
    for (const QString& argument : arguments)
    {
        data << argument.toLocal8Bit();
    }
    for (const QByteArray& argument : data)
    {
        argv.push_back(argument.constData());
    }
    argv.push_back(nullptr);
    const bool hasArgument = pdf::PDFAppCommandLine::hasInformationArgument(int(arguments.size()), argv.data());
    QVERIFY(hasArgument || !(help || version));
    if (!arguments.join(QLatin1Char(' ')).contains(QRegularExpression(QStringLiteral(" -(h|v|\\?|-help|-version)( |$)"))))
    {
        QVERIFY(!hasArgument);
    }
}

void AppCoreTest::commandLineTexts()
{
    // Every argument is in the line of the usage and explained by --help; every explained option is known to the parser
    const QString usage = pdf::PDFAppCommandLine::getUsage();
    const QString help = pdf::PDFAppCommandLine::getHelpText();
    QVERIFY(help.startsWith(usage));
    for (const char* argument : { "file...", "--page <n>", "--compare <original> <revised>", "--portable", "--new-window", "--config <folder>", "--help", "--version" })
    {
        QVERIFY2(usage.contains(QLatin1String(argument)), argument);
        QVERIFY2(help.mid(usage.size()).contains(QLatin1String(argument)), argument);
    }
    for (const char* argument : { "-c", "-h", "-?", "-v", "--" })
    {
        QVERIFY2(help.mid(usage.size()).contains(QLatin1Char('\n') + QLatin1String(argument)) || help.contains(QLatin1Char(' ') + QLatin1String(argument)), argument);
    }

    const QRegularExpression optionExpression(QStringLiteral("(?:^|[\\s\\[])(-[-a-z?]+)"));
    QRegularExpressionMatchIterator it = optionExpression.globalMatch(help);
    int count = 0;
    while (it.hasNext())
    {
        const QString option = it.next().captured(1);
        const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ QStringLiteral("PDF4QT"), option, QStringLiteral("1"), QStringLiteral("2") }, m_directory.path());
        for (const pdf::PDFAppCommandLineError& error : commandLine.getErrors())
        {
            QVERIFY2(error.kind != pdf::PDFAppCommandLineError::Kind::UnknownArgument, qPrintable(option));
        }
        ++count;
    }
    QVERIFY(count >= 17);

    QCOMPARE(pdf::PDFAppCommandLine::getVersionText(QStringLiteral("2.0.0.0")), QStringLiteral("PDF4QT 2.0.0.0"));
}

void AppCoreTest::commandLineDataDirectory_data()
{
    QTest::addColumn<QStringList>("arguments");
    QTest::addColumn<QString>("folder");        // Relative to the working directory, empty = none
    QTest::addColumn<int>("error");             // -1 = none

    using Kind = pdf::PDFAppCommandLineError::Kind;
    QTest::newRow("none") << QStringList() << QString() << -1;
    QTest::newRow("--config") << QStringList({ "--config", "profile" }) << "profile" << -1;
    QTest::newRow("-c") << QStringList({ "-c", "profile" }) << "profile" << -1;
    QTest::newRow("--config=") << QStringList({ "--config=profile" }) << "profile" << -1;
    QTest::newRow("equal sign in the name") << QStringList({ "--config=a=b" }) << "a=b" << -1;
    QTest::newRow("space in the name") << QStringList({ "--config", "my profile" }) << "my profile" << -1;
    QTest::newRow("cleaned") << QStringList({ "--config", "x/../profile/" }) << "profile" << -1;
    QTest::newRow("the last one") << QStringList({ "--config", "first", "-c", "second" }) << "second" << -1;
    QTest::newRow("minus with =") << QStringList({ "--config=-profile" }) << "-profile" << -1;
    QTest::newRow("working directory") << QStringList({ "--config", "." }) << "." << -1;
    QTest::newRow("no value") << QStringList({ "--config" }) << QString() << int(Kind::MissingValue);
    QTest::newRow("empty value") << QStringList({ "--config", "" }) << QString() << int(Kind::MissingValue);
    QTest::newRow("empty value with =") << QStringList({ "--config=" }) << QString() << int(Kind::MissingValue);
    QTest::newRow("option instead of the value") << QStringList({ "-c", "--portable" }) << QString() << int(Kind::MissingValue);
    QTest::newRow("null character") << QStringList({ QStringLiteral("--config=a") + QChar(0) + QStringLiteral("b") }) << QString() << int(Kind::InvalidArgument);
    QTest::newRow("too long") << QStringList({ "--config", QString(100000, QLatin1Char('a')) }) << QString() << int(Kind::InvalidArgument);
    QTest::newRow("after the end of the options") << QStringList({ "--", "--config=profile" }) << QString() << -1;
#if defined(Q_OS_WIN)
    QTest::newRow("backslashes") << QStringList({ "--config", "x\\..\\profile\\" }) << "profile" << -1;
    QTest::newRow("device path") << QStringList({ "--config", "\\\\.\\PhysicalDrive0" }) << QString() << int(Kind::InvalidArgument);
#endif
}

void AppCoreTest::commandLineDataDirectory()
{
    QFETCH(QStringList, arguments);
    QFETCH(QString, folder);
    QFETCH(int, error);

    arguments.prepend(QStringLiteral("PDF4QT"));
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse(arguments, m_directory.path());
    QCOMPARE(commandLine.getDataDirectory(), folder.isEmpty() ? QString() : QDir::cleanPath(m_directory.filePath(folder)));
    QCOMPARE(commandLine.getDataDirectoryError().has_value(), error >= 0);
    if (error >= 0)
    {
        QCOMPARE(int(commandLine.getDataDirectoryError()->kind), error);
        const QString message = commandLine.getDataDirectoryError()->getMessage();
        QVERIFY(!message.isEmpty() && message.size() < 1000);
        if (error == int(pdf::PDFAppCommandLineError::Kind::MissingValue))
        {
            // The message names the option as it was written
            QVERIFY2(message.contains(arguments[1].section(QLatin1Char('='), 0, 0)), qPrintable(message));
        }
    }

    // The error is not one of the messages of the window, and the parser creates nothing
    if (!arguments.contains(QStringLiteral("--")))
    {
        QVERIFY(!commandLine.hasErrors());
        QVERIFY(commandLine.getFiles().isEmpty());
    }
    QVERIFY(folder.isEmpty() || folder == QLatin1String(".") || !QFileInfo::exists(m_directory.filePath(folder)));
}

void AppCoreTest::dataDirectory()
{
    AppCoreTestHelper::DataDirectoryGuard guard;

    // The option wins over the variable; the name has characters outside of the code page of the system
    qputenv("PDF4QT_APP_DATA_DIRECTORY", QByteArrayLiteral("from-the-variable"));
    const QString folder = m_directory.filePath(QString::fromUtf8("nested/Профиль 配置 é"));
    QVERIFY(!pdf::PDFAppPaths::setDataDirectory(folder, false));
    QVERIFY(QFileInfo(folder).isDir());
    QVERIFY(QDir(folder).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System));

    QCOMPARE(pdf::PDFAppPaths::getDataDirectory(), QDir::cleanPath(folder));
    QCOMPARE(QFileInfo(pdf::PDFAppPaths::getDatabaseFilePath()).path(), QDir::cleanPath(folder));
    QCOMPARE(pdf::PDFAppPaths::getLogDirectory(), QDir(folder).filePath(QStringLiteral("logs")));
    QCOMPARE(pdf::PDFAppPaths::getCertificateDirectory(), QDir(folder).filePath(QStringLiteral("certificates")));

    // A process started from this one gets the folder
    QCOMPARE(QProcessEnvironment::systemEnvironment().value(QStringLiteral("PDF4QT_APP_DATA_DIRECTORY")), folder);

    // An existing folder keeps its files
    QFile file(QDir(folder).filePath(QStringLiteral("kept.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    QVERIFY(!pdf::PDFAppPaths::setDataDirectory(folder, false));
    QCOMPARE(QDir(folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System), QStringList({ QStringLiteral("kept.txt") }));

    // The portable mode writes nothing: the folder is not created
    const QString portableFolder = m_directory.filePath(QStringLiteral("portable-profile"));
    QVERIFY(!pdf::PDFAppPaths::setDataDirectory(portableFolder, true));
    QVERIFY(!QFileInfo::exists(portableFolder));
    QCOMPARE(pdf::PDFAppPaths::getCertificateDirectory(), QDir(portableFolder).filePath(QStringLiteral("certificates")));
}

void AppCoreTest::dataDirectoryErrors()
{
    using Kind = pdf::PDFAppCommandLineError::Kind;
    AppCoreTestHelper::DataDirectoryGuard guard;
    const QString previous = m_directory.filePath(QStringLiteral("previous"));
    qputenv("PDF4QT_APP_DATA_DIRECTORY", previous.toLocal8Bit());

    // A file, also in the portable mode
    for (const bool isPortable : { false, true })
    {
        const std::optional<pdf::PDFAppCommandLineError> error = pdf::PDFAppPaths::setDataDirectory(m_existingFile, isPortable);
        QVERIFY(error);
        QCOMPARE(error->kind, Kind::NotAFolder);
        QCOMPARE(error->getMessage(), QStringLiteral("%1 is not a folder.").arg(QDir::toNativeSeparators(m_existingFile)));
    }

    // A folder below a file cannot be created
    const QString belowFile = m_existingFile + QStringLiteral("/profile");
    std::optional<pdf::PDFAppCommandLineError> error = pdf::PDFAppPaths::setDataDirectory(belowFile, false);
    QVERIFY(error);
    QCOMPARE(error->kind, Kind::FolderNotCreated);
    QCOMPARE(error->getMessage(), QStringLiteral("The folder %1 cannot be created.").arg(QDir::toNativeSeparators(belowFile)));

    // A folder, in which the user may not write
    const QString readOnly = m_directory.filePath(QStringLiteral("read-only"));
    QVERIFY(QDir().mkdir(readOnly));
#if defined(Q_OS_WIN)
    // Everyone is denied to add a file
    const auto runIcacls = [&readOnly](const QStringList& arguments)
    {
        return QProcess::execute(QStringLiteral("icacls.exe"), QStringList({ QDir::toNativeSeparators(readOnly) }) + arguments) == 0;
    };
    const auto restore = qScopeGuard([&runIcacls]() { runIcacls({ QStringLiteral("/remove:d"), QStringLiteral("*S-1-1-0") }); });
    QVERIFY(runIcacls({ QStringLiteral("/deny"), QStringLiteral("*S-1-1-0:(WD)") }));
    const bool isWritableAlways = false;
#else
    const auto restore = qScopeGuard([&readOnly]() { QFile::setPermissions(readOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); });
    QVERIFY(QFile::setPermissions(readOnly, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const bool isWritableAlways = getuid() == 0;
#endif
    if (!isWritableAlways)
    {
        error = pdf::PDFAppPaths::setDataDirectory(readOnly, false);
        QVERIFY(error);
        QCOMPARE(error->kind, Kind::FolderNotWritable);
        QCOMPARE(error->getMessage(), QStringLiteral("PDF4QT cannot write into the folder %1.").arg(QDir::toNativeSeparators(readOnly)));
    }

    // Nothing is set by an error
    QCOMPARE(pdf::PDFAppPaths::getDataDirectory(), QDir::cleanPath(previous));
    QVERIFY(!QFileInfo::exists(previous));
}

void AppCoreTest::dataDirectoryIdentity()
{
    // The name, by which files are handed over to a running instance, is the one of the profile
    AppCoreTestHelper::DataDirectoryGuard guard;
    const QByteArray instanceName = qgetenv("PDF4QT_APP_INSTANCE_NAME");
    const auto restore = qScopeGuard([&instanceName]()
    {
        if (!instanceName.isEmpty())
        {
            qputenv("PDF4QT_APP_INSTANCE_NAME", instanceName);
        }
    });
    qunsetenv("PDF4QT_APP_INSTANCE_NAME");

    const auto getName = [](const QString& folder)
    {
        return pdf::PDFAppPaths::setDataDirectory(folder, true) ? QString() : pdf::PDFAppInstanceGuard::getServerName();
    };

    // The normal folder: the name of the user and of the session alone, also when it is written explicitly
    qunsetenv("PDF4QT_APP_DATA_DIRECTORY");
    const QString normalFolder = pdf::PDFAppPaths::getDataDirectory();
    const QString normalName = pdf::PDFAppInstanceGuard::getServerName();
    const QString normalLogs = pdf::PDFAppPaths::getLogDirectory();
    QVERIFY(!normalName.isEmpty());
    QVERIFY(pdf::PDFAppPaths::getDataDirectoryIdentity().isEmpty());
#if defined(Q_OS_WIN)
    // Released name of the endpoint: user name + session, SHA-256, 16 digits
    DWORD sessionId = 0;
    QVERIFY(ProcessIdToSessionId(GetCurrentProcessId(), &sessionId));
    wchar_t userName[256 + 1] = { };
    DWORD userNameSize = 256 + 1;
    QVERIFY(GetUserNameW(userName, &userNameSize));
    const QByteArray identity = QString::fromWCharArray(userName).toUtf8() + "/session-" + QByteArray::number(quint64(sessionId));
    QCOMPARE(normalName, QStringLiteral("pdf4qt-") + QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex().left(16)));
#endif
    QCOMPARE(getName(normalFolder), normalName);
    QCOMPARE(getName(normalFolder + QStringLiteral("/x/..")), normalName);

    // It is the profile of the user: with the digital IDs and the logs of the user (empty = the folder of the user account)
    QCOMPARE(getName(normalFolder), normalName);
    QCOMPARE(pdf::PDFAppPaths::getCertificateDirectory(), QString());
    QCOMPARE(pdf::PDFAppPaths::getLogDirectory(), normalLogs);

    // Two profiles, first before their folders exist
    const QString first = m_directory.filePath(QStringLiteral("Profiles/First"));
    const QString second = m_directory.filePath(QStringLiteral("Profiles/Second"));
    const QString firstName = getName(first);
    const QString secondName = getName(second);
    QCOMPARE(QFileInfo(firstName).fileName().size(), 23);
    QVERIFY(firstName != normalName);
    QVERIFY(secondName != normalName);
    QVERIFY(firstName != secondName);
#if defined(Q_OS_WIN)
    QCOMPARE(getName(first.toUpper()), firstName);
#endif
    QVERIFY(QDir().mkpath(first));
    QVERIFY(QDir().mkpath(second));
    QCOMPARE(getName(first), firstName);
    QCOMPARE(getName(second), secondName);

    // The same folder written in another way
    QCOMPARE(getName(first + QLatin1Char('/')), firstName);
    QCOMPARE(getName(first + QStringLiteral("/../First")), firstName);
    QCOMPARE(getName(second + QStringLiteral("/../First/.")), firstName);
#if defined(Q_OS_WIN)
    QCOMPARE(getName(first.toUpper()), firstName);
    QCOMPARE(getName(QDir::toNativeSeparators(first) + QLatin1Char('\\')), firstName);
#endif

    // A link to the folder, and a folder below a link
    const QString link = m_directory.filePath(QStringLiteral("profile-link"));
#if defined(Q_OS_WIN)
    QProcess junction;
    junction.setProgram(QStringLiteral("cmd.exe"));
    junction.setNativeArguments(QStringLiteral("/c mklink /J \"%1\" \"%2\"").arg(QDir::toNativeSeparators(link), QDir::toNativeSeparators(first)));
    junction.start();
    QVERIFY(junction.waitForFinished(30000 * AppCoreTestHelper::getTimeoutFactor()));
#else
    QVERIFY(QFile::link(first, link));
#endif
    QVERIFY(QFileInfo(link).isDir());
    QCOMPARE(getName(link), firstName);
    QCOMPARE(getName(link + QStringLiteral("/new")), getName(first + QStringLiteral("/new")));
    QVERIFY(getName(link + QStringLiteral("/new")) != firstName);

    // The name of the tests wins
    qputenv("PDF4QT_APP_INSTANCE_NAME", "custom-name");
    QCOMPARE(getName(first), QStringLiteral("custom-name"));
    qunsetenv("PDF4QT_APP_INSTANCE_NAME");
}

void AppCoreTest::startupMessage()
{
    using Message = pdf::PDFAppStartupMessage;
#if defined(Q_OS_WIN)
    QCOMPARE(Message::encode(QString::fromUtf8("a\né")), QByteArray("a\r\n\xC3\xA9\r\n"));
#else
    QCOMPARE(Message::encode(QStringLiteral("a\nb")), QByteArray("a\nb\n"));
#endif

    for (const Message::Kind kind : { Message::Kind::Information, Message::Kind::Error })
    {
        const QString text = kind == Message::Kind::Information ? pdf::PDFAppCommandLine::getHelpText() : QStringLiteral("The folder X cannot be created.");
        QPointer<QWidget> window = Message::createWindow(text, kind);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window.data()));

        bool hasText = false;
        for (const QLabel* label : window->findChildren<QLabel*>())
        {
            hasText = hasText || (label->isVisible() && label->text() == text);
        }
        QVERIFY(hasText);

        const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
        if (!folder.isEmpty())
        {
            QDir().mkpath(folder);
            QVERIFY(window->grab().save(QDir(folder).filePath(QStringLiteral("startup-message-%1.png").arg(int(kind)))));
        }

        // Escape closes it, the closed window is deleted
        QTest::keyClick(window.data(), Qt::Key_Escape);
        QTRY_VERIFY(window.isNull());
    }
}

void AppCoreTest::commandRegistry()
{
    pdf::PDFAppCommandRegistry registry;
    pdf::PDFAppCommands::registerBuiltinCommands(&registry);

    const QStringList ids = { "window.newTab", "window.closeTab", "window.nextTab", "window.previousTab", "window.reopenTab", "window.quit", "file.open",
                              "navigation.back", "navigation.forward", "navigation.search", "navigation.help" };
    // Step 3 adds the commands of the document tab (scope Document and Canvas)
    QCOMPARE(registry.getCommands().size(), size_t(ids.size() + pdf::PDFAppDocumentCommandTable::getAllCommands().size()));
    for (const QString& id : ids)
    {
        const pdf::PDFAppCommand* command = registry.findCommand(id);
        QVERIFY2(command, qPrintable(id));
        QVERIFY(!command->getTitle().isEmpty());
        QVERIFY(!command->getGroupTitle().isEmpty());
        QVERIFY2(pdf::PDFThemeIcons::hasIcon(command->iconName), qPrintable(command->iconName));
        QVERIFY(!command->defaultShortcut.isEmpty());
    }

    QCOMPARE(registry.findCommand("window.newTab")->defaultShortcut, QKeySequence(Qt::CTRL | Qt::Key_T));
    QCOMPARE(registry.findCommand("window.closeTab")->defaultShortcut, QKeySequence(Qt::CTRL | Qt::Key_W));
    QCOMPARE(registry.findCommand("navigation.back")->defaultShortcut, QKeySequence(Qt::ALT | Qt::Key_Left));
    QCOMPARE(registry.findCommand("navigation.forward")->defaultShortcut, QKeySequence(Qt::ALT | Qt::Key_Right));
    QCOMPARE(registry.findCommand("navigation.search")->defaultShortcut, QKeySequence(Qt::CTRL | Qt::Key_K));
    QCOMPARE(registry.findCommand("file.open")->defaultShortcut, QKeySequence(Qt::CTRL | Qt::Key_O));
    QCOMPARE(registry.findCommand("file.open")->iconName, QStringLiteral("folder-open"));
    QVERIFY(!registry.findCommand("no.command"));

    // Icons of the zoom commands of Figma 1188:1537 - 1188:1556 (menus, search, shortcuts;
    // the buttons beside the zoom field of the toolbar keep plus / minus)
    QCOMPARE(registry.findCommand(pdf::PDFAppCommands::zoomOut())->iconName, QStringLiteral("zoom-out"));
    QCOMPARE(registry.findCommand(pdf::PDFAppCommands::actualSize())->iconName, QStringLiteral("actual-size"));
    QCOMPARE(registry.findCommand(pdf::PDFAppCommands::magnifier())->iconName, QStringLiteral("magnifier"));
    for (const pdf::PDFAppCommand* command : registry.getCommands())
    {
        QVERIFY2(command->iconName.isEmpty() || pdf::PDFThemeIcons::hasIcon(command->iconName), qPrintable(command->id + QStringLiteral(" ") + command->iconName));
    }

    // The built-in shortcuts do not conflict
    QCOMPARE(pdftest::CommandConflicts::find(registry, {}), QStringList());

    // Registration of invalid and duplicate commands
    pdf::PDFAppCommand command;
    command.id = QStringLiteral("window.newTab");
    QVERIFY(!registry.registerCommand(command));
    command.id = QStringLiteral("nogroup");
    QVERIFY(!registry.registerCommand(command));
    command.id = QStringLiteral("Bad.id");
    QVERIFY(!registry.registerCommand(command));
    command.id = QStringLiteral("test.command");
    QVERIFY(registry.registerCommand(command));
    QVERIFY(command.getTitle().isEmpty());

    // Effective shortcuts with the shortcuts of the user
    pdf::PDFAppCommandRegistry::UserShortcuts user;
    user["window.newTab"] = QStringLiteral("Ctrl+Shift+N");
    user["window.closeTab"] = QString();
    user["navigation.back"] = QStringLiteral("Ctrl+NoSuchKey+");
    user["unknown.command"] = QStringLiteral("Ctrl+U");
    QCOMPARE(registry.getShortcut("window.newTab", user), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
    QVERIFY(registry.getShortcut("window.closeTab", user).isEmpty());
    QCOMPARE(registry.getShortcut("navigation.back", user), QKeySequence(Qt::ALT | Qt::Key_Left));
    QVERIFY(registry.getShortcut("unknown.command", user).isEmpty());

    // Stored text
    bool ok = false;
    QCOMPARE(pdf::PDFAppCommandRegistry::fromStoredText(pdf::PDFAppCommandRegistry::toStoredText(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F5)), &ok), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F5));
    QVERIFY(ok);
    QVERIFY(pdf::PDFAppCommandRegistry::fromStoredText(QString(), &ok).isEmpty());
    QVERIFY(ok);
    pdf::PDFAppCommandRegistry::fromStoredText(QStringLiteral("Garbage+++Key"), &ok);
    QVERIFY(!ok);

    QRandomGenerator random(5);
    for (int i = 0; i < 2000; ++i)
    {
        QString text;
        const int length = random.bounded(12);
        for (int j = 0; j < length; ++j)
        {
            text += QChar(char16_t(32 + random.bounded(95)));
        }
        const QKeySequence shortcut = pdf::PDFAppCommandRegistry::fromStoredText(text, &ok);
        QVERIFY(ok || shortcut.isEmpty());
    }
}

void AppCoreTest::shortcutConflicts()
{
    pdf::PDFAppCommandRegistry registry;
    pdf::PDFAppCommands::registerBuiltinCommands(&registry);

    pdf::PDFAppCommandRegistry::UserShortcuts user;
    user["window.quit"] = QStringLiteral("Ctrl+T");
    QCOMPARE(pdftest::CommandConflicts::find(registry, user), QStringList({ "window.newTab | window.quit" }));
    QCOMPARE(registry.getConflictingCommands("window.quit", QKeySequence(Qt::CTRL | Qt::Key_T), user), QStringList({ "window.newTab" }));

    // Removing the shortcut of one of them resolves the conflict
    user["window.newTab"] = QString();
    QCOMPARE(pdftest::CommandConflicts::find(registry, user), QStringList());

    // Checking a candidate before it is assigned
    QCOMPARE(registry.getConflictingCommands("window.newTab", QKeySequence(Qt::CTRL | Qt::Key_K), user), QStringList({ "navigation.search" }));
    QVERIFY(registry.getConflictingCommands("navigation.search", QKeySequence(Qt::CTRL | Qt::Key_K), user).isEmpty());
    QVERIFY(registry.getConflictingCommands("window.newTab", QKeySequence(), user).isEmpty());

    // A shortcut, which begins with another one, conflicts too
    QVERIFY(pdf::PDFAppCommandRegistry::isConflict(QKeySequence(Qt::CTRL | Qt::Key_K), QKeySequence(Qt::CTRL | Qt::Key_K, Qt::CTRL | Qt::Key_D)));
    QVERIFY(pdf::PDFAppCommandRegistry::isConflict(QKeySequence(Qt::CTRL | Qt::Key_K, Qt::CTRL | Qt::Key_D), QKeySequence(Qt::CTRL | Qt::Key_K)));
    QVERIFY(!pdf::PDFAppCommandRegistry::isConflict(QKeySequence(Qt::CTRL | Qt::Key_K), QKeySequence(Qt::CTRL | Qt::Key_D)));
    QVERIFY(!pdf::PDFAppCommandRegistry::isConflict(QKeySequence(), QKeySequence()));
    user["window.quit"] = QStringLiteral("Ctrl+K, Ctrl+Q");
    QCOMPARE(pdftest::CommandConflicts::find(registry, user), QStringList({ "navigation.search | window.quit" }));

    // Three commands with one shortcut (F12 has no command)
    user["window.quit"] = QStringLiteral("F12");
    user["window.closeTab"] = QStringLiteral("F12");
    user["navigation.back"] = QStringLiteral("F12");
    QCOMPARE(pdftest::CommandConflicts::find(registry, user), QStringList({ "navigation.back | window.closeTab", "navigation.back | window.quit", "window.closeTab | window.quit" }));
}

void AppCoreTest::protocol()
{
    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    request.page = 5;

    QByteArray buffer = pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest(request));
    buffer += "trailing";
    QByteArray payload;
    QCOMPARE(pdf::PDFAppInstanceProtocol::readFrame(buffer, pdf::PDFAppInstanceProtocol::MAXIMUM_MESSAGE_SIZE, &payload), pdf::PDFAppInstanceProtocol::FrameResult::Complete);
    QCOMPARE(buffer, QByteArray("trailing"));

    pdf::PDFAppInstanceRequest decoded;
    QString error;
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeRequest(payload, &decoded, &error));
    QCOMPARE(decoded, request);

    // Frames: incomplete, wrong magic, oversized
    QByteArray partial = pdf::PDFAppInstanceProtocol::createFrame("12345").left(10);
    QCOMPARE(pdf::PDFAppInstanceProtocol::readFrame(partial, 100, &payload), pdf::PDFAppInstanceProtocol::FrameResult::Incomplete);
    QByteArray wrongMagic = "XXXX";
    QCOMPARE(pdf::PDFAppInstanceProtocol::readFrame(wrongMagic, 100, &payload), pdf::PDFAppInstanceProtocol::FrameResult::Invalid);
    QByteArray shortWrong = "P5";
    QCOMPARE(pdf::PDFAppInstanceProtocol::readFrame(shortWrong, 100, &payload), pdf::PDFAppInstanceProtocol::FrameResult::Invalid);
    QByteArray oversized = pdf::PDFAppInstanceProtocol::createFrame(QByteArray(200, 'a'));
    QCOMPARE(pdf::PDFAppInstanceProtocol::readFrame(oversized, 100, &payload), pdf::PDFAppInstanceProtocol::FrameResult::Invalid);
    QByteArray empty;
    QCOMPARE(pdf::PDFAppInstanceProtocol::readFrame(empty, 100, &payload), pdf::PDFAppInstanceProtocol::FrameResult::Incomplete);

    // Requests: everything is checked
    const QByteArray invalidRequests[] =
    {
        "",
        "[]",
        "{}",
        "{\"version\": 1, \"files\": []}",
        "{\"version\": \"2\", \"files\": []}",
        "{\"version\": 2}",
        "{\"version\": 2, \"files\": \"/a.pdf\"}",
        "{\"version\": 2, \"files\": [1]}",
        "{\"version\": 2, \"files\": [\"relative.pdf\"]}",
        "{\"version\": 2, \"files\": [\"\"]}",
        "{\"version\": 2, \"files\": [], \"page\": -1}",
        "{\"version\": 2, \"files\": [], \"page\": 1.5}",
        "{\"version\": 2, \"files\": [], \"page\": \"2\"}",
        "{\"version\": 2, \"files\": [], \"page\": 1e30}",
    };
    for (const QByteArray& invalidRequest : invalidRequests)
    {
        QVERIFY2(!pdf::PDFAppInstanceProtocol::decodeRequest(invalidRequest, &decoded, &error), invalidRequest.constData());
        QVERIFY(!error.isEmpty());
    }

    pdf::PDFAppInstanceRequest tooMany;
    for (int i = 0; i < pdf::PDFAppInstanceProtocol::MAXIMUM_FILES + 1; ++i)
    {
        tooMany.files << m_existingFile;
    }
    QVERIFY(!pdf::PDFAppInstanceProtocol::decodeRequest(pdf::PDFAppInstanceProtocol::encodeRequest(tooMany), &decoded, &error));

    // Token and errors of the command line
    request.activationToken = QStringLiteral("startup-token_1.2:3");
    request.errors << QStringLiteral("Unknown argument --x.") << QStringLiteral("Second\nline");
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeRequest(pdf::PDFAppInstanceProtocol::encodeRequest(request), &decoded, &error));
    QCOMPARE(decoded, request);

    const QByteArray invalidExtensions[] =
    {
        "{\"version\": 2, \"files\": [], \"activationToken\": 5}",
        "{\"version\": 2, \"files\": [], \"activationToken\": \"with space\"}",
        "{\"version\": 2, \"files\": [], \"activationToken\": \"" + QByteArray(pdf::PDFAppInstanceProtocol::MAXIMUM_TOKEN_LENGTH + 1, 'a') + "\"}",
        "{\"version\": 2, \"files\": [], \"errors\": \"text\"}",
        "{\"version\": 2, \"files\": [], \"errors\": [1]}",
        "{\"version\": 2, \"files\": [], \"errors\": [\"" + QByteArray(pdf::PDFAppInstanceProtocol::MAXIMUM_ERROR_LENGTH + 1, 'e') + "\"]}",
        // A NUL is never a part of an error of a command line (no argument has one):
        // the text of a foreign process, which would be shown cut, is refused
        "{\"version\": 2, \"files\": [], \"errors\": [\"shown\\u0000hidden\"]}",
        "{\"version\": 2, \"files\": [\"//./PhysicalDrive0\"]}",
        "{\"version\": 2, \"files\": [\"\\\\\\\\.\\\\pipe\\\\x\"]}",
        "{\"version\": 2, \"files\": [\"//?/GLOBALROOT/x.pdf\"]}",
    };
    for (const QByteArray& invalidRequest : invalidExtensions)
    {
        QVERIFY2(!pdf::PDFAppInstanceProtocol::decodeRequest(invalidRequest, &decoded, &error), invalidRequest.constData());
        QVERIFY(!error.isEmpty());
    }

    QStringList manyErrors;
    for (int i = 0; i <= pdf::PDFAppInstanceProtocol::MAXIMUM_ERRORS; ++i)
    {
        manyErrors << QStringLiteral("error %1").arg(i);
    }
    pdf::PDFAppInstanceRequest manyErrorsRequest;
    manyErrorsRequest.errors = manyErrors;
    QVERIFY(!pdf::PDFAppInstanceProtocol::decodeRequest(pdf::PDFAppInstanceProtocol::encodeRequest(manyErrorsRequest), &decoded, &error));
    QVERIFY(!pdf::PDFAppInstanceProtocol::isAcceptedPath(QStringLiteral("//./pipe/name")));
    QVERIFY(!pdf::PDFAppInstanceProtocol::isAcceptedPath(QStringLiteral("relative.pdf")));
    QVERIFY(pdf::PDFAppInstanceProtocol::isAcceptedPath(m_existingFile));
#if defined(Q_OS_WIN)
    QVERIFY(!pdf::PDFAppInstanceProtocol::isAcceptedPath(QStringLiteral("\\\\.\\PhysicalDrive0")));
    QVERIFY(pdf::PDFAppInstanceProtocol::isAcceptedPath(QStringLiteral("//server/share/a.pdf")));
#endif

    // The request of a command line: absolute files, the page, errors without the
    // missing files (the window opening them reports them), only a valid token
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "existing.pdf", "missing.pdf", "--page", "3", "--bogus" }, m_directory.path());
    pdf::PDFAppInstanceRequest created = pdf::PDFAppInstanceProtocol::createRequest(commandLine, QStringLiteral("token"));
    QCOMPARE(created.files.size(), 2);
    QCOMPARE(created.files.front(), m_existingFile);
    QVERIFY(QDir::isAbsolutePath(created.files.back()));
    QCOMPARE(created.page, 3);
    QCOMPARE(created.activationToken, QStringLiteral("token"));
    pdf::PDFAppCommandLineError bogusError;
    bogusError.kind = pdf::PDFAppCommandLineError::Kind::UnknownArgument;
    bogusError.argument = QStringLiteral("--bogus");
    QCOMPARE(created.errors, QStringList({ bogusError.getMessage() }));
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeRequest(pdf::PDFAppInstanceProtocol::encodeRequest(created), &decoded, &error));
    created = pdf::PDFAppInstanceProtocol::createRequest(commandLine, QStringLiteral("bad token"));
    QVERIFY(created.activationToken.isEmpty());

    // Unknown keys are ignored (a newer client of the same version)
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeRequest("{\"version\": 2, \"files\": [], \"extra\": true}", &decoded, &error));
    QVERIFY(decoded.files.isEmpty());
    QCOMPARE(decoded.page, 0);

    // Replies
    bool ok = false;
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeReply(pdf::PDFAppInstanceProtocol::encodeReply(true, QString()), &ok, &error));
    QVERIFY(ok);
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeReply(pdf::PDFAppInstanceProtocol::encodeReply(false, QStringLiteral("reason")), &ok, &error));
    QVERIFY(!ok);
    QCOMPARE(error, QStringLiteral("reason"));
    QVERIFY(!pdf::PDFAppInstanceProtocol::decodeReply("{\"ok\": 1}", &ok, &error));
    QVERIFY(!pdf::PDFAppInstanceProtocol::decodeReply("garbage", &ok, &error));
}

void AppCoreTest::protocolRandom()
{
    QRandomGenerator random(77);
    const QByteArray valid = pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest({ { m_existingFile }, 2 }));
    for (int i = 0; i < 5000; ++i)
    {
        QByteArray data = valid;
        const int mutations = 1 + random.bounded(6);
        for (int j = 0; j < mutations; ++j)
        {
            const int position = random.bounded(int(data.size()));
            switch (random.bounded(3))
            {
                case 0: data[position] = char(random.bounded(256)); break;
                case 1: data.remove(position, 1 + random.bounded(4)); break;
                default: data.insert(position, char(random.bounded(256))); break;
            }
        }

        QByteArray payload;
        if (pdf::PDFAppInstanceProtocol::readFrame(data, pdf::PDFAppInstanceProtocol::MAXIMUM_MESSAGE_SIZE, &payload) == pdf::PDFAppInstanceProtocol::FrameResult::Complete)
        {
            pdf::PDFAppInstanceRequest request;
            QString error;
            if (pdf::PDFAppInstanceProtocol::decodeRequest(payload, &request, &error))
            {
                for (const QString& file : request.files)
                {
                    QVERIFY(QDir::isAbsolutePath(file));
                }
                QVERIFY(request.page >= 0);
            }
        }
    }
}

void AppCoreTest::instanceInProcess()
{
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("inprocess"));
    pdf::PDFAppInstanceServer server;
    QVERIFY(server.listen(serverName));
    QVERIFY(server.isListening());
    QVERIFY(!server.getServerName().isEmpty());
    QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);

    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile << QDir(m_directory.path()).filePath(QStringLiteral("missing.pdf"));
    request.page = 4;

    std::atomic<bool> isFinished = false;
    pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::Result::Failed;
    qint64 serverProcessId = -1;
    std::thread thread([&]()
    {
        QString error;
        result = pdf::PDFAppInstanceClient::send(serverName, request, 10000, &error, &serverProcessId);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 30000 * AppCoreTestHelper::getTimeoutFactor()));
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Delivered);
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 10000 * AppCoreTestHelper::getTimeoutFactor());
    QCOMPARE(openSpy[0][0].value<pdf::PDFAppInstanceRequest>(), request);

    // The owner of the server was checked (Windows: the process of the pipe, Linux:
    // the credentials of the socket); on Windows it may take the foreground then
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    QCOMPARE(serverProcessId, QCoreApplication::applicationPid());
#endif

    // Empty request = raise the window. The first connection is closed first, so the
    // server has created its next instance of the pipe (on a loaded machine the event
    // loop of the server may be late, a busy pipe is waited for only PIPE_WAIT_LIMIT)
    QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 10000 * AppCoreTestHelper::getTimeoutFactor());
    isFinished = false;
    QString raiseError;
    std::thread raiseThread([&]()
    {
        result = pdf::PDFAppInstanceClient::send(serverName, pdf::PDFAppInstanceRequest(), 10000, &raiseError);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(raiseThread, isFinished, 30000 * AppCoreTestHelper::getTimeoutFactor()));
    QVERIFY2(result == pdf::PDFAppInstanceClient::Result::Delivered, qPrintable(raiseError));
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 2, 10000 * AppCoreTestHelper::getTimeoutFactor());
    QVERIFY(openSpy[1][0].value<pdf::PDFAppInstanceRequest>().files.isEmpty());

    // The connections are closed after the reply
    QTRY_COMPARE(server.getConnectionCount(), 0);

    // A second server of the same name in the same process fails on Unix; the
    // guard serializes the decision on every platform (guardConcurrentStart)
    server.close();
    QVERIFY(!server.isListening());
}

void AppCoreTest::instanceMalformedMessages_data()
{
    QTest::addColumn<QByteArray>("data");

    QTest::newRow("garbage") << QByteArray("GET / HTTP/1.1\r\n\r\n");
    QTest::newRow("oversized header") << (QByteArray("P4QI") + QByteArray("\x7F\xFF\xFF\xFF", 4));
    QTest::newRow("oversized payload") << pdf::PDFAppInstanceProtocol::createFrame(QByteArray(pdf::PDFAppInstanceProtocol::MAXIMUM_MESSAGE_SIZE + 10, 'a'));
    QTest::newRow("not json") << pdf::PDFAppInstanceProtocol::createFrame("not json");
    QTest::newRow("wrong version") << pdf::PDFAppInstanceProtocol::createFrame("{\"version\": 99, \"files\": []}");
    QTest::newRow("relative path") << pdf::PDFAppInstanceProtocol::createFrame("{\"version\": 2, \"files\": [\"a.pdf\"]}");
}

void AppCoreTest::instanceMalformedMessages()
{
    QFETCH(QByteArray, data);

    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("malformed"));
    pdf::PDFAppInstanceServer server;
    QVERIFY(server.listen(serverName));
    QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
    QSignalSpy refusedSpy(&server, &pdf::PDFAppInstanceServer::requestRefused);

    std::atomic<bool> isFinished = false;
    QByteArray reply;
    std::thread thread([&]()
    {
        reply = AppCoreTestHelper::sendRaw(serverName, data, 5000 * AppCoreTestHelper::getTimeoutFactor());
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 60000 * AppCoreTestHelper::getTimeoutFactor()));

    QCOMPARE(openSpy.count(), 0);
    QCOMPARE(refusedSpy.count(), 1);

    // The reply says the request was refused
    QByteArray payload;
    QCOMPARE(pdf::PDFAppInstanceProtocol::readFrame(reply, pdf::PDFAppInstanceProtocol::MAXIMUM_REPLY_SIZE, &payload), pdf::PDFAppInstanceProtocol::FrameResult::Complete);
    bool ok = true;
    QString error;
    QVERIFY(pdf::PDFAppInstanceProtocol::decodeReply(payload, &ok, &error));
    QVERIFY(!ok);
    QTRY_COMPARE(server.getConnectionCount(), 0);
}

void AppCoreTest::instanceStalledMessage()
{
    // A client, which sends half a message and waits, is closed after the timeout
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("stalled"));
    pdf::PDFAppInstanceServer server;
    server.setReadTimeout(300);
    QCOMPARE(server.getReadTimeout(), 300);
    QVERIFY(server.listen(serverName));
    QSignalSpy refusedSpy(&server, &pdf::PDFAppInstanceServer::requestRefused);

    std::atomic<bool> isFinished = false;
    std::thread thread([&]()
    {
        AppCoreTestHelper::sendRaw(serverName, pdf::PDFAppInstanceProtocol::createFrame("{\"version\": 2, \"files\": []}").left(12), 3000 * AppCoreTestHelper::getTimeoutFactor());
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 60000 * AppCoreTestHelper::getTimeoutFactor()));
    QCOMPARE(refusedSpy.count(), 1);
    QTRY_COMPARE(server.getConnectionCount(), 0);
}

void AppCoreTest::instanceTooManyConnections()
{
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("many"));
    pdf::PDFAppInstanceServer server;
    server.setReadTimeout(2000 * AppCoreTestHelper::getTimeoutFactor());
    QVERIFY(server.listen(serverName));

    std::vector<std::unique_ptr<QLocalSocket>> sockets;
    for (int i = 0; i < pdf::PDFAppInstanceServer::MAXIMUM_CONNECTIONS + 8; ++i)
    {
        sockets.push_back(std::make_unique<QLocalSocket>());
        sockets.back()->connectToServer(serverName);
        QCoreApplication::processEvents();
    }
    QTRY_VERIFY(server.getConnectionCount() > 0);
    for (int i = 0; i < 20; ++i)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QVERIFY(server.getConnectionCount() <= pdf::PDFAppInstanceServer::MAXIMUM_CONNECTIONS);

    // Stalled connections time out, the server keeps working
    QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 20000 * AppCoreTestHelper::getTimeoutFactor());
    sockets.clear();
    QVERIFY(server.isListening());
}

void AppCoreTest::instanceClientTimeout()
{
    // A server, which accepts but never answers
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("silent"));
    QLocalServer silentServer;
    QVERIFY(silentServer.listen(serverName));

    std::atomic<bool> isFinished = false;
    pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::Result::Delivered;
    qint64 elapsed = 0;
    std::thread thread([&]()
    {
        QElapsedTimer timer;
        timer.start();
        QString error;
        result = pdf::PDFAppInstanceClient::send(serverName, pdf::PDFAppInstanceRequest(), 500, &error);
        elapsed = timer.elapsed();
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 30000 * AppCoreTestHelper::getTimeoutFactor()));
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Failed);
    QVERIFY(elapsed >= 400);
    QVERIFY(elapsed < 10000 * AppCoreTestHelper::getTimeoutFactor());

    // The guard does not become a second server, when a server does not answer
    pdf::PDFAppInstanceServer server;
    isFinished = false;
    pdf::PDFAppInstanceGuard::Result guardResult = pdf::PDFAppInstanceGuard::Result::Listening;
    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    std::thread guardThread([&]()
    {
        guardResult = pdf::PDFAppInstanceGuard::start(serverName, request, &server, 500, nullptr);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(guardThread, isFinished, 30000 * AppCoreTestHelper::getTimeoutFactor()));
    QCOMPARE(guardResult, pdf::PDFAppInstanceGuard::Result::Standalone);
    QVERIFY(!server.isListening());
}

void AppCoreTest::instanceNoServer()
{
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("none"));
    QString error;
    QCOMPARE(pdf::PDFAppInstanceClient::send(serverName, pdf::PDFAppInstanceRequest(), 1000, &error), pdf::PDFAppInstanceClient::Result::NoServer);

    // Invalid arguments of the guard
    pdf::PDFAppInstanceServer server;
    QCOMPARE(pdf::PDFAppInstanceGuard::start(QString(), pdf::PDFAppInstanceRequest(), &server, 1000, &error), pdf::PDFAppInstanceGuard::Result::Standalone);
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, pdf::PDFAppInstanceRequest(), nullptr, 1000, &error), pdf::PDFAppInstanceGuard::Result::Standalone);

    // Default name: per user and session, stable, overridable
    qunsetenv("PDF4QT_APP_INSTANCE_NAME");
    const QString defaultName = pdf::PDFAppInstanceGuard::getServerName();
    const QString runtimeDirectory = pdf::PDFAppInstanceGuard::getRuntimeDirectory();
    QVERIFY(!runtimeDirectory.isEmpty());
    QVERIFY(QFileInfo(defaultName).fileName().startsWith(QStringLiteral("pdf4qt-")));
    QCOMPARE(QFileInfo(defaultName).fileName().size(), 23);
    QCOMPARE(pdf::PDFAppInstanceGuard::getServerName(), defaultName);
#if defined(Q_OS_WIN)
    QCOMPARE(defaultName.size(), 23);
#else
    // The socket is in the private runtime directory of the user, never in the shared
    // /tmp; the name depends on the screen of the session
    QVERIFY(QDir::isAbsolutePath(defaultName));
    QCOMPARE(QFileInfo(defaultName).absolutePath(), QDir::cleanPath(runtimeDirectory));
    QVERIFY(!(QFile::permissions(runtimeDirectory) & (QFileDevice::WriteGroup | QFileDevice::WriteOther)));
    QCOMPARE(QFileInfo(runtimeDirectory).ownerId(), uint(getuid()));
    const QByteArray display = qgetenv("DISPLAY");
    qputenv("DISPLAY", ":71");
    const QString firstDisplayName = pdf::PDFAppInstanceGuard::getServerName();
    qputenv("DISPLAY", ":72");
    QVERIFY(pdf::PDFAppInstanceGuard::getServerName() != firstDisplayName);
    if (display.isNull())
    {
        qunsetenv("DISPLAY");
    }
    else
    {
        qputenv("DISPLAY", display);
    }
#endif
    qputenv("PDF4QT_APP_INSTANCE_NAME", "custom-name");
    QCOMPARE(pdf::PDFAppInstanceGuard::getServerName(), QStringLiteral("custom-name"));
    qunsetenv("PDF4QT_APP_INSTANCE_NAME");

    // The lock is in the private directory of the user, not in the shared temp folder
    QCOMPARE(pdf::PDFAppInstanceGuard::getLockFilePath(QStringLiteral("a/b:c")), QDir(runtimeDirectory).filePath(QStringLiteral("a_b_c.lock")));
    QCOMPARE(pdf::PDFAppInstanceGuard::getLockFilePath(defaultName), QDir(runtimeDirectory).filePath(QFileInfo(defaultName).fileName() + QStringLiteral(".lock")));
    QVERIFY(pdf::PDFAppInstanceGuard::getLockFilePath(QString()).isEmpty());
}

void AppCoreTest::instanceDeletedFromSlot()
{
    // The server deleted by a slot of its own signal
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("deleted"));
    QPointer<pdf::PDFAppInstanceServer> server = new pdf::PDFAppInstanceServer();
    QVERIFY(server->listen(serverName));
    connect(server, &pdf::PDFAppInstanceServer::openRequested, server, [&server]() { delete server.data(); });

    std::atomic<bool> isFinished = false;
    pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::Result::Failed;
    std::thread thread([&]()
    {
        result = pdf::PDFAppInstanceClient::send(serverName, pdf::PDFAppInstanceRequest(), 10000, nullptr);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 30000 * AppCoreTestHelper::getTimeoutFactor()));
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Delivered);
    QTRY_VERIFY(!server);
}

void AppCoreTest::instanceRequestGivenUp()
{
    // The event loop of the running instance is blocked longer than the starting process waits: that process starts
    // by itself with its files, so the request, which the server reads afterwards, must not open them a second time
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("givenup"));
    pdf::PDFAppInstanceServer server;
    QVERIFY(server.listen(serverName));
    QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
    QSignalSpy refusedSpy(&server, &pdf::PDFAppInstanceServer::requestRefused);

    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::Result::Delivered;
    std::thread thread([&]()
    {
        result = pdf::PDFAppInstanceClient::send(serverName, request, 300, nullptr);
    });
    // No event of the server is processed
    thread.join();
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Failed);

    // The connection is accepted and ends, nothing is opened
    QTest::qWait(300);
    QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 10000 * factor);
    QCOMPARE(openSpy.count(), 0);
    QCOMPARE(refusedSpy.count(), 0);

    // The process ends between the acknowledgment and its confirmation: it has not got the answer
    QLocalSocket silent;
    silent.connectToServer(serverName);
    QVERIFY(silent.waitForConnected(5000 * factor));
    silent.write(pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest(request)));
    silent.flush();
    bool ok = false;
    QString error;
    QVERIFY(AppCoreTestHelper::readReply(silent, 10000 * factor, &ok, &error));
    QVERIFY(ok);
    QTest::qWait(100);
    QCOMPARE(openSpy.count(), 0);
    silent.abort();
    QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 10000 * factor);
    QCOMPARE(openSpy.count(), 0);

    // The server receives the next request
    std::atomic<bool> isFinished = false;
    std::thread nextThread([&]()
    {
        result = pdf::PDFAppInstanceClient::send(serverName, request, 10000 * factor, nullptr);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(nextThread, isFinished, 30000 * factor));
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Delivered);
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 10000 * factor);
}

void AppCoreTest::instanceConfirmation()
{
    QVERIFY(pdf::PDFAppInstanceProtocol::isConfirmation(pdf::PDFAppInstanceProtocol::encodeConfirmation()));
    QVERIFY(!pdf::PDFAppInstanceProtocol::isConfirmation(QByteArray()));
    QVERIFY(!pdf::PDFAppInstanceProtocol::isConfirmation("not json"));
    QVERIFY(!pdf::PDFAppInstanceProtocol::isConfirmation("{\"version\": 2, \"confirmed\": false}"));
    QVERIFY(!pdf::PDFAppInstanceProtocol::isConfirmation("{\"version\": 99, \"confirmed\": true}"));

    const int factor = AppCoreTestHelper::getTimeoutFactor();
    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    const QByteArray message = pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest(request));
    bool ok = false;
    QString error;

    // The quitting starts between the acknowledgment and the confirmation: the process of the request ends, because its
    // files were taken, so the request waits for the answer of the user and it is opened, when the quitting is canceled
    {
        const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("confirmed"));
        pdf::PDFAppInstanceServer server;
        QVERIFY(server.listen(serverName));
        QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
        QLocalSocket socket;
        socket.connectToServer(serverName);
        QVERIFY(socket.waitForConnected(5000 * factor));
        socket.write(message);
        socket.flush();
        QVERIFY(AppCoreTestHelper::readReply(socket, 10000 * factor, &ok, &error));
        QVERIFY(ok);

        server.suspend();
        QCOMPARE(server.getHeldRequestCount(), 0);
        AppCoreTestHelper::confirm(socket);
        QTRY_COMPARE_WITH_TIMEOUT(server.getHeldRequestCount(), 1, 10000 * factor);
        QTest::qWait(100);
        QCOMPARE(openSpy.count(), 0);

        server.resume(5000 * factor, &error);
        QCOMPARE(openSpy.count(), 1);
        QCOMPARE(openSpy.at(0).at(0).value<pdf::PDFAppInstanceRequest>(), request);
        QCOMPARE(server.getHeldRequestCount(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(server.isListening(), 10000 * factor);
        QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 10000 * factor);
    }

    // The quitting is accepted between the acknowledgment and the confirmation: the end of the connection says it, so the
    // process, which confirms too late, starts by itself
    {
        const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("late"));
        pdf::PDFAppInstanceServer server;
        QVERIFY(server.listen(serverName));
        QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
        QLocalSocket socket;
        socket.connectToServer(serverName);
        QVERIFY(socket.waitForConnected(5000 * factor));
        socket.write(message);
        socket.flush();
        QVERIFY(AppCoreTestHelper::readReply(socket, 10000 * factor, &ok, &error));
        QVERIFY(ok);

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Request of another instance refused.*quitting"));
        server.quit();
        QTRY_COMPARE_WITH_TIMEOUT(socket.state(), QLocalSocket::UnconnectedState, 10000 * factor);
        QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 10000 * factor);
        QCOMPARE(openSpy.count(), 0);
    }

    // A process, which neither confirms nor closes, does not hold the connection for ever
    {
        const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("unconfirmed"));
        pdf::PDFAppInstanceServer server;
        server.setReadTimeout(200);
        QVERIFY(server.listen(serverName));
        QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
        QLocalSocket socket;
        socket.connectToServer(serverName);
        QVERIFY(socket.waitForConnected(5000 * factor));
        socket.write(message);
        socket.flush();
        QVERIFY(AppCoreTestHelper::readReply(socket, 10000 * factor, &ok, &error));
        QVERIFY(ok);
        QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 10000 * factor);
        QCOMPARE(openSpy.count(), 0);
    }
}

void AppCoreTest::guardCrossProcess()
{
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("cross"));
    QProcess* process = startChild({ QStringLiteral("--core-server"), serverName, QStringLiteral("0"), QStringLiteral("server") });
    QVERIFY2(waitForOutput(process, "listening", 30000 * factor).contains("listening"), "the child does not listen");

    // This process forwards to the child
    pdf::PDFAppInstanceServer server;
    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    request.page = 9;
    QString error;
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, request, &server, 10000 * factor, &error), pdf::PDFAppInstanceGuard::Result::Forwarded);
    QVERIFY(!server.isListening());

    const QByteArray output = waitForOutput(process, "request", 10000 * factor);
    QVERIFY2(output.contains(QStringLiteral("request %1 page 9").arg(m_existingFile).toUtf8()), output.constData());

    process->kill();
    process->waitForFinished(10000 * factor);
}

void AppCoreTest::guardStaleEndpoint()
{
    // A killed instance leaves its endpoint (a socket file on Unix)
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("stale"));
    QProcess* process = startChild({ QStringLiteral("--core-server"), serverName, QStringLiteral("0"), QStringLiteral("server") });
    QVERIFY(waitForOutput(process, "listening", 30000 * factor).contains("listening"));
    process->kill();
    QVERIFY(process->state() == QProcess::NotRunning || process->waitForFinished(10000 * factor));

    // The next instance becomes the server
    pdf::PDFAppInstanceServer server;
    QString error;
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, pdf::PDFAppInstanceRequest(), &server, 5000 * factor, &error), pdf::PDFAppInstanceGuard::Result::Listening);
    QVERIFY(server.isListening());

    // And it is reachable
    std::atomic<bool> isFinished = false;
    pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::Result::Failed;
    std::thread thread([&]()
    {
        result = pdf::PDFAppInstanceClient::send(serverName, pdf::PDFAppInstanceRequest(), 10000, nullptr);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 30000 * factor));
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Delivered);
}

void AppCoreTest::guardConcurrentStart()
{
    // Four processes start at once: exactly one listens, the others forward to it
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("concurrent"));
    const int processCount = 4;

    QList<QProcess*> processes;
    for (int i = 0; i < processCount; ++i)
    {
        processes << startChild({ QStringLiteral("--core-guard"), serverName, QString::number(6000 * factor), QString::number(i) });
    }

    int listening = 0;
    int forwarded = 0;
    int standalone = 0;
    int received = -1;
    for (QProcess* process : processes)
    {
        QVERIFY(process->state() == QProcess::NotRunning || process->waitForFinished(120000 * factor));
        const QByteArray output = process->readAllStandardOutput();
        switch (process->exitCode())
        {
            case 10:
                ++forwarded;
                break;
            case 20:
            {
                ++listening;
                const qsizetype index = output.indexOf("received=");
                QVERIFY2(index >= 0, output.constData());
                received = output.mid(index + 9).trimmed().toInt();
                break;
            }
            case 30:
                ++standalone;
                break;
            default:
                QFAIL(output.constData());
        }
    }

    qInfo("listening %d, forwarded %d, standalone %d, received %d", listening, forwarded, standalone, received);
    QCOMPARE(listening, 1);
    QCOMPARE(forwarded + standalone, processCount - 1);
    QCOMPARE(received, forwarded);
    qDeleteAll(processes);
}

void AppCoreTest::guardWithoutFiles()
{
    // Owner decision (decision 11): a start without files and --new-window forward
    // nothing; they take the name only, when it is free
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("nofiles"));
    QProcess* process = startChild({ QStringLiteral("--core-server"), serverName, QStringLiteral("0"), QStringLiteral("server") });
    QVERIFY(waitForOutput(process, "listening", 30000 * factor).contains("listening"));

    pdf::PDFAppInstanceRequest withFiles;
    withFiles.files << m_existingFile;

    pdf::PDFAppInstanceServer server;
    QString error;
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, pdf::PDFAppInstanceRequest(), &server, 5000 * factor, &error), pdf::PDFAppInstanceGuard::Result::Standalone);
    QVERIFY(!server.isListening());
    QVERIFY(!error.isEmpty());
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, withFiles, &server, 5000 * factor, &error, pdf::PDFAppInstanceGuard::Mode::ListenIfFree),
             pdf::PDFAppInstanceGuard::Result::Standalone);
    QVERIFY(!server.isListening());

    // Nothing has reached the running instance
    process->kill();
    QVERIFY(process->state() == QProcess::NotRunning || process->waitForFinished(10000 * factor));
    QVERIFY(!process->readAllStandardOutput().contains("request"));

    // A free name (here a stale endpoint of the killed process) is taken
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, withFiles, &server, 5000 * factor, &error, pdf::PDFAppInstanceGuard::Mode::ListenIfFree),
             pdf::PDFAppInstanceGuard::Result::Listening);
    QVERIFY(server.isListening());
}

void AppCoreTest::suspendAndResume()
{
    // The server stops listening at the start of the quitting and
    // listens again, when the user cancels it - unless a new instance took the name
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("suspend"));
    pdf::PDFAppInstanceServer first;
    QString error;
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, pdf::PDFAppInstanceRequest(), &first, 5000 * factor, &error), pdf::PDFAppInstanceGuard::Result::Listening);
    QSignalSpy firstSpy(&first, &pdf::PDFAppInstanceServer::openRequested);

    // A connection accepted before the suspension is kept: its request is held
    // without an answer while the application is quitting (the window may close)
    QLocalSocket pending;
    pending.connectToServer(serverName);
    QVERIFY(pending.waitForConnected(5000 * factor));

    first.suspend();
    QVERIFY(first.isSuspended());
    QVERIFY(!first.isListening());
    QVERIFY(!first.isQuitting());
    QCOMPARE(first.getRequestedServerName(), serverName);

    pending.write(pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest({ { m_existingFile }, 2, QString(), QStringList() })));
    pending.flush();
    QTRY_COMPARE_WITH_TIMEOUT(first.getHeldRequestCount(), 1, 10000 * factor);
    QTest::qWait(100);
    QCOMPARE(firstSpy.count(), 0);
    QCOMPARE(pending.bytesAvailable(), 0);

    // The quitting is canceled: the held request is acknowledged and opened by its
    // window; the server listens again - at once, or when its last connection has
    // closed (on Windows the open instance of the pipe holds the name)
    first.resume(5000 * factor, &error);
    QCOMPARE(first.getHeldRequestCount(), 0);
    bool ok = false;
    QString replyError;
    QVERIFY(AppCoreTestHelper::readReply(pending, 10000 * factor, &ok, &replyError));
    QVERIFY(ok);
    QCOMPARE(firstSpy.count(), 0);
    AppCoreTestHelper::confirm(pending);
    QTRY_COMPARE_WITH_TIMEOUT(firstSpy.count(), 1, 10000 * factor);
    QCOMPARE(firstSpy.at(0).at(0).value<pdf::PDFAppInstanceRequest>().page, 2);
    QTRY_COMPARE_WITH_TIMEOUT(first.getConnectionCount(), 0, 10000 * factor);
    QTRY_VERIFY_WITH_TIMEOUT(first.isListening(), 10000 * factor);
    QVERIFY(!first.isSuspended());

    // The quitting starts again: nobody listens now
    first.suspend();
    QVERIFY(first.isSuspended());
    QCOMPARE(pdf::PDFAppInstanceClient::send(serverName, pdf::PDFAppInstanceRequest(), 1000, &error), pdf::PDFAppInstanceClient::Result::NoServer);

    // A new instance takes the name while the first one is quitting
    pdf::PDFAppInstanceServer second;
    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    QCOMPARE(pdf::PDFAppInstanceGuard::start(serverName, request, &second, 5000 * factor, &error), pdf::PDFAppInstanceGuard::Result::Listening);

    // The quitting is canceled: the name is held, the first one runs without it
    QVERIFY(!first.resume(5000 * factor, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!first.isListening());
    QVERIFY(first.isSuspended());

    // The second one quits; the first one listens again and receives the files
    second.close();
    QVERIFY(first.resume(5000 * factor, &error));
    QVERIFY(first.isListening());
    QVERIFY(!first.isSuspended());
    QVERIFY(first.resume(5000 * factor, &error));

    std::atomic<bool> isFinished = false;
    pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::Result::Failed;
    std::thread thread([&]()
    {
        result = pdf::PDFAppInstanceClient::send(serverName, request, 10000 * factor, nullptr);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 30000 * factor));
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Delivered);
    QTRY_COMPARE_WITH_TIMEOUT(firstSpy.count(), 2, 10000 * factor);

    // Defensive cases
    pdf::PDFAppInstanceServer neverListened;
    QVERIFY(!neverListened.resume(100, &error));
    neverListened.suspend();
    QVERIFY(!neverListened.isSuspended());
    QVERIFY(!pdf::PDFAppInstanceGuard::resume(nullptr, 100, &error));
}

void AppCoreTest::quitRefusesRequests()
{
    // The quitting is accepted: requests held during the questions, messages still
    // being read and messages arriving later are refused, so the other processes
    // start by themselves - an acknowledged request would be lost with the window
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("quit"));
    pdf::PDFAppInstanceServer server;
    QVERIFY(server.listen(serverName));
    QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
    QSignalSpy refusedSpy(&server, &pdf::PDFAppInstanceServer::requestRefused);

    QLocalSocket held;
    held.connectToServer(serverName);
    QVERIFY(held.waitForConnected(5000 * factor));
    QLocalSocket silent;
    silent.connectToServer(serverName);
    QVERIFY(silent.waitForConnected(5000 * factor));
    QLocalSocket late;
    late.connectToServer(serverName);
    QVERIFY(late.waitForConnected(5000 * factor));

    server.suspend();
    QCOMPARE(server.getConnectionCount(), 3);
    held.write(pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest({ { m_existingFile }, 1, QString(), QStringList() })));
    held.flush();
    QTRY_COMPARE_WITH_TIMEOUT(server.getHeldRequestCount(), 1, 10000 * factor);

    // The held request and the silent connection are refused at once
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Request of another instance refused.*quitting"));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Request of another instance refused.*quitting"));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Request of another instance refused.*quitting"));
    server.quit();
    QVERIFY(server.isQuitting());
    QVERIFY(!server.isListening());
    QVERIFY(!server.isSuspended());
    QCOMPARE(server.getHeldRequestCount(), 0);

    for (QLocalSocket* socket : { &held, &silent, &late })
    {
        bool ok = true;
        QString error;
        QVERIFY(AppCoreTestHelper::readReply(*socket, 10000 * factor, &ok, &error));
        QVERIFY(!ok);
        QCOMPARE(error, QStringLiteral("The running instance is quitting."));
    }

    QTest::qWait(100);
    QCOMPARE(openSpy.count(), 0);
    QCOMPARE(refusedSpy.count(), 3);

    // The server does not listen again
    QString error;
    QVERIFY(!server.resume(1000, &error));
    QVERIFY(!server.isListening());
    QCOMPARE(pdf::PDFAppInstanceClient::send(serverName, pdf::PDFAppInstanceRequest(), 1000, &error), pdf::PDFAppInstanceClient::Result::NoServer);

    // A request held longer than the read timeout is refused (its process has
    // started by itself meanwhile)
    const QString busyName = AppCoreTestHelper::createServerName(QStringLiteral("busy"));
    pdf::PDFAppInstanceServer busy;
    busy.setReadTimeout(200);
    QVERIFY(busy.listen(busyName));
    QSignalSpy busyOpenSpy(&busy, &pdf::PDFAppInstanceServer::openRequested);
    QLocalSocket waiting;
    waiting.connectToServer(busyName);
    QVERIFY(waiting.waitForConnected(5000 * factor));
    busy.suspend();
    waiting.write(pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest({ { m_existingFile }, 1, QString(), QStringList() })));
    waiting.flush();
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Request of another instance refused.*busy"));
    bool ok = true;
    QVERIFY(AppCoreTestHelper::readReply(waiting, 10000 * factor, &ok, &error));
    QVERIFY(!ok);
    QCOMPARE(error, QStringLiteral("The running instance is busy."));

    // A canceled quitting then has nothing to open
    QVERIFY(busy.resume(5000 * factor, &error));
    QCOMPARE(busyOpenSpy.count(), 0);
    waiting.abort();
    QTRY_COMPARE_WITH_TIMEOUT(busy.getConnectionCount(), 0, 10000 * factor);

    // A held request, whose process has given up (disconnected), is not opened
    busy.setReadTimeout(60000);
    QLocalSocket givingUp;
    givingUp.connectToServer(busyName);
    QVERIFY(givingUp.waitForConnected(5000 * factor));
    QTRY_COMPARE_WITH_TIMEOUT(busy.getConnectionCount(), 1, 10000 * factor);
    busy.suspend();
    givingUp.write(pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest({ { m_existingFile }, 1, QString(), QStringList() })));
    givingUp.flush();
    QTRY_COMPARE_WITH_TIMEOUT(busy.getHeldRequestCount(), 1, 10000 * factor);
    givingUp.abort();
    QTRY_COMPARE_WITH_TIMEOUT(busy.getHeldRequestCount(), 0, 10000 * factor);
    QVERIFY(busy.resume(5000 * factor, &error));
    QCOMPARE(busyOpenSpy.count(), 0);
}

void AppCoreTest::suspendResumeDetails()
{
    // Review of the suspend / resume / quit state machine
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QByteArray message = pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest({ { m_existingFile }, 1, QString(), QStringList() }));
    QString error;

    // A canceled quitting with a connection, whose message has not come yet: resume
    // does not block (Windows: probing the name of the own open pipe would wait
    // 5 s in QLocalSocket::connectToServer), the server listens again at once or
    // when the connection has closed
    {
        const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("open"));
        pdf::PDFAppInstanceServer server;
        QVERIFY(server.listen(serverName));
        QLocalSocket silent;
        silent.connectToServer(serverName);
        QVERIFY(silent.waitForConnected(5000 * factor));
        QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 1, 10000 * factor);
        server.suspend();

        QElapsedTimer timer;
        timer.start();
        const bool isListening = server.resume(5000 * factor, &error);
        QVERIFY2(timer.elapsed() < 2000 * factor, qPrintable(QStringLiteral("resume took %1 ms").arg(timer.elapsed())));
#if defined(Q_OS_WIN)
        QVERIFY(!isListening);
        QVERIFY(server.isSuspended());
#else
        QVERIFY(isListening);
#endif
        silent.abort();
        QTRY_VERIFY_WITH_TIMEOUT(server.isListening(), 10000 * factor);
        QVERIFY(!server.isSuspended());
    }

    // The quitting starts again after a canceled one, which has not listened again
    // (another server holds the name, a connection is open): the requests are held
    // again and the server does not listen during the questions
    {
        const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("again"));
        pdf::PDFAppInstanceServer first;
        QVERIFY(first.listen(serverName));
        QSignalSpy openSpy(&first, &pdf::PDFAppInstanceServer::openRequested);
        QLocalSocket pending;
        pending.connectToServer(serverName);
        QVERIFY(pending.waitForConnected(5000 * factor));
        QTRY_COMPARE_WITH_TIMEOUT(first.getConnectionCount(), 1, 10000 * factor);
        first.suspend();

        pdf::PDFAppInstanceServer other;
        QVERIFY(other.listen(serverName));
        QVERIFY(!first.resume(5000 * factor, &error));
        QVERIFY(first.isSuspended());
        other.close();

        first.suspend();
        QVERIFY(first.isSuspended());
        pending.write(message);
        pending.flush();
        QTRY_COMPARE_WITH_TIMEOUT(first.getHeldRequestCount(), 1, 10000 * factor);
        QTest::qWait(100);
        QCOMPARE(openSpy.count(), 0);
        QVERIFY(!first.isListening());

        // Canceled again: the held request is opened, the server listens again
        first.resume(5000 * factor, &error);
        bool ok = false;
        QVERIFY(AppCoreTestHelper::readReply(pending, 10000 * factor, &ok, &error));
        QVERIFY(ok);
        AppCoreTestHelper::confirm(pending);
        QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 10000 * factor);
        QTRY_VERIFY_WITH_TIMEOUT(first.isListening(), 10000 * factor);
    }

    // A slot of openRequested starts the quitting again (suspend): the other held
    // requests stay held and the server does not listen
    {
        const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("nested"));
        pdf::PDFAppInstanceServer server;
        QVERIFY(server.listen(serverName));
        QLocalSocket a;
        QLocalSocket b;
        a.connectToServer(serverName);
        b.connectToServer(serverName);
        QVERIFY(a.waitForConnected(5000 * factor));
        QVERIFY(b.waitForConnected(5000 * factor));
        QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 2, 10000 * factor);
        server.suspend();
        a.write(message);
        a.flush();
        b.write(message);
        b.flush();
        QTRY_COMPARE_WITH_TIMEOUT(server.getHeldRequestCount(), 2, 10000 * factor);

        int opened = 0;
        QMetaObject::Connection connection = connect(&server, &pdf::PDFAppInstanceServer::openRequested, &server, [&server, &opened]()
        {
            ++opened;
            server.suspend();
        });
        QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
        server.resume(5000 * factor, &error);
        for (QLocalSocket* socket : { &a, &b })
        {
            bool ok = false;
            QVERIFY(AppCoreTestHelper::readReply(*socket, 10000 * factor, &ok, &error));
            QVERIFY(ok);
        }
        AppCoreTestHelper::confirm(a);
        AppCoreTestHelper::confirm(b);
        QTRY_COMPARE_WITH_TIMEOUT(opened, 1, 10000 * factor);
        QTRY_COMPARE_WITH_TIMEOUT(server.getHeldRequestCount(), 1, 10000 * factor);
        QTest::qWait(100);
        QCOMPARE(opened, 1);
        QCOMPARE(server.getHeldRequestCount(), 1);
        QVERIFY(!server.isListening());
        QVERIFY(server.isSuspended());
        disconnect(connection);

        server.resume(5000 * factor, &error);
        QCOMPARE(opened, 1);
        QCOMPARE(openSpy.count(), 2);
        QCOMPARE(server.getHeldRequestCount(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(server.isListening(), 10000 * factor);
    }

    // A held request is refused before its process gives up (the client waits the
    // read timeout from its connection), so the process does not wait to the end of
    // its time limit
    {
        const int readTimeout = 2000 * factor;
        const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("margin"));
        pdf::PDFAppInstanceServer server;
        server.setReadTimeout(readTimeout);
        QVERIFY(server.listen(serverName));
        QLocalSocket client;
        QElapsedTimer sinceConnection;
        sinceConnection.start();
        client.connectToServer(serverName);
        QVERIFY(client.waitForConnected(5000 * factor));
        QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 1, 10000 * factor);
        server.suspend();
        QTest::qWait(readTimeout / 4);
        client.write(message);
        client.flush();

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Request of another instance refused.*busy"));
        bool ok = true;
        QVERIFY(AppCoreTestHelper::readReply(client, 10000 * factor, &ok, &error));
        QVERIFY(!ok);
        QCOMPARE(error, QStringLiteral("The running instance is busy."));
        QVERIFY2(sinceConnection.elapsed() < readTimeout, qPrintable(QStringLiteral("refused after %1 ms").arg(sinceConnection.elapsed())));
    }
}

void AppCoreTest::instanceBusyPipe()
{
    // A suspended server (questions of the quitting) with an open connection: on
    // Windows the connection holds the name of the pipe, but no instance of it is
    // free. QLocalSocket::connectToServer would wait there 5 s (WaitNamedPipe) and
    // ignore the time limit of the client, so a starting process would wait 5 s
    // before it starts by itself.
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("busypipe"));
    pdf::PDFAppInstanceServer server;
    QVERIFY(server.listen(serverName));
    QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);
    QLocalSocket open;
    open.connectToServer(serverName);
    QVERIFY(open.waitForConnected(5000 * factor));
    QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 1, 10000 * factor);
    server.suspend();

    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    const int timeout = 1000;
    QString error;

    QElapsedTimer timer;
    timer.start();
    const pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::send(serverName, request, timeout, &error);
    qInfo("send to the busy pipe: %lld ms", timer.elapsed());
    QVERIFY2(timer.elapsed() < 1500 * factor, qPrintable(QStringLiteral("send took %1 ms").arg(timer.elapsed())));
#if defined(Q_OS_WIN)
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Failed);
    QVERIFY(!error.isEmpty());
#else
    // The suspension has removed the socket file
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::NoServer);
#endif

    // The guard of a starting process with files: the process starts by itself (on
    // Windows never as a second server of the name)
    pdf::PDFAppInstanceServer second;
    timer.restart();
    const pdf::PDFAppInstanceGuard::Result startResult = pdf::PDFAppInstanceGuard::start(serverName, request, &second, timeout, &error);
    qInfo("start with files at the busy pipe: %lld ms", timer.elapsed());
    QVERIFY2(timer.elapsed() < 1500 * factor, qPrintable(QStringLiteral("start took %1 ms").arg(timer.elapsed())));
#if defined(Q_OS_WIN)
    QCOMPARE(startResult, pdf::PDFAppInstanceGuard::Result::Standalone);
    QVERIFY(!second.isListening());
#else
    QCOMPARE(startResult, pdf::PDFAppInstanceGuard::Result::Listening);
    second.close();
#endif

    // The time limit of the application (main.cpp): a process started during the
    // questions of the quitting waits for the busy pipe at most PIPE_WAIT_LIMIT, not
    // the whole time limit of the exchange (it waited 5 s before it started by itself)
    const int defaultTimeout = pdf::PDFAppInstanceClient::DEFAULT_TIMEOUT;
    const int waitLimit = pdf::PDFAppInstanceClient::PIPE_WAIT_LIMIT;
    QVERIFY(waitLimit + 500 < defaultTimeout);
    timer.restart();
    const pdf::PDFAppInstanceClient::Result defaultSendResult = pdf::PDFAppInstanceClient::send(serverName, request, defaultTimeout, &error);
    qInfo("send with the default time limit to the busy pipe: %lld ms", timer.elapsed());
    QVERIFY2(timer.elapsed() < (waitLimit + 500) * factor, qPrintable(QStringLiteral("send took %1 ms").arg(timer.elapsed())));
    timer.restart();
    const pdf::PDFAppInstanceGuard::Result defaultStartResult = pdf::PDFAppInstanceGuard::start(serverName, request, &second, defaultTimeout, &error);
    qInfo("start with files and the default time limit at the busy pipe: %lld ms", timer.elapsed());
    QVERIFY2(timer.elapsed() < (waitLimit + 500) * factor, qPrintable(QStringLiteral("start took %1 ms").arg(timer.elapsed())));
#if defined(Q_OS_WIN)
    QCOMPARE(defaultSendResult, pdf::PDFAppInstanceClient::Result::Failed);
    QCOMPARE(defaultStartResult, pdf::PDFAppInstanceGuard::Result::Standalone);
    QVERIFY(!second.isListening());
#else
    QCOMPARE(defaultSendResult, pdf::PDFAppInstanceClient::Result::NoServer);
    QCOMPARE(defaultStartResult, pdf::PDFAppInstanceGuard::Result::Listening);
    second.close();
#endif

    // A start without files probes the name only
    timer.restart();
    const pdf::PDFAppInstanceGuard::Result probeResult = pdf::PDFAppInstanceGuard::start(serverName, pdf::PDFAppInstanceRequest(), &second, timeout, &error);
    qInfo("start without files at the busy pipe: %lld ms", timer.elapsed());
    QVERIFY2(timer.elapsed() < 1500 * factor, qPrintable(QStringLiteral("start took %1 ms").arg(timer.elapsed())));
#if defined(Q_OS_WIN)
    QCOMPARE(probeResult, pdf::PDFAppInstanceGuard::Result::Standalone);
    QVERIFY(!second.isListening());
#else
    QCOMPARE(probeResult, pdf::PDFAppInstanceGuard::Result::Listening);
    second.close();
#endif

    // The quitting is canceled and the connection closes: the server listens again
    // and receives the files
    open.abort();
    server.resume(5000 * factor, &error);
    QTRY_VERIFY_WITH_TIMEOUT(server.isListening(), 10000 * factor);
    std::atomic<bool> isFinished = false;
    pdf::PDFAppInstanceClient::Result delivered = pdf::PDFAppInstanceClient::Result::Failed;
    std::jthread thread([&]()
    {
        delivered = pdf::PDFAppInstanceClient::send(serverName, request, 10000 * factor, nullptr);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 30000 * factor));
    QCOMPARE(delivered, pdf::PDFAppInstanceClient::Result::Delivered);
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 10000 * factor);

#if defined(Q_OS_WIN)
    // A live server, whose instances of the pipe are all taken, creates a new one
    // from its event loop: the client waits for it within its time limit
    const QString liveName = AppCoreTestHelper::createServerName(QStringLiteral("livebusy"));
    QLocalServer live;
    live.setListenBacklogSize(1);
    QVERIFY(live.listen(liveName));
    QLocalSocket first;
    first.connectToServer(liveName);
    QVERIFY(first.waitForConnected(5000 * factor));

    isFinished = false;
    pdf::PDFAppInstanceClient::Result waited = pdf::PDFAppInstanceClient::Result::Failed;
    std::jthread waitingThread([&]()
    {
        waited = pdf::PDFAppInstanceClient::send(liveName, request, 20000 * factor, nullptr);
        isFinished = true;
    });

    // No event of the server is processed: the only instance stays taken
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    QVERIFY(!isFinished);

    QList<QLocalSocket*> accepted;
    QHash<QLocalSocket*, QByteArray> buffers;
    bool isAnswered = false;
    QDeadlineTimer deadline(30000 * factor);
    while (!isFinished && !deadline.hasExpired())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        while (live.hasPendingConnections())
        {
            accepted << live.nextPendingConnection();
        }

        for (QLocalSocket* socket : accepted)
        {
            QByteArray& buffer = buffers[socket];
            buffer += socket->readAll();
            QByteArray payload;
            if (!isAnswered && pdf::PDFAppInstanceProtocol::readFrame(buffer, pdf::PDFAppInstanceProtocol::MAXIMUM_MESSAGE_SIZE, &payload) == pdf::PDFAppInstanceProtocol::FrameResult::Complete)
            {
                isAnswered = true;
                socket->write(pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeReply(true, QString())));
                socket->flush();
            }
        }
    }
    waitingThread.join();
    QVERIFY(isAnswered);
    QCOMPARE(waited, pdf::PDFAppInstanceClient::Result::Delivered);

    // A name without a server: the wait ends at once
    timer.restart();
    QCOMPARE(pdf::PDFAppInstanceClient::send(AppCoreTestHelper::createServerName(QStringLiteral("nobody")), request, 5000 * factor, &error),
             pdf::PDFAppInstanceClient::Result::NoServer);
    QVERIFY(timer.elapsed() < 1000 * factor);
#endif
}

void AppCoreTest::resumeWhileLocked()
{
    // The user cancels the quitting, while a starting process decides under the lock
    // of the instances: the window never waits for the lock, the server listens again
    // from the event loop, when the lock is free
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("locked"));
    const QByteArray message = pdf::PDFAppInstanceProtocol::createFrame(pdf::PDFAppInstanceProtocol::encodeRequest({ { m_existingFile }, 4, QString(), QStringList() }));
    const int retryInterval = pdf::PDFAppInstanceServer::RETRY_INTERVAL;
    const int retryLimit = 5000 * factor;
    QProcess* locker = startChild({ QStringLiteral("--core-lock"), serverName });
    QVERIFY(locker->waitForStarted(30000 * factor));
    QString error;

    pdf::PDFAppInstanceServer server;
    QVERIFY(server.listen(serverName));
    QSignalSpy openSpy(&server, &pdf::PDFAppInstanceServer::openRequested);

    // Resume returns at once and the server listens later
    server.suspend();
    QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
    QElapsedTimer timer;
    timer.start();
    QVERIFY(!server.resume(retryLimit, &error));
    qInfo("resume with the lock held: %lld ms", timer.elapsed());
    QVERIFY2(timer.elapsed() < 500 * factor, qPrintable(QStringLiteral("resume took %1 ms").arg(timer.elapsed())));
    QVERIFY(!error.isEmpty());
    QVERIFY(server.isSuspended());
    QTest::qWait(3 * retryInterval);
    QVERIFY(!server.isListening());
    QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
    QTRY_VERIFY_WITH_TIMEOUT(server.isListening(), 10000 * factor);
    QVERIFY(!server.isSuspended());

    // A request held during the questions is opened at once, although the lock is
    // held; the server listens again, when the lock is free (on Windows also only
    // after its connection has closed)
    QLocalSocket pending;
    pending.connectToServer(serverName);
    QVERIFY(pending.waitForConnected(5000 * factor));
    QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 1, 10000 * factor);
    server.suspend();
    pending.write(message);
    pending.flush();
    QTRY_COMPARE_WITH_TIMEOUT(server.getHeldRequestCount(), 1, 10000 * factor);
    QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
    timer.restart();
    QVERIFY(!server.resume(retryLimit, &error));
    qInfo("resume with the lock held and a held request: %lld ms", timer.elapsed());
    QVERIFY2(timer.elapsed() < 500 * factor, qPrintable(QStringLiteral("resume took %1 ms").arg(timer.elapsed())));
    bool ok = false;
    QVERIFY(AppCoreTestHelper::readReply(pending, 10000 * factor, &ok, &error));
    QVERIFY(ok);
    AppCoreTestHelper::confirm(pending);
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 10000 * factor);
    QCOMPARE(openSpy.at(0).at(0).value<pdf::PDFAppInstanceRequest>().page, 4);
    QTRY_COMPARE_WITH_TIMEOUT(server.getConnectionCount(), 0, 10000 * factor);
    QTest::qWait(3 * retryInterval);
    QVERIFY(!server.isListening());
    QVERIFY(server.isSuspended());
    QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
    QTRY_VERIFY_WITH_TIMEOUT(server.isListening(), 10000 * factor);
    QVERIFY(!server.isSuspended());

    // The quitting starts again during the attempts: the server does not listen
    // during the questions, the next canceling tries again
    server.suspend();
    QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
    QVERIFY(!server.resume(retryLimit, &error));
    server.suspend();
    QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
    QTest::qWait(3 * retryInterval);
    QVERIFY(!server.isListening());
    QVERIFY(server.isSuspended());
    QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
    QVERIFY(!server.resume(retryLimit, &error));
    QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
    QTRY_VERIFY_WITH_TIMEOUT(server.isListening(), 10000 * factor);

    // A request of another process reaches the server again
    std::atomic<bool> isFinished = false;
    pdf::PDFAppInstanceClient::Result result = pdf::PDFAppInstanceClient::Result::Failed;
    pdf::PDFAppInstanceRequest request;
    request.files << m_existingFile;
    std::jthread thread([&]()
    {
        result = pdf::PDFAppInstanceClient::send(serverName, request, 10000 * factor, nullptr);
        isFinished = true;
    });
    QVERIFY(AppCoreTestHelper::waitForThread(thread, isFinished, 30000 * factor));
    QCOMPARE(result, pdf::PDFAppInstanceClient::Result::Delivered);
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 2, 10000 * factor);

    // The quitting is accepted during the attempts: the server never listens again
    server.suspend();
    QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
    QVERIFY(!server.resume(retryLimit, &error));
    server.quit();
    QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
    QTest::qWait(3 * retryInterval);
    QVERIFY(!server.isListening());
    QVERIFY(server.isQuitting());

    // The attempts end after their time limit
    pdf::PDFAppInstanceServer limited;
    QVERIFY(limited.listen(serverName));
    limited.suspend();
    QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
    QVERIFY(!limited.resume(2 * retryInterval, &error));
    QTest::qWait(5 * retryInterval);
    QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
    QTest::qWait(3 * retryInterval);
    QVERIFY(!limited.isListening());
    QVERIFY(limited.isSuspended());
    QVERIFY(limited.resume(retryLimit, &error));

    // Another instance takes the name during the attempts: they end, the server
    // runs without the forwarding
    limited.suspend();
    QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
    QVERIFY(!limited.resume(retryLimit, &error));
    pdf::PDFAppInstanceServer other;
    QVERIFY(other.listen(serverName));
    QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
    QTest::qWait(3 * retryInterval);
    QVERIFY(!limited.isListening());
    QVERIFY(limited.isSuspended());
    other.close();

    // The server is deleted during the attempts
    {
        pdf::PDFAppInstanceServer* deleted = new pdf::PDFAppInstanceServer();
        QVERIFY(deleted->listen(serverName));
        deleted->suspend();
        QVERIFY(sendLockerCommand(locker, "lock", "lock-acquired", 30000 * factor));
        QVERIFY(!deleted->resume(retryLimit, &error));
        delete deleted;
        QVERIFY(sendLockerCommand(locker, "unlock", "lock-released", 30000 * factor));
        QTest::qWait(3 * retryInterval);
    }

    locker->closeWriteChannel();
    QVERIFY(locker->waitForFinished(30000 * factor));
    QCOMPARE(locker->exitCode(), 0);
    delete locker;
}

void AppCoreTest::logs()
{
    const QString directory = m_directory.filePath(QStringLiteral("logs"));
    pdf::PDFAppLogOptions options;
    options.directory = directory;

    const QDateTime now(QDate(2026, 10, 19), QTime(12, 0));
    pdf::PDFAppLog::setCurrentDateTimeForTesting(now);
    QVERIFY(pdf::PDFAppLog::install(options));
    QVERIFY(pdf::PDFAppLog::isInstalled());
    QCOMPARE(pdf::PDFAppLog::getLogDirectory(), directory);
    const QString fileName = QDir(directory).filePath(QStringLiteral("pdf4qt-2026-10-19.log"));
    QCOMPARE(pdf::PDFAppLog::getCurrentLogFile(), fileName);

    // Messages of more threads
    qInfo("log message from the main thread");
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
    {
        threads.emplace_back([i]()
        {
            for (int j = 0; j < 50; ++j)
            {
                qDebug("thread %d message %d", i, j);
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    qWarning("warning\nwith two lines");

    // Untrusted texts cannot forge a line of the log (next lines are indented,
    // control characters replaced)
    qWarning("forging\n2026-10-19T12:00:00.000 [info] forged one\r2026-10-19T12:00:00.000 [info] forged two\x01" "end");
    pdf::PDFAppLog::flush();

    QFile file(fileName);
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString content = QString::fromUtf8(file.readAll());
    QVERIFY(content.contains(QStringLiteral("[info] log message from the main thread")));
    QVERIFY(content.contains(QStringLiteral("[warning] warning")));
    QVERIFY(content.contains(QStringLiteral("2026-10-19T12:00:00.000")));
    for (int i = 0; i < 4; ++i)
    {
        QVERIFY(content.contains(QStringLiteral("thread %1 message 49").arg(i)));
    }
    QCOMPARE(content.count(QStringLiteral("[debug] thread")), 200);
    // Whole lines with the id of the process: more instances append to the file of
    // the day (review RPKT 95c)
    const QString linePrefix = QStringLiteral("2026-10-19T12:00:00.000 [%1] [").arg(QCoreApplication::applicationPid());
    QVERIFY(content.contains(linePrefix + QStringLiteral("info] log message from the main thread")));
    for (const QString& line : content.split(QLatin1Char('\n')))
    {
        QVERIFY2(line.isEmpty() || line.startsWith(linePrefix) || line.startsWith(QStringLiteral("    ")), qPrintable(line));
        QVERIFY2(!line.startsWith(QStringLiteral("2026-10-19T12:00:00.000 [info] forged")), qPrintable(line));
        QVERIFY(!line.contains(QChar(1)) && !line.contains(QLatin1Char('\r')));
        QVERIFY(!line.contains(QStringLiteral("end")) || line.contains(QStringLiteral("forged two") + QChar(0xFFFD) + QStringLiteral("end")));
    }
    QVERIFY(content.contains(QStringLiteral("\n    2026-10-19T12:00:00.000 [info] forged two")));

#if defined(Q_OS_UNIX)
    // The folder created for the logs is accessible only by the user
    QVERIFY(!(QFile::permissions(directory) & (QFileDevice::ReadGroup | QFileDevice::ReadOther | QFileDevice::ExeGroup | QFileDevice::ExeOther)));
#endif

    // Folder of the logs (owner decision): Linux the state directory of XDG
    {
        const QByteArray dataDirectory = qgetenv("PDF4QT_APP_DATA_DIRECTORY");
        qunsetenv("PDF4QT_APP_DATA_DIRECTORY");
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
        QCOMPARE(pdf::PDFAppPaths::getLogDirectory(), QDir(QStandardPaths::writableLocation(QStandardPaths::StateLocation)).filePath(QStringLiteral("logs")));
#else
        QCOMPARE(pdf::PDFAppPaths::getLogDirectory(), QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("logs")));
#endif
        qputenv("PDF4QT_APP_DATA_DIRECTORY", m_directory.path().toUtf8());
        QCOMPARE(pdf::PDFAppPaths::getLogDirectory(), QDir(m_directory.path()).filePath(QStringLiteral("logs")));
        QCOMPARE(pdf::PDFAppPaths::getDatabaseFilePath(), QDir(m_directory.path()).filePath(QStringLiteral("pdf4qt-%1.db").arg(pdf::PDFDatabaseSchema::getCurrentVersion())));
        if (dataDirectory.isNull())
        {
            qunsetenv("PDF4QT_APP_DATA_DIRECTORY");
        }
        else
        {
            qputenv("PDF4QT_APP_DATA_DIRECTORY", dataDirectory);
        }
    }

    pdf::PDFAppLog::uninstall();
    QVERIFY(!pdf::PDFAppLog::isInstalled());

    // A removed log has no folder and no file (About shows no folder of it)
    QVERIFY(pdf::PDFAppLog::getLogDirectory().isEmpty());
    QVERIFY(pdf::PDFAppLog::getCurrentLogFile().isEmpty());
    pdf::PDFAppLog::uninstall();
    QVERIFY(pdf::PDFAppLog::getLogDirectory().isEmpty());

    // Installed again: the folder of the new installation
    QVERIFY(pdf::PDFAppLog::install(options));
    QCOMPARE(pdf::PDFAppLog::getLogDirectory(), directory);
    pdf::PDFAppLog::uninstall();
    QVERIFY(pdf::PDFAppLog::getLogDirectory().isEmpty());
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime());

    QCOMPARE(pdf::PDFAppLog::getFileDate(QStringLiteral("pdf4qt-2026-01-02.log")), QDate(2026, 1, 2));
    QVERIFY(!pdf::PDFAppLog::getFileDate(QStringLiteral("pdf4qt-2026-13-02.log")).isValid());
    QVERIFY(!pdf::PDFAppLog::getFileDate(QStringLiteral("other.log")).isValid());
}

void AppCoreTest::logRotationAndRetention()
{
    const QString directory = m_directory.filePath(QStringLiteral("rotation"));
    QDir().mkpath(directory);

    // Old files and a foreign file
    for (int day = 1; day <= 12; ++day)
    {
        QFile file(QDir(directory).filePath(pdf::PDFAppLog::getFileName(QDate(2026, 10, day))));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("old\n");
    }
    QFile foreign(QDir(directory).filePath(QStringLiteral("notes.txt")));
    QVERIFY(foreign.open(QIODevice::WriteOnly));
    foreign.close();

    pdf::PDFAppLogOptions options;
    options.directory = directory;
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime(QDate(2026, 10, 12), QTime(23, 59)));
    QVERIFY(pdf::PDFAppLog::install(options));

    // 7 days are kept: 6. 10. - 12. 10.
    QStringList files = QDir(directory).entryList(QStringList() << QStringLiteral("pdf4qt-*.log"), QDir::Files, QDir::Name);
    QCOMPARE(files.size(), 7);
    QCOMPARE(files.first(), QStringLiteral("pdf4qt-2026-10-06.log"));
    QVERIFY(QFile::exists(foreign.fileName()));

    // Midnight: a new file, the oldest one is deleted
    qInfo("before midnight");
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime(QDate(2026, 10, 13), QTime(0, 1)));
    qInfo("after midnight");
    QCOMPARE(pdf::PDFAppLog::getCurrentLogFile(), QDir(directory).filePath(QStringLiteral("pdf4qt-2026-10-13.log")));
    files = QDir(directory).entryList(QStringList() << QStringLiteral("pdf4qt-*.log"), QDir::Files, QDir::Name);
    QCOMPARE(files.size(), 7);
    QCOMPARE(files.first(), QStringLiteral("pdf4qt-2026-10-07.log"));
    pdf::PDFAppLog::uninstall();
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime());

    QFile today(QDir(directory).filePath(QStringLiteral("pdf4qt-2026-10-13.log")));
    QVERIFY(today.open(QIODevice::ReadOnly));
    const QByteArray content = today.readAll();
    QVERIFY(content.contains("after midnight"));
    QVERIFY(!content.contains("before midnight"));

    // Cleanup by the size: the oldest files go first, never the file of the day
    const QString sizeDirectory = m_directory.filePath(QStringLiteral("size"));
    QDir().mkpath(sizeDirectory);
    for (int day = 1; day <= 5; ++day)
    {
        QFile file(QDir(sizeDirectory).filePath(pdf::PDFAppLog::getFileName(QDate(2026, 10, day))));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(1000, 'x'));
    }
    const QStringList deleted = pdf::PDFAppLog::cleanup(sizeDirectory, QDate(2026, 10, 5), 7, 2500);
    QCOMPARE(deleted.size(), 3);
    files = QDir(sizeDirectory).entryList(QStringList() << QStringLiteral("pdf4qt-*.log"), QDir::Files, QDir::Name);
    QCOMPARE(files, QStringList({ "pdf4qt-2026-10-04.log", "pdf4qt-2026-10-05.log" }));

    // The clock was set back: a file of a later date sorts after the file of the day,
    // which is still never deleted by the size (it alone is within the limit)
    const QString futureDirectory = m_directory.filePath(QStringLiteral("size-future"));
    QDir().mkpath(futureDirectory);
    for (const QDate& date : { QDate(2026, 10, 5), QDate(2026, 10, 6) })
    {
        QFile file(QDir(futureDirectory).filePath(pdf::PDFAppLog::getFileName(date)));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(1000, 'x'));
    }
    const QString todayPath = QDir(futureDirectory).filePath(pdf::PDFAppLog::getFileName(QDate(2026, 10, 5)));
    QVERIFY(!pdf::PDFAppLog::cleanup(futureDirectory, QDate(2026, 10, 5), 7, 1500).contains(todayPath));
    QVERIFY(QFile::exists(todayPath));

    // The file of the day alone over the limit is deleted
    QVERIFY(pdf::PDFAppLog::cleanup(sizeDirectory, QDate(2026, 10, 5), 7, 500).size() == 2);
    QVERIFY(pdf::PDFAppLog::cleanup(QString(), QDate(2026, 10, 5), 7, 500).isEmpty());
    QVERIFY(pdf::PDFAppLog::cleanup(sizeDirectory, QDate(), 7, 500).isEmpty());
}

void AppCoreTest::logSizeLimit()
{
    const QString directory = m_directory.filePath(QStringLiteral("limit"));
    QDir().mkpath(directory);
    {
        QFile file(QDir(directory).filePath(pdf::PDFAppLog::getFileName(QDate(2026, 10, 18))));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(6000, 'x'));
    }

    pdf::PDFAppLogOptions options;
    options.directory = directory;
    options.maximumTotalSize = 10000;
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime(QDate(2026, 10, 19), QTime(8, 0)));
    QVERIFY(pdf::PDFAppLog::install(options));
    for (int i = 0; i < 500; ++i)
    {
        qInfo("message number %d of the size test", i);
    }
    pdf::PDFAppLog::uninstall();
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime());

    qint64 totalSize = 0;
    for (const QFileInfo& info : QDir(directory).entryInfoList(QDir::Files))
    {
        totalSize += info.size();
    }
    QVERIFY2(totalSize <= 10000 + 500, qPrintable(QString::number(totalSize)));

    QFile file(QDir(directory).filePath(QStringLiteral("pdf4qt-2026-10-19.log")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray content = file.readAll();
    QVERIFY(content.contains("message number 0 "));
    QVERIFY(!content.contains("message number 499 "));
    QVERIFY(content.contains("size limit"));
}

void AppCoreTest::logPortable()
{
    const QString directory = m_directory.filePath(QStringLiteral("portablelogs"));
    pdf::PDFAppLogOptions options;
    options.directory = directory;
    options.portable = true;
    QVERIFY(!pdf::PDFAppLog::install(options));
    QVERIFY(pdf::PDFAppLog::isInstalled());
    qInfo("portable message");
    QVERIFY(pdf::PDFAppLog::getCurrentLogFile().isEmpty());
    QVERIFY(pdf::PDFAppLog::getLogDirectory().isEmpty());
    pdf::PDFAppLog::uninstall();
    QVERIFY(!QDir(directory).exists());
}

void AppCoreTest::logMessageLimit()
{
    // PDFAppLogMessageLimit: while a scope of 100 messages lives in a thread, the first 100 messages of that thread
    // are written as without it and the others dropped; when it ends, one warning says how many were dropped (250 -
    // 100 = 150). Another thread, which writes 50 messages meanwhile (both threads wait for each other inside the
    // scope), is not limited; a scope inside the scope counts against both (a message passes only when both have
    // room); after the scope a message passes again; a scope without a dropped message writes no line.
    const QString directory = m_directory.filePath(QStringLiteral("limitedlogs"));
    pdf::PDFAppLogOptions options;
    options.directory = directory;
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime(QDate(2026, 10, 20), QTime(9, 0)));
    QVERIFY(pdf::PDFAppLog::install(options));

    QSemaphore scopeEntered;
    QSemaphore otherDone;
    int passed = -1;
    int dropped = -1;
    int innerPassed = -1;
    std::thread limited([&]()
    {
        {
            pdf::PDFAppLogMessageLimit limit(100);
            scopeEntered.release();
            otherDone.acquire();
            for (int i = 0; i < 240; ++i)
            {
                qInfo("limited message %d.", i);
            }
            {
                // 10 more: the outer scope is full - dropped by both
                pdf::PDFAppLogMessageLimit inner(5);
                for (int i = 240; i < 250; ++i)
                {
                    qInfo("limited message %d.", i);
                }
                innerPassed = inner.getPassedCount();
            }
            passed = limit.getPassedCount();
            dropped = limit.getDroppedCount();
        }
        qInfo("after the scope.");
        {
            pdf::PDFAppLogMessageLimit unused(100);
            qInfo("within a scope with room.");
        }
    });
    std::thread other([&]()
    {
        scopeEntered.acquire();
        for (int i = 0; i < 50; ++i)
        {
            qInfo("other message %d.", i);
        }
        otherDone.release();
    });
    other.join();
    limited.join();
    pdf::PDFAppLog::flush();
    const QString fileName = pdf::PDFAppLog::getCurrentLogFile();
    pdf::PDFAppLog::uninstall();
    pdf::PDFAppLog::setCurrentDateTimeForTesting(QDateTime());

    QCOMPARE(passed, 100);
    // The summary line of the inner scope (10 dropped) is a message of the outer one: dropped too
    QCOMPARE(dropped, 151);
    QCOMPARE(innerPassed, 0);

    QFile file(fileName);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString content = QString::fromUtf8(file.readAll());
    QCOMPARE(content.count(QStringLiteral("limited message ")), 100);
    QVERIFY(content.contains(QStringLiteral("limited message 99.")));
    QVERIFY(!content.contains(QStringLiteral("limited message 100.")));
    QCOMPARE(content.count(QStringLiteral("other message ")), 50);
    QCOMPARE(content.count(QStringLiteral("messages of this thread were left out of the log")), 1);
    QVERIFY(content.contains(QStringLiteral("[warning] 151 messages of this thread were left out of the log (more than 100 messages of one operation).")));
    QVERIFY(content.contains(QStringLiteral("after the scope.")));
    QVERIFY(content.contains(QStringLiteral("within a scope with room.")));
}

void AppCoreTest::certificateDirectories()
{
    // Step 5 (P2S5INT): the digital IDs of a second profile (PDF4QT_APP_DATA_DIRECTORY) are kept in
    // <data>/certificates, the folders of the old Editor and Viewer of the user stay read-only
    // sources (Q5.5); without the variable the folder of the user account stays (also --portable)
    const QByteArray dataDirectory = qgetenv("PDF4QT_APP_DATA_DIRECTORY");
    const auto restore = qScopeGuard([&dataDirectory]()
    {
        pdf::PDFCertificateManager::setCertificateDirectories(QString(), QStringList());
        if (dataDirectory.isNull())
        {
            qunsetenv("PDF4QT_APP_DATA_DIRECTORY");
        }
        else
        {
            qputenv("PDF4QT_APP_DATA_DIRECTORY", dataDirectory);
        }
    });

    qunsetenv("PDF4QT_APP_DATA_DIRECTORY");
    pdf::PDFCertificateManager::setCertificateDirectories(QString(), QStringList());
    const QString userDirectory = pdf::PDFCertificateManager::getCertificateDirectory();
    const QStringList oldDirectories = pdf::PDFCertificateManager::getOldCertificateDirectories();
    QVERIFY(pdf::PDFAppPaths::getCertificateDirectory().isEmpty());
    pdf::PDFAppPaths::installCertificateDirectories();
    QCOMPARE(pdf::PDFCertificateManager::getCertificateDirectory(), userDirectory);

    const QString profile = m_directory.filePath(QStringLiteral("profile"));
    qputenv("PDF4QT_APP_DATA_DIRECTORY", profile.toUtf8());
    const QString expected = QDir(profile).filePath(QStringLiteral("certificates"));
    QCOMPARE(pdf::PDFAppPaths::getCertificateDirectory(), expected);
    QVERIFY(QDir::cleanPath(expected).compare(QDir::cleanPath(userDirectory), Qt::CaseInsensitive) != 0);
    pdf::PDFAppPaths::installCertificateDirectories();
    QCOMPARE(pdf::PDFCertificateManager::getCertificateDirectory(), QDir(expected).absolutePath());
    QCOMPARE(pdf::PDFCertificateManager::getOldCertificateDirectories(), oldDirectories);
    QVERIFY(!oldDirectories.isEmpty());

    // Nothing is created by the installation (the folder is made, when a certificate is saved)
    QVERIFY(!QDir(expected).exists());
}

void AppCoreTest::uiLocale()
{
    // O17: an English user interface on a Czech system - the default locale of the
    // process is the locale of the system, until the application sets it
    pdftest::AppSystemLocaleGuard guard(pdftest::AppSystemLocaleGuard::czech());

    QCOMPARE(pdf::PDFAppLocale::getDefaultUiLocale().language(), QLocale::English);
    QCOMPARE(pdf::PDFAppLocale::getDefaultUiLocale().territory(), QLocale::UnitedStates);
    QCOMPARE(pdf::PDFAppLocale::getUiLocale(), pdf::PDFAppLocale::getDefaultUiLocale());
    QCOMPARE(pdf::PDFAppLocale::formatDate(QDate(2026, 10, 23)), QStringLiteral("Oct 23, 2026"));
    QCOMPARE(pdf::PDFAppLocale::formatShortDate(QDate(2026, 10, 23)), QStringLiteral("Oct 23"));
    QCOMPARE(pdf::PDFAppLocale::formatClock(QTime(14, 5)), QStringLiteral("14:05"));
    QCOMPARE(pdf::PDFAppLocale::formatDateTime(QDateTime(QDate(2026, 10, 23), QTime(14, 5))), QStringLiteral("Oct 23, 2026, 14:05"));
    QVERIFY(pdf::PDFAppLocale::formatDateTime(QDateTime()).isEmpty());
    QCOMPARE(pdf::PDFAppLocale::formatNumber(1234567), QStringLiteral("1,234,567"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSize(1300, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("1.3 kB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSize(1234567, 1, QLocale::DataSizeSIFormat), QStringLiteral("1.2 MB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSize(-5, 0, QLocale::DataSizeSIFormat), pdf::PDFAppLocale::formatDataSize(0, 0, QLocale::DataSizeSIFormat));

    // A part of a size with the unit once at the end, "24.1 of 48.2 MB" (1390:34131): the part
    // in the unit and the precision of the whole, bounded to 0 … the whole
    const qint64 mebibyte = 1024 * 1024;
    const qint64 whole = qRound64(48.2 * mebibyte);
    QCOMPARE(pdf::PDFAppLocale::formatDataSize(whole, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("48.2 MB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSizeOfTotal(qRound64(24.1 * mebibyte), whole, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("24.1 of 48.2 MB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSizeOfTotal(512 * 1024, 2 * mebibyte, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("0.5 of 2.0 MB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSizeOfTotal(2 * whole, whole, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("48.2 of 48.2 MB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSizeOfTotal(-7, whole, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("0.0 of 48.2 MB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSizeOfTotal(617284, 1234567, 1, QLocale::DataSizeSIFormat), QStringLiteral("0.6 of 1.2 MB"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSizeOfTotal(512, 1000, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("512 of 1,000 bytes"));
    QCOMPARE(pdf::PDFAppLocale::formatDataSizeOfTotal(0, 0, 1, QLocale::DataSizeTraditionalFormat), QStringLiteral("0 of 0 bytes"));

    // The paper and the units of the printer are regional settings of the system
    QCOMPARE(pdf::PDFAppLocale::getRegionalLocale(), QLocale::system());

    // The languages of the setting appearance.language (O12: English by default)
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QStringLiteral("en")), pdf::PDFAppLocale::getDefaultUiLocale());
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QStringLiteral(" EN ")), pdf::PDFAppLocale::getDefaultUiLocale());
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QString()), pdf::PDFAppLocale::getDefaultUiLocale());
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QStringLiteral("auto")), QLocale::system());
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QStringLiteral("cs")).language(), QLocale::Czech);
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QStringLiteral("pt_BR")).territory(), QLocale::Brazil);
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QStringLiteral("not a language")), pdf::PDFAppLocale::getDefaultUiLocale());
    QCOMPARE(pdf::PDFAppLocale::getLocaleForLanguage(QString(100000, QChar('x'))), pdf::PDFAppLocale::getDefaultUiLocale());

    // The context makes it the default locale of the process: "%Ln" of tr(), the
    // widgets of Qt and of Pdf4QtLibFluent follow the language of the interface
    {
        const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--portable" }, QString());
        pdf::PDFAppContext context(commandLine);
        QCOMPARE(QLocale(), pdf::PDFAppLocale::getUiLocale());
        QCOMPARE(QCoreApplication::translate("AppCoreTest", "%Ln pages", nullptr, 1592), QStringLiteral("1,592 pages"));
        QWidget widget;
        QCOMPARE(widget.locale(), pdf::PDFAppLocale::getUiLocale());
    }

    // A change of the language (the translator of step 5); the formatting also from
    // a worker thread
    pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::German, QLocale::Germany));
    QCOMPARE(QLocale().language(), QLocale::German);
    QCOMPARE(pdf::PDFAppLocale::formatNumber(1234), QStringLiteral("1.234"));
    QString threadText;
    std::thread worker([&threadText]() { threadText = pdf::PDFAppLocale::formatNumber(5678); });
    worker.join();
    QCOMPARE(threadText, QStringLiteral("5.678"));
}

/// Czech texts of the relative times (owner decision O25) for the test of the plural
/// forms: the real translation of the application has no texts of the new
/// application yet (no lupdate in phase 1), so a test translator gives the forms of
/// the three Czech plural forms by the count of %Ln (1 / 2-4 / 5+)
class AppCoreRecentTimeTranslator : public QTranslator
{
public:
    using QTranslator::QTranslator;

    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(disambiguation);
        if (qstrcmp(context, "pdf::PDFAppLocale") != 0 || !sourceText)
        {
            return QString();
        }

        const QByteArray text(sourceText);
        if (text == "Just now")
        {
            return QString::fromUtf8("Právě teď");
        }
        if (text == "Today %1")
        {
            return QStringLiteral("Dnes %1");
        }
        if (text == "Yesterday %1")
        {
            return QString::fromUtf8("Včera %1");
        }
        if (text == "%Ln minute ago" || text == "%Ln minutes ago")
        {
            // Czech: 1 minuta, 2-4 minuty, 5+ minut
            if (n == 1)
            {
                return QString::fromUtf8("před %Ln minutou (1)");
            }
            if (n >= 2 && n <= 4)
            {
                return QString::fromUtf8("před %Ln minutami (2-4)");
            }
            return QString::fromUtf8("před %Ln minutami (5+)");
        }
        return QString();
    }
};

void AppCoreTest::recentTimeFormat()
{
    // O25: the hybrid time of recent activity; O17: English (United States) on a
    // Czech system. The zone of the current time is UTC (the days of the zone)
    pdftest::AppSystemLocaleGuard guard(pdftest::AppSystemLocaleGuard::czech());
    using L = pdf::PDFAppLocale;
    const QDateTime now(QDate(2026, 10, 26), QTime(15, 56, 0), QTimeZone::UTC);

    QCOMPARE(L::formatRecentTime(now, now), QStringLiteral("Just now"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-59), now), QStringLiteral("Just now"));
    QCOMPARE(L::formatRecentTime(now.addMSecs(-59999), now), QStringLiteral("Just now"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-60), now), QStringLiteral("1 minute ago"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-119), now), QStringLiteral("1 minute ago"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-120), now), QStringLiteral("2 minutes ago"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-59 * 60), now), QStringLiteral("59 minutes ago"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-59 * 60 - 59), now), QStringLiteral("59 minutes ago"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-60 * 60), now), QStringLiteral("Today 14:56"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 26), QTime(0, 0), QTimeZone::UTC), now), QStringLiteral("Today 00:00"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 25), QTime(16, 20), QTimeZone::UTC), now), QStringLiteral("Yesterday 16:20"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 25), QTime(0, 0), QTimeZone::UTC), now), QStringLiteral("Yesterday 00:00"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 24), QTime(23, 59), QTimeZone::UTC), now), QStringLiteral("Oct 24, 2026"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 9, 25), QTime(9, 0), QTimeZone::UTC), now), QStringLiteral("Sep 25, 2026"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2025, 12, 31), QTime(9, 0), QTimeZone::UTC), now), QStringLiteral("Dec 31, 2025"));

    // The boundary of midnight: the minutes win over the day, then Yesterday
    const QDateTime afterMidnight(QDate(2026, 10, 26), QTime(0, 10), QTimeZone::UTC);
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 25), QTime(23, 50), QTimeZone::UTC), afterMidnight), QStringLiteral("20 minutes ago"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 26), QTime(0, 0), QTimeZone::UTC), afterMidnight), QStringLiteral("10 minutes ago"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 25), QTime(23, 10), QTimeZone::UTC), afterMidnight), QStringLiteral("Yesterday 23:10"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 24), QTime(23, 10), QTimeZone::UTC), afterMidnight), QStringLiteral("Oct 24, 2026"));

    // The future (a clock set back, another instance): "Just now" less than a minute
    // ahead, otherwise the absolute text - never "in 5 minutes" or a negative count
    QCOMPARE(L::formatRecentTime(now.addSecs(30), now), QStringLiteral("Just now"));
    QCOMPARE(L::formatRecentTime(now.addMSecs(59999), now), QStringLiteral("Just now"));
    QCOMPARE(L::formatRecentTime(now.addSecs(60), now), QStringLiteral("Today 15:57"));
    QCOMPARE(L::formatRecentTime(now.addSecs(30 * 60), now), QStringLiteral("Today 16:26"));
    QCOMPARE(L::formatRecentTime(now.addDays(2), now), QStringLiteral("Oct 28, 2026"));
    for (qint64 seconds = 1; seconds < 3 * 24 * 3600; seconds += 97)
    {
        const QString text = L::formatRecentTime(now.addSecs(seconds), now);
        QVERIFY2(!text.contains(QLatin1String("ago")) && !text.contains(QLatin1Char('-')) && !text.startsWith(QLatin1String("in ")), qPrintable(text));
    }

    // The time is converted to the zone of the current time
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 26), QTime(1, 30), QTimeZone::fromSecondsAheadOfUtc(-3 * 3600)), now), QStringLiteral("Today 04:30"));

    // Invalid times give an empty text
    QVERIFY(L::formatRecentTime(QDateTime(), now).isEmpty());
    QVERIFY(L::formatRecentTime(now, QDateTime()).isEmpty());

    // PDFAppHomeFormat formats the times of the pages by it (the local time, 0 = unknown)
    const qint64 localNow = QDateTime(QDate(2026, 10, 26), QTime(15, 56), QTimeZone::LocalTime).toMSecsSinceEpoch();
    QCOMPARE(pdf::PDFAppHomeFormat::formatTime(localNow - 5 * 60000, localNow), QStringLiteral("5 minutes ago"));
    QCOMPARE(pdf::PDFAppHomeFormat::formatTime(localNow - 20000, localNow), QStringLiteral("Just now"));
    QVERIFY(pdf::PDFAppHomeFormat::formatTime(0, localNow).isEmpty());
    QCOMPARE(pdf::PDFAppHomeFormat::formatLastUsed(localNow - 60000, localNow), QStringLiteral("Last used 1 minute ago"));

    // Inside of a sentence: "just now" with a small letter, the other texts unchanged
    // ("Opened Yesterday 16:15" of Figma), one implementation (RFW6)
    using Use = L::RecentTimeUse;
    QCOMPARE(L::formatRecentTime(now.addSecs(-10), now, Use::InSentence), QStringLiteral("just now"));
    QCOMPARE(L::formatRecentTime(now.addSecs(30), now, Use::InSentence), QStringLiteral("just now"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-10), now, Use::Standalone), QStringLiteral("Just now"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-60), now, Use::InSentence), QStringLiteral("1 minute ago"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-300), now, Use::InSentence), QStringLiteral("5 minutes ago"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-60 * 60), now, Use::InSentence), QStringLiteral("Today 14:56"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 10, 25), QTime(16, 15), QTimeZone::UTC), now, Use::InSentence), QStringLiteral("Yesterday 16:15"));
    QCOMPARE(L::formatRecentTime(QDateTime(QDate(2026, 9, 25), QTime(9, 0), QTimeZone::UTC), now, Use::InSentence), QStringLiteral("Sep 25, 2026"));
    QVERIFY(L::formatRecentTime(QDateTime(), now, Use::InSentence).isEmpty());
    QCOMPARE(pdf::PDFAppHomeFormat::formatTime(localNow - 20000, localNow, Use::InSentence), QStringLiteral("just now"));
    QCOMPARE(pdf::PDFAppHomeFormat::formatLastUsed(localNow - 20000, localNow), QStringLiteral("Last used just now"));
    QCOMPARE(pdf::PDFAppHomeFormat::formatLastOpened(localNow - 20000, localNow), QStringLiteral("Last opened just now"));
    pdf::PDFWorkspace workspace;
    workspace.documentCount = 3;
    workspace.opened = localNow - 20000;
    workspace.saved = localNow - 20000;
    QCOMPARE(pdf::PDFAppHomeFormat::formatWorkspaceMeta(workspace, localNow), QStringLiteral("3 documents · Opened just now"));
    QCOMPARE(pdf::PDFAppHomeFormat::formatWorkspaceDetails(workspace, localNow), QStringLiteral("3 documents · Saved just now"));
    pdf::PDFSession session;
    session.documentCount = 3;
    session.saved = localNow - 20000;
    QCOMPARE(pdf::PDFAppHomeFormat::formatSessionMeta(session, localNow), QStringLiteral("3 documents · Just now"));
    QCOMPARE(pdf::PDFAppHomeFormat::formatTimeText(pdf::PDFAppHomeFormat::TimeText::Time, localNow - 20000, localNow, 0), QStringLiteral("Just now"));
    QCOMPARE(pdf::PDFAppHomeFormat::formatTimeText(pdf::PDFAppHomeFormat::TimeText::LastUsed, localNow - 20000, localNow, 0), QStringLiteral("Last used just now"));
    workspace.opened = QDateTime(QDate(2026, 10, 25), QTime(16, 15), QTimeZone::LocalTime).toMSecsSinceEpoch();
    QCOMPARE(pdf::PDFAppHomeFormat::formatWorkspaceMeta(workspace, localNow), QStringLiteral("3 documents · Opened Yesterday 16:15"));

    // The injected current time of the tests (shared by PDFAppHomeFormat)
    L::setCurrentTimeOverride(localNow);
    QCOMPARE(L::getCurrentTime(), localNow);
    QCOMPARE(pdf::PDFAppHomeFormat::getCurrentTime(), localNow);
    L::setCurrentTimeOverride(0);
    QVERIFY(qAbs(L::getCurrentTime() - QDateTime::currentMSecsSinceEpoch()) < 60000);
}

void AppCoreTest::recentTimeCzech()
{
    // A Czech user interface: the plural forms of %Ln (1 / 2-4 / 5+) come from the
    // translator with the count, the clock and the date from the Czech locale
    pdftest::AppSystemLocaleGuard guard(pdftest::AppSystemLocaleGuard::czech());
    AppCoreRecentTimeTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    pdf::PDFAppLocale::setUiLocale(pdftest::AppSystemLocaleGuard::czech());

    using L = pdf::PDFAppLocale;
    const QDateTime now(QDate(2026, 10, 26), QTime(15, 56), QTimeZone::UTC);
    QCOMPARE(L::formatRecentTime(now.addSecs(-10), now), QString::fromUtf8("Právě teď"));
    QCOMPARE(L::formatRecentTime(now.addSecs(-60), now), QString::fromUtf8("před 1 minutou (1)"));
    for (int minutes : { 2, 3, 4 })
    {
        QCOMPARE(L::formatRecentTime(now.addSecs(-60 * minutes), now), QString::fromUtf8("před %1 minutami (2-4)").arg(minutes));
    }
    for (int minutes : { 5, 11, 21, 22, 59 })
    {
        QCOMPARE(L::formatRecentTime(now.addSecs(-60 * minutes), now), QString::fromUtf8("před %1 minutami (5+)").arg(minutes));
    }
    QCOMPARE(L::formatRecentTime(now.addSecs(-2 * 3600), now), QStringLiteral("Dnes 13:56"));
    QCOMPARE(L::formatRecentTime(now.addDays(-1), now), QString::fromUtf8("Včera 15:56"));

    // The date in the language of the user interface (the format of the date is
    // untranslated here, the names of the months are Czech)
    const QDate older(2026, 9, 25);
    QCOMPARE(L::formatRecentTime(QDateTime(older, QTime(9, 0), QTimeZone::UTC), now), L::formatDate(older));
    QVERIFY(L::formatDate(older) != QStringLiteral("Sep 25, 2026"));

    QVERIFY(QCoreApplication::removeTranslator(&translator));
}

void AppCoreTest::recentTimeDaylightSaving()
{
    // The minutes are the elapsed time, the days are the calendar days of the zone of
    // the current time - also on the days of the changes of the daylight saving time
    const QTimeZone prague("Europe/Prague");
    if (!prague.isValid())
    {
        QSKIP("The time zone Europe/Prague is not available");
    }

    using L = pdf::PDFAppLocale;
    auto at = [&prague](int month, int day, int hour, int minute) { return QDateTime(QDate(2026, month, day), QTime(hour, minute), QTimeZone::UTC).toTimeZone(prague); };

    // Oct 25, 2026 03:00 CEST -> 02:00 CET: 02:40 CEST and then 02:10 CET is 30 minutes later
    const QDateTime beforeChange = at(10, 25, 0, 40);
    const QDateTime afterChange = at(10, 25, 1, 10);
    QCOMPARE(beforeChange.time(), QTime(2, 40));
    QCOMPARE(afterChange.time(), QTime(2, 10));
    QCOMPARE(L::formatRecentTime(beforeChange, afterChange), QStringLiteral("30 minutes ago"));
    QCOMPARE(L::formatRecentTime(afterChange, beforeChange), QStringLiteral("Today 02:10"));

    // The day of 25 hours: 00:30 CEST is Today at 23:30 CET, the day before Yesterday
    const QDateTime lateEvening = at(10, 25, 22, 30);
    QCOMPARE(lateEvening.time(), QTime(23, 30));
    QCOMPARE(L::formatRecentTime(at(10, 24, 22, 30), lateEvening), QStringLiteral("Today 00:30"));
    QCOMPARE(L::formatRecentTime(at(10, 23, 22, 30), lateEvening), QStringLiteral("Yesterday 00:30"));
    QCOMPARE(L::formatRecentTime(at(10, 23, 21, 59), lateEvening), QStringLiteral("Oct 23, 2026"));

    // Mar 29, 2026 02:00 CET -> 03:00 CEST: 01:50 CET and 03:20 CEST are 30 minutes apart
    const QDateTime springBefore = at(3, 29, 0, 50);
    const QDateTime springAfter = at(3, 29, 1, 20);
    QCOMPARE(springBefore.time(), QTime(1, 50));
    QCOMPARE(springAfter.time(), QTime(3, 20));
    QCOMPARE(L::formatRecentTime(springBefore, springAfter), QStringLiteral("30 minutes ago"));
    QCOMPARE(L::formatRecentTime(at(3, 28, 23, 0), at(3, 29, 21, 30)), QStringLiteral("Today 00:00"));
}

void AppCoreTest::minuteTicker()
{
    using T = pdf::PDFAppMinuteTicker;

    // The minute of a time and the interval to the next boundary
    QCOMPARE(T::getMinute(0), qint64(0));
    QCOMPARE(T::getMinute(59999), qint64(0));
    QCOMPARE(T::getMinute(60000), qint64(1));
    QCOMPARE(T::getMinute(-1), qint64(-1));
    QCOMPARE(T::getMinute(-60000), qint64(-1));
    QCOMPARE(T::getMinute(-60001), qint64(-2));
    QCOMPARE(T::getIntervalToNextMinute(0), int(T::MINUTE) + T::BOUNDARY_DELAY);
    QCOMPARE(T::getIntervalToNextMinute(30000), 30000 + T::BOUNDARY_DELAY);
    QCOMPARE(T::getIntervalToNextMinute(59999), 1 + T::BOUNDARY_DELAY);
    QCOMPARE(T::getIntervalToNextMinute(-1), 1 + T::BOUNDARY_DELAY);

    const qint64 base = QDateTime(QDate(2026, 10, 26), QTime(15, 56, 10), QTimeZone::UTC).toMSecsSinceEpoch();
    pdf::PDFAppLocale::setCurrentTimeOverride(base);

    pdf::PDFAppMinuteTicker ticker;
    QVERIFY(!ticker.isRunning());
    QCOMPARE(ticker.getRemainingTime(), -1);

    // A visible and a hidden widget: the timer runs for the visible one, aligned
    // to the next boundary of a minute of the clock
    QWidget visible;
    QWidget hidden;
    pdf::PDFAppMinuteSubscription* visibleSubscription = new pdf::PDFAppMinuteSubscription(&ticker, &visible);
    pdf::PDFAppMinuteSubscription* hiddenSubscription = new pdf::PDFAppMinuteSubscription(&ticker, &hidden);
    QCOMPARE(visibleSubscription->parent(), &visible);
    QCOMPARE(visibleSubscription->getWidget(), &visible);
    visibleSubscription->setUpdated(base);
    hiddenSubscription->setUpdated(base);
    QCOMPARE(hiddenSubscription->getUpdatedMinute(), T::getMinute(base));
    QCoreApplication::processEvents();
    QCOMPARE(ticker.getSubscriptionCount(), 2);
    QCOMPARE(ticker.getActiveSubscriptionCount(), 0);
    QVERIFY(!ticker.isRunning());

    QSignalSpy visibleSpy(visibleSubscription, &pdf::PDFAppMinuteSubscription::minuteChanged);
    QSignalSpy hiddenSpy(hiddenSubscription, &pdf::PDFAppMinuteSubscription::minuteChanged);
    visible.show();
    QTRY_VERIFY(ticker.isRunning());
    QCOMPARE(ticker.getActiveSubscriptionCount(), 1);
    QVERIFY(ticker.getRemainingTime() <= int(T::MINUTE) + T::BOUNDARY_DELAY);

    // A show in the same minute as the last update emits nothing (from the event loop)
    QCoreApplication::processEvents();
    QCOMPARE(visibleSpy.count(), 0);

    // A tick in the same minute: nothing; a tick of a new minute: only the visible
    // widget, with the current time
    ticker.tick();
    QCOMPARE(visibleSpy.count(), 0);
    pdf::PDFAppLocale::setCurrentTimeOverride(base + T::MINUTE);
    ticker.tick();
    QCOMPARE(visibleSpy.count(), 1);
    QCOMPARE(visibleSpy.at(0).at(0).toLongLong(), base + T::MINUTE);
    QCOMPARE(hiddenSpy.count(), 0);
    QCOMPARE(ticker.getTickCount(), 2);
    QVERIFY(ticker.isRunning());

    // The hidden widget is updated, when it is shown (once, from the event loop)
    hidden.show();
    QCOMPARE(hiddenSpy.count(), 0);
    QTRY_COMPARE(hiddenSpy.count(), 1);
    QCOMPARE(hiddenSpy.at(0).at(0).toLongLong(), base + T::MINUTE);
    QCoreApplication::processEvents();
    QCOMPARE(hiddenSpy.count(), 1);

    // An update of the owner (a refresh) in the new minute: a show emits nothing
    hidden.hide();
    pdf::PDFAppLocale::setCurrentTimeOverride(base + 2 * T::MINUTE);
    hiddenSubscription->setUpdated(base + 2 * T::MINUTE);
    hidden.show();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QCOMPARE(hiddenSpy.count(), 1);

    // No visible widget: the timer stops
    visible.hide();
    hidden.hide();
    QTRY_VERIFY(!ticker.isRunning());
    QCOMPARE(ticker.getActiveSubscriptionCount(), 0);
    ticker.tick();
    QCOMPARE(visibleSpy.count(), 1);

    // A subscription, whose owner has never updated its texts, is notified at its first show
    QWidget fresh;
    pdf::PDFAppMinuteSubscription* freshSubscription = new pdf::PDFAppMinuteSubscription(&ticker, &fresh);
    QSignalSpy freshSpy(freshSubscription, &pdf::PDFAppMinuteSubscription::minuteChanged);
    fresh.show();
    QTRY_COMPARE(freshSpy.count(), 1);
    fresh.hide();

    // A widget without a ticker (no context) never ticks
    QWidget lonely;
    pdf::PDFAppMinuteSubscription* lonelySubscription = new pdf::PDFAppMinuteSubscription(nullptr, &lonely);
    lonely.show();
    QCoreApplication::processEvents();
    QVERIFY(lonelySubscription->isActive());
    QVERIFY(!ticker.isRunning());

    pdf::PDFAppLocale::setCurrentTimeOverride(0);
}

void AppCoreTest::minuteTickerLifetime()
{
    using T = pdf::PDFAppMinuteTicker;
    const qint64 base = QDateTime(QDate(2026, 10, 26), QTime(15, 56, 10), QTimeZone::UTC).toMSecsSinceEpoch();
    pdf::PDFAppLocale::setCurrentTimeOverride(base);

    // A widget deleted while the timer is pending: the timer stops, nothing is left
    {
        T ticker;
        QWidget* widget = new QWidget();
        new pdf::PDFAppMinuteSubscription(&ticker, widget);
        widget->show();
        QTRY_VERIFY(ticker.isRunning());
        delete widget;
        QCOMPARE(ticker.getSubscriptionCount(), 0);
        QTRY_VERIFY(!ticker.isRunning());
        ticker.tick();
    }

    // The widgets (and the other widget of the tick) deleted from the signal of the tick
    {
        T ticker;
        QPointer<QWidget> first = new QWidget();
        QPointer<QWidget> second = new QWidget();
        pdf::PDFAppMinuteSubscription* firstSubscription = new pdf::PDFAppMinuteSubscription(&ticker, first);
        pdf::PDFAppMinuteSubscription* secondSubscription = new pdf::PDFAppMinuteSubscription(&ticker, second);
        int secondCount = 0;
        firstSubscription->setUpdated(pdf::PDFAppLocale::getCurrentTime());
        secondSubscription->setUpdated(pdf::PDFAppLocale::getCurrentTime());
        QObject::connect(firstSubscription, &pdf::PDFAppMinuteSubscription::minuteChanged, first, [&]() { delete first.data(); delete second.data(); });
        QObject::connect(secondSubscription, &pdf::PDFAppMinuteSubscription::minuteChanged, second, [&]() { ++secondCount; });
        first->show();
        second->show();
        QTRY_VERIFY(ticker.isRunning());
        QCoreApplication::processEvents();
        QVERIFY(first && second);
        pdf::PDFAppLocale::setCurrentTimeOverride(base + T::MINUTE);
        ticker.tick();
        QVERIFY(!first);
        QVERIFY(!second);
        QCOMPARE(secondCount, 0);
        QCOMPARE(ticker.getSubscriptionCount(), 0);
        QTRY_VERIFY(!ticker.isRunning());
    }

    // The ticker (the context) deleted from the signal of the tick and before its widgets
    {
        T* ticker = new T();
        QPointer<T> guard(ticker);
        QWidget first;
        QWidget second;
        pdf::PDFAppMinuteSubscription* firstSubscription = new pdf::PDFAppMinuteSubscription(ticker, &first);
        pdf::PDFAppMinuteSubscription* secondSubscription = new pdf::PDFAppMinuteSubscription(ticker, &second);
        int secondCount = 0;
        firstSubscription->setUpdated(pdf::PDFAppLocale::getCurrentTime());
        secondSubscription->setUpdated(pdf::PDFAppLocale::getCurrentTime());
        QObject::connect(firstSubscription, &pdf::PDFAppMinuteSubscription::minuteChanged, &first, [&]() { delete guard.data(); });
        QObject::connect(secondSubscription, &pdf::PDFAppMinuteSubscription::minuteChanged, &second, [&]() { ++secondCount; });
        first.show();
        second.show();
        QTRY_VERIFY(guard && guard->isRunning());
        pdf::PDFAppLocale::setCurrentTimeOverride(base + 2 * T::MINUTE);
        ticker->tick();
        QVERIFY(!guard);
        QCOMPARE(secondCount, 0);

        // The subscriptions live on without the ticker; their widgets go later
        first.hide();
        second.hide();
        first.show();
        QCoreApplication::processEvents();
        QVERIFY(firstSubscription->isActive());
    }

    // A subscription deleted by its owner before its widget; a pending show of a
    // deleted subscription is dropped
    {
        T ticker;
        QWidget widget;
        pdf::PDFAppMinuteSubscription* subscription = new pdf::PDFAppMinuteSubscription(&ticker, &widget);
        widget.show();
        delete subscription;
        QCoreApplication::processEvents();
        QCOMPARE(ticker.getSubscriptionCount(), 0);
        QVERIFY(!ticker.isRunning());
        widget.hide();
        widget.show();
        QCoreApplication::processEvents();
    }

    // The context owns the ticker
    {
        const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--portable" }, QString());
        pdf::PDFAppContext context(commandLine);
        QVERIFY(context.getMinuteTicker());
        QCOMPARE(context.getMinuteTicker()->parent(), &context);
    }

    pdf::PDFAppLocale::setCurrentTimeOverride(0);
}

void AppCoreTest::authorSettingApplied()
{
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--portable" }, QString());
    pdf::PDFAppContext context(commandLine);
    pdf::PDFDatabaseOptions options;
    options.memoryName = QStringLiteral("/pdf4qt-core-author-%1").arg(QCoreApplication::applicationPid());
    context.open(options);
    QVERIFY(context.getDatabase());

    // Q1: Anonymous by default (the name is stored in the documents)
    QCOMPARE(context.getSettings().getString(pdf::PDFSettingKeys::annotationsAuthorMode()), pdf::PDFSettingValues::authorModeAnonymous());
    QCOMPARE(pdf::PDFAuthorSettings::getAuthorNameMode(), pdf::PDFAuthorSettings::AuthorNameMode::Anonymous);
    QCOMPARE(pdf::PDFAuthorSettings::getAuthorName(), pdf::PDFAuthorSettings::getAnonymousAuthorName());
    QVERIFY(context.getSettings().getBool(pdf::PDFSettingKeys::annotationsShowMarkupBar()));

    // A custom name is applied at every change (notification of the database)
    QVERIFY(!context.getSettings().setValue(pdf::PDFSettingKeys::annotationsCustomAuthorName(), QStringLiteral("Jane Doe")).isError());
    QVERIFY(!context.getSettings().setValue(pdf::PDFSettingKeys::annotationsAuthorMode(), pdf::PDFSettingValues::authorModeCustomName()).isError());
    QTRY_COMPARE(pdf::PDFAuthorSettings::getAuthorName(), QStringLiteral("Jane Doe"));
    QCOMPARE(pdf::PDFAuthorSettings::getAuthorNameMode(), pdf::PDFAuthorSettings::AuthorNameMode::CustomName);

    // Control characters and bidirectional overrides never get into a document
    QVERIFY(!context.getSettings().setValue(pdf::PDFSettingKeys::annotationsCustomAuthorName(), QString::fromUtf8("Ja\nne\x01 \xE2\x80\xAE""Doe")).isError());
    QTRY_COMPARE(pdf::PDFAuthorSettings::getAuthorName(), QStringLiteral("Jane Doe"));
    QCOMPARE(pdf::PDFAppContext::sanitizeAuthorName(QString(1000, QLatin1Char('x'))).size(), 256);
    QCOMPARE(pdf::PDFAppContext::sanitizeAuthorName(QStringLiteral("  Name  ")), QStringLiteral("Name"));
    QString surrogates;
    for (int i = 0; i < 200; ++i)
    {
        surrogates += QString::fromUtf8("\xF0\x9F\x98\x80");
    }
    const QString cut = pdf::PDFAppContext::sanitizeAuthorName(QLatin1Char('a') + surrogates);
    QVERIFY(cut.size() <= 256);
    QVERIFY(!cut.back().isHighSurrogate());

    // A text longer than the limit of the setting is refused by the repository
    QVERIFY(context.getSettings().setValue(pdf::PDFSettingKeys::annotationsCustomAuthorName(), QString(300, QLatin1Char('y'))).isError());

    // System user name
    QVERIFY(!context.getSettings().setValue(pdf::PDFSettingKeys::annotationsAuthorMode(), pdf::PDFSettingValues::authorModeSystemUserName()).isError());
    QTRY_COMPARE(pdf::PDFAuthorSettings::getAuthorNameMode(), pdf::PDFAuthorSettings::AuthorNameMode::SystemUserName);

    // Restore defaults of the section Editing: Anonymous again
    QVERIFY(!context.getSettings().restoreDefaults(pdf::PDFSettingDefinitions::sectionEditing()).isError());
    QTRY_COMPARE(pdf::PDFAuthorSettings::getAuthorNameMode(), pdf::PDFAuthorSettings::AuthorNameMode::Anonymous);
}

void AppCoreTest::reviewAuthorNameSanitizing()
{
    using C = pdf::PDFAppContext;

    // Joiners of names in Persian and Indic scripts and emoji sequences are kept
    const QString persian = QString::fromUtf8("\xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB1\xD9\x88\xD9\x85");
    QCOMPARE(C::sanitizeAuthorName(persian), persian);
    const QString family = QString::fromUtf8("\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB");
    QCOMPARE(C::sanitizeAuthorName(family), family);

    // Bidirectional controls, isolates, line / paragraph separators, a BOM and the
    // format characters of the supplementary planes (tags) are removed
    QCOMPARE(C::sanitizeAuthorName(QString::fromUtf8("a\xE2\x80\xAE" "b\xE2\x81\xA6" "c\xE2\x80\xA8" "d\xE2\x80\xA9" "e\xEF\xBB\xBF" "f\xF3\xA0\x80\x81" "g")), QStringLiteral("abcdefg"));

    // Lone surrogates (invalid UTF-16) never get into a document, wherever they are
    QString lone = QStringLiteral("x");
    lone += QChar(0xDC00);
    lone += QStringLiteral("y");
    lone += QChar(0xD800);
    lone += QStringLiteral("z");
    lone += QChar(0xD800);
    QCOMPARE(C::sanitizeAuthorName(lone), QStringLiteral("xyz"));

    // The limit never cuts a surrogate pair
    QString emoji;
    for (int i = 0; i < 200; ++i)
    {
        emoji += QString::fromUtf8("\xF0\x9F\x98\x80");
    }
    const QString cut = C::sanitizeAuthorName(QLatin1Char('a') + emoji);
    QCOMPARE(cut.size(), 255);
    QVERIFY(!cut.back().isHighSurrogate());
    QVERIFY(cut.isValidUtf16());
    QCOMPARE(C::sanitizeAuthorName(QString(300, QLatin1Char('n'))).size(), 256);
    QVERIFY(C::sanitizeAuthorName(QString()).isEmpty());
}

void AppCoreTest::reviewShortcutScopes()
{
    pdf::PDFAppCommandRegistry registry;
    pdf::PDFAppCommands::registerBuiltinCommands(&registry);

    // F2 opens the properties of an annotation on the canvas (Figma 1019:18817),
    // Alt+Return is its second key; F2 renames an outline item in the panel
    const pdf::PDFAppCommand* properties = registry.findCommand(pdf::PDFAppCommands::annotationProperties());
    const pdf::PDFAppCommand* rename = registry.findCommand(pdf::PDFAppCommands::outlineRename());
    QVERIFY(properties);
    QVERIFY(rename);
    QCOMPARE(properties->scope, pdf::PDFAppCommandScope::Canvas);
    QCOMPARE(rename->scope, pdf::PDFAppCommandScope::Panel);
    QCOMPARE(properties->defaultShortcut, QKeySequence(Qt::Key_F2));
    QCOMPARE(rename->defaultShortcut, QKeySequence(Qt::Key_F2));
    QCOMPARE(registry.getShortcuts(properties->id, {}), QList<QKeySequence>({ QKeySequence(Qt::Key_F2), QKeySequence(Qt::ALT | Qt::Key_Return) }));
    QCOMPARE(pdftest::CommandConflicts::find(registry, {}), QStringList());

    // P / W / H fit the page / width / height on the canvas only (the single keys of
    // the old applications; a field keeps its letters); Ctrl+P, Ctrl+W and Ctrl+H
    // of the window are other keys
    const std::pair<QString, QKeySequence> fitKeys[] = { { pdf::PDFAppCommands::fitPage(), QKeySequence(Qt::Key_P) },
                                                         { pdf::PDFAppCommands::fitWidth(), QKeySequence(Qt::Key_W) },
                                                         { pdf::PDFAppCommands::fitHeight(), QKeySequence(Qt::Key_H) } };
    for (const auto& fitKey : fitKeys)
    {
        const pdf::PDFAppCommand* fit = registry.findCommand(fitKey.first);
        QVERIFY(fit);
        QCOMPARE(fit->scope, pdf::PDFAppCommandScope::Canvas);
        QCOMPARE(fit->defaultShortcut, fitKey.second);
        QCOMPARE(registry.getConflictingCommands(fitKey.first, fitKey.second, {}), QStringList());
        QCOMPARE(registry.getConflictingCommands(pdf::PDFAppCommands::newTab(), fitKey.second, {}), QStringList({ fitKey.first }));
        QCOMPARE(registry.getConflictingCommands(pdf::PDFAppCommands::newTab(), QKeySequence(Qt::CTRL | fitKey.second[0].key()), {}).contains(fitKey.first), false);
    }

    // The canvas and a panel never conflict, every other pair of scopes does
    using S = pdf::PDFAppCommandScope;
    QVERIFY(!pdf::PDFAppCommandRegistry::isScopeConflict(S::Canvas, S::Panel));
    QVERIFY(!pdf::PDFAppCommandRegistry::isScopeConflict(S::Panel, S::Canvas));
    QVERIFY(pdf::PDFAppCommandRegistry::isScopeConflict(S::Canvas, S::Canvas));
    QVERIFY(pdf::PDFAppCommandRegistry::isScopeConflict(S::Panel, S::Panel));
    QVERIFY(pdf::PDFAppCommandRegistry::isScopeConflict(S::Document, S::Canvas));
    QVERIFY(pdf::PDFAppCommandRegistry::isScopeConflict(S::Window, S::Panel));

    // F2 for a command of the document tab conflicts with both of them
    QStringList conflicting = registry.getConflictingCommands(pdf::PDFAppCommands::newTab(), QKeySequence(Qt::Key_F2), {});
    conflicting.sort();
    QCOMPARE(conflicting, QStringList({ pdf::PDFAppCommands::annotationProperties(), pdf::PDFAppCommands::outlineRename() }));
    QCOMPARE(registry.getConflictingCommands(pdf::PDFAppCommands::outlineRename(), QKeySequence(Qt::Key_F2), {}), QStringList());

    // The second key is a key of the command: a conflict with it is reported
    QCOMPARE(registry.getConflictingCommands(pdf::PDFAppCommands::cut(), QKeySequence(Qt::ALT | Qt::Key_Return), {}), QStringList({ pdf::PDFAppCommands::annotationProperties() }));
    pdf::PDFAppCommandRegistry::UserShortcuts user;
    user[pdf::PDFAppCommands::cut()] = QStringLiteral("Alt+Return");
    QCOMPARE(pdftest::CommandConflicts::find(registry, user), QStringList({ pdf::PDFAppCommands::annotationProperties() + QStringLiteral(" | ") + pdf::PDFAppCommands::cut() }));

    // A shortcut of the user replaces all keys of the command (also an empty one)
    user.clear();
    user[pdf::PDFAppCommands::annotationProperties()] = QStringLiteral("Ctrl+F2");
    QCOMPARE(registry.getShortcuts(properties->id, user), QList<QKeySequence>({ QKeySequence(Qt::CTRL | Qt::Key_F2) }));
    user[pdf::PDFAppCommands::annotationProperties()] = QString();
    QVERIFY(registry.getShortcuts(properties->id, user).isEmpty());

    // An invalid stored text keeps the defaults
    user[pdf::PDFAppCommands::annotationProperties()] = QStringLiteral("Ctrl+Shift+Alt+Meta+Nonsense+Key");
    QCOMPARE(registry.getShortcuts(properties->id, user).size(), 2);
    QVERIFY(registry.getShortcuts(QStringLiteral("no.command"), {}).isEmpty());
}

void AppCoreTest::contextColorScheme()
{
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse({ "PDF4QT", "--portable" }, QString());
    pdf::PDFAppContext context(commandLine);
    QVERIFY(context.isPortable());
    QVERIFY(context.getSettingRegistry()->findDefinition(QStringLiteral("appearance.colorScheme")));
    QVERIFY(context.getCommandRegistry()->findCommand(QStringLiteral("window.newTab")));
    QVERIFY(!context.getDatabase());

    pdf::PDFDatabaseOptions options;
    options.memoryName = QStringLiteral("/pdf4qt-core-%1").arg(QCoreApplication::applicationPid());
    context.open(options);
    QVERIFY(context.getDatabase());
    QVERIFY(context.getNotifier());
    QCOMPARE(context.getStorageState().mode, pdf::PDFDatabaseStorageMode::Portable);

    // The color scheme of the settings is applied to the theme manager
    pdf::PDFThemeManager* themeManager = pdf::PDFThemeManager::getInstance();
    // Auto (default) follows the color scheme of the system, Light / Dark do not
    QVERIFY(themeManager->isFollowingSystemColorScheme());
    QVERIFY(!context.getSettings().setValue(QStringLiteral("appearance.colorScheme"), QStringLiteral("dark")).isError());
    QTRY_COMPARE(themeManager->getTheme().getScheme(), pdf::PDFThemeColors::Scheme::Dark);
    QVERIFY(!themeManager->isFollowingSystemColorScheme());
    QVERIFY(!context.getSettings().setValue(QStringLiteral("appearance.colorScheme"), QStringLiteral("auto")).isError());
    QTRY_VERIFY(themeManager->isFollowingSystemColorScheme());
    QTRY_COMPARE(themeManager->getTheme().getScheme(), QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
    QVERIFY(!context.getSettings().setValue(QStringLiteral("appearance.colorScheme"), QStringLiteral("light")).isError());
    QTRY_COMPARE(themeManager->getTheme().getScheme(), pdf::PDFThemeColors::Scheme::Light);
    QTRY_VERIFY(!themeManager->isFollowingSystemColorScheme());

    // Requests of the server are re-emitted by the context
    QSignalSpy openSpy(&context, &pdf::PDFAppContext::openRequested);
    pdf::PDFAppInstanceServer* server = new pdf::PDFAppInstanceServer();
    context.setInstanceServer(server);
    QCOMPARE(context.getInstanceServer(), server);
    QCOMPARE(server->parent(), &context);
    // The window shows the errors of the command line of the other process
    std::unique_ptr<pdf::PDFAppMainWindow> window = std::make_unique<pdf::PDFAppMainWindow>(&context);
    pdf::PDFAppInstanceRequest forwarded;
    forwarded.files << m_existingFile;
    forwarded.page = 1;
    forwarded.errors << QStringLiteral("Unknown argument --forwarded.");
    Q_EMIT server->openRequested(forwarded);
    QCOMPARE(openSpy.count(), 1);
    QCOMPARE(window->getRequestedFiles(), QStringList({ m_existingFile }));
    QCOMPARE(window->getForwardedErrors(), QStringList({ QStringLiteral("Unknown argument --forwarded.") }));
    // The dialog open-failed lists the errors of a request (step 3: shown from the event loop)
    const auto isErrorShown = [&window]()
    {
        for (const QLabel* label : window->findChildren<QLabel*>())
        {
            if (label->text().contains(QStringLiteral("Unknown argument --forwarded.")))
            {
                return true;
            }
        }
        return false;
    };
    QTRY_VERIFY(isErrorShown());
    window.reset();
    context.setInstanceServer(nullptr);

    // Shortcuts of the user through the context
    QVERIFY(!context.getShortcuts().setShortcut(QStringLiteral("window.newTab"), QStringLiteral("Ctrl+N")).isError());
    QCOMPARE(context.getCommandRegistry()->getShortcut(QStringLiteral("window.newTab"), context.getShortcuts().getShortcuts()), QKeySequence(Qt::CTRL | Qt::Key_N));

    context.close();
    QVERIFY(!context.getDatabase());
    context.close();
}

void AppCoreTest::executableSmoke()
{
    const QString executable = AppCoreTestHelper::getExecutablePath();
    if (!QFile::exists(executable))
    {
        QSKIP("PDF4QT executable is not built");
    }

    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString dataDirectory = m_directory.filePath(QStringLiteral("appdata"));
    const QString serverName = AppCoreTestHelper::createServerName(QStringLiteral("app"));
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("PDF4QT_APP_DATA_DIRECTORY"), dataDirectory);
    environment.insert(QStringLiteral("PDF4QT_APP_INSTANCE_NAME"), serverName);
    environment.insert(QStringLiteral("PDF4QT_APP_QUIT_AFTER_MS"), QString::number(6000 * factor));
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));

    QProcess first;
    first.setProcessEnvironment(environment);
    first.start(executable, { QStringLiteral("--unknown-argument") });
    QVERIFY(first.waitForStarted(30000 * factor));

    // Wait, until the first instance listens
    QDeadlineTimer deadline(30000 * factor);
    bool isListening = false;
    while (!isListening && !deadline.hasExpired())
    {
        QLocalSocket socket;
        socket.connectToServer(serverName);
        isListening = socket.waitForConnected(100);
        socket.abort();
        QThread::msleep(50);
    }
    QVERIFY(isListening);

    // The second start forwards its file (a relative path of its working directory),
    // its errors of the command line and its activation token, and quits
    QProcess second;
    QProcessEnvironment secondEnvironment = environment;
    secondEnvironment.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), QStringLiteral("test-activation-token"));
    second.setProcessEnvironment(secondEnvironment);
    second.setWorkingDirectory(m_directory.path());
    second.start(executable, { QStringLiteral("existing.pdf"), QStringLiteral("--page"), QStringLiteral("2"), QStringLiteral("--bogus") });
    QVERIFY(second.state() == QProcess::NotRunning || second.waitForFinished(30000 * factor));
    QCOMPARE(second.exitStatus(), QProcess::NormalExit);
    QCOMPARE(second.exitCode(), 0);

    // A start without files forwards nothing: it is a new window of its own
    QProcess third;
    QProcessEnvironment thirdEnvironment = environment;
    thirdEnvironment.insert(QStringLiteral("PDF4QT_APP_QUIT_AFTER_MS"), QString::number(500 * factor));
    third.setProcessEnvironment(thirdEnvironment);
    third.start(executable, QStringList());
    QVERIFY(third.state() == QProcess::NotRunning || third.waitForFinished(60000 * factor));
    QCOMPARE(third.exitStatus(), QProcess::NormalExit);
    QCOMPARE(third.exitCode(), 0);

    // The first one quits cleanly
    QVERIFY(first.state() == QProcess::NotRunning || first.waitForFinished(60000 * factor));
    QCOMPARE(first.exitStatus(), QProcess::NormalExit);
    QCOMPARE(first.exitCode(), 0);

    // Database (the file of the schema version, O19) and log of the first instance
    QVERIFY(QFile::exists(QDir(dataDirectory).filePath(QStringLiteral("pdf4qt-%1.db").arg(pdf::PDFDatabaseSchema::getCurrentVersion()))));
    QVERIFY(!QFile::exists(QDir(dataDirectory).filePath(QStringLiteral("pdf4qt.db"))));
    const QStringList logs = QDir(QDir(dataDirectory).filePath(QStringLiteral("logs"))).entryList(QStringList() << QStringLiteral("pdf4qt-*.log"), QDir::Files);
    QVERIFY(!logs.isEmpty());
    QByteArray content;
    for (const QString& log : logs)
    {
        QFile file(QDir(QDir(dataDirectory).filePath(QStringLiteral("logs"))).filePath(log));
        QVERIFY(file.open(QIODevice::ReadOnly));
        content += file.readAll();
    }
    QVERIFY2(content.contains("Unknown argument --unknown-argument"), content.constData());
    QVERIFY2(content.contains("Open requested by another process: 1 file(s), page 2, with an activation token"), content.constData());
    QCOMPARE(content.count("Open requested by another process"), 1);
    QVERIFY2(content.contains("Command line of another process: Unknown argument --bogus."), content.constData());
    QVERIFY2(content.contains("Files were passed to the running instance"), content.constData());
    QVERIFY2(content.contains("Another instance receives the forwarded files"), content.constData());
}

void AppCoreTest::executablePortable()
{
    const QString executable = AppCoreTestHelper::getExecutablePath();
    if (!QFile::exists(executable))
    {
        QSKIP("PDF4QT executable is not built");
    }

    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString dataDirectory = m_directory.filePath(QStringLiteral("portabledata"));
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("PDF4QT_APP_DATA_DIRECTORY"), dataDirectory);
    environment.insert(QStringLiteral("PDF4QT_APP_INSTANCE_NAME"), AppCoreTestHelper::createServerName(QStringLiteral("portable")));
    environment.insert(QStringLiteral("PDF4QT_APP_QUIT_AFTER_MS"), QString::number(1500 * factor));
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));

    QProcess process;
    process.setProcessEnvironment(environment);
    process.start(executable, { QStringLiteral("--portable"), m_existingFile });
    QVERIFY(process.state() == QProcess::NotRunning || process.waitForFinished(60000 * factor));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 0);

    // Nothing on the disk
    QVERIFY(!QDir(dataDirectory).exists());
}

void AppCoreTest::executableInformation_data()
{
    QTest::addColumn<QStringList>("arguments");
    QTest::addColumn<QStringList>("texts");

    const QString version = QStringLiteral("PDF4QT ") + QStringLiteral(PDF4QT_PROJECT_VERSION);
    const QStringList options = { QStringLiteral("--page <n>"), QStringLiteral("--compare <original> <revised>"), QStringLiteral("--config <folder>") };
    QTest::newRow("--version") << QStringList({ "--version" }) << QStringList({ version });
    QTest::newRow("-v") << QStringList({ "missing.pdf", "-v" }) << QStringList({ version });
    QTest::newRow("--help") << QStringList({ "--help" }) << options;
    QTest::newRow("-h") << QStringList({ "-h" }) << options;
    QTest::newRow("-?") << QStringList({ "-?" }) << options;
    QTest::newRow("--config") << QStringList({ "--config", "information-profile", "--version" }) << QStringList({ version });
}

void AppCoreTest::executableInformation()
{
    QFETCH(QStringList, arguments);
    QFETCH(QStringList, texts);

    const QString executable = AppCoreTestHelper::getExecutablePath();
    if (!QFile::exists(executable))
    {
        QSKIP("PDF4QT executable is not built");
    }

    // The platform plugin does not exist: a program, which needs a screen, would end with an error
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString dataDirectory = m_directory.filePath(QStringLiteral("informationdata"));
    QProcessEnvironment environment = AppCoreTestHelper::createEnvironment(dataDirectory, 60000);
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("no-such-platform"));

    QProcess process;
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(m_directory.path());
    process.start(executable, arguments);
    QVERIFY(process.state() == QProcess::NotRunning || process.waitForFinished(60000 * factor));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 0);

    const QString output = QString::fromUtf8(process.readAllStandardOutput());
    for (const QString& text : texts)
    {
        QVERIFY2(output.contains(text), qPrintable(output));
    }
    if (texts.size() == 1)
    {
        QCOMPARE(output.trimmed(), texts.front());
    }

    // No folder, no database, no log
    QVERIFY(!QFileInfo::exists(dataDirectory));
    QVERIFY(!QFileInfo::exists(m_directory.filePath(QStringLiteral("information-profile"))));
}

void AppCoreTest::executableDataDirectory()
{
    const QString executable = AppCoreTestHelper::getExecutablePath();
    if (!QFile::exists(executable))
    {
        QSKIP("PDF4QT executable is not built");
    }

    // A folder relative to the working directory of the caller wins over the variable
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString variableDirectory = m_directory.filePath(QStringLiteral("variabledata"));
    const QString optionDirectory = m_directory.filePath(QString::fromUtf8("option/Профиль"));
    QProcess process;
    process.setProcessEnvironment(AppCoreTestHelper::createEnvironment(variableDirectory, 1500 * factor));
    process.setWorkingDirectory(m_directory.path());
    process.start(executable, { QStringLiteral("--config"), QString::fromUtf8("option/Профиль") });
    QVERIFY(process.state() == QProcess::NotRunning || process.waitForFinished(60000 * factor));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 0);

    QVERIFY(QFile::exists(QDir(optionDirectory).filePath(QStringLiteral("pdf4qt-%1.db").arg(pdf::PDFDatabaseSchema::getCurrentVersion()))));
    QVERIFY(QFileInfo(QDir(optionDirectory).filePath(QStringLiteral("logs"))).isDir());
    QVERIFY(!QFileInfo::exists(variableDirectory));

    // The portable mode writes nothing, also with the folder
    const QString portableDirectory = m_directory.filePath(QStringLiteral("option-portable"));
    process.start(executable, { QStringLiteral("--portable"), QStringLiteral("--config=option-portable") });
    QVERIFY(process.state() == QProcess::NotRunning || process.waitForFinished(60000 * factor));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 0);
    QVERIFY(!QFileInfo::exists(portableDirectory));
    QVERIFY(!QFileInfo::exists(variableDirectory));
}

void AppCoreTest::executableDataDirectoryErrors_data()
{
    QTest::addColumn<QStringList>("arguments");
    QTest::addColumn<QString>("text");

    QTest::newRow("file") << QStringList({ "--config", "existing.pdf" }) << "existing.pdf";
    QTest::newRow("below a file") << QStringList({ "--config=existing.pdf/profile" }) << "profile";
    QTest::newRow("no value") << QStringList({ "--config" }) << "--config";
    QTest::newRow("empty") << QStringList({ "-c", "", "existing.pdf" }) << "-c";
}

void AppCoreTest::executableDataDirectoryErrors()
{
    QFETCH(QStringList, arguments);
    QFETCH(QString, text);

    const QString executable = AppCoreTestHelper::getExecutablePath();
    if (!QFile::exists(executable))
    {
        QSKIP("PDF4QT executable is not built");
    }

    // The message, the exit code 1 and nothing written: the folder of the variable (as the normal one) is not used
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString dataDirectory = m_directory.filePath(QStringLiteral("errordata"));
    QProcess process;
    process.setProcessEnvironment(AppCoreTestHelper::createEnvironment(dataDirectory, 1500 * factor));
    process.setWorkingDirectory(m_directory.path());
    process.start(executable, arguments);
    QVERIFY(process.state() == QProcess::NotRunning || process.waitForFinished(60000 * factor));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 1);
    const QString output = QString::fromUtf8(process.readAllStandardError());
    QVERIFY2(output.contains(text), qPrintable(output));
    QVERIFY(!QFileInfo::exists(dataDirectory));
}

void AppCoreTest::executableProfiles()
{
    // A file of one profile is never opened by the window of another one, the same profile gets it
    const QString executable = AppCoreTestHelper::getExecutablePath();
    if (!QFile::exists(executable))
    {
        QSKIP("PDF4QT executable is not built");
    }

    const int factor = AppCoreTestHelper::getTimeoutFactor();
    const QString firstDirectory = m_directory.filePath(QStringLiteral("profile1"));
    const QString secondDirectory = m_directory.filePath(QStringLiteral("profile2"));
    const QString variableDirectory = m_directory.filePath(QStringLiteral("profile0"));
    const QByteArray forwardedText = "Files were passed to the running instance";
    const QByteArray requestedText = "Open requested by another process";

    QString firstName;
    {
        AppCoreTestHelper::DataDirectoryGuard guard;
        qunsetenv("PDF4QT_APP_INSTANCE_NAME");
        QVERIFY(!pdf::PDFAppPaths::setDataDirectory(firstDirectory, true));
        firstName = pdf::PDFAppInstanceGuard::getServerName();
    }

    QProcess first;
    first.setProcessEnvironment(AppCoreTestHelper::createEnvironment(variableDirectory, 12000 * factor));
    first.setWorkingDirectory(m_directory.path());
    first.start(executable, { QStringLiteral("--config"), QStringLiteral("profile1") });
    QVERIFY(first.waitForStarted(30000 * factor));
    QVERIFY(AppCoreTestHelper::waitForServer(firstName, 30000 * factor));

    // Another profile opens its file itself
    QProcess second;
    second.setProcessEnvironment(AppCoreTestHelper::createEnvironment(variableDirectory, 1500 * factor));
    second.setWorkingDirectory(m_directory.path());
    second.start(executable, { QStringLiteral("--config"), QStringLiteral("profile2"), QStringLiteral("existing.pdf") });
    QVERIFY(second.state() == QProcess::NotRunning || second.waitForFinished(60000 * factor));
    QCOMPARE(second.exitCode(), 0);
    QVERIFY(!AppCoreTestHelper::readLogs(secondDirectory).contains(forwardedText));
    QVERIFY(QFileInfo::exists(secondDirectory));

    // The same profile, written in another way, hands its file over
    QCOMPARE(first.state(), QProcess::Running);
    QProcess third;
    third.setProcessEnvironment(AppCoreTestHelper::createEnvironment(variableDirectory, 1500 * factor));
    third.setWorkingDirectory(m_directory.path());
    third.start(executable, { QStringLiteral("--config=folder/../profile1/"), QStringLiteral("existing.pdf") });
    QVERIFY(third.state() == QProcess::NotRunning || third.waitForFinished(60000 * factor));
    QCOMPARE(third.exitCode(), 0);

    QVERIFY(first.state() == QProcess::NotRunning || first.waitForFinished(60000 * factor));
    QCOMPARE(first.exitCode(), 0);
    const QByteArray logs = AppCoreTestHelper::readLogs(firstDirectory);
    QCOMPARE(logs.count(forwardedText), 1);
    QCOMPARE(logs.count(requestedText), 1);
    QVERIFY(!QFileInfo::exists(variableDirectory));
}

/// X11 messages of the activation recorded instead of being sent to the X server
class AppCoreX11Recorder : public pdf::PDFAppX11Messenger
{
public:
    virtual bool sendStartupMessage(QWidget* window, const std::vector<QByteArray>& chunks) override
    {
        startupWindows.push_back(window);
        startupMessages.push_back(chunks);
        return isStartupAccepted;
    }

    virtual bool requestActivation(QWidget* window, quint32 timestamp) override
    {
        activationWindows.push_back(window);
        timestamps.push_back(timestamp);
        return isActivationAccepted;
    }

    void reset()
    {
        isStartupAccepted = true;
        isActivationAccepted = true;
        startupWindows.clear();
        startupMessages.clear();
        activationWindows.clear();
        timestamps.clear();
    }

    bool isStartupAccepted = true;
    bool isActivationAccepted = true;
    std::vector<QWidget*> startupWindows;
    std::vector<std::vector<QByteArray>> startupMessages;
    std::vector<QWidget*> activationWindows;
    std::vector<quint32> timestamps;
};

void AppCoreTest::startupNotificationMessages()
{
    // Step 9, N1: the message, which ends the startup notification of a forwarded
    // launch (Startup Notification Protocol 0.1 of freedesktop.org)
    using Notification = pdf::PDFAppStartupNotification;

    // "remove: ID=<id>"; a space, '"' and '\' of a value are escaped by '\'
    QCOMPARE(Notification::createRemoveMessage(QStringLiteral("pdf4qt-1234_TIME5678")), QByteArray("remove: ID=pdf4qt-1234_TIME5678"));
    QCOMPARE(Notification::createRemoveMessage(QStringLiteral("a\"b\\c")), QByteArray("remove: ID=a\\\"b\\\\c"));
    QCOMPARE(Notification::escapeValue("a b"), QByteArray("a\\ b"));
    QCOMPARE(Notification::escapeValue("plain"), QByteArray("plain"));

    // The message with its NUL in client messages of 20 bytes, the last one padded
    // by NULs (format 8: XClientMessageEvent.data.b[20])
    QCOMPARE(Notification::CHUNK_SIZE, 20);
    const std::vector<QByteArray> short12 = Notification::splitMessage("remove: ID=x");
    QCOMPARE(short12.size(), size_t(1));
    QCOMPARE(short12[0], QByteArray("remove: ID=x") + QByteArray(8, '\0'));

    const QByteArray message19(19, 'a');
    const std::vector<QByteArray> chunks19 = Notification::splitMessage(message19);
    QCOMPARE(chunks19.size(), size_t(1));
    QCOMPARE(chunks19[0], message19 + QByteArray(1, '\0'));

    // 20 characters: the NUL starts the second message
    const QByteArray message20(20, 'b');
    const std::vector<QByteArray> chunks20 = Notification::splitMessage(message20);
    QCOMPARE(chunks20.size(), size_t(2));
    QCOMPARE(chunks20[0], message20);
    QCOMPARE(chunks20[1], QByteArray(20, '\0'));

    const QByteArray remove = Notification::createRemoveMessage(QStringLiteral("kwin-launcher/pdf4qt/42-0-host_TIME3141592"));
    const std::vector<QByteArray> chunks = Notification::splitMessage(remove);
    QCOMPARE(chunks.size(), size_t((remove.size() + 1 + 19) / 20));
    QByteArray joined;
    for (const QByteArray& chunk : chunks)
    {
        QCOMPARE(chunk.size(), qsizetype(20));
        joined += chunk;
    }
    QCOMPARE(joined.left(remove.size()), remove);
    QCOMPARE(joined.mid(remove.size()), QByteArray(joined.size() - remove.size(), '\0'));

    // The time of the user action of the launch: the suffix _TIME<n>
    quint32 timestamp = 0;
    QVERIFY(Notification::getTimestamp(QStringLiteral("kde-launch_TIME42"), &timestamp));
    QCOMPARE(timestamp, quint32(42));
    QVERIFY(Notification::getTimestamp(QStringLiteral("a_TIME1_TIME4294967295"), &timestamp));
    QCOMPARE(timestamp, quint32(4294967295U));
    for (const QString& id : { QStringLiteral("no-time"), QStringLiteral("id_TIME"), QStringLiteral("id_TIME12a"), QStringLiteral("id_TIME-5"),
                               QStringLiteral("id_TIME4294967296"), QStringLiteral("id_TIME99999999999"), QStringLiteral("id_TIME5_x") })
    {
        timestamp = 7;
        QVERIFY2(!Notification::getTimestamp(id, &timestamp), qPrintable(id));
        QCOMPARE(timestamp, quint32(7));
    }
}

void AppCoreTest::activationPlatforms()
{
    // Step 9, N1: the activation of the running instance by the token of the
    // forwarding process on each window system
    using Activation = pdf::PDFAppActivation;
    AppCoreX11Recorder recorder;
    Activation::setX11Messenger(&recorder);
    const QByteArray waylandToken = qgetenv("XDG_ACTIVATION_TOKEN");
    auto restore = qScopeGuard([&]()
    {
        Activation::setPlatformOverride(Activation::Platform::Automatic);
        Activation::setX11Messenger(nullptr);
        if (waylandToken.isEmpty())
        {
            qunsetenv("XDG_ACTIVATION_TOKEN");
        }
        else
        {
            qputenv("XDG_ACTIVATION_TOKEN", waylandToken);
        }
    });

#if defined(Q_OS_WIN)
    QCOMPARE(Activation::getPlatform(), Activation::Platform::Windows);
#else
    QCOMPARE(Activation::getPlatform(), Activation::Platform::Other);
#endif

    QWidget window;
    window.resize(300, 200);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // X11: the startup notification of the token ends and the window is activated
    // by the time of the launch
    Activation::setPlatformOverride(Activation::Platform::X11);
    QCOMPARE(Activation::activateWindow(&window, QStringLiteral("launcher-12_TIME1234")), Activation::Result::ActivatedByStartupId);
    QCOMPARE(recorder.startupMessages.size(), size_t(1));
    QCOMPARE(recorder.startupWindows.front(), &window);
    QCOMPARE(recorder.startupMessages.front(), pdf::PDFAppStartupNotification::splitMessage("remove: ID=launcher-12_TIME1234"));
    QCOMPARE(recorder.activationWindows.size(), size_t(1));
    QCOMPARE(recorder.activationWindows.front(), &window);
    QCOMPARE(recorder.timestamps.front(), quint32(1234));

    // A token without the time ends the notification, the user is alerted
    recorder.reset();
    QCOMPARE(Activation::activateWindow(&window, QStringLiteral("launcher-2")), Activation::Result::Alerted);
    QCOMPARE(recorder.startupMessages.size(), size_t(1));
    QCOMPARE(recorder.startupMessages.front(), pdf::PDFAppStartupNotification::splitMessage("remove: ID=launcher-2"));
    QVERIFY(recorder.activationWindows.empty());

    // Messages, which cannot be sent: alerted
    recorder.reset();
    recorder.isStartupAccepted = false;
    QCOMPARE(Activation::activateWindow(&window, QStringLiteral("launcher-3_TIME9")), Activation::Result::Alerted);
    QVERIFY(recorder.activationWindows.empty());
    recorder.reset();
    recorder.isActivationAccepted = false;
    QCOMPARE(Activation::activateWindow(&window, QStringLiteral("launcher-4_TIME9")), Activation::Result::Alerted);

    // No token (Show Other Window of MCP, a launch without a startup id), an invalid
    // token: nothing is sent, the user is alerted
    recorder.reset();
    QCOMPARE(Activation::activateWindow(&window, QString()), Activation::Result::Alerted);
    QCOMPARE(Activation::activateWindow(&window, QStringLiteral("with space")), Activation::Result::Alerted);
    QVERIFY(recorder.startupMessages.empty());
    QVERIFY(recorder.activationWindows.empty());

    // Wayland: the token goes to the xdg-shell integration of Qt, no X11 message
    Activation::setPlatformOverride(Activation::Platform::Wayland);
    qunsetenv("XDG_ACTIVATION_TOKEN");
    QCOMPARE(Activation::activateWindow(&window, QStringLiteral("wayland-token")), Activation::Result::ActivatedByToken);
    QCOMPARE(qgetenv("XDG_ACTIVATION_TOKEN"), QByteArray("wayland-token"));
    qunsetenv("XDG_ACTIVATION_TOKEN");
    QCOMPARE(Activation::activateWindow(&window, QString()), Activation::Result::Alerted);
    QVERIFY(recorder.startupMessages.empty());

    // Windows: the starting process has allowed the foreground, never an alert
    Activation::setPlatformOverride(Activation::Platform::Windows);
    QCOMPARE(Activation::activateWindow(&window, QString()), Activation::Result::Activated);
    QCOMPARE(Activation::activateWindow(&window, QStringLiteral("x_TIME1")), Activation::Result::Activated);
    QVERIFY(recorder.startupMessages.empty());

    // A minimized maximized window comes back maximized on every platform
    for (const Activation::Platform platform : { Activation::Platform::Windows, Activation::Platform::X11, Activation::Platform::Wayland })
    {
        Activation::setPlatformOverride(platform);
        window.showMaximized();
        QTRY_VERIFY(window.isMaximized());
        window.showMinimized();
        QTRY_VERIFY(window.isMinimized());
        Activation::activateWindow(&window, QString());
        QTRY_VERIFY(!window.isMinimized());
        QVERIFY(window.isMaximized());
    }

    QCOMPARE(Activation::activateWindow(nullptr, QStringLiteral("x_TIME1")), Activation::Result::None);
}

int main(int argc, char* argv[])
{
    // Child processes of the tests of more processes
    if (argc > 1 && QByteArray(argv[1]) == "--app-end-job")
    {
        return AppCoreEndChild::run(argc, argv);
    }
    if (argc > 1 && QByteArray(argv[1]).startsWith("--core-"))
    {
        QCoreApplication application(argc, argv);
        return AppCoreChild::run(application);
    }

    QApplication application(argc, argv);
    AppCoreTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

void AppCoreTest::settingHints()
{
    // Step 5: the presentation hints of the definitions (units, decimals, controls,
    // dependencies, tags); the defaults keep a definition without them as before
    pdf::PDFSettingRegistry registry;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&registry);
    using Control = pdf::PDFSettingDefinition::Control;
    using Keys = pdf::PDFSettingKeys;

    auto find = [&registry](const QString& key) { return registry.findDefinition(key); };

    // Defaults of the hints
    const pdf::PDFSettingDefinition plain = pdf::PDFSettingDefinition::createReal(QStringLiteral("test.real"), 1.0, 0.0, 2.0);
    QCOMPARE(plain.getDecimals(), 2);
    QCOMPARE(plain.getControl(), Control::Default);
    QVERIFY(plain.getUnit().isEmpty());
    QVERIFY(plain.getTag().isEmpty());
    QVERIFY(!plain.hasEnabledWhen());
    QCOMPARE(pdf::PDFSettingDefinition::createInteger(QStringLiteral("test.integer"), 1, 0, 2).setDecimals(3).getDecimals(), 0);
    QCOMPARE(pdf::PDFSettingDefinition(plain).setDecimals(100).getDecimals(), 6);
    QCOMPARE(pdf::PDFSettingDefinition(plain).setDecimals(-5).getDecimals(), 2);
    QVERIFY(pdf::PDFSettingDefinition(plain).setUnit(nullptr).setTag(nullptr).getUnit().isEmpty());

    // Units of 146:3132 / 147:4565
    QCOMPARE(find(Keys::viewingWheelSpeedVertical())->getUnit(), QStringLiteral("%"));
    QCOMPARE(find(Keys::magnifierSize())->getUnit(), QStringLiteral("px"));
    QCOMPARE(find(Keys::magnifierZoom())->getUnit(), QString::fromUtf8("×"));
    QCOMPARE(find(Keys::magnifierZoom())->getDecimals(), 1);
    QCOMPARE(find(Keys::cacheCompiledPages())->getUnit(), QStringLiteral("kB"));
    QCOMPARE(find(Keys::renderingColorTolerance())->getDecimals(), 3);
    QCOMPARE(find(Keys::renderingMeshMinimalRatio())->getDecimals(), 3);

    // Controls
    QCOMPARE(find(Keys::colorModesTextColor())->getControl(), Control::Color);
    QCOMPARE(find(Keys::colorModesPageColor())->getControl(), Control::Color);
    QCOMPARE(find(Keys::colorModesHighContrastStrength())->getControl(), Control::Slider);
    QCOMPARE(find(Keys::colorModesBitonalThreshold())->getControl(), Control::Slider);
    QCOMPARE(find(Keys::speechVolume())->getControl(), Control::Slider);
    QCOMPARE(find(Keys::speechVolume())->getDecimals(), 2);
    QCOMPARE(find(Keys::speechRate())->getDecimals(), 1);
    QCOMPARE(find(Keys::cmsProfileDirectory())->getControl(), Control::Path);
    QCOMPARE(find(Keys::renderingAntialiasing())->getControl(), Control::Default);

    // Dependencies
    QCOMPARE(find(Keys::annotationsCustomAuthorName())->getEnabledWhenKey(), Keys::annotationsAuthorMode());
    QCOMPARE(find(Keys::annotationsCustomAuthorName())->getEnabledWhenValue(), QVariant(pdf::PDFSettingValues::authorModeCustomName()));
    for (const QString& key : { Keys::cmsRenderingIntent(), Keys::cmsAccuracy(), Keys::cmsColorAdaptation(), Keys::cmsBlackPointCompensation(),
                                Keys::cmsWhitePaperTransformed(), Keys::cmsConsiderOutputIntent(), Keys::cmsOutputProfile(), Keys::cmsDeviceGrayProfile(),
                                Keys::cmsDeviceRgbProfile(), Keys::cmsDeviceCmykProfile(), Keys::cmsProfileDirectory() })
    {
        QCOMPARE(find(key)->getEnabledWhenKey(), Keys::cmsSystem());
        QCOMPARE(find(key)->getEnabledWhenValue(), QVariant(QStringLiteral("lcms2")));
    }
    QVERIFY(!find(Keys::cmsSystem())->hasEnabledWhen());
    for (const QString& key : { Keys::advancedShowRenderTimes(), Keys::advancedShowTextBlocks(), Keys::advancedShowTextLines() })
    {
        QCOMPARE(find(key)->getEnabledWhenKey(), Keys::advancedDeveloperMode());
        QCOMPARE(find(key)->getEnabledWhenValue(), QVariant(true));
    }

    // Every dependency names a registered setting of a value it can have
    for (const pdf::PDFSettingDefinition* definition : registry.getDefinitions())
    {
        if (definition->hasEnabledWhen())
        {
            const pdf::PDFSettingDefinition* dependency = registry.findDefinition(definition->getEnabledWhenKey());
            QVERIFY2(dependency, qPrintable(definition->getKey()));
            QVERIFY2(dependency->normalize(definition->getEnabledWhenValue()).has_value(), qPrintable(definition->getKey()));
        }
        QVERIFY2(definition->getDecimals() >= 0 && definition->getDecimals() <= 6, qPrintable(definition->getKey()));
    }

    // Option titles of the open lists 944:8912
    auto titleOf = [&find](const QString& key, const QString& id)
    {
        for (const pdf::PDFSettingOption& option : find(key)->getOptions())
        {
            if (option.id == id)
            {
                return option.getTitle();
            }
        }
        return QString();
    };
    QCOMPARE(titleOf(Keys::colorScheme(), QStringLiteral("auto")), QStringLiteral("Automatic"));
    QCOMPARE(find(Keys::colorScheme())->getOptions().front().id, QStringLiteral("auto"));
    QCOMPARE(titleOf(Keys::renderingEngine(), QStringLiteral("qpainter")), QStringLiteral("QPainter"));
    QCOMPARE(titleOf(Keys::renderingMultithreading(), QStringLiteral("loadBalanced")), QStringLiteral("Multithreading (load balanced)"));
    QCOMPARE(titleOf(Keys::cmsSystem(), QStringLiteral("lcms2")), QStringLiteral("Little CMS 2"));
    QCOMPARE(titleOf(Keys::cmsColorAdaptation(), QStringLiteral("bradford")), QStringLiteral("Bradford method"));
}

void AppCoreTest::languageDefinition()
{
    // Step 5: appearance.language - the language of the system by default (owner
    // 2026-12-26), the twelve options in their order, the first group of General
    pdf::PDFSettingRegistry registry;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&registry);
    const pdf::PDFSettingDefinition* language = registry.findDefinition(pdf::PDFSettingKeys::appearanceLanguage());
    QVERIFY(language);
    QVERIFY(language->isValid());
    QCOMPARE(language->getType(), pdf::PDFSettingDefinition::Type::Option);
    QCOMPARE(language->getDefaultValue(), QVariant(pdf::PDFSettingValues::languageAuto()));
    QCOMPARE(language->getSection(), pdf::PDFSettingDefinitions::sectionGeneral());
    QCOMPARE(language->getAnchor(), QStringLiteral("language"));
    QCOMPARE(language->getTitle(), QStringLiteral("Language"));

    QStringList ids;
    QStringList titles;
    for (const pdf::PDFSettingOption& option : language->getOptions())
    {
        ids << option.id;
        titles << option.getTitle();
    }
    QCOMPARE(ids, QStringList({ "auto", "en", "de", "ko", "es", "cs", "zh_CN", "zh_TW", "fr", "tr", "ru", "it" }));
    QCOMPARE(titles.first(), QStringLiteral("Automatic"));
    QCOMPARE(titles[5], QString::fromUtf8("Čeština – Czech"));
    QCOMPARE(titles[6], QString::fromUtf8("简体中文 – Chinese (Simplified)"));

    // Owner decision Q2: the language switches at once - no tag Restart required
    QVERIFY(language->getTag().isEmpty());

    // Hostile stored values are the default; the first row of General
    QCOMPARE(language->validate(QVariant(QStringLiteral("xx"))), QVariant(QStringLiteral("auto")));
    QCOMPARE(language->validate(QVariant(qint64(1))), QVariant(QStringLiteral("auto")));
    QCOMPARE(language->validate(QVariant(QStringLiteral("cs"))), QVariant(QStringLiteral("cs")));
    QCOMPARE(registry.getSectionDefinitions(pdf::PDFSettingDefinitions::sectionGeneral()).front()->getKey(), pdf::PDFSettingKeys::appearanceLanguage());
    QCOMPARE(registry.getSectionDefinitions(pdf::PDFSettingDefinitions::sectionGeneral())[1]->getKey(), pdf::PDFSettingKeys::colorScheme());
}

void AppCoreTest::applicationEndWaitsForJobs()
{
    // The end of the application waits for the jobs of the global thread pool before the destructor of QApplication
    // goes on (PDFExecutionPolicy::finalize, a post routine): the destructor of QGuiApplication deletes the thread
    // pool of Qt GUI, in which a running job starts the parts of a QImage conversion, and QCoreApplication waits for
    // its global pool only after that (the crash at the exit of the lifetime row bitonal-end-0: the estimate job of
    // Black & White converted an image there, a thread of the deleted pool read its freed pool). The job of the child
    // waits for the destruction of the style, which the destructor of QApplication deletes right after the post
    // routines: it must not come while the job runs.
    const int factor = AppCoreTestHelper::getTimeoutFactor();
    QProcess* process = startChild({ QStringLiteral("--app-end-job") });
    QVERIFY(process->waitForFinished(60000 * factor));
    QCOMPARE(process->exitStatus(), QProcess::NormalExit);
    QCOMPARE(process->exitCode(), 0);
}

#include "tst_appcoretest.moc"
