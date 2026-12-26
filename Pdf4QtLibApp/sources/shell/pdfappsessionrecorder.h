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

#ifndef PDFAPPSESSIONRECORDER_H
#define PDFAPPSESSIONRECORDER_H

#include "pdfappglobal.h"
#include "pdfsessionrepository.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <vector>

class QTimer;

namespace pdf
{

class PDFAppContext;
class PDFAppDocumentTab;
class PDFAppMainWindow;

/// Stores the session of a main window (PDFSessionRepository) continuously: a
/// document opened, closed or moved in the tab bar, a page changed, a file saved
/// under another name. The first change starts the timer and the changes before its
/// timeout are one write, so reading writes at most once per STORE_DELAY; nothing is
/// written when the documents and their pages are the same. A document without a file
/// (a copy, an attachment, a new document) is not a part of a session.
///
/// A restored document leaves its old session, when its tab shows it. A missing file, a
/// damaged document or a password, which was not entered, stay in the old session.
///
/// The store of a running window never waits for another instance (it is tried again by the
/// timer), only the last one does. The end of the session of the system stores, but does
/// not close the session: the system may cancel its end and the process may be killed.
///
/// Ownership: a child of the window. The window closes the session in its accepted close,
/// at the quit of the application and at the latest in its destructor, before its tabs go.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppSessionRecorder : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Time from the first change to its store (ms)
    static constexpr int STORE_DELAY = 1000;

    explicit PDFAppSessionRecorder(PDFAppMainWindow* window, PDFAppContext* context);
    virtual ~PDFAppSessionRecorder() override;

    /// Follows the document tab of the window
    void connectTab(PDFAppDocumentTab* tab);

    /// The tab opens a file: \p page (from 1, 0 = unknown) is stored until the document
    /// is shown, \p storedPath leaves the session \p sessionId then (0 = no session)
    void addOpening(PDFAppDocumentTab* tab, int page, qint64 sessionId, const QString& storedPath);

    /// The documents of the window may have changed: they are stored soon
    void schedule();

    /// A store is scheduled
    bool isScheduled() const;

    /// Stores the session of the running window now (nothing, when nothing has changed)
    void store();

    /// The window ends: stores its documents, the session is offered from now on. Nothing is stored later.
    void close();

    bool isClosed() const { return m_isClosed; }

    /// The closed window is shown again: a new session begins (nothing for an open one)
    void reopen();

    /// The window of the rows of the repository
    const PDFSessionWindow& getSessionWindow() const { return m_sessionWindow; }

private:
    /// File being opened by a tab
    struct Opening
    {
        QPointer<PDFAppDocumentTab> tab;
        int page = 0;
        qint64 sessionId = 0;
        QString storedPath;
        bool isShown = false;   ///< The document was read; its tab may have been closed since
    };

    void onDocumentStateChanged();
    void updateOpenings();
    void onTimeout();
    void onDatabaseStateChanged();
    std::vector<PDFWorkspaceDocument> getDocuments() const;
    void write(const std::vector<PDFWorkspaceDocument>& documents, bool isClosed);

    PDFAppMainWindow* m_window = nullptr;   ///< The parent
    QPointer<PDFAppContext> m_context;
    QPointer<QTimer> m_timer;
    PDFSessionWindow m_sessionWindow;
    std::vector<Opening> m_openings;
    std::vector<PDFWorkspaceDocument> m_storedDocuments;
    bool m_isDatabaseChanged = false;       ///< The database may be another one (Try Again): the same documents are stored again
    bool m_isClosed = false;
};

}   // namespace pdf

#endif // PDFAPPSESSIONRECORDER_H
