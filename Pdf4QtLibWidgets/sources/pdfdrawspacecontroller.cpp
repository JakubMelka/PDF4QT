// pdfdrawspacecontroller.cpp | Pdf4QtLibWidgets/sources/pdfdrawspacecontroller.cpp | rev 1.9.0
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

#include "pdfdrawspacecontroller.h"
#include "pdfrenderer.h"
#include "pdfpainter.h"
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfconstants.h"
#include "pdfcms.h"
#include "pdfannotation.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdfpainterutils.h"
#include "pdfwidgetutils.h"
#include "pdfwidgetformmanager.h"

#include <QTimer>
#include <QPainter>
#include <QFontMetrics>
#include <QScreen>
#include <QGuiApplication>
#include <QPalette>

#include <array>
#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

PDFDrawSpaceController::PDFDrawSpaceController(QObject* parent) :
    QObject(parent),
    m_document(nullptr),
    m_pageLayoutMode(PageLayout::OneColumn),
    m_verticalSpacingMM(5.0),
    m_horizontalSpacingMM(1.0),
    m_pageRotation(PageRotation::None),
    m_fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT)
{

}

PDFDrawSpaceController::~PDFDrawSpaceController()
{

}

void PDFDrawSpaceController::setDocument(const PDFModifiedDocument& document)
{
    // Decoded ICC profiles belong to a single version of the document. They are removed
    // always, the pointer cannot tell, if the document is another version of the old one.
    m_iccProfileCache.setDocument(document);

    // The same document with another activity of its layers (a reset of the document of the
    // application) is a change too: the old activity may be deleted
    if (document != m_document || document.getOptionalContentActivity() != m_optionalContentActivity)
    {
        const bool resetViewBoxes = !m_viewBoxes.isEmpty() && (document.hasReset() || document.hasPageContentsChanged() || !document);
        if (resetViewBoxes)
        {
            m_viewBoxes.clear();
        }
        m_document = document;
        m_fontCache.setDocument(document);
        m_optionalContentActivity = document.getOptionalContentActivity();

        // If document is not being reset, then recalculation is not needed,
        // pages should remain the same.
        if (document.hasReset() || resetViewBoxes)
        {
            recalculate();
        }
    }
}

void PDFDrawSpaceController::setPageViewBoxes(const QMap<PDFInteger, QRectF>& boxes)
{
    if (m_viewBoxes != boxes)
    {
        m_viewBoxes = boxes;
        recalculate();
    }
}

QRectF PDFDrawSpaceController::getPageViewBox(PDFInteger pageIndex) const
{
    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return {};
    }
    const PDFPage* page = m_document->getCatalog()->getPage(size_t(pageIndex));
    const QRectF box = m_viewBoxes.value(pageIndex);
    if (box.isValid() && m_pageLayoutMode != PageLayout::Custom)
    {
        const QRectF clipped = box.intersected(page->getEffectiveCropBox());
        if (clipped.isValid())
        {
            return clipped;
        }
    }
    return page->getMediaBox();
}

void PDFDrawSpaceController::setPageLayout(PageLayout pageLayout)
{
    if (m_pageLayoutMode != pageLayout)
    {
        m_pageLayoutMode = pageLayout;
        recalculate();
    }
}

QRectF PDFDrawSpaceController::getBlockBoundingRectangle(size_t blockIndex) const
{
    if (blockIndex < m_blockItems.size())
    {
        return m_blockItems[blockIndex].blockRectMM;
    }

    return QRectF();
}

PDFDrawSpaceController::LayoutItems PDFDrawSpaceController::getLayoutItems(size_t blockIndex) const
{
    LayoutItems result;

    auto comparator = [](const LayoutItem& l, const LayoutItem& r)
    {
        return l.blockIndex < r.blockIndex;
    };
    Q_ASSERT(std::is_sorted(m_layoutItems.cbegin(), m_layoutItems.cend(), comparator));

    LayoutItem templateItem;
    templateItem.blockIndex = blockIndex;

    auto range = std::equal_range(m_layoutItems.cbegin(), m_layoutItems.cend(), templateItem, comparator);
    result.reserve(std::distance(range.first, range.second));
    std::copy(range.first, range.second, std::back_inserter(result));

    return result;
}

PDFDrawSpaceController::LayoutItem PDFDrawSpaceController::getLayoutItemForPage(PDFInteger pageIndex) const
{
    LayoutItem result;

    if (pageIndex >= 0 && pageIndex < static_cast<PDFInteger>(m_layoutItems.size()) && m_layoutItems[pageIndex].pageIndex == pageIndex)
    {
        result = m_layoutItems[pageIndex];
    }

    if (!result.isValid())
    {
        auto it = std::find_if(m_layoutItems.cbegin(), m_layoutItems.cend(), [pageIndex](const LayoutItem& item) { return item.pageIndex == pageIndex; });
        if (it != m_layoutItems.cend())
        {
            result = *it;
        }
    }

    return result;
}

QSizeF PDFDrawSpaceController::getReferenceBoundingBox() const
{
    QRectF rect;

    for (const LayoutItem& item : m_layoutItems)
    {
        QRectF pageRect = item.pageRectMM;
        pageRect.translate(0, -pageRect.top());
        rect = rect.united(pageRect);
    }

    if (rect.isValid())
    {
        rect.adjust(0, 0, m_horizontalSpacingMM, m_verticalSpacingMM);
    }

    return rect.size();
}

QSizeF PDFDrawSpaceController::getFitSize(PDFInteger pageIndex) const
{
    const QRectF rect = getFitRectMM(pageIndex);
    return rect.isValid() ? rect.size() : QSizeF();
}

QRectF PDFDrawSpaceController::getFitRectMM(PDFInteger pageIndex) const
{
    const LayoutItem item = getLayoutItemForPage(pageIndex);
    if (!item.isValid())
    {
        return {};
    }

    switch (m_pageLayoutMode)
    {
        case PageLayout::TwoColumnLeft:
        case PageLayout::TwoColumnRight:
        case PageLayout::TwoPagesLeft:
        case PageLayout::TwoPagesRight:
        {
            // Both pages of a pair have the same top and they follow each other
            for (const PDFInteger otherPageIndex : { pageIndex - 1, pageIndex + 1 })
            {
                const LayoutItem otherItem = getLayoutItemForPage(otherPageIndex);
                if (otherItem.isValid() && otherItem.blockIndex == item.blockIndex && otherItem.pageRectMM.top() == item.pageRectMM.top())
                {
                    return item.pageRectMM.united(otherItem.pageRectMM);
                }
            }
            // Mirror the unpaired page across the gutter to reserve its empty half.
            const QRectF& page = item.pageRectMM;
            return page.united(QRectF(-page.right(), page.top(), page.width(), page.height()));
        }

        case PageLayout::SinglePage:
        case PageLayout::OneColumn:
        case PageLayout::Custom:
            break;
    }

    return item.pageRectMM;
}

void PDFDrawSpaceController::setPageRotation(PageRotation pageRotation)
{
    if (m_pageRotation != pageRotation)
    {
        m_pageRotation = pageRotation;
        recalculate();
    }
}

void PDFDrawSpaceController::setCustomLayout(LayoutItems customLayoutItems)
{
    if (m_customLayoutItems != customLayoutItems)
    {
        m_customLayoutItems = std::move(customLayoutItems);

        if (m_pageLayoutMode == PageLayout::Custom)
        {
            // Recalculate only, if custom layout is active
            recalculate();
        }
    }
}

