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

#include "pdfcompiler.h"
#include "pdfcms.h"
#include "pdfimage.h"
#include "pdfexecutionpolicy.h"
#include "pdfthreadannotations.h"
#include "pdftextlayoutgenerator.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"

#include <QCache>
#include <QPointer>
#include <QScopeGuard>
#include <QtConcurrent/QtConcurrent>

#include "pdfdbgheap.h"

#include <execution>
#include <limits>

namespace pdf
{

PDFAsynchronousPageCompilerWorkerThread::PDFAsynchronousPageCompilerWorkerThread(PDFAsynchronousPageCompiler* parent) :
    QThread(parent),
    m_compiler(parent),
    m_mutex(&m_compiler->m_mutex),
    m_waitCondition(&m_compiler->m_waitCondition)
{

}

void PDFAsynchronousPageCompilerWorkerThread::run()
{
    QMutexLocker locker(m_mutex);
    QDeadlineTimer refinement;
    while (!isInterruptionRequested())
    {
        std::vector<PDFAsynchronousPageCompiler::CompileTask> tasks = m_compiler->pickTasksForCompilation();

        if (tasks.empty())
        {
            // Jakub Melka: new tasks and the interruption request are both signaled
            // with the mutex locked, so the check above and the wait form one atomic
            // step - no wake up can be lost (otherwise stop() could wait forever).
            // The timeout is just a safety net, the loop checks everything again.
            // The wait unlocks and relocks the mutex inside of Qt (the race detectors
            // are told by PDFThreadAnnotations::wait).
            PDFThreadAnnotations::wait(*m_waitCondition, locker.mutex(), QDeadlineTimer(500));
            continue;
        }

        // During fast scrolling allow another page to request a preview
        // before both slots enter a long full-resolution color transform.
        // Deadline is fixed for this batch. Wakeups do not extend the delay.
        if (std::all_of(tasks.begin(), tasks.end(), [](const auto& task) { return task.isCancellable && task.preview; }))
        {
            if (!refinement.hasExpired())
            {
                PDFThreadAnnotations::wait(*m_waitCondition, locker.mutex(), refinement);
                continue;
            }
        }
        else
        {
            // At 50 repeated arrow keys/s the next photo enters the
            // viewport after roughly 200 ms. Leave a margin for input
            // jitter so refinement cannot repeatedly stall both slots.
            constexpr int refinementDelayMs = 350;
            refinement = QDeadlineTimer(refinementDelayMs);
        }

        locker.unlock();

        // Publish each page as soon as it is ready. A slow image on a neighboring
        // page must not keep an already compiled page off the screen.
        auto publish = [this](PDFAsynchronousPageCompiler::CompileTask& task)
        {
            QMutexLocker lock(m_mutex);
            auto it = m_compiler->m_tasks.find(task.pageIndex);
            if (it == m_compiler->m_tasks.end() || it->second.cancelFlag != task.cancelFlag ||
                task.isCanceled() || m_compiler->isOperationCanceled())
            {
                return;
            }

            // Only the result belongs to the worker. A viewport request may
            // have been promoted to a persistent thumbnail request meanwhile.
            task.finished = true;
            it->second.finished = true;
            it->second.failure = task.failure;
            it->second.precompiledPage = std::move(task.precompiledPage);
            lock.unlock();
            Q_EMIT pageCompiled();
        };

        auto proxy = m_compiler->getProxy();
        auto compilePage = [this, proxy, &publish](PDFAsynchronousPageCompiler::CompileTask& task)
        {
            PDFPageCompilerOperationControl operationControl(m_compiler, task.cancelFlag);
            if (operationControl.isOperationCanceled())
            {
                return;
            }

            try
            {
                PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
                PDFRenderer renderer(proxy->getDocument(), proxy->getFontCache(), proxy->getIccProfileCache(), cms.data(), proxy->getOptionalContentActivity(), proxy->getFeatures(), proxy->getMeshQualitySettings());
                // A single pass suffices for pages without a large JPEG. For
                // scans, let libjpeg do a smaller IDCT before color conversion.
                PDFImagePreview preview(&operationControl, 384);
                renderer.setOperationControl(task.isCancellable && !task.preview ? static_cast<const PDFOperationControl*>(&preview) : &operationControl);
                renderer.compile(&task.precompiledPage, task.pageIndex);
                if (preview.wasReduced() && !operationControl.isOperationCanceled())
                {
                    // Charge at most 4 MiB to each of six temporary slots.
                    // A larger page is refined immediately without retaining it.
                    if (task.precompiledPage.isValid() && task.precompiledPage.getMemoryConsumptionEstimate() <= PDFAsynchronousPageCompiler::MAX_PREVIEW_BYTES)
                    {
                        auto page = std::make_shared<PDFPrecompiledPage>(std::move(task.precompiledPage));
                        QMutexLocker lock(m_mutex);
                        auto it = m_compiler->m_tasks.find(task.pageIndex);
                        if (it == m_compiler->m_tasks.end() || it->second.cancelFlag != task.cancelFlag || task.isCanceled())
                        {
                            return;
                        }
                        if (it->second.isCancellable && m_compiler->hasPreviewSlot())
                        {
                            it->second.preview = std::move(page);
                            it->second.previewChanged = true;
                            lock.unlock();
                            Q_EMIT pageCompiled();
                            return; // Re-evaluate visibility before the full pass.
                        }
                    }
                    task.precompiledPage = PDFPrecompiledPage();
                    renderer.setOperationControl(&operationControl);
                    renderer.compile(&task.precompiledPage, task.pageIndex);
                }
            }
            catch (...)
            {
                // Release partially decoded images before the GUI reports the
                // failure. No exception from a page may escape QThread::run.
                task.precompiledPage = PDFPrecompiledPage();
                task.failure = std::current_exception();
            }
            publish(task);
        };

        try
        {
            proxy->getFontCache()->setCacheShrinkEnabled(this, false);
            auto restore = qScopeGuard([this, proxy]() { proxy->getFontCache()->setCacheShrinkEnabled(this, true); });
            PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, tasks.begin(), tasks.end(), compilePage);
        }
        catch (...)
        {
            // The policy joins its workers before rethrowing a scheduling error.
            for (auto& task : tasks)
            {
                if (!task.finished)
                {
                    task.failure = std::current_exception();
                    publish(task);
                }
            }
        }
        locker.relock();
    }
}

