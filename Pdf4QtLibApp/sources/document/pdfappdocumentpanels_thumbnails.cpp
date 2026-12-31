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

#include "pdfappdocumentpanels_thumbnails.h"
#include "pdfapplocale.h"
#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentpanelcommands.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfapppagerendercontext.h"
#include "pdfapproute.h"
#include "pdfapptoolinputloader.h"
#include "pdfsettingdefinitions.h"
#include "pdfsettingsrepository.h"

#include "pdfcatalog.h"
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdrawspacecontroller.h"
#include "pdfexception.h"
#include "pdfexecutionpolicy.h"
#include "pdfimage.h"
#include "pdfoptionalcontent.h"
#include "pdfthreadannotations.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QBuffer>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QImageReader>
#include <QItemSelectionModel>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QMutex>
#include <QPainter>
#include <QPixmapCache>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSlider>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWaitCondition>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <limits>
#include <memory>

namespace pdf
{

/// Helpers of the thumbnails
class PDFAppThumbnailsHelper
{
public:
    PDFAppThumbnailsHelper() = delete;

    /// Generation of the pictures, unique in the process (GUI thread only)
    static quint64 nextGeneration()
    {
        static quint64 generation = 0;
        return ++generation;
    }

    /// Gaps of the grid (sidebar-content 193:929: 8 between the columns, 6 between the rows)
    static constexpr int GRID_GAP_X = 8;
    static constexpr int GRID_GAP_Y = 6;

    /// Paddings of the grid (193:929: 4 above, 16 below, at least 14 at the sides)
    static constexpr int GRID_PADDING_TOP = 4;
    static constexpr int GRID_PADDING_BOTTOM = 16;
    static constexpr int GRID_PADDING_SIDE = 14;

    /// Spare pixels of the viewport beyond the columns
    static constexpr int GRID_SLACK = 2;

    /// Least width beside the columns of the grid, also in a panel with its own padding: the scroll bar lies over it. With
    /// half of the gap of the columns at each side of a tile the tiles end 10 px before the edge of the view, the bar
    /// (12 px) draws nothing in its outer 3 px.
    static constexpr int GRID_SCROLL_BAR_SPACE = 11;

    /// Height of the slot of the page of the width (108 : 148 of the design)
    static int getSlotHeight(int width)
    {
        return int(std::lround(double(width) * 148.0 / 108.0));
    }
};

PDFAppThumbnailsModel::PDFAppThumbnailsModel(QObject* parent) :
    BaseClass(parent),
    m_generation(PDFAppThumbnailsHelper::nextGeneration())
{

}

PDFAppThumbnailsModel::~PDFAppThumbnailsModel() = default;

void PDFAppThumbnailsModel::setDocument(PDFDocumentPointer document, const QString& documentId)
{
    const int pageCount = document ? int(qMin<size_t>(document->getCatalog()->getPageCount(), size_t(std::numeric_limits<int>::max()))) : 0;
    const bool isReset = pageCount != m_pageCount || documentId != m_documentId;
    if (!isReset && document && document == m_document)
    {
        // The same version of the document (a tool sets it with every change of its selection): the pictures are valid,
        // their keys stay. The views only repaint and ask again for the pictures that are still missing.
        if (m_pageCount > 0)
        {
            Q_EMIT dataChanged(index(0), index(m_pageCount - 1), { PDFComponentRoles::PixmapRole });
        }
        return;
    }

    if (isReset)
    {
        beginResetModel();
    }

    m_document = std::move(document);
    m_documentId = documentId;
    m_pageCount = pageCount;
    m_pageGenerations.assign(size_t(pageCount), 0);
    m_generation = PDFAppThumbnailsHelper::nextGeneration();
    m_requestedPages.clear();

    if (isReset)
    {
        endResetModel();
    }
    else if (m_pageCount > 0)
    {
        Q_EMIT dataChanged(index(0), index(m_pageCount - 1));
    }
}

void PDFAppThumbnailsModel::setPictureSize(const QSize& size, qreal devicePixelRatio)
{
    const QSize validSize = size.isValid() ? size : QSize(108, 148);
    const qreal validRatio = (std::isfinite(devicePixelRatio) && devicePixelRatio > 0.0) ? qBound(1.0, devicePixelRatio, 8.0) : 1.0;
    if (validSize == m_pictureSize && qFuzzyCompare(validRatio, m_devicePixelRatio))
    {
        return;
    }

    m_pictureSize = validSize;
    m_devicePixelRatio = validRatio;
    invalidateAll();
}

void PDFAppThumbnailsModel::invalidateAll()
{
    m_generation = PDFAppThumbnailsHelper::nextGeneration();
    const int count = rowCount();
    if (count > 0)
    {
        Q_EMIT dataChanged(index(0), index(count - 1), { PDFComponentRoles::PixmapRole });
    }
}

quint64 PDFAppThumbnailsModel::getGeneration() const
{
    return m_generation;
}

void PDFAppThumbnailsModel::invalidatePages(const std::vector<PDFInteger>& pages)
{
    for (const PDFInteger page : pages)
    {
        if (page >= 0 && page < m_pageCount)
        {
            ++m_pageGenerations[size_t(page)];
            const QModelIndex row = index(int(page));
            Q_EMIT dataChanged(row, row, { PDFComponentRoles::PixmapRole });
        }
    }
}

bool PDFAppThumbnailsModel::hasPictureSources() const
{
    return !m_document.isNull();
}

PDFAppThumbnailSource PDFAppThumbnailsModel::getPictureSource(int row) const
{
    PDFAppThumbnailSource source;
    if (m_document && row >= 0 && row < m_pageCount)
    {
        source.document = m_document;
        source.pageIndex = row;
    }
    return source;
}

QString PDFAppThumbnailsModel::getKey(int pageIndex) const
{
    const quint32 pageGeneration = (pageIndex >= 0 && pageIndex < m_pageCount) ? m_pageGenerations[size_t(pageIndex)] : 0;
    return QStringLiteral("pdf4qt-thumbnail/%1/%2/%3/%4/%5x%6@%7").arg(m_documentId).arg(m_generation).arg(pageIndex).arg(pageGeneration)
                                                                  .arg(m_pictureSize.width()).arg(m_pictureSize.height()).arg(m_devicePixelRatio);
}

bool PDFAppThumbnailsModel::hasPicture(int pageIndex) const
{
    QPixmap pixmap;
    return QPixmapCache::find(getKey(pageIndex), &pixmap);
}

void PDFAppThumbnailsModel::setPicture(int pageIndex, const QPixmap& pixmap)
{
    if (pageIndex < 0 || pageIndex >= rowCount() || pixmap.isNull())
    {
        return;
    }

    if (!QPixmapCache::insert(getKey(pageIndex), pixmap))
    {
        // A repaint after cache rejection would immediately request the same image.
        return;
    }
    const QModelIndex row = index(pageIndex);
    Q_EMIT dataChanged(row, row, { PDFComponentRoles::PixmapRole });
}

std::vector<int> PDFAppThumbnailsModel::takeRequestedPages()
{
    std::vector<int> pages(m_requestedPages.cbegin(), m_requestedPages.cend());
    m_requestedPages.clear();
    return pages;
}

int PDFAppThumbnailsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_pageCount;
}

