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

#include "pdfappocrcanvas.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrwordmarks.h"
#include "pdfappocrworkspace.h"
#include "pdfdocument.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepass.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrsession.h"
#include "pdfpage.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"

#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace pdf
{

PDFAppOcrCanvasHitProvider::~PDFAppOcrCanvasHitProvider() = default;

PDFAppOcrCanvasMode::~PDFAppOcrCanvasMode() = default;

PDFAppOcrAccessibleSource::~PDFAppOcrAccessibleSource() = default;

// -------------------------------------------------------------------------
// PDFAppOcrCanvasArbiter
// -------------------------------------------------------------------------

PDFAppOcrCanvasArbiter::PDFAppOcrCanvasArbiter(QObject* parent) :
    QObject(parent)
{

}

PDFAppOcrCanvasArbiter::~PDFAppOcrCanvasArbiter()
{
    // The modes and the providers may be gone already: nothing of them is called (the rule of the
    // two sides; they find the arbiter gone by their QPointer)
    m_activeMode = nullptr;
    m_hitProviders.clear();
}

bool PDFAppOcrCanvasArbiter::setActiveMode(PDFAppOcrCanvasMode* mode)
{
    if (m_activeMode == mode)
    {
        return true;
    }

    // One active mode: the old one ends before the new one starts
    if (PDFAppOcrCanvasMode* oldMode = m_activeMode)
    {
        m_activeMode = nullptr;
        oldMode->deactivate();
    }

    m_activeMode = mode;
    if (mode)
    {
        mode->activate();
    }

    Q_EMIT activeModeChanged();
    return true;
}

void PDFAppOcrCanvasArbiter::removeMode(PDFAppOcrCanvasMode* mode)
{
    if (mode && m_activeMode == mode)
    {
        m_activeMode = nullptr;
        Q_EMIT activeModeChanged();
    }
}

void PDFAppOcrCanvasArbiter::setHitProvider(PDFAppOcrHitKind kind, PDFAppOcrCanvasHitProvider* provider)
{
    if (kind == PDFAppOcrHitKind::None)
    {
        return;
    }

    if (provider)
    {
        m_hitProviders[kind] = provider;
    }
    else
    {
        m_hitProviders.erase(kind);
    }
}

void PDFAppOcrCanvasArbiter::removeHitProvider(PDFAppOcrCanvasHitProvider* provider)
{
    // Bounded by the kinds
    for (auto it = m_hitProviders.begin(); it != m_hitProviders.end();)
    {
        it = it->second == provider ? m_hitProviders.erase(it) : std::next(it);
    }
}

PDFAppOcrCanvasHit PDFAppOcrCanvasArbiter::hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    // THE order of the canvas: a handle, then a word, then a region, then the page
    for (const PDFAppOcrHitKind kind : { PDFAppOcrHitKind::Handle, PDFAppOcrHitKind::Word, PDFAppOcrHitKind::Region })
    {
        auto it = m_hitProviders.find(kind);
        if (it == m_hitProviders.end())
        {
            continue;
        }

        const PDFAppOcrCanvasHit hit = it->second->hitTest(pageIndex, pagePoint);
        if (hit.kind == kind)
        {
            return hit;
        }
    }

    PDFAppOcrCanvasHit page;
    page.pageIndex = pageIndex;
    return page;
}

bool PDFAppOcrCanvasArbiter::handleEscape()
{
    if (!m_activeMode)
    {
        return false;
    }

    setActiveMode(nullptr);
    return true;
}

QString PDFAppOcrCanvasArbiter::getEscapeHint() const
{
    return m_activeMode ? m_activeMode->getHint() : QString();
}

PDFAppOcrMenuPoint PDFAppOcrCanvasArbiter::getMenuPoint(const PDFAppOcrCanvasHit& hit)
{
    switch (hit.kind)
    {
        case PDFAppOcrHitKind::Region:
            return PDFAppOcrMenuPoint::Region;

        case PDFAppOcrHitKind::Word:
            return PDFAppOcrMenuPoint::More;

        case PDFAppOcrHitKind::Handle:
        case PDFAppOcrHitKind::None:
            break;
    }

    // A handle has no menu of its own: the page under it
    return PDFAppOcrMenuPoint::PageRow;
}

PDFAppOcrMenuTarget PDFAppOcrCanvasArbiter::createMenuTarget(const PDFAppOcrCanvasHit& hit)
{
    PDFAppOcrMenuTarget target;
    target.pageIndex = hit.pageIndex;
    if (hit.kind == PDFAppOcrHitKind::Word)
    {
        target.wordId = hit.id;
    }
    else if (hit.kind == PDFAppOcrHitKind::Region)
    {
        target.regionId = hit.id;
    }
    return target;
}

// -------------------------------------------------------------------------
// PDFAppOcrCanvasPart
// -------------------------------------------------------------------------

PDFAppOcrCanvasView::PDFAppOcrCanvasView(PDFAppOcrCanvasPart* part, QWidget* parent) :
    BaseClass(parent),
    m_part(part)
{
    setObjectName(QStringLiteral("ocrCanvasView"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
}

PDFAppOcrCanvasView::~PDFAppOcrCanvasView()
{

}

void PDFAppOcrCanvasView::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        part->paintView(&painter, event->rect());
    }
}

void PDFAppOcrCanvasView::wheelEvent(QWheelEvent* event)
{
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        part->handleViewWheel(event);
        return;
    }
    BaseClass::wheelEvent(event);
}

