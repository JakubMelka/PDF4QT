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

#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfcompiler.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfannotation.h"
#include "pdfitemmodels.h"
#include "pdfoptionalcontent.h"

#include <QtTest>
#include <QLayout>
#include <QPainter>
#include <QScrollBar>
#include <QThread>

#include <algorithm>
#include <vector>

class DrawSpaceTest : public QObject
{
    Q_OBJECT

private slots:
    void fitWidthFillsViewportWidth();
    void fitHeightFillsViewportHeight();
    void fitPageFillsViewport();
    void fitPageFollowsShownPage();
    void scrollbarsWithoutSpace();
    void fitTakesWholePair_data();
    void fitTakesWholePair();
    void fitIsIndependentOfLogicalSizeZooming();
    void fitDoesNotOscillate();
    void compilerServesRequestsOfIdleWorker();
    void compilerBoundsPendingResults();
    void prefetchFollowsScrollDirection();
    void prefetchProtectsVisiblePages();
    void visiblePagesShareLimitedCache();
    void cacheCountsDistinctImageBuffers();
    void compilerStoppedDuringCompilation();
    void activityDiesBeforeItsHolders();
    void wheelUsesModifiersOfEvent();
};

struct DrawSpaceFixture
{
    pdf::PDFDocument document;
    pdf::PDFCMSManager cms{nullptr};
    pdf::PDFWidget widget{&cms, pdf::RendererEngine::QPainter, nullptr};

    explicit DrawSpaceFixture(pdf::PDFDocument doc, pdf::PageLayout pageLayout, QSize size) :
        document(std::move(doc))
    {
        widget.resize(size);
        widget.setDocument(pdf::PDFModifiedDocument(&document, nullptr), {});
        widget.getDrawWidgetProxy()->setPageLayout(pageLayout);
        settle();
    }

    ~DrawSpaceFixture()
    {
        widget.setDocument(pdf::PDFModifiedDocument(), {});
    }

    /// The widget is never shown, so the grid layout must be activated by hand.
    /// Showing or hiding a scrollbar resizes the draw widget, which recalculates
    /// the draw space again - a few rounds are needed before the sizes settle.
    void settle()
    {
        for (int i = 0; i < 4; ++i)
        {
            widget.layout()->activate();
            widget.getDrawWidgetProxy()->update();
        }
    }

    void performOperation(pdf::PDFDrawWidgetProxy::Operation operation)
    {
        widget.getDrawWidgetProxy()->performOperation(operation);
        settle();
    }

    /// Returns the area which is really available for the pages, i.e. the widget
    /// decreased by the scrollbars which are visible.
    QSize getAvailableSize() const
    {
        QSize size = widget.size();

        if (!widget.getVerticalScrollbar()->isHidden())
        {
            size.rwidth() -= widget.getVerticalScrollbar()->sizeHint().width();
        }

        if (!widget.getHorizontalScrollbar()->isHidden())
        {
            size.rheight() -= widget.getHorizontalScrollbar()->sizeHint().height();
        }

        return size;
    }

    /// Returns the size of the first page in pixels, as it is displayed now
    QSizeF getPageSizeInPixels() const
    {
        const pdf::PDFDrawWidgetProxy* proxy = widget.getDrawWidgetProxy();
        const QSizeF pageSizeMM = document.getCatalog()->getPage(0)->getRotatedMediaBoxMM().size();

        return QSizeF(proxy->transformDeviceSpaceToPixel(pageSizeMM.width()),
                      proxy->transformDeviceSpaceToPixel(pageSizeMM.height()));
    }

    /// Multiplier of the time limits: PDF4QT_TEST_TIMEOUT_FACTOR (at most 1000), or 20
    /// under valgrind
    static int getTimeoutFactor()
    {
        bool ok = false;
        const int factor = qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR", &ok);
        if (ok && factor > 0)
        {
            return qMin(factor, 1000);
        }
        if (qEnvironmentVariable("LD_PRELOAD").contains(QLatin1String("vgpreload")))
        {
            return 20;
        }
        return 1;
    }
};

static pdf::PDFDocument createDocument(int pageCount)
{
    pdf::PDFDocumentBuilder builder;

    for (int i = 0; i < pageCount; ++i)
    {
        // A4 portrait, in the default user space units (1/72 inch)
        builder.appendPage(QRectF(0, 0, 595, 842));
    }

    return builder.build();
}

