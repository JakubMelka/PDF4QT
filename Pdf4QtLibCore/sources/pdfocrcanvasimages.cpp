// pdfocrcanvasimages.cpp | Pdf4QtLibCore/sources/pdfocrcanvasimages.cpp | rev 1.8.0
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

#include "pdfocrcanvasimages.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrsession.h"
#include "pdfocrtask.h"
#include "pdfdocument.h"
#include "pdfimagescaling.h"
#include "pdfpage.h"

#include <QtMath>

#include <cmath>
#include <utility>
#include <vector>

namespace pdf
{

/// The control of one work: canceled when its runner cancels it (the end of the owner) or when a
/// newer request superseded it (the flag set in the GUI thread)
class PDFOCRCanvasImageControl : public PDFOperationControl
{
public:
    explicit PDFOCRCanvasImageControl(const PDFOperationControl* runnerControl, const std::atomic<bool>* superseded) :
        m_runnerControl(runnerControl),
        m_superseded(superseded)
    {

    }

    virtual bool isOperationCanceled() const override
    {
        return m_superseded->load(std::memory_order_acquire) || PDFOperationControl::isOperationCanceled(m_runnerControl);
    }

private:
    const PDFOperationControl* m_runnerControl;
    const std::atomic<bool>* m_superseded;
};

/// What one work needs: plain values taken in the GUI thread
struct PDFOCRCanvasImageInput
{
    PDFOCRRevisionEnvironmentPointer environment;
    PDFOCRCanvasImageRequest request;
    quint64 revision = 0;
    PDFOCRCanvasImage::Caption caption = PDFOCRCanvasImage::Caption::Original;
    double dpi = 0.0;                                   ///< Working: the resolution of the raster
    PDFOCRPreprocessing preprocessing;                  ///< Working
    std::optional<PDFOCROrientation> orientation;       ///< Working of a result: the orientation of its recognition
    std::vector<QRectF> maskedRectangles;               ///< Working: annotations and unapplied redactions (page space)
    std::vector<PDFOCRRegion> regions;                  ///< Working: the regions of the page
    bool isPreprocessingChanged = false;                ///< Working of a result: PDFOCRCanvasImage::isPreprocessingChanged
    std::shared_ptr<std::atomic<bool>> superseded;
};

class PDFOCRCanvasImagesHelper
{
public:
    PDFOCRCanvasImagesHelper() = delete;

    /// The work (a thread of the pool)
    static PDFOCRCanvasImage compute(const PDFOCRCanvasImageInput& input, const PDFOperationControl* control);

    /// The original page in the asked size
    static PDFOCRCanvasImage computeOriginal(const PDFOCRCanvasImageInput& input, const PDFOCRPagePreparer& preparer, const PDFOperationControl* control);

    /// The image of the engine, scaled down to the asked size
    static PDFOCRCanvasImage computeWorking(const PDFOCRCanvasImageInput& input, const PDFOCRPagePreparer& preparer, const PDFOperationControl* control);

    /// The image scaled down to the asked size and the bound of the pixels; the transform follows
    static void fitImage(PDFOCRCanvasImage& answer, const QSize& maximumSize);

