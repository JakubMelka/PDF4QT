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

#include "pdfocrtask.h"
#include "pdfexception.h"
#include "pdfexecutionpolicy.h"
#include "pdfthreadannotations.h"

#include <QMutex>
#include <QThreadPool>

#include <exception>
#include <utility>

namespace pdf
{

/// What the runner and one work share. The runner is reached only under the mutex: the runner
/// clears the pointer (cancel, a newer work, its destructor) under the same mutex, so the worker
/// never posts to a runner, which is being destroyed.
class PDFOCRTaskState
{
public:
    PDFOCRTaskControl control;
    int generation = 0;

    QMutex mutex;
    PDFOCRTaskRunner* runner = nullptr;     ///< Guarded by the mutex; nullptr = nobody waits for the result

    // Written by the worker before it posts the call, read by the runner in the call
    std::any result;
    QString errorText;
};

PDFOCRTaskRunner::PDFOCRTaskRunner(QObject* parent) :
    QObject(parent)
{

}

PDFOCRTaskRunner::~PDFOCRTaskRunner()
{
    cancel();
}

void PDFOCRTaskRunner::detach(const std::shared_ptr<PDFOCRTaskState>& state)
{
    if (!state)
    {
        return;
    }

    state->control.m_isCanceled.store(true, std::memory_order_release);

    // The worker posts its call under this mutex: after the unlock it finds no runner
    QMutexLocker lock(&state->mutex);
    state->runner = nullptr;
}

int PDFOCRTaskRunner::start(Work work)
{
    if (!work)
    {
        return 0;
    }

    // The newest request wins
    cancel();

    std::shared_ptr<PDFOCRTaskState> state = std::make_shared<PDFOCRTaskState>();
    state->generation = ++m_generation;
    state->runner = this;
    m_state = state;
    m_result.reset();
    m_errorText.clear();

    PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), [state, work = std::move(work)]() mutable
    {
        std::any result;
        QString errorText;
        try
        {
            result = work(&state->control);
        }
        catch (const PDFException& exception)
        {
            // Only the error of a document. Nothing else is caught: a std::bad_alloc ends the
            // application (no out-of-memory handling), as everywhere.
            errorText = exception.getMessage();
        }

        // The captured data of the work die in this thread, before the result is handed over
        work = nullptr;

        QMutexLocker lock(&state->mutex);
        if (!state->runner)
        {
            // Canceled or superseded: the result reaches nobody
            return;
        }

        state->result = std::move(result);
        state->errorText = std::move(errorText);

        // The result is handed over to the thread of the runner by the queued call
        PDFThreadAnnotations::happensBefore(state.get());
        PDFThreadAnnotations::TransportScope transportScope;
        PDFOCRTaskRunner* runner = state->runner;
        QMetaObject::invokeMethod(runner, [runner, state]() { runner->onWorkReturned(state); }, Qt::QueuedConnection);
    });

    return state->generation;
}

void PDFOCRTaskRunner::cancel()
{
    std::shared_ptr<PDFOCRTaskState> state = std::move(m_state);
    m_state.reset();
    detach(state);
}

qint64 PDFOCRTaskRunner::getDone() const
{
    return m_state ? m_state->control.getDone() : 0;
}

qint64 PDFOCRTaskRunner::getTotal() const
{
    return m_state ? m_state->control.getTotal() : 0;
}

void PDFOCRTaskRunner::onWorkReturned(const std::shared_ptr<PDFOCRTaskState>& state)
{
    if (state != m_state)
    {
        // A call posted just before the work was canceled or superseded
        return;
    }

    PDFThreadAnnotations::happensAfter(state.get());

    m_state.reset();
    m_result = std::move(state->result);
    m_errorText = std::move(state->errorText);

    Q_EMIT finished(state->generation);
}

}   // namespace pdf

#include "moc_pdfocrtask.cpp"
