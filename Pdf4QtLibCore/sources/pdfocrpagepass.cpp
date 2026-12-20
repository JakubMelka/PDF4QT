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

#include "pdfocrpagepass.h"
#include "pdfcatalog.h"
#include "pdfexception.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrengine.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrrunplanner.h"
#include "pdfocrtask.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfpage.h"

#include <QCryptographicHash>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace pdf
{

/// One page of a work of the pass: what to compute
struct PDFOCRPagePassTask
{
    PDFInteger pageIndex = -1;
    bool analyze = false;       ///< Analysis, fingerprint, own layer, skew
    QSize thumbnailSize;        ///< Empty = no thumbnail
};

/// One page of a work of the pass: what was computed (plain data)
struct PDFOCRPagePassPage
{
    PDFInteger pageIndex = -1;
    bool isAnalyzed = false;
    PDFOCRPageAnalysis analysis;
    QByteArray fingerprint;
    PDFOCRError error;
    std::optional<double> skewAngle;
    std::optional<PDFOCRPageResult> ownLayer;
    bool hasThumbnail = false;
    QImage thumbnail;
    QSize thumbnailSize;
};

/// The result of one work of the pass
struct PDFOCRPagePassBatch
{
    quint64 revision = 0;
    std::vector<PDFOCRPagePassPage> pages;
};

/// Helpers of the page pass
class PDFOCRPagePassHelper
{
public:
    PDFOCRPagePassHelper() = delete;

    /// The data a work of the pass captures (shared by the copies of the work). Made in the GUI
    /// thread, where the live works are counted up; the count drops when the data die - after the
    /// work returned (the runner drops the work in its thread), or when the pool drops a task, which
    /// never ran. The environment goes before the count drops.
    class LiveWork
    {
    public:
        explicit LiveWork(std::shared_ptr<std::atomic<int>> counter, PDFOCRRevisionEnvironmentPointer environment) :
            m_environment(std::move(environment)),
            m_counter(std::move(counter))
        {
            m_counter->fetch_add(1, std::memory_order_acq_rel);
        }

        ~LiveWork()
        {
            m_environment.reset();
            m_counter->fetch_sub(1, std::memory_order_acq_rel);
        }

        LiveWork(const LiveWork&) = delete;
        LiveWork& operator=(const LiveWork&) = delete;

        const PDFOCRRevisionEnvironment* getEnvironment() const { return m_environment.get(); }

    private:
        PDFOCRRevisionEnvironmentPointer m_environment;
        std::shared_ptr<std::atomic<int>> m_counter;
    };

    /// The work of one page (any thread): every step asks the control first
    static void processPage(const PDFOCRRevisionEnvironment* environment, const PDFOCRPagePassTask& task, PDFOCRPagePassPage& page, const PDFOperationControl* control)
    {
        page.pageIndex = task.pageIndex;
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return;
        }

        // The cache shrinks between the pages, not under one
        PDFOCRFontCacheGuard fontCacheGuard(environment);
        const PDFOCRPagePreparer preparer = environment->createPreparer();
        const PDFDocument* document = environment->getDocument();

        if (task.analyze)
        {
            try
            {
                page.analysis = preparer.analyze(task.pageIndex, control);
                page.fingerprint = PDFOCRPagePreparer::computePageFingerprint(document, task.pageIndex, std::set<PDFObjectReference>(), control);
            }
            catch (const PDFException& exception)
            {
                // Delivered as analyzed with the error: the page is not visited again
                page.analysis = PDFOCRPageAnalysis();
                page.fingerprint.clear();
                page.error = PDFOCRError::create(PDFOCRErrorCode::Unknown, exception.getMessage(), PDFTranslationContext::tr("Analysis"));
            }
            page.isAnalyzed = true;

            // The own layer is offered for corrections without a new recognition (PG05): bound to
            // this content of the page and valid, a damaged layer is not offered
            if (!page.error && page.analysis.hasOwnOCRLayer && !PDFOperationControl::isOperationCanceled(control))
            {
                try
                {
                    PDFOCRTextLayerWriter::LayerInfo layerInfo;
                    std::optional<PDFOCRPageResult> layer = PDFOCRTextLayerWriter::readLayer(document, task.pageIndex, &layerInfo);
                    if (layer && layerInfo.fingerprintMatches && PDFOCRValidator::validate(*layer).isEmpty())
                    {
                        layer->analysis = page.analysis;
                        page.ownLayer = std::move(*layer);
                    }
                }
                catch (const PDFException&)
                {
                    // A damaged layer: the page is offered for a new recognition
                }
            }

            // The skew of a scan (frame convert-ocr-skewed)
            if (!page.error && page.analysis.contentClass == PDFOCRPageContentClass::Image && !PDFOperationControl::isOperationCanceled(control))
            {
                PDFOCRPagePreparer::RasterResult raster = preparer.rasterize(task.pageIndex, PDFOCRPagePass::SKEW_DPI, { }, PDFOCRPagePass::SKEW_MAXIMUM_PIXELS, control);
                if (!raster.error && !raster.image.isNull())
                {
                    double confidence = 0.0;
                    const double angle = PDFOCRPagePreparer::estimateSkewAngle(raster.image, &confidence, control);
                    if (std::isfinite(angle) && confidence >= PDFOCRPagePass::SKEW_MINIMUM_CONFIDENCE)
                    {
                        page.skewAngle = angle;
                    }
                }
            }
        }

        if (!task.thumbnailSize.isEmpty() && !PDFOperationControl::isOperationCanceled(control))
        {
            const PDFPage* pdfPage = document->getCatalog()->getPage(size_t(task.pageIndex));
            if (pdfPage)
            {
                const double userUnit = pdfPage->getUserUnit() > 0.0 && std::isfinite(pdfPage->getUserUnit()) ? pdfPage->getUserUnit() : 1.0;
                const QSizeF sizeInInches = pdfPage->getRotatedCropBox().size() * (PDF_POINT_TO_INCH * userUnit);
                if (sizeInInches.width() > 0.0 && sizeInInches.height() > 0.0)
                {
                    // The page fits into the asked size; at most 72 DPI
                    const double dpi = qBound(1.0, qMin(task.thumbnailSize.width() / sizeInInches.width(), task.thumbnailSize.height() / sizeInInches.height()), 72.0);
                    const qint64 maximumPixels = qint64(task.thumbnailSize.width()) * qint64(task.thumbnailSize.height());
                    PDFOCRPagePreparer::RasterResult raster = preparer.rasterize(task.pageIndex, dpi, { }, maximumPixels, control);
                    if (!raster.error)
                    {
                        page.thumbnail = std::move(raster.image);
                    }
                }
            }
            page.hasThumbnail = true;
            page.thumbnailSize = task.thumbnailSize;
        }
    }

    /// The digest of PDFOCRPagePreparer::computeDocumentFingerprint from the fingerprints of all
    /// pages: empty, when a page has none
    static QByteArray computeDocumentFingerprint(const std::map<PDFInteger, QByteArray>& fingerprints, PDFInteger pageCount)
    {
        if (pageCount < 0 || fingerprints.size() != size_t(pageCount))
        {
            return QByteArray();
        }

        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(QByteArrayLiteral("PDF4QT-OCR-DOCUMENT-FINGERPRINT-1"));
        hash.addData(QByteArray::number(qint64(pageCount)));
        PDFInteger expectedPage = 0;
        for (const auto& [pageIndex, fingerprint] : fingerprints)
        {
            if (pageIndex != expectedPage || fingerprint.isEmpty())
            {
                return QByteArray();
            }
            hash.addData(fingerprint);
            ++expectedPage;
        }
        return hash.result();
    }
};