Qt::ItemFlags PDFAppThumbnailsModel::flags(const QModelIndex& index) const
{
    if (!index.isValid())
    {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemNeverHasChildren;
}

QVariant PDFAppThumbnailsModel::data(const QModelIndex& index, int role) const
{
    // The rows of another source (a model of more documents of a tool) have no document of
    // the model: only their pictures are given here, a subclass gives its texts
    if (!index.isValid() || index.row() >= rowCount() || !hasPictureSources())
    {
        return QVariant();
    }

    const int pageIndex = index.row();
    switch (role)
    {
        case Qt::DisplayRole:
            return m_document && pageIndex < m_pageCount ? PDFAppPanelWidgets::getPageLabel(m_document->getCatalog(), pageIndex) : QVariant();

        case Qt::ToolTipRole:
        case Qt::AccessibleTextRole:
            return m_document && pageIndex < m_pageCount ? PDFAppPanelWidgets::getPageTitle(m_document->getCatalog(), pageIndex) : QVariant();

        case PDFComponentRoles::PixmapRole:
        {
            QPixmap pixmap;
            if (QPixmapCache::find(getKey(pageIndex), &pixmap))
            {
                return pixmap;
            }

            // The row is painted without its picture: the scheduler draws it
            const bool isFirstRequest = m_requestedPages.empty();
            m_requestedPages.insert(pageIndex);
            if (isFirstRequest)
            {
                Q_EMIT const_cast<PDFAppThumbnailsModel*>(this)->pictureRequested();
            }
            return QVariant();
        }

        default:
            break;
    }

    return QVariant();
}

/// The way of the finished pages of a render job back to the scheduler: cut by the
/// destructor of the scheduler, a job never holds the scheduler (a late result goes
/// with the job)
class PDFAppThumbnailRenderLink
{
public:
    explicit PDFAppThumbnailRenderLink(PDFAppThumbnailScheduler* scheduler) :
        m_scheduler(scheduler)
    {

    }

    void detach()
    {
        QMutexLocker locker(&m_mutex);
        m_scheduler = nullptr;
    }

    /// A worker has finished pages (a thread of the pool): the scheduler takes them in its
    /// own thread by a queued call
    void notify(const std::shared_ptr<PDFAppThumbnailRenderJob>& job)
    {
        QMutexLocker locker(&m_mutex);
        if (m_scheduler)
        {
            PDFThreadAnnotations::happensBefore(job.get());
            PDFThreadAnnotations::TransportScope transportScope;
            QMetaObject::invokeMethod(m_scheduler, &PDFAppThumbnailScheduler::onRenderResults, Qt::QueuedConnection, job);
        }
    }

private:
    QMutex m_mutex;
    PDFAppThumbnailScheduler* m_scheduler;
};

/// A page of a render job: the request (the GUI thread) and its image (a worker)
class PDFAppThumbnailRenderPage
{
public:
    int pageIndex = -1;             ///< Row of the model
    PDFAppThumbnailSource source;   ///< What the row shows (a copy taken in the GUI thread)
    QString key;                    ///< Key of the picture in the model, when it was requested
    int pixelSize = 1;              ///< Longest edge of the image in pixels
    qreal devicePixelRatio = 1.0;
    std::shared_ptr<std::atomic_bool> isCanceled;   ///< The row has scrolled away (set by the GUI thread)
    QImage image;
};

/// Cancellation of the rendering of one page: the job or the page (its row has scrolled away)
class PDFAppThumbnailPageControl : public PDFOperationControl
{
public:
    PDFAppThumbnailPageControl(const PDFOperationControl* job, const std::atomic_bool* isPageCanceled) :
        m_job(job),
        m_isPageCanceled(isPageCanceled)
    {

    }

    virtual bool isOperationCanceled() const override
    {
        return m_job->isOperationCanceled() || (m_isPageCanceled && m_isPageCanceled->load(std::memory_order_relaxed));
    }

private:
    const PDFOperationControl* m_job;
    const std::atomic_bool* m_isPageCanceled;
};

/// One rendering of the pictures of a view in the pool: the settings are plain values
/// written in the GUI thread before the first worker starts and only read afterwards; the
/// queue, the results and the counts are guarded by the mutex. The job is the operation
/// control of its compilations (the cancellation).
class PDFAppThumbnailRenderJob : public PDFOperationControl
{
public:
    std::shared_ptr<PDFAppThumbnailRenderLink> link;
    PDFDocumentPointer document;    ///< Document of the model: its pictures get the states of the layers of its tab
    PDFCMSSettings cmsSettings;
    PDFRenderer::Features features = PDFAppPageRenderContext::getDefaultFeatures();
    std::map<PDFObjectReference, OCState> optionalContentStates;
    int threadCount = 1;

    QThreadPool* pool = PDFExecutionPolicy::getThumbnailThreadPool();

    virtual bool isOperationCanceled() const override
    {
        return m_isCanceled.load(std::memory_order_relaxed);
    }

    /// GUI thread: the job is canceled, the waiting workers end
    void cancel()
    {
        QMutexLocker locker(&m_mutex);
        m_isCanceled.store(true, std::memory_order_relaxed);
        m_queue.clear();
        m_condition.wakeAll();
    }

    /// GUI thread: the queued pages, which are not in \p keptPages, leave the queue (they
    /// have scrolled away; a page taken by a worker is rendered to its end), \p addedPages
    /// join it. \returns the number of the workers to start (they are counted already)
    int updateQueue(const std::set<int>& keptPages, std::vector<PDFAppThumbnailRenderPage> addedPages, std::vector<int>* removedPages)
    {
        QMutexLocker locker(&m_mutex);
        for (auto it = m_queue.begin(); it != m_queue.end();)
        {
            if (keptPages.count(it->pageIndex) == 0)
            {
                removedPages->push_back(it->pageIndex);
                it = m_queue.erase(it);
            }
            else
            {
                ++it;
            }
        }

        for (PDFAppThumbnailRenderPage& page : addedPages)
        {
            m_queue.push_back(std::move(page));
        }

        if (m_queue.empty() || isOperationCanceled())
        {
            return 0;
        }

        // The idle workers take the pages first, new ones only up to the count of the threads
        m_condition.wakeAll();
        const int needed = int(m_queue.size()) - m_idleCount;
        const int startCount = qBound(0, qMin(needed, threadCount - m_workerCount), threadCount);
        m_workerCount += startCount;
        return startCount;
    }

    /// GUI thread: the finished pages since the last call and the largest number of the
    /// pages rendered at once so far
    std::vector<PDFAppThumbnailRenderPage> takeResults(int* maximumRunningCount)
    {
        QMutexLocker locker(&m_mutex);
        m_isNotifyQueued = false;
        *maximumRunningCount = m_maximumRunningCount;
        std::vector<PDFAppThumbnailRenderPage> results = std::move(m_results);
        m_results.clear();
        return results;
    }

    /// A worker (a thread of the pool): renders the queued pages, then waits a while for
    /// more of them. Its render context (its own caches and managers) lives in this thread only.
    void run(const std::shared_ptr<PDFAppThumbnailRenderJob>& self)
    {
        // A context per document of the rows (the pages of more inputs of a tool), each
        // with its own caches; it holds its document while it lives
        std::vector<RenderContext> contexts;
        while (true)
        {
            PDFAppThumbnailRenderPage page;
            {
                QMutexLocker locker(&m_mutex);
                if (m_queue.empty() && !isOperationCanceled() && pool->activeThreadCount() < pool->maxThreadCount())
                {
                    // Reuse the context on the next scroll only when there is
                    // spare capacity for another view. Never oversubscribe.
                    ++m_idleCount;
                    PDFThreadAnnotations::wait(m_condition, &m_mutex, QDeadlineTimer(PDFAppThumbnailScheduler::WORKER_IDLE_TIMEOUT_MS));
                    --m_idleCount;
                }

                if (m_queue.empty() || isOperationCanceled())
                {
                    --m_workerCount;
                    break;
                }

                page = std::move(m_queue.front());
                m_queue.pop_front();
                ++m_runningCount;
                m_maximumRunningCount = qMax(m_maximumRunningCount, m_runningCount);
            }

            const PDFAppThumbnailPageControl control(this, page.isCanceled.get());
            if (!control.isOperationCanceled())
            {
                try
                {
                    if (page.source.document)
                    {
                        page.image = render(getContext(&contexts, page.source.document), page, &control);
                    }
                    else
                    {
                        page.image = renderImage(page);
                    }
                }
                catch (...)
                {
                    // Never unwind a decoder or allocation failure through QRunnable.
                    // Drop the worker's caches and complete the request as a failed
                    // image so the GUI can release its slot and continue the queue.
                    contexts.clear();
                    page.image = QImage();
                }
            }

            bool isNotifyNeeded = false;
            {
                QMutexLocker locker(&m_mutex);
                --m_runningCount;

                // A page, whose row has scrolled away, gives no picture (its request is forgotten)
                if (!control.isOperationCanceled())
                {
                    m_results.push_back(std::move(page));
                    isNotifyNeeded = !m_isNotifyQueued;
                    m_isNotifyQueued = true;
                }
            }

            if (isNotifyNeeded)
            {
                link->notify(self);
            }
        }
    }

    /// Most documents, whose contexts a worker keeps at once
    static constexpr size_t MAXIMUM_WORKER_CONTEXTS = 4;

private:
    struct RenderContext
    {
        PDFDocumentPointer document;
        std::unique_ptr<PDFAppPageRenderContext> context;
    };

    /// The context of the document (a worker thread): made at the first page of the document;
    /// the oldest one goes, when the worker has MAXIMUM_WORKER_CONTEXTS of them
    PDFAppPageRenderContext* getContext(std::vector<RenderContext>* contexts, const PDFDocumentPointer& pageDocument) const
    {
        for (const RenderContext& item : *contexts)
        {
            if (item.document == pageDocument)
            {
                return item.context.get();
            }
        }

        if (contexts->size() >= MAXIMUM_WORKER_CONTEXTS)
        {
            contexts->erase(contexts->begin());
        }

        RenderContext item;
        item.document = pageDocument;
        item.context = std::make_unique<PDFAppPageRenderContext>(pageDocument.data(), cmsSettings, features);

        // The states of the layers of the tab belong to the document of the model only; the
        // pages of another document show its default states (no state of a tab is shared)
        if (pageDocument == document)
        {
            item.context->setOptionalContentStates(optionalContentStates);
        }
        contexts->push_back(std::move(item));
        return contexts->back().context.get();
    }

    /// The picture of a frame of an image: decoded from the bytes of its file scaled to the
    /// longest edge (the EXIF orientation applied, the allocation limit of the inputs, R15);
    /// a transparent image lies on white paper. A frame, which cannot be decoded, is a white
    /// picture (no request again for each paint).
    static QImage renderImage(const PDFAppThumbnailRenderPage& page)
    {
        QByteArray data = page.source.imageData;
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        reader.setAutoTransform(true);

        // The allocation limit of Qt is one value of the process (static): never written by a
        // worker (the write would race with the readers of it); the default of the process is
        // the limit of the inputs (PDFImagePageFactory::ALLOCATION_LIMIT_MB), the pixel
        // limit of the frame is checked before it is decoded
        if (page.source.pageIndex > 0 && !reader.jumpToImage(page.source.pageIndex))
        {
            return createWhiteImage(page.pixelSize);
        }

        // The decoder scales the stored frame (before its EXIF turn): its edges are turned too
        const QSize storedSize = reader.size();
        if (storedSize.isValid() && qint64(storedSize.width()) * qint64(storedSize.height()) > PDFAppToolInputLoader::MAXIMUM_IMAGE_PIXELS)
        {
            return createWhiteImage(page.pixelSize);
        }
        const bool isTransposed = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
        if (storedSize.isValid() && !storedSize.isEmpty())
        {
            QSize shownSize = isTransposed ? storedSize.transposed() : storedSize;
            shownSize.scale(page.pixelSize, page.pixelSize, Qt::KeepAspectRatio);
            shownSize = shownSize.expandedTo(QSize(1, 1));
            reader.setScaledSize(isTransposed ? shownSize.transposed() : shownSize);
        }

        QImage frame = reader.read();
        if (frame.isNull())
        {
            return createWhiteImage(page.pixelSize);
        }
        if (frame.width() > page.pixelSize || frame.height() > page.pixelSize)
        {
            frame = frame.scaled(page.pixelSize, page.pixelSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }

        QImage image(frame.size(), QImage::Format_ARGB32_Premultiplied);
        if (image.isNull())
        {
            return QImage();
        }
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.drawImage(QPoint(0, 0), frame);
        return image;
    }

    static QImage createWhiteImage(int pixelSize)
    {
        QImage image(QSize(qMax(1, pixelSize * 3 / 4), qMax(1, pixelSize)), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        return image;
    }

    /// The picture of the page: its rotated media box scaled to the longest edge, the paper
    /// white (as PDFRasterizer). A page, which cannot be drawn, is a white picture (no
    /// request again for each paint).
    QImage render(PDFAppPageRenderContext* context, const PDFAppThumbnailRenderPage& page, const PDFOperationControl* control) const
    {
        const PDFDocument* pageDocument = page.source.document.data();
        const PDFInteger pageIndex = page.source.pageIndex;
        const PDFCatalog* catalog = pageDocument ? pageDocument->getCatalog() : nullptr;
        const PDFPage* pdfPage = catalog && pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount() ? catalog->getPage(size_t(pageIndex)) : nullptr;
        if (!pdfPage)
        {
            return QImage();
        }

        QSizeF pageSize = pdfPage->getRotatedMediaBox().size();
        if (!std::isfinite(pageSize.width()) || !std::isfinite(pageSize.height()) || pageSize.width() <= 0.0 || pageSize.height() <= 0.0)
        {
            pageSize = QSizeF(1.0, 1.0);
        }
        pageSize.scale(page.pixelSize, page.pixelSize, Qt::KeepAspectRatio);
        const QSize imageSize(qBound(1, int(std::lround(pageSize.width())), page.pixelSize), qBound(1, int(std::lround(pageSize.height())), page.pixelSize));

        QImage image(imageSize, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull())
        {
            return QImage();
        }
        image.fill(Qt::white);

        try
        {
            QPainter painter(&image);
            const QTransform pageToImage = PDFRenderer::createPagePointToDevicePointMatrix(pdfPage, QRectF(QPointF(0, 0), QSizeF(imageSize)));
            // Keep at least twice the output resolution for smooth downsampling.
            const PDFImagePreview preview(control, 2 * page.pixelSize);
            context->draw(&painter, pageIndex, pageToImage, features.testFlag(PDFRenderer::DisplayAnnotations), &preview);
        }
        catch (const PDFException&)
        {
            // A damaged page: the white picture
            image.fill(Qt::white);
        }
        return image;
    }

    QMutex m_mutex;
    QWaitCondition m_condition;
    std::deque<PDFAppThumbnailRenderPage> m_queue;
    std::vector<PDFAppThumbnailRenderPage> m_results;
    int m_workerCount = 0;          ///< Workers started and not ended (also the idle ones)
    int m_idleCount = 0;            ///< Workers waiting for a page
    int m_runningCount = 0;         ///< Pages being rendered now
    int m_maximumRunningCount = 0;  ///< Most pages rendered at once
    bool m_isNotifyQueued = false;  ///< A queued call takes the results
    std::atomic_bool m_isCanceled = false;
};

/// The task of the pool: it holds the job, never the scheduler
class PDFAppThumbnailRenderTask
{
public:
    explicit PDFAppThumbnailRenderTask(std::shared_ptr<PDFAppThumbnailRenderJob> job) :
        m_job(std::move(job))
    {

    }

    void operator()()
    {
        auto job = std::move(m_job);
        job->run(job);
    }

private:
    std::shared_ptr<PDFAppThumbnailRenderJob> m_job;
};

PDFAppThumbnailScheduler::PDFAppThumbnailScheduler(PDFAppThumbnailsModel* model, QAbstractItemView* view, QObject* parent) :
    BaseClass(parent),
    m_model(model),
    m_view(view),
    m_link(std::make_shared<PDFAppThumbnailRenderLink>(this))
{
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(0);
    connect(m_timer, &QTimer::timeout, this, &PDFAppThumbnailScheduler::process);

    if (model)
    {
        PDFDeferredDeletion::connect(model, &PDFAppThumbnailsModel::pictureRequested, this, &PDFAppThumbnailScheduler::onPictureRequested);
    }
}

PDFAppThumbnailScheduler::~PDFAppThumbnailScheduler()
{
    // Nobody waits: the workers go on with the data of the job and end at their next check
    m_link->detach();
    cancelJob();
    if (m_proxy)
    {
        m_proxy->disconnect(this);
    }
}

int PDFAppThumbnailScheduler::getRenderThreadCount()
{
    if (!PDFExecutionPolicy::isParallelizing(PDFExecutionPolicy::Scope::Page))
    {
        return 1;
    }
    const int poolLimit = qMin(MAXIMUM_RENDER_THREADS, PDFExecutionPolicy::getThumbnailThreadPool()->maxThreadCount());
    return qBound(1, PDFExecutionPolicy::getMaxThreadCount(PDFExecutionPolicy::Scope::Page), poolLimit);
}

void PDFAppThumbnailScheduler::setProxy(PDFDrawWidgetProxy* proxy)
{
    if (m_proxy == proxy)
    {
        return;
    }

    if (m_proxy)
    {
        m_proxy->disconnect(this);
    }

    m_proxy = proxy;
    reset();

    if (proxy)
    {
        PDFDeferredDeletion::connect(proxy, &PDFDrawWidgetProxy::pageImageChanged, this, &PDFAppThumbnailScheduler::onPageImageChanged);
        connect(proxy, &QObject::destroyed, this, &PDFAppThumbnailScheduler::onProxyDestroyed);
    }
}

void PDFAppThumbnailScheduler::setAppDocument(PDFAppDocument* document)
{
    if (m_appDocument != document)
    {
        m_appDocument = document;
        reset();
    }
}

void PDFAppThumbnailScheduler::reset()
{
    m_waiting.clear();
    cancelJob();
}

void PDFAppThumbnailScheduler::cancelJob()
{
    if (m_job)
    {
        m_job->cancel();
        m_job.reset();
    }
    m_requested.clear();
}

void PDFAppThumbnailScheduler::onProxyDestroyed()
{
    // The proxy is not whole any more: only the pointer is forgotten
    m_proxy = nullptr;
    reset();
}

void PDFAppThumbnailScheduler::onPictureRequested()
{
    schedule();
}

void PDFAppThumbnailScheduler::schedule()
{
    if (m_timer && !m_timer->isActive())
    {
        m_timer->start();
    }
}

void PDFAppThumbnailScheduler::onPageImageChanged(bool all, const std::vector<PDFInteger>& pages)
{
    // A page compiled by the canvas is no change of its picture (the pictures have their
    // own rendering, a new version of the document has new keys). The drawing has
    // changed (features, color mode, layers, color management): every picture is
    // rendered again with the new settings.
    Q_UNUSED(pages);
    if (!m_model || !all)
    {
        return;
    }

    cancelJob();
    m_model->invalidateAll();
    schedule();
}

bool PDFAppThumbnailScheduler::isRowVisible(int row) const
{
    if (!m_view || !m_model || !m_view->isVisible())
    {
        return false;
    }

    const QRect rect = m_view->visualRect(m_model->index(row));
    return rect.isValid() && rect.intersects(m_view->viewport()->rect());
}

void PDFAppThumbnailScheduler::startJob()
{
    // The settings of the view as values, taken now in the GUI thread
    std::shared_ptr<PDFAppThumbnailRenderJob> job = std::make_shared<PDFAppThumbnailRenderJob>();
    job->link = m_link;
    job->document = m_model->getDocument();
    job->threadCount = getRenderThreadCount();
    if (m_proxy)
    {
        job->features = m_proxy->getFeatures();
        if (const PDFCMSManager* cmsManager = m_proxy->getCMSManager())
        {
            // The thumbnails never show the soft proof of the tab (Q7.10, plan of step 7 of phase 2, 4.7)
            job->cmsSettings = cmsManager->getSettings().withoutProofing();
        }

    }

    // The states of the layers from their owner, the document of the application, only
    // for its current version (the activity of a view may still be the one of an older
    // version, which the document deletes)
    const PDFOptionalContentActivity* activity = m_appDocument && job->document && m_appDocument->getDocument() == job->document ? m_appDocument->getOptionalContentActivity() : nullptr;
    const PDFOptionalContentProperties* properties = activity ? activity->getProperties() : nullptr;
    if (properties)
    {
        for (const PDFObjectReference group : properties->getAllOptionalContentGroups())
        {
            job->optionalContentStates[group] = activity->getState(group);
        }
    }
    m_job = std::move(job);
}

void PDFAppThumbnailScheduler::process()
{
    if (!m_model || !m_view)
    {
        return;
    }

    for (const int page : m_model->takeRequestedPages())
    {
        m_waiting.insert(page);
    }

    if (!m_model->hasPictureSources())
    {
        m_waiting.clear();
        cancelJob();
        return;
    }

    // A job renders the document, for which it was started
    if (m_job && m_job->document != m_model->getDocument())
    {
        cancelJob();
    }
    if (!m_job)
    {
        startJob();
    }

    const qreal devicePixelRatio = m_view->devicePixelRatioF();
    const QSize pictureSize = m_model->getPictureSize();
    const int pixelSize = qBound(1, int(std::ceil(qMax(pictureSize.width(), pictureSize.height()) * devicePixelRatio)), 4096);

    // Account for completed 32-bit images awaiting delivery while the GUI is
    // busy. At the largest supported size one thumbnail alone costs 64 MiB.
    constexpr qint64 resultBudget = 64LL * 1024 * 1024;
    const int pendingLimit = qBound(1, int(resultBudget / (4LL * pixelSize * pixelSize)), MAXIMUM_PENDING_PAGES);

    // The requested pages, which are still visible, stay in the queue; the others are canceled
    // (also a page, which a worker renders now: it stops at its next check)
    std::set<int> keptPages;
    for (auto it = m_requested.begin(); it != m_requested.end();)
    {
        if (isRowVisible(it->first))
        {
            keptPages.insert(it->first);
            ++it;
        }
        else
        {
            it->second.isCanceled->store(true, std::memory_order_relaxed);
            it = m_requested.erase(it);
        }
    }

    // The visible rows without a picture join the queue in their order (top to bottom)
    std::vector<PDFAppThumbnailRenderPage> addedPages;
    for (auto it = m_waiting.begin(); it != m_waiting.end();)
    {
        const int page = *it;
        if (!isRowVisible(page) || m_model->hasPicture(page))
        {
            // Only the visible rows are drawn; a row scrolled into the view again
            // asks for its picture again
            it = m_waiting.erase(it);
            continue;
        }

        const QString key = m_model->getKey(page);
        const auto requested = m_requested.find(page);
        if (requested != m_requested.end() && requested->second.key == key)
        {
            it = m_waiting.erase(it);
            continue;
        }

        if (requested == m_requested.end() && int(m_requested.size()) >= pendingLimit)
        {
            // It waits for the next pass (a result makes room)
            ++it;
            continue;
        }

        // A request of an older key of the page is canceled
        if (requested != m_requested.end())
        {
            requested->second.isCanceled->store(true, std::memory_order_relaxed);
        }
        const std::shared_ptr<std::atomic_bool> isCanceled = std::make_shared<std::atomic_bool>(false);
        m_requested[page] = Request{ key, isCanceled };
        keptPages.insert(page);

        PDFAppThumbnailRenderPage request;
        request.pageIndex = page;
        request.source = m_model->getPictureSource(page);
        request.key = key;
        request.isCanceled = isCanceled;
        request.pixelSize = pixelSize;
        request.devicePixelRatio = devicePixelRatio;
        addedPages.push_back(std::move(request));
        it = m_waiting.erase(it);
    }

    std::vector<int> removedPages;
    const int startCount = m_job->updateQueue(keptPages, std::move(addedPages), &removedPages);
    for (const int page : removedPages)
    {
        m_requested.erase(page);
    }
    m_maximumPending = qMax(m_maximumPending, int(m_requested.size()));

    for (int i = 0; i < startCount; ++i)
    {
        PDFExecutionPolicy::startTask(m_job->pool, PDFAppThumbnailRenderTask(m_job));
    }
}

void PDFAppThumbnailScheduler::onRenderResults(const std::shared_ptr<PDFAppThumbnailRenderJob>& job)
{
    QPointer<PDFAppThumbnailScheduler> self(this);
    PDFThreadAnnotations::happensAfter(job.get());
    PDFThreadAnnotations::forget(job.get());

    // A job of an older document or of older settings
    if (job != m_job || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    int maximumRunningCount = 0;
    std::vector<PDFAppThumbnailRenderPage> results = job->takeResults(&maximumRunningCount);
    m_maximumRenderingCount = qMax(m_maximumRenderingCount, maximumRunningCount);
    for (PDFAppThumbnailRenderPage& page : results)
    {
        const auto requested = m_requested.find(page.pageIndex);
        if (requested != m_requested.end() && requested->second.isCanceled == page.isCanceled)
        {
            m_requested.erase(requested);
        }

        // A picture of an older key (the page or the size has changed meanwhile) is dropped
        if (page.image.isNull() || !m_model || m_model->getKey(page.pageIndex) != page.key)
        {
            continue;
        }

        ++m_drawnCount;
        page.image.setDevicePixelRatio(page.devicePixelRatio);

        // The model repaints the row (its views only); a retired scheduler starts no more jobs
        m_model->setPicture(page.pageIndex, QPixmap::fromImage(std::move(page.image)));
        if (!self || PDFDeferredDeletion::isRetired(this) || job != m_job)
        {
            return;
        }
    }

    // The visible rows, which have waited for room in the queue
    schedule();
}

PDFAppThumbnailListView::PDFAppThumbnailListView(QWidget* parent) :
    BaseClass(parent)
{
    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setUniformItemSizes(true);
    setSpacing(0);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionRectVisible(false);
    setDragEnabled(false);
    setAcceptDrops(false);
    setContextMenuPolicy(Qt::DefaultContextMenu);

    // The columns are centered and keep a free space at the edge (updateMargins): the scroll bar lies over it, the
    // columns keep their places when it comes
    PDFWidgetStyleProperties::set(this, PDFWidgetStyleProperties::OVERLAY_SCROLL_BARS);
}

PDFAppThumbnailListView::~PDFAppThumbnailListView() = default;

void PDFAppThumbnailListView::setItemSize(const QSize& size)
{
    if (m_itemSize == size)
    {
        return;
    }

    m_itemSize = size;
    setGridSize(size + QSize(PDFAppThumbnailsHelper::GRID_GAP_X, PDFAppThumbnailsHelper::GRID_GAP_Y));
    updateMargins();
}

void PDFAppThumbnailListView::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    updateMargins();
}

void PDFAppThumbnailListView::updateGeometries()
{
    BaseClass::updateGeometries();

    // The scroll bar may have appeared or vanished (the viewport has another width)
    if (!m_isUpdatingMargins)
    {
        m_isUpdatingMargins = true;
        updateMargins();
        m_isUpdatingMargins = false;
    }
}

void PDFAppThumbnailListView::setSidePadding(int padding)
{
    m_sidePadding = qMax(0, padding);
    updateMargins();
}

void PDFAppThumbnailListView::updateMargins()
{
    if (!m_itemSize.isValid())
    {
        return;
    }

    // The columns are centered in the sidebar (193:929: x 21.5 and 153.5 of 299);
    // the width is the width of the viewport with its margins (without a scroll bar)
    const QMargins current = viewportMargins();
    const int total = viewport()->width() + current.left() + current.right();
    const int gridWidth = m_itemSize.width() + PDFAppThumbnailsHelper::GRID_GAP_X;
    const int sidePadding = m_sidePadding >= 0 ? m_sidePadding : PDFAppThumbnailsHelper::GRID_PADDING_SIDE;
    const int available = qMax(0, total - qMax(2 * sidePadding - PDFAppThumbnailsHelper::GRID_GAP_X + PDFAppThumbnailsHelper::GRID_SLACK, PDFAppThumbnailsHelper::GRID_SCROLL_BAR_SPACE));
    const int columns = qMax(1, available / qMax(1, gridWidth));
    const int contentWidth = columns * gridWidth;
    const int side = qMax(0, (total - contentWidth) / 2);

    // QListView wraps the row, when the grid does not fit with a pixel to spare
    const int right = qMax(0, total - contentWidth - side - PDFAppThumbnailsHelper::GRID_SLACK);
    const QMargins margins(side, PDFAppThumbnailsHelper::GRID_PADDING_TOP, right, PDFAppThumbnailsHelper::GRID_PADDING_BOTTOM);
    if (viewportMargins() != margins)
    {
        setViewportMargins(margins);
    }
}

void PDFAppThumbnailListView::contextMenuEvent(QContextMenuEvent* event)
{
    Q_EMIT contextMenuRequested(event->globalPos());
    event->accept();
}

void PDFAppThumbnailListView::mousePressEvent(QMouseEvent* event)
{
    // Qt selects a page outside of the selection by the right button: the panel
    // takes it as the page of the context menu (the canvas stays)
    QPointer<PDFAppThumbnailListView> self(this);
    const bool wasContextClick = m_isContextClick;
    m_isContextClick = event->button() == Qt::RightButton;
    BaseClass::mousePressEvent(event);
    if (self)
    {
        m_isContextClick = wasContextClick;
    }
}

void PDFAppThumbnailListView::mouseReleaseEvent(QMouseEvent* event)
{
    // A style activating the items by a single click activates them also by the right button
    QPointer<PDFAppThumbnailListView> self(this);
    const bool wasContextClick = m_isContextClick;
    m_isContextClick = event->button() == Qt::RightButton;
    BaseClass::mouseReleaseEvent(event);
    if (self)
    {
        m_isContextClick = wasContextClick;
    }
}

PDFAppThumbnailsPanel::PDFAppThumbnailsPanel(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("thumbnailsPanel"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_view = new PDFAppThumbnailListView(this);
    m_view->setObjectName(QStringLiteral("thumbnailsView"));
    PDFAppPanelWidgets::prepareView(m_view);
    m_view->setAccessibleName(tr("Thumbnails"));

    m_model = new PDFAppThumbnailsModel(m_view);
    m_delegate = new PDFThumbnailDelegate(m_view);
    m_view->setModel(m_model);
    m_view->setItemDelegate(m_delegate);
    m_scheduler = new PDFAppThumbnailScheduler(m_model, m_view, this);
    layout->addWidget(m_view, 1);

    connect(m_view, &QAbstractItemView::clicked, this, &PDFAppThumbnailsPanel::onViewClicked);
    connect(m_view, &QAbstractItemView::activated, this, &PDFAppThumbnailsPanel::onViewActivated);
    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this, &PDFAppThumbnailsPanel::onSelectionChanged);
    connect(m_view, &PDFAppThumbnailListView::contextMenuRequested, this, &PDFAppThumbnailsPanel::onContextMenuRequested);

    updatePictureSize();
}

PDFAppThumbnailsPanel::~PDFAppThumbnailsPanel()
{
    if (m_connectedDocument)
    {
        m_connectedDocument->disconnect(this);
    }
    if (m_connectedView)
    {
        m_connectedView->disconnect(this);
    }
}

QString PDFAppThumbnailsPanel::getId() const
{
    return PDFAppDocumentPanelIds::thumbnails();
}

QString PDFAppThumbnailsPanel::getTitle() const
{
    return tr("Thumbnails");
}

QString PDFAppThumbnailsPanel::getSubtitle() const
{
    const int pageCount = m_model ? m_model->rowCount() : 0;
    if (pageCount == 0)
    {
        return QString();
    }

    const size_t selected = getSelectedPages().size();
    if (selected > 1)
    {
        // 266:12502 "3 of 1,592 pages selected"
        return tr("%1 of %Ln pages selected", nullptr, pageCount).arg(PDFAppLocale::formatNumber(qint64(selected)));
    }
    // 193:756 "1,592 pages"
    return pageCount == 1 ? tr("%Ln page", nullptr, pageCount) : tr("%Ln pages", nullptr, pageCount);
}

QString PDFAppThumbnailsPanel::getIconName() const
{
    return QStringLiteral("pages");
}

QWidget* PDFAppThumbnailsPanel::createHeaderWidget(QWidget* parent)
{
    // thumbnail-size 193:921 (slider 84 x 20) and thumbnail-sync 193:925 (32 x 32), gap 8
    QWidget* widget = new QWidget(parent);
    widget->setObjectName(QStringLiteral("thumbnailsHeader"));
    QHBoxLayout* layout = new QHBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    m_sizeSlider = new QSlider(Qt::Horizontal, widget);
    m_sizeSlider->setObjectName(QStringLiteral("thumbnailSize"));
    m_sizeSlider->setRange(MINIMUM_SLOT_WIDTH, MAXIMUM_SLOT_WIDTH);
    m_sizeSlider->setSingleStep(4);
    m_sizeSlider->setPageStep(24);
    m_sizeSlider->setValue(m_slotWidth);
    m_sizeSlider->setFixedSize(84, 20);
    m_sizeSlider->setToolTip(tr("Thumbnail size"));
    m_sizeSlider->setAccessibleName(tr("Thumbnail size"));
    m_sizeSlider->setFocusPolicy(Qt::TabFocus);
    layout->addWidget(m_sizeSlider, 0, Qt::AlignVCenter);
    connect(m_sizeSlider, &QSlider::valueChanged, this, &PDFAppThumbnailsPanel::onSizeSliderChanged);

    m_syncButton = PDFAppPanelWidgets::createHeaderButton(widget, QStringLiteral("locate"), tr("Follow the current page"), QStringLiteral("thumbnailSync"));
    m_syncButton->setCheckable(true);
    m_syncButton->setChecked(m_isSyncEnabled);
    layout->addWidget(m_syncButton, 0, Qt::AlignVCenter);
    connect(m_syncButton, &QToolButton::toggled, this, &PDFAppThumbnailsPanel::onSyncToggled);
    return widget;
}

void PDFAppThumbnailsPanel::setDocument(PDFAppDocument* document, PDFAppDocumentView* view)
{
    if (m_connectedDocument && m_connectedDocument != document)
    {
        m_connectedDocument->disconnect(this);
    }
    if (m_connectedView && m_connectedView != view)
    {
        m_connectedView->disconnect(this);
    }

    // A panel, which joins a view with a selection of the thumbnails (the panel of the left
    // panel of a tool, a panel built again), shows that selection: the view keeps it, a tool
    // opened from it takes it (owner 2026-11-07). The current page alone is no selection.
    std::vector<PDFInteger> viewSelection;
    if (view && view != m_connectedView)
    {
        std::vector<PDFInteger> pages = view->getSelectedPages();
        if (pages.size() > 1 || (pages.size() == 1 && pages.front() != view->getCurrentPageIndex()))
        {
            viewSelection = std::move(pages);
        }
    }

    BaseClass::setDocument(document, view);

    if (document && m_connectedDocument != document)
    {
        PDFDeferredDeletion::connect(document, &PDFAppDocument::documentChanged, this, &PDFAppThumbnailsPanel::onDocumentChanged);
        connect(document, &QObject::destroyed, this, &PDFAppThumbnailsPanel::onDocumentDestroyed);
    }
    if (view && m_connectedView != view)
    {
        PDFDeferredDeletion::connect(view, &PDFAppDocumentView::currentPageChanged, this, &PDFAppThumbnailsPanel::onCurrentPageChanged);
        PDFDeferredDeletion::connect(view, &PDFAppDocumentView::viewChanged, this, &PDFAppThumbnailsPanel::onCanvasViewChanged);
        connect(view, &QObject::destroyed, this, &PDFAppThumbnailsPanel::onConnectedViewDestroyed);
    }
    m_connectedDocument = document;
    m_connectedView = view;
    m_lastCurrentPageIndex = -1;
    m_shownSelectedPage = -1;
    m_userSelectedPage = viewSelection.size() == 1 ? viewSelection.front() : -1;

    if (m_scheduler)
    {
        m_scheduler->setProxy(view ? view->getProxy() : nullptr);
        m_scheduler->setAppDocument(document);
    }
    applyDocument(false, viewSelection);
}

void PDFAppThumbnailsPanel::applyDocument(bool isNewVersion, const std::vector<PDFInteger>& initialSelection)
{
    QPointer<PDFAppThumbnailsPanel> self(this);
    PDFAppDocument* document = getDocument();
    if (!m_model || !m_view)
    {
        return;
    }

    // A new version of the document (Rotate, undo, an annotation) keeps the selection
    // of the user and the scroll position of the list: the next click of the user
    // lands on the page, which he sees there
    const std::vector<PDFInteger> selection = isNewVersion ? getSelectedPages() : initialSelection;
    const PDFInteger userSelectedPage = m_userSelectedPage;
    const int scrollPosition = m_view->verticalScrollBar()->value();
    const int rowCount = m_model->rowCount();

    PDFDocumentPointer pointer = document && document->isReady() ? document->getDocument() : PDFDocumentPointer();
    m_model->setDocument(pointer, document ? document->getId() : QString());
    if (m_scheduler)
    {
        m_scheduler->reset();
    }

    std::vector<PDFInteger> keptSelection;
    for (const PDFInteger page : selection)
    {
        if (page < m_model->rowCount())
        {
            keptSelection.push_back(page);
        }
    }

    // The page chosen by the user stays chosen (the reset of the rows has cleared it)
    m_userSelectedPage = keptSelection.size() == 1 && keptSelection.front() == userSelectedPage ? userSelectedPage : -1;

    // The synchronized selection is reported at once: a slot may close the panel
    if (keptSelection.empty())
    {
        syncToCurrentPage(true);
    }
    else if (m_model->rowCount() != rowCount)
    {
        // The rows are new (another number of pages): the valid part of the
        // selection and the scroll position are given back
        m_view->doItemsLayout();
        m_view->verticalScrollBar()->setValue(scrollPosition);
        selectPages(keptSelection);
    }
    else if (keptSelection != getSelectedPages())
    {
        selectPages(keptSelection);
    }

    if (self && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT titleChanged();
    }
}

void PDFAppThumbnailsPanel::onDocumentChanged(const PDFModifiedDocument& modified)
{
    Q_UNUSED(modified);

    // A new version of the document: new keys of the pictures (also, when the
    // number of pages is the same, a page may be different), the rows stay
    applyDocument(true);
}

void PDFAppThumbnailsPanel::onConnectedViewDestroyed()
{
    // QWidget emits destroyed before it deletes its children (also this panel) and a
    // QPointer is cleared only in ~QObject: the dying view is forgotten here, so the
    // destructor of the panel never calls into it (arch/conventions.md, a slot of destroyed only
    // forgets the pointer)
    m_connectedView = nullptr;
}

void PDFAppThumbnailsPanel::onDocumentDestroyed()
{
    // The document is not whole any more: the rows are cleared
    if (m_model)
    {
        m_model->setDocument(PDFDocumentPointer(), QString());
    }
}

std::vector<PDFInteger> PDFAppThumbnailsPanel::getSelectedPages() const
{
    std::vector<PDFInteger> pages;
    if (!m_view || !m_view->selectionModel())
    {
        return pages;
    }

    for (const QModelIndex& index : m_view->selectionModel()->selectedIndexes())
    {
        if (index.isValid())
        {
            pages.push_back(index.row());
        }
    }
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    return pages;
}

void PDFAppThumbnailsPanel::selectPages(const std::vector<PDFInteger>& pages)
{
    if (!m_view || !m_model || !m_view->selectionModel())
    {
        return;
    }

    QItemSelection selection;
    QModelIndex first;
    for (const PDFInteger page : pages)
    {
        if (page >= 0 && page < m_model->rowCount())
        {
            const QModelIndex index = m_model->index(int(page));
            selection.select(index, index);
            if (!first.isValid())
            {
                first = index;
            }
        }
    }

    const bool wasSyncing = m_isSyncing;
    m_isSyncing = true;
    m_view->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    if (first.isValid())
    {
        m_view->selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
    }
    m_isSyncing = wasSyncing;

    // The change of the selection reported at once (outside of the signal of Qt)
    if (!processSelectionChange())
    {
        Q_EMIT titleChanged();
    }
}

void PDFAppThumbnailsPanel::setSyncEnabled(bool enabled)
{
    if (m_isSyncEnabled == enabled)
    {
        return;
    }

    m_isSyncEnabled = enabled;
    if (m_syncButton && m_syncButton->isChecked() != enabled)
    {
        m_syncButton->setChecked(enabled);
    }
    if (enabled)
    {
        syncToCurrentPage(true);
    }
}

void PDFAppThumbnailsPanel::setSlotWidth(int width)
{
    const int validWidth = qBound(MINIMUM_SLOT_WIDTH, width, MAXIMUM_SLOT_WIDTH);
    if (m_slotWidth == validWidth)
    {
        return;
    }

    m_slotWidth = validWidth;
    if (m_sizeSlider && m_sizeSlider->value() != validWidth)
    {
        m_sizeSlider->setValue(validWidth);
    }
    updatePictureSize();
}

void PDFAppThumbnailsPanel::updatePictureSize()
{
    if (!m_view || !m_delegate || !m_model)
    {
        return;
    }

    const QSize slot(m_slotWidth, PDFAppThumbnailsHelper::getSlotHeight(m_slotWidth));
    m_delegate->setPageSize(slot);

    PDFComponentPainter::ThumbnailItem item;
    item.pageSize = slot;
    m_view->setItemSize(PDFComponentPainter::getThumbnailItemSize(item));
    m_model->setPictureSize(slot, m_view->devicePixelRatioF());
    m_view->doItemsLayout();

    const QModelIndex current = m_view->currentIndex();
    if (current.isValid())
    {
        m_view->scrollTo(current, QAbstractItemView::EnsureVisible);
    }
}

void PDFAppThumbnailsPanel::onSizeSliderChanged(int value)
{
    setSlotWidth(value);
}

void PDFAppThumbnailsPanel::onSyncToggled(bool checked)
{
    setSyncEnabled(checked);
}

void PDFAppThumbnailsPanel::onCurrentPageChanged(PDFInteger pageIndex)
{
    QPointer<PDFAppThumbnailsPanel> self(this);
    // The view announces its current page also after a new version of the document,
    // when the page has stayed: only a move of the canvas changes the selection
    const bool isMoved = pageIndex != m_lastCurrentPageIndex;
    m_lastCurrentPageIndex = pageIndex;

    // The synchronized selection is reported at once: a slot may close the panel
    if (isMoved)
    {
        syncToCurrentPage(false);
    }
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    updateViewSelection();
}

void PDFAppThumbnailsPanel::syncToCurrentPage(bool force)
{
    QPointer<PDFAppThumbnailsPanel> self(this);
    PDFAppDocumentView* view = getView();
    if (!m_view || !m_model || !view || (!m_isSyncEnabled && !force))
    {
        return;
    }

    const PDFInteger page = view->getCurrentPageIndex();
    m_lastCurrentPageIndex = page;
    if (page < 0 || page >= m_model->rowCount())
    {
        return;
    }

    // A selection of more pages is kept (the user works with it), only the
    // current page is shown. One page chosen by the user and seen in the canvas is
    // kept too (the right page of a row of two pages is not the current page, the
    // left one is): the selection follows the canvas, when its page has left the
    // canvas. A page selected by the sync follows the current page.
    const std::vector<PDFInteger> selection = getSelectedPages();
    const bool isSelectionShown = selection.size() == 1 && selection.front() == m_userSelectedPage && view->isPageShown(selection.front());
    const QModelIndex index = m_model->index(int(isSelectionShown ? selection.front() : page));
    if (selection.size() <= 1 && !isSelectionShown)
    {
        m_userSelectedPage = -1;
        const bool wasSyncing = m_isSyncing;
        m_isSyncing = true;
        m_view->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
        m_isSyncing = wasSyncing;

        processSelectionChange();
        if (!self || PDFDeferredDeletion::isRetired(this) || !m_view)
        {
            return;
        }
    }

    if (m_isSyncEnabled)
    {
        m_view->scrollTo(index, QAbstractItemView::EnsureVisible);
    }
    updateShownSelectedPage();
}

void PDFAppThumbnailsPanel::onCanvasViewChanged()
{
    // The selected page has left the canvas also without a change of the current page
    // (the canvas scrolled up: the page below the current page leaves at the bottom),
    // the selection follows the canvas. Only a page, which was seen - a page selected
    // outside of the canvas (the right button) stays until the current page changes.
    // The view emits viewChanged at every scroll and zoom: one search of the shown
    // pages, no list of a selection of more pages (Select all of 2000 pages)
    PDFAppDocumentView* view = getView();
    if (!view || !m_isSyncEnabled || m_userSelectedPage < 0)
    {
        m_shownSelectedPage = -1;
        return;
    }

    const PDFInteger selectedPage = getSingleSelectedPage() == m_userSelectedPage ? m_userSelectedPage : -1;
    const bool isShown = selectedPage >= 0 && view->isPageShown(selectedPage);
    if (!isShown && selectedPage >= 0 && selectedPage == m_shownSelectedPage && view->getCurrentPageIndex() >= 0)
    {
        // The synchronized selection is reported at once: a slot may delete the panel
        syncToCurrentPage(false);
        return;
    }
    m_shownSelectedPage = isShown ? selectedPage : -1;
}

void PDFAppThumbnailsPanel::updateShownSelectedPage()
{
    PDFAppDocumentView* view = getView();
    const PDFInteger selectedPage = m_userSelectedPage >= 0 && getSingleSelectedPage() == m_userSelectedPage ? m_userSelectedPage : -1;
    const bool isShown = view && selectedPage >= 0 && view->isPageShown(selectedPage);
    m_shownSelectedPage = isShown ? selectedPage : -1;
}

PDFInteger PDFAppThumbnailsPanel::getSingleSelectedPage() const
{
    if (!m_view || !m_view->selectionModel())
    {
        return -1;
    }

    // One range of one row (the usual selection) without the list of the indices;
    // other ranges are counted by getSelectedPages (they may overlap)
    const QItemSelection selection = m_view->selectionModel()->selection();
    if (selection.size() == 1)
    {
        const QItemSelectionRange& range = selection.front();
        return range.isValid() && range.top() == range.bottom() ? PDFInteger(range.top()) : -1;
    }
    if (selection.isEmpty())
    {
        return -1;
    }

    const std::vector<PDFInteger> pages = getSelectedPages();
    return pages.size() == 1 ? pages.front() : -1;
}

void PDFAppThumbnailsPanel::onViewClicked(const QModelIndex& index)
{
    // A click without a modifier goes to the page also, when it is selected already;
    // Ctrl + click, which leaves another page selected, goes nowhere
    const std::vector<PDFInteger> selection = getSelectedPages();
    if (index.isValid() && selection.size() == 1 && selection.front() == index.row() && m_view && !m_view->isContextClick())
    {
        scheduleGoToPage(index.row());
    }
}

void PDFAppThumbnailsPanel::onViewActivated(const QModelIndex& index)
{
    if (index.isValid() && m_view && !m_view->isContextClick())
    {
        scheduleGoToPage(index.row());
    }
}

void PDFAppThumbnailsPanel::scheduleGoToPage(PDFInteger pageIndex)
{
    // The signals of QAbstractItemView: the view of the document moves from the
    // event loop (Qt uses the list view after its signals)
    const bool isQueued = m_pendingPageIndex >= 0;
    m_pendingPageIndex = pageIndex;
    if (!isQueued)
    {
        QMetaObject::invokeMethod(this, &PDFAppThumbnailsPanel::onGoToPageQueued, Qt::QueuedConnection);
    }
}

void PDFAppThumbnailsPanel::onGoToPageQueued()
{
    const PDFInteger pageIndex = m_pendingPageIndex;
    m_pendingPageIndex = -1;
    PDFAppDocumentView* view = getView();
    if (view && pageIndex >= 0)
    {
        view->goToPage(pageIndex);
    }
}

void PDFAppThumbnailsPanel::updateViewSelection()
{
    // The view reports the selected pages (Rotate, Print - O9) only for a real
    // selection: more pages, or one page other than the current one
    PDFAppDocumentView* view = getView();
    if (!view)
    {
        return;
    }

    std::vector<PDFInteger> pages = getSelectedPages();
    const PDFInteger chosenPage = pages.size() == 1 && pages.front() == m_userSelectedPage ? m_userSelectedPage : -1;
    if (pages.size() == 1 && pages.front() == view->getCurrentPageIndex())
    {
        pages.clear();
    }
    view->setSelectedPages(std::move(pages), chosenPage);
}

void PDFAppThumbnailsPanel::onSelectionChanged()
{
    // The signal of the selection model of Qt: the application reacts from the
    // event loop (its signals and the view may delete the tab - Qt does not
    // survive the deletion of its view inside of its own signal)
    if (!m_isSyncing)
    {
        // A page selected by the right button is the page of the context menu: the
        // canvas stays (the user may rotate a page, which he does not read)
        m_isUserSelectionPending = !m_view || !m_view->isContextClick();

        // A click, the keys or the right button: the one page is chosen by the user
        // (known at once - the sync may run before the queued change)
        m_userSelectedPage = getSingleSelectedPage();
    }
    if (!m_isSelectionChangePending)
    {
        m_isSelectionChangePending = true;
        QMetaObject::invokeMethod(this, &PDFAppThumbnailsPanel::onSelectionChangeQueued, Qt::QueuedConnection);
    }
}

void PDFAppThumbnailsPanel::onSelectionChangeQueued()
{
    processSelectionChange();
}

bool PDFAppThumbnailsPanel::processSelectionChange()
{
    QPointer<PDFAppThumbnailsPanel> self(this);
    if (!m_isSelectionChangePending)
    {
        return false;
    }

    const bool isUserSelection = m_isUserSelectionPending;
    m_isSelectionChangePending = false;
    m_isUserSelectionPending = false;

    Q_EMIT titleChanged();
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return true;
    }
    updateViewSelection();
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return true;
    }
    updateShownSelectedPage();
    if (!isUserSelection)
    {
        return true;
    }

    // One selected page (a click, the keyboard) is shown in the canvas
    const std::vector<PDFInteger> pages = getSelectedPages();
    PDFAppDocumentView* view = getView();
    if (view && pages.size() == 1 && view->getCurrentPageIndex() != pages.front())
    {
        view->goToPage(pages.front());
    }
    return true;
}

QMenu* PDFAppThumbnailsPanel::createContextMenu()
{
    // Context menu / Thumbnails 266:12848
    QMenu* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("thumbnailsContextMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);

    PDFAppDocumentTab* tab = PDFAppPanelWidgets::findDocumentTab(this);
    PDFAppDocument* document = getDocument();
    m_contextPages = getSelectedPages();
    m_contextPageReferences.clear();
    const PDFDocumentPointer shownDocument = document && document->isReady() ? document->getDocument() : PDFDocumentPointer();
    const PDFCatalog* catalog = shownDocument ? shownDocument->getCatalog() : nullptr;
    for (const PDFInteger pageIndex : m_contextPages)
    {
        if (catalog && pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount())
        {
            m_contextPageReferences.push_back(catalog->getPage(size_t(pageIndex))->getPageReference());
        }
    }
    const bool hasSelection = !m_contextPageReferences.empty();
    const bool isLocked = document && !document->isEditable();

    QAction* rotateLeft = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("rotate-ccw")), tr("Rotate Left"));
    rotateLeft->setObjectName(QStringLiteral("rotateLeft"));
    rotateLeft->setEnabled(hasSelection && tab && tab->isCommandEnabled(PDFAppCommands::rotatePagesLeft()));
    connect(rotateLeft, &QAction::triggered, this, &PDFAppThumbnailsPanel::onRotateLeft);

    QAction* rotateRight = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("rotate-cw")), tr("Rotate Right"));
    rotateRight->setObjectName(QStringLiteral("rotateRight"));
    rotateRight->setEnabled(hasSelection && tab && tab->isCommandEnabled(PDFAppCommands::rotatePagesRight()));
    connect(rotateRight, &QAction::triggered, this, &PDFAppThumbnailsPanel::onRotateRight);

    menu->addSeparator();

    QAction* insertPages = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("file-plus")), tr("Insert Pages…"));
    insertPages->setObjectName(QStringLiteral("insertPages"));
    insertPages->setEnabled(document && document->isReady() && !isLocked);
    connect(insertPages, &QAction::triggered, this, &PDFAppThumbnailsPanel::onInsertPages);

    QAction* movePages = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("arrow-up-down")), tr("Move to…"));
    movePages->setObjectName(QStringLiteral("movePages"));
    movePages->setEnabled(hasSelection && !isLocked);
    connect(movePages, &QAction::triggered, this, &PDFAppThumbnailsPanel::onMovePages);

    menu->addSeparator();

    QAction* extractPages = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("copy")), tr("Extract to New Document"));
    extractPages->setObjectName(QStringLiteral("extractPages"));
    extractPages->setEnabled(hasSelection);
    connect(extractPages, &QAction::triggered, this, &PDFAppThumbnailsPanel::onExtractPages);

    QAction* removePages = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("trash")), tr("Remove Pages"));
    removePages->setObjectName(QStringLiteral("removePages"));
    removePages->setProperty(PDFWidgetStyleProperties::DESTRUCTIVE, true);
    removePages->setEnabled(hasSelection && !isLocked);
    connect(removePages, &QAction::triggered, this, &PDFAppThumbnailsPanel::onRemovePages);
    return menu;
}