/// A document of empty pages except of the page \p heavyPage, which has many
/// operators (its compilation takes a while and polls the cancellation per operator)
static pdf::PDFDocument createDocumentWithHeavyPage(int pageCount, int heavyPage)
{
    pdf::PDFDocumentBuilder builder;

    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 595, 842));

        if (i == heavyPage)
        {
            pdf::PDFPageContentStreamBuilder content(&builder);
            QPainter* painter = content.begin(page);
            painter->setPen(Qt::NoPen);
            for (int rectangle = 0; rectangle < 20000; ++rectangle)
            {
                painter->setBrush(QColor::fromRgb(rectangle % 256, (rectangle / 256) % 256, 128));
                painter->drawRect(QRectF((rectangle % 100) * 5.0, (rectangle / 100) % 160 * 5.0, 4.0, 4.0));
            }
            content.end(painter);
        }
    }

    return builder.build();
}

// The fit must use the whole available area. A tolerance of a few pixels covers
// the margin which keeps the rounding of the page rectangles from making a
// scrollbar appear.
static constexpr qreal FIT_TOLERANCE = 3.0;

#define QVERIFY_FITS(actual, available) \
    do { \
        QVERIFY2((actual) <= (available), \
                 qPrintable(QString("%1 does not fit into %2").arg(actual).arg(available))); \
        QVERIFY2((actual) >= (available) - FIT_TOLERANCE, \
                 qPrintable(QString("%1 wastes too much of %2").arg(actual).arg(available))); \
    } while (false)

void DrawSpaceTest::fitWidthFillsViewportWidth()
{
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::OneColumn, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);

    QVERIFY_FITS(fixture.getPageSizeInPixels().width(), fixture.getAvailableSize().width());
}

void DrawSpaceTest::fitHeightFillsViewportHeight()
{
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::OneColumn, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitHeight);

    QVERIFY_FITS(fixture.getPageSizeInPixels().height(), fixture.getAvailableSize().height());
}

void DrawSpaceTest::fitPageFillsViewport()
{
    // Single page layout uses the vertical scrollbar to switch the pages, so its
    // space must be reserved by the fit even though nothing overflows vertically.
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::SinglePage, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);

    const QSizeF pageSize = fixture.getPageSizeInPixels();
    const QSize availableSize = fixture.getAvailableSize();

    QVERIFY(pageSize.width() <= availableSize.width());
    QVERIFY(pageSize.height() <= availableSize.height());

    // The page is higher than wide, so the height is the limiting dimension
    QVERIFY_FITS(pageSize.height(), availableSize.height());

    // No page of the document may be clipped horizontally
    QVERIFY(fixture.widget.getHorizontalScrollbar()->isHidden());
}

void DrawSpaceTest::fitPageFollowsShownPage()
{
    // The pages of a document have different sizes: the page, which is being shown, is fitted, not
    // the page, which the widget leaves
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 595, 842));
    builder.appendPage(QRectF(0, 0, 1200, 400));
    builder.appendPage(QRectF(0, 0, 595, 842));
    DrawSpaceFixture fixture(builder.build(), pdf::PageLayout::SinglePage, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    const QSize availableSize = fixture.getAvailableSize();

    // No settle after the movement: nothing else computes the zoom again
    fixture.widget.getVerticalScrollbar()->setValue(1);
    pdf::PDFWidgetSnapshot snapshot = proxy->getSnapshot();
    QCOMPARE(snapshot.items.size(), size_t(1));
    QCOMPARE(snapshot.items.front().pageIndex, pdf::PDFInteger(1));
    QVERIFY_FITS(snapshot.items.front().rect.width(), availableSize.width());
    QVERIFY(snapshot.items.front().rect.height() <= availableSize.height());

    proxy->goToPage(2);
    snapshot = proxy->getSnapshot();
    QCOMPARE(snapshot.items.size(), size_t(1));
    QCOMPARE(snapshot.items.front().pageIndex, pdf::PDFInteger(2));
    QVERIFY_FITS(snapshot.items.front().rect.height(), availableSize.height());
    QVERIFY(snapshot.items.front().rect.width() <= availableSize.width());
}

void DrawSpaceTest::scrollbarsWithoutSpace()
{
    // A scrollbar without a space (its maximum size) leaves the whole widget to the page and still
    // switches the pages
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 800, 600));
    builder.appendPage(QRectF(0, 0, 800, 600));
    DrawSpaceFixture fixture(builder.build(), pdf::PageLayout::SinglePage, QSize(800, 600));
    fixture.widget.getVerticalScrollbar()->setMaximumWidth(0);
    fixture.widget.getHorizontalScrollbar()->setMaximumHeight(0);
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);

    QVERIFY_FITS(fixture.getPageSizeInPixels().width(), 800);
    QVERIFY_FITS(fixture.getPageSizeInPixels().height(), 600);
    QCOMPARE(fixture.widget.getDrawWidget()->getWidget()->width(), 800);

    fixture.widget.getVerticalScrollbar()->setValue(1);
    QCOMPARE(fixture.widget.getDrawWidgetProxy()->getSnapshot().items.front().pageIndex, pdf::PDFInteger(1));
}