PDFOCRPagePass::PDFOCRPagePass(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_liveWorks(std::make_shared<std::atomic<int>>(0))
{
    m_runner = new PDFOCRTaskRunner(this);
    m_waitTimer = new QTimer(this);
    m_waitTimer->setInterval(WAIT_INTERVAL);

    connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRPagePass::onWorkFinished);
    connect(m_waitTimer, &QTimer::timeout, this, &PDFOCRPagePass::onWaitTimeout);
    if (m_state)
    {
        connect(m_state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRPagePass::onRevisionChanged);
    }
}

PDFOCRPagePass::~PDFOCRPagePass() = default;

PDFOCRPartOutcome PDFOCRPagePass::start()
{
    if (!m_state || !m_state->getEnvironment())
    {
        return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("The tool has no document."));
    }

    m_isFollowing = true;
    if (getVisitedPages() >= m_state->getPageCount())
    {
        // Every page of the held revision has been visited: its pass has finished already
        m_isPassRunning = false;
        return PDFOCRPartOutcome::done();
    }

    if (!m_isPassRunning)
    {
        m_isPassRunning = true;
        m_anchor = m_visiblePages.empty() ? 0 : m_visiblePages.front();
        m_distance = 0;
    }
    scheduleWork();
    return PDFOCRPartOutcome::done();
}