void PDFAppOcrCanvasView::keyPressEvent(QKeyEvent* event)
{
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        part->handleViewKey(event);
        if (event->isAccepted())
        {
            return;
        }
    }
    BaseClass::keyPressEvent(event);
}

void PDFAppOcrCanvasView::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        // The last call: the menu of the workspace opens
        part->openContextMenu(event->pos(), event->globalPos());
    }
}

/// The pure functions of the canvas
class PDFAppOcrCanvasHelper
{
public:
    PDFAppOcrCanvasHelper() = delete;

    /// Logical pixels per point at the zoom
    static qreal getScale(qreal zoom) { return zoom * PDFAppOcrCanvasPart::ACTUAL_DPI / 72.0; }

    /// The user unit of the page as the renderer takes it (PDFPage::getEffectiveUserUnit: within its
    /// range, else 1)
    static qreal getUserUnit(const PDFPage* page)
    {
        return page ? page->getEffectiveUserUnit() : 1.0;
    }

    /// The largest size of the view (QWidgetSize: a widget larger is clamped by Qt silently)
    static constexpr qreal MAXIMUM_VIEW_SIZE = QWIDGETSIZE_MAX;

    /// A length in pixels as an int, bounded in doubles first (no conversion of a value out of range)
    static int toPixels(qreal length)
    {
        return int(std::ceil(qBound<qreal>(0.0, length, MAXIMUM_VIEW_SIZE)));
    }

    /// Pixels of the image per unit of the page space (the scale of the transform)
    static qreal getTransformScale(const QTransform& transform)
    {
        return std::sqrt(std::abs(transform.determinant()));
    }

    /// The asked size fits the needed one: not smaller, at most twice as large; an image of its full
    /// raster cannot grow (the working image of 300 DPI is not sharper when asked larger)
    static bool isSizeFitting(const QSize& asked, const QSize& needed, bool isFullRaster)
    {
        const bool isLargeEnough = asked.width() >= needed.width() * 0.98 || asked.height() >= needed.height() * 0.98 || isFullRaster;
        const bool isNotTooLarge = asked.width() <= needed.width() * 2 || asked.height() <= needed.height() * 2;
        return isLargeEnough && isNotTooLarge;
    }

    /// A chip with a text: bg/scrim with icon/on-accent text (the caption chip of a page) or the
    /// surface with its border (the busy chip)
    static void paintChip(QPainter* painter, const QPointF& anchor, bool isCentered, const QString& text, bool isDark, Qt::LayoutDirection direction)
    {
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, 12);
        const qreal textWidth = PDFStylePainter::textWidth(text, font);
        const QSizeF size(textWidth + 16.0, 24.0);
        QPointF topLeft = anchor;
        if (isCentered)
        {
            topLeft -= QPointF(size.width() * 0.5, size.height() * 0.5);
        }
        else if (direction == Qt::RightToLeft)
        {
            topLeft.rx() -= size.width();
        }

        const QRectF chip(topLeft, size);
        const PDFStylePainter::Radii radii(6);
        if (isDark)
        {
            PDFStylePainter::fill(painter, chip, radii, PDFThemeColors::BgScrim);
        }
        else
        {
            PDFStylePainter::fill(painter, chip, radii, PDFThemeColors::BgSurface);
            PDFStylePainter::strokeInside(painter, chip, radii, PDFThemeColors::BorderDefault);
        }
        PDFStylePainter::text(painter, chip, Qt::AlignCenter, text, font, PDFStylePainter::color(isDark ? PDFThemeColors::IconOnAccent : PDFThemeColors::TextPrimary));
    }

    static QFont getInfoFont() { return PDFThemeFonts::getFont(QFont::Normal, 12); }
    static constexpr qreal INFO_PADDING = 10.0;
};

PDFAppOcrCanvasPart::PDFAppOcrCanvasPart(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrCanvas"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The view in a scroll area; the view paints the track itself (nothing fills the palette)
    QScrollArea* scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("ocrCanvasArea"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setProperty("overlayScrollBars", true);
    scrollArea->setWidgetResizable(false);
    scrollArea->viewport()->setAutoFillBackground(false);
    PDFAppOcrCanvasView* view = new PDFAppOcrCanvasView(this, scrollArea);
    scrollArea->setWidget(view);
    scrollArea->viewport()->installEventFilter(this);
    layout->addWidget(scrollArea);
    m_scrollArea = scrollArea;
    m_view = view;
    setFocusProxy(view);

    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    m_state = state;
    for (const ImageKind kind : { ImageKind::Original, ImageKind::Working })
    {
        PDFOCRCanvasImages* images = new PDFOCRCanvasImages(state, this);
        connect(images, &PDFOCRCanvasImages::imageReady, this, &PDFAppOcrCanvasPart::onImageReady);
        m_images[kind] = images;
    }

    // The workspace, the state, its session and the options are outside of the subtree of the part
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrCanvasPart::onCurrentPageChanged);
        m_options = PDFAppOcrViewOptions::get(workspace);
        if (PDFAppOcrViewOptions* options = m_options.data())
        {
            PDFDeferredDeletion::connect(options, &PDFAppOcrViewOptions::changed, this, &PDFAppOcrCanvasPart::onOptionsChanged);
        }
    }
    if (state)
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrCanvasPart::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrCanvasPart::onStatePageChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrCanvasPart::onStatePagesChanged);
        PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrCanvasPart::onConfigurationChanged);
    }
    if (PDFOCRPagePass* pagePass = workspace ? workspace->getPagePass() : nullptr)
    {
        // The facts of the pass (the skew of a page: the info bar of frame 117) - outside of the subtree too
        PDFDeferredDeletion::connect(pagePass, &PDFOCRPagePass::pageReady, this, &PDFAppOcrCanvasPart::onStatePageChanged);
    }

    updateLayout();
    updateAccessibility();
}