void DrawSpaceTest::fitTakesWholePair_data()
{
    QTest::addColumn<int>("pageLayout");
    QTest::addColumn<int>("pageIndex");
    QTest::addColumn<bool>("isAlone");

    // Five pages: "left" has the pairs 1 2, 3 4 and 5 alone, "right" 1 alone, 2 3 and 4 5
    QTest::newRow("two-pages-left") << int(pdf::PageLayout::TwoPagesLeft) << 0 << false;
    QTest::newRow("two-pages-left-second") << int(pdf::PageLayout::TwoPagesLeft) << 3 << false;
    QTest::newRow("two-pages-left-last") << int(pdf::PageLayout::TwoPagesLeft) << 4 << true;
    QTest::newRow("two-pages-right-cover") << int(pdf::PageLayout::TwoPagesRight) << 0 << true;
    QTest::newRow("two-pages-right") << int(pdf::PageLayout::TwoPagesRight) << 1 << false;
    QTest::newRow("two-columns-left") << int(pdf::PageLayout::TwoColumnLeft) << 2 << false;
    QTest::newRow("two-columns-left-last") << int(pdf::PageLayout::TwoColumnLeft) << 4 << true;
    QTest::newRow("two-columns-right-cover") << int(pdf::PageLayout::TwoColumnRight) << 0 << true;
}

void DrawSpaceTest::fitTakesWholePair()
{
    // In the layouts of two pages the fit takes both pages with the gap between them; a page alone in its pair has the
    // size it has beside its neighbors
    QFETCH(int, pageLayout);
    QFETCH(int, pageIndex);
    QFETCH(bool, isAlone);

    DrawSpaceFixture fixture(createDocument(5), pdf::PageLayout(pageLayout), QSize(800, 600));
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    const auto pairRect = [proxy, pageIndex, isAlone]()
    {
        // The rectangle of the shown pair: the pages in the line of the page
        const pdf::PDFWidgetSnapshot snapshot = proxy->getSnapshot();
        QRectF pair = snapshot.getPageSnapshot(pageIndex) ? snapshot.getPageSnapshot(pageIndex)->rect : QRectF();
        const qreal top = pair.top();
        int count = 0;
        for (const pdf::PDFWidgetSnapshot::SnapshotItem& item : snapshot.items)
        {
            if (item.rect.top() == top)
            {
                pair = pair.united(item.rect);
                ++count;
            }
        }
        return count == (isAlone ? 1 : 2) ? pair : QRectF();
    };

    for (const pdf::PDFDrawWidgetProxy::Operation operation : { pdf::PDFDrawWidgetProxy::ZoomFitWidth, pdf::PDFDrawWidgetProxy::ZoomFit })
    {
        fixture.performOperation(operation);
        proxy->goToPage(pageIndex);
        fixture.settle();
        const QRectF pair = pairRect();
        const QSize availableSize = fixture.getAvailableSize();
        QVERIFY(!pair.isEmpty());
        QVERIFY(pair.width() <= availableSize.width());
        QVERIFY(fixture.widget.getHorizontalScrollbar()->isHidden());

        // A4 pages: two of them side by side are wider than the widget 800 x 600 is, so the width is the limit of both
        // fits. The page has the same size alone and in a pair.
        const QSizeF page = fixture.getPageSizeInPixels();
        const qreal gap = proxy->transformDeviceSpaceToPixel(1.0);
        QVERIFY2(2.0 * page.width() <= availableSize.width(), qPrintable(QString::number(page.width())));
        if (operation == pdf::PDFDrawWidgetProxy::ZoomFitWidth)
        {
            QVERIFY2(2.0 * page.width() + gap >= availableSize.width() - FIT_TOLERANCE, qPrintable(QString::number(page.width())));
        }
        else
        {
            QVERIFY(page.height() <= availableSize.height());
        }
    }

    // The zoom does not depend on the page of the document, also when the pair is left for the page alone
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);
    proxy->goToPage(0);
    fixture.settle();
    const pdf::PDFReal zoom = proxy->getZoom();
    for (int i = 1; i < 5; ++i)
    {
        proxy->goToPage(i);
        fixture.settle();
        QCOMPARE(proxy->getZoom(), zoom);
    }
}

