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

#ifndef PDFFILEOPENEVENTFILTER_H
#define PDFFILEOPENEVENTFILTER_H

#include "pdfprogramcontroller.h"

#include <QEvent>
#include <QFileOpenEvent>
#include <QObject>

namespace pdfviewer
{

/// macOS does not pass a file chosen in Finder (double click, "Open With", drop on the
/// Dock icon) on the command line, but sends a file open event to the running application.
/// This filter opens the file in the program controller.
class PDFFileOpenEventFilter : public QObject
{
public:
    explicit PDFFileOpenEventFilter(PDFProgramController* programController, QObject* parent = nullptr) :
        QObject(parent),
        m_programController(programController)
    {

    }

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::FileOpen)
        {
            const QString fileName = static_cast<QFileOpenEvent*>(event)->file();
            if (!fileName.isEmpty())
            {
                m_programController->openDocument(fileName);
            }
            return true;
        }

        return QObject::eventFilter(watched, event);
    }

private:
    PDFProgramController* m_programController;
};

}   // namespace pdfviewer

#endif // PDFFILEOPENEVENTFILTER_H