PDFAppOcrCanvasPart::~PDFAppOcrCanvasPart()
{

}

void PDFAppOcrCanvasPart::registerPart()
{
    // Stage O2: the page on the canvas with its images, and the View menu with the caption chip
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::CanvasImages, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ViewMenu, true);
    PDFAppOcrContributions::addToolbar(std::make_shared<PDFAppOcrViewMenuContribution>());
}

PDFInteger PDFAppOcrCanvasPart::getShownPage() const
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = m_workspace ? m_workspace->getCurrentPage() : -1;
    if (!state || !state->getEnvironment() || page < 0 || page >= state->getPageCount())
    {
        return -1;
    }
    return page;
}

PDFAppOcrPageView PDFAppOcrCanvasPart::getView() const
{
    return m_options ? m_options->getView() : PDFAppOcrPageView::Original;
}

std::vector<PDFAppOcrCanvasPart::ImageKind> PDFAppOcrCanvasPart::getShownKinds() const
{
    switch (getView())
    {
        case PDFAppOcrPageView::Original:
            return { ImageKind::Original };
        case PDFAppOcrPageView::Working:
            return { ImageKind::Working };
        case PDFAppOcrPageView::SideBySide:
            return { ImageKind::Original, ImageKind::Working };
    }
    return { ImageKind::Original };
}

void PDFAppOcrCanvasPart::setZoom(qreal zoom)
{
    applyZoom(zoom, false, std::nullopt);
}

void PDFAppOcrCanvasPart::zoomIn()
{
    zoomBy(ZOOM_STEP, std::nullopt);
}

void PDFAppOcrCanvasPart::zoomOut()
{
    zoomBy(1.0 / ZOOM_STEP, std::nullopt);
}

void PDFAppOcrCanvasPart::fitPage()
{
    applyZoom(m_zoom, true, std::nullopt);
}

void PDFAppOcrCanvasPart::zoomActualSize()
{
    applyZoom(1.0, false, std::nullopt);
}

QString PDFAppOcrCanvasPart::getZoomText() const
{
    return tr("%1 %").arg(PDFAppLocale::formatNumber(qRound(m_zoom * 100.0)));
}

bool PDFAppOcrCanvasPart::isBusy() const
{
    const PDFInteger page = getShownPage();
    for (const ImageKind kind : getShownKinds())
    {
        const PDFOCRCanvasImages* images = getImages(kind);
        const std::optional<PDFOCRCanvasImageRequest>& pending = images ? images->getPendingRequest() : std::nullopt;
        if (pending && pending->pageIndex == page)
        {
            return true;
        }
    }
    return false;
}

PDFOCRCanvasImages* PDFAppOcrCanvasPart::getImages(ImageKind kind) const
{
    auto it = m_images.find(kind);
    return it != m_images.cend() ? it->second : nullptr;
}

const PDFOCRCanvasImage* PDFAppOcrCanvasPart::getShownImage(ImageKind kind) const
{
    const PDFOCRCanvasImages* images = getImages(kind);
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    if (!images || !state || page < 0)
    {
        return nullptr;
    }

    const PDFOCRCanvasImage& image = images->getImage();
    if (!image.outcome.isDone() || image.image.isNull() || image.request.pageIndex != page || image.request.kind != kind || !state->isCurrentRevision(image.revision))
    {
        return nullptr;
    }
    return &image;
}

QString PDFAppOcrCanvasPart::getCaptionText(ImageKind kind) const
{
    if (kind == ImageKind::Original)
    {
        return tr("Original");
    }

    const PDFOCRCanvasImage* image = getShownImage(kind);
    if (!image)
    {
        return tr("Working image");
    }

    const QString width = PDFAppLocale::formatNumber(image->fullSize.width());
    const QString height = PDFAppLocale::formatNumber(image->fullSize.height());
    switch (image->caption)
    {
        case PDFOCRCanvasImage::Caption::LastRecognition:
            // The resolution and the orientation of the recognition; its preprocessing differs from the
            // settings of now, with which the image is made: the caption says so (no frame)
            return image->isPreprocessingChanged ? tr("Working image of the last recognition, preprocessed with the current settings, %1 × %2 pixels").arg(width, height)
                                                 : tr("Working image of the last recognition, %1 × %2 pixels").arg(width, height);

        case PDFOCRCanvasImage::Caption::CurrentSettings:
        case PDFOCRCanvasImage::Caption::Original:
            break;
    }

    return image->isOrientationPending ? tr("Preview of the current settings, %1 × %2 pixels (orientation is detected during the recognition)").arg(width, height)
                                       : tr("Preview of the current settings, %1 × %2 pixels").arg(width, height);
}