void PDFOCRPagePass::cancel()
{
    m_runner->cancel();
    m_workPages.clear();
    m_workRevision = 0;
    m_isPassRunning = false;
    m_waitTimer->stop();
}

bool PDFOCRPagePass::isRunning() const
{
    return m_isPassRunning;
}

PDFInteger PDFOCRPagePass::getVisitedPages() const
{
    return m_state ? PDFInteger(m_state->getPageAnalyses().size()) : 0;
}

int PDFOCRPagePass::getLiveWorks() const
{
    return m_liveWorks->load(std::memory_order_acquire);
}

void PDFOCRPagePass::requestDocumentFingerprint()
{
    if (!m_state || !m_state->getEnvironment())
    {
        return;
    }

    m_isDocumentFingerprintRequested = true;
    if (!m_state->getDocumentFingerprint().isEmpty())
    {
        Q_EMIT documentFingerprintReady();
        return;
    }

    if (updateDocumentFingerprint())
    {
        Q_EMIT documentFingerprintReady();
        return;
    }

    // The fingerprints of the pages come from the pass
    if (!m_isPassRunning)
    {
        start();
    }
}

void PDFOCRPagePass::setVisiblePages(const std::vector<PDFInteger>& pages, QSize thumbnailSize)
{
    // Bounded: the pages of the document, at most MAXIMUM_THUMBNAILS of them
    const PDFInteger pageCount = m_state ? m_state->getPageCount() : 0;
    m_visiblePages.clear();
    for (const PDFInteger pageIndex : pages)
    {
        if (int(m_visiblePages.size()) >= MAXIMUM_THUMBNAILS)
        {
            break;
        }
        if (pageIndex >= 0 && pageIndex < pageCount && std::find(m_visiblePages.cbegin(), m_visiblePages.cend(), pageIndex) == m_visiblePages.cend())
        {
            m_visiblePages.push_back(pageIndex);
        }
    }

    m_thumbnailSize = thumbnailSize.isValid() ? thumbnailSize.boundedTo(QSize(MAXIMUM_THUMBNAIL_SIDE, MAXIMUM_THUMBNAIL_SIDE)) : QSize();
    if (m_thumbnailSize.isEmpty())
    {
        m_thumbnailSize = QSize();
    }

    for (const PDFInteger pageIndex : m_visiblePages)
    {
        auto it = m_thumbnails.find(pageIndex);
        if (it != m_thumbnails.end())
        {
            it->second.useStamp = ++m_useStamp;
        }
    }

    scheduleWork();
}

QImage PDFOCRPagePass::getThumbnail(PDFInteger pageIndex) const
{
    auto it = m_thumbnails.find(pageIndex);
    return it != m_thumbnails.end() ? it->second.image : QImage();
}

PDFOCRPageFacts PDFOCRPagePass::getPageFacts(PDFInteger pageIndex) const
{
    return getPageFacts(pageIndex, true);
}

