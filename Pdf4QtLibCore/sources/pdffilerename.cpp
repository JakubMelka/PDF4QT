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

#include "pdffilerename.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <string>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(Q_OS_LINUX)
#include <sys/syscall.h>
#endif
#endif

namespace pdf
{

/// The calls of the system behind PDFFileRename::rename, one per platform
class PDFFileRenameHelper
{
public:
    PDFFileRenameHelper() = delete;

#if defined(Q_OS_WIN)
    /// The name for a call of the Win32 API: native separators; a long absolute name gets the prefix of the extended
    /// length ("\\?\", "\\?\UNC\" for a share), as Qt gives it to the system
    static std::wstring toSystemName(const QString& fileName)
    {
        QString name = QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(fileName).absoluteFilePath()));
        if (name.size() >= MAX_PATH - 12 && !name.startsWith(QLatin1String("\\\\?\\")))
        {
            name = name.startsWith(QLatin1String("\\\\")) ? QStringLiteral("\\\\?\\UNC\\") + name.mid(2) : QStringLiteral("\\\\?\\") + name;
        }
        return name.toStdWString();
    }
#else
    /// The last way, for a file system with neither a rename without a replace nor hard links: lstat(2) sees a name
    /// that exists in any form (a link is not followed), then rename(2) - never a copy; it replaces a link itself and
    /// never writes through it. A name that appears between the two is replaced (the residue of the class comment).
    static PDFFileRename::Result lstatAndRename(const QByteArray& source, const QByteArray& target)
    {
        struct stat status;
        if (::lstat(target.constData(), &status) == 0)
        {
            return PDFFileRename::Result::TargetExists;
        }
        if (errno != ENOENT)
        {
            return PDFFileRename::Result::Failed;
        }
        if (::rename(source.constData(), target.constData()) != 0)
        {
            return errno == EEXIST ? PDFFileRename::Result::TargetExists : PDFFileRename::Result::Failed;
        }
        return PDFFileRename::Result::Renamed;
    }

    /// link(2) + unlink(2): the new name refuses an existing one (also a dangling link); the source goes only after
    /// the new name exists. A link refused for another reason (a file system without hard links: EPERM, ENOSYS,
    /// EOPNOTSUPP, ...) goes the last way.
    static PDFFileRename::Result linkAndUnlink(const QByteArray& source, const QByteArray& target)
    {
        if (::link(source.constData(), target.constData()) != 0)
        {
            return errno == EEXIST ? PDFFileRename::Result::TargetExists : lstatAndRename(source, target);
        }
        if (::unlink(source.constData()) != 0)
        {
            // The new name is taken away again: nothing changed. When that fails too, both names stay on the one file -
            // the target has the content of the source, as after a rename, and the source name is left over
            return ::unlink(target.constData()) == 0 ? PDFFileRename::Result::Failed : PDFFileRename::Result::Renamed;
        }
        return PDFFileRename::Result::Renamed;
    }
#endif
};

PDFFileRename::Result PDFFileRename::rename(const QString& source, const QString& target)
{
    if (source.isEmpty() || target.isEmpty())
    {
        return Result::Failed;
    }

#if defined(Q_OS_WIN)
    // No MOVEFILE_REPLACE_EXISTING (an existing name - also a link - fails), no MOVEFILE_COPY_ALLOWED (never a copy)
    const std::wstring from = PDFFileRenameHelper::toSystemName(source);
    const std::wstring to = PDFFileRenameHelper::toSystemName(target);
    if (::MoveFileExW(from.c_str(), to.c_str(), 0))
    {
        return Result::Renamed;
    }
    const DWORD error = ::GetLastError();
    return (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) ? Result::TargetExists : Result::Failed;
#else
    const QByteArray from = QFile::encodeName(source);
    const QByteArray to = QFile::encodeName(target);
#if defined(Q_OS_LINUX) && defined(SYS_renameat2)
    // renameat2(2): RENAME_NOREPLACE is 1 (linux/fs.h). Any refusal but an existing name (ENOSYS of an old kernel,
    // EINVAL of a file system without the flag, EPERM of a filter of the calls, ...) goes the next way
    constexpr unsigned int RENAME_NO_REPLACE = 1u;
    if (::syscall(SYS_renameat2, AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), RENAME_NO_REPLACE) == 0)
    {
        return Result::Renamed;
    }
    if (errno == EEXIST)
    {
        return Result::TargetExists;
    }
    return PDFFileRenameHelper::linkAndUnlink(from, to);
#elif defined(Q_OS_MACOS)
    // renamex_np(2): RENAME_EXCL refuses an existing target with EEXIST; any other refusal (ENOTSUP of a file system
    // without it, EINVAL, ...) goes the next way
    if (::renamex_np(from.constData(), to.constData(), RENAME_EXCL) == 0)
    {
        return Result::Renamed;
    }
    if (errno == EEXIST)
    {
        return Result::TargetExists;
    }
    return PDFFileRenameHelper::linkAndUnlink(from, to);
#else
    return PDFFileRenameHelper::linkAndUnlink(from, to);
#endif
#endif
}

bool PDFFileRename::isLink(const QString& fileName)
{
    // QFileInfo asks the link itself (lstat / the reparse point), never its target
    const QFileInfo fileInfo(fileName);
    return fileInfo.isSymbolicLink() || fileInfo.isJunction();
}

}   // namespace pdf