QString PDFAppOcrCanvasPart::getInfoText() const
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    if (!state || page < 0)
    {
        return QString();
    }

    const PDFOCRPageResult* result = state->getSession()->getPage(page);
    if (result && result->state == PDFOCRPageState::NoText && state->getResultMatch(page) == PDFOCRDocumentState::ResultMatch::Matching)
    {
        // Frame convert-ocr-page-no-text: only a page, which is not empty
        const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(page);
        const PDFOCRPageContentClass contentClass = analysis ? analysis->contentClass : result->analysis.contentClass;
        if (contentClass != PDFOCRPageContentClass::Empty)
        {
            return tr("Page %1: no text was found, although the page is not empty. Try a different resolution, language or layout, or turn off Detect blank pages.").arg(PDFAppLocale::formatNumber(page + 1));
        }
    }

    // Frame convert-ocr-skewed: the skew the analysis found, while the working image is not straightened (the
    // advice of the frame to run Prepare Scanned Pages waits for that tool)
    const PDFOCRPagePass* pagePass = m_workspace && !m_workspace->isShutDown() ? m_workspace->getPagePass() : nullptr;
    const std::optional<double> skewAngle = pagePass ? pagePass->getPageFacts(page).skewAngle : std::nullopt;
    if (skewAngle.has_value() && std::isfinite(*skewAngle) && std::abs(*skewAngle) >= PDFAppOcrPageTexts::MINIMUM_SKEW_DEGREES &&
        !state->getSession()->getConfiguration().preprocessing.deskew)
    {
        return tr("Page %1 is skewed by %2°. Turn on Settings › Image › Straighten skewed pages to straighten the working image.")
                .arg(PDFAppLocale::formatNumber(page + 1), PDFAppLocale::getUiLocale().toString(std::abs(*skewAngle), 'f', 1));
    }
    return QString();
}

QSizeF PDFAppOcrCanvasPart::getPagePointSize(ImageKind kind) const
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger pageIndex = getShownPage();
    const PDFPage* page = state && pageIndex >= 0 ? state->getEnvironment()->getDocument()->getCatalog()->getPage(size_t(pageIndex)) : nullptr;
    if (!page)
    {
        return QSizeF();
    }

    const qreal userUnit = PDFAppOcrCanvasHelper::getUserUnit(page);
    if (kind == ImageKind::Working)
    {
        // The working image may be turned (the orientation of its recognition): its own size
        if (const PDFOCRCanvasImage* image = getShownImage(kind))
        {
            const qreal scale = PDFAppOcrCanvasHelper::getTransformScale(image->pageToImage);
            if (scale > 0.0 && std::isfinite(scale))
            {
                return QSizeF(image->image.width() * userUnit / scale, image->image.height() * userUnit / scale);
            }
        }
    }

    const QSizeF size = page->getRotatedCropBox().size() * userUnit;
    return size.isValid() && !size.isEmpty() ? size : QSizeF();
}

QRectF PDFAppOcrCanvasPart::getPaneRect(ImageKind kind) const
{
    for (const Pane& pane : m_panes)
    {
        if (pane.kind == kind)
        {
            return pane.rect;
        }
    }
    return QRectF();
}

std::optional<QTransform> PDFAppOcrCanvasPart::getPageToView(ImageKind kind) const
{
    const QRectF rect = getPaneRect(kind);
    if (rect.isEmpty())
    {
        return std::nullopt;
    }

    if (const PDFOCRCanvasImage* image = getShownImage(kind))
    {
        return image->pageToImage * QTransform::fromScale(rect.width() / image->image.width(), rect.height() / image->image.height()) * QTransform::fromTranslate(rect.left(), rect.top());
    }

    if (kind != ImageKind::Original)
    {
        return std::nullopt;
    }

    // The original page without its image yet: the rotated crop box onto the pane (a large raster
    // of the same shape, so the rounding to its pixels is below a thousandth)
    const PDFOCRDocumentState* state = m_state.data();
    const PDFPage* page = state ? state->getEnvironment()->getDocument()->getCatalog()->getPage(size_t(getShownPage())) : nullptr;
    if (!page)
    {
        return std::nullopt;
    }
    constexpr int RASTER = 100000;
    const QSize raster = rect.width() >= rect.height() ? QSize(RASTER, qMax(1, qRound(RASTER * rect.height() / rect.width())))
                                                       : QSize(qMax(1, qRound(RASTER * rect.width() / rect.height())), RASTER);
    return PDFOCRPagePreparer::getPageToRasterMatrix(page, raster) * QTransform::fromScale(rect.width() / raster.width(), rect.height() / raster.height()) * QTransform::fromTranslate(rect.left(), rect.top());
}