PDFOCRPageFacts PDFOCRPagePass::getPageFacts(PDFInteger pageIndex, bool isReviewCounted) const
{
    // One page: constant in the page count (the records of the page, its words for the counts)
    PDFOCRPageFacts facts;
    facts.pageIndex = pageIndex;
    if (!m_state)
    {
        return facts;
    }

    const PDFOCRSession* session = m_state->getSession();
    const PDFOCRRevisionEnvironmentPointer& environment = m_state->getEnvironment();
    if (environment && pageIndex >= 0 && pageIndex < m_state->getPageCount())
    {
        const QString label = PDFOCRPagePreparer::getPageLabel(environment->getDocument(), pageIndex);
        if (label != QString::number(pageIndex + 1))
        {
            facts.pageLabel = label;
        }
    }

    const PDFOCRPageAnalysis* analysis = m_state->getPageAnalysis(pageIndex);
    if (analysis)
    {
        facts.isAnalyzed = true;
        facts.contentClass = analysis->contentClass;
        facts.hasOwnLayer = analysis->hasOwnOCRLayer;
    }

    facts.match = m_state->getResultMatch(pageIndex);

    if (std::optional<PDFOCRPageOverride> pageOverride = session->getPageOverride(pageIndex))
    {
        facts.hasOwnSettings = true;
        facts.hasPerspective = pageOverride->perspective.has_value();
    }

    const PDFOCRPageResult* result = session->getPage(pageIndex);
    if (result)
    {
        facts.state = result->state;
        facts.hasResult = result->hasResult();
        facts.isReviewOnly = result->reviewOnly;
        facts.regionCount = int(result->regions.size());
        if (result->hasResult() || result->state == PDFOCRPageState::Stale)
        {
            facts.wordCount = result->getWordCount();
            facts.reviewWordCount = isReviewCounted ? int(session->getReviewWords(pageIndex).size()) : 0;
            facts.isCorrected = session->hasManualCorrections(pageIndex);

            // Inclusive regions of a recognized page without a word (EDIT-11): bounded by the
            // regions and the blocks of the page
            std::set<int> regionsWithText;
            for (const PDFOCRBlock& block : result->blocks)
            {
                const bool hasWord = std::any_of(block.lines.cbegin(), block.lines.cend(), [](const PDFOCRLine& line) { return !line.words.empty(); });
                if (hasWord)
                {
                    regionsWithText.insert(block.regionId);
                }
            }
            for (const PDFOCRRegion& region : result->regions)
            {
                if (region.type == PDFOCRRegionType::Recognize && regionsWithText.count(region.id) == 0)
                {
                    ++facts.regionsWithoutText;
                }
            }
        }

        // "No text was found, although the page is not empty" (D 2385)
        facts.isEmptyResultOfNonEmptyPage = result->state == PDFOCRPageState::NoText &&
                                            ((analysis && analysis->hasImages) || result->analysis.hasImages);

        if (result->state == PDFOCRPageState::Error || result->state == PDFOCRPageState::Canceled)
        {
            facts.error = result->error;
        }

        // The skew of the last recognition (its deskew step), a value (D10)
        if (result->orientation && result->orientation->deskewConfidence && std::isfinite(result->orientation->deskewAngle))
        {
            facts.skewAngle = result->orientation->deskewAngle;
        }
    }

    if (const PDFOCRPagePassData* data = m_state->getRevisionData<PDFOCRPagePassData>(m_state->getRevision()))
    {
        auto errorIt = data->errors.find(pageIndex);
        if (errorIt != data->errors.end() && !facts.error)
        {
            facts.error = errorIt->second;
        }

        auto skewIt = data->skewAngles.find(pageIndex);
        if (skewIt != data->skewAngles.end() && !facts.skewAngle)
        {
            facts.skewAngle = skewIt->second;
        }
    }

    return facts;
}

std::set<PDFInteger> PDFOCRPagePass::select(Selection selection) const
{
    // The rules of the old dialog (PG08); bounded by the analyses of the state or the records of
    // the session (the words of the pages for ToReview)
    std::set<PDFInteger> pages;
    if (!m_state)
    {
        return pages;
    }

    const PDFOCRSession* session = m_state->getSession();
    switch (selection)
    {
        case Selection::WithoutText:
            for (const auto& [pageIndex, analysis] : m_state->getPageAnalyses())
            {
                if (!analysis.hasOwnOCRLayer && (analysis.contentClass == PDFOCRPageContentClass::Image || analysis.contentClass == PDFOCRPageContentClass::Empty))
                {
                    pages.insert(pages.end(), pageIndex);
                }
            }
            break;

        case Selection::WithOwnLayer:
            for (const auto& [pageIndex, analysis] : m_state->getPageAnalyses())
            {
                if (analysis.hasOwnOCRLayer)
                {
                    pages.insert(pages.end(), pageIndex);
                }
            }
            break;

        case Selection::WithErrors:
            for (const PDFInteger pageIndex : session->getPages())
            {
                const PDFOCRPageResult* result = session->getPage(pageIndex);
                if (pageIndex >= 0 && pageIndex < m_state->getPageCount() && result &&
                    (result->state == PDFOCRPageState::Error || result->state == PDFOCRPageState::Canceled))
                {
                    pages.insert(pageIndex);
                }
            }
            break;

        case Selection::ToReview:
            for (const PDFInteger pageIndex : m_state->getResultPages())
            {
                if (!session->getReviewWords(pageIndex).empty())
                {
                    pages.insert(pages.end(), pageIndex);
                }
            }
            break;
    }

    return pages;
}