PDFAsynchronousPageCompiler::PDFAsynchronousPageCompiler(PDFDrawWidgetProxy* proxy) :
    BaseClass(proxy),
    m_proxy(proxy),
    m_cache(new QCache<PDFInteger, PDFPrecompiledPage>())
{
    m_cache->setMaxCost(128 * 1024 * 1024);
}

PDFAsynchronousPageCompiler::~PDFAsynchronousPageCompiler()
{
    stop(true);

    delete m_cache;
    m_cache = nullptr;
}

bool PDFAsynchronousPageCompiler::isOperationCanceled() const
{
    return m_state == State::Stopping;
}

void PDFAsynchronousPageCompiler::start()
{
    switch (m_state)
    {
        case State::Inactive:
        {
            Q_ASSERT(!m_thread);
            // A reset can restart compilation without another layout signal.
            if (m_proxy->getWidget())
            {
                m_visiblePages = m_proxy->getWidget()->getDrawWidget()->getCurrentPages();
            }
            m_state = State::Active;
            m_thread = new PDFAsynchronousPageCompilerWorkerThread(this);
            connect(m_thread, &PDFAsynchronousPageCompilerWorkerThread::pageCompiled, this, &PDFAsynchronousPageCompiler::onPageCompiled, Qt::QueuedConnection);
            m_thread->start();
            break;
        }

        case State::Active:
            break; // We have nothing to do...

        case State::Stopping:
        {
            // We shouldn't call this function while stopping!
            Q_ASSERT(false);
            break;
        }
    }
}

