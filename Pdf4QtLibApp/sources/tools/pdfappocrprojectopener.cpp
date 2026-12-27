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

#include "pdfappocrprojectopener.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappfiledrop.h"
#include "pdfappmainwindow.h"
#include "pdfdocumenttoolguiregistry.h"

#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfocrprojectjob.h"

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace pdf
{

PDFAppOcrProjectOpener::PDFAppOcrProjectOpener(PDFAppMainWindow* window) :
    BaseClass(window),
    m_window(window)
{
}

bool PDFAppOcrProjectOpener::isProjectFile(const QString& fileName)
{
    return PDFOCRProjectJob::hasProjectExtension(fileName);
}

bool PDFAppOcrProjectOpener::isDocumentFile(const QString& fileName)
{
    // A project named as the document of a project would be opened again and again
    return QFileInfo(fileName).isFile() && !isProjectFile(fileName) && PDFAppFileDrop::isPdfFile(fileName);
}

void PDFAppOcrProjectOpener::open(const QString& projectFileName)
{
    m_projectFileName = QFileInfo(projectFileName).absoluteFilePath();
    if (!PDFDocumentToolGUIRegistry::getFactory(QString::fromLatin1(PDFDocumentToolOcr::TOOL_ID)))
    {
        fail(tr("Recognize Text is not available"));
        return;
    }

    // One asynchronous job: the path is copied, nothing of the opener is used by it
    QFutureWatcher<PDFOCRProjectDocumentName>* watcher = new QFutureWatcher<PDFOCRProjectDocumentName>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, &PDFAppOcrProjectOpener::onDocumentNameRead);
    watcher->setFuture(QtConcurrent::run(&PDFOCRProjectJob::readDocumentName, m_projectFileName));
}

void PDFAppOcrProjectOpener::onDocumentNameRead()
{
    const QFutureWatcher<PDFOCRProjectDocumentName>* watcher = static_cast<const QFutureWatcher<PDFOCRProjectDocumentName>*>(sender());
    if (!watcher || !m_window || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFOCRProjectDocumentName name = watcher->result();
    if (!name.outcome.isDone())
    {
        fail(name.outcome.reason);
        return;
    }

    const QFileInfo project(m_projectFileName);
    const QString documentFileName = name.fileName.isEmpty() ? QString() : project.dir().filePath(name.fileName);
    if (!documentFileName.isEmpty() && isDocumentFile(documentFileName))
    {
        openDocument(documentFileName);
        return;
    }

    const QString title = name.fileName.isEmpty() ? tr("Choose the PDF of the Project %1").arg(project.fileName())
                                                  : tr("Choose the PDF of the Project %1 (%2)").arg(project.fileName(), name.fileName);
    if (!PDFAppPanelFileDialogs::requestOpenFileName(m_window, title, project.path(), tr("PDF documents (*.pdf)"), this, &PDFAppOcrProjectOpener::onDocumentChosen))
    {
        PDFDeferredDeletion::retire(this);
    }
}

void PDFAppOcrProjectOpener::onDocumentChosen(const QString& fileName)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (fileName.isEmpty() || !m_window)
    {
        PDFDeferredDeletion::retire(this);
        return;
    }
    if (!isDocumentFile(fileName))
    {
        fail(tr("The chosen file %1 is not a PDF document").arg(QFileInfo(fileName).fileName()));
        return;
    }
    openDocument(fileName);
}

void PDFAppOcrProjectOpener::openDocument(const QString& documentFileName)
{
    PDFAppOpenRequest request;
    request.filePath = documentFileName;
    request.toolId = QString::fromLatin1(PDFDocumentToolOcr::TOOL_ID);
    request.ocrProjectFile = m_projectFileName;
    const QPointer<PDFAppMainWindow> window = m_window;
    PDFDeferredDeletion::retire(this);
    window->openDocuments(std::vector<PDFAppOpenRequest>({ request }));
}

void PDFAppOcrProjectOpener::fail(const QString& reason)
{
    PDFAppOpenFailure failure;
    failure.name = m_projectFileName.left(1024);
    failure.reason = reason;
    const QPointer<PDFAppMainWindow> window = m_window;
    PDFDeferredDeletion::retire(this);
    window->reportOpenFailures({ failure });
}

}   // namespace pdf

#include "moc_pdfappocrprojectopener.cpp"
