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

#ifndef OCRMODELFOLDERGUARD_H
#define OCRMODELFOLDERGUARD_H

// The page General of Settings reads the list of the OCR models when it is shown (its row Language models of text
// recognition): a test that shows the page must not read - or clean up - the models of the person who runs it. The
// folders are read from the environment when a context is opened, so the guard is made before the context.

#include <QByteArray>
#include <QString>
#include <QTemporaryDir>
#include <QtGlobal>

namespace pdftest
{

/// Points the folders of the OCR models of the contexts opened during its lifetime to empty folders of its own and
/// restores the previous ones
class OcrModelFolderGuard
{
public:
    OcrModelFolderGuard() :
        m_previousUser(qgetenv(USER_VARIABLE)),
        m_previousBuiltIn(qgetenv(BUILT_IN_VARIABLE))
    {
        qputenv(USER_VARIABLE, m_directory.filePath(QStringLiteral("ocr-user")).toLocal8Bit());
        qputenv(BUILT_IN_VARIABLE, m_directory.filePath(QStringLiteral("ocr-built-in")).toLocal8Bit());
    }

    ~OcrModelFolderGuard()
    {
        restore(USER_VARIABLE, m_previousUser);
        restore(BUILT_IN_VARIABLE, m_previousBuiltIn);
    }

    OcrModelFolderGuard(const OcrModelFolderGuard&) = delete;
    OcrModelFolderGuard& operator=(const OcrModelFolderGuard&) = delete;

private:
    static constexpr const char* USER_VARIABLE = "PDF4QT_OCR_USER_DIRECTORY";
    static constexpr const char* BUILT_IN_VARIABLE = "PDF4QT_OCR_DATA_DIRECTORY";

    static void restore(const char* variable, const QByteArray& value)
    {
        if (value.isEmpty())
        {
            qunsetenv(variable);
        }
        else
        {
            qputenv(variable, value);
        }
    }

    QTemporaryDir m_directory;
    QByteArray m_previousUser;
    QByteArray m_previousBuiltIn;
};

}   // namespace pdftest

#endif // OCRMODELFOLDERGUARD_H