    /// The working image of a result made with \p preprocessing and the orientation of its
    /// recognition differs from what the recognition did, as PDFOCRPagePreparer::preprocess
    /// recorded it in \p pipeline (the steps of the whole page; the steps of a region and of the
    /// job have other names)
    static bool isPreprocessingChanged(const PDFOCRPreprocessing& preprocessing, const std::optional<PDFOCROrientation>& orientation, const QStringList& pipeline);
};

bool PDFOCRCanvasImagesHelper::isPreprocessingChanged(const PDFOCRPreprocessing& preprocessing, const std::optional<PDFOCROrientation>& orientation, const QStringList& pipeline)
{
    // What the recognition did (bounded by the steps of its result)
    int recordedRotation = 0;
    bool recordedDeskew = false;
    bool recordedPerspective = false;
    bool recordedGrayscale = false;
    bool recordedInvert = false;
    bool recordedDenoise = false;
    bool recordedOtsu = false;
    const QString rotatePrefix = QStringLiteral("rotate(");
    for (const QString& step : pipeline)
    {
        if (step.startsWith(rotatePrefix) && step.endsWith(QLatin1Char(')')))
        {
            recordedRotation = step.mid(rotatePrefix.size(), step.size() - rotatePrefix.size() - 1).toInt();
        }
        else if (step.startsWith(QLatin1String("deskew(")))
        {
            recordedDeskew = true;
        }
        else if (step.startsWith(QLatin1String("perspective(")))
        {
            recordedPerspective = true;
        }
        else if (step == QLatin1String("grayscale"))
        {
            recordedGrayscale = true;
        }
        else if (step == QLatin1String("invert"))
        {
            recordedInvert = true;
        }
        else if (step == QLatin1String("median(3x3)"))
        {
            recordedDenoise = true;
        }
        else if (step == QLatin1String("otsu"))
        {
            recordedOtsu = true;
        }
    }

    // What the image of now does: the rules of PDFOCRPagePreparer::preprocess with the orientation
    // of the recognition (computeWorking switches the automatic orientation on for it)
    int rotation = preprocessing.rotation;
    if (orientation && (!orientation->confidence || *orientation->confidence >= PDFOCRPagePreparer::MinimumOrientationConfidence))
    {
        rotation = orientation->rotation;
    }
    rotation = ((rotation % 360) + 360) % 360;
    const bool isOtsu = preprocessing.binarization == PDFOCRBinarization::Otsu;
    const bool isGrayscale = preprocessing.grayscale || preprocessing.denoise || preprocessing.invert || isOtsu;

    return rotation != recordedRotation ||
           preprocessing.deskew != recordedDeskew ||
           preprocessing.perspective.has_value() != recordedPerspective ||
           isGrayscale != recordedGrayscale ||
           preprocessing.invert != recordedInvert ||
           preprocessing.denoise != recordedDenoise ||
           isOtsu != recordedOtsu;
}

PDFOCRCanvasImage PDFOCRCanvasImagesHelper::compute(const PDFOCRCanvasImageInput& input, const PDFOperationControl* control)
{
    PDFOCRCanvasImageControl imageControl(control, input.superseded.get());

    // The work holds the environment (captured) and its own guard of the font cache
    PDFOCRFontCacheGuard fontCacheGuard(input.environment.get());
    const PDFOCRPagePreparer preparer = input.environment->createPreparer();

    PDFOCRCanvasImage answer = input.request.kind == PDFOCRCanvasImageRequest::Kind::Original ? computeOriginal(input, preparer, &imageControl)
                                                                                                : computeWorking(input, preparer, &imageControl);
    answer.revision = input.revision;
    answer.request = input.request;
    answer.caption = input.caption;
    answer.isPreprocessingChanged = input.caption == PDFOCRCanvasImage::Caption::LastRecognition && input.isPreprocessingChanged;
    return answer;
}

PDFOCRCanvasImage PDFOCRCanvasImagesHelper::computeOriginal(const PDFOCRCanvasImageInput& input, const PDFOCRPagePreparer& preparer, const PDFOperationControl* control)
{
    PDFOCRCanvasImage answer;
    const PDFDocument* document = input.environment->getDocument();
    const PDFPage* page = document->getCatalog()->getPage(size_t(input.request.pageIndex));
    if (!page)
    {
        answer.outcome = PDFOCRPartOutcome::failed(PDFTranslationContext::tr("Page %1 does not exist.").arg(input.request.pageIndex + 1));
        return answer;
    }

    // The resolution, at which the rotated crop box fills the asked size (the user unit scales the
    // user space); never below one dot per inch
    const QSize pointSize = PDFOCRPagePreparer::getRasterSize(page, 72.0);
    if (pointSize.isEmpty())
    {
        answer.outcome = PDFOCRPartOutcome::failed(PDFTranslationContext::tr("Page %1 has invalid size.").arg(input.request.pageIndex + 1));
        return answer;
    }

    const double fit = qMin(double(input.request.maximumSize.width()) / double(pointSize.width()), double(input.request.maximumSize.height()) / double(pointSize.height()));
    double dpi = qMax(1.0, 72.0 * fit * (1.0 - 1.0e-9));
    dpi = PDFOCRPagePreparer::getLimitedDpi(page, dpi, PDFOCRCanvasImages::MaximumImagePixels);

    PDFOCRPagePreparer::RasterResult raster = preparer.rasterize(input.request.pageIndex, dpi, { }, PDFOCRCanvasImages::MaximumImagePixels, control);
    if (raster.error)
    {
        answer.outcome = raster.error.code == PDFOCRErrorCode::Canceled ? PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, raster.error.message } : PDFOCRPartOutcome::failed(raster.error.message);
        return answer;
    }

    answer.outcome = PDFOCRPartOutcome::done();
    answer.image = std::move(raster.image);
    answer.pageToImage = raster.geometry.pageToRaster;
    answer.fullSize = answer.image.size();
    fitImage(answer, input.request.maximumSize);
    return answer;
}

