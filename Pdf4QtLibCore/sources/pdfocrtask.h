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

#ifndef PDFOCRTASK_H
#define PDFOCRTASK_H

#include "pdfglobal.h"
#include "pdfoperationcontrol.h"

#include <QObject>
#include <QString>

#include <any>
#include <atomic>
#include <functional>
#include <memory>

namespace pdf
{

class PDFOCRTaskState;

/// What a work of PDFOCRTaskRunner sees of its runner: whether it was canceled, and the two
/// numbers of its progress. Any thread; atomics only, never a lock, never foreign code.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRTaskControl : public PDFOperationControl
{
public:
    PDFOCRTaskControl() = default;

    virtual bool isOperationCanceled() const override { return m_isCanceled.load(std::memory_order_acquire); }

    /// The steps of the work: the total (0 = not known) and the steps done
    void setTotal(qint64 total) { m_total.store(total, std::memory_order_relaxed); }
    void setDone(qint64 done) { m_done.store(done, std::memory_order_relaxed); }
    void addDone(qint64 count = 1) { m_done.fetch_add(count, std::memory_order_relaxed); }
    qint64 getTotal() const { return m_total.load(std::memory_order_relaxed); }
    qint64 getDone() const { return m_done.load(std::memory_order_relaxed); }

private:
    friend class PDFOCRTaskRunner;

    std::atomic<bool> m_isCanceled = { false };
    std::atomic<qint64> m_total = { 0 };
    std::atomic<qint64> m_done = { 0 };
};

/// THE ONE WAY FOR WORK OUTSIDE OF THE THREAD OF ITS OWNER of the tool Recognize Text: every part
/// of the core and of the page (the page pass, the planning and the preparation of a run, the apply
/// outside of the shell, exports, the project, the canvas images, the compression estimate, the scan
/// of the models) starts its work through a runner of its own. One runner = one kind of work of one
/// owner, at most one work at a time.
///
/// What it does:
///   - start(work) runs the work in a thread of the global pool (PDFExecutionPolicy::startTask: a
///     single asynchronous job; the work itself may fan out over pages by PDFExecutionPolicy::execute)
///     and returns its generation (1, 2, ...). A work, which still runs, is canceled first and its
///     result is dropped - the newest request wins;
///   - the work gets its control (cancellation, progress) and returns its result as a value
///     (std::any: plain data, copied or moved between the threads, never a pointer into the owner);
///   - when the work returns, finished(generation) is emitted in the thread of the runner, once, as
///     the last thing the runner does; getResult / getResultOf then hold the result until the next
///     start. A canceled or superseded work emits NOTHING and its result is destroyed;
///   - the progress is read by the owner as values (getDone / getTotal) - by a timer of its thread,
///     never by a signal of the worker;
///   - a PDFException of the work ends it with an empty result and getErrorText (nothing else is
///     caught: no out-of-memory handling); the work never touches the runner or its owner.
///
/// What it never does: it never waits (no wait in start, cancel or the destructor: a work, which
/// was canceled, ends by itself and holds only its own data), it never runs a nested event loop,
/// it never calls the owner from the worker. A work, which needs something to last as long as it
/// runs - a recognition lease (PDFOCRRuntime::createRecognitionLease), the environment of a
/// revision - CAPTURES it: the captured data die in the worker when the work returns, also after a
/// cancel and after the runner is gone. A work never captures a pointer into an object of the GUI
/// thread (the model manager, the state, the owner): such an object may be deleted or changed
/// while a canceled work still runs (a resolution of the models takes copies:
/// PDFOCRModelManager::createResolveTask).
///
/// Thread: every function in the thread of the runner (the thread of its owner). The destructor
/// cancels the running work; a late result of it reaches nobody. PDFExecutionPolicy::finalize
/// joins the global pool at the end of the application, so a work must end soon after its control
/// says canceled (the contract of every work: ask the control at least once per page or per
/// megabyte of data).
///
/// For the race detectors the result is handed over by PDFThreadAnnotations (the worker publishes
/// it before the queued call, the runner takes it in the call).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRTaskRunner : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRTaskRunner(QObject* parent);
    virtual ~PDFOCRTaskRunner() override;

    /// The work: called once in a thread of the pool
    using Work = std::function<std::any(PDFOCRTaskControl* control)>;

    /// Starts the work (see the class). \returns its generation (> 0); 0, when \p work is empty
    int start(Work work);

    /// Cancels the running work: its result is dropped, finished is not emitted for it. Nothing
    /// without a running work. Returns at once.
    void cancel();

    /// A work runs and its result was not delivered yet
    bool isRunning() const { return m_state != nullptr; }

    /// The generation of the work started last (0 = none yet)
    int getGeneration() const { return m_generation; }

    /// The progress of the running work (0 / 0 without one)
    qint64 getDone() const;
    qint64 getTotal() const;

    /// The result of the work finished last; empty before the first one, after a failed one and
    /// after the next start
    const std::any& getResult() const { return m_result; }

    /// The result as a value of the type, nullptr when it is empty or of another type
    template<typename T>
    const T* getResultOf() const { return std::any_cast<T>(&m_result); }

    /// The reason of a work, which ended by an exception (empty otherwise)
    QString getErrorText() const { return m_errorText; }

Q_SIGNALS:
    /// The work of the generation has returned and was not canceled; emitted last
    void finished(int generation);

private:
    /// The queued call of the worker
    void onWorkReturned(const std::shared_ptr<PDFOCRTaskState>& state);

    /// The work of the state will never be delivered (canceled, superseded, the runner goes)
    static void detach(const std::shared_ptr<PDFOCRTaskState>& state);

    std::shared_ptr<PDFOCRTaskState> m_state;   ///< The running work, nullptr = none
    int m_generation = 0;
    std::any m_result;
    QString m_errorText;
};

}   // namespace pdf

#endif // PDFOCRTASK_H