void PDFAppOcrCanvasPart::updateLayout(const std::optional<QPointF>& anchor, const QPointF& anchorViewport)
{
    QScrollArea* scrollArea = m_scrollArea.data();
    PDFAppOcrCanvasView* view = m_view.data();
    if (!scrollArea || !view)
    {
        return;
    }

    const QSize viewport = scrollArea->viewport()->size();
    m_panes.clear();
    m_infoRect = QRectF();

    // The sizes of the shown pages in points
    std::vector<std::pair<ImageKind, QSizeF>> sizes;
    if (getShownPage() >= 0)
    {
        for (const ImageKind kind : getShownKinds())
        {
            const QSizeF size = getPagePointSize(kind);
            if (!size.isEmpty())
            {
                sizes.emplace_back(kind, size);
            }
        }
    }

    if (sizes.empty())
    {
        view->resize(viewport);
        view->update();
        return;
    }

    qreal sumWidth = 0.0;
    qreal maxHeight = 0.0;
    for (const auto& [kind, size] : sizes)
    {
        sumWidth += size.width();
        maxHeight = qMax(maxHeight, size.height());
    }
    const qreal gaps = PANE_GAP * qreal(sizes.size() - 1);

    // The info bar under the pages: its height at the width of the viewport
    const QString infoText = getInfoText();
    qreal infoHeight = 0.0;
    if (!infoText.isEmpty())
    {
        const QFontMetricsF metrics(PDFAppOcrCanvasHelper::getInfoFont());
        const qreal textWidth = qMax<qreal>(100.0, viewport.width() - 2 * MARGIN - 2 * PDFAppOcrCanvasHelper::INFO_PADDING);
        infoHeight = metrics.boundingRect(QRectF(0, 0, textWidth, 10000), Qt::TextWordWrap, infoText).height() + 2 * PDFAppOcrCanvasHelper::INFO_PADDING;
    }
    const qreal infoSpace = infoHeight > 0.0 ? INFO_GAP + infoHeight : 0.0;

    // The bound of the zoom for these pages: the content stays within the largest size of a widget
    // (a page of 14 400 units with /UserUnit 75 000 is 1.4e9 pixels at 100 %)
    const qreal unitScale = PDFAppOcrCanvasHelper::getScale(1.0);
    const qreal widthLimit = (PDFAppOcrCanvasHelper::MAXIMUM_VIEW_SIZE - gaps - 2.0 * MARGIN) / (sumWidth * unitScale);
    const qreal heightLimit = (PDFAppOcrCanvasHelper::MAXIMUM_VIEW_SIZE - infoSpace - 2.0 * MARGIN) / (maxHeight * unitScale);
    const qreal sizeLimit = qMin(widthLimit, heightLimit);
    m_maximumZoom = sizeLimit > 0.0 && std::isfinite(sizeLimit) ? qMin(MAXIMUM_ZOOM, sizeLimit) : MAXIMUM_ZOOM;

    // Fit: the pages into the viewport
    const qreal fitScale = qMin((viewport.width() - 2.0 * MARGIN - gaps) / sumWidth, (viewport.height() - 2.0 * MARGIN - infoSpace) / maxHeight);
    const bool isFitValid = fitScale > 0.0 && std::isfinite(fitScale);

    // The minimum: MINIMUM_ZOOM; for pages so large that the maximum is below it, the zoom of Fit (the
    // whole page can still be seen), at most the maximum
    m_minimumZoom = MINIMUM_ZOOM;
    if (m_maximumZoom < MINIMUM_ZOOM)
    {
        m_minimumZoom = isFitValid ? qMin(m_maximumZoom, fitScale / unitScale) : m_maximumZoom;
    }

    if (m_isFitPage && isFitValid)
    {
        m_zoom = fitScale / unitScale;
    }
    m_zoom = qBound(getMinimumZoom(), m_zoom, getMaximumZoom());

    // Every size is bounded in doubles before it becomes an int
    const qreal scale = PDFAppOcrCanvasHelper::getScale(m_zoom);
    const qreal panesWidth = sumWidth * scale + gaps;
    const qreal panesHeight = maxHeight * scale;
    const qreal contentWidth = panesWidth + 2.0 * MARGIN;
    const qreal contentHeight = panesHeight + infoSpace + 2.0 * MARGIN;
    const int viewWidth = qMax(viewport.width(), PDFAppOcrCanvasHelper::toPixels(contentWidth));
    const int viewHeight = qMax(viewport.height(), PDFAppOcrCanvasHelper::toPixels(contentHeight));

    // Centered; the original at the leading side (the pages themselves are never mirrored)
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const qreal left = (viewWidth - panesWidth) * 0.5;
    const qreal top = qMax<qreal>(MARGIN, (viewHeight - contentHeight) * 0.5 + MARGIN);
    qreal x = isRightToLeft ? left + panesWidth : left;
    for (const auto& [kind, size] : sizes)
    {
        const qreal width = size.width() * scale;
        const qreal height = size.height() * scale;
        if (isRightToLeft)
        {
            x -= width;
        }
        m_panes.push_back(Pane{ kind, QRectF(x, top, width, height) });
        x = isRightToLeft ? x - PANE_GAP : x + width + PANE_GAP;
    }

    if (infoHeight > 0.0)
    {
        const qreal infoWidth = qMax(panesWidth, qMin<qreal>(viewWidth - 2.0 * MARGIN, 480.0));
        m_infoRect = QRectF((viewWidth - infoWidth) * 0.5, top + panesHeight + INFO_GAP, infoWidth, infoHeight);
    }

    view->resize(viewWidth, viewHeight);

    // The zoom at the pointer: the point of the page (points from the corner of the first page) stays under the
    // position of the viewport
    if (anchor && !m_panes.empty())
    {
        const QPointF newAnchor = m_panes.front().rect.topLeft() + *anchor * scale;
        scrollArea->horizontalScrollBar()->setValue(PDFAppOcrCanvasHelper::toPixels(newAnchor.x() - anchorViewport.x()));
        scrollArea->verticalScrollBar()->setValue(PDFAppOcrCanvasHelper::toPixels(newAnchor.y() - anchorViewport.y()));
    }
    view->update();
}