void PDFAsynchronousPageCompiler::stop(bool clearCache)
{
    switch (m_state)
    {
        case State::Inactive:
        {
            Q_ASSERT(!m_thread);
            break; // We have nothing to do...
        }

        case State::Active:
        {
            // Stop the engine
            m_state = State::Stopping;

            Q_ASSERT(m_thread);
            {
                // The worker checks the interruption request with the mutex locked
                // just before it waits, so the request must be made under the mutex.
                QMutexLocker locker(&m_mutex);
                m_thread->requestInterruption();
                m_waitCondition.wakeAll();
            }
            m_thread->wait();
            delete m_thread;
            m_thread = nullptr;

            // It is safe to do not use mutex, because
            // we have ended the work thread.
            m_tasks.clear();
            m_visiblePages.clear();

            if (clearCache)
            {
                m_cache->clear();
            }

            m_state = State::Inactive;
            break;
        }

        case State::Stopping:
        {
            // We shouldn't call this function while stopping!
            Q_ASSERT(false);
            break;
        }
    }
}

void PDFAsynchronousPageCompiler::reset()
{
    stop(true);
    start();
}

std::shared_ptr<const PDFPrecompiledPage> PDFAsynchronousPageCompiler::getPreview(PDFInteger pageIndex)
{
    QMutexLocker lock(&m_mutex);
    auto it = m_tasks.find(pageIndex);
    return it != m_tasks.end() ? it->second.preview : nullptr;
}

void PDFAsynchronousPageCompiler::setCacheLimit(qsizetype limit)
{
    const bool increased = limit > m_cache->maxCost();
    m_cache->setMaxCost(limit);
    if (increased)
    {
        QMutexLocker locker(&m_mutex);
        resumeDeferredPages();
    }
}

const PDFPrecompiledPage* PDFAsynchronousPageCompiler::getCompiledPage(PDFInteger pageIndex, CompileMode mode)
{
    if (m_state != State::Active || !m_proxy->getDocument())
    {
        // Engine is not active, always return nullptr
        return nullptr;
    }

    PDFPrecompiledPage* page = m_cache->object(pageIndex);

    if (!page && mode != CompileMode::None)
    {
        const bool isCancellable = mode == CompileMode::Viewport;

        QMutexLocker locker(&m_mutex);
        auto it = m_tasks.find(pageIndex);
        if (it == m_tasks.cend())
        {
            m_tasks.insert(std::make_pair(pageIndex, CompileTask(pageIndex, isCancellable)));
            m_waitCondition.wakeOne();
        }
        else if (!isCancellable && it->second.isCancellable)
        {
            // Jakub Melka: page is already being compiled for the viewport, but now
            // it is requested also by a consumer, which is independent on the viewport.
            // Such task must not be canceled by scrolling anymore.
            it->second.isCancellable = false;
            it->second.deferredCost = 0;
            m_waitCondition.wakeOne();
        }
    }

    if (page)
    {
        page->markAccessed();
    }

    return page;
}

