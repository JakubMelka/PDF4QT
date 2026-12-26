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

#include "pdfsessionrepository.h"
#include "pdfappsysteminfo.h"
#include "pdfdatabasestatement.h"
#include "pdfrecentrepository.h"
#include "pdfrepositoryhelper.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QRandomGenerator>

#include <algorithm>
#include <limits>

namespace pdf
{

/// Helpers of the repository of the sessions
class PDFSessionRepositoryHelper
{
public:
    PDFSessionRepositoryHelper() = delete;

    /// Most rows, which are read (a database written by another version)
    static constexpr int MAXIMUM_ROWS = 1000;

    static constexpr int MAXIMUM_TOKEN_LENGTH = 128;

    /// Row of the table session
    class Row
    {
    public:
        qint64 id = 0;
        QString token;
        qint64 saved = 0;
        qint64 previous = 0;
        bool isEnded = true;    ///< Closed, or its process does not run
    };

    /// Rows, the last stored first (not by the clock, which may be moved back)
    static std::vector<Row> readRows(PDFDatabaseConnection* connection)
    {
        constexpr qint64 maximumInteger = std::numeric_limits<qint64>::max();

        std::vector<Row> rows;
        PDFDatabaseStatement statement(connection, "SELECT id, window_token, process_id, process_identity, saved, closed, previous FROM session "
                                                   "ORDER BY store_order DESC, id DESC LIMIT ?1");
        statement.bindInt64(1, MAXIMUM_ROWS);
        while (statement.next())
        {
            Row row;
            row.id = PDFRepositoryHelper::readInteger(statement, 0, 0, 1, maximumInteger);
            if (row.id <= 0)
            {
                continue;
            }
            row.token = PDFRepositoryHelper::readText(statement, 1, MAXIMUM_TOKEN_LENGTH);
            row.saved = PDFRepositoryHelper::readInteger(statement, 4, 0, 0, maximumInteger);
            row.previous = PDFRepositoryHelper::readInteger(statement, 6, 0, 0, maximumInteger);
            const bool isClosed = PDFRepositoryHelper::readInteger(statement, 5, 1, 0, 1) != 0;
            row.isEnded = isClosed || !PDFAppProcessInfo::isSameProcessRunning(PDFRepositoryHelper::readInteger(statement, 2, 0, 0, maximumInteger),
                                                                               PDFRepositoryHelper::readText(statement, 3, MAXIMUM_TOKEN_LENGTH));
            rows.push_back(std::move(row));
        }
        return rows;
    }

    static std::vector<PDFWorkspaceDocument> readDocuments(PDFDatabaseConnection* connection, qint64 id)
    {
        std::vector<PDFWorkspaceDocument> documents;
        PDFDatabaseStatement statement(connection, "SELECT CASE WHEN typeof(path) = 'text' AND length(path) <= 32767 THEN path END, page "
                                                   "FROM session_document WHERE session_id = ?1 ORDER BY position LIMIT ?2");
        statement.bindInt64(1, id);
        statement.bindInt64(2, PDFSessionRepository::MAXIMUM_DOCUMENTS);
        while (statement.next())
        {
            PDFWorkspaceDocument document;
            document.path = PDFRepositoryHelper::readText(statement, 0, PDFRepositoryHelper::MAXIMUM_PATH_LENGTH);
            if (PDFRepositoryHelper::isValidStoredPath(document.path))
            {
                document.page = int(PDFRepositoryHelper::readInteger(statement, 1, 0, 0, PDFRecentRepository::MAXIMUM_PAGE));
                documents.push_back(std::move(document));
            }
        }
        return documents;
    }

    static PDFSession createSession(PDFDatabaseConnection* connection, const Row& row)
    {
        PDFSession session;
        session.id = row.id;
        session.saved = row.saved;
        session.documents = readDocuments(connection, row.id);
        session.documentCount = int(session.documents.size());
        return session;
    }

    static PDFDatabaseError execute(PDFDatabaseConnection* connection, const char* sql, qint64 id)
    {
        PDFDatabaseStatement statement(connection, sql);
        statement.bindInt64(1, id);
        return statement.execute() ? PDFDatabaseError() : statement.getError();
    }

    static PDFDatabaseError deleteSession(PDFDatabaseConnection* connection, qint64 id)
    {
        // The documents first: the cascade works only with foreign_keys=ON
        const PDFDatabaseError error = execute(connection, "DELETE FROM session_document WHERE session_id = ?1", id);
        return error.isError() ? error : execute(connection, "DELETE FROM session WHERE id = ?1", id);
    }

