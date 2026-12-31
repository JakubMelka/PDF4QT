// readermain.cpp | Pdf4QtApp/readermain.cpp | rev 1.7.2
#include "readerwindow.h"

#include "config.h"
#include "pdfdeferreddeletion.h"
#include "pdfutils.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QIcon>
#include <QTextStream>
#include <QTranslator>

#include <cstring>

int main(int argc, char* argv[])
{
    QCoreApplication::setOrganizationName(QStringLiteral("MelkaJ"));
    QCoreApplication::setApplicationName(QStringLiteral("PDF4QT"));
    QCoreApplication::setApplicationVersion(QStringLiteral(PDF4QT_PROJECT_VERSION));

    // The deployment probe and command-line help must work without a display.
    for (int i = 1; i < argc && std::strcmp(argv[i], "--"); ++i)
    {
        if (!std::strcmp(argv[i], "--version") || !std::strcmp(argv[i], "-v"))
        {
            QTextStream(stdout) << "PDF4QT " << PDF4QT_PROJECT_VERSION << Qt::endl;
            return 0;
        }
        if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h"))
        {
            QTextStream(stdout) << "Usage: PDF4QT [--help] [--version] [--] [file.pdf ...]" << Qt::endl;
            return 0;
        }
    }

    QApplication app(argc, argv);
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/pdf4qtapp/app-icon.ico")));
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.JakubMelka.Pdf4qt"));
    pdf::PDFSysUtils::prepareSystemLocale();

    QTranslator translator;
    const auto directory = QDir(app.applicationDirPath()).absoluteFilePath(QStringLiteral(PDF4QT_TRANSLATIONS_RELATIVE_PATH));
    if (translator.load(QLocale(), QStringLiteral("PDF4QT"), QStringLiteral("_"), directory))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("PDF documents to open"), QStringLiteral("[file.pdf ...]"));
    parser.process(app);
    int result;
    {
        pdf::ReaderWindow window;
        window.show();
        const auto files = parser.positionalArguments();
        for (const auto& file : files)
            window.openFile(file);
        result = app.exec();
    }
    pdf::PDFDeferredDeletion::flush();
    return result;
}