std::vector<PDFAsynchronousPageCompiler::CompileTask> PDFAsynchronousPageCompiler::pickTasksForCompilation()
{
    // Jakub Melka: mutex must be locked by the caller (worker thread).
    size_t available = MAXIMAL_TASK_BATCH_SIZE;
    for (const auto& item : m_tasks)
    {
        if (item.second.finished && --available == 0)
        {
            return {};
        }
    }

    // Sort the tasks by priority - pages, which are nearest to the active
    // (visible) pages, are compiled first. Without this, in a large document
    // the user can wait for the currently displayed page, while the engine
    // is busy with pages, which are far away.
    auto getPriority = [this](const CompileTask& task)
    {
        if (m_visiblePages.empty())
        {
            return PDFInteger(0);
        }

        auto it = std::lower_bound(m_visiblePages.cbegin(), m_visiblePages.cend(), task.pageIndex);
        PDFInteger distance = std::numeric_limits<PDFInteger>::max();

        if (it != m_visiblePages.cend())
        {
            distance = qAbs(*it - task.pageIndex);
        }
        if (it != m_visiblePages.cbegin())
        {
            distance = qMin(distance, qAbs(*std::prev(it) - task.pageIndex));
        }

        return distance;
    };

    auto comparator = [&getPriority](const CompileTask& left, const CompileTask& right)
    {
        const auto priority = [&getPriority](const CompileTask& task)
        {
            const PDFInteger distance = getPriority(task);
            // A blank visible or adjacent page takes precedence over
            // improving the resolution of a preview already on screen.
            const bool refine = task.preview && task.isCancellable;
            const int tier = distance > 2 ? 2 : (refine ? 1 : 0);
            return std::make_tuple(tier, distance, task.pageIndex);
        };
        return priority(left) < priority(right);
    };
    // Do not copy the whole queue of thumbnail requests on every batch.
    std::vector<CompileTask> tasks;
    tasks.reserve(available);
    for (const auto& item : m_tasks)
    {
        const CompileTask& candidate = item.second;
        if (candidate.finished || candidate.deferredCost || candidate.isCanceled())
        {
            continue;
        }
        const auto position = std::lower_bound(tasks.begin(), tasks.end(), candidate, comparator) - tasks.begin();
        if (tasks.size() == available)
        {
            if (position == tasks.end() - tasks.begin())
            {
                continue;
            }
            tasks.pop_back();
        }
        tasks.insert(tasks.begin() + position, candidate);
    }

    // execute() joins the batch. Do not let a single slow refinement
    // hold up the next round of previews.
    if (tasks.size() > 1 && !tasks.front().preview && tasks.back().preview && tasks.back().isCancellable)
    {
        tasks.pop_back();
    }
    return tasks;
}

void PDFAsynchronousPageCompiler::setActivePages(const std::vector<PDFInteger>& activePages)
{
    setActivePages(activePages, activePages);
}

void PDFAsynchronousPageCompiler::setActivePages(const std::vector<PDFInteger>& activePages, const std::vector<PDFInteger>& visiblePages)
{
    if (m_state != State::Active)
    {
        return;
    }

    Q_ASSERT(std::is_sorted(activePages.cbegin(), activePages.cend()));

    Q_ASSERT(std::is_sorted(visiblePages.cbegin(), visiblePages.cend()));
    Q_ASSERT(std::includes(activePages.cbegin(), activePages.cend(), visiblePages.cbegin(), visiblePages.cend()));

    QMutexLocker locker(&m_mutex);
    const bool visibleChanged = m_visiblePages != visiblePages;
    m_visiblePages = visiblePages;

    // Cancel and erase all tasks of pages, which are not active anymore. Already
    // running compilation is stopped via the cancellation flag, the result of such
    // compilation is thrown away by the worker thread.
    for (auto it = m_tasks.begin(); it != m_tasks.end();)
    {
        const CompileTask& task = it->second;

        // A deferred result is only for painting. Free its slot as soon as
        // it leaves the viewport, even if it remains within prefetch range.
        const auto& keep = task.deferredCost ? visiblePages : activePages;
        if (!task.isCancellable || std::binary_search(keep.cbegin(), keep.cend(), task.pageIndex))
        {
            ++it;
            continue;
        }

        task.cancel();
        it = m_tasks.erase(it);
    }
    if (visibleChanged)
    {
        resumeDeferredPages();
    }
}