void DrawSpaceTest::fitIsIndependentOfLogicalSizeZooming()
{
    // The zoom hint and the page layout must derive the pixel per millimeter ratio
    // from the same place. When they do not (issue #391 - the layout used the primary
    // screen, while the hint used the screen of the widget), the fitted page does not
    // fill the viewport. Logical size zooming changes that ratio, so it detects the
    // two sources of truth without a second monitor.
    for (bool logicalSizeZooming : { false, true })
    {
        DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::OneColumn, QSize(800, 600));

        pdf::PDFRenderer::Features features = fixture.widget.getDrawWidgetProxy()->getFeatures();
        features.setFlag(pdf::PDFRenderer::LogicalSizeZooming, logicalSizeZooming);
        fixture.widget.getDrawWidgetProxy()->setFeatures(features);
        fixture.settle();

        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);

        QVERIFY_FITS(fixture.getPageSizeInPixels().width(), fixture.getAvailableSize().width());
    }
}

void DrawSpaceTest::fitDoesNotOscillate()
{
    // The fit reserves the space of the scrollbars which will become visible. The
    // reservation must not be derived from the scrollbars which are visible right
    // now - the zoom would keep switching between the two states forever.
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::SinglePage, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);

    const pdf::PDFReal zoom = fixture.widget.getDrawWidgetProxy()->getZoom();

    for (int i = 0; i < 5; ++i)
    {
        fixture.widget.layout()->activate();
        fixture.widget.getDrawWidgetProxy()->update();
        QCOMPARE(fixture.widget.getDrawWidgetProxy()->getZoom(), zoom);
    }
}

void DrawSpaceTest::compilerServesRequestsOfIdleWorker()
{
    // The worker of the asynchronous page compiler waits on a wait condition, when
    // it has no task; the wait unlocks the mutex of the tasks (inside of Qt) and the
    // GUI thread locks it meanwhile to add a task and to set the active pages. A
    // page requested while the worker waits wakes the worker up, is compiled and
    // announced by pageImageChanged; a persistent request is not canceled by the
    // active pages (pdfcompiler.h). Under ThreadSanitizer the test also checks, that
    // the wait is announced to the detector (PDFThreadAnnotations::wait): without
    // it, the next lock of the GUI thread is reported as a double lock of the mutex
    // and the accesses of the tasks as data races.
    constexpr pdf::PDFInteger PAGE_COUNT = 20;
    DrawSpaceFixture fixture(createDocument(PAGE_COUNT), pdf::PageLayout::OneColumn, QSize(800, 600));
    pdf::PDFAsynchronousPageCompiler* compiler = fixture.widget.getDrawWidgetProxy()->getCompiler();
    QCOMPARE(compiler->getState(), pdf::PDFAsynchronousPageCompiler::State::Active);

    std::vector<pdf::PDFInteger> announcedPages;
    QObject context;
    QObject::connect(compiler, &pdf::PDFAsynchronousPageCompiler::pageImageChanged, &context, [&announcedPages](bool all, const std::vector<pdf::PDFInteger>& pages)
    {
        if (!all)
        {
            announcedPages.insert(announcedPages.end(), pages.cbegin(), pages.cend());
        }
    });

    const int timeout = 10000 * DrawSpaceFixture::getTimeoutFactor();
    using CompileMode = pdf::PDFAsynchronousPageCompiler::CompileMode;

    // The pages at the end of the document: neither displayed nor prefetched by the
    // widget (it shows the first pages)
    for (pdf::PDFInteger pageIndex : { 12, 14, 16, 18 })
    {
        // Nothing to compile: the worker reaches its wait
        QTest::qWait(50);
        QVERIFY2(!compiler->getCompiledPage(pageIndex, CompileMode::None), qPrintable(QString("Page %1 is compiled before its request").arg(pageIndex)));

        announcedPages.clear();
        compiler->getCompiledPage(pageIndex, CompileMode::Persistent);
        compiler->setActivePages({ 0 });

        QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(pageIndex, CompileMode::None) != nullptr, timeout);
        QVERIFY(std::find(announcedPages.cbegin(), announcedPages.cend(), pageIndex) != announcedPages.cend());
    }
}

