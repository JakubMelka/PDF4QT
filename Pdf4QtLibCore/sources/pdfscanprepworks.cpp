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

#include "pdfscanprepworks.h"
#include "pdfcatalog.h"
#include "pdfconstants.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrpagepreparer.h"
#include "pdfpage.h"

#include <QtMath>

#include <cmath>
#include <numeric>

namespace pdf
{

/// The cancellation of one page of the detection: the cancel of the runner or Stop
class PDFScanPreparationStopControl : public PDFOperationControl
{
public:
    PDFScanPreparationStopControl(const PDFOperationControl* control, const std::atomic<bool>* isStopped) :
        m_control(control),
        m_isStopped(isStopped)
    {

    }

    virtual bool isOperationCanceled() const override
    {
        return PDFOperationControl::isOperationCanceled(m_control) || m_isStopped->load(std::memory_order_acquire);
    }

private:
    const PDFOperationControl* m_control;
    const std::atomic<bool>* m_isStopped;
};

/// The parts of the works
class PDFScanPreparationWorksHelper
{
public:
    PDFScanPreparationWorksHelper() = delete;

    /// The factor of the raster of PDFOCRPagePreparer (its rule: a positive finite /UserUnit, else 1)
    static double getRasterUserUnit(const PDFPage* page)
    {
        const double userUnit = page->getUserUnit();
        return userUnit > 0.0 && std::isfinite(userUnit) ? userUnit : 1.0;
    }

    /// Analyzes one page; false = interrupted (the page is not delivered)
    static bool detectPage(const PDFOCRRevisionEnvironment* environment, PDFInteger pageIndex, const PDFOperationControl* control, PDFScanPreparationDetectedPage& detected);

    /// The values of the analysis in the visible points of the page (see detectPage)
    static void toVisiblePoints(PDFScanPreparation::PageAnalysis& analysis, double userUnit);

    /// The resolution at which the visible page fits into \p size; 0 when it cannot be computed
    static double getFittingDpi(const PDFPage* page, QSize size);
};

bool PDFScanPreparationWorksHelper::detectPage(const PDFOCRRevisionEnvironment* environment, PDFInteger pageIndex, const PDFOperationControl* control, PDFScanPreparationDetectedPage& detected)
{
    const PDFDocument* document = environment->getDocument();
    detected.pageIndex = pageIndex;
    const PDFPage* page = pageIndex >= 0 && size_t(pageIndex) < document->getCatalog()->getPageCount() ? document->getCatalog()->getPage(pageIndex) : nullptr;
    if (!page)
    {
        detected.isFailed = true;
        return true;
    }

    // A page with an invalid box or larger than the bound of the mask is not analyzed: the old
    // analysis would allocate its cells before anything could be dropped
    const QSizeF visibleSize = PDFScanPreparation::getVisibleSize(page);
    const qint64 maskCells = PDFScanPreparationWorks::getMaskCells(page);
    if (!visibleSize.isValid() || !std::isfinite(visibleSize.width()) || !std::isfinite(visibleSize.height()) || maskCells < 0 || maskCells > PDFScanPreparationWorks::MAXIMUM_MASK_CELLS)
    {
        detected.analysis.pageIndex = pageIndex;
        detected.analysis.visibleSize = visibleSize;
        detected.isFailed = true;
        if (maskCells > PDFScanPreparationWorks::MAXIMUM_MASK_CELLS)
        {
            detected.note = PDFScanPreparationSession::getTooLargeDetectionText();
        }
        return true;
    }

    const PDFOCRPagePreparer preparer = environment->createPreparer();
    PDFScanPreparation::PageAnalysis analysis = PDFScanPreparation::analyzePage(preparer, document, pageIndex, control);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        // Its values may be those of an interrupted analysis
        return false;
    }

    // analyzeImage makes the mask whenever the page was rendered and analyzed
    detected.isFailed = !analysis.isValid() || analysis.inkMask.isNull();
    if (!detected.isFailed)
    {
        // R13a-14 (c): the content rectangle and the mask of a page with a /UserUnit above 1 are dropped
        // (toVisiblePoints) - the page says why its automatic and same-size crop do nothing
        const double userUnit = getRasterUserUnit(page);
        if (userUnit > 1.0 && !qFuzzyCompare(userUnit, 1.0))
        {
            detected.note = PDFScanPreparationSession::getUserUnitDetectionText();
        }
        toVisiblePoints(analysis, getRasterUserUnit(page));
        if (analysis.inkMask.sizeInBytes() > PDFScanPreparationSession::MAXIMUM_MASK_BYTES)
        {
            analysis.inkMask = QImage();
        }
    }
    detected.analysis = std::move(analysis);
    return true;
}