PDFOCRWorkEstimate PDFOCRPagePass::estimate(const std::set<PDFInteger>& pages) const
{
    // At the effective resolution of each page (its exception, the limits of the engine)
    PDFOCRWorkEstimate estimate;
    const PDFOCRRevisionEnvironmentPointer environment = m_state ? m_state->getEnvironment() : nullptr;
    if (!environment)
    {
        return estimate;
    }

    const PDFOCRSession* session = m_state->getSession();
    int maximumDimension = 0;
    if (std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(session->getConfiguration().engineId))
    {
        const QSize maximumImageSize = factory->getCapabilities().maximumImageSize;
        maximumDimension = maximumImageSize.isEmpty() ? 0 : qMin(maximumImageSize.width(), maximumImageSize.height());
    }

    const PDFCatalog* catalog = environment->getDocument()->getCatalog();
    double pixels = 0.0;
    for (const PDFInteger pageIndex : pages)
    {
        const PDFPage* page = pageIndex >= 0 && pageIndex < m_state->getPageCount() ? catalog->getPage(size_t(pageIndex)) : nullptr;
        if (!page)
        {
            continue;
        }

        const double requestedDpi = session->getEffectiveConfiguration(pageIndex).dpi;
        const QSizeF pageSize = page->getRotatedCropBox().size();
        const double dpi = PDFOCRRunPlanner::getLimitedDpi(pageSize, page->getUserUnit(), requestedDpi, PDFOCRPagePreparer::DefaultMaximumPixels, maximumDimension);
        if (dpi + 0.5 < requestedDpi)
        {
            ++estimate.tooLargePages;
        }

        const QSize size = PDFOCRPagePreparer::getRasterSize(page, dpi);
        const qint64 pagePixels = qint64(size.width()) * qint64(size.height());
        pixels += double(pagePixels);
        estimate.rasterBytes += pagePixels * 4;
    }
    estimate.megapixels = pixels / 1000000.0;
    return estimate;
}

void PDFOCRPagePass::onRevisionChanged()
{
    // The work of the old revision delivers nothing (its result is dropped); the thumbnails are
    // of the old pages
    m_runner->cancel();
    m_workPages.clear();
    m_workRevision = 0;
    m_thumbnails.clear();

    const PDFInteger pageCount = m_state->getPageCount();
    std::erase_if(m_visiblePages, [pageCount](PDFInteger pageIndex) { return pageIndex >= pageCount; });

    m_isPassRunning = m_isFollowing;
    m_anchor = m_visiblePages.empty() ? 0 : m_visiblePages.front();
    m_distance = 0;
    scheduleWork();
}

void PDFOCRPagePass::onWaitTimeout()
{
    if (getLiveWorks() == 0)
    {
        m_waitTimer->stop();
        scheduleWork();
    }
}

