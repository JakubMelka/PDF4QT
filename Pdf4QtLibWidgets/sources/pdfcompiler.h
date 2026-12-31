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

#ifndef PDFCOMPILER_H
#define PDFCOMPILER_H

#include "pdfglobal.h"
#include "pdfwidgetsglobal.h"
#include "pdfrenderer.h"
#include "pdfpainter.h"
#include "pdftextlayout.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QWaitCondition>

#include <atomic>
#include <exception>
#include <memory>

template <class Key, class T>
class QCache;

namespace pdf
{
class PDFDrawWidgetProxy;
class PDFAsynchronousPageCompiler;

/// Cancellation flag of a single page compilation task. It is shared between
/// the compiler and the worker threads, so it must be accessed atomically.
using PDFPageCompilerCancelFlag = std::shared_ptr<std::atomic_bool>;

class PDFAsynchronousPageCompilerWorkerThread : public QThread
{
    Q_OBJECT

public:
    explicit PDFAsynchronousPageCompilerWorkerThread(PDFAsynchronousPageCompiler* parent);

signals:
    void pageCompiled();

protected:
    virtual void run() override;

private:
    PDFAsynchronousPageCompiler* m_compiler;
    QMutex* m_mutex;
    QWaitCondition* m_waitCondition;
};

/// Asynchronous page compiler compiles pages asynchronously, and stores them in the
/// cache. Cache size can be set. This object is designed to cooperate with
/// draw widget proxy.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAsynchronousPageCompiler : public QObject, public PDFOperationControl
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAsynchronousPageCompiler(PDFDrawWidgetProxy* proxy);
    virtual ~PDFAsynchronousPageCompiler();

    /// Starts the engine. Call this function only if the engine
    /// is stopped.
    void start();

    /// Stops the engine and all underlying asynchronous tasks. Also
    /// clears the cache if needed. Call this function only if engine is active.
    /// Cache is cleared only, if \p clearCache parameter is being set to true.
    /// Set it to false, if "soft" document update occurs (this means change
    /// to the document, which doesn't modify page content in precompiled
    /// pages (graphic content / number of pages change).
    /// \param clearCache Clear cache
    void stop(bool clearCache);

    /// Resets the engine - calls stop and then calls start.
    void reset();

    /// Sets cache limit in bytes
    /// \param limit Cache limit [bytes]
    void setCacheLimit(qsizetype limit);

    enum class State
    {
        Inactive,
        Active,
        Stopping
    };

    /// Returns current state of compiler
    State getState() const { return m_state; }

    /// Return proxy
    PDFDrawWidgetProxy* getProxy() const { return m_proxy; }

    enum class CompileMode
    {
        /// Do not compile the page, just look into the cache
        None,

        /// Compile the page. Compilation is canceled, when the page is not
        /// displayed in the draw widget anymore (see \p setActivePages).
        Viewport,

        /// Compile the page. Compilation is never canceled by the changes
        /// of the displayed area. Use this for consumers, which are independent
        /// on the main draw widget viewport (for example page thumbnails).
        Persistent
    };

    /// Tries to retrieve precompiled page from the cache. If page is not found,
    /// then nullptr is returned (no exception is thrown). If \p mode is not
    /// \p CompileMode::None, and page is not found, and compiler is active, then new
    /// asynchronous compile task is performed.
    /// \param pageIndex Index of page
    /// \param mode Compilation mode
    const PDFPrecompiledPage* getCompiledPage(PDFInteger pageIndex, CompileMode mode);

    /// A temporary page for painting only. It is never an entry in the
    /// full-resolution cache and must not be used by editing or export.
    std::shared_ptr<const PDFPrecompiledPage> getPreview(PDFInteger pageIndex);

    /// Performs smart cache clear. Too old pages are removed from the cache,
    /// but only if these pages are not in active pages. Use this function to
    /// clear cache to avoid huge memory consumption.
    /// \param milisecondsLimit Pages with access time above this limit will be erased
    /// \param activePages Sorted vector of active pages, which should remain in cache
    void smartClearCache(const int milisecondsLimit, const std::vector<PDFInteger>& activePages);