PDFOCRCanvasImage PDFOCRCanvasImagesHelper::computeWorking(const PDFOCRCanvasImageInput& input, const PDFOCRPagePreparer& preparer, const PDFOperationControl* control)
{
    PDFOCRCanvasImage answer;

    // As the job: the raster with the annotations and the redactions masked, the preprocessing,
    // the regions masked (pdfocrjobcontroller.cpp, steps 1, 4 and 5)
    PDFOCRPagePreparer::RasterResult raster = preparer.rasterize(input.request.pageIndex, input.dpi, input.maskedRectangles, PDFOCRPagePreparer::DefaultMaximumPixels, control);
    if (raster.error)
    {
        answer.outcome = raster.error.code == PDFOCRErrorCode::Canceled ? PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, raster.error.message } : PDFOCRPartOutcome::failed(raster.error.message);
        return answer;
    }

    if (PDFOperationControl::isOperationCanceled(control))
    {
        answer.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
        return answer;
    }

    PDFOCRPagePreparer::PreprocessResult preprocessed = PDFOCRPagePreparer::preprocess(raster.image, raster.geometry, input.preprocessing, input.orientation, control);
    raster.image = QImage();
    if (preprocessed.error)
    {
        answer.outcome = preprocessed.error.code == PDFOCRErrorCode::Canceled ? PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, preprocessed.error.message } : PDFOCRPartOutcome::failed(preprocessed.error.message);
        return answer;
    }

    const QTransform pageToEngine = preprocessed.geometry.getPageToEngine();
    answer.image = PDFOCRPagePreparer::maskRegions(std::move(preprocessed.image), pageToEngine, input.regions);
    answer.pageToImage = pageToEngine;
    answer.fullSize = answer.image.size();
    answer.isOrientationPending = input.caption == PDFOCRCanvasImage::Caption::CurrentSettings && input.preprocessing.autoOrientation;
    answer.outcome = PDFOCRPartOutcome::done();
    fitImage(answer, input.request.maximumSize);
    return answer;
}

void PDFOCRCanvasImagesHelper::fitImage(PDFOCRCanvasImage& answer, const QSize& maximumSize)
{
    const QSize size = answer.image.size();
    if (size.isEmpty())
    {
        return;
    }

    double factor = qMin(1.0, qMin(double(maximumSize.width()) / double(size.width()), double(maximumSize.height()) / double(size.height())));
    const double pixels = double(size.width()) * double(size.height()) * factor * factor;
    if (pixels > double(PDFOCRCanvasImages::MaximumImagePixels))
    {
        factor *= std::sqrt(double(PDFOCRCanvasImages::MaximumImagePixels) / pixels);
    }

    if (factor >= 1.0)
    {
        return;
    }

    const int width = qBound(1, int(std::floor(size.width() * factor)), maximumSize.width());
    const int height = qBound(1, int(std::floor(size.height() * factor)), maximumSize.height());
    answer.image = PDFImageScaling::resize(answer.image, QSize(width, height));
    answer.pageToImage = answer.pageToImage * QTransform::fromScale(double(width) / double(size.width()), double(height) / double(size.height()));
}

PDFOCRCanvasImages::PDFOCRCanvasImages(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_runner(new PDFOCRTaskRunner(this))
{
    connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRCanvasImages::onWorkFinished);
    if (state)
    {
        connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRCanvasImages::onRevisionChanged);
    }
}

PDFOCRCanvasImages::~PDFOCRCanvasImages()
{
    // The runner (a child) cancels its work: a late result reaches nobody, nothing waits
    if (m_superseded)
    {
        m_superseded->store(true, std::memory_order_release);
    }
}

PDFOCRPartOutcome PDFOCRCanvasImages::request(const PDFOCRCanvasImageRequest& request)
{
    const PDFOCRDocumentState* state = m_state.data();
    if (!state || !state->getEnvironment())
    {
        return PDFOCRPartOutcome::refused(tr("No document is open in the tool."));
    }
    if (request.pageIndex < 0 || request.pageIndex >= state->getPageCount())
    {
        return PDFOCRPartOutcome::refused(tr("Page %1 does not exist.").arg(request.pageIndex + 1));
    }
    if (request.maximumSize.isEmpty())
    {
        return PDFOCRPartOutcome::refused(tr("The image has no size."));
    }

    // The newest request wins; the running work is superseded and the request waits for its end
    m_waitingRequest = request;
    m_answeredRequest = request;
    if (m_superseded)
    {
        m_superseded->store(true, std::memory_order_release);
        return PDFOCRPartOutcome::done();
    }

    startWaitingRequest();
    return PDFOCRPartOutcome::done();
}