void PDFScanPreparationWorksHelper::toVisiblePoints(PDFScanPreparation::PageAnalysis& analysis, double userUnit)
{
    if (qFuzzyCompare(userUnit, 1.0))
    {
        return;
    }

    // The raster of PDFOCRPagePreparer has the physical resolution (/UserUnit, ISO 32000-2 Table 31):
    // analyzeImage measures in physical points, the session works in the visible points of the
    // page. The skew and its confidence do not depend on the scale; the mask does (it is not kept),
    // the gutters are divided; the content rectangle was clipped by analyzeImage to the visible
    // size in physical points - right only when the physical page is not larger (userUnit < 1)
    const QRectF pageRect(QPointF(0, 0), analysis.visibleSize);
    analysis.inkMask = QImage();
    if (userUnit < 1.0 && !analysis.contentRect.isEmpty())
    {
        const QRectF scaled(analysis.contentRect.topLeft() / userUnit, analysis.contentRect.size() / userUnit);
        const bool isFinite = std::isfinite(scaled.x()) && std::isfinite(scaled.y()) && std::isfinite(scaled.width()) && std::isfinite(scaled.height());
        analysis.contentRect = isFinite ? scaled.intersected(pageRect) : QRectF();
    }
    else
    {
        analysis.contentRect = QRectF();
    }

    for (std::optional<PDFScanPreparation::GutterCandidate>* gutter : { &analysis.gutterSideBySide, &analysis.gutterOneAboveAnother })
    {
        if (gutter->has_value())
        {
            const double position = (*gutter)->position / userUnit;
            if (std::isfinite(position))
            {
                (*gutter)->position = position;
            }
            else
            {
                gutter->reset();
            }
        }
    }
}

double PDFScanPreparationWorksHelper::getFittingDpi(const PDFPage* page, QSize size)
{
    const double userUnit = getRasterUserUnit(page);
    const QSizeF sizeInInches = page->getRotatedCropBox().size() * (PDF_POINT_TO_INCH * userUnit);
    if (!std::isfinite(sizeInInches.width()) || !std::isfinite(sizeInInches.height()) || sizeInInches.width() <= 0.0 || sizeInInches.height() <= 0.0)
    {
        return 0.0;
    }

    // A tiny page is not rendered at an absurd resolution (the picture is small anyway)
    constexpr double MAXIMUM_DPI = 1200.0;
    const double dpi = qMin(double(size.width()) / sizeInInches.width(), double(size.height()) / sizeInInches.height());
    return std::isfinite(dpi) ? qMin(dpi, MAXIMUM_DPI) : 0.0;
}

qint64 PDFScanPreparationWorks::getMaskCells(const PDFPage* page)
{
    if (!page)
    {
        return -1;
    }

    // The mask of analyzeImage: the raster (physical inches at its resolution) scaled to MaskDpi
    const double userUnit = PDFScanPreparationWorksHelper::getRasterUserUnit(page);
    const QSizeF size = page->getRotatedCropBox().size();
    const double width = size.width() * PDF_POINT_TO_INCH * userUnit * PDFScanPreparation::MaskDpi;
    const double height = size.height() * PDF_POINT_TO_INCH * userUnit * PDFScanPreparation::MaskDpi;
    if (!std::isfinite(width) || !std::isfinite(height) || width <= 0.0 || height <= 0.0)
    {
        return -1;
    }

    // Compared as reals first: the product of two huge sides does not fit an integer
    const double cells = (std::floor(width) + 1.0) * (std::floor(height) + 1.0);
    return cells > double(MAXIMUM_MASK_CELLS) ? MAXIMUM_MASK_CELLS + 1 : qint64(cells);
}

PDFScanPreparationDetectionBatch PDFScanPreparationWorks::detect(const PDFOCRRevisionEnvironmentPointer& environment,
                                                                 const std::vector<PDFInteger>& pages,
                                                                 quint64 revision,
                                                                 const std::shared_ptr<PDFScanPreparationDetectionShared>& shared,
                                                                 PDFOCRTaskControl* control)
{
    PDFScanPreparationDetectionBatch batch;
    batch.revision = revision;
    if (!environment)
    {
        return batch;
    }

    control->setTotal(qint64(pages.size()));

    // The fonts of the pages stay in the cache while the work runs (PDFOCRFontCacheGuard)
    PDFOCRFontCacheGuard fontCacheGuard(environment.get());
    const PDFScanPreparationStopControl stopControl(control, &shared->isStopped);

    std::vector<PDFScanPreparationDetectedPage> detected(pages.size());
    std::vector<char> isDelivered(pages.size(), 0);
    std::vector<size_t> indices(pages.size());
    std::iota(indices.begin(), indices.end(), size_t(0));

    // Each page writes its own slot; the execution policy joins them before the results are read
    auto process = [&](size_t index)
    {
        if (stopControl.isOperationCanceled())
        {
            return;
        }

        if (PDFScanPreparationWorksHelper::detectPage(environment.get(), pages[index], &stopControl, detected[index]))
        {
            isDelivered[index] = 1;
            if (detected[index].isFailed)
            {
                shared->failedPages.fetch_add(1, std::memory_order_relaxed);
            }
            control->addDone();
        }
    };
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, indices.cbegin(), indices.cend(), process);

    for (size_t i = 0; i < detected.size(); ++i)
    {
        if (isDelivered[i])
        {
            batch.pages.push_back(std::move(detected[i]));
        }
    }
    return batch;
}

