#include <QApplication>
#include <QDir>
#include <QImageReader>
#ifndef PDF4QT_READER_ONLY
#include <QSslSocket>
#endif

#include <cstdio>

int main(int argc, char* argv[])
{
    QApplication application(argc, argv);
    const QDir root(QCoreApplication::applicationDirPath());
    if (QGuiApplication::platformName() != QLatin1String("windows"))
    {
        std::fputs("Windows platform failed to initialize.\n", stderr);
        return 1;
    }

#ifndef PDF4QT_READER_ONLY
    // Schannel can otherwise mask a broken OpenSSL deployment.
    if (root.exists(QStringLiteral("plugins/tls/qopensslbackend.dll")) &&
        !QSslSocket::setActiveBackend(QStringLiteral("openssl")))
    {
        std::fputs("Packaged Qt OpenSSL backend failed to initialize.\n", stderr);
        return 1;
    }

    if (!QSslSocket::supportsSsl())
    {
        std::fputs("TLS backend failed to initialize.\n", stderr);
        return 1;
    }
#endif

    const auto paths = QCoreApplication::libraryPaths();
    for (const QString& path : paths)
    {
        if (QDir(path) != root && QDir(path) != QDir(root.filePath(QStringLiteral("plugins"))))
        {
            std::fputs("Unexpected Qt plugin search path outside the deployment.\n", stderr);
            return 1;
        }
    }

    const auto formats = QImageReader::supportedImageFormats();
#ifdef PDF4QT_READER_ONLY
    constexpr auto iconFormat = "ico";
#else
    constexpr auto iconFormat = "svg";
#endif
    if (!formats.contains("jpeg") || !formats.contains(iconFormat))
    {
        std::fprintf(stderr, "Qt JPEG or %s support is unavailable.\n", iconFormat);
        return 1;
    }

    std::puts(qVersion());
    return 0;
}
