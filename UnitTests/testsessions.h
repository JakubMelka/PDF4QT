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

#ifndef TESTSESSIONS_H
#define TESTSESSIONS_H

#include "pdfdatabasestatement.h"
#include "pdfsessionrepository.h"

#include <optional>
#include <vector>

namespace pdftest
{

/// Sessions of the windows in the tests (PDFSessionRepository)
class TestSessions
{
public:
    TestSessions() = delete;

    /// A window with the documents closes at the time (0 = now)
    static pdf::PDFDatabaseError close(pdf::PDFSessionRepository repository, const std::vector<pdf::PDFWorkspaceDocument>& documents, qint64 time = 0)
    {
        return store(repository, pdf::PDFSessionWindow::create(), documents, true, time);
    }

    /// A store of the window
    static pdf::PDFDatabaseError store(pdf::PDFSessionRepository repository, const pdf::PDFSessionWindow& window, const std::vector<pdf::PDFWorkspaceDocument>& documents, bool isClosed, qint64 time = 0)
    {
        pdf::PDFSessionUpdate update;
        update.window = window;
        update.documents = documents;
        update.isClosed = isClosed;
        repository.setCurrentTime(time);
        return repository.storeWindow(update);
    }

    /// The last ended session
    static std::optional<pdf::PDFSession> getLast(const pdf::PDFSessionRepository& repository)
    {
        const std::vector<pdf::PDFSession> sessions = repository.getSessions();
        return sessions.empty() ? std::nullopt : std::optional<pdf::PDFSession>(sessions.front());
    }

    /// All ended sessions go (Clear history of another window)
    static bool clear(pdf::PDFDatabase* database)
    {
        pdf::PDFDatabaseTransaction transaction(database->getConnection());
        return transaction.isActive() && !pdf::PDFSessionRepository::deleteEndedSessions(database->getConnection()).isError() && transaction.commit();
    }
};

}   // namespace pdftest

#endif // TESTSESSIONS_H