void PDFAppThumbnailsPanel::onContextMenuRequested(const QPoint& globalPosition)
{
    QPointer<PDFAppThumbnailsPanel> self(this);
    if (!m_view || !m_model || m_model->rowCount() == 0)
    {
        return;
    }

    // A click on a page outside of the selection selects the page (the canvas stays)
    const QModelIndex index = m_view->indexAt(m_view->viewport()->mapFromGlobal(globalPosition));
    if (index.isValid() && !m_view->selectionModel()->isSelected(index))
    {
        m_userSelectedPage = index.row();
        selectPages({ PDFInteger(index.row()) });
    }
    else
    {
        // The selection of the press (Linux sends the menu before the event loop runs)
        processSelectionChange();
    }
    if (!self || PDFDeferredDeletion::isRetired(this) || !m_view)
    {
        // A slot of the selection has closed the panel: it shows no menu
        return;
    }

    QPoint position = globalPosition;
    if (!index.isValid() || !m_view->viewport()->rect().contains(m_view->viewport()->mapFromGlobal(globalPosition)))
    {
        // The keyboard: the menu is placed at the current page
        const QModelIndex current = m_view->currentIndex();
        const QRect rect = current.isValid() ? m_view->visualRect(current) : QRect();
        position = m_view->viewport()->mapToGlobal(rect.isValid() ? rect.center() : QPoint(0, 0));
    }

    QMenu* menu = createContextMenu();
    menu->popup(position);
}

