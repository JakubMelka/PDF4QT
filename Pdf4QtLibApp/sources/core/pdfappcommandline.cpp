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
#include "pdfappinstance.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QUrl>

#include <utility>

namespace pdf
{

QString PDFAppCommandLineError::getMessage() const
{
    // The argument may be anything: it is shortened for the message
    QString shownArgument = argument;
    if (shownArgument.size() > 260)
    {
        shownArgument = shownArgument.left(257) + QStringLiteral("...");
    }

    switch (kind)
    {
        case Kind::UnknownArgument:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "Unknown argument %1.").arg(shownArgument);
        case Kind::MissingValue:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "The argument %1 needs a value.").arg(shownArgument);
        case Kind::InvalidPage:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "%1 is not a valid page number.").arg(shownArgument);
        case Kind::FileNotFound:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "The file %1 does not exist.").arg(QDir::toNativeSeparators(shownArgument));
        case Kind::NotAFile:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "%1 is not a file.").arg(QDir::toNativeSeparators(shownArgument));
        case Kind::TooManyFiles:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "Too many files. At most %1 files can be opened at once.").arg(PDFAppCommandLine::MAXIMUM_FILES);
        case Kind::InvalidArgument:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "Invalid argument %1.").arg(shownArgument);
        case Kind::NotAFolder:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "%1 is not a folder.").arg(QDir::toNativeSeparators(shownArgument));
        case Kind::FolderNotCreated:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "The folder %1 cannot be created.").arg(QDir::toNativeSeparators(shownArgument));
        case Kind::FolderNotWritable:
            return QCoreApplication::translate("pdf::PDFAppCommandLine", "PDF4QT cannot write into the folder %1.").arg(QDir::toNativeSeparators(shownArgument));
    }

    return QString();
}

QString PDFAppCommandLine::getUsage()
{
    return QCoreApplication::translate("pdf::PDFAppCommandLine", "Usage: PDF4QT [file...] [--page <n>] [--compare <original> <revised>] [--portable] [--new-window] [--config <folder>] [--help] [--version]");
}