void DrawSpaceTest::compilerBoundsPendingResults()
{
    // Simulate a thumbnail panel with more requests than the worker can
    // deliver at once. Finished pages stay outside the cache until the GUI
    // handles the queued signal. The next group must resume after that.
    constexpr int PAGE_COUNT = 16;
    DrawSpaceFixture fixture(createDocument(PAGE_COUNT), pdf::PageLayout::SinglePage, QSize(800, 600));
    auto* compiler = fixture.widget.getDrawWidgetProxy()->getCompiler();
    using CompileMode = pdf::PDFAsynchronousPageCompiler::CompileMode;

    std::vector<pdf::PDFInteger> announced;
    QObject context;
    QObject::connect(compiler, &pdf::PDFAsynchronousPageCompiler::pageImageChanged, &context, [&](bool all, const std::vector<pdf::PDFInteger>& pages)
    {
        QVERIFY(!all);
        QVERIFY(pages.size() <= 2);
        QVERIFY(std::is_sorted(pages.begin(), pages.end()));
        announced.insert(announced.end(), pages.begin(), pages.end());
    });

    for (int i = 1; i < PAGE_COUNT; ++i)
    {
        compiler->getCompiledPage(i, CompileMode::Persistent);
    }
    QThread::msleep(50);
    const int timeout = 10000 * DrawSpaceFixture::getTimeoutFactor();
    QTRY_COMPARE_WITH_TIMEOUT(announced.size(), size_t(PAGE_COUNT - 1), timeout);
    std::sort(announced.begin(), announced.end());
    for (int i = 1; i < PAGE_COUNT; ++i)
    {
        QCOMPARE(announced[i - 1], i);
        QVERIFY(compiler->getCompiledPage(i, CompileMode::None));
    }
}

void DrawSpaceTest::prefetchFollowsScrollDirection()
{
    DrawSpaceFixture fixture(createDocument(10), pdf::PageLayout::TwoPagesRight, QSize(800, 600));
    auto* proxy = fixture.widget.getDrawWidgetProxy();
    auto* compiler = proxy->getCompiler();
    using CompileMode = pdf::PDFAsynchronousPageCompiler::CompileMode;
    const int timeout = 10000 * DrawSpaceFixture::getTimeoutFactor();

    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    proxy->goToPage(3);
    fixture.settle();
    const auto visible = fixture.widget.getDrawWidget()->getCurrentPages();
    QCOMPARE(visible, std::vector<pdf::PDFInteger>({ 3, 4 }));
    proxy->prefetchPages(visible, false);
    for (int i : { 3, 4, 5, 6 })
    {
        QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(i, CompileMode::None), timeout);
    }
    QVERIFY(!compiler->getCompiledPage(2, CompileMode::None));
    QVERIFY(!compiler->getCompiledPage(7, CompileMode::None));

    // A large jump cancels the first request even if it finished before
    // the GUI received its queued notification.
    compiler->reset();
    proxy->goToPage(0);
    proxy->prefetchPages(fixture.widget.getDrawWidget()->getCurrentPages(), false);
    proxy->goToPage(9);
    proxy->prefetchPages(fixture.widget.getDrawWidget()->getCurrentPages(), true);
    for (int i : { 9, 8, 7 })
    {
        QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(i, CompileMode::None), timeout);
    }
    QVERIFY(!compiler->getCompiledPage(6, CompileMode::None));
    QVERIFY(!compiler->getCompiledPage(0, CompileMode::None));
}

void DrawSpaceTest::prefetchProtectsVisiblePages()
{
    DrawSpaceFixture fixture(createDocument(8), pdf::PageLayout::SinglePage, QSize(800, 600));
    auto* proxy = fixture.widget.getDrawWidgetProxy();
    auto* compiler = proxy->getCompiler();
    using CompileMode = pdf::PDFAsynchronousPageCompiler::CompileMode;
    const int timeout = 10000 * DrawSpaceFixture::getTimeoutFactor();

    proxy->goToPage(3);
    fixture.settle();
    compiler->getCompiledPage(3, CompileMode::Viewport);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(3, CompileMode::None), timeout);
    const auto* visible = compiler->getCompiledPage(3, CompileMode::None);
    compiler->setCacheLimit(2 * visible->getMemoryConsumptionEstimate());

    std::vector<pdf::PDFInteger> announced;
    QObject context;
    QObject::connect(compiler, &pdf::PDFAsynchronousPageCompiler::pageImageChanged, &context, [&](bool, const std::vector<pdf::PDFInteger>& pages)
    {
        announced.insert(announced.end(), pages.begin(), pages.end());
    });

    // All three pages cost the same. Wait for both neighbors without
    // touching the visible entry, which would change the LRU order.
    proxy->prefetchPages({ 3 }, false);
    QTRY_COMPARE_WITH_TIMEOUT(announced.size(), size_t(2), timeout);
    QVERIFY(compiler->getCompiledPage(3, CompileMode::None));
    const bool firstCached = compiler->getCompiledPage(4, CompileMode::None);
    const bool secondCached = compiler->getCompiledPage(5, CompileMode::None);
    QVERIFY(firstCached != secondCached);
}