void PDFDrawSpaceController::recalculate()
{
    if (!m_document)
    {
        clear(true);
        return;
    }

    const PDFCatalog* catalog = m_document->getCatalog();
    size_t pageCount = catalog->getPageCount();

    // Clear the old draw space
    clear(false);

    static constexpr size_t INVALID_PAGE_INDEX = std::numeric_limits<size_t>::max();

    const auto pageSizeMM = [this, catalog](size_t index)
    {
        const PDFPage* page = catalog->getPage(index);
        const auto rotation = getPageRotationCombined(page->getPageRotation(), m_pageRotation);
        return PDFPage::getRotatedSize(page->getRectMM(getPageViewBox(PDFInteger(index))).size(), rotation);
    };

    // Places the pages on the left/right sides. Pages can be nullptr, but not both of them.
    // Updates bounding rectangle.
    auto placePagesLeftRight = [this, &pageSizeMM](PDFInteger blockIndex, size_t leftIndex, size_t rightIndex, PDFReal& yPos, QRectF& boundingRect)
    {
        PDFReal yPosAdvance = 0.0;

        if (leftIndex != INVALID_PAGE_INDEX)
        {
            QSizeF pageSize = pageSizeMM(leftIndex);
            PDFReal xPos = -pageSize.width() - m_horizontalSpacingMM * 0.5;
            QRectF rect(xPos, yPos, pageSize.width(), pageSize.height());
            m_layoutItems.emplace_back(blockIndex, leftIndex, -1, rect);
            yPosAdvance = qMax(yPosAdvance, pageSize.height());
            boundingRect = boundingRect.united(rect);
        }

        if (rightIndex != INVALID_PAGE_INDEX)
        {
            QSizeF pageSize = pageSizeMM(rightIndex);
            PDFReal xPos = m_horizontalSpacingMM * 0.5;
            QRectF rect(xPos, yPos, pageSize.width(), pageSize.height());
            m_layoutItems.emplace_back(blockIndex, rightIndex, -1, rect);
            yPosAdvance = qMax(yPosAdvance, pageSize.height());
            boundingRect = boundingRect.united(rect);
        }

        if (yPosAdvance > 0.0)
        {
            yPos += yPosAdvance + m_verticalSpacingMM;
        }
    };

    // Generates block with pages using page indices. If generateBlocks is true, then
    // for each pair of pages, single block is generated, otherwise block containing all
    // pages is generated.
    auto placePagesLeftRightByIndices = [this, &placePagesLeftRight](const std::vector<size_t>& indices, bool generateBlocks)
    {
        Q_ASSERT(indices.size() % 2 == 0);

        PDFReal yPos = 0.0;
        PDFInteger blockIndex = 0;
        QRectF boundingRectangle;

        size_t count = indices.size() / 2;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t leftPageIndex = indices[2 * i];
            const size_t rightPageIndex = indices[2 * i + 1];
            placePagesLeftRight(blockIndex, leftPageIndex, rightPageIndex, yPos, boundingRectangle);

            if (generateBlocks)
            {
                m_blockItems.emplace_back(boundingRectangle);

                // Clear the old data
                yPos = 0.0;
                ++blockIndex;
                boundingRectangle = QRectF();
            }
        }

        if (!generateBlocks)
        {
            // Generate single block for all layed out pages
            m_blockItems.emplace_back(boundingRectangle);
        }
    };

    switch (m_pageLayoutMode)
    {
        case PageLayout::SinglePage:
        {
            // Each block contains single page
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(pageCount);

            // Pages can have different size, so we center them around the center.
            // Block size will equal to the page size.

            for (size_t i = 0; i < pageCount; ++i)
            {
                QSizeF pageSize = pageSizeMM(i);
                QRectF rect(-pageSize.width() * 0.5, -pageSize.height() * 0.5, pageSize.width(), pageSize.height());
                m_layoutItems.emplace_back(i, i, -1, rect);
                m_blockItems.emplace_back(rect);
            }

            break;
        }

        case PageLayout::OneColumn:
        {
            // Single block, one column
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(1);

            PDFReal yPos = 0.0;
            QRectF boundingRectangle;

            for (size_t i = 0; i < pageCount; ++i)
            {
                // Top of current page is at yPos.
                QSizeF pageSize = pageSizeMM(i);
                QRectF rect(-pageSize.width() * 0.5, yPos, pageSize.width(), pageSize.height());
                m_layoutItems.emplace_back(0, i, -1, rect);
                yPos += pageSize.height() + m_verticalSpacingMM;
                boundingRectangle = boundingRectangle.united(rect);
            }

            // Insert the single block with union of bounding rectangles
            m_blockItems.emplace_back(boundingRectangle);

            break;
        }

        case PageLayout::TwoColumnLeft:
        {
            // Pages with number 1, 3, 5, ... are on the left, 2, 4, 6 are on the right.
            // Page indices are numbered from 0, so pages 0, 2, 4 will be on the left,
            // 1, 3, 5 will be on the right.
            // For purposes or paging, "left" pages will be on the left side of y axis (negative x axis),
            // the "right" pages will be on the right side of y axis (positive x axis).

            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(1);

            std::vector<size_t> pageIndices(pageCount, INVALID_PAGE_INDEX);
            std::iota(pageIndices.begin(), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, false);
            break;
        }

        case PageLayout::TwoColumnRight:
        {
            // Similar to previous case, but page sequence start on the right.

            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(1);

            std::vector<size_t> pageIndices(pageCount + 1, INVALID_PAGE_INDEX);
            std::iota(std::next(pageIndices.begin()), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, false);
            break;
        }

        case PageLayout::TwoPagesLeft:
        {
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve((pageCount / 2) + (pageCount % 2));

            std::vector<size_t> pageIndices(pageCount, INVALID_PAGE_INDEX);
            std::iota(pageIndices.begin(), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, true);
            break;
        }

        case PageLayout::TwoPagesRight:
        {
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve((pageCount / 2) + (pageCount % 2));

            std::vector<size_t> pageIndices(pageCount + 1, INVALID_PAGE_INDEX);
            std::iota(std::next(pageIndices.begin()), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, true);
            break;
        }

        case PageLayout::Custom:
        {
            m_layoutItems = m_customLayoutItems;

            // We do not support page rotation for custom layout
            Q_ASSERT(m_pageRotation == PageRotation::None);

            // Assure, that layout items are sorted by block and page group
            auto comparator = [](const LayoutItem& l, const LayoutItem& r)
            {
                return std::tie(l.blockIndex, l.groupIndex) < std::tie(r.blockIndex, r.groupIndex);
            };
            std::stable_sort(m_layoutItems.begin(), m_layoutItems.end(), comparator);

            // Now, compute blocks
            if (!m_layoutItems.empty())
            {
                m_blockItems.reserve(m_layoutItems.back().blockIndex + 1);

                QRectF currentBoundingRect;
                PDFInteger blockIndex = -1;

                for (const LayoutItem& layoutItem : m_layoutItems)
                {
                    if (blockIndex != layoutItem.blockIndex)
                    {
                        blockIndex = layoutItem.blockIndex;

                        if (currentBoundingRect.isValid())
                        {
                            m_blockItems.push_back(LayoutBlock(currentBoundingRect));
                            currentBoundingRect = QRectF();
                        }
                    }

                    currentBoundingRect = currentBoundingRect.united(layoutItem.pageRectMM);
                }

                if (currentBoundingRect.isValid())
                {
                    m_blockItems.push_back(LayoutBlock(currentBoundingRect));
                    currentBoundingRect = QRectF();
                }
            }

            break;
        }

        default:
        {
            Q_ASSERT(false);
            break;
        }
    }

    Q_EMIT drawSpaceChanged();
}

void PDFDrawSpaceController::clear(bool emitSignal)
{
    m_layoutItems.clear();
    m_blockItems.clear();

    if (emitSignal)
    {
        Q_EMIT drawSpaceChanged();
    }
}

PDFDrawWidgetProxy::PDFDrawWidgetProxy(QObject* parent) :
    QObject(parent),
    m_updateDisabled(false),
    m_currentBlock(INVALID_BLOCK_INDEX),
    m_pixelPerMM(PDF_DEFAULT_DPMM),
    m_zoom(1.0),
    m_zoomMode(ZoomMode::Custom),
    m_pixelToDeviceSpaceUnit(0.0),
    m_deviceSpaceUnitToPixel(0.0),
    m_verticalOffset(0),
    m_horizontalOffset(0),
    m_controller(nullptr),
    m_widget(nullptr),
    m_verticalScrollbar(nullptr),
    m_horizontalScrollbar(nullptr),
    m_features(PDFRenderer::getDefaultFeatures()),
    m_compiler(new PDFAsynchronousPageCompiler(this)),
    m_textLayoutCompiler(new PDFAsynchronousTextLayoutCompiler(this)),
    m_rasterizer(new PDFRasterizer(this)),
    m_cacheClearTimer(new QTimer(this)),
    m_rendererEngine(RendererEngine::Blend2D_MultiThread)
{
    m_controller = new PDFDrawSpaceController(this);
    connect(m_controller, &PDFDrawSpaceController::drawSpaceChanged, this, &PDFDrawWidgetProxy::update);
    connect(m_compiler, &PDFAsynchronousPageCompiler::renderingError, this, &PDFDrawWidgetProxy::renderingError);
    connect(m_compiler, &PDFAsynchronousPageCompiler::pageImageChanged, this, &PDFDrawWidgetProxy::pageImageChanged);
    connect(m_textLayoutCompiler, &PDFAsynchronousTextLayoutCompiler::textLayoutChanged, this, &PDFDrawWidgetProxy::onTextLayoutChanged);
    connect(m_cacheClearTimer, &QTimer::timeout, this, &PDFDrawWidgetProxy::performPageCacheClear);
}

PDFDrawWidgetProxy::~PDFDrawWidgetProxy()
{
    // The compilers are children of the proxy - QObject would delete (and stop) them only after
    // this destructor, while their threads still read the proxy (its document, font cache, CMS);
    // they are stopped first (ASan of step 7c of phase 2: a Compare canvas deleted while compiling)
    m_compiler->stop(true);
    m_textLayoutCompiler->stop(true);
}

void PDFDrawWidgetProxy::setDocument(const PDFModifiedDocument& document, std::vector<PDFSignatureVerificationResult> signatureVerificationResult)
{
    // Another activity of the layers of the same document is a change too: the compilers,
    // which read it in their threads, are stopped first
    if (getDocument() != document || getOptionalContentActivity() != document.getOptionalContentActivity())
    {
        m_cacheClearTimer->stop();
        m_scaledImageCache.clear();
        m_compiler->stop(document.hasReset() || document.hasPageContentsChanged());
        m_textLayoutCompiler->stop(document.hasReset() || document.hasPageContentsChanged());

        // The new layout is announced by drawSpaceChanged, whose receiver can close the
        // view: a retired proxy starts no thread and no timer any more
        m_controller->setDocument(document);
        if (PDFDeferredDeletion::isRetired(this))
        {
            return;
        }

        if (PDFOptionalContentActivity* optionalContentActivity = document.getOptionalContentActivity())
        {
            PDFDeferredDeletion::connect(optionalContentActivity, &PDFOptionalContentActivity::optionalContentGroupStateChanged, this, &PDFDrawWidgetProxy::onOptionalContentGroupStateChanged, Qt::UniqueConnection);
        }

        m_compiler->start();
        m_textLayoutCompiler->start();

        if (document)
        {
            m_cacheClearTimer->start(CACHE_CLEAR_TIMEOUT);
        }
    }

    m_signatureVerificationResult = std::move(signatureVerificationResult);
}

void PDFDrawWidgetProxy::init(PDFWidget* widget)
{
    m_widget = widget;
    m_horizontalScrollbar = widget->getHorizontalScrollbar();
    m_verticalScrollbar = widget->getVerticalScrollbar();

    PDFDeferredDeletion::connect(m_horizontalScrollbar, &QScrollBar::valueChanged, this, &PDFDrawWidgetProxy::onHorizontalScrollbarValueChanged);
    PDFDeferredDeletion::connect(m_verticalScrollbar, &QScrollBar::valueChanged, this, &PDFDrawWidgetProxy::onVerticalScrollbarValueChanged);
    connect(this, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFDrawWidgetProxy::updateCompilerActivePages);
    connect(this, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFDrawWidgetProxy::repaintNeeded);
    PDFDeferredDeletion::connect(getCMSManager(), &PDFCMSManager::colorManagementSystemChanged, this, &PDFDrawWidgetProxy::onColorManagementSystemChanged);

    // We must update the draw space - widget has been set
    update();
}

void PDFDrawWidgetProxy::update()
{
    if (m_updateDisabled)
    {
        return;
    }

    // The layout is computed with the updates disabled (the scroll bars changed by it
    // must not update it again). The signal is emitted after the flag is restored: a
    // receiver may change the view again.
    updateLayout();
    Q_EMIT drawSpaceChanged();
}