QString PDFAppCommandLine::getHelpText()
{
    using Item = std::pair<QString, QString>;
    const std::vector<Item> items =
    {
        Item(QStringLiteral("file..."), QCoreApplication::translate("pdf::PDFAppCommandLine", "Files to open, at most %1. A running PDF4QT opens them in its window.").arg(MAXIMUM_FILES)),
        Item(QStringLiteral("--page <n>"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Open the files at the page n. The first page is 1.")),
        Item(QStringLiteral("--compare <original> <revised>"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Compare two files.")),
        Item(QStringLiteral("--portable"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Write no settings, no history and no logs to the disk.")),
        Item(QStringLiteral("--new-window"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Open a separate window.")),
        Item(QStringLiteral("-c, --config <folder>"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Keep the settings, the history, the certificates and the logs in this folder. It is created when it does not exist.")),
        Item(QStringLiteral("-h, -?, --help"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Show this help and quit.")),
        Item(QStringLiteral("-v, --version"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Show the version and quit.")),
        Item(QStringLiteral("--"), QCoreApplication::translate("pdf::PDFAppCommandLine", "Everything after it is a file."))
    };

    QStringList lines = { getUsage() };
    for (const Item& item : items)
    {
        lines << QString() << item.first << QStringLiteral("    ") + item.second;
    }
    return lines.join(QLatin1Char('\n'));
}

QString PDFAppCommandLine::getVersionText(const QString& version)
{
    return QStringLiteral("PDF4QT %1").arg(version);
}

QString PDFAppCommandLine::getInformationText(const QString& version) const
{
    if (m_version)
    {
        return getVersionText(version);
    }
    return m_help ? getHelpText() : QString();
}

bool PDFAppCommandLine::isHelpArgument(const QString& argument)
{
    return argument == QLatin1String("--help") || argument == QLatin1String("-h") || argument == QLatin1String("-?");
}

bool PDFAppCommandLine::isVersionArgument(const QString& argument)
{
    return argument == QLatin1String("--version") || argument == QLatin1String("-v");
}

bool PDFAppCommandLine::hasInformationArgument(int argc, const char* const* argv)
{
    // The options are ASCII, so the encoding of the arguments does not matter
    for (int i = 1; i < argc && argv[i]; ++i)
    {
        const QString argument = QString::fromLatin1(argv[i]);
        if (isHelpArgument(argument) || isVersionArgument(argument))
        {
            return true;
        }
    }
    return false;
}

void PDFAppCommandLine::addError(PDFAppCommandLineError::Kind kind, const QString& argument)
{
    // Errors are limited as well (random input must not grow the list without limit)
    if (m_errors.size() >= size_t(MAXIMUM_FILES) && kind != PDFAppCommandLineError::Kind::TooManyFiles)
    {
        return;
    }

    PDFAppCommandLineError error;
    error.kind = kind;
    error.argument = argument.left(MAXIMUM_ARGUMENT_LENGTH);
    m_errors.push_back(std::move(error));
}

void PDFAppCommandLine::parsePage(const QString& value, const QString& argument)
{
    bool ok = false;
    const qlonglong page = value.trimmed().toLongLong(&ok, 10);
    if (!ok || page < 1 || page > MAXIMUM_PAGE)
    {
        addError(PDFAppCommandLineError::Kind::InvalidPage, argument);
        return;
    }
    m_page = int(page);
}

void PDFAppCommandLine::parseDataDirectory(const QString& value, const QString& option, const QString& workingDirectory)
{
    PDFAppCommandLineError error;
    if (value.isEmpty())
    {
        // Also --config "%FOLDER%" of a script with an empty variable: never the normal folder
        error.kind = PDFAppCommandLineError::Kind::MissingValue;
        error.argument = option;
        m_dataDirectoryError = std::move(error);
        return;
    }

    const QDir baseDirectory(workingDirectory.isEmpty() ? QDir::currentPath() : workingDirectory);
    const QString path = QDir::cleanPath(baseDirectory.absoluteFilePath(QDir::fromNativeSeparators(value)));
    if (PDFAppInstanceProtocol::isDevicePath(value) || !PDFAppInstanceProtocol::isAcceptedPath(path))
    {
        error.kind = PDFAppCommandLineError::Kind::InvalidArgument;
        error.argument = value.left(MAXIMUM_ARGUMENT_LENGTH);
        m_dataDirectoryError = std::move(error);
        return;
    }
    m_dataDirectory = path;
}

void PDFAppCommandLine::addFile(const QString& argument, const QString& workingDirectory)
{
    const QString filePath = resolveFile(argument, workingDirectory);
    if (filePath.isEmpty() || m_files.contains(filePath))
    {
        return;
    }

    if (m_files.size() >= MAXIMUM_FILES)
    {
        if (m_files.size() == MAXIMUM_FILES)
        {
            bool isReported = false;
            for (const PDFAppCommandLineError& error : m_errors)
            {
                isReported = isReported || error.kind == PDFAppCommandLineError::Kind::TooManyFiles;
            }
            if (!isReported)
            {
                addError(PDFAppCommandLineError::Kind::TooManyFiles, filePath);
            }
        }
        return;
    }

    m_files << filePath;
}

QString PDFAppCommandLine::resolveFile(const QString& argument, const QString& workingDirectory)
{
    if (argument.isEmpty() || argument.size() > MAXIMUM_ARGUMENT_LENGTH || argument.contains(QChar(0)))
    {
        addError(PDFAppCommandLineError::Kind::InvalidArgument, argument);
        return QString();
    }

    QString path = argument;
    if (argument.startsWith(QLatin1String("file:"), Qt::CaseInsensitive))
    {
        // Desktop environments may pass URIs (Exec=... %U)
        const QUrl url(argument);
        if (!url.isValid() || !url.isLocalFile())
        {
            addError(PDFAppCommandLineError::Kind::InvalidArgument, argument);
            return QString();
        }
        path = url.toLocalFile();
    }

    if (path.isEmpty())
    {
        addError(PDFAppCommandLineError::Kind::InvalidArgument, argument);
        return QString();
    }

    const QDir baseDirectory(workingDirectory.isEmpty() ? QDir::currentPath() : workingDirectory);
    const QString absolutePath = QDir::cleanPath(baseDirectory.absoluteFilePath(path));
    if (PDFAppInstanceProtocol::isDevicePath(path) || !PDFAppInstanceProtocol::isAcceptedPath(absolutePath))
    {
        // Device paths of Windows (\\.\PhysicalDrive0, \\?\GLOBALROOT\...) are not documents
        addError(PDFAppCommandLineError::Kind::InvalidArgument, argument);
        return QString();
    }

    const QFileInfo fileInfo(absolutePath);

    if (fileInfo.exists() && fileInfo.isDir())
    {
        addError(PDFAppCommandLineError::Kind::NotAFile, absolutePath);
        return QString();
    }

    QString filePath = absolutePath;
    if (fileInfo.exists())
    {
        const QString canonicalPath = fileInfo.canonicalFilePath();
        if (!canonicalPath.isEmpty())
        {
            filePath = canonicalPath;
        }
    }
    else
    {
        addError(PDFAppCommandLineError::Kind::FileNotFound, absolutePath);
    }
    return filePath;
}

PDFAppCommandLine PDFAppCommandLine::parse(const QStringList& arguments, const QString& workingDirectory)
{
    PDFAppCommandLine commandLine;
    bool isOptionsEnd = false;

    // The first argument is the program
    for (qsizetype i = 1; i < arguments.size(); ++i)
    {
        const QString& argument = arguments[i];

        if (isOptionsEnd || !argument.startsWith(QLatin1Char('-')) || argument == QLatin1String("-"))
        {
            commandLine.addFile(argument, workingDirectory);
            continue;
        }

        if (argument == QLatin1String("--"))
        {
            isOptionsEnd = true;
        }
        else if (argument == QLatin1String("--portable"))
        {
            commandLine.m_portable = true;
        }
        else if (argument == QLatin1String("--compare"))
        {
            // Q7.13: --compare <original> <revised> - the two next arguments, never options; the files are not
            // opened as document tabs (a missing file is kept with FileNotFound, the tab of Compare shows it)
            if (i + 2 >= arguments.size())
            {
                commandLine.addError(PDFAppCommandLineError::Kind::MissingValue, argument);
                i = arguments.size();
            }
            else
            {
                QStringList compareFiles;
                for (int k = 1; k <= 2; ++k)
                {
                    const QString filePath = commandLine.resolveFile(arguments[i + k], workingDirectory);
                    if (!filePath.isEmpty())
                    {
                        compareFiles << filePath;
                    }
                }
                i += 2;

                // Only a complete pair is compared; another --compare replaces the pair
                if (compareFiles.size() == 2)
                {
                    commandLine.m_compareFiles = compareFiles;
                }
            }
        }
        else if (isHelpArgument(argument))
        {
            commandLine.m_help = true;
        }
        else if (isVersionArgument(argument))
        {
            commandLine.m_version = true;
        }
        else if (argument == QLatin1String("--config") || argument == QLatin1String("-c"))
        {
            // An option instead of the folder: the folder was forgotten
            const bool hasValue = i + 1 < arguments.size() && !arguments[i + 1].startsWith(QLatin1Char('-'));
            commandLine.parseDataDirectory(hasValue ? arguments[i + 1] : QString(), argument, workingDirectory);
            i += hasValue ? 1 : 0;
        }
        else if (argument.startsWith(QLatin1String("--config=")) || argument.startsWith(QLatin1String("-c=")))
        {
            const qsizetype separator = argument.indexOf(QLatin1Char('='));
            commandLine.parseDataDirectory(argument.mid(separator + 1), argument.left(separator), workingDirectory);
        }
        else if (argument == QLatin1String("--new-window"))
        {
            commandLine.m_newWindow = true;
        }
        else if (argument == QLatin1String("--page"))
        {
            if (i + 1 >= arguments.size())
            {
                commandLine.addError(PDFAppCommandLineError::Kind::MissingValue, argument);
            }
            else
            {
                ++i;
                commandLine.parsePage(arguments[i], arguments[i]);
            }
        }
        else if (argument.startsWith(QLatin1String("--page=")))
        {
            commandLine.parsePage(argument.mid(7), argument);
        }
        else
        {
            commandLine.addError(PDFAppCommandLineError::Kind::UnknownArgument, argument);
        }
    }

    return commandLine;
}

QStringList PDFAppCommandLine::getErrorMessages() const
{
    QStringList messages;
    for (const PDFAppCommandLineError& error : m_errors)
    {
        messages << error.getMessage();
    }
    return messages;
}

}   // namespace pdf