void PDFAppOcrCanvasPart::requestImages(bool isForced)
{
    const PDFInteger page = getShownPage();
    const PDFAppOcrCanvasView* view = m_view.data();
    const std::vector<ImageKind> kinds = getShownKinds();

    // A kind not shown computes nothing
    for (const auto& [kind, images] : m_images)
    {
        if (std::find(kinds.cbegin(), kinds.cend(), kind) == kinds.cend() || page < 0)
        {
            images->cancel();
        }
    }

    if (page < 0 || !view)
    {
        return;
    }

    const qreal devicePixelRatio = view->devicePixelRatioF();
    for (const Pane& pane : m_panes)
    {
        // The size in device pixels, bounded in doubles (the pane is within the view, the ratio a few)
        const QSize needed(qMax(1, PDFAppOcrCanvasHelper::toPixels(pane.rect.width() * devicePixelRatio)), qMax(1, PDFAppOcrCanvasHelper::toPixels(pane.rect.height() * devicePixelRatio)));
        PDFOCRCanvasImages* images = getImages(pane.kind);
        if (!images)
        {
            continue;
        }

        if (!isForced)
        {
            // The request running or waiting for this page, else the answer for it
            const std::optional<PDFOCRCanvasImageRequest>& pending = images->getPendingRequest();
            if (pending && pending->pageIndex == page && pending->kind == pane.kind)
            {
                if (PDFAppOcrCanvasHelper::isSizeFitting(pending->maximumSize, needed, false))
                {
                    continue;
                }
            }
            else if (!pending)
            {
                const PDFOCRCanvasImage& image = images->getImage();
                const bool isOfPage = image.request.pageIndex == page && image.request.kind == pane.kind && m_state && m_state->isCurrentRevision(image.revision);
                if (isOfPage && image.outcome.status == PDFOCRPartStatus::Failed)
                {
                    // A page, which cannot be rendered, is not asked again for another size
                    continue;
                }
                if (isOfPage && image.outcome.isDone() && PDFAppOcrCanvasHelper::isSizeFitting(image.request.maximumSize, needed, image.image.size() == image.fullSize))
                {
                    continue;
                }
            }
        }

        PDFOCRCanvasImageRequest request;
        request.pageIndex = page;
        request.kind = pane.kind;
        request.maximumSize = needed;
        images->request(request);
    }
}

void PDFAppOcrCanvasPart::zoomBy(qreal factor, const std::optional<QPointF>& viewportPosition)
{
    applyZoom(m_zoom * factor, false, viewportPosition);
}

void PDFAppOcrCanvasPart::applyZoom(qreal zoom, bool isFit, const std::optional<QPointF>& viewportPosition)
{
    QScrollArea* scrollArea = m_scrollArea.data();
    if (!scrollArea || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const qreal oldZoom = m_zoom;
    m_isFitPage = isFit;
    if (!isFit)
    {
        m_zoom = qBound(getMinimumZoom(), zoom, getMaximumZoom());
    }

    // The point under the pointer (else the center of the viewport) stays in its place: its offset from the corner of
    // the first page in points is the same after the new layout
    const QPointF position = viewportPosition.value_or(QPointF(scrollArea->viewport()->width() * 0.5, scrollArea->viewport()->height() * 0.5));
    const QPointF viewPoint = position + QPointF(scrollArea->horizontalScrollBar()->value(), scrollArea->verticalScrollBar()->value());
    std::optional<QPointF> anchor;
    if (!m_panes.empty())
    {
        anchor = (viewPoint - m_panes.front().rect.topLeft()) / PDFAppOcrCanvasHelper::getScale(oldZoom);
    }
    updateLayout(anchor, position);
    requestImages(false);
    updateAccessibility();

    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::paintView(QPainter* painter, const QRect& rect)
{
    PDFStylePainter::fill(painter, QRectF(rect), PDFStylePainter::Radii(0), PDFThemeColors::BgTrack);
    m_markedWordCount = 0;

    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    if (!state || page < 0)
    {
        return;
    }

    // The result of the page with its marks, when it belongs to this content of the page
    const PDFOCRPageResult* result = state->getSession()->getPage(page);
    if (result && (!result->hasResult() || state->getResultMatch(page) != PDFOCRDocumentState::ResultMatch::Matching))
    {
        result = nullptr;
    }
    const PDFOCRReviewCriteria criteria = result ? state->getSession()->getReviewCriteria() : PDFOCRReviewCriteria();
    const PDFAppOcrWordMarkOptions markOptions = m_options ? m_options->getWordMarkOptions() : PDFAppOcrWordMarkOptions();
    const Qt::LayoutDirection direction = layoutDirection();

    for (const Pane& pane : m_panes)
    {
        if (!pane.rect.intersects(QRectF(rect)))
        {
            continue;
        }

        PDFPainterStateGuard guard(painter);
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

        const PDFOCRCanvasImage* image = getShownImage(pane.kind);
        if (image)
        {
            painter->drawImage(pane.rect, image->image);
        }
        else
        {
            // The paper until the image comes (the document's page color)
            PDFStylePainter::fill(painter, pane.rect, PDFStylePainter::Radii(0), PDFThemeColors::ReadingPaperPage);
        }
        PDFStylePainter::strokeInside(painter, pane.rect, PDFStylePainter::Radii(0), PDFThemeColors::BorderDefault);

        if (result)
        {
            if (const std::optional<QTransform> pageToView = getPageToView(pane.kind))
            {
                m_markedWordCount += PDFAppOcrWordMarks::paint(painter, *result, *pageToView, criteria, markOptions, QRectF(rect));
            }
        }

        // The caption chip of the page (feature ViewMenu, built with the canvas)
        if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ViewMenu))
        {
            const QPointF corner = direction == Qt::RightToLeft ? pane.rect.topRight() + QPointF(-8.0, 8.0) : pane.rect.topLeft() + QPointF(8.0, 8.0);
            PDFAppOcrCanvasHelper::paintChip(painter, corner, false, getCaptionText(pane.kind), true, direction);
        }

        // The busy chip, or the reason of a page, which cannot be rendered
        if (!image)
        {
            const PDFOCRCanvasImages* images = getImages(pane.kind);
            const PDFOCRCanvasImage* answer = images ? &images->getImage() : nullptr;
            const bool isFailed = answer && answer->outcome.status == PDFOCRPartStatus::Failed && answer->request.pageIndex == page &&
                                  answer->request.kind == pane.kind && state->isCurrentRevision(answer->revision);
            const QString text = isFailed ? (answer->outcome.reason.isEmpty() ? tr("Page cannot be displayed.") : answer->outcome.reason)
                                          : tr("Rendering page %1…").arg(PDFAppLocale::formatNumber(page + 1));
            PDFAppOcrCanvasHelper::paintChip(painter, pane.rect.center(), true, text, false, direction);
        }
    }

    // The info bar of a page without text (frame convert-ocr-page-no-text)
    if (!m_infoRect.isEmpty())
    {
        const PDFStylePainter::Radii radii(8);
        PDFStylePainter::fill(painter, m_infoRect, radii, PDFThemeColors::BgSurface);
        PDFStylePainter::strokeInside(painter, m_infoRect, radii, PDFThemeColors::BorderDefault);
        const qreal padding = PDFAppOcrCanvasHelper::INFO_PADDING;
        const int flags = int(QStyle::visualAlignment(direction, Qt::AlignLeading | Qt::AlignVCenter)) | Qt::TextWordWrap;
        PDFStylePainter::text(painter, m_infoRect.adjusted(padding, padding, -padding, -padding), flags, getInfoText(),
                              PDFAppOcrCanvasHelper::getInfoFont(), PDFStylePainter::color(PDFThemeColors::TextPrimary));
    }
}