    /// Sets pages, which are currently interesting for the user (visible pages
    /// and prefetched pages). Compilation tasks of all other pages are canceled,
    /// because their result would be thrown away anyway. Without this, a long
    /// distance jump / fast scrolling in a large document enqueues compilation
    /// of every page which was briefly touched by the viewport, and all of them
    /// are compiled on all cores, even if they are not displayed anymore.
    /// \param activePages Sorted vector of active pages
    void setActivePages(const std::vector<PDFInteger>& activePages);

    /// Retain nearby tasks but prioritize the pages actually on screen.
    /// Both sets are sorted, and visiblePages is a subset of activePages.
    void setActivePages(const std::vector<PDFInteger>& activePages, const std::vector<PDFInteger>& visiblePages);

    /// Is operation being canceled? This is the "global" cancellation, i.e.
    /// the whole engine is being stopped. Cancellation of a single page
    /// is handled by \p PDFPageCompilerOperationControl.
    virtual bool isOperationCanceled() const override;

signals:
    void pageImageChanged(bool all, const std::vector<pdf::PDFInteger>& pages);
    void renderingError(pdf::PDFInteger pageIndex, const QList<pdf::PDFRenderError>& errors);

private:
    friend class PDFAsynchronousPageCompilerWorkerThread;
    friend class PDFPageCompilerOperationControl;

    void onPageCompiled();

    struct CompileTask
    {
        CompileTask() = default;
        CompileTask(PDFInteger pageIndex, bool isCancellable) :
            pageIndex(pageIndex),
            isCancellable(isCancellable),
            cancelFlag(std::make_shared<std::atomic_bool>(false))
        {

        }

        /// Returns true, if this particular task has been canceled
        bool isCanceled() const { return cancelFlag && cancelFlag->load(std::memory_order_relaxed); }

        /// Cancels this task
        void cancel() const { if (cancelFlag) { cancelFlag->store(true, std::memory_order_relaxed); } }

        PDFInteger pageIndex = 0;
        bool finished = false;
        std::exception_ptr failure;
        std::shared_ptr<const PDFPrecompiledPage> preview;
        bool previewChanged = false;

        /// Nonzero while a completed visible page cannot fit next to its
        /// neighbors. Repainting must not schedule it again at the same cost.
        qint64 deferredCost = 0;

        /// Can this task be canceled, when the page leaves the viewport? Tasks
        /// created for consumers independent on the viewport (thumbnails) can't.
        bool isCancellable = true;

        PDFPageCompilerCancelFlag cancelFlag;
        PDFPrecompiledPage precompiledPage;
    };

    /// Picks a batch of tasks, which should be compiled now. Tasks are ordered
    /// by their priority (pages nearest to the viewport are compiled first) and
    /// the batch size is limited, so cancellation of no longer needed pages can
    /// take effect between the batches. Mutex must be locked when calling this
    /// function, tasks in the batch are returned as copies.
    std::vector<CompileTask> pickTasksForCompilation();

    /// Keep the visible entries at the front of the LRU and return the
    /// capacity available without evicting any of them. GUI thread only.
    qint64 remainingCacheCost() const;
    void resumeDeferredPages();

    /// Both reduced JPEG previews and paint-only fallbacks share these slots.
    static constexpr qint64 MAX_PREVIEW_BYTES = 4 * 1024 * 1024;
    bool hasPreviewSlot() const;

    /// Bound both concurrent decodes and completed pages waiting outside the
    /// cache for the GUI thread. A single photo can occupy many megabytes.
    static constexpr size_t MAXIMAL_TASK_BATCH_SIZE = 2;