void PDFAppThumbnailsPanel::onRotateLeft()
{
    rotateContextPages(false);
}

void PDFAppThumbnailsPanel::onRotateRight()
{
    rotateContextPages(true);
}

std::vector<PDFInteger> PDFAppThumbnailsPanel::getCurrentContextPages() const
{
    std::vector<PDFInteger> pages;
    const PDFAppDocument* document = getDocument();
    const PDFDocumentPointer current = document && document->isReady() ? document->getDocument() : PDFDocumentPointer();
    if (!current)
    {
        return pages;
    }

    const PDFCatalog* catalog = current->getCatalog();
    const size_t pageCount = catalog->getPageCount();
    for (size_t i = 0; i < m_contextPageReferences.size(); ++i)
    {
        // The page is at its index, unless the pages before it have changed
        const PDFObjectReference reference = m_contextPageReferences[i];
        const PDFInteger oldIndex = i < m_contextPages.size() ? m_contextPages[i] : -1;
        size_t index = PDFCatalog::INVALID_PAGE_INDEX;
        if (oldIndex >= 0 && size_t(oldIndex) < pageCount && catalog->getPage(size_t(oldIndex))->getPageReference() == reference)
        {
            index = size_t(oldIndex);
        }
        else
        {
            index = catalog->getPageIndexFromPageReference(reference);
        }

        if (index != PDFCatalog::INVALID_PAGE_INDEX)
        {
            pages.push_back(PDFInteger(index));
        }
    }
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    return pages;
}

