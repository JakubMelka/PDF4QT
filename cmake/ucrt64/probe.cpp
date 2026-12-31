#include <QApplication>
#include <QDir>
#include <QImageReader>
#include <QSslSocket>

#include <cstdio>

int main(int argc, char* argv[])
{
    QApplication application(argc, argv);
    const QDir root(QCoreApplication::applicationDirPath());
    // Schannel can otherwise mask a broken OpenSSL deployment.
    if (root.exists(QStringLiteral("plugins/tls/qopensslbackend.dll")) &&
        !QSslSocket::setActiveBackend(QStringLiteral("openssl")))
    {
        std::fputs("Packaged Qt OpenSSL backend failed to initialize.\n", stderr);
        return 1;
    }

    if (QGuiApplication::platformName() != QLatin1String("windows") || !QSslSocket::supportsSsl())
    {
        std::fputs("Windows platform or TLS backend failed to initialize.\n", stderr);
        return 1;
    }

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
    if (!formats.contains("jpeg") || !formats.contains("svg"))
    {
        std::fputs("Qt JPEG or SVG support is unavailable.\n", stderr);
        return 1;
    }

    std::puts(qVersion());
    return 0;
}