void PDFDrawWidgetProxy::updateLayout(PDFInteger preferredPageIndex)
{
    PDFBoolGuard guard(m_updateDisabled);

    Q_ASSERT(m_widget);
    Q_ASSERT(m_horizontalScrollbar);
    Q_ASSERT(m_verticalScrollbar);

    QWidget* widget = m_widget->getDrawWidget()->getWidget();

    // First, we must calculate pixel per mm ratio to obtain DPMM (device pixel per mm),
    // we also assume, that zoom is correctly set.
    m_pixelPerMM = getPixelPerMM();

    // Switch to the first block, if we haven't selected any, otherwise fix active
    // block item (select first block available). This must be done before the zoom
    // is calculated - the zoom modes reserve the space of the scrollbars of the
    // current block.
    if (m_controller->getBlockCount() > 0)
    {
        if (m_currentBlock == INVALID_BLOCK_INDEX)
        {
            m_currentBlock = 0;
        }
        else
        {
            m_currentBlock = qBound<PDFInteger>(0, m_currentBlock, m_controller->getBlockCount() - 1);
        }
    }
    else
    {
        m_currentBlock = INVALID_BLOCK_INDEX;
    }

    if (m_zoomMode != ZoomMode::Custom)
    {
        m_zoom = qBound(MIN_ZOOM, getZoomForMode(m_zoomMode, preferredPageIndex), MAX_ZOOM);
    }

    Q_ASSERT(m_zoom > 0.0);
    Q_ASSERT(m_pixelPerMM > 0.0);

    m_deviceSpaceUnitToPixel = m_pixelPerMM * m_zoom;
    m_pixelToDeviceSpaceUnit = 1.0 / m_deviceSpaceUnitToPixel;

    m_layout.clear();

    // Then, create pixel size layout of the pages using the draw space controller
    QRectF rectangle = m_controller->getBlockBoundingRectangle(m_currentBlock);
    if (rectangle.isValid())
    {
        // We must have a valid block
        PDFDrawSpaceController::LayoutItems items = m_controller->getLayoutItems(m_currentBlock);

        m_layout.items.reserve(items.size());
        for (const PDFDrawSpaceController::LayoutItem& item : items)
        {
            m_layout.items.emplace_back(item.pageIndex, item.groupIndex, fromDeviceSpace(item.pageRectMM).toRect());
        }

        // Margin of the page decoration: the canvas around the pages belongs to the
        // block, so it is scrolled with the pages and the pages are placed inside it.
        const int margin = m_pageDecoration.margin;
        m_layout.blockRect = fromDeviceSpace(rectangle).toRect().adjusted(-margin, -margin, margin, margin);
    }

    QSize blockSize = m_layout.blockRect.size();
    QSize widgetSize = widget->size();

    // Horizontal scrollbar
    const int horizontalDifference = blockSize.width() - widgetSize.width();
    if (horizontalDifference > 0)
    {
        m_horizontalScrollbar->setVisible(true);
        m_horizontalScrollbar->setMinimum(0);
        m_horizontalScrollbar->setMaximum(horizontalDifference);
        if (!m_layout.items.empty())
        {
            const LayoutItem& item = m_layout.items.front();
            const int pageStep = qMax(item.pageRect.width(), 1);
            const int singleStep = qMax(pageStep / 10, 1);
            m_horizontalScrollbar->setPageStep(pageStep);
            m_horizontalScrollbar->setSingleStep(singleStep);
        }
        else
        {
            const int pageStep = qMax(widgetSize.width(), 1);
            const int singleStep = qMax(pageStep / 10, 1);
            m_horizontalScrollbar->setPageStep(pageStep);
            m_horizontalScrollbar->setSingleStep(singleStep);
        }

        m_horizontalOffsetRange = Range<PDFInteger>(-horizontalDifference, 0);
        m_horizontalOffset = m_horizontalOffsetRange.bound(m_horizontalOffset);
        m_horizontalScrollbar->setValue(-m_horizontalOffset);
    }
    else
    {
        // We do not need the horizontal scrollbar, because block can be draw onto widget entirely.
        // We set the offset to the half of available empty space.
        m_horizontalScrollbar->setVisible(false);
        m_horizontalOffset = -horizontalDifference / 2;
        m_horizontalOffsetRange = Range<PDFInteger>(m_horizontalOffset);
    }

    // Vertical scrollbar - has two meanings, in block mode, it switches between blocks,
    // in continuous mode, it controls the vertical offset.
    if (isBlockMode())
    {
        size_t blockCount = m_controller->getBlockCount();
        if (blockCount > 0)
        {
            Q_ASSERT(m_currentBlock != INVALID_BLOCK_INDEX);

            m_verticalScrollbar->setVisible(blockCount > 1);
            m_verticalScrollbar->setMinimum(0);
            m_verticalScrollbar->setMaximum(static_cast<int>(blockCount - 1));
            m_verticalScrollbar->setValue(static_cast<int>(m_currentBlock));
            m_verticalScrollbar->setSingleStep(1);
            m_verticalScrollbar->setPageStep(1);
        }
        else
        {
            Q_ASSERT(m_currentBlock == INVALID_BLOCK_INDEX);
            m_verticalScrollbar->setVisible(false);
        }

        // We must fix case, when we can display everything on the widget (we have
        // enough space). Then we will center the page on the widget.
        const int verticalDifference = blockSize.height() - widgetSize.height();
        if (verticalDifference < 0)
        {
            m_verticalOffset = -verticalDifference / 2;
            m_verticalOffsetRange = Range<PDFInteger>(m_verticalOffset);
        }
        else
        {
            m_verticalOffsetRange = Range<PDFInteger>(-verticalDifference, 0);
            m_verticalOffset = m_verticalOffsetRange.bound(m_verticalOffset);
        }
    }
    else
    {
        const int verticalDifference = blockSize.height() - widgetSize.height();
        if (verticalDifference > 0)
        {
            m_verticalScrollbar->setVisible(true);
            m_verticalScrollbar->setMinimum(0);
            m_verticalScrollbar->setMaximum(verticalDifference);

            // We must also calculate single step/page step. Because pages can have different size,
            // we use first page to compute page step.
            if (!m_layout.items.empty())
            {
                const LayoutItem& item = m_layout.items.front();

                // The page step of the decorated pages includes the margin above
                // the first page, so the next page leaves the previous one hidden
                const int pageStep = qMax(item.pageRect.height() + m_pageDecoration.margin, 1);
                const int singleStep = qMax(pageStep / 10, 1);

                m_verticalScrollbar->setPageStep(pageStep);
                m_verticalScrollbar->setSingleStep(singleStep);
            }

            m_verticalOffsetRange = Range<PDFInteger>(-verticalDifference, 0);
            m_verticalOffset = m_verticalOffsetRange.bound(m_verticalOffset);
            m_verticalScrollbar->setValue(-m_verticalOffset);
        }
        else
        {
            m_verticalScrollbar->setVisible(false);
            m_verticalOffset = -verticalDifference / 2;
            m_verticalOffsetRange = Range<PDFInteger>(m_verticalOffset);
        }
    }
}

QTransform PDFDrawWidgetProxy::createPagePointToDevicePointMatrix(const PDFPage* page, const QRectF& rectangle) const
{
    if (m_controller->hasPageViewBoxes() && page && getDocument())
    {
        const size_t index = getDocument()->getCatalog()->getPageIndexFromPageReference(page->getPageReference());
        if (index != PDFCatalog::INVALID_PAGE_INDEX)
        {
            return pageViewMatrix(page, PDFInteger(index), rectangle);
        }
    }
    return pageViewMatrix(page, -1, rectangle);
}

QTransform PDFDrawWidgetProxy::pageViewMatrix(const PDFPage* page, PDFInteger index, const QRectF& rectangle) const
{
    // Internal drawing and hit testing already know the index, including when a
    // page reference is reused or missing. Map the crop directly, without first
    // stretching the original media box to fit the displayed rectangle.
    if (index >= 0 && m_controller->hasPageViewBoxes())
    {
        const auto rotation = getPageRotationCombined(page->getPageRotation(), getPageRotation());
        // Rotate in a unit square before scaling to the rounded device bounds.
        // At quarter turns, the PDF x axis spans the device height, not its width.
        const auto normalized = PDFRenderer::createMediaBoxToDevicePointMatrix(
            getPageViewBox(index), QRectF(0, 0, 1, 1), rotation);
        return normalized * QTransform(rectangle.width(), 0, 0, rectangle.height(), rectangle.left(), rectangle.top());
    }
    QTransform matrix;

    // We want to create transformation from unrotated rectangle
    // to rotated page rectangle.

    QRectF unrotatedRectangle = rectangle;
    switch (m_controller->getPageRotation())
    {
        case PageRotation::None:
            break;

        case PageRotation::Rotate180:
        {
            matrix.translate(rectangle.left(), rectangle.top() + rectangle.bottom());
            matrix.scale(1.0, -1.0);
            matrix.translate(rectangle.width(), 0);
            matrix.scale(-1.0, 1.0);
            matrix.translate(-rectangle.left(), 0);
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.topLeft()).y(), rectangle.bottom()));
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.bottomLeft()).y(), rectangle.top()));
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.topLeft()).x(), rectangle.right()));
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.bottomRight()).x(), rectangle.left()));
            break;
        }

        case PageRotation::Rotate90:
        {
            unrotatedRectangle = rectangle.transposed();
            matrix.translate(rectangle.left(), rectangle.top());
            matrix.rotate(90);
            matrix.translate(-rectangle.left(), -rectangle.top());
            matrix.translate(0, -unrotatedRectangle.height());
            break;
        }

        case PageRotation::Rotate270:
        {
            unrotatedRectangle = rectangle.transposed();
            matrix.translate(rectangle.left(), rectangle.top());
            matrix.rotate(90);
            matrix.translate(-rectangle.left(), -rectangle.top());
            matrix.translate(0, -unrotatedRectangle.height());
            matrix.translate(0.0, unrotatedRectangle.top() + unrotatedRectangle.bottom());
            matrix.scale(1.0, -1.0);
            matrix.translate(unrotatedRectangle.left() + unrotatedRectangle.right(), 0.0);
            matrix.scale(-1.0, 1.0);
            break;
        }

        default:
            break;
    }

    return PDFRenderer::createPagePointToDevicePointMatrix(page, unrotatedRectangle) * matrix;
}

void PDFDrawWidgetProxy::draw(QPainter* painter, QRect rect)
{
    // Jakub Melka: the whole repaint is a single drawing pass of the cache of the
    // downscaled images. The pass must wrap this function and not drawPages - the
    // magnifier tool draws the pages a second time, at a different zoom, from
    // drawPostRendering below, and the images downscaled for both of the zooms
    // must survive the same frame.
    PDFScaledImageCache::DrawingPassGuard scaledImageCacheGuard(&m_scaledImageCache);

    drawPages(painter, rect, m_features);

    // Jakub Melka: we must iterate over a copy of the draw interfaces. A draw
    // interface can activate or deactivate a tool while it is drawing (which
    // registers or unregisters a draw interface), and that would invalidate
    // the iterators of the set we are iterating over.
    for (IDocumentDrawInterface* drawInterface : getDrawInterfaces())
    {
        painter->save();
        drawInterface->drawPostRendering(painter, rect);
        painter->restore();
    }
}

std::vector<IDocumentDrawInterface*> PDFDrawWidgetProxy::getDrawInterfaces() const
{
    return std::vector<IDocumentDrawInterface*>(m_drawInterfaces.cbegin(), m_drawInterfaces.cend());
}

QColor PDFDrawWidgetProxy::getPaperColor()
{
    QColor paperColor = getCMSManager()->getCurrentCMS()->getPaperColor();
    PDFColorConvertor colorConvertor = getCMSManager()->getColorConvertor();
    PDFRenderer::applyFeaturesToColorConvertor(getFeatures(), colorConvertor);

    paperColor = colorConvertor.convert(paperColor, true, false);
    return paperColor;
}

PDFViewColors PDFViewColors::getDefaultColors()
{
    PDFViewColors colors;
    colors.canvas = PDFWidgetUtils::isDarkTheme() ? QColor(34, 34, 34) : QColor(Qt::lightGray);

    const QPalette palette = QGuiApplication::palette();
    colors.selection = palette.color(QPalette::Highlight);
    colors.selectionText = palette.color(QPalette::HighlightedText);
    return colors;
}

PDFViewColors PDFViewColors::getColors(const PDFFormManager* formManager)
{
    const PDFWidgetFormManager* widgetFormManager = dynamic_cast<const PDFWidgetFormManager*>(formManager);
    if (widgetFormManager && widgetFormManager->getProxy())
    {
        return widgetFormManager->getProxy()->getViewColors();
    }
    return getDefaultColors();
}