void PDFAppThumbnailsPanel::rotateContextPages(bool isRight)
{
    // Exactly the pages, for which the menu was opened (the selection may follow
    // the canvas meanwhile, the document may have a new version with other pages);
    // the command decides, if the document can be changed
    const QString commandId = isRight ? PDFAppCommands::rotatePagesRight() : PDFAppCommands::rotatePagesLeft();
    PDFAppDocumentTab* tab = PDFAppPanelWidgets::findDocumentTab(this);
    PDFAppDocumentPanelCommandHandler* handler = tab ? qobject_cast<PDFAppDocumentPanelCommandHandler*>(tab->findHandler(commandId)) : nullptr;
    const std::vector<PDFInteger> pages = getCurrentContextPages();
    if (handler && !pages.empty() && handler->isEnabled(commandId))
    {
        handler->rotatePages(pages, isRight);
    }
}

void PDFAppThumbnailsPanel::openTool(const QString& toolId)
{
    // An action of the context menu (QMenu::triggered): the navigation may ask (a tool with unsaved work waits for
    // the answer of its question) and anything may be deleted meanwhile, also the menu, which Qt reads after the
    // signal - the navigation is queued (CLAUDE.md, RESCCODE L12); the last request wins
    m_pendingToolId = toolId;
    QMetaObject::invokeMethod(this, &PDFAppThumbnailsPanel::openPendingTool, Qt::QueuedConnection);
}

