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

#include "pdfappcommandline.h"
#include "pdfappcontext.h"
#include "pdfappinstance.h"
#include "pdfapplog.h"
#include "pdfapppaths.h"
#include "pdfappstartupmessage.h"
#include "pdfapptranslator.h"
#include "pdfappwindowfactory.h"
#include "pdfupdatechecker.h"

#include "pdfdeferreddeletion.h"
#include "pdfsettingdefinitions.h"
#include "pdfutils.h"
#include "pdfwidgetstyle.h"

#include <QApplication>
#include <QDir>
#include <QIcon>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>

/// Parts of the start of the application
class PDFAppMain
{
public:
    PDFAppMain() = delete;

    static void setApplicationProperties()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("MelkaJ"));
        QCoreApplication::setApplicationName(QStringLiteral("PDF4QT"));
        QCoreApplication::setApplicationVersion(QStringLiteral(PDF4QT_PROJECT_VERSION));

        // The name of the desktop file: the desktop environments of Linux connect the windows with
        // their launcher by it. Windows does so by the path of PDF4QT.exe (or by the identity of the
        // MSIX package), the application sets no AppUserModelID.
        QGuiApplication::setDesktopFileName(QStringLiteral("io.github.JakubMelka.Pdf4qt"));

        // The first use of the system locale is made here, before any thread of the application starts
        pdf::PDFSysUtils::prepareSystemLocale();
    }

    /// Writes the answer to --help or --version. No screen is needed and nothing of the
    /// application is touched - neither the settings, so the text is in the language of the
    /// system. \returns false, when the options are not given, or when a window has to show it.
    static bool writeInformation(int argc, char* argv[])
    {
        if (!pdf::PDFAppCommandLine::hasInformationArgument(argc, argv))
        {
            return false;
        }

        QCoreApplication application(argc, argv);
        setApplicationProperties();
        const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse(QCoreApplication::arguments(), QDir::currentPath());
        if (!commandLine.isInformationRequested())
        {
            return false;
        }

        pdf::PDFAppTranslator translator;
        translator.setLanguage(pdf::PDFSettingValues::languageAuto());
        return pdf::PDFAppStartupMessage::write(commandLine.getInformationText(QCoreApplication::applicationVersion()), pdf::PDFAppStartupMessage::Kind::Information);
    }

    /// Shows the text in a window of its own until the user closes it
    static void showMessage(QApplication* application, const QString& text, pdf::PDFAppStartupMessage::Kind kind)
    {
        QApplication::setStyle(new pdf::PDFWidgetStyle());
        pdf::PDFAppStartupMessage::createWindow(text, kind)->show();
        application->exec();
    }
};