void PDFDrawWidgetProxy::setViewColors(const PDFViewColors& colors)
{
    if (m_viewColors != colors)
    {
        m_viewColors = colors;
        Q_EMIT repaintNeeded();
    }
}

PDFViewColors PDFDrawWidgetProxy::getViewColors() const
{
    return m_viewColors.has_value() ? *m_viewColors : PDFViewColors::getDefaultColors();
}

void PDFDrawWidgetProxy::setPageDecoration(const PDFPageDecoration& decoration)
{
    // The decoration comes from the application, but its values are bounded anyway,
    // so a wrong value cannot make the layout or the picture of the shadow huge
    PDFPageDecoration boundedDecoration = decoration;
    boundedDecoration.margin = qBound(0, decoration.margin, MAX_PAGE_MARGIN);
    boundedDecoration.shadowBlur = qIsFinite(decoration.shadowBlur) ? qBound(0.0, decoration.shadowBlur, MAX_PAGE_SHADOW_BLUR) : 0.0;
    const PDFReal offsetX = decoration.shadowOffset.x();
    const PDFReal offsetY = decoration.shadowOffset.y();
    boundedDecoration.shadowOffset = QPointF(qIsFinite(offsetX) ? qBound(-MAX_PAGE_SHADOW_OFFSET, offsetX, MAX_PAGE_SHADOW_OFFSET) : 0.0,
                                             qIsFinite(offsetY) ? qBound(-MAX_PAGE_SHADOW_OFFSET, offsetY, MAX_PAGE_SHADOW_OFFSET) : 0.0);

    if (m_pageDecoration == boundedDecoration)
    {
        return;
    }

    const bool isMarginChanged = m_pageDecoration.margin != boundedDecoration.margin;
    m_pageDecoration = boundedDecoration;
    m_pageShadowTile = QImage();

    if (isMarginChanged && m_widget)
    {
        // The layout, the scroll ranges and the fit zoom depend on the margin
        update();
    }

    Q_EMIT repaintNeeded();
}

PDFReal PDFDrawWidgetProxy::getPageShadowExtent(PDFReal blur)
{
    // The blur is twice the standard deviation, the shadow is invisible
    // in the distance of the blur (its alpha is below 2.5 % there)
    return qMax(1.0, std::ceil(blur));
}

QImage PDFDrawWidgetProxy::createPageShadowTile(PDFReal blur, const QColor& color, PDFReal devicePixelRatio)
{
    constexpr int MAX_TILE_SIZE = 2048;

    if (!qIsFinite(blur) || !qIsFinite(devicePixelRatio) || devicePixelRatio <= 0.0 || !color.isValid())
    {
        return QImage();
    }

    // The tile is a square of the size 6 * extent, the shadow rectangle is its middle
    // of the size 4 * extent. A quarter of the tile is a corner of the shadow and the
    // middle row / column is an edge - the rectangle is wide enough (four standard
    // deviations to each side), so the edge is the edge of an infinite rectangle.
    const PDFReal extent = getPageShadowExtent(blur) * devicePixelRatio;
    const PDFReal cornerSize = std::ceil(3.0 * extent);
    if (cornerSize * 2.0 > MAX_TILE_SIZE)
    {
        return QImage();
    }

    const int corner = qMax(1, int(cornerSize));
    const int size = 2 * corner;

    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
    {
        return QImage();
    }
    image.fill(Qt::transparent);

    // Gaussian blur of a rectangle is a product of the blurred edges in both
    // directions, a blurred edge is given by the error function
    const PDFReal sigma = qMax(blur * devicePixelRatio * 0.5, 0.01);
    const PDFReal scale = 1.0 / (sigma * std::sqrt(2.0));
    const PDFReal rectangleStart = corner - 2.0 * extent;
    const PDFReal rectangleEnd = corner + 2.0 * extent;

    std::vector<PDFReal> profile(size, 0.0);
    for (int i = 0; i < size; ++i)
    {
        const PDFReal x = i + 0.5;
        profile[i] = 0.5 * (std::erf((x - rectangleStart) * scale) - std::erf((x - rectangleEnd) * scale));
    }

    const int red = color.red();
    const int green = color.green();
    const int blue = color.blue();
    const PDFReal opacity = color.alphaF();

    for (int y = 0; y < size; ++y)
    {
        QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < size; ++x)
        {
            const int alpha = qBound(0, qRound(profile[x] * profile[y] * opacity * 255.0), 255);
            line[x] = qPremultiply(qRgba(red, green, blue, alpha));
        }
    }

    image.setDevicePixelRatio(devicePixelRatio);
    return image;
}

void PDFDrawWidgetProxy::drawPageShadows(QPainter* painter, QRect rect)
{
    if (!m_pageDecoration.hasShadow() || m_layout.items.empty())
    {
        return;
    }

    const QPaintDevice* device = painter->device();
    const PDFReal devicePixelRatio = device ? device->devicePixelRatioF() : 1.0;
    if (m_pageShadowTile.isNull() || !qFuzzyCompare(m_pageShadowTile.devicePixelRatio(), devicePixelRatio))
    {
        m_pageShadowTile = createPageShadowTile(m_pageDecoration.shadowBlur, m_pageDecoration.shadowColor, devicePixelRatio);
    }

    if (m_pageShadowTile.isNull())
    {
        return;
    }

    const PDFReal extent = getPageShadowExtent(m_pageDecoration.shadowBlur);

    for (const LayoutItem& item : m_layout.items)
    {
        // Pages without the paper (overlays of other pages) have no shadow
        if (!getGroupInfo(item.groupIndex).drawPaper)
        {
            continue;
        }

        const QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        const QRectF shadowRect = QRectF(placedRect).translated(m_pageDecoration.shadowOffset).adjusted(-extent, -extent, extent, extent);
        if (!shadowRect.intersects(rect) || shadowRect.isEmpty())
        {
            continue;
        }

        drawShadowTile(painter, m_pageShadowTile, shadowRect);
    }
}

void PDFDrawWidgetProxy::drawShadow(QPainter* painter, const QRectF& rect, const QColor& color, PDFReal blur)
{
    if (!painter || !color.isValid() || color.alpha() == 0 || !rect.isValid() || !qIsFinite(blur))
    {
        return;
    }

    const QPaintDevice* device = painter->device();
    const PDFReal devicePixelRatio = device ? device->devicePixelRatioF() : 1.0;
    const PDFReal boundedBlur = qBound(0.0, blur, MAX_PAGE_SHADOW_BLUR);
    const QImage tile = createPageShadowTile(boundedBlur, color, devicePixelRatio);
    if (tile.isNull())
    {
        return;
    }

    const PDFReal extent = getPageShadowExtent(boundedBlur);
    drawShadowTile(painter, tile, rect.adjusted(-extent, -extent, extent, extent));
}

void PDFDrawWidgetProxy::drawShadowTile(QPainter* painter, const QImage& tile, const QRectF& shadowRect)
{
    const PDFReal devicePixelRatio = tile.devicePixelRatio();
    const int tileSize = tile.width();
    const int tileCorner = tileSize / 2;
    const PDFReal corner = tileCorner / devicePixelRatio;

    // Corners and edges of the tile (nine-slice), the middle is below the page.
    // A small page takes smaller corners, the corners never overlap.
    const PDFReal cornerWidth = qMin(corner, shadowRect.width() * 0.5);
    const PDFReal cornerHeight = qMin(corner, shadowRect.height() * 0.5);
    const PDFReal sourceWidth = cornerWidth * devicePixelRatio;
    const PDFReal sourceHeight = cornerHeight * devicePixelRatio;
    const PDFReal left = shadowRect.left();
    const PDFReal top = shadowRect.top();
    const PDFReal right = shadowRect.right();
    const PDFReal bottom = shadowRect.bottom();
    const PDFReal edgeWidth = shadowRect.width() - 2.0 * cornerWidth;
    const PDFReal edgeHeight = shadowRect.height() - 2.0 * cornerHeight;

    painter->drawImage(QRectF(left, top, cornerWidth, cornerHeight), tile, QRectF(0.0, 0.0, sourceWidth, sourceHeight));
    painter->drawImage(QRectF(right - cornerWidth, top, cornerWidth, cornerHeight), tile, QRectF(tileSize - sourceWidth, 0.0, sourceWidth, sourceHeight));
    painter->drawImage(QRectF(left, bottom - cornerHeight, cornerWidth, cornerHeight), tile, QRectF(0.0, tileSize - sourceHeight, sourceWidth, sourceHeight));
    painter->drawImage(QRectF(right - cornerWidth, bottom - cornerHeight, cornerWidth, cornerHeight), tile, QRectF(tileSize - sourceWidth, tileSize - sourceHeight, sourceWidth, sourceHeight));

    if (edgeWidth > 0.0)
    {
        painter->drawImage(QRectF(left + cornerWidth, top, edgeWidth, cornerHeight), tile, QRectF(tileCorner - 1, 0.0, 1.0, sourceHeight));
        painter->drawImage(QRectF(left + cornerWidth, bottom - cornerHeight, edgeWidth, cornerHeight), tile, QRectF(tileCorner - 1, tileSize - sourceHeight, 1.0, sourceHeight));
    }

    if (edgeHeight > 0.0)
    {
        painter->drawImage(QRectF(left, top + cornerHeight, cornerWidth, edgeHeight), tile, QRectF(0.0, tileCorner - 1, sourceWidth, 1.0));
        painter->drawImage(QRectF(right - cornerWidth, top + cornerHeight, cornerWidth, edgeHeight), tile, QRectF(tileSize - sourceWidth, tileCorner - 1, sourceWidth, 1.0));
    }
}