void DrawSpaceTest::visiblePagesShareLimitedCache()
{
    // Each page fits on its own. A full insertion which evicts the other
    // visible page would trigger a repaint and recompile it indefinitely.
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < 7; ++i)
    {
        const auto page = builder.appendPage(QRectF(0, 0, 595, 842));
        pdf::PDFPageContentStreamBuilder content(&builder);
        QPainter* painter = content.begin(page);
        painter->fillRect(QRectF(20, 30, 40, 50), Qt::blue);
        content.end(painter);
    }
    DrawSpaceFixture fixture(builder.build(), pdf::PageLayout::TwoPagesLeft, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    auto* compiler = fixture.widget.getDrawWidgetProxy()->getCompiler();
    using Mode = pdf::PDFAsynchronousPageCompiler::CompileMode;
    const int timeout = 10000 * DrawSpaceFixture::getTimeoutFactor();
    compiler->setActivePages({ 0, 1 });
    compiler->getCompiledPage(0, Mode::Viewport);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(0, Mode::None), timeout);
    const auto* first = compiler->getCompiledPage(0, Mode::None);
    QVERIFY(first->isValid());
    const auto cost = first->getMemoryConsumptionEstimate();
    compiler->setCacheLimit(cost);
    compiler->getCompiledPage(1, Mode::Viewport);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getPreview(1) || compiler->getCompiledPage(1, Mode::None), timeout);
    QVERIFY(compiler->getCompiledPage(0, Mode::None));
    QVERIFY(compiler->getPreview(1) && compiler->getPreview(1)->isValid());

    // Repainting the spread must leave the paint-only result out of editing
    // and full-page consumers. Increasing the budget wakes the deferred page.
    for (int i = 0; i < 8; ++i)
    {
        QVERIFY(!compiler->getCompiledPage(1, Mode::Viewport));
        compiler->setActivePages({ 0, 1 });
    }
    compiler->setCacheLimit(2 * cost);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(1, Mode::None), timeout);
    QVERIFY(!compiler->getPreview(1));
    QVERIFY(compiler->getCompiledPage(0, Mode::None));

    // Page 0 is most recently used. After shrinking the cache, page 1
    // gets its turn when page 0 leaves the viewport but remains nearby.
    compiler->setCacheLimit(cost);
    QVERIFY(!compiler->getCompiledPage(1, Mode::Viewport));
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getPreview(1), timeout);
    compiler->setActivePages({ 0, 1 }, { 1 });
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(1, Mode::None), timeout);
    QVERIFY(!compiler->getPreview(1));

    // A persistent request can promote a deferred page even at the old limit.
    compiler->setActivePages({ 0, 1 });
    compiler->getCompiledPage(0, Mode::Viewport);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getPreview(0), timeout);
    compiler->getCompiledPage(0, Mode::Persistent);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(0, Mode::None), timeout);
    QVERIFY(!compiler->getPreview(0));

    // Make every page too large for the full cache. There are six shared
    // paint slots. A seventh page reports the shortage once, then waits.
    compiler->reset();
    compiler->setCacheLimit(cost - 1);
    const std::vector<pdf::PDFInteger> allPages = { 0, 1, 2, 3, 4, 5, 6 };
    compiler->setActivePages(allPages);
    std::vector<pdf::PDFInteger> errors;
    QObject context;
    QObject::connect(compiler, &pdf::PDFAsynchronousPageCompiler::renderingError, &context,
                     [&](pdf::PDFInteger pageIndex, const QList<pdf::PDFRenderError>&) { errors.push_back(pageIndex); });
    for (int i = 0; i < 6; ++i)
    {
        compiler->getCompiledPage(i, Mode::Viewport);
        QTRY_VERIFY_WITH_TIMEOUT(compiler->getPreview(i), timeout);
        QVERIFY(!compiler->getCompiledPage(i, Mode::None));
    }
    compiler->getCompiledPage(6, Mode::Viewport);
    QTRY_COMPARE_WITH_TIMEOUT(errors.size(), size_t(1), timeout);
    QCOMPARE(errors.front(), pdf::PDFInteger(6));
    QVERIFY(!compiler->getPreview(6));
    QVERIFY(!compiler->getCompiledPage(6, Mode::Viewport));

    // Free the offscreen slots and restore just enough capacity for page 6.
    compiler->setActivePages(allPages, { 6 });
    for (int i = 0; i < 6; ++i)
    {
        QVERIFY(!compiler->getPreview(i));
    }
    compiler->setCacheLimit(cost);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(6, Mode::None), timeout);
    QCOMPARE(errors.size(), size_t(1));
}