void PDFAsynchronousPageCompiler::smartClearCache(const int milisecondsLimit, const std::vector<PDFInteger>& activePages)
{
    if (m_state != State::Active)
    {
        // Jakub Melka: Cache clearing can be done only in active state
        return;
    }

    QMutexLocker locker(&m_mutex);

    Q_ASSERT(std::is_sorted(activePages.cbegin(), activePages.cend()));

    QList<PDFInteger> pageIndices = m_cache->keys();
    for (const PDFInteger pageIndex : pageIndices)
    {
        if (std::binary_search(activePages.cbegin(), activePages.cend(), pageIndex))
        {
            // We do not remove active page
            continue;
        }

        const PDFPrecompiledPage* page = m_cache->object(pageIndex);
        if (page && page->hasExpired(milisecondsLimit))
        {
            m_cache->remove(pageIndex);
        }
    }
}

bool PDFAsynchronousPageCompiler::hasPreviewSlot() const
{
    return std::count_if(m_tasks.begin(), m_tasks.end(), [](const auto& entry) { return bool(entry.second.preview); }) < 6;
}

qint64 PDFAsynchronousPageCompiler::remainingCacheCost() const
{
    qint64 remaining = m_cache->maxCost();
    for (auto it = m_visiblePages.begin(); it != m_visiblePages.end(); ++it)
    {
        // A custom layout can place the same page more than once.
        if (it == m_visiblePages.begin() || *it != *std::prev(it))
        {
            if (const auto* page = m_cache->object(*it))
            {
                remaining -= page->getMemoryConsumptionEstimate();
            }
        }
    }
    return remaining;
}

void PDFAsynchronousPageCompiler::resumeDeferredPages()
{
    if (std::none_of(m_tasks.begin(), m_tasks.end(), [](const auto& entry) { return entry.second.deferredCost != 0; }))
    {
        return;
    }
    qint64 remaining = remainingCacheCost();
    for (auto& entry : m_tasks)
    {
        CompileTask& task = entry.second;
        if (task.deferredCost && task.deferredCost <= remaining)
        {
            remaining -= task.deferredCost;
            task.deferredCost = 0;
            m_waitCondition.wakeOne();
        }
    }
}

static PDFRenderError compilationError(const std::exception_ptr& failure)
{
    try
    {
        std::rethrow_exception(failure);
    }
    catch (const PDFRendererException& error)
    {
        return error.getError();
    }
    catch (const PDFException& error)
    {
        return PDFRenderError(RenderErrorType::Error, error.getMessage());
    }
    catch (const std::bad_alloc&)
    {
        return PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Not enough memory to compile the page."));
    }
    catch (...)
    {
        return PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Page compilation failed."));
    }
}