void PDFOCRPagePass::scheduleWork()
{
    // During a delivery a slot of the state may ask for work: the delivery schedules at its end
    if (!m_state || m_runner->isRunning() || m_isDelivering)
    {
        return;
    }

    const PDFOCRRevisionEnvironmentPointer environment = m_state->getEnvironment();
    if (!environment)
    {
        return;
    }

    // At most one work alive (R9a-16): a canceled one still runs, so the next one waits for it.
    // Checked before the tasks are chosen (the choice moves the cursor of the pass).
    if (getLiveWorks() > 0)
    {
        if (!m_waitTimer->isActive())
        {
            m_waitTimer->start();
        }
        return;
    }

    // The tasks: visible pages not analyzed, thumbnails of the visible pages, then the other
    // pages from the anchor outwards. At most BATCH_SIZE pages.
    std::vector<PDFOCRPagePassTask> tasks;
    auto findTask = [&tasks](PDFInteger pageIndex) -> PDFOCRPagePassTask*
    {
        auto it = std::find_if(tasks.begin(), tasks.end(), [pageIndex](const PDFOCRPagePassTask& task) { return task.pageIndex == pageIndex; });
        return it != tasks.end() ? &*it : nullptr;
    };

    if (m_isPassRunning)
    {
        for (const PDFInteger pageIndex : m_visiblePages)
        {
            if (int(tasks.size()) >= BATCH_SIZE)
            {
                break;
            }
            if (!m_state->getPageAnalysis(pageIndex))
            {
                PDFOCRPagePassTask task;
                task.pageIndex = pageIndex;
                task.analyze = true;
                tasks.push_back(task);
            }
        }
    }

    if (!m_thumbnailSize.isEmpty())
    {
        // The first visible pages, as many as the bytes of the cache hold (it never drops them)
        const size_t thumbnailPages = qMin(m_visiblePages.size(), size_t(getThumbnailPageLimit(m_thumbnailSize)));
        for (size_t i = 0; i < thumbnailPages; ++i)
        {
            const PDFInteger pageIndex = m_visiblePages[i];
            auto it = m_thumbnails.find(pageIndex);
            if (it != m_thumbnails.end() && it->second.size == m_thumbnailSize)
            {
                continue;
            }

            if (PDFOCRPagePassTask* task = findTask(pageIndex))
            {
                task->thumbnailSize = m_thumbnailSize;
            }
            else if (int(tasks.size()) < BATCH_SIZE)
            {
                PDFOCRPagePassTask newTask;
                newTask.pageIndex = pageIndex;
                newTask.thumbnailSize = m_thumbnailSize;
                tasks.push_back(newTask);
            }
        }
    }

    if (m_isPassRunning)
    {
        // The distance from the anchor only grows during a pass: linear in the pages per pass
        const PDFInteger pageCount = m_state->getPageCount();
        const PDFInteger maximumDistance = qMax(m_anchor, pageCount - 1 - m_anchor);
        while (int(tasks.size()) < BATCH_SIZE && m_distance <= maximumDistance)
        {
            bool isDistanceDone = true;
            const int candidateCount = m_distance == 0 ? 1 : 2;
            const PDFInteger candidates[2] = { m_anchor - m_distance, m_anchor + m_distance };
            for (int i = 0; i < candidateCount; ++i)
            {
                const PDFInteger pageIndex = candidates[i];
                if (pageIndex < 0 || pageIndex >= pageCount || m_state->getPageAnalysis(pageIndex))
                {
                    continue;
                }

                if (PDFOCRPagePassTask* existingTask = findTask(pageIndex))
                {
                    existingTask->analyze = true;
                }
                else if (int(tasks.size()) < BATCH_SIZE)
                {
                    PDFOCRPagePassTask newTask;
                    newTask.pageIndex = pageIndex;
                    newTask.analyze = true;
                    tasks.push_back(newTask);
                }
                else
                {
                    isDistanceDone = false;
                }
            }

            if (!isDistanceDone)
            {
                break;
            }
            ++m_distance;
        }
    }

    if (tasks.empty())
    {
        return;
    }

    m_workRevision = m_state->getRevision();
    m_workPages.clear();
    for (const PDFOCRPagePassTask& task : tasks)
    {
        m_workPages.push_back(task.pageIndex);
    }

    const quint64 revision = m_workRevision;

    // The work holds only its copies: the environment (counted as a live work until it dies), the
    // tasks, the revision
    std::shared_ptr<const PDFOCRPagePassHelper::LiveWork> live = std::make_shared<const PDFOCRPagePassHelper::LiveWork>(m_liveWorks, environment);
    m_runner->start([live, tasks, revision](PDFOCRTaskControl* control) -> std::any
    {
        const PDFOCRRevisionEnvironment* environment = live->getEnvironment();
        PDFOCRPagePassBatch batch;
        batch.revision = revision;
        batch.pages.resize(tasks.size());
        control->setTotal(qint64(tasks.size()));

        std::vector<size_t> indices(tasks.size());
        std::iota(indices.begin(), indices.end(), size_t(0));
        auto process = [&](size_t index)
        {
            PDFOCRPagePassHelper::processPage(environment, tasks[index], batch.pages[index], control);
            control->addDone();
        };
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, indices.cbegin(), indices.cend(), process);
        return batch;
    });
}