void PDFDrawWidgetProxy::drawPages(QPainter* painter, QRect rect, PDFRenderer::Features features)
{
    // The canvas of the application (setViewColors), or the gray of a view without it
    QColor backgroundColor = m_viewColors.has_value() ? m_viewColors->canvas : PDFViewColors::getDefaultColors().canvas;

    painter->fillRect(rect, backgroundColor);
    QTransform baseMatrix = painter->worldTransform();

    // Shadows of the page decoration are drawn first, so a shadow of a page never
    // covers the neighboring page, when the pages are near to each other
    drawPageShadows(painter, rect);

    // Use current paper color (it can be a bit different from white)
    QColor paperColor = getPaperColor();

    // Color management system
    PDFCMSPointer cms = getCMSManager()->getCurrentCMS();
    PDFColorConvertor convertor = cms->getColorConvertor();
    PDFRenderer::applyFeaturesToColorConvertor(features, convertor);

    // Iterate trough pages and display them on the painter device
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(rect))
        {
            GroupInfo groupInfo = getGroupInfo(item.groupIndex);

            // Clear the page space by paper color
            if (groupInfo.drawPaper)
            {
                painter->fillRect(placedRect, paperColor);
            }

            const PDFPrecompiledPage* compiledPage = m_compiler->getCompiledPage(item.pageIndex, PDFAsynchronousPageCompiler::CompileMode::Viewport);
            const bool isCompiledPageValid = compiledPage && compiledPage->isValid();
            const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(item.pageIndex);

            // Jakub Melka: the draw interfaces are asked to draw the page even when the
            // page has not been compiled yet. They draw their own graphics - previews of
            // the created elements, annotations - which do not depend
            // on the compiled page, so they must not disappear while the page is compiled.
            if (page)
            {
                QElapsedTimer timer;
                timer.start();

                // The PDF crop box is unchanged. Clip all paint passes, including
                // previews and annotation overlays, to the smaller displayed page.
                const bool clipped = m_controller->hasPageViewBoxes();
                if (clipped)
                {
                    painter->save();
                    painter->setClipRect(placedRect, Qt::IntersectClip);
                }
                QTransform matrix = QTransform(pageViewMatrix(page, item.pageIndex, placedRect)) * baseMatrix;
                PDFTextLayoutGetter layoutGetter = m_textLayoutCompiler->getTextLayoutLazy(item.pageIndex);

                if (isCompiledPageValid)
                {
                    compiledPage->draw(painter, page->getCropBox(), matrix, features, groupInfo.transparency, &m_scaledImageCache);
                }

                else if (const auto preview = m_compiler->getPreview(item.pageIndex))
                {
                    // Paint temporary pixels only. Annotations and editing
                    // continue to receive only a fully compiled page.
                    preview->draw(painter, page->getCropBox(), matrix, features, groupInfo.transparency);
                }

                // Draw text blocks/text lines, if it is enabled
                if (features.testFlag(PDFRenderer::DebugTextBlocks))
                {
                    m_textLayoutCompiler->makeTextLayout();
                    const PDFTextLayout& layout = layoutGetter;
                    const PDFTextBlocks& textBlocks = layout.getTextBlocks();

                    painter->save();
                    painter->setFont(m_widget->font());
                    painter->setPen(Qt::red);
                    painter->setBrush(QColor(255, 0, 0, 128));

                    QFontMetricsF fontMetrics(painter->font(), painter->device());
                    int blockIndex = 1;
                    for (const PDFTextBlock& block : textBlocks)
                    {
                        QString blockNumber = QString::number(blockIndex++);

                        painter->drawPath(matrix.map(block.getBoundingBox().toPath()));
                        painter->drawText(matrix.map(block.getTopLeft()) - QPointF(fontMetrics.horizontalAdvance(blockNumber), 0), blockNumber, Qt::TextSingleLine, 0);
                    }

                    painter->restore();
                }
                if (features.testFlag(PDFRenderer::DebugTextLines))
                {
                    m_textLayoutCompiler->makeTextLayout();
                    const PDFTextLayout& layout = layoutGetter;
                    const PDFTextBlocks& textBlocks = layout.getTextBlocks();

                    painter->save();
                    painter->setFont(m_widget->font());
                    painter->setPen(Qt::green);
                    painter->setBrush(QColor(0, 255, 0, 128));

                    QFontMetricsF fontMetrics(painter->font(), painter->device());
                    int lineIndex = 1;
                    for (const PDFTextBlock& block : textBlocks)
                    {
                        for (const PDFTextLine& line : block.getLines())
                        {
                            QString lineNumber = QString::number(lineIndex++);

                            painter->drawPath(matrix.map(line.getBoundingBox().toPath()));
                            painter->drawText(matrix.map(line.getTopLeft()) - QPointF(fontMetrics.horizontalAdvance(lineNumber), 0), lineNumber, Qt::TextSingleLine, 0);
                        }
                    }

                    painter->restore();
                }

                QList<PDFRenderError> drawInterfaceErrors;
                if (!features.testFlag(PDFRenderer::DenyExtraGraphics))
                {
                    for (IDocumentDrawInterface* drawInterface : getDrawInterfaces())
                    {
                        painter->save();
                        drawInterface->drawPage(painter, item.pageIndex, compiledPage, layoutGetter, matrix, convertor, drawInterfaceErrors);
                        painter->restore();
                    }
                }

                if (clipped)
                {
                    painter->restore();
                }
                const qint64 drawTimeNS = timer.nsecsElapsed();

                // Draw rendering times
                if (isCompiledPageValid && features.testFlag(PDFRenderer::DisplayTimes))
                {
                    QFont font = m_widget->font();
                    font.setPointSize(12);

                    auto formatDrawTime = [](qint64 nanoseconds)
                    {
                        PDFReal miliseconds = nanoseconds / 1000000.0;
                        return QString::number(miliseconds, 'f', 3);
                    };

                    QFontMetrics fontMetrics(font);
                    const int lineSpacing = fontMetrics.lineSpacing();

                    painter->save();
                    painter->setPen(Qt::red);
                    painter->setFont(font);
                    painter->translate(placedRect.topLeft());
                    painter->translate(placedRect.width() / 20.0, placedRect.height() / 20.0); // Offset

                    painter->setBackground(QBrush(Qt::white));
                    painter->setBackgroundMode(Qt::OpaqueMode);
                    painter->drawText(0, 0, PDFTranslationContext::tr("Compile time:    %1 [ms]").arg(formatDrawTime(compiledPage->getCompilingTimeNS())));
                    painter->translate(0, lineSpacing);
                    painter->drawText(0, 0, PDFTranslationContext::tr("Draw time:       %1 [ms]").arg(formatDrawTime(drawTimeNS)));

                    painter->restore();
                }

                QList<PDFRenderError> errors = isCompiledPageValid ? compiledPage->getErrors() : QList<PDFRenderError>();
                if (!errors.empty() || !drawInterfaceErrors.empty())
                {
                    if (!drawInterfaceErrors.isEmpty())
                    {
                        errors.append(drawInterfaceErrors);
                    }
                    Q_EMIT renderingError(item.pageIndex, qMove(errors));
                }
            }
        }
    }
}

QImage PDFDrawWidgetProxy::drawThumbnailImage(PDFInteger pageIndex, int pixelSize) const
{
    QImage image;
    if (!m_controller->getDocument())
    {
        // No thumbnail - return empty image
        return image;
    }

    if (const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(pageIndex))
    {
        QRectF pageRect = page->getRotatedMediaBox();
        QSizeF pageSize = pageRect.size();
        pageSize.scale(pixelSize, pixelSize, Qt::KeepAspectRatio);
        QSize imageSize = pageSize.toSize();

        if (imageSize.isValid())
        {
            // Jakub Melka: thumbnails are independent on the displayed area, so their
            // compilation must not be canceled by scrolling of the main draw widget.
            const PDFPrecompiledPage* compiledPage = m_compiler->getCompiledPage(pageIndex, PDFAsynchronousPageCompiler::CompileMode::Persistent);
            if (compiledPage && compiledPage->isValid())
            {
                // Rasterize the image.
                PDFCMSPointer cms = getCMSManager()->getCurrentCMS();
                image = m_rasterizer->render(pageIndex, page, compiledPage, imageSize, m_features, m_widget->getAnnotationManager(), cms.data(), PageRotation::None);
            }

            if (image.isNull())
            {
                image = QImage(imageSize, QImage::Format_RGBA8888_Premultiplied);
                image.fill(Qt::white);
            }
        }
    }

    return image;
}

std::vector<PDFInteger> PDFDrawWidgetProxy::getPagesIntersectingRect(QRect rect) const
{
    std::vector<PDFInteger> pages;

    // We assume, that no more, than 32 pages will be displayed in the rectangle
    pages.reserve(32);

    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(rect))
        {
            pages.push_back(item.pageIndex);
        }
    }
    std::sort(pages.begin(), pages.end());

    return pages;
}

std::vector<PDFInteger> PDFDrawWidgetProxy::getActivePages() const
{
    return getActivePages(m_widget->getDrawWidget()->getCurrentPages());
}

std::vector<PDFInteger> PDFDrawWidgetProxy::getActivePages(const std::vector<PDFInteger>& visiblePages) const
{
    if (visiblePages.empty() || !getDocument() || getPageLayout() == PageLayout::Custom)
    {
        return visiblePages;
    }

    // Keep both edges eligible so a small reversal of the scroll direction
    // does not cancel an image that is about to be shown again.
    const PDFInteger pageCount = getDocument()->getCatalog()->getPageCount();
    std::vector<PDFInteger> activePages;
    activePages.reserve(visiblePages.size() + 2 * PREFETCH_PAGE_COUNT);
    for (PDFInteger i = qMax(PDFInteger(0), visiblePages.front() - PREFETCH_PAGE_COUNT); i < visiblePages.front(); ++i)
    {
        activePages.push_back(i);
    }
    activePages.insert(activePages.end(), visiblePages.begin(), visiblePages.end());
    for (PDFInteger i = visiblePages.back() + 1; i < pageCount && i - visiblePages.back() <= PREFETCH_PAGE_COUNT; ++i)
    {
        activePages.push_back(i);
    }
    return activePages;
}

PDFInteger PDFDrawWidgetProxy::getPageUnderPoint(QPointF point, QPointF* pagePoint) const
{
    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        const QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());

        // The page contains the pixels of its right and bottom edges too
        // (a closed rectangle, as the integer rectangle extended by one pixel was). The
        // point is mapped exactly by the matrix, by which the page is drawn (getSnapshot) -
        // QTransform::map(QPoint) would round the page point to whole points of the page,
        // a step of 4 pixels at the zoom 300 %.
        const QRectF placedRectF(placedRect);
        if (point.x() >= placedRectF.left() && point.x() <= placedRectF.right() &&
            point.y() >= placedRectF.top() && point.y() <= placedRectF.bottom())
        {
            if (pagePoint)
            {
                const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(item.pageIndex);
                QTransform matrix = pageViewMatrix(page, item.pageIndex, placedRect).inverted();
                *pagePoint = matrix.map(point);
            }

            return item.pageIndex;
        }
    }

    return -1;
}

PDFWidgetSnapshot PDFDrawWidgetProxy::getSnapshot() const
{
    PDFWidgetSnapshot snapshot;

    // Get the viewport
    QRect viewport = getWidget()->rect();

    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(viewport))
        {
            const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(item.pageIndex);

            PDFWidgetSnapshot::SnapshotItem snapshotItem;
            snapshotItem.rect = placedRect;
            snapshotItem.pageIndex = item.pageIndex;
            snapshotItem.compiledPage = m_compiler->getCompiledPage(item.pageIndex, PDFAsynchronousPageCompiler::CompileMode::None);
            snapshotItem.pageToDeviceMatrix = pageViewMatrix(page, item.pageIndex, placedRect);
            snapshot.items.emplace_back(qMove(snapshotItem));
        }
    }

    return snapshot;
}

void PDFDrawWidgetProxy::setGroupTransparency(PDFInteger groupIndex, bool drawPaper, PDFReal transparency)
{
    GroupInfo groupInfo;
    groupInfo.drawPaper = drawPaper;
    groupInfo.transparency = transparency;

    if (groupInfo == GroupInfo())
    {
        m_groupInfos.erase(groupIndex);
    }
    else
    {
        m_groupInfos[groupIndex] = std::move(groupInfo);
    }
}

