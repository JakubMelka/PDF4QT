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

#ifndef PDFAPPSTARTUPMESSAGE_H
#define PDFAPPSTARTUPMESSAGE_H

#include "pdfappglobal.h"

#include <QString>

class QWidget;

namespace pdf
{

/// Text, with which the application ends before it has a window: the answer to --help
/// and --version and the error of --config.
///
/// The text is written to the standard output (an error to the standard error output)
/// of the process. PDF4QT.exe is a program without a console on Windows: its output
/// exists only, when it is redirected (a file, a pipe); otherwise the text is written to
/// the console of the process, which has started it (the command line). Without any of
/// them - a shortcut, the file manager - the text is shown in a window.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppStartupMessage
{
public:
    PDFAppStartupMessage() = delete;

    enum class Kind
    {
        Information,    ///< Standard output
        Error           ///< Standard error output
    };

    /// Writes the text (with an end of the line). \returns false, when nobody can read it
    /// there and a window has to show it: Windows - no redirected output and no console;
    /// other systems - an error, whose output is no terminal (the start from the desktop;
    /// the text is written nevertheless).
    static bool write(const QString& text, Kind kind);

    /// Text as the redirected output gets it: UTF-8 (Windows, lines ended by CR LF), or the
    /// encoding of the system
    static QByteArray encode(const QString& text);

    /// Creates the window with the text; it deletes itself, when it is closed. QApplication
    /// must exist, the caller runs its event loop, which the closed window ends.
    static QWidget* createWindow(const QString& text, Kind kind);
};

}   // namespace pdf

#endif // PDFAPPSTARTUPMESSAGE_H
