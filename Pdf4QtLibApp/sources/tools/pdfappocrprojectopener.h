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

#ifndef PDFAPPOCRPROJECTOPENER_H
#define PDFAPPOCRPROJECTOPENER_H

#include "pdfappglobal.h"

#include <QObject>
#include <QPointer>
#include <QString>

namespace pdf
{

class PDFAppMainWindow;

/// Opens a project of Recognize Text from outside of the tool (a double click on an .ocrproj file, the
/// command line, a file of another instance): a project does not contain its PDF, only the name of its
/// file. The name is read outside of the GUI thread (PDFOCRProjectJob::readDocumentName). The PDF is
/// taken from the folder of the project, where the tool saves the project; when it is not there, a file
/// dialog asks for it. Then the PDF opens in the window with the tool, which loads the project
/// (PDFAppOpenRequest::ocrProjectFile) and compares it with the document as for "Open project…".
///
/// A child of the window for one project; it retires itself at the end. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrProjectOpener : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrProjectOpener(PDFAppMainWindow* window);

    /// The file is a project by its extension
    static bool isProjectFile(const QString& fileName);

    /// Starts to open the project (an absolute path); called once
    void open(const QString& projectFileName);

private:
    /// The file can be the document of a project: an existing PDF, never a project (it would name another one)
    static bool isDocumentFile(const QString& fileName);

    void onDocumentNameRead();
    void onDocumentChosen(const QString& fileName);

    /// The end: the window opens the document with the tool (the last call)
    void openDocument(const QString& documentFileName);

    /// The end: the window shows the reason in the dialog open-failed (the last call)
    void fail(const QString& reason);

    QPointer<PDFAppMainWindow> m_window;
    QString m_projectFileName;
};

}   // namespace pdf

#endif // PDFAPPOCRPROJECTOPENER_H