int main(int argc, char* argv[])
{
    // The window activation token of the launcher is read before QApplication exists:
    // the platform plugin consumes it (X11) - it is forwarded with the files
    const QString activationToken = pdf::PDFAppActivation::readStartupToken();

    if (PDFAppMain::writeInformation(argc, argv))
    {
        return 0;
    }

    QApplication application(argc, argv);
    PDFAppMain::setApplicationProperties();
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/pdf4qtapp/app-icon.ico")));

    // Invalid arguments are shown in the window, never a crash
    const pdf::PDFAppCommandLine commandLine = pdf::PDFAppCommandLine::parse(QCoreApplication::arguments(), QDir::currentPath());

    // The messages before the settings are open: in the language of the system
    if (commandLine.isInformationRequested())
    {
        pdf::PDFAppTranslator translator;
        translator.setLanguage(pdf::PDFSettingValues::languageAuto());
        PDFAppMain::showMessage(&application, commandLine.getInformationText(QCoreApplication::applicationVersion()), pdf::PDFAppStartupMessage::Kind::Information);
        return 0;
    }

    // --config: the folder of the data before anything reads its path. When it cannot be used,
    // the application ends - it never continues with the settings of the normal folder.
    std::optional<pdf::PDFAppCommandLineError> dataDirectoryError = commandLine.getDataDirectoryError();
    if (!dataDirectoryError && !commandLine.getDataDirectory().isEmpty())
    {
        dataDirectoryError = pdf::PDFAppPaths::setDataDirectory(commandLine.getDataDirectory(), commandLine.isPortable());
    }
    if (dataDirectoryError)
    {
        pdf::PDFAppTranslator translator;
        translator.setLanguage(pdf::PDFSettingValues::languageAuto());
        const QString message = dataDirectoryError->getMessage();
        const bool isWritten = pdf::PDFAppStartupMessage::write(message, pdf::PDFAppStartupMessage::Kind::Error);
        const QString platform = QGuiApplication::platformName();
        if (!isWritten && platform != QLatin1String("offscreen") && platform != QLatin1String("minimal"))
        {
            PDFAppMain::showMessage(&application, message, pdf::PDFAppStartupMessage::Kind::Error);
        }
        return 1;
    }

    pdf::PDFAppLogOptions logOptions;
    logOptions.directory = pdf::PDFAppPaths::getLogDirectory();
    logOptions.portable = commandLine.isPortable();
    pdf::PDFAppLog::install(logOptions);

    for (const QString& message : commandLine.getErrorMessages())
    {
        qWarning("%s", qPrintable(message));
    }

    // The digital IDs of a second profile (PDF4QT_APP_DATA_DIRECTORY) stay in its folder
    pdf::PDFAppPaths::installCertificateDirectories();

    // Decision 11: files of a second start are opened by the instance, which holds the
    // name of the forwarding; a start without files and --new-window forward nothing
    // and take the name only, when it is free; the portable mode does not take part
    std::unique_ptr<pdf::PDFAppInstanceServer> instanceServer;
    if (commandLine.isListeningAllowed())
    {
        instanceServer = std::make_unique<pdf::PDFAppInstanceServer>();

        // Relative paths are already absolute (the working directory of this process)
        const pdf::PDFAppInstanceRequest request = pdf::PDFAppInstanceProtocol::createRequest(commandLine, activationToken);
        const pdf::PDFAppInstanceGuard::Mode mode = commandLine.isForwardingAllowed() ? pdf::PDFAppInstanceGuard::Mode::Forward
                                                                                       : pdf::PDFAppInstanceGuard::Mode::ListenIfFree;

        QString error;
        const pdf::PDFAppInstanceGuard::Result result = pdf::PDFAppInstanceGuard::start(pdf::PDFAppInstanceGuard::getServerName(), request, instanceServer.get(),
                                                                                       pdf::PDFAppInstanceClient::DEFAULT_TIMEOUT, &error, mode);
        switch (result)
        {
            case pdf::PDFAppInstanceGuard::Result::Forwarded:
                qInfo("Files were passed to the running instance of PDF4QT.");
                pdf::PDFAppLog::uninstall();
                return 0;

            case pdf::PDFAppInstanceGuard::Result::Listening:
                break;

            case pdf::PDFAppInstanceGuard::Result::Standalone:
                qInfo("PDF4QT starts without receiving forwarded files: %s", qPrintable(error));
                instanceServer.reset();
                break;
        }
    }

    QApplication::setStyle(new pdf::PDFWidgetStyle());

    int exitCode = 0;
    {
        pdf::PDFAppContext context(commandLine);
        context.setInstanceServer(instanceServer.release());
        context.open();

        std::unique_ptr<QWidget> window(pdf::PDFAppWindowFactory::createMainWindow(&context));
        window->show();

        // The automatic check for updates (at most once a day)
        pdf::PDFUpdateChecker::getInstance(&context)->startAutomaticChecks();

        // Smoke tests of the executable quit it after the given time
        bool isQuitTimeValid = false;
        const int quitAfter = qEnvironmentVariableIntValue("PDF4QT_APP_QUIT_AFTER_MS", &isQuitTimeValid);
        if (isQuitTimeValid && quitAfter > 0)
        {
            QTimer::singleShot(quitAfter, &application, &QCoreApplication::quit);
        }

        exitCode = application.exec();
        {
            // The end of the application deletes the window at once - a deliberate synchronous deletion (step A)
            pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
            window.reset();
        }

        // The objects retired at the end (deleteLater) go before the context closes: the loop level is 0 here
        pdf::PDFDeferredDeletion::flush();
    }

    pdf::PDFAppLog::uninstall();
    return exitCode;
}