void PDFOCRPagePass::onWorkFinished(int generation)
{
    Q_UNUSED(generation);

    PDFOCRPagePassBatch batch;
    if (const PDFOCRPagePassBatch* result = m_runner->getResultOf<PDFOCRPagePassBatch>())
    {
        batch = *result;
    }
    else
    {
        // The work failed as a whole: its pages are delivered as analyzed with the error, so the
        // pass never repeats them
        batch.revision = m_workRevision;
        const PDFOCRError error = PDFOCRError::create(PDFOCRErrorCode::Unknown, m_runner->getErrorText(), PDFTranslationContext::tr("Analysis"));
        for (const PDFInteger pageIndex : m_workPages)
        {
            PDFOCRPagePassPage page;
            page.pageIndex = pageIndex;
            page.isAnalyzed = m_state && !m_state->getPageAnalysis(pageIndex);
            page.error = error;
            batch.pages.push_back(std::move(page));
        }
    }
    m_workPages.clear();

    if (!m_state || !m_state->isCurrentRevision(batch.revision))
    {
        // Of another revision (refused by the state anyway)
        scheduleWork();
        return;
    }

    const quint64 revision = batch.revision;
    QPointer<PDFOCRPagePass> self(this);

    // Into the state (its signals run slots: after each one this and the revision are checked;
    // a slot, which asks for work, gets it after the delivery). The pages in the order of the
    // batch: the visible first, then by the distance.
    std::vector<PDFInteger> readyPages;
    std::vector<PDFInteger> thumbnailPages;
    m_isDelivering = true;
    for (const PDFOCRPagePassPage& page : batch.pages)
    {
        if (!self)
        {
            return;
        }
        if (!m_state->isCurrentRevision(revision))
        {
            m_isDelivering = false;
            scheduleWork();
            return;
        }

        if (page.hasThumbnail)
        {
            Thumbnail& thumbnail = m_thumbnails[page.pageIndex];
            thumbnail.image = page.thumbnail;
            thumbnail.size = page.thumbnailSize;
            thumbnail.useStamp = ++m_useStamp;
            thumbnailPages.push_back(page.pageIndex);
        }

        if (!page.isAnalyzed)
        {
            continue;
        }

        if (PDFOCRPagePassData* data = m_state->getRevisionData<PDFOCRPagePassData>(revision))
        {
            if (page.error)
            {
                data->errors[page.pageIndex] = page.error;
            }
            if (page.skewAngle)
            {
                data->skewAngles[page.pageIndex] = *page.skewAngle;
            }
        }

        m_state->setPageAnalysis(revision, page.pageIndex, page.analysis);
        if (!self || !m_state->isCurrentRevision(revision))
        {
            continue;
        }

        m_state->setPageFingerprint(revision, page.pageIndex, page.fingerprint);
        if (!self || !m_state->isCurrentRevision(revision))
        {
            continue;
        }

        // The own layer becomes the result only when the session has none and the page is in no
        // job (PG05); reading it back is no work to save, and it is in the document
        if (page.ownLayer && !m_state->isPageInWork(page.pageIndex))
        {
            PDFOCRSession* session = m_state->getSession();
            const PDFOCRPageResult* existing = session->getPage(page.pageIndex);
            if (!existing || (!existing->hasResult() && existing->blocks.empty()))
            {
                const bool wasDirty = session->isDirty();
                const bool hadUnappliedResults = m_state->hasUnappliedResults();
                if (PDFOCRPagePassData* data = m_state->getRevisionData<PDFOCRPagePassData>(revision))
                {
                    data->loadedLayers.insert(page.pageIndex);
                }
                m_state->setPageResult(revision, *page.ownLayer);
                if (!self || !m_state->isCurrentRevision(revision))
                {
                    continue;
                }
                session->setDirty(wasDirty);
                if (!hadUnappliedResults)
                {
                    m_state->markResultsApplied();
                }

                // Stage O4: the record read back is whole in the document - also beside unapplied results of other
                // pages, which markResultsApplied must not cover (the unsaved work of PDFOCRDocumentState)
                m_state->markPageWritten(page.pageIndex);
            }
        }

        readyPages.push_back(page.pageIndex);
    }

    if (!self)
    {
        return;
    }
    m_isDelivering = false;
    if (!m_state->isCurrentRevision(revision))
    {
        scheduleWork();
        return;
    }

    trimThumbnails();

    // The end of the pass of the held revision
    bool isPassFinished = false;
    if (m_isPassRunning && getVisitedPages() >= m_state->getPageCount())
    {
        m_isPassRunning = false;
        isPassFinished = true;
    }

    bool isDocumentFingerprintReady = false;
    if (isPassFinished && m_state->getDocumentFingerprint().isEmpty() &&
        (m_state->getPageCount() <= DOCUMENT_FINGERPRINT_PAGES || m_isDocumentFingerprintRequested))
    {
        isDocumentFingerprintReady = updateDocumentFingerprint();
    }

    // The next work before the signals (state first, signals last)
    scheduleWork();

    for (const PDFInteger pageIndex : readyPages)
    {
        Q_EMIT pageReady(pageIndex);
        if (!self || !m_state->isCurrentRevision(revision))
        {
            return;
        }
    }

    for (const PDFInteger pageIndex : thumbnailPages)
    {
        Q_EMIT thumbnailReady(pageIndex);
        if (!self || !m_state->isCurrentRevision(revision))
        {
            return;
        }
    }

    if (isPassFinished)
    {
        Q_EMIT finished();
        if (!self || !m_state->isCurrentRevision(revision))
        {
            return;
        }
    }

    if (isDocumentFingerprintReady)
    {
        Q_EMIT documentFingerprintReady();
    }
}