void PDFAsynchronousPageCompiler::onPageCompiled()
{
    std::vector<PDFInteger> compiledPages;
    std::map<PDFInteger, PDFRenderError> errors;

    {
        QMutexLocker locker(&m_mutex);

        // Search all tasks for finished tasks
        for (auto it = m_tasks.begin(); it != m_tasks.end();)
        {
            CompileTask& task = it->second;
            if (task.finished)
            {
                if (m_state == State::Active && task.failure)
                {
                    errors[it->first] = compilationError(task.failure);
                }
                else if (m_state == State::Active && task.isCancellable &&
                         task.precompiledPage.getMemoryConsumptionEstimate() > remainingCacheCost())
                {
                    // A speculative page can simply be discarded. A visible
                    // page must not evict a neighbor and trigger an endless
                    // repaint/compile cycle when the spread exceeds the cache.
                    if (std::binary_search(m_visiblePages.begin(), m_visiblePages.end(), task.pageIndex))
                    {
                        task.deferredCost = task.precompiledPage.getMemoryConsumptionEstimate();
                        if (!task.preview && task.deferredCost <= MAX_PREVIEW_BYTES && hasPreviewSlot())
                        {
                            task.preview = std::make_shared<PDFPrecompiledPage>(std::move(task.precompiledPage));
                            task.previewChanged = true;
                        }
                        task.precompiledPage = PDFPrecompiledPage();
                        task.finished = false;
                        if (task.previewChanged)
                        {
                            task.previewChanged = false;
                            compiledPages.push_back(it->first);
                        }
                        if (!task.preview)
                        {
                            const QString message = PDFTranslationContext::tr("Visible pages exceed the compiled page cache (%1 kB). Increase the cache size or zoom in.")
                                                        .arg(m_cache->maxCost() / 1024);
                            errors[it->first] = PDFRenderError(RenderErrorType::Error, message);
                        }
                        ++it;
                        continue;
                    }
                }
                else if (m_state == State::Active)
                {
                    // If we are in active state, try to store precompiled page
                    PDFPrecompiledPage* page = new PDFPrecompiledPage(std::move(task.precompiledPage));
                    page->markAccessed();
                    qint64 memoryConsumptionEstimate = page->getMemoryConsumptionEstimate();
                    if (m_cache->insert(it->first, page, memoryConsumptionEstimate))
                    {
                        compiledPages.push_back(it->first);
                    }
                    else
                    {
                        // We can't insert page to the cache, because cache size is too small. We will
                        // emit error string to inform the user, that cache is too small.
                        QString message = PDFTranslationContext::tr("Precompiled page size is too high (%1 kB). Cache size is %2 kB. Increase the cache size!")
                                              .arg(qint64(memoryConsumptionEstimate / 1024))
                                              .arg(qint64(m_cache->maxCost() / 1024));
                        errors[it->first] = PDFRenderError(RenderErrorType::Error, message);
                    }
                }

                it = m_tasks.erase(it);
            }
            else
            {
                if (task.previewChanged && m_state == State::Active)
                {
                    task.previewChanged = false;
                    compiledPages.push_back(it->first);
                }
                ++it;
            }
        }

        // The worker may have filled all result slots while this thread painted.
        m_waitCondition.wakeOne();
    }

    // A direct error listener may close the view or replace the document.
    const QPointer<PDFAsynchronousPageCompilerWorkerThread> worker(m_thread);
    for (const auto& error : errors)
    {
        Q_EMIT renderingError(error.first, { error.second });
        if (!worker)
        {
            return;
        }
    }

    if (!compiledPages.empty())
    {
        Q_ASSERT(std::is_sorted(compiledPages.cbegin(), compiledPages.cend()));
        Q_EMIT pageImageChanged(false, compiledPages);
    }
}

PDFAsynchronousTextLayoutCompiler::PDFAsynchronousTextLayoutCompiler(PDFDrawWidgetProxy* proxy) :
    BaseClass(proxy),
    m_proxy(proxy),
    m_isRunning(false),
    m_cache(std::bind(&PDFAsynchronousTextLayoutCompiler::createTextLayout, this, std::placeholders::_1))
{
    // A member by value in the subtree of the compiler (PDFDeferredDeletion::retire disconnects it)
    m_textLayoutCompileFutureWatcher.setParent(this);
    connect(&m_textLayoutCompileFutureWatcher, &QFutureWatcher<PDFTextLayoutStorage>::finished, this, &PDFAsynchronousTextLayoutCompiler::onTextLayoutCreated);
}

void PDFAsynchronousTextLayoutCompiler::start()
{
    switch (m_state)
    {
        case State::Inactive:
        {
            m_state = State::Active;
            break;
        }

        case State::Active:
            break; // We have nothing to do...

        case State::Stopping:
        {
            // We shouldn't call this function while stopping!
            Q_ASSERT(false);
            break;
        }
    }
}