QRect PDFDrawWidgetProxy::getPagesIntersectingRectBoundingBox(QRect rect) const
{
    QRect resultRect;

    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(rect))
        {
            resultRect = resultRect.united(placedRect);
        }
    }

    return resultRect;
}

void PDFDrawWidgetProxy::performOperation(Operation operation)
{
    switch (operation)
    {
        case NavigateDocumentStart:
        {
            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(0);
            }
            break;
        }

        case NavigateDocumentEnd:
        {
            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(m_verticalScrollbar->maximum());
            }
            break;
        }

        case NavigateNextPage:
        {
            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(m_verticalScrollbar->value() + m_verticalScrollbar->pageStep());
            }
            break;
        }

        case NavigatePreviousPage:
        {
            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(m_verticalScrollbar->value() - m_verticalScrollbar->pageStep());
            }
            break;
        }

        case NavigateNextStep:
        {
            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(m_verticalScrollbar->value() + m_verticalScrollbar->singleStep());
            }
            break;
        }

        case NavigatePreviousStep:
        {
            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(m_verticalScrollbar->value() - m_verticalScrollbar->singleStep());
            }
            break;
        }

        case ZoomIn:
        {
            zoom(m_zoom * ZOOM_STEP);
            break;
        }

        case ZoomOut:
        {
            zoom(m_zoom / ZOOM_STEP);
            break;
        }

        case ZoomFit:
        {
            applyZoomMode(ZoomMode::Fit);
            break;
        }

        case ZoomFitWidth:
        {
            applyZoomMode(ZoomMode::FitWidth);
            break;
        }

        case ZoomFitHeight:
        {
            applyZoomMode(ZoomMode::FitHeight);
            break;
        }

        case RotateRight:
        {
            m_controller->setPageRotation(getPageRotationRotatedRight(m_controller->getPageRotation()));
            break;
        }

        case RotateLeft:
        {
            m_controller->setPageRotation(getPageRotationRotatedLeft(m_controller->getPageRotation()));
            break;
        }

        default:
        {
            Q_ASSERT(false);
            break;
        }
    }
}

QPoint PDFDrawWidgetProxy::scrollByPixels(QPoint offset)
{
    PDFInteger oldHorizontalOffset = m_horizontalOffset;
    PDFInteger oldVerticalOffset = m_verticalOffset;

    setHorizontalOffset(m_horizontalOffset + offset.x());
    setVerticalOffset(m_verticalOffset + offset.y());

    return QPoint(m_horizontalOffset - oldHorizontalOffset, m_verticalOffset - oldVerticalOffset);
}

void PDFDrawWidgetProxy::zoom(PDFReal zoom, std::optional<QPointF> widgetPosition)
{
    m_zoomMode = ZoomMode::Custom;
    zoomImpl(zoom, widgetPosition);
}

void PDFDrawWidgetProxy::zoomImpl(PDFReal zoom, std::optional<QPointF> widgetPosition, PDFInteger preferredPageIndex)
{
    const PDFReal clampedZoom = qBound(MIN_ZOOM, zoom, MAX_ZOOM);
    if (m_zoom != clampedZoom)
    {
        if (widgetPosition.has_value())
        {
            QPointF point = widgetPosition.value();

            const PDFReal posX = (m_horizontalOffset - point.x()) * m_pixelToDeviceSpaceUnit;
            const PDFReal posY = (m_verticalOffset - point.y()) * m_pixelToDeviceSpaceUnit;

            m_zoom = clampedZoom;

            update();

            const PDFReal hp = posX / m_pixelToDeviceSpaceUnit + point.x();
            const PDFReal vp = posY / m_pixelToDeviceSpaceUnit + point.y();

            setHorizontalOffset(hp);
            setVerticalOffset(vp);
        }
        else
        {
            const PDFReal oldHorizontalOffsetMM = m_horizontalOffset * m_pixelToDeviceSpaceUnit;
            const PDFReal oldVerticalOffsetMM = m_verticalOffset * m_pixelToDeviceSpaceUnit;

            m_zoom = clampedZoom;

            // During navigation the old page is still on screen. Recompute the
            // layout for the requested page, which may have different margins.
            if (!m_updateDisabled)
            {
                updateLayout(preferredPageIndex);
                Q_EMIT drawSpaceChanged();
            }

            // Try to restore offsets, so we are in the same place
            setHorizontalOffset(oldHorizontalOffsetMM * m_deviceSpaceUnitToPixel);
            setVerticalOffset(oldVerticalOffsetMM * m_deviceSpaceUnitToPixel);
        }
    }
}

std::optional<PDFDrawWidgetProxy::ZoomHint> PDFDrawWidgetProxy::getZoomFitHint() const
{
    switch (m_zoomMode)
    {
        case ZoomMode::Fit:
            return ZoomHint::Fit;

        case ZoomMode::FitWidth:
            return ZoomHint::FitWidth;

        case ZoomMode::FitHeight:
            return ZoomHint::FitHeight;

        case ZoomMode::Custom:
            break;
    }

    return std::nullopt;
}

QScreen* PDFDrawWidgetProxy::getCurrentScreen() const
{
    if (m_widget)
    {
        if (QScreen* screen = m_widget->screen())
        {
            return screen;
        }
    }

    return QGuiApplication::primaryScreen();
}

PDFReal PDFDrawWidgetProxy::getPixelPerMM() const
{
    QScreen* screen = getCurrentScreen();

    if (!screen)
    {
        return PDF_DEFAULT_DPMM;
    }

    const QSizeF physicalSize = screen->physicalSize();
    const QSizeF pixelSize = screen->size();

    if (!(physicalSize.width() > 0.0) || !(pixelSize.width() > 0.0))
    {
        // Screen does not report a usable physical size (this happens on Windows,
        // when the monitor does not provide a valid EDID)
        return PDF_DEFAULT_DPMM;
    }

    PDFReal pixelPerMM = pixelSize.width() / physicalSize.width();

    // Are we using logical pixels instead of physical ones?
    if (m_features.testFlag(PDFRenderer::LogicalSizeZooming))
    {
        const qreal ldpi = screen->logicalDotsPerInch();
        const qreal pdpi = screen->physicalDotsPerInch();

        if (pdpi > 0.0)
        {
            const qreal ratioLogicalToPhysical = ldpi / pdpi;
            pixelPerMM *= ratioLogicalToPhysical;
        }
    }

    return (pixelPerMM > 0.0) ? pixelPerMM : PDF_DEFAULT_DPMM;
}

QSizeF PDFDrawWidgetProxy::getViewportSize(bool verticalScrollbar, bool horizontalScrollbar) const
{
    if (!m_widget)
    {
        return QSizeF();
    }

    // Draw widget and both scrollbars are placed in a grid layout without any margins
    // or spacing, so the whole widget area is available for the pages, decreased by the
    // scrollbars which are visible. An application can give them no space by their maximum
    // size (a presentation), they still switch the blocks and scroll then.
    QSizeF size = m_widget->size();

    if (verticalScrollbar && m_verticalScrollbar)
    {
        size.rwidth() -= m_verticalScrollbar->sizeHint().boundedTo(m_verticalScrollbar->maximumSize()).width();
    }

    if (horizontalScrollbar && m_horizontalScrollbar)
    {
        size.rheight() -= m_horizontalScrollbar->sizeHint().boundedTo(m_horizontalScrollbar->maximumSize()).height();
    }

    return size;
}

PDFReal PDFDrawWidgetProxy::getZoomToFitSize(ZoomHint hint, QSizeF referenceSizeMM) const
{
    if (!m_widget || !referenceSizeMM.isValid() ||
        qFuzzyIsNull(referenceSizeMM.width()) || qFuzzyIsNull(referenceSizeMM.height()))
    {
        // Return default 100% zoom
        return 1.0;
    }

    const PDFReal pixelPerMM = getPixelPerMM();
    const QSizeF blockSizeMM = m_controller->getBlockBoundingRectangle(m_currentBlock).size();

    // Scrollbars take the space away from the viewport and the zoom depends on the viewport
    // size. We must not derive the prediction from the scrollbars which are visible right now -
    // a scrollbar appearing would lower the zoom, the lower zoom would hide the scrollbar again
    // and the layout would oscillate. We start without the scrollbars instead and we only add
    // them, we never remove them. This converges in at most three steps and in the worst case
    // the space of both scrollbars is reserved (so nothing is clipped).
    bool isVerticalScrollbarVisible = isBlockMode() && m_controller->getBlockCount() > 1;
    bool isHorizontalScrollbarVisible = false;

    PDFReal zoom = 1.0;

    for (int i = 0; i < 3; ++i)
    {
        const QSizeF viewportSize = getViewportSize(isVerticalScrollbarVisible, isHorizontalScrollbarVisible);

        // The margin of the page decoration around the pages stays free
        const PDFReal decorationMargin = 2.0 * m_pageDecoration.margin;
        const PDFReal availableWidth = qMax(viewportSize.width() - FIT_MARGIN_PIXELS - decorationMargin, FIT_MARGIN_PIXELS);
        const PDFReal availableHeight = qMax(viewportSize.height() - FIT_MARGIN_PIXELS - decorationMargin, FIT_MARGIN_PIXELS);

        const PDFReal widthHint = availableWidth / (referenceSizeMM.width() * pixelPerMM);
        const PDFReal heightHint = availableHeight / (referenceSizeMM.height() * pixelPerMM);

        switch (hint)
        {
            case ZoomHint::Fit:
                zoom = qMin(widthHint, heightHint);
                break;

            case ZoomHint::FitWidth:
                zoom = widthHint;
                break;

            case ZoomHint::FitHeight:
                zoom = heightHint;
                break;

            default:
                Q_ASSERT(false);
                break;
        }

        if (!blockSizeMM.isValid())
        {
            break;
        }

        // Which scrollbars will be shown by the update for this zoom? In the block mode,
        // the vertical scrollbar switches the blocks, so it does not depend on the zoom.
        const PDFReal blockWidth = blockSizeMM.width() * zoom * pixelPerMM + decorationMargin;
        const PDFReal blockHeight = blockSizeMM.height() * zoom * pixelPerMM + decorationMargin;

        const bool needsVerticalScrollbar = isVerticalScrollbarVisible ||
                                            (!isBlockMode() && blockHeight > viewportSize.height());
        const bool needsHorizontalScrollbar = isHorizontalScrollbarVisible ||
                                              (blockWidth > viewportSize.width());

        if (needsVerticalScrollbar == isVerticalScrollbarVisible &&
            needsHorizontalScrollbar == isHorizontalScrollbarVisible)
        {
            break;
        }

        isVerticalScrollbarVisible = needsVerticalScrollbar;
        isHorizontalScrollbarVisible = needsHorizontalScrollbar;
    }

    return zoom;
}

PDFReal PDFDrawWidgetProxy::getZoomHintForPage(ZoomHint hint, PDFInteger pageIndex) const
{
    pageIndex = getPreferredPageForZoom(pageIndex);

    QSizeF referenceSize;
    if (pageIndex >= 0)
    {
        referenceSize = m_controller->getFitSize(pageIndex);
    }

    if (!referenceSize.isValid())
    {
        referenceSize = m_controller->getReferenceBoundingBox();
    }

    return getZoomToFitSize(hint, referenceSize);
}