    /// Changed only by the thread of the compiler; read also by the compiling threads
    /// (isOperationCanceled - stop() announces the stopping while they compile)
    std::atomic<State> m_state = State::Inactive;
    QMutex m_mutex;
    QWaitCondition m_waitCondition;
    PDFAsynchronousPageCompilerWorkerThread* m_thread = nullptr;

    PDFDrawWidgetProxy* m_proxy;
    QCache<PDFInteger, PDFPrecompiledPage>* m_cache;

    /// This task is protected by mutex. Every access to this
    /// variable must be done with locked mutex.
    std::map<PDFInteger, CompileTask> m_tasks;

    /// Visible pages, excluding speculative requests. Protected by mutex.
    std::vector<PDFInteger> m_visiblePages;
};

/// Operation control of a single page compilation. Compilation of a page is
/// canceled either when the whole engine is being stopped, or when this
/// particular page is not needed anymore.
class PDFPageCompilerOperationControl : public PDFOperationControl
{
public:
    explicit inline PDFPageCompilerOperationControl(const PDFAsynchronousPageCompiler* compiler, PDFPageCompilerCancelFlag cancelFlag) :
        m_compiler(compiler),
        m_cancelFlag(std::move(cancelFlag))
    {

    }

    virtual bool isOperationCanceled() const override
    {
        return (m_cancelFlag && m_cancelFlag->load(std::memory_order_relaxed)) ||
               (m_compiler && m_compiler->isOperationCanceled());
    }

private:
    const PDFAsynchronousPageCompiler* m_compiler;
    PDFPageCompilerCancelFlag m_cancelFlag;
};

class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAsynchronousTextLayoutCompiler : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAsynchronousTextLayoutCompiler(PDFDrawWidgetProxy* proxy);

    /// Starts the engine. Call this function only if the engine
    /// is stopped.
    void start();

    /// Stops the engine and all underlying asynchronous tasks. Also
    /// clears the cache if parameter \p clearCache. Call this function
    /// only if engine is active. Clear cache should be set to false,
    /// only if "soft" document update appears (no text on page is being
    /// changed).
    /// \param clearCache Clear cache
    void stop(bool clearCache);

    /// Resets the engine - calls stop and then calls start.
    void reset();

    enum class State
    {
        Inactive,
        Active,
        Stopping
    };

    /// Creates text layout of the page synchronously. If page index is invalid,
    /// then empty text layout is returned. Compiler must be active to get
    /// valid text layout.
    /// \param pageIndex Page index
    PDFTextLayout createTextLayout(PDFInteger pageIndex);

    /// Returns text layout of the page. If page index is invalid,
    /// then empty text layout is returned.
    /// \param pageIndex Page index
    PDFTextLayout getTextLayout(PDFInteger pageIndex);

    /// Returns getter for text layout of the page. If page index is invalid,
    /// then empty text layout getter is returned.
    /// \param pageIndex Page index
    PDFTextLayoutGetter getTextLayoutLazy(PDFInteger pageIndex);

    /// Select all texts on all pages using \p color color.
    /// \param color Color to be used for text selection
    PDFTextSelection getTextSelectionAll(QColor color) const;

    /// Create text layout for the document. Function is asynchronous,
    /// it returns immediately. After text layout is created, signal
    /// \p textLayoutChanged is emitted.
    void makeTextLayout();

    /// Returns true, if text layout is ready
    bool isTextLayoutReady() const { return m_textLayouts.has_value(); }

signals:
    void textLayoutChanged();

private:
    void onTextLayoutCreated();

    PDFDrawWidgetProxy* m_proxy;
    State m_state = State::Inactive;
    bool m_isRunning;
    std::optional<PDFTextLayoutStorage> m_textLayouts;
    QFuture<PDFTextLayoutStorage> m_textLayoutCompileFuture;
    QFutureWatcher<PDFTextLayoutStorage> m_textLayoutCompileFutureWatcher;
    PDFTextLayoutCache m_cache;
};

}   // namespace pdf

#endif // PDFCOMPILER_H