void PDFAppOcrCanvasPart::handleViewWheel(QWheelEvent* event)
{
    if (!(event->modifiers() & Qt::ControlModifier))
    {
        // The scroll area scrolls
        event->ignore();
        return;
    }

    event->accept();
    const int steps = event->angleDelta().y() / 120;
    if (steps == 0 || !m_view || !m_scrollArea)
    {
        return;
    }

    // At the pointer (its position in the viewport); the last call - zoomChanged is emitted
    const QPointF viewportPosition = m_view->mapTo(m_scrollArea->viewport(), event->position().toPoint());
    zoomBy(std::pow(ZOOM_STEP, qBound(-10, steps, 10)), viewportPosition);
}

void PDFAppOcrCanvasPart::handleViewKey(QKeyEvent* event)
{
    // Frame convert-ocr-menus-view: "+" and "−" zoom, "0" fits the page; the shortcuts with a
    // modifier belong to the application
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier);
    if (modifiers != Qt::NoModifier)
    {
        event->ignore();
        return;
    }

    switch (event->key())
    {
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            event->accept();
            zoomIn();
            return;

        case Qt::Key_Minus:
            event->accept();
            zoomOut();
            return;

        case Qt::Key_0:
            event->accept();
            fitPage();
            return;

        default:
            break;
    }
    event->ignore();
}

void PDFAppOcrCanvasPart::openContextMenu(const QPoint& viewPosition, const QPoint& globalPosition)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The hit test of the arbiter at the point of the page under the pointer; elsewhere the page
    PDFAppOcrCanvasHit hit;
    hit.pageIndex = workspace->getCurrentPage();
    for (const Pane& pane : m_panes)
    {
        const std::optional<QTransform> pageToView = pane.rect.contains(viewPosition) ? getPageToView(pane.kind) : std::nullopt;
        if (pageToView && pageToView->isInvertible() && hit.pageIndex >= 0)
        {
            hit = workspace->getArbiter()->hitTest(hit.pageIndex, pageToView->inverted().map(QPointF(viewPosition)));
            break;
        }
    }

    // The last call: the menu belongs to the workspace, nothing waits for it
    workspace->openMenu(PDFAppOcrCanvasArbiter::getMenuPoint(hit), PDFAppOcrCanvasArbiter::createMenuTarget(hit), globalPosition, this);
}

int PDFAppOcrCanvasPart::getObjectCount(PDFInteger pageIndex) const
{
    return pageIndex >= 0 && pageIndex == getShownPage() ? 1 : 0;
}

