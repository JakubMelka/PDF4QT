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

#ifndef TESTUNSAVEDWORK_H
#define TESTUNSAVEDWORK_H

#include "appasyncdialogs.h"
#include "appdocumentfixture.h"
#include "apptoolshellfixture.h"

#include "pdfappsessionend.h"

#include <QDialog>
#include <QLabel>
#include <QRunnable>
#include <QSemaphore>
#include <QThreadPool>

#include <memory>

namespace pdftest
{

/// Holds every run of a tool of the shell, which starts while the gate is closed: the runs work in the global pool, whose
/// threads the gate keeps, so a run stands before its first step until the test opens the gate (open, the destructor). No
/// time and no large document decides how long a run runs. Closed only when nothing else has to work in the pool (the
/// document is open, the preview has ended).
class TestRunGate
{
public:
    /// Closes the gate; isClosed says, that every thread of the pool is kept
    TestRunGate()
    {
        QThreadPool* pool = QThreadPool::globalInstance();
        m_isClosed = AppToolShellFixture::waitFor([pool]() { return pool->activeThreadCount() == 0; });
        if (m_isClosed)
        {
            m_state = std::make_shared<State>();
            m_threadCount = pool->maxThreadCount();
            for (int i = 0; i < m_threadCount; ++i)
            {
                pool->start(new Task(m_state));
            }
            m_isClosed = m_state->entered.tryAcquire(m_threadCount, 15000 * AppDocumentFixture::getTimeoutFactor());
        }
    }

    ~TestRunGate() { open(); }

    TestRunGate(const TestRunGate&) = delete;
    TestRunGate& operator=(const TestRunGate&) = delete;

    bool isClosed() const { return m_isClosed; }

    void open()
    {
        if (m_state)
        {
            m_state->opened.release(m_threadCount);
            m_state.reset();
        }
        m_isClosed = false;
    }

private:
    struct State
    {
        QSemaphore entered;
        QSemaphore opened;
    };

    class Task : public QRunnable
    {
    public:
        explicit Task(std::shared_ptr<State> state) : m_state(std::move(state)) { }

        virtual void run() override
        {
            // Bounded, so a failed test ends too
            m_state->entered.release();
            Q_UNUSED(m_state->opened.tryAcquire(1, 300000 * AppDocumentFixture::getTimeoutFactor()));
        }

    private:
        std::shared_ptr<State> m_state;
    };

    std::shared_ptr<State> m_state;
    int m_threadCount = 0;
    bool m_isClosed = false;
};

/// The session manager of the system, which allows an interaction and counts the canceled ends of the session
class TestSessionManager : public pdf::PDFAppSessionManager
{
public:
    virtual bool allowsInteraction() override { return true; }
    virtual void release() override { }
    virtual void cancel() override { ++cancelCount; }

    int cancelCount = 0;
};

/// What the tests of the unsaved work of the tools share
class UnsavedWorkTestHelper
{
public:
    UnsavedWorkTestHelper() = delete;

    using Outcome = pdf::PDFAppSessionEnd::Outcome;

    /// The end of the session of the system; its question follows from the event loop and is open afterwards
    static Outcome endSession()
    {
        TestSessionManager manager;
        const Outcome outcome = pdf::PDFAppSessionEnd::commitData(&manager);
        AppAsyncDialogs::settle();
        return manager.cancelCount == (outcome == Outcome::NoChanges ? 0 : 1) ? outcome : Outcome::CanceledWithoutInteraction;
    }

    /// What is open in one text ("dialog:toolCloseQuestion"), empty = nothing; more dialogs are more words, so an equal
    /// text says too, that there is no second question
    static QString getOpen() { return AppAsyncDialogs::describeOpen().join(QLatin1Char(' ')); }

    /// All texts of the dialog
    static QString getTexts(const QDialog* dialog)
    {
        QStringList texts;
        for (const QLabel* label : dialog ? dialog->findChildren<QLabel*>() : QList<QLabel*>())
        {
            texts << label->text();
        }
        return texts.join(QLatin1Char('\n'));
    }
};

}   // namespace pdftest

#endif // TESTUNSAVEDWORK_H