void DrawSpaceTest::cacheCountsDistinctImageBuffers()
{
    pdf::PDFPrecompiledPage empty;
    empty.addImage(QImage());
    QVERIFY(!empty.isValid());

    QImage image(128, 96, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::blue);
    auto estimate = [&](const QImage& original)
    {
        pdf::PDFPrecompiledPage page;
        page.addImage(image);
        if (!original.isNull())
        {
            page.getSnapInfo()->addImage({}, original);
        }
        page.finalize(0, {});
        return page.getMemoryConsumptionEstimate();
    };

    const qint64 paintedOnly = estimate(QImage());
    const qint64 shared = estimate(image);
    const qint64 detached = estimate(image.copy());
    QVERIFY(shared > paintedOnly); // The snap geometry is retained too.
    QVERIFY(shared - paintedOnly < image.sizeInBytes());
    QCOMPARE(detached - shared, qint64(image.sizeInBytes()));
}

void DrawSpaceTest::compilerStoppedDuringCompilation()
{
    // stop() stops the compilation of a page, which is running in other threads
    // (pdfcompiler.h): it announces the stopping by the state of the compiler, which
    // the compiling threads poll (isOperationCanceled) while stop() changes it, and
    // waits for the worker. A stopped compilation is thrown away, it never puts a
    // part of the page into the cache: after a restart the page is compiled whole,
    // equal to an uninterrupted compilation. Under ThreadSanitizer the test also
    // checks, that the state is safe to read from the compiling threads.
    constexpr int PAGE_COUNT = 20;
    constexpr int HEAVY_PAGE = 15;
    DrawSpaceFixture fixture(createDocumentWithHeavyPage(PAGE_COUNT, HEAVY_PAGE), pdf::PageLayout::OneColumn, QSize(800, 600));
    pdf::PDFAsynchronousPageCompiler* compiler = fixture.widget.getDrawWidgetProxy()->getCompiler();
    QCOMPARE(compiler->getState(), pdf::PDFAsynchronousPageCompiler::State::Active);

    const int timeout = 30000 * DrawSpaceFixture::getTimeoutFactor();
    using CompileMode = pdf::PDFAsynchronousPageCompiler::CompileMode;
    using State = pdf::PDFAsynchronousPageCompiler::State;

    // The uninterrupted compilation
    compiler->getCompiledPage(HEAVY_PAGE, CompileMode::Persistent);
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(HEAVY_PAGE, CompileMode::None) != nullptr, timeout);
    const pdf::PDFPrecompiledPage* page = compiler->getCompiledPage(HEAVY_PAGE, CompileMode::None);
    QVERIFY(page->isValid());
    QVERIFY(page->getErrors().isEmpty());
    const qint64 wholePageSize = page->getMemoryConsumptionEstimate();

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        // A new compilation (the cache is cleared), stopped while it runs
        compiler->stop(true);
        QCOMPARE(compiler->getState(), State::Inactive);
        compiler->start();
        QCOMPARE(compiler->getState(), State::Active);
        QVERIFY(!compiler->getCompiledPage(HEAVY_PAGE, CompileMode::Persistent));
        QThread::msleep(5);
        compiler->stop(false);
        QCOMPARE(compiler->getState(), State::Inactive);
        QVERIFY(!compiler->getCompiledPage(HEAVY_PAGE, CompileMode::None));

        // After the restart the page is compiled whole
        compiler->start();
        const pdf::PDFPrecompiledPage* restartedPage = compiler->getCompiledPage(HEAVY_PAGE, CompileMode::Persistent);
        if (!restartedPage)
        {
            QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(HEAVY_PAGE, CompileMode::None) != nullptr, timeout);
            restartedPage = compiler->getCompiledPage(HEAVY_PAGE, CompileMode::None);
        }
        QVERIFY(restartedPage->getErrors().isEmpty());
        QCOMPARE(restartedPage->getMemoryConsumptionEstimate(), wholePageSize);
    }
}