bool PDFOCRPagePass::updateDocumentFingerprint()
{
    const QByteArray fingerprint = PDFOCRPagePassHelper::computeDocumentFingerprint(m_state->getPageFingerprints(), m_state->getPageCount());
    if (fingerprint.isEmpty())
    {
        return false;
    }

    m_isDocumentFingerprintRequested = false;
    return m_state->setDocumentFingerprint(m_state->getRevision(), fingerprint);
}

qint64 PDFOCRPagePass::getThumbnailBytes() const
{
    // Bounded by MAXIMUM_THUMBNAILS
    qint64 bytes = 0;
    for (const auto& [pageIndex, thumbnail] : m_thumbnails)
    {
        Q_UNUSED(pageIndex);
        bytes += qint64(thumbnail.image.sizeInBytes());
    }
    return bytes;
}

int PDFOCRPagePass::getThumbnailPageLimit(QSize thumbnailSize)
{
    if (thumbnailSize.isEmpty())
    {
        return MAXIMUM_THUMBNAILS;
    }

    const qint64 bytesPerThumbnail = qint64(thumbnailSize.width()) * qint64(thumbnailSize.height()) * 4;
    return int(qBound(qint64(1), MAXIMUM_THUMBNAIL_BYTES / bytesPerThumbnail, qint64(MAXIMUM_THUMBNAILS)));
}

void PDFOCRPagePass::trimThumbnails()
{
    // Bounded: at most a batch above the bounds, each removal one pass over the cache. The
    // thumbnails the pass keeps for the visible pages (the first getThumbnailPageLimit) go last.
    const auto keptEnd = m_visiblePages.cbegin() + ptrdiff_t(qMin(m_visiblePages.size(), size_t(getThumbnailPageLimit(m_thumbnailSize))));
    qint64 bytes = getThumbnailBytes();
    while (int(m_thumbnails.size()) > MAXIMUM_THUMBNAILS || (bytes > MAXIMUM_THUMBNAIL_BYTES && !m_thumbnails.empty()))
    {
        auto oldest = m_thumbnails.end();
        bool isOldestVisible = true;
        for (auto it = m_thumbnails.begin(); it != m_thumbnails.end(); ++it)
        {
            const bool isVisible = std::find(m_visiblePages.cbegin(), keptEnd, it->first) != keptEnd;
            if (oldest == m_thumbnails.end() ||
                (isOldestVisible && !isVisible) ||
                (isOldestVisible == isVisible && it->second.useStamp < oldest->second.useStamp))
            {
                oldest = it;
                isOldestVisible = isVisible;
            }
        }
        bytes -= qint64(oldest->second.image.sizeInBytes());
        m_thumbnails.erase(oldest);
    }
}

}   // namespace pdf

#include "moc_pdfocrpagepass.cpp"
