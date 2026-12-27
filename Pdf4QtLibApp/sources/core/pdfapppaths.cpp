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

#include "pdfapppaths.h"
#include "pdfdatabase.h"
#include "pdfdatabaseschema.h"

#include "pdfcertificatemanager.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryFile>

#if defined(Q_OS_WIN)
#include <stdlib.h>
#include <qt_windows.h>
#endif

#include <vector>

namespace pdf
{

/// Helpers of the paths of the application
class PDFAppPathsHelper
{
public:
    PDFAppPathsHelper() = delete;

    static constexpr const char* DATA_DIRECTORY_VARIABLE = "PDF4QT_APP_DATA_DIRECTORY";

    static bool setDataDirectoryVariable(const QString& directory)
    {
#if defined(Q_OS_WIN)
        // qputenv takes the text in the ANSI code page, which cannot write every path
        return _wputenv_s(QString::fromLatin1(DATA_DIRECTORY_VARIABLE).toStdWString().c_str(), directory.toStdWString().c_str()) == 0;
#else
        return qputenv(DATA_DIRECTORY_VARIABLE, directory.toLocal8Bit());
#endif
    }

    /// Path of an existing folder without links (empty, when the system does not tell it)
    static QString resolveExistingFolder(const QString& path)
    {
#if defined(Q_OS_WIN)
        // Also junctions, 8.3 names, drives of subst and mapped drives
        const std::wstring nativePath = QDir::toNativeSeparators(path).toStdWString();
        const HANDLE handle = CreateFileW(nativePath.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle != INVALID_HANDLE_VALUE)
        {
            std::vector<wchar_t> buffer(32 * 1024);
            const DWORD length = GetFinalPathNameByHandleW(handle, buffer.data(), DWORD(buffer.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            CloseHandle(handle);
            if (length > 0 && length < buffer.size())
            {
                return QDir::fromNativeSeparators(QString::fromWCharArray(buffer.data(), qsizetype(length)));
            }
        }
#endif
        return QFileInfo(path).canonicalFilePath();
    }

    /// Identity of a folder, which does not have to exist: the existing part of the path is
    /// resolved, the rest is appended
    static QString getFolderIdentity(const QString& directory)
    {
        QString existingPath = QDir::cleanPath(QDir(directory).absolutePath());
        QString rest;
        while (!QFileInfo::exists(existingPath))
        {
            const QString parentPath = QFileInfo(existingPath).path();
            if (parentPath == existingPath)
            {
                break;
            }
            rest = QLatin1Char('/') + QFileInfo(existingPath).fileName() + rest;
            existingPath = parentPath;
        }

        const QString resolvedPath = resolveExistingFolder(existingPath);
        const QString identity = QDir::cleanPath((resolvedPath.isEmpty() ? existingPath : resolvedPath) + rest);
#if defined(Q_OS_WIN)
        return identity.toCaseFolded();
#else
        return identity;
#endif
    }
};

QString PDFAppPaths::getDataDirectory()
{
    const QString overriddenDirectory = qEnvironmentVariable(PDFAppPathsHelper::DATA_DIRECTORY_VARIABLE);
    if (!overriddenDirectory.isEmpty())
    {
        return QDir::cleanPath(QDir(overriddenDirectory).absolutePath());
    }
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
}

std::optional<PDFAppCommandLineError> PDFAppPaths::setDataDirectory(const QString& directory, bool isPortable)
{
    PDFAppCommandLineError error;
    error.argument = directory;

    const QFileInfo fileInfo(directory);
    if (fileInfo.exists() && !fileInfo.isDir())
    {
        error.kind = PDFAppCommandLineError::Kind::NotAFolder;
        return error;
    }

    if (!isPortable)
    {
#if defined(Q_OS_UNIX)
        // A new folder is accessible only by the user
        const bool isCreated = QDir().mkpath(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#else
        // The permissions of the parent folder: a folder of a USB stick given to this user
        // alone could not be opened on another computer
        const bool isCreated = QDir().mkpath(directory);
#endif
        if (!isCreated)
        {
            error.kind = PDFAppCommandLineError::Kind::FolderNotCreated;
            return error;
        }

        // The permissions of the folder do not say it on every system: a file is written
        QTemporaryFile file(QDir(directory).filePath(QStringLiteral("pdf4qt-XXXXXX.tmp")));
        if (!file.open() || file.write("PDF4QT") < 0 || !file.flush())
        {
            error.kind = PDFAppCommandLineError::Kind::FolderNotWritable;
            return error;
        }
    }

    if (!PDFAppPathsHelper::setDataDirectoryVariable(directory))
    {
        error.kind = PDFAppCommandLineError::Kind::InvalidArgument;
        return error;
    }
    return std::nullopt;
}

QString PDFAppPaths::getDataDirectoryIdentity()
{
    if (qEnvironmentVariableIsEmpty(PDFAppPathsHelper::DATA_DIRECTORY_VARIABLE))
    {
        return QString();
    }

    const QString identity = PDFAppPathsHelper::getFolderIdentity(getDataDirectory());
    const QString userDirectory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return !userDirectory.isEmpty() && identity == PDFAppPathsHelper::getFolderIdentity(userDirectory) ? QString() : identity;
}

QString PDFAppPaths::getDatabaseFilePath()
{
    return PDFDatabaseFiles::getFilePath(getDataDirectory(), PDFDatabaseSchema::getCurrentVersion());
}

QString PDFAppPaths::getLogDirectory()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    // Logs are state data of XDG (owner decision of 19. 10. 2026)
    if (getDataDirectoryIdentity().isEmpty())
    {
        const QString stateDirectory = QStandardPaths::writableLocation(QStandardPaths::StateLocation);
        return stateDirectory.isEmpty() ? QString() : QDir(stateDirectory).filePath(QStringLiteral("logs"));
    }
#endif

    const QString directory = getDataDirectory();
    return directory.isEmpty() ? QString() : QDir(directory).filePath(QStringLiteral("logs"));
}

QString PDFAppPaths::getCertificateDirectory()
{
    if (getDataDirectoryIdentity().isEmpty())
    {
        return QString();
    }
    return QDir(getDataDirectory()).filePath(QStringLiteral("certificates"));
}

void PDFAppPaths::installCertificateDirectories()
{
    const QString directory = getCertificateDirectory();
    if (!directory.isEmpty())
    {
        // The old folders of the user account are read before the folder is replaced
        PDFCertificateManager::setCertificateDirectories(directory, PDFCertificateManager::getOldCertificateDirectories());
    }
}

}   // namespace pdf