    /// Writes the documents of the session (the invalid ones are left out)
    static PDFDatabaseError writeDocuments(PDFDatabaseConnection* connection, qint64 id, const std::vector<PDFWorkspaceDocument>& documents)
    {
        const PDFDatabaseError error = execute(connection, "DELETE FROM session_document WHERE session_id = ?1", id);
        if (error.isError())
        {
            return error;
        }

        PDFDatabaseStatement statement(connection, "INSERT INTO session_document(session_id, position, path, page) VALUES (?1, ?2, ?3, ?4)");
        for (size_t i = 0; i < documents.size(); ++i)
        {
            const PDFWorkspaceDocument& document = documents[i];
            statement.bindInt64(1, id);
            statement.bindInt64(2, qint64(i));
            statement.bindText(3, document.path);
            if (document.page > 0 && document.page <= PDFRecentRepository::MAXIMUM_PAGE)
            {
                statement.bindInt64(4, document.page);
            }
            else
            {
                statement.bindNull(4);
            }
            if (!statement.execute())
            {
                return statement.getError();
            }
        }
        return PDFDatabaseError();
    }

    /// The document leaves the session, an empty session is deleted
    static PDFDatabaseError removeDocument(PDFDatabaseConnection* connection, qint64 id, const QString& path)
    {
        {
            PDFDatabaseStatement statement(connection, "DELETE FROM session_document WHERE session_id = ?1 AND path = ?2");
            statement.bindInt64(1, id);
            statement.bindText(2, path);
            if (!statement.execute())
            {
                return statement.getError();
            }
        }
        if (connection->getChanges() == 0)
        {
            // Another window has restored the document, or the history was cleared
            return PDFDatabaseError();
        }
        if (readDocuments(connection, id).empty())
        {
            return deleteSession(connection, id);
        }
        return execute(connection, "UPDATE session SET revision = revision + 1 WHERE id = ?1", id);
    }

    /// At most MAXIMUM_SESSIONS ended sessions stay (see the class); \p windowId is the
    /// session of the window, which is stored
    static PDFDatabaseError prune(PDFDatabaseConnection* connection, qint64 windowId)
    {
        std::vector<Row> ended;
        std::vector<qint64> keptIds = { windowId };
        for (Row& row : readRows(connection))
        {
            if (!row.isEnded || row.id == windowId)
            {
                keptIds.push_back(row.previous);
            }
            if (row.isEnded)
            {
                ended.push_back(std::move(row));
            }
        }

        while (ended.size() > size_t(PDFSessionRepository::MAXIMUM_SESSIONS))
        {
            // The oldest one, which is not protected; the limit holds also when all are
            size_t index = ended.size() - 1;
            for (size_t i = ended.size(); i > 0; --i)
            {
                if (std::find(keptIds.cbegin(), keptIds.cend(), ended[i - 1].id) == keptIds.cend())
                {
                    index = i - 1;
                    break;
                }
            }

            const PDFDatabaseError error = deleteSession(connection, ended[index].id);
            if (error.isError())
            {
                return error;
            }
            ended.erase(ended.begin() + std::ptrdiff_t(index));
        }
        return PDFDatabaseError();
    }

    /// The busy timeout of the connection for the time of a store, which does not wait
    class BusyTimeoutGuard
    {
    public:
        explicit BusyTimeoutGuard(PDFDatabaseConnection* connection, bool isWaiting) :
            m_connection(connection && !isWaiting ? connection : nullptr),
            m_timeout(m_connection ? m_connection->getBusyTimeout() : 0)
        {
            if (m_connection)
            {
                m_connection->setBusyTimeout(0);
            }
        }

        ~BusyTimeoutGuard()
        {
            if (m_connection)
            {
                m_connection->setBusyTimeout(m_timeout);
            }
        }

        Q_DISABLE_COPY_MOVE(BusyTimeoutGuard)

