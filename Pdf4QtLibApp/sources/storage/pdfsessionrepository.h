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

#ifndef PDFSESSIONREPOSITORY_H
#define PDFSESSIONREPOSITORY_H

#include "pdfappglobal.h"
#include "pdfdatabase.h"
#include "pdfworkspacerepository.h"

#include <QPointer>
#include <QString>

#include <optional>
#include <utility>
#include <vector>

namespace pdf
{

class PDFDatabaseConnection;

/// Session: the documents of a window of the application, which has ended (it was
/// closed, or its process does not run any more)
class PDF4QTLIBAPPSHARED_EXPORT PDFSession
{
public:
    qint64 id = 0;
    qint64 saved = 0;       ///< The last store (ms since the epoch): the time of the close, after a crash the last change
    int documentCount = 0;
    std::vector<PDFWorkspaceDocument> documents;
};

/// Window, whose session is stored: a random token of the window and its process
/// with the identity of the process (PDFAppProcessInfo::getProcessIdentity - a process
/// id used again by the system is not the process of the window)
class PDF4QTLIBAPPSHARED_EXPORT PDFSessionWindow
{
public:
    QString token;
    qint64 processId = 0;
    QString processIdentity;

    /// A new token and the current process
    static PDFSessionWindow create();
};

/// Change of the session of a window (PDFSessionRepository::storeWindow), one transaction
class PDF4QTLIBAPPSHARED_EXPORT PDFSessionUpdate
{
public:
    PDFSessionWindow window;

    /// Documents open in the window in the order of the tabs. None = the window has no session.
    std::vector<PDFWorkspaceDocument> documents;

    /// The window closes: its session has ended and it is offered
    bool isClosed = false;

    /// Documents of ended sessions (id of the session, stored path), which are open in
    /// the window now: they leave their session, an empty session is deleted. A document,
    /// which could not be opened, is not here - it stays in its session.
    std::vector<std::pair<qint64, QString>> restoredDocuments;

    /// Wait for another instance, which is writing (the last store of a window). A store
    /// of a running window does not wait: it is busy at once and it is tried again later.
    bool isWaiting = true;
};

/// Sessions of the windows (tables session and session_document): what Continue on Home
/// and Restore last session on Open and Recent offer.
///
/// A window stores its documents continuously from its first document, so its session
/// survives a crash and a kill. More windows and processes write at once, each only the
/// row of its own token; a restored document moves from its old session to the session of
/// the window in one transaction. A session of a running window is never offered.
///
/// MAXIMUM_SESSIONS ended sessions are kept. When there are more, the oldest one goes, but
/// not the one, which was the newest when the closing window (or a running one) got its
/// first document: several windows closed together do not push the ten documents of
/// yesterday out before they were offered as an older session.
///
/// The notifications (topic getTopic) tell only what changes the offer: a window has
/// closed, a session has lost a document or it has gone. The documents and the pages of a
/// running window wake nobody. Rows are untrusted. Usable in any thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFSessionRepository
{
public:
    /// Ended sessions, which are kept and offered (owner 2026-12-25)
    static constexpr int MAXIMUM_SESSIONS = 3;

    /// Most documents of a session (the most files opened by one request); more are left out
    static constexpr int MAXIMUM_DOCUMENTS = 500;

    static QString getTopic() { return QStringLiteral("session"); }

    explicit PDFSessionRepository(PDFDatabase* database);

    /// Fixed time of the writes (tests); 0 = the current time
    void setCurrentTime(qint64 time) { m_currentTime = time; }

    /// Ended sessions with their documents, the newest first, at most MAXIMUM_SESSIONS
    std::vector<PDFSession> getSessions() const;

    /// Ended session of the id
    std::optional<PDFSession> getSession(qint64 id) const;

    /// Stores the session of a window. A document with an invalid path is left out, an
    /// invalid page is unknown: the others are stored.
    PDFDatabaseError storeWindow(const PDFSessionUpdate& update);

    /// Deletes the ended sessions inside of the open transaction of the connection
    /// (Clear history); the sessions of the running windows stay
    static PDFDatabaseError deleteEndedSessions(PDFDatabaseConnection* connection);

private:
    qint64 getCurrentTime() const;
    PDFDatabaseConnection* getConnection() const;

    QPointer<PDFDatabase> m_database;
    qint64 m_currentTime = 0;
};

}   // namespace pdf

#endif // PDFSESSIONREPOSITORY_H