void PDFOCRCanvasImages::cancel()
{
    if (m_superseded)
    {
        m_superseded->store(true, std::memory_order_release);
    }
    m_waitingRequest.reset();
    m_answeredRequest.reset();
}

bool PDFOCRCanvasImages::isRunning() const
{
    return m_answeredRequest.has_value();
}

void PDFOCRCanvasImages::startWaitingRequest()
{
    PDFOCRDocumentState* state = m_state.data();
    if (!m_waitingRequest || !state || !state->getEnvironment())
    {
        m_waitingRequest.reset();
        m_answeredRequest.reset();
        return;
    }

    const PDFOCRCanvasImageRequest request = *m_waitingRequest;
    m_waitingRequest.reset();
    if (request.pageIndex >= state->getPageCount())
    {
        // The page went with a new revision while the request waited
        m_answeredRequest.reset();
        return;
    }

    // The data of the work: plain values of now
    PDFOCRCanvasImageInput input;
    input.environment = state->getEnvironment();
    input.request = request;
    input.revision = state->getRevision();
    input.superseded = std::make_shared<std::atomic<bool>>(false);

    if (request.kind == PDFOCRCanvasImageRequest::Kind::Working)
    {
        const PDFOCRSession* session = state->getSession();
        PDFOCRConfiguration configuration = session->getEffectiveConfiguration(request.pageIndex);
        input.caption = PDFOCRCanvasImage::Caption::CurrentSettings;
        input.dpi = configuration.dpi;
        if (const PDFOCRPageResult* result = session->getPage(request.pageIndex))
        {
            input.regions = result->regions;
            if (result->hasResult() && result->geometry.dpi > 0.0)
            {
                // The image of the last recognition: its resolution and its orientation (SH04)
                input.caption = PDFOCRCanvasImage::Caption::LastRecognition;
                input.orientation = result->orientation;
                if (input.orientation)
                {
                    configuration.preprocessing.autoOrientation = true;
                }
                if (result->geometry.requestedDpi > 0.0)
                {
                    input.dpi = result->geometry.requestedDpi;
                }
                input.isPreprocessingChanged = PDFOCRCanvasImagesHelper::isPreprocessingChanged(configuration.preprocessing, input.orientation, result->geometry.pipeline);
            }
        }
        input.preprocessing = configuration.preprocessing;

        if (const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(request.pageIndex))
        {
            input.maskedRectangles = analysis->annotationRectangles;
            input.maskedRectangles.insert(input.maskedRectangles.end(), analysis->redactionRectangles.cbegin(), analysis->redactionRectangles.cend());
        }
    }

    m_superseded = input.superseded;
    m_runningRequest = request;
    m_runningRevision = input.revision;
    ++m_startedWorkCount;
    m_runner->start([input = std::move(input)](PDFOCRTaskControl* control) -> std::any
    {
        return PDFOCRCanvasImagesHelper::compute(input, control);
    });
}

void PDFOCRCanvasImages::onWorkFinished(int generation)
{
    Q_UNUSED(generation);

    const bool isSuperseded = !m_superseded || m_superseded->load(std::memory_order_acquire);
    const PDFOCRCanvasImage* answer = m_runner->getResultOf<PDFOCRCanvasImage>();
    const PDFOCRDocumentState* state = m_state.data();
    bool isAnswered = false;
    if (!isSuperseded && state && state->isCurrentRevision(m_runningRevision) && m_runningRequest)
    {
        if (answer && answer->outcome.status != PDFOCRPartStatus::Canceled)
        {
            m_image = *answer;
        }
        else
        {
            // The work ended by an error of the document (or was canceled by nobody of us)
            m_image = PDFOCRCanvasImage();
            m_image.outcome = PDFOCRPartOutcome::failed(m_runner->getErrorText());
            m_image.revision = m_runningRevision;
            m_image.request = *m_runningRequest;
        }
        isAnswered = true;
    }

    // The request of a work, which was not superseded, is over: answered, or of a revision (or a state) that is gone
    if (!isSuperseded)
    {
        m_answeredRequest.reset();
    }

    m_superseded.reset();
    m_runningRequest.reset();
    m_runningRevision = 0;

    // The newest request waited for the end of the superseded work
    if (m_waitingRequest)
    {
        startWaitingRequest();
    }

    if (isAnswered)
    {
        Q_EMIT imageReady();
    }
}

