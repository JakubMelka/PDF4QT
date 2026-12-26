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

#include "pdfappsessionrecorder.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappmainwindow.h"
#include "pdfdeferreddeletion.h"

#include <QTabBar>
#include <QTimer>

#include <algorithm>
#include <limits>

namespace pdf
{

PDFAppSessionRecorder::PDFAppSessionRecorder(PDFAppMainWindow* window, PDFAppContext* context) :
    BaseClass(window),
    m_window(window),
    m_context(context),
    m_sessionWindow(PDFSessionWindow::create())
{
    setObjectName(QStringLiteral("sessionRecorder"));
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(STORE_DELAY);
    connect(m_timer.data(), &QTimer::timeout, this, &PDFAppSessionRecorder::onTimeout);
    PDFDeferredDeletion::setFlushOnRetire(m_timer.data());
    if (m_context && m_context->getDatabase())
    {
        PDFDeferredDeletion::connect(m_context->getDatabase(), &PDFDatabase::stateChanged, this, &PDFAppSessionRecorder::onDatabaseStateChanged);
    }
}

PDFAppSessionRecorder::~PDFAppSessionRecorder() = default;

void PDFAppSessionRecorder::connectTab(PDFAppDocumentTab* tab)
{
    if (!tab)
    {
        return;
    }

    if (PDFAppDocument* document = tab->getDocument())
    {
        PDFDeferredDeletion::connect(document, &PDFAppDocument::stateChanged, this, &PDFAppSessionRecorder::onDocumentStateChanged);
        PDFDeferredDeletion::connect(document, &PDFAppDocument::fileChanged, this, &PDFAppSessionRecorder::schedule);
    }
    if (PDFAppDocumentView* view = tab->getView())
    {
        PDFDeferredDeletion::connect(view, &PDFAppDocumentView::displayedPageChanged, this, &PDFAppSessionRecorder::schedule);
    }
    schedule();
}

void PDFAppSessionRecorder::addOpening(PDFAppDocumentTab* tab, int page, qint64 sessionId, const QString& storedPath)
{
    if (m_isClosed || !tab)
    {
        return;
    }

    Opening opening;
    opening.tab = tab;
    opening.page = qMax(0, page);
    opening.sessionId = sessionId;
    opening.storedPath = storedPath;
    m_openings.push_back(std::move(opening));
    updateOpenings();
    schedule();
}

void PDFAppSessionRecorder::onDocumentStateChanged()
{
    updateOpenings();
    schedule();
}

void PDFAppSessionRecorder::updateOpenings()
{
    for (Opening& opening : m_openings)
    {
        const PDFAppDocument* document = opening.tab ? opening.tab->getDocument() : nullptr;
        opening.isShown = opening.isShown || (document && document->isReady());
    }
}

void PDFAppSessionRecorder::schedule()
{
    // The timer runs from the first change: a document being read is stored too
    if (!m_isClosed && m_timer && !m_timer->isActive())
    {
        m_timer->start();
    }
}

bool PDFAppSessionRecorder::isScheduled() const
{
    return m_timer && m_timer->isActive();
}

void PDFAppSessionRecorder::onTimeout()
{
    store();
}

void PDFAppSessionRecorder::onDatabaseStateChanged()
{
    // Try Again opens the file instead of the database in the memory, which had the session of the window
    if (m_context && m_context->getDatabase() && m_context->getDatabase()->isOpen())
    {
        m_isDatabaseChanged = true;
        schedule();
    }
}

std::vector<PDFWorkspaceDocument> PDFAppSessionRecorder::getDocuments() const
{
    std::vector<PDFWorkspaceDocument> documents;
    for (PDFAppDocumentTab* tab : m_window->getDocumentTabs())
    {
        const PDFAppDocument* tabDocument = tab->getDocument();
        if (!tabDocument || tabDocument->getFilePath().isEmpty())
        {
            continue;
        }

        PDFWorkspaceDocument document;
        document.path = tabDocument->getFilePath();
        const PDFInteger pageIndex = tab->getView() ? tab->getView()->getDisplayedPageIndex() : -1;
        if (pageIndex >= 0)
        {
            document.page = int(qMin<PDFInteger>(pageIndex + 1, std::numeric_limits<int>::max()));
        }
        else
        {
            for (const Opening& opening : m_openings)
            {
                if (opening.tab == tab && opening.page > 0)
                {
                    document.page = opening.page;
                }
            }
        }
        documents.push_back(std::move(document));
    }
    return documents;
}

void PDFAppSessionRecorder::store()
{
    if (!m_isClosed)
    {
        write(getDocuments(), false);
    }
}

void PDFAppSessionRecorder::close()
{
    if (m_isClosed)
    {
        return;
    }

    // The tabs of a retired window are closed already: its last store holds the documents
    write(PDFDeferredDeletion::isRetired(m_window) ? m_storedDocuments : getDocuments(), true);
    m_isClosed = true;
    m_openings.clear();
    if (m_timer)
    {
        m_timer->stop();
    }
}

void PDFAppSessionRecorder::reopen()
{
    if (m_isClosed)
    {
        m_isClosed = false;
        m_sessionWindow = PDFSessionWindow::create();
        m_storedDocuments.clear();
        schedule();
    }
}

void PDFAppSessionRecorder::write(const std::vector<PDFWorkspaceDocument>& documents, bool isClosed)
{
    if (m_timer)
    {
        m_timer->stop();
    }
    if (!m_context || !m_context->getDatabase())
    {
        return;
    }

    // The openings, which have ended: a shown document leaves its old session, a document of a
    // closed tab, which was never shown (a file, which cannot be read), stays in it
    PDFSessionUpdate update;
    std::vector<Opening> openings;
    for (const Opening& opening : m_openings)
    {
        if (opening.isShown)
        {
            if (opening.sessionId > 0)
            {
                update.restoredDocuments.emplace_back(opening.sessionId, opening.storedPath);
            }
        }
        else if (opening.tab && !PDFDeferredDeletion::isRetired(opening.tab))
        {
            openings.push_back(opening);
        }
    }

    const bool hasRow = !m_storedDocuments.empty();
    if (update.restoredDocuments.empty() && (isClosed ? documents.empty() && !hasRow : documents == m_storedDocuments && !(m_isDatabaseChanged && hasRow)))
    {
        m_openings = std::move(openings);
        return;
    }

    update.window = m_sessionWindow;
    update.documents = documents;
    update.isClosed = isClosed;
    update.isWaiting = isClosed;
    const PDFDatabaseError error = m_context->getSessions().storeWindow(update);
    if (error.isBusy() && !isClosed)
    {
        // Another instance is writing: the same documents again after the delay
        schedule();
        return;
    }
    if (error.isError())
    {
        qWarning("The session of the window cannot be stored: %s", qPrintable(error.toString()));
        return;
    }
    m_storedDocuments = documents;
    m_openings = std::move(openings);
    m_isDatabaseChanged = false;
}

}   // namespace pdf

#include "moc_pdfappsessionrecorder.cpp"
