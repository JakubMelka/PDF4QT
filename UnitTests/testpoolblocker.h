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

#ifndef TESTPOOLBLOCKER_H
#define TESTPOOLBLOCKER_H

#include <QSemaphore>
#include <QThreadPool>

#include <memory>

namespace pdftest
{

/// Occupies every thread of the global thread pool, so a task started meanwhile
/// (the writer of a save, the job of a tool) waits in its queue until release()
class TestPoolBlocker
{
public:
    TestPoolBlocker() :
        m_count(QThreadPool::globalInstance()->maxThreadCount())
    {
        for (int i = 0; i < m_count; ++i)
        {
            // The threads share the semaphores: the last ones may leave them after the end of the blocker
            QThreadPool::globalInstance()->start([state = m_state]() { state->started.release(); state->released.acquire(); });
        }
        m_state->started.acquire(m_count);
    }

    ~TestPoolBlocker()
    {
        release();
    }

    TestPoolBlocker(const TestPoolBlocker&) = delete;
    TestPoolBlocker& operator=(const TestPoolBlocker&) = delete;

    void release()
    {
        m_state->released.release(m_count);
        m_count = 0;
    }

private:
    struct State
    {
        QSemaphore started;
        QSemaphore released;
    };

    std::shared_ptr<State> m_state = std::make_shared<State>();
    int m_count = 0;
};

}   // namespace pdftest

#endif // TESTPOOLBLOCKER_H
