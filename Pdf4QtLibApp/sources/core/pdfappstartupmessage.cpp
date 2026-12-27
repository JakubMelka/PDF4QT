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

#include "pdfappstartupmessage.h"

#include "pdfmessagebox.h"

#include <QCoreApplication>

#if defined(Q_OS_WIN)
#include <qt_windows.h>
#else
#include <cstdio>
#include <unistd.h>
#endif

namespace pdf
{

/// Helpers of the output of the text
class PDFAppStartupMessageHelper
{
public:
    PDFAppStartupMessageHelper() = delete;

    /// Width of the card of the window: the longest line of the usage wraps once
    static constexpr int CARD_WIDTH = 640;

#if defined(Q_OS_WIN)
    static bool writeFile(HANDLE handle, const QByteArray& data)
    {
        DWORD written = 0;
        return WriteFile(handle, data.constData(), DWORD(data.size()), &written, nullptr) && written == DWORD(data.size());
    }

    /// Writes the text to the console of the parent process
    static bool writeConsole(const QString& text)
    {
        const HANDLE console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (console == INVALID_HANDLE_VALUE)
        {
            return false;
        }

        // The command line does not wait for a program without a console: its prompt is
        // already written, the text starts on the next line
        QString consoleText = QLatin1Char('\n') + text + QLatin1Char('\n');
        consoleText.replace(QLatin1Char('\n'), QLatin1String("\r\n"));
        const std::wstring buffer = consoleText.toStdWString();
        DWORD written = 0;
        const bool isWritten = WriteConsoleW(console, buffer.c_str(), DWORD(buffer.size()), &written, nullptr);
        CloseHandle(console);
        return isWritten;
    }
#endif
};

QByteArray PDFAppStartupMessage::encode(const QString& text)
{
    QString output = text + QLatin1Char('\n');
#if defined(Q_OS_WIN)
    return output.replace(QLatin1Char('\n'), QLatin1String("\r\n")).toUtf8();
#else
    return output.toLocal8Bit();
#endif
}

bool PDFAppStartupMessage::write(const QString& text, Kind kind)
{
#if defined(Q_OS_WIN)
    const HANDLE handle = GetStdHandle(kind == Kind::Error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    const DWORD type = handle && handle != INVALID_HANDLE_VALUE ? GetFileType(handle) : FILE_TYPE_UNKNOWN;
    if (type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE)
    {
        // Redirected: a file, a pipe of a script or of another program
        return PDFAppStartupMessageHelper::writeFile(handle, encode(text));
    }

    // The process may have a console already (a console of the debugger, a test)
    const bool isAttached = AttachConsole(ATTACH_PARENT_PROCESS);
    const bool hasConsole = isAttached || GetLastError() == ERROR_ACCESS_DENIED;

    // A character device, which is not the console, is the device NUL: the output is not wanted
    DWORD mode = 0;
    const bool isDiscarded = type == FILE_TYPE_CHAR && !GetConsoleMode(handle, &mode);
    const bool isWritten = isDiscarded || (hasConsole && PDFAppStartupMessageHelper::writeConsole(text));
    if (isAttached)
    {
        FreeConsole();
    }
    return isWritten;
#else
    FILE* stream = kind == Kind::Error ? stderr : stdout;
    const QByteArray data = encode(text);
    fwrite(data.constData(), 1, size_t(data.size()), stream);
    fflush(stream);

    // An error of a start from the desktop is not seen by the user
    return kind != Kind::Error || isatty(fileno(stderr));
#endif
}

QWidget* PDFAppStartupMessage::createWindow(const QString& text, Kind kind)
{
    const bool isError = kind == Kind::Error;
    const QString title = isError ? QCoreApplication::translate("pdf::PDFAppStartupMessage", "PDF4QT cannot start") : QStringLiteral("PDF4QT");
    PDFMessageBox* window = new PDFMessageBox(isError ? PDFThemeIcons::Badge::Critical : PDFThemeIcons::Badge::Information, title, text, QDialogButtonBox::Ok);
    window->setObjectName(QStringLiteral("startupMessage"));
    window->setWindowTitle(QStringLiteral("PDF4QT"));
    window->setBadgeAlignment(Qt::AlignTop);
    window->setCardWidth(PDFAppStartupMessageHelper::CARD_WIDTH);
    window->setAttribute(Qt::WA_DeleteOnClose);
    return window;
}

}   // namespace pdf