void PDFDrawWidgetProxy::goToPage(PDFInteger pageIndex)
{
    if (m_zoomMode != ZoomMode::Custom)
    {
        applyZoomMode(m_zoomMode, pageIndex);
    }

    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);

    if (layoutItem.isValid())
    {
        // We have found our page, navigate onto it
        if (isBlockMode())
        {
            setBlockIndex(layoutItem.blockIndex);
        }
        else
        {
            QRect rect = fromDeviceSpace(layoutItem.pageRectMM).toRect();
            const int margin = m_pageDecoration.margin;
            if (margin > 0)
            {
                // The margin of the page decoration stays visible above the page,
                // but never more than the gap to the pages above it - the page
                // above must not be seen (it would become the current page)
                int gap = rect.top() - m_layout.blockRect.top();
                for (const LayoutItem& item : m_layout.items)
                {
                    const int bottom = item.pageRect.top() + item.pageRect.height();
                    if (bottom <= rect.top())
                    {
                        gap = qMin(gap, rect.top() - bottom);
                    }
                }

                const int top = qBound(0, gap, margin);
                setVerticalOffset(top - rect.top() + m_layout.blockRect.top());
            }
            else
            {
                setVerticalOffset(-rect.top() - m_layout.blockRect.top());
            }
        }
    }
}

void PDFDrawWidgetProxy::goToPageAndEnsureVisible(PDFInteger pageIndex, QRectF ensureVisibleRect)
{
    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);

    if (layoutItem.isValid())
    {
        // We have found our page, navigate onto it
        if (isBlockMode())
        {
            setBlockIndex(layoutItem.blockIndex);
        }

        QRectF pageRect = fromDeviceSpace(layoutItem.pageRectMM);
        QRectF placedRect = pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());

        const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(layoutItem.pageIndex);
        QTransform matrix = QTransform(pageViewMatrix(page, layoutItem.pageIndex, placedRect));

        QRect wishedRect = matrix.mapRect(ensureVisibleRect).toRect();
        QRect displayedRect = getWidget()->getDrawWidget()->getWidget()->rect();
        QPoint topRectPoint = wishedRect.topLeft();

        if (!displayedRect.contains(topRectPoint))
        {
            QPoint center = displayedRect.center();
            QPoint p1(center.x(), topRectPoint.y());

            if (!displayedRect.contains(p1))
            {
                scrollByPixels(-QPoint(0, p1.y() - displayedRect.top()));
            }

            QPoint p2(topRectPoint.x(), center.y());
            if (!displayedRect.contains(p2))
            {
                scrollByPixels(-QPoint(p2.x() - displayedRect.x(), 0));
            }
        }
    }
}

QRectF PDFDrawWidgetProxy::getPageViewBox(PDFInteger pageIndex) const
{
    return m_controller->getPageViewBox(pageIndex);
}

void PDFDrawWidgetProxy::setPageViewBoxes(const QMap<PDFInteger, QRectF>& boxes)
{
    const PDFInteger pageIndex = getPreferredPageForZoom();
    const auto oldPage = m_controller->getLayoutItemForPage(pageIndex);
    const QRect oldRect = oldPage.isValid() ? fromDeviceSpace(oldPage.pageRectMM).toRect() : QRect();
    const int top = oldRect.top() + m_verticalOffset - m_layout.blockRect.top();
    m_controller->setPageViewBoxes(boxes);
    if (oldRect.isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // As a page finishes analysis, keep the reader on the same row and
    // preserve progress through it, including when earlier pages shrink.
    const auto item = m_controller->getLayoutItemForPage(pageIndex);
    if (item.isValid())
    {
        const QRect rect = fromDeviceSpace(item.pageRectMM).toRect();
        const int newTop = top < 0 ? qRound(qreal(top) * rect.height() / oldRect.height()) : top;
        setVerticalOffset(newTop - rect.top() + m_layout.blockRect.top());
        centerFitRow(pageIndex);
    }
}

void PDFDrawWidgetProxy::centerFitRow(PDFInteger pageIndex)
{
    if (m_zoomMode == ZoomMode::Custom || !m_widget || getPageLayout() == PageLayout::Custom)
    {
        return;
    }
    // A continuous block may be wider than the row that was fitted.
    const QRectF row = m_controller->getFitRectMM(pageIndex);
    if (!row.isValid())
    {
        return;
    }
    const int width = m_widget->getDrawWidget()->getWidget()->width();
    setHorizontalOffset(qRound(width * 0.5 - fromDeviceSpace(row).center().x()) + m_layout.blockRect.left());
}

void PDFDrawWidgetProxy::setPageLayout(PageLayout pageLayout)
{
    if (getPageLayout() != pageLayout)
    {
        std::optional<PDFInteger> pageIndex;

        if (m_widget)
        {
            std::vector<PDFInteger> currentPages = m_widget->getDrawWidget()->getCurrentPages();
            if (!currentPages.empty())
            {
                pageIndex = currentPages.front();
            }
        }

        m_controller->setPageLayout(pageLayout);

        if (pageIndex.has_value())
        {
            goToPage(*pageIndex);
        }

        Q_EMIT pageLayoutChanged();
    }
}

void PDFDrawWidgetProxy::setCustomPageLayout(PDFDrawSpaceController::LayoutItems layoutItems)
{
    if (m_controller->getCustomLayout() != layoutItems)
    {
        m_controller->setCustomLayout(std::move(layoutItems));
        Q_EMIT pageLayoutChanged();
    }
}

QRectF PDFDrawWidgetProxy::fromDeviceSpace(const QRectF& rect) const
{
    Q_ASSERT(rect.isValid());

    return QRectF(rect.left() * m_deviceSpaceUnitToPixel,
                  rect.top() * m_deviceSpaceUnitToPixel,
                  rect.width() * m_deviceSpaceUnitToPixel,
                  rect.height() * m_deviceSpaceUnitToPixel);
}

PDFInteger PDFDrawWidgetProxy::getPreferredPageForZoom(PDFInteger preferredPageIndex) const
{
    if (preferredPageIndex >= 0)
    {
        return preferredPageIndex;
    }

    if (isBlockMode() && m_currentBlock != INVALID_BLOCK_INDEX && m_currentBlock < m_controller->getBlockCount())
    {
        // The pages of the block, which is being shown: the layout of the widget still has
        // the pages of the previous block, when the block changes, and their size can differ
        const PDFDrawSpaceController::LayoutItems items = m_controller->getLayoutItems(m_currentBlock);
        if (!items.empty())
        {
            return items.front().pageIndex;
        }
    }

    if (m_widget)
    {
        std::vector<PDFInteger> currentPages = m_widget->getDrawWidget()->getCurrentPages();
        if (!currentPages.empty())
        {
            return currentPages.front();
        }
    }

    if (const PDFDocument* document = m_controller->getDocument())
    {
        if (document->getCatalog()->getPageCount() > 0)
        {
            return 0;
        }
    }

    return -1;
}

PDFReal PDFDrawWidgetProxy::getZoomForMode(ZoomMode mode, PDFInteger preferredPageIndex) const
{
    switch (mode)
    {
        case ZoomMode::Fit:
            return getZoomHintForPage(ZoomHint::Fit, preferredPageIndex);

        case ZoomMode::FitWidth:
            return getZoomHintForPage(ZoomHint::FitWidth, preferredPageIndex);

        case ZoomMode::FitHeight:
            return getZoomHintForPage(ZoomHint::FitHeight, preferredPageIndex);

        case ZoomMode::Custom:
            break;
    }

    return m_zoom;
}

void PDFDrawWidgetProxy::applyZoomMode(ZoomMode mode, PDFInteger preferredPageIndex)
{
    m_zoomMode = mode;
    const PDFInteger target = getPreferredPageForZoom(preferredPageIndex);
    zoomImpl(getZoomForMode(mode, target), std::nullopt, target);
    centerFitRow(target);
}

std::optional<PDFInteger> PDFDrawWidgetProxy::getDestinationPageIndex(const PDFDestination& destination) const
{
    if (const PDFDocument* document = m_controller->getDocument())
    {
        if (destination.getPageReference() != PDFObjectReference())
        {
            const size_t pageIndex = document->getCatalog()->getPageIndexFromPageReference(destination.getPageReference());
            if (pageIndex != PDFCatalog::INVALID_PAGE_INDEX)
            {
                return PDFInteger(pageIndex);
            }
        }

        const PDFInteger pageIndex = destination.getPageIndex();
        if (pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount()))
        {
            return pageIndex;
        }
    }

    return std::nullopt;
}

void PDFDrawWidgetProxy::alignViewToPagePoint(PDFInteger pageIndex, std::optional<PDFReal> left, std::optional<PDFReal> top)
{
    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);
    if (!layoutItem.isValid())
    {
        return;
    }

    const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(layoutItem.pageIndex);
    if (!page)
    {
        return;
    }

    QRectF pageRect = fromDeviceSpace(layoutItem.pageRectMM);
    QRectF placedRect = pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
    QTransform matrix = QTransform(pageViewMatrix(page, layoutItem.pageIndex, placedRect));

    QPoint delta;
    if (top.has_value())
    {
        QPointF targetPoint = matrix.map(QPointF(left.value_or(getPageViewBox(pageIndex).left()), top.value()));
        delta.ry() = qRound(-targetPoint.y());
    }

    if (left.has_value())
    {
        QPointF targetPoint = matrix.map(QPointF(left.value(), top.value_or(getPageViewBox(pageIndex).top())));
        delta.rx() = qRound(-targetPoint.x());
    }

    if (!delta.isNull())
    {
        scrollByPixels(delta);
    }
}

void PDFDrawWidgetProxy::fitToDestinationRectangle(PDFInteger pageIndex, const QRectF& rectangle)
{
    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);
    const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(pageIndex);
    if (!layoutItem.isValid() || !page || !rectangle.isValid())
    {
        goToPage(pageIndex);
        return;
    }

    const QRectF normalizedRectangle = rectangle.normalized();

    const QRectF destinationRectangleMM = page->getRectMM(normalizedRectangle);

    if (destinationRectangleMM.isValid() && !qFuzzyIsNull(destinationRectangleMM.width()) && !qFuzzyIsNull(destinationRectangleMM.height()))
    {
        m_zoomMode = ZoomMode::Custom;
        zoomImpl(getZoomToFitSize(ZoomHint::Fit, destinationRectangleMM.size()));
    }

    goToPage(pageIndex);
    alignViewToPagePoint(pageIndex, normalizedRectangle.left(), normalizedRectangle.top());
}