void PDFAppThumbnailsPanel::openPendingTool()
{
    const QString toolId = m_pendingToolId;
    m_pendingToolId.clear();
    PDFAppDocument* document = getDocument();
    if (!toolId.isEmpty() && document && PDFDocumentToolCatalog::findTool(toolId))
    {
        PDFAppPanelWidgets::navigate(this, PDFAppRoutes::documentTool(document->getId(), toolId));
    }
}

void PDFAppThumbnailsPanel::onInsertPages()
{
    openTool(QStringLiteral("pages.insert"));
}

void PDFAppThumbnailsPanel::onMovePages()
{
    openTool(QStringLiteral("pages.manage"));
}

void PDFAppThumbnailsPanel::onExtractPages()
{
    openTool(QStringLiteral("pages.extract"));
}

void PDFAppThumbnailsPanel::onRemovePages()
{
    openTool(QStringLiteral("pages.remove"));
}

void PDFAppThumbnailsPanel::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::DevicePixelRatioChange)
    {
        // Another screen: the pictures are drawn for its pixels
        updatePictureSize();
    }
    else if (event->type() == QEvent::LanguageChange)
    {
        if (m_sizeSlider)
        {
            m_sizeSlider->setToolTip(tr("Thumbnail size"));
            m_sizeSlider->setAccessibleName(tr("Thumbnail size"));
        }
        if (m_syncButton)
        {
            m_syncButton->setToolTip(tr("Follow the current page"));
            m_syncButton->setAccessibleName(tr("Follow the current page"));
        }
        Q_EMIT titleChanged();
    }
}

QString PDFAppThumbnailsPanelFactory::getId() const
{
    return PDFAppDocumentPanelIds::thumbnails();
}

int PDFAppThumbnailsPanelFactory::getOrder() const
{
    return 20;
}

QString PDFAppThumbnailsPanelFactory::getTitle() const
{
    return PDFAppThumbnailsPanel::tr("Thumbnails");
}

QString PDFAppThumbnailsPanelFactory::getIconName() const
{
    return QStringLiteral("pages");
}

PDFAppDocumentPanel* PDFAppThumbnailsPanelFactory::createPanel(QWidget* parent) const
{
    return new PDFAppThumbnailsPanel(parent);
}

}   // namespace pdf

#include "moc_pdfappdocumentpanels_thumbnails.cpp"