void PDFOCRCanvasImages::onRevisionChanged()
{
    // The image and the requests belong to the old revision: the canvas asks again
    cancel();
    m_image = PDFOCRCanvasImage();
}

// -------------------------------------------------------------------------
// PDFOCRCanvasSnippets
// -------------------------------------------------------------------------

PDFOCRCanvasSnippets::PDFOCRCanvasSnippets(QObject* parent) :
    QObject(parent)
{

}

PDFOCRCanvasSnippets::~PDFOCRCanvasSnippets()
{

}

PDFOCRPartOutcome PDFOCRCanvasSnippets::request(const PDFOCRCanvasSnippetRequest& request)
{
    if (request.pageIndex < 0 || request.pageRect.isEmpty() || request.maximumSize.isEmpty())
    {
        return PDFOCRPartOutcome::refused(tr("The image has no size."));
    }

    // The same request: the answer (or the waiting) stays
    if ((m_pendingRequest && *m_pendingRequest == request) || (!m_pendingRequest && m_snippet.request == request && !m_snippet.image.isNull()))
    {
        return PDFOCRPartOutcome::done();
    }

    // The newest request wins; the snippet of another key goes (the caller shows its placeholder)
    m_pendingRequest = request;
    if (m_snippet.request.key != request.key || m_snippet.request.pageIndex != request.pageIndex || m_snippet.request.revision != request.revision)
    {
        m_snippet = PDFOCRCanvasSnippet();
    }
    return PDFOCRPartOutcome::done();
}

void PDFOCRCanvasSnippets::cancel()
{
    m_pendingRequest.reset();
    m_snippet = PDFOCRCanvasSnippet();
}

bool PDFOCRCanvasSnippets::offer(const PDFOCRCanvasImage& image)
{
    // Only a done image of the page and of the revision of the newest request answers it
    if (!m_pendingRequest || !image.outcome.isDone() || image.image.isNull() || image.request.pageIndex != m_pendingRequest->pageIndex ||
        image.revision != m_pendingRequest->revision)
    {
        return false;
    }

    PDFOCRCanvasSnippet snippet = cut(image, *m_pendingRequest);
    if (snippet.image.isNull())
    {
        return false;
    }

    m_snippet = std::move(snippet);
    m_pendingRequest.reset();
    ++m_answeredCount;

    // The last call
    Q_EMIT snippetReady();
    return true;
}

PDFOCRCanvasSnippet PDFOCRCanvasSnippets::cut(const PDFOCRCanvasImage& image, const PDFOCRCanvasSnippetRequest& request)
{
    PDFOCRCanvasSnippet snippet;
    snippet.request = request;
    if (image.image.isNull() || request.pageRect.isEmpty() || request.maximumSize.isEmpty() || !image.pageToImage.isInvertible())
    {
        return snippet;
    }

    // The area in the pixels of the image (the bounding box of its image: a rotated page too), inside of the image
    const QRect area = image.pageToImage.mapRect(request.pageRect).toAlignedRect().intersected(image.image.rect());
    if (area.isEmpty())
    {
        return snippet;
    }

    // The size: at most the asked size and MaximumSnippetPixels, the shape of the area kept; never enlarged
    double factor = qMin(1.0, qMin(double(request.maximumSize.width()) / double(area.width()), double(request.maximumSize.height()) / double(area.height())));
    const double pixels = double(area.width()) * double(area.height()) * factor * factor;
    if (pixels > double(MaximumSnippetPixels))
    {
        factor *= std::sqrt(double(MaximumSnippetPixels) / pixels);
    }
    const int width = qBound(1, int(std::floor(double(area.width()) * factor)), request.maximumSize.width());
    const int height = qBound(1, int(std::floor(double(area.height()) * factor)), request.maximumSize.height());

    const QImage part = image.image.copy(area);
    snippet.image = PDFImageScaling::resize(part, QSize(width, height));

    // The mark: its area in the image, moved to the snippet and scaled with it
    if (!request.markRect.isEmpty())
    {
        const QRectF mark = image.pageToImage.mapRect(request.markRect).translated(-QPointF(area.topLeft()));
        const double scaleX = double(width) / double(area.width());
        const double scaleY = double(height) / double(area.height());
        snippet.markRect = QRectF(mark.x() * scaleX, mark.y() * scaleY, mark.width() * scaleX, mark.height() * scaleY).intersected(QRectF(snippet.image.rect()));
    }
    return snippet;
}

}   // namespace pdf

#include "moc_pdfocrcanvasimages.cpp"