void PDFAsynchronousTextLayoutCompiler::stop(bool clearCache)
{
    switch (m_state)
    {
        case State::Inactive:
            break; // We have nothing to do...

        case State::Active:
        {
            // Stop the engine
            m_state = State::Stopping;
            if (m_isRunning)
            {
                // Quiesce the worker before releasing the old document.
                // Disconnect its pending "finished" event as well.
                m_isRunning = false;
                m_textLayoutCompileFutureWatcher.setFuture({});
                try
                {
                    m_textLayoutCompileFuture.waitForFinished();
                }
                catch (...)
                {
                    // A failed layout belongs to the document being stopped.
                }
                m_proxy->getFontCache()->setCacheShrinkEnabled(this, true);
                m_textLayoutCompileFuture = {};
            }

            if (clearCache)
            {
                m_textLayouts = std::nullopt;
                m_cache.clear();
            }

            m_state = State::Inactive;
            break;
        }

        case State::Stopping:
        {
            // We shouldn't call this function while stopping!
            Q_ASSERT(false);
            break;
        }
    }
}

void PDFAsynchronousTextLayoutCompiler::reset()
{
    stop(true);
    start();
}

PDFTextLayout PDFAsynchronousTextLayoutCompiler::createTextLayout(PDFInteger pageIndex)
{
    PDFTextLayout result;

    if (isTextLayoutReady())
    {
        result = getTextLayout(pageIndex);
    }
    else
    {
        if (m_state != State::Active || !m_proxy->getDocument())
        {
            // Engine is not active, do not calculate layout
            return result;
        }

        const PDFCatalog* catalog = m_proxy->getDocument()->getCatalog();
        if (pageIndex < 0 || pageIndex >= PDFInteger(catalog->getPageCount()))
        {
            return result;
        }

        if (!catalog->getPage(pageIndex))
        {
            // Invalid page index
            return result;
        }

        const PDFPage* page = catalog->getPage(pageIndex);
        Q_ASSERT(page);

        bool guard = false;
        m_proxy->getFontCache()->setCacheShrinkEnabled(&guard, false);
        const auto restore = qScopeGuard([this, &guard]() { m_proxy->getFontCache()->setCacheShrinkEnabled(&guard, true); });

        PDFCMSPointer cms = m_proxy->getCMSManager()->getCurrentCMS();
        PDFTextLayoutGenerator generator(m_proxy->getFeatures(), page, m_proxy->getDocument(), m_proxy->getFontCache(), m_proxy->getIccProfileCache(), cms.data(), m_proxy->getOptionalContentActivity(), QTransform(), m_proxy->getMeshQualitySettings());
        generator.processContents();
        result = generator.createTextLayout();
    }

    return result;
}

PDFTextLayout PDFAsynchronousTextLayoutCompiler::getTextLayout(PDFInteger pageIndex)
{
    if (m_state != State::Active || !m_proxy->getDocument())
    {
        // Engine is not active, always return empty layout
        return PDFTextLayout();
    }

    if (m_textLayouts)
    {
        return m_textLayouts->getTextLayout(pageIndex);
    }

    return PDFTextLayout();
}

PDFTextLayoutGetter PDFAsynchronousTextLayoutCompiler::getTextLayoutLazy(PDFInteger pageIndex)
{
    return PDFTextLayoutGetter(&m_cache, pageIndex);
}