void DrawSpaceTest::activityDiesBeforeItsHolders()
{
    // Owner 2026-11-07: the holders of an optional content activity of another owner (the
    // draw space of a view, the tree of the layers, the annotations) keep it by QPointer -
    // an activity deleted first is null for them (every layer drawn, no state shown), never
    // freed memory (UnitTestsAppMcp catalogRerunsOnNewVersions read a deleted one)
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 200, 200));
    const auto name = [](const char* text) { return pdf::PDFObject::createName(QByteArray(text)); };
    pdf::PDFDictionaryBuilder layer;
    layer.setEntry(pdf::PDFInplaceOrMemoryString("Type"), name("OCG"));
    layer.setEntry(pdf::PDFInplaceOrMemoryString("Name"), pdf::PDFObject::createString(QByteArray("Layer")));
    const pdf::PDFObjectReference layerReference = builder.addObject(pdf::PDFObject::createDictionary(std::move(layer)));
    pdf::PDFArrayBuilder groups;
    groups.appendItem(pdf::PDFObject::createReference(layerReference));
    pdf::PDFArrayBuilder order;
    order.appendItem(pdf::PDFObject::createReference(layerReference));
    pdf::PDFDictionaryBuilder configuration;
    configuration.setEntry(pdf::PDFInplaceOrMemoryString("Order"), pdf::PDFObject::createArray(std::move(order)));
    pdf::PDFDictionaryBuilder properties;
    properties.setEntry(pdf::PDFInplaceOrMemoryString("OCGs"), pdf::PDFObject::createArray(std::move(groups)));
    properties.setEntry(pdf::PDFInplaceOrMemoryString("D"), pdf::PDFObject::createDictionary(std::move(configuration)));
    builder.setCatalogOptionalContentProperties(builder.addObject(pdf::PDFObject::createDictionary(std::move(properties))));
    DrawSpaceFixture fixture(builder.build(), pdf::PageLayout::OneColumn, QSize(400, 400));
    pdf::PDFDocument& document = fixture.document;
    QVERIFY(document.getCatalog()->getOptionalContentProperties()->isValid());

    // The widget is never shown: no page is compiled, nothing reads the activity in a worker
    pdf::PDFOptionalContentActivity* activity = new pdf::PDFOptionalContentActivity(&document, pdf::OCUsage::View, nullptr);
    const pdf::PDFModifiedDocument modified(&document, activity, pdf::PDFModifiedDocument::Reset);
    fixture.widget.setDocument(modified, {});
    const pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    pdf::PDFOptionalContentTreeItemModel model(nullptr);
    model.setDocument(modified);
    model.setActivity(activity);
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFCMSManager cmsManager(nullptr);
    pdf::PDFAnnotationManager annotationManager(&fontCache, nullptr, &cmsManager, activity, pdf::PDFMeshQualitySettings(), pdf::PDFRenderer::getDefaultFeatures(),
                                                pdf::PDFAnnotationManager::Target::View, nullptr);

    // The layer is on by the default configuration (ISO 32000-2, 8.11.4.3: /BaseState ON)
    QCOMPARE(proxy->getOptionalContentActivity(), activity);
    QCOMPARE(annotationManager.getOptionalActivity(), activity);
    QCOMPARE(model.rowCount(QModelIndex()), 1);
    const QModelIndex row = model.index(0, 0, QModelIndex());
    QCOMPARE(row.data(Qt::CheckStateRole).toInt(), int(Qt::Checked));

    delete activity;

    // Nobody holds the deleted activity: no state is shown, nothing can be switched
    QVERIFY(proxy->getOptionalContentActivity() == nullptr);
    QVERIFY(annotationManager.getOptionalActivity() == nullptr);
    QCOMPARE(row.data(Qt::CheckStateRole).toInt(), int(Qt::PartiallyChecked));
    QVERIFY(!model.setData(row, int(Qt::Unchecked), Qt::CheckStateRole));
}

void DrawSpaceTest::wheelUsesModifiersOfEvent()
{
    // The modifiers of the application are those of its last key event: after a shortcut with Ctrl, whose release
    // went to another window, a notch of the wheel without Ctrl zoomed instead of scrolling
    DrawSpaceFixture fixture(createDocument(4), pdf::PageLayout::OneColumn, QSize(600, 600));
    fixture.widget.setSmoothWheelScrolling(false);
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    proxy->zoom(1.0);
    fixture.settle();

    QWidget* target = fixture.widget.getDrawWidget()->getWidget();
    auto notch = [target](Qt::KeyboardModifiers modifiers)
    {
        const QPointF position(100, 100);
        QWheelEvent event(position, target->mapToGlobal(position), QPoint(), QPoint(0, -QWheelEvent::DefaultDeltasPerStep), Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(target, &event);
    };
    auto top = [proxy]() { return proxy->getSnapshot().items.front().rect.top(); };

    QTest::keyClick(target, Qt::Key_Z, Qt::ControlModifier);
    QVERIFY(QApplication::keyboardModifiers().testFlag(Qt::ControlModifier));
    const qreal topBefore = top();
    notch(Qt::NoModifier);
    QCOMPARE(proxy->getZoom(), 1.0);
    QVERIFY(top() < topBefore);

    // Ctrl of the event zooms, whatever the application remembers
    QTest::keyClick(target, Qt::Key_Z);
    QVERIFY(!QApplication::keyboardModifiers().testFlag(Qt::ControlModifier));
    notch(Qt::ControlModifier);
    QCOMPARE(proxy->getZoom(), 1.0 / pdf::PDFDrawWidgetProxy::ZOOM_STEP);
}

QTEST_MAIN(DrawSpaceTest)

#include "tst_drawspacetest.moc"