PDFAppOcrAccessibleObject PDFAppOcrCanvasPart::getObject(PDFInteger pageIndex, int index) const
{
    PDFAppOcrAccessibleObject object;
    if (index != 0 || getObjectCount(pageIndex) == 0)
    {
        return object;
    }

    // The page itself with its view (the words are the objects of stage O3)
    const PDFPage* page = m_state->getEnvironment()->getDocument()->getCatalog()->getPage(size_t(pageIndex));
    object.kind = PDFAppOcrHitKind::None;
    object.id = int(pageIndex);
    object.name = tr("Page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1));
    object.description = getViewDescription();
    object.pageRect = page ? page->getCropBox() : QRectF();
    return object;
}

QString PDFAppOcrCanvasPart::getViewDescription() const
{
    QString description;
    switch (getView())
    {
        case PDFAppOcrPageView::Original:
            description = tr("Original page");
            break;

        case PDFAppOcrPageView::Working:
            description = getCaptionText(ImageKind::Working);
            break;

        case PDFAppOcrPageView::SideBySide:
            description = tr("Original page and %1 side by side").arg(getCaptionText(ImageKind::Working));
            break;
    }

    return isBusy() ? tr("%1, rendering…").arg(description) : description;
}

void PDFAppOcrCanvasPart::updateAccessibility()
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    const QString name = page >= 0 && state ? tr("Page %1 of %2").arg(PDFAppLocale::formatNumber(page + 1), PDFAppLocale::formatNumber(state->getPageCount())) : tr("Page");
    const QString description = page >= 0 ? getViewDescription() : QString();
    if (name != m_accessibleName)
    {
        m_accessibleName = name;
        setAccessibleName(name);
        if (m_view)
        {
            m_view->setAccessibleName(name);
        }
    }
    if (description != m_accessibleDescription)
    {
        m_accessibleDescription = description;
        setAccessibleDescription(description);
        if (m_view)
        {
            m_view->setAccessibleDescription(description);
        }
    }
}

void PDFAppOcrCanvasPart::onCurrentPageChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Another page: from its top
    const qreal oldZoom = m_zoom;
    updateLayout();
    if (m_scrollArea)
    {
        m_scrollArea->horizontalScrollBar()->setValue(m_scrollArea->horizontalScrollBar()->minimum());
        m_scrollArea->verticalScrollBar()->setValue(m_scrollArea->verticalScrollBar()->minimum());
    }
    requestImages(false);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onRevisionChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The images of the old revision are gone (PDFOCRCanvasImages dropped them): asked again
    const qreal oldZoom = m_zoom;
    updateLayout();
    requestImages(true);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onStatePageChanged(qint64 pageIndex)
{
    if (pageIndex == getShownPage())
    {
        onStatePagesChanged();
    }
}

void PDFAppOcrCanvasPart::onStatePagesChanged()
{
    if (PDFDeferredDeletion::isRetired(this) || getShownPage() < 0)
    {
        return;
    }

    // A result of the page came, changed or went: its marks, its info bar, and the working image
    // (the image of the last recognition, or the one of the settings of now)
    const qreal oldZoom = m_zoom;
    updateLayout();
    const std::vector<ImageKind> kinds = getShownKinds();
    const bool isWorkingShown = std::find(kinds.cbegin(), kinds.cend(), ImageKind::Working) != kinds.cend();
    const PDFOCRCanvasImage* working = isWorkingShown ? getShownImage(ImageKind::Working) : nullptr;
    const PDFOCRPageResult* result = m_state->getSession()->getPage(getShownPage());
    const bool hasRecognition = result && result->hasResult() && result->geometry.dpi > 0.0;
    const bool isCaptionOld = working && (working->caption == PDFOCRCanvasImage::Caption::LastRecognition) != hasRecognition;
    requestImages(false);
    if (isCaptionOld)
    {
        if (PDFOCRCanvasImages* images = getImages(ImageKind::Working))
        {
            PDFOCRCanvasImageRequest request = working->request;
            request.maximumSize = working->request.maximumSize;
            images->request(request);
        }
    }
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onConfigurationChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The info bar follows the settings (frame 117: the straightening of the working image)
    const qreal oldZoom = m_zoom;
    updateLayout();

    // The working image follows the settings of the page
    const std::vector<ImageKind> kinds = getShownKinds();
    if (std::find(kinds.cbegin(), kinds.cend(), ImageKind::Working) != kinds.cend())
    {
        if (PDFOCRCanvasImages* images = getImages(ImageKind::Working))
        {
            images->cancel();
        }
        requestImages(true);
    }
    else
    {
        requestImages(false);
    }
    updateAccessibility();

    // The last call
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onOptionsChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const qreal oldZoom = m_zoom;
    updateLayout();
    requestImages(false);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onImageReady()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The working image may have another shape (the orientation of its recognition)
    const qreal oldZoom = m_zoom;
    updateLayout();
    requestImages(false);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();
    if (m_view)
    {
        openContextMenu(m_view->mapFrom(this, event->pos()), event->globalPos());
    }
}

bool PDFAppOcrCanvasPart::eventFilter(QObject* watched, QEvent* event)
{
    const bool isFiltered = BaseClass::eventFilter(watched, event);

    // The viewport of the own scroll area: a new size is a new layout (and the fit); the signal is the last call
    if (m_scrollArea && watched == m_scrollArea->viewport() && event->type() == QEvent::Resize && !PDFDeferredDeletion::isRetired(this))
    {
        const qreal oldZoom = m_zoom;
        updateLayout();
        requestImages(false);
        if (!qFuzzyCompare(oldZoom, m_zoom))
        {
            Q_EMIT zoomChanged();
        }
    }
    return isFiltered;
}

void PDFAppOcrCanvasPart::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        updateAccessibility();
        update();
    }
    else if (event->type() == QEvent::LayoutDirectionChange)
    {
        updateLayout();
    }
}

void PDFAppOcrCanvasPart::retire()
{
    // Nothing is computed for a part, which goes; nothing is emitted
    for (const auto& [kind, images] : m_images)
    {
        images->cancel();
    }
}

}   // namespace pdf

#include "moc_pdfappocrcanvas.cpp"