PDFTextSelection PDFAsynchronousTextLayoutCompiler::getTextSelectionAll(QColor color) const
{
    PDFTextSelection result;

    if (m_textLayouts)
    {
        const PDFTextLayoutStorage& textLayouts = *m_textLayouts;

        QMutex mutex;
        PDFIntegerRange<size_t> pageRange(0, textLayouts.getCount());
        auto selectPageText = [&mutex, &textLayouts, &result, color](PDFInteger pageIndex)
        {
            PDFTextLayout textLayout = textLayouts.getTextLayout(pageIndex);
            PDFTextSelectionItems items;

            const PDFTextBlocks& blocks = textLayout.getTextBlocks();
            for (size_t blockId = 0, blockCount = blocks.size(); blockId < blockCount; ++blockId)
            {
                const PDFTextBlock& block = blocks[blockId];
                const PDFTextLines& lines = block.getLines();

                if (!lines.empty())
                {
                    const PDFTextLine& lastLine = lines.back();
                    Q_ASSERT(!lastLine.getCharacters().empty());

                    PDFCharacterPointer ptrStart;
                    ptrStart.pageIndex = pageIndex;
                    ptrStart.blockIndex = blockId;
                    ptrStart.lineIndex = 0;
                    ptrStart.characterIndex = 0;

                    PDFCharacterPointer ptrEnd;
                    ptrEnd.pageIndex = pageIndex;
                    ptrEnd.blockIndex = blockId;
                    ptrEnd.lineIndex = lines.size() - 1;
                    ptrEnd.characterIndex = lastLine.getCharacters().size() - 1;

                    items.emplace_back(ptrStart, ptrEnd);
                }
            }

            QMutexLocker lock(&mutex);
            result.addItems(qMove(items), color);
        };
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, pageRange.begin(), pageRange.end(), selectPageText);
    }

    result.build();
    return result;
}

void PDFAsynchronousTextLayoutCompiler::makeTextLayout()
{
    if (m_state != State::Active || !m_proxy->getDocument())
    {
        // Engine is not active, do not calculate layout
        return;
    }

    if (m_textLayouts.has_value())
    {
        // Value is computed already
        return;
    }

    if (m_isRunning)
    {
        // Text layout is already being processed
        return;
    }

    // Jakub Melka: Mark, that we are running (test for future is not enough,
    // because future can finish before this function exits, for example)
    m_isRunning = true;

    m_proxy->getFontCache()->setCacheShrinkEnabled(this, false);
    const PDFCatalog* catalog = m_proxy->getDocument()->getCatalog();

    PDFCMSPointer cms = m_proxy->getCMSManager()->getCurrentCMS();

    auto createTextLayout = [this, cms, catalog]() -> PDFTextLayoutStorage
    {
        PDFTextLayoutStorage result(catalog->getPageCount());
        auto generateTextLayout = [this, &result, cms, catalog](PDFInteger pageIndex)
        {
            if (!catalog->getPage(pageIndex))
            {
                // Invalid page index
                result.setTextLayout(pageIndex, PDFTextLayout());
                return;
            }

            const PDFPage* page = catalog->getPage(pageIndex);
            Q_ASSERT(page);

            PDFTextLayoutGenerator generator(m_proxy->getFeatures(), page, m_proxy->getDocument(), m_proxy->getFontCache(), m_proxy->getIccProfileCache(), cms.data(), m_proxy->getOptionalContentActivity(), QTransform(), m_proxy->getMeshQualitySettings());
            generator.processContents();
            result.setTextLayout(pageIndex, generator.createTextLayout());
        };

        auto pageRange = PDFIntegerRange<PDFInteger>(0, catalog->getPageCount());
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, pageRange.begin(), pageRange.end(), generateTextLayout);
        return result;
    };

    Q_ASSERT(!m_textLayoutCompileFuture.isRunning());
    m_textLayoutCompileFuture = QtConcurrent::run(createTextLayout);
    m_textLayoutCompileFutureWatcher.setFuture(m_textLayoutCompileFuture);
}

void PDFAsynchronousTextLayoutCompiler::onTextLayoutCreated()
{
    if (!m_isRunning || m_state != State::Active || !m_textLayoutCompileFuture.isFinished())
    {
        return;
    }

    m_isRunning = false;
    m_proxy->getFontCache()->setCacheShrinkEnabled(this, true);
    try
    {
        m_textLayouts = m_textLayoutCompileFuture.result();
    }
    catch (...)
    {
        // Keep the per-page cache usable. Exceptions from a background
        // layout must not unwind through the GUI event loop.
        qWarning("Could not complete background text layout.");
        return;
    }
    m_cache.clear();
    Q_EMIT textLayoutChanged();
}

}   // namespace pdf

#include "moc_pdfcompiler.cpp"