    private:
        PDFDatabaseConnection* m_connection;
        int m_timeout;
    };
};

PDFSessionWindow PDFSessionWindow::create()
{
    PDFSessionWindow window;
    window.token = QString::number(QRandomGenerator::system()->generate64(), 16) + QString::number(QRandomGenerator::system()->generate64(), 16);
    window.processId = QCoreApplication::applicationPid();
    window.processIdentity = PDFAppProcessInfo::getProcessIdentity(window.processId);
    return window;
}

PDFSessionRepository::PDFSessionRepository(PDFDatabase* database) :
    m_database(database)
{

}

qint64 PDFSessionRepository::getCurrentTime() const
{
    return m_currentTime > 0 ? m_currentTime : QDateTime::currentMSecsSinceEpoch();
}

PDFDatabaseConnection* PDFSessionRepository::getConnection() const
{
    return m_database ? m_database->getConnection() : nullptr;
}

std::vector<PDFSession> PDFSessionRepository::getSessions() const
{
    std::vector<PDFSession> sessions;
    PDFDatabaseConnection* connection = getConnection();
    for (const PDFSessionRepositoryHelper::Row& row : PDFSessionRepositoryHelper::readRows(connection))
    {
        if (sessions.size() >= size_t(MAXIMUM_SESSIONS))
        {
            break;
        }
        if (row.isEnded)
        {
            PDFSession session = PDFSessionRepositoryHelper::createSession(connection, row);
            if (!session.documents.empty())
            {
                sessions.push_back(std::move(session));
            }
        }
    }
    return sessions;
}

std::optional<PDFSession> PDFSessionRepository::getSession(qint64 id) const
{
    for (PDFSession& session : getSessions())
    {
        if (session.id == id)
        {
            return std::move(session);
        }
    }
    return std::nullopt;
}

PDFDatabaseError PDFSessionRepository::storeWindow(const PDFSessionUpdate& update)
{
    if (update.window.token.isEmpty() || update.window.token.size() > PDFSessionRepositoryHelper::MAXIMUM_TOKEN_LENGTH)
    {
        return PDFDatabaseError::fromMessage(QCoreApplication::translate("pdf::PDFSessionRepository", "Invalid window of the session."));
    }

    std::vector<PDFWorkspaceDocument> documents;
    for (const PDFWorkspaceDocument& document : update.documents)
    {
        if (documents.size() < size_t(MAXIMUM_DOCUMENTS) && PDFRepositoryHelper::isValidStoredPath(document.path))
        {
            documents.push_back(document);
        }
    }

    PDFDatabaseConnection* connection = getConnection();
    PDFSessionRepositoryHelper::BusyTimeoutGuard guard(connection, update.isWaiting);
    PDFDatabaseTransaction transaction(connection);
    if (!transaction.isActive())
    {
        return transaction.getError();
    }

    // The row of the window; it is missing also when another instance has imported settings
    qint64 windowId = 0;
    qint64 newestId = 0;
    for (const PDFSessionRepositoryHelper::Row& row : PDFSessionRepositoryHelper::readRows(connection))
    {
        if (row.token == update.window.token)
        {
            windowId = row.id;
        }
        else if (row.isEnded && newestId == 0)
        {
            newestId = row.id;
        }
    }

    PDFDatabaseError error;
    if (documents.empty())
    {
        if (windowId > 0)
        {
            error = PDFSessionRepositoryHelper::deleteSession(connection, windowId);
        }
    }
    else
    {
        const qint64 now = getCurrentTime();
        if (windowId == 0)
        {
            PDFDatabaseStatement statement(connection, "INSERT INTO session(window_token, process_id, process_identity, started, saved, closed, previous, revision, store_order) "
                                                       "VALUES (?1, ?2, ?3, ?4, ?4, ?5, ?6, 0, (SELECT COALESCE(MAX(store_order), 0) + 1 FROM session))");
            statement.bindText(1, update.window.token);
            statement.bindInt64(2, update.window.processId);
            statement.bindText(3, update.window.processIdentity);
            statement.bindInt64(4, now);
            statement.bindInt64(5, update.isClosed ? 1 : 0);
            statement.bindInt64(6, newestId);
            if (!statement.execute())
            {
                return statement.getError();
            }
            windowId = connection->getLastInsertRowId();
        }
        else
        {
            // A trigger fires for a listed column also when its value stays, so a store of a
            // running window does not name the column closed: it is no notification
            PDFDatabaseStatement statement(connection, "UPDATE session SET saved = ?2, store_order = (SELECT MAX(store_order) + 1 FROM session) WHERE id = ?1");
            statement.bindInt64(1, windowId);
            statement.bindInt64(2, now);
            if (!statement.execute())
            {
                return statement.getError();
            }

            PDFDatabaseStatement closed(connection, "UPDATE session SET closed = ?2 WHERE id = ?1 AND closed IS NOT ?2");
            closed.bindInt64(1, windowId);
            closed.bindInt64(2, update.isClosed ? 1 : 0);
            if (!closed.execute())
            {
                return closed.getError();
            }
        }
        error = PDFSessionRepositoryHelper::writeDocuments(connection, windowId, documents);
    }
    if (error.isError())
    {
        return error;
    }

    for (const std::pair<qint64, QString>& restored : update.restoredDocuments)
    {
        if (restored.first > 0 && restored.first != windowId)
        {
            error = PDFSessionRepositoryHelper::removeDocument(connection, restored.first, restored.second);
            if (error.isError())
            {
                return error;
            }
        }
    }

    error = PDFSessionRepositoryHelper::prune(connection, windowId);
    if (error.isError())
    {
        return error;
    }
    return transaction.commit() ? PDFDatabaseError() : transaction.getError();
}

PDFDatabaseError PDFSessionRepository::deleteEndedSessions(PDFDatabaseConnection* connection)
{
    for (const PDFSessionRepositoryHelper::Row& row : PDFSessionRepositoryHelper::readRows(connection))
    {
        if (row.isEnded)
        {
            const PDFDatabaseError error = PDFSessionRepositoryHelper::deleteSession(connection, row.id);
            if (error.isError())
            {
                return error;
            }
        }
    }
    return PDFDatabaseError();
}

}   // namespace pdf