void PDFDrawWidgetProxy::goToDestination(const PDFDestination& destination)
{
    if (!destination.isValid())
    {
        return;
    }

    const std::optional<PDFInteger> destinationPageIndex = getDestinationPageIndex(destination);
    if (!destinationPageIndex.has_value())
    {
        return;
    }

    const PDFInteger pageIndex = *destinationPageIndex;

    switch (destination.getDestinationType())
    {
        case DestinationType::XYZ:
        {
            std::optional<PDFReal> left = destination.hasLeft() ? std::optional<PDFReal>(destination.getLeft()) : std::nullopt;
            std::optional<PDFReal> top = destination.hasTop() ? std::optional<PDFReal>(destination.getTop()) : std::nullopt;

            if ((!left.has_value() || !top.has_value()) && m_widget)
            {
                const QWidget* viewport = m_widget->getDrawWidget()->getWidget();
                const QRect rect = viewport->rect();
                const std::array<QPoint, 4> probePoints =
                {
                    rect.topLeft(),
                    QPoint(rect.center().x(), rect.top()),
                    QPoint(rect.left(), rect.center().y()),
                    rect.center()
                };

                for (const QPoint& probePoint : probePoints)
                {
                    QPointF pagePoint;
                    if (getPageUnderPoint(probePoint, &pagePoint) != -1)
                    {
                        if (!left.has_value())
                        {
                            left = pagePoint.x();
                        }
                        if (!top.has_value())
                        {
                            top = pagePoint.y();
                        }
                        break;
                    }
                }
            }

            if (destination.hasZoom() && destination.getZoom() > 0.0)
            {
                m_zoomMode = ZoomMode::Custom;
                zoomImpl(destination.getZoom());
            }
            else if (m_zoomMode != ZoomMode::Custom)
            {
                applyZoomMode(m_zoomMode, pageIndex);
            }

            goToPage(pageIndex);
            alignViewToPagePoint(pageIndex, left, top);
            break;
        }

        case DestinationType::Fit:
        case DestinationType::FitB:
        {
            applyZoomMode(ZoomMode::Fit, pageIndex);
            goToPage(pageIndex);
            break;
        }

        case DestinationType::FitH:
        case DestinationType::FitBH:
        {
            applyZoomMode(ZoomMode::FitWidth, pageIndex);
            goToPage(pageIndex);
            if (destination.hasTop())
            {
                alignViewToPagePoint(pageIndex, std::nullopt, destination.getTop());
            }
            break;
        }

        case DestinationType::FitV:
        case DestinationType::FitBV:
        {
            applyZoomMode(ZoomMode::FitHeight, pageIndex);
            goToPage(pageIndex);
            if (destination.hasLeft())
            {
                alignViewToPagePoint(pageIndex, destination.getLeft(), std::nullopt);
            }
            break;
        }

        case DestinationType::FitR:
        {
            if (destination.hasLeft() && destination.hasTop() && destination.hasRight() && destination.hasBottom())
            {
                fitToDestinationRectangle(pageIndex, QRectF(QPointF(destination.getLeft(), destination.getTop()),
                                                            QPointF(destination.getRight(), destination.getBottom())));
            }
            else
            {
                goToPage(pageIndex);
            }
            break;
        }

        case DestinationType::Named:
        case DestinationType::Invalid:
        {
            break;
        }
    }
}

void PDFDrawWidgetProxy::performPageCacheClear()
{
    std::vector<PDFInteger> activePage = getActivePages();
    m_compiler->smartClearCache(CACHE_PAGE_EXPIRATION_TIMEOUT, activePage);
}

void PDFDrawWidgetProxy::updateCompilerActivePages()
{
    if (m_widget)
    {
        const auto visiblePages = m_widget->getDrawWidget()->getCurrentPages();
        m_compiler->setActivePages(getActivePages(visiblePages), visiblePages);
    }
}

void PDFDrawWidgetProxy::onTextLayoutChanged()
{
    Q_EMIT repaintNeeded();
    Q_EMIT textLayoutChanged();
}

bool PDFDrawWidgetProxy::isBlockMode() const
{
    switch (m_controller->getPageLayout())
    {
        case PageLayout::OneColumn:
        case PageLayout::TwoColumnLeft:
        case PageLayout::TwoColumnRight:
            return false;

        case PageLayout::SinglePage:
        case PageLayout::TwoPagesLeft:
        case PageLayout::TwoPagesRight:
            return true;

        case PageLayout::Custom:
            return m_controller->getBlockCount() > 1;
    }

    Q_ASSERT(false);
    return false;
}

void PDFDrawWidgetProxy::updateRenderer(RendererEngine rendererEngine)
{
    m_rendererEngine = rendererEngine;
    m_rasterizer->reset(m_rendererEngine);
}

void PDFDrawWidgetProxy::prefetchPages(PDFInteger pageIndex)
{
    prefetchAdjacentPages(pageIndex, false);
}

void PDFDrawWidgetProxy::prefetchPages(const std::vector<PDFInteger>& visiblePages, bool backwards)
{
    if (visiblePages.empty() || !getDocument() || visiblePages.front() < 0 ||
        visiblePages.back() >= PDFInteger(getDocument()->getCatalog()->getPageCount()) ||
        !std::is_sorted(visiblePages.begin(), visiblePages.end()))
    {
        return;
    }
    m_compiler->setActivePages(getActivePages(visiblePages), visiblePages);
    for (PDFInteger pageIndex : visiblePages)
    {
        m_compiler->getCompiledPage(pageIndex, PDFAsynchronousPageCompiler::CompileMode::Viewport);
    }
    prefetchAdjacentPages(backwards ? visiblePages.front() : visiblePages.back(), backwards);
}

void PDFDrawWidgetProxy::prefetchAdjacentPages(PDFInteger pageIndex, bool backwards)
{
    if (!getDocument() || getPageLayout() == PageLayout::Custom)
    {
        return;
    }

    const PDFInteger pageCount = getDocument()->getCatalog()->getPageCount();
    if (pageIndex < 0 || pageIndex >= pageCount)
    {
        return;
    }
    for (PDFInteger i = 0; i < PREFETCH_PAGE_COUNT; ++i)
    {
        pageIndex += backwards ? -1 : 1;
        if (pageIndex < 0 || pageIndex >= pageCount)
        {
            break;
        }
        m_compiler->getCompiledPage(pageIndex, PDFAsynchronousPageCompiler::CompileMode::Viewport);
    }
}

void PDFDrawWidgetProxy::onHorizontalScrollbarValueChanged(int value)
{
    if (!m_updateDisabled && !m_horizontalScrollbar->isHidden())
    {
        setHorizontalOffset(-value);
    }
}

void PDFDrawWidgetProxy::onVerticalScrollbarValueChanged(int value)
{
    if (!m_updateDisabled && !m_verticalScrollbar->isHidden())
    {
        if (isBlockMode())
        {
            setBlockIndex(value);
        }
        else
        {
            setVerticalOffset(-value);
        }
    }
}

void PDFDrawWidgetProxy::setHorizontalOffset(int value)
{
    const PDFInteger horizontalOffset = m_horizontalOffsetRange.bound(value);

    if (m_horizontalOffset != horizontalOffset)
    {
        m_horizontalOffset = horizontalOffset;
        updateHorizontalScrollbarFromOffset();
        Q_EMIT drawSpaceChanged();
    }
}

void PDFDrawWidgetProxy::setVerticalOffset(int value)
{
    const PDFInteger verticalOffset = m_verticalOffsetRange.bound(value);

    if (m_verticalOffset != verticalOffset)
    {
        m_verticalOffset = verticalOffset;
        updateVerticalScrollbarFromOffset();
        Q_EMIT drawSpaceChanged();
    }
}

void PDFDrawWidgetProxy::setBlockIndex(int index)
{
    if (m_currentBlock != index)
    {
        m_currentBlock = static_cast<size_t>(index);
        update();
    }
}

void PDFDrawWidgetProxy::updateHorizontalScrollbarFromOffset()
{
    if (!m_horizontalScrollbar->isHidden())
    {
        PDFBoolGuard guard(m_updateDisabled);
        m_horizontalScrollbar->setValue(-m_horizontalOffset);
    }
}

void PDFDrawWidgetProxy::updateVerticalScrollbarFromOffset()
{
    if (!m_verticalScrollbar->isHidden() && !isBlockMode())
    {
        PDFBoolGuard guard(m_updateDisabled);
        m_verticalScrollbar->setValue(-m_verticalOffset);
    }
}

PDFDrawWidgetProxy::GroupInfo PDFDrawWidgetProxy::getGroupInfo(int groupIndex) const
{
    auto it = m_groupInfos.find(groupIndex);
    if (it != m_groupInfos.cend())
    {
        return it->second;
    }

    return GroupInfo();
}

PDFWidgetAnnotationManager* PDFDrawWidgetProxy::getAnnotationManager() const
{
    return m_widget->getAnnotationManager();
}

PDFRenderer::Features PDFDrawWidgetProxy::getFeatures() const
{
    return m_features;
}

const PDFCMSManager* PDFDrawWidgetProxy::getCMSManager() const
{
    return m_widget->getCMSManager();
}

void PDFDrawWidgetProxy::setFeatures(PDFRenderer::Features features)
{
    if (m_features != features)
    {
        m_compiler->stop(true);
        m_textLayoutCompiler->stop(true);
        m_features = features;
        m_compiler->start();
        m_textLayoutCompiler->start();
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::setPreferredMeshResolutionRatio(PDFReal ratio)
{
    if (m_meshQualitySettings.preferredMeshResolutionRatio != ratio)
    {
        m_compiler->stop(true);
        m_meshQualitySettings.preferredMeshResolutionRatio = ratio;
        m_compiler->start();
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::setMinimalMeshResolutionRatio(PDFReal ratio)
{
    if (m_meshQualitySettings.minimalMeshResolutionRatio != ratio)
    {
        m_compiler->stop(true);
        m_meshQualitySettings.minimalMeshResolutionRatio = ratio;
        m_compiler->start();
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::setColorTolerance(PDFReal colorTolerance)
{
    if (m_meshQualitySettings.tolerance != colorTolerance)
    {
        m_compiler->stop(true);
        m_meshQualitySettings.tolerance = colorTolerance;
        m_compiler->start();
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::onColorManagementSystemChanged()
{
    m_compiler->reset();
    Q_EMIT pageImageChanged(true, { });
}

void PDFDrawWidgetProxy::onOptionalContentGroupStateChanged()
{
    m_compiler->reset();
    m_textLayoutCompiler->reset();
    Q_EMIT pageImageChanged(true, { });
}

void IDocumentDrawInterface::drawPage(QPainter* painter,
                                      PDFInteger pageIndex,
                                      const PDFPrecompiledPage* compiledPage,
                                      PDFTextLayoutGetter& layoutGetter,
                                      const QTransform& pagePointToDevicePointMatrix,
                                      const pdf::PDFColorConvertor& convertor,
                                      QList<PDFRenderError>& errors) const
{
    Q_UNUSED(painter);
    Q_UNUSED(pageIndex);
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(pagePointToDevicePointMatrix);
    Q_UNUSED(convertor);
    Q_UNUSED(errors);
}

void IDocumentDrawInterface::drawPostRendering(QPainter* painter, QRect rect) const
{
    Q_UNUSED(painter);
    Q_UNUSED(rect);
}

}   // namespace pdf

#include "moc_pdfdrawspacecontroller.cpp"