PDFScanPreparationPreview PDFScanPreparationWorks::renderPreview(const PDFOCRRevisionEnvironmentPointer& environment,
                                                                 const PDFScanPreparationPreviewRequest& request,
                                                                 const PDFOperationControl* control)
{
    PDFScanPreparationPreview preview;
    preview.revision = request.revision;
    preview.generation = request.generation;
    preview.pageIndex = request.pageIndex;
    preview.firstOutputPage = request.firstOutputPage;

    if (!environment || request.maximumSize.width() <= 0 || request.maximumSize.height() <= 0)
    {
        preview.outcome = PDFOCRPartOutcome::failed(PDFTranslationContext::tr("The preview cannot be rendered."));
        return preview;
    }

    // The really prepared document: the plan changes only the page of the preview (made here, off
    // the thread - linear in the pages)
    const PDFDocument* document = environment->getDocument();
    const PDFInteger sourcePageCount = PDFInteger(document->getCatalog()->getPageCount());
    if (request.pageIndex < 0 || request.pageIndex >= sourcePageCount || request.outputs.empty() || int(request.outputs.size()) > PDFScanPreparationToolPlan::MAXIMUM_OUTPUTS_PER_PAGE)
    {
        preview.outcome = PDFOCRPartOutcome::failed(PDFTranslationContext::tr("The preview cannot be rendered."));
        return preview;
    }

    PDFScanPreparation::Plan plan = PDFScanPreparation::createIdentityPlan(document);
    plan.pages.erase(plan.pages.begin() + request.pageIndex);
    plan.pages.insert(plan.pages.begin() + request.pageIndex, request.outputs.cbegin(), request.outputs.cend());
    plan.layerActions[request.pageIndex] = request.layerAction;

    const PDFScanPreparation::Result result = PDFScanPreparation::apply(document, plan, control);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        preview.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
        return preview;
    }
    if (!result.isSuccess())
    {
        preview.outcome = PDFOCRPartOutcome::failed(result.errorMessage);
        return preview;
    }

    // Nothing changed (the page stays as it is): its own picture. A changed page has its output pages
    // where it was, the pages before it are not changed.
    PDFOCRRevisionEnvironmentPointer previewEnvironment = environment;
    int outputCount = 1;
    if (result.document)
    {
        outputCount = int(qBound(PDFInteger(1), PDFInteger(result.pageCount) - (sourcePageCount - 1), PDFInteger(PDFScanPreparationToolPlan::MAXIMUM_OUTPUTS_PER_PAGE)));

        // An own environment of the prepared document: its own caches, the layers of the view
        // (read from the immutable activity of the revision), the generic color management
        PDFOCRRevisionSettings settings;
        settings.document = result.document;
        settings.optionalContentStates = environment->getOptionalContentActivity()->getStates();
        settings.meshQualitySettings = *environment->getMeshQualitySettings();
        settings.rendererEngine = environment->getRendererEngine();
        previewEnvironment = PDFOCRRevisionEnvironment::create(settings);
    }

    if (!previewEnvironment)
    {
        preview.outcome = PDFOCRPartOutcome::failed(PDFTranslationContext::tr("The preview cannot be rendered."));
        return preview;
    }

    const PDFOCRFontCacheGuard fontCacheGuard(previewEnvironment.get());
    const PDFOCRPagePreparer preparer = previewEnvironment->createPreparer();
    const PDFCatalog* catalog = previewEnvironment->getDocument()->getCatalog();
    const qint64 maximumPixels = qMin(qint64(request.maximumSize.width()) * qint64(request.maximumSize.height()), PDFScanPreparationSession::MAXIMUM_PREVIEW_PIXELS);
    const int maximumDimension = qMax(request.maximumSize.width(), request.maximumSize.height());
    for (int i = 0; i < outputCount; ++i)
    {
        const PDFInteger pageIndex = request.pageIndex + i;
        const PDFPage* page = pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount() ? catalog->getPage(pageIndex) : nullptr;
        const double dpi = page ? PDFScanPreparationWorksHelper::getFittingDpi(page, request.maximumSize) : 0.0;
        if (dpi <= 0.0)
        {
            preview.images.clear();
            preview.outcome = PDFOCRPartOutcome::failed(PDFTranslationContext::tr("Page %1 cannot be rendered: it has no valid size.").arg(request.pageIndex + 1));
            return preview;
        }

        const PDFOCRPagePreparer::RasterResult raster = preparer.rasterize(pageIndex, dpi, { }, maximumPixels, control, maximumDimension);
        if (PDFOperationControl::isOperationCanceled(control))
        {
            preview.images.clear();
            preview.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
            return preview;
        }
        if (raster.error || raster.image.isNull())
        {
            preview.images.clear();
            preview.outcome = PDFOCRPartOutcome::failed(raster.error ? raster.error.message : PDFTranslationContext::tr("The preview cannot be rendered."));
            return preview;
        }
        preview.images.push_back(raster.image);
    }

    preview.outcome = PDFOCRPartOutcome::done();
    return preview;
}

}   // namespace pdf
